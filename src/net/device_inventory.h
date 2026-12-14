#ifndef WYZAR_NETWORK_DEVICE_INVENTORY_H
#define WYZAR_NETWORK_DEVICE_INVENTORY_H
#include "../core/network_abi.h"
namespace net {
// A bounded boot snapshot. The reader exposes PCI config reads only; inventory
// neither enables decoding/bus mastering nor changes device power or BARs.
struct DeviceInventory {
    NetworkDevice devices[NET_DEVICE_MAX]{};unsigned count=0;bool truncated=false;
    template<class Read> int capture(uint16_t segment,uint8_t bus,uint8_t slot,uint8_t function,Read read){
        uint32_t id=read(0),type=read(8);if((id&65535)==65535||!(id&65535)||(type>>24)!=2)return -1;
        for(unsigned i=0;i<count;++i)if(devices[i].segment==segment&&devices[i].bus==bus&&devices[i].slot==slot&&devices[i].function==function)return (int)i;
        if(count==NET_DEVICE_MAX){truncated=true;return -1;}
        unsigned index=count++;auto& d=devices[index];d={};d.pm_state=255;
        d.segment=segment;d.bus=bus;d.slot=slot;d.function=function;d.vendor_id=id;d.device_id=id>>16;
        d.revision=type;d.prog_if=type>>8;d.subclass=type>>16;d.base_class=type>>24;d.header_type=read(12)>>16;
        uint32_t command=read(4);d.command=command;d.status=command>>16;
        uint32_t irq=read(0x3c);d.interrupt_line=irq;d.interrupt_pin=irq>>8;
        unsigned header=d.header_type&127;
        if(header==0){uint32_t subsystem=read(0x2c);d.subsystem_vendor=subsystem;d.subsystem_device=subsystem>>16;
            for(unsigned i=0;i<6;++i)d.bars[i]=read(0x10+i*4);
        }
        if(header>1||!(d.status&16))return (int)index;
        unsigned at=read(0x34)&255;uint64_t visited=0;
        for(unsigned budget=0;at;++budget){
            if(budget==48||at<0x40||at>0xfc||(at&3)){d.flags|=NET_DEVICE_CAP_INVALID;break;}
            uint64_t bit=1ull<<((at-0x40)/4);if(visited&bit){d.flags|=NET_DEVICE_CAP_INVALID;break;}visited|=bit;
            uint32_t cap=read(at);unsigned kind=cap&255;uint16_t control=cap>>16;
            if(kind==1){if(at>0xf8||d.pm_cap){d.flags|=NET_DEVICE_CAP_INVALID;break;}
                d.pm_cap=at;d.pm_control=read(at+4);d.pm_state=d.pm_control&3;
            }else if(kind==5){unsigned size=(control&128)?14:10;if(control&256)size+=10;
                if(at+size>256||d.msi_cap){d.flags|=NET_DEVICE_CAP_INVALID;break;}d.msi_cap=at;d.msi_control=control;
            }else if(kind==0x11){if(at>0xf4||d.msix_cap){d.flags|=NET_DEVICE_CAP_INVALID;break;}d.msix_cap=at;d.msix_control=control;
            }else if(kind==0x10){if(at>0xec||d.pcie_cap){d.flags|=NET_DEVICE_CAP_INVALID;break;}d.pcie_cap=at;
                unsigned port=(control>>4)&15;if(port!=9&&port!=10)d.pcie_link_status=read(at+0x10)>>16;
            }
            at=(cap>>8)&255;
        }return (int)index;
    }
    void query(NetworkDeviceQuery& q)const{
        q.count=count;q.flags=truncated?NET_DEVICES_TRUNCATED:0;q.device={};if(q.index<count)q.device=devices[q.index];
    }
};
static_assert(sizeof(NetworkDevice)==64&&sizeof(NetworkDeviceQuery)==80);
}
#endif
