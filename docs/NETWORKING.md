# Networking

The first networking milestone supports one RTL8139 Ethernet adapter in QEMU.
It implements static IPv4 configuration, ARP, ICMP echo requests/replies, and
one bounded outgoing TCP request at a time. The native Terminal provides `net`.
Physical adapters and suspend/resume with an attached NIC are not validated.

Build and boot with `make run-network` under WSL/Linux. This uses QEMU user-mode
networking without host port forwarding. The ordinary `make run` uses no NIC;
machines without a supported adapter still boot normally. `QEMU_NET` can override
the emulator arguments. ISO creation follows the existing USB-image update rules.

In the guest terminal:

```text
net status
net config 10.0.2.15 255.255.255.0 10.0.2.2
net ping 10.0.2.2
net tcp 10.0.2.2 18080 hello
net get 10.0.2.2 18080 /
```

The example addresses match QEMU's default user-mode subnet. To try HTTP, run
`python3 -m http.server 18080 --bind 127.0.0.1` on the WSL host in a directory
containing only test content, then use `net get` in the guest. The command displays
the raw HTTP response, including headers, and supports at most 4096 response
bytes. Choose a small fixture; directory listings may exceed that limit.

Configuration lasts for the current boot. A zero gateway (`0.0.0.0`) restricts
requests to the configured subnet. Numeric IPv4 addresses are required. `net tcp`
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
- A network worker polls at 10 ms during a request and 100 ms otherwise. It
  processes at most 16 RX packets per iteration. Interrupts remain masked on
  this first driver. Ring errors/overruns discard the ring rather than parsing
  overwritten data. Unavailable/unsupported adapters do not create this worker.
- `src/net/stack.h` has no allocator or hardware dependency. It validates frame
  lengths, IPv4 headers/checksums, ICMP/TCP checksums, endpoints, and sequence/
  acknowledgment values. Fragmented IP packets are rejected. Reordered or
  duplicate TCP payload is acknowledged without appending it twice. Request
  retransmission, ARP retries, timeouts and response sizes are bounded.
- Syscall 239, described in `src/core/network_abi.h`, provides status,
  configuration, asynchronous ping/TCP start, response read and cancellation.
  All copied user pages are checked for presence, user access and write access
  when appropriate. The request/result slot is PID-owned and serialized with
  the driver. Status snapshots are public; response bytes belong to the caller.
- Shell output filters remote terminal control bytes. It does not interpret
  HTML or launch downloaded content.

## Scope and follow-ups

This is an experimental diagnostic TCP client, not a general socket API or
complete TCP implementation. It supports one small request, an in-order response,
and peer-initiated close. It has no TCP listening sockets, concurrent connections,
congestion control, general stream writes, TIME_WAIT table, or out-of-order queue.
There is no UDP API, DHCP, DNS, IPv6, TLS/HTTPS, Wi-Fi, proxy support or persistent
network Settings page yet. Wider physical NIC support, interrupt-driven service,
power-state restoration, automatic addressing and a general socket interface are
separate stages. Numeric-address HTTP is suitable for the local fixture milestone.

## Planned implementation order

1. **UDP transport:** validated datagrams, bounded receive queues and endpoint
   ownership, providing the foundation for DHCP and DNS.
2. **DHCP:** automatic address, mask, gateway and DNS-server configuration;
   lease renewal/rebinding, expiry and link-change handling.
3. **DNS:** hostname lookups with bounded parsing, retries and caching.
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
reset, retry, timeout, cancellation and response capacity.

`make test-network-qemu` builds a private diskless test ISO and serves a local TCP
fixture. It checks invalid user pointers/configuration, pending-request exclusion,
80 pings (including RX ring wrap and TX descriptor reuse), actual TCP bytes and
FIN exchange, the shell HTTP command, link down/up recovery, and a second boot
with no NIC. It leaves persistent USB images alone. This test is specific to QEMU's
RTL8139; it does not establish physical hardware compatibility.

The owner also confirmed a successful `net ping` from the Start-menu Terminal,
reporting a 31 ms reply. This confirms that terminal workflow on that run.

Register references: [QEMU RTL8139 emulation, v9.2.0](https://github.com/qemu/qemu/blob/v9.2.0/hw/net/rtl8139.c)
and the [Realtek RTL8139 programming guide](https://www.bitsavers.org/components/realtek/RTL8139/RTL8139_ProgrammersGuide_199901.pdf).
