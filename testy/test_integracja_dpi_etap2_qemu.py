#!/usr/bin/env python3
"""Change DPI using native Display Settings, then exercise all Settings pages."""
import argparse,json,struct,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'narzedzia'))
from desktop_qemu_lib import Guest

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--out',type=Path,required=True);ap.add_argument('--scales',type=int,nargs='+',default=[100,125,150,175,200]);ap.add_argument('--build',type=Path,default=ROOT/'.stage2b-build/integracja-etap2-dpi');args=ap.parse_args()
    build=args.build
    g=Guest(build/'diagnostic.iso',args.out,build=build,timeout=1200)
    layout=json.loads((ROOT/'.bsf-test/settings-stage2-layout.json').read_text());results={}
    def save(name,value):
        results[name]=value;(args.out/'results.json').write_text(json.dumps(results,ensure_ascii=False,indent=2)+'\n');print(name,value,flush=True)
    def ptr(o,a):return struct.unpack('<Q',o.user(a,8))[0]
    def field(o,a,name):return ptr(o,a+layout[name])
    def rect(o,a):
        x,y,w,h=struct.unpack('<4i',o.user(a+layout['Kontrolka.obszar_ekranu_'],16));wx,wy,_,_=o.window();return x+wx,y+wy,w,h
    def click(o,a):
        for _ in range(12):
            x,y,w,h=rect(o,a);wx,wy,ww,wh=o.window()
            top=wy+round(28*g.word(g.symbol('(anonymous namespace)::skala'))/100)
            margin=round(14*g.word(g.symbol('(anonymous namespace)::skala'))/100) if o is settings else 0
            if top<=y and y+h<=wy+wh-margin:break
            factor=g.word(g.symbol('(anonymous namespace)::skala'))/100
            arrow_y=wy+wh-round(21*factor) if y+h>wy+wh-margin else wy+round(35*factor)
            g.click(wx+ww-round(7*factor),arrow_y)
        x,y,w,h=rect(o,a);wx,wy,ww,wh=o.window()
        assert top<=y and y+h<=wy+wh-margin,('control outside viewport after native scrolling',x,y,w,h,wx,wy,ww,wh)
        assert w>0 and h>0 and 0<=x<g.w and 0<=y<g.h,(x,y,w,h)
        g.click(x+w//2,y+h//2)
    try:
        g.boot_to_desktop();g.launch('ustawienia')
        settings=g.observer('ustawienia.elf','Ustawienia');g.wait(lambda:settings.pid(),'Settings',120)
        body=settings.object('SettingsUI::Body')
        g.launch('ekranu');display=g.observer('ekran.elf','Ustawienia ekranu')
        g.wait(lambda:display.pid(),'Display Settings',120)
        x,y,w,h=display.window();g.click(x+w-38,y+14)
        g.wait(lambda:display.window()[2]>=g.w-10,'maximize Display Settings',30)
        # Display Settings owns its window on the Ring 3 stack, not the GUI heap.
        metadata=display.physical(display.layouts+display.pid()*display.layout['layout_size'],display.layout['layout_size'])
        low,high=struct.unpack_from('<QQ',metadata,16)
        start=max(low,high-16384);raw=display.user(start,high-start)
        table=display.address('vtable for BursztynUI::OknoEkranu')+16
        candidates=[start+i for i in range(0,len(raw)-8,8) if struct.unpack_from('<Q',raw,i)[0]==table]
        assert len(candidates)==1,candidates
        window=candidates[0];scale=g.symbol('(anonymous namespace)::skala')
        display_scale=display.address('ui_skala_procent');settings_scale=settings.address('ui_skala_procent')
        for target in args.scales:
            if g.word(scale)!=target:
                # Bring the existing display window forward through its titlebar.
                x,y,w,h=display.window();g.click(x+100,y+12)
                choice=field(display,window,'OknoEkranu.skale_');click(display,choice)
                g.key('home')
                for _ in range((target-100)//25):g.key('down')
                g.key('ret')
                g.wait(lambda:struct.unpack('<i',display.user(window+layout['OknoEkranu.pending_skala_'],4))[0]==(target-100)//25,'DPI selection',10)
                click(display,field(display,window,'OknoEkranu.zastosuj_btn_'))
                g.wait(lambda:g.word(scale)==target,'DPI applied',30,.1)
                g.wait(lambda:struct.unpack('<I',display.user(display_scale,4))[0]==target and struct.unpack('<I',settings.user(settings_scale,4))[0]==target,'both native apps received DPI event',30)
                t=g.ticks();g.wait(lambda:g.ticks()-t>=64,'DPI layout settled',30)
                keep=field(display,window,'OknoEkranu.zachowaj_btn_')
                panel=field(display,window,'OknoEkranu.panel_potwierdzenia_')
                if display.user(panel+layout['Kontrolka.czy_widoczna_'],1)==b'\1':click(display,keep)
            # Minimize Display Settings; maximize Settings using its native chrome.
            x,y,w,h=display.window();factor=target/100
            g.click(x+w-round(64*factor),y+round(14*factor))
            g.wait(lambda:g.word(g.symbol('(anonymous namespace)::stan_okna')+4*display.pid())==layout['window_minimized'],'Display Settings minimized',30)
            x,y,w,h=settings.window();g.click(x+min(100,w//2),y+round(14*factor))
            g.wait(lambda:g.word(g.symbol('aktywny_pid_gui'))==settings.pid(),'Settings foreground',30)
            state=g.word(g.symbol('(anonymous namespace)::stan_okna')+4*settings.pid())
            if state!=layout['window_maximized']:
                g.click(x+w-round(38*factor),y+round(14*factor))
                g.wait(lambda:g.word(g.symbol('(anonymous namespace)::stan_okna')+4*settings.pid())==layout['window_maximized'],'maximize Settings at DPI',30)
            for i,name in enumerate(('system','energia','motywy','czcionki','wsparcie','programisci','testerzy')):
                control=ptr(settings,body+layout['Body.nav']+8*i);click(settings,control)
                g.wait(lambda:struct.unpack('<I',settings.user(body+layout['Body.active_category'],4))[0]==i,'selected category',20)
                g.screenshot(str(target)+'-'+name)
            save('all_categories_'+str(target),dict(scale=g.word(scale),window=settings.window(),pid=settings.pid()))
            # Dostep do Tarczy poprzez rzeczywisty przycisk strony System.
            click(settings,ptr(settings,body+layout['Body.nav']))
            g.wait(lambda:struct.unpack('<I',settings.user(body+layout['Body.active_category'],4))[0]==0,'System',30)
            system=settings.object('SettingsUI::SystemPage')
            click(settings,field(settings,system,'SystemPage.tarcza'))
            shield=g.observer('tarcza.elf','Bursztynowa Tarcza')
            g.wait(lambda:shield.pid(),'Shield launch at '+str(target),90)
            g.wait(lambda:shield.value('tarcza_odswiezanie_probki','<Q')>0,'Shield BWS',90)
            g.screenshot(str(target)+'-shield-settings');save('shield_settings_'+str(target),shield.pid())
            sx,sy,sw,sh=shield.window();g.click(sx+sw-round(16*target/100),sy+round(14*target/100))
            g.wait(lambda:not shield.pid(),'Shield close',60)
            # Start menu uses the production singleton and image identity path.
            g.launch('tarcza');g.wait(lambda:shield.pid(),'Shield Start '+str(target),90)
            g.wait(lambda:shield.value('tarcza_odswiezanie_probki','<Q')>0,'Shield Start BWS',90)
            save('shield_start_'+str(target),shield.pid())
            sx,sy,sw,sh=shield.window();g.click(sx+sw-round(16*target/100),sy+round(14*target/100))
            g.wait(lambda:not shield.pid(),'Shield Start close',60)
            wx,wy,ww,wh=settings.window();g.click(wx+min(100,ww//2),wy+round(14*target/100))
            g.wait(lambda:g.word(g.symbol('aktywny_pid_gui'))==settings.pid(),'Settings focus',30)
            if target>=175:
                nav=ptr(settings,body+layout['Body.nav']+8*6);before_x=rect(settings,nav)[0]
                wx,wy,ww,wh=settings.window();bar_y=wy+wh-round(7*factor)
                g.click(wx+ww-round(50*factor),bar_y)
                g.wait(lambda:rect(settings,nav)[0]<before_x,'native horizontal scroll right',20)
                g.screenshot(str(target)+'-horizontal-scroll-right')
                g.key('home')
                g.wait(lambda:rect(settings,nav)[0]==before_x,'native horizontal scroll left',20)
                save('native_horizontal_scroll_'+str(target),True)
            pid=settings.pid();x,y,w,h=settings.window();state_address=g.symbol('(anonymous namespace)::stan_okna')+4*pid
            g.click(x+w-round(64*factor),y+round(14*factor))
            g.wait(lambda:g.word(state_address)==layout['window_minimized'],'Settings minimized',30)
            g.launch('ustawienia')
            g.wait(lambda:g.word(state_address)!=layout['window_minimized'] and g.word(g.symbol('aktywny_pid_gui'))==pid,'same Settings restored and focused',60)
            assert settings.pid()==pid
            save('minimize_restore_'+str(target),pid)
            # Restore display through Start; singleton behavior keeps the same process.
            if target!=args.scales[-1]:g.launch('ekranu')
        save('no_native_faults',True)
    except Exception as exc:
        save('failure',repr(exc))
        try:g.screenshot('failure')
        except Exception:pass
        raise
    finally:g.close()

if __name__=='__main__':main()
