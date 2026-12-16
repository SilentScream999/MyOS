#ifndef WYZAR_IWL8265_NVM_H
#define WYZAR_IWL8265_NVM_H
#include "iwl8265_boot.h"
// Read-only NVM access and paging/command setup, adapted from FreeBSD 14.2
// iwm (BSD/ISC; third_party/iwl8265/DRIVER-NOTICES.txt). No NVM write opcode,
// scan, station or RF transmit command is exposed by this diagnostic.
namespace net::iwl8265::fw::nvm {
constexpr unsigned section_capacity=8192,total_capacity=32768,chunk_size=2048;
constexpr unsigned command_buffer=0x10000,reply_buffer=0x11000,scheduler_table=0x18000;
static_assert(5*section_capacity<command_buffer&&scheduler_table+31*640<=chunk_bytes);
inline void store16(uint8_t* p,uint16_t n){p[0]=n;p[1]=n>>8;}
inline void store32(uint8_t* p,uint32_t n){store16(p,n);store16(p+2,n>>16);}
inline bool valid_address(const uint8_t* p){
    unsigned any=0,ones=0;for(unsigned i=0;i<6;++i){any|=p[i];ones+=p[i]==255;}
    constexpr uint8_t reserved[6]={2,0xcc,0xaa,0xff,0xee,0};bool same=true;
    for(unsigned i=0;i<6;++i)same&=p[i]==reserved[i];
    return any&&ones!=6&&!(p[0]&1)&&!same;
}
struct Summary {
    bool paging_ready=false,configuration_valid=false,address_valid=false,lar=false,band24=false,band5=false,address_from_factory=false;
    unsigned version=0,sections=0,bytes=0,valid_records=0,tx_antennas=0,rx_antennas=0;
    unsigned commands=0,last_section=0,last_offset=0,last_status=0;
    // Protocol header fields only; never retain or publish NVM data bytes.
    unsigned reply_bytes=0,data_bytes=0,reply_offset=0,reply_section=0,reply_error=0;
    unsigned optional_status=0;
};
inline const char* reply_error_text(unsigned error){
    switch(error){case 1:return "short header";case 2:return "data length exceeds request";
        case 3:return "truncated data";case 4:return "firmware status";
        case 5:return "offset mismatch";default:return "none";}
}
inline unsigned allocation_bytes(const Image& image){
    if(!image.paging_bytes||image.paging_bytes>1024*1024||(image.paging_bytes&4095))return 0;
    unsigned blocks=(image.paging_bytes+32767)/32768;return dma_bytes+4096+blocks*32768;
}
template<class Pci,class Io> struct Readout:Bootstrap<Pci,Io> {
    using Base=Bootstrap<Pci,Io>;
    using Base::io;using Base::pci;using Base::result;using Base::image;using Base::memory;using Base::physical;using Base::rx_current;
    using Base::error;using Base::read;using Base::update;using Base::wait;using Base::deadline;
    using Base::lock_mac;using Base::prph_read;using Base::prph_write;using Base::prph_update;
    Summary summary{};unsigned capacity=0,command_index=0,response_length=0,response_flags=0;
    unsigned reply_limit=chunk_size+8;
    void* notification_context=nullptr;
    // -1 rejects a known malformed notification, 0 leaves a command reply,
    // 1 consumes a known asynchronous notification (as upstream dispatch does).
    int (*notification_handler)(void*,unsigned,unsigned,const uint8_t*,unsigned)=nullptr;
    int (*packet_handler)(void*,unsigned,unsigned,unsigned,unsigned,const uint8_t*,unsigned)=nullptr;
    void* packet_context=nullptr;
    unsigned section_lengths[5]{};
    Readout(Pci& pci,Io& io,const NetworkDevice& device,const Image& image,uint8_t* bytes,uint64_t physical,unsigned size):
        Base(pci,io,device,image,bytes,physical),capacity(size){}
    void clear(unsigned offset,unsigned bytes){for(unsigned i=0;i<bytes;++i)memory[offset+i]=0;}
    void write_memory(uint32_t address,uint32_t value){io.write(0x410,address);io.write(0x418,value);}
    void refill(){io.publish();io.write(0x1bc8,((rx_current+255)&255)&~7u);}
    bool initialize_commands(){
        result.stage=command_queue;if(!lock_mac())return false;
        uint32_t service;if(!read(0x1e20,service)||service)return error(scheduler_invalid);
        uint32_t scheduler=prph_read(0xa02c00);
        bool address_ok=(scheduler>=0x800000&&scheduler<=0x8177f8)||(scheduler>=0x400000&&scheduler<=0x4677f8);
        if(!address_ok||(scheduler&3)||scheduler!=result.notification.scheduler_base)return error(scheduler_invalid);
        // The firmware service channel is paused. Reuse its staging arena only
        // after ALIVE, keeping command, response, NVM and scheduler regions apart.
        clear(0,chunk_bytes);
        for(unsigned at=0x600;at<0x808;at+=4)write_memory(scheduler+at,0);
        prph_write(0xa02c08,(uint32_t)((physical+scheduler_table)>>10));prph_write(0xa02e44,0);
        io.write(0x460,9u<<8);prph_write(0xa02e54,0);prph_write(0xa02d30,1u<<19);
        if(!prph_update(0xa02e48,1u<<9,0))return false;
        prph_write(0xa02c8c,0);write_memory(scheduler+0x648,0);write_memory(scheduler+0x64c,0x00400040);
        prph_write(0xa02d30,0x017f001f);prph_write(0xa02e54,1u<<9);prph_write(0xa02c10,0xff);
        for(unsigned channel=0;channel<8;++channel)io.write(0x1d00+channel*0x20,0x80000008);
        if(!update(0x1e98,0,2))return false;
        // Release consumed startup slots; remaining slots stay owned by DMA.
        for(unsigned slot=0;slot<rx_current;++slot)clear(rx_buffers+slot*4096,4096);
        refill();return true;
    }
    bool receive(unsigned opcode,unsigned group,unsigned index,bool* complete=nullptr,unsigned timeout=1000000,unsigned timeout_error=command_timeout,bool single_pass=false){
        if(complete&&*complete)return true;
        const uint64_t started=io.now_us();
        // Bound iterations even if the clock stalls. Measure the actual wait
        // because scheduler ticks can resume us early or late.
        for(unsigned budget=0;budget<timeout;budget+=50){
            if(budget&&io.now_us()-started>=timeout)break;
            if(!deadline()||!Base::events())return false;io.acquire();
            unsigned producer=*(volatile uint16_t*)(memory+rx_status)&0xfff;
            if(producer>=rx_count)return error(bad_notification);
            while(rx_current!=producer){
                uint8_t* bytes=memory+rx_buffers+rx_current*4096;bool matched=false;
                for(unsigned at=0;at+8<=4096;){
                    uint32_t status=le32(bytes+at);if(!status||status==0x55550000)break;
                    unsigned length=status&0x3fff;if(length<4||length>4096-at-4)return error(bad_notification);
                    int notification=packet_handler?packet_handler(packet_context,bytes[at+4],bytes[at+5]&0x3f,bytes[at+7],bytes[at+6],bytes+at+8,length-4):0;
                    if(!notification&&notification_handler)notification=notification_handler(notification_context,bytes[at+4],bytes[at+5]&0x3f,bytes+at+8,length-4);
                    if(notification<0)return false;
                    if(!notification&&!complete&&bytes[at+7]==9&&bytes[at+6]==index){
                        unsigned reply_group=bytes[at+5]&0x3f;
                        // ALWAYS_LONG_GROUP commands can receive a legacy
                        // narrow acknowledgement. Other groups stay exact.
                        bool same_group=reply_group==group||(group==1&&reply_group==0);
                        if(matched||bytes[at+4]!=opcode||!same_group||length-4>reply_limit)return error(bad_notification);
                        response_flags=bytes[at+5];
                        if(response_flags&0x40)return error(command_rejected);
                        response_length=length-4;
                        for(unsigned i=0;i<response_length;++i)memory[reply_buffer+i]=bytes[at+8+i];
                        matched=true;
                    }
                    unsigned advance=(length+4+63)&~63u;if(advance>4096-at)break;at+=advance;
                }
                clear(rx_buffers+rx_current*4096,4096);rx_current=(rx_current+1)&255;refill();
                if(matched){++summary.commands;return true;}
                if(complete&&*complete)return true;
            }
            if(single_pass)return true;
            // Fast command acknowledgements get two short retries. Scans,
            // calibration and other asynchronous notifications can sleep immediately.
            if(!complete&&budget<100)io.delay_us(50);
            else io.sleep_tick();
        }return timeout_error?error(timeout_error):true;
    }
    // Bounded notification processing without treating normal idle as failure.
    bool listen(unsigned usec){bool complete=false;return receive(0,0,0,&complete,usec,boot_ok);}
    // Drain one producer snapshot. The connected worker sleeps between polls
    // so idle radio time never spins with the kernel gate held.
    bool poll_notifications(){bool complete=false;return receive(0,0,0,&complete,1,boot_ok,true);}
    bool command(unsigned opcode,unsigned group,const uint8_t* payload,unsigned length){
        // Keep this bring-up path read-only and incapable of issuing RF commands.
        if(!payload||!((opcode==0x4f&&group==1&&length==144)||(opcode==0x88&&!group&&length==8&&payload[0]==0&&payload[1]==0)))return error(command_rejected);
        return send_command(opcode,group,payload,length);
    }
    // Trusted backend transport; public actions retain their own narrow command
    // allowlists. No user-supplied opcode or payload reaches this method.
    bool send_command(unsigned opcode,unsigned group,const uint8_t* payload,unsigned length){
        unsigned header=group?8:4;
        if(!payload||length>4095-header||reply_limit>4088)return error(command_rejected);
        if(!deadline()||!lock_mac())return false;
        clear(command_buffer,4096);response_length=response_flags=0;
        uint8_t* bytes=memory+command_buffer;bytes[0]=opcode;bytes[1]=group;bytes[2]=command_index;bytes[3]=9;
        if(group)store16(bytes+4,(uint16_t)length);
        for(unsigned i=0;i<length;++i)bytes[header+i]=payload[i];
        uint8_t* descriptor=memory+tx_descriptors+9*tx_ring_bytes+command_index*128;
        for(unsigned i=0;i<128;++i)descriptor[i]=0;
        uint64_t address=physical+command_buffer;store32(descriptor+4,(uint32_t)address);
        store16(descriptor+8,(uint16_t)(((address>>32)&15)|((header+length)<<4)));descriptor[3]=1;
        io.publish();unsigned index=command_index;command_index=(command_index+1)&255;
        io.write(0x460,(9u<<8)|command_index);return receive(opcode,group,index);
    }
    bool configure_paging(){
        result.stage=paging_setup;
        unsigned blocks=(image.paging_bytes+32767)/32768,pages=image.paging_bytes/4096;
        unsigned last_pages=pages-(blocks-1)*8;
        clear(dma_bytes,capacity-dma_bytes);
        const auto& signature=image.init[image.paging_split+1];const auto& data=image.init[image.paging_split+2];
        for(unsigned i=0;i<signature.size;++i)memory[dma_bytes+i]=signature.data[i];
        for(unsigned i=0;i<data.size;++i)memory[dma_bytes+4096+i]=data.data[i];
        uint8_t request[144]{};store32(request,0x300|last_pages);store32(request+4,15);store32(request+8,blocks);
        store32(request+12,(uint32_t)((physical+dma_bytes)>>12));
        for(unsigned i=0;i<blocks;++i)store32(request+16+i*4,(uint32_t)((physical+dma_bytes+4096+i*32768)>>12));
        io.publish();if(!command(0x4f,1,request,sizeof(request)))return false;
        summary.paging_ready=true;return true;
    }
    bool read_chunk(unsigned section,unsigned offset,unsigned& length,bool& missing,bool optional=false){
        summary.last_section=section;summary.last_offset=offset;missing=false;length=0;
        summary.last_status=summary.reply_bytes=summary.data_bytes=summary.reply_offset=summary.reply_section=summary.reply_error=0;
        uint8_t request[8]{};store16(request+2,(uint16_t)section);store16(request+4,(uint16_t)offset);store16(request+6,chunk_size);
        if(!command(0x88,0,request,sizeof(request)))return false;
        const uint8_t* response=memory+reply_buffer;
        summary.reply_bytes=response_length;
        auto reject=[&](unsigned reason){summary.reply_error=reason;return error(nvm_reply);};
        if(response_length<8)return reject(1);
        unsigned status=le16(response+6);summary.last_status=status;length=le16(response+2);
        summary.data_bytes=length;summary.reply_offset=le16(response);summary.reply_section=le16(response+4);
        // Upstream handles firmware status before interpreting data length.
        // Error replies may retain the requested length without any data.
        // Only the initial optional lookup may fall back on any read error;
        // required sections and errors after partial reads remain failures.
        if(status){
            if(status==1||(optional&&offset==0)){
                missing=offset==0;length=0;
                if(optional&&missing)summary.optional_status=status;
                return true;
            }
            return reject(4);
        }
        if(length>chunk_size)return reject(2);
        // The inner NVM length controls the copy, not the transport payload
        // length. Like upstream iwm, tolerate unused trailing reply bytes.
        // receive() bounds the entire payload to chunk_size+8; require every
        // declared byte to be present and never copy the trailing bytes.
        if(length>response_length-8)return reject(3);
        if(summary.reply_offset!=offset)return reject(5);
        // Upstream iwm/iwlwifi do not validate the returned type field. The
        // 8265 can return extra bits here despite a successful, complete read.
        // Match the serialized request by queue/index/opcode and offset;
        // select the destination from our request, never this reply field.
        return true;
    }
    bool read_section(unsigned section,unsigned slot,bool optional=false,bool header_only=false){
        unsigned offset=0;
        for(;;){unsigned length;bool missing;
            if(!read_chunk(section,offset,length,missing,optional))return false;
            if(missing){if(optional)return true;return error(nvm_invalid);}
            if(length>section_capacity-offset||length>total_capacity-summary.bytes)return error(nvm_limit);
            for(unsigned i=0;i<length;++i)memory[slot*section_capacity+offset+i]=memory[reply_buffer+8+i];
            offset+=length;summary.bytes+=length;section_lengths[slot]=offset;
            if(header_only||length<chunk_size)break;
        }
        if(offset)++summary.sections;else if(!optional)return error(nvm_invalid);
        return true;
    }
    bool parse_configuration(uint8_t* address_out=nullptr){
        const uint8_t* software=memory;const uint8_t* regulatory=memory+section_capacity;
        const uint8_t* phy=memory+2*section_capacity;
        if(section_lengths[0]<10||section_lengths[2]<8)return error(nvm_invalid);
        summary.version=le32(software);unsigned lar_offset=(summary.version<0xe39?0x4c7:0x507)*2;
        if(!summary.version||summary.version==0xffffffffu||section_lengths[1]<lar_offset+2)return error(nvm_invalid);
        uint32_t radio=le32(phy),sku=le32(phy+4);
        summary.tx_antennas=((radio>>24)&15)&((image.phy>>16)&15);
        summary.rx_antennas=((radio>>28)&15)&((image.phy>>20)&15);
        summary.band24=sku&1;summary.band5=sku&2;summary.lar=le16(regulatory+lar_offset)&7;
        if(!summary.tx_antennas||!summary.rx_antennas||!(sku&3)||(le32(software+6)&15)==0)return error(nvm_invalid);
        for(unsigned i=0;i<51;++i)summary.valid_records+=(le16(regulatory+i*2)&1)!=0;
        uint8_t address[6]{};
        if(section_lengths[3]>=8){for(unsigned i=0;i<6;++i)address[i]=memory[3*section_capacity+2+i];summary.address_valid=valid_address(address);}
        if(!summary.address_valid){
            if(!read_section(10,4,false,true)||!lock_mac())return false;
            uint32_t first=prph_read(0xa03080),second=prph_read(0xa03084);
            if(first==0xffffffffu||second==0xffffffffu)return error(mmio_lost);
            address[0]=first>>24;address[1]=first>>16;address[2]=first>>8;address[3]=first;address[4]=second>>8;address[5]=second;
            summary.address_valid=valid_address(address);
            summary.address_from_factory=summary.address_valid;
        }
        if(summary.address_valid&&address_out)for(unsigned i=0;i<6;++i)address_out[i]=address[i];
        // Address bytes never enter Summary, boot logs, the VFS report or disk.
        for(unsigned i=0;i<6;++i)((volatile uint8_t*)address)[i]=0;
        if(!summary.address_valid)return error(nvm_invalid);summary.configuration_valid=true;return true;
    }
    bool read_essential(uint8_t* address_out=nullptr){
        result.stage=nvm_read;
        return read_section(1,0)&&read_section(3,1)&&read_section(12,2)&&read_section(11,3,true)&&parse_configuration(address_out);
    }
    BootResult run(){
        unsigned required=allocation_bytes(image);
        bool good=false;
        if(!required||capacity<required||!memory||!physical||physical>((1ull<<36)-required)){
            result.stage=validating;error(bad_dma);
        }else if(Base::start()&&initialize_commands()&&configure_paging()){
            good=read_essential();
        }
        auto finished=Base::finish(good);
        if(finished.dma_disabled){
            // Published pages stay quarantined; only their private contents are
            // cleared after DMA shutdown has been verified.
            for(unsigned i=0;i<capacity;++i)((volatile uint8_t*)memory)[i]=0;
        }
        return finished;
    }
};
}
#endif
