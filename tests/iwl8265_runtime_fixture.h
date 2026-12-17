#pragma once
#include "iwl8265_nvm_fixture.h"
#include "src/net/iwl8265_runtime.h"
namespace rt=fw::runtime;
struct RuntimeIo:NvmIo {
    const fw::Image& operational;bool regular=false;
    unsigned calibration_records=0,replay_count=0,extra_commands=0;
    bool no_complete=false,bad_db=false,incomplete_db=false,bad_regulatory=false,world=false;
    bool warm_first=false,reject_replay=false,early_complete=false,missing_runtime_alive=false,block_runtime=false;
    bool stop_runtime_failure=false,block_calibration=false,short_regulatory=false,no_channels=false,bad_country=false;
    unsigned groups=1,notification_queue=0x80;bool large_record=false,dfs=false;
    RuntimeIo(Pci& p,const fw::Image& image,const fw::Image& run,std::vector<uint8_t>& bytes,uint64_t address):
        NvmIo(p,image,bytes,address),operational(run){
        for(unsigned i=0;i<51;++i)sections[3][i*2]=9;
        error_section=11;error_status=0x100;error_length=2048;
    }
    void packet(unsigned code,unsigned group,unsigned queue,unsigned index,const std::vector<uint8_t>& payload){
        unsigned slot=fw::rx_buffers+produced*4096;assert(payload.size()<=4088);
        memset(memory.data()+slot,0,4096);put(memory,slot,payload.size()+4);
        memory[slot+4]=code;memory[slot+5]=group;memory[slot+6]=index;memory[slot+7]=queue;
        if(!payload.empty())memcpy(memory.data()+slot+8,payload.data(),payload.size());
        produced=(produced+1)&255;nv::store16(memory.data()+fw::rx_status,produced);
    }
    void calibration(){
        if(block_calibration)blocked=true;
        for(unsigned type:{1u,2u,4u,5u}){
            if(incomplete_db&&type==2)continue;
            unsigned count=type>=4?groups:1;
            while(count--){unsigned size=large_record&&type==1?4084:8;
                std::vector<uint8_t> data(4+size,0x71);nv::store16(data.data(),type);
                nv::store16(data.data()+2,bad_db?4000:size);nv::store16(data.data()+4,count);
                packet(0x6b,0,notification_queue,notification_queue==9?memory[nv::command_buffer+2]:0,data);++calibration_records;
            }
        }
        if(!no_complete)packet(4,0,notification_queue,notification_queue==9?memory[nv::command_buffer+2]:0,{});
    }
    uint32_t read(unsigned at){return NvmIo::read(at);}
    void write(unsigned at,uint32_t value){
        if(warm_first&&at==reset&&value==0x80&&resets==2){
            regular=false;current_image=&image;section_index=section_offset=chunk_count=0;
            produced=1;scheduler_ready=false;reject_replay=false;
        }
        if(at==reset&&value==0x80&&resets==(warm_first?4u:2u)){
            regular=true;current_image=&operational;section_index=section_offset=chunk_count=0;produced=1;scheduler_ready=false;
            no_alive=missing_runtime_alive;blocked=block_runtime;
        }
        if(at!=0x460||!(value&255)||memory[nv::command_buffer]==0x4f||memory[nv::command_buffer]==0x88){
            NvmIo::write(at,value);return;
        }
        Io::write(at,value);assert(scheduler_ready&&((value>>8)&255)==9);++extra_commands;
        const uint8_t* command=memory.data()+nv::command_buffer;unsigned code=command[0],index=command[2];
        const uint8_t* descriptor=memory.data()+fw::tx_descriptors+9*fw::tx_ring_bytes+index*128;
        unsigned length=(fw::le16(descriptor+8)>>4)-4;const uint8_t* data=command+4;
        assert(command[1]==0&&command[3]==9);
        std::vector<uint8_t> response;
        if(code==0x98)assert(length==4&&fw::le32(data)==3);
        else if(code==0x6a){assert(length==12&&fw::le32(data)==0x330018);}
        else if(code==0x9b)assert(regular&&length==8&&fw::le32(data)==3&&fw::le32(data+4)==16);
        else if(code==0x6c){unsigned size=large_record&&fw::le16(data)==1?4084:8;assert(regular&&length==size+4&&fw::le16(data+2)==size);++replay_count;}
        else if(code==0xc8){
            assert(regular&&length==28&&fw::le16(data)==0x5a5a&&data[2]==0x10);
            response.resize(16+51*4);put(response,0,0);nv::store16(response.data()+4,world?0x3030:0x4341);put(response,12,51);
            for(unsigned i=0;i<51;++i)put(response,16+i*4,dfs?25:9);
            if(bad_regulatory)put(response,12,52);
            if(short_regulatory)response.resize(8);
            if(no_channels)for(unsigned i=0;i<51;++i)put(response,16+i*4,0);
            if(bad_country)nv::store16(response.data()+4,0x1234);
            if(stop_runtime_failure)pci.reject_stop=true;
        }else assert(false);
        if(code==0x6a&&!regular&&early_complete)calibration();
        packet(code,reject_replay&&code==0x6c?0x40:0,9,index,response);
        if(code==0x6a&&!regular&&!early_complete)calibration();
    }
};
