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
