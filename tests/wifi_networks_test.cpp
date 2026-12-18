#include <cassert>
#include <cstdio>
#include <cstring>
#include "src/gui/wifi_picker.h"
#include "src/gui/wifi_icon.h"
#include "src/net/wifi_scan_cache.h"

static void recent_mesh_selection(){
    using namespace net::wifi;
    ScanCache cache;
    cache.begin(1);
    auto& table=cache.table;table.count=2;
    auto& a=table.entries[0];auto& b=table.entries[1];
    a.ssid_length=3;a.ssid[0]='a';a.ssid[2]='b';a.security=Security::wpa2_ccmp;
    a.hidden=false;a.initial_join_allowed=true;a.bssid[0]=2;a.channel=40;a.signal_dbm=-68;
    b=a;b.bssid[5]=1;b.channel=10;b.signal_dbm=-64;
    RecentAp history;
    NetworkWifiScanEntry rows[2]{};WifiNetworkGroup groups[2]{};
    auto pick=[&](uint64_t now){
        unsigned recent=history.candidate(table,now);
        for(unsigned i=0;i<2;++i){
            ScanCache::describe(table.entries[i],rows[i]);
            if(i==recent)rows[i].flags|=NET_WIFI_BSS_RECENT;
        }
        assert(wifi_network_groups(rows,2,groups,2)==1);
        return groups[0].connection_candidate;
    };
    assert(pick(1)==1);
    DeclinedAp declined;declined.record(b,100);
    unsigned seen,eligible;
    declined.count(table,seen,eligible);assert(seen==1&&eligible==1);
    rows[1].flags|=NET_WIFI_BSS_DECLINED|NET_WIFI_BSS_RECENT;
    assert(wifi_network_groups(rows,2,groups,2)==1&&groups[0].connection_candidate==0);
    a.initial_join_allowed=false;declined.count(table,seen,eligible);assert(seen==1&&!eligible);
    rows[0].flags=0;
    assert(wifi_network_groups(rows,2,groups,2)==1&&groups[0].connection_candidate==1);
    a.initial_join_allowed=true;a.ssid[2]='c';declined.count(table,seen,eligible);assert(!seen&&!eligible);
    a.ssid[2]='b';a.security=Security::open;declined.count(table,seen,eligible);assert(!seen&&!eligible);
    a.security=Security::wpa2_ccmp;
    declined.expire(60099);assert(declined.peer.matches(b));
    declined.expire(60100);assert(!declined.peer.length);
    history.remember(a,10);
    assert(pick(11)==0); // 4 dB weaker, outside the normal 5 GHz bonus
    assert(wifi_retry_candidate(rows,2,0,a.bssid,false)==1);
    assert(wifi_retry_candidate(rows,2,0,a.bssid,true)==1);
    assert(wifi_retry_candidate(rows,1,0,a.bssid,true)==UINT32_MAX);
    b.signal_dbm=-63;assert(pick(12)==0);
    b.signal_dbm=-58;assert(pick(12)==1);
    a.signal_dbm=-73;b.signal_dbm=-71;assert(pick(13)==1);
    a.signal_dbm=-68;b.signal_dbm=-64;
    a.initial_join_allowed=false;assert(pick(14)==1);
    a.initial_join_allowed=true;a.hidden=true;assert(history.candidate(table,15)==UINT32_MAX);
    a.hidden=false;a.ssid[2]='c';assert(history.candidate(table,16)==UINT32_MAX);
    a.ssid[2]='b';a.security=Security::open;assert(history.candidate(table,17)==UINT32_MAX);
    a.security=Security::wpa2_ccmp;
    auto temp=a;a=b;b=temp;
    assert(pick(18)==1); // survives scan reordering
    assert(pick(10+RecentAp::lifetime_ms)==0&&!history.length);
    history.remember(b,700000);history.clear();assert(pick(700001)==0);
    a.signal_dbm=-66;b.signal_dbm=-65;
    history.remember(a,700002);assert(pick(700003)==1); // strong 5 GHz beats the fallback
    b.signal_dbm=-69;assert(pick(700004)==0);
    PeerHistory successes,failures;
    b.ssid[2]='x';
    successes.record(a,100,true);successes.record(b,200,true);
    assert(successes.candidates(table,201)==3);
    b.ssid[2]=a.ssid[2];
    successes.record(b,300,true);
    assert(successes.candidates(table,301)==2);
    failures.record(a,100,false);failures.record(b,200,false);
    assert(failures.matches(a)&&failures.matches(b));
    failures.expire(60100,DeclinedAp::lifetime_ms);
    assert(!failures.matches(a)&&failures.matches(b));
    failures.forget(b);assert(!failures.matches(b));
    Recovery r;
    r.stopped(10,100);r.begin(true,10,300);r.to=40;r.leased(2400);
    assert(r.from==10&&r.to==40&&r.retries==1&&r.bound-r.since==2300);
    r.stopped(40,4000);r.begin(true,40,4200);r.stopped(10,5000);r.begin(true,10,5200);
    assert(r.retries==2&&r.from==40&&r.since==4000&&!r.bound);
    r.begin(false,10,6000);assert(!r.retries&&!r.since&&!r.from);
}
static void retry_preview(){
    WifiPicker p{};
    p.owner=1;p.epoch=7;p.preview=true;p.count=1;
    auto& row=p.entries[0];row.security=NET_WIFI_SECURITY_WPA2_CCMP;
    row.ssid_length=1;row.ssid[0]='a';p.groups[0].representative=0;
    p.choose(0,0);
    for(unsigned i=0;i<8;++i)p.input('x',1);
    p.input(13,2);p.retry_scan();p.dismiss(3);
    assert(p.submit&&p.length==8&&p.selected==0&&p.preview&&p.scan_pending&&!p.owner&&p.retried);
    auto wanted=row;p.groups[0].connection_candidate=1;
    p.entries[1]=wanted;p.entries[1].ssid[0]='b';assert(p.match(wanted)<0);
    p.entries[1]=wanted;assert(p.match(wanted)==0);
    p.reset();assert(!p.submit&&!p.length&&!p.secret[0]);
}

static void switch_survey(){
    using namespace net::wifi;
    ScanTable table{};table.count=3;
    for(unsigned i=0;i<3;++i){
        auto& b=table.entries[i];b.bssid[5]=i;b.ssid_length=3;b.ssid[0]='a';b.ssid[2]=i==2?'b':'a';
        b.initial_join_allowed=true;b.hidden=false;b.security=Security::wpa2_ccmp;b.channel=i?40:6;
    }
    table.entries[0].advertised_country=0x434e;
    table.entries[1].advertised_country=table.entries[2].advertised_country=0x4341;
    LinkedSurvey s{};s.update(table,1,false);
    assert(s.beacon_channels[0]==40&&!s.beacon_channels[1]);
    assert(s.count==3&&!s.can_switch(0)&&!s.can_switch(1)&&s.can_switch(2)&&!s.can_switch(32));
    WifiPicker p{};p.linked=true;
    for(unsigned i=0;i<s.count;++i)p.entries[i]=s.rows[i];
    p.count=wifi_network_groups(p.entries,s.count,p.groups,32);
    p.choose(0,1);assert(p.selected<0);p.choose(1,2);assert(p.selected==1);
    for(unsigned i=0;i<8;++i)p.input('x',3);
    p.input(13,4);assert(p.submit&&p.linked&&!p.owner);
    table.entries[0]=table.entries[2];table.count=1;
    s.update(table,0,true);assert(s.beacon_channels[0]==40&&s.count==3&&s.can_switch(1)&&s.rows[0].ssid[2]=='b');
    s.update(table,0,false);assert(s.count==1&&!s.can_switch(1));
    assert(ConnectionTimes::elapsed(5,15)==10&&ConnectionTimes::elapsed(15,0)==0);
}
static void tray_states(){
    const WifiTrayIcon idle(false,false,0,0),off(true,false,0,0),full(false,true,3,0);
    const WifiTrayIcon weak(false,true,1,0),unknown(false,true,0,0);
    assert(idle.disconnected&&!off.disconnected&&!unknown.disconnected);
    for(int size=13;size<=48;++size){
        unsigned badge=0;
        for(int y=0;y<size;++y)for(int x=0;x<size;++x){
            unsigned a=idle.coverage(x,y,size);
            assert(a<=64);
            if(x>=size*2/3&&y>=size*3/4&&a>=32&&
               !full.coverage(x,y,size)&&!off.coverage(x,y,size))++badge;
            if(x<size/2)assert(a==full.coverage(x,y,size));
            for(unsigned phase=1;phase<=4;++phase){
                WifiTrayIcon anim(false,false,0,phase),bars(false,true,phase-1,0);
                assert(!anim.disconnected&&anim.coverage(x,y,size)==bars.coverage(x,y,size));
            }
        }
        assert(badge>0);
    }
    assert(!weak.disconnected);
}
int main(){
    tray_states();
    switch_survey();
    retry_preview();
    recent_mesh_selection();
    NetworkWifiScanEntry rows[32]{};WifiNetworkGroup groups[32]{};
    for(unsigned i=0;i<32;++i){memcpy(rows[i].ssid,"SyntheticMesh",13);rows[i].ssid_length=13;rows[i].security=NET_WIFI_SECURITY_WPA2_CCMP;rows[i].signal_dbm=-80+i;rows[i].bssid[0]=2;rows[i].bssid[5]=i;}
    assert(wifi_network_groups(rows,32,groups,32)==1&&groups[0].members==32&&groups[0].representative==31);
    rows[5].flags=NET_WIFI_BSS_INITIAL_JOIN;rows[7].flags=NET_WIFI_BSS_INITIAL_JOIN;
    assert(wifi_network_groups(rows,32,groups,32)==1&&groups[0].representative==31&&groups[0].connection_candidate==7);
    assert(wifi_indoor_only(40)&&!wifi_indoor_only(149)&&!wifi_indoor_only(6));
    assert(strstr(wifi_link_label(40),"ch 40"));
    rows[5].channel=40;rows[7].channel=6;
    rows[5].signal_dbm=-65;rows[7].signal_dbm=-59;
    assert(wifi_network_groups(rows,32,groups,32)==1&&wifi_display_index(groups)==5);
    assert(wifi_retry_candidate(rows,32,5,rows[5].bssid,false)==7);
    rows[7].ssid[1]='X';
    assert(wifi_retry_candidate(rows,32,5,rows[5].bssid,false)==5);
    rows[7].ssid[1]=rows[5].ssid[1];
    rows[5].signal_dbm=-68;rows[7].signal_dbm=-66;
    assert(wifi_network_groups(rows,32,groups,32)==1&&wifi_display_index(groups)==7);
    rows[5].signal_dbm=-48;rows[5].flags=0;
    assert(wifi_network_groups(rows,32,groups,32)==1&&wifi_display_index(groups)==7);
    rows[5].flags=rows[7].flags=0;
    rows[1].security=NET_WIFI_SECURITY_OPEN;rows[2].security=NET_WIFI_SECURITY_OTHER_RSN;
    rows[3].flags=NET_WIFI_BSS_HIDDEN;rows[4].ssid_length=0;rows[5].ssid[0]='s';
    assert(wifi_network_groups(rows,6,groups,32)==6);
    assert(wifi_visible_groups(rows,groups,6)==4&&groups[3].representative==5);
    rows[5].ssid_length=1;rows[5].ssid[0]=' ';
    assert(wifi_visible_groups(rows,groups,4)==3);
    rows[1]=rows[0];rows[1].signal_dbm=-10;rows[0].ssid[4]=0;rows[1].ssid[4]=0;
    assert(wifi_network_groups(rows,2,groups,32)==1&&groups[0].representative==1);
    rows[1].ssid[5]='X';assert(wifi_network_groups(rows,2,groups,32)==2);
    assert(!wifi_network_groups(rows,33,groups,32)&&!wifi_network_groups(rows,2,groups,1));
    rows[0].ssid_length=33;assert(!wifi_network_groups(rows,1,groups,32));
    assert(!wifi_network_groups(nullptr,0,groups,32)&&!wifi_network_groups(rows,0,nullptr,32));
    puts("PASS: recent mesh success, expiry, signal margin, retry exclusion, exact SSID/security display groups, strongest candidate, hidden/unsupported separation, binary names and bounds; all identities synthetic");
}
