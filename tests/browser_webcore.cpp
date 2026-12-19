/* Native smoke test. Use release WebCore headers, never the reader subset. */
#include "config.h"
#include "CSSParserTokenRange.h"
#include "CSSPropertyNames.h"
#include "CSSTokenizer.h"
#include "IntRect.h"
#include "HTMLTokenizer.h"
#include "HTMLInputStream.h"
#include "CairoUtilities.h"
#include "WyzarTestPage.h"
#include "LayoutBoxGeometry.h"
#include "Path.h"
#include "SVGPathBuilder.h"
#include "SVGPathParser.h"
#include "SVGPathStringViewSource.h"
#include "SegmentedString.h"
#include "TagName.h"
#include <pal/text/TextCodecUTF8.h>
#include <math.h>
#include <time.h>

using namespace WebCore;
extern "C" double roundeven(double) noexcept;

// Parse all path data in the fixture. Stroke the wave mark from the masthead
// on an isolated surface, independently of document layout and CSS painting.
static bool checkPath(StringView data, bool wave)
{
    Path path;
    SVGPathBuilder builder(path);
    SVGPathStringViewSource source(data);
    if (!SVGPathParser::parse(source, builder) || path.isEmpty())
        return false;
    if (!wave)
        return true;
    auto* geometry = cairo_copy_path(path.platformPath());
    uint32_t pixels[31][38] { };
    auto* surface = cairo_image_surface_create_for_data(reinterpret_cast<unsigned char*>(pixels),
        CAIRO_FORMAT_ARGB32, 38, 31, sizeof(pixels[0]));
    auto* painter = cairo_create(surface);
    cairo_append_path(painter, geometry);
    cairo_path_destroy(geometry);
    cairo_set_line_width(painter, 2.6);
    cairo_stroke(painter);
    cairo_surface_flush(surface);
    bool valid = !cairo_status(painter) && !cairo_surface_status(surface);
    cairo_destroy(painter);
    cairo_surface_destroy(surface);
    return valid && !pixels[4][5] && pixels[13][5] && pixels[20][5] && pixels[27][5];
}

// Exercise the complete offline input through EOF in both guest processes.
// The full DOM and paint path has a separate linker check.
static bool checkPageTokens()
{
    // The title contains an em dash. Split after its first UTF-8 byte.
    std::span<const uint8_t> bytes(tidelinePage);
    auto dash = std::ranges::find(bytes, 0xe2);
    if (dash == bytes.end())
        return false;
    size_t split = dash - bytes.begin() + 1;
    std::unique_ptr<PAL::TextCodec> codec = PAL::TextCodecUTF8::codec();
    bool error = false;
    auto first = codec->decode(bytes.first(split), false, true, error);
    auto second = codec->decode(bytes.subspan(split), true, true, error);
    if (error || first.length() != split - 1 || second.isEmpty() || second[0] != 0x2014)
        return false;
    HTMLInputStream input;
    input.appendToEnd(SegmentedString(WTF::move(first)));
    input.appendToEnd(SegmentedString(WTF::move(second)));
    input.markEndOfFile();
    HTMLTokenizer tokenizer;
    unsigned sections = 0;
    unsigned illustrations = 0;
    unsigned paths = 0;
    bool inStyle = false;
    bool grid = false;
    bool lastSpecies = false;
    bool closed = false;
    while (auto token = tokenizer.nextToken(input.current())) {
        switch (token->type()) {
        case HTMLToken::Type::StartTag: {
            auto tag = findTagName(token->name().span());
            if (tag == TagName::title)
                tokenizer.setRCDATAState();
            if (tag == TagName::style) {
                tokenizer.setRAWTEXTState();
                inStyle = true;
            }
            sections += tag == TagName::section;
            illustrations += tag == TagName::svg;
            if (tag == TagName::path) {
                for (auto& attr : token->attributes()) {
                    if (StringView(attr.name.span()) == "d"_s) {
                        if (!checkPath(StringView(attr.value.span()), !paths))
                            return false;
                        ++paths;
                    }
                }
            }
            break;
        }
        case HTMLToken::Type::EndTag: {
            auto tag = findTagName(token->name().span());
            if (tag == TagName::style)
                inStyle = false;
            if (tag == TagName::html)
                closed = true;
            break;
        }
        case HTMLToken::Type::Character:
            if (inStyle) {
                String stylesheet(token->characters().span());
                CSSTokenizer css(stylesheet);
                auto range = css.tokenRange();
                while (!range.atEnd()) {
                    auto& part = range.consume();
                    if (part.type() == IdentToken && part.value() == "grid-template-columns"_s)
                        grid = true;
                }
            } else if (StringView(token->characters().span()) == "Hermit crab"_s)
                lastSpecies = true;
            break;
        case HTMLToken::Type::EndOfFile:
            return sections == 3 && illustrations == 2 && paths == 26 && grid && lastSpecies && closed;
        default:
            break;
        }
    }
    return false;
}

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
    volatile float x = -2.5f;
    if (roundf(x) != -3 || lroundf(x) != -3 || fmodf(x, 2) != -0.5f || nextafterf(x, 0) != -0x1.3ffffep+1f)
        return 0x20c;
    if (truncf(x) != -2 || remainderf(x, 2) != -.5f || fabsf(logf(-x) - .91629073f) > .000001f)
        return 0x20e;
    volatile double halfway = x;
    if (roundeven(halfway) != -2 || roundeven(-halfway+1) != 4 || !signbit(roundeven(halfway+2)))
        return 0x210;
    struct tm leap { };
    leap.tm_year = 100;
    leap.tm_mon = 2;
    leap.tm_mday = 0;
    if (timegm(&leap) != 951782400 || leap.tm_mon != 1 || leap.tm_mday != 29 || leap.tm_yday != 59
        || mktime(&leap) != 951782400 || leap.tm_isdst)
        return 0x20f;
    time_t epoch = 0;
    auto* utc = localtime(&epoch);
    if (!utc || utc->tm_year != 70 || utc->tm_mon != 0 || utc->tm_mday != 1 || utc->tm_hour != 0)
        return 0x20d;
    if (!checkPageTokens())
        return 0x20b;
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
