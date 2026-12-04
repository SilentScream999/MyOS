#include "user/native_ui.h"
#include "src/core/process_info.h"
#include "user/task_usage.h"

static NativeSurface surface;
static uint64_t window_id;
static TaskUsage usage;
static LogicalCpuUsage logical;
static unsigned selected_cpu=0;
static CpuTopology topology{};
static bool topology_available=false;
static KernelUsage kernel_usage;
static bool kernel_details=false;
static bool gpu_tab=false,gpu_available=false,gpu_sampled=false;
static GpuInfo gpu{};
static CpuHistory render_history,blit_history;
static int scroll=0;
static bool dirty=true;
constexpr uint32_t BG=0xff1a1925,PANEL=0xff2b273b,INK=0xffeeebf8,MUTED=0xffa49bb6,LINE=0xff39334b;
constexpr int TABLE_TOP=220,LIST_TOP=254,ROW_HEIGHT=30;
constexpr int INSET=20,HEADER_Y=12,HEADER_ROW=32,DETAILS_WIDTH=152;
static int details_x(){return surface.w-INSET-DETAILS_WIDTH;}

static void percent(uint32_t tenths,char* out) {
    native_number(tenths/10,out);unsigned n=native_length(out);
    out[n++]='.';out[n++]=(char)('0'+tenths%10);out[n++]='%';out[n]=0;
}
static int visible_rows(){int rows=(surface.h-30-LIST_TOP)/ROW_HEIGHT;return rows>0?rows:1;}
static void kernel_percent(uint32_t hundredths,char* out) {
    native_number(hundredths/100,out);unsigned n=native_length(out);
    out[n++]='.';out[n++]=(char)('0'+hundredths/10%10);out[n++]=(char)('0'+hundredths%10);out[n++]='%';out[n]=0;
}
static int row_count(){return kernel_details?KCPU_COUNT+1:usage.row_count;}
static void clamp_scroll(){int max=row_count()-visible_rows();if(max<0)max=0;if(scroll<0)scroll=0;if(scroll>max)scroll=max;}
static void refresh() {
    if(gpu_tab){
        GpuInfo next{};
        bool available=(int64_t)native_call(228,(uint64_t)&next)==0;
        gpu_sampled=available&&gpu_available&&next.timing_valid&&gpu.timing_valid&&
            next.invalid_frames==gpu.invalid_frames&&next.tick_ms>gpu.tick_ms&&next.tick_ms-gpu.tick_ms<2500;
        if(gpu_sampled){
            uint64_t ms=next.tick_ms-gpu.tick_ms;
            render_history.add(next.tick_ms,(next.render_us-gpu.render_us)/ms);
            blit_history.add(next.tick_ms,(next.blit_us-gpu.blit_us)/ms);
        }else{render_history={};blit_history={};}
        gpu=next;gpu_available=available;dirty=true;return;
    }
    int64_t count=(int64_t)native_call(218,(uint64_t)usage.incoming,TaskUsage::capacity|PROCESS_INFO_WITH_PLACEMENT,
        (uint64_t)&usage.incoming_totals,(uint64_t)&usage.incoming_metadata,(uint64_t)&usage.incoming_placement);
    usage.update(count);dirty=true;
    logical.update((int64_t)native_call(226,(uint64_t)&logical.incoming));
    if(selected_cpu>=logical.snapshot.count)selected_cpu=0;
    topology_available=(int64_t)native_call(227,(uint64_t)&topology)==0&&topology.count<=32;
    if(kernel_details)kernel_usage.update((int64_t)native_call(219,(uint64_t)&kernel_usage.incoming));
    clamp_scroll();
}
static void toggle_details(){
    kernel_details=!kernel_details;kernel_usage.reset();scroll=0;dirty=true;
    if(kernel_details)kernel_usage.update((int64_t)native_call(219,(uint64_t)&kernel_usage.incoming));
}
static unsigned core_slots(){return (unsigned)((surface.w-100)/130);}
static void append_text(char* output,unsigned capacity,const char* value){
    unsigned length=native_length(output);native_copy(output+length,capacity-length,value);
}
static void append_number(char* output,unsigned capacity,uint32_t number){
    char digits[16];native_number(number,digits);append_text(output,capacity,digits);
}
static void topology_summary(char* output,unsigned capacity){
    native_copy(output,capacity,"Cores: ");
    if(topology_available&&topology.complete)append_number(output,capacity,topology.core_count);
    else append_text(output,capacity,"unknown");
    append_text(output,capacity," | Logical processors: ");
    append_number(output,capacity,logical.snapshot.count);
}
static void topology_detail(char* output,unsigned capacity){
    native_copy(output,capacity,"60 s");
    if(!topology_available||!logical.snapshot.count)return;
    unsigned id=logical.snapshot.cpus[selected_cpu].index;
    for(unsigned i=0;i<topology.count;++i){
        const auto& info=topology.cpus[i];
        if(info.index!=id||info.core==UINT32_MAX)continue;
        append_text(output,capacity," | Core ");append_number(output,capacity,info.core);
        append_text(output,capacity," / Thread ");append_number(output,capacity,info.thread);
        append_text(output,capacity," | CPUs sharing core: ");
        bool comma=false;
        for(unsigned cpu=0;cpu<32;++cpu)if(info.siblings&(1u<<cpu)){
            if(comma)append_text(output,capacity,", ");
            append_number(output,capacity,cpu);comma=true;
        }
        return;
    }
    append_text(output,capacity," | Core/thread topology unavailable");
}
static void render_cores(){
    if(logical.failed||!logical.snapshot.count){surface.text(INSET,51,"Per-CPU usage unavailable",MUTED,0,12);return;}
    unsigned slots=core_slots(),first=(selected_cpu/slots)*slots;
    int width=(surface.w-100)/(int)slots;
    surface.text(INSET,53,"<",MUTED,0,12);surface.text(surface.w-36,53,">",MUTED,0,12);
    for(unsigned i=first;i<logical.snapshot.count&&i<first+slots;++i){
        int x=48+(i-first)*width;char label[48],value[24];
        native_copy(label,sizeof(label),"CPU ");native_number(logical.snapshot.cpus[i].index,value);
        unsigned n=native_length(label);native_copy(label+n,sizeof(label)-n,value);
        n=native_length(label);native_copy(label+n,sizeof(label)-n,": ");
        percent(logical.cpu[i],value);n=native_length(label);native_copy(label+n,sizeof(label)-n,value);
        if(i==selected_cpu)surface.rounded(x-4,48,width-6,27,4,PANEL);
        surface.text(x,53,label,i==selected_cpu?INK:MUTED,x+width-10,12);
    }
}
static void plot_history(const CpuHistory& history,int left,int bottom,int width,int height);
static void render_graph() {
    constexpr int panel_top=84,top=120,bottom=178,left=INSET+12;
    constexpr int title_mid=(panel_top+top)/2;
    int width=surface.w-104,height=bottom-top;
    surface.rounded(INSET,panel_top,surface.w-2*INSET,124,6,0xff211e30);
    const UiFont* label_font=ui_font_for_pixels(14);
    const UiFont* core_font=ui_font_for_pixels(12);
    const UiFont* value_font=ui_font_for_pixels(20);
    surface.text(left,title_mid-label_font->height/2,"CPU usage",INK);
    int core_x=left+ui_text_width(label_font,"CPU usage")+12;
    bool per_core=!logical.failed&&logical.snapshot.count;
    char core[48],digits[16];native_copy(core,sizeof(core),"CPU ");
    native_number(per_core?logical.snapshot.cpus[selected_cpu].index:0,digits);
    native_copy(core+4,sizeof(core)-4,digits);
    if(per_core&&(logical.snapshot.cpus[selected_cpu].flags&CPU_INFO_COMPOSITOR)){
        unsigned n=native_length(core);native_copy(core+n,sizeof(core)-n," / Compositor");
    }
    char value[32];percent(per_core?logical.cpu[selected_cpu]:usage.total_cpu,value);
    int value_x=surface.w-left-ui_text_width(value_font,value);
    surface.text(core_x,title_mid-core_font->height/2,core,MUTED,value_x-12,12);
    surface.text(value_x,title_mid-value_font->height/2,value,INK,0,20);
    for(int row=0;row<=2;++row)surface.rect(left,top+row*height/2,width,1,LINE);
    for(int col=0;col<=6;++col)surface.rect(left+col*(width-1)/6,top,1,height+1,LINE);
    surface.text(left+width+8,top-5,"100%",MUTED,0,12);
    surface.text(left+width+8,bottom-6,"0%",MUTED,0,12);
    char detail[256];topology_detail(detail,sizeof(detail));
    surface.text(left,187,detail,MUTED,left+width-36,12);surface.text(left+width-24,187,"Now",MUTED,0,12);
    const auto& history=per_core?logical.history[logical.snapshot.cpus[selected_cpu].index]:usage.history;
    plot_history(history,left,bottom,width,height);
}
static void plot_history(const CpuHistory& history,int left,int bottom,int width,int height){
    if(!history.count)return;
    uint64_t now=history.at(history.count-1).tick;
    int previous_x=0,previous_y=0;bool have_previous=false;
    for(unsigned i=0;i<history.count;++i) {
        const auto& sample=history.at(i);uint64_t age=now-sample.tick;
        if(age>60000)continue;
        int x=left+width-1-(int)(age*(width-1)/60000);
        int y=bottom-(int)((uint64_t)sample.cpu*height/1000);
        if(have_previous) {
            for(int px=previous_x;px<=x;++px) {
                int py=x==previous_x?y:previous_y+(y-previous_y)*(px-previous_x)/(x-previous_x);
                surface.rect(px,py,1,bottom-py,0xff393052);
            }
            surface.line(previous_x,previous_y,x,y,0xffc6a6f4);
        }
        surface.rect(x-1,y-1,3,3,0xffc6a6f4);
        previous_x=x;previous_y=y;have_previous=true;
    }
}
static void render_programs() {
    int cpu=surface.w-90,core=surface.w-155,state=surface.w-267,pid=surface.w-335;
    surface.rect(0,TABLE_TOP,surface.w,32,PANEL);surface.rect(0,TABLE_TOP+32,surface.w,1,LINE);
    surface.text(20,TABLE_TOP+8,"Process",MUTED,pid-12,12);surface.text(pid,TABLE_TOP+8,"PID",MUTED,state-12,12);
    surface.text(state,TABLE_TOP+8,"State",MUTED,core-12,12);
    surface.text(core,TABLE_TOP+8,"CPU",MUTED,cpu-12,12);surface.text(cpu,TABLE_TOP+8,"CPU %",MUTED,0,12);
    static const char* groups[]={"Programs","Background processes","Kernel / System"};
    for(int row=0;row<visible_rows()&&scroll+row<usage.row_count;++row) {
        int i=usage.rows[scroll+row],y=LIST_TOP+row*ROW_HEIGHT;char value[32];
        if(i<0) {
            unsigned group=(unsigned)(-1-i);
            surface.rect(0,y,surface.w,ROW_HEIGHT,0xff292438);
            if(usage.collapsed[group]){surface.line(22,y+11,27,y+15,MUTED);surface.line(27,y+15,22,y+19,MUTED);}
            else {surface.line(20,y+13,24,y+17,MUTED);surface.line(24,y+17,28,y+13,MUTED);}
            surface.text(38,y+7,groups[group],INK,pid-50);
            native_number(usage.group_count[group],value);surface.text(pid-30,y+8,value,MUTED,pid-4,12);
            continue;
        }
        const auto& p=usage.previous[i];
        if(row%2)surface.rect(0,y,surface.w,ROW_HEIGHT,0xff201d2d);
        const char* name=p.name;for(const char* s=p.name;*s;++s)if(*s=='/')name=s+1;
        if(p.name[0]!='/')name=p.name;
        surface.text(38,y+7,name,INK,pid-12);native_number(p.pid,value);surface.text(pid,y+7,value,MUTED,state-12,12);
        const char* states[]={"Ready","Running","Waiting","Exited"};
        surface.text(state,y+7,p.state<4?states[p.state]:"Unknown",MUTED,core-12,12);
        native_number(usage.processor[i],value);surface.text(core,y+7,value,MUTED,cpu-12,12);
        percent(usage.cpu[i],value);surface.text(cpu,y+7,value,usage.cpu[i]>=100?0xffe9bd70:INK,0,12);
    }
}
static void render_kernel() {
    static const char* labels[]={"Other kernel work","USB events / HID","USB hub maintenance","USB root ports",
        "Keyboard repeat","Interrupt handlers","Scheduler"};
    int cpu=surface.w-210,calls=surface.w-110;
    surface.rect(0,TABLE_TOP,surface.w,32,PANEL);surface.rect(0,TABLE_TOP+32,surface.w,1,LINE);
    surface.text(20,TABLE_TOP+8,"Kernel / Input activity (CPU 0)",MUTED,cpu-12,12);
    surface.text(cpu,TABLE_TOP+8,"CPU %",MUTED,calls-12,12);surface.text(calls,TABLE_TOP+8,"Calls / sec",MUTED,0,12);
    for(int row=0;row<visible_rows()&&scroll+row<row_count();++row) {
        int i=scroll+row,y=LIST_TOP+row*ROW_HEIGHT;char value[32];
        if(row%2)surface.rect(0,y,surface.w,30,0xff201d2d);
        surface.text(20,y+7,i==KCPU_COUNT?"Kernel / Input total":labels[i],INK,cpu-12);
        kernel_percent(i==KCPU_COUNT?kernel_usage.total:kernel_usage.cpu[i],value);surface.text(cpu,y+7,value,INK,calls-12,12);
        if(i==KCPU_OTHER)surface.text(calls,y+7,"-",MUTED,0,12);
        else if(i<KCPU_COUNT){native_number(kernel_usage.calls[i],value);surface.text(calls,y+7,value,MUTED,0,12);}
    }
}
static void render_gpu(){
    if(!gpu_available||!gpu.accelerated){
        surface.text(INSET,64,gpu_available?"Software rendering":"GPU information unavailable",INK);
        return;
    }
    char name[64]="Intel graphics";
    if(gpu.device==0x5916)native_copy(name,sizeof(name),"Intel HD Graphics 620");
    else{
        append_text(name,sizeof(name)," (PCI ");
        char id[]="0000)";
        for(unsigned i=0;i<4;++i)id[i]="0123456789ABCDEF"[(gpu.device>>(12-i*4))&15];
        append_text(name,sizeof(name),id);
    }
    surface.text(INSET,60,name,INK,0,20);
    char clocks[100]="GPU clock unavailable";
    if(gpu.clock_valid){
        native_copy(clocks,sizeof(clocks),"Clock  ");append_number(clocks,sizeof(clocks),gpu.actual_mhz);
        append_text(clocks,sizeof(clocks)," MHz     Requested  ");append_number(clocks,sizeof(clocks),gpu.requested_mhz);
        append_text(clocks,sizeof(clocks)," MHz");
    }
    surface.text(INSET,92,clocks,MUTED);
    if(gpu.draw_tick_ms&&gpu.tick_ms-gpu.draw_tick_ms<2500){
        native_copy(clocks,sizeof(clocks),"Recent draw  ");append_number(clocks,sizeof(clocks),gpu.draw_actual_mhz);
        append_text(clocks,sizeof(clocks)," MHz     Requested  ");append_number(clocks,sizeof(clocks),gpu.draw_requested_mhz);
        append_text(clocks,sizeof(clocks)," MHz");surface.text(INSET,111,clocks,MUTED,0,12);
    }
    if(!gpu.timing_valid){surface.text(INSET,135,"Engine timing unavailable",MUTED);return;}
    for(unsigned i=0;i<2;++i){
        int y=134+135*i,left=INSET+12,width=surface.w-2*left;
        const auto& history=i?blit_history:render_history;
        surface.rounded(INSET,y,surface.w-2*INSET,124,6,0xff211e30);
        surface.text(left,y+8,i?"Blit engine":"Render engine",INK);
        char value[32]="Sampling...";
        if(gpu_sampled&&history.count)percent(history.at(history.count-1).cpu,value);
        surface.text(surface.w-110,y+8,value,MUTED);
        for(int row=0;row<=2;++row)surface.rect(left,y+38+32*row,width,1,LINE);
        plot_history(history,left,y+102,width,64);
    }
    surface.text(INSET,405,"Engine activity over the last 60 seconds",MUTED,0,12);
}
static void render() {
    surface.rect(0,0,surface.w,surface.h,BG);
    int title_y=HEADER_Y+(HEADER_ROW-ui_font_for_pixels(20)->height)/2;
    surface.text(INSET,title_y,"Task Manager",INK,0,20);
    int tab_x=details_x()-72;
    surface.rounded(tab_x,HEADER_Y,64,HEADER_ROW,5,PANEL);
    surface.centered_text(tab_x,HEADER_Y,64,HEADER_ROW,gpu_tab?"CPU":"GPU",INK,12);
    if(gpu_tab){
        render_gpu();dirty=(int64_t)native_call(222,window_id)<0;return;
    }
    char summary[96];topology_summary(summary,sizeof(summary));
    surface.text(161,HEADER_Y+9,summary,MUTED,tab_x-4,12);
    render_cores();
    surface.rounded(details_x(),HEADER_Y,DETAILS_WIDTH,HEADER_ROW,5,PANEL);
    surface.centered_text(details_x(),HEADER_Y,DETAILS_WIDTH,HEADER_ROW,kernel_details?"Processes (P)":"Kernel details (K)",INK,12);
    render_graph();if(kernel_details)render_kernel();else render_programs();
    if(row_count()>visible_rows()) {
        int track=visible_rows()*ROW_HEIGHT,thumb=track*visible_rows()/row_count();if(thumb<18)thumb=18;
        surface.rect(surface.w-7,LIST_TOP,3,track,LINE);
        surface.rect(surface.w-7,LIST_TOP+(track-thumb)*scroll/(row_count()-visible_rows()),3,thumb,0xffa38bc4);
    }
    surface.rect(0,surface.h-30,surface.w,30,PANEL);
    surface.text(20,surface.h-23,kernel_details?
        (kernel_usage.failed?"Kernel profiling is unavailable.":!kernel_usage.sampled?"Sampling kernel activity...":
         "Only Kernel / Input is profiled. Sleeping excluded. Profiling adds overhead."):
        usage.failed?"Could not read process information.":
        usage.truncated?"Showing first 256 processes. Scroll to browse.":
        !usage.sampled?"Sampling CPU usage...":"Select a CPU above. Process CPU: 100% = one logical processor.",MUTED,surface.w-16,12);
    dirty=(int64_t)native_call(222,window_id)<0;
}
static bool handle_event(const NativeEvent& e) {
    if(e.type==7)return true;
    if(e.type==8&&native_accept_resize(window_id,surface)){clamp_scroll();dirty=true;}
    if((e.type==1&&e.key==1&&e.y>=HEADER_Y&&e.y<HEADER_Y+HEADER_ROW&&
        e.x>=details_x()-72&&e.x<details_x()-8)||(e.type==5&&(e.key=='g'||e.key=='G'))){
        gpu_tab=!gpu_tab;gpu_available=false;gpu_sampled=false;
        refresh();return false;
    }
    if(gpu_tab)return false;
    if(e.type==4){scroll-=e.delta*3;clamp_scroll();dirty=true;}
    if(e.type==1&&e.key==1&&e.y>=48&&e.y<80&&logical.snapshot.count){
        unsigned slots=core_slots(),count=logical.snapshot.count;
        if(e.x<48){if(selected_cpu) --selected_cpu;else selected_cpu=count-1;}
        else if(e.x>=surface.w-52)selected_cpu=(selected_cpu+1)%count;
        else {
            unsigned index=(selected_cpu/slots)*slots+(e.x-48)/((surface.w-100)/(int)slots);
            if(index<count)selected_cpu=index;
        }
        dirty=true;return false;
    }
    if((e.type==1&&e.key==1&&e.y>=HEADER_Y&&e.y<HEADER_Y+HEADER_ROW&&e.x>=details_x()&&e.x<details_x()+DETAILS_WIDTH) ||
       (e.type==5&&((!kernel_details&&(e.key=='k'||e.key=='K'))||(kernel_details&&(e.key=='p'||e.key=='P')))))toggle_details();
    else if(!kernel_details&&e.type==1&&e.key==1&&e.y>=LIST_TOP&&e.y<LIST_TOP+visible_rows()*ROW_HEIGHT) {
        int row=scroll+(e.y-LIST_TOP)/ROW_HEIGHT;
        if(row<usage.row_count&&usage.rows[row]<0){unsigned group=(unsigned)(-1-usage.rows[row]);
            usage.collapsed[group]=!usage.collapsed[group];usage.rebuild_rows();clamp_scroll();dirty=true;}
    }
    return false;
}
#ifndef NATIVE_HOST_TEST
extern "C" void _start() {
    window_id=native_call(200,(uint64_t)"Task Manager",140,100,760,600);
    if(!window_id){native_call(60,1);for(;;){}}
    surface={(uint32_t*)native_call(203,window_id),760,600};
    if(!surface.pixels){native_call(60,1);for(;;){}}
    native_enable_resize(window_id,620,440,surface);refresh();
    unsigned ticks=0;bool exiting=false;
    while(!exiting) {
        NativeEvent e{};unsigned n=0;
        while(n++<64&&native_call(205,window_id,(uint64_t)&e)) {
            if(handle_event(e))exiting=true;
        }
        clamp_scroll();
        if(++ticks>=20){refresh();ticks=0;}
        if(dirty)render();native_call(35,50);
    }
    native_call(60,0);for(;;){}
}
#endif
