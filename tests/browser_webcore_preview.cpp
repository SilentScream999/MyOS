// Offline component test for the static guest. The small tree and box
// walker here let us inspect results before the Page link is available.
// No navigation, script, style imports, or external fonts and images.
#include "config.h"
#include "CSSParserTokenRange.h"
#include "CSSTokenizer.h"
#include "HTMLInputStream.h"
#include "HTMLTokenizer.h"
#include "FontPlatformData.h"
#include "LayoutBoxGeometry.h"
#include "Path.h"
#include "SVGPathBuilder.h"
#include "SVGPathParser.h"
#include "SVGPathStringViewSource.h"
#include "WyzarFont.h"
#include "WyzarTestPage.h"
#include <pal/text/TextCodecUTF8.h>
#include <wtf/text/CString.h>
#include <string>
#include <vector>

namespace Preview {
using namespace WebCore;
using Text = std::string;
using View = std::string_view;
constexpr int viewport = 1200;
constexpr int height = 800;

Text utf8(StringView s)
{
    auto bytes = s.utf8();
    return Text(bytes.data(), bytes.length());
}

struct Style {
    double size = 16, leading = 1.2, tracking = 0;
    bool caps = false, bold = false, italic = false;
    Text ink = "000000";
};

struct Node {
    Text tag, text;
    bool before = false;
    std::vector<std::pair<Text, Text>> attrs;
    Node* parent = nullptr;
    std::vector<std::unique_ptr<Node>> children;
    View attr(View key) const
    {
        for (auto& [k, v] : attrs) {
            if (k == key)
                return v;
        }
        return {};
    }
    Node* find(View name, View id = {})
    {
        if ((!name.empty() && tag == name) || (!id.empty() && attr("id") == id))
            return this;
        for (auto& c : children) {
            if (auto* match = c->find(name, id))
                return match;
        }
        return nullptr;
    }
    Node* append(Text name)
    {
        auto& c = children.emplace_back(std::make_unique<Node>());
        c->tag = std::move(name);
        c->parent = this;
        return c.get();
    }
};

bool parse(Node& root, String& stylesheet)
{
    HTMLInputStream input;
    std::unique_ptr<PAL::TextCodec> codec = PAL::TextCodecUTF8::codec();
    bool error = false;
    input.appendToEnd(SegmentedString(codec->decode(tidelinePage, true, true, error)));
    if (error)
        return false;
    input.markEndOfFile();
    HTMLTokenizer scanner;
    Node* current = &root;
    unsigned depth = 0;
    while (auto token = scanner.nextToken(input.current())) {
        switch (token->type()) {
        case HTMLToken::Type::StartTag: {
            auto* child = current->append(utf8(StringView(token->name().span())));
            for (auto& a : token->attributes())
                child->attrs.emplace_back(utf8(StringView(a.name.span())), utf8(StringView(a.value.span())));
            auto& tag = child->tag;
            if (tag == "style")
                scanner.setRAWTEXTState();
            if (tag == "title")
                scanner.setRCDATAState();
            if (tag == "meta" || tag == "br" || tag == "img" || token->selfClosing())
                break;
            if (++depth > 48)
                return false;
            current = child;
            break;
        }
        case HTMLToken::Type::EndTag:
            if (!depth || current->tag != utf8(StringView(token->name().span())))
                return false;
            current = current->parent;
            --depth;
            break;
        case HTMLToken::Type::Character: {
            String value(token->characters().span());
            if (current->tag == "style")
                stylesheet = value;
            else if (utf8(value).find_first_not_of(" \t\n\r") != Text::npos)
                current->append("#text")->text = utf8(value);
            break;
        }
        case HTMLToken::Type::EndOfFile:
            return !depth && !stylesheet.isEmpty();
        default:
            break;
        }
    }
    return false;
}

bool matches(const Node& node, View selector)
{
    if (node.before)
        return selector.ends_with(":before") && matches(*node.parent, selector.substr(0, selector.size()-7));
    auto space = selector.rfind(' ');
    if (space != View::npos) {
        if (!matches(node, selector.substr(space + 1)))
            return false;
        for (auto* p = node.parent; p; p = p->parent) {
            if (matches(*p, selector.substr(0, space)))
                return true;
        }
        return false;
    }
    if (selector.ends_with(":first-child") || selector.ends_with(":last-child")) {
        if (!node.parent)
            return false;
        auto& siblings = node.parent->children;
        auto& edge = selector.ends_with(":first-child") ? siblings.front() : siblings.back();
        if (edge.get() != &node)
            return false;
        selector = selector.substr(0, selector.find(':'));
    }
    if (selector.starts_with('#'))
        return node.attr("id") == selector.substr(1);
    if (selector.starts_with('.')) {
        auto classes = node.attr("class");
        while (!classes.empty()) {
            auto sep = classes.find(' ');
            if (classes.substr(0, sep) == selector.substr(1))
                return true;
            if (sep == View::npos)
                break;
            classes.remove_prefix(sep + 1);
        }
        return false;
    }
    return selector == "*" || node.tag == selector;
}

struct Rule {
    Text selector;
    CSSParserTokenRange declarations;
};

// All ranges borrow their storage from one CSSTokenizer for this frame.
void readRules(CSSParserTokenRange stream, std::vector<Rule>& rules)
{
    while (!stream.atEnd()) {
        stream.consumeWhitespace();
        bool media = stream.peek().type() == AtKeywordToken;
        std::vector<Text> selectors(1);
        bool spaced = false;
        double maxWidth = 0;
        while (!stream.atEnd() && stream.peek().type() != LeftBraceToken) {
            auto& t = stream.consume();
            if (media) {
                if (t.type() == DimensionToken && t.unitType() == CSSUnitType::CSS_PX)
                    maxWidth = t.numericValue();
                continue;
            }
            if (t.type() == CommaToken) {
                selectors.emplace_back();
                continue;
            }
            Text& s = selectors.back();
            if (CSSTokenizer::isWhitespace(t.type())) {
                spaced = !s.empty();
                continue;
            }
            if (spaced && !s.empty())
                s += ' ';
            spaced = false;
            if (t.type() == DelimiterToken)
                s += static_cast<char>(t.delimiter());
            else if (t.type() == ColonToken)
                s += ':';
            else if (t.type() == IdentToken || t.type() == HashToken) {
                if (t.type() == HashToken)
                    s += '#';
                s += utf8(t.value());
            }
        }
        if (stream.atEnd())
            break;
        auto block = stream.consumeBlock();
        if (media) {
            if (viewport <= maxWidth)
                readRules(block, rules);
        } else {
            for (auto& s : selectors)
                rules.push_back({s, block});
        }
    }
}

struct Box {
    Style type;
    Text background, display;
    double pad[4] {}, margin[4] {}, border[4] {};
    Text line[4];
    double w = -1, h = -1, max = 1e6, gap = 0;
    std::vector<double> columns;
    bool between = false, center = false, round = false;
};

double length(const CSSParserToken& t, double width, double em)
{
    if (t.type() == PercentageToken)
        return t.numericValue() * width / 100;
    if (t.type() == NumberToken)
        return t.numericValue();
    if (t.type() != DimensionToken)
        return 0;
    switch (t.unitType()) {
    case CSSUnitType::CSS_VW: return viewport * t.numericValue() / 100;
    case CSSUnitType::CSS_EM: return em * t.numericValue();
    default: return t.numericValue();
    }
}

void apply(Box& b, double width, CSSParserTokenRange range)
{
    while (!range.atEnd()) {
        range.consumeWhitespace();
        auto& name = range.consumeIncludingWhitespace();
        if (name.type() != IdentToken || range.consumeIncludingWhitespace().type() != ColonToken)
            break;
        auto k = utf8(name.value());
        std::vector<double> values;
        Text id, color;
        while (!range.atEnd() && range.peek().type() != SemicolonToken) {
            auto& t = range.consumeIncludingWhitespace();
            if (t.type() == IdentToken) {
                id = utf8(t.value());
                if (k == "font" && id == "bold")
                    b.type.bold = true;
            } else if (t.type() == HashToken)
                color = utf8(t.value());
            else if (t.type() == NumberToken || t.type() == PercentageToken || t.type() == DimensionToken)
                values.push_back(length(t, width, b.type.size));
        }
        if (!range.atEnd())
            range.consume();
        auto v = values.empty() ? 0. : values.front();
        if (k == "font" && !values.empty()) {
            b.type.size = v;
            if (values.size() > 1)
                b.type.leading = values[1];
        } else if (k == "font-size")
            b.type.size = values.size() == 3 ? std::clamp(values[1], v, values[2]) : v;
        else if (k == "font-style") b.type.italic = id == "italic";
        else if (k == "font-weight") b.type.bold = id == "bold";
        else if (k == "text-transform") b.type.caps = id == "uppercase";
        else if (k == "line-height") b.type.leading = v;
        else if (k == "letter-spacing") b.type.tracking = v;
        else if (k == "color") b.type.ink = color;
        else if (k == "background") b.background = color;
        else if (k == "display") b.display = id;
        else if (k == "gap") b.gap = v;
        else if (k == "border-radius") b.round = v > 0;
        else if (k == "justify-content") b.between = id == "space-between";
        else if (k == "align-items") b.center = id == "center";
        else if (k == "width" && id != "auto") b.w = v;
        else if (k == "height" && id != "auto") b.h = v;
        else if (k == "max-width") b.max = v;
        else if (k == "grid-template-columns") {
            b.columns = values;
            double sum = 0;
            for (double track : values)
                sum += track;
            if (sum > 0) {
                for (double& track : b.columns)
                    track = width * track / sum;
            }
        } else if (k == "margin" || k == "padding") {
            auto* edges = k == "margin" ? b.margin : b.pad;
            for (size_t i = 0; i < 4; ++i)
                edges[i] = i < values.size() ? values[i] : (i > 1 ? edges[i-2] : v);
        } else {
            constexpr View sides[] = { "top", "right", "bottom", "left" };
            auto side = k.find('-');
            for (int i = 0; i < 4; ++i) {
                if (side != Text::npos && View(k).substr(side+1) != sides[i])
                    continue;
                if (k.starts_with("margin-")) b.margin[i] = v;
                if (k.starts_with("padding-")) b.pad[i] = v;
                if (k.starts_with("border")) {
                    b.border[i] = v;
                    b.line[i] = color;
                }
            }
        }
    }
}

double number(View& s)
{
    size_t i = s.find_first_not_of(", \n\t");
    if (i == View::npos)
        return 0;
    s.remove_prefix(i);
    size_t count = s.find_first_not_of("-.0123456789");
    auto part = s.substr(0, count);
    s.remove_prefix(part.size());
    return strtod(Text(part).c_str(), nullptr);
}

double scalar(View s) { return number(s); }

void rgb(cairo_t* cr, View value, double opacity = 1)
{
    if (value.starts_with('#'))
        value.remove_prefix(1);
    unsigned code = 0;
    for (char c : value)
        code = (code << 4) | (c <= '9' ? c-'0' : (c|32)-'a'+10);
    cairo_set_source_rgba(cr, (code >> 16) / 255., ((code >> 8) & 255) / 255., (code & 255) / 255., opacity);
}

bool svg(cairo_t* cr, Node& root, Node& node, View fill = "000000", double opacity = 1, unsigned depth = 0)
{
    if (depth > 32)
        return false;
    if (node.tag == "defs")
        return true;
    if (!node.attr("fill").empty())
        fill = node.attr("fill");
    if (!node.attr("opacity").empty())
        opacity *= scalar(node.attr("opacity"));
    cairo_save(cr);
    bool ok = true;
    if (node.tag == "use") {
        auto href = node.attr("href");
        auto* target = href.starts_with('#') ? root.find({}, href.substr(1)) : nullptr;
        cairo_translate(cr, scalar(node.attr("x")), scalar(node.attr("y")));
        auto transform = node.attr("transform");
        while (!transform.empty()) {
            auto close = transform.find(')');
            auto open = transform.find('(');
            if (close == View::npos || open >= close)
                break;
            auto args = transform.substr(open+1, close-open-1);
            auto x = number(args);
            if (transform.starts_with("translate"))
                cairo_translate(cr, x, number(args));
            else if (transform.starts_with("scale"))
                cairo_scale(cr, x, args.empty() ? x : number(args));
            transform.remove_prefix(close+1);
            if (transform.starts_with(' '))
                transform.remove_prefix(1);
        }
        ok = target && svg(cr, root, *target, fill, opacity, depth+1);
    } else if (node.tag == "path" || node.tag == "circle") {
        if (node.tag == "circle")
            cairo_arc(cr, scalar(node.attr("cx")), scalar(node.attr("cy")), scalar(node.attr("r")), 0, 6.283185307);
        else {
            auto d = node.attr("d");
            auto data = String::fromUTF8(std::span<const char>(d.data(), d.size()));
            Path path;
            SVGPathBuilder builder(path);
            SVGPathStringViewSource source(data);
            ok = SVGPathParser::parse(source, builder) && !path.isEmpty();
            if (ok) {
                auto* geometry = cairo_copy_path(path.platformPath());
                cairo_append_path(cr, geometry);
                cairo_path_destroy(geometry);
            }
        }
        if (fill.starts_with("url(#") && fill.ends_with(')')) {
            auto* gradient = root.find({}, fill.substr(5, fill.length()-6));
            if (gradient) {
                double x1, y1, x2, y2;
                cairo_path_extents(cr, &x1, &y1, &x2, &y2);
                auto* ramp = cairo_pattern_create_linear(x1, y1, x1, y2);
                for (auto& stop : gradient->children) {
                    rgb(cr, stop->attr("stop-color"), opacity);
                    double r, g, b, a;
                    cairo_pattern_get_rgba(cairo_get_source(cr), &r, &g, &b, &a);
                    cairo_pattern_add_color_stop_rgba(ramp, scalar(stop->attr("offset")), r, g, b, a);
                }
                cairo_set_source(cr, ramp);
                cairo_pattern_destroy(ramp);
            } else
                ok = false;
        } else if (fill != "none")
            rgb(cr, fill, opacity);
        if (fill != "none")
            cairo_fill_preserve(cr);
        if (!node.attr("stroke").empty()) {
            rgb(cr, node.attr("stroke"), opacity);
            cairo_set_line_width(cr, scalar(node.attr("stroke-width")));
            cairo_stroke(cr);
        }
        cairo_new_path(cr);
    } else {
        for (auto& child : node.children)
            ok &= svg(cr, root, *child, fill, opacity, depth+1);
    }
    cairo_restore(cr);
    return ok && !cairo_status(cr);
}


struct Frame {
    Node* node;
    Box box;
    Layout::BoxGeometry geometry;
    double x = 0, y = 0;
    std::vector<Text> lines;
    std::vector<Frame> children;

    double width() const { return geometry.marginBoxWidth().toDouble(); }
    double extent() const { return geometry.marginBoxHeight().toDouble(); }

    double wrap(double limit)
    {
        FontPlatformData font(box.type.size, box.type.bold, box.type.italic);
        auto runWidth = [&](const Text& run) {
            return wyzar_text(nullptr, font.scaledFont(), run.data(), run.size(), 0, 0, box.type.tracking);
        };
        Text line;
        double longest = 0;
        View remaining = node->text;
        while (!remaining.empty()) {
            auto end = remaining.find_first_of(" \n\t");
            Text word(remaining.substr(0, end));
            if (box.type.caps) {
                for (char& c : word) {
                    if (c >= 'a' && c <= 'z')
                        c -= 32;
                }
            }
            if (!word.empty()) {
                if (!line.empty() && runWidth(line + " " + word) > limit) {
                    longest = std::max(longest, runWidth(line));
                    lines.push_back(line);
                    line.clear();
                }
                if (!line.empty())
                    line += ' ';
                line += word;
            }
            if (end == View::npos)
                break;
            remaining.remove_prefix(end + 1);
        }
        if (!line.empty()) {
            longest = std::max(longest, runWidth(line));
            lines.push_back(line);
        }
        return longest;
    }

    bool layout(const std::vector<Rule>& rules, double available, Style inherited, bool shrink = false)
    {
        box.type = inherited;
        for (auto& rule : rules) {
            if (matches(*node, rule.selector))
                apply(box, available, rule.declarations);
        }
        auto& b = box;
        if (b.display == "none")
            return true;
        double inset = b.pad[1] + b.pad[3] + b.border[1] + b.border[3];
        double vertical = b.pad[0] + b.pad[2] + b.border[0] + b.border[2];
        double w = std::max(0., std::min(b.max, b.w < 0 ? available : b.w) - inset);
        double h = 0;
        if (node->tag == "#text") {
            w = wrap(w);
            h = lines.size() * b.type.leading * b.type.size;
        } else if (node->tag == "svg") {
            auto view = node->attr("viewbox");
            number(view);
            number(view);
            auto vw = number(view);
            auto vh = number(view);
            if (b.w < 0)
                w = scalar(node->attr("width"));
            if (vw > 0)
                h = w * vh / vw;
        } else {
            bool flex = b.display == "flex";
            bool grid = b.display == "grid" && b.columns.size() == node->children.size();
            bool inlineRun = !flex && !grid && !node->children.empty()
                && std::ranges::all_of(node->children, [](auto& c) { return c->tag == "span" || c->tag == "#text"; });
            bool row = flex || grid || inlineRun;
            for (auto& rule : rules) {
                View selector = rule.selector;
                if (!node->before && selector.ends_with(":before") && matches(*node, selector.substr(0, selector.size()-7))) {
                    auto generated = std::make_unique<Node>();
                    generated->parent = node;
                    generated->before = true;
                    node->children.insert(node->children.begin(), std::move(generated));
                    break;
                }
            }
            double cursor = 0;
            for (auto& n : node->children) {
                if (n->tag == "br")
                    continue;
                size_t i = children.size();
                Frame& child = children.emplace_back();
                child.node = n.get();
                if (!child.layout(rules, grid ? b.columns[i] : w, b.type, row && !grid))
                    return false;
                if (i)
                    cursor += b.gap;
                if (row) {
                    child.x = cursor;
                    cursor += grid ? b.columns[i] : child.width();
                    h = std::max(h, child.extent());
                } else {
                    child.y = cursor;
                    cursor += child.extent();
                    h = cursor;
                }
            }
            if (shrink && b.w < 0 && row)
                w = cursor;
            if (b.h >= 0)
                h = std::max(0., b.h - vertical);
            if (row) {
                for (size_t i = 0; i < children.size(); ++i) {
                    auto& child = children[i];
                    if (b.between && children.size() > 1 && w > cursor)
                        child.x += (w - cursor) * i / (children.size() - 1);
                    if (b.center || inlineRun)
                        child.y = (h - child.extent()) / 2;
                    if (child.x + child.width() > w + 1)
                        return false;
                }
            }
        }
        if (b.h >= 0)
            h = std::max(0., b.h - vertical);
        geometry.setContentBoxWidth(LayoutUnit(w));
        geometry.setContentBoxHeight(LayoutUnit(h));
        geometry.setHorizontalMargin({ LayoutUnit(b.margin[3]), LayoutUnit(b.margin[1]) });
        geometry.setVerticalMargin({ LayoutUnit(b.margin[0]), LayoutUnit(b.margin[2]) });
        geometry.setHorizontalBorder({ LayoutUnit(b.border[3]), LayoutUnit(b.border[1]) });
        geometry.setVerticalBorder({ LayoutUnit(b.border[0]), LayoutUnit(b.border[2]) });
        geometry.setHorizontalPadding({ LayoutUnit(b.pad[3]), LayoutUnit(b.pad[1]) });
        geometry.setVerticalPadding({ LayoutUnit(b.pad[0]), LayoutUnit(b.pad[2]) });
        return true;
    }

    bool paint(cairo_t* cr) const
    {
        cairo_save(cr);
        auto& b = box;
        cairo_translate(cr, x+b.margin[3], y+b.margin[0]);
        double w = geometry.borderBoxWidth().toDouble(), h = geometry.borderBoxHeight().toDouble();
        if (!b.background.empty()) {
            rgb(cr, b.background);
            if (b.round)
                cairo_arc(cr, w/2, h/2, std::min(w,h)/2, 0, 6.283185307);
            else
                cairo_rectangle(cr, 0, 0, w, node->tag == "body" ? std::max<double>(h, height) : h);
            cairo_fill(cr);
        }
        for (int i = 0; i < 4; ++i) {
            if (!b.border[i])
                continue;
            rgb(cr, b.line[i]);
            cairo_rectangle(cr, i == 1 ? w-b.border[1] : 0, i == 2 ? h-b.border[2] : 0,
                i%2 ? b.border[i] : w, i%2 ? h : b.border[i]);
            cairo_fill(cr);
        }
        cairo_translate(cr, b.pad[3]+b.border[3], b.pad[0]+b.border[0]);
        bool ok = true;
        if (node->tag == "svg") {
            auto view = node->attr("viewbox");
            double left = number(view), top = number(view);
            double vw = number(view), vh = number(view);
            if (vw > 0 && vh > 0) {
                cairo_rectangle(cr, 0, 0, w, h);
                cairo_clip(cr);
                cairo_scale(cr, w/vw, h/vh);
                cairo_translate(cr, -left, -top);
                ok = svg(cr, *node, *node);
            } else
                ok = false;
        } else if (!lines.empty()) {
            FontPlatformData font(b.type.size, b.type.bold, b.type.italic);
            double step = b.type.leading*b.type.size;
            double baseline = step/2 + b.type.size*0.35;
            rgb(cr, b.type.ink);
            for (auto& line : lines) {
                ok &= wyzar_text(cr, font.scaledFont(), line.data(), line.size(), 0, baseline, b.type.tracking) > 0;
                baseline += step;
            }
        }
        for (auto& c : children)
            ok &= c.paint(cr);
        cairo_restore(cr);
        return ok && !cairo_status(cr);
    }
};

extern "C" {
alignas(4096) uint32_t preview_frame[viewport * height];
unsigned wyzar_preview()
{
    Node root;
    WTF::String stylesheet;
    if (!parse(root, stylesheet))
        return 0x301;
    auto* body = root.find("body");
    if (!body)
        return 0x302;
    WebCore::CSSTokenizer tokens(stylesheet);
    std::vector<Rule> rules;
    readRules(tokens.tokenRange(), rules);
    if (rules.empty())
        return 0x303;
    Frame page;
    page.node = body;
    if (!page.layout(rules, viewport, Style { }) || page.extent() > height)
        return 0x305;
    auto* surface = cairo_image_surface_create_for_data(reinterpret_cast<unsigned char*>(preview_frame),
        CAIRO_FORMAT_ARGB32, viewport, height, 4*viewport);
    auto* cr = cairo_create(surface);
    bool valid = page.paint(cr);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    valid &= !cairo_surface_status(surface);
    cairo_surface_destroy(surface);
    return valid ? 0 : 0x304;
}
}
} // namespace Preview
