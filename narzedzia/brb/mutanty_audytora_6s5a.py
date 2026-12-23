#!/usr/bin/env python3
"""Faza 6-S.5a / 6-S.5a-H: kampania mutacji niezaleznego audytora ramek (audyt_tablic.py::audytuj_ramki).

Kazdy mutant: podmiana tekstu (dokladnie jedno wystapienie) w KOPII modulu w katalogu roboczym; fikstury
testy/test_audyt_ramek_6s5a.py uruchamiane na kopii (python3 -I -u). Drzewo robocze nie jest modyfikowane (SHA-256).

Utwardzenie 6-S.5a-H (po utracie wynikow kampanii przerwanej przez systemd-oomd 2026-12-04 10:35):
  - kazda kampania ma TOZSAMOSC (--kampania) i wlasny katalog; katalog z innej kampanii (w tym historyczny
    .brb-build/6s5a/mutanty-audytora) jest odrzucany - artefakty historyczne nie sa nadpisywane;
  - dziennik JSONL (DZIENNIK = KATALOG/dziennik.jsonl) dopisywany i synchronizowany (fsync) PRZED uruchomieniem mutanta
    (stan URUCHOMIONY) i PO zakonczeniu (stan koncowy); raport JSON jest pochodna dziennika;
  - wznowienie: rekord URUCHOMIONY bez rekordu koncowego -> dopisany PRZERWANY (nigdy WYKRYTY), mutant wykonywany od
    nowa; wynik koncowy uzyty ponownie TYLKO przy identycznym kluczu punktu kontrolnego = SHA-256 (zrodlo modulu,
    fikstury, runner, definicja mutanta, wersja Pythona, konfiguracja wykonania); inny klucz = wynik nieaktualny,
    pomijany jawnie (licznik 'nieaktualne');
  - jeden podproces naraz; RLIMIT_AS (--pamiec-mib), RLIMIT_FSIZE (log), RLIMIT_CORE=0, limit czasu, osobna grupa
    procesow i PR_SET_PDEATHSIG (dziecko ginie razem z runnerem); po zakonczeniu weryfikacja, ze grupa nie istnieje;
  - wyjscie podprocesu w CALOSCI do pliku KATALOG/<mutant>/wyjscie.log (bez filtrowania); linie FAIL liczone
    strumieniowo; w dzienniku pierwsze 3 linie FAIL i ogon.
Stany: NIEURUCHOMIONY, URUCHOMIONY, WYKRYTY, PRZEZYL, ROWNOWAZNY, PRZERWANY, LIMIT_ZASOBOW, BLAD_INFRASTRUKTURY,
NIEZNANY. Wykryciem jest WYLACZNIE kod 1 z liniami FAIL bez wyjatku. Limit czasu/pamieci/pliku, sygnal, wyjatek,
brak wzorca = NIE wykrycie. ROWNOWAZNY tylko dla mutanta, ktory PRZEZYL i ma jawne uzasadnienie w ROWNOWAZNE.
Uzycie:
  mutanty_audytora_6s5a.py --kampania ID KATALOG [--tylko A3,A4,A27] [--sprawdz-wzorce]
           [--modul P --fikstury P --definicje P.json] [--limit-s 60] [--pamiec-mib 768]
"""
import argparse
import ctypes
import hashlib
import json
import os
import pathlib
import resource
import shutil
import signal
import subprocess
import sys
import time

KORZEN = pathlib.Path(__file__).resolve().parents[2]
MODUL = KORZEN / 'narzedzia/brb/audyt_tablic.py'
TEST = KORZEN / 'testy/test_audyt_ramek_6s5a.py'

# Definicje dla utwardzonego audytora (6-S.5a-H). A1-A28: te same wlasnosci co w kampanii 6-S.5a; wzorce A5, A6, A7,
# A11, A12, A21, A22, A24 dostosowane do rozliczenia przedzialami (ta sama semantyka mutacji). A29-A31: nowe (6-S.5a-H).
# A32-A47: nowe (6-S.5a akceptacja) - metadane CPU, MAXPHYADDR, Page1GB, regula PSE, NXE, CR3, wyliczenie korzeni,
# rekordy wycofania SHM, budzet pamieci. Tekst A1-A31 bez zmian (wzorce sprawdzane statycznie).
MUTANTY = [
    ('A1-zapis-bez-iloczynu-poziomow', "w2, u2 = w and bool(e & 2), u and bool(e & 4)", "w2, u2 = bool(e & 2), u and bool(e & 4)"),
    ('A2-U-bez-iloczynu-poziomow', "w2, u2 = w and bool(e & 2), u and bool(e & 4)", "w2, u2 = w and bool(e & 2), bool(e & 4)"),
    ('A3-NX-tylko-z-liscia', "nx2 = nx or (nxe and bool(e >> 63))\n            if poziom == 4", "nx2 = (nxe and bool(e >> 63))\n            if poziom == 4"),
    ('A4-HHDM-autoryzowany-liczbowo', "ok = (not l['u'] and not l['x'] and pa == va - HHDM and l['gorna'] and l['korzen'] == baza and",
     "ok = (pa == va - HHDM and"),
    ('A5-tozsamosc-tylko-VA-rowne-PA', "            ok = (not l['x'] and not l['gorna'] and\n                  tozs_bazy.zawiera(va, va + rozm))",
     "            ok = True"),
    ('A6-tozsamosc-bez-kopii-bazy', "                  tozs_bazy.zawiera(va, va + rozm))", "                  True)"),
    ('A7-brak-kontroli-wolnych-ramek', "                    narusz('wolna-ramka-zmapowana', ramka=(f_od + (x & -x).bit_length() - 1) << 12, ramek=x.bit_count(), mapowan=c)",
     "                    pass"),
    ('A8-brak-porownania-ramki-SHM', "        elif l['pa'] != pa_ocz:", "        elif False:"),
    ('A9-logiczne-rowne-fizycznym', "        widoczny = (1 + zgodne_klony) if l['gorna'] else 1 + len(l.get('widoczny_z', ()))", "        widoczny = 1"),
    ('A10-brak-kontroli-rozbieznosci-jadra', "                    narusz('rozbiezny-wpis-jadra', korzen=k, indeks=i)", "                    pass"),
    ('A11-braki-nie-blokuja-PASS', "    werdykt = 'NIEKOMPLETNE' if braki else ('FAIL' if rodzaje else 'PASS')",
     "    werdykt = 'FAIL' if rodzaje else 'PASS'"),
    ('A12-duzy-lisc-jedna-ramka', "            f_do = (pa + rozm) >> 12", "            f_do = f_od + 1"),
    ('A13-brak-kontroli-struktur-prywatnych', "            narusz('wspoldzielona-struktura-prywatna', korzen=korzen, tablica=pa_tab)", "            pass"),
    ('A14-brak-kontroli-U-w-bazie', "                narusz('lisc-U-w-bazie', va=va, pa=pa)", "                pass"),
    ('A15-brak-kontroli-lisci-SHM-bez-rekordu', "            narusz('shm-lisc-bez-rekordu', korzen=k, va=va)", "            pass"),
    ('A16-brak-kontroli-CR3-CPU', "        narusz('korzen-niezarejestrowany', zrodlo='CR3 CPU', cr3=wej['cr3_cpu'] & MASKA_ADRESU)", "        pass"),
    ('A17-bezposrednie-liczone', "        bezposredni = klasa in ('hhdm', 'tozsamosc', 'obraz')", "        bezposredni = False"),
    ('A18-brak-kontroli-tablic-wolnych', "                narusz('tablica-wolna-w-PMM', tablica=t)", "                pass"),
    ('A19-skrot-z-bitami-AD', "    return _splitmix((tablica_pa | idx) ^ _splitmix(wpis & ~(BIT_A | BIT_D) & MASKA64))",
     "    return _splitmix((tablica_pa | idx) ^ _splitmix(wpis & MASKA64))"),
    ('A20-skrot-bez-flag', "    return _splitmix((tablica_pa | idx) ^ _splitmix(wpis & ~(BIT_A | BIT_D) & MASKA64))",
     "    return _splitmix((tablica_pa | idx) ^ _splitmix(wpis & MASKA_ADRESU))"),
    ('A21-brak-aliasu-kodu', "        if ex and za:", "        if False:"),
    ('A22-brak-kontroli-kodu-nadzorcy-U', "        if se and ua:", "        if False:"),
    ('A23-brak-kontroli-procesow-zakonczonych', "            narusz('przestrzen-zakonczonego-procesu', korzen=k, procesy=w_)", "            pass"),
    ('A24-brak-kontroli-tablic-z-aliasem', "            narusz('tablica-z-aliasem-niebezposrednim', tablica=t, mapowan=liczone.get(t >> 12))", "            pass"),
    ('A25-obraz-bez-kontroli-ramki', "            if pa != seg['pa_od'] + (va - seg['va_od']) or rozm != 0x1000:", "            if False:"),
    ('A26-brak-wyliczenia-korzeni-tolerowany', "        braki.append('brak wyliczenia korzeni (rejestr)')\n", ""),
    ('A27-PS-w-PML4-tolerowany', "            if poziom == 4 and e & BIT_PS:", "            if False:"),
    ('A28-tablica-na-dwoch-poziomach-tolerowana', "        if info is not None and info['poziom'] != poziom:", "        if False:"),
    ('A29-kontrakt-rozliczenia-bez-rozmiaru', "    if rozmiar not in ROZMIARY_LISCI:", "    if False:"),
    ('A30-duzy-lisc-bez-bitow-zarezerwowanych', "    if rozmiar > 0x1000 and (e & MASKA_ADRESU) & (rozmiar - 1) & ~0x1000:", "    if False:"),
    ('A31-PAT-jako-bit-adresu', "    pa = e & MASKA_ADRESU & ~(rozmiar - 1)\n", "    pa = e & MASKA_ADRESU\n"),
    # ---- Faza 6-S.5a akceptacja: NOWE, nierownowazne mutanty poprawek koncowych (A1-A31 zachowane bez zmian)
    ('A32-MAXPHYADDR-ignorowany', "    return e & MASKA_ADRESU & ~((1 << maxphyaddr) - 1)", "    return 0"),
    ('A33-1G-bez-Page1GB-tolerowany', "            if poziom == 3 and e & BIT_PS and not page1gb:", "            if False:"),
    ('A34-brak-metadanych-CPU-tolerowany',
     "        return MAXPHYADDR_MAKS, True, ['brak pelnych metadanych CPU goscia (MAXPHYADDR, Page1GB) - geometria niepelna']",
     "        return MAXPHYADDR_MAKS, True, []"),
    ('A35-metadane-niezweryfikowane-tolerowane', "    if cpu['zweryfikowane'] is not True:", "    if False:"),
    ('A36-regula-PSE-trybu-legacy-dla-2M', "            if poziom == 3 and e & BIT_PS and not page1gb:",
     "            if poziom == 2 and e & BIT_PS and (wej.get('cpu') or {}).get('pse') is False:\n"
     "                narusz('zle-sformatowany', korzen=korzen, tablica=pa_tab, indeks=i, opis='PS bez CR4.PSE')\n"
     "                continue\n            if poziom == 3 and e & BIT_PS and not page1gb:"),
    ('A37-brak-NXE-tolerowany', "        braki.append('brak EFER.NXE (rejestr goscia) - geometria niepelna')\n", ""),
    ('A38-brak-CR3-CPU-tolerowany', "        braki.append('brak CR3 CPU (zrodlo niezalezne od rejestru VMM)')\n", "        pass\n"),
    ('A39-proces-zywy-bez-przestrzeni-tolerowany', "            narusz('proces-zywy-bez-przestrzeni', pid=pid, stan=stan)", "            pass"),
    ('A40-proces-na-korzeniu-bazy-tolerowany', "            narusz('proces-na-korzeniu-bazy', pid=pid, stan=stan)", "            pass"),
    ('A41-korzen-wielu-procesow-tolerowany', "        if len(w_) > 1:", "        if False:"),
    ('A42-rekord-wycofania-jak-pelny', "        wycofywane = len(rek_shm) > 3 and rek_shm[3] is True", "        wycofywane = False"),
    ('A43-wycofanie-procesu-zywego-tolerowane',
     "        if wycofywane and any(st in zywe for _, st in wlasciciel.get(cr3, [])):", "        if False:"),
    ('A44-bez-budzetu-pamieci', "        if szacunek_pamieci(len(liscie_fiz), len(tabele)) > budzet_b:", "        if False:"),
    ('A45-MemoryError-nieobslugiwany', "    except MemoryError:\n        e = 'brak pamieci (MemoryError) - analiza przerwana'",
     "    except ZeroDivisionError:\n        e = 'brak pamieci (MemoryError) - analiza przerwana'"),
    ('A46-kontrakt-rozliczenia-52-bity', "    if pa + rozmiar > maks_phys:", "    if pa + rozmiar > MAKS_PHYS:"),
    ('A47-MAXPHYADDR-bez-zakresu', "    if not isinstance(m, int) or isinstance(m, bool) or not MAXPHYADDR_MIN <= m <= MAXPHYADDR_MAKS:",
     "    if False:"),
]
# Rownowaznosc wymaga jawnego uzasadnienia semantycznego; brak wpisu = przezycie jest PRZEZYL (luka), nie ROWNOWAZNY.
ROWNOWAZNE = {}

STANY_KONCOWE = ('WYKRYTY', 'PRZEZYL', 'ROWNOWAZNY', 'LIMIT_ZASOBOW', 'BLAD_INFRASTRUKTURY')
PR_SET_PDEATHSIG = 1


def sha(b):
    return hashlib.sha256(b).hexdigest()


class Dziennik:
    def __init__(self, sciezka):
        self.sciezka = sciezka

    def wczytaj(self):
        if not self.sciezka.exists():
            return []
        wynik = []
        with open(self.sciezka, encoding='utf-8') as f:
            for l in f:
                l = l.strip()
                if l:
                    try:
                        wynik.append(json.loads(l))
                    except ValueError:            # urwany ostatni zapis (przerwanie w trakcie zapisu) - pomijany jawnie
                        wynik.append({'stan': 'USZKODZONY_ZAPIS'})
        return wynik

    def dopisz(self, rekord):
        rekord = dict(rekord, czas=time.strftime('%F %T'), t_mono=round(time.monotonic(), 3))
        with open(self.sciezka, 'a', encoding='utf-8') as f:
            f.write(json.dumps(rekord, ensure_ascii=False) + '\n')
            f.flush()
            os.fsync(f.fileno())
        return rekord


def ograniczenia(pamiec_b, plik_b):
    def ustaw():
        os.setsid()
        resource.setrlimit(resource.RLIMIT_AS, (pamiec_b, pamiec_b))
        resource.setrlimit(resource.RLIMIT_FSIZE, (plik_b, plik_b))
        resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
        ctypes.CDLL(None, use_errno=True).prctl(PR_SET_PDEATHSIG, signal.SIGKILL, 0, 0, 0)
    return ustaw


def grupa_istnieje(pgid):
    try:
        os.killpg(pgid, 0)
        return True
    except ProcessLookupError:
        return False
    except PermissionError:
        return True


def uruchom_jeden(kat, nazwa, zrodlo, stare, nowe, fikstury, konf):
    if kat.exists():
        shutil.rmtree(kat)
    kat.mkdir(parents=True)
    t = zrodlo
    if stare is not None:
        if t.count(stare) != 1:
            return {'stan': 'BLAD_INFRASTRUKTURY', 'szczegol': f'wzorzec: {t.count(stare)} wystapien'}
        t = t.replace(stare, nowe)
    (kat / 'audyt_tablic.py').write_text(t, encoding='utf-8')
    log = kat / 'wyjscie.log'
    t0 = time.monotonic()
    with open(log, 'wb') as f:
        p = subprocess.Popen([sys.executable, '-I', '-u', str(fikstury), str(kat / 'audyt_tablic.py')], cwd=kat,
                             stdout=f, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                             preexec_fn=ograniczenia(konf['pamiec_mib'] << 20, konf['log_mib'] << 20))
        limit = False
        try:
            rc = p.wait(timeout=konf['limit_s'])
        except subprocess.TimeoutExpired:
            limit = True
            os.killpg(p.pid, signal.SIGKILL)
            rc = p.wait()
    ru = resource.getrusage(resource.RUSAGE_CHILDREN)
    czas = round(time.monotonic() - t0, 3)
    sprzatniety = not grupa_istnieje(p.pid)
    if not sprzatniety:
        os.killpg(p.pid, signal.SIGKILL)
    faile, ogon, traceback, memerr, n, liczba_fail = [], [], False, False, 0, 0
    with open(log, 'r', encoding='utf-8', errors='replace') as f:   # strumieniowo; plik ograniczony RLIMIT_FSIZE
        for l in f:
            n += 1
            l = l.rstrip('\n')
            if l.startswith('FAIL'):
                liczba_fail += 1
                if len(faile) < 3:
                    faile.append(l)
            if l.startswith('Traceback'):
                traceback = True
            if 'MemoryError' in l:
                memerr = True
            ogon = (ogon + [l])[-3:]
    wynik = {'kod': rc, 'czas_s': czas, 'liczba_fail': liczba_fail, 'pierwsze_fail': faile, 'ogon': ogon,
             'linie_wyjscia': n, 'maxrss_dzieci_mib': round(ru.ru_maxrss / 1024, 1), 'grupa_sprzatnieta': sprzatniety,
             'log': str(log)}
    if limit:
        wynik.update(stan='LIMIT_ZASOBOW', szczegol=f'limit czasu {konf["limit_s"]} s')
    elif memerr or rc in (-signal.SIGKILL, -signal.SIGXFSZ, -signal.SIGSEGV):
        wynik.update(stan='LIMIT_ZASOBOW', szczegol=f'pamiec/plik/sygnal (kod {rc}, MemoryError={memerr})')
    elif rc == 0:
        wynik.update(stan='PRZEZYL')
    elif rc == 1 and liczba_fail and not traceback:
        wynik.update(stan='WYKRYTY')
    elif traceback:
        wynik.update(stan='BLAD_INFRASTRUKTURY', szczegol='wyjatek w module albo fiksturach (nie jest wykryciem)')
    else:
        wynik.update(stan='BLAD_INFRASTRUKTURY', szczegol=f'kod {rc} bez linii FAIL')
    if not sprzatniety:
        wynik['szczegol'] = (wynik.get('szczegol', '') + '; grupa procesow nie byla pusta - dobita').strip('; ')
    return wynik


def main():
    a = argparse.ArgumentParser()
    a.add_argument('katalog')
    a.add_argument('--kampania', required=True)
    a.add_argument('--tylko', help='lista prefiksow nazw (np. A3,A4,A27); ORYGINAL zawsze')
    a.add_argument('--modul', default=str(MODUL))
    a.add_argument('--fikstury', default=str(TEST))
    a.add_argument('--definicje', help='JSON [[nazwa, stare, nowe], ...] zamiast wbudowanych (testy runnera)')
    a.add_argument('--limit-s', type=float, default=60.0)
    a.add_argument('--pamiec-mib', type=int, default=768)
    a.add_argument('--log-mib', type=int, default=16)
    a.add_argument('--sprawdz-wzorce', action='store_true', help='tylko statyczna kontrola wzorcow, bez uruchamiania')
    a.add_argument('--plik-postepu', help='plik dotykany po kazdym mutancie (dla strażnika: brak postepu)')
    o = a.parse_args()
    modul, fikstury = pathlib.Path(o.modul).resolve(), pathlib.Path(o.fikstury).resolve()
    definicje = [tuple(x) for x in json.load(open(o.definicje))] if o.definicje else MUTANTY
    if o.tylko:
        pref = [p + '-' for p in o.tylko.split(',')]
        definicje = [d for d in definicje if any(d[0].startswith(p) for p in pref)]
    zrodlo = modul.read_text(encoding='utf-8')
    if o.sprawdz_wzorce:
        zle = [(n, zrodlo.count(s)) for n, s, _ in definicje if zrodlo.count(s) != 1]
        print(json.dumps({'definicje': len(definicje), 'niejednoznaczne_albo_brak': zle}, ensure_ascii=False))
        return 1 if zle else 0
    kat = pathlib.Path(o.katalog).resolve()
    kat.mkdir(parents=True, exist_ok=True)
    tozs = kat / 'kampania.json'
    if tozs.exists():
        if json.load(open(tozs)).get('kampania') != o.kampania:
            print(f'ODMOWA: katalog nalezy do innej kampanii ({tozs})', file=sys.stderr)
            return 2
    elif any(kat.iterdir()):
        print('ODMOWA: katalog niepusty bez tozsamosci kampanii (np. artefakty historyczne) - nie nadpisuje',
              file=sys.stderr)
        return 2
    konf = {'limit_s': o.limit_s, 'pamiec_mib': o.pamiec_mib, 'log_mib': o.log_mib, 'python': sys.version.split()[0],
            'wykonanie': 'python -I -u FIKSTURY KOPIA_MODULU; jeden podproces; RLIMIT_AS/FSIZE/CORE; setsid; PDEATHSIG'}
    sumy = {'modul': sha(zrodlo.encode()), 'fikstury': sha(fikstury.read_bytes()),
            'runner': sha(pathlib.Path(__file__).read_bytes()), 'konfiguracja': sha(json.dumps(konf, sort_keys=True).encode())}
    if not tozs.exists():
        json.dump({'kampania': o.kampania, 'utworzona': time.strftime('%F %T'), 'modul': str(modul),
                   'fikstury': str(fikstury)}, open(tozs, 'w'), indent=1, ensure_ascii=False)
    dz = Dziennik(kat / 'dziennik.jsonl')
    historia = dz.wczytaj()
    # wznowienie: URUCHOMIONY bez rekordu koncowego tej samej proby -> PRZERWANY (nigdy wykrycie)
    otwarte = {}
    for r in historia:
        if r.get('stan') == 'URUCHOMIONY':
            otwarte[r['mutant']] = r
        elif r.get('mutant') in otwarte and r.get('proba') == otwarte[r['mutant']].get('proba'):
            del otwarte[r['mutant']]
    for nazwa, r in otwarte.items():
        historia.append(dz.dopisz({'kampania': o.kampania, 'mutant': nazwa, 'stan': 'PRZERWANY', 'proba': r.get('proba'),
                                   'klucz': r.get('klucz'), 'szczegol': 'URUCHOMIONY bez wyniku koncowego (wznowienie)'}))
    wszystkie = [('ORYGINAL', None, None)] + list(definicje)
    przed = sha(modul.read_bytes())
    wyniki, nieaktualne, ponowione = {}, 0, 0
    t_start = time.monotonic()
    for nazwa, stare, nowe in wszystkie:
        klucz = sha(json.dumps({**sumy, 'mutant': [nazwa, stare, nowe]}, sort_keys=True).encode())
        koncowe = [r for r in historia if r.get('mutant') == nazwa and r.get('stan') in STANY_KONCOWE]
        zgodne = [r for r in koncowe if r.get('klucz') == klucz]
        nieaktualne += len(koncowe) - len(zgodne)
        if zgodne:
            wyniki[nazwa] = dict(zgodne[-1], ponowne_uzycie=True)
            ponowione += 1
            continue
        proba = 1 + sum(1 for r in historia if r.get('mutant') == nazwa and r.get('stan') == 'URUCHOMIONY')
        historia.append(dz.dopisz({'kampania': o.kampania, 'mutant': nazwa, 'stan': 'URUCHOMIONY', 'proba': proba,
                                   'klucz': klucz}))
        w = uruchom_jeden(kat / nazwa, nazwa, zrodlo, stare, nowe, fikstury, konf)
        if w['stan'] == 'PRZEZYL' and nazwa in ROWNOWAZNE:
            w.update(stan='ROWNOWAZNY', uzasadnienie=ROWNOWAZNE[nazwa])
        rek = dz.dopisz({'kampania': o.kampania, 'mutant': nazwa, 'proba': proba, 'klucz': klucz, **w})
        historia.append(rek)
        wyniki[nazwa] = rek
        print(f"{nazwa}: {w['stan']} fail={w.get('liczba_fail', '-')} czas={w.get('czas_s', '-')}s "
              f"{(w.get('pierwsze_fail') or [''])[0][:150]}", flush=True)
        if o.plik_postepu:
            pathlib.Path(o.plik_postepu).write_text(f'{nazwa} {time.time()}\n')
    stany = {}
    for nazwa, _, _ in definicje:
        st = wyniki.get(nazwa, {}).get('stan', 'NIEURUCHOMIONY')
        stany[st] = stany.get(st, 0) + 1
    pod = {'kampania': o.kampania, 'python': sys.version.split()[0], 'sumy': sumy, 'konfiguracja': konf,
           'oryginal': wyniki.get('ORYGINAL', {}).get('stan'), 'mutanty': len(definicje), 'stany': stany,
           'wykryte': stany.get('WYKRYTY', 0), 'przezyle': stany.get('PRZEZYL', 0),
           'niepoliczone': len(definicje) - stany.get('WYKRYTY', 0) - stany.get('PRZEZYL', 0) - stany.get('ROWNOWAZNY', 0),
           'ponowne_uzycie': ponowione, 'nieaktualne_pominiete': nieaktualne,
           'modul_niezmieniony': przed == sha(modul.read_bytes()), 'czas_s': round(time.monotonic() - t_start, 1),
           'wyniki': {n: {k: v for k, v in r.items() if k not in ('ogon',)} for n, r in wyniki.items()}}
    tmp = kat / 'raport.json.tmp'
    tmp.write_text(json.dumps(pod, indent=1, ensure_ascii=False) + '\n', encoding='utf-8')
    os.replace(tmp, kat / 'raport.json')
    print(json.dumps({k: v for k, v in pod.items() if k != 'wyniki'}, ensure_ascii=False))
    return 0 if pod['oryginal'] == 'PRZEZYL' and pod['przezyle'] == 0 and pod['niepoliczone'] == 0 else 1


if __name__ == '__main__':
    sys.exit(main())
