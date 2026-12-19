#pragma once
#include "ArgumentCoders.h"
#include "Decoder.h"
#include "Encoder.h"
#include <WebCore/SoupNetworkProxySettings.h>

// The JSCOnly generator omits WebCoreArgumentCodersSoup.serialization.in.
// Follow its field order and reject unknown modes before reading the map.
namespace IPC {
template<> struct ArgumentCoder<WebCore::SoupNetworkProxySettings> {
    using Settings = WebCore::SoupNetworkProxySettings;
    static void encode(Encoder& encoder, const Settings& settings)
    {
        encoder << static_cast<uint8_t>(settings.mode);
        encoder << settings.defaultProxyURL;
        encoder << settings.ignoreHosts;
        encoder << settings.proxyMap;
    }
    static std::optional<Settings> decode(Decoder& decoder)
    {
        auto mode = decoder.decode<uint8_t>();
        if (!mode || *mode > static_cast<uint8_t>(Settings::Mode::Auto))
            return std::nullopt;
        auto url = decoder.decode<CString>();
        auto hosts = decoder.decode<Vector<CString>>();
        auto proxies = decoder.decode<HashMap<CString, CString>>();
        if (!url || !hosts || !proxies || !decoder.isValid())
            return std::nullopt;
        return Settings(static_cast<Settings::Mode>(*mode), WTF::move(*url), WTF::move(*hosts), WTF::move(*proxies));
    }
};
}
