// The full-page link target. Run only on a WebCore main thread after VM startup.
// Keep the fixture offline and synchronous, with no script or external resources.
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
#include "WyzarTestPage.h"
#include <pal/SessionID.h>
#include <cairo.h>

using namespace WebCore;

// The offline page has a single virtual display matching its Cairo surface.
// Keep these answers out of the desktop port, which needs real display data.
static constexpr int frameWidth = 1200;
static constexpr int frameHeight = 800;
namespace WebCore {
FloatRect screenRect(Widget*) { return { 0, 0, frameWidth, frameHeight }; }
FloatRect screenAvailableRect(Widget* widget) { return screenRect(widget); }
int screenDepth(Widget*) { return 24; }
int screenDepthPerComponent(Widget*) { return 8; }
DestinationColorSpace screenColorSpace(Widget*) { return DestinationColorSpace::SRGB(); }
bool screenIsMonochrome(Widget*) { return false; }
bool screenHasInvertedColors() { return false; }
bool screenSupportsExtendedColor(Widget*) { return false; }
}

static bool paintPage(cairo_surface_t* surface)
{
    if (!surface || cairo_surface_status(surface))
        return false;
    IntSize size { cairo_image_surface_get_width(surface), cairo_image_surface_get_height(surface) };
    if (size.isEmpty())
        return false;

    ProcessWarming::initializeNames();
    auto page = Page::create(pageConfigurationWithEmptyClients(std::nullopt, PAL::SessionID::defaultSessionID()));
    page->settings().setScriptEnabled(false);
    page->settings().setAcceleratedCompositingEnabled(false);
    RefPtr frame = page->localMainFrame();
    if (!frame)
        return false;
    auto view = LocalFrameView::create(*frame, size);
    frame->setView(view.copyRef());
    frame->init();
    view->setCanHaveScrollbars(false);
    RefPtr loader = frame->loader().activeDocumentLoader();
    if (!loader)
        return false;
    auto& writer = loader->writer();
    writer.setMIMEType("text/html"_s);
    if (!writer.begin(URL()))
        return false;
    auto bytes = SharedBuffer::create(std::span<const uint8_t>(tidelinePage));
    writer.addData(bytes.get());
    writer.end();
    RefPtr document = frame->document();
    if (!document || !is<HTMLDocument>(*document) || !document->body())
        return false;
    document->updateLayoutIgnorePendingStylesheets();
    if (!document->renderView() || frame->view() != view.ptr())
        return false;
    auto find = [&](ASCIILiteral selector) -> Element* {
        auto result = document->querySelector(selector);
        return result.hasException() ? nullptr : result.releaseReturnValue();
    };
    RefPtr first = find("aside > section:first-child"_s);
    RefPtr last = find("aside > section:nth-child(3):last-child"_s);
    RefPtr footer = find("footer"_s);
    if (!first || !last || !footer || !find("article > svg#coast"_s)
        || !last->textContent().contains("Hermit crab"_s)
        || first->offsetWidth() <= 0 || first->offsetTop() != last->offsetTop()
        || first->offsetLeft() >= last->offsetLeft() || footer->offsetTop() <= last->offsetTop()
        || footer->offsetTop() + footer->offsetHeight() > size.height()
        || document->documentElement()->scrollWidth() > size.width())
        return false;
    {
        GraphicsContextCairo context(surface);
        view->paint(context, IntRect({ }, size));
    }
    cairo_surface_flush(surface);
    return cairo_surface_status(surface) == CAIRO_STATUS_SUCCESS;
}

// Keep the same colors and pixel thresholds as the WebKitGTK reference.
// This is an independent, strict target: the token test never calls it.
extern "C" {
alignas(4096) uint32_t document_frame[frameWidth * frameHeight];
}
extern "C" unsigned wyzar_render_document()
{
    auto* surface = cairo_image_surface_create_for_data(reinterpret_cast<unsigned char*>(document_frame),
        CAIRO_FORMAT_ARGB32, frameWidth, frameHeight, frameWidth * 4);
    unsigned ink = 0;
    unsigned sun = 0;
    bool painted = paintPage(surface);
    if (painted) {
        auto* data = cairo_image_surface_get_data(surface);
        int stride = cairo_image_surface_get_stride(surface);
        for (int y = 0; y < frameHeight; ++y) {
            auto* row = reinterpret_cast<const uint32_t*>(data + y * stride);
            for (int x = 0; x < frameWidth; ++x) {
                ink += row[x] == 0xff133c3d;
                sun += row[x] == 0xffff7950;
            }
        }
    }
    cairo_surface_destroy(surface);
    if (!painted)
        return 0x221;
    return ink >= 10 && sun >= 800 ? 0 : 0x222;
}
