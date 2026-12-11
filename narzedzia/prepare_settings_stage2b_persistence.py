#!/usr/bin/env python3
"""Copy a verified OFFLINE disposable installation and refresh normal payloads.

This verifies Settings independently of any new installer failure. It is not a
fresh-install acceptance and never overwrites the source fixture or bootloader.
"""
import argparse,hashlib,json,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'narzedzia'))
from prepare_desktop_grid_fixture import refresh

def main():
    ap=argparse.ArgumentParser();ap.add_argument('source',type=Path);ap.add_argument('destination',type=Path);args=ap.parse_args()
    source=args.source.resolve();destination=args.destination.resolve()
    private=(ROOT/'.bsf-test').resolve()
    assert source.is_relative_to(private) and destination.is_relative_to(private) and not destination.exists()
    assert '[INSTALL] COMPLETE verified' in (source/'installer/serial.log').read_text()
    for name in ('target.img','sentinel.img'):
        assert (source/name).is_file() and not (source/name).is_symlink()
    pid=source/'installer/pid'
    assert not pid.exists() or not Path('/proc/'+pid.read_text().strip()).exists(),'Source VM must be offline'
    destination.mkdir();(destination/'installer').mkdir();(destination/'iso/boot').mkdir(parents=True)
    (destination/'installer/serial.log').write_bytes((source/'installer/serial.log').read_bytes())
    for name in ('target.img','sentinel.img'):
        subprocess.run(['cp','--reflink=auto','--sparse=always',str(source/name),str(destination/name)],check=True)
    build=ROOT/'.stage2b-build'
    for name in ('menedzer_okien.bin','ustawienia.bin'):
        subprocess.run(['cp',str(ROOT/name),str(build/name)],check=True)
    assert (build/'ustawienia.bin').read_bytes()==(build/'isodir/boot/ustawienia.bur').read_bytes()
    result=refresh(destination,True,build,build/'isodir/boot/system_operacyjny.bin')
    result['source_fixture']=str(source.relative_to(ROOT))
    result['fresh_install_acceptance']=False
    result['sentinel_sha256']=hashlib.sha256((destination/'sentinel.img').read_bytes()).hexdigest()
    (destination/'stage2b-fixture.json').write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps(result,indent=2))

if __name__=='__main__':main()
