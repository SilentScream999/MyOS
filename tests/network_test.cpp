#include <cassert>
#include <cstdio>
#include <vector>
#include <cstring>
#include "src/net/stack.h"
using Frame=std::vector<uint8_t>;
struct Wire {
    std::vector<Frame> frames;
    static bool send(void* context,const uint8_t* p,unsigned n){((Wire*)context)->frames.emplace_back(p,p+n);return true;}
    void bind(net::Stack& s,unsigned last){s.context=this;s.send=send;uint8_t mac[]={0x52,0x54,0,0x12,0x34,(uint8_t)last};net::copy(s.mac,mac,6);}
};
static void input(net::Stack& stack,const Frame& frame,uint64_t time=100){stack.receive(frame.data(),frame.size(),time);}
static void setup(net::Stack& client,Wire& a,net::Stack& server,Wire& b){
    a.bind(client,1);b.bind(server,2);
    assert(client.configure(0x0a00020f,0xffffff00,0x0a000202));
    assert(server.configure(0x0a000202,0xffffff00,0));
}
static void resolve(net::Stack& client,Wire& a,net::Stack& server,Wire& b){
    input(server,a.frames.back(),110);input(client,b.frames.back(),120);
}
static void connect(net::Stack& client,Wire& a,net::Stack& server,Wire& b){
    NetworkRequest r{};r.destination=server.address;r.port=8080;r.length=5;std::memcpy(r.data,"hello",5);
    assert(client.start(NET_TCP,r,100));resolve(client,a,server,b);assert(client.state==net::SynSent);
    server.peer=client.address;net::copy(server.peer_mac,client.mac,6);server.source_port=8080;server.port=client.source_port;
    server.sequence=50000;server.ack=client.sequence+1;
    assert(server.tcp(0x12,server.sequence));input(client,b.frames.back(),130);assert(client.state==net::DataWait);
    assert(a.frames.back().size()==59&&!std::memcmp(a.frames.back().data()+54,"hello",5));
    ++server.sequence;server.ack=client.expected_ack;
}
int main(){
    assert(sizeof(NetworkInfo)==72&&sizeof(NetworkRequest)==280);
    net::Stack client,server;Wire a,b;setup(client,a,server,b);
    assert(!client.configure(0x0a000200,0xffffff00,0));assert(!client.configure(0x0a00020f,0xff00ff00,0));
    assert(!client.configure(0x0a00020f,0xffffff00,0x0a000302));
    NetworkRequest req{};req.destination=server.address;
    assert(client.start(NET_PING,req,100));assert(!client.start(NET_PING,req,101));
    resolve(client,a,server,b);assert(client.state==net::PingWait);
    input(server,a.frames.back(),140);input(client,b.frames.back(),160);assert(client.state==net::Done&&client.elapsed==60);
    puts("PASS: IPv4 configuration validation, ARP resolution and ICMP echo round trip");
    client.cancel();req.destination=0x0a000263;assert(client.start(NET_PING,req,1000));
    for(uint64_t t=1600;t<5000;t+=600)client.tick(t);assert(client.state==net::Failed&&client.error==net::Unreachable);
    client.cancel();connect(client,a,server,b);
    server.tcp(0x18,server.sequence+5,"later",5);input(client,b.frames.back());assert(!client.received);
    server.tcp(0x18,server.sequence,"world",5);Frame data=b.frames.back();input(client,data,150);
    input(client,data,151);assert(client.received==5&&!std::memcmp(client.response,"world",5));
    server.sequence+=5;server.tcp(0x11,server.sequence);input(client,b.frames.back(),160);assert(client.state==net::Closing);
    ++server.sequence;server.ack=client.expected_ack;server.tcp(0x10,server.sequence);input(client,b.frames.back(),170);
    assert(client.state==net::Done&&client.received==5);
    puts("PASS: TCP handshake, request bytes, reordered/duplicate data, bounded response and FIN close");
    client.cancel();connect(client,a,server,b);
    Frame valid=b.frames.back();
    for(unsigned n=0;n<valid.size();++n)client.receive(valid.data(),n,200);
    for(unsigned byte=0;byte<valid.size();++byte){auto corrupt=valid;corrupt[byte]^=0x80;input(client,corrupt,201);}
    client.cancel();connect(client,a,server,b);
    server.tcp(0x14,server.sequence);input(client,b.frames.back(),200);assert(client.error==net::Reset);
    client.cancel();connect(client,a,server,b);
    unsigned before=a.frames.size();client.tick(730);assert(a.frames.size()==before+1);client.tick(9000);assert(client.error==net::Timeout);
    puts("PASS: malformed/truncated packets, connection reset, retransmission and total timeout");
    client.cancel();connect(client,a,server,b);
    char payload[1460];std::memset(payload,'A',sizeof(payload));
    for(unsigned i=0;i<3;++i){unsigned length=i==2?1177:1460;server.tcp(0x18,server.sequence,payload,length);input(client,b.frames.back(),200+i);server.sequence+=length;}
    assert(client.state==net::Failed&&client.error==net::TooLarge&&client.received==2920);
    client.cancel();assert(client.state==net::Idle&&!client.received);
    puts("PASS: response capacity enforcement and cancellation");
}
