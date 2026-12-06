// Run the same mutation contract against RAMFS and the real ext4 adapter.
static RtcTime timestamp_clock{2026,12,5,12,0,1};
static bool timestamp_clock_valid=true;
static bool timestamp_read_clock(RtcTime* out){*out=timestamp_clock;return timestamp_clock_valid;}
static file_info timestamp_info(const char* path){file_info info{};assert(vfs_stat(path,&info)==0);return info;}
static void timestamp_at(unsigned second){timestamp_clock={2026,12,5,12,0,(uint8_t)second};}
static void timestamp_modified(const char* path,unsigned second){
    auto info=timestamp_info(path);assert(info.modified.year==2026&&info.modified.month==12&&
        info.modified.day==5&&info.modified.hour==12&&info.modified.minute==0&&info.modified.second==second);
}
static void run_timestamp_checks(){
    file_time_source=timestamp_read_clock;timestamp_clock_valid=true;timestamp_at(1);
    assert(vfs_mkdir("/time-a")==0&&vfs_mkdir("/time-b")==0);
    timestamp_modified("/",1);timestamp_modified("/time-a",1);
    timestamp_at(2);file f{};assert(vfs_open("/time-a/source",0x42,&f)==0);vfs_close(&f);
    timestamp_modified("/time-a",2);timestamp_modified("/time-b",1);
    auto info=timestamp_info("/time-a/source");assert(info.created.year==2026&&info.created.second==2);
    timestamp_at(3);assert(vfs_open("/time-a/source",2,&f)==0&&vfs_write(&f,"data",4)==4);vfs_close(&f);
    timestamp_modified("/time-a/source",3);timestamp_modified("/time-a",2);
    timestamp_at(4);assert(vfs_open("/time-a/source",0,&f)==0);char byte{};assert(vfs_read(&f,&byte,1)==1);vfs_close(&f);
    assert(vfs_open("/time-a/source",2,&f)==0&&vfs_write(&f,"",0)==0);vfs_close(&f);timestamp_modified("/time-a/source",3);
    timestamp_at(5);assert(vfs_open("/time-a/source",2,&f)==0&&vfs_ftruncate(&f,1)==0);vfs_close(&f);
    timestamp_modified("/time-a/source",5);timestamp_modified("/time-a",2);
    timestamp_at(6);assert(vfs_rename("/time-a/source","/time-a/renamed")==0);
    timestamp_modified("/time-a",6);timestamp_modified("/time-a/renamed",5);
    timestamp_at(7);assert(vfs_rename("/time-a/renamed","/time-b/moved")==0);
    timestamp_modified("/time-a",7);timestamp_modified("/time-b",7);timestamp_modified("/time-b/moved",5);
    assert(timestamp_info("/time-b/moved").created.second==2);
    timestamp_at(8);assert(vfs_rename("/time-a","/time-renamed")==0);
    timestamp_modified("/",8);timestamp_modified("/time-renamed",7);
    timestamp_at(9);assert(vfs_mkdir("/time-b/sub")==0);timestamp_modified("/time-b",9);
    timestamp_at(10);assert(vfs_rename("/time-b/sub","/time-renamed/sub")==0);
    timestamp_modified("/time-b",10);timestamp_modified("/time-renamed",10);timestamp_modified("/time-renamed/sub",9);
    timestamp_at(11);assert(vfs_unlink("/time-b/moved")==0);timestamp_modified("/time-b",11);
    timestamp_at(12);assert(vfs_rmdir("/time-renamed/sub")==0);timestamp_modified("/time-renamed",12);timestamp_modified("/",8);
    timestamp_at(13);assert(vfs_mkdir("/time-b/existing")==0);
    timestamp_at(14);assert(vfs_mkdir("/time-b/existing")==-1&&vfs_unlink("/time-b/missing")==-1);
    assert(vfs_rename("/time-b/existing","/time-b/existing")==0);
    assert(vfs_rename("/time-renamed/missing","/time-b/other")==-1);
    timestamp_modified("/time-b",13);timestamp_modified("/time-renamed",12);
    timestamp_at(15);assert(vfs_replace("/time-renamed/left","L",1)==0);
    timestamp_at(16);assert(vfs_replace("/time-renamed/right","R",1)==0);
    timestamp_at(17);assert(vfs_exchange("/time-renamed/left","/time-renamed/right")==0);
    timestamp_modified("/time-renamed",17);timestamp_modified("/time-renamed/left",16);timestamp_modified("/time-renamed/right",15);
    timestamp_at(18);assert(vfs_replace("/time-renamed/left","new",3)==0);
    timestamp_modified("/time-renamed/left",18);timestamp_modified("/time-renamed",18);
    timestamp_at(19);assert(vfs_open("/time-renamed/left",0,&f)==0);
    assert(vfs_replace("/time-renamed/left","bad",3)==-1&&vfs_rename("/time-renamed/left","/time-b/busy")==-1);vfs_close(&f);
    timestamp_modified("/time-renamed/left",18);timestamp_modified("/time-renamed",18);
    // Missing RTC must preserve known timestamps and leave new ones unknown.
    timestamp_clock_valid=false;
    assert(vfs_open("/time-renamed/left",2,&f)==0&&vfs_write(&f,"X",1)==1);vfs_close(&f);
    timestamp_modified("/time-renamed/left",18);
    assert(vfs_open("/time-renamed/unknown",0x42,&f)==0);vfs_close(&f);
    assert(!timestamp_info("/time-renamed/unknown").created.year&&!timestamp_info("/time-renamed/unknown").modified.year);
    timestamp_modified("/time-renamed",18);timestamp_clock_valid=true;
    // Exercise signed-low-word and >32-bit epoch rollover, not just 2026.
    timestamp_clock={2038,1,19,4,0,0};assert(vfs_replace("/time-b/future","2038",4)==0);
    assert(timestamp_info("/time-b/future").modified.year==2038);
    timestamp_clock={2107,1,1,0,0,0};assert(vfs_open("/time-b/future",2,&f)==0&&vfs_write(&f,"2107",4)==4);vfs_close(&f);
    info=timestamp_info("/time-b/future");assert(info.modified.year==2107&&info.modified.month==1&&info.modified.day==1&&info.created.year==2038);
    timestamp_at(20);
    puts("PASS: file/folder timestamps, both rename parents, read/no-op/failure stability, publication, RTC failure and 2038/2107 epochs");
}
