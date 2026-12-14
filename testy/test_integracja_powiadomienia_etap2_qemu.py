#!/usr/bin/env python3
"""Actual IPC from an isolated PZB 4 probe; read-only QMP observations."""
import argparse
import json
from pathlib import Path
import struct
import sys

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'narzedzia'))
from desktop_qemu_lib import Guest


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument('--out',type=Path,required=True)
    ap.add_argument('--build',type=Path,default=ROOT/'.stage2b-build/diagnostic')
    ap.add_argument('--repeat-flood',action='store_true')
    args=ap.parse_args()
    build=args.build
    g=Guest(build/'diagnostic.iso',args.out,build=build,timeout=900)
    results={}
    def save(name,value):
        results[name]=value
        (args.out/'results.json').write_text(json.dumps(results,ensure_ascii=False,indent=2)+'\n')
        print(name,value,flush=True)
    def memory(name):
        g.q.call('stop')
        try:
            counts=[]
            for symbol in ('mapa_dostepnosci','mapa_bitowa'):
                path=(args.out/(name+'-'+symbol+'.bin')).resolve()
                g.hmp(f'pmemsave 0x{g.symbol("(anonymous namespace)::"+symbol):x} 131072 "{path}"')
                counts.append(sum(b.bit_count() for b in path.read_bytes()))
            save('memory_'+name,dict(available_frames=counts[0],free_frames=counts[1],used_bytes=(counts[0]-counts[1])*4096,guest_ram_capacity_bytes=g.q.call('query-memory-size-summary')['return']['base-memory'],guest_used_or_reserved_bytes=g.q.call('query-memory-size-summary')['return']['base-memory']-counts[1]*4096))
            return (counts[0]-counts[1])*4096
        finally:g.q.call('cont')
    try:
        g.boot_to_desktop();memory('desktop')
        g.launch('tarcza');shield=g.observer('tarcza.elf','Bursztynowa Tarcza')
        g.wait(lambda:shield.pid(),'Shield running',90)
        g.wait(lambda:shield.value('tarcza_odswiezanie_probki','<Q')>0,'Shield BWS',90)
        save('shield_running',shield.pid())
        g.launch('shell')
        shell=g.observer('shell.elf','Powłoka Bursztynowa')
        g.wait(lambda:shell.pid() is not None,'native shell ready',120)
        g.type_text('uruchom /programy/testpowiadomien.cebula/probe.bur');g.key('ret')
        obs=g.observer('probe.elf','Testpowiadomien')
        g.wait(lambda:obs.pid() is not None,'ordinary probe launched',120)
        base=obs.address('wyniki_powiadomien')
        def values():return struct.unpack('<24I',obs.user(base,96))
        g.wait(lambda:values()[23]>=1,'native IPC matrix and bounded flood complete',180)
        v=values();save('actual_ipc_results',v)
        assert all(x==1 for x in v[:13]),v
        assert v[13]==5000,v
        assert all(x==1 for x in v[15:18]),v
        meta=obs.physical(g.symbol('tablica_procesow')+obs.pid()*obs.layout['process_size'],24)
        assert meta[8]==4 and struct.unpack_from('<Q',meta,16)[0]==8,meta.hex()
        save('ordinary_probe_actual_pzb4_gui_only_no_system_rights',True)
        save('unauthorized_queue_read_passive_popup_endpoint_close_denied',True)
        save('invalid_versions_sizes_flags_reserved_nul_utf8_type_timeout_rejected',True)
        save('info_success_warning_accepted',True)
        save('5000_excess_requests_rejected',True)
        focus=g.symbol('aktywny_pid_gui')
        assert g.word(focus)==obs.pid()
        save('focus_preserved_after_flood',True)
        memory('after_flood')
        g.screenshot('native-flood-complete')
        visual=g.symbol('(anonymous namespace)::visual_popup')
        g.wait(lambda:values()[23]>=2,'native error request after new rate window',120)
        assert values()[14]==1
        save('error_request_accepted_as_application_warning',True)
        g.wait(lambda:bool(g.word(visual,'b')),'native toast visible',20,.1)
        wm=g.observer('menedzer_okien.elf','')
        owner=g.word(visual+4);wm.pid=lambda:owner
        layout=json.loads((ROOT/'.bsf-test/settings-stage2-layout.json').read_text())
        toast=wm.object('BursztynUI::Powiadomienie')
        title=wm.user(toast+layout['Powiadomienie.tytul_'],64).split(b'\0',1)[0].decode('utf-8')
        assert title=='Aplikacja: Probe',title
        save('system_identity_impersonation_prevented',title)
        assert g.word(focus)==obs.pid()
        g.screenshot('native-isolated-toast')
        memory('one_notification')
        g.wait(lambda:not g.word(visual,'b'),'automatic dismissal',30)
        assert g.word(focus)==obs.pid()
        memory('after_dismissal');save('auto_dismissal_and_focus',True)
        if args.repeat_flood:
            button=obs.object('BursztynUI::Przycisk');assert button
            x,y,w,h=struct.unpack('<4i',obs.user(button+layout['Kontrolka.obszar_ekranu_'],16));wx,wy,_,_=obs.window()
            g.move(wx+x+w//2,wy+y+h//2)
            t=g.ticks();g.wait(lambda:g.ticks()-t>=64,'hover settled',20)
            before=memory('before_repeated_flood')
            for i in range(2):
                g.click(wx+x+w//2,wy+y+h//2)
                g.wait(lambda:values()[20]==i+1,'repeated native flood complete',30)
                assert values()[19]==5000
            after=memory('after_repeated_flood')
            assert after<=before,(before,after)
            assert g.word(focus)==obs.pid()
            save('bounded_memory_15000_rejected_requests',dict(before_bytes=before,after_bytes=after))
        g.launch('shell')
        g.type_text('uruchom /programy/testbezgui.cebula/probe.bur');g.key('ret')
        g.wait(lambda:'[STAGE2B-NO-GUI] IPC denied' in g.log(),'actual no-GUI caller denied',60)
        assert '[STAGE2B-NO-GUI] FAIL IPC accepted' not in g.log()
        save('actual_ipc_from_no_gui_caller_rejected',True)
        assert shield.pid();save('shield_survived_notification_tests',True)
    except Exception as exc:
        save('failure',repr(exc))
        try:g.screenshot('failure')
        except Exception:pass
        raise
    finally:g.close()


if __name__=='__main__':main()
