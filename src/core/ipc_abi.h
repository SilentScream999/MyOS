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
// One-way page worker profile. No surface sharing or channel creation.
#define IPC_RESTRICT_PAGE 7u
#define IPC_PAGE_HEAP_BYTES (8ull*1024*1024)
#define IPC_PAGE_TURN_MS 3000u
#define IPC_MAX_PIXELS (1024u*1024u)
typedef struct {
    uint64_t address;
    uint32_t width,height;
} IpcSurface;
