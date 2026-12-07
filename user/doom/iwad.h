/* IWAD discovery uses real directory spelling on case-sensitive filesystems. */
#ifndef DOOM_IWAD_H
#define DOOM_IWAD_H
static bool doom_name_equal(const char*a,const char*b){
    while(*a&&*b){unsigned x=*a++,y=*b++;if(x>='A'&&x<='Z')x+=32;if(y>='A'&&y<='Z')y+=32;if(x!=y)return false;}return *a==*b;
}
template<class List,class Valid>
static bool doom_find_iwad(char*out,unsigned capacity,List list,Valid valid){
    const char*dirs[]={"/home/doom/","/home/","/share/doom/"};
    const char*names[]={"doom.wad","doom1.wad","doom2.wad","freedoom1.wad","freedoom2.wad"};
    for(const char*dir:dirs){unsigned best=5;char chosen[256]{};
        for(unsigned i=0;i<65536;++i){char name[256]{};if(!list(dir,i,name))break;
            unsigned rank=0;while(rank<best&&!doom_name_equal(name,names[rank]))++rank;if(rank>=best)continue;
            char path[256]{};unsigned n=0;while(dir[n]&&n<255){path[n]=dir[n];++n;}
            unsigned j=0;while(name[j]&&n<255)path[n++]=name[j++];if(name[j]||n>=capacity)continue;
            if(!valid(path))continue;for(unsigned k=0;k<=n;++k)chosen[k]=path[k];best=rank;
        }
        if(best<5){unsigned i=0;do{out[i]=chosen[i];}while(chosen[i++]);return true;}
    }return false;
}
#endif
