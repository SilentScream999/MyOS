// Offline fixture only. This program never accepts user or network input.
#include <JavaScriptCore/JSContextRef.h>
#include <JavaScriptCore/JSStringRef.h>
#include "user/browser/sdk/pthread.h"
#include <stdint.h>
#include "user/native_platform.h"
extern void browser_runtime_init(void);
extern void JSSynchronousGarbageCollectForDebugging(JSContextRef);
extern unsigned jsc_test_page(void);

// QMP reads stage (1 is success), abort PC, reduction results and page status.
volatile uint64_t jsc_probe[5] __attribute__((aligned(4096)));
static void finish(unsigned code){
    jsc_probe[0]=code;
    for(;;)native_platform_call(35,100,0,0);
}
void __wrap_abort(void){
    jsc_probe[1]=(uintptr_t)__builtin_return_address(0);
    jsc_probe[4]=jsc_probe[0];
    finish(0xdead);
}
static double evaluate(JSGlobalContextRef ctx,const char* text){
    JSStringRef source=JSStringCreateWithUTF8CString(text);
    JSValueRef error=NULL;
    JSValueRef value=JSEvaluateScript(ctx,source,NULL,NULL,1,&error);
    JSStringRelease(source);
    if(error||!value||!JSValueIsNumber(ctx,value))finish(0xbad);
    return JSValueToNumber(ctx,value,&error);
}
static void* run(void* unused){
    jsc_probe[0]=4;
#ifdef WYZAR_WEBPROCESS
    unsigned processFailure=jsc_test_page();
    if(processFailure)finish(processFailure);
#endif
    JSGlobalContextRef ctx=JSGlobalContextCreate(NULL);
    if(!ctx)finish(0x101);
    jsc_probe[0]=5;
    double answer=evaluate(ctx,"const a=[3,5,8,13,21]; a.reduce((s,n)=>s+n,0)");
    if(answer!=50)finish(0x102);
    jsc_probe[2]=answer;
    jsc_probe[0]=6;
    if(evaluate(ctx,"Promise.resolve(34).then(n=>a.push(n)); 1")!=1)finish(0x103);
    jsc_probe[0]=7;
    JSSynchronousGarbageCollectForDebugging(ctx);
    answer=evaluate(ctx,"a.reduce((s,n)=>s+n,0)");
    if(answer!=84)finish(0x104);
    jsc_probe[3]=answer;
    jsc_probe[0]=8;
    if(evaluate(ctx,"Number(new Intl.NumberFormat('en-US').format(1234567)==='1,234,567')")!=1)finish(0x105);
    if(evaluate(ctx,"Number('e\\u0301'.normalize('NFC')==='\\u00e9')")!=1)finish(0x106);
    if(evaluate(ctx,"(()=>{try{JSON.parse('{')}catch(e){return Number(e instanceof SyntaxError)}})()")!=1)
        finish(0x107);
    jsc_probe[0]=9;
    JSGlobalContextRelease(ctx);
    jsc_probe[0]=10;
#ifndef WYZAR_WEBPROCESS
    unsigned failure=jsc_test_page();
    if(failure)finish(failure);
#endif
    jsc_probe[4]=1;
#ifdef WYZAR_WEBPROCESS
    // The WebProcess owns this thread and its run loop for the guest lifetime.
    finish(1);
#endif
#ifdef WYZAR_WEBCORE_DOCUMENT
    extern void wyzar_document_window_loop(void);
    jsc_probe[0]=1;
    wyzar_document_window_loop();
#endif
    return NULL;
}
void _start(void){
    jsc_probe[0]=2;
    browser_runtime_init();
    jsc_probe[0]=3;
    pthread_attr_t attr;
    pthread_t thread;
    if(pthread_attr_init(&attr)||pthread_attr_setstacksize(&attr,2*1024*1024)||
        pthread_create(&thread,&attr,run,NULL)||pthread_attr_destroy(&attr)||pthread_join(thread,NULL))finish(0x100);
    finish(1);
}
