#include "network.h"
#include "services.h"
#include "secure.h"
#include "user/native_platform.h"
#include "user/native_socket.h"
#include <gio/gio.h>
#include <libsoup/soup-headers.h>
#include <netinet/in.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

// The GSocketConnection owns its native descriptor until TLS is closed.
static int tcp_connect(void** handle,uint32_t* fd,uint32_t ip,uint16_t port){
    GSocket* socket=g_socket_new(G_SOCKET_FAMILY_IPV4,G_SOCKET_TYPE_STREAM,G_SOCKET_PROTOCOL_TCP,NULL);
    if(!socket)return -1;
    g_socket_set_blocking(socket,FALSE);
    guint32 bytes=g_htonl(ip);
    GInetAddress* address=g_inet_address_new_from_bytes((guint8*)&bytes,G_SOCKET_FAMILY_IPV4);
    GSocketAddress* remote=g_inet_socket_address_new(address,port);
    GError* error=NULL;
    gboolean connected=g_socket_connect(socket,remote,NULL,&error);
    gboolean pending=g_error_matches(error,G_IO_ERROR,G_IO_ERROR_PENDING);
    g_clear_error(&error);
    g_object_unref(remote);
    g_object_unref(address);
    if(connected||pending){
        *handle=g_socket_connection_factory_create_connection(socket);
        *fd=g_socket_get_fd(socket);
    }
    g_object_unref(socket);
    return connected?0:pending?WSOCK_IN_PROGRESS:-1;
}
static int tcp_connected(void* stream){
    GSocket* socket=g_socket_connection_get_socket(stream);
    return g_socket_check_connect_result(socket,NULL);
}
static int finish(gssize n,GError* error){
    if(g_error_matches(error,G_IO_ERROR,G_IO_ERROR_WOULD_BLOCK))n=WSOCK_AGAIN;
    g_clear_error(&error);
    return n;
}
static int tcp_send(void* handle,const unsigned char* buf,unsigned len){
    GError* error=NULL;
    gssize n=g_pollable_output_stream_write_nonblocking(
        G_POLLABLE_OUTPUT_STREAM(g_io_stream_get_output_stream(handle)),buf,len,NULL,&error);
    return finish(n,error);
}
static int tcp_receive(void* handle,unsigned char* buf,unsigned len){
    GError* error=NULL;
    gssize n=g_pollable_input_stream_read_nonblocking(
        G_POLLABLE_INPUT_STREAM(g_io_stream_get_input_stream(handle)),buf,len,NULL,&error);
    return finish(n,error);
}
static void tcp_detach(void* handle){
    g_io_stream_close(handle,NULL,NULL);
    g_object_unref(handle);
}
static SoupMessageHeaders* outgoing;
static char form_body[496];
static int posting;
static void forget_form(void){
    volatile char* ptr=form_body;
    for(unsigned i=0;i<sizeof(form_body);++i)ptr[i]=0;
    posting=0;
}
// A page may supply one temporary cookie for its next same-query GET.
// Never merge script input into the server jar or send it on a redirect.
static char search_pair[1536],search_target[2049];
void browser_search_clear(void){
    memset(search_pair,0,sizeof(search_pair));
    memset(search_target,0,sizeof(search_target));
}
int browser_search_stage(const char* target,const char* assignment){
    browser_search_clear();
    if(strncmp(target,"/search?",8)||strlen(target)>=sizeof(search_target))return 0;
    const char* end=strchr(assignment,';');
    if(!end)end=assignment+strlen(assignment);
    const char* eq=strchr(assignment,'=');
    if(!eq||eq==assignment||eq+1>=end||end-assignment>=sizeof(search_pair))return 0;
    for(const char* p=assignment;p<end;++p){
        if(*p<33||*p>126||*p==','||*p=='"'||*p=='\\')return 0;
        if(p<eq&&strchr("()<>@:/[]?{}",*p))return 0;
    }
    if(!strncmp(assignment,"__Host-",7)||!strncmp(assignment,"__Http-",7))return 0;
    for(const char* p=end;*p;){
        ++p;
        while(*p==' ')++p;
        const char* start=p;
        while(*p&&*p!=';')++p;
        size_t n=p-start;
        if(!n)continue;
        if(n>=8&&!g_ascii_strncasecmp(start,"HttpOnly",8))return 0;
        if(n>=5&&!g_ascii_strncasecmp(start,"Path=",5)&&
            !((n==6&&start[5]=='/')||(n==12&&!memcmp(start+5,"/search",7))))return 0;
        if(n>=7&&!g_ascii_strncasecmp(start,"Domain=",7)){
            const char* domain=start+7;n-=7;
            if(n&&*domain=='.'){++domain;--n;}
            if(!((n==10&&!g_ascii_strncasecmp(domain,"google.com",10))||
                (n==14&&!g_ascii_strncasecmp(domain,"www.google.com",14))))return 0;
        }
    }
    memcpy(search_pair,assignment,end-assignment);
    strcpy(search_target,target);
    return 1;
}

static unsigned build_request(char* buf,unsigned capacity,const char* target,const char* host,unsigned port,int gzip,int resource,const char* mime,unsigned payload,int send_origin,const char* cors_origin){
    char authority[264];
    int n=port==443?snprintf(authority,sizeof(authority),"%s",host):
        snprintf(authority,sizeof(authority),"%s:%u",host,port);
    if(n<=0||n>=sizeof(authority)||strpbrk(authority,"\r\n")||strpbrk(target,"\r\n"))return capacity;
    int post=!resource&&posting;
    n=snprintf(buf,capacity,"%s %s HTTP/1.1\r\n",(post||resource==4)?"POST":"GET",target);
    if(n<=0||n>=capacity)return capacity;
    SoupMessageHeaders* h=soup_message_headers_new(SOUP_MESSAGE_HEADERS_REQUEST);
    soup_message_headers_append(h,"Host",authority);
    soup_message_headers_append(h,"Connection","keep-alive");
    if(post){
        char length[16];
        snprintf(length,sizeof(length),"%u",(unsigned)strlen(form_body));
        soup_message_headers_append(h,"Content-Length",length);
        soup_message_headers_append(h,"Content-Type","application/x-www-form-urlencoded");
        char origin[280];
        snprintf(origin,sizeof(origin),"https://%s",authority);
        soup_message_headers_append(h,"Origin",origin);
    }
    if(resource==3&&send_origin){
        char referrer[280];
        snprintf(referrer,sizeof(referrer),"https://%s/",authority);
        soup_message_headers_append(h,"Referer",referrer);
    }
    if(resource==4){
        char length[16],origin[280];
        snprintf(length,sizeof(length),"%u",payload);
        snprintf(origin,sizeof(origin),"https://%s",authority);
        soup_message_headers_append(h,"Content-Length",length);
        soup_message_headers_append(h,"Content-Type",mime);
        soup_message_headers_append(h,"Origin",origin);
    }
    char cookie[3072]={0};
    PlatformClockInfo clock;
    if(!resource){
        if(native_clock_info(&clock)==0&&(clock.flags&PLATFORM_CLOCK_UTC_VALID)){
            unsigned used=cookies_get(host,port,target,clock.utc_seconds,cookie,1536);
            if(!post&&search_pair[0]&&port==443&&!strcmp(host,"www.google.com")&&!strcmp(target,search_target)){
                size_t name=strchr(search_pair,'=')-search_pair+1;
                int clash=0;
                for(char* p=cookie;p&&*p;){
                    if(!strncmp(p,search_pair,name))clash=1;
                    p=strchr(p,';');
                    if(p)p+=2;
                }
                if(!clash)snprintf(cookie+used,sizeof(cookie)-used,"%s%s",used?"; ":"",search_pair);
            }
            if(cookie[0])soup_message_headers_append(h,"Cookie",cookie);
        }
        browser_search_clear();
    }
    soup_message_headers_append(h,"Accept-Encoding",gzip?"gzip":"identity");
    if(resource==2)soup_message_headers_append(h,"Origin",cors_origin?cors_origin:"null");
    soup_message_headers_append(h,"Accept",resource==4?"*/*":resource==3?"text/html":resource==2?"application/json, text/plain, text/css":resource?"text/css, text/javascript, application/javascript, image/png, image/jpeg, image/webp, image/svg+xml":"text/html, text/plain, image/png, image/jpeg, image/webp, application/json");
    const char* agent=outgoing?soup_message_headers_get_one(outgoing,"User-Agent"):NULL;
    soup_message_headers_append(h,"User-Agent",agent?agent:"WyzarOS-Browser/0.13 WPEWebKit/2.54.5");
    SoupMessageHeadersIter iter;
    soup_message_headers_iter_init(&iter,h);
    const char *name,*value;
    unsigned used=n;
    while(soup_message_headers_iter_next(&iter,&name,&value)){
        n=snprintf(buf+used,capacity-used,"%s: %s\r\n",name,value);
        if(n<=0||n>=capacity-used){used=capacity;break;}
        used+=n;
    }
    soup_message_headers_unref(h);
    if(capacity-used<3)return capacity;
    memcpy(buf+used,"\r\n",3);
    used+=2;
    if(post){
        unsigned length=strlen(form_body);
        if(length>=capacity-used)return capacity;
        memcpy(buf+used,form_body,length+1);
        used+=length;
    }
    return used;
}
unsigned browser_post_headers(char* buf,unsigned capacity,const char* target,const char* host,unsigned port,int gzip,const char* mime,unsigned payload){
    return build_request(buf,capacity,target,host,port,gzip,4,mime,payload,0,NULL);
}
// The strict incremental parser rejects ambiguous framing first. Require
// libsoup to agree before following redirects or accepting any payload.
static unsigned request(char* buf,unsigned capacity,const char* target,const char* host,unsigned port,int gzip){
    return build_request(buf,capacity,target,host,port,gzip,0,NULL,0,0,NULL);
}
static unsigned resource_request(char* buf,unsigned capacity,const char* target,const char* host,unsigned port,int gzip){
    return build_request(buf,capacity,target,host,port,gzip,1,NULL,0,0,NULL);
}
static unsigned origin_frame_request(char* buf,unsigned capacity,const char* target,const char* host,unsigned port,int gzip){
    return build_request(buf,capacity,target,host,port,gzip,3,NULL,0,1,NULL);
}
static unsigned frame_request(char* buf,unsigned capacity,const char* target,const char* host,unsigned port,int gzip){
    return build_request(buf,capacity,target,host,port,gzip,3,NULL,0,0,NULL);
}
static int headers(const char* buf,unsigned n,unsigned status,int chunked,int fixed,uint64_t length){
    SoupMessageHeaders* h=soup_message_headers_new(SOUP_MESSAGE_HEADERS_RESPONSE);
    guint code=0;
    gboolean ok=soup_headers_parse_response(buf,n,h,NULL,&code,NULL)&&code==status;
    if(ok){
        SoupEncoding expected=chunked?SOUP_ENCODING_CHUNKED:fixed?SOUP_ENCODING_CONTENT_LENGTH:SOUP_ENCODING_EOF;
        ok=soup_message_headers_get_encoding(h)==expected&&
            (!fixed||soup_message_headers_get_content_length(h)==length);
    }
    soup_message_headers_unref(h);
    return ok;
}
// Called only after the authenticated response has passed both parsers.
// Any unusual connection option makes this stream ineligible for reuse.
static int check_response(const char* host,uint16_t port,const char* path,const char* raw,unsigned n,int resource){
    SoupMessageHeaders* h=soup_message_headers_new(SOUP_MESSAGE_HEADERS_RESPONSE);
    SoupHTTPVersion version;
    guint code=0;
    if(!soup_headers_parse_response(raw,n,h,&version,&code,NULL)){
        soup_message_headers_unref(h);
        return 0;
    }
    SoupEncoding enc=soup_message_headers_get_encoding(h);
    int redirect=code==301||code==302||code==303||code==307||code==308;
    int reuse=version==SOUP_HTTP_1_1&&
        ((code==200&&(enc==SOUP_ENCODING_CHUNKED||enc==SOUP_ENCODING_CONTENT_LENGTH))||
         (redirect&&enc==SOUP_ENCODING_CONTENT_LENGTH&&soup_message_headers_get_content_length(h)==0));
    PlatformClockInfo clock;
    int valid=native_clock_info(&clock)==0&&(clock.flags&PLATFORM_CLOCK_UTC_VALID);
    const char *name,*value;
    SoupMessageHeadersIter iter;
    soup_message_headers_iter_init(&iter,h);
    while(soup_message_headers_iter_next(&iter,&name,&value)){
        if(!g_ascii_strcasecmp(name,"Connection")&&g_ascii_strcasecmp(value,"keep-alive"))reuse=0;
        if(!g_ascii_strcasecmp(name,"Upgrade"))reuse=0;
        if(!resource&&valid&&!g_ascii_strcasecmp(name,"Set-Cookie"))
            cookies_store(host,port,path,value,clock.utc_seconds);
    }
    soup_message_headers_unref(h);
    return reuse;
}
static int response(const char* host,uint16_t port,const char* path,const char* raw,unsigned n){
    return check_response(host,port,path,raw,n,0);
}
static int resource_response(const char* host,uint16_t port,const char* path,const char* raw,unsigned n){
    return check_response(host,port,path,raw,n,1);
}
// Asset loads run after the SoupSession callback has finished. Its
// session tick no longer drives the GResolver task at that point.
static int resource_resolved(void* lookup,uint32_t* address){
    g_main_context_iteration(NULL,FALSE);
    return browser_lookup_result(lookup,address);
}
// Resource requests from a sandboxed page never read or mutate the session cookie jar.
static unsigned public_data_request(char* buf,unsigned capacity,const char* target,const char* host,unsigned port,int gzip){
    return build_request(buf,capacity,target,host,port,gzip,2,NULL,0,0,NULL);
}
static unsigned cors_request(char* buf,unsigned capacity,const char* target,const char* host,unsigned port,int gzip,const char* origin){
    return build_request(buf,capacity,target,host,port,gzip,2,NULL,0,0,origin);
}
const HttpsTransport browser_public_data={
    tcp_connect,tcp_connected,tcp_send,tcp_receive,tcp_detach,public_data_request,headers,
    browser_lookup,resource_resolved,browser_lookup_close,
    browser_secure_start,browser_secure_handshake,browser_secure_io,secure_valid,secure_idle,resource_response,cors_request
};
const HttpsTransport browser_resources={
    tcp_connect,tcp_connected,tcp_send,tcp_receive,tcp_detach,resource_request,headers,
    browser_lookup,resource_resolved,browser_lookup_close,
    browser_secure_start,browser_secure_handshake,browser_secure_io,secure_valid,secure_idle,resource_response
};
const HttpsTransport browser_frames={
    tcp_connect,tcp_connected,tcp_send,tcp_receive,tcp_detach,frame_request,headers,
    browser_lookup,resource_resolved,browser_lookup_close,
    browser_secure_start,browser_secure_handshake,browser_secure_io,secure_valid,secure_idle,resource_response
};
const HttpsTransport browser_origin_frames={
    tcp_connect,tcp_connected,tcp_send,tcp_receive,tcp_detach,origin_frame_request,headers,
    browser_lookup,resource_resolved,browser_lookup_close,
    browser_secure_start,browser_secure_handshake,browser_secure_io,secure_valid,secure_idle,resource_response
};
const HttpsTransport browser_network={
    tcp_connect,tcp_connected,tcp_send,tcp_receive,tcp_detach,request,headers,
    browser_lookup,browser_lookup_result,browser_lookup_close,
    browser_secure_start,browser_secure_handshake,browser_secure_io,secure_valid,secure_idle,response
};

// GInetAddress stringification for the guest's IPv4 family.
const char* inet_ntop(int family,const void* src,char* dst,socklen_t len){
    if(family!=AF_INET){errno=EAFNOSUPPORT;return NULL;}
    const unsigned char* p=src;
    char addr[16];
    int n=snprintf(addr,sizeof(addr),"%u.%u.%u.%u",p[0],p[1],p[2],p[3]);
    if(n<0||n>=len){errno=ENOSPC;return NULL;}
    memcpy(dst,addr,n+1);
    return dst;
}

// RFC 5987 Latin-1 parameters used by libsoup. Every source byte maps to
// a Unicode scalar, so there is no need for a replacement character.
gchar* g_convert_with_fallback(const gchar* s,gssize len,const gchar* to,const gchar* from,
                               const gchar* fallback,gsize* read,gsize* written,GError** error){
    if(read)*read=0;
    if(written)*written=0;
    if(g_ascii_strcasecmp(to,"UTF-8")||g_ascii_strcasecmp(from,"iso-8859-1")){
        g_set_error_literal(error,G_CONVERT_ERROR,G_CONVERT_ERROR_NO_CONVERSION,"Unsupported conversion");
        return NULL;
    }
    gsize n=len<0?strlen(s):(gsize)len;
    GString* out=g_string_sized_new(n);
    for(gsize i=0;i<n;++i)g_string_append_unichar(out,(guchar)s[i]);
    if(read)*read=n;
    if(written)*written=out->len;
    return g_string_free(out,FALSE);
}

#include <libsoup/soup-wyzar.h>

// A single session per browser. All requests and callbacks run on the
// default context. Cancellation can race a queued completion, so match
// the exact message before publishing a result into a new tab.
static SoupSession* session;
static SoupMessage* current;
static BrowserFetch driver;
static unsigned callbacks;

static GInputStream* advance(SoupMessage* message,gboolean first,GError** error){
    BrowserReply reply={0};
    outgoing=soup_message_get_request_headers(message);
    int result=driver.step(first,&reply);
    outgoing=NULL;
    if(!result)return NULL;
    if(result<0||!soup_wyzar_response(message,reply.url,reply.headers,reply.header_size)){
        g_set_error_literal(error,G_IO_ERROR,G_IO_ERROR_FAILED,"HTTPS response failed");
        return NULL;
    }
    // The UI keeps its page buffer alive until the one outstanding
    // session callback has consumed the stream.
    GBytes* body=g_bytes_new_static(reply.bytes,reply.size);
    GInputStream* input=g_memory_input_stream_new_from_bytes(body);
    g_bytes_unref(body);
    return input;
}
static void completed(GObject* source,GAsyncResult* result,gpointer user){
    GError* error=NULL;
    GBytes* bytes=soup_session_send_and_read_finish(SOUP_SESSION(source),result,&error);
    if(current==user){
        g_clear_object(&current);
        gsize size=0;
        const void* data=bytes?g_bytes_get_data(bytes,&size):NULL;
        forget_form();
        driver.finish(bytes!=NULL,data,size);
    }
    g_clear_error(&error);
    g_clear_pointer(&bytes,g_bytes_unref);
    --callbacks;
}
void browser_session_init(BrowserFetch fetch){
    driver=fetch;
    session=soup_session_new();
    soup_session_set_user_agent(session,"WyzarOS-Browser/0.13 WPEWebKit/2.54.5");
    soup_wyzar_set_driver(session,(SoupWyzarDriver){advance,fetch.cancel});
}
int browser_session_begin(const char* url){
    return browser_session_form(url,NULL);
}
int browser_session_form(const char* url,const char* body){
    if(!session||current||(body&&strlen(body)>=sizeof(form_body)))return 0;
    current=soup_message_new(body?"POST":"GET",url);
    if(!current)return 0;
    posting=body!=NULL;
    if(body)memcpy(form_body,body,strlen(body)+1);
    ++callbacks;
    soup_session_send_and_read_async(session,current,G_PRIORITY_DEFAULT,NULL,completed,current);
    return 1;
}
void browser_session_cancel(void){
    forget_form();
    g_clear_object(&current);
    if(session)soup_session_abort(session);
}
void browser_session_tick(void){
    if(callbacks)g_main_context_iteration(NULL,FALSE);
}
void browser_session_shutdown(void){
    browser_session_cancel();
    while(callbacks)g_main_context_iteration(NULL,TRUE);
    cookies_clear();
    g_clear_object(&session);
}
