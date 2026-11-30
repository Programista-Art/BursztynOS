#!/usr/bin/env python3
"""Kontrolowane mutacje autoryzacji w kopii nagłówka, bez edycji źródeł jądra."""
import resource
import subprocess
import tempfile
from pathlib import Path
resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
root = Path(__file__).resolve().parents[1]
source = (root / 'jadro/bws/tarcza.h').read_text()
mutations = {
    'brak sprawdzenia prawa': ('(prawa & PRAWO_INSPEKCJA_BEZPIECZENSTWA)', '(prawa | PRAWO_INSPEKCJA_BEZPIECZENSTWA)'),
    'dopuszczenie PZB użytkownika': ('poziom <= PZB_ZAUFANE', 'poziom <= PZB_UZYTKOWNIK'),
    'brak generacji w zdarzeniu': ('++sekwencja_, gen, pid', '++sekwencja_, 0, pid'),
}
for name, (old, new) in mutations.items():
    assert old in source
    with tempfile.TemporaryDirectory(prefix='tarcza-mutacja-') as d:
        p = Path(d)
        (p / 'tarcza.h').write_text(source.replace(old, new))
        subprocess.run(['g++', '-std=c++17', '-O1', '-I'+d, '-I'+str(root/'jadro/bws'),
                        str(root/'testy/test_tarcza_host.cpp'), '-o', str(p/'test')], check=True)
        result = subprocess.run([str(p/'test')], capture_output=True)
        assert result.returncode != 0, 'Mutacja przeżyła: '+name
        print('PASS: test wykrył mutację — '+name)
policy = (root/'jadro/bws/uruchamianie_polityka.h').read_text()
old = 'rowne(cel, "/programy/tarcza.cebula/tarcza.bur")'
assert old in policy
with tempfile.TemporaryDirectory(prefix='tarcza-delegacja-mutacja-') as d:
    p = Path(d)
    (p/'uruchamianie_polityka.h').write_text(policy.replace(old,'true'))
    subprocess.run(['g++','-std=c++17','-O1','-I'+d,'-I'+str(root/'jadro/bws'),
                    str(root/'testy/test_tarcza_host.cpp'),'-o',str(p/'test')],check=True)
    result = subprocess.run([str(p/'test')],capture_output=True)
    assert result.returncode != 0, 'Mutacja przeżyła: dowolny cel delegacji Ustawień'
    print('PASS: test wykrył mutację — dowolny cel delegacji Ustawień')
