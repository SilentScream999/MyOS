#pragma once
#include <stdint.h>
#include <stddef.h>

// Optional browser backend. The download tool retains the native default.
// A successful or pending connect transfers descriptor cleanup to detach.
typedef struct {
    int (*connect)(void** stream,uint32_t* fd,uint32_t address,uint16_t port);
    int (*connected)(void* stream);
    int (*send)(void* stream,const unsigned char*,unsigned);
    int (*receive)(void* stream,unsigned char*,unsigned);
    void (*detach)(void* stream);
    unsigned (*request)(char*,unsigned,const char*,const char*,unsigned,int);
    int (*headers)(const char*,unsigned,unsigned,int,int,uint64_t);
    void* (*lookup)(const char*);
    int (*resolved)(void*,uint32_t*);
    void (*cancel_lookup)(void*);
    int (*start_tls)(void**,const char*,uint16_t);
    int (*handshake)(void*);
    int (*secure_io)(void*,void*,unsigned,int);
    int (*valid)(void*);
    int (*idle)(void*);
    int (*response)(const char*,uint16_t,const char*,const char*,unsigned);
    unsigned (*cors_request)(char*,unsigned,const char*,const char*,unsigned,int,const char*);
} HttpsTransport;
