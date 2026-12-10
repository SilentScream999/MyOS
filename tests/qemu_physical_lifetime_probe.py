"""Diagnose residual physical-page ownership across a short editor workflow."""
import argparse,json,mmap,struct,time,tempfile
from pathlib import Path
import qemu_storage_smoke as smoke
from qemu_audio_test import boot
from qemu_memory_probe import MemoryProbe,seed_image

def main():
    parser=argparse.ArgumentParser();parser.add_argument('--document-launch',action='store_true');args=parser.parse_args()
    text=smoke.OUT/'physical-lifetime-note.txt';text.write_text('Physical lifetime probe\n'*1000)
    files={'/home/lifecycle/note.txt':text}
    if args.document_launch:files['/home/lifecycle/notepad.elf']=smoke.OUT/'app-lifecycle/notepad.elf'
    seed_image('physical-lifetime-test',files)
    temporary=tempfile.TemporaryDirectory(prefix='wyzar-physical-lifetime-');backing=Path(temporary.name)/'ram'
    q=smoke.Qemu(resolution=(1920,1080),extra_args=('-smp','2','-object',
        f'memory-backend-file,id=diagmem,size=512M,mem-path={backing},share=on','-numa','node,memdev=diagmem'))
    q.sock.settimeout(120)
    try:
        boot(q,'physical-lifetime-boot');p=MemoryProbe(q);previous=None;records=[]
        def inventory(label):
            nonlocal previous
            with p.paused():
                hhdm=p.number('HHDM');head=p.number('pmm_free_head');extent=p.number('pmm_free_extents')
                current=p.number('pmm_cur_region',4);count=p.number('pmm_region_count',4)
                regions=struct.unpack('<'+'Q'*2*count,p.raw(p.symbols['pmm_regions'],count*16))
                free_count=p.number('pmm_free_count')
                # The low 512 MiB PC RAM backend maps physical offsets directly.
                # Read its shared pages while stopped instead of copying RAM.
                with backing.open('rb') as src,mmap.mmap(src.fileno(),0,access=mmap.ACCESS_READ) as ram:
                    def read_physical(address,size):
                        return ram[address:address+size]
                    free=set();nodes=0
                    while head:
                        phys=head-hhdm;assert phys//4096 not in free;free.add(phys//4096)
                        head=struct.unpack('<Q',read_physical(phys,8))[0];nodes+=1;assert nodes<131072
                    while extent:
                        phys=extent-hhdm;extent,pages=struct.unpack('<QQ',read_physical(phys,16))
                        for page in range(phys//4096,phys//4096+pages):assert page not in free;free.add(page)
                    assert len(free)==free_count,('PMM counter mismatch',len(free),free_count)
                    for i in range(current,count):free.update(range(regions[i*2]//4096,regions[i*2+1]//4096))
                    added=sorted(previous-free) if previous is not None else []
                    released=sorted(free-previous) if previous is not None else []
                    record=dict(label=label,allocated_pages=131072-len(free),added=added,released=released,
                                samples={hex(page*4096):read_physical(page*4096,128).hex() for page in added[:128]})
                previous=free;records.append(record);print(label,json.dumps(record),flush=True)
        inventory('boot')
        for cycle in range(3):
            if args.document_launch:q.type('run /home/lifecycle/notepad.elf\n',pause=.3);p.focus('Notepad')
            else:
                q.type('run /bin/notepad.wiz\n',pause=.3)
                p.focus('Notepad');q.monitor('sendkey ctrl-o 80');p.wait(lambda:'Open' in p.windows(),'picker')
                q.type('/home/lifecycle/note.txt\n',pause=.3);p.wait(lambda:'Open' not in p.windows(),'loaded')
            q.monitor('sendkey ctrl-end 80');q.type('probe',pause=0);q.monitor('sendkey ctrl-s 80');time.sleep(.3)
            p.close('Notepad');time.sleep(1);inventory('close-'+str(cycle+1))
        time.sleep(5);inventory('idle')
        (smoke.OUT/'physical-lifetime-current.json').write_text(json.dumps(records,indent=2)+'\n')
    finally:
        try:q.close()
        finally:temporary.cleanup()
if __name__=='__main__':main()
