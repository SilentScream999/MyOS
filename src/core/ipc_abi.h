#pragma once
#include <stdint.h>
#define SYS_IPC 244u
#define IPC_SPAWN 0u
#define IPC_SEND 1u
#define IPC_RECV 2u
#define IPC_CLOSE 3u
#define IPC_MAX 2048u
#define IPC_AGAIN (-11)
#define IPC_CLOSED (-32)
#define IPC_BAD_PEER (-9)
#define IPC_BAD_ADDRESS (-14)
#define IPC_INVALID (-22)
#define IPC_SIZE (-90)

// ABI 44. Tight rows of 32-bit BGRA pixels. Publish transfers the entire
// page-rounded allocation to the channel. Acquire maps it into the parent.
#define IPC_PUBLISH 4u
#define IPC_ACQUIRE 5u
#define IPC_RESTRICT_SELF 6u
// One-way worker profiles. Op 8 is reserved for the WebKit page worker.
#define IPC_RESTRICT_PAGE 7u
#define IPC_RESTRICT_WEBCORE 8u
// Two outstanding channel-local descriptors per direction. A successful
// offer unmaps the sender's pages. Take consumes the descriptor once.
#define IPC_OFFER_RESOURCE 9u
#define IPC_TAKE_RESOURCE 10u
#define IPC_OFFER_REPLY 11u
#define IPC_TAKE_REPLY 12u
#define IPC_RESOURCE_LIMIT (512u*1024u)
typedef struct {
    uint64_t address;
    uint32_t bytes,tag;
} IpcResource;
#define IPC_WEBCORE_HEAP_BYTES (256ull*1024*1024)
#define IPC_PAGE_HEAP_BYTES (8ull*1024*1024)
#define IPC_PAGE_TURN_MS 3000u
#define IPC_WEBCORE_TURN_MS 12000u
#define IPC_MAX_PIXELS (1024u*1024u)
#define IPC_WEBCORE_MAX_PIXELS (1440u*1024u)
typedef struct {
    uint64_t address;
    uint32_t width,height;
} IpcSurface;
