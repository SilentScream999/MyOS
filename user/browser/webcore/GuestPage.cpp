#include "config.h"
#include "DocumentLoader.h"
#include "DocumentView.h"
#include "DocumentWriter.h"
#include "Element.h"
#include "EmptyClients.h"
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
#include "PageConfiguration.h"
#include "ProcessWarming.h"
#include "Settings.h"
#include "SandboxFlags.h"
#include "SharedBuffer.h"
#include <pal/SessionID.h>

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
extern "C" int web_transfer(unsigned, void*, unsigned);
#include <zlib.h>
extern "C" void wyzarInstallStrategies();
namespace WebKit { void InitializeWebKit2(); }

using namespace WebCore;
namespace {
using namespace WebFrame;
Load request;
Reply reply;
uint8_t html[512*1024], compressed[maxBytes];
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
uint8_t asset[maxResource];

void enqueue(LocalFrame& frame, CachedResource& resource, ResourceRequest&& resourceRequest,
    const ResourceLoaderOptions& options, CompletionHandler<void(RefPtr<SubresourceLoader>&&)>&& done)
{
    auto type=resource.type();
    // The page has an opaque origin. No author headers, body, or
    // credentials are forwarded. Only public JSON and text is exposed to script.
    bool dataRequest=type==CachedResource::Type::RawResource && options.mode==FetchOptions::Mode::Cors
        && options.credentials!=FetchOptions::Credentials::Include;
    Kind kind=dataRequest ? PublicData : type==CachedResource::Type::ImageResource ? WebFrame::Image :
        type==CachedResource::Type::CSSStyleSheet ? WebFrame::Style : Script;
    if ((!dataRequest && options.mode!=FetchOptions::Mode::NoCors) || queued>=maxResources || (!request.allowActive && (kind==Script || dataRequest)) || !resourceRequest.url().protocolIs("https"_s)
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

bool drain()
{
    while (consumed<queued) {
        auto item=WTF::move(pending[consumed++]);
        auto& loader=item.loader;
        if (!loader || loader->reachedTerminalState())
            continue;
        URL url=loader->request().url();
        Message ask{item.kind,{}};
        AssetReply received{};
        auto& length=received.length;
        if (asciiCopy(ask.url,sizeof(ask.url),url.string())) {
            if (!web_transfer(1,&ask,sizeof(ask)) || !web_transfer(0,&received,sizeof(received))
                || length>sizeof(asset) || !web_transfer(0,asset,length))
                return false;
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
        String mime=item.kind==PublicData ? (received.plainText ? "text/plain"_s : "application/json"_s) : item.kind==WebFrame::Image ? (received.svg ? "image/svg+xml"_s : "image/png"_s) : item.kind==WebFrame::Style ? "text/css"_s : "text/javascript"_s;
        ResourceResponse response(WTF::move(url),WTF::move(mime),length,"UTF-8"_s);
        response.setHTTPStatusCode(200);
        response.setHTTPHeaderField(HTTPHeaderName::ContentType,response.mimeType());
        if (item.kind==PublicData)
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

bool paint(Document* document, LocalFrameView* view)
{
    static uint32_t lastFrame;
    bool repeat=reply.bytes;
    reply={};
    auto viewport=request.view;
    view->resize(viewport.columns,viewport.rows);
    document->updateLayoutIgnorePendingStylesheets();
    if (!drain()) return false;
    document->updateLayoutIgnorePendingStylesheets();
    reply.rows=viewport.rows;
    reply.columns=viewport.columns;
    reply.total=std::max<int>(view->contentsHeight(),reply.rows);
    view->setScrollPosition(IntPoint(0,std::min(viewport.scroll,reply.total-reply.rows)));
    reply.scroll=view->scrollPosition().y();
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
        view->paint(context,IntRect(0,0,reply.columns,reply.rows));
    }
    cairo_surface_flush(surface);
    bool painted = !cairo_surface_status(surface);
    cairo_surface_destroy(surface);
    if (!painted) return false;
    reply.version=magic;
    // Suppress redundant IPC and compression when the visible frame,
    // links and title are unchanged after a timer tick.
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

bool loadPage()
{
    URL url { String::fromUTF8(request.url) };
    if (!url.protocolIs("https"_s))
        return false;
    auto config = pageConfigurationWithEmptyClients(std::nullopt, PAL::SessionID::defaultSessionID());
    // Allow scripts only for eligible top-level HTML. Keep the opaque
    // origin and restrictions on storage, popups, forms and navigation.
    if (request.allowActive) {
        switchOn(config.mainFrameCreationParameters, [](PageConfiguration::LocalMainFrameCreationParameters& params) {
            params.effectiveSandboxFlags.remove(SandboxFlag::Scripts);
        }, [](auto&) { });
    }
    auto page = Page::create(WTF::move(config));
    page->settings().setScriptEnabled(request.allowActive);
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
    auto view = LocalFrameView::create(*frame, IntSize { int(request.view.columns), int(request.view.rows) });
    frame->setView(view.copyRef());
    frame->init();
    view->setCanHaveScrollbars(false);
    RefPtr loader = frame->loader().activeDocumentLoader();
    if (!loader)
        return false;
    auto& writer = loader->writer();
    writer.setMIMEType("text/html"_s);
    if (!writer.begin(url))
        return false;
    auto bytes = SharedBuffer::create(std::span<const uint8_t>(html, request.length));
    writer.addData(bytes.get());
    if (!drain()) return false;
    writer.end();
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
    do {
        auto input=request.view;
        if (input.clickX && input.clickY && input.clickX<=input.columns && input.clickY<=input.rows) {
            RefPtr target=document->elementFromPoint(input.clickX-1,input.clickY-1);
            while (target && !is<HTMLElement>(*target))
                target=target->parentElement();
            if (auto* element=dynamicDowncast<HTMLElement>(target.get()))
                element->click();
        }
        // The UI supplies a foreground tick even when the viewport is
        // stationary. Limit each turn so IPC and navigation can progress.
        for (unsigned i=0;i<4;++i) {
            WTF::RunLoop::cycle();
            if (!drain()) return false;
        }
        if (frame->document()!=document.get()) return false;
        document->serviceRequestAnimationFrameCallbacks();
        if (!request.view.valid() || frame->document()!=document.get() || frame->view()!=view.ptr()
            || !paint(document.get(),view.ptr()))
            return false;
    } while (web_transfer(0,&request.view,sizeof(request.view)));
    return true;
}
}

extern "C" unsigned render_web_frame()
{
    WebKit::InitializeWebKit2();
    wyzarInstallStrategies();
    ProcessWarming::initializeNames();
    if (!web_transfer(0,&request,sizeof(request)) || request.version!=magic || request.url[2048]
        || !request.length || request.length>sizeof(html) || !web_transfer(0,html,request.length))
        return 2;
    return request.view.valid() && loadPage() ? 0 : 3;
}
