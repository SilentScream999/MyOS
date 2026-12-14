#ifndef WYZAR_DNS_H
#define WYZAR_DNS_H
#include "stack.h"
namespace net {
inline bool dns_equal(const char* a,const char* b){while(*a&&*a==*b){++a;++b;}return *a==*b;}
inline unsigned dns_length(const char* p){unsigned n=0;while(p[n])++n;return n;}
inline bool dns_canonical(const char* input,unsigned length,char* output){
    if(length&&input[length-1]=='.')--length;if(!length||length>253)return false;
    unsigned label=0;
    for(unsigned i=0;i<length;++i){unsigned c=(unsigned char)input[i];if(c>='A'&&c<='Z')c+=32;
        if(c=='.'){if(!label||label>63)return false;label=0;}
        else {if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_'))return false;if(++label>63)return false;}
        output[i]=(char)c;
    }if(!label)return false;output[length]=0;return true;
}
// Decode compressed names with a bounded, backward-only pointer walk. The
// consumed cursor follows only the original encoding, not the pointed-to bytes.
inline bool dns_name(const uint8_t* packet,unsigned length,unsigned& cursor,char* output){
    unsigned at=cursor,used=0,steps=0;bool jumped=false;
    for(;;){
        if(at>=length||++steps>128)return false;unsigned size=packet[at++];
        if((size&0xc0)==0xc0){
            if(at>=length)return false;unsigned target=((size&63)<<8)|packet[at++];
            if(target<12||target>=at-2)return false;if(!jumped)cursor=at;jumped=true;at=target;continue;
        }
        if(size&0xc0||size>63||size>length-at)return false;
        if(!size){if(!jumped)cursor=at;output[used]=0;return true;}
        if(used){if(used==253)return false;output[used++]='.';}
        if(used+size>253)return false;
        for(unsigned i=0;i<size;++i){unsigned c=packet[at++];if(c>='A'&&c<='Z')c+=32;
            if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_'))return false;output[used++]=(char)c;}
    }
}
inline unsigned dns_query(uint8_t* output,uint16_t id,const char* name){
    for(unsigned i=0;i<12;++i)output[i]=0;put16(output,id);put16(output+2,0x0100);put16(output+4,1);
    unsigned at=12;const char* p=name;
    while(*p){unsigned n=0;while(p[n]&&p[n]!='.')++n;output[at++]=(uint8_t)n;copy(output+at,p,n);at+=n;p+=n;if(*p)++p;}
    output[at++]=0;put16(output+at,1);put16(output+at+2,1);return at+4;
}
enum DnsResult {DnsIgnore,DnsAddress,DnsAlias,DnsNotFound,DnsFailure,DnsTruncated};
struct DnsAnswer {DnsResult result=DnsIgnore;uint32_t address=0,ttl=86400;char alias[254]{};};
inline DnsAnswer dns_answer(const uint8_t* packet,unsigned length,uint16_t id,const char* question){
    DnsAnswer answer;char name[254];unsigned at=12;
    if(length<12||length>512||get16(packet)!=id||(get16(packet+2)&0xf800)!=0x8000||get16(packet+4)!=1)return answer;
    if(!dns_name(packet,length,at,name)||!dns_equal(name,question)||at+4>length||get16(packet+at)!=1||get16(packet+at+2)!=1)return answer;
    at+=4;if(get16(packet+2)&0x0200){answer.result=DnsTruncated;return answer;}
    unsigned begin=at,answers=get16(packet+6),total=answers+get16(packet+8)+get16(packet+10);
    if(total>64||answers>32)return answer;
    // Validate complete record framing before interpreting any answer.
    for(unsigned i=0;i<total;++i){if(!dns_name(packet,length,at,name)||at+10>length)return answer;
        unsigned bytes=get16(packet+at+8);at+=10;if(bytes>length-at)return answer;at+=bytes;}
    if(at!=length)return answer;
    if(get16(packet+2)&0x0200){answer.result=DnsTruncated;return answer;}
    unsigned rcode=get16(packet+2)&15;
    if(rcode){answer.result=rcode==3?DnsNotFound:DnsFailure;return answer;}
    char current[254];copy(current,question,dns_length(question)+1);
    for(unsigned chain=0;chain<8;++chain){
        bool found_alias=false,found_address=false;char alias[254];uint32_t alias_ttl=86400,address=0,address_ttl=86400;
        at=begin;
        for(unsigned i=0;i<answers;++i){
            if(!dns_name(packet,length,at,name))return DnsAnswer{};
            unsigned type=get16(packet+at),klass=get16(packet+at+2),bytes=get16(packet+at+8);uint32_t ttl=get32(packet+at+4);at+=10;
            if(klass==1&&dns_equal(name,current)){
                if(type==1&&bytes==4){if(!found_address)address=get32(packet+at);found_address=true;if(ttl<address_ttl)address_ttl=ttl;}
                else if(type==5){unsigned next=at;char target[254];if(!dns_name(packet,length,next,target)||next!=at+bytes||!*target)return DnsAnswer{};
                    if(found_alias&&!dns_equal(alias,target))return DnsAnswer{};
                    found_alias=true;copy(alias,target,dns_length(target)+1);if(ttl<alias_ttl)alias_ttl=ttl;
                }
            }at+=bytes;
        }
        if(found_address&&found_alias)return DnsAnswer{};
        if(found_address){answer.result=DnsAddress;answer.address=address;if(address_ttl<answer.ttl)answer.ttl=address_ttl;return answer;}
        if(!found_alias){answer.result=chain?DnsAlias:DnsNotFound;if(chain)copy(answer.alias,current,dns_length(current)+1);return answer;}
        if(dns_equal(current,alias)||dns_equal(question,alias))return DnsAnswer{};
        if(alias_ttl<answer.ttl)answer.ttl=alias_ttl;copy(current,alias,dns_length(alias)+1);
    }return DnsAnswer{};
}
}
#endif
