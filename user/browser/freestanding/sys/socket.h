#pragma once
#include <sys/types.h>
#include <stddef.h>
typedef unsigned socklen_t;
typedef unsigned short sa_family_t;
struct sockaddr {sa_family_t sa_family;char sa_data[14];};
#define AF_INET 2
#define SOCK_STREAM 1
#define SOCK_DGRAM 2
#define SOCK_NONBLOCK 04000
#define SOCK_CLOEXEC 02000000
#define MSG_DONTWAIT 0x40
#define MSG_NOSIGNAL 0x4000
#define SHUT_RD 0
#define SHUT_WR 1
#define SHUT_RDWR 2
#ifdef __cplusplus
extern "C" {
#endif
// Wyzar sockets require SOCK_NONBLOCK. Handles belong to this process.
int socket(int,int,int);
int bind(int,const struct sockaddr*,socklen_t);
int connect(int,const struct sockaddr*,socklen_t);
int getsockname(int,struct sockaddr*,socklen_t*);
int getpeername(int,struct sockaddr*,socklen_t*);
ssize_t send(int,const void*,size_t,int);
ssize_t recv(int,void*,size_t,int);
int shutdown(int,int);
#ifdef __cplusplus
}
#endif
