#pragma once
#include "gpu_cmds.h"

// One boot-time submission at a time. The CPU only seeds zero. A passed
// sequence comparison alone would also accept unrelated larger values.
static unsigned gpu_vcs_test(GpuRing& ring, uint32_t base) {
    *ring.fence_cpu=0;
    gpu_clflush_nofence(ring.fence_cpu,4);
    gpu_mfence();
    unsigned step=gpu_ring_hw_start(&ring,base);
    if(step)return step;
    ring.seqno=0x56435330; // VCS1, VCS2
    for(unsigned i=0;i<2;++i){
        uint32_t expected;
        if(!gpu_emit_fence(&ring,&expected,i==0))return 5+i*3;
        gpu_ring_commit(&ring);
        if(!gpu_fence_wait(&ring,expected))return 6+i*3;
        if(*ring.fence_cpu!=expected)return 7+i*3;
    }
    return 0;
}
