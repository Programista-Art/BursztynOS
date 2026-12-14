#!/usr/bin/env python3
"""Focused live Testerzy navigation using real input and read-only inspection."""
import json, struct, sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'narzedzia'))
from desktop_qemu_lib import Guest
build=ROOT/'.stage2b-build/testerzy-2026-12-12'
out=build/'native-testerzy-small'
layout=json.loads((ROOT/'.bsf-test/settings-stage2-layout.json').read_text())
g=Guest(build/'BursztynOS.iso',out,build=build,timeout=500)
try:
    g.boot_to_desktop();g.launch('ustawienia')
    obs=g.observer('ustawienia.elf','Ustawienia')
    g.wait(lambda:obs.pid(),'Settings',90)
    g.wait(lambda:obs.object('SettingsUI::Body'),'Settings body',90)
    body=obs.object('SettingsUI::Body')
    nav=struct.unpack('<Q',obs.user(body+layout['Body.nav']+6*8,8))[0]
    x,y,w,h=struct.unpack('<4i',obs.user(nav+layout['Kontrolka.obszar_ekranu_'],16))
    wx,wy,ww,wh=obs.window();g.click(wx+x+w//2,wy+y+h//2)
    g.wait(lambda:struct.unpack('<I',obs.user(body+layout['Body.active_category'],4))[0]==6,'Testerzy selection',30)
    g.screenshot('testerzy-empty')
    wx,wy,ww,wh=obs.window()
    g.drag(wx+ww-2,wy+wh//2,wx+798,wy+wh//2)
    g.wait(lambda:obs.window()[2]==800,'minimum width',60)
    wx,wy,ww,wh=obs.window()
    g.drag(wx+ww//2,wy+wh-2,wx+ww//2,wy+478)
    g.wait(lambda:obs.window()[3]==480,'minimum height',60)
    g.screenshot('testerzy-small')
    print('PASS: native Testerzy selected, minimum window screenshots saved',flush=True)
finally:
    g.close()
