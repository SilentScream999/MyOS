#ifndef WYZAR_ZIP_ARCHIVE_H
#define WYZAR_ZIP_ARCHIVE_H
#include "native_tools.h"
#include "native_memory.h"
// ZIP record layout: https://pkware.cachefly.net/webdocs/casestudies/APPNOTE.TXT
// Bounded single-disk ZIP32/ZIP64, stored/Deflate, ASCII paths only.
static uint16_t zip16(const uint8_t* p){return p[0]|(uint16_t)p[1]<<8;}
static uint32_t zip32(const uint8_t* p){return zip16(p)|(uint32_t)zip16(p+2)<<16;}
static uint64_t zip64(const uint8_t* p){return zip32(p)|(uint64_t)zip32(p+4)<<32;}
struct ZipCrcTable {
    uint32_t values[256]{};
    constexpr ZipCrcTable(){for(unsigned i=0;i<256;++i){uint32_t value=i;for(unsigned bit=0;bit<8;++bit)value=(value>>1)^(0xedb88320u&-(value&1));values[i]=value;}}
};
static constexpr ZipCrcTable zip_crc_table;
static uint32_t zip_crc_update(uint32_t crc,const uint8_t* data,unsigned size){
    for(unsigned i=0;i<size;++i)crc=(crc>>8)^zip_crc_table.values[(crc^data[i])&255];return crc;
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
    char name[256];uint64_t compressed,size,offset,data_offset;uint32_t crc;
    uint16_t method,flags,time,date;bool directory;
};
struct ZipArchive {
    static constexpr unsigned max_entries=4096;
    // The VFS seek ABI is signed 64-bit. Keep every range and sum within it.
    static constexpr uint64_t max_compressed=INT64_MAX,max_output=INT64_MAX,
        max_total=INT64_MAX,max_archive=INT64_MAX;
    NativeBuffer<ZipEntry,max_entries> entries;
    int64_t fd=-1;uint64_t bytes=0,central=0,central_end=0,cursor=0,total=0;
    unsigned count=0,expected=0;bool indexing=false,ready=false,is_zip64=false;
    char path[256]{};const char* error="Open a ZIP archive.";
    FileSnapshot identity{};
    uint8_t tail[65557]{};
    bool read(uint64_t at,void* output,unsigned size){
        if(fd<0||at>bytes||size>bytes-at||sys_lseek(fd,(int64_t)at,0)!=(int64_t)at)return false;
        unsigned done=0;while(done<size){uint64_t n=sys_read(fd,(char*)output+done,size-done);if(!n||n>size-done)return false;done+=(unsigned)n;}return true;
    }
    void close(){if(fd>=0)sys_close(fd);fd=-1;indexing=ready=false;}
    bool fail(const char* reason){error=reason;close();return false;}
    bool unchanged(){return fd>=0&&sys_validate(fd,path,&identity)==0;}
    struct Extended {uint64_t size,compressed,offset;uint32_t disk;bool present=false;};
    bool extra_fields(uint64_t at,unsigned length,bool local,bool need_size,bool need_compressed,bool need_offset,bool need_disk,Extended& fields){
        // Reuse the end-record buffer after its values have been copied out.
        // A full extra area is <=65,535 bytes; unknown TLVs need no tiny reads.
        if(length&&!read(at,tail,length))return false;
        unsigned cursor=0;
        while(cursor<length){
            if(length-cursor<4)return false;
            unsigned tag=zip16(tail+cursor),size=zip16(tail+cursor+2);cursor+=4;
            if(size>length-cursor)return false;
            if(tag==1){
                if(fields.present)return false;fields.present=true;
                unsigned required=local?16:(need_size?8:0)+(need_compressed?8:0)+(need_offset?8:0)+(need_disk?4:0);
                if(size<required)return false;
                const uint8_t* p=tail+cursor;
                if(local||need_size){fields.size=zip64(p);p+=8;}
                if(local||need_compressed){fields.compressed=zip64(p);p+=8;}
                if(need_offset){fields.offset=zip64(p);p+=8;}
                if(need_disk)fields.disk=zip32(p);
            }
            cursor+=size;
        }
        return fields.present||!(need_size||need_compressed||need_offset||need_disk);
    }
    bool descriptor(uint64_t at,const ZipEntry& entry,bool wide){
        unsigned payload=wide?20:12;uint8_t data[24]{};
        if(at>central||central-at<payload)return false;
        unsigned available=central-at<sizeof(data)?(unsigned)(central-at):sizeof(data);
        if(!read(at,data,available))return false;
        // CRC itself can equal the optional signature. Try both legal layouts.
        for(unsigned start=0;start<=4;start+=4){
            if(start&&(zip32(data)!=0x08074b50u||available<start+payload))continue;
            if(zip32(data+start)!=entry.crc)continue;
            uint64_t compressed=wide?zip64(data+start+4):zip32(data+start+4);
            uint64_t size=wide?zip64(data+start+12):zip32(data+start+8);
            if(compressed==entry.compressed&&size==entry.size)return true;
        }
        return false;
    }
    bool open(const char* value){
        close();count=expected=0;total=0;is_zip64=false;file_info info{};
        if(!value||value[0]!='/'||native_length(value)>=256||sys_stat(value,&info)!=0||info.type!=1||info.size<22||info.size>max_archive)
            return fail("Choose a readable ZIP file within the filesystem seek limit.");
        bytes=info.size;native_copy(path,256,value);fd=(int64_t)sys_open(path,0);
        if(fd<0||sys_snapshot(fd,path,&identity)!=0)return fail("Could not open or identify this archive.");
        unsigned amount=bytes<sizeof(tail)?(unsigned)bytes:sizeof(tail);
        if(!read(bytes-amount,tail,amount))return fail("Could not read the ZIP directory.");
        int found=-1;
        for(int i=(int)amount-22;i>=0;--i)if(zip32(tail+i)==0x06054b50u&&i+22+zip16(tail+i+20)==amount){found=i;break;}
        if(found<0)return fail("ZIP end record missing or truncated.");
        const uint8_t* end=tail+found;
        unsigned disk=zip16(end+4),directory_disk=zip16(end+6),disk_entries=zip16(end+8),all_entries=zip16(end+10);
        uint64_t legacy_size=zip32(end+12),legacy_offset=zip32(end+16),end_offset=bytes-amount+found;
        bool required=disk==65535||directory_disk==65535||disk_entries==65535||all_entries==65535||legacy_size==0xffffffffu||legacy_offset==0xffffffffu;
        uint8_t locator[20]{};bool located=end_offset>=20&&read(end_offset-20,locator,20)&&zip32(locator)==0x07064b50u;
        uint64_t entry_count=all_entries,size=legacy_size;central=legacy_offset;
        if(located){
            if(zip32(locator+4)||zip32(locator+16)!=1)return fail("Split ZIP64 archives are not supported.");
            uint64_t record=zip64(locator+8),locator_at=end_offset-20;uint8_t header[56];
            if(record>locator_at||locator_at-record<56||!read(record,header,56)||zip32(header)!=0x06064b50u||
               zip64(header+4)<44||zip64(header+4)!=locator_at-record-12||zip16(header+14)<45)
                return fail("Invalid ZIP64 end record or locator.");
            if(zip32(header+16)||zip32(header+20)||zip64(header+24)!=zip64(header+32))return fail("Split ZIP64 archives are not supported.");
            entry_count=zip64(header+32);size=zip64(header+40);central=zip64(header+48);
            if((disk!=0&&disk!=65535)||(directory_disk!=0&&directory_disk!=65535)||
               (disk_entries!=65535&&disk_entries!=entry_count)||(all_entries!=65535&&all_entries!=entry_count)||
               (legacy_size!=0xffffffffu&&legacy_size!=size)||(legacy_offset!=0xffffffffu&&legacy_offset!=central))
                return fail("ZIP32 and ZIP64 end records disagree.");
            end_offset=record;is_zip64=true;
        }else if(required)return fail("ZIP64 end record or locator is missing.");
        else if(disk||directory_disk||disk_entries!=all_entries)return fail("Split archives are not supported.");
        if(entry_count>max_entries)return fail("Archive exceeds the 4,096-entry application limit.");
        if(central>end_offset||size>end_offset-central||size!=end_offset-central)return fail("Invalid ZIP directory bounds.");
        if(!entries.ensure(entry_count))return fail("Not enough memory for the archive directory.");
        expected=(unsigned)entry_count;central_end=end_offset;cursor=central;indexing=true;error="Reading archive directory...";return true;
    }
    void step(unsigned budget=16){
        if(!indexing)return;
        if(!unchanged()){fail("Archive changed or became unavailable.");return;}
        while(indexing&&budget--){
            if(count==expected){
                if(cursor!=central_end){fail("ZIP directory length does not match its entries.");return;}
                indexing=false;ready=true;error=count?(is_zip64?"Ready (ZIP64). Extract all creates a new folder.":"Ready. Extract all creates a new folder."):"Empty ZIP archive.";return;
            }
            uint8_t header[46];
            if(cursor>central_end||central_end-cursor<46||!read(cursor,header,46)||zip32(header)!=0x02014b50u){fail("Invalid ZIP directory entry.");return;}
            unsigned names=zip16(header+28),extra=zip16(header+30),comment=zip16(header+32);
            uint64_t record=46ull+names+extra+comment;
            if(!names||names>=256||record>central_end-cursor){fail("Invalid ZIP name or directory range.");return;}
            ZipEntry entry{};entry.flags=zip16(header+8);entry.method=zip16(header+10);entry.crc=zip32(header+16);
            entry.time=zip16(header+12);entry.date=zip16(header+14);
            Extended fields{zip32(header+24),zip32(header+20),zip32(header+42),zip16(header+34)};
            bool size64=fields.size==0xffffffffu,compressed64=fields.compressed==0xffffffffu,offset64=fields.offset==0xffffffffu,disk64=fields.disk==65535;
            if(!extra_fields(cursor+46+names,extra,false,size64,compressed64,offset64,disk64,fields)||
               ((size64||compressed64||offset64||disk64)&&zip16(header+6)<45)){fail("Missing or malformed ZIP64 directory extra fields.");return;}
            if(fields.disk){fail("Split ZIP entries are not supported.");return;}
            entry.size=fields.size;entry.compressed=fields.compressed;entry.offset=fields.offset;is_zip64|=fields.present;
            if((entry.flags&~(0x800u|8u|6u))||(entry.method!=0&&entry.method!=8)){fail("Encrypted or unsupported ZIP compression.");return;}
            if(entry.compressed>max_compressed||entry.size>max_output||entry.size>max_total-total){fail("ZIP exceeds filesystem seek or total extraction limits.");return;}
            if(!read(cursor+46,entry.name,names)){fail("ZIP filename read failed.");return;}
            for(unsigned i=0;i<names;++i)if(!entry.name[i]){fail("ZIP name contains a null byte.");return;}
            entry.name[names]=0;entry.directory=entry.name[names-1]=='/';
            unsigned mode=(zip32(header+38)>>16)&0170000u;bool unix_host=header[5]==3;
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
            if(entry.offset>central||central-entry.offset<30||!read(entry.offset,local,30)||zip32(local)!=0x04034b50u||
               zip16(local+6)!=entry.flags||zip16(local+8)!=entry.method||zip16(local+26)!=names){fail("ZIP local header does not match directory.");return;}
            uint64_t header_bytes=30ull+names+zip16(local+28);
            if(header_bytes>central-entry.offset){fail("ZIP local extra area exceeds its data range.");return;}
            entry.data_offset=entry.offset+header_bytes;
            if(entry.compressed>central-entry.data_offset||!read(entry.offset+30,local_name,names)||!tool_equal(local_name,entry.name)){
                fail("ZIP data range or local filename is invalid.");return;}
            Extended local_fields{zip32(local+22),zip32(local+18),0,0};
            bool local_size64=local_fields.size==0xffffffffu,local_compressed64=local_fields.compressed==0xffffffffu;
            if(!extra_fields(entry.offset+30+names,zip16(local+28),true,local_size64,local_compressed64,false,false,local_fields)||
               (local_fields.present&&zip16(local+4)<45)){fail("Missing or malformed ZIP64 local extra fields.");return;}
            is_zip64|=local_fields.present;
            if(!(entry.flags&8)){
                if(zip32(local+14)!=entry.crc||local_fields.compressed!=entry.compressed||local_fields.size!=entry.size){fail("ZIP local sizes/checksum do not match directory.");return;}
            }else {
                bool sizes=(local_fields.size==0||local_fields.size==UINT64_MAX||local_fields.size==entry.size)&&
                    (local_fields.compressed==0||local_fields.compressed==UINT64_MAX||local_fields.compressed==entry.compressed);
                if(!sizes||(zip32(local+14)&&zip32(local+14)!=entry.crc)||
                   !descriptor(entry.data_offset+entry.compressed,entry,local_fields.present||size64||compressed64)){
                    fail("ZIP data descriptor or local placeholders do not match directory.");return;}
            }
            entries[count++]=entry;total+=entry.size;cursor+=record;
        }
    }
};
extern "C" int archive_inflate(char*,unsigned,const char*,unsigned);
#endif
