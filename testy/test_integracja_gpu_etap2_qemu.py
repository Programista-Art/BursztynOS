#!/usr/bin/env python3
"""Native modesets with live notifications, blanking and loss of the broker.

Only physical input and read-only observations. Diagnostic Display Settings has
its normal identity/manifest; diagnostic WM exits itself after desktop startup.
"""
import argparse,json,struct,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'narzedzia'))
from desktop_qemu_lib import Guest
from PIL import Image

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--build',type=Path,required=True);ap.add_argument('--out',type=Path,required=True)
    ap.add_argument('--visible-only',action='store_true')
    ap.add_argument('--blank-only',action='store_true',help='Skip separate theme/toast check; retain all blanked modeset checks')
    ap.add_argument('--blank-single',action='store_true',help='Separate single modeset acceptance; does not replace the full three-step regression')
    ap.add_argument('--trace-gpu',action='store_true')
    a=ap.parse_args()
    trace=[]
    if a.trace_gpu:
        for event in ('virtio_gpu_cmd_res_create_2d','virtio_gpu_cmd_res_unref','virtio_gpu_cmd_res_back_attach','virtio_gpu_cmd_res_back_detach','virtio_gpu_cmd_set_scanout'):
            trace+=['-trace','enable='+event]
    g=Guest(a.build/'BursztynOS-etap2b.iso',a.out,build=a.build,timeout=900,extra_args=trace)
    layout=json.loads((ROOT/'.bsf-test/settings-stage2-layout.json').read_text());results={}
    def save(k,v):
        results[k]=v;(a.out/'results.json').write_text(json.dumps(results,ensure_ascii=False,indent=2)+'\n');print(k,v,flush=True)
    def ptr(o,a):return struct.unpack('<Q',o.user(a,8))[0]
    def field(o,a,n):return ptr(o,a+layout[n])
    def click(o,a):
        x,y,w,h=struct.unpack('<4i',o.user(a+layout['Kontrolka.obszar_ekranu_'],16));wx,wy,_,_=o.window()
        assert w>0 and h>0 and 0<=wx+x+w//2<g.w and 0<=wy+y+h//2<g.h
        g.click(wx+x+w//2,wy+y+h//2)
    def black(name):
        attempts=0
        def published():
            nonlocal attempts
            frame=g.screenshot(name+'-pending-'+str(attempts));attempts+=1
            # Even an earlier scanout must stay black during the transition.
            assert all(high==0 for low,high in frame.convert('RGB').getextrema())
            return frame.size==(g.w,g.h)
        g.wait(published,'black scanout reaches requested dimensions',5,.02)
        frame=g.screenshot(name)
        assert frame.size==(g.w,g.h)
        assert all(high==0 for low,high in frame.convert('RGB').getextrema())
    try:
        g.boot_to_desktop();g.launch('ustawienia')
        s=g.observer('ustawienia.elf','Ustawienia');g.wait(lambda:s.pid(),'Settings',90)
        body=s.object('SettingsUI::Body');click(s,ptr(s,body+layout['Body.nav']+8))
        g.wait(lambda:struct.unpack('<I',s.user(body+layout['Body.active_category'],4))[0]==1,'Power page',30)
        power=s.object('SettingsUI::PowerPage');choice=field(s,power,'PowerPage.dim_choice')
        click(s,choice);g.key('home');g.key('down');g.key('ret');click(s,field(s,power,'PowerPage.save'))
        idle=g.symbol('grafika_obsluz_bezczynnosc()::prog');g.wait(lambda:g.word(idle)==60,'policy 60',30)
        g.launch('ekranu');d=g.observer('ekran.elf','Próba integracji ekranu')
        g.wait(lambda:d.pid(),'diagnostic Display Settings',90)
        visual=g.symbol('(anonymous namespace)::visual_popup');focus=g.symbol('aktywny_pid_gui')
        base=d.address('geometry_results')
        def values():return struct.unpack('<16Q',d.user(base,128))
        wm=g.observer('menedzer_okien.elf','')
        toast_base=None
        def scales(owner):
            nonlocal toast_base
            wm.pid=lambda:owner
            if toast_base is None:toast_base=wm.object('BursztynUI::Powiadomienie')
            assert toast_base
            active=[]
            for slot in range(4):
                obj=toast_base+slot*layout['sizeof_toast']
                if ptr(wm,obj+layout['PowierzchniaPopup.zarzadca_']):
                    active.append(struct.unpack('<I',wm.user(obj+layout['Kontrolka.skala_dpi_'],4))[0])
            return active
        wm_pid=None
        click(d,ptr(d,d.address('geometry_now')))
        for i in range(1,4):
            g.wait(lambda:values()[1]>=i or values()[2],'native geometry step',30,.02)
            v=values();assert v[2]==0 and v[1]==i,v
            width,height,scale=v[5:8];g.w,g.h=width,height
            # The live toast must be republished after the compositor replaced
            # its surface, even if no further input/notifications are generated.
            def toast_ready():
                raw=d.physical(visual,40)
                x,y,w,h=struct.unpack_from('<4i',raw,12)
                expected=round(300*scale/100)
                if not (raw[0] and expected<=w<=expected+8 and 0<=x<x+w<=width and 0<=y<y+h<=height):return False
                owner=struct.unpack_from('<i',raw,4)[0]
                active=scales(owner)
                if not active or any(p!=scale for p in active):return False
                buffer=struct.unpack_from('<Q',raw,32)[0]
                # Registration allocates a transparent surface before native
                # painting. Metadata alone must not count as a visible toast.
                return buffer and d.user(buffer+4*(20*w+w//2),4)!=b'\0'*4
            # Display IPC completes before the asynchronous WM event. Require
            # its new surface, rather than accidentally inspecting the old one.
            g.wait(toast_ready,'active toast restored within current geometry',5,.02)
            raw=d.physical(visual,32);owner=struct.unpack_from('<i',raw,4)[0]
            x,y,w,h=struct.unpack_from('<4i',raw,12)
            assert 0<=x<x+w<=width and 0<=y<y+h<=height,(x,y,w,h,width,height)
            assert g.word(focus)==d.pid()
            wm_pid=owner
            t=g.ticks();g.wait(lambda:g.ticks()-t>=16,'painted notification presented',10,.02)
            g.screenshot('live-toast-step-'+str(i));save('live_toast_step_'+str(i),dict(width=width,height=height,scale=scale,active_toast_scales=scales(owner),popup=[x,y,w,h],focus=g.word(focus),generation=v[8]))
        assert values()[3]==1
        if a.visible_only:
            save('visible_modeset_dpi_matrix',True)
            return
        if not a.blank_only:
            # Apply a different native theme while a ten-second toast is still
            # alive. Settings also posts its own confirmation through the broker.
            x,y,w,h=s.window();g.click(x+w-100,y+14)
            click(s,ptr(s,body+layout['Body.nav']+8*2))
            themes=s.object('SettingsUI::ThemesPage')
            selected=struct.unpack('<i',s.user(themes+layout['ThemesPage.selected'],4))[0]
            count=struct.unpack('<I',s.user(themes+layout['ThemesPage.count'],4))[0]
            assert count>=2 and g.word(visual,'b')
            current=g.symbol('g_aktywny_motyw')+layout['BursztynMotyw.id']
            before=s.physical(current,32)
            click(s,field(s,themes,'ThemesPage.list'));g.key('home')
            if selected==0:g.key('down')
            click(s,field(s,themes,'ThemesPage.apply'))
            g.wait(lambda:s.physical(current,32)!=before,'native theme apply with active toast',20)
            assert g.word(visual,'b') and g.word(focus)==s.pid()
            g.screenshot('live-toast-theme-change');save('active_toast_theme_change_preserves_focus',True)
            g.wait(lambda:not g.word(visual,'b'),'automatic dismissal after modesets',30)
            save('live_notification_modeset_dpi_and_focus',True)
        else:
            save("theme_with_active_toast", "NOT RUN in blank-only scenario")
        # Wygaszanie musi działać także po zamknięciu Ustawień.
        sx,sy,sw,sh=s.window();g.click(sx+sw-16,sy+14)
        g.wait(lambda:not s.pid(),'Settings closed before blanking',60)
        save('settings_closed_before_blank',True)
        g.launch('ekranu')
        click(d,ptr(d,d.address('geometry_single' if a.blank_single else 'geometry_delayed')))
        blank=g.symbol('Bezczynnosc::wygaszony')
        g.wait(lambda:bool(g.word(blank,'b')),'real inactivity timeout',150,.1)
        black('blank-before-modeset')
        for i in range(1,2 if a.blank_single else 4):
            g.wait(lambda:values()[1]>=i or values()[2],'scheduled modeset while blank',30,.02)
            v=values();assert v[1]==i and v[2]==0,v
            g.w,g.h=v[5:7];assert g.word(blank,'b') and g.word(focus)==d.pid()
            black('blank-step-'+str(i));save('blank_step_'+str(i),dict(width=g.w,height=g.h,scale=v[7],generation=v[8]))
        assert values()[3]==1
        save('blanked_modesets_and_notification_no_desktop_disclosure',dict(steps=1 if a.blank_single else 3))
        g.key('spc');g.wait(lambda:not g.word(blank,'b'),'wake after geometry changes',30)
        assert g.word(g.symbol('Bezczynnosc::liczba_klawiszy_fizycznych'))==0
        g.screenshot('restored-after-modesets');save('wake_restored_same_process',d.pid())
        factor=values()[7]/100
        x,y,w,h=d.window();g.click(x+w-round(16*factor),y+round(14*factor))
        g.wait(lambda:d.pid() is None,'display closed',30)
        g.launch('tarcza');shield=g.observer('tarcza.elf','Bursztynowa Tarcza')
        g.wait(lambda:shield.pid(),'Shield after wake',90)
        g.wait(lambda:shield.value('tarcza_odswiezanie_probki','<Q')>0,'Shield BWS after wake',90)
        g.screenshot('shield-after-wake');save('shield_bws_after_wake',shield.pid())
        sx,sy,sw,sh=shield.window();g.click(sx+sw-16,sy+14)
        g.wait(lambda:not shield.pid(),'Shield closed after wake',60)
        g.launch('ustawienia');g.wait(lambda:s.pid(),'Settings reopened before broker exit',90)
        g.wait(lambda:s.object('SettingsUI::Body'),'Settings body reopened',60)
        body=s.object('SettingsUI::Body');power=s.object('SettingsUI::PowerPage')
        # Wait for the diagnostic WM's own finite self-exit, without injecting
        # any guest state or external process termination capability.
        g.wait(lambda:g.word(g.symbol('tablica_warstw')+wm_pid*40+24,'g')==0,'WM releases its compositor surface',300,.2)
        if g.word(blank,'b'):
            g.key('spc');g.wait(lambda:not g.word(blank,'b'),'wake after broker termination',30)
        # Settings survived the loss of WM. Save still succeeds but IPC cannot
        # display a toast; the existing transient native dialog must explain it.
        assert s.pid();x,y,w,h=s.window();g.click(x+100,y+14)
        click(s,ptr(s,body+layout['Body.nav']+8))
        g.wait(lambda:struct.unpack('<I',s.user(body+layout['Body.active_category'],4))[0]==1,'Power page before broker-unavailable reset',30)
        click(s,field(s,power,'PowerPage.reset'))
        popup=g.symbol('(anonymous namespace)::application_popup')
        g.wait(lambda:g.word(idle)==0 and bool(g.word(popup,'b')),'successful reset with unavailable broker feedback',30)
        assert not g.word(visual,'b')
        g.screenshot('broker-unavailable-successful-reset')
        g.key('ret');g.wait(lambda:not g.word(popup,'b'),'fallback dismissed',30)
        click(s,ptr(s,body+layout['Body.nav']+8*5))
        g.wait(lambda:struct.unpack('<I',s.user(body+layout['Body.active_category'],4))[0]==5,'responsive without broker',30)
        save('unavailable_broker_native_fallback_and_runtime_success',True)
        save('no_native_faults',True)
    except Exception as e:
        save('failure',repr(e))
        try:
            owner=g.word(g.symbol('(anonymous namespace)::visual_popup')+4)
            wm=g.observer('menedzer_okien.elf','');wm.pid=lambda:owner
            save('wm_debug',dict(pid=owner,width=wm.value('(anonymous namespace)::screen_w'),height=wm.value('(anonymous namespace)::screen_h'),scale=wm.value('ui_skala_procent'),layer=wm.physical(g.symbol('tablica_warstw')+owner*40,40).hex()))
        except Exception as debug:save('wm_debug_error',repr(debug))
        try:g.screenshot('failure')
        except Exception:pass
        raise
    finally:g.close()
if __name__=='__main__':main()
