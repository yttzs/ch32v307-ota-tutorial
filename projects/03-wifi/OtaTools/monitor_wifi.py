"""Read redacted COM5 diagnostics; PROBE only queries ESP8266 AT capabilities."""
import argparse
from datetime import datetime,timezone,timedelta
import json
from pathlib import Path
import re
import struct
import time
from serial_transport import WinSerial

ROOT=Path(__file__).resolve().parents[1]
def main():
    p=argparse.ArgumentParser()
    p.add_argument('--port',default='COM5');p.add_argument('--seconds',type=float,default=35)
    p.add_argument('--command',choices=['PROBE','RETRY','RUN','NONE'],default='PROBE')
    p.add_argument('--stop-on-probe',action='store_true')
    p.add_argument('--stop-on-result',action='store_true')
    p.add_argument('--report',type=Path,default=ROOT/'dist/esp8266_probe_report.json')
    a=p.parse_args()
    cfg=json.loads((ROOT/'wifi_config.local.json').read_text(encoding='utf-8'))
    secrets=[cfg.get(k,'') for k in ['wifi_ssid','wifi_password','bemfa_uid']]
    def redact(text):
        for value in secrets:
            if value:text=text.replace(value,'<redacted>')
        return text
    package=(ROOT/'dist/OTA_APP_V2_wifi.bin').read_bytes()
    header=struct.unpack_from('<8I',package)
    expected=f'OTA_APP_STARTED V={header[5]} CRC={header[4]:08x}'
    lines=[];pending=bytearray();start=time.monotonic()
    with WinSerial(a.port,115200) as ser:
        if a.command!='NONE':ser.write((a.command+'\r\n').encode())
        done=False
        while time.monotonic()-start<a.seconds and not done:
            pending.extend(ser.read(512))
            while b'\n' in pending:
                line,_,remaining=pending.partition(b'\n');pending=bytearray(remaining)
                line=redact(line.decode('utf-8',errors='replace').strip())
                if line:print(line,flush=True);lines.append(line)
                if a.stop_on_probe and 'PROBE_FINISHED' in line:done=True
                if a.stop_on_result and (expected.lower() in line.lower() or 'WIFI_DOWNLOAD_FAILED' in line or 'PACKAGE_OR_FLASH_REJECTED' in line):done=True
    text='\n'.join(lines)
    def capture(pattern):
        m=re.search(pattern,text);return m.group(1) if m else None
    report={'time':datetime.now(timezone(timedelta(hours=8))).isoformat(),'port':a.port,'command':a.command,
            'at_responded':'ESP_AT_OK' in text,'baud':capture(r'ESP_AT_OK BAUD=(\d+)'),
            'at_version':capture(r'AT version:([^\r\n]+)'), 'sdk_version':capture(r'SDK version:([^\r\n]+)'),
            'passive_supported':'ESP_PASSIVE_SUPPORTED' in text,'sni_command_supported':'ESP_SSL_SNI_COMMAND_SUPPORTED' in text,
            'new_app_started':expected.lower() in text.lower(),
            'lines':lines}
    a.report.parent.mkdir(parents=True,exist_ok=True)
    a.report.write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
    print('Report:',a.report)

if __name__=='__main__':main()
