#ifndef WYZAR_TLS_STDLIB_H
#define WYZAR_TLS_STDLIB_H
#include <stddef.h>
void* calloc(size_t,size_t);
void free(void*);
void abort(void) __attribute__((noreturn));
#endif
