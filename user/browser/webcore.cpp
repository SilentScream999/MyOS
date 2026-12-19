// WyzarOS reader adapter for WebCore's streaming HTML tokenizer.
#include "config.h"
#include "HTMLTokenizer.h"
#include <WebCore/Attribute.h>
#include "AtomHTMLToken.h"
#include "WebCore/dom/SpaceSplitString.h"
#include <WebCore/LayoutBoxGeometry.h>
#include <WebCore/InlineFormattingConstraints.h>
#include <wtf/URL.h>
#include "user/tls/http.h"
#include <wtf/text/CString.h>
#include "user/browser/tokens.h"

using namespace WebCore;

extern "C" int reader_class_item(const char* tokens, unsigned index, char* out, unsigned capacity)
{
    if (!capacity)
        return -1;
    out[0] = 0;
    if (!tokens || !*tokens)
        return 0;
    SpaceSplitString classes(AtomString::fromUTF8(tokens), SpaceSplitString::ShouldFoldCase::No);
    if (index < classes.size()) {
        auto token = classes[index].string().utf8();
        if (!native_https::copy(out, capacity, token.data(), token.length()))
            return -1;
    }
    return classes.size();
}

extern "C" int reader_has_class(const char* tokens, const char* value)
{
    if (!tokens || !value || !*value)
        return 0;
    // The tokenizer and selectors use UTF-8. Compare bytes case-sensitively
    // and let WebCore handle HTML's ASCII whitespace separators.
    return SpaceSplitString::spaceSplitStringContainsValue(
        StringView(std::span(reinterpret_cast<const Latin1Character*>(tokens), strlen(tokens))),
        StringView(std::span(reinterpret_cast<const Latin1Character*>(value), strlen(value))),
        SpaceSplitString::ShouldFoldCase::No);
}

extern "C" int reader_box_width(int column, int margin, int width, int start, int end,
                                int minimum, int maximum, int borderPadding)
{
    Layout::BoxGeometry geometry;
    geometry.setTopLeft({ });
    geometry.setBorder({ });
    geometry.setHorizontalMargin({ LayoutUnit(margin), LayoutUnit() });
    geometry.setPadding({ { LayoutUnit(start), LayoutUnit(end) }, { } });
    auto available = std::max(LayoutUnit(1), LayoutUnit(column) - geometry.horizontalMarginBorderAndPadding());
    auto resolve = [&](int value) {
        auto pixels = value < 0 ? LayoutUnit(column * (-value / 10000.0)) : LayoutUnit(value);
        return std::max(LayoutUnit(), pixels - LayoutUnit(borderPadding));
    };
    // CSS sizing resolves max-width first, then min-width. The reader
    // clips overflow to the viewport before giving the line breaker a width.
    auto extent = width ? resolve(width) : available;
    if (maximum)
        extent = std::min(extent, resolve(maximum));
    if (minimum)
        extent = std::max(extent, resolve(minimum));
    geometry.setContentBoxSize({ extent, LayoutUnit(1) });
    LayoutRect content = geometry.contentBox();
    content.intersect(LayoutRect(LayoutUnit(start), LayoutUnit(), available, LayoutUnit(1)));
    Layout::ConstraintsForInFlowContent flow({ content.x(), content.width() }, content.y());
    Layout::ConstraintsForInlineContent line(flow, geometry.marginBorderAndPaddingStart(), geometry.contentBoxSize());
    return std::max(1, line.horizontal().logicalWidth.round());
}

HTMLParserOptions::HTMLParserOptions()
    : scriptingFlag(false), usePreHTML5ParserQuirks(false), enhancedSelect(false),
      enhancedSelectQuirk(false), maximumDOMTreeDepth(0) { }

// Without a DOM tree builder the reader chooses the tokenizer mode itself.
// Do not parse apparent markup inside raw text or script data as links.
static void selectState(HTMLTokenizer& parser, TagName name)
{
    switch (name) {
    case TagName::script:
        parser.setScriptDataState();
        break;
    case TagName::textarea:
    case TagName::title:
        parser.setRCDATAState();
        break;
    case TagName::plaintext:
        parser.setPLAINTEXTState();
        break;
    case TagName::style:
    case TagName::iframe:
    case TagName::xmp:
    case TagName::noembed:
    case TagName::noframes:
        parser.setRAWTEXTState();
        break;
    default:
        break;
    }
}

// Apply the reader's transport restrictions before and after WebKit URL
// normalization. Reject an authority that the two parsers interpret differently.
extern "C" int reader_resolve(const char* base, const char* href, char* out)
{
    native_https::Url origin, expected, parsed;
    char raw[2049];
    if (!href || !out || !origin.parse(base) || strnlen(href, sizeof(raw)) == sizeof(raw)
        || !native_https::resolve(origin, href, raw) || !expected.parse(raw))
        return 0;
    URL url { URL { String::fromUTF8(base) }, String::fromUTF8(href) };
    if (!url.isValid() || url.hasCredentials() || !url.protocolIs("https"_s))
        return 0;
    auto bytes = url.viewWithoutFragmentIdentifier().utf8();
    if (!parsed.parse(bytes.data()) || parsed.port != expected.port || strcmp(parsed.host, expected.host))
        return 0;
    return native_https::copy(out, sizeof(raw), bytes.data(), bytes.length());
}

static void emitText(ReaderSink& sink, std::span<const char16_t> text)
{
    // Keep the conversion buffer small and avoid splitting surrogate pairs.
    while (!text.empty()) {
        size_t n = std::min<size_t>(text.size(), 2048);
        if (n < text.size() && U16_IS_LEAD(text[n - 1]))
            --n;
        auto bytes = StringView(text.first(n)).utf8();
        sink.text(sink.page, bytes.data(), bytes.length());
        text = text.subspan(n);
    }
}

extern "C" int reader_parse(const char* html, int length, ReaderSink* sink)
{
    if (!html || !sink || !sink->tag || !sink->text || length < 0 || length > 512 * 1024)
        return 0;
    auto input = std::span(reinterpret_cast<const char8_t*>(html), static_cast<size_t>(length));
    SegmentedString source(String::fromUTF8ReplacingInvalidSequences(input));
    // A separate NUL segment signals EOF, distinct from embedded NULs.
    source.append(String(std::span<const char>("", 1)));
    source.close();
    // Drop cached attribute atoms before returning to the calling worker.
    struct ClearNames { ~ClearNames() { HTMLNameCache::clear(); } } clearNames;
    HTMLTokenizer parser;
    while (auto token = parser.nextToken(source)) {
        using Type = HTMLToken::Type;
        auto type = token->type();
        if (type == Type::EndOfFile)
            return 1;
        if (type == Type::Character) {
            emitText(*sink, token->characters().span());
            continue;
        }
        if (type != Type::StartTag && type != Type::EndTag)
            continue;
        StringView name(token->name().span());
        // Preserve the original spelling for the reader's UTF-8 callback.
        // WebCore atomizes attribute values and keeps the first duplicate.
        AtomHTMLToken atom(*token);
        bool end = type == Type::EndTag;
        if (!end)
            selectState(parser, atom.tagName());
        if (name.length() > 128)
            continue;
        CString href, alt;
        bool sawHref = false, sawAlt = false;
        if (!end) {
            for (auto& attr : atom.attributes()) {
                StringView key(attr.localName());
                if (!sawHref && key == "href"_s) {
                    sawHref = true;
                    if (attr.value().length() <= 2048)
                        href = attr.value().string().utf8();
                } else if (!sawAlt && key == "alt"_s) {
                    sawAlt = true;
                    if (attr.value().length() <= 4096)
                        alt = attr.value().string().utf8();
                }
            }
        }
        auto tag = name.utf8();
        sink->tag(sink->page, tag.data(), href.data(), alt.data(), end);
        if (!end && sink->attribute) {
            for (auto& attr : atom.attributes()) {
                auto key = StringView(attr.localName());
                if (key != "id"_s && key != "class"_s && key != "style"_s && key != "hidden"_s
                    && key != "type"_s && key != "src"_s && key != "http-equiv"_s)
                    continue;
                auto nameBytes = key.utf8();
                auto value = attr.value().string().utf8();
                sink->attribute(sink->page, nameBytes.data(), value.data() ? value.data() : "");
            }
        }
    }
    return 0;
}
