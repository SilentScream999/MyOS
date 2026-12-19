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
#include "PlatformScreen.h"
#include "DestinationColorSpace.h"
#include "PageConfiguration.h"
#include "ProcessWarming.h"
#include "Settings.h"
#include "SharedBuffer.h"
#include <pal/SessionID.h>

#include "PageWire.h"
#include "HTMLAnchorElement.h"
#include "NodeList.h"
#include <wtf/MainThread.h>
#include <cairo.h>
extern "C" int web_transfer(unsigned, void*, unsigned);
#include <zlib.h>
extern "C" void wyzarInstallStrategies();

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

bool loadPage()
{
    URL url { String::fromUTF8(request.url) };
    if (!url.protocolIs("https"_s))
        return false;
    auto page = Page::create(pageConfigurationWithEmptyClients(std::nullopt, PAL::SessionID::defaultSessionID()));
    page->settings().setScriptEnabled(false);
    page->settings().setAcceleratedCompositingEnabled(false);
    RefPtr frame = page->localMainFrame();
    if (!frame)
        return false;
    auto view = LocalFrameView::create(*frame, IntSize { WebFrame::width, 494 });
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
    writer.end();
    RefPtr document = frame->document();
    if (!document || !is<HTMLDocument>(*document) || !document->body())
        return false;
    document->updateLayoutIgnorePendingStylesheets();
    if (!document->renderView() || frame->view() != view.ptr())
        return false;
    reply.rows = std::clamp<int>(document->documentElement()->scrollHeight(),494,WebFrame::height);
    if (reply.rows > 494) {
        view->resize(WebFrame::width,reply.rows);
        document->updateLayoutIgnorePendingStylesheets();
    }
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
        rect.intersect(FloatRect(0,0,WebFrame::width,reply.rows));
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
        CAIRO_FORMAT_ARGB32,WebFrame::width,reply.rows,WebFrame::width*4);
    {
        GraphicsContextCairo context(surface);
        view->paint(context,IntRect(0,0,WebFrame::width,reply.rows));
    }
    cairo_surface_flush(surface);
    bool painted = !cairo_surface_status(surface);
    cairo_surface_destroy(surface);
    return painted;
}
}

extern "C" unsigned render_web_frame()
{
    WTF::initializeMainThread();
    wyzarInstallStrategies();
    ProcessWarming::initializeNames();
    if (!web_transfer(0,&request,sizeof(request)) || request.version!=magic || request.url[2048]
        || !request.length || request.length>sizeof(html) || !web_transfer(0,html,request.length))
        return 2;
    if (!loadPage())
        return 3;
    reply.version=magic;
    uLongf size = sizeof(compressed);
    if (compress2(compressed, &size, reinterpret_cast<const uint8_t*>(pixels), WebFrame::width*reply.rows*4, Z_BEST_SPEED) != Z_OK)
        return 4;
    reply.bytes = size;
    return !reply.valid() || !web_transfer(1,&reply,sizeof(reply)) || !web_transfer(1,compressed,reply.bytes);
}
