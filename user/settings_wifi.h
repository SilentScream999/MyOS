#ifndef WYZAR_SETTINGS_WIFI_H
#define WYZAR_SETTINGS_WIFI_H
#ifndef NATIVE_HOST_TEST
#define WYZAR_WIFI_UI
#include "wifi_client.h"
namespace wifi_view {
namespace c=wifi_client;
static unsigned visible_rows=8;
static bool selecting(){return c::stage==c::Selecting||c::stage==c::Linked;}
static bool editing(){return selecting()&&(c::stage!=c::Linked||c::selected!=0);}
static void linked_survey(const NetworkWifiStatus& status){
    if(c::stage==c::Linked){
        if(status.selected&&c::generation==status.generation)return;
        c::password->clear();c::stage=c::Idle;c::group_count=0;
        c::erase(c::rows,sizeof(c::rows));
    }
    if(!status.selected||!status.generation||c::awaiting_result)return;
    NetworkWifiScanQuery q{};q.version=NET_WIFI_SCAN_VERSION;q.generation=status.generation;
    for(unsigned i=0;i<32;++i){
        q.index=i;
        if(c::call(NET_WIFI_LINKED_ROW,&q,sizeof(q))||!q.count||q.count>32)return;
        c::rows[i]=q.entry;
        if(i+1==q.count)break;
    }
    c::group_count=wifi_network_groups(c::rows,q.count,c::groups,32);
    c::group_count=wifi_visible_groups(c::rows,c::groups,c::group_count);
    if(!c::group_count)return;
    c::groups[0].connection_candidate=0;
    c::stage=c::Linked;c::generation=status.generation;c::preview=false;
    c::page=c::selected=c::focus=0;c::password->clear();c::delegated=true;
}
static bool replacing=false,using_saved=false;
static bool remembered(){
    static unsigned epoch=0,last=UINT32_MAX,revision=0;
    if(!editing()||c::selected>=c::group_count){last=UINT32_MAX;c::connect_policy=0;replacing=using_saved=false;return false;}
    unsigned index=c::groups[c::selected].connection_candidate;
    if(index>=32)return using_saved=false;
    const auto& row=c::rows[index];
    WifiProfileMenu q{};
    if(c::call(NET_WIFI_PROFILES,&q,sizeof(q)))return epoch==c::generation&&last==index&&using_saved;
    bool changed=epoch!=c::generation||last!=index||revision!=q.revision;
    epoch=c::generation;last=index;revision=q.revision;
    if(changed){
        replacing=false;
        c::connect_policy=q.state==WIFI_UNLOCKED&&q.count<WIFI_PROFILE_LIMIT?WIFI_AUTOMATIC:WIFI_KEEP_POLICY;
    }
    using_saved=false;
    for(unsigned i=0;i<q.count;++i){
        if(row.ssid_length!=q.rows[i].length)continue;
        unsigned j=0;while(j<row.ssid_length&&row.ssid[j]==q.rows[i].ssid[j])++j;
        if(j&&j==row.ssid_length){
            if(changed)c::connect_policy=q.rows[i].automatic?WIFI_AUTOMATIC:WIFI_MANUAL;
            using_saved=!replacing&&!c::password->length();
            return using_saved;
        }
    }
    return false;
}
static void connect_saved(){
    NetworkWifiStart req{c::stage==c::Linked?4u:3u,c::groups[c::selected].connection_candidate,c::generation,c::connect_policy,{}};
    if(c::call(NET_WIFI_START_SERVICE,&req,sizeof(req))){
        c::message="Saved connection unavailable. Choose the network again.";return;
    }
    c::clear_private();c::forget();c::delegated=c::awaiting_result=true;c::stage=c::Idle;c::focus=3;
    c::message="Connecting with saved password...";
}
static void switch_network(){
    if(!editing()||c::selected>=c::group_count||c::password->length()<8)return;
    unsigned index=c::groups[c::selected].connection_candidate;
    if(index>=32)return;
    const auto& row=c::rows[index];
    NetworkWifiStart request{2,index,c::generation,c::connect_policy,{}};
    bool ready=c::derive_pmk(c::password->bytes(),c::password->length(),row.ssid,row.ssid_length,request.pmk);
    c::password->clear();
    bool ok=ready&&!c::call(NET_WIFI_START_SERVICE,&request,sizeof(request));
    c::erase(&request,sizeof(request));
    if(ok){c::stage=c::Idle;c::awaiting_result=true;c::focus=3;}
    c::message=ok?"Switching networks...":"Network changed. Choose the network again.";
}
static bool showing_rows(){
    return selecting()||c::awaiting_result||((c::refreshing||c::preview)&&c::stage==c::Scanning);
}
static unsigned displayed_rows(){
    unsigned first=c::page*visible_rows;
    if(!showing_rows()||first>=c::group_count)return 0;
    unsigned count=c::group_count-first;
    return count<visible_rows?count:visible_rows;
}
static int controls_y(int y){
    if(!showing_rows())return y+96-106;
    if(!selecting())return y+displayed_rows()*25-10;
    return y+96+displayed_rows()*25-(c::group_count>visible_rows?0:40);
}
static void initialize(native_wifi::Handshake& handshake,native_wifi::Frames& frames,native_wifi::Passphrase& password){
    c::handshake=&handshake;c::frames=&frames;c::password=&password;c::persistent_mode=true;
    c::crypto_ready=psa_crypto_init()==PSA_SUCCESS;
    c::message=c::crypto_ready?"Find a network, then connect with its WPA2 password.":"Secure randomness is unavailable. Wi-Fi is disabled.";
}
static bool active(){return c::background_active();}
static bool tick(){
    if(!c::password)return false;
    bool scanning=c::stage==c::Scanning;
    c::step();
    if(scanning&&selecting())c::page=c::selected/visible_rows;
    bool changed=c::dirty;c::dirty=false;return changed;}
static void stop(){if(c::password){if(!c::delegated)c::cancel();c::forget();}}
static void action(unsigned id,const NetworkWifiStatus& status){
    if(status.state==NET_WIFI_SESSION_DISABLED)return;
    if(id==0&&(c::awaiting_result||c::stage==c::Scanning))return;
    if(id<=1)c::awaiting_result=c::refreshing=false;
    if(id==0){if(remembered())connect_saved();else if(c::stage==c::Linked)switch_network();else if(selecting())c::start_check();else if(!status.busy&&c::crypto_ready){c::clear_private();c::forget();c::scan();}}
    else if(id==1){c::delegated=false;c::call(NET_WIFI_DISCONNECT);c::clear_private();c::forget();c::stage=c::Idle;c::message="Disconnecting Wi-Fi...";}
    else if(id==2){if(c::page)--c::page;}
    else if(id==3){if((c::page+1)*visible_rows<c::group_count)++c::page;}
    c::dirty=true;
}
static bool managing=false;
static unsigned choice=0,confirm=0;
static WifiProfileMenu menu;
static const char* notice="";
static void refresh_saved(){
    WifiProfileMenu q{};
    if(c::call(NET_WIFI_PROFILES,&q,sizeof(q)))return;
    if(q.revision!=menu.revision)confirm=0;
    menu=q;if(choice>=menu.count)choice=0;
}
static void manage_click(int px,int py,int x,int y,int w,const NetworkWifiStatus& status){
    unsigned action=0;
    if(tool_hit(px,py,x+16,y+48,132,30)&&menu.can_save)action=WIFI_SAVE;
    if(tool_hit(px,py,x+w-150,y+48,134,30)&&(menu.count||menu.state==WIFI_LOCKED))action=WIFI_CLEAR;
    for(unsigned i=0;i<menu.count;++i)if(tool_hit(px,py,x+12,y+90+29*i,w-24,28))choice=i;
    if(menu.count){
        if(tool_hit(px,py,x+16,y+272,98,30)&&!status.busy&&!status.selected)action=WIFI_JOIN;
        if(tool_hit(px,py,x+120,y+272,130,30))action=WIFI_AUTO;
        if(tool_hit(px,py,x+256,y+272,100,30))action=WIFI_FORGET;
    }
    notice="";
    if(action==WIFI_CLEAR||action==WIFI_FORGET){
        if(confirm!=action){
            confirm=action;notice=action==WIFI_CLEAR?"Click Reset Wi-Fi again to disconnect and erase all profiles.":"Click Forget again to remove this network.";
            return;
        }
    }
    confirm=0;
    if(!action)return;
    WifiProfileMenu q=menu;q.action=action;q.index=choice;
    int rc=c::call(NET_WIFI_PROFILES,&q,sizeof(q));
    if(rc)notice=rc==-3?"Saved list full. Forget a network first.":rc==-4?"Storage error. Changes were not saved.":"Unavailable. Check the connection and retry.";
    else if(action==WIFI_JOIN){managing=false;c::delegated=true;c::awaiting_result=true;c::stage=c::Idle;}
    else notice=action==WIFI_SAVE?"Saved. Automatic connection is on for new networks.":action==WIFI_CLEAR?"Saved Wi-Fi profiles removed.":"Saved networks updated.";
    refresh_saved();
}
static void draw(NativeSurface& s,int x,int y,int w,const NetworkWifiStatus& status,unsigned dhcp){
    tool_button(s,x+w-150,y+4,134,managing?"Back to Wi-Fi":"Saved networks",true);
    if(managing){
        refresh_saved();
        s.text(x+16,y+12,"Saved networks",0xffeeebf8,x+w-154,18);
        tool_button(s,x+16,y+48,132,"Save current",menu.can_save);
        tool_button(s,x+w-150,y+48,134,"Reset Wi-Fi",menu.count||menu.state==WIFI_LOCKED);
        for(unsigned i=0;i<menu.count;++i){
            auto& r=menu.rows[i];NetworkWifiScanEntry row{};row.ssid_length=r.length;
            for(unsigned j=0;j<r.length;++j)row.ssid[j]=r.ssid[j];
            char label[129];c::label(row,label);
            int top=y+90+i*29;
            if(i==choice)s.rounded(x+12,top,w-24,28,5,0xff403451);
            s.text(x+20,top+6,label,0xffeeebf8,x+w-116,12);
            s.text(x+w-108,top+6,r.automatic?"Automatic":"Manual",0xff99d5b7,x+w-14,12);
        }
        if(!menu.count){
            s.text(x+16,y+100,menu.state==WIFI_LOCKED?"Profiles locked. Restore the original boot files and laptop.":menu.state==WIFI_UNLOCKED?"Connect first, then select Save current.":"TPM storage unavailable. Connections are temporary.",0xffeeebf8,x+w-12,12);
            if(menu.state==WIFI_LOCKED)s.text(x+16,y+126,"Reset deletes the locked profiles. Re-enter passwords afterward.",0xffb9aecb,x+w-12,12);
        }else{
            tool_button(s,x+16,y+272,98,"Connect",!status.busy&&!status.selected);
            tool_button(s,x+120,y+272,130,menu.rows[choice].automatic?"Disable auto":"Enable auto",true);
            tool_button(s,x+256,y+272,100,"Forget",true);
        }
        s.text(x+16,y+314,menu.save_failed?"Could not save changes. Check storage and try Save current.":notice,0xffb9aecb,x+w-12,12);return;
    }
    linked_survey(status);
    unsigned capacity=s.h<620?5:8;
    if(visible_rows!=capacity){visible_rows=capacity;c::page=c::selected/visible_rows;}
    bool off=status.state==NET_WIFI_SESSION_DISABLED;
    s.text(x+16,y+12,"Wi-Fi",0xffeeebf8,x+w-16,18);
    s.text(x+16,y+40,"Canada  |  WPA2-Personal  |  2.4 + 5 GHz",0xffb9aecb,x+w-16,12);
    if(off){
        s.text(x+16,y+62,"Wi-Fi is off. Turn it on from the taskbar.",0xffb9aecb,x+w-16,12);
        return;
    }
    if(status.selected&&status.ssid_length){NetworkWifiScanEntry row{};row.ssid_length=status.ssid_length>32?32:status.ssid_length;
        for(unsigned i=0;i<row.ssid_length;++i)row.ssid[i]=status.ssid[i];char name[129];c::label(row,name);
        int band_x=x+w-(wifi_indoor_only(status.channel)?180:88);
        s.text(x+16,y+62,name,0xff99d5b7,band_x-10,12);
        s.text(band_x,y+62,wifi_link_label(status.channel),0xff99d5b7,x+w-12,12);
    }else s.text(x+16,y+62,selecting()?"Choose a network":c::stage==c::Scanning?"Finding networks...":status.busy?"Connecting...":status.available?"Disconnected":"No supported wireless adapter",0xffb9aecb,x+w-16,12);
    for(unsigned slot=0;slot<displayed_rows();++slot){unsigned i=c::page*visible_rows+slot;if(i>=c::group_count)break;
        if(!c::preview&&i==c::selected)s.rounded(x+12,y+88+slot*25,w-24,24,4,0xff403451);
        const auto& ap=c::rows[wifi_display_index(&c::groups[i])];char name[129];c::label(ap,name);bool allowed=c::preview||c::groups[i].connection_candidate!=UINT32_MAX;
        bool current=c::stage==c::Linked&&i==0;
        s.text(x+20,y+93+slot*25,name,current?0xff99d5b7:allowed?0xffeeebf8:0xff82788f,x+w-180,12);
        s.text(x+w-174,y+93+slot*25,wifi_indoor_only(ap.channel)?"Indoor only":ap.channel>14?(c::groups[i].members>1?"5 GHz Auto":"5 GHz"):(c::groups[i].members>1?"2.4 GHz Auto":"2.4 GHz"),0xffb9aecb,x+w-94,12);
        char signal[24]="-";int level=ap.signal_dbm;native_number(level<0?-level:level,signal+1);unsigned end=native_length(signal);native_copy(signal+end,sizeof(signal)-end," dBm");
        s.text(x+w-88,y+93+slot*25,current?"Connected":allowed?signal:"Unsupported",current?0xff99d5b7:0xffb9aecb,x+w-12,12);
    }
    int controls=controls_y(y);
    auto ring=[&](unsigned focus,int bx,int by,int bw){if(c::keyboard_focus&&c::focus==focus)s.rounded(bx-2,by-2,bw+4,34,6,0xffb69bd9);};
    bool saved=remembered();
    if(selecting()){
    if(c::group_count>visible_rows){
    ring(4,x+16,controls,86);ring(5,x+110,controls,70);
    tool_button(s,x+16,controls,86,"Previous",selecting()&&c::page);
    tool_button(s,x+110,controls,70,"Next",selecting()&&(c::page+1)*visible_rows<c::group_count);
    }
    if(!editing()){
        s.text(x+16,controls+58,"Choose another network to switch without disconnecting first.",0xffb9aecb,x+w-16,12);
    }else if(saved){
        bool indoor=wifi_indoor_only(c::rows[c::groups[c::selected].connection_candidate].channel);
        s.text(x+16,controls+44,indoor?"Saved network    |    5 GHz, indoor use only":"Saved network",0xff99d5b7,x+w-16,12);
        tool_button(s,x+16,controls+64,168,"Change password",true);
    }else{
    char mask[64];c::password->mask(mask);c::password_view.position=c::password->position();c::password_view.anchor=c::password->anchor();
    // Native text helpers use the full surface width; keep the field within
    // the Settings content area with explicit drawing and masked text only.
    bool indoor=c::selected<c::group_count&&wifi_indoor_only(c::rows[wifi_display_index(&c::groups[c::selected])].channel);
    s.text(x+16,controls+46,indoor?"Password    |    5 GHz, indoor use only":"Password",0xffb9aecb,x+w-16,12);
    s.rounded(x+16,controls+64,w-32,30,5,c::focus==1?0xff6a537d:0xff302a3a);
    if(selecting()&&c::focus==1)c::password_view.draw(s,x+26,controls+72,x+w-26,mask,false,12,0xffeeebf8,0xff6a537d);
    else s.text(x+26,controls+72,mask,0xffeeebf8,x+w-26,12);native_wifi::erase(mask,sizeof(mask));
    }
    }

    bool can_connect=(saved||c::stage!=c::Linked||(editing()&&c::password->length()>=8))&&!c::awaiting_result&&status.available&&c::crypto_ready&&((!status.busy&&(c::stage==c::Idle||c::stage==c::Finished||c::stage==c::Failed))||selecting());
    ring(2,x+16,controls+106,126);ring(3,x+154,controls+106,104);ring(6,x+270,controls+106,112);
    tool_button(s,x+16,controls+106,126,c::stage==c::Linked&&!c::selected?"Connected":selecting()?"Connect":"Find networks",can_connect);
    tool_button(s,x+154,controls+106,104,"Disconnect",status.busy);
    tool_button(s,x+270,controls+106,112,"Use Ethernet",status.selected);
    const char* detail=c::message;
    if(status.selected){
        c::delegated=true;
        NetworkWifiDataInfo data{};data.dhcp_state=dhcp;
        if(dhcp==net::DhcpBound)data.flags=NET_WIFI_DATA_DHCP_BOUND;
        if(c::stage==c::Linked&&c::selected)detail="Enter the password and press Connect to switch networks.";
        else if(!c::awaiting_result){c::address_progress(data);detail=c::message;}
    }else if(c::delegated){
        detail=status.busy?"Connecting...":status.error?"Connection failed. Find networks to try again.":"Disconnected.";
    }
    if(saved)detail="Press Connect to use the saved password.";
    s.text(x+16,controls+150,detail,0xffb9aecb,x+w-16,12);
    if(editing()&&c::connect_policy){
        bool checked=c::connect_policy==WIFI_AUTOMATIC;
        s.rounded(x+16,controls+172,16,16,3,checked?0xff799aff:0xffaab3cd);
        if(!checked)s.rounded(x+18,controls+174,12,12,2,0xff302a3a);
        else for(int i=0;i<10;++i)s.rounded(x+19+i,controls+172+(i<4?7+i:13-i),2,2,0,0xffffffff);
        s.text(x+40,controls+173,"Connect automatically",0xffeeebf8,x+w-16,12);
    }else s.text(x+16,controls+172,editing()?"Automatic saving unavailable. Check Saved networks.":"Manage connections in Saved networks.",0xffb9aecb,x+w-16,12);
}
static void click(int px,int py,int x,int y,int w,const NetworkWifiStatus& status){
    c::keyboard_focus=false;
    if(tool_hit(px,py,x+w-150,y+4,134,30)){
        managing=!managing;confirm=choice=0;notice="";c::password->clear();return;
    }
    if(managing){manage_click(px,py,x,y,w,status);return;}
    if(status.state==NET_WIFI_SESSION_DISABLED||px<x||px>=x+w)return;
    int controls=controls_y(y);
    if(editing()&&c::connect_policy&&tool_hit(px,py,x+12,controls+167,210,26)){
        c::connect_policy=c::connect_policy==WIFI_AUTOMATIC?WIFI_MANUAL:WIFI_AUTOMATIC;return;
    }
    if(selecting()&&py>=y+88&&py<y+88+(int)displayed_rows()*25){unsigned i=c::page*visible_rows+(py-y-88)/25;
        if(i<c::group_count&&c::groups[i].connection_candidate!=UINT32_MAX){if(c::selected!=i)c::password->clear();c::selected=i;c::focus=editing()?1:0;}}
    else if(editing()&&tool_hit(px,py,x+16,controls+64,using_saved?168:w-32,30)){
        if(remembered()){replacing=true;using_saved=false;c::password->clear();}
        c::focus=1;
    }
    else if(tool_hit(px,py,x+16,controls+106,126,30))action(0,status);
    else if(tool_hit(px,py,x+154,controls+106,104,30))action(1,status);
    else if(tool_hit(px,py,x+270,controls+106,112,30)&&status.selected){NetworkInterfaceRequest request{1,NET_INTERFACE_ETHERNET,{0,0}};c::call(NET_INTERFACE_SELECT,&request,sizeof(request));c::forget();}
    else if(selecting()&&c::group_count>visible_rows&&tool_hit(px,py,x+16,controls,86,30))action(2,status);
    else if(selecting()&&c::group_count>visible_rows&&tool_hit(px,py,x+110,controls,70,30))action(3,status);
}
static bool key(const NativeEvent& e,const NetworkWifiStatus& status){
    if(managing){if(e.key==27)managing=false;return true;}
    c::keyboard_focus=true;
    if(e.key==9){c::focus=(c::focus+((e.mods&2)?9:1))%10;return true;}
    if(e.key==27){if(c::stage==c::Linked){c::password->clear();c::selected=c::page=c::focus=0;return true;}if(selecting()||c::stage==c::Scanning)action(1,status);return true;}
    if(e.key=='\r'||e.key=='\n'||(e.key==' '&&c::focus!=1)){
        if(c::focus>=7)return false;
        if(c::focus==6){NetworkInterfaceRequest request{1,NET_INTERFACE_ETHERNET,{0,0}};c::call(NET_INTERFACE_SELECT,&request,sizeof(request));c::forget();}
        else action(c::focus==3?1:c::focus==4?2:c::focus==5?3:0,status);return true;
    }
    if(editing()&&c::focus==1&&!using_saved){c::password->key(e.key,e.mods);c::password_view.cursor.reset(c::frame);return true;}
    if(selecting()&&(e.key==0x1041||e.key==0x1042)){
        unsigned previous=c::selected;
        unsigned step=e.key==0x1041?c::group_count-1:1;
        for(unsigned i=0;i<c::group_count;++i){c::selected=(c::selected+step)%c::group_count;if(c::groups[c::selected].connection_candidate!=UINT32_MAX)break;}
        if(previous!=c::selected)c::password->clear();
        c::page=c::selected/visible_rows;return true;
    }return false;
}
}
#else
namespace wifi_view {
static bool active(){return false;}
static bool tick(){return false;}
static void draw(NativeSurface&,int,int,int,const NetworkWifiStatus&,unsigned){}
static void click(int,int,int,int,int,const NetworkWifiStatus&){}
static bool key(const NativeEvent&,const NetworkWifiStatus&){return false;}
}
#endif
#endif
