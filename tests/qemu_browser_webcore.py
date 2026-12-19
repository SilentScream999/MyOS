"""Drive the real Browser UI against a live, temporary HTTPS origin."""
from pathlib import Path
import sys
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import qemu_browser_test as browser
from qemu_browser_session import build


class Site(BaseHTTPRequestHandler):
    def do_GET(self):
        second = self.path == '/next'
        color = '157154' if second else '36538e'
        title = 'Second page' if second else 'WebCore online'
        page = f"""<!doctype html><title>{title}</title>
<style>body{{background:#{color};color:white;font:22px sans-serif;padding:32px}}
a{{color:white;display:block;width:250px;background:#502760;padding:20px}}</style>
<a href="/next">Next page</a><h1>{title}</h1><p>Sent by a live HTTPS server.</p>
<script>document.body.style.background='red'</script>""".encode()
        self.send_response(200)
        self.send_header('Content-Type', 'text/html')
        self.send_header('Content-Length',str(len(page)))
        self.end_headers()
        self.wfile.write(page)


def wait_page(q, label, color):
    for _ in range(35):
        time.sleep(.55)
        pixels=browser.shot(q,label)
        if pixels.count(bytes.fromhex(color))>180000:
            return
    raise AssertionError('No WebCore frame for '+label)


def has_public_text(pixels):
    body = browser.body(pixels)
    return sum(1 for i in range(0, len(body), 3) if max(body[i:i+3]) < 160) > 500


def main(worker, public):
    with tempfile.TemporaryDirectory() as directory, ThreadingHTTPServer(('127.0.0.1',0),Site) as server:
        context=build(Path(directory),worker,public)
        server.socket=context.wrap_socket(server.socket,server_side=True)
        threading.Thread(target=server.serve_forever,daemon=True).start()
        q=browser.machine('1536M',browser.OUT/'wyzar-webcore')
        try:
            browser.boot(q)
            if public:
                browser.visit(q,'example.org')
                for _ in range(35):
                    time.sleep(.6)
                    pixels=browser.shot(q,'webcore-public')
                    if pixels.count(bytes.fromhex('eeeeee'))>180000 and has_public_text(pixels):
                        print('PASS: public HTTPS example.org')
                        return
                raise AssertionError('Public page not verified')
            browser.visit(q,f'10.0.2.2:{server.server_port}/')
            wait_page(q,'webcore-first','36538e')
            browser.click(q,180,210)
            wait_page(q,'webcore-next','157154')
            browser.click(q,88,110)
            wait_page(q,'webcore-back','36538e')
            browser.click(q,122,110)
            wait_page(q,'webcore-forward','157154')
            print('PASS: HTTPS, restricted WebCore, link and history')
        finally:
            q.close()
            server.shutdown()


if __name__=='__main__':
    main(Path(sys.argv[1])/'page.stripped','--public' in sys.argv)
