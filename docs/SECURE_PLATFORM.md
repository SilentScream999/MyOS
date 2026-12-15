# UTC and secure randomness

Updated 2026-12-14. This is the first TLS/HTTPS foundation milestone. ABI 31
provides a UTC clock service and bounded hardware random-byte requests, now used
by [HTTPS Download](HTTPS.md) for certificate verification and its TLS DRBG.

## Confirming UTC

Run `time` in the Start-menu Terminal. It displays the raw RTC calendar,
UTC confirmation, correction and persistence status. UTC starts unconfirmed;
an apparently valid calendar alone does not establish the correct time zone.
Compare against a trusted current UTC clock before confirming it.

```text
time rtc 0
time rtc 420
time clear
```

Use **one** appropriate `time rtc` command. The number is minutes **added to
the raw hardware clock to obtain UTC**, from -840 through 840. Zero is for an
RTC already keeping UTC. `420` is an example for an RTC keeping UTC-7 local
time; it is not a universal machine default. `time clear` removes confirmation.
The saved correction is fixed; recheck it if another OS changes the RTC or
daylight-saving rules change its local-time interpretation.

Saving atomically replaces `/etc/time.cfg`, then applies the accepted profile.
A storage failure preserves the previous live profile. A malformed saved file
starts unconfirmed and sets a visible invalid-profile flag. RAM recovery reports
session-only persistence. This command does not write the CMOS clock or change
the tray's existing compile-time display offset or filesystem timestamp offset.

The service accepts Gregorian dates from 1970 through 2199, including the
post-2038 range. Invalid dates and failed RTC reads produce no usable UTC value.
A backward jump exceeding two seconds or an unchanged sampled RTC for over ten
seconds latches a clock fault; check the clock and explicitly confirm it again.
Small read jitter has a two-second tolerance. The service serializes CMOS
index/data accesses across CPUs, including existing tray and Fn-key readers.

Confirmation records the user's assertion about RTC time and its correction;
it is not authenticated network synchronization or protection against a
compromised clock/OS. Automatic time synchronization, named zones/DST, runtime
tray settings and migration of filesystem timestamp settings remain separate.

## Hardware randomness

The service checks CPUID before issuing RDSEED or RDRAND. It prefers RDSEED,
using RDRAND on CPUs without RDSEED, and accepts requests of 1–256 bytes.
Unsupported CPUs fail without a timer, address, fixed seed or boot-counter
substitute. Each hardware word has at most 128 carry retries; exhaustion is
retryable. A startup comparison word is discarded, and zero, all-ones or a
consecutive repeated 64-bit value latches failure until reboot. These checks
detect simple stuck output; they are not a certification of a CPU RNG.

Requests use a temporary kernel buffer and copy only after complete success.
Temporary output is wiped on every return. Status exposes source flags and
counts, never random values. The hardware source remains a platform trust
assumption. A future TLS library must seed its maintained cryptographic DRBG
from this API and treat entropy errors as failures. No cryptographic library or
certificate-validation behavior is supplied by these syscalls alone; the
userspace client is described in [HTTPS Download](HTTPS.md).

## Native interface

Definitions are in `src/core/platform_abi.h`; C/C++ wrappers are in
`user/native_platform.h`. Applications using these calls declare `abi=31`.
Earlier application ABI requirements are unchanged.

- `241 / PLATFORM_CLOCK`: `(action, buffer, size)`. GET=0 accepts a writable
  64-byte `PlatformClockInfo` with input `version=1`; SAVE=1 accepts a readable
  16-byte `PlatformClockProfile` with `version=1`, correction minutes,
  `confirmed` 0/1 and zero flags. Returns 0, -1 invalid request/pages/profile,
  -2 save busy/not initialized or -5 storage failure.
- Clock output includes UTC epoch seconds, raw RTC epoch seconds (interpreting
  its calendar as UTC before correction), monotonic milliseconds, source
  0=unavailable/1=RTC, profile generation and status flags. **Use UTC only with
  `PLATFORM_CLOCK_UTC_VALID`.** Raw RTC and confirmed flags alone are insufficient.
  Reserved outputs are zero. UTC epoch zero is excluded from usable confirmed
  output; the civil conversion helpers can still represent it.
- `242 / SECURE_RANDOM`: `(buffer, size, action)`. GET=0 returns the requested
  byte count, -1 invalid request/pages/length, -2 no supported source, -11
  hardware not ready after bounded retries, or -5 latched health failure.
  INFO=1 accepts a writable 48-byte `PlatformRandomInfo` with input `version=1`
  and returns 0. Inspect `PLATFORM_RANDOM_FAILED` alongside source flags.
- Both services validate every user page before touching caller output. They
  share the networking pointer validator without changing its behavior.

## Verification and next work

`make test-platform-security` runs ASan/UBSan checks for Gregorian/epoch/2038
conversion, offset/profile round trips, malformed profiles, clock confirmation
and faults, absent/stalled/stuck random sources and unchanged output on failure.
`make test-platform-security-qemu` uses disposable images and four-CPU boots to
exercise the real syscalls, shell commands, saved/corrupt profiles, cold boot,
failed-save preservation, unmapped output pages, hardware entropy, missing
hardware entropy and session-only RAM recovery. No test prints entropy bytes.
QEMU output stays ignored under `.storage-test/`; run QEMU suites sequentially.

The owner confirmed the manual UTC clock, saved-profile/reboot and Sleep/wake
checks passed on 2026-12-14. The TLS client, public CA trust, mandatory certificate
and hostname checks and cancellable downloader are implemented and tested in
QEMU; see [HTTPS Download](HTTPS.md). The owner subsequently confirmed basic
HTTPS/UI operation on the physical E470. Extended physical entropy-health and
transfer validation remain follow-ups. Named zones/DST, automatic time synchronization and tray/FS settings
integration remain separate work.
