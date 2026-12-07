#include <cassert>
#include <memory>
#include <algorithm>
#include "src/drivers/pcm_mixer.h"
int main(){
    auto m=std::make_unique<PcmMixer>();auto*a=m->open(10),*b=m->open(20);assert(a&&b&&!m->open(10));
    int16_t x[512],y[512],out[512];std::fill_n(x,512,12000);std::fill_n(y,512,-3000);
    a->started=b->started=true;assert(m->write(*a,x,1024)==1024&&m->write(*b,y,1024)==1024);
    assert(m->mix(out,0)==1024);for(int v:out)assert(v==9000);assert(a->played==0&&a->queued()==1024);
    m->advance(512);assert(a->played==512&&b->played==512);m->advance(1024);assert(a->played==1024&&b->played==1024);
    a->paused=true;m->write(*a,x,1024);m->write(*b,y,1024);assert(m->mix(out,1024)==1024);for(int v:out)assert(v==-3000);
    m->advance(2048);assert(a->queued()==1024&&b->queued()==0);a->paused=false;a->percent=50;b->muted=true;
    m->write(*b,y,1024);assert(m->mix(out,2048)==1024);for(int v:out)assert(v==6000);m->advance(3072);assert(a->queued()==0&&b->queued()==0);
    // One starved stream cannot hold up another; its Played counter freezes.
    auto old=a->played;m->write(*b,y,1024);b->muted=false;assert(m->mix(out,3072)==1024);m->advance(4096);assert(a->played==old);
    // Closing/reopening a slot while old PCM is in flight must not credit it.
    m->write(*a,x,1024);assert(m->mix(out,4096)==1024);assert(m->close(10));auto*c=m->open(30);assert(c==a&&c->played==0);
    m->advance(5120);assert(c->played==0);assert(m->close(20)&&m->count()==1);
    c->started=true;std::fill_n(x,512,30000);auto*d=m->open(40);assert(d);d->started=true;
    m->write(*c,x,1024);m->write(*d,x,1024);assert(m->mix(out,5120)==1024);for(int v:out)assert(v==32767);m->advance(6144);
    std::fill_n(x,512,-30000);m->write(*c,x,1024);m->write(*d,x,1024);assert(m->mix(out,6144)==1024);for(int v:out)assert(v==-32768);m->advance(7168);
    // Raw ring wrap, backpressure and independent short contributions.
    for(int i=0;i<80;++i){m->write(*c,x,1024);assert(m->mix(out,7168+i*1024)==1024);m->advance(8192+i*1024);}
    int16_t large[PcmMixer::capacity/2]{};assert(m->write(*c,large,sizeof(large))==sizeof(large));assert(!m->write(*c,x,1024));
    assert(m->find(30)==c&&!m->find(99));
    for(unsigned p=100;m->count()<PcmMixer::clients;++p)assert(m->open(p));assert(!m->open(999));
    m=std::make_unique<PcmMixer>();a=m->open(1);b=m->open(2);a->started=b->started=true;
    std::fill_n(x,512,12000);std::fill_n(y,512,-3000);
    m->write(*a,x,128);m->write(*b,y,1024);assert(m->mix(out,0)==1024);
    for(unsigned i=0;i<512;++i)assert(out[i]==(i<64?9000:-3000));
    m->advance(128);assert(a->queued()==0&&b->queued()==896);
    m->advance(256);assert(b->queued()==768);m->advance(1024);assert(b->queued()==0);
}
