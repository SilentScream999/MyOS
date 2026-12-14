#!/usr/bin/env python3
"""Real PS/2 page shortcuts and guest-verified cross-page clipboard contents."""
from pathlib import Path
import io,shutil,struct,subprocess,tarfile,time
import qemu_storage_smoke as smoke
from qemu_audio_test import boot
from run_explorer_tests import save_png
ROOT=smoke.ROOT
OUT=smoke.OUT

def package():
    stage=OUT/'explorer-exchange-iso-root';(stage/'boot').mkdir(parents=True,exist_ok=True)
    for name in ('wyzar','init.elf','initrd.tar'):shutil.copy2(ROOT/('build/'+name if name.endswith('.elf') else name),stage/'boot'/name)
    source=OUT/'explorer-exchange-launch.cpp'
    source.write_text(r'''
#include "user/native_ui.h"
static bool content(const char* path,const char* expected){char b[64]{};int64_t fd=(int64_t)sys_open(path,0);if(fd<0)return false;uint64_t n=sys_read(fd,b,63);sys_close(fd);unsigned at=0;while(expected[at]&&at<n&&b[at]==expected[at])++at;return at==n&&!expected[at];}
static bool exists(const char* path){file_info info{};return sys_stat(path,&info)==0;}
extern "C" void _start(){
    native_call(216,(uint64_t)"/bin/explorer.wiz",(uint64_t)"/home/left");native_call(35,1500);
    native_call(216,(uint64_t)"/bin/explorer.wiz",(uint64_t)"/home/right");unsigned phase=0;
    const char* titles[]={"Shared copy verified","Shared cut verified","Drag copy verified","Folder drop verified","Shift move verified","Cancelled drag verified","Closed source verified"};
    for(unsigned tick=0;tick<40000&&phase<7;++tick){bool ok=false;
        if(phase==0)ok=content("/home/right/copy.txt","COPY")&&exists("/home/left/copy.txt");
        if(phase==1)ok=content("/home/right/move.txt","MOVE")&&!exists("/home/left/move.txt");
        if(phase==2)ok=content("/home/right/drag.txt","DRAG")&&exists("/home/left/drag.txt");
        if(phase==3)ok=content("/home/right/drop-target/folder/nested.txt","TREE")&&!exists("/home/left/folder");
        if(phase==4)ok=content("/home/right/drop-target/drag.txt","DRAG")&&!exists("/home/left/drag.txt");
        if(phase==5){char clip[256]{};native_clipboard_get(clip,256);const char* match="/home/left/cancel.txt";unsigned i=0;while(clip[i]&&clip[i]==match[i])++i;
            ok=!clip[i]&&!match[i]&&content("/home/left/cancel.txt","KEEP")&&!exists("/home/right/cancel.txt")&&!exists("/home/right/drop-target/cancel.txt");}
        if(phase==6)ok=content("/home/right/copy (1).txt","COPY");
        if(ok){native_call(200,(uint64_t)titles[phase],30,700+phase*35,300,40);++phase;}
        native_call(35,10);
    }
    for(;;)native_call(35,100);
}
''')
    obj=source.with_suffix('.o');binary=source.with_suffix('.elf')
    subprocess.run(['clang++','-std=c++20','-O2','-target','x86_64-elf','-ffreestanding','-fno-stack-protector','-fno-pic','-fno-pie','-mno-red-zone','-fno-builtin','-I.','-c',str(source),'-o',str(obj)],cwd=ROOT,check=True)
    subprocess.run(['ld.lld','-nostdlib','-Ttext=0x400000','-o',str(binary),str(obj)],check=True)
    with tarfile.open(stage/'boot/initrd.tar','a',format=tarfile.USTAR_FORMAT) as archive:
        for name in ('home','home/left','home/left/folder','home/right','home/right/drop-target'):
            info=tarfile.TarInfo(name);info.type=tarfile.DIRTYPE;info.mode=0o755;archive.addfile(info)
        files=[('paging-launch.elf',binary.read_bytes()),('home/left/copy.txt',b'COPY'),('home/left/move.txt',b'MOVE'),('home/left/drag.txt',b'DRAG'),('home/left/cancel.txt',b'KEEP'),('home/left/folder/nested.txt',b'TREE')]
        for name,data in files:
            info=tarfile.TarInfo(name);info.size=len(data);info.mode=0o644;archive.addfile(info,io.BytesIO(data))
    shutil.copy2(ROOT/'limine.conf',stage/'limine.conf');shutil.copy2(ROOT/'limine/limine-uefi-cd.bin',stage/'limine-uefi-cd.bin')
    target=OUT/'explorer-exchange.iso'
    subprocess.run(['xorriso','-as','mkisofs','--efi-boot','limine-uefi-cd.bin','-efi-boot-part','--efi-boot-image','--protective-msdos-label',str(stage),'-o',str(target)],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,check=True)
    return target

def main():
    OUT.mkdir(exist_ok=True);smoke.BOOT_ISO=True;smoke.ISO_PATH=package()
    symbols=subprocess.check_output(['nm','-n','-C','wyzar'],cwd=ROOT,text=True).splitlines()
    def address(name):return next(int(line.split()[0],16) for line in symbols if line.split()[-1]==name)
    q=smoke.Qemu(storage=False,resolution=(1920,1080),input_devices=False,extra_args=('-device','usb-mouse'))
    def memory(at,size):
        path=OUT/'explorer-exchange-state.bin';q.command('stop')
        try:assert not q.monitor(f'memsave 0x{at:x} {size} "{path}"');return path.read_bytes()
        finally:q.command('cont')
    def scalar(name):return int.from_bytes(memory(address(name),4),'little')
    def windows():
        result={};count=scalar('g_window_count')
        for (ptr,) in struct.iter_unpack('<Q',memory(address('g_window_list'),count*8)):
            if ptr:
                data=memory(ptr,384);title=data[4:68].split(b'\0')[0].decode(errors='replace');wid=struct.unpack_from('<i',data)[0];result[(title,wid)]=struct.unpack_from('<iiii',data,324)
        return result
    def wait(title):
        until=time.monotonic()+30
        while time.monotonic()<until:
            if any(t==title for t,wid in windows()):return
            time.sleep(.15)
        capture('explorer-exchange-failure');raise AssertionError(title+'\n'+q.capture('explorer-exchange-failure')[-3000:])
    def key(code):q.monitor('sendkey '+code+' 60');time.sleep(.18)
    def move(x,y):
        for _ in range(80):
            dx=x-scalar('g_mouse_x');dy=y-scalar('g_mouse_y')
            if abs(dx)<=1 and abs(dy)<=1:break
            q.monitor(f'mouse_move {max(-80,min(80,dx))} {max(-80,min(80,dy))}');time.sleep(.015)
        else:raise AssertionError('Pointer did not reach target')
    def click(x,y):
        move(x,y)
        q.monitor('mouse_button 1');time.sleep(.08);q.monitor('mouse_button 0');time.sleep(.25)
    def capture(name):
        q.command('screendump',{'filename':str(OUT/(name+'.ppm'))});save_png(OUT/(name+'.ppm'),OUT/(name+'.png'))
    def explorers():return sorted([(wid,rect) for (title,wid),rect in windows().items() if title=='File Explorer'])
    def geometry(which):return explorers()[which][1]
    def focus(which):
        x,y,w,h=geometry(which);click(x+400,y+h-15);return x,y,w,h
    def row(which,index):
        x,y,w,h=geometry(which);click(x+245,y+138+index*34+12)
    def modifier(keycode,down):q.command('input-send-event',{'events':[{'type':'key','data':{'down':down,'key':{'type':'qcode','data':keycode}}}]})
    def transfer_drag(index,target_row=None,mod=None,cancel=False):
        x,y,w,h=geometry(0);move(x+245,y+138+index*34+12)
        if mod:modifier(mod,True)
        q.monitor('mouse_button 1');time.sleep(.12);move(x+280,y+138+index*34+12);time.sleep(.2)
        dx,dy,dw,dh=geometry(1);move(dx+245,dy+138+(target_row if target_row is not None else 7)*34+12);time.sleep(.4)
        capture('explorer-exchange-drop-feedback')
        if cancel:key('esc')
        q.monitor('mouse_button 0');time.sleep(.4)
        if mod:modifier(mod,False)
    try:
        boot(q,'explorer-exchange-boot');q.type('run /paging-launch.elf\n',pause=.4);wait('File Explorer');time.sleep(3)
        assert len(explorers())==2
        for which,nx in ((1,980),(0,25)):
            x,y,w,h=geometry(which);move(x+150,y-15);q.monitor('mouse_button 1');move(nx+150,85);q.monitor('mouse_button 0');time.sleep(.4)
        row(0,2);key('ctrl-c');capture('explorer-exchange-copied');focus(1);key('ctrl-v');capture('explorer-exchange-pasted');wait('Shared copy verified')
        row(0,4);key('ctrl-x');focus(1);key('ctrl-v');wait('Shared cut verified');time.sleep(.7)
        transfer_drag(3,mod='ctrl');wait('Drag copy verified')
        transfer_drag(0,target_row=0);wait('Folder drop verified');time.sleep(.7)
        transfer_drag(2,mod='shift');wait('Shift move verified');time.sleep(.7)
        transfer_drag(0,mod='ctrl',cancel=True);row(0,0);key('ctrl-shift-c');wait('Cancelled drag verified')
        row(0,1);key('ctrl-c');x,y,w,h=geometry(0);click(x+w-24,y-15);time.sleep(.5)
        x,y,w,h=explorers()[0][1];click(x+400,y+h-15);key('ctrl-l');q.type('/home/right\n',pause=.5);key('ctrl-v');time.sleep(.4);key('n');wait('Closed source verified')
        capture('explorer-exchange-complete');assert q.command('query-status')['running']
        print('PASS: two real Explorer processes copy/cut/paste, Ctrl drag copy, folder drop/default move, Shift drag move, Escape cancellation and clipboard survival after source closure')
    finally:q.close()

if __name__=='__main__':main()
