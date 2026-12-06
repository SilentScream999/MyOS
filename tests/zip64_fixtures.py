"""ZIP64 interoperability fixtures emitted by Python's independent ZIP writer."""
import io
import struct
import zipfile
import zlib


def zip64_bytes(entries, *, streamed=False, full=True):
    class Pipe(io.BytesIO):
        def seek(self, *args):
            raise io.UnsupportedOperation()
    stream=Pipe() if streamed else io.BytesIO()
    limit=zipfile.ZIP64_LIMIT
    try:
        if full:zipfile.ZIP64_LIMIT=0
        with zipfile.ZipFile(stream,'w',allowZip64=True) as archive:
            for name,data,method in entries:
                info=zipfile.ZipInfo(name);info.compress_type=method;info.extract_version=45
                with archive.open(info,'w',force_zip64=True) as member:member.write(data)
    finally:zipfile.ZIP64_LIMIT=limit
    return stream.getvalue()


def _positions(data):
    end=data.rindex(b'PK\x05\x06');record=data.rindex(b'PK\x06\x06');locator=end-20
    central=struct.unpack_from('<Q',data,record+48)[0]
    return central,record,locator,end


def _insert(data,at,value):
    central,record,locator,end=_positions(data);delta=len(value)
    result=bytearray(data[:at]+value+data[at:])
    struct.pack_into('<Q',result,locator+delta+8,record+delta)
    old_size=struct.unpack_from('<Q',data,record+40)[0]
    new_central=central+(delta if at<=central else 0)
    new_size=old_size+(delta if central<at<record else 0)
    struct.pack_into('<QQ',result,record+delta+40,new_size,new_central)
    if struct.unpack_from('<I',data,end+12)[0]!=0xffffffff:struct.pack_into('<I',result,end+delta+12,new_size)
    if struct.unpack_from('<I',data,end+16)[0]!=0xffffffff:struct.pack_into('<I',result,end+delta+16,new_central)
    return result


def without_descriptor_signature(data):
    central,record,locator,end=_positions(data)
    names,extra=struct.unpack_from('<HH',data,26)
    with zipfile.ZipFile(io.BytesIO(data)) as archive:packed=archive.infolist()[0].compress_size
    at=30+names+extra+packed
    assert data[at:at+4]==b'PK\x07\x08'
    result=bytearray(data[:at]+data[at+4:])
    struct.pack_into('<Q',result,locator-4+8,record-4)
    struct.pack_into('<Q',result,record-4+48,central-4)
    if struct.unpack_from('<I',data,end+16)[0]!=0xffffffff:struct.pack_into('<I',result,end-4+16,central-4)
    return result


def signature_crc_payload():
    # Solve CRC32's 32-bit linear map for a four-byte payload whose CRC equals
    # the optional data-descriptor signature. No brute-force archive parsing.
    base=zlib.crc32(bytes(4));basis={}
    for bit in range(32):
        value=zlib.crc32((1<<bit).to_bytes(4,'little'))^base;witness=1<<bit
        while value:
            pivot=value.bit_length()-1
            if pivot not in basis:basis[pivot]=(value,witness);break
            value^=basis[pivot][0];witness^=basis[pivot][1]
    value=0x08074b50^base;answer=0
    while value:
        pivot=value.bit_length()-1;value^=basis[pivot][0];answer^=basis[pivot][1]
    result=answer.to_bytes(4,'little');assert zlib.crc32(result)==0x08074b50
    return result


def fixtures(folder):
    entries=[('stored.txt',b'stored ZIP64\n',zipfile.ZIP_STORED),
             ('nested/',b'',zipfile.ZIP_STORED),
             ('nested/notes.txt',b'N'*100000,zipfile.ZIP_DEFLATED)]
    for name,streamed,full in [('full',False,True),('streamed',True,True),('local-only',False,False),('local-streamed',True,False)]:
        (folder/('zip64-'+name+'.zip')).write_bytes(zip64_bytes(entries,streamed=streamed,full=full))
    valid=zip64_bytes([('notes.txt',b'ZIP64 content\n',zipfile.ZIP_DEFLATED)])
    central,record,locator,end=_positions(valid);names=struct.unpack_from('<H',valid,central+28)[0]
    central_extra=central+46+names;local_extra=30+struct.unpack_from('<H',valid,26)[0]
    def patch(name,changes):
        data=bytearray(valid)
        for at,fmt,value in changes:struct.pack_into(fmt,data,at,value)
        (folder/('zip64-bad-'+name+'.zip')).write_bytes(data)
    patch('locator-offset',[(locator+8,'<Q',0xfffffffffffffff0)])
    patch('locator-disks',[(locator+16,'<I',2)])
    patch('record-size',[(record+4,'<Q',0xffffffffffffffff)])
    patch('record-short',[(record+4,'<Q',43)])
    patch('record-signature',[(record,'<I',0)])
    patch('record-version',[(record+14,'<H',20)])
    patch('record-disks',[(record+20,'<I',1)])
    patch('record-count',[(record+24,'<Q',2)])
    patch('record-central-range',[(record+48,'<Q',0xffffffffffffffff)])
    patch('classic-mismatch',[(end+10,'<H',2)])
    patch('entry-size',[(central_extra+4,'<Q',0x8000000000000000)])
    patch('entry-disk',[(central+34,'<H',1)])
    patch('missing-central',[(central_extra,'<H',0x1234)])
    patch('short-central',[(central_extra+2,'<H',15)])
    patch('missing-local',[(local_extra,'<H',0x1234)])
    patch('short-local',[(local_extra+2,'<H',15)])
    patch('local-mismatch',[(local_extra+4,'<Q',99)])
    patch('too-many',[(record+24,'<Q',65536),(record+32,'<Q',65536),(end+8,'<H',65535),(end+10,'<H',65535)])
    for kind,at,length_at in [('central',central_extra,central+30),('local',local_extra,28)]:
        length=struct.unpack_from('<H',valid,length_at)[0];extra=valid[at:at+length]
        data=_insert(valid,at+length,extra);struct.pack_into('<H',data,length_at,length*2)
        (folder/('zip64-bad-duplicate-'+kind+'.zip')).write_bytes(data)
    # Missing end records and malformed descriptors, including signature-free
    # descriptors and the CRC/signature ambiguity in two valid archives.
    (folder/'zip64-bad-missing-locator.zip').write_bytes(valid[:locator]+valid[end:])
    stream=zip64_bytes([('notes.txt',b'ZIP64 content\n',zipfile.ZIP_DEFLATED)],streamed=True)
    names,extra=struct.unpack_from('<HH',stream,26)
    with zipfile.ZipFile(io.BytesIO(stream)) as archive:packed=archive.infolist()[0].compress_size
    at=30+names+extra+packed
    for name,offset,fmt,value in [('descriptor-crc',at+4,'<I',0),('descriptor-size',at+16,'<Q',0xffffffffffffffff)]:
        data=bytearray(stream);struct.pack_into(fmt,data,offset,value);(folder/('zip64-bad-'+name+'.zip')).write_bytes(data)
    (folder/'zip64-no-signature.zip').write_bytes(without_descriptor_signature(stream))
    signature=zip64_bytes([('signature.bin',signature_crc_payload(),zipfile.ZIP_STORED)],streamed=True)
    (folder/'zip64-signature-crc.zip').write_bytes(signature)
    (folder/'zip64-signature-crc-no-signature.zip').write_bytes(without_descriptor_signature(signature))
    empty=struct.pack('<IQHHIIQQQQ',0x06064b50,44,45,45,0,0,0,0,0,0)
    empty+=struct.pack('<IIQI',0x07064b50,0,0,1)+struct.pack('<IHHHHIIH',0x06054b50,0,0,65535,65535,0xffffffff,0xffffffff,0)
    (folder/'zip64-empty.zip').write_bytes(empty)
