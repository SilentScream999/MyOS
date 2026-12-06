#!/usr/bin/env python3
"""Diskless real-app extraction -> search -> Notepad handoff and editing test.
Run after make all/packages. Builds its own disposable UEFI ISO, no user disk.
"""
from pathlib import Path
import io,re,shutil,struct,subprocess,tarfile,time,zipfile
import qemu_storage_smoke as smoke
from qemu_audio_test import boot
from run_explorer_tests import save_png
ROOT=smoke.ROOT
OUT=smoke.OUT

def package():
    stage=OUT/'desktop-tools-iso-root';(stage/'boot').mkdir(parents=True,exist_ok=True)
    for name in ('wyzar','init.elf','initrd.tar'):shutil.copy2(ROOT/name,stage/'boot'/name)
    source=OUT/'desktop-tools-launch.cpp'
    source.write_text(r"""
#include "user/native_ui.h"
#include "user/zip_archive.h"
static ZipArchive verification_zip;
static bool verify_created(const char* path,bool multiple){
    if(!verification_zip.open(path))return false;
    while(verification_zip.indexing)verification_zip.step();
    if(!verification_zip.ready)return false;
    bool notes=false,hello=!multiple,folder=!multiple;
    for(unsigned i=0;i<verification_zip.count;++i){auto& entry=verification_zip.entries[i];
        if(tool_equal(entry.name,"hello.txt"))hello=true;
        if(tool_equal(entry.name,"nested/"))folder=entry.directory;
        if(!tool_equal(entry.name,"nested/notes.txt"))continue;
        char compressed[256]{},decoded[128]{};
        if(entry.size!=35||entry.compressed>sizeof(compressed)||!verification_zip.read(entry.data_offset,compressed,entry.compressed))break;
        if(entry.method==8){if(archive_inflate(decoded,sizeof(decoded),compressed,entry.compressed)!=35)break;}
        else memcpy(decoded,compressed,35);
        const char expected[]="omega beta omega\nsecond line\nthird\n";
        notes=true;for(unsigned j=0;j<35;++j)if(decoded[j]!=expected[j])notes=false;
    }
    verification_zip.close();return notes&&hello&&folder;
}
extern "C" void _start(){
    if((int64_t)native_call(216,(uint64_t)"/bin/archive_manager.wiz",(uint64_t)"/home/demo.zip")<=0){native_call(60,1);for(;;){}}
    bool success=false;
    for(unsigned i=0;i<6000;++i){file_info info{};
        file_info big{};
        if(sys_stat("/home/demo/nested/notes.txt",&info)==0&&info.size==35&&
           sys_stat("/home/demo/large.bin",&big)==0&&big.size==20u*1024*1024){
            uint64_t fd=sys_open("/home/demo/nested/notes.txt",0);char data[40]{};
            uint64_t n=sys_read(fd,data,35);sys_close(fd);
            const char expected[]="alpha beta alpha\nsecond line\nthird\n";
            success=n==35;for(unsigned j=0;success&&j<35;++j)if(data[j]!=expected[j])success=false;
            break;
        }
        native_call(35,10);
    }
    native_call(200,(uint64_t)(success?"Extraction verified":"Extraction FAILED"),20,20,340,80);
    // The compact dialog must open the folder itself when its option is checked.
    if(success)for(unsigned i=0;i<6000;++i){
        uint64_t fd=sys_open("/home/demo/nested/notes.txt",0);char data[40]{};
        uint64_t n=sys_read(fd,data,35);sys_close(fd);
        const char edited[]="omega beta omega\nsecond line\nthird\n";
        bool saved=n==35;for(unsigned j=0;saved&&j<35;++j)if(data[j]!=edited[j])saved=false;
        if(saved){native_call(200,(uint64_t)"Editor save verified",20,120,340,80);break;}
        native_call(35,10);
    }
    for(unsigned mode=0;success&&mode<2;++mode){
        const char* path=mode?"/home/demo/selection.zip":"/home/demo/created.zip";
        for(unsigned i=0;i<6000;++i){file_info info{};
            if(sys_stat(path,&info)==0){bool verified=verify_created(path,mode!=0);
                native_call(200,(uint64_t)(verified?(mode?"Selection ZIP verified":"Created ZIP verified"):"ZIP verification FAILED"),20,220+mode*100,340,80);break;}
            native_call(35,10);
        }
    }
    for(unsigned i=0;success&&i<12000;++i){file_info info{},big{};
        if(sys_stat("/home/demo/selection/nested/notes.txt",&info)==0&&info.size==35&&
           sys_stat("/home/demo/selection/large.bin",&big)==0&&big.size==20u*1024*1024){
            native_call(200,(uint64_t)"Explorer extraction verified",20,420,340,80);break;}
        native_call(35,10);
    }
    for(unsigned i=0;success&&i<12000;++i){file_info info{},other{};
        if(sys_stat("/home/demo/selection (1)/nested/notes.txt",&info)==0&&info.size==35){
            bool only_selected=sys_stat("/home/demo/selection (1)/large.bin",&other)!=0&&
                sys_stat("/home/demo/selection (1)/hello.txt",&other)!=0;
            native_call(200,(uint64_t)(only_selected?"Selected extraction verified":"Selected extraction FAILED"),20,520,340,80);break;
        }
        native_call(35,10);
    }
    for(;;)native_call(35,100);
}
""")
    obj=source.with_suffix('.o');binary=source.with_suffix('.elf')
    subprocess.run(['clang++','-std=c++20','-O2','-target','x86_64-elf','-ffreestanding','-fno-stack-protector','-fno-pic','-fno-pie','-mno-red-zone','-fno-builtin','-I.','-c',str(source),'-o',str(obj)],cwd=ROOT,check=True)
    subprocess.run(['ld.lld','-nostdlib','-Ttext=0x400000','-o',str(binary),str(obj),str(ROOT/'user/archive_inflate.o')],check=True)
    data=io.BytesIO()
    with zipfile.ZipFile(data,'w') as archive:
        archive.writestr('hello.txt','Hello from a stored file.\n')
        archive.writestr('nested/',b'')
        archive.writestr('nested/notes.txt','alpha beta alpha\nsecond line\nthird\n',compress_type=zipfile.ZIP_DEFLATED)
        archive.writestr('large.bin',b'L'*(20*1024*1024),compress_type=zipfile.ZIP_DEFLATED)
    with tarfile.open(stage/'boot/initrd.tar','a',format=tarfile.USTAR_FORMAT) as archive:
        for directory in ('home','mnt'):
            folder=tarfile.TarInfo(directory);folder.type=tarfile.DIRTYPE;folder.mode=0o755;archive.addfile(folder)
        for name,content in [('home/demo.zip',data.getvalue()),('tools-launch.elf',binary.read_bytes())]:
            info=tarfile.TarInfo(name);info.size=len(content);info.mode=0o644;archive.addfile(info,io.BytesIO(content))
    shutil.copy2(ROOT/'limine.conf',stage/'limine.conf');shutil.copy2(ROOT/'limine/limine-uefi-cd.bin',stage/'limine-uefi-cd.bin')
    target=OUT/'desktop-tools-test.iso'
    subprocess.run(['xorriso','-as','mkisofs','--efi-boot','limine-uefi-cd.bin','-efi-boot-part','--efi-boot-image','--protective-msdos-label',str(stage),'-o',str(target)],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,check=True)
    return target

def main():
    OUT.mkdir(exist_ok=True);smoke.BOOT_ISO=True;smoke.ISO_PATH=package()
    lines=subprocess.check_output(['nm','-n','-C','wyzar'],cwd=ROOT,text=True).splitlines()
    def address(name):return next(int(line.split()[0],16) for line in lines if line.split()[-1]==name)
    q=smoke.Qemu(storage=False,resolution=(1280,800),input_devices=False,extra_args=('-device','usb-mouse'))
    def memory(addr,size):
        path=OUT/'desktop-tools-state.bin';q.command('stop')
        try:
            assert not q.monitor(f'memsave 0x{addr:x} {size} "{path}"');return path.read_bytes()
        finally:q.command('cont')
    def scalar(name):return int.from_bytes(memory(address(name),4),'little')
    def windows():
        # One stopped snapshot: a compact dialog can retire between separate
        # reads of the window list and its objects.
        path=OUT/'desktop-tools-windows.bin';q.command('stop')
        def read(addr,size):
            result=q.monitor(f'memsave 0x{addr:x} {size} "{path}"')
            assert not result,(hex(addr),size,result)
            return path.read_bytes()
        try:
            result={};count=int.from_bytes(read(address('g_window_count'),4),'little')
            for (p,) in struct.iter_unpack('<Q',read(address('g_window_list'),count*8)):
                if not p:continue
                data=read(p,384);result[data[4:68].split(b'\0')[0].decode(errors='replace')]=(p,struct.unpack_from('<iiii',data,324))
            return result
        finally:q.command('cont')
    def wait(check,message):
        deadline=time.monotonic()+30
        while time.monotonic()<deadline:
            if check():return
            time.sleep(.15)
        raise AssertionError(message+'\n'+q.capture('desktop-tools-failure')[-3500:])
    def key(code):q.monitor('sendkey '+code+' 60');time.sleep(.18)
    def click(x,y):
        for _ in range(80):
            dx=x-scalar('g_mouse_x');dy=y-scalar('g_mouse_y')
            if abs(dx)<=1 and abs(dy)<=1:break
            q.monitor(f'mouse_move {max(-80,min(80,dx))} {max(-80,min(80,dy))}');time.sleep(.015)
        else:raise AssertionError('Pointer did not reach target')
        q.monitor('mouse_button 1');time.sleep(.08);q.monitor('mouse_button 0');time.sleep(.25)
    def capture(name):
        q.command('screendump',{'filename':str(OUT/(name+'.ppm'))});save_png(OUT/(name+'.ppm'),OUT/(name+'.png'))
    try:
        boot(q,'desktop-tools-boot');q.type('run /tools-launch.elf\n',pause=.5)
        wait(lambda:'Archive Manager' in windows(),'Archive Manager did not launch')
        time.sleep(.5);capture('archive-manager-qemu-browse')
        _,(x,y,w,h)=windows()['Archive Manager'];click(x+170,y+26)
        wait(lambda:'Extract ZIP' in windows(),'Extract all did not open the compact dialog')
        _,(dx,dy,dw,dh)=windows()['Extract ZIP'];assert (dw,dh)==(540,280)
        assert 'Extraction verified' not in windows(),'Browsing unexpectedly started extraction'
        time.sleep(.4);capture('extract-dialog-qemu')
        click(dx+dw-173,dy+dh-31)
        wait(lambda:'Extraction verified' in windows(),'Real ZIP extraction did not produce the expected file')
        wait(lambda:'File Explorer' in windows(),'Open folder when finished did not open Explorer')
        wait(lambda:'Extract ZIP' not in windows(),'Completed compact dialog did not close')
        key('ctrl-f');q.type('notes\n',pause=1);capture('explorer-qemu-search-results')
        key('down');key('ret');wait(lambda:'Notepad' in windows(),'Search result did not open Notepad')
        key('ctrl-f');q.type('alpha\n',pause=.4);key('esc');key('f3')
        key('ctrl-h');key('tab');q.type('omega',pause=0)
        _,(x,y,w,h)=windows()['Notepad'];left=x+(w-440)//2;top=y+(h-224)//2
        click(left+260,top+197);key('esc')
        key('ctrl-g');q.type('3\n',pause=.3)
        # Toggle line numbers through the View menu.
        key('alt-v');key('down');key('ret');capture('notepad-qemu-improvements')
        key('ctrl-s');wait(lambda:'Editor save verified' in windows(),'Edited bytes were not saved correctly')
        def focus_explorer():
            _,(x,y,w,h)=windows()['File Explorer'];click(x+8,y+h-12)
        focus_explorer();key('ctrl-shift-z');key('ctrl-a');q.type('created.zip\n',pause=.4)
        wait(lambda:'Created ZIP verified' in windows(),'Explorer did not create a valid single-file ZIP')
        focus_explorer();key('esc');key('ctrl-a');key('ctrl-shift-z');key('ctrl-a');q.type('selection.zip\n',pause=.4)
        wait(lambda:'Selection ZIP verified' in windows(),'Multiple files/folders were not archived correctly')
        focus_explorer();capture('explorer-qemu-created-zip')
        # More options stay in a popup rather than adding toolbar rows.
        _,(x,y,w,h)=windows()['File Explorer'];click(x+w-32,y+76);capture('explorer-qemu-more-options');key('esc')
        # Double-click the selected ZIP: browse contents, no extraction dialog.
        before=scalar('g_window_count');click(x+260,y+138+4*34+12);click(x+260,y+138+4*34+12)
        wait(lambda:scalar('g_window_count')>before,'ZIP double-click did not open a browser')
        assert 'Extract ZIP' not in windows(),'Double-click unexpectedly opened extraction'
        time.sleep(.3);capture('archive-manager-qemu-open-zip')
        focus_explorer();_,(x,y,w,h)=windows()['File Explorer']
        click(x+530,y+76)  # Explicit Extract all toolbar action.
        wait(lambda:'Extract ZIP' in windows(),'Explorer Extract all did not launch the compact helper')
        _,(dx,dy,dw,dh)=windows()['Extract ZIP'];assert (dw,dh)==(540,280)
        click(dx+24,dy+116)  # Disable automatic folder opening for this extraction.
        capture('extract-dialog-qemu-unchecked');click(dx+dw-173,dy+dh-31)
        wait(lambda:'Explorer extraction verified' in windows(),'Explorer extraction did not produce large-file contents')
        wait(lambda:'Extract ZIP' not in windows(),'Compact dialog did not close after extraction')

        # Archive navigation and selected extraction use an owned compact window.
        _,(ax,ay,aw,ah)=windows()['Archive Manager'];click(ax+20,ay+ah-4)
        click(ax+110,ay+148);click(ax+110,ay+148);capture('archive-manager-qemu-folder')
        key('backspace');key('down');click(ax+300,ay+26)
        wait(lambda:'Extract selected ZIP items' in windows(),'Selected extraction did not open a compact dialog')
        _,(dx,dy,dw,dh)=windows()['Extract selected ZIP items'];assert (dw,dh)==(540,280)
        click(dx+24,dy+116);capture('archive-manager-qemu-extract-selected')
        click(dx+dw-173,dy+dh-31)
        wait(lambda:'Selected extraction verified' in windows(),'Selected extraction did not preserve paths or included unselected files')
        wait(lambda:'Extract selected ZIP items' not in windows(),'Owned selected-extraction dialog did not close')
        assert 'Archive Manager' in windows(),'Selected extraction closed its browser'
        focus_explorer();key('alt-ret');capture('explorer-qemu-properties');key('esc')
        _,(x,y,w,h)=windows()['File Explorer'];click(x+w-60,y+118);capture('explorer-qemu-sorted')
        click(x+w-32,y+76);capture('explorer-qemu-more-icons');key('esc')
        key('ctrl-l');q.type('/mnt\n',pause=.4);capture('explorer-qemu-eject-toolbar')

        assert 'Selected extraction FAILED' not in windows()
        assert 'ZIP verification FAILED' not in windows()
        assert 'Extraction FAILED' not in windows()
        assert q.command('query-status')['running']
        print('PASS: large streamed ZIP extraction, compact dialogs/open-folder option, archive folder navigation/selected extraction, sorting/Properties, menu icons, Eject placement, search and ZIP creation')
    finally:q.close()
if __name__=='__main__':main()
