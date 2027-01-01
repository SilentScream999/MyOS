"""Exercise interim HTTP headers and a relative redirect in a disposable TLS guest."""
import gzip
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import tempfile
import threading
import time

import qemu_browser_test as browser
from qemu_browser_session import build


class Hints(BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def do_GET(self):
        self.server.requests.append((self.path, self.headers.get('Cookie')))
        if self.path == '/start':
            self.wfile.write(b'HTTP/1.1 103 Early Hints\r\nLink: </ignored>; rel=preload\r\n'
                             b'Set-Cookie: ignored=yes; Secure\r\nContent-Security-Policy: script-src \'none\'\r\n\r\n')
            self.send_response(302)
            self.send_header('Location', 'finish')
            self.send_header('Content-Length', '0')
            self.end_headers()
            return
        if self.path == '/sheets':
            # The first rule is beyond four IPC chunks. The next sheet fits
            # alone but exceeds the remaining decoded budget by one byte.
            body = (b'<title>CSS boundary</title><link rel="stylesheet" href="/large.css">'
                    b'<link rel="stylesheet" href="/excess.css"><h1>CSS boundary</h1>')
            self.send_response(200)
            self.send_header('Content-Type', 'text/html')
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        if self.path in ('/large.css', '/excess.css'):
            first = self.path == '/large.css'
            size = 5 * 524288 if first else 3 * 524288 + 1
            rule = b'body{background:#235a81}' if first else b'body{background:#ac1234!important}'
            # A partial prefix of the second response must never be parsed.
            body = gzip.compress(rule.rjust(size) if first else rule.ljust(size))
            self.send_response(200)
            self.send_header('Content-Type', 'text/css')
            self.send_header('Content-Encoding', 'gzip')
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        if self.path == '/article':
            # Deliver a complete streamed GET before an expensive foreground
            # callback stalls a refresh. A new passive worker must neither
            # submit this request again nor run the timer a second time.
            body = (b'<title>Read this article</title><style>body{background:#eee}'
                    b'h1{margin:0}section{height:510px}</style><section><h1>Opening section</h1>'
                    b'<p>Scroll down to read the second section.</p></section>'
                    b'<section style="background:#3366aa;color:white"><h1>Second section</h1></section>'
                    b'<script>document.body.style.background="#097452";'
                    b'setTimeout(()=>{const end=Date.now()+24000;while(Date.now()<end){}},1200)</script>'
                    + b' ' * 32768)
            self.send_response(200)
            self.send_header('Content-Type', 'text/html')
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            self.wfile.write(body[:16384])
            self.wfile.flush()
            time.sleep(.25)
            self.wfile.write(body[16384:])
            return
        if self.path == '/json':
            assert 'application/json' in self.headers['Accept']
            body = gzip.compress(b'{"source":"<style>body{background:#097452}</style>'
                                 b'<img src=/unexpected><script>document.title=123</script>'
                                 b'&amp; must remain literal. ' + b'Inert JSON text. ' * 30 + b'"}')
            self.send_response(200)
            self.send_header('Content-Type', 'application/json; charset=utf-8')
            self.send_header('Content-Encoding', 'gzip')
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        if self.path != '/finish':
            self.send_error(404)
            return
        body = gzip.compress(b'<title>Hints test</title><style>body{color:white}</style>'
                             b'<h1>Redirect complete</h1><p>Gzip and chunked transfer decoded.</p>'
                             b'<script>document.body.style.background="#097452"</script>')
        self.send_response(200)
        self.send_header('Content-Type', 'text/html')
        self.send_header('Content-Encoding', 'gzip')
        self.send_header('Transfer-Encoding', 'chunked')
        self.end_headers()
        for chunk in (body[:8], body[8:]):
            self.wfile.write(b'%x\r\n' % len(chunk) + chunk + b'\r\n')
        self.wfile.write(b'0\r\n\r\n')


def main():
    with tempfile.TemporaryDirectory() as directory, ThreadingHTTPServer(('127.0.0.1', 0), Hints) as server:
        context = build(Path(directory))
        server.socket = context.wrap_socket(server.socket, server_side=True)
        server.requests = []
        threading.Thread(target=server.serve_forever, daemon=True).start()
        q = browser.machine('1536M', monitor_port=45932)
        try:
            browser.boot(q)
            browser.visit(q, f'10.0.2.2:{server.server_port}/start')
            for _ in range(10):
                time.sleep(1)
                pixels = browser.shot(q, 'early-hints')
                if pixels.count(bytes.fromhex('097452')) > 10000:
                    break
            assert server.requests == [('/start', None), ('/finish', None)], server.requests
            assert pixels.count(bytes.fromhex('097452')) > 10000, 'Script did not run'
            print('PASS verified TLS, 103 isolation, redirect, chunked gzip, JS')
            browser.visit(q, f'10.0.2.2:{server.server_port}/json')
            for _ in range(12):
                time.sleep(1)
                pixels = browser.shot(q, 'inert-json')
                if browser.has_paragraph(pixels) and pixels.count(bytes.fromhex('097452')) < 100:
                    break
            else:
                raise AssertionError('JSON was not displayed as inert text')
            time.sleep(1)
            assert server.requests[2:] == [('/json', None)], server.requests
            print('PASS JSON negotiation, compressed inert text, no image request')
            browser.visit(q, f'10.0.2.2:{server.server_port}/article')
            time.sleep(5)
            first = browser.shot(q, 'article-first')
            assert first.count(bytes.fromhex('097452')) > 10000, 'Interactive page did not start'
            time.sleep(23)
            restored = browser.shot(q, 'article-recovery')
            assert restored.count(bytes.fromhex('097452')) < 100, 'Original frame stayed frozen'
            browser.key(q, 'pgdn')
            time.sleep(3)
            second = browser.shot(q, 'article-scroll')
            assert server.requests[3:] == [('/article', None)], server.requests
            assert second.count(bytes.fromhex('3366aa')) > 10000, 'Page Down failed after timeout'
            assert second.count(bytes.fromhex('097452')) < 100, 'Scripts ran again'
            print('PASS single verified GET, passive recovery, Page Down')
            browser.visit(q, f'10.0.2.2:{server.server_port}/sheets')
            for _ in range(25):
                time.sleep(1)
                pixels = browser.shot(q, 'css-boundary')
                if len(server.requests) >= 7 and pixels.count(bytes.fromhex('235a81')) > 10000:
                    break
            else:
                raise AssertionError(('Large CSS did not render', server.requests))
            time.sleep(3)
            pixels = browser.shot(q, 'css-settled')
            assert sorted(server.requests[4:]) == [('/excess.css', None), ('/large.css', None), ('/sheets', None)]
            assert pixels.count(bytes.fromhex('235a81')) > 10000
            assert pixels.count(bytes.fromhex('ac1234')) < 100
            print('PASS five CSS chunks and atomic rejection above aggregate budget')
        finally:
            q.close()
            server.shutdown()


if __name__ == '__main__':
    main()
