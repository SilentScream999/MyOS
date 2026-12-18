#include "config.h"
#include <wtf/URL.h>
#include <wtf/text/AtomString.h>
#include <WebCore/IntRect.h>
#include "CacheModel.h"
#include "CSSValueKeywords.h"
#include "Lexer.h"
#include "YarrSyntaxChecker.h"
#include "user/browser/tokens.h"

#define CHECK(x) do { if (!(x)) return __LINE__; } while (0)
extern "C" int webkit_probe()
{
    // Run the same C++ objects and HTML reader adapter as the production guest.
    struct Result { unsigned starts, ends; bool link, text; } result { };
    ReaderSink sink { &result, [](void* p, const char* name, const char* href, const char*, int end) {
        auto& r = *static_cast<Result*>(p);
        if (end) ++r.ends;
        else ++r.starts;
        if (!strcmp(name, "a") && href && !strcmp(href, "/a?b&c"))
            r.link = true;
    }, [](void* p, const char* bytes, int size) {
        if (size == 6 && !memcmp(bytes, "\xe2\x89\x82\xcc\xb8!", 6))
            static_cast<Result*>(p)->text = true;
    }};
    constexpr char html[] = "<SCRIPT>let s='<a>';</SCRIPT><A HREF='/a?b&amp;c' href='bad'>&NotEqualTilde;!</a>";
    CHECK(reader_parse(html, sizeof(html) - 1, &sink));
    CHECK(result.link && result.text && result.starts == 2 && result.ends == 2);
    auto first = AtomString::fromUTF8("wyzar");
    auto second = AtomString::fromUTF8("wyzar");
    CHECK(first.impl() && first.impl() == second.impl());
    URL base { "https://EXAMPLE.org:443/a/b"_s };
    URL relative { base, "../c?q=a b"_s };
    CHECK(relative.isValid() && relative.string() == "https://example.org/c?q=a%20b"_s);
    char address[2049];
    CHECK(reader_resolve("https://example.org/a/b", "%2e%2E/c#fragment", address));
    CHECK(!strcmp(address, "https://example.org/c"));
    CHECK(!reader_resolve("https://example.org/", "https://0x7f000001/", address));
    CHECK(!reader_resolve("https://example.org/", "https://user@host/", address));
    CHECK(!reader_resolve("https://example.org/", "javascript:alert(1)", address));
    CHECK(!reader_resolve("https://example.org/", "//host/\r\nInjected", address));
    WebCore::IntRect rect(4, 5, 10, 10);
    rect.intersect({ 0, 0, 6, 8 });
    CHECK(rect.width() == 2 && rect.height() == 3);
    CHECK(!WebKit::calculateURLCacheDiskCapacity(WebKit::CacheModel::DocumentViewer, 0));
    CHECK(WebCore::findCSSValueKeyword(std::span<const char>("flex", 4)) == WebCore::CSSValueFlex);
    CHECK(WebCore::findCSSValueKeyword(std::span<const char>("no-such-value", 13)) == WebCore::CSSValueInvalid);
    using Lexer = JSC::Lexer<char16_t>;
    CHECK(Lexer::isWhiteSpace(0x3000) && Lexer::isWhiteSpace(' ') && !Lexer::isWhiteSpace('Z'));
    CHECK(Lexer::isLineTerminator(0x2028) && !Lexer::isLineTerminator(' '));
    CHECK(Lexer::convertUnicode('2','0','a','c') == 0x20ac);
    using namespace JSC::Yarr;
    CHECK(checkSyntax("(?<word>[a-z]+)"_s, "i"_s) == ErrorCode::NoError);
    CHECK(checkSyntax("\\p{Letter}+"_s, "u"_s) == ErrorCode::NoError);
    CHECK(checkSyntax("[broken"_s, ""_s) != ErrorCode::NoError);
    return 0;
}
