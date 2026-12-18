# Wi-Fi bring-up

## Saved networks on the standard USB

Build with `make usb-image` and write `wyzar-usb.img` to a dedicated USB.
Keep the previous USB for rollback. The optional `make profiles-image`
target still builds a separate test image with the same boot configuration.

1. Boot the USB and check `net wifi` for `Wi-Fi profile key: ready`.
   Storage also needs a mounted writable data volume. If owner authorization
   is required, leave the TPM alone. This build requires an empty owner
   authorization and skips key creation when the owner is provisioned.
   A missing loader measurement or a failed TPM operation also leaves
   connections temporary. Do not clear the TPM or change its banks.
2. Select a test WPA2-Personal network in the tray or Settings. With
   **Connect automatically** checked, Wyzar saves the network after DHCP
   succeeds. This defaults on for a new network when storage has space.
   Uncheck it for a temporary connection. For an existing entry this turns
   off automatic connection and keeps the network available for manual use.
   Press **Connect** to use its saved key. **Change password** opens the
   password field. A replacement is saved only after successful DHCP,
   including for manual profiles. Settings
   > Network > Wi-Fi > Saved networks also offers **Save current** and
   reports failed writes. Up to six SSIDs can be saved.
3. Shut down and boot the same USB without reflashing or connecting Ethernet.
   The service scans for the most recently saved eligible automatic network
   in range. It can start before Settings opens. Use **Disable auto** to
   keep a profile for manual use and **Connect** while disconnected to retry.
   Opening the popup during a saved connection waits for the service,
   including its bounded retry. Without a scheduled automatic connection,
   a background startup survey populates the popup. Hidden results expire
   after one minute and a new scan revalidates cached rows before joining.
   The `Saved Wi-Fi at startup` line in `net wifi` identifies the startup
   decision and initial scan attempt number without exposing network names.
4. Confirm **Forget** twice to remove one profile. Removing the active
   profile disconnects it. Removing the last one deletes the profile file.

### Recovery and removal

A different TPM, bank, boot measurement or damaged file can lock the list.
Wyzar preserves the locked file and blocks replacement. If possible, restore
the original boot files and boot conditions on the same laptop while keeping
the data partition intact. Reflashing the whole USB overwrites the data.
Otherwise confirm **Reset Wi-Fi** twice, reconnect and save again. Reset
works even when the file cannot be decrypted. There is no password bypass.

Before removing WyzarOS, use **Reset Wi-Fi**, verify the list is empty,
then shut down. Remove the WyzarOS installation and any backups you no
longer need. Reset only disconnects Wi-Fi and deletes Wyzar's profile store
at `/etc/wifi.v1` on the ext4 data volume. It leaves other OS data intact.
No Wyzar TPM object, NV index or firmware key needs removal. PCRs represent
boot measurements and do not store Wi-Fi profiles. Deletion is logical.
Flash remnants or old copies could still be usable under the same boot
conditions. Rotate the network secret if those copies are a concern.

### Security limits and tests

The EFI stage checks event log replay and a PCR 4 change across loader
loading. Limine pins the configuration and boot payload hashes. A transient
TPM primary uses a policy for PCRs 0, 4 and 7, preferring SHA-256 and
accepting the weaker SHA-1 bank on the E470. HMAC-SHA-256 derives the
profile key. The session and primary are flushed. The kernel encrypts
SSIDs, auto flags and password-equivalent WPA2 PMKs together using
ChaCha20-Poly1305 with a fresh nonce. The passphrase is never saved.

The standard USB does not enforce Secure Boot. The live key is in
memory and the TPM exchange is unencrypted. Mutable software, compromised
firmware, physical access and replay of older valid files remain risks.
Use a test network. An OS update can require saving networks again.

Run `make test-profiles` for storage and software TPM tests, then
`python3 tests/qemu_tpm_handoff_test.py` after building the image
for virtual boot checks. Physical radio and cold-boot tests still need
the E470.

## Dual-band station support

The ThinkPad E470 connected on channel 40 with the Intel 8265 using the
managed station path. Sustained transfers and sleep/wake on this band
still need hardware verification.

The Intel 8265 passively surveys up to 36 Canadian primary channels. It
intersects the 1–11, 36–64, 100–144 and 149–165 channel sets with the
adapter and firmware maps. The first two diagnostic mask lines retain the
original 1–11 and 36–48 layout. The new 5 GHz counts in `net wifi` cover
the whole survey and omit network names and addresses.

Joining uses WPA2-Personal CCMP, a 20 MHz primary channel and legacy rates.
The station waits for a fresh matching 5 GHz beacon before transmitting
and uses OFDM on that band. Both maps must allow 20 MHz operation and
firmware must report CA. Active scanning remains disabled. Channels
149/153/157/161/165 are candidates when unrestricted. Channels 36, 40, 44
and 48 are available to the managed station for indoor use only. The
picker labels these candidates and the connected view shows the channel.
Automatic selection and reconnect can use them without a separate prompt.
Use this build indoors in Canada. Disconnect and disable Wi-Fi before
leaving the indoor environment. The OS cannot detect that transition.
DFS channels
stay passive pending channel-switch handling and verified shutdown timing.
See [ISED RSS-247 sections 7.3.1 and 7.3.6](https://ised-isde.canada.ca/site/spectrum-management-telecommunications/en/devices-and-equipment/radio-equipment-standards/radio-standards-specifications-rss/rss-247-digital-transmission-systems-dtss-frequency-hopping-systems-fhss-and-licence-exempt-local)
and [Intel channel flags](https://codebrowser.dev/linux/linux/drivers/net/wireless/intel/iwlwifi/iwl-nvm-parse.h.html).

Both pickers, the shell and the reconnect service group exact WPA2 SSIDs.
The driver keeps the last AP with a bound DHCP lease for each of up to
four networks in RAM. Each preference expires after ten minutes of uptime
since the last successful sample.
Each encrypted profile records the last successful DHCP band, the last
successful 5 GHz channel and the band of the most recent unexpected link
loss. A lease on the affected band clears the loss hint. A successful
2.4 GHz lease preserves the remembered 5 GHz channel. Older profiles
learn these hints on use. Forget and Reset Wi-Fi remove them.

Startup tries the preferred saved network's remembered 5 GHz channel
first unless 5 GHz was the last band to drop. A fresh eligible match
at −67 dBm or stronger can finish the survey early. Otherwise scanning
continues. A dropped band gets a 20 dB penalty when an eligible alternative
is at least −72 dBm. Recovery checks known alternate channels for the same
network before revisiting the failed channel.

To test, get a 5 GHz lease, then cold boot without reflashing. Check
`Saved first channel` and `Previous link loss` in `net wifi` during
automatic connection. Check the actual connected channel separately.
The profile key still depends on the boot measurements. Reflashing a USB
overwrites its data and a new build may require saving the network again.

The popup, Settings and reconnect service use the same automatic ranking.
Only eligible WPA2 candidates with the exact same SSID compete. Without
history, 5 GHz gets a 10.5 dB advantage at −67 dBm or stronger. After a
2.4 GHz lease the threshold to switch is −65 dBm with an 8.5 dB advantage.
After a 5 GHz lease the threshold to stay is −71 dBm with a 13.5 dB
advantage. Below the entry threshold a previous 2.4 GHz connection gets
a 3 dB margin. Extra 2.4 GHz strength above −57 dBm only breaks ties.
This hysteresis keeps small fluctuations from repeatedly changing bands.
A recently successful peer can get a further 1 dB preference.
The driver lowers the priority of up to four individual APs for 60 seconds
after a link loss, transmit failure, authentication decline or reason 8
disconnect during authentication. A new lease clears that peer's penalty.
Radio disable and reboot clear the temporary peer histories.
An early popup selection waits for further passes if the remembered AP
has not appeared. No access point identities are written to disk or reports.

Two recoverable failures on a band of the same network within 60 seconds
lower its priority for 60 seconds from the latest failure. A new lease
on that band clears the penalty. Before the first lease, a second failure
can trigger one final attempt on the other band if the survey showed an
alternative at −76 dBm or stronger. A fresh survey must confirm eligibility,
matching SSID and security, a different AP, and no recent failure penalty.
One exception uses the same final attempt budget. If the first AP sends
reason 8 during authentication and the opposite band sends reason 1
after M2 before M3 within a minute, the first AP can be tried again.
It must be at least −72 dBm both times on the same channel and its band
must remain outside cooldown. The exception expires on connection or
radio disable and leaves the failure history intact until success or expiry.
The driver still requires verified DMA shutdown before retrying. A healthy
connection stays in place. There is no periodic background roaming.

Test close to a dual-band AP and again farther away after disconnecting.
Verify the selected band in Settings, address assignment and a download,
then sleep and wake. For triage share only the 5 GHz counts, selected
channel and failure stage. Keep network names and credentials private.

### Managed station behavior on channels 36–48

[Linux mac80211 station setup](https://github.com/torvalds/linux/blob/master/net/mac80211/mlme.c#L1238-L1247)
uses the disabled-channel flag when checking a proposed station channel.
[The Intel regulatory translation](https://github.com/torvalds/linux/blob/master/drivers/net/wireless/intel/iwlwifi/iwl-nvm-parse.c#L1532-L1539)
keeps the indoor restriction separate from radar and no-initiating-radiation
flags. [Active probing](https://github.com/torvalds/linux/blob/master/net/mac80211/scan.c#L979-L989)
and [beaconing](https://github.com/torvalds/linux/blob/master/net/wireless/chan.c#L1639-L1667)
have separate checks. This driver supports joining an existing AP only.
It never creates a hotspot, initiates an independent network or sends
scan probes. On 5 GHz it checks the selected AP's beacon, including BSSID,
SSID, RSN, timing and radio channel, before sending authentication.
An indoor Country IE hint is optional. The beacon identifies the AP and
does not establish the location of the laptop.

An authentication response with status 37 means the AP declined the
request before the WPA2 handshake. After verified DMA shutdown, the
service can make one fresh scan and try a different eligible BSSID with
the same exact SSID and WPA2-CCMP security. After loss of a working
connection this is permitted even when the first reconnection attempt
used part of the three-retry budget. Only one decline can trigger this
search per recovery. A second refusal, an exhausted budget or a survey
with only the declining AP ends recovery and clears the cached key.

For 60 seconds after a decline, lost link or transmission failure, a fresh manual scan ranks the declining
AP behind other eligible peers of the same network. It stays selectable
if it is the only option. Turning Wi-Fi off clears this RAM-only preference.
The decline line records the attempt number, eligible alternatives in its
survey, automatic retry number, other matching WPA2 peers seen and eligible
in the retry survey, and selected retry channel. A zero retry number means
no automatic retry started. A zero channel means no retry target was chosen.
These counters contain no network names or device addresses.

### Location signals and diagnostic counts

Keep both pickers free of location prompts. The current driver can determine
the country and channel restrictions but cannot independently determine
whether the laptop is indoors. A restriction on a channel describes its
permitted use. It does not report the position of the receiver.

- [Intel MCC response and geographic flags](https://github.com/torvalds/linux/blob/master/drivers/net/wireless/intel/iwlwifi/fw/api/nvm-reg.h)
  describe the regulatory profile. The documented geographic flag concerns
  5 GHz traffic parameters. No indoor-position signal was found there.
- [Windows connection task](https://learn.microsoft.com/en-us/windows-hardware/drivers/network/oid-wdi-task-connect)
  permits vendor selection among access points. The interface does not
  document Intel's indoor decision on this adapter.
- [Linux indoor-only channel guidance](https://github.com/torvalds/linux/blob/master/include/uapi/linux/nl80211.h)
  discusses mains power and AP control. ACPI `_PSR` reports external power
  but cannot distinguish a wall outlet from a portable supply. A beacon
  cannot establish the AP power source or which side of a wall received it.

For an E470 survey, boot fresh, run `net wifi survey CA`, then check
`net wifi` after completion. The hexadecimal pair `Indoor-only candidates /
CA indoor hints` counts eligible APs on channels 36–48 and the subset
advertising CA with environment byte I.
The second number only counts hints within the first group. A zero pair
leaves the environment hints on all other APs unknown.

The 5 GHz channel line assigns each observed entry to one category.
OK means the channel passes the station policy. DFS includes radar flags.
Map covers the remaining country, band, validity or width checks. The three
counts sum to the 5 GHz total.

The separate uniform flag counts can overlap any channel category.
Intel defines bit 7 as uniform spreading. The managed station follows
an existing AP's channel. As in the [Intel Linux regulatory mapping](https://codebrowser.dev/linux/linux/drivers/net/wireless/intel/iwlwifi/iwl-nvm-parse.c.html#1560),
the flag alone does not exclude a station candidate. The firmware domain,
validity, width, radar, indoor and fresh 5 GHz beacon checks still apply.
The 2.4 GHz line reports total observations, channel approvals and the
number of entries with any metadata failure. For zero channel approvals
check the firmware domain and channel masks first.

If the firmware still reports a different country after three passive
passes, the driver waits up to 500 ms for a late country notification.
It uses the new notification if available or queries the current domain
once more. A persistent mismatch blocks association and appears in the
Wi-Fi popup and Settings. The world domain (`00`) remains unconfirmed.
Nearby AP country counts never override the firmware decision.

The firmware domain history shows the initial code and the code after
each completed pass in hexadecimal. Compare the last entry with
`Firmware domain` to see whether the final recheck changed it.
The matching AP count includes only entries advertising the final
firmware country. A match cannot identify which AP influenced firmware.

The last mismatch line survives later connection attempts until reboot.
It lists the count of completed three-pass connection scans ending in
a conflicting domain, the latest such attempt number, its initial domain,
three pass results, final domain after recheck, firmware source and count
of APs advertising that final domain. All values are hexadecimal.

The failures line counts hidden names, incompatible security, missing or
invalid beacon timing, and unsupported or missing rates independently.
These failures can overlap each other and a channel restriction.
Counts refer to the private survey table before mesh grouping.
Missing or ambiguous hints never grant access.
The survey can measure how often this matters without transmitting or
retaining names in the diagnostic report.

For the E470 test, use Find networks indoors after a fresh boot. Connect
to the mesh and check the selected band in the popup or Settings. A
channel 40 connection should display `5 GHz, ch 40 (indoor only)`.
Verify DHCP and a download, then reconnect after sleep. A separate
survey is optional and does not exercise authentication.

## E470 firmware diagnostic

The E470 reported `_CRS memory marked read-only`. The kernel leaves those
ranges untouched. To check the independent pre-boot path, run `make tpm-probe`.
The resulting `build/tpm-probe.img` is a separate x64 UEFI diagnostic.
Writing it replaces the target disk contents. Use a blank spare USB drive
and keep the WyzarOS USB separate. Alternatively, on a spare FAT32 drive
without a bootloader, copy `build/tpmcheck.efi` to `EFI/BOOT/BOOTX64.EFI`.
Use the one-time UEFI boot menu. The diagnostic is unsigned. If the firmware
declines to launch it, leave boot security settings unchanged.

The diagnostic reads the UEFI SecureBoot variable and submits the kernel's
TPM2_GetCapability command through the firmware
[TCG2 protocol](https://github.com/tianocore/edk2/blob/master/MdePkg/Include/Protocol/Tcg2Protocol.h).
The E470 query passed with Secure Boot disabled. The follow-up run confirmed
that both the TPM and UEFI list SHA-1 and SHA-256, with only the SHA-1 PCR
bank active. Intel PTT was enabled. The Security Reporting Options submenu
showed only SMBIOS Reporting. Keep Wi-Fi credentials in RAM on this configuration.

The diagnostic checks the UEFI active bank query separately from the
capability bitmap. On TCG2 1.1 it reports whether the bank change entry
point exists and reads the firmware result of any previous request.
A present entry point may be a stub or require physical confirmation.
The diagnostic never calls SetActivePcrBanks. Leave TPM and boot settings
unchanged during diagnosis.

On the E470, GetActivePcrBanks confirmed SHA-1 alone. Windows reported
TPMDigestAlgID 4. The firmware exposed the bank change entry point and
reported no previous request. The diagnostic requires agreement between
the two UEFI queries and TPM inventory for SHA-1 and SHA-256 before
running the read-only boot PCR check.

For other machines, record the TPM listed/active and UEFI supported/active
lines or the unavailable message. No PCR values are displayed. Leave bank
settings unchanged. Press a key to return.
It does not access disks, provision the TPM or write firmware variables.
Success checks the pre-boot transport only. WyzarOS still needs a trusted
boot and credential release design before automatic unlock can be enabled.
Run `python3 tests/qemu_tpm_probe_test.py` with OVMF and swtpm to exercise
USB boot with no TPM, TIS and CRB.

### Measured boot and Secure Boot

The USB stage loads Limine through firmware before reading the TPM. It
replays the selected bank's event digests for PCRs 0, 4 and 7 and compares
all three results with TPM2_PCR_Read. It supports TCG 2 crypto-agile logs
and legacy SHA-1 logs. The standalone diagnostic covers its own boot only.
The E470 has confirmed PCR readability. Replay on the laptop still needs
hardware testing.

`net wifi` reports Secure Boot and UEFI event log status independently.
A match only shows consistency with the TPM at that point. It does not
authenticate event descriptions or establish an approved baseline.
Missing, malformed, truncated or mismatching logs never count as a match.
The check is diagnostic and leaves credentials in RAM.

For a separate signed image, run `make all` then use the following in WSL
with a dedicated signing key outside the repository. The corresponding
certificate must already be trusted for firmware to accept both stages.

```sh
python3 tools/make_usb_image.py --output wyzar-signed.img \
    --sign-key /external/boot.key --sign-cert /external/boot.pem
```

Use a new output name for each build. The ordinary USB target is unsigned.
Neither builder enrolls keys or changes firmware. Never use the test
keys on hardware.

### Windows signing workstation and E470 preflight

Build with `make all` first. From PowerShell 7.4 or later on a trusted
workstation, use `./tools/sign_usb.ps1 -Initialize` once to generate the
USB signer and build `wyzar-signed.img`. For future builds omit
`-Initialize` and pass a new name such as `-Image wyzar-signed-2.img`.
The WSL distribution needs sbsigntool or a trusted directory containing
sbsign and sbverify specified with `-SigningBin`.

The Windows account protects the RSA signing key with CurrentUser DPAPI
under `%LOCALAPPDATA%\WyzarOS\SecureBoot`. This development key depends on
the Windows profile. The same user can decrypt it. Only run reviewed code
on the signing host. Plaintext signing material passes through memory in
PowerShell and WSL. Keep private material off USB media and out of Git.
The public certificate is exported to `build/secure-boot/usb-v1.cer`.

Run `python3 tests/qemu_signed_usb_test.py` in WSL to test the actual
read-only image against disposable firmware before and after adding the
certificate to db. The original test signer must still boot afterward.
This does not test Windows or Lenovo firmware.

On the E470, put `tools/check_secure_boot.ps1` and the public CER together.
Run `./check_secure_boot.ps1` from elevated Windows PowerShell in that
directory. This inventories trust and checks for the exact certificate.
Names alone cannot establish that a particular Windows binary will boot.
Keep recovery material private. Preserve PK, KEK, dbx and existing db
entries. If the firmware offers only reset or replacement operations,
stop. The intended change is an authorized addition to db only.
Until enrollment and recovery have been resolved, leave Secure Boot
unchanged. A signed image launched with enforcement disabled does not
validate hardware Secure Boot.

### Secure Boot test in QEMU

Run `make test-secure-boot` from the project root in WSL. In addition to
the OS toolchain, the test uses a C compiler, OpenSSL, QEMU x86, OVMF
with the 4 MiB Secure Boot firmware, swtpm, sbsigntool and
`virt-fw-vars` from python3-virt-firmware. It creates a private temporary
directory for a disposable signing key, VM variable stores and boot disks.
It leaves the normal USB image, physical TPM and platform keys alone.

Each run enrolls a new test certificate in a temporary OVMF store. A
signed copy of the diagnostic must report Secure Boot enabled and an
active SHA-256 PCR bank. The unsigned diagnostic must be rejected.
The test embeds a digest of the generated configuration into a copy of
Limine before signing it. The configuration disables editing and pins the
kernel, initrd and init executable with [Limine file hashes](https://github.com/Limine-Bootloader/Limine/blob/v11.1.0/CONFIG.md).
Both the USB stage and Limine are signed. An unsigned child must be rejected.
The intact image must reach the WyzarOS shell with Secure Boot enabled and
matching PCRs. Four separate boots change
one byte in the configuration or one of those three files. A timeout
fails the test. Each case requires an explicit integrity rejection.

The signed loader is trusted only in that virtual machine. This test
covers the boot files through init. It does not authenticate later files
from writable storage, demonstrate PCR-bound unlock on hardware or make
the standard USB bootable with Secure Boot enabled.

On the E470, inspect Security > Security Chip and Security > Secure Boot
in [ThinkPad Setup](https://download.lenovo.com/pccbbs/mobiles_pdf/e470_e470c_ug_en.pdf).
Record which PCR bank options are visible and exit without saving. Keep
recovery keys private. [Changing PCR banks can affect BitLocker](https://learn.microsoft.com/en-us/windows/security/hardware-security/tpm/switch-pcr-banks-on-tpm-2-0-devices).

## Hardware-backed storage groundwork

The target is unattended connection at boot on an enrolled machine. The
portable image still keeps credentials in RAM. On the E470 the firmware
advertises [ACPI TPM2 start method 2](https://raw.githubusercontent.com/torvalds/linux/master/include/acpi/actbl3.h).
The boot probe looks up MSFT0101 and checks its current resources (_CRS).
It accepts writable FixedMemory32, single-base Memory32, and fixed,
untranslated consumer memory in DWord, QWord and extended QWord descriptors
below 4 GiB. It reports missing or undecodable _CRS separately from read-only,
unsupported, empty or absent memory. The E470 first reported "no writable
fixed resources", which could have meant any of those cases. The later
E470 run identified read-only memory. The kernel stops before bank
selection because even a PCR read needs a writable command buffer.
The standalone `build/tpm-probe.img` confirmed SHA-1 PCRs 0, 4 and 7
were readable on the E470 through UEFI.

Normal USB images now start `build/wyzarboot.efi` as `EFI/BOOT/BOOTX64.EFI`.
It runs the same read-only check without prompting, publishes a versioned
status in an EFI configuration table, and starts `EFI/BOOT/LIMINE.EFI`
on the same partition. No PCR values, credentials or firmware variables
are saved. Limine passes the system table and EFI memory map to the
kernel. The kernel accepts the report only from runtime data and displays
it in the boot log and `net wifi` with a `UEFI:` prefix. This result
describes the probe after Limine loads and before it executes. Later boot measurements can
change the PCR values. This unsigned USB path is separate from the signed
QEMU experiment. Keep firmware settings unchanged.

Run `python3 tests/qemu_tpm_handoff_test.py` after `make usb-image`
to boot disposable snapshots with CRB, no TPM and TIS. If no valid report
is available (including direct Limine boots), the kernel retains its
original ACPI checks. Once the
resources and _DSM start function are verified, it sends a single TPM2_GetCapability
request for the PCR banks and, if eligible, one TPM2_PCR_Read.
It uses the [MSFT0101 start convention](https://github.com/torvalds/linux/blob/master/drivers/char/tpm/tpm_crb.c)
and bounds the wait for completion. It does not provision the TPM or change
PCRs. The other start methods report inventory only.

Run `net wifi` before connecting and report only the TPM2 interface and
capabilities lines. Both probes prefer SHA-256 when PCRs 0, 4 and 7 are
allocated together, otherwise they accept SHA-1 with the same coverage.
They verify the returned selection and digest lengths without printing
values. A read error ends the check without trying a weaker bank.
The ACPI fallback checks readability only. The UEFI probe also replays
the event log as described above. The current boot path has no
verified policy covering the kernel,
initrd, modules and credential consumers. Before saving credentials, verify
those measurements, bind release to the approved boot chain, and test
update and recovery behavior. No password or PMK should be stored alongside
an unprotected unlock key.

For offline testing, `python3 tests/wifi_tpm_policy_test.py` uses swtpm and
tpm2-tools with a private Unix socket and random test input. It checks
SHA-256 preference and SHA-1 compatibility using separate disposable
simulators. Both use SHA-256 policy digests and check reboot, wrong bank,
alternate TPM and changed-PCR cases. PCR 16 is a synthetic
test register only. `python3 tests/qemu_tpm_inventory_test.py` boots the
ISO with two emulated transports. Run these separately from other QEMU tests.

The tray switch applies for this boot. Off cancels pending connection
attempts, requests driver shutdown and blocks new firmware requests.
Turning it back on allows manual discovery. Settings hides unnamed results
and places its controls directly below the visible rows.

## Wi-Fi service (ABI 41)

Opening the taskbar Wi-Fi popup starts discovery when the adapter is idle.
The popup and Settings can show the first passive pass during discovery.
In the popup, select a WPA2 network and press Connect during a scan.
The driver can finish at the next pass boundary if the network meets the
channel and security checks. It matches the exact SSID bytes and security
type against the final results before handing off the password. Settings
waits for final results before accepting a selection.

Closing the popup clears unsubmitted passwords. Quick reopenings reuse
the active scan for five seconds. After that the popup keeps display rows
in RAM for up to one minute from dismissal and validates selections with a
fresh scan. An already submitted connection continues in the background.

The owner can request a preview with NET_WIFI_SCAN_PREVIEW_VERSION. Version
one continues to wait for final results. A full 32-entry survey prioritizes
visible, usable WPA2 entries over hidden and unsupported ones.

The tray animation follows the service handoff from either interface.
Sleep releases the private survey table while the service retains ownership
of its pending reconnect. Opening the popup during wake waits for that
reconnect. Explicit disconnect or switching Wi-Fi off cancels it.

Find networks above Network Settings repeats the scan. The popup retries
a transient survey failure once. If the selection period expires, existing
rows stay visible but require a new scan before joining. While connected, the
popup shows the last survey with the active network first and its live signal.
To switch from either picker, click a different eligible row and enter
its WPA2 password. Enter or Connect submits. The existing connection
continues while editing. The driver reserves a replacement service,
invalidates the previous reconnect generation and waits for verified
shutdown before giving the new service the radio. The switch briefly
interrupts traffic. A failed switch leaves the adapter disconnected.

During an explicit switch from a confirmed connection, the worker can
carry validated INIT calibration and NVM data in RAM across a verified
shutdown. Only the designated replacement service can use it within five
seconds on the same device and firmware images. The driver restarts
operational firmware with fresh queues and checks the country again.
If this startup fails before regulatory approval and shutdown is verified,
the driver retries once with full initialization.

The first passive pass on a switch or automatic reconnect prioritizes
channels previously observed for the target network, starting with its last
successful AP when available. Channels with frequent Canadian country
beacons fill remaining slots. The first pass covers up to eight prioritized
channels. If the firmware still reports the world domain, the second pass
widens to up to twelve channels. The final fallback covers the full allowed
survey set. Every pass respects current firmware and NVM maps. A cached
country observation only influences listening order.
The connected network list retains earlier rows after a short pass. A cached index
never authorizes a transmission. Settings reads display rows through
action 45, which omits BSSIDs and checks the linked generation.

The timing line in `net wifi` gives elapsed milliseconds for firmware
startup and scanning, selection including user input, authentication
and association, WPA2, and network activation through DHCP binding.
A dash indicates an incomplete stage. The first channel count is hex.
The next line shows time through the first and final scan passes, then
time to the first DHCP ACK and from that ACK to binding. These times
describe the current attempt only. The second pass channel count is decimal.
`Automatic retries` counts service retries in this recovery, excluding a
manual switch. The band line compares the original channel with the latest
selection. Recovery time runs from verified shutdown through a new DHCP
lease, including backoff and subsequent retries. A dash means the lease has
yet to be observed. A new manual scan or switch resets these fields.

Back clears the field and Escape dismisses the popup. The list groups matching WPA2 access
points and scrolls beyond five entries. The radio worker owns this discovery
until handoff. Cancelling a popup scan checks the owner and generation.

Settings still sends a 48-byte request through action 44 with a derived PMK.
Both entry points check owner, scan generation and eligibility before and
after loading a fixed embedded userspace ELF. The internal 128-byte stack
record carries either the Settings PMK or the popup passphrase. A switch
also includes the target SSID so the replacement service can match the
fresh survey by exact name and security. The service
derives the key for tray connections. The sender and service clear the
temporary secret buffers.
The service owns the scan and session until disconnect or final failure.
Settings can exit while authentication, CCMP, renewal and reconnect continue.
Nothing saves the PMK across a reboot.

While the initiating picker stays open it keeps its previous rows visible
during a connection attempt. A final failure requests one fresh survey using
NET_WIFI_CONNECT_REFRESH. The kernel checks the original picker PID and
generation and waits for the service to exit. Disconnect, radio off, sleep
and a new manual scan invalidate this permission. Old rows cannot submit a
connection. Settings restores password focus only if the same compatible
SSID appears again. The popup requires selecting a fresh row.

### Stage 6 E470 checks

1. From both the popup and Settings, enter a deliberately wrong password.
   Check that the caret blinks, the tray bars animate, the list stays visible
   and a fresh selection becomes possible without pressing Find networks.
   Confirm the field is empty. Repeat with a test AP switched off during join.
2. Connect successfully, close Settings and run a sustained download. Verify
   the tray settles at signal strength after DHCP and the transfer completes.
3. While connected, choose a different network. Cancel once and verify
   the first link survives. Submit from the popup, switch back from Settings,
   and check the timing line. Disconnect, reconnect and switch to Ethernet. Check that no background
   survey overrides the change. Turn Wi-Fi off mid-attempt and verify the
   slashed icon. Turn it on again and check for a small cross beside the Wi-Fi arcs while disconnected.
4. Sleep and wake while connected. Verify session reconnect, then disconnect
   and scan again. Report outcomes only, without passwords or network names.

For live encrypted data, completed short/long retry-limit failures (0x82
and 0x83 in the [Intel TX status table](https://codebrowser.dev/linux/linux/drivers/net/wireless/intel/iwlwifi/fw/api/tx.h.html#363))
count as lost packets. After a loss the next encrypted data frame uses
another enabled TX antenna when available. A successful completion clears
the streak. The fourth consecutive loss ends the attempt and uses existing recovery after verified
shutdown. No protected frame is resubmitted. Authentication, association,
EAPOL, disconnect, malformed responses, timeouts and other errors stay strict.
A live encrypted data transmission waits up to two seconds for its original
completion. The driver counts completions received after the first second
under `Late data TX completions`. Missing completions and loss of connected
beacons have separate timeout messages. Recovery still requires verified
DMA shutdown.

After successful association, a received deauthentication or disassociation
frame is reported separately from an authentication rejection. Check
`Disconnect reason (hex)` in `net wifi` for the reason from that frame.
For a failure during WPA2 setup, `net wifi` keeps numeric details from
the first and latest failed joins across automatic recovery. When the retry
also fails, the earlier record appears under `Initial failure before retry`.
Its channel is decimal. The latest failure channel and both attempt numbers
are hexadecimal. A new manual scan or switch starts a separate recovery
history. A link loss after a lease also starts a new history. The latest
failure and total count remain available until reboot.

M1 and M3 count incoming
key messages accepted into the driver queue. M2 counts successful firmware
transmit completions. Neither event confirms that the other endpoint
accepted a message's contents. Filtered counts EAPOL frames that reached
the session filter and failed its format checks. Source mismatch counts
EAPOL frames addressed to this station from the selected transmitter with
a different source address. These frames remain excluded. Earlier radio
and frame checks can also discard traffic.

Intervals use local observation times for the latest messages, rounded
down to milliseconds. A dash means missing or out-of-order observations.
The signal line compares the selected scan entry, the strongest eligible
same-network candidate on the other band, M1 and the disconnect frame.
No peer identifiers, key material or frame contents appear in this trace.
Reason 1 alone does not explain why the peer disconnected.

If a link drops after obtaining an address, the failure record shows the
last matching beacon's signal and age at detection plus the consecutive
transmit losses. The taskbar samples beacon strength for the current AP.
Two bars correspond to −72 through −61 dBm. A last sample may remain
visible when new beacons stop arriving. The driver checks for more than
five seconds without a matching beacon at half-second intervals. These
measurements describe the original link even when the recovery attempt
fails during authentication on a different band.

When an open-system authentication request completes with TX status
0x82 or 0x83, the driver can try a second enabled antenna once in the
same protection window. It checks the radio, cancellation, channel
permissions and 5 GHz beacon freshness again. This retry excludes
association responses, WPA2 frames and encrypted data. Check
`Authentication antenna retry` for the current attempt.

If the adapter completes transmission successfully but no matching
authentication reply arrives within 400 ms, the driver can send one more
open-system request within the original response window. Both retry paths
share a single extra request. Check `Authentication reply retry` for this
case. If the AP stays silent, verified DMA shutdown allows the service to
try another eligible AP using its existing recovery budget.

The first failover delay is 200 ms. Before the first DHCP lease the
service allows one recovery attempt for a transmit failure, a peer
disconnect after association, or a reason 8 disassociation during
authentication. That early disconnect ends the attempt before WPA2.
The service waits for verified DMA shutdown and prefers another eligible
access point for the same network. It can retry the original access point
if no alternative is available.
After a usable lease, the service can reconnect up to three times. A new
lease must stay usable for 30 seconds before that budget resets. The popup
keeps its list read-only during recovery and leaves reconnects to the service.

The tray shows a small cross beside the Wi-Fi arcs while the radio is on
and disconnected. A slash indicates Wi-Fi is off. The arcs animate during
connection and show signal strength once connected. The popup displays a local network name and distinguishes
address acquisition from a bound lease. Use Network Settings to choose a network.

## Persistent connection history (ABI 40)

The E470 owner confirmed a working ABI 40 connection and reported about 50%
load on Core 0 and 50% compositor load on Core 1 while connected. Disconnecting
or switching to Ethernet cleared both. The connected worker now drains one
receive snapshot and sleeps without spinning for a millisecond first. Settings
also paces routine UI updates independently of the packet loop. Compare idle
load on the E470 with Settings open and closed, then check an HTTPS transfer.
Find Networks separately drove the firmware worker to 97% CPU on the E470.
Scan completion and the three 500 ms country notification windows now sleep
between receive checks, using elapsed time for the deadlines. Waiting for
network selection, the WPA2 exchange and the bounded data trial also use a
single receive snapshot before sleeping. Measure the worker and compositor
during discovery, while the list is open and after connecting. These changes
still need physical CPU measurements.

Settings uses the kernel monotonic tick for UI pacing and WPA2 deadlines.
Clock action `PLATFORM_CLOCK_MONOTONIC_MS` takes zero buffer and size and
returns elapsed milliseconds without reading the RTC. Older kernels fall back
to the full clock query. Discovery and selection poll every 16 ms. Once the
queues are idle for eight polls, the connection owner sleeps 8 ms between
checks. Pending frames and authentication use the fast 1 ms loop.
Once networking is established, a valid queue snapshot also confirms the
session owner and generation. This avoids fetching session details on each
idle wake. An invalid snapshot falls back to the session query immediately.
For E470 comparisons, allow 30 seconds per sample with Settings closed and
traffic quiet. Compare Rainbow open, closed, then open again. Note whether
the change lasts beyond the first Task Manager refresh.

The persistent driver publishes NETWORKING only after the interface is ready.
After a retry, `net wifi` retains the latest driver failure for this boot,
including stage, command, EAPOL counts and channel when known. If another
failure triggered the retry, its details follow the latest failure. The current
attempt number marks the start of the separate session snapshot. DHCP and
traffic counters from an older data session are excluded. A successful
shortened scan is marked `passed (early selection)`.
The failure count excludes explicit cancellations
and cannot distinguish every userspace failure. Record the Settings message
if a connection fails. Keep network names, addresses and credentials private.

The E470 also reached DHCP backoff after WPA2 completed. Settings now shows
offer, confirmation, conflict checking and retry states. Wi-Fi broadcasts DISCOVER with a preference
for unicast replies, alternates the broadcast reply flag on retries and
begins REQUEST with the latest DISCOVER preference. Both 500 ms address
conflict checks still run before binding. Exhausted Wi-Fi attempts wait five seconds before a new
transaction. Ethernet retains its existing retry policy. The report counts
DISCOVER and REQUEST attempts, replies reaching the client, accepted offers, ACKs, NAKs and conflicts since
DHCP was enabled. Initial frame transmission failure allows one fresh attempt
after verified shutdown. Firmware DMA and ALIVE waits yield during startup.
Check scan responsiveness and address acquisition on the physical adapter.

ABI 41 moves background work to the separate Wi-Fi service.
The owner reads queue readiness through DATA_INFO before requesting frames.
The radio worker polls every 6 ms when quiet, and the shared network service
can sleep for 10 ms until incoming Ethernet data wakes it. Active traffic
returns to shorter intervals. Measure idle CPU with the window closed.

Sleep records a reconnect request before stopping the radio. The owner stays
alive through automatic discovery even with no window. On the first request
after wake the worker checks PCI identity, restores D0 and reclaims a cleared
BAR only at its original address with decoding and bus mastering disabled.
Failed preflight before DMA exposure permits a later attempt. Unverified DMA
shutdown still blocks reuse. Test Sleep with Settings closed, wait for
automatic reconnection and verify a download, then disconnect and rescan.

Open **Settings -> Network -> Wi-Fi**, find networks, select an eligible row,
enter the password locally and Connect. The taskbar Wi-Fi popup shows connection
status and opens these Settings controls or disconnects. The separate Wi-Fi
Setup catalog entry is retired. The historical trial app remains only a private
test harness; image refresh removes its two reserved installation paths.

A dedicated userspace service handles encryption, key renewal and reconnect
after the picker exits. Another Settings window can inspect the connection,
switch networks or disconnect. Initial and renewed key installation
precede acknowledgement; duplicate messages never reset CCMP packet numbers.
The supplicant handles AP-initiated pairwise four-way renewal and encrypted
GTK updates, with separate old/new receive state during transitions. It retains
the PMK in private RAM only for renewal and bounded reconnect attempts. Manual
disconnect/final failure clears it. Nothing saves a password or PMK to disk.

Connecting explicitly selects Wi-Fi after authentication. The existing
`Stack`/`Services`/`SocketTable` provide DHCP, DNS, diagnostics and native sockets;
there is no second DHCP/TCP implementation. Switching interfaces invalidates
old transports. Wi-Fi uses a volatile DHCP configuration; the saved Ethernet
profile is preserved. **Use Ethernet** restores that profile and disconnects
wireless. Ethernet profile editing is disabled while Wi-Fi is selected.
Explicit disconnect or interface selection supersedes delayed retries from an
older connection owner. Automatic starts check both owner and epoch atomically.
`net reset` requests a clean RAM-only reconnect. `net wifi` updates connection
fields at checkpoints; register fields remain a boot snapshot.

The radio worker bounds individual operations while permitting an ongoing
session, checks radio state, beacon loss and owner responsiveness, and verifies
DMA stop on exit. Reconnect reuses owned DMA only after verified shutdown;
uncertain shutdown blocks another attempt. Sleep requests stop before parking;
the RAM-only owner can retry after wake. RF loss retries are bounded and rescan
the same network for a permitted candidate; seamless roaming is not implemented.

Validate on the E470: connect with Ethernet unplugged, acquire an address, use
DNS/ping and HTTPS Download, close Settings and repeat, reopen Settings, then
disconnect/reconnect and use Ethernet. Test Sleep/wake and a radio toggle with
metadata-only reporting. Do not run a diagnostic firmware job before connecting
on that boot. Pairwise/group renewal, persistent radio operation, reconnect and
Sleep/wake still require physical evidence. Current support remains CA,
WPA2-Personal/AES-CCMP and permitted 2.4 GHz channels 1-11 at 20 MHz.

Software validation passed on 2026-12-15: host sanitizers/security and owner
lifecycle tests; native Settings connection with GTK renewal/retry and replay
rejection; shared encrypted DHCP/DNS/ping/TCP HTTP/UDP after closing Settings;
Ethernet return/profile preservation; taskbar popup/Settings navigation; Ethernet
profile persistence; existing three-NIC and socket/service regressions; ext4 app
retirement/user-data preservation; syscall stack limits; stock ISO/USB boots.
Production Settings/package/firmware/notices and USB archive CRC were verified,
including the preserved +360-minute clock correction. These software checks do
not replace physical Intel radio, rekey, reconnect and Sleep/wake acceptance.

The owner requested saved credentials immediately after this Settings milestone,
including Connect automatically and Forget network, with a deliberate storage
and protection design. Broader reliability/hardware expansion follows that.

Updated 2026-12-15. The checkpoints below record the earlier bring-up work.
The ABI 40 candidate above extends the hardware-accepted initial trials.
The inventory photo confirms Intel Dual Band Wireless-AC
8265: `8086:24fd`, subsystem `8086:1130`, PCI revision `88` (hex). The photo stays
outside the repository; only these model-level identifiers are retained.

## Earlier controller checkpoints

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

## Calibration and operational checkpoint

ABI 34 adds the explicit `net wifi runtime CA` command. On a fresh boot run it
directly, wait several seconds, then run `net wifi`. It includes the accepted
INIT/NVM steps, so do not run a different Wi-Fi checkpoint first. The owner
confirmed this checkpoint passed on the physical E470 on 2026-12-15:
INIT calibration, operational ALIVE/paging, calibration replay, regulatory
discovery and verified final DMA shutdown. The firmware reported the world
domain, with 15 passive candidates and zero active candidates in the host subset.
Only these sanitized outcomes are retained; the raw report stays local.

The worker sends valid-antenna and PHY configuration commands using the pinned
firmware's INIT calibration defaults. It collects bounded PHY database records
and requires INIT completion plus complete, contiguous channel groups. A radio
switch change, malformed record, firmware fault or deadline stops the attempt.
Command replies and unsolicited calibration notifications may interleave; both
are processed before RX slots are returned to the device.

After verified DMA shutdown, the same owned allocation is reused to boot the
container's separate operational image. The worker initializes its command
queue/paging, configures coexistence/antennas, replays the private calibration
records and sends operational PHY defaults. The two phases each retain the
ten-second bootstrap deadline; calibration completion has a three-second wait.
The diagnostic retains about 2.4 MiB until reboot. It never returns published
pages to the general allocator, including across the internal restart. Private
NVM, address and calibration contents are cleared after verified final shutdown.

Regulatory discovery queries the firmware's current domain with the upstream
GET_CURRENT flow. The host's explicitly requested Canada setting restricts the
initial subset to channels 1–11 and 36/40/44/48, intersected with supported bands,
NVM validity and the returned firmware map. It does not forge a BIOS/cellular
location or use the OEM MCC test API. A world domain may provide passive
candidates but contributes no active candidates. Active candidate counts also
require firmware domain CA, both active flags and no radar/DFS restrictions.
These are discovery results, not permission to send network traffic.

Look for `Runtime checkpoint: passed`, `INIT calibration: passed`,
`Operational ALIVE: yes`, `Operational paging: yes`, `Calibration replay: passed`,
`Regulatory discovery: passed`, `Checkpoint error: none` and
`Firmware DMA disabled: yes`. Failure reports include phase, last command,
record counts and protocol header fields, never calibration bytes or addresses.
The worker stops after this checkpoint; scanning and joining need subsequent
hardware validation and implementation. The agreed first join target is
WPA2-Personal with AES/CCMP. WPA3 is a later extension; no credentials should be
sent through chat or written into source/tests/reports.

The scan-result parser (`src/net/wifi_scan.h`) is implemented and host-tested,
and the new passive checkpoint connects it to validated legacy RX frames. It bounds management
frames/IEs, classifies RSN suites and required protection, keeps at most 32
private BSS entries, expires stale entries and escapes nonprintable SSID bytes
for local display. Open/WEP/WPA1, non-CCMP, enterprise/SAE-only and
required unsupported protection are not classified as the supported WPA2 target.
The parser stores no passphrases, keys or PMKIDs and exports no identifiers to
`/run/wifi.txt`. It does not implement the WPA2 handshake.

## Passive discovery checkpoint

ABI 35 adds `net wifi scan CA`. Run it directly on a fresh boot, without first
running a firmware/NVM/runtime command; all share one attempt per boot. It
includes the accepted calibration/operational steps, configures an empty
auxiliary queue/station and PHY contexts, then requests one undirected passive
UMAC scan. The channel list remains restricted to the 15-channel host subset
intersected with NVM, supported bands and the firmware map. Active dwell and
SSID selection masks are zero, and passive-to-active conversion is disabled.
The probe template is never selected for transmission. No association, key or
network-data command is exposed. A scan has a four-second completion deadline.

After several seconds run `net wifi`. Expected metadata includes `Passive scan:
passed`, scan status `01`, `Checkpoint error: none` and `Firmware DMA
disabled: yes`. RX processing bounds PHY/MPDU lengths, checks CRC/status and
uses the trusted receive channel before parsing management frames. Firmware
country notifications may trigger a fresh regulatory query using their actual
source; AP Country IEs do not directly authorize transmission. Even a returned
Canada map does not bypass the later association/security gates.

In the same Terminal, `net wifi networks` displays the private snapshot with
escaped names, channel, signal and security classification. At most 32 rows
remain in kernel RAM; another process cannot retrieve them. Rows are cleared
on failed scans, Sleep, a new job, or when a departed owner is detected. Results
for standalone scans are published only after verified DMA shutdown. The
association trial below publishes a frozen snapshot during selection. The metadata report contains
counts/status only and never SSIDs, BSSIDs or credentials. Do not share the
network-list output or use actual networks as public fixtures.

The owner confirmed passive scanning passed on the physical E470 on 2026-12-15:
auxiliary/scan setup ready, successful completion, valid received beacons,
private local results, no checkpoint error and verified final DMA shutdown.
The raw report and network identifiers remain outside Git. The first physical
attempt passed runtime bring-up but hit a
firmware fault at auxiliary ADD_STA (command 18), before scan setup or received
frames; final DMA shutdown was verified. The pinned image advertises STA_TYPE
API bit 30 and ADD_STA v10. The candidate now selects its 48-byte command and
AUX_ACTIVITY type even with legacy RX, instead of incorrectly tying that choice
to the RX API. Metadata/version mismatches fail before scan commands. Host tests
cover v10, the separate legacy v7 branch and mismatched/unsupported versions;
the revised candidate subsequently passed on hardware. Auxiliary API/size/status
appear in the metadata report, without any station address.
Zero results after a completed scan can also mean no visible AP in the subset.
Secure joining and continuous wireless networking remain subsequent stages.

The single-pass scan returned the world firmware domain and zero host active
candidates. ABI 36 adds `net wifi survey CA`: three passive scans with distinct
UIDs, a 500 ms notification interval after each, and a 14-second survey-phase
deadline. The owner confirmed on the E470 that this flow selected firmware
domain CA from its actual Wi-Fi source and yielded matching firmware/NVM
active permission on channels 1–11 with 20 MHz support. The initial 5 GHz
subset remained restricted. No country, BIOS/cellular source or test API was
forged. This validates the regulatory discovery gate, not a wireless link.

Metadata now separates the conservative host candidate count from raw firmware
valid/active, NVM active, firmware/NVM 20 MHz and restricted channel masks. Bits
0–10 correspond to channels 1–11 and bits 11–14 to 36/40/44/48. Restricted is
the union of radar and indoor limitations, including Canadian channels 36–48. Country IE
CA/other/absent counts are diagnostic only and never grant TX permission.

The private cache keeps one row per BSSID. The terminal now groups exact raw
SSID bytes with the supported WPA2 classification, shows the strongest signal
and access-point count, and separately retains the strongest permitted initial
2.4 GHz candidate for selection. Hidden/unsupported entries stay separate.
Grouping does not prove a shared trusted network or implement roaming.

## Managed association trial

ABI 37 adds an explicit management-frame trial on a fresh boot:

```text
net wifi associate CA
```

After about 15 seconds, use `net wifi networks` in the same Terminal and then
`net wifi choose <number>` for a permitted candidate. Do not run another Wi-Fi
job first. Selection expires after 60 seconds; `net wifi stop` cancels it.
This mode publishes a frozen, process-owned scan snapshot while firmware stays
running for selection. Sleep is excluded until the worker stops. No identifier
or passphrase is added to the metadata report.

The original 2.4 GHz trial required the actual CA firmware map, both NVM and
firmware VALID/ACTIVE/20 MHz flags, channel 1–11, and no radar/indoor/uniform
requirements. It also needs supported PSK/CCMP RSN, a known legacy basic-rate
set, a beacon interval of at least 16 TU and valid DTIM metadata. The worker
initializes Smart FIFO, MAC/PHY/binding, an AP queue/station and bounded session
protection. Three-segment management TX is matched to its exact queue/index
before reusing the DMA buffer. Radio changes, AP status failures, malformed
responses, timeouts, cancellation and owner departure stop the trial.

The trial sends open 802.11 authentication and RSN association, validates AP
identity/status/AID, then sends deauthentication and verifies DMA shutdown.
It submits no WPA2 keys, EAPOL or network data and does not change the wired
backend. Expected metadata includes authentication/association yes, completed
management trial, no checkpoint error and DMA disabled. The owner confirmed
this full management trial passed on the E470: session protection, open
authentication, RSN association, three successful management transmissions,
deauthentication and verified DMA shutdown. This is not a usable wireless
connection yet.

The first physical trial completed MAC setup and binding, then failed the
session-protection reply checks before any management TX. DMA shutdown was
verified. The revised candidate accepts a zero-status time-event acknowledgement,
as upstream iwm does not use that field as scheduling proof, but still requires
a matching, successful event-start notification before TX. Explicit error bits,
wrong type/context, malformed replies, missing/failed starts and header failures
remain rejected. New metadata reports only reply size, flags, status, event type,
MAC context ID and a local rejection reason; no network identity is included.
The subsequent physical run confirms the acknowledgement status is zero;
the matching successful start and completed association validate this
compatibility change. Raw reports and AP identifiers remain outside Git.

## Historical WPA2 security foundation (ABI 38)

The standalone UI described here is retired; use the ABI 41 Settings controls above.

ABI 38 adds an owner-only, bounded WPA2 handshake trial. On a fresh boot, open
**Wi-Fi Setup** from Start, choose **Find networks**, select a compatible network,
enter its password locally and choose **Check password**. Finish selection
within 60 seconds. Do not run a terminal firmware/scan job first. The initial
target remains Canada, permitted 2.4 GHz channels 1-11 and WPA2-PSK/CCMP.
The password editor accepts 8-63 ASCII characters, masks every character and
has no clipboard export/history. Deleted tails, cancellation, failure and exit
clear its buffer. PMK derivation happens before association; the password and
temporary PMK are cleared before the radio starts authentication.

The new actions are `NET_WIFI_HANDSHAKE` (29), `NET_WIFI_SESSION_GET` (30),
`NET_WIFI_EAPOL_RECV` (31), `NET_WIFI_EAPOL_SEND` (32) and
`NET_WIFI_HANDSHAKE_DONE` (33). Private session metadata is 300 bytes and the
bounded EAPOL transfer is 1040 bytes; versions and reserved fields are checked.
Rows, RSN and the station address remain process-owned RAM. Eight RX slots and
one pending TX slot enforce ownership/generation and bounded data. The kernel
accepts only exact M2/M4 PSK/CCMP payloads from the owner, constructs the AP-bound
802.11/LLC frame itself and waits for the matching hardware TX completion.
RX checks CRC, trusted channel, AP/source/destination, direction, fragmentation,
encryption state, QoS/A-MSDU, LLC and bounded EAPOL-Key headers. The short trial
temporarily enables data reception before a persistent associated MAC context;
these strict kernel checks prevent other frames from reaching the owner.

The app checks M3 MIC/ANonce/replay, unwraps and validates GTK/RSN, installs its
private software CCMP contexts, confirms installation and sends M4. Completion
requires M4's controller TX acknowledgement. The worker then deauthenticates
and verifies DMA shutdown. Its five-second budget starts before setup and fits
inside the 5000-TU protection event. It sends no IPv4 data, saves no credentials
and does not change Ethernet profiles or interface selection. Expected UI result
is **Password verified. Disconnected safely.**, with no checkpoint error,
owner-confirmed key installation and DMA disabled in `net wifi`.

The owner confirmed this WPA2 trial passed on the physical E470: the full
M1-M4 exchange, owner-confirmed key installation, clean deauthentication and
verified DMA shutdown. No raw report, credential or AP-specific value is
retained in Git. The native QEMU synthetic-AP fixture checks
the real app, password UI, owner syscalls and independent Python M2/M4 MIC/GTK
crypto, with no Intel radio emulation. A usable persistent link still needs
associated-MAC timing/quota setup, rekey, lifecycle/reconnect handling and shared
IPv4/interface integration. Keep all actual names/passwords/reports out of Git.

`user/wifi/` contains a separate TF-PSA configuration, PMK/PTK/MIC/unwrap/CCMP
helpers, an initial four-way handshake and managed-station software CCMP frame
adapter. Known-answer, simulated-AP, replay, key-install and cleanup tests pass
under ASan/UBSan. A private native probe also passes under WyzarOS/QEMU and
refuses missing hardware entropy. The bounded ABI 38 app now connects these
components to the EAPOL transport for physical verification. Rekey handling,
persistent driver service, IPv4/interface selection and Network Settings
integration remain.
See [the component notes](../user/wifi/README.md). No real credential or capture
is a test fixture; keys remain private RAM and are never diagnostic output.

## Encrypted IPv4 trial (ABI 39)

The native Wi-Fi Setup app now runs a bounded encrypted DHCP/gateway-ARP check
after the accepted WPA2 exchange. It promotes the associated MAC using a fresh
trusted beacon, programs the firmware airtime quota and removes the temporary
protection event before network traffic. Passwords and software CCMP keys stay
in app RAM. Owner/generation-bound queues carry plaintext Ethernet to the app
and ciphertext to the adapter, with the reverse path authenticated by the app.
IPv4 and ARP use private instances of the existing `Stack` and `Services`; no
DHCP implementation is duplicated and the saved Ethernet profile is untouched.
A lease must pass conflict detection and any offered gateway must answer ARP.
The data phase is bounded to 20 seconds, then deauthenticates and verifies DMA
shutdown. Rekey requests abort; persistent service/reconnect remains later work.

The physical E470 report confirms this data path passed: associated MAC/quota/
protection release, WPA2 key installation, a conflict-checked DHCP lease,
gateway ARP, clean deauthentication and verified DMA shutdown. This validates
the bounded trial; persistent connections and OS-wide wireless remain pending.
Only this model-level outcome is retained; the raw report stays outside Git.
To reproduce, flash the refreshed image, boot
fresh and open Start -> Wi-Fi Setup. Use Find networks, select a permitted row,
type the password locally and choose Check Wi-Fi within the selection window.
Do not start a terminal firmware/scan trial first: one firmware job is allowed
per boot. Expected: **Encrypted DHCP check passed. Disconnected safely.**
Then read `net wifi`: no checkpoint error, associated MAC/quota/protection
released all yes, data phase 03, DHCP bound, flags 0f and DMA disabled yes.
Share metadata only, never the password or raw scan identities. This check
does not make wireless available to other apps. Host/native fixtures and the
physical encrypted DHCP/gateway-ARP trial pass.

## Implementation stages

1. Wake/access and state restoration: owner-confirmed on the physical E470.
2. INIT firmware/ALIVE with verified DMA shutdown: owner-confirmed on the E470.
   Paging, essential NVM reads, optional-section fallback and final metadata
   validation also passed on the physical E470. Bounded INIT calibration,
   operational-firmware bring-up and regulatory discovery passed in the runtime
   checkpoint on the physical E470 on 2026-12-15.
3. Passive scanning, regulatory survey and bounded local results passed on the
   E470. Management authentication/association/deauthentication also passed.
   The ABI 38 local masked WPA2 and ABI 39 encrypted DHCP/gateway-ARP trials
   also passed on hardware. Next keep the link with RAM-only credentials,
   rekey support and disconnect/reconnect handling. Report unsupported modes and failed
   authentication; never silently downgrade to an open network.
4. Integrate the working wireless link with existing IPv4, DHCP, DNS, sockets
   and HTTPS. Define explicit wired/wireless interface selection and profile
   ownership before enabling a second usable adapter; the current service owns
   only one adapter and one saved Ethernet addressing profile.
5. Add Network Settings scanning/join/disconnect controls. Reuse shared focus
   conventions, then add saved credentials immediately after this integration,
   as requested by the owner. Include Connect automatically and Forget network,
   with an explicit storage/protection design. Keep passphrases,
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
ABI 41 supports managed connections and manual Ethernet selection.
Saved credentials require the profile key described above. A successful clock
probe does not establish firmware or network readiness.

`make test-wifi` uses ASan/UBSan to check identity/BAR/power gates, bounded waits,
RF-kill polarity, DMA/IRQ suppression, state restoration, failures and device
loss. It also parses the actual pinned firmware and checks truncation, malformed
TLVs, paging layout, mutations, CPU/chunk order, 36-bit DMA addresses, ALIVE
framing, timeouts, error notifications and verified shutdown. Existing QEMU
network tests also check argument/no-target errors and the report on RTL8139,
unsupported E1000 and no-NIC boots. These do not emulate an Intel wireless card;
each hardware stage needs target-device evidence. Passive-scan models also
check command versions/layouts, disabled probe/active flags, auxiliary/PHY setup,
legacy ACKs, CRC/bounds, completion/UID/status, firmware country hints, radio
disable/timeouts, shutdown failures and owner/generation checks for private rows. Keep raw logs, scans,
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
