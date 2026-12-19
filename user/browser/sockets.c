// Nonblocking IPv4 subset. Native socket handles are distinct from file
// numbers, and native endpoints store numeric IPv4 addresses in host order.
#include <netinet/in.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include "user/native_socket.h"
#include "user/native_platform.h"

static int fail(int code){errno=code;return -1;}
static int result(int r){return r<0?fail(-r):r;}
int socket(int family,int type,int protocol){
    if(family!=AF_INET)return fail(EAFNOSUPPORT);
    if(!(type&SOCK_NONBLOCK))return fail(EOPNOTSUPP);
    type&=~(SOCK_NONBLOCK|SOCK_CLOEXEC);
    if(type!=SOCK_STREAM&&type!=SOCK_DGRAM)return fail(EPROTONOSUPPORT);
    if(protocol&&protocol!=(type==SOCK_STREAM?IPPROTO_TCP:IPPROTO_UDP))
        return fail(EPROTONOSUPPORT);
    return result(native_socket_open(type));
}
static int endpoint(int fd,const struct sockaddr* addr,socklen_t len,int remote){
    if(!addr)return fail(EFAULT);
    struct sockaddr_in in;
    if(len<sizeof(in))return fail(EINVAL);
    memcpy(&in,addr,sizeof(in));
    if(in.sin_family!=AF_INET)return fail(EAFNOSUPPORT);
    uint32_t ip=ntohl(in.sin_addr.s_addr);
    uint16_t port=ntohs(in.sin_port);
    return result(remote?native_socket_connect(fd,ip,port):native_socket_bind(fd,ip,port));
}
int connect(int fd,const struct sockaddr* addr,socklen_t len){return endpoint(fd,addr,len,1);}
int bind(int fd,const struct sockaddr* addr,socklen_t len){return endpoint(fd,addr,len,0);}
static int name(int fd,struct sockaddr* addr,socklen_t* len,int remote){
    if(!addr||!len)return fail(EFAULT);
    SocketInfo info;
    if(result(native_socket_info(fd,&info))<0)return -1;
    if(remote&&(!info.remote_port||(info.type==WSOCK_STREAM&&
        (info.state==TcSynSent||info.state==TcError))))return fail(ENOTCONN);
    struct sockaddr_in in={.sin_family=AF_INET};
    in.sin_addr.s_addr=htonl(remote?info.remote_address:info.local_address);
    in.sin_port=htons(remote?info.remote_port:info.local_port);
    memcpy(addr,&in,*len<sizeof(in)?*len:sizeof(in));
    *len=sizeof(in);
    return 0;
}
int getsockname(int fd,struct sockaddr* addr,socklen_t* len){return name(fd,addr,len,0);}
int getpeername(int fd,struct sockaddr* addr,socklen_t* len){return name(fd,addr,len,1);}
ssize_t send(int fd,const void* buf,size_t n,int flags){
    if(flags&~(MSG_DONTWAIT|MSG_NOSIGNAL))return fail(EOPNOTSUPP);
    if(n>WSOCK_IO_MAX){
        SocketInfo info;
        if(result(native_socket_info(fd,&info))<0)return -1;
        if(info.type==WSOCK_DGRAM)return fail(EMSGSIZE);
        n=WSOCK_IO_MAX;
    }
    return result(native_socket_send(fd,buf,n));
}
ssize_t recv(int fd,void* buf,size_t n,int flags){
    if(flags&~MSG_DONTWAIT)return fail(EOPNOTSUPP);
    return result(native_socket_recv(fd,buf,n>WSOCK_IO_MAX?WSOCK_IO_MAX:n));
}
int shutdown(int fd,int how){return result(native_socket_shutdown(fd,how));}
#ifndef WYZAR_WEBCORE_RUNTIME
int close(int fd){return result(native_socket_close(fd));}
ssize_t read(int fd,void* buf,size_t n){return recv(fd,buf,n,0);}
ssize_t write(int fd,const void* buf,size_t n){
    if(fd==1||fd==2)return result(native_platform_call(1,fd,(uintptr_t)buf,n));
    return send(fd,buf,n,0);
}
#endif
