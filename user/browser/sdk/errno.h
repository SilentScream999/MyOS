#pragma once
#ifdef __cplusplus
extern "C"
#endif
int* __errno_location(void);
#define errno (*__errno_location())
#define EPERM 1
#define ESRCH 3
#define EBADF 9
#define EFAULT 14
#define EMSGSIZE 90
#define EPROTONOSUPPORT 93
#define EOPNOTSUPP 95
#define EAFNOSUPPORT 97
#define ENOTCONN 107
#define EINPROGRESS 115
#define EWOULDBLOCK EAGAIN
#define EAGAIN 11
#define ENOMEM 12
#define EACCES 13
#define EBUSY 16
#define EINVAL 22
#define ERANGE 34
#define EDEADLK 35
#define ENOSYS 38
#define ETIMEDOUT 110
