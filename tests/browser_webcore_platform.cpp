#include "config.h"
#include "ImageUtilities.h"
#include "NativeImage.h"
#include "ScalableImageDecoder.h"
#include "SharedBuffer.h"
#include "SharedMemory.h"
#include "LoaderStrategy.h"
#include <JavaScriptCore/JavaScript.h>
#include <cairo.h>
#include "Pasteboard.h"
#include "PasteboardContext.h"
#include "PlatformStrategies.h"
#include "SerializedScriptValue.h"
#include <pal/crypto/CryptoDigest.h>
#include <wtf/FileSystem.h>

using namespace WebCore;

static bool cloneCycle(JSGlobalContextRef context)
{
    auto source = JSStringCreateWithUTF8CString("const item = { n: 42 }; item.self = item; item");
    JSValueRef exception = nullptr;
    auto value = JSEvaluateScript(context, source, nullptr, nullptr, 1, &exception);
    JSStringRelease(source);
    if (!value || exception)
        return false;
    auto clone = SerializedScriptValue::create(context, value, &exception);
    if (!clone || exception)
        return false;
    auto copy = clone->deserialize(context, &exception);
    if (!copy || exception || !JSValueIsObject(context, copy) || JSValueIsStrictEqual(context, copy, value))
        return false;
    auto object = JSValueToObject(context, copy, &exception);
    auto self = JSStringCreateWithUTF8CString("self");
    auto circular = JSObjectGetProperty(context, object, self, &exception);
    JSStringRelease(self);
    return !exception && circular && JSValueIsStrictEqual(context, copy, circular);
}

static bool pngRoundTrip()
{
    uint32_t pixels[] = { 0xff133c3d, 0xffff7950 };
    auto image = NativeImage::create(adoptRef(cairo_image_surface_create_for_data(
        reinterpret_cast<unsigned char*>(pixels), CAIRO_FORMAT_ARGB32, 2, 1, 8)));
    if (!image)
        return false;
    auto buffer = SharedBuffer::create(platformEncodeData(*image, "image/png"_s, std::nullopt));
    auto decoder = ScalableImageDecoder::create(buffer.get(), AlphaOption::Premultiplied,
        GammaAndColorProfileOption::Ignored);
    if (!decoder)
        return false;
    decoder->setData(buffer.get(), true);
    if (decoder->size() != IntSize(2, 1))
        return false;
    auto decoded = decoder->createFrameImageAtIndex(0);
    return decoded && !memcmp(cairo_image_surface_get_data(decoded.get()), pixels, sizeof(pixels));
}

extern "C" unsigned wyzarCheckPlatform()
{
    {
        auto memory = SharedMemory::allocate(4097);
        if (!memory || memory->createHandle(SharedMemory::Protection::ReadWrite))
            return 0x251;
        memory->mutableSpan()[4096] = 71;
        auto handle = memory->createHandle(SharedMemory::Protection::ReadOnly);
        if (!handle)
            return 0x252;
        SharedMemoryHandle copy(*handle);
        handle.reset();
        memory->mutableSpan()[4096] = 5;
        auto mapped = SharedMemory::map(WTF::move(copy), SharedMemory::Protection::ReadOnly);
        if (!mapped || mapped->size() != 4097 || mapped->span()[4096] != 71)
            return 0x253;
    }
    if (!platformStrategies() || platformStrategies()->loaderStrategy()->isOnLine())
        return 0x230;
    auto board = Pasteboard::createForCopyAndPaste(nullptr);
    board->writePlainText("Low tide"_s, Pasteboard::CanSmartReplace);
    auto other = Pasteboard::createForCopyAndPaste(nullptr);
    if (!other->canSmartReplace() || other->readString("text/plain"_s) != "Low tide"_s)
        return 0x231;
    other->clear();
    if (board->hasData() || board->canSmartReplace())
        return 0x232;
    auto path = FileSystem::pathByAppendingComponent("/test/"_s, "page.html"_s);
    if (path != "/test/page.html"_s || FileSystem::parentPath(path) != "/test"_s
        || FileSystem::pathFileName(path) != "page.html"_s || FileSystem::fileExists(path))
        return 0x233;
    auto clone = SerializedScriptValue::create("Tideline"_s);
    if (!clone || clone->toString() != "Tideline"_s)
        return 0x234;
    using Digest = PAL::Crypto::CryptoDigest;
    auto sha = Digest::create(Digest::Algorithm::SHA_256);
    if (!sha)
        return 0x235;
    constexpr uint8_t abc[] = { 'a', 'b', 'c' };
    sha->addBytes(abc);
    if (!equalLettersIgnoringASCIICase(sha->toHexString(),
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"_s))
        return 0x236;
    auto context = JSGlobalContextCreate(nullptr);
    if (!context)
        return 0x237;
    bool cloned = cloneCycle(context);
    JSGlobalContextRelease(context);
    if (!cloned)
        return 0x238;
    if (!pngRoundTrip())
        return 0x239;
    return 0;
}
