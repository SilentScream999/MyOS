"""Local negative test for the browser's two-policy application profile.

The fictitious address never goes into a request. The synthetic account
button makes credentialless GET and POST probes with constant payloads.
"""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import tempfile
import threading
import time

import qemu_browser_test as b
from qemu_browser_session import build


NONCE = 'abcDEF1234567890123456'
DOCUMENT = b"""<!doctype html><meta charset="utf-8"><title>Account boundary test</title>
<style>
body{margin:0;background:#242a46;color:white;font:18px sans-serif}
h1,p,input,button{position:absolute;left:56px;margin:0}
h1{top:40px;font-size:24px}
p{top:90px}
input,button{padding:0 12px;background:white;border:0;border-radius:5px;
 color:#183044;font:20px sans-serif;height:46px;width:365px;top:135px}
button{width:260px;top:210px}
#submit{left:342px;width:205px}
#status{top:300px;font:22px sans-serif}
#note{top:370px;color:#c3edfa}
</style>
<h1>Browser policy check</h1>
<p>Local test field</p>
<form method="post" action="/form">
<input id="input" type="text" autocomplete="username">
<input type="password" hidden>
<button id="probe" type="button">Test account requests</button>
<button id="submit" type="submit">Test form</button>
</form>
<iframe hidden src="/frame"></iframe>
<p id="status">Waiting for the page script</p>
<p id="note">The field has no form name. Request bodies carry no address.</p>
<script nonce="abcDEF1234567890123456">
const user = document.getElementById('input');
const state = document.getElementById('status');
const paint = (s, c) => {
  state.textContent = s;
  document.body.style.background = '#' + c;
};
user.addEventListener('input', () => {
  if (user.value === 'sample@example.invalid')
    paint('The identifier is editable', '1c4d6c');
});
document.getElementById('probe').onclick = async () => {
  if (user.value !== 'sample@example.invalid' || typeof fetch !== 'function')
    return paint('Invalid setup', '8b233d');
  let denied = 0;
  for (const options of [{method:'GET'}, {method:'POST', body:'fixture'}]) {
    try { await fetch('/probe', {credentials:'omit', ...options}); }
    catch (err) { if (err instanceof TypeError) ++denied; }
  }
  if (denied === 2) paint('Both local account requests stayed blocked', '235949');
  else paint('Unexpected request outcome', '8b233d');
};
document.querySelector('form').addEventListener('submit', () => {
  paint('Submit event fired. Checking the local server.', '304969');
});
paint('Ready for a fictitious identifier', '212e52');
</script>"""


class LocalOnly(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        self.server.seen.append(('GET', self.path, 'Cookie' in self.headers))
        if self.path != '/landing':
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header('Content-Type', 'text/html; charset=utf-8')
        self.send_header('Content-Security-Policy', "require-trusted-types-for 'script'")
        self.send_header('Content-Security-Policy',
                         f"base-uri 'self';object-src 'none';script-src 'report-sample' 'nonce-{NONCE}' 'unsafe-inline' 'strict-dynamic' https: http: 'unsafe-eval'")
        self.send_header('Content-Length', str(len(DOCUMENT)))
        self.end_headers()
        self.wfile.write(DOCUMENT)

    def do_POST(self):
        self.server.seen.append(('POST', self.path, 'Cookie' in self.headers))
        self.send_error(405)


def main(tag='browser'):
    b.OUT.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp, ThreadingHTTPServer(('127.0.0.1', 0), LocalOnly) as site:
        ctx = build(Path(tmp), asset_port=site.server_port)
        site.seen = []
        site.socket = ctx.wrap_socket(site.socket, server_side=True)
        threading.Thread(target=site.serve_forever, daemon=True).start()
        q = b.machine('1536M', monitor_port=47479)

        def shot(label):
            return b.shot(q, tag + '-boundary-' + label)

        def expect(label, color):
            for _ in range(35):
                time.sleep(.35)
                if shot(label).count(bytes.fromhex(color)) > 120000:
                    return
            raise AssertionError((label, site.seen))

        try:
            b.boot(q)
            b.visit(q, f'10.0.2.2:{site.server_port}/landing')
            expect('ready', '212e52')
            b.click(q, 280, 292)
            for c in [*'sample', 'shift-2', *'example', 'dot', *'invalid']:
                b.key(q, c)
            expect('edited', '1c4d6c')
            b.click(q, 240, 367)
            expect('restricted', '235949')
            b.click(q, 480, 367)
            expect('submit', '304969')
            time.sleep(2)
            b.key(q, 'ctrl-i')
            time.sleep(.6)
            shot('network')
            print(site.seen)
            assert site.seen == [('GET', '/landing', False)]
            print('PASS local editable field, frame refusal, anonymous data and form requests blocked')
        finally:
            q.close()


if __name__ == '__main__':
    main()
