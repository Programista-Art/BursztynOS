#!/usr/bin/env python3
"""Read-only kontrola zakresu 5B.1, rekordy i hashe; nie test implementacji 5B.2."""
from pathlib import Path
import hashlib, json, re, subprocess, sys
ROOT=Path(__file__).resolve().parents[4]
OUT=Path(__file__).resolve().parent
sys.path.insert(0,str(ROOT/'docs/bursztynowa-tarcza/referencja-etap5b1'))
import kontrakt

def sha(path):return hashlib.sha256(path.read_bytes()).hexdigest()
base=json.loads((OUT/'baseline.json').read_text())
changed=[]
for path,digest in base['files'].items():
 p=ROOT/path
 if not p.is_file() or sha(p)!=digest:changed.append(path)
assert not changed, changed
assert subprocess.check_output(['git','branch','--show-current'],cwd=ROOT,text=True).strip()=='feature/tarcza'
assert subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,text=True).strip()==base['head']
# Normatywne etykiety, literalne liczby zer i pelny hex musza zgadzac sie z kodem/wektorami.
spec=(ROOT/'docs/bursztynowa-tarcza/kontrakt-tozsamosci-etap5b1.md').read_text()
for label,domain in [('D_SIGNATURE',kontrakt.DS),('D_RELEASE',kontrakt.DR),('D_KEY',kontrakt.DK)]:
 m=re.search(label+r'\s*= ascii\("([^\"]+)"\)\s*\|\| zero\[(\d+)\]',spec)
 assert m and m[1].encode()+bytes(int(m[2]))==domain and len(domain)==32,label
vectors=json.loads((OUT/'wektory/wynik.json').read_text())
assert len(vectors['tests'])==44 and all(t['status']=='PASS' for t in vectors['tests'])
for name,fixture in vectors['fixtures'].items():
 p=OUT/'wektory'/(name+'.bin');blob=p.read_bytes();doc=kontrakt.decode(blob)
 assert len(blob)==fixture['bytes'] and sha(p)==fixture['sha256']
 assert doc['release'].hex()==fixture['release_id']
# Kazdy bajt tabel kontraktu: bez luk i nakladania, naglowek/wpis/117 v2.
table_sections=[(256,'### 3.2. Nagłówek','### 3.3. Wpis obrazu'),
 (128,'### 3.3. Wpis obrazu','### 3.4. Podpis'),
 (320,'Proponowany v2 ma','Proponowane identity_status')]
for size,begin,end in table_sections:
 block=spec.split(begin,1)[1].split(end,1)[0]
 fields=[(int(a),int(b)) for a,b in re.findall(r'^\| (\d+) \| (\d+) \|',block,re.M)]
 assert fields,begin
 position=0
 for offset,length in fields:assert offset==position;position+=length
 assert position==size
old=json.loads((ROOT/'docs/bursztynowa-tarcza/dowody/etap5a-s/pamiec.json').read_text())
sections={}
for line in subprocess.check_output(['size','-A','system_operacyjny.bin'],cwd=ROOT,text=True).splitlines():
 f=line.split()
 if len(f)==3 and f[0] in old['sections']:
  sections[f[0]]=dict(stage5as=old['sections'][f[0]]['after'],current=int(f[1]),delta=int(f[1])-old['sections'][f[0]]['after'])
assert len(sections)==4 and all(s['delta']==0 for s in sections.values())
assert sha(ROOT/'system_operacyjny.bin')==old['kernel_sha256']
for app in old['apps']:
 assert sha(ROOT/app['path'])==app['sha256'] and (ROOT/app['path']).stat().st_size==app['bytes']
source_paths=['Makefile','docs/bursztynowa-tarcza/decyzje-etap5a.md','docs/bursztynowa-tarcza/polityki-trwale-projekt.md','docs/bursztynowa-tarcza/raport-etap4.md','docs/bursztynowa-tarcza/raport-etap5a.md','docs/bursztynowa-tarcza/raport-etap5a-s.md','docs/07_ekosystem_i_formaty.md','jadro/fs/loader.h','jadro/fs/loader.cpp','jadro/fs/bur_v2.h','jadro/fs/podpis_paczki.h','jadro/fs/podpis_paczki.cpp','jadro/fs/tozsamosc_obrazu.h','jadro/fs/tozsamosc_runtime.h','jadro/fs/tozsamosc_systemowa.h','jadro/fs/skroty_systemowe.generated.h','jadro/bws/bws_api.h','jadro/bws/syscalls.cpp','jadro/bws/bws_nowoczesne.cpp','jadro/bws/uruchamianie_polityka.h','jadro/bws/pzb.h','jadro/bws/pzb_domeny.h','programy/tarcza/okno.h','programy/menedzer_zadan/model.h','jadro/bws/tarcza.h','jadro/aktualizacja/aktualizacja.cpp','jadro/aktualizacja/aktualizacja_format.h','jadro/aktualizacja/aktualizacja_klucz.h','narzedzia/aktualizacje/podpisz_aktualizacje.py','narzedzia/aktualizacje/generuj_naglowek_klucza.py','biblioteki/mbedtls/bursztyn_mbedtls_config.h','biblioteki/mbedtls/include/mbedtls/version.h','biblioteki/mbedtls/library/rsa.c','biblioteki/mbedtls/library/sha256.c','narzedzia/analiza_stosu.py','jadro/arch/linker.ld','narzedzia/verifyreleasemetadata.py','narzedzia/verify_dev_iso_audit.py','testy/test_tozsamosc_inspekcja.cpp','testy/test_podpis_paczki.py','testy/test_pzb_operator_mutacje.py','testy/test_pzb_domeny_mutacje.py','testy/test_tarcza_mutacje.py','testy/test_tarcza_etap4_mutacje.py','testy/test_tozsamosc_mutacje.py','testy/test_tozsamosc_gui_qemu.py','testy/test_tarcza_husarz_qemu.py']
sources={};missing=[]
for path in source_paths:
 p=ROOT/path
 if p.is_file():sources[path]=dict(bytes=p.stat().st_size,sha256=sha(p))
 else:missing.append(path)
result=dict(status='PASS',head=base['head'],branch='feature/tarcza',unchanged_baseline_files=len(base['files']),changed_baseline_files=changed,sections=sections,kernel_sha256=sha(ROOT/'system_operacyjny.bin'),iso_sha256=sha(ROOT/'BursztynOS-dev.iso'),verified_stage5as_apps=old['apps'],contract_checks=['32-byte domains','fixture length/hash/ReleaseId','44 reference cases','header/entry/v2 exact coverage'],source_inventory=sources,inventory_missing_paths=missing)
(OUT/'weryfikacja.json').write_text(json.dumps(result,indent=2,ensure_ascii=False)+'\n')
print('PASS: unchanged baseline files =',len(base['files']),'; production kernel and six apps identical to accepted 5A-S; contract tables/domains/vectors consistent')
if missing:print('Inventory paths to correct:',missing)
