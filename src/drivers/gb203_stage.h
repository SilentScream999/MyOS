#pragma once
#include "gb203_boot.h"

namespace nvidia::fw {
// Until commit, all pages belong to the CPU and every failure unwinds.
struct Storage {
    uint64_t pa = 0, count = 0;
    Storage() = default;
    Storage(const Storage&) = delete;
    ~Storage() { if (pa) free_phys_pages(pa,count); }
    uint8_t* allocate(uint64_t bytes) {
        count = (bytes+4095)/4096;
        pa = try_alloc_phys_pages(count);
        return pa ? reinterpret_cast<uint8_t*>(pa+HHDM) : nullptr;
    }
};

// Plain zero-initialized storage: this kernel does not run global constructors.
// Only host-owned allocations can be returned. A future device submission
// must transition out of host_owned *before* publishing any address.
enum class Ownership : uint8_t { empty, host_owned, device_owned, quarantined };
struct Session {
    Ownership owner;
    Span allocations[5];
    BootMap map;
    Layout layout;
    unsigned video_mib;
    bool remapping_advertised;

    bool discard() {
        if (owner!=Ownership::host_owned) return false;
        for (auto r: allocations) free_phys_pages(r.base,r.bytes/4096);
        *this={};
        return true;
    }
    void timeout() {
        if (owner==Ownership::device_owned) owner=Ownership::quarantined;
        else if (owner==Ownership::host_owned) discard();
    }
};
static Session session{};

static bool retained_valid() {
    if (session.owner!=Ownership::host_owned || !session.map.valid()) return false;
    const auto& m=session.map;
    const auto& a=session.allocations;
    if (a[0].base+4096!=m.fmc.base || a[1].base+4096!=m.loader.base ||
        a[2].base+4096!=m.image.base || a[3].base!=m.radix.base || a[4].base!=m.block.base)
        return false;
    const auto* pt=reinterpret_cast<const uint64_t*>(HHDM+m.radix.base);
    const auto* b=reinterpret_cast<const BootBlock*>(HHDM+m.block.base);
    return verify(pt,m.radix.base,m.image.base) &&
           check_boot(*b,m,session.layout,session.video_mib);
}

static void after_boot_reclaim() {
    if (session.owner!=Ownership::host_owned) return;
    if (retained_valid()) {
        print((char*)"NVIDIA Phase 5B retained descriptors and radix3 passed after boot reclaim");
    } else {
        session.owner=Ownership::quarantined;
        print((char*)"NVIDIA Phase 5B retention check failed; allocations quarantined");
    }
}

static void preflight(unsigned video_mib,bool dmar,bool ivrs) {
    if (session.owner!=Ownership::empty) {
        print((char*)"NVIDIA Phase 5B session already retained");
        return;
    }
    if (video_mib<1024 || video_mib>65536) {
        print((char*)"NVIDIA Phase 5B skipped: ambiguous device or invalid memory size");
        return;
    }
    const uint64_t started=g_tick_count;
    auto expired=[&] {
        if (g_tick_count-started<120000) return false;
        print((char*)"NVIDIA Phase 5B timeout; releasing host allocations");
        return true;
    };
    Storage buffers[5];
    Storage& directory=buffers[3];
    Blob files[3]{};
    print((char*)"NVIDIA Phase 5: host firmware preflight");
    for (unsigned i=0; i<3; ++i) {
        const Asset& asset = assets[i];
        file input{};
        if (vfs_open(asset.path,0,&input)!=0) {
            print((char*)"NVIDIA firmware unavailable");
            print((char*)asset.path);
            return;
        }
        // Shift file starts so the actual payloads begin on page boundaries.
        constexpr unsigned offsets[] = {0x244,108,64};
        const unsigned pad = 4096-offsets[i];
        uint8_t* base = input.vn->size == asset.size ? buffers[i].allocate(pad+asset.size) : nullptr;
        if (!base) {
            vfs_close(&input);
            print((char*)"NVIDIA firmware size mismatch or staging allocation failed");
            print((char*)asset.path);
            return;
        }
        unsigned done = 0;
        while (done < asset.size && g_tick_count-started<120000) {
            unsigned chunk = asset.size-done;
            if (chunk > 65536) chunk = 65536;
            uint64_t n = vfs_read(&input,base+pad+done,chunk);
            if (!n || n>chunk) break;
            done += n;
        }
        vfs_close(&input);
        if (expired()) return;
        files[i] = {base+pad,done};
        if (!files[i].matches(asset)) {
            print((char*)"NVIDIA firmware short read or SHA-256 mismatch");
            print((char*)asset.path);
            return;
        }
        gpu_log_hex(asset.path,done);
    }
    Layout layout{};
    if (!layout.parse(files[0],files[1],files[2]) || layout.fmc.p != files[0].p+0x244) {
        print((char*)"NVIDIA 570.144 firmware structure invalid");
        return;
    }
    print((char*)"NVIDIA 570.144 firmware hashes and layout passed");
    gpu_log_hex("NVIDIA FMC image bytes:",layout.fmc.size);
    gpu_log_hex("NVIDIA boot monitor code offset:",layout.code);
    gpu_log_hex("NVIDIA GSP-RM image bytes:",layout.image.size);
    auto* pt = reinterpret_cast<uint64_t*>(directory.allocate(tables*4096));
    const uint64_t image = buffers[2].pa+4096;
    if (!radix3(pt,directory.pa,image) || !verify(pt,directory.pa,image)) {
        print((char*)"NVIDIA radix3 allocation or verification failed");
        return;
    }
    gpu_log_hex("NVIDIA radix3 host pages verified:",pages);
    print((char*)"NVIDIA Phase 5 preflight passed; no DMA or GSP launch");
    auto* block=reinterpret_cast<BootBlock*>(buffers[4].allocate(sizeof(BootBlock)));
    if (!block) {
        print((char*)"NVIDIA Phase 5B boot allocation failed");
        return;
    }
    // Direct-address proposal only. Do not publish physical addresses to a
    // device without proving the platform DMA translation for its PCI function.
    BootMap map={{buffers[0].pa+4096,0x31000},{buffers[1].pa+4096,layout.loader.size},
                 {image,layout.image.size},{directory.pa,tables*4096},{buffers[4].pa,sizeof(BootBlock)}};
    if (!prepare(*block,map,layout,video_mib) || !check_boot(*block,map,layout,video_mib)) {
        print((char*)"NVIDIA Phase 5B descriptor verification failed");
        return;
    }
    if (expired()) return;
    uint64_t total=0;
    for (unsigned i=0;i<5;++i) {
        session.allocations[i]={buffers[i].pa,buffers[i].count*4096};
        total+=buffers[i].count;
        buffers[i].pa=0;
    }
    session.map=map;
    session.layout=layout;
    session.video_mib=video_mib;
    session.remapping_advertised=dmar||ivrs;
    session.owner=Ownership::host_owned;
    gpu_log_hex("NVIDIA Phase 5B pinned pages:",total);
    gpu_log_hex("NVIDIA Phase 5B WPR heap estimate bytes:",block->wpr.heap_size);
    gpu_log_hex("NVIDIA Phase 5B FSP reserve estimate bytes:",fsp_reserve);
    gpu_log_hex("NVIDIA Phase 5B shared queue pages:",block->rm.count);
    gpu_log_hex("NVIDIA Phase 5B ACPI DMA tables (DMAR=1 IVRS=2):",unsigned(dmar)+2*unsigned(ivrs));
    print((char*)"NVIDIA Phase 5B WPR, FMC, LibOS and queue checks passed");
    print((char*)"NVIDIA Phase 5B host pages retained; DMA unverified, GSP not launched");
}
}
