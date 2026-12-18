#include "src/core/wifi_profiles.h"
#include <cassert>
#include <cstring>
#include <cstdio>
using namespace wifi_profiles;
int main(){
    Profiles p{},out{};
    WifiPrivateProfile a{};
    a.row.length=3;
    for(unsigned i=0;i<WIFI_PROFILE_LIMIT;++i){
        a.row.ssid[2]=i;memset(a.pmk,20+i,32);
        assert(p.save(a)&&p.valid());
    }
    a.row.ssid[2]=9;assert(!p.save(a));
    a.row.ssid[2]=0;p.entries[5].row.automatic=0;
    assert(p.save(a)&&!p.entries[0].row.automatic&&p.count==6);
    assert(sizeof(Box)==428&&((uint8_t*)&p.entries[1].row)[33]==1);
    p.entries[1].row.band=3;assert(!p.valid());
    p.entries[1].row.band=WIFI_BAND_5;assert(p.valid());
    p.entries[1].row.history=30;assert(!p.valid());
    p.entries[1].row.history=29;assert(p.valid());
    using H=net::wifi::ChannelHistory;
    for(auto channel:H::channels){
        if(!channel)continue;
        auto h=H::leased(H::loss(0,4),channel);
        assert(H::last5(h)==channel&&H::dropped(h)==WIFI_BAND_24);
        assert(!H::dropped(H::leased(h,4)));
    }
    assert(H::last5(H::leased(0,100))==0);
    uint8_t key[32]={2};
    Box box{};
    assert(box.seal(key,p));
    assert(!memmem(box.cipher,sizeof(box.cipher),a.pmk,32));
    assert(box.open(key,out)&&!memcmp(&out,&p,sizeof(p)));
    key[0]++;
    assert(!box.open(key,out)&&!out.count);key[0]--;
    for(unsigned i=0;i<sizeof(box);++i){
        ((uint8_t*)&box)[i]^=1;
        assert(!box.open(key,out)&&!out.count);
        ((uint8_t*)&box)[i]^=1;
    }
    assert(box.open(key,out));
    while(out.count)out.remove(0);
    Profiles blank{};
    assert(!memcmp(&out,&blank,sizeof(out)));
    puts("PASS: profiles, replacement, opt-out, tamper detection, wrong key, clean removal");
}
