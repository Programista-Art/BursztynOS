#!/usr/bin/env python3
"""Read the former BMP deployment directory from the running Live system."""
import json, struct, sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'narzedzia'))
from desktop_qemu_lib import Guest
build=ROOT;out=ROOT/'.stage2b-build/testerzy-live-bmp-production'
g=Guest(ROOT/'.stage2b-build/testerzy-aktualne/BursztynOS.iso',out,build=build,timeout=500)
try:
    g.boot_to_desktop();g.launch('terminal');shell=g.observer('shell.elf','Powłoka Bursztynowa');g.wait(lambda:shell.pid(),'Shell',90)
    def text():
        ptr=struct.unpack('<Q',shell.user(shell.address('(anonymous namespace)::g_linie'),8))[0]
        count=struct.unpack('<i',shell.user(shell.address('(anonymous namespace)::g_liczba_linii'),4))[0]
        first=struct.unpack('<i',shell.user(shell.address('(anonymous namespace)::g_pierwsza_linia'),4))[0]
        return '\n'.join(shell.user(ptr+((first+i)%512)*4268,4096).split(b'\0',1)[0].decode('utf8','replace') for i in range(max(0,count-70),count))
    g.type_text('pliki /uzytkownicy/Pulpit');g.key('ret')
    g.wait(lambda:'Zawartość /uzytkownicy/Pulpit:' in text() and any(x in text() for x in ('[PLIK]','[KAT]','<pusty katalog>')),'complete native directory listing',40)
    t=g.ticks();g.wait(lambda:g.ticks()-t>=120,'listing complete',30);listing=text();print(listing,flush=True)
    assert 'test.bmp' not in listing.lower() and 'test1.bmp' not in listing.lower()
    (out/'results.json').write_text(json.dumps({'former_bmp_path_listing':listing,'absent':True},ensure_ascii=False,indent=2)+'\n');g.screenshot('live-pulpit')
finally:g.close()
