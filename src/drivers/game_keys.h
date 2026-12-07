#ifndef WYZAR_GAME_KEYS_H
#define WYZAR_GAME_KEYS_H
#include <stdint.h>
// Serialized by the kernel gate / IRQ guard. USB identity survives list compaction.
struct GameKeySource { uintptr_t id; uint8_t keys[32]; };
static GameKeySource g_game_keys[9]{};
static void game_keys_remove(uintptr_t id){for(auto&s:g_game_keys)if(s.id==id)s={};}
static uint8_t* game_keys_source(uintptr_t id){
    for(auto&s:g_game_keys)if(s.id==id)return s.keys;
    for(auto&s:g_game_keys)if(!s.id){s.id=id;return s.keys;}return nullptr;
}
static void game_key_set(uint8_t*keys,unsigned key,bool held){if(!keys||!key||key>255)return;uint8_t bit=1u<<(key&7);if(held)keys[key/8]|=bit;else keys[key/8]&=~bit;}
static void game_keys_usb(uintptr_t id,const uint8_t*report){
    auto*keys=game_keys_source(id);if(!keys)return;
    for(unsigned i=2;i<8;++i)if(report[i]&&report[i]<=3)return; // retain state on rollover
    for(unsigned i=0;i<32;++i)keys[i]=0;
    for(unsigned i=0;i<8;++i)game_key_set(keys,0xe0+i,report[0]&(1u<<i));
    for(unsigned i=2;i<8;++i)game_key_set(keys,report[i],true);
}
static unsigned game_ps2_usage(unsigned scan,bool extended){
    if(extended){switch(scan){case 0x1c:return 0x58;case 0x1d:return 0xe4;case 0x38:return 0xe6;
        case 0x48:return 0x52;case 0x50:return 0x51;case 0x4b:return 0x50;case 0x4d:return 0x4f;
        case 0x47:return 0x4a;case 0x4f:return 0x4d;case 0x49:return 0x4b;case 0x51:return 0x4e;
        case 0x52:return 0x49;case 0x53:return 0x4c;case 0x5b:return 0xe3;case 0x5c:return 0xe7;default:return 0;}}
    static const uint8_t map[]={0,0x29,0x1e,0x1f,0x20,0x21,0x22,0x23,0x24,0x25,0x26,0x27,0x2d,0x2e,0x2a,0x2b,
        0x14,0x1a,0x08,0x15,0x17,0x1c,0x18,0x0c,0x12,0x13,0x2f,0x30,0x28,0xe0,0x04,0x16,
        0x07,0x09,0x0a,0x0b,0x0d,0x0e,0x0f,0x33,0x34,0x35,0xe1,0x31,0x1d,0x1b,0x06,0x19,
        0x05,0x11,0x10,0x36,0x37,0x38,0xe5,0x55,0xe2,0x2c,0x39,0x3a,0x3b,0x3c,0x3d,0x3e,
        0x3f,0x40,0x41,0x42,0x43,0x53,0x47,0x5f,0x60,0x61,0x56,0x5c,0x5d,0x5e,0x57,0x59,
        0x5a,0x5b,0x62,0x63,0,0,0x64,0x44,0x45};
    return scan<sizeof(map)?map[scan]:0;
}
static void game_keys_ps2(uint8_t scan,bool extended){game_key_set(game_keys_source(1),game_ps2_usage(scan&127,extended),!(scan&128));}
static void game_keys_collect(uint8_t*out){for(unsigned i=0;i<32;++i){out[i]=0;for(const auto&s:g_game_keys)out[i]|=s.keys[i];}}
#endif
