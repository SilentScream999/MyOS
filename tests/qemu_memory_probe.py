"""Consistent lifecycle accounting in a paused guest; no host image writes."""
from contextlib import contextmanager
import struct,time,mmap
from pathlib import Path
import sys,subprocess
import qemu_storage_smoke as smoke
from audio_service_probe import AudioServiceProbe

def seed_image(label,files):
    sys.path.insert(0,str(smoke.ROOT/'tools'))
    from image_io import copy_sparse
    source=smoke.ROOT/'wyzar-usb.img';smoke.IMAGE=smoke.OUT/(label+'.img');smoke.BOOT_ISO=False
    with source.open('rb') as src,smoke.IMAGE.open('wb') as dst:copy_sparse(src,dst,source.stat().st_size)
    partition=smoke.OUT/(label+'-root.img')
    with smoke.IMAGE.open('rb') as src,partition.open('wb') as dst:
        mbr=src.read(512);start,sectors=struct.unpack_from('<II',mbr,470);src.seek(start*512);copy_sparse(src,dst,sectors*512)
    manifest=smoke.OUT/(label+'-files.txt')
    manifest.write_text('mkdir /home/lifecycle\n'+''.join(f'put {name} {path}\n' for name,path in files.items()))
    subprocess.run([str(smoke.OUT/'ext4-image-tool'),str(partition),str(manifest)],check=True)
    with partition.open('rb') as src,smoke.IMAGE.open('r+b') as dst:dst.seek(start*512);copy_sparse(src,dst,sectors*512)

class PhysicalInventory:
    def __init__(self,probe,backing):self.p=probe;self.backing=backing;self.previous=None
    def snapshot(self,label):
        p=self.p
        with p.paused(),self.backing.open('rb') as src,mmap.mmap(src.fileno(),0,access=mmap.ACCESS_READ) as ram:
            hhdm=p.number('HHDM');head=p.number('pmm_free_head');extent=p.number('pmm_free_extents')
            count=p.number('pmm_region_count',4);current=p.number('pmm_cur_region',4)
            regions=struct.unpack('<'+'Q'*2*count,p.raw(p.symbols['pmm_regions'],count*16));free=set()
            while head:
                phys=head-hhdm;assert phys//4096 not in free;free.add(phys//4096)
                head=struct.unpack_from('<Q',ram,phys)[0]
            while extent:
                phys=extent-hhdm;extent,pages=struct.unpack_from('<QQ',ram,phys)
                for page in range(phys//4096,phys//4096+pages):assert page not in free;free.add(page)
            assert len(free)==p.number('pmm_free_count')
            for i in range(current,count):free.update(range(regions[i*2]//4096,regions[i*2+1]//4096))
            added=sorted(self.previous-free) if self.previous is not None else []
            released=sorted(free-self.previous) if self.previous is not None else []
            result=dict(label=label,allocated_pages=len(ram)//4096-len(free),added=added,released=released,
                samples={hex(page*4096):ram[page*4096:page*4096+128].hex() for page in added[:128]})
            self.previous=free;return result
    def owned_pages(self,cr3):
        with self.p.paused(),self.backing.open('rb') as src,mmap.mmap(src.fileno(),0,access=mmap.ACCESS_READ) as ram:
            owned=set()
            def walk(table,level):
                owned.add(table//4096)
                for i in range(256 if level==4 else 512):
                    item=struct.unpack_from('<Q',ram,table+i*8)[0]
                    if not item&1:continue
                    physical=item&0x000ffffffffff000
                    if level==1:
                        if item&512:owned.add(physical//4096)
                    elif not item&128:walk(physical,level-1)
            walk(cr3&0x000ffffffffff000,4);return owned
    @staticmethod
    def retained(records):
        added=set();released=set()
        for record in records:
            snapshot=record['physical']
            for page in snapshot['added']:
                if page in released:released.remove(page)
                else:added.add(page)
            for page in snapshot['released']:
                if page in added:added.remove(page)
                else:released.add(page)
        return added,released

class MemoryProbe(AudioServiceProbe):
    def __init__(self,q):
        super().__init__(q);self.depth=0
    @contextmanager
    def paused(self):
        if not self.depth:self.q.command('stop')
        self.depth+=1
        try:yield
        finally:
            self.depth-=1
            if not self.depth:self.q.command('cont')
    def raw(self,address,size):
        path=smoke.OUT/'lifecycle-memory-state.bin'
        assert not self.q.monitor(f'memsave 0x{address:x} {size} "{path}"')
        return path.read_bytes()
    def read(self,address,size):
        with self.paused():return int.from_bytes(self.raw(address,size),'little')
    def windows(self):
        with self.paused():
            count=self.number('g_window_count',4);result={}
            for pointer in struct.unpack('<'+'Q'*count,self.raw(self.symbols['g_window_list'],count*8)):
                if pointer:
                    data=self.raw(pointer,352);name=data[4:68].split(b'\0')[0].decode()
                    result[name]=(pointer,struct.unpack_from('<4i',data,324))
            return result
    def stats(self):
        with self.paused():
            n=self.number('pmm_region_count',4);current=self.number('pmm_cur_region',4)
            regions=struct.unpack('<'+'Q'*2*n,self.raw(self.symbols['pmm_regions'],n*16))
            free=self.number('pmm_free_count')*4096+sum(regions[i*2+1]-regions[i*2] for i in range(current,n))
            reserved=available=blocks=0;block=self.number('g_heap_head');chunks={}
            self.live_blocks={}
            def header(address,count=48):
                result=b''
                while len(result)<count:
                    base=address&~65535
                    if base not in chunks:chunks[base]=self.raw(base,65536)
                    n=min(count-len(result),65536-(address-base))
                    result+=chunks[base][address-base:address-base+n];address+=n
                return result
            while block:
                data=header(block);size=struct.unpack_from('<Q',data)[0];reserved+=size
                if data[8]:available+=size-48
                else:self.live_blocks[block]={'bytes':size-48,'sample':header(block+48,min(128,size-48)).hex()}
                block=struct.unpack_from('<Q',data,24)[0];blocks+=1;assert blocks<30000
            return dict(pmm_used=self.number('total_usable_ram')-free,heap_live=self.number('g_heap_bytes_used'),
                heap_reserved=reserved,heap_free=available,heap_blocks=blocks,
                windows=self.number('g_window_count',4),retired_windows=self.number('g_retired_windows'),
                retired_surfaces=self.number('g_retired_surface_count',4),audio_owner=self.number('hda::pcm_owner',4))
    def wait(self,check,label,seconds=40):
        deadline=time.monotonic()+seconds
        while time.monotonic()<deadline:
            value=check()
            if value:return value
            time.sleep(.1)
        raise AssertionError(label+': '+self.q.capture('lifecycle-failure')[-2000:])
    def move(self,x,y):
        for _ in range(120):
            dx=x-self.number('g_mouse_x',4);dy=y-self.number('g_mouse_y',4)
            if not dx and not dy:return
            self.q.monitor(f'mouse_move {max(-90,min(90,dx))} {max(-90,min(90,dy))}');time.sleep(.03)
        raise AssertionError('pointer target')
    def click(self,x,y):
        self.move(x,y);time.sleep(.1);self.q.monitor('mouse_button 1');time.sleep(.08);self.q.monitor('mouse_button 0');time.sleep(.15)
    def focus(self,title):
        _,(x,y,w,h)=self.wait(lambda:self.windows().get(title),title)
        self.click(x+100,y-self.number('g_title_h',4)//2)
    def close(self,title):
        _,(x,y,w,h)=self.windows()[title];bar=self.number('g_title_h',4)
        self.click(x+w-max(2,bar//10)-(bar+8)//2,y-bar//2)
        self.wait(lambda:title not in self.windows(),title+' close');time.sleep(1)
