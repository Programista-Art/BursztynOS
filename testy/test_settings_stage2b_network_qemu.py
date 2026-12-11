#!/usr/bin/env python3
"""Normal ISO: native Husarz HTTP receive/JS acknowledgement while blanked."""
import argparse,json,struct,sys,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'narzedzia'))
from desktop_qemu_lib import Guest

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--build',type=Path,required=True);ap.add_argument('--out',type=Path,required=True);args=ap.parse_args()
    args.out.mkdir(parents=True,exist_ok=False);pages=args.out/'pages';pages.mkdir()
    (pages/'payload.txt').write_text('A'*1024);(pages/'ack.txt').write_text('ACK')
    (pages/'index.html').write_text('''<!doctype html><meta charset="utf-8"><h1>Test sieci podczas wygaszenia</h1><p id="state">Oczekiwanie na timer...</p><script>
setTimeout(function(){fetch('/payload.txt').then(function(r){return r.text();}).then(function(t){if(t.length==1024){document.getElementById('state').textContent='Odebrano 1024 bajty podczas wygaszenia';fetch('/ack.txt');}});},65000);
</script>''')
    layout=json.loads((ROOT/'.bsf-test/settings-stage2-layout.json').read_text());results={}
    g=Guest(args.build/'BursztynOS-etap2b.iso',args.out,build=args.build,pages=pages,timeout=600)
    def save(name,value):
        results[name]=value;(args.out/'results.json').write_text(json.dumps(results,ensure_ascii=False,indent=2)+'\n');print(name,value,flush=True)
    def ptr(o,a):return struct.unpack('<Q',o.user(a,8))[0]
    def field(o,a,n):return ptr(o,a+layout[n])
    def click(o,a):
        x,y,w,h=struct.unpack('<4i',o.user(a+layout['Kontrolka.obszar_ekranu_'],16));wx,wy,_,_=o.window();g.click(wx+x+w//2,wy+y+h//2)
    try:
        g.boot_to_desktop();g.launch('ustawienia');settings=g.observer('ustawienia.elf','Ustawienia')
        g.wait(lambda:settings.pid(),'Settings',120);body=settings.object('SettingsUI::Body')
        x,y,w,h=settings.window();g.click(x+w-38,y+14);g.wait(lambda:settings.window()[2]>w,'maximize Settings',30)
        click(settings,ptr(settings,body+layout['Body.nav']+8));power=settings.object('SettingsUI::PowerPage')
        click(settings,field(settings,power,'PowerPage.dim_choice'));g.key('down');g.key('ret');click(settings,field(settings,power,'PowerPage.save'))
        g.wait(lambda:g.word(g.symbol('grafika_obsluz_bezczynnosc()::prog'))==60,'committed policy',30)
        x,y,w,h=settings.window();g.click(x+w-13,y+14);g.wait(lambda:settings.pid() is None,'Settings terminated',30)
        g.launch('husarz');browser=g.observer('przegladarka.elf','Husarz');g.wait(lambda:browser.pid(),'native Husarz',90)
        g.key('ctrl','l');g.type_text('http://10.0.2.100/index.html');g.key('ret')
        g.wait(lambda:any(p=='/index.html' for _,p in g.requests),'native HTTP page request',90)
        blank=g.symbol('Bezczynnosc::wygaszony');g.wait(lambda:g.word(blank,'b'),'blank with browser alive',150)
        blank_time=time.monotonic();assert not any(p=='/payload.txt' for _,p in g.requests),g.requests
        frame=g.screenshot('blank-before-network');assert all(lo==hi==0 for lo,hi in frame.convert('RGB').getextrema())
        g.wait(lambda:any(p=='/ack.txt' for _,p in g.requests),'native response consumed and JS acknowledgement while blank',90)
        assert g.word(blank,'b') and settings.pid() is None
        assert all(t>blank_time for t,p in g.requests if p in ('/payload.txt','/ack.txt'))
        frame=g.screenshot('still-black-after-network');assert all(lo==hi==0 for lo,hi in frame.convert('RGB').getextrema())
        save('native_http_1024_bytes_received_and_js_acknowledged_while_blank',dict(blank_host_monotonic=blank_time,requests=g.requests,browser_pid=browser.pid()))
        g.key('shift');g.wait(lambda:not g.word(blank,'b'),'wake',20);g.screenshot('browser-result-after-wake')
        save('restored_same_browser',browser.pid())
    except Exception as exc:
        save('failure',repr(exc))
        try:g.screenshot('failure')
        except Exception:pass
        raise
    finally:g.close()

if __name__=='__main__':main()
