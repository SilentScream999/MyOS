#!/usr/bin/env python3
"""Image refresh retains saved time settings; fresh creation discards them."""
from pathlib import Path
import struct
import subprocess

ROOT=Path(__file__).resolve().parents[1];OUT=ROOT/'.storage-test'

def main():
    OUT.mkdir(exist_ok=True);image=OUT/'time-profile-preservation.img';volume=OUT/'time-profile-preservation-root.img'
    assert image.resolve().parent==OUT.resolve() and not image.is_symlink()
    def build(mode):subprocess.run(['python3','tools/make_usb_image.py','--output',str(image),'--root-mib','192',mode],check=True,stdout=subprocess.DEVNULL)
    def extract():
        with image.open('rb') as source:
            mbr=source.read(512);start,count=struct.unpack_from('<II',mbr,446+16+8);source.seek(start*512);volume.write_bytes(source.read(count*512))
        return start
    def debug(command):return subprocess.run(['debugfs','-R',command,str(volume)],check=True,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
    def missing(path):
        result=debug('stat '+path);assert b'File not found' in result.stderr and b'Inode:' not in result.stdout
    build('--fresh');extract();missing('/etc/time.cfg')
    profile=OUT/'time-profile-fixture.txt';profile.write_bytes(b'WYZAR_TIME_V1\noffset_minutes=360\nconfirmed=1\n')
    start=extract()
    subprocess.run(['debugfs','-w','-R',f'write {profile} /etc/time.cfg',str(volume)],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
    with image.open('r+b') as target:target.seek(start*512);target.write(volume.read_bytes())
    build('--update-boot');extract();assert debug('cat /etc/time.cfg').stdout==profile.read_bytes()
    build('--fresh');extract();missing('/etc/time.cfg')
    print('PASS: fresh image starts unconfirmed, normal refresh preserves the saved RTC correction/confirmation, FRESH resets them')

if __name__=='__main__':main()
