#include "user/native_tools.h"
#include "src/gui/window_input.h"
#include "user/native_platform.h"
#include "user/tls/download.h"
#include "src/core/process_info.h"
#include "src/core/video_present.h"
#include "engine.h"
#include "media.h"
#include "network.h"
#include "Search.h"
#include "secure.h"
#include "display.h"

#include "webcore/PageClient.h"
#include "webcore/Profile.h"
static WebFrame::Profile profile;
#ifdef WYZAR_ASSET_TEST_PORT
#include "tests/browser_profile.h"
#endif
namespace {
using native_https::Download;
constexpr int top=84,bottom=26,limit=5,historyLimit=16;
constexpr uint32_t ink=0xffefedf9,muted=0xffb9b3cf,accent=0xffb69afc,
    toolbar=0xff282437,field=0xff181622,paper=0xfffaf9fcu,bodyInk=0xff302c40,blue=0xff5341b1;
struct Entry {char url[2049];int scroll;};
struct Tab {
    WebFrame::Surface surface;
    Entry history[historyLimit];
    int position,last;
    char title[128];
    BrowserImage image;
    char status[192];
    char timing[128];
    bool error;
    Entry& current(){return history[position];}
    void note(const char* text,bool bad=false){timing[0]=0;native_copy(status,sizeof(status),text);error=bad;}
    void init(){timing[0]=0;position=last=0;history[0]={};title[0]=0;note("Ready");}
    void push(const char* url){
        if(position==historyLimit-1){
            for(int i=1;i<historyLimit;++i)history[i-1]=history[i];
            --position;
        }
        last=++position;
        native_copy(current().url,sizeof(current().url),url);current().scroll=0;
    }
};
static constinit Tab tabs[limit]{};
static Tab* order[limit];
static int selected,count;
static Tab& tab(){return *order[selected];}
static constinit Download transfer;
static bool followingSearch,verificationPage;
static uint64_t navigationStart,documentReady,workerReady;
static char page[WebFrame::maxDocument+1];
static char address[2049],pending[2049];
static constinit WebFrame::Client web{};
// Only the last document still owns the bytes in page[]. Invalidate the
// association before another navigation can reuse that buffer.
static Tab* bufferedTab;
static unsigned bufferedLength;
static Tab* owner;
static BrowserDocument streamedDocument{};
static char documentBytes[WebFrame::maxDocument+1];
static unsigned streamRaw{},streamSent{};
static uint32_t streamWorker{};
static Tab* streamTab{};
static bool streamStarted{},streamFinished{},streamTried{},streamFailed{},streamDelivered{};
static void resetDocumentStream(){
    browser_document_close(&streamedDocument);
    streamRaw=streamSent=streamWorker=0;streamTab=nullptr;
    streamStarted=streamFinished=streamTried=streamFailed=streamDelivered=false;
}
static bool loading(const Tab& t){return owner==&t || (streamStarted&&streamTab==&t&&!streamFinished&&!streamFailed);}
static WebFrame::Workers client;
static char contentURL[2049];
static bool staticRecovery;
static int historyTarget;
static NativeSurface view;
static NativeTextInput input;
static uint64_t win;
static unsigned frame;
static bool dirty,editing,replace,done;
// Same scheduled TSC units as Task Manager. Track only this window and
// its workers, including the PID temporarily owned by a repaint.
struct BrowserCpu {
    ProcessInfo processes[256];
    struct Sample { uint32_t pid; uint64_t cycles; };
    Sample previous[limit+2];
    uint64_t elapsed,next;
    unsigned ui,pages;
    bool valid,enabled,changed;
    bool compositorKnown,accelerated;
    void sample(){
        if(!enabled)return;
        auto now=native_monotonic_ms();
        if(now<next)return;
        next=now+1000;
        // This reports the OS compositor, not the WebCore raster backend.
        GpuInfo gpu{};
        compositorKnown=native_call(228,(uintptr_t)&gpu)==0;
        accelerated=gpu.accelerated;
        ProcessTotals totals{};
        auto n=(int64_t)native_call(218,(uintptr_t)processes,256,(uintptr_t)&totals,0);
        changed=true;
        valid=false;
        if(n<0||n>256){elapsed=0;return;}
        auto self=native_call(39);
        Sample current[limit+2]{};
        unsigned used=0;
        uint64_t uiTime=0,pageTime=0;
        bool found=false;
        for(int i=0;i<n;++i){
            auto& p=processes[i];
            bool include=p.pid==self||(web.pid&&p.pid==web.pid);
            for(int j=0;j<count;++j)
                if(p.pid&&p.pid==order[j]->surface.worker.peer)include=true;
            if(!include)continue;
            found|=p.pid==self;
            current[used++]={p.pid,p.cpu_cycles};
            for(auto old:previous)if(old.pid==p.pid&&old.cycles<=p.cpu_cycles)
                (p.pid==self?uiTime:pageTime)+=p.cpu_cycles-old.cycles;
        }
        if(found&&elapsed&&totals.elapsed_cycles>elapsed){
            auto delta=totals.elapsed_cycles-elapsed;
            ui=uiTime*1000/delta;
            pages=pageTime*1000/delta;
            valid=true;
        }
        elapsed=found?totals.elapsed_cycles:0;
        memcpy(previous,current,sizeof(current));
    }
    void draw(int x,int y,unsigned value){
        char label[24];
        native_number(value/10,label);
        unsigned i=native_length(label);
        label[i++]='.';label[i++]='0'+value%10;label[i++]='%';label[i]=0;
        view.text(x,y,label,ink,0,12);
    }
};
static BrowserCpu cpu;
static int hover=-1;
static int keyboardLink=-1;
static constexpr const char* examples[]={
    "https://example.org/",
    "https://www.w3.org/History/19921103-hypertext/hypertext/WWW/TheProject.html",
    "https://www.rfc-editor.org/rfc/rfc1149.txt",
    "https://en.wikipedia.org/wiki/Linux"
};
int tabWidth(){int w=(view.w-56)/count;return w<190?w:190;}
int visible(){return view.h-top-bottom;}
WebFrame::Viewport viewport(int scroll){
    auto result=WebFrame::Viewport{unsigned(view.w)<WebFrame::width?unsigned(view.w):WebFrame::width,
        unsigned(visible())<WebFrame::height?unsigned(visible()):WebFrame::height,unsigned(scroll),0,0,{}};
    result.profile=cpu.enabled;
#ifdef WYZAR_ASSET_TEST_PORT
    #ifndef WYZAR_BROWSER_BENCHMARK
    result.profile=2; // Compare cached raster output with a full repaint in fixtures.
    #endif
#endif
    return result;
}
void repaintWeb(){
    auto& t=tab();
    auto& s=t.surface;
    if(owner||web.pid||!s.worker.peer)return;
    auto v=viewport(t.current().scroll);
    // Policy-controlled modules also need foreground ticks after the
    // download queue empties. Keep storage and form permissions separate.
    bool runScripts=s.active || (s.policy.text[0] && !s.policy.blockScripts);
    if(s.clickX||s.pointer.released||s.keyCount||((runScripts||s.info.more) && native_monotonic_ms()>=s.nextTick)||v.columns!=s.info.columns||v.rows!=s.info.rows||v.scroll!=s.info.scroll)
        web.repaint(s,v,t.current().url);
}
int maxScroll(){
    if(tab().surface.pixels.data){
        int limit=int(tab().surface.info.total)-int(viewport(0).rows);
        return limit>0?limit:0;
    }
    return 0;
}
void scroll(int64_t y){
    tab().current().scroll=y<0?0:y>maxScroll()?maxScroll():(int)y;
    // The previous surface still shows the old position. Present once
    // when the worker returns the new viewport, even during wheel bursts.
    if(!tab().surface.pixels.data||hover>=0||keyboardLink>=0)dirty=true;
    hover=keyboardLink=-1;
}
void arrange(){
    scroll(tab().current().scroll);
}
void restore(){
    native_copy(address,sizeof(address),owner==&tab()?pending:tab().current().url);
    editing=replace=false;input={};dirty=true;
}
void focus(){
    hover=keyboardLink=-1;
    editing=replace=true;input.cursor.reset(frame);dirty=true;
}
void select(int index){
    if(web.pooledPeer&&web.pooledPeer!=order[index]->surface.worker.peer)web.releaseAssets();
    selected=index;restore();arrange();
    if(!address[0])focus();
}
void cancel(){
    if(streamStarted && !streamDelivered){
        browser_session_cancel();transfer.cancel();browser_page_close();
        if(streamTab){
            if(web.pid==streamWorker)web.close(client);
            if(streamTab->surface.worker.peer==streamWorker)client.retire(streamTab->surface.worker);
            if(web.pooledPeer==streamWorker)web.releaseAssets();
            streamTab->note("Loading stopped.");
        }
    }
    resetDocumentStream();
    if(owner){
        if(web.pid)web.close(client);
        else {browser_session_cancel();transfer.cancel();browser_page_close();}
        owner->note("Loading stopped.");
        owner=nullptr;restore();
    }
}
void closeTab(int i){
    if(count==1){done=true;return;}
    auto* old=order[i];
    if(bufferedTab==old)bufferedTab=nullptr;
    if(web.pooledPeer&&web.pooledPeer==old->surface.worker.peer)web.releaseAssets();
    if(web.refreshing==&old->surface)web.close(client);
    old->surface.clear(client);
    old->surface.session={};
    browser_drop_image(&old->image);
    if(old==owner||old==streamTab)cancel();
    for(int j=i;j<count-1;++j)order[j]=order[j+1];
    order[--count]=old;
    if(i<selected||selected==count)--selected;
    select(selected);
}
void addTab(){
    if(count==limit){tab().note("Close a tab before opening another.",true);dirty=true;return;}
    order[count]->init();++count;select(count-1);
}
void commitURL(Tab& t,const char* target){
    if(historyTarget<0)t.push(target);
    else {
        t.position=historyTarget;
        native_copy(t.current().url,sizeof(t.current().url),target);
    }
    t.surface.clear(client);
    browser_drop_image(&t.image);
}
bool buildPage(const char* url,unsigned size,bool streaming=false){
    staticRecovery=false;
    native_copy(contentURL,sizeof(contentURL),url);
    int first=historyTarget<0?0:owner->history[historyTarget].scroll;
    // A verified idle navigation stream can serve same-origin assets with
    // their anonymous headers. Public-only lanes still reject private reuse.
    // Keep the last pixels for display, but close the old worker
    // before granting the replacement its own page heap.
    documentReady=native_monotonic_ms();
    client.retire(owner->surface.worker);
    if(web.start(url,size,viewport(first),transfer.response)){
        web.load.streaming=streaming;
#ifdef WYZAR_DISABLE_BLUR_MEMO
        web.load.disableBlurMemo=1;
#endif
        web.borrowNavigation(transfer);
        workerReady=native_monotonic_ms();
        web.local=&profile.plain.local;
        if(transfer.response.inertDocument()||profile.blocked(url)){
            web.load.allowActive=0;
            web.load.contentPolicy[0]=0;
            web.policy.blockScripts=true;
        }
        verificationPage=transfer.response.media==native_https::Response::Html&&
            BrowserSearch::verification(url,web.load.rateLimited,page,size);
        if(!streaming&&!transfer.formPost&&!verificationPage&&web.policy.multiple&&!web.policy.blockScripts)
            web.policy.grants.capture(page,size,url,web.policy.text);
        web.load.boundedScripts=web.policy.grants.count!=0;
        if(web.policy.grants.thumbCount){
            // Replace only our additional restriction, retaining all server policies.
            constexpr char extra[]=",img-src data: blob: https://i.ytimg.com/vi/ https://yt3.ggpht.com";
            unsigned n=native_length(web.policy.text);
            if(n<=sizeof(web.load.contentPolicy)-sizeof(extra))
                memcpy(web.load.contentPolicy+n,extra,sizeof(extra));
        }
        char query[2049];
        web.load.search=!verificationPage && !web.load.rateLimited && !followingSearch && !transfer.formPost && !web.policy.blockScripts
            && (web.load.allowActive || web.load.contentPolicy[0]) && BrowserSearch::query(url,query);
        if(!streaming && web.load.contentPolicy[0] && !transfer.formPost){
            bufferedTab=owner;
            bufferedLength=size;
        }
        if(web.load.allowActive&&!web.load.rateLimited){
            if(auto* saved=web.local->find(url,false))web.load.local=*saved;
            if(auto* saved=owner->surface.session.find(url,false))web.load.session=*saved;
        }
        transfer.note("Loading...");
    }
    else {transfer.evict();owner->note("Cannot start page.",true);owner=nullptr;restore();}
    dirty=true;
    return web.pid!=0;
}
// The session continues to own and validate the download. The renderer only
// receives decoded bytes from that same response, never a second request.
void advanceDocumentStream(){
    auto& response=transfer.response;
    if(!streamedDocument.bytes){
        if(streamTried || !owner || !transfer.active() || transfer.formPost ||
            response.state==native_https::Response::Headers || response.redirect ||
            response.status!=200 || response.media!=native_https::Response::Html || !response.received)return;
        // Multi-policy pages may terminate their first worker before a
        // paint. Use the existing bounded, fully verified GET buffer so
        // one script-free retry can use the same bytes without a refetch.
        if(response.content_policy && !response.policyLength)return;
        streamTried=true;
        if(!browser_document_init(&streamedDocument,documentBytes,sizeof(documentBytes),response.gzip))return;
    }
    if(streamFailed || streamFinished)return;
    if(response.received<streamRaw){streamFailed=true;return;}
    unsigned count=unsigned(response.received)-streamRaw;
    if(count){
        int result=browser_document_write(&streamedDocument,page+streamRaw,count,0);
        streamRaw+=count;
        if(result<0){
            streamFailed=true;
            transfer.fail(result==-2?"Expanded response exceeds the 4 MiB page limit.":"Invalid gzip document stream.");
            return;
        }
    }
    if(count && streamTab){streamTab->surface.nextTick=0;streamTab->surface.quietFrames=0;}
    if(!streamStarted && transfer.active() && streamedDocument.size){
        char url[2049];
        if(!native_https::resolve(transfer.url,"",url))return;
        // Set-Cookie belongs to the validated headers, before page scripts.
        transfer.report_headers();
        Tab* navigation=owner;
        if(buildPage(url,streamedDocument.size,true)){
            streamTab=navigation;streamStarted=true;streamWorker=web.pid;
            streamSent=streamedDocument.size;bufferedTab=nullptr;
        }else owner=navigation;
    }
}
unsigned readDocumentStream(uint32_t worker,char* output,unsigned capacity,unsigned* state){
    *state=3;
    if(!streamStarted||worker!=streamWorker||streamFailed)return 0;
    unsigned count=streamedDocument.size-streamSent;
    if(count>capacity)count=capacity;
    if(count)memcpy(output,documentBytes+streamSent,count);
    streamSent+=count;
    *state=streamFinished&&streamSent==streamedDocument.size?2:1;
    if(*state==2)streamDelivered=true;
    return count;
}
void finishDocumentStream(bool ok){
    browser_page_close();
    if(!streamStarted)return;
    if(!ok || transfer.stage!=Download::Complete ||
        browser_document_write(&streamedDocument,nullptr,0,1)!=1){
        streamFailed=true;
        if(web.pid==streamWorker)web.close(client);
        if(streamTab->surface.worker.peer==streamWorker)client.retire(streamTab->surface.worker);
        if(web.pooledPeer==streamWorker)web.releaseAssets();
        streamTab->note(transfer.stage==Download::Error?transfer.message:"Document download was incomplete.",true);
        if(owner==streamTab)owner=nullptr;
        dirty=true;restore();return;
    }
    streamFinished=true;
    streamTab->surface.nextTick=0;streamTab->surface.quietFrames=0;
    web.record(contentURL,0,transfer.response.status,transfer.response.received);
}
static unsigned automaticForms;
void navigate(const char* target,int index=-1,const char* body=nullptr,bool search=false,bool automatic=false);
bool continueSearch(Tab& t){
    auto& frame=t.surface.info;
    // A script can request a new same-query URL without assigning a cookie.
    // Eligibility belongs to this document, never to a later tab or response.
    if(&t!=&tab()||editing||!t.surface.initialSearch||t.surface.rateLimited||!frame.requested[0]||
       !BrowserSearch::sameQuery(t.current().url,frame.requested))return false;
    native_https::Url next;
    if(!next.parse(frame.requested))return false;
    if(frame.searchCookie[0]&&!browser_search_stage(next.target,frame.searchCookie))return false;
    t.surface.initialSearch=false;
    memset(frame.searchCookie,0,sizeof(frame.searchCookie));
    navigate(frame.requested,t.position,nullptr,true);
    return true;
}
bool continuePage(Tab& t){
    auto& surface=t.surface;
    if(&t!=&tab()||editing||surface.policy.blockScripts||(!surface.active&&!surface.policy.text[0])||surface.rateLimited||surface.initialSearch||
       verificationPage||!surface.info.requested[0]||automaticForms>=3)return false;
    native_https::Url from,to;
    if(!from.parse(t.current().url)||!to.parse(surface.info.requested)||from.port!=to.port||
       !native_https::equal(to.host,native_length(to.host),from.host))return false;
    char target[sizeof(surface.info.requested)];
    native_copy(target,sizeof(target),surface.info.requested);
    navigate(target,t.position,nullptr,false,true);
    return true;
}
void receivePage(){
    client.reap();
    if(web.refreshing){
        auto* surface=web.refreshing;
        if(surface==&tab().surface){
            unsigned y=tab().current().scroll;
            web.scrollHint=(y!=web.load.view.scroll||surface->clickX||surface->pointer.released||surface->keyCount)?y+1:0;
        }
        int result=web.pump(web.load.streaming?documentBytes:page,*surface,client);
        if(!result)return;
        if(result<0 && streamStarted && web.pid==streamWorker && !streamFinished){
            browser_session_cancel();transfer.cancel();browser_page_close();streamFailed=true;
        }
        if(surface==&tab().surface){
            if(result==3){
                char url[sizeof(web.message.url)];
                native_copy(url,sizeof(url),web.message.url);
                bool automatic=web.message.kind==WebFrame::AutoFormPost;
                if(automatic&&automaticForms>=3){
                    web.close(client);tab().note("Repeated form navigation stopped. Reload to retry.",true);dirty=true;return;
                }
                web.close(client);
                navigate(url,-1,(web.message.kind==WebFrame::FormPost||automatic)?web.message.body:nullptr,false,automatic);
                memset(web.message.body,0,sizeof(web.message.body));
                return;
            }
            // A stopped or timed-out interactive frame may still have a complete,
            // verified GET in the stream decoder. Reuse only that worker's
            // document, after both HTTP framing and gzip validation. Never
            // replay a navigation, form body or input to the replacement.
            bool restoreStream=result<0 && streamFinished && !streamFailed &&
                streamTab==&tab() && streamWorker==web.pid && surface->streaming &&
                (surface->active || surface->policy.text[0]) && !verificationPage &&
                !transfer.formPost && transfer.stage==Download::Complete &&
                transfer.response.status==200 && transfer.response.media==native_https::Response::Html &&
                streamedDocument.size && streamedDocument.size<=WebFrame::maxDocument;
            bool restoreBuffered=result<0 && bufferedTab==&tab() && surface->policy.text[0];
            if((restoreStream||restoreBuffered) && !surface->policy.blockScripts){
                if(restoreStream){
                    bufferedLength=streamedDocument.size;
                    memcpy(page,documentBytes,bufferedLength);
                    page[bufferedLength]=0;
                    resetDocumentStream();
                }
                bufferedTab=nullptr;
                web.close(client);
                auto& t=tab();
                if(web.start(t.current().url,bufferedLength,viewport(t.current().scroll),transfer.response)){
                    web.policy=surface->policy;
                    web.policy.recover(transfer.response,restoreStream && surface->active);
                    web.load.allowActive=0;web.load.search=0;
                    web.load.contentPolicy[0]=0;
                    owner=&t;
                    historyTarget=t.position;
                    native_copy(contentURL,sizeof(contentURL),t.current().url);
                    staticRecovery=true;
                    transfer.note("Restoring page without scripts...");
                    dirty=true;
                    return;
                }
            }
            if(result>0)native_copy(tab().title,sizeof(tab().title),surface->info.title);
            if(result<0)tab().note(result==-2?"WebCore frame timed out. Reload to retry.":
                "WebCore stopped. Reload to retry.",true);
            else if(unsigned(tab().current().scroll)==web.load.view.scroll)
                tab().current().scroll=surface->info.scroll;
        }
        web.close(client,result>0&&surface==&tab().surface?surface:nullptr);
        if(result==1&&surface==&tab().surface&&(continueSearch(tab())||continuePage(tab())))return;
        if(result!=2)dirty=true;
        return;
    }
    if(web.pid){
        auto& t=*owner;
        int status=web.pump(web.load.streaming?documentBytes:page,t.surface,client);
        if(!status)return;
        if(status<0 && streamStarted && web.pid==streamWorker && !streamFinished){
            browser_session_cancel();transfer.cancel();browser_page_close();streamFailed=true;
        }
        auto initialView=web.load.view;
        web.close(client,status>0?&t.surface:nullptr);
        // A script may stop the worker before it publishes its first frame.
        // Only retry buffered GETs, once, retaining the broker's CSP checks.
        if(status<0 && bufferedTab==&t && !staticRecovery && !web.policy.blockScripts){
            bufferedTab=nullptr;
            if(web.start(contentURL,bufferedLength,initialView,transfer.response)){
                web.policy.blockScripts=true;
                web.load.allowActive=0;
                web.load.contentPolicy[0]=0;
                staticRecovery=true;
                transfer.note("Restoring page without scripts...");
                dirty=true;
                return;
            }
        }
        owner=nullptr;
        if(status<0)t.note(status==-2?"WebCore load timed out.":"WebCore stopped. Reload to retry.",true);
        else {
            if(historyTarget<0)t.push(contentURL);
            else {
                t.position=historyTarget;
                native_copy(t.current().url,sizeof(t.current().url),contentURL);
            }
            browser_drop_image(&t.image);
            t.title[0]=0;
            native_copy(t.title,sizeof(t.title),t.surface.info.title);
            t.current().scroll=t.surface.info.scroll;
            if(web.load.rateLimited||verificationPage){
                const char* reason=verificationPage?"Verification required.":"Too many requests.";
                const char* code=web.load.rateLimited?"HTTP 429  /  ":"";
                char notice[192];
                if(transfer.response.retrySeconds)
                    wyzar_tls_snprintf(notice,sizeof(notice),"%s%s Retry after %u s.",code,reason,transfer.response.retrySeconds);
                else wyzar_tls_snprintf(notice,sizeof(notice),"%s%s Try again later.",code,reason);
                t.note(notice,true);
            }
            else if(staticRecovery)t.note("Page worker stopped. Restored without scripts.");
            else t.note("");
            if(!t.error&&!staticRecovery)
                wyzar_tls_snprintf(t.timing,sizeof(t.timing),"HTTPS %u ms   Worker %u ms   Render %u ms",
                    unsigned(documentReady-navigationStart),unsigned(workerReady-documentReady),
                    unsigned(native_monotonic_ms()-workerReady));
        }
        if(status>0&&(continueSearch(t)||continuePage(t)))return;
        if(&t==&tab()){if(!editing)restore();arrange();}
        dirty=true;
        return;
    }
}
void navigate(const char* target,int index,const char* body,bool search,bool automatic){
    if(automatic)++automaticForms;else automaticForms=0;
    followingSearch=search;
    if(!search)browser_search_clear();
    char url[2049];
    native_copy(url,sizeof(url),target);
    bufferedTab=nullptr;
    web.returnNavigation(url,transfer);
    if(web.refreshing)web.close(client);
    web.releaseAssets();
    cancel();
    Tab& t=tab();
    t.timing[0]=0;
    if(!url[0]){
        if(index>=0)t.position=index;
        else if(t.current().url[0])t.push("");
        t.surface.clear(client);
        browser_drop_image(&t.image);t.title[0]=0;t.note("Ready");select(selected);return;
    }
    historyTarget=index;
    native_copy(pending,sizeof(pending),url);
    navigationStart=native_monotonic_ms();
    t.note("Loading...");owner=&t;restore();hover=keyboardLink=-1;
    native_https::Url check;
    transfer.note("Connecting...");
    transfer.identityOnly=false;
    transfer.formPost=body!=nullptr;
    if(!check.parse(pending)||!browser_session_form(pending,body)){
        t.note("Enter an HTTPS URL with an IPv4 address or ASCII hostname.",true);
        owner=nullptr;focus();
    }
}
void submit(){
    if(!address[0])return;
    // Only an explicit search sends text to the search provider.
    if(address[0]=='?'&&address[1]){
        char query[2049]="https://www.google.com/search?q=";
        unsigned n=native_length(query);
        constexpr char hex[]="0123456789ABCDEF";
        for(unsigned i=1;address[i];++i){
            unsigned char c=address[i];
            bool plain=(c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_';
            if(n+(plain?1:3)>=sizeof(query)){tab().note("Search too long.",true);dirty=true;return;}
            if(plain)query[n++]=c;
            else {query[n++]='%';query[n++]=hex[c>>4];query[n++]=hex[c&15];}
        }
        query[n]=0;
        navigate(query);
        return;
    }
    for(unsigned i=0;address[i]&&address[i]!='/'&&address[i]!='?';++i){
        if(address[i]==':'&&(address[i+1]<'0'||address[i+1]>'9')){navigate(address);return;}
    }
    char url[2049];
    if(native_length(address)>2040){tab().note("Address too long.",true);dirty=true;return;}
    native_copy(url,sizeof(url),"https://");native_copy(url+8,sizeof(url)-8,address);navigate(url);
}
// Expand backwards in the download buffer. Plain text is always inert,
// even when it looks like markup or a numeric HTML character reference.
bool wrapText(unsigned& size){
    constexpr char prefix[]="<meta charset=utf-8><pre style='white-space:pre-wrap;overflow-wrap:anywhere'>";
    unsigned end=sizeof(prefix)-1+size;
    for(unsigned i=0;i<size;++i)end+=page[i]=='&'?4:page[i]=='<'?3:0;
    if(end>WebFrame::maxDocument)return false;
    unsigned out=end;
    while(size){
        char c=page[--size];
        if(c=='&'){out-=5;memcpy(page+out,"&amp;",5);}
        else if(c=='<'){out-=4;memcpy(page+out,"&lt;",4);}
        else page[--out]=c;
    }
    memcpy(page,prefix,sizeof(prefix)-1);
    size=end;
    return true;
}
bool decodePage(Tab& t,const char* finalUrl,unsigned& size){
    auto reason=browser_gzip_decode(page,&size,sizeof(page),web.compressed);
    if(reason==BROWSER_GZIP_OK)return true;
    if(reason==BROWSER_GZIP_LIMIT){
        t.note("Expanded response exceeds the 4 MiB page limit.",true);
    }else if(transfer.response.status==200&&!transfer.formPost&&!transfer.identityOnly){
        // The first response is complete. Never reuse its socket or retry
        // a POST. Request the final verified URL without content encoding.
        transfer.identityOnly=true;
        transfer.evict();
        native_copy(pending,sizeof(pending),finalUrl);
        if(browser_session_begin(pending)){
            owner=&t;
            transfer.note("Retrying without compression...");
        }else t.note("Could not retry the compressed page.",true);
    }else t.note(reason==BROWSER_GZIP_MEMORY?"Not enough memory to decode gzip.":"Invalid gzip data or checksum.",true);
    return false;
}
void finish(){
    if(streamStarted){finishDocumentStream(transfer.stage==Download::Complete);return;}
    browser_document_close(&streamedDocument);
    browser_page_close();
    if(!owner)return;
    Tab& t=*owner;owner=nullptr;
    char finalUrl[2049];
    unsigned size=(unsigned)transfer.response.received;
    web.record(pending,0,transfer.response.status,size);
    if(transfer.stage!=Download::Complete){
        if(transfer.response.status>=400&&transfer.response.status<600){
            char detail[192];
            wyzar_tls_snprintf(detail,sizeof(detail),"HTTP %u from %s",transfer.response.status,transfer.url.host);
            t.note(detail,true);
        }else t.note(transfer.message,true);
    }
    else if(!native_https::resolve(transfer.url,"",finalUrl))t.note("The final address is too long.",true);
    else if(transfer.response.gzip&&!decodePage(t,finalUrl,size)){
        if(owner){dirty=true;return;}
    }
    else if(transfer.response.inertDocument()&&!wrapText(size))
        t.note("Text exceeds the WebKit document limit.",true);
    else {
        if(!transfer.response.image()){
            owner=&t;
            buildPage(finalUrl,size);
            return;
        }
        commitURL(t,finalUrl);
        if(transfer.response.image()){
            t.title[0]=0;
            using Response=native_https::Response;
            auto media=transfer.response.media;
            auto decode=media==Response::Png?browser_png:media==Response::Jpeg?browser_jpeg:browser_webp;
            if(decode(&t.image,page,size))
                t.note(media==Response::Png?"HTTPS  /  PNG image":media==Response::Jpeg?"HTTPS  /  JPEG image":"HTTPS  /  WebP image");
            else t.note("Cannot display this image. Limit is one megapixel. Animation is unsupported.",true);
        }
    }
    if(&t==&tab()){
        if(!editing){
            if(t.error&&transfer.stage!=Download::Complete)focus();
            else restore();
        }
        arrange();
    }
    dirty=true;
}
void history(int offset){
    int index=tab().position+offset;
    if(index>=0&&index<=tab().last)navigate(tab().history[index].url,index);
}
void reload(){if(loading(tab()))cancel();else if(tab().current().url[0])history(0);}
bool linkUrl(int id,char (&out)[2049]){
    if(tab().surface.pixels.data){
        auto& info=tab().surface.info;
        if(id<1||unsigned(id)>info.count)return false;
        const char* href=info.links[id-1].href;
        native_https::Url check;
        if(!check.parse(href))return false;
        native_copy(out,sizeof(out),href);
        return true;
    }
    return false;
}
int cardY(){return top+visible()/2-48;}
int pointed(int x,int y){
    if(owner==&tab()||y<top||y>=view.h-bottom)return -1;
    if(!tab().current().url[0]){
        for(int i=0;i<4;++i)if(tool_hit(x,y,view.w/2-220,cardY()+i*48,440,42))return i+1;
        return -1;
    }
    if(tab().surface.pixels.data)return tab().surface.hit(x,y-top);
    return -1;
}
void activate(int id,bool newTab=false){
    if(id<=0)return;
    char url[2049];
    if(!tab().current().url[0])native_copy(url,sizeof(url),examples[id-1]);
    else if(!linkUrl(id,url)){tab().note("Only HTTPS links are available.",true);return;}
    if(newTab){
        addTab();
        if(tab().error)return;
    }
    navigate(url);
}
void nextLink(bool reverse){
    if(owner==&tab())return;
    int previous=keyboardLink;
    restore();
    if(!tab().current().url[0]){
        int id=previous<0?(reverse?4:1):previous+(reverse?-1:1);
        if(id<1||id>4)focus();else hover=keyboardLink=id;
        return;
    }
    if(tab().surface.pixels.data){
        const auto& info=tab().surface.info;
        int id=previous<0?(reverse?info.count:1):previous+(reverse?-1:1);
        if(id<1||unsigned(id)>info.count)focus();
        else {hover=keyboardLink=id;dirty=true;}
        return;
    }
    focus();
}
void cross(int x,int y,uint32_t color){
    view.line(x-4,y-4,x+4,y+4,color);view.line(x+4,y-4,x-4,y+4,color);
}
void arrow(int x,int y,int dir,uint32_t color){
    view.line(x-dir*7,y,x+dir*7,y,color);
    view.line(x+dir*7,y,x+dir,y-6,color);
    view.line(x+dir*7,y,x+dir,y+6,color);
}
void startPage(){
    int x=view.w/2-220,y=cardY();
    view.text(x,y-86,"Browse the web",bodyInk,0,32);
    view.text(x,y-37,"Enter an HTTPS address or type ? to search Google.",0xff726884,0,16);
    const char* titles[]={"Example Domain","The first website","RFC 1149","Wikipedia"};
    const char* hosts[]={"example.org","w3.org","rfc-editor.org","wikipedia.org"};
    for(int i=0;i<4;++i,y+=48){
        view.rounded(x,y,440,42,9,hover==i+1?0xffe3dafa:0xffefecf6);
        view.text(x+16,y+11,titles[i],blue,0,16);
        view.text(x+397-ui_text_width(ui_font_for_pixels(14),hosts[i]),y+12,hosts[i],0xff716887);
        arrow(x+417,y+21,1,blue);
    }
}
void scrollbar(){
    if(maxScroll()){
        int track=visible()-8,thumb=track*visible()/(maxScroll()+visible());
        if(thumb<24)thumb=24;
        view.rounded(view.w-10,top+4+(int)((int64_t)(track-thumb)*tab().current().scroll/maxScroll()),6,thumb,3,0xffc2bbd2);
    }
}
void content(){
    auto& surface=tab().surface;
    if(surface.pixels.data){
        unsigned cols=unsigned(view.w)<surface.info.columns?view.w:surface.info.columns;
        for(int y=0;y<visible()&&unsigned(y)<surface.info.rows;++y)
            memcpy(view.pixels+(top+y)*view.w,surface.pixels.data+y*surface.info.columns,cols*4);
        scrollbar();
        return;
    }
    const auto& image=tab().image;
    if(image.pixels){
        int w=image.width,h=image.height;
        if(w>view.w-32){h=h*(view.w-32)/w;w=view.w-32;}
        if(h>visible()-32){w=w*(visible()-32)/h;h=visible()-32;}
        if(w<1)w=1;
        if(h<1)h=1;
        int x0=(view.w-w)/2,y0=top+(visible()-h)/2;
        if(browser_scale(view.pixels+y0*view.w+x0,view.w,w,h,&image))return;
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            uint32_t p=image.pixels[(y*image.height/h)*image.width+x*image.width/w];
            view.pixels[(y0+y)*view.w+x0+x]=ui_font_blend(paper,p|0xff000000,p>>24);
        }
        return;
    }
}
static int chrome_focus=-1;
void renderToolbar(){
    Tab& t=tab();
    view.rect(0,0,view.w,36,field);
    int tw=tabWidth();
    for(int i=0;i<count;++i){
        int x=8+i*tw;
        if(i==selected){
            view.rounded(x,5,tw-3,42,8,toolbar);
            view.rect(x+12,5,tw-27,2,accent);
        }
        Tab& a=*order[i];
        const char* title=owner==&a?"Loading...":a.title[0]?a.title:a.current().url[0]?a.current().url+8:"New tab";
        char caption[128];unsigned n=0;int width=0;
        const auto* font=ui_font_for_pixels(12);
        while(title[n]&&n<sizeof(caption)-4&&width+ui_font_glyph(font,title[n])->advance<=tw-57){
            width+=ui_font_glyph(font,title[n])->advance;caption[n]=title[n];++n;
        }
        if(title[n])for(int k=0;k<3;++k)caption[n++]='.';
        caption[n]=0;
        view.text(x+12,13,caption,i==selected?ink:muted,x+tw-33,12);
        cross(x+tw-18,20,muted);
    }
    int plus=tw*count+27;
    if(count<limit){view.rect(plus-6,20,13,1,ink);view.rect(plus,14,1,13,ink);}
    view.rect(0,36,view.w,48,toolbar);
    arrow(23,60,-1,t.position?ink:0xff706980);
    arrow(57,60,1,t.position<t.last?ink:0xff706980);
    if(loading(t))cross(91,60,ink);
    else{
        view.rounded(84,53,15,15,7,ink);view.rounded(86,55,11,11,5,toolbar);
        view.rect(95,53,6,8,toolbar);view.line(97,52,97,57,ink);view.line(97,57,92,57,ink);
    }
    view.rounded(112,43,view.w-126,34,10,editing?accent:0xff49405b);
    view.rounded(113,44,view.w-128,32,9,field);
    input.draw(view,126,52,view.w-56,address,editing&&replace,14,ink,field);
    if(!address[0]&&!editing)view.text(126,52,"Enter an HTTPS address",muted);
    arrow(view.w-34,60,1,accent);
    if(chrome_focus>=0){
        if(chrome_focus==0)native_focus_ring(view,112,43,view.w-126,34);
        else if(chrome_focus<=3)native_focus_ring(view,6+34*(chrome_focus-1),43,33,34);
        else native_focus_ring(view,8+selected*tw,5,tw-3,30);
    }
}
#include "panels.h"
void drawCpu(){
    int right=view.w-207;
    cpu.changed=false;
    if(view.w>=800 && (tab().surface.worker.peer||web.refreshing==&tab().surface) && !owner){
        const auto& s=tab().surface;
        bool scripts=s.active||(s.policy.text[0]&&!s.policy.blockScripts);
        view.text(right-173,view.h-21,scripts?"JS on":"JS off",muted,right-115,12);
    }
    if(cpu.compositorKnown && view.w>=700)
        view.text(right-112,view.h-21,cpu.accelerated?"Desktop GPU":"Desktop CPU",muted,right,12);
    if(cpu.enabled){
        if(cpu.valid){
            view.text(right+5,view.h-21,"UI",muted,0,12);
            cpu.draw(right+26,view.h-21,cpu.ui);
            view.text(right+87,view.h-21,"Pages",muted,0,12);
            cpu.draw(right+131,view.h-21,cpu.pages);
        }else view.text(right+10,view.h-21,"Sampling CPU...",muted,0,12);
    }
}
// The compositor owns submission. The UI never receives a GPU address.
// With a pending texture the native canvas contains only the chrome and
// scrollbar. Never publish a partial CPU update against that stale canvas.
static bool textureCanvas,texturePending,textureFailed;
static uint64_t textureCount,textureDeadline;
void checkTexture(){
    if(!texturePending)return;
    auto count=(int64_t)native_call(235,win,0,1);
    if(count>=0&&uint64_t(count)>textureCount){texturePending=false;return;}
    if(count<0||native_monotonic_ms()>=textureDeadline){
        textureFailed=true;
        texturePending=false;
        dirty=true;
    }
}
void render(){
    Tab& t=tab();
    BgraPresent layer{(uintptr_t)t.surface.pixels.data,t.surface.info.columns,
        t.surface.info.rows,unsigned(top),unsigned(view.h),maxScroll()?12u:0u,0};
    bool texture=panel==Closed&&!profile.prompt&&owner!=&t&&t.current().url[0]
        && !textureFailed&&!texturePending&&layer.valid()&&layer.width==unsigned(view.w)
        && layer.height==unsigned(visible())&&native_call(235,win,0,2)==1;
    // The worker supplies an opaque viewport. Only clear exposed bands
    // when a resize leaves the previous surface smaller than the window.
    if(panel==Closed&&t.surface.pixels.data){
        int w=t.surface.info.columns,h=t.surface.info.rows;
        if(w<view.w)view.rect(w,top,view.w-w,visible(),paper);
        if(h<visible())view.rect(0,top+h,view.w,visible()-h,paper);
    }else view.rect(0,0,view.w,view.h,paper);
    if(panel!=Closed)drawPanel();
    else if(owner==&t){
        if(t.surface.pixels.data || t.image.pixels)content();
    }
    else if(texture){
        if(layer.right){
            for(unsigned y=0;y<layer.height;++y){
                unsigned start=(y+1)*layer.width-layer.right;
                memcpy(view.pixels+top*view.w+start,t.surface.pixels.data+start,layer.right*4);
            }
            scrollbar();
        }
    }else if(t.current().url[0])content();else startPage();
    renderToolbar();
    auto progress=t.surface.info.progress;
    if(owner==&t){
        unsigned percent=web.pid?80:transfer.response.content_length?
            15+unsigned(transfer.response.received*50ull/transfer.response.content_length):15;
        if(percent>80)percent=80;
        view.rect(0,top-2,view.w*percent/100,2,accent);
    }else if(t.surface.pixels.data&&progress&&progress<100&&!t.error)
        view.rect(0,top-2,view.w*progress/100,2,accent);
    view.rect(0,view.h-bottom,view.w,bottom,toolbar);
    char url[2049];
    const char* status=t.error?t.status:loading(t)?"Loading...":t.status;
    if(cpu.enabled&&!owner&&!t.error&&t.timing[0])status=t.timing;
    if(!owner&&!t.error&&t.surface.info.requested[0])
        status=editing?"Review the address. Enter opens it, Esc cancels.":"Page requested navigation. Ctrl+Shift+L to review.";
    if(panel==Closed&&hover>0&&!t.error)status=!t.current().url[0]?examples[hover-1]:linkUrl(hover,url)?url:"Unsupported link";
    int right=view.w-(cpu.enabled?(view.w>=800?380:view.w>=700?319:207):158);
    view.text(14,view.h-21,status,t.error?0xffffbfa8:muted,right,12);
    if(cpu.enabled)drawCpu();
    else view.text(view.w-148,view.h-21,"Ctrl+L   URL    Ctrl+T   Tab",muted,0,12);
    if(profile.prompt){
        view.rect(0,top,view.w,visible(),toolbar);
        view.centered_text(0,top+30,view.w,40,"Open or create encrypted profile",ink,18);
        view.centered_text(0,top+80,view.w,32,"Enter a random 32-digit hex key. Enter to confirm, Esc to cancel.",muted,14);
        char mask[33]{};
        for(unsigned i=0;i<profile.digits;++i)mask[i]='*';
        view.centered_text(0,top+125,view.w,32,mask,accent,18);
    }
    if(texture){
        textureCount=native_call(235,win,0,1);
        if(textureCount!=UINT64_MAX&&native_call(235,win,(uintptr_t)&layer,sizeof(layer))==0){
            texturePending=textureCanvas=true;
            textureDeadline=native_monotonic_ms()+500;
            dirty=false;
            browser_display_present();
            return;
        }
        content();
    }
    texturePending=textureCanvas=false;
    dirty=(int64_t)native_call(222,win,0)<0;
    if(!dirty)browser_display_present();
}
void event(const NativeEvent& e){
    if(e.type==7){done=true;return;}
    if(e.type==2 && e.key==1){
        auto& p=tab().surface.pointer;
        if(p.held){
            p.held=false;
            p.released=true;
            p.x=e.x;
            p.y=e.y-top;
        }
        return;
    }
    if(e.type==8){if(native_accept_resize(win,view)){browser_display_resize(view.w,view.h);arrange();}return;}
    if(profile.prompt){
        if(e.type!=5)return;
        dirty=true;
        if(e.key==27)profile.reset();
        else if(e.key==10||e.key==13){
            if(profile.open())tab().note("Profile unlocked. Ctrl+Shift+P saves changes.");
            else {profile.reset();tab().note("Cannot open profile. Check key, clock and storage.",true);}
        }else if(!(e.mods&5))profile.type(e.key);
        return;
    }
    if(e.type==1)chrome_focus=-1;
    if(panelEvent(e))return;
    if(e.type==5&&!(e.mods&5)){
        unsigned k=e.key;
        if(k==0x203f){
            if(chrome_focus<0){chrome_focus=0;focus();}
            else {chrome_focus=-1;restore();}
            return;
        }
        if(chrome_focus>=0){
            if(k==27){chrome_focus=-1;restore();return;}
            if(k==9){
                chrome_focus=(chrome_focus+((e.mods&2)?4:1))%5;
                if(!chrome_focus)focus();else{editing=false;dirty=true;}
                return;
            }
            if(chrome_focus==4&&(k==0x1043||k==0x1044)){
                select((selected+(k==0x1043?1:count-1))%count);editing=false;dirty=true;return;
            }
            if(chrome_focus&&(k==10||k==13||k==' ')){
                int target=chrome_focus;chrome_focus=-1;restore();
                if(target<3)history(target==1?-1:1);
                else if(target==3)reload();
                return;
            }
            if(chrome_focus)return;
            if(k==10||k==13)chrome_focus=-1;
        }
    }else if(e.type==5)chrome_focus=-1;
    if(e.type==5&&(e.mods&7)==3&&(e.key=='l'||e.key=='L')){
        if(!owner&&panel==Closed&&tab().surface.info.requested[0]){
            native_copy(address,sizeof(address),tab().surface.info.requested);
            focus();
        }
        return;
    }
    if(e.type==5&&(e.mods&7)==3&&(e.key=='c'||e.key=='C')){
        cpu.enabled=!cpu.enabled;cpu.valid=false;cpu.elapsed=cpu.next=0;
        dirty=true;return;
    }
    if(e.type==5&&(e.mods&7)==3&&(e.key=='p'||e.key=='P')){
        dirty=true;
        if(owner||web.pid){tab().note("Wait for the page to finish loading.");return;}
        transfer.evict();
        if(profile.unlocked){
            bool ok=profile.save();
            tab().note(ok?"Profile saved.":"Could not save profile.",!ok);
        }else if(count==1&&!tab().current().url[0]&&!saved)profile.prompt=true;
        else tab().note("Open your profile in a fresh browser window.");
        return;
    }
    if(e.type==5&&(e.mods&7)==3&&(e.key=='k'||e.key=='K')&&!owner&&tab().current().url[0]){
        profile.blocked(tab().current().url,true);
        reload();
        return;
    }
    if(e.type==3){int id=pointed(e.x,e.y);if(id!=hover){keyboardLink=-1;hover=id;dirty=true;}return;}
    if(e.type==4){scroll(tab().current().scroll-(int64_t)e.delta*66);return;}
    if(e.type==5){
        dirty=true;
        unsigned k=e.key;
        if(e.mods&1){
            if(k=='l'||k=='L'){focus();return;}
            if(k=='t'||k=='T'){addTab();return;}
            if(k=='w'||k=='W'){closeTab(selected);return;}
            if(k=='r'||k=='R'){reload();return;}
            if(k==9){select((selected+((e.mods&2)?count-1:1))%count);return;}
        }
        if((e.mods&4)&&(k==0x1044||k==0x1043)){history(k==0x1044?-1:1);return;}
        if(k==9){nextLink(e.mods&2);return;}
        if(k==27){if(loading(tab()))cancel();restore();hover=keyboardLink=-1;return;}
        if(!editing&&keyboardLink>0&&(k==10||k==13)){activate(keyboardLink,e.mods&1);return;}
        auto& s=tab().surface;
        if(!editing&&!owner&&!(e.mods&4)&&(s.worker.peer||web.refreshing==&s)&&
           (s.info.textFocus||s.clickX||(web.refreshing==&s&&web.load.view.clickX))){
            if(e.mods&1){
                if(k=='a'||k=='A')s.enqueue(3);
                else if(k=='v'||k=='V'){
                    char text[65];
                    auto n=native_clipboard_get(text,sizeof(text));
                    if(n<=0||n>int(sizeof(s.keys)-s.keyCount))return;
                    for(int i=0;i<n;++i)if(text[i]<32||text[i]>126)return;
                    for(int i=0;i<n;++i)s.enqueue(text[i]);
                }
                return;
            }
            if(k==0x1044||k==0x1043)s.enqueue(k==0x1044?1:2);
            else if((k>=32&&k<=126)||k==8||k==10||k==13)s.enqueue(k==10?13:k);
            else if(k==WIN_KEY_PAGE_DOWN||k==WIN_KEY_PAGE_UP)scroll(tab().current().scroll+(k==WIN_KEY_PAGE_DOWN?1:-1)*(visible()-40));
            return;
        }
        if(editing){
            if(k==10||k==13)submit();
            else if((e.mods&1)&&(k=='v'||k=='V')){
                char s[2049];auto n=native_clipboard_get(s,sizeof(s));
                if(n<=0||n>2048)return;
                for(int i=0;i<n;++i)if(s[i]<32||s[i]>126)return;
                input.insert(address,sizeof(address),s,n,replace,frame);
            }else input.key(address,sizeof(address),k,replace,frame,e.mods);
        }else if(k==0x1041)scroll(tab().current().scroll-44);
        else if(k==0x1042)scroll(tab().current().scroll+44);
        else if(k==' '||k==WIN_KEY_PAGE_DOWN)scroll(tab().current().scroll+visible()-40);
        else if(k==WIN_KEY_PAGE_UP)scroll(tab().current().scroll-visible()+40);
        else if(k==0x1100)scroll(0);
        else if(k==0x1101)scroll(maxScroll());
        else if(k==8)history(-1);
        return;
    }
    if(e.type!=1||e.key!=1)return;
    keyboardLink=-1;
    dirty=true;
    int x=e.x,y=e.y;
    if(y<36){
        if(x<8)return;
        int tw=tabWidth(),i=(x-8)/tw;
        if(i<count){
            if((x-8)%tw>=tw-31)closeTab(i);else select(i);
        }else if(x<tw*count+48)addTab();
        return;
    }
    if(y<top&&x>=112){
        if(x>=view.w-54){submit();return;}
        input.click(address,replace,x-126,14,frame,editing,e.mods);editing=true;return;
    }
    if(editing)restore();
    if(y<top){
        if(x<40)history(-1);else if(x<74)history(1);else reload();
    }else if(x>=view.w-14&&y<view.h-bottom)scroll((int64_t)(y-top)*maxScroll()/visible());
    else if(auto& s=tab().surface; !owner && s.pixels.data && pointed(x,y)<1 &&
            x>=0 && unsigned(x)<s.info.columns && unsigned(y-top)<s.info.rows){
        if(!s.worker.peer&&web.refreshing!=&s)return;
        if(s.pointer.released)return;
        s.pointer.held=true;
        s.clickX=x+1;
        s.clickY=y-top+1;
    }
    else activate(pointed(x,y),e.mods&1);
}
}
#ifdef WYZAR_WEBCORE_DOCUMENT
// Static, local-only document mode for the disposable WebCore ISO. Draw
// the same tab strip and address bar as the desktop browser.
extern "C" unsigned wyzar_present_document(const uint32_t* pixels, int width, int height){
    int h=height+top+bottom;
    win=native_call(200,(uint64_t)"Browser",96,50,width,h);
    if(!win||win==UINT64_MAX)return 0x241;
    view={(uint32_t*)native_call(203,win),width,h};
    if(!view.pixels||view.pixels==(uint32_t*)-1)return 0x242;
    order[0]=&tabs[0];count=1;
    native_copy(tab().title,sizeof(tab().title),"Tideline");
    native_copy(address,sizeof(address),"about:tideline");
    memcpy(view.pixels+top*width,pixels,width*height*sizeof(uint32_t));
    renderToolbar();
    view.rect(0,h-bottom,width,bottom,toolbar);
    view.text(14,h-21,"WebCore   /   Offline document",muted,0,12);
    if((int64_t)native_call(222,win,0)<0)return 0x243;
    return 0;
}
extern "C" void wyzar_document_window_loop(){
    // This worker owns WebCore's main-thread timer for the process lifetime.
    for(;;){
        NativeEvent e{};
        while(native_call(205,win,(uint64_t)&e)){
            if(e.type==7){
                native_call(202,win);
                native_call(60,0);
                return;
            }
        }
        native_call(35,30);
    }
}
#else
extern "C" void _start(){
    browser_runtime_init();
#ifdef WYZAR_ASSET_TEST_PORT
    if(unsigned failure=profileProbe()){
        native_call(60,100+failure);
        for(;;){}
    }
#endif
    transfer.reader_formats=true;
    transfer.transport=&browser_network;
    transfer.page_write=browser_page_write;
    web.readDocument=readDocumentStream;
    browser_session_init({
        [](int first,BrowserReply* reply){
            auto before=transfer.stage;
            if(first){
                if(!transfer.begin_page(pending,page,sizeof(page),nullptr,0))return -1;
            }else{
                // Drain buffered TLS records without sleeping between 4 KiB
                // fragments. Yield after a bounded burst or any blocked read.
                for(unsigned i=0;i<16&&transfer.active();++i){
                    auto received=transfer.response.received;
                    transfer.step();
                    if(transfer.response.received<=received)break;
                }
            }
            if(before!=transfer.stage)dirty=true;
            advanceDocumentStream();
            if(transfer.active())return 0;
            if(transfer.stage!=Download::Complete||
               !native_https::resolve(transfer.url,"",reply->url))return -1;
            reply->headers=transfer.response.header;
            reply->header_size=transfer.response.header_used;
            reply->bytes=page;
            reply->size=transfer.response.received;
            return 1;
        },
        []{transfer.cancel();browser_page_close();},
        [](int ok,const void* data,size_t size){
            if(!ok||size!=transfer.response.received||size>=sizeof(page)){
                if(transfer.stage!=Download::Error)transfer.fail("Session did not complete.");
            }else if(size&&data!=page)memcpy(page,data,size);
            finish();
        }
    });
    win=native_call(200,(uint64_t)"Browser",65,50,900,604);
    if(!win||win==UINT64_MAX){native_call(60,1);for(;;){}}
    view={(uint32_t*)native_call(203,win),900,604};
    if(!view.pixels||view.pixels==(uint32_t*)-1){native_call(60,1);for(;;){}}
    native_enable_resize(win,540,410,view);
    browser_display_init(view.w,view.h,[](unsigned type,int x,int y,unsigned key,unsigned mods,int delta){
        event({type,x,y,key,mods,delta});
    });
    for(int i=0;i<limit;++i)order[i]=&tabs[i];
    addTab();
    // Launch documents can come from any application. Validate an HTTPS
    // address and require a keystroke before making a network request.
    char launch[256]{};
    if((int64_t)native_call(215,(uintptr_t)launch,sizeof(launch))>0){
        native_https::Url parsed;
        if(parsed.parse(launch)){
            native_copy(address,sizeof(address),launch);
            focus();
            tab().note("Review the address and press Enter to open it.");
        }else tab().note("Browser accepts HTTPS links only.",true);
    }
    while(!done){
        NativeEvent e{};
        for(int i=0;i<64&&!done&&native_call(205,win,(uint64_t)&e);++i)
            browser_display_input(e.type,e.x,e.y,e.key,e.mods,e.delta);
        if(done)break;
        browser_session_tick();
        web.expireAssets();
        if(transfer.pooled.stream)transfer.expire(native_monotonic_ms());
        repaintWeb();
        receivePage();
        // Follow delayed requests at the top without moving a scrolled list.
        if(panel==Performance&&performanceSeen!=web.performanceSerial)dirty=true;
        if(panel==ConsolePanel&&!offset&&consoleSeen!=web.consoleSerial)dirty=true;
        if(panel==Network&&!offset&&(logCursor!=web.cursor||logCount!=web.entries)){
            refreshRequests();
            dirty=true;
        }
        cpu.sample();
        checkTexture();
        if(textureCanvas&&cpu.enabled&&cpu.changed)dirty=true;
        if(input.cursor.animate(view,win,frame,editing,dirty))dirty=true;
        if(dirty)render();
        else if(cpu.enabled&&cpu.changed){
            // The status sample does not invalidate the document or toolbar.
            int counters=view.w>=800?380:view.w>=700?319:207;
            view.rect(view.w-counters,view.h-bottom,counters,bottom,toolbar);
            drawCpu();
            // Damage alone would leave the compositor's immutable copy stale.
            uint64_t damage=(uint64_t(view.h-bottom)<<32)|bottom;
            if((int64_t)native_call(222,win,damage)<0)dirty=true;
            else browser_display_present();
        }
        bool fetching=web.pid&&web.stage==WebFrame::Client::Fetch;
        // Preserve caret timing and responsive input during transfers.
        ++frame;
        bool exchanging=web.pid&&(web.stage==WebFrame::Client::Html||web.stage==WebFrame::Client::Start||
            web.stage==WebFrame::Client::Metadata||web.stage==WebFrame::Client::Pixels||web.stage==WebFrame::Client::Body||
            web.stage==WebFrame::Client::Upload||web.stage==WebFrame::Client::AudioBody);
        unsigned wait=exchanging?1:fetching?4:owner?2:web.pid?4:editing?16:32;
        auto& surface=tab().surface;
        if(!owner&&!web.pid&&surface.worker.peer){
            // A wheel burst may have advanced beyond the just-received
            // frame. Start the next turn without an idle sleep in between.
            if(surface.info.scroll!=unsigned(tab().current().scroll)||surface.clickX||surface.pointer.released||surface.keyCount)
                wait=1;
            else if(surface.nextTick){
                auto now=native_monotonic_ms();
                if(surface.nextTick>now&&surface.nextTick-now<wait)wait=surface.nextTick-now;
            }
        }
        native_call(35,wait);
    }
    web.close(client);
    for(int i=0;i<count;++i)order[i]->surface.clear(client);
    browser_display_close();
    transfer.cleanup();
    transfer.evict();
    if(profile.unlocked)profile.save();
    profile.reset();
    browser_session_shutdown();
    resetDocumentStream();
    browser_page_close();
    secure_shutdown();
    browser_runtime_shutdown();
    native_call(202,win);native_call(60,0);for(;;){}
}
#endif
