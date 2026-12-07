/* Bounded MUS/SMF sequencer and GENMIDI -> Opal OPL3 synthesis.
 * GPL-2.0-or-later. No host audio, external soundfont, or floating point. */
#include "libc/doom_libc.h"
#include "i_sound.h"
#include "w_wad.h"
#include "z_zone.h"
#include "music.h"
#include "dmx_tables.h"
#include "gm.h"
#include "../../third_party/opal/opal.h"

#define MAX_EVENTS 65536
typedef struct { uint64_t time; unsigned value; unsigned char type,ch,a,b; } Event;
typedef struct { unsigned count; uint64_t duration; Event *events; } Song;
typedef struct { const unsigned char *p,*end; int bad; } Reader;
static unsigned read_byte(Reader *r){if(r->p==r->end){r->bad=1;return 0;}return *r->p++;}
static unsigned be(Reader*r,unsigned n){unsigned v=0;while(n--)v=v*256+read_byte(r);return v;}
static unsigned vlq(Reader*r){unsigned v=0;for(int i=0;i<4;++i){unsigned b=read_byte(r);v=v*128+(b&127);if(!(b&128))return v;}r->bad=1;return 0;}
static unsigned le(const unsigned char*p){return p[0]|p[1]<<8;}
static int append(Song*s,uint64_t t,unsigned type,unsigned ch,unsigned a,unsigned b,unsigned value){
    if(s->count==MAX_EVENTS)return 0;
    s->events[s->count++]=(Event){t,value,type,ch,a,b};
    if(!(s->count&255))doom_io_service();return 1;
}
/* Stable merge sort: equal-time program/controller events retain file order. */
static int sort_events(Song*s){
    if(s->count<2)return 1;
    Event *tmp=malloc(s->count*sizeof(Event));if(!tmp)return 0;
    for(unsigned width=1;width<s->count;width*=2){
        for(unsigned lo=0;lo<s->count;lo+=2*width){unsigned mid=lo+width,hi=lo+2*width;
            if(mid>s->count)mid=s->count;if(hi>s->count)hi=s->count;
            unsigned a=lo,b=mid,k=lo;while(a<mid||b<hi)tmp[k++]=(b==hi||(a<mid&&s->events[a].time<=s->events[b].time))?s->events[a++]:s->events[b++];
        }memcpy(s->events,tmp,s->count*sizeof(Event));doom_io_service();
    }free(tmp);return 1;
}
static int parse_mus(Song*s,const unsigned char*p,unsigned len){
    if(len<16)return 0;unsigned begin=le(p+6),size=le(p+4);
    if(begin<16||begin>len||size>len-begin||le(p+8)>15||16u+2u*le(p+12)>begin)return 0;
    Reader r={p+begin,p+begin+size,0};uint64_t tick=0;unsigned vel[16];for(int i=0;i<16;++i)vel[i]=127;
    static const unsigned controls[]={0,32,1,7,10,11,91,93,64,67,120,123,126,127,121};
    while(r.p<r.end&&!r.bad){unsigned d=read_byte(&r),ch=d&15,type=(d>>4)&7,a=0,b=0;
        if(ch==15)ch=9;else if(ch>=9)++ch;
        if(type==6){s->duration=tick*1000000/140;return !r.bad&&s->duration>0;}
        if(type==0){a=read_byte(&r);if(a>127)return 0;type=0x80;}
        else if(type==1){a=read_byte(&r);if(a&128){vel[ch]=read_byte(&r);if(vel[ch]>127)return 0;}a&=127;b=vel[ch];type=0x90;}
        else if(type==2){unsigned v=read_byte(&r)*64;a=v&127;b=v>>7;type=0xe0;}
        else if(type==3){a=read_byte(&r);if(a<10||a>14)return 0;a=controls[a];type=0xb0;}
        else if(type==4){a=read_byte(&r);b=read_byte(&r);if(a>9||b>127)return 0;if(!a){a=b;b=0;type=0xc0;}else{a=controls[a];type=0xb0;}}
        else return 0;
        if(r.bad||!append(s,tick*1000000/140,type,ch,a,b,0))return 0;
        if(d&128)tick+=vlq(&r);
    }return 0;
}
static int parse_midi(Song*s,const unsigned char*p,unsigned len){
    Reader r={p+4,p+len,0};unsigned header=be(&r,4);if(header<6||header>len-8)return 0;
    unsigned format=be(&r,2),tracks=be(&r,2),division=be(&r,2);
    if(format>1||!tracks||tracks>64||(!format&&tracks!=1)||!division||(division&0x8000))return 0;
    r.p=p+8+header;uint64_t end_tick=0;
    for(unsigned tr=0;tr<tracks;++tr){
        if(r.end-r.p<8||memcmp(r.p,"MTrk",4))return 0;r.p+=4;unsigned n=be(&r,4);if(n>(unsigned)(r.end-r.p))return 0;
        Reader t={r.p,r.p+n,0};r.p+=n;uint64_t tick=0;unsigned running=0;int ended=0;
        while(t.p<t.end&&!t.bad){tick+=vlq(&t);unsigned status=read_byte(&t),a=0,b=0;
            if(status<128){if(!running)return 0;--t.p;status=running;}
            if(status==255){unsigned meta=read_byte(&t),size=vlq(&t);running=0;if(size>(unsigned)(t.end-t.p))return 0;
                if(meta==0x51){if(size!=3)return 0;unsigned tempo=(t.p[0]<<16)|(t.p[1]<<8)|t.p[2];if(!tempo||!append(s,tick,255,0,0,0,tempo))return 0;}
                t.p+=size;if(meta==0x2f){if(size)return 0;ended=1;break;}
            }else if(status==0xf0||status==0xf7){running=0;unsigned size=vlq(&t);if(size>(unsigned)(t.end-t.p))return 0;t.p+=size;}
            else {if(status>=0xf0)return 0;running=status;unsigned type=status&0xf0;a=read_byte(&t);if(type!=0xc0&&type!=0xd0)b=read_byte(&t);if(a>127||b>127)return 0;
                if(!append(s,tick,type,status&15,a,b,0))return 0;}
        }if(t.bad||!ended)return 0;if(tick>end_tick)end_tick=tick;
    }
    if(!sort_events(s))return 0;
    uint64_t prev=0,us=0,remainder=0;unsigned tempo=500000;
    for(unsigned i=0;i<s->count;++i){Event*e=s->events+i;uint64_t tick=e->time;
        uint64_t scaled=(tick-prev)*tempo+remainder;us+=scaled/division;remainder=scaled%division;prev=tick;e->time=us;
        if(e->type==255)tempo=e->value;
    }s->duration=us+((end_tick-prev)*tempo+remainder)/division;return s->duration>0;
}

static Opal chip;
static const unsigned char *bank;
static Song *current;
static unsigned cursor,music_volume=100,chip_rate;
static uint64_t frame;
static int looping,paused,active;
static int gm_loaded;
static short gm_pcm[128];static unsigned gm_at,gm_count;
const char*doom_music_backend(void){return gm_loaded?"General MIDI (TimGM6mb)":"OPL3 (GENMIDI)";}
unsigned doom_music_notes,doom_music_peak,doom_music_songs;
typedef struct {unsigned program,volume,expression,pan,sustain,bend;} MidiChannel;
typedef struct {int used,held;unsigned channel,key,velocity,instrument,part,age,freq;} Voice;
static MidiChannel midi[16];static Voice voices[18];static unsigned age;
static const unsigned slots[]={0,1,2,8,9,10,16,17,18};
static void reg(unsigned r,unsigned v){Opal_Port(&chip,r,v);}
static unsigned vr(unsigned i,unsigned r){return (i>=9?256:0)+r+i%9;}
static void release(unsigned i){reg(vr(i,0xb0),voices[i].freq>>8);voices[i].used=0;}
static void reset_chip(unsigned rate){
    memset(&chip,0,sizeof(chip));Opal_Init(&chip,rate);chip_rate=rate;reg(0x105,1);reg(1,0x20);reg(0xbd,0);
    memset(voices,0,sizeof(voices));age=0;
    for(int i=0;i<16;++i)midi[i]=(MidiChannel){0,100,127,64,0,8192};
    gm_at=gm_count=0;if(gm_loaded)doom_gm_reset(rate);
}
static void voice_volume(unsigned i){
    Voice*v=voices+i;MidiChannel*c=midi+v->channel;const unsigned char*d=bank+8+36*v->instrument+4+16*v->part;
    unsigned op=slots[i%9]+(i>=9?256:0);
    unsigned channel_volume=c->volume*c->expression/127;
    unsigned full_volume=(volume_mapping_table[v->velocity]*2*(volume_mapping_table[channel_volume]+1))>>9;
    // DMX replaces the carrier's stored TL with the note/channel volume.
    // Adding its stored TL changes instrument balance, especially percussion.
    unsigned level=63-full_volume;reg(op+3+0x40,(d[11]&192)|level);
    if(d[6]&1){unsigned mod=d[5]&63;if(mod<level)mod=level;reg(op+0x40,(d[4]&192)|mod);}
    unsigned pan=c->pan<32?0x10:c->pan>95?0x20:0x30;reg(vr(i,0xc0),(d[6]&15)|pan);
}
static void frequency(unsigned i){
    Voice*v=voices+i;const unsigned char*inst=bank+8+36*v->instrument;const unsigned char*d=inst+4+16*v->part;
    int note=(le(inst)&1)?inst[3]:(v->channel==9?60:(int)v->key)+(int16_t)le(d+14);
    // GENMIDI offsets target DMX's frequency curve, not standard MIDI Hz.
    // Preserve octave wrapping and the original driver's low-note behavior.
    while(note<0)note+=12;while(note>95)note-=12;
    int index=64+32*note+(int)(midi[v->channel].bend>>7)-64;
    if(v->part)index+=(inst[2]/2)-64;if(index<0)index=0;
    if(index<284)v->freq=frequency_curve[index];
    else{unsigned octave=(index-284)/384;if(octave>7)octave=7;v->freq=frequency_curve[284+(index-284)%384]|(octave<<10);}
    reg(vr(i,0xa0),v->freq&255);reg(vr(i,0xb0),(v->freq>>8)|32);
}
static void note_on(unsigned ch,unsigned key,unsigned velocity){
    if(ch==9&&(key<35||key>81))return;
    unsigned instrument=ch==9?128+key-35:midi[ch].program;const unsigned char*inst=bank+8+36*instrument;
    unsigned parts=(le(inst)&4)?2:1;
    for(unsigned part=0;part<parts;++part){
        unsigned i=0;for(;i<18&&voices[i].used;++i){}if(i==18){i=0;for(unsigned j=1;j<18;++j)if(voices[j].age<voices[i].age)i=j;}release(i);
        voices[i]=(Voice){1,0,ch,key,velocity,instrument,part,++age,0};
        const unsigned char*d=inst+4+16*part;unsigned op=slots[i%9]+(i>=9?256:0);
        for(unsigned j=0;j<2;++j){const unsigned char*o=d+(j?7:0);unsigned s=op+(j?3:0);
            reg(s+0x20,o[0]);reg(s+0x60,o[1]);reg(s+0x80,o[2]);reg(s+0xe0,o[3]&7);reg(s+0x40,(o[4]&192)|(o[5]&63));}
        voice_volume(i);frequency(i);
    }++doom_music_notes;
}
static void event(Event*e){
    unsigned ch=e->ch,a=e->a,b=e->b;MidiChannel*c=midi+ch;
    if(gm_loaded){doom_gm_event(e->type,ch,a,b);if(e->type==0x90&&b)++doom_music_notes;return;}
    if(e->type==0x90&&b){note_on(ch,a,b);return;}
    if(e->type==0x80||e->type==0x90){for(unsigned i=0;i<18;++i)if(voices[i].used&&voices[i].channel==ch&&voices[i].key==a){if(c->sustain)voices[i].held=1;else release(i);}return;}
    if(e->type==0xc0)c->program=a;
    if(e->type==0xe0){c->bend=a+(b<<7);for(unsigned i=0;i<18;++i)if(voices[i].used&&voices[i].channel==ch)frequency(i);}
    if(e->type!=0xb0)return;
    if(a==7)c->volume=b;if(a==11)c->expression=b;if(a==10)c->pan=b;
    if(a==64){c->sustain=b>=64;if(!c->sustain)for(unsigned i=0;i<18;++i)if(voices[i].used&&voices[i].channel==ch&&voices[i].held)release(i);}
    if(a==120||a==123||a==126||a==127){for(unsigned i=0;i<18;++i)if(voices[i].used&&voices[i].channel==ch){if(a!=120&&c->sustain)voices[i].held=1;else release(i);}}
    if(a==121){c->expression=127;c->bend=8192;c->sustain=0;for(unsigned i=0;i<18;++i)if(voices[i].used&&voices[i].channel==ch){if(voices[i].held)release(i);else frequency(i);}}
    for(unsigned i=0;i<18;++i)if(voices[i].used&&voices[i].channel==ch)voice_volume(i);
}
static boolean music_init(void){
    int lump=W_CheckNumForName("GENMIDI");if(lump<0||W_LumpLength(lump)<8+175*36)return false;
    const unsigned char*p=W_CacheLumpNum(lump,PU_STATIC);if(memcmp(p,"#OPL_II#",8))return false;
    if(!doom_sound_music_open())return false;bank=p;gm_loaded=doom_gm_init();doom_sound_report_backend();return true;
}
static void stop_song(void){active=0;current=NULL;paused=0;if(chip_rate)for(unsigned i=0;i<18;++i)release(i);}
static void shutdown_music(void){stop_song();doom_gm_close();gm_loaded=0;bank=NULL;}
static void set_volume(int v){music_volume=v<0?0:v>127?127:v;}
static void pause_song(void){paused=1;}
static void resume_song(void){paused=0;}
static void *register_song(void*data,int len){
    if(!data||len<14||len>512*1024)return NULL;
    Song*s=calloc(1,sizeof(*s));if(!s)return NULL;s->events=malloc(MAX_EVENTS*sizeof(Event));if(!s->events){free(s);return NULL;}
    int ok=!memcmp(data,"MUS\x1a",4)?parse_mus(s,data,len):!memcmp(data,"MThd",4)?parse_midi(s,data,len):0;
    if(!ok){free(s->events);free(s);return NULL;}
    if(!s->count){free(s->events);s->events=NULL;}
    else{Event*small=realloc(s->events,s->count*sizeof(Event));if(small)s->events=small;}return s;
}
static void unregister_song(void*h){if(!h)return;if(current==h)stop_song();Song*s=h;free(s->events);free(s);}
static void play_song(void*h,boolean loop){stop_song();if(!bank||!h)return;current=h;looping=loop;frame=cursor=0;reset_chip(chip_rate?chip_rate:48000);active=1;++doom_music_songs;}
static boolean is_playing(void){return active;}
static void poll_music(void){doom_sound_pump();}
int doom_music_active(void){return active;}
void doom_music_sample(int rate,int*left,int*right){
    *left=*right=0;if(!active||paused||!bank)return;
    if(chip_rate!=(unsigned)rate)reset_chip(rate);
    uint64_t us=frame*1000000/(unsigned)rate;
    if(us>=current->duration){if(!looping){stop_song();return;}frame=cursor=0;reset_chip(rate);us=0;}
    while(cursor<current->count&&current->events[cursor].time<=us)event(current->events+cursor++);
    int16_t out[2];
    if(gm_loaded){
        if(gm_at==gm_count){unsigned n=64;
            if(cursor<current->count){uint64_t next=(current->events[cursor].time*(unsigned)rate+999999)/1000000;
                if(next>frame&&next-frame<n)n=next-frame;}
            doom_gm_render(gm_pcm,n);gm_at=0;gm_count=n;
        }out[0]=gm_pcm[2*gm_at];out[1]=gm_pcm[2*gm_at+1];++gm_at;
    }else Opal_Sample(&chip,&out[0],&out[1]);++frame;
    *left=out[0]*(int)music_volume/127;*right=out[1]*(int)music_volume/127;
    unsigned peak=abs(*left);if(peak>doom_music_peak)doom_music_peak=peak;
}
static snddevice_t music_devices[]={SNDDEVICE_SB,SNDDEVICE_ADLIB,SNDDEVICE_GENMIDI};
music_module_t DG_music_module={music_devices,3,music_init,shutdown_music,set_volume,pause_song,resume_song,register_song,unregister_song,play_song,stop_song,is_playing,poll_music};
void I_InitTimidityConfig(void){}
