#!/usr/bin/env python3
"""Build into a new directory without replacing previous binaries or ISOs.

Diagnostic mode replaces only the trusted Display Settings executable and makes
WM exit after 180 seconds. It adds no kernel hooks, bypasses or new privileges.
"""
import argparse,json,re,shutil,subprocess,os
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--out',type=Path,required=True)
    ap.add_argument('--diagnostic',action='store_true')
    a=ap.parse_args();out=a.out.resolve()
    assert out.is_relative_to(ROOT/'.stage2b-build')
    ram=int(next(x.split()[1] for x in Path('/proc/meminfo').read_text().splitlines() if x.startswith('MemAvailable:')))*1024
    assert ram>3*1024**3 and shutil.disk_usage(ROOT).free>1024**3
    out.mkdir(parents=True,exist_ok=False);rel=out.relative_to(ROOT).as_posix()
    source=(ROOT/'programy/menedzer_okien/menedzer_okien.cpp').read_text()
    if a.diagnostic:
        needle='    int last_desktop_click = -1;'
        assert source.count(needle)==1
        source=source.replace(needle,'    const uint64_t diagnostic_exit = gui_czas_monotoniczny_ns()+180000000000ULL;\n'+needle)
        needle='        bws_zdarzenie zdarzenie{};'
        assert source.count(needle)==1
        source=source.replace(needle,'        if(gui_czas_monotoniczny_ns()>=diagnostic_exit)gui_zakoncz_aplikacje();\n'+needle)
        source=source.replace(': gui_czekaj_na_zdarzenie(&zdarzenie);',': gui_czekaj_na_zdarzenie_z_timeoutem(&zdarzenie, 10);')
    (out/'wm.cpp').write_text(source)
    rules=f'''
{rel}/wm.o: {rel}/wm.cpp
\t$(CXX) $(RING3_FLAGS) -I. -Os -c $< -o $@
{rel}/menedzer_okien.bin: {rel}/wm.o bursztyn_gui.o ikona_png_ring3.o image_png_ring3.o btp_ring3.o
\t$(LD) -T $(call bur_linker,$(MENEDZER_OKIEN_LINKER)) $(RING3_LDFLAGS) $^ -o {rel}/menedzer_okien.elf
\t$(BUR_CONVERT) {rel}/menedzer_okien.elf $@
{rel}/screen.o: testy/native_ekran_stage2b.cpp
\t$(CXX) $(RING3_FLAGS) -I. -Os -c $< -o $@
{rel}/ekran.bin: {rel}/screen.o $(BSF_APP_GUI)
\t$(LD) --gc-sections -T $(call bur_linker,programy/ekran/ekran_linker.ld) $(RING3_LDFLAGS) $^ -o {rel}/ekran.elf
\t$(BUR_CONVERT) {rel}/ekran.elf $@
{rel}/settings.o: programy/ustawienia/ustawienia.cpp
\t$(CXX) $(RING3_FLAGS) -Iprogramy/ustawienia -Os -c $< -o $@
{rel}/ustawienia.bin: {rel}/settings.o bursztyn_gui.o
\t$(LD) --gc-sections -T $(call bur_linker,$(USTAWIENIA_LINKER)) $(RING3_LDFLAGS) $^ -o {rel}/ustawienia.elf
\t$(BUR_CONVERT) {rel}/ustawienia.elf $@
{rel}/grafika.o: sterowniki/grafika/grafika.cpp
\t$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
{rel}/virtio_gpu.o: sterowniki/virtio/virtio_gpu.cpp
\t$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
'''
    mk=out/'integration.mk';mk.write_text(rules)
    base=['make','-j1','CXX=g++-13','CC=gcc-13','-f','Makefile','-f',str(mk)]
    def run(cmd,**kw):subprocess.run(cmd,cwd=kw.pop('cwd',ROOT),check=True,**kw)
    names=['menedzer_okien','ustawienia']+(['ekran'] if a.diagnostic else [])
    # BSF-native Settings is a Multiboot module, not an embedded kernel blob.
    embedded=[n for n in names if n!='ustawienia']
    run(base+[f'{rel}/{n}.bin' for n in names])
    for n in embedded:
        blob=n+'.bin'
        if n!='ustawienia':
            run(['python3','narzedzia/kompresuj_blob.py',str(out/blob),str(out/(blob+'.bz'))]);blob+='.bz'
        run(['ld','-r','-b','binary',blob,'-o',n+'_blob.o'],cwd=out)
    # Build Shield first: the diagnostic hash table must not capture an old
    # tarcza.bin that a later kernel prerequisite then replaces.
    run(base+['tarcza_blob.o'])
    # Keep the existing system-identity enforcement. Its build-time hashes
    # must describe the exact Settings/display executables in this image.
    entries=[]
    header=(ROOT/'jadro/fs/skroty_systemowe.generated.h').read_text()
    for path in re.findall(r'\{"([^"]+)"',header):
        name=Path(path).stem.replace('-','_')
        binary=out/(name+'.bin') if name in names else ROOT/(name+'.bin')
        entries.append(path+'='+str(binary))
    run(['python3','narzedzia/generuj_skroty_systemowe.py',str(out/'skroty_systemowe.generated.h')]+entries)
    for name in ('podpis_paczki.cpp','loader.cpp','tozsamosc_systemowa.h'):
        shutil.copy2(ROOT/'jadro/fs'/name,out/name)
    rules+=f'\n{rel}/podpis_paczki.o: {rel}/podpis_paczki.cpp {rel}/skroty_systemowe.generated.h\n\t$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@\n'
    # loader.cpp also includes the inline system hash table (Shield identity).
    # Both translation units must see the exact same diagnostic hash table;
    # mixing the production loader with diagnostic hashes may resolve the
    # shared inline table to the production definition at link time.
    rules+=f'\n{rel}/loader.o: {rel}/loader.cpp {rel}/tozsamosc_systemowa.h {rel}/skroty_systemowe.generated.h\n\t$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@\n'
    extra=['podpis_paczki','loader','grafika','virtio_gpu']
    mk.write_text(rules)
    with mk.open('a') as f:
        f.write('\nOBJS := $(filter-out '+' '.join(n+'_blob.o' for n in embedded)+' '+' '.join(n+'.o' for n in extra)+',$(OBJS)) '+' '.join(f'{rel}/{n}_blob.o' for n in embedded)+' '+' '.join(f'{rel}/{n}.o' for n in extra)+'\n')
        f.write('\n.PHONY: integration-objects\nintegration-objects:\n\t@echo $(OBJS)\n')
    # Prerequisites are expanded while reading the original Makefile. Supply
    # the complete replacement list on the command line so the original blob
    # recipes cannot rebuild (and overwrite) historical application binaries.
    objects=subprocess.check_output(base+['--no-print-directory','-s','integration-objects'],cwd=ROOT,text=True).strip()
    # Command-line KERNEL/ISO/ISO_DIR take precedence over existing defaults.
    run(base+['-o','ustawienia_tmp.o','-o','ustawienia_blob.o','OBJS='+objects,f'KERNEL={rel}/system_operacyjny.bin',f'ISO={rel}/BursztynOS-etap2b.iso',f'ISO_DIR={rel}/isodir','iso'],env=dict(os.environ,BURSZTYN_SETTINGS_BINARY=str(out/'ustawienia.bin')))
    for n in ('ustawienia','shell','ekran'):
        if not (out/(n+'.elf')).exists():shutil.copy2(ROOT/(n+'.elf'),out/(n+'.elf'))
    (out/'integration.json').write_text(json.dumps({'diagnostic':a.diagnostic,'wm_exit_seconds':180 if a.diagnostic else None,'unchanged_display_manifest':True},indent=2)+'\n')
if __name__=='__main__':main()
