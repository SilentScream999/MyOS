#include "config.h"
#include "WebPage.h"
#include "WebProcess.h"
#include "WebProcessCreationParameters.h"
#include <WebCore/MemoryCache.h>
#include <WebCore/Page.h>
#include <WebCore/Settings.h>
#include <WebCore/PointerCharacteristics.h>

namespace WebKit {
void InitializeWebKit2();
void WebProcess::platformInitializeProcess(const AuxiliaryProcessInitializationParameters&)
{
    InitializeWebKit2();
}
void WebProcess::platformInitializeWebProcess(WebProcessCreationParameters& parameters)
{
    setCacheModel(parameters.cacheModel);
}
void WebProcess::platformSetCacheModel(CacheModel model)
{
    WebCore::MemoryCache::singleton().setDisabled(model==CacheModel::DocumentViewer);
}
void WebProcess::platformTerminate()
{
    WebCore::MemoryCache::singleton().evictResources();
}
void WebPage::platformInitialize(const WebPageCreationParameters&)
{
    if (RefPtr page = corePage())
        page->settings().setAcceleratedCompositingEnabled(false);
}

using WebCore::PointerCharacteristics;

// Wyzar desktop input is a mouse or trackpad. The compositor routes
// both through a single fine pointer with hover support.
bool WebPage::hoverSupportedByPrimaryPointingDevice() const { return true; }
bool WebPage::hoverSupportedByAnyAvailablePointingDevice() const { return true; }

std::optional<PointerCharacteristics> WebPage::pointerCharacteristicsOfPrimaryPointingDevice() const
{
    return PointerCharacteristics::Fine;
}

OptionSet<PointerCharacteristics> WebPage::pointerCharacteristicsOfAllAvailablePointingDevices() const
{
    return PointerCharacteristics::Fine;
}

String WebPage::platformUserAgent(const URL&) const
{
    return "WyzarOS-HTTPS/1"_s;
}
}
