#include <cassert>
#include <cstdio>
#include "src/arch/tpm_inventory.h"

int main(){
    using namespace tpm_inventory;
    uint8_t bytes[64]={'T','P','M','2',64,0,0,0,4};
    auto sample=[&](uint8_t method){
        bytes[48]=method;
        unsigned sum=0;
        for(auto b:bytes)sum+=b;
        bytes[9]-=sum;
        return inspect(bytes,sizeof(bytes));
    };
    assert(inspect(nullptr,0)==absent);
    assert(sample(6)==fifo&&sample(7)==crb&&sample(8)==crb_acpi&&sample(2)==acpi&&sample(0xff)==other);
    for(unsigned i=0;i<64;++i)assert(inspect(bytes,i)==invalid);
    assert(inspect(bytes,4097)==invalid);
    bytes[40]^=1;
    assert(inspect(bytes,64)==invalid);
    bytes[8]=2;
    assert(sample(6)==invalid);
    puts("PASS: TPM2 inventory, interface classification, checksum and bounds");
}
