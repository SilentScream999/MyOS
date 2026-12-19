#include "third_party/webkit/WTF/wtf/fast_float/fast_float.h"
#include <cerrno>
#include <cstring>
// ICU's Unicode property parser passes decimal strings in the C locale.
extern "C" double strtod(const char* input, char** end) noexcept
{
    auto* p = input;
    while (*p == ' ' || (*p >= 9 && *p <= 13))
        ++p;
    if (*p == '+' && p[1] != '-')
        ++p;
    double value = 0;
    auto result = fast_float::from_chars(p, p + strlen(p), value);
    if (end)
        *end = const_cast<char*>(result.ptr == p ? input : result.ptr);
    if (result.ec == std::errc::result_out_of_range)
        errno = ERANGE;
    return value;
}
