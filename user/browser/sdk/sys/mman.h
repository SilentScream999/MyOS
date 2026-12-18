#pragma once
#include <stddef.h>
#include "src/core/vm_abi.h"
#define MAP_PRIVATE 2
#define MAP_ANONYMOUS 32
#define MAP_FAILED ((void*)-1)
#define PROT_NONE 0
#define PROT_READ VM_READ
#define PROT_WRITE VM_WRITE
#define PROT_EXEC 4
#ifdef __cplusplus
extern "C" {
#endif
void* mmap(void*,size_t,int,int,int,long);
int mprotect(void*,size_t,int);
int munmap(void*,size_t);
#ifdef __cplusplus
}
#endif
