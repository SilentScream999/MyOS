#include <cassert>
#include <cstdio>
#include "src/drivers/game_keys.h"
#include "src/gui/game_input.h"
static bool held(unsigned key){uint8_t out[32];game_keys_collect(out);return out[key/8]&(1u<<(key&7));}
int main(){
    game_keys_ps2(0x11,false);assert(held(0x1a)); // W
    game_keys_ps2(0x91,false);assert(!held(0x1a));
    game_keys_ps2(0x48,true);assert(held(0x52));game_keys_ps2(0xc8,true);assert(!held(0x52));
    game_keys_ps2(0x1d,false);game_keys_ps2(0x1d,true);assert(held(0xe0)&&held(0xe4));
    game_keys_ps2(0x9d,false);assert(!held(0xe0)&&held(0xe4));game_keys_ps2(0x9d,true);
    uint8_t report[8]={2,0,0x1a,0x04};game_keys_usb(4096,report);assert(held(0xe1)&&held(0x1a)&&held(4));
    game_keys_usb(8192,report);game_keys_remove(4096);assert(held(0x1a));
    uint8_t rollover[8]={0,0,1,1,1,1,1,1};game_keys_usb(8192,rollover);assert(held(0x1a));
    uint8_t empty[8]{};game_keys_usb(8192,empty);assert(!held(0x1a)&&!held(0xe1));
    game_keys_usb(8192,report);game_keys_remove(8192);assert(!held(0x1a));
    for(unsigned i=0;i<128;++i){assert(game_ps2_usage(i,false)<256);assert(game_ps2_usage(i,true)<256);}
    puts("PASS: PS/2 make/break, USB modifiers/releases/rollover and independent device removal");
}
