#include "config.h"
#include "DocumentLoader.h"
#include "DocumentView.h"
#include "Element.h"
#include "ExceptionOr.h"
#include "FrameLoader.h"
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
#include "NetworkLoadMetrics.h"
#include "ResourceError.h"
#include "ResourceLoaderOptions.h"
namespace WebCore {
Vector<uint8_t> encodeGuestPNG(const uint8_t*, int, int, int, bool, bool);
extern void (*guestLoad)(LocalFrame&, CachedResource&, ResourceRequest&&, const ResourceLoaderOptions&,
    CompletionHandler<void(RefPtr<SubresourceLoader>&&)>&&);
}
#include "HTMLAnchorElement.h"
#include "HTMLElement.h"
#include "NodeList.h"
#include <wtf/MainThread.h>
#include <wtf/RunLoop.h>
#include <cairo.h>
extern "C" int web_publish(const uint32_t*, unsigned, unsigned);
extern "C" int web_resource(void*, unsigned, unsigned);
extern "C" size_t wyzarHeapBytes();
extern "C" int web_transfer(unsigned, void*, unsigned);
#include <zlib.h>
extern unsigned wyzarPageProgress();
extern bool wyzarNavigate(const URL&);
extern WebCore::Page* wyzarCreatePage(int, int, bool);
extern bool wyzarResizePage(const WebCore::IntSize&);
extern bool wyzarPaintPage(WebCore::GraphicsContext&, const WebCore::IntRect&);

#include "HTMLInputElement.h"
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
uint8_t html[maxDocument], compressed[maxBytes];
uint32_t pixels[WebFrame::width*WebFrame::height];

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

struct Pending {
    RefPtr<ResourceLoader> loader;
    Kind kind;
};
Pending pending[maxResources];
unsigned queued, consumed;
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
                    ResourceResponse response(URL { String::fromUTF8(request.url) },"text/html"_s,length,"UTF-8"_s);
                    response.setHTTPStatusCode(200);
                    response.setHTTPHeaderField(HTTPHeaderName::ContentType,"text/html; charset=utf-8"_s);
                    if (request.contentPolicy[0])
                        response.setHTTPHeaderField(HTTPHeaderName::ContentSecurityPolicy,String::fromUTF8(request.contentPolicy));
                    loader->didReceiveResponse(WTF::move(response),[loader,length] {
                        if (!loader->reachedTerminalState())
                            loader->didReceiveBuffer(SharedBuffer::create(std::span<const uint8_t>(html,length)).get(),length,DataPayloadWholeResource);
                        if (!loader->reachedTerminalState())
                            loader->didFinishLoading(NetworkLoadMetrics { });
                    });
                });
            });
        return;
    }
    // The page has an opaque origin. No author headers, body, or
    // credentials are forwarded. Only public JSON and text is exposed to script.
    bool dataRequest=type==CachedResource::Type::RawResource && options.mode==FetchOptions::Mode::Cors
        && options.credentials!=FetchOptions::Credentials::Include;
    Kind kind=dataRequest ? PublicData : type==CachedResource::Type::ImageResource ? WebFrame::Image :
        type==CachedResource::Type::CSSStyleSheet ? WebFrame::Style : Script;
    if (kind==WebFrame::Style && options.mode==FetchOptions::Mode::Cors
        && options.credentials!=FetchOptions::Credentials::Include)
        kind=PublicStyle;
    if (type==CachedResource::Type::Script && options.mode==FetchOptions::Mode::Cors
        && options.credentials!=FetchOptions::Credentials::Include)
        kind=PublicScript;
    if ((!dataRequest && kind!=PublicStyle && kind!=PublicScript && options.mode!=FetchOptions::Mode::NoCors) || queued>=maxResources || (!request.allowActive && (kind==Script || dataRequest)) || !resourceRequest.url().protocolIs("https"_s)
        || resourceRequest.httpMethod()!="GET"_s || (kind==Script && type!=CachedResource::Type::Script)) {
        done(nullptr);
        return;
    }
    unsigned index=queued++;
    SubresourceLoader::create(frame,resource,WTF::move(resourceRequest),options,
        [index,kind,done=WTF::move(done)](RefPtr<SubresourceLoader>&& loader) mutable {
            pending[index]={loader.get(),kind};
            done(WTF::move(loader));
        });
}

unsigned remaining;
bool drain()
{
    bool prefetched=false;
    while (consumed<queued && remaining) {
        // Module preloads can precede every stylesheet in the document.
        // Give render-blocking sheets priority without reordering scripts
        // or separating an image pair already offered to the broker.
        if (!prefetched) {
            for (unsigned i=consumed;i<queued && pending[i].loader;++i) {
                if (pending[i].kind==WebFrame::Style || pending[i].kind==PublicStyle) {
                    std::rotate(pending+consumed,pending+i,pending+i+1);
                    break;
                }
            }
        }
        --remaining;
        auto item=WTF::move(pending[consumed++]);
        auto& loader=item.loader;
        bool take=std::exchange(prefetched,false);
        if (!loader || loader->reachedTerminalState()) {
            if (take) {
                Message discard{WebFrame::Image,{}};
                discard.paired=3;
                if (!web_transfer(1,&discard,sizeof(discard))) return false;
            }
            continue;
        }
        URL url=loader->request().url();
        // Leave room for layout, frame buffers and JavaScriptCore garbage
        // collection once the document has committed most of its heap.
        if ((item.kind==PublicScript || item.kind==Script) && wyzarHeapBytes()>=192ull*1024*1024) {
            loader->didFail(ResourceError("Wyzar"_s,1,url,"Page memory budget"_s));
            continue;
        }
        Message ask{item.kind,{}};
        AssetReply received{};
        auto& length=received.length;
        if (asciiCopy(ask.url,sizeof(ask.url),url.string())) {
            // Start the adjacent image before waiting for this image.
            // Complete both in document order, even on a cache hit.
            if (take) ask.paired=2;
            else if (item.kind==WebFrame::Image && remaining && consumed<queued) {
                auto& next=pending[consumed];
                Message hint{WebFrame::Image,{}};
                hint.paired=1;
                if (next.kind==WebFrame::Image && next.loader && !next.loader->reachedTerminalState()
                    && asciiCopy(hint.url,sizeof(hint.url),next.loader->request().url().string())) {
                    if (!web_transfer(1,&hint,sizeof(hint))) return false;
                    prefetched=true;
                }
            }
            if (!web_transfer(1,&ask,sizeof(ask)) || !web_transfer(0,&received,sizeof(received))
                || length>((item.kind==Script || item.kind==PublicScript) ? maxScript : maxResource))
                return false;
            // Only one mapped offer may be outstanding per peer.
            for (unsigned done=0; done<length;) {
                if (!received.descriptor) {
                    if (!web_transfer(0,asset+done,length-done)) return false;
                    break;
                }
                unsigned count=std::min(length-done,maxResource);
                if (!web_resource(asset+done,count,received.descriptor)) return false;
                done+=count;
                if (done==length) break;
                AssetReply next{};
                if (!web_transfer(1,&received.descriptor,sizeof(received.descriptor))
                    || !web_transfer(0,&next,sizeof(next)) || next.length!=length) return false;
                received.descriptor=next.descriptor;
            }
        }
        // WebCore's guest decoder consumes PNG. Keep JPEG/WebP parsing
        // in the restricted process, using the browser's bounded decoders.
        Vector<uint8_t> png;
        std::span<const uint8_t> bytes(asset,length);
        if (length && item.kind==WebFrame::Image && !received.svg && asset[0]!=137) {
            BrowserImage decoded{};
            auto decode=asset[0]==255 ? browser_jpeg : browser_webp;
            if (decode(&decoded,asset,length)) {
                png=encodeGuestPNG(reinterpret_cast<const uint8_t*>(decoded.pixels),decoded.width,
                    decoded.height,decoded.width*4,false,false);
                browser_drop_image(&decoded);
            }
            bytes=png.span();
            length=bytes.size();
        }
        if (!length) {
            loader->didFail(ResourceError("Wyzar"_s,1,url,"Resource unavailable"_s));
            continue;
        }
        String mime=item.kind==PublicData ? (received.plainText ? "text/plain"_s : "application/json"_s) : item.kind==WebFrame::Image ? (received.svg ? "image/svg+xml"_s : "image/png"_s) : (item.kind==WebFrame::Style || item.kind==PublicStyle) ? "text/css"_s : "text/javascript"_s;
        ResourceResponse response(WTF::move(url),WTF::move(mime),length,"UTF-8"_s);
        response.setHTTPStatusCode(200);
        response.setHTTPHeaderField(HTTPHeaderName::ContentType,response.mimeType());
        if (item.kind==PublicData || item.kind==PublicStyle || item.kind==PublicScript)
            response.setHTTPHeaderField(HTTPHeaderName::AccessControlAllowOrigin,"*"_s);
        auto buffer=SharedBuffer::create(bytes);
        loader->didReceiveResponse(WTF::move(response),[loader,buffer,length] {
            if (!loader->reachedTerminalState())
                loader->didReceiveBuffer(buffer.get(),length,DataPayloadWholeResource);
            if (!loader->reachedTerminalState())
                loader->didFinishLoading(NetworkLoadMetrics { });
        });
    }
    return true;
}

bool paint(Document* document, LocalFrameView* view, bool focused)
{
    static uint32_t lastFrame;
    bool repeat=reply.bytes;
    reply={};
    reply.textFocus=focused;
    auto viewport=request.view;
    // Run layout observations against the actual guest viewport. Any
    // callback can mutate the document or retire the view.
    if (!wyzarResizePage({ int(viewport.columns), int(viewport.rows) }) || document->view()!=view)
        return false;
    document->updateLayoutIgnorePendingStylesheets();
    document->runResizeSteps();
    if (document->view()!=view || !document->page()) return false;
    document->updateResizeObservations(*document->page());
    if (document->view()!=view) return false;
    document->updateLayoutIgnorePendingStylesheets();
    if (!drain()) return false;
    document->updateLayoutIgnorePendingStylesheets();
    reply.rows=viewport.rows;
    reply.columns=viewport.columns;
    reply.total=std::max<int>(view->contentsHeight(),reply.rows);
    view->setScrollPosition(IntPoint(0,std::min(viewport.scroll,reply.total-reply.rows)));
    document->runScrollSteps();
    if (document->view()!=view) return false;
    document->updateLayoutIgnorePendingStylesheets();
    document->updateIntersectionObservers();
    if (document->view()!=view) return false;
    // Scroll handlers and observer callbacks can change the document height.
    reply.total=std::max<int>(view->contentsHeight(),reply.rows);
    reply.scroll=std::clamp(view->scrollPosition().y(),0,int(reply.total-reply.rows));
    if (!asciiCopy(reply.title,sizeof(reply.title),document->title()))
        reply.title[0]=0;
    auto result = document->querySelectorAll("a[href]"_s);
    if (result.hasException())
        return false;
    auto nodes = result.releaseReturnValue();
    for (unsigned i=0; i<nodes->length() && reply.count<maxLinks; ++i) {
        auto* anchor = dynamicDowncast<HTMLAnchorElement>(nodes->item(i));
        if (!anchor || !anchor->href().protocolIs("https"_s))
            continue;
        auto rect = anchor->boundingClientRect();
        rect.intersect(FloatRect(0,0,reply.columns,reply.rows));
        if (rect.isEmpty())
            continue;
        auto& link = reply.links[reply.count];
        if (!asciiCopy(link.href,sizeof(link.href),anchor->href().string()))
            continue;
        link.left=rect.x();link.top=rect.y();link.right=rect.maxX();link.bottom=rect.maxY();
        if (link.left<link.right && link.top<link.bottom)
            ++reply.count;
    }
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
    reply.version=magic;
    // Suppress redundant IPC and compression when the visible frame,
    // links and title are unchanged after a timer tick.
    reply.more=consumed<queued;
    reply.progress=wyzarPageProgress();
    auto checksum=crc32(0,reinterpret_cast<const uint8_t*>(&reply),sizeof(reply));
    checksum=crc32(checksum,reinterpret_cast<const uint8_t*>(pixels),reply.columns*reply.rows*4);
    if (repeat && lastFrame==checksum) {
        Message unchanged{Unchanged,{}};
        reply.bytes=1;
        return web_transfer(1,&unchanged,sizeof(unchanged));
    }
    lastFrame=checksum;
    if (web_publish(pixels,reply.columns,reply.rows)) {
        reply.bytes=reply.columns*reply.rows*4;
        Message ready{SurfaceReady,{}};
        return reply.valid() && web_transfer(1,&ready,sizeof(ready)) && web_transfer(1,&reply,sizeof(reply));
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
    if (!form || !request.allowActive) return false;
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
    auto sensitive=document.querySelector("input[type=password],input[type=file],meta[http-equiv]"_s);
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

bool editField(Document& document, HTMLTextFormControlElement& field, uint8_t key)
{
    if (!field.isConnected() || field.isDisabledFormControl() || field.hasAttribute(HTMLNames::readonlyAttr))
        return false;
    KeyboardEvent::Init init{};
    init.bubbles=true;
    init.cancelable=true;
    init.key=key==13?"Enter"_s:key==8?"Backspace"_s:key==1?"ArrowLeft"_s:key==2?"ArrowRight"_s:String::fromUTF8(std::span<const uint8_t>(&key,1));
    auto down=KeyboardEvent::create(eventNames().keydownEvent,init);
    field.dispatchEvent(down);
    if (!down->defaultPrevented() && field.isConnected()) {
        unsigned start=field.selectionStart(), end=field.selectionEnd(), size=field.value()->length();
        if (key==13 && is<HTMLInputElement>(field)) return submitSearch(document,field,false);
        if (key==3) field.setSelectionRange(0,size);
        else if (key==1 || key==2) {
            unsigned at=key==1 ? start-(start==end && start) : end+(start==end && end<size);
            field.setSelectionRange(at,at);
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

bool loadPage()
{
    URL url { String::fromUTF8(request.url) };
    if (!url.isValid() || !url.protocolIs("https"_s))
        return false;
    bool scripts=request.allowActive || request.contentPolicy[0];
    RefPtr page = wyzarCreatePage(request.view.columns, request.view.rows, scripts);
    if (!page)
        return false;
    // This ephemeral guest has no service worker registration store.
    page->settings().setServiceWorkersEnabled(false);
    page->settings().setScriptEnabled(scripts);
    page->settings().setLocalStorageEnabled(request.allowActive);
    page->settings().setSessionStorageEnabled(request.allowActive);
    // The software view has no compositor visibility callbacks or decode thread.
    page->settings().setLazyImageLoadingEnabled(false);
    page->settings().setLargeImageAsyncDecodingEnabled(false);
    page->settings().setAnimatedImageAsyncDecodingEnabled(false);
    page->settings().setImagesEnabled(true);
    page->settings().setLoadsImagesAutomatically(true);
    guestLoad=enqueue;
    page->settings().setAcceleratedCompositingEnabled(false);
    RefPtr frame = page->localMainFrame();
    if (!frame)
        return false;
    remaining = 4;
    if (!wyzarNavigate(url))
        return false;
    auto end = MonotonicTime::now() + 4_s;
    do {
        sched_yield();
        WTF::RunLoop::cycle();
        if (!drain())
            return false;
        if (frame->document() && frame->document()->url() == url && frame->document()->body())
            break;
    } while (MonotonicTime::now() < end);
    if (!frame->view() || !frame->document() || frame->document()->url() != url)
        return false;
    Ref view { *frame->view() };
    view->setCanHaveScrollbars(false);
    for (unsigned i=0;i<8;++i) {
        if (!drain()) return false;
        WTF::RunLoop::cycle();
    }
    if (!drain()) return false;
    RefPtr document = frame->document();
    if (!document || !is<HTMLDocument>(*document) || !document->body())
        return false;
    document->updateLayoutIgnorePendingStylesheets();
    if (!document->renderView() || frame->view() != view.ptr())
        return false;
    RefPtr<HTMLTextFormControlElement> field;
    do {
        remaining=4;
        auto input=request.view;
        if (input.clickX && input.clickY && input.clickX<=input.columns && input.clickY<=input.rows) {
            RefPtr target=document->elementFromPoint(input.clickX-1,input.clickY-1);
            while (target && !is<HTMLElement>(*target))
                target=target->parentElement();
            field=nullptr;
            if (auto* element=dynamicDowncast<HTMLElement>(target.get())) {
                auto* inputElement=dynamicDowncast<HTMLInputElement>(element);
                if (is<HTMLTextAreaElement>(*element) || (inputElement && (inputElement->isText() || inputElement->isSearchField()))) {
                    field=dynamicDowncast<HTMLTextFormControlElement>(element);
                    if (field) field->focus();
                }
                auto* button=dynamicDowncast<HTMLFormControlElement>(element);
                if (button && button->isSubmitButton() && button->form() && !button->isDisabledFormControl()) {
                    if (submitSearch(*document,*button,true)) return true;
                } else element->click();
            }
        }
        for (auto key:input.keys) {
            if (!key || !field) break;
            if (editField(*document,*field,key)) return true;
        }
        // The UI supplies a foreground tick even when the viewport is
        // stationary. Limit each turn so IPC and navigation can progress.
        sched_yield();
        for (unsigned i=0;i<4;++i) {
            WTF::RunLoop::cycle();
            if (!drain()) return false;
        }
        if (frame->document()!=document.get()) return false;
        document->serviceRequestAnimationFrameCallbacks();
        if (!request.view.valid() || frame->document()!=document.get() || frame->view()!=view.ptr()
            || !paint(document.get(),view.ptr(),field && field->isConnected()))
            return false;
    } while (web_transfer(0,&request.view,sizeof(request.view)));
    return true;
}
}

namespace WebCore {
RefPtr<StorageArea> wyzarStorageArea(Document& document,bool local)
{
    if (!storageOwner && request.allowActive && request.local.valid() && request.session.valid()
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
    if (!web_transfer(0,&request,sizeof(request)) || request.version!=magic || request.url[2048] || request.contentPolicy[sizeof(request.contentPolicy)-1]
        || !request.length || request.length>sizeof(html) || !web_transfer(0,html,request.length))
        return 2;
    return request.view.valid() && loadPage() ? 0 : 3;
}
