"""Exercise the runtime as a ring-3 ELF on a disposable, read-only test ISO."""
import io
import re
import socket
import struct
import subprocess
import tarfile
import tempfile
import time
from pathlib import Path
import qemu_storage_smoke as smoke
from qemu_network_common import wait_shell, wait_task

ROOT = smoke.ROOT
OUT = smoke.OUT / 'browser'
PROBE = ROOT / 'build/browser/probe.elf'


def symbols(path):
    return {p[-1]: int(p[0], 16) for line in subprocess.check_output(
        ['nm', '--defined-only', '-n', '-C', str(path)], text=True).splitlines() if len(p := line.split()) >= 3}


def make_iso(browser=None, worker=None):
    with tempfile.TemporaryDirectory() as directory:
        stage = Path(directory)
        boot = stage / 'boot'
        boot.mkdir()
        for target, source in [('wyzar','wyzar'), ('init.elf','build/init.elf')]:
            if worker and target == "wyzar":
                source = OUT / "wyzar-webcore"
            (boot/target).write_bytes((ROOT/source).read_bytes())
        with tarfile.open(ROOT/'initrd.tar') as src, tarfile.open(
                boot/'initrd.tar','w',format=tarfile.USTAR_FORMAT) as dst:
            if worker and (browser.parent/'fault-test.elf').exists():
                dst.add(browser.parent/'fault-test.elf',arcname='share/system/fault-test.elf')
            if worker:
                info = tarfile.TarInfo('share/system/webcore-page.elf')
                info.size = worker.stat().st_size
                assert 0 < info.size <= 80 * 1024 * 1024
                info.mode = 0o755
                with worker.open('rb') as data:
                    dst.addfile(info, data)
            for item in src:
                if worker and item.name.lstrip('./').startswith(('share/samples/', 'share/doom/', 'share/system/webcore-page.elf')):
                    continue
                if browser and item.name.lstrip('./') == 'bin/browser.wiz':
                    data = browser.read_bytes()
                    item.size = len(data)
                    dst.addfile(item,io.BytesIO(data))
                    continue
                dst.addfile(item, src.extractfile(item) if item.isfile() else None)
            for name, binary in ([] if browser else [('port', PROBE), ('frame', PROBE.with_name('frame.elf'))]):
                data = binary.read_bytes()
                item = tarfile.TarInfo(f'bin/{name}.elf')
                item.size = len(data)
                dst.addfile(item, io.BytesIO(data))
        for name in ('limine.conf','limine-uefi-cd.bin'):
            (stage/name).write_bytes((ROOT/('limine/'+name if name.endswith('.bin') else name)).read_bytes())
        smoke.ISO_PATH = OUT/('session.iso' if browser else 'runtime.iso')
        if worker:
            smoke.ISO_PATH = browser.parent/'navigation.iso'
        smoke.BOOT_ISO = True
        subprocess.run(['xorriso','-as','mkisofs','--efi-boot','limine-uefi-cd.bin',
                        '-efi-boot-part','--efi-boot-image','--protective-msdos-label',str(stage),
                        '-o',str(smoke.ISO_PATH)],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)


def layout():
    source = (ROOT/'src/core/task.h').read_text()
    start = source.index('enum class TaskState')
    enum = source[start:source.index('};',start)+2]
    task = 'struct Task {'+source.split('struct Task {',1)[1].split('\n};',1)[0]+'\n};'
    helper, binary = OUT/'layout.cpp', OUT/'layout'
    fds = re.search(r'#define MAX_FDS (\d+)',source)[1]
    helper.write_text('#include <cstdint>\n#include <cstddef>\n#include <cstdio>\n#define MAX_FDS '+
                      fds+'\n'+enum+'\n'+task.replace('pid_t','uint32_t').replace('file*','void*')+
                      '\nint main(){printf("%zu %zu %zu",offsetof(Task,cr3),offsetof(Task,next),offsetof(Task,executable));}\n')
    subprocess.run(['clang++','-std=c++20',str(helper),'-o',str(binary)],check=True)
    return map(int,subprocess.check_output([str(binary)]).split())


def udp_reply(capture, port):
    # Restricted slirp can drop outbound UDP after the virtual NIC. Check
    # the actual Ethernet frame emitted by the guest, including both ports.
    data = capture.read_bytes()
    assert data[:4] == b'\xd4\xc3\xb2\xa1'
    pos = 24
    while pos + 16 <= len(data):
        size = struct.unpack_from('<I', data, pos + 8)[0]
        pos += 16
        frame = data[pos:pos+size]
        pos += size
        if len(frame) < 46 or frame[12:15] != b'\x08\x00\x45' or frame[23] != 17:
            continue
        if (struct.unpack_from('!HHH',frame,34) == (24568,port,12)
                and frame[42:46] == b'pong'):
            return True
    return False


def main():
    OUT.mkdir(parents=True,exist_ok=True)
    make_iso()
    kernel = symbols(ROOT/'wyzar')
    address = symbols(PROBE)['browser_probe_result']
    cr3_at,next_at,exec_at = layout()
    capture = OUT / "runtime.pcap"
    q = smoke.Qemu(storage=False,resolution=(1280,800),monitor_port=45461,
                   extra_args=('-cpu','max','-smp','4','-snapshot',
                               '-netdev','user,id=net,restrict=on,hostfwd=udp:127.0.0.1:45462-:24568,'
                               'hostfwd=tcp:127.0.0.1:45463-:24569','-device','rtl8139,netdev=net',
                               '-object',f'filter-dump,id=gio,netdev=net,file={capture}'))
    q.sock.settimeout(20)
    def memory(addr,size):
        path = OUT/'runtime.bin'
        assert not q.monitor(f'memsave 0x{addr:x} {size} "{path}"')
        return path.read_bytes()
    def number(addr,size=8):
        return int.from_bytes(memory(addr,size),'little')
    try:
        for _ in range(120):
            time.sleep(.5)
            try:
                log = q.capture('browser/runtime')
            except AssertionError:
                continue
            if '[wm] Shell task started inside WM frame.' in log:
                break
        else:
            raise AssertionError('Shell did not start')
        wait_shell(number,kernel)
        q.type('run /bin/port.elf\n',pause=.4)
        task = wait_task(number,memory,kernel,next_at,exec_at,'/bin/port.elf')
        table = number(task+cr3_at)&~4095
        base = 0xffff800000000000
        for shift in (39,30,21,12):
            entry = number(base+table+((address>>shift)&511)*8)
            assert entry&1
            table = entry&0x000ffffffffff000
        exchanged = False
        last=0
        for _ in range(180):
            result = number(base+table+(address&4095),4)
            if result == 0x80030000 and not exchanged:
                with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp:
                    udp.connect(('127.0.0.1',45462))
                    port = udp.getsockname()[1]
                    udp.send(b'ping')
                    try:
                        with socket.create_connection(('127.0.0.1',45463),timeout=6) as tcp:
                            tcp.sendall(b'send')
                            assert tcp.recv(4, socket.MSG_WAITALL) == b'done'
                    except (TimeoutError, ConnectionError) as exc:
                        code = number(base+table+(address&4095),4)
                        raise AssertionError(f'Socket exchange failed, guest result {code:#x}') from exc
                exchanged = True
                continue
            if result == 0x80030000:
                time.sleep(.1)
                continue
            if result&0x80000000:
                # Every probe operation normally takes less than a second.
                # Keep a breadcrumb if a source or worker never wakes up.
                if result!=last:
                    since=time.monotonic()
                last=result
                if time.monotonic()-since>10:
                    unit = ['glib_probe', 'foundation', 'probe'][(result >> 16) & 255]
                    raise AssertionError(f'Stalled near tests/browser_{unit}.c line {result&65535}')
            elif result:
                break
            time.sleep(.1)
        if result>=3000:
            raise AssertionError(f'Probe failed on tests/browser_webkit.cpp line {result-3000}')
        if result>=2000:
            raise AssertionError(f'Probe failed on tests/browser_foundation.c line {result-2000}')
        if result>=1000:
            raise AssertionError(f'Probe failed on tests/browser_glib_probe.c line {result-1000}')
        assert result==1, f'Probe failed on tests/browser_probe.c line {result} (0 means timeout)'
        assert exchanged, 'Missing GSocket TCP and UDP exchanges'
        assert udp_reply(capture,port), 'Missing scatter/gather UDP response on guest NIC'
        print('PASS: GSocket source, scatter/gather UDP frame and TCP listener echo')
        print('PASS: mappings, workers, C++ lifetime and alignment, WebCore HTML, WTF URL, WebKit cache policy, CSS keywords, JSC lexer and Yarr, sockets, gzip, PNG/JPEG/WebP, SQLite, GLib, HarfBuzz, FreeType, GObject, GSocket, SoupSession, ICU, IPC, libwpe and remote rasterization')
    finally:
        try:
            q.capture('browser/runtime-end')
        finally:
            q.close()


if __name__=='__main__':
    main()
