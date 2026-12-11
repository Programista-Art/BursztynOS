#!/usr/bin/env python3
"""Native PID reuse, cleanup, global IPC budget and bounded flooding.

All requests originate in ordinary GUI-only processes. QMP provides physical
USB input and read-only observations; no guest-memory writes or privilege grants.
"""
import argparse,json,struct,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'narzedzia'))
from desktop_qemu_lib import Guest

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--build',type=Path,required=True);ap.add_argument('--out',type=Path,required=True);ap.add_argument('--manual-matrix',action='store_true');args=ap.parse_args()
    g=Guest(args.build/'diagnostic.iso',args.out,build=args.build,timeout=1200)
    layout=json.loads((ROOT/'.bsf-test/settings-stage2-layout.json').read_text());results={}
    def save(name,value):
        results[name]=value;(args.out/'results.json').write_text(json.dumps(results,ensure_ascii=False,indent=2)+'\n');print(name,value,flush=True)
    try:
        g.boot_to_desktop();g.launch('shell')
        shell=g.observer('shell.elf','Powłoka Bursztynowa');g.wait(lambda:shell.pid(),'Shell',120)
        physical=shell.physical;focus=g.symbol('aktywny_pid_gui');held=g.symbol('Bezczynnosc::liczba_klawiszy_fizycznych')
        generations=g.symbol('g_generacja_procesu');queue=g.symbol('(anonymous namespace)::g_powiadomienia')
        def probes():
            titles=physical(g.symbol('(anonymous namespace)::tytul_okna'),16*48)
            return {i for i in range(1,16) if titles[i*48:(i+1)*48].startswith(b'Testpowiadomien')}
        def observer(pid):
            o=g.observer('probe.elf','Testpowiadomien');o.pid=lambda:pid if pid in probes() else None
            return o
        def values(pid):
            o=observer(pid);return struct.unpack('<24I',o.user(o.address('wyniki_powiadomien'),96))
        def queue_state():
            g.q.call('stop')
            try:
                used=physical(queue+layout['Powiadomienia::Kolejka.uzyte_'],16)
                raw=physical(queue+layout['Powiadomienia::Kolejka.wpisy_'],16*layout['sizeof_powiadomienie'])
                entries=[]
                for i in range(16):
                    if used[i]:
                        off=i*layout['sizeof_powiadomienie']
                        entries.append(dict(pid=struct.unpack_from('<I',raw,off+layout['BwsPowiadomienieV1.pid'])[0],source=struct.unpack_from('<I',raw,off+layout['BwsPowiadomienieV1.zrodlo'])[0]))
                limit=queue+layout['Powiadomienia::Kolejka.globalne_']
                return dict(entries=entries,accepted=g.word(limit+layout['Powiadomienia::Kolejka::Limit.w_oknie']),epoch=g.word(limit+layout['Powiadomienia::Kolejka::Limit.okno_od'],'g'))
            finally:g.q.call('cont')
        def memory(label):
            g.q.call('stop')
            try:
                counts=[]
                for name in ('mapa_dostepnosci','mapa_bitowa'):
                    path=(args.out/(label+'-'+name+'.bin')).resolve()
                    g.hmp(f'pmemsave 0x{g.symbol("(anonymous namespace)::"+name):x} 131072 "{path}"')
                    counts.append(sum(b.bit_count() for b in path.read_bytes()))
                used=(counts[0]-counts[1])*4096
                save('memory_'+label,dict(available_frames=counts[0],free_frames=counts[1],used_bytes=used,guest_ram_capacity_bytes=g.q.call('query-memory-size-summary')['return']['base-memory'],guest_used_or_reserved_bytes=g.q.call('query-memory-size-summary')['return']['base-memory']-counts[1]*4096))
                return used
            finally:g.q.call('cont')
        def switch_window():
            # QMP send-key schedules releases on a timer. With repeated VM
            # stops for observations, focus may change after the caller reads
            # it. Acknowledge every physical edge before inspecting focus.
            g.wait(lambda:g.word(held)==0,'keyboard released before Alt+Tab',10,.01)
            for code,down,count in (('alt',True,1),('tab',True,2),('tab',False,1),('alt',False,0)):
                g.q.call('input-send-event',{'events':[{'type':'key','data':{'down':down,'key':{'type':'qcode','data':code}}}]})
                g.wait(lambda:g.word(held)==count,'Alt+Tab physical edge',10,.01)
            t=g.ticks();g.wait(lambda:g.ticks()-t>=64,'window activation rendered',30)
        def shell_focus():
            for _ in range(16):
                if g.word(focus)==shell.pid():return
                switch_window()
            raise AssertionError('Could not activate native Shell')
        def key(code):
            # Acknowledge each actual physical down/up; avoids USB report coalescing.
            for down in (True,False):
                g.q.call('input-send-event',{'events':[{'type':'key','data':{'down':down,'key':{'type':'qcode','data':code}}}]})
                g.wait(lambda:bool(g.word(held))==down,'USB key edge',10,.005)
        def command(text):
            shell_focus()
            names={' ':'spc','/':'slash','.':'dot','-':'minus'}
            for c in text:key(names.get(c,c))
            key('ret')
        def activate(pid):
            for _ in range(16):
                if g.word(focus)==pid:return
                switch_window()
            raise AssertionError(('Could not activate isolated process',pid))
        def click_named(pid,name):
            activate(pid);o=observer(pid)
            def ready():
                address=struct.unpack('<Q',o.user(o.address(name),8))[0]
                if not address:return False
                _,_,w,h=struct.unpack('<4i',o.user(address+layout['Kontrolka.obszar_ekranu_'],16))
                return w>0 and h>0
            g.wait(ready,'native deferred control laid out',30,.05)
            button=struct.unpack('<Q',o.user(o.address(name),8))[0];assert button
            x,y,w,h=struct.unpack('<4i',o.user(button+layout['Kontrolka.obszar_ekranu_'],16));wx,wy,_,_=o.window()
            g.click(wx+x+w//2,wy+y+h//2,settle=0)
        def start_matrix(pid):
            click_named(pid,'przycisk_matrix')
            g.wait(lambda:values(pid)[23]>=1,'native deferred matrix/flood',30,.05)
            assert values(pid)[13]==5000
        def launch(suffix='',start=True):
            before=probes();command('uruchom /programy/testpowiadomien'+str(suffix)+'.cebula/probe.bur')
            g.wait(lambda:len(probes()-before)==1,'new isolated process',30,.05)
            pid=(probes()-before).pop()
            if args.manual_matrix:
                if start:start_matrix(pid)
            else:g.wait(lambda:values(pid)[23]>=1,'native matrix/flood',30,.05)
            meta=physical(g.symbol('tablica_procesow')+pid*shell.layout['process_size'],24)
            assert meta[8]==4 and struct.unpack_from('<Q',meta,16)[0]==8,meta.hex()
            if start:assert values(pid)[13]==5000
            return pid
        def close_one():
            before=probes();assert before
            target=max(before);activate(target)
            t=g.ticks();g.wait(lambda:g.ticks()-t>=64,'activated window rendered',30)
            o=observer(target);x,y,w,h=o.window()
            save('closing_pid_'+str(target),dict(window=[x,y,w,h],focus=g.word(focus),remaining=sorted(before)))
            assert 0<=x+w-16<g.w and 0<=y+14<g.h
            g.move(x+w-16,y+14)
            g.button(True)
            try:g.wait(lambda:target not in probes(),'probe termination',30)
            finally:g.button(False)
            g.wait(lambda:len(probes())==len(before)-1,'one probe terminated',30)
            removed=(before-probes()).pop()
            g.wait(lambda:not any(e['source']==2 and e['pid']==removed for e in queue_state()['entries']),'terminated sender removed',10)
            return removed
        g.wait(lambda:g.ticks()>=8000,'fresh initial monotonic rate window',120)
        memory('shell_before_probe')
        first=launch();assert all(v==1 for v in values(first)[:13]),values(first)
        first_generation=g.word(generations+8*first,'g');memory('first_flood')
        assert close_one()==first
        second=launch();assert second==first,(first,second)
        second_generation=g.word(generations+8*second,'g');assert second_generation!=first_generation
        v=values(second);assert v[10:13]==(0,0,0),v
        assert not any(e['source']==2 and e['pid']==second for e in queue_state()['entries'])
        save('pid_reuse_no_rate_bypass_no_old_attribution',dict(pid=first,old_generation=first_generation,new_generation=second_generation))
        # A new monotonic rate window must genuinely reopen the budget.
        g.wait(lambda:values(second)[23]>=2,'next monotonic rate window',120)
        assert values(second)[14]==1
        before=queue_state();assert before['accepted']==1,before
        save('new_window_allows_error_request',before)
        all_pids=[second]
        if args.manual_matrix:
            for i in range(8):all_pids.append(launch(i+1,start=False))
            t=g.ticks();g.wait(lambda:g.ticks()-t>=8000,'all prior sender/global windows elapsed',120)
            epoch=None
            for pid in all_pids[1:]:
                start_matrix(pid);assert values(pid)[10:13]==(1,1,1),(pid,values(pid),queue_state())
                state=queue_state()
                if epoch is None:epoch=state['epoch']
                assert state['epoch']==epoch,'Deferred matrices crossed the global window'
            before=queue_state()
        else:
            for i in range(8):
                pid=launch(i+1);all_pids.append(pid);v=values(pid)
                assert v[10:13]==((1,1,1) if i<7 else (1,1,0)),(i,pid,v,queue_state())
        after=queue_state();assert after['epoch']==before['epoch'],(before,after)
        assert after['accepted']==24 and len(after['entries'])==16,after
        assert len(probes())==9
        save('actual_global_limit_24_same_window_and_queue_capacity_16',dict(pids=all_pids,state=after,requests_rejected_by_floods=50000))
        t=g.ticks();g.wait(lambda:g.ticks()-t>=64,'pending desktop notifications rendered',20)
        g.screenshot('global-limit-and-queue-capacity')
        flood_pid=second if args.manual_matrix else all_pids[-1]
        activate(flood_pid)
        o=observer(flood_pid)
        button=struct.unpack('<Q',o.user(o.address('przycisk_flood'),8))[0] if args.manual_matrix else o.object('BursztynUI::Przycisk');assert button
        x,y,w,h=struct.unpack('<4i',o.user(button+layout['Kontrolka.obszar_ekranu_'],16));wx,wy,_,_=o.window()
        # Compare the same active process and rendered window, so activation's
        # transient taskbar/font allocations are outside the flood interval.
        t=g.ticks();g.wait(lambda:g.ticks()-t>=64,'flood window rendered',30)
        before_memory=memory('nine_apps_multiple_notifications')
        for i in range(2):
            g.click(wx+x+w//2,wy+y+h//2)
            g.wait(lambda:values(flood_pid)[20]==i+1,'repeated native flood',30)
            assert values(flood_pid)[19]==5000
        assert queue_state()['epoch']==after['epoch'],'Flood measurement crossed rate window'
        if args.manual_matrix:save('global_limit_denies_sender_with_expired_individual_window_and_room_in_queue',True)
        after_memory=memory('same_nine_apps_after_10000_more_rejected_requests')
        assert after_memory<=before_memory,(before_memory,after_memory)
        save('bounded_memory_60000_rejected_requests',dict(before_bytes=before_memory,after_bytes=after_memory))
        for _ in range(9):close_one()
        assert not probes() and not any(e['source']==2 for e in queue_state()['entries'])
        save('all_terminated_senders_removed',True);memory('after_all_senders_terminated')
        command('uruchom /programy/testbezgui.cebula/probe.bur')
        g.wait(lambda:'[STAGE2B-NO-GUI] IPC denied' in g.log(),'no-GUI request rejected',30)
        assert '[STAGE2B-NO-GUI] FAIL IPC accepted' not in g.log()
        save('no_gui_sender_denied',True)
    except Exception as exc:
        save('failure',repr(exc))
        try:g.screenshot('failure')
        except Exception:pass
        raise
    finally:g.close()

if __name__=='__main__':main()
