#include <cassert>
#include <cstdio>
#include <cstring>
#include "src/arch/tpm_capability.h"
#include "src/arch/tpm_handoff.h"
#include "src/arch/tpm_replay.h"
using namespace tpm_capability;
static void test_replay(bool legacy){
    using namespace tpm_handoff;
    uint8_t log[512]{},expected[102]{};
    unsigned pos=0,last=0,width=legacy?20:32;
    auto put=[&](unsigned v,unsigned n=4){
        for(unsigned i=0;i<n;++i)log[pos++]=uint8_t(v>>(8*i));
    };
    if(!legacy){
        put(0);put(3);pos+=20;put(33);
        memcpy(log+pos,"Spec ID Event03",16);pos+=24;
        put(1);put(11,2);put(32,2);put(0,1);
    }
    for(unsigned i=0;i<3;++i){
        last=pos;
        put(i==0?0:i==1?4:7);put(1);
        if(!legacy){put(1);put(11,2);}
        expected[i*(width+2)]=log[pos]=i+1;
        pos+=width;put(0);
    }
    // Check framing and PCR ordering independently of the hash implementation.
    auto verify=[&](unsigned n){
        return tpm_replay::verify({log,n},last,legacy,legacy?4:11,expected,
            [](auto in,unsigned len,auto out){memcpy(out,in+len/2,len/2);return true;});
    };
    assert(verify(pos)==matched);
    for(unsigned i=0;i<pos;++i)assert(verify(i)==malformed);
    log[pos-4-width]^=1;
    assert(verify(pos)==mismatch);
    log[pos-1]=255;
    assert(verify(pos)==malformed);
}
static void test_handoff(){
    using namespace tpm_handoff;
    Table system{0x5453595320494249ULL,{},1,0x2000};
    Entry entry{id,0x3000};
    Record report;
    auto query_report=[&](){
        return lookup(0x1000,[&](uint64_t p,uint64_t size)->const void*{
            if(p==0x1000&&size==sizeof(system))return &system;
            if(p==0x2000&&size==sizeof(entry))return &entry;
            if(p==0x3000&&size==sizeof(report))return &report;
            return nullptr;
        });
    };
    assert(strstr(query_report(),"unavailable"));
    report.result=failed;assert(strstr(query_report(),"failed"));
    report.result=sha1;assert(strstr(query_report(),"SHA-1 compatibility"));
    report.result=sha256;assert(strstr(query_report(),"SHA-256"));
    report.version=1;assert(!query_report());report.version=2;
    report.size--;assert(!query_report());report.size++;
    report.magic++;assert(!query_report());report.magic--;
    entry.address++;assert(!query_report());entry.address--;
    entry.guid.d[7]++;assert(!query_report());entry.guid=id;
    system.count=513;assert(!query_report());system.count=1;
    system.signature=0;assert(!query_report());
}
struct Controller {
    alignas(8) uint32_t words[256]{};
    unsigned starts=0;
    bool completion=true,accepted=true;
    Bank bank=Bank::sha256;
    bool reading=false,bad=false;
    Controller(){words[6]=words[9]=512;words[7]=words[10]=0x10100;}
    bool allowed(uint64_t p,unsigned n){return Region{0x10000,1024}.contains(p,n);}
    void* map(uint64_t p,unsigned n){assert(allowed(p,n));return (uint8_t*)words+(p-0x10000);}
    bool start(volatile uint32_t* r){
        ++starts;
        reading=((uint8_t*)(words+64))[9]==0x7e;
        if(reading){
            Read expected(bank);
            assert(!memcmp(words+64,expected.data,sizeof(expected.data)));
        }else assert(!memcmp(words+64,request,sizeof(request)));
        r[3]=1;return accepted;
    }
    bool wait(volatile uint32_t* r){
        if(!completion)return false;
        if(reading){
            auto p=(uint8_t*)(words+64);
            unsigned size=bank==Bank::sha256?32:20;
            unsigned len=28+3*(size+2);
            memset(p,0,len);
            p[0]=128;p[1]=1;p[5]=len;p[17]=1;p[19]=uint8_t(bank);
            p[20]=3;p[21]=bad?1:0x91;p[27]=3;
            for(unsigned i=28;i<len;i+=size+2)p[i+1]=size;
            r[3]=0;
            return true;
        }
        uint8_t answer[]={128,1,0,0,0,25,0,0,0,0,0,0,0,0,5,0,0,0,1,0,11,3,255,255,255};
        answer[20]=uint8_t(bank);
        memcpy(words+64,answer,sizeof(answer));r[3]=0;
        return true;
    }
};
int main(){
    test_replay(true);
    test_replay(false);
    test_handoff();
    // SHA-1 active, SHA-256 present but unallocated, SHA-384 active.
    uint8_t reply[]={128,1,0,0,0,37,0,0,0,0,0,0,0,0,5,0,0,0,3,
                     0,4,3,255,255,255, 0,11,3,0,0,0, 0,12,3,0,1,0};
    Banks banks;
    assert(strstr(parse(reply,sizeof(reply),&banks),"SHA-1 compatibility"));
    assert(banks.listed==7&&banks.active==5);
    reply[30]=1;
    parse(reply,sizeof(reply),&banks);
    assert(banks.select()==Bank::sha1);
    reply[28]=0x91;
    assert(strstr(parse(reply,sizeof(reply),&banks),"SHA-256 bank active"));
    assert(banks.active==7);
    reply[32]=0x77;
    parse(reply,sizeof(reply),&banks);
    assert(banks.active==0x80000003u);
    reply[33]=9;
    parse(reply,sizeof(reply),&banks);
    assert(!banks.listed&&!banks.active);
    Controller d;
    assert(!strcmp(query(d,0x10000),read_status(Bank::sha256)));
    assert(d.starts==2);
    Read check(Bank::sha256);
    auto* response=(uint8_t*)(d.words+64);
    for(unsigned n=0;n<130;++n)assert(!check.valid(response,n));
    response[29]=20;assert(!check.valid(response,130));
    d.bad=true;
    assert(strstr(query(d,0x10000),"invalid PCR")&&d.starts==4);
    d.bad=false;d.bank=Bank::sha1;
    assert(!strcmp(query(d,0x10000),read_status(Bank::sha1)));
    assert(d.starts==6);
    memcpy(response,reply,25);
    response[5]=25;response[18]=1;
    for(unsigned n=0;n<25;++n)assert(strncmp(parse(response,n),"passed",6));
    response[21]=4;assert(strncmp(parse(response,25),"passed",6));
    response[21]=3;response[20]=12;assert(strstr(parse(response,25),"no compatible"));
    response[9]=1;assert(strstr(parse(response,25),"error"));
    d.words[7]=0x10004;assert(strstr(query(d,0x10000),"overlap"));
    d.words[7]=0x11000;assert(strstr(query(d,0x10000),"outside"));
    d.words[7]=0x10100;d.words[3]=1;assert(strstr(query(d,0x10000),"busy"));
    assert(d.starts==6);
    d.words[3]=0;d.completion=false;assert(strstr(query(d,0x10000),"timeout"));
    d.words[3]=0;d.accepted=false;assert(strstr(query(d,0x10000),"start failed"));
    puts("PASS: TPM2 capability command, bank parsing, buffer bounds, failure and timeout");
}
