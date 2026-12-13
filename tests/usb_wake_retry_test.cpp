#include <cassert>
#include "../src/drivers/usb_wake_retry.h"
int main(){
    UsbWakeRetry slow,other;
    assert(!slow.take(499,true)&&!slow.attempts);
    assert(!slow.take(1000,false)&&!slow.attempts);
    assert(slow.take(1000,true)&&slow.attempts==1);
    assert(!slow.take(1001,true));
    assert(!slow.take(1499,true));
    assert(slow.take(1500,true)&&slow.attempts==2);
    assert(!slow.take(2999,true));
    assert(slow.take(3000,true)&&slow.attempts==3);
    assert(!slow.take(100000,true)); // No reset loop after exhaustion.
    assert(!other.attempts&&other.take(700,true)); // Independent port budget.
    UsbWakeRetry next_wake;
    assert(next_wake.take(500,true));
}
