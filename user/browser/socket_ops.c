// POSIX operations used by GSocket. Wyzar descriptors are always
// nonblocking, process-local generation handles with no exec inheritance.
#include <gio/gio.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <errno.h>
#include <stdarg.h>
#include <string.h>
#include "user/native_socket.h"

static int fail(int e){errno=e;return -1;}
static int result(int r){return r<0?fail(-r):r;}
// Accept only four unambiguous decimal octets. Leave dst unchanged on failure.
int inet_pton(int family,const char* src,void* dst){
    if(family!=AF_INET)return fail(EAFNOSUPPORT);
    unsigned char address[4];
    for(unsigned i=0;i<4;++i){
        if(*src<'0'||*src>'9')return 0;
        unsigned value=*src++-'0';
        while(*src>='0'&&*src<='9'){
            if(!value)return 0;
            value=value*10+(*src++-'0');
            if(value>255)return 0;
        }
        address[i]=value;
        if(*src++!=(i==3?'\0':'.'))return 0;
    }
    memcpy(dst,address,sizeof(address));
    return 1;
}
// The WebCore guest also owns immutable page descriptors. A descriptor
// is accepted only while its process-local slot is live.
int (*browser_page_descriptor)(int);
int fcntl(int fd,int cmd,...){
    if(browser_page_descriptor && browser_page_descriptor(fd)){
        if(cmd==F_GETFD)return FD_CLOEXEC;
        if(cmd==F_GETFL)return O_RDONLY;
        if(cmd==F_SETFD){
            va_list ap;
            va_start(ap,cmd);
            int flags=va_arg(ap,int);
            va_end(ap);
            if(flags==FD_CLOEXEC)return 0;
        }
        return fail(EOPNOTSUPP);
    }
    SocketInfo info;
    if(result(native_socket_info(fd,&info))<0)return -1;
    if(cmd==F_GETFD)return FD_CLOEXEC;
    if(cmd==F_GETFL)return O_NONBLOCK|O_RDWR;
    if(cmd!=F_SETFD&&cmd!=F_SETFL)return fail(EINVAL);
    va_list ap;
    va_start(ap,cmd);
    int flags=va_arg(ap,int);
    va_end(ap);
    if(cmd==F_SETFD&&flags==FD_CLOEXEC)return 0;
    if(cmd==F_SETFL&&(flags&~O_ACCMODE)==O_NONBLOCK)return 0;
    return fail(EOPNOTSUPP);
}
gboolean g_unix_set_fd_nonblocking(int fd,gboolean nonblock,GError** error){
    if(nonblock&&fcntl(fd,F_GETFL)>=0)return TRUE;
    g_set_error_literal(error,G_IO_ERROR,nonblock?G_IO_ERROR_INVALID_ARGUMENT:G_IO_ERROR_NOT_SUPPORTED,
                        "Nonblocking sockets only");
    return FALSE;
}
int ioctl(int fd,unsigned long op,...){
    if(op!=FIONREAD)return fail(ENOTTY);
    SocketInfo info;
    if(result(native_socket_info(fd,&info))<0)return -1;
    va_list ap;
    va_start(ap,op);
    int* n=va_arg(ap,int*);
    va_end(ap);
    if(!n)return fail(EFAULT);
    *n=info.readable;
    return 0;
}
int getsockopt(int fd,int level,int option,void* dest,socklen_t* length){
    if(!dest||!length||*length<sizeof(int))return fail(EINVAL);
    SocketInfo info;
    if(result(native_socket_info(fd,&info))<0)return -1;
    if(level!=SOL_SOCKET)return fail(ENOPROTOOPT);
    int value;
    switch(option){
    case SO_TYPE:value=info.type;break;
    case SO_ERROR:value=info.error<0?-info.error:info.error;break;
    case SO_DOMAIN:value=AF_INET;break;
    case SO_PROTOCOL:value=info.type==WSOCK_STREAM?IPPROTO_TCP:IPPROTO_UDP;break;
    case SO_ACCEPTCONN:value=info.state==TcListen;break;
    case SO_KEEPALIVE:case SO_REUSEADDR:case SO_REUSEPORT:value=0;break;
    default:return fail(ENOPROTOOPT);
    }
    memcpy(dest,&value,sizeof(value));
    *length=sizeof(value);
    return 0;
}
int setsockopt(int fd,int level,int option,const void* data,socklen_t n){
    int value,current;
    socklen_t size=sizeof(current);
    if(!data||n!=sizeof(value))return fail(EINVAL);
    if(level!=SOL_SOCKET||(option!=SO_REUSEADDR&&option!=SO_REUSEPORT&&option!=SO_KEEPALIVE))
        return fail(ENOPROTOOPT);
    if(getsockopt(fd,level,option,&current,&size)<0)return -1;
    memcpy(&value,data,n);
    return value==current?0:fail(ENOPROTOOPT);
}
int listen(int fd,int backlog){return result(native_socket_listen(fd,backlog<1?1:backlog>4?4:backlog));}
static void peer(void* dst,socklen_t* size,uint32_t ip,uint16_t port){
    if(!dst)return;
    struct sockaddr_in endpoint={.sin_family=AF_INET,.sin_port=htons(port),.sin_addr={htonl(ip)}};
    memcpy(dst,&endpoint,MIN(*size,sizeof(endpoint)));
    *size=sizeof(endpoint);
}
int accept(int fd,struct sockaddr* dst,socklen_t* len){
    if(dst&&!len)return fail(EINVAL);
    uint32_t ip;
    uint16_t port;
    int n=result(native_socket_accept(fd,&ip,&port));
    if(n>=0)peer(dst,len,ip,port);
    return n;
}
static ssize_t vector_io(int fd,struct msghdr* msg,int flags,gboolean writing){
    if(!msg||msg->msg_iovlen>1024||(!msg->msg_iov&&msg->msg_iovlen))return fail(EINVAL);
    if(flags&~(MSG_DONTWAIT|(writing?MSG_NOSIGNAL:MSG_CMSG_CLOEXEC)))return fail(EOPNOTSUPP);
    if(writing&&msg->msg_controllen)return fail(EOPNOTSUPP);
    unsigned char buf[WSOCK_IO_MAX];
    unsigned size=0;
    uint32_t ip=0;
    uint16_t port=0;
    if(writing&&msg->msg_name){
        struct sockaddr_in addr;
        if(msg->msg_namelen<sizeof(addr))return fail(EINVAL);
        memcpy(&addr,msg->msg_name,sizeof(addr));
        if(addr.sin_family!=AF_INET)return fail(EAFNOSUPPORT);
        ip=ntohl(addr.sin_addr.s_addr);
        port=ntohs(addr.sin_port);
    }
    for(size_t i=0;i<msg->msg_iovlen;++i){
        struct iovec v=msg->msg_iov[i];
        if(v.iov_len&&!v.iov_base)return fail(EFAULT);
        if(writing&&v.iov_len>sizeof(buf)-size){
            SocketInfo info;
            if(result(native_socket_info(fd,&info))<0)return -1;
            if(info.type==WSOCK_DGRAM)return fail(EMSGSIZE);
        }
        unsigned n=MIN(v.iov_len,sizeof(buf)-size);
        if(writing&&n)memcpy(buf+size,v.iov_base,n);
        size+=n;
    }
    if(writing)return result(native_socket_sendto(fd,buf,size,ip,port));
    unsigned status=0;
    int n=result(native_socket_recvfrom(fd,buf,size,&ip,&port,&status));
    if(n<0)return -1;
    msg->msg_flags=status&WSOCK_TRUNC?MSG_TRUNC:0;
    msg->msg_controllen=0;
    if(port)peer(msg->msg_name,&msg->msg_namelen,ip,port);
    else msg->msg_namelen=0;
    unsigned at=0;
    for(size_t i=0;i<msg->msg_iovlen&&at<(unsigned)n;++i){
        struct iovec v=msg->msg_iov[i];
        unsigned count=MIN(v.iov_len,n-at);
        if(count)memcpy(v.iov_base,buf+at,count);
        at+=count;
    }
    return n;
}
ssize_t sendmsg(int fd,const struct msghdr* msg,int flags){
    return vector_io(fd,(struct msghdr*)msg,flags,TRUE);
}
ssize_t recvmsg(int fd,struct msghdr* msg,int flags){
    return vector_io(fd,msg,flags,FALSE);
}
