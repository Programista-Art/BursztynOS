#!/usr/bin/env python3
"""Faza 6-S.5a-SHM: kampania mutacji testu hosta SHM (testy/test_6s4_cykl_shm_host.cpp) - 21 mutantow 6-S.4/6-S.5a
(H0, M1..M19, M3b) oraz celowane mutanty transakcyjnego wycofania shm_map (R0..R11); 6-S.5a akceptacja: wzorce R2,
R3, R6, R10 dostosowane do nowego tekstu (ta sama mutacja semantyczna) oraz R12..R20 (fail-stop, spojnosc rekordow).

Infrastruktura trwalosci z Fazy 6-S.5a-H (mutanty_audytora_6s5a.py): dziennik JSONL z fsync (URUCHOMIONY przed
mutantem, stan koncowy po nim), tozsamosc kampanii, klucz = SHA-256 (zrodla, test, runner, definicja, konfiguracja),
wznowienie (URUCHOMIONY bez wyniku -> PRZERWANY, nigdy WYKRYTY). Kopia zrodel w katalogu kampanii; drzewo robocze
nietkniete (sumy przed/po). Jeden podproces naraz: kompilacja g++-13 (ASan/UBSan), potem test.
Limity podprocesow: czas (kompilacja/test), RLIMIT_FSIZE, RLIMIT_CORE 0, setsid, PDEATHSIG. BEZ RLIMIT_AS: ASan rezerwuje
terabajty wirtualnej przestrzeni cienia; pamiec ogranicza scope obciazenia (MemoryMax, swap 0) uruchamiacza.
Stany: WYKRYTY (kod 1 + linie FAIL bez raportu sanitizera albo z raportem PO pierwszej linii FAIL - pole
sanitizer_po_asercji), WYKRYTY_SANITIZER (wylacznie raport ASan/UBSan albo raport przed asercja), PRZEZYL,
KOMPILACJA, LIMIT_ZASOBOW, BLAD_INFRASTRUKTURY, PRZERWANY, NIEURUCHOMIONY - tylko dwa pierwsze sa wykryciem.
Uzycie: mutanty_shm_6s5a.py KATALOG --kampania ID [--tylko H0,M16,R] [--sprawdz-wzorce] [--plik-postepu P]
"""
import argparse
import hashlib
import importlib.util
import json
import os
import pathlib
import resource
import shutil
import signal
import subprocess
import sys
import time

TU = pathlib.Path(__file__).resolve().parent
KORZEN = TU.parents[1]


def _modul(nazwa):
    spec = importlib.util.spec_from_file_location(nazwa, TU / f'{nazwa}.py')
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


INFRA = _modul('mutanty_audytora_6s5a')   # Dziennik, grupa_istnieje, sha, PR_SET_PDEATHSIG
M6S4 = _modul('mutanty_6s4')              # MUTANTY (21) i stale historyczne H0
I, S, V = M6S4.I, M6S4.S, M6S4.V
TEST = 'testy/test_6s4_cykl_shm_host.cpp'
ZRODLA = M6S4.ZRODLA
KOMPILATOR = 'g++-13'
FLAGI = M6S4.FLAGI

# Wzorce 6-S.4 zmienione przez poprawke 6-S.5a-SHM (ta sama mutacja semantyczna na nowym tekscie).
DOSTOSOWANE = {
    'M16-wycofanie-zla-ramka-oczekiwana': [
        (I, 'o->fizyczne[mapped]) < 0) wycofane = false;', 'o->fizyczne[0]) < 0) wycofane = false;')],
}

WYCOFANIE_NOWE = '''            if (VmmOdmapujStroneWspoldzielonaWPrzestrzeni(nullptr, reinterpret_cast<void*>(
                    adres + static_cast<uint64_t>(mapped) * STRONA), o->fizyczne[mapped]) < 0) wycofane = false;'''
WYCOFANIE_HIST = '''            (void)VmmOdmapujStroneWspoldzielona(reinterpret_cast<void*>(
                adres + static_cast<uint64_t>(mapped) * STRONA), o->fizyczne[mapped]);'''
REKORD = '''            mapy[slot] = {true, handle, adres, o->rozmiar, obj_index, true, utworzone};
            ++o->mapowania;
            shm_zakoncz_po_nierozstrzygnietym_wycofaniu();
        }
        return 0;'''
ZAKONCZENIE = '            shm_zakoncz_po_nierozstrzygnietym_wycofaniu();\n'
SPOJNOSC = '        if (!shm_rekord_spojny(m, oi_h, *o)) { komplet = false; continue; }\n'
ZWOLNIENIE_SPRZATANIA = '''        if (!strony_usuniete) { komplet = false; continue; }
        const uint32_t oi = m.obiekt;
        m = {};
        if (o->mapowania) --o->mapowania;'''

CELOWANE = [
    # R0: zachowanie HISTORYCZNE (HEAD 3e8a96b): wynik wycofania ignorowany, bez rekordu, bez referencji.
    ('R0-historyczne-wycofanie', [(I, WYCOFANIE_NOWE, WYCOFANIE_HIST), (I, '        if (!wycofane) {', '        if (false) {')]),
    ('R1-ignorowany-wynik-wycofania', [(I, 'o->fizyczne[mapped]) < 0) wycofane = false;', 'o->fizyczne[mapped]) < -1) wycofane = false;')]),
    ('R2-przedwczesne-porzucenie-rekordu', [(I, '        if (!m.aktywne) continue;\n        uint32_t oi_h = 0;\n        ShmObiekt* o = shm_z_handle(m.handle, &oi_h);\n        if (!o) { komplet',
                                             '        if (!m.aktywne) continue;\n        if (m.wycofywane) { m = {}; continue; }\n        uint32_t oi_h = 0;\n        ShmObiekt* o = shm_z_handle(m.handle, &oi_h);\n        if (!o) { komplet')]),
    ('R3-referencja-zwolniona-przed-odmapowaniem', [(I, REKORD, REKORD.replace('            ++o->mapowania;\n', ''))]),
    ('R4-niezgodnosc-ramki-jako-brak', [(V, '    if ((lisc & ADRES) != oczekiwana_ramka) return Wynik::Blad;',
                                         '    if ((lisc & ADRES) != oczekiwana_ramka) return Wynik::Brak;')]),
    ('R5-wycofanie-obejmuje-strone-porazki', [(I, '        const uint32_t utworzone = mapped;',
                                               '        if (mapped < o->stron) ++mapped;\n        const uint32_t utworzone = mapped;')]),
    ('R6-publikacja-niekompletnego-mapowania', [(I, REKORD, REKORD.replace('true, utworzone}', 'false, utworzone}').replace(
        '            ++o->mapowania;\n', '            ++o->mapowania;\n            return adres;\n'))]),
    ('R7-podwojne-zwolnienie-referencji', [(I, ZWOLNIENIE_SPRZATANIA, ZWOLNIENIE_SPRZATANIA.replace(
        '        m = {};\n', '        const bool w_ = m.wycofywane;\n        m = {};\n') + '\n        if (w_ && o->mapowania) --o->mapowania;')]),
    ('R8-przedwczesne-ponowne-uzycie-slotu-procesu', [(S, '    s.etap = Etap::BladTerminalny;\n    o.blad_terminalny(s.etap_bledu);\n    return Krok::Blad;\n}',
                                                       '    s.etap = Etap::BladTerminalny;\n    o.blad_terminalny(s.etap_bledu);\n    o.zakoncz();\n    return Krok::Blad;\n}')]),
    ('R9-rekord-obejmuje-wszystkie-strony', [(I, 'obj_index, true, utworzone};', 'obj_index, true, o->stron};')]),
    ('R10-sprzatanie-ignoruje-zakres-rekordu', [(I, 'const uint32_t n = m.stron;', 'const uint32_t n = o->stron;')]),
    ('R11-shm-unmap-widzi-rekord-wycofania', [(I, 'if (!m.aktywne || m.wycofywane || m.adres != adres) continue;',
                                              'if (!m.aktywne || m.adres != adres) continue;')]),
    # 6-S.5a akceptacja: fail-stop po nierozstrzygnietym wycofaniu
    ('R12-brak-failstop', [(I, REKORD, REKORD.replace(ZAKONCZENIE, ''))]),
    ('R13-failstop-przed-publikacja-rekordu', [(I, REKORD, REKORD.replace(
        '            mapy[slot] = {true', ZAKONCZENIE + '            mapy[slot] = {true').replace(
        '            ++o->mapowania;\n' + ZAKONCZENIE, '            ++o->mapowania;\n'))]),
    ('R14-failstop-przed-referencja', [(I, REKORD, REKORD.replace(
        '            ++o->mapowania;\n' + ZAKONCZENIE, ZAKONCZENIE + '            ++o->mapowania;\n'))]),
    ('R15-failstop-takze-przy-pelnym-wycofaniu', [(I, '        if (!wycofane) {\n',
                                                   '        if (wycofane && utworzone) shm_zakoncz_po_nierozstrzygnietym_wycofaniu();\n        if (!wycofane) {\n')]),
    # 6-S.5a akceptacja: spojnosc rekordow zamiast min(m.stron, o->stron)
    ('R16-historyczne-min-bez-spojnosci', [(I, SPOJNOSC, ''), (I, 'const uint32_t n = m.stron;',
                                                              'const uint32_t n = m.stron < o->stron ? m.stron : o->stron;')]),
    ('R17-unmap-bez-spojnosci', [(I, '        if (!o || !shm_rekord_spojny(m, oi_h, *o)) return 0;', '        if (!o) return 0;')]),
    ('R18-spojnosc-bez-obiektu', [(I, '    if (m.obiekt != indeks_obiektu) return false;\n', '')]),
    ('R19-wycofywany-stron-rowny-obiektowi', [(I, '(m.stron != 0 && m.stron < o.stron)', '(m.stron != 0 && m.stron <= o.stron)')]),
    ('R20-wycofywany-stron-zero', [(I, '(m.stron != 0 && m.stron < o.stron)', '(m.stron < o.stron)')]),
]


def definicje():
    wynik = []
    for nazwa, zmiany in M6S4.MUTANTY:
        wynik.append((nazwa, DOSTOSOWANE.get(nazwa, zmiany)))
    return wynik + CELOWANE


def ograniczenia(plik_b):
    def ustaw():
        os.setsid()
        resource.setrlimit(resource.RLIMIT_FSIZE, (plik_b, plik_b))
        resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
        import ctypes
        ctypes.CDLL(None, use_errno=True).prctl(INFRA.PR_SET_PDEATHSIG, signal.SIGKILL, 0, 0, 0)
    return ustaw


def podproces(cmd, kat, log, limit_s, plik_b, env=None):
    with open(log, 'wb') as f:
        p = subprocess.Popen(cmd, cwd=kat, stdout=f, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                             preexec_fn=ograniczenia(plik_b), env=env)
        limit = False
        try:
            rc = p.wait(timeout=limit_s)
        except subprocess.TimeoutExpired:
            limit = True
            os.killpg(p.pid, signal.SIGKILL)
            rc = p.wait()
    sprzatniety = not INFRA.grupa_istnieje(p.pid)
    if not sprzatniety:
        os.killpg(p.pid, signal.SIGKILL)
    return rc, limit, sprzatniety


def uruchom_jeden(kat, nazwa, zmiany, konf):
    if kat.exists():
        shutil.rmtree(kat)
    for z in ZRODLA:
        (kat / z).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(KORZEN / z, kat / z)
    for plik, stare, nowe in zmiany:
        t = (kat / plik).read_text()
        if t.count(stare) != 1:
            return {'stan': 'BLAD_INFRASTRUKTURY', 'szczegol': f'wzorzec {plik}: {t.count(stare)} wystapien'}
        (kat / plik).write_text(t.replace(stare, nowe))
    t0 = time.monotonic()
    rc, limit, spr = podproces([KOMPILATOR, *FLAGI, TEST, '-o', 'test'], kat, kat / 'kompilacja.log',
                               konf['limit_kompilacji_s'], konf['log_mib'] << 20)
    if limit or rc != 0:
        ogon = (kat / 'kompilacja.log').read_text(errors='replace').splitlines()[-5:]
        return {'stan': 'LIMIT_ZASOBOW' if limit else 'KOMPILACJA', 'kod': rc, 'ogon': ogon,
                'czas_s': round(time.monotonic() - t0, 2), 'grupa_sprzatnieta': spr}
    t1 = time.monotonic()
    env = dict(os.environ, ASAN_OPTIONS='detect_leaks=1', UBSAN_OPTIONS='halt_on_error=1')
    rc, limit, spr = podproces([str(kat / 'test')], kat, kat / 'wyjscie.log', konf['limit_s'], konf['log_mib'] << 20, env)
    ru = resource.getrusage(resource.RUSAGE_CHILDREN)
    faile, sanit, pods, n, liczba_fail = [], False, [], 0, 0
    linia_fail = linia_sanit = None
    with open(kat / 'wyjscie.log', 'r', encoding='utf-8', errors='replace') as f:
        for l in f:
            n += 1
            l = l.rstrip('\n')
            if l.startswith('FAIL'):
                liczba_fail += 1
                if linia_fail is None:
                    linia_fail = n
                if len(faile) < 4:
                    faile.append(l)
            if 'Sanitizer' in l or 'runtime error' in l:
                sanit = True
                if linia_sanit is None:
                    linia_sanit = n
            if l.startswith('[6S4]') or l.startswith('[6S5A-SHM]'):
                pods.append(l)
    w = {'kod': rc, 'czas_kompilacji_s': round(t1 - t0, 2), 'czas_testu_s': round(time.monotonic() - t1, 2),
         'liczba_fail': liczba_fail, 'pierwsze_fail': faile, 'podsumowanie': pods, 'linie_wyjscia': n,
         'maxrss_dzieci_mib': round(ru.ru_maxrss / 1024, 1), 'grupa_sprzatnieta': spr, 'log': str(kat / 'wyjscie.log')}
    if limit:
        w.update(stan='LIMIT_ZASOBOW', szczegol=f'limit czasu testu {konf["limit_s"]} s')
    elif rc in (-signal.SIGKILL, -signal.SIGXFSZ):
        w.update(stan='LIMIT_ZASOBOW', szczegol=f'sygnal {rc}')
    elif rc == 0 and not sanit:
        w.update(stan='PRZEZYL')
    elif sanit and linia_fail is not None and linia_fail < linia_sanit:
        # 6-S.5a akceptacja: asercja (linia FAIL, stdout buforowany liniowo) wystapila PRZED raportem sanitizera -
        # wykrycie asercja; raport sanitizera odnotowany jawnie (skutek uboczny mutacji, nie zrodlo wykrycia)
        w.update(stan='WYKRYTY', sanitizer_po_asercji=True, linia_fail=linia_fail, linia_sanitizera=linia_sanit)
    elif sanit:
        w.update(stan='WYKRYTY_SANITIZER')
    elif rc == 1 and liczba_fail:
        w.update(stan='WYKRYTY')
    else:
        w.update(stan='BLAD_INFRASTRUKTURY', szczegol=f'kod {rc} bez linii FAIL i bez raportu sanitizera')
    return w


KONCOWE = ('WYKRYTY', 'WYKRYTY_SANITIZER', 'PRZEZYL', 'KOMPILACJA', 'LIMIT_ZASOBOW', 'BLAD_INFRASTRUKTURY')


def main():
    a = argparse.ArgumentParser()
    a.add_argument('katalog')
    a.add_argument('--kampania', required=True)
    a.add_argument('--tylko', help='prefiksy nazw oddzielone przecinkami; ORYGINAL zawsze')
    a.add_argument('--limit-s', type=float, default=120.0)
    a.add_argument('--limit-kompilacji-s', type=float, default=300.0)
    a.add_argument('--log-mib', type=int, default=64)
    a.add_argument('--sprawdz-wzorce', action='store_true')
    a.add_argument('--plik-postepu')
    o = a.parse_args()
    defs = definicje()
    if o.tylko:
        pref = o.tylko.split(',')
        defs = [d for d in defs if any(d[0] == p or d[0].startswith(p + '-') or (p == 'R' and d[0].startswith('R'))
                                       for p in pref)]
    if o.sprawdz_wzorce:
        zle = []
        for nazwa, zmiany in defs:
            for plik, stare, _ in zmiany:
                c = (KORZEN / plik).read_text().count(stare)
                if c != 1:
                    zle.append((nazwa, plik, c))
        print(json.dumps({'definicje': len(defs), 'niejednoznaczne_albo_brak': zle}, ensure_ascii=False))
        return 1 if zle else 0
    kat = pathlib.Path(o.katalog).resolve()
    if '.brb-build' not in kat.parts:
        print('ODMOWA: katalog kampanii musi byc w .brb-build/', file=sys.stderr)
        return 2
    kat.mkdir(parents=True, exist_ok=True)
    tozs = kat / 'kampania.json'
    if tozs.exists():
        if json.load(open(tozs)).get('kampania') != o.kampania:
            print(f'ODMOWA: katalog nalezy do innej kampanii ({tozs})', file=sys.stderr)
            return 2
    elif any(kat.iterdir()):
        print('ODMOWA: katalog niepusty bez tozsamosci kampanii (np. artefakty historyczne) - nie nadpisuje', file=sys.stderr)
        return 2
    wersja = subprocess.run([KOMPILATOR, '--version'], capture_output=True, text=True).stdout.splitlines()[0]
    konf = {'limit_s': o.limit_s, 'limit_kompilacji_s': o.limit_kompilacji_s, 'log_mib': o.log_mib, 'kompilator': wersja,
            'flagi': FLAGI, 'wykonanie': 'kompilacja + test, jeden podproces naraz; FSIZE/CORE; setsid; PDEATHSIG; bez RLIMIT_AS (ASan)'}
    sumy = {z: INFRA.sha((KORZEN / z).read_bytes()) for z in ZRODLA}
    sumy['runner'] = INFRA.sha(pathlib.Path(__file__).read_bytes())
    sumy['konfiguracja'] = INFRA.sha(json.dumps(konf, sort_keys=True).encode())
    if not tozs.exists():
        json.dump({'kampania': o.kampania, 'utworzona': time.strftime('%F %T'), 'zrodla': ZRODLA}, open(tozs, 'w'),
                  indent=1, ensure_ascii=False)
    dz = INFRA.Dziennik(kat / 'dziennik.jsonl')
    historia = dz.wczytaj()
    otwarte = {}
    for r in historia:
        if r.get('stan') == 'URUCHOMIONY':
            otwarte[r['mutant']] = r
        elif r.get('mutant') in otwarte and r.get('proba') == otwarte[r['mutant']].get('proba'):
            del otwarte[r['mutant']]
    for nazwa, r in otwarte.items():
        historia.append(dz.dopisz({'kampania': o.kampania, 'mutant': nazwa, 'stan': 'PRZERWANY', 'proba': r.get('proba'),
                                   'klucz': r.get('klucz'), 'szczegol': 'URUCHOMIONY bez wyniku koncowego (wznowienie)'}))
    przed = {z: INFRA.sha((KORZEN / z).read_bytes()) for z in ZRODLA}
    wyniki, ponowione, nieaktualne = {}, 0, 0
    t_start = time.monotonic()
    for nazwa, zmiany in [('ORYGINAL', [])] + defs:
        klucz = INFRA.sha(json.dumps({**sumy, 'mutant': [nazwa, zmiany]}, sort_keys=True).encode())
        koncowe = [r for r in historia if r.get('mutant') == nazwa and r.get('stan') in KONCOWE]
        zgodne = [r for r in koncowe if r.get('klucz') == klucz]
        nieaktualne += len(koncowe) - len(zgodne)
        if zgodne:
            wyniki[nazwa] = dict(zgodne[-1], ponowne_uzycie=True)
            ponowione += 1
            continue
        proba = 1 + sum(1 for r in historia if r.get('mutant') == nazwa and r.get('stan') == 'URUCHOMIONY')
        historia.append(dz.dopisz({'kampania': o.kampania, 'mutant': nazwa, 'stan': 'URUCHOMIONY', 'proba': proba,
                                   'klucz': klucz}))
        w = uruchom_jeden(kat / nazwa, nazwa, zmiany, konf)
        rek = dz.dopisz({'kampania': o.kampania, 'mutant': nazwa, 'proba': proba, 'klucz': klucz, **w})
        historia.append(rek)
        wyniki[nazwa] = rek
        print(f"{nazwa}: {w['stan']} fail={w.get('liczba_fail', '-')} t={w.get('czas_testu_s', '-')}s "
              f"{(w.get('pierwsze_fail') or [''])[0][:160]}", flush=True)
        if o.plik_postepu:
            pathlib.Path(o.plik_postepu).write_text(f'{nazwa} {time.time()}\n')
        (kat / nazwa / 'test').unlink(missing_ok=True)   # binarka ASan zbedna po wyniku; zrodla mutanta i logi zostaja
    stany = {}
    for nazwa, _ in defs:
        st = wyniki.get(nazwa, {}).get('stan', 'NIEURUCHOMIONY')
        stany[st] = stany.get(st, 0) + 1
    wykr = stany.get('WYKRYTY', 0) + stany.get('WYKRYTY_SANITIZER', 0)
    pod = {'kampania': o.kampania, 'konfiguracja': konf, 'sumy': sumy, 'oryginal': wyniki.get('ORYGINAL', {}).get('stan'),
           'mutanty': len(defs), 'stany': stany, 'wykryte': wykr, 'przezyle': stany.get('PRZEZYL', 0),
           'niepoliczone': len(defs) - wykr - stany.get('PRZEZYL', 0), 'ponowne_uzycie': ponowione,
           'nieaktualne_pominiete': nieaktualne,
           'drzewo_niezmienione': przed == {z: INFRA.sha((KORZEN / z).read_bytes()) for z in ZRODLA},
           'czas_s': round(time.monotonic() - t_start, 1), 'wyniki': wyniki}
    tmp = kat / 'raport.json.tmp'
    tmp.write_text(json.dumps(pod, indent=1, ensure_ascii=False) + '\n', encoding='utf-8')
    os.replace(tmp, kat / 'raport.json')
    print(json.dumps({k: v for k, v in pod.items() if k not in ('wyniki', 'sumy', 'konfiguracja')}, ensure_ascii=False))
    return 0 if pod['oryginal'] == 'PRZEZYL' and pod['przezyle'] == 0 and pod['niepoliczone'] == 0 else 1


if __name__ == '__main__':
    sys.exit(main())
