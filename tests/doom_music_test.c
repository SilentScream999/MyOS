#define DOOM_MUSIC_OPL_ONLY
#include "user/doom/music.c"
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static unsigned char instruments[8+175*36];
int W_CheckNumForName(char*n){return !strcmp(n,"GENMIDI")?0:-1;}
int W_LumpLength(unsigned n){(void)n;return sizeof(instruments);}
void*W_CacheLumpNum(int n,int tag){(void)n;(void)tag;return instruments;}
int doom_sound_music_open(void){return 1;}
void doom_sound_pump(void){}
void doom_io_service(void){}
void doom_sound_report_backend(void){}
static unsigned render(unsigned n){unsigned peak=0;while(n--){int l,r;doom_music_sample(48000,&l,&r);unsigned p=abs(l)+abs(r);if(p>peak)peak=p;}return peak;}
int main(int argc,char**argv){
    memcpy(instruments,"#OPL_II#",8);
    for(unsigned i=0;i<175;++i){unsigned char*d=instruments+8+i*36+4;d[0]=d[7]=1;d[1]=d[8]=0xf2;d[2]=d[9]=0x74;d[5]=24;d[12]=0;}
    CHECK(music_init());
    // Golden DMX register values: middle C, octave offset, half-semitone
    // second-voice detune, pitch wheel, fixed pitch and percussion note 60.
    // These differ from standard MIDI-Hz conversion used by the first port.
    reset_chip(48000);midi[0].volume=127;
    instruments[8+4+12]=55;note_on(0,60,127);
    CHECK(voices[0].freq==0x12b1&&chip.Chan[0].Freq==689&&chip.Chan[0].Octave==4);
    CHECK(chip.Chan[0].Op[1]->OutputLevel==0); // Stored carrier TL is replaced.
    reset_chip(48000);midi[0].volume=127;note_on(0,60,64);
    CHECK(chip.Chan[0].Op[1]->OutputLevel==19*4);
    instruments[8]=4;instruments[10]=160;
    instruments[8+4+14]=instruments[8+20+14]=244;
    instruments[8+4+15]=instruments[8+20+15]=255;
    reset_chip(48000);note_on(0,60,100);
    CHECK(voices[0].freq==0x0eb1&&voices[1].freq==0x0ec5);
    event(&(Event){.type=0xe0,.ch=0,.a=0,.b=96});CHECK(voices[0].freq==0x0eda);
    instruments[8]=1;instruments[11]=60;reset_chip(48000);note_on(0,20,100);CHECK(voices[0].freq==0x12b1);
    instruments[8]=0;instruments[8+4+14]=instruments[8+4+15]=0;
    reset_chip(48000);note_on(9,35,100);note_on(9,81,100);
    CHECK(voices[0].freq==0x12b1&&voices[1].freq==0x12b1);
    instruments[8+4+12]=0;
    /* MUS: piano on, 140 ticks, off, 1 tick, end. */
    unsigned char mus[]={ 'M','U','S',26,10,0,16,0,1,0,0,0,0,0,0,0,0x90,0xbc,100,0x81,12,0x80,60,1,0x60,0 };
    void*h=register_song(mus,sizeof(mus));CHECK(h);play_song(h,0);CHECK(render(12000)>100&&doom_music_notes>0);
    uint64_t before=frame;pause_song();CHECK(render(500)==0&&frame==before&&is_playing());resume_song();CHECK(render(1000)>0);
    set_volume(0);CHECK(render(1000)==0);set_volume(127);CHECK(render(1000)>0);
    render(48000);CHECK(!is_playing());play_song(h,1);render(100000);CHECK(is_playing());unregister_song(h);CHECK(!is_playing());
    /* Type 1 MIDI: tempo on track 0; running status, sustain, program,
       pitch, pan and percussion on track 1. */
    unsigned char mid[]={ 'M','T','h','d',0,0,0,6,0,1,0,2,0,96,
        'M','T','r','k',0,0,0,11,0,255,81,3,7,161,32,96,255,47,0,
        'M','T','r','k',0,0,0,37,0,0xc0,5,0,0xb0,64,127,0,0x90,60,100,0,64,90,
        0,0x99,35,100,48,0xe0,0,80,0,0xb0,10,0,0,64,0,48,0x80,60,0,0,255,47,0 };
    /* Track sizes intentionally computed from the fixture boundaries below. */
    mid[21]=11;mid[40]=(unsigned char)(sizeof(mid)-41);
    h=register_song(mid,sizeof(mid));CHECK(h);Song*s=h;CHECK(s->duration==500000);play_song(h,0);CHECK(render(16000)>100);render(16000);CHECK(!is_playing());unregister_song(h);
    unsigned char tempo[]={ 'M','T','h','d',0,0,0,6,0,0,0,1,0,96,
        'M','T','r','k',0,0,0,26,0,0xb0,10,0,0,0x90,60,100,
        0,255,81,3,7,161,32,96,255,81,3,3,208,144,96,255,47,0 };
    h=register_song(tempo,sizeof(tempo));CHECK(h&&((Song*)h)->duration==750000);play_song(h,0);
    unsigned lp=0,rp=0;for(unsigned i=0;i<5000;++i){int l,r;doom_music_sample(48000,&l,&r);if((unsigned)abs(l)>lp)lp=abs(l);if((unsigned)abs(r)>rp)rp=abs(r);}
    CHECK(lp>100&&rp==0);unregister_song(h);
    unsigned char silent[]={ 'M','T','h','d',0,0,0,6,0,0,0,1,0,96,'M','T','r','k',0,0,0,4,96,255,47,0 };
    h=register_song(silent,sizeof(silent));CHECK(h);play_song(h,0);CHECK(!render(30000)&&!is_playing());unregister_song(h);
    for(unsigned n=0;n<sizeof(mus)-2;++n){h=register_song(mus,n);CHECK(!h);}
    unsigned char broken[sizeof(mid)];for(unsigned n=0;n<sizeof(mid);++n){memcpy(broken,mid,sizeof(mid));broken[n]^=255;h=register_song(broken,sizeof(broken));if(h)unregister_song(h);}
    for(unsigned n=0;n<sizeof(mid);++n){h=register_song(mid,n);if(h)unregister_song(h);}
    /* Optional real IWAD: validate every MUS/MIDI lump and render each song. */
    if(argc>1){FILE*f=fopen(argv[1],"rb");CHECK(f);fseek(f,0,SEEK_END);long bytes=ftell(f);CHECK(bytes>12);fseek(f,0,SEEK_SET);unsigned char*wad=malloc(bytes);CHECK(wad&&fread(wad,1,bytes,f)==(size_t)bytes);fclose(f);
        unsigned count=wad[4]|wad[5]<<8|wad[6]<<16|(unsigned)wad[7]<<24,dir=wad[8]|wad[9]<<8|wad[10]<<16|(unsigned)wad[11]<<24;CHECK(dir<bytes&&count<((unsigned)bytes-dir)/16+1);
        unsigned songs=0;for(unsigned i=0;i<count;++i){unsigned char*e=wad+dir+i*16;unsigned pos=e[0]|e[1]<<8|e[2]<<16|(unsigned)e[3]<<24,n=e[4]|e[5]<<8|e[6]<<16|(unsigned)e[7]<<24;CHECK(pos<=(unsigned)bytes&&n<=(unsigned)bytes-pos);
            if(!memcmp(e+8,"GENMIDI",7)){CHECK(n>=sizeof(instruments));memcpy(instruments,wad+pos,sizeof(instruments));}}
        for(unsigned i=0;i<count;++i){unsigned char*e=wad+dir+i*16;unsigned pos=e[0]|e[1]<<8|e[2]<<16|(unsigned)e[3]<<24,n=e[4]|e[5]<<8|e[6]<<16|(unsigned)e[7]<<24;
            if(n>=14&&(!memcmp(wad+pos,"MUS\x1a",4)||!memcmp(wad+pos,"MThd",4))){h=register_song(wad+pos,n);CHECK(h);play_song(h,0);CHECK(render(96000)>0);unregister_song(h);++songs;}}
        CHECK(songs>0);printf("PASS: %u real IWAD songs parsed and rendered\n",songs);free(wad);
    }
    shutdown_music();puts("PASS: MUS/MIDI tempo, looping, pause, volume, malformed tracks and OPL PCM");return 0;
}
