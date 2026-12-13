#pragma once
#include <stdint.h>
#include "gpu_display.h"
#include "../gui/cursor_shape.h"

namespace gpu_cursor {
constexpr uint32_t control=0x70080,base=0x70084,position=0x70088,live=0x700ac;
constexpr uint32_t mode_mask=0x27, argb64=0x27;
constexpr uint32_t buffer_config=0x7017c, watermark0=0x70140;
constexpr uint32_t buffer_fields=0x03ff03ff, wm_enable=1u<<31;
constexpr unsigned display_buffer_blocks=896-4;
constexpr unsigned size=64, stride=65536, images=9, bytes=images*stride;
constexpr unsigned crosshair=7,hidden=8;

static inline unsigned image(unsigned edges,uint8_t buttons){
    // Default arrow (three button colors), horizontal and vertical resize,
    // then the two diagonals and selection crosshair. Last is transparent.
    if(edges==CURSOR_CROSSHAIR)return crosshair;
    if(!edges)return (buttons&1)?1:(buttons&2)?2:0;
    if(!(edges&12))return 3;
    if(!(edges&3))return 4;
    return edges==5||edges==10?5:6;
}

static inline uint32_t encode_position(int x,int y){
    auto axis=[](int coordinate){
        return coordinate<0?0x8000u|(uint32_t)-coordinate:(uint32_t)coordinate;
    };
    return (axis(y)<<16)|axis(x);
}

template<class Read>
static bool find_pipe(Read read,uint64_t framebuffer,unsigned width,unsigned height,
                      unsigned pitch,GpuDisplayPlane& plane){
    if(!gpu_find_display_plane(read,framebuffer,width,height,pitch,&plane)||plane.plane!=0)return false;
    // Limit the takeover to a single unscaled firmware output.
    for(unsigned pipe=0;pipe<3;++pipe){
        unsigned offset=pipe*0x1000;
        if(read(control+offset)&mode_mask)return false;
        for(unsigned n=0;n<3;++n){
            uint32_t reg=0x70180+offset+n*0x100;
            if(reg!=plane.control&&(read(reg)&(1u<<31)))return false;
        }
    }
    unsigned offset=plane.pipe*0x1000;
    return read(0x6001c+offset)==((width-1)<<16|(height-1)) &&
           !(read(0x700a0+offset)&(1u<<31));
}

struct DisplayBuffer {
    unsigned first,last;
    bool valid()const{return first<=last&&last<display_buffer_blocks;}
    bool overlaps(DisplayBuffer other)const{return first<=other.last&&last>=other.first;}
};

static inline DisplayBuffer decode_buffer(uint32_t value){
    return value&~buffer_fields?DisplayBuffer{1,0}:DisplayBuffer{value&1023,value>>16};
}

struct BufferPlan {
    uint32_t config=0,watermark=0;
    uint32_t rejected_register=0,rejected_value=0;
};

template<class Read>
static BufferPlan plan_buffer(Read read,unsigned pipe){
    unsigned offset=pipe*0x1000;
    uint32_t primary_reg=0x7027c+offset;
    uint32_t primary=read(primary_reg);
    auto output=decode_buffer(primary);
    auto reject=[](uint32_t reg,uint32_t value){
        return BufferPlan{0,0,reg,value};
    };
    if(!primary||!output.valid())return reject(primary_reg,primary);

    uint32_t config=read(buffer_config+offset);
    uint32_t watermark=read(watermark0+offset);
    // Snapshot only the cursor's watermarks. find_pipe() already verified
    // that just one linear RGB plane is enabled, so disabled-plane and
    // unused NV12 buffer registers do not describe scanout fetches.
    unsigned blocks_needed=0;
    uint32_t limiting_reg=watermark0+offset,limiting_value=watermark;
    auto measure=[&](uint32_t reg,uint32_t value){
        unsigned blocks=value&0x1fff;
        if(!blocks||blocks>=display_buffer_blocks)return false;
        if(blocks>=blocks_needed){
            blocks_needed=blocks+1;
            limiting_reg=reg;
            limiting_value=value;
        }
        return true;
    };
    if(!config)watermark|=wm_enable;
    if(!(watermark&wm_enable)||!measure(watermark0+offset,watermark))
        return reject(watermark0+offset,watermark);
    for(unsigned level=1;level<=8;++level){
        // The transition watermark follows the eight normal levels.
        uint32_t reg=(level==8?0x70168:watermark0+4*level)+offset;
        uint32_t value=read(reg);
        if((value&wm_enable)&&!measure(reg,value))return reject(reg,value);
    }

    if(!config){
        unsigned allocation=blocks_needed>32?blocks_needed:32;
        // Leave the primary range intact. Prefer the top of DBUF and use
        // the space below the primary plane when there is more room there.
        unsigned end=display_buffer_blocks;
        if(allocation>display_buffer_blocks-output.last-1)end=output.first;
        if(allocation>end)return reject(limiting_reg,limiting_value);
        config=((end-1)<<16)|(end-allocation);
    }
    auto pointer=decode_buffer(config);
    if(!pointer.valid()||output.overlaps(pointer))return reject(buffer_config+offset,config);
    if(pointer.last-pointer.first+1<blocks_needed)return reject(limiting_reg,limiting_value);
    return {config,watermark};
}

template<class Write>
static void arm(Write write,unsigned offset,uint32_t pos,uint32_t surface){
    // CURBASE arms the position and image update together.
    write(position+offset,pos);
    write(base+offset,surface);
}

struct FirmwareState {
    uint32_t ctl,surface,pos,buffer,watermark;
};

// Return the borrowed cursor registers to firmware before its sleep handoff.
// CURBASE must be written last to arm control/position and the buffer update.
template<class Read,class Write>
static bool restore_firmware(Read read,Write write,unsigned pipe,const FirmwareState& saved){
    unsigned offset=pipe*0x1000;
    if(read(watermark0+offset)!=saved.watermark)write(watermark0+offset,saved.watermark);
    if(read(buffer_config+offset)!=saved.buffer)write(buffer_config+offset,saved.buffer);
    write(control+offset,saved.ctl);
    arm(write,offset,saved.pos,saved.surface);
    return read(base+offset)==saved.surface&&read(position+offset)==saved.pos&&
           read(control+offset)==saved.ctl&&read(buffer_config+offset)==saved.buffer&&
           read(watermark0+offset)==saved.watermark;
}
}
