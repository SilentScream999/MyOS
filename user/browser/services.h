#pragma once
#include <stdint.h>
#include <stddef.h>
void* browser_lookup(const char*);
int browser_lookup_result(void*,uint32_t*);
void browser_lookup_close(void*);
int browser_secure_start(void**,const char*,uint16_t);
int browser_secure_handshake(void*);
int browser_secure_io(void*,void*,unsigned,int);
void cookies_clear(void);
#define COOKIE_SNAPSHOT_BYTES (32u*1304u)
void cookies_export(void*,uint64_t);
int cookies_import(const void*,uint64_t);
void cookies_store(const char*,uint16_t,const char*,const char*,uint64_t);
unsigned cookies_get(const char*,uint16_t,const char*,uint64_t,char*,unsigned);
