#!/usr/bin/env python3
"""Native TLS/HTTPS interoperability and UI checks; generate all test keys locally."""
import datetime
import io
import ipaddress
from pathlib import Path
import re
import socket
import ssl
import struct
import subprocess
import tarfile
import tempfile
import threading
import time
import os
from cryptography import x509
from cryptography.hazmat.primitives import hashes,serialization
from cryptography.hazmat.primitives.asymmetric import ec,rsa
from cryptography.x509.oid import NameOID
import qemu_storage_smoke as smoke
from qemu_network_common import wait_shell,wait_task
from run_explorer_tests import save_png

ROOT,OUT=smoke.ROOT,smoke.OUT
INC=['-I.','-Iuser/tls/libc','-Ithird_party/mbedtls/include','-Ithird_party/mbedtls/library',
     '-Ithird_party/mbedtls/tf-psa-crypto/include','-Ithird_party/mbedtls/tf-psa-crypto/drivers/builtin/include']
FLAGS=['-std=c++20','-O2','-g','-ffreestanding','-fno-builtin','-fno-exceptions','-fno-rtti',
       '-fno-stack-protector','-fno-pic','-fno-pie','-mno-red-zone','-nostdlibinc','-target','x86_64-elf',
       '-DMBEDTLS_CONFIG_FILE="user/tls/config.h"','-DTF_PSA_CRYPTO_CONFIG_FILE="user/tls/crypto_config.h"']

def main():
    OUT.mkdir(exist_ok=True);private=OUT/'tls-fixtures';private.mkdir(exist_ok=True)
    now=datetime.datetime.utcnow();body=bytes((i*13)&255 for i in range(131117));servers=[];sni=[];requests=[]
    def key():return ec.generate_private_key(ec.SECP256R1())
    def certificate(name,public,issuer,signer,ca=False,kind='valid'):
        subject=x509.Name([x509.NameAttribute(NameOID.COMMON_NAME,name)])
        before=now-datetime.timedelta(days=2);after=now+datetime.timedelta(days=30)
        if kind=='expired':after=now-datetime.timedelta(days=1)
        if kind=='future':before=now+datetime.timedelta(days=1)
        builder=x509.CertificateBuilder().subject_name(subject).issuer_name(issuer or subject).public_key(public).serial_number(x509.random_serial_number()).not_valid_before(before).not_valid_after(after)
        builder=builder.add_extension(x509.BasicConstraints(ca=ca,path_length=1 if ca else None),critical=True)
        if not ca:
            names=[x509.DNSName('native-test.invalid')]
            if kind!='wrong':names.append(x509.IPAddress(ipaddress.ip_address('10.0.2.2')))
            builder=builder.add_extension(x509.SubjectAlternativeName(names),critical=False)
            builder=builder.add_extension(x509.ExtendedKeyUsage([x509.oid.ExtendedKeyUsageOID.SERVER_AUTH]),critical=False)
        return builder.sign(signer,hashes.SHA256())
    ca_key=key();ca=certificate('WyzarOS ephemeral test CA',ca_key.public_key(),None,ca_key,True)
    other_key=key();other_ca=certificate('WyzarOS untrusted ephemeral CA',other_key.public_key(),None,other_key,True)
    pem=ca.public_bytes(serialization.Encoding.PEM)
    def c_array(name,data):return f'static const unsigned char {name}[] = '+''.join('"'+''.join('\\%03o'%b for b in data[i:i+64])+'"\n' for i in range(0,len(data),64))+';\n'
    (private/'roots.h').write_text(c_array('tls_roots',pem))
    def context(kind='valid',version=13,rsa_key=False):
        private_key=rsa.generate_private_key(public_exponent=65537,key_size=2048) if rsa_key else key()
        signer=other_key if kind=='untrusted' else ca_key;issuer=other_ca if kind=='untrusted' else ca
        cert=certificate('native-test.invalid',private_key.public_key(),issuer.subject,signer,False,kind)
        stem=f'{kind}-{version}-{rsa_key}';certfile=private/(stem+'.pem');keyfile=private/(stem+'.key')
        certfile.write_bytes(cert.public_bytes(serialization.Encoding.PEM)+issuer.public_bytes(serialization.Encoding.PEM))
        keyfile.write_bytes(private_key.private_bytes(serialization.Encoding.PEM,serialization.PrivateFormat.PKCS8,serialization.NoEncryption()));keyfile.chmod(0o600)
        ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER);ctx.load_cert_chain(certfile,keyfile)
        ctx.minimum_version=ctx.maximum_version=ssl.TLSVersion.TLSv1_2 if version==12 else ssl.TLSVersion.TLSv1_3
        ctx.set_alpn_protocols(['http/1.1']);ctx.set_servername_callback(lambda conn,name,context:sni.append(name))
        return ctx
    class Server:
        def __init__(self,ctx,plain=False):
            self.ctx=ctx;self.plain=plain;self.stop=False;self.errors=[];self.socket=socket.socket();self.socket.bind(('127.0.0.1',0));self.socket.listen(8);self.socket.settimeout(.25);self.port=self.socket.getsockname()[1]
            self.thread=threading.Thread(target=self.run,daemon=True);self.thread.start();servers.append(self)
        def run(self):
            while not self.stop:
                try:raw,_=self.socket.accept()
                except socket.timeout:continue
                except OSError:break
                try:
                    raw.settimeout(8)
                    if self.plain:
                        with raw:raw.recv(4096);raw.sendall(b'HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n')
                        continue
                    with self.ctx.wrap_socket(raw,server_side=True) as conn:
                        request=b''
                        while b'\r\n\r\n' not in request and len(request)<4096:
                            block=conn.recv(4096)
                            if not block:break
                            request+=block
                        if not request:continue
                        requests.append(request);path=request.split(b' ',2)[1].decode('ascii');clean=True
                        if path in ('/fixed','/payload','/dns','/race','/clock'):
                            wire=f'HTTP/1.1 200 OK\r\nContent-Length: {len(body)}\r\n\r\n'.encode()+body
                        elif path=='/chunked':wire=b'HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n4;foo=bar\r\nWYZ!\r\n3\r\nabc\r\n0\r\nX-Test: yes\r\n\r\n'
                        elif path=='/truncated-length':wire=b'HTTP/1.1 200 OK\r\nContent-Length: 100\r\n\r\nshort'
                        elif path=='/truncated-chunk':wire=b'HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n8\r\nshort'
                        elif path in ('/closed','/abrupt'):
                            wire=b'HTTP/1.1 200 OK\r\n\r\nWYZ!abc';clean=path=='/closed'
                        elif path=='/downgrade':wire=b'HTTP/1.1 302 Found\r\nLocation: http://native-test.invalid/file\r\nContent-Length: 0\r\n\r\n'
                        elif path=='/redirect':wire=f'HTTP/1.1 302 Found\r\nLocation: https://10.0.2.2:{self.port}/payload\r\nContent-Length: 0\r\n\r\n'.encode()
                        elif path=='/relative':wire=b'HTTP/1.1 302 Found\r\nLocation: /payload\r\nContent-Length: 0\r\n\r\n'
                        elif path=='/loop':wire=b'HTTP/1.1 302 Found\r\nLocation: /loop\r\nContent-Length: 0\r\n\r\n'
                        elif path=='/oversized':wire=b'HTTP/1.1 200 OK\r\nContent-Length: 67108865\r\n\r\n'
                        elif path=='/ambiguous':wire=b'HTTP/1.1 200 OK\r\nContent-Length: 0\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n'
                        elif path=='/reader/index':
                            wire=b'HTTP/1.1 302 Found\r\nLocation: ../article\r\nContent-Length: 0\r\n\r\n'
                        elif path=='/article':
                            wire=b'HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=UTF-8\r\nTransfer-Encoding: chunked\r\n\r\n3\r\n<p>\r\n6\r\nHi</p>\r\n0\r\n\r\n'
                        elif path=='/slow':
                            conn.sendall(b'HTTP/1.1 200 OK\r\nContent-Length: 131117\r\n\r\n')
                            for i in range(0,len(body),1024):
                                if self.stop:break
                                conn.sendall(body[i:i+1024]);time.sleep(.05)
                            wire=b''
                        else:raise AssertionError('Unexpected fixture path')
                        # Small writes force TLS record and HTTP framing splits.
                        for at in range(0,len(wire),997):conn.sendall(wire[at:at+997])
                        if clean:
                            try:conn.unwrap().close()
                            except (OSError,ssl.SSLError):pass
                        else:os.close(conn.detach())
                except (OSError,ssl.SSLError):pass # Negative certificates, cancellation and early framing rejection.
                except Exception as error:self.errors.append(type(error).__name__)
    valid12=Server(context(version=12,rsa_key=True));valid13=Server(context())
    wrong=Server(context('wrong'));expired=Server(context('expired'));future=Server(context('future'));untrusted=Server(context('untrusted'));plain=Server(None,True)
    cases=[(valid12,'/fixed',1,1,'0',0),(valid13,'/fixed',1,1,'0',0),(valid13,'/dns',1,1,'0',1),
        (wrong,'/fixed',0,0,'MBEDTLS_X509_BADCERT_CN_MISMATCH',0),
        (expired,'/fixed',0,0,'MBEDTLS_X509_BADCERT_EXPIRED',0),(future,'/fixed',0,0,'MBEDTLS_X509_BADCERT_FUTURE',0),
        (untrusted,'/fixed',0,0,'MBEDTLS_X509_BADCERT_NOT_TRUSTED',0),(plain,'/fixed',0,0,'0',0),
        (valid13,'/truncated-length',0,0,'0',0),(valid13,'/truncated-chunk',0,0,'0',0),
        (valid13,'/closed',1,0,'0',0),(valid13,'/abrupt',0,0,'0',0),(valid13,'/chunked',1,0,'0',0),
        (valid13,'/downgrade',0,0,'0',0),(valid13,'/redirect',1,1,'0',0),(valid13,'/relative',1,1,'0',0),
        (valid13,'/loop',0,0,'0',0),(valid13,'/oversized',0,0,'0',0),(valid13,'/ambiguous',0,0,'0',0),
        (valid13,'/fixed',0,0,'0',2),(valid13,'/race',0,0,'0',3),(valid13,'/clock',0,0,'0',4),
        (valid13,'/reader/index',1,0,'0',5),(valid13,'/article',0,0,'0',6),
        (valid13,'/chunked',0,0,'0',5),(valid13,'/downgrade',0,0,'0',5),
        (wrong,'/article',0,0,'MBEDTLS_X509_BADCERT_CN_MISMATCH',5)]
    config=c_array('tls_test_roots',pem)+'struct TlsCase {unsigned port;const char* path;bool success,patterned;unsigned flags,mode;};\nstatic const TlsCase tls_cases[]={\n'
    config+=''.join(f'{{{server.port},"{path}",{success},{patterned},{flags},{mode}}},\n' for server,path,success,patterned,flags,mode in cases)+'};\n'
    (private/'config.h').write_text(config)
    obj=private/'probe.o';elf=private/'probe.elf';gui_obj=private/'gui.o';gui_elf=private/'gui.elf';gui_package=private/'https.wiz'
    for source,target,define in [('tests/tls_probe.cpp',obj,'-DTLS_TEST_CONFIG=".storage-test/tls-fixtures/config.h"'),('user/https.cpp',gui_obj,'-DHTTPS_ROOTS_HEADER=".storage-test/tls-fixtures/roots.h"')]:
        subprocess.run(['clang++',*FLAGS,*INC,define,'-c',source,'-o',str(target)],check=True)
    for source,target in [(obj,elf),(gui_obj,gui_elf)]:subprocess.run(['ld.lld','-nostdlib','-z','max-page-size=0x1000','-Ttext=0x400000',str(source),'build/tls/platform.o','build/tls/runtime.o','build/tls/libmbedtls.a','-o',str(target)],check=True)
    subprocess.run(['python3','tools/wiz_pack.py','pack','--elf',str(gui_elf),'--manifest','assets/apps/https/app.manifest','--icons','assets/icons/hicolor','-o',str(gui_package)],check=True,stdout=subprocess.DEVNULL)
    symbols={p[-1]:int(p[0],16) for line in subprocess.check_output(['nm','-n','-C','wyzar'],text=True).splitlines() if len(p:=line.split())>=3}
    probe={p[-1]:int(p[0],16) for line in subprocess.check_output(['nm','-n',str(elf)],text=True).splitlines() if len(p:=line.split())>=3}
    source=(ROOT/'src/core/task.h').read_text();at=source.index('enum class TaskState');enum=source[at:source.index('};',at)+2]
    task='struct Task {'+source.split('struct Task {',1)[1].split('\n};',1)[0]+'\n};';task=task.replace('pid_t','uint32_t').replace('file*','void*')
    helper=private/'layout.cpp';binary=private/'layout';fds=re.search(r'#define MAX_FDS (\d+)',source)[1]
    helper.write_text('#include <cstdint>\n#include <cstddef>\n#include <cstdio>\n#define MAX_FDS '+fds+'\n'+enum+'\n'+task+'\nint main(){printf("%zu %zu %zu",offsetof(Task,cr3),offsetof(Task,next),offsetof(Task,executable));}\n')
    subprocess.run(['clang++','-std=c++20',str(helper),'-o',str(binary)],check=True);cr3_at,next_at,exec_at=map(int,subprocess.check_output([str(binary)]).split())
    with tempfile.TemporaryDirectory(prefix='tls-iso-',dir=OUT) as directory:
        stage=Path(directory);(stage/'boot').mkdir()
        for target,source in [('wyzar','wyzar'),('init.elf','build/init.elf')]: (stage/'boot'/target).write_bytes((ROOT/source).read_bytes())
        with tarfile.open(ROOT/'initrd.tar') as original,tarfile.open(stage/'boot/initrd.tar','w',format=tarfile.USTAR_FORMAT) as output:
            for item in original:
                if item.name.lstrip('./')=='bin/https.wiz':continue
                output.addfile(item,original.extractfile(item) if item.isfile() else None)
            for name,data in [('bin/tls_probe.elf',elf.read_bytes()),('bin/https.wiz',gui_package.read_bytes())]:
                item=tarfile.TarInfo(name);item.size=len(data);output.addfile(item,io.BytesIO(data))
        for target in ('limine.conf','limine-uefi-cd.bin'):(stage/target).write_bytes((ROOT/('limine/'+target if target.endswith('.bin') else target)).read_bytes())
        smoke.ISO_PATH=private/'tls-test.iso';smoke.BOOT_ISO=True
        subprocess.run(['xorriso','-as','mkisofs','--efi-boot','limine-uefi-cd.bin','-efi-boot-part','--efi-boot-image','--protective-msdos-label',str(stage),'-o',str(smoke.ISO_PATH)],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    try:
        for entropy,hardware_aes in ((True,True),(False,True),(True,False)):
            cpu='max,-aes' if not hardware_aes else 'max' if entropy else 'max,-rdrand,-rdseed';rtc=(now-datetime.timedelta(hours=6)).strftime('%Y-%m-%dT%H:%M:%S')
            q=smoke.Qemu(storage=False,resolution=(1280,800),extra_args=('-netdev','user,id=network','-device','rtl8139,netdev=network','-cpu',cpu,'-smp','4','-rtc','base='+rtc));q.sock.settimeout(20)
            def memory(address,size):
                path=private/'memory.bin';q.command('stop')
                try:assert not q.monitor(f'memsave 0x{address:x} {size} "{path}"');return path.read_bytes()
                finally:q.command('cont')
            def number(address,size=8):return int.from_bytes(memory(address,size),'little')
            def wait(check,label,seconds=180):
                deadline=time.monotonic()+seconds
                while time.monotonic()<deadline:
                    if check():return
                    time.sleep(.1)
                raise AssertionError(label)
            def windows():
                count=number(symbols['g_window_count'],4);pointers=memory(symbols['g_window_list'],count*8);result={}
                for (pointer,) in struct.iter_unpack('<Q',pointers):
                    if pointer:
                        record=memory(pointer,384);result[record[4:68].split(b'\0')[0].decode(errors='replace')]=struct.unpack_from('<iiii',record,324)
                return result
            def key(code):q.monitor('sendkey '+code+' 60');time.sleep(.15)
            def type_text(value):
                codes={'/':'slash','.':'dot',':':'shift-semicolon','-':'minus','_':'shift-minus',' ':'spc'}
                for char in value:
                    assert not q.monitor('sendkey '+codes.get(char,char)+' 40');time.sleep(.09)
                time.sleep(.1)
            def click(x,y):
                left,top,_,_=windows()['HTTPS Download'];x+=left;y+=top
                for _ in range(100):
                    dx=x-number(symbols['g_mouse_x'],4);dy=y-number(symbols['g_mouse_y'],4)
                    if abs(dx)<=1 and abs(dy)<=1:break
                    q.monitor(f'mouse_move {max(-80,min(80,dx))} {max(-80,min(80,dy))}');time.sleep(.015)
                else:raise AssertionError('Mouse did not reach HTTPS control')
                q.monitor('mouse_button 1');time.sleep(.08);q.monitor('mouse_button 0');time.sleep(.15)
            def fill(path,destination):
                click(120,50);key('ctrl-a');type_text(f'https://10.0.2.2:{valid12.port}{path}')
                click(120,120);key('ctrl-a');q.type(destination,pause=.1);click(70,172)
            try:
                for _ in range(140):
                    time.sleep(.5)
                    try:log=q.capture('tls-boot-'+str(entropy))
                    except AssertionError:continue
                    if '[wm] Shell task started inside WM frame.' in log:break
                else:raise AssertionError('TLS fixture boot failed')
                wait_shell(number,symbols);q.type('run /bin/tls_probe.elf\n',pause=.5)
                task_at=wait_task(number,memory,symbols,next_at,exec_at,'/bin/tls_probe.elf');cr3=number(task_at+cr3_at)&~4095
                def user_number(name):
                    address=probe[name];table=cr3
                    for shift in (39,30,21,12):
                        entry=number(0xffff800000000000+table+((address>>shift)&511)*8);assert entry&1;table=entry&0x000ffffffffff000
                    return number(0xffff800000000000+table+(address&4095),4)
                def message():
                    address=probe['tls_probe_message'];result=b''
                    while len(result)<192:
                        va=address+len(result);table=cr3
                        for shift in (39,30,21,12):
                            entry=number(0xffff800000000000+table+((va>>shift)&511)*8);assert entry&1;table=entry&0x000ffffffffff000
                        result+=memory(0xffff800000000000+table+(va&4095),min(192-len(result),4096-(va&4095)))
                    return result.split(b'\0')[0].decode(errors='replace')
                if entropy and hardware_aes:
                    wait(lambda:user_number('tls_probe_stage')==100 or user_number('tls_probe_result')!=1,'TLS interoperability matrix',240)
                    assert user_number('tls_probe_result')==1,('Native TLS probe failed',user_number('tls_probe_result'),user_number('tls_probe_stage'),hex(user_number('tls_probe_detail')),hex(user_number('tls_probe_flags')),message())
                    print('PASS: native TLS/HTTPS certificate, framing, redirect, cancellation and publication matrix',flush=True)
                    wait(lambda:'HTTPS Download' in windows(),'HTTPS GUI launch');fill('/fixed','/home/gui-download.bin')
                    wait(lambda:user_number('tls_probe_stage')==101 or user_number('tls_probe_result')!=1,'HTTPS GUI download')
                    assert user_number('tls_probe_result')==1,('GUI download failed',user_number('tls_probe_result'))
                    q.command('screendump',{'filename':str(private/'gui-complete.ppm')});save_png(private/'gui-complete.ppm',private/'gui-complete.png')
                    fill('/slow','/home/gui-cancel.bin');wait(lambda:user_number('tls_probe_stage')==102 or user_number('tls_probe_result')!=1,'GUI partial file creation');key('esc')
                wait(lambda:user_number('tls_probe_result')!=1,'TLS completion')
                assert user_number('tls_probe_result')==(0x7203 if not hardware_aes else 0x7201 if entropy else 0x7202),('Native TLS result',user_number('tls_probe_result'),user_number('tls_probe_stage'),hex(user_number('tls_probe_detail')),hex(user_number('tls_probe_flags')),message())
                q.capture('tls-complete-'+str(entropy))
                print('PASS: QEMU '+('software AES fallback completes a verified TLS download without AES-NI' if not hardware_aes else 'public CA parsing, TLS 1.2 RSA/TLS 1.3 ECDSA, IP/DNS/SNI verification, wrong/expired/future/untrusted certificate rejection, HTTP truncation/framing/redirect bounds, cancellation, destination races, changed UTC, native GUI download and Esc cleanup' if entropy else 'missing hardware entropy rejects HTTPS without publishing a file'),flush=True)
            finally:
                try:q.close()
                except (TimeoutError,subprocess.TimeoutExpired):q.proc.kill();q.proc.wait(timeout=5)
        assert 'native-test.invalid' in sni,'SNI was not sent'
        assert requests and all(b'Accept-Encoding: identity\r\n' in request and b'Connection: close\r\n' in request for request in requests)
        assert not any(server.errors for server in servers)
    finally:
        for server in servers:server.stop=True;server.socket.close()
        for server in servers:server.thread.join(2)

if __name__=='__main__':main()
