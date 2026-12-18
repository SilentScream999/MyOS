"""Boot the normal USB in a disposable snapshot and verify its kernel log."""
from contextlib import ExitStack
from pathlib import Path
import subprocess
import tempfile
import time

import qemu_storage_smoke as smoke
from qemu_tpm_probe_test import stop


def check(device):
    with tempfile.TemporaryDirectory() as tmp, ExitStack() as cleanup:
        args = ['-nic', 'none', '-snapshot']
        if device:
            sock = Path(tmp) / 'ctrl'
            sim = subprocess.Popen(['swtpm', 'socket', '--tpm2', '--tpmstate',
                                    f'dir={tmp}', '--ctrl', f'type=unixio,path={sock}'])
            cleanup.callback(stop, sim)
            for _ in range(100):
                if sock.exists():
                    break
                time.sleep(.02)
            assert sock.exists()
            args += ['-chardev', f'socket,id=ctrl,path={sock}', '-tpmdev',
                     'emulator,id=tpm0,chardev=ctrl', '-device', f'{device},tpmdev=tpm0']
        smoke.IMAGE = smoke.ROOT / 'wyzar-usb.img'
        vm = smoke.Qemu(extra_args=args)
        cleanup.callback(vm.close)
        log = ''
        for _ in range(60):
            time.sleep(1)
            try:
                log = vm.capture('tpm-handoff')
            except AssertionError:
                continue
            if 'Shell task started inside WM frame' in log:
                break
        else:
            raise AssertionError(log[-500:])
        expected = 'SHA-256 PCRs 0/4/7 readable' if device else 'TPM unavailable'
        assert 'UEFI: ' + expected in log, log[-500:]
        print('PASS: USB handoff', device or 'without TPM', flush=True)


if __name__ == '__main__':
    for transport in ('tpm-crb', None, 'tpm-tis'):
        check(transport)
