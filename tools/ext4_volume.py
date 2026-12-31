"""Build/update a private ext4 partition file. Requires Linux e2fsprogs and cc.

Never opens a physical device. The caller owns locking and atomic publication.
"""
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

EXT4_SECTORS = 524288  # 256 MiB, independently expandable in future layouts.
MIN_SECTORS = 131072
START = 2048
BOOT_SECTORS = 256 * 2048
MAX_SECTORS = ((1 << 32) - 1 - START - BOOT_SECTORS) & ~7
FEATURES = 'none,has_journal,extent,filetype,dir_index,sparse_super,large_file,extra_isize'
ROOT = Path(__file__).resolve().parent.parent


def _package_catalog(filename):
    names = (ROOT / 'assets/apps' / filename).read_text(encoding='utf-8').split()
    if not names or len(set(names)) != len(names) or any(
            not name.isascii() or not name.isidentifier() for name in names):
        raise ValueError('Invalid bundled application catalog')
    return tuple(name + '.wiz' for name in names)


def bundled_packages():
    """Use the same required application catalog as Makefile's initrd build."""
    return _package_catalog('bundled.txt')


def helper_packages():
    """Internal GUI helpers live outside /bin and Start discovery."""
    return _package_catalog('helpers.txt')



def run(*args):
    result = subprocess.run([str(a) for a in args], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise RuntimeError(f'{args[0]} failed ({result.returncode}): {result.stderr.decode(errors="replace").strip()}')


def check(data):
    check_header(data[1024:2048], len(data))


def check_file(path):
    with Path(path).open('rb') as source:
        source.seek(1024)
        check_header(source.read(1024), Path(path).stat().st_size)


def check_header(sb, length):
    if length % 4096 or not MIN_SECTORS * 512 <= length <= MAX_SECTORS * 512 or len(sb) != 1024:
        raise ValueError('Unsupported ext4 partition size')
    if sb[56:58] != b'\x53\xef' or sb[120:136] != b'WYZARDATA'.ljust(16, b'\0'):
        raise ValueError('Unrecognized ext4 system volume')
    compat, incompat, ro = struct.unpack_from('<III', sb, 92)
    if (not compat & 4 or compat & ~0x2c or incompat & ~0x46 or ro & ~0x43 or
            struct.unpack_from('<I', sb, 24)[0] != 2 or
            struct.unpack_from('<I', sb, 4)[0] > length // 4096 or
            struct.unpack_from('<I', sb, 228)[0] or struct.unpack_from('<I', sb, 232)[0]):
        raise ValueError('Unsupported ext4 feature profile')


def install_ext4(data, root):
    """Byte-buffer compatibility wrapper for small test fixtures."""
    with tempfile.TemporaryDirectory(prefix='wyzar-ext4-buffer-') as temporary:
        volume = Path(temporary) / 'volume.img'
        if data is not None:
            volume.write_bytes(data)
        install_ext4_file(volume, root, create=data is None)
        return volume.read_bytes()


def install_ext4_file(volume, root, create=False, sectors=EXT4_SECTORS, gb203=None):
    """Edit only a caller-owned private partition file; never the live image."""
    volume = Path(volume)
    for tool in ('mke2fs', 'e2fsck', 'make'):
        if not shutil.which(tool):
            raise RuntimeError('ext4 image creation requires WSL/Linux with e2fsprogs and make')
    if not create:
        check_file(volume)
    elif sectors % 8 or not MIN_SECTORS <= sectors <= MAX_SECTORS:
        raise ValueError('Unsupported ext4 partition size')
    # Dependency tracking rebuilds the helper when its source/library changes.
    subprocess.run(['make', '-s', '.storage-test/ext4-image-tool'], cwd=ROOT, check=True)
    with tempfile.TemporaryDirectory(prefix='wyzar-ext4-') as temporary:
        work = Path(temporary)
        if create:
            with volume.open('wb') as f:
                f.truncate(sectors * 512)
            run('mke2fs', '-q', '-t', 'ext4', '-F', '-b', '4096', '-I', '256', '-m', '0',
                '-L', 'WYZARDATA', '-O', FEATURES,
                '-E', 'lazy_itable_init=0,lazy_journal_init=0',
                volume)
        # Replay/check only our private copy. Never repair the original image.
        result = subprocess.run(['e2fsck', '-p', str(volume)], capture_output=True)
        if result.returncode not in (0, 1):
            details = (result.stdout + result.stderr).decode(errors='replace').strip()
            raise ValueError(f'ext4 check/recovery failed (e2fsck exit {result.returncode}): {details}\n'
                             'The original USB image has not been changed. Close QEMU, then run '
                             'python3 tools/repair_usb_image.py <your USB image> to create a separate '
                             'recovered image. Inspect the repair report before using that image; '
                             'repair can remove invalid entries or reconnect files in /lost+found.')
        lines = []
        for directory in ('bin', 'apps', 'etc', 'home', 'share', 'share/fonts', 'share/icons', 'share/samples', 'share/system', 'home/Applications', 'tmp', 'run', 'dev', 'mnt'):
            lines.append('mkdir /' + directory)
        # Wi-Fi controls now live in Settings. Retire only the two reserved
        # installation paths; never enumerate or remove user applications.
        lines.extend(('retire /bin/wifi_check.wiz', 'retire /share/samples/wifi_check.wiz'))

        def put(target, content, default=False):
            source = work / ('asset-' + str(len(lines)))
            if isinstance(content, Path):
                shutil.copyfile(content, source)
            else:
                source.write_bytes(content)
            lines.append(f'{"seed" if default else "put"} /{target} {source}')

        if gb203:
            lines.append('mkdir /share/gb203')
            for name, data in gb203.items():
                put('share/gb203/' + name, data)
        for program in ('init.elf', 'counter.elf', 'win_test.elf', 'gpu_test.elf'):
            put('bin/' + program, (root / 'build' / program).read_bytes())
        if (root / 'build/console.elf').exists():
            put('share/system/console.elf', (root / 'build/console.elf').read_bytes())
        if 'browser.wiz' in bundled_packages():
            lines.extend(('retire /share/system/webcontent.wiz', 'retire /share/system/webpaint.wiz'))
            put('share/system/webcore-page.elf', root / 'build/browser/webcore-page.elf')
        put('share/system/mp3_player.elf', (root / 'build/mp3_player.elf').read_bytes())
        put('share/system/fn_diag.elf', (root / 'build/fn_diag.elf').read_bytes())
        put('share/system/fn_special_diag.elf', (root / 'build/fn_special_diag.elf').read_bytes())
        put('share/system/power_diag.elf', (root / 'build/power_diag.elf').read_bytes())
        # Required apps must exist. Silently skipping an unbuilt app creates
        # a successful-looking image whose /bin differs from recovery/initrd.
        required = bundled_packages()
        for package in ('counter.wiz', 'win_test.wiz', 'bundle_demo.wiz') + required:
            source = root / 'build' / 'packages' / package
            if package in required or source.exists():
                content = source.read_bytes()
                put('share/samples/' + package, content)
                if package in required:
                    put('bin/' + package, content)
        for package in helper_packages():
            put('share/system/' + package, (root / 'build/packages' / package).read_bytes())
        put('etc/root.cfg', b'WYZARROOT1\n')
        put('etc/desktop.cfg', b'/share/wall.raw\n', True)
        put('etc/font.cfg', b'/share/fonts/selawk.ttf\n', True)
        put('etc/icons.cfg', b'hicolor\n', True)
        put('bootlog.txt', b'', True)
        put('run/boot.log', b'', True)
        for target, source, default in (
            ('share/wall.raw', 'wallpaper.raw', True),
            ('share/fonts/selawik.txt', 'assets/fonts/selawik/LICENSE.txt', False),
            ('share/fonts/selawk.ttf', 'assets/fonts/selawik/selawk.ttf', False),
        ):
            if (root / source).exists():
                put(target, (root / source).read_bytes(), default)
        # Ship the dependency license alongside installed OS files.
        put('share/about-notices.txt', (ROOT / 'assets/about-notices.txt').read_bytes())
        put('share/fonts/DejaVu.txt', (ROOT / 'assets/fonts/webcore/DejaVu-LICENSE').read_bytes())
        put('share/lwext4-license.txt', (ROOT / 'third_party/lwext4/LICENSE').read_bytes())
        put('share/stb-image-license.txt', (ROOT / 'third_party/stb/LICENSE').read_bytes())
        put('share/miniz-license.txt', (ROOT / 'third_party/miniz/LICENSE').read_bytes())
        put('share/minimp3-license.txt', (ROOT / 'third_party/minimp3/LICENSE').read_bytes())
        put('share/doomgeneric-license.txt', (ROOT / 'third_party/doomgeneric/LICENSE').read_bytes())
        put('share/opal-license.txt', (ROOT / 'third_party/opal/LICENSE.txt').read_bytes())
        put('share/uacpi-license.txt', (ROOT / 'third_party/uacpi/LICENSE').read_bytes())
        put('share/iwl8265-firmware-license.txt', (ROOT / 'third_party/iwl8265/LICENCE.iwlwifi_firmware').read_bytes())
        put('share/iwl8265-driver-notices.txt', (ROOT / 'third_party/iwl8265/DRIVER-NOTICES.txt').read_bytes())
        put('share/iwl8265-firmware-provenance.json', (ROOT / 'third_party/iwl8265/UPSTREAM.json').read_bytes())
        put('share/tinysoundfont-license.txt', (ROOT / 'third_party/tinysoundfont/LICENSE').read_bytes())
        # The initrd build stages the selected optional IWAD and its license.
        # Install the same data into the persistent root used by normal boots;
        # an ISO-only copy is hidden once that root is mounted.
        doom_data = root / 'initrd_root/share/doom'
        if doom_data.is_dir():
            lines.append('mkdir /share/doom')
            for asset in sorted(doom_data.iterdir()):
                if asset.is_file() and (asset.suffix.lower() in ('.wad', '.sf2') or asset.name in ('IWAD-LICENSE.txt', 'TimGM6mb-COPYRIGHT.txt', 'TimGM6mb-COPYING.txt')):
                    put('share/doom/' + asset.name, asset.read_bytes())
        # Seed replaceable default artwork without overwriting installed themes.
        for asset in sorted((ROOT / 'assets/icons/hicolor').rglob('*.png')):
            relative = asset.relative_to(ROOT / 'assets/icons').as_posix()
            parent = 'share/icons/' + relative.rpartition('/')[0]
            parts = parent.split('/')
            for index in range(3, len(parts)+1):
                lines.append('mkdir /' + '/'.join(parts[:index]))
            put('share/icons/' + relative, asset.read_bytes(), True)
        manifest = work / 'manifest'
        manifest.write_text('\n'.join(lines) + '\n')
        run(ROOT / '.storage-test/ext4-image-tool', volume, manifest)
        run('e2fsck', '-fn', volume)
        check_file(volume)
