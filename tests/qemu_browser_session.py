"""Exercise authenticated cookies and script policy using a disposable guest."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import shlex
import ssl
import subprocess
import tempfile
import threading
import time
import qemu_browser_test as browser
from qemu_browser_runtime import make_iso, ROOT


def build(directory, worker=None, public=False, asset_port=None, benchmark=False, disable_blur_memo=False):
    # Relink a disposable package with an ephemeral trust anchor. Build
    # commands and link order come from the same rules as the release ELF.
    cert, key = directory/'cert.pem', directory/'key.pem'
    subprocess.run(['openssl', 'req','-new','-x509','-nodes','-newkey','rsa:2048',
                    '-days','2','-subj','/CN=browser.invalid','-addext','subjectAltName=IP:10.0.2.2',
                    '-keyout',str(key),'-out',str(cert)],check=True,stderr=subprocess.DEVNULL)
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(cert,key)
    header = directory/'roots.h'
    header.write_text('static const unsigned char tls_roots[] = {' +
                      ','.join(map(str,cert.read_bytes()))+',0};\n')
    commands = subprocess.check_output(['make','-n','-W','user/browser/network.c','-W','user/browser/secure.cpp','-W','user/browser/main.cpp',
                                         'build/browser.elf'],cwd=ROOT,text=True)
    obj, elf, package = directory/'secure.o',directory/'browser.elf',directory/'browser.wiz'
    for line in commands.splitlines():
        if 'user/browser/network.c' in line and ' -c ' in line:
            args=shlex.split(line)
            args[args.index('-o')+1]=str(directory/'network.o')
            subprocess.run(args,cwd=ROOT,check=True)
        if 'user/browser/main.cpp' in line and ' -c ' in line:
            args=shlex.split(line)
            args[args.index('-o')+1]=str(directory/'main.o')
            if not public and asset_port:
                args.append(f'-DWYZAR_ASSET_TEST_PORT={asset_port}')
            if benchmark:args.append('-DWYZAR_BROWSER_BENCHMARK=1')
            if disable_blur_memo:args.append('-DWYZAR_DISABLE_BLUR_MEMO=1')
            subprocess.run(args,cwd=ROOT,check=True)
        if not public and 'user/browser/secure.cpp' in line and ' -c ' in line:
            args=shlex.split(line)
            args[args.index('-o')+1]=str(obj)
            subprocess.run(args+[f'-DBROWSER_ROOTS_HEADER="{header}"'],cwd=ROOT,check=True)
        if line.startswith('ld.lld ') and ' -o build/browser.elf' in line:
            args=shlex.split(line)
            args[args.index('build/browser/network.o')]=str(directory/'network.o')
            args[args.index('build/browser/main.o')]=str(directory/'main.o')
            if not public:
                args[args.index('build/browser/secure.o')]=str(obj)
            args[args.index('-o')+1]=str(elf)
            subprocess.run(args,cwd=ROOT,check=True)
    subprocess.run(['python3','tools/wiz_pack.py','pack','--elf',str(elf),
                    '--manifest','assets/apps/browser/app.manifest','--icons','assets/icons/hicolor',
                    '-o',str(package)],cwd=ROOT,check=True,stdout=subprocess.DEVNULL)
    if worker and not public and asset_port:
        subprocess.run(['clang','-target','x86_64-elf','-ffreestanding','-fno-stack-protector',
                        '-nostdlib','-fuse-ld=lld','-Wl,-Ttext=0x400000','-I.',
                        'tests/browser_fault_worker.c','-o',str(directory/'fault-test.elf')],
                       cwd=ROOT,check=True)
    make_iso(package,worker)
    return context


class Reader(BaseHTTPRequestHandler):
    protocol_version='HTTP/1.1'

    def do_GET(self):
        seen=self.server.seen
        seen.append((self.client_address,self.headers.get('Cookie')))
        body=b'<h1>Session probe</h1><p>'+b'Wyzar browser transport test. '*10+b'</p>'
        body+=b'<p id="probe" style="color:#097452"></p>'
        # A timer requires the WebKit child to survive the initial reply.
        body+=b'<script>setTimeout(()=>{document.body.style.background="#097452"},200)</script>'
        self.send_response(200)
        if len(seen)==2:
            self.send_header('Content-Security-Policy',"script-src 'none'")
        self.send_header('Content-Type','text/html')
        if len(seen)==1:
            self.send_header('Set-Cookie','probe=abc; Path=/; Secure; HttpOnly')
            self.send_header('Set-Cookie','private=hidden; Path=/other; Secure')
        elif len(seen)==2:
            self.send_header('Set-Cookie','probe=; Path=/; Max-Age=0')
            self.send_header('Connection','close')
        self.send_header('Content-Length',str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self,*args):
        pass


def main():
    with tempfile.TemporaryDirectory() as directory, ThreadingHTTPServer(('127.0.0.1',0),Reader) as server:
        context=build(Path(directory))
        server.socket=context.wrap_socket(server.socket,server_side=True)
        server.seen=[]
        threading.Thread(target=server.serve_forever,daemon=True).start()
        q=browser.machine('1536M')
        try:
            browser.boot(q)
            browser.visit(q,f'10.0.2.2:{server.server_port}/')
            for count in (1,2,3):
                if count>1:
                    browser.key(q,'ctrl-r')
                for _ in range(20):
                    time.sleep(.5)
                    pixels=browser.shot(q,'session')
                    if len(server.seen)>=count and (browser.has_paragraph(pixels) or pixels.count(bytes.fromhex('097452'))>10000):
                        break
                else:
                    raise AssertionError(f'GET {count} did not complete')
                green=bytes.fromhex('097452')
                for _ in range(12):
                    time.sleep(.25)
                    rendered=browser.shot(q,'session-script-'+str(count))
                    if rendered.count(green)>10000:
                        assert count!=2, 'CSP must prevent script execution'
                        break
                else:
                    assert count==2, 'JavaScript timer did not fire'
                assert len(server.seen)==count, 'Script run fetched a new page'
            print('PASS: WebKit JavaScript, no refetch, reset on reload and CSP suppression')
            first,second,third=server.seen
            # The broker evicts the navigation stream before WebKit requests assets.
            assert second[0]!=third[0],server.seen
            assert [first[1],second[1],third[1]]==[None,'probe=abc',None],server.seen
            print('PASS: verified HTTPS, path filtering, deletion and Connection close')
        finally:
            q.close()
            server.shutdown()


if __name__=='__main__':
    main()
