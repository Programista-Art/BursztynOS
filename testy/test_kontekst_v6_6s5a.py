#!/usr/bin/env python3
"""Faza 6-S.5a-V6-OBS-R: testy weryfikacji kontekstu obserwacji V6 (kontekst_v6_6s5a + adapter sesja_kvm3_6s5a kvm3-4).

Bez QEMU (atrapa QMP fikstury kvm3). ELF: SYNTETYCZNY (elf_v6_obs_r, GNU as/ld) oraz RZECZYWISTY diagnostyczny V6
(tylko odczyt, SHA-256 sprawdzany; bajty stosu SYNTETYCZNE - wynik nie jest dowodem natywnym).
  U*  sciezka A / B na ELF syntetycznym (przypadki odrzucen wymagane dyrektywa);
  H*  heurystyka kvm3-3 (odtworzona w tescie) przyjmuje przypadki, ktore nowa weryfikacja odrzuca;
  R*  rzeczywisty ELF V6: oczekiwana sciezka 0x11bd69 -> 0x11bddc -> 0x1c0725 / 0x1c0714; historyczne rejestry bez stosu;
  T*  adapter (atrapa QMP) -> stos zachowany -> migawka -> niezalezna translacja stron stosu (K4 / K5) i jej usterki.
Uzycie: test_kontekst_v6_6s5a.py KATALOG_ROBOCZY [KATALOG_MODULOW]"""
import copy
import hashlib
import json
import os
import pathlib
import struct
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, sys.argv[2] if len(sys.argv) > 2 else str(KORZEN / 'narzedzia/brb'))
sys.path.insert(1, str(KORZEN / 'testy'))
import awaryjne_6s5a as AW  # noqa: E402
import kontekst_v6_6s5a as KX  # noqa: E402
import migawka_6s5a as M  # noqa: E402
import sesja_kvm3_6s5a as S  # noqa: E402
import fikstura_kvm3 as F  # noqa: E402
import elf_v6_obs_r as EL  # noqa: E402

ROB = pathlib.Path(sys.argv[1])
ROB.mkdir(parents=True, exist_ok=False)
ok = fail = 0
V6_ELF = KORZEN / '.brb-build/6s5a-kvm3-v6-resume/diag-v6/diag-src/system_operacyjny.bin'
V6_SHA = '8a52bae566167b674ad9f032563c7d914b808e1930359bae8f15cafb4dfe1e15'
HIST = KORZEN / '.brb-build/6s5a-kvm3/sesja-v6/kvm-3-v6'


def _wyjatek(typ, e, tb):
    import traceback
    miejsce = traceback.extract_tb(tb)[-1] if tb else None
    print(f'FAIL wyjatek {typ.__name__}: {e} @ {miejsce.filename.rsplit("/", 1)[-1] if miejsce else "?"}:{miejsce.lineno if miejsce else "?"}')
    print(f'[V6-OBS-R-KONTEKST] ok={ok} fail={fail + 1}')
    sys.stdout.flush()
    os._exit(1)


sys.excepthook = _wyjatek


def sprawdz(w, opis, info=None):
    global ok, fail
    if w:
        ok += 1
    else:
        fail += 1
        print(f'FAIL {opis} {"" if info is None else str(info)[:400]}')


# ============================================================================ narzedzia testu
ELF_P, SYM = EL.zbuduj(ROB / 'elf')
ELF = AW.Elf(ELF_P.read_bytes())
NS_FN, HPET, OKNO_A = SYM['czas_monotoniczny_ns'], SYM['hpet_odczytaj_tick'], SYM['diag6s5a_okno_audytu']
RSP0, CR3_0, SESJA = 0xD80000, 0x7db81000, 'kvm-3-v6-obs-r-test'


def rejestry(rip, rsp=RSP0, cr3=CR3_0, **g):
    gg = dict({k: 0 for k in ('RAX', 'RBX', 'RCX', 'RDX', 'RSI', 'RDI', 'RBP', 'R8', 'R9', 'R10', 'R11', 'R12', 'R13',
                              'R14', 'R15')}, **g)
    return (f'RAX={gg["RAX"]:016x} RBX={gg["RBX"]:016x} RCX={gg["RCX"]:016x} RDX={gg["RDX"]:016x}\n'
            f'RSI={gg["RSI"]:016x} RDI={gg["RDI"]:016x} RBP={gg["RBP"]:016x} RSP={rsp:016x}\n'
            f'R8 ={gg["R8"]:016x} R9 ={gg["R9"]:016x} R10={gg["R10"]:016x} R11={gg["R11"]:016x}\n'
            f'R12={gg["R12"]:016x} R13={gg["R13"]:016x} R14={gg["R14"]:016x} R15={gg["R15"]:016x}\n'
            f'RIP={rip:016x} RFL=00000002 [-------] CPL=0 II=0 A20=1 SMM=0 HLT=0\n'
            f'CR0=80010033 CR2=0000000000000000 CR3={cr3:016x} CR4=000006b0\n')


def punkt(rip, slowa=None, rsp=RSP0, cr3=CR3_0, n=512, punkt_n='K0-baza', numer=0, sesja=SESJA, **g):
    """(rekord punktu, bajty stosu). slowa=None: brak dowodu stosu."""
    sur = rejestry(rip, rsp, cr3, **g)
    pk = {'punkt': punkt_n, 'numer': numer, 'rejestry_surowe': sur,
          'rejestry': {'RIP': hex(rip), 'RSP': hex(rsp), 'CR3': hex(cr3)}}
    if slowa is None:
        return pk, None
    b = (struct.pack(f'<{len(slowa)}Q', *slowa) + bytes(n))[:n]
    pk['stos'] = {'va': hex(rsp), 'cr3': hex(cr3), 'punkt': punkt_n, 'numer': numer, 'sesja': sesja,
                  'rejestry_sha256': hashlib.sha256(sur.encode()).hexdigest(),
                  'strony': [{'va': hex(s), 'pa': hex(0x500000 + s - (rsp & ~0xFFF))}
                             for s in range(rsp & ~0xFFF, rsp + n, 0x1000)],
                  'plik': 'stos-00-K0-baza.bin', 'sha256': hashlib.sha256(b).hexdigest(), 'dlugosc': len(b)}
    return pk, b


def ocen(pk, b, elf=ELF, sciezka=ELF_P, sesja=SESJA):
    return KX.ocen_sciezke(pk, b, elf, sciezka, sesja)


def heurystyka_kvm3_3(rip, stos, okno, zegary):
    """ODTWORZENIE (wylacznie test) usunietej heurystyki rip_w_oknie kvm3-3: RIP w funkcji zegara i DOWOLNE z 64 slow
    stosu w zakresie okna."""
    if okno[0] <= rip < okno[1]:
        return True
    if any(a <= rip < b for a, b in zegary):
        return any(okno[0] <= v < okno[1] for v in struct.unpack('<64Q', ((stos or b'') + bytes(512))[:512]))
    return False


B_OK = [SYM['ns_ra'], SYM['okno_ra2'], 0x1111, 0x2222, NS_FN, 0xdead]           # rbx, rbp, r12 okna, RA wywolujacego okno
ZEG = [(HPET, HPET + 6), (NS_FN, NS_FN + 13)]

# ============================================================================ U: sciezka A / B (ELF syntetyczny)
w, o, d = ocen(*punkt(OKNO_A + 0xe))
sprawdz(w is True and d['sciezka'] == 'A', 'U1 sciezka A: RIP (granica instrukcji) w oknie', (w, o))
w, o, d = ocen(*punkt(OKNO_A + 0x3))
sprawdz(w is None, 'U2 sciezka A: RIP w oknie, ale wewnatrz instrukcji -> odrzucone (K3)', (w, o))
for nazwa, ra in (('okno_ra2', SYM['okno_ra2']), ('okno_ra1', SYM['okno_ra1'])):
    w, o, d = ocen(*punkt(SYM['hpet_ret'], [SYM['ns_ra'], ra, 0x1111, 0x2222, NS_FN], R12=NS_FN))
    sprawdz(w is True and d['sciezka'] == 'B' and len(d['krawedzie']) == 2 and
            all(e['ra_minus_1']['zgodne_z_ra'] and e['instrukcja_wywolania'] for e in d['krawedzie']) and
            d['krawedzie'][1]['instrukcja_wywolania']['tekst'].startswith('call') and '*%r12' in d['krawedzie'][1]['instrukcja_wywolania']['tekst'],
            f'U3 sciezka B ({nazwa}): hpet -> ns -> okno, CFI ra / ra-1, granice wywolan, cel *%r12 == ns', (w, o))
pk_obcy, b_obcy = punkt(SYM['hpet_ret'], [SYM['ns_ra'], SYM['obcy_ra'], 0x1111, 0x2222, NS_FN, 0, SYM['okno_ra2']], R12=NS_FN)
w, o, d = ocen(pk_obcy, b_obcy)
sprawdz(w is not True, 'U4 zegar wywolany spoza okna (obcy_wolajacy), adres okna dalej na stosie -> odrzucone', (w, o))
sprawdz(heurystyka_kvm3_3(SYM['hpet_ret'], b_obcy, (OKNO_A, OKNO_A + 0x40), ZEG),
        'H1 heurystyka kvm3-3 przyjmuje U4 (wykrycie wady historycznej)')
pk_m, b_m = punkt(SYM['hpet_ret'], [0xdead, 0, 0, SYM['okno_ra2']], R12=NS_FN)
w, o, d = ocen(pk_m, b_m)
sprawdz(w is not True and heurystyka_kvm3_3(SYM['hpet_ret'], b_m, (OKNO_A, OKNO_A + 0x40), ZEG),
        'U5/H2 mylacy adres okna gleboko na stosie (nie adres powrotu): heurystyka przyjmuje, nowa weryfikacja odrzuca', (w, o))
w, o, d = ocen(*punkt(SYM['hpet_ret']))
sprawdz(w is None and 'brak dowodu stosu' in o, 'U6 brak stosu -> nigdy przyjete', (w, o))
pk, b = punkt(SYM['hpet_ret'], B_OK, R12=NS_FN)
pk['stos']['va'] = hex(RSP0 + 8)
sprawdz(ocen(pk, b)[0] is False, 'U7a stos od adresu != RSP -> sprzecznosc')
sprawdz(ocen(*punkt(SYM['hpet_ret'], B_OK, rsp=RSP0 + 4, R12=NS_FN))[0] is None, 'U7b RSP niewyrownany -> odrzucone')
sprawdz(ocen(*punkt(SYM['hpet_ret'], B_OK, rsp=0xD81000 - 0x100, R12=NS_FN))[0] is None, 'U7c stos poza [stack_bottom, stack_top) -> odrzucone')
sprawdz(ocen(*punkt(SYM['hpet_ret'], B_OK, rsp=0x400000, R12=NS_FN))[0] is None, 'U7d RSP poza stosem jadra -> odrzucone')
w, o, _ = ocen(*punkt(SYM['hpet_ret'], [SYM['ns_ra'] + 1] + B_OK[1:], R12=NS_FN))
sprawdz(w is None, 'U8 bledny adres powrotu (ra+1, brak wywolania przed nim) -> odrzucone', (w, o))
pk, b = punkt(SYM['hpet_ret'], [SYM['ns_ra'], SYM['okno_pulapka'], 0x1111, 0x2222, NS_FN], R12=NS_FN)
o2 = {'punkt': pk['punkt'], 'numer': pk['numer'], 'rejestry_surowe': pk['rejestry_surowe'], 'stos': dict(pk['stos'], _bajty=b)}
w_aw, _ = AW.ocen_stos(o2, AW.rejestry_ogolne(pk['rejestry_surowe']), ELF, KX.okno_elf(ELF), SESJA)
w, o, _ = ocen(pk, b)
sprawdz(w_aw is True and w is None and 'K2' in o,
        'U9 wzorzec e8 rel32 -> ns wewnatrz movabs okna: AW (wzorzec bajtow) przyjmuje, granica instrukcji (K2) odrzuca', (w_aw, w, o))
w, o, _ = ocen(*punkt(SYM['hpet_ret'], B_OK, R12=HPET))
sprawdz(w is False, 'U10 bledny cel posredni (r12 != ns) -> sprzecznosc', (w, o))
pk, b = punkt(SYM['hpet_ret'], B_OK, R12=NS_FN)
pk['stos']['cr3'] = hex(CR3_0 + 0x1000)
sprawdz(ocen(pk, b)[0] is False, 'U11 stos czytany przez inny CR3 -> sprzecznosc')
for pole, wart in (('punkt', 'K1-A-B-zywe'), ('numer', 1), ('sesja', 'inna-sesja'),
                   ('rejestry_sha256', hashlib.sha256(rejestry(SYM['hpet_ret'], R12=1).encode()).hexdigest())):
    pk, b = punkt(SYM['hpet_ret'], B_OK, R12=NS_FN)
    pk['stos'][pole] = wart
    sprawdz(ocen(pk, b)[0] is False, f'U12 stos innej obserwacji / sesji ({pole}) -> sprzecznosc')
pk, b = punkt(SYM['hpet_ret'], B_OK, R12=NS_FN)
sprawdz(ocen(pk, b[:8])[0] is None and ocen(pk, b[:4])[0] is None and ocen(pk, b'')[0] is None,
        'U13 stos obciety (8 / 4 / 0 bajtow) -> odrzucone')
w, o, _ = ocen(*punkt(SYM['bez_cfi'], B_OK, R12=NS_FN))
sprawdz(w is None and 'CFI' in o, 'U14 RIP w funkcji bez CFI -> odrzucone', (w, o))
pk, _ = punkt(SYM['hpet_ret'])
pk.update(spojnosc={'RIP w oknie': True}, kontekst={'wynik': True, 'sciezka': 'B'}, rip_powrot_do_okna=True,
          rip_opis='hpet_odczytaj_tick() (powrot do diag6s5a_okno_audytu na stosie)')
sprawdz(ocen(pk, None)[0] is None, 'U15 sfabrykowane pola adaptera (spojnosc / kontekst / rip_opis) bez dowodu -> odrzucone')
pk, b = punkt(SYM['hpet_ret'], B_OK, R12=NS_FN)
pk['rejestry']['RIP'] = hex(OKNO_A + 0xe)
sprawdz(ocen(pk, b)[0] is False, 'U16 rejestry rekordu (RIP w oknie) != surowe -> sprzecznosc')
pk, b = punkt(SYM['hpet_ret'], B_OK, R12=NS_FN)
pk['rejestry_surowe'] += 'RIP=000000000012d40e\n'
sprawdz(ocen(pk, b)[0] is None, 'U17 niejednoznaczne surowe rejestry (RIP dwukrotnie) -> odrzucone')
sprawdz(ocen(*punkt(SYM['hpet_ret'], B_OK, R12=NS_FN), elf=AW.Elf(V6_ELF.read_bytes()), sciezka=V6_ELF)[0] is not True,
        'U18 dowody syntetycznego ELF oceniane rzeczywistym ELF V6 (inny artefakt) -> nie przyjete')
pk, b = punkt(SYM['hpet_ret'], [SYM['ns_ra'], SYM['ns_ra'], SYM['ns_ra'], SYM['ns_ra'], SYM['ns_ra']], R12=NS_FN)
sprawdz(ocen(pk, b)[0] is not True, 'U19 rekurencyjny lancuch bez okna (glebokosc) -> odrzucone')

pk, b = punkt(SYM['hpet_ret'], [SYM['ns_ra'], OKNO_A, 0x3333, 0], R12=NS_FN)
o2 = {'punkt': pk['punkt'], 'numer': pk['numer'], 'rejestry_surowe': pk['rejestry_surowe'], 'stos': dict(pk['stos'], _bajty=b)}
w_aw, _ = AW.ocen_stos(o2, AW.rejestry_ogolne(pk['rejestry_surowe']), ELF, KX.okno_elf(ELF), SESJA)
w, o, _ = ocen(pk, b)
sprawdz(SYM['przed_oknem'] + 16 == OKNO_A and w_aw is True and w is None and 'K1' in o,
        'U20 ra == poczatek okna, wywolujacy = przed_oknem (ra-1): AW (funkcja pod ra) przyjmuje, K1 odrzuca', (w_aw, w, o))

# ============================================================================ R: rzeczywisty ELF V6 (tylko odczyt)
sprawdz(hashlib.sha256(V6_ELF.read_bytes()).hexdigest() == V6_SHA, 'R0 tozsamosc ELF diagnostycznego V6 (8a52bae5...)')
EV6 = AW.Elf(V6_ELF.read_bytes())
sprawdz(KX.okno_elf(EV6) == (0x1c0700, 0x1c0732), 'R1 okno z .symtab V6: [0x1c0700, 0x1c0732)')
for ra_okna in (0x1c0725, 0x1c0714):
    pk, b = punkt(0x11bd69, [0x11bddc, ra_okna, 0x692665c7c, 0xee6b2800, 0x11bdd0, 0], rsp=0xa55650, R12=0x11bdd0)
    w, o, d = KX.ocen_sciezke(pk, b, EV6, V6_ELF, SESJA)
    sprawdz(w is True and [e['adres_powrotu'] for e in d['krawedzie']] == ['0x11bddc', hex(ra_okna)] and
            all(e['ra_minus_1']['zgodne_z_ra'] for e in d['krawedzie']),
            f'R2 V6: 0x11bd69 -> 0x11bddc -> {ra_okna:#x} (stos SYNTETYCZNY; nie dowod natywny)', (w, o))
pk, b = punkt(0x11bd69, [0x11bddc, 0x1c0725, 0, 0, 0x11bdd0, 0], rsp=0xa55650, R12=0x11bdd1)
sprawdz(KX.ocen_sciezke(pk, b, EV6, V6_ELF, SESJA)[0] is False, 'R3 V6: r12 != czas_monotoniczny_ns -> sprzecznosc')
hist = sorted(HIST.glob('punkt-*.json'))
wyn_h = []
for p in hist:
    pk = json.loads(p.read_text())
    wyn_h.append(KX.ocen_sciezke(pk, None, EV6, V6_ELF, 'kvm-3-v6')[0])
sprawdz(len(hist) == 12 and all(x is None for x in wyn_h) and all('stos' not in json.loads(p.read_text()) for p in hist),
        'R4 12/12 historycznych punktow kvm-3-v6: brak bajtow stosu -> kontekst NIEWERYFIKOWALNY (tylko odczyt)', wyn_h)

# ============================================================================ T: adapter -> migawka -> translacja (atrapa QMP)
N = F.Natywna(2, 20000)
SW = (N.s, N.wej)
OKNA = {S.FUNKCJA_OKNA: (OKNO_A, OKNO_A + 0x40)}


def linie(n, nazwa):
    pid_k = {k: p for p, _, k in n.wej['procesy'] if k}
    l = [f'[6S5A-KVM] PUNKT {nazwa} SHM pid={pid_k[r[0]]} va={r[1]:#018x} pa={r[2]:#018x} wyc={1 if len(r) > 3 else 0} '
         f'przestrzen_pa={r[0]:#018x}\n' for r in n.wej['shm']]
    l.append(f'[6S5A-KVM] PUNKT {nazwa} SHM-REKORDOW={len(n.wej["shm"])} przestrzenie=2 baza_pa={n.wej["baza"]:#018x} '
             f'cr3={n.wej["baza"]:#018x}\n')
    l.append(f'[6S5A-KVM] PUNKT {nazwa} OKNO ms=4000\n')
    return ''.join(l)


def przebieg(nazwa, rip, slowa=None, elf=True, **g):
    n = F.Natywna(swiat=SW)
    if slowa is not None:
        n.blok(RSP0, (struct.pack(f'<{len(slowa)}Q', *slowa) + bytes(512))[:512])
    d = ROB / nazwa
    d.mkdir()
    ktx = S.Kontekst(n.kontrakt(punkty=('K0-baza', 'K1-A-B-zywe')), n.u, OKNA, n.cpu(), n.wej['segmenty'],
                     ELF if elf else None, ELF_P if elf else None)
    q = n.qmp(rip=rip, ogolne=g)
    P = S.Przechwytywanie(q, d, ktx, lambda: linie(n, 'K0-baza'))
    P.krok()
    pk = json.loads((d / 'punkt-00-K0-baza.json').read_text())
    return d, pk, ktx.kontrakt['sesja']


def stos_z_pliku(d, pk):
    return (d / pk['stos']['plik']).read_bytes() if pk.get('stos') else None


d, pk, ses = przebieg('t1', SYM['hpet_ret'], [SYM['ns_ra'], SYM['okno_ra2'], 0x1111, 0x2222, NS_FN], R12=NS_FN)
sb = stos_z_pliku(d, pk)
sprawdz(pk['status'] == 'PRZECHWYCONY' and pk['kontekst']['sciezka'] == 'B' and pk['stos']['sha256'] == hashlib.sha256(sb).hexdigest()
        and len(sb) == 512 and S.WERSJA_ADAPTERA == 'kvm3-4', 'T1 adapter: sciezka B, stos 512 B zachowany (SHA-256 w rekordzie)', pk.get('blad'))
M1 = M.wczytaj_migawke(d / 'migawka-00-K0-baza')
w, o, dk = KX.ocen_punkt(pk, sb, M1, ELF, ELF_P, ses)
t0 = (dk.get('tlumaczenie') or {}).get('strony') or [{}]
sprawdz(w is True and len(t0) == 1 and len(t0[0].get('wpisy', [])) == 4 and t0[0]['pa'] == t0[0]['pa_adaptera'] and
        t0[0]['zapis'] and not t0[0]['uzytkownik'], 'T2 akceptacja offline: sciezka B + K4 + niezalezna translacja 4 poziomow (W=1, U=0)', (w, o))
sprawdz(M1['meta']['rejestry_tekst'] == pk['rejestry_surowe'], 'T3 rejestry migawki == surowe rejestry punktu (ta sama obserwacja)')
d2, pk2, _ = przebieg('t4', OKNO_A + 0xe)
sprawdz(pk2['status'] == 'PRZECHWYCONY' and pk2['kontekst']['sciezka'] == 'A' and pk2['stos'] and
        KX.ocen_punkt(pk2, stos_z_pliku(d2, pk2), M.wczytaj_migawke(d2 / 'migawka-00-K0-baza'), ELF, ELF_P, ses)[0] is True,
        'T4 adapter: sciezka A, stos takze zachowany; akceptacja offline True', pk2.get('blad'))
d3, pk3, _ = przebieg('t5', SYM['hpet_ret'], [0, 0x11bab0, 0xdead, OKNO_A + 0x10], R12=NS_FN)
sprawdz(pk3['status'] == 'BLAD' and not (d3 / 'migawka-00-K0-baza').exists() and pk3['stos'] and (d3 / pk3['stos']['plik']).is_file(),
        'T5 adapter: przypadek heurystyki kvm3-3 (S6a) -> odrzucony bez migawki, dowod stosu zachowany', pk3.get('blad'))
d4, pk4, _ = przebieg('t6', SYM['hpet_ret'], [SYM['ns_ra'], SYM['okno_ra2'], 0x1111, 0x2222, NS_FN], elf=False, R12=NS_FN)
sprawdz(pk4['status'] == 'BLAD' and 'brak ELF' in pk4['blad'], 'T6 adapter bez ELF: sciezka B niemozliwa -> odrzucone', pk4.get('blad'))
# --- usterki translacji / wiazania (na kopii migawki i rekordu T1)
def z_usterka(fm=None, fp=None):
    m, p = dict(M1, meta=copy.deepcopy(M1['meta']), ramki=dict(M1['ramki'])), copy.deepcopy(pk)   # ramki: memoryview
    if fm:
        fm(m)
    if fp:
        fp(p)
    try:            # wyjatek weryfikatora zamiast odrzucenia = niespelniona wlasnosc (wykrywana jawnie, nie hakiem)
        return KX.ocen_punkt(p, sb, m, ELF, ELF_P, ses)
    except Exception as e:  # noqa: BLE001
        return 'WYJATEK', f'{type(e).__name__}: {e}', {}


wpisy = t0[0]['wpisy']
pt_pa, pt_i = int(wpisy[3]['tablica'], 16), wpisy[3]['indeks']


def lisc(m, f):
    t = list(struct.unpack('<512Q', m['ramki'][pt_pa]))
    t[pt_i] = f(t[pt_i])
    m['ramki'][pt_pa] = struct.pack('<512Q', *t)


sprawdz(z_usterka(fp=lambda p: p['stos']['strony'][0].update(pa=hex(int(p['stos']['strony'][0]['pa'], 16) + 0x1000)))[0] is False,
        'T7 PA strony w rekordzie adaptera != tablice migawki -> sprzecznosc')
sprawdz(z_usterka(fm=lambda m: m['ramki'].pop(pt_pa))[0] is None, 'T8 tablica stron stosu poza migawka (niepelna translacja) -> odrzucone')
sprawdz(z_usterka(fm=lambda m: lisc(m, lambda e: e & ~1))[0] is False, 'T9 strona stosu nieobecna w tablicach migawki -> sprzecznosc')
def u_wszystkie(m, tylko_lisc=False):
    for wp in (wpisy[3:] if tylko_lisc else wpisy):
        pa, i = int(wp['tablica'], 16), wp['indeks']
        t = list(struct.unpack('<512Q', m['ramki'][pa]))
        t[i] |= 4
        m['ramki'][pa] = struct.pack('<512Q', *t)


sprawdz(z_usterka(fm=u_wszystkie)[0] is False, 'T10 strona stosu dostepna z U=1 na wszystkich poziomach -> sprzecznosc')
sprawdz(z_usterka(fm=lambda m: u_wszystkie(m, True))[0] is True,
        'T10b U=1 tylko w lisciu (wyzsze poziomy U=0): uprawnienie efektywne nadzorcy -> przyjete (semantyka x86)')
sprawdz(z_usterka(fm=lambda m: lisc(m, lambda e: e & ~2))[0] is False, 'T11 strona stosu tylko do odczytu -> sprzecznosc')
sprawdz(z_usterka(fm=lambda m: m['meta'].update(rejestry_tekst=m['meta']['rejestry_tekst']
                                                   .replace('RAX=0000000000000000', 'RAX=0000000000000001')))[0] is False,
        'T12 migawka z innymi rejestrami (inna obserwacja) -> sprzecznosc')
sprawdz(z_usterka(fm=lambda m: m['meta']['artefakty'].update(numer_punktu=1))[0] is False and
        z_usterka(fm=lambda m: m['meta']['artefakty'].update(sesja='inna'))[0] is False, 'T13 migawka innego punktu / sesji -> sprzecznosc')
sprawdz(KX.ocen_punkt(pk, sb, None, ELF, ELF_P, ses)[0] is None, 'T14 brak migawki obserwacji -> odrzucone')
sprawdz(KX.ocen_punkt(pk2, None, M.wczytaj_migawke(d2 / 'migawka-00-K0-baza'), ELF, ELF_P, ses)[0] is None,
        'T18 sciezka A: stos zadeklarowany w rekordzie, bajty niedostepne / niezgodne -> odrzucone')
sprawdz(z_usterka(fp=lambda p: p['stos'].update(strony=[]))[0] is None, 'T15 brak metadanych translacji stron -> odrzucone')
_pa = copy.deepcopy(pk2)
_pa.pop('stos')
sprawdz(KX.ocen_punkt(_pa, None, M1, ELF, ELF_P, ses)[0] is False and
        KX.ocen_punkt(_pa, None, M.wczytaj_migawke(d2 / 'migawka-00-K0-baza'), ELF, ELF_P, ses)[0] is True,
        'T17 sciezka A bez stosu: migawka innej obserwacji -> sprzecznosc; wlasna -> przyjete (K4)')
sprawdz(z_usterka(fm=lambda m: m['meta']['rejestry'].update(CR3=m['meta']['rejestry']['CR3'] + 0x1000))[0] is False,
        'T16 CR3 migawki != CR3 stosu -> sprzecznosc')
print(f'[V6-OBS-R-KONTEKST] ok={ok} fail={fail}')
sys.exit(1 if fail else 0)
