#ifndef WYZAR_ZIP_CREATE_H
#define WYZAR_ZIP_CREATE_H
#include "native_file_dialog.h"
#include "zip_archive.h"
#include "zip_deflate.h"
#include "native_list.h"
// A ZIP is assembled privately, flushed and published only after all sources
// are validated. Source files/directories are never renamed or removed.
struct ZipCreator {
    enum Stage { IDLE, SCAN, PREPARE, HEADER, INPUT, OUTPUT, DESCRIPTOR, DIRECTORY, END } stage=IDLE;
    struct Entry {char source[256],name[256];uint64_t identity,revision,size,offset,compressed;uint32_t crc;uint16_t method,time,date;bool directory,wide;};
    struct Folder {char source[256],name[256];uint64_t next;};
    NativeBuffer<Entry,ZipArchive::max_entries> entries;Folder stack[128]{};
    NativeList<NativePath> roots;char base[256]{},target[256]{},temporary[256]{};
    unsigned root_count=0,root_index=0,depth=0,count=0,index=0,central_index=0,nonce=0;
    uint64_t total=0,done=0,position=0,central_offset=0;
    int64_t source=-1,output=-1;FileSnapshot snapshot{};
    uint8_t input[ZipDeflater::chunk]{};ZipDeflater deflater;
    unsigned read_bytes=0,block_size=0,block_written=0;uint64_t source_read=0;
    uint8_t* block=nullptr;uint32_t checksum=~0u;
    bool success=false,cancelled=false,force_zip64=false,uses_zip64=false;
    const char* message="Select files or folders to create a ZIP.";
    bool active()const{return stage!=IDLE;}
    static bool within(const char* path,const char* root){
        unsigned n=native_length(root);if(native_length(path)<n)return false;
        for(unsigned i=0;i<n;++i){unsigned a=(unsigned char)path[i],b=(unsigned char)root[i];
            if(a>='A'&&a<='Z')a+=32;if(b>='A'&&b<='Z')b+=32;if(a!=b)return false;}
        return (n==1&&root[0]=='/')||!path[n]||path[n]=='/';
    }
    static bool within_exact(const char* path,const char* root){
        unsigned n=native_length(root);if(native_length(path)<n)return false;
        for(unsigned i=0;i<n;++i)if(path[i]!=root[i])return false;
        return (n==1&&root[0]=='/')||!path[n]||path[n]=='/';
    }
    void finish(const char* reason){
        if(source>=0)sys_close(source);if(output>=0)sys_close(output);source=output=-1;roots.clear();
        if(temporary[0])sys_unlink(temporary);temporary[0]=0;stage=IDLE;message=reason;
    }
    void cancel(){if(active()){cancelled=true;finish("ZIP creation cancelled. Sources kept; unfinished archive removed.");}}
    static void put16(uint8_t* p,unsigned n){p[0]=(uint8_t)n;p[1]=(uint8_t)(n>>8);}
    static void put32(uint8_t* p,uint32_t n){put16(p,n);put16(p+2,n>>16);}
    static void put64(uint8_t* p,uint64_t n){put32(p,(uint32_t)n);put32(p+4,(uint32_t)(n>>32));}
    bool write(const void* value,unsigned bytes){
        if(position>ZipArchive::max_archive||bytes>ZipArchive::max_archive-position)return false;
        unsigned sent=0;while(sent<bytes){uint64_t n=sys_write(output,(const char*)value+sent,bytes-sent);if(!n||n>bytes-sent)return false;sent+=(unsigned)n;}
        position+=bytes;return true;
    }
    bool add(const char* path,const char* name,uint64_t type){
        if(type!=1&&type!=2){finish("Only regular files and folders can be zipped.");return false;}
        if(count==ZipArchive::max_entries){finish("Selection exceeds the 4,096-entry ZIP limit.");return false;}
        unsigned capacity=entries.capacity?entries.capacity:32;
        if(count==entries.capacity&&!entries.ensure(capacity<ZipArchive::max_entries?capacity*2:capacity)){
            finish("Not enough memory for ZIP entries.");return false;
        }
        char stored[256];if(!native_copy(stored,256,name))return false;
        if(type==2){unsigned n=native_length(stored);if(n>=254){finish("An archive folder path is too long.");return false;}stored[n++]='/';stored[n]=0;}
        if(!zip_path(stored,type==2)){finish("A source name is unsupported in ZIP (ASCII, no trailing dots/spaces).");return false;}
        // Every file snapshot is retained until final publication. Reopening
        // also checks identity so a replacement with the same size is detected.
        file_info info{};if(sys_stat(path,&info)!=0||info.type!=type){finish("A selected source changed or became unavailable.");return false;}
        if(type==1&&(info.size>ZipArchive::max_compressed||info.size>ZipArchive::max_total-total)){finish("ZIP exceeds the filesystem seek or total source limit.");return false;}
        for(unsigned i=0;i<count;++i)if(tool_equal(entries[i].name,stored)){finish("Selection contains duplicate archive paths.");return false;}
        auto& entry=entries[count];entry={};native_copy(entry.source,256,path);native_copy(entry.name,256,stored);
        entry.date=33;entry.time=0;const auto& changed=info.modified;
        if(changed.year>=1980&&changed.year<=2107&&changed.month>=1&&changed.month<=12&&changed.day>=1&&changed.day<=31&&changed.hour<24&&changed.minute<60&&changed.second<60){
            entry.date=(uint16_t)((changed.year-1980)<<9|changed.month<<5|changed.day);
            entry.time=(uint16_t)(changed.hour<<11|changed.minute<<5|changed.second/2);}
        entry.size=type==1?info.size:0;entry.directory=type==2;
        uint64_t blocks=entry.size?(entry.size-1)/ZipDeflater::chunk+1:1;
        bool deflate_fits=blocks<=(ZipArchive::max_compressed-entry.size)/5;
        entry.method=type==1&&deflate_fits?8:0;
        uint64_t bound=entry.method==8?entry.size+blocks*5:entry.size;
        entry.wide=force_zip64||entry.size>=0xffffffffu||bound>=0xffffffffu;
        if(type==1){int64_t fd=(int64_t)sys_open(path,0);FileSnapshot state{};
            if(fd<0||sys_snapshot(fd,path,&state)!=0){if(fd>=0)sys_close(fd);finish("Cannot identify a source file.");return false;}
            sys_close(fd);if(state.size!=info.size){finish("A source file changed while scanning.");return false;}
            entry.identity=state.identity;entry.revision=state.revision;total+=info.size;
        }
        ++count;
        if(type==2){if(depth==128){finish("Folder nesting exceeds 128 levels.");return false;}
            auto& folder=stack[depth++];native_copy(folder.source,256,path);native_copy(folder.name,256,name);folder.next=0;}
        return true;
    }
    bool begin(const char* const* selected,unsigned selected_count,const char* folder,const char* destination,bool force64=false){
        if(active())return false;success=cancelled=false;count=index=root_index=depth=central_index=0;total=done=position=0;
        temporary[0]=0;force_zip64=force64;uses_zip64=false;file_info info{};
        roots.clear();
        if(selected_count>ZipArchive::max_entries){message="Selection exceeds the 4,096-entry ZIP limit.";return false;}
        if(!selected_count||!NativeFileDialog::absolute("/",folder,base)||!NativeFileDialog::absolute("/",destination,target)||
           sys_stat(base,&info)!=0||info.type!=2){message="Choose selected items and a valid destination.";return false;}
        if(sys_stat(target,&info)==0){message="Destination already exists. Choose a different ZIP name.";return false;}
        if(!roots.ensure(selected_count)){message="Not enough selection workspace for ZIP sources.";return false;}root_count=selected_count;
        for(unsigned i=0;i<selected_count;++i){
            if(!NativeFileDialog::absolute("/",selected[i],roots[i])||!within(roots[i],base)||tool_equal(roots[i],base)){
                roots.clear();message="Sources must be below the folder being browsed.";return false;}
            if(within(target,roots[i])){roots.clear();message="The ZIP destination cannot be inside a selected source.";return false;}
        }
        // Selecting a folder and its descendants archives that tree once.
        for(unsigned i=0;i<root_count;++i)if(roots[i][0])for(unsigned j=0;j<root_count;++j)if(i!=j&&roots[j][0]&&within_exact(roots[j],roots[i])){
            if(tool_equal(roots[j],roots[i])&&j<i)continue;file_info parent{};
            if(sys_stat(roots[i],&parent)==0&&parent.type==2)roots[j][0]=0;}
        stage=SCAN;message="Counting files and folders for ZIP...";return true;
    }
    bool check(Entry& entry){
        int64_t fd=(int64_t)sys_open(entry.source,0);if(fd<0)return false;
        FileSnapshot state{entry.identity,entry.revision,entry.size};bool ok=sys_validate(fd,entry.source,&state)==0;sys_close(fd);return ok;
    }
    void step(){
        if(!active())return;
        if(stage==SCAN){
            for(unsigned work=0;work<16&&stage==SCAN;++work){
                if(depth){auto& folder=stack[depth-1];char name[256]{};uint64_t size=0,type=0;
                    int64_t rc=sys_readdir(folder.source,folder.next++,name,&size,&type);
                    if(rc<0){finish("Could not read a source folder. No archive published.");return;}if(!rc){--depth;continue;}
                    if(tool_equal(name,".")||tool_equal(name,".."))continue;
                    char path[256],relative[256];
                    if(!name[0]||!tool_join(folder.source,name,path)||!tool_join("/",name,relative)) {finish("A source path is too long.");return;}
                    // Archive paths have no leading slash; do not normalize components.
                    unsigned a=native_length(folder.name),b=native_length(name);
                    if(a+1+b>=256){finish("An archive path is too long.");return;}
                    memcpy(relative,folder.name,a);relative[a++]='/';memcpy(relative+a,name,b+1);
                    if(!add(path,relative,type))return;
                }else{
                    while(root_index<root_count&&!roots[root_index][0])++root_index;
                    if(root_index==root_count){stage=PREPARE;message="Creating ZIP...";break;}
                    const char* path=roots[root_index++];file_info info{};
                    if(sys_stat(path,&info)!=0){finish("A selected source is unavailable.");return;}
                    unsigned n=native_length(base);const char* relative=path+n;if(*relative=='/')++relative;
                    if(!add(path,relative,info.type))return;
                }
            }
            return;
        }
        if(stage==PREPARE){
            char parent[256];tool_parent(target,parent);
            for(unsigned attempt=0;attempt<128;++attempt){char name[64]=".explorer-zip-",number[24];native_number(++nonce,number);
                unsigned n=native_length(name);native_copy(name+n,sizeof(name)-n,number);
                if(!tool_join(parent,name,temporary)){finish("Temporary ZIP path is too long.");return;}
                output=(int64_t)sys_open(temporary,0xc1);if(output>=0)break;temporary[0]=0;
            }
            if(output<0){finish("Cannot create the temporary ZIP.");return;}
            stage=HEADER;return;
        }
        if(stage==HEADER){
            if(index==count){central_offset=position;central_index=0;stage=DIRECTORY;return;}
            auto& entry=entries[index];entry.offset=position;uses_zip64|=entry.wide||entry.offset>=0xffffffffu;entry.compressed=0;entry.crc=0;
            if(!entry.directory){source=(int64_t)sys_open(entry.source,0);snapshot={entry.identity,entry.revision,entry.size};
                if(source<0||sys_validate(source,entry.source,&snapshot)!=0){finish("A source file changed. No archive published.");return;}}
            uint8_t header[30]{};put32(header,0x04034b50);put16(header+4,entry.wide?45:20);put16(header+6,entry.directory?0:8);put16(header+8,entry.method);
            put16(header+10,entry.time);put16(header+12,entry.date);put16(header+26,native_length(entry.name));
            uint8_t extra[20]{};
            if(entry.wide){put32(header+18,0xffffffffu);put32(header+22,0xffffffffu);put16(header+28,20);
                put16(extra,1);put16(extra+2,16);put64(extra+4,entry.size);put64(extra+12,0);}
            if(!write(header,sizeof(header))||!write(entry.name,native_length(entry.name))||(entry.wide&&!write(extra,sizeof(extra)))){finish("Could not write ZIP header.");return;}
            read_bytes=source_read=0;checksum=~0u;
            if(entry.directory){++index;return;}stage=INPUT;return;
        }
        if(stage==INPUT){auto& entry=entries[index];
            if(sys_validate(source,entry.source,&snapshot)!=0){finish("A source changed during compression.");return;}
            uint64_t remaining=entry.size-source_read;unsigned wanted=remaining>sizeof(input)?sizeof(input):(unsigned)remaining;
            if(read_bytes<wanted){uint64_t n=sys_read(source,(char*)input+read_bytes,wanted-read_bytes);
                if(!n||n>wanted-read_bytes){finish("Could not read a ZIP source.");return;}read_bytes+=(unsigned)n;
                if(read_bytes<wanted)return;}
            source_read+=read_bytes;checksum=zip_crc_update(checksum,input,read_bytes);
            if(entry.method==8){block_size=deflater.encode(input,read_bytes,source_read==entry.size);block=deflater.encoded;
                if(!block_size){finish("Could not encode a ZIP block.");return;}}
            else {block_size=read_bytes;block=input;}
            block_written=0;stage=OUTPUT;return;
        }
        if(stage==OUTPUT){auto& entry=entries[index];
            unsigned left=block_size-block_written;if(left>32768)left=32768;
            if(left){if(left>ZipArchive::max_archive-position||left>ZipArchive::max_compressed-entry.compressed){finish("ZIP output exceeds the filesystem seek limit.");return;}
                uint64_t n=sys_write(output,(const char*)block+block_written,left);
                if(!n||n>left){finish("ZIP write failed. No archive published.");return;}
                block_written+=(unsigned)n;position+=n;entry.compressed+=n;
                if(!entry.wide&&entry.compressed>=0xffffffffu){finish("Compressed member exceeded its reserved ZIP header range.");return;}
                if(block_written<block_size)return;}
            done+=read_bytes;read_bytes=0;stage=source_read==entry.size?DESCRIPTOR:INPUT;return;
        }
        if(stage==DESCRIPTOR){auto& entry=entries[index];
            if(sys_validate(source,entry.source,&snapshot)!=0){finish("A source changed before ZIP completion.");return;}
            sys_close(source);source=-1;entry.crc=~checksum;
            uint8_t trailer[24]{};put32(trailer,0x08074b50);put32(trailer+4,entry.crc);
            if(entry.wide){put64(trailer+8,entry.compressed);put64(trailer+16,entry.size);}
            else {put32(trailer+8,(uint32_t)entry.compressed);put32(trailer+12,(uint32_t)entry.size);}
            if(!write(trailer,entry.wide?24:16)){finish("Could not write ZIP data descriptor.");return;}
            ++index;stage=HEADER;return;
        }
        if(stage==DIRECTORY){
            if(central_index==count){central_index=0;stage=END;return;}
            auto& entry=entries[central_index++];bool offset64=force_zip64||entry.offset>=0xffffffffu;
            uint8_t header[46]{},extra[28]{};unsigned extra_size=0;
            put32(header,0x02014b50);put16(header+4,entry.wide||offset64?45:20);put16(header+6,entry.wide||offset64?45:20);
            put16(header+8,entry.directory?0:8);put16(header+10,entry.method);put16(header+12,entry.time);put16(header+14,entry.date);put32(header+16,entry.crc);
            put32(header+20,entry.wide?0xffffffffu:(uint32_t)entry.compressed);put32(header+24,entry.wide?0xffffffffu:(uint32_t)entry.size);put16(header+28,native_length(entry.name));
            put32(header+38,entry.directory?0x10:0);put32(header+42,offset64?0xffffffffu:(uint32_t)entry.offset);
            if(entry.wide||offset64){put16(extra,1);extra_size=4;
                if(entry.wide){put64(extra+extra_size,entry.size);put64(extra+extra_size+8,entry.compressed);extra_size+=16;}
                if(offset64){put64(extra+extra_size,entry.offset);extra_size+=8;}
                put16(extra+2,extra_size-4);put16(header+30,extra_size);uses_zip64=true;
            }
            if(!write(header,sizeof(header))||!write(entry.name,native_length(entry.name))||(extra_size&&!write(extra,extra_size))){finish("Could not write ZIP directory.");return;}return;
        }
        if(stage==END){
            // Revalidate every file again, including already compressed members.
            if(central_index<count){auto& entry=entries[central_index++];
                if(!entry.directory&&!check(entry)){finish("A source changed. No archive published.");return;}return;}
            uint64_t central_size=position-central_offset;
            bool wide=force_zip64||uses_zip64||central_offset>=0xffffffffu||central_size>=0xffffffffu||count>=65535;
            if(wide){
                uint8_t end64[56]{},locator[20]{};uint64_t record=position;
                put32(end64,0x06064b50);put64(end64+4,44);put16(end64+12,45);put16(end64+14,45);
                put64(end64+24,count);put64(end64+32,count);put64(end64+40,central_size);put64(end64+48,central_offset);
                put32(locator,0x07064b50);put64(locator+8,record);put32(locator+16,1);
                if(!write(end64,sizeof(end64))||!write(locator,sizeof(locator))){finish("Could not write ZIP64 end records.");return;}
            }
            uint8_t end[22]{};put32(end,0x06054b50);put16(end+8,wide?65535:count);put16(end+10,wide?65535:count);
            put32(end+12,wide?0xffffffffu:(uint32_t)central_size);put32(end+16,wide?0xffffffffu:(uint32_t)central_offset);
            if(!write(end,sizeof(end))||native_call(74,output)!=0){finish("Could not flush the ZIP. No archive published.");return;}
            sys_close(output);output=-1;file_info existing{};
            if(sys_stat(target,&existing)==0||sys_rename(temporary,target)!=0){finish("ZIP destination exists or publication failed. Sources kept.");return;}
            temporary[0]=0;success=true;finish(wide?"ZIP64 created. Source files and folders were kept.":"ZIP created. Source files and folders were kept.");
        }
    }
};
#endif
