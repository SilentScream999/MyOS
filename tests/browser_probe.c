#include <string.h>
#include <stddef.h>
#include "user/browser/worker_stack.h"
#include <netinet/in.h>
#include <poll.h>
#include <unistd.h>
#include <errno.h>
#include <sys/mman.h>
#include <runtime.h>
#include <sqlite3.h>
#include <zlib.h>
#include "user/native_platform.h"
#include "user/browser/media.h"
#include "user/browser/engine.h"
#include "user/browser/ipc.h"
extern int webkit_probe(void);
extern int foundation_probe(void);
extern int glib_probe(void);

volatile unsigned browser_probe_result;
static void finish(unsigned result){
    browser_probe_result=result;
    for(;;)native_platform_call(35,100,0,0);
}
#define CHECK(x) do {if(!(x))finish(__LINE__);} while(0)
static int query(void* p){return native_platform_call(SYS_PRIVATE_VM,(uintptr_t)p,1,VM_QUERY);}
static void mappings(void){
    char* p=mmap(NULL,8192,3,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    CHECK(p!=MAP_FAILED&&p[0]==0&&p[8191]==0);
    p[0]=1;p[8191]=2;
    CHECK(!mprotect(p,4096,PROT_NONE)&&query(p)==0);
    CHECK(!mprotect(p,4096,PROT_READ)&&query(p)==1&&p[0]==1);
    CHECK(mprotect(p,4096,PROT_EXEC)<0&&query(p)==1);
    CHECK(mprotect(p+1,4096,PROT_READ)<0&&query(p+4096)==3);
    CHECK(munmap((void*)0x400000,4096)<0);
    CHECK(!munmap(p+4096,4096)&&query(p+4096)<0);
    CHECK(munmap(p,8192)<0&&p[0]==1);
    CHECK(!munmap(p,4096)&&query(p)<0);
    char* next=mmap(NULL,8192,3,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    CHECK(next==p&&next[0]==0&&next[8191]==0);
    CHECK(!munmap(next,8192));
}
static pthread_key_t key;
static pthread_mutex_t mutex=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond=PTHREAD_COND_INITIALIZER;
static pthread_once_t once=PTHREAD_ONCE_INIT;
static unsigned initialized,departed,waiting,steps;
static void init(void){++initialized;sched_yield();}
static void destroy(void* p){CHECK(p!=NULL);++departed;}
static void handoff(void){CHECK(!sched_yield());}
extern int cxx_probe(int,void(*)(void));
extern int cxx_thread_probe(void);
static void* worker(void* arg){
    int id=(int)(uintptr_t)arg;
    CHECK(!pthread_setspecific(key,arg));
    CHECK(!pthread_once(&once,init));
    errno=100+id;
    CHECK(cxx_probe(id,handoff));
    CHECK(errno==100+id&&pthread_getspecific(key)==arg);
    CHECK(!pthread_mutex_lock(&mutex));
    ++waiting;
    if(waiting==3)CHECK(!pthread_cond_broadcast(&cond));
    while(waiting<3)CHECK(!pthread_cond_wait(&cond,&mutex));
    CHECK(!pthread_mutex_unlock(&mutex));
    for(unsigned i=0;i<30;++i){
        CHECK(!pthread_mutex_lock(&mutex));
        unsigned old=steps;
        handoff();
        CHECK(steps==old);
        ++steps;
        CHECK(!pthread_mutex_unlock(&mutex));
    }
    return arg;
}
static void* stack_probe(void* expected){
    pthread_attr_t attr;
    void* base;
    size_t bytes;
    CHECK(!pthread_getattr_np(pthread_self(),&attr));
    CHECK(!pthread_attr_getstack(&attr,&base,&bytes));
    CHECK(bytes==(uintptr_t)expected);
    CHECK((uintptr_t)&attr>=(uintptr_t)base&&(uintptr_t)&attr<(uintptr_t)base+bytes);
    CHECK(!pthread_attr_destroy(&attr));
    return base;
}
static void* pin_probe(void* arg){
    *(int*)arg=1;
    handoff();
    *(int*)arg=2;
    return NULL;
}
static void threads(void){
    CHECK(stack_probe((void*)ELF_STACK_BYTES)==(void*)(ELF_STACK_TOP-ELF_STACK_BYTES));
    pthread_attr_t attr;
    pthread_t id;
    void* base;
    int phase=0;
    CHECK(!browser_pin_stack(pthread_self()));
    CHECK(!pthread_create(&id,NULL,pin_probe,&phase));
    handoff();
    CHECK(phase==1&&browser_pin_stack(id)&&!browser_pin_stack(id));
    handoff();
    CHECK(phase==1);
    browser_unpin_stack(id);
    CHECK(!pthread_join(id,NULL)&&phase==2&&!browser_pin_stack(id));
    CHECK(!pthread_attr_init(&attr));
    CHECK(pthread_attr_setstacksize(&attr,4096)==EINVAL);
    CHECK(!pthread_attr_setstacksize(&attr,524288));
    CHECK(!pthread_create(&id,&attr,stack_probe,(void*)524288));
    CHECK(!pthread_join(id,&base)&&query(base)<0);
    CHECK(pthread_getattr_np(id,&attr)==ESRCH);
    void* custom=mmap(NULL,65536,3,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    CHECK(custom!=MAP_FAILED&&!pthread_attr_setstack(&attr,custom,65536));
    CHECK(!mprotect(custom,4096,PROT_READ));
    CHECK(pthread_create(&id,&attr,stack_probe,(void*)65536)==EINVAL);
    CHECK(!mprotect(custom,4096,PROT_READ|PROT_WRITE));
    CHECK(!pthread_create(&id,&attr,stack_probe,(void*)65536));
    CHECK(!pthread_join(id,&base)&&base==custom&&query(custom)==3);
    CHECK(!munmap(custom,65536)&&!pthread_attr_destroy(&attr));
    CHECK(!pthread_key_create(&key,destroy));
    CHECK(pthread_join(pthread_self(),NULL)==EDEADLK);
    for(int round=0;round<3;++round){
        waiting=0;
        pthread_t ids[3];
        for(unsigned i=0;i<3;++i)CHECK(!pthread_create(ids+i,NULL,worker,(void*)(uintptr_t)(i+1)));
        errno=60;
        for(unsigned i=0;i<3;++i){
            void* value;
            CHECK(!pthread_join(ids[i],&value)&&value==(void*)(uintptr_t)(i+1));
            CHECK(pthread_join(ids[i],NULL)==ESRCH);
        }
        CHECK(errno==60&&query((void*)VM_BASE)<0);
    }
    CHECK(departed==9&&initialized==1&&steps==270);
    CHECK(!pthread_key_delete(key)&&!pthread_cond_destroy(&cond)&&!pthread_mutex_destroy(&mutex));
}
static void media(void){
    unsigned char data[128]={31,139,8,0,0,0,0,0,2,255,11,175,172,74,44,242,15,14,167,140,2,0,88,158,100,23,70,0,0,0};
    unsigned n=30;
    CHECK(!browser_gzip((char*)data,&n,70)&&n==30);
    data[22]^=1;
    CHECK(!browser_gzip((char*)data,&n,sizeof(data)));
    data[22]^=1;
    CHECK(browser_gzip((char*)data,&n,71)&&n==70&&data[70]==0&&!memcmp(data,"WyzarOS",7));
    unsigned char packed[128],plain[128];unsigned long a=128,b=128;
    CHECK(compress(packed,&a,data,n)==Z_OK&&uncompress(plain,&b,packed,a)==Z_OK&&b==n&&!memcmp(data,plain,n));
    const unsigned char png[]={137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,1,0,0,0,1,8,6,0,0,0,31,21,196,137,0,0,0,13,73,68,65,84,120,156,99,248,47,100,242,31,0,5,158,2,69,253,35,216,2,0,0,0,0,73,69,78,68,174,66,96,130};
    BrowserImage image={0};
    CHECK(!browser_png(&image,png,44)&&!image.pixels);
    CHECK(browser_png(&image,png,sizeof(png))&&image.width==1&&image.height==1);
    CHECK(query(image.pixels)==1&&image.pixels[0]==0xffff1234u);
    // One gray 8x8 JPEG block with zero DC and EOB. Both Huffman tables
    // have just one symbol. The lossless WebP fixture has alpha 128.
    unsigned char jpeg[]={
        255,216,255,219,0,67,0,[71]=255,192,0,11,8,0,8,0,8,1,1,17,0,
        255,196,0,38,0,1,[106]=16,1,[124]=255,218,0,8,1,1,0,0,63,0,63,255,217
    };
    memset(jpeg+7,1,64);
    const unsigned char webp[]={82,73,70,70,30,0,0,0,87,69,66,80,86,80,56,76,17,0,0,0,
        47,1,64,0,16,7,80,137,254,151,166,128,129,136,232,127,0,0};
    CHECK(!browser_jpeg(&image,jpeg,sizeof(jpeg)-1)&&image.width==1);
    CHECK(browser_jpeg(&image,jpeg,sizeof(jpeg))&&image.width==8&&image.height==8);
    CHECK(query(image.pixels)==1&&image.pixels[63]==0xff808080u);
    jpeg[76]=jpeg[78]=8;
    CHECK(!browser_jpeg(&image,jpeg,sizeof(jpeg))&&image.width==8);
    CHECK(!browser_webp(&image,webp,22)&&image.width==8);
    CHECK(browser_webp(&image,webp,sizeof(webp))&&image.width==2&&image.height==2);
    CHECK(query(image.pixels)==1&&image.pixels[3]==0x80ff1234u);
    const unsigned char lossy[]={82,73,70,70,62,0,0,0,87,69,66,80,86,80,56,32,50,0,0,0,
        208,1,0,157,1,42,2,0,2,0,1,0,28,37,160,2,116,186,1,248,0,3,176,0,254,240,133,15,255,
        83,143,201,199,228,227,250,251,127,250,20,63,161,67,250,20,63,250,46,0,0};
    CHECK(browser_webp(&image,lossy,sizeof(lossy))&&image.width==2&&image.height==2);
    CHECK(query(image.pixels)==1&&(image.pixels[0]>>24)==255);
    CHECK(((image.pixels[0]>>16)&255)>200&&(image.pixels[0]&255)<40);
    unsigned char oversized[sizeof(webp)];
    memcpy(oversized,webp,sizeof(webp));
    oversized[21]=255;
    oversized[22]=255;
    oversized[23]=255;
    CHECK(!browser_webp(&image,oversized,sizeof(oversized))&&image.width==2);
    browser_drop_image(&image);
    CHECK(query((void*)VM_BASE)<0);
}
static void sql(void){
    sqlite3* db=NULL;
    CHECK(sqlite3_open(":memory:",&db)==SQLITE_OK);
    CHECK(!sqlite3_exec(db,"CREATE TABLE urls(name TEXT);INSERT INTO urls VALUES('example');"
        "BEGIN;DELETE FROM urls;ROLLBACK;",NULL,NULL,NULL));
    sqlite3_stmt* stmt;
    CHECK(!sqlite3_prepare_v2(db,"SELECT name FROM urls WHERE name=?",-1,&stmt,NULL));
    CHECK(!sqlite3_bind_text(stmt,1,"example",-1,SQLITE_STATIC));
    CHECK(sqlite3_step(stmt)==SQLITE_ROW&&!strcmp((const char*)sqlite3_column_text(stmt,0),"example"));
    CHECK(!sqlite3_finalize(stmt)&&!sqlite3_close(db));
    CHECK(sqlite3_open("/home/forbidden.db",&db)==SQLITE_CANTOPEN);
    CHECK(!sqlite3_close(db)&&!sqlite3_shutdown());
}
static void sockets(void){
    CHECK(socket(AF_INET,SOCK_STREAM,0)<0&&errno==EOPNOTSUPP);
    int fd=socket(AF_INET,SOCK_DGRAM|SOCK_NONBLOCK,IPPROTO_UDP);
    CHECK(fd>=16);
    struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=htons(24567)};
    CHECK(!bind(fd,(struct sockaddr*)&addr,sizeof(addr)));
    addr.sin_port=0;
    socklen_t len=sizeof(addr);
    CHECK(!getsockname(fd,(struct sockaddr*)&addr,&len)&&len==sizeof(addr));
    CHECK(ntohs(addr.sin_port)==24567);
    struct pollfd entries[]={{fd,POLLIN,0},{-1,POLLIN,0}};
    CHECK(!poll(entries,2,4)&&!entries[0].revents&&!entries[1].revents);
    char b;
    CHECK(recv(fd,&b,1,MSG_DONTWAIT)==-1&&errno==EAGAIN);
    CHECK(!close(fd));
    CHECK(poll(entries,2,0)==1&&entries[0].revents==POLLNVAL);
    CHECK(close(fd)==-1&&errno==EBADF);
}
static void ipc_probe(void){
    uint32_t frame[IPC_MAX/4];
    for(unsigned i=0;i<IPC_MAX/4;++i)frame[i]=0xff000000u+i;
    CHECK(browser_ipc(0,IPC_SEND,frame,4)==IPC_BAD_PEER);
    CHECK(browser_ipc(0xffffffffu,IPC_RECV,frame,4)==IPC_BAD_PEER);
    CHECK(native_platform_call(SYS_IPC,IPC_SPAWN,0,4)==IPC_BAD_ADDRESS);
    CHECK(native_platform_call(SYS_IPC,IPC_SPAWN,(uintptr_t)"bad",3)==IPC_INVALID);
    int64_t peer=browser_spawn("/bin/frame.elf");
    CHECK(peer>0);
    IpcSurface s={0};
    CHECK(browser_acquire(0,&s)==IPC_INVALID);
    CHECK(browser_acquire(peer,NULL)==IPC_BAD_ADDRESS);
    CHECK(browser_acquire(peer,&s)==IPC_AGAIN);
    CHECK(browser_ipc(peer,IPC_SEND,NULL,4)==IPC_BAD_ADDRESS);
    CHECK(browser_ipc(peer,IPC_CLOSE,frame,4)==IPC_INVALID);
    CHECK(browser_ipc(peer,IPC_RECV,(void*)VM_BASE,4)==IPC_BAD_ADDRESS);
    CHECK(browser_ipc(peer,IPC_SEND,frame,sizeof(frame)+1)==IPC_SIZE);
    CHECK(browser_ipc(peer,IPC_SEND,frame,sizeof(frame))==sizeof(frame));
    uint64_t deadline=native_monotonic_ms()+4000;
    int r;
    do{
        r=browser_ipc(peer,IPC_RECV,frame,1);
        if(r==IPC_AGAIN)native_platform_call(35,3,0,0);
    }while(r==IPC_AGAIN&&native_monotonic_ms()<deadline);
    CHECK(r==IPC_SIZE);
    CHECK(browser_ipc(peer,IPC_RECV,frame,sizeof(frame))==sizeof(frame));
    for(unsigned i=0;i<IPC_MAX/4;++i)CHECK(frame[i]==((0xff000000u+i)^0xffffff));
    do{
        r=browser_ipc(peer,IPC_RECV,frame,4);
        if(r==IPC_AGAIN)native_platform_call(35,3,0,0);
    }while(r==IPC_AGAIN&&native_monotonic_ms()<deadline);
    CHECK(r==4&&frame[0]==0x77aa);
    do{
        r=browser_ipc(peer,IPC_RECV,frame,4);
        if(r==IPC_AGAIN)native_platform_call(35,3,0,0);
    }while(r==IPC_AGAIN&&native_monotonic_ms()<deadline);
    CHECK(r==0&&browser_ipc(peer,IPC_SEND,frame,4)==IPC_CLOSED);
    CHECK(browser_acquire(peer,&s)==0&&s.width==128&&s.height==97);
    CHECK(browser_acquire(peer,&s)==IPC_CLOSED);
    uint64_t status=1;
    CHECK(native_platform_call(61,peer,(uintptr_t)&status,0)==peer&&!status);
    CHECK(browser_ipc(peer,IPC_RECV,frame,4)==IPC_BAD_PEER);
    uint32_t* pixels=(uint32_t*)s.address;
    CHECK(query(pixels)==VM_READ&&query(pixels+128*96)==VM_READ);
    for(unsigned y=0;y<s.height;++y)for(unsigned x=0;x<s.width;++x)
        CHECK(pixels[y*s.width+x]==(0xff000000u|(y<<8)|x));
    CHECK(!pixels[128*97]&&!munmap(pixels,s.width*s.height*4)&&query(pixels)<0);
}
static unsigned shutdown_order;
static void older(void){shutdown_order=shutdown_order*10+3;}
static void nested(void){shutdown_order=shutdown_order*10+2;}
static void newer(void){shutdown_order=1;CHECK(!atexit(nested));}
static void runtime_checks(void){
    const char buffer[]={'a',0,'a','b',0,'c'};
    CHECK(memmem(buffer,6,buffer+3,3)==buffer+3);
    CHECK(!memmem(buffer,5,buffer+3,3)&&memmem(buffer,0,buffer,0)==buffer);
    CHECK(!strncasecmp("aB","Abc",2)&&strncasecmp("aB","Abc",3)<0);
    CHECK(atoi(" -123px")==-123);
    CHECK(!atexit(older)&&!atexit(newer));
}
void _start(void){
    browser_probe_result=0x80020000u|__LINE__;
    browser_runtime_init();
    browser_probe_result=0x80020000u|__LINE__;
    runtime_checks();mappings();threads();CHECK(cxx_thread_probe());media();sql();sockets();
    int code=glib_probe();
    if(code)finish(1000+code);
    code=foundation_probe();
    if(code)finish(2000+code);
    browser_probe_result=0x80020000u|__LINE__;
    code=webkit_probe();
    if(code)finish(3000+code);
    ipc_probe();
    browser_runtime_shutdown();
    CHECK(shutdown_order==123);
    finish(1);
}
