#include <cassert>
#include <cstdio>
#include <cstring>
#include "src/arch/tpm_capability.h"
using namespace tpm_capability;
struct Controller {
    alignas(8) uint32_t words[256]{};
    unsigned starts=0;
    bool completion=true,accepted=true;
    Controller(){words[6]=words[9]=512;words[7]=words[10]=0x10100;}
    bool allowed(uint64_t p,unsigned n){return Region{0x10000,1024}.contains(p,n);}
    void* map(uint64_t p,unsigned n){assert(allowed(p,n));return (uint8_t*)words+(p-0x10000);}
    bool start(volatile uint32_t* r){
        ++starts;
        assert(!memcmp(words+64,request,sizeof(request)));
        r[3]=1;return accepted;
    }
    bool wait(volatile uint32_t* r){
        if(!completion)return false;
        uint8_t answer[]={128,1,0,0,0,25,0,0,0,0,0,0,0,0,5,0,0,0,1,0,11,3,255,255,255};
        memcpy(words+64,answer,sizeof(answer));r[3]=0;
        return true;
    }
};
int main(){
    // SHA-1 active, SHA-256 present but unallocated, SHA-384 active.
    uint8_t reply[]={128,1,0,0,0,37,0,0,0,0,0,0,0,0,5,0,0,0,3,
                     0,4,3,255,255,255, 0,11,3,0,0,0, 0,12,3,0,1,0};
    Banks banks;
    assert(strstr(parse(reply,sizeof(reply),&banks),"no active SHA-256"));
    assert(banks.listed==7&&banks.active==5);
    reply[30]=1;
    assert(strstr(parse(reply,sizeof(reply),&banks),"SHA-256 bank active"));
    assert(banks.active==7);
    reply[32]=0x77;
    parse(reply,sizeof(reply),&banks);
    assert(banks.active==0x80000003u);
    reply[33]=9;
    parse(reply,sizeof(reply),&banks);
    assert(!banks.listed&&!banks.active);
    Controller d;
    assert(!strcmp(query(d,0x10000),"passed, SHA-256 bank active"));
    auto* response=(uint8_t*)(d.words+64);
    for(unsigned n=0;n<25;++n)assert(strncmp(parse(response,n),"passed",6));
    response[21]=4;assert(strncmp(parse(response,25),"passed",6));
    response[21]=3;response[20]=4;assert(strstr(parse(response,25),"no active"));
    response[9]=1;assert(strstr(parse(response,25),"error"));
    d.words[7]=0x10004;assert(strstr(query(d,0x10000),"overlap"));
    d.words[7]=0x11000;assert(strstr(query(d,0x10000),"outside"));
    d.words[7]=0x10100;d.words[3]=1;assert(strstr(query(d,0x10000),"busy"));
    assert(d.starts==1);
    d.words[3]=0;d.completion=false;assert(strstr(query(d,0x10000),"timeout"));
    d.words[3]=0;d.accepted=false;assert(strstr(query(d,0x10000),"start failed"));
    puts("PASS: TPM2 capability command, bank parsing, buffer bounds, failure and timeout");
}
