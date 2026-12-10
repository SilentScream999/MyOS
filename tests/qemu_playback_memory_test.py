"""Repeated close DURING real playback, private 1080p USB clone with audio."""
import argparse,json,struct,subprocess,sys,time
from pathlib import Path
import qemu_storage_smoke as smoke
from qemu_audio_test import boot
from qemu_doom_test import DoomProbe
from qemu_memory_probe import MemoryProbe
from run_video_tests import fixtures,OUT,encoder
sys.path.insert(0,str(smoke.ROOT/'tools'))
from image_io import copy_sparse

def main():
    parser=argparse.ArgumentParser();parser.add_argument('--observe',action='store_true')
    parser.add_argument('--cycles',type=int,default=4);args=parser.parse_args()
    fixtures();clip=OUT/'lifecycle.mp4'
    if not clip.exists():subprocess.run([encoder(),'-v','error','-y','-stream_loop','19','-i',str(OUT/'720.mp4'),'-t','60','-c','copy',str(clip)],check=True)
    source=smoke.ROOT/'wyzar-usb.img';smoke.IMAGE=smoke.OUT/'playback-memory-test.img';smoke.BOOT_ISO=False
    with source.open('rb') as src,smoke.IMAGE.open('wb') as dst:copy_sparse(src,dst,source.stat().st_size)
    partition=smoke.OUT/'playback-memory-root.img'
    with smoke.IMAGE.open('rb') as src,partition.open('wb') as dst:
        mbr=src.read(512);start,sectors=struct.unpack_from('<II',mbr,470);src.seek(start*512);copy_sparse(src,dst,sectors*512)
    manifest=smoke.OUT/'playback-memory-files.txt';manifest.write_text(f'put /home/lifecycle.mp4 {clip}\n')
    subprocess.run([str(smoke.OUT/'ext4-image-tool'),str(partition),str(manifest)],check=True)
    with partition.open('rb') as src,smoke.IMAGE.open('r+b') as dst:dst.seek(start*512);copy_sparse(src,dst,sectors*512)
    q=smoke.Qemu(resolution=(1920,1080),extra_args=('-smp','2','-audiodev','none,id=audio','-device','intel-hda','-device','hda-duplex,audiodev=audio,cad=2'))
    try:
        boot(q,'playback-memory-boot');p=MemoryProbe(q);result={'boot':p.stats(),'cycles':[]}
        print('boot',json.dumps(result['boot']),flush=True)
        previous_blocks={}
        for cycle in range(args.cycles):
            q.type('run /bin/video_player.wiz\n',pause=1);p.focus('Video Player')
            app=DoomProbe(p,'/bin/video_player.wiz','video_player.elf')
            q.monitor('sendkey ctrl-o 80');p.wait(lambda:'Open' in p.windows(),'open dialog')
            q.type('/home/lifecycle.mp4\n',pause=0)
            p.wait(lambda:app.value('video_frames_presented')>=8,'playback frames',60)
            playing=p.stats()
            with p.paused():
                assert not app.value('paused',1) and not app.value('video_eof',1),'test must close during playback'
                assert p.number('hda::pcm_owner',4),'playback did not open audio'
                frames=app.value('video_frames_presented');heap=app.value('heap_committed')
            p.close('Video Player');p.wait(lambda:not p.number('hda::pcm_owner',4),'audio close');time.sleep(1)
            closed=p.stats();added=[dict(address=hex(address),**block) for address,block in p.live_blocks.items()
                                  if previous_blocks and address not in previous_blocks]
            previous_blocks=dict(p.live_blocks)
            result['cycles'].append(dict(playing=playing,closed=closed,frames=frames,private_heap=heap,new_live_blocks=added))
            print('cycle',cycle+1,json.dumps(result['cycles'][-1]),flush=True)
        (smoke.OUT/'playback-memory-current.json').write_text(json.dumps(result,indent=2)+'\n')
        if not args.observe:
            baseline=result['cycles'][0]['closed']
            for cycle in result['cycles']:
                assert cycle['closed']['heap_live']-baseline['heap_live']<256*1024,('live kernel allocation leak',result)
                assert cycle['closed']['pmm_used']-baseline['pmm_used']<1024*1024,('repeated playback RAM growth',result)
                assert not cycle['closed']['retired_windows'] and not cycle['closed']['retired_surfaces']
        print('OBSERVED playback/close accounting' if args.observe else 'PASS: repeated active video/audio close has bounded RAM and no retained owners',flush=True)
    finally:q.close()
if __name__=='__main__':main()
