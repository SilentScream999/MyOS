#include <cassert>
#include <cstring>
#include <cstdio>
#include <vector>
#include <memory>
#include "src/net/wifi_data.h"
using Bytes=std::vector<uint8_t>;
struct Wire {std::vector<Bytes> packets;static bool send(void* p,const uint8_t* b,unsigned n){((Wire*)p)->packets.emplace_back(b,b+n);return true;}};
static void option(Bytes& p,unsigned kind,uint32_t value){p.push_back(kind);p.push_back(4);unsigned at=p.size();p.resize(at+4);net::put32(p.data()+at,value);}
static Bytes lease(net::wifi::IPv4Probe& probe,unsigned type){
    Bytes p(240);p[0]=2;p[1]=1;p[2]=6;net::put32(p.data()+4,probe.services.xid);net::put32(p.data()+16,0x0a00020f);net::copy(p.data()+28,probe.network.mac,6);net::put32(p.data()+236,0x63825363);
    p.insert(p.end(),{53,1,(uint8_t)type});option(p,54,0x0a000202);option(p,1,0xffffff00);option(p,3,0x0a000202);option(p,6,0x0a000203);option(p,51,3600);p.push_back(255);return p;
}
static void protocol(){
    auto probe=std::make_unique<net::wifi::IPv4Probe>();Wire client,router;net::Stack server;server.context=&router;server.send=Wire::send;
    const uint8_t local[6]={2,1,2,3,4,5},remote[6]={2,6,7,8,9,10},all[6]={255,255,255,255,255,255};net::copy(server.mac,remote,6);assert(server.configure(0x0a000202,0xffffff00,0));
    probe->begin(local,&client,Wire::send,0);probe->tick(0);assert(!client.packets.empty()&&probe->services.dhcp_state==net::DhcpSelecting);
    auto reply=[&](unsigned type,uint64_t now){auto payload=lease(*probe,type);assert(server.udp(server.address,0xffffffff,67,68,payload.data(),payload.size(),all));probe->receive(router.packets.back().data(),router.packets.back().size(),now);};
    reply(2,100);probe->tick(100);assert(probe->services.dhcp_state==net::DhcpRequesting);reply(5,200);
    probe->tick(200);probe->tick(700);probe->tick(1200);assert(probe->bound()&&!probe->gateway_ready());
    const auto& arp=client.packets.back();assert(net::get16(arp.data()+12)==0x0806&&net::get32(arp.data()+38)==server.address);
    server.receive(arp.data(),arp.size(),1201);const auto& response=router.packets.back();probe->receive(response.data(),response.size(),1202);assert(probe->gateway_ready());
    probe->clear();assert(!probe->network.address&&!probe->services.network);puts("PASS: private shared IPv4/DHCP implementation, lease conflict probes, authenticated gateway ARP and configuration clearing");
}
static void queues(){
    auto pipe=std::make_unique<net::wifi::DataPipe>();const uint8_t local[6]={2,1,2,3,4,5},peer[6]={2,6,7,8,9,10};pipe->begin(7,9,local,peer);
    NetworkWifiData packet{};packet.version=1;packet.generation=9;packet.length=48;packet.data[0]=8;packet.data[1]=0x41;net::copy(packet.data+4,peer,6);net::copy(packet.data+10,local,6);packet.data[24]=1;packet.data[27]=0x20;
    assert(pipe->transfer(7,NET_WIFI_AIR_SEND,packet)==-3);pipe->ready=true;
    assert(pipe->transfer(8,NET_WIFI_AIR_SEND,packet)==-2);packet.generation=8;assert(pipe->transfer(7,NET_WIFI_AIR_SEND,packet)==-6);packet.generation=9;
    packet.data[1]=1;assert(pipe->transfer(7,NET_WIFI_AIR_SEND,packet)==-1);packet.data[1]=0x41;
    assert(pipe->transfer(7,NET_WIFI_AIR_SEND,packet)==0&&pipe->transfer(7,NET_WIFI_AIR_SEND,packet)==-2);net::wifi::private_clear(&pipe->air_out,sizeof(pipe->air_out));
    packet.data[1]=0x42;net::copy(packet.data+4,local,6);net::copy(packet.data+10,peer,6);
    for(unsigned i=0;i<8;++i)assert(pipe->incoming_air(packet.data,48)==1);assert(pipe->incoming_air(packet.data,48)==0&&pipe->info.dropped==1);
    assert(pipe->transfer(7,NET_WIFI_AIR_GET,packet)==1&&packet.length==48);
    packet={};packet.version=1;packet.generation=9;packet.length=42;net::copy(packet.data,local,6);net::copy(packet.data+6,peer,6);net::put16(packet.data+12,0x0806);
    assert(pipe->transfer(7,NET_WIFI_ETH_SEND,packet)==0);packet.data[12]=0x86;packet.data[13]=0xdd;assert(pipe->transfer(7,NET_WIFI_ETH_SEND,packet)==-1);
    pipe->closed=true;assert(pipe->transfer(7,NET_WIFI_ETH_GET,packet)==-2);pipe->finish(true,0);
    pipe->info.dhcp_state=net::DhcpBound;pipe->info.flags=NET_WIFI_DATA_DHCP_BOUND;
    assert(pipe->report_for(9).dhcp_state==net::DhcpBound);
    auto next=pipe->report_for(10);assert(!next.phase&&!next.dhcp_state&&!next.flags&&!next.air_tx);
    assert(pipe->info.phase==3&&!pipe->ready&&!pipe->air_in.count);for(auto c:pipe->local)assert(!c);
    puts("PASS: private data owner/generation guards, protected AP-bound frame formats, typed IPv4/ARP allowlists, queue bounds and clearing");
}
int main(){protocol();queues();}
