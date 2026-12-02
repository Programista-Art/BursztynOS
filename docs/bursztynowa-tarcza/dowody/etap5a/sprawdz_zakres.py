#!/usr/bin/env python3
"""Odczytowa kontrola drzewa; zapisuje tylko inwentarz i dowody tego etapu.
Uruchom z katalogu repo po zakonczeniu buildow i QEMU. Nie uruchamia testow.
"""
from pathlib import Path
import hashlib, json, subprocess, re
from datetime import datetime, timezone

ROOT = Path(__file__).resolve().parents[4]
OUT = ROOT / 'docs/bursztynowa-tarcza/dowody/etap5a'

def git(*args):
    return subprocess.check_output(['git', *args], cwd=ROOT)

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def write(name, obj):
    (OUT / name).write_text(json.dumps(obj, ensure_ascii=False, indent=2)+'\n')

baseline = json.loads((OUT/'baseline.json').read_text())
old = {i['plik']:i for i in baseline['pliki']}
tracked = [p.decode() for p in git('ls-files', '-z').split(b'\0') if p]
new = [p.decode() for p in git('ls-files', '--others', '--exclude-standard', '-z').split(b'\0') if p]
excluded = {str((OUT/p).relative_to(ROOT)) for p in ('inwentarz.json','weryfikacja.json')}
# Expected scope, not computed from the current diff.
allowed = {
 'Makefile','docs/bursztynowa-tarcza/architektura.md','docs/bursztynowa-tarcza/instrukcja.md',
 'jadro/bws/bws_api.h','jadro/bws/bws_nowoczesne.cpp','jadro/bws/syscalls.cpp',
 'jadro/fs/loader.cpp','jadro/fs/podpis_paczki.cpp','jadro/fs/podpis_paczki.h',
 'narzedzia/desktop_qemu_lib.py','programy/tarcza/okno.h',
 'testy/tarcza/proba_runtime.cpp','testy/tarcza/wskazniki.cpp',
 'testy/test_dzwieku_gui.cpp','testy/test_dzwieku_hda_bws.cpp','testy/test_dzwieku_loader.cpp',
 'testy/test_dzwieku_repair.py','testy/test_hda_bws_isolation.cpp',
 'testy/test_menedzer_zadan_host.cpp','testy/test_podpis_paczki_host.cpp',
 'testy/test_tarcza_husarz_qemu.py','testy/test_tarcza_runtime_qemu.py',
 'testy/test_tarcza_ui_host.cpp','testy/test_zasobnik_host.cpp',
}
allowed_new = {
 'jadro/fs/tozsamosc_obrazu.h','jadro/fs/tozsamosc_runtime.h',
 'testy/bench_tozsamosc_sha.cpp','testy/test_tozsamosc_gui_qemu.py',
 'testy/test_tozsamosc_inspekcja.cpp','testy/test_tozsamosc_mutacje.py',
 'testy/tozsamosc_ui_layout.cpp','docs/bursztynowa-tarcza/decyzje-etap5a.md',
 'docs/bursztynowa-tarcza/raport-etap5a.md',
}
records=[]
for name in sorted(set(tracked+new)-excluded):
    path=ROOT/name
    if not path.is_file():
        records.append({'plik':name,'stan':'BRAK'})
        continue
    sha=digest(path)
    records.append({'plik':name,'bajty':path.stat().st_size,'sha256':sha,
                    'stan':('niezmieniony' if sha==old[name]['sha256'] else 'zmieniony') if name in old else 'nowy'})
changed=[r['plik'] for r in records if r['stan'] in ('zmieniony','BRAK')]
missing=[p for p in old if not (ROOT/p).is_file()]
unexpected=sorted(set(changed)-allowed)
unexpected_new=[p for p in new if p not in allowed_new and not p.startswith('docs/bursztynowa-tarcza/dowody/etap5a/')]
history=[r for r in records if r['plik'].startswith('docs/bursztynowa-tarcza/') and r['plik'] in old and r['plik'] not in allowed]
head=git('rev-parse','HEAD').decode().strip()
branch=git('branch','--show-current').decode().strip()
base_make=git('show',baseline['head']+':Makefile')
current_make=(ROOT/'Makefile').read_bytes()
images=json.loads((OUT/'zwykle-obrazy.json').read_text())['po']
image_check={p:{'sha256':digest(ROOT/p),'zgodny':digest(ROOT/p)==sha} for p,sha in images.items()}
memory=json.loads((OUT/'pamiec.json').read_text())
kernel_sha=digest(ROOT/'system_operacyjny.bin')
checks={
 'galaz_feature_tarcza':branch=='feature/tarcza',
 'HEAD_bez_zmian':head==baseline['head'],
 'brak_usunietych_plikow':not missing,
 'zmiany_tylko_w_dozwolonym_zakresie':not unexpected and not unexpected_new,
 'pozostale_sledzone_pliki_niezmienione':all(r['stan']=='niezmieniony' for r in records if r['plik'] in old and r['plik'] not in allowed),
 'historyczne_dokumenty_i_dowody_niezmienione':all(r['stan']=='niezmieniony' for r in history),
 'Makefile_pierwotny_prefiks_niezmieniony':current_make.startswith(base_make),
 'finalne_zwykle_obrazy_zgodne':all(r['zgodny'] for r in image_check.values()),
 'jadro_zgodne_z_pomiarami':kernel_sha==memory['final_artifact_sha256'],
 'diff_check':subprocess.run(['git','diff','--check'],cwd=ROOT,capture_output=True).returncode==0,
}
(OUT/'git-diff.txt').write_bytes(git('diff','--','Makefile','jadro','programy','narzedzia','testy'))
(OUT/'git-status.txt').write_bytes(git('status','--short'))
(OUT/'git-diff-stat.txt').write_bytes(git('diff','--stat'))
# Include the just-written evidence at its final content.
for r in records:
    if r['plik'] in {str((OUT/p).relative_to(ROOT)) for p in ('git-diff.txt','git-status.txt','git-diff-stat.txt')}:
        path=ROOT/r['plik'];r.update(sha256=digest(path),bajty=path.stat().st_size)
for name in ('git-diff.txt','git-status.txt','git-diff-stat.txt'):
    path=OUT/name;rel=str(path.relative_to(ROOT))
    if not any(r['plik']==rel for r in records):records.append({'plik':rel,'bajty':path.stat().st_size,'sha256':digest(path),'stan':'nowy'})
write('inwentarz.json',{'czas_UTC':datetime.now(timezone.utc).isoformat(),'head':head,'galaz':branch,
      'uwaga':'Wszystkie sledzone i nowe nieignorowane pliki. Inwentarz i weryfikacja wykluczone, aby uniknac samoodniesienia. Ignorowane artefakty sa osobno ponizej.',
      'pliki':sorted(records,key=lambda r:r['plik']),
      'artefakty':[{'plik':p,'bajty':(ROOT/p).stat().st_size,'sha256':digest(ROOT/p)} for p in ['system_operacyjny.bin','BursztynOS-dev.iso',*images]]})
links=[]
for name in ['docs/bursztynowa-tarcza/raport-etap5a.md','docs/bursztynowa-tarcza/decyzje-etap5a.md',str((OUT/'pomiary.md').relative_to(ROOT))]:
    path=ROOT/name
    for dest in re.findall(r'\]\(([^)]+)\)',path.read_text()):
        if '://' in dest or dest.startswith('#'):continue
        target=(path.parent/dest.split('#')[0])
        if not target.exists() and target!=OUT/'weryfikacja.json':links.append({'plik':name,'cel':dest})
checks['linki_dokumentacji']=not links
write('weryfikacja.json',{'czas_UTC':datetime.now(timezone.utc).isoformat(),'head':head,'galaz':branch,
      'status_kontroli_zakresu':'PASS' if all(checks.values()) else 'FAIL','kontrole':checks,
      'zmienione_sledzone':changed,'brakujace':missing,'nieoczekiwane_zmiany':unexpected,
      'nieoczekiwane_nowe':unexpected_new,'historyczne_sprawdzone':len(history),
      'bledne_linki':links,'zwykle_obrazy':image_check,'sha256_jadra':kernel_sha,
      'inwentarz_sha256':digest(OUT/'inwentarz.json'),
      'wynik_testow':'Celowane testy 5A i QEMU PASS wedlug logow; zbiorcza regresja PARTIAL, globalny audyt stosu FAIL. Kontrola zakresu nie jest ponownym wykonaniem testow.'})
print(json.dumps(checks,ensure_ascii=False,indent=2))
if not all(checks.values()):raise SystemExit(1)
