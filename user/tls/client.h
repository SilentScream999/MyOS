#ifndef WYZAR_TLS_CLIENT_H
#define WYZAR_TLS_CLIENT_H
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "user/tls/platform.h"
#include <psa/crypto.h>
#include <psa/crypto_extra.h>
#include <mbedtls/psa_util.h>

namespace native_tls {
enum {ClockError=-0x10001,TrustError=-0x10002,EntropyError=-0x10003,BusyError=-0x10004};
inline bool retry(int result){return result==MBEDTLS_ERR_SSL_WANT_READ||result==MBEDTLS_ERR_SSL_WANT_WRITE;}
// Cooperative clients share PSA on the browser event thread. Each
// client still owns its TLS state and verification result.
inline unsigned crypto_owned=0;
// Only the browser opts into retaining its immutable compiled-in roots.
// Keep PSA available for the lifetime of any parsed public keys.
inline bool trust_loaded=false;
inline void release_crypto_if_idle(){
    if(!crypto_owned&&!trust_loaded)mbedtls_psa_crypto_free();
}
struct BrowserTrust {
    mbedtls_x509_crt chain{};
    const unsigned char* bundle=nullptr;
    size_t bytes=0;
    bool load(const unsigned char* roots,size_t length){
        if(bundle)return bundle==roots&&bytes==length;
        if(trust_loaded)return false;
        mbedtls_x509_crt_init(&chain);
        if(mbedtls_x509_crt_parse(&chain,roots,length)!=0||!chain.raw.p){
            mbedtls_x509_crt_free(&chain);
            return false;
        }
        bundle=roots;bytes=length;trust_loaded=true;
        return true;
    }
    void shutdown(){
        if(!bundle||crypto_owned)return;
        mbedtls_x509_crt_free(&chain);
        bundle=nullptr;bytes=0;trust_loaded=false;
        release_crypto_if_idle();
    }
};
struct Client {
    mbedtls_ssl_context ssl{};mbedtls_ssl_config config{};mbedtls_x509_crt trust{};
    bool initialized=false,owns_crypto=false,verified=false;uint32_t generation=0,verify_flags=0;int error=0;
    void close(){
        if(initialized){mbedtls_ssl_free(&ssl);mbedtls_ssl_config_free(&config);mbedtls_x509_crt_free(&trust);initialized=false;}
        if(owns_crypto){--crypto_owned;release_crypto_if_idle();owns_crypto=false;}verified=false;
    }
    int fail(int result){error=result;verified=false;return result;}
    bool clock_ok(){PlatformClockInfo info{};return wyzar_tls_clock(&info)==0&&(info.flags&PLATFORM_CLOCK_UTC_VALID)&&info.generation==generation;}
    int begin(const char* hostname,const unsigned char* roots,size_t root_bytes,void* context,
              int (*send)(void*,const unsigned char*,size_t),int (*receive)(void*,unsigned char*,size_t),unsigned slots=1,BrowserTrust* shared=nullptr){
        close();error=0;verify_flags=0;PlatformClockInfo info{};
        if(wyzar_tls_clock(&info)<0||!(info.flags&PLATFORM_CLOCK_UTC_VALID))return fail(ClockError);
        generation=info.generation;
        if(!hostname||!hostname[0]||!roots||!root_bytes||root_bytes>262144||roots[root_bytes-1]!=0||!send||!receive)return fail(TrustError);
        unsigned length=0;for(;hostname[length];++length)if(length>=253||(unsigned char)hostname[length]<=32||(unsigned char)hostname[length]>=127)return fail(TrustError);
        if(crypto_owned>=slots)return fail(BusyError);
        ++crypto_owned;owns_crypto=true;
        if(crypto_owned==1&&psa_crypto_init()!=PSA_SUCCESS){close();return fail(EntropyError);}
        mbedtls_ssl_init(&ssl);mbedtls_ssl_config_init(&config);mbedtls_x509_crt_init(&trust);initialized=true;
        if(shared ? !shared->load(roots,root_bytes)
                  : (mbedtls_x509_crt_parse(&trust,roots,root_bytes)!=0||!trust.raw.p)){
            close();return fail(TrustError);
        }
        int result=mbedtls_ssl_config_defaults(&config,MBEDTLS_SSL_IS_CLIENT,MBEDTLS_SSL_TRANSPORT_STREAM,MBEDTLS_SSL_PRESET_DEFAULT);
        if(result){close();return fail(result);}
        mbedtls_ssl_conf_authmode(&config,MBEDTLS_SSL_VERIFY_REQUIRED);
        mbedtls_ssl_conf_ca_chain(&config,shared?&shared->chain:&trust,nullptr);
        mbedtls_ssl_conf_min_tls_version(&config,MBEDTLS_SSL_VERSION_TLS1_2);
        mbedtls_ssl_conf_max_tls_version(&config,MBEDTLS_SSL_VERSION_TLS1_3);
        static const char* protocols[]={"http/1.1",nullptr};
        if((result=mbedtls_ssl_conf_alpn_protocols(&config,protocols))||
           (result=mbedtls_ssl_setup(&ssl,&config))||(result=mbedtls_ssl_set_hostname(&ssl,hostname))){close();return fail(result);}
        mbedtls_ssl_set_bio(&ssl,context,send,receive,nullptr);return 0;
    }
    int handshake(){
        if(!initialized||error)return error?error:fail(TrustError);
        if(!clock_ok())return fail(ClockError);
        int result=mbedtls_ssl_handshake(&ssl);if(retry(result))return 1;
        verify_flags=mbedtls_ssl_get_verify_result(&ssl);
        if(result)return fail(result);
        if(verify_flags||!clock_ok())return fail(verify_flags?MBEDTLS_ERR_X509_CERT_VERIFY_FAILED:ClockError);
        verified=true;return 0;
    }
    int write(const unsigned char* bytes,size_t size){
        if(error||!verified)return error?error:fail(TrustError);if(!clock_ok())return fail(ClockError);
        int result=mbedtls_ssl_write(&ssl,bytes,size);return result<0&&!retry(result)?fail(result):result;
    }
    int read(unsigned char* bytes,size_t size){
        if(error||!verified)return error?error:fail(TrustError);if(!clock_ok())return fail(ClockError);
        int result=mbedtls_ssl_read(&ssl,bytes,size);return result<0&&!retry(result)&&result!=MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY?fail(result):result;
    }
};
}
#endif
