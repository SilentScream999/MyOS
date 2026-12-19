#include "config.h"
#include <WebCore/Cookie.h>
#include <WebCore/NetworkStorageSession.h>
#include <WebCore/HTTPCookieAcceptPolicy.h>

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

// No cookie store or cross-host relaxation in the isolated document guest.
void NetworkStorageSession::setCookie(const Cookie&) { }
void NetworkStorageSession::setCookiesFromDOM(const URL&, const SameSiteInfo&, const URL&,
    std::optional<FrameIdentifier>, std::optional<PageIdentifier>, ApplyTrackingPrevention,
    RequiresScriptTrackingPrivacy, const String&, ShouldRelaxThirdPartyCookieBlocking, IsKnownCrossSiteTracker) const { }
void NetworkStorageSession::deleteCookie(const URL&, const URL&, const String&, CompletionHandler<void()>&& done) const
{
    done();
}
bool NetworkStorageSession::getRawCookies(const URL&, const SameSiteInfo&, const URL&,
    std::optional<FrameIdentifier>, std::optional<PageIdentifier>, ApplyTrackingPrevention,
    ShouldRelaxThirdPartyCookieBlocking, Vector<Cookie>& cookies) const
{
    cookies.clear();
    return false;
}
std::pair<String, bool> NetworkStorageSession::cookiesForDOM(const URL&, const SameSiteInfo&, const URL&,
    std::optional<FrameIdentifier>, std::optional<PageIdentifier>, IncludeSecureCookies,
    ApplyTrackingPrevention, ShouldRelaxThirdPartyCookieBlocking, IsKnownCrossSiteTracker) const
{
    return { emptyString(), false };
}
std::pair<String, bool> NetworkStorageSession::cookieRequestHeaderFieldValue(const URL&, const SameSiteInfo&, const URL&,
    std::optional<FrameIdentifier>, std::optional<PageIdentifier>, IncludeSecureCookies,
    ApplyTrackingPrevention, ShouldRelaxThirdPartyCookieBlocking, IsKnownCrossSiteTracker) const
{
    return { emptyString(), false };
}
}
