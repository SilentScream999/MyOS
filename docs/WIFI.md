# Wi-Fi bring-up

Updated 2026-12-14. Wi-Fi is the active next networking project, authorized after
the owner's successful physical E470 HTTPS/UI test. Wireless connectivity is
not implemented yet. The inventory photo confirms Intel Dual Band Wireless-AC
8265: `8086:24fd`, subsystem `8086:1130`, PCI revision `88` (hex). The photo stays
outside the repository; only these model-level identifiers are retained.

## Current checkpoint

The existing `net devices` command in Start's Terminal reports the E470 WLAN
controller's confirmed identity:

```text
PCI\VEN_8086&DEV_24FD&SUBSYS_11308086&REV_88
```

The first boot wake/access probe is implemented in `src/net/iwl8265_probe.h` and
`src/drivers/iwl8265.h`. It matches the full confirmed PCI/subsystem/revision
identity, validates BAR0 and capabilities, and refuses non-D0 devices. It masks
PCI interrupt delivery and bus mastering, maps one CSR page, requests NIC
ownership, waits for MAC clock/access readiness, captures the hardware radio
switch and restores the host-owned bits and PCI settings. Waits are bounded.
No reset, peripheral-bus access, firmware, DMA queues or radio transmission is
attempted. An ownership timeout does not force management-engine ownership.
If restoration cannot be verified, DMA and PCI interrupt delivery remain
disabled and the report records the failure.

On the refreshed E470 image, open Start's Terminal and run:

```text
net wifi
```

The same report is available through `cat /run/wifi.txt`. Look for `Probe:
passed`, `Error: none`, `Host/PCI state restored: yes` and the radio-switch
result. A blocked switch is reported separately from controller access. This
is a read-only RAM report of the boot probe, not live status after radio changes
or Sleep/wake. It contains no MAC address, SSID, key or password. Other machines
report no candidate or an unsupported identity without activating an unknown
adapter. The probe does not change wired selection or the existing network ABI.
The owner confirmed this checkpoint passed on the physical E470: no error,
host/PCI state restored and radio switch enabled. This validates controller
access, not firmware startup or a wireless connection.

The first physical boot rejected the identity before PCI writes or CSR reads:
the original inventory photo had been transcribed as revision `78` instead of
the clearly reported `88`. The match and host fixture now use `88`. A skipped
probe reports no hardware changes and unread registers explicitly, rather than
showing zero CSR values and an ambiguous restoration warning. This result does
not indicate failed controller access; the subsequent corrected probe passed.

## INIT firmware test

ABI 32 adds an explicit asynchronous test. Ordinary boot only runs the accepted
access probe and validates the bundled firmware container; it does not start
firmware or allocate the test's DMA memory automatically. In Start's Terminal:

```text
net wifi firmware
```

Wait a few seconds, then run `net wifi`. Expected results are `Firmware test:
passed (INIT ALIVE)`, `Firmware error: none`, `Firmware ALIVE: yes` and `Firmware
DMA disabled: yes`. The updated report includes the failing stage/section,
DMA progress and interrupt status if startup fails. The owner confirmed this
test passed on the physical E470: INIT ALIVE, no error and DMA disabled afterward.

The test loads the 8000-family INIT image through bounded service-channel DMA,
using owned RX and TX rings to receive and validate an ALIVE v3/v4 notification.
PCI MSI/MSI-X/INTx delivery stays masked; completion is polled in a kernel worker
with interrupts enabled, outside the network IRQ lock. The total bootstrap has
a ten-second deadline, with shorter clock, DMA and ALIVE deadlines. It then
resets/stops the controller and verifies bus mastering/PCI interrupts are off.
It sends no scan, association or network-data commands. The separate NVM
checkpoint adds paging and read-only commands; calibration and the operational
image remain later stages.

One attempt is allowed per boot. Roughly 2.1 MiB of DMA pages are retained until
reboot once addresses have been published, including after failure; they are
never recycled on an uncertain shutdown. Sleep is blocked while the test is
queued/running and after an exposed DMA shutdown cannot be verified. Reboot
before retrying. Existing wired networking retains its adapter/profile.

The unmodified `36.ca7b901d.0` firmware and its notice come from the public
linux-firmware `20241210` tag. `tools/vendor_iwl8265.py` verifies exact sizes and
SHA256 hashes; `--fetch` reproduces the import. The kernel embeds the verified
bytes, avoiding mutable runtime firmware files. Both recovery and persistent
images ship the Intel notice, driver notices and provenance under `/share/`.
No device-provided firmware, host credentials or private reports are imported.

## Essential NVM checkpoint

ABI 33 adds `net wifi nvm`. On a fresh boot, run that command directly, wait a
few seconds, then run `net wifi`. Do not run the firmware test first: both tests
share the one-attempt-per-boot limit. NVM mode starts INIT itself, initializes
the scheduler/command queue, configures paging and reads essential software,
regulatory and PHY-SKU sections. It checks an optional address override or the
hardware-section presence plus factory registers. NVM requests are read-only;
there is no OTP/NVM write or RF command in this path.

Expected results are `NVM test: passed`, `Paging configured: yes`, `Checkpoint
error: none`, `Factory address valid: yes (value omitted)` and `Firmware DMA
disabled: yes`. The owner confirmed this checkpoint passed on the physical E470
on 2026-12-14: INIT ALIVE, paging, essential software/regulatory/PHY reads,
hardware-section presence, factory-register address validation, final metadata
checks and verified DMA shutdown. The optional address override was unavailable;
the factory-address fallback succeeded. This is diagnostic bring-up acceptance,
not a wireless connection or permission to transmit.

The parser handles firmware status before success-payload length, matching the
upstream readers. Error headers may retain the requested length without data.
An initial optional-section read error selects the hardware-section/factory-
register fallback. Required-section errors, errors after partial reads, short
headers, timeouts and truncated successful replies still fail the checkpoint.

The returned type is diagnostic only, never a memory index or permission
decision: upstream iwm/iwlwifi do not validate it, and the E470 returns extra
upper-byte bits. The serialized request is matched by queue/index/opcode and
offset; the request selects the destination section.

The parser also tolerates bounded unused transport bytes after the declared
NVM data, while rejecting truncated successful data and lengths beyond the request.
Errors include the rejection reason, requested section/offset/status and reply
header lengths/type/offset without exposing section contents. Successful
reports summarize NVM version, bands, antenna masks and static channel records.
These records and the location-aware regulatory flag do not establish permission
to transmit: calibration, runtime regulatory policy and operational firmware
remain separate gates before scanning.

Raw NVM and hardware address bytes remain in private kernel RAM and are never
formatted into reports, boot logs or files. Private DMA buffers are cleared
after verified shutdown; published pages remain quarantined until reboot,
including on failures. NVM mode retains about 2.27 MiB for the pinned image.
Reply parsing checks command identity/sequence, offset, length/status,
per-section and aggregate bounds. Empty end-of-section errors do not require
echoed success fields or a meaningful length field; no error payload enters
NVM section storage or its byte totals.
Reports retain only the optional error status and address source, never the
address value. Paging accepts its narrow legacy/long-group acknowledgement
forms while retaining the command queue/index/opcode checks.

## Implementation stages

1. Wake/access and state restoration: owner-confirmed on the physical E470.
2. INIT firmware/ALIVE with verified DMA shutdown: owner-confirmed on the E470.
   Paging, essential NVM reads, optional-section fallback and final metadata
   validation also passed on the physical E470. Next implement bounded INIT
   calibration and operational-firmware bring-up, then runtime regulatory setup
   before scanning or transmitting network traffic.
3. Implement scanning and bounded result handling, then secure association with
   an explicitly supported security mode. Report unsupported modes and failed
   authentication; never silently downgrade to an open network.
4. Integrate the working wireless link with existing IPv4, DHCP, DNS, sockets
   and HTTPS. Define explicit wired/wireless interface selection and profile
   ownership before enabling a second usable adapter; the current service owns
   only one adapter and one saved Ethernet addressing profile.
5. Add Network Settings scanning/join/disconnect controls and a deliberate
   credential-persistence design. Reuse shared focus conventions. Keep passphrases,
   keys and raw scan results out of public source, tests and diagnostics.
6. Validate disconnect/reconnect, wrong credentials, unavailable APs, radio
   disable, sleep/wake and sustained transfers on the physical E470. Preserve
   wired Ethernet and no-NIC boot behavior throughout.

## Integration and verification

`src/net/stack.h` already separates Ethernet-frame input/output from IPv4
services. Hardware selection, interrupts, recovery and profile handling are
currently coupled in `src/drivers/rtl8139.h`; define the shared device boundary
as the chosen WLAN backend requires it rather than duplicating DHCP/DNS/TCP.
Wireless association and security must complete before reporting a usable link.
Only diagnostic firmware/NVM actions are defined; there is no connection ABI,
saved credential format or automatic adapter switching yet. A successful clock
probe does not establish firmware or network readiness.

`make test-wifi` uses ASan/UBSan to check identity/BAR/power gates, bounded waits,
RF-kill polarity, DMA/IRQ suppression, state restoration, failures and device
loss. It also parses the actual pinned firmware and checks truncation, malformed
TLVs, paging layout, mutations, CPU/chunk order, 36-bit DMA addresses, ALIVE
framing, timeouts, error notifications and verified shutdown. Existing QEMU
network tests also check argument/no-target errors and the report on RTL8139,
unsupported E1000 and no-NIC boots. These do not emulate an Intel wireless card;
each hardware stage needs target-device evidence. Keep raw logs, scans,
credentials and firmware experiments local and ignored. Publish only sanitized
model-level outcomes.

NVM host tests additionally cover scheduler/paging DMA setup, command matching,
short/oversized and malformed replies, bounded padded replies (including a
full-size transport envelope), arbitrary returned types and upper-byte bits
without changing destination sections, header-only rejection diagnostics,
missing address overrides and factory
fallback, section/aggregate limits, timeouts, unverified shutdown and clearing
the private buffers. Test addresses are synthetic. QEMU cannot validate the
physical NVM or radio behavior.

Register facts were checked against FreeBSD 14.2's
[CSR definitions](https://github.com/freebsd/freebsd-src/blob/releng/14.2/sys/dev/iwm/if_iwmreg.h)
and [PCI transport](https://github.com/freebsd/freebsd-src/blob/releng/14.2/sys/dev/iwm/if_iwm_pcie_trans.c).
The controller/firmware match follows Linux v6.12's
[device table](https://github.com/torvalds/linux/blob/v6.12/drivers/net/wireless/intel/iwlwifi/pcie/drv.c)
and [8265 configuration](https://github.com/torvalds/linux/blob/v6.12/drivers/net/wireless/intel/iwlwifi/cfg/8000.c).
The probe implements only CSR handshakes. The bootstrap adapts the BSD/ISC iwm
protocol with notices in `third_party/iwl8265/DRIVER-NOTICES.txt`; unmodified
firmware provenance is in that directory's `UPSTREAM.json`.
