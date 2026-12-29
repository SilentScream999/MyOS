#include <cassert>
#include <cstdio>
#include <cstring>
#define NATIVE_HOST_TEST
#include "user/task_manager.cpp"
static unsigned syncs;
static GpuInfo mock_gpu{};
static CpuSnapshot mock_cpu{};
static CpuTopology mock_topology{};
static unsigned cpu_reads,gpu_reads,kernel_reads;
static bool gpu_read_failed;
static uint64_t native_call(uint64_t n,uint64_t arg,uint64_t,uint64_t,uint64_t,uint64_t) {
    if(n==222)++syncs;
    if(n==226){++cpu_reads;*reinterpret_cast<CpuSnapshot*>(arg)=mock_cpu;}
    if(n==227)*reinterpret_cast<CpuTopology*>(arg)=mock_topology;
    if(n==219)++kernel_reads;
    if(n==228){++gpu_reads;if(gpu_read_failed)return (uint64_t)-1;*reinterpret_cast<GpuInfo*>(arg)=mock_gpu;}
    return 0;
}
static uint32_t pixels[1920*1080];
static void process(int i,uint32_t pid,uint64_t cycles,const char* name,uint32_t kind=PROCESS_PROGRAM) {
    usage.incoming[i]={};usage.incoming[i].pid=pid;usage.incoming[i].cpu_cycles=cycles;
    native_copy(usage.incoming[i].name,256,name);
    usage.incoming_metadata.kinds[i]=kind;
    usage.incoming_placement.cpu[i]=pid==1?2:0;
}
int main(int argc,char** argv) {
    process(0,4,200,"/bin/busy.wiz");process(1,1,100,"Compositor",PROCESS_KERNEL);
    usage.incoming_metadata.tick_ms=1000;
    usage.incoming_totals={1000,100};usage.update(2);
    assert(!usage.sampled&&usage.cpu[0]==0);
    // Reordered records must match by PID, rather than row. A newcomer gets
    // a baseline, so its lifetime cycles cannot produce a false CPU spike.
    process(0,1,150,"Compositor",PROCESS_KERNEL);process(1,4,950,"/bin/busy.wiz");process(2,8,9999,"New app");
    usage.incoming_metadata.tick_ms=2000;
    usage.incoming_totals={2000,300};usage.update(3);
    assert(usage.sampled&&usage.total_cpu==800);
    assert(usage.cpu[0]==50&&usage.cpu[1]==750&&usage.cpu[2]==0);
    assert(usage.processor[0]==2&&usage.processor[1]==0);
    assert(usage.order[0]==1&&usage.order[1]==0);
    assert(usage.group_count[PROCESS_PROGRAM]==2&&usage.group_count[PROCESS_KERNEL]==1);
    assert(usage.row_count==6&&usage.rows[0]==-1&&usage.rows[1]==1&&usage.rows[2]==2&&usage.rows[4]==-3&&usage.rows[5]==0);
    assert(usage.history.count==1&&usage.history.at(0).cpu==800&&usage.history.at(0).tick==2000);
    surface={pixels,760,600};window_id=1;
    NativeEvent click{1,24,LIST_TOP+10,1,0,0};handle_event(click);
    assert(usage.collapsed[PROCESS_PROGRAM]&&usage.row_count==4&&usage.group_count[PROCESS_PROGRAM]==2);
    handle_event(click);assert(!usage.collapsed[PROCESS_PROGRAM]&&usage.row_count==6);
    CpuHistory history;
    for(unsigned i=0;i<80;++i)history.add(i*1000,i==79?800:(i%20)*45);
    assert(history.count==61&&history.at(0).tick==19000&&history.at(60).tick==79000);
    history.add(79000,500);assert(history.count==61&&history.at(60).cpu==800);
    history.add(80000,2000);assert(history.at(60).cpu==1000);
    usage.history=history;render();assert(syncs==1&&!dirty);
    LogicalCpuUsage test_cpu;
    test_cpu.incoming.count=4;test_cpu.incoming.tick_ms=1000;
    for(unsigned i=0;i<4;++i)test_cpu.incoming.cpus[i]={i,i==2?CPU_INFO_COMPOSITOR:0,10000,1000};
    test_cpu.update(0);assert(!test_cpu.failed&&!test_cpu.aggregate_valid);
    test_cpu.incoming.tick_ms=2000;
    for(unsigned i=0;i<4;++i){test_cpu.incoming.cpus[i].sampled_at+=1000;test_cpu.incoming.cpus[i].idle_cycles+=i==2?0:1000;}
    test_cpu.update(0);
    assert(test_cpu.aggregate_valid&&test_cpu.total==250&&test_cpu.cpu[2]==1000&&test_cpu.aggregate.count==1);
    test_cpu.incoming.tick_ms=3000;
    test_cpu.incoming.cpus[1].index=0;test_cpu.update(0);
    assert(test_cpu.failed&&!test_cpu.aggregate_valid&&test_cpu.aggregate.count==2&&!test_cpu.aggregate.at(1).valid);
    render();assert(syncs==2);
    assert(pixels[TABLE_TOP*760]==PANEL&&pixels[(TABLE_TOP+32)*760]==LINE);
    if(argc>1){FILE* f=fopen(argv[1],"wb");assert(f);fprintf(f,"P6\n760 600\n255\n");
        for(int i=0;i<760*600;++i){auto p=pixels[i];unsigned char rgb[]={(unsigned char)(p>>16),(unsigned char)(p>>8),(unsigned char)p};fwrite(rgb,1,3,f);}fclose(f);}
    usage.update(-1);assert(usage.failed&&usage.count==3&&usage.total_cpu==800);
    // Exit, then an idle interval: disappeared processes do not retain rows.
    process(0,1,150,"Compositor",PROCESS_KERNEL);usage.incoming_metadata.tick_ms=3000;
    usage.incoming_totals={3000,1300};usage.update(1);
    assert(!usage.failed&&usage.count==1&&usage.total_cpu==0&&usage.cpu[0]==0);
    usage.incoming_metadata.kinds[0]=99;usage.incoming_metadata.tick_ms=4000;
    usage.incoming_totals={4000,1300};usage.update(300);
    assert(usage.truncated&&usage.count==256);
    assert(usage.kinds[0]==PROCESS_BACKGROUND);
    char value[32];percent(1000,value);assert(native_length(value)==6);
    kernel_usage.incoming.sampled_at=10000;kernel_usage.incoming.tick=10;kernel_usage.update(0);
    assert(!kernel_usage.sampled);
    kernel_usage.incoming.sampled_at=20000;kernel_usage.incoming.tick=1010;
    kernel_usage.incoming.cycles[KCPU_INTERRUPTS]=1000;kernel_usage.incoming.calls[KCPU_INTERRUPTS]=1000;
    kernel_usage.incoming.cycles[KCPU_SCHEDULER]=2000;kernel_usage.incoming.calls[KCPU_SCHEDULER]=1100;
    kernel_usage.update(0);
    assert(kernel_usage.total==3000&&kernel_usage.cpu[KCPU_INTERRUPTS]==1000&&kernel_usage.calls[KCPU_INTERRUPTS]==1000);
    kernel_details=true;render();assert(syncs==3);
    surface={pixels,620,440};scroll=999;clamp_scroll();render();assert(scroll==(row_count()>visible_rows()?row_count()-visible_rows():0));
    kernel_usage.update(-1);assert(kernel_usage.failed&&kernel_usage.total==3000);
    const int widths[]={620,760};
    for(int width:widths){
        surface.w=width;kernel_details=false;render();
        int x=details_x()+DETAILS_WIDTH/2;
        assert(pixels[(HEADER_Y+HEADER_ROW/2)*width+details_x()+8]==PANEL);
        handle_event({1,x,HEADER_Y+HEADER_ROW,1,0,0});assert(!kernel_details);
        handle_event({1,x,HEADER_Y+HEADER_ROW/2,1,0,0});assert(kernel_details&&scroll==0);
        handle_event({1,x,HEADER_Y+HEADER_ROW/2,1,0,0});assert(!kernel_details);
    }
    NativeEvent wheel{4,0,0,0,0,100};handle_event(wheel);assert(scroll==0);
    assert(handle_event({7,0,0,0,0,0}));
    kernel_usage.reset();assert(!kernel_usage.sampled&&!kernel_usage.initialized);
    kernel_usage.incoming={};kernel_usage.incoming.sampled_at=30000;kernel_usage.update(0);
    assert(!kernel_usage.sampled&&kernel_usage.total==0);
    mock_cpu.count=4;
    mock_topology={4,2,1,0,{}};
    for(unsigned i=0;i<4;++i){mock_cpu.cpus[i]={i,i==2?CPU_INFO_COMPOSITOR:0,10000,5000};mock_topology.cpus[i]={i,i/2,i%2,3u<<(i/2*2)};}
    mock_gpu.device=0x5912;mock_gpu.accelerated=mock_gpu.clock_valid=mock_gpu.timing_valid=1;
    mock_gpu.actual_mhz=600;mock_gpu.requested_mhz=700;
    mock_gpu.tick_ms=mock_cpu.tick_ms=1000;
    handle_event({1,160,28,1,0,0});
    assert(performance&&!gpu_tab&&!gpu_sampled&&cpu_reads==1&&gpu_reads==1);
    mock_gpu.tick_ms=mock_cpu.tick_ms=2000;mock_gpu.render_us=250000;mock_gpu.blit_us=500000;
    for(unsigned i=0;i<4;++i){mock_cpu.cpus[i].sampled_at+=1000;mock_cpu.cpus[i].idle_cycles+=i==2?0:1000;}
    refresh();
    assert(logical.aggregate_valid&&logical.total==250&&gpu_reads==2&&cpu_reads==2);
    assert(gpu_sampled&&render_history.at(0).cpu==250&&blit_history.at(0).cpu==500);
    handle_event({1,30,153,1,0,0});assert(performance&&gpu_tab&&gpu_sampled);
    char adapter[72];gpu_name(adapter,sizeof(adapter));assert(!strcmp(adapter,"Intel HD Graphics 630"));
    mock_gpu.tick_ms=mock_cpu.tick_ms=3000;++mock_gpu.invalid_frames;refresh();
    assert(!gpu_sampled&&render_history.count==2&&render_history.at(0).valid&&!render_history.at(1).valid);
    mock_gpu.tick_ms=mock_cpu.tick_ms=4000;mock_gpu.render_us=500000;mock_gpu.blit_us=600000;refresh();
    assert(gpu_sampled&&render_history.count==3&&render_history.at(2).valid&&render_history.at(2).tick==now_ms);
    gpu_read_failed=true;mock_cpu.tick_ms=5000;refresh();
    assert(!gpu_available&&!gpu_sampled&&render_history.count==4&&!render_history.at(3).valid&&now_ms==5000);
    gpu_read_failed=false;
    assert(now_ms==5000);
    gpu={};gpu_available=true;render();assert(!dirty); // software fallback safely renders.
    mock_gpu.tick_ms=mock_cpu.tick_ms=6000;refresh();
    assert(!gpu_sampled); // First interval after telemetry returned is just a baseline.
    for(int t=7;t<=65;++t){
        mock_gpu.tick_ms=mock_cpu.tick_ms=t*1000;
        mock_gpu.render_us+=(uint64_t)(180+(t*19)%160)*1000;
        mock_gpu.blit_us+=(uint64_t)(55+(t*23)%90)*1000;
        for(unsigned i=0;i<4;++i){mock_cpu.cpus[i].sampled_at+=1000;mock_cpu.cpus[i].idle_cycles+=1000-(i==2?400:130)-(t*11+i*17)%100;}
        refresh();
    }
    auto snapshot=[&](const char* name){
        if(argc<3)return;
        char path[1024];snprintf(path,sizeof(path),"%s-%s.ppm",argv[2],name);
        FILE* f=fopen(path,"wb");assert(f);fprintf(f,"P6\n%d %d\n255\n",surface.w,surface.h);
        for(int i=0;i<surface.w*surface.h;++i){auto p=pixels[i];unsigned char rgb[]={(unsigned char)(p>>16),(unsigned char)(p>>8),(unsigned char)p};fwrite(rgb,1,3,f);}fclose(f);
    };
    for(int w:widths){
        surface={pixels,w,w==760?600:440};
        gpu_tab=false;render();snapshot(w==760?"cpu-760":"cpu-620");
        // The four-CPU overview uses the same height and tile position as one CPU.
        const auto layout=cpu_layout();
        const int x=layout.x,top=layout.top,cw=layout.tile_w;
        assert(pixels[(CPU_GRAPH_Y+layout.graph_h+1)*w+x+layout.w/2]==BG);
        for(int i=0;i<4;++i)assert(pixels[(top+8)*w+x+i*(cw+CPU_TILE_GAP)+5]==(i==2?CPU_FILL:CARD));
        handle_event({1,pane_x()+pane_w()-10,83,1,0,0});assert(logical_grid);
        render();snapshot(w==760?"logical-760":"logical-620");
        handle_event({1,pane_x()+pane_w()-170,83,1,0,0});assert(!logical_grid);
        handle_event({1,30,153,1,0,0});assert(gpu_tab);render();snapshot(w==760?"gpu-760":"gpu-620");
    }
    gpu.device=GPU_RTX5080;
    gpu_name(adapter,sizeof(adapter));
    assert(!strcmp(adapter,"NVIDIA GeForce RTX 5080"));
    display_info={0x3faf,200000,1999,1};
    gpu.actual_mhz=2520;
    for(int w:widths){
        surface={pixels,w,w==760?600:440};
        gpu_tab=true;render();snapshot(w==760?"rtx-760":"rtx-620");
    }
    gpu.accelerated=gpu.clock_valid=gpu.timing_valid=0;
    render();snapshot("rtx-fallback");
    // One logical CPU uses a short graph and a single compact tile at both
    // supported window sizes; the logical-processor toggle stays usable.
    logical={};mock_cpu.count=1;mock_topology={1,1,1,0,{}};
    mock_cpu.cpus[0]={0,0,0,0};mock_gpu={};
    for(unsigned t=0;t<=60;++t){
        mock_cpu.tick_ms=66000+t*1000;
        mock_cpu.cpus[0].sampled_at+=1000;
        mock_cpu.cpus[0].idle_cycles+=1000-(90+(t*17)%85+((t>15&&t<31)?(15-(t>23?t-23:23-t))*25:0));
        refresh();
    }
    gpu_tab=false;
    for(int w:widths){
        int h=w==760?600:440;
        surface={pixels,w,h};render();
        const auto layout=cpu_layout();
        const int x=layout.x,y=layout.top;
        assert(pixels[(y+8)*w+x+5]==CARD);
        assert(pixels[(y+8)*w+x+pane_w()/2]==BG);
        assert(pixels[(CPU_GRAPH_Y+layout.graph_h+1)*w+x+layout.w/2]==BG);
        snapshot(w==760?"single-cpu-760":"single-cpu-620");
        handle_event({1,x+pane_w()-10,83,1,0,0});assert(logical_grid);
        render();
        assert(pixels[123*w+x+5]==CARD&&pixels[123*w+x+pane_w()/2]==BG);
        handle_event({1,x+pane_w()-170,83,1,0,0});assert(!logical_grid);
    }
    // At minimum size, eight tiles fit at once; wheel, track, and thumb reach the rest.
    logical={};mock_cpu.count=32;mock_topology={32,16,1,0,{}};
    for(unsigned i=0;i<32;++i)mock_cpu.cpus[i]={i,i==31?CPU_INFO_COMPOSITOR:0,10000,1000};
    mock_cpu.tick_ms+=1000;refresh();
    for(unsigned i=0;i<32;++i){mock_cpu.cpus[i].sampled_at+=1000;mock_cpu.cpus[i].idle_cycles+=i==31?0:1000;}
    mock_cpu.tick_ms+=1000;refresh();
    assert(logical.aggregate_valid&&logical.total==31&&logical.cpu[31]==1000);
    surface={pixels,620,440};render();
    const auto narrow=cpu_layout();
    const int x=narrow.x,w=surface.w,cw=narrow.tile_w,second=narrow.top+narrow.tile_h+CPU_TILE_GAP;
    assert(narrow.limit==6&&narrow.visible==2);
    assert(pixels[(second+8)*w+x+3*(cw+CPU_TILE_GAP)+5]==CARD);
    assert(pixels[(narrow.top+8)*w+narrow.bar_x+5]==0xff8e74af);
    handle_event({4,x+10,second+8,0,0,-1});assert(cpu_scroll_row()==1);
    handle_event({1,narrow.bar_x+5,narrow.top+narrow.room-2,1,0,0});assert(cpu_scroll_row()==3);
    handle_event({1,narrow.bar_x+5,narrow.thumb_y(cpu_scroll_row())+5,1,0,0});
    handle_event({3,x,narrow.top+narrow.room+10,0,0,0});assert(cpu_scroll_row()==6);
    handle_event({2,x,narrow.top,1,0,0});
    handle_event({3,x,narrow.top,0,0,0});assert(cpu_scroll_row()==6&&cpu_drag_offset<0);
    render();assert(pixels[(second+8)*w+x+3*(cw+CPU_TILE_GAP)+5]==CPU_FILL);
    handle_event({1,x+narrow.w-10,83,1,0,0});assert(logical_grid);
    render();
    const auto grid=cpu_layout();
    handle_event({4,x+10,grid.top+8,0,0,-100});
    render();
    assert(cpu_scroll_row()==grid.limit);
    const int last_row=grid.rows-1-grid.limit;
    assert(pixels[(grid.top+last_row*(grid.tile_h+CPU_TILE_GAP)+8)*w+x+3*(grid.tile_w+CPU_TILE_GAP)+5]==CPU_FILL);
    handle_event({1,x+narrow.w-170,83,1,0,0});assert(!logical_grid&&cpu_scroll_row()==6);
    const int wide_widths[]={1280,1920};
    auto prior=narrow;
    for(int width:wide_widths){
        surface={pixels,width,width==1280?720:1080};render();
        const auto wide=cpu_layout();
        assert(wide.w>prior.w&&wide.graph_h>prior.graph_h&&wide.tile_h>prior.tile_h&&wide.tile_w>prior.tile_w);
        assert(wide.graph_h*5<=(wide.w-CHART_AXIS_W)*2&&wide.graph_h*5>(wide.w-CHART_AXIS_W)*2-5);
        assert(wide.tile_h*8<=wide.tile_w*3&&wide.tile_h*8>wide.tile_w*3-8);
        assert(cpu_scroll_row()<=wide.limit&&wide.visible>=2);
        assert(pixels[CPU_GRAPH_Y*width+wide.x+wide.w-1]==LINE);
        assert(wide.w==pane_w()||pixels[CPU_GRAPH_Y*width+wide.x+wide.w]==BG);
        handle_event({1,wide.x+wide.w-10,83,1,0,0});assert(logical_grid);
        const auto wide_grid=cpu_layout();
        assert(wide_grid.w==wide.w&&wide_grid.tile_h>grid.tile_h&&wide_grid.tile_h==wide_grid.tile_w*3/8);
        handle_event({1,wide.x+wide.w-170,83,1,0,0});assert(!logical_grid);
        prior=wide;
    }
    // A very wide but shallow client is constrained by height, not stretched.
    surface={pixels,1920,440};render();
    assert(cpu_layout().w==narrow.w&&cpu_layout().graph_h==narrow.graph_h);
    auto prior_gpu_reads=gpu_reads, prior_cpu_reads=cpu_reads, prior_kernel_reads=kernel_reads;
    handle_event({5,0,0,'k',0,0});assert(!performance&&kernel_details);
    assert(gpu_reads==prior_gpu_reads&&cpu_reads==prior_cpu_reads&&kernel_reads>prior_kernel_reads);
    handle_event({5,0,0,'p',0,0});assert(!performance&&!kernel_details);
    puts("Task Manager tabs, CPU aggregate, GPU gaps, and layout sizes passed");
}
