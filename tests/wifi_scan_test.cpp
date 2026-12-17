#include "wifi_scan_fixture.h"
int main(){
    Bss bss;auto frame=beacon();assert(parse_beacon(frame.data(),frame.size(),6,-45,bss));
    assert(bss.security==Security::wpa2_ccmp&&bss.channel==6&&bss.signal_dbm==-45&&!bss.hidden&&bss.ssid_length==7);
    for(unsigned size=0;size<frame.size();++size){Bss truncated;if(parse_beacon(frame.data(),size,6,-40,truncated))assert(truncated.security!=Security::wpa2_ccmp);}
    assert(!parse_beacon(nullptr,100,6,-40,bss)&&!parse_beacon(frame.data(),frame.size(),0,-40,bss));
    assert(!parse_beacon(frame.data(),frame.size(),11,-40,bss));
    for(unsigned flag:{0x100u,0x200u,0x400u,0x4000u,0x8000u}){auto bad=frame;bad[0]|=flag;bad[1]|=flag>>8;assert(!parse_beacon(bad.data(),bad.size(),6,-40,bss));}
    {auto bad=frame;bad[16]|=1;bad[10]|=1;assert(!parse_beacon(bad.data(),bad.size(),6,-40,bss));}
    {auto bad=frame;ie(bad,0,{'D','u','p'});assert(!parse_beacon(bad.data(),bad.size(),6,-40,bss));}
    {auto bad=frame;ie(bad,48,rsn_data());assert(!parse_beacon(bad.data(),bad.size(),6,-40,bss));}
    {auto bad=frame;bad.push_back(221);bad.push_back(200);assert(!parse_beacon(bad.data(),bad.size(),6,-40,bss));}
    auto plain=beacon(false);assert(parse_beacon(plain.data(),plain.size(),6,-200,bss)&&bss.security==Security::open&&bss.signal_dbm==-127);
    plain[34]=17;assert(parse_beacon(plain.data(),plain.size(),6,20,bss)&&bss.security==Security::legacy&&bss.signal_dbm==0);
    {auto bad=frame;bad[34]=1;assert(!parse_beacon(bad.data(),bad.size(),6,-40,bss));}
    for(unsigned mode=0;mode<9;++mode){auto data=rsn_data();Security security;
        if(mode==1)data[17]=8; // SAE is not a WPA2-Personal fallback.
        if(mode==2)data[18]=128;
        if(mode==3)data[18]=192;
        if(mode==4)data[18]=64;
        if(mode==5)data[6]=255;
        if(mode==6)data[5]=2; // TKIP group cipher must not become CCMP.
        if(mode==7)data[18]=2; // No-pairwise mode is outside the first target.
        if(mode==8)data[19]=8; // SPP A-MSDU required is outside the first target.
        bool valid=rsn(data.data(),data.size(),security);
        if(mode==4||mode==5)assert(!valid);
        else{assert(valid);assert(security==(mode==1||mode>=6?Security::other_rsn:mode==3?Security::management_protection_required:Security::wpa2_ccmp));}
    }
    for(unsigned mode=0;mode<9;++mode){auto country=frame;std::vector<uint8_t> info={'C','A','I',1,11,20};
        if(mode==1)info[0]='c';
        if(mode==2)info.resize(2);
        if(mode==3)info.push_back(0);
        if(mode==4)info.push_back(1);
        if(mode==6)info[2]='O';
        if(mode==7)info[2]=' ';
        if(mode==8)info[2]='?';
        ie(country,7,info);if(mode==5)ie(country,7,info);
        assert(parse_beacon(country.data(),country.size(),6,-40,bss));
        assert(bss.advertised_country==((mode==0||mode==3||mode==6||mode==7)?0x4341:0));
        assert(bss.advertises_indoor==(mode==0||mode==3));
        assert(bss.security==Security::wpa2_ccmp); // diagnostic IE never changes security.
    }
    {
        ScanTable observations;
        auto ap=beacon();ap[47]=149;
        auto probe=ap;probe[0]=0x50;
        ie(ap,5,{1,2,0,0});
        assert(observations.observe(ap.data(),ap.size(),149,-55,100));
        assert(observations.observe(probe.data(),probe.size(),149,-56,200));
        assert(observations.entries[0].dtim_period==2&&observations.entries[0].dtim_count==1);
        assert(observations.observe(probe.data(),probe.size(),149,-56,1050));
        assert(observations.observe(probe.data(),probe.size(),149,-56,1150));
        assert(!observations.entries[0].dtim_period);
        assert(observations.observe(ap.data(),ap.size(),149,-55,1200));
        probe[38]='X';
        assert(observations.observe(probe.data(),probe.size(),149,-56,1300));
        assert(!observations.entries[0].dtim_period);
    }
    ScanTable table;frame=beacon();assert(table.observe(frame.data(),frame.size(),6,-40,10)&&table.count==1);
    auto hidden=frame;hidden[37]=0;hidden.erase(hidden.begin()+38,hidden.begin()+45);
    assert(table.observe(hidden.data(),hidden.size(),6,-50,20)&&table.count==1&&!table.entries[0].hidden&&table.entries[0].ssid_length==7);
    for(unsigned i=0;i<40;++i){auto entry=frame;entry[15]=entry[21]=i;assert(table.observe(entry.data(),entry.size(),6,-60,100+i));}
    assert(table.count==ScanTable::maximum);
    hidden[15]=hidden[21]=99;
    assert(table.observe(hidden.data(),hidden.size(),6,-25,500));
    for(const auto& entry:table.entries)assert(!entry.hidden);
    table.expire(100000);assert(!table.count);
    assert(table.observe(frame.data(),frame.size(),6,-30,10));table.expire(0);assert(!table.count);
    Bss label;label.ssid_length=3;label.ssid[0]='A';label.ssid[1]=27;label.ssid[2]='B';char display[129];
    assert(display_ssid(label,display,sizeof(display))==6&&!strcmp(display,"A\\x1bB"));
    table.observe(frame.data(),frame.size(),6,-40,100);table.clear();assert(!table.count);
    const auto* bytes=(const uint8_t*)table.entries;for(unsigned i=0;i<sizeof(table.entries);++i)assert(!bytes[i]);
    uint32_t seed=7;for(unsigned iteration=0;iteration<3000;++iteration){auto mutated=frame;seed=seed*1664525+1013904223;mutated[seed%mutated.size()]^=seed>>24;parse_beacon(mutated.data(),mutated.size(),6,-40,bss);}
    puts("PASS: bounded beacon/probe parsing, RSN/CCMP classification without downgrade, malformed frames, private scan-table bounds/expiry and escaped labels");
}
