#ifndef WYZAR_EXPLORER_TRASH_H
#define WYZAR_EXPLORER_TRASH_H

// Private per-volume Trash. Each exclusively reserved box contains a durable
// origin record and one payload moved by rename; Trash never copies/unlinks it.
constexpr const char* TRASH_STORE=".wyzar-trash";
struct TrashRecord {
    uint32_t magic,version;
    uint64_t type,size;
    char original[256],volume[256];
};
static bool trash_internal(const char* path){
    for(const char* p=path;*p;){while(*p=='/')++p;if(!*p)break;
        char part[256];unsigned n=0;while(*p&&*p!='/'){if(n<255)part[n++]=*p;++p;}part[n]=0;
        if(compare(part,TRASH_STORE)==0)return true;
    }return false;
}
static bool trash_directory(const char* path){
    file_info info{};if(sys_stat(path,&info)==0)return info.type==2;
    return sys_mkdir(path,0700)==0;
}
static bool trash_volume(const char* path,char* volume){
    return (int64_t)native_call(221,2,(uint64_t)path,(uint64_t)volume,256)==0;
}
static bool trash_box_paths(const char* box,char* payload,char* record){
    return join_path(box,"item",payload)&&join_path(box,"origin",record);
}
static bool trash_read(const char* box,TrashRecord& record){
    char payload[256],metadata[256];if(!trash_box_paths(box,payload,metadata))return false;
    uint64_t fd=sys_open(metadata,0);if(fd==(uint64_t)-1)return false;
    uint64_t n=sys_read(fd,(char*)&record,sizeof(record));sys_close(fd);
    if(n!=sizeof(record)||record.magic!=0x31525457||record.version!=1||(record.type!=1&&record.type!=2))return false;
    bool original_end=false,volume_end=false;
    for(unsigned i=0;i<256;++i){if(!record.original[i])original_end=true;if(!record.volume[i])volume_end=true;}
    if(!original_end||!volume_end||record.original[0]!='/'||record.volume[0]!='/'||trash_internal(record.original))return false;
    char canonical[256];
    if(!wz_absolute(record.original,canonical,256)||!wiz_str_equal(canonical,record.original))return false;
    if(!wz_absolute(record.volume,canonical,256)||!wiz_str_equal(canonical,record.volume))return false;
    return inside_folder(record.original,record.volume)&&compare(record.original,record.volume)!=0;
}
// 0 = original kept, 1 = moved, 2 = moved but final flush failed.
static int trash_put(const char* source,char* box){
    if(trash_internal(source))return 0;
    TrashRecord record{};record.magic=0x31525457;record.version=1;
    file_info info{};if(sys_stat(source,&info)!=0||(info.type!=1&&info.type!=2))return 0;
    record.type=info.type;record.size=info.size;native_copy(record.original,256,source);
    char store[256];if(!trash_volume(source,record.volume)||!join_path(record.volume,TRASH_STORE,store)||!trash_directory(store))return 0;
    static uint64_t sequence=0;bool reserved=false;
    for(unsigned i=0;i<256;++i){char number[24],leaf[96];native_number(native_call(39),number);
        wz_join(leaf,sizeof(leaf),number,"-","");native_number(transfer_clock(),number);wz_append(leaf,sizeof(leaf),number);
        wz_append(leaf,sizeof(leaf),"-");native_number(++sequence,number);wz_append(leaf,sizeof(leaf),number);
        if(join_path(store,leaf,box)&&sys_mkdir(box,0700)==0){reserved=true;break;}
    }
    if(!reserved)return 0;
    char payload[256],metadata[256];if(!trash_box_paths(box,payload,metadata)){sys_rmdir(box);return 0;}
    uint64_t fd=sys_open(metadata,0xc1);
    if(fd==(uint64_t)-1){sys_rmdir(box);return 0;}
    if(sys_write(fd,(const char*)&record,sizeof(record))!=sizeof(record)||native_call(74,fd)!=0){
        sys_close(fd);sys_unlink(metadata);sys_rmdir(box);return 0;
    }
    if(sys_rename(source,payload)!=0){
        // Some filesystems can commit a rename before reporting a flush error.
        file_info kept{},moved{};
        if(sys_stat(payload,&moved)==0){sys_close(fd);return sys_stat(source,&kept)!=0?2:0;}
        sys_close(fd);sys_unlink(metadata);sys_rmdir(box);return 0;
    }
    bool flushed=native_call(74,fd)==0;sys_close(fd);return flushed?1:2;
}
static bool trash_roots(char roots[32][256],int& count){
    count=0;char path[256];file_info info{};
    for(uint64_t i=0;i<32;++i){char volume[256];
        int64_t result=native_call(221,3,i,(uint64_t)volume,256);if(result<0)return false;if(!result)return true;
        if(!join_path(volume,TRASH_STORE,path))return false;
        if(sys_stat(path,&info)==0){if(info.type!=2||count==32)return false;native_copy(roots[count++],256,path);}
    }return false;
}
static bool trash_parent(const char* path,char* parent){
    if(!wz_copy(parent,256,path))return false;unsigned n=native_length(parent);
    while(n>1&&parent[n-1]!='/')--n;if(n>1)--n;parent[n]=0;return true;
}
static bool trash_make_parents(const char* path){
    char parent[256];if(!trash_parent(path,parent))return false;
    for(unsigned i=1;;++i)if(!parent[i]||parent[i]=='/'){
        bool last=!parent[i];char saved=parent[i];parent[i]=0;
        bool okay=trash_directory(parent);parent[i]=saved;if(!okay)return false;if(last)return true;
    }
}
static bool trash_restore_target(const char* box,const TrashRecord& record,char* target){
    char store[256],volume[256];if(!trash_parent(box,store)||!trash_parent(store,volume))return false;
    unsigned n=native_length(record.volume);const char* relative=record.original+n;
    if(*relative=='/')++relative;
    return *relative&&join_path(volume,relative,target)&&!trash_internal(target);
}
// Restore keeps existing names by choosing a numbered name. Never overwrite.
static int trash_restore(const char* box,char* restored){
    TrashRecord record{};if(!trash_read(box,record)||!trash_restore_target(box,record,restored))return false;
    char payload[256],metadata[256];file_info source{},exists{};
    if(!trash_box_paths(box,payload,metadata)||sys_stat(payload,&source)!=0||source.type!=record.type)return false;
    if(!trash_make_parents(restored))return false;
    if(sys_stat(restored,&exists)==0){
        char parent[256];if(!trash_parent(restored,parent))return false;
        const char* name=record.original;for(const char* p=name;*p;++p)if(*p=='/')name=p+1;
        const char* dot=nullptr;if(record.type==1)for(const char* p=name;*p;++p)if(*p=='.'&&p!=name)dot=p;
        unsigned stem=dot?(unsigned)(dot-name):native_length(name);bool found=false;
        for(unsigned i=1;i<=9999;++i){char leaf[256],number[24];if(stem>=256)break;
            for(unsigned j=0;j<stem;++j)leaf[j]=name[j];leaf[stem]=0;native_number(i,number);
            if(!wz_append(leaf,256," (")||!wz_append(leaf,256,number)||!wz_append(leaf,256,")")||(dot&&!wz_append(leaf,256,dot)))break;
            if(join_path(parent,leaf,restored)&&sys_stat(restored,&exists)!=0){found=true;break;}}
        if(!found)return false;
    }
    uint64_t fd=sys_open(metadata,0);
    if(fd==(uint64_t)-1)return 0;
    int result=sys_rename(payload,restored);
    bool moved=result==0||(sys_stat(payload,&source)!=0&&sys_stat(restored,&exists)==0);
    bool flushed=moved&&native_call(74,fd)==0;sys_close(fd);
    if(!moved)return false;
    // Retain the origin record if durability is uncertain, so a reverted
    // rename after recovery can still be matched with its original location.
    if(flushed){sys_unlink(metadata);sys_rmdir(box);}
    return flushed&&result==0?1:2;
}
#endif
