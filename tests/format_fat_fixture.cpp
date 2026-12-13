// Format a private test image with the same pinned FatFs as the guest.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include "third_party/fatfs/ff.h"
#include "third_party/fatfs/diskio.h"
static FILE* image;
static constexpr LBA_t sectors=64*1024*1024/512;
extern "C" {PARTITION VolToPart[8]={{0,0}};}
extern "C" DSTATUS disk_initialize(BYTE id){return id||!image?STA_NOINIT:0;}
extern "C" DSTATUS disk_status(BYTE id){return disk_initialize(id);}
extern "C" DRESULT disk_read(BYTE id,BYTE*out,LBA_t sector,UINT count){
    return id||sector>=sectors||count>sectors-sector||fseek(image,sector*512,SEEK_SET)||fread(out,512,count,image)!=count?RES_ERROR:RES_OK;
}
extern "C" DRESULT disk_write(BYTE id,const BYTE*in,LBA_t sector,UINT count){
    return id||sector>=sectors||count>sectors-sector||fseek(image,sector*512,SEEK_SET)||fwrite(in,512,count,image)!=count?RES_ERROR:RES_OK;
}
extern "C" DRESULT disk_ioctl(BYTE id,BYTE op,void*out){
    if(id)return RES_PARERR;
    if(op==CTRL_SYNC)return fflush(image)||fsync(fileno(image))?RES_ERROR:RES_OK;
    if(op==GET_SECTOR_COUNT){*(LBA_t*)out=sectors;return RES_OK;}
    if(op==GET_BLOCK_SIZE){*(DWORD*)out=1;return RES_OK;}return RES_PARERR;
}
extern "C" DWORD get_fattime(){return (46u<<25)|(12u<<21)|(6u<<16);}
int main(int argc,char**argv){
    if(argc!=3&&argc!=4)return 2;image=fopen(argv[1],"w+b");if(!image||ftruncate(fileno(image),sectors*512))return 1;
    MKFS_PARM options{};options.fmt=(!strcmp(argv[2],"exfat")?FM_EXFAT:FM_FAT32)|FM_SFD;
    unsigned char work[65536];FRESULT result=f_mkfs("0:",&options,work,sizeof(work));
    if(result==FR_OK){
        FATFS fs{};result=f_mount(&fs,"0:",1);
        if(result==FR_OK)result=f_setlabel(argc==4?"0:470":"0:SAFETYUSB");
        if(result==FR_OK&&argc==4){
            FILE* source=fopen(argv[3],"rb");
            if(!source)return 1;
            FIL song{};result=f_open(&song,"0:/sleep.mp3",FA_CREATE_ALWAYS|FA_WRITE);
            if(result==FR_OK){
                size_t n;
                while((n=fread(work,1,sizeof(work),source))){
                    UINT written;
                    result=f_write(&song,work,n,&written);
                    if(result!=FR_OK||written!=n)return 1;
                }
                if(ferror(source))return 1;
                result=f_close(&song);
            }
            fclose(source);
        }
        f_mount(nullptr,"0:",0);
    }
    fclose(image);if(result!=FR_OK)fprintf(stderr,"Fixture format failed: %u\n",result);return result==FR_OK?0:1;
}
