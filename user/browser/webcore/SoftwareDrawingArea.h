#pragma once
#include "DrawingArea.h"
#include "DrawingAreaProxyMessages.h"
#include "WebPageCreationParameters.h"
#include <WebCore/GraphicsContextCairo.h>

namespace WebKit {
// The parent consumes a single full-frame, premultiplied ARGB surface.
// Coalesce display requests until the next foreground run-loop turn.
class SoftwareDrawingArea final : public DrawingArea {
public:
    SoftwareDrawingArea(DrawingAreaIdentifier id, WebPage& page)
        : DrawingArea(id, page) { }

    void setNeedsDisplay() final { triggerRenderingUpdate(); }
    void setNeedsDisplayInRect(const WebCore::IntRect& rect) final
    {
        if (!rect.isEmpty())
            triggerRenderingUpdate();
    }
    void scroll(const WebCore::IntRect& rect, const WebCore::IntSize&) final { setNeedsDisplayInRect(rect); }
    void setRootCompositingLayer(WebCore::Frame&, WebCore::GraphicsLayer* layer) final
    {
        ASSERT(!layer);
        triggerRenderingUpdate();
    }
    void triggerRenderingUpdate() final
    {
        // The parent pulls frames on foreground ticks. Never publish a
        // surface ahead of its matching metadata and IPC sequence.
        scheduled = true;
    }
    void updateRenderingWithForcedRepaint() final { triggerRenderingUpdate(); }
    void updateRenderingWithForcedRepaintAsync(WebPage&, CompletionHandler<void()>&& reply) final
    {
        completions.append(WTF::move(reply));
        triggerRenderingUpdate();
    }
#if PLATFORM(GTK) || PLATFORM(WPE)
    void dispatchAfterEnsuringDrawing(IPC::AsyncReplyID id) final
    {
        callbacks.append(id);
        triggerRenderingUpdate();
    }
    void dispatchPendingCallbacksAfterEnsuringDrawing() final
    {
        complete();
    }
#endif
    void complete()
    {
#if PLATFORM(GTK) || PLATFORM(WPE)
        if (!callbacks.isEmpty()) {
            send(Messages::DrawingAreaProxy::DispatchPresentationCallbacksAfterFlushingLayers(callbacks));
            callbacks.clear();
        }
#endif
        for (auto& done : std::exchange(completions, { }))
            done();
    }
    void paint(WebCore::GraphicsContext& context, const WebCore::IntRect& rect)
    {
        Ref protectedThis { *this };
        Ref page = m_webPage;
        bool updating = std::exchange(scheduled, false);
        page->drawRect(context, rect);
        if (updating)
            complete();
    }
private:
    bool scheduled { false };
    Vector<IPC::AsyncReplyID> callbacks;
    Vector<CompletionHandler<void()>> completions;
};

RefPtr<DrawingArea> DrawingArea::create(WebPage& page, const WebPageCreationParameters& parameters)
{
    return adoptRef(*new SoftwareDrawingArea(parameters.drawingAreaIdentifier, page));
}
}

bool wyzarResizePage(const WebCore::IntSize& size)
{
    RefPtr page = WebKit::WebProcess::singleton().webPage(WebCore::PageIdentifier { 1 });
    if (!page || !page->corePage() || !page->drawingArea())
        return false;
    page->setSize(size);
    return true;
}

bool wyzarPaintPage(WebCore::GraphicsContext& context, const WebCore::IntRect& rect)
{
    RefPtr page = WebKit::WebProcess::singleton().webPage(WebCore::PageIdentifier { 1 });
    if (!page || !page->corePage() || !page->drawingArea())
        return false;
    static_cast<WebKit::SoftwareDrawingArea*>(page->drawingArea())->paint(context, rect);
    return true;
}
