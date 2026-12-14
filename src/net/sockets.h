#ifndef WYZAR_SOCKETS_H
#define WYZAR_SOCKETS_H
#include "services.h"
#include "tcp.h"
namespace net {
struct SocketTable {
    struct Descriptor {
        uint32_t owner=0,handle=0,type=0,address=0,peer=0,transport=0;
        uint16_t port=0,peer_port=0;bool bound=false,read_shut=false,write_shut=false;int error=0;
    } descriptors[16];
    struct ArpAttempt {uint32_t hop=0;uint64_t next=0;} arp_attempts[8];
    Services* services=nullptr;TcpEngine tcp;uint32_t generation=0,configuration=0;
    uint16_t ephemeral=32767;unsigned next_arp=0;bool connected=false;
    uint32_t incoming_peer=0;uint8_t incoming_mac[6]{};
    Descriptor* find(uint32_t owner,uint32_t handle){
        if(!owner||!handle)return nullptr;auto& d=descriptors[handle&15];return d.owner==owner&&d.handle==handle?&d:nullptr;
    }
    Descriptor* free_slot(){for(auto& d:descriptors)if(!d.owner)return &d;return nullptr;}
    Descriptor* allocate(uint32_t owner,uint32_t type){auto* d=free_slot();if(!owner||!d)return nullptr;*d={};
        if(++generation>0x07ffffff)generation=1;d->handle=(generation<<4)|(uint32_t)(d-descriptors);d->owner=owner;d->type=type;return d;}
    bool available()const{return services&&services->connected&&services->network->address;}
    bool valid_peer(uint32_t address)const{
        const auto& n=*services->network;
        return unicast(address)&&!services->broadcast(address)&&address!=n.address&&
            !((address&n.mask)==(n.address&n.mask)&&!(address&~n.mask));
    }
    bool port_used(const Descriptor& except,uint16_t port)const{
        for(const auto& d:descriptors)if(&d!=&except&&d.owner&&d.type==except.type&&d.port==port)return true;
        return except.type==WSOCK_STREAM?tcp.port_used(port):services->udp.used(port);
    }
    int bind(Descriptor& d,uint32_t address,uint16_t port){
        if(d.bound||d.transport||d.peer)return WSOCK_INVALID;
        if(address&&address!=services->network->address)return WSOCK_INVALID;
        if(d.type==WSOCK_DGRAM){
            if(port&&(port<1024||port>=61000))return WSOCK_INVALID;
            if(port&&port_used(d,port))return WSOCK_ADDR_IN_USE;
            uint32_t id=services->udp.open(d.owner,port);if(!id)return WSOCK_FULL;
            d.transport=id;d.port=services->udp.find(d.owner,id)->port;
            services->udp.find(d.owner,id)->read_shut=d.read_shut;
        }else{
            if(port>=49152)return WSOCK_INVALID;
            if(port&&port_used(d,port))return WSOCK_ADDR_IN_USE;
            if(!port){for(unsigned i=0;i<16384;++i){if(++ephemeral>=49152)ephemeral=32768;if(!port_used(d,ephemeral)){port=ephemeral;break;}}}
            if(!port)return WSOCK_ADDR_IN_USE;d.port=port;
        }
        d.address=address;d.bound=true;return 0;
    }
    int64_t create(uint32_t owner,uint32_t type){
        if(type!=WSOCK_STREAM&&type!=WSOCK_DGRAM)return WSOCK_INVALID;
        auto* d=allocate(owner,type);return d?(int64_t)d->handle:WSOCK_FULL;
    }
    int connect(Descriptor& d,uint32_t address,uint16_t port){
        if(d.type==WSOCK_DGRAM&&!address&&!port){d.peer=0;d.peer_port=0;if(auto* e=services->udp.find(d.owner,d.transport)){e->peer_address=0;e->peer_port=0;}return 0;}
        if(!valid_peer(address)||!port)return WSOCK_INVALID;
        if(d.type==WSOCK_STREAM&&d.transport){auto* c=tcp.find(d.transport);if(c&&c->s.error)return c->s.error;
            return c&&(c->s.state==TcSynSent||c->s.state==TcSynReceived)?WSOCK_IN_PROGRESS:WSOCK_IS_CONNECTED;}
        if(!available())return WSOCK_NET_DOWN;if(!services->route(address))return WSOCK_INVALID;
        if(!d.bound){int r=bind(d,0,0);if(r)return r;}
        if(d.address&&d.address!=services->network->address)return WSOCK_NET_RESET;
        if(d.type==WSOCK_STREAM){
            int64_t id=tcp.connect(d.owner,services->network->address,d.port,address,port);if(id<0)return (int)id;
            d.transport=(uint32_t)id;
        }else{auto* e=services->udp.find(d.owner,d.transport);e->peer_address=address;e->peer_port=port;e->count=e->head=0;}
        d.peer=address;d.peer_port=port;return d.type==WSOCK_STREAM?WSOCK_IN_PROGRESS:0;
    }
    int listen(Descriptor& d,unsigned backlog){
        if(d.type!=WSOCK_STREAM||d.transport||!backlog||backlog>4)return WSOCK_INVALID;
        if(!available())return WSOCK_NET_DOWN;if(!d.bound){int r=bind(d,0,0);if(r)return r;}
        if(d.address&&d.address!=services->network->address)return WSOCK_NET_RESET;
        int64_t id=tcp.listen(d.owner,services->network->address,d.port,backlog);if(id<0)return (int)id;d.transport=(uint32_t)id;return 0;
    }
    int64_t accept(Descriptor& d,SocketRequest& output){
        if(d.type!=WSOCK_STREAM||!d.transport)return WSOCK_INVALID;
        auto* c=tcp.find(d.transport);if(c&&c->s.error)return c->s.error;
        if(!free_slot())return WSOCK_FULL;int64_t id=tcp.accept(d.transport);if(id<0)return id;
        c=tcp.find((uint32_t)id);auto* accepted=allocate(d.owner,WSOCK_STREAM);
        accepted->transport=(uint32_t)id;accepted->address=c->s.local;accepted->port=c->s.local_port;accepted->bound=true;
        accepted->peer=c->s.remote;accepted->peer_port=c->s.remote_port;
        output.address=accepted->peer;output.port=accepted->peer_port;return accepted->handle;
    }
    bool udp_writable()const{for(unsigned i=2;i<10;++i)if(!services->outgoing[i].active)return true;return false;}
    int send(Descriptor& d,uint32_t address,uint16_t port,const uint8_t* data,unsigned length){
        if(length>WSOCK_IO_MAX)return WSOCK_INVALID;if(d.error)return d.error;if(d.write_shut)return WSOCK_PIPE;
        if(d.type==WSOCK_STREAM){if(address||port)return WSOCK_INVALID;return d.transport?tcp.send_bytes(d.transport,data,length):WSOCK_NOT_CONNECTED;}
        if(length>NET_UDP_MAX)return WSOCK_INVALID;
        if(d.peer){if((address&&address!=d.peer)||(port&&port!=d.peer_port))return WSOCK_INVALID;address=d.peer;port=d.peer_port;}
        if(!port||(!valid_peer(address)&&!services->broadcast(address)))return WSOCK_INVALID;
        if(!available())return WSOCK_NET_DOWN;if(!services->broadcast(address)&&!services->route(address))return WSOCK_INVALID;
        if(!d.bound){int r=bind(d,0,0);if(r)return r;}
        if(d.address&&d.address!=services->network->address)return WSOCK_NET_RESET;
        if(!udp_writable())return WSOCK_AGAIN;
        return services->send_udp(d.owner,d.transport,address,port,data,length)?(int)length:WSOCK_AGAIN;
    }
    int receive(Descriptor& d,uint8_t* data,unsigned length,SocketRequest& output){
        if(length>WSOCK_IO_MAX)return WSOCK_INVALID;
        if(d.type==WSOCK_STREAM){if(!d.transport)return WSOCK_NOT_CONNECTED;
            int n=tcp.receive_bytes(d.transport,data,length);output.address=d.peer;output.port=d.peer_port;return n;}
        if(d.error)return d.error;if(d.read_shut)return 0;
        if(!d.bound){int r=bind(d,0,0);if(r)return r;}
        auto* e=services->udp.find(d.owner,d.transport);if(!e)return WSOCK_BAD_FD;if(!e->count)return WSOCK_AGAIN;
        auto& m=e->messages[e->head];unsigned n=smaller(length,m.length);if(n)copy(data,m.data,n);
        output.address=m.address;output.port=m.port;output.flags=n<m.length?WSOCK_TRUNC:0;
        e->head=(e->head+1)%4;--e->count;return (int)n;
    }
    int shutdown(Descriptor& d,unsigned how){
        if(how>2)return WSOCK_INVALID;
        if(d.type==WSOCK_STREAM)return d.transport?tcp.shutdown(d.transport,how):WSOCK_NOT_CONNECTED;
        if(how==0||how==2){d.read_shut=true;if(auto* e=services->udp.find(d.owner,d.transport)){e->read_shut=true;e->count=e->head=0;}}
        if(how==1||how==2)d.write_shut=true;return 0;
    }
    void close(Descriptor& d){if(d.transport){if(d.type==WSOCK_STREAM)tcp.close(d.transport);else services->close_udp(d.owner,d.transport);}d.owner=0;}
    uint16_t events(Descriptor& d){
        if(d.type==WSOCK_STREAM)return d.transport?tcp.events(d.transport):0;
        if(d.error)return WSOCK_ERR|WSOCK_HUP;
        uint16_t result=d.read_shut?WSOCK_IN:0;
        if(auto* e=services->udp.find(d.owner,d.transport))if(e->count)result|=WSOCK_IN;
        if(available()&&!d.write_shut&&udp_writable())result|=WSOCK_OUT;return result;
    }
    unsigned poll(uint32_t owner,SocketPoll* entries,unsigned count){unsigned ready=0;
        for(unsigned i=0;i<count;++i){auto& entry=entries[i];auto* d=find(owner,entry.descriptor);
            entry.revents=d?events(*d)&(entry.events|WSOCK_ERR|WSOCK_HUP|WSOCK_NVAL):WSOCK_NVAL;ready+=entry.revents!=0;
        }return ready;
    }
    SocketInfo info(Descriptor& d){SocketInfo result{};result.type=d.type;result.local_address=d.address?d.address:services->network->address;
        result.local_port=d.port;result.remote_address=d.peer;result.remote_port=d.peer_port;result.error=d.error;
        if(d.type==WSOCK_STREAM){if(auto* c=tcp.find(d.transport)){auto& s=c->s;result.state=s.state;result.error=s.error;
            result.local_address=s.local;result.readable=tcp.readable(*c);result.writable=(events(d)&WSOCK_OUT)?tcp.writable(*c):0;
            result.send_window=s.peer_window;result.congestion_window=s.cwnd;result.rto_ms=s.rto;result.retransmissions=s.retransmissions;
            result.sent_bytes=s.sent_bytes;result.received_bytes=s.received_bytes;}
        }else{if(auto* e=services->udp.find(d.owner,d.transport))if(e->count)result.readable=e->messages[e->head].length;
            result.writable=(events(d)&WSOCK_OUT)?NET_UDP_MAX:0;}
        return result;
    }
    bool wants_neighbor(uint32_t address)const{
        for(const auto& c:tcp.connections)if(c.s.id&&c.s.remote&&services->route(c.s.remote)==address)return true;
        for(const auto& t:tcp.tombstones)if(t.until>tcp.now&&services->route(t.remote)==address)return true;return false;
    }
    bool transmit(uint32_t source,uint32_t destination,uint16_t from,uint16_t to,uint32_t seq,uint32_t ack,uint8_t flags,uint16_t window,uint16_t mss,const uint8_t* data,unsigned length){
        if(!available()||source!=services->network->address)return false;uint32_t hop=services->route(destination);if(!hop)return false;
        // A synchronous SYN/ACK, reset or challenge ACK can use the validated
        // frame's return path without adding unsolicited entries to ARP cache.
        if(destination==incoming_peer)
            return services->network->tcp_packet(source,destination,from,to,seq,ack,flags,window,mss,data,length,incoming_mac);
        for(const auto& n:services->neighbors)if(n.address==hop&&n.until>tcp.now)
            return services->network->tcp_packet(source,destination,from,to,seq,ack,flags,window,mss,data,length,n.mac);
        ArpAttempt* slot=nullptr;for(auto& attempt:arp_attempts)if(attempt.hop==hop){slot=&attempt;break;}
        if(!slot){slot=&arp_attempts[next_arp++%8];*slot={hop,0};}
        if(tcp.now>=slot->next){const uint8_t all[6]={255,255,255,255,255,255};services->network->arp(1,all,hop);slot->next=tcp.now+500;}return false;
    }
    void initialize(Services& service,uint32_t seed){
        services=&service;configuration=service.generation;connected=service.connected;tcp.context=this;tcp.rng=seed?seed:1;
        tcp.send=[](void* p,uint32_t source,uint32_t destination,uint16_t from,uint16_t to,uint32_t seq,uint32_t ack,uint8_t flags,uint16_t window,uint16_t mss,const uint8_t* data,unsigned length){
            return ((SocketTable*)p)->transmit(source,destination,from,to,seq,ack,flags,window,mss,data,length);
        };
        service.neighbor_context=this;service.neighbor_wanted=[](void* p,uint32_t ip){return ((SocketTable*)p)->wants_neighbor(ip);};
        service.network->socket_context=this;service.network->on_tcp=[](void* p,uint32_t source,uint32_t destination,const uint8_t* data,unsigned length,uint64_t clock,const uint8_t* mac){
            auto& table=*(SocketTable*)p;table.incoming_peer=source;copy(table.incoming_mac,mac,6);
            bool handled=table.tcp.receive(source,destination,data,length,clock);table.incoming_peer=0;return handled;
        };
    }
    void tick(uint64_t clock){
        if(configuration!=services->generation||connected!=services->connected){
            tcp.network_changed(services->connected?WSOCK_NET_RESET:WSOCK_NET_DOWN);
            for(auto& d:descriptors)if(d.owner&&d.type==WSOCK_DGRAM&&d.address&&d.address!=services->network->address)d.error=WSOCK_NET_RESET;
            for(auto& a:arp_attempts)a={};configuration=services->generation;connected=services->connected;
        }tcp.tick(clock);
    }
    template<class Alive> void reap(Alive alive){for(auto& d:descriptors)if(d.owner&&!alive(d.owner))close(d);}
};
}
#endif
