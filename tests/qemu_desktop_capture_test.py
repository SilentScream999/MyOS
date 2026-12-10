"""Real Settings/Screenshot UI on a disposable USB clone; never a GPU benchmark."""
from pathlib import Path
import argparse,struct,subprocess,sys,tempfile,time,zlib
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from make_usb_image import START,BOOT_SECTORS
from image_io import copy_sparse
from run_image_tests import fixtures,OUT as IMAGES
import qemu_storage_smoke as smoke
from qemu_audio_test import boot
ROOT=Path(__file__).resolve().parents[1]
OFFSET=(START+BOOT_SECTORS)*512
def decode_png(data):
    assert data[:8]==b'\x89PNG\r\n\x1a\n';at=8;compressed=b''
    while at<len(data):
        n=struct.unpack_from('>I',data,at)[0];tag=data[at+4:at+8];body=data[at+8:at+8+n]
        assert zlib.crc32(tag+body)==struct.unpack_from('>I',data,at+8+n)[0]
        if tag==b'IHDR':w,h,depth,color,comp,filt,interlace=struct.unpack('>IIBBBBB',body);assert (depth,color,comp,filt,interlace)==(8,2,0,0,0)
        if tag==b'IDAT':compressed+=body
        at+=n+12
    raw=zlib.decompress(compressed);assert len(raw)==(w*3+1)*h;pixels=bytearray()
    for y in range(h):
        row=bytearray(raw[y*(w*3+1)+1:(y+1)*(w*3+1)]);assert raw[y*(w*3+1)]==1
        for x in range(3,len(row)):row[x]=(row[x]+row[x-3])&255
        pixels+=row
    return w,h,pixels
def main():
    parser=argparse.ArgumentParser();parser.add_argument('image',nargs='?',default=str(ROOT/'wyzar-usb.img'));parser.add_argument('--overlay-only',action='store_true');args=parser.parse_args()
    base=Path(args.image).resolve()
    fixtures();smoke.IMAGE=smoke.OUT/'desktop-capture-test.img';smoke.BOOT_ISO=False
    symbols=subprocess.check_output(['nm','-n','-C',str(ROOT/'wyzar')],text=True).splitlines()
    def address(name):return next(int(s.split()[0],16) for s in symbols if len(s.split())==3 and s.split()[2]==name)
    with tempfile.TemporaryDirectory(prefix='wyzar-desktop-test-') as temporary:
        work=Path(temporary);part=work/'root.img';manifest=work/'manifest';setting=work/'config';setting.write_bytes(b'/share/wall.raw\n')
        with base.open('rb') as src,part.open('wb') as dst:
            src.seek(OFFSET);copy_sparse(src,dst,base.stat().st_size-OFFSET)
        manifest.write_text(f'put /etc/desktop.cfg {setting}\nput /home/wall.png {IMAGES/"blue.png"}\n')
        subprocess.run([str(smoke.OUT/'ext4-image-tool'),str(part),str(manifest)],check=True)
        with base.open('rb') as src,smoke.IMAGE.open('wb') as dst:
            copy_sparse(src,dst,OFFSET)
            with part.open('rb') as p:copy_sparse(p,dst,part.stat().st_size)
        q=smoke.Qemu(resolution=(1280,800),extra_args=('-no-shutdown',))
        def memory(addr,n):
            path=smoke.OUT/'desktop-capture-state.bin';assert not q.monitor(f'memsave 0x{addr:x} {n} "{path}"');return path.read_bytes()
        def windows():
            q.command('stop')
            try:
                count=struct.unpack('<I',memory(address('g_window_count'),4))[0];result={}
                for p in struct.unpack('<'+'Q'*count,memory(address('g_window_list'),count*8)):
                    if not p:continue
                    data=memory(p,344);name=data[4:68].split(b'\0')[0].decode();result[name]=struct.unpack_from('<4i',data,324)
                return result
            finally:q.command('cont')
        def wait_for(predicate,label,seconds=15):
            deadline=time.monotonic()+seconds
            while time.monotonic()<deadline:
                value=predicate()
                if value:return value
                time.sleep(.15)
            raise AssertionError(label+' timed out; '+q.capture('desktop-capture-failure')[-2500:])
        def window(name):return wait_for(lambda:windows().get(name),name)
        def window_id(name):
            q.command('stop')
            try:
                count=struct.unpack('<I',memory(address('g_window_count'),4))[0]
                for p in struct.unpack('<'+'Q'*count,memory(address('g_window_list'),count*8)):
                    if not p:continue
                    data=memory(p,68)
                    if data[4:68].split(b'\0')[0].decode()==name:return struct.unpack_from('<I',data)[0]
                return -1
            finally:q.command('cont')
        def wait_overlay():
            window('Select screenshot region')
            wait_for(lambda:struct.unpack('<I',memory(address('g_focused_win_id'),4))[0]==window_id('Select screenshot region'),'overlay ready')
        def move(x,y):
            for _ in range(70):
                mx=struct.unpack('<i',memory(address('g_mouse_x'),4))[0];my=struct.unpack('<i',memory(address('g_mouse_y'),4))[0]
                if (mx,my)==(x,y):return
                q.monitor(f'mouse_move {max(-90,min(90,x-mx))} {max(-90,min(90,y-my))}');time.sleep(.05)
            raise AssertionError('Pointer did not reach target')
        def click(x,y):move(x,y);q.monitor('mouse_button 1');time.sleep(.08);q.monitor('mouse_button 0');time.sleep(.15)
        def close(name):
            x,y,w,h=window(name);title=struct.unpack('<I',memory(address('g_title_h'),4))[0];click(x+w-12,y-title//2);wait_for(lambda:name not in windows(),name+' close')
        def save(path):
            q.monitor('sendkey ctrl-s 80');window('Save As');q.type(path+'\n',pause=1);wait_for(lambda:'Save As' not in windows(),'save dialog close');time.sleep(5)
        try:
            boot(q,'desktop-capture-boot');q.type('run /bin/settings.wiz\n',pause=1);x,y,w,h=window('Settings')
            click(x+100,y+142);click(x+w-100,y+h-264);window('Open');q.type('/home/wall.png\n',pause=1);wait_for(lambda:'Open' not in windows(),'image selection');time.sleep(.5)
            left=204;mode_width=(w-left-28-48)//4
            click(x+left+18+mode_width+4+20,y+h-160);click(x+w-100,y+h-90)
            wait_for(lambda:memory(address('g_wallpaper_config'),260).startswith(b'/home/wall.png\0'),'wallpaper apply')
            assert struct.unpack_from('<I',memory(address('g_wallpaper_config'),260),256)[0]==1
            q.capture('desktop-wallpaper-applied');close('Settings');q.capture('desktop-capture-before')
            baseline=(smoke.OUT/'desktop-capture-before.ppm').read_bytes().split(b'\n',3)[3]
            assert not q.monitor('sendkey meta_l-v 80');time.sleep(.2)
            assert not q.monitor('sendkey print 80');x,y,w,h=window('Screenshot')
            count=struct.unpack('<I',memory(address('g_window_count'),4))[0]
            assert not q.monitor('sendkey print 80');time.sleep(.5)
            assert struct.unpack('<I',memory(address('g_window_count'),4))[0]==count,'Shortcut launched a duplicate'
            click(x+90,y+34);time.sleep(2)
            q.capture('desktop-screenshot-preview');save('/home/desktop-test.png')
            # Select a region on the frozen preview without stopping desktop rendering.
            pw,ph=569,356;px=x+(w-pw)//2;py=y+76
            move(px+40,py+40);q.monitor('mouse_button 1');time.sleep(.1);move(px+260,py+170);q.monitor('mouse_button 0');time.sleep(.3)
            q.capture('desktop-screenshot-region');save('/home/region-test.png')
            assert not q.monitor('sendkey meta_l-v 80');time.sleep(.2)
            assert not q.monitor('sendkey meta_l-shift-s 80');wait_overlay();move(100,120)
            q.capture('snip-overlay-idle')
            before=(smoke.OUT/'snip-overlay-idle.ppm').read_bytes().split(b'\n',3)[3]
            def cursor_pixel(x,y):return before[(y*1280+x)*3:(y*1280+x)*3+3]
            assert cursor_pixel(100,120)==bytes((248,243,255))
            assert cursor_pixel(92,120)==cursor_pixel(108,120)==cursor_pixel(100,112)==cursor_pixel(100,128)==bytes((248,243,255)),'Selection cursor is not a centered plus'
            q.monitor('mouse_button 1');time.sleep(.1);move(480,360);time.sleep(.3);q.capture('snip-overlay-drag')
            after=(smoke.OUT/'snip-overlay-drag.ppm').read_bytes().split(b'\n',3)[3]
            changed=sum(before[i:i+3]!=after[i:i+3] for i in range(0,len(before),3));assert 0<changed<6000,('Overlay repainted more than outline/cursor',changed)
            def check_outline(mx,my,label):
                move(mx,my)
                left,top=min(100,mx),min(120,my);width,height=abs(mx-100),abs(my-120)
                wait_for(lambda:struct.unpack('<4i',memory(address('g_snip_outline'),16))==(left,top,width,height),'complete selection metadata')
                time.sleep(.2);q.capture('snip-outline-'+label)
                frame=(smoke.OUT/('snip-outline-'+label+'.ppm')).read_bytes().split(b'\n',3)[3]
                for sy in range(800):
                    for sx in range(1280):
                        if any(cx-12<=sx<cx+20 and cy-12<=sy<cy+20 for cx,cy in ((100,120),(mx,my))):continue
                        at=(sy*1280+sx)*3;hint=430<=sx<850 and 16<=sy<54
                        edge=left<=sx<left+width and top<=sy<top+height and (sx<left+2 or sx>=left+width-2 or sy<top+2 or sy>=top+height-2)
                        expected=bytes((231,217,255)) if edge and not hint else before[at:at+3]
                        assert frame[at:at+3]==expected,(label,sx,sy,'incomplete outline or leftover border')
            check_outline(40,60,'reverse');check_outline(110,130,'shrink')
            check_outline(700,30,'hint-crossing');check_outline(480,360,'expand')
            q.monitor('mouse_button 0');wait_for(lambda:'Select screenshot region' not in windows(),'selection accepted')
            save('/home/overlay-test.png');x,y,w,h=window('Screenshot');click(x+380,y+34);save('/home/overlay-full-test.png')
            q.monitor('sendkey meta_l-shift-s 80');wait_overlay();q.monitor('sendkey esc 80');wait_for(lambda:'Select screenshot region' not in windows(),'cancel selection');close('Screenshot')
            q.monitor('sendkey meta_l-shift-s 80');wait_overlay();q.monitor('sendkey esc 80');wait_for(lambda:'Screenshot' not in windows(),'cancel first snip')
            q.type('shutdown\n',pause=1);wait_for(lambda:not q.command('query-status')['running'],'shutdown',20)
        finally:q.close()
        with smoke.IMAGE.open('rb') as src,part.open('wb') as dst:src.seek(OFFSET);copy_sparse(src,dst,smoke.IMAGE.stat().st_size-OFFSET)
        config=subprocess.check_output(['debugfs','-R','cat /etc/desktop.cfg',str(part)],stderr=subprocess.DEVNULL)
        assert config==b'/home/wall.png\nfit\n',config
        for name in ('desktop','region'):
            data=subprocess.check_output(['debugfs','-R',f'cat /home/{name}-test.png',str(part)],stderr=subprocess.DEVNULL)
            (smoke.OUT/f'captured-{name}.png').write_bytes(data);cw,ch,colors=decode_png(data)
            if name=='desktop':
                assert (cw,ch)==(1280,800)
                for sx,sy in ((850,300),(850,450),(900,600)):
                    assert colors[(sy*cw+sx)*3:(sy*cw+sx)*3+3]==baseline[(sy*cw+sx)*3:(sy*cw+sx)*3+3],(sx,sy,'Screenshot captured itself')
            else:assert (cw,ch)==(260*1280//569-40*1280//569,170*800//356-40*800//356),(cw,ch)
        overlay=[]
        for name in ('overlay','overlay-full'):
            data=subprocess.check_output(['debugfs','-R',f'cat /home/{name}-test.png',str(part)],stderr=subprocess.DEVNULL)
            (smoke.OUT/f'captured-{name}.png').write_bytes(data);overlay.append(decode_png(data))
        ow,oh,crop=overlay[0];fw,fh,full=overlay[1];assert (ow,oh,fw,fh)==(380,240,1280,800)
        for y in range(oh):assert crop[y*ow*3:(y+1)*ow*3]==full[((y+120)*fw+100)*3:((y+120)*fw+480)*3]
        assert before[(100*1280+5)*3:(100*1280+5)*3+3]==bytes(c//2 for c in full[(100*1280+5)*3:(100*1280+5)*3+3])
        print(f'PASS: dimmed desktop overlay, {changed} changed pixels during drag, exact undimmed crop, Escape and hidden startup cancellation',flush=True)
        print('PASS: real Settings apply/save, cursor-free desktop and selected-region PNGs, screenshot window excluded, clean shutdown',flush=True)
        if args.overlay_only:return
        q=smoke.Qemu(resolution=(1280,800),extra_args=('-no-shutdown',))
        try:
            boot(q,'desktop-wallpaper-reboot');config=memory(address('g_wallpaper_config'),260)
            assert config.startswith(b'/home/wall.png\0') and struct.unpack_from('<I',config,256)[0]==1
            pointer=struct.unpack('<Q',memory(address('g_wallpaper'),8))[0]
            assert memory(pointer+(100*1280+5)*4,4)==bytes((255,0,0,255))
            print('PASS: saved wallpaper path and Fit mode restored after reboot',flush=True)
            q.type('run /bin/settings.wiz\n',pause=1);x,y,w,h=window('Settings')
            click(x+270,y+h-90)
            wait_for(lambda:memory(address('g_wallpaper_config'),260).startswith(b'/share/wall.raw\0'),'reset to default',25)
            assert struct.unpack_from('<I',memory(address('g_wallpaper_config'),260),256)[0]==2
            close('Settings');q.type('shutdown\n',pause=1);wait_for(lambda:not q.command('query-status')['running'],'reset shutdown',20)
        finally:q.close()
        q=smoke.Qemu(resolution=(1280,800),extra_args=('-no-shutdown',))
        try:
            boot(q,'desktop-default-reset-reboot');config=memory(address('g_wallpaper_config'),260)
            assert config.startswith(b'/share/wall.raw\0') and struct.unpack_from('<I',config,256)[0]==2
            print('PASS: Print Screen / Win+Shift+S reuse one screenshot window; default wallpaper reset persists',flush=True)
        finally:q.close()
if __name__=='__main__':main()
