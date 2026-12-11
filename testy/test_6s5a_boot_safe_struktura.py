#!/usr/bin/env python3
"""Faza 6-S.5a-BOOT-SAFE: niezmienniki STRUKTURALNE integracji (kod niewykonywalny na hoscie: vmm.cpp / kernel.cpp).

Logika etapow i publikacji jest testowana wykonawczo (test_6s5a_boot_safe_host.cpp: VmmInicjalizacja::inicjalizuj);
tu sprawdzamy wylacznie, ze kod jadra rzeczywiscie z niej korzysta i nie ma obejsc:
  S1 jedyny wywolujacy InicjalizujVMM (kernel.cpp) sprawdza wynik i zatrzymuje start; wynik [[nodiscard]];
  S2 sciezka zatrzymania bez grafiki / sterty / diag / HHDM (tylko cli, serial_wypisz, hlt);
  S3 publikacja gotowosci VMM i HHDM dla PMM wystepuje dokladnie raz, wylacznie w OpsInicjalizacjiVmm;
  S4 InicjalizujVMM deleguje do VmmInicjalizacja::inicjalizuj z KERNEL_MAX_END_ALLOWED i MAKS_PT_OKNA_OBRAZU;
     pula PT okna wymiarowana ta sama funkcja, ktora sprawdza plan (static_assert == 8);
  S5 zerowanie przez HHDM przy zwalnianiu wylacznie po decyzji kontraktu (pmm.cpp);
  S6 zwalnianie tablic stron i ramek kodu w vmm.cpp liczy sukces tylko dla WynikZwolnieniaRamki::ZWOLNIONA;
  S7 HHDM (okno 0xFFFF8000...) nie moze byc nadpisane ani odmapowane przez API mapowan jadra.
Uzycie: test_6s5a_boot_safe_struktura.py [KATALOG_ZRODEL]. Kod 0 = PASS.
"""
import pathlib
import re
import sys

R = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path(__file__).resolve().parents[1]
ok = bledy = 0


def sprawdz(w, opis):
    global ok, bledy
    if w:
        ok += 1
        print(f'PASS {opis}')
    else:
        bledy += 1
        print(f'FAIL {opis}')


def bez_komentarzy(t):
    t = re.sub(r'/\*.*?\*/', '', t, flags=re.S)
    return re.sub(r'//[^\n]*', '', t)


def cialo(t, naglowek):
    i = t.find(naglowek)
    if i < 0:
        return ''
    j = t.find('{', i)
    g = 0
    for k in range(j, len(t)):
        g += {'{': 1, '}': -1}.get(t[k], 0)
        if g == 0:
            return t[j:k + 1]
    return ''


kernel = bez_komentarzy((R / 'jadro/rdzen/kernel.cpp').read_text())
vmm = bez_komentarzy((R / 'jadro/mm/vmm.cpp').read_text())
pmm = bez_komentarzy((R / 'jadro/mm/pmm.cpp').read_text())
pamiec = bez_komentarzy((R / 'jadro/mm/pamiec.h').read_text())

# S1
wywolania = []
for p in sorted((R / 'jadro').rglob('*.[ch]*')) + sorted((R / 'sterowniki').rglob('*.[ch]*')):
    if p.suffix not in ('.cpp', '.h', '.hpp', '.inc'):
        continue
    t = bez_komentarzy(p.read_text(errors='replace'))
    for m in re.finditer(r'\bInicjalizujVMM\s*\(\s*\)', t):
        wywolania.append((p.relative_to(R).as_posix(), t[max(0, m.start() - 80):m.end() + 10]))
uzycia = [w for w in wywolania if not re.search(r'Wynik\s+InicjalizujVMM\s*\(\s*\)\s*[;{]', w[1])]
sprawdz(len(uzycia) == 1 and uzycia[0][0] == 'jadro/rdzen/kernel.cpp', f'S1 jedyny wywolujacy InicjalizujVMM: {[u[0] for u in uzycia]}')
sprawdz(bool(re.search(r'\[\[nodiscard\]\]\s*VmmInicjalizacja::Wynik\s+InicjalizujVMM\s*\(\s*\)\s*;', pamiec)),
        'S1b deklaracja [[nodiscard]] z wynikiem etapu')
sprawdz(bool(re.search(r'const\s+VmmInicjalizacja::Wynik\s+(\w+)\s*=\s*InicjalizujVMM\s*\(\s*\)\s*;\s*'
                       r'if\s*\(\s*\1\.etap\s*!=\s*VmmInicjalizacja::Etap::OK\s*\)\s*\{\s*zatrzymaj_start_pamieci\s*\(\s*\1\s*\)\s*;',
                       kernel)), 'S1c kernel.cpp: etap != OK -> zatrzymaj_start_pamieci(wynik) bezposrednio po wywolaniu')
# S2
z = cialo(kernel, 'static void zatrzymaj_start_pamieci(')
wywolane = set(re.findall(r'\b([A-Za-z_]\w*)\s*\(', z)) - {'while', 'if', 'for', 'asm', 'volatile', 'static_cast', 'hex'}
sprawdz(bool(z) and '[[noreturn]]' in kernel[max(0, kernel.find('static void zatrzymaj_start_pamieci(') - 40):
                                             kernel.find('static void zatrzymaj_start_pamieci(')]
        and wywolane <= {'serial_wypisz', 'opis_etapu'} and re.search(r'while\s*\(\s*true\s*\)\s*asm\s+volatile\s*\(\s*"cli; hlt"', z)
        and -1 < z.find('"cli"') < z.find('serial_wypisz'),
        f'S2 zatrzymanie: [[noreturn]], cli przed logiem, tylko serial_wypisz/opis_etapu, petla cli;hlt (wywolane: {sorted(wywolane)})')
# S3
ops = cialo(vmm, 'struct OpsInicjalizacjiVmm')
sprawdz(len(re.findall(r'\bvmm_zainicjalizowany\s*=\s*true\b', vmm)) == 1 and
        re.search(r'\bvmm_zainicjalizowany\s*=\s*true\b', cialo(ops, 'void publikuj_gotowosc(')) is not None,
        'S3 vmm_zainicjalizowany = true wylacznie w OpsInicjalizacjiVmm::publikuj_gotowosc')
pub = []
for p in sorted((R / 'jadro').rglob('*.cpp')):
    t = bez_komentarzy(p.read_text(errors='replace'))
    pub += [p.relative_to(R).as_posix()] * len(re.findall(r'\bPmmUstawDirectMapAktywny\s*\(\s*\)\s*;', t))
sprawdz(pub == ['jadro/mm/vmm.cpp'] and 'PmmUstawDirectMapAktywny()' in cialo(ops, 'void publikuj_hhdm_pmm('),
        f'S3b publikacja HHDM dla PMM tylko w publikuj_hhdm_pmm (wywolania: {pub})')
sprawdz(len(re.findall(r'(?<!uint64_t\* )\bbazowe_pml4_jadra\s*=(?!=)', vmm)) == 1 and 'bazowe_pml4_jadra = pml4_hhdm' in ops,
        'S3c bazowe_pml4_jadra ustawiane tylko przy publikacji')
# S4
ini = cialo(vmm, 'VmmInicjalizacja::Wynik InicjalizujVMM() {')
sprawdz(re.search(r'return\s+VmmInicjalizacja::inicjalizuj\s*\(\s*o\s*,\s*KERNEL_MAX_END_ALLOWED\s*,\s*MAKS_PT_OKNA_OBRAZU\s*\)', ini)
        is not None and 'BlokadaVMM' in ini, 'S4 InicjalizujVMM -> VmmInicjalizacja::inicjalizuj(granica, pula) pod BlokadaVMM')
sprawdz(re.search(r'MAKS_PT_OKNA_OBRAZU\s*=\s*VmmInicjalizacja::maks_pt_okna_dla_granicy\s*\(\s*KERNEL_MAX_END_ALLOWED\s*\)', vmm)
        is not None and re.search(r'static_assert\s*\(\s*MAKS_PT_OKNA_OBRAZU\s*==\s*8', vmm) is not None and
        re.search(r'st_pt_okna_obrazu\s*\[\s*MAKS_PT_OKNA_OBRAZU\s*\]\s*\[\s*512\s*\]', vmm) is not None,
        'S4b pula PT okna = maks_pt_okna_dla_granicy(KERNEL_MAX_END_ALLOWED) == 8 (bez cichego powiekszenia)')
sprawdz(re.search(r'waliduj_hhdm\s*\(\s*st_pml4\s*,\s*statyczna_tabela_z_pa\s*,\s*PmmRejestrHhdm\s*\(\s*\)', ops) is not None and
        re.search(r'waliduj_okno_obrazu\s*\(\s*st_pml4\s*,\s*statyczna_tabela_z_pa', ops) is not None,
        'S4c walidacja na tablicach statycznych wobec rejestru PMM')
# S5
zer = [m.start() for m in re.finditer(r'\bzeruj_przez_hhdm\s*\(', pmm)]
fz = cialo(pmm, 'WynikZwolnieniaRamki PmmZwolnijRamke(uint64_t adres)')
fc = cialo(pmm, 'WynikZwolnieniaRamki PmmZwolnijCiagleRamki(uint64_t adres, uint64_t liczba_ramek)')
def po_decyzji(f):
    d = f.find('decyzja_sanityzacji(')
    z_ = f.find('zeruj_przez_hhdm(')
    w = f.find('ustaw_ramke_wolna(')
    return -1 < d < z_ < w
sprawdz(len(zer) == 3 and po_decyzji(fz) and po_decyzji(fc) and 'BAZA_MAPOWANIA_FIZYCZNEGO + adres' in cialo(pmm, 'void zeruj_przez_hhdm('),
        'S5 zerowanie przez HHDM tylko w PmmZwolnij*, po decyzji kontraktu, przed oznaczeniem ramki jako wolnej')
# S6
zt = cialo(vmm, 'zwolnij_ramke_tablicy(')
sprawdz('PmmZwolnijRamke(' in zt and 'ZWOLNIONA' in zt and re.search(r'\bZwolnijRamke\s*\(', zt.replace('PmmZwolnijRamke', '')) is None,
        'S6 zwolnij_ramke_tablicy: licznik tylko dla ZWOLNIONA')
zk = cialo(vmm, 'bool VmmZwolnijRamkeKodu(')
# BOOT-SAFE-R (R-A1): zwrot do PMM delegowany do zwolnij_odpieczetowana_ramke_kodu (sukces tylko dla ZWOLNIONA, ramka
# nieprzyjeta -> kwarantanna strefy kodu). Sprawdzane: delegacja i jedyny `return true` po Skutek::ZWOLNIONA.
zo = cialo(vmm, 'static bool zwolnij_odpieczetowana_ramke_kodu(')
sprawdz(re.search(r'return\s+zwolnij_odpieczetowana_ramke_kodu\s*\(\s*pa\s*\)\s*;', zk) is not None and
        'PmmZwolnijRamke(fiz)' in zo and zo.count('return true') == 1 and
        re.search(r'if\s*\(\s*s\s*==\s*WlasnoscRamek::Skutek::ZWOLNIONA\s*\)\s*return\s+true\s*;', zo) is not None and
        ('Stan::KWARANTANNA' in zo or 'RamkiKodu::kwarantanna_po_odmowie_pmm(g_ramki_kodu, fiz)' in zo),   # R2: przejscie w ramki_kodu.h
        'S6b VmmZwolnijRamkeKodu: sukces tylko dla ZWOLNIONA (R-A1: ramka nieprzyjeta -> kwarantanna)')
# S7
mw = cialo(vmm, 'mapuj_strone_wewnetrznie(')
od = cialo(vmm, 'VmmOdmapujStroneJadra(')
sprawdz('va_w_oknie_hhdm(' in mw and 'va_w_oknie_hhdm(' in od, 'S7 mapowanie/odmapowanie jadra odrzuca VA w oknie HHDM')
print(f'[BS-STRUKTURA] WYNIK: PASS={ok} FAIL={bledy}')
sys.exit(1 if bledy else 0)
