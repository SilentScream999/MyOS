#include "user/tls/client.h"
#include "user/tls/crypto_config.h"
#include "src/core/socket_abi.h"
#include "network.h"
#include "secure.h"
#ifndef BROWSER_ROOTS_HEADER
#define BROWSER_ROOTS_HEADER "build/tls/roots.h"
#endif
#include BROWSER_ROOTS_HEADER
// PSA and the bounded TLS arena are shared by one client per process.
// mbedTLS retains addresses of its config and BIO. Never move this object.
static native_tls::Client engine;
static void* active;
static int send_bytes(void* socket,const unsigned char* data,size_t n){
    int r=browser_network.send(socket,data,n>4096?4096:n);
    return r==WSOCK_AGAIN?MBEDTLS_ERR_SSL_WANT_WRITE:r<0?MBEDTLS_ERR_SSL_INTERNAL_ERROR:r;
}
static int receive_bytes(void* socket,unsigned char* data,size_t n){
    int r=browser_network.receive(socket,data,n>4096?4096:n);
    return r==WSOCK_AGAIN?MBEDTLS_ERR_SSL_WANT_READ:r<0?MBEDTLS_ERR_SSL_INTERNAL_ERROR:r;
}
int secure_begin(void* owner,const char* name,void* socket){
    if(active)return native_tls::BusyError;
    int r=engine.begin(name,tls_roots,sizeof(tls_roots),socket,send_bytes,receive_bytes);
    if(!r)active=owner;
    return r;
}
void secure_close(void* owner){
    if(active==owner){engine.close();active=nullptr;}
}
int secure_valid(void* owner){
    return active==owner&&engine.verified&&!engine.error&&engine.clock_ok();
}
int secure_idle(void* owner){
    return secure_valid(owner)&&!mbedtls_ssl_check_pending(&engine.ssl);
}
int secure_step(void* owner){
    return active!=owner?native_tls::TrustError:engine.verified?0:engine.handshake();
}
int secure_read(void* owner,unsigned char* bytes,unsigned n){
    return active==owner?engine.read(bytes,n):native_tls::TrustError;
}
int secure_write(void* owner,const unsigned char* bytes,unsigned n){
    return active==owner?engine.write(bytes,n):native_tls::TrustError;
}
int secure_retry(int r){return native_tls::retry(r);}
