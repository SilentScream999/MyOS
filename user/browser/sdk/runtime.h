#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
void* malloc(size_t);
void* calloc(size_t,size_t);
void* realloc(void*,size_t);
void free(void*);
int64_t time(int64_t*);
int atexit(void (*)(void));
int atoi(const char*);
int strncasecmp(const char*,const char*,size_t);
void* memmem(const void*,size_t,const void*,size_t);
int getentropy(void*,size_t);
#ifdef __cplusplus
}
#endif
