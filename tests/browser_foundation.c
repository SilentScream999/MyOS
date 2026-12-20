#include <gio/gio.h>
#include <unicode/ubidi.h>
#include <unicode/ustring.h>
#include <unicode/uchar.h>
#include <string.h>
#include "user/browser/engine.h"
#include "user/browser/channel.h"
#include "user/browser/network.h"
#include "user/browser/display.h"
#include "user/browser/graphics.h"
#include "user/browser/services.h"
#include "user/browser/media.h"
#include "user/browser/raster.h"
extern volatile unsigned browser_probe_result;
#define CHECK(x) do {browser_probe_result=0x80010000u|__LINE__;if(!(x))return __LINE__;} while(0)

static void changed(GListModel* model,guint start,guint removed,guint added,gpointer data){
    *(int*)data+=added-removed;
}
static void done(GObject* source,GAsyncResult* result,gpointer data){
    *(int*)data=g_input_stream_read_finish(G_INPUT_STREAM(source),result,NULL);
}
typedef struct {
    uint32_t peers[2],pixels[IPC_MAX/4];
    int stage[2],error,closed;
} Relay;
static gboolean relay(uint32_t peer,int result,GBytes* message,gpointer data){
    Relay* state=data;
    int i=peer==state->peers[0]?0:1;
    const void* bytes=message?g_bytes_get_data(message,NULL):NULL;
    switch(state->stage[i]++){
    case 0:
        if(result!=IPC_MAX)break;
        if(i==0){
            if(browser_ipc(state->peers[1],IPC_SEND,(void*)bytes,result)!=result)break;
        }else if(memcmp(bytes,state->pixels,sizeof(state->pixels)))break;
        return G_SOURCE_CONTINUE;
    case 1:{
        uint32_t marker;
        if(result!=sizeof(marker))break;
        memcpy(&marker,bytes,sizeof(marker));
        if(marker!=0x77aa)break;
        return G_SOURCE_CONTINUE;
    }
    case 2:
        if(result!=0||message)break;
        ++state->closed;
        return G_SOURCE_REMOVE;
    }
    state->error=1;
    return G_SOURCE_REMOVE;
}
static int frame_exchange(void){
    Relay state={0};
    GMainContext* context=g_main_context_new();
    for(unsigned i=0;i<2;++i){
        int64_t pid=browser_spawn("/bin/frame.elf");
        CHECK(pid>0);
        state.peers[i]=pid;
        GSource* watch=browser_channel_source(pid,relay,&state,NULL);
        g_source_attach(watch,context);
        g_source_unref(watch);
    }
    for(unsigned i=0;i<IPC_MAX/4;++i)state.pixels[i]=0xff004000u+i;
    CHECK(browser_ipc(state.peers[0],IPC_SEND,state.pixels,sizeof(state.pixels))==IPC_MAX);
    gint64 end=g_get_monotonic_time()+4000000;
    while(!state.error&&state.closed<2&&g_get_monotonic_time()<end)
        g_main_context_iteration(context,TRUE);
    CHECK(!state.error&&state.closed==2);
    g_main_context_unref(context);
    for(unsigned i=0;i<2;++i){
        uint64_t status=1;
        CHECK(native_platform_call(61,state.peers[i],(uintptr_t)&status,0)==state.peers[i]&&!status);
    }
    return 0;
}
static int completed,started;
static int fixture(int first,BrowserReply* reply){
    if(first){started++;return 0;}
    static const char head[]="HTTP/1.1 200 OK\r\nContent-Length: 3\r\n\r\n";
    strcpy(reply->url,"https://example.org/page");
    reply->headers=head;
    reply->header_size=sizeof(head)-1;
    reply->bytes="abc";
    reply->size=3;
    return 1;
}
static void stopped(void){}
static void got_body(int ok,const void* data,size_t size){
    completed=ok&&size==3&&!memcmp(data,"abc",3)?1:-1;
}
static gboolean datagram_ready(GSocket* socket,GIOCondition condition,gpointer user){
    *(int*)user=condition;
    return G_SOURCE_REMOVE;
}
static unsigned input_mask;
static void event(unsigned type,int x,int y,unsigned key,unsigned mods,int delta){
    if(type==1&&x==9&&y==7&&key==1)input_mask|=1;
    if(type==5&&key==65&&mods==1)input_mask|=2;
    if(type==4&&delta==-3)input_mask|=4;
}
static uint32_t painted[256*100];
int foundation_probe(void){
    CHECK(graphics_clip_test());
    uint32_t swatch[]={0xffff0000,0xff0000ff,0x80000000,0};
    BrowserImage src={swatch,2,2};
    uint32_t canvas[20];
    for(int i=0;i<20;i++)canvas[i]=0xffffffff;
    CHECK(browser_scale(canvas,5,4,4,&src));
    CHECK(canvas[0]==0xffff0000&&canvas[3]==0xff0000ff&&canvas[4]==0xffffffff);
    CHECK(canvas[15]==0xff7f7f7f&&canvas[18]==0xffffffff&&swatch[2]==0x80000000);
    CHECK(canvas[1]!=canvas[0]&&canvas[1]!=canvas[3]);
    GTlsBackend* tls=g_tls_backend_get_default();
    CHECK(tls&&g_tls_backend_supports_tls(tls));
    CHECK(g_type_is_a(g_tls_backend_get_client_connection_type(tls),G_TYPE_TLS_CLIENT_CONNECTION));
    void* dns=browser_lookup("127.0.0.1");
    uint32_t ip=0;
    for(int i=0;i<50&&!browser_lookup_result(dns,&ip);++i)g_main_context_iteration(NULL,FALSE);
    CHECK(browser_lookup_result(dns,&ip)==1&&ip==0x7f000001u);
    browser_lookup_close(dns);
    browser_display_init(256,100,event);
    browser_display_resize(500,340);
    browser_display_input(1,9,7,1,0,0);
    browser_display_input(5,0,0,65,1,0);
    browser_display_input(4,1,2,0,0,-3);
    browser_display_present();
    CHECK(browser_display_frames()==1&&input_mask==7);
    browser_display_close();
    for(unsigned serial=1;serial<=2;++serial){
        CHECK(raster_begin(serial,256,100));
        for(unsigned i=0;i<240;++i)
            raster_text(i%24*10,i/24*10,10,"A",1,0xff111111u);
        CHECK(raster_draw(painted)==RASTER_PENDING);
        uint64_t end=native_monotonic_ms()+4000;
        while(!raster_tick()&&native_monotonic_ms()<end)native_platform_call(35,2,0,0);
        CHECK(raster_begin(serial,256,100));
        CHECK(raster_draw(painted)==RASTER_READY);
        unsigned ink=0;
        for(unsigned i=0;i<25600;++i)if(painted[i]!=PAINT_PAPER)++ink;
        CHECK(ink>500&&ink<24000);
    }
    raster_close();
    GError* error=NULL;
    GInetAddress* parsed=g_inet_address_new_from_string("192.0.2.255");
    CHECK(parsed&&g_inet_address_get_family(parsed)==G_SOCKET_FAMILY_IPV4);
    char* numeric=g_inet_address_to_string(parsed);
    CHECK(numeric&&!strcmp(numeric,"192.0.2.255"));
    g_free(numeric);
    g_object_unref(parsed);
    CHECK(!g_inet_address_new_from_string("1.2.3.256"));
    CHECK(!g_inet_address_new_from_string("012.0.0.1"));
    CHECK(!g_inet_address_new_from_string("127.1"));
    GSocket* udp=g_socket_new(G_SOCKET_FAMILY_IPV4,G_SOCKET_TYPE_DATAGRAM,G_SOCKET_PROTOCOL_UDP,&error);
    CHECK(udp&&!error);
    g_socket_set_blocking(udp,FALSE);
    GInetAddress* any=g_inet_address_new_any(G_SOCKET_FAMILY_IPV4);
    GSocketAddress* local=g_inet_socket_address_new(any,24568);
    CHECK(g_socket_bind(udp,local,FALSE,&error));
    GSocketAddress* bound=g_socket_get_local_address(udp,&error);
    CHECK(bound&&g_inet_socket_address_get_port(G_INET_SOCKET_ADDRESS(bound))==24568);
    CHECK(!g_socket_get_available_bytes(udp));
    char byte;
    CHECK(g_socket_receive(udp,&byte,1,NULL,&error)==-1);
    CHECK(g_error_matches(error,G_IO_ERROR,G_IO_ERROR_WOULD_BLOCK));
    g_clear_error(&error);
    GSocket* server=g_socket_new(G_SOCKET_FAMILY_IPV4,G_SOCKET_TYPE_STREAM,G_SOCKET_PROTOCOL_TCP,&error);
    CHECK(server&&!error);
    GSocketAddress* addr=g_inet_socket_address_new(any,24569);
    CHECK(g_socket_bind(server,addr,FALSE,&error));
    CHECK(g_socket_listen(server,&error));
    g_socket_set_blocking(server,FALSE);
    CHECK(!g_socket_accept(server,NULL,&error)&&g_error_matches(error,G_IO_ERROR,G_IO_ERROR_WOULD_BLOCK));
    g_clear_error(&error);
    GCancellable* wait_cancel=g_cancellable_new();
    g_cancellable_cancel(wait_cancel);
    CHECK(!g_socket_condition_timed_wait(server,G_IO_IN,20000,wait_cancel,&error)&&
          g_error_matches(error,G_IO_ERROR,G_IO_ERROR_CANCELLED));
    g_clear_error(&error);
    g_object_unref(wait_cancel);
    g_object_unref(addr);
    GSocketListener* listener=g_socket_listener_new();
    CHECK(g_socket_listener_add_socket(listener,server,NULL,&error));
    // Let the host initiate both exchanges after the two binds. QEMU
    // forwards only from loopback and still restricts outbound traffic.
    int ready=0;
    GSource* watch=g_socket_create_source(udp,G_IO_IN,NULL);
    g_source_set_callback(watch,G_SOURCE_FUNC(datagram_ready),&ready,NULL);
    g_source_attach(watch,NULL);
    browser_probe_result=0x80030000u;
    uint64_t until=native_monotonic_ms()+5000;
    while(!ready&&native_monotonic_ms()<until){
        g_main_context_iteration(NULL,FALSE);
        native_platform_call(35,1,0,0);
    }
    g_source_destroy(watch);
    g_source_unref(watch);
    CHECK(ready&G_IO_IN);
    char payload[8]={0};
    GInputVector in[]={{payload,2},{payload+2,6}};
    GSocketAddress* from=NULL;
    CHECK(g_socket_get_available_bytes(udp)==4);
    CHECK(g_socket_receive_message(udp,&from,in,2,NULL,NULL,NULL,NULL,&error)==4);
    CHECK(from&&!memcmp(payload,"ping",4));
    GOutputVector reply_vec[]={{"po",2},{"ng",2}};
    CHECK(g_socket_send_message(udp,from,reply_vec,2,NULL,0,0,NULL,&error)==4);
    g_object_unref(from);
    CHECK(g_socket_condition_timed_wait(server,G_IO_IN,5000000,NULL,&error));
    GSocketConnection* accepted=g_socket_listener_accept(listener,NULL,NULL,&error);
    CHECK(accepted&&G_IS_TCP_CONNECTION(accepted));
    g_socket_set_timeout(g_socket_connection_get_socket(accepted),4);
    GIOStream* io=G_IO_STREAM(accepted);
    gsize nb=0;
    CHECK(g_input_stream_read_all(g_io_stream_get_input_stream(io),payload,4,&nb,NULL,&error));
    CHECK(nb==4&&!memcmp(payload,"send",4));
    CHECK(g_output_stream_write_all(g_io_stream_get_output_stream(io),"done",4,&nb,NULL,&error)&&nb==4);
    CHECK(g_io_stream_close(io,NULL,&error));
    g_object_unref(accepted);
    g_socket_listener_close(listener);
    CHECK(g_socket_is_closed(server));
    g_object_unref(listener);
    g_object_unref(server);
    CHECK(g_socket_close(udp,&error)&&g_socket_is_closed(udp));
    g_object_unref(udp);
    g_object_unref(bound);
    g_object_unref(local);
    g_object_unref(any);
    char jar[200];
    cookies_store("www.example.org",443,"/","test=one; Domain=.example.org; Secure; HttpOnly; Expires=Thu, 01-Jan-1970 00:02:00 GMT",100);
    cookies_store("www.example.org",443,"/","bad=x; Domain=ample.org",100);
    cookies_store("www.example.org",443,"/","__Host-bad=x; Path=/; Domain=www.example.org; Secure",100);
    CHECK(cookies_get("www.example.org",443,"/",105,jar,sizeof(jar))&&!strcmp(jar,"test=one"));
    CHECK(!cookies_get("example.org",443,"/",105,jar,sizeof(jar)));
    CHECK(!cookies_get("other.example.org",443,"/",105,jar,sizeof(jar)));
    CHECK(!cookies_get("www.example.org",443,"/",120,jar,sizeof(jar)));
    cookies_clear();
    cookies_store("example.org",443,"/a/b","id=one; Path=/; Secure; HttpOnly",100);
    cookies_store("example.org",443,"/a/b","id=two; Max-Age=10",100);
    cookies_store("example.org",443,"/a/b","bad=x; Domain=org",100);
    cookies_store("example.org",443,"/a/b","old=x; Expires=Thu, 01 Jan 1970 00:00:00 GMT",100);
    cookies_store("example.org",443,"/a/b","bad=x\r\nExtra: injected",100);
    cookies_store("example.org",443,"/a/b","__Host-bad=x; Secure",100);
    CHECK(cookies_get("example.org",443,"/a/b",105,jar,sizeof(jar))&&!strcmp(jar,"id=two; id=one"));
    CHECK(!cookies_get("example.org",8443,"/a",105,jar,sizeof(jar)));
    CHECK(!cookies_get("www.example.org",443,"/a",105,jar,sizeof(jar)));
    static unsigned char snapshot[COOKIE_SNAPSHOT_BYTES];
    cookies_export(snapshot,105);
    CHECK(cookies_import(snapshot,105));
    CHECK(cookies_get("example.org",443,"/a/b",105,jar,sizeof(jar))&&!strcmp(jar,"id=two"));
    CHECK(!cookies_get("example.org",443,"/a/b",110,jar,sizeof(jar)));
    CHECK(!cookies_get("example.org",443,"/ab",105,jar,sizeof(jar)));
    cookies_store("example.org",443,"/","id=one; Path=/; Secure; HttpOnly",105);
    CHECK(cookies_get("example.org",443,"/ab",105,jar,sizeof(jar))&&!strcmp(jar,"id=one"));
    CHECK(cookies_get("example.org",443,"/a",110,jar,sizeof(jar))&&!strcmp(jar,"id=one"));
    cookies_store("example.org",443,"/a/b","id=; Path=/; Max-Age=0",110);
    CHECK(!cookies_get("example.org",443,"/",110,jar,sizeof(jar)));
    cookies_clear();
    browser_session_init((BrowserFetch){fixture,stopped,got_body});
    CHECK(!browser_session_begin("http://example.org/"));
    CHECK(browser_session_begin("https://example.org/old"));
    browser_session_cancel();
    CHECK(browser_session_begin("https://example.org/page"));
    gint64 deadline=g_get_monotonic_time()+3000000;
    while(!completed&&g_get_monotonic_time()<deadline){
        browser_session_tick();
        native_platform_call(35,1,0,0);
    }
    CHECK(completed==1&&started==1);
    browser_session_shutdown();
    char req[512];
    const HttpsTransport* net=&browser_network;
    unsigned len=net->request(req,sizeof(req),"/a","example.org",8443,1);
    CHECK(len<sizeof(req)&&len==strlen(req)&&strstr(req,"Host: example.org:8443\r\n"));
    CHECK(strstr(req,"Accept-Encoding: gzip\r\n")&&strstr(req,"image/webp"));
    CHECK(net->request(req,8,"/","host",443,0)==8);
    const char fixed[]="HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\n";
    const char chunks[]="HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n";
    CHECK(net->response("example.org",443,"/",fixed,sizeof(fixed)-1));
    const char closing[]="HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 4\r\n\r\n";
    CHECK(!net->response("example.org",443,"/",closing,sizeof(closing)-1));
    CHECK(net->headers(fixed,sizeof(fixed)-1,200,0,1,10));
    CHECK(!net->headers(fixed,sizeof(fixed)-1,200,0,1,11));
    CHECK(!net->headers(fixed,sizeof(fixed)-1,302,0,1,10));
    CHECK(net->headers(chunks,sizeof(chunks)-1,200,1,0,0));
    CHECK(!net->headers(chunks,sizeof(chunks)-1,200,0,1,10));
    int count=0;
    GListStore* store=g_list_store_new(G_TYPE_INPUT_STREAM);
    CHECK(store);
    g_signal_connect(store,"items-changed",G_CALLBACK(changed),&count);
    GInputStream* stream=g_memory_input_stream_new_from_data("Wyzar",5,NULL);
    CHECK(stream);
    g_list_store_append(store,stream);
    g_object_unref(stream);
    CHECK(count==1&&g_list_model_get_n_items(G_LIST_MODEL(store))==1);
    stream=g_list_model_get_item(G_LIST_MODEL(store),0);
    g_list_store_remove(store,0);
    CHECK(!count);
    g_object_unref(store);
    char s[8]={0};
    gsize n;
    CHECK(g_input_stream_read_all(stream,s,2,&n,NULL,NULL)&&n==2);
    int got=-1;
    g_input_stream_read_async(stream,s+2,3,G_PRIORITY_DEFAULT,NULL,done,&got);
    for(int i=0;i<8&&got<0;++i)g_main_context_iteration(NULL,FALSE);
    CHECK(got==3&&!strcmp(s,"Wyzar"));
    CHECK(g_input_stream_close(stream,NULL,NULL));
    g_object_unref(stream);
    GCancellable* cancel=g_cancellable_new();
    GPollFD token;
    CHECK(g_cancellable_make_pollfd(cancel,&token));
    CHECK(!g_poll(&token,1,0));
    g_cancellable_cancel(cancel);
    CHECK(g_poll(&token,1,0)==1&&(token.revents&G_IO_IN));
    g_cancellable_release_fd(cancel);
    g_object_unref(cancel);
    char out[6]={0};
    CHECK(browser_page_write(out,6,0,(unsigned char*)s,2));
    CHECK(!browser_page_write(out,6,3,(unsigned char*)s,2));
    CHECK(!browser_page_write(out,8,2,(unsigned char*)s,2));
    CHECK(browser_page_write(out,6,2,(unsigned char*)s+2,3));
    CHECK(!browser_page_write(out,6,5,(unsigned char*)s,1));
    browser_page_close();
    CHECK(!strcmp(out,"Wyzar"));
    UErrorCode status=U_ZERO_ERROR;
    const char mixed[]="A \xd7\x90\xd7\x91 \xf0\x9f\x8c\x90";
    UChar utf16[16];
    int32_t length;
    u_strFromUTF8(utf16,16,&length,mixed,-1,&status);
    CHECK(U_SUCCESS(status)&&length==7&&u_foldCase('Q',0)=='q');
    char back[20];
    u_strToUTF8(back,sizeof(back),NULL,utf16,length,&status);
    CHECK(U_SUCCESS(status)&&!strcmp(back,mixed));
    UBiDi* bidi=ubidi_openSized(16,16,&status);
    CHECK(U_SUCCESS(status)&&bidi);
    ubidi_setPara(bidi,utf16,length,UBIDI_DEFAULT_LTR,NULL,&status);
    CHECK(ubidi_countRuns(bidi,&status)==3&&U_SUCCESS(status));
    int32_t start,size;
    CHECK(ubidi_getVisualRun(bidi,1,&start,&size)==UBIDI_RTL&&start==2&&size==2);
    ubidi_close(bidi);
    CHECK(browser_text_init());
    int widths[sizeof(mixed)];
    int total=browser_shape(16,mixed,sizeof(mixed)-1,widths);
    CHECK(total>0&&widths[2]>=0&&widths[3]<0&&widths[4]>=0&&widths[5]<0);
    CHECK(widths[7]>=0&&widths[8]<0&&widths[9]<0&&widths[10]<0);
    int sum=0;
    for(unsigned i=0;i<sizeof(mixed)-1;++i)if(widths[i]>0)sum+=widths[i];
    CHECK(sum==total);
    CHECK(browser_shape(16,"\xff",1,NULL)==-1);
    browser_text_shutdown();
    u_strFromUTF8(utf16,16,NULL,"\xc0\x80",2,&status);
    CHECK(status==U_INVALID_CHAR_FOUND);
    return frame_exchange();
}
