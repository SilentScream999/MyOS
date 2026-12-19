// JavaScriptCore backend for the content engine. The host harness links
// JavaScriptCoreGTK. The guest build only compiles this adapter for now.
#include "script.h"
#include <JavaScriptCore/JSContextRef.h>
#include <JavaScriptCore/JSContextRefPrivate.h>
#include <JavaScriptCore/JSStringRef.h>
#include <string.h>

static JSGlobalContextRef context;
static JSObjectRef dispatch;
static unsigned delay,turns;
static bool terminated;

static JSValueRef invalid(JSContextRef ctx,JSValueRef* exception){
    JSStringRef message=JSStringCreateWithUTF8CString("Invalid DOM operation or document limit");
    *exception=JSValueMakeString(ctx,message);
    JSStringRelease(message);
    return JSValueMakeUndefined(ctx);
}

static JSValueRef operation(JSContextRef ctx,JSObjectRef fn,JSObjectRef receiver,
                            size_t argc,const JSValueRef args[],JSValueRef* exception){
    if(argc!=3||!JSValueIsNumber(ctx,args[0])||!JSValueIsNumber(ctx,args[1]))
        return invalid(ctx,exception);
    double op=JSValueToNumber(ctx,args[0],exception);
    double id=JSValueToNumber(ctx,args[1],exception);
    if(!(op>=0&&op<=DOM_LISTEN&&id>=0&&id<8192)||(unsigned)op!=op||(unsigned)id!=id)
        return invalid(ctx,exception);
    JSStringRef text=JSValueToStringCopy(ctx,args[2],exception);
    if(!text)return JSValueMakeUndefined(ctx);
    // Check the full encoded length. JSStringGetUTF8CString can truncate
    // at a character boundary when the supplied buffer is too short.
    static char bytes[3*16384+1];
    size_t n=JSStringGetLength(text)<=16384?JSStringGetUTF8CString(text,bytes,sizeof(bytes)):0;
    JSStringRelease(text);
    const char* value=NULL;
    if(!n||n>16385||memchr(bytes,0,n-1))return invalid(ctx,exception);
    int result=document_op((unsigned)op,(unsigned)id,bytes,&value);
    if(result<0)return invalid(ctx,exception);
    if(!value)return JSValueMakeNumber(ctx,result);
    JSStringRef string=JSStringCreateWithUTF8CString(value);
    JSValueRef answer=JSValueMakeString(ctx,string);
    JSStringRelease(string);
    return answer;
}

static bool interrupt(JSContextRef ctx,void* data){
    terminated=true;
    return true;
}

void stop_scripts(void){
    if(context){
        JSContextGroupClearExecutionTimeLimit(JSContextGetGroup(context));
        if(dispatch)JSValueUnprotect(context,dispatch);
        JSGlobalContextRelease(context);
        context=NULL;
        dispatch=NULL;
    }
    delay=60001;
}

static JSValueRef evaluate(const char* source){
    JSStringRef code=JSStringCreateWithUTF8CString(source);
    JSValueRef exception=NULL;
    JSValueRef result=JSEvaluateScript(context,code,NULL,NULL,1,&exception);
    JSStringRelease(code);
    return exception||terminated?NULL:result;
}

static JSValueRef invoke(int target,unsigned elapsed){
    JSValueRef args[]={JSValueMakeNumber(context,target),JSValueMakeNumber(context,elapsed)};
    JSValueRef exception=NULL;
    JSValueRef value=JSObjectCallAsFunction(context,dispatch,NULL,2,args,&exception);
    return exception||terminated?NULL:value;
}

static int send_event(int target,unsigned elapsed){
    if(!invoke(target,elapsed))return 0;
    JSValueRef wait=invoke(-2,0);
    if(!wait||!JSValueIsNumber(context,wait))return 0;
    double n=JSValueToNumber(context,wait,NULL);
    if(!(n>=0&&n<=60001))return 0;
    delay=(unsigned)n;
    return 1;
}

unsigned script_delay(void){return delay;}

int dispatch_script(unsigned target,unsigned elapsed){
    if(!context||!dispatch||terminated||target>=8192||elapsed>60000||turns++>=256)return 0;
    return send_event((int)target,elapsed);
}

int run_scripts(const char* const* scripts,unsigned count){
    stop_scripts();
    if(!count)return 1;
    context=JSGlobalContextCreate(NULL);
    if(!context)return 0;
    terminated=false;
    turns=0;
    JSContextGroupSetExecutionTimeLimit(JSContextGetGroup(context),0.35,interrupt,NULL);
    JSStringRef name=JSStringCreateWithUTF8CString("__document");
    JSObjectRef callback=JSObjectMakeFunctionWithCallback(context,name,operation);
    JSObjectRef window=JSContextGetGlobalObject(context);
    JSValueRef exception=NULL;
    JSObjectSetProperty(context,window,name,callback,kJSPropertyAttributeNone,&exception);
    JSValueRef value=exception?NULL:evaluate(page_bindings);
    if(value&&JSValueIsObject(context,value)){
        dispatch=JSValueToObject(context,value,NULL);
        JSValueProtect(context,dispatch);
    }
    JSObjectDeleteProperty(context,window,name,NULL);
    JSStringRelease(name);
    if(!dispatch||!JSObjectIsFunction(context,dispatch))return 0;
    for(unsigned i=0;i<count;++i)
        if(!evaluate(scripts[i]))return 0;
    return send_event(-1,0)&&send_event(-3,0);
}
