#include "config.h"
#include "FontCustomPlatformData.h"
#include "FontDescription.h"
#include "FontPlatformData.h"
#include "FontSelectionAlgorithm.h"
#include "ImageUtilities.h"
#include "NativeImage.h"
#include "PNGImageDecoder.h"
#include "SharedBuffer.h"
#include "ScalableImageDecoderFrame.h"
#include "ImageBackingStore.h"
#include "../media.h"
#include <wtf/TZoneMallocInlines.h>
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

// Use the bounded native codecs directly. Re-encoding JPEG/WebP as PNG
// previously compressed and decoded every image a second time.
class GuestBitmapDecoder final : public ScalableImageDecoder {
    WTF_MAKE_TZONE_ALLOCATED(GuestBitmapDecoder);
    bool webp;
    bool decoded=false;
    void decode(bool final)
    {
        if(decoded||!m_data||failed())return;
        BrowserImage image{};
        auto decodeImage=webp?browser_webp:browser_jpeg;
        if(!decodeImage(&image,m_data->span().data(),m_data->size())){
            if(final)setFailed();
            return;
        }
        IntSize size(int(image.width),int(image.height));
        if((!isSizeAvailable()&&!setSize(size))||(isSizeAvailable()&&this->size()!=size)){
            browser_drop_image(&image);setFailed();return;
        }
        if(m_frameBufferCache.isEmpty())m_frameBufferCache.grow(1);
        auto& frame=m_frameBufferCache[0];
        if(!frame.initialize(size,m_premultiplyAlpha)){
            browser_drop_image(&image);setFailed();return;
        }
        auto pixels=frame.backingStore()->pixelsStartingAt(0,0);
        bool alpha=false;
        for(unsigned i=0;i<image.width*image.height;++i){
            uint32_t p=image.pixels[i],a=p>>24;
            alpha|=a!=255;
            if(m_premultiplyAlpha&&a!=255)
                p=(a<<24)|((((p>>16&255)*a+127)/255)<<16)|((((p>>8&255)*a+127)/255)<<8)|((p&255)*a+127)/255;
            pixels[i]=p;
        }
        browser_drop_image(&image);
        frame.setHasAlpha(alpha);
        frame.setDecodingStatus(DecodingStatus::Complete);
        decoded=true;
    }
    void tryDecodeSize(bool final) final {decode(final);}
    ScalableImageDecoderFrame* frameBufferAtIndex(size_t index) final
    {
        if(index||failed())return nullptr;
        if(m_frameBufferCache.isEmpty()||!m_frameBufferCache[0].hasBackingStore())decoded=false;
        decode(isAllDataReceived());
        return decoded?&m_frameBufferCache[0]:nullptr;
    }
public:
    GuestBitmapDecoder(bool isWebp,AlphaOption alpha,GammaAndColorProfileOption gamma)
        : ScalableImageDecoder(alpha,gamma),webp(isWebp) { }
    String filenameExtension() const final {return webp?"webp"_s:"jpg"_s;}
};
WTF_MAKE_TZONE_ALLOCATED_IMPL(GuestBitmapDecoder);

RefPtr<ScalableImageDecoder> ScalableImageDecoder::create(FragmentedSharedBuffer& data, AlphaOption alpha,
    GammaAndColorProfileOption gamma)
{
    if (data.size() < 8)
        return nullptr;
    std::array<uint8_t, 8> signature;
    data.copyTo(std::span { signature });
    if (signature == std::array<uint8_t, 8> { 137, 80, 78, 71, 13, 10, 26, 10 })
        return PNGImageDecoder::create(alpha, gamma);
    if(signature[0]==255&&signature[1]==216)
        return adoptRef(*new GuestBitmapDecoder(false,alpha,gamma));
    if(signature[0]=='R'&&signature[1]=='I'&&signature[2]=='F'&&signature[3]=='F')
        return adoptRef(*new GuestBitmapDecoder(true,alpha,gamma));
    return nullptr;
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
