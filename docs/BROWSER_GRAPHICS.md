# Browser 0.7 software rendering

[Browser build and tests](BROWSER.md) cover the reader and its separate
WebPaint process. The guest compiles the selected sources statically via
[user/browser/graphics.mk](../user/browser/graphics.mk). To change or relink
the libraries, edit the sources in a fresh checkout and run
`make -j6 browser-image`. The browser package includes the license notices
in its data directory.

## Frame and input paths

* WebPaint binds a dedicated BGRA frame to PortableGL for a color clear
  through libepoxy. The software adapter translates the supported GL tokens
  and bounds vertex storage to 256 vertices. It disables depth and stencil.
  The guest test checks a scissored clear pixel by pixel. The exposed calls
  cover color clear, viewport, scissor state and error reporting only.
  There is no EGL, GPU driver, shader compiler or general OpenGL context.
* The UI copies completed read-only child frames with Pixman and falls
  back to a plain copy when needed. Pixman uses the portable C pipeline.
  The build disables TLS and SIMD backends and omits the PIXMAN_DISABLE
  diagnostic. The port supplies pixman-config.h and the version header.
* Cairo scales standalone images using bilinear filtering. Opaque images
  use their existing buffer. For transparent images the UI premultiplies
  the channels in a temporary mapping to preserve the decoded source.
  The guest test checks pixels, alpha blending and destination stride.
  The base Cairo sources come from the release's src/meson.build list.
  Local config.h and cairo-features.h select image surfaces and user fonts.
  Only the UI thread uses Cairo. There is no X11 or Wayland dependency.
* The math subset comes from musl src/math, src/internal/libm.h and the
  generic fp_arch.h. The port uses private trig aliases and local x86-64
  helpers in graphics.c for square roots, absolute value and atan2.
* The libwpe backend converts translated Wyzar keyboard input to XKB
  keysyms and back using libxkbcommon's keysym and UTF conversion sources
  and tables. Unmapped special keys keep their native handling. Raw device
  mapping, layout compilation and compose sequences are outside this port.

The libepoxy files use the upstream generator and registry reduced to the
seven calls handled by [softgl.c](../user/browser/softgl.c). The port
retains global dispatch thunks and provides a static resolver. To compare
the generated files against an unpacked source release, run
`python3 tools/generate_browser_epoxy.py --check /path/to/libepoxy-1.5.10`.
Omit `--check` to regenerate them after editing the command list.

## Source archive checksums

The release archives below supplied the sources imported on 2026-12-18.
Only the selected sources, headers and notices are vendored.

| Archive | SHA-256 |
| --- | --- |
| [Cairo 1.18.4](https://cairographics.org/releases/cairo-1.18.4.tar.xz) | `445ed8208a6e4823de1226a74ca319d3600e83f6369f99b14265006599c32ccb` |
| [Pixman 0.44.2](https://cairographics.org/releases/pixman-0.44.2.tar.gz) | `6349061ce1a338ab6952b92194d1b0377472244208d47ff25bef86fc71973466` |
| [libepoxy 1.5.10](https://deb.debian.org/debian/pool/main/libe/libepoxy/libepoxy_1.5.10.orig.tar.gz) | `a7ced37f4102b745ac86d6a70a9da399cc139ff168ba6b8002b4d8d43c900c15` |
| [PortableGL 0.101.0](https://codeload.github.com/rswinkle/PortableGL/tar.gz/refs/tags/0.101.0) | `03cb2e1b4552a66d4d42c71f4f6c444dfe9c80e330932e90baaef5be8333e90f` |
| [libxkbcommon 1.7.0](https://xkbcommon.org/download/libxkbcommon-1.7.0.tar.xz) | `65782f0a10a4b455af9c6baab7040e2f537520caa2ec2092805cdfd36863b247` |
| [musl 1.2.5](https://musl.libc.org/releases/musl-1.2.5.tar.gz) | `a9a118bbe84d8764da0ea0d28b3ab3fae8477fc7e4085d90102b8596fc7c75e4` |
