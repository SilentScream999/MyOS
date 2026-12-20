"""ext4 creation, update preservation and failed-update atomicity (WSL/Linux)."""
from pathlib import Path
import hashlib
import re
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from make_usb_image import (Fat16Image, START, BOOT_SECTORS,
                            write_image, validate_existing)
from ext4_volume import install_ext4, check, bundled_packages, helper_packages
from types import SimpleNamespace


def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b''):
            h.update(chunk)
    return h.digest()


def main():
    with tempfile.TemporaryDirectory(prefix='wyzar-ext4-test-') as directory:
        work = Path(directory)
        root = work / 'source'; (root / 'build').mkdir(parents=True)
        for name in ('init.elf', 'counter.elf', 'win_test.elf', 'gpu_test.elf', 'mp3_player.elf', 'fn_diag.elf', 'fn_special_diag.elf', 'power_diag.elf'):
            (root / 'build' / name).write_bytes(b'first-' + name.encode())
        (root / 'build/browser').mkdir()
        (root / 'build/browser/webcore-page.elf').write_bytes(b'first worker')
        (root / 'wallpaper.raw').write_bytes(b'original wallpaper')
        packages = root / 'build/packages'
        packages.mkdir(parents=True)
        for name in bundled_packages() + helper_packages():
            (packages / name).write_bytes(b'first-' + name.encode())
        doom_data = root / 'initrd_root/share/doom'
        doom_data.mkdir(parents=True)
        (doom_data / 'freedoom1.wad').write_bytes(b'first optional IWAD')
        (doom_data / 'IWAD-LICENSE.txt').write_bytes(b'IWAD license')

        partition = work / 'partition.img'
        partition.write_bytes(install_ext4(None, root))
        manifest = work / 'manifest'
        lines = []
        for i, (path, content) in enumerate((
            ('/share/system/webcontent.wiz', b'old browser child'),
            ('/share/system/webpaint.wiz', b'old browser painter'),
            ('/home/saved.txt', b'personal document'),
            ('/home/.browser-profile', b'opaque browser profile fixture\x00\xff'),
            ('/bin/user.elf', b'personal application'),
            ('/etc/desktop.cfg', b'/home/custom.raw\n'),
            ('/home/custom.raw', b'personal wallpaper'),
            ('/etc/icons.cfg', b'personal-theme\n'),
            ('/share/icons/hicolor/32x32/apps/terminal.png', b'personal PNG replacement'),
            ('/bin/wifi_check.wiz', b'retired system Wi-Fi trial'),
            ('/share/samples/wifi_check.wiz', b'retired system Wi-Fi sample'),
        )):
            asset = work / f'personal-{i}'
            asset.write_bytes(content)
            lines.append(f'put {path} {asset}')
        manifest.write_text('\n'.join(lines) + '\n')
        subprocess.run([str(ROOT / '.storage-test/ext4-image-tool'), str(partition), str(manifest)], check=True)
        data = partition.read_bytes()
        boot = Fat16Image(BOOT_SECTORS, 'WYZARBOOT', START)
        mbr = bytearray(512); mbr[510:512] = b'\x55\xaa'
        for i, (kind, start, count) in enumerate(((0xef, START, BOOT_SECTORS), (0x83, START + BOOT_SECTORS, len(data) // 512))):
            struct.pack_into('<B3sB3sII', mbr, 446 + i * 16, 0, b'\xfe\xff\xff', kind, b'\xfe\xff\xff', start, count)

        def read(path):
            return subprocess.check_output(['debugfs', '-R', 'cat ' + path, str(partition)], stderr=subprocess.DEVNULL)

        def timestamps(path):
            details=subprocess.check_output(['debugfs','-R','stat '+path,str(partition)],stderr=subprocess.DEVNULL,text=True)
            result=[]
            for field in ('mtime','crtime'):
                match=re.search(r'\b'+field+r':\s+0x([0-9a-f]+):([0-9a-f]+)',details)
                assert match,details
                low,extra=(int(value,16) for value in match.groups())
                result.append((low if low<0x80000000 else low-0x100000000)+(extra&3)*0x100000000)
            return result
        personal_times=timestamps('/home/saved.txt')
        profile_times=timestamps('/home/.browser-profile')
        assert read('/share/system/fn_special_diag.elf') == b'first-fn_special_diag.elf'
        assert read('/share/doom/freedoom1.wad') == b'first optional IWAD'
        assert read('/share/doom/IWAD-LICENSE.txt') == b'IWAD license'
        assert read('/share/doomgeneric-license.txt') == (ROOT / 'third_party/doomgeneric/LICENSE').read_bytes()
        assert all(value>0 for value in personal_times)
        assert all(value>0 for value in timestamps('/bin/explorer.wiz'))
        for name in bundled_packages():
            assert read('/bin/' + name) == b'first-' + name.encode(), name
            assert read('/share/samples/' + name) == b'first-' + name.encode(), name
        for path, content in (('/home/saved.txt', b'personal document'), ('/bin/user.elf', b'personal application'),
                              ('/etc/desktop.cfg', b'/home/custom.raw\n'), ('/home/custom.raw', b'personal wallpaper')):
            assert read(path) == content, path
        (root / 'build/init.elf').write_bytes(b'new shell')
        # Simulate newly introduced apps missing from an existing installation.
        remove_new = work / 'remove-new-apps'
        remove_new.write_text('rm /bin/archive_manager.wiz\nrm /bin/file_search.wiz\nrm /share/system/fn_special_diag.elf\n')
        subprocess.run(['debugfs', '-w', '-f', str(remove_new), str(partition)], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        data = partition.read_bytes()
        (root / 'build/browser/webcore-page.elf').write_bytes(b'updated worker')
        for name in bundled_packages() + helper_packages():
            (packages / name).write_bytes(b'updated-' + name.encode())
        (doom_data / 'freedoom1.wad').write_bytes(b'updated optional IWAD')

        partition.write_bytes(install_ext4(data, root))
        assert read('/share/system/webcore-page.elf') == b'updated worker'
        for retired in ('/bin/wifi_check.wiz', '/share/samples/wifi_check.wiz',
                        '/share/system/webcontent.wiz', '/share/system/webpaint.wiz'):
            status=subprocess.check_output(['debugfs','-R','stat '+retired,str(partition)],stderr=subprocess.STDOUT,text=True)
            assert 'File not found' in status,('retired system app retained',retired)
        assert timestamps('/home/saved.txt')==personal_times
        assert read('/home/.browser-profile')==b'opaque browser profile fixture\x00\xff'
        assert timestamps('/home/.browser-profile')==profile_times
        assert read('/bin/init.elf') == b'new shell'
        assert read('/share/doom/freedoom1.wad') == b'updated optional IWAD'
        assert read('/share/doom/IWAD-LICENSE.txt') == b'IWAD license'
        for name in helper_packages():
            assert read('/share/system/' + name) == b'updated-' + name.encode(), name
        for name in bundled_packages():
            assert read('/bin/' + name) == b'updated-' + name.encode(), name
            assert read('/share/samples/' + name) == b'updated-' + name.encode(), name

        assert read('/share/system/mp3_player.elf') == b'first-mp3_player.elf'
        assert read('/share/system/fn_diag.elf') == b'first-fn_diag.elf'
        assert read('/share/system/fn_special_diag.elf') == b'first-fn_special_diag.elf'
        assert read('/share/system/power_diag.elf') == b'first-power_diag.elf'
        assert read('/share/minimp3-license.txt') == (ROOT / 'third_party/minimp3/LICENSE').read_bytes()
        assert read('/home/saved.txt') == b'personal document'
        assert read('/etc/desktop.cfg') == b'/home/custom.raw\n'
        assert read('/bin/user.elf') == b'personal application'
        assert read('/share/wall.raw') == b'original wallpaper'
        assert read('/etc/icons.cfg') == b'personal-theme\n'
        assert read('/share/icons/hicolor/32x32/apps/terminal.png') == b'personal PNG replacement'
        assert read('/share/icons/hicolor/24x24/apps/application-default.png').startswith(b'\x89PNG')
        invalid = bytearray(partition.read_bytes())
        struct.pack_into('<I', invalid, 1024 + 96, 0x80000000)
        try:
            check(invalid)
            raise AssertionError('Unknown features accepted')
        except ValueError:
            pass
        # Existing image refresh must remain atomic even when a bundled input is missing.
        ext4_disk = work / 'ext4.img'
        image_data = SimpleNamespace(data=partition.read_bytes())
        write_image(ext4_disk, boot, image_data, mbr)
        with ext4_disk.open('rb') as source:
            assert validate_existing(source) == len(data) // 512
        before_missing_package = digest(ext4_disk)
        missing_package = packages / 'archive_manager.wiz'
        content = missing_package.read_bytes();missing_package.unlink()
        try:
            write_image(ext4_disk, boot, None, mbr, update_boot=True, system_root=root)
            raise AssertionError('Missing required bundled package accepted')
        except FileNotFoundError:
            pass
        finally:
            missing_package.write_bytes(content)
        assert digest(ext4_disk) == before_missing_package
        (root / 'build/init.elf').write_bytes(b'latest shell')
        write_image(ext4_disk, boot, None, mbr, update_boot=True, system_root=root)
        with ext4_disk.open('rb') as source:
            source.seek((START + BOOT_SECTORS) * 512)
            partition.write_bytes(source.read())
        assert timestamps('/home/saved.txt')==personal_times
        assert read('/home/.browser-profile')==b'opaque browser profile fixture\x00\xff'
        assert timestamps('/home/.browser-profile')==profile_times
        assert read('/bin/init.elf') == b'latest shell'
        assert read('/home/saved.txt') == b'personal document'
        assert read('/etc/desktop.cfg') == b'/home/custom.raw\n'
        assert read('/bin/user.elf') == b'personal application'
        old_hash = digest(ext4_disk)
        (root / 'build/counter.elf').unlink()
        try:
            write_image(ext4_disk, boot, None, mbr, update_boot=True, system_root=root)
            raise AssertionError('Missing update input accepted')
        except FileNotFoundError:
            pass
        assert digest(ext4_disk) == old_hash
        # A FAT system partition must be rejected without changing the image.
        with ext4_disk.open('r+b') as disk:
            disk.seek(466)
            disk.write(b'\x0e')
        rejected_hash = digest(ext4_disk)
        try:
            write_image(ext4_disk, boot, None, mbr, update_boot=True, system_root=root)
            raise AssertionError('Legacy system partition accepted')
        except ValueError:
            pass
        assert digest(ext4_disk) == rejected_hash
        # Explicit fresh replacement can reset an otherwise rejected layout.
        write_image(ext4_disk, boot, image_data, mbr, fresh=True)
        with ext4_disk.open('rb') as source:
            assert validate_existing(source) == len(data) // 512
    print('ext4 creation, refresh preservation, legacy/feature rejection and atomic publication passed')


if __name__ == '__main__':
    main()
