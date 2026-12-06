#ifndef WYZAR_FILE_SEARCH_ENGINE_H
#define WYZAR_FILE_SEARCH_ENGINE_H
#include "native_tools.h"
struct SearchResult {char path[256];uint64_t size,type;};
struct SearchFolder {char path[256];uint64_t index;};
template<unsigned Limit=1024> struct NativeFileSearch {
    SearchResult results[Limit]{};SearchFolder stack[128]{};
    char root[256]{},query[128]{};unsigned depth=0,count=0,skipped=0,visited=0;
    bool active=false,cancelled=false,truncated=false;
    void (*sink)(const SearchResult&)=nullptr;
    static unsigned fold(unsigned c){return c>='A'&&c<='Z'?c+32:c;}
    static bool matches(const char* name,const char* needle){
        for(unsigned start=0;;++start){unsigned i=0;while(needle[i]&&name[start+i]&&fold(name[start+i])==fold(needle[i]))++i;
            if(!needle[i])return true;if(!name[start])return false;}
    }
    bool begin(const char* folder,const char* term){
        file_info info{};
        if(!folder[0]||folder[0]!='/'||!term[0]||native_length(folder)>=256||native_length(term)>=128||sys_stat(folder,&info)!=0||info.type!=2)return false;
        native_copy(root,256,folder);native_copy(query,128,term);native_copy(stack[0].path,256,folder);stack[0].index=0;
        depth=1;count=skipped=visited=0;active=true;cancelled=truncated=false;return true;
    }
    void cancel(){if(active){active=false;cancelled=true;}}
    void step(unsigned budget=32){
        while(active&&budget--){
            if(!depth){active=false;break;}
            auto& folder=stack[depth-1];char name[256]{};uint64_t size=0,type=0;
            int64_t rc=sys_readdir(folder.path,folder.index++,name,&size,&type);
            if(rc<=0){if(rc<0)++skipped;--depth;continue;}
            if(!name[0]||tool_equal(name,".")||tool_equal(name,".."))continue;
            ++visited;if(type!=1&&type!=2)continue;
            bool valid=true;for(const char* p=name;*p;++p)if(*p=='/'||(unsigned char)*p<32)valid=false;
            char path[256];if(!valid||!tool_join(folder.path,name,path)){++skipped;continue;}
            if(matches(name,query)){
                if(sink){SearchResult result{};native_copy(result.path,256,path);result.size=size;result.type=type;sink(result);++count;}
                else {if(count==Limit){active=false;truncated=true;break;}
                    auto& result=results[count++];native_copy(result.path,256,path);result.size=size;result.type=type;}
            }
            if(type==2){if(depth==128){++skipped;continue;}
                native_copy(stack[depth].path,256,path);stack[depth++].index=0;}
        }
    }
};
using FileSearch=NativeFileSearch<>;
#endif
