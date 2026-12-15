#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-V6-AUD-R (D3): obowiazkowy lancuch akceptacji pozytywnej natywnej sesji V6 (format 5). Bez QEMU.

Dwa kroki, oba PO zatrzymaniu VM (pod uruchamiaczem, 768M/1G/swap 0, budzet audytora 640 MiB, sekwencyjnie):
  wykonaj  - weryfikacja kontraktu (v2, polityka), narzedzi (manifest kontraktu: pliki i zaladowane moduly) i artefaktow
             (ELF, stripped, ISO, EFI, uklad, adapter == kontrakt); NOWY katalog KAT/akceptacja (istniejacy = odmowa:
             wynik historyczny nie moze zasilic biezacej sesji); PELNY inwentarz polecen wyprowadzony z KONTRAKTU (nie z
             dostepnych plikow): 12 x audyt_offline_6s5a.py (natywny, kontrakt, punkt, 640 MiB), 12 x stan_v6_6s5a.py
             (--profil pozytywny-v6, kontrakt, punkt), 11 x atrybucja_tablic_6s5a.py dla kolejnych par; kazde polecenie
             wykonane sekwencyjnie; rejestr.json: rzeczywisty kod procesu + SHA-256 pliku wyniku + nonce wykonania;
             nastepnie decyzja.
  decyduj  - decyzja z rejestru i plikow (powtarzalna, tylko odczyt).
Decyzja (AVAILABLE RESULTS ARE NOT NECESSARILY COMPLETE RESULTS):
  - kontrakt == polityka (dokladnie 12 punktow w kolejnosci, plan PELNY x 11 + TYLKO_STAN wylacznie dla K5->K6);
  - przechwycenie (osobno od audytu): punkt-NN-<p>.json PRZECHWYCONY i opublikowana migawka-NN-<p> dla KAZDEGO punktu;
  - rejestr: ta sama sesja, ten sam kontrakt (SHA-256), ta sama polityka, dokladnie oczekiwany inwentarz w kolejnosci
    (brak, duplikat, nadmiar, zamiana = odrzucenie), SHA-256 kazdego pliku wyniku == rejestr (podmiana = odrzucenie);
  - kazdy wynik: poprawny JSON, znany werdykt, kod procesu ZGODNY z werdyktem JSON, tozsamosc wyniku == oczekiwany punkt,
    migawka (SHA-256 manifestu liczony z pliku), numer punktu, sesja, kontrakt; wynik innego punktu nie zaspokaja punktu;
  - 12 audytow pamieci PASS (kod 0, werdykt akceptacji PASS, tozsamosc zgodna, bez brakow), 12 inspekcji IST PASS,
    12 walidacji stanu V6 ZWALIDOWANE (profil pozytywny-v6, rozlacznosc 208 ramek ZWERYFIKOWANA), 11 atrybucji: 10
    WYJASNIONE z historia KOMPLETNA (K0..K5) + dokladnie 1 WYJASNIONE-STANOWO (CELOWO_NIEZBIERANA) dla K5->K6 z pelnym
    dowodem stanu (zgodnosc migawek, brak brakow, struktura obu migawek, magazyn zweryfikowany). CELOWO_NIEZBIERANA nie
    usprawiedliwia braku dowodu stanu ani nieudanej atrybucji stanu.
  - V6-OBS-R: kontekst obserwacji KAZDEGO punktu weryfikowany NIEZALEZNIE od adaptera (kontekst_v6_6s5a.ocen_punkt):
    sciezka A (RIP w oknie audytu z .symtab ELF) albo B (zweryfikowana sciezka powrotu: surowe rejestry punktu, bajty
    stos-NN-<p>.bin o SHA-256 z rekordu, CFI i miejsca wywolan ELF z rejestru == kontrakt, ra-1, granice instrukcji),
    wiazanie z migawka TEJ obserwacji i niezalezna translacja stron stosu z jej tablic; pola adaptera (spojnosc,
    kontekst, rip_opis) nie sa dowodem; brak = NIEKOMPLETNE, sprzecznosc = ODRZUCONE. Wymagane 12/12.
Brak przelacznika wylaczajacego IST ani kontekstu obserwacji: polityka natywna jest stala modulu. CAPTURE COMPLETE IS
NOT AUDIT PASS. Tozsamosc: polityka 'kvm3-v6-pozytywna-natywna-obs-r' (historyczna 'kvm3-v6-pozytywna-natywna' -
decyzja kvm-3-v6 bez zmian; rejestr historyczny nie spelnia biezacej polityki, a sesja kvm-3-v6 nie ma bajtow stosu).
Kody: 0 AKCEPTACJA-NATYWNA, 1 ODRZUCONE (wykazane niepowodzenie), 2 NIEKOMPLETNE (brak / znieksztalcony / niezgodny
dowod), 64 bledne argumenty. Tylko polityka natywna (stala) daje AKCEPTACJA-NATYWNA.
Uzycie: akceptacja_kvm3v6.py wykonaj --katalog SESJA --kontrakt K.json --elf E --stripped J --iso I --efi B --uklad U
        akceptacja_kvm3v6.py decyduj --katalog SESJA --kontrakt K.json
"""
import argparse
import dataclasses
import hashlib
import json
import pathlib
import secrets
import struct
import subprocess
import sys
import time

KAT_NARZEDZI = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(KAT_NARZEDZI))
import migawka_6s5a as M  # noqa: E402
import kontekst_v6_6s5a as KX  # noqa: E402

FORMAT_REJESTRU = 'bursztyn-rejestr-akceptacji-kvm3v6'
KATALOG_WYNIKOW = 'akceptacja'
BUDZET_AUDYTORA_MIB = 640
LIMIT_POLECENIA_S = 1800
NARZEDZIE = {'audyt': 'audyt_offline_6s5a.py', 'stan': 'stan_v6_6s5a.py', 'atrybucja': 'atrybucja_tablic_6s5a.py'}
# werdykt JSON -> dopuszczalne kody procesu (zgodnosc kod <-> werdykt)
KODY_AUDYTU = {'PASS': {0}, 'PASS-SYNTETYCZNY': {10}, 'FAIL': {1}, 'NIEKOMPLETNE': {2, 3, 130}}
KODY_STANU = {'ZDEKODOWANE': {0}, 'ZWALIDOWANE': {0}, 'NARUSZENIE': {1}, 'NIEKOMPLETNE': {2}}
KODY_ATRYBUCJI = {'WYJASNIONE': {0}, 'NIEWYJASNIONE': {1}, 'NIEKOMPLETNE': {2, 3}, 'WYJASNIONE-STANOWO': {4}}
KOD_DECYZJI = {'AKCEPTACJA-NATYWNA': 0, 'AKCEPTACJA-TESTOWA': 0, 'ODRZUCONE': 1, 'NIEKOMPLETNE': 2}


@dataclasses.dataclass(frozen=True)
class Polityka:
    nazwa: str
    punkty: tuple
    sledzenie: tuple
    rodzaj_artefaktu: str = 'diagnostyczny'
    format_diag: int = 5

    def __post_init__(self):
        n = len(self.punkty)
        if n < 2 or len(self.sledzenie) != n or len(set(self.punkty)) != n or \
                any(s not in ('PELNY', 'TYLKO_STAN') for s in self.sledzenie) or self.sledzenie[0] != 'PELNY' or \
                'TYLKO_STAN' in self.sledzenie[:-1]:
            raise ValueError('polityka: punkty / plan sledzenia niepoprawne (TYLKO_STAN wylacznie dla ostatniego przedzialu)')

    def przedzialy(self):
        """[(i, przed, po, 'PELNY'|'TYLKO_STAN')] dla i = 1..n-1 (tryb epoki punktu po)."""
        return [(i, self.punkty[i - 1], self.punkty[i], self.sledzenie[i]) for i in range(1, len(self.punkty))]


PUNKTY_V6 = ('K0-baza', 'K1-A-B-zywe', 'K2-po-zakonczeniu-A', 'K2b-po-zakonczeniu-B', 'K3-po-F1', 'K4-F2-stan-terminalny',
             'T1-po-klonach-odniesienia', 'T2-po-aktywacji-k0', 'T3-po-aktywacji-k1', 'T4-po-aktywacji-k2',
             'K5-po-aktywacjach-regionow', 'K6-koniec')
POLITYKA_HISTORYCZNA_V6 = 'kvm3-v6-pozytywna-natywna'   # kvm-3-v6 (2026-12-11): bez weryfikacji kontekstu obserwacji
POLITYKA_NATYWNA_V6 = Polityka('kvm3-v6-pozytywna-natywna-obs-r', PUNKTY_V6, ('PELNY',) * 11 + ('TYLKO_STAN',))


def sha256_pliku(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def nazwa_migawki(i, p):
    return f'migawka-{i:02d}-{p}'


def polecenia(kat, sciezka_kontraktu, polityka=POLITYKA_NATYWNA_V6):
    """PELNY oczekiwany inwentarz (z polityki == kontraktu), w kolejnosci wykonania. Sciezki bezwzgledne."""
    kat, k = pathlib.Path(kat).resolve(), str(pathlib.Path(sciezka_kontraktu).resolve())
    w = kat / KATALOG_WYNIKOW
    out = []
    for i, p in enumerate(polityka.punkty):
        mg = str(kat / nazwa_migawki(i, p))
        out.append({'id': f'audyt-{i:02d}', 'rodzaj': 'audyt', 'punkty': [i], 'migawki': [mg],
                    'wyjscie': str(w / f'audyt-{i:02d}-{p}.json'),
                    'argv': [NARZEDZIE['audyt'], mg, '--tryb', 'natywny', '--kontrakt', k, '--punkt', p,
                             '--budzet-mib', str(BUDZET_AUDYTORA_MIB), '--wyjscie', str(w / f'audyt-{i:02d}-{p}.json')]})
        out.append({'id': f'stan-{i:02d}', 'rodzaj': 'stan', 'punkty': [i], 'migawki': [mg],
                    'wyjscie': str(w / f'stan-{i:02d}-{p}.json'),
                    'argv': [NARZEDZIE['stan'], mg, '--profil', 'pozytywny-v6', '--kontrakt', k, '--punkt', p,
                             '--wyjscie', str(w / f'stan-{i:02d}-{p}.json')]})
    for i, a, b, _ in polityka.przedzialy():
        ma, mb = str(kat / nazwa_migawki(i - 1, a)), str(kat / nazwa_migawki(i, b))
        wy = str(w / f'atrybucja-{i - 1:02d}-{i:02d}.json')
        out.append({'id': f'atrybucja-{i - 1:02d}-{i:02d}', 'rodzaj': 'atrybucja', 'punkty': [i - 1, i], 'migawki': [ma, mb],
                    'wyjscie': wy, 'argv': [NARZEDZIE['atrybucja'], ma, mb, '--tryb', 'natywny', '--kontrakt', k,
                                            '--punkt-przed', a, '--punkt-po', b, '--wyjscie', wy]})
    return out


def kontrola_kontraktu(kontrakt, polityka):
    b = []
    if kontrakt.get('wersja_kontraktu', 1) != 2:
        b.append('kontrakt: wymagany v2 (manifest narzedzi, plan sledzenia)')
    if kontrakt.get('rodzaj_artefaktu') != polityka.rodzaj_artefaktu:
        b.append(f'kontrakt: rodzaj artefaktu {kontrakt.get("rodzaj_artefaktu")!r} != polityka')
    if list(kontrakt.get('punkty') or []) != list(polityka.punkty):
        b.append(f'kontrakt: punkty != polityka {polityka.nazwa} (dokladnie {len(polityka.punkty)} w kolejnosci)')
    if list(kontrakt.get('sledzenie') or []) != list(polityka.sledzenie):
        b.append('kontrakt: plan sledzenia != polityka (TYLKO_STAN wylacznie dla ostatniego przedzialu)')
    return b


def weryfikuj_artefakty(kontrakt, pliki, sciezka_ukladu):
    """Artefakty sesji == kontrakt (ELF, stripped, ISO, EFI, adapter, uklad kanoniczny z pliku). Zwraca rekord."""
    import sesja_kvm3_6s5a as S
    rek = {k: {'sciezka': str(p), 'sha256': sha256_pliku(p) if pathlib.Path(p).is_file() else None} for k, p in pliki.items()}
    rek['uklad'] = {'sciezka': str(sciezka_ukladu), 'sha256': sha256_pliku(sciezka_ukladu)}
    try:
        uklad = json.loads(pathlib.Path(sciezka_ukladu).read_text())
        bl = S.sprawdz_artefakty_startowe(kontrakt, pliki, uklad)
    except (OSError, ValueError, KeyError, TypeError) as e:
        bl = [f'artefakty: {type(e).__name__}: {e}']
    rek['bledy'] = bl
    return rek


def wykonaj(kat, sciezka_kontraktu, pliki, sciezka_ukladu, polityka=POLITYKA_NATYWNA_V6, wykonawca=None):
    """Krok 1. Zwraca (decyzja, kod). wykonawca(argv) -> (kod, wyjscie_tekst); domyslnie podproces -I narzedzia/brb."""
    kat = pathlib.Path(kat).resolve()
    kontrakt, bk = M.wczytaj_kontrakt_tozsamosci(sciezka_kontraktu)
    if bk:
        return {'werdykt': 'NIEKOMPLETNE', 'powody': [f'kontrakt: {x}' for x in bk]}, 2
    pow = kontrola_kontraktu(kontrakt, polityka) + [f'narzedzia: {x}' for x in M.sprawdz_narzedzia(kontrakt)]
    art = weryfikuj_artefakty(kontrakt, pliki, sciezka_ukladu)
    pow += [f'artefakty: {x}' for x in art['bledy']]
    if pow:
        return {'werdykt': 'NIEKOMPLETNE', 'powody': pow, 'etap': 'przed wykonaniem audytow'}, 2
    w = kat / KATALOG_WYNIKOW
    w.mkdir(exist_ok=False)                       # nowy katalog: zadnych wynikow historycznych
    if wykonawca is None:
        def wykonawca(argv):
            r = subprocess.run([sys.executable, '-I', str(KAT_NARZEDZI / argv[0]), *argv[1:]], capture_output=True, text=True,
                               timeout=LIMIT_POLECENIA_S, stdin=subprocess.DEVNULL)
            return r.returncode, (r.stdout + r.stderr)[-1500:]
    rej = {'format': FORMAT_REJESTRU, 'wersja': 1, 'sesja': kontrakt['sesja'], 'polityka': polityka.nazwa,
           'kontrakt': {'sciezka': str(pathlib.Path(sciezka_kontraktu).resolve()), 'sha256': sha256_pliku(sciezka_kontraktu)},
           'nonce': secrets.token_hex(16), 'start_unix': time.time(), 'artefakty': art,
           'narzedzia_manifest_sha256': M.sha256_json(kontrakt.get('narzedzia')), 'wpisy': []}
    for p in polecenia(kat, sciezka_kontraktu, polityka):
        e = {k: p[k] for k in ('id', 'rodzaj', 'punkty', 'migawki', 'wyjscie', 'argv')}
        if not all(pathlib.Path(x).is_dir() for x in p['migawki']):
            e.update(status='BRAK-MIGAWKI', kod=None, wyjscie_sha256=None)
        else:
            t0 = time.monotonic()
            try:
                kod, out = wykonawca(p['argv'])
            except subprocess.TimeoutExpired:
                kod, out = None, 'LIMIT CZASU'
            e.update(status='WYKONANE' if kod is not None else 'LIMIT', kod=kod, czas_s=round(time.monotonic() - t0, 2),
                     wyjscie_procesu=out[-600:],
                     wyjscie_sha256=sha256_pliku(p['wyjscie']) if pathlib.Path(p['wyjscie']).is_file() else None)
        rej['wpisy'].append(e)
        print(json.dumps({'id': e['id'], 'status': e['status'], 'kod': e['kod']}), flush=True)
    rej['koniec_unix'] = time.time()
    with open(w / 'rejestr.json', 'x', encoding='utf-8') as f:
        json.dump(rej, f, indent=1, sort_keys=True)
        f.write('\n')
    d, kod = decyduj(kat, sciezka_kontraktu, polityka)
    with open(w / 'decyzja.json', 'x', encoding='utf-8') as f:
        json.dump(d, f, indent=1, sort_keys=True, ensure_ascii=False)
        f.write('\n')
    return d, kod


# ------------------------------------------------------------------ decyzja
class Ocena:
    def __init__(self):
        self.braki, self.naruszenia = [], []

    def brak(self, x):
        self.braki.append(x)

    def naruszenie(self, x):
        self.naruszenia.append(x)


def _json(p):
    try:
        b = pathlib.Path(p).read_bytes()
        if len(b) > 64 << 20:
            return None, 'wynik > 64 MiB'
        o = json.loads(b.decode('utf-8'))
        return (o, None) if isinstance(o, dict) else (None, 'wynik nie jest obiektem JSON')
    except (OSError, UnicodeDecodeError, ValueError) as e:
        return None, f'niepoprawny JSON ({type(e).__name__})'


def tozsamosc_migawki(sciezka):
    """(manifest_sha256, artefakty) z plikow migawki: manifest -> SHA-256 metadanych zgodny -> artefakty. None gdy brak."""
    p = pathlib.Path(sciezka)
    try:
        bm = (p / 'manifest.json').read_bytes()
        man = json.loads(bm.decode('ascii'))
        bmeta = (p / 'metadane.json').read_bytes()
        if hashlib.sha256(bmeta).hexdigest() != man['pliki']['metadane.json']['sha256']:
            return None, 'metadane != manifest'
        return (hashlib.sha256(bm).hexdigest(), json.loads(bmeta.decode('ascii')).get('artefakty') or {}), None
    except (OSError, UnicodeDecodeError, ValueError, KeyError, TypeError) as e:
        return None, f'{type(e).__name__}: {e}'


def ident_zgodna(o, x, mig, i, polityka, sesja):
    """x = blok tozsamosci migawki w wyniku; mig = (manifest, artefakty) z plikow. Zwraca liste niezgodnosci."""
    b = []
    if not isinstance(x, dict):
        return ['brak tozsamosci migawki w wyniku']
    if x.get('manifest_sha256') != mig[0]:
        b.append('manifest migawki w wyniku != migawka sesji (wynik innej migawki / historyczny)')
    if x.get('punkt') is not None and x.get('punkt') != polityka.punkty[i]:
        b.append(f'punkt w wyniku {x.get("punkt")!r} != {polityka.punkty[i]!r}')
    if 'numer_punktu' in x and x.get('numer_punktu') != i:
        b.append(f'numer punktu w wyniku {x.get("numer_punktu")!r} != {i}')
    if 'sesja' in x and x.get('sesja') != sesja:
        b.append('sesja w wyniku != sesja kontraktu')
    return b


def decyduj(kat, sciezka_kontraktu, polityka=POLITYKA_NATYWNA_V6):
    """Krok 2 (tylko odczyt). Zwraca (decyzja, kod)."""
    kat = pathlib.Path(kat).resolve()
    oc = Ocena()
    d = {'polityka': polityka.nazwa, 'katalog': str(kat), 'przechwycenie': None, 'liczniki': {}}
    kontrakt, bk = M.wczytaj_kontrakt_tozsamosci(sciezka_kontraktu)
    if bk:
        d.update(werdykt='NIEKOMPLETNE', braki=[f'kontrakt: {x}' for x in bk], naruszenia=[])
        return d, 2
    ksha = sha256_pliku(sciezka_kontraktu)
    sesja = kontrakt['sesja']
    d.update(sesja=sesja, kontrakt_sha256=ksha)
    for x in kontrola_kontraktu(kontrakt, polityka):
        oc.brak(x)
    # --- przechwycenie (osobno od audytu)
    mig, przech, pkty = {}, [], {}
    for i, p in enumerate(polityka.punkty):
        nn = f'{i:02d}-{p}'
        pk, e = _json(kat / f'punkt-{nn}.json')
        if pk is None or pk.get('status') != 'PRZECHWYCONY' or pk.get('migawka') != nazwa_migawki(i, p) or \
                pk.get('punkt') != p or pk.get('numer') != i:
            przech.append(f'punkt {p}: brak przechwycenia ({e or (pk or {}).get("status")})')
            continue
        t, e = tozsamosc_migawki(kat / nazwa_migawki(i, p))
        if t is None:
            przech.append(f'punkt {p}: migawka nieczytelna ({e})')
            continue
        art = t[1]
        if art.get('sesja') != sesja or art.get('punkt') != p or art.get('numer_punktu') != i:
            przech.append(f'punkt {p}: migawka innej sesji / punktu ({art.get("sesja")!r}, {art.get("punkt")!r}#{art.get("numer_punktu")!r})')
            continue
        mig[i] = t
        pkty[i] = pk
    for x in sorted(kat.glob('NIEKOMPLETNA-*')) + sorted(kat.glob('NIEUDANA-*')):
        przech.append(f'niekompletne / nieudane przechwycenie: {x.name}')
    d['przechwycenie'] = 'KOMPLETNE' if not przech else 'NIEKOMPLETNE'
    for x in przech:
        oc.brak(f'przechwycenie: {x}')
    # --- rejestr
    w = kat / KATALOG_WYNIKOW
    rej, e = _json(w / 'rejestr.json')
    oczek = polecenia(kat, sciezka_kontraktu, polityka)
    if rej is None:
        oc.brak(f'rejestr wykonania: {e} (wyniki bez rejestru nie sa dowodem)')
        wpisy = {}
    else:
        if rej.get('format') != FORMAT_REJESTRU or rej.get('wersja') != 1:
            oc.brak('rejestr: format / wersja')
        if rej.get('sesja') != sesja or (rej.get('kontrakt') or {}).get('sha256') != ksha or rej.get('polityka') != polityka.nazwa:
            oc.brak('rejestr: inna sesja / kontrakt / polityka (wynik historyczny albo podmieniony)')
        if rej.get('narzedzia_manifest_sha256') != M.sha256_json(kontrakt.get('narzedzia')):
            oc.brak('rejestr: manifest narzedzi != kontrakt')
        art = rej.get('artefakty') or {}
        if art.get('bledy') != [] or any((art.get(k) or {}).get('sha256') != kontrakt.get(k)
                                         for k in ('elf_sha256', 'stripped_sha256', 'iso_sha256', 'efi_sha256')):
            oc.brak('rejestr: weryfikacja artefaktow nieudana / niezgodna z kontraktem')
        lw = rej.get('wpisy') if isinstance(rej.get('wpisy'), list) else []
        ids = [x.get('id') for x in lw if isinstance(x, dict)]
        if ids != [x['id'] for x in oczek]:
            oc.brak(f'rejestr: inwentarz != oczekiwany (brak / duplikat / nadmiar / kolejnosc): {len(ids)} vs {len(oczek)}')
        wpisy = {}
        for x in lw:
            if isinstance(x, dict) and x.get('id') in wpisy:
                oc.brak(f'rejestr: zduplikowany wpis {x.get("id")}')
            elif isinstance(x, dict):
                wpisy[x.get('id')] = x
    # --- kontekst obserwacji (V6-OBS-R): niezaleznie od adaptera, z surowych dowodow i ELF zweryfikowanego w rejestrze
    licz = {'audyt_pass': 0, 'ist_pass': 0, 'stan_zwalidowany': 0, 'atrybucje': 0, 'przedzialy_sledzone': 0,
            'przedzialy_stanowe': 0, 'kontekst_obserwacji': 0}
    d['kontekst'] = ocen_konteksty(oc, kat, kontrakt, rej, pkty, sesja, polityka, licz)
    # --- wyniki
    sha_widziane = {}
    for p in oczek:
        x = wpisy.get(p['id'])
        tag = p['id']
        if x is None:
            oc.brak(f'{tag}: brak wyniku w rejestrze')
            continue
        if x.get('argv') != p['argv'] or x.get('wyjscie') != p['wyjscie']:
            oc.brak(f'{tag}: polecenie / plik wyniku != oczekiwane (zamiana)')
            continue
        if x.get('status') != 'WYKONANE' or not isinstance(x.get('kod'), int):
            oc.brak(f'{tag}: niewykonane ({x.get("status")})')
            continue
        if not pathlib.Path(p['wyjscie']).is_file():
            oc.brak(f'{tag}: brak pliku wyniku')
            continue
        hs = sha256_pliku(p['wyjscie'])
        if hs != x.get('wyjscie_sha256'):
            oc.brak(f'{tag}: SHA-256 pliku wyniku != rejestr (podmiana po wykonaniu)')
            continue
        if hs in sha_widziane:
            oc.brak(f'{tag}: identyczny wynik jak {sha_widziane[hs]} (skopiowany)')
            continue
        sha_widziane[hs] = tag
        o, e = _json(p['wyjscie'])
        if o is None:
            oc.brak(f'{tag}: {e}')
            continue
        idx = p['punkty']
        if any(i not in mig for i in idx):
            oc.brak(f'{tag}: brak tozsamosci migawki (przechwycenie)')
            continue
        kod = x['kod']
        if p['rodzaj'] == 'audyt':
            ocen_audyt(oc, tag, o, kod, mig[idx[0]], idx[0], polityka, sesja, ksha, licz)
        elif p['rodzaj'] == 'stan':
            ocen_stan(oc, tag, o, kod, mig[idx[0]], idx[0], polityka, sesja, ksha, licz)
        else:
            ocen_atrybucje(oc, tag, o, kod, (mig[idx[0]], mig[idx[1]]), idx, polityka, sesja, ksha, licz)
    n = len(polityka.punkty)
    oczek_licz = {'audyt_pass': n, 'ist_pass': n, 'stan_zwalidowany': n, 'atrybucje': n - 1, 'kontekst_obserwacji': n,
                  'przedzialy_sledzone': sum(1 for *_, s in polityka.przedzialy() if s == 'PELNY'),
                  'przedzialy_stanowe': sum(1 for *_, s in polityka.przedzialy() if s == 'TYLKO_STAN')}
    for k, v in oczek_licz.items():
        if licz[k] != v:
            oc.brak(f'liczba {k}: {licz[k]} != wymagane {v}')
    d['liczniki'], d['liczniki_wymagane'] = licz, oczek_licz
    d['braki'], d['naruszenia'] = oc.braki, oc.naruszenia
    if oc.naruszenia:
        d['werdykt'] = 'ODRZUCONE'
    elif oc.braki:
        d['werdykt'] = 'NIEKOMPLETNE'
    else:
        d['werdykt'] = 'AKCEPTACJA-NATYWNA' if polityka is POLITYKA_NATYWNA_V6 else 'AKCEPTACJA-TESTOWA'
    d['uwaga'] = ('przechwycenie kompletne nie jest akceptacja audytu; dostepne wyniki nie sa kompletem wynikow; '
                  'brak dowodu nie jest zerem')
    return d, KOD_DECYZJI[d['werdykt']]


def elf_z_rejestru(kontrakt, rej):
    """ELF sesji: sciezka z rejestru wykonania, SHA-256 liczony z pliku == kontrakt. -> (Elf, sciezka) albo (None, opis)."""
    import awaryjne_6s5a as AW
    e = ((rej or {}).get('artefakty') or {}).get('elf_sha256') or {}
    sc = e.get('sciezka')
    if not isinstance(sc, str) or not pathlib.Path(sc).is_file():
        return None, 'brak ELF sesji w rejestrze'
    if sha256_pliku(sc) != kontrakt.get('elf_sha256') or e.get('sha256') != kontrakt.get('elf_sha256'):
        return None, 'ELF z rejestru != kontrakt'
    try:
        return (AW.Elf(pathlib.Path(sc).read_bytes()), pathlib.Path(sc).resolve()), None
    except AW.BladElf as x:
        return None, f'ELF: {x}'


def stos_punktu(kat, pk):
    """Bajty pliku stosu punktu: nazwa prosta w katalogu sesji, dlugosc i SHA-256 == rekord. None gdy brak / niezgodny."""
    s = pk.get('stos')
    if not isinstance(s, dict) or not isinstance(s.get('plik'), str) or '/' in s['plik'] or s['plik'].startswith('.'):
        return None
    p = pathlib.Path(kat) / s['plik']
    if not p.is_file() or p.is_symlink() or p.stat().st_size > KX.STOS_BAJTY:
        return None
    b = p.read_bytes()
    return b if len(b) == s.get('dlugosc') and hashlib.sha256(b).hexdigest() == s.get('sha256') else None


def ocen_konteksty(oc, kat, kontrakt, rej, pkty, sesja, polityka, licz):
    """V6-OBS-R: kontekst KAZDEGO przechwyconego punktu (A / B + migawka tej obserwacji). Bez ELF / punktu = brak."""
    wyn = {}
    ee, e = elf_z_rejestru(kontrakt, rej)
    if ee is None:
        oc.brak(f'kontekst obserwacji: {e} (sciezka powrotu nieweryfikowalna)')
        return wyn
    elf, sc = ee
    for i, p in enumerate(polityka.punkty):
        pk = pkty.get(i)
        if pk is None:
            continue                                   # brak przechwycenia rozliczony wyzej
        tag = f'kontekst {p}'
        try:
            m = M.wczytaj_migawke(pathlib.Path(kat) / nazwa_migawki(i, p))
            sb = stos_punktu(kat, pk)
            w, opis, dk = KX.ocen_punkt(pk, sb, m, elf, sc, sesja)
        except (M.BladMigawki, OSError, KeyError, TypeError, ValueError, IndexError, struct.error) as x:
            w, opis, dk = None, f'{type(x).__name__}: {x}', {}
        wyn[p] = {'wynik': w, 'opis': opis, 'sciezka': dk.get('sciezka'), 'krawedzie': dk.get('krawedzie'),
                  'tlumaczenie': dk.get('tlumaczenie'), 'stos_sha256': (pk.get('stos') or {}).get('sha256')}
        if w is True:
            licz['kontekst_obserwacji'] += 1
        elif w is False:
            oc.naruszenie(f'{tag}: {opis}')
        else:
            oc.brak(f'{tag}: {opis}')
    return wyn


def zgodnosc_kodu(oc, tag, werdykt, kod, mapa):
    if werdykt not in mapa:
        oc.brak(f'{tag}: nieznany werdykt {werdykt!r}')
        return False
    if kod not in mapa[werdykt]:
        oc.brak(f'{tag}: kod procesu {kod} niezgodny z werdyktem JSON {werdykt!r}')
        return False
    return True


def ocen_audyt(oc, tag, o, kod, mig, i, polityka, sesja, ksha, licz):
    if not zgodnosc_kodu(oc, tag, o.get('werdykt'), kod, KODY_AUDYTU):
        return
    b = ident_zgodna(o, {'manifest_sha256': o.get('manifest_sha256')}, mig, i, polityka, sesja)
    k = o.get('kontrakt') or {}
    if k.get('sha256') != ksha or k.get('punkt_oczekiwany') != polityka.punkty[i] or k.get('bledy'):
        b.append('kontrakt / punkt oczekiwany w wyniku audytu != biezacy')
    if b:
        for x in b:
            oc.brak(f'{tag}: {x}')
        return
    wy = o.get('wynik') if isinstance(o.get('wynik'), dict) else {}
    if wy.get('tryb') != 'natywny':
        oc.brak(f'{tag}: tryb audytu {wy.get("tryb")!r} != natywny')
        return
    if o['werdykt'] == 'FAIL':
        oc.naruszenie(f'{tag}: audyt FAIL')
    elif o['werdykt'] != 'PASS':
        oc.brak(f'{tag}: audyt {o["werdykt"]}')
    elif kod == 0 and o.get('werdykt_audytu') == 'PASS' and wy.get('werdykt_akceptacji') == 'PASS' and \
            (wy.get('tozsamosc') or {}).get('zgodna') is True and wy.get('braki') == []:
        licz['audyt_pass'] += 1
    else:
        oc.brak(f'{tag}: wynik audytu PASS bez kompletu pol (werdykt akceptacji / tozsamosc / braki)')
    ist = (wy.get('inspekcja_ist') or {}).get('werdykt') if isinstance(wy.get('inspekcja_ist'), dict) else None
    if ist == 'PASS':
        licz['ist_pass'] += 1
    elif ist == 'FAIL':
        oc.naruszenie(f'{tag}: inspekcja IST FAIL')
    else:
        oc.brak(f'{tag}: brak wyniku inspekcji IST ({ist!r}) - brak dowodu nie jest PASS')


def ocen_stan(oc, tag, o, kod, mig, i, polityka, sesja, ksha, licz):
    if not zgodnosc_kodu(oc, tag, o.get('status'), kod, KODY_STANU):
        return
    b = ident_zgodna(o, o.get('migawka'), mig, i, polityka, sesja)
    if (o.get('kontrakt') or {}).get('sha256') != ksha or o.get('punkt_oczekiwany') != polityka.punkty[i]:
        b.append('kontrakt / punkt oczekiwany w wyniku stanu != biezacy')
    if o.get('profil') != 'pozytywny-v6':
        b.append(f'profil walidacji {o.get("profil")!r} != pozytywny-v6 (dekodowanie nie jest walidacja)')
    if b:
        for x in b:
            oc.brak(f'{tag}: {x}')
        return
    if o['status'] == 'NARUSZENIE':
        oc.naruszenie(f'{tag}: stan V6 NARUSZENIE {o.get("naruszenia", [])[:3]}')
        return
    if o['status'] != 'ZWALIDOWANE':
        oc.brak(f'{tag}: stan V6 {o["status"]} {o.get("problemy", [])[:3]}')
        return
    dek = o.get('dekodowane') or {}
    rz = dek.get('rozlacznosc') or {}
    fl = dek.get('flagi') or {}
    if (o.get('walidacja') or {}).get('status') != 'ZWALIDOWANE' or rz.get('status') != 'ZWERYFIKOWANA' or \
            rz.get('rozne_ramki') != 208 or fl.get('pmm_zainicjalizowany') is not True or fl.get('direct_map_aktywny') is not True:
        oc.brak(f'{tag}: ZWALIDOWANE bez kompletu dowodow (rozlacznosc 208 / flagi punktu)')
        return
    licz['stan_zwalidowany'] += 1


def ocen_atrybucje(oc, tag, o, kod, migs, idx, polityka, sesja, ksha, licz):
    if not zgodnosc_kodu(oc, tag, o.get('werdykt_atrybucji'), kod, KODY_ATRYBUCJI):
        return
    tw = o.get('tozsamosc_wyniku') if isinstance(o.get('tozsamosc_wyniku'), dict) else {}
    b = ident_zgodna(o, tw.get('przed'), migs[0], idx[0], polityka, sesja) + \
        ident_zgodna(o, tw.get('po'), migs[1], idx[1], polityka, sesja)
    if (tw.get('kontrakt') or {}).get('sha256') != ksha or o.get('tryb') != 'natywny':
        b.append('kontrakt / tryb wyniku atrybucji != biezacy natywny')
    if b:
        for x in b:
            oc.brak(f'{tag}: {x}')
        return
    licz['atrybucje'] += 1
    v = o['werdykt_atrybucji']
    plan = polityka.sledzenie[idx[1]]
    h = o.get('historia_zdarzen') if isinstance(o.get('historia_zdarzen'), dict) else {}
    stan_ok = o.get('zgodnosc_migawek') == [] and o.get('braki') == [] and isinstance(o.get('tablice_przed'), int) and \
        isinstance(o.get('tablice_po'), int) and isinstance(o.get('ramki_przydzielone'), int) and \
        isinstance(h.get('magazyn'), dict)
    if v == 'NIEWYJASNIONE':
        oc.naruszenie(f'{tag}: atrybucja NIEWYJASNIONE')
    elif v == 'NIEKOMPLETNE':
        oc.brak(f'{tag}: atrybucja NIEKOMPLETNE {o.get("braki", [])[:3]}')
    elif plan == 'PELNY':
        if v != 'WYJASNIONE':
            oc.brak(f'{tag}: przedzial sledzony z wynikiem {v} (nieoczekiwany przedzial stanowy)')
        elif h.get('status') != 'KOMPLETNA' or h.get('tryb') != 'PELNY' or not isinstance(o.get('zdarzenia'), dict) or not stan_ok:
            oc.brak(f'{tag}: WYJASNIONE bez kompletnej historii zdarzen / dowodu stanu')
        else:
            licz['przedzialy_sledzone'] += 1
    else:
        if v != 'WYJASNIONE-STANOWO' or h.get('status') != 'CELOWO_NIEZBIERANA' or h.get('tryb') != 'TYLKO_STAN':
            oc.brak(f'{tag}: przedzial wylacznie stanowy wymaga WYJASNIONE-STANOWO / CELOWO_NIEZBIERANA ({v}, {h.get("status")})')
        elif not stan_ok:
            oc.brak(f'{tag}: przedzial stanowy bez obowiazkowego dowodu stanu (CELOWO_NIEZBIERANA nie zwalnia z dowodu stanu)')
        else:
            licz['przedzialy_stanowe'] += 1


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    a.add_argument('krok', choices=('wykonaj', 'decyduj'))
    a.add_argument('--katalog', required=True)
    a.add_argument('--kontrakt', required=True)
    for x in ('--elf', '--stripped', '--iso', '--efi', '--uklad'):
        a.add_argument(x)
    try:
        o = a.parse_args(argv)
    except SystemExit:
        return 64
    if o.krok == 'wykonaj':
        if not all((o.elf, o.stripped, o.iso, o.efi, o.uklad)):
            print('odmowa: wykonaj wymaga --elf --stripped --iso --efi --uklad', file=sys.stderr)
            return 64
        try:
            d, kod = wykonaj(o.katalog, o.kontrakt, {'elf_sha256': o.elf, 'stripped_sha256': o.stripped, 'iso_sha256': o.iso,
                                                     'efi_sha256': o.efi}, o.uklad)
        except FileExistsError as e:
            d, kod = {'werdykt': 'NIEKOMPLETNE', 'powody': [f'katalog wynikow istnieje - wynik historyczny nie zasila sesji ({e})']}, 2
    else:
        d, kod = decyduj(o.katalog, o.kontrakt)
    print(json.dumps({k: d.get(k) for k in ('werdykt', 'przechwycenie', 'liczniki', 'powody')} |
                     {'braki': (d.get('braki') or [])[:12], 'naruszenia': (d.get('naruszenia') or [])[:12]},
                     ensure_ascii=False, indent=1))
    return kod


if __name__ == '__main__':
    sys.exit(main())
