#!/usr/bin/env python3
"""Native password/UI/ABI/crypto integration with a synthetic AP, never a radio.

The debugger seeds a private owner session after discovery (tested separately
on hardware). Python independently verifies native M2/M4 and wraps M3 with
cryptography. No test hook/backdoor is compiled into the OS or app.
"""
import hashlib
import collections
import io
import tarfile
import hmac
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import time
from cryptography.hazmat.primitives.keywrap import aes_key_wrap
from cryptography.hazmat.primitives.ciphers.aead import AESCCM
import qemu_storage_smoke as smoke
from qemu_debug_memory import DebugMemory
from qemu_network_common import wait_shell,wait_task
ROOT,OUT=smoke.ROOT,smoke.OUT

def symbols(path):
    result={};client={}
    for line in subprocess.check_output(['nm','-n','-C',str(path)],text=True).splitlines():
        p=line.split(None,2)
        if len(p)<3:continue
        name=p[2];value=int(p[0],16);result[name]=value
        if name.startswith('wifi_client::'):client[name.removeprefix('wifi_client::')]=value
        elif name.startswith('(anonymous namespace)::'):
            short=name.removeprefix('(anonymous namespace)::');result[short]=value;result['settings_'+short]=value
    result.update(client);return result

def layout():
    s=(ROOT/'src/core/task.h').read_text();at=s.index('enum class TaskState');enum=s[at:s.index('};',at)+2]
    task=('struct Task {'+s.split('struct Task {',1)[1].split('\n};',1)[0]+'\n};').replace('pid_t','uint32_t').replace('file*','void*')
    fields={'task_state':('Task','state'),'task_cr3':('Task','cr3'),'task_next':('Task','next'),'task_exec':('Task','executable'),'task_pid':('Task','pid')}
    for kind,names in [('Session','owner generation state local_address rx first count received tx submitted acked confirmed persistent error'),('Packet','bytes data'),('ScanCache','owner generation state table preview preview_count preferred_length'),('ScanTable','count entries'),('Bss','ssid bssid ssid_length channel signal_dbm security hidden rsn_bytes rsn_ie initial_join_allowed')]:
        for name in names.split():fields[kind+'_'+name]=(kind,name)
    for kind,names in [('DataPipe','owner local peer ready closed ethernet_out air_in air_out ethernet_in info'),('DataFifo','packets first count'),('DataPacket','bytes data'),('DataInfo','version generation phase flags')]:
        for name in names.split():fields[kind+'_'+name]=(kind,name)
    for field in ('owner','epoch','count','selected','length','secret','caret_visible','awaiting','refreshing','linked','scan_pending','entries','preview'):
        fields['picker_'+field]=('WifiPicker',field)
    source='#include "src/gui/wifi_picker.h"\n#include <cstdint>\n#include <cstddef>\n#include <cstdio>\n#include "src/net/wifi_data.h"\n#include "src/net/wifi_scan_cache.h"\n#include "user/settings_network.h"\nusing namespace net::wifi;using Packet=Session::Packet;using DataInfo=NetworkWifiDataInfo;\n#define MAX_FDS '+re.search(r'#define MAX_FDS (\d+)',s)[1]+'\n'+enum+'\n'+task+'\nint main(){\n'
    source+='printf("Settings_wireless %zu\\n",offsetof(NetworkSettings,wireless));\n'
    source+='printf("Stack_address %zu\\n",offsetof(net::Stack,address));\n'
    source+='printf("Stack_response %zu\\n",offsetof(net::Stack,response));\n'
    for name,(kind,field) in fields.items():source+=f'printf("{name} %zu\\n",offsetof({kind},{field}));\n'
    for kind in ('Session','Packet','ScanCache','Bss','DataPipe','DataPacket'):source+=f'printf("{kind}_size %zu\\n",sizeof({kind}));\n'
    source+='}\n';helper=OUT/'wifi-ui-layout.cpp';binary=OUT/'wifi-ui-layout';helper.write_text(source)
    subprocess.run(['clang++','-std=c++20','-I.',str(helper),'-o',str(binary)],check=True)
    return {line.split()[0]:int(line.split()[1]) for line in subprocess.check_output([str(binary)],text=True).splitlines()}

def mic(kck,p):
    p=bytearray(p);p[81:97]=bytes(16);return hmac.new(kck,p,'sha1').digest()[:16]

def main(live=False):
    k=symbols(ROOT/'wyzar');u=symbols(ROOT/('build/settings.elf' if live else 'build/wifi_check.elf'));o=layout()
    probe=OUT/'wifi-connection-probe.elf'
    if live:
        obj=OUT/'wifi-connection-probe.o'
        subprocess.run(['clang','-O1','-g','-ffreestanding','-fno-stack-protector','-fno-pic','-fno-pie','-mno-red-zone','-target','x86_64-elf','-I.','-c','tests/wifi_connection_probe.c','-o',str(obj)],check=True)
        subprocess.run(['ld.lld','-nostdlib','-Ttext=0x400000',str(obj),'-o',str(probe)],check=True)
        probe_symbols=symbols(probe)
    with tempfile.TemporaryDirectory(prefix='wifi-ui-',dir=OUT) as directory:
        stage=Path(directory);(stage/'boot').mkdir()
        for name,original in [('wyzar','wyzar'),('init.elf','build/init.elf'),('initrd.tar','initrd.tar')]:
            (stage/'boot'/name).write_bytes((ROOT/original).read_bytes())
        # The retired UI is a private integration harness, excluded from the
        # production catalog. Inject its package only into this disposable ISO.
        with tarfile.open(ROOT/'initrd.tar') as original,tarfile.open(stage/'boot/initrd.tar','w',format=tarfile.USTAR_FORMAT) as fixture:
            for item in original:
                fixture.addfile(item,original.extractfile(item) if item.isfile() else None)
            data=(ROOT/'build/packages/wifi_check.wiz').read_bytes();item=tarfile.TarInfo('./bin/wifi_check.wiz');item.size=len(data);item.mode=0o644;fixture.addfile(item,io.BytesIO(data))
            if live:
                data=probe.read_bytes();item=tarfile.TarInfo('./bin/wifi_connection_probe.elf');item.size=len(data);item.mode=0o644;fixture.addfile(item,io.BytesIO(data))
        (stage/'limine.conf').write_bytes((ROOT/'limine.conf').read_bytes())
        (stage/'limine-uefi-cd.bin').write_bytes((ROOT/'limine/limine-uefi-cd.bin').read_bytes())
        smoke.ISO_PATH=OUT/'wifi-ui.iso';smoke.BOOT_ISO=True
        subprocess.run(['xorriso','-as','mkisofs','--efi-boot','limine-uefi-cd.bin','-efi-boot-part','--efi-boot-image','--protective-msdos-label',str(stage),'-o',str(smoke.ISO_PATH)],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    for invalid_mic in ((False,) if live else (False,True)):
        nic=('-netdev','user,id=network','-device','rtl8139,netdev=network,id=nic0') if live else ('-nic','none')
        q=smoke.Qemu(storage=False,extra_args=nic+('-cpu','max','-gdb','tcp:127.0.0.1:45456'));debug=None
        def stop():
            nonlocal debug
            q.command('stop');debug=DebugMemory()
        def resume():
            nonlocal debug
            debug.close();debug=None;q.command('cont')
        def memory(address,size):
            stop()
            try:return debug.read(address,size)
            finally:resume()
        def number(address,size=8):return int.from_bytes(memory(address,size),'little')
        def put(address,value,size=4):debug.write(address,int(value).to_bytes(size,'little'))
        def write_memory(address,data):
            for at in range(0,len(data),512):debug.write(address+at,data[at:at+512])
        try:
            for _ in range(100):
                time.sleep(.5)
                try:log=q.capture('wifi-ui-boot')
                except AssertionError:continue
                if '[wm] Shell task started inside WM frame.' in log:break
            else:raise AssertionError('Wi-Fi Setup fixture boot failed')
            app='/bin/settings.wiz' if live else '/bin/wifi_check.wiz'
            wait_shell(number,k);q.type('run '+app+'\n',pause=.5)
            task=wait_task(number,memory,k,o['task_next'],o['task_exec'],app)
            pid=number(task+o['task_pid'],4);cr3=number(task+o['task_cr3'])&~4095
            def physical(address):
                table=cr3
                for shift in (39,30,21,12):
                    entry=int.from_bytes(debug.read(0xffff800000000000+table+((address>>shift)&511)*8,8),'little');assert entry&1
                    table=entry&0x000ffffffffff000
                return 0xffff800000000000+table+(address&4095)
            def read_user(address,size):
                output=b''
                while size:
                    take=min(size,4096-(address&4095));output+=debug.read(physical(address),take);address+=take;size-=take
                return output
            def write_user(address,data):
                while data:
                    take=min(len(data),4096-(address&4095));debug.write(physical(address),data[:take]);address+=take;data=data[take:]
            def user_number(name,size=4):
                stop()
                try:return int.from_bytes(read_user(u[name],size),'little')
                finally:resume()
            def wait_value(name,value):
                for _ in range(100):
                    if user_number(name)==value:return
                    time.sleep(.05)
                raise AssertionError(('native UI stage did not arrive',name,value,user_number(name)))
            for _ in range(100):
                if user_number('crypto_ready',1):break
                time.sleep(.05)
            else:raise AssertionError('native secure entropy unavailable')
            # Public synthetic fixture identities, not a captured AP/owner.
            ssid=b'FixtureNet';phrase=b'fixturepass';ap=bytes((2,1,2,3,4,5));local=bytes((2,6,7,8,9,10))
            rsn=bytes((48,20,1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,2,0,0))
            epoch=9;session=k['wifi::session'];cache=k['wifi::scan_cache']
            stop()
            write_memory(session,bytes(o['Session_size']));write_memory(cache,bytes(o['ScanCache_size']))
            for name,value in [('owner',pid),('generation',epoch),('state',1)]:put(session+o['Session_'+name],value)
            debug.write(session+o['Session_local_address'],local)
            for name,value in [('owner',pid),('generation',epoch),('state',2)]:put(cache+o['ScanCache_'+name],value)
            table=cache+o['ScanCache_table'];put(table+o['ScanTable_count'],1);bss=table+o['ScanTable_entries']
            debug.write(bss+o['Bss_ssid'],ssid);debug.write(bss+o['Bss_bssid'],ap)
            for name,value in [('ssid_length',len(ssid)),('channel',6),('rsn_bytes',len(rsn))]:put(bss+o['Bss_'+name],value)
            put(bss+o['Bss_security'],3,1);put(bss+o['Bss_hidden'],0,1);put(bss+o['Bss_initial_join_allowed'],1,1);debug.write(bss+o['Bss_rsn_ie'],rsn)
            put(k['wifi::requested_association'],1,1);put(k['wifi::requested_handshake'],1,1);put(k['wifi::busy'],1,1);put(k['wifi::stop_requested'],0,1)
            # Summary starts with phase; association trial and selection are
            # already validated by the real radio/host backend tests.
            put(k['wifi::association_summary'],1);put(k['wifi::chosen_index'],-2&0xffffffff)
            row=bytearray(52);row[:len(ssid)]=ssid;row[32:38]=ap;row[38]=len(ssid);row[39]=3;struct.pack_into('<IiI',row,40,6,-45,2)
            for name,value in [('stage',2),('generation',epoch),('group_count',1),('selected',0),('page',0),('focus',1)]:write_user(u[name],struct.pack('<I',value))
            if live:
                write_user(u['settings_page'],struct.pack('<I',3));write_user(u['settings_network_settings']+o['Settings_wireless'],b'\x01')
                put(k['wifi::requested_connection'],1,1)
                put(k['wm_wifi_present'],1,1)
                put(k['wifi::found'],1,1)
                debug.write(k['wifi::result']+2,bytes([1,1]))
            write_user(u['rows'],row);write_user(u['groups'],struct.pack('<III',0,1,0));write_user(u['dirty'],b'\x01')
            # Creating a native window does not steal keyboard focus from the
            # terminal. Focus this actual window as a user click would.
            window_id=int.from_bytes(read_user(u['window'],8),'little');put(k['g_focused_win_id'],window_id);resume()
            q.type(phrase.decode(),pause=.1)
            q.capture('wifi-ui-masked')
            q.type('\n',pause=.1)
            if live:
                service=wait_task(number,memory,k,o['task_next'],o['task_exec'],'/share/system/wifi-service')
                owner=number(service+o['task_pid'],4)
                assert owner!=pid and number(session+o['Session_owner'],4)==owner
                assert number(cache+o['ScanCache_owner'],4)==owner
                settings_pid=pid;pid=owner
                wait_value('stage',0)
                for _ in range(120):
                    if number(k['wifi::chosen_index'],4)==0:break
                    time.sleep(.05)
                else:raise AssertionError('Wi-Fi service did not choose the handed-off network')
                phases=set()
                for _ in range(30):
                    time.sleep(.08)
                    phases.add(number(k['wm_wifi_phase'],4))
                    if len(phases-{0})>=2:break
                assert len(phases-{0})>=2,'Settings handoff did not animate the tray'
                print('PASS: Settings handoff animates without an open popup',flush=True)
            else:wait_value('stage',3)
            stop();password=int.from_bytes(read_user(u['password'],8),'little');assert read_user(password,64)==bytes(64)
            put(session+o['Session_state'],2);resume()
            def inject(payload):
                stop();slot=session+o['Session_rx'];put(slot+o['Packet_bytes'],len(payload));debug.write(slot+o['Packet_data'],payload)
                put(session+o['Session_first'],0);put(session+o['Session_count'],1);put(session+o['Session_received'],1);resume()
            def outgoing():
                for _ in range(150):
                    stop();size=int.from_bytes(debug.read(session+o['Session_tx']+o['Packet_bytes'],4),'little')
                    if size:
                        data=debug.read(session+o['Session_tx']+o['Packet_data'],size);resume();return data
                    resume();time.sleep(.03)
                raise AssertionError('native EAPOL reply missing')
            def ack(count):
                stop();debug.write(session+o['Session_tx'],bytes(o['Packet_size']));put(session+o['Session_acked'],count);resume()
            m1=bytearray(99);m1[0:5]=bytes((2,3,0,95,2));struct.pack_into('>HHQ',m1,5,0x008a,16,1);m1[17:49]=bytes(range(1,33));inject(m1)
            m2=outgoing();assert len(m2)==121 and m2[99:]==rsn and int.from_bytes(m2[5:7],'big')==0x010a
            pmk=hashlib.pbkdf2_hmac('sha1',phrase,ssid,4096,32);data=min(ap,local)+max(ap,local)+min(m1[17:49],m2[17:49])+max(m1[17:49],m2[17:49])
            ptk=b''.join(hmac.new(pmk,b'Pairwise key expansion\0'+data+bytes((i,)),'sha1').digest() for i in range(3))[:48]
            assert hmac.compare_digest(m2[81:97],mic(ptk[:16],m2));ack(1)
            gtk=bytes(range(64,80));plain=rsn+bytes((221,22,0,15,172,1,1,0))+gtk+bytes((221,0));wrapped=aes_key_wrap(ptk[16:32],plain)
            m3=bytearray(99+len(wrapped));m3[0:5]=bytes((2,3,0,len(m3)-4,2));struct.pack_into('>HHQ',m3,5,0x13ca,16,2);m3[17:49]=m1[17:49];m3[65]=5;struct.pack_into('>H',m3,97,len(wrapped));m3[99:]=wrapped;m3[81:97]=mic(ptk[:16],m3)
            if invalid_mic:m3[81]^=1
            inject(m3)
            if invalid_mic:
                time.sleep(.4);assert number(session+o['Session_submitted'],4)==1 and not number(session+o['Session_confirmed'],1)
                # The actual driver enforces its five-second bound. Model that
                # stop after a wrong-password MIC, without waiting in real time.
                stop();put(session+o['Session_state'],4);put(session+o['Session_error'],16);resume();wait_value('stage',6)
                print('PASS: native bad-MIC/password failure sends no M4, requests stop and clears credentials',flush=True)
            else:
                m4=outgoing();assert len(m4)==99 and int.from_bytes(m4[5:7],'big')==0x030a and hmac.compare_digest(m4[81:97],mic(ptk[:16],m4))
                assert not number(session+o['Session_confirmed'],1);ack(2)
                for _ in range(100):
                    if number(session+o['Session_confirmed'],1):break
                    time.sleep(.03)
                else:raise AssertionError('owner confirmed before/without completed M4')
                # Follow the actual native CCMP bridge through the new owner
                # syscalls. Shared DHCP/ARP state transitions have separate host
                # models; this independent AP checks the encrypted frame path.
                pipe=k['wifi::data_pipe'];stop();write_memory(pipe,bytes(o['DataPipe_size']))
                put(pipe+o['DataPipe_owner'],pid);debug.write(pipe+o['DataPipe_local'],local);debug.write(pipe+o['DataPipe_peer'],ap)
                put(pipe+o['DataPipe_ready'],1,1);status=pipe+o['DataPipe_info']
                for name,value in [('version',1),('generation',epoch),('phase',2),('flags',3)]:put(status+o['DataInfo_'+name],value)
                gateway=bytes((10,0,2,2));address=bytes((10,0,2,15));router=bytes((2,20,21,22,23,24));all_mac=bytes((255,))*6
                arp=struct.pack('>HHBBH',1,0x0800,6,4,1)+local+address+bytes(6)+gateway
                ethernet=all_mac+local+b'\x08\x06'+arp
                if live:
                    put(k['wifi::connected'],1,1)
                    put(session+o['Session_persistent'],1,1)
                else:
                    fifo=pipe+o['DataPipe_ethernet_out'];slot=fifo+o['DataFifo_packets'];put(slot+o['DataPacket_bytes'],len(ethernet));debug.write(slot+o['DataPacket_data'],ethernet);put(fifo+o['DataFifo_count'],1)
                put(session+o['Session_state'],5);resume()
                def await_data(field):
                    for _ in range(150):
                        stop();base=pipe+o['DataPipe_'+field];size=int.from_bytes(debug.read(base+o['DataPacket_bytes'],4),'little')
                        if size:
                            data=debug.read(base+o['DataPacket_data'],size);write_memory(base,bytes(o['DataPacket_size']));resume();return data
                        resume();time.sleep(.03)
                    raise AssertionError(('native data bridge timed out',field))
                def aad(frame):
                    result=bytes((frame[0]&0x8f,frame[1]&0xc7))+frame[4:22]+bytes((frame[22]&15,0))
                    return result+(bytes((frame[24]&15,0)) if frame[0]==0x88 else b'')
                if live:
                    from network_peer import Peer,checksum,SERVER
                    peer=object.__new__(Peer);peer.counts=collections.Counter();peer.names=collections.Counter();peer.offered=b'';peer.client_mac=None
                    pending=[];air_replays=[];peer.emit=pending.append;pn_rx=0;pn_tx=0;group_pn=10;group_ready=False;group_acks=0;new_gtk=bytes(range(96,112))
                    def stable_udp(client,destination,source,from_port,to_port,payload):
                        if from_port==67:
                            payload=bytearray(payload);at=240
                            while at<len(payload) and payload[at]!=255:
                                kind,size=payload[at:at+2];at+=2
                                if kind in (51,58,59):struct.pack_into('!I',payload,at,{51:3600,58:1800,59:3150}[kind])
                                at+=size
                        Peer.udp(peer,all_mac if group_ready and from_port==18081 else client,destination,source,from_port,to_port,payload)
                    peer.udp=stable_udp
                    ethernet_packet=peer.packet;tcp_state={}
                    def packet(frame):
                        nonlocal group_acks
                        if frame[12:14]==b'\x88\x8e':
                            reply=frame[14:];assert len(reply)==99 and int.from_bytes(reply[5:7],'big')==0x0302 and int.from_bytes(reply[9:17],'big')==3 and hmac.compare_digest(reply[81:97],mic(ptk[:16],reply));group_acks+=1;return
                        if frame[12:14]!=b'\x08\x00' or frame[23]!=6:return ethernet_packet(frame)
                        ip=frame[14:34];n=struct.unpack_from('!H',ip,2)[0]-20;tcp=frame[34:34+n];assert checksum(ip)==0 and checksum(ip[12:20]+struct.pack('!BBH',0,6,n)+tcp)==0
                        port,to,sequence,acknowledgement=struct.unpack_from('!HHII',tcp);assert to==18080
                        header=(tcp[12]>>4)*4;flags=tcp[13];body=tcp[header:]
                        state=tcp_state.setdefault(port,{'seq':0x31415926,'ack':0,'sent':False})
                        def emit(flags,payload=b''):
                            segment=bytearray(struct.pack('!HHIIBBHHH',18080,port,state['seq'],state['ack'],0x50,flags,32768,0,0)+payload)
                            struct.pack_into('!H',segment,16,checksum(SERVER+ip[12:16]+struct.pack('!BBH',0,6,len(segment))+segment))
                            peer.ipv4(frame[6:12],ip[12:16],SERVER,6,segment)
                        if flags&2:
                            state['ack']=sequence+1;emit(0x12);state['seq']+=1;return
                        if body:
                            if sequence==state['ack']:state['ack']+=len(body)
                            if not state['sent']:
                                assert body.startswith(b'GET / HTTP/1.0');response=b'HTTP/1.0 200 OK\r\nContent-Length: 5\r\n\r\nhello';emit(0x19,response);state['seq']+=len(response)+1;state['sent']=True
                            else:emit(0x10)
                        if flags&1:state['ack']=sequence+len(body)+1;emit(0x10)
                    peer.packet=packet
                    def pump(seconds):
                        nonlocal pn_rx,pn_tx,group_pn
                        deadline=time.monotonic()+seconds
                        while time.monotonic()<deadline:
                            if peer.counts['discover'] and not number(k['ethernet::wireless_selected'],1):
                                pending.clear();air_replays.clear();time.sleep(.05);continue
                            stop();base=pipe+o['DataPipe_air_out'];size=int.from_bytes(debug.read(base+o['DataPacket_bytes'],4),'little')
                            if size:
                                frame=debug.read(base+o['DataPacket_data'],size);write_memory(base,bytes(o['DataPacket_size']));resume()
                                pn=int.from_bytes(frame[24:26]+frame[28:32],'little');assert pn>pn_tx;pn_tx=pn
                                plain=AESCCM(ptk[32:48],tag_length=8).decrypt(bytes((0,))+local+pn.to_bytes(6,'big'),frame[32:],aad(frame))
                                assert plain[:6]==b'\xaa\xaa\x03\x00\x00\x00';peer.packet(frame[16:22]+local+plain[6:])
                            else:resume()
                            frame=None
                            if pending:
                                eth=pending.pop(0);multicast=group_ready and eth[:6]==all_mac
                                if multicast:group_pn+=1;pn=group_pn
                                else:pn_rx+=1;pn=pn_rx
                                header=bytearray(24);header[0:2]=b'\x08\x42';header[4:10]=all_mac if multicast else local;header[10:16]=ap;header[16:22]=eth[6:12]
                                iv=bytes((pn&255,(pn>>8)&255,0,0xa0 if multicast else 0x20))+bytes(4)
                                frame=bytes(header)+iv+AESCCM(new_gtk if multicast else ptk[32:48],tag_length=8).encrypt(bytes((0,))+ap+pn.to_bytes(6,'big'),b'\xaa\xaa\x03\x00\x00\x00'+eth[12:],aad(header))
                                if multicast:air_replays.append(frame)
                            elif air_replays:frame=air_replays.pop(0)
                            if frame:
                                stop();fifo=pipe+o['DataPipe_air_in'];count=int.from_bytes(debug.read(fifo+o['DataFifo_count'],4),'little');first=int.from_bytes(debug.read(fifo+o['DataFifo_first'],4),'little')
                                if count==8:air_replays.insert(0,frame)
                                else:
                                    slot=fifo+o['DataFifo_packets']+((first+count)&7)*o['DataPacket_size'];put(slot+o['DataPacket_bytes'],len(frame));debug.write(slot+o['DataPacket_data'],frame);put(fifo+o['DataFifo_count'],count+1)
                                resume()
                            # Debugger stops do not advance the guest clock;
                            # allow time for the real DHCP conflict probes.
                            time.sleep(.02)
                    pump(20)
                    assert number(k['ethernet::wireless_selected'],1) and number(k['ethernet::stack']+o['Stack_address'],4),('shared DHCP failed',dict(peer.counts),user_number('stage'))
                    # AP-authenticated GTK-only renewal and retransmission.
                    kde=bytes((221,22,0,15,172,1,2,0))+new_gtk;wrapped_group=aes_key_wrap(ptk[16:32],kde)
                    g1=bytearray(99+len(wrapped_group));g1[:5]=bytes((2,3,0,len(g1)-4,2));struct.pack_into('>HHQ',g1,5,0x1382,16,3);g1[65]=10;struct.pack_into('>H',g1,97,len(wrapped_group));g1[99:]=wrapped_group;g1[81:97]=mic(ptk[:16],g1)
                    for _ in range(2):pending.append(local+ap+b'\x88\x8e'+g1);pump(2)
                    assert group_acks==2,('native GTK renewal acknowledgement missing',group_acks);group_ready=True
                    def windows():
                        count=number(k['g_window_count'],4);records=[]
                        for (pointer,) in struct.iter_unpack('<Q',memory(k['g_window_list'],count*8)):
                            if pointer:
                                record=memory(pointer,340);records.append((struct.unpack_from('<I',record)[0],record[4:68].split(b'\0')[0].decode(errors='replace'),struct.unpack_from('<iiii',record,324)))
                        return records
                    q.capture('wifi-settings-before-close')
                    _,_,(wx,wy,ww,wh)=next(row for row in windows() if row[0]==window_id)
                    target_x=wx+ww-18;target_y=wy-number(k['g_title_h'],4)//2
                    for _ in range(90):
                        dx=target_x-number(k['g_mouse_x'],4);dy=target_y-number(k['g_mouse_y'],4)
                        if abs(dx)<2 and abs(dy)<2:break
                        q.monitor(f'mouse_move {max(-80,min(80,dx))} {max(-80,min(80,dy))}');time.sleep(.02)
                    q.monitor('mouse_button 1');time.sleep(.1);q.monitor('mouse_button 0');pump(3)
                    assert all(row[0]!=window_id for row in windows()),'Settings did not close its window'
                    head=number(k['g_task_list']);candidate=head
                    for _ in range(100):
                        if number(candidate+o['task_pid'],4)==settings_pid:
                            assert number(candidate+o['task_state'],1)==3,'Settings still running'
                            break
                        candidate=number(candidate+o['task_next'])
                        if candidate==head:break
                    else:raise AssertionError('Unexpected task list length')
                    assert number(session+o['Session_owner'],4)==pid
                    assert number(k['ethernet::wireless_selected'],1),'closing Settings dropped Wi-Fi'
                    terminal=next(row[0] for row in windows() if row[1]=='Terminal');stop();put(k['g_focused_win_id'],terminal);resume()
                    q.type('net ping host.test\n',pause=.1);pump(5)
                    assert peer.names['host.test'] and peer.counts['ping'],('shared DNS/ping failed',dict(peer.names),dict(peer.counts))
                    q.type('run /bin/wifi_connection_probe.elf\n',pause=.1);pump(12)
                    probe_task=wait_task(number,memory,k,o['task_next'],o['task_exec'],'/bin/wifi_connection_probe.elf');probe_cr3=number(probe_task+o['task_cr3'])&~4095
                    stop();saved_cr3=cr3;cr3=probe_cr3
                    result=int.from_bytes(read_user(probe_symbols['wifi_connection_result'],4),'little');cr3=saved_cr3;resume()
                    assert result==0x6040,('wireless socket/profile probe failed',result)
                    assert not number(k['ethernet::wireless_selected'],1),'Ethernet selection was not restored'
                    q.capture('wifi-settings-connected')
                    print('PASS: Settings credential UI, service ownership transfer and Settings exit; GTK renewal/retry and group replay rejection; shared encrypted DHCP/DNS/ping/TCP HTTP/UDP after UI close, Ethernet return and profile preservation',flush=True)
                    continue
                wireless=await_data('air_out');assert wireless[:2]==b'\x08\x41' and wireless[4:10]==ap and wireless[10:16]==local
                pn=int.from_bytes(wireless[24:26]+wireless[28:32],'little');assert pn==1
                decoded=AESCCM(ptk[32:48],tag_length=8).decrypt(bytes((0,))+local+pn.to_bytes(6,'big'),wireless[32:],aad(wireless))
                assert decoded==b'\xaa\xaa\x03\x00\x00\x00'+ethernet[12:]
                def send_air(frame):
                    stop();fifo=pipe+o['DataPipe_air_in'];slot=fifo+o['DataFifo_packets'];put(slot+o['DataPacket_bytes'],len(frame));debug.write(slot+o['DataPacket_data'],frame);put(fifo+o['DataFifo_first'],0);put(fifo+o['DataFifo_count'],1);resume()
                last_group=b''
                for group in (False,True):
                    destination=all_mac if group else local;header=bytearray(26 if group else 24);header[0]=0x88 if group else 8;header[1]=0x42;header[4:10]=destination;header[10:16]=ap;header[16:22]=router
                    if group:header[24]=3
                    arp_reply=struct.pack('>HHBBH',1,0x0800,6,4,2)+router+gateway+local+address;expected=destination+router+b'\x08\x06'+arp_reply
                    pn=6 if group else 1;iv=bytearray(8);iv[0:2]=(pn&65535).to_bytes(2,'little');iv[3]=0x60 if group else 0x20;iv[4:8]=(pn>>16).to_bytes(4,'little')
                    cipher=AESCCM(gtk if group else ptk[32:48],tag_length=8).encrypt(bytes((3 if group else 0,))+ap+pn.to_bytes(6,'big'),b'\xaa\xaa\x03\x00\x00\x00'+expected[12:],aad(header))
                    frame=bytes(header+iv+cipher);send_air(frame);assert await_data('ethernet_in')==expected
                    if group:last_group=frame
                send_air(last_group);time.sleep(.2);assert not number(pipe+o['DataPipe_ethernet_in']+o['DataPacket_bytes'],4),'group replay reached Ethernet'
                stop();put(session+o['Session_state'],3);put(k['wifi::busy'],0,1);resume();wait_value('stage',5)
                print('PASS: native masked credential UI, owner ABI, independent PMK/PTK/M2/M4 MICs, GTK/install confirmation and completed-TX gate',flush=True)
                print('PASS: native CCMP/owner data bridge, independent Python TX/unicast/QoS GTK RX, replay rejection and frame clearing',flush=True)
            stop();assert read_user(password,64)==bytes(64);resume()
        finally:
            if debug:
                try:debug.close()
                except (ConnectionError,AssertionError):pass
            q.close()
if __name__=='__main__':main()
