#!/usr/bin/env python3
"""Verify required apps in initrd/ext4, then launch new apps from disk in QEMU.
Run after make iso. QEMU uses a private COW overlay; the backing USB image is
hash-checked before/after and never opened for writes by this test.
"""
import argparse,hashlib,shutil,struct,subprocess,sys,tarfile,tempfile,time
from pathlib import Path
import qemu_storage_smoke as smoke
from qemu_audio_test import boot
from run_explorer_tests import save_png
ROOT=smoke.ROOT
sys.path.insert(0,str(ROOT/'tools'))
from ext4_volume import bundled_packages, helper_packages

def digest(path):
    result=hashlib.sha256()
    with path.open('rb') as stream:
        for chunk in iter(lambda:stream.read(1024*1024),b''):result.update(chunk)
    return result.hexdigest()

def main():
    parser=argparse.ArgumentParser();parser.add_argument('--image',type=Path,default=ROOT/'wyzar-usb.img');args=parser.parse_args()
    image=args.image.resolve();smoke.OUT.mkdir(exist_ok=True)
    before=digest(image)
    with tempfile.TemporaryDirectory(prefix='bundled-app-check-',dir=smoke.OUT) as temporary:
        work=Path(temporary);partition=work/'root.img'
        with image.open('rb') as source,partition.open('wb') as destination:
            mbr=source.read(512);start,sectors=struct.unpack_from('<II',mbr,470);source.seek(start*512)
            remaining=sectors*512
            while remaining:
                chunk=source.read(min(1024*1024,remaining));assert chunk,'Short root partition';destination.write(chunk);remaining-=len(chunk)
        with tarfile.open(ROOT/'initrd.tar') as archive:
            names={member.name.removeprefix('./'):member for member in archive.getmembers()}
            for package in bundled_packages():
                expected=(ROOT/'build/packages'/package).read_bytes()
                for target in ('bin/'+package,'share/samples/'+package):
                    assert target in names,('initrd missing',target)
                    assert archive.extractfile(names[target]).read()==expected,('initrd mismatch',target)
                    actual=subprocess.check_output(['debugfs','-R','cat /'+target,str(partition)],stderr=subprocess.DEVNULL)
                    assert actual==expected,('persistent root missing/stale',target)
        with tarfile.open(ROOT/'initrd.tar') as archive:
            names={member.name.removeprefix('./'):member for member in archive.getmembers()}
            target='share/system/webcore-page.elf'
            expected=(ROOT/'build/browser/webcore-page.elf').read_bytes()
            assert archive.extractfile(names[target]).read()==expected
            actual=subprocess.check_output(['debugfs','-R','cat /'+target,str(partition)],stderr=subprocess.DEVNULL)
            assert actual==expected,'persistent WebKit worker missing or stale'
            for package in helper_packages():
                target='share/system/'+package;expected=(ROOT/'build/packages'/package).read_bytes()
                assert archive.extractfile(names[target]).read()==expected
                actual=subprocess.check_output(['debugfs','-R','cat /'+target,str(partition)],stderr=subprocess.DEVNULL)
                assert actual==expected,('persistent helper missing',target)
        print('PASS: every required package matches in initrd and persistent /bin + samples',flush=True)
        overlay=work/'runtime.qcow2'
        subprocess.run(['qemu-img','create','-q','-f','qcow2','-F','raw','-b',str(image),str(overlay)],check=True)
        symbols=subprocess.check_output(['nm','-n','-C','wyzar'],cwd=ROOT,text=True).splitlines()
        def address(name):return next(int(line.split()[0],16) for line in symbols if line.split()[-1]==name)
        smoke.BOOT_ISO=True
        q=smoke.Qemu(storage=False,resolution=(1280,800),input_devices=False,extra_args=(
            '-drive',f'if=none,id=testroot,format=qcow2,file={overlay}',
            '-device','usb-storage,drive=testroot,bootindex=2','-device','usb-mouse'))
        def memory(addr,size):
            path=work/'state.bin';q.command('stop')
            try:
                assert not q.monitor(f'memsave 0x{addr:x} {size} "{path}"');return path.read_bytes()
            finally:q.command('cont')
        def scalar(name):return int.from_bytes(memory(address(name),4),'little')
        def windows():
            path=work/'windows.bin';q.command('stop')
            def read(addr,size):
                result=q.monitor(f'memsave 0x{addr:x} {size} "{path}"');assert not result,(hex(addr),result)
                return path.read_bytes()
            try:
                result={};count=int.from_bytes(read(address('g_window_count'),4),'little')
                for (p,) in struct.iter_unpack('<Q',read(address('g_window_list'),count*8)):
                    if not p:continue
                    data=read(p,384);result[data[4:68].split(b'\0')[0].decode(errors='replace')]=struct.unpack_from('<iiii',data,324)
                return result
            finally:q.command('cont')
        def wait(check,message):
            end=time.monotonic()+30
            while time.monotonic()<end:
                if check():return
                time.sleep(.15)
            raise AssertionError(message+'\n'+q.capture('bundled-app-failure')[-3000:])
        def click(x,y):
            for _ in range(80):
                dx=x-scalar('g_mouse_x');dy=y-scalar('g_mouse_y')
                if abs(dx)<=1 and abs(dy)<=1:break
                q.monitor(f'mouse_move {max(-80,min(80,dx))} {max(-80,min(80,dy))}');time.sleep(.02)
            else:raise AssertionError('Pointer did not reach target')
            q.monitor('mouse_button 1');time.sleep(.08);q.monitor('mouse_button 0');time.sleep(.3)
        try:
            boot(q,'bundled-app-persistent-boot')
            log=q.capture('bundled-app-root-check')
            assert '[storage] WYZARDATA mounted as root' in log,'Test booted recovery instead of persistent root'
            for package,title in [('archive_manager.wiz','Archive Manager'),('file_search.wiz','File Search')]:
                q.type('run /bin/'+package+'\n',pause=.4)
                wait(lambda:title in windows(),title+' failed to launch from persistent /bin')
                label=package.removesuffix('.wiz')+'-persistent'
                q.command('screendump',{'filename':str(smoke.OUT/(label+'.ppm'))})
                save_png(smoke.OUT/(label+'.ppm'),smoke.OUT/(label+'.png'))
                x,y,w,h=windows()[title];height=scalar('g_title_h');pad=max(2,height//10);button=height+8
                click(x+w-pad-button//2,y-height//2)
                wait(lambda:title not in windows(),title+' did not close')
                print('PASS: '+title+' launches from the ext4 root',flush=True)
        finally:q.close()
    assert digest(image)==before,'Backing USB image changed during the test'
    print('PASS: persistent app launch and unchanged backing image')
if __name__=='__main__':main()
