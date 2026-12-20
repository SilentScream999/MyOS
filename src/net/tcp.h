#ifndef WYZAR_TCP_H
#define WYZAR_TCP_H
#include "stack.h"
#include "../core/socket_abi.h"
namespace net {
inline bool seq_before(uint32_t a,uint32_t b){return (int32_t)(a-b)<0;}
inline bool seq_after(uint32_t a,uint32_t b){return seq_before(b,a);}
inline uint32_t smaller(uint32_t a,uint32_t b){return a<b?a:b;}
inline uint32_t larger(uint32_t a,uint32_t b){return a>b?a:b;}
struct TcpEngine {
    static constexpr unsigned count=16,capacity=16384,mss_limit=1200;
    static constexpr uint64_t time_wait_ms=240000;
    struct Data {
        uint32_t id=0,owner=0,parent=0,local=0,remote=0;
        uint16_t local_port=0,remote_port=0,mss=536;
        NativeTcpState state=TcIdle;int error=0;
        bool detached=false,read_shut=false,write_shut=false,fin_sent=false,fin_received=false,fin_pending=false,ack_pending=false;
        bool rtt_valid=false,recovery=false,syn_retried=false;
        uint32_t iss=0,irs=0,una=0,nxt=0,data_acked=0,tx_end=0,rcv_nxt=0,rx_read=0,fin_seq=0,our_fin=0;
        uint32_t peer_window=0,window_seq=0,window_ack=0,cwnd=1072,ssthresh=65535,dupacks=0,recover=0;
        uint32_t rto=1000,srtt=0,rttvar=0,rtt_end=0,retries=0,retransmissions=0,backlog=0;
        uint64_t created=0,last_progress=0,rtx_due=0,rtt_started=0,linger_until=0,persist_due=0,zero_since=0;
        uint64_t sent_bytes=0,received_bytes=0;
        uint8_t last_byte=0;
    };
    struct Connection {Data s;uint8_t tx[capacity]{},rx[capacity]{},seen[capacity/8]{};} connections[count];
    struct TimeWait {uint32_t local=0,remote=0,seq=0,ack=0;uint16_t from=0,to=0;uint64_t until=0;} tombstones[64];
    bool (*send)(void*,uint32_t,uint32_t,uint16_t,uint16_t,uint32_t,uint32_t,uint8_t,uint16_t,uint16_t,const uint8_t*,unsigned)=nullptr;
    void* context=nullptr;uint64_t now=0;uint32_t generation=0,rng=1;unsigned cursor=0,reset_budget=4;uint64_t reset_at=0;
    uint8_t scratch[mss_limit]{};
    uint32_t random(){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng?rng:(rng=0xa3519f2d);}
    Connection* find(uint32_t id){if(!id)return nullptr;auto& c=connections[id&15];return c.s.id==id?&c:nullptr;}
    const Connection* find(uint32_t id)const{if(!id)return nullptr;const auto& c=connections[id&15];return c.s.id==id?&c:nullptr;}
    Connection* allocate(uint32_t owner){
        for(unsigned i=0;i<count;++i)if(!connections[i].s.id){auto& c=connections[i];c.s={};
            for(unsigned j=0;j<sizeof(c.seen);++j)c.seen[j]=0;
            if(++generation>0x07ffffff)generation=1;c.s.id=(generation<<4)|i;c.s.owner=owner;c.s.created=c.s.last_progress=now;return &c;
        }return nullptr;
    }
    bool port_used(uint16_t port)const{
        for(const auto& c:connections)if(c.s.id&&c.s.local_port==port&&c.s.state!=TcError&&c.s.state!=TcClosed)return true;
        for(const auto& t:tombstones)if(t.until>now&&t.from==port)return true;return false;
    }
    unsigned readable(const Connection& c)const{
        uint32_t end=c.s.fin_received?c.s.fin_seq:c.s.rcv_nxt;return end-c.s.rx_read;
    }
    unsigned writable(const Connection& c)const{return capacity-(c.s.tx_end-c.s.data_acked);}
    uint16_t window(const Connection& c)const{
        if(c.s.fin_received)return 0;return (uint16_t)(capacity-(c.s.rcv_nxt-c.s.rx_read));
    }
    bool mark(const Connection& c,uint32_t seq)const{unsigned at=seq&(capacity-1);return (c.seen[at/8]>>(at%8))&1;}
    void mark(Connection& c,uint32_t seq,bool value){unsigned at=seq&(capacity-1);if(value)c.seen[at/8]|=(uint8_t)(1u<<(at%8));else c.seen[at/8]&=(uint8_t)~(1u<<(at%8));}
    void clear_read_marks(Connection& c,uint32_t seq,unsigned length){
        // Preserve partial boundary bytes, then clear eight consumed marks
        // per store. Sequence and ring wrap use the same mask as mark().
        while(length&&(seq&7)){mark(c,seq++,false);--length;}
        while(length>=8){c.seen[(seq&(capacity-1))/8]=0;seq+=8;length-=8;}
        while(length){mark(c,seq++,false);--length;}
    }
    bool transmit(Connection& c,uint32_t seq,uint8_t flags,const uint8_t* data=nullptr,unsigned length=0){
        auto& s=c.s;
        bool ok=send&&send(context,s.local,s.remote,s.local_port,s.remote_port,seq,s.rcv_nxt,flags,window(c),flags&2?mss_limit:0,data,length);
        if(ok&&(flags&16))s.ack_pending=false;return ok;
    }
    void error(Connection& c,int code){c.s.error=code;c.s.state=TcError;c.s.rtx_due=0;if(c.s.detached||c.s.parent)c.s.id=0;}
    void set_peer(Connection& c,uint32_t sequence,uint16_t mss,uint16_t peer_window){
        auto& s=c.s;s.irs=sequence;s.rcv_nxt=s.rx_read=sequence+1;s.peer_window=peer_window;s.window_seq=sequence;
        s.mss=(uint16_t)(mss?smaller(mss,mss_limit):536);s.cwnd=smaller(4*s.mss,larger(2*s.mss,4380));
    }
    void setup(Connection& c,uint32_t local,uint16_t from,uint32_t remote,uint16_t to){
        auto& s=c.s;s.local=local;s.local_port=from;s.remote=remote;s.remote_port=to;s.iss=random();s.una=s.nxt=s.iss;
        s.data_acked=s.tx_end=s.iss+1;s.persist_due=now+1000;
    }
    int64_t connect(uint32_t owner,uint32_t local,uint16_t from,uint32_t remote,uint16_t to){
        if(!unicast(local)||!unicast(remote)||remote==local||!from||!to)return WSOCK_INVALID;
        auto* c=allocate(owner);if(!c)return WSOCK_FULL;setup(*c,local,from,remote,to);c->s.state=TcSynSent;return c->s.id;
    }
    int64_t listen(uint32_t owner,uint32_t local,uint16_t port,unsigned backlog){
        if(!unicast(local)||!port||!backlog||backlog>4)return WSOCK_INVALID;
        auto* c=allocate(owner);if(!c)return WSOCK_FULL;c->s.local=local;c->s.local_port=port;c->s.state=TcListen;c->s.backlog=backlog;return c->s.id;
    }
    unsigned children(uint32_t parent)const{unsigned n=0;for(const auto& c:connections)n+=c.s.id&&c.s.parent==parent;return n;}
    Connection* pending(uint32_t parent){for(auto& c:connections)if(c.s.id&&c.s.parent==parent&&(c.s.state==TcEstablished||c.s.state==TcCloseWait))return &c;return nullptr;}
    int64_t accept(uint32_t parent){auto* listener=find(parent);if(!listener||listener->s.state!=TcListen)return WSOCK_INVALID;
        auto* child=pending(parent);if(!child)return WSOCK_AGAIN;child->s.parent=0;return child->s.id;}
    int send_bytes(uint32_t id,const uint8_t* data,unsigned length){
        auto* c=find(id);if(!c)return WSOCK_BAD_FD;auto& s=c->s;
        if(s.error)return s.error;if(s.write_shut)return WSOCK_PIPE;
        if(s.state!=TcEstablished&&s.state!=TcCloseWait)return (s.state==TcSynSent||s.state==TcSynReceived)?WSOCK_AGAIN:WSOCK_NOT_CONNECTED;
        if(!length)return 0;unsigned n=smaller(length,writable(*c));if(!n)return WSOCK_AGAIN;
        unsigned slot=s.tx_end&(capacity-1),first=smaller(n,capacity-slot);
        copy(c->tx+slot,data,first);copy(c->tx,data+first,n-first);s.tx_end+=n;return (int)n;
    }
    int receive_bytes(uint32_t id,uint8_t* data,unsigned length){
        auto* c=find(id);if(!c)return WSOCK_BAD_FD;auto& s=c->s;if(s.read_shut)return 0;
        if(!length)return 0;unsigned available=readable(*c),n=smaller(length,available);
        if(n){
            unsigned slot=s.rx_read&(capacity-1),first=smaller(n,capacity-slot);
            copy(data,c->rx+slot,first);copy(data+first,c->rx,n-first);
            clear_read_marks(*c,s.rx_read,n);s.rx_read+=n;
        }
        if(n){s.ack_pending=true;return (int)n;}
        if(s.error)return s.error;if(s.fin_received||s.state==TcClosed||s.state==TcTimeWait)return 0;
        return (s.state==TcSynSent||s.state==TcSynReceived||s.state==TcEstablished||s.state==TcFinWait1||s.state==TcFinWait2)?WSOCK_AGAIN:WSOCK_NOT_CONNECTED;
    }
    void discard_read(Connection& c){unsigned n=readable(c);clear_read_marks(c,c.s.rx_read,n);c.s.rx_read+=n;c.s.ack_pending=true;}
    int shutdown(uint32_t id,unsigned how){
        auto* c=find(id);if(!c)return WSOCK_BAD_FD;if(how>2)return WSOCK_INVALID;
        if(c->s.state!=TcEstablished&&c->s.state!=TcCloseWait)return c->s.error?c->s.error:WSOCK_NOT_CONNECTED;
        if(how==0||how==2){c->s.read_shut=true;discard_read(*c);}if(how==1||how==2)c->s.write_shut=true;return 0;
    }
    bool save_time_wait(Connection& c){
        for(auto& t:tombstones)if(t.until<=now){auto& s=c.s;t={s.local,s.remote,s.nxt,s.rcv_nxt,s.local_port,s.remote_port,s.linger_until};s.id=0;return true;}return false;
    }
    void time_wait(Connection& c){c.s.state=TcTimeWait;c.s.rtx_due=0;c.s.linger_until=now+time_wait_ms;c.s.ack_pending=true;if(c.s.detached){transmit(c,c.s.nxt,16);save_time_wait(c);}}
    void close(uint32_t id){
        auto* c=find(id);if(!c)return;auto& s=c->s;
        if(s.state==TcListen){for(auto& child:connections)if(child.s.id&&child.s.parent==id){transmit(child,child.s.nxt,20);child.s.id=0;}s.id=0;return;}
        s.detached=true;
        if(s.state==TcTimeWait){save_time_wait(*c);return;}
        if(s.state==TcClosed||s.state==TcError||s.state==TcSynSent||s.state==TcSynReceived||s.state==TcIdle){s.id=0;return;}
        if(readable(*c)){transmit(*c,s.nxt,20);s.id=0;return;} // Closing unread data is an abort.
        s.read_shut=true;s.write_shut=true;s.linger_until=now+60000;
    }
    void abort_owner(uint32_t owner){for(auto& c:connections)if(c.s.id&&c.s.owner==owner)close(c.s.id);}
    void network_changed(int code){for(auto& c:connections)if(c.s.id&&c.s.state!=TcClosed&&c.s.state!=TcError&&c.s.state!=TcTimeWait)error(c,code);}
    void sample_rtt(Connection& c,uint32_t ack){auto& s=c.s;
        if(!s.rtt_valid||seq_before(ack,s.rtt_end))return;
        uint32_t r=(uint32_t)larger(1,(uint32_t)(now-s.rtt_started));
        if(!s.srtt){s.srtt=r;s.rttvar=larger(1,r/2);}else {uint32_t delta=s.srtt>r?s.srtt-r:r-s.srtt;s.rttvar=(3*s.rttvar+delta)/4;s.srtt=(7*s.srtt+r)/8;}
        s.rto=larger(1000,smaller(60000,s.srtt+larger(10,4*s.rttvar)));s.rtt_valid=false;
    }
    bool send_syn(Connection& c){auto& s=c.s;
        if(!transmit(c,s.iss,s.state==TcSynReceived?18:2))return false;
        if(s.nxt!=s.iss){s.syn_retried=true;s.rtt_valid=false;}
        s.nxt=s.iss+1;s.rtx_due=now+s.rto;
        if(!s.syn_retried){s.rtt_valid=true;s.rtt_started=now;s.rtt_end=s.nxt;}return true;
    }
    bool retransmit(Connection& c){auto& s=c.s;
        if(s.state==TcSynSent||s.state==TcSynReceived){s.syn_retried=true;s.rtt_valid=false;return send_syn(c);}
        if(s.una==s.nxt)return false;
        unsigned n=seq_before(s.una,s.tx_end)?smaller(s.mss,smaller(s.tx_end-s.una,s.nxt-s.una)):0;
        for(unsigned i=0;i<n;++i)scratch[i]=c.tx[(s.una+i)&(capacity-1)];
        uint8_t flags=16;if(s.fin_sent&&s.una==s.our_fin)flags|=1;
        if(!transmit(c,s.una,flags,n?scratch:nullptr,n))return false;
        ++s.retransmissions;s.rtt_valid=false;s.rtx_due=now+s.rto;return true;
    }
    void acknowledged(Connection& c,uint32_t ack,bool duplicate){auto& s=c.s;
        if(seq_after(ack,s.una)){
            uint32_t advanced=ack-s.una;sample_rtt(c,ack);s.una=ack;s.last_progress=now;s.retries=s.dupacks=0;
            if(seq_after(ack,s.data_acked))s.data_acked=seq_before(ack,s.tx_end)?ack:s.tx_end;
            if(s.recovery){s.cwnd=s.ssthresh;s.recovery=false;}
            else if(s.cwnd<s.ssthresh)s.cwnd=smaller(65535,s.cwnd+smaller(advanced,s.mss));
            else s.cwnd=smaller(65535,s.cwnd+larger(1,(uint32_t)s.mss*s.mss/s.cwnd));
            s.rtx_due=s.una==s.nxt?0:now+s.rto;
            if(s.fin_sent&&ack==s.our_fin+1){
                if(s.state==TcFinWait1){s.state=TcFinWait2;s.linger_until=now+60000;}
                else if(s.state==TcClosing)time_wait(c);
                else if(s.state==TcLastAck){s.state=TcClosed;if(s.detached)s.id=0;}
            }
        }else if(duplicate&&ack==s.una&&s.una!=s.nxt){
            if(++s.dupacks==3){s.ssthresh=larger((s.nxt-s.una)/2,2*s.mss);s.cwnd=s.ssthresh+3*s.mss;s.recover=s.nxt;s.recovery=true;retransmit(c);}
            else if(s.dupacks>3&&s.recovery)s.cwnd=smaller(65535,s.cwnd+s.mss);
        }
    }
    void peer_fin(Connection& c){auto& s=c.s;s.fin_received=true;++s.rcv_nxt;s.ack_pending=true;
        if(s.state==TcEstablished)s.state=TcCloseWait;
        else if(s.state==TcFinWait1)s.state=TcClosing;
        else if(s.state==TcFinWait2)time_wait(c);
    }
    void payload(Connection& c,uint32_t sequence,const uint8_t* data,unsigned length,bool fin){auto& s=c.s;
        if(s.fin_received){if(length||fin)s.ack_pending=true;return;}
        bool reordered=length&&sequence!=s.rcv_nxt;
        uint32_t right=s.rx_read+capacity;
        for(unsigned i=0;i<length;++i){uint32_t at=sequence+i;
            if(seq_before(at,s.rcv_nxt)||!seq_before(at,right)||(s.fin_pending&&!seq_before(at,s.fin_seq)))continue;
            if(!mark(c,at)){c.rx[at&(capacity-1)]=data[i];mark(c,at,true);++s.received_bytes;}
        }
        uint32_t ending=sequence+length;
        if(fin&&!seq_before(ending,s.rcv_nxt)&&seq_before(ending,right)){
            if(!s.fin_pending||ending==s.fin_seq){s.fin_seq=ending;s.fin_pending=true;}
        }
        while(s.rcv_nxt-s.rx_read<capacity&&mark(c,s.rcv_nxt)&&(!s.fin_pending||seq_before(s.rcv_nxt,s.fin_seq)))++s.rcv_nxt;
        if(s.fin_pending&&s.rcv_nxt==s.fin_seq)peer_fin(c);
        if(s.read_shut)discard_read(c);if(length||fin)s.ack_pending=true;
        if(reordered)transmit(c,s.nxt,16);
    }
    static bool options(const uint8_t* packet,unsigned header,uint16_t& mss){
        mss=536;bool seen=false;
        for(unsigned at=20;at<header;){unsigned kind=packet[at++];if(!kind)return true;if(kind==1)continue;
            if(at==header)return false;unsigned n=packet[at++];if(n<2||n-2>header-at)return false;
            if(kind==2){if(n!=4||seen||!get16(packet+at))return false;mss=get16(packet+at);seen=true;}at+=n-2;
        }return true;
    }
    bool acceptable(const Connection& c,uint32_t seq,unsigned length)const{
        unsigned space=window(c);if(!space)return !length&&seq==c.s.rcv_nxt;
        auto inside=[&](uint32_t value){return !seq_before(value,c.s.rcv_nxt)&&seq_before(value,c.s.rx_read+capacity);};
        return length?(inside(seq)||inside(seq+length-1)):inside(seq);
    }
    bool receive(uint32_t source,uint32_t destination,const uint8_t* packet,unsigned length,uint64_t clock){
        now=clock;if(length<20)return true;unsigned header=(packet[12]>>4)*4;uint16_t mss;
        if(header<20||header>length||!options(packet,header,mss))return true;
        uint16_t from=get16(packet),to=get16(packet+2);uint32_t seq=get32(packet+4),ack=get32(packet+8);uint8_t flags=packet[13];unsigned bytes=length-header;
        if(!from||!to||!unicast(source))return true;
        Connection* connection=nullptr;Connection* listener=nullptr;
        for(auto& c:connections)if(c.s.id&&c.s.local==destination&&c.s.local_port==to){
            if(c.s.state==TcListen)listener=&c;
            else if(c.s.remote==source&&c.s.remote_port==from&&c.s.state!=TcClosed&&c.s.state!=TcError){connection=&c;break;}
        }
        if(!connection){
            for(auto& t:tombstones)if(t.until>now&&t.local==destination&&t.remote==source&&t.from==to&&t.to==from){
                if(!(flags&4)&&((flags&3)||bytes)&&send){send(context,destination,source,to,from,t.seq,t.ack,16,0,0,nullptr,0);if((flags&1)&&seq+bytes+1==t.ack)t.until=now+time_wait_ms;}return true;
            }
            if(listener&&(flags&0x17)==2){
                if(children(listener->s.id)>=listener->s.backlog)return true;
                auto* child=allocate(listener->s.owner);if(!child)return true;setup(*child,destination,to,source,from);child->s.parent=listener->s.id;
                set_peer(*child,seq,mss,get16(packet+14));child->s.state=TcSynReceived;send_syn(*child);return true;
            }
            if(!(flags&4)&&send&&reset_budget){--reset_budget;
                send(context,destination,source,to,from,flags&16?ack:0,flags&16?0:seq+bytes+((flags&2)?1:0)+((flags&1)?1:0),flags&16?4:20,0,0,nullptr,0);
            }return true;
        }
        auto& c=*connection;auto& s=c.s;
        if(s.state==TcTimeWait){if(!(flags&4)&&((flags&3)||bytes)){s.ack_pending=true;if((flags&1)&&seq+bytes+1==s.rcv_nxt)s.linger_until=now+time_wait_ms;}return true;}
        if(s.state==TcSynSent){
            if((flags&16)&&(ack!=s.iss+1||s.nxt!=s.iss+1)){if(!(flags&4))s.ack_pending=true;return true;}
            if(flags&4){if((flags&16)&&ack==s.iss+1)error(c,WSOCK_REFUSED);return true;}
            if(!(flags&2)||flags&1)return true;set_peer(c,seq,mss,get16(packet+14));
            if(flags&16){sample_rtt(c,ack);s.una=s.data_acked=s.tx_end=s.nxt=ack;s.state=TcEstablished;s.rtx_due=0;s.window_ack=ack;s.ack_pending=true;
                if(s.syn_retried){s.cwnd=s.mss;if(!s.srtt)s.rto=3000;}if(bytes)payload(c,seq+1,packet+header,bytes,false);
            }else{s.state=TcSynReceived;send_syn(c);}return true;
        }
        if(s.state==TcSynReceived&&(flags&2)&&!(flags&5)&&seq==s.irs){
            if((flags&16)&&ack==s.iss+1){s.una=s.nxt=s.data_acked=s.tx_end=ack;s.state=TcEstablished;s.rtx_due=0;s.ack_pending=true;}
            else send_syn(c);return true;
        }
        if(!acceptable(c,seq,bytes+((flags&2)?1:0)+((flags&1)?1:0))){if(!(flags&4))s.ack_pending=true;return true;}
        if(flags&4){if(seq==s.rcv_nxt)error(c,WSOCK_CONN_RESET);else s.ack_pending=true;return true;}
        if(flags&2){s.ack_pending=true;return true;}
        if(!(flags&16))return true;
        if(s.state==TcSynReceived){
            if(ack!=s.iss+1)return true;sample_rtt(c,ack);s.una=s.nxt=s.data_acked=s.tx_end=ack;s.state=TcEstablished;s.rtx_due=0;
        }
        if(seq_after(ack,s.nxt)){s.ack_pending=true;return true;}
        bool window_changed=false;
        if(!seq_before(ack,s.una)&&!seq_before(seq,s.window_seq)&&(!seq_before(ack,s.window_ack)||seq_after(seq,s.window_seq))){
            uint32_t value=get16(packet+14);window_changed=value!=s.peer_window;s.peer_window=value;s.window_seq=seq;s.window_ack=ack;
            if(value){s.zero_since=0;s.persist_due=now+1000;}else if(!s.zero_since)s.zero_since=now?now:1;
        }
        acknowledged(c,ack,!bytes&&!(flags&1)&&!window_changed);
        if(!s.id||s.state==TcClosed||s.state==TcError||s.state==TcTimeWait)return true;
        payload(c,seq,packet+header,bytes,(flags&1)!=0);return true;
    }
    void send_new(Connection& c,unsigned& budget){auto& s=c.s;
        while(budget&&seq_before(s.nxt,s.tx_end)){
            uint32_t flight=s.nxt-s.una,limit=smaller(s.cwnd,s.peer_window);if(flight>=limit)break;
            unsigned n=smaller(s.mss,smaller(s.tx_end-s.nxt,limit-flight));
            for(unsigned i=0;i<n;++i)scratch[i]=c.tx[(s.nxt+i)&(capacity-1)];
            if(!transmit(c,s.nxt,24,scratch,n))break;
            if(!s.rtt_valid){s.rtt_valid=true;s.rtt_started=now;s.rtt_end=s.nxt+n;}
            if(s.una==s.nxt)s.rtx_due=now+s.rto;s.nxt+=n;s.sent_bytes+=n;s.last_byte=scratch[n-1];s.last_progress=now;--budget;
        }
        if(budget&&s.write_shut&&!s.fin_sent&&s.nxt==s.tx_end&&s.nxt-s.una<smaller(s.cwnd,s.peer_window)){
            if(transmit(c,s.nxt,17)){
                s.fin_sent=true;s.our_fin=s.nxt;if(s.una==s.nxt)s.rtx_due=now+s.rto;++s.nxt;
                s.state=s.state==TcCloseWait?TcLastAck:TcFinWait1;--budget;
            }
        }
    }
    void tick(uint64_t clock){
        now=clock;if(now>=reset_at){reset_budget=4;reset_at=now+1000;}
        for(auto& t:tombstones)if(t.until&&now>=t.until)t.until=0;
        unsigned budget=8;
        for(unsigned i=0;i<count;++i){auto& c=connections[(cursor+i)%count];auto& s=c.s;if(!s.id)continue;
            if(s.state==TcTimeWait){if(now>=s.linger_until){s.state=TcClosed;if(s.detached)s.id=0;}else if(s.detached)save_time_wait(c);}
            if(!s.id||s.state==TcListen||s.state==TcClosed||s.state==TcError)continue;
            if(s.state==TcSynSent||s.state==TcSynReceived){
                if(now-s.created>=30000){error(c,WSOCK_TIMEOUT);continue;}
                if(s.nxt==s.iss){if(budget&&send_syn(c))--budget;continue;}
            }
            if(s.detached&&s.linger_until&&now>=s.linger_until){transmit(c,s.nxt,20);error(c,WSOCK_TIMEOUT);continue;}
            if(budget&&s.ack_pending){if(transmit(c,s.nxt,16))--budget;}
            bool data_state=s.state==TcEstablished||s.state==TcCloseWait||s.state==TcFinWait1||s.state==TcFinWait2||s.state==TcClosing||s.state==TcLastAck;
            if(data_state&&!s.peer_window&&(s.tx_end!=s.data_acked||s.write_shut&&!s.fin_sent)){
                if(!s.zero_since)s.zero_since=now?now:1;
                if(now>=s.zero_since&&now-s.zero_since>=300000){error(c,WSOCK_TIMEOUT);continue;}
                if(budget&&now>=s.persist_due){if(transmit(c,s.una-1,16,&s.last_byte,1))--budget;s.persist_due=now+smaller(60000,s.rto);}
                continue;
            }
            if(s.rtx_due&&now>=s.rtx_due&&budget){
                if(s.retries>=8){error(c,WSOCK_TIMEOUT);continue;}
                if(retransmit(c)){++s.retries;s.rto=smaller(60000,s.rto*2);s.rtx_due=now+s.rto;
                    s.ssthresh=larger((s.nxt-s.una)/2,2*s.mss);s.cwnd=s.mss;s.dupacks=0;s.recovery=false;--budget;}
            }
            if((s.state==TcEstablished||s.state==TcCloseWait)&&budget)send_new(c,budget);
        }cursor=(cursor+1)%count;
    }
    uint16_t events(uint32_t id)const{
        auto* c=find(id);if(!c)return WSOCK_NVAL;const auto& s=c->s;
        if(s.error)return WSOCK_ERR|WSOCK_HUP|(readable(*c)?WSOCK_IN:0);
        if(s.state==TcListen){for(const auto& child:connections)if(child.s.id&&child.s.parent==id&&(child.s.state==TcEstablished||child.s.state==TcCloseWait))return WSOCK_IN;return 0;}
        uint16_t result=0;
        if(readable(*c)||s.fin_received||s.read_shut)result|=WSOCK_IN;
        if(s.fin_received)result|=WSOCK_RDHUP;
        if(!s.write_shut&&(s.state==TcEstablished||s.state==TcCloseWait)&&writable(*c))result|=WSOCK_OUT;
        if(s.state==TcClosed||s.state==TcTimeWait)result|=WSOCK_HUP|WSOCK_IN;
        return result;
    }
    bool fast()const{for(const auto& c:connections)if(c.s.id){const auto& s=c.s;
        if(s.state==TcError||s.state==TcClosed||s.state==TcListen)continue;
        if(s.state==TcSynSent||s.state==TcSynReceived||s.ack_pending||s.una!=s.nxt||s.tx_end!=s.data_acked||
           ((s.state==TcEstablished||s.state==TcCloseWait)&&s.write_shut&&!s.fin_sent))return true;
    }return false;}
};
}
#endif
