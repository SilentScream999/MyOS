#ifndef WYZAR_NATIVE_SOCKET_H
#define WYZAR_NATIVE_SOCKET_H
#include "src/core/socket_abi.h"
// IPv4 addresses and ports are numeric host-order values (10.0.2.2 = 0x0a000202).
// Descriptors belong to the calling task and use a separate namespace from files.
static inline SocketRequest native_socket_request(uint32_t descriptor){
    SocketRequest r;volatile uint8_t* p=(volatile uint8_t*)&r;
    for(unsigned i=0;i<sizeof(r);++i)p[i]=0;r.descriptor=descriptor;return r;
}
static inline int64_t native_socket_call(unsigned action,SocketRequest* r){
    int64_t result;__asm__ volatile("syscall":"=a"(result):"a"((uint64_t)SYS_SOCKET),"D"((uint64_t)action),"S"((uint64_t)r),"d"((uint64_t)sizeof(*r)):"rcx","r11","memory");return result;
}
static inline int64_t native_socket_open(unsigned type){SocketRequest r=native_socket_request(0);r.type=type;return native_socket_call(WSOCK_CREATE,&r);}
static inline int native_socket_bind(uint32_t fd,uint32_t address,uint16_t port){SocketRequest r=native_socket_request(fd);r.address=address;r.port=port;return (int)native_socket_call(WSOCK_BIND,&r);}
static inline int native_socket_connect(uint32_t fd,uint32_t address,uint16_t port){SocketRequest r=native_socket_request(fd);r.address=address;r.port=port;return (int)native_socket_call(WSOCK_CONNECT,&r);}
static inline int native_socket_listen(uint32_t fd,unsigned backlog){SocketRequest r=native_socket_request(fd);r.count=backlog;return (int)native_socket_call(WSOCK_LISTEN,&r);}
static inline int64_t native_socket_accept(uint32_t fd,uint32_t* address,uint16_t* port){SocketRequest r=native_socket_request(fd);int64_t result=native_socket_call(WSOCK_ACCEPT,&r);
    if(result>=0){if(address)*address=r.address;if(port)*port=r.port;}return result;}
static inline int native_socket_sendto(uint32_t fd,const void* data,unsigned length,uint32_t address,uint16_t port){
    SocketRequest r=native_socket_request(fd);r.buffer=(uint64_t)data;r.length=length;r.address=address;r.port=port;return (int)native_socket_call(WSOCK_SEND,&r);}
static inline int native_socket_send(uint32_t fd,const void* data,unsigned length){return native_socket_sendto(fd,data,length,0,0);}
static inline int native_socket_recvfrom(uint32_t fd,void* data,unsigned length,uint32_t* address,uint16_t* port,unsigned* flags){
    SocketRequest r=native_socket_request(fd);r.buffer=(uint64_t)data;r.length=length;int result=(int)native_socket_call(WSOCK_RECV,&r);
    if(result>=0){if(address)*address=r.address;if(port)*port=r.port;if(flags)*flags=r.flags;}return result;}
static inline int native_socket_recv(uint32_t fd,void* data,unsigned length){return native_socket_recvfrom(fd,data,length,0,0,0);}
static inline int native_socket_shutdown(uint32_t fd,unsigned how){SocketRequest r=native_socket_request(fd);r.how=how;return (int)native_socket_call(WSOCK_SHUTDOWN,&r);}
static inline int native_socket_close(uint32_t fd){SocketRequest r=native_socket_request(fd);return (int)native_socket_call(WSOCK_CLOSE,&r);}
static inline int native_socket_info(uint32_t fd,SocketInfo* info){SocketRequest r=native_socket_request(fd);r.buffer=(uint64_t)info;r.length=sizeof(*info);return (int)native_socket_call(WSOCK_INFO,&r);}
static inline int native_socket_poll(SocketPoll* entries,unsigned count){SocketRequest r=native_socket_request(0);r.buffer=(uint64_t)entries;r.count=count;return (int)native_socket_call(WSOCK_POLL,&r);}
// Optional cooperative wait. The syscall itself never blocks or pins its stack.
static inline int native_socket_wait(SocketPoll* entries,unsigned count,unsigned timeout_ms){
    for(;;){int ready=native_socket_poll(entries,count);if(ready||!timeout_ms)return ready;
        uint64_t ms=timeout_ms<10?timeout_ms:10,result;
        __asm__ volatile("syscall":"=a"(result):"a"((uint64_t)35),"D"(ms):"rcx","r11","memory");timeout_ms-=(unsigned)ms;
    }
}
#endif
