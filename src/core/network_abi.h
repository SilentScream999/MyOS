#ifndef WYZAR_NETWORK_ABI_H
#define WYZAR_NETWORK_ABI_H
#include <stdint.h>
#define SYS_NETWORK 239u
#define NET_INFO 0u
#define NET_CONFIG 1u
#define NET_PING 2u
#define NET_TCP 3u
#define NET_READ 4u
#define NET_CANCEL 5u
#define NET_RESPONSE_MAX 4096u
// IPv4 values use network significance (10.0.2.15 == 0x0a00020f).
typedef struct NetworkRequest {
    uint32_t address,mask,gateway,destination;
    uint16_t port,length;
    uint32_t reserved;
    char data[256];
} NetworkRequest;
typedef struct NetworkInfo {
    uint32_t available,link,address,mask,gateway,state,operation,error;
    uint32_t received_bytes,elapsed_ms;
    uint64_t rx_packets,tx_packets,dropped;
    uint8_t mac[6],reserved[2];
} NetworkInfo;
#endif
