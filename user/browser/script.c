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
// timers, sockets, shared memory, files or browser session objects.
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

static const char bindings[]=
    "((call)=>{"
    "const items=Object.create(null);"
    "class Element {"
    "constructor(i){this.index=i;this.style={};"
    "for(const prop of ['color','fontSize','display','textAlign','width','marginLeft','lineHeight']){"
    "let css='';for(const c of prop)css+=c!==c.toLowerCase()?'-'+c.toLowerCase():c;"
    "Object.defineProperty(this.style,prop,{set(v){call(3,i,call(7,i,'')+';'+css+':'+v)}});"
    "}}"

    "get textContent(){return call(1,this.index,'')}"
    "set textContent(s){call(2,this.index,String(s))}"
    "get tagName(){return call(6,this.index,'').toUpperCase()}"
    "setAttribute(k,v){if(k==='style')call(3,this.index,String(v));else throw TypeError(k)}"
    "appendChild(child){call(5,this.index,String(child.index));return child}"
    "}"
    "const node=i=>i?(items[i]||(items[i]=new Element(i))):null;"
    "const find=q=>node(call(0,0,String(q)));"
    "globalThis.window=globalThis;"
    "globalThis.document={getElementById:id=>find('#'+id),querySelector:find,"
    "createElement:t=>node(call(4,0,String(t))),get body(){return find('body')},"
    "get title(){return call(1,0,'')},set title(s){call(2,0,String(s))}};"
    "})(globalThis.__document);delete globalThis.__document;";

static int evaluate(JSContext* ctx,const char* source){
    JSValue v=JS_Eval(ctx,source,strlen(source),"inline",JS_EVAL_TYPE_GLOBAL);
    if(JS_IsException(v)){
        JS_FreeValue(ctx,JS_GetException(ctx));
        return 0;
    }
    JS_FreeValue(ctx,v);
    return 1;
}
int run_scripts(const char* const* scripts,unsigned count){
    if(!count)return 1;
    JSRuntime* rt=JS_NewRuntime();
    if(!rt)return 0;
    Budget budget={200,0};
#ifdef __wyzar__
    budget.deadline=native_monotonic_ms()+350;
#endif
    JS_SetMemoryLimit(rt,2*1024*1024);
    JS_SetMaxStackSize(rt,48*1024);
    JS_SetInterruptHandler(rt,interrupt,&budget);
    JSContext* ctx=JS_NewContextRaw(rt);
    int ok=0;
    if(ctx&&!JS_AddIntrinsicBaseObjects(ctx)&&!JS_AddIntrinsicEval(ctx)&&!JS_AddIntrinsicJSON(ctx)){
        JSValue global=JS_GetGlobalObject(ctx);
        int installed=JS_SetPropertyStr(ctx,global,"__document",JS_NewCFunction(ctx,operation,"document",3));
        JS_FreeValue(ctx,global);
        if(installed>=0&&evaluate(ctx,bindings)){
            ok=1;
            for(unsigned i=0;i<count&&budget.fuel;++i)
                if(!evaluate(ctx,scripts[i]))ok=0;
        }
    }
    if(ctx)JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    return ok&&budget.fuel;
}
