// The full-page link target. Run only on a WebCore main thread after VM startup.
// Keep the fixture offline and synchronous, with no script or external resources.
#include "config.h"
#include "AXObjectCache.h"
#include "DocumentLoader.h"
#include "Editor.h"
#include "FrameSelection.h"
#include "Pasteboard.h"
#include "PasteboardContext.h"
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
#include <wtf/MainThread.h>
extern "C" volatile uint64_t jsc_probe[5];
extern "C" void wyzarInstallStrategies();
extern "C" unsigned wyzarCheckPlatform();
extern "C" bool wyzarReadEvent(unsigned*, unsigned*);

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
    jsc_probe[0] = 11;
    auto page = Page::create(pageConfigurationWithEmptyClients(std::nullopt, PAL::SessionID::defaultSessionID()));
    page->settings().setScriptEnabled(false);
    page->settings().setAcceleratedCompositingEnabled(false);
    RefPtr frame = page->localMainFrame();
    if (!frame)
        return false;
    jsc_probe[0] = 12;
    auto view = LocalFrameView::create(*frame, size);
    frame->setView(view.copyRef());
    jsc_probe[0] = 13;
    frame->init();
    view->setCanHaveScrollbars(false);
    RefPtr loader = frame->loader().activeDocumentLoader();
    if (!loader)
        return false;
    jsc_probe[0] = 14;
    auto& writer = loader->writer();
    writer.setMIMEType("text/html"_s);
    if (!writer.begin(URL()))
        return false;
    auto bytes = SharedBuffer::create(std::span<const uint8_t>(tidelinePage));
    jsc_probe[0] = 15;
    writer.addData(bytes.get());
    jsc_probe[0] = 16;
    writer.end();
    RefPtr document = frame->document();
    if (!document || !is<HTMLDocument>(*document) || !document->body())
        return false;
    jsc_probe[0] = 17;
    document->updateLayoutIgnorePendingStylesheets();
    if (!document->renderView() || frame->view() != view.ptr())
        return false;
    auto find = [&](ASCIILiteral selector) -> Element* {
        auto result = document->querySelector(selector);
        return result.hasException() ? nullptr : result.releaseReturnValue();
    };
    jsc_probe[0] = 18;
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
        jsc_probe[0] = 19;
        GraphicsContextCairo context(surface);
        view->paint(context, IntRect({ }, size));
    }
    cairo_surface_flush(surface);

    // Exercise the editor on real laid-out text after painting, so selection
    // highlighting is excluded from the screenshot.
    jsc_probe[0] = 21;
    // EmptyEditorClient denies user-initiated selection changes. Set a
    // DOM range programmatically to test the selection-to-clipboard path.
    frame->selection().setSelection(VisibleSelection::selectionFromContentsOfNode(find("aside"_s)));
    auto board = Pasteboard::createForCopyAndPaste(nullptr);
    frame->editor().writeSelectionToPasteboard(*board);
    auto selected = board->readString("text/plain"_s);
    board->clear();
    frame->selection().clear();
    if (!selected.contains("Hermit crab"_s) || !selected.contains("Ochre star"_s))
        return false;

    jsc_probe[0] = 22;
    AXObjectCache::enableAccessibility();
    auto* cache = document->axObjectCache();
    if (!cache || !cache->rootObjectForFrame(*frame))
        return false;
    cache->frameLoadingEventNotification(frame.get(), AXLoadingEvent::Finished);
    unsigned kind, detail;
    bool finished = false;
    while (wyzarReadEvent(&kind, &detail))
        finished |= kind == 3 && detail == static_cast<unsigned>(AXLoadingEvent::Finished);
    if (!finished)
        return false;
    return cairo_surface_status(surface) == CAIRO_STATUS_SUCCESS;
}

// Keep the same colors and pixel thresholds as the WebKitGTK reference.
// This is an independent, strict target: the token test never calls it.
extern "C" {
alignas(4096) uint32_t document_frame[frameWidth * frameHeight];
}
extern "C" unsigned wyzar_present_document(const uint32_t*, int, int);
extern "C" unsigned wyzar_render_document()
{
    WTF::initializeMainThread();
    wyzarInstallStrategies();
    if (auto error = wyzarCheckPlatform())
        return error;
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
        return 0x300 + jsc_probe[0];
    if (ink < 10 || sun < 800)
        return 0x222;
    return wyzar_present_document(document_frame, frameWidth, frameHeight);
}
