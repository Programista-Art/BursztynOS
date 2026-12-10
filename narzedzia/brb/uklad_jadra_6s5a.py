#!/usr/bin/env python3
"""Faza 6-S.5a (akceptacja natywna): uklad struktur jadra dla adaptera sesji (gdb -batch na DWARF + nm), bez zgadywania.

Uzycie: uklad_jadra_6s5a.py ELF WYJSCIE.json
Zwraca: adresy symboli (tablica_procesow, g_rejestr_przestrzeni, mapa_bitowa, mapa_dostepnosci, kopia_natywna),
rozmiar i przesuniecia proces_t, rozmiar map PMM, rozmiar rejestru VMM, uklad KontraktV1/Zakres.
"""
import json
import re
import subprocess
import sys

WYRAZENIA = {
    'proces_rozmiar': 'sizeof(proces_t)',
    'off_stan': '(long)&((proces_t*)0)->stan',
    'off_przestrzen': '(long)&((proces_t*)0)->przestrzen_adresowa',
    'off_cr3': '(long)&((proces_t*)0)->cr3',
    'maks_procesow': 'sizeof(tablica_procesow)/sizeof(tablica_procesow[0])',
    'k_rozmiar': 'sizeof(KontraktPamieci::KontraktV1)',
    'z_rozmiar': 'sizeof(KontraktPamieci::Zakres)',
}
# Przesuniecia pol (gdb ptype /o - parser wyrazen gdb nie przyjmuje rzutowan na nazwy kwalifikowane)
POLA = {'KontraktPamieci::KontraktV1': {'cr3_rozruchu': 'k_off_cr3_rozruchu', 'liczba_zakresow': 'k_off_liczba',
                                        'zakresy': 'k_off_zakresy'},
        'KontraktPamieci::Zakres': {'poczatek': 'z_off_poczatek', 'dlugosc': 'z_off_dlugosc', 'rodzaj': 'z_off_rodzaj',
                                    'czas_zycia': 'z_off_zycie'}}
SYMBOLE = {'tablica_procesow': r'^tablica_procesow$', 'g_rejestr_przestrzeni': r'(^|::)g_rejestr_przestrzeni$',
           'mapa_bitowa': r'(^|::)mapa_bitowa$', 'mapa_dostepnosci': r'(^|::)mapa_dostepnosci$', 'kopia_natywna': r'::kopia_natywna$'}
# 6-S.5a-AUD: symbole migawki offline (opcjonalne - brak nie zmienia kodu wyjscia narzedzia historycznego; 'braki_aud')
SYMBOLE_AUD = {'zakresy_hhdm': r'(^|::)zakresy_hhdm$', 'wylaczenia_hhdm': r'(^|::)wylaczenia_hhdm$',
               'liczba_zakresow_hhdm': r'(^|::)liczba_zakresow_hhdm$', 'liczba_wylaczen_hhdm': r'(^|::)liczba_wylaczen_hhdm$',
               'zakresy_hhdm_przepelnione': r'(^|::)zakresy_hhdm_przepelnione$', 'globalny_tss': r'^globalny_tss$',
               'tablica_idt': r'^tablica_idt$', 'g_stosy_awaryjne': r'(^|::)g_stosy_awaryjne$'}


def main():
    elf, wyj = sys.argv[1], sys.argv[2]
    pol = ['gdb', '-nx', '-batch', elf]
    for k, e in WYRAZENIA.items():
        pol += ['-ex', f'printf "{k}=%ld\\n", {e}']
    for t in POLA:
        pol += ['-ex', f'echo TYP {t}\\n', '-ex', f"ptype /o '{t}'"]
    out = subprocess.run(pol, capture_output=True, text=True, timeout=600)
    w = {k: int(v) for k, v in re.findall(r'^(\w+)=(-?\d+)$', out.stdout, re.M)}
    for blok in out.stdout.split('TYP ')[1:]:
        t = blok.split('\n', 1)[0].strip()
        for pole, klucz in POLA.get(t, {}).items():
            m = re.search(r'/\*\s+(\d+)\s+\|\s+\d+\s+\*/\s+[^;]*\b' + pole + r'\b', blok)
            if m:
                w[klucz] = int(m[1])
            if pole == 'zakresy':
                m = re.search(r'\bzakresy\[(\d+)\];', blok)
                if m:
                    w['k_maks'] = int(m[1])
    nm = subprocess.run(['x86_64-linux-gnu-nm', '-C', '-S', elf], capture_output=True, text=True, check=True).stdout
    sym, rozm = {}, {}
    brak = []
    for k, wz in SYMBOLE.items():
        traf = [(int(l[:16], 16), int(l[17:33], 16), l[36:]) for l in nm.splitlines() if len(l) > 36 and re.search(wz, l[36:])]
        if len(traf) != 1:
            brak.append(f'symbol {k}: {len(traf)} dopasowan')
        else:
            sym[k], rozm[k] = traf[0][0], traf[0][1]
    w['mapa_rozmiar'], w['mapa_dostepnosci_rozmiar'] = rozm.get('mapa_bitowa'), rozm.get('mapa_dostepnosci')
    if rozm.get('g_rejestr_przestrzeni'):
        w['vmm_maks'] = (rozm['g_rejestr_przestrzeni'] - 8) // 8   # Rejestr<N>: uint64_t* wpisy[N]; size_t liczba
    brak += [k for k in list(WYRAZENIA) + ['vmm_maks', 'mapa_rozmiar', 'k_off_cr3_rozruchu', 'k_off_liczba', 'k_off_zakresy',
                                          'k_maks', 'z_off_poczatek', 'z_off_dlugosc', 'z_off_rodzaj', 'z_off_zycie'] if w.get(k) is None]
    if rozm.get('kopia_natywna') != w.get('k_rozmiar'):
        brak.append('rozmiar kopia_natywna != sizeof(KontraktV1)')
    u = {k: w.get(k) for k in ('proces_rozmiar', 'off_stan', 'off_przestrzen', 'off_cr3', 'maks_procesow', 'mapa_rozmiar', 'vmm_maks')}
    u['symbole'] = sym
    u['kontrakt'] = {'rozmiar': w.get('k_rozmiar'), 'off_cr3_rozruchu': w.get('k_off_cr3_rozruchu'), 'off_liczba': w.get('k_off_liczba'),
                     'off_zakresy': w.get('k_off_zakresy'), 'maks': w.get('k_maks'), 'zakres_rozmiar': w.get('z_rozmiar'),
                     'z_off_poczatek': w.get('z_off_poczatek'), 'z_off_dlugosc': w.get('z_off_dlugosc'),
                     'z_off_rodzaj': w.get('z_off_rodzaj'), 'z_off_zycie': w.get('z_off_zycie')}
    if w.get('mapa_rozmiar') != w.get('mapa_dostepnosci_rozmiar'):
        brak.append('rozne rozmiary map PMM')
    braki_aud = []
    for k, wz in SYMBOLE_AUD.items():
        traf = [(int(l[:16], 16), int(l[17:33], 16)) for l in nm.splitlines() if len(l) > 36 and re.search(wz, l[36:])]
        if len(traf) != 1:
            braki_aud.append(f'symbol {k}: {len(traf)} dopasowan')
        else:
            sym[k], rozm[k] = traf[0]
    u['hhdm_maks_zakresow'] = rozm['zakresy_hhdm'] // 16 if 'zakresy_hhdm' in rozm else None
    u['hhdm_maks_wylaczen'] = rozm['wylaczenia_hhdm'] // 16 if 'wylaczenia_hhdm' in rozm else None
    u['stosy_awaryjne_rozmiar'] = rozm.get('g_stosy_awaryjne')
    u['braki_aud'] = braki_aud
    u['braki'] = brak
    u['gdb_stderr'] = out.stderr[-2000:]
    json.dump(u, open(wyj, 'w'), indent=1)
    print(json.dumps({k: v for k, v in u.items() if k != 'gdb_stderr'}, indent=1))
    return 1 if brak else 0


if __name__ == '__main__':
    sys.exit(main())
