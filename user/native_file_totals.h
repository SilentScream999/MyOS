#ifndef WYZAR_NATIVE_FILE_TOTALS_H
#define WYZAR_NATIVE_FILE_TOTALS_H
#include "native_tools.h"
#include "native_list.h"
// Read-only, resumable traversal independent of Explorer's displayed row limit.
// Selected ancestor folders absorb selected descendants; hidden entries count.
struct NativeFileTotals {
    struct Folder {char path[256];uint64_t next;};
    NativeList<NativePath> roots;Folder stack[128]{};
    unsigned root_count=0,root_index=0,depth=0;
    uint64_t bytes=0,files=0,folders=0,visited=0,skipped=0,generation=0;
    bool active=false,cancelled=false,storage_changed=false,overflow=false;
    static bool contains(const char* folder,const char* path){
        unsigned n=native_length(folder),m=native_length(path);if(m<n)return false;
        for(unsigned i=0;i<n;++i)if(folder[i]!=path[i])return false;
        return (n==1&&folder[0]=='/')||!path[n]||path[n]=='/';
    }
    bool add(const char* path){
        if(active||!path||path[0]!='/'||native_length(path)>=256)return false;
        for(unsigned i=0;i<root_count;++i)if(contains(roots[i],path))return true;
        for(unsigned i=0;i<root_count;)if(contains(path,roots[i])){
            --root_count;native_copy(roots[i],256,roots[root_count]);
        }else ++i;
        if(!roots.ensure(root_count+1))return false;native_copy(roots[root_count++],256,path);return true;
    }
    void reset(){active=false;roots.clear();root_count=root_index=depth=0;bytes=files=folders=visited=skipped=0;cancelled=storage_changed=overflow=false;}
    void begin(){root_index=depth=0;bytes=files=folders=visited=skipped=0;cancelled=storage_changed=overflow=false;generation=native_call(221,0);active=root_count>0;}
    void cancel(){if(active){active=false;cancelled=true;}}
    void count_file(uint64_t size){
        if(size>UINT64_MAX-bytes||files==UINT64_MAX){overflow=true;active=false;return;}
        bytes+=size;++files;
    }
    void step(unsigned budget=32){
        if(active&&native_call(221,0)!=generation){storage_changed=true;active=false;return;}
        while(active&&budget--){
            if(!depth){
                if(root_index==root_count){active=false;break;}
                const char* path=roots[root_index++];file_info info{};
                if(sys_stat(path,&info)!=0){++skipped;continue;}++visited;
                if(info.type==1)count_file(info.size);
                else if(info.type==2){native_copy(stack[0].path,256,path);stack[0].next=0;depth=1;}
                else ++skipped;
                continue;
            }
            auto& folder=stack[depth-1];char name[256]{};uint64_t size=0,type=0;
            int64_t rc=sys_readdir(folder.path,folder.next++,name,&size,&type);
            if(rc<=0){if(rc<0)++skipped;--depth;continue;}
            if(!name[0]||tool_equal(name,".")||tool_equal(name,".."))continue;
            ++visited;bool valid=true;for(const char* p=name;*p;++p)if(*p=='/'||(unsigned char)*p<32)valid=false;
            char path[256];if(!valid||!tool_join(folder.path,name,path)){++skipped;continue;}
            // Read fresh metadata rather than trusting a listing entry which
            // could have been replaced or removed while enumeration yielded.
            file_info info{};if(sys_stat(path,&info)!=0){++skipped;continue;}
            if(info.type==1)count_file(info.size);
            else if(info.type==2){
                if(depth==128){++skipped;continue;}
                if(folders==UINT64_MAX){overflow=true;active=false;break;}
                ++folders;native_copy(stack[depth].path,256,path);stack[depth++].next=0;
            }else ++skipped;
        }
    }
};
#endif
