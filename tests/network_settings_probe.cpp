#include "user/native_ui.h"
#include "src/net/profile.h"
volatile uint32_t network_settings_result=1,network_settings_stage=0;
static NetworkInfo info;static NetworkDetails details;static NetworkProfile profile;
static int64_t netcall(unsigned action,void* data=nullptr,unsigned size=0){return (int64_t)native_call(SYS_NETWORK,action,(uint64_t)data,size);}
static void pause(){native_call(35,20);}
static void finish(unsigned code){network_settings_result=code;for(;;)native_call(35,100);}
static void check(bool value,unsigned code){if(!value)finish(code);}
static void read_state(){check(netcall(NET_INFO,&info,sizeof(info))==0,10);check(netcall(NET_DETAILS,&details,sizeof(details))==0,11);check(netcall(NET_PROFILE_GET,&profile,sizeof(profile))==0,12);}
static void launch(){check((int64_t)native_call(213,(uint64_t)"/bin/settings.wiz",1)>0,20);}
static void stage_file(const char* value){check(sys_replace("/etc/network-settings-test.cfg",value,2)==0,21);}
static bool config_matches(bool automatic){file_info stat{};if(sys_stat("/etc/network.cfg",&stat)!=0||stat.size>192)return false;
    int64_t fd=(int64_t)sys_open("/etc/network.cfg",0);if(fd<0)return false;char text[192];unsigned n=sys_read(fd,text,sizeof(text));sys_close(fd);
    NetworkProfile parsed{};return net::parse_profile(text,n,parsed)&&parsed.automatic==automatic&&net::same_profile(parsed,profile);}
extern "C" void _start(){
    unsigned boot=1;char saved[4]{};int64_t fd=(int64_t)sys_open("/etc/network-settings-test.cfg",0);
    if(fd>=0){if(sys_read(fd,saved,sizeof(saved))>=1)boot=saved[0]-'0';sys_close(fd);}
    read_state();
    check(netcall(NET_PROFILE_GET,(void*)0xffff800000000000ull,sizeof(profile))==-1,22);
    NetworkProfile bad=net::default_profile();bad.flags=1;check(netcall(NET_PROFILE_SAVE,&bad,sizeof(bad))==-1,23);
    if(boot==1){
        for(unsigned i=0;i<1000&&!info.address;++i){pause();read_state();}
        check(info.available&&info.link&&info.address==0x0a00020f&&details.automatic,30);
        check(!(profile.flags&(NET_PROFILE_SAVED|NET_PROFILE_VOLATILE|NET_PROFILE_INVALID)),31);
        check(sys_mkdir("/etc/network.cfg",0)==0,32);
        NetworkProfile candidate={NET_PROFILE_VERSION,0,0x0a00022c,0xffffff00,0x0a000202,0x0a000203,0};
        check(netcall(NET_PROFILE_SAVE,&candidate,sizeof(candidate))==-5,33);read_state();check(details.automatic&&info.address==0x0a00020f,34);
        check(sys_rmdir("/etc/network.cfg")==0,35);
        NetworkRequest request{};request.destination=0x0a000263;check(netcall(NET_PING,&request,sizeof(request))==0,36);
        check(netcall(NET_PROFILE_SAVE,&candidate,sizeof(candidate))==-2,37);check(netcall(NET_CANCEL)==0,38);
        network_settings_stage=11;launch();
        for(unsigned i=0;i<9000;++i){read_state();if((profile.flags&NET_PROFILE_SAVED)&&!profile.automatic&&profile.address==0x0a00022c)break;pause();}
        check((profile.flags&NET_PROFILE_SAVED)&&!profile.automatic&&info.address==0x0a00022c&&details.dns_server==0x0a000203,39);
        check(config_matches(false),40);stage_file("2\n");finish(0x6101);
    }
    if(boot==2){
        check(info.available&&(profile.flags&NET_PROFILE_SAVED)&&!profile.automatic&&info.address==0x0a00022c&&!details.automatic&&details.dns_server==0x0a000203,50);
        network_settings_stage=21;launch();
        for(unsigned i=0;i<9000;++i){read_state();if(profile.automatic&&(profile.flags&NET_PROFILE_SAVED)&&info.address==0x0a00020f&&details.dhcp_state==4)break;pause();}
        check(profile.automatic&&(profile.flags&NET_PROFILE_SAVED)&&info.address==0x0a00020f&&details.dhcp_state==4,51);check(config_matches(true),52);
        check(sys_replace("/etc/network.cfg","broken\n",7)==0,53);stage_file("3\n");finish(0x6102);
    }
    check(boot==3&&!info.available&&profile.automatic&&(profile.flags&NET_PROFILE_INVALID),60);
    network_settings_stage=31;launch();
    for(unsigned i=0;i<9000;++i){read_state();if(profile.flags&NET_PROFILE_SAVED)break;pause();}
    check((profile.flags&NET_PROFILE_SAVED)&&!(profile.flags&NET_PROFILE_INVALID)&&config_matches(true),61);finish(0x6103);
}
