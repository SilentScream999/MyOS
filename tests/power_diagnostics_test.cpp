#include <cassert>
#include "../src/drivers/power_diagnostics.h"

int main(){
    unsigned reads=0,logs=0;
    POWER_DETAIL(++reads; ++logs);
    assert(reads==POWER_DIAGNOSTICS && logs==POWER_DIAGNOSTICS);
}
