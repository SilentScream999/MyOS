"""Edit a single email input with physical keys and keep restricted forms local."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import subprocess
import tempfile
import threading
import time

import qemu_browser_test as b
from qemu_browser_session import build


page="""<!doctype html><meta charset=utf-8><title>Local keyboard test</title>
<style>body {margin:0;background:#223253;color:white;font:16px sans-serif}h1{font-size:25px}main{margin:32px 58px}input,button{font:20px sans-serif;height:42px;width:400px;border:0;background:white;color:#132743;border-radius:4px;padding:0 10px;display:block}input{position:absolute;left:58px}#email{top:126px}#plain{top:232px}#switched{top:335px}small{display:block;position:absolute;left:58px}strong{font-size:16px;color:#c6fff6}</style>
<main><h1>Wyzar &nbsp;/&nbsp; Local keyboard test</h1>
<strong id=state>Email and ordinary text</strong>
<form action="/forbidden" method=post><small style="top:100px">Email field</small>
<input id=email name=address type=email autocomplete=off maxlength=24>
<small style="top:207px">Text field with a hidden password control</small>
<input id=plain type=text autocomplete=username>
<input type=password style="display:none" autocomplete=off>
<small style="top:309px">Field that becomes read-only on the next key</small>
<input id=switched type=text>
</form></main>
<script>
let email=document.querySelector('#email'),plain=document.querySelector('#plain'),change=document.querySelector('#switched'),events=0,prevented=false,finished=false;
function mark(color,text){document.body.style.background='#'+color;document.querySelector('#state').textContent=text}
email.addEventListener('beforeinput',e=>{if(e.data==='q'){e.preventDefault();prevented=true;mark('453351','Cancelled beforeinput')}});
email.oninput=()=>{events++;
 if(email.value==='sample@example.invalid'&&email.validity.valid){finished=true;mark('215950','Email edited and valid, '+events+' input events')}
 else if(finished&&email.value==='')mark('2e4c6c','Selection cleared')
 else mark('2d4a58','Editing · '+events+' input events')
};
plain.oninput=()=>{if(plain.value==='sample@example.invalid')mark('155065','Text edited, no submission')};
plain.onkeydown=e=>{if(e.key==='Enter')mark('364b7b','Enter pressed on restricted form')};
change.onkeydown=e=>{change.readOnly=true;setTimeout(()=>mark(change.value?'962929':'236052',change.value?'Unexpected edit':'Blocked edit after mode change'),180)};
mark('25416a','Ready · two independent content security policies');
</script>"""


class Local(BaseHTTPRequestHandler):
    def log_message(self,*args):pass
    def do_GET(self):
        self.server.paths.append(self.path)
        if self.path=='/form':data=page
        elif self.path=='/open':data="""<!doctype html><title>Open text search</title><body style="background:#416b90"><form method=get action="/accepted"><input style="position:absolute;left:50px;top:110px;width:360px;height:52px" type=text name=query></form>"""
        elif self.path=='/accepted?query=ok':data='<!doctype html><title>Success</title><body style="background:#126157"><h1>Local navigation passed</h1>'
        else:self.send_error(404);return
        raw=data.encode()
        self.send_response(200)
        self.send_header('Content-Type','text/html; charset=utf-8')
        self.send_header('Content-Length',str(len(raw)))
        if self.path=='/form':
            self.send_header('Content-Security-Policy',"default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'")
            self.send_header('Content-Security-Policy',"form-action 'none'; frame-src 'none'; connect-src 'none'")
        self.end_headers();self.wfile.write(raw)
    def do_POST(self):
        self.server.paths.append('POST');self.send_error(405)


def main(tag='browser'):
    b.OUT.mkdir(parents=True, exist_ok=True)
    def type_keys(s):
        for c in s:
            b.key(q,{'@':'shift-2','.':'dot'}.get(c,c))
    def shot(label):return b.shot(q,tag+'-mail-'+label)
    def until(label,color,steps=8):
        for i in range(steps):
            time.sleep(.35)
            pix=shot(label)
            if pix.count(bytes.fromhex(color))>100000:return True
        return False
    with tempfile.TemporaryDirectory() as tmp,ThreadingHTTPServer(('127.0.0.1',0),Local) as server:
        ctx=build(Path(tmp))
        server.paths=[]
        server.socket=ctx.wrap_socket(server.socket,server_side=True)
        threading.Thread(target=server.serve_forever,daemon=True).start()
        q=b.machine('1536M',monitor_port=47469)
        try:
            b.boot(q)
            def visit(path):b.visit(q,f'10.0.2.2:{server.server_port}/'+path)
            visit('form')
            assert until('ready','25416a',30)
            b.click(q,273,281);time.sleep(.5);type_keys('q')
            cancel=until('cancel','453351',4)
            print('beforeinput cancelled',cancel)
            type_keys('sample@exampl.invalid')
            for _ in range(8):b.key(q,'left')
            type_keys('e')
            mail=until('email','215950')
            print('email edit',mail)
            b.key(q,'ctrl-a');b.key(q,'backspace')
            erase=until('cleared','2e4c6c',5)
            print('clear',erase)
            b.click(q,273,385);time.sleep(.5);type_keys('sample@example.invalid')
            text=until('plain','155065')
            b.key(q,'ret');enter=until('held','364b7b',5)
            print('text control',text,'Enter suppressed',enter)
            assert server.paths==['/form'],server.paths
            b.click(q,273,487);time.sleep(.6);type_keys('z')
            guarded=until('protected','236052',6)
            print('read-only transition prevented edit',guarded)
            assert server.paths==['/form'],server.paths
            visit('open');assert until('open','416b90',28)
            b.click(q,215,269);time.sleep(.6)
            type_keys('ok');b.key(q,'ret')
            assert until('accepted','126157',25)
            print('PASS explicit local text GET')
            assert server.paths==['/form','/open','/accepted?query=ok']
            assert mail and erase and cancel and text and enter and guarded
            print('PASS keyboard editing, cancellation, dual CSP and no restricted submission')
        finally:
            print(server.paths)
            q.close()


if __name__ == '__main__':
    main()
