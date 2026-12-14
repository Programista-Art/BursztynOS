#!/usr/bin/env python3
"""Finite diagnostic live fixtures, native Refresh, read-only result observation."""
import argparse,json,struct,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'narzedzia'))
from desktop_qemu_lib import Guest

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--out',type=Path,required=True);ap.add_argument('--build',type=Path,default=ROOT/'.stage2b-build/developers-diagnostic-final');args=ap.parse_args()
    build=args.build
    g=Guest(build/'diagnostic.iso',args.out,build=build,timeout=900)
    layout=json.loads((ROOT/'.bsf-test/settings-stage2-layout.json').read_text());results={}
    def save(name,value):
        results[name]=value;(args.out/'results.json').write_text(json.dumps(results,ensure_ascii=False,indent=2)+'\n');print(name,value,flush=True)
    try:
        g.boot_to_desktop();g.launch('ustawienia');obs=g.observer('ustawienia.elf','Ustawienia')
        g.wait(lambda:obs.pid(),'Settings',120)
        body=obs.object('SettingsUI::Body')
        def pointer(a):return struct.unpack('<Q',obs.user(a,8))[0]
        def click(obj):
            x,y,w,h=struct.unpack('<4i',obs.user(obj+layout['Kontrolka.obszar_ekranu_'],16));wx,wy,_,_=obs.window()
            g.click(wx+x+w//2,wy+y+h//2)
        x,y,w,h=obs.window();g.click(x+w-38,y+14)
        click(pointer(body+layout['Body.nav']+8*5))
        g.wait(lambda:struct.unpack('<I',obs.user(body+layout['Body.active_category'],4))[0]==5,'Developers selected',30)
        page=obs.object('SettingsUI::DevelopersPage');data=pointer(page+layout['DevelopersPage.data']);reload=pointer(page+layout['DevelopersPage.reload'])
        def snapshot():
            count=struct.unpack('<Q',obs.user(data+layout['SupportData::Category.count'],8))[0]
            loaded=bool(obs.user(data+layout['SupportData::Category.loaded'],1)[0])
            names=[obs.user(data+161*i,161).split(b'\0',1)[0].decode('utf-8') for i in range(count)]
            return dict(count=count,loaded=loaded,names=names)
        def used(label):
            g.q.call('stop')
            try:
                path=(args.out/(label+'-free-map.bin')).resolve()
                g.hmp(f'pmemsave 0x{g.symbol("(anonymous namespace)::mapa_bitowa"):x} 131072 "{path}"')
                return sum(b.bit_count() for b in path.read_bytes())
            finally:g.q.call('cont')
        expected=[['Łucja Żółć','Jan Maria Kowalski-Nowak','Anna Wiśniewska'],['Zofia Świątek','Piotr Jan Nowak-Zieliński'],[],[],[],[]]
        for phase in range(6):
            g.wait(lambda:f'[STAGE2B-DEVELOPERS] phase={phase}' in g.log(),'fixture phase '+str(phase),150)
            assert '[STAGE2B-DEVELOPERS] fixture write FAILED' not in g.log()
            if phase==1:assert snapshot()['names']==expected[0],'Model changed without Refresh'
            click(reload);state=snapshot()
            assert state['names']==expected[phase],(phase,state)
            assert state['loaded']==(phase in (0,1,2,4)),(phase,state)
            save('fixture_'+str(phase),state);g.screenshot('developers-fixture-'+str(phase))
            if phase in (0,5):
                before=used('before-refresh-'+str(phase))
                for _ in range(10):click(reload);assert snapshot()['names']==expected[phase]
                after=used('after-refresh-'+str(phase))
                save('refresh_memory_'+str(phase),dict(free_frames_before=before,free_frames_after=after,used_delta_bytes=(before-after)*4096))
                assert after>=before,'Physical pages grew across repeated equivalent refreshes'
        save('diagnostic_only_no_distributed_synthetic_names',True)
    except Exception as exc:
        save('failure',repr(exc))
        try:g.screenshot('failure')
        except Exception:pass
        raise
    finally:g.close()

if __name__=='__main__':main()
