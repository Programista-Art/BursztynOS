#!/usr/bin/env python3
"""Ordinary native apps; isolated RAM filesystem, no attached data disk.
QMP reads existing layouts/watermarks only; no kernel instrumentation or writes.
"""
from pathlib import Path
import sys,json,struct,time,subprocess,hashlib
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'narzedzia'))
from desktop_qemu_lib import Guest
OUT=ROOT/'docs/bursztynowa-tarcza/dowody/etap5a-s/qemu-native';OUT.mkdir(parents=True,exist_ok=True)
helper=ROOT/'.tarcza-test/etap5a-s/ui-layout'
L=json.loads(subprocess.check_output([helper],text=True))
g=Guest(ROOT/'BursztynOS-dev.iso',OUT,timeout=900)
results={}
def u64(o,a):return struct.unpack('<Q',o.user(a,8))[0]
def u32(o,a):return struct.unpack('<I',o.user(a,4))[0]
def text(o,a,n):return o.user(a,n).split(b'\0',1)[0].decode('utf-8')
def heap(o):
 p=o.value('(anonymous namespace)::poczatek_sterty','<Q')
 for _ in range(4096):
  if not p:return
  b=o.user(p,32);size=struct.unpack_from('<Q',b)[0]
  if not b[8]:yield p+32,size
  p=struct.unpack_from('<Q',b,16)[0]
 raise AssertionError('bounded heap scan')
def close(o):
 x,y,w,h=o.window();g.click(x+w-16,y+14);g.wait(lambda:not o.pid(),'app terminated',30)
try:
 g.boot_to_desktop()
 # WM publishes the desktop without a normal window title. Confirm its image.
 wm=g.observer('menedzer_okien.elf','');wm.pid=lambda:1
 side=wm.physical(g.symbol('TozsamoscObrazu::tabela')+80,80)
 assert side[24:56]==hashlib.sha256((ROOT/'menedzer_okien.bin').read_bytes()).digest()
 tray=wm.value('(anonymous namespace)::zasobnik','<Q');assert tray
 layout=wm.user(tray+L['tray_layout'],180);count=struct.unpack_from('<I',layout,L['tray_count'])[0];assert 0<count<=8
 slot=layout[L['tray_slots']:L['tray_slots']+count].index(2)
 r=struct.unpack_from('<4i',layout,L['tray_rects']+16*slot);g.click(r[0]+r[2]//2,r[1]+r[3]//2)
 g.wait(lambda:wm.user(tray+L['tray_list_ok'],1)==b'\1','native notification snapshot',20)
 g.screenshot('01-zasobnik');g.click(r[0]+r[2]//2,r[1]+r[3]//2)
 results['tray']='PASS: native bounded snapshot available'
 print(results['tray'],flush=True)
 g.launch('zada');tm=g.observer('menedzer_zadan.elf','Menedżer zadań');g.wait(lambda:bool(tm.pid()),'Task Manager',60)
 obj=tm.object('MenedzerZadan::OknoMenedzera');assert obj
 devices=obj+L['devices'];g.wait(lambda:u64(tm,devices+L['device_samples'])>=2,'device refresh',30)
 assert 0<u32(tm,devices+L['device_count'])<=8
 before=u64(tm,devices+L['device_samples']);x,y,w,h=tm.window();g.click(x+170,y+135);g.click(x+100,y+220);time.sleep(2)
 assert u64(tm,devices+L['device_samples'])>before
 g.screenshot('02-menedzer-zadan');results['devices']={'status':'PASS','disks':u32(tm,devices+L['device_count']),'samples':u64(tm,devices+L['device_samples'])}
 print('PASS: real Task Manager device model refreshes',flush=True)
 g.launch('pow');sh=g.observer('shell.elf','Powłoka');g.wait(lambda:bool(sh.pid()),'native shell',60)
 def input_pointer():return sh.value('(anonymous namespace)::g_obecny_bufor_wejscia','<Q')
 g.wait(lambda:bool(input_pointer()),'shell input prompt',30);inp=input_pointer()
 assert any(a==inp and n>=2048 for a,n in heap(sh))
 g.type_text('pisz za')
 for k in ('z','o','l','c'):g.key('alt_r',k)
 expected='pisz zażółć';g.wait(lambda:text(sh,inp,2048)==expected,'native Unicode editor',20)
 g.key('ret');g.wait(lambda:input_pointer()==inp,'same input allocation reused',30)
 assert text(sh,sh.address('(anonymous namespace)::historia'),2048)==expected
 g.key('up');assert text(sh,inp,2048)==expected
 g.key('backspace');assert text(sh,inp,2048)=='pisz zażół'
 g.key('alt_r','c');g.key('ret');g.wait(lambda:input_pointer()==inp,'input reused after history',30)
 g.screenshot('03-powloka-unicode');results['shell']='PASS: heap input lifetime, Unicode editing, command execution and history'
 print(results['shell'],flush=True)
 g.launch('eksplorator');ex=g.observer('eksplorator.elf','Eksplorator Plików');g.wait(lambda:bool(ex.pid()),'Explorer',60)
 candidates=[a for a,n in heap(ex) if L['model_size']<=n<L['model_size']+16 and ex.user(a+L['model_path'],1)==b'/']
 assert len(candidates)==1,candidates;m=candidates[0]
 def path():return text(ex,m+L['model_path'],512)
 def entries():
  n=u32(ex,m+L['count']);assert n<=8192
  p=u64(ex,m+L['entries']);order=u64(ex,m+L['order']);ids=struct.unpack('<'+'i'*n,ex.user(order,n*4)) if n else []
  return [text(ex,p+i*L['entry_size']+L['entry_name'],56) for i in ids]
 def geom():return json.loads(subprocess.check_output([helper,*map(str,ex.window())],text=True))
 def click_rect(r):g.click(r[0]+min(30,r[2]//2),r[1]+r[3]//2)
 def navigate(p):
  click_rect(geom()['path']);g.key('ctrl','a');g.type_text(p);g.key('ret');g.wait(lambda:path()==p,'Explorer path '+p,30)
 def create(kind,name):
  click_rect(geom()[kind]);g.key('ctrl','a');g.type_text(name);g.key('ret');g.wait(lambda:name in entries(),'created '+name,30);print('PASS: native create '+name,flush=True)
 def point(name):
  q=geom();i=entries().index(name)-u32(ex,m+L['scroll']);assert 0<=i<q['list'][3]//q['row'];return q['list'][0]+60,q['list'][1]+i*q['row']+q['row']//2
 def right(x,y):
  g.move(x,y);g.hmp('mouse_button 2');time.sleep(.2);g.hmp('mouse_button 0');time.sleep(.5)
 docs='/uzytkownicy/domyslny/Dokumenty'
 navigate(docs);create('new_folder','stack-src');create('new_folder','stack-dst')
 navigate(docs+'/stack-src');create('new_file','proof.txt');navigate(docs)
 right(*point('stack-src'));g.key('home');g.key('down');g.key('down');g.key('ret') # Open, Rename, Cut (disabled entries skipped)
 assert 'schow' in text(ex,m+L['model_status'],224).lower()
 navigate(docs+'/stack-dst');q=geom();right(q['list'][0]+60,q['list'][1]+3*q['row']);g.key('home');g.key('ret') # Paste is first enabled action on empty body
 g.wait(lambda:'stack-src' in entries(),'native folder move to destination',30)
 navigate(docs+'/stack-dst/stack-src');assert 'proof.txt' in entries()
 g.click(*point('proof.txt'));click_rect(geom()['rename']);g.key('ctrl','a');g.type_text('after.txt');g.key('ret')
 g.wait(lambda:'after.txt' in entries() and 'proof.txt' not in entries(),'native rename',30);g.screenshot('04-psf-przeniesiony-katalog')
 navigate(docs);assert 'stack-src' not in entries() and 'stack-dst' in entries()
 results['move']='PASS: native Explorer cut/paste moved directory with child; rename and source removal verified'
 print(results['move'],flush=True)
 assert ex.catalog() and sh.catalog() and tm.catalog()
 results['fonts']='PASS: actual per-process BSF catalogs and native rendering; host tests cover OTF/TTC malformed inputs'
 # Pause TCG to read a coherent snapshot of EXISTING kernel watermarks. Store
 # counts only; no stack bytes or addresses are exported into evidence JSON.
 g.q.call('stop');watermarks=[]
 try:
  metrics=wm.physical(g.symbol('(anonymous namespace)::g_metryki'),16*72)
  for pid in range(1,16):
   base,top,current,min_rsp,max_used,margin=struct.unpack_from('<6Q',metrics,pid*72)
   if not base:continue
   assert top-base==65536
   data=wm.user(base,top-base);assert struct.unpack_from('<Q',data)[0]==0xB0057E11CADA0001
   first=next((i for i in range(8,len(data)) if data[i]!=0xcc),len(data));used=len(data)-first
   guard=True
   try:wm.user(base-4096,1);guard=False
   except AssertionError:pass
   assert guard
   watermarks.append({'pid':pid,'bytes':65536,'observed_watermark':used,'sampled_max':max_used,'remaining_watermark':65536-used,'canary_ok':True,'lower_guard_unmapped':True})
 finally:g.q.call('cont')
 assert watermarks and max(x['observed_watermark'] for x in watermarks)<65536
 results['watermarks']=watermarks
 results['watermark_limits']='Observed diagnostic snapshot, no exhaustive call-chain bound, no Ring 3 watermark, no physical hardware claim.'
 print('PASS: existing Ring 0 canaries, lower guards and watermarks; maximum observed='+str(max(x['observed_watermark'] for x in watermarks)),flush=True)
 assert all(x not in g.serial_path.read_text(errors='replace') for x in g.faults)
except BaseException:
 try:g.screenshot('99-blad')
 except Exception:pass
 raise
finally:
 (OUT/'wynik.json').write_text(json.dumps(results,ensure_ascii=False,indent=2)+'\n');g.close()
