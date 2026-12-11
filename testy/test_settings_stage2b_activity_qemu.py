#!/usr/bin/env python3
"""Physical-input acceptance: compositor blanking preserves Ring 3 timers/PCM.

Uses a separate diagnostic ISO, normal config writes, ordinary GUI-only probe,
read-only guest observation and QEMU audio capture. Does not test networking.
"""
import argparse,json,struct,sys,wave
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'narzedzia'))
from desktop_qemu_lib import Guest

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--build',type=Path,required=True);ap.add_argument('--out',type=Path,required=True);args=ap.parse_args()
    args.out.mkdir(parents=True,exist_ok=False)
    layout=json.loads((ROOT/'.bsf-test/settings-stage2-layout.json').read_text())
    audio=(args.out/'native-audio.wav').resolve()
    g=Guest(args.build/'diagnostic.iso',args.out,build=args.build,audio_wav=audio,timeout=600)
    results={}
    def save(name,value):
        results[name]=value;(args.out/'results.json').write_text(json.dumps(results,ensure_ascii=False,indent=2)+'\n');print(name,value,flush=True)
    def ptr(o,a):return struct.unpack('<Q',o.user(a,8))[0]
    def field(o,a,n):return ptr(o,a+layout[n])
    def click(o,a):
        x,y,w,h=struct.unpack('<4i',o.user(a+layout['Kontrolka.obszar_ekranu_'],16));wx,wy,_,_=o.window();g.click(wx+x+w//2,wy+y+h//2)
    try:
        g.boot_to_desktop();g.launch('ustawienia')
        settings=g.observer('ustawienia.elf','Ustawienia');g.wait(lambda:settings.pid(),'Settings',120)
        body=settings.object('SettingsUI::Body');x,y,w,h=settings.window();g.click(x+w-38,y+14)
        g.wait(lambda:settings.window()[2]>w,'maximize Settings',30)
        click(settings,ptr(settings,body+layout['Body.nav']+8))
        power=settings.object('SettingsUI::PowerPage');click(settings,field(settings,power,'PowerPage.dim_choice'));g.key('down');g.key('ret')
        click(settings,field(settings,power,'PowerPage.save'))
        g.wait(lambda:g.word(g.symbol('grafika_obsluz_bezczynnosc()::prog'))==60,'committed policy',30)
        x,y,w,h=settings.window();g.click(x+w-13,y+14);g.wait(lambda:settings.pid() is None,'Settings terminated',30)
        g.launch('shell');shell=g.observer('shell.elf','Powłoka Bursztynowa');g.wait(lambda:shell.pid(),'Shell',60)
        g.type_text('uruchom /programy/testpowiadomien.cebula/probe.bur');g.key('ret')
        probe=g.observer('probe.elf','Testpowiadomien');g.wait(lambda:probe.pid(),'ordinary Ring 3 probe',60)
        base=probe.address('ciagly_test')
        def counters():return struct.unpack('<9Q',probe.user(base,72))
        g.wait(lambda:probe.object('BursztynUI::Przycisk'),'probe layout',30)
        click(probe,ptr(probe,probe.address('przycisk_ciagly')))
        g.wait(lambda:counters()[7]>0,'native PCM frames consumed',30)
        before=counters();assert before[5] and not before[8],before
        save('ordinary_probe_pcm_started',before)
        g.wait(lambda:g.word(g.symbol('Bezczynnosc::wygaszony'),'b'),'blank despite Ring 3 timers and audio',150)
        assert settings.pid() is None
        blank=counters();wav_start=audio.stat().st_size
        frame=g.screenshot('blank-with-audio')
        assert all(lo==hi==0 for lo,hi in frame.convert('RGB').getextrema())
        save('blank_counters',blank)
        g.wait(lambda:counters()[4]>blank[4] and counters()[7]>blank[7]+48000,'notification accepted and PCM consumption continues while blank',45)
        after=counters();wav_end=audio.stat().st_size
        assert after[2]>blank[2] and not after[8],after
        frame=g.screenshot('still-black-after-notification')
        assert all(lo==hi==0 for lo,hi in frame.convert('RGB').getextrema())
        save('timers_audio_notification_continue_without_revealing_desktop',after)
        g.key('shift');g.wait(lambda:not g.word(g.symbol('Bezczynnosc::wygaszony'),'b'),'wake',20)
        g.screenshot('restored-running-probe');save('restored_same_process',probe.pid())
    except Exception as exc:
        save('failure',repr(exc))
        try:g.screenshot('failure')
        except Exception:pass
        raise
    finally:g.close()
    with wave.open(str(audio),'rb') as wav:
        assert wav.getsampwidth()==2
        # QEMU WAV header occupies 44 bytes. Restrict proof to bytes appended
        # between two observations made while the guest display was blank.
        start=max(0,(wav_start-44)//(wav.getnchannels()*2));end=max(start,(wav_end-44)//(wav.getnchannels()*2))
        wav.setpos(min(start,wav.getnframes()));raw=wav.readframes(end-start)
        samples=struct.unpack('<'+str(len(raw)//2)+'h',raw)
        assert samples and max(abs(x) for x in samples)>100
        save('captured_non_silent_audio_while_blank',dict(frames=end-start,peak=max(abs(x) for x in samples)))

if __name__=='__main__':main()
