#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-V5: utwardzone (fail-closed) przygotowanie sesji natywnej - zastepuje skrypty kontrakt.sh
i preflight/przeglad_pt.py z V4-NAT (ktore drukowaly kody wyjscia i nie przerywaly po porazce).

Podkomendy:
  przeglad-pt --plan BIN --pula N --wyjscie J.json ETYKIETA=ELF...
      zapotrzebowanie na PT okna obrazu dla dopuszczalnych baz BRB (te same bazy co V4-NAT). SUKCES wylacznie gdy
      KAZDE wywolanie planu: kod 0, wyjscie = poprawny obiekt JSON, uklad == 'OK', zbuduj_dolne_4gib is True,
      potrzebne_pt calkowite i <= pula; nm z kodem 0 i komplet symboli; co najmniej jedna baza na ELF. Kazda inna
      sytuacja (blad podprocesu, brak / znieksztalcony wynik, plan nieudany, przekroczona pula) = PORAZKA, kod 1.
  kontrakt --wyjscie KAT (nie moze istniec) --elf --stripped --iso --efi --uklad --instrumentacja --commit
           --narzedzia-commit --sesja --sesja-proba --punkty --sledzenie
      1) swiezy katalog; 2) manifest narzedzi (kod 0, poprawny JSON, zgodny z dyskiem); 3) dwa kontrakty (kod 0,
      wczytaj_kontrakt_tozsamosci bez bledow, KAZDA tozsamosc obowiazkowa przeliczona niezaleznie z plikow);
      4) proba na sucho na ZWERYFIKOWANYM kontrakcie proby: kod DOKLADNIE 10 (KOD_NA_SUCHO) i JSON z kod_wyjscia 10;
      5) dopiero wtedy robocze/ -> zatwierdzone/ i procedura.json (skroty zatwierdzonych plikow). Po pierwszej
      porazce: BLAD.json, brak zatwierdzone/ i procedura.json, kod 1. Poprzednie kontrakty nie sa dotykane.
  weryfikuj --procedura P.json
      ponowne przeliczenie skrotow kontraktow i artefaktow z procedura.json (procedura natywna wolno uruchomic
      wylacznie na plikach zweryfikowanych tu i teraz). Kod 0 tylko przy pelnej zgodnosci.
"""
import argparse
import hashlib
import json
import pathlib
import re
import subprocess
import sys

KAT = pathlib.Path(__file__).resolve().parent
KORZEN = KAT.parents[1]
WERSJA = 'przygotowanie-kvm3v5-1'
KOD_NA_SUCHO = 10
SYM = ('__kernel_start', '__boot_end', '__text_start', '__text_end', '__rodata_start', '__rodata_end', '__data_start',
       '__kernel_dynamic_end', '__kernel_end')
RE_SHA1 = re.compile(r'^[0-9a-f]{40}$')
LIMIT_PODPROCESU_S = 600


class Porazka(Exception):
    pass


def uruchom(cmd, **kw):   # punkt podmiany w testach
    kw.setdefault('timeout', LIMIT_PODPROCESU_S)
    return subprocess.run(cmd, capture_output=True, text=True, **kw)


def sha256_pliku(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


# ---------------------------------------------------------------- przeglad PT
def bazy_dla(rozm):
    bazy = [0x7D000000 + k * 0x1000 for k in range(512)]
    bazy += [0x40000000 + k * 0x1000 for k in range(512)]
    bazy += [0x100000 + k * 0x1000 for k in range((0x2000000 - 0x100000) // 0x1000)]
    gora = (0x100000000 - rozm) & ~0xFFF
    bazy += [gora - k * 0x1000 for k in range(1024)]
    bazy += [0x3FE00000 + k * 0x1000 for k in range(1024)]
    return sorted(set(b for b in bazy if 0 < b and b + rozm <= 0x100000000))


def symbole_elf(elf):
    r = uruchom(['x86_64-linux-gnu-nm', str(elf)])
    if r.returncode != 0:
        raise Porazka(f'nm {elf}: kod {r.returncode}')
    s = {}
    for linia in r.stdout.splitlines():
        p = linia.split()
        if len(p) == 3:
            s[p[2]] = p[0]
    braki = [n for n in SYM if n not in s]
    if braki:
        raise Porazka(f'{elf}: brak symboli {braki}')
    try:
        w = {n: int(s[n], 16) for n in SYM}
    except ValueError as e:
        raise Porazka(f'{elf}: symbol niepoprawny ({e})') from None
    if w['__kernel_end'] <= w['__kernel_start']:
        raise Porazka(f'{elf}: __kernel_end <= __kernel_start')
    return s, w


def ocen_plan(r, pula):
    """Wynik jednego wywolania planu -> (potrzebne_pt, regiony) albo Porazka."""
    if r.returncode != 0:
        raise Porazka(f'plan: kod {r.returncode}')
    try:
        j = json.loads(r.stdout)
    except ValueError as e:
        raise Porazka(f'plan: znieksztalcony wynik ({e})') from None
    if not isinstance(j, dict):
        raise Porazka('plan: wynik nie jest obiektem')
    if j.get('uklad') != 'OK':
        raise Porazka(f'plan: uklad {j.get("uklad")!r}')
    p = j.get('potrzebne_pt')
    if type(p) is not int or p <= 0:
        raise Porazka(f'plan: potrzebne_pt {p!r}')
    if j.get('zbuduj_dolne_4gib') is not True:
        raise Porazka('plan: zbuduj_dolne_4gib != true')
    if p > pula:
        raise Porazka(f'plan: potrzebne_pt {p} > pula {pula}')
    return p, j.get('regiony_pt')


def przeglad_pt(plan, pula, elfy):
    if type(pula) is not int or pula <= 0:
        raise Porazka(f'pula {pula!r}')
    if not elfy:
        raise Porazka('brak ELF do przegladu')
    wynik = {}
    for et, elf in elfy:
        s, w = symbole_elf(elf)
        rozm = w['__kernel_end'] - w['__kernel_start']
        args = [s[n] for n in SYM]
        bazy = bazy_dla(rozm)
        if not bazy:
            raise Porazka(f'{et}: brak dopuszczalnych baz')
        hist, maks, przyk = {}, 0, None
        for b in bazy:
            try:
                p, reg = ocen_plan(uruchom([str(plan), str(pula), f'{b:x}', *args]), pula)
            except Porazka as e:
                raise Porazka(f'{et} baza {b:#x}: {e}') from None
            hist[p] = hist.get(p, 0) + 1
            if p > maks:
                maks, przyk = p, (hex(b), reg)
        if sum(hist.values()) != len(bazy):
            raise Porazka(f'{et}: policzono {sum(hist.values())} z {len(bazy)} baz')
        wynik[et] = {'elf': str(elf), 'kernel_end': hex(w['__kernel_end']), 'rozmiar_okna': hex(rozm),
                     'liczba_baz': len(bazy), 'histogram': {str(k): v for k, v in sorted(hist.items())},
                     'maks_pt': maks, 'przyklad_maks': przyk}
    return wynik


# ---------------------------------------------------------------- kontrakt
def wczytaj_json(p, opis):
    try:
        return json.loads(pathlib.Path(p).read_text(encoding='utf-8'))
    except (OSError, ValueError) as e:
        raise Porazka(f'{opis}: {e}') from None


def tozsamosci_oczekiwane(o, uklad):
    import uklad_jadra_kvm3 as UK
    return {'commit': o.commit, 'narzedzia_commit': o.narzedzia_commit, 'rodzaj_artefaktu': 'diagnostyczny',
            'elf_sha256': sha256_pliku(o.elf), 'stripped_sha256': sha256_pliku(o.stripped),
            'iso_sha256': sha256_pliku(o.iso), 'efi_sha256': sha256_pliku(o.efi),
            'instrumentacja_sha256': sha256_pliku(o.instrumentacja), 'uklad_sha256': UK.kanoniczny(uklad),
            'adapter_sha256': sha256_pliku(KAT / 'sesja_kvm3_6s5a.py'),
            'punkty': [x for x in o.punkty.split(',') if x], 'sledzenie': [x for x in o.sledzenie.split(',') if x]}


def sprawdz_kontrakt(sciezka, sesja, ocz, manifest):
    import migawka_6s5a as M
    k, b = M.wczytaj_kontrakt_tozsamosci(sciezka)
    if b or k is None:
        raise Porazka(f'kontrakt {sesja}: {b}')
    if k.get('wersja_kontraktu') != 2:
        raise Porazka(f'kontrakt {sesja}: wersja_kontraktu != 2')
    if k.get('sesja') != sesja:
        raise Porazka(f'kontrakt {sesja}: sesja {k.get("sesja")!r}')
    for n, v in ocz.items():
        if k.get(n) != v:
            raise Porazka(f'kontrakt {sesja}: {n} {k.get(n)!r} != oczekiwane {v!r}')
    if k.get('narzedzia') != manifest:
        raise Porazka(f'kontrakt {sesja}: manifest narzedzi != zweryfikowany manifest')
    return k


def kontrakt(o):
    import manifest_narzedzi_kvm3p as MN
    wyj = pathlib.Path(o.wyjscie)
    if wyj.exists() or wyj.is_symlink():
        raise Porazka(f'{wyj} istnieje (wymagany swiezy katalog; poprzednie kontrakty nie sa nadpisywane)')
    for n in ('commit', 'narzedzia_commit'):
        if not isinstance(getattr(o, n), str) or not RE_SHA1.match(getattr(o, n)):
            raise Porazka(f'--{n.replace("_", "-")}: wymagane 40 hex')
    if o.sesja == o.sesja_proba:
        raise Porazka('sesja natywna i proba musza miec rozne identyfikatory')
    wyj.mkdir(parents=True)
    rob = wyj / 'robocze'
    rob.mkdir()
    kroki = []
    try:
        mf = rob / 'manifest-narzedzi.json'
        r = uruchom([sys.executable, '-I', str(KAT / 'manifest_narzedzi_kvm3p.py'), '--wyjscie', str(mf)], cwd=KORZEN)
        if r.returncode != 0 or not mf.is_file():
            raise Porazka(f'manifest: kod {r.returncode}')
        manifest = wczytaj_json(mf, 'manifest')
        bm = MN.sprawdz(manifest)
        if bm:
            raise Porazka(f'manifest niezgodny z dyskiem: {bm}')
        kroki.append('manifest')
        uklad = wczytaj_json(o.uklad, 'uklad')
        ocz = tozsamosci_oczekiwane(o, uklad)
        kontrakty = {}
        for s in (o.sesja, o.sesja_proba):
            p = rob / f'kontrakt-{s}.json'
            r = uruchom([sys.executable, '-I', str(KAT / 'kontrakt_kvm3_6s5a.py'), '--commit', o.commit,
                         '--rodzaj', 'diagnostyczny', '--elf', o.elf, '--stripped', o.stripped, '--iso', o.iso,
                         '--efi', o.efi, '--uklad', o.uklad, '--adapter', str(KAT / 'sesja_kvm3_6s5a.py'),
                         '--instrumentacja', o.instrumentacja, '--sesja', s, '--punkty', o.punkty,
                         '--narzedzia-commit', o.narzedzia_commit, '--sledzenie', o.sledzenie, '--wyjscie', str(p)],
                        cwd=KORZEN)
            if r.returncode != 0 or not p.is_file():
                raise Porazka(f'kontrakt {s}: kod {r.returncode}')
            sprawdz_kontrakt(p, s, ocz, manifest)
            kontrakty[s] = p
        kroki.append('kontrakty')
        kp = kontrakty[o.sesja_proba]
        h_proby = sha256_pliku(kp)
        r = uruchom([sys.executable, '-I', str(KAT / 'sesja_kvm3_6s5a.py'), '--kontrakt', str(kp), '--iso', o.iso,
                     '--elf', o.elf, '--stripped', o.stripped, '--efi', o.efi, '--uklad', o.uklad,
                     '--katalog', str(rob / f'{o.sesja_proba}')], cwd=KORZEN)
        (rob / f'{o.sesja_proba}.json').write_text(r.stdout or '', encoding='utf-8')
        if r.returncode != KOD_NA_SUCHO:
            raise Porazka(f'proba na sucho: kod {r.returncode} != {KOD_NA_SUCHO}')
        try:
            jp = json.loads(r.stdout)
        except ValueError as e:
            raise Porazka(f'proba na sucho: znieksztalcony JSON ({e})') from None
        if not isinstance(jp, dict) or jp.get('kod_wyjscia') != KOD_NA_SUCHO:
            raise Porazka('proba na sucho: kod_wyjscia w JSON != 10')
        if sha256_pliku(kp) != h_proby:
            raise Porazka('kontrakt proby zmienil sie w trakcie proby na sucho')
        kroki.append('proba-na-sucho')
    except Porazka as e:
        (wyj / 'BLAD.json').write_text(json.dumps({'wersja': WERSJA, 'blad': str(e), 'kroki_udane': kroki},
                                                  indent=1, ensure_ascii=False) + '\n', encoding='utf-8')
        raise
    zat = wyj / 'zatwierdzone'
    rob.rename(zat)
    pliki = {'kontrakt_sesji': zat / f'kontrakt-{o.sesja}.json', 'kontrakt_proby': zat / f'kontrakt-{o.sesja_proba}.json',
             'manifest': zat / 'manifest-narzedzi.json', 'elf': pathlib.Path(o.elf), 'stripped': pathlib.Path(o.stripped),
             'iso': pathlib.Path(o.iso), 'efi': pathlib.Path(o.efi), 'uklad': pathlib.Path(o.uklad),
             'instrumentacja': pathlib.Path(o.instrumentacja), 'adapter': KAT / 'sesja_kvm3_6s5a.py'}
    proc = {'wersja': WERSJA, 'sesja': o.sesja, 'sesja_proba': o.sesja_proba, 'commit_zrodla': o.commit,
            'narzedzia_commit': o.narzedzia_commit, 'kroki': kroki,
            'pliki': {k: {'sciezka': str(v), 'sha256': sha256_pliku(v)} for k, v in pliki.items()}}
    (wyj / 'procedura.json').write_text(json.dumps(proc, indent=1, ensure_ascii=False) + '\n', encoding='utf-8')
    return proc


def weryfikuj(sciezka):
    proc = wczytaj_json(sciezka, 'procedura')
    if not isinstance(proc, dict) or proc.get('wersja') != WERSJA or not isinstance(proc.get('pliki'), dict):
        raise Porazka('procedura: format')
    wymagane = {'kontrakt_sesji', 'kontrakt_proby', 'manifest', 'elf', 'stripped', 'iso', 'efi', 'uklad',
                'instrumentacja', 'adapter'}
    if set(proc['pliki']) != wymagane:
        raise Porazka(f'procedura: pliki {sorted(proc["pliki"])} != {sorted(wymagane)}')
    if proc.get('kroki') != ['manifest', 'kontrakty', 'proba-na-sucho']:
        raise Porazka(f'procedura: kroki {proc.get("kroki")}')
    for k, v in proc['pliki'].items():
        p = pathlib.Path(v['sciezka'])
        if not p.is_file():
            raise Porazka(f'{k}: brak pliku {p}')
        if sha256_pliku(p) != v['sha256']:
            raise Porazka(f'{k}: skrot zmieniony od zatwierdzenia')
    import manifest_narzedzi_kvm3p as MN
    bm = MN.sprawdz(wczytaj_json(proc['pliki']['manifest']['sciezka'], 'manifest'))
    if bm:
        raise Porazka(f'narzedzia na dysku != zatwierdzony manifest: {bm}')
    return proc


def main(argv=None):
    a = argparse.ArgumentParser()
    sp = a.add_subparsers(dest='cmd', required=True)
    p = sp.add_parser('przeglad-pt')
    p.add_argument('--plan', required=True)
    p.add_argument('--pula', required=True, type=int)
    p.add_argument('--wyjscie', required=True)
    p.add_argument('elfy', nargs='+')
    k = sp.add_parser('kontrakt')
    for x in ('--wyjscie', '--elf', '--stripped', '--iso', '--efi', '--uklad', '--instrumentacja', '--commit',
              '--narzedzia-commit', '--sesja', '--sesja-proba', '--punkty', '--sledzenie'):
        k.add_argument(x, required=True)
    w = sp.add_parser('weryfikuj')
    w.add_argument('--procedura', required=True)
    o = a.parse_args(argv)
    try:
        if o.cmd == 'przeglad-pt':
            elfy = []
            for s in o.elfy:
                if '=' not in s:
                    raise Porazka(f'ELF {s!r}: wymagane ETYKIETA=SCIEZKA')
                elfy.append(tuple(s.split('=', 1)))
            wyn = przeglad_pt(o.plan, o.pula, elfy)
            with open(o.wyjscie, 'x', encoding='utf-8') as f:
                json.dump({'wersja': WERSJA, 'pula': o.pula, 'sukces': True, 'elfy': wyn}, f, indent=1)
            print(json.dumps({'sukces': True, 'maks_pt': {e: v['maks_pt'] for e, v in wyn.items()}}))
        elif o.cmd == 'kontrakt':
            proc = kontrakt(o)
            print(json.dumps({'sukces': True, 'procedura': str(pathlib.Path(o.wyjscie) / 'procedura.json'),
                              'kontrakt_sesji': proc['pliki']['kontrakt_sesji']}, ensure_ascii=False))
        else:
            weryfikuj(o.procedura)
            print(json.dumps({'sukces': True, 'procedura': o.procedura}))
    except (Porazka, OSError, subprocess.SubprocessError) as e:
        print(json.dumps({'sukces': False, 'blad': f'{type(e).__name__}: {e}'}, ensure_ascii=False))
        return 1
    return 0


if __name__ == '__main__':
    sys.path.insert(0, str(KAT))
    sys.exit(main())
