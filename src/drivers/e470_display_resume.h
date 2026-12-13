// One firmware mode on the ThinkPad E470: Kaby Lake DDI A, eDP transcoder,
// pipe A, primary plane 1. Capture programmable values from this boot.
namespace e470_display {
constexpr uint32_t enable=1u<<31;
constexpr uint32_t aux_ctl=0x64010, aux_data=0x64014, port=0x64000, train=0x64040;
constexpr uint32_t pp=0xc7204, trans=0x6f400, pipe=0x7f008, plane=0x70180;
static const char* stage="unsupported";
static uint32_t read(uint32_t reg){return g_kbl_clock_io.read(reg);}
static void write(uint32_t reg,uint32_t value){g_kbl_clock_io.write(reg,value);(void)read(reg);}
static void update(uint32_t reg,uint32_t mask,uint32_t value){write(reg,(read(reg)&~mask)|(value&mask));}
static bool wait_bits(uint32_t reg,uint32_t mask,uint32_t value,unsigned ms){
    for(unsigned i=0;i<ms;++i){
        uint32_t v=read(reg);
        if(v!=UINT32_MAX&&(v&mask)==value)return true;
        sleep_ms(1);
    }
    return false;
}

// Native AUX transfers of at most four bytes. Retry transient DEFER or
// transport errors; never treat a partial response as sink confirmation.
static bool aux(bool get,unsigned addr,uint8_t* bytes,unsigned len){
    if(!len||len>4)return false;
    uint32_t header=((get?9u:8u)<<28)|(addr<<8)|(len-1);
    for(unsigned attempt=0;attempt<5;++attempt){
        if(!wait_bits(aux_ctl,enable,0,10))return false;
        write(aux_data,header);
        uint32_t payload=0;
        if(!get){
            for(unsigned i=0;i<len;++i)payload|=(uint32_t)bytes[i]<<(24-i*8);
            write(aux_data+4,payload);
        }
        unsigned count=4+(get?0:len);
        write(aux_ctl,0xde000000u|(count<<20)|(31u<<5)|31u);
        if(!wait_bits(aux_ctl,enable,0,15))return false;
        uint32_t status=read(aux_ctl),reply=read(aux_data);
        unsigned size=(status>>20)&31;
        bool complete=get?size==1+len:size==1||(size==2&&((reply>>16)&255)==len);
        if((status&0x52000000)==0x40000000&&(reply>>28)==0&&complete){
            if(get)for(unsigned i=0;i<len;++i){
                unsigned at=i+1;
                bytes[i]=read(aux_data+4*(at/4))>>(24-8*(at%4));
            }
            return true;
        }
        sleep_ms(2);
    }
    return false;
}

static constexpr uint32_t mode_regs[]={
    0x6f000,0x6f004,0x6f008,0x6f00c,0x6f010,0x6f014,0x6f028,
    0x6f030,0x6f034,0x6f040,0x6f044,0x6001c, // eDP timings, M/N, pipe A source
    0x45270,0x7027c,0x70188,0x7018c,0x70190,0x701a4 // line time, DDB, plane geometry
};
template<unsigned N> struct Registers{
    uint32_t values[N];
    void save(uint32_t base){for(unsigned i=0;i<N;++i)values[i]=read(base+4*i);}
    void restore(uint32_t base){for(unsigned i=0;i<N;++i)write(base+4*i,values[i]);}
};
static uint32_t mode[sizeof(mode_regs)/sizeof(mode_regs[0])];
static Registers<20> translations;
static Registers<8> watermarks;
static Registers<3> delays;
static uint32_t pll,route,tx,training,func,config,ctl,surface,panel,pwm,pwm_duty;
static uint8_t link[2],levels[2],coding[2],rate,revision;
static bool saved;
static uint64_t ptes[2048];
static unsigned pages;
static void capture(){
    saved=false;
    if(!native_probe||!display_mapped()||g_igpu.mmio_size<0xc8258||!fb)return;
    tx=read(port);func=read(trans);config=read(pipe);ctl=read(plane);
    surface=read(0x7019c);panel=read(pp);pll=read(0x6c058);route=read(0x6c05c);
    if(tx!=0x84000003||func!=0x82200002||config!=0xc0000000||ctl!=0x84000000||
       surface!=0||((panel&7)!=7)||(pll&63)!=3||(route&0x8007)!=1||
       (uint64_t)fb->address-HHDM!=g_igpu.aperture_phys||fb->pitch>32768||fb->height>2048)return;
    pages=(fb->pitch*fb->height+4095)/4096;
    if(!pages||pages>2048||pages*4096ull>g_igpu.aperture_size)return;
    for(unsigned i=0;i<pages;++i){
        ptes[i]=*gtt_pte_ptr(i*4096ull);
        if(!(ptes[i]&1)||ptes[i]==UINT64_MAX)return;
    }
    training=read(train);pwm=read(0xc8250);pwm_duty=read(0xc8254);
    if((training&(enable|0x700))!=(enable|0x300))return;
    for(unsigned i=0;i<sizeof(mode_regs)/sizeof(mode_regs[0]);++i)mode[i]=read(mode_regs[i]);
    translations.save(0x64e00);watermarks.save(0x70240);delays.save(0xc7208);
    stage="capture AUX";
    if(!aux(true,0,&revision,1)||revision<0x10||revision==0xff||
       !aux(true,0x100,link,2)||(link[1]&31)!=2||!aux(true,0x103,levels,2)||
       !aux(true,0x107,coding,2)||(!link[0]&&!aux(true,0x115,&rate,1)))return;
    saved=true;
}

static bool wake_receiver(){
    // The panel power sequencer can finish before the receiver answers AUX.
    stage="receiver AUX wake";
    uint8_t current=0;
    for(unsigned attempt=0;attempt<20;++attempt){
        if(aux(true,0,&current,1)&&current==revision)break;
        if(attempt==19)return false;
        sleep_ms(25);
    }
    if(revision<0x11)return true;
    stage="power register read";
    uint8_t power=0;
    if(!aux(true,0x600,&power,1))return false;
    if((power&7)==1)return true;
    stage="power register write";
    power=(power&~7u)|1u;
    if(!aux(false,0x600,&power,1))return false;
    sleep_ms(2);
    return true;
}

static bool train_link(){
    if(!wake_receiver())return false;
    stage="link setup AUX";
    if(!aux(false,0x100,link,2)||(!link[0]&&!aux(false,0x115,&rate,1))||
       !aux(false,0x107,coding,2))return false;
    translations.restore(0x64e00);
    uint32_t base=training&~0x700u;
    write(train,base);
    write(port,tx&~(1u<<7));
    sleep_ms(1);
    // Start at the known firmware levels; the panel can request different
    // settings after a cold link restart. DDI A shares one setting across lanes.
    bool ok=true;
    for(unsigned phase=1;phase<=2&&ok;++phase){
        write(train,base|((phase-1)<<8));
        uint8_t pattern[]={uint8_t(0x20|phase),levels[0],levels[1]};
        stage=phase==1?"pattern 1 AUX":"pattern 2 AUX";
        ok=aux(false,0x102,pattern,3);
        bool locked=false;
        for(unsigned i=0;ok&&!locked&&i<5;++i){
            sleep_ms(16);
            uint8_t status[3]={};
            stage="lane status AUX";
            ok=aux(true,0x202,status,3);
            locked=phase==1?(status[0]&0x11)==0x11:
                (status[0]&0x77)==0x77&&(status[2]&1);
            if(!ok||locked)break;
            stage="adjust request AUX";
            uint8_t request=0;
            if(!(ok=aux(true,0x206,&request,1)))break;
            unsigned swing=request&3,emphasis=(request>>2)&3;
            if(((request>>4)&3)>swing)swing=(request>>4)&3;
            if((request>>6)>emphasis)emphasis=request>>6;
            if(emphasis>3-swing)emphasis=3-swing;
            // Gen9 DDI buffer translations are ordered by swing, then emphasis.
            constexpr unsigned first[]={0,4,7,9};
            unsigned index=first[swing]+emphasis;
            stage="signal table";
            if(!(translations.values[index*2]|translations.values[index*2+1])){ok=false;break;}
            update(port,15u<<24,index<<24);
            levels[0]=levels[1]=swing|(emphasis<<3)|(swing==3?4:0)|(emphasis==3-swing?32:0);
            stage="lane levels AUX";
            ok=aux(false,0x103,levels,2);
            if(ok)stage=phase==1?"clock recovery":"equalization";
        }
        ok=ok&&locked;
    }
    uint8_t off=0;
    if(ok)stage="training stop AUX";
    bool stopped=aux(false,0x102,&off,1);
    if(!ok||!stopped){
        update(port,enable,0);wait_bits(port,1u<<7,1u<<7,20);
        update(train,enable,0);
        return false;
    }
    write(train,training);
    return true;
}

static void restore(){
    if(!saved||!display_mapped())return;
    stage="wake state";
    if((read(trans)|read(pipe)|read(plane)|read(port))&enable)return;
    stage="port power";
    update(0x45404,8,8); // OS request for DDI A/E IO power
    if(!wait_bits(0x45404,4,4,100))return;
    stage="display clock";
    if(!wait_bits(0x46010,0xc0000000,0xc0000000,100))return;
    update(0x6c058,63,pll);
    update(0x6c05c,0x8007,route);
    update(0x45008,enable,enable); // DBUF request, wait for powered state
    if(!wait_bits(0x45008,1u<<30,1u<<30,100))return;
    stage="panel power";
    delays.restore(0xc7208);
    sleep_ms(1000); // allow a full panel power cycle before asserting power target
    write(pp,panel&~4u);
    if(!wait_bits(0xc7200,0xb0000000,enable,1500))return;
    stage="link training";
    if(!train_link())return;
    for(unsigned i=0;i<pages;++i){
        auto* pte=gtt_pte_ptr(i*4096ull);
        if(*pte!=ptes[i])*pte=ptes[i];
    }
    gtt_flush();
    for(unsigned i=0;i<sizeof(mode_regs)/sizeof(mode_regs[0]);++i)write(mode_regs[i],mode[i]);
    watermarks.restore(0x70240);
    write(trans,func);
    write(pipe,config&~(1u<<30));
    stage="transcoder";
    if(!wait_bits(pipe,1u<<30,1u<<30,150))return;
    write(plane,ctl);write(0x7019c,surface);
    stage="frame counter";
    int moving=display_mask(false);
    if(moving<0||!(moving&1))return;
    sleep_ms(250);
    write(0xc8254,pwm_duty);write(0xc8250,pwm);write(pp,panel);
    stage="backlight enabled";
}
}
