#pragma once
#include "gb203_shader.h"

namespace nvidia::gr {
constexpr unsigned frame_width=2560, frame_height=1440, frame_stride=vram::display_pitch/4;
static_assert(frame_width*frame_height==vram::pixels && frame_stride*16==vram::span &&
              frame_height*vram::display_pitch==vram::console_end);
constexpr uint32_t pixel(unsigned i,unsigned phase=0) {
    const unsigned r=((i%frame_width)/10+phase)&255, g=((i/frame_width)*8/45-phase)&255;
    return 0xff000000u|(r<<16)|(g<<8)|(255-(r+g)/2);
}

// Read a completed, fenced image while no further work can be submitted.
template<class Window,class IO>
static bool read_frame(Window& w,IO& io,uint64_t root,uint32_t* frame) {
    const auto start=io.cycles(),rate=io.cycles_per_ms();
    if (!frame || rate<1000 || rate>100000000) return false;
    unsigned errors=0,edges=0;
    for (unsigned j=0;j<vram::frame_pages;++j) {
        if (io.expired()) { io.checkpoint("9C frame readback deadline"); return false; }
        auto* page=w.page(vram::frame_base(root)+j*vram::span);
        if (!page) return false;
        for (unsigned k=0;k<vram::span/4;++k) {
            const unsigned i=j*(vram::span/4)+k-vram::margin;
            const uint32_t value=page[k];
            if (i>=vram::pixels) { edges+=value!=guard; continue; }
            frame[i]=value;
            if (value!=pixel(i) && !errors++) {
                io.progress("9C first wrong pixel index:",i);
                io.progress("9C expected:",pixel(i));
                io.progress("9C observed:",value);
            }
        }
    }
    io.progress("9C readback and verification us:",(io.cycles()-start)/(rate/1000));
    io.progress("9C pixels checked:",vram::pixels);
    io.progress("9C wrong pixels:",errors);
    io.progress("9C damaged guard words:",edges);
    return !errors && !edges;
}

// The private boot gradient is never displayed. Check both ends of every
// row and a different pixel in each 64-pixel group on the two passes. Walk
// each PRAMIN page once, including every guard word on the first and last.
template<class Window,class IO>
static bool sample_gradient(Window& w,IO& io,uint64_t root,bool final) {
    const auto start=io.cycles(),rate=io.cycles_per_ms();
    if (rate<1000 || rate>100000000) return false;
    constexpr unsigned words=vram::span/4,step=64;
    static_assert(frame_width%step==0 && words%step==0 && vram::margin%step==0);
    unsigned checked=0;
    for (unsigned page=0;page<vram::frame_pages;++page) {
        if (io.expired()) { io.checkpoint("17B gradient sample deadline"); return false; }
        auto* p=w.page(vram::frame_base(root)+page*vram::span);
        if (!p) return false;
        const unsigned lo=page ? 0 : vram::margin;
        const unsigned hi=page+1==vram::frame_pages ? words-vram::margin : words;
        for (unsigned j=0;j<lo;++j) if (p[j]!=guard) {
            io.progress("17B gradient prefix guard mismatch:",j);
            return false;
        }
        for (unsigned j=hi;j<words;++j) if (p[j]!=guard) {
            io.progress("17B gradient suffix guard mismatch:",j);
            return false;
        }
        for (unsigned j=lo;j<hi;j+=step) {
            const unsigned i=page*words+j-vram::margin;
            const unsigned x=i%frame_width;
            const unsigned offset=1+((i/step*17+(final ? 31 : 0))%(step-2));
            if ((!x && p[j]!=pixel(i)) ||
                (x+step==frame_width && p[j+step-1]!=pixel(i+step-1)) ||
                p[j+offset]!=pixel(i+offset)) {
                io.progress("17B gradient mismatch in group starting at pixel:",i);
                return false;
            }
            checked+=1+(!x)+(x+step==frame_width);
        }
    }
    io.progress(final ? "17B final gradient us:" : "17B initial gradient us:",
                (io.cycles()-start)/(rate/1000));
    io.progress("17B gradient pixels sampled:",checked);
    io.progress("17B gradient guard words checked:",2*vram::margin);
    return !io.expired();
}

// The integrated compositor rendered the entire frozen splash in RAM. Check
// the original scanout before packing that same image for the private banks.
// Never include the console padding or assume a diagnostic desktop is frozen.
template<class Window,class IO>
static bool copy_splash(Window& w,IO& io,const uint32_t* splash,uint32_t* saved) {
    if (!splash || !saved || splash==saved) return false;
    const auto start=io.cycles(),rate=io.cycles_per_ms();
    if (rate<1000 || rate>100000000) return false;
    for (unsigned y=0;y<frame_height;y+=4) {
        if (io.expired()) { io.checkpoint("17B splash deadline"); return false; }
        auto* p=w.page(y*vram::display_pitch);
        if (!p) return false;
        for (unsigned k=0;k<4;++k,p+=frame_stride) {
            const auto* row=splash+(y+k)*frame_stride;
            const unsigned x=(y+k)*197%frame_width;
            if (p[0]!=row[0] || p[x]!=row[x] || p[frame_width-1]!=row[frame_width-1]) {
                io.progress("17B splash mismatch row:",y+k);
                return false;
            }
            // Check the complete spinner, including its antialiased edges.
            if (y+k>=frame_height/2-32 && y+k<frame_height/2+32)
                for (unsigned col=frame_width/2-32;col<frame_width/2+32;++col)
                    if (p[col]!=row[col]) {
                        io.progress("17B splash spinner mismatch row:",y+k);
                        return false;
                    }
            __builtin_memcpy(saved+(y+k)*frame_width,row,frame_width*4);
        }
    }
    io.progress("17B splash verify and pack us:",(io.cycles()-start)/(rate/1000));
    return !io.expired();
}

// Four visible rows per PRAMIN page. Never write padding. Once painting
// starts, always attempt to put the saved rows back, even on timeout.
template<class Window,class IO>
static bool capture(Window& w,IO& io,uint32_t* saved) {
    if (!saved) return false;
    for (unsigned y=0;y<frame_height;y+=4) {
        if (io.expired()) { io.checkpoint("9C snapshot deadline"); return false; }
        auto* p=w.page(y*vram::display_pitch);
        if (!p) return false;
        for (unsigned row=0;row<4;++row)
            for (unsigned x=0;x<frame_width;++x)
                saved[(y+row)*frame_width+x]=p[row*frame_stride+x];
    }
    return true;
}
template<class Window,class IO>
static bool paint(Window& w,IO& io,const uint32_t* src,bool restoring) {
    bool ok=true;
    for (unsigned y=0;y<frame_height;y+=4) {
        if (!restoring && io.expired()) return false;
        auto* p=w.page(y*vram::display_pitch);
        if (!p) return false;
        for (unsigned row=0;row<4;++row)
            for (unsigned x=0;x<frame_width;++x)
                p[row*frame_stride+x]=src[(y+row)*frame_width+x];
        __asm__ volatile("mfence" ::: "memory");
        for (unsigned row=0;row<4;++row) {
            const auto x=(y+row)*197%frame_width;
            if (p[row*frame_stride+x]!=src[(y+row)*frame_width+x]) ok=false;
        }
    }
    return ok;
}

template<class Window,class IO>
static bool preview(Window& w,IO& io,const uint32_t* frame,uint32_t* saved) {
    if (!frame || frame==saved || !capture(w,io,saved)) return false;
    const auto start=io.cycles();
    const bool shown=paint(w,io,frame,false);
    io.progress("9C CPU preview copy and samples us:",(io.cycles()-start)/(io.cycles_per_ms()/1000));
    if (shown) io.hold_strip();
    const bool restored=paint(w,io,saved,true);
    io.progress("9C preview rows sampled OK:",shown);
    io.progress("9C restoration rows sampled OK:",restored);
    return shown && restored;
}
}
