"""Check the compact GB203 image on a disposable larger USB, without a GPU."""
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import zlib

import qemu_storage_smoke as smoke


def boot(number):
    q = smoke.Qemu(memory='1536M', monitor_port=45956,
                   extra_args=('-smp', '3,cores=3,threads=1,sockets=1', '-cpu', 'max'))
    try:
        if number == 2:
            # Entry 5 runs the diagnostic worker. With no GB203 it declines
            # DMA and tests trace writes to the ESP after root relocation.
            time.sleep(7)
            for _ in range(4):
                q.monitor('sendkey down 80')
                time.sleep(.45)
            q.monitor('sendkey ret 80')
        log = ''
        for _ in range(110):
            time.sleep(2)
            try:
                log = q.capture(f'gb203-auto-{number}')
            except AssertionError as error:
                if 'Invalid addr' in str(error):
                    continue
                raise
            assert 'PANIC' not in log and 'RAM recovery mode' not in log, log[-1200:]
            if 'Disk shell ready' in log and (number == 1 or 'RTX5080.TXT saved' in log):
                break
        else:
            raise AssertionError(log[-1500:])
        assert 'ext4 journal active on USB system root' in log
        assert ('USB storage ready.' in log) == (number == 1)
        assert ('audio discovery and service disabled' in log) == (number == 2)
        if number == 2:
            assert 'skipped: desktop hardware' in log
        q.type('shutdown\n', pause=0.2)
        assert q.proc.wait(timeout=20) == 0
    finally:
        if q.proc.poll() is None:
            q.close()
        else:
            q.stream.close()
            q.sock.close()


def main(image):
    assert image.stat().st_size == 513 * 1024**2
    with tempfile.TemporaryDirectory() as tmp:
        disk = Path(tmp) / 'stick.img'
        shutil.copyfile(image, disk)
        smoke.IMAGE = disk
        with disk.open('r+b') as f:
            original = f.read(1024)
            policy = original[512:]
            assert policy[:16] == b'WYZAR-AUTOGROW1\0'
            assert struct.unpack_from('<IIQQ', policy, 16) == (1, 1, 526336, 524288)
            assert zlib.crc32(policy[:508]) == int.from_bytes(policy[508:], 'little')
            f.truncate(1024**3)
        for number in (1, 2):
            boot(number)
            volume = Path(tmp) / 'root.img'
            with disk.open('rb') as f, volume.open('wb') as out:
                header = f.read(1024)
                assert header[:470] == original[:470] and header[478:] == original[478:]
                start, length = struct.unpack_from('<II', header, 470)
                assert (start, length) == (513 * 2048, 511 * 2048)
                f.seek((2048+289)*512)
                trace = f.read(65536)
                assert trace.startswith(b'WyzarOS RTX 5080 Phase 17C trace v1')
                if number == 1:
                    assert b'No diagnostic recorded yet' in trace
                else:
                    assert b'Trace complete, worker returned' in trace
                    assert b'CPU placement probe returned' in trace
                f.seek(start*512)
                shutil.copyfileobj(f, out, 1 << 20)
            subprocess.run(['e2fsck', '-fn', volume], capture_output=True, check=True)
            for name in ('bootloader-570.144.bin','fmc-570.144.bin','gsp-570.144.bin','LICENCE.nvidia'):
                actual = Path(tmp) / name
                subprocess.run(['debugfs','-R',f'dump /share/gb203/{name} {actual}',volume],
                               capture_output=True, check=True)
                assert actual.read_bytes() == (smoke.ROOT/'.storage-test/nvref/gb203'/name).read_bytes()
            print(f'Boot {number} passed, 511 MiB expanded filesystem clean, firmware and trace verified', flush=True)


if __name__ == '__main__':
    main(Path(sys.argv[1]).resolve(strict=True))
