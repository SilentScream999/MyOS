// SQLITE_OS_OTHER, single-threaded :memory: connections. No file or
// extension access. TEMP_STORE=3 also keeps temporary operations in RAM.
#include <sqlite3.h>
#include <stddef.h>
#include "user/native_platform.h"
static int no_open(sqlite3_vfs* v,const char* path,sqlite3_file* f,int flags,int* actual){
    f->pMethods=NULL;
    return SQLITE_CANTOPEN;
}
static int no_delete(sqlite3_vfs* v,const char* p,int sync){return SQLITE_READONLY;}
static int absent(sqlite3_vfs* v,const char* p,int mode,int* found){
    *found=0;return SQLITE_OK;
}
static int no_path(sqlite3_vfs* v,const char* p,int n,char* out){return SQLITE_CANTOPEN;}
static int random_bytes(sqlite3_vfs* v,int n,char* data){
    int done=0;
    while(done<n){
        int bytes=n-done>256?256:n-done;
        if(native_secure_random(data+done,bytes)!=bytes)break;
        done+=bytes;
    }
    return done;
}
static int sleep_us(sqlite3_vfs* v,int us){
    if(us<=0)return 0;
    long ms=((long)us+999)/1000;
    native_platform_call(35,ms,0,0);
    return ms>2147483?2147483647:ms*1000;
}
static int now(sqlite3_vfs* v,double* julian){
    PlatformClockInfo info;
    if(native_clock_info(&info)<0||!(info.flags&PLATFORM_CLOCK_UTC_VALID))return SQLITE_ERROR;
    *julian=2440587.5+info.utc_seconds/86400.;
    return SQLITE_OK;
}
static sqlite3_vfs memory_vfs={
    .iVersion=1,.szOsFile=sizeof(sqlite3_file),.mxPathname=256,.zName="wyzar-memory",
    .xOpen=no_open,.xDelete=no_delete,.xAccess=absent,.xFullPathname=no_path,
    .xRandomness=random_bytes,.xSleep=sleep_us,.xCurrentTime=now
};
int sqlite3_os_init(void){return sqlite3_vfs_register(&memory_vfs,1);}
int sqlite3_os_end(void){return sqlite3_vfs_unregister(&memory_vfs);}
