#!/usr/bin/env python3
"""Faza 6-S.5a-KVM3-V6-AUD-R: SYNTETYCZNY test integracji formatu 5 (31 kontroli preflightu KVM3-V6-NATIVE). BEZ QEMU.

Powtorzenie 31 kontroli z .brb-build/6s5a-kvm3-v6-native/preflight/integracja_f5.py (wynik historyczny 29 OK / 2 FAIL,
zachowany bez zmian) na POPRAWIONYCH narzedziach. Sciezka: swiat fikstury (fikstura_kvm3v6, rzeczywisty uklad V6) ->
rzeczywisty adapter (Przechwytywanie, atrapa QMP) -> rzeczywisty zapis / odczyt migawki -> CLI audyt_offline_6s5a.py
(natywny, kontrakt v2), CLI stan_v6_6s5a.py (--profil pozytywny-v6, kontrakt, punkt), CLI atrybucja_tablic_6s5a.py.
Decyzja SYNTETYCZNA (wylacznie w tym tescie): fikstura nie modeluje GDT/TSS/IDT, wiec kod 1 audytu offline jest
dopuszczony TYLKO gdy jedynym powodem jest IST FAIL. Ta dopuszczalnosc NIE istnieje w narzedziach: natywna decyzja
(akceptacja_kvm3v6.py) odrzuca brak / FAIL IST (testy/test_akceptacja_kvm3v6.py). SYNTETYCZNY PASS NIE JEST NATYWNYM PASS.
Uzycie: integracja_kvm3v6_f5.py KATALOG_ROBOCZY [KATALOG_MODULOW]      oczekiwane: 31/31
"""
import copy
import json
import pathlib
import struct
import subprocess
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[1]
MODULY = pathlib.Path(sys.argv[2] if len(sys.argv) > 2 else KORZEN / 'narzedzia/brb').resolve()
sys.path[:0] = [str(MODULY), str(KORZEN / 'testy')]
import migawka_6s5a as M  # noqa: E402
import fikstura_kvm3v6 as V  # noqa: E402

_obce = [m.__name__ for m in (M,) if pathlib.Path(m.__file__).resolve().parent != MODULY]
if _obce:
    print(f'BLAD-INFRASTRUKTURY: moduly spoza KATALOG_MODULOW: {_obce}')
    sys.exit(3)
ROB = pathlib.Path(sys.argv[1])
ROB.mkdir(parents=True, exist_ok=False)
PUNKTY = ('K0-baza', 'K1-A-B-zywe')
PLAN = ['PELNY', 'PELNY']
wyniki, ok, fail = [], 0, 0


def sprawdz(w, opis, szczegoly=None):
    global ok, fail
    wyniki.append({'test': opis, 'wynik': 'OK' if w else 'FAIL', 'szczegoly': szczegoly})
    if w:
        ok += 1
    else:
        fail += 1
        print(f'FAIL {opis} {str(szczegoly)[:300] if szczegoly is not None else ""}', flush=True)


def cli(narzedzie, *arg):
    r = subprocess.run([sys.executable, '-I', str(MODULY / narzedzie), *map(str, arg)], capture_output=True, text=True,
                       timeout=900, cwd=KORZEN, stdin=subprocess.DEVNULL)
    return r.returncode, r.stdout[-2000:] + r.stderr[-2000:]


def wczytaj(p):
    return json.loads(p.read_text()) if p.exists() else {}


def audyty(d, kp, roz, P):
    """Rzeczywiste CLI po 'zatrzymaniu VM': audyt i walidacja stanu kazdej migawki, atrybucja pary."""
    w = {'przechwycenie': roz['werdykt_przechwycenia'], 'audyt': {}, 'atrybucja': None, 'stan': {}}
    pub = [r for r in P.rekordy if r.get('status') == 'PRZECHWYCONY']
    for r in pub:
        kod, out = cli('audyt_offline_6s5a.py', d / r['migawka'], '--tryb', 'natywny', '--kontrakt', kp, '--punkt', r['punkt'],
                       '--wyjscie', d / f'audyt-{r["migawka"]}.json', '--budzet-mib', '640')
        ja = wczytaj(d / f'audyt-{r["migawka"]}.json')
        wy = ja.get('wynik') or {}
        w['audyt'][r['punkt']] = {'kod': kod, 'werdykt': ja.get('werdykt'), 'werdykt_audytu': ja.get('werdykt_audytu'),
                                  'tozsamosc': (wy.get('tozsamosc') or {}).get('zgodna'), 'braki': wy.get('braki'),
                                  'ist': (wy.get('inspekcja_ist') or {}).get('werdykt'), 'wyjscie': out[-300:]}
        kod, out = cli('stan_v6_6s5a.py', d / r['migawka'], '--profil', 'pozytywny-v6', '--kontrakt', kp, '--punkt', r['punkt'],
                       '--wyjscie', d / f'stan-{r["migawka"]}.json')
        js = wczytaj(d / f'stan-{r["migawka"]}.json')
        w['stan'][r['punkt']] = {'kod': kod, 'status': js.get('status'), 'naruszenia': js.get('naruszenia'),
                                 'problemy': (js.get('problemy') or [])[:3]}
    if len(pub) == 2:
        kod, out = cli('atrybucja_tablic_6s5a.py', d / pub[0]['migawka'], d / pub[1]['migawka'], '--tryb', 'natywny',
                       '--kontrakt', kp, '--punkt-przed', pub[0]['punkt'], '--punkt-po', pub[1]['punkt'],
                       '--wyjscie', d / 'atrybucja-00-01.json')
        j = wczytaj(d / 'atrybucja-00-01.json')
        w['atrybucja'] = {'kod': kod, 'werdykt': j.get('werdykt_atrybucji'), 'historia': (j.get('historia_zdarzen') or {}).get('status'),
                          'braki': (j.get('braki') or [])[:3]}
    w['migawki'] = [d / r['migawka'] for r in pub]
    return w


def rozlacznosc_niezalezna(migawki):
    """Kontrola krzyzowa testu (niezalezna od narzedzia): przedzialy z surowych deskryptorow."""
    out = []
    for p in migawki:
        m = M.wczytaj_migawke(p)
        u = m['meta']['uklad']['diag']
        db, ob = m['obszary']['diag-zdarzenia'], m['obszary']['diag-obraz']
        pm, sm = struct.unpack_from('<Q', db, u['db_pa_magazynu'])[0], struct.unpack_from('<Q', db, u['db_strony_magazynu'])[0]
        po, so = struct.unpack_from('<Q', ob, u['ob_pa'])[0], struct.unpack_from('<Q', ob, u['ob_strony'])[0]
        ramki = set(range(pm >> 12, (pm >> 12) + sm)) | set(range(po >> 12, (po >> 12) + so))
        out.append({'rozne_ramki': len(ramki), 'rozlaczne': len(ramki) == sm + so == 208})
    return out


def decyzja_syntetyczna(w):
    """WYLACZNIE TEST: przechwycenie KOMPLETNE, kazdy audyt PASS ramek/migawki z jedynym powodem kodu 1 = IST FAIL (brak
    modelu GDT/TSS/IDT), kazda walidacja stanu ZWALIDOWANE (kod 0), atrybucja WYJASNIONE (kod 0), komplet wynikow."""
    if w['przechwycenie'] != 'KOMPLETNE' or len(w['audyt']) != len(PUNKTY):
        return 'NIEKOMPLETNE'
    for a in w['audyt'].values():
        if not (a['werdykt_audytu'] == 'PASS' and a['tozsamosc'] is True and a['braki'] == [] and
                (a['kod'] == 0 or (a['kod'] == 1 and a['werdykt'] == 'FAIL' and a['ist'] == 'FAIL'))):
            return 'ODRZUCONE'
    if len(w['stan']) != len(PUNKTY) or any(s['kod'] != 0 or s['status'] != 'ZWALIDOWANE' for s in w['stan'].values()):
        return 'ODRZUCONE'
    if w['atrybucja'] is None or w['atrybucja']['kod'] != 0:
        return 'ODRZUCONE'
    return 'AKCEPTACJA-SYNTETYCZNA'


SW = V.nowy_swiat()
G0 = V.gosc_k0(SW)


def gosc1(rekordy=V.REKORDY_K1):
    return V.gosc_nast(G0, 1, 'K1-A-B-zywe', rekordy)


def para(**kw):
    g1 = kw.pop('g1', None) or gosc1()
    return V.SwiatV6(SW, G0, **kw), V.SwiatV6(SW, g1, **kw)


def sesja(nazwa, s0, s1):
    return V.sesja(ROB / nazwa, [s0, s1], PUNKTY, PLAN)


# ================================================================== I1/I2 uklad: tablice VirtIO / GPU
sv = V.DANE['stan_v6']
sprawdz(sv['rozmiary']['g_virtio_devices'] == 11904 and sv['uklad']['vd_rozmiar'] == 744 and
        sv['rozmiary']['g_virtio_devices'] // sv['uklad']['vd_rozmiar'] == 16 and sv['rozmiary']['g_virtio_devices'] % 744 == 0,
        'I1 g_virtio_devices: 11904 B / 744 B = 16 urzadzen (raport V6-R par. 9 "4 x 744 B" = blad dokumentacji)')
sprawdz(sv['rozmiary']['g_gpu_drivers'] == 3264 and sv['uklad']['gpu_rozmiar'] == 816 and sv['uklad']['gpu_sterownikow'] == 4,
        'I2 g_gpu_drivers: 4 x 816 B (osobno od VirtIO)')

# ================================================================== I3 sciezka pozytywna
VIRT = (6, {0: (False, []), 3: (False, []), 5: (True, [(3, 0x6000000, 2), (4, 0x6100000, 1)])})
s0, s1 = para(virtio=VIRT)
sprawdz(s0.pa_obrazu == s1.pa_obrazu and s0.pa_obrazu == s0.pa_magazynu + 80 * 4096, 'I3a ten sam przydzial obrazu w obu punktach')
d, kp, roz, kroki, P = sesja('pozytywna', s0, s1)
sprawdz(kroki == (1, 1) and roz['werdykt_przechwycenia'] == 'KOMPLETNE', 'I3b adapter: oba punkty przechwycone (KOMPLETNE)',
        {'kroki': kroki, 'rekordy': [(r.get('status'), r.get('blad'), r.get('zrodla_niekompletne')) for r in P.rekordy]})
W = audyty(d, kp, roz, P)
if len(W['migawki']) == 2:
    m0 = M.wczytaj_migawke(W['migawki'][0])
    sprawdz(all(m0['zrodla'][k]['kompletne'] for k in ('diag-zdarzenia', 'diag-magazyn', 'diag-obraz', 'stan-v6')) and
            set(M.WYMAGANE_DIAG5) <= set(M.wymagane_zrodla('natywny', m0['meta'])),
            'I3c migawka adaptera: 4 obszary formatu 5 kompletne i wymagane')
    sprawdz(all(a['werdykt_audytu'] == 'PASS' and a['tozsamosc'] and a['braki'] == [] and a['ist'] == 'FAIL' for a in W['audyt'].values()),
            'I3d audyt_offline (natywny, kontrakt v2): ramki i migawka PASS, tozsamosc zgodna, brak brakow; IST FAIL (fikstura)',
            W['audyt'])
    sprawdz(W['atrybucja']['kod'] == 0 and W['atrybucja']['werdykt'] == 'WYJASNIONE' and W['atrybucja']['historia'] == 'KOMPLETNA',
            'I3e atrybucja formatu 5: WYJASNIONE, historia KOMPLETNA', W['atrybucja'])
    sprawdz(all(s['kod'] == 0 and s['status'] == 'ZWALIDOWANE' for s in W['stan'].values()),
            'I3f stan_v6 obu punktow (profil pozytywny-v6): ZWALIDOWANE', W['stan'])
    j = json.loads((d / 'atrybucja-00-01.json').read_text())
    zw = (j.get('zdarzenia') or {}).get('zwolnienia') or {}
    sprawdz(zw.get('zadania_pojedyncze') == 3 and zw.get('potwierdzone_pojedyncze') == 2 and
            j['tozsamosc_wyniku']['po']['manifest_sha256'] == M.wczytaj_migawke(W['migawki'][1])['manifest_sha256'],
            'I3g atrybucja: zwolnienia formatu 5 (zadania != potwierdzone) i tozsamosc wyniku (manifest migawki)', zw)
    st = json.loads((d / f'stan-{W["migawki"][1].name}.json').read_text())
    v = st['dekodowane']['virtio']
    sprawdz(len(v) == 6 and v[5]['dma_terminalny'] and len(v[5]['zaparkowane']) == 2 and v[5]['zaparkowane'][1]['stan'] == 'NIEROZSTRZYGNIETY',
            'I3h VirtIO: 6 urzadzen zdekodowanych, wpis o indeksie 5 (> 3) z deskryptorami zaparkowanymi', [len(v)])
    sprawdz(st['surowe']['g_gpu_drivers']['dlugosc'] == 3264 and st['dekodowane']['obraz_fikstury']['strony'] == 128,
            'I3i GPU 3264 B (4 x 816) i obraz 128 stron zweryfikowane')
    rz = st['dekodowane']['rozlacznosc']
    rn = rozlacznosc_niezalezna(W['migawki'])
    sprawdz(rz['status'] == 'ZWERYFIKOWANA' and rz['rozne_ramki'] == 208 and all(x['rozlaczne'] for x in rn),
            'I3j przydzialy diagnostyczne: 208 roznych ramek (narzedzie + niezalezna kontrola testu)', [rz, rn])
    sprawdz(decyzja_syntetyczna(W) == 'AKCEPTACJA-SYNTETYCZNA', 'I3k decyzja: AKCEPTACJA-SYNTETYCZNA (nie natywna)', decyzja_syntetyczna(W))
else:
    for x in ('I3c', 'I3d', 'I3e', 'I3f', 'I3g', 'I3h', 'I3i', 'I3j', 'I3k'):
        sprawdz(False, f'{x} brak migawek sciezki pozytywnej')


# ================================================================== I4 odrzucenia
def przypadek(opis, s0, s1, oczekiwany_powod=None):
    d, kp, roz, kroki, P = sesja(f'odrz-{len(wyniki):02d}', s0, s1)
    W = audyty(d, kp, roz, P)
    dec = decyzja_syntetyczna(W)
    sz = {'decyzja': dec, 'audyt': {k: v['kod'] for k, v in W['audyt'].items()},
          'stan': {k: (v['kod'], v['status'], (v['naruszenia'] or v['problemy'] or [''])[0][:120]) for k, v in W['stan'].items()},
          'atrybucja': W['atrybucja'] and (W['atrybucja']['kod'], W['atrybucja']['braki'][:1]), 'przechwycenie': W['przechwycenie']}
    powod_ok = oczekiwany_powod is None or oczekiwany_powod(W)
    sprawdz(dec != 'AKCEPTACJA-SYNTETYCZNA' and powod_ok, f'I4 odrzucenie: {opis}', sz)
    return W


def stan_kod(kod, fraza=None):
    return lambda W: any(s['kod'] == kod and (fraza is None or any(fraza in x for x in (s['naruszenia'] or []) + (s['problemy'] or [])))
                         for s in W['stan'].values())


przypadek('brak stan-v6 (odczyt obszaru nieudany)', *para(bledy_odczytu=('stan-v6',)), lambda W: W['przechwycenie'] == 'NIEKOMPLETNE')
przypadek('brak diag-obraz (odczyt deskryptora nieudany)', *para(bledy_odczytu=('diag-obraz',)), lambda W: W['przechwycenie'] == 'NIEKOMPLETNE')
przypadek('stan-v6 wyzerowany (pmm/HHDM = 0: wykazane naruszenie punktu pozytywnego)', *para(bez=('stan-v6',)),
          stan_kod(1, 'pmm_zainicjalizowany == 0'))
_sv = copy.deepcopy(V.DANE['stan_v6'])
_sv['rozmiary']['g_virtio_devices'] = 11904 - 8
przypadek('obciete dane stanu / zly rozmiar tablicy VirtIO', *para(sv_uklad=_sv), stan_kod(2, 'wielokrotnoscia'))
przypadek('licznik urzadzen VirtIO 17 > 16', *para(virtio=(17, {})), stan_kod(2, 'pojemnosc tablicy 16'))
przypadek('nakladajace sie przydzialy diagnostyczne (obraz zaczyna sie w 40. stronie magazynu)',
          *para(obraz_pa=lambda pa_mag: pa_mag + 40 * 4096), stan_kod(1, 'nakladaja sie'))
_s = V.SwiatV6(SW, G0)
przypadek('strona obrazu oznaczona jako wolna w PMM', *para(wolne_strony=(_s.pa_obrazu + 64 * 4096,)), stan_kod(2, 'PMM'))
przypadek('strona magazynu oznaczona jako wolna w PMM', *para(wolne_strony=(_s.pa_magazynu + 79 * 4096,)))
for opis, kw in (('uprawnienia efektywne: strona obrazu dostepna z Ring 3', dict(user=True)),
                 ('uprawnienia efektywne: strona obrazu tylko do odczytu', dict(ro=True)),
                 ('uprawnienia efektywne: strona obrazu wykonywalna (bez NX)', dict(nx_off=True)),
                 ('translacja: strona obrazu na inna ramke', dict(inna=True))):
    SW_ = V.nowy_swiat()                                         # swiezy swiat: mutacja tablic nie przecieka
    g0 = V.gosc_k0(SW_)
    mp = (lambda kw: lambda n, s: V.zmien_mapowanie(n, s.pa_obrazu, **kw))(kw)
    przypadek(opis, V.SwiatV6(SW_, g0, mapowanie=mp), V.SwiatV6(SW_, V.gosc_nast(g0, 1, 'K1-A-B-zywe', V.REKORDY_K1), mapowanie=mp),
              stan_kod(2, 'translacja/uprawnienia'))
przypadek('niepoprawna para wyniku (zadanie 2, wynik 11)', *para(g1=gosc1(((2, 0x7B005000), (11, 0x7B005000, 0)))))
przypadek('niepoprawna para wyniku (ZWOLNIONA dla adresu 0)', *para(g1=gosc1(((2, 0), (10, 0, 0)))))
przypadek('przepelniona epoka (8200 zdarzen > pojemnosc 8192, odrzucone 8)',
          *para(g1=gosc1(tuple((1, 0x7B100000 + (i % 4096) * 4096) for i in range(8192 + 8)))))
_W = {k: copy.deepcopy(v) for k, v in W.items() if k != 'migawki'}
_W1, _W2, _W3 = copy.deepcopy(_W), copy.deepcopy(_W), copy.deepcopy(_W)
_W1['audyt'].pop('K1-A-B-zywe', None)
_W2['atrybucja'] = None
_W3['stan'].pop('K0-baza', None)
sprawdz(decyzja_syntetyczna(_W1) != 'AKCEPTACJA-SYNTETYCZNA' and decyzja_syntetyczna(_W2) != 'AKCEPTACJA-SYNTETYCZNA',
        'I4 odrzucenie: brak obowiazkowego dowodu (audyt punktu / atrybucja)')
sprawdz(decyzja_syntetyczna(_W3) != 'AKCEPTACJA-SYNTETYCZNA', 'I4 odrzucenie: brak obowiazkowego dowodu (walidacja stanu punktu)')
sprawdz(all(a['ist'] == 'FAIL' for a in W['audyt'].values()),
        'I5 SYNTETYCZNY PASS NIE JEST NATYWNYM PASS: IST fikstury FAIL (natywna polityka odrzuca - test_akceptacja_kvm3v6)')
(ROB / 'wyniki.json').write_text(json.dumps({'ok': ok, 'fail': fail, 'wyniki': wyniki}, indent=1, ensure_ascii=False, default=str) + '\n')
print(f'[KVM3-V6-AUD-R-INTEGRACJA-F5] ok={ok} fail={fail}')
sys.exit(1 if fail else 0)
