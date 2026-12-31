#!/usr/bin/env python3
"""GUI + real-syscall tests on disposable copies; never open the user's OS disk.

Build the seed with:
  make iso PERSIST_DISK=.storage-test/explorer-hardening-seed.img ROOT_MIB=192
"""
from pathlib import Path
import argparse
import shutil
import struct
import subprocess
import time
import qemu_storage_smoke as smoke
from run_explorer_tests import save_png

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'.storage-test'
OFFSET=(1 + 256) * 1024**2

def run(*args, **kwargs):
    return subprocess.run(*args, cwd=ROOT, check=True, **kwargs)

def provision(bootlog_only=False,replace_only=False,exfat=False):
    image=OUT/'explorer-safety-run.img'
    shutil.copyfile(OUT/'explorer-hardening-seed.img',image)
    obj=OUT/'explorer-safety-probe.o';elf=OUT/'explorer-safety-probe.elf'
    run(['clang++','-std=c++20','-O2','-ffreestanding','-fno-stack-protector','-fno-pic','-fno-pie',
         '-mno-red-zone','-target','x86_64-elf','-fno-builtin','-fno-exceptions','-fno-rtti','-I.',
         '-c','tests/explorer_safety_probe.cpp','-o',str(obj)])
    run(['ld.lld','-nostdlib','-z','max-page-size=0x1000','-Ttext=0x400000','-o',str(elf),str(obj)])
    partition=OUT/'explorer-safety-partition.img'
    with image.open('rb') as src,partition.open('wb') as dst:
        src.seek(OFFSET);shutil.copyfileobj(src,dst)
    manifest=OUT/'explorer-safety-fixtures.txt'
    fixtures=f'put /bin/safety_probe.elf {elf}\n'
    if bootlog_only:
        marker=OUT/'bootlog-copy-test-marker';marker.write_text('1')
        fixtures+=f'put /home/bootlog-copy-test {marker}\n'
    if replace_only:
        marker=OUT/'replace-copy-test-marker';marker.write_text('1')
        fixtures+=f'put /home/replace-copy-test {marker}\n'
    manifest.write_text(fixtures)
    run([str(OUT/'ext4-image-tool'),str(partition),str(manifest)])
    with image.open('r+b') as dst,partition.open('rb') as src:
        dst.seek(OFFSET);shutil.copyfileobj(src,dst)
    removable=OUT/'explorer-safety-fat.img'
    with removable.open('wb') as disk:disk.truncate(64*1024*1024)
    if exfat:
        run(['make','-s','.storage-test/format-fat-fixture'])
        run([str(OUT/'format-fat-fixture'),str(removable),'exfat'])
    else:run(['mkfs.fat','-F','32','-n','SAFETYUSB',str(removable)],stdout=subprocess.DEVNULL)
    layout=OUT/'explorer-safety-layout.cpp';binary=OUT/'explorer-safety-layout'
    layout.write_text('#define private public\n#include "src/core/text_clipboard.h"\n#undef private\n'
                      '#include <cstddef>\n#include <cstdio>\nint main(){printf("%zu %zu %zu",'
                      'offsetof(TextClipboard,entries),offsetof(TextClipboard,order),sizeof(TextClipboard::Entry));}\n')
    run(['clang++','-std=c++20','-I.',str(layout),'-o',str(binary)])
    offsets=tuple(map(int,subprocess.check_output([str(binary)],text=True).split()))
    return image,partition,removable,offsets

class Guest:
    def __init__(self,image,removable,offsets):
        smoke.IMAGE=image
        self.q=smoke.Qemu(resolution=(1280,800),extra_args=[
            '-drive',f'if=none,id=safety-disk,format=raw,file={removable}',
            '-device','usb-storage,drive=safety-disk,id=safetyusb'])
        self.offsets=offsets
        symbols=subprocess.check_output(['nm','-n',str(ROOT/'wyzar')],text=True)
        self.symbols={line.split()[-1]:int(line.split()[0],16) for line in symbols.splitlines() if len(line.split())>=3}
    def address(self,name):
        return next(value for key,value in self.symbols.items() if key.endswith(name))
    def memory(self,address,size):
        path=OUT/'explorer-safety-memory.bin';self.q.command('stop')
        try:
            result=self.q.monitor(f'memsave 0x{address:x} {size} "{path}"');assert not result,result
            return path.read_bytes()
        finally:self.q.command('cont')
    def scalar(self,name,size=4):return int.from_bytes(self.memory(self.address(name),size),'little')
    def clipboard(self):
        base=self.address('g_text_clipboard');entries,order,stride=self.offsets
        slot=int.from_bytes(self.memory(base+order,4),'little')
        assert slot<12,slot
        return self.memory(base+entries+slot*stride,256).split(b'\0')[0].decode(errors='replace')
    def wait_signal(self,prefix,timeout=60):
        deadline=time.monotonic()+timeout
        while time.monotonic()<deadline:
            value=self.clipboard()
            if value.startswith('safety:FAIL'):raise AssertionError(value)
            if value.startswith(prefix):return value
            time.sleep(.2)
        self.capture('timeout');raise AssertionError(f'Guest signal timeout: {prefix}; got {value}')
    def boot(self):
        for _ in range(90):
            time.sleep(1)
            try:log=self.q.capture('explorer-safety-boot')
            except AssertionError:continue
            if '[init] Decoupled terminal boot.' in log:break
        else:raise AssertionError('Boot timeout')
        time.sleep(2)
        mouse=next(m for m in self.q.command('query-mice') if 'USB' in m['name'] or 'HID' in m['name'])
        self.q.monitor(f"mouse_set {mouse['index']}")
    def windows(self):
        count=self.scalar('g_window_count');pointers=self.memory(self.address('g_window_list'),count*8);result={}
        for (pointer,) in struct.iter_unpack('<Q',pointers):
            data=self.memory(pointer,384);title=data[4:68].split(b'\0')[0].decode()
            result[title]=(int.from_bytes(data[:4],'little'),struct.unpack_from('<iiii',data,324))
        return result
    def click(self,x,y):
        for _ in range(80):
            dx=x-self.scalar('g_mouse_x');dy=y-self.scalar('g_mouse_y')
            if abs(dx)<=1 and abs(dy)<=1:break
            self.q.monitor(f'mouse_move {max(-90,min(90,dx))} {max(-90,min(90,dy))}');time.sleep(.02)
        else:raise AssertionError('Mouse did not reach target')
        self.q.monitor('mouse_button 1');time.sleep(.07);self.q.monitor('mouse_button 0');time.sleep(.15)
    def focus(self,title):
        identity,(x,y,w,h)=self.windows()[title]
        if self.scalar('g_focused_win_id')!=identity:
            # A covered title bar receives clicks in the covering window.
            # Raise the requested window through its taskbar button instead.
            index=list(self.windows()).index(title);width=self.scalar('g_wbtn_w');gap=800*4//1080
            self.click(6+self.scalar('g_sb_w')+800*10//1080+index*(width+gap)+width//2,780)
            assert self.scalar('g_focused_win_id')==identity,('Could not focus',title)
    def client(self,x,y):
        self.focus('File Explorer');_,(left,top,w,h)=self.windows()['File Explorer'];self.click(left+x,top+y)
    def key(self,key,pause=.15):
        result=self.q.monitor('sendkey '+key+' 40');assert not result,result;time.sleep(pause)
    def text(self,value):
        codes={' ':'spc','/':'slash','.':'dot','\n':'ret','-':'minus','_':'shift-minus',':':'shift-semicolon'}
        for char in value:self.key('shift-'+char.lower() if 'A'<=char<='Z' else codes.get(char,char),.055)
    def go(self,path):
        self.focus('File Explorer');self.key('ctrl-l');self.text(path+'\n');time.sleep(.25)
    def row(self,index=0,trash=False):self.client(250,(176 if trash else 138)+index*34+16)
    def wait_idle(self,timeout=120):
        deadline=time.monotonic()+timeout;path=OUT/'explorer-safety-idle.ppm'
        while time.monotonic()<deadline:
            _,(left,top,w,h)=self.windows()['File Explorer']
            self.q.command('screendump',{'filename':str(path)})
            _,dimensions,_,pixels=path.read_bytes().split(b'\n',3);width,height=map(int,dimensions.split())
            x=left+(w+520)//2-12;y=top+(h-284)//2+120
            at=(y*width+x)*3
            if pixels[at:at+3]!=bytes((34,33,49)):return
            time.sleep(.4)
        self.capture('operation-timeout');raise AssertionError('Explorer operation did not finish')
    def trash(self):
        self.focus('File Explorer');_,(_,_,w,h)=self.windows()['File Explorer'];self.client(65,h-56);time.sleep(.3)
    def delete(self,permanent=False,wait=True):
        self.key('shift-delete' if permanent else 'delete');self.key('ret',.3)
        if wait:self.wait_idle()
    def restore(self):
        self.trash();self.key('ctrl-a');self.key('ret',.3);self.wait_idle()
    def probe(self):
        self.focus('Terminal');self.text('run /bin/safety_probe.elf\n')
    def explorer(self):
        self.focus('Terminal');self.text('run /bin/explorer.wiz\n');time.sleep(1)
        assert 'File Explorer' in self.windows(),self.windows()
    def capture(self,label):
        path=OUT/f'explorer-safety-{label}.ppm';self.q.command('screendump',{'filename':str(path)});save_png(path,path.with_suffix('.png'))
    def stack_report(self,executable):
        # Derive PCB offsets from this build rather than guessing a layout.
        source=(ROOT/'src/core/task.h').read_text()
        start=source.index('enum class TaskState');enum=source[start:source.index('};',start)+2]
        task='struct Task {'+source.split('struct Task {',1)[1].split('\n};',1)[0]+'\n};'
        task=task.replace('pid_t','uint32_t').replace('file*','void*')
        maxfds=source.split('#define MAX_FDS ',1)[1].splitlines()[0]
        fields=('next','executable','stack_base','stack_size')
        helper=OUT/'replace-stack-layout.cpp';binary=OUT/'replace-stack-layout'
        helper.write_text('#include <cstdint>\n#include <cstddef>\n#include <cstdio>\n#define MAX_FDS '+maxfds+'\n'+enum+'\n'+task+
            '\nint main(){printf("%zu %zu %zu %zu",'+','.join('offsetof(Task,'+field+')' for field in fields)+');}\n')
        run(['clang++',str(helper),'-o',str(binary)])
        offsets=dict(zip(fields,map(int,subprocess.check_output([str(binary)],text=True).split())))
        head=self.scalar('g_task_list',8);current=head
        for _ in range(256):
            name=self.memory(current+offsets['executable'],256).split(b'\0')[0].decode()
            if name==executable:
                base=int.from_bytes(self.memory(current+offsets['stack_base'],8),'little')
                size=int.from_bytes(self.memory(current+offsets['stack_size'],8),'little')
                stack=self.memory(base,size)
                assert int.from_bytes(stack[:8],'little')==0x57595a415253544b,executable+' stack guard corrupted'
                prefix=next((i for i in range(8,size) if stack[i]),size)
                print(f'{executable}: stack guard intact; {prefix-8} zero bytes above guard in {size}-byte stack',flush=True)
                return
            current=int.from_bytes(self.memory(current+offsets['next'],8),'little')
            if current==head:break
        raise AssertionError('Missing task '+executable)
    def close(self):self.q.close()

def main():
    parser=argparse.ArgumentParser();parser.add_argument('--bootlog-only',action='store_true');parser.add_argument('--replace-only',action='store_true');parser.add_argument('--exfat',action='store_true');args=parser.parse_args()
    image,partition,removable,offsets=provision(args.bootlog_only,args.replace_only,args.exfat);guest=Guest(image,removable,offsets)
    try:
        if args.replace_only:
            guest.boot();guest.probe();value=guest.wait_signal('safety:replace-ready:');usb=value.split('safety:replace-ready:',1)[1];guest.explorer()
            guest.go('/home/replace-source');guest.row();guest.key('ctrl-c');guest.go(usb);guest.key('ctrl-v',1)
            guest.capture('replace-conflict');guest.key('r',.5);guest.wait_idle();guest.probe();guest.wait_signal('safety:replace-passed')
            log=guest.q.capture('replace-checked');assert 'Kernel stack overflow' not in log,log[-3000:]
            guest.stack_report('/bin/explorer.wiz')
            guest.capture('replace-passed');print('PASS GUI Replace and 32 staged replacements on '+('exFAT' if args.exfat else 'FAT32')+' with intact kernel stack canaries',flush=True)
            return
        if args.bootlog_only:
            guest.boot();guest.probe();value=guest.wait_signal('safety:bootlog-ready:');row=int(value.rsplit(':',1)[1]);guest.explorer()
            guest.go('/');guest.key('down')
            for _ in range(row):guest.key('down',.07)
            guest.key('ctrl-c');guest.go('/home');guest.key('ctrl-v',.2);guest.wait_idle();guest.capture('bootlog-copy')
            guest.probe();guest.wait_signal('safety:bootlog-passed');print('PASS GUI copy /bootlog.txt to /home/bootlog.txt; captured prefix verified byte-for-byte',flush=True)
            return
        guest.boot();guest.probe();value=guest.wait_signal('safety:ready:');usb=value.split('safety:ready:',1)[1]
        print('Guest file identity, mutation checks, staged publication, mount discovery passed',flush=True)
        guest.explorer()
        guest.go('/home/safety/inbox');guest.row();guest.delete();guest.restore()
        guest.go('/tmp/trash-check');guest.row();guest.delete();guest.restore()
        guest.go('/home/safety/empty');guest.row();guest.delete();guest.trash();guest.client(325,114);guest.key('ret',2)
        print('GUI Trash, Restore, Empty Trash and mounted-/tmp Trash passed',flush=True)
        guest.go('/tmp/safety-move');guest.row();guest.key('ctrl-x');guest.go('/home/safety/moved');guest.key('ctrl-v',.1)
        guest.capture('overall-move');guest.wait_idle()
        guest.go('/home/safety/purge');guest.row();guest.delete(permanent=True)
        guest.go('/run');guest.key('ctrl-a');guest.delete(wait=False);guest.capture('retry-error');guest.key('r');time.sleep(.3);guest.key('s',1)
        guest.go(usb);guest.row(2);guest.delete()
        guest.go(usb);guest.row(1);guest.key('ctrl-c');guest.go('/home/safety/usb-destination');guest.key('ctrl-v',.1)
        guest.q.command('device_del',{'id':'safetyusb'});time.sleep(5);guest.capture('usb-disconnect');guest.key('esc');guest.key('esc')
        nodes=guest.q.command('query-named-block-nodes')
        if not any(node.get('node-name')=='safety-disk' for node in nodes):
            guest.q.command('blockdev-add',{'driver':'raw','node-name':'safety-disk','file':{'driver':'file','filename':str(removable)}})
        guest.q.command('device_add',{'driver':'usb-storage','drive':'safety-disk','id':'safetyusb','bus':'xhci.0'});time.sleep(6)
        guest.restore()
        print('GUI overall move, recursive deletion, Retry/Skip, USB disconnect/reconnect exercised',flush=True)
        guest.go('/home/safety/keep');guest.row();guest.delete();guest.probe();guest.wait_signal('safety:verified')
        guest.capture('before-reboot')
    except Exception:
        guest.q.capture('explorer-safety-failure');guest.capture('failure')
        raise
    finally:guest.close()
    # Abrupt guest exit leaves the journal active; the next boot must recover it
    # and the durable Trash record without a host filesystem repair first.
    guest=Guest(image,removable,offsets)
    try:
        guest.boot();guest.explorer();guest.restore();guest.probe();guest.wait_signal('safety:reboot-passed')
        guest.capture('after-reboot');print('Cold boot recovery and persisted Trash Restore passed',flush=True)
    finally:guest.close()
    with image.open('rb') as src,partition.open('wb') as dst:
        src.seek(OFFSET);shutil.copyfileobj(src,dst)
    checked=subprocess.run(['e2fsck','-p',str(partition)],capture_output=True)
    assert checked.returncode in (0,1),checked.stdout+checked.stderr
    run(['e2fsck','-fn',str(partition)],capture_output=True)
    report=subprocess.check_output(['debugfs','-R','cat /home/safety/report',str(partition)],stderr=subprocess.DEVNULL)
    assert report.startswith(b'PASS '),report
    print(report.decode().strip(),flush=True)

if __name__=='__main__':main()
