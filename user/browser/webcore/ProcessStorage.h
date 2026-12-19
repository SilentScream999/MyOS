#pragma once
#include <WebCore/NetworkStorageSession.h>
#include <WebCore/HTTPCookieAcceptPolicy.h>
#include <WebCore/SerializedCryptoKeyWrap.h>
#include <WebCore/WrappedCryptoKey.h>

namespace WebCore {
// Only the browser's HTTPS broker owns a cookie jar. Workers have no
// persistent storage access and cannot relax that policy via IPC.
NetworkStorageSession::NetworkStorageSession(PAL::SessionID id, IsInMemoryCookieStore)
    : m_sessionID(id)
    , m_isInMemoryCookieStore(true)
    , m_cookieAcceptPolicy(HTTPCookieAcceptPolicy::Never)
{
}
NetworkStorageSession::~NetworkStorageSession() = default;

void NetworkStorageSession::setCookieAcceptPolicy(HTTPCookieAcceptPolicy)
{
    m_cookieAcceptPolicy = HTTPCookieAcceptPolicy::Never;
}

bool NetworkStorageSession::setCookieFromDOM(const URL&, const SameSiteInfo&, const URL&,
    std::optional<FrameIdentifier>, std::optional<PageIdentifier>, ApplyTrackingPrevention,
    RequiresScriptTrackingPrivacy, const Cookie&, ShouldRelaxThirdPartyCookieBlocking, IsKnownCrossSiteTracker) const
{
    return false;
}

// An empty worker session has no local cookies to remove. Do not forward
// untrusted deletion requests to the parent's authenticated profile.
void NetworkStorageSession::deleteCookie(const Cookie&, CompletionHandler<void()>&& done)
{
    ASSERT(!m_cookieStorage);
    done();
}
void NetworkStorageSession::deleteCookiesForHostnames(std::span<const String>, IncludeHttpOnlyCookies,
    ScriptWrittenCookiesOnly, CompletionHandler<void()>&& done)
{
    ASSERT(!m_cookieStorage);
    done();
}

// The guest implements digest operations only. Reject key material in
// incoming IPC just as the structured clone decoder rejects CryptoKeyTag.
std::optional<WrappedCryptoKey> readSerializedCryptoKey(const Vector<uint8_t>&)
{
    return std::nullopt;
}
}
