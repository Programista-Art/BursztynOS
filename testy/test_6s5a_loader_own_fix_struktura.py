#!/usr/bin/env python3
"""Faza 6-S.5a-LOADER-OWN-FIX (D-1): test strukturalny korekty wlasnosci przestrzeni na sciezkach bledow loadera.

Sprawdza w zrodlach PRODUKCYJNYCH (bez kompilacji), ze:
  L  loader uzywa sprawdzonego interfejsu VMM z jawnym wynikiem, brak hooka nie jest sukcesem, a wszystkie trzy
     sciezki sprzatania po utworzeniu przestrzeni ida przez wycofaj_proces_po_bledzie (rezerwacja wraca do puli
     wylacznie po wyniku 0),
  S  scheduler inicjalizuje rekord terminalny (RezerwacjaTerminalna::przejmij) PRZED publikacja KONCZACY, przy
     wylaczonych przerwaniach,
  W  zaden zapis PROCES_GOTOWY w scheduler.cpp nie dotyczy stanu ZABLOKOWANY(2) ani KONCZACY(6): budzenie tylko ze
     stanow ZABLOKOWANY_MYSZ/ZDARZENIE/KLAWIATURA (oraz inicjalizacja PID 0),
  R  reaper i zadanie zakonczenia nie wznawiaja rekordu terminalnego, wybor slotu wymaga PUSTY, a slot KONCZACY nie
     blokuje sciezki programu.
Uzycie: python3 -I testy/test_6s5a_loader_own_fix_struktura.py
"""
import pathlib
import re
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[1]
LOADER = (KORZEN / 'jadro/fs/loader.cpp').read_text()
SCHED = (KORZEN / 'jadro/bws/scheduler.cpp').read_text()
SPRZ = (KORZEN / 'jadro/bws/sprzatanie_procesu.h').read_text()
ZAK = (KORZEN / 'jadro/bws/zakonczenie_procesu.h').read_text()

wyniki = []


def sprawdz(nazwa, warunek):
    wyniki.append((nazwa, bool(warunek)))
    print(('PASS ' if warunek else 'FAIL ') + nazwa)


def bez_komentarzy(t):
    t = re.sub(r'/\*.*?\*/', '', t, flags=re.S)
    return re.sub(r'//[^\n]*', '', t)


def funkcja(zrodlo, naglowek):
    i = zrodlo.find(naglowek)
    if i < 0:
        return ''
    j = zrodlo.find('{', i)
    g, k = 0, j
    while k < len(zrodlo):
        if zrodlo[k] == '{':
            g += 1
        elif zrodlo[k] == '}':
            g -= 1
            if g == 0:
                return zrodlo[i:k + 1]
        k += 1
    return ''


L = bez_komentarzy(LOADER)
S = bez_komentarzy(SCHED)
H = bez_komentarzy(SPRZ)

# L: loader
sprawdz('L1 slaba deklaracja VmmZniszczPrzestrzenProcesuSprawdzona w loaderze',
        re.search(r'extern "C" int VmmZniszczPrzestrzenProcesuSprawdzona\(void\* pml4\)\s*__attribute__\(\(weak\)\);', L))
sprawdz('L2 loader nie wywoluje wrappera void ZniszczPrzestrzenAdresowaProcesu', 'ZniszczPrzestrzenAdresowaProcesu' not in L)
pos = funkcja(L, 'static int posprzataj_przestrzen_po_bledzie(')
sprawdz('L3 posprzataj_przestrzen_po_bledzie zwraca wynik; brak hooka -> WYNIK_BRAK_HOOKA',
        pos and 'if (!VmmZniszczPrzestrzenProcesuSprawdzona) return RezerwacjaTerminalna::WYNIK_BRAK_HOOKA;' in pos
        and 'return VmmZniszczPrzestrzenProcesuSprawdzona(pml4_procesu);' in pos)
wyc = funkcja(L, 'static void wycofaj_proces_po_bledzie(')
sprawdz('L4 wycofaj: zwolnij_rezerwacje_procesu wylacznie w galezi WYNIK_ZNISZCZONA',
        wyc.count('zwolnij_rezerwacje_procesu(pid)') == 1 and
        re.search(r'if \(wynik == RezerwacjaTerminalna::WYNIK_ZNISZCZONA\) \{\s*stos_jadra_zwolnij\(pid\);\s*'
                  r'zwolnij_rezerwacje_procesu\(pid\);\s*return;\s*\}', wyc))
sprawdz('L5 wycofaj: stos tylko przez stos_mozna_zwolnic i wariant sprawdzony; potem przejecie terminalne',
        'if (RezerwacjaTerminalna::stos_mozna_zwolnic(wynik)) stos_zwolniony = stos_jadra_zwolnij_sprawdzone(pid);' in wyc
        and 'zatrzymaj_rezerwacje_terminalnie(' in wyc)
zat = funkcja(L, 'static void zatrzymaj_rezerwacje_terminalnie(')
sprawdz('L6 przejecie terminalne bez zwolnienia slotu (brak zwolnij_rezerwacje/PROCES_PUSTY)',
        zat and 'scheduler_rezerwacja_loadera_terminalna(' in zat and 'zwolnij_rezerwacje_procesu' not in zat
        and 'PROCES_PUSTY' not in zat)
miejsca = re.findall(r'wycofaj_proces_po_bledzie\(pid, pml4_procesu, baza_stosu_jadra,\s*RezerwacjaTerminalna::(ETAP_\w+)\);', L)
sprawdz('L7 trzy miejsca sprzatania (MAPOWANIE, CR3, ARGUMENT) przez wycofaj_proces_po_bledzie',
        sorted(miejsca) == ['ETAP_ARGUMENT', 'ETAP_CR3', 'ETAP_MAPOWANIE'])
sprawdz('L8 posprzataj_przestrzen_po_bledzie wolane tylko z wycofaj_proces_po_bledzie',
        len(re.findall(r'posprzataj_przestrzen_po_bledzie\(', L)) == 2)
sprawdz('L9 wybor slotu wymaga PUSTY (KONCZACY nie jest wybierany)',
        '[](int i) { return tablica_procesow[i].stan == PROCES_PUSTY; }' in L)
sprawdz('L10 sciezka_juz_zarezerwowana pomija KONCZACY (slot terminalny nie blokuje programu)',
        'if (proces.stan == PROCES_PUSTY || proces.stan == PROCES_KONCZACY) continue;' in funkcja(L, 'static bool sciezka_juz_zarezerwowana('))

# S: scheduler
f = funkcja(S, 'extern "C" bool scheduler_rezerwacja_loadera_terminalna(')
i_irq = f.find('zapisz_i_wylacz_przerwania()')
i_prz = f.find('RezerwacjaTerminalna::przejmij(')
i_pub = f.find('ustaw_stan_procesu(proces, SprzatanieProcesu::RezerwacjaTerminalna::STAN_TERMINALNY);')
i_rst = f.find('przywroc_przerwania(stan_irq);')
sprawdz('S1 przejecie: IRQ off -> rekord (przejmij) -> publikacja KONCZACY -> IRQ restore',
        f and 0 <= i_irq < i_prz < i_pub < i_rst)
sprawdz('S2 pola wykonania wyczyszczone przed publikacja (cr3, kernel_rsp, przestrzen_adresowa)',
        all(0 <= f.find(x) < i_pub for x in ('proces.cr3 = 0;', 'proces.kernel_rsp = 0;', 'proces.przestrzen_adresowa = nullptr;')))
sprawdz('S3 static_assert zgodnosci STAN_REZERWACJI/STAN_TERMINALNY z scheduler.h',
        'STAN_REZERWACJI == PROCES_ZABLOKOWANY' in S and 'STAN_TERMINALNY == PROCES_KONCZACY' in S)
sprawdz('S4 ZasobyDoZwolnienia rozszerzony o klasa_loadera, etap_loadera, wynik_vmm',
        all(x in funkcja(S, 'struct ZasobyDoZwolnienia') for x in ('uint8_t klasa_loadera;', 'uint8_t etap_loadera;', 'int wynik_vmm;')))
sprawdz('S5 jeden log na przejety rekord (wylacznie po przejeciu)',
        f.count('zglos_rezerwacje_terminalna(') == 1 and 'if (przejeta) zglos_rezerwacje_terminalna(pid, z);' in f)
p = funkcja(H, 'bool przejmij(')
sprawdz('S6 przejmij: tylko rezerwacja, nie po sukcesie, bez nadpisania rekordu, blad_terminalny na koncu',
        'if (stan_slotu != STAN_REZERWACJI || wynik == WYNIK_ZNISZCZONA) return false;' in p
        and 'if (z.oczekuje || z.blad_terminalny) return false;' in p
        and p.rfind('z.blad_terminalny = true;') > p.find('z.przestrzen_adresowa = przestrzen;'))

# W: brak przejscia do GOTOWY ze stanu 2/6
ok = True
linie = S.split('\n')
for n, ln in enumerate(linie):
    if re.search(r'ustaw_stan_procesu\(', ln) and 'PROCES_GOTOWY' in ' '.join(linie[n:n + 3]) \
            and 'static inline void ustaw_stan_procesu' not in ' '.join(linie[max(0, n - 1):n + 1]):
        kontekst = '\n'.join(linie[max(0, n - 30):n + 1])
        if not (re.search(r'PROCES_ZABLOKOWANY_(MYSZ|ZDARZENIE|KLAWIATURA)', kontekst) or re.search(r'\bjadro\b', ' '.join(linie[n:n + 3]))):
            ok = False
            print('  zapis GOTOWY bez warunku stanu budzenia, linia', n + 1)
sprawdz('W1 kazdy zapis PROCES_GOTOWY dotyczy stanu budzenia (3/4/5) albo PID 0', ok)
sprawdz('W2 uruchamialny wylacznie stan GOTOWY (proces_moze_byc_uruchomiony)',
        re.search(r'if \(odczytaj_stan_procesu\(proces\) !=\s*PROCES_GOTOWY\)', funkcja(S, 'static bool proces_moze_byc_uruchomiony(')))

# R: reaper / zakonczenie
sprawdz('R1 reaper pomija rekord bez oczekuje', 'if (!zasoby.oczekuje) {' in S)
sprawdz('R2 zadanie zakonczenia nie dopisuje zasobow do rekordu terminalnego',
        'if (!zasoby.oczekuje && !zasoby.blad_terminalny && (proces.przestrzen_adresowa || proces.baza_stosu_jadra)) {' in S)
sprawdz('R3 ocen_zadanie: KONCZACY -> JuzWTrakcie, ZABLOKOWANY -> Zajety',
        'if (stan == STAN_KONCZACY) return Decyzja::JuzWTrakcie;' in ZAK and 'if (stan == STAN_ZABLOKOWANY) return Decyzja::Zajety;' in ZAK)
sprawdz('R4 wykonaj(): etap BladTerminalny konczy bez operacji',
        'if (s.etap == Etap::BladTerminalny) return Krok::Blad;' in H)

zle = [n for n, w in wyniki if not w]
print(f'[LOADER-OWN-FIX struktura] {len(wyniki) - len(zle)}/{len(wyniki)} PASS')
sys.exit(1 if zle else 0)
