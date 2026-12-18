# HarfBuzz 12.3.2

Source subset from [12.3.2](https://codeload.github.com/harfbuzz/harfbuzz/tar.gz/refs/tags/12.3.2).
Archive SHA-256 `3ca6621821e19266710ec1a0cb6146fdc832a75828f7c55fea5502c2a810c3c8`.
See [COPYING](COPYING).

The browser compiles `src/harfbuzz.cc` with HB_LEAN, HB_NO_AAT and HB_NO_MT.
Font and buffer access stays on the UI thread. The browser uses OpenType
metrics and the bundled Unicode tables. See `user/browser/engine.mk`.
