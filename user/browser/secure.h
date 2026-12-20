#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int secure_begin(void* owner,const char* name,void* socket);
void secure_close(void* owner);
void secure_shutdown(void);
int secure_step(void* owner);
int secure_read(void* owner,unsigned char*,unsigned);
int secure_write(void* owner,const unsigned char*,unsigned);
int secure_valid(void* owner);
int secure_idle(void* owner);
int secure_retry(int code);
#ifdef __cplusplus
}
#endif
