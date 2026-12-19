# FreeType 2.14.1

Source subset from [VER-2-14-1](https://codeload.github.com/freetype/freetype/tar.gz/refs/tags/VER-2-14-1).
Archive SHA-256 `44bd69d1f0750603410cfd4f26f1c5523c5a3a087a2dfa8639b757dc7c6677be`.

The browser uses the [FreeType License](docs/FTL.TXT). Portions of this
software are copyright © 1996–2025 The FreeType Project (https://freetype.org).
All rights reserved.

The build selects the modules and options under `user/browser/platform`.
It uses memory faces, the bundled zlib and the TrueType and SFNT modules.
See `user/browser/engine.mk` for the translation units.

The development WebCore guest also links the upstream synthesis module
(ftsynth.c and ftsynth.h) for Cairo's synthetic bold face.
