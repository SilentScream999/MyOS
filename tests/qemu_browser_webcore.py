"""Drive the real Browser UI against a live, temporary HTTPS origin."""
from pathlib import Path
import sys
import zlib
import gzip
import struct
import tempfile
import threading
import time
import ssl
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import qemu_browser_test as browser
from qemu_browser_session import build


class Site(BaseHTTPRequestHandler):
    def do_POST(self):
        if self.path=='/save':
            assert self.headers['Origin']==f'https://10.0.2.2:{self.server.server_port}'
            assert not self.headers.get('Cookie')
            assert self.headers['Content-Type']=='application/json'
            assert self.rfile.read(int(self.headers['Content-Length']))==b'{"v":"'+b'a'*5000+b'"}'
            self.server.saved+=1
            data=b'{"ok":true}'
            self.send_response(200)
            self.send_header('Content-Type','application/json')
            self.send_header('Content-Length',str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return
        assert self.path=='/posted'
        assert self.headers['Content-Type']=='application/x-www-form-urlencoded'
        assert self.headers['Origin']==f'https://10.0.2.2:{self.server.server_port}'
        self.server.posted.append(self.rfile.read(int(self.headers['Content-Length'])))
        page=b'<!doctype html><body style="background:#394b88">Posted' if '--auto-form' in sys.argv else b'<!doctype html><body style="background:#394b87">Posted'
        self.send_response(200)
        self.send_header('Content-Type','text/html')
        self.send_header('Content-Length',str(len(page)))
        self.end_headers()
        self.wfile.write(page)

    def do_GET(self):
        self.server.requests.append((self.path,self.headers.get('Cookie')))
        mime='text/html'
        if self.path=='/font-ready':
            page=b"""<!doctype html><style>
            @font-face{font-family:Missing;src:url('/invalid.woff2') format('woff2')}
            body{background:#203040;font-family:Missing,sans-serif}
            #reveal{opacity:0}
            </style><body><h1 id="reveal">Deferred text</h1><script>
            Promise.all([document.fonts.ready,new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)))])
              .then(()=>{document.getElementById('reveal').style.opacity='1';document.body.style.background='#456b62'});
            </script>"""
            self.send_response(200);self.send_header('Content-Type','text/html')
            self.send_header('Content-Length',str(len(page)));self.end_headers();self.wfile.write(page);return
        if self.path=='/invalid.woff2':
            page=b'not a font'
            self.send_response(200);self.send_header('Content-Type','font/woff2')
            self.send_header('Content-Length',str(len(page)));self.end_headers();self.wfile.write(page);return
        if self.path.startswith('/many-') and self.path.endswith('.js'):
            value=int(self.path[6:-3])
            page=('export const value='+str(value)+';').encode()
            self.protocol_version='HTTP/1.1';self.close_connection=False
            self.send_response(200);self.send_header('Content-Type','application/javascript')
            self.send_header('Access-Control-Allow-Origin','*')
            self.send_header('Content-Length',str(len(page)));self.end_headers();self.wfile.write(page);return
        if self.path=='/many-modules':
            page=b"""<!doctype html><body style="background:#203040"><script type="module">
            for(let i=0;i<180;i++){
                const item=await import('/many-'+i+'.js');
                if(item.value!==i)throw Error('Wrong recycled module');
            }
            document.body.style.background='#3b765c';</script>"""
            self.send_response(200);self.send_header('Content-Type','text/html')
            self.send_header('Content-Length',str(len(page)));self.end_headers();self.wfile.write(page);return
        if self.path.startswith('/parallel-stream'):
            data=f'https://10.0.2.2:{self.server.asset_port}/measured.bin'
            page=('''<!doctype html><style>body{margin:0;background:#203040}</style><body><script>
            let seen=new Set(),done=0,failed=false;
            for(let i=0;i<4;i++){
                const x=new XMLHttpRequest();x.open('GET','''+repr(data)+'''+ '?id='+i);x.responseType='blob';
                x.onprogress=e=>{if(!e.lengthComputable||e.total!==262144)throw Error('Parallel metadata');
                    seen.add(i);if(seen.size===4)document.body.style.background='#3d6172';};
                x.onload=()=>{if(x.response.size!==262144)throw Error('Parallel Blob');
                    if(++done===4)document.body.style.background='#2a597d';};
                x.onerror=()=>{failed=true;document.body.style.background='#aa1100';};x.send();
            }
            </script>''').encode()
            self.send_response(200);self.send_header('Content-Type','text/html')
            self.send_header('Content-Length',str(len(page)));self.end_headers();self.wfile.write(page);return
        if self.path in ('/measured.bin','/measured-chunked.bin') or self.path.startswith('/measured.bin?id='):
            chunked=self.path=='/measured-chunked.bin'
            if chunked:self.protocol_version='HTTP/1.1'
            self.send_response(200)
            self.send_header('Content-Type','application/octet-stream')
            self.send_header('Access-Control-Allow-Origin',f'https://10.0.2.2:{self.server.document_port}')
            self.send_header('Transfer-Encoding','chunked') if chunked else self.send_header('Content-Length',str(262144))
            self.end_headers()
            def send_chunk(data):
                if chunked:self.wfile.write(('%x\r\n'%len(data)).encode())
                self.wfile.write(data)
                if chunked:self.wfile.write(b'\r\n')
                self.wfile.flush()
            try:
                send_chunk(bytes([0])*65536);self.server.measured_started.set()
                if not self.server.measured_release.wait(45):return
                for i in range(1,4):send_chunk(bytes([i])*65536)
                if chunked:self.wfile.write(b'0\r\n\r\n');self.wfile.flush()
            except (BrokenPipeError,ConnectionResetError,ssl.SSLError):pass
            self.server.measured_finished.set();return
        if self.path in ('/measured-stream','/measured-stream-unknown'):
            known=self.path=='/measured-stream'
            data=f'https://10.0.2.2:{self.server.asset_port}/'+('measured.bin' if known else 'measured-chunked.bin')
            page=("""<!doctype html><style>body{margin:0;background:#203040}button{width:140px;height:64px}</style>
            <body><button onclick="window.measuredClicked=true;document.body.style.background='#632b51'">Click during transfer</button><script>
            const xhr=new XMLHttpRequest();let progress=0;const known="""+str(known).lower()+""";
            xhr.open('GET',"""+repr(data)+""");xhr.responseType='blob';
            xhr.onprogress=e=>{
                if(e.lengthComputable!==known || (known&&e.total!==262144) || e.loaded>262144)
                    throw Error('Progress length metadata mismatch');
                ++progress;if(!window.measuredClicked)document.body.style.background='#3c6271';
            };
            xhr.onreadystatechange=()=>{
                if(xhr.readyState===4 && xhr.status===200){
                    if(!progress || xhr.response.size!==262144)throw Error('Incomplete measured Blob');
                    document.body.style.background='#29587c';
                }
            };
            xhr.send();</script>""").encode()
            self.send_response(200);self.send_header('Content-Type','text/html')
            self.send_header('Content-Length',str(len(page)));self.end_headers();self.wfile.write(page);return
        if self.path.startswith('/network-stream'):
            compressed=self.path.endswith('-gzip')
            prefix=(b'<!doctype html><link rel="stylesheet" href="/stream-head.css">'
                b'<link rel="stylesheet" href="/stream-head-two.css"><script src="/stream-head.js"></script>'
                b'<style>body{margin:0;background:#314e72}button{width:140px;height:64px}</style><body>'
                b'<button onclick="if(window.streamHeadLoaded)document.body.style.background=\'#7c3852\'">Click while loading</button>'
                b'<script>addEventListener("DOMContentLoaded",()=>document.body.style.background="#285e49")</script>'+
                b' ' * 6000)
            tail=b'<p>Finished downloading</p></body>'
            if compressed:
                encoder=zlib.compressobj(wbits=31)
                first=encoder.compress(prefix)+encoder.flush(zlib.Z_SYNC_FLUSH)
                last=encoder.compress(tail)+encoder.flush(zlib.Z_FINISH)
                if '-bad-' in self.path:
                    broken=bytearray(last);broken[-8]^=1;last=bytes(broken)
            else:first,last=prefix,tail
            self.send_response(200);self.send_header('Content-Type','text/html')
            self.send_header('Content-Length',str(len(first)+len(last)+(9 if self.path.endswith('-cut') else 0)))
            self.send_header('Content-Security-Policy',"default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'")
            if compressed:self.send_header('Content-Encoding','gzip')
            self.end_headers();self.wfile.write(first);self.wfile.flush()
            self.server.document_started.set()
            if not self.server.document_release.wait(45):return
            try:self.wfile.write(last);self.wfile.flush()
            except (BrokenPipeError,ConnectionResetError,ssl.SSLError):pass
            self.server.document_finished.set()
            return
        if self.path in ('/stream-head.css','/stream-head-two.css','/stream-head.js'):
            javascript=self.path.endswith('.js')
            page=b'window.streamHeadLoaded=true;' if javascript else b'body{font-family:sans-serif}'
            self.send_response(200);self.send_header('Content-Type','application/javascript' if javascript else 'text/css')
            self.send_header('Content-Length',str(len(page)))
            self.send_header('Access-Control-Allow-Origin','*')
            self.end_headers();self.wfile.write(page);return
        if self.path=='/blur-reuse':
            page=b'''<!doctype html><style>
            body{margin:0;background:#234567}
            #blur{position:absolute;inset:64px;background:linear-gradient(35deg,#de354a,#3b55ed,#fac129);
              filter:blur(24px);animation:pulse .9s alternate infinite}
            @keyframes pulse{from{opacity:.6}to{opacity:1}}
            </style><div id="blur"></div><div style="position:relative;height:64px;background:#234567">Blur cache fixture</div>'''
            self.send_response(200);self.send_header('Content-Type','text/html')
            self.send_header('Content-Length',str(len(page)))
            self.end_headers();self.wfile.write(page);return
        if self.path in ('/progressive','/progressive-start','/late.css'):
            if self.path=='/progressive-start':
                page=b'<body style="background:#364271">Previous page'
            elif self.path=='/late.css':
                self.server.late_started.set()
                time.sleep(6)
                self.server.late_finished=True
                mime='text/css'
                page=b'body{background:#497256!important}'
            else:
                time.sleep(2)
                page=(b'<style>body{background:#274865}</style><body>'
                      b'<h1>Content is visible while loading</h1><div hidden>'+b'x'*(3*1024*1024)+
                      b'</div><script>document.body.style.background="#683159";'
                      b'var sheet=document.createElement("link");sheet.rel="stylesheet";sheet.href="/late.css";'
                      b'document.head.appendChild(sheet)</script></body>')
                page=gzip.compress(page)
            self.send_response(200)
            self.send_header('Content-Type',mime)
            if self.path=='/progressive':self.send_header('Content-Encoding','gzip')
            self.send_header('Content-Length',str(len(page)))
            self.end_headers();self.wfile.write(page);return
        if self.path=='/pixel.png' and getattr(self.server,'slow_images',False):
            self.server.image_started.set()
            time.sleep(8)
            self.server.image_finished=time.monotonic()
        if self.path in ('/hop-one','/hop-two'):
            self.protocol_version='HTTP/1.1'
            self.close_connection=False
            self.server.redirect_connections.append(self.client_address[1])
            self.send_response(302)
            self.send_header('Location','/hop-two' if self.path=='/hop-one' else '/limited')
            self.send_header('Content-Length','0')
            self.end_headers()
            return
        if self.path in ('/stream.bin','/stream-blob.bin','/stream-cancel.bin','/stream-denied.bin'):
            assert not self.headers.get('Cookie')
            assert self.headers.get('Origin')==f'https://10.0.2.2:{self.server.document_port}'
            size=2048 if self.path=='/stream-blob.bin' else 256*1024 if self.path=='/stream.bin' else 8*1024*1024
            self.send_response(200)
            self.send_header('Content-Type','application/octet-stream')
            self.send_header('Access-Control-Allow-Origin','https://wrong.invalid' if self.path=='/stream-denied.bin' else f'https://10.0.2.2:{self.server.document_port}')
            self.send_header('Content-Length',str(size))
            self.end_headers()
            try:
                for i in range((size+65535)//65536):
                    self.wfile.write(bytes([i%256])*min(65536,size-65536*i))
                    self.wfile.flush()
                    self.server.stream_bytes[self.path]=min(size,65536*(i+1))
                    time.sleep(.08)
            except (BrokenPipeError,ConnectionResetError,ssl.SSLError):
                pass
            return
        if self.path=='/stream-page':
            cdn=f'https://10.0.2.2:{self.server.asset_port}'
            page=('''<!doctype html><body style="background:#203040"><script>
            const root='''+repr(cdn)+''';
            let progress=0;
            const first=new XMLHttpRequest();
            first.open('GET',root+'/stream.bin');
            first.responseType='arraybuffer';
            first.onprogress=()=>progress++;
            first.onload=()=>{
                const b=new Uint8Array(first.response);
                if(b.length!==262144 || progress<2 || b[0]!==0 || b[65536]!==1 || b[b.length-1]!==3){
                    console.error('Binary mismatch or no progress');return;
                }
                document.body.style.background='#367982';
                setTimeout(blob,1500);
            };
            first.onerror=()=>console.error('Binary request failed');
            first.send();
            function blob(){
                const next=new XMLHttpRequest();
                next.open('GET',root+'/stream-blob.bin');
                next.responseType='blob';
                next.onload=async()=>{
                    const blob=next.response;
                    if(blob.size!==2048 || blob.type!=='application/octet-stream' || blob.slice(32,64).size!==32)
                        throw Error('Blob metadata mismatch');
                    const url=URL.createObjectURL(blob);
                    const data=new Uint8Array(await (await fetch(url)).arrayBuffer());
                    URL.revokeObjectURL(url);
                    if(data.length!==2048 || data[0]!==0 || data[2047]!==0)throw Error('Object URL mismatch');
                    document.body.style.background='#386593';
                    setTimeout(cancel,1500);
                };
                next.send();
            }
            function cancel(){
                const next=new XMLHttpRequest();
                next.open('GET',root+'/stream-cancel.bin');
                next.responseType='blob';
                next.onprogress=()=>requestAnimationFrame(()=>next.abort());
                next.onabort=()=>{
                    document.body.style.background='#927634';
                    setTimeout(deny,1500);
                };
                next.send();
            }
            function deny(){
                let exposed=false;
                const next=new XMLHttpRequest();
                next.open('GET',root+'/stream-denied.bin');
                next.onprogress=()=>exposed=true;
                next.onerror=()=>{
                    if(!exposed)document.body.style.background='#748293';
                };
                next.send();
            }
            </script>''').encode()
            self.send_response(200)
            self.send_header('Content-Type','text/html')
            self.send_header('Content-Length',str(len(page)))
            self.end_headers()
            self.wfile.write(page)
            return
        if self.path in ('/autoget','/get-landed?bootstrap=ready'):
            if '--connection-handoff' in sys.argv:
                self.protocol_version='HTTP/1.1';self.close_connection=False
                self.server.navigation_connections.append(self.client_address[1])
            page=(b'<!doctype html><body style="background:#394b87">GET done' if self.path.startswith('/get-landed') else
                  b'<!doctype html><body><form method="get" action="/get-landed"><input name="bootstrap" value="ready"></form><script>document.forms[0].submit()</script>')
            self.send_response(200)
            self.send_header('Content-Type','text/html')
            if self.path=='/autoget':
                self.send_header('Content-Security-Policy',"default-src 'self'; script-src 'unsafe-inline'; form-action 'self'")
            self.send_header('Content-Length',str(len(page)))
            self.end_headers()
            self.wfile.write(page)
            return
        if self.path=='/autoform':
            page=b'<!doctype html><body><form method="post" action="/posted"><input name="bootstrap" value="ready"></form><script>document.forms[0].submit()</script>'
            self.send_response(200)
            self.send_header('Content-Type','text/html')
            self.send_header('Content-Length',str(len(page)))
            self.end_headers()
            self.wfile.write(page)
            return
        if self.path=='/limited' and '--redirect-chain' in sys.argv:
            self.server.redirect_connections.append(self.client_address[1])
        if self.path=='/same-origin-data':
            assert not self.headers.get('Cookie')
            assert not self.headers.get('Origin')
            data=b'{"ok":true}'
            self.send_response(200)
            self.send_header('Content-Type','application/json')
            self.send_header('Content-Length',str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return
        if self.path=='/stalled.css':
            time.sleep(26)
            return
        if self.path in ('/pixel.png','/tile.webp') and hasattr(self.server,'pair') and not self.server.overlap:
            try:
                self.server.pair.wait()
                self.server.overlap=True
            except threading.BrokenBarrierError:
                pass
        if self.path in ('/frame-error','/frame-denied'):
            print('Frame request',self.path,'referrer',self.headers.get('Referer'),flush=True)
            self.server.frame_refs[self.path]=self.headers.get('Referer')
            denied=self.path=='/frame-denied'
            color='#ee4411' if denied else '#397b82'
            page=f'<!doctype html><body style="background:{color}">Bad request'.encode()
            self.send_response(400)
            if denied:self.send_header('X-Frame-Options','DENY')
            self.send_header('Content-Type','text/html')
            self.send_header('Content-Length',str(len(page)))
            self.end_headers()
            self.wfile.write(page)
            return
        if self.path=='/image-redirect.png':
            self.send_response(307)
            self.send_header('Location','/tile.webp')
            self.send_header('Content-Length','0')
            self.end_headers()
            return
        if self.path=='/redirect.png':
            self.send_response(302)
            self.send_header('Location','http://127.0.0.1/blocked.png')
            self.send_header('Content-Length','0')
            self.end_headers()
            return
        if self.path=='/multi-gzip':
            # Larger than one IPC resource. Only the last member supplies the body.
            page=gzip.compress(b'<!doctype html><!--'+b'x'*(540*1024)+b'-->')+gzip.compress(
                b'<body style="background:#285951">Two members')
        elif self.path=='/bad-gzip':
            encoding=self.headers.get('Accept-Encoding')
            self.server.encodings.append(encoding)
            page=b'<!doctype html><body style="background:#502868">Identity retry'
            if encoding=='gzip':
                page=gzip.compress(page)[:-4]
        elif self.path=='/frames':
            page=f"""<!doctype html><body style="background:#284877">
            <iframe width="480" height="225" src="https://10.0.2.2:{self.server.asset_port}/child"></iframe>
            <iframe width="20" height="20" src="/denied"></iframe>
            <iframe width="20" height="20" src="/ancestors"></iframe>
            <script>onmessage=e=>{{
                if(e.data==='forbidden'){{document.body.style.background='red';window.failed=true;}}
                if(window.failed)return;
                if(e.source!==frames[0])return;
                if(e.data==='ready')e.source.postMessage('hello','*');
                if(e.data==='pressed')document.body.style.background='#864523';
                if(e.data==='clicked')document.body.style.background='#347829';
                if(e.data==='typed')document.body.style.background='#572984';
            }}</script>""".encode()
        elif self.path=='/child':
            assert self.headers.get('Accept')=='text/html'
            page=b"""<!doctype html><body style="background:#827545">
            <div role="button" tabindex="0" style="width:330px;height:120px;background:#ddd">Press</div>
            <input style="display:block;width:300px;height:55px">
            <script>window.forbidden=true</script>
            <script nonce="allowed">onmessage=e=>{if(e.source===parent&&e.data==='hello'){
                document.body.style.background='#597321';
                const button=document.querySelector('[role=button]');
                let pressed=false,released=false,pointerDown=false,pointerUp=false;
                button.onpointerdown=e=>{pointerDown=e.pointerType==='mouse' && e.buttons===1;};
                button.onpointerup=e=>{pointerUp=pointerDown && e.buttons===0;};
                button.onmousedown=e=>{
                    pressed=e.button===0 && e.buttons===1 && e.clientX>80 && e.clientX<170;
                    if(pressed)parent.postMessage('pressed','*');
                };
                button.onmouseup=e=>{released=pressed && e.button===0 && e.buttons===0;};
                button.onclick=()=>{if(released && pointerUp)parent.postMessage('clicked','*');};
                document.querySelector('input').oninput=function(){
                    if(this.value==='hi')parent.postMessage('typed','*');
                };
            }};
            let isolated=false;
            try{void parent.document.body}catch(e){isolated=true}
            if(isolated && !window.forbidden)requestAnimationFrame(()=>parent.postMessage('ready','*'));
            </script>"""
        elif self.path in ('/denied','/ancestors'):
            page=b"<!doctype html><script>parent.postMessage('forbidden','*')</script>"
        elif self.path=='/embed.js':
            mime='application/javascript'
            page=b"""console.warn('Parent console probe');
                sessionStorage.setItem('parent','ready');
                const child=document.createElement('iframe');
                child.src='/widget';
                onmessage=e=>{
                    if(e.source!==child.contentWindow || e.origin!==location.origin)return;
                    if(e.data==='ready'){
                        e.source.postMessage('wrong','https://wrong.invalid');
                        e.source.postMessage('ack',location.origin);
                    }
                    if(e.data==='displayed' && localStorage.getItem('child')==='ok')document.body.style.background='#354922';
                    if(e.data==='saved'){
                        const err=document.createElement('iframe');
                        err.src='/frame-error';
                        document.body.appendChild(err);
                        const denied=document.createElement('iframe');
                        denied.referrerPolicy='no-referrer';
                        denied.src='/frame-denied';
                        document.body.appendChild(denied);
                    }
                    if(e.data==='connect'){
                        const channel=new MessageChannel();
                        channel.port1.onmessage=evt=>{
                            if(evt.data==='ready')channel.port1.postMessage('save');
                        };
                        e.source.postMessage('port',location.origin,[channel.port2]);
                    }
                };
                document.querySelector('.g-recaptcha').appendChild(child);"""
            if '--late-asset' in sys.argv or '--stalled-asset' in sys.argv:
                if '--late-asset' in sys.argv:
                    page+=b'setTimeout(()=>{'
                page+=b"""const sheet=document.createElement('link');
                    sheet.rel='stylesheet';
                    sheet.href='/stalled.css';
                    sheet.onerror=()=>document.body.style.borderTop='24px solid #ab6329';
                    document.head.appendChild(sheet);"""
                if '--late-asset' in sys.argv:
                    page+=b'},4000);'
        elif self.path=='/widget':
            cdn=f'https://10.0.2.2:{self.server.asset_port}'
            page=f"""<!doctype html><body>
                <link rel="stylesheet" href="{cdn}/widget.css">
                <script src="{cdn}/private-widget.js"></script>
                <script crossorigin="anonymous" src="{cdn}/widget.js"></script><button style="width:200px;height:80px">Save</button>""".encode()
        elif self.path in ('/widget.css','/widget.js','/private-widget.js'):
            assert self.headers.get('Origin')==(f'https://10.0.2.2:{self.server.document_port}' if self.path=='/widget.js' else None)
            if self.path=='/widget.css':
                mime='text/css'
                page=b'body { background:#8359b3 }'
            else:
                mime='application/javascript'
                page=(b"window.forbidden=true" if self.path=='/private-widget.js' else
                      b"""console.error('Child console probe');
                         if(sessionStorage.getItem('parent')==='ready')localStorage.setItem('child','ok');
                         setTimeout(()=>{throw Error('Child exception probe')},50);
                         if(!window.forbidden){
                         // A scripted request before input must never reach the server.
                         fetch('/save',{method:'POST',headers:{'Content-Type':'application/json'},
                             body:JSON.stringify({v:'a'.repeat(5000)})}).catch(()=>{});
                         document.onclick=async()=>{
                             document.body.style.background='grey';
                             const state=new XMLHttpRequest();
                             state.open('GET','/same-origin-data');
                             state.withCredentials=true;
                             const checked=await new Promise((resolve,reject)=>{
                                 state.onload=()=>resolve(JSON.parse(state.responseText).ok);
                                 state.onerror=reject;
                                 state.send();
                             });
                             if(!checked)return;
                             if(window.sent){
                                 parent.postMessage('connect',location.origin);
                                 return;
                             }
                             window.sent=true;
                             const r=await fetch('/save',{method:'POST',headers:{'Content-Type':'application/json'},
                                 body:JSON.stringify({v:'a'.repeat(5000)})});
                             if((await r.json()).ok) document.body.style.background='#123456';
                         };
                         function save(){
                             const xhr=new XMLHttpRequest();
                             xhr.open('POST','/save');
                             xhr.withCredentials=true;
                             xhr.setRequestHeader('Content-Type','application/json');
                             xhr.onload=()=>{
                                 if(JSON.parse(xhr.responseText).ok){
                                     document.body.style.background='#583571';
                                     parent.postMessage('saved',location.origin);
                                 }
                             };
                             xhr.send(JSON.stringify({v:'a'.repeat(5000)}));
                         }
                         let acknowledged=false;
                         if(window.slowFrame){
                             // Simulate work after the network queue goes idle.
                             setTimeout(()=>{
                                 if(Date.now()<1609459200000)throw Error('Missing UTC');
                                 const end=Date.now()+8500;
                                 while(Date.now()<end){}
                                 document.body.style.background='#2468ac';
                                 // Queue a separate task immediately. Both fit individually
                                 // but a single 13.5-second IPC turn must never be needed.
                                 const channel=new MessageChannel();
                                 channel.port1.onmessage=()=>{
                                     const until=Date.now()+5000;
                                     while(Date.now()<until){}
                                     document.body.style.background='#21456a';
                                 };
                                 channel.port2.postMessage('next');
                             },2000);
                         }
                         onmessage=e=>{
                             if(e.source===parent && e.origin===location.origin && e.data==='port'){
                                 const port=e.ports[0];
                                 port.onmessage=msg=>{if(msg.data==='save')save()};
                                 port.postMessage('ready');
                                 return;
                             }
                             if(e.data==='wrong')window.forbidden=true;
                             if(window.forbidden || e.source!==parent || e.origin!==location.origin || e.data!=='ack')return;
                             document.cookie='widget=test';
                             if(document.cookie)return;
                             acknowledged=true;
                             parent.postMessage('displayed',location.origin);
                         };
                         parent.postMessage('ready',location.origin);
                         setTimeout(()=>{if(!acknowledged)document.body.style.background='red'},3000);
                      }""")
                if self.path=='/widget.js' and '--slow-click' in sys.argv:
                    page=page.replace(b'window.sent=true;',b'''window.sent=true;
                        await new Promise(resolve=>setTimeout(()=>{
                            const until=Date.now()+3000;
                            while(Date.now()<until){}
                            resolve();
                        },0));''')
                if self.path=='/widget.js' and '--slow-frame' in sys.argv:
                    page=b'window.slowFrame=true;'+page
        elif self.path=='/limited':
            self.send_response(429)
            self.send_header('Content-Type','text/html')
            self.send_header('Retry-After','120')
            page=b'<!doctype html><body onload="if(optionalWidgetHook){optionalWidgetHook()}"><div class="g-recaptcha"></div>Wait before retrying<script async src="/embed.js"></script>'
            self.send_header('Content-Length',str(len(page)))
            self.end_headers()
            self.wfile.write(page)
            return
        elif self.path=='/modules':
            page=b'''<!doctype html><body><button style="width:400px;height:180px">Run</button>
                <style>@keyframes reveal { from { opacity: 0 } to { opacity: 1 } }
                    button.ready { animation: reveal 250ms forwards }</style>
                <link rel="modulepreload" href="/unused-module.js">
                <script>window.inlineRan=true</script>
                <script type=module crossorigin=anonymous src="/entry.js"></script>'''
        elif self.path=='/entry.js':
            mime='text/javascript'
            page=b'''import { color } from './palette.js';
                sessionStorage.setItem('stage','ready');
                if (!window.inlineRan && sessionStorage.getItem('stage')==='ready') {
                    const button=document.querySelector('button');
                    button.onanimationend=()=>{ document.body.style.background='#143951'; };
                    button.className='ready';
                    document.querySelector('button').onclick=()=>{
                        document.body.style.background=color;
                        setTimeout(async ()=>{
                            const mod=await import('./delayed.js');
                            document.body.style.background=mod.color;
                        },2000);
                    };
                }'''
        elif self.path=='/delayed.js':
            mime='text/javascript'
            page=b"export const color='#6d4771';"
        elif self.path=='/palette.js':
            mime='text/javascript'
            # Exceed the single resource descriptor. The export at the
            # end only runs after both mapped chunks arrive.
            page=b" "*(520*1024)+b"export const color='#175839';"
        elif self.path=='/form':
            page=(f'<!doctype html><link rel="stylesheet" crossorigin="anonymous" '
                  f'href="https://10.0.2.2:{self.server.asset_port}/form.css"><body>').encode()+b'''
            <meta http-equiv="Content-Type" content="text/html; charset=UTF-8">
            <span style="font-size:0">zero size</span>
            <form action="/results"><input type=hidden name=lang value=en>
            <input name=q style="width:400px;height:110px"></form>
            <script>document.forms[0].onsubmit=function(event){
                if(this.elements.q.value==='hi'){
                    event.preventDefault();
                    document.body.style.background='#604895';
                }
            }</script>'''
        elif self.path=='/results?lang=en&q=hi+there':
            page=b'<!doctype html><body style="background:#286735"><form method=post action="/posted"><input name=q style="width:400px;height:110px"></form>'
        elif self.path=='/data':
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
                    const xhr=new XMLHttpRequest();
                    xhr.open('GET','{origin}/xhr.txt');
                    xhr.onload=()=>{{
                        if(xhr.status===200 && xhr.responseText==='Hello from Wyzar')
                            document.body.style.background='#146155';
                    }};
                    xhr.send();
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
        elif self.path=='/first.js':
            mime='text/javascript'
            page=b"sessionStorage.setItem('order','first');"
        elif self.path=='/second.js':
            mime='text/javascript'
            page=b"window.ordered=sessionStorage.getItem('order')==='first';window.checkOrder();"
        elif self.path=='/storage':
            page=b"""<!doctype html><body><script>
            (async () => {
                await Promise.resolve();
                localStorage.setItem('colour','yes');
                sessionStorage.setItem('tab','a');
                const box=document.createElement('div');
                box.style.cssText='width:73px;height:20px';
                document.body.append(box);
                let sized=false, visible=false;
                window.checkOrder=update;
                function update(){
                    if(window.ordered && sized && visible)document.body.style.background='#365827';
                }
                new ResizeObserver(([entry])=>{
                    sized=entry.contentRect.width===73;update();
                }).observe(box);
                new IntersectionObserver(([entry])=>{
                    visible=entry.isIntersecting;update();
                }).observe(box);
            })()</script>
            <script defer src="/first.js"></script><script defer src="/second.js"></script>"""
        elif self.path=='/recall':
            page=b"""<!doctype html><body><script>
            if(localStorage.getItem('colour')==='yes')
                document.body.style.background=sessionStorage.getItem('tab')==='a'?'#346877':'#487921';
            </script>"""
        elif self.path=='/form.css':
            assert self.headers.get('Origin')=='null' and self.headers.get('Cookie') is None
            mime='text/css'
            # Exercise decompression and both IPC offers before the rule.
            page=b' '*(840*1024)+b'body { background:#412599 }'
        elif self.path in ('/message.txt','/xhr.txt'):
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
        elif self.path=='/review':
            page=b'<body style="background:#226a81"><script>location.assign("/reviewed")</script>'
        elif self.path=='/reviewed':
            page=b'<body style="background:#396a42">Navigation confirmed'
        elif self.path=='/fault':
            page=b'<!doctype html><body>Test'
        elif self.path=='/second.css':
            mime='text/css'
            page=b'body{background:#416372}'
        elif self.path=='/allowed.css':
            mime='text/css'
            page=b'body{background:#805122}'
        elif self.path=='/wordmark.svg':
            mime='image/svg+xml'
            page=b'<svg xmlns="http://www.w3.org/2000/svg" width="100" height="80"><rect width="100" height="80" fill="#f7c010"/></svg>'
        elif self.path=='/policy':
            page=f'''<!doctype html><link rel="stylesheet" href="/allowed.css">
<link rel="stylesheet" href="/second.css"><body>
<img loading="lazy" decoding="async" src="/wordmark.svg">
<img src="https://10.0.2.2:{self.server.asset_port}/blocked.png">
<script>document.body.style.background='red'</script><script src="/blocked.js"></script>'''.encode()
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
<img width="100" height="80" src="https://10.0.2.2:{self.server.asset_port}/image-redirect.png">
<img width="100" height="80" style="filter:blur(1px)" src="/photo.jpg">
<div style="position:fixed;right:8px;top:4px;width:30px;height:20px;background:#998877"></div>
<img src="/redirect.png">
<p>Sent by a live HTTPS server.</p><div style="height:2100px"></div>
<footer style="height:500px;background:#7b3422">End of document</footer>{script}""".encode()
        self.send_response(200)
        if self.path=='/multi-gzip' or (self.path=='/bad-gzip' and self.headers.get('Accept-Encoding')=='gzip'):
            self.send_header('Content-Encoding','gzip')
        if self.path=='/form.css' or (self.path=='/palette.js' and '--raw-module' not in sys.argv):
            page=gzip.compress(page)
            self.send_header('Content-Encoding','gzip')
        if self.path=='/child':
            self.send_header('Content-Security-Policy',"script-src 'nonce-allowed'; style-src 'unsafe-inline'")
        if self.path in ('/embed.js','/palette.js'):
            self.send_header('Content-Security-Policy',"default-src 'none'")
        if self.path=='/widget':
            self.send_header('Cross-Origin-Embedder-Policy','require-corp; report-to="frame"')
        if self.path=='/widget.css':
            self.send_header('Cross-Origin-Resource-Policy','cross-origin')
        if self.path in ('/child','/denied'):
            self.send_header('Cross-Origin-Resource-Policy','cross-origin')
            self.send_header('Cross-Origin-Embedder-Policy','unsafe-none')
        if self.path=='/denied':
            self.send_header('X-Frame-Options','DENY')
        if self.path=='/ancestors':
            self.send_header('Content-Security-Policy',"frame-ancestors 'none'")
        if self.path=='/frames':
            self.send_header('Set-Cookie','frame=private; Secure; Path=/denied')
        if self.path=='/modules':
            self.send_header('Content-Security-Policy',"default-src 'none'; style-src 'unsafe-inline'; script-src 'self'")
        if self.path in ('/private-widget.js','/widget.js','/open.json','/message.txt','/xhr.txt','/form.css','/entry.js','/palette.js','/delayed.js'):
            self.send_header('Access-Control-Allow-Origin',f'https://10.0.2.2:{self.server.document_port}' if self.path=='/widget.js' else '*')
        if self.path=='/':
            self.send_header('Set-Cookie','test=private; Secure; Path=/')
        if self.path=='/policy':
            self.send_header('Content-Security-Policy',"default-src 'none'; style-src 'self'; img-src 'self'; script-src 'none'")
        self.send_header('Content-Type', mime)
        self.send_header('Content-Length',str(len(page)))
        self.end_headers()
        self.wfile.write(page)


def wait_page(q, label, color, attempts=35, minimum=180000):
    for _ in range(attempts):
        time.sleep(.55)
        pixels=browser.shot(q,label)
        if pixels.count(bytes.fromhex(color))>minimum:
            return pixels
    try:
        browser.key(q,'ctrl-shift-j')
        time.sleep(.5)
        browser.shot(q,label+'-console')
        browser.key(q,'esc')
        browser.key(q,'ctrl-i')
        time.sleep(.5)
        browser.shot(q,label+'-network')
        browser.key(q,'esc')
    except Exception:
        pass
    raise AssertionError('No WebCore frame for '+label)


def has_public_text(pixels):
    body = browser.body(pixels)
    return sum(1 for i in range(0, len(body), 3) if max(body[i:i+3]) < 160) > 500


def main(worker, public):
    with tempfile.TemporaryDirectory() as directory, ThreadingHTTPServer(('127.0.0.1',0),Site) as server, \
            ThreadingHTTPServer(('127.0.0.1',0),Site) as assets:
        server.requests=[]
        server.document_started=threading.Event()
        server.document_release=threading.Event()
        server.document_finished=threading.Event()
        server.late_started=threading.Event()
        server.late_finished=False
        server.slow_images='--images' in sys.argv
        server.image_started=threading.Event()
        server.image_finished=0
        server.navigation_connections=[]
        server.redirect_connections=[]
        server.encodings=[]
        server.posted=[]
        server.pair=threading.Barrier(2,timeout=8)
        server.overlap=False
        assets.measured_started=threading.Event();assets.measured_release=threading.Event();assets.measured_finished=threading.Event()
        assets.requests=[]
        assets.origins=[]
        assets.stream_bytes={}
        server.asset_port=assets.server_port
        assets.document_port=server.server_port
        context=build(Path(directory),worker,public,assets.server_port,benchmark='--blur-benchmark' in sys.argv,disable_blur_memo='--uncached-blur' in sys.argv)
        assets.socket=context.wrap_socket(assets.socket,server_side=True)
        threading.Thread(target=assets.serve_forever,daemon=True).start()
        server.socket=context.wrap_socket(server.socket,server_side=True)
        threading.Thread(target=server.serve_forever,daemon=True).start()
        q=browser.machine('1536M',browser.OUT/'wyzar-webcore')
        try:
            browser.boot(q)
            if '--font-ready' in sys.argv:
                browser.visit(q,f'10.0.2.2:{server.server_port}/font-ready')
                wait_page(q,'webcore-font-ready','456b62',70)
                print('PASS: document.fonts.ready and two animation frames reveal text despite an unavailable web font')
                return
            if '--many-modules' in sys.argv:
                browser.key(q,'ctrl-shift-c')
                browser.visit(q,f'10.0.2.2:{server.server_port}/many-modules')
                wait_page(q,'webcore-many-modules','3b765c',180)
                assert sum(1 for p,c in server.requests if p.startswith('/many-') and p.endswith('.js'))==180
                print('PASS: 180 modules loaded across recycled queue slots with matching exports')
                return
            if '--parallel-stream' in sys.argv:
                assets.measured_release.clear();assets.measured_finished.clear()
                browser.visit(q,f'10.0.2.2:{server.server_port}/parallel-stream')
                wait_page(q,'webcore-parallel-progress','3d6172',55)
                assert not assets.measured_finished.is_set(), 'A held transfer completed before all four made progress'
                assert sum(p.startswith('/measured.bin?id=') for p,c in assets.requests)==4
                assets.measured_release.set()
                wait_page(q,'webcore-parallel-complete','2a597d',55)
                print('PASS: four concurrent binary XHRs made progress before any EOF and completed verified Blobs')
                if '--stream-suite' not in sys.argv:return
            if '--measured-stream' in sys.argv:
                browser.key(q,'ctrl-shift-c')
                for suffix in ('','-unknown'):
                    assets.measured_started.clear();assets.measured_release.clear();assets.measured_finished.clear()
                    browser.visit(q,f'10.0.2.2:{server.server_port}/measured-stream'+suffix)
                    assert assets.measured_started.wait(15)
                    wait_page(q,'webcore-measured-progress'+suffix,'3c6271',45)
                    assert not assets.measured_finished.is_set()
                    browser.click(q,120,160)
                    wait_page(q,'webcore-measured-input'+suffix,'632b51',25)
                    assert not assets.measured_finished.is_set()
                    assets.measured_release.set()
                    wait_page(q,'webcore-measured-complete'+suffix,'29587c',50)
                    print('PASS: correct computable progress, visible paint and input before binary EOF; Blob completion '+(suffix or 'known length'))
                if '--stream-suite' not in sys.argv:return
            if '--network-stream-failures' in sys.argv:
                browser.key(q,'ctrl-shift-c')
                for suffix in ('-cut','-bad-gzip','-cancel'):
                    server.document_started.clear();server.document_finished.clear();server.document_release.clear()
                    browser.visit(q,f'10.0.2.2:{server.server_port}/network-stream'+suffix)
                    assert server.document_started.wait(12)
                    wait_page(q,'webcore-network-error-first'+suffix,'314e72',45)
                    assert not server.document_finished.is_set()
                    if suffix=='-cancel':browser.key(q,'esc')
                    server.document_release.set()
                    assert server.document_finished.wait(8)
                    time.sleep(2)
                    pixels=browser.shot(q,'webcore-network-error'+suffix)
                    assert pixels.count(bytes.fromhex('285e49'))<1000, 'DOMContentLoaded fired for an incomplete document'
                    if suffix!='-cancel':
                        warm=sum(1 for y in range(632,650) for x in range(79,550)
                            for i in [(y*1280+x)*3] if pixels[i]>pixels[i+1]+10 and pixels[i+1]>pixels[i+2]+3)
                        assert warm>20, 'Missing incomplete-download error'
                    browser.visit(q,f'10.0.2.2:{server.server_port}/progressive-start')
                    wait_page(q,'webcore-network-recovered'+suffix,'364271',45)
                    print('PASS: incomplete document did not finish and a new navigation recovered '+suffix)
                if '--stream-suite' not in sys.argv:return
            if '--network-stream' in sys.argv:
                browser.key(q,'ctrl-shift-c')
                for suffix in ('','-gzip'):
                    server.document_started.clear();server.document_finished.clear();server.document_release.clear()
                    browser.visit(q,f'10.0.2.2:{server.server_port}/network-stream'+suffix)
                    assert server.document_started.wait(12)
                    wait_page(q,'webcore-network-first'+suffix,'314e72',45)
                    assert not server.document_finished.is_set()
                    browser.key(q,'ctrl-i');time.sleep(.2);browser.shot(q,'webcore-network-assets'+suffix);browser.key(q,'esc')
                    browser.key(q,'ctrl-shift-j');time.sleep(.2);browser.shot(q,'webcore-network-console'+suffix);browser.key(q,'esc')
                    for path in ('/stream-head.css','/stream-head-two.css','/stream-head.js'):
                        assert any(p==path for p,cookie in server.requests),(path,server.requests)
                    browser.click(q,120,160)
                    wait_page(q,'webcore-network-click'+suffix,'7c3852',20)
                    assert not server.document_finished.is_set()
                    server.document_release.set()
                    wait_page(q,'webcore-network-done'+suffix,'285e49',50)
                    assert server.document_finished.is_set()
                    print('PASS: first content, two stylesheets, script and click before HTTP EOF; DOMContentLoaded after EOF '+(suffix or 'identity'))
                return
            if '--blur-reuse' in sys.argv or '--blur-benchmark' in sys.argv:
                browser.key(q,'ctrl-shift-c')
                browser.visit(q,f'10.0.2.2:{server.server_port}/blur-reuse')
                wait_page(q,'webcore-blur-reuse','234567',50,40000)
                time.sleep(8)
                browser.shot(q,'webcore-blur-animated')
                browser.key(q,'ctrl-shift-f');time.sleep(.5)
                browser.shot(q,'webcore-blur-profile')
                print('PASS: repeated animated blur remained live; '+('profiling without reference overhead' if '--blur-benchmark' in sys.argv else 'full-raster reference verification'))
                return
            if '--progressive' in sys.argv:
                browser.visit(q,f'10.0.2.2:{server.server_port}/progressive-start')
                wait_page(q,'webcore-progressive-old','364271')
                browser.visit(q,f'10.0.2.2:{server.server_port}/progressive')
                time.sleep(.2)
                retained=browser.shot(q,'webcore-progressive-pending')
                assert retained.count(bytes.fromhex('364271'))>100000, 'Previous page disappeared during navigation'
                wait_page(q,'webcore-progressive-first','274865',50)
                assert not server.late_finished, 'First paint waited for the stylesheet'
                wait_page(q,'webcore-progressive-styled','497256',70)
                assert server.requests.count(('/late.css',None))==1
                print('PASS: retained navigation pixels, first content before parser tail and slow CSS, then styled content')
                return
            if '--images' in sys.argv:
                browser.key(q,'ctrl-shift-c')
                browser.visit(q,f'10.0.2.2:{server.server_port}/')
                wait_page(q,'webcore-images-first','36538e')
                assert server.image_started.wait(8)
                assert not server.image_finished
                browser.key(q,'end')
                wait_page(q,'webcore-image-pending-scroll','7b3422',14)
                assert not server.image_finished, 'Scroll waited for the image response'
                browser.key(q,'home')
                for _ in range(80):
                    time.sleep(.4)
                    first=browser.shot(q,'webcore-images')
                    colors={first[i:i+3] for y in range(365,420) for x in range(340,420)
                            for i in [(1280*y+x)*3]}
                    if first.count(bytes.fromhex('ffc341'))>7000 and first.count(bytes.fromhex('21d5ba'))>7000 and len(colors)>200:
                        break
                else:raise AssertionError('PNG, JPEG or redirected WebP missing')
                assert server.requests.count(('/pixel.png',None))==1
                assert ('/image-redirect.png',None) in assets.requests
                assert ('/tile.webp',None) in assets.requests
                assert not any(path=='/blocked.png' for path,_ in server.requests)
                for _ in range(4):browser.key(q,'down')
                time.sleep(.5)
                browser.shot(q,'webcore-images-small-scroll')
                for _ in range(7):browser.key(q,'pgdn')
                wait_page(q,'webcore-images-bottom','7b3422')
                browser.key(q,'home')
                wait_page(q,'webcore-images-home','36538e')
                browser.key(q,'ctrl-shift-f')
                time.sleep(1)
                browser.shot(q,'webcore-images-performance')
                browser.key(q,'esc')
                print('PASS: PNG, direct JPEG, redirected WebP, unsafe redirect blocked, scroll and redraw')
                if '--binary-stream' not in sys.argv:return
                assets.requests.clear()
                assets.origins.clear()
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
            if '--rate-limit' not in sys.argv and '--modules' not in sys.argv:
                browser.visit(q,f'10.0.2.2:{server.server_port}/frames')
                wait_page(q,'webcore-frames','284877')
                wait_page(q,'webcore-child','597321',20,5000)
                browser.move_pointer(q,200,190)
                q.monitor('mouse_button 1')
                try:
                    wait_page(q,'webcore-child-down','864523',14)
                finally:
                    q.monitor('mouse_button 0')
                wait_page(q,'webcore-child-click','347829',14)
                browser.click(q,210,295)
                browser.key(q,'h')
                browser.key(q,'i')
                wait_page(q,'webcore-child-type','572984',15)
                assert assets.requests==[('/child',None)]
                assets.requests.clear()
                assets.origins.clear()
                for path in ('/denied','/ancestors'):
                    assert server.requests.count((path,None))==1
                print('PASS: embedded HTTPS, CSP, isolation, animation, postMessage, pointer and mouse press/release, click and typing')
                if '--frames' in sys.argv:
                    return
            if '--binary-stream' in sys.argv:
                browser.key(q,'ctrl-shift-c')
                browser.visit(q,f'10.0.2.2:{server.server_port}/stream-page')
                wait_page(q,'webcore-stream-initial','203040',35)
                print('PASS: first paint before asynchronous binary transfer')
                transfer_start=time.monotonic()
                wait_page(q,'webcore-stream-complete','367982',100)
                print('PASS: 256 KiB binary XHR, byte verification and incremental progress in %.2fs'%(time.monotonic()-transfer_start))
                wait_page(q,'webcore-stream-blob','386593',60)
                print('PASS: completed Blob XHR, slice metadata and object URL byte read')
                wait_page(q,'webcore-stream-cancel','927634',60)
                wait_page(q,'webcore-stream-denied','748293',60)
                assert assets.stream_bytes['/stream-cancel.bin']<8*1024*1024
                print('PASS: binary XHR abort and denied CORS without progress exposure')
                if '--auto-form' not in sys.argv:return
                assets.requests.clear()
                assets.origins.clear()
            if '--auto-form' in sys.argv:
                browser.visit(q,f'10.0.2.2:{server.server_port}/autoget')
                wait_page(q,'webcore-auto-get','394b87',60)
                expected_cookie='test=private' if '--images' in sys.argv else None
                assert server.requests.count(('/get-landed?bootstrap=ready',expected_cookie))==1
                if '--connection-handoff' in sys.argv:
                    assert len(server.navigation_connections)==2 and len(set(server.navigation_connections))==1,server.navigation_connections
                    print('PASS: navigation connection survived the worker and same-origin scripted navigation')
                print('PASS: same-origin automatic GET form navigation')
                browser.visit(q,f'10.0.2.2:{server.server_port}/autoform')
                wait_page(q,'webcore-auto-form','394b88',60)
                assert server.posted[-1]==b'bootstrap=ready'
                print('PASS: same-origin scripted form navigation and submitted body')
                return
            server.saved=0
            server.frame_refs={}
            if '--rate-limit' in sys.argv:
                browser.key(q,'ctrl-shift-c')
            slow='--slow-frame' in sys.argv
            browser.visit(q,f'10.0.2.2:{server.server_port}/'+('hop-one' if '--redirect-chain' in sys.argv else 'limited'))
            start=time.monotonic()
            if '--stalled-asset' in sys.argv:
                wait_page(q,'webcore-stalled','ab6329',70,5000)
                assert server.requests.count(('/stalled.css',None))==1
                print('PASS: stalled stylesheet dispatched an error without restarting the worker')
            limited=wait_page(q,'webcore-limited','354922')
            print('Widget visible after %.2fs'%(time.monotonic()-start))
            if '--redirect-chain' in sys.argv:
                assert len(server.redirect_connections)==3 and len(set(server.redirect_connections))==1,server.redirect_connections
                print('PASS: two HTTPS redirects reused a single TLS connection')
            assert browser.warning_pixels(limited)>100
            for path in ('/limited','/embed.js','/widget'):
                assert server.requests.count((path,None))==1, path
            assert limited.count(bytes.fromhex('8359b3'))>5000
            assert sorted(assets.requests)==[('/private-widget.js',None),('/widget.css',None),('/widget.js',None)]
            assets.requests.clear()
            # Stay visible past the fixture's three-second handshake deadline.
            if slow:
                wait_page(q,'webcore-slow-first','2468ac',50,5000)
                wait_page(q,'webcore-slow-frame','21456a',40,5000)
                print('PASS: child painted between 8.5s and 5s script tasks')
            else:
                time.sleep(4)
            if '--late-asset' in sys.argv:
                wait_page(q,'webcore-late','ab6329',70,5000)
                assert server.requests.count(('/stalled.css',None))==1
                print('PASS: idle frame survived a stalled timer-initiated request')
            stable=browser.shot(q,'webcore-limited-stable')
            assert stable.count(bytes.fromhex('21456a' if slow else '8359b3'))>5000 and stable.count(bytes.fromhex('354922'))>180000
            assert server.requests.count(('/limited',None))==1
            print('PASS: HTTP 429 warning, isolated cookies, targeted messaging, stable widget and no retry')
            assert server.saved==0
            start=time.monotonic()
            browser.click(q,180,185)
            if '--slow-click' in sys.argv:
                wait_page(q,'webcore-pressed','808080',12,5000)
                assert server.saved==0
                print('PASS: click feedback before delayed widget submission')
            wait_page(q,'webcore-save','123456',30,5000)
            assert server.saved==1
            print('PASS: anonymous same-origin widget POST and rendered reply in %.2fs'%(time.monotonic()-start))
            browser.click(q,180,185)
            wait_page(q,'webcore-xhr-save','583571',30,5000)
            assert server.saved==2
            assert server.requests.count(('/same-origin-data',None))==2
            print('PASS: same-origin credential-mode GET without CORS response headers')
            wait_page(q,'webcore-frame-error','397b82',30,5000)
            time.sleep(1)
            final=browser.shot(q,'webcore-frame-policy')
            assert final.count(bytes.fromhex('ee4411'))<100
            assert server.frame_refs=={'/frame-error':f'https://10.0.2.2:{server.server_port}/','/frame-denied':None},server.frame_refs
            for path in server.frame_refs:
                assert server.requests.count((path,None))==1
            print('PASS: HTML 400 frame, origin-only referrer, no-referrer and DENY')
            print('PASS: transferred MessagePort round trip and cookie-free same-origin XHR withCredentials')
            if '--rate-limit' in sys.argv:
                browser.key(q,'ctrl-shift-j')
                time.sleep(1)
                panel=browser.shot(q,'webcore-console')
                for color in ('fff1cf','ffe6e8'):
                    assert panel.count(bytes.fromhex(color))>10000,color
                browser.key(q,'esc')
                browser.key(q,'ctrl-i')
                time.sleep(.7)
                browser.shot(q,'webcore-widget-events')
                return
            browser.visit(q,f'10.0.2.2:{server.server_port}/multi-gzip')
            wait_page(q,'webcore-multi-gzip','285951')
            assert server.requests.count(('/multi-gzip',None))==1
            browser.visit(q,f'10.0.2.2:{server.server_port}/bad-gzip')
            wait_page(q,'webcore-identity','502868')
            assert server.encodings==['gzip','identity'],server.encodings
            print('PASS: concatenated gzip, split HTML transfer and one identity retry')
            browser.visit(q,f'10.0.2.2:{server.server_port}/modules')
            wait_page(q,'webcore-modules','143951',80 if '--raw-module' in sys.argv else 35)
            browser.click(q,180,205)
            wait_page(q,'webcore-module-click','175839')
            wait_page(q,'webcore-module-timer','6d4771')
            for path in ('/modules','/entry.js','/palette.js','/delayed.js'):
                assert server.requests.count((path,None))==1, path
            print('PASS: CSP blocked inline script, 520 KiB anonymous module import, CSS animation completion, click handler and dynamic import from a timer')
            if '--modules' in sys.argv:
                return
            for route,colour in [('storage','365827'),('recall','346877'),('recall','487921')]:
                if colour=='487921':
                    browser.key(q,'ctrl-t')
                browser.visit(q,f'10.0.2.2:{server.server_port}/{route}')
                wait_page(q,'webcore-'+colour,colour)
            browser.key(q,'ctrl-w')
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
            for _ in range(7):
                browser.key(q,'pgdn')
            wait_page(q,'webcore-page-down','7b3422')
            for _ in range(7):
                browser.key(q,'pgup')
            wait_page(q,'webcore-page-up','894196')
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
            policy=wait_page(q,'webcore-policy','416372')
            assert policy.count(bytes.fromhex('f7c010'))>7000, 'Missing allowed SVG'
            assert ('/wordmark.svg',None) in server.requests
            assert not any(path=='/blocked.png' for path,_ in assets.requests)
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
            assert assets.requests[-2:]==[('/message.txt',None),('/xhr.txt',None)] and assets.origins[-2:]==['null','null']
            assert ('/allowed.css',None) in server.requests
            assert ('/second.css',None) in server.requests
            browser.visit(q,f'10.0.2.2:{server.server_port}/review')
            review=wait_page(q,'webcore-review','226a81')
            # Location.assign can reach the policy controller on the next tick.
            def address(pixels):
                return b''.join(pixels[(1280*y+200)*3:(1280*y+615)*3] for y in range(102,121))
            for _ in range(12):
                browser.key(q,'ctrl-shift-l')
                time.sleep(.6)
                if address(browser.shot(q,'webcore-hint'))!=address(review):
                    break
            else:
                raise AssertionError('No reviewable navigation request')
            assert not any(path=='/reviewed' for path,_ in server.requests)
            browser.key(q,'ret')
            wait_page(q,'webcore-reviewed','396a42')
            browser.key(q,'ctrl-t')
            browser.visit(q,f'10.0.2.2:{server.server_port}/fault')
            for _ in range(24):
                time.sleep(.5)
                pixels=browser.shot(q,'webcore-fault')
                if pixels[1280*630*3:1280*660*3].count(bytes.fromhex('ffbfa8'))>5:
                    break
            else:
                raise AssertionError('Faulted worker did not report an error')
            assert '[page] Isolated user exception' in q.capture('browser/isolated')
            browser.key(q,'ctrl-w')
            wait_page(q,'webcore-survived','396a42')
            browser.visit(q,f'10.0.2.2:{server.server_port}/policy')
            wait_page(q,'webcore-recovered','416372')
            browser.visit(q,f'10.0.2.2:{server.server_port}/form')
            wait_page(q,'webcore-form','412599')
            browser.click(q,180,205)
            for key in ['h','a','backspace','i','ret']:
                browser.key(q,key)
            wait_page(q,'webcore-prevented','604895')
            assert not any(path.startswith('/results?') for path,_ in server.requests)
            for key in ['spc','t','h','e','r','e','ret']:
                browser.key(q,key)
            wait_page(q,'webcore-results','286735')
            assert ('/results?lang=en&q=hi+there','test=private') in server.requests
            browser.click(q,180,205)
            for key in ['a','spc','b','ret']:
                browser.key(q,key)
            wait_page(q,'webcore-posted','394b87')
            assert server.posted==[b'q=a+b'], server.posted
            assert server.overlap, 'Image requests did not overlap'
            for path,cookie in server.requests:
                assert path not in ('/blocked.js','/blocked.png','/unused-module.js')
                if path not in ('/','/next','/policy','/timer','/data','/review','/reviewed','/fault','/storage','/recall','/form','/results?lang=en&q=hi+there'):
                    assert cookie is None, path
            assert any(path=='/redirect.png' for path,_ in server.requests)
            assert any(path=='/next' and cookie=='test=private' for path,cookie in server.requests)
            assert sum(path=='/change.js' for path,_ in server.requests)==2
            print('PASS: HTTPS, CSS, PNG/JPEG/WebP, JS, resize, scroll, history, policy, anonymous cross-origin embeds, JS intervals and JSON access control, isolated tab fault and recovery, encrypted profile, GET and POST forms, overlapping images, asynchronous local and session storage')
        finally:
            q.close()
            server.shutdown()
            assets.shutdown()


if __name__=='__main__':
    main(Path(sys.argv[1])/'page.stripped','--public' in sys.argv)
