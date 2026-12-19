#pragma once
#include <WebCore/NetworkStorageSession.h>
#include <WebCore/HTTPCookieAcceptPolicy.h>
#include <WebCore/SerializedCryptoKeyWrap.h>
#include <WebCore/WrappedCryptoKey.h>

namespace WebCore {
// The guest implements digest operations only. Reject key material in
// incoming IPC just as the structured clone decoder rejects CryptoKeyTag.
std::optional<WrappedCryptoKey> readSerializedCryptoKey(const Vector<uint8_t>&)
{
    return std::nullopt;
}
}
