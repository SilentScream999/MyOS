# Networking

Networking supports one RTL8139 Ethernet adapter in QEMU. It implements automatic
DHCP, DNS hostname resolution, PID-owned UDP endpoints, static IPv4, ARP, ICMP
echo requests/replies, and one bounded outgoing TCP request at a time. The native
Terminal provides `net`.
Physical adapters and suspend/resume with an attached NIC are not validated.

Build and boot with `make run-network` under WSL/Linux. This uses QEMU user-mode
networking without host port forwarding. The ordinary `make run` uses no NIC;
machines without a supported adapter still boot normally. `QEMU_NET` can override
the emulator arguments. ISO creation follows the existing USB-image update rules.

In the guest terminal:

```text
net status
net ping 10.0.2.2
net resolve example.org
net ping example.org
net tcp 10.0.2.2 18080 hello
net get 10.0.2.2 18080 /
net udp 10.0.2.2 18081 hello
```

DHCP starts when the link comes up; manual configuration is no longer needed for
the default QEMU backend. `net status` reports the address, mask, gateway, DNS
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

To restart automatic configuration, use `net dhcp`. To select static addressing:

```text
net config 10.0.2.15 255.255.255.0 10.0.2.2 10.0.2.3
```

The fourth (DNS) argument is optional. `net dns <IPv4>` changes the DNS server
for this boot. Static configuration disables DHCP; `net dhcp` enables it again.
Configuration is not yet persisted. A zero gateway (`0.0.0.0`) restricts requests
to the configured subnet. Ping, UDP, TCP and HTTP commands accept either numeric
IPv4 addresses or hostnames. `net resolve <hostname>` performs an explicit lookup.
`net tcp`
sends up to 256 bytes; `net get` constructs an HTTP/1.0 request with a bounded
path and asks the peer to close the connection. Requests have an eight-second
total deadline. Successful ping timing includes ARP resolution. `net cancel`
releases the caller's request slot. Process departure also releases its slot;
another process cannot read or cancel its result.

## Implementation

- `src/drivers/rtl8139.h` discovers PCI ID `10ec:8139`, uses legacy C-mode I/O
  registers, and checks that its five contiguous DMA pages fit below 4 GiB.
  The 8 KiB RX ring has tail space for crossing packets; four 2 KiB TX buffers
  are reused only after hardware returns ownership. DMA stays pinned until reboot.
- A network worker polls at 10 ms during diagnostics, DHCP acquisition/probing
  or queued sends, and 100 ms otherwise. It
  processes at most 16 RX packets per iteration. Interrupts remain masked on
  this first driver. Ring errors/overruns discard the ring rather than parsing
  overwritten data. Unavailable/unsupported adapters do not create this worker.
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
- Shell output filters remote terminal control bytes. It does not interpret
  HTML or launch downloaded content.

## Scope and follow-ups

This is an experimental diagnostic TCP client, not a general socket API or
complete TCP implementation. It supports one small request, an in-order response,
and peer-initiated close. It has no TCP listening sockets, concurrent connections,
congestion control, general stream writes, TIME_WAIT table, or out-of-order queue.
There is no IPv6, TLS/HTTPS, Wi-Fi, proxy support or persistent network Settings
page yet. UDP is nonblocking and bounded; multicast, loopback delivery and IP
fragmentation/reassembly are not implemented. DNS currently supports ASCII names
(including externally encoded punycode), A records and CNAMEs; it has no search
suffix expansion, negative cache, EDNS query extension, DNSSEC, AAAA lookup, or TCP
fallback. A reply requiring TCP produces an explicit error. DHCP option-overloaded
BOOTP fields and RFC 3396 option concatenation are not supported. Wider physical
NIC support, interrupt-driven service, power-state restoration and a general
socket interface remain separate stages.

## Planned implementation order

1. **UDP transport — implemented:** validated datagrams, bounded receive queues and endpoint
   ownership, providing the foundation for DHCP and DNS.
2. **DHCP — implemented:** automatic address, mask, gateway and DNS-server configuration;
   lease renewal/rebinding, expiry and link-change handling.
3. **DNS — implemented:** hostname lookups with bounded parsing, retries and caching.
4. **General sockets and stronger TCP:** owned descriptors, concurrent
   connections, stream reads/writes, nonblocking readiness, flow/congestion
   control, retransmission and connection teardown/TIME_WAIT.
5. **Network Settings:** saved DHCP/static profiles, connection status and
   diagnostics, using the same controls as the terminal.
6. **Physical wired Ethernet:** identify the target machine's PCI NIC, add and
   validate its driver, then interrupt-driven service and link/suspend recovery.
7. **TLS/HTTPS:** reliable time, certificate trust/validation and a bounded
   downloader built on the socket API.
8. **Wi-Fi:** identify supported hardware, implement driver/firmware and secure
   association, then scanning/joining UI that reuses DHCP, DNS and socket services.

Each stage needs focused host tests and a usable QEMU milestone; physical driver
and power-state claims additionally require target-hardware verification.

## Verification

`make test-network` runs ASan/UBSan tests for address/mask validation, ARP/ICMP,
TCP handshake/close, duplicate/reordered data, malformed/truncated packets,
reset, retry, timeout, cancellation and response capacity. It also runs UDP
checksum/queue/handle tests, DHCP DORA/probe/lease/NAK/conflict/link cases, and DNS
matching, CNAME compression, cache TTL, malformed/truncated reply and retry tests.

`make test-network-qemu` builds a private diskless test ISO and serves a local TCP
fixture. It checks invalid user pointers/configuration, pending-request exclusion,
80 pings (including RX ring wrap and TX descriptor reuse), actual TCP bytes and
FIN exchange, the shell HTTP command, link down/up recovery, and a second boot
with no NIC. It leaves persistent USB images alone. This test is specific to QEMU's
RTL8139; it does not establish physical hardware compatibility.

The same target also runs `qemu_network_services_test.py` against an independent
Python Ethernet peer via QEMU's socket netdev. Its private `10.42.0.0/24` network
needs neither privileged host ports nor external servers. It verifies automatic
configuration, actual UDP data/empty datagrams/queue bounds/stale handles, DNS
A/CNAME/NXDOMAIN/truncation/wrong-ID/wrong-port replies, cache hits and TTL expiry,
one accepted renewal and rebind, forced lease expiry with a different reacquired
address, hostname commands, and automatic link recovery. IPv4 and UDP checksums
are independently checked by the peer. This supplements the original user-mode
networking tests rather than replacing the TCP/HTTP regression.

The owner also confirmed a successful `net ping` from the Start-menu Terminal,
reporting a 31 ms reply. This confirms that terminal workflow on that run.

Register references: [QEMU RTL8139 emulation, v9.2.0](https://github.com/qemu/qemu/blob/v9.2.0/hw/net/rtl8139.c)
and the [Realtek RTL8139 programming guide](https://www.bitsavers.org/components/realtek/RTL8139/RTL8139_ProgrammersGuide_199901.pdf).

Protocol references: [UDP (RFC 768)](https://www.rfc-editor.org/rfc/rfc768),
[DHCP (RFC 2131)](https://www.rfc-editor.org/rfc/rfc2131),
[DHCP options (RFC 2132)](https://www.rfc-editor.org/rfc/rfc2132), and
[DNS encoding (RFC 1035)](https://www.rfc-editor.org/rfc/rfc1035).
