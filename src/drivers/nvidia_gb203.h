#pragma once

namespace nvidia {
struct BootSurface {
    uint64_t physical, bytes;
};

static void report_surface(uint64_t bar, uint64_t size, BootSurface surface) {
    if (!surface.bytes || !bar || (bar & (size - 1)) || bar > UINT64_MAX - (size - 1)) {
        print((char*)"NVIDIA framebuffer placement unknown");
        return;
    }
    gpu_log_hex("NVIDIA boot framebuffer physical:", surface.physical);
    gpu_log_hex("NVIDIA boot framebuffer bytes:", surface.bytes);
    if (surface.physical < bar || surface.physical - bar >= size) {
        print((char*)"NVIDIA boot framebuffer starts outside BAR1");
        return;
    }
    const uint64_t offset = surface.physical - bar;
    if (surface.bytes > size - offset) {
        print((char*)"NVIDIA boot framebuffer exceeds BAR1");
        return;
    }
    gpu_log_hex("NVIDIA boot framebuffer BAR1 offset:", offset);
}

// PCIe Resizable BAR capability, Linux pci_regs.h. BAR1 is a CPU window,
// independent of the amount of memory available to the GPU.
template<class Read>
static void report_bar1(Read read, uint64_t bar, BootSurface surface) {
    unsigned pos = 0x100;
    for (unsigned hops = 0; hops < 64 && pos >= 0x100 && pos <= 0xffc; ++hops) {
        const uint32_t header = read(pos);
        if (!header || header == UINT32_MAX) break;
        if ((header & 0xffff) == 0x15) {
            if (pos > 0xff4) break;
            unsigned count = 1;
            for (unsigned i = 0; i < count && pos + 8 + i * 8 <= 0xffc; ++i) {
                const uint32_t ctrl = read(pos + 8 + i * 8);
                if (ctrl == UINT32_MAX) break;
                if (!i) count = (ctrl >> 5) & 7;
                if (!count || count > 6) break;
                if ((ctrl & 7) == 1) {
                    const uint64_t size = 1ULL << (20 + ((ctrl >> 8) & 31));
                    gpu_log_hex("NVIDIA BAR1 aperture bytes (ReBAR):", size);
                    report_surface(bar, size, surface);
                    return;
                }
            }
            break;
        }
        pos = (header >> 20) & 0xffc;
    }
    print((char*)"NVIDIA BAR1 aperture size unavailable");
}

static bool unavailable(uint32_t value) {
    // NVIDIA PRI access errors can return 0xbadxxxxx instead of register data.
    return value == UINT32_MAX || (value >> 20) == 0xbad;
}

// Type names follow nouveau subdev/top/ga100.c. Keep numeric IDs as well
// since Nouveau uses firmware for GB203 enumeration.
static const char* engine_name(unsigned type) {
    switch (type) {
        case 0: return "NVIDIA PTOP GR";
        case 0x0d: return "NVIDIA PTOP SEC2";
        case 0x0e: return "NVIDIA PTOP NVENC";
        case 0x10: return "NVIDIA PTOP NVDEC";
        case 0x13: return "NVIDIA PTOP LCE";
        case 0x14: return "NVIDIA PTOP GSP";
        case 0x15: return "NVIDIA PTOP NVJPG";
        case 0x16: return "NVIDIA PTOP OFA";
        default: return "NVIDIA PTOP unknown engine";
    }
}

struct EngineEntry {
    uint32_t first, second, third;
    bool has_runlist;
    void report() const {
        const unsigned type = (first >> 24) & 0x7f;
        print((char*)engine_name(type));
        gpu_log_hex("PTOP type/instance (high/low byte):", (type << 8) | ((first >> 16) & 255));
        gpu_log_hex("PTOP PRI base:", second & 0x03ffff00);
        gpu_log_hex("PTOP reset ID:", second & 255);
        if (has_runlist) {
            gpu_log_hex("PTOP runlist base:", third & 0x03fffc00);
            gpu_log_hex("PTOP runlist engine ID:", third & 3);
        }
    }
};

// NVIDIA swref/published/blackwell/gb100/dev_top.h DEVICE_INFO2.
// This shared layout is a hypothesis on GB203. Only accept complete v2
// chains within the published table and never follow device-provided addresses.
static bool engine_table(Bar0Reader& mmio) {
    const uint32_t cfg = mmio(0x224fc);
    gpu_log_hex("NVIDIA PTOP DEVICE_INFO_CFG:", cfg);
    const unsigned rows = cfg >> 20;
    if (unavailable(cfg) || (cfg & 15) != 2 || ((cfg >> 16) & 15) != 3 ||
        !rows || rows > 353) return false;
    unsigned engines = 0, copies = 0, entries = 0;
    // Delay output until validation succeeds. Bound the boot log even if the
    // table is larger than the 12 engines observed on the desktop 5080.
    EngineEntry inventory[32];
    uint64_t types[2] = {};
    for (unsigned i = 0; i < rows;) {
        uint32_t words[3] = {};
        unsigned length = 0;
        do {
            if (i >= rows || length == 3) return false;
            const uint32_t word = mmio(0x22800 + 4 * i++);
            if (unavailable(word)) return false;
            words[length++] = word;
        } while (words[length - 1] & 0x80000000u);
        if (!words[0]) continue;
        if (length < 2 || ++entries > ((cfg >> 4) & 0xfff)) return false;
        if (!(words[1] & (1u << 30))) continue;
        const unsigned type = (words[0] >> 24) & 0x7f;
        types[type / 64] |= 1ULL << (type % 64);
        if (engines < 32)
            inventory[engines] = {words[0], words[1], words[2], length == 3};
        ++engines;
        if (type == 0x13) ++copies; // gb202/dev_top_zb.h LCE
    }
    if (!engines) return false;
    gpu_log_hex("NVIDIA PTOP v2 engine entries:", engines);
    gpu_log_hex("NVIDIA PTOP v2 logical copy engines:", copies);
    gpu_log_hex("NVIDIA PTOP engine types 0-63:", types[0]);
    gpu_log_hex("NVIDIA PTOP engine types 64-127:", types[1]);
    for (unsigned i = 0; i < engines && i < 32; ++i) inventory[i].report();
    if (engines > 32) print((char*)"NVIDIA PTOP details truncated at 32 engines");
    return true;
}

static bool gb203_fsp_ready;
static uint32_t gb203_video_mib;
static unsigned gb203_count;
static void probe_gb203(Bar0Reader& mmio) {
    // nouveau subdev/fsp/gb202.c and subdev/gsp/{gb202,gh100}.c.
    // Sample once. No polling, resets, mailbox writes or firmware upload.
    print((char*)"NVIDIA Phase 4: reading FSP boot status");
    const uint32_t fsp = mmio(0xad00bc);
    gpu_log_hex("NVIDIA FSP boot scratch:", fsp);
    if (fsp != 0xff) {
        print((char*)"NVIDIA Phase 4 stopped: FSP boot success unconfirmed");
        return;
    }
    gb203_fsp_ready = true;
    ++gb203_count;
    // gb202_fb uses ga102_fb_vidmem_size. BAR1 size is independent of this.
    gb203_video_mib = mmio(0x1183a4);
    gpu_log_hex("NVIDIA Phase 5B video memory MiB (hex):",gb203_video_mib);
    print((char*)"NVIDIA FSP boot complete; reading GSP state");
    const uint32_t hw = mmio(0x1100f4);
    gpu_log_hex("NVIDIA GSP FALCON_HWCFG2:", hw);
    // NVIDIA _kfspIsGspTargetMaskReleased: the low byte is error detail.
    // Never interpret the error pattern as a valid Falcon configuration.
    if ((hw & 0xffffff00u) == 0xbadf4100u) {
        print((char*)"NVIDIA GSP target locked; CPU state unknown");
        gpu_log_hex("NVIDIA GSP target lock detail:", hw & 255);
    } else if (unavailable(hw) || !hw) {
        print((char*)"NVIDIA GSP state unavailable");
    } else if (hw & (1u << 13)) {
        print((char*)"NVIDIA GSP boot ROM lockdown; skipping CPUCTL");
    } else {
        // GSP base 0x110000 + RISC-V window 0x1000 + CPUCTL 0x388.
        const uint32_t cpu = mmio(0x111388);
        gpu_log_hex("NVIDIA GSP RISC-V CPUCTL:", cpu);
        if (unavailable(cpu) || !cpu)
            print((char*)"NVIDIA GSP CPU state inconclusive");
        else {
            gpu_log_hex("NVIDIA GSP ACTIVE_STAT:", (cpu >> 7) & 1);
            gpu_log_hex("NVIDIA GSP HALTED:", (cpu >> 4) & 1);
        }
    }
    // Preserve raw masks. Older PMC bit names do not establish GB203 routing.
    print((char*)"NVIDIA Phase 4: sampling engine registers");
    const uint32_t enable = mmio(0x200);
    gpu_log_hex("NVIDIA PMC_ENABLE raw:", enable);
    if (unavailable(enable)) {
        print((char*)"NVIDIA Phase 4 stopped: PMC unavailable");
        return;
    }
    const uint32_t devices = mmio(0x600);
    gpu_log_hex("NVIDIA PMC_DEVICE_ENABLE[0] raw:", devices);
    if (unavailable(devices) || !engine_table(mmio))
        print((char*)"NVIDIA PTOP engine inventory unconfirmed");
    print((char*)"NVIDIA Phase 4: read-only snapshot complete");
}
} // namespace nvidia
