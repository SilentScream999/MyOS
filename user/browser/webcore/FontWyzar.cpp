#include "config.h"
#include "Font.h"
#include "FontCache.h"
#include "FontCustomPlatformData.h"
#include "SharedBuffer.h"
#include "SystemFontDatabase.h"
#include "FontDescription.h"
#include "FontPlatformData.h"
#include "FontSelectionAlgorithm.h"
#include "WyzarFont.h"

extern "C" void wyzar_select_font(unsigned);
extern "C" unsigned wyzar_font_index(cairo_scaled_font_t*);

namespace WebCore {

FontCustomPlatformData::~FontCustomPlatformData() = default;

// The bundled family is implicit in the Cairo port. Its style, size
// and orientation travel separately in the generated FontMetadata.
FontPlatformData::IPCData FontPlatformData::toIPCData() const
{
    return FontPlatformSerializedData { };
}

std::optional<FontPlatformData> FontPlatformData::fromIPCData(const FontMetadata& metadata, IPCData&& data)
{
    if (!std::holds_alternative<FontPlatformSerializedData>(data)
        || !(metadata.pointSize>0 && metadata.pointSize<=4096))
        return std::nullopt;
    FontPlatformData result(metadata.pointSize,metadata.isSyntheticBold,metadata.isSyntheticOblique,
        metadata.orientation,metadata.widthVariant,metadata.textRenderingMode);
    if (!result.scaledFont()) return std::nullopt;
    return result;
}

Vector<String> FontCache::systemFontFamilies()
{
    return { "Selawik"_s };
}

// A regular zero-size face collides with WebCore's empty font-cache
// key. Keep the CSS description intact and use the smallest FreeType
// unit for the backing font and the matching cache entry.
static float backingSize(const FontDescription& desc)
{
    return desc.computedSize() > 0 ? desc.computedSize() : 1.f / 64;
}

// Only Selawik is selectable by name. Fallback faces are private to
// character cluster selection and do not expose a system font database.
std::unique_ptr<FontPlatformData> FontCache::createFontPlatformData(const FontDescription& desc,
    const AtomString& family, const FontCreationContext&, OptionSet<FontLookupOptions> options)
{
    if (options.contains(FontLookupOptions::ExactFamilyNameMatch) && !equalLettersIgnoringASCIICase(family, "selawik"_s))
        return nullptr;
    auto data = makeUnique<FontPlatformData>(backingSize(desc), isFontWeightBold(desc.weight()),
        isItalic(desc.fontStyleSlope()), desc.orientation(), desc.widthVariant(), desc.textRenderingMode());
    if (!data->scaledFont())
        return nullptr;
    return data;
}

Ref<Font> FontCache::lastResortFallbackFont(const FontDescription& desc)
{
    return fontForPlatformData(FontPlatformData(backingSize(desc), isFontWeightBold(desc.weight()),
        isItalic(desc.fontStyleSlope()), desc.orientation(), desc.widthVariant(), desc.textRenderingMode()));
}

Vector<FontSelectionCapabilities> FontCache::getFontSelectionCapabilitiesInFamily(
    const AtomString& family, AllowUserInstalledFonts)
{
    if (equalLettersIgnoringASCIICase(family, "selawik"_s))
        return { FontSelectionCapabilities { } };
    return { };
}

RefPtr<Font> FontCache::systemFallbackForCharacterCluster(const FontDescription& desc, const Font& original,
    IsForPlatformFont, PreferColoredFont, StringView cluster)
{
    for (unsigned family=0; family<3; ++family) {
        if (family==wyzar_font_index(original.platformData().scaledFont()))
            continue;
        // Only the synchronous platform constructor consults this selector.
        wyzar_select_font(family);
        FontPlatformData data(backingSize(desc), isFontWeightBold(desc.weight()),
            isItalic(desc.fontStyleSlope()), desc.orientation(), desc.widthVariant(), desc.textRenderingMode());
        wyzar_select_font(0);
        if (!data.scaledFont())
            continue;
        auto fallback = fontForPlatformData(data);
        if (fallback->canRenderCombiningCharacterSequence(cluster))
            return fallback;
    }
    return nullptr;
}

auto SystemFontDatabase::platformSystemFontShorthandInfo(FontShorthand) -> SystemFontShorthandInfo
{
    return { AtomString("Selawik"_s), 16, normalWeightValue() };
}

bool FontCache::isSystemFontForbiddenForEditing(const String& family)
{
    return !equalLettersIgnoringASCIICase(family, "selawik"_s);
}

// The bundled faces are immutable. WebCore itself clears the family and
// shorthand caches, and there is no OS font registry to invalidate.
void SystemFontDatabase::platformInvalidate() { }
void FontCache::platformInvalidate() { }

void FontCache::platformInit()
{
    // No system font database. The memory face is initialized on first use.
}

ASCIILiteral FontCache::platformAlternateFamilyName(const String&)
{
    return "Selawik"_s;
}

bool FontPlatformData::platformIsEqual(const FontPlatformData& other) const
{
    // The caller also compares the full font metadata.
    return m_customPlatformData == other.m_customPlatformData
        && wyzar_font_index(scaledFont()) == wyzar_font_index(other.scaledFont());
}

unsigned FontPlatformData::hash() const
{
    return WTF::computeHash(wyzar_font_index(scaledFont()), size(), syntheticBold(), syntheticOblique(), orientation());
}

String FontPlatformData::familyName() const
{
    if (wyzar_font_index(scaledFont())==1) return "DejaVu Sans"_s;
    if (wyzar_font_index(scaledFont())==2) return "Droid Sans Fallback"_s;
    return "Selawik"_s;
}

bool FontPlatformData::isFixedPitch() const
{
    return false;
}

} // namespace WebCore
