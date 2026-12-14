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
    stage=OUT/'explorer-polish-iso-root';(stage/'boot').mkdir(parents=True,exist_ok=True)
    for name in ('wyzar','init.elf','initrd.tar'):shutil.copy2(ROOT/('build/'+name if name.endswith('.elf') else name),stage/'boot'/name)
    source=OUT/'explorer-polish-launch.cpp'
    source.write_text(r'''
#include "user/native_ui.h"
static bool content(const char* path,const char* expected){char b[128]{};int64_t fd=(int64_t)sys_open(path,0);if(fd<0)return false;uint64_t n=sys_read(fd,b,127);sys_close(fd);unsigned i=0;while(i<n&&expected[i]&&b[i]==expected[i])++i;return i==n&&!expected[i];}
static bool setting(const char* needle){char text[10000]{};int64_t fd=(int64_t)sys_open("/home/.explorer-settings",0);if(fd<0)return false;uint64_t n=sys_read(fd,text,sizeof(text)-1);sys_close(fd);if(n>=sizeof(text))return false;
 for(unsigned a=0;a<n;++a){unsigned i=0;while(needle[i]&&a+i<n&&text[a+i]==needle[i])++i;if(!needle[i])return true;}return false;}
extern "C" void _start(){
 native_call(216,(uint64_t)"/bin/explorer.wiz",(uint64_t)"/home/left");native_call(35,1500);
 native_call(216,(uint64_t)"/bin/explorer.wiz",(uint64_t)"/home/right");unsigned phase=0;
 const char* titles[]={"Hover drop verified","Favourite drop verified","Edge scroll drop verified","Association saved","View saved","Reopened view verified","Custom default saved"};
 for(unsigned tick=0;tick<60000&&phase<7;++tick){bool ok=false;
  if(phase==0)ok=content("/home/right/hover/a-hover.txt","AAAA");
  if(phase==1)ok=content("/home/right/pinned/b-pin.txt","BBB");
  if(phase==2)ok=content("/home/right/many/c-scroll.txt","CCCCCC");
  if(phase==3)ok=setting(".note\t/bin/notepad.wiz\n");
  if(phase==4)ok=setting("view=2,0,1\n")&&setting(".note\t/bin/notepad.wiz\n");
  if(phase==5){char clip[1024]{};native_clipboard_get(clip,sizeof(clip));const char* expected="/home/left/.hidden\n/home/left/b-pin.txt\n/home/left/a-hover.txt\n/home/left/z.note\n/home/left/c-scroll.txt";unsigned i=0;while(expected[i]&&clip[i]==expected[i])++i;ok=!expected[i]&&!clip[i];}
  if(phase==6)ok=setting(".note\t/home/custom-editor.wiz\n");
  if(ok){if(phase==4)native_call(216,(uint64_t)"/bin/explorer.wiz",(uint64_t)"/home/left");native_call(200,(uint64_t)titles[phase],30,700+phase*35,300,40);++phase;}
  native_call(35,10);
 }
 for(;;)native_call(35,100);
}
''')
    obj=source.with_suffix('.o');binary=source.with_suffix('.elf')
    subprocess.run(['clang++','-std=c++20','-O2','-target','x86_64-elf','-ffreestanding','-fno-stack-protector','-fno-pic','-fno-pie','-mno-red-zone','-fno-builtin','-I.','-c',str(source),'-o',str(obj)],cwd=ROOT,check=True)
    subprocess.run(['ld.lld','-nostdlib','-Ttext=0x400000','-o',str(binary),str(obj)],check=True)
    with tarfile.open(stage/'boot/initrd.tar','a',format=tarfile.USTAR_FORMAT) as archive:
        for name in ('home','home/left','home/right','home/right/hover','home/right/hover/inside','home/right/pinned','home/right/many'):
            info=tarfile.TarInfo(name);info.type=tarfile.DIRTYPE;info.mode=0o755;archive.addfile(info)
        files=[('paging-launch.elf',binary.read_bytes()),('home/.explorer-favourites',b'WYZAR-FAVOURITES-1\n/home/right/pinned\n'),('home/custom-editor.wiz',(ROOT/'build/packages/notepad.wiz').read_bytes()),('home/left/.hidden',b'H'),('home/left/a-hover.txt',b'AAAA'),('home/left/b-pin.txt',b'BBB'),('home/left/c-scroll.txt',b'CCCCCC'),('home/left/z.note',b'NOTE')]
        files.extend((f'home/right/many/file-{i:04d}',b'X') for i in range(700))
        for name,data in files:
            info=tarfile.TarInfo(name);info.size=len(data);info.mode=0o644;archive.addfile(info,io.BytesIO(data))
    shutil.copy2(ROOT/'limine.conf',stage/'limine.conf');shutil.copy2(ROOT/'limine/limine-uefi-cd.bin',stage/'limine-uefi-cd.bin')
    target=OUT/'explorer-polish.iso'
    subprocess.run(['xorriso','-as','mkisofs','--efi-boot','limine-uefi-cd.bin','-efi-boot-part','--efi-boot-image','--protective-msdos-label',str(stage),'-o',str(target)],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,check=True)
    return target

def main():
    OUT.mkdir(exist_ok=True);smoke.BOOT_ISO=True;smoke.ISO_PATH=package()
    symbols=subprocess.check_output(['nm','-n','-C','wyzar'],cwd=ROOT,text=True).splitlines()
    def address(name):return next(int(line.split()[0],16) for line in symbols if line.split()[-1]==name)
    q=smoke.Qemu(storage=False,resolution=(1920,1080),input_devices=False,extra_args=('-device','usb-mouse'))
    def memory(at,size):
        path=OUT/'explorer-polish-state.bin';q.command('stop')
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
        capture('explorer-polish-failure');raise AssertionError(title+'\n'+q.capture('explorer-polish-failure')[-3000:])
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
    def close_app(title):
        _,rect=max(((wid,rect) for (name,wid),rect in windows().items() if name==title));x,y,w,h=rect;click(x+w-24,y-15);time.sleep(.4)
    def begin_drag(index):
        x,y,w,h=geometry(0);modifier('ctrl',True);move(x+245,y+138+index*34+12);q.monitor('mouse_button 1');time.sleep(.1);move(x+280,y+138+index*34+12);time.sleep(.2)
    def release_drag():q.monitor('mouse_button 0');time.sleep(.4);modifier('ctrl',False)
    def open_with(which,index):
        x,y,w,h=geometry(which);move(x+245,y+138+index*34+12);q.monitor('mouse_button 2');time.sleep(.08);q.monitor('mouse_button 0');time.sleep(.2)
        top=min(138+index*34+12,h-36-(11*31+14));click(x+285,y+top+6+31+15);time.sleep(.2)
    def remember_open():key('tab');key('spc');key('shift-tab');key('ret')
    def first_row_image(which):
        capture('explorer-polish-edge-crop');ppm=(OUT/'explorer-polish-edge-crop.ppm').read_bytes();_,dims,_,data=ppm.split(b'\n',3);sw,sh=map(int,dims.split());x,y,w,h=geometry(which)
        return b''.join(data[((y+138+dy)*sw+x+216)*3:((y+138+dy)*sw+x+500)*3] for dy in range(4,29))
    try:
        boot(q,'explorer-polish-boot');q.type('run /paging-launch.elf\n',pause=.4);wait('File Explorer');time.sleep(3);assert len(explorers())==2
        for which,nx in ((1,980),(0,25)):
            x,y,w,h=geometry(which);move(x+150,y-15);q.monitor('mouse_button 1');move(nx+150,85);q.monitor('mouse_button 0');time.sleep(.4)
        # Hover opens the folder before release; move into empty space after it opens.
        begin_drag(0);x,y,w,h=geometry(1);move(x+245,y+138+12);time.sleep(1.1);capture('explorer-polish-hover-open')
        move(x+500,y+138+6*34+12);time.sleep(.2)
        # OverlayCursor (16) + 32 outlines (512) + count (4) + badge.mode (12).
        def presented_mode():return int.from_bytes(memory(address('g_presented_overlay')+16+32*16+4+12,4),'little')
        modifier('ctrl',False);modifier('shift',True);time.sleep(.35);assert presented_mode()==2
        modifier('shift',False);modifier('ctrl',True);time.sleep(.35);assert presented_mode()==1
        capture('explorer-polish-stationary-modifiers');release_drag();wait('Hover drop verified')
        # The favourite stays a valid target regardless of the displayed directory.
        begin_drag(1);x,y,w,h=geometry(1);move(x+60,y+338);time.sleep(.2);capture('explorer-polish-favourite-target');release_drag();wait('Favourite drop verified')
        focus(1);key('ctrl-l');q.type('/home/right/many\n',pause=2);before=first_row_image(1)
        begin_drag(2);x,y,w,h=geometry(1);move(x+w-80,y+138+((h-36-32-138)//34)*34-2);time.sleep(.65);capture('explorer-polish-edge-scroll');assert first_row_image(1)!=before
        release_drag();wait('Edge scroll drop verified')
        # The styled Open with remembers a new type and opens Notepad.
        open_with(0,3);capture('explorer-polish-open-with');remember_open();wait('Association saved');wait('Notepad');close_app('Notepad')
        x,y,w,h=focus(0);click(x+w-50,y+118);key('alt-m');key('down');key('ret');wait('View saved');time.sleep(1)
        focus(2);capture('explorer-polish-reopened-view');key('ctrl-shift-a');key('ctrl-shift-c');wait('Reopened view verified')
        key('esc');row(2,3);key('ret');wait('Notepad');close_app('Notepad')
        # Choose another application through the real common file picker.
        open_with(2,3);x,y,w,h=geometry(2);click(x+(w-500)//2+88,y+(h-366)//2+366-31);wait('Open')
        key('ctrl-a');q.type('/home/custom-editor.wiz\n',pause=.5);time.sleep(.4);capture('explorer-polish-custom-open-with');remember_open();wait('Custom default saved');wait('Notepad')
        assert q.command('query-status')['running']
        print('PASS: real folder hover, favourite drop, destination edge scrolling, drag preview, styled Open with, remembered/default/custom apps and saved view across Explorer restart')
    finally:q.close()

if __name__=='__main__':main()
