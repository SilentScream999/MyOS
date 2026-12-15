# HTTPS Download

Updated 2026-12-14. **HTTPS Download** is a native GUI app for one bounded file
transfer at a time. Open it from Start or `run /bin/https.wiz`, enter an HTTPS
address, choose a new destination through the path field or Browse, and select
Download. Progress reports bytes received. Cancel, Escape or closing the window
stops the transfer and removes its temporary file. Ctrl+L focuses the URL;
Tab/Shift+Tab move between enabled controls. Text fields support selection and
clipboard paste. Existing destination files are preserved.

The app has its own download-arrow and lock icon. Buttons show a rounded focus
ring during keyboard navigation; mouse clicks clear the ring. Disabled buttons
do not receive a focus decoration.

## Clock and persistence

First confirm UTC through the Terminal's `time` command; see
[UTC and randomness](SECURE_PLATFORM.md). Certificate validity uses this service,
not the tray's displayed local time. Missing UTC, a detected RTC fault or a
changed confirmation/profile generation during a TLS connection rejects the
operation. There is no certificate-warning bypass or HTTP fallback.

The owner confirmed the manual clock, reboot/persistence and Sleep/wake checks
passed on 2026-12-14. Hardware entropy and HTTPS acceptance remain separate.
The configured RTC-to-UTC correction was saved through QEMU in the standard
persistent USB image. Ordinary image refreshes preserve `/etc/time.cfg`
alongside other user settings; `FRESH=1` discards the persistent filesystem and
starts UTC unconfirmed. This is a saved local image setting, not a kernel default
for other machines. A diskless recovery ISO starts unconfirmed unless configured
in that session; an ISO using the USB's persistent root reads the saved setting.

Use `make run-network` for QEMU networking. Normal Make launch targets now use
`QEMU_CPU=max` to expose emulated random instructions; manual QEMU invocations
need an equivalent CPU choice. CPUs without RDSEED/RDRAND still fail closed.

## TLS and trust policy

The userspace port pins [Mbed TLS 4.1.2](https://github.com/Mbed-TLS/mbedtls/releases/tag/mbedtls-4.1.2)
with its bundled TF-PSA-Crypto 1.1.2. `third_party/mbedtls/UPSTREAM.json` records the
official archive URL, SHA256 and per-file hashes. Only unchanged runtime C/header
files and upstream licenses are imported. `tools/vendor_mbedtls.py` checks the
archive before reproducing the import. Test programs, private keys and upstream
test certificates are excluded. The port uses the Apache-2.0 license option;
both upstream license texts accompany the app.

TLS 1.2 and 1.3 use ephemeral ECDHE and AES-GCM. RSA/ECDSA certificate validation,
RSA-PSS, P-256/P-384/P-521, SNI and HTTP/1.1 ALPN are enabled. TLS 1.0/1.1, static
RSA key exchange, PSK, server mode, renegotiation, session resumption and early
data are disabled. AES-NI is selected by the upstream runtime capability check;
the library retains its software implementation. The library's CTR-DRBG is
seeded/reseeded through syscall 242. Missing or failed hardware randomness is an
error, with bounded retries and no deterministic substitute. TLS allocation uses
a reusable private heap capped at 8 MiB, excluding the window, static CA bundle
and HTTP buffers. One TLS client may own the library state in each process.

Certificate chain, validity and hostname/IP-SAN verification are mandatory
before HTTP application bytes are sent. The embedded public trust bundle is the
113-certificate [Mozilla CA extract from curl](https://curl.se/docs/caextract.html),
dated 2026-12-03, under MPL-2.0. `assets/security/UPSTREAM.json` pins its published
SHA256, and the build checks it before embedding the exact bytes. Host/system
trust stores are never copied. Rebuild the app to update trust; there is no
automatic CA updater or user CA import. The PEM extract omits browser-specific
out-of-band root restrictions; this app does not implement browser-equivalent
certificate policy, Certificate Transparency, OCSP or CRL fetching.

## Transport, HTTP and files

The app uses PID-owned nonblocking native sockets and the existing IPv4 DNS
resolver. Work advances between UI event batches; cancellation remains available
between TLS/library and filesystem calls. DNS/connect/handshake stages have
30-second deadlines; request/body inactivity also times out after 30 seconds.
The whole operation is limited to five minutes.
Individual cryptographic operations and filesystem calls are synchronous.

URLs are limited to 2048 bytes, with ASCII DNS names or dotted IPv4 addresses.
Credentials in URLs, controls, backslashes, malformed escapes and IPv6 literals
are rejected. International names require their ASCII representation. Requests
use GET, HTTP/1.1, `Connection: close` and `Accept-Encoding: identity`. URL entries
and request headers are not saved as a browsing history or diagnostic report.

HTTP headers are capped at 32 KiB/128 fields. Downloads are capped at 64 MiB.
Fixed-length and chunked bodies are streamed; ambiguous length/transfer encoding,
duplicate lengths, unsupported compression, oversized chunks and incomplete
framing fail. Close-delimited bodies require authenticated TLS `close_notify`;
bare TCP closure cannot establish completeness. Framing follows
[HTTP/1.1 RFC 9112](https://www.rfc-editor.org/rfc/rfc9112.html).

At most three redirects are followed. Supported Location forms are absolute
HTTPS URLs and paths beginning with one `/`. Every new connection verifies its
certificate and host again. HTTP downgrades, scheme-relative locations and other
relative forms are rejected. Successful downloads require HTTP 200. Proxies,
authentication/cookies, resumable/range downloads, HTTP/2/3, content decompression
and multiple simultaneous transfers remain later work.

An absolute destination is limited to 220 characters. A temporary file beside
it is created exclusively, streamed, flushed, closed and renamed without
overwriting an existing destination. A destination created by another app during
the transfer prevents publication. Failure and normal cancellation attempt to
remove the temporary file. Storage errors, forced termination or power loss can leave a
`.part.<pid>.<sequence>` file; it is never presented as a completed download.
No downloaded content is executed automatically.

## Verification

`make test-https` runs ASan/UBSan URL, framing and formatting checks, including
fragmented binary bodies, malformed/oversized/truncated input, authenticated-close
requirements and parser mutations. `make test-https-qemu` additionally requires
Python `cryptography` and exercises the real native TLS client against local
Python/OpenSSL servers with disposable CAs and certificates. Test keys, images,
packet/boot logs and screenshots stay ignored in `.storage-test/`.

The native matrix covers TLS 1.2 RSA/TLS 1.3 ECDSA, the full public root bundle,
IP and DNS name/SNI checks, wrong/expired/future/untrusted certificates, missing
entropy, changed UTC, framing/truncation, redirects, cancellation and destination
races. A CPU without AES-NI checks the software AES fallback. The real GUI checks a binary download and Escape cleanup after partial
data arrives. Production builds embed only public CA roots; the test GUI's
ephemeral CA is compiled into a private fixture package. The owner reported a
successful download and subsequently confirmed the refreshed app works on the
physical E470 on 2026-12-14. This records basic manual HTTPS/UI acceptance,
not extended transfer, malformed-certificate or entropy-health validation on
hardware. A standard-image QEMU UI check covers mouse focus clearing,
Tab/Shift+Tab button rings and the disabled Cancel button.
