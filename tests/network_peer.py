"""Hermetic Ethernet peer for QEMU's length-prefixed socket netdev.

Uses Python's packet encoding independently of the guest implementation. No
privileged ports, host network configuration, or external DNS servers are used.
"""
import collections
import socket
import struct
import threading

IP=lambda value:socket.inet_aton(value)
SERVER=IP('10.42.0.1')
DNS=IP('10.42.0.53')
MASK=IP('255.255.255.0')
MAC=b'\x52\x54\x00\xaa\xbb\x01'
BROADCAST=b'\xff'*6

def checksum(data):
    if len(data)%2:data+=b'\0'
    value=sum(struct.unpack('!%dH'%(len(data)//2),data))
    while value>>16:value=(value&65535)+(value>>16)
    return (~value)&65535

def options(data):
    result={};at=240
    assert data[236:240]==b'\x63\x82\x53\x63'
    while at<len(data):
        code=data[at];at+=1
        if code==255:return result
        if code==0:continue
        n=data[at];at+=1;assert at+n<=len(data);result[code]=data[at:at+n];at+=n
    raise AssertionError('Missing DHCP END')

class Peer:
    def __init__(self):
        self.listener=socket.socket();self.listener.bind(('127.0.0.1',0));self.listener.listen()
        self.port=self.listener.getsockname()[1];self.listener.settimeout(60)
        self.conn=None;self.stopping=False;self.errors=[];self.counts=collections.Counter();self.names=collections.Counter()
        self.offered=IP('10.42.0.15');self.client_mac=None
        self.thread=threading.Thread(target=self.run,daemon=True);self.thread.start()
    def recv(self,n):
        data=b''
        while len(data)<n:
            chunk=self.conn.recv(n-len(data))
            if not chunk:raise EOFError()
            data+=chunk
        return data
    def emit(self,frame):self.conn.sendall(struct.pack('!I',len(frame))+frame)
    def ipv4(self,client,destination,source,protocol,payload):
        header=bytearray(struct.pack('!BBHHHBBH4s4s',0x45,0,20+len(payload),1,0x4000,64,protocol,0,source,destination))
        struct.pack_into('!H',header,10,checksum(bytes(header)));self.emit(client+MAC+b'\x08\x00'+header+payload)
    def udp(self,client,destination,source,from_port,to_port,payload):
        data=bytearray(struct.pack('!HHHH',from_port,to_port,len(payload)+8,0)+payload)
        value=checksum(source+destination+struct.pack('!BBH',0,17,len(data))+data)
        struct.pack_into('!H',data,6,value or 65535);self.ipv4(client,destination,source,17,data)
    def dhcp(self,frame,source,destination,from_port,to_port,payload):
        assert from_port==68 and to_port==67 and payload[0:3]==b'\x01\x01\x06'
        fields=options(payload);kind=fields[53][0];current=payload[12:16]
        if kind==1:
            self.counts['discover']+=1;self.offered=IP('10.42.0.%d'%(14+min(self.counts['discover'],10)));reply=2
            assert source==b'\0'*4 and destination==IP('255.255.255.255')
        elif kind==3:
            if current==b'\0'*4:
                assert fields[50]==self.offered and fields[54]==SERVER;self.counts['select']+=1;reply=5
            elif destination==SERVER:
                self.counts['renew']+=1
                if self.counts['renew']!=1:return
                self.counts['renew_ack']+=1;reply=5
            else:
                assert destination==IP('255.255.255.255');self.counts['rebind']+=1
                if self.counts['rebind']!=1:return
                self.counts['rebind_ack']+=1;reply=5
            assert 50 not in fields and 54 not in fields if current!=b'\0'*4 else True
        elif kind==4:self.counts['decline']+=1;return
        else:raise AssertionError(('DHCP kind',kind))
        data=bytearray(240);data[:3]=b'\x02\x01\x06';data[4:8]=payload[4:8];data[16:20]=self.offered
        data[28:34]=payload[28:34];data[236:240]=b'\x63\x82\x53\x63'
        fields={53:bytes([reply]),54:SERVER,1:MASK,3:SERVER,6:DNS,51:struct.pack('!I',6),58:struct.pack('!I',2),59:struct.pack('!I',4)}
        for code,value in fields.items():data+=bytes([code,len(value)])+value
        data+=b'\xff';self.udp(BROADCAST,IP('255.255.255.255'),SERVER,67,68,data)
    def dns(self,client,source,port,payload):
        assert len(payload)>=17 and struct.unpack_from('!HH',payload,2)==(0x0100,1)
        at=12;labels=[]
        while payload[at]:
            n=payload[at];at+=1;assert n<=63;labels.append(payload[at:at+n].decode('ascii'));at+=n
        at+=1;assert payload[at:at+4]==b'\0\x01\0\x01' and at+4==len(payload)
        name='.'.join(labels);self.names[name]+=1
        header=bytearray(payload[:12]);struct.pack_into('!H',header,2,0x8180);struct.pack_into('!H',header,6,1)
        body=payload[12:]
        if name=='missing.test':struct.pack_into('!H',header,2,0x8183);struct.pack_into('!H',header,6,0)
        elif name=='truncated.test':struct.pack_into('!H',header,2,0x8380)
        elif name=='alias.test':
            alias=b'\x04host\x04test\0';body+=b'\xc0\x0c'+struct.pack('!HHIH',5,1,2,len(alias))+alias
        else:
            assert name=='host.test',name;body+=b'\xc0\x0c'+struct.pack('!HHIH',1,1,2,4)+SERVER
        response=bytes(header)+body
        # Wrong-ID and wrong-port responses must not satisfy a lookup.
        wrong=bytearray(response);wrong[0]^=1
        self.udp(client,source,DNS,53,port,wrong)
        self.udp(client,source,DNS,54,port,response)
        self.udp(client,source,DNS,53,port,response)
    def packet(self,frame):
        assert 14<=len(frame)<=1514;client=frame[6:12];self.client_mac=client;kind=frame[12:14]
        if kind==b'\x08\x06':
            p=frame[14:];assert len(p)>=28
            if p[6:8]==b'\0\x01' and p[24:28] in (SERVER,DNS):
                response=b'\0\x01\x08\x00\x06\x04\0\x02'+MAC+p[24:28]+client+p[14:18]
                self.emit(client+MAC+b'\x08\x06'+response)
            return
        if kind!=b'\x08\x00':return
        header=frame[14:34];assert header[0]==0x45 and checksum(header)==0
        length=struct.unpack_from('!H',header,2)[0];payload=frame[34:14+length];source,destination=header[12:16],header[16:20]
        if header[9]==1:
            assert checksum(payload)==0
            if payload[0]==8:
                data=bytearray(payload);data[0]=0;data[2:4]=b'\0\0';struct.pack_into('!H',data,2,checksum(data));self.ipv4(client,source,destination,1,data);self.counts['ping']+=1
            return
        assert header[9]==17
        from_port,to_port,n,check=struct.unpack_from('!HHHH',payload);assert n==len(payload)
        assert check and checksum(source+destination+struct.pack('!BBH',0,17,n)+payload)==0
        body=payload[8:]
        if to_port==67:self.dhcp(frame,source,destination,from_port,to_port,body)
        elif to_port==53:assert destination==DNS;self.dns(client,source,from_port,body)
        else:
            assert destination==SERVER and to_port==18081;self.counts['udp']+=1
            if body==b'flood':
                for i in range(6):self.udp(client,source,SERVER,18081,from_port,bytes([i]))
            else:self.udp(client,source,SERVER,18081,from_port,b'udp:'+body if body else b'')
    def run(self):
        try:
            self.conn,_=self.listener.accept();self.conn.settimeout(90)
            while not self.stopping:
                length=struct.unpack('!I',self.recv(4))[0];assert 14<=length<=9000;self.packet(self.recv(length))
        except (EOFError,OSError):pass
        except Exception as error:self.errors.append(repr(error))
    def close(self):
        self.stopping=True
        if self.conn:
            try:self.conn.shutdown(socket.SHUT_RDWR)
            except OSError:pass
            self.conn.close()
        self.listener.close();self.thread.join(timeout=3)
