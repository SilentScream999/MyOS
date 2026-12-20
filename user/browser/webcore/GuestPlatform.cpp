#include "config.h"
#include "GraphicsLayer.h"
#include "GraphicsLayerClient.h"
#include "GraphicsLayerFactory.h"
#include "Hyphenation.h"
#include "LowPowerModeNotifier.h"
#include "PlatformKeyboardEvent.h"
#include "RenderTheme.h"
#include "Theme.h"
#include "MediaControls.h"
#include <wtf/glib/ChassisType.h>
#include <wtf/MemoryFootprint.h>
#include <wtf/NeverDestroyed.h>

// A single-threaded, offscreen page. Collect notifications without exposing
// document text outside the renderer.
struct GuestEvent { unsigned kind, detail; };
static GuestEvent events[64];
static unsigned nextEvent;
static unsigned eventCount;
extern "C" void wyzarAXEvent(unsigned kind, unsigned detail)
{
    events[nextEvent++ % 64] = { kind, detail };
    if (eventCount < 64)
        ++eventCount;
}
extern "C" bool wyzarReadEvent(unsigned* kind, unsigned* detail)
{
    if (!eventCount)
        return false;
    auto event = events[(nextEvent - eventCount--) % 64];
    *kind = event.kind;
    *detail = event.detail;
    return true;
}
namespace PAL {
void systemBeep() { wyzarAXEvent(4, 0); }
}
extern "C" size_t wyzarHeapBytes();
namespace WTF {
ChassisType chassisType() { return ChassisType::Desktop; }
size_t memoryFootprint() { return wyzarHeapBytes(); }
}
namespace WebCore {
class GuestTheme final : public Theme { };
class GuestRenderTheme final : public RenderTheme {
#if ENABLE(VIDEO)
    Vector<String, 2> mediaControlsScripts() final { return { String::fromUTF8(wyzarMediaControlsScript) }; }
#endif
};
Theme& Theme::singleton()
{
    static NeverDestroyed<GuestTheme> theme;
    return theme;
}
RenderTheme& RenderTheme::singleton()
{
    static NeverDestroyed<GuestRenderTheme> theme;
    return theme;
}
class GuestLayer final : public GraphicsLayer {
public:
    GuestLayer(Type type, GraphicsLayerClient& client) : GraphicsLayer(type, client) { }
    void setNeedsDisplay() final { client().notifyFlushRequired(this); }
    void setNeedsDisplayInRect(const FloatRect& rect, ShouldClipToLayer) final
    {
        if (!rect.isEmpty())
            setNeedsDisplay();
    }
};
Ref<GraphicsLayer> GraphicsLayer::create(GraphicsLayerFactory* factory, GraphicsLayerClient& client, Type type)
{
    if (factory)
        return factory->createGraphicsLayer(type, client);
    return adoptRef(*new GuestLayer(type, client));
}
LowPowerModeNotifier::LowPowerModeNotifier(LowPowerModeChangeCallback&& callback)
    : m_callback(WTF::move(callback)) { }
LowPowerModeNotifier::~LowPowerModeNotifier() = default;
bool LowPowerModeNotifier::isLowPowerModeEnabled() const { return m_lowPowerModeEnabled; }
OptionSet<PlatformEvent::Modifier> PlatformKeyboardEvent::currentStateOfModifierKeys() { return { }; }
// No language dictionaries in the fixture.
bool canHyphenate(const AtomString&) { return false; }
size_t lastHyphenLocation(StringView, size_t, const AtomString&) { return 0; }
}
