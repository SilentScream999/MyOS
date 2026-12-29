#pragma once
#include "nvidia_gb203.h"

namespace nvidia {
static uint16_t gb203_segment,gb203_requester;
static uint32_t gb203_pci_id;
static uint64_t gb203_bar0,gb203_bar1;
static BootSurface gb203_surface;
// Follow the conventional PCI capability list without waking a suspended GPU.
template<class Read>
static bool powered_on(Read read, uint32_t command) {
    if (!(command & (1u << 20))) return false;
    uint64_t visited = 0;
    unsigned offset = read(0x34) & 0xfc;
    while (offset >= 0x40) {
        const uint64_t bit = 1ULL << (offset / 4);
        if (visited & bit) break;
        visited |= bit;
        const uint32_t cap = read(offset);
        if (cap == UINT32_MAX) break;
        if ((cap & 0xff) == 1) {
            if (offset > 0xf8) break;
            const uint16_t pmcsr = read(offset + 4);
            gpu_log_hex("NVIDIA PCI PMCSR:", pmcsr);
            return (pmcsr & 3) == 0;
        }
        offset = (cap >> 8) & 0xfc;
    }
    return false;
}

template<class Read>
static void identify(uint64_t physical, uint64_t bar1, BootSurface surface, Read read) {
    print((char*)"NVIDIA BAR0 probe: reading PMC_BOOT_0");
    Bar0Reader mmio(physical);
    const uint32_t boot = mmio(0);
    gpu_log_hex("NVIDIA PMC_BOOT_0:", boot);
    if (!boot || boot == UINT32_MAX) {
        print((char*)"NVIDIA BAR0 probe: invalid register read");
        return;
    }
    // Linux nouveau, nvkm/engine/device/base.c: BOOT0 chipset and chiprev.
    const unsigned chipset = (boot >> 20) & 0x1ff;
    gpu_log_hex("NVIDIA chipset:", chipset);
    gpu_log_hex("NVIDIA chip revision:", boot & 0xff);
    print((char*)(chipset == 0x1b3 ? "NVIDIA BAR0 probe: Blackwell GB203 confirmed"
                                  : "NVIDIA BAR0 probe: unexpected chipset"));
    if (chipset == 0x1b3) {
        report_bar1(read, bar1, surface);
        // GB203 BAR0 covers at least 16 MiB. Reject address wrap or an
        // implausible assignment before touching any additional page.
        if ((physical & 0xffffff) || physical > (1ULL << 52) - 0x1000000)
            print((char*)"NVIDIA Phase 4 skipped: unexpected BAR0 alignment");
        else
            probe_gb203(mmio);
    }
}

// Preserve firmware scanout. Never size BARs by writing them or change decoding.
static void discover(uint64_t base, uint16_t segment, uint8_t start, uint8_t bus,
                     uint8_t dev, uint8_t fn, uint32_t id, uint32_t class_reg,
                     BootSurface surface) {
    if ((class_reg >> 24) != 3 || (uint16_t)id != 0x10de) return;
    const unsigned device = id >> 16;
    if (device != 0x2c02 && device != 0x2c19 && device != 0x2c59) return;
    auto read = [&](unsigned offset) {
        return pci_cfg_read32(base, start, bus, dev, fn, offset);
    };
    if (read(0) != id || (read(0x0c) & 0x007f0000)) return;
    print((char*)(device == 0x2c02 ? "NVIDIA GeForce RTX 5080" : "NVIDIA GeForce RTX 5080 Laptop GPU"));
    gpu_log_hex("NVIDIA PCI segment:bus:device:function (packed bytes below segment):",
                (uint64_t(segment) << 24) | (uint32_t(bus) << 16) | (dev << 8) | fn);
    gpu_log_hex("NVIDIA PCI device:vendor:", id);
    gpu_log_hex("NVIDIA PCI class/revision:", class_reg);
    const uint32_t command = read(4);
    if (command == UINT32_MAX) {
        print((char*)"NVIDIA PCI configuration unavailable");
        return;
    }
    gpu_log_hex("NVIDIA PCI command:", command & 0xffff);
    static const char* const labels[] = {
        "NVIDIA BAR0:", "NVIDIA BAR1:", "NVIDIA BAR2:",
        "NVIDIA BAR3:", "NVIDIA BAR4:", "NVIDIA BAR5:"
    };
    uint64_t bar0 = 0, bar1 = 0;
    for (unsigned i = 0; i < 6; ++i) {
        const unsigned index = i;
        const uint32_t low = read(0x10 + i * 4);
        if (!low || low == UINT32_MAX) continue;
        const char* label = labels[i];
        if (low & 1) {
            gpu_log_hex(label, low & ~3u);
            print((char*)"I/O port");
            continue;
        }
        uint64_t address = low & ~15u;
        const unsigned type = (low >> 1) & 3;
        if (type == 3) continue;
        if (type == 2) {
            if (i == 5) break;
            const uint32_t high = read(0x10 + (++i) * 4);
            if (high == UINT32_MAX) continue;
            address |= uint64_t(high) << 32;
        }
        gpu_log_hex(label, address);
        if (index == 1 && type == 2 && (low & 8)) bar1 = address;
        if (index == 0 && (type == 0 || type == 2) && !(low & 8) &&
            !(address & 0xfff) && address >= 0x100000 && address < (1ULL << 52))
            bar0 = address;
        print((char*)((low & 8) ? "Prefetchable memory" : "Non-prefetchable memory"));
    }
    if (!bar0 || !(command & 2) || (command & 0xffff) == 0xffff)
        print((char*)"NVIDIA BAR0 probe skipped: invalid BAR or memory decoding disabled");
    else if (!powered_on(read, command))
        print((char*)"NVIDIA BAR0 probe skipped: D0 unconfirmed");
    else {
        const unsigned prior=gb203_count;
        identify(bar0, bar1, surface, read);
        if (gb203_count!=prior) {
            gb203_segment=segment;
            gb203_requester=(uint16_t(bus)<<8)|(dev<<3)|fn;
            gb203_pci_id=id;
            gb203_bar0=bar0;
            gb203_bar1=bar1;
            gb203_surface=surface;
        }
    }
}
} // namespace nvidia
