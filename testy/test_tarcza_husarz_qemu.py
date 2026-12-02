#!/usr/bin/env python3
"""Zwykły Husarz + worker, lokalny HTTP, rzeczywiste GUI Tarczy. Bez dysku danych."""
from pathlib import Path
import json,statistics,struct,sys,time,math,hashlib
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'narzedzia'))
from desktop_qemu_lib import Guest
OUT=ROOT/'.tarcza-test/etap4/husarz-siec';OUT.mkdir(parents=True,exist_ok=True)
pages=OUT/'strony';pages.mkdir(exist_ok=True)
for name,color in [('before','green'),('denied','red'),('restored','blue')]:
 (pages/(name+'.html')).write_text('<html><body style="background:'+color+'"><h1>'+name+'</h1></body></html>')
g=Guest(ROOT/'BursztynOS-dev.iso',OUT,pages=pages,timeout=420)
def stat(v):
 v=sorted(v);return dict(n=len(v),min=v[0],median=statistics.median(v),max=v[-1],p95=v[math.ceil(len(v)*.95)-1],p99=v[math.ceil(len(v)*.99)-1])
try:
 g.boot_to_desktop();g.launch('Husarz');browser=g.observer('przegladarka.elf','Husarz');g.wait(lambda:bool(browser.pid()),'Husarz',60)
 def navigate(name):g.key('ctrl','l');g.type_text('http://10.0.2.100/'+name+'.html');g.key('ret')
 def seen(name):return any(p=='/'+name+'.html' for _,p in g.requests)
 def content():
  p=struct.unpack('<Q',browser.user(browser.address('(anonymous namespace)::zakladki')+2048,8))[0]
  return browser.user(p,256).split(b'\0',1)[0].decode('utf-8','replace') if p else ''
 navigate('before');g.wait(lambda:seen('before'),'HTTP before',90);time.sleep(2);g.screenshot('01-przed')
 print('PASS: zwykły Husarz i worker pobrały stronę z lokalnego HTTP',flush=True)
 identities=[]
 process_bytes=browser.physical(g.symbol('tablica_procesow'),browser.layout['process_size']*16)
 expected={b'/programy/przegladarka.cebula/przegladarka.bur':'przegladarka.bin',b'/programy/husarz-worker.cebula/husarz-worker.bur':'husarz_worker.bin'}
 for pid in range(1,16):
  path=process_bytes[pid*144+72:pid*144+136].split(b'\0',1)[0]
  if path not in expected:continue
  raw=browser.physical(g.symbol('TozsamoscObrazu::tabela')+pid*80,80)
  generation,state,algorithm,size=struct.unpack_from('<QIIQ',raw)
  data=(ROOT/expected[path]).read_bytes();assert state==1 and algorithm==1 and size==len(data) and raw[24:56]==hashlib.sha256(data).digest()
  assert struct.unpack_from('<I',raw,76)[0]==0
  identities.append(dict(pid=pid,generation=generation,image=expected[path],size=size,sha256=raw[24:56].hex()))
 assert len(identities)==2,'Missing ordinary browser or worker image identity'
 (OUT/'identities.json').write_text(json.dumps(identities,indent=2)+'\n')
 print('PASS: zwykły Husarz i worker mają pełne ImageId zgodne z oryginalnymi BUR',flush=True)

 g.launch('tarcza');shield=g.observer('tarcza.elf','Bursztynowa Tarcza');g.wait(lambda:bool(shield.pid()),'Tarcza',60);time.sleep(2)
 x,y,_,_=shield.window();g.click(x+150,y+100);g.click(x+100,y+138);g.click(x+300,y+138);time.sleep(1)
 ps=browser.physical(g.symbol('tablica_procesow'),browser.layout['process_size']*16)
 rows=[i for i in range(16) if i==0 or struct.unpack_from('<I',ps,i*browser.layout['process_size']+browser.layout['state_offset'])[0]!=0]
 g.click(x+100,y+162+rows.index(browser.pid())*22);g.click(x+270,y+100)
 g.click(x+33,y+214);g.click(x+350,y+214);g.key('tab');g.key('ret');g.screenshot('02-ograniczenie')
 g.launch('Husarz');navigate('denied')
 g.wait(lambda:'Nie udało się pobrać strony.' in content(),'zakończona odmowa nowego żądania',90)
 assert not seen('denied'),'Nowy URL dotarł do HTTP po ograniczeniu'
 g.screenshot('03-odmowa-bez-cache');print('PASS: nowy niebuforowany URL odrzucony; brak żądania na serwerze i rzeczywisty błąd pobierania',flush=True)
 g.launch('tarcza');g.click(x+600,y+214);g.key('tab');g.key('ret')
 g.launch('Husarz');navigate('restored');g.wait(lambda:seen('restored'),'HTTP po przywróceniu',90);time.sleep(2);g.screenshot('04-przywrocenie')
 print('PASS: nowy URL pobrany po przywróceniu domeny, zwykły worker działa',flush=True)
 g.launch('tarcza');g.click(x+450,y+100);g.screenshot('05-dziennik-v2')
 samples={}
 for name,cap in [('przygotuj',64),('zatwierdz',64),('odswiezanie',128)]:
  count=shield.value('tarcza_'+name+('_probki' if name=='odswiezanie' else '_liczba'),'<Q')
  samples[name]=list(struct.unpack('<'+str(cap)+'Q',shield.user(shield.address('tarcza_'+name+'_pomiary'),cap*8))[:min(cap,count)])
 (OUT/'benchmark-gui-surowe.json').write_text(json.dumps(samples,indent=2)+'\n')
 (OUT/'benchmark-gui.json').write_text(json.dumps({k:stat(v) for k,v in samples.items() if v},indent=2)+'\n')
 assert all(s not in g.serial_path.read_text(errors='replace') for s in g.faults)
 print('PASS: natywny dziennik i pomiary GUI; brak błędu gościa',flush=True)
finally:
 (OUT/'http.json').write_text(json.dumps(g.requests,indent=2)+'\n');g.close()
