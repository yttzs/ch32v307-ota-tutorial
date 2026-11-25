import os
import ctypes
from ctypes import wintypes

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
