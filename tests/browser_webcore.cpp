/* Native smoke test. Use release WebCore headers, never the reader subset. */
#include "config.h"
#include "CSSParserTokenRange.h"
#include "CSSPropertyNames.h"
#include "CSSTokenizer.h"
#include "CairoUtilities.h"
#include "IntRect.h"
#include "HTMLTokenizer.h"
#include "LayoutBoxGeometry.h"
#include "SegmentedString.h"
#include "TagName.h"

using namespace WebCore;

// Exercise the actual WebCore Cairo surface copy, including its clipping
// and translation. Guards detect both missing and excess painted pixels.
static bool checkPixels(int width)
{
    constexpr int stride = 160;
    constexpr uint32_t color = 0xff2870c8;
    uint32_t src[stride * 4];
    uint32_t dst[stride * 4] { };
    for (auto& pixel : src)
        pixel = color;
    auto surface = [](uint32_t* pixels) {
        return cairo_image_surface_create_for_data(reinterpret_cast<unsigned char*>(pixels),
            CAIRO_FORMAT_ARGB32, stride, 4, stride * sizeof(uint32_t));
    };
    auto* from = surface(src);
    auto* to = surface(dst);
    copyRectFromOneSurfaceToAnother(from, to, { }, IntRect(0, 0, width, 2), IntSize(2, 1));
    cairo_surface_flush(to);
    bool valid = !cairo_surface_status(from) && !cairo_surface_status(to);
    cairo_surface_destroy(to);
    cairo_surface_destroy(from);
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < stride; ++x) {
            bool inside = y >= 1 && y < 3 && x >= 2 && x < 2 + width;
            if (dst[y * stride + x] != (inside ? color : 0))
                return false;
        }
    }
    return valid;
}

extern "C" unsigned webcore_measure(double scale, double* measured)
{
    HTMLTokenizer tokenizer;
    SegmentedString input { String("<DIV style='width: 96px'>A&amp;B</div>"_s) };
    auto start = tokenizer.nextToken(input);
    if (!start || start->type() != HTMLToken::Type::StartTag || findTagName(start->name().span()) != TagName::div)
        return 0x201;
    if (start->attributes().size() != 1 || findCSSProperty("width", 5) != CSSPropertyID::CSSPropertyWidth)
        return 0x202;
    auto& attr = start->attributes()[0];
    String declaration(attr.value.span());
    if (StringView(attr.name.span()) != "style"_s)
        return 0x207;
    start.clear();
    auto text = tokenizer.nextToken(input);
    if (!text || text->type() != HTMLToken::Type::Character || StringView(text->characters().span()) != "A&B"_s)
        return 0x208;
    text.clear();
    auto end = tokenizer.nextToken(input);
    if (!end || end->type() != HTMLToken::Type::EndTag || findTagName(end->name().span()) != TagName::div)
        return 0x209;
    CSSTokenizer css(declaration);
    auto tokens = css.tokenRange();
    if (tokens.consume().value() != "width"_s || tokens.consumeIncludingWhitespace().type() != ColonToken)
        return 0x203;
    auto& width = tokens.consume();
    if (width.type() != DimensionToken)
        return 0x300 + width.type();
    if (width.unitType() != CSSUnitType::CSS_PX || width.numericValue() != 96)
        return 0x206;
    if (!tokens.atEnd())
        return 0x204;

    Layout::BoxGeometry box;
    box.setContentBoxWidth(LayoutUnit(width.numericValue()));
    box.setHorizontalPadding({ LayoutUnit(5), LayoutUnit(7) });
    box.setHorizontalBorder({ LayoutUnit(2), LayoutUnit(2) });
    box.setHorizontalMargin({ LayoutUnit(8), LayoutUnit(4) });
    if (box.borderBoxWidth() != 112 || box.marginBoxWidth() != 124)
        return 0x205;
    *measured = box.marginBoxWidth().toDouble() * scale;
    return checkPixels(static_cast<int>(box.borderBoxWidth().toDouble() * scale)) ? 0 : 0x20a;
}
