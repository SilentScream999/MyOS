#include "config.h"
#include "Cookie.h"
#include "CertificateInfo.h"
#include "HTTPParsers.h"
#include "MIMETypeRegistry.h"
#include "NetworkStorageSession.h"
#include "PublicSuffixStore.h"
#include "ResourceResponse.h"
#include "ResourceLoader.h"
#include "ResourceError.h"

namespace WebCore {
// Application resources are private. A document can only fetch through
// the parent HTTPS broker, even if a GLib resource URL reaches this hook.
void ResourceLoader::loadGResource()
{
    didFail(ResourceError("Wyzar"_s, 1, request().url(), "Local resources unavailable"_s));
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
bool PublicSuffixStore::platformIsPublicSuffix(StringView) const { return true; }
String PublicSuffixStore::platformTopPrivatelyControlledDomain(StringView host) const { return host.toString(); }

String ResourceResponse::platformSuggestedFilename() const
{
    auto disposition = httpHeaderField(HTTPHeaderName::ContentDisposition);
    return filenameFromHTTPContentDisposition(disposition).toString();
}
bool MIMETypeRegistry::isApplicationPluginMIMEType(const String&) { return false; }
static constexpr struct { ASCIILiteral extension, mime; } guestTypes[] = {
    { "html"_s, "text/html"_s }, { "htm"_s, "text/html"_s }, { "css"_s, "text/css"_s },
    { "js"_s, "text/javascript"_s }, { "txt"_s, "text/plain"_s }, { "json"_s, "application/json"_s },
    { "svg"_s, "image/svg+xml"_s }, { "png"_s, "image/png"_s }, { "jpg"_s, "image/jpeg"_s },
    { "jpeg"_s, "image/jpeg"_s }, { "webp"_s, "image/webp"_s }, { "gif"_s, "image/gif"_s },
};
String MIMETypeRegistry::preferredExtensionForMIMEType(const String& mime)
{
    for (auto& type : guestTypes) {
        if (equalLettersIgnoringASCIICase(mime, type.mime))
            return type.extension;
    }
    return { };
}
String MIMETypeRegistry::mimeTypeForExtension(StringView extension)
{
    for (auto& type : guestTypes) {
        if (equalLettersIgnoringASCIICase(extension, type.extension))
            return type.mime;
    }
    return { };
}
}

// The TLS session belongs to Browser. A renderer response has no local
// TLS certificate and cannot make authentication decisions.
WebCore::CertificateInfo WebCore::ResourceResponse::platformCertificateInfo(std::span<const std::byte>) const
{
    return { };
}
