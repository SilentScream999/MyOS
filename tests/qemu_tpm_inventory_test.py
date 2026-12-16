"""Boot unmodified WyzarOS against disposable TPM interfaces. Requires swtpm."""
import subprocess
import tempfile
import time
from pathlib import Path
import qemu_storage_smoke as smoke
from qemu_wifi_handshake_test import symbols


def check(device, expected):
    address = symbols(smoke.ROOT / 'wyzar')['wifi::tpm_interface']
    with tempfile.TemporaryDirectory() as tmp:
        sock = Path(tmp) / 'ctrl'
        with subprocess.Popen(['swtpm', 'socket', '--tpm2', '--tpmstate', f'dir={tmp}',
                               '--ctrl', f'type=unixio,path={sock}']) as sim:
            try:
                for _ in range(100):
                    if sock.exists():
                        break
                    time.sleep(.02)
                assert sock.exists()
                q = smoke.Qemu(storage=False, extra_args=(
                    '-nic', 'none', '-chardev', f'socket,id=ctrl,path={sock}',
                    '-tpmdev', 'emulator,id=tpm0,chardev=ctrl', '-device', f'{device},tpmdev=tpm0'))
                try:
                    for _ in range(100):
                        time.sleep(.5)
                        try:
                            log = q.capture('inventory-' + device)
                        except AssertionError:
                            continue
                        if '[wm] Shell task started inside WM frame.' in log:
                            break
                    else:
                        raise AssertionError('No shell')
                    path = Path(tmp) / 'kind'
                    assert not q.monitor(f'memsave 0x{address:x} 4 "{path}"')
                    value = int.from_bytes(path.read_bytes(), 'little')
                    assert value == expected, (device, value)
                    print('PASS: guest detected', device, flush=True)
                finally:
                    q.close()
            finally:
                sim.terminate()
                sim.wait(timeout=5)


if __name__ == '__main__':
    smoke.BOOT_ISO = True
    smoke.ISO_PATH = smoke.ROOT / 'wyzar.iso'
    check('tpm-tis', 3)
    check('tpm-crb', 4)
