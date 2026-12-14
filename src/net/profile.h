#ifndef WYZAR_NETWORK_PROFILE_H
#define WYZAR_NETWORK_PROFILE_H
#include "stack.h"
namespace net {
inline constexpr NetworkProfile default_profile(){return {NET_PROFILE_VERSION,1,0,0,0,0,0};}
inline bool parse_ip(const char* text,uint32_t& output){
    if(!text)return false;uint32_t value=0;
    for(unsigned i=0;i<4;++i){unsigned n=0,digits=0;
        while(*text>='0'&&*text<='9'){if(++digits>3)return false;n=n*10+(*text++-'0');if(n>255)return false;}
        if(!digits||(i<3?*text++!='.':*text!=0))return false;value=(value<<8)|n;
    }output=value;return true;
}
inline void format_ip(uint32_t address,char* output){unsigned at=0;
    for(int shift=24;shift>=0;shift-=8){unsigned n=(address>>shift)&255;
        if(n>=100)output[at++]=(char)('0'+n/100);if(n>=10)output[at++]=(char)('0'+(n/10)%10);
        output[at++]=(char)('0'+n%10);if(shift)output[at++]='.';
    }output[at]=0;
}
inline bool valid_profile(const NetworkProfile& p){
    if(p.version!=NET_PROFILE_VERSION||p.automatic>1||p.flags)return false;
    if(p.dns_server&&!unicast(p.dns_server))return false;
    bool empty=!p.address&&!p.mask&&!p.gateway&&!p.dns_server;
    return (p.automatic&&empty)||valid_config(p.address,p.mask,p.gateway);
}
inline bool same_profile(const NetworkProfile& a,const NetworkProfile& b){
    return a.version==b.version&&a.automatic==b.automatic&&a.address==b.address&&a.mask==b.mask&&a.gateway==b.gateway&&a.dns_server==b.dns_server;
}
// Strict, bounded and human-readable. Reject duplicate/unknown keys and partial
// configurations; never apply fields from a malformed saved profile.
inline bool parse_profile(const char* text,unsigned length,NetworkProfile& output){
    if(!text||!length||length>192)return false;NetworkProfile p=default_profile();unsigned at=0;
    const char* keys[]={"WYZARNET1","mode=","address=","mask=","gateway=","dns="};
    for(unsigned line=0;line<6;++line){char value[32];unsigned n=0;
        while(at<length&&text[at]!='\n'){if(n+1==sizeof(value)||text[at]=='\0'||text[at]=='\r')return false;value[n++]=text[at++];}
        if(at==length)return false;++at;value[n]=0;
        unsigned prefix=0;while(keys[line][prefix]){if(value[prefix]!=keys[line][prefix])return false;++prefix;}
        const char* v=value+prefix;
        if(!line){if(*v)return false;}
        else if(line==1){
            bool dhcp=v[0]=='d'&&v[1]=='h'&&v[2]=='c'&&v[3]=='p'&&!v[4];
            bool fixed=v[0]=='s'&&v[1]=='t'&&v[2]=='a'&&v[3]=='t'&&v[4]=='i'&&v[5]=='c'&&!v[6];
            if(!dhcp&&!fixed)return false;p.automatic=dhcp;
        }else{uint32_t address;if(!parse_ip(v,address))return false;
            if(line==2)p.address=address;if(line==3)p.mask=address;if(line==4)p.gateway=address;if(line==5)p.dns_server=address;
        }
    }if(at!=length||!valid_profile(p))return false;output=p;return true;
}
inline unsigned format_profile(const NetworkProfile& p,char* output,unsigned capacity){
    if(!valid_profile(p)||capacity<192)return 0;unsigned at=0;
    auto append=[&](const char* value){while(*value)output[at++]=*value++;};
    append("WYZARNET1\nmode=");append(p.automatic?"dhcp\n":"static\n");
    const char* names[]={"address=","mask=","gateway=","dns="};const uint32_t addresses[]={p.address,p.mask,p.gateway,p.dns_server};
    for(unsigned i=0;i<4;++i){char value[16];format_ip(addresses[i],value);append(names[i]);append(value);output[at++]='\n';}
    output[at]=0;return at;
}
}
#endif
