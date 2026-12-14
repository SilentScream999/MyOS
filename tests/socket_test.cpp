#include <cassert>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <vector>
#include "src/net/sockets.h"
static_assert(sizeof(SocketRequest)==48&&sizeof(SocketPoll)==8&&sizeof(SocketInfo)==64);
struct Nic {
    net::Stack network;net::Services service;net::SocketTable sockets;
    std::deque<std::vector<uint8_t>> frames;
    Nic(uint32_t ip,uint8_t mac){network.mac[0]=2;network.mac[5]=mac;network.context=this;
        network.send=[](void* p,const uint8_t* b,unsigned n){((Nic*)p)->frames.emplace_back(b,b+n);return true;};
        service.initialize(network,mac);service.connected=true;assert(service.configure(ip,0xffffff00,0));sockets.initialize(service,mac);}
    void tick(uint64_t time){service.tick(time);sockets.tick(time);}
};
struct Rig {
    Nic a{0x0a000201,1},b{0x0a000202,2};uint64_t time=0;
    void deliver(Nic& source,Nic& target){unsigned budget=0;while(!source.frames.empty()){
        assert(++budget<100);auto frame=std::move(source.frames.front());source.frames.pop_front();target.network.receive(frame.data(),frame.size(),time);}}
    void pump(unsigned rounds=20){for(unsigned i=0;i<rounds;++i){time+=10;a.tick(time);b.tick(time);deliver(a,b);deliver(b,a);}}
};
static void udp(){auto r=std::make_unique<Rig>();auto& t=r->a.sockets;
    auto id=t.create(7,WSOCK_DGRAM);assert(id>0);auto* d=t.find(7,id);assert(!t.find(8,id));
    assert(t.bind(*d,0,12000)==0);assert(t.bind(*d,0,12001)==WSOCK_INVALID);
    auto other=t.create(7,WSOCK_DGRAM);assert(t.bind(*t.find(7,other),0,12000)==WSOCK_ADDR_IN_USE);
    assert(t.connect(*d,0x0a000202,13000)==0);uint8_t bytes[16]{};SocketRequest request{};
    auto* unconnected=t.find(7,other);assert(t.connect(*unconnected,0x0a000200,13000)==WSOCK_INVALID);
    assert(t.send(*unconnected,0x0a000200,13000,bytes,1)==WSOCK_INVALID);
    assert(t.receive(*d,bytes,16,request)==WSOCK_AGAIN);
    assert(!r->a.service.udp.receive(0x0a000203,13000,12000,(const uint8_t*)"bad",3));
    assert(!r->a.service.udp.receive(0x0a000202,13001,12000,(const uint8_t*)"bad",3));
    assert(r->a.service.udp.receive(0x0a000202,13000,12000,(const uint8_t*)"hello",5));
    SocketPoll entries[]={{(uint32_t)id,WSOCK_IN,0},{(uint32_t)other,WSOCK_OUT,0}};
    assert(t.poll(7,entries,2)==2&&entries[0].revents==WSOCK_IN);
    assert(t.receive(*d,bytes,2,request)==2&&request.flags==WSOCK_TRUNC&&request.address==0x0a000202&&request.port==13000&&!memcmp(bytes,"he",2));
    assert(r->a.service.udp.receive(0x0a000202,13000,12000,nullptr,0));assert(t.events(*d)&WSOCK_IN);
    assert(t.receive(*d,bytes,16,request)==0&&!request.flags);assert(t.receive(*d,bytes,16,request)==WSOCK_AGAIN);
    assert(t.send(*d,0,0,(const uint8_t*)"hello",5)==5);assert(t.send(*d,0x0a000203,13000,bytes,1)==WSOCK_INVALID);
    auto peer=r->b.sockets.create(8,WSOCK_DGRAM);auto* e=r->b.sockets.find(8,peer);assert(r->b.sockets.bind(*e,0,13000)==0);r->pump();
    assert(r->b.sockets.receive(*e,bytes,16,request)==5&&!memcmp(bytes,"hello",5));
    assert(t.shutdown(*d,2)==0);assert(t.send(*d,0,0,bytes,1)==WSOCK_PIPE);assert(t.receive(*d,bytes,16,request)==0);
    t.close(*d);assert(!t.find(7,id));auto replacement=t.create(7,WSOCK_DGRAM);assert(replacement!=id);
    assert(t.poll(8,entries,2)==2&&entries[0].revents==WSOCK_NVAL&&entries[1].revents==WSOCK_NVAL);
    t.reap([](uint32_t){return false;});for(const auto& item:t.descriptors)assert(!item.owner);
    for(unsigned i=0;i<16;++i)assert(t.create(7,WSOCK_STREAM)>0);assert(t.create(7,WSOCK_STREAM)==WSOCK_FULL);
    puts("PASS: owned generation descriptors, limits, UDP peer filtering, datagrams/truncation/empty packets, readiness, shutdown and owner cleanup");
}
static void streams(){auto r=std::make_unique<Rig>();auto& a=r->a.sockets;auto& b=r->b.sockets;
    auto listener=b.create(20,WSOCK_STREAM);auto* l=b.find(20,listener);assert(b.bind(*l,0,18080)==0&&b.listen(*l,4)==0);
    uint32_t clients[4],accepted[4];SocketRequest request{};
    for(unsigned i=0;i<4;++i){clients[i]=a.create(10,WSOCK_STREAM);auto* d=a.find(10,clients[i]);assert(a.connect(*d,0x0a000202,18080)==WSOCK_IN_PROGRESS);}
    r->pump();assert(b.events(*l)&WSOCK_IN);
    for(unsigned i=0;i<4;++i){auto child=b.accept(*l,request);assert(child>0&&request.address==0x0a000201);
        unsigned match=4;for(unsigned j=0;j<4;++j)if(a.info(*a.find(10,clients[j])).local_port==request.port)match=j;
        assert(match<4);accepted[match]=(uint32_t)child;
        assert(a.info(*a.find(10,clients[i])).state==TcEstablished);assert(a.events(*a.find(10,clients[i]))&WSOCK_OUT);}
    assert(b.accept(*l,request)==WSOCK_AGAIN);
    // Multiple streams share the ARP cache and retain independent byte ordering.
    uint8_t data[4096],out[4096];unsigned sent[4]{},received[4]{};const unsigned total=70111;
    for(unsigned step=0;step<3000;++step){bool done=true;
        for(unsigned i=0;i<4;++i){if(sent[i]<total){unsigned n=net::smaller(sizeof(data),total-sent[i]);
            for(unsigned j=0;j<n;++j)data[j]=(uint8_t)((sent[i]+j+i)%251);int nsend=a.send(*a.find(10,clients[i]),0,0,data,n);
            assert(nsend>0||nsend==WSOCK_AGAIN);if(nsend>0)sent[i]+=nsend;}
            int n=b.receive(*b.find(20,accepted[i]),out,sizeof(out),request);assert(n>0||n==WSOCK_AGAIN);
            if(n>0){for(int j=0;j<n;++j)assert(out[j]==(uint8_t)((received[i]+j+i)%251));received[i]+=n;}done&=received[i]==total;
        }r->pump(2);if(done)break;
    }
    for(unsigned i=0;i<4;++i){assert(sent[i]==total&&received[i]==total);assert(a.shutdown(*a.find(10,clients[i]),1)==0);}
    r->pump();for(unsigned i=0;i<4;++i){auto* d=b.find(20,accepted[i]);assert(b.receive(*d,out,4096,request)==0);assert(b.events(*d)&WSOCK_RDHUP);b.close(*d);}
    r->pump();for(unsigned i=0;i<4;++i){auto* d=a.find(10,clients[i]);assert(a.info(*d).state==TcTimeWait);a.close(*d);}
    r->a.service.link_event(false,r->time);a.tick(r->time);r->b.service.link_event(false,r->time);b.tick(r->time);
    assert(b.info(*l).error==WSOCK_NET_DOWN&&(b.events(*l)&WSOCK_ERR));b.close(*l);assert(!b.tcp.fast());
    puts("PASS: complete Ethernet/ARP/TCP path, four concurrent 68 KiB streams, listen/accept, half-close, EOF, TIME_WAIT and link loss");
}
static void refusal(){auto r=std::make_unique<Rig>();auto& a=r->a.sockets;
    auto id=a.create(10,WSOCK_STREAM);auto* d=a.find(10,id);assert(a.connect(*d,0x0a000202,18099)==WSOCK_IN_PROGRESS);
    r->pump();assert(a.info(*d).error==WSOCK_REFUSED&&(a.events(*d)&WSOCK_ERR));
    for(const auto& n:r->b.service.neighbors)assert(!n.until);
    a.close(*d);assert(!a.tcp.fast());
    puts("PASS: unopened TCP port refuses promptly using the frame return path without an ARP cache entry");
}
int main(){udp();streams();refusal();}
