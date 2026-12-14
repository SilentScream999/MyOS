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
#define NET_DETAILS 6u
#define NET_DHCP 7u
#define NET_DNS_SERVER 8u
#define NET_RESOLVE 9u
#define NET_UDP_OPEN 10u
#define NET_UDP_SEND 11u
#define NET_UDP_RECV 12u
#define NET_UDP_CLOSE 13u
#define NET_PROFILE_GET 14u
#define NET_PROFILE_SAVE 15u
#define NET_PROFILE_VERSION 1u
#define NET_PROFILE_SAVED 1u
#define NET_PROFILE_INVALID 2u
#define NET_PROFILE_VOLATILE 4u
#define NET_UDP_MAX 1200u
#define NET_UDP_SLOTS 8u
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
// New actions leave the original status/request layouts unchanged.
typedef struct NetworkDetails {
    uint32_t automatic,dhcp_state,dns_server,lease_seconds;
    uint32_t renew_seconds,rebind_seconds,dns_queries,dns_cache_hits;
    uint32_t udp_dropped,udp_queued,configuration_generation,reserved;
} NetworkDetails;
typedef struct NetworkDatagram {
    // OPEN writes handle/port. SEND uses address/port as the destination;
    // RECV writes them as the source. RECV returns 1 even for length zero.
    uint32_t handle,address;
    uint16_t port,length;
    uint32_t reserved;
    uint8_t data[NET_UDP_MAX];
} NetworkDatagram;

// One adapter's desired boot profile. DHCP ignores the retained static fields.
// SAVE takes flags=0; GET reports saved/invalid-file/session-only status in flags.
typedef struct NetworkProfile {
    uint32_t version,automatic,address,mask,gateway,dns_server,flags;
} NetworkProfile;
#endif
