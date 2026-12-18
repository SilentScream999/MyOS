# GLib 2.86.5

Source subset from [GNOME](https://download.gnome.org/sources/glib/2.86/glib-2.86.5.tar.xz).
Archive SHA-256 `ce85a947bb8b3c0204dbeff79aec39bcb46371c6fafb64ba5b8726c71e038d5f`.
See [COPYING](COPYING) and the individual source headers.

This tree contains the GLib core files used by the WyzarOS browser.
The version and visibility headers were generated with GLib's
`tools/gen-visibility-macros.py` for 2.86.5. The target config and
glibconfig headers are in `user/browser/platform`. WyzarOS modified
`glib/glib-private.h` on 2026-12-18 to skip dynamic LeakSanitizer
discovery for its static build. The port supplies wakeups, polling, clock,
console and UTF-8 locale support in `user/browser/glib_port.c`.

To change GLib and relink the application, use the corresponding WyzarOS
source tree, modify these sources and run `make -j6 browser-image` in a
fresh checkout. The build compiles the library from source, statically
links the browser and packages the development image. Run
`make -j6 test-browser-runtime` to exercise the supported subset.
See [browser notes](../../docs/BROWSER.md) for prerequisites and limits.

## GObject and GIO

The same archive supplies GObject, the GModule header declarations,
the selected GIO streams and additional GLib primitives. All selected C
files are compiled from source. Visibility headers were generated with
the upstream tool for GOBJECT, GIO and GMODULE. The upstream
`gobject/glib-mkenums.in` and corresponding C and header templates
generated glib-enumtypes from gunicode.h and gioenumtypes from
gioenums.h, gdbusintrospection.h, gsettings.h, gfile.h, gsocket.h,
gappinfo.h and gpollableinputstream.h.

WyzarOS modified `gobject/gsourceclosure.c` on 2026-12-18 to exclude
Unix file descriptor, I/O channel, child and signal watch dispatch for
the WYZAR_STATIC build. The native adapter supplies selected private
GLib hooks and the fixed ASCII locale functions. The static library uses
[libffi](../libffi/WYZAR.md) for generic signal marshalling.

## GIO networking

The port includes GInetAddress, GInetSocketAddress, GSocketConnectable,
address enumeration, GIOStream and GSimpleIOStream from the same release.
The networking header comes from gnetworking.h.in with the optional
nameser compatibility include omitted. On 2026-12-18 WyzarOS selected
direct enumeration for GSocketAddress in gio/gsocketaddress.c. The port
uses native IPv4 sockets and provides the Latin-1 to UTF-8 conversion
needed by the libsoup header code in user/browser/network.c.

On 2026-12-18 the static build added GSocket, GSocketListener, stream
and TCP connection types, GDatagramBased, GInitable, GAsyncInitable,
GFileDescriptorBased, native socket addresses and host utilities from
the same archive. glib/gfileerror.c extracts errno mapping from
gfileutils.c. The socket, connection, address and control message sources
omit Unix socket registration, credential and descriptor passing and
SIGPIPE handling. The socket availability check uses FIONREAD for UDP
as well as TCP. See user/browser/socket_ops.c for descriptor operations,
vector I/O and supported options. Only IPv4 is available.

On 2026-12-18 the browser added GResolver, GSrvTarget, GNetworkAddress,
GTlsBackend, GTlsConnection and the client, certificate, database and
interaction types, plus GDateTime and GTimeZone from the same archive.
The build selects the Wyzar resolver and TLS backend statically. System
resolver configuration, proxy discovery and dynamic backend discovery are
omitted. See user/browser/resolver.c, backend.c and secure.cpp for the
native adapters and docs/BROWSER.md for the supported operations.
