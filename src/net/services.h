#ifndef WYZAR_NETWORK_SERVICES_H
#define WYZAR_NETWORK_SERVICES_H
#include "stack.h"
#include "udp.h"
#include "dhcp.h"
#include "dns.h"
namespace net {
struct DhcpCounts {unsigned replies=0,offers=0,acks=0,naks=0,conflicts=0,discovers=0,requests=0;};
struct Services {
    DhcpCounts dhcp_counts{};
    Stack* network=nullptr;UdpEndpoints udp;
    void* neighbor_context=nullptr;bool (*neighbor_wanted)(void*,uint32_t)=nullptr;
    struct Neighbor {uint32_t address=0;uint8_t mac[6]{};uint64_t until=0;} neighbors[8];
    struct Tx {bool active=false;uint8_t kind=0;uint32_t owner=0,handle=0,source=0,destination=0,hop=0;
        uint16_t from=0,to=0,length=0;unsigned attempts=0;uint64_t until=0,arp_at=0;uint8_t data[NET_UDP_MAX]{};} outgoing[10];
    struct Cache {char name[254]{};uint32_t address=0;uint64_t until=0;} cache[8];
    unsigned next_cache=0,next_neighbor=0;uint32_t rng=1,generation=0,dns_server=0,dns_queries=0,dns_hits=0,tx_dropped=0;
    bool automatic=false,connected=false;DhcpState dhcp_state=DhcpOff;
    bool wireless=false,unicast_offer=false;
    uint32_t xid=0,dhcp_server=0;unsigned dhcp_attempts=0,probes=0;
    uint64_t now=0,dhcp_next=0,lease_started=0,expires=0,renew_at=0,rebind_at=0;
    DhcpOptions offered;
    char dns_original[254]{},dns_current[254]{};uint16_t dns_id=0,dns_port=0;
    unsigned dns_attempts=0,dns_chain=0;uint32_t dns_ttl=86400;
    uint64_t dns_started=0,dns_next=0,dns_cache_until=UINT64_MAX;uint8_t scratch[512]{};

    uint32_t random(){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng?rng:(rng=0x57595a41);}
    void initialize(Stack& stack,uint32_t seed){
        network=&stack;rng=seed?seed:1;stack.datagram_context=this;
        stack.on_datagram=[](void* p,uint32_t source,uint16_t from,uint32_t destination,uint16_t to,const uint8_t* data,unsigned length,const uint8_t* mac){
            ((Services*)p)->receive(source,from,destination,to,data,length,mac);
        };
        stack.on_arp=[](void* p,uint32_t source,const uint8_t* mac,uint16_t command,uint32_t target){((Services*)p)->arp_received(source,mac,command,target);};
    }
    void cancel_kind(unsigned kind){for(auto& tx:outgoing)if(tx.active&&tx.kind==kind)tx.active=false;}
    void clear_cache(){for(auto& item:cache)item.until=0;}
    void clear_routes(){for(auto& n:neighbors)n.until=0;for(auto& tx:outgoing)tx.active=false;udp.clear_queues();clear_cache();}
    void clear_configuration(Error reason){
        if(network->active())network->fail(reason);
        network->address=network->mask=network->gateway=dns_server=0;expires=renew_at=rebind_at=0;
        clear_routes();++generation;
    }
    void discover(){
        dhcp_state=DhcpSelecting;xid=random();offered={};unicast_offer=wireless;dhcp_attempts=0;dhcp_next=now;send_dhcp();
    }
    void enable_dhcp(uint64_t clock){now=clock;automatic=true;dhcp_counts={};clear_configuration(ConfigurationChanged);
        if(connected)discover();else dhcp_state=DhcpLinkWait;
    }
    bool configure(uint32_t address,uint32_t mask,uint32_t gateway){
        if(network->active()||!valid_config(address,mask,gateway))return false;
        automatic=false;dhcp_state=DhcpOff;clear_configuration(ConfigurationChanged);
        return network->configure(address,mask,gateway);
    }
    bool set_dns(uint32_t address){
        if(network->active()||!unicast(address))return false;dns_server=address;clear_cache();return true;
    }
    void link_event(bool up,uint64_t clock){
        now=clock;if(connected==up)return;connected=up;
        if(network->active())network->fail(LinkLost);clear_routes();
        if(automatic){clear_configuration(LinkLost);if(up)discover();else dhcp_state=DhcpLinkWait;}
    }
    bool broadcast(uint32_t address)const{return address==0xffffffffu||(network->address&&address==(network->address|~network->mask));}
    uint32_t route(uint32_t address)const{return (address&network->mask)==(network->address&network->mask)?address:network->gateway;}
    bool queue(uint32_t source,uint32_t destination,uint16_t from,uint16_t to,const uint8_t* data,unsigned length,
               unsigned kind=0,uint32_t owner=0,uint32_t handle=0){
        if(!connected||length>NET_UDP_MAX||!from||!to||(!broadcast(destination)&&!unicast(destination)))return false;
        if(!broadcast(destination)&&(!network->address||!route(destination)))return false;
        unsigned slot=kind==1?0:kind==2?1:10;
        if(!kind){for(unsigned i=2;i<10;++i)if(!outgoing[i].active){slot=i;break;}}
        if(slot==10)return false;auto& tx=outgoing[slot];
        tx.active=true;tx.kind=(uint8_t)kind;tx.owner=owner;tx.handle=handle;tx.source=source;tx.destination=destination;
        tx.hop=broadcast(destination)?0:route(destination);tx.from=from;tx.to=to;tx.length=(uint16_t)length;
        tx.attempts=0;tx.until=now+3000;tx.arp_at=now;if(length)copy(tx.data,data,length);return true;
    }
    void flush(){
        const uint8_t all[6]={255,255,255,255,255,255};
        for(auto& tx:outgoing)if(tx.active){
            if(now>=tx.until){tx.active=false;++tx_dropped;continue;}
            const uint8_t* hardware=tx.hop?nullptr:all;
            if(tx.hop)for(const auto& n:neighbors)if(n.address==tx.hop&&n.until>now){hardware=n.mac;break;}
            if(hardware){if(network->udp(tx.source,tx.destination,tx.from,tx.to,tx.data,tx.length,hardware))tx.active=false;}
            else if(now>=tx.arp_at&&tx.attempts<3){network->arp(1,all,tx.hop);tx.arp_at=now+500;++tx.attempts;}
        }
    }
    void arp_received(uint32_t source,const uint8_t* hardware,uint16_t,uint32_t target){
        now=network->now;
        if(dhcp_state==DhcpProbing&&!same(hardware,network->mac,6)&&
           (source==offered.offered||(!source&&target==offered.offered))){
            ++dhcp_counts.conflicts;
            unsigned length=dhcp_message(scratch,4,xid,network->mac,0,offered.offered,offered.server);
            clear_configuration(ConfigurationChanged);queue(0,0xffffffff,68,67,scratch,length,1);
            dhcp_state=DhcpBackoff;dhcp_next=now+10000;return;
        }
        if(!network->address||target!=network->address||!unicast(source)||(hardware[0]&1))return;
        bool nonzero=false,wanted=false;for(unsigned i=0;i<6;++i)nonzero|=hardware[i]!=0;
        for(const auto& tx:outgoing)wanted|=tx.active&&tx.hop==source;
        if(neighbor_wanted)wanted|=neighbor_wanted(neighbor_context,source);
        if(!nonzero||!wanted)return;
        auto* slot=&neighbors[next_neighbor++%8];for(auto& n:neighbors)if(n.address==source){slot=&n;break;}
        slot->address=source;copy(slot->mac,hardware,6);slot->until=now+60000;
    }
    bool send_udp(uint32_t owner,uint32_t handle,uint32_t destination,uint16_t port,const uint8_t* data,unsigned length){
        auto* endpoint=udp.find(owner,handle);
        if(!endpoint||!network->address||(!broadcast(destination)&&((destination&network->mask)==(network->address&network->mask))&&!(destination&~network->mask)))return false;
        return queue(network->address,destination,endpoint->port,port,data,length,0,owner,handle);
    }
    bool close_udp(uint32_t owner,uint32_t handle){
        if(!udp.close(owner,handle))return false;
        for(auto& tx:outgoing)if(tx.active&&!tx.kind&&tx.owner==owner&&tx.handle==handle)tx.active=false;return true;
    }
    void send_dhcp(){
        bool renewing=dhcp_state==DhcpRenewing||dhcp_state==DhcpRebinding;
        unsigned length=dhcp_message(scratch,dhcp_state==DhcpSelecting?1:3,xid,network->mac,
            renewing?network->address:0,dhcp_state==DhcpRequesting?offered.offered:0,dhcp_state==DhcpRequesting?offered.server:0);
        // Broadcast both requests. Wi-Fi accepts a unicast reply before
        // binding. Alternate on timeout and reuse the offer's reply mode.
        if(dhcp_state==DhcpSelecting)++dhcp_counts.discovers;
        if(dhcp_state==DhcpRequesting)++dhcp_counts.requests;
        if(wireless&&!renewing&&((dhcp_attempts&1u)!=unicast_offer))put16(scratch+10,0);
        queue(renewing?network->address:0,dhcp_state==DhcpRenewing?dhcp_server:0xffffffff,68,67,scratch,length,1);
        ++dhcp_attempts;unsigned shift=dhcp_attempts>4?4:dhcp_attempts-1;dhcp_next=now+(1000ull<<shift);
        if(renewing){uint64_t boundary=dhcp_state==DhcpRenewing?rebind_at:expires;
            uint64_t interval=boundary>now?(boundary-now)/2:1000;if(interval<1000)interval=1000;if(interval>60000)interval=60000;dhcp_next=now+interval;
        }
    }
    void apply_lease(){
        bool changed=network->address!=offered.offered||network->mask!=offered.mask||network->gateway!=offered.router;
        if(changed)clear_configuration(ConfigurationChanged);
        if(dns_server!=offered.dns){clear_cache();if(network->state==DnsWait)network->fail(ConfigurationChanged);}
        network->address=offered.offered;network->mask=offered.mask;network->gateway=offered.router;dns_server=offered.dns;
        dhcp_server=offered.server;dhcp_state=DhcpBound;cancel_kind(1);
        if(offered.lease==0xffffffff){expires=renew_at=rebind_at=UINT64_MAX;return;}
        uint64_t duration=(uint64_t)offered.lease*1000,t1=(uint64_t)offered.t1*1000,t2=(uint64_t)offered.t2*1000;
        if(!t1||t1>=t2||t2>=duration){t1=duration/2;t2=duration*7/8;}
        expires=lease_started+duration;renew_at=lease_started+t1;rebind_at=lease_started+t2;
    }
    void dhcp_receive(uint32_t source,const uint8_t* data,unsigned length){
        if(!automatic||!connected||dhcp_state==DhcpOff||dhcp_state==DhcpBound||dhcp_state==DhcpProbing||dhcp_state==DhcpBackoff||dhcp_state==DhcpLinkWait)return;
        ++dhcp_counts.replies;
        auto options=dhcp_options(data,length,xid,network->mac);
        if(!options.valid||(!get32(data+24)&&source!=options.server))return;
        if(dhcp_state==DhcpSelecting){
            if(options.type!=2||!unicast(options.offered)||!valid_config(options.offered,options.mask,options.router))return;
            ++dhcp_counts.offers;unicast_offer=wireless&&(dhcp_attempts&1u);
            offered=options;dhcp_state=DhcpRequesting;dhcp_attempts=0;send_dhcp();return;
        }
        if(dhcp_state!=DhcpRequesting&&dhcp_state!=DhcpRenewing&&dhcp_state!=DhcpRebinding)return;
        uint32_t expected=dhcp_state==DhcpRequesting?offered.server:dhcp_server;
        if(dhcp_state!=DhcpRebinding&&options.server!=expected)return;
        if(options.type==6){++dhcp_counts.naks;clear_configuration(ConfigurationChanged);dhcp_state=DhcpBackoff;dhcp_next=now+1000;return;}
        if(options.type!=5||!options.lease)return;
        if(!options.offered)options.offered=network->address;
        if(dhcp_state==DhcpRequesting&&options.offered!=offered.offered)return;
        if(!options.mask)options.mask=dhcp_state==DhcpRequesting?offered.mask:network->mask;
        if(!options.dns)options.dns=dhcp_state==DhcpRequesting?offered.dns:dns_server;
        // Router omission on renew retains the existing route.
        if(!options.router)options.router=dhcp_state==DhcpRequesting?offered.router:network->gateway;
        if(!valid_config(options.offered,options.mask,options.router)||(options.dns&&!unicast(options.dns)))return;
        ++dhcp_counts.acks;offered=options;lease_started=now;cancel_kind(1);
        if(network->address==offered.offered){apply_lease();return;}
        clear_configuration(ConfigurationChanged);dhcp_state=DhcpProbing;probes=0;dhcp_next=now;
    }
    void send_dns(){
        unsigned length=dns_query(scratch,dns_id,dns_current);
        queue(network->address,dns_server,dns_port,53,scratch,length,2);++dns_queries;++dns_attempts;dns_next=now+1000;
    }
    bool resolve(const NetworkRequest& request,uint64_t clock){
        now=clock;if(network->active()||!network->address||!connected||!request.length||request.length>253)return false;
        char canonical[254];if(!dns_canonical(request.data,request.length,canonical))return false;
        network->cancel();network->operation=NET_RESOLVE;network->started=network->now=now;network->state=DnsWait;network->error=None;
        copy(dns_original,canonical,dns_length(canonical)+1);copy(dns_current,canonical,dns_length(canonical)+1);
        for(const auto& item:cache)if(item.until>now&&dns_equal(item.name,canonical)){
            put32(network->response,item.address);network->received=4;network->done();++dns_hits;return true;
        }
        if(!dns_server){network->fail(DnsMissing);return true;}
        dns_started=now;dns_attempts=dns_chain=0;dns_ttl=86400;dns_cache_until=UINT64_MAX;dns_id=(uint16_t)random();dns_port=(uint16_t)(61000+random()%4000);send_dns();return true;
    }
    void dns_receive(uint32_t source,uint16_t from,uint16_t to,const uint8_t* data,unsigned length){
        if(network->state!=DnsWait||source!=dns_server||from!=53||to!=dns_port)return;
        auto answer=dns_answer(data,length,dns_id,dns_current);
        if(answer.result==DnsIgnore)return;
        if(answer.ttl<dns_ttl)dns_ttl=answer.ttl;
        uint64_t until=now+(uint64_t)answer.ttl*1000;if(until<dns_cache_until)dns_cache_until=until;
        if(answer.result==DnsAddress){
            put32(network->response,answer.address);network->received=4;network->now=now;network->done();cancel_kind(2);
            if(dns_cache_until>now){auto& item=cache[next_cache++%8];copy(item.name,dns_original,dns_length(dns_original)+1);item.address=answer.address;item.until=dns_cache_until;}
        }else if(answer.result==DnsAlias){
            if(++dns_chain>=8||dns_equal(answer.alias,dns_original)){network->fail(DnsBadReply);return;}
            copy(dns_current,answer.alias,dns_length(answer.alias)+1);dns_id=(uint16_t)random();dns_attempts=0;send_dns();
        }else{network->fail(answer.result==DnsTruncated?DnsNeedsTcp:answer.result==DnsNotFound?DnsNoAnswer:DnsBadReply);cancel_kind(2);}
    }
    void receive(uint32_t source,uint16_t from,uint32_t destination,uint16_t to,const uint8_t* data,unsigned length,const uint8_t*){
        now=network->now;
        if(to==68&&from==67){dhcp_receive(source,data,length);return;}
        if(!connected||!network->address||(destination!=network->address&&!broadcast(destination))||!unicast(source))return;
        if(destination==network->address&&from==53&&to==dns_port){dns_receive(source,from,to,data,length);return;}
        if(to<1024||to>=61000){++udp.dropped;return;}udp.receive(source,from,to,data,length);
    }
    void tick(uint64_t clock){
        now=clock;network->now=clock;if(!connected)return;
        if(automatic){
            if(expires&&expires!=UINT64_MAX&&now>=expires){clear_configuration(ConfigurationChanged);discover();}
            else if(dhcp_state==DhcpBound&&now>=renew_at&&renew_at!=UINT64_MAX){dhcp_state=DhcpRenewing;xid=random();dhcp_attempts=0;send_dhcp();}
            else if(dhcp_state==DhcpRenewing&&now>=rebind_at){dhcp_state=DhcpRebinding;dhcp_attempts=0;send_dhcp();}
            else if(dhcp_state==DhcpProbing&&now>=dhcp_next){
                if(probes<2){const uint8_t all[6]={255,255,255,255,255,255};network->arp(1,all,offered.offered);++probes;dhcp_next=now+500;}
                else if(offered.lease==0xffffffff||now<lease_started+(uint64_t)offered.lease*1000)apply_lease();else discover();
            }else if(now>=dhcp_next){
                if(dhcp_state==DhcpBackoff)discover();
                else if(dhcp_state==DhcpSelecting||dhcp_state==DhcpRequesting){
                    if(dhcp_attempts>=4){cancel_kind(1);dhcp_state=DhcpBackoff;dhcp_next=now+(wireless?5000:30000);}else send_dhcp();
                }else if(dhcp_state==DhcpRenewing||dhcp_state==DhcpRebinding)send_dhcp();
            }
        }
        if(network->state==DnsWait){
            if(now-dns_started>=8000){network->fail(Timeout);cancel_kind(2);}
            else if(now>=dns_next){if(dns_attempts>=3){network->fail(Timeout);cancel_kind(2);}else send_dns();}
        }else cancel_kind(2);
        flush();
    }
    bool fast()const{
        if(network->active()||dhcp_state==DhcpSelecting||dhcp_state==DhcpRequesting||dhcp_state==DhcpProbing)return true;
        for(const auto& tx:outgoing)if(tx.active)return true;return false;
    }
    NetworkDetails details()const{
        NetworkDetails result{};result.automatic=automatic;result.dhcp_state=dhcp_state;result.dns_server=dns_server;
        auto seconds=[&](uint64_t end){return end==UINT64_MAX?0xffffffffu:end>now?(uint32_t)((end-now+999)/1000):0u;};
        result.lease_seconds=seconds(expires);result.renew_seconds=seconds(renew_at);result.rebind_seconds=seconds(rebind_at);
        result.dns_queries=dns_queries;result.dns_cache_hits=dns_hits;result.udp_dropped=udp.dropped+tx_dropped;
        for(const auto& tx:outgoing)result.udp_queued+=tx.active;result.configuration_generation=generation;return result;
    }
};
}
#endif
