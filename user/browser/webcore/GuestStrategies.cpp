#include "config.h"
#include "PlatformStrategies.h"
#include "LoaderStrategy.h"
#include "MediaStrategy.h"
#include "ResourceRequest.h"
#include "ResourceResponse.h"
#include "ResourceError.h"
#include "SubresourceLoader.h"
#include <wtf/NeverDestroyed.h>
#include "MemoryBlobs.h"
#include <wtf/RunLoop.h>
#include "Document.h"
#include "LocalFrame.h"

namespace WebCore {
// Only the restricted page worker installs a delegate. Offline tests
// continue to reject every external request.
using GuestLoad = void(LocalFrame&, CachedResource&, ResourceRequest&&, const ResourceLoaderOptions&,
    CompletionHandler<void(RefPtr<SubresourceLoader>&&)>&&);
GuestLoad* guestLoad;
class OfflineLoader final : public LoaderStrategy {
    enum Reason { Blocked = 1, Cancelled, Unsupported, Missing, Redirect, Insecure, Interrupted };
    static ResourceError error(const URL& url, Reason reason)
    {
        return { "WyzarOffline"_s, reason, url, "External loading disabled"_s,
            reason == Cancelled ? ResourceError::Type::Cancellation : ResourceError::Type::General };
    }
    void loadResource(LocalFrame& frame, CachedResource& resource, ResourceRequest&& request, const ResourceLoaderOptions& options,
        CompletionHandler<void(RefPtr<SubresourceLoader>&&)>&& done) final {
        if (request.url().protocolIsBlob()) {
            auto data=frame.document()?memoryBlobs().data(request.url(),frame.document()->securityOrigin()):nullptr;
            if(!data){done(nullptr);return;}
            auto url=request.url();
            auto type=memoryBlobs().blobType(url);
            if(type.isEmpty())type="application/octet-stream"_s;
            SubresourceLoader::create(frame,resource,WTF::move(request),options,
                [data,url,type,done=WTF::move(done)](RefPtr<SubresourceLoader>&& loader) mutable {
                    RefPtr retained=loader;
                    done(WTF::move(loader));
                    if(!retained||retained->reachedTerminalState())return;
                    RunLoop::currentSingleton().dispatch([retained,data,url,type] {
                        if(retained->reachedTerminalState())return;
                        ResourceResponse response(URL {url},String {type},data->size(),"UTF-8"_s);
                        response.setHTTPStatusCode(200);
                        response.setHTTPHeaderField(HTTPHeaderName::ContentType,type);
                        retained->didReceiveResponse(WTF::move(response),[retained,data] {
                            if(!retained->reachedTerminalState())
                                retained->didReceiveBuffer(*data,data->size(),DataPayloadWholeResource);
                            if(!retained->reachedTerminalState())retained->didFinishLoading(NetworkLoadMetrics {});
                        });
                    });
                });
            return;
        }
        if (guestLoad)
            guestLoad(frame, resource, WTF::move(request), options, WTF::move(done));
        else
            done(nullptr);
    }
    void loadResourceSynchronously(FrameLoader&, ResourceLoaderIdentifier, const ResourceRequest& request,
        ClientCredentialPolicy, const FetchOptions&, const HTTPHeaderMap&, ResourceError& failure,
        ResourceResponse& response, Vector<uint8_t>& data) final
    {
        failure = blockedError(request);
        data.clear();
        response = { };
    }
    void pageLoadCompleted(Page&) final { }
    void browsingContextRemoved(LocalFrame&) final { }
    void remove(ResourceLoader*) final { }
    void setDefersLoading(ResourceLoader&, bool) final { }
    void crossOriginRedirectReceived(ResourceLoader*, const URL&) final { }
    void servePendingRequests(ResourceLoadPriority) final { }
    void suspendPendingRequests() final { }
    void resumePendingRequests() final { }
    void startPingLoad(LocalFrame&, ResourceRequest& request, const HTTPHeaderMap&, const FetchOptions&,
        ContentSecurityPolicyImposition, PingLoadCompletionHandler&& done) final
    {
        if (done)
            done(blockedError(request), ResourceResponse());
    }
    void preconnectTo(FrameLoader&, ResourceRequest&& request, StoredCredentialsPolicy,
        ShouldPreconnectAsFirstParty, PreconnectCompletionHandler&& done) final
    {
        if (done)
            done(blockedError(request));
    }
    void setCaptureExtraNetworkLoadMetricsEnabled(bool) final { }
    bool isOnLine() const final { return false; }
    void addOnlineStateChangeListener(Function<void(bool)>&&) final { }
    void isResourceLoadFinished(CachedResource&, CompletionHandler<void(bool)>&& done) final { done(true); }
    ResourceError cancelledError(const ResourceRequest& r) const final { return error(r.url(), Cancelled); }
    ResourceError blockedError(const ResourceRequest& r) const final { return error(r.url(), Blocked); }
    bool isBlockedError(const ResourceError& e) const final { return e.domain() == "WyzarOffline"_s && e.errorCode() == Blocked; }
    ResourceError blockedByContentBlockerError(const ResourceRequest& r) const final { return blockedError(r); }
    ResourceError cannotShowURLError(const ResourceRequest& r) const final { return error(r.url(), Unsupported); }
    ResourceError interruptedForPolicyChangeError(const ResourceRequest& r) const final { return error(r.url(), Interrupted); }
#if ENABLE(CONTENT_FILTERING)
    ResourceError blockedByContentFilterError(const ResourceRequest& r) const final { return blockedError(r); }
#endif
    ResourceError cannotShowMIMETypeError(const ResourceResponse& r) const final { return error(r.url(), Unsupported); }
    ResourceError fileDoesNotExistError(const ResourceResponse& r) const final { return error(r.url(), Missing); }
    ResourceError httpsUpgradeRedirectLoopError(const ResourceRequest& r) const final { return error(r.url(), Redirect); }
    ResourceError httpNavigationWithHTTPSOnlyError(const ResourceRequest& r) const final { return error(r.url(), Insecure); }
    bool isHttpNavigationWithHTTPSOnlyError(const ResourceError& e) const final { return e.domain() == "WyzarOffline"_s && e.errorCode() == Insecure; }
    ResourceError pluginWillHandleLoadError(const ResourceResponse& r) const final { return error(r.url(), Unsupported); }
};

class GuestStrategies final : public PlatformStrategies {
    class GuestMedia final : public MediaStrategy { };
    OfflineLoader loader;
    GuestMedia media;
    LoaderStrategy* createLoaderStrategy() final { return &loader; }
    MediaStrategy* createMediaStrategy() final { return &media; }
    // GuestClipboard accesses its private pasteboard directly.
    PasteboardStrategy* createPasteboardStrategy() final { return nullptr; }
    BlobRegistry* createBlobRegistry() final { return &memoryBlobs(); }
};

extern "C" void wyzarInstallStrategies()
{
    static NeverDestroyed<GuestStrategies> strategies;
    setPlatformStrategies(&strategies.get());
}
}
