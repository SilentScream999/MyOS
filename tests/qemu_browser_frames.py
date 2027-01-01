"""Time invisible frame callbacks on a restricted local HTTPS page."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import tempfile
import threading
import time

import qemu_browser_test as b
from qemu_browser_session import build

javascript = b"""
addEventListener('load', () => {
    const start = performance.now();
    let frames = 0, timers = 0;
    function step() {
        ++frames;
        if (frames < 20) {
            setTimeout(() => { ++timers; requestAnimationFrame(step); }, 15);
            return;
        }
        const elapsed = Math.round(performance.now() - start);
        document.getElementById('result').textContent = frames + ' frames and ' + timers + ' timers in ' + elapsed + ' ms';
        document.body.style.background = '#14604c';
    }
    requestAnimationFrame(step);
});
"""


class QuietFrames(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        self.server.seen.append((self.path, self.headers.get('Cookie') is not None))
        if self.path == '/frames.js':
            typ, policies, data = 'text/javascript', [], javascript
        elif self.path == '/flow':
            typ = 'text/html'
            nonce = 'abcDEF1234567890123456'
            policies = ["require-trusted-types-for 'script'",
                        f"base-uri 'self';object-src 'none';script-src 'report-sample' 'nonce-{nonce}' 'unsafe-inline' 'strict-dynamic' https: http: 'unsafe-eval'"]
            data = f"""<!doctype html><meta charset="utf-8"><title>Quiet frames</title>
                <script src="https://10.0.2.2:{self.server.server_port}/frames.js" nonce="{nonce}"></script>
                <body style="background:#203454;color:white;font:19px sans-serif;margin:52px">
                <h1>Scheduled work</h1>
                <p id="result" style="font-size:24px">Waiting for 20 frames</p>
                <p>Each frame schedules the next through a 15 ms timer.</p>
                <p>Only the final callback changes the page.</p>""".encode()
        else:
            self.send_error(404)
            return
        self.send_response(200)
        for policy in policies:
            self.send_header('Content-Security-Policy', policy)
        self.send_header('Content-Type', typ)
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)


def main(tag='browser'):
    b.OUT.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp, ThreadingHTTPServer(('127.0.0.1', 0), QuietFrames) as server:
        context = build(Path(tmp), asset_port=server.server_port)
        server.seen = []
        server.socket = context.wrap_socket(server.socket, server_side=True)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        q = b.machine('1536M', monitor_port=47468)
        try:
            b.boot(q)
            b.visit(q, f'10.0.2.2:{server.server_port}/flow')
            start = time.monotonic()
            for i in range(90):
                time.sleep(.5)
                pix = b.shot(q, tag + '-frames')
                if pix.count(bytes.fromhex('14604c')) > 140000:
                    print('PASS 20 callbacks and 19 timers', round(time.monotonic() - start, 2), 's after visit')
                    break
            else:
                raise AssertionError('No completion marker')
            assert server.seen == [('/flow', False), ('/frames.js', False)], server.seen
        finally:
            q.close()


if __name__ == '__main__':
    main()
