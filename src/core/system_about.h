#ifndef WYZAR_SYSTEM_ABOUT_H
#define WYZAR_SYSTEM_ABOUT_H
#include <stdint.h>
// Read-only fixed-size snapshot. No addresses, credentials or machine identifiers.
constexpr unsigned SYS_SYSTEM_ABOUT=245;
constexpr unsigned SYSTEM_ABOUT_VERSION=1;
enum AboutFirmware : uint32_t { ABOUT_FW_UNKNOWN, ABOUT_FW_BIOS, ABOUT_FW_UEFI32, ABOUT_FW_UEFI64 };
struct SystemAbout {
    uint32_t version,abi,firmware,reserved;
    uint64_t usable_ram_bytes,uptime_ms;
    char cpu[49],build[32];
    uint8_t reserved_tail[7];
};
static_assert(sizeof(SystemAbout)==120);
#endif
