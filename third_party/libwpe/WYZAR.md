# libwpe 1.16.3

Source archive [libwpe-1.16.3.tar.xz](https://wpewebkit.org/releases/libwpe-1.16.3.tar.xz)
with SHA-256 `c880fa8d607b2aa6eadde7d6d6302b1396ebc38368fe2332fa20e193c7ee1420`.
See [COPYING](COPYING) and the individual source notices. The browser
package includes a copy of the license.

WyzarOS uses the upstream view backend, allocator and required headers
from this release. The statically linked adapter in
[user/browser/display.c](../../user/browser/display.c) supplies its own
backend interface. It dispatches size, activity, keyboard, pointer, wheel
and frame notifications. This configuration omits the dynamic backend
loader and EGL renderer. The Wyzar software surface channel handles pixels.
WebKit and WPEPlatform are separate dependencies.
