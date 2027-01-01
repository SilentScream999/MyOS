#ifndef WYZAR_HTTPS_DOWNLOAD_H
#define WYZAR_HTTPS_DOWNLOAD_H
#include "user/native_ui.h"
#include "user/native_socket.h"
#include "user/native_platform.h"
#include "src/core/network_abi.h"
#include "user/tls/client.h"
#include "user/tls/http.h"
#include "user/tls/transport.h"
#include "user/tls/crypto_config.h"

namespace native_https {
struct Download {
    enum Stage {Idle,Dns,Connecting,Handshake,Request,Body,Complete,Error,Cancelled};
    Stage stage=Idle;Url url;Response response;native_tls::Client tls;
    char destination[256]{},partial[256]{},request[6144]{},message[192]{};
    unsigned sent=0,request_bytes=0,redirects=0,sequence=0;uint32_t socket=0;
    int64_t file=-1;bool dns_owned=false;uint64_t started=0,progress=0,now=0;
    const unsigned char* roots=nullptr;size_t root_bytes=0;
    unsigned char buffer[16384]{};int tls_error=0;uint32_t verify_flags=0;
    char* page=nullptr;
    int (*page_write)(char*,size_t,size_t,const unsigned char*,size_t)=nullptr;
    struct Upload {
        char* data;
        unsigned size;
        const char* mime;
        unsigned (*headers)(char*,unsigned,const char*,const char*,unsigned,int,const char*,unsigned);
    } upload{};
    const HttpsTransport* transport=nullptr;
    void* stream=nullptr;
    void* lookup=nullptr;
    // Each download lane can retain a verified connection. Keep that
    // connection only for the exact origin of a self-delimited response.
    struct IdleConnection {
        void* stream=nullptr;
        uint32_t socket=0;
        char host[254]{};
        uint16_t port=0;
        uint64_t since=0;
    } pooled;
    bool (*assetRedirect)(void*,const Url&)=nullptr;
    void* assetRedirectContext=nullptr;
    bool dataFormats=false;
    char corsOrigin[280]{};
    bool reused=false,headersReported=false,responseReusable=false;
    void evict(){
        if(pooled.stream)transport->detach(pooled.stream);
        pooled={};
    }
    void expire(uint64_t time){
        if(pooled.stream&&time-pooled.since>=15000)evict();
    }
    bool take_connection(){
        if(!pooled.stream)return false;
        SocketPoll poll{pooled.socket,WSOCK_IN,0};
        if(now-pooled.since>=15000||url.port!=pooled.port||
           !equal(pooled.host,native_length(pooled.host),url.host)||
           !transport->idle(pooled.stream)||native_socket_poll(&poll,1)!=0||poll.revents){
            evict();
            return false;
        }
        stream=pooled.stream;socket=pooled.socket;pooled={};
        reused=true;stage=Handshake;note("Reusing secure connection...");
        return true;
    }
    bool retry_stale(){
        if(!reused||response.header_used||sent||!transport->valid(stream))return false;
        disconnect();
        route();
        return true;
    }
    size_t capacity=0;
    bool identityOnly=false,reader_formats=false,subresource=false,embedded=false,publicOnly=false,formPost=false;
    bool readable()const{
        if(upload.data)return response.media==Response::Binary||response.media==Response::Json||response.media==Response::Text;
        if(dataFormats&&response.media==Response::Binary)return true;
        if(subresource&&embedded)return response.media==Response::Html&&!response.frameRestriction;
        if(subresource)return response.media==Response::Svg||response.media==Response::Text||response.media==Response::Json||response.media==Response::Css||response.media==Response::Javascript||response.image();
        return response.media==Response::Html||response.media==Response::Text||
               (reader_formats&&(response.image()||response.media==Response::Json));
    }
    bool active()const{return stage>=Dns&&stage<=Body;}
    void note(const char* text){native_copy(message,sizeof(message),text);}
    static int64_t net(unsigned action,void* p=nullptr,unsigned n=0){return (int64_t)native_call(SYS_NETWORK,action,(uint64_t)p,n);}
    static int send(void* context,const unsigned char* data,size_t size){
        auto* self=(Download*)context;unsigned n=size>4096?4096:size;
        int result=self->stream?self->transport->send(self->stream,data,n):native_socket_send(self->socket,data,n);
        return result==WSOCK_AGAIN?MBEDTLS_ERR_SSL_WANT_WRITE:result<0?MBEDTLS_ERR_SSL_INTERNAL_ERROR:result;
    }
    static int receive(void* context,unsigned char* data,size_t size){
        auto* self=(Download*)context;unsigned n=size>4096?4096:size;
        int result=self->stream?self->transport->receive(self->stream,data,n):native_socket_recv(self->socket,data,n);
        return result==WSOCK_AGAIN?MBEDTLS_ERR_SSL_WANT_READ:result<0?MBEDTLS_ERR_SSL_INTERNAL_ERROR:result;
    }
    void disconnect(){
        if(lookup){transport->cancel_lookup(lookup);lookup=nullptr;}
        tls.close();if(stream){transport->detach(stream);stream=nullptr;socket=0;}if(socket){native_socket_close(socket);socket=0;}if(dns_owned){net(NET_CANCEL);dns_owned=false;}}
    void cleanup(){disconnect();if(file>=0){sys_close(file);file=-1;}if(partial[0]){sys_unlink(partial);partial[0]=0;}}
    bool fail(const char* reason){tls_error=tls.error;verify_flags=tls.verify_flags;cleanup();stage=Error;note(reason);return false;}
    void cancel(){if(active()){cleanup();stage=Cancelled;note("Download cancelled.");}}
    bool route(){
        headersReported=responseReusable=false;
        response={};if(transport)response.validate=transport->headers;response.allowRateLimitPage=page&&reader_formats&&!subresource;
        response.allowFrameError=page&&subresource&&embedded;
        response.expectedOrigin=corsOrigin[0]?corsOrigin:nullptr;
        response.allow_gzip=page&&reader_formats&&!identityOnly;sent=request_bytes=0;progress=now;
        reused=false;
        if(take_connection())return true;
        if(url.literal)return connect();
        if(transport){
            lookup=transport->lookup(url.host);
            if(!lookup)return fail("DNS unavailable.");
            stage=Dns;note("Resolving host...");return true;
        }
        NetworkRequest query{};query.length=(uint16_t)native_length(url.host);memcpy(query.data,url.host,query.length);
        int64_t result=net(NET_RESOLVE,&query,sizeof(query));
        if(result<0)return fail(result==-2?"DNS is busy. Try again shortly.":"DNS unavailable. Check Ethernet and addressing.");
        dns_owned=true;stage=Dns;note("Resolving host...");return true;
    }
    bool connect(){
        // Check the actual DNS result immediately before opening the socket.
        if(publicOnly&&!publicAssetAddress(url.address))return fail("Restricted resource address.");
        int result;
        if(transport)result=transport->connect(&stream,&socket,url.address,url.port);
        else{
            int64_t fd=native_socket_open(WSOCK_STREAM);
            if(fd<=0)return fail("Could not create a network socket.");
            socket=(uint32_t)fd;
            result=native_socket_connect(socket,url.address,url.port);
        }
        if(result!=0&&result!=WSOCK_IN_PROGRESS)return fail("Connection failed. Check the address and network.");
        stage=Connecting;progress=now;note("Connecting...");return true;
    }
    bool begin_page(const char* address,char* output,size_t size,const unsigned char* trusted,size_t trusted_bytes){
        if(!output||!size)return false;
        return begin(address,nullptr,trusted,trusted_bytes,output,size);
    }
    bool begin(const char* address,const char* target,const unsigned char* trusted,size_t trusted_bytes,
               char* output=nullptr,size_t size=0){
        cleanup();stage=Idle;tls_error=0;verify_flags=0;redirects=0;roots=trusted;root_bytes=trusted_bytes;
        page=output;capacity=size;
        if(!url.parse(address))return fail("Enter an HTTPS URL with an IPv4 address or ASCII hostname.");
        PlatformClockInfo clock{};
        if(wyzar_tls_clock(&clock)<0||!(clock.flags&PLATFORM_CLOCK_UTC_VALID))return fail("Confirm the UTC clock in Terminal first (time rtc ...).");
        started=progress=now=clock.monotonic_ms;
        if(page){
            if(!capacity)return fail("Empty page buffer.");
            page[0]=0;
            return route();
        }
        if(!target||target[0]!='/'||native_length(target)>220||!target[1])return fail("Choose an absolute destination path of at most 220 characters.");
        for(const char* p=target;*p;++p)if((unsigned char)*p<32||(unsigned char)*p==127)return fail("Invalid destination path.");
        native_copy(destination,sizeof(destination),target);file_info info{};
        if(sys_stat(destination,&info)==0)return fail("That destination exists. Choose a new file name.");
        uint64_t pid=native_call(39);
        for(unsigned attempt=0;attempt<16;++attempt){
            int n=wyzar_tls_snprintf(partial,sizeof(partial),"%s.part.%lu.%u",destination,(unsigned long)pid,++sequence);
            if(n<=0||(unsigned)n>=sizeof(partial)){partial[0]=0;return fail("Destination path is too long.");}
            file=(int64_t)sys_open(partial,0xc1);if(file>=0)break;
            partial[0]=0;
        }
        if(file<0)return fail("Cannot create a temporary file. Check its folder and free space.");
        return route();
    }
    bool redirected(){
        if(formPost)return fail("Form redirects are disabled.");
        if(subresource&&!assetRedirect)return fail("Resource redirects are disabled.");
        if(++redirects>3)return fail("Too many HTTPS redirects (limit 3).");
        char next[2049];const char* location=response.location;
        if(page){
            if(!resolve(url,location,next))return fail("Unsupported or insecure redirect.");
        }else if(location[0]=='/'&&location[1]!='/'){
            int n=url.port==443?wyzar_tls_snprintf(next,sizeof(next),"https://%s%s",url.host,location):
                wyzar_tls_snprintf(next,sizeof(next),"https://%s:%u%s",url.host,(unsigned)url.port,location);
            if(n<0||(unsigned)n>=sizeof(next))return fail("Redirect URL is too long.");
        }else if(!copy(next,sizeof(next),location,native_length(location)))return fail("Redirect URL is too long.");
        Url replacement;if(!replacement.parse(next))return fail("Redirect requires an unsupported or insecure URL.");
        if(subresource){
            if(!assetRedirect(assetRedirectContext,replacement))return fail("Resource redirect blocked by policy.");
            // Redirects remain anonymous public resources, including images
            // that began on the document origin. Drop any private connection.
            evict();publicOnly=true;
#ifdef WYZAR_ASSET_TEST_PORT
            if(replacement.literal&&replacement.address==0x0a000202&&replacement.port==WYZAR_ASSET_TEST_PORT)
                publicOnly=false;
#endif
        }
        disconnect();url=replacement;return route();
    }
    bool report_headers(){
        if(!headersReported){
            responseReusable=transport&&transport->response(url.host,url.port,url.target,response.header,response.header_used);
            headersReported=true;
        }
        return responseReusable;
    }
    void retain_response(){
        if(stream&&report_headers()
           &&transport->idle(stream)){
            pooled.stream=stream;pooled.socket=socket;pooled.port=url.port;pooled.since=now;
            native_copy(pooled.host,sizeof(pooled.host),url.host);
            stream=nullptr;socket=0;
        }
    }
    bool publish(){
        if(!(stream?transport->valid(stream):tls.clock_ok())){tls.fail(native_tls::ClockError);return fail(tls_message(native_tls::ClockError));}
        if(page){
            if(!readable())return fail("Unsupported page format.");
            if(!dataFormats||!page_write)page[response.received]=0;
            retain_response();
            disconnect();stage=Complete;note("Page loaded.");return true;
        }
        if((int64_t)native_call(74,(uint64_t)file)!=0)return fail("Could not flush the completed download.");
        if(!tls.clock_ok()){tls.fail(native_tls::ClockError);return fail(tls_message(native_tls::ClockError));}
        sys_close(file);file=-1;
        if(sys_rename(partial,destination)!=0)return fail("Could not publish download. Check whether the destination now exists.");
        partial[0]=0;disconnect();stage=Complete;note("Download complete. Certificate and hostname verified.");return true;
    }
    const char* tls_message(int result){
        if(result==native_tls::ClockError)return "UTC became unavailable or changed. Check time and retry.";
        if(result==native_tls::EntropyError||wyzar_tls_entropy_error())return "Secure randomness is unavailable. HTTPS cannot continue.";
        if(result==native_tls::TrustError)return "The certificate trust store could not be loaded.";
        if(tls.verify_flags||result==MBEDTLS_ERR_X509_CERT_VERIFY_FAILED)return "Certificate verification failed. Check UTC, hostname and server trust.";
        return "TLS connection failed. The download was not published.";
    }
    void step(){
        if(!active())return;PlatformClockInfo clock{};
        if(wyzar_tls_clock(&clock)<0||!(clock.flags&PLATFORM_CLOCK_UTC_VALID)){fail("UTC is unavailable. Check the clock before retrying.");return;}
        now=clock.monotonic_ms;
        if(now-started>300000||now-progress>30000){fail("Download timed out.");return;}
        if(stage==Dns&&lookup){
            int result=transport->resolved(lookup,&url.address);
            if(result<0){fail("Hostname lookup failed.");return;}
            if(!result)return;
            transport->cancel_lookup(lookup);lookup=nullptr;
            connect();return;
        }
        if(stage==Dns){NetworkInfo info{};if(net(NET_INFO,&info,sizeof(info))<0){fail("DNS status unavailable.");return;}
            if(info.state==7){fail("Hostname lookup failed.");return;}
            if(info.state!=6)return;
            unsigned char ip[4];if(net(NET_READ,ip,4)!=4){fail("DNS returned no usable IPv4 address.");return;}
            url.address=((uint32_t)ip[0]<<24)|((uint32_t)ip[1]<<16)|((uint32_t)ip[2]<<8)|ip[3];net(NET_CANCEL);dns_owned=false;connect();return;
        }
        if(stage==Connecting){SocketPoll poll{socket,WSOCK_OUT,0};int result=native_socket_poll(&poll,1);
            if(result<0||(poll.revents&(WSOCK_ERR|WSOCK_HUP|WSOCK_NVAL))){fail("The server connection failed.");return;}
            if(!(poll.revents&WSOCK_OUT))return;
            if(stream&&!transport->connected(stream)){fail("Socket connection failed.");return;}
            result=stream?transport->start_tls(&stream,url.host,url.port):tls.begin(url.host,roots,root_bytes,this,send,receive);
            if(result<0){fail(tls_message(result));return;}stage=Handshake;progress=now;note("Verifying the secure connection...");return;
        }
        if(stage==Handshake){int result=stream?transport->handshake(stream):tls.handshake();if(result<0){fail(tls_message(result));return;}if(result)return;
            request_bytes=upload.data?upload.headers(request,sizeof(request),url.target,url.host,url.port,response.allow_gzip,upload.mime,upload.size):
                transport&&transport->cors_request?transport->cors_request(request,sizeof(request),url.target,url.host,url.port,response.allow_gzip,corsOrigin[0]?corsOrigin:"null"):
                transport?transport->request(request,sizeof(request),url.target,url.host,url.port,response.allow_gzip):(unsigned)(url.port==443?
                wyzar_tls_snprintf(request,sizeof(request),"GET %s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\nAccept-Encoding: %s\r\nUser-Agent: WyzarOS-HTTPS/1\r\n\r\n",url.target,url.host,response.allow_gzip?"gzip":"identity"):
                wyzar_tls_snprintf(request,sizeof(request),"GET %s HTTP/1.1\r\nHost: %s:%u\r\nConnection: close\r\nAccept-Encoding: %s\r\nUser-Agent: WyzarOS-HTTPS/1\r\n\r\n",url.target,url.host,(unsigned)url.port,response.allow_gzip?"gzip":"identity"));
            if(request_bytes>=sizeof(request)){fail("HTTP request is too long.");return;}stage=Request;progress=now;note("Requesting file...");return;
        }
        if(stage==Request){
            if(reused&&!sent){
                SocketPoll poll{socket,WSOCK_IN,0};
                if((native_socket_poll(&poll,1)!=0||poll.revents)&&retry_stale())return;
            }
            bool body=sent>=request_bytes;
            char* chunk=body?upload.data+(sent-request_bytes):request+sent;
            unsigned count=body?upload.size-(sent-request_bytes):request_bytes-sent;
            if(count>4096)count=4096;
            int result=stream?transport->secure_io(stream,chunk,count,1):tls.write((const unsigned char*)chunk,count);
            if(native_tls::retry(result))return;if(result<=0){fail(tls_message(result));return;}sent+=(unsigned)result;progress=now;
            if(sent==request_bytes+upload.size){if(formPost)memset(request,0,sizeof(request));stage=Body;note("Downloading...");}return;
        }
        // Consume ready TLS records together instead of sleeping between
        // 4 KiB fragments. Stop on would-block and bound work so input and
        // the other download lane still get an event-loop turn.
        auto burstStart=native_monotonic_ms();
        for(unsigned batch=0;batch<4;++batch){
        int result=stream?transport->secure_io(stream,buffer,sizeof(buffer),0):tls.read(buffer,sizeof(buffer));if(native_tls::retry(result))return;
        if(result==0||result==MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY){if(!response.finish(result==MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY)){fail(response.error);return;}}
        else if(result<0){fail(tls_message(result));return;}
        else{
            progress=now;
            const char* issue=nullptr;
            if(!response.feed(buffer,(size_t)result,[&](const unsigned char* data,size_t n){
                if(!page)return sys_write(file,(const char*)data,n)==n;
                if(!readable())issue="Unsupported page format.";
                else if(response.content_length>=capacity||n>=capacity-response.received)
                    issue="This page exceeds the browser size limit.";
                if(issue)return false;
                if(page_write){
                    if(!page_write(page,capacity,response.received,data,n)){
                        issue="Could not write page stream.";
                        return false;
                    }
                }else memcpy(page+response.received,data,n);
                return true;
            })){fail(issue?issue:response.error);return;}
        }
        if(response.state==Response::Done){if(response.redirect){
            if(stream&&transport->valid(stream))retain_response();
            redirected();
        }else publish();return;}
        if(native_monotonic_ms()-burstStart>=2)return;
        }
    }
};
}
#endif
