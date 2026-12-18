#include "channel.h"

typedef struct {
    uint32_t peer;
    BrowserMessage fn;
    gpointer data;
    GDestroyNotify destroy;
} Watch;

static gboolean receive(gpointer opaque){
    Watch* watch=opaque;
    unsigned char buffer[IPC_MAX];
    int n=browser_ipc(watch->peer,IPC_RECV,buffer,sizeof(buffer));
    if(n==IPC_AGAIN)return G_SOURCE_CONTINUE;
    GBytes* bytes=n>0?g_bytes_new(buffer,n):NULL;
    gboolean again=watch->fn(watch->peer,n,bytes,watch->data);
    if(bytes)g_bytes_unref(bytes);
    return n>0&&again;
}
static void release(gpointer opaque){
    Watch* watch=opaque;
    if(watch->destroy)watch->destroy(watch->data);
    g_free(watch);
}
GSource* browser_channel_source(uint32_t peer,BrowserMessage fn,gpointer data,GDestroyNotify destroy){
    if(!fn)return NULL;
    Watch* watch=g_new(Watch,1);
    *watch=(Watch){peer,fn,data,destroy};
    // IPC has no kernel readiness descriptor yet. Limit to one message
    // per tick so a busy sender cannot starve GUI callbacks.
    GSource* source=g_timeout_source_new(5);
    g_source_set_callback(source,receive,watch,release);
    return source;
}
