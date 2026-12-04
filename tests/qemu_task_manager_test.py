"""Real process category metadata, CPU graph UI, and collapsible sections."""
from pathlib import Path
import argparse
import re
import struct
import subprocess
import sys
import time
import qemu_storage_smoke as smoke
from run_explorer_tests import save_png

ROOT=Path(__file__).resolve().parents[1]
parser=argparse.ArgumentParser();parser.add_argument('--ps2',action='store_true');args=parser.parse_args()
sys.path.insert(0,str(ROOT/'tools'))
from image_io import copy_sparse
image=smoke.OUT/'task-manager-test.img';partition=smoke.OUT/'task-manager-partition.img'
with (smoke.OUT/'root.img').open('rb') as source,image.open('wb') as target:
    copy_sparse(source,target,(smoke.OUT/'root.img').stat().st_size)
with image.open('rb') as source,partition.open('wb') as target:
    mbr=source.read(512);start,sectors=struct.unpack_from('<II',mbr,446+16+8)
    source.seek(start*512);copy_sparse(source,target,sectors*512)
obj=smoke.OUT/'process-metadata.o';elf=smoke.OUT/'process-metadata.elf'
subprocess.run(['clang++','-std=c++20','-O0','-ffreestanding','-fno-builtin','-fno-stack-protector','-fno-pic','-fno-pie',
    '-mno-red-zone','-target','x86_64-elf','-I.','-c','tests/process_metadata_probe.cpp','-o',str(obj)],check=True)
subprocess.run(['ld.lld','-nostdlib','-z','max-page-size=0x1000','-Ttext=0x400000','-o',str(elf),str(obj)],check=True)
manifest=smoke.OUT/'process-metadata-files.txt';manifest.write_text(f'put /bin/process-metadata.elf {elf}\n')
subprocess.run([str(smoke.OUT/'ext4-image-tool'),str(partition),str(manifest)],check=True)
with image.open('r+b') as target,partition.open('rb') as source:
    target.seek(start*512);copy_sparse(source,target,sectors*512)
symbols=subprocess.check_output(['nm','-n','-C',str(ROOT/'wyzar')],text=True).splitlines()
def address(name):return next(int(l.split()[0],16) for l in symbols if l.split()[-1]==name)
glyphs=re.findall(r'\{((?:\s*0x[0-9A-Fa-f]+,?){8})\s*\}',
                  (ROOT/'src/gui/font8x8_basic.h').read_text())
characters={tuple(int(n,16) for n in re.findall(r'0x[0-9A-Fa-f]+',glyph)):chr(i)
            for i,glyph in enumerate(glyphs) if 32<=i<127}
smoke.IMAGE=image;smoke.BOOT_ISO=True
q=smoke.Qemu(resolution=(1280,800),input_devices=not args.ps2,
    extra_args=('-device','usb-mouse') if args.ps2 else ())
try:
    def memory(p,n):
        path=smoke.OUT/'task-manager-state.bin';assert not q.monitor(f'memsave 0x{p:x} {n} "{path}"');return path.read_bytes()
    def value(name,n=4):return int.from_bytes(memory(address(name),n),'little')
    def terminal_window():
        count=value('g_window_count')
        for (pointer,) in struct.iter_unpack('<Q',memory(address('g_window_list'),count*8)):
            window=memory(pointer,384)
            if window[4:68].split(b'\0')[0]==b'Terminal':return window
        return None
    def terminal():
        window=terminal_window()
        if window is None:return ''
        _,_,width,height=struct.unpack_from('<iiii',window,324)
        pixels=memory(struct.unpack_from('<Q',window,344)[0],width*height*4)
        lines=[]
        for y in range(height//10):
            line=''
            for x in range(width//8):
                glyph=tuple(sum((struct.unpack_from('<I',pixels,((y*10+gy)*width+x*8+gx)*4)[0]
                                 !=0xff0a0a14)<<gx for gx in range(8)) for gy in range(8))
                line+=characters.get(glyph,'?')
            lines.append(line.rstrip())
        return '\n'.join(lines).rstrip()
    def capture(label):
        q.capture(label);save_png(smoke.OUT/(label+'.ppm'),smoke.OUT/(label+'.png'))
        raw=(smoke.OUT/(label+'.ppm')).read_bytes();return raw.split(b'\n',3)[3]
    def move(x,y):
        for _ in range(60):
            dx=x-value('g_mouse_x');dy=y-value('g_mouse_y')
            if not dx and not dy:return
            q.monitor(f'mouse_move {max(-80,min(80,dx))} {max(-80,min(80,dy))}');time.sleep(.05)
        raise AssertionError('Pointer target not reached')
    def click(x,y):
        move(x,y);q.monitor('mouse_button 1');time.sleep(.15);q.monitor('mouse_button 0');time.sleep(.4)
    def wait_for(condition,message):
        deadline=time.monotonic()+10
        while time.monotonic()<deadline:
            if condition():return
            time.sleep(.1)
        capture('task-manager-failed')
        raise AssertionError(message+': '+terminal()[-2000:])
    for _ in range(120):
        time.sleep(.5)
        try:log=q.capture('task-manager-boot')
        except AssertionError:continue
        if '[wm] Shell task started inside WM frame.' in log:break
    else:raise AssertionError('boot timeout')
    wait_for(lambda:'wyzar:/>' in terminal(),'Userspace terminal did not become ready')
    q.type('\n',pause=.5)
    q.type('run /bin/task_manager.wiz\n',pause=1)
    window=terminal_window();x,y,width,_=struct.unpack_from('<iiii',window,324)
    # Task Manager covers the terminal title. Its exposed right client edge
    # remains clickable; verify focus before sending the metadata command.
    click(x+width-12,y+12)
    wait_for(lambda:value('g_focused_win_id')==struct.unpack_from('<I',window)[0],
             'Could not focus the terminal behind Task Manager')
    q.type('run /bin/process-metadata.elf\n',pause=1)
    wait_for(lambda:'[process metadata] passed' in terminal(),'Process metadata probe did not pass')
    time.sleep(2);click(200,130);capture('task-manager-programs')
    click(200,204) # Programs header: window client y=100 plus table y=94.
    raw=capture('task-manager-collapsed')
    assert raw[(229*1280+150)*3:(229*1280+150)*3+3]==bytes.fromhex('292438')
    click(200,204);raw=capture('task-manager-expanded')
    assert raw[(229*1280+150)*3:(229*1280+150)*3+3]==bytes.fromhex('201d2d')
    assert value('g_kernel_cpu_until_tick',8)==0,'Process view unexpectedly enabled kernel profiling'
    def pixel(raw,x,y):return raw[(y*1280+x)*3:(y*1280+x)*3+3]
    click(303,128)
    raw=capture('task-manager-performance-cpu')
    assert pixel(raw,149,184)==bytes.fromhex('c6a6f4'),'CPU Performance card not selected'
    click(167,252)
    raw=capture('task-manager-performance-gpu')
    assert pixel(raw,149,249)==bytes.fromhex('68f1dc'),'GPU Performance card not selected'
    click(208,128)
    # Global shortcut reuses a running instance and restores it from minimized.
    manager_id=value('g_focused_win_id');window_count=value('g_window_count');text=terminal()
    title=value('g_title_h');pad=max(2,title//10);button_width=title+8
    click(900-pad-3*button_width-4+button_width//2,100-title//2)
    assert value('g_desktop_shortcut_hook',8)!=0
    result=q.monitor('sendkey ctrl-shift-esc');assert not result,result
    wait_for(lambda:value('g_focused_win_id')==manager_id,'Shortcut did not restore/focus Task Manager')
    capture('task-manager-shortcut-restore')
    assert value('g_window_count')==window_count and value('g_focused_win_id')==manager_id
    wait_for(lambda:value('g_kbd_modifiers')==0,'Shortcut left Ctrl/Shift modifiers stuck')
    assert terminal()==text,'Shortcut leaked Escape into the shared shell'
    # Close it, then launch globally from the unfocused desktop. Held keys must
    # not queue new instances, and the desktop launch must focus its first window.
    click(900-pad-button_width//2,100-title//2)
    wait_for(lambda:value('g_window_count')==window_count-1,'Task Manager did not close')
    click(30,120);result=q.monitor('sendkey ctrl-shift-esc 1200');assert not result,result
    wait_for(lambda:value('g_window_count')==window_count,'Global shortcut did not launch Task Manager')
    wait_for(lambda:value('g_focused_win_id') not in (manager_id,0xffffffff),'Shortcut launch did not focus its window')
    time.sleep(2)
    wait_for(lambda:value('g_kbd_modifiers')==0,'Held shortcut modifiers did not release')
    assert value('g_window_count')==window_count
    assert value('g_focused_win_id') not in (manager_id,0xffffffff)
    capture('task-manager-shortcut')
    assert 'KERNEL PANIC' not in q.capture('task-manager-passed')
    print('Task Manager QEMU passed: categories/metadata, section controls, Ctrl+Shift+Esc launch/restore/focus, no held-key duplicates or shell leakage.',flush=True)
finally:q.close()
