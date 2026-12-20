#include "config.h"
#include "WebProcess.h"
#include "WebPage.h"
#include "LoadParameters.h"
#include "WebPageMessages.h"
#include "WebPageProxyMessages.h"
#include "HandleMessage.h"
#include "NavigationActionData.h"
#include "PolicyDecision.h"
#include <WebCore/SharedBuffer.h>
#include <WebCore/FormData.h>
#include <WebCore/SandboxFlags.h>
#include "WebPageCreationParameters.h"
#include "WebProcessCreationParameters.h"
#include "WebProcessMessages.h"
#include "AuxiliaryProcessMessages.h"
#include <WebCore/ProcessIdentity.h>
#include <wtf/MainThread.h>
#include <wtf/RunLoop.h>

namespace {
class Controller final : public IPC::Connection::Client {
public:
    void ref() const final { }
    void deref() const final { }
    void didClose(IPC::Connection&) final { failed = true; }
    void didReceiveInvalidMessage(IPC::Connection&, IPC::MessageName, const Vector<uint32_t>&) final { failed = true; }
    // The parent has already authorized one HTTPS document. Only its
    // main-frame request may commit. Subsequent navigation goes to the UI.
    void decide(WebKit::NavigationActionData&& action, CompletionHandler<void(WebKit::PolicyDecision&&)>&& reply)
    {
        WebKit::PolicyDecision decision;
        if (action.frameInfo.isMainFrame && pending.isValid() && action.request.url() == pending) {
            approved = std::exchange(pending, URL { });
            decision.policyAction = WebCore::PolicyAction::Use;
        } else if (!action.frameInfo.isMainFrame && !pending.isValid()
            && action.request.httpMethod()=="GET"_s && action.request.url().protocolIs("https"_s)
            && action.request.url().string().length()<1536 && childCount<8) {
            // Keep subframe approvals separate from the top-level navigation.
            children[childCount++]={action.frameInfo.frameID,action.request.url()};
            decision.policyAction = WebCore::PolicyAction::Use;
        } else if (action.frameInfo.isMainFrame && !pending.isValid()
            && action.request.httpMethod() == "GET"_s && action.request.url().protocolIs("https"_s)
            && action.request.url().string().length() <= 2048) {
            // A hint only. The UI must check origin and obtain user input.
            requested = action.request.url();
        }
        if (action.frameInfo.isMainFrame && !pending.isValid() &&
            action.request.httpMethod()=="POST"_s && action.request.url().protocolIs("https"_s))
            requestedForm=action.request;
        reply(WTF::move(decision));
    }
    void response(WebKit::FrameInfoData&& frame, std::optional<WebCore::NavigationIdentifier>,
        const WebCore::ResourceResponse& resource, const WebCore::ResourceRequest& request, bool,
        String&&, bool, WebCore::CrossOriginOpenerPolicyValue, CompletionHandler<void(WebKit::PolicyDecision&&)>&& reply)
    {
        WebKit::PolicyDecision decision;
        if (!frame.isMainFrame && resource.mimeType()=="text/html"_s && (resource.httpStatusCode()==200 || resource.httpStatusCode()==400)) {
            for (unsigned i=0;i<childCount;++i) {
                auto& child=children[i];
                if (child.id==frame.frameID && child.url.isValid() && child.url==request.url() && child.url==resource.url()) {
                    child.url=URL { };
                    decision.policyAction=WebCore::PolicyAction::Use;
                    break;
                }
            }
        } else if (frame.isMainFrame && approved.isValid() && request.url()==approved && resource.url()==approved
            && resource.mimeType()=="text/html"_s && (resource.httpStatusCode()==200 || resource.httpStatusCode()==429)) {
            approved = URL { };
            decision.policyAction = WebCore::PolicyAction::Use;
        }
        reply(WTF::move(decision));
    }
    unsigned progress { 0 };
    void started() { progress = 1; }
    void changed(double estimate)
    {
        if (progress && progress < 100 && estimate >= 0 && estimate <= 1)
            progress = std::max(progress, std::min(99u, unsigned(estimate * 100)));
    }
    void finished() { progress = 100; }
    void didReceiveMessage(IPC::Connection& connection, IPC::Decoder& decoder) final
    {
        using namespace Messages::WebPageProxy;
        if (decoder.messageName() == DidStartProgress::name())
            return IPC::handleMessage<DidStartProgress>(connection, decoder, this, &Controller::started);
        if (decoder.messageName() == DidChangeProgress::name())
            return IPC::handleMessage<DidChangeProgress>(connection, decoder, this, &Controller::changed);
        if (decoder.messageName() == DidFinishProgress::name())
            return IPC::handleMessage<DidFinishProgress>(connection, decoder, this, &Controller::finished);
        using Response = Messages::WebPageProxy::DecidePolicyForResponse;
        if (decoder.messageName() == Response::name())
            return IPC::handleMessageAsync<Response>(connection, decoder, this, &Controller::response);
        using Decide = Messages::WebPageProxy::DecidePolicyForNavigationActionAsync;
        if (decoder.messageName() == Decide::name())
            IPC::handleMessageAsync<Decide>(connection, decoder, this, &Controller::decide);
    }
    struct Child { std::optional<WebCore::FrameIdentifier> id; URL url; };
    Child children[8];
    unsigned childCount { 0 };
    URL pending, approved, requested;
    std::optional<WebCore::ResourceRequest> requestedForm;
    IPC::Connection* channel { nullptr };
    bool failed { false };
    bool initialized { false };
    bool ping { false };
};

Controller& ui()
{
    static NeverDestroyed<Controller> instance;
    return instance.get();
}
}

IPC::Connection::Identifier wyzarNetworkEndpoint()
{
    auto pair = IPC::Connection::createConnectionIdentifierPair();
    RELEASE_ASSERT(pair);
    static NeverDestroyed<Controller> broker;
    static NeverDestroyed<Ref<IPC::Connection>> server(IPC::Connection::createServerConnection(WTF::move(pair->server)));
    RELEASE_ASSERT(server.get()->open(broker.get()));
    return IPC::Connection::Identifier { WTF::move(pair->client) };
}

extern "C" unsigned wyzar_start_process(volatile uint64_t* stage)
{
    WTF::initializeMainThread();
    if (stage) *stage = 31;
    auto pair = IPC::Connection::createConnectionIdentifierPair();
    if (!pair || !pair->server.handle)
        return 0x301;
    static NeverDestroyed<Ref<IPC::Connection>> server(IPC::Connection::createServerConnection(WTF::move(pair->server)));
    if (!server.get()->open(ui()))
        return 0x302;
    ui().channel = server.get().ptr();
    if (stage) *stage = 32;
    WebKit::AuxiliaryProcessInitializationParameters init { };
    init.processIdentifier = WebCore::ProcessIdentifier { 1 };
    init.processType = WTF::AuxiliaryProcessType::WebContent;
    init.connectionIdentifier = IPC::Connection::Identifier { WTF::move(pair->client) };
    auto& process = WebKit::WebProcess::singleton();
    if (stage) *stage = 33;
    process.initialize(WTF::move(init));
    if (stage) *stage = 34;
    WebKit::WebProcessCreationParameters parameters { };
    parameters.shouldSuppressMemoryPressureHandler = true;
    if (!server.get()->sendWithAsyncReply(Messages::WebProcess::InitializeWebProcess(WTF::move(parameters)),
        [](WebCore::ProcessIdentity&&) { ui().initialized = true; }))
        return 0x303;
    if (stage) *stage = 35;
    if (!server.get()->sendWithAsyncReply(Messages::AuxiliaryProcess::MainThreadPing(),
        [] { ui().ping = true; }))
        return 0x304;
    auto end = MonotonicTime::now() + 8_s;
    while (!ui().failed && MonotonicTime::now() < end) {
        sched_yield();
        RunLoop::cycle();
        if (ui().initialized && ui().ping && server.get()->isValid()) {
            return 0;
        }
    }
    return ui().failed ? 0x305 : ui().initialized ? 0x306 : 0x307;
}

WebCore::Page* wyzarCreatePage(int width, int height, bool scripts, bool ephemeralError)
{
    using namespace WebKit;
    auto& process = WebProcess::singleton();
    WebPageCreationParameters page {
        .viewSize = { width, height },
        .activityState = { WebCore::ActivityState::IsVisible, WebCore::ActivityState::IsInWindow },
        .drawingAreaIdentifier = DrawingAreaIdentifier { 1 },
        .webPageProxyIdentifier = WebPageProxyIdentifier { 1 },
        .pageGroupData = { .identifier = "Wyzar"_s, .pageGroupID = PageGroupIdentifier { 1 } },
        .visitedLinkTableID = VisitedLinkTableIdentifier { 1 },
        .deviceScaleFactor = 1,
        .viewScaleFactor = 1,
        .userContentControllerParameters = { .identifier = UserContentControllerIdentifier { 1 } },
        .mainFrameIdentifier = WebCore::generateFrameIdentifier(),
        .initialSandboxFlags = WebCore::SandboxFlags::all()
    };
    WebCore::PageIdentifier id { 1 };
    if (scripts) {
        page.initialSandboxFlags.remove(WebCore::SandboxFlag::Scripts);
        // Match allow-scripts: media autoplay and autofocus use the
        // AutomaticFeatures flag too. Audible media still needs a gesture.
        page.initialSandboxFlags.remove(WebCore::SandboxFlag::AutomaticFeatures);
    }
    // Error documents have a fresh worker with no cookie or profile access.
    // Use WebCore's HTTPS origin checks for addressed frame messages. All
    // other sandbox flags and server-imposed restrictions remain in force.
    if (scripts) {
        page.initialSandboxFlags.remove(WebCore::SandboxFlag::Origin);
        page.initialSandboxFlags.remove(WebCore::SandboxFlag::Forms);
    }
    if (!ui().channel || process.webPage(id) || ui().channel->send(
        Messages::WebProcess::CreateWebPage(id, WTF::move(page)), 0) != IPC::Error::NoError)
        return nullptr;
    auto end = MonotonicTime::now() + 8_s;
    while (!ui().failed && ui().channel->isValid() && !process.webPage(id) && MonotonicTime::now() < end) {
        sched_yield();
        RunLoop::cycle();
    }
    auto* result = process.webPage(id);
    return result && result->corePage() && result->drawingArea() ? result->corePage() : nullptr;
}

std::optional<WebCore::ResourceRequest> wyzarTakeForm()
{
    return std::exchange(ui().requestedForm,std::nullopt);
}

const URL& wyzarRequestedNavigation()
{
    return ui().requested;
}

unsigned wyzarPageProgress()
{
    return ui().progress;
}

bool wyzarNavigate(const URL& url)
{
    WebKit::LoadParameters load { };
    ui().pending = url;
    load.request = WebCore::ResourceRequest { URL { url } };
    load.isRequestFromClientOrUserInput = true;
    return ui().channel->send(Messages::WebPage::LoadRequest(WTF::move(load)), WebCore::PageIdentifier { 1 }) == IPC::Error::NoError;
}
