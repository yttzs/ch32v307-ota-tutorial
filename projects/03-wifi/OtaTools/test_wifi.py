"""Actual portable C AT/HTTP/package core exercised via a fake ESP-AT modem."""
import ctypes as C
import json
from pathlib import Path
import re
import struct
import unittest

ROOT=Path(__file__).resolve().parents[1]
LIB=C.CDLL(str(ROOT/'OtaTools/wifi_tests.dll'))
OPEN=C.CFUNCTYPE(C.c_int,C.c_uint32);READ=C.CFUNCTYPE(C.c_int,C.c_uint)
SEND=C.CFUNCTYPE(C.c_int,C.c_void_p,C.c_uint);CLOCK=C.CFUNCTYPE(C.c_uint32)
SLEEP=C.CFUNCTYPE(None,C.c_uint);LOG=C.CFUNCTYPE(None,C.c_char_p)
LIB.wifi_test_bind.argtypes=[OPEN,READ,SEND,CLOCK,SLEEP,LOG]
LIB.host_load.argtypes=[C.c_void_p,C.c_uint];LIB.host_read.argtypes=[C.c_uint,C.c_void_p,C.c_uint]
LIB.wifi_test_http.argtypes=[C.c_void_p,C.c_uint,C.c_int,C.c_void_p,C.c_uint,C.POINTER(C.c_uint)]
LIB.wifi_test_stage.argtypes=[C.c_void_p,C.c_uint]
LIB.wifi_test_metadata.argtypes=[C.c_void_p,C.c_size_t,C.c_void_p,C.c_size_t,C.POINTER(C.c_uint32),C.POINTER(C.c_uint32)]

class Settings(C.Structure):
    _fields_=[(n,C.c_char_p) for n in ['ssid','password','uid','topic']]+[(n,C.c_uint) for n in ['device_type','https_download']]
LIB.wifi_test_fetch.argtypes=[C.POINTER(Settings),C.c_void_p,C.c_uint,C.POINTER(C.c_uint)]
FACTORY=(ROOT/'dist/factory_wifi_v1.bin').read_bytes()
PACKAGE=(ROOT/'dist/OTA_APP_V2_wifi.bin').read_bytes()
def read_flash(offset,size):
    p=C.create_string_buffer(size);LIB.host_read(offset,p,size);return p.raw
def http_response(body,chunked=False,redirect=None):
    if redirect:return b'HTTP/1.1 302 Found\r\nLocation: '+redirect+b'\r\nContent-Length: 0\r\n\r\n'
    if not chunked:return b'HTTP/1.1 200 OK\r\nContent-Length: '+str(len(body)).encode()+b'\r\n\r\n'+body
    parts=[body[i:i+173] for i in range(0,len(body),173)]
    return b'HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n'+b''.join(hex(len(p))[2:].encode()+b';x=y\r\n'+p+b'\r\n' for p in parts)+b'0\r\nX-Trace: ok\r\n\r\n'

class Modem:
    def __init__(self,passive=True,chunked=False,baud=115200,redirect=False):
        self.support_passive=passive;self.passive=False;self.chunked=chunked;self.baud=baud;self.current_baud=0
        self.redirect=redirect;self.redirected=False;self.queue=bytearray();self.pending=bytearray();self.time=0
        self.send_length=0;self.request=bytearray();self.logs=[];self.callbacks=(OPEN(self.open),READ(self.read),SEND(self.send),CLOCK(lambda:self.time),SLEEP(self.sleep),LOG(self.log))
        LIB.wifi_test_bind(*self.callbacks)
    def open(self,baud):self.current_baud=baud;self.queue.clear();self.time=0;return 1
    def read(self,ms):
        if self.queue:return self.queue.pop(0)
        self.time+=max(ms,1);return -1
    def sleep(self,ms):self.time+=ms
    def log(self,p):self.logs.append(p.decode())
    def respond(self,body):
        if self.passive:self.pending=bytearray(body);self.queue.extend(b'SEND OK\r\n+IPD,'+str(len(body)).encode()+b'\r\n')
        else:
            self.queue.extend(b'SEND OK\r\n')
            for i in range(0,len(body),511):
                part=body[i:i+511];self.queue.extend(b'+IPD,'+str(len(part)).encode()+b':'+part)
            self.queue.extend(b'\r\nCLOSED\r\n')
    def send(self,p,n):
        data=C.string_at(p,n)
        if self.current_baud!=self.baud:return 1
        if self.send_length:
            self.request.extend(data)
            if len(self.request)>=self.send_length:
                request=bytes(self.request);self.send_length=0;self.request.clear()
                if b'/firmwareVersion?' in request:
                    meta={'code':0,'data':{'url':'http://bin.test/firmware.bin','version':19,'size':len(PACKAGE)}}
                    self.respond(http_response(json.dumps(meta).encode(),self.chunked))
                elif self.redirect and not self.redirected:
                    self.redirected=True;self.respond(http_response(b'',redirect=b'http://bin.test/final.bin'))
                else:self.respond(http_response(PACKAGE,self.chunked))
            return 1
        command=data.decode(errors='replace').strip()
        if command=='AT+GMR':self.queue.extend(b'AT version:2.2.0-test\r\nSDK version:3.4-test\r\nOK\r\n')
        elif command=='AT+CIPRECVMODE=1':
            self.passive=self.support_passive;self.queue.extend(b'OK\r\n' if self.passive else b'ERROR\r\n')
        elif command.startswith('AT+CIPRECVDATA='):
            part=bytes(self.pending[:1024]);del self.pending[:1024]
            self.queue.extend(b'+CIPRECVDATA:'+str(len(part)).encode()+b','+part+b'\r\nOK\r\n')
        elif command.startswith('AT+CIPSEND='):
            self.send_length=int(command.split('=')[1]);self.request.clear();self.queue.extend(b'OK\r\n> ')
        elif command=='AT+CIPCLOSE':self.pending.clear();self.queue.extend(b'CLOSED\r\nOK\r\n')
        else:self.queue.extend(b'OK\r\n')
        return 1

class WifiTests(unittest.TestCase):
    def setUp(self):LIB.host_load(FACTORY,len(FACTORY))
    def decode(self,data,closed=0,cap=50000):
        out=C.create_string_buffer(cap);size=C.c_uint();result=LIB.wifi_test_http(data,len(data),closed,out,cap,C.byref(size));return result,out.raw[:size.value]
    def test_http_binary_content_length(self):
        body=b'\0\xff+IPD,123:OK\r\n';self.assertEqual(self.decode(http_response(body)),(1,body))
    def test_http_chunk_extensions_and_trailers(self):self.assertEqual(self.decode(http_response(PACKAGE,True)),(1,PACKAGE))
    def test_http_incomplete_close(self):self.assertEqual(self.decode(b'HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nab',1)[0],-1)
    def test_http_close_body(self):self.assertEqual(self.decode(b'HTTP/1.0 200 OK\r\n\r\nabc',1),(1,b'abc'))
    def test_http_oversize(self):self.assertEqual(self.decode(http_response(b'x'*100),cap=10)[0],-1)
    def test_conflicting_lengths(self):self.assertEqual(self.decode(b'HTTP/1.1 200 OK\r\nContent-Length: 2\r\nContent-Length: 3\r\n\r\nabc')[0],-1)
    def fetch(self,**options):
        modem=Modem(**options);settings=Settings(b'lab',b'pass',b'dummy-uid',b'OTA',3,0)
        out=C.create_string_buffer(0xC020);size=C.c_uint()
        result=LIB.wifi_test_fetch(C.byref(settings),out,len(out),C.byref(size))
        self.assertEqual(result,1,modem.logs);self.assertEqual(out.raw[:size.value],PACKAGE)
        return modem
    def test_at_passive_download(self):self.fetch()
    def test_at_active_download(self):self.fetch(passive=False)
    def test_at_chunked_download(self):self.fetch(chunked=True)
    def test_at_redirect_download(self):self.fetch(redirect=True)
    def test_at_9600_probe(self):self.fetch(baud=9600)
    def test_package_rejects_corruption_without_erase(self):
        self.assertEqual(LIB.host_request(),1);before=read_flash(0,0x1F000)
        bad=bytearray(PACKAGE);bad[-1]^=1
        self.assertEqual(LIB.wifi_test_stage(bytes(bad),len(bad)),0)
        self.assertTrue(read_flash(0,0x1F000)==before)
    def test_package_install(self):
        self.assertEqual(LIB.host_request(),1);self.assertEqual(LIB.wifi_test_stage(PACKAGE,len(PACKAGE)),1)
        self.assertEqual(LIB.host_boot(),1)
        self.assertEqual(read_flash(0x4000,len(PACKAGE)-32),PACKAGE[32:])
        self.assertTrue(read_flash(0,0x4000)==FACTORY[:0x4000])
    def test_documented_cloud_metadata_shape(self):
        data={'url':'http://bin.example.test/firmware.bin','version':1,'size':len(PACKAGE),'tag':'','unix':0}
        raw=json.dumps({'code':0,'data':data}).encode();url=C.create_string_buffer(1024);version=C.c_uint32();size=C.c_uint32()
        self.assertEqual(LIB.wifi_test_metadata(raw,len(raw),url,len(url),C.byref(version),C.byref(size)),1)
        self.assertEqual(size.value,len(PACKAGE))
    def test_error_metadata(self):
        raw=b'{"code":1,"msg":"data","data":null}';url=C.create_string_buffer(1024);v=C.c_uint32();n=C.c_uint32()
        self.assertEqual(LIB.wifi_test_metadata(raw,len(raw),url,len(url),C.byref(v),C.byref(n)),0)

if __name__=='__main__':unittest.main(verbosity=2)
