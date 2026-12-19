#include "user/native_tools.h"
#include "src/gui/window_input.h"
#include "user/native_platform.h"
#include "user/tls/download.h"
#include "content_client.h"
#include "example.h"
#include "engine.h"
#include "media.h"
#include "network.h"
#include "display.h"
#include "raster.h"

#ifdef WYZAR_WEBCORE_BROWSER
#include "webcore/PageClient.h"
#include "webcore/Profile.h"
static WebFrame::Profile profile;
#ifdef WYZAR_ASSET_TEST_PORT
#include "tests/browser_profile.h"
#endif
#endif
namespace {
using native_https::Download;
constexpr int top=84,bottom=26,limit=5,historyLimit=16;
constexpr uint32_t ink=0xffefedf9,muted=0xffb9b3cf,accent=0xffb69afc,
    toolbar=0xff282437,field=0xff181622,paper=PAINT_PAPER,bodyInk=0xff302c40,blue=0xff5341b1;
struct Entry {char url[2049];int scroll;};
struct Tab {
#ifdef WYZAR_WEBCORE_BROWSER
    WebFrame::Surface surface;
#endif
    Entry history[historyLimit];
    int position,last;
    reader::Document doc;
    reader::Session live;
    BrowserImage image;
    char status[192];
    bool error;
    // Keep only a response that can be run on explicit request. No refetch.
    char source[512*1024];
    unsigned sourceLength;
    void discardSource(){
        for(unsigned i=0;i<sourceLength;++i)source[i]=0;
        sourceLength=0;
    }
    Entry& current(){return history[position];}
    void note(const char* text,bool bad=false){native_copy(status,sizeof(status),text);error=bad;}
    void init(){position=last=0;history[0]={};doc.clear();note("Ready");}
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
#ifdef WYZAR_WEBCORE_BROWSER
static char page[WebFrame::maxDocument+1];
#else
static char page[512*1024+1];
#endif
static char address[2049],pending[2049];
#ifdef WYZAR_WEBCORE_BROWSER
static constinit WebFrame::Client web{};
// Only the last document still owns the bytes in page[]. Invalidate the
// association before another navigation can reuse that buffer.
static Tab* bufferedTab;
static unsigned bufferedLength;
#endif
static Tab* owner;
static reader::Client client,events;
static Tab* updating;
void stopEvents(Tab& t){
    if(updating==&t){events.close();updating=nullptr;}
    client.retire(t.live);
}
static char contentURL[2049];
static bool staticRecovery;
static bool typography;
static int historyTarget;
static reader::Layout layout;
static NativeSurface view;
static NativeTextInput input;
static uint64_t win;
static unsigned frame;
static bool dirty,editing,replace,done;
static int hover=-1;
static int keyboardLink=-1;
static constexpr const char* examples[]={
    "https://example.org/",
    "https://www.w3.org/History/19921103-hypertext/hypertext/WWW/TheProject.html",
    "https://www.rfc-editor.org/rfc/rfc1149.txt",
    "about:lab"
};
int tabWidth(){int w=(view.w-56)/count;return w<190?w:190;}
int col(){return view.w>800?720:view.w-80;}
int left(){return (view.w-col())/2;}
int visible(){return view.h-top-bottom;}
#ifdef WYZAR_WEBCORE_BROWSER
WebFrame::Viewport viewport(int scroll){
    return {unsigned(view.w)<WebFrame::width?unsigned(view.w):WebFrame::width,
        unsigned(visible())<WebFrame::height?unsigned(visible()):WebFrame::height,unsigned(scroll),0,0,{}};
}
void repaintWeb(){
    auto& t=tab();
    auto& s=t.surface;
    if(owner||web.pid||!s.worker.peer)return;
    auto v=viewport(t.current().scroll);
    // Policy-controlled modules also need foreground ticks after the
    // download queue empties. Keep storage and form permissions separate.
    bool runScripts=s.active || (s.policy.text[0] && !s.policy.blockScripts);
    if(s.clickX||s.keyCount||((runScripts||s.info.more) && native_monotonic_ms()>=s.nextTick)||v.columns!=s.info.columns||v.rows!=s.info.rows||v.scroll!=s.info.scroll)
        web.repaint(s,v,t.current().url);
}
#endif
int maxScroll(){
#ifdef WYZAR_WEBCORE_BROWSER
    if(tab().surface.pixels.data){
        int limit=int(tab().surface.info.total)-int(viewport(0).rows);
        return limit>0?limit:0;
    }
#endif
    int n=layout.height+66-visible();return n>0?n:0;}
static uint64_t revision=1;
void scroll(int64_t y){
    ++revision;
    tab().current().scroll=y<0?0:y>maxScroll()?maxScroll():(int)y;
    dirty=true;hover=keyboardLink=-1;
}
void arrange(){
    layout.build(tab().doc,col(),[](int size,char c){
        return ui_font_glyph(ui_font_for_pixels(size),c<0?'?':c)->advance;
    },typography?browser_shape:nullptr,reader_box_width);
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
    selected=index;restore();arrange();
    if(!address[0])focus();
}
void cancel(){
    if(owner){
#ifdef WYZAR_WEBCORE_BROWSER
        if(web.pid)web.close(client);
        else
#endif
        if(client.peer)client.close();
        else {browser_session_cancel();transfer.cancel();browser_page_close();}
        owner->note("Loading stopped.");
        owner=nullptr;restore();
    }
}
void closeTab(int i){
    if(count==1){done=true;return;}
    auto* old=order[i];
    stopEvents(*old);
#ifdef WYZAR_WEBCORE_BROWSER
    if(bufferedTab==old)bufferedTab=nullptr;
    if(web.refreshing==&old->surface)web.close(client);
    old->surface.clear(client);
    old->surface.session={};
#endif
    browser_drop_image(&old->image);old->discardSource();
    if(old==owner)cancel();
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
#ifdef WYZAR_WEBCORE_BROWSER
    t.surface.clear(client);
#endif
    t.discardSource();
    browser_drop_image(&t.image);
}
void buildPage(const char* url,unsigned size,bool scripts){
    staticRecovery=false;
    native_copy(contentURL,sizeof(contentURL),url);
#ifdef WYZAR_WEBCORE_BROWSER
    if(!scripts){
        int first=historyTarget<0?0:owner->history[historyTarget].scroll;
        // The TLS engine has one slot. Retire the navigation stream before assets.
        transfer.evict();
        // Keep the last pixels for display, but close the old worker
        // before granting the replacement its own page heap.
        client.retire(owner->surface.worker);
        if(web.start(url,size,viewport(first),transfer.response)){
            web.local=&profile.plain.local;
            if(profile.blocked(url)){
                web.load.allowActive=0;
                web.load.contentPolicy[0]=0;
                web.policy.blockScripts=true;
            }
            if(web.load.contentPolicy[0] && !transfer.formPost){
                bufferedTab=owner;
                bufferedLength=size;
            }
            if(web.load.allowActive){
                if(auto* saved=web.local->find(url,false))web.load.local=*saved;
                if(auto* saved=owner->surface.session.find(url,false))web.load.session=*saved;
            }
            transfer.note("Rendering in WebCore...");
        }
        else {owner->note("Cannot start WebCore.",true);owner=nullptr;restore();}
        dirty=true;
        return;
    }
#endif
    if(client.start(size,scripts,scripts))transfer.note("Building document...");
    else {
        owner->note("Cannot start the browser content process.",true);
        owner=nullptr;restore();
    }
}
bool canRun(){
    return !owner&&tab().sourceLength;
}
void runInline(){
    if(!canRun())return;
    auto& t=tab();
    historyTarget=t.position;
    native_copy(pending,sizeof(pending),t.current().url);
    memcpy(page,t.source,t.sourceLength);
    owner=&t;restore();hover=keyboardLink=-1;
    buildPage(pending,t.sourceLength,true);
}
void navigate(const char* target,int index=-1,const char* body=nullptr);
void receivePage(){
    client.reap();
#ifdef WYZAR_WEBCORE_BROWSER
    if(web.refreshing){
        auto* surface=web.refreshing;
        int result=web.pump(page,*surface,client);
        if(!result)return;
        if(surface==&tab().surface){
            if(result==3){
                char url[sizeof(web.message.url)];
                native_copy(url,sizeof(url),web.message.url);
                web.close(client);
                navigate(url,-1,web.message.kind==WebFrame::FormPost?web.message.body:nullptr);
                memset(web.message.body,0,sizeof(web.message.body));
                return;
            }
            // Retry a failed interactive CSP page once without scripts.
            // Keep the original URL and history slot. Never submit a second
            // navigation or replay input to the replacement process.
            if(result<0 && bufferedTab==&tab() && surface->policy.text[0] && !surface->policy.blockScripts){
                bufferedTab=nullptr;
                web.close(client);
                auto& t=tab();
                if(web.start(t.current().url,bufferedLength,viewport(t.current().scroll),transfer.response)){
                    web.policy=surface->policy;
                    web.policy.blockScripts=true;
                    web.load.allowActive=0;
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
            if(result>0)native_copy(tab().doc.title,sizeof(tab().doc.title),surface->info.title);
            if(result<0)tab().note(result==-2?"WebCore frame timed out. Reload to retry.":
                "WebCore stopped. Reload to retry.",true);
            else if(unsigned(tab().current().scroll)==web.load.view.scroll)
                tab().current().scroll=surface->info.scroll;
        }
        web.close(client);
        if(result!=2)dirty=true;
        return;
    }
    if(web.pid){
        auto& t=*owner;
        int status=web.pump(page,t.surface,client);
        if(!status)return;
        web.close(client);
        owner=nullptr;
        if(status<0)t.note(status==-2?"WebCore load timed out.":"WebCore stopped. Reload to retry.",true);
        else {
            if(historyTarget<0)t.push(contentURL);
            else {
                t.position=historyTarget;
                native_copy(t.current().url,sizeof(t.current().url),contentURL);
            }
            browser_drop_image(&t.image);
            t.discardSource();t.doc.clear();
            native_copy(t.doc.title,sizeof(t.doc.title),t.surface.info.title);
            t.current().scroll=t.surface.info.scroll;
            if(staticRecovery)t.note("Page worker stopped. Restored without scripts.");
            else t.note(t.surface.mappedBytes?"HTTPS  /  WebCore  /  Shared surface":web.load.allowActive?"HTTPS  /  WebCore  /  Cookie-free assets":"HTTPS  /  WebCore  /  Restricted by policy");
        }
        if(&t==&tab()){if(!editing)restore();arrange();}
        dirty=true;
        return;
    }
#endif
    if(!client.peer)return;
    int status=client.tick(page);
    if(!status)return;
    auto& t=*owner;owner=nullptr;
    client.finish(t.live,status);
    if(status<0&&client.request.scripting&&
       !native_https::equal(contentURL,8,"https://")&&client.start(client.request.length,false,false)){
        // A terminated local script gets one clean, script-free load.
        // HTTPS already has a validated static page and needs no retry.
        staticRecovery=true;owner=&t;
        transfer.note("Recovering readable text...");dirty=true;return;
    }
    if(status<0)t.note("Page worker stopped. Reload to try again.",true);
    else {
        commitURL(t,contentURL);
        t.doc=client.result;
        if(!staticRecovery&&status==reader::ScriptAvailable&&!client.request.scripting&&
           transfer.response.media==native_https::Response::Html&&!transfer.response.content_policy){
            t.sourceLength=client.request.length;
            memcpy(t.source,page,t.sourceLength);
        }
        if(staticRecovery||status==reader::ScriptStopped)t.note("A script stopped. Showing available text.",true);
        else if(t.doc.limited)t.note("Page shortened at the reader limit.");
        else if(!t.doc.used)t.note("No readable text found.");
        else if(client.request.scripting)t.note(native_https::equal(contentURL,8,"https://")?
            "HTTPS  /  Inline JavaScript enabled for this page":"Local page  /  HTML, CSS and JavaScript");
        else t.note("HTTPS  /  Reader view");
    }
    if(&t==&tab()){
        if(!editing)restore();
        arrange();
    }
    dirty=true;
}
// Live page work never borrows the HTTP buffer or the navigation client.
// Only the selected tab starts new events. An in-flight reply stays bound
// to its original tab even if focus changes.
void pumpEvents(){
    uint64_t now=native_monotonic_ms();
    if(!updating){
        auto& t=tab();
        if(!t.live.peer||(!t.live.pending&&(!t.live.due||now<t.live.due)))return;
        updating=&t;
        if(!events.dispatch(t.live,now)){
            stopEvents(t);
            t.note("Unsupported page event.",true);dirty=true;
            return;
        }
    }
    int status=events.tick(nullptr);
    if(!status)return;
    auto& t=*updating;
    updating=nullptr;
    events.finish(t.live,status);
    if(status<0)t.note("Page interaction stopped.",true);
    else{
        t.doc=events.result;
        if(status==reader::ScriptStopped)t.note("Script limit or error. Showing the last page.",true);
        if(&t==&tab())arrange();
    }
    dirty=true;
}
void navigate(const char* target,int index,const char* body){
    char url[2049];
    native_copy(url,sizeof(url),target);
#ifdef WYZAR_WEBCORE_BROWSER
    bufferedTab=nullptr;
    if(web.refreshing)web.close(client);
#endif
    cancel();
    Tab& t=tab();
    stopEvents(t);
    if(!url[0]){
        if(index>=0)t.position=index;
        else if(t.current().url[0])t.push("");
#ifdef WYZAR_WEBCORE_BROWSER
        t.surface.clear(client);
#endif
        t.discardSource();browser_drop_image(&t.image);t.doc.clear();t.note("Ready");select(selected);return;
    }
    historyTarget=index;
    native_copy(pending,sizeof(pending),url);
    t.note("Loading...");owner=&t;restore();hover=keyboardLink=-1;
    // Only explicit local documents can request scripting. The HTTPS
    // resolver never accepts these schemes as navigation targets.
    constexpr char prefix[]="data:text/html,";
    constexpr unsigned prefixLength=sizeof(prefix)-1;
    if(reader::is(url,"about:lab")||(reader::len(url)>=prefixLength&&native_https::equal(url,prefixLength,prefix))){
        const char* html=reader::is(url,"about:lab")?examplePage:url+prefixLength;
        unsigned n=reader::len(html);
        native_copy(page,sizeof(page),html);
        buildPage(url,n,true);
        return;
    }
    native_https::Url check;
    transfer.note("Connecting...");
    transfer.formPost=body!=nullptr;
    if(!check.parse(pending)||!browser_session_form(pending,body)){
        t.note("Enter an HTTPS URL with an IPv4 address or ASCII hostname.",true);
        owner=nullptr;focus();
    }
}
void submit(){
    if(!address[0])return;
    for(unsigned i=0;address[i]&&address[i]!='/'&&address[i]!='?';++i){
        if(address[i]==':'&&(address[i+1]<'0'||address[i+1]>'9')){navigate(address);return;}
    }
    char url[2049];
    if(native_length(address)>2040){tab().note("Address too long.",true);dirty=true;return;}
    native_copy(url,sizeof(url),"https://");native_copy(url+8,sizeof(url)-8,address);navigate(url);
}
void finish(){
    browser_page_close();
    Tab& t=*owner;owner=nullptr;
    char finalUrl[2049];
    unsigned size=(unsigned)transfer.response.received;
    if(transfer.stage!=Download::Complete)t.note(transfer.message,true);
    else if(transfer.response.gzip&&!browser_gzip(page,&size,sizeof(page)))
        t.note("Invalid or oversized gzip response.",true);
    else if(!native_https::resolve(transfer.url,"",finalUrl))t.note("The final address is too long.",true);
    else {
        if(!transfer.response.image()&&transfer.response.media!=native_https::Response::Text){
            owner=&t;
            buildPage(finalUrl,size,false);
            return;
        }
        commitURL(t,finalUrl);
        if(transfer.response.image()){
            t.doc.clear();
            using Response=native_https::Response;
            auto media=transfer.response.media;
            auto decode=media==Response::Png?browser_png:media==Response::Jpeg?browser_jpeg:browser_webp;
            if(decode(&t.image,page,size))
                t.note(media==Response::Png?"HTTPS  /  PNG image":media==Response::Jpeg?"HTTPS  /  JPEG image":"HTTPS  /  WebP image");
            else t.note("Cannot display this image. Limit is one megapixel. Animation is unsupported.",true);
        }else if(!t.doc.load(page,size,true)){
            t.doc.clear();t.note("Unable to parse the page.",true);
        }else if(!t.doc.used)t.note("No readable text found. This site may need JavaScript.",true);
        else t.note(t.doc.limited?"Page shortened at the reader limit.":"HTTPS  /  Reader view");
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
void reload(){if(owner==&tab())cancel();else if(tab().current().url[0])history(0);}
bool linkUrl(int id,char (&out)[2049]){
#ifdef WYZAR_WEBCORE_BROWSER
    if(tab().surface.pixels.data){
        auto& info=tab().surface.info;
        if(id<1||unsigned(id)>info.count)return false;
        const char* href=info.links[id-1].href;
        native_https::Url check;
        if(!check.parse(href))return false;
        native_copy(out,sizeof(out),href);
        return true;
    }
#endif
    return id>0&&(unsigned)id<=tab().doc.linkUsed&&reader_resolve(tab().current().url,tab().doc.links+id,out);
}
int cardY(){return top+visible()/2-48;}
int pointed(int x,int y){
    if(owner==&tab()||y<top||y>=view.h-bottom)return -1;
    if(!tab().current().url[0]){
        for(int i=0;i<4;++i)if(tool_hit(x,y,view.w/2-220,cardY()+i*48,440,42))return i+1;
        return -1;
    }
#ifdef WYZAR_WEBCORE_BROWSER
    if(tab().surface.pixels.data)return tab().surface.hit(x,y-top);
#endif
    unsigned id=layout.hit(x-left(),y-top-30+tab().current().scroll);
    return id?(int)id:-1;
}
void activate(int id,bool newTab=false){
    if(id<=0)return;
    char url[2049];
    if(!tab().current().url[0])native_copy(url,sizeof(url),examples[id-1]);
    else if(reader::action(id)){
        auto& t=tab();
        if(t.live.peer||updating==&t)t.live.pending=id-reader::ActionBase;
        return;
    }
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
#ifdef WYZAR_WEBCORE_BROWSER
    if(tab().surface.pixels.data){
        const auto& info=tab().surface.info;
        int id=previous<0?(reverse?info.count:1):previous+(reverse?-1:1);
        if(id<1||unsigned(id)>info.count)focus();
        else {hover=keyboardLink=id;dirty=true;}
        return;
    }
#endif
    for(unsigned i=0;i<layout.count;++i){
        auto& piece=layout.pieces[reverse?layout.count-1-i:i];
        int id=piece.link;
        if(!id||(previous>0&&(reverse?id>=previous:id<=previous)))continue;
        int y=piece.y+30-tab().current().scroll;
        if(y<0||y+piece.size+8>visible())scroll(piece.y+30-visible()/3);
        hover=keyboardLink=id;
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
    view.text(x,y-37,"Enter an HTTPS address or open a page below.",0xff726884,0,16);
    const char* titles[]={"Example Domain","The first website","RFC 1149","Browser lab"};
    const char* hosts[]={"example.org","w3.org","rfc-editor.org","Local JavaScript"};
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
#ifdef WYZAR_WEBCORE_BROWSER
    auto& surface=tab().surface;
    if(surface.pixels.data){
        unsigned cols=unsigned(view.w)<surface.info.columns?view.w:surface.info.columns;
        for(int y=0;y<visible()&&unsigned(y)<surface.info.rows;++y)
            memcpy(view.pixels+(top+y)*view.w,surface.pixels.data+y*surface.info.columns,cols*4);
        scrollbar();
        return;
    }
#endif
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
    int dy=top+30-tab().current().scroll;
    int remote=0;
    if(typography&&layout.count&&raster_begin(revision,view.w,visible())){
        for(unsigned i=0;i<layout.count;++i){
            const auto& f=layout.pieces[i];
            int y=dy+f.y-top;
            if(y+f.size+8<=0)continue;
            if(y>=visible())break;
            raster_text(left()+f.x,y,f.size,tab().doc.body+f.start,f.count,f.color?f.color:f.link?blue:bodyInk);
        }
        remote=raster_draw(view.pixels+top*view.w);
        if(remote==RASTER_PENDING)return;
    }
    for(unsigned i=0;i<layout.count;++i){
        auto& f=layout.pieces[i];int y=dy+f.y,x=left()+f.x;
        if(y+f.size+8<=top)continue;
        if(y>=view.h-bottom)break;
        const char* run=tab().doc.body+f.start;
        if(typography&&!remote)browser_paint(view.pixels,view.w,view.h,x,y,f.size,run,f.count,f.color?f.color:f.link?blue:bodyInk);
        if(!typography){
            char text[256];unsigned n=0;
            for(unsigned j=0;j<f.count;++j)
                if((run[j]&192)!=128)text[n++]=run[j]<0?'?':run[j];
            text[n]=0;
            view.text(x,y,text,f.color?f.color:f.link?blue:bodyInk,view.w-12,f.size);
        }
        int baseline=typography?f.size:ui_font_for_pixels(f.size)->ascent;
        if(f.link)view.rect(x,y+baseline+3,f.width,hover==(int)f.link?2:1,hover==(int)f.link?blue:0xffc3b9ed);
    }
    scrollbar();
}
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
        const char* title=owner==&a?"Loading...":a.doc.title[0]?a.doc.title:a.current().url[0]?a.current().url+8:"New tab";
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
    if(owner==&t)cross(91,60,ink);
    else{
        view.rounded(84,53,15,15,7,ink);view.rounded(86,55,11,11,5,toolbar);
        view.rect(95,53,6,8,toolbar);view.line(97,52,97,57,ink);view.line(97,57,92,57,ink);
    }
    view.rounded(112,43,view.w-126,34,10,editing?accent:0xff49405b);
    view.rounded(113,44,view.w-128,32,9,field);
    input.cursor.visible=editing;
    input.draw(view,126,52,view.w-56,address,editing&&replace,14,ink,field);
    if(!address[0]&&!editing)view.text(126,52,"Enter an HTTPS address",muted);
    arrow(view.w-34,60,1,accent);
}
void render(){
    Tab& t=tab();
    view.rect(0,0,view.w,view.h,paper);
    if(owner==&t)view.centered_text(0,top,view.w,visible(),transfer.message,blue,16);
    else if(t.current().url[0])content();else startPage();
    renderToolbar();
#ifdef WYZAR_WEBCORE_BROWSER
    auto progress=t.surface.info.progress;
    if(!owner&&t.surface.pixels.data&&progress&&progress<100&&!t.error)
        view.rect(0,top-2,view.w*progress/100,2,accent);
#endif
    view.rect(0,view.h-bottom,view.w,bottom,toolbar);
    char url[2049];
    const char* status=t.error?t.status:owner==&t?transfer.message:layout.limited?"Page shortened at the layout limit.":t.status;
    if(hover>0&&!t.error)status=!t.current().url[0]?examples[hover-1]:reader::action(hover)?"Click to interact":linkUrl(hover,url)?url:"Unsupported link";
    view.text(14,view.h-21,status,t.error?0xffffbfa8:muted,view.w-158,12);
    if(canRun()){
        view.rounded(view.w-154,view.h-24,146,22,6,0xff54437b);
        view.centered_text(view.w-154,view.h-24,146,22,"Run inline JS   Ctrl+J",ink,12);
    }else view.text(view.w-148,view.h-21,"Ctrl+L   URL    Ctrl+T   Tab",muted,0,12);
#ifdef WYZAR_WEBCORE_BROWSER
    if(profile.prompt){
        view.rect(0,top,view.w,visible(),toolbar);
        view.centered_text(0,top+30,view.w,40,"Open or create encrypted profile",ink,18);
        view.centered_text(0,top+80,view.w,32,"Enter a random 32-digit hex key. Enter to confirm, Esc to cancel.",muted,14);
        char mask[33]{};
        for(unsigned i=0;i<profile.digits;++i)mask[i]='*';
        view.centered_text(0,top+125,view.w,32,mask,accent,18);
    }
#endif
    dirty=(int64_t)native_call(222,win,0)<0;
    if(!dirty)browser_display_present();
}
void event(const NativeEvent& e){
    if(e.type==7){done=true;return;}
    if(e.type==8){if(native_accept_resize(win,view)){browser_display_resize(view.w,view.h);arrange();}return;}
#ifdef WYZAR_WEBCORE_BROWSER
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
    if(e.type==5&&(e.mods&7)==3&&(e.key=='p'||e.key=='P')){
        dirty=true;
        if(owner||web.pid){tab().note("Wait for the page to finish loading.");return;}
        transfer.evict();
        if(profile.unlocked){
            bool ok=profile.save();
            tab().note(ok?"Profile saved.":"Could not save profile.",!ok);
        }else if(count==1&&!tab().current().url[0])profile.prompt=true;
        else tab().note("Open your profile in a fresh browser window.");
        return;
    }
    if(e.type==5&&(e.mods&7)==3&&(e.key=='k'||e.key=='K')&&!owner&&tab().current().url[0]){
        profile.blocked(tab().current().url,true);
        reload();
        return;
    }
#endif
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
            if(k=='j'||k=='J'){runInline();return;}
            if(k==9){select((selected+((e.mods&2)?count-1:1))%count);return;}
        }
        if((e.mods&4)&&(k==0x1044||k==0x1043)){history(k==0x1044?-1:1);return;}
        if(k==9){nextLink(e.mods&2);return;}
        if(k==27){if(owner==&tab())cancel();restore();hover=keyboardLink=-1;return;}
        if(!editing&&keyboardLink>0&&(k==10||k==13)){activate(keyboardLink,e.mods&1);return;}
#ifdef WYZAR_WEBCORE_BROWSER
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
#endif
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
    if(canRun()&&tool_hit(x,y,view.w-154,view.h-24,146,22)){runInline();return;}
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
#ifdef WYZAR_WEBCORE_BROWSER
    else if(auto& s=tab().surface; !owner && s.pixels.data && pointed(x,y)<1 &&
            x>=0 && unsigned(x)<s.info.columns && unsigned(y-top)<s.info.rows){
        s.clickX=x+1;
        s.clickY=y-top+1;
    }
#endif
    else activate(pointed(x,y),e.mods&1);
}
}
#ifdef WYZAR_WEBCORE_DOCUMENT
// Static, local-only document mode for the disposable WebCore ISO. Draw
// the same tab strip and address bar as the desktop reader.
extern "C" unsigned wyzar_present_document(const uint32_t* pixels, int width, int height){
    int h=height+top+bottom;
    win=native_call(200,(uint64_t)"Browser",96,50,width,h);
    if(!win||win==UINT64_MAX)return 0x241;
    view={(uint32_t*)native_call(203,win),width,h};
    if(!view.pixels||view.pixels==(uint32_t*)-1)return 0x242;
    order[0]=&tabs[0];count=1;
    native_copy(tab().doc.title,sizeof(tab().doc.title),"Tideline");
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
    typography=browser_text_init();
    transfer.reader_formats=true;
    transfer.transport=&browser_network;
    transfer.page_write=browser_page_write;
    browser_session_init({
        [](int first,BrowserReply* reply){
            auto before=transfer.stage;
            if(first){
                if(!transfer.begin_page(pending,page,sizeof(page),nullptr,0))return -1;
            }else transfer.step();
            if(before!=transfer.stage)dirty=true;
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
            }else if(size)memcpy(page,data,size);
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
    while(!done){
        NativeEvent e{};
        for(int i=0;i<64&&!done&&native_call(205,win,(uint64_t)&e);++i)
            browser_display_input(e.type,e.x,e.y,e.key,e.mods,e.delta);
        if(done)break;
        browser_session_tick();
        if(transfer.pooled.stream)transfer.expire(native_monotonic_ms());
#ifdef WYZAR_WEBCORE_BROWSER
        repaintWeb();
#endif
        receivePage();
        pumpEvents();
        if(raster_tick())dirty=true;
        if(input.cursor.animate(view,win,frame,editing,dirty))dirty=true;
        if(dirty)render();
        ++frame;native_call(35,owner||updating?1:16);
    }
#ifdef WYZAR_WEBCORE_BROWSER
    web.close(client);
    for(int i=0;i<count;++i)order[i]->surface.clear(client);
#endif
    client.close();
    for(int i=0;i<count;++i)stopEvents(*order[i]);
    raster_close();
    browser_display_close();
    transfer.cleanup();
    transfer.evict();
#ifdef WYZAR_WEBCORE_BROWSER
    if(profile.unlocked)profile.save();
    profile.reset();
#endif
    browser_session_shutdown();
    browser_page_close();
    browser_text_shutdown();
    browser_runtime_shutdown();
    native_call(202,win);native_call(60,0);for(;;){}
}
#endif
