#include "config.h"
#include "ProcessStorage.h"
#include "WebPage.h"
#include "WebProcess.h"
#include "NetworkProcessConnection.h"
extern IPC::Connection::Identifier wyzarNetworkEndpoint();
#include "InjectedBundle.h"
#include "EditorState.h"
#include "WebEditorClient.h"
#include <WebCore/LocalFrame.h>
#include <WebCore/DocumentView.h>
#include <WebCore/LocalFrameView.h>
#include <WebCore/UserAgent.h>
#include <WebCore/PlatformKeyboardEvent.h>
#include "WebProcessCreationParameters.h"
#include "SoftwareDrawingArea.h"
#include "IPCUtilities.h"
#include <sys/socket.h>
extern "C" int wyzar_packet_pair(int*);

namespace IPC {
SocketPair createPlatformConnection(int type, unsigned options)
{
    int pair[2];
    if (type != SOCK_SEQPACKET || options != (SetCloexecOnClient | SetCloexecOnServer) || wyzar_packet_pair(pair))
        return { };
    return { { pair[0], UnixFileDescriptor::Adopt }, { pair[1], UnixFileDescriptor::Adopt } };
}
}
#include <WebCore/MemoryCache.h>
#include <WebCore/Page.h>
#include <WebCore/Settings.h>
#include <WebCore/PointerCharacteristics.h>

namespace WebCore {
void PlatformKeyboardEvent::disambiguateKeyDownEvent(Type type, bool legacy)
{
    ASSERT(m_type == Type::KeyDown);
    m_type = type;
    if (legacy)
        return;
    if (type == Type::RawKeyDown) {
        m_text = String();
        m_unmodifiedText = String();
    } else
        m_keyIdentifier = String();
}

String standardUserAgent(const String& name, const String& version)
{
    if (name.isEmpty())
        return "WyzarOS-Browser/0.13 WPEWebKit/2.54.5"_s;
    if (version.isEmpty())
        return makeString("WyzarOS-Browser/0.13 WPEWebKit/2.54.5 "_s, name);
    return makeString("WyzarOS-Browser/0.13 WPEWebKit/2.54.5 "_s, name, '/', version);
}
}

namespace WebKit {
// Guest workers are statically linked. Reject extension requests before
// processing any user data or attempting to load a bundle from disk.
// WebProcess only forwards parameter messages to an initialized bundle.
bool InjectedBundle::initialize(const WebProcessCreationParameters&, RefPtr<API::Object>&&)
{
    return false;
}
void InjectedBundle::setBundleParameter(const String&, std::span<const uint8_t>)
{
    RELEASE_ASSERT_NOT_REACHED();
}
void InjectedBundle::setBundleParameters(std::span<const uint8_t>)
{
    RELEASE_ASSERT_NOT_REACHED();
}

// Hardware keyboard events have no platform IME composition on Wyzar.
void WebEditorClient::handleInputMethodKeydown(WebCore::KeyboardEvent&) { }

// Like WebProcessGLib, the guest has no platform data store or asset
// service extensions. It uses only the fonts embedded in the worker.
void WebProcess::platformSetWebsiteDataStoreParameters(WebProcessDataStoreParameters&&) { }
void WebProcess::grantAccessToAssetServices(Vector<SandboxExtension::Handle>&&) { }
void WebProcess::revokeAccessToAssetServices() { }
void WebProcess::switchFromStaticFontRegistryToUserFontRegistry(Vector<SandboxExtension::Handle>&&) { }
void WebPage::platformDetach()
{
    // No platform accessibility root was registered.
}
void WebPage::getPlatformEditorState(WebCore::LocalFrame& frame, EditorState& state) const
{
    if (state.hasPostLayoutAndVisualData() && frame.view() && !frame.view()->needsLayout())
        state.visualData->rootFrameID = frame.rootFrame().frameID();
}

void InitializeWebKit2();
void AuxiliaryProcess::platformInitialize(const AuxiliaryProcessInitializationParameters& parameters)
{
    RELEASE_ASSERT(parameters.processType == WTF::AuxiliaryProcessType::WebContent);
    RELEASE_ASSERT(parameters.connectionIdentifier);
    RELEASE_ASSERT(RunLoop::isMain());
}
void WebProcess::platformInitializeProcess(const AuxiliaryProcessInitializationParameters&)
{
    InitializeWebKit2();
}
void WebProcess::platformInitializeWebProcess(WebProcessCreationParameters& parameters)
{
    if (!parameters.websiteDataStoreParameters) {
        m_sessionID = PAL::SessionID::legacyPrivateSessionID();
        m_networkProcessConnection = NetworkProcessConnection::create(wyzarNetworkEndpoint(), WebCore::HTTPCookieAcceptPolicy::Never);
    }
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
    return "WyzarOS-Browser/0.13 WPEWebKit/2.54.5"_s;
}
}
