# libwebp 1.6.0

Decoder sources from the [WebP source release](https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-1.6.0.tar.gz).
Archive SHA-256 `e4ab7009bf0629fd11982d4c2aa83964cf244cffba7347ecd39019a9e38c4564`.
See [COPYING](COPYING), [PATENTS](PATENTS) and [AUTHORS](AUTHORS).

The browser builds the portable C decoder, scalar DSP and required
utilities from source. It uses synchronous BGRA output into private
pages. The build omits encoders, container tools and worker threads.
See [network.mk](../../user/browser/network.mk) for the flags and
[media.c](../../user/browser/media.c) for format and dimension checks.
