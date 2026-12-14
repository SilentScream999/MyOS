#ifndef WYZAR_NET_STACK_H
#define WYZAR_NET_STACK_H
#include <stdint.h>
#include <stddef.h>
#include "../core/network_abi.h"
namespace net {
inline uint16_t get16(const uint8_t* p){return (uint16_t)((p[0]<<8)|p[1]);}
inline uint32_t get32(const uint8_t* p){return ((uint32_t)get16(p)<<16)|get16(p+2);}
inline void put16(uint8_t* p,uint16_t v){p[0]=v>>8;p[1]=v;}
inline void put32(uint8_t* p,uint32_t v){put16(p,v>>16);put16(p+2,v);}
inline void copy(void* d,const void* s,unsigned n){auto* a=(uint8_t*)d;auto* b=(const uint8_t*)s;for(unsigned i=0;i<n;++i)a[i]=b[i];}
inline bool same(const uint8_t* a,const uint8_t* b,unsigned n){for(unsigned i=0;i<n;++i)if(a[i]!=b[i])return false;return true;}
inline uint32_t sum(const uint8_t* p,unsigned n,uint32_t value=0){while(n>=2){value+=get16(p);p+=2;n-=2;}if(n)value+=(uint16_t)p[0]<<8;return value;}
inline uint16_t finish(uint32_t value){while(value>>16)value=(value&65535)+(value>>16);return (uint16_t)~value;}
inline uint16_t checksum(const uint8_t* p,unsigned n){return finish(sum(p,n));}
inline bool unicast(uint32_t ip){return ip&&(ip>>24)!=0&&(ip>>24)!=127&&(ip>>24)<224;}
enum State : uint32_t { Idle,Resolving,PingWait,SynSent,DataWait,Closing,Done,Failed,DnsWait };
enum Error : uint32_t { None,Timeout,Unreachable,Reset,TooLarge,LinkLost,Transmit,ConfigurationChanged,DnsMissing,DnsNoAnswer,DnsBadReply,DnsNeedsTcp };
inline bool valid_config(uint32_t ip,uint32_t mask,uint32_t gateway){
    uint32_t inverse=~mask;
    return unicast(ip)&&mask&&!(inverse&(inverse+1))&&inverse>=3&&(ip&inverse)&&(ip&inverse)!=inverse&&
        (!gateway||(unicast(gateway)&&(gateway&mask)==(ip&mask)&&(gateway&inverse)&&(gateway&inverse)!=inverse&&gateway!=ip));
}
struct Stack {
    bool (*send)(void*,const uint8_t*,unsigned)=nullptr;void* context=nullptr;
    void* datagram_context=nullptr;
    void (*on_datagram)(void*,uint32_t,uint16_t,uint32_t,uint16_t,const uint8_t*,unsigned,const uint8_t*)=nullptr;
    void (*on_arp)(void*,uint32_t,const uint8_t*,uint16_t,uint32_t)=nullptr;
    void* socket_context=nullptr;
    bool (*on_tcp)(void*,uint32_t,uint32_t,const uint8_t*,unsigned,uint64_t,const uint8_t*)=nullptr;
    uint8_t mac[6]{},peer_mac[6]{};uint32_t address=0,mask=0,gateway=0,peer=0,next_hop=0;
    State state=Idle;Error error=None;uint32_t operation=0;
    uint64_t now=0,started=0,last_send=0,tx_packets=0,rx_packets=0,dropped=0;
    uint32_t elapsed=0,received=0,sequence=0,ack=0,expected_ack=0;
    uint16_t port=0,source_port=49151,ident=0;unsigned retries=0,pending_size=0;
    bool request_acked=false;NetworkRequest request{};
    uint8_t output[1514]{},pending[1514]{},response[NET_RESPONSE_MAX]{};
    bool active()const{return (state>=Resolving&&state<=Closing)||state==DnsWait;}
    void fail(Error reason){error=reason;state=Failed;pending_size=0;elapsed=(uint32_t)(now-started);}
    void done(){state=Done;pending_size=0;elapsed=(uint32_t)(now-started);}
    bool configure(uint32_t ip,uint32_t netmask,uint32_t router){
        if(active()||!valid_config(ip,netmask,router))return false;
        address=ip;mask=netmask;gateway=router;state=Idle;operation=0;received=0;return true;
    }
    bool emit(unsigned length,bool remember=false){
        if(remember){copy(pending,output,length);pending_size=length;last_send=now;retries=0;}
        if(!send||!send(context,output,length))return false;++tx_packets;return true;
    }
    void ethernet(const uint8_t* destination,uint16_t type){copy(output,destination,6);copy(output+6,mac,6);put16(output+12,type);}
    void arp(uint16_t command,const uint8_t* target_mac,uint32_t target_ip){
        ethernet(target_mac,0x0806);auto* p=output+14;
        put16(p,1);put16(p+2,0x0800);p[4]=6;p[5]=4;put16(p+6,command);
        copy(p+8,mac,6);put32(p+14,address);for(unsigned i=0;i<6;++i)p[18+i]=command==1?0:target_mac[i];
        put32(p+24,target_ip);emit(42);
    }
    void resolve(){const uint8_t broadcast[6]={255,255,255,255,255,255};arp(1,broadcast,next_hop);last_send=now;}
    uint8_t* ip_packet(unsigned length,uint8_t protocol,uint32_t source,uint32_t destination,const uint8_t* hardware){
        ethernet(hardware,0x0800);auto* p=output+14;for(unsigned i=0;i<20;++i)p[i]=0;
        p[0]=0x45;put16(p+2,(uint16_t)(20+length));put16(p+4,ident);put16(p+6,0x4000);p[8]=64;p[9]=protocol;
        put32(p+12,source);put32(p+16,destination);put16(p+10,checksum(p,20));return p+20;
    }
    uint8_t* ipv4(unsigned length,uint8_t protocol){return ip_packet(length,protocol,address,peer,peer_mac);}
    bool udp(uint32_t source,uint32_t destination,uint16_t from,uint16_t to,const uint8_t* data,unsigned length,const uint8_t* hardware){
        if(length>1472||!from||!to)return false;auto* p=ip_packet(8+length,17,source,destination,hardware);
        put16(p,from);put16(p+2,to);put16(p+4,(uint16_t)(8+length));put16(p+6,0);if(length)copy(p+8,data,length);
        uint16_t value=finish(sum(output+26,8)+17+8+length+sum(p,8+length));put16(p+6,value?value:0xffff);
        return emit(42+length);
    }
    uint16_t tcp_sum(const uint8_t* ip,const uint8_t* tcp,unsigned length){return finish(sum(ip+12,8)+6+length+sum(tcp,length));}
    bool tcp_packet(uint32_t source,uint32_t destination,uint16_t from,uint16_t to,uint32_t seq,uint32_t acknowledgment,
                    uint8_t flags,uint16_t window,uint16_t mss,const uint8_t* data,unsigned length,const uint8_t* hardware){
        unsigned header=mss?24:20;if(length>1200||!from||!to)return false;
        auto* p=ip_packet(header+length,6,source,destination,hardware);for(unsigned i=0;i<header;++i)p[i]=0;
        put16(p,from);put16(p+2,to);put32(p+4,seq);put32(p+8,acknowledgment);p[12]=(uint8_t)((header/4)<<4);p[13]=flags;put16(p+14,window);
        if(mss){p[20]=2;p[21]=4;put16(p+22,mss);}if(length)copy(p+header,data,length);
        put16(p+16,tcp_sum(output+14,p,header+length));return emit(34+header+length);
    }
    bool tcp(uint8_t flags,uint32_t seq,const void* data=nullptr,unsigned length=0,bool remember=false){
        auto* p=ipv4(20+length,6);for(unsigned i=0;i<20;++i)p[i]=0;
        put16(p,source_port);put16(p+2,port);put32(p+4,seq);put32(p+8,ack);p[12]=0x50;p[13]=flags;
        put16(p+14,(uint16_t)(NET_RESPONSE_MAX-received));if(length)copy(p+20,data,length);
        put16(p+16,tcp_sum(output+14,p,20+length));return emit(54+length,remember);
    }
    void begin_transport(){
        retries=0;
        if(operation==NET_PING){
            auto* p=ipv4(24,1);for(unsigned i=0;i<24;++i)p[i]=0;
            p[0]=8;put16(p+4,0x5759);put16(p+6,ident);for(unsigned i=8;i<24;++i)p[i]=(uint8_t)(ident+i);
            put16(p+2,checksum(p,24));state=PingWait;if(!emit(58,true))fail(Transmit);
        }else{state=SynSent;expected_ack=sequence+1;if(!tcp(2,sequence,nullptr,0,true))fail(Transmit);}
    }
    bool start(uint32_t kind,const NetworkRequest& req,uint64_t clock){
        if(active()||!address||(kind!=NET_PING&&kind!=NET_TCP)||!unicast(req.destination)||req.destination==address||
           ((req.destination&mask)==(address&mask)&&((req.destination&~mask)==0||(req.destination&~mask)==~mask))||
           (kind==NET_TCP&&(!req.port||!req.length||req.length>sizeof(req.data))))return false;
        peer=req.destination;next_hop=(peer&mask)==(address&mask)?peer:gateway;if(!next_hop)return false;
        request=req;operation=kind;state=Resolving;error=None;received=0;elapsed=0;started=now=clock;
        pending_size=0;retries=0;request_acked=false;port=req.port;ack=0;++ident;
        if(++source_port<49152)source_port=49152;sequence+=65537;resolve();return true;
    }
    void receive(const uint8_t* frame,unsigned length,uint64_t clock){
        now=clock;++rx_packets;
        const uint8_t broadcast[6]={255,255,255,255,255,255};
        if(length<14||(!same(frame,mac,6)&&!same(frame,broadcast,6))||(frame[6]&1)){++dropped;return;}
        auto* p=frame+14;unsigned n=length-14;
        if(get16(frame+12)==0x0806){
            if(n<28||get16(p)!=1||get16(p+2)!=0x0800||p[4]!=6||p[5]!=4||!same(frame+6,p+8,6)){++dropped;return;}
            uint16_t command=get16(p+6);uint32_t sender=get32(p+14),target=get32(p+24);
            if(on_arp&&(command==1||command==2))on_arp(datagram_context,sender,p+8,command,target);
            if(!address||target!=address)return;
            if(state==Resolving&&sender==next_hop&&(command==1||(command==2&&same(p+18,mac,6)))){
                copy(peer_mac,p+8,6);begin_transport();
            }
            if(command==1)arp(2,p+8,sender);return;
        }
        if(get16(frame+12)!=0x0800)return;
        unsigned header=n?(p[0]&15)*4:0;
        if(n<20||(p[0]>>4)!=4||header<20||header>n||get16(p+2)<header||get16(p+2)>n||
           (get16(p+6)&0xbfff)||!p[8]||checksum(p,header)){++dropped;return;}
        n=get16(p+2)-header;auto* data=p+header;uint32_t sender=get32(p+12);
        if(p[9]==17){
            if(n<8||get16(data+4)!=n||!get16(data)||!get16(data+2)||
               (get16(data+6)&&finish(sum(p+12,8)+17+n+sum(data,n)))){++dropped;return;}
            if(on_datagram)on_datagram(datagram_context,sender,get16(data),get32(p+16),get16(data+2),data+8,n-8,frame+6);
            return;
        }
        if(!address||get32(p+16)!=address)return;
        if(p[9]==1){
            if(n<8||checksum(data,n)){++dropped;return;}
            if(data[0]==8&&data[1]==0&&n<=1480){
                // Reply to a validated echo using its Ethernet return path.
                uint32_t saved=peer;uint8_t saved_mac[6];copy(saved_mac,peer_mac,6);
                peer=sender;copy(peer_mac,frame+6,6);auto* out=ipv4(n,1);copy(out,data,n);out[0]=0;put16(out+2,0);put16(out+2,checksum(out,n));emit(34+n);
                peer=saved;copy(peer_mac,saved_mac,6);
            }else if(state==PingWait&&sender==peer&&data[0]==0&&data[1]==0&&n==24&&get16(data+4)==0x5759&&get16(data+6)==ident){
                bool valid=true;for(unsigned i=8;i<24;++i)valid&=data[i]==(uint8_t)(ident+i);if(valid)done();
            }return;
        }
        if(p[9]!=6)return;
        if(n<20||(data[12]>>4)<5||(unsigned)(data[12]>>4)*4>n||tcp_sum(p,data,n)||!unicast(sender)){++dropped;return;}
        bool diagnostic=operation==NET_TCP&&active()&&sender==peer&&get16(data)==port&&get16(data+2)==source_port;
        if(!diagnostic&&on_tcp&&on_tcp(socket_context,sender,address,data,n,clock,frame+6))return;
        if(!diagnostic)return;
        if(n<20||(data[12]>>4)<5||(unsigned)(data[12]>>4)*4>n||tcp_sum(p,data,n)||get16(data)!=port||get16(data+2)!=source_port){++dropped;return;}
        uint32_t seq=get32(data+4),their_ack=get32(data+8);uint8_t flags=data[13];unsigned offset=(data[12]>>4)*4,bytes=n-offset;
        if(flags&4){if((state==SynSent&&(flags&16)&&their_ack==expected_ack)||(state!=SynSent&&seq==ack))fail(Reset);return;}
        if(state==SynSent){
            if((flags&0x3f)!=0x12||their_ack!=expected_ack)return;
            ack=seq+1;sequence=expected_ack;tcp(16,sequence);
            state=DataWait;expected_ack=sequence+request.length;
            if(!tcp(24,sequence,request.data,request.length,true))fail(Transmit);return;
        }
        if(!(flags&16)||flags&2)return;
        if(their_ack==expected_ack){sequence=expected_ack;pending_size=0;request_acked=true;}
        else if(their_ack!=sequence)return;
        if(seq!=ack){tcp(16,sequence);return;}
        if(bytes){
            if(bytes>NET_RESPONSE_MAX-received){tcp(20,sequence);fail(TooLarge);return;}
            copy(response+received,data+offset,bytes);received+=bytes;ack+=bytes;tcp(16,sequence);
        }
        if(flags&1){
            ++ack;tcp(16,sequence);
            if(state==Closing){done();return;}
            if(!request_acked){fail(Reset);return;}
            state=Closing;expected_ack=sequence+1;if(!tcp(17,sequence,nullptr,0,true))fail(Transmit);return;
        }
        if(state==Closing&&their_ack==expected_ack)done();
    }
    void tick(uint64_t clock){
        now=clock;if(!active())return;
        if(state==DnsWait)return; // Resolver owns its own retry/deadline state.
        if(now-started>=8000){fail(Timeout);return;}
        if(now-last_send<600)return;
        if(state==Resolving){if(retries++>=3){fail(Unreachable);return;}resolve();return;}
        if(pending_size){
            if(retries++>=4){fail(Timeout);return;}last_send=now;
            if(send&&send(context,pending,pending_size))++tx_packets;
        }
    }
    void cancel(){if(active()&&operation==NET_TCP&&state>=SynSent)tcp(20,sequence);state=Idle;pending_size=0;received=0;operation=0;}
};
}
#endif
