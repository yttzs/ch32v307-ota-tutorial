"""End-to-end Python sender against actual firmware C parser + Flash core."""
import ctypes
from pathlib import Path
import struct
import sys
import unittest
import zlib

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
import uart_ota as uart

LIB=ctypes.CDLL(str(ROOT/'OtaTools/host_bridge.dll'))
U8=ctypes.c_ubyte
LIB.host_load.argtypes=[ctypes.c_void_p,ctypes.c_uint]
LIB.host_read.argtypes=[ctypes.c_uint,ctypes.c_void_p,ctypes.c_uint]
LIB.host_feed.argtypes=[ctypes.c_void_p,ctypes.c_uint,ctypes.c_void_p]
LIB.host_feed.restype=ctypes.c_uint
LIB.host_corrupt.argtypes=[ctypes.c_uint,ctypes.c_ubyte]
LIB.host_fault_boot.argtypes=[ctypes.c_uint]
LIB.host_fault_request.argtypes=[ctypes.c_uint]
FACTORY=(ROOT/'dist/factory_serial_v1.bin').read_bytes()
NEW=(ROOT/'dist/OTA_APP_V2.bin').read_bytes()

def load(data=FACTORY):LIB.host_load(data,len(data))
def read(offset,size):
    out=(U8*size)();LIB.host_read(offset,out,size);return bytes(out)
def descriptor():return struct.unpack('<8I',read(0x1C000,32))

class SimSerial:
    def __init__(self,drop=None,corrupt_ack=None,corrupt_request=None,boot_report=True):
        self.queue=bytearray(b'noise\r\n');self.drop=drop;self.corrupt_ack=corrupt_ack
        self.corrupt_request=corrupt_request;self.boot_report=boot_report;self.suppress_end=False
    def write(self,data):
        command=data[2]
        if self.corrupt_request==command:
            data=data[:-1]+bytes([data[-1]^1]);self.corrupt_request=None
        output=(U8*1024)();size=LIB.host_feed(data,len(data),output);reply=bytes(output[:size])
        if self.drop==command:reply=b'';self.drop=None
        if self.corrupt_ack==command and reply:
            reply=reply[:-1]+bytes([reply[-1]^1]);self.corrupt_ack=None
        self.queue.extend(reply)
        if LIB.host_pending_reset():
            assert LIB.host_boot()==1
            if self.boot_report:
                d=descriptor();self.queue.extend(f'\r\nOTA_APP_STARTED V={d[5]} CRC={d[4]:08x}\r\n'.encode())
    def read(self,size=512):
        # Exercise fragmented byte streams rather than packet-aligned reads.
        size=min(size,17);data=bytes(self.queue[:size]);del self.queue[:size];return data

class SerialTests(unittest.TestCase):
    def setUp(self):load();self.assertEqual(LIB.host_boot(),1);self.assertEqual(LIB.host_request(),1)
    def client(self,**kwargs):return uart.Client(SimSerial(**kwargs),timeout=.015,retries=3)
    def check_new(self):
        self.assertEqual(read(0x4000,len(NEW)),NEW)
        self.assertEqual(descriptor()[4],zlib.crc32(NEW))
        self.assertEqual(LIB.host_boot(),1)
        self.assertEqual(read(0,0x4000),FACTORY[:0x4000])
    def test_complete_transfer(self):
        result=self.client().upload(NEW);self.assertTrue(result['app_started']);self.check_new()
        self.assertEqual(LIB.host_request(),1) # A subsequent upgrade gets a NEW journal request.
        self.assertEqual(LIB.host_boot(),0)
    def test_lost_data_ack(self):
        result=self.client(drop=uart.DATA).upload(NEW);self.assertEqual(result['retries'],1);self.check_new()
    def test_corrupt_ack(self):
        result=self.client(corrupt_ack=uart.BEGIN).upload(NEW);self.assertEqual(result['retries'],1);self.check_new()
    def test_corrupt_request(self):
        result=self.client(corrupt_request=uart.DATA).upload(NEW);self.assertEqual(result['retries'],1);self.check_new()
    def test_lost_end_ack_with_startup_report(self):
        self.assertTrue(self.client(drop=uart.END).upload(NEW)['app_started']);self.check_new()
    def test_no_startup_is_not_success(self):
        c=self.client(boot_report=False)
        original=c.wait_started;c.wait_started=lambda version,crc:original(version,crc,timeout=.02)
        with self.assertRaisesRegex(RuntimeError,'startup'):c.upload(NEW)
    def test_download_interrupted_preserves_old_app(self):
        c=self.client();c.hello();c.command(uart.BEGIN,struct.pack('<3I',len(NEW),zlib.crc32(NEW),2))
        c.command(uart.DATA,struct.pack('<I',0)+NEW[:256])
        snapshot=read(0,len(FACTORY));load(snapshot)
        self.assertEqual(LIB.host_boot(),0)
        self.assertEqual(read(0x4000,0xC000),FACTORY[0x4000:0x10000])
        self.client().upload(NEW);self.check_new()
    def test_end_crc_failure_never_copies(self):
        c=self.client();c.hello();c.command(uart.BEGIN,struct.pack('<3I',len(NEW),zlib.crc32(NEW),2))
        for offset in range(0,len(NEW),256):c.command(uart.DATA,struct.pack('<I',offset)+NEW[offset:offset+256])
        LIB.host_corrupt(0x10000,1)
        with self.assertRaisesRegex(RuntimeError,'image CRC'):c.command(uart.END)
        self.assertEqual(read(0x4000,0xC000),FACTORY[0x4000:0x10000]);self.assertEqual(LIB.host_boot(),0)
    def test_bad_offsets_and_oversize(self):
        c=self.client();c.hello()
        with self.assertRaisesRegex(RuntimeError,'invalid length'):c.command(uart.BEGIN,struct.pack('<3I',0xC001,0,2))
        c.command(uart.BEGIN,struct.pack('<3I',len(NEW),zlib.crc32(NEW),2))
        with self.assertRaisesRegex(RuntimeError,'offset mismatch'):c.command(uart.DATA,struct.pack('<I',4)+b'abcd')
    def test_probe_does_not_write(self):
        before=read(0,len(FACTORY));self.client().hello();self.assertEqual(read(0,len(FACTORY)),before)
    def test_factory_ff_is_not_erased_flash(self):
        self.assertEqual(FACTORY[0x1D000:0x1E000],b'\xff'*4096)
        self.assertEqual(read(0x1D010,4),bytes.fromhex('39e339e3'))
    def test_initial_request_power_loss(self):
        for cut in range(1,11):
            load();self.assertEqual(LIB.host_fault_request(cut),-99)
            self.assertIn(LIB.host_boot(),[0,1])
            self.assertEqual(read(0x4000,0xC000),FACTORY[0x4000:0x10000])
            self.assertEqual(LIB.host_request(),1);self.assertEqual(LIB.host_boot(),0)
    def test_copy_interruption_every_halfword(self):
        c=self.client();c.hello();c.command(uart.BEGIN,struct.pack('<3I',len(NEW),zlib.crc32(NEW),2))
        for offset in range(0,len(NEW),256):c.command(uart.DATA,struct.pack('<I',offset)+NEW[offset:offset+256])
        # Send END directly, retain COPY state BEFORE the simulated reset.
        output=(U8*1024)();data=uart.frame(uart.END,600)
        self.assertGreater(LIB.host_feed(data,len(data),output),0)
        pending=read(0,len(FACTORY));load(pending)
        self.assertEqual(LIB.host_fault_boot(0),1);count=LIB.host_operations()
        for cut in range(1,count+1):
            load(pending);self.assertEqual(LIB.host_fault_boot(cut),-99)
            self.assertEqual(LIB.host_boot(),1)
            self.assertEqual(read(0x4000,len(NEW)),NEW)
            self.assertEqual(read(0,0x4000),FACTORY[:0x4000])
        print(f'\nPASS: recovery at all {count} partial-erase/halfword-write points, including descriptor/journal commits',flush=True)

if __name__=='__main__':unittest.main(verbosity=2)
