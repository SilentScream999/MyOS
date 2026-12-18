// Pipe the kernel's exact TPM request to the simulator and parse its response.
#include <cstdio>
#include <cstring>
#include "src/arch/tpm_capability.h"
int main(int argc,char** argv){
    using namespace tpm_capability;
    if(argc==1)return fwrite(request,1,sizeof(request),stdout)==sizeof(request)?0:1;
    uint8_t data[limit+1];
    unsigned len=fread(data,1,sizeof(data),stdin);
    if(len<10||len>limit||len!=be32(data+2))return 1;
    if(argc==3){
        Read read(!strcmp(argv[2],"sha1")?Bank::sha1:Bank::sha256);
        return read.valid(data,len)?0:1;
    }
    Banks banks;
    auto status=parse(data,len,&banks);
    if(!strcmp(argv[1],"read")){
        if(banks.select()==Bank::none)return 1;
        Read read(banks.select());
        return fwrite(read.data,1,sizeof(read.data),stdout)==sizeof(read.data)?0:1;
    }
    puts(status);
}
