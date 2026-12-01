#!/usr/bin/env python3
"""Diagnostyczny test GUI na ISO podanym jawnie; bez dysków użytkownika.
Nie zastępuje bramki wydania ISO ani testów egzekwowania praw.
"""
import sys
import time
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'narzedzia'))
from desktop_qemu_lib import Guest
iso=Path(sys.argv[1]).resolve()
out=Path(sys.argv[2] if len(sys.argv)>2 else ROOT/'.tarcza-test/gui').resolve()
g=Guest(iso,out,timeout=240)
try:
    g.boot_to_desktop()
    print('PASS: pulpit',g.desktop_seconds,flush=True)
    g.screenshot('01-pulpit')
    g.launch('tarcza')
    observer=g.observer('tarcza.elf','Bursztynowa Tarcza')
    g.wait(lambda: bool(observer.pid()),'okno Tarczy',60)
    time.sleep(2)
    g.screenshot('02-tarcza')
    print('PASS: start Tarczy z menu Start; PID',observer.pid(),flush=True)
    g.wait(lambda: observer.value('tarcza_odswiezanie_probki','<Q')>0,'pomiar odswiezenia',30)
    print('POMIAR: odswiezenie BWS i model, ns',observer.value('tarcza_odswiezanie_ns','<Q'),'probki',observer.value('tarcza_odswiezanie_probki','<Q'),flush=True)
    x,y,w,h=observer.window()
    g.click(x+150,y+100);g.screenshot('03-aplikacje')
    g.click(x+200,y+162)
    g.click(x+270,y+100);g.screenshot('04-uprawnienia')
    g.click(x+640,y+100);g.screenshot('05-szczegoly')
    g.click(x+450,y+100);g.screenshot('06-zdarzenia')
    # Najpierw zamkniecie bez zmiany geometrii; rozmiar wymaga osobnego przebiegu.
    print('INFO: geometria Tarczy',observer.window(),flush=True)
    g.click(135,g.h-20)
    g.click(x+w-16,y+14)
    print('INFO: po zamknieciu',observer.pid(),flush=True)
    g.launch('ustawienia')
    settings=g.observer('ustawienia.elf','Ustawienia')
    g.wait(lambda: bool(settings.pid()),'okno Ustawien',60)
    time.sleep(2)
    g.screenshot('08-ustawienia')
    print('INFO: okno Ustawien',settings.window(),flush=True)
    sx,sy,sw,sh=settings.window()
    g.click(sx+80,sy+410)
    g.screenshot('08b-bezpieczenstwo')
    g.click(sx+450,sy+175)
    g.wait(lambda: bool(observer.pid()),'Tarcza uruchomiona przez Ustawienia',60)
    time.sleep(2)
    g.screenshot('09-tarcza-z-ustawien')
    print('PASS: start Tarczy z Ustawien',flush=True)
    x,y,w,h=observer.window()
    g.drag(x+w-5,y+h//2,x+w-150,y+h//2)
    time.sleep(1)
    g.screenshot('10-zmiana-rozmiaru')
    changed=observer.window()
    print('PASS: zmiana rozmiaru' if changed[2]!=w else 'FAIL: zmiana rozmiaru niepotwierdzona',changed,flush=True)
    resize_ok=changed[2]!=w
    x,y,w,h=changed
    g.click(x+50,y+50)
    g.click(x+w-16,y+14)
    g.wait(lambda: not observer.pid(),'zamkniecie po starcie z Ustawien',30)
    g.click(sx+450,sy+175)
    g.wait(lambda: bool(observer.pid()),'ponowne otwarcie',60)
    time.sleep(2)
    g.screenshot('11-ponowne-otwarcie')
    print('PASS: ponowne otwarcie po zamknieciu',flush=True)
    assert resize_ok, 'Nie potwierdzono zmiany rozmiaru Tarczy'
    if '--etap4' in sys.argv:
        for query,elf,title in [('eksplorator','eksplorator.elf','Eksplorator Plików'),('notatnik','notatnik.elf','Notatnik'),('zada','menedzer_zadan.elf','Menedżer zadań')]:
            g.launch(query);app=g.observer(elf,title);g.wait(lambda:bool(app.pid()),'start '+title,60)
            time.sleep(1);g.screenshot('normal-'+query.replace(' ','-'));ax,ay,aw,ah=app.window();g.click(ax+aw-16,ay+14)
            g.wait(lambda:not app.pid(),'zamknięcie '+title,30);print('PASS: zwykły '+title+' — start i zamknięcie',flush=True)
        assert all(s not in g.serial_path.read_text(errors='replace') for s in g.faults)



finally:
    g.close()
