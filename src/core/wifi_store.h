#pragma once
#include "wifi_profiles.h"
namespace wifi_profiles {
static constexpr char path[]="/etc/wifi.v1";
static Profiles saved;
static uint8_t key[32];
static bool available,busy;
static unsigned state,revision=1,live_pid,live_generation;
static WifiPrivateProfile live;
static unsigned intent_pid,intent;
static bool save_failed;
static void publish_bands(){
    IrqSpinGuard guard(wifi::boot_lock);
    for(unsigned i=0;i<WIFI_PROFILE_LIMIT;++i)
        wifi::saved_bands[i]=i<saved.count?saved.entries[i].row:WifiSavedRow{};
}
// The picker can check membership. Only a validated launch gets the PMK.
static bool lookup(const uint8_t* name,unsigned length,uint8_t* out=nullptr,unsigned* policy=nullptr){
    if(!length||length>32||__atomic_test_and_set(&busy,__ATOMIC_ACQUIRE))return false;
    bool found=false;
    if(policy)*policy=state==WIFI_UNLOCKED&&saved.count<WIFI_PROFILE_LIMIT?WIFI_AUTOMATIC:WIFI_KEEP_POLICY;
    for(unsigned i=0;state==WIFI_UNLOCKED&&i<saved.count;++i){
        const auto& p=saved.entries[i];
        if(p.row.length!=length)continue;
        unsigned j=0;while(j<length&&p.row.ssid[j]==name[j])++j;
        if(j!=length)continue;
        if(out)net::copy(out,p.pmk,32);
        if(policy)*policy=p.row.automatic?WIFI_AUTOMATIC:WIFI_MANUAL;
        found=true;break;
    }
    __atomic_clear(&busy,__ATOMIC_RELEASE);
    return found;
}
static void initialize(bool disk){
    if(!disk){clear(key,32);available=false;return;}
    state=available?WIFI_UNLOCKED:WIFI_UNAVAILABLE;
    if(!vfs_namei(path))return;
    state=WIFI_LOCKED;
    file f{};
    if(!available||vfs_open(path,0,&f))return;
    Box box{};
    uint8_t extra;
    bool exact=vfs_read(&f,&box,sizeof(box))==sizeof(box)&&!vfs_read(&f,&extra,1);
    vfs_close(&f);
    if(exact&&box.open(key,saved)){state=WIFI_UNLOCKED;publish_bands();}
}
static bool commit(const Profiles& next){
    if(!next.count)return !vfs_namei(path)||!vfs_unlink(path);
    if(!available||state!=WIFI_UNLOCKED)return false;
    Box box{};
    {
        IrqSpinGuard guard(platform_service::lock);
        platform_service::detect_random();
        if(platform_service::random.fill(box.nonce,12,platform_service::random_word)!=12)return false;
    }
    return box.seal(key,next)&&!vfs_mkdir_p("/etc")&&!vfs_replace(path,&box,sizeof(box));
}
static bool current(){
    IrqSpinGuard guard(wifi::boot_lock);
    return live_pid&&wifi::connected&&wifi::selected_wireless&&wifi::session.confirmed&&
        live_pid==wifi::session.owner&&live_generation==wifi::session.generation;
}
// Apply the user's choice once, after this owner confirms DHCP.
static void apply_choice(unsigned choice,unsigned channel){
    if(!current())return;
    unsigned i=0;
    while(i<saved.count&&!same(saved.entries[i].row,live.row))++i;
    live.row.history=net::wifi::ChannelHistory::leased(i<saved.count?saved.entries[i].row.history:0,channel);
    bool same_hint=i<saved.count&&saved.entries[i].row.history==live.row.history&&saved.entries[i].row.band==live.row.band;
    // A service reconnect may update the band, never recreate a forgotten
    // profile, change the password, reorder profiles or turn automatic on.
    if(!choice){
        if(i==saved.count||!live.row.band||same_hint)return;
        Profiles next=saved;next.entries[i].row.band=live.row.band;
        next.entries[i].row.history=live.row.history;
        save_failed=!commit(next);
        if(!save_failed){saved=next;publish_bands();++revision;}
        clear(&next,sizeof(next));return;
    }
    if(choice==WIFI_MANUAL&&i==saved.count)return;
    if(i<saved.count&&(choice==WIFI_MANUAL||i==0)&&saved.entries[i].row.automatic==(choice==WIFI_AUTOMATIC)){
        unsigned diff=0;for(unsigned j=0;j<32;++j)diff|=live.pmk[j]^saved.entries[i].pmk[j];
        if(!diff&&same_hint)return;
    }
    Profiles next=saved;
    bool ok=true;
    if(choice==WIFI_MANUAL){next.entries[i]=live;next.entries[i].row.automatic=0;}
    else if((ok=next.save(live)))next.entries[0].row.automatic=1;
    save_failed=!ok||!commit(next);
    if(!save_failed){saved=next;publish_bands();++revision;}
    clear(&next,sizeof(next));
}
// Called outside the radio lock. An explicit profile operation wins a race
// with this optional hint. Never create an entry or change credentials here.
static void record_loss(const NetworkWifiScanEntry& ap){
    using H=net::wifi::ChannelHistory;
    if(!ap.channel||ap.security!=NET_WIFI_SECURITY_WPA2_CCMP||
       __atomic_test_and_set(&busy,__ATOMIC_ACQUIRE))return;
    for(unsigned i=0;state==WIFI_UNLOCKED&&i<saved.count;++i){
        const auto& row=saved.entries[i].row;
        if(!H::matches(row,ap))continue;
        unsigned history=H::loss(row.history,ap.channel);
        if(history==row.history)break;
        Profiles next=saved;next.entries[i].row.history=history;
        if(commit(next)){saved=next;publish_bands();++revision;}
        else save_failed=true;
        clear(&next,sizeof(next));break;
    }
    __atomic_clear(&busy,__ATOMIC_RELEASE);
}
static int launch(unsigned only=WIFI_PROFILE_LIMIT){
    if(!wifi::found||wifi::disabled||wifi::sleeping||wifi::busy||wifi::pending||wifi::connected)return -2;
    unsigned n=0;
    for(unsigned i=0;i<saved.count;++i)
        if(only==WIFI_PROFILE_LIMIT?saved.entries[i].row.automatic:i==only)++n;
    if(!n)return -3;
    WifiServiceLaunch* slot=nullptr;
    auto* owner=execve_memory(wifi_service_image,&slot);
    if(!owner)return -4;
    strcpy(owner->executable,"/share/system/wifi-service");owner->gui_app=true;
    slot->version=3;slot->count=0;
    for(unsigned i=0;i<saved.count;++i)
        if(only==WIFI_PROFILE_LIMIT?saved.entries[i].row.automatic:i==only)
            slot->saved[slot->count++]=saved.entries[i];
    {
        IrqSpinGuard guard(wifi::boot_lock);
        wifi::profile_pid=owner->pid;
        wifi::launch_hint=slot->saved[0].row;
        if(only==WIFI_PROFILE_LIMIT)wifi::boot_profile_pid=owner->pid;
        scheduler_add_task(owner);
    }
    return 0;
}
static int manage(WifiProfileMenu& menu){
    if(menu.action==WIFI_LIST){
        menu={};menu.revision=revision;menu.state=state;menu.count=saved.count;
        menu.can_save=state==WIFI_UNLOCKED&&current();
        menu.save_failed=save_failed;
        for(unsigned i=0;i<saved.count;++i)menu.rows[i]=saved.entries[i].row;
        return 0;
    }
    if(!state||menu.revision!=revision)return -2;
    if(menu.action==WIFI_CLEAR){
        Profiles empty{};
        if(!commit(empty))return -4;
        clear(&saved,sizeof(saved));clear(&live,sizeof(live));live_pid=0;
        state=available?WIFI_UNLOCKED:WIFI_UNAVAILABLE;save_failed=false;publish_bands();++revision;
        wifi::disconnect();
        return 0;
    }
    if(state!=WIFI_UNLOCKED)return -2;
    if(menu.action!=WIFI_SAVE&&menu.index>=saved.count)return -2;
    if(menu.action==WIFI_JOIN)return launch(menu.index);
    Profiles next=saved;
    int rc=-2;
    bool disconnect=false;
    switch(menu.action){
    case WIFI_SAVE:rc=current()?(next.save(live)?0:-3):-2;break;
    case WIFI_AUTO:next.entries[menu.index].row.automatic^=1;rc=0;break;
    case WIFI_FORGET:
        disconnect=same(live.row,next.entries[menu.index].row);
        next.remove(menu.index);rc=0;break;
    }
    if(!rc){
        if(!commit(next))rc=-4;
        else{
            saved=next;save_failed=false;publish_bands();++revision;
            if(disconnect){
                bool active=current();
                clear(&live,sizeof(live));live_pid=0;
                if(active)wifi::disconnect();
            }
        }
    }
    clear(&next,sizeof(next));return rc;
}
}
static int64_t wifi_profile_control(unsigned action,uint64_t buffer,uint64_t size){
    using namespace wifi_profiles;
    if(!g_current_task)return -1;
    if(action==NET_WIFI_SESSION_KEY){
        if(!buffer&&!size){
            if(__atomic_test_and_set(&busy,__ATOMIC_ACQUIRE))return -2;
            if(live_pid==g_current_task->pid){clear(&live,sizeof(live));live_pid=0;}
            __atomic_clear(&busy,__ATOMIC_RELEASE);
            return 0;
        }
        if(state!=WIFI_UNLOCKED)return 0;
        if(size!=sizeof(live)||!user_memory::user_range(buffer,size,false)||
           strcmp(g_current_task->executable,"/share/system/wifi-service"))return -1;
        unsigned choice=0,channel=0;
        {
        IrqSpinGuard guard(wifi::boot_lock);
        if(!wifi::session.confirmed||wifi::stop_requested||wifi::session.owner!=g_current_task->pid||
           wifi::chosen_live_index>=wifi::scan_cache.table.count)return -1;
        auto& row=wifi::scan_cache.table.entries[wifi::chosen_live_index];
        if(__atomic_test_and_set(&busy,__ATOMIC_ACQUIRE))return -2;
        net::copy(&live,(const void*)buffer,sizeof(live));
        live_pid=0;
        unsigned matched=0;
        while(matched<live.row.length&&matched<32&&live.row.ssid[matched]==row.ssid[matched])++matched;
        if(matched&&matched==live.row.length&&matched==row.ssid_length){
            channel=row.channel;live.row.history=0;live.row.band=channel>14?WIFI_BAND_5:WIFI_BAND_24;
            live_pid=g_current_task->pid;live_generation=wifi::session.generation;
            if(intent_pid==live_pid){choice=intent;intent_pid=0;}
        }else clear(&live,sizeof(live));
        }
        apply_choice(choice,channel);
        __atomic_clear(&busy,__ATOMIC_RELEASE);
        return 0;
    }
    if(size!=sizeof(WifiProfileMenu)||!user_memory::user_range(buffer,size,true)||
       strcmp(g_current_task->executable,"/bin/settings.wiz"))return -1;
    if(__atomic_test_and_set(&busy,__ATOMIC_ACQUIRE))return -2;
    WifiProfileMenu menu{};
    net::copy(&menu,(const void*)buffer,sizeof(menu));
    int rc=manage(menu);
    if(!rc&&!menu.action)net::copy((void*)buffer,&menu,sizeof(menu));
    __atomic_clear(&busy,__ATOMIC_RELEASE);
    return rc;
}
