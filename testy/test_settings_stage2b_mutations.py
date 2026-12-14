#!/usr/bin/env python3
"""Compile isolated copies of production headers; every mutation must be killed."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
MUTATIONS = [
    ('utf8', 'bursztyn_ui/usluga_ui_protokol.h', '(v>=0xD800 && v<=0xDFFF)', 'false'),
    ('version', 'bursztyn_ui/usluga_ui_protokol.h', 'n->wersja == PROTOKOL_WERSJA', 'true'),
    ('flags', 'bursztyn_ui/usluga_ui_protokol.h', '!flagi &&', 'true &&'),
    ('reserved', 'bursztyn_ui/usluga_ui_protokol.h', '!rezerwa &&', 'true &&'),
    ('size', 'bursztyn_ui/usluga_ui_protokol.h', 'rozmiar==sizeof(PowiadomienieZadanie)', 'true'),
    ('timer-zero', 'jadro/gui/bezczynnosc.h', 'return sekundy &&', 'return true &&'),
    ('timer-wrap', 'jadro/gui/bezczynnosc.h', 'teraz >= wejscie &&', 'true &&'),
    ('wake', 'jadro/gui/bezczynnosc.h', 'return tlum;', 'return false;'),
    ('physical-key', 'jadro/gui/bezczynnosc.h', '__atomic_add_fetch(&liczba_klawiszy_fizycznych,1,__ATOMIC_RELEASE);', ''),
    ('persistence', 'jadro/gui/bezczynnosc.h', 'zapisano && utrwalono', 'zapisano'),
    ('stale-publication', 'jadro/gui/bezczynnosc.h', 'if(v==UINT32_MAX)return false;', 'if(v==UINT32_MAX){sekundy=0;return true;}'),
    ('pid-reuse', 'jadro/bws/powiadomienia.h', 'void posprzataj_proces(int pid) { usun_proces(pid); }', 'void posprzataj_proces(int pid) { usun_proces(pid); limity_[pid].w_oknie=0; }'),
    ('global-limit', 'jadro/bws/powiadomienia.h', 'globalne_.w_oknie>=24', 'false'),
    ('authorization', 'jadro/bws/zasobnik_jadro.h', '(w.prawa & PRAWO_GUI) == PRAWO_GUI', 'true'),
    ('progress', 'jadro/gui/instalator_format.h', 'if (!complete && zadany == 100)', 'if (false)'),
]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', type=Path, required=True)
    args = ap.parse_args()
    args.out.mkdir(parents=True, exist_ok=False)
    results = {}
    with tempfile.TemporaryDirectory(prefix='settings-2b-mutations-') as tmp:
        tmp = Path(tmp)
        for name, file, old, new in [('control', '', '', '')] + MUTATIONS:
            tree = tmp / name
            tree.mkdir()
            for path in {item[1] for item in MUTATIONS}:
                dest=tree/path;dest.parent.mkdir(parents=True,exist_ok=True)
                dest.write_text((ROOT/path).read_text())
            if file:
                original = (ROOT / file).read_text()
                assert old in original, (name, old)
                dest = tree / file
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_text(original.replace(old, new, 1))
            binary = tree / 'test'
            cmd = ['g++-13', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                   '-fno-pie', '-no-pie', '-I'+str(tree), '-I'+str(ROOT),
                   '-I'+str(ROOT/'jadro/bws'),'-I'+str(ROOT/'jadro/rdzen'),'-I'+str(ROOT/'jadro/arch'),'-I'+str(ROOT/'jadro/gui'),
                   str(ROOT/'testy/test_settings_stage2b_core.cpp'), '-o', str(binary)]
            with (args.out/(name+'.log')).open('wb') as log:
                subprocess.run(cmd, stdout=log, stderr=log, check=True)
                run = subprocess.run([str(binary)], stdout=log, stderr=log)
            results[name] = dict(exit=run.returncode, pass_=run.returncode == 0 if name == 'control' else run.returncode != 0)
            print(name, results[name], flush=True)
    (args.out/'results.json').write_text(json.dumps(results, indent=2)+'\n')
    assert all(v['pass_'] for v in results.values()), results


if __name__ == '__main__':
    main()
