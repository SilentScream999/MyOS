#include <cstring>
#define NATIVE_HOST_TEST
#include "user/archive_manager.cpp"
#include "native_tools_fs.h"
static std::string host_file(const std::string& path){std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
static bool index_zip(const std::string& data){
    files["/home/test.zip"]={data};assert(archive.open("/home/test.zip")||!archive.indexing);
    for(unsigned i=0;archive.indexing&&i<2048;++i)archive.step(1);assert(!archive.indexing);return archive.ready;
}
static void finish_extract(){for(unsigned i=0;extraction.active()&&i<200000;++i)extraction.step();assert(!extraction.active());}
static unsigned temps(){unsigned count=0;for(auto& [path,value]:files)if(path.find("/.wyzar-extract-")!=std::string::npos)++count;return count;}
int main(int argc,char** argv){
    assert(argc>=2);std::string dir=argv[1];
    for(const char* name:{"../escape","/absolute","a/../../escape","C:/drive","a\\b","a//b","a/./b","a/../b",".. /escape","a./file","a /file",".","..","bad\nname"})assert(!zip_path(name,false));
    assert(zip_path("dir/file name.txt",false)&&zip_path("dir/",true));
    auto good=host_file(dir+"/good.zip");assert(index_zip(good));assert(archive.count==5);
    assert(extraction.begin(archive,"/home"));std::string root=extraction.root;finish_extract();
    assert(extraction.success&&extraction.completed==5&&extraction.done==archive.total&&temps()==0);
    assert(files[root+"/hello.txt"].data=="Hello from a stored file.\n");
    assert(files[root+"/nested/notes.txt"].data==std::string(100000,'N'));
    assert(files[root+"/empty.txt"].data.empty()&&folders.count(root+"/empty"));
    assert(extraction.begin(archive,"/home"));std::string second=extraction.root;assert(root!=second);finish_extract();assert(extraction.success);
    assert(files[root+"/hello.txt"].data=="Hello from a stored file.\n");
    // Cancel a partially written file: remove its staging file, retain completed entries.
    assert(extraction.begin(archive,"/home"));
    while(extraction.index<2||extraction.stage!=ZipExtraction::WRITE)extraction.step();
    extraction.step();assert(extraction.written>0&&extraction.written<100000);extraction.cancel();assert(extraction.cancelled&&!temps());
    // Failed write/flush and archive mutation must never publish an unfinished file.
    assert(extraction.begin(archive,"/home"));fail_after=writes;finish_extract();fail_after=~0u;assert(!extraction.success&&!temps());
    assert(extraction.begin(archive,"/home"));fail_flush=true;finish_extract();fail_flush=false;assert(!extraction.success&&!temps());
    assert(extraction.begin(archive,"/home"));++files["/home/test.zip"].revision;finish_extract();assert(!extraction.success&&!temps());
    assert(index_zip(good));assert(!extraction.begin(archive,"/missing"));
    for(const char* name:{"traversal","absolute","backslash","nul","unicode","symlink","duplicate","conflict","encrypted","unsupported","zip64","split","too-many","oversized","truncated","local-name","local-size","bad-end"}){
        bool ok=index_zip(host_file(dir+"/"+name+".zip"));if(ok)fprintf(stderr,"Accepted invalid fixture %s\n",name);assert(!ok);}
    assert(index_zip(host_file(dir+"/bad-crc.zip")));assert(extraction.begin(archive,"/home"));finish_extract();assert(!extraction.success&&!temps());
    assert(index_zip(host_file(dir+"/bad-deflate.zip")));assert(extraction.begin(archive,"/home"));finish_extract();assert(!extraction.success&&!temps());
    assert(index_zip(host_file(dir+"/empty.zip")));assert(archive.count==0&&extraction.begin(archive,"/home"));finish_extract();assert(extraction.success);
    assert(index_zip(host_file(dir+"/descriptor.zip")));assert(extraction.begin(archive,"/home"));finish_extract();assert(extraction.success);
    io_limit=32768;
    for(auto item:{std::pair{"large-deflate",'Z'},std::pair{"large-stored",'Y'}}){
        assert(index_zip(host_file(dir+"/"+item.first+".zip")));assert(extraction.begin(archive,"/home"));
        std::string root=extraction.root;finish_extract();assert(extraction.success&&!temps());
        assert(files[root+"/large.bin"].data==std::string(item.second=='Z'?32*1024*1024:20*1024*1024,item.second));
    }
    // Opening a ZIP browses it; extracting is an explicit helper launch.
    assert(index_zip(good));opened_app.clear();begin_extract();assert(!extraction.active()&&opened_app=="/share/system/extract.wiz");
    assert(index_zip(good));std::vector<uint32_t> pixels;
    for(auto [w,h]:{std::pair{560,400},std::pair{820,560},std::pair{1200,720}}){pixels.assign(w*h,0);surface={pixels.data(),w,h};render();}
    pixels.assign(820*560,0);surface={pixels.data(),820,560};render();if(argc>2)capture(argv[2],surface);
    archive.close();assert(descriptors.empty());
    puts("PASS: ZIP stored/Deflate/descriptor extraction, nesting, CRC, cancellation, failures, mutation, traversal rejection and limits");
}
