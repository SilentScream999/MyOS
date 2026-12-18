# libxml2 2.15.4

Upstream [release archive](https://download.gnome.org/sources/libxml2/2.15/libxml2-2.15.4.tar.xz)
verified against the [published SHA-256](https://download.gnome.org/sources/libxml2/2.15/libxml2-2.15.4.sha256sum)
`98087fd181d9070724f3fbc65c7377db03038eb92bd882374daff44940138821`.

The browser uses the HTML tokenizer with custom SAX callbacks. The source subset
contains the C files named by XML_NAMES in user/browser/build.mk, libxml.h,
timsort.h, Copyright, codegen/*.inc, include/private/*.h and include/libxml/*.h.
The config.h and include/libxml/xmlversion.h files were generated on x86-64
Linux with Clang and the following options.

```sh
./configure --with-minimum --with-html --without-threads --without-iconv --without-python --disable-shared --enable-static
```

Wyzar-specific runtime and compile adaptations live under user/browser.
The host provides declarations only. Unused code sections are discarded by
the static link. See Copyright and the notices in dict.c and list.c.
