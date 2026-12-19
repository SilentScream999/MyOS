#include "config.h"
#include "user/browser/webcore/channel.h"
#include "user/browser/webcore/ProxyIPC.h"
#include "WebPageMessages.h"
#include "WebPageProxyMessages.h"
#include <wpe/WPEKeyUnicode.h>
#include <wtf/RunLoop.h>
#include <wtf/Threading.h>
#include <wtf/text/AtomStringImpl.h>
#include <WebCore/ServiceWorkerRegistrationKey.h>

// Module loading interns strings via an explicit VM table and releases
// them through the implicit current table. Both paths must find one atom.
extern "C" bool wyzar_atom_probe()
{
    auto key = String::fromUTF8("wyzar-module-atom-probe");
    auto atom = AtomStringImpl::addWithStringTableProvider(WTF::Thread::currentSingleton(), key.impl());
    auto second = AtomStringImpl::add("wyzar-module-atom-probe"_s);
    return atom && atom.get() == second.ptr();
}

// Exercise the upstream worker scope and storage partition checks in the
// guest without granting a page permission to register a worker.
extern "C" bool wyzar_registration_probe()
{
    using namespace WebCore;
    auto top = SecurityOriginData::fromURL(URL { "https://example.invalid/"_s });
    auto other = SecurityOriginData::fromURL(URL { "https://other.invalid/"_s });
    ServiceWorkerRegistrationKey key { SecurityOriginData { top }, URL { "https://example.invalid/app/"_s } };
    auto restored = ServiceWorkerRegistrationKey::fromDatabaseKey(key.toDatabaseKey());
    URL client { "https://example.invalid/app/index.html"_s };
    return restored && *restored == key && restored->isMatching(top, client)
        && !restored->isMatching(other, client)
        && !restored->isMatching(top, URL { "https://example.invalid/application/"_s })
        && !restored->isMatching(top, URL { "https://example.invalid:8443/app/"_s });
}

using namespace WyzarWebKit;
using Scale = Messages::WebPage::DidScaleView;
using Changed = Messages::WebPageProxy::ViewScaleFactorDidChange;
constexpr uint64_t pageID = 17;

template<typename Message>
static auto receiveScale(uint32_t peer) -> std::optional<double>
{
    alignas(8) uint8_t bytes[IPC_MAX];
    for (unsigned retry = 0; retry < 1000; ++retry) {
        int length = browser_ipc(peer, IPC_RECV, bytes, sizeof(bytes));
        if (length == IPC_AGAIN) {
            native_platform_call(35, 5, 0, 0);
            continue;
        }
        if (length <= 0 || length > static_cast<int>(sizeof(bytes)))
            return std::nullopt;
        auto args = decode<Message>(std::span(bytes, static_cast<size_t>(length)), pageID);
        if (!args)
            return std::nullopt;
        return std::get<0>(*args);
    }
    return std::nullopt;
}

extern "C" unsigned webcore_measure(double, double*);

// This child only exercises the message transport and selected WebCore code.
// It does not construct a WebKit::WebPage or dispatch arbitrary messages.
extern "C" unsigned webcore_child()
{
    if (browser_ipc(0, IPC_RESTRICT_PAGE, nullptr, 0) != 0 || browser_ipc(0, IPC_SPAWN, nullptr, 0) != -1)
        return 1;
    auto scale = receiveScale<Scale>(0);
    if (!scale || *scale != 1.25)
        return 2;
    double measured = 0;
    if (webcore_measure(*scale, &measured) || measured != 155)
        return 3;
    return send(0, pageID, Changed(measured / 124)) ? 0 : 4;
}

extern "C" unsigned jsc_test_page()
{
    if (wpe_keyval_to_unicode(wpe_unicode_to_keyval(0x03bb)) != 0x03bb)
        return 0x210;
    double measured = 0;
    if (unsigned failure = webcore_measure(1, &measured))
        return failure;
    using Proxy = WebCore::SoupNetworkProxySettings;
    Proxy settings(Proxy::Mode::Custom);
    settings.defaultProxyURL = CString("https://proxy.invalid");
    settings.ignoreHosts.append(CString("local.invalid"));
    settings.proxyMap.add(CString("https"), settings.defaultProxyURL);
    IPC::Encoder record(Scale::name(), pageID);
    record << settings;
    auto reader = IPC::Decoder::create(record.span(), { });
    if (!reader)
        return 0x214;
    auto restored = reader->decode<Proxy>();
    if (!restored || restored->mode != settings.mode || restored->defaultProxyURL != settings.defaultProxyURL
        || restored->ignoreHosts != settings.ignoreHosts || restored->proxyMap != settings.proxyMap
        || reader->currentBufferOffset() != record.span().size())
        return 0x215;
    IPC::Encoder invalid(Scale::name(), pageID);
    invalid << static_cast<uint8_t>(255);
    auto malformed = IPC::Decoder::create(invalid.span(), { });
    if (!malformed || malformed->decode<Proxy>())
        return 0x216;
    IPC::Encoder encoder(Scale::name(), pageID);
    Scale(1.25).encode(encoder);
    auto bytes = encoder.span();
    if (!decode<Scale>(bytes, pageID) || decode<Scale>(bytes.first(bytes.size() - 1), pageID)
        || decode<Scale>(bytes, pageID + 1) || decode<Changed>(bytes, pageID))
        return 0x211;
    auto pid = browser_spawn("/share/system/webcore-test.wiz");
    if (pid <= 0 || pid > UINT32_MAX)
        return 0x212;
    // The parent is the JS worker. Drive the C-loop port's generic event
    // loop explicitly, keeping pending callbacks independent of stack data.
    static unsigned deliveries;
    static unsigned timerFires;
    auto& loop = RunLoop::currentSingleton();
    loop.dispatch([pid] {
        if (send(pid, pageID, Scale(1.25)))
            ++deliveries;
    });
    auto timer = loop.dispatchAfter(WTF::Seconds { 0 }, [] { ++timerFires; });
    RunLoop::cycle();
    RunLoop::cycle();
    bool sent = deliveries == 1 && timerFires == 1;
    auto reply = sent ? receiveScale<Changed>(pid) : std::nullopt;
    uint64_t code = 0;
    for (unsigned retry = 0; retry < 1000; ++retry) {
        auto status = native_platform_call(212, pid, reinterpret_cast<uintptr_t>(&code), 0);
        if (status == pid) {
            if (code)
                return 0x220 + code;
            return reply && *reply == 1.25 ? 0 : 0x213;
        }
        if (status != 0)
            break;
        native_platform_call(35, 5, 0, 0);
    }
    browser_ipc(pid, IPC_CLOSE, nullptr, 0);
    return 0x214;
}
