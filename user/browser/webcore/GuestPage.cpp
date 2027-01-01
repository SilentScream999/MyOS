#include "config.h"
#include "GuestMedia.h"
#include "Editor.h"
#include "VisibleSelection.h"
#include "DocumentLoader.h"
#include "DocumentView.h"
#include "Element.h"
#include "AbortSignal.h"
#include "EventHandler.h"
#include "Event.h"
#include "EventListener.h"
#include "EventNames.h"
#include "LocalDOMWindow.h"
#include "HandleUserInputEventResult.h"
#include "PlatformMouseEvent.h"
#include "ExceptionOr.h"
#include "FrameLoader.h"
#include "FormData.h"
#include "GraphicsContextCairo.h"
#include "HTMLDocument.h"
#include "LocalFrame.h"
#include "LocalFrameInlines.h"
#include "LocalFrameView.h"
#include "Page.h"
#include "PaintPhase.h"
#include "PlatformScreen.h"
#include "DestinationColorSpace.h"
#include "ProcessWarming.h"
#include "Settings.h"
#include "SharedBuffer.h"

#include "PageWire.h"
#include "../media.h"
#include "ResourceRequest.h"
#include "ResourceResponse.h"
#include "SubresourceLoader.h"
#include "CachedResource.h"
#include "MemoryCache.h"
#include "NetworkLoadMetrics.h"
#include "ResourceError.h"
#include "ResourceLoaderOptions.h"
namespace WebCore {
extern void (*guestLoad)(LocalFrame&, CachedResource&, ResourceRequest&&, const ResourceLoaderOptions&,
    CompletionHandler<void(RefPtr<SubresourceLoader>&&)>&&);
}
#include "HTMLAnchorElement.h"
#include "HTMLIFrameElement.h"
#include "FrameTree.h"
#include "HTMLElement.h"
#include "NodeList.h"
#include <wtf/MainThread.h>
#include <wtf/RunLoop.h>
#include <cairo.h>
extern "C" uint32_t* web_allocate_frame(unsigned,unsigned);
extern "C" void web_release_frame(uint32_t*,unsigned);
extern "C" int web_publish(const uint32_t*, unsigned, unsigned);
extern "C" int web_resource(void*, unsigned, unsigned);
extern "C" size_t wyzarHeapBytes();
extern "C" int web_offer_reply(const void*,unsigned);
extern "C" int web_transfer(unsigned, void*, unsigned);
#include <zlib.h>
extern unsigned wyzarPageProgress();
extern const URL& wyzarRequestedNavigation();
extern std::optional<WebCore::ResourceRequest> wyzarTakeForm();
extern bool wyzarNeedsPaint();
extern bool wyzarNavigate(const URL&);
extern WebCore::Page* wyzarCreatePage(int, int, bool, bool);
extern bool wyzarResizePage(const WebCore::IntSize&);
extern bool wyzarPaintPage(WebCore::GraphicsContext&, const WebCore::IntRect&);
extern bool wyzarPaintFullPage(WebCore::GraphicsContext&, const WebCore::IntRect&);
extern uint64_t wyzarRasterWork();
extern "C" uint64_t wyzarBlurCacheStats();
extern "C" void wyzarSetBlurMemoDisabled(bool);

#include "HTMLInputElement.h"
#include "WindowEventLoop.h"
#include "HTMLTextAreaElement.h"
#include "HTMLFormElement.h"
#include "HTMLNames.h"
#include "DOMFormData.h"
#include "FormData.h"
#include "KeyboardEvent.h"
#include "EventListener.h"
#include "SubmitEvent.h"
#include "StorageArea.h"
#include "StorageType.h"
#include "EventNames.h"
using namespace WebCore;
namespace {
using namespace WebFrame;
Load request;
Reply reply;
MonotonicTime turnStart;
uint8_t html[maxDocument], compressed[maxBytes];
uint32_t fallbackPixels[WebFrame::width*WebFrame::height];
bool hasPublishedFrame;
RefPtr<SubresourceLoader> mainDocument;
unsigned mainLength,mainOffset;
bool mainStreaming;
void feedDocument()
{
    RefPtr loader=mainDocument;
    if(!loader)return;
    if(loader->reachedTerminalState()){mainDocument=nullptr;return;}
    if(mainOffset && !hasPublishedFrame && loader->frame() && loader->frame()->document()
        && loader->frame()->document()->body())return;
    if(mainOffset==mainLength && mainStreaming){
        Message ask{DocumentContinue,{}};
        AssetReply next{};
        if(!web_transfer(1,&ask,sizeof(ask)) || !web_transfer(0,&next,sizeof(next)) ||
            next.length>documentSlice || next.length>maxDocument-mainLength ||
            next.streamState<1 || next.streamState>3){
            loader->didFail(ResourceError("Wyzar"_s,1,loader->request().url(),"Invalid document stream"_s));
            mainDocument=nullptr;mainStreaming=false;return;
        }
        if(next.length){
            bool received=next.descriptor?web_resource(html+mainLength,next.length,next.descriptor):
                web_transfer(0,html+mainLength,next.length);
            if(!received){mainDocument=nullptr;mainStreaming=false;return;}
            mainLength+=next.length;
        }
        if(next.streamState==3){
            loader->didFail(ResourceError("Wyzar"_s,1,loader->request().url(),"Document download failed"_s));
            mainDocument=nullptr;mainStreaming=false;return;
        }
        if(next.streamState==2)mainStreaming=false;
    }
    unsigned count=std::min(hasPublishedFrame?documentSlice:16384u,mainLength-mainOffset);
    unsigned offset=mainOffset;mainOffset+=count;
    if(count)loader->didReceiveBuffer(SharedBuffer::create(std::span<const uint8_t>(html+offset,count)).get(),count,DataPayloadBytes);
    if(mainOffset==mainLength && !mainStreaming){
        mainDocument=nullptr;
        if(!loader->reachedTerminalState())loader->didFinishLoading(NetworkLoadMetrics{});
    }
}


bool asciiCopy(char* dst, size_t capacity, const String& text)
{
    if (text.length() >= capacity)
        return false;
    for (unsigned i=0; i<text.length(); ++i) {
        if (text[i] < 32 || text[i] >= 127)
            return false;
        dst[i] = text[i];
    }
    dst[text.length()] = 0;
    return true;
}

// Never send IPC from a JS callback. Flush bounded batches between frames.
ConsoleLine pendingConsole[8];
unsigned pendingLines, sentLines;
extern "C" void wyzarConsole(bool main, unsigned level, unsigned line, unsigned column,
    const String& source, const String& text)
{
    if (pendingLines>=8 || sentLines>=96 || text.isEmpty()) return;
    ConsoleLine item{level,line,column,!main,{},{}};
    if (!source.isEmpty() && source.length()<=2048)
        asciiCopy(item.host,sizeof(item.host),URL { source }.host().toString());
    unsigned n=0;
    for (unsigned i=0;i<text.length() && n+1<sizeof(item.text);++i) {
        auto c=text[i];
        // Keep endpoint paths to distinguish a blocked script from a data
        // request. Suppress query and fragment values in this private UI.
        if (c=='?' || c=='#') {
            item.text[n++]='~';
            while (i+1<text.length() && text[i+1]>32 && i<2048) ++i;
            if (i>=2048) break;
        } else item.text[n++]=c>=32 && c<127 ? c : ' ';
    }
    memset(item.text+n,0,sizeof(item.text)-n);
    if (pendingLines && !memcmp(&pendingConsole[pendingLines-1],&item,sizeof(item))) return;
    pendingConsole[pendingLines++]=item;
}

bool flushConsole()
{
    static_assert(sizeof(ConsoleLine)*2<=sizeof(Message::body));
    for (unsigned i=0;i<pendingLines;i+=2) {
        Message event{ConsoleBatch,{}};
        event.paired=i+1<pendingLines?2:1;
        memcpy(event.body,pendingConsole+i,event.paired*sizeof(ConsoleLine));
        if (!web_transfer(1,&event,sizeof(event))) return false;
    }
    sentLines+=pendingLines;
    pendingLines=0;
    return true;
}

bool pageFailure(unsigned line)
{
    wyzarConsole(true,2,line,0,String::fromUTF8(request.url),"Native page update failed"_s);
    flushConsole();
    return false;
}

// One transient DOM cookie for the initial search document. No access
// to browser cookies, other documents, or the profile.
char searchCookie[sizeof(Reply::searchCookie)];
bool searchDocument(Document* doc)
{
    return request.search && doc && doc->isTopDocument()
        && doc->url()==URL { String::fromUTF8(request.url) };
}

// Diagnostics use fixed codes only. No request bodies, paths or script text.
void widgetEvent(WidgetCode code)
{
    if (!request.rateLimited) return;
    static unsigned count;
    if (count>=64) return;
    ++count;
    Message event{WidgetEvent,{}};
    event.paired=code;
    web_transfer(1,&event,sizeof(event));
}

// Observe dispatch without reading event data or changing default actions.
// Reusing the listener lets EventTarget deduplicate registrations on ticks.
class FrameObserver final : public EventListener {
public:
    FrameObserver() : EventListener(CPPEventListenerType) { }
    void handleEvent(ScriptExecutionContext&, Event& event) final
    {
        if (!event.isTrusted()) return;
        auto& names=eventNames();
        auto& type=event.type();
        if (type==names.clickEvent) widgetEvent(DomClick);
        else if (type==names.errorEvent) widgetEvent(FrameError);
        else if (type==names.unhandledrejectionEvent) widgetEvent(FrameRejection);
        else if (type==names.securitypolicyviolationEvent) widgetEvent(FramePolicy);
        else if (type==names.messageerrorEvent) widgetEvent(FrameMessageError);
    }
};

struct ResponseReady : public RefCounted<ResponseReady> { bool value=false; };

struct Pending {
    RefPtr<ResourceLoader> loader;
    Kind kind;
    bool requireCorp;
    String origin;
    uint32_t ticket{};
    bool ready{};
};
Pending pending[maxResources];
SheetBudget sheets;
ScriptBudget scriptsReceived;
uint32_t nextTicket;
unsigned queued, consumed;
void compactPending(){
    if(!consumed)return;
    unsigned left=queued-consumed;
    for(unsigned i=0;i<left;++i)pending[i]=WTF::move(pending[consumed+i]);
    for(unsigned i=left;i<queued;++i)pending[i]={};
    queued=left;consumed=0;
}
uint8_t asset[maxScript];

void enqueue(LocalFrame& frame, CachedResource& resource, ResourceRequest&& resourceRequest,
    const ResourceLoaderOptions& options, CompletionHandler<void(RefPtr<SubresourceLoader>&&)>&& done)
{
    auto type=resource.type();
    // Consume only the single response fetched by the parent for this navigation.
    if (type==CachedResource::Type::MainResource && frame.isMainFrame() && request.length
        && resourceRequest.url()==URL { String::fromUTF8(request.url) }
        && resourceRequest.httpMethod()=="GET"_s) {
        auto length=std::exchange(request.length,0U);
        SubresourceLoader::create(frame,resource,WTF::move(resourceRequest),options,
            [length,done=WTF::move(done)](RefPtr<SubresourceLoader>&& loader) mutable {
                RefPtr retained=loader;
                done(WTF::move(loader));
                RunLoop::mainSingleton().dispatch([loader=WTF::move(retained),length] {
                    if (!loader || loader->reachedTerminalState()) return;
                    ResourceResponse response(URL { String::fromUTF8(request.url) },"text/html"_s,request.streaming?int64_t(-1):int64_t(length),"UTF-8"_s);
                    response.setHTTPStatusCode(request.rateLimited ? 429 : 200);
                    response.setHTTPHeaderField(HTTPHeaderName::ContentType,"text/html; charset=utf-8"_s);
                    if (request.contentPolicy[0])
                        response.setHTTPHeaderField(HTTPHeaderName::ContentSecurityPolicy,String::fromUTF8(request.contentPolicy));
                    loader->didReceiveResponse(WTF::move(response),[loader,length] {
                        if (!loader->reachedTerminalState()){
                            mainDocument=loader;mainLength=length;mainOffset=0;mainStreaming=request.streaming;
                            feedDocument();
                        }
                    });
                });
            });
        return;
    }
    // Keep credentialless public GETs separate from same-origin data posts.
    bool child=type==CachedResource::Type::MainResource && !frame.isMainFrame()
        && frame.tree().parent() && frame.tree().parent()->isMainFrame();
    bool externalAsset=!frame.isMainFrame() && !child && (!frame.document()
        || !protocolHostAndPortAreEqual(frame.document()->url(),resourceRequest.url()));
    bool sameData=type==CachedResource::Type::RawResource && frame.document()
        && (options.mode==FetchOptions::Mode::Cors || options.mode==FetchOptions::Mode::SameOrigin)
        && resourceRequest.httpMethod()=="GET"_s && !externalAsset
        && protocolHostAndPortAreEqual(resourceRequest.url(),URL { String::fromUTF8(request.url) })
        && frame.document()->securityOrigin().isSameOriginAs(SecurityOrigin::create(resourceRequest.url()).get());
    bool media=type==CachedResource::Type::MediaResource;
    // A shell-only page has no media route in the parent either.
    if(media && request.boundedScripts){
        done(nullptr);
        return;
    }
    bool mediaCors=media&&options.mode==FetchOptions::Mode::Cors&&options.credentials!=FetchOptions::Credentials::Include;
    bool dataRequest=sameData || (type==CachedResource::Type::RawResource && options.mode==FetchOptions::Mode::Cors
        && options.credentials!=FetchOptions::Credentials::Include);
    char iconAddress[256];
    bool staticIcon=request.boundedScripts && frame.isMainFrame() && dataRequest && !sameData
        && frame.document() && frame.document()->url().host()=="www.youtube.com"_s
        && asciiCopy(iconAddress,sizeof(iconAddress),resourceRequest.url().string()) && iconURL(iconAddress);
    if(request.boundedScripts && !staticIcon &&
        (resourceRequest.url().host()=="fonts.gstatic.com"_s || resourceRequest.url().host()=="www.gstatic.com"_s)
        && resourceRequest.url().path().endsWith(".svg"_s)) {
        wyzarConsole(true,1,0,0,resourceRequest.url().string(),!dataRequest?
            "SVG request requires an anonymous CORS GET"_s:"SVG outside the static icon profile"_s);
    }
    bool post=resourceRequest.httpMethod()=="POST"_s;
    if (post) {
        // XHR withCredentials also selects Include for same-origin requests.
        // The isolated document has an empty cookie jar. The broker always
        // constructs anonymous headers and never imports profile credentials.
        auto reject=[&](WidgetCode why){ widgetEvent(why); done(nullptr); };
        if (!request.rateLimited || !request.allowActive)
            return reject(PostPolicy);
        if (externalAsset || !frame.document() || !resourceRequest.url().protocolIs("https"_s)
            || !protocolHostAndPortAreEqual(resourceRequest.url(),URL { String::fromUTF8(request.url) })
            || !frame.document()->securityOrigin().isSameOriginAs(SecurityOrigin::create(resourceRequest.url()).get()))
            return reject(PostOrigin);
        if (type!=CachedResource::Type::RawResource
            || (options.mode!=FetchOptions::Mode::Cors && options.mode!=FetchOptions::Mode::SameOrigin))
            return reject(PostMode);
        if (queued>=maxResources) return reject(PostLimit);
    }
    Kind kind=child ? FrameDocument : post ? DataPost : media ? (mediaCors?MediaCorsData:MediaData) : sameData ? SameOriginData : dataRequest ? PublicData : type==CachedResource::Type::ImageResource ? WebFrame::Image :
        type==CachedResource::Type::CSSStyleSheet ? WebFrame::Style : Script;
    if (kind==WebFrame::Style && options.mode==FetchOptions::Mode::Cors
        && options.credentials!=FetchOptions::Credentials::Include)
        kind=PublicStyle;
    if (type==CachedResource::Type::Script && options.mode==FetchOptions::Mode::Cors
        && options.credentials!=FetchOptions::Credentials::Include)
        kind=PublicScript;
    bool requireCorp=!frame.isMainFrame() && !child && frame.document()
        && options.mode==FetchOptions::Mode::NoCors
        && frame.document()->crossOriginEmbedderPolicy().value==CrossOriginEmbedderPolicyValue::RequireCORP;
    if (externalAsset) {
        // A widget served by the top-level host may use a public CDN. Keep
        // public-address and MIME checks. For no-CORS requests under
        // require-corp, require explicit resource permission instead.
        if (!frame.document() || !frame.tree().parent() || !frame.tree().parent()->isMainFrame()
            || !protocolHostAndPortAreEqual(frame.document()->url(), URL { String::fromUTF8(request.url) })
            || (options.mode!=FetchOptions::Mode::NoCors &&
                (options.mode!=FetchOptions::Mode::Cors || options.credentials==FetchOptions::Credentials::Include))) {
            done(nullptr);
            return;
        }
        if (type==CachedResource::Type::Script)
            kind=requireCorp ? Script : PublicScript;
        else if (type==CachedResource::Type::CSSStyleSheet)
            kind=requireCorp ? WebFrame::Style : PublicStyle;
        else {
            done(nullptr);
            return;
        }
    }
    if ((!post && !child && !dataRequest && !mediaCors && kind!=PublicStyle && kind!=PublicScript && options.mode!=FetchOptions::Mode::NoCors) || queued>=maxResources || (!request.allowActive && ((dataRequest && !staticIcon) || (kind==Script && !request.contentPolicy[0]))) || !resourceRequest.url().protocolIs("https"_s)
        || (!post && resourceRequest.httpMethod()!="GET"_s) || (kind==Script && type!=CachedResource::Type::Script)) {
        done(nullptr);
        return;
    }
    unsigned index=queued++;
    uint32_t ticket=++nextTicket;
    pending[index]={nullptr,kind,requireCorp,{},ticket,false};
    SubresourceLoader::create(frame,resource,WTF::move(resourceRequest),options,
        [ticket,kind,requireCorp,origin=frame.document()?frame.document()->securityOrigin().toString():"null"_s,done=WTF::move(done)](RefPtr<SubresourceLoader>&& loader) mutable {
            if (!loader && kind==DataPost) widgetEvent(PostLoader);
            for(unsigned i=0;i<queued;++i)if(pending[i].ticket==ticket){
                pending[i]={loader.get(),kind,requireCorp,WTF::move(origin),ticket,true};break;
            }
            done(WTF::move(loader));
        });
}

unsigned remaining;
struct DataStream {
    RefPtr<ResourceLoader> loader;
    URL url;
    AssetReply reply{};
};
DataStream dataStreams[maxDataStreams];
unsigned dataServiced;
bool hasDataStreams(){for(const auto& stream:dataStreams)if(stream.loader)return true;return false;}
DataStream* freeDataStream(){for(auto& stream:dataStreams)if(!stream.loader)return &stream;return nullptr;}
bool finishDataChunk(DataStream& dataStream){
    RefPtr loader=dataStream.loader;
    auto info=dataStream.reply;
    if(!loader)return false;
    if(info.streamState!=3 && !loader->reachedTerminalState() && info.length)
        loader->didReceiveBuffer(SharedBuffer::create(std::span<const uint8_t>(asset,info.length)).get(),info.length,DataPayloadBytes);
    for(unsigned i=0;i<2;++i)WTF::RunLoop::cycle();
    if(info.streamState!=1){
        if(!loader->reachedTerminalState()){
            if(info.streamState==2)loader->didFinishLoading(NetworkLoadMetrics{});
            else loader->didFail(ResourceError("Wyzar"_s,1,dataStream.url,"Data stream stopped"_s));
        }
        dataStream={};
    }
    return true;
}
bool continueDataStream(DataStream& dataStream,unsigned index){
    RefPtr loader=dataStream.loader;
    if(!loader||(dataServiced&(1u<<index))||(!remaining&&!loader->reachedTerminalState()))return true;
    dataServiced|=1u<<index;
    Message next{StreamContinue,{}};
    next.paired=(dataStream.reply.streamID<<1)|unsigned(loader->reachedTerminalState());
    auto before=dataStream.reply;
    auto& info=dataStream.reply;
    if(!web_transfer(1,&next,sizeof(next))||!web_transfer(0,&info,sizeof(info))||
        info.streamState<1||info.streamState>3||!info.binary||info.length>maxResource||
        info.streamID!=before.streamID || (info.streamState!=3&&info.avType!=before.avType) || info.lengthKnown>1 || (info.streamState!=3 &&
            (info.lengthKnown!=before.lengthKnown||info.contentLength!=before.contentLength)))return false;
    if(info.length){
        bool ok=info.descriptor?web_resource(asset,info.length,info.descriptor):web_transfer(0,asset,info.length);
        if(!ok)return false;
    }
    return finishDataChunk(dataStream);
}

// A slow callback or a blocking asset load can consume a whole turn.
// Stop between tasks so the UI can present pixels and deliver new input.
// Never split a prefetched pair or interrupt an executing script.
MonotonicTime paintBy;
bool needsPaintSoon()
{
    return (reply.bytes || hasPublishedFrame) && MonotonicTime::now() >= paintBy;
}

bool drain()
{
    feedDocument();
    for(unsigned i=0;i<maxDataStreams;++i)
        if(dataStreams[i].loader&&!continueDataStream(dataStreams[i],i))return false;
    bool prefetched=false;
    unsigned rewind=maxResources;
    while (consumed<queued && remaining) {
        if(!pending[consumed].ready)break;
        if (!prefetched && needsPaintSoon()) break;
        // Module preloads can precede every stylesheet in the document.
        // Give render-blocking sheets priority without reordering scripts
        // or separating an image pair already offered to the broker.
        if (!prefetched) {
            for (unsigned i=consumed;i<queued && pending[i].ready && pending[i].loader;++i) {
                if (pending[i].kind==WebFrame::Style || pending[i].kind==PublicStyle) {
                    std::rotate(pending+consumed,pending+i,pending+i+1);
                    break;
                }
            }
        }
        // Publish the page before awaiting asynchronous documents or data.
        // A data callback may start a long download during initial loading.
        // Keep it queued for a foreground turn after the first paint.
        if (!reply.bytes && (pending[consumed].kind==FrameDocument ||
            pending[consumed].kind==PublicData || pending[consumed].kind==SameOriginData || mediaRequest(pending[consumed].kind) || pending[consumed].kind==WebFrame::Image ||
            ((pending[consumed].kind==Script||pending[consumed].kind==PublicScript)
                && mainDocument && mainDocument->frame() && mainDocument->frame()->document() && mainDocument->frame()->document()->body())))
            break;
        if((pending[consumed].kind==PublicData||pending[consumed].kind==SameOriginData||mediaRequest(pending[consumed].kind))&&!freeDataStream())break;
        --remaining;
        auto item=WTF::move(pending[consumed++]);
        auto& loader=item.loader;
        bool take=std::exchange(prefetched,false);
        bool overBudget=(item.kind==PublicScript || item.kind==Script || item.kind==WebFrame::Image || (request.boundedScripts && item.kind==PublicData) || isSheet(item.kind)) && wyzarHeapBytes()>=192ull*1024*1024;
        if (!loader || loader->reachedTerminalState() || overBudget) {
            if (item.kind==DataPost && loader) widgetEvent(PostLoader);
            if (take) {
                Message discard{item.kind,{}};
                discard.paired=3;
                if (!web_transfer(1,&discard,sizeof(discard))) return false;
            }
            if (overBudget && loader && !loader->reachedTerminalState())
                loader->didFail(ResourceError("Wyzar"_s,1,loader->request().url(),"Page memory budget"_s));
            continue;
        }
        URL url=loader->request().url();
        Message ask{item.kind,{}};
        if (item.kind==PublicData || item.kind==MediaCorsData || item.kind==PublicScript || item.kind==PublicStyle) {
            if (!asciiCopy(ask.body,sizeof(ask.body),item.origin)) return false;
        }
        // Only signal permission to send the origin. Never serialize a
        // referrer path, search query or script-provided header value.
        if (item.kind==FrameDocument && request.rateLimited) {
            URL referrer { loader->request().httpReferrer() };
            if (referrer.isValid() && protocolHostAndPortAreEqual(referrer,url)
                && protocolHostAndPortAreEqual(referrer,URL { String::fromUTF8(request.url) }))
                ask.body[0]=1;
        }
        AssetReply received{};
        auto& length=received.length;
        // This temporary vector becomes the SharedBuffer after all chunks
        // and trailing policy metadata have been checked. No second copy.
        Vector<uint8_t> extended;
        auto* payload=asset;
        auto readPayload=[&]() {
            for (unsigned done=0; done<length;) {
                if (!received.descriptor) {
                    if (length>maxScript || !web_transfer(0,payload+done,length-done)) return false;
                    break;
                }
                unsigned count=std::min(length-done,maxResource);
                if (!web_resource(payload+done,count,received.descriptor)) return false;
                done+=count;
                if (done==length) break;
                AssetReply next{};
                if (!web_transfer(1,&received.descriptor,sizeof(received.descriptor))
                    || !web_transfer(0,&next,sizeof(next)) || next.length!=length) return false;
                received.descriptor=next.descriptor;
                if(next.scrollHint)received.scrollHint=next.scrollHint;
            }
            return true;
        };
        bool addressOk=asciiCopy(ask.url,sizeof(ask.url),url.string());
        if (!addressOk && item.kind==DataPost) widgetEvent(PostAddress);
        if (addressOk) {
            // Fetch adjacent assets of the same kind in parallel.
            // Complete both in document order, even on a cache hit.
            if (take) ask.paired=2;
            else if (item.kind!=DataPost && item.kind!=SameOriginData && item.kind!=PublicData && !mediaRequest(item.kind) && item.kind!=FrameDocument && remaining && consumed<queued) {
                auto& next=pending[consumed];
                Message hint{item.kind,{}};
                hint.paired=1;
                if (next.kind==item.kind && next.loader && !next.loader->reachedTerminalState()
                    && asciiCopy(hint.url,sizeof(hint.url),next.loader->request().url().string())
                    && ((item.kind!=PublicScript && item.kind!=PublicStyle) || asciiCopy(hint.body,sizeof(hint.body),next.origin))) {
                    if (!web_transfer(1,&hint,sizeof(hint))) return false;
                    prefetched=true;
                }
            }
            Vector<uint8_t> upload;
            if (item.kind==DataPost) {
                PostInfo info{};
                auto* body=loader->request().httpBody();
                bool valid=body && asciiCopy(info.type,sizeof(info.type),loader->request().httpContentType());
                if (valid && !info.type[0])
                    memcpy(info.type,"application/octet-stream",sizeof("application/octet-stream"));
                if (valid) {
                    for (auto& part:body->elements()) {
                        auto* bytes=std::get_if<0>(&part.data);
                        if (!bytes || bytes->size()>maxPost-upload.size()) { valid=false; break; }
                        upload.appendVector(*bytes);
                    }
                }
                if (!valid || upload.isEmpty()) {
                    widgetEvent(PostBody);
                    loader->didFail(ResourceError("Wyzar"_s,1,url,"Unsupported data body"_s));
                    continue;
                }
                info.size=upload.size();
                memcpy(ask.body,&info,sizeof(info));
            }
            if (!web_transfer(1,&ask,sizeof(ask))
                || (!upload.isEmpty() && !web_transfer(1,upload.mutableSpan().data(),upload.size()))
                || !web_transfer(0,&received,sizeof(received))
                || (request.boundedScripts&&item.kind==Script ?
                    !scriptsReceived.accept(length,true) : isSheet(item.kind) ?
                    !sheets.accept(length,request.boundedScripts && item.kind==WebFrame::Style && appSheet(ask.url)) :
                    length>resourceLimit(item.kind)))
                return false;
            if(item.kind==PublicData && request.boundedScripts && length &&
                (!iconURL(ask.url)||!received.svg||received.binary||length>iconBytes))return false;
            if(length>maxScript){
                if(!received.descriptor||received.binary||received.deferred||received.streamState||
                    received.svg||received.plainText||wyzarHeapBytes()>=192ull*1024*1024||
                    !extended.tryGrow(length))return false;
                payload=extended.mutableSpan().data();
            }
            if (!readPayload()) return false;
        }
        if(received.deferred){
            if(received.deferred!=1||(item.kind!=WebFrame::Image&&item.kind!=WebFrame::Style&&item.kind!=PublicStyle)||length||received.descriptor
                ||received.streamState||received.policyBytes||received.binary||received.svg||received.plainText)
                return false;
            // Keep this loader alive and consume an already offered pair.
            // Retry postponed entries on the next foreground turn. Finished
            // entries before them are skipped through their terminal state.
            if(received.scrollHint){
                if(received.scrollHint>0x40000000u)return false;
                request.view.scroll=received.scrollHint-1;
            }
            unsigned index=consumed-1;
            pending[index]=WTF::move(item);
            rewind=std::min(rewind,index);
            remaining=prefetched?1:0;
            continue;
        }
        if (received.streamState) {
            if ((item.kind!=PublicData && item.kind!=SameOriginData && !mediaRequest(item.kind)) || prefetched || received.streamState>3
                || !received.binary || received.plainText || received.svg || received.policyBytes)
                return false;
            if(received.avType>4 || (item.requireCorp&&!received.crossOriginResource))return false;
            if(received.lengthKnown>1 || received.contentLength>64*1024*1024
                || received.streamID<2 || received.streamID>=2+maxDataStreams)return false;
            for(const auto& stream:dataStreams)if(stream.loader&&stream.reply.streamID==received.streamID)return false;
            const char* types[]={"application/octet-stream","video/mp4","audio/mp4","audio/mpeg","audio/wav"};
            auto mime=String::fromUTF8(types[received.avType]);
            ResourceResponse response(URL { url },String{mime},
                received.lengthKnown?int64_t(received.contentLength):-1,""_s);
            response.setHTTPStatusCode(200);
            response.setHTTPHeaderField(HTTPHeaderName::ContentType,mime);
            if(received.crossOriginResource)response.setHTTPHeaderField(HTTPHeaderName::CrossOriginResourcePolicy,"cross-origin"_s);
            if(received.lengthKnown)
                response.setHTTPHeaderField(HTTPHeaderName::ContentLength,String::number(received.contentLength));
            if (item.kind==PublicData||item.kind==MediaCorsData) response.setHTTPHeaderField(HTTPHeaderName::AccessControlAllowOrigin,"*"_s);
            auto ready=adoptRef(*new ResponseReady);
            loader->didReceiveResponse(WTF::move(response),[ready=ready.copyRef()] { ready->value=true; });
            while (!ready->value && !loader->reachedTerminalState()) {
                WTF::RunLoop::cycle();
                sched_yield();
            }
            auto* stream=freeDataStream();
            if(!stream)return false;
            *stream={loader,URL{url},received};
            dataServiced|=1u<<unsigned(stream-dataStreams);
            return finishDataChunk(*stream);
        }
        // Finish an already offered pair, then present pending scroll input
        // instead of waiting for the rest of this batch of downloads.
        if(received.scrollHint){
            if(received.scrollHint>0x40000000u)return false;
            request.view.scroll=received.scrollHint-1;
            remaining=prefetched?1:0;
        }
        if (item.requireCorp && !received.crossOriginResource) {
            loader->didFail(ResourceError("Wyzar"_s,1,url,"Resource policy required"_s));
            continue;
        }
        String responsePolicy;
        if (received.policyBytes) {
            if ((item.kind!=FrameDocument && item.kind!=Script && item.kind!=PublicScript)
                || received.policyBytes>=length || received.policyBytes>=8192)
                return false;
            length-=received.policyBytes;
            responsePolicy=String::fromUTF8(std::span<const uint8_t>(payload+length,received.policyBytes));
            if (responsePolicy.isEmpty()) return false;
        }
        std::span<const uint8_t> bytes(payload,length);
        if (!length) {
            loader->didFail(ResourceError("Wyzar"_s,1,url,"Resource unavailable"_s));
            continue;
        }
        String mime=item.kind==FrameDocument ? "text/html"_s : received.binary ? "application/octet-stream"_s : item.kind==PublicData && received.svg ? "image/svg+xml"_s : (item.kind==PublicData || item.kind==SameOriginData || item.kind==DataPost) ? (received.plainText ? "text/plain"_s : "application/json"_s) : item.kind==WebFrame::Image ? (received.svg ? "image/svg+xml"_s : asset[0]==255 ? "image/jpeg"_s : asset[0]=='R' ? "image/webp"_s : "image/png"_s) : (item.kind==WebFrame::Style || item.kind==PublicStyle) ? "text/css"_s : "text/javascript"_s;
        ResourceResponse response(WTF::move(url),WTF::move(mime),length,"UTF-8"_s);
        if (item.kind==FrameDocument && received.frameStatus!=200 && received.frameStatus!=400)
            return false;
        response.setHTTPStatusCode(item.kind==FrameDocument ? received.frameStatus : 200);
        response.setHTTPHeaderField(HTTPHeaderName::ContentType,response.mimeType());
        if (received.requireCorp && item.kind==FrameDocument)
            response.setHTTPHeaderField(HTTPHeaderName::CrossOriginEmbedderPolicy,"require-corp"_s);
        if (received.crossOriginResource)
            response.setHTTPHeaderField(HTTPHeaderName::CrossOriginResourcePolicy,"cross-origin"_s);
        if (!responsePolicy.isEmpty())
            response.setHTTPHeaderField(HTTPHeaderName::ContentSecurityPolicy,responsePolicy);
        if (item.kind==PublicData || item.kind==PublicStyle || item.kind==PublicScript)
            response.setHTTPHeaderField(HTTPHeaderName::AccessControlAllowOrigin,"*"_s);
        // This one-shot source can exceed the entire reusable cache.
        // A live client already holds the loader and its script. Let that
        // client and WebCore's normal decoded-data timer own it instead of
        // repeatedly pruning and decoding the source on image arrivals.
        // Re-fetches still require a fresh grant and document budget.
        if(item.kind==Script && request.boundedScripts && length>maxScript){
            if(auto* resource=loader->cachedResource();resource && resource->inCache()
                && resource->type()==CachedResource::Type::Script)
                MemoryCache::singleton().remove(*resource);
        }
        if(!extended.isEmpty())extended.shrink(length);
        auto buffer=extended.isEmpty()?SharedBuffer::create(bytes):SharedBuffer::create(WTF::move(extended));
        loader->didReceiveResponse(WTF::move(response),[loader,buffer,length] {
            if (!loader->reachedTerminalState())
                loader->didReceiveBuffer(buffer.get(),length,DataPayloadWholeResource);
            if (!loader->reachedTerminalState())
                loader->didFinishLoading(NetworkLoadMetrics { });
        });
    }
    consumed=std::min(consumed,rewind);
    return true;
}

bool paint(Document* document, LocalFrameView* view, bool focused)
{
    FrameSample sample{};
    auto phase=MonotonicTime::now();
    sample.ms[1]=std::max(0.0,(phase-turnStart).milliseconds());
    auto elapsed=[&](unsigned index){
        auto now=MonotonicTime::now();
        sample.ms[index]+=std::max(0.0,(now-phase).milliseconds());
        phase=now;
    };
    auto report=[&]{
        if(!request.view.profile)return true;
        static MonotonicTime last;
        auto now=MonotonicTime::now();
        if(now-last<100_ms)return true;
        last=now;
        sample.ms[0]=std::max(0.0,(now-turnStart).milliseconds());
        Message message{PerformanceSample,{}};
        memcpy(message.body,&sample,sizeof(sample));
        return !!web_transfer(1,&message,sizeof(message));
    };
    if (!flushConsole()) return false;
    if (auto form=request.allowActive && !request.rateLimited && reply.bytes ? wyzarTakeForm() : std::nullopt; form
        && form->httpBody() && form->httpContentType()=="application/x-www-form-urlencoded"_s
        && protocolHostAndPortAreEqual(form->url(),URL { String::fromUTF8(request.url) })) {
        bool bytesOnly=true;
        unsigned size=0;
        for (auto& part:form->httpBody()->elements()) {
            auto* bytes=std::get_if<0>(&part.data);
            if (!bytes || bytes->size()>sizeof(Message::body)-1-size) {bytesOnly=false;break;}
            size+=bytes->size();
        }
        Message message{AutoFormPost,{}};
        if (bytesOnly && asciiCopy(message.url,sizeof(message.url),form->url().string())
            && asciiCopy(message.body,sizeof(message.body),form->httpBody()->flattenToString()))
            return web_transfer(1,&message,sizeof(message));
    }
    static uint32_t lastFrame;
    bool repeat=reply.bytes;
    hasPublishedFrame|=repeat;
    bool moved=repeat && (reply.scroll!=request.view.scroll || reply.columns!=request.view.columns || reply.rows!=request.view.rows);
    char title[sizeof(reply.title)]{};
    const auto& navigation=wyzarRequestedNavigation();
    bool waitingDocument=mainDocument && mainStreaming && mainOffset==mainLength && consumed==queued && !hasDataStreams() && !wyzarMediaNeedsTick();
    // A clean surface can still have scheduled rendering, timers or
    // idle work. Advise the UI on quiet turns only. Its bounded poll
    // budget is independent of resource and worker turn deadlines.
    auto wantsTick=[&] {
        if(!request.boundedScripts || request.streaming || request.rateLimited ||
            !document->page() || consumed<queued || mainDocument)return false;
        if(document->hasPendingIdleCallback() || document->page()->nextRenderingUpdateTimestamp())return true;
        auto next=document->windowEventLoop().nextTimerFireTime();
        return next && *next<=MonotonicTime::now()+100_ms;
    };
    bool more=consumed<queued || bool(mainDocument) || hasDataStreams() || wyzarMediaNeedsTick();
    if(repeat && !moved && (!mainDocument||waitingDocument) && reply.more==more && !wyzarNeedsPaint()
        && !document->needsStyleRecalc() && !view->needsLayout()
        && !request.view.clickX && !request.view.released && !request.view.keys[0]
        && focused==bool(reply.textFocus) && reply.progress==wyzarPageProgress()
        && (!navigation.isValid() || navigation==document->url())
        && asciiCopy(title,sizeof(title),document->title()) && !strcmp(title,reply.title)){
        Message unchanged{Unchanged,{}};
        unchanged.paired=waitingDocument ? 1 : wantsTick() ? 2 : 0;
        elapsed(6);
        return report() && web_transfer(1,&unchanged,sizeof(unchanged));
    }
    reply={};
    reply.textFocus=focused;
    auto viewport=request.view;
    // Run layout observations against the actual guest viewport. Any
    // callback can mutate the document or retire the view.
    if ((view->size()!=IntSize(int(viewport.columns),int(viewport.rows)) &&
        !wyzarResizePage({ int(viewport.columns), int(viewport.rows) })) || document->view()!=view)
        return false;
    document->updateLayoutIgnorePendingStylesheets();
    document->runResizeSteps();
    if (document->view()!=view || !document->page()) return false;
    document->updateResizeObservations(*document->page());
    if (document->view()!=view) return false;
    document->updateLayoutIgnorePendingStylesheets();
    elapsed(2);
    if (!drain()) return false;
    elapsed(3);
    document->updateLayoutIgnorePendingStylesheets();
    reply.rows=viewport.rows;
    reply.columns=viewport.columns;
    reply.total=std::max<int>(view->contentsHeight(),reply.rows);
    IntPoint position(0,std::min(request.view.scroll,reply.total-reply.rows));
    if (view->scrollPosition()!=position)
        view->setScrollPosition(position);
    document->runScrollSteps();
    if (document->view()!=view) return false;
    document->updateLayoutIgnorePendingStylesheets();
    if(request.boundedScripts && document->page() && document->hasResizeObservers()){
        document->updateResizeObservations(*document->page());
        if(document->view()!=view)return false;
    }
    document->updateIntersectionObservers();
    if (document->view()!=view) return false;
    // Scroll handlers and observer callbacks can change the document height.
    reply.total=std::max<int>(view->contentsHeight(),reply.rows);
    reply.scroll=std::clamp(view->scrollPosition().y(),0,int(reply.total-reply.rows));
    if (!asciiCopy(reply.title,sizeof(reply.title),document->title()))
        reply.title[0]=0;
    elapsed(2);
    // Link bounding boxes can extend under a sticky search field.
    // Keep the visible field in WebCore's pointer path. Check the overlap
    // with hit testing so hidden inputs cannot suppress unrelated links.
    RefPtr<HTMLInputElement> searchInput;
    FloatRect searchBox;
    if(request.boundedScripts && reply.scroll){
        auto found=document->querySelector("input[name=search_query]"_s);
        if(!found.hasException())searchInput=dynamicDowncast<HTMLInputElement>(found.releaseReturnValue());
        if(searchInput){
            searchBox=searchInput->boundingClientRect();
            searchBox.intersect(FloatRect(0,0,reply.columns,reply.rows));
        }
    }
    auto result = document->querySelectorAll("a[href]"_s);
    if (result.hasException())
        return false;
    auto nodes = result.releaseReturnValue();
    for (unsigned i=0; i<nodes->length() && reply.count<maxLinks; ++i) {
        auto* anchor = dynamicDowncast<HTMLAnchorElement>(nodes->item(i));
        if (!anchor)
            continue;
        auto rect = anchor->boundingClientRect();
        rect.intersect(FloatRect(0,0,reply.columns,reply.rows));
        if (rect.isEmpty())
            continue;
        if(searchInput&&rect.intersects(searchBox)){
            auto center=intersection(rect,searchBox).center();
            RefPtr above=document->elementFromPoint(center.x(),center.y());
            if(above.get()==searchInput.get()){
                rect.intersect(FloatRect(0,searchBox.maxY(),reply.columns,reply.rows));
                if(rect.isEmpty())continue;
            }
        }
        auto& link = reply.links[reply.count];
        auto href=anchor->href();
        if (!href.protocolIs("https"_s) || !asciiCopy(link.href,sizeof(link.href),href.string()))
            continue;
        link.left=rect.x();link.top=rect.y();link.right=rect.maxX();link.bottom=rect.maxY();
        if (link.left<link.right && link.top<link.bottom)
            ++reply.count;
    }
    elapsed(4);
    const auto& target = wyzarRequestedNavigation();
    if (target.isValid() && target != document->url()
        && !asciiCopy(reply.requested,sizeof(reply.requested),target.string()))
        reply.requested[0]=0;
    if (request.search && reply.requested[0])
        memcpy(reply.searchCookie,searchCookie,sizeof(searchCookie));
    reply.version=magic;
    reply.more=consumed<queued || bool(mainDocument) || hasDataStreams() || wyzarMediaNeedsTick();
    reply.progress=wyzarPageProgress();
    // Timers, observers and hit testing still run. If the drawing area has
    // no pending work, reuse the last published frame for quiet ticks.
    // Fixture mode validates each changed raster against a full repaint.
    static uint32_t lastMetadata;
    auto metadata=crc32(0,reinterpret_cast<const uint8_t*>(&reply),sizeof(reply));
    if (repeat && !moved && !viewport.clickX && !viewport.released && !viewport.keys[0]
        && metadata==lastMetadata && !wyzarNeedsPaint()) {
        Message unchanged{Unchanged,{}};
        unchanged.paired=wantsTick()?2:0;
        reply.bytes=1;
        elapsed(6);
        return report() && web_transfer(1,&unchanged,sizeof(unchanged));
    }
    lastMetadata=metadata;
    elapsed(6);
    struct PaintBuffer {
        uint32_t* data;
        unsigned bytes;
        ~PaintBuffer(){if(data)web_release_frame(data,bytes);}
    } framePixels{nullptr,reply.columns*reply.rows*4};
    // Keep one writable raster backing. Published frames are independent,
    // immutable copies, so later damage and scroll blits cannot alter them.
    auto* pixels=fallbackPixels;
    auto* surface = cairo_image_surface_create_for_data(reinterpret_cast<unsigned char*>(pixels),
        CAIRO_FORMAT_ARGB32,reply.columns,reply.rows,reply.columns*4);
    {
        GraphicsContextCairo context(surface);
        view->setPaintBehavior(PaintBehavior::ForceSynchronousImageDecode);
        if (!wyzarPaintPage(context,IntRect(0,0,reply.columns,reply.rows))) {
            cairo_surface_destroy(surface);
            return false;
        }
    }
    cairo_surface_flush(surface);
    bool painted = !cairo_surface_status(surface);
    cairo_surface_destroy(surface);
    if (!painted) return false;
    elapsed(5);
    auto work=wyzarRasterWork();
    sample.rasterPercent=uint32_t(work);sample.scrollCopies=work>>32;
    auto blur=wyzarBlurCacheStats();sample.blurHits=blur>>32;sample.blurMisses=uint32_t(blur);
    if(viewport.profile==2){
        framePixels.data=web_allocate_frame(reply.columns,reply.rows);
        if(!framePixels.data)return false;
        auto* reference=cairo_image_surface_create_for_data(reinterpret_cast<unsigned char*>(framePixels.data),
            CAIRO_FORMAT_ARGB32,reply.columns,reply.rows,reply.columns*4);
        bool ok;
        {
            GraphicsContextCairo context(reference);
            wyzarSetBlurMemoDisabled(true);
            ok=wyzarPaintFullPage(context,IntRect(0,0,reply.columns,reply.rows));
            wyzarSetBlurMemoDisabled(request.disableBlurMemo);
        }
        cairo_surface_flush(reference);
        ok=ok&&!cairo_surface_status(reference)&&!memcmp(pixels,framePixels.data,framePixels.bytes);
        cairo_surface_destroy(reference);
        if(!ok){
            wyzarConsole(true,2,0,0,document->url().string(),"Raster cache differs from a full repaint"_s);
            flushConsole();
            return false;
        }
    }
    // A scroll or resize already requires publication. Avoid reading the
    // whole viewport back and seed the comparison on the next still frame.
    static bool comparable;
    auto checksum=moved ? 0 : crc32(metadata,reinterpret_cast<const uint8_t*>(pixels),framePixels.bytes);
    bool identical=!moved && comparable && lastFrame==checksum;
    comparable=!moved;
    if (repeat && identical) {
        Message unchanged{Unchanged,{}};
        unchanged.paired=wantsTick()?2:0;
        reply.bytes=1;
        elapsed(6);
        return report() && web_transfer(1,&unchanged,sizeof(unchanged));
    }
    lastFrame=checksum;
    elapsed(6);
    if(!report())return false;
    if(!framePixels.data)framePixels.data=web_allocate_frame(reply.columns,reply.rows);
    if(framePixels.data)memcpy(framePixels.data,pixels,framePixels.bytes);
    if (framePixels.data && web_publish(framePixels.data,reply.columns,reply.rows)) {
        framePixels.data=nullptr;
        reply.bytes=reply.columns*reply.rows*4;
        Message ready{SurfaceReady,{}};
        if (!reply.valid()) return false;
        ready.paired=web_offer_reply(&reply,sizeof(reply));
        return web_transfer(1,&ready,sizeof(ready)) && (ready.paired || web_transfer(1,&reply,sizeof(reply)));
    }
    uLongf size=sizeof(compressed);
    if (compress2(compressed,&size,reinterpret_cast<const uint8_t*>(pixels),reply.columns*reply.rows*4,Z_BEST_SPEED)!=Z_OK)
        return false;
    reply.bytes=size;
    Message message{Paint,{}};
    return reply.valid() && web_transfer(1,&message,sizeof(message)) &&
        web_transfer(1,&reply,sizeof(reply)) && web_transfer(1,compressed,reply.bytes);
}

class Submission final : public EventListener {
public:
    Submission() : EventListener(CPPEventListenerType) { }
    RefPtr<SubmitEvent> event;
    void handleEvent(ScriptExecutionContext&, Event& current) final
    {
        if (current.isTrusted()) event=dynamicDowncast<SubmitEvent>(current);
    }
};

// Only explicit user actions can request navigation. The broker checks
// origin and user input independently before starting a top-level form submission.
bool submitSearch(Document& document, HTMLFormControlElement& control, bool button)
{
    RefPtr form=control.form();
    if (!form || !document.isTopDocument() || &control.document()!=&document || !request.allowActive) return false;
    auto listener=adoptRef(*new Submission);
    form->addEventListener(eventNames().submitEvent,listener.copyRef());
    if (button) control.click();
    else form->submitIfPossible(nullptr);
    form->removeEventListener(eventNames().submitEvent,listener.get(),{});
    if (!listener->event || listener->event->defaultPrevented() || !form->isConnected()
        || (form->method()!="get"_s && !form->isMethodPost()) || control.form()!=form.get())
        return false;
    if (button && (control.hasAttribute(HTMLNames::formactionAttr) || control.hasAttribute(HTMLNames::formmethodAttr) || control.hasAttribute(HTMLNames::formenctypeAttr)))
        return false;
    // An encoding declaration is not a navigation or form policy. Keep
    // rejecting CSP, refresh and unknown directives, even for GET forms.
    auto sensitive=document.querySelector("input[type=password],input[type=file],meta[http-equiv]:not([http-equiv='content-type' i])"_s);
    if (sensitive.hasException() || sensitive.releaseReturnValue()) return false;
    URL target {document.url(),form->action()};
    if (!protocolHostAndPortAreEqual(target,document.url())) return false;
    auto result=DOMFormData::create(document,form.get(),button ? &control : nullptr);
    if (result.hasException()) return false;
    auto data=result.releaseReturnValue();
    String encoded=FormData::create(data.get())->flattenToString();
    Message message{FormGet,{}};
    if (form->isMethodPost()) {
        if (form->enctype()!="application/x-www-form-urlencoded"_s || !asciiCopy(message.body,sizeof(message.body),encoded))
            return false;
        message.kind=FormPost;
    } else target.setQuery(encoded);
    return asciiCopy(message.url,sizeof(message.url),target.string()) && web_transfer(1,&message,sizeof(message));
}

// Retain the physical click requirement. Do not follow a script moving
// focus or turning an active text field into a different kind of input.
bool supportedInput(const HTMLInputElement& input)
{
    return input.isText() || input.isSearchField()
        || (input.isEmailField() && !input.multiple() && input.document().isTopDocument());
}
bool editableField(Document& document, HTMLTextFormControlElement& field)
{
    if(!field.isConnected() || &field.document()!=&document || document.focusedElement()!=&field
        || field.isDisabledFormControl() || field.hasAttribute(HTMLNames::readonlyAttr))return false;
    auto* input=dynamicDowncast<HTMLInputElement>(&field);
    return input?supportedInput(*input):is<HTMLTextAreaElement>(field);
}
bool editField(Document& document, HTMLTextFormControlElement& field, uint8_t key)
{
    if (!editableField(document,field))return false;
    auto* input=dynamicDowncast<HTMLInputElement>(&field);
    bool email=input && input->isEmailField();
    // A browser shortcut for a user-entered query. No form serialization,
    // untrusted action URL, hidden fields, API or script-driven submission.
    if (key==13 && !email && request.view.typed[0] && request.boundedScripts && document.isTopDocument()
        && document.focusedElement()==&field && is<HTMLInputElement>(field)
        && document.url()==URL {String::fromUTF8(request.url)}
        && document.url().host()=="www.youtube.com"_s
        && (field.getAttribute(HTMLNames::nameAttr)=="search_query"_s
            || field.getAttribute(HTMLNames::roleAttr)=="combobox"_s)) {
        auto meta=document.querySelector("meta[http-equiv='content-security-policy' i]"_s);
        Message query{QueryEnter,{}};
        auto current=field.value();
        if(!meta.hasException() && !meta.releaseReturnValue() && !current->isEmpty()
            && current->length()<=128 && asciiCopy(query.body,sizeof(query.body),*current.operator->())
            && !strcmp(query.body,request.view.typed))
            return web_transfer(1,&query,sizeof(query));
    }
    KeyboardEvent::Init init{};
    init.bubbles=true;
    init.cancelable=true;
    init.key=key==13?"Enter"_s:key==8?"Backspace"_s:key==1?"ArrowLeft"_s:key==2?"ArrowRight"_s:String::fromUTF8(std::span<const uint8_t>(&key,1));
    auto down=KeyboardEvent::create(eventNames().keydownEvent,init);
    field.dispatchEvent(down);
    if (!down->defaultPrevented() && editableField(document,field)
        && (!input || email==input->isEmailField())) {
        unsigned start=field.selectionStart(), end=field.selectionEnd(), size=field.value()->length();
        if(key==13 && input && !email)return submitSearch(document,field,false);
        if(start>end || end>size)return false;
        if (key==3) field.setSelectionRange(0,size);
        else if (key==1 || key==2) {
            unsigned at=key==1 ? start-(start==end && start) : end+(start==end && end<size);
            field.setSelectionRange(at,at);
        } else if(email){
            // Email controls deliberately do not expose setRangeText
            // to DOM bindings. Route physical edits through WebCore's
            // editor so beforeinput, validation and cancellation work.
            RefPtr frame=document.frame();
            int limit=field.maxLength();
            if(frame && key==8 && (start||end))
                frame->editor().deleteWithDirection(SelectionDirection::Backward,TextGranularity::CharacterGranularity,false,true);
            else if(frame && key>=32 && key<=126 && size-(end-start)<4096
                && (limit<0 || size-(end-start)<unsigned(limit)))
                frame->editor().insertText(init.key,down.ptr());
        } else if (key!=8 || start || end) {
            if (key==8 && start==end) --start;
            String replacement=key==8?emptyString():key==13?String("\n"_s):init.key;
            int limit=field.maxLength();
            if ((key==8 || (size-(end-start)<4096 && (limit<0 || size-(end-start)<unsigned(limit))))
                && !field.setRangeText(replacement,start,end,"end"_s).hasException())
                field.dispatchInputEvent();
        }
    }
    field.dispatchEvent(KeyboardEvent::create(eventNames().keyupEvent,init));
    return false;
}

Document* storageOwner;
class PageStore final : public StorageArea {
    bool local;
    Store& store;
    unsigned find(const String& key)
    {
        for (unsigned i=0;i<store.count;++i) {
            auto& entry=store.items[i];
            if (key==String(std::span<const char16_t>(entry.key,entry.keys))) return i;
        }
        return store.count;
    }
    void publish()
    {
        // A policy-constrained document gets only process-local scratch
        // storage. Never publish its values into the tab or profile.
        if (!request.allowActive || request.rateLimited) return;
        Message message{local ? LocalStore : SessionStore,{}};
        memcpy(message.url,&store,sizeof(store));
        web_transfer(1,&message,sizeof(message));
    }
public:
    explicit PageStore(bool isLocal) : local(isLocal), store(isLocal?request.local:request.session) { }
    unsigned length() final { return store.count; }
    String key(unsigned i) final {
        if(i>=store.count)return {};
        auto& e=store.items[i];
        return String(std::span<const char16_t>(e.key,e.keys));
    }
    String item(const String& name) final {
        unsigned i=find(name);
        if(i==store.count)return {};
        auto& e=store.items[i];
        return String(std::span<const char16_t>(e.value,e.values));
    }
    bool contains(const String& name) final {return find(name)<store.count;}
    void setItem(LocalFrame&,const String& name,const String& value,bool& quota) final {
        unsigned i=find(name);
        if(i>=6||name.length()>32||value.length()>92){quota=true;return;}
        if(i==store.count)++store.count;
        auto& e=store.items[i];
        e={};
        e.keys=name.length();
        e.values=value.length();
        for(unsigned j=0;j<e.keys;++j)e.key[j]=name[j];
        for(unsigned j=0;j<e.values;++j)e.value[j]=value[j];
        publish();
    }
    void removeItem(LocalFrame&,const String& name) final {
        unsigned i=find(name);
        if(i>=store.count)return;
        for(;i+1<store.count;++i)store.items[i]=store.items[i+1];
        store.items[--store.count]={};
        publish();
    }
    void clear(LocalFrame&) final {store={};publish();}
    StorageType storageType() const final {return local?StorageType::Local:StorageType::Session;}
    size_t memoryBytesUsedByCache() final {return sizeof(Store);}
};

class ViewMouseEvent final : public PlatformMouseEvent {
public:
    ViewMouseEvent(int x, int y, bool down)
        : PlatformMouseEvent(DoublePoint(x,y),DoublePoint(x,y),MouseButton::Left,
            down ? PlatformEvent::Type::MousePressed : PlatformEvent::Type::MouseReleased,
            1,{},MonotonicTime::now(),0,SyntheticClickType::NoTap,MouseEventInputSource::UserDriven)
    {
        m_buttons=down ? 1 : 0;
    }
};

bool loadPage()
{
    URL url { String::fromUTF8(request.url) };
    if (!url.isValid() || !url.protocolIs("https"_s))
        return pageFailure(__LINE__);
    bool scripts=request.allowActive || request.contentPolicy[0];
    RefPtr page = wyzarCreatePage(request.view.columns, request.view.rows, scripts, request.rateLimited);
    if (!page)
        return pageFailure(__LINE__);
    // This ephemeral guest has no service worker registration store.
    page->settings().setServiceWorkersEnabled(false);
    if(request.boundedScripts){
        // This process only has WebCore's dummy CacheStorage provider.
        // Its foreground tick does service bounded idle callbacks.
        page->settings().setCacheAPIEnabled(false);
        page->settings().setRequestIdleCallbackEnabled(true);
    }
    page->settings().setSuppressesIncrementalRendering(false);
    page->settings().setCrossOriginEmbedderPolicyEnabled(true);
    page->settings().setScriptEnabled(scripts);
    // Fetch modules on demand so hints cannot exhaust the request budget.
    page->settings().setLinkPreloadEnabled(false);
    page->settings().setLinkPrefetchEnabled(false);
    if (!request.allowActive || request.rateLimited) {
        request.local={};
        request.session={};
    }
    page->settings().setLocalStorageEnabled(scripts);
    page->settings().setSessionStorageEnabled(scripts);
    // Layout, scroll and intersection observers run before every changed
    // viewport, so offscreen lazy images can wait until they are needed.
    page->settings().setLazyImageLoadingEnabled(true);
    page->settings().setLargeImageAsyncDecodingEnabled(false);
    page->settings().setAnimatedImageAsyncDecodingEnabled(false);
    page->settings().setImagesEnabled(true);
    page->settings().setLoadsImagesAutomatically(true);
    guestLoad=enqueue;
    page->settings().setAcceleratedCompositingEnabled(false);
    page->setMediaVolume(1);
    page->setCanStartMedia(true);
    page->settings().setAllowsInlineMediaPlayback(true);
    page->settings().setMediaEnabled(true);
    page->settings().setRequestVideoFrameCallbackEnabled(true);
    page->settings().setMediaPlaybackEnabled(true);
    page->settings().setMediaPreloadingEnabled(!request.boundedScripts);
    page->settings().setRequiresUserGestureForAudioPlayback(true);
    page->settings().setRequiresUserGestureForVideoPlayback(false);
    page->settings().setRequiresUserGestureToLoadVideo(false);
    RefPtr frame = page->localMainFrame();
    if (!frame)
        return pageFailure(__LINE__);
    remaining = 4;
    if (!wyzarNavigate(url))
        return pageFailure(__LINE__);
    auto end = MonotonicTime::now() + 20_s;
    do {
        sched_yield();
        compactPending();
        WTF::RunLoop::cycle();
        remaining=2;
        if (!drain())
            return pageFailure(__LINE__);
        if (frame->document() && frame->document()->url() == url && frame->document()->body())
            break;
    } while (MonotonicTime::now() < end);
    if (!frame->view() || !frame->document() || frame->document()->url() != url)
        return pageFailure(__LINE__);
    Ref view { *frame->view() };
    view->setCanHaveScrollbars(false);
    auto firstPaintBy=MonotonicTime::now()+150_ms;
    for(unsigned i=0;i<8 && MonotonicTime::now()<firstPaintBy;++i){
        remaining=2;
        if(!drain())return pageFailure(__LINE__);
        WTF::RunLoop::cycle();
        if(consumed>=queued)break;
    }
    remaining=0;
    RefPtr document = frame->document();
    if (!document || !is<HTMLDocument>(*document) || !document->body())
        return pageFailure(__LINE__);
    document->updateLayoutIgnorePendingStylesheets();
    if (!document->renderView() || frame->view() != view.ptr())
        return pageFailure(__LINE__);
    RefPtr<HTMLTextFormControlElement> field;
    RefPtr<HTMLIFrameElement> pressedFrame;
    bool pointerDown=false;
    auto observer=adoptRef(*new FrameObserver);
    bool resumeAnimations=false;
    do {
        turnStart=MonotonicTime::now();
        dataServiced=0;
        compactPending();
        auto input=request.view;
        // Bound stylesheet and script batches on large pages too. Leave enough
        // time for a paired download, layout and paint before the turn expires.
        paintBy=MonotonicTime::now()+(request.rateLimited ? 50_ms : 1500_ms);
        // Don't wait for another batch of network requests to show input.
        // Resume outstanding work on the next stationary turn.
        bool stationary=reply.bytes && input.columns==reply.columns && input.rows==reply.rows
            && input.scroll==reply.scroll && !input.clickX && !input.released && !input.keys[0];
        // Navigation and first paint share one resource budget. Refilling
        // here used to hold the first frame for up to eight responses.
        if (reply.bytes)
            remaining=stationary ? 4 : 0;
        if (input.clickX && input.clickY && input.clickX<=input.columns && input.clickY<=input.rows) {
            RefPtr target=document->elementFromPoint(input.clickX-1,input.clickY-1);
            // WebCore routes the physical press through the main view, including
            // child hit testing, focus, pointer events and default actions.
            pressedFrame=dynamicDowncast<HTMLIFrameElement>(target.get());
            if (pressedFrame) widgetEvent(FramePress);
            pointerDown=true;
            field=nullptr;
            frame->eventHandler().handleMousePressEvent(ViewMouseEvent(input.clickX-1,input.clickY-1,true));
            if (frame->document()!=document.get() || !frame->view()) return pageFailure(__LINE__);
        }
        if (input.released && pointerDown) {
            if (pressedFrame) widgetEvent(FrameRelease);
            frame->eventHandler().handleMouseReleaseEvent(ViewMouseEvent(input.releaseX,input.releaseY,false));
            pointerDown=false;
            if (frame->document()!=document.get() || !frame->view()) return pageFailure(__LINE__);
        }
        if (input.clickX || input.released) {
            RefPtr<Document> owner=pressedFrame ? pressedFrame->contentDocument() : document.get();
            auto* focused=owner ? owner->focusedElement() : nullptr;
            auto* text=dynamicDowncast<HTMLInputElement>(focused);
            if (is<HTMLTextAreaElement>(focused) || (text && supportedInput(*text)))
                field=dynamicDowncast<HTMLTextFormControlElement>(focused);
            if (input.released) pressedFrame=nullptr;
        }
        for (auto key:input.keys) {
            if (!key || !field) break;
            if (!field->document().view() || field->document().page()!=document->page()) {
                field=nullptr;
                break;
            }
            if (editField(field->document(),*field,key)) return true;
        }
        // Publish the actual pressed/clicked state before a queued timer or
        // message handler gets a chance to monopolize this IPC turn. Input
        // already has a zero resource budget. The next tick services tasks.
        if (request.rateLimited && (input.clickX || input.released)) {
            // The handler may have dirtied only the child document. Layout
            // of the main document alone leaves the old child pixels intact.
            if (frame->document()!=document.get() || frame->view()!=view.ptr()) return pageFailure(__LINE__);
            view->updateLayoutAndStyleIfNeededRecursive();
            if (frame->document()!=document.get() || frame->view()!=view.ptr()
                || !paint(document.get(),view.ptr(),field && editableField(field->document(),*field))) return pageFailure(__LINE__);
            continue;
        }
        // The UI supplies a foreground tick even when the viewport is
        // stationary. Limit each turn so IPC and navigation can progress.
        sched_yield();
        if (!resumeAnimations) {
            for (unsigned i=0;i<4 && !needsPaintSoon();++i) {
                WTF::RunLoop::cycle();
                if (!drain()) return pageFailure(__LINE__);
            }
        }
        if (frame->document()!=document.get()) return pageFailure(__LINE__);
        // Give deferred animation callbacks priority on the following turn.
        // paint() clears reply before its final drain, so freeze the resource
        // budget explicitly when presenting an expensive turn.
        resumeAnimations=!resumeAnimations && needsPaintSoon();
        if (resumeAnimations) {
            remaining=0;
            if (!request.view.valid() || frame->view()!=view.ptr()
                || !paint(document.get(),view.ptr(),field && editableField(field->document(),*field))) return pageFailure(__LINE__);
            continue;
        }
        // Advance CSS transitions and Web Animations before script callbacks.
        // A finished animation can reveal content or fire a DOM event.
        if(request.boundedScripts){
            // The software port has no compositing display link. Use
            // WebCore's self-contained frame sequence for app pages,
            // including reveal, media queries, content visibility and
            // observation delivery even on a clean backing store.
            page->isolatedUpdateRendering();
            if(frame->document()!=document.get() || frame->view()!=view.ptr() ||
                document->page()!=page.get())return pageFailure(__LINE__);
        } else {
            document->updateAnimationsAndSendEvents();
            if (frame->document()!=document.get()) return pageFailure(__LINE__);
            document->serviceRequestAnimationFrameCallbacks();
            // Child views share the foreground clock. Snapshot references
            // because animation callbacks can remove or replace frames.
            Vector<RefPtr<Document>> children;
            for (auto* child=frame->tree().firstChild(); child; child=child->tree().nextSibling()) {
                auto* local=dynamicDowncast<LocalFrame>(child);
                if (local && local->document() && local->document()->url().protocolIs("https"_s))
                    children.append(local->document());
            }
            for (auto& child:children) {
                if (!child->view() || child->page()!=page.get()) continue;
                if (request.rateLimited && child->window()) {
                    AddEventListenerOptions options;
                    options.capture=true;
                    options.passive=true;
                    auto& names=eventNames();
                    for (auto* name:{&names.clickEvent,&names.errorEvent,&names.unhandledrejectionEvent,
                            &names.securitypolicyviolationEvent,&names.messageerrorEvent})
                        child->window()->addEventListener(*name,observer.copyRef(),options);
                }
                child->updateAnimationsAndSendEvents();
                if (child->view() && child->page()==page.get())
                    child->serviceRequestAnimationFrameCallbacks();
            }
            wyzarMediaTick();
            document->serviceRequestVideoFrameCallbacks();
            for(auto& child:children)
                if(child->view()&&child->page()==page.get())child->serviceRequestVideoFrameCallbacks();
        }
        // A foreground renderer has no compositor-driven idle notification.
        // Let WebCore decide if a pending callback fits before the next paint.
        if(stationary && request.boundedScripts && !needsPaintSoon() && document->hasPendingIdleCallback()
            && frame->document()==document.get() && frame->view()==view.ptr())
            document->windowEventLoop().opportunisticallyRunIdleCallbacks(paintBy);
        if (needsPaintSoon()) remaining=0;
        if (!request.view.valid() || frame->document()!=document.get() || frame->view()!=view.ptr()
            || !paint(document.get(),view.ptr(),field && editableField(field->document(),*field)))
            return pageFailure(__LINE__);
    } while (web_transfer(0,&request.view,sizeof(request.view)));
    return true;
}
}

extern "C" int64_t wyzarMediaAudio(uint32_t source,unsigned operation,const int16_t* pcm,unsigned bytes){
    WebFrame::Message message{WebFrame::AudioPacket,{}};
    WebFrame::AudioPacketInfo info{source,operation,bytes};
    if(!source||bytes>WebFrame::maxAudioPacket||(bytes&3))return -1;
    memcpy(message.body,&info,sizeof(info));
    int64_t result=-1;
    if(!web_transfer(1,&message,sizeof(message))||(bytes&&!web_transfer(1,const_cast<int16_t*>(pcm),bytes))
        ||!web_transfer(0,&result,sizeof(result)))return -1;
    return result;
}

bool wyzarScrollBacking(const WebCore::IntRect& input,const WebCore::IntSize& delta,const WebCore::IntSize& size)
{
    if(size.width()<=0||size.height()<=0||unsigned(size.width())>WebFrame::width||unsigned(size.height())>WebFrame::height)
        return false;
    auto area=intersection(input,IntRect(IntPoint{},size));
    if(area.isEmpty())return true;
    int dx=delta.width(),dy=delta.height();
    if(dx<=-area.width()||dx>=area.width()||dy<=-area.height()||dy>=area.height())return false;
    auto destination=area;destination.move(delta);destination.intersect(area);
    int first=dy>0?destination.maxY()-1:destination.y();
    int end=dy>0?destination.y()-1:destination.maxY();
    for(int y=first;y!=end;y+=dy>0?-1:1)
        memmove(fallbackPixels+y*size.width()+destination.x(),
            fallbackPixels+(y-dy)*size.width()+destination.x()-dx,destination.width()*4);
    return true;
}

namespace WebCore {
// Rate-limited documents have no DOM cookie jar. The search handoff
// is limited to the original top document.
ExceptionOr<String> originalCookie(Document*) asm("__real__ZN7WebCore8Document6cookieEv");
ExceptionOr<void> originalSetCookie(Document*, const String&) asm("__real__ZN7WebCore8Document9setCookieERKN3WTF6StringE");
ExceptionOr<String> readSearchCookie(Document*) asm("__wrap__ZN7WebCore8Document6cookieEv");
ExceptionOr<void> writeSearchCookie(Document*, const String&) asm("__wrap__ZN7WebCore8Document9setCookieERKN3WTF6StringE");
ExceptionOr<String> readSearchCookie(Document* doc)
{
    if (request.rateLimited) return String { emptyString() };
    if (!searchDocument(doc)) return originalCookie(doc);
    auto value=String::fromUTF8(searchCookie);
    return value.substring(0,value.find(';'));
}
ExceptionOr<void> writeSearchCookie(Document* doc,const String& value)
{
    if (request.rateLimited) return {};
    if (!searchDocument(doc)) return originalSetCookie(doc,value);
    char next[sizeof(searchCookie)]{};
    if (asciiCopy(next,sizeof(next),value))
        memcpy(searchCookie,next,sizeof(next));
    return {};
}

RefPtr<StorageArea> wyzarStorageArea(Document& document,bool local)
{
    // Only the disposable, empty stores on a 429 page can be shared
    // with its direct HTTPS children. Reject opaque sandbox origins.
    if (request.rateLimited && request.allowActive && !document.isTopDocument()
        && document.frame() && document.url().protocolIs("https"_s)) {
        auto* parent=dynamicDowncast<LocalFrame>(document.frame()->tree().parent());
        auto* top=parent && parent->isMainFrame() ? parent->document() : nullptr;
        if (top && top->url()==URL { String::fromUTF8(request.url) }
            && protocolHostAndPortAreEqual(document.url(),top->url())
            && document.securityOrigin().isSameOriginAs(top->securityOrigin())
            && document.securityOrigin().isSameOriginAs(SecurityOrigin::create(top->url()).get()))
            return wyzarStorageArea(*top,local);
    }
    if (!storageOwner && (request.allowActive || request.contentPolicy[0]) && request.local.valid() && request.session.valid()
        && document.isTopDocument() && document.url()==URL { String::fromUTF8(request.url) })
        storageOwner=&document;
    if (&document!=storageOwner || !document.isTopDocument() || !document.url().protocolIs("https"_s))
        return nullptr;
    return adoptRef(*new PageStore(local));
}
}

extern "C" unsigned render_web_frame()
{
    ProcessWarming::initializeNames();
    if (!web_transfer(0,&request,sizeof(request)) || request.version!=magic ||
        request.boundedScripts>1 || (request.boundedScripts && (request.streaming||request.rateLimited||
        request.allowActive||!request.contentPolicy[0])) || request.url[2048] || request.contentPolicy[sizeof(request.contentPolicy)-1]
        || !request.length || request.length>sizeof(html) || request.documentChunks>2 || request.streaming>1 || request.disableBlurMemo>1)
        return 2;
    unsigned done=0;
    for (unsigned i=0;i<request.documentChunks;++i) {
        unsigned bytes=std::min(maxResource,request.length-done);
        if (!bytes || !web_resource(html+done,bytes,i+1)) return 2;
        done+=bytes;
    }
    if (done<request.length && !web_transfer(0,html+done,request.length-done)) return 2;
    wyzarSetBlurMemoDisabled(request.disableBlurMemo);
    return request.view.valid() && loadPage() ? 0 : 3;
}
