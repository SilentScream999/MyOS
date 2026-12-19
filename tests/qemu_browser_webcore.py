"""Drive the real Browser UI against a live, temporary HTTPS origin."""
from pathlib import Path
import sys
import zlib
import struct
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import qemu_browser_test as browser
from qemu_browser_session import build


class Site(BaseHTTPRequestHandler):
    def do_GET(self):
        self.server.requests.append((self.path,self.headers.get('Cookie')))
        mime='text/html'
        if self.path=='/redirect.png':
            self.send_response(302)
            self.send_header('Location','/blocked.png')
            self.send_header('Content-Length','0')
            self.end_headers()
            return
        if self.path=='/data':
            origin=f'https://10.0.2.2:{self.server.asset_port}'
            page=f"""<!doctype html><style>
            body{{font:24px sans-serif;color:white;padding:24px}}
            button{{font:22px sans-serif;background:#ffffff;color:#372374;width:270px;height:88px;border:0}}
            </style><body><button id="load">Load message</button>
            <p id="result">Checking access...</p><script>
            document.getElementById('load').onclick=async function() {{
                const response=await fetch('{origin}/message.txt');
                const text=await response.text();
                if(text==='Hello from Wyzar' && response.headers.get('Content-Type').startsWith('text/plain')) {{
                    document.getElementById('result').textContent=text;
                    document.body.style.background='#146155';
                }}
            }};
            async function verify() {{
                const data=await (await fetch('{origin}/open.json')).json();
                if(data.value!==45) return;
                try {{ await fetch('{origin}/private.json'); }}
                catch(e) {{ document.body.style.background='#573a9a'; }}
            }}
            verify().catch(()=>document.body.style.background='red');
            </script>""".encode()
        elif self.path=='/message.txt':
            mime='text/plain'
            page=b'Hello from Wyzar'
            self.server.origins.append(self.headers.get('Origin'))
        elif self.path in ('/open.json','/private.json'):
            mime='application/json'
            page=b'{"value":45}'
            self.server.origins.append(self.headers.get('Origin'))
        elif self.path=='/timer':
            origin=f'https://10.0.2.2:{self.server.asset_port}'
            page=f"""<!doctype html><title>Timer</title>
<link rel="stylesheet" href="{origin}/theme.css">
<body><img width="100" height="80" src="{origin}/pixel.png">
<script src="{origin}/timer.js"></script>""".encode()
        elif self.path=='/timer.js':
            mime='text/javascript'
            page=b"""let n=0; const id=setInterval(()=>{
                document.title='Tick '+(++n);
                if(n===3) document.body.style.background='#2a6055';
                if(n===7) {clearInterval(id); requestAnimationFrame(()=>{
                    document.body.style.background='#552244';
                });}
            },500);"""
        elif self.path=='/theme.css':
            mime='text/css'
            page=b'body{background:#36538e} @media(min-width:950px){body{background:#894196}}'
        elif self.path=='/change.js':
            mime='text/javascript'
            page=b'document.title="Script executed";document.body.style.background="#157154";'
        elif self.path=='/photo.jpg':
            mime='image/jpeg'
            page=(Path(__file__).parent/'fixtures/images/testorig.jpg').read_bytes()
        elif self.path=='/tile.webp':
            mime='image/webp'
            # Lossless single pixel RGB 21d5ba
            page=bytes.fromhex('524946461e000000574542505650384c110000002f0000000007d0ea8654b7ff8188e87f0000')
        elif self.path=='/policy':
            page=b'''<!doctype html><style>body{background:#416372}</style><body>
<script>document.body.style.background='red'</script><script src="/blocked.js"></script>'''
        elif self.path=='/pixel.png':
            mime='image/png'
            def chunk(tag,data):
                return struct.pack('>I',len(data))+tag+data+struct.pack('>I',zlib.crc32(tag+data))
            page=(bytes.fromhex('89504e470d0a1a0a')+
                  chunk(b'IHDR',struct.pack('>IIBBBBB',1,1,8,2,0,0,0))+
                  chunk(b'IDAT',zlib.compress(bytes.fromhex('00ffc341')))+chunk(b'IEND',b''))
        else:
            script='<script src="/change.js"></script>' if self.path=='/next' else ''
            page=f"""<!doctype html><title>WebCore online</title><script>document.title='Inline verified'</script>
<link rel="stylesheet" href="/theme.css">
<style>body{{color:white;font:22px sans-serif;padding:32px}}
a{{color:white;display:block;width:250px;background:#502760;padding:20px}}</style>
<a href="/next">Next page</a><h1>WebCore online</h1><img width="100" height="80" src="/pixel.png">
<img width="100" height="80" src="/tile.webp">
<img width="100" height="80" src="/photo.jpg">
<img src="/redirect.png">
<p>Sent by a live HTTPS server.</p><div style="height:2100px"></div>
<footer style="height:500px;background:#7b3422">End of document</footer>{script}""".encode()
        self.send_response(200)
        if self.path in ('/open.json','/message.txt'):
            self.send_header('Access-Control-Allow-Origin','*')
        if self.path=='/':
            self.send_header('Set-Cookie','test=private; Secure; Path=/')
        if self.path=='/policy':
            self.send_header('Content-Security-Policy',"script-src 'none'")
        self.send_header('Content-Type', mime)
        self.send_header('Content-Length',str(len(page)))
        self.end_headers()
        self.wfile.write(page)


def wait_page(q, label, color):
    for _ in range(35):
        time.sleep(.55)
        pixels=browser.shot(q,label)
        if pixels.count(bytes.fromhex(color))>180000:
            return pixels
    raise AssertionError('No WebCore frame for '+label)


def has_public_text(pixels):
    body = browser.body(pixels)
    return sum(1 for i in range(0, len(body), 3) if max(body[i:i+3]) < 160) > 500


def main(worker, public):
    with tempfile.TemporaryDirectory() as directory, ThreadingHTTPServer(('127.0.0.1',0),Site) as server, \
            ThreadingHTTPServer(('127.0.0.1',0),Site) as assets:
        server.requests=[]
        assets.requests=[]
        assets.origins=[]
        server.asset_port=assets.server_port
        context=build(Path(directory),worker,public,assets.server_port)
        assets.socket=context.wrap_socket(assets.socket,server_side=True)
        threading.Thread(target=assets.serve_forever,daemon=True).start()
        server.socket=context.wrap_socket(server.socket,server_side=True)
        threading.Thread(target=server.serve_forever,daemon=True).start()
        q=browser.machine('1536M',browser.OUT/'wyzar-webcore')
        try:
            browser.boot(q)
            if public:
                browser.visit(q,'example.org')
                for _ in range(100):
                    time.sleep(.6)
                    pixels=browser.shot(q,'webcore-public')
                    if pixels.count(bytes.fromhex('eeeeee'))>180000 and has_public_text(pixels):
                        # Arabic and Chinese lines used to be blank except for punctuation.
                        for top in (370,430):
                            ink=sum(1 for y in range(top,top+40) for x in range(300,730)
                                    for i in [(1280*y+x)*3] if max(pixels[i:i+3])<185)
                            assert ink>350, f'Missing fallback glyphs near row {top}'
                        browser.key(q,'end')
                        for _ in range(35):
                            time.sleep(.4)
                            end=browser.shot(q,'webcore-public-end')
                            # The site inserts its Learn more link via /s.js.
                            # Only examine the document, excluding desktop and chrome.
                            blue=sum(1 for y in range(280,625) for x in range(360,670)
                                     for i in [(1280*y+x)*3]
                                     if end[i+2]>160 and end[i+2]>end[i]+75)
                            if blue>80:
                                print('PASS: public HTTPS example.org and script-created link')
                                return
                        raise AssertionError('Public script-created link missing')
                raise AssertionError('Public page not verified')
            browser.visit(q,f'10.0.2.2:{server.server_port}/')
            first=wait_page(q,'webcore-first','36538e')
            assert first.count(bytes.fromhex('ffc341'))>7000, 'Missing PNG'
            assert first.count(bytes.fromhex('21d5ba'))>7000, 'Missing WebP'
            # JPEG has a textured interior. An empty box or a missing-image icon fails.
            colors={first[i:i+3] for y in range(365,420) for x in range(340,420)
                    for i in [(1280*y+x)*3]}
            assert len(colors)>200, 'Missing JPEG'
            browser.move_pointer(q,962,490)
            q.monitor('mouse_button 1')
            time.sleep(.15)
            browser.move_pointer(q,1082,490)
            q.monitor('mouse_button 0')
            wait_page(q,'webcore-resized','894196')
            browser.key(q,'end')
            wait_page(q,'webcore-bottom','7b3422')
            browser.key(q,'home')
            wait_page(q,'webcore-top','894196')
            browser.click(q,180,210)
            wait_page(q,'webcore-next','157154')
            browser.click(q,88,110)
            wait_page(q,'webcore-back','894196')
            browser.click(q,122,110)
            wait_page(q,'webcore-forward','157154')
            browser.key(q,'end')
            wait_page(q,'webcore-end','7b3422')
            browser.visit(q,f'10.0.2.2:{server.server_port}/policy')
            wait_page(q,'webcore-policy','416372')
            browser.visit(q,f'10.0.2.2:{server.server_port}/timer')
            initial=wait_page(q,'webcore-assets','894196')
            assert initial.count(bytes.fromhex('ffc341'))>7000
            wait_page(q,'webcore-tick3','2a6055')
            wait_page(q,'webcore-tick7','552244')
            assert sorted(assets.requests)==[('/pixel.png',None),('/theme.css',None),('/timer.js',None)]
            browser.visit(q,f'10.0.2.2:{server.server_port}/data')
            wait_page(q,'webcore-json','573a9a')
            assert assets.origins==['null','null']
            assert assets.requests[-2:]==[('/open.json',None),('/private.json',None)]
            browser.click(q,180,205)
            wait_page(q,'webcore-click','146155')
            assert assets.requests[-1]==('/message.txt',None) and assets.origins[-1]=='null'
            for path,cookie in server.requests:
                assert path not in ('/blocked.js','/blocked.png')
                if path not in ('/','/next','/policy','/timer','/data'):
                    assert cookie is None, path
            assert any(path=='/redirect.png' for path,_ in server.requests)
            assert any(path=='/next' and cookie=='test=private' for path,cookie in server.requests)
            assert sum(path=='/change.js' for path,_ in server.requests)==2
            print('PASS: HTTPS, CSS, PNG/JPEG/WebP, JS, resize, scroll, history, policy, anonymous cross-origin embeds, JS intervals and JSON access control')
        finally:
            q.close()
            server.shutdown()
            assets.shutdown()


if __name__=='__main__':
    main(Path(sys.argv[1])/'page.stripped','--public' in sys.argv)
