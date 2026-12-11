#!/usr/bin/env python3
"""Separate diagnostic ISO: ordinary Ring 3 IPC probe and pre-mutation save failure.

No production object or ISO is replaced. Never enables a runtime fault interface.
Run only when no other build or QEMU session is active.
"""
import argparse
import json
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / '.stage2b-build/diagnostic'


def main():
    global OUT
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--out',type=Path,default=OUT)
    ap.add_argument('--developers-fixtures',action='store_true')
    ap.add_argument('--normal-writes',action='store_true')
    ap.add_argument('--no-wm',action='store_true')
    ap.add_argument('--manual-matrix',action='store_true')
    ap.add_argument('--source-tree',type=Path,default=ROOT/'.stage2b-build/isodir')
    args=ap.parse_args()
    OUT=args.out.resolve()
    assert OUT.is_relative_to(ROOT/'.stage2b-build')
    available = int(next(line.split()[1] for line in Path('/proc/meminfo').read_text().splitlines() if line.startswith('MemAvailable:'))) * 1024
    assert available > 3*1024**3 and shutil.disk_usage(ROOT).free > 1024**3
    OUT.mkdir(parents=True, exist_ok=False)
    source = (ROOT/'jadro/rdzen/kernel.cpp').read_text()
    insertion = '''
    // Tylko ten diagnostyczny ELF; zwykla paczka PZB 4, bez system_config.
    ModulMB2 probe{};
    if(znajdz_modul_mb2(g_multiboot_info_ptr,"stage2b-notifications",&probe) &&
       tekst_rowny(probe.cmdline,"stage2b-notifications") && probe.rozmiar<=512*1024) {
        static const char manifest[]="nazwa = \\"Testpowiadomien\\"\\npoziom_zaufania = 4\\nplik_startowy = \\"probe.bur\\"\\nuprawnienia = [\\"okna\\"]\\n";
        (void)zapewnij_katalog("/programy");
        (void)zapewnij_katalog("/programy/testpowiadomien.cebula");
        (void)instaluj_paczke("/programy/testpowiadomien.cebula/opis.aplikacji",manifest,
          "/programy/testpowiadomien.cebula/probe.bur",
          reinterpret_cast<const uint8_t*>(uintptr_t(probe.start)),
          reinterpret_cast<const uint8_t*>(uintptr_t(probe.koniec)));
    }
'''
    # Distinct ordinary packages are necessary: the native loader intentionally
    # refuses a second instance of the same executable path. No new privileges.
    insertion += r'''
    for(unsigned i=1;probe.rozmiar && probe.rozmiar<=512*1024 && i<=8;++i) {
        char dir[]="/programy/testpowiadomien1.cebula";
        char description[]="/programy/testpowiadomien1.cebula/opis.aplikacji";
        char executable[]="/programy/testpowiadomien1.cebula/probe.bur";
        dir[25]=description[25]=executable[25]=char('0'+i);
        static const char manifest[]="nazwa = \"Probe\"\npoziom_zaufania = 4\nplik_startowy = \"probe.bur\"\nuprawnienia = [\"okna\"]\n";
        (void)zapewnij_katalog(dir);
        (void)instaluj_paczke(description,manifest,executable,
          reinterpret_cast<const uint8_t*>(uintptr_t(probe.start)),
          reinterpret_cast<const uint8_t*>(uintptr_t(probe.koniec)));
    }
'''
    insertion += r'''
    ModulMB2 no_gui{};
    if(znajdz_modul_mb2(g_multiboot_info_ptr,"stage2b-no-gui",&no_gui) &&
       tekst_rowny(no_gui.cmdline,"stage2b-no-gui") && no_gui.rozmiar<=512*1024) {
        static const char manifest[]="nazwa = \"Testbezgui\"\npoziom_zaufania = 4\nplik_startowy = \"probe.bur\"\nuprawnienia = []\n";
        (void)zapewnij_katalog("/programy/testbezgui.cebula");
        (void)instaluj_paczke("/programy/testbezgui.cebula/opis.aplikacji",manifest,
          "/programy/testbezgui.cebula/probe.bur",
          reinterpret_cast<const uint8_t*>(uintptr_t(no_gui.start)),
          reinterpret_cast<const uint8_t*>(uintptr_t(no_gui.koniec)));
    }
'''
    needle = 'void instaluj_wbudowane_programy() {'
    assert source.count(needle) == 1
    source=source.replace(needle, needle+insertion)
    if args.no_wm:
        launch='"/menedzer_okien.bur",\n            PZB_USLUGI,\n            PRAWA_MENEDZERA_OKIEN,'
        assert source.count(launch)==1
        source=source.replace(launch,'"/programy/ustawienia.cebula/ustawienia.bur",\n            PZB_ZAUFANE,\n            PRAWO_GUI | PRAWO_PLIKI_CZYTAJ | PRAWO_PLIKI_ZAPISZ | PRAWO_SYSTEM_CONFIG,')
    if args.developers_fixtures:
        # Finite, timed live-RAM fixtures in this diagnostic translation unit only.
        # No IPC command, app privilege, production code path or distributed names.
        fixture=r'''
static void stage2b_developers_fixture() {
    static uint64_t start=0;
    static unsigned previous=~0U;
    const uint64_t now=czas_monotoniczny_ns();
    if(!start)start=now;
    unsigned phase=unsigned((now-start)/75000000000ULL);if(phase>5)phase=5;
    if(phase==previous)return;previous=phase;
    const char* path="/dane/programisci/programisci.txt";
    const char* text=phase==0?"Łucja Żółć\nJan Maria Kowalski-Nowak\nAnna Wiśniewska\n":
                     phase==1?"Zofia Świątek\nPiotr Jan Nowak-Zieliński\n":phase==4?"\xC0\xAF\n":"";
    static char large[65537];
    if(phase==3)(void)usun_twor(path);
    else {
        uint32_t size=0;while(text[size])++size;
        if(phase==5){for(auto& c:large)c='X';text=large;size=sizeof(large);}
        if(!zapisz_plik_od_nowa(path,text,size))wypisz_log("[STAGE2B-DEVELOPERS] fixture write FAILED");
    }
    const char* labels[]={"[STAGE2B-DEVELOPERS] phase=0","[STAGE2B-DEVELOPERS] phase=1","[STAGE2B-DEVELOPERS] phase=2","[STAGE2B-DEVELOPERS] phase=3","[STAGE2B-DEVELOPERS] phase=4","[STAGE2B-DEVELOPERS] phase=5"};
    wypisz_log(labels[phase]);
}
'''
        source=source.replace(needle,fixture+'\n'+needle)
        source=source.replace('            grafika_obsluz_bezczynnosc();','            stage2b_developers_fixture();\n            grafika_obsluz_bezczynnosc();')
    (OUT/'kernel.cpp').write_text(source)
    recipes = '''
.stage2b-build/diagnostic/kernel.o: .stage2b-build/diagnostic/kernel.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -Ijadro/rdzen -c $< -o $@
.stage2b-build/diagnostic/syscalls.o: jadro/bws/syscalls.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -DBURSZTYN_DIAG_SETTINGS_WRITE_FAIL=1 -c $< -o $@
.stage2b-build/diagnostic/system_operacyjny.bin: $(filter-out kernel.o syscalls.o,$(OBJS)) .stage2b-build/diagnostic/kernel.o .stage2b-build/diagnostic/syscalls.o
	$(CXX) $(KERNEL_LDFLAGS) -o $@ $^ -lgcc
.stage2b-build/diagnostic/probe.o: testy/native_powiadomienia.cpp
	$(CXX) $(RING3_FLAGS) -Os -c $< -o $@
.stage2b-build/diagnostic/probe.bin: .stage2b-build/diagnostic/probe.o bursztyn_gui.o
	$(LD) --gc-sections -T $(call bur_linker,$(USTAWIENIA_LINKER)) $(RING3_LDFLAGS) $^ -o .stage2b-build/diagnostic/probe.elf
	$(BUR_CONVERT) .stage2b-build/diagnostic/probe.elf $@
'''
    recipes += """
.stage2b-build/diagnostic/no-gui.o: testy/native_powiadomienia_no_gui.cpp
	$(CXX) $(RING3_FLAGS) -Os -c $< -o $@
.stage2b-build/diagnostic/no-gui.bin: .stage2b-build/diagnostic/no-gui.o bursztyn_gui.o
	$(LD) --gc-sections -T $(call bur_linker,$(USTAWIENIA_LINKER)) $(RING3_LDFLAGS) $^ -o .stage2b-build/diagnostic/no-gui.elf
	$(BUR_CONVERT) .stage2b-build/diagnostic/no-gui.elf $@
"""
    recipes=recipes.replace('.stage2b-build/diagnostic',str(OUT.relative_to(ROOT)))
    if args.normal_writes:recipes=recipes.replace(' -DBURSZTYN_DIAG_SETTINGS_WRITE_FAIL=1','')
    if args.manual_matrix:
        recipes=recipes.replace('$(CXX) $(RING3_FLAGS) -Os -c $< -o $@','$(CXX) $(RING3_FLAGS) -DBURSZTYN_DIAG_MANUAL_MATRIX=1 -Os -c $< -o $@',1)
    (OUT/'diagnostic.mk').write_text(recipes)
    subprocess.run(['make','-j1','CXX=g++-13','CC=gcc-13','-f','Makefile','-f',str(OUT/'diagnostic.mk'),
                    str(OUT.relative_to(ROOT)/'system_operacyjny.bin'),str(OUT.relative_to(ROOT)/'probe.bin'),str(OUT.relative_to(ROOT)/'no-gui.bin')], cwd=ROOT, check=True)
    tree = OUT/'isodir'
    shutil.copytree(args.source_tree, tree)
    subprocess.run(['python3','narzedzia/package_release_kernel.py',str(OUT/'system_operacyjny.bin'),str(tree/'boot/system_operacyjny.bin'),'objcopy'],cwd=ROOT,check=True)
    shutil.copy2(OUT/'probe.bin',tree/'boot/stage2b-probe.bur')
    for elf in ['ustawienia.elf','menedzer_okien.elf','shell.elf']:
        shutil.copy2(ROOT/elf,OUT/elf)
    shutil.copy2(OUT/'no-gui.bin',tree/'boot/stage2b-no-gui.bur')
    cfg=tree/'boot/grub/grub.cfg'
    cfg.write_text(cfg.read_text().replace('    boot','    module2 /boot/stage2b-probe.bur stage2b-notifications\n    module2 /boot/stage2b-no-gui.bur stage2b-no-gui\n    boot'))
    subprocess.run(['grub-mkrescue','-o',str(OUT/'diagnostic.iso'),str(tree)],check=True)
    (OUT/'diagnostic.json').write_text(json.dumps(dict(pre_mutation_write_failure=not args.normal_writes,no_window_manager=args.no_wm,manual_matrix=args.manual_matrix,developers_fixtures=args.developers_fixtures,ordinary_probe_pzb=4,rights=['okna']),indent=2)+'\n')


if __name__ == '__main__':
    main()
