#!/usr/bin/env python3
"""Diskless real-app extraction -> search -> Notepad handoff and editing test.
Run after make all/packages. Builds its own disposable UEFI ISO, no user disk.
"""
from pathlib import Path
import io,re,shutil,struct,subprocess,tarfile,time,zipfile
import qemu_storage_smoke as smoke
from qemu_audio_test import boot
from run_explorer_tests import save_png
from zip64_fixtures import zip64_bytes
ROOT=smoke.ROOT
OUT=smoke.OUT

def package():
    stage=OUT/'desktop-tools-iso-root';(stage/'boot').mkdir(parents=True,exist_ok=True)
    for name in ('wyzar','init.elf','initrd.tar'):shutil.copy2(ROOT/('build/'+name if name.endswith('.elf') else name),stage/'boot'/name)
    source=OUT/'desktop-tools-launch.cpp'
    source.write_text(r"""
#include "user/native_ui.h"
#include "user/zip_archive.h"
static ZipArchive verification_zip;
static bool file_crc(const char* path,uint32_t& value){
    file_info info{};if(sys_stat(path,&info)!=0||info.type!=1)return false;
    int64_t fd=(int64_t)sys_open(path,0);if(fd<0)return false;
    uint8_t data[4096];uint64_t read=0;uint32_t crc=~0u;bool ok=true;
    while(read<info.size){unsigned amount=info.size-read>sizeof(data)?sizeof(data):(unsigned)(info.size-read);
        uint64_t got=sys_read(fd,(char*)data,amount);if(!got||got>amount){ok=false;break;}
        crc=zip_crc_update(crc,data,(unsigned)got);read+=got;
    }
    sys_close(fd);value=~crc;return ok;
}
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
        if(sys_stat("/home/output/demo/nested/notes.txt",&info)==0&&info.size==35&&
           sys_stat("/home/output/demo/large.bin",&big)==0&&big.size==20u*1024*1024){
            uint64_t fd=sys_open("/home/output/demo/nested/notes.txt",0);char data[40]{};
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
        uint64_t fd=sys_open("/home/output/demo/nested/notes.txt",0);char data[40]{};
        uint64_t n=sys_read(fd,data,35);sys_close(fd);
        const char edited[]="omega beta omega\nsecond line\nthird\n";
        bool saved=n==35;for(unsigned j=0;saved&&j<35;++j)if(data[j]!=edited[j])saved=false;
        if(saved){native_call(200,(uint64_t)"Editor save verified",20,120,340,80);break;}
        native_call(35,10);
    }
    for(unsigned mode=0;success&&mode<2;++mode){
        const char* path=mode?"/home/output/demo/selection.zip":"/home/output/demo/created.zip";
        for(unsigned i=0;i<6000;++i){file_info info{};
            if(sys_stat(path,&info)==0){bool verified=verify_created(path,mode!=0);
                native_call(200,(uint64_t)(verified?(mode?"Selection ZIP verified":"Created ZIP verified"):"ZIP verification FAILED"),20,220+mode*100,340,80);break;}
            native_call(35,10);
        }
    }
    for(unsigned i=0;success&&i<12000;++i){file_info info{},big{};
        if(sys_stat("/home/output/selection/nested/notes.txt",&info)==0&&info.size==35&&
           sys_stat("/home/output/selection/large.bin",&big)==0&&big.size==20u*1024*1024){
            native_call(200,(uint64_t)"Explorer extraction verified",20,420,340,80);break;}
        native_call(35,10);
    }
    for(unsigned i=0;success&&i<12000;++i){file_info info{},other{};
        if(sys_stat("/home/output/selection (1)/nested/notes.txt",&info)==0&&info.size==35){
            bool only_selected=sys_stat("/home/output/selection (1)/large.bin",&other)!=0&&
                sys_stat("/home/output/selection (1)/hello.txt",&other)!=0;
            native_call(200,(uint64_t)(only_selected?"Selected extraction verified":"Selected extraction FAILED"),20,520,340,80);break;
        }
        native_call(35,10);
    }
    uint32_t original_crc=0;bool original_hashed=file_crc("/home/output/demo/selection.zip",original_crc);
    char temporary_copy[256]{};
    for(unsigned i=0;success&&i<12000&&!temporary_copy[0];++i){
        for(unsigned j=0;j<128;++j){char name[256]{};uint64_t size=0,type=0;
            if(sys_readdir("/tmp",j,name,&size,&type)<=0)break;
            const char* prefix=".wyzar-archive-";unsigned n=0;while(prefix[n]&&prefix[n]==name[n])++n;
            if(prefix[n]||type!=2)continue;
            char base[256],file[256];file_info info{};
            if(!tool_join("/tmp",name,base)||!tool_join(base,"selection/nested/notes.txt",file)||sys_stat(file,&info)!=0||info.size!=35)continue;
            uint64_t fd=sys_open(file,0);char content[40]{};unsigned got=sys_read(fd,content,35);sys_close(fd);
            const char expected[]="omega beta omega\nsecond line\nthird\n";bool valid=got==35;
            for(unsigned k=0;valid&&k<35;++k)if(content[k]!=expected[k])valid=false;
            if(valid){native_copy(temporary_copy,256,file);native_call(200,(uint64_t)"Member copy verified",1020,80,240,60);break;}
        }
        native_call(35,10);
    }
    for(unsigned i=0;temporary_copy[0]&&i<12000;++i){file_info info{};
        const char expected[]="exported from archive\n";
        if(sys_stat("/home/archived-note.txt",&info)==0&&info.size==sizeof(expected)-1){
            uint64_t fd=sys_open("/home/archived-note.txt",0);char content[64]{};unsigned got=sys_read(fd,content,sizeof(expected)-1);sys_close(fd);
            bool valid=got==sizeof(expected)-1;for(unsigned k=0;valid&&k<sizeof(expected)-1;++k)if(content[k]!=expected[k])valid=false;
            uint32_t after_crc=0;valid=valid&&original_hashed&&file_crc("/home/output/demo/selection.zip",after_crc)&&after_crc==original_crc&&verify_created("/home/output/demo/selection.zip",true);
            native_call(200,(uint64_t)(valid?"Archive export verified":"Archive export FAILED"),1020,180,240,60);break;
        }
        native_call(35,10);
    }
    for(unsigned i=0;temporary_copy[0]&&i<12000;++i){file_info info{};
        if(sys_stat(temporary_copy,&info)!=0){native_call(200,(uint64_t)"Temporary cleanup verified",1020,280,240,60);break;}
        native_call(35,10);
    }
    for(;;)native_call(35,100);
}
""")
    obj=source.with_suffix('.o');binary=source.with_suffix('.elf')
    subprocess.run(['clang++','-std=c++20','-O2','-target','x86_64-elf','-ffreestanding','-fno-stack-protector','-fno-pic','-fno-pie','-mno-red-zone','-fno-builtin','-I.','-c',str(source),'-o',str(obj)],cwd=ROOT,check=True)
    subprocess.run(['ld.lld','-nostdlib','-Ttext=0x400000','-o',str(binary),str(obj),str(ROOT/'user/archive_inflate.o')],check=True)
    data=io.BytesIO(zip64_bytes([
        ('hello.txt',b'Hello from a stored file.\n',zipfile.ZIP_STORED),
        ('nested/',b'',zipfile.ZIP_STORED),
        ('nested/notes.txt',b'alpha beta alpha\nsecond line\nthird\n',zipfile.ZIP_DEFLATED),
        ('large.bin',b'L'*(20*1024*1024),zipfile.ZIP_DEFLATED)]))
    with tarfile.open(stage/'boot/initrd.tar','a',format=tarfile.USTAR_FORMAT) as archive:
        for directory in ('home','mnt','home/output','home/size-test','home/size-test/sub','home/size-test/sub/empty'):
            folder=tarfile.TarInfo(directory);folder.type=tarfile.DIRTYPE;folder.mode=0o755;archive.addfile(folder)
        fixture_files=[('home/demo.zip',data.getvalue()),('tools-launch.elf',binary.read_bytes()),('home/size-test/.hidden',b'hidden'),('home/size-test/sub/note',b'note')]
        fixture_files.extend((f'home/size-test/file-{i}',b'XX') for i in range(700))
        for name,content in fixture_files:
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
        # Archive inspection and read-only verification keep the browser open.
        key('alt-ret');capture('archive-details-qemu');key('esc')
        key('ctrl-t');key('esc');capture('archive-test-cancelled-qemu');key('esc')
        key('ctrl-t');time.sleep(12);capture('archive-test-passed-qemu');key('esc')
        _,(x,y,w,h)=windows()['Archive Manager'];click(x+170,y+26)
        wait(lambda:'Extract ZIP' in windows(),'Extract all did not open the compact dialog')
        _,(dx,dy,dw,dh)=windows()['Extract ZIP'];assert (dw,dh)==(540,280)
        assert 'Extraction verified' not in windows(),'Browsing unexpectedly started extraction'
        time.sleep(.4);capture('extract-dialog-qemu')
        click(dx+dw-60,dy+77)
        wait(lambda:'Select folder' in windows(),'Extraction Browse did not open a folder picker')
        key('ctrl-l');q.type('/home/output\n',pause=.3);capture('extract-folder-picker-qemu')
        key('ctrl-ret');wait(lambda:'Select folder' not in windows(),'Folder picker did not accept the destination')
        capture('extract-folder-selected-qemu')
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
        key('ctrl-z');capture('notepad-undo-qemu')
        key('alt-e');capture('notepad-redo-menu-qemu');key('esc')
        key('ctrl-shift-z');capture('notepad-redo-qemu')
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
        # Browse a member and export text edits to a persistent path. The ZIP
        # stays unchanged, and closing Notepad lets its parent remove the copy.
        _,(ax,ay,aw,ah)=windows()['Archive Manager'];click(ax+20,ay+ah-4)
        click(ax+110,ay+148);click(ax+110,ay+148)
        click(ax+110,ay+148);click(ax+110,ay+148)
        wait(lambda:'Member copy verified' in windows(),'ZIP member did not open a verified temporary document')
        wait(lambda:'Notepad' in windows(),'ZIP member did not launch Notepad')
        _,(nx,ny,nw,nh)=windows()['Notepad'];click(nx+8,ny+nh-12);capture('archive-member-notepad-qemu')
        key('ctrl-a');q.type('exported from archive\n',pause=.2);key('ctrl-s')
        wait(lambda:'Save As' in windows(),'Saving a temporary member did not open Save As')
        capture('archive-member-save-as-qemu');key('ctrl-a');q.type('archived-note.txt\n',pause=.3)
        wait(lambda:'Archive export verified' in windows(),'Member edits were not exported or the original ZIP changed')
        _,(nx,ny,nw,nh)=windows()['Notepad'];click(nx+nw-24,ny-15)
        wait(lambda:'Temporary cleanup verified' in windows(),'Closed member copy was not cleaned up')
        focus_explorer();key('ctrl-l');q.type('/home/size-test\n',pause=.3);key('alt-ret')
        time.sleep(.7);capture('explorer-recursive-properties-qemu');key('esc')
        key('ctrl-l');q.type('/mnt\n',pause=.4);capture('explorer-qemu-eject-toolbar')

        assert 'Archive export FAILED' not in windows()
        assert 'Selected extraction FAILED' not in windows()
        assert 'ZIP verification FAILED' not in windows()
        assert 'Extraction FAILED' not in windows()
        assert q.command('query-status')['running']
        print('PASS: large streamed ZIP extraction, compact dialogs/open-folder option, archive folder navigation/selected extraction, sorting/Properties, folder picker/remembered destination, safe member export/cleanup, recursive Properties, search and ZIP creation')
    finally:q.close()
if __name__=='__main__':main()
