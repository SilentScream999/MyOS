#ifndef WYZAR_SETTINGS_NETWORK_H
#define WYZAR_SETTINGS_NETWORK_H
#include "native_text.h"
#include "src/net/profile.h"
struct NetworkSettings {
    NetworkWifiStatus wifi{};bool wireless=false;
    NetworkInfo info{};NetworkDetails details{};NetworkProfile profile=net::default_profile();
    char fields[5][254]{};NativeTextInput inputs[5];bool replace[5]{};
    bool initialized=false,available=false,automatic=true,edited=false,diagnostics=false,active=false,ping_after_dns=false;
    int focus=-1,error_field=-1;unsigned frame=0,operation=0;uint32_t ping_address=0;
    char message[192]="Choose automatic addressing or enter a static profile.",check_message[192]="Ping your gateway or check a hostname with DNS.";
    static int64_t call(unsigned action,void* output=nullptr,unsigned size=0){return (int64_t)native_call(SYS_NETWORK,action,(uint64_t)output,size);}
    static bool equal(const void* a,const void* b,unsigned size){auto* x=(const uint8_t*)a;auto* y=(const uint8_t*)b;for(unsigned i=0;i<size;++i)if(x[i]!=y[i])return false;return true;}
    static bool text_equal(const char* a,const char* b){while(*a&&*a==*b){++a;++b;}return *a==*b;}
    void note(const char* text,bool error=false){native_copy(message,sizeof(message),text);error_field=error?-2:-1;}
    void load_draft(){
        automatic=profile.automatic;uint32_t addresses[]={profile.address,profile.mask,profile.gateway,profile.dns_server};
        for(unsigned i=0;i<4;++i){if(addresses[i])net::format_ip(addresses[i],fields[i]);else fields[i][0]=0;inputs[i]={};replace[i]=true;}
        edited=false;error_field=-1;focus=-1;
        if(profile.flags&NET_PROFILE_INVALID)note("Saved profile is invalid. Using automatic addressing until you apply a valid profile.",true);
        else if(profile.flags&NET_PROFILE_SAVED)note(profile.flags&NET_PROFILE_VOLATILE?"Profile saved for this session. Recovery mode does not retain settings after reboot.":"Saved profile will be restored at boot.");
        else note(profile.flags&NET_PROFILE_VOLATILE?"Recovery mode: profiles apply for this session.":"Current configuration is not saved. Apply a profile to restore it at boot.");
    }
    bool refresh(){
        NetworkWifiStatus wifi_next{};wifi_next.version=1;call(NET_WIFI_STATUS,&wifi_next,sizeof(wifi_next));
        bool wireless_changed=!equal(&wifi,&wifi_next,sizeof(wifi));wifi=wifi_next;
        NetworkInfo next{};NetworkDetails state{};NetworkProfile policy{};
        bool ok=call(NET_INFO,&next,sizeof(next))==0&&call(NET_DETAILS,&state,sizeof(state))==0;
        bool supported=call(NET_PROFILE_GET,&policy,sizeof(policy))==0;
        bool changed=wireless_changed||!equal(&info,&next,sizeof(next))||!equal(&details,&state,sizeof(state))||available!=(ok&&supported);
        info=next;details=state;available=ok&&supported;
        if(supported){bool external=!net::same_profile(profile,policy),storage_changed=profile.flags!=policy.flags;changed|=external||storage_changed;profile=policy;
            if(!initialized||(!edited&&(external||storage_changed)))load_draft();initialized=true;
        }
        if(!fields[4][0]&&focus!=4&&info.gateway)net::format_ip(info.gateway,fields[4]);return changed;
    }
    void mode(bool dhcp){
        if(automatic==dhcp)return;automatic=dhcp;edited=true;focus=-1;error_field=-1;
        if(!dhcp&&!fields[0][0]&&info.address){net::format_ip(info.address,fields[0]);net::format_ip(info.mask,fields[1]);
            net::format_ip(info.gateway,fields[2]);net::format_ip(details.dns_server,fields[3]);}
        note("Unapplied changes. Applying a profile reconnects Ethernet.");
    }
    bool draft(NetworkProfile& output){
        NetworkProfile next=net::default_profile();next.automatic=automatic;uint32_t addresses[4]{};
        const char* errors[]={"Enter a valid IPv4 address.","Enter a valid subnet mask.","Enter a valid gateway, or leave it blank.","Enter a valid DNS server, or leave it blank."};
        for(unsigned i=0;i<4;++i){if(!fields[i][0]&&(i>=2||automatic))continue;
            if(!net::parse_ip(fields[i],addresses[i])){if(automatic){next=profile;next.flags=0;next.automatic=1;if(!net::valid_profile(next))next=net::default_profile();output=next;return true;}
                note(errors[i]);error_field=(int)i;focus=(int)i;replace[i]=true;return false;}}
        next.address=addresses[0];next.mask=addresses[1];next.gateway=addresses[2];next.dns_server=addresses[3];
        if(automatic&&!net::valid_profile(next)){next=profile;next.flags=0;next.automatic=1;if(!net::valid_profile(next))next=net::default_profile();}
        if(!net::valid_profile(next)){
            note(next.dns_server&&!net::unicast(next.dns_server)?"DNS must be a unicast IPv4 address, or blank to disable it.":"Check the address, contiguous subnet mask, and gateway in the same subnet.");
            error_field=next.dns_server&&!net::unicast(next.dns_server)?3:0;focus=error_field;replace[focus]=true;return false;
        }output=next;return true;
    }
    void apply(){
        if(!available||active)return;NetworkProfile candidate;if(!draft(candidate))return;
        int64_t result=call(NET_PROFILE_SAVE,&candidate,sizeof(candidate));
        if(result){note(result==-2?"A network diagnostic or profile update is busy. Try again.":result==-5?"Could not save the profile. The active configuration was kept.":"The profile was rejected. Check the addressing fields.",true);return;}
        edited=false;focus=-1;refresh();load_draft();
        if(!info.available)note(profile.flags&NET_PROFILE_VOLATILE?"Profile saved for this session. No supported Ethernet adapter.":"Profile saved. It will apply when a supported Ethernet adapter is available.");
        else if(profile.flags&NET_PROFILE_VOLATILE)note("Profile applied for this session. Recovery mode does not retain settings after reboot.");
        else note(automatic?"Profile saved. DHCP is configuring the connection.":"Static profile applied and saved.");
    }
    void renew(){
        if(active||!info.available||!details.automatic)return;
        int64_t result=call(NET_DHCP);note(result?"DHCP restart was rejected; a diagnostic may be busy.":"Requesting a fresh DHCP lease. This continues in the background.",result!=0);refresh();
    }
    void edit(unsigned index,uint32_t key,uint32_t mods){
        if(index>=5||(index<4&&automatic))return;char before[254];native_copy(before,sizeof(before),fields[index]);
        if((mods&1)&&(key=='v'||key=='V')){char pasted[254];int64_t n=native_clipboard_get(pasted,sizeof(pasted));
            if(n>0){bool valid=true;for(int64_t i=0;i<n;++i)if(pasted[i]<32||pasted[i]>126)valid=false;
                if(valid)inputs[index].insert(fields[index],index<4?16:254,pasted,(unsigned)n,replace[index],frame);}
        }else inputs[index].key(fields[index],index<4?16:254,key,replace[index],frame,mods);
        if(index<4&&!text_equal(before,fields[index])){edited=true;error_field=-1;note("Unapplied changes. Applying a profile reconnects Ethernet.");}
    }
    void cancel_check(){if(active)call(NET_CANCEL);active=ping_after_dns=false;native_copy(check_message,sizeof(check_message),"Connection check cancelled.");}
    void start(unsigned action){
        if(active||!info.available||!info.link)return;
        if(!fields[4][0]){native_copy(check_message,sizeof(check_message),"Enter an IPv4 address or hostname to check.");focus=4;return;}
        NetworkRequest request{};uint32_t address;
        ping_after_dns=action==NET_PING&&!net::parse_ip(fields[4],address);
        if(action==NET_PING&&!ping_after_dns)request.destination=ping_address=address;
        else {action=NET_RESOLVE;request.length=(uint16_t)native_length(fields[4]);native_copy(request.data,sizeof(request.data),fields[4]);}
        int64_t result=call(action,&request,sizeof(request));
        if(result){ping_after_dns=false;native_copy(check_message,sizeof(check_message),result==-2?"Another program owns the diagnostic. Try again when it finishes.":"Check rejected. Verify the link, address and DNS server.");return;}
        operation=action;active=true;native_copy(check_message,sizeof(check_message),action==NET_RESOLVE?"Looking up the hostname...":"Waiting for an echo reply...");
    }
    bool tick(unsigned now){frame=now;if(!active||now%6)return false;
        NetworkInfo current{};if(call(NET_INFO,&current,sizeof(current))<0)return false;
        if(current.state!=net::Done&&current.state!=net::Failed)return false;
        if(current.state==net::Failed){
            const char* errors[]={"No error.","Connection check timed out.","Could not resolve the route with ARP.","Connection was reset.","Response is too large.","Ethernet link was lost.","Could not transmit the request.","Network configuration changed.","No DNS server is configured.","No IPv4 answer was found.","The DNS server returned an error.","DNS reply requires TCP fallback."};
            native_copy(check_message,sizeof(check_message),current.error<12?errors[current.error]:"Connection check failed.");call(NET_CANCEL);active=ping_after_dns=false;return true;
        }
        uint32_t resolved=0;
        if(operation==NET_RESOLVE){uint8_t bytes[4];if(call(NET_READ,bytes,4)!=4){call(NET_CANCEL);active=ping_after_dns=false;native_copy(check_message,sizeof(check_message),"Could not read the DNS answer.");return true;}
            resolved=((uint32_t)bytes[0]<<24)|((uint32_t)bytes[1]<<16)|((uint32_t)bytes[2]<<8)|bytes[3];}
        call(NET_CANCEL);active=false;
        if(ping_after_dns){ping_after_dns=false;NetworkRequest request{};request.destination=ping_address=resolved;
            if(call(NET_PING,&request,sizeof(request))==0){operation=NET_PING;active=true;native_copy(check_message,sizeof(check_message),"Hostname resolved. Waiting for an echo reply...");}
            else native_copy(check_message,sizeof(check_message),"Name resolved, but the ping could not start.");return true;
        }
        char address[16],number[24];net::format_ip(operation==NET_RESOLVE?resolved:ping_address,address);
        native_copy(check_message,sizeof(check_message),operation==NET_RESOLVE?"DNS answer: ":"Reply from ");unsigned at=native_length(check_message);
        for(const char* p=address;*p&&at+1<sizeof(check_message);++p)check_message[at++]=*p;
        if(operation==NET_PING){native_number(current.elapsed_ms,number);const char* parts[]={" in ",number," ms."};for(auto part:parts)while(*part&&at+1<sizeof(check_message))check_message[at++]=*part++;}
        check_message[at]=0;return true;
    }
};
#endif
