#!/usr/bin/env python3
"""Ordinary native apps and identity GUI; read-only QMP observation, no data disk."""
from pathlib import Path
import sys,struct,json,time,hashlib,subprocess,argparse
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'narzedzia'))
from desktop_qemu_lib import Guest
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--out',type=Path,default=ROOT/'.tarcza-test/etap5a/gui')
OUT=parser.parse_args().out;OUT.mkdir(parents=True,exist_ok=True)
layout=json.loads(subprocess.check_output([ROOT/'.tarcza-test/etap5a/ui-layout'],text=True))
g=Guest(ROOT/'BursztynOS-dev.iso',OUT,timeout=420)
results=[]
try:
 g.boot_to_desktop();g.launch('notatnik');note=g.observer('notatnik.elf','Notatnik');g.wait(lambda:bool(note.pid()),'Notatnik',60)
 g.launch('tarcza');shield=g.observer('tarcza.elf','Bursztynowa Tarcza');g.wait(lambda:bool(shield.pid()),'Tarcza',60);time.sleep(2)
 def image(pid,filename):
  raw=shield.physical(g.symbol('TozsamoscObrazu::tabela')+pid*80,80)
  generation,state,algorithm,size=struct.unpack_from('<QIIQ',raw)
  content=(ROOT/filename).read_bytes();assert state==1 and algorithm==1 and size==len(content)
  assert raw[24:56]==hashlib.sha256(content).digest()
  fmt,origin,signature,system,role,product=struct.unpack_from('<6I',raw,56)
  assert fmt==2 and product==0
  results.append(dict(pid=pid,generation=generation,size=size,sha256=raw[24:56].hex(),format=fmt,origin=origin,signature=signature,system=system,role=role,product=product,host_image=filename))
  return raw
 first=image(note.pid(),'notatnik.bin');manager=image(shield.pid(),'tarcza.bin');assert struct.unpack_from('<I',manager,72)[0]==2
 x,y,w,h=shield.window();g.click(x+150,y+100);g.click(x+100,y+138);g.click(x+300,y+138);time.sleep(1)
 ps=shield.physical(g.symbol('tablica_procesow'),shield.layout['process_size']*16)
 rows=[i for i in range(16) if i==0 or struct.unpack_from('<I',ps,i*shield.layout['process_size']+shield.layout['state_offset'])[0]!=0]
 g.click(x+100,y+162+rows.index(note.pid())*22);g.click(x+640,y+100)
 obj=shield.object('TarczaUI::OknoTarczy');assert obj
 def response():return shield.user(obj+layout['identity'],96)
 g.wait(lambda:struct.unpack_from('<I',response(),8)[0]==note.pid(),'identity delivered to native GUI',30)
 q=response();assert q[24:]==first[8:] and struct.unpack_from('<Q',q,16)[0]==struct.unpack_from('<Q',first)[0]
 detail_ptr=struct.unpack('<Q',shield.user(obj+layout['details']+layout['details_identity'],8))[0];assert detail_ptr==obj+layout['identity']
 g.screenshot('01-tozsamosc-notatnika')
 g.click(x+400,y+300);g.key('end');time.sleep(1);g.screenshot('02-tozsamosc-podpis-produkt')
 print('PASS: native Tarcza details use authoritative BWS117 result; SHA matches complete host BUR; product absent',flush=True)
 old_pid=note.pid();g.launch('notatnik');a,b,c,d=note.window();g.click(a+c-16,b+14);g.wait(lambda:not note.pid(),'Notatnik closed',30)
 g.wait(lambda:shield.physical(g.symbol('TozsamoscObrazu::tabela')+old_pid*80,8)==bytes(8),'identity cleanup after actual termination',30)
 print('PASS: real deferred process cleanup removes identity sidecar',flush=True)
 g.launch('notatnik');g.wait(lambda:bool(note.pid()),'Notatnik restarted',45);again=image(note.pid(),'notatnik.bin')
 if note.pid()==old_pid:assert again[:8]!=first[:8]
 assert again[24:56]==first[24:56]
 print('PASS: new process retains identical image identity with fresh generation',flush=True)
 g.launch('tarcza');g.screenshot('03-po-restarcie-procesu')
 assert all(s not in g.serial_path.read_text(errors='replace') for s in g.faults)
finally:
 (OUT/'wynik.json').write_text(json.dumps(results,indent=2)+'\n');g.close()
