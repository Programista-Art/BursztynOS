#!/usr/bin/env python3
"""Physical wake gestures must not confirm a pending Shield policy change."""
import json, socketserver,struct,sys,threading,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'narzedzia'))
from desktop_qemu_lib import Guest
class Server(socketserver.ThreadingTCPServer):allow_reuse_address=True;daemon_threads=True
class Connection(socketserver.BaseRequestHandler):
 def handle(self):
  while self.request.recv(4096):pass
srv=Server(('127.0.0.1',19090),Connection);threading.Thread(target=srv.serve_forever,daemon=True).start()
build=ROOT/'.stage2b-build/integracja-etap2-pzb';out=build/'qemu-wake-authorization-retry';layout=json.loads((ROOT/'.bsf-test/settings-stage2-layout.json').read_text());g=Guest(build/'diagnostic.iso',out,build=build,timeout=650,extra_args=('-netdev','user,id=pzbnet','-device','virtio-net-pci,netdev=pzbnet,disable-legacy=on'));results={}
def save(k,v):results[k]=v;(out/'results.json').write_text(json.dumps(results,indent=2)+'\n');print(k,v,flush=True)
def ptr(o,a):return struct.unpack('<Q',o.user(a,8))[0]
def click(o,obj):
 x,y,w,h=struct.unpack('<4i',o.user(obj+layout['Kontrolka.obszar_ekranu_'],16));wx,wy,_,_=o.window();g.click(wx+x+w//2,wy+y+h//2)
try:
 g.boot_to_desktop();g.launch('ustawienia');settings=g.observer('ustawienia.elf','Ustawienia');g.wait(lambda:settings.pid(),'Settings',90)
 body=settings.object('SettingsUI::Body');click(settings,ptr(settings,body+layout['Body.nav']+8));power=settings.object('SettingsUI::PowerPage')
 click(settings,ptr(settings,power+layout['PowerPage.dim_choice']));g.key('home');g.key('down');g.key('ret');click(settings,ptr(settings,power+layout['PowerPage.save']))
 g.wait(lambda:g.word(g.symbol('grafika_obsluz_bezczynnosc()::prog'))==60,'idle policy',30)
 sx,sy,sw,sh=settings.window();g.click(sx+sw-16,sy+14);g.wait(lambda:not settings.pid(),'close Settings',60)
 g.launch('Husarz');app=g.observer(build/'proby/przegladarka.elf','Próba sieci Tarczy');g.wait(lambda:app.pid(),'probe',90);g.wait(lambda:app.value('proba_sukces','<Q')>0,'authorized TCP',60)
 g.launch('tarcza');shield=g.observer('tarcza.elf','Bursztynowa Tarcza');g.wait(lambda:shield.pid(),'Shield',90);g.wait(lambda:shield.value('tarcza_odswiezanie_probki','<Q')>0,'Shield refresh',90)
 # Zwykła ścieżka powiadomienia i dialog przy limicie, z żywą Tarczą.
 g.launch('ustawienia');g.wait(lambda:settings.pid(),'Settings with Shield',90)
 body=settings.object('SettingsUI::Body');click(settings,ptr(settings,body+layout['Body.nav']+8));power=settings.object('SettingsUI::PowerPage')
 visual=g.symbol('(anonymous namespace)::visual_popup');popup=g.symbol('(anonymous namespace)::application_popup')
 click(settings,ptr(settings,power+layout['PowerPage.save']));g.wait(lambda:bool(g.word(visual,'b')),'toast with Shield',30)
 assert shield.pid();g.screenshot('toast-with-shield');save('notification_with_shield',True)
 for _ in range(3):click(settings,ptr(settings,power+layout['PowerPage.save']))
 g.wait(lambda:bool(g.word(popup,'b')),'fallback after broker limit',30);assert shield.pid()
 g.screenshot('fallback-with-shield');save('rate_limit_fallback_with_shield',True)
 g.key('ret');g.wait(lambda:not g.word(popup,'b'),'dismiss fallback',30)
 sx,sy,sw,sh=settings.window();g.click(sx+sw-16,sy+14);g.wait(lambda:not settings.pid(),'close second Settings',60)
 g.launch('tarcza');g.wait(lambda:g.word(g.symbol('aktywny_pid_gui'))==shield.pid(),'focus Shield',30)
 x,y,w,h=shield.window();g.click(x+150,y+100);g.click(x+200,y+206);g.click(x+270,y+100)
 g.click(x+33,y+214);g.click(x+350,y+214)
 popup=g.symbol('(anonymous namespace)::application_popup');blank=g.symbol('Bezczynnosc::wygaszony')
 g.wait(lambda:bool(g.word(popup,'b')),'policy confirmation',30);g.key('tab') # focus OK
 before=app.value('proba_odmowa','<Q');g.wait(lambda:bool(g.word(blank,'b')),'keyboard blank',150)
 g.screenshot('keyboard-blank');g.key('ret');g.wait(lambda:not g.word(blank,'b'),'keyboard wake',30)
 time.sleep(2);assert app.value('proba_odmowa','<Q')==before and g.word(popup,'b')
 g.screenshot('keyboard-wake-no-confirm');save('keyboard_wake_does_not_confirm',True)
 g.key('ret');g.wait(lambda:not g.word(popup,'b') or app.value('proba_odmowa','<Q')>before,'post-wake decision',40)
 if app.value('proba_odmowa','<Q')==before:
  # The existing token can expire while waiting for the real 60 s idle period.
  # Prepare a fresh request; do not extend or bypass the authorization TTL.
  save('pending_token_not_applied_after_wake',True)
  x,y,w,h=shield.window();g.click(x+33,y+214);g.click(x+350,y+214)
  g.wait(lambda:bool(g.word(popup,'b')),'fresh confirmation',30);g.key('tab');g.key('ret')
 g.wait(lambda:app.value('proba_odmowa','<Q')>before,'fresh physical confirmation',40);save('later_physical_confirmation_applies',True)
 # Porównujemy migawkę BWS 112 pobraną przez prawdziwą Tarczę z osobną
 # migawką domen BWS 113 oraz kernelową generacją PID, nie tylko ze zrzutem.
 offsets=json.loads((ROOT/'.bsf-test/tarcza-layout-etap2.json').read_text());window=shield.object('TarczaUI::OknoTarczy');pid=app.pid()
 generation=g.word(g.symbol('g_generacja_procesu')+pid*8,'g')
 def observed_denial():
  policy=shield.user(window+offsets['OknoTarczy.polityki2'],1312)
  version,count=struct.unpack_from('<II',policy)
  if version!=2 or count>16:return None
  records=[struct.unpack_from('<IIQQ',policy,32+i*80) for i in range(count)]
  match=[r for r in records if r[0]==pid and r[2]==generation]
  if not match:return None
  domain=match[0][3];base=window+offsets['OknoTarczy.zdarzenia2']
  head=shield.user(base,48);ver,n=struct.unpack_from('<II',head)
  if ver!=2 or n>512:return None
  rows=shield.user(base+48,n*128)
  for i in range(n):
   row=rows[i*128:(i+1)*128];gen,dom=struct.unpack_from('<QQ',row,48);who,_,_,bws,kind,decision=struct.unpack_from('<6I',row,96)
   if who==pid and gen==generation and dom==domain and bws in (79,80,81) and decision==1:
    return {'pid':pid,'generation':gen,'domain':dom,'bws':bws,'category':kind,'decision':decision}
  return None
 g.wait(lambda:bool(observed_denial()),'authenticated denial in BWS 112/113',60)
 save('denial_identity_and_operation',observed_denial())
 x,y,w,h=shield.window();g.click(x+600,y+214);g.key('tab');g.key('ret');g.wait(lambda:app.value('proba_sukces','<Q')>1,'network restored',40)
 # Fresh request and pointer positioned over the dialog OK before blanking.
 x,y,w,h=shield.window();g.click(x+33,y+214);g.click(x+350,y+214);g.wait(lambda:bool(g.word(popup,'b')),'second confirmation',30)
 px,py,pw,ph=struct.unpack('<4i',shield.physical(popup+12,16));g.move(px+pw-142,py+ph-24)
 before=app.value('proba_odmowa','<Q');g.wait(lambda:bool(g.word(blank,'b')),'mouse blank',150)
 g.hmp('mouse_button 1');g.wait(lambda:not g.word(blank,'b'),'mouse wake',30);g.hmp('mouse_button 0')
 g.wait(lambda:g.word(g.symbol('Bezczynnosc::przyciski_wybudzenia'),'b')==0,'mouse released',20);time.sleep(2)
 assert app.value('proba_odmowa','<Q')==before and g.word(popup,'b')
 g.screenshot('mouse-wake-no-confirm');save('mouse_wake_does_not_confirm',True)
 g.key('esc');g.wait(lambda:not g.word(popup,'b'),'cancel pending mouse confirmation',30)
 save('mouse_pending_request_cancelled',True)
except Exception as exc:
 save('failure',repr(exc))
 try:g.screenshot('failure')
 except Exception:pass
 raise
finally:g.close();srv.shutdown();srv.server_close()
