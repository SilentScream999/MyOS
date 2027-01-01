"""Exercise lazy source reads of a large non-ASCII script in a disposable guest."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import gzip
import tempfile
import threading
import time

import qemu_browser_test as b
from qemu_browser_session import build

# Force a real UTF-8 decode. Several independently parsed functions ask
# for different intervals of the same source after an event loop boundary.
# No external site, real user information, video, or audio is involved.
def fixture():
    prefix = "/*" + "a" * 9_806_003 + " — */\n"
    funcs = [f"function test{i}() {{ return 'café {i}'; }}" for i in range(10)]
    body = """
addEventListener('load', () => {
    const start = performance.now();
    const tests = [%s];
    let n = 0;
    function step() {
        const value = tests[n]();
        if (value !== 'café ' + n || !tests[n].toString().includes(value))
            throw new Error('source mismatch');
        const elapsed = Math.round(performance.now() - start);
        document.getElementById('result').textContent =
            (++n) + ' source reads in ' + elapsed + ' ms';
        if (n === tests.length)
            document.body.style.background = '#14604c';
        else
            setTimeout(step, 250);
    }
    setTimeout(step, 250);
});
""" % ','.join(f'test{i}' for i in range(len(funcs)))
    return gzip.compress((prefix + '\n'.join(funcs) + body).encode())


javascript = fixture()


class SourceReads(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        self.server.seen.append((self.path, self.headers.get('Cookie') is not None))
        if self.path == '/bundle.js':
            typ, policies, data = 'text/javascript', [], javascript
        elif self.path == '/flow':
            typ = 'text/html'
            nonce = 'abcDEF1234567890123456'
            policies = ["require-trusted-types-for 'script'",
                        f"base-uri 'self';object-src 'none';script-src 'report-sample' 'nonce-{nonce}' 'unsafe-inline' 'strict-dynamic' https: http: 'unsafe-eval'"]
            data = f"""<!doctype html><meta charset="utf-8"><title>UTF-8 source</title>
                <script src="https://10.0.2.2:{self.server.server_port}/bundle.js" nonce="{nonce}"></script>
                <body style="background:#203454;color:white;font:19px sans-serif;margin:52px">
                <h1>UTF-8 source checks</h1>
                <p id="result" style="font-size:24px">Waiting for source reads</p>
                <p>Each timer uses a different lazy function from the same script.</p>
                <p>The source includes a UTF-8 em dash and accented text.</p>""".encode()
        else:
            self.send_error(404)
            return
        self.send_response(200)
        for policy in policies:
            self.send_header('Content-Security-Policy', policy)
        self.send_header('Content-Type', typ)
        if self.path == '/bundle.js':
            self.send_header('Content-Encoding', 'gzip')
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)


def main(tag='browser'):
    b.OUT.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp, ThreadingHTTPServer(('127.0.0.1', 0), SourceReads) as server:
        context = build(Path(tmp), asset_port=server.server_port)
        server.seen = []
        server.socket = context.wrap_socket(server.socket, server_side=True)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        q = b.machine('1536M', monitor_port=47471)
        try:
            b.boot(q)
            b.visit(q, f'10.0.2.2:{server.server_port}/flow')
            start = time.monotonic()
            for i in range(150):
                time.sleep(.5)
                pix = b.shot(q, tag + '-unicode')
                if pix.count(bytes.fromhex('14604c')) > 140000:
                    print('PASS 10 lazy source reads and values', round(time.monotonic() - start, 2), 's after visit')
                    break
            else:
                raise AssertionError('No completion marker')
            assert server.seen == [('/flow', False), ('/bundle.js', False)], server.seen
        finally:
            q.close()


if __name__ == '__main__':
    main()
