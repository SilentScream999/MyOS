#pragma once
#include "user/tls/transport.h"
#ifdef __cplusplus
extern "C" {
#endif
extern const HttpsTransport browser_network;
extern const HttpsTransport browser_resources, browser_public_data;
typedef struct {
    const char* bytes;
    const char* headers;
    unsigned size,header_size;
    char url[2049];
} BrowserReply;
typedef struct {
    int (*step)(int first,BrowserReply*);
    void (*cancel)(void);
    void (*finish)(int ok,const void*,size_t);
} BrowserFetch;
void browser_session_init(BrowserFetch);
int browser_session_begin(const char* url);
int browser_session_form(const char* url,const char* body);
void browser_session_cancel(void);
void browser_session_tick(void);
void browser_session_shutdown(void);
#ifdef __cplusplus
}
#endif
