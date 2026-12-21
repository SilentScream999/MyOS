# Verification guide

## Main OS browser checkpoint (2026-12-20)

The native WebKit browser is included in the normal main-branch IMG and ISO.
The integration, known limits and validation results are recorded in
[Browser main integration](BROWSER_MAIN_INTEGRATION.md).

Save the prepared browser toolchain and cache paths in the ignored
`config.local.mk` (see `config.local.mk.example`). Normal image refresh
preserves saved data and settings:

    make iso

For a clean rebuild followed by an interactive QEMU boot:

    make clean && make iso && make run

Clean preserves the local configuration, upstream caches and USB image.
Standalone Python tests need the selected WebCore path passed explicitly
or exported in their shell.

The local-config workflow was verified on 2026-12-20 with plain `make clean`
and `make iso`, followed by `make run` with headless display, snapshot and
QMP capture arguments supplied by a temporary QEMU wrapper. The normal ISO
booted with networking; Start launch, HTTPS rendering, CPU-sample refresh and
Browser close/reopen passed. Saved settings/profile fingerprints survived the
image refresh, and the QEMU snapshot left its backing image unchanged.

Fresh-checkout setup was validated on Ubuntu 22.04 x86-64 on 2026-12-20.
A shallow recursive clone initialized the pinned Limine commit, downloaded and
verified all five source archives and five SDK packages, and built ICU, JSC and
WebCore using new Linux caches and standard host tools. Retrying setup reused
those caches. The readiness check, normal ISO/IMG build and QEMU Start launch,
HTTPS rendering, CPU-sample refresh and Browser close/reopen passed. All 13
setup regressions passed against the final scripts. The cold build used four
jobs initially and eight after measuring memory headroom; it is a substantial
one-time engine build. Evidence is in `.storage-test/fresh-setup-validation/`.

`make test-setup` checks download integrity, safe archive extraction, local
configuration preservation, ordered build stages and Python-update handling
without network access or package installation. `make setup-check` checks the
actual host packages and configured SDK/JSC/WebCore outputs.

Useful native regression commands (each QEMU run uses a snapshot, overlay or
disposable fixture image; keep runs sequential when they share monitor ports):

    python3 tests/qemu_browser_test.py --start --public --ethernet --restart
    python3 tests/qemu_browser_test.py --open
    python3 tests/qemu_bundled_apps_test.py --image wyzar-usb.img
    python3 tests/qemu_platform_security_test.py
    python3 tests/qemu_network_settings_test.py
    python3 tests/qemu_explorer_safety_test.py --replace-only
    python3 tests/qemu_browser_media.py "$WEBCORE_BUILD"
    python3 tests/qemu_browser_webcore.py "$WEBCORE_BUILD" --images --binary-stream --auto-form --connection-handoff

The publication fixture expects .storage-test/explorer-hardening-seed.img;
make a disposable copy of the built normal IMG for that input.
The browser CLI now defaults to wyzar-usb.img; --image selects a different
candidate explicitly. Synthetic origins use temporary packages, while the
main-image launch tests use production trust roots.

Run syscall stack checks for optimized and debug configurations separately:

    make OPT=-O2 test-syscall-stack
    make OPT=-O0 test-syscall-stack

The entry, non-inlined body and publication helpers must each stay within
1024 bytes. QEMU and host checks do not establish physical laptop GPU, Wi-Fi
or audio acceptance.


## ABI 41 Wi-Fi service

On the E470 connect, close Settings and verify its process exits. Check for
wifi-service during network use, then reopen Settings and try Sleep/wake,
Disconnect and Use Ethernet. Compare signal arcs with reception, check the
address status, and verify that an idle popup cannot cancel a new connection.
Keep names, keys and raw reports private. Record only frame type, status
and retry loss count if the first attempt fails again.

The E470 accepted the earlier bounded encrypted DHCP/gateway-ARP trial. The
ongoing connection, rekey/reconnect, shared interface and Settings candidate
still needs physical testing. Security host tests cover pairwise renewal,
GTK-only encrypted updates, bad MIC, stale/duplicate counters, explicit install,
unchanged-key PN continuity, GTK overlap and rejection of previous PTK reuse.
Private EAPOL tests cover persistent owner/generation access and group updates.
The security target also runs the actual shared owner under host sanitizers
with a synthetic clock/network ABI. It checks same-network RAM-only retry,
backoff, Sleep/busy deferral, wake, reset, manual disconnect, exhausted retries
and secret clearing. Superseding another window's epoch and losing the race
at connection start both discard the older owner's cached PMK. A full 1514-byte
Ethernet frame is encrypted/decrypted without truncation; oversize is rejected.

`tests/qemu_wifi_connection_test.py` drives the real Settings password UI and
CCMP owner, seeds only private association state with the debugger, and uses an
independent Python CCMP/Ethernet peer through the owner syscalls. It exercises
the actual shared DHCP/DNS/diagnostic/socket path, Settings exit after transfer to a distinct
service PID and explicit Ethernet/profile restoration. The private retired UI fixture
is injected only into the disposable ISO; it is excluded from production.
No fixture emulates the Intel radio or establishes physical renewal/Sleep claims.
`tests/qemu_wifi_settings_test.py` exposes only the tray presentation through
the debugger and clicks the actual popup and desktop launcher into the Settings
Wi-Fi page. Existing Settings profile tests still cover static apply/save,
cold-boot restoration, DHCP, malformed-profile fallback and no-NIC editing.

Software validation passed on 2026-12-15: host sanitizers/security and owner
lifecycle tests; native Settings connection with GTK renewal/retry and replay
rejection; shared encrypted DHCP/DNS/ping/TCP HTTP/UDP after closing Settings;
Ethernet return/profile preservation; taskbar popup/Settings navigation; Ethernet
profile persistence; existing three-NIC and socket/service regressions; ext4 app
retirement/user-data preservation; syscall stack limits; stock ISO/USB boots.
Production Settings/package/firmware/notices and USB archive CRC were verified,
including the preserved +360-minute clock correction. These software checks do
not replace physical Intel radio, rekey, reconnect and Sleep/wake acceptance.

Updated 2026-12-14. Run commands from the repository root in WSL/Linux.
Use current build artifacts, clang sanitizers, QEMU, OVMF and e2fsprogs as needed.
Build/setup instructions are in [README](../README.md).

The owner confirmed the refreshed HTTPS Download app works on the physical
E470 on 2026-12-14. This records basic manual download/UI acceptance; it does
not establish extended transfer stress or physical entropy-health coverage.
Wi-Fi bring-up is now authorized; see [the controller checkpoint](WIFI.md).

## Intel 8265 first controller checkpoint

`make test-wifi` runs ASan/UBSan tests for the exact PCI/subsystem/revision gate,
BAR/D0/configuration validation, bounded NIC/clock/access waits, radio-switch
polarity, interrupt and bus-master suppression, restoration after success and
failure, unavailable MMIO and device disappearance. There is no firmware, DMA
queue, radio transmission or connection implementation in this checkpoint.
The existing QEMU network probe also checks the read-only `/run/wifi.txt`
report on RTL8139, unsupported E1000 and no-NIC boots; these do not emulate an
8265. The owner subsequently confirmed the corrected E470 probe passed:
no error, host/PCI state restored and radio enabled. Raw photos/logs remain local
and ignored.

The 2026-12-14 checks pass: `make test-wifi`, `make test-network`, the three
QEMU NIC cases, stock ISO/USB boot and report display, and the syscall stack
budget. Final USB/ISO boot content is compared with the built kernel, shell
and initrd; the saved UTC profile and exact HTTPS package remain intact.
These automated checks establish integration and the simulated probe's behavior;
the separate owner report establishes physical access for that tested boot.

## Intel 8265 INIT firmware checkpoint

`make test-wifi` additionally verifies the public firmware/license hashes and
runs the real container through the bounded parser. Synthetic truncation,
duplicate/invalid TLVs, paging bounds and mutations are checked under ASan/UBSan.
The bootstrap model checks actual INIT section/chunk order, both CPUs, 36-bit
DMA addresses, RX descriptor publication, ALIVE v3/v4 framing, clock/RF-kill/
silicon gates, DMA and firmware failures, deadlines and shutdown verification.
No model result establishes physical firmware startup.

The native network probe checks syscall 239 action 20 rejects nonzero arguments
and returns unavailable on RTL8139, unsupported E1000 and no-NIC boots. Package
tests cover the current ABI maximum while keeping older app minimums. The syscall
dispatcher remains within its 1024-byte stack budget. Stock image checks also
verify the public firmware bytes in the kernel and matching notices/provenance
in recovery and persistent roots, with the saved UTC profile retained.

Next physical check: run `net wifi firmware` once, wait a few seconds, then
`net wifi`. Record firmware result/error, ALIVE and DMA-disabled status. The
test stops firmware after ALIVE; scanning/joining and operational firmware are
not implemented. Published DMA pages remain allocated until reboot, and Sleep
is blocked during work or after shutdown cannot be verified. Reboot before
retrying. The owner confirmed INIT ALIVE/no error/DMA disabled on the physical
E470. This establishes that tested initialization path, not a Wi-Fi connection.

## Intel 8265 NVM checkpoint

`make test-wifi` also models the scheduler command queue, pinned paging image
and read-only NVM requests. It checks both paging acknowledgement forms,
sequence/queue/opcode checks, truncated/oversized and mismatched replies,
one-to-three trailing bytes and fixed-size transport envelopes (ignored bytes
never enter section data), all short-header sizes and header-only error fields,
arbitrary returned type fields and upper-byte bits with request-selected
destinations (including a synthetic 64-byte software section),
empty EOF/missing-section responses, per-section and total bounds, MAC-override
fallback, metadata validation, timeouts and shutdown failure. DMA buffers are
checked for clearing after verified shutdown. Addresses in the model are
synthetic; no raw physical NVM is used as a fixture or exported to diagnostics.
The shared firmware model remains a separate regression check.

Header-only firmware error responses may retain a nonzero requested length.
Tests check status-first handling, optional lookup errors with arbitrary status,
factory-address fallback and the older NVM regulatory layout. Required-section
errors, errors after partial optional reads, missing hardware sections, invalid
factory addresses, short headers, truncated/oversized successful replies and
optional-command timeouts must still fail. No error payload enters section
storage or its byte totals.

Native QEMU tests check action 21's invalid-argument and no-target results on
RTL8139, unsupported E1000 and no-NIC boots. Package tests cover ABI 33 and the
syscall stack budget remains unchanged. These do not validate physical NVM.
For an E470 regression check, use a fresh boot and run `net wifi nvm` directly, wait,
then `net wifi`. Record the NVM result, paging, checkpoint error, factory-address
validity and DMA-disabled state. No raw section dump or hardware MAC is needed.
The owner confirmed this full checkpoint passed on the physical E470 on
2026-12-14, including optional-override fallback to factory registers, final
metadata validation, paging and verified DMA shutdown. This is one diagnostic
checkpoint acceptance, not sustained wireless operation. The combined runtime
checkpoint below subsequently passed on hardware; passive scanning is the next
hardware gate and secure joining remains a future stage.

## Intel 8265 calibration/operational checkpoint

`make test-wifi` also parses the pinned operational image and calibration TLVs,
models both firmware boots and the verified stop/restart between them, and
checks asynchronous PHY records before/after command acknowledgements. It covers
record bounds, duplicate updates, descending channel-group notifications,
full-size RX/PHY commands, incomplete calibration, deadlines, radio changes,
calibration replay rejection and shutdown failures in either phase. Regulatory
tests cover exact response bounds, invalid countries/counts, empty channel maps,
NVM/firmware/host intersection, world-domain TX exclusion and DFS exclusion.
Private buffers must clear after verified shutdown and remain retained when
shutdown is uncertain. All addresses and calibration records in tests are
synthetic. Existing probe/INIT/NVM sanitizer regressions remain required.

Native QEMU tests cover action 22's structure/version/reserved/country/page
checks and unavailable-adapter results. They do not emulate an 8265 or prove
calibration/radio behavior. For physical acceptance, refresh the USB, boot
fresh, run `net wifi runtime CA` directly, wait several seconds, then `net wifi`.
Record calibration, operational ALIVE/paging, replay, regulatory discovery,
checkpoint error and verified DMA shutdown. The complete checkpoint should
stop without scanning/joining or changing the wired profile. Keep its raw
report and any screenshots local. The owner confirmed the full runtime
checkpoint passed on the physical E470 on 2026-12-15. Firmware domain was world
with 15 passive candidates and zero active candidates. This establishes the
tested startup/calibration path, not a working wireless connection.

The scan-parser host tests cover beacon/probe framing, truncated/duplicate IEs,
SSID/channel bounds, RSN suite counts, CCMP/PSK selection, protected-management
requirements, unsupported/no-pairwise modes, table limits/expiry, hidden SSIDs,
escaped labels, clearing private rows and deterministic mutations. All frames
and identities are synthetic; no physical scan capture is a fixture. Passing
these parser tests alone does not establish radio behavior or a secure handshake.

## Intel 8265 passive scan checkpoint

ABI 35 adds scan action 23 and owner-only result query action 24. Sanitizer
models check pinned command versions, auxiliary queue/station and PHY setup,
zero active dwell/SSID masks, disabled passive-to-active conversion, legacy ACKs,
CRC/status and RX bounds, malformed management frames, completion before ACK,
wrong UID/status, radio disable, deadlines, trusted firmware MCC notifications,
shutdown failure, buffer clearing and result ownership/generation/index bounds.
All identifiers and frames are synthetic. Native QEMU network tests check the
new structures, invalid pages/version/reserved fields, unavailable adapters and
terminal commands on wired/unsupported/no-NIC boots. QEMU does not emulate the
Intel card.

The owner confirmed physical scan acceptance on 2026-12-15: auxiliary/setup
ready, completed passive scan, valid beacons and local results, no checkpoint
error and verified DMA shutdown. To reproduce, refresh the USB and boot fresh; run
`net wifi scan CA` directly, wait several seconds, then `net wifi`. Expected
results are passive scan passed, scan status 01, no checkpoint error and DMA
disabled. Use `net wifi networks` in the same Terminal for local results. Share
only the metadata report, not network names or BSSIDs. No join/key/data command
is implemented, and this attempt stops the controller after collecting results.

The 2026-12-15 candidate passes `make test-wifi` (ASan/UBSan), package tests,
the syscall stack budget, all three QEMU network cases and stock ISO/USB boots.
Scan/station/PHY/RX wire sizes and offsets were independently checked against
the cached public FreeBSD definitions. The refreshed ISO/USB boot contents
match the kernel, shell and initrd; firmware notices and the production HTTPS
package match source, the USB retains its confirmed +360 RTC correction, and
the refreshed USB ZIP passes its CRC check. The local privacy review found only
public upstream author addresses in added license notices, with no raw reports,
actual network names, device addresses or credentials included in pending
source changes. Test identities remain synthetic.

The first physical passive attempt passed runtime/calibration/regulatory
startup but failed with a firmware fault at auxiliary ADD_STA 18, before RX;
DMA shutdown was verified. A subsequent candidate fixes station API selection:
the pinned image advertises STA_TYPE and ADD_STA v10 even with legacy RX, so
it requires the extended 48-byte body and AUX_ACTIVITY type. Models check
v10, the separate v7 branch and inconsistent/unsupported versions; the offline
upstream-layout oracle checks both sizes and the station-type offset. The revised
candidate subsequently passed on the physical E470. Raw diagnostic files remain
outside Git. That single-pass result still selected world with zero active
candidates. The subsequent ABI 36 three-pass survey resolved this gate: the
owner confirmed actual firmware Wi-Fi-source CA, matching NVM/FW active
permission on channels 1–11 and 20 MHz support. The initial 5 GHz subset remains
restricted. Country IE metadata does not grant permission.
The station-format candidate passes the complete Wi-Fi sanitizer suite and an
additional same-step firmware-fault cleanup regression, independent v7/v10
layout checks, stack budgets and stock ISO/USB boots. Images and the CRC-checked
USB ZIP are refreshed; exact notices, HTTPS package and confirmed +360 RTC
correction remain verified. No public ABI or app minimum changed for this fix.

## Intel 8265 survey, association and WPA2 components

ABI 36 survey models check three unique scan UIDs, bounded notification
settling, firmware-source MCC updates and shrinking channel permissions. Local
network grouping tests preserve raw SSID boundaries and select an eligible
2.4 GHz candidate independently of the strongest displayed access point.

ABI 37 association sanitizer models validate pinned command layouts, exact
queue/index TX completion, early RX/time-event delivery, AP rejection,
cancellation, owner/timeout handling, radio disable and verified DMA cleanup.
On fresh physical boot run `net wifi associate CA`, wait about 15 seconds,
then `net wifi networks` and `net wifi choose <number>` in the same Terminal.
Choose an eligible candidate within 60 seconds; `net wifi stop` cancels.
Check `net wifi` for authentication/association yes, completed trial, no error
and DMA disabled. No password is needed: the trial deauthenticates before keys
or data. The owner confirmed this full management trial passed on the E470,
including authentication/association, all three TX completions and shutdown.
Do not share the network list.

The ABI 37 candidate passes Wi-Fi/security sanitizers, the native build, package
tests, syscall stack budgets, wired/unsupported/no-NIC QEMU network cases and
stock ISO/USB boots. Exact boot contents, firmware notices, production HTTPS,
the confirmed +360 RTC correction and refreshed USB ZIP CRC were verified.

The first physical association trial passed MAC/binding but stopped at the
time-event reply checks, before management TX; verified DMA shutdown passed.
The revised session tests cover a zero-status acknowledgement with successful
start, early start delivery, failed/missing starts, explicit acknowledgement
error bits, wrong event type/MAC context, short response and transport failure.
Only a matching successful start enables TX. The added diagnostic line has
bounded status/context metadata and no identifiers. The subsequent physical
retry passed with acknowledgement status zero, confirming the compatibility
change while retaining the successful event-start gate.

ABI 38 adds the bounded native Wi-Fi Setup password-check trial and owned EAPOL
transport. The 33 association/EAPOL models cover ordinary/QoS RX, AP binding,
encrypted/fragment/A-MSDU/CRC/malformed rejection, typed M2/M4 TX and cleanup.
Session/editor sanitizers exercise ownership/generation, queue bounds, exact RSN
allowlists, completed-TX confirmation, masked editing without clipboard export,
deleted tails and credential clearing. `tests/qemu_wifi_handshake_test.py` seeds
only a private synthetic owner session through the debugger, then drives the
actual native app, syscalls and crypto. Independent Python HMAC/AES wrap verifies
M2/M4, GTK/install confirmation and the completed-TX gate. The bad-MIC case
sends no M4, requests stop and clears credentials. Both native cases passed.
The fixture adds no product backdoor and does not emulate Intel RF behavior.
The owner subsequently confirmed full WPA2, key-install confirmation, M4 and
verified DMA shutdown on the physical E470. Persistent association/rekey and
public wireless interface integration remain pending.
The ABI 38 candidate also passes package verification, syscall stack budgets,
all three wired/unsupported/no-NIC QEMU cases and stock ISO/USB boot checks.
The refreshed images contain the exact Wi-Fi package, all seven icon sizes and
public notices, with no synthetic fixture credentials/probe programs included.
Production HTTPS, the confirmed +360 clock correction and USB ZIP CRC remain
verified. Use `python3 tests/qemu_wifi_handshake_test.py` for the native fixture;
it requires the existing WSL QEMU/GDB tools and Python `cryptography`.

`make test-wifi-security` runs real-crypto synthetic PMK/PTK/MIC/unwrap/CCMP
vectors, simulated four-way exchanges, nonce/replay/GTK validation, explicit
key-install confirmation, duplicate-M3 handling and encrypted frame adaptation
under ASan/UBSan. `make test-wifi-security-qemu` uses a private probe ISO for
native crypto/entropy/private-heap checks and missing-entropy failure. Both
passed during component development. Rekey, persistent radio transport and
shared interface selection remain subsequent stages.

ABI 39 adds eight association promotion models for fresh trusted beacon timing,
associated-MAC modify, quota API v2 and protection-event removal, including
missing beacon, rejected quota, firmware fault, radio disable, missing removal
acknowledgement, wrong quota API and stale beacon timing. The complete 41-model suite passes with
ASan/UBSan. `wifi_data_test.cpp` drives the real private IPv4/DHCP services
against a synthetic peer through lease conflict probes and gateway ARP, then
checks clearing. Data-pipe tests cover ownership/generation, bounded queues and
protected AP-bound frames. The native handshake fixture also independently
checks app CCMP TX, pairwise and QoS group RX, and replay rejection through the
actual owner syscalls. The physical E470 report also confirms encrypted DHCP
and gateway ARP passed, with associated-MAC/quota/protection release, key-install
confirmation, clean deauthentication and verified DMA shutdown. The raw report
remains outside Git; persistent links, rekey and broader reliability testing
remain separate gates.
Unsupported padded legacy RX frames are counted separately and rejected; no
guessed padding adjustment exposes them to protocol parsers.
The final ABI 39 build passes the security and package suites, syscall stack
budgets, native encrypted-frame fixture, all three QEMU network configurations
and stock ISO/USB boot checks. Exact boot files, production Wi-Fi/HTTPS packages,
icons/notices, the confirmed +360 correction and USB ZIP CRC are verified.
Raw hardware reports remain outside the checkout. The production Wi-Fi app
contains no synthetic AP credential, and private probe programs are excluded
from the recovery archive.

## Boot clock, splash pacing and wallpaper regression

The TLS-capable QEMU CPU setting exposed unsupported CPUID leaf aliasing in the
old USB/resource timing helper. A reproduction observed a 96-TSC-tick splash
interval and a wallpaper read timeout despite the saved asset being present.
The fix checks the highest supported basic leaf, explicitly selects subleaf
zero, validates the actual TSC ratio and publishes the verified PIT/HPET boot
calibration for shared driver/resource deadlines. CPU base MHz is not treated
as TSC frequency. The splash rebases after calibration; taking its timestamp
inside IRQ exclusion prevents stale-time subtraction after interrupt reentry.

`make test-boot-timing` passes ASan/UBSan tests for unsupported/aliasing leaves,
missing ratio fields, frequency bounds, measured-clock preference, fractional
frame cadence, catch-up and backward/stale timestamps. `make
test-boot-timing-qemu` uses disposable images with qemu64/one CPU and max/one and
four CPUs. Each boot checks that the wallpaper loads before shell startup,
resource deadlines and the 30 Hz animation use the same measured frequency,
and the splash retires. Captures remain local. USB hub/root reset, read/write
completion and timeout/retry sanitizer regressions also pass.

Evidence stays ignored in `.storage-test/boot-timing-{before,host,build,qemu}.log`
and `boot-timing-max-1.png`. Splash handoff, native TLS/GUI behavior, stock images
and the retained time profile are checked separately in `boot-timing-splash.log`,
`boot-timing-tls.log`, `boot-timing-artifacts.log` and
`boot-timing-package-image.log`.

### Brief loading ring pauses

On a `BOOT_DIAGNOSTICS=1` build, compare these entries in `/bootlog.txt`
between machines using the same image.

- The timer verification line identifies the PIT or local APIC timer.
- `PS/2 initialization` reports elapsed milliseconds and frames drawn. If
  the keyboard never responds, repeat setup and reset can each take 250 ms.
  The keyboard driver masks interrupts to protect replies. The ring should
  still draw about 15 frames in 500 ms, even with a stationary IRQ count.
- `Longest splash gap after calibration` gives milliseconds, timer IRQs
  delivered in the interval and the stage at the end of the gap. This covers
  the calibrated clock through the start of desktop presentation. Few IRQs
  during a long gap can indicate a section with interrupts masked. A large
  count means the timer was advancing while the ring was waiting for CPU time.

Run `python3 tests/qemu_boot_splash_test.py --diagnostics --no-pit` to check
the local APIC fallback. Omit `--no-pit` for the default PIT. The ordinary
QEMU keyboard acknowledges commands promptly. In a separate test kernel,
simulating absent PS/2 ports (reads returned 0xff, writes ignored) reproduced
about 500 ms with zero frames on either timer before the fix and 15 frames
afterward. This simulation does not establish the cause on physical machines.

## UTC and hardware randomness

`make test-platform-security` passes under ASan/UBSan: Gregorian bounds,
post-2038 conversion, RTC correction/profile parsing, unconfirmed and invalid
time, stopped-clock and cumulative backward-step rejection, hardware-source
absence/retry limits, startup/stuck-output checks and atomic failure output.
`make test-platform-security-qemu` passes all four disposable four-CPU boots:
strict pointer/version/length checks, an unmapped output page, real hardware
random instructions, failed clock-save preservation, shell UTC confirmation,
cold-boot profile restore, a CPU without RDSEED/RDRAND, confirmation clearing,
malformed-profile fallback and RAM recovery's session-only save.

The complete host network and package suites pass. QEMU network and socket
regressions pass, including three concurrent 128 KiB streams and no-NIC boots.
The syscall dispatcher remains within its 1024-byte budget at 1000 bytes;
the file-operation helper uses 616 bytes. The refreshed USB and ISO boot files
match the current kernel/shell/initrd, and both stock images boot successfully;
the USB check uses a disposable clone. Persistent user files/settings are retained.

Private evidence: `.storage-test/platform-{host,packages-host,qemu}.log`,
`platform-network-regression.log`, `platform-final-stack.log`,
`platform-images.log` and `platform-artifacts.log`. See
[UTC and randomness](SECURE_PLATFORM.md) for semantics and pending E470 checks.
The owner subsequently confirmed the manual UTC clock, saved settings, reboot
and Sleep/wake checks passed. Physical entropy/HTTPS checks remain pending.

## Native TLS and HTTPS Download

`make test-https` passes ASan/UBSan URL parsing, fragmented fixed/chunked binary
bodies, oversized/ambiguous/truncated responses, authenticated-close framing,
redirect parsing, 5000 parser mutations and bounded formatting (including a
non-terminated precision-limited string). `make test-https-qemu` uses local
Python/OpenSSL servers and generates all certificate keys in ignored storage.
It checks the full public root bundle, real TLS 1.2 RSA/TLS 1.3 ECDSA, DNS/IP/SNI
verification, exact rejection flags for wrong/expired/future/untrusted certs,
missing entropy, changed UTC, abrupt TLS closure, malformed bodies, HTTPS-only
redirect bounds, cancellation and destination races. The real GUI downloads a
131117-byte binary file and verifies Escape cleanup after partial bytes arrive.
A CPU without AES-NI checks a verified download using software AES.

`make test-time-image` checks that a newly created image starts without a saved
time profile, a normal boot/app refresh preserves one, and a subsequent fresh
build removes it. All images are disposable. The standard persistent image's
requested setting is configured separately through QEMU and retained across
refreshes; its local value is not a kernel default.

Host clock/randomness and package regressions pass. Imported upstream files and
the embedded public CA bundle match their pinned checksums. Production ELF
inspection confirms that generated fixture certificates/private keys are absent.
Privacy review matches in upstream files are unchanged public source/license
content; certificate fingerprint matches are public CA metadata. Project-source
matches are deliberate invalid-URL or QEMU/test addresses. Raw reports, test
keys, captures, logs and generated disk images stay local.

Evidence stays in `.storage-test/https-{host,regressions,final-build,images,artifacts}.log`,
`tls-qemu.log` and `time-image.log`. GUI capture:
`.storage-test/tls-fixtures/gui-complete.png`. See [HTTPS Download](HTTPS.md).
Final `.storage-test/https-package-image.log` checks the persistent time profile,
exact installed production package, bundled licenses/provenance and embedded
public roots. The local USB ZIP is refreshed and CRC-checked; it stays ignored.

## E470 sleep integration

The owner confirmed the remaining hardware endurance checks passed and
authorized normal-boot integration. `wyzar-usb.img` is now the standard
integrated image: boot the ordinary **WyzarOS** entry without an E470
command line or diagnostic menu selection. Automatic S3 selection requires
the validated Lenovo TP-R0D firmware/EC fingerprint, owned native EC event
backend, matching legacy ACPI registers and all detected CPUs online without
x2APIC. Existing Intel display, renderer, controller and mounted USB-root
checks still gate availability. Full graphics, cursor, video, HDA and SMP
restoration follow the validated multicore path. Other physical platforms
retain their existing S1/unavailable behavior.

The tested QEMU q35 TCG counterpart also auto-selects S3 when firmware exposes
it, only with BOCHS/BXPC identity, its 0x600/0x604 fixed-event register layout,
SCI 9 and matching multicore topology. It exercises the default-entry path
without pretending to emulate Intel cursor/video or the E470 EC.

Host selection tests reject modified OEM/table identities, missing EC
ownership/fingerprint, wrong registers/state, missing CPUs, x2APIC and
unmatched hypervisor/chipset profiles. Normal-entry verification commands:

```sh
make test-battery
IASL=/path/to/iasl python3 tests/qemu_e470_compositor_resume_test.py wyzar-usb.img --normal-boot --cycles 5 --exfat --firmware-status --power-button
python3 tests/qemu_e470_video_resume_test.py wyzar-usb.img --normal-boot
python3 tests/qemu_e470_compositor_resume_test.py wyzar-usb.img --normal-boot --final-action restart
```

All four checks passed for the integrated image. The normal-entry endurance
run completed five wakes with four CPUs online, compositor on CPU 2, recorded
audio, exFAT/root writes, firmware sleep-status transitions and power-button
sleep, followed by clean shutdown and filesystem checks. Separate runs passed
active/paused video restoration and two wakes followed by guest restart.
QEMU uses software graphics; native Intel graphics coverage comes from the
previous hardware tests. Initial integration image SHA-256:
`8164c1fcd00085ef64cdd06a53cf9b1f7578b699e8489f56208320ccc6f17f45`.

The video test seeds the original clip only into its private clone; the
standard image does not require a bundled test video. Diagnostic E470 entries
remain available with `tools/make_usb_image.py --e470-sleep`, but are not
needed for normal operation. The owner accepted the normal-entry integration
after hardware testing, including the reported four-hour sleep below. On
2026-12-13 the six superseded E470 test images were removed at the owner's
request; `wyzar-usb.img` is the current image. Historical candidate names and
hashes below are retained as the bring-up record.

### Production power logging

Normal builds now use `POWER_DIAGNOSTICS=0`. Verbose EC/HKEY setup, event
codes, audio-control messages and native S3 verification logs require
`POWER_DIAGNOSTICS=1`. The flag also removes diagnostic-only Fn/EC snapshots,
the timed wake monitor, observational OSIF/H8DR/LNUX evaluations and GPE-info
reads from the normal path. Firmware initialization, EC burst rearm, hotkey
readback, keyboard repeat and input-service timings remain functional in both
configurations. Warnings/errors and basic sleep/resume status stay enabled.
QEMU's port 0xe9 test traces remain independent of the desktop log so the
normal image can still be checked without enabling native diagnostics.

Both flag configurations build, and sanitizer tests cover disabled diagnostic
side effects plus battery scheduling and audio/EC protocols. Quiet-image
regressions inspect the actual kernel boot log as well as exercising devices:

```sh
python3 tests/qemu_e470_compositor_resume_test.py wyzar-usb.img --normal-boot --quiet-power --exfat --cycles 3
python3 tests/qemu_e470_compositor_resume_test.py wyzar-usb.img --normal-boot --quiet-power --remove-root
```

Both runs passed: three audio/exFAT wakes retained four CPUs and compositor
placement, and the missing-drive case retained input/rendering and shutdown.
Boot-log assertions confirmed verbose messages were absent while the missing-
drive warning remained visible. Filesystem integrity checks passed.

Accepted quiet baseline image SHA-256:
`f948d33ee9040a4cb01003151d0a257f501bbacc123c9fed125514350f09778c`.
The owner subsequently returned
`.storage-test/e470-main-quiet-four-hour-bootlog.txt` and reported a four-hour
sleep. The normal entry auto-selected E470 S3; the capture contains one power-
button suspend and completed desktop resume. Both USB disks were rediscovered,
the hardware cursor latch passed after wake, the compositor presented on its
secondary CPU and the audio-key mode readback succeeded. No missing-system-
disk warning, GPU fallback or EC timeout appears. The elapsed sleep duration
comes from the owner's report; this log does not timestamp the suspended interval.
The unsupported SCSI cache-flush response and unrelated root-port enumeration
failures also occur before sleep. Actual key delivery and native battery-worker
CPU changes cannot be established from this quiet log alone.

### SCI idle overhead candidate

Two owner reports showed 117,788 microseconds of worker CPU in 25,149
milliseconds (0.468% of one logical CPU), with the expected 1,250 worker
loops, 50 HKEY polls, 100 SCI scans and no EC failures/heavy firmware events.
The worker previously repeated PIC masking, ELCR setup and IRQ registration
on every idle loop. The candidate reads the actual PIC mask and leaves an
already armed, healthy SCI alone. Event-service and battery-sampling intervals
are unchanged. New report counters distinguish IRQ rearming from idle skips.

`make test-battery` extracts the production finish routine and runs sanitized
port-I/O regressions with diagnostics both off and on. They cover 1,250 idle
iterations without register writes, real IRQ rearming while preserving the
EC query latch, suspend/resume, failed EC masking, unrelated PIC/ELCR bits,
unowned IRQs and externally masked-line recovery. These host tests and the
kernel/image build passed. The quiet normal-entry QEMU suite also passed
three wakes with recorded audio, exFAT/root writes, four CPUs, secondary-CPU
composition, shutdown and filesystem integrity checks. QEMU does not exercise
the native E470 SCI observer.

The owner returned three native reports, preserved as
`.storage-test/e470-ec-irq-after-battery-{1,2,3}.txt`. Their consecutive
45.298/45.426-second intervals used 136,911/159,012 microseconds of worker CPU:
0.302%/0.350% of one logical CPU, or 0.326% across the full 90.724 seconds.
This is about 30% lower than the earlier 0.468% observation. Idle skip/rearm
deltas were 4,451/36 across 4,487 loops, confirming the optimized path runs.
No EC failures or heavy firmware events appeared; the second interval included
one normal five-minute metadata refresh. Different observation windows do not
establish a controlled benchmark or the maximum one-second CPU peak. Native
sleep/hotkey behavior was subsequently confirmed: the owner reported working
volume keys and power-button sleep/wake. Remaining CPU peaks recur every five
seconds, consistent with the existing battery-sampling period.

Candidate `wyzar-usb.img` SHA-256:
`5ec91bc3591da4ead22a4dca0deff5d0f8f67df8dbe03736bb3d6c2f2af69bc4`.
### Battery sample CPU breakdown

The next diagnostic image keeps the validated IRQ idle shortcut and records
per-sample scheduled CPU time for AC before/after, battery presence, metadata
and status evaluations in `/run/battery.txt`. It adds no firmware evaluations
or verbose logging and leaves battery/hotkey intervals and EC waits unchanged.
The real-AML QEMU battery test checks that the phase fields are present and
their sum does not exceed total sample CPU time, alongside its existing battery
state, metadata caching, AC, warning, malformed-response and replacement tests.
One native report from this image can identify the dominant evaluation; it
does not yet claim to remove the five-second CPU peak.

The sanitizer suite, kernel/USB/ISO build and full real-AML QEMU battery test
passed, including the nonoverlapping phase-time assertion. The normal-entry
QEMU suite also passed two wakes with four CPUs, secondary-CPU composition,
verified USB writes, shutdown and filesystem integrity checks. Profiling image
`wyzar-usb.img` SHA-256:
`984f2aeaa5094444daf595760df13f78c222fccdf6489cf06414988eef7bbff6`.
Boot the profiling image, let at least several five-second samples complete,
then capture one fresh `/run/battery.txt` to attribute the remaining cost.

The returned `.storage-test/e470-battery-sample-phases-hardware.txt` records
3,019 microseconds of sample CPU: AC before 508, presence 297, metadata 0,
status 1,935 and AC after 275 microseconds. Elapsed sample time was 26 ms;
the EC was healthy. These are one sample's timings, not maximum values or a
controlled speedup over prior captures. The phase sum is 3,015 microseconds.
At the usual one-second Task Manager refresh this sample alone represents
about 0.3% of one CPU; it does not fully account for an observed peak above
1%. Report formatting/publication and other worker work are outside the
current `sample_cpu_us` measurement and remain possible contributors.

### Complete battery-worker accounting

After the owner confirmed the greater-than-1% peak persists every five seconds,
the next profiling image measures event work, reads/ownership, report building,
RAM publication, warning/UI work, and final IRQ/power handling through the end
of each sampled worker iteration. Reports contain the previous completed and
peak sampled updates, each with a timestamp, plus maximum loop/event times
across all worker iterations. This avoids attributing current firmware timings
to an earlier publication and includes report generation in the measured total.
The real-AML QEMU test waits for a completed record and verifies its stage sum
matches the whole-update total and that the timestamp predates the current
sample. No firmware sequence, EC wait or polling interval changes are included.

Sanitizer checks, kernel/USB/ISO builds, the real-AML battery suite (including
whole-update sum/timestamp assertions) and two normal-entry QEMU sleep/wake
cycles with USB writes, shutdown and filesystem checks all passed.
Whole-worker profiling image SHA-256:
`34fa2585107c36ed826d7c4fc9770563f3f4d8fb42b283b7261cf808e8444a3b`.
Capture a fresh `/run/battery.txt` after at least 30 seconds on the E470. Native
whole-worker timings and the remaining greater-than-1% peak are still pending.

The returned `.storage-test/e470-battery-whole-worker-hardware.txt` records
a completed update at tick 175,233 ms using 12,952 microseconds of CPU:
events 4, reads/ownership 12,467, report formatting 260, publication 188,
warning/UI 0, tail 31 and other overhead 2 microseconds. The components sum
exactly to the total. Thus report formatting/publication account for only
448 microseconds of this update; the read path dominates. The following
firmware sample used 12,842 microseconds, including 11,592 in `_BST`, with
no EC failure or heavy firmware event. These measurements explain a roughly
1.3% contribution to a one-second CPU window when the update occurs.

A separate peak at tick 8,451 ms used 1,335,820 microseconds, of which
1,321,428 were in report publication. This is an early publication stall,
not the latest ordinary update; allocation, storage-mutex acquisition, RAM
copy and RTC timestamp work are not yet timed separately. Do not attribute
the stall to one of those causes without further evidence. The recurring
sample spike directs further investigation toward `_BST` and EC execution,
rather than normal report formatting/publication.

### Runtime AML allocation and report snapshot candidate

The candidate adds a bounded 80 KiB cache for small runtime AML allocations,
preserving heap fallback for startup, large requests and exhausted bins. This
targets the repeated general-heap first-fit scans used by interpreter objects;
the timing captures did not yet separate allocator CPU from other `_BST` work.
It changes no firmware method, EC handshake or polling interval.

Report publication now uses a preallocated read-only VFS snapshot mounted over
the `/run/battery.txt` placeholder. It avoids RAMFS growth/free, RTC timestamps
and truncation during periodic writes. The original 1.32-second publication
stall was not attributed to one specific suboperation; the new path removes
allocation and RTC from that timed region, leaving mutex/copy costs measurable.

Sanitized tests exhaust/reuse every allocation bin, check alignment, invalid
and double frees, and stress mixed-size live allocations for overlap. The
snapshot test covers 1,000 publications without allocation/clock reads,
read/stat/list sizes, shortening/empty reports, bounds failures and read-only
mount behavior. Both tests and the battery/IRQ host suite passed.

Kernel/USB/ISO builds and the full real-AML battery suite passed, including
runtime allocation-cache hits and zero snapshot publication failures. The
normal-entry quiet QEMU suite passed three wakes with recorded audio, exFAT/
root writes, four CPUs, secondary-CPU composition, shutdown and filesystem
integrity checks. These do not measure native E470 CPU improvement.

Candidate `wyzar-usb.img` SHA-256:
`c9d8d96c820a50e5a7502fc9f01184fb14a3379da411706900cb114cc1754a43`.
Native acceptance requires a fresh battery report (allocation hits/fallbacks,
whole-update and publication CPU), volume keys and power-button sleep/wake.

The owner reported that the CPU spike disappeared and other functionality
remained working, but battery reports were always zero bytes. The snapshot was
still being generated; normal disk-root selection clears the VFS mount table,
discarding the new report attachment and exposing its empty RAMFS placeholder.
The prior synthetic battery test booted without a disk/root switch and read the
private formatting buffer, so it did not catch this namespace failure.

The repair restores the existing report attachment after disk-root selection
and both recovery-root fallback paths, preserving the snapshot contents. Host
tests reproduce the empty placeholder after root switching, verify remounting
without data loss/allocation/RTC calls, and cover repeated recovery fallback.
The packaged normal-boot sleep test now checks the active mount table and the
published snapshot bytes using actual C++ structure offsets, at boot and after
each wake (including removed-boot-drive recovery). It no longer relies solely
on the private formatting buffer. The allocation cache and periodic publication
paths are unchanged by this mount repair.

The repaired image passed sanitizer checks, kernel/USB/ISO builds, three
normal-entry audio/exFAT wakes and removed-boot-drive recovery. The new live
report mount/data assertions passed at boot and after each wake. Shutdown and
filesystem integrity checks also passed. Repaired `wyzar-usb.img` SHA-256:
`b2922981c1523c1bc4434638d5b9ecf1abcf7228b3d7444447492178fb7bda3e`.
Capture a fresh report on the E470 to confirm visible publication and quantify
the owner's observed elimination of the CPU spike.

The populated `.storage-test/e470-battery-cache-remount-hardware.txt` confirms
zero publication failures and 3,064 allocation-cache hits/217 fallbacks. Its
latest completed update used 3,098 microseconds (reads 2,772, formatting 286,
publication 3), versus 12,952 in the earlier observation. The current firmware
sample used 2,895 microseconds, including 1,812 in `_BST`. These captures and
the owner's report support improved steady behavior; they are not controlled
benchmark intervals. The early peak remained: at tick 8,446 ms, publication
used 1,329,772 microseconds of a 1,333,588-microsecond update.

### Isolated runtime-report locking

The snapshot still used `storage_guard`, shared with USB enumeration. The
next repair removes that unnecessary dependency using a private IRQ-safe
snapshot lock. It covers only bounded kernel-memory access, with copy-out to
callers after unlocking. A root-switch-safe mount is retained. Host tests ban
references to the global storage guard and stress two concurrent publishers
and a reader for coherent snapshots; the existing allocation/RTC and namespace
regressions remain. The native early peak is not yet attributed within the
old lock/scheduling path; the new publication path cannot wait on USB's
filesystem mutex. Native timing confirmation is still required.

Sanitized tests passed, including concurrent snapshot readers/writers, the
no-global-storage-guard compile check, allocation/RTC checks and root-switch
restoration. Kernel/USB/ISO builds and three normal-entry audio/exFAT wakes
passed, with live report mount/data assertions, four CPUs, secondary-CPU
composition, shutdown and filesystem integrity checks. Isolated-lock image
`wyzar-usb.img` SHA-256:
`c81bd7edb136c2c9945a6f380584b56392f398fd0119c2e27b9362792501ab01`.

The returned `.storage-test/e470-battery-private-lock-hardware.txt` confirms
the long publication peak is absent in this run. The largest sampled update
was 12,062 microseconds at tick 3,394 ms (reads 11,423, formatting 501,
publication 3). The latest completed update was 3,310 microseconds, including
2,979 in reads, 289 in formatting and 3 in publication. Maximum worker-loop
CPU was also 12,062 microseconds, versus 1,333,588 in the previous capture.
Publication failures and EC failures were zero; allocation-cache counts were
6,083 hits/468 fallbacks. This verifies the repaired report is populated and
supports the storage-lock dependency as the removed early-stall path. These
are separate runs, not a controlled average-CPU benchmark.

### Missing boot drive on wake

The owner found that removing the boot drive during S3 resumed the desktop
briefly, then froze it. The root-identity failure called the diagnostic
`finish()` halt while holding storage, USB, EC, audio and video ownership.
The normal disk-backed path now leaves the missing/changed disk offline,
disables further sleep, unwinds those owners and completes input/EC rearming.
It reports the failure in Boot Log and raises that window when available.
Reconnect the original boot drive and restart: existing root handles are
deliberately not rebound to newly attached media. Diagnostic test-stick
failures still use the test exit rather than publishing unverified media.

Regression commands remove the actual emulated boot device while suspended,
then check disabled Sleep, responsive PS/2 menu navigation, continued frame
composition and power actions through the resident Start menu:

```sh
python3 tests/qemu_e470_compositor_resume_test.py wyzar-usb.img --normal-boot --remove-root
python3 tests/qemu_e470_compositor_resume_test.py wyzar-usb.img --normal-boot --remove-root --final-action restart
python3 tests/qemu_e470_compositor_resume_test.py wyzar-usb.img --normal-boot
```

Updated image SHA-256:
`f585b178310275470633d1a6a0aa95abd0d522c2dfeb3497eeba58e6d0088cff`.
The kernel/image build and all three regression commands passed. Both removed-
drive cases retained responsive menus and rendering and completed their power
action; the connected-drive run completed two normal wakes with verified USB
writes. Filesystem integrity checks passed for all three private image clones.
Physical acceptance of this removed-drive recovery remains pending.

### Hardware bring-up and validation history (December 11--13)

The owner confirmed built-in volume keys across two S3 cycles with EC burst
rearming, then confirmed the fast-repeat image restores responsive held-key
input. Hardware cursor restore subsequently passed three cycles and visual
checks. At that stage the hardware baseline was `wyzar-e470-cursor-resume.img`.
QEMU passed three wakes with
boot/wake repeat acknowledgements, four online CPUs, compositor on CPU 2,
recorded audio, external exFAT storage, persistent USB-root writes and AML
`_SST` arguments. These are scoped results, not complete hardware coverage.

The video-resume candidate now enables cursor, video-engine bring-up and the
video presentation probe in the experimental full-graphics entries. The
blitter-only entry continues to omit these features. Software playback alone
does not validate hardware decoding; inspect the boot log and player report.

| Order | Remaining work | Hardware acceptance |
| --- | --- | --- |
| 1 | Hardware cursor suspend/resume: release cursor ownership before firmware handoff; restore GGTT mapping, buffer/watermark state and verify latch before enabling the WM hook | Move pointer, drag windows, resize in all directions and check text cursor shapes before/after several wakes; no invisible, duplicate or frozen pointer; software fallback on failure |
| 2 | Video engine and presentation: stop accepting jobs, settle/cancel in-flight work and preserve surface ownership; rebuild GPU mappings/context and verify decode/presentation after wake | Start video after wake; sleep paused and playing; resume, seek, resize, fullscreen and close/reopen; verify audio synchronization, GPU path and no stale surface or hang |
| 3 | Combined hardware endurance and device checks | At least 20 mixed idle/loaded cycles plus a longer sleep; verify PS/2 repeat/modifiers/trackpad, USB keyboard/media keys, hotplugged storage and file integrity, speakers/headphones, battery/AC reporting and clock; shutdown/restart after wake |
| 4 | Normal-boot integration | Select the validated E470 S3 backend through platform/capability detection; run the same checks from the ordinary OS entry, retaining explicit diagnostics for unsupported machines and failed restore |

Power-button wake is tested on this machine. Lid wake, other wake sources,
other ThinkPads and other PC models require separate validation. Preserve
the successful hardware baseline while enabling each remaining subsystem.
QEMU cannot prove Intel cursor latch, native EC event generation or Intel
hardware video behavior.

### Hardware cursor candidate

`wyzar-e470-cursor-resume.img` retains the EC burst rearm and fast PS/2 repeat.
Use **E470 sleep (multicore + full graphics)**. The blitter-only entry keeps
the software cursor. The full-graphics entry enables the same cursor latch
probe used by normal boot. The cursor sprites remain pinned and are reused
across wake; `gpu_cursor_prepare` rebuilds their GGTT mapping without another
allocation each cycle.

Before firmware sleep, with the compositor parked, the WM hardware hook is
removed and the original cursor control, position, base, display-buffer and
watermark registers are restored. A bounded frame-boundary check confirms
the disabled cursor state. Failure cancels sleep. After graphics restore and
before releasing the compositor, cursor preparation revalidates the pipe,
buffer reservation and transparent-sprite latch. Failure retains the software
cursor. Pre-sleep cancellation also attempts to restore cursor operation.

Host regressions cover firmware register restoration and CURBASE commit
ordering on all three pipes, dropped register writes and repeated restoration.
On the E470, check `GPU: Gen9 hardware cursor latch PASSED` at boot and
`s3: hardware cursor released for firmware` / `s3: hardware cursor resumed`
for each successful wake. A visible pointer alone can be software fallback;
retain the boot log when reporting the result. Test pointer movement, all
resize shapes, dragging, screen edges and screenshot selection before/after
at least three sleeps, plus volume keys, held-key repeat and trackpad input.

Candidate validation passed: kernel build, `make test-gpu` (including
sanitized cursor/composition regressions), and the packaged three-wake QEMU
audio/exFAT/multicore/firmware-status suite. Native Intel cursor restoration
remains pending hardware validation. Image SHA-256:
`6cca59c906fe68074375505c96e816982181db2f906a33540f8c2be1c9ac039e`.

The returned hardware log (`.storage-test/e470-cursor-resume-hardware-bootlog.txt`)
records one complete S3 cycle: hardware cursor latch passed at boot, cursor
was released for firmware, latch passed again after wake and the hardware
cursor resumed. The secondary-CPU compositor, both USB disks, keyboard
repeat initialization, HDA and EC burst rearm also restored. No cursor
fallback appears in this capture. This establishes one successful native
cursor restore; visual checks and repeated-cycle coverage remain pending.

The subsequent capture
(`.storage-test/e470-cursor-resume-hardware-repeat-bootlog.txt`) records three
complete S3 cycles: four cursor latch passes (boot plus each wake), three
firmware handoffs and three hardware-cursor resumes, with no cursor fallback.
Keyboard repeat initialization, secondary-core compositor, USB-root storage,
HDA and EC burst rearm each restored three times. USB enumeration warnings
for ports 6/7/9 also occur before the first sleep; both storage disks restore
after all three wakes. These warnings remain separate USB compatibility
findings, not evidence of a cursor regression. Visual behavior is not encoded
in the log. The three-cycle cursor restore log check now passes.

The owner then confirmed that the cursor looked perfect; the scoped native
cursor acceptance check is complete.

### Hardware video candidate

Build with `make -j4 all`, then `python3 tools/make_e470_video_test.py`.
The latter creates `wyzar-e470-video-resume.img` and an original 120-second
720p H.264 Main-profile I/P clip with AAC in `/home/e470-video-sleep-test.mp4`.
It verifies the packaged clip hash and ext4 consistency. Select the multicore
full-graphics boot entry.

Sleep blocks new decode/presentation calls, waits for active producers and
holds the decoder lock. It retires pending hardware work without consuming
the caller's ticket or copying into user memory. Ready/published jobs,
decode surfaces, reader pins and prediction references remain intact. Wake
rebinds existing PPGTT/GGTT video storage and runs a bounded VCS command/fence
check, then stops the ring again. It never reruns the boot decode/color probes
over a live video's pixels. The original pending result is collected once
without waiting on the fence overwritten by the wake check. Restore failure
disables hardware video and leaves storage pinned for CPU fallback.
If the player exits while sleep owns the decoder lock, its abandoned ticket
is recorded and discarded before unlocking; it cannot block a later stream.

On hardware, verify the boot VCS AVC and I420/NV12 probe PASS messages. Test:

1. Sleep/wake with the player closed, then open the bundled Home clip.
2. Sleep while it plays; verify motion, sound, seeking and fullscreen after wake.
3. Pause, sleep/wake and confirm it stays paused; resume, resize and close/reopen.
4. Confirm cursor, volume keys and held-key repeat still behave normally.

Each wake should log `s3: hardware video engine and frame mappings resumed`.
Close the player normally to save `/home/video-status.txt`, and export that
plus `bootlog.txt`. Increasing `vcs_frames`, nonzero verification masks and
direct-presentation counters distinguish hardware work from software fallback.
Fallback codes and visual/audio behavior still require interpretation.

Host checks cover deferred decode retirement/collection, producer gating,
preserved job states/readers, mapping failures and mapping reuse without new
allocations. `qemu_e470_video_resume_test.py IMAGE` checks active and paused
Video Player continuity from the bundled USB clip; it cannot emulate Intel
video hardware. The existing three-wake audio/exFAT/multicore suite remains
required alongside this new scenario.

Video candidate image SHA-256:
`d7d39827c6ea8ddfbb1709590c988856ce0f0eee50fc97a1fdc6e455ccc59d3e`.
The cursor baseline remains unchanged. The generated clip's SHA-256 is
`87b0912af35b640e3262643eafca190b741e657acb191dd6533ec441a863de30`.

Final candidate validation passed: kernel build, sanitized GPU render/video
and AVC collection regressions (including abandoned tickets), active/paused
Video Player S3 with OS-menu shutdown, and three audio/exFAT/multicore/AML
status wakes. Native Intel decoder and video presentation resume still need
the E470 log, player report and visual/audio confirmation.

The returned native video capture
(`.storage-test/e470-video-resume-hardware-bootlog.txt`) records three complete
wakes, three VCS command tests with result zero, three video mapping/engine
restores and three hardware-cursor restores, with no video restore failure.
Boot AVC 720p/1080p and I420/NV12 probes passed. The supplied final player
report (`.storage-test/e470-video-resume-hardware-status.txt`) covers about
5.1 seconds: 159 VCS frames, verification mask 3, fallback 0, 153 zero-copy
publications, zero readbacks, 156/156 completed RCS jobs, no RCS error, no
late drops/audio starvations and maximum reported A/V lag 3 ms. This supports
native video restore and hardware playback; it is not a full-duration
endurance trace or an independent record of playing/paused state at S3 entry.
Visual/audio confirmation and combined endurance remain outstanding.

The owner confirmed active and paused playback looked and sounded perfect.
The scoped hardware-video acceptance check is complete.

### Endurance log retention

The subsequent endurance capture
(`.storage-test/e470-endurance-hardware-bootlog.txt`) is exactly 65,535 bytes:
the old kernel log filled after three complete wakes and cut off during the
fourth preparation. It cannot establish how many later cycles occurred.
The three retained cycles restored video, cursor, keyboard, compositor,
audio, EC event delivery and USB-root storage; all twelve logged EC failure
flags are zero. The owner reports additional tests ran normally.

`wyzar-e470-endurance.img` uses a 2 MiB log for S3 builds, an explicit
BUFFER FULL marker if it eventually fills, and a per-boot completed-wake
counter after device/event restoration. Driver logic is unchanged. The EC
boolean diagnostic now says healthy/FAILED rather than printing a misleading
"driver failed" label followed by zero. EC event 0x7B is labelled as a CPU
performance-capability notification, following the captured `_Q7B` AML.

Host ASan/UBSan tests exercise log reads past 64 KiB, full-size VFS stat/read,
bounded overflow and stable overflow markers for 64 KiB, 768 KiB and 2 MiB
builds. Use this image for the remaining endurance checklist, recording
actual cycle count and observations alongside the exported log; the longer
log does not replace visual, battery, clock or file-integrity checks.

The endurance image passed its build and three-wake QEMU audio/exFAT/
multicore/firmware-status regression. The linked kernel contains a 2 MiB
`g_klog_buffer`. SHA-256:
`376ba279ab0a6994d03cfbe4d25aaf1da1f6babe8d09a4540bcfd36a826b25a5`.

### Awake power button and battery-worker idle cost

The next native capture (`.storage-test/e470-endurance-issues-bootlog.txt`)
records ten completed wakes with ten cursor/video restores and no sleep
cancellation. The owner reports the awake power button does not initiate
Sleep and the battery service continuously consumes more than 2% CPU.
These are separate from power-button wake, which was already armed.

`wyzar-e470-power-idle.img` installs the legacy ACPI fixed power-button
handler on supported FADTs. The handler only records a pending request; the
worker routes it to the normal desktop Sleep action after releasing EC
ownership. Unsupported/unavailable Sleep is logged and ignored. Wake clears
the fixed power-button status before restoring its enable bit, preventing
the wake press from being replayed as a new Sleep request. The QEMU wake
suite's `--power-button` option requests its first sleep via `system_powerdown`
instead of the start menu and verifies continued activity after waking.

The same image reduces full SCI scans and idle HKEY AML reads (see BATTERY)
and adds whole-worker CPU counters. Recheck Task Manager at idle and export
`/run/battery.txt` after at least 15 seconds, and again after ten more seconds
if idle CPU remains high. Further battery-sample/EC/event profiling may be
needed; the observed native 2% has not yet been measured with this candidate.

USB keyboard S3 wake is not configured. The current backend masks runtime
GPEs and halts xHCI; it does not arm keyboard remote wake, the upstream wake
path or the ACPI wake resource/GPE. A USB key not waking this build is an
unsupported feature, not evidence that the resume restore failed. Keep using
the power button for wake during this phase.

The supplied player report (`.storage-test/e470-endurance-issues-video-status.txt`)
is for a different 720p file: zero VCS frames but 2475 completed RCS jobs and
zero RCS errors. It used software decoding with GPU presentation. The report
does not establish why hardware decode was not selected or distinguish its
roughly 2.8-second maximum publication gap from intentional S3 downtime.

The power/idle candidate passed its build, sanitized battery/poll policy
tests and three QEMU audio/exFAT/multicore/AML-status wakes with the first
sleep requested by the ACPI power-button event. Native button behavior and
idle CPU remain pending. Image SHA-256:
`ff0e67a8a533c9826a59364797757de1b12d1b83de6350c12069d1fac69ebb17`.

### Missing Kingston after power-button wake

The next capture (`.storage-test/e470-power-idle-hardware-bootlog.txt`) shows
the awake power button successfully requested Sleep. Kingston had mounted
before sleep, failed its initial 8-byte descriptor read after wake, and failed
the one existing automatic retry. The USB system disk, hardware video/cursor
and compositor restored. Kingston returned after unplug/replug and mounted
as `/mnt/Kingston`. The owner clarified the missing drive was after wake,
not a fresh boot. This is a real USB resume failure rather than an EC-driver
failure or a false log label.

`wyzar-e470-usb-retry.img` permits up to three retries of that known connected
root device, after 500, 1500 and 3000 ms within the existing five-second
settle window. It does not reset the entire controller or unrelated ports.
Different live devices, hubs and disconnected ports remain excluded, and
the existing sector/partition identity checks still gate adoption into open
filesystem handles. Retry port/attempt numbers are logged. Hardware recovery
on Kingston still requires validation; extra retries do not prove the
underlying descriptor-read failure has been eliminated.

Host tests exercise the real extracted wake-settle routine with a drive
that becomes ready only on its second retry, exhausted retries, a different
device and physical disconnection, while asserting the working system-drive
port is never reset. Independent policy tests cover deadlines and per-device
budgets. These run with the existing USB hub/root/storage regressions.

The idle firmware events are not evidence of keyboard presses: `_Q7B` is a
CPU performance notification, `_Q88` notifies the discrete GPU, and `_Q26` /
`_Q27` handle AC-connected/disconnected transitions in the captured DSDT.
The generic diagnostic prefix is now EC rather than Hotkeys. AC methods
include a firmware-requested 500 ms sleep, which is not itself proof of a
500 ms CPU stall. The owner observed a brief 60-to-53 FPS dip when unplugging
a cable; cable identity and its cause remain unconfirmed. The candidate
records event CPU/elapsed maxima in `/run/battery.txt` and logs events using
at least 5 ms of scheduled CPU time, to help investigate without bypassing
the firmware methods.

The USB retry candidate passed the kernel build, sanitized USB regression
suite (including extracted wake recovery) and three QEMU power-button/menu
wakes with audio, exFAT writes, keyboard setup and four online CPUs.
SHA-256: `3e87520e6cb3df411a47e7f9dd3c76520415eb693a924f3ed61690aa7caccd85`.

The returned native captures (`.storage-test/e470-usb-retry-hardware-boot.log`
and `e470-usb-retry-hardware-battery.txt`) show four completed wakes, four
Kingston and system-disk restores, four video/cursor restores, no missing
disk or connection-change records, no retries and no EC failures. The owner
suggests the earlier drive issue may have involved jostling the connector.
This clean capture supports continuing testing, but neither proves that
physical explanation nor exercises the newly added retry path on hardware.

At sample tick 200092 ms the worker reports 1695103 us of scheduled CPU
across 8908 iterations: an uptime-normalized average of about 0.85% of one
CPU, not a steady-idle window measurement. A battery sample itself used
13583 us over 41 ms elapsed. AC was connected at 99%, rate zero and EC healthy.
Firmware event timings include roughly 51--55 ms CPU-accounted AC-disconnect
handlers and a maximum 75.474 ms CPU-accounted 0x7B event. Such bursts are
consistent with a brief FPS dip, but the log lacks synchronized frame timing
to establish causality. The event elapsed metric currently uses PIT ticks,
so zero elapsed there must not be interpreted as instantaneous execution
when those ticks cannot advance (for example while interrupts are blocked).
Remaining endurance/long-sleep checks should use the current candidate.

Native apps default to `USER_OPT=-O2`, independently of kernel `OPT=-O0`.
Their drawing runs in userspace; unoptimized app builds can leave the initial
window frame visible noticeably before its contents are ready. The userspace
configuration stamp rebuilds app objects when compiler/flag settings change.
Use `USER_OPT=-O0` explicitly for app debugging.

For startup measurements, run `python3 tests/qemu_app_startup_test.py` after
`make iso`. It reports load, scheduler-to-window and window-to-first-paint
intervals for Notepad, Task Manager, Image Viewer and Explorer in a diskless
guest. These are QEMU measurements, not physical-GPU presentation timings.
An isolated comparison at 1280x800 reduced window-to-paint from 51/144/63/426 ms
to 20/28/33/44 ms respectively with optimized apps and the same debug kernel.
Host rendering/behavior suites also pass with `-O2` plus ASan/UBSan.
Timings vary with host load. The many-terminal idle-CPU check in
`qemu_terminal_test.py` keeps its original five-percentage-point limit. The
compositor now batches consecutive equal-bounds shadows using exact repeated
per-channel blending, skips covered client/title work on CPU fallback as well
as direct scanout, and avoids rebuilding unchanged visibility regions or
scanning covered window bodies per background row. The original 10–12% versus
33–36% one/fifteen-terminal workload measured 10% versus 10% after this fix.
The workload includes exposed Rainbow animation; terminal shells are blocked.
These are QEMU measurements; physical-hardware CPU remains to be checked.
`make test-window-shadow` compares 1/2/3/7/15/32 combined shadows against the
original repeated pixel operations, including clipping, padding, cover masks,
known background rows and opaque/translucent bodies between shadows. The GPU
integration suite checks coincident-window shadow pixels, tiny repairs and
restored geometry as well as ordinary alpha/source/presentation recovery.

For journal initialization on reused media, run
`python3 tests/journal_reformat_test.py`. It creates an older journaled
filesystem, reformats the same blocks, provisions new files without journaling
as automatic expansion does, and repeatedly interrupts otherwise idle mounts.
Fresh processes must recover the new marker and document unchanged. Independent
`e2fsck -fn` checks validate the final metadata. Fixtures are disposable files.

## Boot memory

### Active playback and application closure

`python3 tests/qemu_playback_memory_test.py` plays an original 720p clip with
audio and closes while frames are still playing, repeating four times by
default. It records PMM/live/free heap and new live metadata blocks, checks
audio/retirement ownership and rejects cumulative PMM growth above 1 MiB after
warmup. `--observe` records a baseline; `--cycles N` sets repetitions. Fixtures
and the USB clone are private. Evidence: `playback-memory-current.json`.

`python3 tests/qemu_app_lifecycle_test.py --cycles 2` loads images/text/ZIPs,
captures, plays music/video and opens the remaining bundled apps/console host.
It closes each and compares another full cycle against warmed shared resources,
checking no retired windows/surfaces or audio owners remain. It uses the helper
in `qemu_memory_probe.py` for consistent paused snapshots; no physical USB is
written. Prepare the original playback clip with the playback test first.
CPU-only QEMU cannot establish Intel decode/presentation retirement. GPU host
tests simulate repeated playback close/reopen, incomplete engines, held readers,
producer restart during collection, unmap failures and boot-pinned resources.
Physical allocator tests also reproduce the native small-window/full-display
resize pattern 128 times without consuming new bump RAM, verify coalescing on
both sides, preserve holes and account for short tails across region changes.

For exact ownership use `--physical` on the app lifecycle test. A temporary
shared RAM backend lets it compare free-page inventories and check that newly
retained pages after warmup belong only to the live launcher Terminal. Terminal
scrollback growth is recorded separately from app closure. In the final two
cycles, the 256 KiB residual matches that Terminal's 64 -> 320 KiB heap, with
zero newly retained pages outside its address space. Normal mode keeps the
lighter RAM-budget check. `qemu_physical_lifetime_probe.py` also checks direct
editor open/save/close; `--document-launch` uses the launcher fixture prepared
by the mixed-app test. Both three-cycle runs return identical physical free
sets after every close and after idle.

### Capture closure and selection cursor

`python3 tests/qemu_screenshot_memory_test.py` cold boots a private 1080p USB
clone, uses Win+Shift+S, accepts a region, maximizes/restores and closes Screenshot
three times. It checks enlarged preview pixels against the frozen source and
the rendered app canvas, including pixels beyond the former 720x400 cap.
It checks capture pages/owners and retired window queues, live heap and PMM
close-time budgets, and writes `.storage-test/screenshot-memory-current.json`.
`--observe` records accounting without enforcing the RAM budgets for baseline
comparisons. Physical-page tests include repeated same-size contiguous reuse;
desktop-service tests verify exact span returns and failed-DMA pin retention.
`make test-gpu-render` also checks upload page ownership across repeated growth/
retirement cycles, incomplete retirement, allocation/unmap failure and partial
mapping failure with both spans retained. QEMU does not exercise Intel DMA.

`make test-app-memory` guards loader-backed data+BSS for all bundled apps and
the console, plus ABI 25/26 declarations. `tests/qemu_apps_memory_test.py` boots a
private 1080p USB clone, checks empty image/capture/list heaps and bounded
Notepad layout, and measures two launch/close cycles across six desktop apps.
Evidence goes to `.storage-test/apps-memory-current.json`. See
[Application memory](APP_MEMORY.md) for the migration/audit and retained budgets.

`make test-heap-regions test-physical-pages` covers boot heap page detachment,
live neighbors and split headers, exact PMM accounting, contiguous reuse,
zeroing, separated extents and concurrent ownership. `make test-gpu-render`
checks lazy video queue allocation, closure during allocation and 600 frames
without new buffer allocations, alongside shader/queue lifetime regressions.
`make test-gpu` retains VCS timeout and compositor recovery coverage.

After `make iso`, `python3 tests/qemu_boot_memory_test.py` cold boots a private
1920x1080 USB clone, checks recovery retirement and trimmed free heap capacity,
and writes `.storage-test/boot-memory-current.json`. This CPU-only measurement
does not exercise Intel video allocation, GGTT mapping or physical frame pacing.
Use the normal Settings/Screenshot integration test to exercise large app
allocations after trimming. On the E470, check all original VCS/RCS boot PASS
messages, first playback, resize/fullscreen, repeated playback, seek and GPU
fallback before concluding hardware stability.

Video Player uses ABI 25 explicit private allocations instead of launch-time
maximum workspace BSS. `make test-video` checks lazy runtime growth, allocation
limits, realloc contents, fixed Doom-runtime compatibility and the launch BSS
budget, plus the existing decode/pixel/AAC/seek/fallback/scheduling suite.
`make test-heap-regions test-user-memory test-wiz` covers user arena bounds,
collision rejection, private ownership teardown and package compatibility.
`python3 tests/qemu_video_memory_test.py` measures cold 1080p empty launches
and closes on a private USB clone, verifies no playback allocations were made,
and checks physical pages return on exit without repeated growth. It writes
`.storage-test/video-memory-current.json`. Native playback/resize/fullscreen
remain covered by `python3 tests/qemu_video_ui_test.py`.

## Doom

For Doom, `make test-doom` runs sanitizer runtime/input, effects/slow-I/O and
MUS/MIDI music tests. If `.storage-test/freedoom1.wad` exists, every music lump
is parsed and rendered with its real GENMIDI bank. Music tests cover tempo,
running status, looping, pause/resume, mute and malformed/truncated tracks.
A timed synthesis/frame-stall test verifies adaptive music buffering against
a fixed-queue control that underruns under the same timings.
The sampled GM suite checks all 128 melodic presets plus drums, guitar/drum
PCM, pan/pause/mute, native math against libm and the actual 24 MiB allocator
with a simulated 8 MiB engine allocation. OPL regressions use known DMX pitch,
percussion and volume values. QEMU must load the bundled sampled bank.
The emulator suite asserts that both title and level music produce notes and
nonzero synthesized PCM while gameplay effects remain active, and
`python3 tests/qemu_doom_test.py /path/to/freedoom1.wad` exercises the actual port
in a private diskless guest. See [Doom](DOOM.md) for data, controls and scope.

### Doom cold startup

After `make iso` with an installed IWAD, run
`python3 tests/qemu_doom_startup_test.py --label current`. It boots a disposable
copy of the USB image and records executable load, scheduling, engine/first
paint and WAD I/O counters in `.storage-test/doom-startup-current.json`.
Default GPU launch tracing must be enabled. These are emulator timings.
The WAD host regression in `make test-doom` counts one disk read for 1000
nearby lump requests and checks eviction, bounds, short/error reads and
separate WADs. Runtime tests also exercise in-cache seeks across read boundaries.
IWAD discovery tests cover mixed-case names and local/original-game precedence.
Run `python3 tests/qemu_doom_test.py .storage-test/freedoom1.wad --local-iwad`
to install a private `/home/doom/Doom.WAD` and assert it wins over bundled data
before exercising normal gameplay/audio/save/load.

### Shared OS audio

`make test-audio` includes the real mixer core with signed summing/saturation,
independent gain/mute/pause, partial played credit, starvation, queue wrap and
backpressure, stream slot reuse and the eight-stream limit. Run
`python3 tests/qemu_shared_audio_test.py .storage-test/freedoom1.wad` for real
Doom + Music Player on one HDA device, with independent controls/counters and
stop/reopen/close cleanup. Its MP3 and WAV are generated test fixtures.
`python3 tests/qemu_music_player_test.py` retains GUI seek/EOF/idle coverage;
`python3 tests/qemu_mp3_test.py` checks console playback and resampling to the
shared 48 kHz format. QEMU does not establish physical laptop routing/mixing.

### Doom relative pointer capture

The full `qemu_doom_test.py` run clicks to capture during play, sends 1,920 raw
horizontal counts, verifies turning with a stationary desktop pointer, and
checks Escape release, recapture and desktop-menu release before close/relaunch.
`WIN_INPUT` clock queries must not consume relative motion. Retest on ThinkPad
with both windowed and maximized play, release, focus changes and closing.

### MP4 video

`make test-video` uses a host FFmpeg encoder (`VIDEO_FFMPEG=/path/to/ffmpeg`)
to generate original 480p/720p High-profile H.264 B-frame clips with AAC and a
video-only clip. ASan/UBSan cover the decoder adapter and callback boundary;
decoded YUV pixels must exactly match the reference decoder. It also checks
nonzero AAC output, ordered timestamps, seeking and invalid/unsupported input.
The vendored decoder objects are the normal optimized build in this host test.

`python3 tests/qemu_video_test.py` runs the actual freestanding player with
recorded HDA output, verifying displayed frames follow the audio clock, pause,
keyboard/timeline seeking, app mute, EOF/replay and close/idle cleanup. Run QEMU
suites sequentially: their common harness uses one fixed QMP port. Hardware
throughput, 480p/720p smoothness and lip synchronization need physical testing.
Use `--clip 720` or `--clip silent` for the other native cases, and
`--clip 720 --shared` to verify Video Player and Music Player together, including
continued music output after the video app closes.
Use `--clip 72060` for sustained 720p60. The test reports audio starvation,
decode/conversion/render costs, cache counters and maximum publication gaps.
The video harness defaults to two CPUs so the compositor has its own CPU, as
on the ThinkPad; `--cpus 1` retains a single-CPU stress run. Single-CPU TCG can
fall behind 720p60 and does not establish physical decoder throughput.
`make test-video` also runs the actual player loop against a deterministic DMA
clock with repeated 100 ms video stalls and checks overlapping demux cursors,
partial/cross-block reads, EOF/seek bounds and the 16 KiB kernel read limit.
Future queued pictures must never be replaced to reach the next sound packet.

### Concurrent desktop launches

Run `python3 tests/qemu_doom_loading_test.py` after `make iso`. It copies the
USB image, pads the private Doom ELF to 31 MiB, and throttles USB to 2 MiB/s.
Actual Start-menu Doom launch plus Ctrl+Shift+Esc and Ctrl+Alt+T must paint Task
Manager and Terminal before Doom's executable finishes loading. Timestamps
are recorded in `.storage-test/doom-loading-concurrency.json`. No physical
drive is written. `make test-syscall-stack` retains the kernel stack budget check.

## Music Player

```sh
make test-music-player test-explorer test-audio test-wiz
make iso PERSIST_DISK=.storage-test/music-player-seed.img ROOT_MIB=64
python3 tests/qemu_music_player_test.py
python3 tests/qemu_mp3_test.py
```

The player host test runs the real decoder/resampler and native renderer under
ASan/UBSan, checking partial PCM writes, backpressure, pause, finish, errors and
cleanup, including 8 kHz conversion. Explorer tests check MP3 associations and
Open with. The diskless QEMU GUI test checks actual DMA progress, pause longer
than the service deadline with an idle audio worker, modal picker input,
resume, stop/replay and close cleanup. Its screenshot is
`.storage-test/music-player-paused.png`. The console suite separately verifies
captured PCM and existing playback behavior. QEMU cannot prove physical sound.

ABI 13 coverage also drags the app slider, verifies owner gain/mute reaches the
codec, and asserts that the system mixer value/revision stays unchanged. Host
tests cover drag clamping, release outside the client, and app/master gain
combination. `python3 tests/qemu_volume_popup_test.py` checks the system tray and
popup with the smaller speaker artwork and its unchanged click targets.

## Image Viewer and retained Start icons

```sh
make test-image-viewer test-explorer test-user-memory test-user-entry
python3 tests/run_image_tests.py
make iso PERSIST_DISK=.storage-test/viewer-seed.img ROOT_MIB=64
python3 tests/qemu_image_viewer_test.py
```

For interrupt/syscall register preservation, also run:

```sh
python3 tests/qemu_simd_test.py
```

The native probe keeps distinct patterns in XMM0-15, nondefault MXCSR and live
x87 values across blocking syscalls and timer-driven preemption. It reproduced
failures on both paths before entry stubs saved/restored the extended state.
`test-user-entry` checks the loader's initial stack pointer and jumps onto a
test stack to execute the aligned SIMD store that faulted during Image Viewer
startup when the function-entry return-address slot was missing.
The viewer guest suite also checks solid bands in its plus button and the
shared file-picker text field after repeated repaints, avoiding text/corner
pixels that legitimately differ from the background.
It checks visible Up/Refresh icons in both Explorer and the native picker,
then clicks Refresh and Up to confirm they keep/reload the listing and navigate
to its parent. The host picker test starts from zeroed instance storage to
reproduce native startup without global C++ constructors.

Host sanitizer tests cover PNG/JPEG loads, failed-load preservation, zoom/pan,
partial reads, arena reuse, Explorer image associations and reference-counted
menu icon lifetimes without reads or pixel copies on visibility changes.
The QEMU test boots a disposable copy of the seed and exercises Explorer image
launch, PNG/JPEG display, actual size, invalid-image handling, file dialogs,
maximize/resize, rapid Start reopening and three repeated open/close cycles
that must return physical RAM to within 256 KiB of the warmed baseline. The
ownership-walk sanitizer test checks that borrowed window pages and shared
kernel mappings survive while private tables and loader-owned pages are freed
exactly once. Captures stay in `.storage-test/`.

Run QEMU suites sequentially: the shared harness uses fixed QMP/debug ports.
Keep physical-device tests separate from emulator results. Fixture scripts can
create large private images under `.storage-test`; retain host staging space and
do not use a live/personal system image as a disposable fixture.

## Boot, images and recovery lifetimes

```sh
make iso
python3 tests/run_image_tests.py
python3 tests/run_wiz_tests.py        # or: make test-wiz (.wiz format, desktop, shell, app library)
python3 tests/qemu_boot_framebuffer_test.py
python3 tools/make_usb_image.py --output .storage-test/image-runtime.img --debug
python3 tests/qemu_image_test.py .storage-test/image-runtime.img
```

For an existing `image-runtime.img`, use `--update-boot --debug` rather than
creating it again. The host suite covers PNG variants/Adam7/JPEG, alpha/resize/
clipping, malformed input, allocation failures, manifests/themes, lazy resource
I/O, cache replacement/eviction and safe recovery-tree/module-page reclamation.
QEMU covers default-VGA ISO boot, USB boot, RAM recovery, live icon/manifest
replacement, menu/window resource lifetimes and failed-disk-shell fallback.

To verify the explicit CPU-only configuration with a disposable disk:

```sh
make iso GPU=0 PERSIST_DISK=.storage-test/cpu-only.img ROOT_MIB=64
python3 tests/qemu_boot_framebuffer_test.py --image .storage-test/cpu-only.img
python3 tests/qemu_gpu_window_test.py
make iso
```

The boot suite checks that GPU hooks remain absent in ISO, USB and RAM recovery
boots. The window suite exercises animation, alpha, resizing and Start close.
The final build refreshes the standard image while preserving its saved files.

## Native File Explorer

For the reported external-drive Replace stack overflow, run
`make test-syscall-stack`, then build a disposable seed with
`make iso PERSIST_DISK=.storage-test/explorer-hardening-seed.img ROOT_MIB=64`.
Run `python3 tests/qemu_explorer_safety_test.py --replace-only --exfat` and then
`python3 tests/qemu_explorer_safety_test.py --replace-only`. Each case verifies
the GUI conflict/Replace flow, 32 staged replacements, resulting file bytes and
the live Explorer kernel-stack guard on its respective filesystem. The compiler
test limits the shared dispatcher and publication-handler frames to 1,024 bytes
under the actual Makefile flags; it does not increase the task's 16 KiB stack.

External filesystem regression tests include FAT32 and exFAT copies, a sparse
exFAT fixture larger than 4 GiB, RTC timestamp packing, abandoned-stage cleanup,
MBR/unpartitioned discovery, busy-drive checks and failed/successful eject.
Replacement tests inject failures at each sector-write boundary and verify a
complete old or complete new document after remount. Explorer tests cover drive
arrival/removal, preserving selection, editing deferral and icon hover feedback.
Formatting is enabled only in the host fixture library.

```sh
make test-fat32 test-exfat test-explorer
python3 tests/run_usb_hub_tests.py
```

```sh
make test-explorer
make test-notepad
make test-console
make iso PERSIST_DISK=.storage-test/explorer-seed.img ROOT_MIB=64
python3 tests/qemu_explorer_test.py
```

Host tests cover the actual userspace file operations and input handling with
ASan/UBSan. The QEMU test uses real pointer/keyboard events, validates `TRYWAIT`,
Start launch, browsing, package launching, file dialogs and persistence, then
checks the resulting ext4 filesystem. See [Explorer](EXPLORER.md) for limits.
The Notepad host suite also covers menu input, browser navigation and filtering,
new-name saves, cancellation, overwrite prompts and failed reads/saves. Its
captures include the File menu and separate Open/Save As browser windows. The
Explorer QEMU suite opens these menus/browser windows and closes them without
changing the fixture document.

## CPU usage and terminal wakeups

```sh
make test-task-manager
make iso PERSIST_DISK=.storage-test/root.img ROOT_MIB=64
python3 tests/qemu_task_manager_test.py
python3 tests/qemu_task_manager_test.py --ps2
clang++ -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/tty_idle_test.cpp -o .storage-test/tty-idle-test
.storage-test/tty-idle-test
python3 tests/qemu_cpu_idle_test.py
python3 tests/qemu_kernel_cpu_test.py
make test-resize test-text-input
python3 tests/qemu_pointer_perf_test.py
python3 tests/qemu_caret_pointer_test.py
```

Task Manager's host test covers PID matching across reordered snapshots, new
and exited processes, CPU sorting, idle samples, failed reads, truncation and
native rendering, group collapse/scroll behavior, CPU-history timestamps and
ring-buffer wrap. Its PPM preview is `.storage-test/task-manager.ppm`. The real
QEMU syscall probe checks kernel/background/foreground/GUI classification,
optional metadata compatibility, invalid buffers/capacities and timestamps.
The UI test saves `.storage-test/task-manager-programs.png` and exercises the
collapsible section headers. The same test checks Ctrl+Shift+Esc launch, focus,
minimized-window restoration, held-key duplicate suppression, modifier release,
and absence of shortcut input in the shell.
`--ps2` uses the PS/2 keyboard instead of USB HID. The icon is a bundled,
transparent CPU-monitor silhouette matching Explorer and Notepad; regenerate
only its seven sizes with `tools/create_default_icons.py --only task_manager`.
Process categories come from task metadata; the shared shell appears under
Background processes. CPU percentages are for the
single scheduled core, and the graph retains up to 60 seconds of valid samples.

The idle host test covers idle intervals interrupted by scheduled work, per-task
cycle accounting across context switches and halts, sample
initialization and raw/canonical/launch/cancellation wakeups. QEMU verifies that
an untouched prompt blocks, Counter returns to the same sleeping prompt, real
input wakes the shell, Start launches a private console without waking the shared
prompt, and a busy loop reports busy CPU time. The HUD
includes desktop/driver work; an idle prompt does not imply a zero-percent OS.

The kernel profiling test clicks Task Manager's Kernel details button, compares
the exclusive category sum to PID 0's actual CPU-cycle counter, verifies interrupt
and scheduler activity, then returns to Processes and verifies the profiling
lease expires. It saves `.storage-test/kernel-cpu-details.png`. This checks the
measurement path in QEMU; identifying a physical laptop's idle overhead requires
that laptop's breakdown. CPU rates from the emulator are not hardware benchmarks.

The pointer test closes the animated fixtures through real controls, then
measures scene compositions and compositor CPU during idle, pointer movement,
ghost dragging and ghost resizing. Pointer-only updates must use the overlay
path; HUD/caret scene damage remains bounded. It also checks that an inactive
terminal generates no caret transitions and drag/resize geometry commits only
on release. `--baseline` records the same measurements without those assertions.
Overlay host tests compare the optimized renderer to a pixel reference and
check that unchanged overlays produce no writes unless scene damage requires
reapplying them. The CPU kernel remains at its configured optimization level;
only the isolated overlay pixel renderer has its own optimized build rule.

The caret/pointer regression places the shell caret's damage rows over a window
title behind the terminal, moves the pointer horizontally through those rows,
and compares the completed saved scene with the terminal surface across multiple
blinks. This catches background pixels left by an inclusive/exclusive bottom-row
mismatch. The captured result is `.storage-test/caret-pointer-passed.png`.

### CPU and desktop regression map (2026-11-16)

- **Explorer header:** `user/explorer.cpp` gives the Name/Type/Size strip its own
  color and borders so it no longer merges visually into the sidebar.
- **Task Manager:** `scheduler.h` accounts scheduled cycles per task and closes
  halt intervals at interrupt entry. CPU percentages describe Core 0. ABI 10 adds
  optional process categories/timestamps without changing older snapshot layouts.
  Kernel details profiles PID 0 only, adds measurement overhead, and expires two
  seconds after its last read. The laptop's reported idle usage was not explained
  by root-port polling; do not treat emulator percentages as hardware targets.
- **Pointer/ghost performance:** empty scene damage now takes the overlay path.
  `overlay_renderer.cpp` has a local optimized build rule; kernel `OPT=-O0` stays
  unchanged. Cached cursor pixels and whole-pixel thin-span stores reduce work.
  Unchanged overlays can skip writes, but scene blits must force their reapplication
  to avoid missing cursor/outline pixels. Check `qemu_pointer_perf_test.py` and
  `window_overlay_test.cpp` if trails, corners or CPU costs regress.
- **Screenshot selection tearing:** ABI 26 publishes complete rectangle metadata
  instead of modifying the visible capture in multiple repair steps. Sanitized
  overlay tests validate every transition write, hint clipping, 4K perimeter-only
  work and ink-only drawing on a hidden GPU scene with a poisoned retained master.
  `qemu_desktop_capture_test.py` checks all non-cursor pixels while reversing,
  shrinking, crossing the instruction panel and expanding the rectangle. Physical
  Intel vblank behavior still requires laptop testing.
- **Shell caret and thin-line artifact:** inactive/covered carets stop blinking.
  The line exposing a background window came from dropping the last window-copy
  row of a tiny caret repaint. `wm.h` now converts inclusive damage maxima to
  exclusive copy ends; `framebufferstuff.h` converts terminal bounds in the other
  direction, and aligned presentation includes the final pixel. Preserve these
  conversions together. `qemu_caret_pointer_test.py` reproduced the defect before
  the fix and checks completed scene rows across multiple blinks afterward.
- **USB cadence:** root-port scans were restored to the original 8 ms input loop
  (about 125 Hz); the temporary 100 ms root-port throttle was removed.

For rainbow animation visibility and repaint cost:

```sh
clang++ -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined tests/visibility_test.cpp -o .storage-test/visibility-test
.storage-test/visibility-test
python3 tools/make_usb_image.py --output .storage-test/rainbow-base.img --debug
python3 tests/qemu_rainbow_test.py
```

Refresh an existing fixture with `--update-boot --debug`. Host checks compare
exposed coverage with a pixel mask, including clipping and bounded-region
overflow. QEMU drags actual windows, verifies fully covered animation stops and
resumes on exposure, and records CPU/frame costs and screenshots. Timings depend
on the host; this does not measure physical GPU performance.

## Experimental GPU composition

Rainbow batching host coverage checks exposed-region bounds and preservation
of opaque GPU occlusion. The QEMU suite creates a smaller opaque window inside
Rainbow and requires a shared blit scene across exposed strips. It also places
alpha over Rainbow across the HUD and requires one RCS scene per active frame
(allowing an independent periodic HUD refresh), unchanged HUD pixels and one
presentation. The general damage-list tests still preserve L-shaped regions;
only GPU Rainbow's scene request is coalesced. CPU mode is unchanged.

`make test-scheduler-deadline` checks prompt compositor timed wakes, untouched
manual/event waits and ordinary task deadlines, dead tasks, and preservation
of ten-ms quanta under serial one-ms compositor sleeps. GPU integration and
timeout recovery must still pass. After a production build, run
`python3 tests/qemu_cpu_idle_test.py` to check blocked input, foreground busy
work, cancellation, CPU accounting and private desktop launch after the timing
change. On hardware compare the new GPU perf loop/submission timings with the
previous ~30 loops/s opaque and slowest ~15 loops/s alpha observations.
The idle suite derives the current private-console foreground pointer as well
as Task layout. `python3 tests/qemu_simd_test.py` checks XMM0-15, MXCSR and x87
across syscalls/timer preemption; its probe reports the computed result in a
temporary window, independent of the terminal frontend's private text buffer.

The render host suite checks immutable staging reuse, publication-slot address
reuse with a new revision, epoch invalidation, and fresh uploads for mutable
buffers. The QEMU RCS backend samples staged bytes and checks that repeated
foreground repaint reuses one upload, then reads fresh pixels when the same
slot publishes a new revision. These tests do not measure Intel performance.
For the reported overlap regression, compare manually fullsized Rainbow alone,
under the small opaque GPU test, under the enlarged opaque test, and with A.
Hold each for at least five seconds and save Boot Log. `GPU perf:` records
separate uploaded KiB/reuse and elapsed scene/present/BCS/RCS/source/handoff
phases. Phase times include sleeping/preemption and are not CPU percentages.
Each sample now has three adjacent records with the same `window=...ms`:

- `GPU perf:` retains the scene/present/BCS/RCS/source/handoff totals and adds
  `cpuAlpha` (CPU alpha draws), `alphaKiPx` (destination pixels divided by 1024)
  and `alphaMs` (elapsed CPU blend time). Production alpha remains on SIMD
  at all supported sizes; opaque scaling may still submit RCS work.
- `GPU present:` counts presentation attempts and separates elapsed `copy`
  (full-frame master-to-hidden-scanout BCS copy including its fence), `overlay`
  (cursor/drag-outline CPU drawing plus its store fence), and `flip` (arming
  the surface through observing its LIVE/frame-counter latch).
- `GPU sleep:` reports `bcs=N/ms/slow2/slow10`, likewise `rcs` and `flip`.
  `N` is the number of existing one-ms sleep calls, `ms` is their combined
  elapsed return time, and `slow2`/`slow10` count returns taking at least 2/10 ms.
  Divide `ms` by `N` for average sleep return time. Zero calls means that path
  did not sleep. These exclude the compositor's normal frame-cadence sleep.

All durations are totals for that sample, include preemption, and are not CPU
utilization. Copy time includes BCS wait/sleep; flip time includes flip sleep.
Those nested totals must not be added together. No MMIO reads, GPU commands,
cache handoffs, timeouts or sleep policy were added or removed for measurement.
The limit is 32 samples per boot.

`make test-gpu-perf` checks sleep threshold boundaries and sample subtraction.
Periodic GPU summaries and launch/menu reports require `GPU_WORKLOAD=1` or
`GPU_FRAME_DIAGNOSTICS=1`. Normal builds still report GPU startup checks and errors.
Use the measurement flags in [BUILD_CONFIGS](../BUILD_CONFIGS.txt) to
reproduce the Kaby Lake measurements on the standard `wyzar-usb.img`. The
default rendering path checks multi-band alpha readback before enabling desktop
RCS. Use `GPU_RCS_ALPHA=0` for a SIMD translucency comparison.
Leave Rainbow fullscreen for five seconds, then
keep a medium transparent window stationary above it for at least six seconds.
Each stable layout gets two consecutive two-second samples.
Match the layout IDs in the two `GPU Rainbow:` lines with the preceding
presentation samples. Each trace follows the frame with the longest flip
interval. Stage timestamps are microseconds since Rainbow updated. The RCS
span runs from the first alpha submit to the last observed retirement and
can include other work between draws. A dash indicates an unobserved stage.
`GPU window:` lines describe the same slowest frame as the preceding
`GPU Rainbow:` line. Window IDs and titles identify stack-order visits.
`startUs` and `endUs` are offsets from Rainbow's update. Shadow, chrome,
GPU planning/submission, and remaining client drawing have exclusive elapsed
times. `bcsUs` and `rcsUs` are nested driver times, including sleeps.
Repeated visits to a window are accumulated in `passes`. Gaps between window
visits and the final arm timestamp belong to other compositor work.
Shadow drawing subtracts higher opaque windows and opaque title bars before
blending exposed strips with SSE2. Compare `shadowUs` with identical window
sizes and positions, including shadows visible through translucent clients.
Experimental builds emit up to 32 `GPU launch:` records. Times start when
`launch_program` begins classification/loading, excluding launcher queue delay.
The records show task readiness, first owned window creation, first surface
damage/publication, and the first confirmed GPU flip following a compositor
snapshot of that painted window. Occlusion may hide the window on that flip.
The first startup second records direct/copy counts and the longest flip gap
independently of layout sampling resets. Slow startups log after their first
flip or after five seconds, with missing milestones shown as dashes.
The default GPU build enables direct scanout after
`GPU: direct scanout BCS/RCS readback PASSED`. Every window and desktop layer
uses the same presentation path, including Start, clipboard, and taskbar popups.
Each scanout accumulates scene damage until its next use. Only the hidden
buffer's pending regions and previous cursor/outline pixels are recomposed.
The pending list clears after a confirmed flip. Both buffers are seeded once
from the retained scene. Returning from direct rendering to CPU or copy
presentation requires a complete retained repaint.
`GPU frame:` records direct flips, repair rectangles/pixels, and seed-copy
bytes independently of Rainbow. Menu, clipboard, taskbar-popup and focus
changes restart bounded sampling. Test app animation with Rainbow closed,
Task Manager updates, Explorer hover, menus, resizing, moving, minimizing,
restoring and closing windows, and cursor movement over previously damaged
regions. Check for stale pixels after alternating buffers.
Explorer publishes immutable completed frames for full repaints, hover
updates, text fields and caret changes. Failed publications retry through
the normal repaint loop.
Start retains its rendered pixels in a reusable WB scratch surface. Hover,
geometry, font scale and resource-epoch changes rebuild the cached image.
Its opaque panel also occludes wallpaper, window shadows and ordered GPU
client draws beneath it.
`GPU frame:` includes elapsed `menuMs`, `menuRenders` and `menuReuses`.
Compare stable menu-open samples with hover samples and check icon/text
updates after a resource refresh. The scratch allocation is capped at 64 MiB
and falls back to direct menu rendering if unavailable.
The experimental build traces the first eight Start openings independently
of the two-second samples. After one second, `GPU menu-open:` reports resource
request/build/commit, cache construction and first presentation offsets from
menu activation. Negative offsets mean a resource build began before opening.
Missing milestones are dashes.
The cache timestamps span the first and last observed builds, while
`buildUs` accumulates their durations. A BCS wait that began before opening
can have a negative `maxBcsStartUs`.
`GPU menu-cost:` reports allocation/build time, resource-worker scheduled CPU
time, the longest BCS wait's wall/CPU/sleep times,
and the longest presentation gap. Sleep time includes wakeup scheduling delay.
These counters measure observed completion and scheduled time, not hardware
execution duration. Test first open, quick reopen, then reopen after six seconds.
The menu scratch buffer and visible-row menu icons are prepared during boot.
Background resource refresh offers scheduling checkpoints at file/directory
operations and icon decode/resize boundaries. After roughly 0.5 ms of elapsed
work it sleeps for one tick, letting the compositor run. An individual I/O or
decode operation can exceed that interval. The current immutable catalog stays
available until the refreshed catalog can be published between readers.
Eligibility failures appear as `GPU direct:` lines.
Retained scenes can refresh exposed Rainbow pixels on the retained hidden
scanout with one BCS plan. Foreground clients and chrome stay in that scanout.
The refreshed rectangles receive their overlapping shadows again after the
GPU completes, avoiding accumulation while leaving static window pixels alone.
Translucent layers above those rectangles reblend through RCS in stack order,
with the existing CPU resize-grip strip. Alpha over static foreground pixels
stays cached. Input/app damage is repaired only outside the refreshed animation
rectangles, so a translucent update is not drawn twice over the same pixels.
Source snapshots are refreshed after repairs. A changed layout uses a complete
ordinary scene before presenting. Uncached Start panels, clipboard popups, unsupported scaled animation surfaces,
unavailable GPU alpha and visibility-list overflow use ordinary composition.
Old scanout cursor/outline damage is still repaired before presentation.
`GPU frame:` includes `animationFrames`, `animationKiPx` and `alphaFrames` to
confirm this path actually ran. Expect nonzero counts with Explorer or GPU
translucency over Rainbow, fewer foreground copies and improved flip cadence. Moving,
resizing, typing and opening/closing windows must keep their pixels correct.
The sanitizer command-stream test compares 90 alternating-buffer updates
against complete scene redraws, including three overlapping opaque windows
and shadows crossing static foreground pixels. It also rejects fragmented
regions when their visibility storage overflows. Additional 90-frame tests cover
two scaled translucent layers, overlapping opaque windows, CPU grip strips,
foreground-content changes and exact repair cutouts. Intel timing needs hardware.
Start uses its ordinary cached-menu composition path again. Retaining it as
another animation occluder fragmented repairs and added BCS submissions on
hardware. Default menu-open samples therefore have `animationFrames=0`;
the `GPU_RETAINED_MENU` path described below uses cached replay.
The experimental RCS build can cache read-only texture sampling through a
separate MOCS entry. Render destinations keep their existing uncached policy,
and upload flushes, texture invalidations, completion and retirement checks
remain intact. Entry programming is read back, then a boot probe replaces the
same source address eight times with transparent/half-alpha/opaque pixels and
checks 1x/2x sampling and source-over against exact CPU results. A pixel mismatch
selects UC sampling before the normal RCS readback tests. A GPU timeout follows
the existing GPU failure/fallback path. Look for `RCS cached texture source
readback PASSED (8 updates)` and `texture sampling selected L3+LLC WB;
destination UC`, or the UC-selection message, before comparing `rcsUs` and
flip cadence under transparency. This optimization shortens sampling work;
it does not remove the ordering required between BCS and RCS.
The later cached-render-target boot experiment was removed after a hardware
timeout at `RTCLEAN` (sequence 0x2D) disabled GPU rendering before the desktop.
That checkpoint confirms RT cleanup completed, but the subsequent drain and
completion sequence did not. No target-cache benchmark completed. Keep targets
UC and preserve the previous GPU path; do not suppress timeout/retirement checks
or treat the resulting CPU-only session as a GPU performance measurement.
`GPU_WORKLOAD=1 GPU_RCS_ALPHA=1` adds CPU-side accounting to the existing
execution-timing build. It does not add GPU commands, MMIO operations, cache
policies, fences, probes or ownership transitions. The default is off.
`GPU workload:` accompanies the `GPU execution:` lines for the same sampled
frame, selected by the largest flip interval within the layout sample.
`other`, `rainbow`, `client`, `scanout` and `fill` are `operations/bytes`.
Copy bytes are logical BGRA payload read AND written: a 1 MiB copy means
1 MiB of source payload and 1 MiB of destination payload, not 1 MiB of measured
bus traffic. Repeated/self copies count each time; pitch padding is excluded.
Rainbow counts the BLTs emitted by its tiled/row replication algorithm rather
than assuming a single high-level rectangle is a single BLT. Other includes
copies outside ordinary scene clients and scanout, such as staged RCS copies.
`fences` counts encoded BCS fences, including existing diagnostic fences.
BCS accounting records accepted commands; RCS counts successful submissions.
`blendPx`/`opaquePx` count actual RCS rectangle areas after gap clipping;
alpha-zero texels still inside those rectangles count as rasterized pixels.
These fields are not unique pixels, GPU utilization, or measured DRAM traffic.
Counters attach only during compositor frames; boot probes are excluded.
`bcsSamples` versus `bcsBatches` and `rcsSamples` versus `rcsDraws` indicate
timestamp coverage: do not divide all-frame payload by partial timing samples
to claim a bandwidth figure. CPU presentation or no timestamped flip can
produce zero sampled workload; it does not establish zero desktop work.
For hardware comparison keep Rainbow geometry fixed and hold each state for
at least ten seconds: alone, covered by an opaque GPU Test, then the same GPU
Test geometry with alpha enabled. Save `/bootlog.txt` after all three states.
Use workload and existing GPU times to identify repeated copying/blending
before changing the rendering path. `make test-gpu-perf` checks instrumentation
against decoded BLTs and verifies an identical ring with accounting detached,
plus alpha rectangle totals and retention with the matching timing snapshot.
`GPU_OPAQUE_RETAIN=1` enables conservative opaque cutouts on the retained
animation path and follows `GPU_RCS_ALPHA` by default. Published immutable premultiplied
surfaces are summarized into at most eight source rectangles. Every source
texel inside a rectangle must have alpha 255. Only the longest fully opaque
horizontal run per band is kept; adjacent identical runs merge. Mapping shrinks
each edge by a source texel and rounds inward, and excludes CPU resize-grip rows.
Source address, revision, dimensions and pitch key the cached proof. Mutable or
unpublished buffers prove nothing. Scans run outside the snapshot IRQ guard in
an optimized helper, with a four-million-source-pixel cap.
These cutouts remove both background animation and subsequent reblending in
those pixels. Existing source damage repairs their retained final pixels.
Mapped coverage contributes to the retained-layout signature: a change during
blocking repairs triggers ordinary scene recomposition. Fragmentation overflow
also uses ordinary composition, preserving GPU readiness. GPU command encoders,
cache policies, ownership barriers and boot probes remain unchanged; only the
submitted geometry and retained pixels differ.
`GPU frame:` adds `opaqueRetainedKiPx` (actual background area removed),
`opaqueScans` and total `opaqueScanUs` per observation window. Compare the
existing `GPU workload:` Rainbow bytes and `blendPx` with the preceding build,
as well as BCS/RCS times and presentation cadence. Hardware gains are unverified
until the owner repeats the same opaque-to-alpha GPU Test overlap.
The sanitizer compositor suite compares both original and optimized plans
against complete redraws over 90 alternating-buffer frames, including stacked
translucency, shadows, source opacity changes, moves, resizing and stack changes.
Coverage tests check integer and floating-point nearest sampling across scales,
negative origins, pitch padding, grip exclusion, revision invalidation, mutable
source rejection and unchanged-plan fallback on fragmentation overflow.
`GPU_ALPHA_MERGE=1` coalesces alpha clip rectangles before desktop submission.
It follows `GPU_RENDER` by default. Boot readback probes retain their original
geometry. Rectangles merge only when their union is exactly a rectangle with
a complete shared edge, for the same staged source and client sampling transform.
No gap is filled and no extra pixel is rasterized. Repeated edge joins handle
bridges between earlier fragments. Capacity is checked after merging the
combined existing/new group; failure leaves the existing group untouched.
The existing 16-rectangle/4 KiB batch and all cache/fence/retirement rules remain.
`test-gpu-render` compares exact per-pixel coverage, holes, shared edges,
sampling coordinates and transactional overflow. A retained-alpha fixture
reduces 18 rectangles in two submissions to four in one, with identical coverage.
Compare hardware `rcsDraws`, `rcsRects`, RCS execution `samples`/`tailUs`, flip
arming time and skipped refreshes in the same translucent overlap. `blendPx`
and Rainbow payload should stay unchanged for identical geometry; reduced
submissions are a host-verified opportunity, not proof of 60 FPS on Intel.
With `GPU_WORKLOAD=1`, `GPU geometry:` records visible windows from Rainbow
upwards in bottom-to-top order, once per stable-layout observation. The snapshot
must match the observation's layout signature; it is copied under the IRQ guard
and printed after releasing it. Coordinates are exclusive `x1,y1,x2,y2` for
outer/client bounds, with source dimensions, alpha policy and maximize state.
`coverPx` is the ordinary opaque window/title-bar intersection with the visible
Rainbow client. `newlyHiddenPx` removes double counting against earlier covers.
`lowerAlphaClientPx` sums geometric intersections with lower translucent client
bounds. It is not a count of alpha texels/blended pixels and does not include
translucent clients above that window. These metrics precede opaque-source
cutouts; use `opaqueRetainedKiPx` and actual workload to account for those.
Explorer can hide a large Rainbow area outside its overlap with GPU Test, so
small apparent overlap with GPU Test alone cannot establish a culling bug.
The next log should compare identical Rainbow/GPU Test geometry before and
after opening or moving Explorer. Capture both layouts for ten seconds each.
The geometry logger changes no rendering plans, GPU commands or cache policies.
`test-gpu-perf` validates area/union accounting against a painted visibility map,
including slight alpha-client overlap with large background coverage, overlapping
opaque windows and clipping at screen edges. Intel occlusion still needs the
owner's window coordinates and hardware workload log.
`GPU_ALPHA_REPAIR_BATCH=1` enables retained repair batching and follows
`GPU_RCS_ALPHA` by default.
Only the topmost visible immutable premultiplied client may defer its final RCS
repair draw. Ordinary composition still repairs its background immediately.
Deferred rectangles must lie inside the GPU client body, exclude resize-grip
rows, and be disjoint from the animation update and every queued repair.
Shell/popup/HUD repairs and layers with visible windows above them render in
their original order. Collection stops before retained-animation preparation.
Before GPU animation submission, revalidate the window id, source address and
revision, dimensions, pitch, client/outer geometry, resize policy and layout.
Overlapping repairs, overflow or changed snapshots cancel the pending work and
recompose the complete scene normally before presentation, preserving GPU
readiness. No incomplete deferred frame may be presented. Successful repairs
join the top client's retained alpha plan, using the existing exact rectangle
merger and unchanged source/cache/fence/context-retirement rules. All other
layers render in their original order. Boot probes and batch capacity are unchanged.
`GPU alpha repair:` reports successful `frames`, queued `rects` and `cancels`
per layout observation window. Compare main-case RCS submissions/tails and flip
arming time against the preceding build. A nonzero counter confirms the path
actually ran; fewer submissions and 60 FPS still require hardware evidence.
Host tests verify repair plus animation fits an existing batch, guard failures
for mutable/non-topmost clients, changed revisions/geometry, grip/animation
overlap, repeated repairs and overflow. The complete-redraw comparison adds a
90-frame alternating-buffer run with changing static background beneath stacked
alpha, delayed final alpha repairs, shadows and layout/source changes.
`GPU_EXACT_REPAIRS=1` retains up to 64 disjoint pending rectangles independently
for each scanout, instead of repeatedly compacting that history into eight
bounding boxes. It subtracts existing coverage before appending and joins only
exact full-edge unions. HUD/body/taskbar intersections are split so full-width
shell writes do not widen the entire height of a crossing client repair.
The retained repair planner consumes that region directly. A conservative
eight-rectangle list remains available for ordinary composition fallback.
Overflow promotes the pending region to complete-screen repair; it never drops
damage or disables the GPU. Successful flips clear only their own pending region;
ordinary master-copy presentation invalidates/clears both. Cursor/outline
restoration and all actual scene damage are still included. Upstream damage
already compacted before scanout tracking remains conservative.
`GPU_RETAINED_MENU=1` permits retained animation with an already valid Start
pixel cache. It does not add the menu as a background occluder. Normal pending
repairs paint the menu first where needed; after GPU layers retire, cached
opaque menu pixels replay only where the animation overwrote them. This avoids
the earlier menu-cutout fragmentation while preserving existing ordering,
opaque-source retention, alpha batching and cursor presentation.
Opening or changed hover/resource/geometry cache keys use ordinary composition
until the cache is valid. The retained layout includes the menu key. A changed
menu/cache during GPU work triggers complete recomposition before presentation,
without treating the input change as a GPU fault. No GPU ownership/cache/fence
rules, encoders or boot probes change. Both flags follow `GPU_RCS_ALPHA`.
`GPU repair plan:` reports `exactFrames` and `exactKiPx` for planned retained
repairs, plus successful cached `menuFrames` and copied `menuKiPx`. The older
`repairKiPx` counter describes the conservative fallback damage list; actual
BLT/raster work is still measured by `GPU workload:` and GPU execution timing.
Host tests check exact pending history and old-overlay restoration over 80
alternating-buffer frames, shell-crossing bounds, disjoint unions and lossless
overflow. Complete-redraw tests add 90 menu-replay frames with changing static
background beneath stacked alpha, shadows, menu open/close/move and hover-color
cache changes. QEMU window checks also exercise real Start opening, changed
cached hover pixels and Escape closure through CPU fallback. Intel cadence,
transition stutters and CPU cost still require the owner's hardware log.
The opaque taskbar app picker uses a cutout shared by Rainbow and its derived
alpha plans. It is replayed in full after the retained window layers with its
own saved/restored clip; ordinary opaque-alpha repairs cannot replace it.
Popup geometry changes during GPU work retain complete-scene recovery.
The mock compositor test corrupts every popup pixel, leaves a partial repair
clip, and compares the final full panel, including hover, text and icon edges.
Its destination-index checks use mock memory, not physical Intel scanouts.
`GPU_FRAME_DIAGNOSTICS=1` adds observation only, default off. `GPU planning:`
reports microsecond `wall/cpu` pairs from TSC and the compositor task's existing
scheduled-CPU accounting: initial preparation, direct-scanout setup, exact
pending union, conservative fallback packing, repair-region subtraction,
ordinary repair drawing, source/layout revalidation, cache construction,
cached-menu replay and full-scene fallback. `direct` includes `merge`/`pack`;
`repairs` or `fallback` can include `menuBuild`. These are nested, not additive.
`invalid` rejects backwards clocks/counters rather than reporting wrapped costs.
`sample=worst` matches the existing worst CPU timeline; `sample=gpu` matches
the existing sampled GPU execution/workload frame. Compare like samples.
`GPU phase:` records `valid/frame/rawScanline/liveSurfaceAddress` at the previous
observed latch, frame start, before and after the existing SURF write, and
observed successful latch. The before/after reads use the existing arm IRQ guard.
Each snapshot brackets four read-only MMIO accesses with TSC and reads the frame
counter twice; a frame transition or all-ones read marks it invalid. No retries,
new waits, rendering commands, mode changes or new readiness checks are added.
`armWindowUs` brackets the original SURF store and posting read; `maxReadUs`
reports the longest snapshot duration so observer overhead stays visible.
The raw scanline mask/registers follow Linux i915
[display registers](https://codebrowser.dev/linux/linux/drivers/gpu/drm/i915/display/intel_display_regs.h.html).
Boot prints pipe and eDP transcoder configuration/HTOTAL/VTOTAL/VBLANK raw
values because the active pipe may feed the eDP transcoder. Do not assume
either timing set is active or derive a precise deadline from a scanline alone:
[i915 scanout timing](https://codebrowser.dev/linux/linux/drivers/gpu/drm/i915/display/intel_vblank.c.html)
applies platform/output-specific offsets. Diagnostics never gate GPU success.
This flag also enlarges the boot log from 64 KiB to 256 KiB; extra-size and
normal-size live-log exports are checked by `make test-gpu-perf`, along with
CPU-vs-wall accounting, disabled timers, frame-crossing snapshots, read counts,
invalid MMIO data and matched-frame retention. Standard builds retain 64 KiB.
For the next hardware comparison resize once, then keep Rainbow and GPU Test
fixed through transparency alone, Start open and Start closed, holding each
state for at least ten seconds. This is an instrumented run, not a speedup claim.
The experimental build also profiles pixel-shader dispatch limits 16, 32 and
63 on dedicated offscreen RAM at screen size, capped at 1920x1080. Each setting
gets one warmup draw and three timed full-size premultiplied-alpha draws, with
every pixel and the untouched border/pitch padding checked after retirement.
The 16-thread baseline is measured again at the end to reduce clock-warmup bias.
`GPU dispatch: threads=... averageUs=... verified=...` reports each result.
Selection requires at least a 12.5% latency improvement over the better baseline
and any previously selected candidate. Unverified higher settings are rejected.
Allocation failure retains 16 threads. A timeout leaves private probe storage
pinned and selects the existing CPU desktop fallback, avoiding a reset through
an active probe. Normal texture/alpha/scanout readbacks then run at the selected
limit before GPU presentation is enabled. This keeps the previous source-cache,
destination ownership, completion fence and context-retirement requirements.
Compare `selected RCS pixel-shader threads`, desktop `rcsUs`, `armUs` and missed
refreshes under the same visible transparency test. QEMU cannot profile Intel
dispatch or establish a frame-rate improvement on hardware.
The first retained shadow can also use an exact WB palette row for its
background instead of reading WC scanout pixels. This is eligible only before
another shadow or translucent layer changes those pixels; the animated
window's CPU grip rows retain the normal read/modify/write path. Later layers
still read the composed target. `shadowRowFrames` reports frames supplying
the known row. Shadow tests compare both source modes with clipping, occlusion,
padding and offscreen bounds; retained scene tests include the row optimization
across 90 alternating-buffer frames with alpha and overlapping shadows. Compare
desktop `cpuUs` and flip arming time alongside the selected shader limit.
The execution-timing experiment samples every sixteenth compositor loop.
`GPU timestamp clocks:` reports separately calibrated BCS/RCS clock rates
and verified command-store support. Rates are measured twice against TSC;
stationary, implausible or inconsistent counters disable that engine's timing.
Empty offscreen batches verify timestamp stores before runtime sampling starts.
Unmeasured BCS/RCS packets retain their original command streams and completion
checks. Measured RCS packets add five MI_STORE_REGISTER_MEM timestamps around
the existing setup, batch return and drain checkpoints. Measured BCS batches
add a start stamp and a drain/end stamp before the unchanged final fence;
this adds one diagnostic flush and must not be treated as zero overhead.
Timestamp storage is on a separate cache line initialized to a clock value
one second in the past. Stale data, impossible ordering, wrap ambiguities or
large disagreement with CPU elapsed time rejects the sample.
`GPU execution:` records the slowest sampled completed frame in each layout
interval, separately from the slowest `GPU timeline:` frame. Fields are sums
over that frame's measured submissions, in microseconds. `samples=0` is missing
measurement, not zero execution. `invalid` counts rejected samples.
`queueUs` includes publication/context startup until the first GPU stamp.
For BCS, `workUs` is the command interval through the diagnostic work drain.
For RCS, `setupUs` precedes the draw, `parseUs` ends when the draw batch returns
to the command streamer, `rtUs` spans render-target/scoreboard drain, and
`drainUs` spans the remaining full cache drain. Batch return does not by itself
mean all shaders finished. `tailUs` includes the final fence, context retirement
and CPU completion detection after the last GPU stamp. `observedUs` is the CPU
submission-to-detection interval. These are command-stage timings, not a GPU
utilization meter or isolated arithmetic-shader execution time. QEMU verifies
encoding, ordering, timestamp math and fallback; Intel timestamps need hardware.
`GPU timeline:` retains the completed frame with the longest latch interval
within each layout sample. All `composeUs`, `submitUs`, `readyUs`, `armUs`,
`latchUs` and `finishUs` offsets use that frame's loop start. `startGapUs`
measures the time between the previous observed latch and this loop start.
`cpuUs` is scheduled compositor CPU time, while `bcsUs`, `rcsUs` and `sleepUs`
include elapsed waits. `readyUs` is the last CPU observation of a completion
fence, not hardware execution time. `bcsBatches`, `rcsDraws` and `refreshes`
help distinguish submission overhead and missed display refreshes.
`flipPolls`, `maxFlipSleepUs`, `refreshSeenUs` and `surfaceSeenUs` distinguish
repeated observations of a pending display surface from a delayed compositor
wakeup. These are CPU observation timestamps; they cannot identify the exact
hardware latch time while the compositor was asleep. The first two records
describe poll count and longest sleep, while the latter two are loop offsets.
Frames without a confirmed GPU flip break the interval chain, excluding idle
time. A confirmed synchronous flip now supplies the compositor's pacing, so
the next frame starts without a second timer sleep or voluntary yield.
GPU fence/retirement checks and blocking waits remain in place. Idle loops
and CPU presentation keep their existing 60 Hz timer cadence. On hardware,
compare Rainbow alone, Task Manager over it, Explorer over both, and GPU
transparency. Inspect both presentation cadence and CPU use. QEMU cannot
establish Intel timing or guarantee that the hardware meets every refresh.
Rainbow phase uses elapsed time at 240 pixels per second, preserving speed
when presentation changes between 30 and 60 fps. BCS uses a boot-uploaded
720-by-256 immutable tile for regions up to 4096-by-2160, avoiding dependent
scanout self-copies. Larger regions retain the row-doubling path. The offscreen
boot readback crosses the tile boundary on displays tall enough to do so.
Each line counts attempts that stopped at the named first check for that
layout and policy. The last observed value and the expected value share
units (pixels for geometry, inclusive rows for damage, byte addresses for
display surfaces). For row and count bounds, the expected value is the limit.
Move or minimize the overlay
and check for stale pixels, cursor trails and incorrect window edges.
RCS retains four source uploads with separate alpha coverage and GPU addresses.
Unchanged published revisions can be reused across intervening window draws.
Mutable sources still upload on every use. Occlusion fragments of an opaque
scaled client share one RCS submission, up to the existing rectangle limit.
Alpha fragments also share submissions when their combined clipped coverage
fits the rectangle limit. Direct scanout uses fenced WC/UC ownership transfers
after the hidden-buffer CPU-store/blend/readback probe succeeds. The WB master
retains its explicit cache-line flushes.
For the multiwindow test, compare `rcs`, `reused`, `uploadKiB` and
`over2Refresh` at the same window sizes and stack order.
`rcsAlphaKiPx` counts submitted blend pixels
and `alphaSavedKiPx` counts pixels skipped by transparent-band clipping.
Each band can skip its widest interior transparent gap, including gaps
bounded by opaque borders. The isolated readback probe uses that layout.
Compare frame cadence, RCS elapsed time and cache handoff time. A uniformly
translucent surface offers no transparent bands to skip.

The desktop HUD's `Flip` value measures the latest interval between confirmed
flips on consecutive compositor loops. The `GPU present:` record summarizes
those intervals as `avgFlipMs` and `maxFlipMs`. `skippedRefresh` counts display
refreshes between those flips, including the ordinary intervening refresh
at 30 fps on a 60 Hz panel. `over2Refresh` counts intervals spanning more than
two refreshes. Use those values with the existing RCS, handoff, copy and flip
wait totals. The log still captures maximized scenes where the HUD is hidden.

Set `GPU_SCANOUT_COPY_AUTO=1` to compare full-frame BCS and CPU streaming copies
into both hidden scanout buffers at boot. The probe logs the average time for each
path and requires pixel readback and at least a twofold speedup before
selecting CPU streaming. `GPU present:` reports `cpuCopies` alongside copy
time and flip cadence. Compare CPU utilization as well as frame time because
streaming copies occupy the compositor core. BCS is the default for both
builds. The hardware streaming test raised boot CPU from about 6% to 22%
and still showed roughly 50 ms between flips under RCS translucency.

With a mock GPU image built using `GPU_COMPOSITOR_TEST`, `GPU_PRESENT_TEST` and
`GPU_RENDER_TEST`, add either measurement flag and run
`python3 tests/qemu_gpu_perf_test.py` to verify matching sample
windows, phase counters, zero mock GPU sleeps and bounded output. Mock phase
timings do not represent Intel execution or vblank behavior.
Build with both flags off and pass `--quiet` to check that periodic reports
stay out of Boot Log.

`make test-alpha-renderer` checks SIMD source-over against the scalar reference
with exhaustive alpha/channel values and randomized scaling, clipping,
transparent/opaque/malformed pixels and guarded row padding. The host timing
printed at the end is informational and is not an Intel GPU comparison.
The compositor suite explicitly disables CPU alpha to test RCS/failure
paths, then enables CPU alpha and compares pixels with RCS. It also
places a 900x650 transparent/half-alpha/opaque layer over fullscreen animated
Rainbow, checks changing pixels for several frames, and requires zero RCS
submissions for that bounded layer with `GPU_RCS_ALPHA=0`.
After building production, run `python3 tests/qemu_simd_test.py` for SIMD
preservation across syscalls/timer preemption. On hardware compare `alphaMs`,
RCS/handoff totals, CPU use and visible motion. There is no default size-triggered
switch to RCS alpha. `python3 tests/qemu_gpu_compositor_test.py --large-alpha`
uses a 1920x1080 desktop and resizes an alpha layer through 900x650, 1300x900
and 1800x950 over fullscreen Rainbow. It checks animated pixels, zero RCS
submissions and intact heap/stack guards above the former cutoff. This tests
the path transition, not physical frame rate. Measure CPU use for large layers.

For `GPU_RCS_ALPHA=1` direct alpha draws covering at least 65,536
pixels, completion waits can use a short adaptive poll near the GPU drain.
Two valid timestamp samples with matching source/sampling/rectangle geometry
are required. All eligible draws share a 250-us polling allowance per compositor
frame; ordinary one-ms sleeps resume when the prediction misses or the allowance
is spent. IRQs stay enabled and both fence completion and context retirement
remain mandatory. Missing/invalid timing disables learning; timeout still takes
the existing CPU recovery path.
`GPU alpha wait` reports `windows` (waits using the poll), `pollUs` (total elapsed
poll time, including any interrupt/preemption delay), and `predictionUs` (the last
GPU-to-drain estimate). Allowance accounting can overshoot by the final poll/check
or an interruption. Confirm nonzero `windows` before attributing hardware gains.
Compare fullscreen transparency over Rainbow, CPU use, RCS drain-to-observation
tail and refresh skips; keep Start close in the sequence. QEMU does not execute
Intel CSB polling. `make test-gpu-alpha-wait` uses a fake timer/GPU completion
timeline to check warmup/invalidation, shared budget exhaustion, wrong predictions,
and missing-fence/missing-retirement timeouts. Its simulated latency improvement
is not a hardware FPS measurement.

`make test-title-bar test-damage-regions` verifies cache invalidation keys,
text/icon/control pixels, offscreen clipped blits and direct fallback, plus
non-inflating exposed-strip coalescing and bounded damage coverage under pressure.
The compositor suite checks cache reuse, title/focus/resource invalidation,
and shared scene repair batching. Its mock retained destination checks that
overlapping damage becomes disjoint clips, holes remain untouched, and multiple
clips submit RCS once per window in stack order. HUD/taskbar damage is separated
from interior repairs. An injected partial repair failure must reconstruct the
scene through CPU fallback without accumulating alpha. This fixture invokes the
shared repair traversal directly; it does not validate Intel scanout registers.
The experimental `GPU repair plan` log reports `sceneBatches` and `sceneRects`;
compare these with frame-gap `bcsBatches`, `rcsDraws`, `repairsUs` and `fallbackUs`.
With exact retained damage, clock/FPS updates keep their horizontal extent and
redraw only the opaque tray. `trayRects` counts those repairs and `trayUs` is
their total elapsed time in the sample window. Full taskbar drawing shares the
same tray renderer; ordinary taskbar changes and CPU fallback remain supported.
The tray path also works under a cached Start panel that ends above the taskbar.
When repair-time revalidation discovers a changed animation layout, one bounded
rebase can repair the full screen's complement of the fresh animation plan and
then draw that animation once. Revalidation runs again; another change, overflow
or GPU failure retains full-scene recovery. `rebases` counts attempts and
`rebaseFailed` counts attempts rejected by the second revalidation. These two
counters are cumulative so a layout-sample reset cannot hide an attempt. Host
pixel comparisons cover complementary repairs across menu changes, moves, source
coverage changes and reorder on both scanouts. Physical transition latency
still needs a new log; QEMU cannot reproduce the Intel mid-frame timing.
The QEMU suite compares full and partial tray repairs with full taskbar pixels,
including changing digit widths, clipped text/borders, untouched task buttons,
and zero extra GPU submissions. Use a new Kaby Lake log to verify that removing
the former full-taskbar repaint from clock/FPS frames recovers refresh headroom.
On Kaby Lake, test fullscreen Rainbow with the transparent GPU Scaling Test
maximized above it, then Image Viewer launch, Start open/hover/close, and window
restore/resize/close. Keep Start close in the sequence even if steady animation
looks smooth. Record FPS and save the hardware boot log; QEMU cannot establish
whether the 50 ms frames or visible fullscreen transparency drops improved.

The compositor suite also checks title hover damage, cache reuse after moves,
and release on real app close. Its partial-alpha
fixture requires exactly two one-pixel RCS draws and preserves an unrelated
sentinel on the same scanline. Ordered draws subtract higher opaque coverage
without discarding backgrounds beneath alpha/shadows. Measure the new covered-
Rainbow CPU/frame costs separately on hardware; QEMU is not a GPU benchmark.

`make test-window-shadow` checks cached edge/corner mask pixels against an
independent distance/falloff reference, negative positions, clipping, padded
rows and cache reuse after resize. Shadows are rendered by an isolated optimized
CPU object independently of kernel `OPT`. The compositor integration suite
enables fixture shadows explicitly and checks layering over an RCS client,
wallpaper shadows, repeated one-pixel damage, CPU/GPU agreement, retained interior
updates, and shadow removal on maximize/hide. It also covers Rainbow animation
beneath a translucent client and requires BCS palette submissions rather than
CPU full-surface generation. On hardware, compare CPU usage and frame smoothness
with alpha off/on; the owner's previous build rose from about 5% to 24% CPU.

Client alpha (ABI 11) is opt-in through syscall 223. Launch
`run /bin/gpu_test.elf` and press A to toggle transparent, half-alpha and opaque
bands. On hardware, verify wallpaper/animated windows remain visible beneath
the first two bands, then resize, overlap, minimize and restore. Compare with
`GPU_RENDER=0` for the CPU blend path. Title bars and grip marks stay opaque;
transparent pixels still receive pointer input.

`make test-gpu-render` checks every alpha/destination byte pair, alpha planner
bounds and exclusion of translucent scenes from deferred opaque batches.
The mock QEMU compositor suite checks overlapping translucent clients, scaled
background pixels, CPU grip rows, repeated one-pixel damage without opacity
accumulation, CPU/RCS output agreement and partial-blend failure recovery.
The standalone window suite exercises the real owner-only alpha syscall via
the app's A toggle. These checks do not execute Intel blending hardware.

For the render-engine state/context regression, run `make test-gpu-render`.
The ASan/UBSan test decodes Gen9 texture/alpha fields, checks clipped texture
coordinates and sentinels, validates logical-context register slots, and checks
foreground subtraction for scaled clients. It does not execute GPU shaders.
Build with `make iso` for the default physical offscreen RCS readback gate.
`GPU_RENDER=0` selects blitter composition and `GPU=0` selects CPU rendering.
`GPU_TRACE=1` adds extended boot stress sweeps; normal builds use short checks.
Keep its failed RCS register diagnostics if the hook is rejected.
On the laptop, launch `run /bin/win_test.elf` and resize or maximize its fixed
480x320 canvas to exercise RCS scaling. The owner ran the reset-handshake
baseline for 800 seconds without a freeze; that baseline restricted ordinary
scaled windows to CPU and is preserved at `6baa52b`. The current revision
restores ordinary resized-client RCS at the owner's request. Verify odd sizes,
wide/short and tall/narrow shapes, minimizing/restoring, and sustained fullscreen
use. Place Rainbow and the demo side by side and compare Compositor CPU usage
with the saved baseline. Check the gradient, animated top bar,
click stamps, foreground occlusion and restore. Compare Compositor CPU usage
at identical geometry with `GPU_RENDER=0`. Rainbow uses the existing BCS path.
Gen9 RCS uses explicit pixel flushes and emits the non-coherent HDC and render
cache workarounds before invalidation. Look for `GPU: Gen9 RCS hang workarounds
enabled; explicit pixel handoffs`. The earlier no-flush probe is removed.
Look for `GPU: idle RCS ring recycle completed` after enough submissions.
RCS reset now requires the engine's ready-for-reset handshake before each
domain reset. The host regression exercises repeated prepare/ack/reset/cancel
cycles and refuses domain writes when preparation times out. Neither those
checks nor QEMU establish physical reset or sustained render stability.
QEMU also maximizes the actual demo and checks that its
partial animation uses the retained scaled path before injecting render failure.
It also checks adjacent ordinary RCS/BCS clients use retained damage, their
pixels and CPU resize grips remain correct, and an undamaged sentinel on the
same scanline is preserved. Host coverage checks wallpaper gaps and requires
full CPU repaint for damaged chrome or unsupported foreground content.
The real demo is pointer-resized to 639x477 before maximizing, and the test
requires its fixed-canvas source to reach RCS. An animation crossing the desktop
HUD must preserve HUD pixels, retain client damage below the top band and
present only once. The HUD band uses the complete scene renderer; maximized
applications continue to hide desktop statistics.
The restored revision subsequently froze on physical enlargement even with all
other windows minimized. The current diagnostic builder uses full-client
geometry and hardware scissor. Host tests require identical vertex bytes across
damage clips, check signed offscreen positions and one-pixel/inclusive edges,
and the QEMU backend decodes the actual encoded vertices/scissor for its pixels.
The boot readback gate must pass clipped copy/scaling/alpha and border checks;
passing host/QEMU tests does not confirm that physical enlargement is fixed.
The render host test also checks 2,048 fixed-size ring packets across wraps.
The demo publishes immutable snapshots and carries pending damage across a
deferred publish; the optional publish height preserves full updates for old
clients when zero. Physical sustained RCS stability remains a separate check.
Normal builds now probe supported composition/page flips automatically. Host
tests need no GPU flags; use `GPU=0` for an explicit CPU-only build.

```sh
make test-gpu
make clean
make iso GPU_COMPOSE=1 GPU_PRESENT=0 PERSIST_DISK=.storage-test/gpu-hardware.img ROOT_MIB=64
```

The host test interprets the actual BLT command stream against a pixel
reference for stacked/clipped clients, unaligned/scaled CPU fallbacks, rainbow
phase wrap and row replication, command bounds, ring wrap, operation-budget
overflow and GGTT reservations. Firmware-layout regressions include a fully
present shared-scratch table, a unique PTE inside an otherwise uniform run,
invalid/all-ones reads, framebuffer-page exclusions, programmed/live display
bases, high cursor addresses, and rejection of compressed/tiled/rotated or
unknown display formats. Mapping-cache tests check steady-state reuse, address,
size/order changes, palette-only work, retirement-epoch invalidation, and
preservation of all other private-PAT entries when selecting entry zero.
Display tests cover guarded plane selection, complete-frame/overlay pixels,
no writes to the visible frame, no pending/front-buffer reuse, frame-count wrap,
timeout state and retained fullscreen damage with intersecting foreground apps.
ASan/UBSan are enabled.

To test WM integration without Intel hardware, use the explicit test backend:

```sh
make clean
make iso CXX='clang++ -DGPU_COMPOSITOR_TEST -DGPU_PRESENT_TEST -DGPU_RENDER_TEST' \
  GPU_RCS_ALPHA=0 GPU_ALPHA_REPAIR_BATCH=1 GPU_EXACT_REPAIRS=1 GPU_RETAINED_MENU=1 \
  PERSIST_DISK=.storage-test/gpu-test.img ROOT_MIB=64
python3 tests/qemu_gpu_compositor_test.py
```

That backend lives in `tests/` and is absent from normal kernels. The test reads
the volume popup's complete pixels after corrupting its retained cutout, changes
slider/mute content, leaves stale partial clips and alternates destination
indices. This uses the same retained panel machinery as the app picker.
App groups, overflow, volume and clipboard history share `popup_cache.h` and
the opaque shell popup retained-foreground path. The suite
requires static popups to reuse that cache during eight consecutive animation
submissions on alternating destinations, compares replay with uncached painting,
and checks exact repair clips with and without cache storage. Content damage,
slider/mute changes, hover, titles, font scale and catalog changes invalidate
the cache; ordinary pointer motion within the same row does not. Start and
other shell popups share the existing scratch allocation and invalidate each other's
cached pixels when repainting. No animation frame rate is reduced.
Clipboard coverage includes populated and empty history, hover, pinning,
scrolling, deleting and selecting an entry to paste/close over fullscreen
Rainbow. Each static clipboard must reuse its pixels while all eight animation
submissions execute; closing must restore the animation's exposed region.
For another opaque shell popup, use `wm_render_cached_popup` for painting and
provide its bounds/dispatch through `wm_shell_popup_panel`/`wm_render_shell_popup`.
Keep content invalidation separate from the geometry signature: ordinary hover
or selection changes must not disable retained animation or widen scene repairs.
The production CPU interaction test is `python3 tests/qemu_volume_popup_test.py`
(run after a normal `make iso`); it covers slider endpoints, out-of-panel drag
capture, shared key/mute state, hold-repeat/release and popup dismissal.
`make test-audio` also checks repeat deadlines, geometry, icon coverage and HID
media descriptors (bitmaps/arrays/IDs, malformed input and per-keyboard state).
Tray sizing coverage includes screen heights from 480 through 4320 pixels,
proportional icon growth, tray insets and quiet/loud/muted rasterization.
On 2026-12-05, the audio sanitizer suite, normal kernel/image build and QEMU
volume-popup interaction test passed. Diskless QEMU desktop captures at
800x600, 1920x1080 and 3840x2160 confirmed the corresponding 33/60/120-pixel
taskbars; visual inspection confirmed centered, proportionally sized icons.
The 4K QEMU VGA device needs `vgamem_mb=64` (or
`-global VGA.vgamem_mb=64`); its default 16 MiB caused firmware to select
800x600 instead. Check the actual framebuffer mode before claiming a 4K pass.
These checks cover software tray drawing, not physical Intel presentation.
Owner visual verification of the icon and Image Viewer filtering remains pending.
`python3 tests/qemu_usb_audio_test.py` verifies real xHCI media-key transfers,
ordinary F1–F3 preservation, two keyboards, direct/hub hotplug and held-key
disconnect. Consumer-report formats are covered by host fixtures; QEMU's virtual
keyboard sends Keyboard-page media usages. The owner confirms physical Dareu
EK815S media keys. `audio_service_probe.py` checks the real guest task's CPU
cycles, service iterations, state and wake deadline: idle must add zero CPU
cycles/iterations with manual wake only. USB, MP3, popup and capture tests use
this probe around activity to catch missed notifications or continued polling.
The covered-log volume probe puts opaque fullscreen Rainbow above the visible
Boot Log, sends queued volume changes and checks that the log's contents do not
change. It validates every generated popup/tray damage rectangle through the
cheap retained repair path and checks that these repairs submit no GPU work.

The rest of the GPU test reads
the master buffer at completed frame boundaries, verifies current rainbow
pixels and skipped full CPU surface generation, then injects a partially
executed batch failure that switches to an empty replacement master buffer.
It also launches/closes a native window and checks that retirement invalidates
cached bindings, then checks hook disablement, resumed CPU animation and
continued pointer input after failure. Actual Rainbow maximize exercises the
retained fullscreen path. The optional software presenter checks one complete
presentation per frame and display failure while preserving GPU composition.
These are software integration results, not GPU performance or reset tests.
Rebuild without either test macro before physical testing.

For experimental page flips, build `make clean && make iso GPU_PRESENT=1`.
Look for HUD `GPU:opaque+rainbow flip UC` and Boot Log
`GPU: first vblank page flip latched`. Unsupported plane/power/cache layouts
retain CPU presentation; preserve the `GPU display` diagnostics in a fresh log.
Check fullscreen Rainbow's moving tear, cursor/drag outlines, menus, native
windows, smoothness/frame rate and CPU usage. QEMU's mocked presenter cannot
validate Intel vblank, cache visibility or actual scanout rollback.

For physical LLC/CPU-presentation testing, use `GPU_COMPOSE=1 GPU_PRESENT=0` and look for
`GPU: offscreen composition readback PASSED` followed by
`GPU: dirty CPU/GPU cache coherence PASSED - bulk clflush disabled` and
`opaque GPU composition enabled; CPU presentation` in Boot Log. The HUD shows
`GPU:opaque+rainbow LLC`. A failed cache-policy/coherence test retains CPU
composition; the earlier flush-every-frame path is no longer enabled at runtime.
Record device
ID, resolution/pitch, CPU usage and frame times with Rainbow exposed, partially
covered and fully hidden, plus dragging/resizing, cursor/ghost outlines, menus,
native apps and repeated window close/reopen. Compare with the same build and
workload using `GPU=0 GPU_COMPOSE=0`. The owner's previous revision regressed
from roughly 8% CPU in CPU mode to 24% in GPU mode with Rainbow mostly covered,
about 6% hidden and up to 80% exposed. Those observations do not validate the
new page-flip stage. The owner subsequently reported about 8% mostly covered
and 24% fullscreen versus 60% fullscreen on CPU after the coherence changes.

If initialization reports `no unused GGTT interval for owned buffers`, retain
the new `GPU GGTT` and `GPU firmware display` lines: these report required space,
largest non-present/alias runs, protected ranges and representative PTEs.
The previous non-present-only allocator hit this condition on the `0x5916`
laptop. The owner subsequently reported the composition-enabled HUD, but the
new page-flip stage still requires a physical retest.

The older `qemu_rainbow_test.py` still assumes a legacy terminal pointer and its
dragging fixture needs updating for native console hosts. Do not count it as a
passed GPU regression. The new host tests cover visibility and the integration
test covers GPU-hook animation and failure recovery.

## Storage and capacity

Prepare the dedicated ext4 fixture before its dependent tests:

```sh
python3 tools/make_usb_image.py --output .storage-test/ext4-usb.img --fresh
python3 tests/run_ext4_tests.py
python3 tests/qemu_ext4_test.py --hub-depth 2
```

The ext4 runner exercises the real adapter with ASan/UBSan, failure containment,
cold journal recovery, atomic package exchanges at 24 injected write boundaries,
and Linux filesystem checking. The QEMU suite writes its
fixture across repeated boots, including unclean poweroff and normal shutdown.

For package-specific checks, use a freshly built fixture containing the sample
packages (the QEMU test boots its own disposable copy):

```sh
make all
make test-wiz
python3 tools/make_usb_image.py --output .storage-test/ext4-usb.img --update-boot
python3 tests/qemu_wiz_packages_test.py
```

The host suite covers checksum detection throughout the executable and payload,
legacy v1 reading, first-entry duplicate semantics, failed upgrade publication,
57/64-character IDs, desktop discovery/icons and the bundle library. QEMU checks
portable execution, install/reinstall through the actual exchange syscall,
inspection, pinning, removal, purge and preservation of saved app data.

| Command | Coverage |
|---|---|
| `python3 tests/ext4_image_test.py` | Creation, update preservation, invalid roots/features, atomic publication |
| `python3 tests/atomic_save_test.py` | Injected save failures and complete old/new destinations |
| `python3 tests/capacity_image_test.py` | Offline image expansion, preservation and bounded host memory |
| `python3 tests/run_autogrow_tests.py` | First-boot format/copy/publication failure and retry, policy/UUID checks |
| `python3 tests/qemu_autogrow_test.py` | Automatic larger root and fixed DEBUG policy across boots |
| `python3 tests/qemu_storage_api_test.py` | Actual save/file syscalls and cleanup |
| `python3 tests/qemu_storage_async_test.py` | Input/timer/desktop progress during a missing disk completion |
| `python3 tests/qemu_power_action_test.py` | Shutdown/restart with connected and unplugged boot storage |
| `python3 tests/qemu_power_action_test.py --menu` | Start menu power buttons, screenshots, clean filesystem shutdown and saved-data checks with connected/unplugged storage |

## USB and fonts

| Command | Coverage |
|---|---|
| `python3 tests/run_usb_hub_tests.py` | Protocol helpers, scripted actual enumeration/reset/wait/write paths, completion ownership |
| `python3 tests/qemu_late_storage_test.py` | Discovery grace and fixed root after recovery starts |
| `python3 tests/qemu_usb_probe_failure_test.py` | Timer and desktop progress during stalled synchronous discovery, bounded hub cleanup and existing input/disk survival; uses a disposable copy of `.storage-test/root.img` with the current ISO |
| `python3 tests/qemu_usb_recovery_test.py` | Root-failure report and topology diagnostics |
| `python3 tests/qemu_font_selection_test.py wyzar-usb.img assets/fonts/selawik/selawk.ttf` | Custom/missing/corrupt TTF selection and recovery font |

Other pointer/drag/RTC fixtures may exist locally but are not all tracked. Do not
make them prerequisites for a fresh checkout. See [USB_INPUT](USB_INPUT.md) and
[FONTS](FONTS.md) for the corresponding implementation boundaries.

## Physical evidence

`make test-physical-pages` runs the actual physical allocator with a host lock
standing in for interrupt exclusion. Eight callers check unique ownership,
zeroing, recycling and region-gap preservation. An unguarded negative control
fails with duplicate page ownership. This validates allocator exclusion, not an
Intel crash reproduction.

With the mock GPU image, run `python3 tests/qemu_compositor_stress_test.py` to
launch real GPU tests, Notepad, Explorer and Task Manager over animated alpha
and Rainbow fixtures. It inspects every heap header and task stack canary.
The compositor integration test also checks the heap and compositor stack
headroom after native resize/close/retirement. Intel DMA remains untested here.

The owner has reported earlier desktop/Gen9 blitter operation, restored Surface
USB-C root mounting, and automatic capacity setup/`mv` on a 4 GB stick. Current
full-build input, storage latency, wireless stutter, power actions and display
performance still need targeted hardware checks. QEMU does not test Intel GPU
registers or physical USB 3 links. Kernel-wide `OPT=-O2` runtime verification is
separate from the optimized image codec.

For failures, retain `/bootlog.txt`, recovery `/run/storage.txt` and relevant
QEMU stop/register state or slow-motion display footage. A GUI Paused state can
mean a guest triple fault/shutdown; do not assume it is an ordinary OS wait.
Tests demonstrate the listed cases, not every power-cut point or hardware model.

For a physical machine stuck at the loading ring, build with
`make iso BOOT_DIAGNOSTICS=1` and update the boot USB from the resulting image.
Photograph the stage at the top of the splash and record whether the timer
interrupt count changes while the ring moves. The ring uses TSC polling and
does not by itself prove that timer interrupts or the scheduler work. Stages
cover PIT/LAPIC verification, PS/2, memory/archive setup, PCI/GPU discovery,
USB initialization, root mounting, desktop assets and the first composition.
The count is sampled when the splash is pumped; a completely frozen display
alone cannot distinguish lost interrupts from a stalled boot task. Compare a
`GPU=0 BOOT_DIAGNOSTICS=1` build if the last stage is graphics initialization.

Run `python3 tests/qemu_boot_splash_test.py --diagnostics` after a diagnostic ISO
build to check readable stage text, an advancing displayed timer counter and
desktop/shell handoff. After rebuilding with `BOOT_DIAGNOSTICS=0`, run the same
test without `--diagnostics` to verify that the normal splash stays clear.

## Notepad, File Search and Archive Manager

```sh
make test-notepad test-desktop-tools test-explorer
make all
python3 tests/qemu_desktop_tools_test.py
```

The editor suite includes find wrap/case behavior, backwards search, single/all
replacement, undo, overflow rejection, go-to-line and line-number rendering.
Its existing incremental-versus-full repaint and large-document damage budgets
remain enforced. `test-desktop-tools` runs ASan/UBSan on the actual search and ZIP
state machines, including malformed ZIP records, traversal/link rejection, output
limits, partial I/O, CRC errors, cancellation, mutation and flush/write failures.
Host previews are `.storage-test/file-search-host.png`, `archive-manager-host.png`
and the Notepad dialog/line-number captures.

The QEMU suite builds its own diskless ISO with a stored/Deflate fixture and a
small verification helper. It verifies extracted bytes through real syscalls,
opens the new folder in File Search and opens a result in Notepad, then exercises
find/replace/navigation and verifies the saved replacement bytes through real
syscalls. No saved disk is attached. Captures use
`archive-manager-qemu-browse`, `file-search-qemu-results` and
`notepad-qemu-improvements` under `.storage-test/`.

On 2026-12-05 the sanitizer editor/search/archive/Explorer suites, normal image
build and diskless integration flow passed. The QEMU run verified both extracted
content and the saved `alpha` to `omega` replacement. Host preview and guest
screens were visually inspected. Physical hardware verification remains pending.

Explorer search/ZIP follow-up: the host suite exercises the integrated Ctrl+F
field, recursive results, document opening, containing-folder navigation and
ZIP creation/cancellation through the actual Explorer actions. The shared writer
is checked for single/multi-file/folder selections, overlap deduplication, hidden
and empty entries, the 8 MiB file boundary, source mutation, occupied destinations,
write/flush failures and cancellation. Python's ZIP reader verifies names, CRCs
and contents; zlib independently decodes 40 generated binary/repetitive/multi-block
Deflate streams. These run in `make test-desktop-tools test-explorer`.

The diskless integration test now uses Explorer's own search bar, creates a ZIP
from a search result, and creates another from files plus a folder. An existing
native ZIP reader and Deflate decoder verify both outputs through real syscalls.
Guest captures include `explorer-qemu-search-results.png` and
`explorer-qemu-created-zip.png`. On 2026-12-05 this flow and the host suites passed;
physical storage/performance testing remains pending.

## Bundled applications on persistent storage

```sh
python3 tests/ext4_image_test.py
make iso
python3 tests/qemu_bundled_apps_test.py
```

The ext4 regression verifies every app in `assets/apps/bundled.txt` on fresh and
updated roots, including adding Archive Manager/File Search to an installation
where they were absent. User files, personal apps, settings and wallpaper remain
unchanged. A required package missing from the build must fail the update while
preserving the original image.

The persistent QEMU check compares all required `/bin` and `/share/samples`
packages byte-for-byte with the build in both initrd and ext4. It asserts the guest
mounted WYZARDATA as root, then launches Archive Manager and File Search. QEMU
uses a private qcow2 overlay and the backing image hash must remain unchanged.
Diskless/recovery app tests alone do not establish persistent installation.

## Compact extraction, large ZIPs and overflow toolbar

Current ZIP support includes ZIP32/ZIP64 with 64-bit streaming sizes and offsets,
bounded by the signed VFS seek range and filesystem capacity. The application
still limits archives to 4,096 entries and printable ASCII paths. FAT32 cannot
hold files over 4 GiB minus one byte. Earlier 2 GiB/4 GiB and 8/16 MiB archive
limits above describe older revisions.
`make test-desktop-tools` now covers streamed 20 MiB stored/32 MiB Deflate members,
16 MiB creation, thin fields, compact-dialog confirmation/cancellation and both
Open folder when finished settings. `test-explorer` checks one-row toolbar layout
at narrow/wide sizes, every hidden action's overflow access, keyboard dismissal,
browse-on-open and explicit extraction.

`make test-zip64` runs sanitizer checks against real sparse files: native creation
and extraction of a 4 GiB + 65,537-byte member in stored and Deflate modes,
including compressed-byte read counters, and native/Python archives with
local-header and central-directory offsets beyond 4 GiB. Every uncompressed byte
passes through production decoding and CRC; sparse host writes keep disk usage
small. Python independently reads and validates the generated archives' CRCs and
ZIP64 metadata. This heavier check is separate from the fast desktop suite.
The desktop suite covers Python-generated local-only/full ZIP64 archives,
signature-free data descriptors, CRC/signature ambiguity, forced ZIP64 creation
and malformed end records, locators, extras, sizes, disk fields and entry counts.
The diskless desktop QEMU fixture uses ZIP64 with a 20 MiB member. Multi-gigabyte
guest workloads and physical USB performance/failure behavior remain unverified.

### Explorer large listings (2026-12-06)

`make test-explorer` covers a synthetic 12,000-entry source without growing the
page buffers, complete globally sorted traversal, forward/backward pages,
case-sensitive ties at a page boundary, 9,000 hidden entries before visible
matches, and 1,600 paged search matches. It checks per-step read budgets,
last-complete-page retention, cancellation, metadata/storage/read changes,
selection/scroll preservation on refresh and selection across sort changes.
Cross-page clipboard, ZIP selection, Properties and deletion run against real
host files; Trash tests browse beyond the first 512 rows before Empty Trash.
The 512-item operation-selection budget is tested explicitly.

`make test-notepad test-desktop-tools` also validates shared HID Page Up/Down
handling, unchanged standalone search limits, archive workflows and repainting.
`python3 tests/qemu_explorer_paging_test.py` checks a 701-visible-entry folder:
it copies all 189 paths on the second page, then verifies adding a first-page
item retains those paths. It also verifies the second page of a 700-match search
and real PS/2 Page Up/Down forwarding. Guest-side clipboard verification checks
actual paths, not just screenshots. The full desktop workflow remains in
`tests/qemu_desktop_tools_test.py`.

### Archive details/testing and Notepad history (2026-12-06)

Shared-panel checks in `make test-explorer test-desktop-tools` cover short
Properties sizing, a legal 240-character folder name, minimum-window wrapping,
wheel/keyboard scrolling, resize reflow and footer hit targets. Archive checks
cover long member names, scrolling, shorter completed-test panels and Close at
the calculated coordinates. Host captures include short/long/scrolled Properties,
long archive details and the extraction form; QEMU exercises the actual apps.

`make test-desktop-tools test-notepad` checks selection/whole-archive packed and
unpacked totals, directory descendants, ZIP DOS dates (including leap days and
invalid dates), bounded panel layouts, shortcuts and read-only archive testing.
The discard sink verifies stored/Deflate data including directory streams, CRC
failures, malformed data, cancellation, source changes, empty ZIPs and ZIP64.
Tests assert that no writes, folders or viewer launches occur. `make test-zip64`
also exercises a discard-sink test beyond 4 GiB without filesystem mutations.

Notepad checks cover the shared 32-step budget, ring eviction, branching after
undo, typing/deletion grouping and pauses, both redo shortcuts, selection
direction, full-size edits, saved-version tracking, failed saves and atomic
Replace all. Large-document repaint tests compare undo/redo rendering with a
fresh paint. The diskless desktop QEMU flow captures archive details, cancelled
and passed tests, Undo/Redo and the Edit menu, then verifies saved text through
the guest filesystem. Persistent-image tests compare installed packages and
launch Archive Manager and File Search from ext4.

`qemu_desktop_tools_test.py` confirms the 540 by 280 dialog, a 20 MiB member,
automatic folder opening, ZIP browsing without extraction, a separate Explorer
Extract all action and the three-dot menu. Its window inspector snapshots the
window list and objects while the guest is stopped, since successful extraction
can retire a dialog between individual debugger reads. It also verifies generated
ZIP content and Notepad saves. New previews include `extract-dialog-host.png`,
`extract-dialog-qemu.png`, `extract-dialog-qemu-unchecked.png` and
`explorer-qemu-more-options.png` under `.storage-test/`.

The ext4 and persistent-boot checks include all internal helpers in
`assets/apps/helpers.txt`; these are placed under `/share/system`, outside Start
app discovery. The miniz license is shipped in both recovery and persistent roots.

### Archive navigation and Explorer details (2026-12-05)

`make test-explorer test-desktop-tools` covers folder-first Name/Type/Size/Modified
sorting, selected identity preservation, exact file/selection Properties values,
unknown timestamps, external-context Eject placement and overflow-menu bounds at
600x360 and 860x560. The ZIP suite covers implicit directories, nested navigation,
Ctrl/Shift selection, member masks, whole-folder descendants without matching
similarly named siblings, selected-byte progress, explicit compact confirmation,
empty-selection rejection and keeping the browser open after extraction.

The diskless `tests/qemu_desktop_tools_test.py` additionally exercises owned
selected-extraction windows, verifies selected contents and absent unselected
files, and captures sorting, Properties, menu icons and the Eject toolbar in
Devices. Tests use disposable images; physical drive behavior is not inferred.

### Ext4 and RAMFS timestamps (2026-12-05)

`python3 tests/run_ext4_tests.py` runs the same timestamp contract against RAMFS
and the real journaled ext4 adapter: creation, writes, reads without timestamp
changes, truncation, file/folder rename, both move parents, removal, publication,
clock failure and 2038/2107 rollover. Independent Linux `debugfs` checks validate
the on-disk birth/mtime epoch bits after normal unmount and cold recovery.
The suite retains write/flush/offline and interrupted-exchange checks. Pure clock
tests cover leap-year/date rejection and multiple RTC/display offset combinations.

`python3 tests/ext4_image_test.py` verifies new system-file timestamps and
untouched user timestamps across updates. `python3 tests/run_autogrow_tests.py`
compares source/destination root, folder and file dates through provisioning,
retry and interrupted setup, with Linux filesystem checks.

`python3 tests/qemu_storage_api_test.py` exercises timestamp syscalls on both the
persistent ext4 root and `/tmp` RAMFS, including second-separated writes and
parent-directory updates. It waits for the actual probe task, since private
console programs do not occupy the main terminal's foreground PID. This remains
a disposable-image check; physical RTC timezone and USB power-loss behavior need
hardware verification.

### Member opening, destination picking and recursive Properties

`make test-explorer test-desktop-tools test-notepad` covers recursive totals
beyond 512 rows, hidden/empty folders, overlapping selected roots, cancellation,
unreadable entries, storage changes and arithmetic overflow. Properties UI checks
cover Stop counting, closing during a scan and partial results. Member tests cover
verified launch, no executable dispatch, CRC/cancel/launch failure cleanup,
unchanged-viewer cleanup, incomplete process snapshots, changed/in-use retention
and bounded preview slots.
Folder picker checks reject files, select the current/highlighted folder, handle
Ctrl+Enter/cancel/reuse, and read remembered destinations with partial I/O.
Notepad checks require Save As for archive copies and keep the original copy
unchanged, alongside the existing incremental repaint checks.

`tests/qemu_desktop_tools_test.py` drives Browse to a different extraction parent,
checks destination reuse across helper/browser processes, opens a text member,
exports edits through Save As, verifies the original ZIP bytes/content and waits
for temporary cleanup after the viewer exits. Its Properties fixture has 702
files and two descendant subfolders, totaling 1,410 logical bytes. Screenshots
include the folder picker, selected parent, member editor, Save As and recursive
Properties under `.storage-test/`. Persistent package checks remain in
`tests/qemu_bundled_apps_test.py`.


## Explorer drag selection, favourites and larger selections

`make test-explorer test-notepad test-desktop-tools` runs ASan/UBSan coverage for
12,000-item whole-result selection, cancellation and workspace exhaustion with
rollback, 598-file clipboard/copy/ZIP/Properties/Trash/Restore, independent Python
ZIP CRC/content verification, favourites save/load/failure/malformed input and
missing folders, a 32-pin scrolling sidebar at 600x360, and plain/Ctrl/Shift
marquees with edge scrolling. Screenshot: `.storage-test/explorer-enhancements-host.png`.

After `make iso`, `python3 tests/qemu_explorer_paging_test.py` exercises real PS/2
page shortcuts and mouse input, cross-page paths, 700-result Select all, marquee
selection and a saved favourite. The existing desktop-tools and persistent
package tests remain integration regressions. These are emulator/host checks;
physical mouse and USB hardware validation remains with the owner.

Recorded passing logs for this checkpoint:
`.storage-test/explorer-enhancements-final-host.log` (final Explorer source),
`.storage-test/explorer-enhancements-host.log` (Explorer, Notepad and desktop tools),
`.storage-test/explorer-enhancements-final-qemu.log` (including outside-window
mouse release), `.storage-test/explorer-enhancements-desktop-qemu.log` (full app
workflow), and `.storage-test/explorer-enhancements-packages.log` (package parity,
persistent ext4 launches and unchanged source USB image). The refreshed
`wyzar-usb.zip` passed ZIP CRC verification and contains the 403,701,760-byte image.


## Explorer clipboard and drops between processes

`make test-explorer test-wiz test-notepad test-desktop-tools` includes ASan/UBSan
coverage for shared file snapshots, exclusive cut leases, partial consumption,
publication/allocation failures, malformed paths, one-shot drops, source/receiver
closure and aggregate offer memory. Explorer continues to exercise 12,000-item
selection and 598-file copy/ZIP/Properties/Trash/Restore through the shared file
clipboard. The native package and packer now advertise ABI 18; older apps remain
supported.

After `make iso`, `python3 tests/qemu_explorer_exchange_test.py` launches two real
Explorer processes side by side and verifies file contents in the guest. It
covers copy/cut/paste, Ctrl-drag copy, folder-row drop/default same-volume move,
Shift-drag move, Escape cancellation and clipboard survival after closing its
source, including conflict Rename. Screenshots stay under
`.storage-test/explorer-exchange-*.png`. The paging test's marquee gestures start
in empty row space; name/icon gestures now initiate transfers.

Run `python3 tests/qemu_explorer_paging_test.py` and
`python3 tests/qemu_desktop_tools_test.py` for input and app workflow regressions.
Cross-volume default/modifier decisions are checked on host fixtures; emulator
checks do not replace physical USB and mouse validation.

Recorded passing logs: `.storage-test/explorer-exchange-verified-host.log`
(final Explorer checks, including volume/modifier decisions),
`.storage-test/explorer-exchange-final-host.log` (Explorer/package/Notepad/desktop
host regressions), `.storage-test/explorer-exchange-qemu.log` (two real processes),
`.storage-test/explorer-exchange-paging-qemu.log`,
`.storage-test/explorer-exchange-desktop-qemu.log`, and
`.storage-test/explorer-exchange-packages.log` (initrd/ext4 package parity,
persistent launches and unchanged original USB image). The refreshed USB ZIP
passed CRC verification. Physical USB/mouse checks remain owner validation.


## Explorer saved preferences, Open with and drag polish

`make test-explorer test-resize test-wiz test-desktop-tools test-notepad` covers
settings encode/parse, malformed/truncated/duplicate rejection, the 32-association
limit, view/association merging, atomic save failure and failed launch behavior.
Open with checks mouse/keyboard selection, remembered/reset/custom apps, and
500-pixel shared panels at 860x560 and 600x360. Host drag checks cover Home,
favourites, mounted-drive targets, missing folders and destination edge scrolling.
Screenshots: `.storage-test/explorer-host.ppm.open-with*.png`.

The overlay test now paints active drag badges across 240 moving/released/closed
snapshots and validates every intermediate write against the complete frame.
It checks mode-only stationary changes, closure damage, GPU overlay equality,
clipping and untouched master pixels. Badge frames bypass the cursor-only
scanout shortcut. These checks exercise CPU/model contracts and kernel builds;
they do not claim new physical Intel GPU verification.

After `make iso`, `python3 tests/qemu_explorer_polish_test.py` checks two real
Explorers: 800 ms folder hover opening, a favourite drop, incoming edge scrolling
in a 700-entry folder, preview Copy/Move changes with a stationary pointer,
Open with, the actual custom-app picker, extension defaults and sort/Hidden
settings across a fresh Explorer launch. Guest code verifies copied contents,
saved configuration and sorted clipboard paths; screenshots capture hover,
sidebar/edge targets, dialogs and the reopened view. Existing cross-window,
paging and archive/Notepad workflow tests remain integration regressions.

Recorded passing logs: `.storage-test/explorer-polish-verified-host.log` (final
Explorer/overlay checks), `.storage-test/explorer-polish-host.log` (full host
regressions), `.storage-test/explorer-polish-delivery-qemu.log` (including actual
stationary modifier changes), `.storage-test/explorer-polish-exchange-qemu.log`,
`.storage-test/explorer-polish-desktop-qemu.log`,
`.storage-test/explorer-polish-paging-qemu.log`, and
`.storage-test/explorer-polish-delivery-packages.log`. Persistent package copies
match their initrd/build counterparts and launch from ext4; tests leave the
original USB image unchanged. The refreshed USB ZIP passed CRC verification.


Native scroll regression: the kernel converts down-positive driver/system wheel
deltas into up-positive native-window events. This matches Explorer and shared
list/dialog controls, while terminal, boot-log and shell-popup scrolling retain
their system convention. `test-explorer` checks both directions from a middle
position. `qemu_explorer_paging_test.py` injects real USB wheel reports and verifies
which file appears at the top through guest clipboard paths in both directions.

Verified wheel-fix logs: `.storage-test/explorer-wheel-host.log`,
`.storage-test/explorer-wheel-qemu.log` (explicit QMP wheel-up/wheel-down button
reports through the USB mouse), and `.storage-test/explorer-wheel-packages.log`.
The refreshed USB archive passed ZIP CRC verification.

Video UI regression: `tests/run_video_tests.py` checks source-size SIMD pixels,
bilinear scaling against a scalar reference, odd dimensions and memory bounds
under ASan/UBSan, responsive control geometry and original-resolution queue
retention alongside decoder/audio/scheduling coverage.
`tests/qemu_video_ui_test.py` checks the native empty/opening/picker UI,
maximize/edge resize, retained 720p source dimensions, true fullscreen with no
taskbar/title bar, Escape and previous-size restoration, controls auto-hide and
reveal, and audio cleanup. Screenshots are `.storage-test/video-ui-*.png`.
Run native QEMU tests sequentially because they share a QMP port.
