#pragma once
#include "gpu_cmds.h"
#include "../core/avc.h"

// Fixed Kaby Lake MFX long-format test. No file or userspace input.
// Packet fields follow Intel media-driver's mhw_vdbox_mfx_hwcmd_g9_kbl.
namespace avc_probe {
constexpr unsigned page=4096, scratch=WYZ_AVC_MAX+page, output=scratch+4*16*page;
constexpr unsigned surface=1920*1088*3/2, mv=output+2*surface, bytes=mv+2*128*page;
struct Picture {
    unsigned w,h,frame;
    unsigned destination=0,reference=0;
    unsigned count()const{return w*h/256;}
    unsigned pitch()const{return (w+127)&~127u;}
    unsigned uv()const{return (h+31)&~31u;}
    unsigned dst()const{return destination?destination:output+(frame&1)*surface;}
    bool valid()const{return w&&h&&w<=1920&&h<=1088&&!(w%16)&&!(h%16)&&frame<16;}
};
// Intel Y tiles contain eight 16-byte columns, each 32 rows tall.
// Copy four adjacent rows per cache line where possible, including partial tiles.
inline void detile(uint8_t* dst,const uint8_t* image,Picture pic){
    const unsigned pitch=pic.pitch();
    for(unsigned plane=0;plane<2;++plane){
        const unsigned rows=pic.h>>plane;
        const uint8_t* base=image+(plane?pic.uv()*pitch:0);
        for(unsigned y=0;y<rows;y+=32){
            unsigned n=rows-y<32?rows-y:32;
            for(unsigned x=0;x<pic.w;x+=16){
                auto* src=base+y*pitch+x*32;
                auto* out=dst+y*pic.w+x;
                // The kernel builds at -O0 without SIMD. Walk a whole tile
                // column in registers instead of recomputing 195,840 offsets.
                unsigned rows_left=n;
                asm volatile(
                    "1: movq (%[src]), %%rax\n\t"
                    "movq 8(%[src]), %%rdx\n\t"
                    "movq %%rax, (%[dst])\n\t"
                    "movq %%rdx, 8(%[dst])\n\t"
                    "addq $16, %[src]\n\t"
                    "addq %[stride], %[dst]\n\t"
                    "decl %[left]\n\t"
                    "jnz 1b"
                    : [src] "+&r"(src), [dst] "+&r"(out), [left] "+&r"(rows_left)
                    : [stride] "r"((uint64_t)pic.w)
                    : "rax","rdx","memory","cc");
            }
        }
        dst+=rows*pic.w;
    }
}
// One CAVLC I16x16 DC block with a positive coefficient. The remaining
// macroblocks predict that reconstructed value with zero residual. P slices
// copy the previous picture with a single mb_skip_run. Both headers end
// on a byte boundary (P uses slice_qp_delta +1).
inline unsigned compressed(uint8_t* p,Picture pic){
    if(!pic.valid())return 0;
    unsigned bits=0;
    auto put=[&](unsigned v,unsigned n){
        while(n--){
            if(!(bits&7))p[bits/8]=0;
            p[bits/8]|=((v>>n)&1)<<(7-(bits&7));++bits;
        }
    };
    if(!pic.frame){
        put(0x65b84a,24);put(0x135,11); // 00100 1 1 01 0 1
        for(unsigned i=1;i<pic.count();++i)put(0x27,8);
    }else{
        put(0x41,8);put(7,3);put(pic.frame,4);put(0x12,9);
        unsigned code=pic.count()+1,n=32-__builtin_clz(code);
        put(code,2*n-1);
    }
    put(1,1);return (bits+7)/8;
}
inline unsigned check_picture(const uint8_t* image,Picture pic){
    unsigned bad=0;
    for(unsigned y=0;y<pic.h+pic.h/2;++y){
        unsigned row=y<pic.h?y:pic.uv()+y-pic.h;
        for(unsigned x=0;x<pic.w;x+=16){
            unsigned off=(row/32)*pic.pitch()*32+(x/128)*page+(x%128)*32+(row%32)*16;
            for(unsigned k=0;k<16;++k)bad+=image[off+k]!=(y<pic.h?129:128);
        }
    }
    return bad;
}
// Baseline IDR, POC type 2, QP 26, deblocking disabled, one I_PCM MB.
// Long format supplies SPS/PPS and slice header fields as picture commands.
inline void fixture(uint8_t* p){
    p[0]=0x65;p[1]=0xb8;p[2]=0x4a;p[3]=0x0d;p[4]=0;
    for(unsigned i=0;i<256;++i)p[5+i]=16+i%220;
    for(unsigned i=0;i<64;++i){p[261+i]=64+i;p[325+i]=192-i;}
    p[389]=0x80;
}
// A 128-byte pitch Y tile holds 32 rows in 16-byte columns.
inline unsigned check(const uint8_t* p){
    unsigned bad=0;
    for(unsigned i=0;i<256;++i)bad+=p[i]!=16+i%220;
    for(unsigned i=0;i<64;++i){
        bad+=p[page+2*i]!=64+i;
        bad+=p[page+2*i+1]!=192-i;
    }
    return bad;
}
inline bool emit(GpuRing& r,uint32_t base,Picture pic={16,16,0},unsigned length=390,const WyzAvc* job=nullptr){
    unsigned words=pic.frame?318:308;
    if(!pic.valid()||!length||length>scratch||(base&4095)||base>UINT32_MAX-bytes||r.size<4096||
       !gpu_ring_reserve(&r,words))return false;
    unsigned start=r.tail;
    auto packet=[&](unsigned header){
        auto* p=r.cpu+r.tail/4;
        gpu_emit(&r,header);
        for(unsigned i=1;i<(header&0xff)+2;++i)gpu_emit(&r,0);
        return p;
    };
    bool filter=job && job->filter;
    auto* p=packet(0x70000003);p[1]=filter?0x20202:0x20102;
    p=packet(0x70010004);p[2]=((pic.h-1)<<18)|((pic.w-1)<<4);
    p[3]=0x48000003|((pic.pitch()-1)<<3);p[4]=pic.uv();p[5]=pic.uv();
    p=packet(0x70020042);p[filter?4:1]=base+pic.dst();p[13]=base+scratch;p[16]=base+scratch+16*page;
    unsigned prev=1-(pic.frame&1);
    for(unsigned i=0;i<16;++i)p[19+2*i]=base+(pic.reference?pic.reference:output+prev*surface);
    p=packet(0x70030018);p[1]=base;p[4]=base+scratch-page;
    p=packet(0x70040008);p[1]=base+scratch+32*page;p[4]=base+scratch+48*page;
    p=packet(0x71250008);p[1]=1; // no picture ID remapping
    p=packet(0x71000013);p[1]=pic.count();p[2]=((pic.h/16-1)<<16)|(pic.w/16-1);
    p[4]=0x414;p[13]=0x01010100;p[14]=0x8008;p[15]=pic.frame<<16;
    if(job){
        p[3]=((job->chroma&31u)*0x01010000u);
        p[4]=0x404|(job->direct<<4)|(job->constrained<<5)|(job->transform8<<3)|(job->cabac<<7);
        p[13]=0x01010100|((job->init_qp-26)&255);
        p[14]=0x8008|((job->log2_frame-4)<<16);
        p[15]=job->number<<16;
    }
    for(unsigned m=0;m<4;++m){
        p=packet(0x70070010);p[1]=m;
        for(unsigned j=0;j<(m<2?12u:16u);++j)p[2+j]=0x10101010;
    }
    p=packet(0x71020045);
    for(unsigned i=0;i<16;++i)p[1+i*2]=base+mv+prev*128*page;
    p[34]=base+mv+(pic.frame&1)*128*page;
    p[69]=pic.frame*2;p[70]=pic.frame*2;
    if(pic.frame){
        p[37]=(pic.frame-1)*2;p[38]=(pic.frame-1)*2;
        p=packet(0x71040008);p[2]=0x80808000;
        for(unsigned i=3;i<10;++i)p[i]=0x80808080;
    }
    p=packet(0x71030009);p[1]=pic.frame?0:2;p[2]=pic.frame?1u<<16:0;
    p[3]=pic.frame?0x081b0000:0x081a0000;p[5]=(pic.h/16)<<16;p[6]=0x80000;
    if(job)p[3]=(job->qp<<16)|(job->cabac_init<<24)|(!filter?1u<<27:0)|(job->alpha&15u)|((job->beta&15u)<<8);
    p=packet(0x71280005);p[1]=length;p[4]=0x30088;
    if(job)p[4]=0x88|(job->bits&7)|((job->bits>>3)<<16);
    gpu_emit(&r,0); // qword alignment
    return r.tail==((start+words*4)&(r.size-1));
}
}
