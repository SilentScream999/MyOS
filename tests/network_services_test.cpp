#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include <memory>
#include "src/net/services.h"
#include "src/net/profile.h"
using Frame=std::vector<uint8_t>;
struct Wire {std::vector<Frame> frames;
    static bool send(void* p,const uint8_t* data,unsigned length){((Wire*)p)->frames.emplace_back(data,data+length);return true;}
    void bind(net::Stack& stack,uint8_t last){stack.context=this;stack.send=send;const uint8_t mac[]={0x52,0x54,0,0x12,0x34,last};net::copy(stack.mac,mac,6);}
};
struct Rig {
    net::Stack client,server;net::Services services;Wire a,b;
    Rig(){a.bind(client,1);b.bind(server,2);services.initialize(client,0x98765432);services.link_event(true,0);assert(server.configure(0x0a000202,0xffffff00,0));}
    void input(const Frame& frame,uint64_t clock){client.receive(frame.data(),frame.size(),clock);}
    void reply(uint16_t from,uint16_t to,const Frame& bytes,uint64_t clock,uint32_t destination=0xffffffff){
        const uint8_t all[]={255,255,255,255,255,255};assert(server.udp(server.address,destination,from,to,bytes.data(),bytes.size(),destination==0xffffffff?all:client.mac));input(b.frames.back(),clock);
    }
    void static_ip(){assert(services.configure(0x0a00020f,0xffffff00,0x0a000202));}
    void arp(uint64_t clock){server.receive(a.frames.back().data(),a.frames.back().size(),clock);input(b.frames.back(),clock+1);services.tick(clock+2);}
};
static void option(Frame& packet,unsigned code,uint32_t value){packet.push_back((uint8_t)code);packet.push_back(4);unsigned at=packet.size();packet.resize(at+4);net::put32(packet.data()+at,value);}
static Frame lease(Rig& r,unsigned type,uint32_t seconds=8,uint32_t t1=3,uint32_t t2=6){
    Frame p(240);p[0]=2;p[1]=1;p[2]=6;net::put32(p.data()+4,r.services.xid);net::put32(p.data()+16,0x0a00020f);
    net::copy(p.data()+28,r.client.mac,6);net::put32(p.data()+236,0x63825363);p.insert(p.end(),{53,1,(uint8_t)type});
    option(p,54,0x0a000202);option(p,1,0xffffff00);option(p,3,0x0a000202);option(p,6,0x0a000203);
    option(p,51,seconds);option(p,58,t1);option(p,59,t2);p.push_back(255);return p;
}
static void bound(Rig& r){
    r.services.enable_dhcp(0);r.services.tick(0);assert(r.services.dhcp_state==net::DhcpSelecting);
    auto& discover=r.a.frames.back();assert(discover[42]==1&&discover[42+242]==1);
    auto offer=lease(r,2);r.reply(67,68,offer,100);assert(r.services.dhcp_state==net::DhcpRequesting);
    r.services.tick(100);assert(r.a.frames.back()[42+242]==3);
    r.reply(67,68,lease(r,5),200);assert(r.services.dhcp_state==net::DhcpProbing&&!r.client.address);
    r.services.tick(200);r.services.tick(700);r.services.tick(1200);
    assert(r.services.dhcp_state==net::DhcpBound&&r.client.address==0x0a00020f&&r.services.dns_server==0x0a000203);
}
static void udp_checks(){
    auto r=std::make_unique<Rig>();r->static_ip();
    uint32_t handle=r->services.udp.open(10,0);assert(handle);auto* endpoint=r->services.udp.find(10,handle);assert(endpoint);
    assert(!r->services.udp.open(11,endpoint->port)&&!r->services.udp.open(10,68)&&!r->services.udp.open(10,62000));
    assert(!r->services.udp.close(11,handle));
    assert(r->services.send_udp(10,handle,r->server.address,18080,(const uint8_t*)"hello",5));r->services.tick(0);
    assert(net::get16(r->a.frames.back().data()+12)==0x0806);r->arp(1);
    const auto& sent=r->a.frames.back();assert(sent[23]==17&&net::get16(sent.data()+34)==endpoint->port&&!std::memcmp(sent.data()+42,"hello",5));
    assert(net::finish(net::sum(sent.data()+26,8)+17+13+net::sum(sent.data()+34,13))==0);
    Frame payload={'o','k'};r->reply(18080,endpoint->port,payload,10,r->client.address);
    NetworkDatagram output{};assert(r->services.udp.receive(11,handle,output)==-2);
    assert(r->services.udp.receive(10,handle,output)==1&&output.address==r->server.address&&output.port==18080&&output.length==2);
    for(unsigned i=0;i<5;++i)r->reply(18080,endpoint->port,payload,20+i,r->client.address);
    assert(endpoint->count==4&&r->services.udp.dropped==1);
    r->services.udp.clear_queues();r->reply(18080,endpoint->port,Frame{},30,r->client.address);
    assert(r->services.udp.receive(10,handle,output)==1&&output.length==0);
    r->reply(18080,endpoint->port,payload,31,r->client.address);r->services.udp.clear_queues();
    Frame frame=r->b.frames.back();frame[42]^=1;r->input(frame,32);assert(!endpoint->count);
    // IPv4 permits a zero UDP checksum; a nonzero checksum must be verified.
    frame=r->b.frames.back();net::put16(frame.data()+40,0);r->input(frame,33);assert(endpoint->count==1);r->services.udp.clear_queues();
    frame[39]=0;r->input(frame,34);assert(!endpoint->count);
    for(unsigned i=0;i<frame.size();++i)r->client.receive(frame.data(),i,35);
    r->reply(18080,endpoint->port,Frame(NET_UDP_MAX+1,1),40,r->client.address);assert(!endpoint->count);
    assert(r->services.close_udp(10,handle));uint32_t reused=r->services.udp.open(10,0);assert(reused!=handle&&!r->services.udp.find(10,handle));
    for(unsigned i=1;i<NET_UDP_SLOTS;++i)assert(r->services.udp.open(10,0));assert(!r->services.udp.open(10,0));
    puts("PASS: UDP checksums/lengths, bounded queues, empty/oversized datagrams, endpoint ownership, handle reuse, ARP send and exhaustion");
}
static void dhcp_checks(){
    auto r=std::make_unique<Rig>();bound(*r);assert(r->services.expires==8200&&r->services.renew_at==3200&&r->services.rebind_at==6200);
    r->services.tick(3200);assert(r->services.dhcp_state==net::DhcpRenewing);r->arp(3201);
    auto renew=r->a.frames.back();assert(net::get32(renew.data()+30)==r->server.address&&net::get32(renew.data()+42+12)==r->client.address);
    r->reply(67,68,lease(*r,5,16,8,14),3300,r->client.address);assert(r->services.dhcp_state==net::DhcpBound&&r->services.expires==19300);
    r->services.tick(11300);r->services.tick(17300);assert(r->services.dhcp_state==net::DhcpRebinding);
    assert(net::get32(r->a.frames.back().data()+30)==0xffffffff);
    r->services.tick(19300);assert(!r->client.address&&!r->services.dns_server&&r->services.dhcp_state==net::DhcpSelecting);
    r->services.link_event(false,20000);assert(r->services.dhcp_state==net::DhcpLinkWait);
    uint32_t old=r->services.xid;r->services.link_event(true,21000);assert(r->services.dhcp_state==net::DhcpSelecting&&r->services.xid!=old);
    assert(r->services.configure(0x0a00020f,0xffffff00,0x0a000202));r->services.link_event(false,22000);r->services.link_event(true,23000);assert(r->client.address&&!r->services.automatic);
    r=std::make_unique<Rig>();r->services.enable_dhcp(0);r->services.tick(0);
    Frame offer=lease(*r,2),bad=offer;bad[4]^=1;r->reply(67,68,bad,10);assert(r->services.dhcp_state==net::DhcpSelecting);
    for(unsigned n=0;n<offer.size();++n)assert(!net::dhcp_options(offer.data(),n,r->services.xid,r->client.mac).valid);
    r->reply(67,68,offer,100);r->reply(67,68,lease(*r,6),200);assert(r->services.dhcp_state==net::DhcpBackoff&&!r->client.address);
    r->services.tick(1200);assert(r->services.dhcp_state==net::DhcpSelecting);
    // Conflicting address causes DECLINE and bounded backoff before assignment.
    r->reply(67,68,lease(*r,2),1300);r->reply(67,68,lease(*r,5),1400);
    r->server.address=0x0a00020f;const uint8_t all[]={255,255,255,255,255,255};r->server.arp(1,all,0x0a00020f);r->input(r->b.frames.back(),1500);
    assert(r->services.dhcp_state==net::DhcpBackoff&&!r->client.address);r->services.tick(1500);assert(r->a.frames.back()[42+242]==4);
    r=std::make_unique<Rig>();bound(*r);r->services.tick(3200);r->reply(67,68,lease(*r,5,0xffffffff,0,0),3300,r->client.address);
    assert(r->services.expires==UINT64_MAX);r->services.tick(1000000000);assert(r->services.dhcp_state==net::DhcpBound);
    r=std::make_unique<Rig>();r->services.enable_dhcp(0);for(uint64_t clock:{0ull,1000ull,3000ull,7000ull,15000ull})r->services.tick(clock);
    assert(r->services.dhcp_state==net::DhcpBackoff);r->services.tick(45000);assert(r->services.dhcp_state==net::DhcpSelecting);
    // A wireless server that only returns unicast replies before address assignment.
    r=std::make_unique<Rig>();r->services.wireless=true;r->services.enable_dhcp(0);
    r->services.tick(0);assert(!net::get16(r->a.frames.back().data()+52));
    r->reply(67,68,lease(*r,2),5,0x0a00020f);r->services.tick(5);
    assert(r->services.dhcp_state==net::DhcpRequesting&&!net::get16(r->a.frames.back().data()+52));
    r->reply(67,68,lease(*r,5),10,0x0a00020f);
    for(uint64_t t:{10ull,510ull,1009ull})r->services.tick(t);
    assert(r->services.probes==2&&!r->client.address);
    r->services.tick(1010);assert(r->services.dhcp_state==net::DhcpBound);
    assert(r->services.dhcp_counts.discovers==1&&r->services.dhcp_counts.requests==1);
    r=std::make_unique<Rig>();r->services.wireless=true;r->services.enable_dhcp(0);
    for(uint64_t clock:{0ull,1000ull,3000ull,7000ull,15000ull})r->services.tick(clock);
    assert(r->services.dhcp_state==net::DhcpBackoff&&r->services.dhcp_next==20000);
    r->services.tick(20000);assert(!net::get16(r->a.frames.back().data()+52));
    r->services.tick(21000);assert(net::get16(r->a.frames.back().data()+52)==0x8000);
    r->reply(67,68,lease(*r,2),21100,0x0a00020f);r->services.tick(21100);
    assert(r->services.dhcp_state==net::DhcpRequesting&&net::get16(r->a.frames.back().data()+52)==0x8000);
    r->reply(67,68,lease(*r,5),21200,0x0a00020f);
    for(uint64_t clock:{21200ull,21700ull,22200ull})r->services.tick(clock);
    assert(r->services.dhcp_state==net::DhcpBound&&r->client.address==0x0a00020f);
    assert(r->services.dhcp_counts.replies==2&&r->services.dhcp_counts.offers==1&&r->services.dhcp_counts.acks==1);
    puts("PASS: DHCP DORA/probes, renew/rebind/expiry, NAK, conflict DECLINE, retry backoff, infinite lease, link loss and static override");
}
static Frame dns_packet(Rig& r,const char* name,unsigned records=1,uint16_t flags=0x8180){
    uint8_t bytes[512];unsigned n=net::dns_query(bytes,r.services.dns_id,name);Frame result(bytes,bytes+n);net::put16(result.data()+2,flags);net::put16(result.data()+6,records);return result;
}
static void add_a(Frame& p,uint16_t pointer,uint32_t address,uint32_t ttl){
    unsigned at=p.size();p.resize(at+16);net::put16(p.data()+at,0xc000|pointer);net::put16(p.data()+at+2,1);net::put16(p.data()+at+4,1);
    net::put32(p.data()+at+6,ttl);net::put16(p.data()+at+10,4);net::put32(p.data()+at+12,address);
}
static void dns_start(Rig& r,const char* name,uint64_t clock){NetworkRequest request{};request.length=std::strlen(name);std::memcpy(request.data,name,request.length);assert(r.services.resolve(request,clock));}
static void dns_checks(){
    auto r=std::make_unique<Rig>();r->static_ip();assert(r->services.set_dns(r->server.address));
    dns_start(*r,"Example.TEST.",0);assert(r->client.state==net::DnsWait);r->services.tick(0);r->arp(1);
    Frame answer=dns_packet(*r,"example.test");add_a(answer,12,0x0a000202,2);
    Frame wrong=answer;wrong[0]^=1;r->reply(53,r->services.dns_port,wrong,10,r->client.address);assert(r->client.state==net::DnsWait);
    r->reply(54,r->services.dns_port,answer,11,r->client.address);assert(r->client.state==net::DnsWait);
    r->reply(53,r->services.dns_port,answer,12,r->client.address);assert(r->client.state==net::Done&&net::get32(r->client.response)==0x0a000202);
    r->client.cancel();unsigned queries=r->services.dns_queries;dns_start(*r,"EXAMPLE.test",1000);assert(r->client.state==net::Done&&r->services.dns_hits==1&&r->services.dns_queries==queries);
    r->client.cancel();dns_start(*r,"example.test",3000);assert(r->client.state==net::DnsWait);
    auto truncated=dns_packet(*r,"example.test",1,0x8380);r->reply(53,r->services.dns_port,truncated,3001,r->client.address);assert(r->client.error==net::DnsNeedsTcp);
    r->client.cancel();dns_start(*r,"missing.test",4000);auto missing=dns_packet(*r,"missing.test",0,0x8183);r->reply(53,r->services.dns_port,missing,4010,r->client.address);assert(r->client.error==net::DnsNoAnswer);
    r->client.cancel();dns_start(*r,"alias.test",5000);auto cname=dns_packet(*r,"alias.test",2);
    unsigned at=cname.size();cname.resize(at+12);net::put16(cname.data()+at,0xc00c);net::put16(cname.data()+at+2,5);net::put16(cname.data()+at+4,1);net::put32(cname.data()+at+6,1);
    uint8_t encoded[512];unsigned bytes=net::dns_query(encoded,0,"target.test")-16;net::put16(cname.data()+at+10,bytes);
    unsigned target=cname.size();cname.insert(cname.end(),encoded+12,encoded+12+bytes);add_a(cname,(uint16_t)target,0x0a000202,20);
    r->reply(53,r->services.dns_port,cname,5010,r->client.address);assert(r->client.state==net::Done&&r->services.cache[(r->services.next_cache-1)%8].until==6010);
    r->client.cancel();dns_start(*r,"another.test",7000);auto alias=dns_packet(*r,"another.test",1);
    at=alias.size();alias.resize(at+12);net::put16(alias.data()+at,0xc00c);net::put16(alias.data()+at+2,5);net::put16(alias.data()+at+4,1);net::put32(alias.data()+at+6,60);net::put16(alias.data()+at+10,bytes);alias.insert(alias.end(),encoded+12,encoded+12+bytes);
    r->reply(53,r->services.dns_port,alias,7010,r->client.address);assert(r->client.state==net::DnsWait&&net::dns_equal(r->services.dns_current,"target.test"));
    auto target_answer=dns_packet(*r,"target.test");add_a(target_answer,12,0x0a000202,30);r->reply(53,r->services.dns_port,target_answer,7020,r->client.address);assert(r->client.state==net::Done);
    for(unsigned n=0;n<cname.size();++n)(void)net::dns_answer(cname.data(),n,r->services.dns_id,"alias.test");
    for(unsigned i=0;i<cname.size();++i){auto corrupt=cname;corrupt[i]^=0xff;(void)net::dns_answer(corrupt.data(),corrupt.size(),net::get16(corrupt.data()),"alias.test");}
    auto loop=dns_packet(*r,"loop.test");at=loop.size();loop.resize(at+16);net::put16(loop.data()+at,0xc000|at);assert(net::dns_answer(loop.data(),loop.size(),r->services.dns_id,"loop.test").result==net::DnsIgnore);
    r->client.cancel();dns_start(*r,"timeout.test",9000);r->services.tick(10000);r->services.tick(11000);r->services.tick(12000);assert(r->client.error==net::Timeout);
    r->client.cancel();assert(r->services.configure(0x0a000210,0xffffff00,0x0a000202));for(const auto& item:r->services.cache)assert(!item.until);
    char canonical[254];assert(!net::dns_canonical("bad..test",9,canonical)&&!net::dns_canonical("bad/test",8,canonical));
    puts("PASS: DNS matching/checksums, case folding, TTL cache/expiry, compressed CNAMEs/follow-ups, NXDOMAIN, truncation, malformed names and timeout");
}
static void profile_checks(){
    static_assert(sizeof(NetworkProfile)==28);char bytes[192];auto p=net::default_profile();NetworkProfile result{};
    assert(net::valid_profile(p));unsigned n=net::format_profile(p,bytes,sizeof(bytes));assert(n&&net::parse_profile(bytes,n,result)&&net::same_profile(p,result));
    p={NET_PROFILE_VERSION,0,0x0a00022c,0xffffff00,0x0a000202,0x0a000203,0};
    n=net::format_profile(p,bytes,sizeof(bytes));assert(n&&net::parse_profile(bytes,n,result)&&net::same_profile(p,result));
    for(unsigned i=0;i<n;++i){auto previous=result;assert(!net::parse_profile(bytes,i,result)&&net::same_profile(previous,result));}
    char ip[16];uint32_t address;for(uint32_t value:{0u,0xffffffffu,0x0a00020fu,0x01020304u}){net::format_ip(value,ip);assert(net::parse_ip(ip,address)&&address==value);}
    for(const char* bad:{"","1.2.3","1.2.3.4.","256.1.2.3","1..2.3","1.2.3.4junk","-1.2.3.4"," 1.2.3.4"})assert(!net::parse_ip(bad,address));
    for(const char* bad:{"WYZARNET2\nmode=dhcp\naddress=0.0.0.0\nmask=0.0.0.0\ngateway=0.0.0.0\ndns=0.0.0.0\n",
        "WYZARNET1\nmode=static\naddress=10.0.2.15\nmask=255.0.255.0\ngateway=10.0.2.2\ndns=10.0.2.3\n"})assert(!net::parse_profile(bad,strlen(bad),result));
    bytes[n]='x';assert(!net::parse_profile(bytes,n+1,result));bytes[0]=0;assert(!net::parse_profile(bytes,n,result));
    p.flags=NET_PROFILE_SAVED;assert(!net::valid_profile(p));p.flags=0;p.gateway=0x0a000302;assert(!net::valid_profile(p));
    p.gateway=0;p.dns_server=0;assert(net::valid_profile(p));p.automatic=1;assert(net::valid_profile(p));
    p.version=99;assert(!net::valid_profile(p));
    puts("PASS: saved profile round trips, strict/truncated input, atomic parsing, IPv4 validation and optional gateway/DNS");
}
int main(){udp_checks();dhcp_checks();dns_checks();profile_checks();}
