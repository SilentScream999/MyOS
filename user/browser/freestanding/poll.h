#pragma once
typedef unsigned long nfds_t;
struct pollfd {int fd;short events,revents;};
#define POLLIN 1
#define POLLOUT 4
#define POLLERR 8
#define POLLHUP 16
#define POLLNVAL 32
#ifdef __cplusplus
extern "C"
#endif
int poll(struct pollfd*,nfds_t,int);
