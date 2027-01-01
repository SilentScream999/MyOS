"""Play a generated silent AVC signal and check CSP, CORS and scaled frame updates."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import subprocess
import tempfile
import threading
import time

import qemu_browser_test as b
from qemu_browser_session import build
from run_video_tests import encoder


page="""<!doctype html><html><meta charset=utf-8><title>Wyzar | Playback check</title>
<style>body{margin:0;background:#202a45;color:white;font:16px sans-serif}main{margin:28px 44px}h1{font-size:23px;margin:0 0 18px}button{width:120px;height:42px;border:none;background:white;color:#142538;font:16px sans-serif;border-radius:5px;margin-right:8px}
video{width:480px;height:270px;background:#090f20;display:block;margin-top:18px}aside{position:absolute;left:570px;top:135px;font:16px/1.65 sans-serif}b{color:#a2e8e6}p{font-size:14px}</style>
<main><h1>Wyzar Browser &nbsp; / &nbsp; Silent video check</h1>
<button id="play">Play</button><button id="pause">Pause</button><button id="seek">Seek to 7 s</button>
<video id="v" controls muted playsinline preload="none"></video><aside><b>Original test signal</b><br>H.264 &nbsp; 416 × 234 &nbsp; 15 fps<br>14 seconds &nbsp; / &nbsp; No audio<br><br>
<span id="caps"></span><br><span id="what">Ready for a click</span><br><span id="clock"></span></aside>
<p>Local HTTPS fixture &nbsp; · &nbsp; Decoded in the Wyzar page worker</p></main>
<script>
let v=document.getElementById('v'),state=0,frames=0;
function mark(n,s,c){state=n;document.getElementById('what').textContent=s;document.body.style.background='#'+c}
const mp4=v.canPlayType('video/mp4; codecs="avc1.42E01E"'),mse=typeof MediaSource,webm=v.canPlayType('video/webm; codecs="vp9"');
document.getElementById('caps').textContent='MP4 '+mp4+' / MSE '+mse+' / VP9 '+(webm||'no');
if(mp4 && mse==='undefined' && !webm)mark(1,'Ready for a click','20304a');
let frame=(now,meta)=>{if(meta.width===416&&meta.height===234)frames++;
document.getElementById('clock').textContent= v.currentTime.toFixed(1)+' s   ·   '+frames+' frame callbacks';
if(state===2&&frames>2&&v.currentTime>.15)mark(3,'Playing','1b4862');
if(state===6&&v.currentTime>7.3)mark(7,'Resumed','21585b');
if(!v.ended)v.requestVideoFrameCallback(frame)};
v.requestVideoFrameCallback(frame);
document.getElementById('play').onclick=()=>{if(state===1){state=2;v.src='@ORIGIN@/signal.mp4'}else if(state===5)state=6;v.play().catch(()=>mark(9,'Play rejected','922828'))};
document.getElementById('pause').onclick=()=>{v.pause();let t=v.currentTime;setTimeout(()=>{if(v.paused&&Math.abs(v.currentTime-t)<.08)mark(4,'Paused','47416d')},350)};
document.getElementById('seek').onclick=()=>{v.currentTime=7};
v.onseeked=()=>{if(v.paused&&Math.abs(v.currentTime-7)<.2)mark(5,'Seek completed','45587a')};
v.onended=()=>{if(frames>5&&state===7&&v.currentTime>13.7)mark(8,'Playback completed','1f584b')};
v.onerror=()=>mark(9,'Video error '+v.error.code,'922828');
</script></html>"""


class Handler(BaseHTTPRequestHandler):
    def log_message(self,*args):pass
    def do_GET(self):
        self.server.seen.append((self.path,self.headers.get('Cookie') is not None))
        typ='text/html; charset=utf-8'
        policy="default-src 'none'; media-src https:; script-src 'unsafe-inline'; style-src 'unsafe-inline'"
        extra=''
        origin=f'https://10.0.2.2:{self.server.asset_port}'
        if self.path in ('/signal.mp4','/permitted.mp4'):
            typ='video/mp4';data=self.server.signal;policy=''
        elif self.path=='/play':
            data=page.replace('@ORIGIN@',origin).encode()
        elif self.path in ('/blocked','/denied','/permitted'):
            if self.path=='/blocked':policy=policy.replace('media-src https:',"media-src 'none'")
            extra='crossorigin="anonymous"' if self.path!='/blocked' else ''
            name='permitted' if self.path=='/permitted' else 'signal'
            data=f'''<!doctype html><body><video id="video" muted {extra} src="{origin}/{name}.mp4"></video><script>
   video.onerror=()=>document.body.style.background='#{"6d3c47" if self.path=="/blocked" else "61415d"}';
   video.onloadeddata=()=>{{let ctx=document.createElement('canvas').getContext('2d');ctx.drawImage(video,0,0);ctx.getImageData(0,0,1,1);document.body.style.background='#356c58'}}
   </script>'''.encode()
        else:
            self.send_error(404);return
        self.send_response(200)
        self.send_header('Content-Type',typ)
        self.send_header('Content-Length',str(len(data)))
        if policy:self.send_header('Content-Security-Policy',policy)
        if self.path=='/permitted.mp4':self.send_header('Access-Control-Allow-Origin','*')
        self.end_headers();self.wfile.write(data)


def generate(fragmented):
    with tempfile.TemporaryDirectory() as tmp:
        clip = Path(tmp) / 'synthetic.mp4'
        flags = '+frag_keyframe+empty_moov+default_base_moof' if fragmented else '+faststart'
        subprocess.run([encoder(), '-v', 'error', '-f', 'lavfi', '-i', 'testsrc2=size=416x234:rate=15',
                        '-an', '-t', '14', '-c:v', 'libx264', '-preset', 'fast', '-crf', '24',
                        '-profile:v', 'baseline', '-pix_fmt', 'yuv420p', '-g', '15', '-bf', '0',
                        '-movflags', flags, '-threads', '1', str(clip)], check=True)
        data = clip.read_bytes()
    assert b'soun' not in data and b'vide' in data and len(data) < 3000000
    assert not fragmented or data.count(b'moof') >= 10
    return data


def main(tag='browser', fragmented=False):
    segment = '-fragments-' if fragmented else '-av-'
    data = generate(fragmented)
    b.OUT.mkdir(parents=True, exist_ok=True)
    def capture(label):
        return b.shot(q,tag+segment+label)
    def until(label,color,attempts=18):
        for _ in range(attempts):
            time.sleep(.45)
            pix=capture(label)
            if pix.count(bytes.fromhex(color))>110000:return pix
            if pix.count(bytes.fromhex('922828'))>110000:break
        b.key(q,'ctrl-shift-j');time.sleep(.4);capture(label+'-console');b.key(q,'esc')
        b.key(q,'ctrl-i');time.sleep(.4);capture(label+'-network')
        raise AssertionError(label)
    with tempfile.TemporaryDirectory() as tmp,ThreadingHTTPServer(('127.0.0.1',0),Handler) as server,ThreadingHTTPServer(('127.0.0.1',0),Handler) as assets:
        ctx=build(Path(tmp),asset_port=assets.server_port)
        for srv in (server,assets):
            srv.signal=data
            srv.asset_port=assets.server_port;srv.seen=[]
            srv.socket=ctx.wrap_socket(srv.socket,server_side=True)
            threading.Thread(target=srv.serve_forever,daemon=True).start()
        q=b.machine('1536M',monitor_port=47467)
        try:
            b.boot(q)
            def visit(path):b.visit(q,f'10.0.2.2:{server.server_port}/'+path)
            visit('play');until('ready','20304a',35)
            assert not assets.seen,assets.seen
            print('PASS no preload or autoplay, MP4 supported, no MSE or VP9')
            b.click(q,164,224)
            p=until('playing','1b4862',45);time.sleep(.7);q2=capture('later')
            def video(p):return b''.join(p[(1280*y+125)*3:(1280*y+580)*3] for y in range(295,477))
            assert sum(a!=b for a,b in zip(video(p),video(q2)))>2000
            print('PASS explicit click, motion across pictures and video frame callbacks')
            b.click(q,285,224);until('paused','47416d')
            b.click(q,448,224);until('seek','45587a')
            b.click(q,164,224);until('resumed','21585b')
            until('ended','1f584b',36)
            assert assets.seen==[('/signal.mp4',False)],assets.seen
            print('PASS pause, 7 s seek, resume and ended, single anonymous GET')
            visit('blocked');until('blocked','6d3c47',30)
            assert len(assets.seen)==1
            visit('denied');until('denied','61415d',30)
            assert len(assets.seen)==2
            visit('permitted');until('permitted','356c58',30)
            assert assets.seen[-1]==('/permitted.mp4',False) and not any(auth for _,auth in assets.seen)
            print('PASS media CSP before fetch, CORS denial and permission, no cookies')
        finally:
            print(server.seen,assets.seen)
            q.close()


if __name__ == '__main__':
    main()
    main(fragmented=True)
