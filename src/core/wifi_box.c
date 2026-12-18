#include "tf_psa_crypto_common.h"
#include "mbedtls/private/chachapoly.h"
int mbedtls_ct_memcmp(const void* a,const void* b,size_t n){
    unsigned diff=0;
    while(n){--n;diff|=((const volatile unsigned char*)a)[n]^((const volatile unsigned char*)b)[n];}
    return (int)diff;
}
void mbedtls_platform_zeroize(void* data,size_t n){
    while(n)((volatile unsigned char*)data)[--n]=0;
}
int wifi_box(int encrypt,const unsigned char* key,const unsigned char* nonce,
             const unsigned char* input,unsigned char* output,unsigned len,unsigned char* tag){
    static const unsigned char domain[]="WyzarOS WPA2 profiles v1";
    mbedtls_chachapoly_context ctx;
    mbedtls_chachapoly_init(&ctx);
    int rc=mbedtls_chachapoly_setkey(&ctx,key);
    if(!rc)rc=encrypt?
        mbedtls_chachapoly_encrypt_and_tag(&ctx,len,nonce,domain,sizeof(domain),input,output,tag):
        mbedtls_chachapoly_auth_decrypt(&ctx,len,nonce,domain,sizeof(domain),tag,input,output);
    mbedtls_chachapoly_free(&ctx);
    if(rc)mbedtls_platform_zeroize(output,len);
    return rc;
}
