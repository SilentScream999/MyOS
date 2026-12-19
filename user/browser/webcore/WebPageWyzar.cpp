#include "config.h"
#include "WebPage.h"
#include <WebCore/PointerCharacteristics.h>

namespace WebKit {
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
