# libsoup 3.6.6

HTTP client subset from the [GNOME source release](https://download.gnome.org/sources/libsoup/3.6/libsoup-3.6.6.tar.xz).
Archive SHA-256 `51ed0ae06f9d5a40f401ff459e2e5f652f9a510b7730e1359ee66d14d4872740`.
See [COPYING](COPYING) and the individual source notices.

WyzarOS selected the HTTP header parser, message headers and generated
header name lookup. The version header comes from the release's
`generate-version-header.py soup-version.h.in soup-version.h 3.6.6`.
On 2026-12-18 the port replaced umbrella includes with specific header
includes, copied the message body declarations from the server directory,
and extracted the case-insensitive hash, equality and character table
from soup-misc.c into soup-char.c.

On 2026-12-18 WyzarOS added the queue item implementation and adapted
soup-message.c and soup-session.c for a static HTTPS GET client. These
files retain selected upstream methods including asynchronous stream
splicing and buffered reads. The private object state, class registration,
queue dispatch and transport adapter are specific to WyzarOS. See
soup-wyzar.h for the native transport interface. Only the implemented
subset of the upstream headers is available. There is no synchronous
send, proxy, authentication or HTTP/2 support. Browser 0.7 implements
cookie storage and one idle connection in the Wyzar transport adapter
outside the upstream SoupCookieJar and connection manager APIs. See
user/browser/cookies.c, user/browser/network.c and user/tls/download.h.

The browser links the subset statically. To modify and relink it, use the
corresponding WyzarOS source tree, edit these files and run
`make -j6 browser-image` from a fresh checkout. See the
[browser build instructions](../../docs/BROWSER.md) for setup and tests.
