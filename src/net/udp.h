#ifndef WYZAR_UDP_H
#define WYZAR_UDP_H
#include "../core/network_abi.h"
namespace net {
// Transport-independent receive queues. Handles contain a generation so a
// closed/reused endpoint cannot be accessed through an old handle.
struct UdpEndpoints {
    struct Message {uint32_t address;uint16_t port,length;uint8_t data[NET_UDP_MAX];};
    struct Endpoint {uint32_t owner=0,handle=0,peer_address=0;uint16_t port=0,peer_port=0;bool read_shut=false;unsigned head=0,count=0;Message messages[4]{};};
    Endpoint endpoints[NET_UDP_SLOTS]{};uint32_t generation=0,dropped=0;uint16_t ephemeral=49151;
    bool used(uint16_t port)const{for(const auto& e:endpoints)if(e.owner&&e.port==port)return true;return false;}
    Endpoint* find(uint32_t owner,uint32_t handle){for(auto& e:endpoints)if(e.owner==owner&&e.handle==handle&&owner)return &e;return nullptr;}
    uint32_t open(uint32_t owner,uint16_t port){
        if(!owner||(port&&(port<1024||port>=61000||used(port))))return 0;
        if(!port){for(unsigned i=0;i<11848;++i){if(++ephemeral>=61000)ephemeral=49152;if(!used(ephemeral)){port=ephemeral;break;}}}
        if(!port)return 0;
        for(unsigned i=0;i<NET_UDP_SLOTS;++i)if(!endpoints[i].owner){auto& e=endpoints[i];
            if(++generation>0x0fffffff)generation=1;
            e.owner=owner;e.handle=(generation<<4)|i;e.port=port;e.peer_address=0;e.peer_port=0;e.read_shut=false;e.head=e.count=0;return e.handle;
        }return 0;
    }
    bool close(uint32_t owner,uint32_t handle){auto* e=find(owner,handle);if(!e)return false;e->owner=0;e->count=0;return true;}
    void clear_queues(){for(auto& e:endpoints)e.count=e.head=0;}
    bool receive(uint32_t address,uint16_t source,uint16_t destination,const uint8_t* data,unsigned length){
        for(auto& e:endpoints)if(e.owner&&e.port==destination){
            if(e.read_shut||(e.peer_address&&(e.peer_address!=address||e.peer_port!=source))){++dropped;return false;}
            if(length>NET_UDP_MAX||e.count==4){++dropped;return false;}
            auto& message=e.messages[(e.head+e.count)%4];message.address=address;message.port=source;message.length=(uint16_t)length;
            for(unsigned i=0;i<length;++i)message.data[i]=data[i];++e.count;return true;
        }++dropped;return false;
    }
    int receive(uint32_t owner,uint32_t handle,NetworkDatagram& output){
        auto* e=find(owner,handle);if(!e)return -2;if(!e->count)return 0;
        auto& message=e->messages[e->head];output.address=message.address;output.port=message.port;output.length=message.length;output.reserved=0;
        for(unsigned i=0;i<message.length;++i)output.data[i]=message.data[i];
        e->head=(e->head+1)%4;--e->count;return 1; // Empty datagrams also return 1.
    }
};
}
#endif
