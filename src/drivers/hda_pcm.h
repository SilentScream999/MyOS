#ifndef WYZAR_HDA_PCM_H
#define WYZAR_HDA_PCM_H
// Included inside namespace hda, after the diagnostic transport/route helpers.
static uint64_t pcm_phys = 0;
static pid_t pcm_owner = 0;
static bool pcm_running = false, pcm_fault = false;
static bool pcm_paused = false;
static unsigned pcm_percent=100;
static bool pcm_muted=false;
static uint64_t pcm_gain_revision=1,pcm_gain_applied=0,pcm_gain_failed=0;
static bool pcm_device_open=false;
static unsigned pcm_kind=0;
static PcmMixer pcm_clients{};
static int16_t mix_output[PcmMixer::frames*2];
static void client_debug(){
    pcm_owner=pcm_clients.first();auto*c=pcm_clients.find(pcm_owner);
    pcm_paused=c&&c->paused;pcm_percent=c?c->percent:100;pcm_muted=c&&c->muted;
}
static Task* service_thread = nullptr;
static bool service_waiting=false,service_pending=true;
static uint64_t service_iterations=0,volume_failed_revision=0;
static void wake_service(){
    TtyIrqGuard guard;service_pending=true;
    // Do not shorten the worker's internal hardware/EC sleeps: only wake its
    // explicit event/deadline wait at the bottom of the service loop.
    if(service_waiting && service_thread && service_thread->state==TaskState::BLOCKED){
        service_thread->wake_at_tick=0;service_thread->state=TaskState::READY;
    }
}
static void task_departed(pid_t pid){
    TtyIrqGuard guard;
    if(auto*c=pcm_clients.find(pid)){c->abandoned=true;audio_events::notify();}
    if(g_fn_trace_owner==pid){g_fn_trace.deadline=0;audio_events::notify();}
}
static HdaPcmRing pcm{};
static uint64_t pcm_progress_tick = 0;
// High-frequency controls must not use print(): it synchronously redraws and
// damages the Boot Log window. Keep these diagnostics in the memory boot log.
static void control_log_hex(const char* label,uint64_t value){
    if(!POWER_DIAGNOSTICS)return;
    char text[32];to_hex(value,text);
    klog_print(label);klog_putc('\n');klog_print(text);klog_putc('\n');
}

static bool firmware_identity() {
    return thinkpad_audio_identity(active.id,
        pci_cfg_read32(active.ecam, active.start, active.bus, active.dev, active.fn, 0x2c), codec_id);
}
static bool apply_volume() {
    AudioVolume desired;uint64_t revision,gain_revision;
    {TtyIrqGuard guard;desired=volume;
        revision=g_audio_mixer.revision;gain_revision=pcm_gain_revision;}
    if (!live_route.count) {g_audio_mixer.applied=revision;pcm_gain_applied=gain_revision;return true;}
    unsigned dac = live_route.nodes[live_route.count - 1], pin = live_route.nodes[0];
    const auto& widget = widgets[dac];
    if (widget.caps & 4) {
        unsigned amp = desired.amp(widget.output_amp);
        if (!set(dac, 0x300, 0xb000 | amp)) return false;
        uint32_t left, right;
        if (!verb(dac, 0xb00, 0xa000, left) || !verb(dac, 0xb00, 0x8000, right) ||
            (left & 255) != amp || (right & 255) != amp) return false;
        control_log_hex("Audio: DAC volume amp (verified)", amp);
    }
    unsigned enable = 0x40 | (hda_pin_kind(widgets[pin]) == 2 && (widgets[pin].pin_caps & 8) ? 0x80 : 0);
    if(!set(pin, 0x707, desired.muted || !desired.percent ? 0 : enable))return false;
    g_audio_mixer.applied=revision;pcm_gain_applied=gain_revision;return true;
}
static bool consume_volume_keys() {
    bool changed = false;
    {TtyIrqGuard guard;
     g_audio_hotkeys.tick(g_tick_count);
     usb_media_repeat(g_tick_count,[](unsigned key){++g_usb_media_key_events;g_audio_hotkeys.queue(key);});}
    for (;;) {
        uint8_t key;
        { TtyIrqGuard guard; key = g_audio_hotkeys.pop(); }
        if (!key) break;
        control_log_hex("Audio: deferred multimedia make code", key);
        {TtyIrqGuard guard;g_audio_mixer.key(key);} changed = true;
    }
    if (g_audio_mixer.applied==g_audio_mixer.revision){pcm_gain_applied=pcm_gain_revision;return true;}
    if(changed){control_log_hex("Audio: volume percent", volume.percent);control_log_hex("Audio: muted", volume.muted);}
    return apply_volume();
}
static void pcm_stop(bool fault = false) {
    if (!stop_stream()) { ready = false; bus_master(false); fault = true; }
    pcm_running = false; pcm_fault |= fault;
}
static void pcm_disconnect() {
    pcm_stop();
    if (live_route.count) {
        set(live_route.nodes[live_route.count - 1], 0x706, 0);
        set(live_route.nodes[0], 0x707, 0);
    }
    live_route = {}; pcm_owner = 0;pcm_paused=false;
    pcm_device_open=false;pcm_kind=0;pcm_clients.reset_timeline();
    pcm_percent=100;pcm_muted=false;pcm_gain_applied=pcm_gain_revision;
}
static bool pcm_service() {
    if (!pcm_running) return !pcm_fault;
    unsigned position = r32(stream + 4);
    unsigned status = r8(stream + 3);
    uint64_t previous = pcm.consumed;
    if (position > pcm.capacity || (status & 0x18) || !pcm.advance(position & ~3u, g_tick_count)) {
        print((char*)(status & 0x10 ? "Audio: PCM descriptor DMA error" :
            status & 8 ? "Audio: PCM hardware FIFO error" :
            position > pcm.capacity ? "Audio: PCM invalid DMA position" : "Audio: PCM service deadline missed"));
        log_hex("Audio: PCM error stream status", status);
        log_hex("Audio: PCM error link position", position);
        log_hex("Audio: PCM error service gap ms", g_tick_count - pcm.tick);
        log_hex("Audio: PCM error queued bytes", pcm.written > pcm.consumed ? pcm.written - pcm.consumed : 0);
        pcm_stop(true); return false;
    }
    if (pcm.consumed != previous) pcm_progress_tick = g_tick_count;
    {TtyIrqGuard guard;pcm_clients.advance(pcm.consumed);}
    if (g_tick_count - pcm_progress_tick > 500) {
        print((char*)"Audio: PCM DMA stalled"); pcm_stop(true); return false;
    }
    // Reclaim only complete consumed pages, before the producer may reuse them.
    while (pcm.cleared + pcm.block <= pcm.consumed) {
        uint64_t address = HHDM + pcm_phys + pcm.cleared % pcm.capacity;
        memset((void*)address, 0, pcm.block); dma_flush(address, pcm.block);
        pcm.cleared += pcm.block;
    }
    if (pcm.consumed >= pcm.written) {
        pcm_stop(); // End of queued samples; no old audio is replayed on wrap.
    }
    return !pcm_fault;
}
static bool pcm_start() {
    if (pcm_running || !pcm.written || (pcm.consumed && pcm.consumed >= pcm.written)) return !pcm_fault;
    pcm.tick = pcm_progress_tick = g_tick_count;
    w8(stream + 3, 0x1c); fence(); w8(stream, 2);
    if (!wait([] { return r8(stream); }, 2, 2)) { pcm_fault = true; return false; }
    pcm_running = true; return true;
}
static bool pcm_buffer_valid(uint64_t address, uint64_t bytes) {
    if (!address || !bytes || bytes > 65536 || (bytes & 3) || address >= USERSPACE_END || bytes > USERSPACE_END - address) return false;
    for (uint64_t page = address & ~4095ULL; page <= ((address + bytes - 1) & ~4095ULL); page += 4096) {
        uint64_t table = read_cr3() & PTE_ADDR_MASK;
        for (int shift = 39; shift >= 12; shift -= 9) {
            uint64_t entry = ((uint64_t*)(HHDM + table))[(page >> shift) & 511];
            if ((entry & (PRESENT | USER)) != (PRESENT | USER)) return false;
            if (shift == 12 || ((shift == 30 || shift == 21) && (entry & HUGE))) break;
            table = entry & PTE_ADDR_MASK;
        }
    }
    return true;
}
static bool program_pcm_stream(const HdaRoute& route) {
    if (!stop_stream()) return false;
    w8(stream, 1);
    bool self_clear = active.id == 0x26688086 && (codec_id >> 16) == 0x1af4 && !(r8(stream) & 1);
    if (!self_clear && !wait([] { return r8(stream); }, 1, 1)) return false;
    w8(stream, 0);
    if (!wait([] { return r8(stream); }, 1, 0) || !configure_route(route, format)) return false;
    if (!pcm_phys) pcm_phys = alloc_phys_pages(pcm.capacity / pcm.block);
    if (!dma_address_ok(pcm_phys, pcm.capacity)) return false;
    memset((void*)(HHDM + pcm_phys), 0, pcm.capacity); dma_flush(HHDM + pcm_phys, pcm.capacity);
    struct Descriptor { uint64_t address; uint32_t length, flags; };
    auto* bdl = (Descriptor*)(HHDM + dma_phys + 3072);
    constexpr unsigned descriptors = HdaPcmRing::capacity / HdaPcmRing::block;
    static_assert(3072 + descriptors * sizeof(Descriptor) <= 4096);
    for (unsigned i = 0; i < descriptors; ++i) bdl[i] = {pcm_phys + i * 4096, 4096, 0};
    dma_flush((uint64_t)bdl, descriptors * sizeof(Descriptor));
    w32(stream + 0x18, (uint32_t)(dma_phys + 3072)); w32(stream + 0x1c, (dma_phys + 3072) >> 32);
    w32(stream + 8, pcm.capacity); w16(stream + 0xc, descriptors - 1); w16(stream + 0x12, format);
    w8(stream + 2, 0x10); w8(stream + 3, 0x1c);
    pcm = {}; pcm_running = false; live_route = route;
    return true;
}
// Hold the same hardware ownership used by the service and syscalls through
// S3. Software queues, client identities and mixer settings stay in RAM.
struct SleepAudio {
    bool owned=false, parked=false, woke=false;
    unsigned slot=0;
    uint32_t bar_low=0,bar_high=0,old_codec=0;

    bool acquire(){
        if(!device_count)return true;
        if(!attempted)control_legacy(0,0);
        for(unsigned i=0;i<200;++i){
            {
                TtyIrqGuard guard;
                if(!busy){busy=true;owned=true;return true;}
            }
            sleep_ms(5);
        }
        return false;
    }

    bool park(){
        if(!owned||!mmio)return true;
        if(!ready)return false;
        // Only the already mixed tail is drained. Producers can continue to
        // enqueue samples, and paused clients retain their original position.
        while(pcm_running){
            if(!pcm_service())return false;
            if(pcm_running)sleep_ms(2);
        }
        slot=(mmio-mmio_base)/0x10000;
        bar_low=pci_cfg_read32(active.ecam,active.start,active.bus,active.dev,active.fn,0x10);
        bar_high=pci_cfg_read32(active.ecam,active.start,active.bus,active.dev,active.fn,0x14);
        uint64_t physical=(bar_low&~15u);
        if((bar_low&6)==4)physical|=(uint64_t)bar_high<<32;
        if(slot>=device_count||physical!=bars[slot])return false;
        old_codec=codec_id;
        if(!stop_stream())return false;
        parked=true;
        w32(0x20,0);w8(0x4c,0);w8(0x5c,0);
        bool stopped=wait([]{return r8(0x4c)|r8(0x5c);},2,0);
        bus_master(false);
        return stopped;
    }

    bool resume(){
        auto read=[&](unsigned reg){return pci_cfg_read32(active.ecam,active.start,active.bus,active.dev,active.fn,reg);};
        auto write=[&](unsigned reg,uint32_t value){pci_cfg_write32(active.ecam,active.start,active.bus,active.dev,active.fn,reg,value);};
        if(read(0)!=active.id||!power_up_controller())return false;
        pci_cfg_write16(active.ecam,active.start,active.bus,active.dev,active.fn,4,(uint16_t)read(4)&~6u);
        if((bar_low&6)==4)write(0x14,bar_high);
        write(0x10,bar_low);
        if(read(0x10)!=bar_low||((bar_low&6)==4&&read(0x14)!=bar_high))return false;
        if(!init_device(devices[slot],slot,true)||codec_id!=old_codec)return false;
        if(woke && firmware_identity()){
            int64_t result=-2;
            for(unsigned i=0;i<100&&result==-2;++i){
                result=thinkpad_audio::control(true,3,true);
                if(result==-2)sleep_ms(2);
            }
            if(!result)thinkpad_audio::configure_linux_hotkeys(true);
            else print((char*)"ThinkPad hotkeys: wake configuration failed");
        }
        if(pcm_device_open&&!pcm_fault){
            HdaRoute route{};
            if(!hda_select_output_route(widgets,pcm_kind,route)||!program_pcm_stream(route))return false;
            pcm_clients.reset_timeline();
            if(!apply_volume())return false;
        }
        return true;
    }

    ~SleepAudio(){
        if(!owned)return;
        if(parked){
            if(resume()){POWER_DETAIL(print((char*)"Audio: HDA resumed"));}
            else{
                if(pci_cfg_read32(active.ecam,active.start,active.bus,active.dev,active.fn,0)==active.id)
                    bus_master(false);
                ready=false;pcm_fault=true;pcm_running=false;pcm_device_open=false;
                live_route={};mmio=0;
                print((char*)"Audio: HDA restore failed");
            }
        }
        TtyIrqGuard guard;busy=false;audio_events::notify();
    }
};

static int64_t pcm_open(unsigned kind, unsigned requested_rate) {
    if (!g_current_task||pcm_clients.find(g_current_task->pid)) return -2;
    if(pcm_device_open){
        if(pcm_fault)return -1;if(kind&&kind!=pcm_kind)return -3;
        TtyIrqGuard guard;if(!pcm_clients.open(g_current_task->pid))return -2;
        client_debug();klog_print("Audio: PCM stream opened\n");return requested_rate?48000:0;
    }
    if (!kind) {
        // Prefer plugged headphones when pin presence detection is advertised.
        kind = available & 2 ? 1 : available & 4 ? 2 : 3;
        for (unsigned n = 1; n < 256; ++n) if (hda_pin_kind(widgets[n]) == 2 && (widgets[n].pin_caps & 4)) {
            uint32_t sense;
            if (verb(n, 0xf09, 0, sense) && (sense & 0x80000000u)) { kind = 2; break; }
        }
    }
    HdaRoute route{};
    if (kind > 3 || !(available & (1u << kind)) || !hda_select_output_route(widgets, kind, route)) return -3;
    unsigned rate = 48000; // All clients negotiate this common mixing format.
    if (firmware_identity() && thinkpad_audio::control(true, 1) < 0) {
        print((char*)"Audio: firmware unmute failed; inspect ThinkPad audio diagnostics"); return -1;
    }
    if (!program_pcm_stream(route)) return -1;
    pcm_fault = false; pcm_paused = false; pcm_owner = g_current_task->pid;
    pcm_percent=100;pcm_muted=false;++pcm_gain_revision;
    pcm_device_open=true;pcm_kind=kind;
    g_audio_mixer.applied=0; // Route setup resets amps; reapply the master gain.
    {TtyIrqGuard guard;pcm_clients.reset_timeline();pcm_clients.open(g_current_task->pid);client_debug();}
    print((char*)"Audio: PCM stream opened");
    log_hex("Audio: PCM sample rate Hz", rate);
    log_hex("Audio: PCM DMA ring bytes", pcm.capacity);
    return requested_rate ? rate : 0;
}
static int64_t pcm_write(uint64_t address, unsigned bytes, bool nonblocking = false) {
    if(!g_current_task)return -1;
    if (!pcm_buffer_valid(address, bytes)) return -4;
    unsigned done = 0;
    while (done < bytes) {
        if(g_current_task->interrupt_requested||pcm_fault)return done?done:-1;
        unsigned count;
        {TtyIrqGuard guard;auto*c=pcm_clients.find(g_current_task->pid);if(!c)return done?done:pcm_clients.count()?-2:-1;
            count=pcm_clients.write(*c,(const int16_t*)(address+done),bytes-done);
            if(c->written-c->mixed>=32768)c->started=true;
            if(count)audio_events::notify();}
        done+=count;if(!count){if(nonblocking)return done;sleep_ms(2);}
    }
    return done;
}
static void mix_service(){
    if(!pcm_device_open||!pcm_service())return;
    // At most ~85 ms is committed to hardware. Controls affect subsequent
    // blocks; a paused/closed stream has only this bounded already-mixed tail.
    while(pcm.space()>=PcmMixer::bytes){
        if(pcm.written>pcm.consumed&&pcm.written-pcm.consumed>=16384)break;
        if(pcm.written<pcm.consumed)pcm.written=pcm.consumed;
        unsigned n;
        {TtyIrqGuard guard;n=pcm_clients.mix(mix_output,pcm.written);}
        if(!n)break;
        if(!(widgets[live_route.nodes[live_route.count-1]].caps&4)){
            AudioVolume master;{TtyIrqGuard guard;master=volume;}
            for(unsigned i=0;i<n/2;++i)mix_output[i]=master.muted?0:(int32_t)mix_output[i]*(int32_t)master.percent/100;
        }
        unsigned offset=pcm.written%pcm.capacity,first=pcm.capacity-offset;if(first>n)first=n;
        memcpy((void*)(HHDM+pcm_phys+offset),mix_output,first);dma_flush(HHDM+pcm_phys+offset,first);
        if(first<n){memcpy((void*)(HHDM+pcm_phys),(char*)mix_output+first,n-first);dma_flush(HHDM+pcm_phys,n-first);}
        pcm.written+=n;
    }
    pcm_start();
}
// Shared controls: 6=status, 7=open(kind), 8=write(ptr,bytes), 9=drain,
// 10=close, 11=volume(0..100), 12=mute(0=off,1=on,2=toggle),
// 13=try-write(ptr,bytes), 14=pause(1)/resume(0), 15=queued(start=0/1),
// 16=played bytes, 17=stream volume(arg=0..100,bytes=mute 0/1).
// Each PID owns one independent software stream. Only the service touches DMA.
static int64_t control(uint64_t action, uint64_t arg, uint64_t bytes = 0) {
    if (action <= 5) {
        if ((pcm_clients.count()||pcm_running) && (action == 1 || action == 2)) return -2;
        return control_legacy(action, arg);
    }
    if (action > 17 || (action == 11 && arg > 100) || (action == 12 && arg > 2) ||
        (action == 17 && (arg>100 || bytes>1)) ||
        ((action == 14 || action == 15) && arg > 1) || (action == 16 && arg)) return -4;
    if (action == 6) return volume.percent | ((uint64_t)volume.muted << 8);
    if((action==8||action==13)&&bytes>65536)return -4;
    if(action==7){
        if(arg>3||(bytes&&bytes!=44100&&bytes!=48000))return -4;
        // Joining an existing device is purely a queue allocation. It must
        // not fail just because the hardware worker is filling a DMA block.
        TtyIrqGuard guard;
        if(pcm_device_open&&!pcm_fault&&pcm_clients.count())return pcm_open(arg,bytes);
    }
    if(action == 8 || action == 13)return pcm_write(arg,bytes,action==13);
    if(action == 9){
        for(;;){
            {TtyIrqGuard guard;auto*c=g_current_task?pcm_clients.find(g_current_task->pid):nullptr;
                if(!c)return pcm_clients.count()?-2:-1;
                if(pcm_fault||c->paused||g_current_task->interrupt_requested)return -1;
                c->started=true;if(!c->queued()){klog_print("Audio: PCM drain completed\n");return 0;}audio_events::notify();}
            sleep_ms(2);
        }
    }
    if(action==10||action==14||action==17||(action==15&&arg)){
        TtyIrqGuard guard;
        auto*c=g_current_task?pcm_clients.find(g_current_task->pid):nullptr;if(!c)return pcm_clients.count()?-2:-1;
        if(action==10)pcm_clients.close(c->owner);
        else if(pcm_fault)return -1;
        else if(action==14)c->paused=arg;
        else if(action==17){c->percent=arg;c->muted=bytes;++pcm_gain_revision;}
        else c->started=true;
        int64_t result=action==15?(int64_t)c->queued():0;
        client_debug();audio_events::notify();return result;
    }
    if(action == 16 || (action == 15 && !arg)) {
        // Read the service's latest counters without acquiring hardware or
        // waking its worker. A paused player's elapsed-time UI must not turn
        // an event-driven audio service back into a periodic poller.
        TtyIrqGuard guard;
        auto*c=g_current_task?pcm_clients.find(g_current_task->pid):nullptr;
        if(!c)return pcm_clients.count()?-2:-1;
        if(pcm_fault)return -1;
        return action==16?(int64_t)c->played:(int64_t)c->queued();
    }
    if (!attempted && control_legacy(0, 0) < 0) return -1;
    { TtyIrqGuard guard; if (busy) return -2; busy = true; }
    int64_t result = -1;
    if (action == 11 || action == 12) {
        {TtyIrqGuard guard;
        if (action == 11) g_audio_mixer.percent(arg);
        else g_audio_mixer.mute(arg);}
        result = apply_volume() ? 0 : -1;
    } else if (ready && action == 7) result = arg <= 3 && (!bytes || bytes == 44100 || bytes == 48000) ? pcm_open(arg, bytes) : -4;
    { TtyIrqGuard guard; busy = false;audio_events::notify(); }
    return result;
}
static void poll_hotkeys() {
    { TtyIrqGuard guard; if (busy) return; busy = true; }
    {TtyIrqGuard guard;
        for(auto&c:pcm_clients.streams)if(c.owner){bool alive=false;Task*t=g_task_list;
            if(t)do{if(t->pid==c.owner&&t->state!=TaskState::DEAD&&!t->interrupt_requested)alive=true;t=t->next;}while(t!=g_task_list);
            if(c.abandoned||!alive)pcm_clients.close(c.owner);
        }client_debug();}
    bool volume_ok=consume_volume_keys();
    if(pcm_device_open){
        if(!pcm_clients.count())pcm_disconnect();
        else if(!volume_ok)pcm_stop(true); // Never leave stale DMA replaying after codec failure.
        else mix_service();
    }
    volume_failed_revision=volume_ok?0:g_audio_mixer.revision;
    pcm_gain_failed=volume_ok?0:pcm_gain_revision;
    fn_probe::poll();
    { TtyIrqGuard guard; busy = false; }
}
// Called under the same IRQ guard used to publish BLOCKED. Producers cannot
// insert a key/mixer update between the final predicate check and sleeping.
// Zero means manual/event wake only. An owned but stopped PCM stream has no
// periodic work; owner exit is an explicit notification.
static uint64_t service_deadline(uint64_t now){
    if(busy)return 0; // The hardware owner notifies when it releases the driver.
    if(service_pending || (desktop_initialized && device_count && !attempted) ||
       g_audio_hotkeys.count || (g_audio_mixer.revision!=g_audio_mixer.applied &&
                                g_audio_mixer.revision!=volume_failed_revision) ||
       (pcm_owner && pcm_gain_revision!=pcm_gain_applied && pcm_gain_revision!=pcm_gain_failed))return now;
    uint64_t next=(pcm_running||(!pcm_fault&&pcm_clients.available()))?now+2:0;
    auto take=[&](uint64_t at){if(at && (!next || at<next))next=at;};
    if(g_audio_hotkeys.repeating)take(g_audio_hotkeys.repeat_at);
    take(usb_media_deadline());
    if(g_fn_trace.active(now))take(now+20<g_fn_trace.deadline?now+20:g_fn_trace.deadline);
    return next;
}
static void service_task() {
    {TtyIrqGuard guard;service_thread=g_current_task;audio_events::wake=wake_service;}
    __asm__ volatile("sti" ::: "memory"); // Fresh task contexts begin with IRQs masked.
    for (;;) {
        {TtyIrqGuard guard;service_pending=false;}
        ++service_iterations;
        // Initialize discovered HDA controllers and the matching firmware
        // hotkey path without requiring playback or the capture command.
        // Explicit audio calls share the same busy/attempted guard. Failure
        // remains bounded and is not retried on every service tick.
        if(__atomic_load_n(&desktop_initialized,__ATOMIC_ACQUIRE) && device_count && !attempted)
            control_legacy(0,0);
        poll_hotkeys();
        {TtyIrqGuard guard;
            uint64_t deadline=service_deadline(g_tick_count);
            if(deadline && deadline<=g_tick_count)continue;
            service_thread->wake_at_tick=deadline;
            service_thread->state=TaskState::BLOCKED;service_waiting=true;
            while(service_thread->state==TaskState::BLOCKED){
                schedule();if(service_thread->state==TaskState::BLOCKED)scheduler_idle_halt();
            }
            service_waiting=false;
        }
    }
}
#endif
