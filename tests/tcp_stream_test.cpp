#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>
#include <deque>
#include "src/net/tcp.h"
struct Packet {uint32_t source,destination;std::vector<uint8_t> data;};
struct Wire {
    std::deque<Packet> packets;
    static bool send(void* p,uint32_t source,uint32_t destination,uint16_t from,uint16_t to,uint32_t seq,uint32_t ack,uint8_t flags,uint16_t window,uint16_t mss,const uint8_t* data,unsigned length){
        unsigned header=mss?24:20;Packet packet{source,destination,std::vector<uint8_t>(header+length)};auto* out=packet.data.data();
        net::put16(out,from);net::put16(out+2,to);net::put32(out+4,seq);net::put32(out+8,ack);out[12]=(uint8_t)((header/4)<<4);out[13]=flags;net::put16(out+14,window);
        if(mss){out[20]=2;out[21]=4;net::put16(out+22,mss);}if(length)std::memcpy(out+header,data,length);
        ((Wire*)p)->packets.push_back(std::move(packet));return true;
    }
};
struct Rig {
    net::TcpEngine a,b;Wire ab,ba;uint32_t client=0,server=0,listener=0;uint64_t clock=0;
    Rig(){a.send=b.send=Wire::send;a.context=&ab;b.context=&ba;a.rng=0x44556677;b.rng=0x13572468;
        auto id=b.listen(2,0x0a000202,8080,4);assert(id>0);listener=(uint32_t)id;}
    void deliver(Wire& wire,net::TcpEngine& target){unsigned budget=0;while(!wire.packets.empty()){
        assert(++budget<1000);auto p=std::move(wire.packets.front());wire.packets.pop_front();target.receive(p.source,p.destination,p.data.data(),p.data.size(),clock);
    }}
    void pump(unsigned rounds=16){for(unsigned i=0;i<rounds;++i){a.tick(clock);b.tick(clock);deliver(ab,b);deliver(ba,a);}}
    void connect(bool wrap=false){auto id=a.connect(1,0x0a00020f,40000,0x0a000202,8080);assert(id>0);client=(uint32_t)id;
        if(wrap){auto& s=a.find(client)->s;s.iss=s.una=s.nxt=0xfffffff0;s.tx_end=s.data_acked=s.iss+1;}
        pump();assert(a.find(client)->s.state==TcEstablished);auto accepted=b.accept(listener);assert(accepted>0);server=(uint32_t)accepted;
        assert((a.events(client)&WSOCK_OUT)&&(b.events(server)&WSOCK_OUT));
    }
};
static void streams(){auto r=std::make_unique<Rig>();r->connect(true);
    const unsigned total=131117;unsigned sent=0,received=0;uint8_t bytes[4096];
    for(unsigned step=0;received<total&&step<10000;++step){
        if(sent<total){unsigned n=std::min(4096u,total-sent);for(unsigned i=0;i<n;++i)bytes[i]=(uint8_t)((sent+i)%251);
            int count=r->a.send_bytes(r->client,bytes,n);assert(count>0||count==WSOCK_AGAIN);if(count>0)sent+=count;}
        r->clock+=10;r->pump(2);int n=r->b.receive_bytes(r->server,bytes,sizeof(bytes));
        if(n>0){for(int i=0;i<n;++i)assert(bytes[i]==(uint8_t)((received+i)%251));received+=(unsigned)n;}else assert(n==WSOCK_AGAIN);
    }assert(sent==total&&received==total);r->pump();assert(!r->a.fast()&&!r->b.fast());
    assert(r->a.shutdown(r->client,1)==0);r->pump();assert(r->b.find(r->server)->s.state==TcCloseWait);
    assert(r->b.receive_bytes(r->server,bytes,sizeof(bytes))==0);
    // An application still reading after write shutdown owns the connection;
    // the orphan FIN_WAIT2 linger deadline must not terminate its live stream.
    r->clock+=120000;r->a.tick(r->clock);r->b.tick(r->clock);assert(r->a.find(r->client)->s.state==TcFinWait2);
    assert(r->b.send_bytes(r->server,(const uint8_t*)"tail",4)==4);assert(r->b.shutdown(r->server,1)==0);r->pump();
    assert(r->a.receive_bytes(r->client,bytes,sizeof(bytes))==4&&!std::memcmp(bytes,"tail",4));assert(r->a.receive_bytes(r->client,bytes,sizeof(bytes))==0);
    r->pump();assert(r->a.find(r->client)->s.state==TcTimeWait&&r->b.find(r->server)->s.state==TcClosed);
    r->a.close(r->client);assert(!r->a.find(r->client)&&r->a.port_used(40000));r->a.tick(r->clock+net::TcpEngine::time_wait_ms+1);assert(!r->a.port_used(40000));
    puts("PASS: 128 KiB stream across sequence wrap, partial I/O, half-close, tail data, FIN, TIME_WAIT and idle readiness");
}
static void losses(){auto r=std::make_unique<Rig>();r->connect();uint8_t data[8192];for(unsigned i=0;i<sizeof(data);++i)data[i]=(uint8_t)i;
    assert(r->a.send_bytes(r->client,data,sizeof(data))==sizeof(data));r->a.tick(10);
    assert(r->ab.packets.size()>=4);r->ab.packets.pop_front(); // Lose the first segment; later data is retained out of order.
    r->clock=10;r->deliver(r->ab,r->b);r->b.tick(10);r->deliver(r->ba,r->a);
    // Each out-of-order segment immediately produces a duplicate ACK.
    assert(r->a.find(r->client)->s.retransmissions>=1);r->clock=30;r->pump();
    uint8_t out[8192];int n=r->b.receive_bytes(r->server,out,sizeof(out));assert(n==(int)sizeof(data)&&!std::memcmp(out,data,sizeof(data)));
    r=std::make_unique<Rig>();r->connect();r->a.find(r->client)->s.cwnd=r->a.find(r->client)->s.mss;
    assert(r->a.send_bytes(r->client,(const uint8_t*)"lost",4)==4);r->a.tick(10);r->ab.packets.clear();
    r->clock=1010;r->pump();assert(r->a.find(r->client)->s.retransmissions==1&&r->a.find(r->client)->s.rto==2000);
    assert(r->b.receive_bytes(r->server,out,8)==4&&!std::memcmp(out,"lost",4));
    puts("PASS: out-of-order reassembly, duplicate ACK fast recovery, dropped-segment RTO/backoff and Karn sampling");
}
static void windows(){auto r=std::make_unique<Rig>();r->connect();std::vector<uint8_t> fill(net::TcpEngine::capacity,0x5a);assert(r->a.send_bytes(r->client,fill.data(),fill.size())==(int)fill.size());
    for(unsigned i=0;i<30;++i){r->clock+=10;r->pump(2);}assert(r->b.readable(*r->b.find(r->server))==fill.size());assert(!r->a.find(r->client)->s.peer_window);
    assert(r->a.send_bytes(r->client,(const uint8_t*)"Z",1)==1);r->clock=2000;r->pump();assert(r->b.readable(*r->b.find(r->server))==fill.size());
    uint8_t output[4096];assert(r->b.receive_bytes(r->server,output,sizeof(output))==sizeof(output));r->pump();
    unsigned count=4096;for(unsigned i=0;i<10;++i){r->pump();int n=r->b.receive_bytes(r->server,output,sizeof(output));if(n>0){for(int j=0;j<n;++j)assert(output[j]==0x5a);count+=n;}if(count==fill.size())break;}
    r->pump();assert(r->b.receive_bytes(r->server,output,1)==1&&output[0]=='Z');
    puts("PASS: full receive window, zero-window probes, reopening after reads and buffered sends");
}
static void lifecycle(){auto r=std::make_unique<Rig>();r->connect();auto* c=r->a.find(r->client);Wire forged;
    Wire::send(&forged,c->s.remote,c->s.local,c->s.remote_port,c->s.local_port,c->s.rcv_nxt+1,c->s.nxt,4,1000,0,nullptr,0);
    auto packet=forged.packets.front();r->a.receive(packet.source,packet.destination,packet.data.data(),packet.data.size(),10);assert(c->s.state==TcEstablished&&c->s.ack_pending);
    net::put32(packet.data.data()+4,c->s.rcv_nxt);r->a.receive(packet.source,packet.destination,packet.data.data(),packet.data.size(),11);assert(c->s.error==WSOCK_CONN_RESET);
    r=std::make_unique<Rig>();std::vector<uint32_t> clients;
    for(unsigned i=0;i<4;++i){auto id=r->a.connect(1,0x0a00020f,40000+i,0x0a000202,8080);assert(id>0);clients.push_back(id);}r->pump();
    for(auto id:clients){assert(r->a.find(id)->s.state==TcEstablished);assert(r->b.accept(r->listener)>0);}assert(r->b.accept(r->listener)==WSOCK_AGAIN);
    r->a.network_changed(WSOCK_NET_DOWN);for(auto id:clients)assert(r->a.events(id)&WSOCK_ERR);
    r=std::make_unique<Rig>();auto id=r->a.connect(1,0x0a00020f,40000,0x0a000202,8080);r->a.tick(0);r->deliver(r->ab,r->b);assert(r->b.children(r->listener)==1);r->b.tick(30000);assert(r->b.children(r->listener)==0);
    r->a.tick(30000);assert(r->a.find(id)->s.error==WSOCK_TIMEOUT);
    // A zero-window persist timer started at clock zero must not underflow.
    r=std::make_unique<Rig>();r->connect();c=r->a.find(r->client);c->s.peer_window=0;c->s.zero_since=0;
    assert(r->a.send_bytes(r->client,(const uint8_t*)"z",1)==1);r->a.tick(0);assert(!c->s.error);
    r->a.tick(300002);assert(c->s.error==WSOCK_TIMEOUT);
    // Lose SYN/ACK; the repeated SYN must not create a second child or an
    // ambiguous RTT sample when the listener retransmits its SYN/ACK.
    r=std::make_unique<Rig>();id=r->a.connect(1,0x0a00020f,40000,0x0a000202,8080);
    r->a.tick(0);r->deliver(r->ab,r->b);r->ba.packets.clear();r->clock=1000;r->a.tick(1000);r->deliver(r->ab,r->b);
    assert(r->b.children(r->listener)==1);for(const auto& child:r->b.connections)if(child.s.parent==r->listener)assert(child.s.syn_retried&&!child.s.rtt_valid);
    r->pump();assert(r->a.find(id)->s.state==TcEstablished&&r->b.accept(r->listener)>0);
    puts("PASS: exact-sequence RST validation, concurrent connects/accept, network failure, half-open and connection timeouts");
}
static void stress(){
    for(unsigned seed=1;seed<=12;++seed){auto r=std::make_unique<Rig>();r->a.rng=seed*719;r->b.rng=seed*1777;r->connect();
        uint32_t random=seed;auto next=[&](){random^=random<<13;random^=random>>17;random^=random<<5;return random;};
        const unsigned total=131117;unsigned sent=0,received=0;uint8_t input[4096],output[733];
        for(unsigned step=0;step<30000&&received<total;++step){
            while(sent<total){unsigned n=net::smaller(sizeof(input),total-sent);for(unsigned j=0;j<n;++j)input[j]=(uint8_t)((sent+j)%251);
                int count=r->a.send_bytes(r->client,input,n);if(count==WSOCK_AGAIN)break;assert(count>0);sent+=count;}
            r->clock+=10;r->a.tick(r->clock);r->b.tick(r->clock);
            if(r->ab.packets.size()>1&&next()%3==0)std::swap(r->ab.packets.front(),r->ab.packets.back());
            if(!r->ab.packets.empty()&&next()%11==0)r->ab.packets.pop_front();
            r->deliver(r->ab,r->b);r->deliver(r->ba,r->a);
            if(next()%4){int n=r->b.receive_bytes(r->server,output,sizeof(output));assert(n>0||n==WSOCK_AGAIN);
                if(n>0){for(int j=0;j<n;++j)assert(output[j]==(uint8_t)((received+j)%251));received+=n;}}
        }assert(sent==total&&received==total);
    }puts("PASS: twelve randomized stream schedules with ring backpressure, small reads, loss and reordering");
}
int main(){streams();losses();windows();lifecycle();stress();}
