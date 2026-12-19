#include "config.h"
#include "FontCustomPlatformData.h"
#include "FontDescription.h"
#include "FontPlatformData.h"
#include "FontSelectionAlgorithm.h"
#include "ImageUtilities.h"
#include "NativeImage.h"
#include "PNGImageDecoder.h"
#include "SharedBuffer.h"
#include <cairo.h>
#include <zlib.h>

namespace WebCore {
// The sandbox can only use the packaged font, never a downloadable face.
RefPtr<FontCustomPlatformData> FontCustomPlatformData::create(SharedBuffer&, const String&) { return nullptr; }
RefPtr<FontCustomPlatformData> FontCustomPlatformData::createMemorySafe(SharedBuffer&, const String&) { return nullptr; }
bool FontCustomPlatformData::supportsFormat(const String&) { return false; }
bool FontCustomPlatformData::supportsTechnology(const FontTechnology&) { return false; }
FontPlatformData FontCustomPlatformData::fontPlatformData(const FontDescription& desc, const FontCreationContext&)
{
    return FontPlatformData(desc.computedSize(), isFontWeightBold(desc.weight()),
        isItalic(desc.fontStyleSlope()), desc.orientation(), desc.widthVariant(), desc.textRenderingMode());
}

RefPtr<ScalableImageDecoder> ScalableImageDecoder::create(FragmentedSharedBuffer& data, AlphaOption alpha,
    GammaAndColorProfileOption gamma)
{
    if (data.size() < 8)
        return nullptr;
    std::array<uint8_t, 8> signature;
    data.copyTo(std::span { signature });
    if (signature != std::array<uint8_t, 8> { 137, 80, 78, 71, 13, 10, 26, 10 })
        return nullptr;
    return PNGImageDecoder::create(alpha, gamma);
}

// The guest libpng has no writer. Encode bounded Cairo surfaces as RGBA8
// using unfiltered scanlines and the existing zlib port.
static void appendWord(Vector<uint8_t>& bytes, uint32_t word)
{
    for (int shift = 24; shift >= 0; shift -= 8)
        bytes.append(static_cast<uint8_t>(word >> shift));
}
static void appendChunk(Vector<uint8_t>& output, uint32_t type, std::span<const uint8_t> bytes)
{
    appendWord(output, bytes.size());
    auto start = output.size();
    appendWord(output, type);
    output.append(bytes);
    appendWord(output, crc32(0, output.span().data() + start, bytes.size() + 4));
}
Vector<uint8_t> encodeGuestPNG(const uint8_t*, int, int, int, bool, bool);
Vector<uint8_t> platformEncodeData(const NativeImage& image, const String& mime, std::optional<double>)
{
    auto* surface = image.platformImage().get();
    if (mime != "image/png"_s || !surface || cairo_surface_status(surface)
        || cairo_surface_get_type(surface) != CAIRO_SURFACE_TYPE_IMAGE)
        return { };
    auto format = cairo_image_surface_get_format(surface);
    int width = cairo_image_surface_get_width(surface);
    int height = cairo_image_surface_get_height(surface);
    if ((format != CAIRO_FORMAT_ARGB32 && format != CAIRO_FORMAT_RGB24) || width <= 0 || height <= 0
        || static_cast<size_t>(width) * height > 1024 * 1024)
        return { };
    cairo_surface_flush(surface);
    return encodeGuestPNG(cairo_image_surface_get_data(surface),width,height,
        cairo_image_surface_get_stride(surface),format==CAIRO_FORMAT_RGB24,true);
}

Vector<uint8_t> encodeGuestPNG(const uint8_t* bytes,int width,int height,int stride,bool opaque,bool premultiplied)
{
    if (!bytes || width<=0 || height<=0 || static_cast<size_t>(width)*height>1024*1024)
        return { };
    Vector<uint8_t> raw;
    if (!raw.tryReserveCapacity((width * 4 + 1) * height))
        return { };
    for (int y = 0; y < height; ++y) {
        raw.append(0);
        auto* row = reinterpret_cast<const uint32_t*>(bytes + y * stride);
        for (int x = 0; x < width; ++x) {
            uint32_t pixel = row[x];
            unsigned alpha = opaque ? 255 : pixel >> 24;
            for (int shift : { 16, 8, 0 }) {
                unsigned component = (pixel >> shift) & 255;
                raw.append(!premultiplied ? component : alpha ? std::min(255u, (component * 255 + alpha / 2) / alpha) : 0);
            }
            raw.append(alpha);
        }
    }
    uLongf length = compressBound(raw.size());
    Vector<uint8_t> compressed;
    if (!compressed.tryGrow(length)
        || compress2(compressed.mutableSpan().data(), &length, raw.span().data(), raw.size(), Z_BEST_SPEED) != Z_OK)
        return { };
    Vector<uint8_t> header;
    appendWord(header, width);
    appendWord(header, height);
    for (uint8_t byte : { 8, 6, 0, 0, 0 })
        header.append(byte);
    Vector<uint8_t> output { 137, 80, 78, 71, 13, 10, 26, 10 };
    appendChunk(output, 0x49484452, header.span());
    appendChunk(output, 0x49444154, compressed.span().first(length));
    appendChunk(output, 0x49454e44, { });
    return output;
}
}

// The APNG reader also needs these two helpers from the omitted PNG writer.
extern "C" void png_save_uint_16(unsigned char* dest, unsigned value)
{
    dest[0] = value >> 8;
    dest[1] = value;
}
extern "C" void png_save_uint_32(unsigned char* dest, uint32_t value)
{
    png_save_uint_16(dest, value >> 16);
    png_save_uint_16(dest + 2, value);
}
