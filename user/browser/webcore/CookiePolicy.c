// The reduced libsoup build does not generate its GObject enum source.
#include "soup.h"
G_DEFINE_ENUM_TYPE(SoupCookieJarAcceptPolicy, soup_cookie_jar_accept_policy,
    G_DEFINE_ENUM_VALUE(SOUP_COOKIE_JAR_ACCEPT_ALWAYS, "always"),
    G_DEFINE_ENUM_VALUE(SOUP_COOKIE_JAR_ACCEPT_NEVER, "never"),
    G_DEFINE_ENUM_VALUE(SOUP_COOKIE_JAR_ACCEPT_NO_THIRD_PARTY, "no-third-party"),
    G_DEFINE_ENUM_VALUE(SOUP_COOKIE_JAR_ACCEPT_GRANDFATHERED_THIRD_PARTY, "grandfathered-third-party"))
