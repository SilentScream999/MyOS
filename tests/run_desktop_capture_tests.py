"""Sanitized desktop service/app tests and independent PNG decoding."""
from pathlib import Path
import struct,subprocess,zlib
from run_image_tests import fixtures,OUT as IMAGES
ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'.storage-test'
def check_png(path,left,top,width,height):
    data=path.read_bytes();assert data[:8]==b'\x89PNG\r\n\x1a\n'
    at=8;encoded=b''
    while at<len(data):
        size=struct.unpack_from('>I',data,at)[0];tag=data[at+4:at+8];chunk=data[at+8:at+8+size]
        assert zlib.crc32(tag+chunk)==struct.unpack_from('>I',data,at+8+size)[0]
        if tag==b'IHDR':assert struct.unpack('>IIBBBBB',chunk)==(width,height,8,2,0,0,0)
        if tag==b'IDAT':encoded+=chunk
        at+=size+12
        if tag==b'IEND':break
    assert at==len(data)
    raw=zlib.decompress(encoded);assert len(raw)==(width*3+1)*height
    for y in range(height):
        row=bytearray(raw[y*(width*3+1)+1:(y+1)*(width*3+1)]);assert raw[y*(width*3+1)]==1
        for i in range(3,len(row)):row[i]=(row[i]+row[i-3])&255
        for x in range(width):
            value=((x+left)*17+(y+top)*31)&0xffffff
            assert row[x*3:x*3+3]==bytes((value>>16,(value>>8)&255,value&255))
    print('PASS: independent zlib, PNG CRC, Sub-filter and exact RGB pixel checks:',path.name)
def main():
    fixtures();flags=['clang++','-std=c++20','-O2','-g','-no-pie','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I.']
    for name,sources,args in [
        ('desktop-service',['tests/desktop_service_test.cpp'],[]),
        ('snip-selection',['tests/snip_selection_test.cpp'],[]),
        ('png-stream',['tests/png_stream_test.cpp'],[str(OUT)]),
        ('settings-wallpaper',['tests/settings_wallpaper_test.cpp','src/gui/image.cpp'],[str(IMAGES/'blue.png'),str(OUT/'settings-wallpaper.ppm')]),
        ('settings-network',['tests/settings_network_test.cpp','src/gui/image.cpp'],[str(OUT/'settings-network.ppm')]),
        ('settings-about',['tests/settings_about_test.cpp','src/gui/image.cpp'],[str(OUT/'settings-about.ppm')]),
        ('screenshot',['tests/screenshot_test.cpp'],[str(OUT/'screenshot-host.ppm')])]:
        binary=OUT/(name+'-test');subprocess.run(flags+sources+['-o',str(binary)],cwd=ROOT,check=True);subprocess.run([str(binary)]+args,cwd=ROOT,check=True)
    check_png(OUT/'desktop.png',0,0,1920,1080);check_png(OUT/'region.png',17,19,303,209)
if __name__=='__main__':main()
