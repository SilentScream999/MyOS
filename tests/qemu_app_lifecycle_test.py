"""All bundled GUI apps and console host: work, close, repeat on private USB."""
import argparse,json,re,subprocess,time,zipfile,tempfile
from pathlib import Path
import qemu_storage_smoke as smoke
from qemu_audio_test import boot
from qemu_doom_test import DoomProbe
from qemu_memory_probe import MemoryProbe,seed_image,PhysicalInventory
from qemu_mp3_test import encode
from run_image_tests import fixtures as images,OUT as IMAGES
from run_video_tests import OUT as VIDEO

CASES=(('settings','Settings',''),('image_viewer','Image Viewer','image.png'),
       ('notepad','Notepad','note.txt'),('archive_manager','Archive Manager','archive.zip'),
       ('extract','Extract ZIP','archive.zip'),('explorer','File Explorer',''),
       ('file_search','File Search','/home/lifecycle'),('screenshot','Screenshot',''),
       ('music_player','Music Player','music.mp3'),('video_player','Video Player','video.mp4'),
       ('doom','Doom',''),('task_manager','Task Manager',''),('glass_test','Glass Test',''),
       ('bundle_demo','Console - bundle_demo.wiz',''))

def value(app,name,size=8):
    key=name if name in app.symbols else next(key for key in app.symbols if key.endswith('::'+name))
    return app.read(app.symbols[key],size)

def main():
    parser=argparse.ArgumentParser();parser.add_argument('--cycles',type=int,default=3)
    parser.add_argument('--physical',action='store_true');args=parser.parse_args()
    images();folder=smoke.OUT/'app-lifecycle';folder.mkdir(exist_ok=True)
    text=folder/'note.txt';text.write_text('Lifecycle document\n'*1000)
    archive=folder/'archive.zip'
    with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED) as z:
        for i in range(1000):z.writestr(f'item-{i:04d}.txt','Lifecycle data\n'*20)
    music=folder/'music.mp3'
    if not music.exists():music.write_bytes(encode(48000,2,30))
    assert (VIDEO/'lifecycle.mp4').exists(),'Run qemu_playback_memory_test.py first to prepare its original clip'
    files={'/home/lifecycle/image.png':IMAGES/'blue.png','/home/lifecycle/note.txt':text,
           '/home/lifecycle/archive.zip':archive,'/home/lifecycle/music.mp3':music,
           '/home/lifecycle/video.mp4':VIDEO/'lifecycle.mp4'}
    syscall_source=(smoke.ROOT/'src/core/syscall.h').read_text()
    launch_call=int(re.search(r'#define SYS_LAUNCH (\d+)',syscall_source)[1])
    document_call=int(re.search(r'#define SYS_OPEN_WITH (\d+)',syscall_source)[1])
    for name,title,document in CASES:
        path=('/share/system/extract.wiz' if name=='extract' else
              '/share/samples/bundle_demo.wiz' if name=='bundle_demo' else '/bin/'+name+'.wiz')
        if document and not document.startswith('/'):document='/home/lifecycle/'+document
        src=folder/(name+'.c');obj=src.with_suffix('.o');elf=src.with_suffix('.elf')
        launch=('call('+str(document_call)+',(long)'+json.dumps(path)+',(long)'+json.dumps(document)+',0)' if document else
                'call('+str(launch_call)+',(long)'+json.dumps(path)+',1,0)')
        src.write_text('static long call(long n,long a,long b,long c){long r;__asm__ volatile("syscall":"=a"(r):"a"(n),"D"(a),"S"(b),"d"(c):"rcx","r11","memory");return r;}\n'
                       'void _start(){long p='+launch+';call(60,p>0?0:1,0,0);for(;;){}}\n')
        subprocess.run(['clang','-target','x86_64-elf','-ffreestanding','-fno-stack-protector','-fno-pie','-mno-red-zone','-c',str(src),'-o',str(obj)],check=True)
        subprocess.run(['ld.lld','-nostdlib','-Ttext=0x400000','-o',str(elf),str(obj)],check=True)
        files['/home/lifecycle/'+name+'.elf']=elf
    seed_image('app-lifecycle-test',files)
    temporary=tempfile.TemporaryDirectory(prefix='wyzar-app-physical-') if args.physical else None
    backing=Path(temporary.name)/'ram' if temporary else None
    extra=('-object',f'memory-backend-file,id=diagmem,size=512M,mem-path={backing},share=on','-machine','memory-backend=diagmem') if backing else ()
    q=smoke.Qemu(resolution=(1920,1080),extra_args=('-smp','2','-audiodev','none,id=audio','-device','intel-hda','-device','hda-duplex,audiodev=audio,cad=2')+extra)
    try:
        boot(q,'app-lifecycle-boot');p=MemoryProbe(q);result={'boot':p.stats(),'cycles':[]};warmed=None
        inventory=PhysicalInventory(p,backing) if backing else None
        terminal=DoomProbe(p,'/share/system/console.elf','build/console.elf')
        def terminal_heap():return terminal.read(terminal.symbols['native_app_heap']+8,8)
        if inventory:result['boot_physical']=inventory.snapshot('boot')
        for cycle in range(args.cycles):
            records={}
            for name,title,document in CASES:
                q.type('run /home/lifecycle/'+name+'.elf\n',pause=.3)
                p.wait(lambda:title in p.windows(),title+' launch',60)
                if name!='bundle_demo':
                    executable='/share/system/extract.wiz' if name=='extract' else '/bin/'+name+'.wiz'
                    app=DoomProbe(p,executable,('extract.elf' if name=='extract' else name+'.elf'))
                p.focus(title)
                if name=='settings':
                    _,(x,y,w,h)=p.windows()[title];p.click(x+100,y+142);time.sleep(.5)
                elif name=='notepad':
                    q.monitor('sendkey ctrl-end 70');q.type('audit',pause=0);q.monitor('sendkey ctrl-s 80');time.sleep(.5)
                elif name=='archive_manager':p.wait(lambda:value(app,'row_count',4)>0,'archive rows')
                elif name=='explorer':q.monitor('sendkey ctrl-a 80');time.sleep(.3)
                elif name=='file_search':q.type('item\n',pause=.3)
                elif name=='screenshot':
                    q.monitor('sendkey ctrl-n 80');p.wait(lambda:value(app,'has_picture',1) and not value(app,'preview_pending',1),'capture preview')
                elif name=='music_player':p.wait(lambda:p.number('hda::pcm_owner',4),'music output')
                elif name=='video_player':p.wait(lambda:value(app,'video_frames_presented')>=6,'video playback',60)
                elif name=='doom':p.wait(lambda:value(app,'doom_music_notes')>0,'Doom title/audio',60)
                else:time.sleep(.3)
                opened=p.stats();p.close(title)
                p.wait(lambda:not p.number('hda::pcm_owner',4),'audio cleanup');time.sleep(.3)
                closed=p.stats();assert not closed['retired_windows'] and not closed['retired_surfaces']
                records[name]={'opened':opened,'closed':closed,'terminal_heap':terminal_heap()}
                if inventory:records[name]['physical']=inventory.snapshot(str(cycle+1)+'-'+name)
                print('cycle',cycle+1,name,'closed_mib',round(closed['pmm_used']/1048576,2),'live',closed['heap_live'],flush=True)
                if warmed:
                    assert closed['pmm_used']-warmed['pmm_used']<4*1048576,('app RAM grew after warmup',name,cycle,closed,warmed)
                    assert closed['heap_live']-warmed['heap_live']<256*1024,('app kernel memory accumulated',name,cycle,closed,warmed)
            result['cycles'].append(records)
            if inventory and warmed:
                added,released=inventory.retained(records.values())
                unexpected=added-inventory.owned_pages(terminal.cr3)
                assert not unexpected,('closed apps retained physical pages',sorted(unexpected))
                print('PASS physical ownership: new retained pages belong only to the live launcher Terminal',flush=True)
            if not warmed:warmed=p.stats()
        (smoke.OUT/'app-lifecycle-current.json').write_text(json.dumps(result,indent=2)+'\n')
        print('PASS: all 14 app/console workflows close repeatedly without accumulating RAM beyond bounded shared metadata',flush=True)
    finally:
        try:q.close()
        finally:
            if temporary:temporary.cleanup()
if __name__=='__main__':main()
