"""Check actual RT-Thread APP load images, initialization symbols and factory image."""
from pathlib import Path
import json
import struct
import zlib
import hashlib

ROOT=Path(__file__).resolve().parents[1]

def elf_symbols(elf):
    shoff=struct.unpack_from('<I',elf,32)[0]
    entsize,num=struct.unpack_from('<HH',elf,46)
    sections=[struct.unpack_from('<10I',elf,shoff+i*entsize) for i in range(num)]
    result={}
    for section in sections:
        if section[1]!=2: continue
        strings=sections[section[6]]
        table=elf[strings[4]:strings[4]+strings[5]]
        for offset in range(section[4],section[4]+section[5],section[9]):
            name,value,size,info,other,index=struct.unpack_from('<IIIBBH',elf,offset)
            end=table.find(b'\0',name)
            result[table[name:end].decode('ascii',errors='replace')]=value
    return result

def verify():
    dist=ROOT/'dist'
    image=(dist/'factory_wifi_v1.bin').read_bytes()
    assert len(image)==0x1F000
    m=struct.unpack_from('<8I',image,0x1C000)
    assert m[:3]==(0x3241544F,2,0x4000) and m[5]==1 and m[7]==0xA55AA55A
    assert zlib.crc32(image[0x1C000:0x1C018])==m[6]
    assert image[0x10000:0x1C000]==b'\xff'*0xC000, 'factory must not preload the new APP'
    assert image[0x1D000:]==b'\xff'*0x2000
    new=(dist/'OTA_APP_V2.bin').read_bytes()
    for name,folder,origin,offset,limit,size,crc,ram_end in [
        ('Bootloader','Bootloader/obj',0,0,0x4000,None,None,0x20010000),
        ('OTA_APP_V1','obj',0x4000,0x4000,0xC000,m[3],m[4],0x20010000),
        ('OTA_APP_V2','obj_v2',0x4000,None,0xC000,len(new),zlib.crc32(new),0x20010000)]:
        binary=(dist/(name+'.bin')).read_bytes()
        assert 4<=len(binary)<=limit
        if offset is not None: assert image[offset:offset+len(binary)]==binary
        if size is not None: assert len(binary)==size and zlib.crc32(binary)==crc
        elf=(ROOT/folder/(name+'.elf')).read_bytes()
        assert elf[:7]==b'\x7fELF\x01\x01\x01'
        assert struct.unpack_from('<H',elf,18)[0]==243
        assert struct.unpack_from('<I',elf,24)[0]==origin
        phoff=struct.unpack_from('<I',elf,28)[0]
        phsize,phnum=struct.unpack_from('<HH',elf,42)
        reconstructed=bytearray(b'\0'*len(binary))
        for n in range(phnum):
            kind,pos,vaddr,physical,filesz,memsz,flags,align=struct.unpack_from('<8I',elf,phoff+n*phsize)
            if kind!=1: continue
            if filesz:
                assert origin<=physical and physical+filesz<=origin+limit
                reconstructed[physical-origin:physical-origin+filesz]=elf[pos:pos+filesz]
            if vaddr>=0x20000000: assert vaddr+memsz<=ram_end
        assert reconstructed==binary
        symbols=elf_symbols(elf)
        if size is not None:
            for symbol in ['entry','rtthread_startup','rt_hw_context_switch_to','SW_Handler',
                           '__rt_init_start','__rt_init_end','__fsymtab_start','__fsymtab_end']:
                assert symbol in symbols, (name,symbol)
            assert symbols['__rt_init_end']>symbols['__rt_init_start']
            assert symbols['__fsymtab_end']>symbols['__fsymtab_start']
    decoded=bytearray(b'\xff'*len(image)); high=0
    for line in (dist/'factory_wifi_v1.hex').read_text().splitlines():
        raw=bytes.fromhex(line[1:]); assert sum(raw)%256==0 and len(raw)==raw[0]+5
        if raw[3]==4: high=int.from_bytes(raw[4:6],'big')<<16
        elif raw[3]==0:
            pos=high+int.from_bytes(raw[1:3],'big')-0x08000000
            assert 0<=pos and pos+raw[0]<=len(image)
            decoded[pos:pos+raw[0]]=raw[4:-1]
    assert decoded==image
    report=json.loads((dist/'build_report.json').read_text())
    for name,item in report['artifacts'].items():
        assert hashlib.sha256((dist/name).read_bytes()).hexdigest()==item['sha256']
    for name in ['ota.c','ota.h']:
        assert (ROOT/'User'/name).read_bytes()==(ROOT/'Bootloader/User'/name).read_bytes()==(ROOT/'OtaTools/source'/name).read_bytes()
    packet=(dist/'OTA_APP_V2_wifi.bin').read_bytes()
    header=struct.unpack_from('<8I',packet)
    assert header[:3]==(0x3241544F,2,0x4000) and header[3]==len(new) and header[4]==zlib.crc32(new) and header[5]==2
    assert header[6]==zlib.crc32(packet[:24]) and header[7]==0xA55AA55A and packet[32:]==new
    print('PASS: actual RISC-V ELF/BIN, entries, Flash/RAM bounds, RT-Thread entry/scheduler/init/shell symbols, CRCs, empty staging/journal, factory layout, HEX and hashes')

if __name__=='__main__': verify()
