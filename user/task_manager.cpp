#include "user/native_ui.h"
#include "src/core/process_info.h"
#include "user/task_usage.h"

static NativeSurface surface;
static uint64_t window_id;
static TaskUsage usage;
static LogicalCpuUsage logical;
static bool performance=false,logical_grid=false;
static uint64_t now_ms=0;
static CpuTopology topology{};
static bool topology_available=false;
static KernelUsage kernel_usage;
static bool kernel_details=false;
static bool gpu_tab=false,gpu_available=false,gpu_sampled=false;
static GpuInfo gpu{};
static GpuDisplay display_info{};
static CpuHistory render_history,blit_history,gpu_peak_history;
static int scroll=0,cpu_scroll[2]{},cpu_drag_offset=-1;
static bool dirty=true;
constexpr uint32_t BG=0xff1a1925,PANEL=0xff2b273b,INK=0xffeeebf8,MUTED=0xffa49bb6,LINE=0xff39334b;
constexpr int TABLE_TOP=60,LIST_TOP=94,ROW_HEIGHT=30;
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
static void sample_gpu(uint64_t tick){
    GpuSnapshot sample{};
    bool available=(int64_t)native_call(228,(uint64_t)&sample,sizeof(sample))==0;
    const auto& next=sample.info;
    display_info=sample.display;
    if(available&&next.tick_ms>now_ms)now_ms=next.tick_ms;
    gpu_sampled=available&&gpu_available&&next.accelerated&&gpu.accelerated&&
        next.timing_valid&&gpu.timing_valid&&next.device==gpu.device&&
        next.invalid_frames==gpu.invalid_frames&&next.tick_ms>gpu.tick_ms&&
        next.tick_ms-gpu.tick_ms<2500&&next.render_us>=gpu.render_us&&next.blit_us>=gpu.blit_us;
    if(gpu_sampled){
        uint64_t ms=next.tick_ms-gpu.tick_ms;
        uint64_t r=(next.render_us-gpu.render_us)/ms,b=(next.blit_us-gpu.blit_us)/ms;
        render_history.add(next.tick_ms,r>1000?1000:(uint32_t)r);
        blit_history.add(next.tick_ms,b>1000?1000:(uint32_t)b);
        auto peak=r>b?r:b;gpu_peak_history.add(next.tick_ms,peak>1000?1000:(uint32_t)peak);
    }else if(render_history.count){
        uint64_t when=available&&next.tick_ms?next.tick_ms:tick;
        render_history.add(when,0,false);blit_history.add(when,0,false);gpu_peak_history.add(when,0,false);
    }
    gpu=next;gpu_available=available;
}
static void refresh(){
    if(performance){
        auto result=(int64_t)native_call(226,(uint64_t)&logical.incoming);
        uint64_t tick=result==0?logical.incoming.tick_ms:now_ms;
        if(tick>now_ms)now_ms=tick;
        logical.update(result,tick);
        topology_available=(int64_t)native_call(227,(uint64_t)&topology)==0&&topology.count<=32;
        sample_gpu(tick);
    }else if(kernel_details){
        kernel_usage.update((int64_t)native_call(219,(uint64_t)&kernel_usage.incoming));
    }else{
        int64_t count=(int64_t)native_call(218,(uint64_t)usage.incoming,TaskUsage::capacity|PROCESS_INFO_WITH_PLACEMENT,
            (uint64_t)&usage.incoming_totals,(uint64_t)&usage.incoming_metadata,(uint64_t)&usage.incoming_placement);
        usage.update(count);
    }
    dirty=true;clamp_scroll();
}
static void toggle_details(){
    kernel_details=!kernel_details;kernel_usage.reset();scroll=0;dirty=true;
    if(kernel_details)kernel_usage.update((int64_t)native_call(219,(uint64_t)&kernel_usage.incoming));
}
static void append_text(char* output,unsigned capacity,const char* value){
    unsigned length=native_length(output);native_copy(output+length,capacity-length,value);
}
static void append_number(char* output,unsigned capacity,uint32_t number){
    char digits[16];native_number(number,digits);append_text(output,capacity,digits);
}
static constexpr uint32_t CPU_LINE=0xffc6a6f4,CPU_FILL=0xff393052,GPU_LINE=0xff68f1dc,GPU_FILL=0xff263e42,CARD=0xff211e30;
static int sidebar(){return surface.w<700?132:160;}
static int pane_x(){return sidebar()+18;}
static int pane_w(){return surface.w-pane_x()-16;}
static void plot(const CpuHistory& h,int x,int y,int w,int height,uint32_t color,uint32_t fill=0){
    if(w<2||height<2)return;
    int px=0,py=0;bool previous=false;
    for(unsigned i=0;i<h.count;++i){
        const auto s=h.at(i);
        if(s.tick>now_ms||now_ms-s.tick>60000||!s.valid){previous=false;continue;}
        int sx=x+w-1-(int)((now_ms-s.tick)*(w-1)/60000);
        int sy=y+height-1-(int)((uint64_t)s.cpu*(height-1)/1000);
        if(previous){
            if(fill)for(int q=px;q<=sx;++q){
                int v=sx==px?sy:py+(sy-py)*(q-px)/(sx-px);
                surface.rect(q,v,1,y+height-v,fill);
            }
            surface.line(px,py,sx,sy,color);
        }else surface.rect(sx,sy,1,1,color);
        px=sx;py=sy;previous=true;
    }
}
static constexpr int CHART_AXIS_W=35;
static void chart(const CpuHistory& h,int x,int y,int w,int height,uint32_t stroke,uint32_t fill){
    int left=x+CHART_AXIS_W;
    w-=CHART_AXIS_W;
    for(int i=0;i<=4;++i){
        int gy=y+i*(height-1)/4;
        surface.rect(left,gy,w,1,LINE);
        static const char* labels[]={"100%","75%","50%","25%","0%"};
        surface.text(x,gy-6,labels[i],MUTED,left-3,12);
    }
    for(int i=0;i<=10;++i)surface.rect(left+i*(w-1)/10,y,1,height,LINE);
    plot(h,left,y,w,height,stroke,fill);
    surface.text(left,y+height+4,"60 seconds",MUTED,0,12);
    surface.text(left+w-24,y+height+4,"Now",MUTED,0,12);
}
static void side_card(bool is_gpu,int y){
    bool active=gpu_tab==is_gpu;uint32_t stroke=is_gpu?GPU_LINE:CPU_LINE;
    int w=sidebar()-20;
    surface.rounded(9,y,w,53,6,active?stroke:LINE);
    surface.rounded(10,y+1,w-2,51,5,active?PANEL:CARD);
    surface.text(18,y+7,is_gpu?"GPU 0":"CPU",INK);
    char value[24];
    bool valid=is_gpu?gpu_sampled:(!logical.failed&&logical.aggregate_valid);
    const CpuHistory& history=is_gpu?gpu_peak_history:logical.aggregate;
    if(valid&&history.count)percent(history.at(history.count-1).cpu,value);
    else if(is_gpu&&gpu_available)
        native_copy(value,sizeof(value),gpu.accelerated?"Accelerated":"Software");
    else native_copy(value,sizeof(value),"Unavailable");
    surface.text(18,y+27,value,MUTED,0,12);
    if(valid)plot(history,sidebar()-58,y+17,43,28,stroke);
}
// Scale the plot at 5:2 and CPU cards at 8:3, limited by both dimensions.
static constexpr int CPU_GRAPH_Y=118,CPU_TILE_GAP=7,CPU_TILE_GUTTER=20,CPU_FOOTER=16;
static constexpr int CPU_OVERVIEW_COLS=4;
static int cpu_graph_height(int panel_w){return (panel_w-CHART_AXIS_W)*2/5;}
static int cpu_tile_width(int panel_w,int cols){return (panel_w-CPU_TILE_GUTTER+CPU_TILE_GAP)/cols-CPU_TILE_GAP;}
static int cpu_tile_height(int tile_w){return tile_w*3/8;}
static int& cpu_scroll_row(){return cpu_scroll[logical_grid?1:0];}
struct CpuLayout {
    int x,w,count,cols,rows,graph_h,top,room,visible,limit,tile_w,tile_h;
    int bar_x,thumb_h,travel;
    int thumb_y(int row)const{return top+(limit?travel*row/limit:0);}
};
static CpuLayout cpu_layout(){
    CpuLayout l{};
    l.x=pane_x();
    l.count=(int)logical.snapshot.count;
    const int reserve=l.count>CPU_OVERVIEW_COLS?2:1;
    // Choose the widest panel that still lets the chart and the first rows fit.
    // Use the same width in both CPU modes so the toggle never jumps sideways.
    int low=CHART_AXIS_W,high=pane_w();
    while(low<high){
        const int width=low+(high-low+1)/2;
        const int tiles=reserve*cpu_tile_height(cpu_tile_width(width,CPU_OVERVIEW_COLS))+(reserve-1)*CPU_TILE_GAP;
        if(CPU_GRAPH_Y+cpu_graph_height(width)+72+tiles+CPU_FOOTER<=surface.h)low=width;
        else high=width-1;
    }
    l.w=low;l.graph_h=cpu_graph_height(l.w);
    l.cols=logical_grid&&l.count>=2&&l.count<=4?2:CPU_OVERVIEW_COLS;
    l.top=logical_grid?114:CPU_GRAPH_Y+l.graph_h+72;
    l.room=surface.h-l.top-CPU_FOOTER;
    l.rows=(l.count+l.cols-1)/l.cols;
    l.tile_w=cpu_tile_width(l.w,l.cols);
    l.tile_h=cpu_tile_height(l.tile_w);
    l.visible=(l.room+CPU_TILE_GAP)/(l.tile_h+CPU_TILE_GAP);
    l.limit=l.rows>l.visible?l.rows-l.visible:0;
    l.bar_x=l.x+l.w-12;
    if(l.limit){
        l.thumb_h=l.room*l.visible/l.rows;
        if(l.thumb_h<20)l.thumb_h=20;
        l.travel=l.room-l.thumb_h;
    }
    return l;
}
static void set_cpu_scroll(int64_t row,const CpuLayout& l){
    const int next=row<0?0:row>l.limit?l.limit:(int)row;
    if(next!=cpu_scroll_row()){cpu_scroll_row()=next;dirty=true;}
}
static bool handle_cpu_scroll(const NativeEvent& e,bool click,const CpuLayout& l){
    if(e.type==2){cpu_drag_offset=-1;return false;}
    if(!l.limit){cpu_drag_offset=-1;return false;}
    if(e.type==3&&cpu_drag_offset>=0){
        int64_t y=(int64_t)e.y-cpu_drag_offset-l.top;
        if(y<0)y=0;if(y>l.travel)y=l.travel;
        if(l.travel)set_cpu_scroll((y*l.limit+l.travel/2)/l.travel,l);
        return true;
    }
    if(e.y<l.top||e.y>=l.top+l.room||e.x<l.x||e.x>=l.x+l.w)return false;
    if(e.type==4){set_cpu_scroll((int64_t)cpu_scroll_row()-e.delta,l);return true;}
    if(click&&e.x>=l.bar_x-4){
        const int thumb_y=l.thumb_y(cpu_scroll_row());
        if(e.y>=thumb_y&&e.y<thumb_y+l.thumb_h)cpu_drag_offset=e.y-thumb_y;
        else set_cpu_scroll(cpu_scroll_row()+(e.y<thumb_y?-l.visible:l.visible),l);
        return true;
    }
    return false;
}
static void render_cpu(){
    const auto l=cpu_layout();
    const int x=l.x,w=l.w,count=l.count,graph_h=l.graph_h,graph_y=CPU_GRAPH_Y;
    set_cpu_scroll(cpu_scroll_row(),l);
    surface.text(x,71,"CPU",INK,0,24);
    const int toggle=x+w-186;
    surface.rounded(toggle,70,186,29,5,PANEL);
    surface.rounded(logical_grid?toggle+58:toggle+1,71,logical_grid?127:57,27,4,0xff574678);
    surface.centered_text(toggle,70,58,29,"Total",INK,12);
    surface.centered_text(toggle+58,70,128,29,"Logical processors",INK,12);
    char value[32]="Total: ";
    if(!logical.failed&&logical.aggregate_valid)percent(logical.total,value+7);
    else append_text(value,sizeof(value),"--");
    surface.text(x+55,77,value,CPU_LINE,toggle-6,16);
    if(!logical_grid){
        chart(logical.aggregate,x,graph_y,w,graph_h,CPU_LINE,CPU_FILL);
        if(!logical.aggregate_valid)
            surface.text(x+44,graph_y+8,logical.failed?"CPU timing unavailable":"Sampling...",MUTED,0,12);
        int y=graph_y+graph_h+23;
        surface.text(x,y,"Online physical cores",MUTED,0,12);
        surface.text(x+w/2,y,"Online logical processors",MUTED,0,12);
        if(topology_available&&topology.complete)native_number(topology.core_count,value);else native_copy(value,sizeof(value),"Unknown");
        surface.text(x,y+16,value,INK,0,18);
        if(logical.failed)native_copy(value,sizeof(value),"Unknown");else native_number((unsigned)count,value);
        surface.text(x+w/2,y+16,value,INK,0,18);
    }
    const int first=cpu_scroll_row()*l.cols;
    int end=first+l.visible*l.cols;if(end>count)end=count;
    const int cw=l.tile_w,h=l.tile_h;
    const auto* font=ui_font_for_pixels(12);
    bool worker_legend=false;
    for(int i=first;i<end;++i){
        const auto& cpu=logical.snapshot.cpus[i];
        const int tile=i-first;
        int cx=x+(tile%l.cols)*(cw+CPU_TILE_GAP),cy=l.top+(tile/l.cols)*(h+CPU_TILE_GAP);
        bool worker=(cpu.flags&CPU_INFO_COMPOSITOR)!=0;
        surface.rounded(cx,cy,cw,h,4,worker?CPU_FILL:CARD);
        char label[24]="CPU ";append_number(label,sizeof(label),cpu.index);
        const auto& history=logical.history[cpu.index];
        const auto last=history.count?history.at(history.count-1):CpuHistory::Sample{};
        if(last.valid&&last.tick==logical.snapshot.tick_ms){
            native_number((last.cpu+5)/10,value);
            append_text(value,sizeof(value),"%");
        }else native_copy(value,sizeof(value),"--");
        const int value_x=cx+cw-5-ui_text_width(font,value);
        const int label_x=cx+(cw<80?4:6);
        if(worker){
            const int badge_x=value_x-73;
            if(badge_x>=label_x+ui_text_width(font,label)+7){
                surface.rounded(badge_x,cy+4,68,17,4,0xff574678);
                surface.centered_text(badge_x,cy+4,68,17,"Compositor",INK,12);
            }else{
                if(label_x+ui_text_width(font,label)+ui_text_width(font,"*")+2<value_x)
                    append_text(label,sizeof(label),"*");
                worker_legend=true;
            }
        }
        surface.text(label_x,cy+5,label,INK,value_x-2,12);
        surface.text(value_x,cy+5,value,CPU_LINE,0,12);
        // Scale the plot padding inside each card too, keeping a floor for the text.
        const int pad=cw*6/136>4?cw*6/136:4;
        const int plot_top=h*22/51>20?h*22/51:20;
        const int plot_bottom=h*5/51>3?h*5/51:3;
        plot(history,cx+pad,cy+plot_top,cw-2*pad,h-plot_top-plot_bottom,CPU_LINE,logical_grid?CPU_FILL:0);
    }
    if(logical_grid&&!count)surface.text(x,123,"Logical processor data unavailable",MUTED);
    if(l.limit){
        surface.rounded(l.bar_x,l.top,10,l.room,4,LINE);
        surface.rounded(l.bar_x,l.thumb_y(cpu_scroll_row()),10,l.thumb_h,4,0xff8e74af);
        native_copy(value,sizeof(value),"CPU tiles ");
        append_number(value,sizeof(value),first+1);append_text(value,sizeof(value),"-");
        append_number(value,sizeof(value),end);append_text(value,sizeof(value)," of ");
        append_number(value,sizeof(value),count);
        surface.text(x,surface.h-14,value,MUTED,0,12);
    }
    if(worker_legend){
        const char* legend="* Compositor";
        surface.text(x+w-ui_text_width(font,legend),surface.h-14,legend,MUTED,0,12);
    }
}
static void gpu_name(char* name,unsigned n){
    if(gpu.device==GPU_RTX5080)native_copy(name,n,"NVIDIA GeForce RTX 5080");
    else if(gpu.device==0x5916||gpu.device==0x5921)native_copy(name,n,"Intel HD Graphics 620");
    else if(gpu.device==0x5912||gpu.device==0x591b)native_copy(name,n,"Intel HD Graphics 630");
    else{
        native_copy(name,n,"Intel graphics (PCI ");
        char id[]="0000)";
        for(unsigned i=0;i<4;++i)id[i]="0123456789ABCDEF"[(gpu.device>>(12-i*4))&15];
        append_text(name,n,id);
    }
}
static void render_gpu_view(){
    int x=pane_x(),w=pane_w(),bottom=surface.h;
    surface.text(x,71,"GPU 0",INK,0,24);
    if(gpu_available&&gpu.device){char name[72];gpu_name(name,sizeof(name));surface.text(x+84,77,name,INK,x+w,14);}
    const bool rtx=gpu.device==GPU_RTX5080;
    surface.text(x,103,rtx?"Compositor activity (submit to fence)":"Compositor GPU activity",MUTED);
    if(!gpu_available||!gpu.accelerated||!gpu.timing_valid){
        surface.text(x,142,!gpu_available?"GPU information unavailable":!gpu.accelerated?"Software rendering":"Hardware acceleration active",INK);
        if(gpu_available&&gpu.accelerated)
            surface.text(x,164,"Engine utilization unavailable",MUTED,0,12);
    }else{
        int gap=9,cw=(w-gap)/2,top=128,h=bottom-top-135;
        for(int i=0;i<2;++i){
            int sx=x+i*(cw+gap);
            surface.rounded(sx,top,cw,h,6,CARD);
            surface.text(sx+9,top+9,i?(rtx?"Copy (CE)":"Copy (Blit)"):"Render",INK);
            const auto& history=i?blit_history:render_history;
            char value[24];
            if(gpu_sampled&&history.count)percent(history.at(history.count-1).cpu,value);
            else native_copy(value,sizeof(value),"Sampling...");
            int vx=sx+cw-8-ui_text_width(ui_font_for_pixels(12),value);
            surface.text(vx,top+11,value,GPU_LINE,0,12);
            chart(history,sx+9,top+30,cw-18,h-50,GPU_LINE,GPU_FILL);
        }
    }
    int y=bottom-121;
    if(rtx){
        if(gpu.accelerated){
            char clock[32],rate[48],hz[24];
            native_number(display_info.fps_tenths/10,rate);
            char decimal[]={'.',char('0'+display_info.fps_tenths%10),0};
            append_text(rate,sizeof(rate),decimal);
            append_text(rate,sizeof(rate)," FPS / ");
            native_number((display_info.refresh_millihz+500)/1000,hz);
            append_text(rate,sizeof(rate),hz);append_text(rate,sizeof(rate)," Hz");
            surface.text(x,y,"SM clock (sampled)",MUTED,0,12);
            if(gpu.clock_valid){native_number(gpu.actual_mhz,clock);append_text(clock,sizeof(clock)," MHz");}
            else native_copy(clock,sizeof(clock),"No recent sample");
            surface.text(x,y+16,clock,INK,0,16);
            surface.text(x+w/2,y,display_info.flips?"Confirmed flips":"Desktop copies",MUTED,0,12);
            surface.text(x+w/2,y+16,rate,INK,0,16);
        }
        surface.rounded(x,bottom-61,w,46,5,CARD);
        surface.text(x+10,bottom-55,"Dedicated GPU memory",INK);
        char memory[64];
        if(display_info.video_mib){
            native_number(display_info.video_mib,memory);
            append_text(memory,sizeof(memory)," MiB reported by device");
        }else native_copy(memory,sizeof(memory),"Unavailable");
        surface.text(x+10,bottom-36,memory,MUTED,0,12);
        return;
    }
    if(gpu_available&&gpu.accelerated){
        for(int i=0;i<2;++i){
            int sx=x+i*w/2;
            surface.text(sx,y,i?"Requested clock":"Actual clock",MUTED,0,12);
            char value[32];
            if(gpu.clock_valid){native_number(i?gpu.requested_mhz:gpu.actual_mhz,value);append_text(value,sizeof(value)," MHz");}
            else native_copy(value,sizeof(value),"Unavailable");
            surface.text(sx,y+16,value,INK,0,18);
        }
    }
    surface.rounded(x,bottom-61,w,46,5,CARD);
    surface.text(x+10,bottom-55,"Shared GPU memory",INK);
    surface.text(x+10,bottom-36,"Planned / not yet measured",MUTED,0,12);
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
static int keyboard_row=-1;
static void render(){
    surface.rect(0,0,surface.w,surface.h,BG);
    surface.rect(0,0,surface.w,54,CARD);
    surface.rect(0,53,surface.w,1,LINE);
    surface.centered_text(INSET,HEADER_Y,92,HEADER_ROW,"Processes",performance?MUTED:INK,14);
    surface.centered_text(INSET+100,HEADER_Y,110,HEADER_ROW,"Performance",performance?INK:MUTED,14);
    surface.rect(performance?INSET+100:INSET,50,performance?110:92,3,CPU_LINE);
    if(performance){
        surface.rect(0,54,sidebar(),surface.h-54,CARD);
        surface.rect(sidebar(),54,1,surface.h-54,LINE);
        side_card(false,69);side_card(true,132);
        if(gpu_tab)render_gpu_view();else render_cpu();
        dirty=(int64_t)native_call(222,window_id)<0;return;
    }
    surface.rounded(details_x(),HEADER_Y,DETAILS_WIDTH,HEADER_ROW,5,PANEL);
    surface.centered_text(details_x(),HEADER_Y,DETAILS_WIDTH,HEADER_ROW,kernel_details?"Processes (P)":"Kernel details (K)",INK,12);
    if(kernel_details)render_kernel();else render_programs();
    if(keyboard_row>=scroll&&keyboard_row<scroll+visible_rows()&&keyboard_row<row_count())
        native_focus_ring(surface,INSET,LIST_TOP+(keyboard_row-scroll)*ROW_HEIGHT,surface.w-2*INSET,ROW_HEIGHT);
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
        !usage.sampled?"Sampling CPU usage...":"Process CPU: 100% = one logical processor.",MUTED,surface.w-16,12);
    dirty=(int64_t)native_call(222,window_id)<0;
}
static void show_performance(bool enabled){
    if(performance==enabled)return;
    cpu_drag_offset=-1;
    if(enabled){
        logical.snapshot={};
        gpu_available=false;gpu_sampled=false;
        kernel_usage.reset();
    }
    if(!enabled)usage.initialized=false;
    performance=enabled;refresh();
}
static bool handle_event(const NativeEvent& e){
    if(e.type==7)return true;
    if(e.type==8&&native_accept_resize(window_id,surface)){cpu_drag_offset=-1;clamp_scroll();dirty=true;}
    if(e.type==1)keyboard_row=-1;
    if(e.type==5&&!(e.mods&5)){
        if(e.key==9||e.key==27){
            keyboard_row=-1;show_performance(e.key==9&&!performance);dirty=true;return false;
        }
        if(e.key>=0x1041&&e.key<=0x1044){
            int step=e.key==0x1041||e.key==0x1044?-1:1;
            if(performance){
                if(e.key>=0x1043)gpu_tab=step>0;
                else if(!gpu_tab)set_cpu_scroll(cpu_scroll_row()+step,cpu_layout());
            }else if(e.key>=0x1043){keyboard_row=-1;toggle_details();}
            else if(row_count()){
                keyboard_row=keyboard_row<0?scroll:keyboard_row+step;
                if(keyboard_row<0)keyboard_row=0;
                if(keyboard_row>=row_count())keyboard_row=row_count()-1;
                if(keyboard_row<scroll)scroll=keyboard_row;
                if(keyboard_row>=scroll+visible_rows())scroll=keyboard_row-visible_rows()+1;
                clamp_scroll();
            }
            dirty=true;return false;
        }
        if(e.key==10||e.key==13||e.key==' '){
            if(performance&&!gpu_tab)logical_grid=!logical_grid;
            else if(!performance&&!kernel_details&&keyboard_row>=0&&keyboard_row<usage.row_count&&usage.rows[keyboard_row]<0){
                unsigned group=-1-usage.rows[keyboard_row];
                usage.collapsed[group]=!usage.collapsed[group];usage.rebuild_rows();clamp_scroll();
            }
            dirty=true;return false;
        }
    }
    if(e.type==5&&(e.key=='g'||e.key=='G')){
        cpu_drag_offset=-1;gpu_tab=performance?!gpu_tab:true;
        show_performance(true);dirty=true;return false;
    }
    if(e.type==5&&(e.key=='p'||e.key=='P'||e.key=='k'||e.key=='K')){
        bool want_kernel=e.key=='k'||e.key=='K';
        if(kernel_details!=want_kernel)toggle_details();
        show_performance(false);dirty=true;return false;
    }
    bool click=e.type==1&&e.key==1;
    if(click&&e.y>=HEADER_Y&&e.y<HEADER_Y+HEADER_ROW){
        if(e.x>=INSET&&e.x<INSET+92){show_performance(false);return false;}
        if(e.x>=INSET+100&&e.x<INSET+210){show_performance(true);return false;}
        if(!performance&&e.x>=details_x()&&e.x<details_x()+DETAILS_WIDTH){toggle_details();return false;}
    }
    if(performance){
        if(!gpu_tab){
            const auto l=cpu_layout();
            set_cpu_scroll(cpu_scroll_row(),l);
            if(handle_cpu_scroll(e,click,l))return false;
        }
        if(click&&e.x>=9&&e.x<sidebar()-10){
            if(e.y>=69&&e.y<122){gpu_tab=false;dirty=true;}
            if(e.y>=132&&e.y<185){cpu_drag_offset=-1;gpu_tab=true;dirty=true;}
        }
        int end=cpu_layout().x+cpu_layout().w;
        if(click&&!gpu_tab&&e.x>=end-186&&e.x<end&&e.y>=70&&e.y<99){
            cpu_drag_offset=-1;logical_grid=e.x>=end-128;dirty=true;
        }
        return false;
    }
    if(e.type==4){scroll-=e.delta*3;clamp_scroll();dirty=true;}
    if(!kernel_details&&e.type==1&&e.key==1&&e.y>=LIST_TOP&&e.y<LIST_TOP+visible_rows()*ROW_HEIGHT) {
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
