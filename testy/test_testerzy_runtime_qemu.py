#!/usr/bin/env python3
"""Live Settings checks using only native input and normal shell file operations."""
import json, struct, sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'narzedzia'))
from desktop_qemu_lib import Guest

build=ROOT/'.stage2b-build/testerzy-diagnostic'
out=ROOT/'.stage2b-build/testerzy-runtime-final'
layout=json.loads((ROOT/'.bsf-test/settings-stage2-layout.json').read_text())
g=Guest(build/'diagnostic.iso',out,build=build,timeout=1400)
results={}
def save(k,v):
    results[k]=v; (out/'results.json').write_text(json.dumps(results,ensure_ascii=False,indent=2)+'\n');print(k,v,flush=True)
def ptr(o,a):return struct.unpack('<Q',o.user(a,8))[0]
def rect(o,obj):
    x,y,w,h=struct.unpack('<4i',o.user(obj+layout['Kontrolka.obszar_ekranu_'],16)); wx,wy,_,_=o.window();return wx+x,wy+y,w,h
def click(o,obj):
    x,y,w,h=rect(o,obj);g.click(x+w//2,y+h//2)
try:
    g.boot_to_desktop();g.launch('ustawienia');obs=g.observer('ustawienia.elf','Ustawienia')
    g.wait(lambda:obs.pid(),'Settings',120);body=obs.object('SettingsUI::Body')
    # Pointer fields follow seven nav controls: themes, themes viewport, fonts,
    # support, system, power, developers, testers.
    developers=ptr(obs,body+layout['Body.nav']+7*8+6*8)
    testers=ptr(obs,body+layout['Body.nav']+7*8+7*8)
    def nav(i):
        click(obs,ptr(obs,body+layout['Body.nav']+8*i))
        g.wait(lambda:struct.unpack('<I',obs.user(body+layout['Body.active_category'],4))[0]==i,'category',30)
    def snapshot(page):
        d=ptr(obs,page+layout['DevelopersPage.data'])
        n=struct.unpack('<Q',obs.user(d+layout['SupportData::Category.count'],8))[0]
        return {'loaded':bool(obs.user(d+layout['SupportData::Category.loaded'],1)[0]),'names':[obs.user(d+161*i,161).split(b'\0')[0].decode('utf8') for i in range(n)]}
    def reload():click(obs,ptr(obs,testers+layout['DevelopersPage.reload']))
    nav(6);initial=snapshot(testers); dev=snapshot(developers)
    assert initial['names']==['Zażółć Przykładowa-Osoba','Jan Maria Testowy'],initial
    save('synthetic_initial',initial);g.screenshot('populated')
    g.launch('terminal');shell=g.observer('shell.elf','Powłoka Bursztynowa');g.wait(lambda:shell.pid(),'Shell',90)
    def shell_text():
        address=ptr(shell,shell.address('(anonymous namespace)::g_linie'))
        count=struct.unpack('<i',shell.user(shell.address('(anonymous namespace)::g_liczba_linii'),4))[0]
        first=struct.unpack('<i',shell.user(shell.address('(anonymous namespace)::g_pierwsza_linia'),4))[0]
        return '\n'.join(shell.user(address+((first+i)%512)*4268,4096).split(b'\0',1)[0].decode('utf8','replace') for i in range(max(0,count-40),count))
    def command(cmd):
        x,y,w,h=shell.window();g.click(x+60,y+14);g.type_text(cmd);g.key('ret')
        return shell_text()
    text=command('pliki /obrazy');g.wait(lambda:'logo.png' in shell_text(),'directory listing complete',30);text=shell_text();save('live_obrazy_directory',text);g.screenshot('live-obrazy')
    assert 'Zawartość /obrazy:' in text and 'test.bmp' not in text and 'test1.bmp' not in text,text
    text=command('zapisz /dane/testerzy/testerzy.txt Alicja-Testowa')
    save('shell_write',text[-1200:]);assert 'Zapisano.' in text,text
    x,y,w,h=obs.window();g.click(x+80,y+14);nav(6)
    assert snapshot(testers)==initial
    reload();g.wait(lambda:snapshot(testers)['names']==['Alicja-Testowa'],'updated file',30)
    save('refreshed',snapshot(testers));g.screenshot('refreshed')
    assert snapshot(developers)==dev;nav(5);assert snapshot(developers)==dev;nav(6)
    def free_frames(label):
        g.q.call('stop')
        try:
            path=(out/(label+'-map.bin')).resolve()
            g.hmp(f'pmemsave 0x{g.symbol("(anonymous namespace)::mapa_bitowa"):x} 131072 "{path}"')
            return sum(b.bit_count() for b in path.read_bytes())
        finally:g.q.call('cont')
    before=free_frames('before-refresh')
    for _ in range(20):reload();assert snapshot(testers)['names']==['Alicja-Testowa']
    after=free_frames('after-refresh')
    save('refresh_20_no_duplicates',{'state':snapshot(testers),'free_frames_before':before,'free_frames_after':after,'used_delta_bytes':(before-after)*4096});assert snapshot(developers)==dev
    nav(2);themes=obs.object('SettingsUI::ThemesPage')
    selected=struct.unpack('<i',obs.user(themes+layout['ThemesPage.selected'],4))[0]
    count=struct.unpack('<I',obs.user(themes+layout['ThemesPage.count'],4))[0]
    assert count>=2
    active=g.symbol('g_aktywny_motyw')+layout['BursztynMotyw.id'];before_theme=obs.physical(active,32)
    click(obs,ptr(obs,themes+layout['ThemesPage.list']));g.key('home')
    if selected==0:g.key('down')
    click(obs,ptr(obs,themes+layout['ThemesPage.apply']))
    g.wait(lambda:obs.physical(active,32)!=before_theme,'theme change',30)
    nav(6);assert snapshot(testers)=={'loaded':True,'names':['Alicja-Testowa']};g.screenshot('testerzy-theme');save('theme_change_preserves_tester_data',True)
except Exception as exc:
    save('failure',repr(exc))
    try:g.screenshot('failure')
    except Exception:pass
    raise
finally:g.close()
