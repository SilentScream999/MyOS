#include "third_party/quickjs/quickjs.h"
#ifdef __wyzar__
// Clang lowers QuickJS decimal and BigInt operations to this compiler hook.
typedef unsigned __int128 U128;
U128 __udivti3(U128 dividend,U128 divisor) {
    if (!divisor) __builtin_trap();
    if (dividend<divisor) return 0;
    U128 bit=1, result=0;
    while (divisor <= (dividend >> 1)) { divisor<<=1; bit<<=1; }
    for (;bit;bit>>=1,divisor>>=1)
        if (dividend>=divisor) { dividend-=divisor; result|=bit; }
    return result;
}
#endif
#include <string.h>
#include "script.h"
#ifdef __wyzar__
#include "user/native_platform.h"
#endif

// One runtime per page. No QuickJS libc, host eval hooks, module loaders,
// native timers, sockets, shared memory, files or browser session objects.
typedef struct { unsigned fuel; uint64_t deadline; } Budget;
static int interrupt(JSRuntime* rt,void* opaque){
    Budget* b=opaque;
    if(!b->fuel)return 1;
    --b->fuel;
#ifdef __wyzar__
    if(native_monotonic_ms()>=b->deadline){b->fuel=0;return 1;}
#endif
    return 0;
}
static JSValue operation(JSContext* ctx,JSValueConst self,int argc,JSValueConst* argv){
    int32_t op,id;
    if(argc!=3||JS_ToInt32(ctx,&op,argv[0])||JS_ToInt32(ctx,&id,argv[1]))
        return JS_ThrowTypeError(ctx,"Invalid DOM operation");
    size_t n;
    const char* text=JS_ToCStringLen(ctx,&n,argv[2]);
    if(!text)return JS_EXCEPTION;
    const char* value=NULL;
    int result=n<=16384&&!memchr(text,0,n)?document_op(op,id,text,&value):-1;
    JS_FreeCString(ctx,text);
    if(result<0)return JS_ThrowRangeError(ctx,"Document limit or invalid node");
    return value?JS_NewString(ctx,value):JS_NewInt32(ctx,result);
}

static JSRuntime* rt;
static JSContext* ctx;
static JSValue dispatch;
static Budget budget;
static unsigned delay,turns;

void stop_scripts(void){
    if(ctx){
        JS_FreeValue(ctx,dispatch);
        JS_FreeContext(ctx);
        ctx=NULL;
    }
    if(rt){JS_FreeRuntime(rt);rt=NULL;}
    delay=60001;
}

static void reset_budget(void){
    budget.fuel=200;
#ifdef __wyzar__
    budget.deadline=native_monotonic_ms()+350;
#endif
}
static int checkpoint(void){
    JSContext* job;
    for(unsigned i=0;i<64&&budget.fuel;++i){
        int rc=JS_ExecutePendingJob(rt,&job);
        if(rc<=0)return rc==0;
    }
    return 0;
}

static JSValue invoke(int target,unsigned elapsed){
    JSValue args[]={JS_NewInt32(ctx,target),JS_NewUint32(ctx,elapsed)};
    return JS_Call(ctx,dispatch,JS_UNDEFINED,2,args);
}

static int send_event(int target,unsigned elapsed){
    JSValue v=invoke(target,elapsed);
    if(JS_IsException(v))return 0;
    JS_FreeValue(ctx,v);
    if(!checkpoint())return 0;
    v=invoke(-2,0);
    int ok=JS_IsNumber(v)&&!JS_ToUint32(ctx,&delay,v)&&delay<=60001;
    JS_FreeValue(ctx,v);
    return ok&&budget.fuel;
}
unsigned script_delay(void){return delay;}

int dispatch_script(unsigned target,unsigned elapsed){
    if(!ctx||target>=8192||elapsed>60000||turns++>=256)return 0;
    reset_budget();
    return send_event((int)target,elapsed);
}

int run_scripts(const char* const* scripts,unsigned count){
    stop_scripts();
    if(!count)return 1;
    turns=0;
    rt=JS_NewRuntime();
    if(!rt)return 0;
    reset_budget();
    JS_SetMemoryLimit(rt,2*1024*1024);
    JS_SetMaxStackSize(rt,48*1024);
    JS_SetInterruptHandler(rt,interrupt,&budget);
    dispatch=JS_UNDEFINED;
    ctx=JS_NewContextRaw(rt);
    if(!ctx||JS_AddIntrinsicBaseObjects(ctx)||JS_AddIntrinsicEval(ctx)||JS_AddIntrinsicJSON(ctx)||
       JS_AddIntrinsicMapSet(ctx)||JS_AddIntrinsicPromise(ctx))return 0;
    JSValue global=JS_GetGlobalObject(ctx);
    int installed=JS_SetPropertyStr(ctx,global,"__document",JS_NewCFunction(ctx,operation,"document",3));
    JS_FreeValue(ctx,global);
    if(installed<0)return 0;
    dispatch=JS_Eval(ctx,page_bindings,strlen(page_bindings),"bindings",JS_EVAL_TYPE_GLOBAL);
    if(!JS_IsFunction(ctx,dispatch))return 0;
    JSValue clean=JS_Eval(ctx,"delete globalThis.__document",strlen("delete globalThis.__document"),"init",JS_EVAL_TYPE_GLOBAL);
    if(JS_IsException(clean))return 0;
    JS_FreeValue(ctx,clean);
    int ok=1;
    for(unsigned i=0;i<count&&budget.fuel;++i){
        JSValue v=JS_Eval(ctx,scripts[i],strlen(scripts[i]),"inline",JS_EVAL_TYPE_GLOBAL);
        if(JS_IsException(v)){
            JS_FreeValue(ctx,JS_GetException(ctx));
            ok=0;
        }else JS_FreeValue(ctx,v);
        if(!checkpoint())return 0;
    }
    return ok&&send_event(-1,0)&&send_event(-3,0);
}
