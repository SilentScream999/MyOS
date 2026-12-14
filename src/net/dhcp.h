#ifndef WYZAR_DHCP_H
#define WYZAR_DHCP_H
#include "stack.h"
namespace net {
enum DhcpState : uint32_t {DhcpOff,DhcpSelecting,DhcpRequesting,DhcpProbing,DhcpBound,DhcpRenewing,DhcpRebinding,DhcpBackoff,DhcpLinkWait};
struct DhcpOptions {
    bool valid=false;uint8_t type=0;uint32_t offered=0,server=0,mask=0,router=0,dns=0,lease=0,t1=0,t2=0;
};
inline DhcpOptions dhcp_options(const uint8_t* packet,unsigned length,uint32_t transaction,const uint8_t* mac){
    DhcpOptions result;
    if(length<241||length>NET_UDP_MAX||packet[0]!=2||packet[1]!=1||packet[2]!=6||get32(packet+4)!=transaction||
       !same(packet+28,mac,6)||get32(packet+236)!=0x63825363)return result;
    result.offered=get32(packet+16);unsigned at=240;uint32_t seen=0;bool ended=false;
    while(at<length){unsigned code=packet[at++];if(!code)continue;if(code==255){ended=true;break;}
        if(at==length)return DhcpOptions{};unsigned n=packet[at++];if(n>length-at)return DhcpOptions{};
        unsigned bit=code==53?1:code==54?2:code==1?4:code==3?8:code==6?16:code==51?32:code==58?64:code==59?128:0;
        if(bit&&(seen&bit))return DhcpOptions{};seen|=bit;
        if(code==53){if(n!=1)return DhcpOptions{};result.type=packet[at];}
        else if(code==54||code==1||code==51||code==58||code==59){
            if(n!=4)return DhcpOptions{};uint32_t value=get32(packet+at);
            if(code==54)result.server=value;else if(code==1)result.mask=value;else if(code==51)result.lease=value;else if(code==58)result.t1=value;else result.t2=value;
        }else if(code==3||code==6){if(!n||n%4)return DhcpOptions{};if(code==3)result.router=get32(packet+at);else result.dns=get32(packet+at);}
        else if(code==52){return DhcpOptions{};} // Option-overloaded BOOTP fields are not interpreted.
        at+=n;
    }
    if(!ended||!(seen&1)||!unicast(result.server))return DhcpOptions{};result.valid=true;return result;
}
// DISCOVER, selecting REQUEST, renew/rebind REQUEST, and DECLINE share one
// bounded builder. The broadcast flag requests replies usable before IPv4 setup.
inline unsigned dhcp_message(uint8_t* out,uint8_t type,uint32_t xid,const uint8_t* mac,uint32_t current,uint32_t offered,uint32_t server){
    for(unsigned i=0;i<300;++i)out[i]=0;
    out[0]=1;out[1]=1;out[2]=6;put32(out+4,xid);put16(out+10,current?0:0x8000);put32(out+12,current);copy(out+28,mac,6);put32(out+236,0x63825363);
    unsigned at=240;out[at++]=53;out[at++]=1;out[at++]=type;
    out[at++]=61;out[at++]=7;out[at++]=1;copy(out+at,mac,6);at+=6;
    if(offered){out[at++]=50;out[at++]=4;put32(out+at,offered);at+=4;}
    if(server){out[at++]=54;out[at++]=4;put32(out+at,server);at+=4;}
    const unsigned requested[]={1,3,6,51,58,59};out[at++]=55;out[at++]=6;for(unsigned code:requested)out[at++]=(uint8_t)code;
    out[at++]=57;out[at++]=2;put16(out+at,576);at+=2;out[at]=255;return 300;
}
}
#endif
