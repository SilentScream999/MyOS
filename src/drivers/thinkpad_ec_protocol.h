#ifndef WYZAR_THINKPAD_EC_PROTOCOL_H
#define WYZAR_THINKPAD_EC_PROTOCOL_H
#include <stdint.h>

// Preserve an observed event across status reads and deferred transactions.
// Query handshakes must not re-latch the indication being acknowledged.
struct ThinkpadEcEvents {
    bool pending=false,querying=false,query_sci_high=false;
    uint64_t observations=0,latched_queries=0;
    void observe(uint8_t status){
        bool high=status&0x20;
        if(high){
            ++observations;
            if(!querying||!query_sci_high)pending=true;
        }
        if(querying)query_sci_high=high;
    }
    bool begin_query(uint8_t status){
        if(status&0x20)pending=true;
        if(querying||!pending||(status&3))return false;
        pending=false;querying=true;query_sci_high=status&0x20;++latched_queries;
        return true;
    }
    void finish_query(){querying=false;}
};

// Interrupt delivery and query eligibility are separate. A transaction-complete
// GPE must wake the worker without manufacturing a QR_EC request.
struct ThinkpadEcDelivery {
    bool installed=false,suspended=false,pending=false;
    uint64_t interrupts=0;
    void interrupt(ThinkpadEcEvents& events,uint8_t status){
        ++interrupts;pending=true;events.observe(status);
    }
    void pause(){suspended=true;}
    void resume(){suspended=false;}
    void serviced(){pending=false;}
    bool may_arm(bool ready)const{return installed&&!suspended&&!pending&&ready;}
};

// ACPI EC byte protocol; callers serialize the complete read/modify/write with
// the firmware Global Lock. Never drain unexpected OBF data or issue QR_EC.
struct ThinkpadEcBurstResult {
    uint8_t initial=0,acknowledgement=0,final_status=0;
    bool enable_sent=false,ack_received=false,disable_sent=false,exited=false;
    bool success()const{return ack_received&&acknowledgement==0x90&&disable_sent&&exited;}
};
template<class In, class Out, class Wait>
struct ThinkpadEcProtocol {
    uint16_t data, command;
    In in; Out out; Wait wait;
    bool idle() { return wait([&] { return in(command); }, 3u, 0u); }
    bool input_ready() { return wait([&] { return in(command); }, 2u, 0u); }
    ThinkpadEcBurstResult rearm_events(){
        ThinkpadEcBurstResult result;
        result.initial=in(command);
        // Do not consume a byte left by an unrelated transaction.
        if(!idle()){result.final_status=in(command);return result;}
        out(command,0x82);result.enable_sent=true;
        if(wait([&]{return in(command);},3u,1u)){
            result.acknowledgement=in(data);result.ack_received=true;
        }
        // Always attempt BD_EC, even if the burst expired or its ACK timed
        // out. Conditional-on-BURST disable omits the empirical rearm edge.
        if(input_ready()){
            out(command,0x83);result.disable_sent=true;
            result.exited=wait([&]{return in(command);},0x13u,0u);
        }
        result.final_status=in(command);
        return result;
    }
    bool read(uint8_t address, uint8_t& value) {
        if (!idle()) return false;
        out(command, 0x80);
        if (!input_ready()) return false;
        out(data, address);
        if (!wait([&] { return in(command); }, 3u, 1u)) return false;
        value = in(data);
        return true;
    }
    bool write(uint8_t address, uint8_t value) {
        if (!idle()) return false;
        out(command, 0x81);
        if (!input_ready()) return false;
        out(data, address);
        if (!input_ready()) return false;
        out(data, value);
        return input_ready();
    }
};
// Only bit 6 is the documented Lenovo hardware mute gate. Volume and every
// unrelated bit are preserved. mode: 0=read, 1=unmute, 2=toggle mute.
template<class Read, class Write>
static int thinkpad_ec_audio_update(unsigned mode, Read read, Write write,
                                   uint8_t& before, uint8_t& after) {
    if (mode > 2 || !read(0x30, before)) return -1;
    after = before;
    if (!mode) return 0;
    uint8_t next = mode == 1 ? before & ~0x40u : before ^ 0x40u;
    if (next == before) return 0;
    if (!write(0x30, next) || !read(0x30, after)) return -1;
    return after == next ? 1 : -2;
}
// ACPI Global Lock state transition. Pending=bit 0, Owned=bit 1.
static inline uint32_t thinkpad_global_lock_claim(uint32_t old) {
    return (old & ~3u) | 2u | ((old & 2u) ? 1u : 0u);
}
static inline bool thinkpad_audio_identity(uint32_t controller, uint32_t subsystem, uint32_t codec) {
    return controller == 0x9d718086 && subsystem == 0x505b17aa && codec == 0x14f15111;
}
#endif
