#ifndef WYZAR_WIFI_DATA_H
#define WYZAR_WIFI_DATA_H
#include "wifi_session.h"
#include "services.h"
namespace net::wifi {
struct DataPacket {unsigned bytes=0;uint8_t data[1600]{};};
struct DataFifo {
    DataPacket packets[8]{};unsigned first=0,count=0;
    void clear(){private_clear(packets,sizeof(packets));first=count=0;}
    bool push(const uint8_t* p,unsigned bytes){if(!p||!bytes||bytes>1600||count==8)return false;
        auto& target=packets[(first+count)&7];target.bytes=bytes;copy(target.data,p,bytes);++count;return true;}
    bool pop(DataPacket& output){if(!count)return false;auto& source=packets[first];output.bytes=source.bytes;copy(output.data,source.data,source.bytes);private_clear(&source,sizeof(source));first=(first+1)&7;--count;return true;}
};
// Shared only with the owner process. Every method is serialized by the driver.
struct DataPipe {
    DataFifo ethernet_out,air_in;DataPacket air_out,ethernet_in;
    NetworkWifiDataInfo info{};uint32_t owner=0;uint8_t local[6]{},peer[6]{};bool ready=false,closed=false;
    // A new survey begins before the service opens its next data pipe.
    NetworkWifiDataInfo report_for(unsigned generation)const{
        return generation&&info.generation==generation?info:NetworkWifiDataInfo{};
    }
    void wipe(){ethernet_out.clear();air_in.clear();private_clear(&air_out,sizeof(air_out));private_clear(&ethernet_in,sizeof(ethernet_in));private_clear(local,6);private_clear(peer,6);ready=false;}
    void begin(uint32_t pid,unsigned generation,const uint8_t station[6],const uint8_t ap[6]){
        wipe();owner=pid;closed=false;info={};info.version=1;info.generation=generation;info.phase=1;copy(local,station,6);copy(peer,ap,6);
    }
    void finish(bool good,unsigned error){wipe();closed=true;info.phase=good?3:4;info.error=error;}
    int access(uint32_t pid,unsigned generation)const{if(!owner)return -3;if(owner!=pid)return -2;if(generation!=info.generation)return -6;return 0;}
    bool ethernet(const uint8_t* p,unsigned bytes,bool incoming)const{
        if(!p||bytes<14||bytes>1514||(get16(p+12)!=0x0800&&get16(p+12)!=0x0806))return false;
        if(!incoming)return same(p+6,local,6);
        unsigned any=0;for(unsigned i=0;i<6;++i)any|=p[6+i];return any&&!(p[6]&1)&&((p[0]&1)||same(p,local,6));
    }
    bool air(const uint8_t* p,unsigned bytes,bool incoming)const{
        if(!p||bytes<48||bytes>1562||(p[0]!=8&&p[0]!=0x88)||(p[1]&0xc7)!=(incoming?0x42:0x41)||(p[22]&15))return false;
        bool qos=p[0]==0x88;unsigned header=qos?26:24;if(qos&&(p[24]&0x80))return false;
        if(incoming){if(!same(p+10,peer,6)||(!(p[4]&1)&&!same(p+4,local,6)))return false;}
        else if(!same(p+4,peer,6)||!same(p+10,local,6))return false;
        const uint8_t* ccmp=p+header;if(ccmp[2]||(ccmp[3]&63)!=0x20||(!incoming&&ccmp[3]!=0x20))return false;
        unsigned pn=ccmp[0]|ccmp[1];for(unsigned i=4;i<8;++i)pn|=ccmp[i];return pn!=0;
    }
    int incoming_air(const uint8_t* p,unsigned bytes){
        if(!ready||closed||!air(p,bytes,true))return 0;
        if(!air_in.push(p,bytes)){++info.dropped;return 0;}++info.air_rx;return 1;
    }
    bool emit(const uint8_t* p,unsigned bytes){if(!ready||closed||!ethernet(p,bytes,false)||!ethernet_out.push(p,bytes)){++info.dropped;return false;}++info.ethernet_tx;return true;}
    int transfer(uint32_t pid,unsigned action,NetworkWifiData& packet){
        if(packet.version!=1||packet.reserved)return -1;int status=access(pid,packet.generation);if(status)return status;
        if(closed)return -2;if(!ready)return -3;
        if(action==NET_WIFI_AIR_SEND||action==NET_WIFI_ETH_SEND){
            bool wireless=action==NET_WIFI_AIR_SEND;
            if(wireless?!air(packet.data,packet.length,false):!ethernet(packet.data,packet.length,true))return -1;
            auto& target=wireless?air_out:ethernet_in;if(target.bytes)return -2;target.bytes=packet.length;copy(target.data,packet.data,packet.length);return 0;
        }
        auto& queue=action==NET_WIFI_ETH_GET?ethernet_out:air_in;
        private_clear(packet.data,sizeof(packet.data));packet.length=0;if(!queue.count)return 0;
        auto& source=queue.packets[queue.first];packet.length=source.bytes;copy(packet.data,source.data,source.bytes);
        private_clear(&source,sizeof(source));queue.first=(queue.first+1)&7;--queue.count;return 1;
    }
};
// A private instance of the existing protocol implementations, never installed
// as the selected OS adapter. The owner supplies authenticated Ethernet frames.
struct IPv4Probe {
    Stack network;Services services;uint64_t next_arp=0;unsigned arp_attempts=0;
    void begin(const uint8_t mac[6],void* context,bool (*send)(void*,const uint8_t*,unsigned),uint64_t now){
        private_clear(&network,sizeof(network));private_clear(&services,sizeof(services));
        network.source_port=49151;network.context=context;network.send=send;copy(network.mac,mac,6);
        services.dns_ttl=86400;services.dns_cache_until=UINT64_MAX;services.initialize(network,(uint32_t)now^0x57594649);
        services.neighbor_context=this;services.neighbor_wanted=[](void* p,uint32_t ip){return ((IPv4Probe*)p)->network.gateway==ip;};
        services.link_event(true,now);services.enable_dhcp(now);next_arp=0;arp_attempts=0;
    }
    void receive(const uint8_t* p,unsigned bytes,uint64_t now){network.receive(p,bytes,now);}
    bool bound()const{return services.dhcp_state==DhcpBound&&network.address;}
    bool gateway_ready()const{
        if(!bound())return false;if(!network.gateway)return true;
        for(const auto& n:services.neighbors)if(n.address==network.gateway&&n.until>services.now)return true;return false;
    }
    void tick(uint64_t now){
        services.tick(now);network.tick(now);
        if(bound()&&!gateway_ready()&&arp_attempts<8&&now>=next_arp){const uint8_t all[6]={255,255,255,255,255,255};network.arp(1,all,network.gateway);++arp_attempts;next_arp=now+500;}
    }
    void clear(){private_clear(&network,sizeof(network));private_clear(&services,sizeof(services));next_arp=0;arp_attempts=0;}
};
static_assert(sizeof(NetworkWifiData)==1616&&sizeof(NetworkWifiDataInfo)==48);
}
#endif
