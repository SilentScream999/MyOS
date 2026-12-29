#ifndef WYZAR_USB_STORAGE_H
#define WYZAR_USB_STORAGE_H
#include "scsi_retry.h"
#include "usb_storage_completion.h"
// Included by usbhelpers.h after ring/control helpers. USB-IF BOT 1.0:
// https://www.usb.org/sites/default/files/usbmassbulk_10.pdf
// One LUN, transparent SCSI, READ/WRITE(10), 512-byte sectors; no UAS.
struct usb_storage {
    USBDevice* dev;
    Ring in_ring, out_ring;
    uint8_t in_dci, out_dci;
    uint8_t* dma; // physically contiguous and aligned to a 64 KiB boundary
    uint64_t dma_allocation; // retained allocation, including alignment padding
    uint32_t tag;
    block_device disk;
    bool sync_unsupported;
};
static constexpr int USB_DISK_LIMIT=8;
// The upper slots are temporary during S3 enumeration. Mounted filesystems
// retain pointers to their original slots until the replacement is verified.
static usb_storage usb_disks[2*USB_DISK_LIMIT] = {};
static int usb_disk_limit=USB_DISK_LIMIT;
static int usb_disk_count = 0;
// One Normal TRB can describe up to 64 KiB without crossing a physical 64 KiB
// boundary. Reserve alignment padding rather than assuming page alignment suffices.
static constexpr uint32_t USB_STORAGE_DMA_BYTES = 65536;
static USBStorageCompletion usb_storage_completions[MAX_CONTROLLERS][256];
static Task* usb_storage_waiters[MAX_CONTROLLERS][256];
// Optional single-task diagnostic, serialized by the kernel gate. Count
// actual calls to the blocking wait separately from immediate completions.
struct USBStorageWaitProbe {
    Task* task=nullptr;
    unsigned transfers=0,poll_only=0,sleeps=0;
};
static USBStorageWaitProbe usb_storage_probe;
static bool usb_storage_dispatch_completion(XHCIController* hc, const USB_Response& r) {
    USBControlGuard guard;
    if (!r.gotresponse || (r.type != 32 && r.type != 33)) return false;
    unsigned slot = (r.ctrl >> 24) & 255, c = hc - xhci_hc;
    if (!usb_storage_completion_event(usb_storage_completions[c][slot], r.type,
            r.parameter, r.ctrl, r.status)) return false;
    Task* waiter = usb_storage_waiters[c][slot];
    if (waiter && waiter->state == TaskState::BLOCKED) {
        waiter->state = TaskState::READY; waiter->wake_at_tick = 0;
    }
    return true;
}
static bool usb_storage_begin_wait(USBDevice* dev, uint8_t type, uint64_t pointer, uint8_t dci) {
    auto& completion = usb_storage_completions[dev->hc - xhci_hc][dev->slot_id];
    if (!usb_storage_completion_arm(completion, type, dev->slot_id, dci, pointer)) return false;
    usb_storage_waiters[dev->hc - xhci_hc][dev->slot_id] = g_current_task;
    return true;
}

static __attribute__((noinline)) bool usb_storage_wait(USBDevice* dev, uint32_t type, uint64_t pointer, uint8_t dci, uint32_t bytes) {
    auto& completion = usb_storage_completions[dev->hc - xhci_hc][dev->slot_id];
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0" : "=r"(flags));
    const bool sleep = g_scheduler_ready && g_current_task && (flags & (1u << 9));
    const bool measured = usb_storage_probe.task && usb_storage_probe.task == g_current_task;
    if (measured) {
        ++usb_storage_probe.transfers;
        if (!sleep) ++usb_storage_probe.poll_only;
    }
    uint64_t end = _usb_rdtsc() + _usb_tsc_hz() * 2;
    while (_usb_rdtsc() < end) {
        boot_splash_tick();
        USBControlGuard guard;
        if (completion.complete) {
            uint32_t status = completion.status;
            completion.active = false;
            usb_storage_waiters[dev->hc - xhci_hc][dev->slot_id] = nullptr;
            bool ok = (status >> 24) == 1 && (type != 32 || (status & 0xffffff) == 0);
            if (!ok) {
                char detail[32];
                print((char*)"[storage] xHCI transfer failed, status:");
                to_hex(status, detail); print(detail);
                print((char*)"[storage] Requested transfer bytes:");
                to_str(bytes, detail); print(detail);
            }
            return ok;
        }
        USB_Response r = get_usb_response_raw(dev->hc, 0);
        if (r.gotresponse && !usb_defer(dev->hc, r)) {
            print((char*)"[storage] Deferred USB event queue full.");
            completion.active = false;
            usb_storage_waiters[dev->hc - xhci_hc][dev->slot_id] = nullptr;
            return false;
        }
        // Check and block with IRQs masked so a completion cannot be lost
        // between the test and sleeping. The dispatcher wakes us immediately;
        // a 1 ms wake also covers missed notifications and absent input polling.
        if (!completion.complete && sleep) {
            if (measured) ++usb_storage_probe.sleeps;
            task_sleep_ms(1);
        }
    }
    { USBControlGuard guard; completion.active = false;
      usb_storage_waiters[dev->hc - xhci_hc][dev->slot_id] = nullptr; }
    print((char*)"[storage] Timed out waiting for xHCI completion.");
    return false;
}
static bool usb_storage_bulk(usb_storage* s, bool in, uint32_t bytes) {
    if (!bytes || bytes > USB_STORAGE_DMA_BYTES || ((uint64_t)s->dma - HHDM) % USB_STORAGE_DMA_BYTES) return false;
    Ring* ring = in ? &s->in_ring : &s->out_ring;
    uint8_t dci = in ? s->in_dci : s->out_dci;
    {
    USBControlGuard guard;
    uint64_t pointer = ring->phys + ring->enq * 16;
    if (!usb_storage_begin_wait(s->dev, 32, pointer, dci)) return false;
    ring_push_cmd(ring, (1u << 10) | (1u << 5), (uint64_t)s->dma - HHDM, bytes);
    __asm__ volatile("sfence" ::: "memory");
    s->dev->hc->doorbell32[s->dev->slot_id] = dci;
    }
    return usb_storage_wait(s->dev, 32, 0, dci, bytes);
}
static uint32_t usb_scsi_be32(const uint8_t* p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static void usb_scsi_put32(uint8_t* p, uint32_t n) {
    p[0] = n >> 24; p[1] = n >> 16; p[2] = n >> 8; p[3] = n;
}
// Returns 0 success, 1 command failure (REQUEST SENSE is allowed), -1 transport
// failure. A failed transport is offlined rather than reusing live DMA/rings.
static int usb_storage_command(usb_storage* s, const uint8_t* cdb, uint8_t cdb_len, bool in, void* data, uint32_t bytes) {
    if (!s->disk.online || s->dev->hc->needsResetting || bytes > USB_STORAGE_DMA_BYTES) return -1;
    uint32_t tag = ++s->tag;
    for (int i = 0; i < 31; ++i) s->dma[i] = 0;
    s->dma[0] = 'U'; s->dma[1] = 'S'; s->dma[2] = 'B'; s->dma[3] = 'C';
    for (int i = 0; i < 4; ++i) { s->dma[4 + i] = tag >> (8 * i); s->dma[8 + i] = bytes >> (8 * i); }
    s->dma[12] = in ? 0x80 : 0; s->dma[14] = cdb_len;
    for (int i = 0; i < cdb_len; ++i) s->dma[15 + i] = cdb[i];
    bool ok = usb_storage_bulk(s, false, 31);
    if (ok && bytes) {
        if (!in) memcpy(s->dma, data, bytes);
        ok = usb_storage_bulk(s, in, bytes);
        if (ok && in) memcpy(data, s->dma, bytes);
    }
    if (ok) ok = usb_storage_bulk(s, true, 13);
    if (ok) {
        ok = s->dma[0] == 'U' && s->dma[1] == 'S' && s->dma[2] == 'B' && s->dma[3] == 'S';
        for (int i = 0; i < 4; ++i) if (s->dma[4 + i] != (uint8_t)(tag >> (8 * i))) ok = false;
        uint32_t residue = (uint32_t)s->dma[8] | (uint32_t)s->dma[9] << 8 | (uint32_t)s->dma[10] << 16 | (uint32_t)s->dma[11] << 24;
        if (ok && residue <= bytes && s->dma[12] == 1) return 1;
        ok = ok && residue == 0 && s->dma[12] == 0;
    }
    if (!ok) {
        s->disk.online = false;
        print((char*)"[storage] USB transport failed; disk offline until reboot.");
        char opcode[32]; to_hex(cdb[0], opcode);
        print((char*)"[storage] Failed SCSI opcode:"); print(opcode);
        return -1;
    }
    return 0;
}
static int usb_scsi_retry_command(void* context, const uint8_t* cdb, uint8_t length,
                                  bool in, void* data, uint32_t bytes) {
    return usb_storage_command((usb_storage*)context, cdb, length, in, data, bytes);
}
static uint64_t usb_scsi_retry_now(void*) { return _usb_rdtsc() / (_usb_tsc_hz() / 1000); }
static void usb_scsi_retry_pause(void*, uint32_t ms) {
    uint64_t start = usb_scsi_retry_now(nullptr);
    while (usb_scsi_retry_now(nullptr) - start < ms) {
        boot_splash_tick();
        __asm__ volatile("pause");
    }
}
static void usb_storage_log_device(usb_storage* s) {
    char line[192] = {}, value[32]; char* cursor = line;
    auto text = [&](const char* part) {
        while (*part && cursor < line + sizeof(line) - 1) *cursor++ = *part++;
        *cursor = 0;
    };
    auto number = [&](uint64_t n) { to_str(n, value); text(value); };
    text("[storage] USB disk="); number(s - usb_disks);
    text(" controller="); number(s->dev->hc - xhci_hc);
    text(" root-port="); number(s->dev->root_port_num);
    text(" slot="); number(s->dev->slot_id);
    text(" VID="); to_hex(s->dev->vendor_id, value); text(value);
    text(" PID="); to_hex(s->dev->product_id, value); text(value);
    print(line);
}
static void usb_scsi_retry_report(void* context, uint8_t opcode, const scsi_sense* sense) {
    char value[32];
    usb_storage_log_device((usb_storage*)context);
    print((char*)"[storage] SCSI command failed; opcode:");
    to_hex(opcode, value); print(value);
    if (!sense) { print((char*)"[storage] Invalid/unsupported REQUEST SENSE response."); return; }
    // Pack key/ASC/ASCQ for a compact, unambiguous hardware diagnostic.
    print((char*)"[storage] Sense key/ASC/ASCQ (hex 0xKKAAQQ):");
    to_hex(((uint32_t)sense->key << 16) | ((uint32_t)sense->asc << 8) | sense->ascq, value); print(value);
    if (sense->key == 2 && sense->asc == 0x3a && sense->ascq == 0)
        print((char*)"[storage] Device reports no medium.");
    if (opcode == 0x28 && sense->key == 6 && sense->asc == 0x28) {
        ((usb_storage*)context)->disk.online = false;
        print((char*)"[storage] Media changed; disk offline until reboot.");
    }
}
static bool usb_scsi_read_retry(usb_storage* s, const uint8_t* cdb, uint8_t length,
                               bool in, void* data, uint32_t bytes, uint32_t budget_ms,
                               bool startup = false) {
    scsi_retry_ops ops = {s, usb_scsi_retry_command, usb_scsi_retry_now,
                         usb_scsi_retry_pause, usb_scsi_retry_report};
    return scsi_read_with_retry(ops, cdb, length, in, data, bytes, budget_ms, startup);
}
static bool usb_disk_read_sectors(block_device* d, uint64_t lba, uint32_t count, void* data) {
    if (!data || !count || lba >= d->sectors || count > d->sectors - lba ||
        lba > 0xffffffffULL || count > 0x100000000ULL - lba) return false;
    usb_storage* s = (usb_storage*)d->context;
    while (count) {
        uint32_t take = count > USB_STORAGE_DMA_BYTES / 512 ? USB_STORAGE_DMA_BYTES / 512 : count;
        uint8_t cdb[10] = {0x28};
        usb_scsi_put32(cdb + 2, (uint32_t)lba);
        cdb[7] = take >> 8; cdb[8] = take;
        if (!usb_scsi_read_retry(s, cdb, 10, true, data, take * 512, 1000)) return false;
        lba += take; count -= take;
        data = (uint8_t*)data + take * 512;
    }
    return true;
}
static bool usb_disk_read(block_device* d, uint64_t lba, void* data) {
    return usb_disk_read_sectors(d, lba, 1, data);
}
static bool usb_storage_write_command(usb_storage* s, const uint8_t* cdb,
                                      void* data, uint32_t bytes) {
    int result = usb_storage_command(s, cdb, 10, false, data, bytes);
    if (result != 1) return result == 0;
    // A completed SCSI rejection permits REQUEST SENSE. Capture the reason
    // without replaying a write or reusing a failed transport.
    uint8_t request[6] = {3, 0, 0, 0, 18, 0}, response[18] = {};
    scsi_sense sense{};
    if (usb_storage_command(s, request, 6, true, response, sizeof(response)) == 0) {
        bool valid = scsi_decode_sense(response, sizeof(response), &sense);
        usb_scsi_retry_report(s, cdb[0], valid ? &sense : nullptr);
        // SYNCHRONIZE CACHE is optional on some USB flash controllers. A
        // precise unsupported-opcode response permits completion using the
        // device's WRITE(10) completion semantics, without an explicit flush.
        if (valid && cdb[0] == 0x35 && !data && !bytes &&
            sense.key == 5 && sense.asc == 0x20 && sense.ascq == 0) {
            s->sync_unsupported = true;
            print((char*)"[storage] Cache flush unsupported; using completed USB writes without an explicit device flush.");
            return true;
        }
    }
    return false;
}
static bool usb_disk_write_sectors(block_device* d, uint64_t lba, uint32_t count, const void* data) {
    if (!d->online || !data || !count || lba >= d->sectors || count > d->sectors - lba ||
        lba > 0xffffffffULL || count > 0x100000000ULL - lba) return false;
    usb_storage* s = (usb_storage*)d->context;
    while (count) {
        uint32_t take = count > USB_STORAGE_DMA_BYTES / 512 ? USB_STORAGE_DMA_BYTES / 512 : count;
        uint8_t cdb[10] = {0x2a}; usb_scsi_put32(cdb + 2, (uint32_t)lba);
        cdb[7] = take >> 8; cdb[8] = take;
        // Never retry a failed write: completion may be uncertain.
        if (!usb_storage_write_command(s, cdb, (void*)data, take * 512)) return false;
        lba += take; count -= take; data = (const uint8_t*)data + take * 512;
    }
    return true;
}
static bool usb_disk_write(block_device* d, uint64_t lba, const void* data) {
    return usb_disk_write_sectors(d, lba, 1, data);
}
static bool usb_disk_flush(block_device* d) {
    if (!d || !d->online) return false;
    auto* s = (usb_storage*)d->context;
    if (s->sync_unsupported) { d->flush_unsupported = true; return true; }
    uint8_t cdb[10] = {0x35};
    bool ok = usb_storage_write_command(s, cdb, nullptr, 0);
    d->flush_unsupported = s->sync_unsupported;
    return ok;
}
static bool usb_storage_is_device(USBDevice* dev) {
    for (int i = 0; i < usb_disk_count; ++i) if (usb_disks[i].dev == dev) return true;
    return false;
}
static void usb_storage_reset_controller(XHCIController* hc) {
    // Keep old block_device objects stable: mounted vnodes must never target a
    // different device after reconnect or slot reuse.
    for (int i = 0; i < usb_disk_count; ++i)
        if (usb_disks[i].dev->hc == hc) usb_disks[i].disk.online = false;
    usb_deferred_events* q = usb_pending_for(hc); q->head = q->count = 0;
}
static bool usb_storage_configure(USBDevice* dev, uint8_t in_ep, uint16_t in_mps, uint8_t out_ep, uint16_t out_mps,
                                   uint8_t in_burst = 0, uint8_t out_burst = 0) {
    if (usb_disk_count >= usb_disk_limit || !in_ep || !out_ep || !in_mps || !out_mps) return false;
    usb_storage* s = &usb_disks[usb_disk_count++];
    s->dev = dev; s->in_dci = in_ep * 2 + 1; s->out_dci = out_ep * 2; s->tag = 0;
    s->sync_unsupported = false;
    s->disk.flush_unsupported = false;
    // Retain both allocation and aligned subrange while any old handle exists.
    s->dma_allocation = alloc_phys_pages((USB_STORAGE_DMA_BYTES * 2) / PAGE_SIZE);
    uint64_t aligned = (s->dma_allocation + USB_STORAGE_DMA_BYTES - 1) & ~(uint64_t)(USB_STORAGE_DMA_BYTES - 1);
    s->dma = (uint8_t*)(HHDM + aligned);
    ring_init(&s->in_ring); ring_init(&s->out_ring);
    size_t stride = (dev->hc->hcc1 & 4) ? 64 : 32;
    volatile uint32_t* ctx = (volatile uint32_t*)alloc_table();
    for (int j = 0; j < 1024; ++j) ctx[j] = 0;
    ctx[1] = 1u | (1u << s->in_dci) | (1u << s->out_dci);
    volatile uint32_t* slot = (volatile uint32_t*)((uint64_t)ctx + stride);
    volatile uint32_t* old = (volatile uint32_t*)dev->device_ctx;
    for (size_t j = 0; j < stride / 4; ++j) slot[j] = old[j];
    uint8_t max_dci = s->in_dci > s->out_dci ? s->in_dci : s->out_dci;
    slot[0] = (slot[0] & ~(31u << 27)) | (uint32_t)max_dci << 27;
    for (int direction = 0; direction < 2; ++direction) {
        uint8_t dci = direction ? s->in_dci : s->out_dci;
        uint16_t mps = direction ? in_mps : out_mps;
        Ring* r = direction ? &s->in_ring : &s->out_ring;
        volatile uint32_t* ep = (volatile uint32_t*)((uint64_t)ctx + stride * (dci + 1));
        uint8_t burst = direction ? in_burst : out_burst;
        ep[1] = (3u << 1) | ((direction ? 6u : 2u) << 3) | ((uint32_t)burst << 8) | (uint32_t)mps << 16;
        ep[2] = (uint32_t)r->phys | 1; ep[3] = r->phys >> 32; ep[4] = 512;
    }
    uint64_t command = dev->hc->cr.phys + dev->hc->cr.enq * 16;
    if (!usb_storage_begin_wait(dev, 33, command, 0)) return false;
    ring_push_cmd(&dev->hc->cr, (12u << 10) | (dev->slot_id << 24), (uint64_t)ctx - HHDM, 0);
    dev->hc->doorbell32[0] = 0;
    if (!usb_storage_wait(dev, 33, command, 0, 0)) return false;
    s->disk.context = s; s->disk.online = true; s->disk.sectors = 0;
    s->disk.read = usb_disk_read; s->disk.write = usb_disk_write; s->disk.flush = usb_disk_flush;
    s->disk.read_sectors = usb_disk_read_sectors;
    s->disk.write_sectors = usb_disk_write_sectors;
    // Give a cold device up to five seconds of readiness polling. A device
    // already ready proceeds immediately, without a fixed boot delay. Initial
    // no-medium responses share this deadline with other startup conditions.
    uint8_t tur[6] = {};
    usb_storage_log_device(s);
    print((char*)"[storage] Checking cold-start disk readiness (up to five seconds)...");
#if BOOT_DIAGNOSTICS
    uint64_t readiness_started = usb_scsi_retry_now(nullptr);
#endif
    bool ready = usb_scsi_read_retry(s, tur, 6, false, nullptr, 0, 5000, true);
    uint8_t cdb[10] = {0x25}, capacity[8];
    if (!ready || !usb_scsi_read_retry(s, cdb, 10, true, capacity, 8, 2000, true) ||
        usb_scsi_be32(capacity + 4) != 512 || usb_scsi_be32(capacity) == 0xffffffff) {
        usb_storage_log_device(s);
        print((char*)(ready ? "[storage] Disk capacity check failed; leaving disk offline." :
                            "[storage] Disk readiness failed or timed out; leaving disk offline."));
        s->disk.online = false; return false;
    }
    s->disk.sectors = (uint64_t)usb_scsi_be32(capacity) + 1;
#if BOOT_DIAGNOSTICS
    char elapsed[32]; to_str(usb_scsi_retry_now(nullptr) - readiness_started, elapsed);
    print((char*)"[storage] Readiness/capacity milliseconds:"); print(elapsed);
#endif
    usb_storage_log_device(s);
    char size[32]; to_str(s->disk.sectors, size);
    print((char*)"[storage] USB SCSI disk ready (512-byte sectors).");
    print((char*)"[storage] Sector count:"); print(size);
    return true;
}
#endif
