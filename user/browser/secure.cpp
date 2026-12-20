#include "user/tls/client.h"
#include "user/tls/crypto_config.h"
#include "src/core/socket_abi.h"
#include "network.h"
#include "secure.h"
#ifndef BROWSER_ROOTS_HEADER
#define BROWSER_ROOTS_HEADER "build/tls/roots.h"
#endif
#include BROWSER_ROOTS_HEADER
// Fixed addresses are required by mbedTLS. Bound the pool to one document,
// two ordinary assets and four cooperative binary downloads.
struct Slot { native_tls::Client engine; void* owner; };
static Slot slots[7];
static native_tls::BrowserTrust browserTrust;
void secure_shutdown(){browserTrust.shutdown();}
static native_tls::Client* connection(void* owner){
    if(owner)for(auto& slot:slots)if(slot.owner==owner)return &slot.engine;
    return nullptr;
}
static int send_bytes(void* socket,const unsigned char* data,size_t n){
    int r=browser_network.send(socket,data,n>4096?4096:n);
    return r==WSOCK_AGAIN?MBEDTLS_ERR_SSL_WANT_WRITE:r<0?MBEDTLS_ERR_SSL_INTERNAL_ERROR:r;
}
static int receive_bytes(void* socket,unsigned char* data,size_t n){
    int r=browser_network.receive(socket,data,n>4096?4096:n);
    return r==WSOCK_AGAIN?MBEDTLS_ERR_SSL_WANT_READ:r<0?MBEDTLS_ERR_SSL_INTERNAL_ERROR:r;
}
int secure_begin(void* owner,const char* name,void* socket){
    if(!owner||connection(owner))return native_tls::BusyError;
    for(auto& slot:slots)if(!slot.owner){
        int result=slot.engine.begin(name,tls_roots,sizeof(tls_roots),socket,send_bytes,receive_bytes,sizeof(slots)/sizeof(slots[0]),&browserTrust);
        if(!result)slot.owner=owner;
        return result;
    }
    return native_tls::BusyError;
}
void secure_close(void* owner){
    for(auto& slot:slots)if(owner&&slot.owner==owner){
        slot.engine.close();
        slot.owner=nullptr;
    }
}
int secure_valid(void* owner){
    auto* engine=connection(owner);
    return engine&&engine->verified&&!engine->error&&engine->clock_ok();
}
int secure_idle(void* owner){
    return secure_valid(owner)&&!mbedtls_ssl_check_pending(&connection(owner)->ssl);
}
int secure_step(void* owner){
    auto* engine=connection(owner);
    return !engine?native_tls::TrustError:engine->verified?0:engine->handshake();
}
int secure_read(void* owner,unsigned char* bytes,unsigned n){
    auto* engine=connection(owner);
    return engine?engine->read(bytes,n):native_tls::TrustError;
}
int secure_write(void* owner,const unsigned char* bytes,unsigned n){
    auto* engine=connection(owner);
    return engine?engine->write(bytes,n):native_tls::TrustError;
}
int secure_retry(int r){return native_tls::retry(r);}
