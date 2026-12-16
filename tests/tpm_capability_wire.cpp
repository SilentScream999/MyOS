// Pipe the kernel's exact TPM request to the simulator and parse its response.
#include <cstdio>
#include "src/arch/tpm_capability.h"
int main(int argc,char**){
    using namespace tpm_capability;
    if(argc==1)return fwrite(request,1,sizeof(request),stdout)==sizeof(request)?0:1;
    uint8_t data[limit+1];
    unsigned len=fread(data,1,sizeof(data),stdin);
    if(len<10||len>limit||len!=be32(data+2))return 1;
    puts(parse(data,len));
}
