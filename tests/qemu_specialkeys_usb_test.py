"""Run the special-key helper from the packaged USB ext4 root, then read its saved capture."""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

import qemu_storage_smoke as smoke
from qemu_audio_test import boot
sys.path.insert(0, str(smoke.ROOT / 'tools'))
from read_fn_capture import decode, stage_labels


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='specialkeys-usb-', dir=smoke.OUT) as directory:
        work = Path(directory)
        smoke.BOOT_ISO = False
        smoke.IMAGE = work / 'system.img'
        shutil.copyfile(args.image, smoke.IMAGE)
        q = smoke.Qemu(input_devices=False)
        try:
            boot(q, 'specialkeys-usb-boot')
            log = q.capture('specialkeys-usb-root')
            assert '[storage] ext4 journal active on USB system root.' in log, log[-6000:]
            q.type('audio specialkeys\n', pause=1)
            for key in ('a', 'f4', 'f5', 'f6'):
                q.monitor(f'sendkey {key} 60')
                time.sleep(.2)
            # The guided helper takes 42 seconds and fsyncs its output.
            time.sleep(45)
            q.type('shutdown\n', pause=0)
            assert q.proc.wait(timeout=20) == 0
        finally:
            if q.proc.poll() is None:
                q.close()
        partition = work / 'root.img'
        with smoke.IMAGE.open('rb') as disk, partition.open('wb') as output:
            disk.seek(446 + 16 + 8)
            disk.seek(int.from_bytes(disk.read(4), 'little') * 512)
            shutil.copyfileobj(disk, output)
        subprocess.run(['e2fsck', '-fn', str(partition)], check=True, capture_output=True)
        def read(path):
            return subprocess.check_output(['debugfs', '-R', 'cat ' + path, str(partition)], stderr=subprocess.DEVNULL)
        assert read('/share/system/fn_special_diag.elf') == (smoke.ROOT / 'build/fn_special_diag.elf').read_bytes()
        trace, dropped, flags, tables = decode(read('/home/specialkeys.bin'))
        assert not dropped and flags == 8
        assert {e[3] for e in trace if e[2] == 4} == set(range(14))
        assert len(stage_labels(flags)) == 14 and {0, 2}.issubset(tables)
        raw = {e[1] for e in trace if e[2] == 0}
        assert {0x1e, 0x3e, 0x3f, 0x40}.issubset(raw), raw
        print('PASS: packaged ext4 helper matches build, launches from USB, captures 14 stages/raw keys, persists output and shuts down cleanly')


if __name__ == '__main__':
    main()
