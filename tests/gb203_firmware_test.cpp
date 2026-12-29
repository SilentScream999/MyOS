#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "../src/drivers/gb203_firmware.h"

static constexpr uint64_t HHDM = 0;
static uint64_t g_tick_count, tick_step;
static int live, opened, allocations, fail_at, short_at;
static std::string message;
static uint64_t try_alloc_phys_pages(uint64_t n) {
    if (++allocations == fail_at) return 0;
    auto p = std::aligned_alloc(4096,n*4096);
    assert(p);
    ++live;
    std::memset(p,0,n*4096);
    return reinterpret_cast<uint64_t>(p);
}
static void free_phys_pages(uint64_t p,uint64_t) {
    --live;
    std::free(reinterpret_cast<void*>(p));
}
static void print(char* s) { message = s; }
static void gpu_log_hex(const char*,uint64_t) {}
struct Node { size_t size; };
struct file { Node* vn; unsigned i; size_t offset; };
static Node nodes[3];
static std::vector<uint8_t> data[3];
static int vfs_open(const char* path,int,file* f) {
    for (unsigned i=0; i<3; ++i) {
        if (std::strcmp(path,nvidia::fw::assets[i].path)) continue;
        *f = {&nodes[i],i,0};
        ++opened;
        return 0;
    }
    return -1;
}
static uint64_t vfs_read(file* f,void* p,size_t size) {
    g_tick_count+=tick_step;
    if (short_at == int(f->i) && f->offset) return 0;
    assert(f->offset+size<=data[f->i].size());
    std::memcpy(p,data[f->i].data()+f->offset,size);
    f->offset+=size;
    return size;
}
static void vfs_close(file*) { --opened; }
#include "../src/drivers/gb203_stage.h"

int main() {
    using namespace nvidia::fw;
    Blob blobs[3]{};
    for (unsigned i=0; i<3; ++i) {
        std::string path = std::string(".storage-test/nvref/gb203")+std::strrchr(assets[i].path,'/');
        FILE* in = std::fopen(path.c_str(),"rb");
        assert(in);
        nodes[i].size = assets[i].size;
        data[i].resize(nodes[i].size);
        assert(std::fread(data[i].data(),1,nodes[i].size,in)==nodes[i].size);
        assert(std::fgetc(in)==EOF);
        std::fclose(in);
        blobs[i] = {data[i].data(),data[i].size()};
    }
    Layout layout{};
    auto parse = [&]{return layout.parse(blobs[0],blobs[1],blobs[2]);};
    assert(parse() && layout.manifest==0 && layout.data==0xa00 && layout.code==0xb200);
    for (auto& blob : blobs) {
        const size_t length = blob.size;
        for (size_t i=0; i<128; ++i) { blob.size=i; assert(!parse()); }
        blob.size=length;
    }
    for (auto [index,offset] : {std::pair{0,32}, {1,24+48+3}, {2,47}}) {
        data[index][offset]^=0x80;
        assert(!parse());
        data[index][offset]^=0x80;
    }
    std::vector<uint64_t> pt(tables*512);
    assert(!radix3(pt.data(),4096,4096));
    assert(!radix3(pt.data(),4096,0x100001));
    assert(radix3(pt.data(),4096,0x100000000ULL));
    assert(verify(pt.data(),4096,0x100000000ULL));
    pt[1024+pages-1]^=4096;
    assert(!verify(pt.data(),4096,0x100000000ULL));
    auto run = [](int fail,int cut,unsigned mib=16384) {
        allocations=0; fail_at=fail; short_at=cut; message.clear();
        preflight(mib,true,false);
        assert(opened==0);
        if (session.owner==Ownership::empty) {
            assert(!live);
            return false;
        }
        assert(session.owner==Ownership::host_owned && live==5 && session.remapping_advertised);
        assert(retained_valid());
        return true;
    };
    assert(!run(0,-1,0) && !run(0,-1,0xbadf4100));
    tick_step=120001;
    assert(!run(0,-1) && message.find("timeout")!=std::string::npos);
    tick_step=0;
    assert(run(0,-1));
    const auto saved=session.map;
    preflight(16384,false,false);
    assert(allocations==5 && live==5 && session.map.block.base==saved.block.base);
    auto& b=*reinterpret_cast<BootBlock*>(saved.block.base);
    assert(b.wpr.pmu_size==0x1820000 && fsp_reserve==0x1c00000);
    assert(b.wpr.heap_size==(170ULL<<20) && !b.wpr.verified);
    assert(b.regions[0].id==0x4c4f47494e4954ULL && b.regions[3].id==0x524d41524753ULL);
    assert(b.ptes[128]==saved.block.base+181*4096);
    assert(b.command.header.count==63 && !b.status.header.version);
    auto bad=saved;
    bad.block.base=bad.image.base;
    assert(!bad.valid());
    bad=saved; bad.radix.base=1ULL<<52;
    assert(!bad.valid());
    bad=saved; ++bad.loader.base;
    assert(!bad.valid());
    after_boot_reclaim();
    assert(message.find("passed after boot reclaim")!=std::string::npos);
    b.command.header.write=1;
    assert(!retained_valid());
    b.command.header.write=0;
    b.ptes[128]^=4096;
    after_boot_reclaim();
    assert(session.owner==Ownership::quarantined && !session.discard() && live==5);
    // Tests own mock memory and can establish that no device ever accessed it.
    session.owner=Ownership::device_owned;
    session.timeout();
    assert(!session.discard() && session.owner==Ownership::quarantined);
    session.owner=Ownership::host_owned;
    session.timeout();
    assert(!live && session.owner==Ownership::empty);
    for (int fail=1; fail<=5; ++fail) assert(!run(fail,-1));
    for (int i=0; i<3; ++i) {
        assert(!run(0,i));
        data[i].back()^=1;
        assert(!run(0,-1));
        data[i].back()^=1;
    }
    std::puts("GB203 570.144 preflight, malformed files, radix3, short reads and allocation cleanup passed");
}
