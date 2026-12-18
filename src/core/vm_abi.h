#pragma once
#define SYS_PRIVATE_VM 243u
#define VM_READ 1u
#define VM_WRITE 2u
#define VM_RELEASE 4u
#define VM_QUERY 8u
#define VM_BASE 0x10000000000ull
#define VM_BYTES (32ull*1024*1024)
