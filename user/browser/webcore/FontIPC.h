#pragma once
#include "ArgumentCoders.h"
#include "Decoder.h"
#include "Encoder.h"
#include <WebCore/FontPlatformData.h>

// Wyzar's Cairo platform record has no operating-system font handle.
// Keep the two alternatives of FontPlatformData::IPCData distinct.
namespace IPC {
template<> struct ArgumentCoder<WebCore::FontPlatformSerializedData> {
    static_assert(std::is_empty_v<WebCore::FontPlatformSerializedData>);
    static void encode(Encoder&, const WebCore::FontPlatformSerializedData&) { }
    static std::optional<WebCore::FontPlatformSerializedData> decode(Decoder&)
    {
        return WebCore::FontPlatformSerializedData { };
    }
};
template<> struct ArgumentCoder<WebCore::CustomFontCreationData> {
    static void encode(Encoder& encoder, const WebCore::CustomFontCreationData& data)
    {
        encoder << data.fontFaceData;
        encoder << data.itemInCollection;
    }
    static std::optional<WebCore::CustomFontCreationData> decode(Decoder& decoder)
    {
        auto bytes = decoder.decode<Vector<uint8_t>>();
        auto item = decoder.decode<String>();
        if (!bytes || !item || !decoder.isValid())
            return std::nullopt;
        return WebCore::CustomFontCreationData { WTF::move(*bytes), WTF::move(*item) };
    }
};
}
