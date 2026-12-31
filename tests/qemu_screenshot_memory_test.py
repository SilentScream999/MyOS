#!/usr/bin/env python3
"""Region capture/close ownership and heap accounting on a private USB clone."""
import argparse,json,struct,sys,time
from pathlib import Path
import qemu_storage_smoke as smoke
from qemu_audio_test import boot
from audio_service_probe import AudioServiceProbe
from qemu_doom_test import DoomProbe
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from image_io import copy_sparse
def main():
    parser=argparse.ArgumentParser();parser.add_argument('--observe',action='store_true')
    parser.add_argument('--cycles',type=int,default=3);args=parser.parse_args();assert args.cycles>0
    smoke.OUT.mkdir(exist_ok=True);source=smoke.ROOT/'wyzar-usb.img'
    smoke.IMAGE=smoke.OUT/'screenshot-memory-test.img';smoke.BOOT_ISO=False
    with source.open('rb') as src,smoke.IMAGE.open('wb') as dst:copy_sparse(src,dst,source.stat().st_size)
    q=smoke.Qemu(resolution=(1920,1080))
    try:
        boot(q,'screenshot-memory-boot');time.sleep(2);p=AudioServiceProbe(q)
        def raw(address,size):
            path=smoke.OUT/'screenshot-memory-state.bin';assert not q.monitor(f'memsave 0x{address:x} {size} "{path}"')
            return path.read_bytes()
        def number(name,size=8):return int.from_bytes(raw(p.symbols[name],size),'little')
        def windows():
            q.command('stop')
            try:
                n=number('g_window_count',4);result={}
                for pointer in struct.unpack('<'+'Q'*n,raw(p.symbols['g_window_list'],n*8)):
                    if pointer:
                        data=raw(pointer,344);result[data[4:68].split(b'\0')[0].decode()]=struct.unpack_from('<4i',data,324)
                return result
            finally:q.command('cont')
        def wait(check,label):
            deadline=time.monotonic()+25
            while time.monotonic()<deadline:
                value=check()
                if value:return value
                time.sleep(.1)
            raise AssertionError(label+': '+q.capture('screenshot-memory-failure')[-1500:])
        def move(x,y):
            for _ in range(100):
                dx=x-p.number('g_mouse_x',4);dy=y-p.number('g_mouse_y',4)
                if not dx and not dy:return
                q.monitor(f'mouse_move {max(-90,min(90,dx))} {max(-90,min(90,dy))}');time.sleep(.05)
            raise AssertionError('pointer target')
        def stats():
            q.command('stop')
            try:
                n=number('pmm_region_count',4);current=number('pmm_cur_region',4)
                regions=struct.unpack('<'+'Q'*2*n,raw(p.symbols['pmm_regions'],n*16))
                free=number('pmm_free_count')*4096+sum(regions[2*i+1]-regions[2*i] for i in range(current,n))
                reserved=available=0;block=number('g_heap_head');blocks=0
                while block:
                    data=raw(block,48);size=struct.unpack_from('<Q',data)[0];reserved+=size
                    if data[8]:available+=size-48
                    block=struct.unpack_from('<Q',data,24)[0];blocks+=1;assert blocks<30000
                capture=raw(p.symbols['g_desktop_capture'],56)
                return dict(pmm_used=number('total_usable_ram')-free,heap_reserved=reserved,
                    heap_free=available,heap_live=number('g_heap_bytes_used'),
                    capture_owner=struct.unpack_from('<I',capture)[0],capture_allocation=struct.unpack_from('<Q',capture,8)[0],
                    capture_state=struct.unpack_from('<I',capture,24)[0],capture_pinned=bool(capture[28]),
                    capture_pages=struct.unpack_from('<Q',capture,48)[0],
                    retired_windows=number('g_retired_windows'),retired_surfaces=number('g_retired_surface_count',4))
            finally:q.command('cont')
        def click(x,y):
            move(x,y);time.sleep(.15);q.monitor('mouse_button 1');time.sleep(.08);q.monitor('mouse_button 0')
        def preview_ready(app):
            return not app.value('namespace)::preview_pending',1) and app.value('namespace)::has_picture',1)
        def check_preview(app):
            wait(lambda:preview_ready(app),'resized preview ready');time.sleep(.25)
            q.command('stop')
            saved_read=p.read
            p.read=lambda address,size:int.from_bytes(raw(address,size),'little')
            try:
                address=app.symbols['namespace)::surface'];canvas=app.read(address,8)
                w=app.read(address+8,4);h=app.read(address+12,4)
                rw=w-40;rh=h-164
                if rw*1080<rh*1920:rh=rw*1080//1920
                else:rw=rh*1920//1080
                left=(w-rw)//2;top=76+(h-164-rh)//2
                source=app.read(app.symbols['namespace)::pixels'],8)
                cache=app.read(app.symbols['namespace)::preview_pixels'],8)
                for nx,ny in ((3,1),(1,3),(3,3)):
                    x=rw*nx//4;y=rh*ny//4
                    expected=app.read(source+((y*1080//rh)*1920+x*1920//rw)*4,4)|0xff000000
                    assert app.read(cache+(y*rw+x)*4,4)==expected,'preview resampling'
                    assert app.read(canvas+((top+y)*w+left+x)*4,4)==expected,'preview was not drawn at resized dimensions'
                return (rw,rh)
            finally:p.read=saved_read;q.command('cont')
        result={'boot':stats(),'cycles':[]}
        print('boot',json.dumps(result['boot']),flush=True)
        for cycle in range(args.cycles):
            q.monitor('sendkey meta_l-shift-s 80');wait(lambda:windows().get('Select screenshot region'),'overlay')
            move(100,130);q.monitor('mouse_button 1');time.sleep(.1);move(500,360);q.monitor('mouse_button 0')
            wait(lambda:'Select screenshot region' not in windows() and windows().get('Screenshot'),'selection')
            time.sleep(.5);selected=stats()
            app=DoomProbe(p,'/bin/screenshot.wiz','screenshot.elf');small=check_preview(app)
            x,y,w,h=windows()['Screenshot'];title=p.number('g_title_h',4)
            click(x+w-max(2,title//10)-(title+8)*3//2,y-title//2)
            wait(lambda:windows().get('Screenshot',(0,0,0,0))[2]>w,'maximize')
            wait(lambda:app.read(app.symbols['namespace)::surface']+8,4)>w,'native maximize resize')
            large=check_preview(app);assert large[0]>720 and large[1]>400 and large[0]>small[0]
            maximized=stats();q.capture('screenshot-memory-maximized')
            x,y,mw,mh=windows()['Screenshot'];click(x+mw-max(2,title//10)-(title+8)*3//2,y-title//2)
            wait(lambda:windows().get('Screenshot',(0,0,0,0))[2]==w,'restore')
            wait(lambda:app.read(app.symbols['namespace)::surface']+8,4)==w,'native restore resize')
            assert check_preview(app)==small
            x,y,w,h=windows()['Screenshot'];title=p.number('g_title_h',4)
            move(x+w-max(2,title//10)-(title+8)//2,y-title//2)
            q.monitor('mouse_button 1');time.sleep(.08);q.monitor('mouse_button 0')
            wait(lambda:app.read(app.symbols['namespace)::confirm_loss'],1),'unsaved capture prompt')
            q.capture('screenshot-unsaved')
            click(x+w//2+80,y+h//2+52)  # Discard
            wait(lambda:'Screenshot' not in windows(),'close');time.sleep(2);closed=stats()
            assert not any(closed[key] for key in ('capture_owner','capture_allocation','capture_state','capture_pinned','capture_pages','retired_windows','retired_surfaces'))
            result['cycles'].append({'selected':selected,'maximized':maximized,'closed':closed,
                                     'preview_small':small,'preview_maximized':large})
            print('cycle',cycle+1,json.dumps(result['cycles'][-1]),flush=True)
        (smoke.OUT/'screenshot-memory-current.json').write_text(json.dumps(result,indent=2)+'\n')
        if not args.observe:
            for cycle in result['cycles']:
                assert cycle['closed']['heap_live']-result['boot']['heap_live']<512*1024,('retained live image',cycle['closed'])
            assert result['cycles'][-1]['closed']['pmm_used']-result['boot']['pmm_used']<4*1048576,('retained screenshot RAM',result)
            assert result['cycles'][-1]['closed']['pmm_used']-result['cycles'][0]['closed']['pmm_used']<512*1024,('capture/close growth',result)
        print('OBSERVED: capture ownership released; idle heap recorded' if args.observe else
              'PASS: region capture/close releases ownership and leaves bounded idle heap',flush=True)
    finally:q.close()
if __name__=='__main__':main()
