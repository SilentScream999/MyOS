#!/usr/bin/env python3
"""Exercise real boot files in disposable directories. See docs/BOOT_UPDATE.md for fixtures."""
from pathlib import Path
import hashlib
import shutil
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import usb_boot_update as update

def read_fat_boot(image):
    if not image.is_file():
        raise unittest.SkipTest(f"Historical boot fixture missing: {image.name} (see docs/BOOT_UPDATE.md)")
    with image.open('rb') as f:
        def read(pos,n):f.seek(pos);d=f.read(n);assert len(d)==n;return d
        base=2048*512;b=read(base,512);assert b[43:54]==b'WYZARBOOT  '
        spc=b[13];fatsz=int.from_bytes(b[22:24],'little');roots=int.from_bytes(b[17:19],'little')
        fat=read(base+512,fatsz*512);assert fat==read(base+(1+fatsz)*512,fatsz*512)
        root=base+(1+2*fatsz)*512;root_table=read(root,roots*32)
        def extract(directory,short):
            at=next(i for i in range(0,len(directory),32) if directory[i:i+11]==short)
            c,size=struct.unpack_from('<HI',directory,at+26)
            buf=bytearray();seen=set()
            while 2<=c<65528:
                assert c not in seen;seen.add(c)
                buf.extend(read(root+roots*32+(c-2)*spc*512,spc*512))
                c=struct.unpack_from('<H',fat,c*2)[0]
            return bytes(buf[:size or None])
        boot=extract(root_table,b'BOOT       ');efi=extract(extract(root_table,b'EFI        '),b'BOOT       ')
        return {'boot/wyzar':extract(boot,b'WYZAR      '),'boot/initrd.tar':extract(boot,b'INITRD  TAR'),
                'boot/init.elf':extract(boot,b'INIT    ELF'),'limine.conf':extract(root_table,b'LIMINE~1CON'),
                'EFI/BOOT/LIMINE.EFI':extract(efi,b'LIMINE  EFI'),'EFI/BOOT/BOOTX64.EFI':extract(efi,b'BOOTX64 EFI')}

class UpdateTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.old=read_fat_boot(ROOT/'.storage-test/wyzar-pre-desktop.img')
        update.verify(cls.old)

    def setUp(self):
        self.work=Path(tempfile.mkdtemp(prefix='wyzar-boot-update-test-'))
        self.addCleanup(shutil.rmtree,self.work)
        self.media=self.work/'media';self.bundle=self.work/'bundle';self.backup=self.work/'rollback'
        update.save_set(self.media,self.old)
        (self.media/'personal.txt').write_text('Keep me')
        # Keep kernel-only success and rollback tests on two real builds
        # from the same userland generation, even after bundled apps change.
        if self._testMethodName in ('test_plan_apply_restore','test_interrupted_install_recovery',
                                    'test_previous_desktop_build_can_update','test_previous_start_base_can_update'):
            compatible=read_fat_boot(ROOT/'.storage-test/pre-quill-round.img')
            with patch('secure_boot.boot_files',return_value=compatible):
                update.stage(self.bundle)
        else:
            update.stage(self.bundle)
        self.new=update.verify_bundle(self.bundle)

    def assert_unchanged(self):
        self.assertEqual(update.file_set(self.media),self.old)
        self.assertEqual((self.media/'personal.txt').read_text(),'Keep me')

    def test_plan_apply_restore(self):
        _,_,_,changes=update.plan(self.bundle,self.media,True);self.assertTrue(changes)
        self.assert_unchanged()
        update.apply(self.bundle,self.media,self.backup,True)
        self.assertEqual(update.file_set(self.media),self.new)
        self.assertEqual((self.media/'personal.txt').read_text(),'Keep me')
        update.restore(self.backup,self.media,True);self.assert_unchanged()

    def test_damaged_bundle_is_refused(self):
        p=self.bundle/'limine.conf';p.write_bytes(p.read_bytes()+b'\n')
        with self.assertRaises(ValueError):update.apply(self.bundle,self.media,self.backup,True)
        self.assertFalse(self.backup.exists());self.assert_unchanged()

    def test_interrupted_install_recovery(self):
        original=update.atomic_file; count=0
        def interrupt(path,data):
            nonlocal count
            if self.media in path.parents:
                count+=1
                if count==2:raise OSError('Simulated write interruption')
            return original(path,data)
        with patch.object(update,'atomic_file',side_effect=interrupt):
            with self.assertRaises(OSError):update.apply(self.bundle,self.media,self.backup,True)
        self.assertTrue(self.backup.exists())
        update.restore(self.backup,self.media,True);self.assert_unchanged()

    def test_pre_quill_update_refused(self):
        prior=read_fat_boot(ROOT/'.storage-test/pre-quill-round.img')
        update.verify(prior)
        for name,data in prior.items():update.atomic_file(self.media/name,data)
        # A new EFI build can also change the profile wrapper. Test that
        # rejection first, then isolate the initrd check on disposable media.
        wrapper='EFI/BOOT/BOOTX64.EFI'
        if prior[wrapper]!=self.new[wrapper]:
            with self.assertRaisesRegex(ValueError,'EFI profile wrapper changed'):
                update.apply(self.bundle,self.media,self.backup,True)
            self.assertEqual(update.file_set(self.media),prior)
            self.assertFalse(self.backup.exists())
            prior[wrapper]=self.new[wrapper]
            update.atomic_file(self.media/wrapper,prior[wrapper])
        self.assertNotEqual(prior['boot/initrd.tar'],self.new['boot/initrd.tar'])
        with self.assertRaisesRegex(ValueError,'Userland changed'):
            update.apply(self.bundle,self.media,self.backup,True)
        self.assertEqual(update.file_set(self.media),prior)
        self.assertFalse(self.backup.exists())

    def test_userland_change_refused(self):
        other=read_fat_boot(ROOT/'.storage-test/wyzar-pre-about.img')
        update.verify(other)
        for n,data in other.items():update.atomic_file(self.media/n,data)
        with self.assertRaises(ValueError):update.apply(self.bundle,self.media,self.backup,True)
        self.assertEqual(update.file_set(self.media),other)
        self.assertFalse(self.backup.exists())

    def test_previous_desktop_build_can_update(self):
        prior=read_fat_boot(ROOT/'.storage-test/wyzar-pre-flyout.img')
        update.verify(prior)
        for n,data in prior.items():update.atomic_file(self.media/n,data)
        _,_,_,changes=update.plan(self.bundle,self.media,True)
        self.assertTrue(changes)
        update.apply(self.bundle,self.media,self.backup,True)
        self.assertEqual(update.file_set(self.media),self.new)
        update.restore(self.backup,self.media,True)
        self.assertEqual(update.file_set(self.media),prior)
        self.assertEqual((self.media/'personal.txt').read_text(),'Keep me')

    def test_previous_start_base_can_update(self):
        prior=read_fat_boot(ROOT/'.storage-test/wyzar-pre-start.img')
        update.verify(prior)
        for n,data in prior.items():update.atomic_file(self.media/n,data)
        _,_,_,changes=update.plan(self.bundle,self.media,True)
        self.assertTrue(changes)
        update.apply(self.bundle,self.media,self.backup,True)
        self.assertEqual(update.file_set(self.media),self.new)
        update.restore(self.backup,self.media,True)
        self.assertEqual(update.file_set(self.media),prior)
        self.assertEqual((self.media/'personal.txt').read_text(),'Keep me')

    def test_unknown_target_not_touched(self):
        (self.media/'limine.conf').write_bytes(b'Unsafe')
        with self.assertRaises(ValueError):update.apply(self.bundle,self.media,self.backup,True)
        self.assertEqual((self.media/'limine.conf').read_bytes(),b'Unsafe')
        self.assertFalse(self.backup.exists())

if __name__=='__main__':unittest.main()
