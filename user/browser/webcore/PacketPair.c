// Local SOCK_SEQPACKET transport for the two ends of a WebKit connection
// in one guest. Only immutable guest page descriptors may be attached.
#include <gio/gio.h>
#include <sys/socket.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#include <errno.h>

enum { base = 0x50000000, endpoints = 8, depth = 8, limit = 65536, attachments = 16 };
typedef struct {
    unsigned size, count;
    int handles[attachments];
    unsigned char data[];
} Packet;
typedef struct {
    int open;
    unsigned first, count;
    Packet* queue[depth];
} Endpoint;
static Endpoint ports[endpoints];
extern int (*browser_page_descriptor)(int);
extern int (*browser_local_poll)(int,int);
static int fail(int error){errno=error;return -1;}
static int local(int fd){return (unsigned)fd-base<endpoints;}
static int pollLocal(int fd,int events){
    if(!local(fd))return -1;
    Endpoint* here=&ports[fd-base];
    Endpoint* there=&ports[(fd-base)^1];
    if(!here->open)return G_IO_NVAL;
    int result=here->count ? events&G_IO_IN : 0;
    if(!there->open)return result|G_IO_HUP;
    if(there->count<depth)result|=events&G_IO_OUT;
    return result;
}
int wyzar_packet_pair(int* pair){
    for(unsigned i=0;i<endpoints;i+=2){
        if(ports[i].open||ports[i+1].open)continue;
        ports[i].open=ports[i+1].open=1;
        pair[0]=base+i;pair[1]=base+i+1;
        browser_local_poll=pollLocal;
        return 0;
    }
    return fail(EMFILE);
}
static void dispose(Packet* p){
    for(unsigned i=0;i<p->count;i++)close(p->handles[i]);
    g_free(p);
}
int __real_close(int);
int __wrap_close(int fd){
    if(!local(fd))return __real_close(fd);
    Endpoint* end=&ports[fd-base];
    if(!end->open)return fail(EBADF);
    for(unsigned i=0;i<end->count;i++)dispose(end->queue[(end->first+i)%depth]);
    *end=(Endpoint){0};
    return 0;
}
int __real_fcntl(int,int,...);
int __wrap_fcntl(int fd,int cmd,...){
    int value=0;
    if(cmd==F_SETFL||cmd==F_SETFD){
        va_list args;
        va_start(args,cmd);
        value=va_arg(args,int);
        va_end(args);
    }
    if(!local(fd))return __real_fcntl(fd,cmd,value);
    if(!ports[fd-base].open)return fail(EBADF);
    if(cmd==F_GETFD)return FD_CLOEXEC;
    if(cmd==F_GETFL)return O_NONBLOCK|O_RDWR;
    if((cmd==F_SETFD&&value==FD_CLOEXEC)||(cmd==F_SETFL&&(value&O_NONBLOCK)))return 0;
    return fail(EOPNOTSUPP);
}
int __real_getsockopt(int,int,int,void*,socklen_t*);
int __wrap_getsockopt(int fd,int level,int name,void* data,socklen_t* length){
    if(!local(fd))return __real_getsockopt(fd,level,name,data,length);
    if(!ports[fd-base].open)return fail(EBADF);
    if(level!=SOL_SOCKET||!data||!length||*length<sizeof(int))return fail(EINVAL);
    int value;
    switch(name){
    case SO_TYPE:value=SOCK_SEQPACKET;break;
    case SO_DOMAIN:value=AF_UNIX;break;
    case SO_ERROR:case SO_ACCEPTCONN:case SO_KEEPALIVE:value=0;break;
    default:return fail(ENOPROTOOPT);
    }
    memcpy(data,&value,sizeof(value));*length=sizeof(value);return 0;
}
static int address(int fd,struct sockaddr* out,socklen_t* len){
    if(!ports[fd-base].open)return fail(EBADF);
    if(!out||!len)return fail(EINVAL);
    sa_family_t family=AF_UNIX;
    memcpy(out,&family,MIN(*len,sizeof(family)));*len=sizeof(family);return 0;
}
int __real_getsockname(int,struct sockaddr*,socklen_t*);
int __real_getpeername(int,struct sockaddr*,socklen_t*);
int __wrap_getsockname(int fd,struct sockaddr* out,socklen_t* len){
    return local(fd)?address(fd,out,len):__real_getsockname(fd,out,len);
}
int __wrap_getpeername(int fd,struct sockaddr* out,socklen_t* len){
    if(!local(fd))return __real_getpeername(fd,out,len);
    return ports[(fd-base)^1].open?address(fd,out,len):fail(ENOTCONN);
}
ssize_t __real_sendmsg(int,const struct msghdr*,int);
ssize_t __wrap_sendmsg(int fd,const struct msghdr* msg,int flags){
    if(!local(fd))return __real_sendmsg(fd,msg,flags);
    if(!ports[fd-base].open)return fail(EBADF);
    Endpoint* to=&ports[(fd-base)^1];
    if(!to->open)return fail(EPIPE);
    if(to->count==depth)return fail(EAGAIN);
    if(!msg||msg->msg_name||flags&~(MSG_NOSIGNAL|MSG_DONTWAIT))return fail(EINVAL);
    size_t total=0;
    for(unsigned i=0;i<msg->msg_iovlen;i++){
        if(msg->msg_iov[i].iov_len>limit-total)return fail(EMSGSIZE);
        total+=msg->msg_iov[i].iov_len;
    }
    if(!total)return fail(EINVAL);
    Packet* p=g_try_malloc(sizeof(*p)+total);
    if(!p)return fail(ENOMEM);
    p->size=p->count=0;
    if(msg->msg_controllen){
        struct cmsghdr* c=CMSG_FIRSTHDR(msg);
        if(!c||c->cmsg_level!=SOL_SOCKET||c->cmsg_type!=SCM_RIGHTS||
           c->cmsg_len<CMSG_LEN(0)||c->cmsg_len>msg->msg_controllen||
           c->cmsg_len>CMSG_LEN(attachments*sizeof(int))||
           (c->cmsg_len-CMSG_LEN(0))%sizeof(int)||CMSG_NXTHDR((struct msghdr*)msg,c)){
            dispose(p);return fail(EINVAL);
        }
        for(size_t n=0;n<c->cmsg_len-CMSG_LEN(0);n+=sizeof(int)){
            int handle;
            memcpy(&handle,CMSG_DATA(c)+n,sizeof(handle));
            if(!browser_page_descriptor||!browser_page_descriptor(handle)){
                dispose(p);return fail(EBADF);
            }
            int copy=dup(handle);
            if(copy<0){dispose(p);return -1;}
            p->handles[p->count++]=copy;
        }
    }
    for(unsigned i=0;i<msg->msg_iovlen;i++){
        memcpy(p->data+p->size,msg->msg_iov[i].iov_base,msg->msg_iov[i].iov_len);
        p->size+=msg->msg_iov[i].iov_len;
    }
    to->queue[(to->first+to->count++)%depth]=p;
    return total;
}
ssize_t __real_recvmsg(int,struct msghdr*,int);
ssize_t __wrap_recvmsg(int fd,struct msghdr* msg,int flags){
    if(!local(fd))return __real_recvmsg(fd,msg,flags);
    Endpoint* end=&ports[fd-base];
    if(!end->open)return fail(EBADF);
    if(!msg||flags&~(MSG_DONTWAIT|MSG_CMSG_CLOEXEC))return fail(EINVAL);
    if(!end->count)return ports[(fd-base)^1].open?fail(EAGAIN):0;
    Packet* p=end->queue[end->first];
    end->first=(end->first+1)%depth;--end->count;
    size_t copied=0;
    for(unsigned i=0;i<msg->msg_iovlen&&copied<p->size;i++){
        size_t n=MIN(p->size-copied,msg->msg_iov[i].iov_len);
        memcpy(msg->msg_iov[i].iov_base,p->data+copied,n);copied+=n;
    }
    msg->msg_flags=copied<p->size?MSG_TRUNC:0;
    size_t bytes=sizeof(int)*p->count;
    if(bytes&&msg->msg_control&&msg->msg_controllen>=CMSG_SPACE(bytes)){
        msg->msg_controllen=CMSG_SPACE(bytes);
        memset(msg->msg_control,0,msg->msg_controllen);
        struct cmsghdr* c=CMSG_FIRSTHDR(msg);
        c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(bytes);
        memcpy(CMSG_DATA(c),p->handles,bytes);
        p->count=0;
    }else{
        if(bytes)msg->msg_flags|=MSG_CTRUNC;
        msg->msg_controllen=0;
    }
    dispose(p);
    return copied;
}
