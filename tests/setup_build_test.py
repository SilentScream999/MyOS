"""Exercise setup integrity, recovery and Make configuration without network/sudo."""
import argparse
import hashlib
import io
import os
from pathlib import Path
import sys
import tarfile
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import setup_build as setup


class SetupTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)

    def test_verified_download_reused_and_bad_replacement_preserved(self):
        path = self.root / 'archive'
        path.write_bytes(b'cached')
        expected = hashlib.sha256(b'cached').hexdigest()
        with patch.object(setup, 'run') as run:
            setup.download('https://example.invalid/archive', expected, path)
            run.assert_not_called()
        def bad_download(command):
            Path(command[command.index('--output') + 1]).write_bytes(b'wrong')
        with patch.object(setup, 'run', side_effect=bad_download):
            with self.assertRaisesRegex(ValueError, 'Checksum mismatch'):
                setup.download('https://example.invalid/archive', '0' * 64, path)
        self.assertEqual(path.read_bytes(), b'cached')
        self.assertEqual(list(self.root.iterdir()), [path])

    def archive(self, name, link=None, hard=False):
        path = self.root / 'input.tar'
        with tarfile.open(path, 'w') as stream:
            member = tarfile.TarInfo(name)
            if link:
                member.type = tarfile.LNKTYPE if hard else tarfile.SYMTYPE
                member.linkname = link
                stream.addfile(member)
            else:
                member.size = 4
                stream.addfile(member, io.BytesIO(b'data'))
        return path, setup.digest(path)

    def test_extract_is_atomic_and_resumable(self):
        path, checksum = self.archive('wpewebkit-2.54.5/Source/example')
        dest = self.root / 'release'
        setup.extract_release(path, dest, checksum)
        self.assertEqual((dest / 'Source/example').read_bytes(), b'data')
        before = (dest / 'Source/example').stat().st_mtime_ns
        setup.extract_release(path, dest, checksum)
        self.assertEqual((dest / 'Source/example').stat().st_mtime_ns, before)
        with self.assertRaisesRegex(ValueError, 'Checksum mismatch'):
            setup.extract_release(path, self.root / 'other', '0' * 64)
        self.assertFalse((self.root / 'other').exists())

    def test_archive_cannot_escape_destination(self):
        for name, link, hard in (
            ('wpewebkit-2.54.5/../../escape', None, False),
            ('/absolute', None, False),
            ('wpewebkit-2.54.5/link', '../../escape', False),
            ('wpewebkit-2.54.5/link', '/absolute', False),
            ('wpewebkit-2.54.5/link', '../escape', True),
        ):
            with self.subTest(name=name, link=link):
                path, checksum = self.archive(name, link, hard)
                dest = self.root / 'release'
                with self.assertRaisesRegex(ValueError, 'Unsafe archive'):
                    setup.extract_release(path, dest, checksum)
                self.assertFalse(dest.exists())

    def test_existing_source_tree_is_never_overwritten(self):
        path, checksum = self.archive('wpewebkit-2.54.5/Source/example')
        dest = self.root / 'release'
        dest.mkdir()
        (dest / 'work').write_text('keep')
        with self.assertRaisesRegex(ValueError, 'Refusing to overwrite'):
            setup.extract_release(path, dest, checksum)
        self.assertEqual((dest / 'work').read_text(), 'keep')

    def test_valid_relative_symlink_is_preserved(self):
        path, checksum = self.archive('wpewebkit-2.54.5/Source/deep/link', '../../other')
        dest = self.root / 'release'
        setup.extract_release(path, dest, checksum)
        self.assertEqual(os.readlink(dest / 'Source/deep/link'), '../../other')

    def test_chained_symlink_cannot_escape_release_root(self):
        path = self.root / 'input.tar'
        with tarfile.open(path, 'w') as stream:
            for name, link in (
                ('wpewebkit-2.54.5/Source/deep/parent', '../../'),
                ('wpewebkit-2.54.5/Source/deep/parent/link', '../outside'),
            ):
                member = tarfile.TarInfo(name)
                member.type = tarfile.SYMTYPE
                member.linkname = link
                stream.addfile(member)
        with self.assertRaisesRegex(ValueError, 'Unsafe archive link'):
            setup.extract_release(path, self.root / 'release', setup.digest(path))
        self.assertFalse((self.root / 'release').exists())

    def test_local_configuration_survives_and_effective_make_values_are_used(self):
        (self.root / 'Makefile').write_text('-include config.local.mk\n')
        cache = self.root / 'cache'
        self.assertTrue(setup.write_config(self.root, cache, 2))
        path = self.root / 'config.local.mk'
        path.write_text(path.read_text() + '\nexport JSC_BUILD := custom-jsc\nexport RUBY := ruby3.0\n')
        before = path.read_bytes()
        self.assertFalse(setup.write_config(self.root, self.root / 'other-cache', 4))
        self.assertEqual(path.read_bytes(), before)
        settings = setup.read_settings(self.root)
        self.assertEqual(settings['JSC_BUILD'], str(self.root / 'custom-jsc'))
        self.assertEqual(settings['WK_SDK'], str(cache / 'sdk/usr'))
        self.assertEqual(settings['WK_JOBS'], '2')
        self.assertEqual(settings['RUBY'], 'ruby3.0')

    def test_separate_checkouts_get_separate_object_caches(self):
        base = self.root / 'cache'
        self.assertNotEqual(setup.cache_directory(self.root / 'a', base),
                            setup.cache_directory(self.root / 'b', base))
        for name in ('space here', 'dollar$here', 'semicolon;here'):
            with self.subTest(name=name), self.assertRaises(ValueError):
                setup.checked_path(self.root / name)

    def test_check_mode_does_not_install_download_or_build(self):
        path = self.root / 'config.local.mk'
        path.write_text('# keep\n')
        args = argparse.Namespace(check=True, install_host_deps=True)
        with patch.object(setup, 'ensure_host') as host, \
                patch.object(setup, 'read_settings', return_value={}), \
                patch.object(setup, 'check_ready'), patch.object(setup, 'run') as run, \
                patch.object(setup, 'download') as download:
            setup.prepare(self.root, args)
        host.assert_called_once_with(False)
        run.assert_not_called()
        download.assert_not_called()
        self.assertEqual(path.read_text(), '# keep\n')

    def test_old_python_filter_requires_updates_without_install_permission(self):
        with patch.object(setup, 'tarfile', SimpleNamespace()), \
                patch.object(setup, 'missing_packages', return_value=[]), \
                patch.object(Path, 'read_text', return_value='ID=ubuntu\nVERSION_ID="22.04"\n'), \
                patch.object(setup.platform, 'machine', return_value='x86_64'), \
                patch.object(setup, 'run') as run:
            with self.assertRaisesRegex(ValueError, 'python3.10 libpython3.10-stdlib'):
                setup.ensure_host(False)
        run.assert_not_called()

    def test_old_python_filter_is_upgraded_and_reloaded_during_setup(self):
        module = SimpleNamespace()
        def reload_filter(value):
            self.assertIs(value, module)
            value.data_filter = lambda member, destination: member
        with patch.object(setup, 'tarfile', module), \
                patch.object(setup, 'missing_packages', return_value=[]), \
                patch.object(Path, 'read_text', return_value='ID=ubuntu\nVERSION_ID="22.04"\n'), \
                patch.object(setup.platform, 'machine', return_value='x86_64'), \
                patch.object(setup.os, 'geteuid', return_value=1000), \
                patch.object(setup.shutil, 'which', return_value='/usr/bin/tool'), \
                patch.object(setup.importlib, 'reload', side_effect=reload_filter), \
                patch.object(setup, 'run') as run:
            setup.ensure_host(True)
        commands = [call.args[0] for call in run.call_args_list]
        self.assertEqual(commands[0], ['sudo', 'apt-get', 'update'])
        self.assertEqual(commands[1][-2:], ['python3.10', 'libpython3.10-stdlib'])

    def test_bootstrap_generates_config_and_orders_engine_stages(self):
        (self.root / 'Makefile').write_text('-include config.local.mk\n')
        args = argparse.Namespace(check=False, install_host_deps=False,
                                  jobs=2, cache_dir=self.root / 'cache')
        with patch.object(setup, 'ensure_host'), patch.object(setup, 'sdk_ready', return_value=True), \
                patch.object(setup, 'download') as download, \
                patch.object(setup, 'extract_release'), patch.object(setup, 'check_ready'), \
                patch.object(setup, 'run') as run:
            setup.prepare(self.root, args)
        self.assertEqual(download.call_count, len(setup.SOURCES))
        commands = [list(map(str, call.args[0])) for call in run.call_args_list]
        self.assertEqual(commands[0][:3], ['git', 'submodule', 'update'])
        self.assertEqual(commands[-2][2], 'webkit-jsc-source')
        self.assertEqual(commands[-1][2], 'webcore-page-worker')
        self.assertTrue(all('WK_JOBS=2' in command for command in commands[-2:]))
        self.assertTrue((self.root / 'config.local.mk').is_file())

    def test_legacy_empty_source_setting_gets_an_effective_default(self):
        (self.root / 'Makefile').write_text('-include config.local.mk\n')
        base = self.root / 'cache'
        cache = setup.cache_directory(self.root, base)
        setup.write_config(self.root, cache, 2)
        with (self.root / 'config.local.mk').open('a') as stream:
            stream.write('\nexport WK_SOURCE :=\n')
        args = argparse.Namespace(check=False, install_host_deps=False, jobs=2, cache_dir=base)
        with patch.object(setup, 'ensure_host'), patch.object(setup, 'sdk_ready', return_value=True), \
                patch.object(setup, 'download'), patch.object(setup, 'extract_release'), \
                patch.object(setup, 'check_ready'), patch.object(setup, 'run'):
            setup.prepare(self.root, args)
        self.assertEqual(setup.read_settings(self.root)['WK_SOURCE'], str(cache / 'source/Source'))


if __name__ == '__main__':
    unittest.main()
