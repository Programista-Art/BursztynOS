#!/usr/bin/env python3
"""Read-only tree audit; writes this milestone's inventory/check evidence only.
Run after all builds and QEMU. Does not rerun tests or grant acceptance.
"""
from pathlib import Path
from datetime import datetime,timezone
import json,hashlib,subprocess,re
ROOT=Path(__file__).resolve().parents[4];OUT=Path(__file__).resolve().parent

def git(*args):return subprocess.check_output(['git',*args],cwd=ROOT)
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def save(n,v):(OUT/n).write_text(json.dumps(v,ensure_ascii=False,indent=2)+'\n')
base=json.loads((OUT/'baseline.json').read_text());old=base['files']
allowed={
 'Makefile','bsf/runtime.cpp','jadro/fs/psf.cpp','jadro/gui/zasobnik_panele.h',
 'narzedzia/instalator/test_storage.cpp','programy/menedzer_zadan/model.h',
 'programy/menedzer_zadan/urzadzenia.h','programy/shell/shell.cpp','programy/tarcza/okno.h',
 'sterowniki/virtio/virtio_blk.cpp','testy/test_bsf22_font_catalog.cpp',
 'testy/test_move_authorization.cpp','testy/test_shell_terminal.cpp',
 'testy/test_telemetria_urzadzen_host.cpp','testy/test_tozsamosc_gui_qemu.py',
 'testy/test_virtio_blk_qemu.py','testy/test_zasobnik_host.cpp'}
new_allowed={'sterowniki/virtio/virtio_blk_scratch.h','testy/bench_stos_s.cpp',
 'testy/bench_stos_s.py','testy/stos_qemu_layout.cpp','testy/test_stos_s_qemu.py',
 'testy/test_stos_virtio_gpt.cpp','docs/bursztynowa-tarcza/raport-etap5a-s.md'}
tracked=[x.decode() for x in git('ls-files','-z').split(b'\0') if x]
new=[x.decode() for x in git('ls-files','--others','--exclude-standard','-z').split(b'\0') if x]
changed=[n for n,h in old.items() if not (ROOT/n).is_file() or sha(ROOT/n)!=h]
unexpected=sorted(set(changed)-allowed)
unexpected_new=[n for n in new if n not in new_allowed and not n.startswith('docs/bursztynowa-tarcza/dowody/etap5a-s/')]
head=git('rev-parse','HEAD').decode().strip();branch=git('branch','--show-current').decode().strip()
memory=json.loads((OUT/'pamiec.json').read_text())
isos=json.loads((OUT/'obrazy-iso.json').read_text())
normal=json.loads((OUT/'zwykle-obrazy.json').read_text())
checks={
 'branch':branch=='feature/tarcza','HEAD':head==base['head'],
 'scope':not unexpected and not unexpected_new,
 'no_removed_tracked_files':all((ROOT/n).is_file() for n in old),
 'all_other_tracked_files_unchanged':not unexpected,
 'historical_docs_and_evidence_unchanged':all(sha(ROOT/n)==h for n,h in old.items() if n.startswith('docs/bursztynowa-tarcza/')),
 'Makefile_original_prefix':(ROOT/'Makefile').read_bytes().startswith(git('show',base['head']+':Makefile')),
 'auditor_unchanged':sha(ROOT/'narzedzia/analiza_stosu.py')==old['narzedzia/analiza_stosu.py'],
 'kernel_matches_memory_report':sha(ROOT/'system_operacyjny.bin')==memory['kernel_sha256'],
 'normal_apps_match_memory_report':all(sha(ROOT/v['path'])==v['sha256'] for v in memory['apps']),
 'ISO_entry_and_load_segments':all(v['entry_and_load_segments_equal'] and v['private_elf_sha256']==memory['kernel_sha256'] and v['iso_sha256']==sha(ROOT/v['iso']) for v in isos),
 'normal_images_restored':normal['zgodne'] and all(sha(ROOT/n)==h for n,h in normal['po'].items()),
 'diff_check':subprocess.run(['git','diff','--check'],cwd=ROOT,capture_output=True).returncode==0,
}
required=['final-stos','host-uzupelnienie','mutacje-operator','mutacje-domeny','mutacje-tarcza',
 'mutacje-etap4','mutacje-5a','ssp-pipeline','pipeline-host','benchmark-final',
 'check-tools-final','all-final','iso-dev-final','qemu-native-final','qemu-runtime',
 'qemu-identity','qemu-husarz','qemu-virtio']
results={n:json.loads((OUT/(n+'.json')).read_text()) if (OUT/(n+'.json')).exists() else {'kod':None,'status':'NOT RUN'} for n in required}
checks['required_final_runs_succeeded']=all(v.get('kod')==0 for v in results.values())
status=git('status','--short');diff=git('diff','--stat');patch=git('diff','--','Makefile','bsf','jadro','programy','sterowniki','narzedzia','testy')
(OUT/'git-status.txt').write_bytes(status);(OUT/'git-diff-stat.txt').write_bytes(diff);(OUT/'git-diff.txt').write_bytes(patch)
# New evidence list after writing the snapshots; exclude two self-referencing files.
new=[x.decode() for x in git('ls-files','--others','--exclude-standard','-z').split(b'\0') if x]
excluded={str((OUT/n).relative_to(ROOT)) for n in ['inwentarz.json','weryfikacja.json']}
files=[]
for n in sorted(set(tracked+new)-excluded):
 p=ROOT/n
 if p.is_file():files.append({'plik':n,'bajty':p.stat().st_size,'sha256':sha(p),'stan':'niezmieniony' if n in old and sha(p)==old[n] else 'zmieniony' if n in old else 'nowy'})
save('inwentarz.json',{'head':head,'branch':branch,'files':files,'excluded_self_reference':sorted(excluded)})
broken=[]
for p in [ROOT/'docs/bursztynowa-tarcza/raport-etap5a-s.md',OUT/'pomiary.md']:
 for d in re.findall(r'\]\(([^)]+)\)',p.read_text()):
  if '://' in d or d.startswith('#'):continue
  q=p.parent/d.split('#')[0]
  if not q.exists() and q!=OUT/'weryfikacja.json':broken.append({'source':str(p.relative_to(ROOT)),'target':d})
checks['document_links']=not broken
save('weryfikacja.json',{'UTC':datetime.now(timezone.utc).isoformat(),'head':head,'branch':branch,
 'status':'PASS' if all(checks.values()) else 'FAIL','checks':checks,'modified_tracked':changed,
 'unexpected_changes':unexpected,'unexpected_new':unexpected_new,'broken_links':broken,
 'runs':results,'first_host_attempt':'FAIL at fixture link dependency kfree; earlier targets passed, subsequent corrected targets rerun in host-uzupelnienie; preserve original log.',
 'inventory_sha256':sha(OUT/'inwentarz.json'),
 'limits':'Per-frame acceptance only. Complete cumulative stack proof PARTIAL, physical hardware NOT RUN; Stage4 legacy PARTIAL, production GRUB BLOCKED, Stage5B not authorized.'})
print(json.dumps(checks,indent=2))
if not all(checks.values()):raise SystemExit(1)
