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
