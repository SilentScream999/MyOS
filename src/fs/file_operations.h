#ifndef WYZAR_FILE_OPERATIONS_H
#define WYZAR_FILE_OPERATIONS_H
#include "vfs.h"
#include "block.h"

static int vfs_file_snapshot(file* f,const char* path,FileSnapshot* out){
    storage_guard guard;
    if(!f||!f->vn||f->vn->type!=VnodeType::FILE||!out||vfs_namei(path)!=f->vn)return -1;
    static uint64_t identity;
    if(!f->vn->identity)f->vn->identity=++identity;
    file_info info{};if(vfs_stat_node(f->vn,&info)!=0)return -1;
    uint64_t revision=f->vn->revision;
    if(f->vn->ops->append_only&&!f->vn->ops->write)revision|=FILE_SNAPSHOT_APPEND_ONLY;
    *out={f->vn->identity,revision,info.size};return 0;
}
static bool vfs_snapshot_matches(file* f,const char* path,const FileSnapshot& expected){
    storage_guard guard;FileSnapshot current{};
    return vfs_file_snapshot(f,path,&current)==0&&current.identity==expected.identity&&
        current.revision==expected.revision&&((expected.revision&FILE_SNAPSHOT_APPEND_ONLY)?current.size>=expected.size:current.size==expected.size);
}
// -1 keeps the descriptor open; -2 closes it but leaves the source in place.
// Holding the filesystem mutex covers validation, close, and namespace removal.
static int vfs_consume_snapshot(file* f,const char* path,const FileSnapshot& expected){
    storage_guard guard;
    if(!f||f->refcount!=1||(expected.revision&FILE_SNAPSHOT_APPEND_ONLY)||!vfs_snapshot_matches(f,path,expected))return -1;
    vfs_close(f);return vfs_unlink(path)==0?0:-2;
}
// Keep the two leaf-name buffers out of callers that already hold full paths.
static __attribute__((noinline)) int vfs_publish(const char* staged,const char* target){
    storage_guard guard;char from[256],to[256];
    vnode* dir=vfs_namei_parent(staged,from);vnode* destination=vfs_namei_parent(target,to);
    if(!dir||dir!=destination||!strcmp(from,to)||!dir->ops||!dir->ops->lookup)return -1;
    vnode* input=dir->ops->lookup(dir,from);vnode* previous=dir->ops->lookup(dir,to);
    if(!input||input==previous||input->type!=VnodeType::FILE||vfs_follow_mount(input)!=input||
       (previous&&(previous->type!=VnodeType::FILE||vfs_follow_mount(previous)!=previous)))return -1;
    if(dir->ops->publish)return dir->ops->publish(dir,from,to);
    if(!previous)return vfs_rename(staged,target);
    if(vfs_exchange(staged,target)!=0)return -1;
    // Publication succeeded. Leaving an old staged inode is safer than
    // reporting a retryable publication failure after an already committed swap.
    vfs_unlink(staged);return 0;
}
static int vfs_volume_path(const char* path,char* out){
    storage_guard guard;
    if(!path||path[0]!='/'||!vfs_namei(path))return -1;
    strcpy(out,"/");char prefix[256];unsigned length=strlen(path);if(length>=256)return -1;
    for(unsigned i=1;i<=length;++i){
        if(path[i]&&path[i]!='/')continue;
        for(unsigned j=0;j<i;++j)prefix[j]=path[j];prefix[i]=0;
        // Reject noncanonical paths rather than guessing the owning mount.
        const char* leaf=prefix;for(const char* p=prefix;*p;++p)if(*p=='/')leaf=p+1;
        if(!strcmp(leaf,".")||!strcmp(leaf,".."))return -1;
        vnode* vn=vfs_namei(prefix);
        for(unsigned m=0;m<vfs_mount_count;++m)if(vn==vfs_mounts[m].root){
            if(vn->type!=VnodeType::DIRECTORY)return -1;strcpy(out,prefix);break;
        }
    }return 0;
}
static int vfs_mount_path(uint64_t index,char* out){
    storage_guard guard;
    if(!index){strcpy(out,"/");return 1;}
    for(unsigned m=0;m<vfs_mount_count;++m)if(vfs_mounts[m].path[0]&&vfs_mounts[m].root->type==VnodeType::DIRECTORY){
        if(!--index){strcpy(out,vfs_mounts[m].path);return 1;}
    }return 0;
}
#endif
