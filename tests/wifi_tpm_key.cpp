#include <cstdio>
#include <cstdlib>
#include "src/arch/wifi_tpm_key.h"
int main(int argc,char** argv){
    uint8_t nonce[32]={1},key[32];
    auto send=[](uint8_t* q,unsigned len,uint8_t* r,unsigned cap){
        fwrite(q,1,len,stdout);fflush(stdout);
        if(fread(r,1,10,stdin)!=10)return false;
        unsigned n=r[4]*256+r[5];
        return n>=10&&n<=cap&&fread(r+10,1,n-10,stdin)==n-10;
    };
    if(argc!=2||!wifi_tpm::derive(send,atoi(argv[1]),nonce,key))return 1;
    fwrite(key,1,32,stdout);
}
