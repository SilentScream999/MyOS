# Native WPA2 security work

ABI 40 adds an ongoing mode used by Settings. The shared owner lives in
`../wifi_client.h`; the old Wi-Fi Setup package is an unbundled private fixture.
Ongoing mode retains a PMK only in RAM for pairwise renewal and reconnect,
validates encrypted GTK updates, installs before acknowledging and preserves
packet numbers when keys are unchanged. Frames retains prior receive keys for
transition traffic; the old pairwise key exposes only EAPOL. Manual disconnect
and final failure clear private state. No credentials are persisted.
ABI 41 hands the PMK to the embedded wifi-service through a one-use private
stack record. The Settings process exits when its window closes.

The management and WPA2 trials passed on the physical E470. The ABI 39
`wifi_check.wiz` candidate extends the owner-only EAPOL transport with an
encrypted DHCP/gateway-ARP trial. The physical E470 report confirms that data
trial passed, including clean deauthentication and verified DMA shutdown.
The trial disconnects afterward and provides no public persistent interface.

`crypto.h` uses the existing pinned TF-PSA dependency for PBKDF2-HMAC-SHA1,
PTK derivation, EAPOL MICs, RFC 3394 unwrap and AES-CCM. The Wi-Fi configuration
is separate from HTTPS. The first target is an ASCII passphrase of 8–63 bytes,
a raw SSID of 1–32 bytes, WPA2-PSK and CCMP-128. There is no open/TKIP/enterprise/
SAE fallback. Buffers must not overlap, and caller-owned secret buffers must
be cleared when no longer needed.

`handshake.h` implements the initial four-way handshake with a ten-second
deadline. It pins the AP identity and advertised RSN IE, generates SNonce with
PSA's secure RNG, checks replay counters/ANonce/MIC and unwrap integrity, and
requires explicit key-install confirmation before exposing message 4. Valid
duplicate message 3 is acknowledged without reinstallation or PN reset. Rekey
handling remains a required follow-up before a persistent connection is ready.
An abort requires the integrating service to disconnect and remove installed
keys; clearing this object alone does not stop a radio.

`frames.h` provides software CCMP for three-address managed-station Ethernet
frames, including ordinary non-QoS and QoS receive frames, pairwise/group keys
and group RSC. It validates AP/address binding, encryption, MIC and replay state
before exposing Ethernet data. Fragmentation, A-MSDU, four-address bridging and
HT-control frames are rejected. This code does not select an interface, perform
association or authorize kernel IPv4 traffic by itself.

`platform.cpp` uses a private bounded native heap and the existing secure-random
syscall, with no weak entropy fallback. `build.mk` provides the isolated native
archive and private native probe, without adding a background app or modifying
the existing TLS configuration. Credentials are not saved or formatted into
diagnostics.

`passphrase.h` implements bounded masked editing without clipboard/history,
clears deleted tails and is cleared before association after PMK derivation.
The native window in `user/wifi_check.cpp` groups local scan results and derives
the PMK before selecting the AP. The kernel session transports only bounded
EAPOL-Key M1/M3 and exact M2/M4, with private process/generation queues. M4 is
exposed only after software key installation; the owner confirms completion
only after its hardware TX acknowledgement. The worker then deauthenticates
and verifies stop. Passwords and derived keys never enter a kernel report/file.
The initial handshake fits the five-second protection window. ABI 39 then
promotes associated-MAC timing/quota and extends the bounded trial to encrypted
DHCP/ARP. Private shared IPv4 services exchange Ethernet through the app CCMP
adapter; keys remain in userspace. Rekey requests fail closed and disconnect.

`make test-wifi-security` runs ASan/UBSan known-answer and protocol tests with
public/synthetic data. Anchors include the public IEEE PMK vector, independent
Python HMAC/AESCCM results and [RFC 3394](https://www.rfc-editor.org/rfc/rfc3394).
The AP model checks handshake retransmissions/failures, key-install boundaries,
frame integrity and replay handling. `make test-wifi-security-qemu` runs a native
probe with and without hardware entropy; this does not emulate an Intel radio.
The public BSD protocol-reference notices are in `PROTOCOL-NOTICES.txt`.
