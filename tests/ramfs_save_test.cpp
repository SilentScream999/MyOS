#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#define helpers_h
#define heap_h
#define STORAGE_HOST_TEST
static void* kmalloc(size_t n) { void* p = malloc(n); if (p) memset(p, 0xa5, n); return p; }
static void kfree(void* p) { free(p); }
static void print(char*) {}
char g_klog_buffer[65536];
uint64_t g_klog_pos;
#include "../src/fs/ramfs.h"
#include "../src/fs/file_operations.h"
#include "file_timestamp_checks.h"
int main() {
    ramfs_init();
    run_timestamp_checks();
    file f{}, reader{};
    assert(vfs_open("/save.txt", 0x242, &f) == 0);
    assert(vfs_write(&f, "long-value", 10) == 10);
    assert(vfs_open("/save.txt", 0, &reader) == 0);
    assert(vfs_ftruncate(&f, 2) == 0 && reader.vn->size == 2);
    assert(vfs_ftruncate(&f, 2000) == 0);
    char data[2000]; memset(data, 0xff, sizeof(data));
    assert(vfs_read(&reader, data, sizeof(data)) == sizeof(data));
    assert(!memcmp(data, "lo", 2));
    for (unsigned i = 2; i < sizeof(data); ++i) assert(!data[i]);
    assert(vfs_ftruncate(&reader, 0) == -1);
    assert(vfs_fsync(&f) == 0);
    vfs_close(&f); vfs_close(&reader);
    assert(vfs_open("/save.txt", 0x241, &f) == 0);
    assert(vfs_write(&f, "ok", 2) == 2); vfs_close(&f);
    assert(vfs_open("/save.txt", 0x200, &f) == -1);
    assert(vfs_open("/save.txt", 0, &f) == 0);
    assert(vfs_read(&f, data, sizeof(data)) == 2 && !memcmp(data, "ok", 2));
    vfs_close(&f);
    assert(vfs_replace("/save.txt", "replacement", 11) == 0);
    assert(vfs_open("/save.txt", 0, &f) == 0);
    assert(vfs_replace("/save.txt", "blocked", 7) == -1);
    assert(vfs_read(&f, data, sizeof(data)) == 11 && !memcmp(data, "replacement", 11));
    vfs_close(&f);
    assert(vfs_rename("/save.txt", "/renamed.txt") == 0);
    assert(!vfs_namei("/save.txt") && vfs_namei("/renamed.txt"));
    assert(vfs_replace("/save.txt", nullptr, 0) == 0);
    assert(vfs_rename("/renamed.txt", "/save.txt") == -1);
    vnode* cached = vfs_namei("/renamed.txt");
    assert(vfs_exchange("/renamed.txt", "/missing") == -1);
    assert(vfs_open("/renamed.txt", 0, &f) == 0);
    assert(vfs_exchange("/renamed.txt", "/save.txt") == -1);
    vfs_close(&f);
    assert(vfs_exchange("/renamed.txt", "/save.txt") == 0);
    assert(vfs_namei("/renamed.txt") == cached && cached->size == 0);
    assert(vfs_open("/save.txt", 0, &f) == 0);
    assert(vfs_read(&f, data, sizeof(data)) == 11 && !memcmp(data, "replacement", 11));
    vfs_close(&f);
    assert(vfs_mkdir("/folder") == 0);
    assert(vfs_replace("/folder/file", "other", 5) == 0);
    assert(vfs_exchange("/save.txt", "/folder/file") == -1);
    assert(vfs_exchange("/save.txt", "/folder") == -1);
    ramfs_mount_klog();
    assert(vfs_open("/bootlog.txt", 0x201, &f) == -1);
    assert(vfs_replace("/bootlog.txt", "bad", 3) == -1);
    assert(vfs_exchange("/bootlog.txt", "/save.txt") == -1);
    memcpy(g_klog_buffer,"captured boot log\n",18);g_klog_pos=18;
    file log{};FileSnapshot log_snapshot{};file_info log_info{};
    assert(vfs_open("/bootlog.txt",0,&log)==0&&log.vn->size==0);
    assert(vfs_file_snapshot(&log,"/bootlog.txt",&log_snapshot)==0&&log_snapshot.size==18);
    assert(log_snapshot.revision&FILE_SNAPSHOT_APPEND_ONLY);
    memcpy(g_klog_buffer+18,"later output\n",13);g_klog_pos+=13;
    assert(vfs_snapshot_matches(&log,"/bootlog.txt",log_snapshot));
    assert(vfs_stat("/bootlog.txt",&log_info)==0&&log_info.size==31);
    char captured_log[32]={};assert(vfs_read(&log,captured_log,log_snapshot.size)==18&&!memcmp(captured_log,"captured boot log\n",18));
    assert(vfs_consume_snapshot(&log,"/bootlog.txt",log_snapshot)==-1&&log.vn);vfs_close(&log);
    assert(vfs_replace("/guarded","AAAA",4)==0);
    file source{},writer{};FileSnapshot snapshot{};
    assert(vfs_open("/guarded",0,&source)==0&&vfs_file_snapshot(&source,"/guarded",&snapshot)==0);
    assert(vfs_open("/guarded",2,&writer)==0&&vfs_write(&writer,"BBBB",4)==4);vfs_close(&writer);
    assert(!vfs_snapshot_matches(&source,"/guarded",snapshot));
    assert(vfs_consume_snapshot(&source,"/guarded",snapshot)==-1&&vfs_namei("/guarded"));vfs_close(&source);
    assert(vfs_open("/guarded",0,&source)==0&&vfs_file_snapshot(&source,"/guarded",&snapshot)==0);
    assert(vfs_consume_snapshot(&source,"/guarded",snapshot)==0&&!vfs_namei("/guarded"));
    assert(vfs_replace("/guarded","BBBB",4)==0&&vfs_open("/guarded",0,&source)==0);
    assert(!vfs_snapshot_matches(&source,"/guarded",snapshot));vfs_close(&source);
    assert(vfs_mkdir("/volume")==0);auto* root=ramfs_alloc_node("",VnodeType::DIRECTORY);
    assert(vfs_mount(vfs_namei("/volume"),&root->vn,"/volume")==0);
    assert(vfs_replace("/volume/file","X",1)==0);char volume[256];
    assert(vfs_volume_path("/volume/file",volume)==0&&!strcmp(volume,"/volume"));
    assert(vfs_mount_path(1,volume)==1&&!strcmp(volume,"/volume"));
    assert(vfs_volume_path("/volume/../guarded",volume)==-1);
}
