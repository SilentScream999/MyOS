// Exercise the packaged child through the same channel as the browser.
// Only constant offline documents are used in this disposable QEMU boot.
#include "user/browser/content_client.h"
#include "user/browser/engine.h"
#include "user/browser/example.h"
#include <string.h>

using namespace reader;
static Client client;
static Session session;
volatile uint64_t jsc_probe[5] __attribute__((aligned(4096)));

[[noreturn]] static void finish(unsigned stage){
    jsc_probe[0]=stage;
    for(;;)native_platform_call(35,100,0,0);
}
#define CHECK(condition) do{if(!(condition))finish(0x100+__LINE__);}while(0)

static int load(const char* page){
    CHECK(client.start(strlen(page),true,true));
    jsc_probe[1]=client.peer;
    for(;;){
        int status=client.tick(const_cast<char*>(page));
        if(status)return status;
        native_platform_call(35,2,0,0);
    }
}

static uint64_t collect(unsigned pid){
    uint64_t code=0,until=native_monotonic_ms()+2000;
    while(native_monotonic_ms()<until){
        auto result=native_platform_call(212,pid,(uintptr_t)&code,0);
        if(result==pid)return code;
        CHECK(result==0);
        native_platform_call(35,5,0,0);
    }
    finish(0x200);
}

extern "C" void _start(){
    jsc_probe[0]=2;
    browser_runtime_init();
    // Grouping requires the source-built JSC/ICU combination.
    CHECK(load("<p></p><script>document.querySelector('p').textContent="
               "new Intl.NumberFormat('en-US').format(1234567)</script>")==Scripted);
    CHECK(!strcmp(client.result.body,"1,234,567"));
    unsigned first=client.peer;
    client.finish(session,Scripted);
    client.retire(session);
    collect(first);
    jsc_probe[0]=3;
    // Let the kernel deadline fire before closing the channel. An IPC
    // timeout without termination of the spinning child is a failure.
    CHECK(load("<p>spin</p><script>for(;;){}</script>")==-1);
    CHECK(native_monotonic_ms()<client.deadline);
    jsc_probe[2]=collect(client.peer);
    CHECK(jsc_probe[2]==130);
    client.peer=0;
    jsc_probe[0]=4;
    int status=load("<p>limit</p><script>new ArrayBuffer(67108864)</script>");
    CHECK(status==ScriptStopped||status==-1);
    if(status==-1){
        CHECK(native_monotonic_ms()<client.deadline);
        jsc_probe[3]=collect(client.peer);
        CHECK(jsc_probe[3]!=0);
        client.peer=0;
    }else{
        jsc_probe[3]=ScriptStopped;
        client.finish(session,status);
    }
    jsc_probe[0]=5;
    CHECK(load(examplePage)==Scripted&&client.reply.live&&strstr(client.result.body," = 50"));
    client.finish(session,Scripted);
    unsigned pid=session.peer;
    client.retire(session);
    collect(pid);
    jsc_probe[4]=1;
    finish(1);
}
