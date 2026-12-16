#include <cassert>
#include <cstring>
#include <cstdio>
#include "src/net/wifi_session.h"
#include "user/wifi/passphrase.h"
using namespace net::wifi;
static NetworkWifiEapol message(unsigned info){
    NetworkWifiEapol p{};p.version=1;p.generation=9;p.length=99;p.data[0]=2;p.data[1]=3;p.data[3]=95;p.data[4]=2;p.data[5]=info>>8;p.data[6]=info;
    if(info==0x010a){const uint8_t rsn[22]={48,20,1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,2,0,0};p.length=121;p.data[3]=117;p.data[98]=22;memcpy(p.data+99,rsn,22);}
    return p;
}
static void session_tests(){
    Session s;s.begin(7,9);s.state=NET_WIFI_SESSION_RUNNING;
    auto m1=message(0x008a);m1.data[8]=16;
    assert(s.push_rx(m1.data,m1.length)==1);
    NetworkWifiEapol out{};out.version=1;out.generation=9;
    assert(s.pop_rx(8,out)==-2&&s.count==1);out.generation=8;assert(s.pop_rx(7,out)==-6&&s.count==1);out.generation=9;
    assert(s.pop_rx(7,out)==1&&out.length==99&&!memcmp(out.data,m1.data,99));assert(s.pop_rx(7,out)==0&&!out.length);
    auto m2=message(0x010a),m4=message(0x030a);
    assert(s.push_tx(7,m4)==-1&&s.push_tx(8,m2)==-2);m2.generation=8;assert(s.push_tx(7,m2)==-6);m2.generation=9;
    m2.data[100]^=1;assert(s.push_tx(7,m2)==-1);m2.data[100]^=1;
    assert(s.push_tx(7,m2)==0&&s.push_tx(7,m2)==-2&&s.done(7)==-2);
    private_clear(&s.tx,sizeof(s.tx));assert(s.push_tx(7,m2)==-2);++s.acked;
    assert(s.push_tx(7,m4)==0&&s.done(7)==-2);private_clear(&s.tx,sizeof(s.tx));++s.acked;
    assert(s.done(8)==-2&&s.done(7)==0&&s.confirmed&&s.push_tx(7,m4)==-3);
    s.finish(true,0);assert(s.state==NET_WIFI_SESSION_FINISHED&&!s.tx.bytes&&!s.count);for(auto b:s.local_address)assert(!b);
    s.begin(7,10);for(unsigned i=0;i<8;++i)assert(s.push_rx(m1.data,99)==1);assert(s.push_rx(m1.data,99)==-1);
    auto bad=m1;bad.data[4]=1;assert(s.push_rx(bad.data,99)==0);assert(s.push_rx(m1.data,98)==0);
    s.finish(false,4);for(auto& p:s.rx)for(auto b:p.data)assert(!b);
    s.begin(7,9);s.persistent=true;s.state=NET_WIFI_SESSION_NETWORKING;
    auto group=message(0x1382);group.data[8]=16;
    assert(s.push_rx(group.data,group.length)==1&&s.pop_rx(8,out)==-2);
    out.generation=9;assert(s.pop_rx(7,out)==1&&out.length==99);
    s.begin(7,9);assert(!s.persistent&&s.push_rx(group.data,group.length)==0);
    puts("PASS: private EAPOL owner/generation queues, bounded RX/TX, exact M2/M4 allowlist, TX completion/install confirmation and clearing");
}
static void password_tests(){
    native_wifi::Passphrase p;char mask[64];for(unsigned i=0;i<63;++i)assert(p.key('a'+i%20,0));assert(!p.key('x',0));
    p.mask(mask);for(unsigned i=0;i<63;++i)assert(mask[i]=='*');assert(!mask[63]);
    assert(!p.key('c',1)&&!p.key('x',1)&&!p.key('v',1)&&!p.key('q',4)&&p.length()==63);
    assert(p.key('a',1)&&p.key('Z',0)&&p.length()==1&&p.bytes()[0]=='Z');for(unsigned i=1;i<64;++i)assert(!p.bytes()[i]);
    assert(p.key(' ',0)&&p.key('Q',0)&&p.key(0x1100,0)&&p.key(0x1102,0)&&p.length()==2&&p.bytes()[0]==' ');
    assert(p.key(0x1101,0)&&p.key(8,0)&&p.length()==1);p.clear();for(unsigned i=0;i<64;++i)assert(!p.bytes()[i]);
    puts("PASS: bounded masked passphrase editing, selection/navigation, no clipboard export, deleted-tail and exit clearing");
}
int main(){session_tests();password_tests();}
