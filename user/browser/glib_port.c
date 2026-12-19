#include <glib.h>
#include <glib/gwakeup.h>
#include "user/native_platform.h"
#include "user/native_socket.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <glib/gprintf.h>
#include <sys/time.h>
#include <poll.h>
#include <time.h>
#include "engine.h"
#include <unistd.h>
#include <glib/gstdio.h>

// All guest descriptors are non-inheritable. Never retry close on a
// descriptor number which may already have been released.
G_DEFINE_QUARK(g-file-error-quark, g_file_error)
gboolean g_close(gint fd,GError** error){
    if(close(fd)==0)return TRUE;
    int saved=errno;
    g_set_error_literal(error,G_FILE_ERROR,G_FILE_ERROR_FAILED,"Descriptor close failed");
    errno=saved;
    return FALSE;
}

// Each context has a process-local wake token, outside the socket handle
// range. Cooperative workers only change this table at explicit yields.
// Native socket generations start at 1 and occupy bits 4 through 30.
enum { WAKE_BASE=3, WAKE_COUNT=13 };
struct _GWakeup {int used,signalled;};
static GWakeup wakeups[WAKE_COUNT];
GWakeup* g_wakeup_new(void){
    for(int i=0;i<WAKE_COUNT;++i)if(!wakeups[i].used){
        wakeups[i]=(GWakeup){1,0};
        return wakeups+i;
    }
    abort();
}
void g_wakeup_free(GWakeup* wake){*wake=(GWakeup){0};}
void g_wakeup_get_pollfd(GWakeup* wake,GPollFD* fd){
    *fd=(GPollFD){WAKE_BASE+(int)(wake-wakeups),G_IO_IN,0};
}
void g_wakeup_signal(GWakeup* wake){wake->signalled=1;}
void g_wakeup_acknowledge(GWakeup* wake){wake->signalled=0;}
int (*browser_local_poll)(int,int);
int g_poll(GPollFD* fds,guint n,int timeout){
    uint64_t start=native_monotonic_ms();
    if(start==UINT64_MAX){errno=EIO;return -1;}
    for(;;){
        SocketPoll requests[WSOCK_POLL_MAX];
        unsigned indices[WSOCK_POLL_MAX],count=0;
        int ready=0;
        for(unsigned i=0;i<n;++i){
            int fd=fds[i].fd;
            fds[i].revents=0;
            if(fd<0)continue;
            int local=browser_local_poll?browser_local_poll(fd,fds[i].events):-1;
            if(local>=0){
                fds[i].revents=local;
                if(local)++ready;
            }else if(fd>=WAKE_BASE&&fd<WAKE_BASE+WAKE_COUNT){
                GWakeup* wake=wakeups+(fd-WAKE_BASE);
                if(!wake->used)fds[i].revents=G_IO_NVAL;
                else if(wake->signalled)fds[i].revents=fds[i].events&G_IO_IN;
                if(fds[i].revents)++ready;
            }else{
                if(count==WSOCK_POLL_MAX){errno=EINVAL;return -1;}
                indices[count]=i;
                requests[count++]=(SocketPoll){fd,fds[i].events,0};
            }
        }
        if(count){
            int r=native_socket_poll(requests,count);
            if(r<0){errno=-r;return -1;}
            for(unsigned i=0;i<count;++i)
                if((fds[indices[i]].revents=requests[i].revents))++ready;
        }
        if(ready||!timeout)return ready;
        uint64_t elapsed=native_monotonic_ms()-start;
        if(timeout>0&&elapsed>=(unsigned)timeout)return 0;
        unsigned ms=timeout<0||timeout-elapsed>5?5:timeout-elapsed;
        struct timespec delay={0,ms*1000000};
        if(nanosleep(&delay,NULL))return -1;
    }
}
int poll(struct pollfd* fds,nfds_t n,int timeout){
    if(n>WSOCK_POLL_MAX){errno=EINVAL;return -1;}
    if(n&&!fds){errno=EFAULT;return -1;}
    GPollFD entries[WSOCK_POLL_MAX];
    for(unsigned i=0;i<n;++i)
        entries[i]=(GPollFD){fds[i].fd,fds[i].events,0};
    int r=g_poll(entries,n,timeout);
    if(r>=0)for(unsigned i=0;i<n;++i)fds[i].revents=entries[i].revents;
    return r;
}
int gettimeofday(struct timeval* tv,void* zone){
    struct timespec t;
    if(clock_gettime(CLOCK_REALTIME,&t))return -1;
    tv->tv_sec=t.tv_sec;tv->tv_usec=t.tv_nsec/1000;return 0;
}
const gchar* g_getenv(const gchar* name){return NULL;}
#include <glib/glib-private.h>
#include <glib/glib-init.h>
extern gpointer g_datalist_id_update_atomic(GData**,GQuark,gboolean,GDataListUpdateAtomicFunc,gpointer);
// The cooperative port services task-pool management on the default context.
// Only publish private functions used by the selected GObject/GIO modules.
const GLibPrivateVTable* glib__private__(void){
    static const GLibPrivateVTable api={
        .glib_init=glib_init,
        .g_datalist_id_update_atomic=g_datalist_id_update_atomic,
        .g_wakeup_new=g_wakeup_new,.g_wakeup_free=g_wakeup_free,
        .g_wakeup_get_pollfd=g_wakeup_get_pollfd,.g_wakeup_signal=g_wakeup_signal,
        .g_wakeup_acknowledge=g_wakeup_acknowledge,
        .g_get_worker_context=g_main_context_default
    };
    return &api;
}
gboolean g_get_console_charset(const char** charset){
    if(charset)*charset="UTF-8";
    return TRUE;
}
GQuark g_convert_error_quark(void){return g_quark_from_static_string("g_convert_error");}
gchar* g_locale_to_utf8(const gchar* s,gssize length,gsize* read,gsize* written,GError** error){
    size_t n=length<0?strlen(s):(size_t)length;
    const char* end;
    if(!g_utf8_validate(s,n,&end)){
        if(read)*read=end-s;
        if(written)*written=0;
        g_set_error_literal(error,G_CONVERT_ERROR,G_CONVERT_ERROR_ILLEGAL_SEQUENCE,"Invalid UTF-8");
        return NULL;
    }
    if(read)*read=n;
    if(written)*written=n;
    return g_strndup(s,n);
}
int g_vasprintf(char** out,const char* format,va_list args){
    va_list copy;
    va_copy(copy,args);
    int n=vsnprintf(NULL,0,format,copy);
    va_end(copy);
    *out=NULL;
    if(n<0||n>1048576)return -1;
    char* data=malloc((size_t)n+1);
    if(!data)return -1;
    if(vsnprintf(data,n+1,format,args)!=n){free(data);return -1;}
    *out=data;return n;
}
static void output(unsigned fd,const char* fmt,va_list args){
    char text[512];
    int n=vsnprintf(text,sizeof(text),fmt,args);
    if(n>0)native_platform_call(1,fd,(uintptr_t)text,MIN((size_t)n,sizeof(text)-1));
}
void g_log(const gchar* domain,GLogLevelFlags flags,const gchar* fmt,...){
    va_list ap;va_start(ap,fmt);output(2,fmt,ap);va_end(ap);
    if(flags&(G_LOG_FLAG_FATAL|G_LOG_LEVEL_ERROR))abort();
}
void g_warn_message(const char* domain,const char* file,int line,const char* func,const char* expr){
    g_log(domain,G_LOG_LEVEL_WARNING,"%s(%d) %s",file,line,expr);
}
void g_print(const gchar* fmt,...){
    va_list ap;va_start(ap,fmt);output(1,fmt,ap);va_end(ap);
}
typedef int (*Compare)(const void*,const void*);
static int compare(const void* a,const void* b,void* context){return (*(Compare*)context)(a,b);}
void qsort(void* array,size_t count,size_t size,Compare fn){
    g_sort_array(array,count,size,compare,&fn);
}
static gboolean dispatch(gpointer data){
    void (*step)(void)=*(void (**)(void))data;
    step();return G_SOURCE_CONTINUE;
}
static GMainContext* ctx;
void browser_dispatch_shutdown(void){
    if(ctx)g_main_context_unref(ctx);
    ctx=NULL;
}
void browser_dispatch(void (*step)(void)){
    static void (*callback)(void);
    callback=step;
    if(!ctx){
        ctx=g_main_context_new();
        GSource* idle=g_idle_source_new();
        g_source_set_callback(idle,dispatch,&callback,NULL);
        g_source_attach(idle,ctx);
        g_source_unref(idle);
    }
    g_main_context_iteration(ctx,FALSE);
}

#include <locale.h>
#include <strings.h>
struct lconv* localeconv(void){
    static struct lconv fixed={.decimal_point=".",.thousands_sep="",.grouping=""};
    return &fixed;
}
char* strpbrk(const char* s,const char* chars){
    for(;*s;++s)if(strchr(chars,*s))return (char*)s;
    return NULL;
}
int strcasecmp(const char* a,const char* b){return g_ascii_strcasecmp(a,b);}
int g_snprintf(char* dst,gulong n,const char* fmt,...){
    va_list ap;va_start(ap,fmt);int result=vsnprintf(dst,n,fmt,ap);va_end(ap);
    return result;
}
void g_return_if_fail_warning(const char* domain,const char* func,const char* expr){
    g_log(domain,G_LOG_LEVEL_CRITICAL,"%s: %s",func,expr);
}
void g_assertion_message_cmpint(const char* domain,const char* file,int line,const char* func,
                                const char* expr,guint64 a,const char* cmp,guint64 b,char type){
    g_log(domain,G_LOG_LEVEL_ERROR,"%s(%d) %s",file,line,expr);
    abort();
}

#include <unistd.h>
long sysconf(int name){
    if(name==_SC_HOST_NAME_MAX)return 253;
    if(name==_SC_PAGESIZE)return 4096;
    errno=EINVAL;
    return -1;
}
char* setlocale(int category,const char* locale){
    static char fixed[]="C";
    if(locale&&*locale&&strcmp(locale,"C")&&strcmp(locale,"POSIX"))return NULL;
    return fixed;
}
gint g_strcmp0(const char* a,const char* b){
    if(!a||!b)return !!a-!!b;
    return strcmp(a,b);
}
int fflush(FILE* file){return 0; /* no stdio buffering */}
