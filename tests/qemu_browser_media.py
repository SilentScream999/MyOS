"""Exercise real HTML media, input, origin rules and PCM output in QEMU."""
from array import array
from http.server import BaseHTTPRequestHandler,ThreadingHTTPServer
from pathlib import Path
import math
import ssl
import sys
import tempfile
import threading
import time
import wave
import qemu_browser_test as browser
from qemu_browser_session import build
from qemu_browser_webcore import wait_page
from run_browser_media_tests import fixtures,OUT

class Site(BaseHTTPRequestHandler):
    def do_GET(self):
        self.server.requests.append((self.path,self.headers.get('Cookie')))
        media={'/clip.mp4':('video/mp4','clip.mp4'),'/tone.m4a':('audio/mp4','tone.m4a'),
               '/tone.mp3':('audio/mpeg','tone.mp3'),'/tone.wav':('audio/wav','tone.wav'),'/cors.mp4':('video/mp4','clip.mp4')}
        policy=None
        if self.path in media:
            mime,name=media[self.path];body=(OUT/name).read_bytes()
        else:
            mime='text/html'
            origin=f'https://10.0.2.2:{self.server.asset_port}'
            style='<style>body{margin:0;background:#294b63}button{position:absolute;top:20px;width:140px;height:50px}video{position:absolute;left:20px;top:100px;width:320px;height:180px}</style>'
            if self.path=='/media-video':
                policy="default-src 'none'; media-src https:; script-src 'unsafe-inline'; style-src 'unsafe-inline'"
                body=f'''<!doctype html>{style}<body>
                <button style="left:20px" onclick="v.pause();let held=v.currentTime;setTimeout(()=>{{if(v.paused&&Math.abs(v.currentTime-held)<.08)document.body.style.background='#77432d'}},350)">Pause</button>
                <button style="left:180px" onclick="v.currentTime=1">Seek</button>
                <button style="left:340px" onclick="v.play()">Play</button>
                <video id="v" muted autoplay loop controls src="{origin}/clip.mp4"></video><script>
                console.log('Media element '+v.constructor.name+' play='+typeof v.play+' frame='+typeof v.requestVideoFrameCallback);let sought=false,verified=false,framed=false,audible=false,cycles=0,previous=0;
                setInterval(()=>console.log('media t='+v.currentTime.toFixed(2)+' paused='+v.paused+' muted='+v.muted+' seeking='+v.seeking+' loops='+cycles),1000);
                v.onvolumechange=()=>{{audible=!v.muted}};
                v.requestVideoFrameCallback((time,frame)=>{{if(frame.width!==160||frame.height!==90||frame.presentedFrames<1)throw Error('Video frame metadata');framed=true}});
                if(!v.canPlayType('video/mp4; codecs="avc1.42E01E, mp4a.40.2"')||v.canPlayType('video/mp4; codecs="hvc1.1.6.L93.B0"'))throw Error('Wrong media capability');
                v.onseeked=()=>{{if(v.currentTime<.1)++cycles;if(v.paused){{sought=true;document.body.style.background='#395e41'}}}};
                v.onerror=()=>{{document.body.style.background='#aa1100';console.error('Video failed',v.error?.code)}};
                v.ontimeupdate=()=>{{if(v.currentTime<previous-.3)++cycles;previous=v.currentTime;if(v.currentTime>.3&&!v.paused&&framed){{
                    if(v.videoWidth!==160||v.videoHeight!==90)throw Error('Video dimensions');
                    if(!verified){{let c=document.createElement('canvas');c.width=160;c.height=90;let x=c.getContext('2d');x.drawImage(v,0,0);
                        try{{x.getImageData(0,0,1,1);throw Error('Cross-origin video leaked canvas pixels')}}
                        catch(e){{if(e.name!=='SecurityError')throw e}}verified=true;}}
                    document.body.style.background=audible&&cycles>0?'#63527a':sought?'#3a6175':'#2f596e';
                }}}};</script>'''
            elif self.path.startswith('/media-audio-'):
                kind=self.path.rsplit('-',1)[1]
                assert kind in ('m4a','mp3','wav')
                body=f'''<!doctype html>{style}<body>
                <button style="left:20px" onclick="a.play().catch(e=>{{document.body.style.background='#aa1100';console.error(e)}})">Play audio</button>
                <audio id="a" controls style="position:absolute;top:100px;left:20px" src="{origin}/tone.{kind}"></audio><script>
                a.onloadedmetadata=()=>{{if(a.duration<1.5||a.duration>3)throw Error('Audio duration');a.play().then(()=>{{throw Error('Audible media played without a gesture')}}).catch(e=>{{if(e.name!=='NotAllowedError')throw e;document.body.style.background='#365470'}})}};
                let progressed=false;a.ontimeupdate=()=>{{if(a.currentTime>.25&&!a.ended){{progressed=true;document.body.style.background='#456731'}}}};
                a.onended=()=>{{if(progressed&&a.currentTime>1.5)document.body.style.background='#315d47';else throw Error('Audio ended without time progression')}};
                a.onerror=()=>{{document.body.style.background='#aa1100';console.error('Audio failed',a.error?.code)}};
                </script>'''
            elif self.path=='/media-cors-allowed':
                body=f'''<!doctype html>{style}<body><video id="v" crossorigin="anonymous" muted autoplay src="{origin}/cors.mp4"></video><script>
                v.onloadeddata=()=>{{let c=document.createElement('canvas');c.width=160;c.height=90;
                let x=c.getContext('2d');x.drawImage(v,0,0);x.getImageData(0,0,1,1);document.body.style.background='#356c58'}};
                </script>'''
            else:
                assert self.path in ('/media-blocked','/media-cors')
                if self.path=='/media-blocked':policy="media-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'"
                cors='crossorigin="anonymous"' if self.path=='/media-cors' else ''
                body=f'''<!doctype html>{style}<body><video id="v" {cors} src="{origin}/clip.mp4"></video>
                <script>v.onerror=()=>document.body.style.background='#6d3c47'</script>'''
            body=body.encode()
        self.send_response(200);self.send_header('Content-Type',mime)
        self.send_header('Content-Length',str(len(body)))
        if policy:self.send_header('Content-Security-Policy',policy)
        if self.path=='/cors.mp4':self.send_header('Access-Control-Allow-Origin','*')
        self.end_headers();self.wfile.write(body)

def main():
    fixtures()
    output=browser.OUT/'webcore-media-output.wav';output.unlink(missing_ok=True)
    with tempfile.TemporaryDirectory() as temporary,ThreadingHTTPServer(('127.0.0.1',0),Site) as server,ThreadingHTTPServer(('127.0.0.1',0),Site) as assets:
        server.requests=[];assets.requests=[];server.asset_port=assets.server_port;assets.asset_port=assets.server_port
        context=build(Path(temporary),Path(sys.argv[1])/'page.stripped',asset_port=assets.server_port)
        for site in (server,assets):
            site.socket=context.wrap_socket(site.socket,server_side=True)
            threading.Thread(target=site.serve_forever,daemon=True).start()
        q=browser.machine('1536M',browser.OUT/'wyzar-webcore',extra_args=(
            '-audiodev',f'wav,id=audio,path={output},out.frequency=48000,out.channels=2,out.format=s16',
            '-device','intel-hda','-device','hda-duplex,audiodev=audio'))
        try:
            browser.boot(q);browser.key(q,'ctrl-shift-c')
            browser.visit(q,f'10.0.2.2:{server.server_port}/media-video')
            first=wait_page(q,'webcore-media-video','2f596e',70)
            time.sleep(.5);second=browser.shot(q,'webcore-media-video-moving')
            def picture(p):return b''.join(p[(1280*y+88)*3:(1280*y+398)*3] for y in range(240,375))
            assert picture(first)!=picture(second),'Decoded video picture did not change'
            browser.click(q,150,180);wait_page(q,'webcore-media-paused','77432d',25)
            browser.click(q,310,180);wait_page(q,'webcore-media-seek','395e41',25)
            browser.click(q,460,180);wait_page(q,'webcore-media-resumed','3a6175',25)
            assert not any(output.read_bytes()[44:]),'Muted video emitted PCM'
            print('PASS: muted H.264 autoplay, moving pixels, controls, seek, resume, MIME checks and canvas taint',flush=True)
            browser.key(q,'ctrl-shift-f');time.sleep(.3);browser.shot(q,'webcore-media-video-profile');browser.key(q,'esc')
            browser.click(q,370,398);wait_page(q,'webcore-media-video-audible','63527a',35)
            time.sleep(2.5)
            assert output.stat().st_size>10000 and any(output.read_bytes()[44:]), 'Unmuted MP4 did not emit decoded AAC'
            print('PASS: combined H.264/AAC playback from the native unmute control',flush=True)
            for kind in ('m4a','mp3','wav'):
                browser.visit(q,f'10.0.2.2:{server.server_port}/media-audio-'+kind)
                wait_page(q,'webcore-media-'+kind+'-ready','365470',50)
                time.sleep(.5)
                assert browser.shot(q,'webcore-media-'+kind+'-gesture').count(bytes.fromhex('365470'))>180000, 'Audible autoplay started without a gesture'
                browser.click(q,115,250) if kind=='wav' else browser.click(q,150,180)
                wait_page(q,'webcore-media-'+kind+'-ended','315d47',35)
                print('PASS: user-started audio metadata, clock progression and ended event '+kind,flush=True)
            before=len(assets.requests)
            browser.visit(q,f'10.0.2.2:{server.server_port}/media-blocked')
            wait_page(q,'webcore-media-csp','6d3c47',30)
            assert len(assets.requests)==before,'CSP-blocked media reached the network'
            browser.visit(q,f'10.0.2.2:{server.server_port}/media-cors')
            wait_page(q,'webcore-media-cors','6d3c47',35)
            browser.visit(q,f'10.0.2.2:{server.server_port}/media-cors-allowed')
            wait_page(q,'webcore-media-cors-allowed','356c58',35)
            assert ('/cors.mp4',None) in assets.requests
            assert all(cookie is None for _,cookie in assets.requests)
            print('PASS: media CSP, denied and allowed CORS, canvas access and anonymous cross-origin reads',flush=True)
        finally:q.close();server.shutdown();assets.shutdown()
    with wave.open(str(output),'rb') as wav:
        assert wav.getframerate()==48000 and wav.getnchannels()==2 and wav.getsampwidth()==2
        samples=array('h',wav.readframes(wav.getnframes()))
    active=[s for s in samples if s]
    assert len(active)>10000 and math.sqrt(sum(s*s for s in active)/len(active))>100,'No decoded audio reached the HDA output'
    print('PASS: non-silent decoded audio captured through the shared OS mixer and emulated HDA',flush=True)

if __name__=='__main__':main()
