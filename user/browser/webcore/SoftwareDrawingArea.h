#pragma once
#include "DrawingArea.h"
#include "GuestMedia.h"
#include "DrawingAreaProxyMessages.h"
#include "WebPageCreationParameters.h"
#include <WebCore/GraphicsContextCairo.h>
#include <WebCore/Region.h>

bool wyzarScrollBacking(const WebCore::IntRect&,const WebCore::IntSize&,const WebCore::IntSize&);

namespace WebKit {
// The parent consumes a single full-frame, premultiplied ARGB surface.
// Coalesce display requests until the next foreground run-loop turn.
class SoftwareDrawingArea final : public DrawingArea {
public:
    SoftwareDrawingArea(DrawingAreaIdentifier id, WebPage& page)
        : DrawingArea(id, page) { }

    uint64_t rasterWork() const { return uint64_t(scrollCopies)<<32|rasterPercent; }
    bool needsPaint() const { return scheduled; }
    void setNeedsDisplay() final { fullDamage=true;triggerRenderingUpdate(); }
    void setNeedsDisplayInRect(const WebCore::IntRect& rect) final
    {
        auto clipped=rect;
        if(haveBacking)clipped.intersect(WebCore::IntRect(WebCore::IntPoint{},backingSize));
        if (!clipped.isEmpty()) {
            if(!fullDamage){
                damage.unite(clipped);
                if(damage.gridSize()>256){fullDamage=true;damage={};}
            }
            triggerRenderingUpdate();
        }
    }
    void scroll(const WebCore::IntRect& rect, const WebCore::IntSize& delta) final
    {
        if(fullDamage||!haveBacking||!wyzarScrollBacking(rect,delta,backingSize)) {
            setNeedsDisplay();return;
        }
        auto area=intersection(rect,WebCore::IntRect(WebCore::IntPoint{},backingSize));
        // Invalid pixels copied by the scroll remain invalid. WebCore also
        // invalidates the old and new positions of fixed and sticky content.
        auto moved=damage;
        moved.intersect(area);moved.translate(delta);moved.intersect(area);damage.unite(moved);
        ++scrollCopies;
        if(delta.height()>0)setNeedsDisplayInRect({area.x(),area.y(),area.width(),delta.height()});
        if(delta.height()<0)setNeedsDisplayInRect({area.x(),area.maxY()+delta.height(),area.width(),-delta.height()});
        if(delta.width()>0)setNeedsDisplayInRect({area.x(),area.y(),delta.width(),area.height()});
        if(delta.width()<0)setNeedsDisplayInRect({area.maxX()+delta.width(),area.y(),-delta.width(),area.height()});
        triggerRenderingUpdate();
    }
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
    void updateRenderingWithForcedRepaint() final { setNeedsDisplay(); }
    void updateRenderingWithForcedRepaintAsync(WebPage&, CompletionHandler<void()>&& reply) final
    {
        completions.append(WTF::move(reply));
        setNeedsDisplay();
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
        WebCore::Region repaint=fullDamage||!haveBacking||backingSize!=rect.size()?WebCore::Region(rect):WTF::move(damage);
        repaint.intersect(rect);
        // A disjoint clip can split one scaled video frame into several
        // Cairo sampling origins. Paint it once to keep the same phase
        // as a full redraw. Static pages keep narrow damage strips.
        if(!repaint.isRect() && wyzarVisibleVideo())
            repaint=WebCore::Region(repaint.bounds());
        fullDamage=false;damage={};
        rasterPercent=unsigned(repaint.totalArea()*100/(uint64_t(rect.width())*rect.height()));
        // Scheduling a rendering opportunity alone does not invalidate pixels.
        // Keep disjoint damage disjoint, including fixed headers and scroll strips.
        for(const auto& part:repaint.rects()){
            context.save();
            context.clip(part);
            context.clearRect(part);
            page->drawRect(context,part);
            context.restore();
        }
        backingSize=rect.size();haveBacking=true;
        if (updating)
            complete();
    }
private:
    bool scheduled { false };
    bool fullDamage { true },haveBacking { false };
    WebCore::Region damage;
    unsigned rasterPercent{},scrollCopies{};
    WebCore::IntSize backingSize;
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

bool wyzarNeedsPaint()
{
    RefPtr page = WebKit::WebProcess::singleton().webPage(WebCore::PageIdentifier { 1 });
    return !page || !page->drawingArea()
        || static_cast<WebKit::SoftwareDrawingArea*>(page->drawingArea())->needsPaint();
}

bool wyzarPaintPage(WebCore::GraphicsContext& context, const WebCore::IntRect& rect)
{
    RefPtr page = WebKit::WebProcess::singleton().webPage(WebCore::PageIdentifier { 1 });
    if (!page || !page->corePage() || !page->drawingArea())
        return false;
    static_cast<WebKit::SoftwareDrawingArea*>(page->drawingArea())->paint(context, rect);
    return true;
}

bool wyzarPaintFullPage(WebCore::GraphicsContext& context,const WebCore::IntRect& rect)
{
    RefPtr page=WebKit::WebProcess::singleton().webPage(WebCore::PageIdentifier { 1 });
    if(!page||!page->corePage())return false;
    page->drawRect(context,rect);
    return true;
}

uint64_t wyzarRasterWork()
{
    RefPtr page=WebKit::WebProcess::singleton().webPage(WebCore::PageIdentifier { 1 });
    if(!page||!page->drawingArea())return 0;
    return static_cast<WebKit::SoftwareDrawingArea*>(page->drawingArea())->rasterWork();
}
