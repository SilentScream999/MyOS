// Real POSIX files: production ZIP state machines stream through the 4 GiB
// boundary. Zero output writes create sparse extents; decoding and CRC still
// process every byte, without allocating a multi-gigabyte test buffer.
#include <cstdio>
#include <cstring>
#include <cassert>
#define NATIVE_HOST_TEST
#include "user/archive_manager.cpp"
#include "user/zip_create.h"
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <string>
#include <filesystem>
static std::string sandbox;
static ZipCreator creator;
static uint64_t mutations=0;
static std::string host(const char* path){assert(path[0]=='/');return sandbox+path;}
static FileSnapshot snapshot_of(const struct stat& s){return {(uint64_t)s.st_ino,(uint64_t)s.st_mtim.tv_sec*1000000000ull+s.st_mtim.tv_nsec,(uint64_t)s.st_size};}
static uint64_t native_call(uint64_t n,uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t){
    if(n==1||n==74||n==82||n==83||n==84||n==87||(n==2&&b))++mutations;
    if(n==2)return ::open(host((char*)a).c_str(),(int)b,0600);
    if(n==3)return ::close(a);
    if(n==0)return ::read(a,(void*)b,c);
    if(n==1){
        const auto* data=(const unsigned char*)b;uint64_t bits=0;
        for(uint64_t i=0;i<c;++i)bits|=data[i];
        if(!bits&&c){off_t at=::lseek(a,0,SEEK_CUR);if(at<0||::ftruncate(a,at+c))return -1;return ::lseek(a,c,SEEK_CUR)<0?(uint64_t)-1:c;}
        return ::write(a,(void*)b,c);
    }
    if(n==8)return ::lseek(a,(int64_t)b,c);
    if(n==4){struct stat s{};if(::stat(host((char*)a).c_str(),&s))return -1;auto& info=*(file_info*)b;info={};info.type=S_ISDIR(s.st_mode)?2:1;info.size=s.st_size;return 0;}
    if(n==40)return 0; // All fixtures select individual regular files.
    if(n==83)return ::mkdir(host((char*)a).c_str(),0700);
    if(n==84)return ::rmdir(host((char*)a).c_str());
    if(n==87)return ::unlink(host((char*)a).c_str());
    if(n==82){auto dest=host((char*)b);if(std::filesystem::exists(dest))return -1;return ::rename(host((char*)a).c_str(),dest.c_str());}
    if(n==74)return ::fsync(a);
    if(n==229){struct stat s{},p{};if(::fstat(b,&s)||::stat(host((char*)c).c_str(),&p)||s.st_ino!=p.st_ino)return -1;
        auto state=snapshot_of(s);auto* saved=(FileSnapshot*)d;if(!a){*saved=state;return 0;}
        return state.identity==saved->identity&&state.revision==saved->revision&&state.size==saved->size?0:-1;}
    return -1;
}
static void index(const char* path){assert(archive.open(path));while(archive.indexing)archive.step();if(!archive.ready)fprintf(stderr,"%s\n",archive.error);assert(archive.ready&&archive.is_zip64&&archive.count==1);}
static void extract(){assert(extraction.begin(archive,"/home"));uint64_t next=1ull<<30;
    while(extraction.active()){extraction.step();if(extraction.done>=next){printf("extracted %llu bytes\n",(unsigned long long)extraction.done);fflush(stdout);next+=1ull<<30;}}
    if(!extraction.success)fprintf(stderr,"%s\n",extraction.message);assert(extraction.success);}
static void finish_creation(){uint64_t next=1ull<<30;while(creator.active()){creator.step();if(creator.done>=next){printf("compressed %llu bytes\n",(unsigned long long)creator.done);fflush(stdout);next+=1ull<<30;}}
    if(!creator.success)fprintf(stderr,"%s\n",creator.message);assert(creator.success);}
int main(int argc,char** argv){
    assert(argc==2);sandbox=argv[1];const uint64_t size=(1ull<<32)+65537;
    auto source=host("/home/large.bin");int fd=::open(source.c_str(),O_CREAT|O_EXCL|O_WRONLY,0600);assert(fd>=0&&::ftruncate(fd,size)==0);::close(fd);
    const char* selected[]={"/home/large.bin"};assert(creator.begin(selected,1,"/home","/home/large.zip"));finish_creation();
    assert(creator.done==size&&creator.source_read==size&&creator.entries[0].wide);
    index("/home/large.zip");assert(archive.entries[0].size==size);extract();assert(extraction.written==size&&extraction.done==size);
    auto result=host(extraction.target);
    auto before_test=mutations;assert(extraction.begin_test(archive));while(extraction.active())extraction.step();
    assert(extraction.success&&extraction.done==size&&extraction.written==size&&mutations==before_test);
    struct stat s{};assert(::stat(result.c_str(),&s)==0&&(uint64_t)s.st_size==size&&(uint64_t)s.st_blocks*512<1024*1024);
    // The stored path crosses the compressed-byte and input-read boundaries too,
    // unlike the highly compressible Deflate case above. Select the writer's
    // existing stored method after scanning, before it writes any local header.
    assert(creator.begin(selected,1,"/home","/home/large-stored.zip"));
    while(creator.active()&&creator.stage!=ZipCreator::PREPARE)creator.step();assert(creator.active());creator.entries[0].method=0;
    finish_creation();assert(creator.entries[0].compressed==size);
    index("/home/large-stored.zip");assert(archive.entries[0].compressed==size);extract();
    assert(extraction.read_bytes==size&&extraction.written==size);
    // Independent writer produces an entry whose actual local offset is >4 GiB.
    index("/home/python-offset.zip");assert(archive.entries[0].offset>(1ull<<32));extract();
    // Exercise the production writer's offset-only ZIP64 path with a real sparse
    // prefix, preserving a ZIP32 local header and a 32-bit data descriptor.
    const char* small[]={"/home/small.txt"};assert(creator.begin(small,1,"/home","/home/native-offset.zip"));
    while(creator.active()&&creator.stage!=ZipCreator::HEADER)creator.step();assert(creator.active());
    uint64_t offset=(1ull<<32)+123;assert(sys_lseek(creator.output,offset,0)==(int64_t)offset);creator.position=offset;
    finish_creation();index("/home/native-offset.zip");assert(archive.entries[0].offset==offset&&!creator.entries[0].wide);extract();
    puts("PASS: real >4 GiB stored/Deflate creation/extraction and independent/native >4 GiB archive offsets");
}
