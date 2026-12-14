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
    stage=OUT/'explorer-paging-iso-root';(stage/'boot').mkdir(parents=True,exist_ok=True)
    for name in ('wyzar','init.elf','initrd.tar'):shutil.copy2(ROOT/('build/'+name if name.endswith('.elf') else name),stage/'boot'/name)
    source=OUT/'explorer-paging-launch.cpp'
    source.write_text(r'''
#include "user/native_ui.h"
static char paths[32768];
extern "C" void _start(){
    native_call(216,(uint64_t)"/bin/explorer.wiz",(uint64_t)"/home/many");unsigned phase=0,wheel_phase=0;
    for(unsigned tick=0;tick<18000&&phase<6;++tick){
        int64_t n=native_call(217,1,(uint64_t)paths,sizeof(paths));
        if(n>0){
            const char* expected_wheel=wheel_phase==0?"/home/many/file-10":"/home/many/file-0";
            unsigned k=0;while(k<(unsigned)n&&expected_wheel[k]&&paths[k]==expected_wheel[k])++k;
            if(wheel_phase<2&&k==(unsigned)n&&!expected_wheel[k]){
                native_call(200,(uint64_t)(wheel_phase==0?"Wheel down verified":"Wheel up verified"),360,20+wheel_phase*90,320,80);++wheel_phase;}
            unsigned lines=0,start=0;bool late=false,early=false,valid=true;
            for(unsigned at=0;at<=(unsigned)n;++at)if(at==(unsigned)n||paths[at]=='\n'){
                const char* prefix="/home/many/";for(unsigned k=0;prefix[k];++k)if(start+k>=at||paths[start+k]!=prefix[k])valid=false;
                const char* expected[]={"/home/many/file-699","/home/many/file-0"};
                for(unsigned which=0;which<2;++which){unsigned k=0;while(expected[which][k]&&start+k<at&&expected[which][k]==paths[start+k])++k;
                    if(!expected[which][k]&&start+k==at){if(which)early=true;else late=true;}}
                ++lines;start=at+1;
            }
            bool ok=valid&&(phase==4?!late:late)&&(phase==0?lines==189:phase==1?lines==190&&early:phase==2?lines==188:phase==3?lines==700:phase==4?lines==3&&early:false);
            if(ok){const char* titles[]={"Folder paging verified","Cross-page selection verified","Search paging verified","All results verified","Drag selection verified"};
                native_call(200,(uint64_t)titles[phase],20,20+phase*100,320,80);++phase;}
        }
        if(phase==5){char config[512]{};int64_t fd=(int64_t)sys_open("/home/.explorer-favourites",0);
            if(fd>=0){uint64_t n=sys_read(fd,config,sizeof(config));sys_close(fd);const char expected[]="WYZAR-FAVOURITES-1\n/home/many\n";
                bool match=n==sizeof(expected)-1;for(unsigned i=0;match&&i<n;++i)if(config[i]!=expected[i])match=false;
                if(match){native_call(200,(uint64_t)"Favourites saved",20,520,320,80);++phase;}}}
        native_call(35,10);
    }
    for(;;)native_call(35,100);
}
''')
    obj=source.with_suffix('.o');binary=source.with_suffix('.elf')
    subprocess.run(['clang++','-std=c++20','-O2','-target','x86_64-elf','-ffreestanding','-fno-stack-protector','-fno-pic','-fno-pie','-mno-red-zone','-fno-builtin','-I.','-c',str(source),'-o',str(obj)],cwd=ROOT,check=True)
    subprocess.run(['ld.lld','-nostdlib','-Ttext=0x400000','-o',str(binary),str(obj)],check=True)
    with tarfile.open(stage/'boot/initrd.tar','a',format=tarfile.USTAR_FORMAT) as archive:
        for name in ('home','home/many','home/many/sub'):
            info=tarfile.TarInfo(name);info.type=tarfile.DIRTYPE;info.mode=0o755;archive.addfile(info)
        files=[('paging-launch.elf',binary.read_bytes()),('home/many/.hidden',b'hidden')]
        files.extend((f'home/many/file-{i}',b'XX') for i in range(700))
        for name,data in files:
            info=tarfile.TarInfo(name);info.size=len(data);info.mode=0o644;archive.addfile(info,io.BytesIO(data))
    shutil.copy2(ROOT/'limine.conf',stage/'limine.conf');shutil.copy2(ROOT/'limine/limine-uefi-cd.bin',stage/'limine-uefi-cd.bin')
    target=OUT/'explorer-paging.iso'
    subprocess.run(['xorriso','-as','mkisofs','--efi-boot','limine-uefi-cd.bin','-efi-boot-part','--efi-boot-image','--protective-msdos-label',str(stage),'-o',str(target)],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,check=True)
    return target

def main():
    OUT.mkdir(exist_ok=True);smoke.BOOT_ISO=True;smoke.ISO_PATH=package()
    symbols=subprocess.check_output(['nm','-n','-C','wyzar'],cwd=ROOT,text=True).splitlines()
    def address(name):return next(int(line.split()[0],16) for line in symbols if line.split()[-1]==name)
    q=smoke.Qemu(storage=False,resolution=(1280,800),input_devices=False,extra_args=('-device','usb-mouse'))
    def memory(at,size):
        path=OUT/'explorer-paging-state.bin';q.command('stop')
        try:assert not q.monitor(f'memsave 0x{at:x} {size} "{path}"');return path.read_bytes()
        finally:q.command('cont')
    def scalar(name):return int.from_bytes(memory(address(name),4),'little')
    def windows():
        result={};count=scalar('g_window_count')
        for (ptr,) in struct.iter_unpack('<Q',memory(address('g_window_list'),count*8)):
            if ptr:
                data=memory(ptr,384);result[data[4:68].split(b'\0')[0].decode(errors='replace')]=struct.unpack_from('<iiii',data,324)
        return result
    def wait(title):
        until=time.monotonic()+30
        while time.monotonic()<until:
            if title in windows():return
            time.sleep(.15)
        capture('explorer-wheel-failure');raise AssertionError(title+'\n'+q.capture('explorer-paging-failure')[-3000:])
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
    def focus():
        x,y,w,h=windows()['File Explorer'];click(x+8,y+h-12);return x,y,w,h
    try:
        boot(q,'explorer-paging-boot');q.type('run /paging-launch.elf\n',pause=.4);wait('File Explorer');time.sleep(2)
        x,y,w,h=focus();move(x+w-80,y+160);q.command('input-send-event',{'events':[{'type':'btn','data':{'down':True,'button':'wheel-down'}},{'type':'btn','data':{'down':False,'button':'wheel-down'}}]});time.sleep(.4);capture('explorer-wheel-down-state')
        click(x+240,y+138+12);key('ctrl-shift-c');wait('Wheel down verified')
        x,y,w,h=focus();move(x+w-80,y+160);q.command('input-send-event',{'events':[{'type':'btn','data':{'down':True,'button':'wheel-up'}},{'type':'btn','data':{'down':False,'button':'wheel-up'}}]});time.sleep(.4)
        click(x+240,y+138+34+12);key('ctrl-shift-c');wait('Wheel up verified')
        focus();key('ctrl-pgdn');time.sleep(2);capture('explorer-paged-folder-qemu');key('ctrl-shift-a');key('ctrl-shift-c');wait('Folder paging verified')
        x,y,w,h=focus();key('ctrl-pgup');time.sleep(2)
        q.monitor('sendkey ctrl 2000');click(x+240,y+138+34+12);time.sleep(2.1)
        key('ctrl-shift-c');wait('Cross-page selection verified');capture('explorer-cross-page-selection-qemu')
        focus();key('ctrl-f');q.type('file-\n',pause=2);key('ctrl-pgdn');time.sleep(2);key('ctrl-shift-a');key('ctrl-shift-c');wait('Search paging verified');capture('explorer-paged-search-qemu')
        focus();key('ctrl-a');time.sleep(2);key('ctrl-shift-c');wait('All results verified')
        x,y,w,h=focus();key('esc');time.sleep(2)
        move(x+w-50,y+138+34+5);q.monitor('mouse_button 1');time.sleep(.1)
        move(x+w-150,y+138+3*34+10);time.sleep(.2);assert scalar('g_mouse_capture_win_id')!=0xffffffff;capture('explorer-drag-selection-qemu');q.monitor('mouse_button 0');time.sleep(.2)
        key('ctrl-shift-c');wait('Drag selection verified')
        focus();key('alt-m');key('up');key('up');key('ret');wait('Favourites saved');capture('explorer-favourites-qemu')
        x,y,w,h=focus();move(x+w-50,y+138+34+5);q.monitor('mouse_button 1');time.sleep(.1)
        move(x+w+20,y+138+3*34+10);time.sleep(.2);assert scalar('g_mouse_capture_win_id')!=0xffffffff
        q.monitor('mouse_button 0');time.sleep(.3);assert scalar('g_mouse_capture_win_id')==0xffffffff
        assert q.command('query-status')['running']
        print('PASS: real USB wheel up/down, PS/2 paging shortcuts, 701-entry folder, 700-match search cross-page paths, whole-search selection, real mouse marquee and saved favourite verified inside guest')
    finally:q.close()

if __name__=='__main__':main()
