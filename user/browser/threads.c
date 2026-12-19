// Cooperative, single-kernel-task threads. Context changes occur only at
// explicit scheduling points. No timer callbacks or signal handlers.
#include "worker_stack.h"
#include <sys/mman.h>
#include <errno.h>
#include <setjmp.h>
#include <stdlib.h>
#include <runtime.h>
#include <string.h>
#include "user/native_platform.h"

enum { SLOTS=BROWSER_WORKER_SLOTS, KEYS=32, GUARD=4096, STACK=256*1024 };
enum state { EMPTY, READY, WAIT, FINISHED };
typedef struct {void (*fn)(void*);void* object;} Destructor;
typedef struct {
    jmp_buf env;
    enum state state;
    pthread_t id;
    void* stack; // first usable byte, excluding the guard
    size_t stack_bytes;
    int owns_stack, pinned;
    void* (*start)(void*);
    void* arg;
    void* result;
    void* keys[KEYS];
    void* tls[KEYS];
    const void* waiting;
    uint64_t deadline;
    int timed_out;
    int joined, detached, error;
    Destructor cleanup[32];
    unsigned destructors;
} Worker;
static Worker pool[SLOTS]={{.state=READY,.id=SLOTS}};
static unsigned current;
static pthread_t generation=SLOTS;
static struct {int used; void (*destroy)(void*);} keys[KEYS];
static Worker* self(void){return &pool[current];}
int* __errno_location(void){return &self()->error;}

int __cxa_thread_atexit(void (*fn)(void*),void* obj,void* dso){
    if(self()->destructors==32)abort();
    self()->cleanup[self()->destructors++]=(Destructor){fn,obj};
    return 0;
}
extern int posix_memalign(void**,size_t,size_t);
// Clang -femulated-tls, one lazily allocated copy per worker.
typedef struct {size_t size,alignment,index;void* initial;} TlsVariable;
void* __emutls_get_address(TlsVariable* var){
    static unsigned assigned;
    if(!var->index){
        if(assigned==KEYS)abort();
        var->index=++assigned;
    }
    void** cell=&self()->tls[var->index-1];
    if(!*cell){
        size_t alignment=var->alignment<sizeof(void*)?sizeof(void*):var->alignment;
        if(posix_memalign(cell,alignment,var->size))abort();
        if(var->initial)memcpy(*cell,var->initial,var->size);
        else memset(*cell,0,var->size);
    }
    return *cell;
}

static long vm(void* addr,size_t size,unsigned op){
    long r=native_platform_call(SYS_PRIVATE_VM,(uintptr_t)addr,size,op);
    if(r<0){errno=-r;return -1;}
    return r;
}
static int valid(int prot){return prot==0||prot==PROT_READ||prot==(PROT_READ|PROT_WRITE);}
void* mmap(void* addr,size_t size,int prot,int flags,int fd,long off){
    if(addr||flags!=(MAP_PRIVATE|MAP_ANONYMOUS)||fd!=-1||off||!valid(prot)){
        errno=EINVAL;return MAP_FAILED;
    }
    return (void*)vm(NULL,size,prot);
}
int mprotect(void* addr,size_t size,int prot){
    if(!addr||!valid(prot)){errno=EINVAL;return -1;}
    return vm(addr,size,prot);
}
int munmap(void* addr,size_t size){return vm(addr,size,VM_RELEASE);}

pthread_t pthread_self(void){return self()->id;}
int pthread_equal(pthread_t a,pthread_t b){return a==b;}
static int release_stack(Worker* w){
    return w->owns_stack?munmap((char*)w->stack-GUARD,w->stack_bytes+GUARD):0;
}
static void reap(void){
    // Never unmap the stack we are returning through.
    for(unsigned i=1;i<SLOTS;++i){
        Worker* w=&pool[i];
        if(i!=current&&w->detached&&w->state==FINISHED){
            if(release_stack(w))abort();
            *w=(Worker){0};
        }
    }
}
// Wyzar workers run only one at a time. Pinning excludes the worker
// from rescheduling even when a condition or timeout wakes it.
void* browser_pin_stack(pthread_t id){
    Worker* w=&pool[id%SLOTS];
    if(!id||w->id!=id||w==self()||!w->env[6]||w->pinned||w->state==FINISHED)return NULL;
    w->pinned=1;
    return (void*)w->env[6];
}
void browser_unpin_stack(pthread_t id){
    Worker* w=&pool[id%SLOTS];
    if(!id||w->id!=id||!w->pinned)abort();
    w->pinned=0;
}
static int schedule(void){
    for(;;){
        uint64_t earliest=UINT64_MAX;
        for(unsigned i=0;i<SLOTS;++i){
            Worker* w=&pool[i];
            if(w->state==WAIT&&w->deadline&&w->deadline<earliest)earliest=w->deadline;
        }
        uint64_t now=0;
        if(earliest!=UINT64_MAX){
            now=native_monotonic_ms();
            for(unsigned i=0;i<SLOTS;++i){
                Worker* w=&pool[i];
                if(w->state==WAIT&&w->deadline&&w->deadline<=now){
                    w->timed_out=1;
                    w->state=READY;
                }
            }
        }
        for(unsigned n=1;n<SLOTS;++n){
            unsigned next=(current+n)%SLOTS;
            if(pool[next].state!=READY||pool[next].pinned)continue;
            if(!setjmp(self()->env)){
                // Materialize the nonvolatile register roots in the stack
                // interval visited by the conservative collector.
                volatile uintptr_t roots[6];
                for(unsigned i=0;i<6;++i)roots[i]=self()->env[i];
                __asm__ volatile(""::"m"(roots):"memory");
                current=next;
                longjmp(self()->env,1);
            }
            reap();
            return 0;
        }
        if(self()->state==READY)return 0;
        if(earliest==UINT64_MAX)return EDEADLK;
        // All workers are parked. Block the kernel task until a timer expires.
        if(earliest>now)native_platform_call(35,earliest-now,0,0);
    }
}
int sched_yield(void){return schedule();}
static int wait_until(const void* event,uint64_t deadline){
    self()->state=WAIT;
    self()->waiting=event;
    self()->deadline=deadline;
    self()->timed_out=0;
    int code=schedule();
    self()->waiting=NULL;
    self()->deadline=0;
    self()->state=READY;
    return self()->timed_out?ETIMEDOUT:code;
}
static int wait_for(const void* event){return wait_until(event,0);}
int clock_gettime(clockid_t clock,struct timespec* out){
    if(clock==CLOCK_MONOTONIC){
        uint64_t now=native_monotonic_ms();
        if(now!=UINT64_MAX){
            *out=(struct timespec){now/1000,(now%1000)*1000000};
            return 0;
        }
    }else if(clock==CLOCK_REALTIME){
        time_t now=time(NULL);
        if(now>=0){*out=(struct timespec){now,0};return 0;}
    }else{errno=EINVAL;return -1;}
    errno=ENOSYS;return -1;
}
static int millis(const struct timespec* ts,uint64_t* out){
    if(!ts||ts->tv_sec<0||ts->tv_nsec<0||ts->tv_nsec>=1000000000||
       (uint64_t)ts->tv_sec>=UINT64_MAX/1000-1)return EINVAL;
    *out=(uint64_t)ts->tv_sec*1000+(ts->tv_nsec+999999)/1000000;
    return 0;
}
int nanosleep(const struct timespec* duration,struct timespec* left){
    uint64_t ms,now=native_monotonic_ms();
    if(millis(duration,&ms)||ms>=UINT64_MAX-now){errno=EINVAL;return -1;}
    if(ms){
        int code=wait_until(NULL,now+ms);
        if(code!=ETIMEDOUT){errno=code;return -1;}
    }
    return 0;
}
static void wake(const void* event,int all){
    for(unsigned i=0;i<SLOTS;++i)if(pool[i].state==WAIT&&pool[i].waiting==event){
        pool[i].state=READY;
        if(!all)return;
    }
}
static void entry(void){reap();pthread_exit(self()->start(self()->arg));}
int pthread_attr_init(pthread_attr_t* attr){*attr=(pthread_attr_t){.stack=STACK};return 0;}
int pthread_attr_destroy(pthread_attr_t* attr){*attr=(pthread_attr_t){0};return 0;}
int pthread_getattr_np(pthread_t id,pthread_attr_t* attr){
    Worker* w=&pool[id%SLOTS];
    if(!id||w->id!=id||w->state==FINISHED)return ESRCH;
    if(w==pool)*attr=(pthread_attr_t){ELF_STACK_BYTES,(void*)(ELF_STACK_TOP-ELF_STACK_BYTES)};
    else *attr=(pthread_attr_t){w->stack_bytes,w->stack};
    return 0;
}
int pthread_attr_getstack(const pthread_attr_t* attr,void** base,size_t* bytes){
    *base=attr->base;*bytes=attr->stack;
    return 0;
}
static int valid_stack_size(size_t n){return n>=16384&&n<=VM_BYTES-GUARD;}
int pthread_attr_setstacksize(pthread_attr_t* attr,size_t bytes){
    if(!valid_stack_size(bytes))return EINVAL;
    attr->stack=bytes;
    return 0;
}
int pthread_attr_setstack(pthread_attr_t* attr,void* base,size_t bytes){
    // Caller-provided stacks must live entirely in private mapped memory.
    uintptr_t start=(uintptr_t)base;
    if(!valid_stack_size(bytes)||start%GUARD||start<VM_BASE||start-VM_BASE>VM_BYTES-bytes)
        return EINVAL;
    *attr=(pthread_attr_t){bytes,base};
    return 0;
}
int pthread_create(pthread_t* id,const pthread_attr_t* attr,void*(*fn)(void*),void* arg){
    size_t bytes=attr?attr->stack:STACK;
    if(!id||!fn||!valid_stack_size(bytes))return EINVAL;
    reap();
    unsigned i=1;
    while(i<SLOTS&&pool[i].state!=EMPTY)++i;
    if(i==SLOTS)return EAGAIN;
    char* stack=attr?attr->base:NULL;
    int owned=!stack;
    if(owned){
        stack=mmap(NULL,bytes+GUARD,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
        if(stack==MAP_FAILED)return EAGAIN;
        if(mprotect(stack,GUARD,PROT_NONE)){munmap(stack,bytes+GUARD);return EAGAIN;}
        stack+=GUARD;
    }else{
        pthread_attr_t checked;
        if(pthread_attr_setstack(&checked,stack,bytes))return EINVAL;
        for(size_t off=0;off<bytes;off+=GUARD)
            if(vm(stack+off,1,VM_QUERY)!=(VM_READ|VM_WRITE))return EINVAL;
    }
    Worker* w=&pool[i];
    generation+=SLOTS;
    *w=(Worker){.state=READY,.id=generation+i,.stack=stack,.stack_bytes=bytes,
                .owns_stack=owned,.start=fn,.arg=arg};
    w->env[6]=((uintptr_t)(stack+bytes)&~(uintptr_t)15)-8;
    w->env[7]=(uintptr_t)entry;
    __asm__ volatile("stmxcsr %0":"=m"(w->env[8]));
    __asm__ volatile("fnstcw %0":"=m"(((unsigned short*)&w->env[8])[2]));
    *id=w->id;
    return 0;
}
void browser_thread_cleanup(void){
    while(self()->destructors){
        Destructor d=self()->cleanup[--self()->destructors];
        d.fn(d.object);
    }
    for(unsigned pass=0;pass<4;++pass){
        for(unsigned i=0;i<KEYS;++i)if(keys[i].used&&keys[i].destroy&&self()->keys[i]){
            void* v=self()->keys[i];self()->keys[i]=NULL;keys[i].destroy(v);
        }
    }
    for(unsigned i=0;i<KEYS;++i){free(self()->tls[i]);self()->tls[i]=NULL;}
}
void pthread_exit(void* result){
    browser_thread_cleanup();
    self()->result=result;
    self()->state=FINISHED;
    wake(self(),1);
    schedule();
    native_platform_call(60,0,0,0);
    __builtin_unreachable();
}
int pthread_detach(pthread_t id){
    Worker* w=&pool[id%SLOTS];
    if(!id||w->id!=id)return ESRCH;
    if(w==pool||w->joined||w->detached)return EINVAL;
    w->detached=1;
    reap();
    return 0;
}
int pthread_join(pthread_t id,void** result){
    Worker* w=&pool[id%SLOTS];
    if(!id||w->id!=id)return ESRCH;
    if(w==self())return EDEADLK;
    if(w->joined||w->detached||w==pool)return EINVAL;
    w->joined=1;
    while(w->state!=FINISHED){
        int code=wait_for(w);
        if(code){w->joined=0;return code;}
    }
    if(release_stack(w)){w->joined=0;return errno;}
    if(result)*result=w->result;
    *w=(Worker){0};
    return 0;
}
int pthread_mutexattr_init(pthread_mutexattr_t* attr){attr->unused=0;return 0;}
int pthread_mutexattr_destroy(pthread_mutexattr_t* attr){return 0;}
int pthread_mutexattr_settype(pthread_mutexattr_t* attr,int kind){
    // GLib requests the GNU adaptive type (3) for normal locks.
    if(kind!=0&&kind!=PTHREAD_MUTEX_RECURSIVE&&kind!=3)return EINVAL;
    attr->unused=kind;return 0;
}
int pthread_mutex_init(pthread_mutex_t* m,const pthread_mutexattr_t* attr){
    *m=(pthread_mutex_t){.recursive=attr&&attr->unused==PTHREAD_MUTEX_RECURSIVE};return 0;
}
int pthread_mutex_destroy(pthread_mutex_t* m){return m->owner?EBUSY:0;}
int pthread_mutex_trylock(pthread_mutex_t* m){
    if(m->owner&&(!m->recursive||m->owner!=pthread_self()))return EBUSY;
    if(m->depth==UINT32_MAX)return EAGAIN;
    m->owner=pthread_self();++m->depth;return 0;
}
int pthread_mutex_lock(pthread_mutex_t* m){
    while(m->owner){
        if(m->owner==pthread_self())return m->recursive?pthread_mutex_trylock(m):EDEADLK;
        int code=wait_for(m);
        if(code)return code;
    }
    return pthread_mutex_trylock(m);
}
int pthread_mutex_unlock(pthread_mutex_t* m){
    if(m->owner!=pthread_self())return EPERM;
    if(--m->depth)return 0;
    m->owner=0;wake(m,1);return 0;
}
int pthread_condattr_init(pthread_condattr_t* a){a->unused=CLOCK_REALTIME;return 0;}
int pthread_condattr_setclock(pthread_condattr_t* a,clockid_t clock){
    if(clock!=CLOCK_MONOTONIC&&clock!=CLOCK_REALTIME)return EINVAL;
    a->unused=clock;return 0;
}
int pthread_condattr_destroy(pthread_condattr_t* a){return 0;}
int pthread_cond_init(pthread_cond_t* c,const pthread_condattr_t* attr){
    c->unused=attr?attr->unused:CLOCK_REALTIME;return 0;
}
int pthread_cond_destroy(pthread_cond_t* c){
    for(unsigned i=0;i<SLOTS;++i)if(pool[i].waiting==c)return EBUSY;
    return 0;
}
int pthread_cond_wait(pthread_cond_t* c,pthread_mutex_t* m){
    if(pthread_mutex_unlock(m))return EPERM;
    int code=wait_for(c),lock=pthread_mutex_lock(m);
    return lock?lock:code;
}
int pthread_cond_clockwait(pthread_cond_t* c,pthread_mutex_t* m,clockid_t clock,const struct timespec* when){
    uint64_t deadline;
    if(millis(when,&deadline))return EINVAL;
    if(clock==CLOCK_REALTIME){
        struct timespec ts;
        uint64_t now,mono=native_monotonic_ms();
        if(clock_gettime(clock,&ts)||millis(&ts,&now))return ENOSYS;
        if(deadline<=now)return ETIMEDOUT;
        if(deadline-now>=UINT64_MAX-mono)return EINVAL;
        deadline=mono+(deadline-now);
    }else if(clock!=CLOCK_MONOTONIC)return EINVAL;
    if(m->owner!=pthread_self())return EPERM;
    if(deadline<=native_monotonic_ms())return ETIMEDOUT;
    pthread_mutex_unlock(m);
    int code=wait_until(c,deadline),lock=pthread_mutex_lock(m);
    return lock?lock:code;
}
int pthread_cond_timedwait(pthread_cond_t* c,pthread_mutex_t* m,const struct timespec* when){
    return pthread_cond_clockwait(c,m,c->unused,when);
}
int pthread_rwlock_init(pthread_rwlock_t* l,const void* attr){
    if(attr)return EINVAL;
    *l=(pthread_rwlock_t){0};return 0;
}
int pthread_rwlock_destroy(pthread_rwlock_t* l){return l->writer||l->readers?EBUSY:0;}
int pthread_rwlock_tryrdlock(pthread_rwlock_t* l){
    if(l->writer)return EBUSY;
    if(l->readers==UINT32_MAX)return EAGAIN;
    ++l->readers;return 0;
}
int pthread_rwlock_trywrlock(pthread_rwlock_t* l){
    if(l->writer||l->readers)return EBUSY;
    l->writer=pthread_self();return 0;
}
static int rw_lock(pthread_rwlock_t* l,int write){
    for(;;){
        int code=write?pthread_rwlock_trywrlock(l):pthread_rwlock_tryrdlock(l);
        if(code!=EBUSY)return code;
        if(l->writer==pthread_self())return EDEADLK;
        if((code=wait_for(l)))return code;
    }
}
int pthread_rwlock_rdlock(pthread_rwlock_t* l){return rw_lock(l,0);}
int pthread_rwlock_wrlock(pthread_rwlock_t* l){return rw_lock(l,1);}
int pthread_rwlock_unlock(pthread_rwlock_t* l){
    if(l->writer==pthread_self())l->writer=0;
    else if(l->readers)--l->readers;
    else return EPERM;
    if(!l->readers)wake(l,1);
    return 0;
}
int pthread_cond_signal(pthread_cond_t* c){wake(c,0);return 0;}
int pthread_cond_broadcast(pthread_cond_t* c){wake(c,1);return 0;}
int pthread_once(pthread_once_t* flag,void(*fn)(void)){
    while(*flag==1){int code=wait_for(flag);if(code)return code;}
    if(!*flag){*flag=1;fn();*flag=2;wake(flag,1);}
    return 0;
}
int pthread_key_create(pthread_key_t* key,void(*destroy)(void*)){
    for(unsigned i=0;i<KEYS;++i)if(!keys[i].used){
        keys[i].used=1;keys[i].destroy=destroy;*key=i;return 0;
    }
    return EAGAIN;
}
int pthread_key_delete(pthread_key_t key){
    if(key>=KEYS||!keys[key].used)return EINVAL;
    keys[key].used=0;
    for(unsigned i=0;i<SLOTS;++i)pool[i].keys[key]=NULL;
    return 0;
}
void* pthread_getspecific(pthread_key_t key){
    return key<KEYS&&keys[key].used?self()->keys[key]:NULL;
}
int pthread_setspecific(pthread_key_t key,const void* p){
    if(key>=KEYS||!keys[key].used)return EINVAL;
    self()->keys[key]=(void*)p;return 0;
}
