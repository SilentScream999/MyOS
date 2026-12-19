// In-memory peer for the real page worker. No host network or writable files.
#include "user/browser/webcore/PageWire.h"
#include <string.h>
using namespace WebFrame;
extern "C" volatile uint64_t jsc_probe[5];
extern "C" unsigned wyzar_start_process(volatile uint64_t*);
extern "C" unsigned render_web_frame();
static bool painted, received;
extern "C" bool wyzar_registration_probe();
// Exercise a large main response through the restricted request loader.
static constexpr unsigned documentBytes = 128 * 1024;
static const char html[] = "<!doctype html><body style='background:#123456'><h1>Test</h1><script>document.title='Ready'</script>";

extern "C" int web_resource(void*, unsigned, unsigned) { return 0; }
extern "C" int __wrap_web_publish(const uint32_t* pixels, unsigned width, unsigned height)
{
    painted = width == 900 && height == 500 && pixels[width * height - 1] == 0xff123456;
    return 1;
}
extern "C" int __wrap_web_transfer(unsigned send, void* buffer, unsigned bytes)
{
    if (send) {
        if (bytes == sizeof(Reply)) {
            auto& reply = *static_cast<Reply*>(buffer);
            received = reply.valid() && !strcmp(reply.title, "Ready");
        }
        return 1;
    }
    if (bytes == sizeof(Load)) {
        Load load { };
        load.view.columns = 900;
        load.view.rows = 500;
        load.allowActive = 1;
        load.version = magic;
        load.length = documentBytes;
        strcpy(load.url, "https://example.invalid/");
        memcpy(buffer, &load, sizeof(load));
        return 1;
    }
    if (bytes != documentBytes)
        return 0;
    memset(buffer, ' ', bytes);
    memcpy(buffer, html, sizeof(html)-1);
    return 1;
}
extern "C" unsigned wyzar_process_probe()
{
    if (auto failure = wyzar_start_process(jsc_probe))
        return failure;
    if (!wyzar_registration_probe())
        return 0x322;
    jsc_probe[0] = 36;
    if (auto failure = render_web_frame())
        return 0x310 + failure;
    return !painted ? 0x320 : !received ? 0x321 : 0;
}
