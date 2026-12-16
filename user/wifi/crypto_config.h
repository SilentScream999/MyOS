#ifndef WYZAR_WIFI_CRYPTO_CONFIG_H
#define WYZAR_WIFI_CRYPTO_CONFIG_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
void* wyzar_wifi_calloc(size_t,size_t);
void wyzar_wifi_free(void*);
#ifdef __cplusplus
}
#endif
#define MBEDTLS_CONFIG_VERSION 0x04000000
#define TF_PSA_CRYPTO_CONFIG_VERSION 0x01000000
#define MBEDTLS_PSA_CRYPTO_C
#define MBEDTLS_PSA_DRIVER_GET_ENTROPY
#define MBEDTLS_CTR_DRBG_C
#define MBEDTLS_PLATFORM_C
#define MBEDTLS_PLATFORM_MEMORY
#define MBEDTLS_PLATFORM_NO_STD_FUNCTIONS
#define MBEDTLS_PLATFORM_CALLOC_MACRO wyzar_wifi_calloc
#define MBEDTLS_PLATFORM_FREE_MACRO wyzar_wifi_free
#define MBEDTLS_HAVE_ASM
#define MBEDTLS_AESNI_C
#define MBEDTLS_PSA_KEY_SLOT_COUNT 8
#define PSA_WANT_ALG_SHA_1 1
#define PSA_WANT_ALG_SHA_256 1
#define PSA_WANT_ALG_HMAC 1
#define PSA_WANT_ALG_PBKDF2_HMAC 1
#define PSA_WANT_ALG_ECB_NO_PADDING 1
#define PSA_WANT_ALG_CCM 1
#define PSA_WANT_KEY_TYPE_AES 1
#define PSA_WANT_KEY_TYPE_HMAC 1
#define PSA_WANT_KEY_TYPE_DERIVE 1
#define PSA_WANT_KEY_TYPE_PASSWORD 1
#endif
