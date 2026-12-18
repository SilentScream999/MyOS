#include "network.h"
#include "user/native_socket.h"
#include <gio/gio.h>
#include <libsoup/soup-headers.h>
#include <netinet/in.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

// Nonblocking GIO streams borrow the connection. TLS drives retries from
// the browser's main context, so a busy peer never blocks the UI thread.
typedef struct { GInputStream parent; uint32_t fd; } TcpInput;
typedef struct { GOutputStream parent; uint32_t fd; } TcpOutput;
typedef GInputStreamClass TcpInputClass;
typedef GOutputStreamClass TcpOutputClass;
G_DEFINE_TYPE(TcpInput,tcp_input,G_TYPE_INPUT_STREAM)
G_DEFINE_TYPE(TcpOutput,tcp_output,G_TYPE_OUTPUT_STREAM)
static gssize io_result(int r,GError** error){
    if(r>=0)return r;
    g_set_error_literal(error,G_IO_ERROR,r==WSOCK_AGAIN?G_IO_ERROR_WOULD_BLOCK:G_IO_ERROR_FAILED,"TCP I/O");
    return -1;
}
static gssize read_tcp(GInputStream* s,void* buf,gsize n,GCancellable* c,GError** error){
    return io_result(native_socket_recv(((TcpInput*)s)->fd,buf,MIN(n,WSOCK_IO_MAX)),error);
}
static gssize write_tcp(GOutputStream* s,const void* buf,gsize n,GCancellable* c,GError** error){
    return io_result(native_socket_send(((TcpOutput*)s)->fd,buf,MIN(n,WSOCK_IO_MAX)),error);
}
static void tcp_input_class_init(TcpInputClass* cls){cls->read_fn=read_tcp;}
static void tcp_output_class_init(TcpOutputClass* cls){cls->write_fn=write_tcp;}
static void tcp_input_init(TcpInput* s){}
static void tcp_output_init(TcpOutput* s){}
static int tcp_connect(void** handle,uint32_t fd,uint32_t ip,uint16_t port){
    guint32 bytes=g_htonl(ip);
    GInetAddress* address=g_inet_address_new_from_bytes((guint8*)&bytes,G_SOCKET_FAMILY_IPV4);
    GSocketAddress* remote=g_inet_socket_address_new(address,port);
    struct sockaddr_in endpoint={0};
    gboolean ok=g_socket_address_to_native(remote,&endpoint,sizeof(endpoint),NULL);
    g_object_unref(remote);
    g_object_unref(address);
    if(!ok)return -1;
    int result=connect(fd,(struct sockaddr*)&endpoint,sizeof(endpoint))<0?-errno:0;
    if(result&&result!=WSOCK_IN_PROGRESS)return result;
    TcpInput* in=g_object_new(tcp_input_get_type(),NULL);
    TcpOutput* out=g_object_new(tcp_output_get_type(),NULL);
    in->fd=out->fd=fd;
    *handle=g_simple_io_stream_new(G_INPUT_STREAM(in),G_OUTPUT_STREAM(out));
    g_object_unref(in);
    g_object_unref(out);
    return result;
}
static int finish(gssize n,GError* error){
    if(g_error_matches(error,G_IO_ERROR,G_IO_ERROR_WOULD_BLOCK))n=WSOCK_AGAIN;
    g_clear_error(&error);
    return n;
}
static int tcp_send(void* handle,const unsigned char* buf,unsigned len){
    GError* error=NULL;
    gssize n=g_output_stream_write(g_io_stream_get_output_stream(handle),buf,len,NULL,&error);
    return finish(n,error);
}
static int tcp_receive(void* handle,unsigned char* buf,unsigned len){
    GError* error=NULL;
    gssize n=g_input_stream_read(g_io_stream_get_input_stream(handle),buf,len,NULL,&error);
    return finish(n,error);
}
static void tcp_detach(void* handle){
    g_io_stream_close(handle,NULL,NULL);
    g_object_unref(handle);
}
static unsigned request(char* buf,unsigned capacity,const char* target,const char* host,unsigned port,int gzip){
    char authority[264];
    int n=port==443?snprintf(authority,sizeof(authority),"%s",host):
        snprintf(authority,sizeof(authority),"%s:%u",host,port);
    if(n<=0||n>=sizeof(authority)||strpbrk(authority,"\r\n")||strpbrk(target,"\r\n"))return capacity;
    n=snprintf(buf,capacity,"GET %s HTTP/1.1\r\n",target);
    if(n<=0||n>=capacity)return capacity;
    SoupMessageHeaders* h=soup_message_headers_new(SOUP_MESSAGE_HEADERS_REQUEST);
    soup_message_headers_append(h,"Host",authority);
    soup_message_headers_append(h,"Connection","close");
    soup_message_headers_append(h,"Accept-Encoding",gzip?"gzip":"identity");
    soup_message_headers_append(h,"Accept","text/html, text/plain, image/png, image/jpeg, image/webp");
    soup_message_headers_append(h,"User-Agent","WyzarOS-HTTPS/1");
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
    return used+2;
}
// The strict incremental parser rejects ambiguous framing first. Require
// libsoup to agree before following redirects or accepting any payload.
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
const HttpsTransport browser_network={tcp_connect,tcp_send,tcp_receive,tcp_detach,request,headers};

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
