#pragma once
// The ELF loader and user-side stack bounds queries must agree.
#define ELF_STACK_TOP 0x00007FFF00000000ULL
#define ELF_STACK_BYTES (128ull*1024)
#define SYS_PRIVATE_VM 243u
#define VM_READ 1u
#define VM_WRITE 2u
#define VM_RELEASE 4u
#define VM_QUERY 8u
#define VM_BASE 0x10000000000ull
#define VM_BYTES (32ull*1024*1024)
