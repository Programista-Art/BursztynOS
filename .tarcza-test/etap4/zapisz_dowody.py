from pathlib import Path
import hashlib,json,shutil,subprocess,datetime
r=Path('.').resolve();src=r/'.tarcza-test/etap4';out=r/'docs/bursztynowa-tarcza/dowody/etap4';out.mkdir(parents=True,exist_ok=True)
for p in src.glob('*.log'):shutil.copyfile(p,out/(p.stem+'.txt'))
for p in src.glob('*.json'):shutil.copyfile(p,out/p.name)
for directory,label in [('qemu','qemu'),('husarz-siec','husarz-siec'),('gui-ostatnie','gui'),('husarz-storage-completion','husarz-storage')]:
 d=src/directory;dest=out/label;dest.mkdir(exist_ok=True)
 if not d.exists():continue
 for p in d.iterdir():
  if p.suffix=='.json' or p.name=='serial.log' or p.suffix=='.png' and 'probe' not in p.name:
   shutil.copyfile(p,dest/(p.stem+'.txt' if p.suffix=='.log' else p.name))
 if label=='husarz-storage' and (d/'result.json').exists():shutil.copyfile(d/'result.json',out/'husarz-storage-result.json')
shutil.copyfile(src/'husarz-siec-final.log',out/'husarz-siec.txt')
shutil.copyfile(src/'gui-ostatnie.log',out/'gui-final.txt')
shutil.copyfile(src/'baseline-gui.log',out/'baseline-gui.txt')
shutil.copyfile(src/'reprodukcja-rezerwacji.txt',out/'reprodukcja-rezerwacji.txt')
shutil.copyfile(r/'.release-private/release-inventory-dev.json',out/'release-inventory-dev.json')
# Rozkłady podane w ns, oddzielone według miejsca i metody pomiaru.
lines=['# Pomiary etapu 4','', 'Wszystkie wartości czasu: ns. Nie są to pomiary OS na fizycznym sprzęcie. Środowisko, rozgrzewkę i granice opisuje [raport](../../raport-etap4.md). Mediana to średnia dwóch środkowych próbek dla parzystego N; p95/p99: nearest-rank.','']
for name,path,note in [('Host – funkcje z fixture',src/'benchmark-host.json','32 rozgrzewki + 256 próbek, -O2 bez sanitizerów. Krótkie operacje w partiach 128; podano czas na operację. Transport, zegar jądra i pamięć użytkownika są makietami. Odczyt v2: 448 zajętych rekordów.'),('QEMU TCG – rzeczywiste BWS',src/'qemu/benchmark-bws.json','16 rozgrzewek + 128 próbek. Pomiar przez BWS 60 zawiera koszt odczytu czasu i planowania. Odczyt v2 kopiuje pełny bufor 65584 B, w tym początkowe zdarzenia autoryzacji.'),('QEMU TCG – pełny scenariusz GUI',src/'qemu/benchmark-gui.json','Naturalne interakcje dwóch generacji Tarczy; brak jednolitej rozgrzewki. Przygotowanie i potwierdzanie mają różne wyniki i skutki. Odświeżanie: BWS + model, bez pełnego renderowania do ekranu. Pierścienie pomiarów mają limity 64/128; to próbka scenariusza, nie pomiar każdej ramki.')]:
 if not path.exists():continue
 data=json.loads(path.read_text());lines+=['## '+name,'',note,'','| Operacja | N | Min | Mediana | Max | p95 | p99 |','|---|---:|---:|---:|---:|---:|---:|']
 for key,v in data.items():lines.append('| '+key+' | '+' | '.join(str(v[k]) for k in ['n','min','median','max','p95','p99'])+' |')
 lines+=['']
lines+=['Walidacja delegacji i generowanie zdarzeń zostały wyizolowane na hoście. Cała atrybucja z HPET i pełne renderowanie GUI: NOT RUN jako osobne mikrobenchmarki. Pojedynczy wynik TCG nie opisuje wydajności sprzętu.','', 'Rozmiary struktur (bajty): `'+(src/'rozmiary.json').read_text().strip()+'`. Same rekordy 1024 × 128 B kosztowałyby 131072 B, wobec 65536 B dla 512; dochodzą migawka i indeksy.','']
(out/'pomiary.md').write_text('\n'.join(lines))
# Końcowy wykaz źródeł obejmuje śledzone i nieśledzone źródła, a dowody mają własną listę.
baseline=json.loads((out/'baseline.json').read_text());paths=subprocess.check_output(['git','ls-files','-co','--exclude-standard','-z'],cwd=r).split(b'\0');tracked=set(subprocess.check_output(['git','ls-files','-z'],cwd=r).split(b'\0'));entries=[]
suffixes={'.h','.hpp','.c','.cpp','.inc','.py','.sh','.asm','.S','.ld','.lds','.md','.json','.cfg','.yml','.yaml'}
for raw in paths:
 if not raw:continue
 p=r/raw.decode();rel=str(p.relative_to(r))
 if not p.is_file() or '/dowody/' in rel or p.suffix not in suffixes and p.name!='Makefile':continue
 digest=hashlib.sha256(p.read_bytes()).hexdigest();old=baseline['sha256'].get(rel)
 entries.append(dict(plik=rel,sledzony=raw in tracked,sha256=digest,etap4='nowy' if old is None else 'zmieniony' if old!=digest else 'bez_zmian'))
all_files=[]
for raw in paths:
 if not raw:continue
 p=r/raw.decode();rel=str(p.relative_to(r))
 if not p.is_file() or rel=='docs/bursztynowa-tarcza/dowody/etap4/inwentarz.json':continue
 all_files.append(dict(plik=rel,sledzony=raw in tracked,rozmiar=p.stat().st_size,sha256=hashlib.sha256(p.read_bytes()).hexdigest()))
state=dict(czas=datetime.datetime.now(datetime.timezone.utc).isoformat(),head=subprocess.check_output(['git','rev-parse','HEAD'],text=True,cwd=r).strip(),galaz=subprocess.check_output(['git','branch','--show-current'],text=True,cwd=r).strip(),status=subprocess.check_output(['git','status','--porcelain=v1'],text=True,cwd=r),zrodla=entries,wszystkie_pliki=all_files,uwaga='Pełny wykaz obejmuje śledzone i nieśledzone pliki widoczne w git ls-files -co; osobno wyodrębniono źródła. Pominięto wyłącznie haszowanie tego inwentarza oraz pliki ignorowane przez Git.')
(out/'inwentarz.json').write_text(json.dumps(state,ensure_ascii=False,indent=2)+'\n')
for cmd,name in [(['git','diff','--check'],'git-diff-check.txt'),(['git','diff','--stat'],'git-diff-stat.txt')]:
 z=subprocess.run(cmd,cwd=r,capture_output=True,text=True);(out/name).write_text(z.stdout+z.stderr);assert z.returncode==0
print('Zapisano',len(entries),'źródeł,',sum(e['etap4']!='bez_zmian' for e in entries),'nowych/zmienionych w etapie 4.')
