#include <cassert>
#include <cstring>
#include <vector>
#include <string>
#include "user/doom/iwad.h"
int main(){
    std::vector<std::string> paths={"/home/doom/freedoom1.wad","/home/doom/doom1.wad","/home/doom/Doom.WAD","/share/doom/freedoom1.wad"};
    auto list=[&](const char*dir,unsigned index,char*out){for(auto&p:paths)if(p.starts_with(dir)&&p.find('/',std::strlen(dir))==std::string::npos){if(!index--){std::strcpy(out,p.c_str()+std::strlen(dir));return true;}}return false;};
    auto valid=[&](const char*p){for(auto&s:paths)if(s==p)return true;return false;};
    char out[256]{};assert(doom_find_iwad(out,sizeof(out),list,valid)&&std::string(out)=="/home/doom/Doom.WAD");
    paths.erase(paths.begin()+2);assert(doom_find_iwad(out,sizeof(out),list,valid)&&std::string(out)=="/home/doom/doom1.wad");
    paths={"/home/DOOM2.WAD","/share/doom/freedoom1.wad"};assert(doom_find_iwad(out,sizeof(out),list,valid)&&std::string(out)=="/home/DOOM2.WAD");
    paths={"/home/doom/Doom.WAD","/share/doom/freedoom1.wad"};
    assert(doom_find_iwad(out,sizeof(out),list,[](const char*p){return std::strcmp(p,"/home/doom/Doom.WAD");})&&std::string(out)=="/share/doom/freedoom1.wad");
    paths.clear();assert(!doom_find_iwad(out,sizeof(out),list,valid));assert(!doom_find_iwad(out,4,list,valid));
}
