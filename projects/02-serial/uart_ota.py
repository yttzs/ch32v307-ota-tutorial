"""COM5/115200 UART updater. Windows uses ctypes Win32 APIs, no pip needed."""
import argparse
import ctypes
from ctypes import wintypes
from datetime import datetime,timezone,timedelta
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import sys
import time
import zlib

MAGIC=b'\x55\xaa'
MAX_IMAGE=0xC000
HELLO,BEGIN,DATA,END=1,2,3,4
STATUS={1:'unknown command',2:'invalid length',3:'packet CRC',4:'device state',5:'offset mismatch',6:'Flash/state journal error',7:'image CRC'}

def frame(command,sequence,payload=b''):
    header=struct.pack('<BHH',command,sequence,len(payload))
    return MAGIC+header+payload+struct.pack('<I',zlib.crc32(header+payload))

class WinSerial:
    """Synchronous 8N1 serial port, DTR/RTS disabled to avoid resetting the board."""
    def __init__(self,port='COM5',baud=115200):
        if os.name!='nt': raise OSError('Windows backend only; use pyserial on other systems')
        k=ctypes.WinDLL('kernel32',use_last_error=True)
        self.k=k
        k.CreateFileW.argtypes=[wintypes.LPCWSTR,wintypes.DWORD,wintypes.DWORD,ctypes.c_void_p,wintypes.DWORD,wintypes.DWORD,wintypes.HANDLE]
        k.CreateFileW.restype=wintypes.HANDLE
        for name in ['GetCommState','SetCommState','SetCommTimeouts']:
            getattr(k,name).argtypes=[wintypes.HANDLE,ctypes.c_void_p]
        for name in ['ReadFile','WriteFile']:
            getattr(k,name).argtypes=[wintypes.HANDLE,ctypes.c_void_p,wintypes.DWORD,ctypes.POINTER(wintypes.DWORD),ctypes.c_void_p]
        k.PurgeComm.argtypes=[wintypes.HANDLE,wintypes.DWORD]
        k.CloseHandle.argtypes=[wintypes.HANDLE]
        self.handle=k.CreateFileW('\\\\.\\'+port,0xC0000000,0,None,3,0,None)
        if self.handle==ctypes.c_void_p(-1).value: raise ctypes.WinError(ctypes.get_last_error())
        class DCB(ctypes.Structure):
            _fields_=[('length',wintypes.DWORD),('baud',wintypes.DWORD),('flags',wintypes.DWORD),
                      ('reserved',wintypes.WORD),('xon_lim',wintypes.WORD),('xoff_lim',wintypes.WORD),
                      ('byte_size',ctypes.c_ubyte),('parity',ctypes.c_ubyte),('stop',ctypes.c_ubyte),
                      ('xon',ctypes.c_char),('xoff',ctypes.c_char),('error',ctypes.c_char),
                      ('eof',ctypes.c_char),('event',ctypes.c_char),('reserved1',wintypes.WORD)]
        class TIMEOUTS(ctypes.Structure):
            _fields_=[(n,wintypes.DWORD) for n in ['interval','read_multiplier','read_constant','write_multiplier','write_constant']]
        try:
            dcb=DCB();dcb.length=ctypes.sizeof(dcb)
            if not k.GetCommState(self.handle,ctypes.byref(dcb)): raise ctypes.WinError(ctypes.get_last_error())
            dcb.baud=baud;dcb.flags=1;dcb.byte_size=8;dcb.parity=0;dcb.stop=0
            if not k.SetCommState(self.handle,ctypes.byref(dcb)): raise ctypes.WinError(ctypes.get_last_error())
            timeouts=TIMEOUTS(0xFFFFFFFF,0,30,0,3000)
            if not k.SetCommTimeouts(self.handle,ctypes.byref(timeouts)): raise ctypes.WinError(ctypes.get_last_error())
            k.PurgeComm(self.handle,0x000C)
        except Exception:
            self.close();raise
    def read(self,size=512):
        buf=ctypes.create_string_buffer(size);count=wintypes.DWORD()
        if not self.k.ReadFile(self.handle,buf,size,ctypes.byref(count),None): raise ctypes.WinError(ctypes.get_last_error())
        return buf.raw[:count.value]
    def write(self,data):
        buf=ctypes.create_string_buffer(data);count=wintypes.DWORD()
        if not self.k.WriteFile(self.handle,buf,len(data),ctypes.byref(count),None): raise ctypes.WinError(ctypes.get_last_error())
        if count.value!=len(data): raise OSError('Short serial write')
    def close(self):
        if self.handle is not None:
            self.k.CloseHandle(self.handle);self.handle=None
    def __enter__(self): return self
    def __exit__(self,*args): self.close()

class Client:
    def __init__(self,transport,timeout=4,retries=3):
        self.transport=transport;self.timeout=timeout;self.retries=retries;self.seq=0
        self.buffer=bytearray();self.received=bytearray();self.retry_count=0
    def _read(self):
        data=self.transport.read(512)
        self.buffer.extend(data);self.received.extend(data)
        if len(self.received)>65536: del self.received[:-65536]
        return data
    def _packet(self):
        while True:
            pos=self.buffer.find(MAGIC)
            if pos<0:
                if len(self.buffer)>1: del self.buffer[:-1]
                return None
            if pos: del self.buffer[:pos]
            if len(self.buffer)<7:return None
            cmd,seq,length=struct.unpack_from('<BHH',self.buffer,2)
            if length>260:del self.buffer[0];continue
            total=11+length
            if len(self.buffer)<total:return None
            packet=bytes(self.buffer[:total]);del self.buffer[:total]
            if zlib.crc32(packet[2:-4])!=struct.unpack_from('<I',packet,total-4)[0]:continue
            return cmd,seq,packet[7:-4]
    def command(self,cmd,payload=b'',retries=None):
        self.seq=(self.seq+1)&65535
        packet=frame(cmd,self.seq,payload)
        attempts=self.retries if retries is None else retries
        for attempt in range(attempts):
            if attempt:self.retry_count+=1
            self.transport.write(packet)
            deadline=time.monotonic()+self.timeout
            while time.monotonic()<deadline:
                response=self._packet()
                if response is None:self._read();continue
                op,seq,body=response
                if op!=(cmd|0x80) or seq!=self.seq:continue
                if len(body)<4:continue
                status=struct.unpack_from('<I',body)[0]
                if status==3:break
                if status:raise RuntimeError(f'Device rejected command {cmd}: {STATUS.get(status,status)}')
                return body[4:]
        raise TimeoutError(f'No valid response to command {cmd}; check PC3, COM port and PA9/PA10 wiring')
    def hello(self):
        body=self.command(HELLO)
        if len(body)!=20:raise RuntimeError('Invalid HELLO response')
        protocol,chunk,capacity,state,version=struct.unpack('<5I',body)
        if protocol!=2 or chunk<4 or chunk>256 or capacity!=MAX_IMAGE:raise RuntimeError('Incompatible Bootloader')
        return {'protocol':protocol,'chunk':chunk,'capacity':capacity,'state':state,'active_version':version}
    def wait_started(self,version,crc,timeout=90):
        deadline=time.monotonic()+timeout
        regex=re.compile(rb'OTA_APP_STARTED V=(\d+) CRC=([0-9a-fA-F]{8})')
        while time.monotonic()<deadline:
            for match in regex.finditer(self.received):
                if int(match[1])==version and int(match[2],16)==crc:return True
            self._read()
        return False
    def upload(self,data,version=2,progress=None):
        if not 4<=len(data)<=MAX_IMAGE:raise ValueError('APP BIN must be 4..49152 bytes; do not send factory BIN')
        if not 1<=version<0xFFFFFFFF:raise ValueError('Invalid version')
        self.received.clear()
        info=self.hello()
        if info['state']!=1:raise RuntimeError('Bootloader is not in receive mode; press PC3 first')
        crc=zlib.crc32(data)
        self.command(BEGIN,struct.pack('<3I',len(data),crc,version))
        for offset in range(0,len(data),info['chunk']):
            part=data[offset:offset+info['chunk']]
            body=self.command(DATA,struct.pack('<I',offset)+part)
            if len(body)!=4 or struct.unpack('<I',body)[0]!=offset+len(part):raise RuntimeError('ACK offset mismatch')
            if progress:progress(offset+len(part),len(data))
        acknowledged=False
        try:
            body=self.command(END,retries=1)
            if body!=struct.pack('<2I',crc,version):raise RuntimeError('END CRC/version mismatch')
            acknowledged=True
        except TimeoutError:
            pass # Device may already be rebooting after sending a lost END ACK.
        started=self.wait_started(version,crc)
        if not started:raise RuntimeError('Firmware received'+(' and CRC acknowledged' if acknowledged else '')+'; no matching APP startup report. Check LEDs/reset; startup is not yet confirmed.')
        return {'size':len(data),'crc32':f'{crc:08X}','version':version,'app_started':True,'retries':self.retry_count}

def main():
    p=argparse.ArgumentParser(description='COM5 115200 CH32V307 serial firmware updater')
    p.add_argument('--port',default='COM5');p.add_argument('--baud',type=int,default=115200)
    p.add_argument('--bin',type=Path,default=Path(__file__).resolve().parent/'dist/OTA_APP_V2.bin')
    p.add_argument('--version',type=int,default=2);p.add_argument('--probe',action='store_true',help='HELLO only, no erase/write')
    p.add_argument('--report',type=Path,help='JSON result file (defaults to dist/last_serial_test.json)')
    a=p.parse_args()
    report={'time':datetime.now(timezone(timedelta(hours=8))).isoformat(),'port':a.port,'baud':a.baud,'probe':a.probe,'success':False}
    target=a.report or Path(__file__).resolve().parent/'dist'/('last_serial_probe.json' if a.probe else 'last_serial_test.json')
    code=0
    try:
        with WinSerial(a.port,a.baud) as transport:
            client=Client(transport)
            print(f'{a.port} {a.baud} 8N1; press PC3 to enter the serial Bootloader.')
            if a.probe:
                report['device']=client.hello();report['success']=True;print(report['device'])
            else:
                data=a.bin.read_bytes();report['bin']=str(a.bin.resolve());report['sha256']=hashlib.sha256(data).hexdigest()
                def progress(done,total):print(f'\rSending {done}/{total} bytes ({done*100//total}%)',end='',flush=True)
                result=client.upload(data,a.version,progress)
                report.update(result);report['success']=True
                print('\nSUCCESS: matching new APP startup report received:',result)
    except (OSError,ValueError,RuntimeError,TimeoutError) as e:
        report['error']=str(e);code=1
        print('\nFAILED:',e,file=sys.stderr)
    target.parent.mkdir(parents=True,exist_ok=True)
    target.write_text(json.dumps(report,indent=2,ensure_ascii=False),encoding='utf-8')
    print('Report:',target)
    if code:raise SystemExit(code)

if __name__=='__main__':main()
