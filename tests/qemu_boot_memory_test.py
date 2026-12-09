#!/usr/bin/env python3
"""Cold 1080p CPU boot accounting on a disposable USB copy, not a GPU test."""
import json
import struct
import subprocess
import time
from pathlib import Path
import qemu_storage_smoke as smoke
from qemu_audio_test import boot
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from image_io import copy_sparse


def main():
    symbols = {}
    for line in subprocess.check_output(['nm', '-n', '-C', str(smoke.ROOT / 'wyzar')], text=True).splitlines():
        parts = line.split(maxsplit=2)
        if len(parts) == 3:
            symbols[parts[2]] = int(parts[0], 16)
    smoke.OUT.mkdir(exist_ok=True)
    smoke.IMAGE = smoke.OUT / 'boot-memory-test.img'
    source = smoke.ROOT / 'wyzar-usb.img'
    with source.open('rb') as src, smoke.IMAGE.open('wb') as dst:
        copy_sparse(src, dst, source.stat().st_size)
    smoke.BOOT_ISO = False
    q = smoke.Qemu(resolution=(1920, 1080))
    def read(address, size):
        target = smoke.OUT / 'boot-memory-state.bin'
        assert not q.monitor(f'memsave 0x{address:x} {size} "{target}"')
        return target.read_bytes()
    def value(name, size=8):
        return int.from_bytes(read(symbols[name], size), 'little')
    try:
        boot(q, 'boot-memory-cold')
        time.sleep(2)
        q.command('stop')
        total = value('total_usable_ram')
        current, count = value('pmm_cur_region', 4), value('pmm_region_count', 4)
        regions = struct.unpack('<' + 'Q' * count * 2, read(symbols['pmm_regions'], count * 16))
        free = value('pmm_free_count') * 4096 + sum(regions[i * 2 + 1] - regions[i * 2] for i in range(current, count))
        block = value('g_heap_head')
        reserved = available = blocks = 0
        while block:
            data = read(block, 48)
            size = struct.unpack_from('<Q', data)[0]
            reserved += size
            if data[8]:
                available += size - 48
            block = struct.unpack_from('<Q', data, 24)[0]
            blocks += 1
            assert blocks < 30000
        assert value('g_recovery_retired', 1) == 1
        assert not value('g_wallpaper_upload', 4) and not value('g_desktop_capture', 4)
        assert not any(read(symbols['video_pool::pixels'], 16 * 8))
        assert available < 6 * 1024 * 1024, 'boot high-water heap was retained'
        result = dict(pmm_used_mib=round((total-free)/1048576, 2),
                      heap_reserved_mib=round(reserved/1048576, 2),
                      heap_free_mib=round(available/1048576, 2),
                      heap_live_mib=round(value('g_heap_bytes_used')/1048576, 2),
                      windows=value('g_window_count', 4))
        (smoke.OUT / 'boot-memory-current.json').write_text(json.dumps(result, indent=2) + '\n')
        print('PASS cold 1080p CPU boot:', json.dumps(result), flush=True)
        q.command('cont')
    finally:
        q.close()


if __name__ == '__main__':
    main()
