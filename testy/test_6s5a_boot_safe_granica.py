#!/usr/bin/env python3
"""Faza 6-S.5a-BOOT-SAFE (H2): jeden kontrakt granicy obrazu - generator skryptu linkera, asercje PRODUKCYJNEGO
jadro/arch/linker.ld na prawdziwym GNU ld (x86_64-linux-gnu-gcc-13) i integracja bramki po linkowaniu w Makefile.

Obiekt testowy: minimalny asembler spelniajacy wymagania linker.ld (naglowek .multiboot, _start w .text, tablice
boot.S wyrownane, stack_top) z .bss o regulowanym rozmiarze - __kernel_end ustawiany dokladnie na granicy / ponad nia.
Uzycie: test_6s5a_boot_safe_granica.py KATALOG_ROBOCZY. Kod 0 = wszystkie PASS.
"""
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys

REPO = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / 'narzedzia' / 'brb'))
sys.path.insert(0, str(REPO / 'narzedzia'))
import granica_obrazu_kvm3v4 as GR  # noqa: E402
import granica_obrazu_ld as GL  # noqa: E402

CC = os.environ.get('CC_JADRA', 'x86_64-linux-gnu-gcc-13')
LDFLAGS = ['-nostdlib', '-no-pie', '-static', '-Wl,-z,noexecstack', '-Wl,-z,max-page-size=0x1000',
           '-Wl,--build-id=none']
PAMIEC_H = REPO / 'jadro' / 'mm' / 'pamiec.h'
LINKER = REPO / 'jadro' / 'arch' / 'linker.ld'
ok = bledy = 0


def sprawdz(w, opis):
    global ok, bledy
    if w:
        ok += 1
        print(f'PASS {opis}')
    else:
        bledy += 1
        print(f'FAIL {opis}')


ASM = '''
    .section .multiboot, "a"
    .align 8
    .long 0xE85250D6, 0, 16, -(0xE85250D6 + 16)
    .section .text, "ax"
    .global _start
_start:
    hlt
    jmp _start
    .section .bss, "aw", @nobits
    .align 4096
    .global pml4_table, pdp_table, pd_table, stack_top
pml4_table: .skip 4096
pdp_table:  .skip 4096
pd_table:   .skip 4096
    .align 16
    .skip {bss}
stack_top:
'''


def main(rob):
    rob = pathlib.Path(rob)
    if rob.exists():
        shutil.rmtree(rob)
    rob.mkdir(parents=True)
    k = GR.limit_ze_zrodla(PAMIEC_H)
    LIM = k['limit']

    # ---------------------------------------------------------------- L1-L3: generator
    gen = rob / 'gen'
    sprawdz(GL.main([str(PAMIEC_H), str(gen / 'granica_obrazu.ld')]) == 0, 'L1 generator: kontrakt z pamiec.h -> kod 0')
    t = (gen / 'granica_obrazu.ld').read_text()
    sprawdz(f'__bursztyn_granica_ring3_base = {k["RING3_BASE"]:#x};' in t and
            f'__bursztyn_granica_straz_min = {k["KERNEL_RING3_GUARD_MIN"]:#x};' in t and
            '__bursztyn_granica_kernel_max_end = __bursztyn_granica_ring3_base - __bursztyn_granica_straz_min;' in t,
            f'L1b symbole = wartosci parsera bramki (RING3_BASE {k["RING3_BASE"]:#x}, straz {k["KERNEL_RING3_GUARD_MIN"]:#x}),'
            ' granica jako wyrazenie, nie stala')
    sprawdz(k['RING3_BASE'] == 0x1000000 and k['KERNEL_RING3_GUARD_MIN'] == 0x200000 and LIM == 0xE00000,
            'L1c kontrakt niezmieniony: RING3_BASE 16 MiB, margines 2 MiB, KERNEL_MAX_END_ALLOWED 14 MiB')
    lz = LINKER.read_text()
    bez_kom = re.sub(r'/\*.*?\*/', '', lz, flags=re.S)
    sprawdz(not re.search(r'0x0*(E|F)00000\b|0x0*1000000\b|RING3_BASE\s*-\s*0x', bez_kom, re.I) and
            'INCLUDE granica_obrazu.ld' in bez_kom,
            'L1d linker.ld: brak wpisanych stalych granicy (14/15/16 MiB), granica tylko z INCLUDE granica_obrazu.ld')
    gz = (REPO / 'narzedzia' / 'granica_obrazu_ld.py').read_text()
    sprawdz(not re.search(r'0x0*(E|F)00000|0x0*1000000|0x0*200000', gz, re.I), 'L1e generator bez wpisanych stalych')
    m0 = (gen / 'granica_obrazu.ld').stat().st_mtime_ns
    sprawdz(GL.main([str(PAMIEC_H), str(gen / 'granica_obrazu.ld')]) == 0 and (gen / 'granica_obrazu.ld').read_text() == t
            and (gen / 'granica_obrazu.ld').stat().st_mtime_ns >= m0, 'L2 ponowne wywolanie: tresc identyczna (make: stempel)')
    ph = PAMIEC_H.read_text()
    zly = rob / 'pamiec-zly.h'
    zly.write_text(ph.replace('KERNEL_MAX_END_ALLOWED == 0x00E00000ULL', 'KERNEL_MAX_END_ALLOWED == 0x00F00000ULL'))
    zle = rob / 'gen-zly' / 'granica_obrazu.ld'
    sprawdz(GL.main([str(zly), str(zle)]) == 2 and not zle.exists(),
            'L3 niespojny pamiec.h (static_assert != wyrazenie) -> kod 2, plik NIE powstaje (budowa przerwana)')
    zle.parent.mkdir(parents=True, exist_ok=True)
    zle.write_text('STARY\n')
    sprawdz(GL.main([str(zly), str(zle)]) == 2 and zle.read_text() == 'STARY\n',
            'L3b blad kontraktu nie nadpisuje istniejacego pliku czesciowa trescia')

    # ---------------------------------------------------------------- L4-L8: GNU ld + produkcyjny linker.ld
    def linkuj(bss, katalog_gen=gen, nazwa='k'):
        s = rob / f'{nazwa}-{bss:x}.S'
        s.write_text(ASM.format(bss=bss))
        o = s.with_suffix('.o')
        e = s.with_suffix('.elf')
        r = subprocess.run([CC, '-c', str(s), '-o', str(o)], capture_output=True, text=True)
        if r.returncode:
            raise RuntimeError('asembler: ' + r.stderr)
        r = subprocess.run([CC, '-T', str(LINKER), f'-Wl,-L,{katalog_gen}', *LDFLAGS, '-o', str(e), str(o)],
                           capture_output=True, text=True)
        return r, e

    def koniec(e):
        out = subprocess.run(['nm', str(e)], capture_output=True, text=True, check=True).stdout
        return int(next(x.split()[0] for x in out.splitlines() if x.endswith(' __kernel_end')), 16)

    r, e = linkuj(0x1000)
    sprawdz(r.returncode == 0, f'L4a obraz maly linkuje sie ({r.stderr.strip()[:200]})')
    bss = 0x1000 + (LIM - koniec(e))
    r, e = linkuj(bss)
    sprawdz(r.returncode == 0 and koniec(e) == LIM,
            f'L4 __kernel_end == KERNEL_MAX_END_ALLOWED ({LIM:#x}) -> ld OK ({r.stderr.strip()[:200]})')
    w = GR.sprawdz(e.read_bytes(), k)
    sprawdz(w['werdykt'] == 'PASS' and w['margines_b'] == 0, 'L4b bramka po linkowaniu (PT_LOAD z BSS): PASS, margines 0')
    for d, opis in ((1, '+1 bajt BSS'), (0x1000, '+1 strona BSS'), (0x200000, '+2 MiB BSS')):
        r, _ = linkuj(bss + d)
        sprawdz(r.returncode != 0 and '__kernel_end przekracza KERNEL_MAX_END_ALLOWED' in r.stderr,
                f'L5 {opis} -> ld odmawia z asercja kanoniczna')
    # Dawna asercja 15 MiB: obraz miedzy 14 a 15 MiB (przypadek v3, 0xE4B000) jest teraz odrzucany juz przez ld.
    r, _ = linkuj(bss + 0x4B000)
    sprawdz(r.returncode != 0, 'L5b obraz 0xE4B000 (przypadek KVM-3 v3, dawniej przepuszczany przez asercje 15 MiB) -> ld odmawia')
    # Recznie zmieniony plik granicy (np. podniesiona granica bez zmiany kontraktu) -> asercja spojnosci.
    gen2 = rob / 'gen-reczny'
    gen2.mkdir()
    (gen2 / 'granica_obrazu.ld').write_text(t.replace(
        '__bursztyn_granica_kernel_max_end = __bursztyn_granica_ring3_base - __bursztyn_granica_straz_min;',
        '__bursztyn_granica_kernel_max_end = 0xF00000;'))
    r, _ = linkuj(bss, gen2, 'r')
    sprawdz(r.returncode != 0 and 'granica_obrazu.ld niespojny' in r.stderr, 'L6 recznie podniesiona granica -> ld odmawia (spojnosc)')
    # Margines Ring 3 zmniejszony w pamiec.h (spojnie z static_assert) -> generator przyjmuje, ld odmawia (minimum 2 MiB).
    ph1 = (ph.replace('KERNEL_RING3_GUARD_MIN     = 0x0000000000200000ULL', 'KERNEL_RING3_GUARD_MIN     = 0x0000000000100000ULL')
             .replace('KERNEL_MAX_END_ALLOWED == 0x00E00000ULL', 'KERNEL_MAX_END_ALLOWED == 0x00F00000ULL'))
    p1 = rob / 'pamiec-straz1.h'
    p1.write_text(ph1)
    gen3 = rob / 'gen-straz1'
    kod = GL.main([str(p1), str(gen3 / 'granica_obrazu.ld')])
    r, _ = linkuj(bss, gen3, 's')
    sprawdz(kod == 0 and r.returncode != 0 and 'KERNEL_RING3_GUARD_MIN ponizej 2 MiB' in r.stderr,
            'L7 margines Ring 3 1 MiB -> ld odmawia (ochrona Ring 3 nie moze byc zmniejszona)')
    # Brak wygenerowanego pliku -> brak cichego powrotu do starej granicy.
    r, _ = linkuj(bss, rob / 'brak', 'b')
    sprawdz(r.returncode != 0 and 'granica_obrazu.ld' in r.stderr, 'L8 brak granica_obrazu.ld -> ld odmawia (bez domyslnej granicy)')

    # ---------------------------------------------------------------- L9: Makefile (make -n, bez budowania)
    env = dict(os.environ, LC_ALL='C')
    r = subprocess.run(['make', '-n', '-W', 'jadro/mm/pamiec.h', 'system_operacyjny.bin'], cwd=REPO, capture_output=True,
                       text=True, env=env)
    o = r.stdout
    i_gen = o.find('granica_obrazu_ld.py jadro/mm/pamiec.h')
    i_link = o.find('-o system_operacyjny.bin.tmp')
    i_bram = o.find('granica_obrazu_kvm3v4.py system_operacyjny.bin.tmp')
    i_mv = o.find('mv -f system_operacyjny.bin.tmp system_operacyjny.bin')
    sprawdz(r.returncode == 0 and -1 < i_gen < i_link < i_bram < i_mv,
            'L9 zmiana pamiec.h -> make: generator, link do .tmp, bramka PT_LOAD, dopiero potem mv (bez obrazu przy FAIL)')
    sprawdz('-Wl,-L,.granica-obrazu' in o[i_link - 400:i_link + 50] if i_link > 0 else False,
            'L9b link jadra z -L katalogu granicy (ten sam plik co asercje)')
    # L10: receptura bramki z `make -n` WYKONANA na obrazie dokladnym i za duzym (piaskownica z dowiazaniami narzedzi).
    def wykonaj_recepture(elf_bajty, nazwa):
        d = rob / f'receptura-{nazwa}'
        d.mkdir()
        for x in ('narzedzia', 'jadro'):
            (d / x).symlink_to(REPO / x)
        (d / '.granica-obrazu').mkdir()
        (d / 'system_operacyjny.bin.tmp').write_bytes(elf_bajty)
        linie = o[o.rfind('\n', 0, i_bram) + 1:o.find('\n', i_mv)]
        # Jak make: kazda linia logiczna (z kontynuacjami '\\') w osobnej powloce, stop na pierwszym kodzie != 0.
        logiczne, biez = [], ''
        for x in linie.split('\n'):
            biez += x + '\n'
            if not x.endswith('\\'):
                logiczne.append(biez)
                biez = ''
        wy, r2 = '', None
        for x in logiczne:
            r2 = subprocess.run(['sh', '-c', x], cwd=d, capture_output=True, text=True, env=env)
            wy += r2.stdout + r2.stderr
            if r2.returncode:
                break
        r2 = subprocess.CompletedProcess(r2.args, r2.returncode, wy, '')
        return r2, (d / 'system_operacyjny.bin').exists(), (d / 'system_operacyjny.bin.tmp').exists()
    if i_bram > 0 and i_mv > 0:
        r_ok, bin_ok, tmp_ok = wykonaj_recepture(e.read_bytes(), 'dokladny')
        sprawdz(r_ok.returncode == 0 and bin_ok and not tmp_ok, 'L10 receptura: obraz na granicy -> PASS, obraz przeniesiony')
        # Obraz za duzy nie przejdzie asercji ld z prawdziwa granica - linkujemy go z granica podniesiona o 1 MiB
        # (sam plik .ld), a bramka (kontrakt z pamiec.h) musi go odrzucic niezaleznie od linkera.
        gen4 = rob / 'gen-duza'
        gen4.mkdir()
        (gen4 / 'granica_obrazu.ld').write_text(t.replace('__bursztyn_granica_ring3_base = 0x1000000;',
                                                          '__bursztyn_granica_ring3_base = 0x1100000;'))
        r4, e4 = linkuj(bss + 0x1000, gen4, 'd')
        r_db, bin_db, tmp_db = wykonaj_recepture(e4.read_bytes(), 'za-duzy')
        sprawdz(r4.returncode == 0 and r_db.returncode != 0 and not bin_db and not tmp_db and
                'narusza kontrakt granicy' in r_db.stdout + r_db.stderr,
                'L10b receptura: obraz +1 strona (ld z inna granica) -> bramka FAIL, brak obrazu, .tmp usuniety')
    else:
        sprawdz(False, 'L10 receptura bramki nieznaleziona w make -n')
    iso = subprocess.run(['make', '-n', '-W', 'jadro/mm/pamiec.h', 'iso'], cwd=REPO, capture_output=True, text=True, env=env)
    j_bram = iso.stdout.find('granica_obrazu_kvm3v4.py system_operacyjny.bin.tmp')
    # Cel iso buduje jadro w osobnym drzewie tym samym Makefile (dev_workflow.py: make all, potem pakowanie).
    potok = open(os.path.join(REPO, 'narzedzia/brb/dev_workflow.py'), encoding='utf-8').read()
    j_all, j_iso = potok.find("'all'"), potok.find('zbuduj_iso_brb6.py')
    sprawdz(iso.returncode == 0 and (j_bram > -1 or 'dev_workflow.py buduj' in iso.stdout) and -1 < j_all < j_iso,
            'L9c ISO: jadro (z bramka granicy) budowane przed pakowaniem')
    (rob / 'wynik.json').write_text(json.dumps({'ok': ok, 'bledy': bledy, 'limit': LIM}, indent=1))
    print(f'[BS-GRANICA] WYNIK: PASS={ok} FAIL={bledy}')
    return 1 if bledy else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1] if len(sys.argv) > 1 else '.brb-build/6s5a-boot-safe/granica'))
