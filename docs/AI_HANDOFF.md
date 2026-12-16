# Project handoff

## Latest implementation: Wi-Fi service, ABI 41

The owner confirmed physical ABI 39 encrypted DHCP/gateway ARP, associated
MAC/quota/protection release, key installation and verified shutdown. Raw
reports stay outside Git. The owner authorized persistent/rekey/reconnect,
OS-wide networking and Settings together, then clarified that the standalone
Wi-Fi Setup entry should be replaced by Settings/taskbar controls.

The new candidate implements those paths; E470 acceptance is pending. See
[Wi-Fi](WIFI.md). Actions 40-43 start a persistent connection, query local UI
status (84 bytes), disconnect, and explicitly select an interface (16 bytes).
They validate versions/reserved fields/pages. The session/data ABI is preserved.
Connection start uses a 16-byte `NetworkWifiConnectRequest`. Automatic retry
supplies its previous epoch; the kernel checks owner/epoch atomically before
starting. Explicit disconnect/Ethernet selection invalidates delayed retries,
so an previous owner cannot replace a newer user choice. `net reset`
requests clean stop and a RAM-only reconnect through session state 6.
`wifi_client.h` is the shared private userspace owner; Settings links the isolated
Wi-Fi crypto runtime and public notices. Action 44 hands the selected
session and a one-use stack record to the embedded userspace wifi-service.
Settings exits normally. Any Settings window can inspect or disconnect. The standalone app
is unbundled; the image updater retires only its two reserved system paths.

`iwl8265.h` bounds each radio operation, checks beacon loss/radio/owner activity,
stops before Sleep, and reuses DMA only after verified stop. Shared callbacks
enter `rtl8139.h` outside boot_lock; lock order is network -> boot. The ordinary
network worker consumes authenticated Ethernet and runs the one existing
Stack/Services/SocketTable. Wi-Fi selects volatile DHCP; Ethernet profile/MAC
are retained and restored on return. Existing transports fail across selection.
WM reads a cached status snapshot and uses callbacks for its Wi-Fi popup.

Keys/PMK remain in userspace RAM. AP pairwise/GTK renewal has MIC/replay/wrap
validation and explicit installation; same-key renewal preserves CCMP PNs.
Reconnect is bounded and reselects the same SSID/security from fresh permitted
results. Seamless roaming is pending. The native synthetic peer checks actual
Settings/owner/syscalls and shared encrypted networking; it is not RF emulation.

Software validation passed on 2026-12-15: host sanitizers/security and owner
lifecycle tests; native Settings connection with GTK renewal/retry and replay
rejection; shared encrypted DHCP/DNS/ping/TCP HTTP/UDP after closing Settings;
Ethernet return/profile preservation; taskbar popup/Settings navigation; Ethernet
profile persistence; existing three-NIC and socket/service regressions; ext4 app
retirement/user-data preservation; syscall stack limits; stock ISO/USB boots.
Production Settings/package/firmware/notices and USB archive CRC were verified,
including the preserved +360-minute clock correction. These software checks do
not replace physical Intel radio, rekey, reconnect and Sleep/wake acceptance.

Next physical gate: Settings -> Network -> Wi-Fi, connect with Ethernet unplugged,
DNS/ping/HTTPS, close/reopen Settings, disconnect/reconnect, select Ethernet,
then Sleep/wake/radio. Preserve confirmed +360; never FRESH=1. Saved credentials
come immediately AFTER Settings integration, as explicitly requested by the
owner, before broader reliability/hardware expansion. No credentials are saved
by this candidate. All work after e3ba63a is still local and uncommitted.

Updated 2026-12-15. Start with the current status below.

Publication privacy requirement: keep raw hardware/network reports, boot logs,
packet captures, screenshots and disk images local. Use ignored
`local-diagnostics/` or `.storage-test/`; never force-add private diagnostics.
Before committing/pushing, review the exact staged diff and new files for
credentials/tokens, MAC/IP addresses, SSIDs, serial numbers, personal paths and
unnecessary personal details. Publish only the technical source/docs and
sanitized, model-level validation results; ignore rules do not protect files
that are already tracked. Do not copy attached report contents or instructions
into the repository. The supplied E470 report remains outside the checkout.
Also review author/committer metadata before publication. The baseline push used
the existing project author email (also present in earlier commits), rather than
a GitHub noreply address. The user explicitly chose to keep that author email
on 2026-12-14; preserve the preference without asking again. Do not record the
actual email in public docs. Raw diagnostics and credentials remain excluded.
The older tracked `wyzar-usb.zip` was removed from the current branch and ignored
in pushed commit `264a7fe`; the local archive remains. Prior Git history still
contains the old archive. A bounded local review of its home/configuration text
files found no sensitive-data pattern matches; larger/binary files were excluded,
so this is not a claim that the historical image is free of private content.
Do not re-add generated images or rewrite shared history without explicit scope.
Workstation editor launch JSON configurations are also local-only and ignored;
their local copies are retained. Build instructions use a portable workspace
placeholder. Removing these paths from the published tree does not remove
earlier versions from shared Git history.

Networking selects QEMU RTL8139 or the experimental RTL8168GU physical backend
(masked XID `509` / MAC version 42; basic E470 manual acceptance is recorded below).
The initial backend/inventory milestone was pushed as `33bcb05` on `main`;
interrupt/recovery work was pushed as `24a499e`.
ABI 30 adds MSI/PIC worker notifications, bounded reset and S1/S3 stop/reconnect
hooks. The owner reported that the suggested E470 checks looked correct and
observed three successful recoveries after several runs. This is basic manual
acceptance; broader transfer/stress and repeated sleep testing remain pending.
ABI 31 implements the first TLS prerequisite: explicit saved RTC-to-UTC
confirmation and a hardware random-byte API, described in
[UTC and randomness](SECURE_PLATFORM.md). `time`, `time rtc <correction minutes>`
and `time clear` use syscall 241. UTC defaults unconfirmed; save atomically
replaces `/etc/time.cfg` before applying. Invalid profiles, RTC dates, stopped
clocks and backward jumps fail closed. This does not write CMOS or change tray/
filesystem offsets. Syscall 242 checks CPUID, prefers RDSEED or uses RDRAND,
bounds carry retries, detects simple stuck output and exposes no raw entropy
in diagnostics. Both APIs validate all user pages. The owner confirmed the
manual clock/reboot/persistence/Sleep-wake checks passed. The owner subsequently
confirmed basic HTTPS/UI operation on the physical E470; extended physical
entropy-health and transfer validation remain follow-ups.

`https.wiz` now provides native HTTPS Download: URL/path inputs, Browse, progress,
Cancel/Escape/close cleanup and Tab/Shift+Tab focus navigation. It uses the pinned
Mbed TLS 4.1.2 / TF-PSA-Crypto 1.1.2 userspace client, an 8 MiB reusable crypto
heap and the kernel entropy API to seed its maintained CTR-DRBG. Certificate
chain/time/hostname/IP-SAN verification is mandatory; UTC loss or a changed
profile generation rejects the connection. TLS 1.2/1.3 ECDHE/AES-GCM and RSA/ECDSA
certificates are supported; insecure bypasses, early data and resumption are off.
The exact 113-root public Mozilla/curl extract is embedded and checksum-pinned.
Source import and trust provenance live in `third_party/mbedtls/UPSTREAM.json`
and `assets/security/UPSTREAM.json`. `.gitattributes` preserves LF bytes on
Windows for these checksums. Runtime upstream files are unchanged and shipped
under the Apache-2.0 option, with license texts in the app package. Test keys,
ephemeral test CAs, private fixture apps/images and logs stay ignored; none are
embedded in the production app. See [HTTPS Download](HTTPS.md) for current limits.

The owner confirmed the refreshed downloader works on the physical E470 on
2026-12-14 (basic manual HTTPS/UI acceptance). Its dedicated `https` icon uses the existing
code-generated theme family: download arrow, tray and lock at all seven sizes.
Button focus uses a rounded ring only for keyboard navigation; mouse clicks
clear it and disabled buttons stay undecorated. Wi-Fi work is owner-authorized.
The E470 photo confirms Intel Dual Band Wireless-AC 8265: `8086:24fd`, subsystem
`8086:1130`, revision `88` (hex). Keep the photo outside the repository; retain
only these model-level identifiers. `src/net/iwl8265_probe.h` and
`src/drivers/iwl8265.h` implement the first narrowly matched boot wake/access
check. It masks PCI interrupt delivery and bus mastering, maps one CSR page,
requests NIC/clock access with bounded waits and restores host-owned/PCI state.
The owner confirmed the corrected probe passed on the physical E470: no error,
host/PCI state restored, radio enabled. `net wifi` reads the read-only RAM report
`/run/wifi.txt`; probe fields are a boot snapshot, not live after Sleep/wake.
Unknown identities are reported without hardware writes.
ABI 32 adds syscall 239 action 20, `NET_WIFI_FIRMWARE` (zero buffer/size), exposed
as `net wifi firmware`. This queues one INIT firmware boot per OS boot, with a
bounded parser, service-channel DMA and legacy RX ALIVE handling. A dedicated
worker runs with interrupts enabled; sleep is excluded during work and after an
unverified exposed-DMA shutdown. Firmware is stopped/reset after the ALIVE test,
PCI delivery/mastering disabled, and published DMA pages retained until reboot.
The owner confirmed INIT ALIVE/no error/DMA-disabled on the physical E470.
ABI 33 adds syscall 239 action 21, `NET_WIFI_NVM`, exposed as `net wifi nvm`.
It shares the one-attempt limit with the firmware-only test, boots INIT itself,
sets up command transport/paging and reads essential NVM sections with bounded,
read-only requests. The owner confirmed the full NVM checkpoint passed on the
physical E470 on 2026-12-14: INIT, paging, essential sections, hardware-section
presence, factory-address fallback, final metadata validation and verified DMA
shutdown. The optional MAC override was unavailable and fallback succeeded.
The parser processes firmware status before success-data validation; error
headers can retain a requested length without data. Initial optional-section
read errors select fallback; required-section errors, partial-read errors,
malformed success replies and timeouts still fail. Following upstream
iwm/iwlwifi, returned type is diagnostic only;
queue/index/opcode, offset, status and size bounds still match each serialized
read. Destination sections come from requests, never returned type values.
Bounded trailing transport bytes remain ignored; declared success bytes must
all be present. Error payloads never enter NVM section storage. Reports include only header
fields/rejection reason, optional error status and the address source.
The user authorized the remaining path through scanning and secure joining and
confirmed Canada and WPA2-Personal/AES-CCMP as the first target. Do not ask for
SSID/passphrase in chat. Baseline platform/HTTPS/NVM work and privacy cleanup
were pushed to main as `0d5aa9c`. Validated runtime and passive scanning were
pushed as `e3ba63a`. ABI 36 survey/grouping and ABI 37 management association
work are subsequent local changes. Runtime calibration, operational ALIVE,
paging/replay, private passive results and verified DMA shutdown passed on the
physical E470. The owner also confirmed the three-pass survey selected CA from
the actual firmware Wi-Fi location source, with matching firmware/NVM active
permission on channels 1–11 and 20 MHz support. The initial 5 GHz subset remains
restricted. AP Country IE observations never grant permission themselves.

On a fresh boot, `net wifi survey CA` performs three passive passes with distinct
UIDs and notification settling. `net wifi networks` in the same Terminal reads
process-owned RAM results. Compatible exact SSIDs are grouped for display, with
AP count and the strongest eligible 2.4 GHz candidate kept separately from the
strongest display row. No raw network identifiers enter metadata reports/files.
Unknown/hidden networks are not merged. These diagnostic jobs still share one
attempt per boot. Runtime pages are retained until reboot and cleared only after
verified stop; uncertain shutdown blocks Sleep and quarantines DMA.

ABI 37 adds `net wifi associate CA`, followed after about 15 seconds by
`net wifi networks` and `net wifi choose <number>` in the same Terminal.
Selection expires after 60 seconds; `net wifi stop` cancels it. A frozen private
snapshot is deliberately published while firmware remains running for this
trial. Only actual CA, joint NVM/FW VALID/ACTIVE/20 MHz, unrestricted channel
1–11 and supported PSK/CCMP candidates are eligible. The worker configures
MAC/PHY/binding/AP station/time event, sends open authentication and RSN
association, validates AP status/AID, then deauthenticates and verifies stop.
Physical association acceptance is pending. No EAPOL, keys or network data are
submitted; this does not establish a usable wireless link or change Ethernet.

`user/wifi/` supplies an isolated TF-PSA crypto configuration, PMK/PTK/MIC,
RFC 3394 unwrap, an initial WPA2 four-way state machine and software CCMP frame
adapter. Synthetic known-answer/simulated-AP/replay/key-install tests pass under
sanitizers. A private native QEMU probe passes and refuses missing hardware
entropy. Components are not connected to the radio yet. Next: accept management
association on hardware, connect the persistent owned service, local masked
credential prompt and rekey handling, then reuse IPv4/DHCP/DNS with explicit
interface/profile ownership and add Network Settings controls. Never request
SSID/password in chat. The ABI 37 ISO, existing USB and CRC-checked USB ZIP are
refreshed. Wi-Fi/security sanitizers, native build, package tests, syscall stack
budgets, all three QEMU network cases and stock ISO/USB boots pass. Exact boot
contents, public notices, production HTTPS and the saved +360 clock correction
were verified. Do not use FRESH=1 on the production USB image. The next required
measurement is the E470 association trial above; share metadata only.

The first physical ABI 37 association attempt completed MAC setup and binding
but failed the session-protection reply checks before any management TX. DMA
shutdown was verified. The report lacks the exact rejected reply field: generic
command-rejected is also used by local validation. The revised candidate accepts
acknowledgement status 0 or 1, rejects explicit error bits and still requires a
matching successful start notification before TX. It also validates MAC context
and reports reply size/flags/status/type/context/local rejection reason. Tests
include early/failed/missing starts and malformed/rejected acknowledgements.
The owner subsequently confirmed this candidate passed the full management
trial on the E470: session protection, authentication, association, all three
management TX completions, deauthentication and verified DMA shutdown. The
reply status is zero, confirming the compatibility difference. Record only
these sanitized technical results; raw reports and AP-specific data stay local.
The revised 25-case association model and complete Wi-Fi sanitizer suite pass,
as do the native build, syscall stack budgets and stock ISO/USB boots. Images
and CRC-checked USB ZIP are refreshed; exact contents, notices, HTTPS and +360
remain verified. No new public ABI is required. The supplied raw report stays
on the external drive and was not copied into the checkout.

ABI 38 now adds the local **Wi-Fi Setup** app (`wifi_check.wiz`, bundled with
its own seven-size icon and public crypto/protocol notices) and actions 29-33:
start a handshake trial, get private owner session information, RX/TX bounded
EAPOL and confirm completion after M4's controller acknowledgement. Credentials
never enter the command line, clipboard/history, kernel or files. A masked
8-63-byte ASCII editor clears deleted tails; PMK derivation precedes selection,
then the password/temporary PMK are erased. The owner app validates M3 MIC,
ANonce/replay/RSN/GTK, installs software CCMP contexts and confirms before M4.
The worker stays inside a five-second budget starting before the 5000-TU
protection event, then deauthenticates and verifies stop. It deliberately uses
temporary data reception plus strict kernel AP/channel/CRC/LLC/frame/EAPOL
filters; it does not promote a persistent associated MAC context or carry IP.

The 33 host association/EAPOL models, private queue/password-editor sanitizers,
real-crypto suite and native build/stack checks pass. The actual native app and
owner syscalls passed two independent synthetic-AP QEMU cases: Python verifies
M2/M4 MICs and wraps GTK; the bad-MIC case sends no M4, stops and clears secrets.
That fixture seeds only a disposable private session with the debugger; no
product backdoor or Intel RF emulation exists. The owner subsequently confirmed
the full WPA2 exchange, key-install confirmation, deauthentication and verified
DMA shutdown passed on the physical E470. Reproduce on fresh boot: Start -> Wi-Fi Setup -> Find networks,
select a permitted network, type its password locally, Check password. Complete
selection within 60 seconds. Expected: Password verified. Disconnected safely.
Read `net wifi` afterward for metadata only. Never ask for credentials in chat.
ABI 39 implements associated-MAC timing from a fresh trusted beacon, quota v2,
protection removal and a bounded encrypted DHCP/gateway-ARP trial. The app owns
CCMP keys; actions 34-39 carry owner/generation-bound Ethernet/ciphertext and
metadata. The kernel uses private instances of the existing Stack/Services,
preserving the saved Ethernet profile and public adapter selection. The data
phase allows 20 seconds, requires a conflict-checked lease and gateway ARP,
then deauthenticates and verifies DMA stop. Rekey aborts. Unsupported padded
legacy RX is counted separately and rejected. The physical E470 report confirms
the encrypted DHCP/gateway-ARP trial passed, including associated MAC/quota/
protection release, key-install confirmation and verified shutdown. Retain no
raw report or AP-specific values. Reproduce: fresh boot, Wi-Fi Setup -> Find networks -> select -> local password
-> Check Wi-Fi. Expected encrypted DHCP check passed/disconnected; check
metadata MAC/quota/protection yes, DHCP bound, flags 0f and DMA disabled.
Next: persistent service, rekey/lifecycle, explicit interface/profile ownership
and shared DHCP/DNS/HTTPS, then Settings UI. The owner explicitly requested
credential saving immediately after Network Settings integration, before the
broader reliability/hardware expansion stages. Include Connect automatically
and Forget network; establish credential storage/protection before saving.
The ABI 39 candidate passes 41 association models plus the private data/protocol
tests under sanitizers, real security/package tests, native CCMP owner-syscall
fixtures, stack budgets, three QEMU network configurations and stock ISO/USB
boots. Refreshed images/ZIP have exact boot/app contents and notices, no fixture
credentials or private probe programs, and preserve confirmed +360. Physical
encrypted DHCP/gateway-ARP acceptance is now recorded; persistent connection
and rekey support are the next milestone.
The final ABI 38 build and package/stack checks, all three QEMU network cases
and stock ISO/USB boots pass. ISO/USB and the CRC-checked ZIP are refreshed;
exact boot contents, Wi-Fi icons/public notices, HTTPS and +360 are verified.
No fixture app or synthetic AP credential is shipped. The local additions
review found only public license author emails and the loopback debugger
address. All subsequent work after `e3ba63a` remains local and uncommitted.

The first passive E470 attempt then failed at auxiliary ADD_STA 18 with a
firmware fault, before scan setup/RX; runtime still passed and final DMA stop
was verified. Corrected a definite protocol mismatch: STA_TYPE API bit 30 is
advertised by the pinned image independently of legacy RX. ADD_STA metadata
version 10 requires 48 bytes and AUX_ACTIVITY at byte 35; the old candidate
sent the 44-byte v7 form. The new candidate validates metadata, selects v10 or
legacy v7 from STA_TYPE, and adds auxiliary API/size/status diagnostics. Models
exercise both versions and reject mismatches. The owner subsequently confirmed
the corrected candidate passed passive scanning on the E470; secure joining remains
unimplemented and unvalidated.
The station-format candidate and USB ZIP are refreshed, with sanitizer and
same-step firmware-fault cleanup tests, offline layout checks, stack budgets,
stock ISO/USB boots and artifact/clock/notice checks passing. The accepted
fresh-boot flow is `net wifi scan CA`; do not run runtime first. The raw report
stays on the owner's external drive and is not imported into Git.
It classifies the agreed PSK/CCMP target without treating unsupported suites or
required protection as an open fallback; it does not authenticate or retain keys.
Reports contain metadata, protocol header diagnostics and an address-valid boolean; raw NVM,
MAC bytes and serials never enter reports/logs/files. Private DMA buffers are
cleared after verified shutdown; published pages remain retained until reboot.
Use the NVM command directly on a fresh boot, without running firmware first.
Unmodified public Intel firmware/license/provenance are pinned in
`third_party/iwl8265/`; the kernel embeds the verified bytes. Driver adaptations
retain BSD/ISC notices. Notices/provenance ship in both root types. Research and
raw photos stay ignored/outside the repository. See [Wi-Fi bring-up](WIFI.md).
The first physical probe was skipped as unsupported: an earlier photo
transcription incorrectly used revision `78`. The new clear report confirms
`88`; the exact match and test fixture are corrected. No PCI writes/CSR reads
were reached in that rejected attempt. The corrected probe subsequently passed.
Skipped reports now say restoration was unnecessary and registers
were not read; do not interpret the original zero values as hardware failure.

Browser direction: the owner accepted exploring an existing engine port and
wants webmail, YouTube and other video sites. Netflix is explicitly deferred;
DRM integration is not a prerequisite for the initial browser milestones.
Proposed order is stable Wi-Fi, automatic UTC synchronization, then browser
feasibility and staged compatibility tests. Cover embedded players, seeking,
audio, fullscreen and adaptive streaming; site compatibility remains to be
verified. Record modern JavaScript/webmail and streaming media as goals. See
[browser milestones](NEXT_STEPS.md#browser-direction). Wi-Fi remains the current
next implementation milestone; do not start a browser port during E470 testing.

The downloader handles fixed/chunked bodies and authenticated close framing,
caps files at 64 MiB, follows at most three absolute-HTTPS or root-path redirects,
and rejects ambiguous/truncated/compressed responses. New destinations only:
exclusive sibling temporary file, streaming, fsync/close then non-overwriting
rename. Cancellation/normal failures attempt cleanup; forced termination or
storage failure can leave a partial file. DNS and sockets stay nonblocking;
crypto operations and individual filesystem calls are synchronous. No cookies,
authentication, IPv6, proxy, resumable download, OCSP/CRL fetching or automatic
trust updates. The PEM extract does not include browser-specific root policy.

Saved QEMU UTC settings are image-local. See ignored
`.storage-test/local-image-settings.json`; preserve the current profile through
ordinary updates until `FRESH=1`, and never make it a universal kernel default.
The standard image was configured through the actual QEMU `time` command.
Diskless recovery starts unconfirmed; ISO boots using persistent USB root read
the saved profile. Make launch targets use `QEMU_CPU=max` to expose emulated
random instructions; a custom CPU without a source still rejects HTTPS.
The CPU change exposed a legacy `_usb_tsc_hz()` bug: querying unsupported basic
CPUID leaves (with no fixed subleaf) could alias XSAVE data and fabricate a tiny
frequency. That sped up/glitched the boot ring and immediately expired wallpaper
read deadlines. `arch/tsc_frequency.h` now gates leaf 0x15, uses subleaf zero,
validates the ratio and shares the verified boot calibration with driver/resource
deadlines. CPUID.16 CPU base MHz is not used as TSC frequency. The splash rebases
after calibration and reads/advances time inside IRQ exclusion, preventing stale
timestamps from underflowing after an interrupt renders a newer frame. Fractional
frame time is retained. Keep the TLS-capable QEMU CPU setting; the clock handling
is corrected. Sanitizer and qemu64/max single-/four-CPU boot regressions verify
wallpaper loading before the desktop, matching clock/animation intervals and
shell readiness. See [Testing](TESTING.md).
Host security/network/package checks and all four platform-security QEMU boots
pass, along with existing QEMU network/socket regressions. The dispatcher stays
at 1000/1024 stack bytes. USB/ISO artifacts were refreshed and verified locally;
tests use disposable images and do not change the owner's RTC confirmation.
Host HTTP/URL/format tests and native TLS certificate/HTTP/UI rejection tests
pass. See [Testing](TESTING.md).
Shared services support automatic DHCP with renewal/rebinding,
expiry/reacquisition and conflict probes, DNS A/CNAME resolution with a bounded
positive TTL cache, PID-owned bounded UDP endpoints, static IPv4/ARP, ICMP echo,
and a native socket API (ABI 27, syscall 240) with sixteen PID-owned descriptors, concurrent
TCP streams, listen/accept, partial nonblocking I/O, poll, half-close and transport
info. `src/net/tcp.h` has 16 KiB per-direction rings, bounded out-of-order data,
receive windows, Reno congestion control, RTT/RTO/retries, zero-window probes and
240-second TIME_WAIT. `user/native_socket.h` supplies C/C++ wrappers. The original
bounded single-request TCP client remains behind syscall 239 and the `net` shell
commands. `make run-network` selects the emulated adapter; DHCP runs on link-up.
Ping/TCP/HTTP/UDP commands accept hostnames, and `net resolve`/`net dhcp` provide
explicit controls. Original status/request ABI layouts stay compatible, with
new actions for details and UDP endpoints. The driver uses pinned
low-32-bit DMA and a bounded event/deadline worker, with no worker on unsupported NICs.
ASan/UBSan protocol tests and diskless QEMU checks cover 80 pings/TX reuse, TCP
bytes/FIN, shell HTTP, bad pointers/config, busy requests, link recovery and no-NIC
boot. Independent Ethernet-peer QEMU tests additionally cover UDP queue/handle
bounds, DHCP/DNS configuration and lease lifecycles, cache expiry/CNAMEs/error
replies, hostname commands and link recovery on a private 10.42.0.0/24 network.
Socket host tests cover wraparound, loss/reordering, fast retransmit, zero-window
reopening, FIN/TIME_WAIT, concurrent accepts, descriptor ownership and reaping.
Independent host TCP/UDP QEMU tests exercise three concurrent bidirectional
131117-byte streams with backpressure, a host-to-guest listener/30007-byte echo,
empty/truncated datagrams, invalid pointers/lengths and no-NIC errors.
Concurrent receive bursts use a wrapping 64 KiB RTL8139 RX ring (eighteen DMA
pages including TX), with bounded 64-packet draining and zero-overrun checks.
Dispatch remains within the 1024-byte stack budget (1000 bytes). See
[Networking](NETWORKING.md) for ABI, limits and next stages. Settings now has an
ABI 28 Network page: live Ethernet status, saved DHCP/static profiles through
NET_PROFILE_GET/SAVE, nonblocking ping/DNS diagnostics and keyboard/text controls.
`/etc/network.cfg` is read after root selection before DHCP starts. Save validates
the entire profile, reserves configuration, uses atomic VFS replacement without
holding the NIC IRQ lock, and applies only after success. RAM recovery reports
session-only persistence. Malformed files fall back to DHCP with a visible flag.
Three-boot QEMU tests cover actual Settings static/DHCP saves, restored static
addressing without premature DHCP, busy/save failure preservation, malformed-file
fallback and no-NIC editing. Host tests cover compact layout, external changes
preserving drafts, keyboard editing and async diagnostics. Settings declares
ABI 28; apps using only sockets remain ABI 27. Broader physical stress testing,
DNS TCP fallback and extended physical entropy-health/transfer validation remain pending. Basic E470 HTTPS/UI operation is owner-confirmed. Native socket handles are separate
from VFS descriptors and are not inherited/shared; TCP bind ports 49152+ remain
reserved for the original diagnostic client.

Hardware validation targets: ThinkPad E470 first, plus Surface Laptop 1, Surface
Laptop 4, MSI B850 Plus Gaming WiFi motherboard and Acer Nitro 5 AN517-54.
The order of additional machines is not fixed. See
[Hardware targets](HARDWARE_TARGETS.md). Match drivers to captured PCI/USB device
IDs and revisions across machines; include USB/dock Ethernet for the Surfaces.
Manufacturer specs are candidate evidence, not an inventory of the owner's
installed adapters. The E470 Ethernet model identity is confirmed below; do not
substitute an inventory from the machine hosting this workspace.

Active E470 networking work, 2026-12-14: confirmed Ethernet model identity
`PCI\VEN_10EC&DEV_8168&SUBSYS_505B17AA&REV_10` (PCI revision `0x10`). The matching
class IDs are `020000`/`0200`; these are compatible IDs for the same controller.
The pushed baseline adds ABI 29 read-only PCI network inventory (`NET_DEVICE_GET`),
bounded capability walking, live adapter diagnostics (`NET_ADAPTER_GET`) and
`net devices [report path]`. The report includes captured PCI configuration plus
the latest driver's XID, PHY ID, initialization failure stage and counters.

The RTL8168GU backend is implemented in `src/net/rtl8168.h` with kernel PCI/DMA
integration in `src/drivers/rtl8168.h`. It gates PCI `10ec:8168` by the runtime
MAC signature, activates only masked XID `509` / version 42, and leaves other
signatures inactive. It uses bounded worker service, a low-32-bit 82-page DMA allocation,
128 RX / 32 TX descriptors and 2048-byte buffers, with 64-frame RX budgets,
ownership barriers and TX padding. Firmware interrupt routes are disabled before
the OS installs MSI/PIC delivery; endpoint ASPM/CLKREQ and EEE remain disabled.
PHY autonegotiation advertises 10/100 half/full and 1000 full.
DHCP/DNS, socket ownership/TCP and saved profiles remain shared with RTL8139.
Published DMA is pinned; failed/fatal paths disable bus mastering. The controller
uses constant initialization because this kernel does not run C++ constructors.
It uses ROM PHY firmware: external Realtek PHY firmware loading and other XIDs
remain pending. The new event worker masks/flushes the NIC in a short ISR, sends
EOI through the common dispatcher, and processes protocols/rearms only in its
task. LAPIC device vectors 80–87 are reserved and never reused while MSI may be
in flight; destinations above 255, missing APIC support or failed routing retain
polling. MSI-X and interrupt remapping remain pending. Unclaimed/shared INTx or
watchdog events with no interrupt progress cause bounded polling fallback.

`NET_RUNTIME_GET` returns interrupt/recovery counters without changing the ABI 29
structures. `NET_RESET`/`net reset` queue a reconnect with the current profile;
existing TCP streams fail and must be reopened. Fatal PCI/device errors receive
at most three automatic retries with backoff. Reset waits run outside the NIC
IRQ lock with IRQs enabled; pinned DMA is reused only after reset completes and
device/MAC identity is checked. Failed reset cannot recycle DMA or replace the
expected MAC. S1/S3 hooks disable notifications/DMA before sleep and queue D0/BAR
restore, reset, IRQ rearming and profile application afterward. Actual E470
extended firmware S3 validation, D3 power policy, wake-on-LAN and descriptor-stall
recovery remain pending. Basic owner checks looked correct; raw diagnostics stay
local under the privacy requirement above.

The kernel/shell rebuild, complete ASan/UBSan network suite and stack check pass
(dispatch 1000 bytes of 1024). RTL8168 mock-MMIO tests cover initialization and
failure timeouts, BAR/XID gates, PHY advertisement, DMA ownership, TX/RX wrap,
backpressure, error rejection, shared-stack ARP replies, link loss and fatal
events. The full four-script QEMU network suite passes; the final revision also
passes RTL8139/no-NIC/unsupported-E1000 inventory and diagnostic ABI checks plus
the constant-initialization assertion. Evidence:
`.storage-test/e470-rtl8168-{build,host,stack,qemu,final-qemu}.log`.
The ordinary USB/ISO have been refreshed, preserving user data/settings; image
content/boot verification is recorded in `.storage-test/e470-rtl8168-artifacts.log`.
Package compatibility checks passed during the ABI 29 interruption audit in
`.storage-test/e470-resume-wiz.log`. That baseline was pushed as `33bcb05`.
The new IRQ/reset stage has host tests for MSI layout/masking/readback, routing
failure gates, interrupt health/fallback, bounded retry and DMA/MAC preservation.
`qemu_network_irq_test.py` uses a private EDU PCI device/kernel: one/four CPUs
each deliver 64 actual MSIs and blocked-worker wakes, then park/reconnect the
RTL8139 with unchanged DMA and DHCP reacquisition. Production images contain no
test backend. Evidence for this stage is in `.storage-test/network-irq-*.log`.
The owner accepted the basic manual checks and requested publication of this stage.
The completed full network regression target, sanitizer suite, package checks
and stack budget pass for this stage. Normal USB/ISO are refreshed with data and
settings preserved; `.storage-test/network-irq-artifacts.log` checks boot-content
equality and boots both stock images (USB uses a disposable copy). Final targeted
MSI/park/reset checks are in `network-irq-resume-final.log` and
`network-irq-reset-final.log`. Recovery suppresses PCI interrupt delivery without
reading old MAC MMIO before restoring BARs; parked-device IRQ/rearm paths do not
touch potentially stale mappings.

Sanitized physical result: E470 initialization succeeded with XID `509`, MAC
version 42 and a 1000 Mbps full-duplex link; the report recorded no RX/TX error
events or initialization timeouts. The raw report remains outside Git. It does
not establish DHCP, gateway ping, DNS, TCP transfers, reconnect or cold/warm-boot
acceptance; those are the next physical checks. QEMU does not emulate this MAC;
do not describe host/mock or RTL8139 checks as physical RTL8168 acceptance. See
[Networking](NETWORKING.md#e470-wired-ethernet-validation).

Owner confirmed Network Settings behavior and appearance on 2026-12-14 and
requested OS-wide Tab/Shift+Tab navigation. This is a planned shared-control/focus
task across native apps, dialogs and desktop controls; Network Settings is the
starting example. Include visible focus, activation, disabled/hidden controls and
modal focus restoration while preserving editor/terminal Tab behavior. Track it
in [Next steps](NEXT_STEPS.md), rather than limiting future work to one window.

Selection tearing fix: Screenshot no longer paints strip repairs into its
visible fullscreen bitmap. ABI 26 adds `SNIP_SET_SELECTION`: an owned Screenshot
overlay publishes validated 32-byte immutable rectangle/hint metadata. The
compositor snapshots it with IRQ exclusion, repairs previous/new perimeters and
tracks it per scanout. CPU scene spans include the complete next outline; Intel
draws the hidden scanout before the existing vblank flip. Direct GPU selection
uses ink-only writes after old-overlay scene repair, bypassing cursor-save and
never reading a stale retained master. No extra image allocation/copy per move.
Screenshot's manifest and packer/kernel ABI are 26; other allocation apps stay
25. Host overlay checks include every write, stale-master poisoning and bounded
4K perimeter work. Logs: `.storage-test/snip-atomic-{host,gpu,wiz,build,qemu}.log`.
Physical laptop frame pacing still needs validation.
The full native Settings/Screenshot QEMU suite passes, including pixel-exact
reverse/shrink/hint-crossing/expand frames, crop/save/cancel and wallpaper reboot
persistence. Three 1080p capture/maximize/restore/close cycles each return to the
same 68,784,128-byte PMM total as boot, with no capture allocation or retired
window/surface left. Evidence: `.storage-test/snip-atomic-close-memory.log`.
Sanitized resize/overlay/desktop tests, GPU/render/video tests, package tests,
app memory budgets and syscall stack checks pass (dispatch remains 968 bytes).
Main USB/ISO are rebuilt with user data preserved; package/kernel/content
verification passes. This checkpoint includes the source, tests and rebuilt
tracked boot artifacts; the USB image remains local under the existing ignore rule.

Current work: Win+Shift+S uses a centered, light/dark plus pointer through the
existing cached software sprite and prebuilt Intel cursor atlas (9 images,
including transparent). No overlay repaints/allocations on pointer movement.
Video Player hardware-close growth: lazy video decode/presentation buffers were
session-pinned. Runtime allocations now own physical spans; process departure
requests deferred collection and retires user tokens even if VCS lock is busy.
At a safe frame boundary after video service, collection requires the VCS lock,
no ticket/prediction owner, VCS stop/disable, RCS fence/context/saved-HEAD proof,
free presentation jobs and zero surface token/PID/reader holds. One pair or
decode surface returns per frame, after GPU unbinding/epoch invalidation; pairs
remap together if a producer restarts. Boot pair 0, decode slots 1/15 and every
uncertain/failure DMA allocation remain pinned. This supersedes earlier pinned
runtime-video notes. GPU host tests exercise 600 frames, repeated close/reopen,
restart amid collection, unmap failure, lock/readers/busy engines and boot pins.
Four CPU-only active 720p/audio close cycles plateau at 70.69 MiB (first-use
shared heap/DMA capacity); owners/retirement queues clear and private ~40.8 MiB
heaps return. Logs: `.storage-test/playback-memory-{before,after}.log/json`,
`playback-retirement-*-host.log`. The app lifecycle audit covers all 14 bundled
GUI/helper/console paths with real file/playback/capture workloads. Its helper
must use SYS_LAUNCH=213 for no document, SYS_OPEN_WITH=216 for a real document;
passing an empty string as a document resolves to `/` and breaks Doom. Console
title is `Console - bundle_demo.wiz`. This work is included in the current checkpoint.
Shared allocator audit also found non-coalescing free spans and dropped short
region tails. `pmm_return_extent` now sorts/coalesces physical neighbors, and
contiguous allocation returns unused region tails before advancing. The real
PMM test failed against the old code, then passed exact tail/holes, both-neighbor
joins and 128 native small/expand/close shapes without consuming new bump RAM.
Concurrent allocator, heap/boot reclamation and GPU tests pass. Final USB/ISO
include this change; all-app lifecycle checks are repeated on this final build.
Native crosshair/Settings/Screenshot tests pass: hotspot plus pixels on all four
arms, 2,621 changed pixels for the selection drag, exact undimmed PNG crop,
cancellation, wallpaper apply/reset and reboot persistence. Logs:
`.storage-test/crosshair-desktop-qemu.log`, `extent-reuse-{before,after}.log`.
Final two-cycle 14-app audit passes on the coalescing allocator: unadjusted PMM
68.77 -> 69.02 MiB. Exact physical inventories prove all 64 added pages belong
to the open Terminal's scrollback (native heap 64 -> 128 -> 320 KiB, capacity
16 -> 32 -> 64 rows). Zero newly retained pages belong to closed apps/other
owners. Do not misdiagnose the launch harness's live console history as an app
leak. `qemu_app_lifecycle_test.py --cycles 2 --physical` records inventories,
Terminal heap and verifies net new pages against the Terminal's owned page
tables. `.storage-test/app-physical-ownership-check.log` checks the observed
records; `.storage-test/terminal-owned-pages.json` is its captured live owner.
`qemu_physical_lifetime_probe.py` uses a shared /tmp RAM backend (removed on exit),
and both direct and document-launch three-cycle editor runs return the exact
original physical page set, including idle. Avoid huge QMP memsave dumps on
NTFS: use the shared backend; free-list pages may be above the PMM bump mark.
Final USB/ISO package/kernel/content checks and 968-byte syscall stack check
pass. Hardware E470 repeated video close/reopen remains the owner's next check.

New hardware report: Screenshot capture/close retained 23–33 MiB; maximizing
added temporary RAM and the preview remained small. CPU publication snapshots
now own physical page spans, freed at existing retirement boundaries, instead
of retaining image-sized kmalloc arenas. Intel upload staging now tracks page
ownership; growth remaps before freeing old pages, and source retirement marks
matching copies for frame-boundary collection. Reclaim requires prior fence +
schedule-out success, idle engine, matching saved ring HEAD, and no quarantine.
Leaves are cleared before free; next submission invalidates the TLB. Context,
ring, scanout, video and recovery buffers remain pinned. Partial map/unmap or
submission failure retains pages. Screenshot preview now fits its available
viewport; resize backing prepares in 256 KiB steps and resamples <=16K pixels /
four rows per step, keeping source/export pixels intact. This supersedes the
older no-upload-eviction statements below. Three 1080p CPU-only cycles now return
to exactly the 67.59 MiB boot PMM total after capture/select/maximize/restore/close;
preview grows 632x356 -> 1447x814 with source/cache/canvas pixel checks. Live heap
adds 12,320 bytes of UI metadata, no extra PMM reservation. Sanitized 4K capture
and preview, GPU upload ownership/quarantine, capture/PMM/heap/compositor checks
pass. Main USB/ISO are rebuilt preserving user data; package/content/kernel
byte checks pass and syscall stack is 968 bytes (limit 1024). Evidence:
`.storage-test/screenshot-retire-*`, `screenshot-preview-host.log`, and
`screenshot-memory-three-cycles.json`. Publication growth rechecks quarantine
and the retired-frame stamp after page-zeroing gate handoffs, before touching
the previous allocation. The final build's additional smoke cycle also returns
to 67.59 MiB (`screenshot-retire-final-qemu.log`). Native Settings/Screenshot
capture/save/exact crop, cancellation, wallpaper apply/default reset and reboot
persistence all pass (`screenshot-retire-desktop-qemu.log`). Hardware validation
is still needed.

Screenshot close RAM: its capture image was released logically, but kmalloc
left an approximately 8 MiB free arena counted in PMM use after close. Snapshot
backing now owns an explicit physical page range, returned on successful release;
failed/in-flight DMA remains pinned. Window/overlay retirement returns complete
physical ranges after the existing surface-epoch invalidation and quarantine
guard, preserving contiguous reuse and avoiding per-page close work. There is
no runtime heap trim or GPU cache eviction. CPU-only 1080p three-cycle capture/
region/close test: 67.57 MiB boot, 69.08 MiB closed each cycle, versus 75.52 MiB
closed previously. Capture owner/pages and retirement queues are zero. Evidence:
`.storage-test/screenshot-memory-after.log` and `screenshot-memory-current.json`.
Host physical allocation, desktop capture/ownership/pinning and GPU render/
compositor regression checks pass. Intel cached upload buffers retain their
existing pinned lifetime; hardware close-time RAM can differ.
The native Settings/Screenshot apply/save/crop/cancel/reset/reboot suite also
passes after this change. Main USB/ISO are rebuilt with user data preserved;
all migrated packages, console, kernel and bundled-content byte checks pass.

Shared app memory now uses `user/native_memory.h`: reusable coalescing heaps
and bounded typed buffers backed explicitly by ABI 25. Settings/Image Viewer
keep their 48 MiB image limits; Explorer backs its 24 MiB slab pool on demand.
Screenshot defers display-sized pixels and preview, preparing at most 256 KiB
per work step while retaining the kernel snapshot and immediate Escape routing.
Preparation cancellation releases capture; display growth is checked before
reading into prepared storage. Undo snapshots/layout, ZIP creation/directory/row
tables and console scrollback are lazy too. Doom selects the growing runtime
with its existing 24 MiB limit. Reusable capacity persists until process exit;
GPU-owned resources and compositor retirement are unchanged.
See [Application memory](APP_MEMORY.md) for all before/after data+BSS figures.
`make test-app-memory` guards every bundled app/console and ABI declarations.
Host image/capture, editor/layout, Explorer/selection/transfer, archive/ZIP,
console and Doom checks pass. Two private 1080p QEMU launch/close cycles for
six desktop apps pass: 8.47–11.40 MiB launch deltas including window/loader
costs, no empty image/capture/list heaps, and 64 KiB initial Notepad layout.
Evidence: `.storage-test/apps-memory-current.json`, `app-memory-audit.json`,
and `apps-lazy-*` logs. Main USB preserves files/settings. Initial boot/video
fixes were pushed as `776d179` before this migration; migration work is local.
Native Settings/Screenshot capture/save/overlay/reset/reboot and Doom
gameplay/audio/save/load/relaunch pass. Image Viewer PNG/JPEG/failure/resize,
Start caching and three small-image launch/close cycles pass: 4,640 KiB per
cycle and zero residual PMM allocation relative to the warmed baseline. Its
test now uses the current USB image, waits for asynchronous catalog publication,
and checks lazy allocation instead of requiring the former 48 MiB arena.
Native two-process Explorer copy/cut/paste, Ctrl/Shift drag/drop, Escape cancel
and clipboard survival after source closure pass with the lazy slab pool.

Video Player empty-launch memory uses ABI 25: syscall 238 explicitly commits
private zeroed pages in a bounded 192 MiB user arena, refuses existing mappings,
and marks pages process-owned for normal exit cleanup. Both Video Player and
Doom select the growing runtime variant. Video Player runtime growth
is 64 KiB, capped at 160 MiB including the previously separate cache/YUV/RGBA
workspace. Source dimensions size picture storage before queue use; steady
frames reuse it. NV12 readback scratch is lazy. Stop/EOF retain reusable storage;
process exit returns it. BSS fell 166.4 -> 16.9 MiB; FFmpeg transform tables
remain eager. Cold 1080p CPU-only QEMU: 68.59 MiB boot -> 98.71 MiB empty player
-> 71.43 MiB closed; a second launch/close repeats those totals with zero empty
runtime/cache/RGBA allocation. Evidence: `.storage-test/video-memory-current.json`
and `tests/qemu_video_memory_test.py`. Full host video/decode/reference/audio,
scheduling/fallback, arena ownership, package and fixed-runtime checks pass.
Native two-CPU QEMU 720p playback, pause/retained picture, maximize/resize,
fullscreen/controls and audio exit cleanup pass. Main USB packages and ISO
kernel are rebuilt with files/settings preserved; stack dispatch remains
952 bytes. See `.storage-test/player-memory-*` logs.
Physical Intel first-play startup and frame pacing still need owner testing.

Boot memory: recovery retirement now returns whole unused heap pages to the
PMM once, retaining about 4 MiB of free heap. Returned extents support contiguous
growth as well as page allocations. Cold 1080p CPU-only QEMU boot fell from
131.95 to 68.74 MiB; live heap remains 49.75 MiB. Evidence is
`.storage-test/boot-memory-current.json`; `tests/qemu_boot_memory_test.py`
reproduces the measurement on a private USB clone. Fallback boots retain recovery.
Intel video now backs only two of sixteen decode surfaces and one of four
presentation pairs at boot, preserving the original VCS prediction and RCS
readback checks. The remaining buffers defer about 76 MiB until first use.
Producer clearing hands off the kernel gate in 64 KiB chunks; the compositor
allocates no buffers/page tables. Pre-reserved PPGTT structure receives leaf
mappings at first draw. All GPU-referenced allocations remain pinned, including
on failure; scanouts/recovery/context lifetimes and reset rules are preserved.
Host allocator/GPU tests and the full QEMU Settings/Screenshot apply, capture,
reboot and default-reset suite pass after reclamation. Main USB files/settings
are preserved; kernel/packages/uACPI/Freedoom verification and the 952-byte
syscall stack check pass. Physical E470 first playback, seek/fullscreen,
steady frame pacing and CPU behavior remain to be tested. See
[Boot memory testing](TESTING.md#boot-memory) and [Video Player](VIDEO_PLAYER.md).

Win+Shift+S now starts a dimmed desktop selection overlay (ABI 24), whereas
Print Screen opens/focuses Screenshot. One capture excludes the tool; original
pixels are retained for saving. Hidden creation avoids blank-window flashes;
dim preparation and perimeter-only drag repairs are limited to 16,384 pixels
per step. The overlay uses partial damage, no full bitmap publication per move,
and no continuous recapture/encoding. Release returns the crop to Screenshot;
Escape/right-click/focus loss cancel. Capture/preparation Escape is routed to
the hidden owner. See [Desktop tools](DESKTOP_TOOLS.md). Check evidence under
`.storage-test/snip-overlay-*`; actual Intel frame pacing still needs hardware
validation. The main USB image is updated with saved files/settings preserved.
Host sanitizer checks include exact 4K outline repairs capped at 16K pixels per
step, hidden capture lifetime, crop acceptance and Escape/focus-loss cleanup.
QEMU verifies shortcut startup/reuse, cancellation, undimmed crop equality and
only 2,656 changed pixels during the tested 1280x800 drag (including cursor).
The full reboot/default-reset suite passed during integration; the final
overlay-focused run and image/package/Freedoom verification pass. Syscall
dispatch uses 952 stack bytes (budget 1024).

Screenshot shortcuts use the existing desktop launcher queue; Win+Shift+S
requests selection from the chosen process. Settings adds Reset to default: bounded
WRAW loading/conversion and wallpaper upload restore `/share/wall.raw` with
Stretch and persist it. Screenshot's Full image button is renamed Clear region.
The base image was freshly built at the owner's request before the overlay;
subsequent overlay builds preserve its files/settings. Earlier checks/logs use
`.storage-test/desktop-shortcut-reset-*`.
Sanitizer checks cover reset/save failure and restored pixels. QEMU passes both
shortcuts (including Print Screen with clipboard history open), singleton reuse,
desktop/region PNGs, and custom/default wallpaper restoration across reboots.
The final fresh image and ISO pass current-package/kernel and retained
Freedoom/license verification. Shortcut handling runs before popup key routing
in both HID dispatch and the shared window dispatcher.

Settings presentation now uses a sidebar, card layout, selected placement
segments and primary Apply action, opening on Wallpaper. Sound adds a draggable
volume slider alongside steps/mute. Shared layout geometry owns drawing/hit
tests; previews retain bounded preparation and caching. Default client size is
860x660, minimum 720x560. Host checks include navigation, mode hit tests, resize
and clamped volume dragging. Evidence: `.storage-test/settings-redesign-host.log`,
`settings-redesign-build.log`, `settings-redesign-qemu.log` and
`settings-redesign-wallpaper.png` / `settings-redesign-sound.png`.
Host and real QEMU wallpaper/screenshot/reboot checks pass. After the owner
closed QEMU, the main `wyzar-usb.img` was refreshed with the redesigned Settings;
saved files/settings/wallpaper were preserved. Main-image package verification
passes (`settings-main-usb-update.log`, `settings-main-usb-verify.log`). The
temporary `wyzar-usb-settings.img` was deleted at the owner's request.

Wallpaper settings use ABI 23; Screenshot uses ABI 24, extending syscall 237. Settings previews
PNG/JPEG Fill/Fit/Stretch/Center and uploads a prepared screen bitmap in bounded
slices; an atomic config write precedes publication at a compositor boundary.
Explorer opens the preview through Set as wallpaper. Screenshot temporarily
hides itself, snapshots the completed scene before cursor overlays (BCS copy
on supported Intel, one RAM copy otherwise), then reads/encodes outside rendering.
The frozen preview supports region selection. PNG uses 8 KiB compression steps,
2 ms sleeps, buffered writes and atomic publication with cancellation. Both
apps cache previews and sleep while idle. See [Desktop tools](DESKTOP_TOOLS.md)
for bounds, verification and hardware responsiveness checks; no zero-CPU or
physical Intel timing guarantee is claimed from host/QEMU tests.
Sanitizer tests and independent PNG pixel/CRC/zlib checks pass, as do the
Explorer/Image Viewer regressions and the syscall stack budget. Real QEMU UI
checks pass wallpaper apply, persistent Fit after reboot, full/region PNG save
and screenshot-window exclusion. Evidence: `.storage-test/desktop-capture-host.log`,
`desktop-capture-stack.log`, `desktop-capture-qemu.log`,
`desktop-explorer-regression.log`, `desktop-image-regression.log` and captures
`desktop-wallpaper-applied.ppm`, `desktop-screenshot-preview.ppm`.

Owner approved the current battery artwork and vertical alignment. The artwork
now shifts toward the speaker by taskbar height / 15 (4 px at 60 px), retaining
the existing click target. The battery popup uses the shared CPU raster/cache
path, including during retained GPU desktop composition. Spacing checks:
`.storage-test/battery-spacing-host.log`, `battery-spacing-build.log`,
`battery-spacing-qemu.log`; capture `battery-spacing-tray.png`.

Battery vertical alignment now centres the visible body (logical Y=10..27)
against the tray/speaker centre, rather than centring the canvas that includes
the plug/bolt above the roof. Raster bounds tests check centring within one
pixel at all covered taskbar scales, while keeping the full artwork in bounds.
Host checks and native QEMU charging/idle/low-battery tray captures pass; ISO
and USB images rebuilt and package verification passes. Logs:
`.storage-test/battery-centred-host.log`, `battery-centred-qemu.log` and
`battery-centred-build.log`; capture `battery-centred-tray.png`.

Latest battery-icon adjustment lowers the plug body into the battery's top-left
roof/fill and reduces the artwork from 48x35 to 40x27 at a 60-pixel taskbar.
The body is shallower, with a small clearance around the inset plug for contrast.
The remaining fill still spans the full interior height. Host tests cover the
inset and reduced bounds across taskbar scales.
The targeted QEMU tray smoke passes charging, plugged-in idle and low battery;
capture `.storage-test/battery-compact-tray.png`. ISO/USB rebuild and retained
Freedoom/license/kernel verification pass. Logs:
`.storage-test/battery-compact-host.log`, `battery-compact-qemu.log` and
`battery-compact-build.log`.

Owner approved the latest battery-icon preview for implementation: full-height
interior fill, an upright plug head low at the top-left with the battery wall
forming its wire, and a green bolt crossing the top centre during charging.
Native antialiased geometry now implements this layout at small and large
taskbar sizes. The plug remains visible on AC while charging; low charge uses
amber fill with a neutral outline. The charging/readout backend is unchanged.
Battery host graphics/policy tests and the full QEMU battery/tray regression
pass. ISO and USB images were rebuilt with Freedoom retained; kernel staging
and USB/initrd license/data verification pass. Logs:
`.storage-test/battery-approved-host.log`, `battery-approved-qemu.log` and
`battery-approved-build.log`. Actual charging-state capture:
`.storage-test/battery-approved-charging.png`.

Latest owner report: plug glyph obscured the charge bar; E470 held at 98% and
showed discharging with AC. Windows comparison reports plugged in, not charging.
Lenovo's E470 manual documents a 95% charging-restart threshold; the 98% hold is
consistent with that behavior, but Wyzar raw rate has not been provided. Icon
symbols now sit outside an uninterrupted fill bar. Confirmed AC plus a zero-rate
discharge flag is shown as Not charging; real or unknown-rate discharge remains
visible and raw bits are preserved. AC transitions refresh metadata, and AC is
checked before/after each sample. Reports include raw rate, voltages, and the
interpreted status. See [Battery](BATTERY.md) for evidence and physical checks.
Host and QEMU checks pass, including 98%/zero-rate discharge on AC becoming Not
charging, positive discharge remaining visible, and a synthetic charge state
below 95%. These are emulator status tests, not a physical charge-cycle result.
Logs: `.storage-test/battery-charge-host.log` and `battery-charge-qemu.log`.

Owner boot log shows the first battery failure is an EC hardware timeout in
E470 `GBIF`/`_BIF`, followed by repeated invalid-argument errors from the latched
controller failure. The EC wait now checks hardware readiness after every wake
before applying its deadline, including long scheduling delays during startup.
Genuine failures stop battery firmware queries and publish failed address/status
in `/run/battery.txt`. Host tests simulate a 30-ms descheduling delay with both
a ready and an unready controller. Hardware recovery still needs a fresh boot.

Battery follow-up addresses the owner's stretched icon, unclear charging state
and periodic service CPU spikes. The tray now uses uniformly scaled horizontal
artwork with charging-bolt and AC-idle plug states. Static ACPI battery data is
cached, slow EC handshakes sleep, the clock reuses calibrated TSC frequency,
and routine status updates only damage the tray/popup. `/run/battery.txt` adds
sample CPU/wall time and metadata/EC counters for the physical retest.

Laptop battery status now has a backend-neutral pack/snapshot model, pinned
uACPI AML interpreter, standard ACPI battery/AC polling, EC `_CRS` byte transport,
tray popup and low/critical warnings. Reads run outside rendering and share EC
ownership with E470 audio/Fn. `/run/battery.txt` records raw values in RAM.
Physical testing remains pending: E470 first, Acer Nitro 5 AN517-54 and Dell next.
This is a polling SCI integration, with no general EC/GPE event delivery or
unrelated device `_INI` initialization. See [Battery](BATTERY.md) for limitations
and tests. Future SAM/SSAM battery/AC should feed this same model and tray.
Automated battery/EC-audio sanitizer tests and syscall stack checks pass. QEMU
passes real AML charge/AC changes, `_BIF` fallback, stable estimates, tray input,
warning latching, malformed status and removal/reinsertion. Logs:
`.storage-test/battery-checks.log` and `.storage-test/battery-qemu.log`.

E470 VCS0 boot tests passed on hardware through 720p/1080p IDR and three
P-skip frames. Baseline 1080p30 completed in real time with all 240
pictures published from Kingston storage. Retest with the new adaptive
buffering, FAT cursor and render scheduling. High 1080p60 with split collection
published all 600 frames with 598 GPU frames, zero fallback and 4 ms peak
lag. CPU usage increased. Retest nonblocking collection with the same clip
and check player_cpu_permille, vcs_wait_ms, published and vcs_fallback. Check startup_ms,
startup_bytes, published, vcs_frames, vcs_verified_mask and vcs_fallback
in /home/video-status.txt. See [Video Player](VIDEO_PLAYER.md#automatic-intel-decoding).
The first RCS conversion run completed 562 draws but had 1,323 busy
submissions and fell back to software decoding after 119 GPU pictures.
Retest direct GPU window snapshots and the capacity check on E470. Compare
rcs_completed, rcs_busy, vcs_frames, vcs_fallback and frame gaps at EOF.
Keep the native H.264 hook in libavcodec/h264dec.c when refreshing FFmpeg.

Latest follow-up removes Doom's mouse-capture instruction bar from gameplay;
click/Escape capture behavior is unchanged and documented in the package.
The existing native Doom regression passes gameplay, capture/Escape/focus loss,
save/load, audible PCM and close/relaunch with the bar removed. Screenshot:
`.storage-test/doom-play.png`; log: `.storage-test/doom-no-banner-qemu.log`.

Latest owner retest: Video Player's resizing, quality, redesigned UI and
fullscreen are reported "Flawless" on the ThinkPad. Owner requested pushing
all current work. The software-decoder limit remains 1920x1080 H.264/AAC;
larger file sizes stream through bounded caches, subject to metadata limits.

Owner now confirms smooth external-drive MP4 playback after the continuity fix.
Latest work addresses the reported blurry scaled UI, pixelated maximized video
and missing fullscreen: native resize, source-resolution YUV queues/conversion,
SSE2 bilinear display scaling, a redesigned player UI and ABI 22 syscall 233
for owned fullscreen windows. F/F11/button/double-click toggles; Escape restores
previous bounds/maximization. Controls and pointer auto-hide while playing.
QEMU UI coverage passes resizing, source retention, fullscreen chrome/taskbar
removal, restoration, controls visibility and cleanup; owner hardware retest passes.
Source-detail rendering plus concurrent Music Player exceeds QEMU's startup
AV-lag threshold at 480p/720p60 (253/473 ms), with zero app audio starvation.
A 480p settling retry also falls behind. Do not claim these workloads passed;
larger-source throughput still needs separate hardware measurements.
CPU scanout now respects the overlay cursor-hide snapshot as the GPU path does.
Final host video/scaler/decoder/schedule tests and syscall-stack checks pass;
native UI tests include actual scanout cursor removal. ISO and USB image were
rebuilt with Freedoom retained; package verification and byte-identical ext4
Video Player installation pass. Logs: `.storage-test/video-host-ui.log`,
`video-stack-ui.log`, `video-ui-qemu.log`, `video-ui-build.log`.

Previous owner report: MP4 audio occasionally cuts and video repeatedly freezes
then jumps on ThinkPad, using an external-drive YouTube 720p (probably 60 fps)
clip. The player now has independent audio/video demux cursors, a shared 512 KiB
cache, 16 KiB underlying reads with audio-worker yields and cooperative queued
presentation, ~250 ms startup / 300 ms steady audio buffering, first-picture
prebuffering, a 60 Hz publish limit, SSE2 decoding/conversion and codec-level
non-reference skipping when behind. Future pictures are never overwritten to
find sound. AVX remains disabled because the OS uses FXSAVE. NASM is now a build
dependency; the current workspace caches it at `.storage-test/tools/nasm`.
Host tests cover exact SIMD pixels, independent streams and the real player
loop with repeated 100 ms stalls and no starvation. A two-vCPU native 720p60 run
(separate compositor, as on hardware) passes controls/continuity with zero audio
starvation and a 75 ms maximum steady publish gap. Single-vCPU TCG cannot
establish 720p60 throughput. The owner confirms the continuity fix. Stop/EOF/close write
`/home/video-status.txt`; no diagnostic writes run during playback or pause.

Latest work adds owner-scoped relative pointer capture (ABI 21, syscall 232).
Doom captures on a level click; Escape, focus loss and desktop popups release.
Raw cumulative counts bypass desktop clamping; clock/input reads cannot consume
them. Full QEMU gameplay/audio/save/relaunch passes capture, 1,920 counts with
a stationary desktop pointer, Escape, recapture and desktop-menu release.

Native Video Player is installed as `/bin/video_player.wiz`, opens `.mp4` through
Explorer/common tool routing, and has a picker, pause, seeking, volume/mute and
replay. It uses a pinned FFmpeg 7.1.6 H.264/AAC/MOV subset and musl 1.2.5
math/UTC helpers, linked against the native runtime without Linux syscall/TLS
dependencies. Eight original-resolution YUV frames, a 96 MiB heap and bounded AVIO/PCM queues
stream files; audio Played counters drive video timestamps. Host tests match
480p/720p High-profile B-frame pixels to reference and verify AAC, silent video,
seeking and rejection. Native 480p/720p GUI playback, audio-clock following,
pause/seeks, mute, EOF/replay and close/idle cleanup pass QEMU, as do video-only
playback and simultaneous Video Player + Music Player (music survives video close).
Video UI/fullscreen is owner-confirmed; relative capture needs owner retesting. See [Video Player](VIDEO_PLAYER.md)
and [TESTING](TESTING.md).

Owner confirmed SAM/SSAM means Surface Aggregator Module; it is now a roadmap
candidate. No SAM transport/driver work was requested in this implementation.

The owner accepted sampled E1M1 music: slightly different instruments, but it
sounds right. Latest work addresses the owner's minute-long Doom loading and
blocked app launches. A four-line 64 KiB WAD cache and retained libc seek cache
reduce cold QEMU USB startup from 8107.73 to 553.41 ms. Three desktop launch
workers, bounded ELF reads and mapping checkpoints let Task Manager (565.38 ms)
and Terminal (1558.45 ms) paint while a throttled 31 MiB Doom ELF is still loading
(ready 15380.01 ms). These are emulator results; ThinkPad retesting remains.
All nine Doom host suites and normal QEMU gameplay/audio/save/load pass. The
filesystem mutex remains intact. The owner confirmed the loading fix on hardware.
Latest requested work adds shared OS audio: eight per-PID 48 kHz streams, bounded
queues, saturating mixing, independent pause/gain/counters and cleanup. A real
QEMU Doom + Music Player run passes simultaneous playback, pause/mute/stop/reopen
and close/idle cleanup. The common output negotiates 48 kHz; existing players
resample 44.1 kHz inputs. Local IWAD discovery now matches case-insensitively,
so `/home/doom/Doom.WAD` beats bundled Freedoom; full QEMU gameplay verifies it.
Sampled GM uses TinySoundFont + bundled TimGM6mb, with a corrected OPL fallback.
The exact bank in https://www.youtube.com/watch?v=BSsfjHCFosw is unverified.
Start with [README](../README.md), then the guide for the area being changed.
Pending work is in [NEXT_STEPS](NEXT_STEPS.md); commands are in [TESTING](TESTING.md).

## Current system

The reported Explorer kernel-stack overflow while replacing `audio-status.txt`
on external exFAT passed its owner ThinkPad retest. Large shared syscall locals have
been separated into non-inlined handlers: the normal debug dispatcher frame is
648 bytes versus the earlier 7,384, and publication's handler is 616 bytes.
Stack budgets and the disposable exFAT GUI replacement/32-repeat regression
pass. See [Explorer](EXPLORER.md).

The subsequent Doom log shows 119 accepted effects, peak 11171 and two successful
stream recoveries after write failures. Servicing PCM between bounded WAD
reads/save writes fixed the dropouts in the owner's subsequent ThinkPad test.
The owner then requested the remaining Doom audio. A MUS/MIDI sequencer now
mixes WAD GENMIDI instruments through vendored Opal OPL3 alongside effects.
Host sanitizer tests cover controls/malformed songs and render all 41 Freedoom
tracks. Hardware validation of this newly added music remains pending.
The full QEMU gameplay/audio run now passes with Opal, including title/level
music, effects, save/load and close/relaunch, with no underruns or recoveries.
All six sanitizer suites pass. Slow synthesis can adapt the queue above its
normal ~85 ms target (350 ms cap); fast synthesis retains the short target.

WyzarOS is an x86-64 OS with a C++ kernel, C/C++ userspace, Limine boot,
preemptive tasks, static ELF loading and a GPU-composited desktop. Up to 32 logical
CPUs can come online. Application code runs on the BSP; the compositor normally
runs on an AP, preferring another physical core. Shared kernel operations use a
FIFO gate, and kernel mapping changes use acknowledged TLB shootdowns. This is
not yet a general scheduler for applications across cores. See
[MULTICORE_PLAN](MULTICORE_PLAN.md) for synchronization and fallbacks.

The latest recorded i7-7500U run for build `a38c068` had zero missed refreshes
across 2,505 accelerated flip intervals in 42.1 seconds of reporting windows.
CPU mode held 60 FPS in all 20 samples, including enlarged/maximized Glass over
Rainbow. Adaptive GPU clocks, retained composition and taskbar repair changes
are implemented; this evidence covers that run, not every system or workload.
See [GPU_STALL_FINDINGS](GPU_STALL_FINDINGS.md) for the current results and
[GPU_DESKTOP_ROADMAP](GPU_DESKTOP_ROADMAP.md) for dependencies and older findings.
`GPU=0` selects CPU mode; `GPU_RENDER=0` retains blitter composition;
`GPU_RCS_ALPHA=0` selects CPU SIMD translucency. GPU paths retain runtime
readback gates and bounded fallback. Build recipes are in
[BUILD_CONFIGS](../BUILD_CONFIGS.txt).

The native [Doom port](DOOM.md) now uses Doomgeneric with software rendering,
held keyboard/client-area mouse input, PCM effects/music and separate IWAD data.
ABI 20 adds syscall 231 for owner-scoped input snapshots. The owner reports
smooth fullscreen Doom at about 19% GPU use on the ThinkPad and confirms the
effects dropout fix. Relative pointer capture and music hardware testing remain.
The audio stream opens with bounded busy retries, starts only after real
content is loaded, and permits bounded recovery after an error. A game banner
and `/home/doom/audio-status.txt` report failures, effects/music counters and
the longest audio-service gap. No new kernel audio ABI is needed for music.

Candidate work now includes larger-video testing and Intel hardware decoding,
networking, Bluetooth, Mesa feasibility work, a hardware cursor and completion interrupts. These are
proposals, not implemented features or delivery commitments. See
[NEXT_STEPS](NEXT_STEPS.md) for scope and other platform priorities. The owner
also endorsed the suggested apps and added laptop battery status: charge and
AC/charging state in a tray popup, with no battery icon on desktops without a
system battery. Battery status is now implemented for standard ACPI with physical
verification pending; the other app suggestions remain roadmap work. Image Viewer
filtering passed owner hardware testing on 2026-12-06. The owner also confirmed
audio checks (including the tray icon follow-up) and combined physical boot passed.

| Area | Implemented | Details |
|---|---|---|
| Boot | ISO/UEFI USB; framebuffer mapped before drawing; RAM recovery | [Storage](PERSISTENT_STORAGE.md) |
| Processes | Private kernel stacks/address spaces, spawn, exact-child wait, foreground cancellation | [Apps](APP_LOADING.md) |
| Desktop | Surface-backed windows, damage tracking, taskbar, Start, CPU presentation | [Display roadmap](GPU_DESKTOP_ROADMAP.md) |
| App resources | Portable `.wiz` packages, verified install/pin/remove, metadata/icons, `/apps` and `/bin` discovery | [Packages](APP_PACKAGES.md) |
| File Explorer | Paged browser, large selection sets, cross-window clipboard/dragging, sidebar/hover/preview, saved views/default apps, styled Open with, recursive transfers/Trash/Properties, integrated search and ZIP creation/extraction | [Explorer](EXPLORER.md) |
| Notepad | Atomic text saves, unsaved prompts, 32-step grouped undo/redo, find/replace, logical line numbers and go-to-line | [Notepad](NOTEPAD.md) |
| File Search | Cancellable recursive filename search and result/document handoff | [Search](FILE_SEARCH.md) |
| Archive Manager | ZIP32/ZIP64 folder browsing and creation, details, cancellable read-only testing, multi-selection, streaming selected/all extraction and compact confirmation | [Archives](ARCHIVE_MANAGER.md) |
| Task Manager | Logical CPU history/topology, responsive performance layouts, GPU telemetry and grouped process views; GPU tab requires ABI 16 | [Syscalls](../APIDocs/Syscalls.md) |
| Images | PNG/JPEG wallpapers; lazy PNG icons, alpha, themes and bounded caching | [Images](IMAGES.md) |
| Image Viewer | Native PNG/JPEG app, Explorer association, fit/zoom/pan, bounded userspace arena | [Viewer](IMAGE_VIEWER.md) |
| Music Player | Native MP3 app, Explorer association, common picker, play/pause/stop, seeking, repeat-one and app volume; ABI 13 owner-scoped gain | [Music Player](MUSIC_PLAYER.md) |
| Settings | Native system volume/mute controls; persistent power/time profiles remain future work | [Next steps](NEXT_STEPS.md) |
| Fonts | Runtime TTF selection with built-in fallback; printable ASCII UI | [Fonts](FONTS.md) |
| Storage | Journaled ext4 USB root, persistent apps/settings/files, atomic saves, automatic capacity setup | [ext4](EXT4.md) |
| Input | xHCI HID, USB hubs, descriptor-based pointers, PS/2 keyboard/Synaptics | [USB/input](USB_INPUT.md) |
| Audio | E470 music and volume popup work; Fn volume delivery and FnLock swap confirmed after initialization. Automatic startup probe added; fresh-boot timing awaits hardware check | [Audio](AUDIO.md) |
| GPU | Intel Gen9 composition, page flips and RCS scaling enabled by runtime validation; CPU fallback | [Display roadmap](GPU_DESKTOP_ROADMAP.md) |

## Desktop file tools

Owner decision (2026-12-06): defer transfer-speed optimization until better USB
storage hardware is available. Benchmark the new hardware before tuning; see
[the deferred storage work](NEXT_STEPS.md#storage-performance-deferred).

Archive Manager now browses folders (including implicit directories), supports
Ctrl/Shift multi-selection and opens an owned compact selected-extraction dialog.
The shared streaming extractor copies a member mask and uses selected-byte
progress. Explorer supports Name/Type/Size/Modified sorting, preserves selection
across sorts, and has read-only Properties (Alt+Enter / More / context menu).
Modified is displayed at widths >= 1,000; More also offers Sort by date.
Overflow menu rows retain native icons. Eject has reserved toolbar space in
Devices/external folders; package/ZIP/view-specific actions are hidden where
irrelevant, while common temporarily unavailable commands stay dimmed.
See NEXT_STEPS's desktop-app backlog for deferred work, especially Unicode,
faster listing scans, thumbnails/tabs, taskbar activation or automatic page
changes during dragging, search filters and larger Notepad documents. Basic
cross-window and sidebar drag-and-drop is already implemented.

Explorer now uses globally sorted 512-row pages for ordinary folders, Trash and
search, without a total 512-row/result or 8,192-scanned-entry cap. A bounded heap
rescans the source in 32-step updates for each page; Previous/Next and Ctrl+Page
Up/Down navigate. The displayed page is replaced only after a complete scan;
Escape/Stop retains it. A separate slab-backed selection set carries items across pages
and supports cancellable whole-folder/search selection beyond 512 items.
Ctrl+A selects all results; Ctrl+Shift+A selects the current page.
Refresh preserves selection and scroll. Source read/storage
changes stop loading; directory modification dates provide a best-effort change
check, not a namespace snapshot. The search engine's optional result sink is used
only by Explorer; standalone File Search still retains at most 1,024 results.
Selections and operation roots share a 24 MiB recycled slab arena; because there
is no native heap syscall, its BSS is reserved at program launch. Large-operation
preparation yields every 32 roots and can stop before writes. Folder favourites
persist up to 32 paths, including unavailable drives, in `/home/.explorer-favourites`.
Rubber-band selection scrolls within a page; the window manager captures native
client mouse motion/release until the primary button is released, using a window
id so a closed client cannot leave a dangling pointer.
The common Page Up/Down definitions now match the actual HID-based window events.


Ext4 and RAMFS now record creation/modification dates and return them to Explorer.
Parent-directory mtime changes on entry creation/removal/rename/publication;
cross-folder moves update both parents and retain the moved item's mtime. Ext4
updates use existing journal transactions, including same-size file writes.
The inode getter handles optional birth fields and signed seconds/epoch bits.
Clock failures preserve existing dates; old missing timestamps remain unknown.
Host image installation stamps new/updated system files using UTC, while first-boot
expansion restores/verifies source dates. RAMFS dates are in-memory, and special
streams can remain unknown. `RTC_UTC_OFFSET_MIN` is raw RTC -> UTC, separate from
`CLOCK_UTC_OFFSET_MIN` (raw RTC -> tray display); both default to zero. Runtime
zones/DST remain pending. See [EXT4](EXT4.md) for clock assumptions and boundaries.

The current desktop tools also open supported ZIP members via bounded verified
RAMFS copies. Notepad Save routes archive copies through Save As; the parent
browser reaps unchanged copies after their viewer exits and retains changed/in-use
copies. Active copies survive closing the browser until reboot. Both extraction
flows use the shared folder-only picker and remember `/home/.archive.cfg`.
Explorer Properties uses `native_file_totals.h` to count recursively beyond the
listing cap in 32-step batches, deduplicate overlapping selected paths and report
partial/cancelled/storage-change/overflow results. Folder totals are logical
file sizes, not allocated disk usage. See the app guides and NEXT_STEPS for the
remaining features; Unicode, archive sorting/filtering, view modes/tabs,
search filters and larger Notepad documents are still pending.

Archive Manager's `...` menu now offers Details (Alt+Enter) and Test archive
(Ctrl+T). Details covers the selection or whole archive; testing always verifies
all member data/CRCs through a discard sink with progress, cancellation and source
checks, including directory streams. No output or settings are written by tests.
Notepad uses a shared 32-state (~2 MiB) undo/redo ring, groups continuous typing
and deletion, restores selection direction and tracks the saved revision across
undo/redo. Ctrl+Y and Ctrl+Shift+Z redo; new edits discard redo. The 64 KiB/ASCII
document limits remain.

Explorer Properties and Archive Manager Details/Test now use `native_dialog.h`
for shared styling, measured label/value rows, wrapped paths, content-sized
heights and bounded scrolling. The same frame geometry drives rendering and
footer hit tests; extraction uses the shared palette/buttons/progress within its
compact form. No storage-performance tuning was included.

ZIP64 reading and automatic creation now handle 64-bit sizes, offsets, end records,
locators, extras and data descriptors with bounded streaming buffers. ZIP32 remains
the default for small archives. Signed 64-bit VFS ranges and filesystem capacity
still bound operations; FAT32 cannot hold members over 4 GiB minus one byte.
The 4,096-entry and ASCII path limits remain. `make test-zip64` uses real sparse
files to stream a >4 GiB member through creation/extraction and verify actual
>4 GiB archive offsets; Python independently validates the output. Desktop host
tests cover small ZIP64 variants and malformed metadata, while QEMU exercises
ZIP64 browsing/extraction with a 20 MiB member. Multi-gigabyte guest and physical
USB workloads remain unverified.

## Historical implementation and hardware notes

The following captures and intermediate measurements describe earlier revisions.
They are retained for debugging context; use the current snapshot above and the
linked feature guides for current status. Earlier unresolved performance reports
do not override later measured results, and later GPU results do not establish
that unrelated audio/input verification has completed.

ThinkPad E470 headphones work through codec `14f1:5111`, pin `0x16`, DAC
`0x10`, after SKL/KBL controller reset/link setup. Speaker pin `0x17` was
silent despite D0, output enabled, selector 0, unmuted zero-dB DAC gain and
completed DMA; the EC mute gate was the missing step. GPIO data/mask/direction
are zero. The alternate-DAC command
does not change the default route policy. See [Audio](AUDIO.md).

The owner confirmed Windows speakers require a physical volume key after every
boot; the software slider does not restore them. A Windows warm restart into
Wyzar does not preserve working speakers. The current firmware-mute backend
exposes `audio firmware` / `audio unmute`: EC byte `0x30`, bit 6, following
Linux thinkpad-acpi. It requires exact PCI/controller/codec IDs, checksummed
Lenovo ECDT/FADT, validated EC System I/O ports and a FACS Global Lock in ACPI
memory. It preserves every other EC bit, verifies readback, performs no NVRAM
or GPIO writes, and disables itself after an incomplete transaction. Physical
speaker recovery was confirmed by the owner on 2026-11-25. The log shows EC
audio byte `0x40` -> `0x00`, speaker DMA through pin `0x17` / DAC `0x10`, and
a subsequent `0x00` readback. ECDT ports are `0x62`/`0x66`, path
`\_SB.PCI0.LPC.EC`; SCI_EN was zero. Missing resources decline EC access.
Music playback opens that firmware gate automatically; diagnostic tones may
still require explicit `audio unmute`. Physical hotkey delivery is
confirmed for volume-down/up in the later MP3 test, with verified DAC gain
changes. The owner later confirms good sound/no errors and plain F1/F2/F3
(including mute) after the service/buffer/rate fixes. Fn combinations do nothing.
The earlier MP3 log contains three combined
`PCM DMA error/poll deadline missed` failures, which did not distinguish the cause.

PS/2 multimedia make/break events are consumed and queued by IRQ1; the audio
service task (or a blocking PCM operation) applies shared DAC volume/mute. Up/down change
volume by 10 and clear shared mute; the multimedia mute key toggles mute.
The temporary plain F1/F2/F3 audio fallback has been removed, preserving ordinary
function keys for apps. Volume follows firmware FnLock mapping. USB media input
now handles boot keyboard usages and Consumer Control reports; see USB_INPUT.
Each interface owns its report-ID held state and repeat timer. The audio consumer
ticks repeat while USB registry publication/removal is IRQ guarded; unplugging
one keyboard cannot cancel another's or PS/2's held keys. Consumer-only interfaces
are type4 in the keyboard registry, avoiding mouse-slot exhaustion. The four-
interface receiver typing suppression now requires Razer VID 0x1532. USB event
counts are available through `audio firmware`. User target: wired Dareu EK815S,
Fn+4–6; also wants hubs and multiple keyboards. Host media/setup fixtures and
real QEMU USB transfers/hub hotplug pass. The owner confirms Dareu media keys work,
but reports Audio service at 1.2–2.5% idle CPU. Latest code replaces the perpetual
2 ms loop with event-driven blocking and exact repeat/diagnostic deadlines. DMA
keeps 2 ms service only while running; busy syscall owners notify on release.
Key/mixer/startup/USB/capture events wake the worker, with its final predicate
and BLOCKED publication IRQ guarded. The wake hook only interrupts the explicit
service wait, preserving internal hardware sleeps. `process_exit_ui` also
notifies PCM owner departure so idle open streams do not require owner polling.
QEMU idle probes use actual Task layout/accounting and assert stable service
iteration and CPU-cycle counts plus BLOCKED/wake_at_tick=0 before/after activity.
Hardware idle CPU with this change remains to be checked.
The icon redesign was pushed as f2bf09a before this USB work. This is not a general AML or
ACPI HKEY/GPE implementation: the narrow captured-E470 initialization is
described below; SCI/GPE masks are unchanged. Zero key counters may indicate ACPI-only
delivery; the direct unmute command still works when EC resources are available.

`play <path.mp3>` starts `/share/system/mp3_player.elf` as a foreground child using
OPEN_WITH origin=1 (shell); origin=0 retains desktop semantics. The CC0 minimp3
decoder and continuous windowed-sinc resampler are userspace only. Native 44.1/
48 kHz PCM bypasses conversion; action 7 optionally negotiates the requested
rate via its third argument. HDA actions 7–10 own/write/drain/close one stereo
s16 stream; action 6 returns shared volume/mute, 11 sets volume and 12 controls
mute. A bounded 256 KiB DMA
ring clears consumed pages; pointer validation walks user page permissions.
The dedicated audio task services DMA every 2 ms and cleans up dead/interrupted
owners, independently of the USB/input loop. A 128 KiB prefill and 1.2 s service
deadline replace 32 KiB/300 ms; errors log status/position/gap/queue separately. Underflow
stops instead of replaying a stale ring. See AUDIO.md for limits and QEMU tests.

The volume tray icon sits immediately left of the clock. Taskbar popup mode 3
uses the existing opaque retained cutout and content replay machinery, including
stale-clip recovery and both destination indices. The shared AudioMixer publishes
desired volume/mute with a revision; UI callbacks damage only tray/panel, and
the audio task applies hardware changes outside IRQ/UI handlers. Keys, slider,
wheel and syscalls share that state. Up/down repeat at 400 ms then every 80 ms;
break cancels, typematic makes are suppressed, mute never repeats. CPU QEMU UI
tests and the GPU mock fixture cover this path; physical popup testing is pending.

Owner reports GPU Rainbow lag during volume changes even with Boot Log fully
covered. Routine audio-control diagnostics now use memory-only klog output;
ordinary print() unconditionally rerendered the log's backing surface. The
volume UI damages only icon appearance changes and the open panel. Stable
retained popup damage is deferred to the final opaque replay, and tray repairs
are allowed with popups above the taskbar. GPU regression covers a visible log
fully occluded by fullscreen opaque Rainbow, actual queued volume updates,
unchanged log contents and no graphics submissions for panel/tray repair.
Physical performance verification of this fix is pending.

Owner says the GPU volume change seems fine. Fn audio keys now work after
firmware initialization; automatic startup activation is the latest change.
FnLock has no indicator. The attached host is Acer Nitro AN517-54, not the E470.
The owner supplied `G:\fnkeys.bin`; extracted tables/report are under ignored
`.storage-test/e470-tables` and `.storage-test/e470-fn-report.txt`. Initially Fn
combinations emitted only Fn make/break; CMOS/EC status stayed unchanged. The DSDT defines
SAUM(2) as EC byte 3 bits 5–6 = 2. The new build configures that mode on the
first successful exact-E470 audio probe, preserving other bits and verifying
readback under the FACS lock. `thinkpad_hotkey_profile.h` checks captured table
identity/checksum and EC-field/SAUM fingerprints; other firmware is skipped.
The follow-up `G:\fnkeys.bin` (48 events, zero drops) confirms SAUM 0x60->0x40
but still only Fn make/break during combinations; EC/CMOS stay unchanged and
SCI_EN=0. Latest build adds the captured Linux `_SB._INI` branch's immediately
following UCMS(0x1c), using fingerprinted SMI/MNVS fields and methods. Its mailbox
base is extracted from AML and must be backed by ACPI NVS; command is serialized,
skips pending mailbox, and bounds OS retries to 50 triggers/50 ms. No FACS lock
is held across SMI. Host tests pass against the second captured DSDT including
method corruption and relocation cases. The third capture confirms UCMS
status/result zero but unchanged Fn-only trace and SCI_EN=0 (48 events/no drops).
Latest build enters ACPI mode through FADT SMI_CMD/ACPI_ENABLE before SAUM/UCMS,
waiting at most 300 ms for PM1a/b SCI_EN. Only a fingerprinted E470 with unused,
already masked PIC IRQ9 is accepted. IRQ9 remains masked; there is still no
general SCI/GPE/query dispatcher. fn_probe now records SCI_EN (kind6) and EC03
(kind7). The fourth capture confirms SCI_EN=1, EC03=0x40, 65 events/no drops,
and real Fn+F1/F2/F3 multimedia make/break codes. After Fn+Esc, Fn combinations
produce plain F1–F3 while plain F keys produce multimedia codes. The owner
confirms keys work only after starting `audio hotkeys`; lazy initialization was
the remaining startup defect. Latest code publishes `hda::desktop_ready()` after
the first desktop frame (PCI discovery already complete), then the audio service
probes discovered HDA controllers under the existing busy/attempted guard. This
enables the firmware path without any user audio command. No-HDA boot skips the
probe; other platforms retain generic HDA initialization and exact firmware gates.
QEMU audio tests now assert readiness before the first command and no duplicate
probe. E470 fresh-boot activation without diagnostics remains to be verified.
Fourth evidence: `.storage-test/e470-fnkeys-fourth.bin`, `e470-fn-bootlog-fourth.txt`.
Third evidence: `.storage-test/e470-fnkeys-third.bin`, `e470-fn-bootlog-third.txt`.
Older evidence files are ignored:
`.storage-test/e470-fnkeys-new.bin`, `e470-tables-new/DSDT.aml`.
`audio hotkeys` launches a bounded diagnostic helper
and saves `/home/fnkeys.bin` (raw PS/2, E470-only read-only status, FADT/ECDT/DSDT/
SSDT export). It uses SYS_FIRMWARE_DIAG 225 and does not execute AML or consume
EC queries. `tools/read_fn_capture.py` validates/extracts the bundle. Normal
audio initialization, including SAUM setup, precedes recording.

Normal new images contain a 256 MiB ext4 seed and occupy 385 MiB overall.
First boot can provision a larger root on a larger stick. This disk seed reserve
is separate from the recovery archive in RAM.

After the disk shell reaches its first stdin request, unused recovery RAMFS
nodes and archive/fallback-module pages are reclaimed. `/tmp`, `/run` and live
logs remain. Failed disk selection or shell loading retains recovery. Removing
the disk later offlines storage until reboot; saves never switch silently to RAM.

## Decisions and implementation constraints

- A prior owner run (2026-11-22) crashed with heap corruption while opening
  an app over GPU tests. Subsequent logs contain no new crash record. Opaque
  overlap and shadows were acceptable in that round of testing.
  Page allocator reservation/freelist updates now exclude preemption; zeroing
  follows reservation. The compositor uses a 64 KiB stack and static frame
  snapshots; task canaries and heap-header diagnostics are enabled. These are
  stability fixes for observed code risks, not proof of the hardware crash cause.
  Slowdown diagnostics now split presentation copy/overlay/flip elapsed time,
  plus BCS/RCS/flip one-ms sleep counts, actual return time and 2/10-ms outliers.
  Read the `GPU present:`/`GPU sleep:` units and nesting in [TESTING](TESTING.md).
  Alpha draws at all supported sizes now use an isolated optimized SSE2 CPU
  renderer. The owner confirmed smooth SIMD blending then severe lag when the
  former size cutoff selected RCS. The SIMD policy now applies at every size
  when selected with `GPU_RCS_ALPHA=0`. Opaque scaling
  retains RCS. CPU grip/fallback blending shares the SIMD renderer.
  `cpuAlpha`/`alphaKiPx`/`alphaMs` show the selected CPU work. Hardware smoothness
  and CPU cost need validation; no GPU cache policy or workaround was relaxed.
  Client surfaces support opt-in premultiplied alpha (ABI 11, syscall 223).
  Opaque clients preserve their existing format and fast paths. Visible alpha
  clients select ordered scene composition: CPU background, opaque/palette BCS
  clients and scaled/translucent RCS draws at their stack positions, with CPU
  fallback when an engine is unavailable. Rebuild the complete horizontal extent of damaged rows
  before blending; never accumulate alpha onto the retained prior output.
  Translucent clients do not hide underlying animation; their chrome remains
  opaque. The GPU Scaling Test toggles alpha with A. The owner confirms alpha
  works without failures, but observes Rainbow CPU rising from about 5% to 24%.
  Ordered scenes now keep opaque/palette clients on BCS instead of CPU rows.
- Non-maximized windows have cached shadows: shared 169-byte edge/corner alpha
  mask, radius 12 and downward offset 4. The optimized isolated pixel renderer
  blends strips before each window; no per-window shadow allocation or rebuild.
  Shadow damage uses ordered GPU/CPU composition. Retained client updates remain
  enabled away from exposed shadow edges, ignoring shadows hidden by opaque
  foreground windows. Full-window damage includes shadows; lifecycle transitions
  retain full-scene invalidation. The owner confirms shadows work without
  failures, but partially covered Rainbow remains slower/more CPU intensive
  than fullscreen, especially beneath alpha.
- Title-bar pixels are now cached per window with width/height, title, font/icon
  resource epoch, focus, hover, closability and maximize keys. Moves reuse the
  cache; retirement frees it. Metadata has no borrowed resource ownership.
  Cache allocation failure falls back to clipped direct rendering. Hover
  transitions explicitly damage the old/new control even without client damage.
  Normal ordered client damage now stays within its X/Y rectangle, subtracts
  higher opaque coverage, and preserves L-shaped damage while capacity permits.
  Keep shadow/alpha backgrounds and the fullscreen retained fast paths.
  New title interaction and covered-Rainbow performance need hardware verification.
- Owner follow-up: manually fullsized Rainbow ~5% CPU; small opaque GPU test
  above it ~12%+; large opaque test ~2%; A returns to ~12% and Rainbow lags.
  The overlap problem is not confirmed resolved by clipping/title caching.
  RCS now reuses the staged source only for matching immutable publication
  revision/address/size/retirement epoch. WIN_PUBLISH stamps a new unique revision
  under the existing publication IRQ guard. Mutable sources always upload.
  Destination flushes, fences and context retirement are preserved. Boot Log's
  bounded GPU perf samples after layout/alpha changes report elapsed driver
  phases (including sleeps), uploads/reuse and submission counts, not CPU usage.
  Use new physical samples to locate the remaining cost; do not attribute it to
  palette-only remapping, whose helper already preserves window bindings.
- The new physical log confirms upload reuse and shows BCS/presentation elapsed
  time dominating (~30 active compositor loops/s; slow alpha samples ~15/s).
  Compositor one-ms GPU sleeps could previously wait for the normal ten-ms
  quantum because timed wakeups were checked only in schedule(). The timer now
  wakes due PID-1 timed sleeps promptly and invokes existing compositor priority.
  Ordinary ten-ms quanta are preserved, including across early wakes. A wake on
  the currently halted stack restores RUNNING state. GPU commands, coherence,
  retirement and flip synchronization remain unchanged. Measure new hardware
  loop rates/CPU usage; phase logs are elapsed rather than CPU time.
- The subsequent owner log still reaches F ~50 ms (~20 active loops/s) with
  zero source upload bytes, roughly 5-9 BCS submissions/loop and sometimes two
  RCS draws/loop. GPU Rainbow now queues one exposed-region bounding scene and
  relies on GPU-plan opaque clipping, rather than waiting once per exposed
  strip. CPU mode retains separate rectangles; fully hidden animation stays off.
  Ordered alpha/shadow scenes do not split into a separate HUD/top-client pass;
  HUD overlays still draw after client composition. General damage-list behavior
  and opaque retained HUD splitting are preserved. Verify the new batch counts
  and F/CPU costs on hardware.
- Gen9 RCS milestone (2026-11-21): the owner reported 900 seconds without
  freezes on the ThinkPad E470 at its 256 MiB aperture setting, with repeated
  resizing, overlapping windows and software restarts. Surface Laptop 1 also
  passed hardware tests. The preserved v10 image/source/checksums are local at
  .storage-test/checkpoints/gpu-v10-stable-800s-2026-11-21/.
  v10 adds enabled slice/subslice steering, coherent L3 line flushing,
  retry/credit, atomic/eviction and context/TLB workarounds from Linux Gen9.
  Keep these after engine reset and verify the programmed values.
  v11 restores direct clipped draws into the pinned desktop backbuffer and
  sleeps on longer completion waits after a brief spin. The owner reports
  smooth large-window rendering; sustained v11 validation remains ongoing.
  Every draw waits for both its completion fence and context schedule-out.
  Failed desktop submissions quarantine buffers and select CPU presentation.
  GPU_RENDER follows GPU_COMPOSE by default. GPU_TRACE=1 adds stage labels, PCI power snapshots,
  ring-wrap tests and extended isolated resize stress sweeps. GPU_TRACE=0 keeps
  short offscreen texture/scaling/alpha readback checks. Standard test build:
  make iso FRESH=1.
  SCORE marks scoreboard retirement before render-target cache writeback;
  RTCLEAN marks completed render-target writeback before the DC/depth drain.
  The workarounds resolved the reported v10 SCORE reproduction, but the exact
  responsible setting has not been isolated. Do not attribute the stall to
  aperture capacity or NVIDIA power state based only on the prior logs.
  Host GPU tests, boot paths and GPU test-window interactions pass. QEMU uses
  a CPU backend and does not validate Intel GPU execution. F: is frame time
  in milliseconds. The standalone GPU test animation sleeps 33 ms per frame.
- `GPU=1` is now the default after owner validation. Composition follows GPU,
  presentation follows composition, and runtime discovery/readback select the
  supported hardware path or CPU fallback. `GPU=0` forces CPU mode. Keep
  RCS enabled with composition and kernel `OPT=-O0` as defaults. The image codec and isolated
  overlay pixel renderer have their own optimized rules. Test kernel-wide
  optimization changes separately.
- QEMU does not emulate our Intel Gen9 GPU. Keep CPU fallbacks and bounded
  hardware waits; record what was actually tested on physical hardware.
- Apps are files plus metadata. Do not add new applications permanently to
  `wm_init`. Boot Log, Rainbow and Visual Test remain built-in fixtures.
  All terminals use the userspace console host with independent channels.
- Separate parser/state logic from MMIO so host tests can exercise actual code.
- Single-core IRQ guards are not SMP locks. Storage uses a sleeping mutex plus
  short IRQ guards; do not restore interrupt-disabled runtime disk transactions.
- TTY reads block until input, a queued shell launch or cancellation wakes them;
  do not replace them with runnable yield loops. CPU idle intervals end at
  interrupt entry, before a handler can switch tasks, to exclude scheduled work.
- Renderers must not read files or decode images. Resource work publishes
  complete snapshots only after input/compositor readers finish.
- Surface rectangles have exclusive right/bottom edges; the dirty-region
  presenter takes inclusive bounds. Preserve conversions and cursor ordering.
- Rainbow animation derives damage from exposed client regions and skips rendering
  when fully covered/off-screen. CPU mode keeps a complete backing surface when
  exposed. GPU mode uses an immutable palette plus phase and generates CPU-only
  rows directly; do not read its stale full backing as the current image. The
  visibility calculation subtracts opaque clients and translucent-window title bars.
- GPU composition completes before CPU menus/HUD/cursor. CPU presentation is the
  fallback; supported GPU presentation copies the clean master into a hidden GPU
  scanout, overlays its cursor/outline, then arms a synchronous plane flip.
  Never reuse/free a batch's sources before its fence/reset. Failed reset pins
  the old destination and swaps to a reserved CPU buffer before full recomposition.
- Cached GPU source bindings require both matching virtual page ranges and the
  surface retirement epoch. Bump that epoch before the collector frees backing.
  Coherent composition requires private PAT[0] policy setup and the dirty-cache
  boot readback test; do not enable no-flush sharing from a cold-pixel check alone.
  Presentation requires verified uncached GPU writes because display does not
  snoop CPU caches. Its dedicated PMM output buffers have WC-only CPU mappings.
  Reject FBC/PSR and unsupported plane layouts; reuse a buffer only after LIVE
  and the frame counter confirm the other buffer latched. Failed flips restore
  firmware scanout or retain the pinned live private buffer for CPU fallback.
- Default GPU rendering adds a private logical RCS context and PPGTT.
  Scaled client draws use the pinned master buffer with explicit cache handoffs.
  Geometry, sampling, ring reuse, reset preparation and Gen9 workaround tests
  run on the host. Preserve source/destination lifetime through retirement and
  keep font/icon rasterization on the CPU. Alpha clients use ordered RCS draws
  with the same explicit cache handoffs and retirement waits.
- Kernel string helpers are local definitions, not a hosted C runtime.
  Compiler-generated libc calls and the ext4/codec shim need deliberate linkage.
- Interrupt and syscall entry preserve x87/SSE state in aligned stack frames
  before calling C++. Kernel entry uses default floating-point controls; exit
  restores the interrupted controls/registers. Keep this ahead of C handlers:
  optimized UI drawing and the compositor both use XMM registers. AVX is not
  enabled; enabling it requires broader extended-state preservation.
- Do not remove USB protocol fixes as speculative workarounds. Preserve bounded
  reset/probe handling and exact transfer-completion ownership.
- Headers are dependency-tracked; compiler-option changes require `make clean`.
  Close QEMU before updating an image it has open.

## Known limitations

- ELF validation, segment permissions/W^X, user-pointer checks, window-ID
  authorization and malformed-ELF/failure cleanup remain incomplete. Normal
  user-task reap releases loader-owned pages and private page tables. The app API
  is for trusted programs, not a finished security boundary.
- One foreground application per console channel; no process groups, general
  signals, argument/environment passing or dynamic linking.
- No client present acknowledgments, hardware cursor plane, general modesetting or
  GPU client API or Mesa/OpenGL integration. RCS support uses runtime readback gates
  and has laptop validation recorded in GPU_STALL_FINDINGS.md.
  PNG/font alpha works on the CPU already.
- Stable boot-volume identity, GPT, internal-drive drivers
  and installation remain pending. Permissions, links and runtime clock/timezone settings
  also need defined semantics.
- External FAT32/exFAT file transfers, progress/cancel, timestamps and eject are
  implemented. Runtime timezone/DST configuration is pending. Icon
  themes implement the native subset in [IMAGES](IMAGES.md).
- A failing device can delay sibling HID discovery during synchronous
  enumeration. Surface/ZM3310 wireless stutter is not confirmed resolved.
- Some generated binaries/images are tracked. `.gitignore` does not untrack
  them; review source/docs separately and avoid committing build outputs.
  Keep line-ending normalization separate from functional edits.

## Verification boundary

The latest GPU/CPU laptop baseline is summarized above and recorded per build in
[GPU_STALL_FINDINGS](GPU_STALL_FINDINGS.md). Earlier evidence below remains
specific to its revision. On 2026-12-06 the owner confirmed Image Viewer testing,
audio checks (including tray icon scaling) and combined physical boot passed.
The report does not enumerate every device or regression scenario.

On 2026-11-19, CPU, `GPU_COMPOSE=1 GPU_PRESENT=0` and `GPU_PRESENT=1`
production kernels built in WSL. The production page-flip image contains no
software test backend and passed ISO, USB and RAM-recovery boot/shell checks.
The GPU host command interpreter passed ASan/UBSan tests. A separate test-only
CPU backend in QEMU verified current rainbow pixels, skipped full CPU generation,
and partial-batch failure with buffer quarantine, source pinning and CPU recovery.
None of these emulator checks execute Intel MMIO or validate physical image
correctness, vblank latching, cache visibility or reset behavior.

The owner's first `GPU_COMPOSE=1` laptop log identifies Intel `0x5916`, a 4 GiB
GGTT and a 256 MiB aperture. Initialization failed before engine startup because
the allocator found no sufficiently large non-present interval. GGTT allocation
now also checks long uniform firmware scratch aliases outside protected display
ranges. The owner subsequently saw `opaque+rainbow`, but reported GPU CPU usage
around 24% mostly covered (CPU mode 8%), 6% hidden, and up to 80% fully exposed.
The updated revision configures/verifies coherent LLC sharing and reuses source
bindings, avoiding bulk pixel-cache flushes and repeated MMIO mappings. It also
keeps composition-mode boot tests offscreen. The owner subsequently confirmed
about 8% CPU mostly covered and 24% fullscreen versus 60% fullscreen on CPU.
The new experimental `GPU_PRESENT=1` stage and fullscreen retained damage path
have host/mock tests. After fixing the SURFLIVE address comparison, the owner
reported about 5% CPU fullscreen and no visible tearing. Warm-restart init
failure is suspected, pending a failed-boot log. They add same-mode
page flipping, not general modesetting or shader rendering. Do not describe the
earlier allocation failure as unsupported hardware,
insufficient VRAM or a GPU hang.

Earlier desktop/compositor behavior and the Gen9 blitter ran on the test laptop.
The owner confirmed that the discovery grace window restored Surface USB-C root
mounting, and that automatic capacity setup and `mv` worked on a physical 4 GB
stick. These observations do not validate every later driver/desktop change.

Recent host/QEMU checks cover ext4 save/recovery/failure paths, capacity setup,
USB protocol helpers, PNG/JPEG resources, lazy icon lifetimes, recovery-memory
reclamation and default-VGA ISO/USB/recovery boot. The owner confirmed combined
physical boot on 2026-12-06. Broader input, persistence, power-action and display
coverage remains scenario-specific. See
[TESTING](TESTING.md); do not generalize one result to an entire hardware class.

## Maintaining these docs

Update feature guides when behavior changes, this snapshot when architecture or
constraints change, and the pending-work list when work completes. Investigation
chronology belongs in version-control history. Preserve unresolved limitations
and test evidence instead of appending superseded status entries.


Explorer cross-window transfers use ABI 18 / syscall 230. `file_exchange.h` owns
bounded, reference-counted offers with per-window staging/read/drop state. File
clipboard snapshots survive source closure; cut readers claim exclusively and
consume only successfully moved roots. A new clipboard cannot replace a paste's
active snapshot. Native mouse release routes a file drag into a one-shot receiver
slot independent of the event queue. Destination-side code picks copy/move from
mounted volume and modifiers, imports 32 paths/update, then reuses the batch
transfer engine. Names/icons initiate file drags; empty row space retains marquee
selection. Completed operations notify other Explorer windows to refresh while
idle. Text clipboard history remains separate. Current bounds: 32,768 paths per
offer, 32 MiB aggregate kernel offer memory, Explorer's 24 MiB local workspace.


Explorer polish uses ABI 19. Sort/direction/Hidden and up to 32 extension defaults
live in `/home/.explorer-settings`; view and association writes merge against the
latest valid file and use atomic replace. `user/explorer_preferences.h` rejects
partial/malformed/duplicate input. Open with uses shared dialog geometry, app
rows/icons, keyboard focus, custom app picking, remembered choice and Reset.
Raw executables keep their launch behavior. The picker stays modal to its owner.

Incoming drag state drives sidebar/favourite/device targets, 800 ms folder hover
and destination list/sidebar edge scrolling. Escape survives source-side hover
navigation; transfer staging and cancellation remain unchanged. FX_FEEDBACK is
owned by the active target window and drives a pointer-free `DragBadge` snapshot.
The overlay compositor repairs old/new badge bounds and content-only changes;
CPU and GPU presentation copy the badge snapshot, and cursor-only shortcuts are
disabled while it is visible. Taskbar activation and auto-page traversal remain
backlog items. Image Viewer hardware testing passed per the owner on 2026-12-06;
future GPU changes still require appropriate hardware validation.
