#!/usr/bin/env python3
"""6-S.5a-FAIL-PROC-R: SYNTETYCZNA integracja procedury wykonania sciezki awaryjnej (krok 6 -> krok 7). BEZ QEMU.

Sciezka: RZECZYWISTY skrypt wykonania (tryb 'uruchom') -> krok 6 przechwycony (stub 'timeout') -> RZECZYWISTY adapter
sesja_awaryjna_6s5a (atrapa procesu QEMU i QMP; katalog dossier tworzy kod adaptera) -> dossier syntetyczne (fikstura
testy/test_awaryjne_6s5a dopasowana do rzeczywistego ukladu artefaktu) -> krok 7: RZECZYWISTE CLI awaryjne_6s5a.py decyduj
-> walidacja procedury -> procedura-SCEN.json. Kontrakty: SYNTETYCZNE (kontrakt awaryjny + manifest narzedzi + inwentarz
generowane z dysku dla biezacego HEAD, kontrakty tozsamosci kopiowane bajtowo ze zrodla); istnieja tylko w tmpfs bwrap.

Izolacja (bwrap): '/' tylko do odczytu; .brb-build = tmpfs (artefakty / EFI tylko do odczytu); /dev/kvm = /dev/null;
kazdy /usr/bin/qemu-system-* = straznik (kod 99 + znacznik QEMU-WYWOLANE); osobne PID i sieci; /tmp = tmpfs;
/proc/meminfo SYNTETYCZNE (MemAvailable 8 GiB: bramka pamieci nie jest przedmiotem testu, identyczna we wszystkich wersjach).
Rzeczywiste katalogi sesji natywnych (.brb-build/6s5a-fail) NIGDY nie powstaja ani nie zmieniaja sie na hoscie (FAIL-AUD-R:
po sesjach natywnych istnieja - skrot calego drzewa przed == po).

Zestawy:
  podstawowy  - 9 przypadkow historycznych x 3 scenariusze (27) + dowody znieksztalcone (3)
                + mutanty narzedzia decyzji dla luk kontraktu (brak / znieksztalcone stdout, znieksztalcony plik decyzji,
                  kod procesu != JSON, stdout != plik) x 3 scenariusze (15); kazdy przypadek: kod, wynik, POWOD, pola procedury.
  regresje    - mechanizmy regresji, ktore MUSZA zostac wykryte: oryginalne W-1 (narzedzie z BAZA_W1), sciezka dossier v2
                (mutant skryptu DOS=$SES), akceptacja po bledzie uruchamiacza (mutant skryptu bez kontroli RS),
                opcjonalnie rzeczywisty skrypt v2 (--v2).
Uzycie: integracja_6s5a_fail_proc.py WYJSCIE --skrypt SKRYPT [--v2 SKRYPT_V2] [--zestaw podstawowy|regresje|wszystko]
        [--kontrakty-tozsamosci KATALOG] [--zmiany-dozwolone a:b]
WYJSCIE musi lezec w .brb-build (poza Git) i nie istniec. Kod wyjscia: 0 = wszystkie oczekiwania spelnione.
SYNTHETIC PASS IS NOT NATIVE PASS. COMPONENT PASS IS NOT INTEGRATION PASS.

6-S.5a-FAIL-AUD-R: --przestrzen = oczekiwania skryptu v3.3 (przestrzen nazw SESJI): wyniki procedury
$F/wyniki-sesji/<sesja>/{decyzja,procedura}.json, id obciazenia = sesja, linia 'PROCEDURA SCEN SESJA: ...', polityka v2
(komplet FH1 74 / FH4 65 / FDMA 73), uklad z katalogu kontraktow. W KAZDYM przypadku przed skryptem powstaje stan
historyczny poprzedniej sesji (historia.py: dossier fail-SCEN-1, decyzja-/procedura-SCEN.json, zapis obciazenia fail-SCEN.*);
jego skroty musza pozostac identyczne. Zestaw 'przestrzen': kolizje (sesja uzyta, dowiazania, stare wyniki sesji, zapis
obciazenia sesji) -> BLOCKED przed krokiem 6; regresje v3.3 (mutanty skryptu bez kontroli) MUSZA zostac wykryte.
Kontrakty tozsamosci + uklady: --kontrakty-tozsamosci (SYNTETYCZNE, sesja fail-SCEN-2).
"""
import argparse
import hashlib
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import time

REPO = pathlib.Path(__file__).resolve().parents[1]
INTEG = REPO / 'testy/integracja_6s5a_fail_proc'
F = REPO / '.brb-build/6s5a-fail-prep'
N = F / 'natywne'
NARZ = REPO / 'narzedzia/brb'
SKRYPT_CEL = N / 'preflight-i-sesja-f.sh'
BAZA_W1 = '09532557a15d05e3f0e0aae2bebc576d7e81de44'     # narzedzia z wada W-1 (awaryjne_6s5a.py:682)
SCEN = ('FH1', 'FDMA', 'FH4')
WARUNKI = {'FH1': 74, 'FH4': 60, 'FDMA': 68}               # komplet warunkow akceptacji (polityka bez zmian)
WARUNKI_V2 = {'FH1': 74, 'FH4': 65, 'FDMA': 73}            # POLITYKA v2 (FAIL-AUD-R): +3 spojnosc map, +2 liczniki
PRZESTRZEN = False                                           # --przestrzen (v3.3)
KLUCZE = {'format', 'polityka', 'scenariusz', 'sesja', 'decyzja', 'kod', 'odrzucenia', 'braki', 'spelnione', 'uwaga'}
sys.path.insert(0, str(NARZ))
sys.dont_write_bytecode = True
import awaryjne_6s5a as AW  # noqa: E402
import manifest_narzedzi_kvm3p as MN  # noqa: E402

P, KP = 'DECYZJA-POLITYKI', 'NIEKOMPLETNE-PROCEDURA'
# oczekiwania POPRAWNEJ procedury: kod, wynik, decyzja (stdout + dossier), kod_decyzji, POWOD (fragment), dodatkowe.
# kod_sesji: adapter z atrapa QEMU (bez dossier syntetycznego: 'niekompletne', 'brak-dowodow') konczy sie kodem 2.
PRZYPADKI = {
    'pelne': dict(dossier='pelne', kod=0, wynik=P, decyzja='AKCEPTACJA-AWARYJNA', kod_decyzji=0, kod_sesji=0, komplet=True),
    'niekompletne': dict(dossier='niekompletne', kod=2, wynik=P, decyzja='NIEKOMPLETNE', kod_decyzji=2),
    'brak-dowodow': dict(dossier='brak-dowodow', kod=2, wynik=P, decyzja='NIEKOMPLETNE', kod_decyzji=2, kod_sesji=2,
                         braki='dowody.json'),
    'inna-sesja': dict(dossier='inna-sesja', kod=1, wynik=P, decyzja='ODRZUCONE', kod_decyzji=1, odrzucenia='sesja: dowody'),
    'zly-scenariusz': dict(dossier='zly-scenariusz', kod=1, wynik=P, decyzja='ODRZUCONE', kod_decyzji=1,
                           odrzucenia='scenariusz dowodow'),
    'brak-katalogu': dict(dossier='brak-katalogu', kod=2, wynik=KP, kod_decyzji=None, kod_sesji=1, powod='brak katalogu dossier'),
    'launcher-blad-pelne': dict(dossier='launcher-blad-pelne', kod=2, wynik=KP, kod_decyzji=0, kod_sesji=1,
                                powod='uruchamiacz/sesja zakonczone kodem 1', surowa='AKCEPTACJA-AWARYJNA',
                                konflikt='surowa akceptacja polityki przy kodzie uruchamiacza != 0'),
    'decyzja-istnieje': dict(dossier='decyzja-istnieje', kod=2, wynik=KP, kod_decyzji=None, kod_sesji=0,
                             powod='istniala przed decyzja', podrobka=True),
    'zla-sesja-kontraktu': dict(dossier='pelne', kod=1, blokada='kontrakt tozsamosci / awaryjny', zla_sesja=True),
    # --- luki zamykane w 6-S.5a-FAIL-PROC-R
    'dowody-znieksztalcone': dict(dossier='dowody-znieksztalcone', kod=2, wynik=P, decyzja='NIEKOMPLETNE', kod_decyzji=2,
                                  kod_sesji=0, braki='dowody.json'),
    'T-brak-stdout': dict(dossier='pelne', narzedzie='brak-stdout', kod=2, wynik=KP, kod_decyzji=0, kod_sesji=0,
                          powod='IndexError', surowa_stdout='NIECZYTELNA', surowa_dossier='AKCEPTACJA-AWARYJNA'),
    'T-stdout-znieksztalcony': dict(dossier='pelne', narzedzie='stdout-znieksztalcony', kod=2, wynik=KP, kod_decyzji=0,
                                    kod_sesji=0, powod='JSONDecodeError', surowa_stdout='NIECZYTELNA',
                                    surowa_dossier='AKCEPTACJA-AWARYJNA'),
    'T-plik-znieksztalcony': dict(dossier='pelne', narzedzie='plik-znieksztalcony', kod=2, wynik=KP, kod_decyzji=0,
                                  kod_sesji=0, powod='JSONDecodeError', surowa='AKCEPTACJA-AWARYJNA',
                                  surowa_dossier='NIECZYTELNA'),
    'T-kod-niezgodny': dict(dossier='brak-dowodow', narzedzie='kod-niezgodny', kod=2, wynik=KP, kod_decyzji=0, kod_sesji=2,
                            powod='stdout: decyzja == kod == kod procesu', surowa='NIEKOMPLETNE',
                            surowa_dossier='NIEKOMPLETNE'),
    'T-stdout-niezgodny-z-plikiem': dict(dossier='brak-dowodow', narzedzie='stdout-niezgodny', kod=2, wynik=KP, kod_decyzji=0,
                                         kod_sesji=2, powod='stdout == decyzja utrwalona w dossier',
                                         surowa='AKCEPTACJA-AWARYJNA', surowa_dossier='NIEKOMPLETNE'),
}
HISTORYCZNE = ('pelne', 'niekompletne', 'brak-dowodow', 'inna-sesja', 'zly-scenariusz', 'brak-katalogu',
               'launcher-blad-pelne', 'decyzja-istnieje', 'zla-sesja-kontraktu')
PODSTAWOWY = HISTORYCZNE + ('dowody-znieksztalcone', 'T-brak-stdout', 'T-stdout-znieksztalcony', 'T-plik-znieksztalcony',
                            'T-kod-niezgodny', 'T-stdout-niezgodny-z-plikiem')
# FAIL-AUD-R (--przestrzen): kolizje przestrzeni nazw sesji -> blokada PRZED krokiem 6 (historia i tak obecna)
PRZYPADKI.update({
    'N-sesja-uzyta': dict(dossier='pelne', kod=1, blokada='istnieje (sesja juz uzyta', historia='historia+sesja-uzyta'),
    'N-dossier-dowiazanie': dict(dossier='pelne', kod=1, blokada='istnieje (sesja juz uzyta',
                                 historia='historia+dossier-dowiazanie'),
    'N-dossier-wiszace-dowiazanie': dict(dossier='pelne', kod=1, blokada='istnieje (sesja juz uzyta',
                                         historia='historia+dossier-wiszace-dowiazanie'),
    'N-ses-dowiazanie': dict(dossier='pelne', kod=1, blokada='jest dowiazaniem', historia='historia+ses-dowiazanie'),
    'N-wyniki-istnieja': dict(dossier='pelne', kod=1, blokada='stare wyniki procedury tej sesji',
                              historia='historia+wyniki-istnieja'),
    'N-obciazenie-uzyte': dict(dossier='pelne', kod=1, blokada='zapis obciazenia', historia='historia+obciazenie-uzyte'),
})
PRZESTRZEN_PRZYPADKI = ('N-sesja-uzyta', 'N-dossier-dowiazanie', 'N-dossier-wiszace-dowiazanie', 'N-ses-dowiazanie',
                        'N-wyniki-istnieja', 'N-obciazenie-uzyte')
# regresje: (nazwa, przypadek, narzedzie, mutant skryptu) - standardowe oczekiwanie przypadku MUSI zawiesc (wykrycie)
REGRESJE = (('R-W1-oryginal', 'brak-dowodow', 'oryginal-W1', None),
            ('R-dossier-v2', 'pelne', None, 'dossier-v2'),
            ('R-akceptacja-po-bledzie-uruchamiacza', 'launcher-blad-pelne', None, 'bez-kodu-uruchamiacza'))

# minimalne mutacje behawioralne (dokladnie jedna kotwica; brak kotwicy = blad infrastruktury, nie wynik)
DRUK = "    print(json.dumps({k: w.get(k) for k in ('decyzja', 'kod', 'utrwalona')}))\n"
MUTANTY_NARZEDZIA = {
    'brak-stdout': [(DRUK, "    pass\n")],
    'stdout-znieksztalcony': [(DRUK, "    print('{\"decyzja\": \"AKCEPTACJA-AWARYJNA\", \"kod\": 0')\n")],
    'plik-znieksztalcony': [("                json.dump(dict(w, kod=KODY_DECYZJI[w['decyzja']]), f, indent=1, sort_keys=True)\n",
                             "                f.write('{\"decyzja\": ')\n")],
    'kod-niezgodny': [("    return w['kod']\n\n\nif __name__", "    return 0\n\n\nif __name__")],
    'stdout-niezgodny': [(DRUK, "    print(json.dumps({'decyzja': 'AKCEPTACJA-AWARYJNA', 'kod': 0, 'utrwalona': True}))\n"),
                         ("    return w['kod']\n\n\nif __name__", "    return 0\n\n\nif __name__")],
}
MUTANTY_SKRYPTU = {
    'dossier-v2': [('DOS="$SES/$SESJA"\n', 'DOS="$SES"\n')],
    'bez-kodu-uruchamiacza': [('elif [ "$RS" -ne 0 ] && [ "$RD" -eq 0 ]; then\n', 'elif false; then\n')],
}
# v3.3 (--przestrzen): te same klasy + kontrole przestrzeni nazw sesji
MUTANTY_SKRYPTU_33 = {
    'dossier-v2': [('DOS="$SES/$SESJA"; ', 'DOS="$SES"; ')],
    'bez-kodu-uruchamiacza': [('elif [ "$RS" -ne 0 ] && [ "$RD" -eq 0 ]; then\n', 'elif false; then\n')],
    'bez-kontroli-sesji': [('[ ! -e "$DOS" ] && [ ! -L "$DOS" ] || nie', 'true || nie')],
    'bez-kontroli-dowiazan': [('  [ ! -L "$x" ] || nie "$x jest dowiazaniem"\n', '')],
    'bez-kontroli-wynikow': [('[ ! -e "$RW" ] && [ ! -L "$RW" ] || nie', 'true || nie'),
                             ('mkdir -p "$F/wyniki-sesji" && mkdir "$RW" || nie', 'mkdir -p "$RW" || nie')],
    'bez-kontroli-obciazenia': [('! compgen -G "$OB/$SESJA.*" > /dev/null || nie', 'true || nie')],
    'wyniki-scenariusza': [('WD="$RW/decyzja.json"; PR="$RW/procedura.json"',
                            'WD="$F/decyzja-$SCEN.json"; PR="$F/procedura-$SCEN.json"')],
}
REGRESJE_33 = (('R-W1-oryginal', 'brak-dowodow', 'oryginal-W1', None),
               ('R-dossier-v2', 'pelne', None, 'dossier-v2'),
               ('R-akceptacja-po-bledzie-uruchamiacza', 'launcher-blad-pelne', None, 'bez-kodu-uruchamiacza'),
               ('R-bez-kontroli-sesji', 'N-sesja-uzyta', None, 'bez-kontroli-sesji'),
               ('R-bez-kontroli-dowiazan', 'N-ses-dowiazanie', None, 'bez-kontroli-dowiazan'),
               ('R-bez-kontroli-wynikow', 'N-wyniki-istnieja', None, 'bez-kontroli-wynikow'),
               ('R-bez-kontroli-obciazenia', 'N-obciazenie-uzyte', None, 'bez-kontroli-obciazenia'),
               ('R-wyniki-scenariusza', 'pelne', None, 'wyniki-scenariusza'))


class BladInfrastruktury(Exception):
    pass


def sha(p):
    return hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest()


def git(*a):
    return subprocess.run(['git', *a], cwd=REPO, capture_output=True, text=True, check=True).stdout


def mutuj(tekst, zmiany, nazwa):
    for a, b in zmiany:
        if tekst.count(a) != 1:
            raise BladInfrastruktury(f'mutant {nazwa}: kotwica {a!r} wystepuje {tekst.count(a)}x')
        tekst = tekst.replace(a, b)
    return tekst


def migawka_hosta(wyj):
    """Stan hosta, ktorego uprzaz NIE moze zmienic (poza wlasnym katalogiem WYJSCIE)."""
    w = {'6s5a-fail_istnieje': (REPO / '.brb-build/6s5a-fail').exists(), 'pliki': {}}
    # FAIL-AUD-R: po sesjach natywnych F-H1 / F-DMA katalog istnieje legalnie (dowody historyczne) - uprzaz NIE moze go
    # zmienic: skrot listy (sciezka, rozmiar, mtime, SHA-256) calego drzewa przed == po
    ns = REPO / '.brb-build/6s5a-fail'
    lista = [(str(p.relative_to(ns)), p.stat().st_size, p.stat().st_mtime_ns, sha(p)) for p in sorted(ns.rglob('*'))
             if p.is_file() and not p.is_symlink()] if ns.exists() else []
    w['6s5a-fail_skrot'] = hashlib.sha256(json.dumps(lista).encode()).hexdigest()
    w['6s5a-fail_plikow'] = len(lista)
    for p in sorted(F.rglob('*')):
        r = p.relative_to(F)
        if p.is_file() and wyj not in p.parents and not r.parts[0].startswith('src-'):
            s = p.stat()
            w['pliki'][str(r)] = (s.st_size, s.st_mtime_ns)
    w['skrot'] = hashlib.sha256(json.dumps(w['pliki'], sort_keys=True).encode()).hexdigest()
    w['git_status'] = git('status', '--porcelain', '--untracked-files=no')
    w['qemu_procesy'] = subprocess.run(['pgrep', '-f', 'qemu-system'], capture_output=True, text=True).stdout.split()
    return w


class Kontrakty:
    """SYNTETYCZNE kontrakty dla biezacego HEAD: tozsamosc (kopia bajtowa), manifest + kontrakt awaryjny + inwentarz 32."""
    def __init__(self, wyj, zrodlo_toz, head):
        self.wyj, self.zrodlo, self.head = wyj, zrodlo_toz, head
        self.K = F / f'kontrakty-{head[:7]}'
        self.pamiec = {}

    def dla(self, scen, narzedzie_sha=None, skrypt_sha=None, zla_sesja=False):
        klucz = (scen, narzedzie_sha, skrypt_sha, zla_sesja)
        if klucz in self.pamiec:
            return self.pamiec[klucz]
        d = self.wyj / 'kontrakty-SYNTETYCZNE' / f'k{len(self.pamiec):02d}'
        (d / scen).mkdir(parents=True)
        (d / 'SYNTETYCZNE.txt').write_text(f'SYNTETYCZNE kontrakty uprzezy {klucz} - NIE do wykonania natywnego\n')
        toz_p = d / scen / f'tozsamosc-{scen}.json'
        shutil.copyfile(self.zrodlo / scen / f'tozsamosc-{scen}.json', toz_p)
        u_zr = self.zrodlo / scen / f'uklad-fail-{scen}.json'      # v3.3: uklad w katalogu kontraktow commitu narzedzi
        u_p = d / scen / u_zr.name if PRZESTRZEN else None
        if PRZESTRZEN:
            shutil.copyfile(u_zr, u_p)
        mf = MN.zbuduj(AW.WEJSCIA_NARZEDZI)
        if narzedzie_sha:
            mf['pliki']['awaryjne_6s5a.py'] = narzedzie_sha
        ka = AW.kontrakt_awaryjny(str(toz_p), scen, self.head, mf)
        if zla_sesja:
            ka['sesja'] = '../zla-sesja'
        ka_p = d / scen / f'kontrakt-awaryjny-{scen}.json'
        ka_p.write_text(json.dumps(ka, indent=1, sort_keys=True) + '\n')
        mf_p = d / 'manifest-narzedzi.json'
        mf_p.write_text(json.dumps(mf, indent=1, sort_keys=True) + '\n')
        R = F / 'artefakty' / scen
        rel = lambda p: str(p.relative_to(REPO))  # noqa: E731
        ocz = [(sha(R / 'zrodlo/system_operacyjny.bin'), rel(R / 'zrodlo/system_operacyjny.bin')),
               (sha(R / f'iso/jadro-fail-{scen}.stripped'), rel(R / f'iso/jadro-fail-{scen}.stripped')),
               (sha(R / f'iso/BursztynOS-BRB-fail-{scen}.iso'), rel(R / f'iso/BursztynOS-BRB-fail-{scen}.iso')),
               (sha(REPO / '.brb-build/uefi/brb-x64.efi'), '.brb-build/uefi/brb-x64.efi'),
               ((sha(u_p), rel(self.K / scen / u_p.name)) if PRZESTRZEN else
                (sha(R / f'uklad-fail-{scen}.json'), rel(R / f'uklad-fail-{scen}.json'))),
               (sha(R / 'pliki-instrumentacji.sha256'), rel(R / 'pliki-instrumentacji.sha256')),
               (sha(toz_p), rel(self.K / scen / toz_p.name)), (sha(ka_p), rel(self.K / scen / ka_p.name)),
               (sha(mf_p), rel(self.K / 'manifest-narzedzi.json')), (skrypt_sha, rel(SKRYPT_CEL))]
        ocz += [(h, f'narzedzia/brb/{n}') for n, h in sorted(mf['pliki'].items())]
        if len(ocz) != 32:
            raise BladInfrastruktury(f'inwentarz {len(ocz)} != 32')
        (d / f'oczekiwane-{scen}.sha256').write_text(''.join(f'{h}  {n}\n' for h, n in ocz))
        self.pamiec[klucz] = (d, ka)
        return d, ka


def przypadek(kat, scen, oc, skrypt, narzedzie, kontr, dozwolone):
    kat.mkdir(parents=True)
    (kat / 'SYNTETYCZNE.txt').write_text('SYNTETYCZNY przebieg uprzezy 6-S.5a-FAIL-PROC - NIE jest sesja natywna\n')
    wi = []
    narz_sha = None
    if narzedzie is not None:
        wi += ['--ro-bind', str(narzedzie), str(NARZ / 'awaryjne_6s5a.py')]
        narz_sha = sha(narzedzie)
    d, ka = kontr.dla(scen, narz_sha, sha(skrypt), oc.get('zla_sesja', False))
    mi = kat / 'meminfo-SYNTETYCZNE'
    mi.write_text(re.sub(r'^MemAvailable:\s+\d+ kB$', 'MemAvailable:    8388608 kB',
                         pathlib.Path('/proc/meminfo').read_text(), count=1, flags=re.M))
    brb = REPO / '.brb-build'
    a = ['--ro-bind', '/', '/', '--dev-bind', '/dev', '/dev', '--dev-bind', '/dev/null', '/dev/kvm', '--proc', '/proc',
         '--ro-bind', str(mi), '/proc/meminfo', '--tmpfs', '/tmp']
    for q in sorted(pathlib.Path('/usr/bin').glob('qemu-system-*')):
        a += ['--ro-bind', str(INTEG / 'stuby/straznik-qemu'), str(q)]
    a += ['--tmpfs', str(brb), '--ro-bind', str(brb / 'uefi'), str(brb / 'uefi'),
          '--dir', str(F), '--ro-bind', str(F / 'artefakty'), str(F / 'artefakty'),
          '--ro-bind', str(d), str(kontr.K), '--dir', str(N), '--ro-bind', str(skrypt), str(SKRYPT_CEL),
          '--ro-bind', str(INTEG), str(INTEG), '--bind', str(kat), str(kat)] + wi
    a += ['--unshare-pid', '--unshare-net', '--die-with-parent', '--chdir', str(REPO),
          '--setenv', 'PATH', f'{INTEG}/stuby:/usr/bin:/bin', '--setenv', 'UPRZAZ_KAT', str(kat),
          '--setenv', 'UPRZAZ_DOSSIER', oc['dossier'], '--setenv', 'UPRZAZ_SCEN', scen,
          '--setenv', 'UPRZAZ_ZMIANY_DOZWOLONE', ':'.join(dozwolone)]
    if PRZESTRZEN:
        a += ['--setenv', 'UPRZAZ_HISTORIA', oc.get('historia', 'historia'), '--setenv', 'UPRZAZ_ID_OBCIAZENIA', ka['sesja']]
    polecenie = ['bash', str(INTEG / 'wewnatrz.sh'), scen, str(kat)]   # bez 'qemu-system' w linii polecen (bramka pgrep)
    r, w = os.pipe()
    os.write(w, b'\0'.join(x.encode() for x in a) + b'\0')
    os.close(w)
    t0 = time.monotonic()
    p = subprocess.run(['bwrap', '--args', str(r)] + polecenie, pass_fds=(r,), capture_output=True, timeout=600)
    os.close(r)
    (kat / 'bwrap.out').write_bytes(p.stdout + p.stderr)
    return ka, round(time.monotonic() - t0, 1)


def czytaj_json(p, ostatnia_linia=False):
    try:
        t = pathlib.Path(p).read_text()
        return json.loads(t.strip().splitlines()[-1] if ostatnia_linia else t)
    except (OSError, ValueError, IndexError):
        return None


def ocen(kat, scen, oc, ka):
    """Oczekiwania przypadku -> lista niespelnionych (pusta = PASS). Nigdy sam kod != 0 jako sukces."""
    wyj = (kat / 'wyjscie.log').read_text(errors='replace') if (kat / 'wyjscie.log').exists() else ''
    kod = int((kat / 'kod.txt').read_text()) if (kat / 'kod.txt').exists() else None
    tm = czytaj_json(kat / 'timeout.json')
    po = kat / 'po/6s5a-fail'
    adapter = [str(pathlib.Path(x).relative_to('.brb-build/6s5a-fail')) for x in (tm or {}).get('dossier_utworzone_przez_adapter', [])]
    hp, hpo = czytaj_json(kat / 'historia-przed.json'), czytaj_json(kat / 'historia-po.json')
    hist = {str(pathlib.Path(x).relative_to('.brb-build/6s5a-fail')) for x in (hp or {}).get('historyczne_katalogi_dossier', [])}
    decyzje = sorted(d for d in (str(p.parent.relative_to(po)) for p in po.rglob('decyzja-awaryjna.json'))
                     if d not in hist) if po.exists() else []
    if PRZESTRZEN:
        pr_p, wd_p = kat / 'po/wyniki-sesji' / ka['sesja'] / 'procedura.json', kat / 'po/wyniki-sesji' / ka['sesja'] / 'decyzja.json'
    else:
        pr_p, wd_p = kat / 'po' / f'procedura-{scen}.json', kat / 'po' / f'decyzja-{scen}.json'
    pr = czytaj_json(pr_p)
    wd = czytaj_json(wd_p, True)
    plik = czytaj_json(po / adapter[0] / 'decyzja-awaryjna.json') if adapter else None
    b = []
    if PRZESTRZEN:
        if (kat / 'kod.txt').exists() and (kat / 'kod.txt').read_text().strip() == '98':
            raise BladInfrastruktury(f'{kat}: przygotowanie stanu historycznego nieudane')
        if not hp or not hpo or hp.get('skroty') != hpo.get('skroty'):
            b.append('stan historyczny / kolizyjny zmieniony, usuniety albo nieodczytany (skroty przed != po)')
    if (kat / 'QEMU-WYWOLANE').exists():
        b.append('STRAZNIK: proba uruchomienia prawdziwego QEMU')
    if kod != oc['kod']:
        b.append(f'kod wyjscia {kod} != oczekiwany {oc["kod"]}')
    if kod == 0 and oc['kod'] != 0:
        b.append('AKCEPTACJA w przypadku, ktory nie moze byc akceptacja')
    if oc.get('blokada'):
        if tm is not None:
            b.append('krok 6 (uruchamiacz) wywolany mimo blokady przed startem')
        if not re.search(r'^BLOCKED: .*' + re.escape(oc['blokada']), wyj, re.M):
            b.append(f'brak BLOCKED "{oc["blokada"]}" przed startem')
        if pr is not None or wd_p.exists() or (PRZESTRZEN and (kat / 'po/wyniki-sesji' / ka['sesja']).exists()
                                                and oc.get('historia') != 'historia+wyniki-istnieja'):
            b.append('pliki procedury powstaly mimo blokady')
        return b, kod, pr, adapter, decyzje
    if 'Traceback' in wyj.split('\nSTART ', 1)[-1]:
        b.append('wyjatek Pythona (Traceback) w krokach 6-7')
    if not isinstance(pr, dict) or pr.get('format') != 'bursztyn-procedura-awaryjna-6s5a':
        b.append(f'brak / zly procedura-{scen}.json')
        return b, kod, pr, adapter, decyzje
    ocz = {'kod_wyjscia': oc['kod'], 'wynik': oc['wynik'], 'kod_decyzji': oc['kod_decyzji'], 'sesja': ka['sesja'],
           'scenariusz': scen, 'akceptacja_procedury': oc['kod'] == 0}
    if 'kod_sesji' in oc:
        ocz['kod_sesji'] = oc['kod_sesji']
    for k, v in ocz.items():
        if pr.get(k) != v:
            b.append(f'procedura.{k} = {pr.get(k)!r} != {v!r}')
    if pr.get('dossier') != f'.brb-build/6s5a-fail/sesja-{scen}/{ka["sesja"]}':
        b.append(f'procedura.dossier {pr.get("dossier")} != sesja kontraktu')
    if oc.get('powod'):
        if oc['powod'] not in (pr.get('powod') or ''):
            b.append(f'powod {pr.get("powod")!r} nie zawiera {oc["powod"]!r}')
    elif pr.get('powod') is not None:
        b.append(f'nieoczekiwany powod {pr.get("powod")!r}')
    if re.findall(r'^PROCEDURA .*$', wyj, re.M)[-1:] != [f'PROCEDURA {scen}{" " + ka["sesja"] if PRZESTRZEN else ""}: '
                                                         f'{oc["wynik"]} kod={oc["kod"]}'
                                                         + (f' ({pr.get("powod")})' if pr.get('powod') else '')]:
        b.append('linia PROCEDURA niezgodna z procedura-SCEN.json')
    if oc.get('konflikt') and oc['konflikt'] not in pr.get('konflikt', []):
        b.append(f'konflikt nie zapisany jawnie: {pr.get("konflikt")}')
    if oc['kod'] == pr.get('kod_decyzji') and pr.get('konflikt'):
        b.append(f'nieoczekiwany konflikt {pr.get("konflikt")}')
    sur = oc.get('surowa', oc.get('decyzja'))
    if 'surowa_stdout' in oc or sur:
        sv = pr.get('decyzja_surowa_stdout')
        sv = sv.get('decyzja') if isinstance(sv, dict) else sv
        if sv != oc.get('surowa_stdout', sur):
            b.append(f'surowa decyzja stdout {sv!r} != {oc.get("surowa_stdout", sur)!r} (nie zachowana)')
    if 'surowa_dossier' in oc or sur:
        if pr.get('decyzja_surowa_dossier') != oc.get('surowa_dossier', sur):
            b.append(f'surowa decyzja dossier {pr.get("decyzja_surowa_dossier")!r} != {oc.get("surowa_dossier", sur)!r}')
    if oc.get('decyzja'):   # decyzja polityki: stdout == plik w dossier ADAPTERA, schemat, wiazanie, niezmiennik kodu
        if decyzje != adapter or len(adapter) != 1:
            b.append(f'katalog decyzji {decyzje} != katalog dossier adaptera {adapter}')
        if not isinstance(wd, dict) or (wd.get('decyzja'), wd.get('kod')) != (oc['decyzja'], oc['kod_decyzji']):
            b.append(f'stdout decyzji {wd} != {oc["decyzja"]}/{oc["kod_decyzji"]}')
        if not isinstance(plik, dict):
            b.append('brak / nieczytelna decyzja w dossier adaptera')
        else:
            if set(plik) != KLUCZE:
                b.append(f'schemat decyzji: klucze {sorted(set(plik) ^ KLUCZE)}')
            if (plik.get('decyzja'), plik.get('kod')) != (oc['decyzja'], AW.KODY_DECYZJI[oc['decyzja']]):
                b.append(f'decyzja w dossier {plik.get("decyzja")}/{plik.get("kod")}')
            if (plik.get('sesja'), plik.get('scenariusz'), plik.get('polityka')) != (ka['sesja'], scen, AW.POLITYKA):
                b.append('decyzja niezwiazana z sesja / scenariuszem / polityka kontraktu')
            if oc.get('braki') and not any(oc['braki'] in x for x in plik.get('braki', [])):
                b.append(f'braki decyzji nie wskazuja {oc["braki"]!r}')
            if oc.get('odrzucenia') and not any(oc['odrzucenia'] in x for x in plik.get('odrzucenia', [])):
                b.append(f'odrzucenia decyzji nie wskazuja {oc["odrzucenia"]!r}')
            war = (WARUNKI_V2 if PRZESTRZEN else WARUNKI)[scen]
            if oc.get('komplet') and len(plik.get('spelnione', [])) != war:
                b.append(f'spelnione warunki {len(plik.get("spelnione", []))} != {war} (polityka zmieniona?)')
    if oc.get('podrobka'):
        if not adapter or not isinstance(plik, dict) or plik.get('PODROBKA_SYNTETYCZNA') is not True:
            b.append('istniejaca decyzja zmieniona / nadpisana')
        if pr.get('decyzja_dossier_istniala_przed_decyzja') is not True or wd_p.exists():
            b.append('istniejaca decyzja nie oznaczona albo narzedzie decyzji wywolane')
    for dd in adapter:
        if not (po / dd / 'SYNTETYCZNE.txt').is_file():
            b.append(f'dossier {dd} bez znacznika SYNTETYCZNE')
    return b, kod, pr, adapter, decyzje


def main():
    a = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    a.add_argument('wyjscie')
    a.add_argument('--skrypt', required=True)
    a.add_argument('--v2')
    a.add_argument('--zestaw', choices=('podstawowy', 'regresje', 'wszystko'), default='wszystko')
    a.add_argument('--kontrakty-tozsamosci', default=str(F / 'kontrakty-0953255'))
    a.add_argument('--zmiany-dozwolone', default='')
    a.add_argument('--przestrzen', action='store_true', help='FAIL-AUD-R: oczekiwania skryptu v3.3 (przestrzen nazw sesji)')
    a.add_argument('--zestaw-przestrzen', action='store_true', help='z --przestrzen: dodatkowo kolizje przestrzeni nazw')
    o = a.parse_args()
    global PRZESTRZEN
    PRZESTRZEN = o.przestrzen
    wyj = pathlib.Path(o.wyjscie).resolve()
    if (REPO / '.brb-build') not in wyj.parents or wyj.exists():
        print(f'BLAD-INFRASTRUKTURY: WYJSCIE musi lezec w .brb-build i nie istniec: {wyj}')
        return 3
    if shutil.which('bwrap') is None:
        print('BLAD-INFRASTRUKTURY: brak bwrap')
        return 3
    skrypt = pathlib.Path(o.skrypt).resolve()
    dozwolone = [x for x in o.zmiany_dozwolone.split(':') if x]
    head = git('rev-parse', 'HEAD').strip()
    wyj.mkdir()
    (wyj / 'SYNTETYCZNE.txt').write_text('SYNTETYCZNA kampania uprzezy 6-S.5a-FAIL-PROC - NIE jest dowodem natywnym\n')
    przed = migawka_hosta(wyj)
    niezadekl = [l for l in przed['git_status'].splitlines() if l[3:] not in dozwolone]
    if niezadekl:
        print(f'BLAD-INFRASTRUKTURY: zmiany sledzone spoza deklaracji: {niezadekl}')
        return 3
    kontr = Kontrakty(wyj, pathlib.Path(o.kontrakty_tozsamosci), head)
    narz = wyj / 'narzedzia-mutanty'
    narz.mkdir()
    zrodlo_narz = (NARZ / 'awaryjne_6s5a.py').read_text()
    pliki_narz = {}
    for n, zm in MUTANTY_NARZEDZIA.items():
        pliki_narz[n] = narz / n / 'awaryjne_6s5a.py'
        pliki_narz[n].parent.mkdir()
        pliki_narz[n].write_text(mutuj(zrodlo_narz, zm, n))
    pliki_narz['oryginal-W1'] = narz / 'oryginal-W1' / 'awaryjne_6s5a.py'
    pliki_narz['oryginal-W1'].parent.mkdir()
    pliki_narz['oryginal-W1'].write_text(git('show', f'{BAZA_W1}:narzedzia/brb/awaryjne_6s5a.py'))
    zrodlo_skr = skrypt.read_text()
    pliki_skr = {}
    for n, zm in (MUTANTY_SKRYPTU_33 if PRZESTRZEN else MUTANTY_SKRYPTU).items():
        pliki_skr[n] = wyj / 'skrypty-mutanty' / n / 'preflight-i-sesja-f.sh'
        pliki_skr[n].parent.mkdir(parents=True)
        pliki_skr[n].write_text(mutuj(zrodlo_skr, zm, n))
    plan = []
    if o.zestaw in ('podstawowy', 'wszystko'):
        plan += [('podstawowy', c, s, skrypt, PRZYPADKI[c].get('narzedzie'), False) for c in PODSTAWOWY for s in SCEN]
    if PRZESTRZEN and o.zestaw_przestrzen:
        plan += [('przestrzen', c, s, skrypt, None, False) for c in PRZESTRZEN_PRZYPADKI for s in SCEN]
    if o.zestaw in ('regresje', 'wszystko'):
        plan += [('regresje', f'{n}:{c}', s, pliki_skr[ms] if ms else skrypt, nz, True)
                 for n, c, nz, ms in (REGRESJE_33 if PRZESTRZEN else REGRESJE) for s in SCEN]
        if o.v2:
            plan += [('regresje', 'R-v2-historyczny:pelne', s, pathlib.Path(o.v2).resolve(), None, True) for s in SCEN]
    wyniki = []
    for zestaw, nazwa, s, skr, nz, wykrycie in plan:
        c = nazwa.split(':')[-1]
        oc = PRZYPADKI[c]
        kat = wyj / zestaw / nazwa.replace(':', '__') / s
        ka, czas = przypadek(kat, s, oc, skr, pliki_narz[nz] if nz else None, kontr, dozwolone)
        b, kod, pr, adapter, decyzje = ocen(kat, s, oc, ka)
        if wykrycie:
            wynik = 'WYKRYTO' if b else 'NIEWYKRYTO'
        else:
            wynik = 'PASS' if not b else 'FAIL'
        wyniki.append({'zestaw': zestaw, 'przypadek': nazwa, 'scenariusz': s, 'skrypt_sha256': sha(skr),
                       'narzedzie': nz or 'biezace', 'kod': kod, 'oczekiwany_kod': oc['kod'], 'wynik': wynik,
                       'niespelnione': b, 'procedura': pr, 'dossier_adaptera': adapter, 'katalog_decyzji': decyzje,
                       'czas_s': czas})
        print(f'{zestaw:10} {nazwa:45} {s:5} kod={kod} ocz={oc["kod"]} {wynik}' + (f' :: {"; ".join(b)}' if b else ''),
              flush=True)
    po = migawka_hosta(wyj)
    host = {'6s5a-fail_przed': przed['6s5a-fail_istnieje'], '6s5a-fail_po': po['6s5a-fail_istnieje'],
            '6s5a-fail_skrot_przed': przed['6s5a-fail_skrot'], '6s5a-fail_skrot_po': po['6s5a-fail_skrot'],
            '6s5a-fail_plikow': po['6s5a-fail_plikow'],
            'pliki_przygotowania_niezmienione': przed['skrot'] == po['skrot'], 'skrot_przed': przed['skrot'],
            'skrot_po': po['skrot'], 'git_status_przed': przed['git_status'], 'git_status_po': po['git_status'],
            'qemu_procesy_przed': przed['qemu_procesy'], 'qemu_procesy_po': po['qemu_procesy'],
            'qemu_wywolane': sorted(str(p) for p in wyj.rglob('QEMU-WYWOLANE'))}
    host_ok = (host['6s5a-fail_przed'] == host['6s5a-fail_po'] and
               host['6s5a-fail_skrot_przed'] == host['6s5a-fail_skrot_po'] and host['pliki_przygotowania_niezmienione']
               and host['git_status_przed'] == host['git_status_po'] and not host['qemu_wywolane'])
    pods = {}
    for w in wyniki:
        pods.setdefault(w['zestaw'], {}).setdefault(w['wynik'], 0)
        pods[w['zestaw']][w['wynik']] += 1
    ok = host_ok and all(w['wynik'] in ('PASS', 'WYKRYTO') for w in wyniki)
    rap = {'SYNTETYCZNE': True, 'uwaga': 'SYNTHETIC PASS IS NOT NATIVE PASS', 'head': head, 'skrypt': str(skrypt),
           'skrypt_sha256': sha(skrypt), 'narzedzie_sha256': sha(NARZ / 'awaryjne_6s5a.py'),
           'narzedzia_mutanty': {n: sha(p) for n, p in pliki_narz.items()},
           'skrypty_mutanty': {n: sha(p) for n, p in pliki_skr.items()}, 'zmiany_dozwolone': dozwolone,
           'przestrzen_v33': PRZESTRZEN, 'kontrakty_tozsamosci': str(o.kontrakty_tozsamosci),
           'host': host, 'host_ok': host_ok, 'podsumowanie': pods, 'wynik': 'PASS' if ok else 'FAIL', 'wyniki': wyniki}
    with open(wyj / 'wyniki-SYNTETYCZNE.json', 'x') as f:
        json.dump(rap, f, indent=1, sort_keys=True)
    print(json.dumps({'podsumowanie': pods, 'host_ok': host_ok, 'wynik': rap['wynik']}, indent=1))
    return 0 if ok else 1


if __name__ == '__main__':
    try:
        sys.exit(main())
    except BladInfrastruktury as e:
        print(f'BLAD-INFRASTRUKTURY: {e}')
        sys.exit(3)
