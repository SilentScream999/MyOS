#pragma once
#include <stdint.h>
// One progressive 8-bit 4:2:0 picture. All addresses are process virtual addresses.
// A positive return value identifies the reconstructed reference for the next P.
typedef struct WyzAvc {
    uint64_t nal, pixels, previous;
    uint32_t width,height,length,bits,number,log2_frame,qp,init_qp;
    int32_t chroma,alpha,beta;
    uint32_t filter,constrained,direct,predicted;
    uint32_t cabac,cabac_init,transform8;
} WyzAvc;
// The original x86-64 layout ended in four bytes of tail padding.
#define WYZ_AVC_V1_SIZE 88u
// Syscall 234: (0,1) probes split submission. Begin returns a ticket,
// collect returns the reference token. No user pointer survives begin.
typedef struct WyzAvcBegin { WyzAvc job; uint64_t reserved; } WyzAvcBegin;
typedef struct WyzAvcCollect { uint64_t ticket,pixels; } WyzAvcCollect;
// Collect with syscall argument 3 set to 1 preserves an unfinished ticket.
// (0,2) returns this capability. Begin with reserved=1 and collect with
// pixels=0 to retain a tiled surface. Read back on demand or release with pixels=0.
#define WYZ_AVC_SURFACES 0x41564332
typedef struct WyzAvcSurface { uint64_t ticket,pixels,capacity; } WyzAvcSurface;
#define WYZ_AVC_PENDING (-11)
#define WYZ_AVC_MAX (1024u*1024u)
