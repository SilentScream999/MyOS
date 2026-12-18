// Real profile management, persistence and launch code with a simulated
// VFS and radio. Only synthetic secrets and network names are used.
#include <cassert>
#include <cstring>
#include <cstdio>
#include "src/core/wifi_profiles.h"
struct file {unsigned offset;};
static wifi_profiles::Box disk{};
static bool exists,fail_write;
static bool vfs_namei(const char*){return exists;}
static int vfs_open(const char*,int,file*){return !exists;}
static void vfs_close(file*){}
static int vfs_read(file* f,void* p,unsigned n){
    if(f->offset)return 0;
    assert(n==sizeof(disk));memcpy(p,&disk,n);f->offset=n;return n;
}
static int vfs_mkdir_p(const char*){return 0;}
static int vfs_unlink(const char*){exists=false;return 0;}
static int vfs_replace(const char*,const void* p,unsigned n){
    if(fail_write)return -1;
    assert(n==sizeof(disk));memcpy(&disk,p,n);exists=true;return 0;
}
struct IrqSpinGuard {explicit IrqSpinGuard(int){}};
namespace platform_service {
int lock,random_word;
void detect_random(){}
struct Random {int fill(uint8_t* p,int n,int){static int i;memset(p,++i,n);return n;}} random;
}
namespace wifi {
int boot_lock;
WifiSavedRow saved_bands[WIFI_PROFILE_LIMIT];
WifiSavedRow launch_hint;
unsigned profile_pid,boot_profile_pid;
bool connected=true,selected_wireless=true,disabled,sleeping,busy,pending,found=true,stop_requested;
struct {unsigned owner,generation;bool confirmed;} session{2,1,true};
unsigned chosen_live_index;
struct {struct {unsigned count;NetworkWifiScanEntry entries[1];} table;} scan_cache;
void disconnect(){connected=false;}
}
struct Task {unsigned pid;char executable[64];bool gui_app;} task,service;
Task* g_current_task=&task;
static WifiServiceLaunch launch_slot;
static uint8_t wifi_service_image[1];
Task* execve_memory(uint8_t*,WifiServiceLaunch** slot){*slot=&launch_slot;return &service;}
void scheduler_add_task(Task*){}
namespace user_memory {bool user_range(uint64_t,uint64_t,bool){return true;}}
namespace net {void copy(void* dst,const void* src,unsigned n){memcpy(dst,src,n);}}
#include "src/core/wifi_store.h"

int main(){
    using namespace wifi_profiles;
    available=true;key[0]=17;initialize(true);
    auto action=[](unsigned id,unsigned index=0){
        WifiProfileMenu m{};m.action=id;m.index=index;m.revision=revision;
        return manage(m);
    };
    auto remember=[&](uint8_t name,unsigned policy=0,uint8_t replacement=0,unsigned channel=10,bool publish_only=false){
        task.pid=2;strcpy(task.executable,"/share/system/wifi-service");
        wifi::scan_cache.table.count=1;
        auto& row=wifi::scan_cache.table.entries[0];
        row.ssid_length=1;row.ssid[0]=name;row.channel=channel;
        WifiPrivateProfile p{};p.row.length=1;p.row.ssid[0]=name;
        memset(p.pmk,replacement?replacement:name,32);
        intent_pid=task.pid;intent=policy;
        assert(!wifi_profile_control(NET_WIFI_SESSION_KEY,(uint64_t)&p,sizeof(p)));
        return policy||publish_only?0:action(WIFI_SAVE);
    };
    assert(!remember('A',WIFI_MANUAL)&&!exists);
    assert(!remember('A',WIFI_AUTOMATIC)&&exists&&saved.entries[0].row.automatic);
    assert(!remember('A',WIFI_MANUAL)&&saved.count==1&&!saved.entries[0].row.automatic);
    assert(!remember('A',WIFI_MANUAL,42)&&saved.entries[0].pmk[0]==42&&!saved.entries[0].row.automatic);
    fail_write=true;remember('A',WIFI_MANUAL,43);assert(save_failed&&saved.entries[0].pmk[0]==42);
    fail_write=false;
    assert(!remember('A',WIFI_AUTOMATIC)&&saved.entries[0].row.automatic);
    fail_write=true;remember('B',WIFI_AUTOMATIC);assert(save_failed&&saved.count==1);
    fail_write=false;
    assert(!remember('A')&&!remember('B'));
    uint8_t pmk[32]{},name='A';
    assert(lookup(&name,1)&&lookup(&name,1,pmk)&&pmk[0]=='A');
    name='C';assert(!lookup(&name,1,pmk)&&!lookup(&name,0));
    fail_write=true;assert(remember('C')<0&&saved.count==2);fail_write=false;
    assert(!action(WIFI_AUTO,0));
    auto old=revision;
    remember('A',0,0,10,true);assert(revision==old);
    remember('A',0,0,40,true);assert(revision==old+1&&saved.entries[1].row.band==WIFI_BAND_5);
    remember('C',0,0,40,true);assert(saved.count==2&&revision==old+1);
    using H=net::wifi::ChannelHistory;
    NetworkWifiScanEntry ap{};ap.ssid_length=1;ap.ssid[0]='A';ap.security=NET_WIFI_SECURITY_WPA2_CCMP;
    ap.channel=4;
    remember('A',0,0,4,true);
    assert(H::last5(saved.entries[1].row.history)==40);
    fail_write=true;record_loss(ap);assert(save_failed&&!H::dropped(saved.entries[1].row.history));
    fail_write=false;record_loss(ap);old=revision;record_loss(ap);assert(revision==old);
    remember('A',0,0,40,true);
    wifi::connected=false;saved={};initialize(true);
    assert(saved.count==2&&!launch()&&launch_slot.version==3&&launch_slot.count==1);
    assert(wifi::saved_bands[1].band==WIFI_BAND_5&&wifi::saved_bands[0].band==WIFI_BAND_24);
    assert(H::last5(wifi::launch_hint.history)==40&&H::dropped(wifi::launch_hint.history)==WIFI_BAND_24);
    ap.channel=40;ap.signal_dbm=-58;assert(H::first_choice(wifi::launch_hint,ap));
    ap.ssid[0]='B';assert(!H::first_choice(wifi::launch_hint,ap));ap.ssid[0]='A';
    ap.signal_dbm=-75;assert(!H::first_choice(wifi::launch_hint,ap));
    ap.signal_dbm=-58;record_loss(ap);
    assert(!H::first_choice(saved.entries[1].row,ap));
    wifi::connected=true;remember('A',0,0,44,true);wifi::connected=false;
    assert(!H::dropped(saved.entries[1].row.history)&&H::last5(saved.entries[1].row.history)==44);
    assert(launch_slot.saved[0].row.ssid[0]=='A'&&launch_slot.saved[0].pmk[0]=='A');
    assert(!action(WIFI_JOIN,0)&&launch_slot.saved[0].row.ssid[0]=='B');
    assert(!action(WIFI_FORGET,1)&&saved.count==1);
    record_loss(ap);assert(saved.count==1&&!saved.entries[0].row.history);
    assert(!wifi::saved_bands[1].length);
    saved={};key[0]++;initialize(true);
    name='B';
    assert(state==WIFI_LOCKED&&!saved.count&&exists&&action(WIFI_SAVE)<0&&!lookup(&name,1));
    key[0]--;initialize(true);assert(state==WIFI_UNLOCKED&&saved.count==1);
    disk.tag[2]++;initialize(true);assert(state==WIFI_LOCKED&&exists);
    assert(!action(WIFI_CLEAR)&&!exists&&!saved.count&&state==WIFI_UNLOCKED);
    puts("PASS: save, failed write, reboot, automatic/manual choice, forget, recovery and reset");
}
