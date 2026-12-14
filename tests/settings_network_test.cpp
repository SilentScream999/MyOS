#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#define NATIVE_HOST_TEST
#include "user/settings.cpp"
static NetworkInfo live{1,1,0x0a00020f,0xffffff00,0x0a000202};
static NetworkDetails lease{1,4,0x0a000203,3600};
static NetworkProfile policy=net::default_profile();
static bool save_failure,busy;static unsigned saves,cancels,pings,lookups;
static uint64_t native_call(uint64_t nr,uint64_t action,uint64_t buffer,uint64_t bytes,uint64_t,uint64_t){
    if(nr==222||nr==204)return 0;if(nr!=SYS_NETWORK)return -1;
    switch(action){
        case NET_INFO:assert(bytes==sizeof(live));*(NetworkInfo*)buffer=live;return 0;
        case NET_DETAILS:*(NetworkDetails*)buffer=lease;return 0;
        case NET_PROFILE_GET:*(NetworkProfile*)buffer=policy;return 0;
        case NET_PROFILE_SAVE:{++saves;auto next=*(NetworkProfile*)buffer;assert(net::valid_profile(next));if(save_failure)return -5;
            unsigned storage=policy.flags&NET_PROFILE_VOLATILE;policy=next;policy.flags=NET_PROFILE_SAVED|storage;lease.automatic=next.automatic;lease.dns_server=next.automatic?0x0a000203:next.dns_server;
            if(!next.automatic){live.address=next.address;live.mask=next.mask;live.gateway=next.gateway;}return 0;}
        case NET_DHCP:lease.automatic=1;policy.automatic=1;return 0;
        case NET_PING:if(busy)return -2;++pings;live.state=net::PingWait;return 0;
        case NET_RESOLVE:if(busy)return -2;++lookups;live.state=net::DnsWait;return 0;
        case NET_READ:assert(bytes==4);memcpy((void*)buffer,"\x0a\x00\x02\x02",4);return 4;
        case NET_CANCEL:++cancels;live.state=net::Idle;return 0;
    }return -1;
}
static void click(int id){auto r=NetworkLayout::current().control(id);event({1,r.x+10,r.y+12,1,0,0});}
static void capture(const char* name){FILE* out=fopen(name,"wb");assert(out);fprintf(out,"P6\n%d %d\n255\n",surface.w,surface.h);
    for(int i=0;i<surface.w*surface.h;++i){uint32_t p=surface.pixels[i];char rgb[]={(char)(p>>16),(char)(p>>8),(char)p};fwrite(rgb,1,3,out);}fclose(out);}
int main(int argc,char** argv){assert(argc==2);window=1;std::vector<uint32_t> pixels(860*660);surface={pixels.data(),860,660};
    settings_page(NETWORK_PAGE);auto& n=network_settings;assert(n.available&&n.automatic&&!n.edited);draw();capture(argv[1]);
    policy.flags=NET_PROFILE_SAVED;n.refresh();assert(!n.edited&&strstr(n.message,"Saved profile"));policy.flags=0;n.refresh();
    click(6);assert(!n.automatic&&n.edited&&!strcmp(n.fields[0],"10.0.2.15"));
    click(0);event({5,0,0,'a',1,0});event({5,0,0,'4',0,0});assert(!strcmp(n.fields[0],"4"));
    native_copy(n.fields[0],254,"10.0.2.44");native_copy(n.fields[1],254,"255.0.255.0");click(7);assert(saves==0&&n.error_field>=0&&n.edited);
    native_copy(n.fields[1],254,"255.255.255.0");save_failure=true;click(7);assert(saves==1&&live.address==0x0a00020f&&n.edited&&strstr(n.message,"Could not save"));
    save_failure=false;click(7);assert(saves==2&&live.address==0x0a00022c&&!n.edited&&(n.profile.flags&NET_PROFILE_SAVED));
    click(0);event({5,0,0,'a',1,0});event({5,0,0,'8',0,0});assert(n.edited&&!strcmp(n.fields[0],"8"));
    policy.address=live.address=0x0a000242;live.rx_packets=37;n.refresh();assert(!strcmp(n.fields[0],"8"));click(8);assert(!n.edited&&!strcmp(n.fields[0],"10.0.2.66"));
    // An incomplete static draft must not prevent selecting automatic DHCP.
    native_copy(n.fields[0],254,"broken");n.edited=true;click(5);click(7);assert(n.automatic&&!n.edited&&policy.automatic);
    click(14);native_copy(n.fields[4],254,"host.test");click(10);assert(n.active&&lookups==1&&pings==0);
    live.state=net::Done;assert(n.tick(6)&&n.active&&pings==1);live.state=net::Done;live.elapsed_ms=31;assert(n.tick(12)&&!n.active&&strstr(n.check_message,"31 ms"));
    busy=true;click(11);assert(!n.active&&strstr(n.check_message,"Another program"));busy=false;click(11);assert(n.active);click(12);assert(!n.active&&cancels>=3);
    click(11);live.state=net::Failed;live.error=net::DnsNoAnswer;assert(n.tick(18)&&!n.active&&strstr(n.check_message,"No IPv4 answer"));
    draw();capture((std::string(argv[1])+"-diagnostics.ppm").c_str());
    surface={pixels.data(),720,560};n.diagnostics=false;click(6);draw();auto l=NetworkLayout::current();
    for(int id:{0,1,2,3,5,6,7,8,9,13,14}){auto r=l.control(id);assert(r.x>=0&&r.y>=0&&r.x+r.w<=surface.w&&r.y+r.h<=surface.h);}
    capture((std::string(argv[1])+"-compact.ppm").c_str());
    n.focus=-1;event({5,0,0,9,2,0});assert(n.focus==7);
    n.focus=-1;event({5,0,0,9,0,0});assert(n.focus==13);event({5,0,0,9,2,0});assert(n.focus==7);
    live.available=live.link=0;policy.flags=NET_PROFILE_VOLATILE;n.edited=false;n.refresh();assert(!settings_network_enabled(10));
    click(5);click(7);assert(!n.edited&&strstr(n.message,"session"));draw();capture((std::string(argv[1])+"-no-nic.ppm").c_str());
    puts("PASS: Network Settings navigation/editing, validation, save failure, external changes, DHCP, async diagnostics, ownership, no-NIC and compact layout");
}
