// Host filesystem/syscall adapter for the actual native app state machines.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>
struct MockFile {std::string data;uint64_t revision=1;};
struct MockDescriptor {std::string path;uint64_t position=0,flags=0;};
static std::map<std::string,MockFile> files;
static std::map<std::string,uint64_t> reported_sizes;
static std::set<std::string> folders={"/","/home","/home/projects","/mnt"},unreadable;
static std::map<uint64_t,MockDescriptor> descriptors;
static std::map<uint64_t,std::vector<uint32_t>> windows;
static uint64_t next_fd=10,next_window=100;
static unsigned io_limit=4096,writes=0,fail_after=~0u;
static bool fail_flush=false;
static std::string opened_app,opened_document,clipboard;
static std::string parent_path(const std::string& value){auto at=value.find_last_of('/');return at==0?"/":value.substr(0,at);}
static uint64_t native_call(uint64_t n,uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e){
    if(n==2){std::string path=(char*)a;if(folders.count(path))return -1;
        if((b&0xc0)==0xc0&&files.count(path))return -1;
        if(!files.count(path)){if(!(b&0x40)||!folders.count(parent_path(path)))return -1;files[path]={};}
        descriptors[++next_fd]={path,0,b};return next_fd;}
    if(n==3){descriptors.erase(a);return 0;}
    if(n==0){if(!descriptors.count(a))return -1;auto& fd=descriptors[a];if(!files.count(fd.path))return -1;
        auto& value=files[fd.path].data;if(fd.position>value.size())return 0;
        uint64_t bytes=c;if(bytes>io_limit)bytes=io_limit;if(bytes>value.size()-fd.position)bytes=value.size()-fd.position;
        memcpy((void*)b,value.data()+fd.position,bytes);fd.position+=bytes;return bytes;}
    if(n==1){if(!descriptors.count(a)||writes++>=fail_after)return -1;auto& fd=descriptors[a];
        unsigned bytes=c;if(bytes>io_limit)bytes=io_limit;auto& f=files[fd.path];
        if(f.data.size()<fd.position+bytes)f.data.resize(fd.position+bytes);
        memcpy(f.data.data()+fd.position,(void*)b,bytes);fd.position+=bytes;++f.revision;return bytes;}
    if(n==8){if(!descriptors.count(a)||c)return -1;descriptors[a].position=b;return b;}
    if(n==4){auto& info=*(file_info*)b;info={};if(folders.count((char*)a)){info.type=2;return 0;}
        if(!files.count((char*)a))return -1;info.type=1;info.size=reported_sizes.count((char*)a)?reported_sizes[(char*)a]:files[(char*)a].data.size();return 0;}
    if(n==40){std::string path=(char*)a;if(!folders.count(path)||unreadable.count(path))return -1;
        std::string prefix=path=="/"?path:path+"/";std::map<std::string,std::pair<uint64_t,uint64_t>> entries;
        for(auto& folder:folders)if(folder.starts_with(prefix)&&folder.size()>prefix.size()&&folder.find('/',prefix.size())==std::string::npos)entries[folder.substr(prefix.size())]={0,2};
        for(auto& [name,file]:files)if(name.starts_with(prefix)&&name.find('/',prefix.size())==std::string::npos)entries[name.substr(prefix.size())]={file.data.size(),1};
        if(b>=entries.size())return 0;auto it=entries.begin();std::advance(it,b);strcpy((char*)c,it->first.c_str());*(uint64_t*)d=it->second.first;*(uint64_t*)e=it->second.second;return 1;}
    if(n==83){std::string path=(char*)a;if(files.count(path)||folders.count(path)||!folders.count(parent_path(path)))return -1;folders.insert(path);return 0;}
    if(n==87){if(!files.count((char*)a))return -1;files.erase((char*)a);return 0;}
    if(n==82){std::string from=(char*)a,to=(char*)b;if(!files.count(from)||files.count(to)||folders.count(to)||!folders.count(parent_path(to)))return -1;
        files[to]=files[from];files.erase(from);return 0;}
    if(n==74)return fail_flush?-1:0;
    if(n==229){if(!descriptors.count(b))return -1;auto& fd=descriptors[b];if(fd.path!=(char*)c||!files.count(fd.path))return -1;
        auto& file=files[fd.path];FileSnapshot state={1,file.revision,file.data.size()};auto* saved=(FileSnapshot*)d;
        if(!a){*saved=state;return 0;}return saved->revision==state.revision&&saved->size==state.size?0:-1;}
    if(n==216){opened_app=(char*)a;opened_document=(char*)b;return 42;}
    if(n==217){if(!a){clipboard.assign((char*)b,c);return 0;}if(c<=clipboard.size())return -1;strcpy((char*)b,clipboard.c_str());return clipboard.size();}
    if(n==200){windows[++next_window].resize(d*e);return next_window;}
    if(n==203||n==206)return (uint64_t)windows[a].data();
    if(n==209||n==201||n==204||n==222)return 0;
    if(n==202){windows.erase(a);return 0;}
    return -1;
}
static void capture(const char* path,const NativeSurface& canvas){
    std::ofstream out(path,std::ios::binary);out<<"P6\n"<<canvas.w<<" "<<canvas.h<<"\n255\n";
    for(int i=0;i<canvas.w*canvas.h;++i){uint32_t p=canvas.pixels[i];char rgb[]={(char)(p>>16),(char)(p>>8),(char)p};out.write(rgb,3);}
}
