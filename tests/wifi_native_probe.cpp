#include "user/native_ui.h"
#include "user/wifi/frames.h"
volatile uint32_t wifi_security_probe_result=1;
static void finish(unsigned value){wifi_security_probe_result=value;for(;;)native_call(35,100);}
extern "C" void _start(){
    using namespace native_wifi;
    if(psa_crypto_init()!=PSA_SUCCESS)finish(2);
    const uint8_t phrase[8]={'p','a','s','s','w','o','r','d'},ssid[4]={'I','E','E','E'};
    const uint8_t expected[32]={0xf4,0x2c,0x6f,0xc5,0x2d,0xf0,0xeb,0xef,0x9e,0xbb,0x4b,0x90,0xb3,0x8a,0x5f,0x90,0x2e,0x83,0xfe,0x1b,0x13,0x5a,0x70,0xe2,0x3a,0xed,0x76,0x2e,0x97,0x10,0xa1,0x2e};
    uint8_t pmk[32],random[32];if(!derive_pmk(phrase,8,ssid,4,pmk)||!equal_secret(pmk,expected,32))finish(3);
    if(psa_generate_random(random,32)!=PSA_SUCCESS)finish(4);
    unsigned any=0;for(unsigned i=0;i<32;++i)any|=random[i];if(!any)finish(5);
    CcmpKey sender,receiver;uint8_t tk[16],ap[6]={2,1,2,3,4,5},aad[22]{},plain[16]{},cipher[24],decoded[16];
    for(unsigned i=0;i<16;++i)tk[i]=i;
    if(!sender.install(tk)||!receiver.install(tk))finish(6);unsigned bytes;uint64_t pn;
    if(!sender.encrypt(ap,16,aad,22,plain,16,cipher,24,bytes,pn)||pn!=1||bytes!=24)finish(7);
    if(!receiver.decrypt(ap,16,pn,aad,22,cipher,24,decoded,16,bytes)||bytes!=16||!equal_secret(plain,decoded,16))finish(8);
    if(receiver.decrypt(ap,16,pn,aad,22,cipher,24,decoded,16,bytes)||sender.install(tk)||sender.transmit!=1)finish(9);
    sender.clear();receiver.clear();erase(pmk,32);erase(random,32);erase(tk,16);finish(0x600d);
}
