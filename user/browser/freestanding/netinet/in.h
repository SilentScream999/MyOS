#pragma once
#include <sys/socket.h>
#include <stdint.h>
#define IPPROTO_TCP 6
#define IPPROTO_UDP 17
#define INADDR_ANY 0u
struct in_addr {uint32_t s_addr;};
struct sockaddr_in {sa_family_t sin_family;uint16_t sin_port;struct in_addr sin_addr;char sin_zero[8];};
static inline uint32_t htonl(uint32_t v){return __builtin_bswap32(v);}
static inline uint32_t ntohl(uint32_t v){return __builtin_bswap32(v);}
static inline uint16_t htons(uint16_t v){return __builtin_bswap16(v);}
static inline uint16_t ntohs(uint16_t v){return __builtin_bswap16(v);}
