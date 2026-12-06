#include <cstring>
#define NATIVE_HOST_TEST
#include "user/zip_create.h"
#include "native_tools_fs.h"
static ZipCreator creator;
static unsigned temps(){unsigned count=0;for(auto& [path,file]:files)if(path.find("/.explorer-zip-")!=std::string::npos)++count;return count;}
static void finish(){for(unsigned i=0;creator.active()&&i<20000;++i)creator.step();assert(!creator.active());}
static void save(const std::string& path,const std::string& data){std::ofstream out(path,std::ios::binary);out.write(data.data(),data.size());}
int main(int argc,char** argv){
    assert(argc>1);std::string out=argv[1];
    files["/home/a.txt"]={std::string(100000,'A')};
    unsigned rng=12345;std::string random;for(unsigned i=0;i<70000;++i){rng=rng*1664525u+1013904223u;random+=(char)(rng>>24);}
    files["/home/b.bin"]={random};folders.insert("/home/tree");folders.insert("/home/tree/empty");folders.insert("/home/tree/nested");
    files["/home/tree/.hidden"]={"hidden"};files["/home/tree/nested/note.txt"]={"hello\n"};files["/home/tree/zero"]={""};
    const char* single[]={"/home/a.txt"};assert(creator.begin(single,1,"/home","/home/single.zip"));finish();
    assert(creator.success&&!temps()&&files["/home/a.txt"].data.size()==100000);save(out+"/single.zip",files["/home/single.zip"].data);
    const char* folder[]={"/home/tree"};assert(creator.begin(folder,1,"/home","/home/folder.zip"));finish();assert(creator.success);
    save(out+"/folder.zip",files["/home/folder.zip"].data);
    const char* multi[]={"/home/a.txt","/home/b.bin","/home/tree"};assert(creator.begin(multi,3,"/home","/home/multi.zip"));finish();
    assert(creator.success&&creator.done==170012&&!temps());save(out+"/multi.zip",files["/home/multi.zip"].data);save(out+"/random.raw",random);
    assert(!creator.begin(multi,3,"/home","/home/multi.zip"));
    assert(!creator.begin(folder,1,"/home","/home/tree/inside.zip"));
    // Folder + descendant selection should archive that descendant exactly once.
    const char* overlap[]={"/home/tree/nested/note.txt","/home/tree"};
    assert(creator.begin(overlap,2,"/home","/home/overlap.zip"));finish();assert(creator.success);save(out+"/overlap.zip",files["/home/overlap.zip"].data);
    assert(creator.begin(multi,3,"/home","/home/cancelled.zip"));while(creator.stage!=ZipCreator::OUTPUT)creator.step();
    creator.step();creator.cancel();assert(!creator.success&&creator.cancelled&&!files.count("/home/cancelled.zip")&&!temps());
    assert(creator.begin(single,1,"/home","/home/write-failed.zip"));fail_after=writes;finish();fail_after=~0u;
    assert(!creator.success&&!files.count("/home/write-failed.zip")&&!temps());
    assert(creator.begin(single,1,"/home","/home/flush-failed.zip"));fail_flush=true;finish();fail_flush=false;
    assert(!creator.success&&!files.count("/home/flush-failed.zip")&&!temps());
    assert(creator.begin(single,1,"/home","/home/changed.zip"));while(creator.stage!=ZipCreator::DIRECTORY)creator.step();
    ++files["/home/a.txt"].revision;finish();assert(!creator.success&&!files.count("/home/changed.zip")&&!temps());
    unreadable.insert("/home/tree");assert(creator.begin(folder,1,"/home","/home/unreadable.zip"));finish();unreadable.clear();assert(!creator.success&&!temps());
    files["/home/bad."]={"bad"};const char* invalid[]={"/home/bad."};assert(creator.begin(invalid,1,"/home","/home/invalid.zip"));finish();assert(!creator.success&&!temps());
    files["/home/large"]={"x"};reported_sizes["/home/large"]=(uint64_t)ZipArchive::max_output+1;const char* large[]={"/home/large"};
    assert(creator.begin(large,1,"/home","/home/large.zip"));finish();assert(!creator.success&&!files.count("/home/large.zip"));files.erase("/home/large");reported_sizes.erase("/home/large");
    assert(creator.begin(single,1,"/home","/home/raced.zip"));while(creator.stage!=ZipCreator::DIRECTORY)creator.step();
    files["/home/raced.zip"]={"keep existing"};finish();assert(!creator.success&&files["/home/raced.zip"].data=="keep existing"&&!temps());
    folders.insert("/home/Case");folders.insert("/home/case");files["/home/Case/item"]={"U"};files["/home/case/item"]={"L"};
    const char* cases[]={"/home/Case","/home/case"};assert(creator.begin(cases,2,"/home","/home/cases.zip"));finish();assert(creator.success);
    save(out+"/cases.zip",files["/home/cases.zip"].data);
    assert(creator.begin(multi,3,"/home","/home/forced64.zip",true));finish();assert(creator.success&&creator.uses_zip64);
    save(out+"/forced64.zip",files["/home/forced64.zip"].data);
    ZipArchive forced;assert(forced.open("/home/forced64.zip"));while(forced.indexing)forced.step();assert(forced.ready&&forced.is_zip64&&forced.count==creator.count);forced.close();
    files["/home/declared.bin"]={"x"};const char* declared[]={"/home/declared.bin"};
    for(uint64_t size:{0x80000001ull,0xfffffff0ull,0x100000011ull}){
        reported_sizes["/home/declared.bin"]=size;
        assert(creator.begin(declared,1,"/home","/home/declared.zip"));while(creator.stage==ZipCreator::SCAN)creator.step();
        assert(creator.stage==ZipCreator::PREPARE&&creator.entries[0].size==size&&creator.entries[0].wide==(size>=0xfffffff0ull));creator.cancel();
    }
    files.erase("/home/declared.bin");reported_sizes.erase("/home/declared.bin");
    files["/home/limit.bin"]={std::string(16*1024*1024,'L')};const char* limit[]={"/home/limit.bin"};
    assert(creator.begin(limit,1,"/home","/home/limit.zip"));finish();assert(creator.success);
    save(out+"/limit.zip",files["/home/limit.zip"].data);
    // Independently decoded by Python/zlib: fixed literals, matches, stored
    // fallback, empty files, binary values and consecutive chunk boundaries.
    ZipDeflater deflater;
    for(unsigned test=0;test<40;++test){unsigned length=test<5?test:test==5?32768:((rng=rng*1664525u+1013904223u)%90000);
        std::string input;for(unsigned i=0;i<length;++i){rng=rng*1664525u+1013904223u;
            input+=(char)(test%4==0?'A':test%4==1?i%256:test%4==2?(rng>>24):"repeated phrase with spaces\n"[i%28]);}
        std::string compressed;
        unsigned at=0;do {unsigned n=length-at;if(n>ZipDeflater::chunk)n=ZipDeflater::chunk;
            unsigned bytes=deflater.encode((const uint8_t*)input.data()+at,n,at+n==length);assert(bytes);
            compressed.append((const char*)deflater.encoded,bytes);at+=n;}while(at<length);
        save(out+"/block-"+std::to_string(test)+".raw",input);save(out+"/block-"+std::to_string(test)+".deflate",compressed);
    }
    assert(descriptors.empty());puts("PASS: streaming ZIP creation, single/multiple/folder selection, cancellation, I/O failure, mutation and resource bounds");
}
