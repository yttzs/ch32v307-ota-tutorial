"""Build this original RT-Thread project twice, then package with Bootloader."""
from pathlib import Path
import argparse
import hashlib
import json
import os
import shutil
import struct
import subprocess
import zlib

ROOT = Path(__file__).resolve().parents[1]
TC_DEFAULT = Path(shutil.which('riscv-none-embed-gcc.exe') or 'riscv-none-embed-gcc.exe').parent

def run(args, cwd, log=None):
    p = subprocess.run([str(x) for x in args], cwd=cwd, stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, text=True, errors='replace')
    if log is not None:
        log.append(p.stdout)
    if p.returncode: raise RuntimeError(p.stdout)
    return p.stdout

def hex_image(data):
    lines=[]
    def record(kind, addr, value):
        raw=bytes([len(value),addr>>8,addr&255,kind])+value
        return ':'+(raw+bytes([-sum(raw)&255])).hex().upper()
    high=None
    for i in range(0,len(data),16):
        addr=0x08000000+i
        if high != addr>>16:
            high=addr>>16; lines.append(record(4,0,struct.pack('>H',high)))
        lines.append(record(0,addr&65535,data[i:i+16]))
    return '\n'.join(lines+[':00000001FF'])+'\n'

def package():
    dist=ROOT/'dist'; dist.mkdir(exist_ok=True)
    bins={}
    for name, folder in [('Bootloader','Bootloader/obj'),('OTA_APP_V1','obj'),('OTA_APP_V2','obj_v2')]:
        data=(ROOT/folder/(name+'.bin')).read_bytes()
        assert 4 <= len(data) <= (0x4000 if name=='Bootloader' else 0xC000)
        bins[name]=data; (dist/(name+'.bin')).write_bytes(data)
    old=bins['OTA_APP_V1']
    header=struct.pack('<6I',0x3241544F,2,0x4000,len(old),zlib.crc32(old),1)
    descriptor=header+struct.pack('<2I',zlib.crc32(header),0xA55AA55A)
    factory=bytearray(b'\xff'*0x1F000)
    for off,data in [(0,bins['Bootloader']),(0x4000,old),(0x1C000,descriptor)]:
        factory[off:off+len(data)]=data
    (dist/'active_descriptor.bin').write_bytes(descriptor)
    (dist/'factory_serial_v1.bin').write_bytes(factory)
    (dist/'factory_serial_v1.hex').write_text(hex_image(factory),encoding='ascii')
    report={'base_project':'original OTA RT-Thread project', 'factory_size':len(factory),'artifacts':{}}
    for path in [*(dist/(name+'.bin') for name in bins),dist/'factory_serial_v1.bin']:
        data=path.read_bytes()
        report['artifacts'][path.name]={'size':len(data),'crc32':f'{zlib.crc32(data):08X}', 'sha256':hashlib.sha256(data).hexdigest()}
    (dist/'build_report.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    print('Packaged dist/factory_serial_v1.hex and .bin (126976 bytes; staging EMPTY)')

def build(tc):
    for target in [ROOT/'User',ROOT/'Bootloader/User']:
        for name in ['ota.c','ota.h']: shutil.copy2(ROOT/'OtaTools/source'/name,target/name)
    for name in ['serial_protocol.c','serial_protocol.h']:
        shutil.copy2(ROOT/'OtaTools/source'/name,ROOT/'Bootloader/User'/name)
    shutil.copy2(ROOT/'OtaTools/source/boot_main.c',ROOT/'Bootloader/User/main.c')
    config=json.loads(next(ROOT.glob('*.wvproj')).read_text(encoding='utf-8'))
    for name,base,outdir,version in [('Bootloader',ROOT/'Bootloader','obj',None),
                                    ('OTA_APP_V1',ROOT,'obj',1),('OTA_APP_V2',ROOT,'obj_v2',2)]:
        out=base/outdir; out.mkdir(exist_ok=True)
        flags=['-march=rv32imac','-mabi=ilp32','-msave-restore','-msmall-data-limit=8','-Os','-g',
               '-std=gnu99','-ffunction-sections','-fdata-sections','-fno-common','-fsigned-char','-Wall','-DCH32V30x_D8C']
        if version is None:
            folders=['Core','Peripheral/src','Startup','User']
            includes=['Core','Peripheral/inc','Startup','User']
            sources=[p for folder in folders for p in (base/folder).rglob('*') if p.suffix in ('.c','.S')]
        else:
            folders=['Core','Peripheral/src','Startup','User','Debug','drivers','rtthread']
            sources=[p for folder in folders for p in (base/folder).rglob('*') if p.suffix in ('.c','.S') and p.name!='startup_ch32v30x_D8.S']
            includes=[s.replace('${project}/','') for s in config['buildConfig']['configurations'][0]['ccompiler']['includes']['include_paths']]
            flags.append(f'-DAPP_VERSION={version}')
        flags += ['-I'+p for p in includes]
        objects=[]; logs=[]
        for p in sorted(sources):
            obj=out/(str(p.relative_to(base)).replace('\\','_').replace('/','_')+'.o')
            run([tc/'riscv-none-embed-gcc.exe',*flags,'-c',p.relative_to(base),'-o',obj.relative_to(base)],base,logs)
            objects.append(obj.relative_to(base))
        elf=out/(name+'.elf')
        run([tc/'riscv-none-embed-gcc.exe',*flags,'-nostartfiles','-specs=nano.specs','-specs=nosys.specs',
             '-TLd/Link.ld','-Wl,--gc-sections',f'-Wl,-Map,{outdir}/{name}.map',*objects,'-lm','-o',elf.relative_to(base)],base,logs)
        (out/'build.log').write_text('\n'.join(logs),encoding='utf-8')
        for fmt,ext in [('binary','bin'),('ihex','hex')]:
            run([tc/'riscv-none-embed-objcopy.exe','-O',fmt,elf.relative_to(base),(out/(name+'.'+ext)).relative_to(base)],base)
        for tool,opts,filename in [('size',[], 'size.txt'),('readelf',['-h','-l'],'elf_layout.txt'),('objdump',['-d'],name+'.lst')]:
            text=run([tc/f'riscv-none-embed-{tool}.exe',*opts,elf.relative_to(base)],base)
            (out/filename).write_text(text,encoding='utf-8')
            if tool=='size': print(name+': '+text.splitlines()[-1].strip())
        if any(line.strip() for line in logs): print(name+': compiler messages saved to '+outdir+'/build.log')
    package()

if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('--toolchain',type=Path,default=Path(os.environ.get('WCH_TOOLCHAIN_BIN',str(TC_DEFAULT))))
    p.add_argument('--package-only',action='store_true')
    a=p.parse_args()
    if a.package_only: package()
    else: build(a.toolchain)
