#pragma once
#include <sys/types.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
int close(int);
ssize_t read(int,void*,size_t);
ssize_t write(int,const void*,size_t);
#ifdef __cplusplus
}
#endif
