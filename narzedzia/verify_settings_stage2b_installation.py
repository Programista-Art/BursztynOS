#!/usr/bin/env python3
"""Read-only acceptance of an OFFLINE disposable installation, including large fonts.

Reuses the existing BSP2 validator and its indirect-block reader. No changes to
the importer, disk image, bootloader, or installer assertions.
"""
import argparse,hashlib,json,re,subprocess,tempfile
from pathlib import Path
from bursztynowy_importer.bsp2 import Dysk,TYP_PLIK
ROOT=Path(__file__).resolve().parents[1]

def sha(path):
    h=hashlib.sha256()
    with path.open('rb') as f:
        for data in iter(lambda:f.read(1024*1024),b''):h.update(data)
    return h.hexdigest()

def verify(directory,expected_sentinel):
    directory=directory.resolve();disk=directory/'target.img'
    assert directory.is_relative_to((ROOT/'.bsf-test').resolve())
    assert disk.is_file() and not disk.is_symlink()
    pid=directory/'installer/pid'
    assert not pid.exists() or not Path('/proc/'+pid.read_text().strip()).exists(),'VM must be offline'
    log=(directory/'installer/serial.log').read_text()
    assert '[INSTALL] COMPLETE verified' in log
    observed=[int(x) for x in re.findall(r'\[INSTALL\] progress=(\d+) stage=',log)]
    assert observed[0]==0 and observed[-1]==100 and all(a<=b<=100 for a,b in zip(observed,observed[1:])),observed
    assert sha(directory/'sentinel.img')==expected_sentinel,'Sentinel changed'
    result=dict(progress=observed,sentinel_sha256=expected_sentinel,files={})
    with Dysk(str(disk)) as image:
        warnings=image.wolumin.waliduj();assert not warnings,warnings
        pairs=[('/sloty/a/programy/ustawienia.cebula/ustawienia.bur',directory/'iso/boot/ustawienia.bur'),
               ('/dane/programisci/programisci.txt',directory/'iso/dane/programisci/programisci.txt')]
        pairs += [('/czcionki/'+p.parent.name+'/'+p.name,p) for p in (directory/'iso/czcionki').rglob('*') if p.is_file()]
        for path,source in pairs:
            assert source.stat().st_size<=8*1024*1024,'Trusted asset bound'
            node=image.wolumin.znajdz(path)
            assert node is not None and node.typ==TYP_PLIK and node.rozmiar==source.stat().st_size,path
            h=hashlib.sha256()
            for block in image.wolumin.czytaj_plik(node):h.update(block)
            assert h.hexdigest()==sha(source),path
            result['files'][path]=dict(bytes=node.rozmiar,sha256=h.hexdigest())
        assert len(image.esp)==1
        offset=image.esp[0][2]*512
        with tempfile.TemporaryDirectory(prefix='settings-2b-esp-read-') as tmp:
            for target,source in [('/boot/system_operacyjny.bin',directory/'iso/boot/system_operacyjny.bin'),('/EFI/BOOT/BOOTX64.EFI',directory/'iso/boot/installer/BOOTX64.EFI')]:
                dest=Path(tmp)/Path(target).name
                subprocess.run(['mcopy','-i',f'{disk}@@{offset}','::'+target,str(dest)],check=True)
                assert sha(dest)==sha(source),target
                result['files']['ESP:'+target]=dict(bytes=dest.stat().st_size,sha256=sha(dest))
    result['bsp2_gpt_marker_metadata_indirect_blocks_verified']=True
    return result

def main():
    ap=argparse.ArgumentParser();ap.add_argument('directory',type=Path);ap.add_argument('--expected-sentinel',required=True);ap.add_argument('--out',type=Path,required=True);args=ap.parse_args()
    assert not args.out.exists(),'Preserve historical evidence'
    result=verify(args.directory,args.expected_sentinel)
    args.out.write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n')
    print('PASS: monotonic verified installation, unchanged sentinel, strict BSP2/GPT,',len(result['files']),'assets including large indirect-block font and ESP payloads')

if __name__=='__main__':main()
