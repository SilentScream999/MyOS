# Native syscall reference

Updated 2026-12-14. Source of truth: `src/core/syscall.h`, `src/fs/fileinfo.h`
and `user/init.c`. These numbers define WyzarOS's ABI, not Linux compatibility.

Use `syscall`: number in `rax`, up to five dispatched arguments in `rdi`, `rsi`,
`rdx`, `r10`, `r8`, return value in `rax`. A sixth argument is not dispatched;
window-create flags are currently fixed to zero. Inline wrappers must account
for `rcx`/`r11` and memory effects. User-pointer validation remains incomplete.

| Number | Name | Purpose |
|---|---|---|
| 0 / 1 / 2 / 3 | `READ` / `WRITE` / `OPEN` / `CLOSE` | TTY on fd 0/1; VFS files on allocated descriptors |
| 4 / 8 | `STAT` / `LSEEK` | Metadata; file offset using SET/CUR/END |
| 16 / 17 | `SCROLL` / `TTYRAW` | Terminal scrollback and raw input |
| 18 / 19 | `TTYECHO` / `TTYFLUSH_INPUT` | Set echo (returns previous state); discard unread input |
| 20 | `TTYTAKE_LAUNCH` | Registered shell consumes a queued Start-menu path |
| 35 / 39 / 40 | `SLEEP` / `GETPID` / `READDIR` | Timed blocking, task ID, indexed directory enumeration |
| 59 / 60 / 61 | `SPAWN` / `EXIT` / `WAITPID` | Native ELF launch, retained status, wait for one exact child |
| 74 / 77 | `FSYNC` / `FTRUNCATE` | Synchronize or change file length |
| 79 / 80 | `GETCWD` / `CHDIR` | Current working directory |
| 82 / 83 / 84 | `RENAME` / `MKDIR` / `RMDIR` | Rename without overwrite; create/remove empty directory |
| 87 | `UNLINK` | Remove a closed file |
| 88 / 169 | `SHUTDOWN` / `REBOOT` | Attempt filesystem close, then power action |
| 137 | `STATFS` | Filesystem capacity/free space |
| 138 | `REPLACE` | File replacement from supplied bytes. ext4 uses atomic replacement. External FAT32/exFAT stages the new content, retains a backup during publication, and recovers interrupted replacements on lookup |
| 210 | `EXEPATH` | Copy the caller's own executable path to a buffer; returns its length or -1 (like `/proc/self/exe`). Lets a `.wiz` open its own bundle |
| 211 | `EXCHANGE` | Atomically swap two existing, closed regular files in the same directory; two path arguments, returns 0 or -1. Used to publish package upgrades without deleting the previous version first |
| 212 | `TRYWAIT` | Nonblocking exact-child wait: PID and optional exit-status pointer, returns child PID when collected, 0 while running, or -1 on error. Running/error results leave the status buffer untouched |
| 213 | `LAUNCH` | Path, origin (0=shell, 1=desktop), optional GUI-kind output pointer. Returns PID or -1. GUI apps are detached; desktop console apps get a private terminal host |
| 214 | `CONSOLE` | Console-host-only channel. Arguments are action, buffer, size. Actions are 0=get target path, 1=drain output, 2=submit input, 3=EOF, 4=interrupt foreground program, 5=get root child PID (0 before spawn), 6=get initial geometry (four int32 values for x, y, width, height), 7=wait on an owned window ID supplied as buffer. Wait wakes for window events, console output, child exit or a 500 ms cursor deadline. It returns `(tick_ms << 1) \| cursor_active`. Byte buffers are limited to 4096 bytes. The kernel checks host ownership and foreground channel membership |
| 215 | `DOCUMENT_PATH` | Buffer, capacity; copy the caller's launch document path including NUL. Returns byte length, zero for a normal launch, or -1 for an invalid/short buffer |
| 216 | `OPEN_WITH` | App path, document path, origin (0=desktop/default, 1=shell). The child receives a private document via DOCUMENT_PATH. Paths are resolved normally. For /bin/browser.wiz, a lowercase https:// address of up to 254 bytes passes unchanged for review before navigation. Desktop console handlers remain refused; shell origin permits foreground console children and wait/Ctrl+C handling. Returns PID or -1 |
| 217 | `TEXT_CLIPBOARD` | ABI 7. Action, buffer, size. Action 0 sets up to 65536 text bytes without NUL and returns 0. Action 1 copies current text including the terminating NUL and returns its byte length. Errors return -1 and preserve the clipboard and output. Win+V shows up to 12 distinct nonempty entries. Pinned entries stay in history until deleted, unpinned and evicted, or restarted. Setting empty text clears the current value |
| 218 | `PROCESS_INFO` | ABI 8. `ProcessInfo*`, capacity (0–256), `ProcessTotals*`, optional `ProcessMetadata*` (ABI 10); returns total process count or -1 for invalid arguments. Copies at most capacity records and totals with IRQs disabled. Structures are in `src/core/process_info.h`; state is 0=ready, 1=running, 2=blocked, 3=dead. CPU counters use cumulative TSC cycles, exclude halts, and include syscall/interrupt work on the current task. Compute usage from differences between snapshots; a larger return count signals truncation. Metadata adds snapshot milliseconds and per-record categories: 0=program (GUI/private console/foreground terminal app), 1=background, 2=kernel task. Existing three-argument callers retain their original layouts and behavior |
| 219 | `KERNEL_CPU` | ABI 9. `KernelCpuInfo*`; returns 0 or -1. Opts into PID 0 CPU profiling for two seconds; each read renews the lease. Reports cumulative exclusive category cycles, scope-entry counts, snapshot TSC and timer ticks. Nested interrupt/scheduler scopes replace the surrounding input category, and blocked/halted time is excluded. Counters reset after an expired lease; discard the first sample when enabling. Profiling adds overhead; it stops automatically when reads cease |
| 220 | `EJECT` | Path to an external FAT32/exFAT volume or an item inside it. Flushes and detaches all mounted volumes on the same physical drive. Returns 0 on success, 1 on logical eject without explicit device cache-flush support, -1 for an unsupported/unavailable path, -2 when files are open, or -3 when flushing fails. Old handles retain the retired volume |
| 221 | `STORAGE_STATE` | Action 0 returns the storage namespace generation. Action 1 takes a path as the second argument and returns 1 if it supports external-drive eject, otherwise 0. Invalid requests return -1. Explorer polls the generation to refresh drives without directory polling |
| 229 | `FILE_OPERATION` | ABI 17. Guarded file snapshot/validation/consumption and recoverable publication of staged files; details below |
| 239 | `NETWORK` | `(action, buffer, bytes)`. Original actions remain compatible: 0=status (`NetworkInfo`, 72 bytes), 1=static configuration, 2=ping, 3=bounded TCP (`NetworkRequest`, 280 bytes), 4=read response (up to 4096 bytes), 5=cancel caller's diagnostic. Actions 6–19 add DHCP/DNS, bounded UDP endpoints, saved profiles, PCI inventory, live adapter/runtime diagnostics and asynchronous reset, described below. Poll status for state 6=done or 7=failed (8=DNS wait). Errors: -1 invalid arguments/pages/configuration, -2 busy/wrong owner, -3 no supported adapter, -4 link down; profile save additionally returns -5 for storage failure. Definitions: `src/core/network_abi.h`. See [Networking](../docs/NETWORKING.md). |
| 240 | `SOCKET` | `(action, SocketRequest*, 48)`. PID-owned native UDP/TCP descriptors, partial nonblocking I/O, connect/listen/accept, shutdown, close, readiness polling and transport info. Definitions: `src/core/socket_abi.h`; C/C++ wrappers: `user/native_socket.h`. Details below. |
| 241 | `PLATFORM_CLOCK` | ABI 31. `(action, buffer, size)`. GET=0 reads a 64-byte clock/status snapshot; SAVE=1 atomically saves a 16-byte RTC-to-UTC correction/confirmation profile. Use UTC only with `PLATFORM_CLOCK_UTC_VALID`. Definitions: `src/core/platform_abi.h`; wrappers: `user/native_platform.h`. See [UTC and randomness](../docs/SECURE_PLATFORM.md) for flags, errors and confirmation semantics. |
| 242 | `SECURE_RANDOM` | ABI 31. `(buffer, size, action)`. GET=0 returns 1–256 hardware random bytes; INFO=1 reads a versioned 48-byte source/health snapshot. Missing sources, bounded retry exhaustion and health failures return errors without modifying byte output. See [UTC and randomness](../docs/SECURE_PLATFORM.md). |
| 243 | `PRIVATE_VM` | ABI 42. `(address, bytes, operation)`. Zero address allocates private anonymous pages. At an existing aligned address use 0 for no user access, 1 for read, 3 for read/write, 4 to release, or 8 to query first-page permissions after checking the interval. Returns a new address, zero for changes, permissions for a query, or negative errno. See [browser runtime](../docs/BROWSER.md#runtime-and-mappings). |
| 244 | `IPC` | ABI 43. Packed operation and peer, user pointer, byte count. Creates a child with two message queues, sends, receives or closes the local endpoint. ABI 44 adds surface transfer. |
| 245 | System About | ABI 45. Arguments: writable SystemAbout pointer, exact buffer size. Returns 0 for a versioned, read-only hardware/kernel snapshot. No machine identifiers or credentials. |
| 222 | `WIN_PUBLISH` | Owner-only immutable surface snapshot; optional source-space damage band with first row in the upper 32 bits and height in the lower 32 bits. Zero requests a full image. With a nonzero first row, callers must leave all rows outside the band unchanged since the previous successful publication. Returns 0 on publication or -1 on invalid arguments/deferred publication. See the window API |
| 223 | `WIN_ALPHA` | ABI 11. Owned window ID and mode: 0=opaque (default), 1=premultiplied source-over. Returns 0 or -1; changing modes damages the full window. See the window API |
| 224 | `AUDIO` | `(action, arg, bytes)`. Actions 0–5 retain HDA diagnostics/firmware mute controls; actions 6–17 add master/stream volume and per-PID mixed PCM streams, described below. Errors: -1 failed/unavailable hardware or DMA failure; -2 busy/stream slots full/wrong stream owner; -3 unsupported route; -4 invalid arguments/user buffer; -5 no alternate DAC; -6 unavailable firmware backend. Operations may sleep and check interruption. See [audio](../docs/AUDIO.md) |
| 231 | `WIN_INPUT` | ABI 20. `(owned window ID, GameInput*, sizeof(GameInput))`; owner-checked game input and monotonic time snapshot. Returns 0 or -1; validates user-writable pages. See [Window API](WindowAPI.md) |
| 232 | `WIN_POINTER` | ABI 21. `(owned window ID, RelativeInput*, sizeof(RelativeInput), mode)`; mode 0 reads, 1 captures, 2 releases relative pointer input. Returns 0, -1 invalid arguments/ownership/pages, -2 capture requested without focus. See [Window API](WindowAPI.md) |
| 233 | `WIN_FULLSCREEN` | ABI 22. `(owned window ID, mode)`; 0 queries, 1 enters fullscreen, 2 restores previous bounds, 3 hides the fullscreen cursor, 4 shows it. Returns active state 0/1, or -1 for invalid ownership, a system window, invalid mode, or cursor requests outside fullscreen. See [Window API](WindowAPI.md) |
| 234 | `AVC_DECODE` | Optional. (0,0) returns 1 on a verified E470 backend. (WyzAvc*, sizeof(WyzAvc)) submits one eligible Baseline/Main/High I/P slice (96-byte request, legacy 88-byte Baseline requests accepted) and writes tightly packed coded NV12 into a writable width × height × 3/2 buffer. Pass the last positive return token as previous for a P picture. Tokens are PID-bound and superseded by the next submission. (0,1) returns 1 for split support. A WyzAvcBegin request returns a ticket. Submit WyzAvcCollect with this ticket and writable pixels to obtain the reference token. Only one job may be pending. For collection, optional argument 3 equal to 1 returns -11 while the fence is pending and retains the ticket for retry. Negative returns require software fallback. See [Video Player](../docs/VIDEO_PLAYER.md#automatic-intel-decoding). |
| 235 | `VIDEO_PRESENT` | Optional. (owned window, 0, 0) returns 1 when available. (window, 0, 1) reads the cumulative completed GPU publications. (window, 0, 2) checks for a free surface and returns 1 if available or 0 if busy. This does not reserve a slot. (window, VideoPresent*, sizeof(VideoPresent)) snapshots tightly packed I420 plus surrounding window chrome. Returns 0 when queued, -2 for a full queue, -1 if unavailable or invalid. The BgraPresent variant accepts a tightly packed opaque BGRA viewport up to 3,110,400 bytes, with a top offset and optional preserved right strip. The viewport must match the canvas width. Only the compositor submits render commands. |
| 225 | `FIRMWARE_DIAG` | `(action,arg,buffer,capacity,offset)`. Action 0 arms an owner-scoped Fn trace for arg=1000..45000 ms. Action 1 copies trace bytes starting at arg; zero buffer/capacity returns total trace bytes. Action 2 exports table selector arg: 0=FADT, 1=ECDT, 2=DSDT, 3..34=SSDT occurrences; zero buffer/capacity queries size, otherwise copies from offset. Action 3 marks stage arg=0..15; action 4 disarms. Trace read/mark/stop require the owning PID. Tables are read-only, checksummed, limited to 1 MiB and backed by ACPI memory. Output buffers require user-writable pages and 1..65536-byte capacity. Errors: -1 missing/invalid table or task, -2 capture busy/wrong owner, -4 invalid arguments/buffer |
| 200–208 | Window operations, including native resizing (206–208, ABI 4) | See [Window API](WindowAPI.md) |
| 209 | `WIN_ROLE` | Owned window ID, role (0=app, 1=common file dialog); returns 0 or -1. ABI 6; gives common dialogs the Explorer icon without changing ownership |

**Parent and child messaging** uses `src/core/ipc_abi.h`. Put the operation in
the low 32 bits of the first argument and the direct child's PID in the
high 32 bits. The child uses zero for its parent. Only the creating parent
and the spawned child have access.

- `IPC_RESTRICT_SELF` (6) takes zero for peer, pointer and size. An IPC
  child can use this once before receiving a document. Success returns
  zero and permanently limits the child to SEND, RECV and CLOSE on peer
  zero, USER_ALLOC, the monotonic clock, SLEEP and EXIT. Other syscall
  requests return -1. Older kernels reject this operation.
- `IPC_RESTRICT_PAGE` (7) takes the same zero arguments. This one-way
  alternative for the JavaScriptCore child also permits PRIVATE_VM in
  its 32 MiB non-executable private range and SECURE_RANDOM GET for 1 to
  256 bytes. USER_ALLOC is capped at 8 MiB including prior use. A successful
  child receive arms a 3000 ms deadline, refreshed on another receive and
  cleared on a successful send. The scheduler interrupts an overdue child
  or one whose parent closed the channel or exited. Both profiles require
  successful confinement before accepting any document bytes.
- `IPC_RESTRICT_WEBCORE` (8) is available to the bundled WebKit worker at
  `/share/system/webcore-page.elf` and diagnostic fixtures. It uses the page restrictions above with a 12-second
  turn deadline for software layout and image decoding,
  a 256 MiB per-process USER_ALLOC limit and permission to publish
  surfaces to the parent. Heap reservations are charged as pages are
  requested. The kernel declines a reservation if it would leave less
  than 64 MiB of free physical memory at the initial check. The separate
  PRIVATE_VM budget, executable and stack are outside the heap limit.
  Synchronous user faults such as page faults and invalid instructions
  terminate a confined page worker with status 128 plus the vector.
- `IPC_SPAWN` (0) takes peer zero, a path and its byte count including the
  trailing NUL (2 to 256 bytes). It returns the child PID. Ordinary
  `SPAWN` leaves this channel absent.
- `IPC_SEND` (1) and `IPC_RECV` (2) copy one message of 1 to 2048 bytes.
  Each direction has two FIFO slots. A successful call returns the byte
  count. Full sends and empty live reads return -11. A short destination
  returns -90 and leaves the message queued. Invalid user pages return -14.
- `IPC_CLOSE` (3) requires zero pointer and size. Further local operations
  return -9. The peer can read queued messages, then receives EOF (0).
  Sends to an exited or closed peer return -32. An unknown or unrelated
  peer returns -9. Child exit preserves the parent's unread messages until
  collection. Drain before calling `WAITPID` or `TRYWAIT`. Parent exit
  permits the orphan to drain its inbound queue. Reaping frees the channel.
- ABI 44 adds a single pending surface per channel. Both operations take
  an aligned pointer to a 16-byte `IpcSurface` and its size. The fields are
  a 64-bit address followed by 32-bit width and height. Each tightly packed
  BGRA row contains four bytes per pixel. Maximum dimensions are 4096 per
  axis and 1,048,576 pixels in total. A WebCore worker can publish up to
  1,474,560 pixels to cover a 1440 by 1024 viewport.
- `IPC_PUBLISH` (4) takes peer zero in the child. Success (0) removes the
  entire page-rounded range from its private VM. Use dedicated readable
  pages with a page-aligned start. Final page padding is cleared.
  A pending frame returns -11 and a closed parent returns -32.
- `IPC_ACQUIRE` (5) takes a child PID and writes a descriptor on success (0).
  The parent owns the same pages, initially read-only and NX. Release
  them with `VM_RELEASE` or `munmap`. Empty returns -11 while the producer
  is live and -32 after close or exit. Failed mapping leaves the frame
  pending. Reaping drops any unclaimed frame. Acquired pages survive
  reaping and are reclaimed on parent exit if still mapped.
- On a restricted WebKit channel, a parent can send a resource to its
  restricted WebCore child using `IPC_OFFER_RESOURCE` (9) and the child's
  PID. Pass an aligned `IpcResource` containing a private page-aligned
  address, an exact length of 1 to 524288 bytes and a nonzero tag.
  Success transfers the pages and clears the final page padding.
- The child calls `IPC_TAKE_RESOURCE` (10) with peer zero, the same length
  and tag, and a writable descriptor. Success fills in the read-only NX
  mapping address and consumes the offer. Release with `VM_RELEASE`.
  The reverse direction uses IPC_OFFER_REPLY (11) from the child and
  IPC_TAKE_REPLY (12) from the parent. Each direction holds two offers
  independent of the frame slot. Tags may be consumed out of order.
  An incorrect length returns -22. A missing tag, duplicate offer or
  full direction returns -11 while open. Reaping releases pending pages.

`NETWORK` extensions preserve existing structure sizes:

- **6 / NET_DETAILS:** writable `NetworkDetails*`, exactly 48 bytes. Returns
  DHCP mode/state, DNS server, lease/renew/rebind seconds remaining, DNS query/cache
  counters, UDP drop/queue counters, and configuration generation. DHCP states:
  0=off, 1=selecting, 2=requesting, 3=probing, 4=bound, 5=renewing, 6=rebinding,
  7=retry backoff, 8=waiting for link. Infinite lease times are `UINT32_MAX`.
- **7 / NET_DHCP:** zero buffer/size; enable automatic DHCP and restart acquisition.
  It continues in the worker after the call returns. Static configuration disables
  DHCP. Canceling a diagnostic does not disable DHCP.
- **8 / NET_DNS_SERVER:** `NetworkRequest`, with `destination` set to the DNS server's
  numeric IPv4 address. Clears the resolver cache. Busy diagnostics reject changes.
- **9 / NET_RESOLVE:** `NetworkRequest`, with an ASCII hostname in `data` and its
  length (1–253, no terminating NUL required) in `length`. Start is asynchronous;
  a cache hit may finish immediately. On done, `NET_READ` returns exactly four
  IPv4 bytes in network order. `NET_CANCEL` releases the PID-owned result slot.
  Error codes in status: 7=configuration changed, 8=no DNS server, 9=no A answer,
  10=DNS server error, 11=truncation requires unsupported DNS-over-TCP fallback.
- **10 / NET_UDP_OPEN:** writable `NetworkDatagram`, exactly 1216 bytes. Set
  `address`, `length` and `reserved` to zero; `port=0` allocates an ephemeral
  source port. Returns 0 and writes a generation-tagged `handle` and bound `port`.
  Explicit source ports are 1024–60999; ephemeral ports are 49152–60999. Internal
  DHCP and resolver ports are reserved. Port collisions/full endpoint table return -2.
- **11 / NET_UDP_SEND:** readable `NetworkDatagram` with an owned handle,
  destination `address`/`port`, `length` (0–1200) and payload in `data`. Return 0
  means queued, not delivered. ARP/send queues and retry deadlines are bounded;
  drops are reported in details. Invalid/unconfigured/full send requests return -1.
- **12 / NET_UDP_RECV:** writable `NetworkDatagram` containing the owned handle.
  Returns 0 for no packet or 1 for a packet, writing source address/port, length
  and payload. An empty datagram is a packet with return 1 and length 0. Each
  endpoint queues four datagrams, dropping new packets on overflow.
- **13 / NET_UDP_CLOSE:** readable `NetworkDatagram` containing the owned handle;
  closes it and discards queued receive/send data. Foreign/stale handles return -2.

UDP has eight global endpoints. For all UDP actions `reserved` must be zero;
handles are PID-owned and reclaimed on process exit. Interface changes clear
packet queues while retaining live endpoint bindings. UDP operations are
nonblocking. These legacy endpoint handles are separate from syscall 240 descriptors.

ABI 28 adds saved Ethernet profiles without changing the earlier structures:

- **14 / NET_PROFILE_GET:** writable 28-byte `NetworkProfile`, seven uint32 values:
  `version` (1), `automatic` (0=static, 1=DHCP), `address`, `mask`, `gateway`,
  `dns_server`, `flags`. It reports the current desired configuration, including
  boot-only terminal changes, rather than acquired DHCP addresses. Static fields
  may retain a previous static choice while automatic mode is active. Output flags:
  1=current profile matches the saved choice, 2=invalid saved file/default fallback,
  4=session-only storage (RAM recovery). Available without a NIC.
- **15 / NET_PROFILE_SAVE:** readable `NetworkProfile`, exactly 28 bytes,
  `version=1` and `flags=0`. Static mode validates address/mask/gateway as a complete
  set; DNS must be zero or unicast. An automatic profile may retain a complete
  valid static set or use all zeros. Zero gateway/DNS are supported. Return 0
  means saved and applied, or saved for a future adapter if no NIC is present.
  -1=invalid profile/pages/size, -2=configuration or diagnostic busy, -5=save failed.
  Failed save preserves active configuration. Applying reconnects the interface,
  clears queued routes/datagrams and fails active TCP connections. The syscall
  releases the NIC IRQ lock while the storage mutex owns VFS replacement.

Profiles are stored in `/etc/network.cfg` and restored after root selection,
before DHCP starts. Invalid/missing profiles fall back to DHCP; malformed files
set output flag 2. Existing `NET_CONFIG`, `NET_DHCP` and `NET_DNS_SERVER` remain
runtime changes and do not write this file. `NET_PROFILE_GET` can distinguish an
unsaved runtime override. See [Network Settings](../docs/NETWORKING.md#network-settings).

ABI 29 adds **16 / NET_DEVICE_GET**, a read-only PCI network inventory. Pass an
exactly 80-byte, writable `NetworkDeviceQuery` with `version=1` and a zero-based
`index`. Output `count` is at most 16; output `flags` bit 0 means additional
controllers were omitted. Return 1 supplies the indexed 64-byte `NetworkDevice`;
return 0 means the index is out of range and zeroes the device while still
returning count/flags. Invalid version, size or user pages return -1. This action
works without a supported NIC and does not require a running network worker.

`NetworkDevice` records PCI segment/BDF, vendor/device/subsystem IDs, revision,
class, command/status, raw BARs, interrupt routing and PM/MSI/MSI-X/PCIe capability
locations/control values. Configuration is captured at boot discovery, before
driver initialization. `driver` is 0 for unbound, 1 for RTL8139 or 2 for RTL8168GU; device flag bit
0 marks the selected adapter and bit 1 marks an invalid capability list. PM state
255 means no PM capability was recorded. The inventory does not size BARs, read
MMIO registers, enable devices or enumerate USB networking. See
`src/core/network_abi.h` for the exact field order.

ABI 29 also adds **17 / NET_ADAPTER_GET**. Pass exactly 64 writable bytes as
`NetworkAdapterInfo` with input `version=1`. Return 0 supplies the selected
adapter or latest initialization attempt, including when no driver is ready;
-1 means an invalid version/size/user range. Fields are eight uint32 values
(`version`, `backend`, `state`, `error`, `xid`, `mac_version`, `phy_id`,
`speed_mbps`), two uint64 counters (`tx_errors`, `rx_errors`), two uint32 values
(`timeouts`, `resets`), then `full_duplex` and seven zero reserved bytes. States:
0=absent, 1=initializing, 2=ready, 3=failed, 4=unsupported MAC revision. Backend IDs
match `NetworkDevice.driver`. A zero speed means no reported active link speed;
RTL8139 does not currently report speed/duplex through this action. RTL8168 error
codes: 0=none, 1=MMIO unavailable, 2=unsupported XID, 3=reset timeout, 4=FIFO timeout,
5=ERI timeout, 6=EPHY timeout, 7=PHY failure/timeout, 8=DMA allocation/address,
9=invalid PCI configuration, 10=invalid MAC, 11=device/PCI failure. Counters are
diagnostic events rather than exact hardware packet statistics; RX includes
rejected descriptors. This action copies live/captured driver state and does not
start hardware discovery or initialization.

ABI 30 adds **18 / NET_RUNTIME_GET** and **19 / NET_RESET**. Earlier inventory,
adapter, profile and socket structures/actions remain compatible.

- **18:** exactly 80 writable bytes as `NetworkRuntimeInfo`, input `version=1`.
  Return 0 supplies four uint32 fields (`version`, `interrupt_mode`, `vector`,
  `flags`), six uint64 counters/values (`interrupts`, `wakeups`, `watchdog_polls`,
  `recoveries`, `recovery_failures`, `last_service_tick`), and four uint32 counters
  (`reset_requests`, `rx_budget_exhausted`, `suspend_count`, `resume_count`).
  Modes: 0=polling, 1=PIC, 2=MSI. Vector is zero in polling mode. Flags:
  1=suspended, 2=reset queued/in progress, 4=hardware failed. Available without a
  supported adapter; invalid version, size or user pages return -1.
- **19:** `buffer=0`, `bytes=0`; queues an asynchronous hardware reconnect using
  the current desired profile. Return 0=queued, -1=invalid arguments,
  -2=profile/diagnostic/reset/sleep busy, -3=no selected adapter. Existing TCP
  streams fail and must be reopened. Poll runtime recovery counters/flags and
  adapter state for completion. Reset does not write the saved profile and may
  be requested after automatic retries are exhausted. Device reset/PHY waits
  execute outside the NIC IRQ lock, with interrupts enabled.

ABI 32 adds **20 / NET_WIFI_FIRMWARE**, with `buffer=0`, `bytes=0`.
Return 0 queues the explicit asynchronous Intel 8265 INIT/ALIVE test; -1 means
invalid arguments, -2 busy/sleep/already attempted, -3 no verified target, and
-5 invalid bundled firmware. One attempt is allowed per boot. Read completion
and failure details in `/run/wifi.txt` (`net wifi`); this action does not scan,
join or change wired profiles. Published DMA pages remain owned until reboot,
and Sleep is excluded during the test or after an unverified DMA shutdown.
See [Wi-Fi bring-up](../docs/WIFI.md).

ABI 33 adds **21 / NET_WIFI_NVM**, with `buffer=0`, `bytes=0` and the same
argument/busy/unavailable/firmware-error returns as action 20. It shares that
action's one-attempt-per-boot limit, starts INIT, configures paging and makes
bounded read-only NVM requests. `/run/wifi.txt` contains metadata and validity
results only; raw NVM/MAC data is not exported. DMA is disabled afterward and
published pages retained until reboot; private buffers are cleared after
verified shutdown. It does not scan, join or change wired profiles.

ABI 34 adds **22 / NET_WIFI_RUNTIME** with an 8-byte
`NetworkWifiRuntimeRequest`: `version=1` (uint32), `country[2]` (bytes) and two
zero reserved bytes. The initial implementation accepts uppercase `CA` only;
all pages are validated for reading before copying and checking the request.
It returns -1 for invalid arguments/pages/version/country, -2 for a busy,
sleeping or already-attempted checkpoint, -3 for no verified adapter and -5 for
unsupported bundled operational metadata. Zero queues INIT/NVM/calibration,
verified stop/restart, operational ALIVE/paging, PHY database replay and bounded
regulatory discovery. It shares the one-attempt-per-boot limit. The host Canada
subset restricts the firmware-selected channel map; it does not force an MCC or
authorize transmission. Results appear in `/run/wifi.txt`. No scan/join/data
command is sent; the controller is stopped and DMA pages retained afterward.

ABI 35 adds **23 / NET_WIFI_SCAN**, using the same 8-byte request and validation
as action 22, and the same one-attempt-per-boot limit. It includes runtime
startup and one undirected passive scan, then stops DMA. The initial country
is `CA`; active dwell, per-channel SSID masks and passive-to-active conversion
remain disabled. It does not join or submit network data. Diagnostic reports
contain only counts/status, never network identifiers.

**24 / NET_WIFI_SCAN_GET** uses a writable 76-byte `NetworkWifiScanQuery`:
six uint32 fields `version=1`, `index`, `generation`, output `count`, output
`state`, and zero `reserved`, followed by a 52-byte `NetworkWifiScanEntry`.
The entry contains `ssid[32]`, `bssid[6]`, byte `ssid_length` and `security`,
uint32 `channel`, int32 `signal_dbm`, uint32 `flags` (bit 0 hidden). Security
0=open, 1=legacy, 2=other RSN, 3=WPA2-PSK/CCMP, 4=required unsupported MFP;
these are parser classifications, not authentication results. State 0=idle,
1=busy, 2=ready, 3=failed. Begin enumeration with generation 0, then echo the
returned generation for later indices. Zero returns one row (or an empty
header for count 0); -1 invalid argument/page/index, -2 busy/wrong process,
-3 no owned scan, -6 stale generation. Every page is validated for writing;
no partial copy occurs on error. Only the initiating process can query rows,
and only after verified DMA shutdown. Rows remain private RAM snapshots and
clear on failure, Sleep, new work or detected owner departure. The terminal
command does not save them to a file.

ABI 27 `SOCKET` uses the 48-byte `SocketRequest` in `src/core/socket_abi.h`. It has
`descriptor`, `type`, `flags`, `length` (uint32); `buffer` (uint64 user pointer);
`address` (uint32), `port`/`reserved0` (uint16); `how`/`count` (uint32); and
`reserved1` (uint64). Set unused fields, input flags and reserved fields to zero.
IPv4 addresses/ports use numeric host-order values, not byte-array layouts.
Every request/buffer page is validated, including output write permissions.
All calls return immediately. No supported adapter returns `WSOCK_NET_DOWN`.

| Action | Input and result |
| --- | --- |
| 0 / CREATE | `type=WSOCK_STREAM` (1) or `WSOCK_DGRAM` (2); returns a positive generation descriptor |
| 1 / BIND | `descriptor`, `address` (0=wildcard or assigned IP), `port` (0=ephemeral); return 0. Bind once, before connect/listen. TCP explicit ports 1–49151, ephemeral 32768–49151. UDP explicit ports 1024–60999, ephemeral 49152–60999 |
| 2 / CONNECT | `descriptor`, peer `address`/`port`. TCP starts asynchronously and returns -115; poll OUT/ERR and inspect INFO. Repeated pending connect returns -115; connected returns -106. UDP selects and filters a peer immediately (return 0); address/port both zero disconnects UDP |
| 3 / LISTEN | Stream descriptor, `count=backlog` (1–4); return 0 |
| 4 / ACCEPT | Listening descriptor, writable request; returns new positive owned descriptor and writes peer `address`/`port`; -11 when no child is ready |
| 5 / SEND | `descriptor`, readable `buffer`, `length` 0–4096; return accepted bytes, possibly partial, or -11 for backpressure. UDP allows at most 1200 bytes; peer `address`/`port` may be supplied, or both zero for a connected peer. Accepted means buffered/queued, not delivered |
| 6 / RECV | `descriptor`, writable request and writable `buffer`, `length` 0–4096; return bytes copied, -11 if no data, stream 0 for EOF. Writes peer `address`/`port`. UDP consumes one packet; output flags include TRUNC (0x20) if shortened. An empty UDP packet returns 0; its pending readiness distinguishes it from no packet |
| 7 / SHUTDOWN | `descriptor`, `how` 0=read, 1=write, 2=both; return 0. Stream write shutdown drains queued data then sends FIN; reading may continue |
| 8 / CLOSE | `descriptor`; return 0 and invalidate immediately. TCP teardown continues in the worker, with bounded linger/TIME_WAIT; unread input triggers reset |
| 9 / POLL | `buffer` points to a writable array of 8-byte `SocketPoll {uint32 descriptor; uint16 events,revents;}`, `count` 0–32. Return number with nonzero revents. IN=0x1, OUT=0x4, ERR=0x8, HUP=0x10, NVAL=0x20, RDHUP=0x2000. ERR/HUP/NVAL are always reported; IN includes stream EOF/listener accept readiness. Stale/foreign handles get NVAL |
| 10 / INFO | `descriptor`, writable `buffer`, `length=64`; writes `SocketInfo`, return 0. Fields include type/state, local/remote tuple, sticky error, readable/writable bytes, peer send window, congestion window, RTO, retransmissions and cumulative data bytes (excluding retransmission duplicates) |

Socket descriptors belong to the calling PID, are not VFS descriptors and are
not inherited/shared with child tasks. There are sixteen descriptors and sixteen
TCP connection slots globally (including half-open and closing connections).
UDP shares eight endpoint slots with syscall 239. Dead owners are reaped.
Info state values are the `NativeTcpState` enum (0=idle, 1=listen, 2=SYN sent,
3=SYN received, 4=established, 5=close wait, 6=FIN wait 1, 7=FIN wait 2,
8=closing, 9=last ACK, 10=TIME_WAIT, 11=closed, 12=error); UDP state stays idle.
Link/configuration changes fail TCP sockets. Reopen after recovery; UDP wildcard
bindings survive with cleared queues. INFO reads errors without clearing them.

Errors use the named `WSOCK_*` constants: -9 bad descriptor/owner, -11 try again,
-14 invalid user pages/structure size, -22 invalid request, -24 capacity exhausted,
-32 write direction closed, -98 address/port in use, -100 network down/unconfigured,
-102 configuration changed, -104 reset, -106 already connected,
-107 not connected, -110 timeout, -111 refused, -115 connect in progress.
`native_socket_wait` optionally polls and sleeps in userspace, avoiding a blocked
syscall stack. No POSIX socket/file integration or TLS is provided by this ABI.

ABI 17 extends `STORAGE_STATE`: action 2 takes `(path, output, capacity)` and
copies the owning directory mount's absolute path including NUL (0=success,
-1=error). Action 3 takes `(index, output, capacity)` and enumerates directory
mounts, starting with `/` (1=entry, 0=end, -1=error). Capacity must be at least
256. File-only mounts are not Trash destinations. Volume queries require a
canonical path; directory mounts are recorded when attached.

`FILE_OPERATION` action 0 takes `(fd, path, FileSnapshot*)` and captures a
runtime identity, mutation revision and size for the open regular file, after
verifying its namespace path. Action 1 takes the same arguments and validates
the snapshot. Both return 0 or -1. Action 2 atomically validates, closes the
exclusive descriptor, and removes that exact unchanged source under the
filesystem mutex: 0=removed; -1=not matched/descriptor remains open;
-2=descriptor closed but removal failed. Consumed descriptors are retired by
the kernel. Mutations on RAMFS, ext4 and FAT32/exFAT advance the revision even
when wall-clock timestamps are missing or too coarse.
Read-only append-only providers mark the revision with
`FILE_SNAPSHOT_APPEND_ONLY`; their size comes from `stat`, and validation permits
growth beyond the captured prefix. Action 2 refuses these live sources. Their
captured prefix can be exported without requiring the live log to stop growing.

Action 3 takes `(staged_path, target_path)`. Both files must be closed regular
files in one directory; the target can be absent. It publishes via atomic
exchange/rename on ext4/RAMFS or the recoverable FAT save transaction on
FAT32/exFAT. It returns 0 or -1; an I/O failure may follow partial transaction
progress, so retain the original source and allow filesystem recovery. This
operation accepts an already streamed file without loading it all into memory.

`AUDIO` actions:

| Action | Arguments and result |
| --- | --- |
| 0 | arg=0; probe analog routes, return mask speaker=2/headphone=4/line=8 |
| 1 / 2 | arg=kind (0=automatic, 1=speaker, 2=headphone, 3=line); diagnostic tone / alternate-DAC tone; return 0 |
| 3 / 4 / 5 | arg=0; read E470 EC audio byte / clear hardware mute bit / toggle hardware mute bit; read returns raw byte, writes return 0 after readback |
| 6 | Return volume percentage in bits 0–7 and software mute in bit 8; no hardware probe |
| 7 | arg=kind; open the calling PID's stereo interleaved signed 16-bit little-endian PCM stream. Up to eight PIDs share the output. Third argument 0 preserves the original 48000 Hz interface and returns 0. Requests 44100/48000 now negotiate the common 48000 Hz mixing rate and return 48000; clients resample as needed. Auto shares the current route, or prefers detected headphones on first open. A conflicting explicit route returns -3. Supported E470 firmware mute is cleared on device setup; system software mute is preserved |
| 8 | arg=user PCM pointer, bytes=4..65536 and a multiple of 4; verify all pages present/user-readable, append to the PID's bounded 64 KiB queue with backpressure, return bytes accepted or a negative error. Blocking waits release the hardware service so other clients continue |
| 9 | Drain only this PID's submitted PCM; starts short streams below the 32 KiB auto-start threshold; returns 0 once its own contribution has actually played, without stopping other clients |
| 10 | Stop and close the owning stream, return 0. Owner exit/interruption also triggers cleanup |
| 11 | arg=volume 0..100; update shared volume, return 0; does not change software mute |
| 12 | arg=0 unmute software / 1 mute software / 2 toggle software mute; return 0; volume level is retained |
| 13 | ABI 12. Same buffer rules as action 8; copy available space and return bytes accepted (possibly 0 or partial) without waiting for DMA space. Advance the source pointer before retrying; negative errors require closing the stream |
| 14 | ABI 12. arg=1 pause / 0 resume this PID's stream; retain unmixed queued samples. Already mixed hardware PCM has a bounded ~90 ms tail. Other clients continue. Once that tail finishes, an otherwise idle/paused device needs no periodic service |
| 15 | ABI 12. Return queued PCM bytes. arg=1 also starts a short stream below the prefill threshold; arg=0 reads the service's latest counters without waking it. Poll for zero to finish without a blocking drain |
| 16 | ABI 12. arg=0; read this PID's actually played PCM contribution without waking the worker. Paused/starved clients do not inherit another client's elapsed time. Divide by actual rate times 4 for elapsed seconds |
| 17 | ABI 13. Owner-only stream volume: arg=0..100 and bytes=0 unmuted / 1 muted. Publish app gain/mute without changing shared system volume/mute. The audio worker applies the combined app/system level; a new stream starts at 100%, unmuted |

Only the opening PID can write/drain/close or use actions 13–17. Actions 11/12 control the global mixer; action 17 controls only the owning stream.
There is one 256 KiB DMA ring with a reserved page. The audio worker mixes
256-frame blocks and keeps at most about 85 ms committed to hardware. Signed
32-bit summing applies per-client gain/mute, then saturates to signed 16-bit;
system gain/mute is applied once at the final output. A contribution journal
credits each client's Played counter as DMA advances. Slot generations prevent
a reopened PID/slot from inheriting old playback credit. One starving client
is silent while others continue and can resume on a later write. Closing or
exiting releases only that client's queue; the last close stops the hardware.
PCM pages/descriptors stay pinned even on failed device shutdown.
The MP3 decoder belongs to userspace and is not part of this syscall ABI.

Paths accept absolute and CWD-relative forms, `.` and `..`, with a current
255-byte userspace limit. File metadata structures are in `src/fs/fileinfo.h`;
timestamp fields can be unknown while UTC semantics are unfinished.

The shell uses `REPLACE` for `write`, ordinary extension for `append`, and
non-overwriting `RENAME` for `mv`. Direct `O_TRUNC` writes have different,
non-atomic behavior. See [storage](../docs/PERSISTENT_STORAGE.md).

`WAITPID` supports one exact child, not process groups or a full POSIX wait API.
Start-menu requests interrupt shell stdin with `-2`; the shell then consumes the
path through syscall 20 and uses the same foreground launch/wait path as `run`.
Ctrl+C cancellation and descriptor/window cleanup are described in
[applications](../docs/APP_LOADING.md).

## Taskbar appearance

Desktop call 237 accepts TASKBAR_STYLE_GET (15) and TASKBAR_STYLE_SET (16)
with a caller-owned window. Pass zero for the data and length arguments.
GET takes offset zero and returns Classic (0) or Soft (1). SET takes the
style in the offset argument, saves /etc/taskbar.cfg and returns zero on
success. Both operations return -1 on failure. Start button preferences
remain independent.
