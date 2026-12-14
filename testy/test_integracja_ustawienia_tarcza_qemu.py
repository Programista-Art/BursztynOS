#!/usr/bin/env python3
"""Production Live: Settings categories and both Shield entry points via input."""
import json, struct, sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'narzedzia'))
from desktop_qemu_lib import Guest
out=ROOT/'.stage2b-build/integracja-etap1/qemu-live-verified'
layout=json.loads((ROOT/'.bsf-test/settings-stage2-layout.json').read_text())
g=Guest(ROOT/'.stage2b-build/integracja-etap1/BursztynOS.iso',out,build=ROOT,timeout=600)
results={}
def save(k,v):
    results[k]=v;(out/'results.json').write_text(json.dumps(results,ensure_ascii=False,indent=2)+'\n');print(k,v,flush=True)
def ptr(o,a):return struct.unpack('<Q',o.user(a,8))[0]
def click(o,obj):
    x,y,w,h=struct.unpack('<4i',o.user(obj+layout['Kontrolka.obszar_ekranu_'],16));wx,wy,_,_=o.window();assert w>0 and h>0
    g.click(wx+x+w//2,wy+y+h//2)
try:
    g.boot_to_desktop();g.launch('ustawienia');s=g.observer('ustawienia.elf','Ustawienia')
    g.wait(lambda:s.pid(),'Settings',120);body=s.object('SettingsUI::Body')
    def nav(i):
        click(s,ptr(s,body+layout['Body.nav']+8*i))
        g.wait(lambda:struct.unpack('<I',s.user(body+layout['Body.active_category'],4))[0]==i,'category '+str(i),30)
    for i in range(7):nav(i)
    g.screenshot('testerzy');save('seven_categories',True)
    nav(0);page=s.object('SettingsUI::SystemPage');click(s,ptr(s,page+layout['SystemPage.tarcza']))
    shield=g.observer('tarcza.elf','Bursztynowa Tarcza');g.wait(lambda:shield.pid(),'Shield from Settings',90)
    g.wait(lambda:shield.window()[2]>300 and shield.window()[3]>200 and g.word(g.symbol('aktywny_pid_gui'))==shield.pid(),'Shield visible and focused',120)
    g.wait(lambda:shield.value('tarcza_odswiezanie_probki','<Q')>0,'Shield actual BWS refresh',120)
    t=g.ticks();g.wait(lambda:g.ticks()-t>=128,'Shield first frame',40)
    g.screenshot('tarcza-ustawienia');save('shield_from_settings',shield.pid())
    x,y,w,h=shield.window();g.click(x+w-16,y+14);g.wait(lambda:not shield.pid(),'Shield closed',60)
    g.launch('tarcza');g.wait(lambda:shield.pid(),'Shield from Start',90)
    g.wait(lambda:shield.window()[2]>300 and shield.window()[3]>200 and g.word(g.symbol('aktywny_pid_gui'))==shield.pid(),'Shield visible from Start',120)
    g.wait(lambda:shield.value('tarcza_odswiezanie_probki','<Q')>0,'Shield BWS refresh from Start',120)
    t=g.ticks();g.wait(lambda:g.ticks()-t>=128,'Shield Start frame',40)
    g.screenshot('tarcza-start');save('shield_from_start',shield.pid())
    assert s.pid();save('settings_still_running',s.pid())
except Exception as exc:
    save('failure',repr(exc))
    try:g.screenshot('failure')
    except Exception:pass
    raise
finally:g.close()
