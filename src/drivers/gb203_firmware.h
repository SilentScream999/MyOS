#pragma once
#include <stdint.h>
#include <stddef.h>

extern "C" int mbedtls_sha256(const unsigned char*, size_t, unsigned char*, int);

namespace nvidia::fw {
// Pinned to the Nouveau r570 GB20x ABI. The digests check the exact files
// used in the host tests. Only the device can authenticate its signed boot.
struct Asset { const char* path; unsigned size; const char* digest; };
constexpr Asset assets[] = {
    {"/share/gb203/fmc-570.144.bin",199820,"cb59a35c1d4bd1274d7267fd10243c29f843ff41c851b9cbd59f5af2ddd7fece"},
    {"/share/gb203/bootloader-570.144.bin",200812,"d40b48e431d1707dc77af3605db358ed7a32ebfc2830eb74de2eddb4d3025071"},
    {"/share/gb203/gsp-570.144.bin",63571696,"a8c3ebeed280323aedb51c061f321e73379cce7a9ae643a33dd03915df027f7f"}
};
struct Blob {
    const uint8_t* p;
    size_t size;
    Blob slice(uint64_t off, uint64_t len) const {
        if (!p || off > size || len > size - off) return {};
        return {p + off, size_t(len)};
    }
    uint64_t le(unsigned off, unsigned width = 4) const {
        if (width > 8 || !slice(off,width).p) return UINT64_MAX;
        uint64_t v = 0;
        for (unsigned i=0; i<width; ++i) v |= uint64_t(p[off+i]) << (8*i);
        return v;
    }
    bool name(const char* s) const {
        for (size_t i=0; i<size; ++i) {
            if (p[i] != uint8_t(s[i])) return false;
            if (!s[i]) return true;
        }
        return false;
    }
    bool matches(const Asset& a) const {
        uint8_t hash[32];
        if (!p || size != a.size || mbedtls_sha256(p,size,hash,0)) return false;
        constexpr char digits[] = "0123456789abcdef";
        for (unsigned i=0; i<32; ++i)
            if (digits[hash[i] >> 4] != a.digest[2*i] || digits[hash[i]&15] != a.digest[2*i+1]) return false;
        return true;
    }
};

// ELF32 FMC and ELF64 GSP use little-endian offsets. Avoid unaligned loads.
static Blob section(Blob elf, bool wide, const char* name) {
    const unsigned width = wide ? 8 : 4, stride = wide ? 64 : 40;
    if (elf.le(0) != 0x464c457f || elf.le(4,2) != (wide ? 0x102u : 0x101u) ||
        elf.le(wide ? 58 : 46,2) != stride) return {};
    const auto count = elf.le(wide ? 60 : 48,2), names = elf.le(wide ? 62 : 50,2);
    if (!count || count > 128 || names >= count) return {};
    Blob table = elf.slice(elf.le(wide ? 40 : 32,width),count*stride);
    if (!table.p) return {};
    auto data = [&](Blob entry) {
        return elf.slice(entry.le(wide ? 24 : 16,width),entry.le(wide ? 32 : 20,width));
    };
    Blob str = table.slice(names*stride,stride);
    if (str.le(4) != 3) return {};
    Blob strings = data(str), result{};
    for (unsigned i=1; i<count; ++i) {
        Blob entry = table.slice(i*stride,stride);
        auto off = entry.le(0);
        if (off >= strings.size) return {};
        if (!strings.slice(off,strings.size-off).name(name)) continue;
        if (result.p || entry.le(4) != 1) return {};
        result = data(entry);
        if (!result.size) return {};
    }
    return result;
}

struct Layout {
    Blob fmc, hash, key, signature, loader, image, rm_signature;
    uint32_t manifest, data, code, app_version;
    bool parse(Blob a, Blob b, Blob c) {
        fmc = section(a,false,"image");
        hash = section(a,false,"hash");
        key = section(a,false,"publickey");
        signature = section(a,false,"signature");
        if (fmc.size != 0x30a48 || hash.size != 48 || key.size != 97 || signature.size != 96) return false;
        // nvfw_bin_hdr followed by RM_RISCV_UCODE_DESC version 5.
        if (b.le(0)!=0x10de || b.le(4)!=1 || b.le(8)!=0x31100 || b.le(12)!=24 ||
            b.le(16)!=108 || b.le(20)!=0x31000 || b.size!=200812) return false;
        Blob desc = b.slice(b.le(12),84);
        loader = b.slice(b.le(16),b.le(20));
        if (!loader.p || desc.le(0)!=5) return false;
        app_version=desc.le(28);
        auto part = [&](unsigned field, uint32_t& offset) {
            offset = desc.le(field);
            return loader.slice(offset,desc.le(field+4)).size != 0;
        };
        if (!part(32,manifest) || !part(40,data) || !part(48,code)) return false;
        image = section(c,true,".fwimage");
        rm_signature = section(c,true,".fwsignature_gb20x");
        return image.size == 0x3c99000 && image.p == c.p+64 && rm_signature.size == 4096 &&
               section(c,true,".fwversion").name("570.144");
    }
};

// Model Nouveau's radix3 layout in host physical memory. The caller owns
// zeroed, contiguous tables. These addresses are never submitted to hardware.
constexpr unsigned pages = 0x3c99, leaves = (pages+511)/512, tables = leaves+2;
static bool radix3(uint64_t* pt, uint64_t root, uint64_t image) {
    if (!pt || !root || !image || ((root|image)&4095) ||
        root > UINT64_MAX-tables*4096 || image > UINT64_MAX-pages*4096 ||
        (root < image+pages*4096 && image < root+tables*4096)) return false;
    pt[0] = root+4096;
    for (unsigned i=0; i<leaves; ++i) pt[512+i] = root+(2+i)*4096;
    for (unsigned i=0; i<pages; ++i) pt[1024+i] = image+i*4096;
    return true;
}
static bool verify(const uint64_t* pt, uint64_t root, uint64_t image) {
    if (pt[0]!=root+4096) return false;
    for (unsigned i=0; i<pages; ++i) {
        const uint64_t leaf = pt[512+i/512];
        if (leaf != root+(2+i/512)*4096 || pt[(leaf-root)/8+i%512] != image+i*4096) return false;
    }
    return true;
}
}
