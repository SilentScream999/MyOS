"""Exercise setup integrity, recovery and Make configuration without network/sudo."""
import argparse
import hashlib
import io
import os
from pathlib import Path
import sys
import tarfile
import tempfile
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


if __name__ == '__main__':
    unittest.main()
