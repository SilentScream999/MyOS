#ifndef WYZAR_PCM_MIXER_H
#define WYZAR_PCM_MIXER_H
#include <stdint.h>
// Caller serializes access. The hardware service owns timeline advancement;
// producers only append to their own queue. No allocation or device access.
struct PcmMixer {
    static constexpr unsigned clients=8,capacity=65536,frames=256,bytes=frames*4,journal=256;
    struct Client {
        uint32_t owner=0;uint64_t generation=0,written=0,mixed=0,played=0;
        unsigned percent=0;bool muted=false,paused=false,started=false,abandoned=false;
        int16_t samples[capacity/2]{};
        uint64_t queued()const{return written-played;}
        unsigned space()const{return capacity-(unsigned)(written-mixed);}
    } streams[clients]{};
    struct Block {uint64_t start=0;unsigned size=0,credited=0;uint64_t generation[clients]{};unsigned contribution[clients]{};} blocks[journal]{};
    unsigned head=0,tail=0;uint64_t serial=0;
    Client*find(uint32_t pid){for(auto&c:streams)if(c.owner&&c.owner==pid)return &c;return nullptr;}
    unsigned count()const{unsigned n=0;for(auto&c:streams)n+=c.owner!=0;return n;}
    uint32_t first()const{for(auto&c:streams)if(c.owner)return c.owner;return 0;}
    Client*open(uint32_t pid){
        if(!pid||find(pid))return nullptr;
        for(auto&c:streams)if(!c.owner){c.owner=pid;c.generation=++serial;c.written=c.mixed=c.played=0;
            c.percent=100;c.muted=c.paused=c.started=c.abandoned=false;return &c;}return nullptr;
    }
    bool close(uint32_t pid){Client*c=find(pid);if(!c)return false;c->owner=0;return true;}
    unsigned write(Client&c,const int16_t*in,unsigned n){
        if(n>c.space())n=c.space();n&=~3u;
        for(unsigned i=0;i<n/2;++i)c.samples[(c.written/2+i)%(capacity/2)]=in[i];c.written+=n;return n;
    }
    bool available()const{for(auto&c:streams)if(c.owner&&c.started&&!c.paused&&c.written>c.mixed)return true;return false;}
    // Each block records the exact contribution per stream. Silent/starved or
    // paused clients do not advance Played; a reused slot cannot inherit credit.
    unsigned mix(int16_t*out,uint64_t at){
        unsigned next=(head+1)%journal;if(next==tail)return 0;
        unsigned amount=0;for(auto&c:streams)if(c.owner&&c.started&&!c.paused){uint64_t n=c.written-c.mixed;if(n>bytes)n=bytes;if(n>amount)amount=n;}
        if(!amount)return 0;Block&b=blocks[head];b.start=at;b.size=amount;b.credited=0;
        for(unsigned s=0;s<clients;++s){auto&c=streams[s];b.generation[s]=c.generation;b.contribution[s]=0;
            if(c.owner&&c.started&&!c.paused){uint64_t n=c.written-c.mixed;b.contribution[s]=n<amount?n:amount;}}
        for(unsigned i=0;i<amount/2;++i){int32_t sum=0;
            for(unsigned s=0;s<clients;++s){auto&c=streams[s];if(i*2<b.contribution[s]&&!c.muted)sum+=(int32_t)c.samples[(c.mixed/2+i)%(capacity/2)]*(int32_t)c.percent/100;}
            out[i]=sum<-32768?-32768:sum>32767?32767:(int16_t)sum;
        }
        for(unsigned s=0;s<clients;++s)streams[s].mixed+=b.contribution[s];head=next;return amount;
    }
    void advance(uint64_t position){
        while(tail!=head){Block&b=blocks[tail];if(position<=b.start)return;
            unsigned done=position-b.start>b.size?b.size:(unsigned)(position-b.start);done&=~3u;
            for(unsigned s=0;s<clients;++s){auto&c=streams[s];if(c.owner&&c.generation==b.generation[s]){
                unsigned prior=b.credited<b.contribution[s]?b.credited:b.contribution[s];
                unsigned now=done<b.contribution[s]?done:b.contribution[s];c.played+=now-prior;}}
            b.credited=done;if(done<b.size)return;tail=(tail+1)%journal;
        }
    }
    void reset_timeline(){head=tail=0;}
};
#endif
