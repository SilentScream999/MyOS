#include <cassert>
#include "../src/drivers/acpi_runtime_poll.h"
int main(){
    AcpiRuntimePoll polls;
    unsigned scans=0,reads=0;
    for(unsigned now=0;now<1000;now+=20){
        scans+=polls.dispatch(now,false);reads+=polls.hkey(now,false);
    }
    assert(scans==4&&reads==2); // Previously 50 of each per second.
    assert(polls.dispatch(1001,true));
    assert(polls.hkey(1001,true));
    assert(!polls.dispatch(1002,false)&&!polls.hkey(1002,false));
    assert(polls.dispatch(1002,true)&&polls.hkey(1002,true));
    // A delayed worker performs one scan, rather than replaying missed polls.
    assert(polls.dispatch(10000,false)&&!polls.dispatch(10000,false));
    assert(polls.hkey(10000,false)&&!polls.hkey(10000,false));
}
