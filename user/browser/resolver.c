// Wyzar has one process-owned DNS request at a time. Poll it on the
// caller's context, relinquishing ownership even on timeout or cancellation.
#include <gio/gio.h>
#include <string.h>
#include "src/core/network_abi.h"
#include "user/native_platform.h"
#include "services.h"

typedef GResolver WyzarResolver;
typedef GResolverClass WyzarResolverClass;
G_DEFINE_TYPE(WyzarResolver,wyzar_resolver,G_TYPE_RESOLVER)
typedef struct {
    guint64 end;
    gboolean owned;
    GCancellable* owner;
} Query;
static Query* pending;
static int net(unsigned op,void* ptr,unsigned n){
    return native_platform_call(SYS_NETWORK,op,(uintptr_t)ptr,n);
}
static void release(Query* q){
    if(q->owned){
        net(NET_CANCEL,NULL,0);
        q->owned=FALSE;
        pending=NULL;
    }
}
static gboolean advance(gpointer user){
    GTask* task=user;
    Query* q=g_task_get_task_data(task);
    NetworkInfo info={0};
    if(g_task_return_error_if_cancelled(task)){
        release(q);
        return G_SOURCE_REMOVE;
    }
    if(q->end&&native_monotonic_ms()>=q->end){
        g_task_return_new_error(task,G_IO_ERROR,G_IO_ERROR_TIMED_OUT,"DNS timeout");
    }else if(net(NET_INFO,&info,sizeof(info))<0||info.state==7){
        g_task_return_new_error(task,G_RESOLVER_ERROR,G_RESOLVER_ERROR_NOT_FOUND,"DNS lookup failed");
    }else if(info.state==6){
        guint8 ip[4];
        if(net(NET_READ,ip,4)!=4)g_task_return_new_error(task,G_IO_ERROR,G_IO_ERROR_FAILED,"Invalid DNS reply");
        else{
            GInetAddress* address=g_inet_address_new_from_bytes(ip,G_SOCKET_FAMILY_IPV4);
            g_task_return_pointer(task,g_list_append(NULL,address),(GDestroyNotify)g_resolver_free_addresses);
        }
    }else return G_SOURCE_CONTINUE;
    release(q);
    return G_SOURCE_REMOVE;
}
static void query_free(gpointer data){release(data);g_free(data);}
static void lookup_flags(GResolver* resolver,const char* host,GResolverNameLookupFlags flags,
                         GCancellable* cancel,GAsyncReadyCallback cb,gpointer user){
    GTask* task=g_task_new(resolver,cancel,cb,user);
    NetworkRequest request={0};
    gsize length=strlen(host);
    if(g_task_return_error_if_cancelled(task))goto finish;
    if(flags&G_RESOLVER_NAME_LOOKUP_FLAGS_IPV6_ONLY||!length||length>253){
        g_task_return_new_error(task,G_IO_ERROR,G_IO_ERROR_NOT_SUPPORTED,"Expected an IPv4 hostname");
        goto finish;
    }
    request.length=length;
    memcpy(request.data,host,length);
    if(pending||net(NET_RESOLVE,&request,sizeof(request))<0){
        g_task_return_new_error(task,G_IO_ERROR,G_IO_ERROR_BUSY,"DNS unavailable");
        goto finish;
    }
    pending=g_new0(Query,1);
    pending->owned=TRUE;
    pending->owner=cancel;
    guint timeout=g_resolver_get_timeout(resolver);
    if(timeout)pending->end=native_monotonic_ms()+timeout;
    g_task_set_task_data(task,pending,query_free);
    GSource* source=g_timeout_source_new(4);
    g_source_set_callback(source,advance,task,g_object_unref);
    g_source_attach(source,g_task_get_context(task));
    g_source_unref(source);
    return;
finish:
    g_object_unref(task);
}
static void lookup(GResolver* r,const char* h,GCancellable* c,GAsyncReadyCallback cb,gpointer u){
    lookup_flags(r,h,0,c,cb,u);
}
static GList* finish(GResolver* r,GAsyncResult* result,GError** error){
    return g_task_propagate_pointer(G_TASK(result),error);
}
static void remember(GObject* o,GAsyncResult* result,gpointer out){*(GAsyncResult**)out=g_object_ref(result);}
static GList* sync_flags(GResolver* r,const char* h,GResolverNameLookupFlags flags,GCancellable* c,GError** e){
    // Drive a private context to avoid nested dispatch of other browser events.
    GMainContext* ctx=g_main_context_new();
    g_main_context_push_thread_default(ctx);
    GAsyncResult* result=NULL;
    lookup_flags(r,h,flags,c,remember,&result);
    while(!result)g_main_context_iteration(ctx,TRUE);
    GList* addresses=finish(r,result,e);
    g_object_unref(result);
    g_main_context_pop_thread_default(ctx);
    g_main_context_unref(ctx);
    return addresses;
}
static GList* sync_lookup(GResolver* r,const char* h,GCancellable* c,GError** e){
    return sync_flags(r,h,0,c,e);
}
// The native resolver exposes only forward IPv4 lookups. Keep the rest of
// GResolver callable, including the default SRV path through lookup_records.
static void unsupported_async(GResolver* r,GCancellable* c,GAsyncReadyCallback cb,gpointer u){
    GTask* task=g_task_new(r,c,cb,u);
    g_task_return_new_error(task,G_IO_ERROR,G_IO_ERROR_NOT_SUPPORTED,"Only IPv4 name lookup is available");
    g_object_unref(task);
}
static char* reverse_lookup(GResolver* r,GInetAddress* a,GCancellable* c,GError** e){
    if(!g_cancellable_set_error_if_cancelled(c,e))
        g_set_error_literal(e,G_IO_ERROR,G_IO_ERROR_NOT_SUPPORTED,"Reverse DNS unavailable");
    return NULL;
}
static void reverse_async(GResolver* r,GInetAddress* a,GCancellable* c,GAsyncReadyCallback cb,gpointer u){
    unsupported_async(r,c,cb,u);
}
static char* reverse_finish(GResolver* r,GAsyncResult* result,GError** e){
    return g_task_propagate_pointer(G_TASK(result),e);
}
static GList* records(GResolver* r,const char* host,GResolverRecordType type,GCancellable* c,GError** e){
    if(!g_cancellable_set_error_if_cancelled(c,e))
        g_set_error_literal(e,G_IO_ERROR,G_IO_ERROR_NOT_SUPPORTED,"DNS record lookup unavailable");
    return NULL;
}
static void records_async(GResolver* r,const char* host,GResolverRecordType type,GCancellable* c,GAsyncReadyCallback cb,gpointer u){
    unsupported_async(r,c,cb,u);
}
static void wyzar_resolver_init(WyzarResolver* self){}
static void wyzar_resolver_class_init(WyzarResolverClass* cls){
    cls->lookup_by_address=reverse_lookup;
    cls->lookup_by_address_async=reverse_async;
    cls->lookup_by_address_finish=reverse_finish;
    cls->lookup_records=records;
    cls->lookup_records_async=records_async;
    cls->lookup_records_finish=finish;
    cls->lookup_by_name=sync_lookup;
    cls->lookup_by_name_with_flags=sync_flags;
    cls->lookup_by_name_async=lookup;
    cls->lookup_by_name_with_flags_async=lookup_flags;
    cls->lookup_by_name_finish=cls->lookup_by_name_with_flags_finish=finish;
}

typedef struct { GCancellable* cancel; int status; uint32_t value; } Lookup;
static void resolved(GObject* obj,GAsyncResult* result,gpointer data){
    Lookup* q=data;
    GList* addresses=g_resolver_lookup_by_name_with_flags_finish(G_RESOLVER(obj),result,NULL);
    q->status=-1;
    if(addresses&&g_inet_address_get_family(addresses->data)==G_SOCKET_FAMILY_IPV4){
        memcpy(&q->value,g_inet_address_to_bytes(addresses->data),4);
        q->value=g_ntohl(q->value);
        q->status=1;
    }
    g_resolver_free_addresses(addresses);
    if(!q->cancel)g_free(q);
}
void* browser_lookup(const char* host){
    Lookup* q=g_new0(Lookup,1);
    q->cancel=g_cancellable_new();
    GResolver* r=g_resolver_get_default();
    g_resolver_lookup_by_name_with_flags_async(r,host,G_RESOLVER_NAME_LOOKUP_FLAGS_IPV4_ONLY,q->cancel,resolved,q);
    g_object_unref(r);
    return q;
}
int browser_lookup_result(void* data,uint32_t* address){
    Lookup* q=data;
    *address=q->value;
    return q->status;
}
void browser_lookup_close(void* data){
    Lookup* q=data;
    if(q->status==0){
        if(pending&&pending->owner==q->cancel)release(pending);
        g_cancellable_cancel(q->cancel);
    }
    g_clear_object(&q->cancel);
    if(q->status)g_free(q);
}

// Required by GLib's SRV target ordering helper.
gint32 g_random_int_range(gint32 first,gint32 end){
    if(first>=end)return first;
    uint32_t n=(uint32_t)end-(uint32_t)first,x;
    do{
        if(native_secure_random(&x,sizeof(x))<0)g_error("No entropy for random range");
    }while(x<(-n)%n);
    return (int64_t)first+x%n;
}
