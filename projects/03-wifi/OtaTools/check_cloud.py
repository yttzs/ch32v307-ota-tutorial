"""Read-only firmware query/download check. Never prints UID or download URL."""
import hashlib
import json
import re
import traceback
from pathlib import Path
import ssl
import sys
import urllib.error
import urllib.parse
import urllib.request

ROOT=Path(__file__).resolve().parents[1]
def main():
    c=json.loads((ROOT/'wifi_config.local.json').read_text(encoding='utf-8'))
    if not c.get('bemfa_uid') or not c.get('bemfa_topic'):
        print('Cloud configuration incomplete');return 2
    query=urllib.parse.urlencode({'openID':c['bemfa_uid'],'topic':c['bemfa_topic'],'deviceType':c.get('bemfa_device_type',3)})
    url='https://apis.bemfa.com/vb/api/v1/firmwareVersion?'+query
    report={'queried':False,'downloaded':False,'exact_upload_match':False}
    try:
        request=urllib.request.Request(url,headers={'User-Agent':'CH32-OTA-check/1'})
        with urllib.request.urlopen(request,timeout=15,context=ssl.create_default_context()) as response:
            result=json.load(response)
        report['queried']=True;report['api_code']=result.get('code')
        if result.get('code')!=0 or not isinstance(result.get('data'),dict):
            print('Cloud query returned code:',result.get('code'),'(no private response data printed)')
            return 3
        data=result['data'];link=data.get('url','')
        (ROOT/'OtaTools/cloud_metadata.local.json').write_text(json.dumps(data,ensure_ascii=False,indent=2),encoding='utf-8')
        report.update(cloud_revision=data.get('version'),reported_size=data.get('size'),has_download_url=bool(link))
        if not link:
            print('Topic query succeeded but no firmware download URL is available; revision:',data.get('version'),'size:',data.get('size'))
            return 3
        if not isinstance(link,str) or not link.startswith(('http://','https://')):raise ValueError('invalid download URL')
        with urllib.request.urlopen(link,timeout=25) as response:
            body=response.read(0xC000+33)
            report['content_length_header']=response.headers.get('Content-Length')
            report['transfer_encoding']=response.headers.get('Transfer-Encoding')
            report['final_download_scheme']=urllib.parse.urlparse(response.geturl()).scheme
        expected=(ROOT/'dist/OTA_APP_V2_wifi.bin').read_bytes()
        report.update(downloaded=True,cloud_revision=data.get('version'),reported_size=data.get('size'),
                      downloaded_size=len(body),sha256=hashlib.sha256(body).hexdigest(),exact_upload_match=body==expected)
        (ROOT/'OtaTools/cloud_download.local.bin').write_bytes(body)
        # URL is private and used only for local diagnostics, never public logs.
        (ROOT/'OtaTools/cloud_metadata.local.json').write_text(json.dumps(data,ensure_ascii=False,indent=2),encoding='utf-8')
        print('Cloud query OK; revision:',report['cloud_revision'],'reported size:',report['reported_size'])
        print('Downloaded bytes:',len(body),'exact match to upload package:',body==expected)
        return 0 if body==expected else 4
    except urllib.error.HTTPError as error:
        report['http_status']=error.code;print('HTTP request failed:',error.code,'(URL hidden)');return 5
    except Exception as error:
        detail=str(error)
        for key in ['wifi_ssid','wifi_password','bemfa_uid']:
            if c.get(key):detail=detail.replace(c[key],'<redacted>')
        detail=re.sub(r'https?://\S+','<url>',detail)
        report['error_type']=type(error).__name__;report['error_detail']=detail
        report['error_line']=traceback.extract_tb(error.__traceback__)[-1].lineno
        print('Cloud check failed:',type(error).__name__,detail,'line',report['error_line']);return 6
    finally:
        (ROOT/'dist/cloud_check_report.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')

if __name__=='__main__':sys.exit(main())
