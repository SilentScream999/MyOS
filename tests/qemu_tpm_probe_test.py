"""Boot the diagnostic as removable media with and without firmware TCG2."""
from contextlib import ExitStack
from pathlib import Path
import subprocess
import tempfile
import time


def stop(process):
    process.terminate()
    process.wait(timeout=5)


def check(device):
    with tempfile.TemporaryDirectory() as tmp, ExitStack() as cleanup:
        root = Path(tmp)
        log = root / 'console'
        args = ['qemu-system-x86_64', '-machine', 'q35', '-m', '512M',
                '-bios', '/usr/share/OVMF/OVMF_CODE.fd', '-display', 'none',
                '-serial', f'file:{log}', '-monitor', 'none', '-nic', 'none',
                '-device', 'qemu-xhci', '-drive',
                'if=none,id=probe,file=build/tpm-probe.img,format=raw,readonly=on',
                '-device', 'usb-storage,drive=probe,bootindex=1']
        if device:
            sock = root / 'ctrl'
            sim = subprocess.Popen(['swtpm', 'socket', '--tpm2', '--tpmstate',
                                    f'dir={root}', '--ctrl', f'type=unixio,path={sock}'])
            cleanup.callback(stop, sim)
            for _ in range(100):
                if sock.exists():
                    break
                time.sleep(.02)
            assert sock.exists()
            args += ['-chardev', f'socket,id=ctrl,path={sock}', '-tpmdev',
                     'emulator,id=tpm0,chardev=ctrl', '-device', f'{device},tpmdev=tpm0']
        vm = subprocess.Popen(args)
        cleanup.callback(stop, vm)
        for _ in range(240):
            time.sleep(.25)
            assert vm.poll() is None
            output = log.read_bytes() if log.exists() else b''
            if b'Check complete' in output:
                break
        else:
            raise AssertionError(output[-400:])
        expected = b'passed, SHA-256 bank active' if device else b'TCG2 protocol unavailable'
        assert expected in output and b'Secure Boot: disabled' in output, output[-400:]
        if device:
            for label in (b'TPM listed:', b'TPM active:', b'UEFI supported:', b'UEFI active:', b'Direct bank query:'):
                assert label in output and b'SHA-256' in output.split(label, 1)[1].split(b'\r')[0],output[-550:]
            assert b'Bank change interface: present (untested)' in output, output[-550:]
            assert b'SHA-256 PCRs 0/4/7 readable' in output, output[-650:]
            assert b'Previous bank request:' in output and b'No bank change requested.' in output
        else:
            assert b'Bank change interface:' not in output
            assert b'TPM active:' not in output and b'UEFI bank list unavailable' in output
        print('PASS: UEFI diagnostic', device or 'without TPM', flush=True)


if __name__ == '__main__':
    for transport in (None, 'tpm-tis', 'tpm-crb'):
        check(transport)
