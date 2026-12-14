#!/usr/bin/env python3
"""Native Settings acceptance, real input and read-only observations, no guest patches."""
import argparse
import json
import struct
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'narzedzia'))
from desktop_qemu_lib import Guest


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--iso', type=Path, default=ROOT / 'BursztynOS.iso')
    ap.add_argument('--out', type=Path, required=True)
    ap.add_argument('--build',type=Path,default=ROOT)
    ap.add_argument('--bios', action='store_true')
    ap.add_argument('--installed-disk', type=Path)
    ap.add_argument('--disk-backend',choices=('virtio','ahci'),default='virtio')
    ap.add_argument('--persistence-phase', choices=('save','verify'))
    ap.add_argument('--layout-only', action='store_true')
    ap.add_argument('--expect-save-failure',action='store_true')
    ap.add_argument('--broker-feedback-test',action='store_true')
    ap.add_argument('--wake-gesture-test',action='store_true')
    ap.add_argument('--no-wm',action='store_true')
    ap.add_argument('--refresh-cycles',type=int,default=20)
    ap.add_argument('--theme-test',action='store_true')
    ap.add_argument('--minimum-size',action='store_true')
    args = ap.parse_args()
    layout = json.loads((ROOT / '.bsf-test/settings-stage2-layout.json').read_text())
    g = Guest(args.iso, args.out, build=args.build, bios=args.bios, timeout=1800, installed_disk=args.installed_disk, installed_backend=args.disk_backend)
    results = {}

    def passed(name, value=True):
        results[name] = value
        (args.out / 'results.json').write_text(json.dumps(results, ensure_ascii=False, indent=2))
        print('PASS:', name, value, flush=True)

    def memory(name):
        g.q.call('stop')
        try:
            counts=[]
            for symbol in ('mapa_dostepnosci','mapa_bitowa'):
                path=(args.out/(name+'-'+symbol+'.bin')).resolve()
                g.hmp(f'pmemsave 0x{g.symbol("(anonymous namespace)::"+symbol):x} 131072 "{path}"')
                counts.append(sum(b.bit_count() for b in path.read_bytes()))
            passed('guest_memory_'+name,dict(available_frames=counts[0],free_frames=counts[1],used_bytes=(counts[0]-counts[1])*4096,guest_ram_capacity_bytes=g.q.call('query-memory-size-summary')['return']['base-memory'],guest_used_or_reserved_bytes=g.q.call('query-memory-size-summary')['return']['base-memory']-counts[1]*4096))
        finally:
            g.q.call('cont')

    try:
        # With no WM the normal desktop-ready handshake never starts Diagnostics.
        # Wait for physical input first, then require the actual Settings window.
        g.boot_to_desktop('[USB-HID] First Interrupt IN transfer queued.' if args.no_wm else '[DIAG APP] First frame submitted')
        memory('desktop')
        passed('native_boot_seconds', g.desktop_seconds)
        if not args.no_wm:g.launch('ustawienia')
        obs = g.observer('ustawienia.elf', 'Ustawienia')
        g.wait(lambda: obs.pid() is not None, 'Settings window', 180)
        g.wait(lambda: obs.object('SettingsUI::Body'), 'Settings body', 180)
        body = obs.object('SettingsUI::Body')
        memory('settings')

        def pointer(a):
            return struct.unpack('<Q', obs.user(a, 8))[0]

        def field(obj, name):
            return pointer(obj + layout[name])

        def rect(obj):
            x,y,w,h = struct.unpack('<4i', obs.user(obj + layout['Kontrolka.obszar_ekranu_'], 16))
            wx,wy,_,_ = obs.window()
            return x+wx,y+wy,w,h

        def click_control(obj):
            x, y, w, h = rect(obj)
            assert w > 0 and h > 0 and 0 <= y < g.h, (x, y, w, h)
            g.click(x + w // 2, y + h // 2)

        def nav(index):
            target = pointer(body + layout['Body.nav'] + 8 * index)
            g.wait(lambda: rect(target)[2] > 10 and obs.window()[0] <= rect(target)[0] < obs.window()[0]+40, 'navigation laid out', 60)
            click_control(target)
            g.wait(lambda: struct.unpack('<I', obs.user(body + layout['Body.active_category'],4))[0] == index,
                   'native selected category '+str(index), 60)

        def resize_categories():
            target_width,target_height=(800,480) if args.minimum_size else (850,500)
            x,y,w,h = obs.window()
            g.click(x+w-38,y+14)
            g.wait(lambda: obs.window()[2] < w, 'restore Settings size', 90)
            x,y,w,h = obs.window()
            # Use straight edges; rounded transparent corners belong to the desktop.
            g.drag(x+w-2,y+h//2,x+target_width-2,y+h//2)
            g.wait(lambda: obs.window()[2] == target_width, 'native width resize committed', 90)
            x,y,w,h = obs.window()
            g.drag(x+w//2,y+h-2,x+w//2,y+target_height-2)
            g.wait(lambda: obs.window()[3] == target_height, 'native height resize committed', 90)
            for i,name in enumerate(('system','energia','motywy','czcionki','wsparcie','programisci','testerzy')):
                nav(i)
                g.screenshot('resized-'+name)
            passed('all_categories_native_resize', list(obs.window()))

        # Maximize through the native titlebar, ensuring save controls fit.
        if not args.no_wm:
            x, y, w, h = obs.window()
            g.click(x + w - 38, y + 14)
            g.wait(lambda: obs.window()[2] > w, 'maximize Settings', 90)
        categories = [(5, 'programisci')] if args.persistence_phase else list(enumerate(('system', 'energia', 'motywy', 'czcionki', 'wsparcie', 'programisci', 'testerzy')))
        for i, name in categories:
            nav(i)
            g.screenshot(name)
        developers = obs.object('SettingsUI::DevelopersPage')
        data = field(developers, 'DevelopersPage.data')
        assert obs.user(data + layout['SupportData::Category.loaded'], 1) == b'\x01'
        developer_count=struct.unpack('<I', obs.user(data + layout['SupportData::Category.count'], 4))[0]
        click_control(field(developers, 'DevelopersPage.reload'))
        assert obs.user(data + layout['SupportData::Category.loaded'], 1) == b'\x01'
        assert struct.unpack('<I', obs.user(data + layout['SupportData::Category.count'], 4))[0] == developer_count
        passed('developers_deployed_and_refresh', developer_count)
        memory('developers')
        for _ in range(args.refresh_cycles): click_control(field(developers, 'DevelopersPage.reload'))
        assert struct.unpack('<I',obs.user(data+layout['SupportData::Category.count'],4))[0]==developer_count
        memory('developers_'+str(args.refresh_cycles)+'_refresh')

        nav(1)
        power = obs.object('SettingsUI::PowerPage')
        sleep = field(power, 'PowerPage.sleep_choice')
        assert obs.user(sleep + layout['Kontrolka.czy_wlaczona_'], 1) == b'\x00'
        passed('unsafe_sleep_disabled')
        if args.layout_only:
            resize_categories()
            passed('guest_no_kernel_or_user_faults')
            return
        choice = field(power, 'PowerPage.dim_choice')
        if args.persistence_phase == 'verify':
            idle = g.symbol('grafika_obsluz_bezczynnosc()::prog')
            assert g.word(idle) == 60
            passed('installed_policy_restored_after_cold_boot')
            g.screenshot('installed-persistence')
            return
        click_control(choice)
        g.key('down')
        g.key('ret')
        before_applied=g.log().count('[IDLE] configuration applied')
        click_control(field(power, 'PowerPage.save'))
        idle = g.symbol('grafika_obsluz_bezczynnosc()::prog')
        if args.expect_save_failure:
            g.wait(lambda:'[SETTINGS-DIAG] write rejected before mutation' in g.log(),'controlled native failure',30)
            visual=g.symbol('(anonymous namespace)::visual_popup')
            g.wait(lambda:bool(g.word(visual,'b')),'error toast',20,.1)
            wm=g.observer('menedzer_okien.elf','')
            owner=g.word(visual+4)
            wm.pid=lambda:owner
            # Broker owns the native toast; read its actual displayed Polish text.
            toast=wm.object('BursztynUI::Powiadomienie')
            text=wm.user(toast+layout['Powiadomienie.wiadomosc_'],256).split(b'\0',1)[0].decode('utf-8')
            assert 'Nie udało' in text and 'Zapisano' not in text,text
            assert g.word(idle)==0
            assert g.log().count('[IDLE] configuration applied')==before_applied
            g.screenshot('controlled-save-error-toast')
            passed('native_save_failure_polish_toast_no_success_no_runtime_application',text)
            nav(5);nav(1);passed('responsive_after_failed_save')
            memory('after_failed_save')
            return
        g.wait(lambda: g.word(idle) == 60, 'system applies 60 second policy', 30)
        passed('immediate_system_configuration')
        if args.no_wm:
            app_popup=g.symbol('(anonymous namespace)::application_popup')
            g.wait(lambda:bool(g.word(app_popup,'b')),'successful write reported by native dialog without broker',20)
            assert g.word(idle)==60 and '[TOAST] desktop notification' not in g.log()
            g.screenshot('successful-save-with-broker-unavailable')
            passed('native_success_feedback_without_window_manager_policy_applied')
            g.key('ret');g.wait(lambda:not g.word(app_popup,'b'),'dismiss native feedback',20)
            nav(5);nav(1);passed('responsive_after_successful_save_without_broker')
            return
        visual = g.symbol('(anonymous namespace)::visual_popup')
        g.wait(lambda: bool(g.word(visual, 'b')), 'desktop toast', 20, .1)
        passed('toast_kernel_buffer_bytes', g.word(visual+40, 'g')*4)
        memory('one_notification')
        # Open another popup while the toast is visible; both must coexist.
        click_control(choice)
        app_popup = g.symbol('(anonymous namespace)::application_popup')
        assert g.word(app_popup, 'b') and g.word(visual, 'b')
        g.screenshot('toast-and-dropdown')
        g.key('esc')
        passed('native_toast_and_dropdown_coexist')
        if args.broker_feedback_test:
            for _ in range(3):click_control(field(power,'PowerPage.save'))
            g.wait(lambda:bool(g.word(app_popup,'b')),'transient native feedback when broker rate limit rejects',20,.1)
            assert g.word(idle)==60
            g.screenshot('successful-save-despite-toast-rate-limit')
            passed('successful_save_preserved_with_transient_native_feedback_on_broker_rejection')
            g.key('ret')
            g.wait(lambda:not g.word(app_popup,'b'),'dismiss transient feedback',20)
            nav(5);nav(1)
            passed('responsive_after_broker_rejection')
        if args.persistence_phase == 'save':
            passed('installed_policy_saved_before_cold_boot')
            return
        g.wait(lambda: not g.word(visual, 'b'), 'toast timeout', 20)
        # Close Settings. The policy must continue without any Settings process.
        x, y, w, h = obs.window()
        g.click(x + w - 13, y + 14)
        g.wait(lambda: obs.pid() is None, 'Settings exited', 90)
        g.wait(lambda: '[IDLE] screen blank' in g.log(), 'automatic blank after app exit', 150)
        frame = g.screenshot('blank-without-settings')
        assert all(lo == hi == 0 for lo, hi in frame.convert('RGB').getextrema())
        passed('blank_independent_of_settings_all_pixels_black')
        memory('blank')
        g.key('shift')
        g.wait(lambda: '[IDLE] screen awake' in g.log(), 'keyboard wake', 30)
        assert any(hi > 0 for _, hi in g.screenshot('keyboard-wake').convert('RGB').getextrema())
        g.wait(lambda:g.word(g.symbol('Bezczynnosc::liczba_klawiszy_fizycznych'))==0 and g.word(g.symbol('Bezczynnosc::liczba_klawiszy_wybudzenia'))==0,'wake key fully released',20)
        passed('keyboard_wake_no_stale_held_state')
        memory('restored')
        if args.wake_gesture_test:
            g.move(32,g.h-20)
            before_wake_menu=g.screenshot('before-wake-click').crop((15,g.h-635,80,g.h-595)).tobytes()
        n = g.log().count('[IDLE] screen blank')
        g.wait(lambda: g.log().count('[IDLE] screen blank') > n, 'second inactivity deadline', 150)
        awake = g.log().count('[IDLE] screen awake')
        if args.wake_gesture_test:
            # Mouse is already over Start. Send a physical click, without an earlier motion wake.
            g.hmp('mouse_button 1')
            g.wait(lambda:g.log().count('[IDLE] screen awake')>awake,'click wakes display',30)
            g.hmp('mouse_button 0')
            g.wait(lambda:g.word(g.symbol('Bezczynnosc::przyciski_fizyczne'),'b')==0 and g.word(g.symbol('Bezczynnosc::przyciski_wybudzenia'),'b')==0,'wake mouse fully released',20)
            assert not (g.word(g._buttons,'b')&1)
            after=g.screenshot('wake-click-does-not-open-start').crop((15,g.h-635,80,g.h-595)).tobytes()
            assert after==before_wake_menu,'Wake click activated hidden Start control'
            passed('wake_click_suppressed_until_release_no_hidden_control_activation')
        else:
            cx, cy = g.cursor()
            g.move(max(1, cx - 25), max(1, cy - 25))
        g.wait(lambda: g.log().count('[IDLE] screen awake') > awake, 'mouse wake', 30)
        g.screenshot('mouse-wake')
        passed('mouse_wake')

        g.launch('ustawienia')
        g.wait(lambda: obs.pid() is not None, 'Settings reopened', 180)
        body = obs.object('SettingsUI::Body')
        # Maximize the new window before selecting a category; wait for its first layout.
        g.wait(lambda: obs.object('SettingsUI::Body'), 'reopened Settings body', 90)
        body = obs.object('SettingsUI::Body')
        # Maximize the new window as well.
        x, y, w, h = obs.window()
        if w < g.w - 10:
            g.click(x + w - 38, y + 14)
            g.wait(lambda: obs.window()[2] > w, 'maximize reopened Settings', 90)
        nav(1)
        power = obs.object('SettingsUI::PowerPage')
        click_control(field(power, 'PowerPage.reset'))
        g.wait(lambda: g.word(idle) == 0, 'default disables blanking immediately', 30)
        g.wait(lambda: bool(g.word(visual, 'b')), 'defaults toast', 20, .1)
        g.screenshot('defaults-toast')
        passed('restore_defaults_immediate')
        if args.theme_test:
            nav(2);themes=obs.object('SettingsUI::ThemesPage')
            count=struct.unpack('<I',obs.user(themes+layout['ThemesPage.count'],4))[0];assert count>=2
            selected=struct.unpack('<i',obs.user(themes+layout['ThemesPage.selected'],4))[0]
            target=(selected+1)%count
            click_control(field(themes,'ThemesPage.list'));g.key('home')
            for _ in range(target):g.key('down')
            g.wait(lambda:struct.unpack('<i',obs.user(themes+layout['ThemesPage.selected'],4))[0]==target,'native theme selection',20)
            wanted=obs.user(themes+layout['ThemesPage.entries']+64*target,32).split(b'\0',1)[0]
            current=g.symbol('g_aktywny_motyw')+layout['BursztynMotyw.id']
            assert obs.physical(current,32).split(b'\0',1)[0]!=wanted
            click_control(field(themes,'ThemesPage.apply'))
            g.wait(lambda:obs.physical(current,32).split(b'\0',1)[0]==wanted,'theme actually applied',30)
            g.wait(lambda:bool(g.word(visual,'b')),'toast after theme change',20,.1)
            g.screenshot('theme-applied-with-native-notification')
            for i,name in enumerate(('system','energia','motywy','czcionki','wsparcie','programisci','testerzy')):
                nav(i);g.screenshot('changed-theme-'+name)
            passed('native_theme_change_all_categories_and_notification',wanted.decode())
            nav(1)
        before = g.log().count('[IDLE] screen blank')
        started = time.monotonic()
        g.wait(lambda: time.monotonic() - started > 65, 'disabled policy remains awake', 90)
        assert g.log().count('[IDLE] screen blank') == before
        passed('never_does_not_blank')
        resize_categories()
        previous_pid=obs.pid();x,y,w,h=obs.window()
        state_address=g.symbol('(anonymous namespace)::stan_okna')+4*previous_pid
        g.click(x+w-64,y+14)
        g.wait(lambda:g.word(state_address)==layout['window_minimized'],'Settings minimized',30)
        g.launch('ustawienia')
        g.wait(lambda:obs.pid()==previous_pid and g.word(state_address)!=layout['window_minimized'] and g.word(g.symbol('aktywny_pid_gui'))==previous_pid,'restore same Settings process',60)
        nav(5);g.screenshot('settings-minimize-restored')
        passed('settings_minimize_restore_same_process',previous_pid)
        passed('guest_no_kernel_or_user_faults')
        if not args.installed_disk:
            results['restart_persistence'] = 'NOT RUN in live scenario: separate installed BSP2 scenario required'
    except Exception as exc:
        results['failure'] = repr(exc)
        try:
            if g.q:
                g.screenshot('failure')
        except Exception:
            pass
        raise
    finally:
        (args.out / 'results.json').write_text(json.dumps(results, ensure_ascii=False, indent=2))
        g.close()


if __name__ == '__main__':
    main()
