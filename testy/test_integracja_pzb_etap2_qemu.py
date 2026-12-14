#!/usr/bin/env python3
"""Prawdziwe klikniecia QMP w natywnej Tarczy; zwykle aplikacje testowe PZB 4.
Wymaga iso-dev z testy/tarcza/buduj_proby.py. Zadnych dyskow danych.
"""
from pathlib import Path
import sys,time,socketserver,threading,json,struct,os,statistics,math
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'narzedzia'))
from desktop_qemu_lib import Guest
out=Path(os.environ.get('TARCZA_QEMU_OUTPUT',str(ROOT/('.tarcza-test/etap3/qemu-autoryzacja' if '--autoryzacja' in sys.argv else '.tarcza-test/etap3/qemu-runtime'))));out.mkdir(parents=True,exist_ok=True)
def stats(v):
 v=sorted(v);return dict(n=len(v),min=v[0],median=statistics.median(v),max=v[-1],p95=v[math.ceil(len(v)*.95)-1],p99=v[math.ceil(len(v)*.99)-1])
payload=[]
class Server(socketserver.ThreadingTCPServer):allow_reuse_address=True;daemon_threads=True
class Connection(socketserver.BaseRequestHandler):
 def handle(self):
  while True:
   data=self.request.recv(4096)
   if not data:break
   payload.append(data.decode('ascii','replace'))
srv=Server(('127.0.0.1',19090),Connection);threading.Thread(target=srv.serve_forever,daemon=True).start()
g=Guest(ROOT/'.stage2b-build/integracja-etap2-pzb/diagnostic.iso',out,build=ROOT/'.stage2b-build/integracja-etap2-pzb',timeout=1200,extra_args=('-netdev','user,id=pzbnet','-device','virtio-net-pci,netdev=pzbnet,disable-legacy=on'))
try:
 g.boot_to_desktop();g.launch('Husarz')
 app=g.observer(ROOT/'.stage2b-build/integracja-etap2-pzb/proby/przegladarka.elf','Próba sieci Tarczy')
 g.wait(lambda:bool(app.pid()),'aplikacja proby',60)
 g.wait(lambda:app.value('proba_sukces','<Q')>0,'aktywne TCP przed ograniczeniem',60)
 print('PASS: rzeczywiste aktywne TCP przed zmiana',flush=True)
 g.launch('tarcza');shield=g.observer('tarcza.elf','Bursztynowa Tarcza');g.wait(lambda:bool(shield.pid()),'Tarcza',60)
 time.sleep(2)
 if '--autoryzacja' in sys.argv:
  assert '[TARCZA-AUTH] WSKAZNIKI_112_113_115_PASS' in g.serial_path.read_text(errors='replace')
  assert shield.value('proba_bws_autoryzowany','<Q')==1
  print('PASS: rzeczywisty autoryzowany BWS 112/113/115, wskazniki i wersje',flush=True)
  assert '[TARCZA-IDENTITY] BWS117_PASS' in g.serial_path.read_text(errors='replace')
  raw=shield.user(shield.address('proba_identity'),16*96)
  identities=[]
  for i in range(1,16):
   record=raw[i*96:(i+1)*96]
   if struct.unpack_from('<I',record)[0]!=1:continue
   image_size=struct.unpack_from('<Q',record,32)[0];digest=record[40:72].hex()
   # Every exported entry must equal the loader-owned generation and snapshot.
   sidecar=shield.physical(g.symbol('TozsamoscObrazu::tabela')+i*80,80)
   assert struct.unpack_from('<Q',sidecar)[0]==struct.unpack_from('<Q',record,16)[0]
   assert sidecar[8:]==record[24:]
   identities.append(dict(pid=i,size=image_size,sha256=digest))
  (out/'identity-bws117.json').write_text(json.dumps(identities,indent=2)+'\n')
  samples117=list(struct.unpack('<128Q',shield.user(shield.address('proba_identity_ns'),128*8)))
  (out/'benchmark-117.json').write_text(json.dumps(dict(stats=stats(samples117),raw=samples117),indent=2)+'\n')
  print('PASS: rzeczywisty BWS117 — autoryzacja, zakresy, wersje, sidecary i pomiar 128 probek',flush=True)
  metryki={s:shield.value(s,'<Q') for s in ['proba_103_suma','proba_103_min','proba_103_max','proba_103_probki']}
  samples=struct.unpack('<768Q',shield.user(shield.address('proba_pomiary'),768*8))
  names=['103-pelny','103-bez-pamieci','113-v3','112-v1','112-v2','115-anuluj']
  (out/'benchmark-bws.json').write_text(json.dumps({n:stats(samples[i*128:(i+1)*128]) for i,n in enumerate(names)},indent=2)+'\n')
  (out/'benchmark-bws-surowe.json').write_text(json.dumps({n:list(samples[i*128:(i+1)*128]) for i,n in enumerate(names)},indent=2)+'\n')
  (out/'pomiar-103.json').write_text(json.dumps(metryki,indent=2)+'\n');print('POMIAR: rzeczywisty BWS103 TCG ns',metryki,flush=True)
 gui_samples={}
 def zbierz_gui():
  for name,cap in [('przygotuj',64),('zatwierdz',64),('odswiezanie',128)]:
   count=shield.value('tarcza_'+name+('_probki' if name=='odswiezanie' else '_liczba'),'<Q')
   samples=struct.unpack('<'+str(cap)+'Q',shield.user(shield.address('tarcza_'+name+'_pomiary'),cap*8))[:min(count,cap)]
   gui_samples.setdefault(name,[]).extend(samples)
  (out/'benchmark-gui-surowe.json').write_text(json.dumps(gui_samples,indent=2)+'\n')
  (out/'benchmark-gui.json').write_text(json.dumps({k:stats(v) for k,v in gui_samples.items() if v},indent=2)+'\n')
 g.screenshot('01-przeglad');print('GEOMETRIA',shield.window(),flush=True)
 x,y,w,h=shield.window();g.click(x+150,y+100);g.screenshot('02-aplikacje')
 g.click(x+200,y+206);g.click(x+270,y+100);g.screenshot('03-uprawnienia')
 g.click(x+33,y+214);g.click(x+350,y+214);g.screenshot('04-potwierdzenie')
 if '--probe' not in sys.argv:
  przed=app.value('proba_odmowa','<Q');g.key('esc');time.sleep(2)
  assert app.value('proba_odmowa','<Q')==przed,'Anulowanie zmienilo siec'
  print('PASS: anulowanie pozostawilo aktywne TCP',flush=True)
  g.click(x+33,y+214);g.click(x+350,y+214);g.screenshot('05-potwierdzenie-ponowne')
  start=time.monotonic();g.key('tab');g.key('ret')
  g.wait(lambda:app.value('proba_odmowa','<Q')>przed,'odmowa po cofnieciu',60)
  print('PASS: ograniczenie przez GUI, odmowa aktywnego TCP; obserwacja s',time.monotonic()-start,flush=True)
  g.screenshot('06-siec-ograniczona')
  g.launch('Testy systemu');g.wait(lambda:'odzysk\n' in ''.join(payload),'niezalezna aplikacja odzyskala zasob',90)
  print('PASS: niezalezna domena odzyskala globalne TCP',flush=True)
  g.launch('Husarz');g.key('tab');g.key('ret')
  g.wait(lambda:'POTOMEK_MANIFEST_ODMOWA' in g.serial_path.read_text(errors='replace'),'potomek z manifestem',60)
  print('PASS: potomek nie odzyskal sieci z manifestu',flush=True)
  g.launch('tarcza');x,y,w,h=shield.window();zbierz_gui();g.click(x+w-16,y+14)
  g.wait(lambda:not shield.pid(),'zamkniecie Tarczy',30)
  licznik=app.value('proba_odmowa','<Q');time.sleep(3);assert app.value('proba_odmowa','<Q')>licznik
  g.launch('tarcza');g.wait(lambda:bool(shield.pid()),'ponowne otwarcie Tarczy',60);time.sleep(2)
  x,y,w,h=shield.window();g.click(x+150,y+100);g.click(x+200,y+206);g.click(x+270,y+100)
  g.screenshot('07-ponowne-otwarcie-ograniczenia')
  print('PASS: zamkniecie Tarczy nie usunelo ograniczenia',flush=True)
  g.click(x+600,y+214);g.screenshot('08-przywrocenie-potwierdzenie');g.key('tab');g.key('ret')
  g.wait(lambda:'po\n' in ''.join(payload),'nowe TCP po przywroceniu',90)
  g.wait(lambda:app.value('proba_stary_uchwyt','<Q')==1,'stary uchwyt pozostaje niewazny',30)
  g.screenshot('09-przywrocone-uprawnienia')
  print('PASS: przywrocenie przez GUI, nowe TCP dziala, stary uchwyt nie odzyl',flush=True)
  assert app.value('proba_nieuprawniony','<Q')==1
  assert 'FAIL_' not in g.serial_path.read_text(errors='replace')
  print('PASS: proba bezposredniej nieuprawnionej mutacji odrzucona',flush=True)
  def wybierz(obserwator):
   g.launch('tarcza');xx,yy,ww,hh=shield.window();g.click(xx+150,yy+100)
   g.click(xx+100,yy+138);g.click(xx+300,yy+138);time.sleep(2)
   pid=obserwator.pid();size=obserwator.layout['process_size']
   ps=obserwator.physical(g.symbol('tablica_procesow'),size*16)
   rows=[i for i in range(16) if i==0 or struct.unpack_from('<I',ps,i*size+136)[0]!=0]
   index=rows.index(pid);g.click(xx+100,yy+162+index*22);g.click(xx+270,yy+100)
   return xx,yy
  def zastosuj_pole(obserwator,pozycja,nazwa,licznik):
   xx,yy=wybierz(obserwator);przed=obserwator.value(licznik,'<Q')
   g.click(xx+pozycja,yy+250);g.click(xx+350,yy+214);g.screenshot(nazwa+'-potwierdzenie');g.key('tab');g.key('ret')
   g.wait(lambda:obserwator.value(licznik,'<Q')>przed,nazwa+' odmowa',40);g.screenshot(nazwa+'-odmowa')
   print('PASS: GUI '+nazwa+' — rzeczywista odmowa BWS',flush=True)
  def przywroc_plik(obserwator,nazwa,licznik):
   przed=obserwator.value(licznik,'<Q');xx,yy=shield.window()[:2]
   g.click(xx+600,yy+214);g.key('tab');g.key('ret')
   g.wait(lambda:obserwator.value(licznik,'<Q')>przed,nazwa+' przywrocenie',40);g.screenshot(nazwa+'-przywrocenie')
   print('PASS: GUI '+nazwa+' — dozwolona operacja po przywroceniu',flush=True)
  zastosuj_pole(app,33,'10-odczyt','proba_odczyt_odmowa')
  przywroc_plik(app,'10-odczyt','proba_odczyt_ok')
  g.launch('Testy systemu');g.key('tab');g.key('ret')
  writer=g.observer(ROOT/'.stage2b-build/integracja-etap2-pzb/proby/husarz_worker.elf','Próba zapisu')
  g.wait(lambda:bool(writer.pid()),'proces zapisu',60);g.wait(lambda:writer.value('proba_zapis_ok','<Q')>0,'zapis przed',30)
  zastosuj_pole(writer,340,'11-zapis','proba_zapis_odmowa')
  przywroc_plik(writer,'11-zapis','proba_zapis_ok')
  g.launch('Grajek')
  private=g.observer(ROOT/'.stage2b-build/integracja-etap2-pzb/proby/grajek.elf','Próba własnych ustawień')
  g.wait(lambda:bool(private.pid()),'proces prywatnych ustawien',60);g.wait(lambda:private.value('proba_zapis_ok','<Q')>0,'prywatny zapis przed',30)
  zastosuj_pole(private,660,'12-ustawienia','proba_zapis_odmowa')
  przywroc_plik(private,'12-ustawienia','proba_zapis_ok')
  # Rzeczywiste obce przekazanie argumentu musi wstrzymac zmiane zamiast udawac cofniecie.
  g.launch('Husarz');g.key('tab');g.key('ret');time.sleep(1)
  xx,yy=wybierz(app);sukces=app.value('proba_sukces','<Q');odmowy=app.value('proba_odmowa','<Q')
  g.click(xx+33,yy+214);g.click(xx+350,yy+214);g.key('tab');g.key('ret');time.sleep(3)
  assert app.value('proba_odmowa','<Q')==odmowy and app.value('proba_sukces','<Q')>sukces
  g.screenshot('13-obca-delegacja-zajeta');print('PASS: obca delegacja nie pozwolila zglosic falszywego cofniecia',flush=True)
  def zamknij_przez_wm(o):
   pid=o.pid();assert pid
   for _ in range(16):
    aktywny=int.from_bytes(o.physical(g.symbol('aktywny_pid_gui'),4),'little')
    if aktywny==pid:break
    g.key('alt','tab')
   assert aktywny==pid,'Nie znaleziono okna przez Alt+Tab'
   a,b,c,d=o.window();g.click(a+c-16,b+14);g.wait(lambda:not o.pid(),'zamkniecie odbiorcy',30)
  zamknij_przez_wm(writer)
  helper=g.observer(ROOT/'.stage2b-build/integracja-etap2-pzb/proby/test.elf','Niezależna próba');zamknij_przez_wm(helper)
  xx,yy=wybierz(app);g.click(xx+33,yy+214);g.click(xx+350,yy+214);g.key('tab');g.key('ret')
  g.wait(lambda:app.value('proba_odmowa','<Q')>odmowy,'cofniecie po zakonczeniu domeny odbiorcy',40)
  g.screenshot('14-delegacja-zakonczona-ograniczenie');print('PASS: zakonczenie domeny odbiorcy zwolnilo rezerwacje; cofniecie dziala',flush=True)
  g.click(xx+600,yy+214);g.key('tab');g.key('ret')
  g.wait(lambda:app.value('proba_sukces','<Q')>sukces,'odtworzenie sieci przed kontekstem',30)
  g.launch('Husarz');g.key('tab');g.key('tab');g.key('ret')
  scope=g.observer(ROOT/'.stage2b-build/integracja-etap2-pzb/proby/husarz_worker.elf','Próba kontekstu zlecenia')
  g.wait(lambda:bool(scope.pid()),'proces kontekstu',40)
  g.wait(lambda:scope.value('proba_odczyt_ok','<Q')>0,'zlecenie przed zmiana',30)
  xx,yy=wybierz(app);przed=scope.value('proba_odczyt_odmowa','<Q')
  g.click(xx+33,yy+250);g.click(xx+350,yy+214);g.key('tab');g.key('ret')
  g.wait(lambda:scope.value('proba_odczyt_odmowa','<Q')>przed,'kontekst uniewazniony',40)
  przywroc_plik(app,'15-kontekst','proba_odczyt_ok')
  przed=scope.value('proba_odczyt_odmowa','<Q');ok=scope.value('proba_odczyt_ok','<Q');time.sleep(2)
  assert scope.value('proba_odczyt_odmowa','<Q')>przed and scope.value('proba_odczyt_ok','<Q')==ok
  g.screenshot('15-stare-zlecenie-nie-odzyskuje-praw')
  print('PASS: rzeczywisty BWS 114 v2 — stare zlecenie nie odzyskalo praw po przywroceniu domeny',flush=True)
  # Native operator input ends the old scope; only a new IPC request can proceed.
  for _ in range(16):
   if int.from_bytes(scope.physical(g.symbol('aktywny_pid_gui'),4),'little')==scope.pid():break
   g.key('alt','tab')
  g.key('tab');g.key('tab');g.key('ret')
  g.wait(lambda:scope.value('proba_odczyt_ok','<Q')>ok,'nowe zlecenie po BWS116',40)
  print('PASS: BWS 116 konczy tylko wlasny zakres; nowe zlecenie dziala w przywroconej domenie',flush=True)
  if '--etap4' in sys.argv:
   xx,yy=wybierz(app);odmowy=app.value('proba_odmowa','<Q');sukces=app.value('proba_sukces','<Q')
   g.click(xx+33,yy+214);g.click(xx+350,yy+214)
   g.key('alt','tab');g.launch('tarcza');g.key('tab');g.key('ret');time.sleep(2)
   assert app.value('proba_odmowa','<Q')==odmowy and app.value('proba_sukces','<Q')>sukces
   g.screenshot('16-fokus-odrzucone-potwierdzenie');g.key('esc')
   print('PASS: zmiana fokusu i powrót nie zastosowały starego żądania operatora',flush=True)
  g.launch('tarcza');zbierz_gui();xx,yy=shield.window()[:2];g.click(xx+450,yy+100);g.screenshot('17-dziennik-v2')
  print('PASS: natywny widok dziennika v2 i pomiary polityki/odswiezania',flush=True)


finally:
 g.close();srv.shutdown();srv.server_close();(out/'serwer.json').write_text(json.dumps(payload,indent=2)+'\n')
