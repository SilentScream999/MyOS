# QuickJS comparison profile for the browser content process

Imported the interpreter and its support files from the
[QuickJS 2026-06-04 release](https://bellard.org/quickjs/quickjs-2026-06-04.tar.xz).
The downloaded archive had SHA-256
`b376e839b322978313d929fd20663b11ba58b75df5a46c126dd19ea2fa70ad2a`.
The upstream MIT license accompanies the source and the webcontent package.

The Wyzar build disables CONFIG_ATOMICS in quickjs.c. It retains stack checks.
[content.mk](../../user/browser/content.mk) links the core, number conversion,
Unicode and regular expression support without QuickJS's libc module or CLI.
[script.c](../../user/browser/script.c) creates a fresh context with base
objects, evaluation, JSON, Map/Set, Promise and a small document binding
for each scripted page. Local documents can retain this context across events.
It also supplies Clang's unsigned 128-bit division helper. The math functions
use the existing musl 1.2.5 port, including additional unmodified math files
from the [same archive](https://musl.libc.org/releases/musl-1.2.5.tar.gz).
See [the browser notes](../../docs/BROWSER.md) for limits and isolation.
