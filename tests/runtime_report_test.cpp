#include <cassert>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <thread>
#define helpers_h
#define heap_h
#define STORAGE_HOST_TEST
static unsigned allocations=0,clock_reads=0;
static void* kmalloc(size_t n){++allocations;return calloc(1,n);}
static void kfree(void* p){free(p);}
static void print(char*){}
char g_klog_buffer[65536];uint64_t g_klog_pos;
#include "src/fs/ramfs.h"
// Runtime snapshots must not acquire the global USB/filesystem mutex.
#define storage_guard RuntimeReportMustNotAcquireGlobalStorageMutex
#include "src/fs/runtime_report.h"
#undef storage_guard
static RuntimeReport<64> report;
int main(int argc,char**){
    if(argc>1){
        std::printf("%zu %zu %zu %zu %zu\n",sizeof(vfs_mount_entry),
            offsetof(vfs_mount_entry,point),offsetof(vfs_mount_entry,root),
            offsetof(vnode,size),offsetof(RuntimeReport<8192>,bytes));
        return 0;
    }
    file_time_source=[](RtcTime* out){++clock_reads;*out={2026,12,13,12,0,0};return true;};
    ramfs_init();vfs_mkdir("/run");
    auto* recovery=vfs_root;auto* runtime=vfs_namei("/run");
    auto* system=ramfs_mkdir(recovery,"system");
    auto* system_run=ramfs_mkdir(system,"run");
    auto* point=ramfs_create(runtime,"battery.txt");
    assert(report.attach(point));
    unsigned before_alloc=allocations,before_clock=clock_reads;
    for(unsigned i=0;i<1000;++i)assert(report.publish("abcdef",6));
    file f{};assert(vfs_open("/run/battery.txt",0,&f)==0);
    char bytes[80]{};
    assert(vfs_read(&f,bytes,3)==3&&!memcmp(bytes,"abc",3));
    assert(report.publish("xy",2));f.offset=0;
    assert(vfs_read(&f,bytes,sizeof(bytes))==2&&!memcmp(bytes,"xy",2));
    assert(vfs_read(&f,bytes,sizeof(bytes))==0);
    file_info info{};assert(vfs_stat("/run/battery.txt",&info)==0&&info.size==2);
    char name[256];uint64_t size=0;VnodeType type;
    assert(vfs_readdir("/run",0,name,&size,&type)==1&&size==2);
    assert(!report.node.ops->write&&!report.node.ops->truncate);
    assert(!report.publish(bytes,65)&&report.node.size==2);
    assert(!report.publish(nullptr,1));
    assert(report.publish(nullptr,0)&&report.node.size==0);
    assert(vfs_read(&f,bytes,sizeof(bytes))==0);
    assert(report.publish("ready",5));f.offset=0;
    assert(vfs_read(&f,bytes,sizeof(bytes))==5&&!memcmp(bytes,"ready",5));
    vfs_close(&f);
    assert(vfs_unlink("/run/battery.txt")==-1);
    vfs_mount_root(system);
    assert(vfs_mount(system_run,runtime,"/run")==0);
    // Reproduce normal boot: the namespace has the empty placeholder while
    // the live snapshot still contains data. Restoring it must not reset data.
    assert(vfs_stat("/run/battery.txt",&info)==0&&info.size==0);
    assert(report.node.size==5);
    assert(report.restore_mount());
    unsigned mounts=vfs_mount_count;
    assert(report.restore_mount()&&vfs_mount_count==mounts);
    assert(vfs_stat("/run/battery.txt",&info)==0&&info.size==5);
    assert(vfs_open("/run/battery.txt",0,&f)==0);
    assert(vfs_read(&f,bytes,sizeof(bytes))==5&&!memcmp(bytes,"ready",5));
    vfs_close(&f);
    assert(vfs_readdir("/run",0,name,&size,&type)==1&&size==5);
    // Failed disk-root selection and failed disk-shell startup both return
    // to the recovery root, which clears mounts again.
    for(unsigned i=0;i<2;++i){
        vfs_mount_root(recovery);
        assert(report.restore_mount());
        assert(vfs_stat("/run/battery.txt",&info)==0&&info.size==5);
    }
    assert(allocations==before_alloc&&clock_reads==before_clock);
    char initial[64];memset(initial,'A',sizeof(initial));
    assert(report.publish(initial,sizeof(initial)));
    auto writer=[](char value){
        char data[64];memset(data,value,sizeof(data));
        for(unsigned i=0;i<4000;++i)assert(report.publish(data,sizeof(data)));
    };
    std::thread first(writer,'A'),second(writer,'B');
    for(unsigned i=0;i<8000;++i){
        char data[64];
        assert(RuntimeReport<64>::read(&report.node,data,sizeof(data),0)==sizeof(data));
        assert(data[0]=='A'||data[0]=='B');
        for(char value:data)assert(value==data[0]);
    }
    first.join();second.join();
    assert(allocations==before_alloc&&clock_reads==before_clock);
}
