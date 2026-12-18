#pragma once
#include <stdint.h>
#include <stddef.h>

// Optional browser backend. The download tool retains the native default.
// All socket ownership stays with Download, including failed connects.
typedef struct {
    int (*connect)(void** stream,uint32_t fd,uint32_t address,uint16_t port);
    int (*send)(void* stream,const unsigned char*,unsigned);
    int (*receive)(void* stream,unsigned char*,unsigned);
    void (*detach)(void* stream);
    unsigned (*request)(char*,unsigned,const char*,const char*,unsigned,int);
    int (*headers)(const char*,unsigned,unsigned,int,int,uint64_t);
} HttpsTransport;
