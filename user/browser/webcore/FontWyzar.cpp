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

namespace WebCore {

FontCustomPlatformData::~FontCustomPlatformData() = default;

// The static guest has one packaged face. Match family names exactly when
// requested, otherwise CSS may fall through to the packaged fallback.
std::unique_ptr<FontPlatformData> FontCache::createFontPlatformData(const FontDescription& desc,
    const AtomString& family, const FontCreationContext&, OptionSet<FontLookupOptions> options)
{
    if (options.contains(FontLookupOptions::ExactFamilyNameMatch) && !equalLettersIgnoringASCIICase(family, "selawik"_s))
        return nullptr;
    auto data = makeUnique<FontPlatformData>(desc.computedSize(), isFontWeightBold(desc.weight()),
        isItalic(desc.fontStyleSlope()), desc.orientation(), desc.widthVariant(), desc.textRenderingMode());
    if (!data->scaledFont())
        return nullptr;
    return data;
}

Ref<Font> FontCache::lastResortFallbackFont(const FontDescription& desc)
{
    return fontForPlatformData(FontPlatformData(desc.computedSize(), isFontWeightBold(desc.weight()),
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
    auto fallback = lastResortFallbackFont(desc);
    if (fallback.ptr() == &original || !fallback->canRenderCombiningCharacterSequence(cluster))
        return nullptr;
    return fallback;
}

auto SystemFontDatabase::platformSystemFontShorthandInfo(FontShorthand) -> SystemFontShorthandInfo
{
    return { AtomString("Selawik"_s), 16, normalWeightValue() };
}

bool FontCache::isSystemFontForbiddenForEditing(const String& family)
{
    return !equalLettersIgnoringASCIICase(family, "selawik"_s);
}

// The bundled face is immutable. WebCore itself clears the family and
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
    return m_customPlatformData == other.m_customPlatformData;
}

unsigned FontPlatformData::hash() const
{
    return WTF::computeHash(size(), syntheticBold(), syntheticOblique(), orientation());
}

String FontPlatformData::familyName() const
{
    return "Selawik"_s;
}

bool FontPlatformData::isFixedPitch() const
{
    return false;
}

} // namespace WebCore
