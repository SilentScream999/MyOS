# Networking

## Shared wireless interface service (ABI 41)

Settings -> Network now includes Wi-Fi discovery, masked local password entry,
connect/disconnect and Use Ethernet; the taskbar has Wi-Fi status and controls.
When the selected wired interface has link, a monitor icon opens Network
settings. It disappears on link loss or when Wi-Fi takes over.
The standalone Wi-Fi Setup entry is retired. The dedicated userspace Wi-Fi service handles
CCMP, rekey and bounded reconnects independently of Settings. The kernel
selects the shared IPv4/DHCP/DNS/socket services only after authentication.
Wi-Fi uses volatile DHCP and preserves the saved Ethernet profile. Switching
back restores Ethernet and invalidates older transports. Passwords/PMKs are
RAM-only; saved credentials are the agreed next stage after this integration.
The bounded E470 encrypted-data trial passed; this combined persistent candidate
still needs E470 DNS/HTTPS, reconnect, radio and Sleep/wake validation.

Networking selects one Ethernet adapter: RTL8139 in QEMU or the experimental
RTL8168GU backend (PCI `10ec:8168`, runtime XID `509` / MAC version 42) for the E470.
Physical initialization and a 1000 Mbps full-duplex link are confirmed, and basic
owner MSI/reset/Sleep-wake checks looked correct. Extended stress remains pending.
It implements automatic
DHCP, DNS hostname resolution, PID-owned UDP and TCP sockets, static IPv4, ARP,
and ICMP echo requests/replies. Applications can use concurrent TCP streams,
listening sockets, nonblocking I/O and readiness polling through syscall 240.
The native Terminal provides `net`, retaining the original bounded diagnostic
TCP/HTTP commands through syscall 239.
[HTTPS Download](HTTPS.md) adds verified userspace TLS 1.2/1.3 and bounded file
downloads. The owner confirmed basic HTTPS/UI operation on the physical E470;
extended transfer and entropy-health validation remain follow-ups.

Build and boot with `make run-network` under WSL/Linux. This uses QEMU user-mode
networking without host port forwarding. The ordinary `make run` uses no NIC;
machines without a supported adapter still boot normally. `QEMU_NET` can override
the emulator arguments. ISO creation follows the existing USB-image update rules.

In the guest terminal:

```text
net status
net devices
net ping 10.0.2.2
net resolve example.org
net ping example.org
net tcp 10.0.2.2 18080 hello
net get 10.0.2.2 18080 /
net udp 10.0.2.2 18081 hello
```

DHCP starts on link-up unless a saved static profile selects manual addressing.
Boot reads the profile after mounting the system root and before DHCP starts.
Manual configuration is unnecessary for the default QEMU backend. `net status` reports the address, mask, gateway, DNS
server, DHCP state, lease time, packet counters and DNS cache hits. The example
addresses match QEMU's default user-mode subnet. The `example.org` commands use
the DNS service supplied by that backend and require its upstream connectivity.
To try HTTP, run
`python3 -m http.server 18080 --bind 127.0.0.1` on the WSL host in a directory
containing only test content, then use `net get` in the guest. The command displays
the raw HTTP response, including headers, and supports at most 4096 response
bytes. Choose a small fixture; directory listings may exceed that limit.

`net udp` sends a datagram and waits up to five seconds for an optional reply;
the example needs a separate UDP echo service on the WSL host's port 18081.

`net devices` lists PCI network controllers, including unsupported Ethernet and
wireless devices. It reports hardware IDs, revision, BARs and interrupt/power
capabilities from a bounded boot configuration snapshot. `net devices
/home/network-devices.txt` also saves the report atomically to an existing parent
directory. This command works without a supported adapter. The PCI snapshot does
not probe BAR sizes or read device MMIO. A separate live adapter section includes
the RTL8168 backend's captured XID, PHY ID, initialization result and error
counters, even if initialization fails. USB network adapters are not enumerated.
The report also includes interrupt mode/counts, worker wakes and reset/sleep
counters. Raw reports stay local; publish only sanitized technical outcomes.
The E470's confirmed PCI identity is recorded in [Hardware targets](HARDWARE_TARGETS.md).

`net wifi` reads the boot controller-access report in `/run/wifi.txt`. The first
Intel 8265 checkpoint recognizes the E470's confirmed identity, tests bounded
NIC/clock access and restores host/PCI settings without starting DMA or firmware.
The owner confirmed that access probe passed on the physical E470, with state
restored and the radio enabled. `net wifi firmware` (ABI 32) explicitly queues
one bounded INIT firmware/ALIVE test per boot. It stops the controller afterward;
read the result with `net wifi`. The owner confirmed INIT ALIVE and DMA shutdown
on the physical E470. `net wifi nvm` (ABI 33) starts INIT, configures paging and
reads essential NVM sections; it shares the one-attempt-per-boot limit. Reports
omit raw data and MAC addresses. The owner confirmed the full checkpoint passed
on the physical E470 on 2026-12-14, including paging, essential reads, factory-
address fallback, metadata validation and verified DMA shutdown. The ABI 34
runtime checkpoint (`net wifi runtime CA`) passed calibration, operational
firmware/paging, replay, regulatory discovery and DMA shutdown on the physical
E470 on 2026-12-15. ABI 35 adds `net wifi scan CA`, one bounded passive scan
including those accepted startup steps. The owner confirmed passive scanning,
local results and DMA shutdown passed on the E470 on 2026-12-15. The firmware
now selects CA through the ABI 36 three-pass passive survey, using the actual
firmware Wi-Fi location source. Joint firmware/NVM active permission and 20 MHz
support were confirmed for channels 1–11. ABI 37 adds a bounded authentication/
association/deauthentication trial; the owner confirmed it passed on the E470, including session protection, all management TX completions and verified shutdown. The owner also confirmed the ABI 38 WPA2 trial passed, including key-install confirmation, M4 and shutdown. ABI 39 adds a bounded encrypted DHCP/gateway-ARP check through the native Wi-Fi Setup app. It reuses private instances of the existing IPv4 stack and services, without selecting a public wireless interface or changing Ethernet profiles. The physical E470 report confirms encrypted DHCP/gateway ARP passed, including associated-MAC/quota/protection release and verified shutdown. Persistent connections and rekey remain pending. Selection uses a frozen owner-only snapshot; credentials and keys stay in app RAM.
`net wifi networks` reads the private snapshot in the requesting Terminal;
`net wifi` contains metadata only. Persistent connections, rekey and public wireless interface selection remain pending.
Other adapters retain wired selection. See [Wi-Fi bring-up](WIFI.md) for scope and physical validation.

`net reset` queues a bounded hardware reconnect while preserving the current
DHCP/static profile. Existing TCP streams fail and must be reopened. Reset runs
in the network worker, with no filesystem writes or NIC IRQ lock held during
MAC/PHY waits. Busy profile saves, diagnostics, sleep or another reset return a
busy result. `net status` reports MSI/PIC/polling service and interrupt/recovery
counters; `net devices` saves the fuller runtime report.

## E470 wired Ethernet validation

The experimental backend activates only a recognized RTL8168GU MAC signature;
another RTL8168 signature is reported as unsupported without resetting its MAC or
starting DMA. PCI revision `0x10` alone does not select the initialization path.
It uses the chip's ROM PHY firmware; external Realtek PHY firmware loading is not
implemented. There is no physical compatibility claim until the E470 test passes.

Boot the refreshed USB/ISO on the E470 with Ethernet connected. DHCP uses the
existing saved profile; `net dhcp` selects DHCP for the current boot if needed.
Run `net status` and save `net devices /home/e470-network.txt`. Check for XID
`509`, a ready adapter, the expected MAC, carrier/speed and a lease. Ping the
gateway shown by `net status`, then use `net resolve example.org`. For TCP, fetch
a small known file from a reachable LAN HTTP test server with
`net get <server IPv4> <port> /<file>`; the diagnostic response limit is 4096 bytes.
Unplug/reconnect the cable and repeat. Then check a cold boot and a warm restart.
If initialization fails, keep the inventory report and boot log: they identify
the signature and failed stage instead of assuming a different chip revision.
The current image includes MSI notifications and bounded reset/sleep recovery. Check
that `net status` reports MSI and its interrupt counter rises during gateway
pings. Run `net reset`, wait for reconnection and repeat ping/DNS. Reconnect the
cable, then test one normal OS Sleep/wake cycle and repeat. Keep the report local;
sharing the service mode and success/failure is sufficient for the first check.
The owner reports that these basic checks looked correct, with three successful
recoveries after several runs. Concurrent stream stress and extended repeated
sleep/power-cycle acceptance remain pending.

To restart automatic configuration, use `net dhcp`. To select static addressing:

```text
net config 10.0.2.15 255.255.255.0 10.0.2.2 10.0.2.3
```

The fourth (DNS) argument is optional. `net dns <IPv4>` changes the DNS server
for this boot. Static configuration disables DHCP; `net dhcp` enables it again.
Terminal configuration changes apply to this boot. Settings can save a profile
for subsequent boots. A zero gateway (`0.0.0.0`) restricts requests
to the configured subnet. Ping, UDP, TCP and HTTP commands accept either numeric
IPv4 addresses or hostnames. `net resolve <hostname>` performs an explicit lookup.
`net tcp`
sends up to 256 bytes; `net get` constructs an HTTP/1.0 request with a bounded
path and asks the peer to close the connection. Requests have an eight-second
total deadline. Successful ping timing includes ARP resolution. `net cancel`
releases the caller's request slot. Process departure also releases its slot;
another process cannot read or cancel its result.

## Network Settings

Open **Settings > Network** (or Ctrl+4 inside Settings). **Connection** shows the
Ethernet link, current IPv4/DNS addresses, and, at the normal window size, mask,
gateway, MAC and DHCP lease status. This reports local connectivity, not verified
internet access. **Automatic** uses DHCP for addresses and DNS; **Static** exposes
IPv4, mask, gateway and DNS fields. Selecting Static initially copies a current
DHCP lease when no static draft exists. A blank/zero gateway restricts traffic to
the local subnet; blank/zero DNS disables name resolution in static mode.

**Apply and save** validates the complete profile, saves it through atomic VFS
replacement, then reconnects Ethernet. Save failure keeps the live configuration
and draft edits. **Reload** discards edits and reads the current desired profile;
status refreshes preserve unapplied edits. A profile change fails existing TCP
connections, which applications must reopen. **Renew lease** restarts DHCP in
the background without changing the saved boot profile.

**Diagnostics** offers nonblocking Ping and DNS lookup, including resolve-then-ping
for hostnames, explicit cancellation and packet counters. These use the same
PID-owned diagnostic slot as `net`; a busy slot reports that another program is
using it. Closing Settings cancels its own pending check. Tab/Shift+Tab navigate
controls, Enter/Space activate buttons, and text fields support selection,
clipboard operations and navigation with the shared native text control.

One Ethernet profile is stored in `/etc/network.cfg`. DHCP mode retains the last
valid static fields for switching back; those fields do not override DHCP DNS.
Missing files select default DHCP. Malformed, incomplete or unknown-version files
select DHCP and report the invalid saved profile. Boot updates preserve the file.
Settings can save a profile without a supported adapter. In RAM recovery mode,
the page explicitly reports that the saved choice lasts for this session only.
Persistent saves require a mounted system root, as with other Settings choices.

## Implementation

- `src/drivers/rtl8139.h` discovers PCI ID `10ec:8139`, uses legacy C-mode I/O
  registers, and checks that its eighteen contiguous DMA pages fit below 4 GiB.
  The 64 KiB RX ring stages packets that cross its boundary; four 2 KiB TX buffers
  are reused only after hardware returns ownership. DMA stays pinned until reboot.
- `src/net/rtl8168.h` implements the RTL8168GU MAC/PHY and descriptor controller;
  `src/drivers/rtl8168.h` handles PCI D0/MMIO mapping, firmware interrupt masking
  and DMA allocation. Unsupported XIDs do not activate the controller. The initial
  backend disables endpoint ASPM/CLKREQ and EEE, uses no offloads, and advertises
  10/100 half/full and 1000 full duplex. One 82-page allocation below 4 GiB holds
  separate page-aligned rings, 128 RX and 32 TX buffers of 2048 bytes. A poll drains
  at most 64 frames; fragmented/error/oversized RX descriptors are discarded.
  TX ownership gates reuse and short frames are padded to 60 bytes. Published DMA
  stays pinned; failures suppress bus mastering and interrupt delivery. Fatal
  PCI/device errors stop the backend and report link loss. Recovery resets the
  stopped engine before reusing pinned DMA and rejects changed device/MAC
  identity. PHY firmware loading and additional XIDs remain pending.
- `src/arch/device_irq.h` reserves eight LAPIC device vectors (80–87) and uses an
  already enabled local APIC. `pci_msi.h` programs a single 32/64-bit MSI message
  to a physical destination APIC ID at most 255. Unsupported/failed routing
  retains polling; MSI-X and interrupt remapping are not implemented. RTL8139
  can use an unoccupied, nonreserved PIC line. Routes are never recycled while
  messages may remain in flight. ISR work is limited to masking the NIC and
  waking its worker; the common dispatcher sends the appropriate EOI.
- The worker drains at most 64 RX frames, handles all protocols and rearms
  interrupts after draining, with a final pending check to close MSI edge races.
  It waits atomically on events and deadlines: 10 ms for active protocol timers,
  up to one second as an idle IRQ watchdog, or 100 ms for polling fallback.
  Activity/owner departure explicitly wakes it. Repeated unclaimed INTx or
  watchdog-observed events without interrupts switch to polling, preventing
  a shared line or failed MSI route from trapping the system in an IRQ loop.
  Ring errors/overruns discard overwritten data. Unavailable adapters do not
  create a worker.
- Fatal PCI/device events queue at most three reset attempts with bounded
  backoff; exhausted recovery remains stopped until an explicit `net reset`.
  Saved/static settings survive recovery. S1/S3 hooks stop interrupts and bus
  mastering before sleep, then queue PCI D0/BAR restoration, MAC reset, IRQ
  rearming and profile application after wake. In-flight streams are failed;
  seamless transport continuation, wake-on-LAN, D3 power-saving policy and
  descriptor-stall watchdog recovery remain separate work. Physical E470 MSI
  and firmware sleep restoration still require validation.
- `src/net/stack.h` has no allocator or hardware dependency. It validates frame
  lengths, IPv4 headers/checksums, ICMP/TCP/UDP checksums, endpoints, and sequence/
  acknowledgment values. Fragmented IP packets are rejected. Reordered or
  duplicate TCP payload is acknowledged without appending it twice. Request
  retransmission, ARP retries, timeouts and response sizes are bounded.
- `src/net/udp.h` provides eight PID-owned endpoints, each with a four-datagram
  receive queue and a 1200-byte payload limit. Handles include a generation;
  stale or foreign handles cannot read/close a live endpoint. Eight bounded
  outgoing public datagrams share ARP resolution/retries, separate from DHCP
  and DNS control slots. Queue overflow drops the new packet and increments a
  counter. Empty datagrams are distinct from an empty receive queue. IPv4 UDP
  checksum zero is accepted; outgoing checksums are always supplied.
- `src/net/services.h` runs DHCP and DNS over UDP. DHCP uses transaction/MAC/
  server validation, bounded option parsing, two ARP probes before assignment,
  DECLINE/backoff on conflicts, acquisition retries, renewal/rebinding timers,
  NAK handling and lease expiry. Infinite leases are supported. Link loss clears
  dynamic configuration; link return acquires a fresh lease. Static addressing
  survives link changes. Configuration changes invalidate routes and DNS caches,
  clear queued UDP traffic, and abort active diagnostics as appropriate.
- DNS performs IPv4 A queries with matching server, port, transaction and question,
  bounded compression decoding, up to eight CNAME hops and retries. An eight-entry
  positive cache respects the shortest absolute TTL across the alias chain,
  capped at one day. Zero-TTL answers are not cached. NXDOMAIN/NODATA, server
  errors and truncated replies are reported separately; truncated replies do
  not silently become successful results. Cache entries are cleared on network
  or DNS-server changes.
- Syscall 239, described in `src/core/network_abi.h`, provides status,
  configuration, asynchronous ping/TCP/DNS start, UDP endpoint operations,
  response read and cancellation. The original 72-byte `NetworkInfo` and 280-byte
  `NetworkRequest` remain compatible; `NET_DETAILS` adds a 48-byte snapshot.
  All copied user pages are checked for presence, user access and write access
  when appropriate. The request/result slot is PID-owned and serialized with
  the driver. Status snapshots are public; response bytes belong to the caller.
  Dead processes release both diagnostic requests and UDP endpoints.
- ABI 28 adds `NET_PROFILE_GET`/`NET_PROFILE_SAVE` with a 28-byte `NetworkProfile`.
  `src/net/profile.h` shares strict IPv4/profile validation and bounded text
  encoding between kernel, Settings and tests. Saving reserves configuration,
  releases the NIC IRQ lock during filesystem I/O, then applies under the lock.
  Other configuration/diagnostic starts reject the reserved interval; native
  socket bind/connect/listen/send return AGAIN until the profile commits.
- `src/net/sockets.h` provides sixteen PID-owned generation descriptors through
  syscall 240 (`src/core/socket_abi.h`). TCP and UDP share one native socket API;
  the descriptor namespace is separate from VFS file descriptors. Closing or
  process departure releases ownership. Configuration/link changes fail active
  TCP sockets; applications inspect `SocketInfo.error` and reopen. Wildcard UDP
  bindings survive configuration changes with cleared queues; explicit old-IP
  bindings report a configuration error.
- `src/net/tcp.h` provides sixteen connection slots, including listeners,
  half-open children and connections still closing. Each stream has separate
  16 KiB send/receive rings and bounded out-of-order reassembly. Listen backlogs
  are 1–4; accept creates another owned descriptor. Streams have partial I/O,
  receive-window flow control, zero-window probes, MSS negotiation (up to 1200),
  Reno slow start/congestion avoidance and duplicate-ACK fast retransmit/recovery.
  RTT sampling follows Karn's rule; retransmission deadlines back off from at
  least one second to sixty seconds. Sequence comparisons handle wraparound.
  A rotating send budget shares the adapter among connections.
- Half-close drains queued writes before FIN, preserves reverse-direction data,
  and exposes EOF/read-half-close readiness. Detached-close/FIN_WAIT2 linger is
  bounded at sixty seconds; a live descriptor may continue receiving after write
  shutdown until its application closes it. Handshakes time out after thirty seconds. TIME_WAIT
  reserves ports for 240 seconds, using 64 compact tombstones after descriptor
  close, or retaining the connection if that table is full. Closing unread data
  aborts the connection. RST acceptance requires the exact next receive sequence;
  in-window nonmatching resets receive a challenge ACK. Unmatched reset replies
  are rate-limited.
- Shell output filters remote terminal control bytes. It does not interpret
  HTML or launch downloaded content.

## Scope and follow-ups

The native socket API is bounded and nonblocking. It does not yet implement
POSIX file-descriptor integration/inheritance, blocking kernel waits, socket
options, TCP window scaling, SACK, timestamps, ECN or keepalive. Socket operations
copy at most 4096 bytes at a time; UDP retains its 1200-byte datagram limit and
eight endpoint slots shared with the original diagnostic API. TCP bind ports
49152–65535 are reserved for the original diagnostic client; socket ephemeral
ports are 32768–49151. TCP connections can use any remote port.
TLS/HTTPS is supplied by the userspace [HTTPS Download](HTTPS.md) app. There is
no IPv6, Wi-Fi connection or proxy support yet; the Intel 8265 work currently
provides accepted calibration/operational diagnostics and a passive scan
checkpoint accepted on the E470. Multicast, loopback delivery and IP
fragmentation/reassembly are not implemented. DNS currently supports ASCII names
(including externally encoded punycode), A records and CNAMEs; it has no search
suffix expansion, negative cache, EDNS query extension, DNSSEC, AAAA lookup, or TCP
fallback. A reply requiring TCP produces an explicit error. DHCP option-overloaded
BOOTP fields and RFC 3396 option concatenation are not supported. Wider physical
NIC support, MSI-X/interrupt remapping and verified physical power-state
restoration remain separate stages. The original `net tcp`/`net get` diagnostic path still has its small
request and 4096-byte response limits; native sockets stream beyond those limits.

## Application sockets

Include `user/native_socket.h` in a freestanding C or C++ application; packages
using this API should declare `abi=27`. Numeric
IPv4 addresses and ports use host-order values, for example `0x0a000202` for
10.0.2.2. `native_socket_open(WSOCK_STREAM)` returns a positive descriptor.
`native_socket_connect` returns `WSOCK_IN_PROGRESS`; poll `WSOCK_OUT`, also
checking `WSOCK_ERR`/`WSOCK_HUP`, then inspect `native_socket_info` for state and
error. Connection errors stay available until close.

`native_socket_send` and `native_socket_recv` return bytes copied, possibly fewer
than requested. Retry `WSOCK_AGAIN` after polling the relevant readiness bit;
advance the buffer by the actual count. A stream receive returns zero at EOF.
`native_socket_shutdown(fd, 1)` closes only the write direction; continue reading
until EOF before closing. Servers bind, listen, poll `WSOCK_IN`, then accept until
`WSOCK_AGAIN`. `native_socket_wait` is an optional userspace poll/sleep helper;
the syscall itself always returns immediately.

For UDP use `WSOCK_DGRAM`, `native_socket_sendto` and `native_socket_recvfrom`.
Connecting a UDP descriptor selects/filters one peer; connecting to address/port
zero clears the peer. Receive consumes one datagram, setting `WSOCK_TRUNC` if the
buffer is too small. A zero-length datagram is readable and returns zero, whereas
an empty queue returns `WSOCK_AGAIN`. Bind before receiving to select a known
port. See [syscalls](../APIDocs/Syscalls.md) for action layouts and errors and
`tests/socket_probe.c` for a complete stream/datagram application example.

## Planned implementation order

1. **UDP transport — implemented:** validated datagrams, bounded receive queues and endpoint
   ownership, providing the foundation for DHCP and DNS.
2. **DHCP — implemented:** automatic address, mask, gateway and DNS-server configuration;
   lease renewal/rebinding, expiry and link-change handling.
3. **DNS — implemented:** hostname lookups with bounded parsing, retries and caching.
4. **General sockets and stronger TCP — implemented:** owned descriptors, concurrent
   connections, stream reads/writes, nonblocking readiness, flow/congestion
   control, retransmission and connection teardown/TIME_WAIT.
5. **Network Settings — implemented:** saved DHCP/static profiles, connection status and
   diagnostics, using the same controls as the terminal.
6. **Physical wired Ethernet — basic E470 manual acceptance recorded:** expand
   transfer stress and repeated sleep/power-cycle checks for the RTL8168GU
   backend, MSI service and bounded reset/sleep recovery.
   Extend shared services through PCIe/USB Ethernet backends across the
   [hardware fleet](HARDWARE_TARGETS.md): Surface Laptop 1, Surface Laptop 4,
   MSI B850 Plus Gaming WiFi motherboard and Acer Nitro 5 AN517-54. Inventory
   actual device IDs/revisions and dock adapters before selecting each driver.
7. **TLS/HTTPS — implemented, basic E470 acceptance recorded:** ABI 31 UTC/entropy
   services now support the pinned Mbed TLS client, public CA trust, mandatory
   certificate/time/hostname checks and a bounded cancellable GUI downloader.
   The owner confirmed the refreshed downloader works on the physical E470.
   Extended transfer and entropy-health validation remain follow-ups.
   See [HTTPS Download](HTTPS.md) for tests, usage and remaining protocol limits.
8. **Wi-Fi:** identify supported hardware, implement driver/firmware and secure
   association, then scanning/joining UI that reuses DHCP, DNS and socket services.
   This is the active next milestone; see [Wi-Fi bring-up](WIFI.md).

Each stage needs focused host tests and a usable QEMU milestone; physical driver
and power-state claims additionally require target-hardware verification.

## Verification

`make test-network` runs ASan/UBSan tests for address/mask validation, ARP/ICMP,
TCP handshake/close, duplicate/reordered data, malformed/truncated packets,
reset, retry, timeout, cancellation and response capacity. It also runs UDP
checksum/queue/handle tests, DHCP DORA/probe/lease/NAK/conflict/link cases, and DNS
matching, CNAME compression, cache TTL, malformed/truncated reply and retry tests.
It also covers 128 KiB TCP streams across sequence wrap, loss and reordering,
fast retransmit, RTO/backoff, receive-window exhaustion/reopening, half-close,
TIME_WAIT, reset validation, ownership/reaping, readiness, randomized loss/reordering,
long-lived half-close and concurrent
listen/accept over the complete Ethernet/ARP/TCP path.
Inventory tests cover unsupported/wireless identities, paired 64-bit BARs,
bounded capability walking, malformed pointers/cycles, truncation and report bounds.
RTL8168 mock-MMIO tests exercise supported/unsupported XIDs, MMIO BAR decoding,
initialization and reset/FIFO/ERI/EPHY/PHY timeouts, PHY advertisement, DMA
ownership, TX padding/full rings/wrap, bounded RX draining/wrap/error rejection,
ARP replies through the shared stack, link loss and fatal hardware events. These
tests validate software behavior; QEMU does not emulate the RTL8168GU hardware.
The host suite also covers MSI 32/64-bit layout/masking/readback and rejected
capabilities/destinations, interrupt fallback thresholds, bounded reset backoff,
sleep deferral and preservation of DMA/MAC identity across restart failures.

`qemu_network_irq_test.py` builds a private kernel using QEMU's EDU PCI device.
One-CPU and four-CPU runs each deliver 64 actual MSIs through the reserved vector
and LAPIC EOI path, waking a blocked worker. The same tests park/reconnect the
RTL8139, verify the same DMA allocation and reacquire DHCP. Normal images contain
no test backend. These checks cover the device hooks, not firmware S3 entry or
physical RTL8168 MSI/power behavior.

`make test-network-qemu` builds a private diskless test ISO and serves a local TCP
fixture. It checks invalid user pointers/configuration, pending-request exclusion,
80 pings and TX descriptor reuse, actual TCP bytes and
FIN exchange, the shell HTTP command, link down/up recovery, and inventory syscall
validation. Its ABI 30 runtime/reset test also verifies IRQ counters, asynchronous reconnect,
static profile restoration and ping after reset. Additional boots check an empty
inventory without a NIC and an unsupported E1000 that is inventoried while networking remains unavailable. It
leaves persistent USB images alone. Networking tests use QEMU's RTL8139; they do
not establish physical hardware compatibility.

The same target also runs `qemu_network_services_test.py` against an independent
Python Ethernet peer via QEMU's socket netdev. Its private `10.42.0.0/24` network
needs neither privileged host ports nor external servers. It verifies automatic
configuration, actual UDP data/empty datagrams/queue bounds/stale handles, DNS
A/CNAME/NXDOMAIN/truncation/wrong-ID/wrong-port replies, cache hits and TTL expiry,
one accepted renewal and rebind, forced lease expiry with a different reacquired
address, hostname commands, and automatic link recovery. IPv4 and UDP checksums
are independently checked by the peer. This supplements the original user-mode
networking tests rather than replacing the TCP/HTTP regression.

`qemu_socket_test.py`, also included in that target, uses independent host TCP
and UDP sockets. Three simultaneous native client connections each send and
receive 131117 bytes with partial I/O and backpressure. A host client connects
through a test-only QEMU port forward to a guest listening socket and verifies
a 30007-byte echo and FIN/EOF. UDP checks include connected peers, truncation and
empty datagrams. Invalid pointers/lengths and the no-NIC socket path are covered.
The test also verifies repeated 64 KiB receive-ring wrap with zero RX overruns.
It uses a private ISO and no external network service. Packet captures are saved
to `.storage-test/socket-test.pcap` for failure diagnosis.

`qemu_network_settings_test.py` uses a disposable 64 MiB system image and the real
Settings app. It checks invalid profile pointers/flags, busy diagnostics, save
failure without live changes, GUI static apply/save and an actual gateway echo
reply from Diagnostics, cold-boot restoration without DHCP packets before the
explicit GUI change, DHCP acquisition after switching
back, malformed-file fallback and no-NIC profile editing/saving. Host tests in
`make test-desktop-capture` cover text editing, keyboard navigation, compact
720x560 layout, failure messages, external changes preserving drafts, async DNS/
ping/cancellation and existing wallpaper controls.

On 2026-12-14, the owner confirmed the suggested manual Network Settings checks
worked and accepted the appearance. OS-wide Tab navigation is a requested
follow-up in [Next steps](NEXT_STEPS.md).

The owner also confirmed a successful `net ping` from the Start-menu Terminal,
reporting a 31 ms reply. This confirms that terminal workflow on that run.

Register references: [QEMU RTL8139 emulation, v9.2.0](https://github.com/qemu/qemu/blob/v9.2.0/hw/net/rtl8139.c)
and the [Realtek RTL8139 programming guide](https://www.bitsavers.org/components/realtek/RTL8139/RTL8139_ProgrammersGuide_199901.pdf).
RTL8168 register/PHY facts were checked against
[Linux v6.12 r8169](https://github.com/torvalds/linux/blob/v6.12/drivers/net/ethernet/realtek/r8169_main.c),
[its PHY configuration](https://github.com/torvalds/linux/blob/v6.12/drivers/net/ethernet/realtek/r8169_phy_config.c)
and [FreeBSD 14.2 re(4)](https://github.com/freebsd/freebsd-src/blob/releng/14.2/sys/dev/re/if_re.c).
MSI field/message facts:
[Linux PCI register definitions](https://github.com/torvalds/linux/blob/v6.12/include/uapi/linux/pci_regs.h)
and [x86 MSI layout](https://github.com/torvalds/linux/blob/v6.12/arch/x86/include/asm/msi.h).
The interrupt regression fixture uses the [QEMU EDU device](https://www.qemu.org/docs/master/specs/edu.html).

Protocol references: [UDP (RFC 768)](https://www.rfc-editor.org/rfc/rfc768),
[DHCP (RFC 2131)](https://www.rfc-editor.org/rfc/rfc2131),
[DHCP options (RFC 2132)](https://www.rfc-editor.org/rfc/rfc2132), and
[DNS encoding (RFC 1035)](https://www.rfc-editor.org/rfc/rfc1035).

## Browser receive-window progress

A successful stream receive wakes the shared network worker. Reading frees
TCP receive-window space and queues an ACK, even when no new interrupt
arrives. Without this wakeup an Ethernet peer can wait for the idle
watchdog before seeing the reopened 16 KiB window. The same socket path
serves the selected Wi-Fi adapter. Empty or would-block reads do not wake
the worker. TLS downloads consume ready 16 KiB records in bounded bursts,
stopping on would-block or an elapsed two-millisecond budget. The UTC
service caches hardware samples for at most 100 ms while updating elapsed
time on each call. Changing the time profile immediately invalidates the
cache. Certificate validation and clock generation checks remain enabled.
