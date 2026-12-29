#include <cassert>
#include <cstdint>
#include <map>
#include <string>

static uint32_t config[1024];
static unsigned reads;
static std::string last_line;
namespace nvidia {
static unsigned probes;
static uint64_t mapped;
static uint32_t simulated = 0x1b3000a1;
static std::map<unsigned, uint32_t> registers, accesses;
struct Bar0Reader {
    explicit Bar0Reader(uint64_t address) { mapped = address; }
    uint32_t operator()(unsigned offset) {
        if (!offset) { ++probes; return simulated; }
        ++accesses[offset];
        return registers.at(offset);
    }
};
}
static std::map<std::string, uint64_t> log_values;
static void print(char* line) { last_line = line; }
static void gpu_log_hex(const char* key, uint64_t value) { log_values[key] = value; }
static uint32_t pci_cfg_read32(uint64_t base, uint8_t start, uint8_t bus,
                               uint8_t dev, uint8_t fn, unsigned offset) {
    assert(base == 1 && start == 4 && bus == 9 && dev == 3 && fn == 0);
    assert(offset < sizeof(config) && !(offset & 3));
    ++reads;
    assert(offset <= 0x24 || offset == 0x34 || offset >= 0x40);
    return config[offset / 4];
}
#include "../src/drivers/nvidia_pci.h"

int main() {
    auto scan = [](uint32_t id, uint32_t cls) {
        nvidia::discover(1, 0x100, 4, 9, 3, 0, id, cls, {0xf800200000ULL, 0x800000});
    };
    scan(0x59168086, 0x03000000);
    scan(0x134d10de, 0x03000000);
    scan(0x2c0210de, 0x04030000);
    assert(!reads);
    scan(0x2c0210de, 0x03000000);
    assert(log_values.empty()); // Device disappeared.
    config[1] = 0x00100006;
    config[3] = 0x00800000;
    config[4] = 0xf0000000;
    config[5] = 0x0000000c;
    config[6] = 0x40;
    config[7] = 0x8000000c;
    config[8] = 0x42;
    config[9] = 0xc001;
    for (uint32_t id : {0x2c0210deu, 0x2c1910deu, 0x2c5910deu}) {
        config[0] = id;
        log_values.clear();
        scan(id, id == 0x2c0210de ? 0x03000000 : 0x03020000);
        assert(log_values.at("NVIDIA PCI command:") == 6);
        assert(log_values.at("NVIDIA BAR0:") == 0xf0000000);
        assert(log_values.at("NVIDIA BAR1:") == 0x4000000000ULL);
        assert(log_values.at("NVIDIA BAR3:") == 0x4280000000ULL);
        assert(log_values.at("NVIDIA BAR5:") == 0xc000);
        assert(!log_values.count("NVIDIA BAR2:") && !log_values.count("NVIDIA BAR4:"));
    }
    log_values.clear();
    config[9] = 4; // Truncated 64-bit BAR must not consume the next register.
    scan(config[0], 0x03000000);
    assert(!log_values.count("NVIDIA BAR5:"));
    assert(!nvidia::probes); // No power capability found.

    nvidia::registers[0xad00bc] = 0;
    // Match the desktop boot log, with a simulated PCI PM capability in D0.
    config[0] = 0x2c0210de;
    config[1] = 0x00100003;
    config[4] = 0xd8000000;
    config[5] = 0xc;
    config[6] = 0xf8;
    config[7] = 0xc;
    config[8] = 0xfc;
    config[9] = 0xf001;
    config[13] = 0x40;
    config[16] = 0x5010;
    config[20] = 1;
    auto desktop = [&] { scan(config[0], 0x030000a1); };
    desktop();
    assert(nvidia::probes == 1 && nvidia::mapped == 0xd8000000);
    assert(last_line == "NVIDIA Phase 4 stopped: FSP boot success unconfirmed");
    assert(log_values.at("NVIDIA chipset:") == 0x1b3);
    assert(log_values.at("NVIDIA chip revision:") == 0xa1);
    assert(nvidia::accesses.size() == 1 && nvidia::accesses.at(0xad00bc) == 1);
    config[1] &= ~2u;
    desktop();
    config[1] |= 2;
    config[21] = 3;
    desktop();
    config[21] = 0;
    config[20] = 0x4010; // Loop back to the first capability.
    desktop();
    config[20] = 1;
    for (auto bad : {0u, 0xf001u, 0xd8000100u, 0xd8000008u, 0xd8000006u, UINT32_MAX}) {
        config[4] = bad;
        desktop();
    }
    assert(nvidia::probes == 1);
    config[4] = 4;
    config[5] = 0x80;
    nvidia::simulated = 0x1b2000a1;
    desktop();
    assert(nvidia::mapped == 0x8000000000ULL);
    assert(last_line == "NVIDIA BAR0 probe: unexpected chipset");
    for (auto bad : {0u, UINT32_MAX}) {
        nvidia::simulated = bad;
        desktop();
        assert(last_line == "NVIDIA BAR0 probe: invalid register read");
    }
    assert(nvidia::accesses.at(0xad00bc) == 1);
    nvidia::simulated = 0x1b3000a1;
    config[4] = 0xd8000000;
    config[5] = 0xc;
    config[6] = 0xf8;
    config[0x100/4] = 0x18010001;
    config[0x180/4] = 0x10015;
    config[0x188/4] = 0x40;
    config[0x190/4] = 0xe01;
    auto& regs = nvidia::registers;
    regs = {{0xad00bc, 0xff}, {0x1183a4, 16384}, {0x1100f4, 0x2000}, {0x200, 1}, {0x600, 0x12},
            {0x224fc, 0x00330012}, {0x22800, 0x93030001}, {0x22804, 0xc1042001},
            {0x22808, 0x02100402}};
    desktop();
    assert(!nvidia::accesses.count(0x111388));
    assert(nvidia::gb203_video_mib==16384 && nvidia::gb203_count==1);
    assert(log_values.at("NVIDIA BAR1 aperture bytes (ReBAR):") == (16ULL << 30));
    assert(log_values.at("NVIDIA PTOP v2 logical copy engines:") == 1);
    assert(log_values.at("NVIDIA PTOP engine types 0-63:") == (1u << 19));
    assert(log_values.at("NVIDIA boot framebuffer BAR1 offset:") == 0x200000);
    assert(log_values.at("PTOP type/instance (high/low byte):") == 0x1303);
    assert(log_values.at("PTOP PRI base:") == 0x1042000);
    assert(log_values.at("PTOP reset ID:") == 1);
    assert(log_values.at("PTOP runlist base:") == 0x2100400);
    assert(log_values.at("PTOP runlist engine ID:") == 2);
    assert(std::string(nvidia::engine_name(0x13)) == "NVIDIA PTOP LCE");
    for (uint32_t hw : {0xbadf4100u, 0xbadf41ffu, 0xbadf4200u, 0u, UINT32_MAX}) {
        log_values.clear();
        regs[0x1100f4] = hw;
        desktop();
        assert(!nvidia::accesses.count(0x111388));
        const bool locked = (hw == 0xbadf4100 || hw == 0xbadf41ff);
        assert(log_values.count("NVIDIA GSP target lock detail:") == locked);
        if (locked) assert(log_values.at("NVIDIA GSP target lock detail:") == (hw & 255));
    }
    regs[0x1100f4] = 1;
    regs[0x111388] = 0x80;
    regs[0x22808] = 0x80000000; // truncated chain
    config[0x100/4] = 0x10010001; // cyclic PCIe list
    log_values.clear();
    desktop();
    assert(!log_values.count("NVIDIA BAR1 aperture bytes (ReBAR):"));
    assert(!log_values.count("NVIDIA PTOP v2 engine entries:"));
    assert(!log_values.count("PTOP PRI base:"));
    assert(log_values.at("NVIDIA GSP ACTIVE_STAT:") == 1);
    assert(log_values.at("NVIDIA GSP HALTED:") == 0);
    regs[0x111388] = 0xbadf1100;
    regs[0x224fc] = 0xfff30012; // beyond published bounds
    log_values.clear();
    nvidia::accesses.clear();
    desktop();
    assert(!log_values.count("NVIDIA GSP HALTED:"));
    assert(!nvidia::accesses.count(0x22800));
    assert(last_line == "NVIDIA Phase 4: read-only snapshot complete");
    log_values.clear();
    nvidia::report_surface(0x100000, 0x100000, {0xfffff, 1});
    nvidia::report_surface(0x100000, 0x100000, {0x200000, 1});
    nvidia::report_surface(0x100000, 0x100000, {0x1fffff, 2});
    nvidia::report_surface(0x100000, 0x100000, {0x100001, UINT64_MAX});
    assert(!log_values.count("NVIDIA boot framebuffer BAR1 offset:"));
    nvidia::report_surface(0x100000, 0x100000, {0x1fffff, 1});
    assert(log_values.at("NVIDIA boot framebuffer BAR1 offset:") == 0xfffff);
}
