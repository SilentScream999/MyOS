#ifndef WYZAR_ZIP_ARCHIVE_H
#define WYZAR_ZIP_ARCHIVE_H
#include "native_tools.h"
// ZIP record layout: https://pkware.cachefly.net/webdocs/casestudies/APPNOTE.TXT
// Deliberately bounded, single-disk ZIP32, stored/Deflate, ASCII paths only.
static uint16_t zip16(const uint8_t* p){return p[0]|(uint16_t)p[1]<<8;}
static uint32_t zip32(const uint8_t* p){return zip16(p)|(uint32_t)zip16(p+2)<<16;}
static uint32_t zip_crc_update(uint32_t crc,const uint8_t* data,unsigned size){
    for(unsigned i=0;i<size;++i){crc^=data[i];for(int b=0;b<8;++b)crc=(crc>>1)^(0xedb88320u&-(crc&1));}return crc;
}
static bool zip_path(const char* value,bool directory){
    unsigned n=native_length(value);if(!n||n>=256||value[0]=='/')return false;
    unsigned start=0;
    for(unsigned i=0;i<=n;++i){unsigned c=(unsigned char)value[i];
        if(i<n&&(c<32||c>126||c=='\\'||c==':'))return false;
        if(!c||c=='/'){unsigned bytes=i-start;
            if(!bytes){if(i==n&&directory&&i>0)return true;return false;}
            if((bytes==1&&value[start]=='.')||(bytes==2&&value[start]=='.'&&value[start+1]=='.'))return false;
            // FAT path handling may normalize trailing spaces/dots, including
            // dot-like parent components. Reject aliases before any writes.
            if(value[i-1]=='.'||value[i-1]==' ')return false;
            start=i+1;}
    }
    return directory?value[n-1]=='/':value[n-1]!='/';
}
struct ZipEntry {
    char name[256];uint32_t compressed,size,crc,offset,data_offset;uint16_t method,flags;bool directory;
};
struct ZipArchive {
    static constexpr unsigned max_entries=4096,max_compressed=0x7fffffffu,max_output=0x7fffffffu;
    static constexpr uint64_t max_total=0xffffffffull,max_archive=0xffffffffull;
    ZipEntry entries[max_entries]{};
    int64_t fd=-1;uint64_t bytes=0,central=0,central_end=0,cursor=0,total=0;
    unsigned count=0,expected=0;bool indexing=false,ready=false;
    char path[256]{};const char* error="Open a ZIP archive.";
    FileSnapshot identity{};
    uint8_t tail[65557]{};
    bool read(uint64_t at,void* output,unsigned size){
        if(fd<0||at>bytes||size>bytes-at||sys_lseek(fd,at,0)!=(int64_t)at)return false;
        unsigned done=0;while(done<size){uint64_t n=sys_read(fd,(char*)output+done,size-done);if(!n||n>size-done)return false;done+=(unsigned)n;}return true;
    }
    void close(){if(fd>=0)sys_close(fd);fd=-1;indexing=ready=false;}
    bool fail(const char* reason){error=reason;close();return false;}
    bool unchanged(){return fd>=0&&sys_validate(fd,path,&identity)==0;}
    bool open(const char* value){
        close();count=expected=0;total=0;file_info info{};
        if(!value||value[0]!='/'||native_length(value)>=256||sys_stat(value,&info)!=0||info.type!=1||info.size<22||info.size>max_archive)
            return fail("Choose a readable ZIP file (ZIP32, below 4 GiB).");
        bytes=info.size;native_copy(path,256,value);fd=(int64_t)sys_open(path,0);
        if(fd<0||sys_snapshot(fd,path,&identity)!=0)return fail("Could not open or identify this archive.");
        unsigned amount=bytes<sizeof(tail)?(unsigned)bytes:sizeof(tail);
        if(!read(bytes-amount,tail,amount))return fail("Could not read the ZIP directory.");
        int found=-1;
        for(int i=(int)amount-22;i>=0;--i)if(zip32(tail+i)==0x06054b50u&&i+22+zip16(tail+i+20)==amount){found=i;break;}
        if(found<0)return fail("ZIP end record missing or truncated.");
        const uint8_t* end=tail+found;
        if(zip16(end+4)||zip16(end+6)||zip16(end+8)!=zip16(end+10))return fail("Split archives are not supported.");
        expected=zip16(end+10);central=zip32(end+16);uint64_t size=zip32(end+12);
        if(expected==65535||central==0xffffffffu||size==0xffffffffu)return fail("ZIP64 archives are not supported.");
        if(expected>max_entries)return fail("Archive exceeds the 4,096-entry limit.");
        uint64_t end_offset=bytes-amount+found;
        if(central>end_offset||size>end_offset-central||central+size!=end_offset)return fail("Invalid ZIP directory bounds.");
        central_end=central+size;cursor=central;indexing=true;error="Reading archive directory...";return true;
    }
    void step(unsigned budget=16){
        if(!indexing)return;
        if(!unchanged()){fail("Archive changed or became unavailable.");return;}
        while(indexing&&budget--){
            if(count==expected){
                if(cursor!=central_end){fail("ZIP directory length does not match its entries.");return;}
                indexing=false;ready=true;error=count?"Ready. Extract all creates a new folder.":"Empty ZIP archive.";return;
            }
            uint8_t header[46];
            if(cursor>central_end||central_end-cursor<46||!read(cursor,header,46)||zip32(header)!=0x02014b50u){fail("Invalid ZIP directory entry.");return;}
            unsigned names=zip16(header+28),extra=zip16(header+30),comment=zip16(header+32);
            uint64_t record=46ull+names+extra+comment;
            if(!names||names>=256||record>central_end-cursor||zip16(header+34)){fail("Invalid ZIP name or split entry.");return;}
            ZipEntry entry{};entry.flags=zip16(header+8);entry.method=zip16(header+10);entry.crc=zip32(header+16);
            entry.compressed=zip32(header+20);entry.size=zip32(header+24);entry.offset=zip32(header+42);
            if((entry.flags&~(0x800u|8u|6u))||(entry.method!=0&&entry.method!=8)){fail("Encrypted or unsupported ZIP compression.");return;}
            if(entry.compressed>max_compressed||entry.size>max_output||entry.size>max_total-total){fail("ZIP exceeds compressed, per-file or total extraction limits.");return;}
            if(!read(cursor+46,entry.name,names)){fail("ZIP filename read failed.");return;}
            for(unsigned i=0;i<names;++i)if(!entry.name[i]){fail("ZIP name contains a null byte.");return;}
            entry.name[names]=0;entry.directory=entry.name[names-1]=='/';
            unsigned mode=(zip32(header+38)>>16)&0170000u;
            bool unix_host=header[5]==3;
            if((unix_host&&mode&&mode!=(entry.directory?0040000u:0100000u))||!zip_path(entry.name,entry.directory)){
                fail("Unsafe ZIP path, link, device or unsupported filename.");return;}
            if(entry.directory&&(entry.size||entry.crc)){fail("Directory entries must have no data.");return;}
            if(entry.method==0&&entry.size!=entry.compressed){fail("Stored ZIP entry has inconsistent lengths.");return;}
            for(unsigned i=0;i<count;++i){
                const auto& other=entries[i];unsigned n=native_length(other.name),m=names;
                unsigned a=n-(other.directory?1:0),b=m-(entry.directory?1:0);
                bool same=a==b;for(unsigned k=0;same&&k<a;++k)if(other.name[k]!=entry.name[k])same=false;
                bool parent=false;if(!other.directory&&a<m&&entry.name[a]=='/'){parent=true;for(unsigned k=0;parent&&k<a;++k)parent=other.name[k]==entry.name[k];}
                if(!entry.directory&&b<n&&other.name[b]=='/'){bool prefix=true;for(unsigned k=0;prefix&&k<b;++k)prefix=entry.name[k]==other.name[k];parent|=prefix;}
                if(same||parent){fail("ZIP contains duplicate paths or file/folder conflicts.");return;}
            }
            uint8_t local[30];char local_name[256]{};
            if(entry.offset>=central||!read(entry.offset,local,30)||zip32(local)!=0x04034b50u||
               zip16(local+6)!=entry.flags||zip16(local+8)!=entry.method||zip16(local+26)!=names){fail("ZIP local header does not match directory.");return;}
            uint64_t data=(uint64_t)entry.offset+30+names+zip16(local+28);
            if(data>central||entry.compressed>central-data||!read(entry.offset+30,local_name,names)||!tool_equal(local_name,entry.name)){
                fail("ZIP data range or local filename is invalid.");return;}
            if(!(entry.flags&8)&&(zip32(local+14)!=entry.crc||zip32(local+18)!=entry.compressed||zip32(local+22)!=entry.size)){
                fail("ZIP local sizes/checksum do not match directory.");return;}
            entry.data_offset=(uint32_t)data;entries[count++]=entry;total+=entry.size;cursor+=record;
        }
    }
};
extern "C" int archive_inflate(char*,unsigned,const char*,unsigned);
#endif
