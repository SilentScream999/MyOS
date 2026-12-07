// Freestanding integration probe, run inside the disposable QEMU guest.
#include "user/native_ui.h"
static unsigned length(const char* s){unsigned n=0;while(s[n])++n;return n;}
static void signal(const char* s){native_call(217,0,(uint64_t)s,length(s));native_call(1,1,(uint64_t)s,length(s));}
[[noreturn]] static void fail(const char* s){signal(s);native_call(60,1);for(;;){}}
static void require(bool okay,const char* s){if(!okay)fail(s);}
static void put(const char* path,const char* value){require(sys_replace(path,value,length(value))==0,"safety:FAIL write");}
static bool exists(const char* path){file_info info{};return sys_stat(path,&info)==0;}
static void same(const char* path,const char* value){char out[128]={};uint64_t fd=sys_open(path,0);
    require(fd!=(uint64_t)-1,"safety:FAIL missing file");uint64_t n=sys_read(fd,out,127);sys_close(fd);
    require(n==length(value),"safety:FAIL length");for(unsigned i=0;i<n;++i)require(out[i]==value[i],"safety:FAIL content");}
static void folder(const char* path){if(!exists(path))require(sys_mkdir(path,0755)==0,"safety:FAIL mkdir");}
static void child(const char* parent,const char* name,char* out){
    unsigned n=0;while(parent[n]){out[n]=parent[n];++n;}if(n>1)out[n++]='/';
    for(unsigned i=0;name[i];++i){require(n<255,"safety:FAIL path");out[n++]=name[i];}out[n]=0;
}
static void large(const char* path){
    static char bytes[65536];for(char& c:bytes)c='X';uint64_t fd=sys_open(path,0xc1);
    require(fd!=(uint64_t)-1,"safety:FAIL create large");
    for(unsigned i=0;i<64;++i)require(sys_write(fd,bytes,sizeof(bytes))==sizeof(bytes),"safety:FAIL write large");
    require(native_call(74,fd)==0,"safety:FAIL sync large");sys_close(fd);
}
static void verify_common(){
    same("/home/safety/inbox/folder/sub/hidden","folder survives");
    require(!exists("/home/safety/purge/folder"),"safety:FAIL recursive delete");
    require(!exists("/home/safety/empty/empty.txt"),"safety:FAIL empty Trash");
    file_info info{};require(sys_stat("/home/safety/moved/tree/a.bin",&info)==0&&info.size==4194304,"safety:FAIL move A");
    require(sys_stat("/home/safety/moved/tree/sub/b.bin",&info)==0&&info.size==4194304,"safety:FAIL move B");
    require(exists("/run/boot.log"),"safety:FAIL skipped protected file");
}
static int compare_name(const char* a,const char* b){
    while(*a&&*b){unsigned x=*a++,y=*b++;if(x>='A'&&x<='Z')x+=32;if(y>='A'&&y<='Z')y+=32;if(x!=y)return x<y?-1:1;}
    return *a?1:*b?-1:0;
}
static void bootlog_copy_test(){
    uint64_t log=sys_open("/bootlog.txt",0);FileSnapshot captured{};
    require(log!=(uint64_t)-1&&sys_snapshot(log,"/bootlog.txt",&captured)==0&&captured.size>0,"safety:FAIL live log snapshot");
    require(captured.revision&FILE_SNAPSHOT_APPEND_ONLY,"safety:FAIL missing log prefix flag");
    require(sys_consume(log,"/bootlog.txt",&captured)==-1,"safety:FAIL log removal allowed");
    if(!exists("/home/safety/bootlog-started")){
        sys_close(log);unsigned row=0;bool found=false;
        for(uint64_t i=0;i<8192;++i){char name[256];uint64_t size,type;int64_t n=sys_readdir("/",i,name,&size,&type);if(n<=0)break;
            if(name[0]=='.')continue;
            if(!compare_name(name,"bootlog.txt")){found=true;continue;}
            if(type==2||compare_name(name,"bootlog.txt")<0)++row;
        }
        require(found,"safety:FAIL log missing from root listing");put("/home/safety/bootlog-started","1");
        char message[96]="safety:bootlog-ready:",number[24];native_number(row,number);unsigned at=length(message);
        for(unsigned i=0;number[i];++i)message[at++]=number[i];message[at]=0;signal(message);
    }else{
        file_info exported{};require(sys_stat("/home/bootlog.txt",&exported)==0&&exported.size>0&&exported.size<=captured.size,"safety:FAIL exported log size");
        uint64_t copy=sys_open("/home/bootlog.txt",0);require(copy!=(uint64_t)-1,"safety:FAIL exported log open");
        char original[4096],saved[4096];uint64_t remaining=exported.size;
        while(remaining){uint64_t amount=remaining>sizeof(saved)?sizeof(saved):remaining;
            require(sys_read(log,original,amount)==amount&&sys_read(copy,saved,amount)==amount,"safety:FAIL log read");
            for(unsigned i=0;i<amount;++i)require(original[i]==saved[i],"safety:FAIL log prefix content");remaining-=amount;
        }
        sys_close(copy);sys_close(log);
        put("/home/safety/bootlog-report","PASS GUI copy /bootlog.txt to /home/bootlog.txt; full captured prefix matches live log\n");
        signal("safety:bootlog-passed");
    }
}
extern "C" void _start(){
    folder("/home/safety");
    if(exists("/home/replace-copy-test")){
        char usb[256]={},target[256],stage[256];
        for(unsigned retry=0;retry<100&&!usb[0];++retry){
            for(unsigned i=0;i<32;++i){char mount[256];int64_t n=native_call(221,3,i,(uint64_t)mount,256);if(n<=0)break;
                if(mount[0]=='/'&&mount[1]=='m'&&mount[2]=='n'&&mount[3]=='t'&&mount[4]=='/'&&native_call(221,1,(uint64_t)mount)==1)native_copy(usb,256,mount);}
            if(!usb[0])native_call(35,100);
        }
        require(usb[0],"safety:FAIL replacement mount");child(usb,"audio-status.txt",target);
        if(!exists("/home/safety/replace-ready")){
            folder("/home/replace-source");put("/home/replace-source/audio-status.txt","new complete diagnostic\n");put(target,"old diagnostic\n");
            put("/home/safety/replace-ready","1");char message[300]="safety:replace-ready:";native_copy(message+21,279,usb);signal(message);
        }else{
            same(target,"new complete diagnostic\n");same("/home/replace-source/audio-status.txt","new complete diagnostic\n");
            child(usb,".explorer-copy-stack-test.tmp",stage);
            for(unsigned i=0;i<32;++i){put(stage,"new complete diagnostic\n");require(sys_publish(stage,target)==0,"safety:FAIL repeated replacement");native_call(35,1);same(target,"new complete diagnostic\n");}
            signal("safety:replace-passed");
        }
        native_call(60,0);for(;;){}
    }
    if(exists("/home/bootlog-copy-test")){bootlog_copy_test();native_call(60,0);for(;;){}}
    if(!exists("/home/safety/phase")){
        put("/home/safety/guarded","AAAA");uint64_t fd=sys_open("/home/safety/guarded",0);FileSnapshot stamp{};
        require(sys_snapshot(fd,"/home/safety/guarded",&stamp)==0,"safety:FAIL snapshot");
        uint64_t writer=sys_open("/home/safety/guarded",2);require(writer!=(uint64_t)-1,"safety:FAIL writer");
        require(sys_write(writer,"BBBB",4)==4,"safety:FAIL same size edit");sys_close(writer);
        require(sys_validate(fd,"/home/safety/guarded",&stamp)!=0,"safety:FAIL missed mutation");
        require(sys_consume(fd,"/home/safety/guarded",&stamp)==-1,"safety:FAIL unsafe unlink");sys_close(fd);same("/home/safety/guarded","BBBB");
        fd=sys_open("/home/safety/guarded",0);require(sys_snapshot(fd,"/home/safety/guarded",&stamp)==0,"safety:FAIL snapshot 2");
        require(sys_consume(fd,"/home/safety/guarded",&stamp)==0&&!exists("/home/safety/guarded"),"safety:FAIL guarded consume");
        put("/home/safety/target","old complete");put("/home/safety/staged","new complete");
        require(sys_publish("/home/safety/staged","/home/safety/target")==0,"safety:FAIL publication");same("/home/safety/target","new complete");
        char volume[256];require((int64_t)native_call(221,2,(uint64_t)"/tmp",(uint64_t)volume,256)==0,"safety:FAIL volume query");
        require(volume[0]=='/'&&volume[1]=='t'&&volume[2]=='m'&&volume[3]=='p'&&!volume[4],"safety:FAIL tmp mount");
        bool found=false;for(unsigned i=0;i<32;++i){int64_t n=native_call(221,3,i,(uint64_t)volume,256);if(n<=0)break;
            if(volume[0]=='/'&&volume[1]=='t'&&volume[2]=='m'&&volume[3]=='p'&&!volume[4])found=true;}
        require(found,"safety:FAIL mount enumeration");
        char usb[256]={},path[256];
        for(unsigned retry=0;retry<100&&!usb[0];++retry){
            for(unsigned i=0;i<32;++i){char mount[256];int64_t n=native_call(221,3,i,(uint64_t)mount,256);if(n<=0)break;
                if(mount[0]=='/'&&mount[1]=='m'&&mount[2]=='n'&&mount[3]=='t'&&mount[4]=='/'&&
                   native_call(221,1,(uint64_t)mount)==1)native_copy(usb,256,mount);}
            if(!usb[0])native_call(35,100);
        }
        require(usb[0],"safety:FAIL removable mount");put("/home/safety/usb-path",usb);
        child(usb,"usb-trash.txt",path);put(path,"removable Trash");child(usb,"usb-copy.bin",path);large(path);
        child(usb,"old.txt",path);put(path,"old FAT data");char staged[256];child(usb,"stage.tmp",staged);put(staged,"new FAT data");
        require(sys_publish(staged,path)==0,"safety:FAIL FAT publication");same(path,"new FAT data");
        folder("/home/safety/inbox");folder("/home/safety/inbox/folder");folder("/home/safety/inbox/folder/sub");
        put("/home/safety/inbox/folder/sub/hidden","folder survives");
        folder("/home/safety/purge");folder("/home/safety/purge/folder");folder("/home/safety/purge/folder/empty");put("/home/safety/purge/folder/file","remove");
        folder("/home/safety/empty");put("/home/safety/empty/empty.txt","empty me");
        folder("/home/safety/usb-destination");folder("/tmp/trash-check");put("/tmp/trash-check/proof.txt","mounted Trash");
        folder("/home/safety/keep");put("/home/safety/keep/deleted.txt","keep across reboot");
        folder("/tmp/safety-move");folder("/tmp/safety-move/tree");folder("/tmp/safety-move/tree/sub");
        large("/tmp/safety-move/tree/a.bin");large("/tmp/safety-move/tree/sub/b.bin");folder("/home/safety/moved");
        put("/home/safety/phase","1");char ready[256]="safety:ready:";unsigned at=length(ready);
        for(unsigned i=0;usb[i];++i)ready[at++]=usb[i];ready[at]=0;signal(ready);
    }else{
        char phase[4]={};uint64_t fd=sys_open("/home/safety/phase",0);sys_read(fd,phase,3);sys_close(fd);
        verify_common();
        if(phase[0]=='1'){
            same("/tmp/trash-check/proof.txt","mounted Trash");
            char usb[256]={},path[256];uint64_t u=sys_open("/home/safety/usb-path",0);sys_read(u,usb,255);sys_close(u);
            child(usb,"usb-trash.txt",path);same(path,"removable Trash");child(usb,"old.txt",path);same(path,"new FAT data");
            file_info copied{};if(sys_stat("/home/safety/usb-destination/usb-copy.bin",&copied)==0)require(copied.size==4194304,"safety:FAIL partial visible copy");
            require(!exists("/home/safety/keep/deleted.txt"),"safety:FAIL Trash source still present");
            put("/home/safety/phase","2");signal("safety:verified");
        }else{
            same("/home/safety/keep/deleted.txt","keep across reboot");
            put("/home/safety/report","PASS guarded moves, staged publication, mount discovery, GUI Trash/Restore, recursive deletion, cross-volume progress and reboot recovery\n");
            signal("safety:reboot-passed");
        }
    }
    native_call(60,0);for(;;){}
}
