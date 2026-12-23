#!/usr/bin/env python3
"""Faza 6-S.5a (akceptacja natywna): JEDNA ograniczona sesja KVM z jadrem DIAGNOSTYCZNYM i audytem ramek w punktach
kontrolnych.

Zasady (autoryzacja 6-S.5a natywna):
  - KVM jawnie (-accel kvm jedynym akceleratorem) + query-kvm enabled/present; brak powrotu do TCG;
  - MemAvailable >= 4096 MiB przed startem; jedno QEMU naraz (blokada_qemu.WylacznoscQemu); katalog sesji nowy;
  - JEDNO wywolanie QEMU; twardy budzet wykonania 300 s od startu procesu QEMU (po nim: quit / kill, wynik NIEKOMPLETNY);
  - nosniki jednorazowe: ISO tylko do odczytu, prywatna kopia OVMF VARS; brak dyskow hosta i zaakceptowanych obrazow;
  - profil QEMU identyczny z 6-S.4-R (JEDEN port szeregowy). Wariant v2: sesja kvm-1 z drugim portem (COM2) zatrzymala
    sie w BRB na bledzie konsoli UEFI (OutputString EFI_DEVICE_ERROR) - COM2 usuniety.
Punkt kontrolny: jadro (PID 0, IF = 0) wypisuje twierdzenia (procesy, rekordy SHM) i "PUNKT <n> OKNO", po czym odczekuje
staly czas wirtualny (HPET stoi podczas zatrzymania VM). Host: stop w oknie (dowod: brak "KONIEC-OKNA" w COM1, RIP w
diag6s5a_okno_audytu, IF = 0), rejestry, odczyt z pamieci goscia (rejestr przestrzeni VMM, tablica procesow, mapy PMM,
kopia kontraktu rozruchu), audyt ramek audyt_tablic.audytuj_ramki, cont.
Zrodla audytora: pamiec goscia czytana przez QMP (niezalezna od twierdzen jadra); rekordy SHM i lista procesow sa
TWIERDZENIAMI weryfikowanymi wzgledem lisci (model audytora 6-S.5a). Licznik przyszlej Fazy 6-S.5b NIE istnieje i nie
jest wejsciem.
Uzycie: sesja_6s5a.py --sesja NAZWA --iso ISO --elf ELF --stripped JADRO --manifest JSON --uklad UKLAD.json
"""
import argparse
import json
import re
import shutil
import struct
import subprocess
import sys
import threading
import time
from pathlib import Path

R = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(R / 'narzedzia' / 'brb'))
from blokada_qemu import WylacznoscQemu  # noqa: E402
import uruchom_ovmf as U  # noqa: E402
import audyt_tablic as A  # noqa: E402
import sesja_6s4 as S4  # noqa: E402
from skrot_zasobooszczedny import sha256_pliku  # noqa: E402

SESJE = R / '.brb-build/6s5a-nat/sesje-v2'
BUDZET_S = 300.0
ZAPAS_AUDYTU_S = 45.0       # ponizej tego zapasu budzetu punkt jest wznawiany bez audytu (NIEWYKONANY)
STANY_ZYWE = {'GOTOWY', 'ZABLOKOWANY', 'ZABLOKOWANY_MYSZ', 'ZABLOKOWANY_ZDARZENIE', 'ZABLOKOWANY_KLAWIATURA'}
STANY = ['PUSTY', 'GOTOWY', 'ZABLOKOWANY', 'ZABLOKOWANY_MYSZ', 'ZABLOKOWANY_ZDARZENIE', 'ZABLOKOWANY_KLAWIATURA', 'KONCZACY']
PORAZKI = S4.PORAZKI


def sha(p):
    return sha256_pliku(p)[0]


def info_rejestry(qmp):
    t = qmp.polecenie('human-monitor-command', **{'command-line': 'info registers'}).get('return', '')
    pole = lambda n: int(m[1], 16) if (m := re.search(r'\b' + n + r'=([0-9a-fA-F]+)', t)) else None  # noqa: E731
    w = {k: pole(k) for k in ('RIP', 'RFL', 'CR0', 'CR3', 'CR4', 'EFER')}
    m = re.search(r'\bCS\s*=([0-9a-fA-F]+)', t)   # QEMU: "CS =0010 ..."
    w['CS'] = int(m[1], 16) if m else None
    return w, t


def symbol_rip(symbole, rip):
    lo, hi, naz = 0, len(symbole) - 1, None
    while lo <= hi:
        m = (lo + hi) // 2
        if symbole[m][0] <= rip:
            naz, lo = symbole[m], m + 1
        else:
            hi = m - 1
    return f'{naz[1]}+{rip - naz[0]:#x}' if naz else None


def metadane_cpu(log, qmp):
    """Metadane CPU: CPUID goscia (jadro, COM1) skrzyzowane z QOM (phys-bits) i CPU hosta (KVM -cpu max)."""
    m = re.search(r'\[6S5A-KVM\] CPU cpuid_maxphyaddr=(\d+) cpuid_page1gb=(\d+) cpuid_lm=(\d+)', log)
    t = re.search(r'\[6S5A-KVM\] CPU tryb ia32e\(efer.lma\)=(\d) pae=(\d) la57=(\d) poziomy=(\d)', log)
    wyn = {'gosc': None, 'qom': {}, 'host': {}}
    if m:
        wyn['gosc'] = {'maxphyaddr': int(m[1]), 'page1gb': m[2] == '1', 'lm': m[3] == '1'}
    if t:
        wyn['tryb'] = {'ia32e': t[1] == '1', 'pae': t[2] == '1', 'la57': t[3] == '1', 'poziomy': int(t[4])}
    try:
        cpus = qmp.polecenie('query-cpus-fast').get('return', [])
        sc = cpus[0]['qom-path'] if cpus else None
        for p in ('phys-bits', 'host-phys-bits', 'pdpe1gb', 'host-phys-bits-limit'):
            o = qmp.polecenie('qom-get', path=sc, property=p) if sc else {}
            wyn['qom'][p] = o.get('return', o.get('error', {}).get('desc'))
    except Exception as e:  # noqa: BLE001
        wyn['qom']['blad'] = str(e)
    ci = Path('/proc/cpuinfo').read_text()
    a = re.search(r'address sizes\s*:\s*(\d+) bits physical', ci)
    wyn['host'] = {'phys_bits': int(a[1]) if a else None, 'pdpe1gb': ' pdpe1gb' in ci.split('\n\n')[0]}
    g, q, h = wyn['gosc'], wyn['qom'], wyn['host']
    zgod = []
    if g:
        pb = q.get('phys-bits')
        if isinstance(pb, int) and pb > 0:
            zgod.append(('maxphyaddr=QOM phys-bits', g['maxphyaddr'] == pb))
        elif q.get('host-phys-bits') is True and h['phys_bits']:
            zgod.append(('maxphyaddr=host (host-phys-bits)', g['maxphyaddr'] == h['phys_bits']))
        if isinstance(q.get('pdpe1gb'), bool):
            zgod.append(('page1gb=QOM pdpe1gb', g['page1gb'] == q['pdpe1gb']))
        else:
            zgod.append(('page1gb=host pdpe1gb', g['page1gb'] == h['pdpe1gb']))
    wyn['zgodnosc'] = zgod
    ok = bool(g) and len(zgod) >= 2 and all(z for _, z in zgod)
    wyn['audytor'] = {'maxphyaddr': g['maxphyaddr'] if g else None, 'page1gb': g['page1gb'] if g else None,
                      'zweryfikowane': ok, 'zrodlo': 'CPUID goscia (jadro diag, COM1) vs ' + ', '.join(n for n, _ in zgod)}
    return wyn


PUNKTY_OCZEKIWANE = ['K0-baza', 'K1-A-B-zywe', 'K2-po-zakonczeniu-A', 'K3-po-F1', 'K4-F2-stan-terminalny',
                     'K5-po-aktywacjach-regionow', 'K6-koniec']
# Linia okna musi byc kompletna (z koncem wiersza): inaczej jadro moze jeszcze wypisywac ja na COM1 (RIP poza oknem).
RE_OKNO = re.compile(r'PUNKT (\S+) OKNO ms=\d+\r?\n')
KANAREK_STOSU = 0xB0057E11CADA0001          # jadro/mm/stos_jadra.h KERNEL_STACK_CANARY
STRONA_OCHRONNA = 4096                      # jadro/mm/stos_jadra.h ROZMIAR_GUARD_PAGE_BAJTY


def przejdz_va(cz, cr3, va, nxe):
    """VA -> lisc z uprawnieniami EFEKTYWNYMI (AND R/W i U/S, OR XD na wszystkich poziomach) i wpisami kazdego poziomu."""
    tab, w, u, xd, poz = cr3 & A.MASKA_ADRESU, True, True, False, []
    for poziom in (4, 3, 2, 1):
        idx = (va >> (12 + 9 * (poziom - 1))) & 511
        e = cz.tablica(tab)[idx]
        poz.append({'poziom': poziom, 'tablica': hex(tab), 'indeks': idx, 'wpis': hex(e)})
        if not e & 1:
            return {'obecny': False, 'brak_na_poziomie': poziom, 'poziomy': poz}
        w, u, xd = w and bool(e & 2), u and bool(e & 4), xd or bool(e >> 63 & 1)
        if poziom == 1 or (poziom in (2, 3) and e & A.BIT_PS):
            rozm = 1 << (12 + 9 * (poziom - 1))
            return {'obecny': True, 'rozmiar': rozm, 'pa': hex((e & A.MASKA_ADRESU & ~(rozm - 1)) | (va & (rozm - 1))),
                    'zapisywalny': w, 'uzytkownik': u, 'wykonywalny': not (xd and nxe), 'poziomy': poz}
        tab = e & A.MASKA_ADRESU
    return {'obecny': False, 'poziomy': poz}


def inspekcja_ist(qmp, cz, kat, baza, rej_txt, nxe, korzenie, procesy, seg, sym_s):
    """6-S.5a-IST: strona ochronna stosu IST1 (#DF). Tylko odczyt; bez wyzwalania #DF."""
    out = {}
    st = sym_s.get('stos_ist_double_fault')
    tss = sym_s.get('globalny_tss')
    if not st or not tss:
        return {'blad': 'brak symboli stos_ist_double_fault / globalny_tss'}
    va0, rozm = st
    out['stos_ist_df'] = {'va': hex(va0), 'rozmiar': hex(rozm), 'wyrownanie_4k': va0 % 4096 == 0, 'koniec': hex(va0 + rozm)}
    out['strona_ochronna_zamierzona'] = {'od': hex(va0), 'do': hex(va0 + STRONA_OCHRONNA)}
    m = re.search(r'\bTR\s*=\s*([0-9a-fA-F]+) ([0-9a-fA-F]+) ([0-9a-fA-F]+)', rej_txt)
    out['TR'] = {'selektor': m[1], 'baza': hex(int(m[2], 16)), 'limit': hex(int(m[3], 16))} if m else None
    out['TR_baza_=_globalny_tss'] = bool(m) and int(m[2], 16) == tss[0]
    d = A.czytaj_zmienna(qmp, cz, baza, tss[0], 0x68, (kat / 'tmp.bin').resolve())
    ist = [struct.unpack_from('<Q', d, 0x24 + 8 * i)[0] for i in range(7)]
    out['TSS'] = {'rsp0': hex(struct.unpack_from('<Q', d, 4)[0]), 'ist1..7': [hex(x) for x in ist],
                  'ist1_=_koniec_stosu_df': ist[0] == va0 + rozm}
    # Ramka fizyczna strony ochronnej wg ukladu obrazu (niezalezna od mapowania) i aliasy
    s0 = seg[0]
    pa_obraz = s0['pa_od'] + va0 - s0['va_od']
    out['pa_wg_ukladu_obrazu'] = hex(pa_obraz)
    korz = {'baza': baza, 'cr3_cpu': None}
    m3 = re.search(r'\bCR3=([0-9a-fA-F]+)', rej_txt)
    if m3:
        korz['cr3_cpu'] = int(m3[1], 16) & A.MASKA_ADRESU
    for i, k in enumerate(korzenie or []):
        korz[f'rejestr[{i}]'] = k
    for pid, _stan, pa in procesy:
        if pa:
            korz[f'proces[{pid}]'] = pa
    widok = {}
    for n, k in korz.items():
        if k is None:
            continue
        try:
            g = przejdz_va(cz, k, va0, nxe)
            p1 = przejdz_va(cz, k, va0 + STRONA_OCHRONNA, nxe)
            widok[n] = {'korzen': hex(k), 'strona_ochronna': g,
                        'pierwsza_strona_stosu': {x: p1.get(x) for x in ('obecny', 'pa', 'zapisywalny', 'uzytkownik', 'wykonywalny')}}
        except Exception as e:  # noqa: BLE001
            widok[n] = {'korzen': hex(k), 'blad': str(e)}
    out['mapowanie'] = widok
    al = {}
    for n, va in (('HHDM', A.HHDM + pa_obraz), ('tozsamosc', pa_obraz)):
        try:
            al[n] = {'va': hex(va), **{x: v for x, v in przejdz_va(cz, baza, va, nxe).items() if x != 'poziomy'}}
        except Exception as e:  # noqa: BLE001
            al[n] = {'va': hex(va), 'blad': str(e)}
    out['aliasy_w_bazie'] = al
    try:
        kan = A.czytaj_zmienna(qmp, cz, baza, va0 + STRONA_OCHRONNA, 8, (kat / 'tmp.bin').resolve())
        out['kanarek_za_strona_ochronna'] = {'wartosc': hex(struct.unpack('<Q', kan)[0]),
                                             'zgodny': struct.unpack('<Q', kan)[0] == KANAREK_STOSU}
    except Exception as e:  # noqa: BLE001
        out['kanarek_za_strona_ochronna'] = {'blad': str(e)}
    obecne = [n for n, v in widok.items() if (v.get('strona_ochronna') or {}).get('obecny')]
    nieobecne = [n for n, v in widok.items() if v.get('strona_ochronna') and not v['strona_ochronna'].get('obecny')]
    out['obecna_w_korzeniach'], out['nieobecna_w_korzeniach'] = obecne, nieobecne
    if obecne and not nieobecne:
        out['klasyfikacja'] = 'POTWIERDZONE: zamierzona strona ochronna OBECNA (P=1) we wszystkich korzeniach'
    elif nieobecne and not obecne:
        out['klasyfikacja'] = 'strona ochronna NIEOBECNA (P=0) we wszystkich korzeniach'
    else:
        out['klasyfikacja'] = 'NIESPOJNE / UNKNOWN'
    return out


def werdykt_punktu(pk):
    """PASS tylko gdy: migawka spojna (stop w oknie, IF=0, ring 0, CR3=baza, RIP w oknie), rejestr odczytany, twierdzenia
    procesow zgodne z pamiecia, rekordy SHM kompletne, audyt PASS. Inaczej FAIL (naruszenia) albo NIEKOMPLETNE."""
    a = pk.get('audyt')
    if 'blad' in pk or not isinstance(a, dict):
        return 'NIEKOMPLETNE'
    if a.get('werdykt') == 'FAIL':
        return 'FAIL'
    warunki = [all((pk.get('spojnosc_migawki') or {}).values()), pk.get('blad_rejestru') is None,
               pk.get('procesy_twierdzenia_vs_pamiec') == 'ZGODNE', pk.get('shm_kompletne') is True, a.get('werdykt') == 'PASS']
    return 'PASS' if all(warunki) else 'NIEKOMPLETNE'


def segmenty_audytora(elf, baza_fiz):
    seg, out = S4.segmenty(), []
    for s in seg:
        out.append({'va_od': s['va'], 'va_do': (s['va'] + s['memsz'] + 0xFFF) & ~0xFFF, 'pa_od': baza_fiz + s['va'] - seg[0]['va'],
                    'w': 'W' in s['flg'], 'x': 'E' in s['flg']})
    return out


class Punkt:
    """Zbieranie danych punktu kontrolnego (VM zatrzymana) i audyt."""
    def __init__(self, qmp, kat, uklad, symbole, log, seg, cpu, sym_s=None):
        self.qmp, self.kat, self.u, self.sym, self.log, self.seg, self.cpu = qmp, kat, uklad, symbole, log, seg, cpu
        self.sym_s = sym_s or {}

    def zmienna(self, cz, baza, nazwa, n):
        return A.czytaj_zmienna(self.qmp, cz, baza, self.u['symbole'][nazwa], n, (self.kat / 'tmp.bin').resolve())

    def wykonaj(self, nazwa):
        w = {'punkt': nazwa}
        rej, surowe = info_rejestry(self.qmp)
        w['rejestry'] = {k: (hex(v) if v is not None else None) for k, v in rej.items()}
        w['rip_symbol'] = symbol_rip(self.sym, rej['RIP'] or 0)
        w['if'] = bool((rej['RFL'] or 0) >> 9 & 1)
        w['ring'] = (rej['CS'] or 0) & 3
        cz = A.Czytnik(self.qmp)
        baza = (rej['CR3'] or 0) & A.MASKA_ADRESU
        tw = [l for l in self.log.splitlines() if f'PUNKT {nazwa} ' in l]
        mb = [re.search(r'baza_pa=0x([0-9a-f]+)', l) for l in tw]
        baza_tw = next((int(x[1], 16) for x in mb if x), None)
        w['baza'] = hex(baza)
        w['baza_twierdzenie_jadra'] = hex(baza_tw) if baza_tw is not None else None
        w['spojnosc_migawki'] = {'IF=0': not w['if'], 'ring0': w['ring'] == 0, 'CR3=baza': baza_tw == baza,
                                 'RIP w oczekiwaniu': bool(w['rip_symbol']) and any(
                                     x in w['rip_symbol'] for x in ('diag6s5a_okno_audytu', 'czas_monotoniczny', 'hpet', 'tick_ns')),
                                 'stop w oknie': f'PUNKT {nazwa} KONIEC-OKNA' not in self.log}
        u = self.u
        try:
            korzenie, liczba = A.rejestr_z_pamieci(self.qmp, cz, baza, u['symbole']['g_rejestr_przestrzeni'], u['vmm_maks'],
                                                  (self.kat / 'tmp.bin').resolve())
        except Exception as e:  # noqa: BLE001
            korzenie, liczba = None, None
            w['blad_rejestru'] = str(e)
        tp = self.zmienna(cz, baza, 'tablica_procesow', u['proces_rozmiar'] * u['maks_procesow'])
        procesy, procesy_pelne = [], []
        for pid in range(u['maks_procesow']):
            b = tp[pid * u['proces_rozmiar']:(pid + 1) * u['proces_rozmiar']]
            stan = struct.unpack_from('<i', b, u['off_stan'])[0]
            prz = struct.unpack_from('<Q', b, u['off_przestrzen'])[0]
            cr3f = struct.unpack_from('<Q', b, u['off_cr3'])[0]
            nst = STANY[stan] if 0 <= stan < len(STANY) else f'?{stan}'
            pa = A.tlumacz(cz, baza, prz) if prz else None
            if pid == 0 or nst != 'PUSTY' or prz:
                procesy_pelne.append({'pid': pid, 'stan': nst, 'przestrzen_va': hex(prz), 'przestrzen_pa': hex(pa) if pa else None,
                                      'pole_cr3': hex(cr3f)})
            if pid and (nst != 'PUSTY' or prz):
                procesy.append((pid, nst, pa or 0))
        w['procesy_z_pamieci'] = procesy_pelne
        pmm = {'wolne': self.zmienna(cz, baza, 'mapa_bitowa', u['mapa_rozmiar']),
               'dostepne': self.zmienna(cz, baza, 'mapa_dostepnosci', u['mapa_rozmiar'])}
        shm = []
        for l in tw:
            m = re.search(r'SHM pid=(\d+) va=0x([0-9a-f]+) pa=0x([0-9a-f]+) wyc=(\d) przestrzen_pa=0x([0-9a-f]+)', l)
            if m:
                r = (int(m[5], 16), int(m[2], 16), int(m[3], 16))
                shm.append(r + (True,) if m[4] == '1' else r)
        n_shm = next((int(x[1]) for l in tw if (x := re.search(r'SHM-REKORDOW=(\d+)', l))), None)
        w['shm_twierdzenia'] = [[hex(x) if isinstance(x, int) else x for x in r] for r in shm]
        w['shm_kompletne'] = n_shm == len(shm)
        # porownanie twierdzen jadra (PROC) z pamiecia
        tw_proc = {int(m[1]): (m[2], int(m[3], 16)) for l in tw
                   if (m := re.search(r'PROC pid=(\d+) stan=(\S+) gen=\d+ przestrzen_pa=0x([0-9a-f]+)', l))}
        pam = {p['pid']: (p['stan'], int(p['przestrzen_pa'], 16) if p['przestrzen_pa'] else 0) for p in procesy_pelne
               if p['pid'] == 0 or p['stan'] != 'PUSTY'}
        w['procesy_twierdzenia_vs_pamiec'] = 'ZGODNE' if tw_proc == pam else {'twierdzenia': tw_proc, 'pamiec': pam}
        wej = {'baza': baza, 'korzenie': korzenie, 'liczba_rejestru': liczba, 'cr3_cpu': rej['CR3'],
               'procesy': procesy, 'nxe': bool((rej['EFER'] or 0) >> 11 & 1), 'cpu': self.cpu['audytor'], 'pmm': pmm,
               'segmenty': self.seg, 'shm': shm if w['shm_kompletne'] else None, 'stany_zywe': STANY_ZYWE}
        t0 = time.monotonic()
        wyn = A.audytuj_ramki(cz, wej)
        w['audyt_s'] = round(time.monotonic() - t0, 2)
        wyn.pop('_liczone', None)
        w['audyt'] = json.loads(json.dumps(wyn, default=lambda o: sorted(o) if isinstance(o, set) else str(o)))
        w['korzenie_rejestru'] = [hex(k) for k in (korzenie or [])]
        w['liczba_rejestru'] = liczba
        w['tablice_odczytane'] = len(cz.pamiec)
        w['w10'] = self.w10(cz, baza, pmm, set(cz.pamiec))
        try:
            w['ist_df'] = inspekcja_ist(self.qmp, cz, self.kat, baza, surowe, wej['nxe'], korzenie, procesy, self.seg, self.sym_s)
        except Exception as e:  # noqa: BLE001
            w['ist_df'] = {'blad': f'{type(e).__name__}: {e}'}
        w['rejestry_surowe'] = surowe
        return w

    def w10(self, cz, baza, pmm, tablice):
        """Pula tablic rozruchu: zakresy kontraktu (kopia natywna jadra) vs PMM i aktywne tablice (wszystkie korzenie)."""
        u = self.u
        if 'kontrakt' not in u:
            return {'blad': 'brak ukladu kontraktu'}
        k = u['kontrakt']
        try:
            d = self.zmienna(cz, baza, 'kopia_natywna', k['rozmiar'])
        except Exception as e:  # noqa: BLE001
            return {'blad': str(e)}
        cr3_r = struct.unpack_from('<Q', d, k['off_cr3_rozruchu'])[0]
        n = struct.unpack_from('<I', d, k['off_liczba'])[0]
        out = {'cr3_rozruchu': hex(cr3_r), 'cr3_rozruchu_aktywny_jako_tablica': (cr3_r & A.MASKA_ADRESU) in tablice, 'zakresy': []}
        for i in range(min(n, k['maks'])):
            o = k['off_zakresy'] + i * k['zakres_rozmiar']
            pocz, dl = struct.unpack_from('<QQ', d, o + k['z_off_poczatek'])[0], struct.unpack_from('<Q', d, o + k['z_off_dlugosc'])[0]
            rodz, zyc = struct.unpack_from('<I', d, o + k['z_off_rodzaj'])[0], struct.unpack_from('<I', d, o + k['z_off_zycie'])[0]
            r = {'poczatek': hex(pocz), 'dlugosc': hex(dl), 'rodzaj': rodz, 'zycie': zyc}
            if rodz in (2, 6):
                ramki = range(pocz >> 12, (pocz + dl + 0xFFF) >> 12)
                r['ramek'] = len(ramki)
                r['wolne_w_pmm'] = sum(1 for f in ramki if A.bit_mapy(pmm['wolne'], f))
                r['dostepne_w_pmm'] = sum(1 for f in ramki if A.bit_mapy(pmm['dostepne'], f))
                r['aktywne_tablice'] = sum(1 for f in ramki if (f << 12) in tablice)
            out['zakresy'].append(r)
        return out


def main():
    a = argparse.ArgumentParser()
    for x in ('--sesja', '--iso', '--elf', '--stripped', '--manifest', '--uklad'):
        a.add_argument(x, required=True)
    o = a.parse_args()
    t_start = time.monotonic()
    iso, elf, stripped = Path(o.iso).resolve(), Path(o.elf).resolve(), Path(o.stripped).resolve()
    S4.ELF = elf
    if not re.fullmatch(r'[A-Za-z0-9_-]+', o.sesja):
        raise SystemExit('niedozwolona nazwa sesji')
    kat = SESJE / o.sesja
    if SESJE.exists() and any(SESJE.iterdir()):
        raise SystemExit(f'{SESJE} zawiera juz sesje - autoryzacja obejmuje JEDNA sesje')
    mem = int(re.search(r'MemAvailable:\s+(\d+)', Path('/proc/meminfo').read_text())[1]) >> 10
    if mem < 4096:
        print(f'SESJA: BLOCKED - MemAvailable {mem} MiB < 4096 MiB')
        return 4
    kat.mkdir(parents=True)
    uklad = json.loads(Path(o.uklad).read_text())
    symbole = sorted((int(l.split()[0], 16), l.split()[2]) for l in subprocess.run(
        ['x86_64-linux-gnu-nm', '-n', '-C', str(elf)], capture_output=True, text=True, check=True).stdout.splitlines()
        if len(l.split()) >= 3 and l.split()[1] in 'tTwW')
    sym_s = {}
    for l in subprocess.run(['x86_64-linux-gnu-nm', '-C', '-S', str(elf)], capture_output=True, text=True, check=True).stdout.splitlines():
        p = l.split(None, 3)   # nazwa moze zawierac spacje: "(anonymous namespace)::..." (blad w kvm-2)
        if len(p) == 4 and p[3].split('::')[-1] in ('stos_ist_double_fault', 'globalny_tss'):
            sym_s[p[3].split('::')[-1]] = (int(p[0], 16), int(p[1], 16))
    w = {'sesja': o.sesja, 'mem_available_mib_przed': mem, 'iso_sha256': sha(iso), 'elf_sha256': sha(elf),
         'jadro_stripped_sha256': sha(stripped), 'budzet_s': BUDZET_S, 'punkty': [],
         'adapter_sha256': sha(Path(__file__).resolve()), 'symbole_ist': {k: [hex(a), hex(b)] for k, (a, b) in sym_s.items()}}
    manifest = json.loads(Path(o.manifest).read_text())
    w['iso_manifest'] = {k: manifest[k] for k in manifest if 'sha' in k.lower() or k in ('jadro', 'iso')}
    zmienne = kat / 'OVMF_VARS_4M.prywatna.fd'
    shutil.copyfile(U.ZMIENNE, zmienne)
    com1, sock = kat / 'com1.log', kat / 'qmp.sock'
    pol = ['qemu-system-x86_64', '-machine', 'pc,hpet=on', '-cpu', 'max', '-accel', 'kvm', '-m', '2G', '-smp', '1',
           '-nodefaults', '-no-user-config', '-vga', 'std', '-global', 'VGA.vgamem_mb=64',
           '-audiodev', 'none,id=snd', '-device', 'intel-hda', '-device', 'hda-output,audiodev=snd',
           '-netdev', 'user,id=n1,restrict=on', '-device', 'e1000,netdev=n1',
           '-drive', f'if=pflash,format=raw,unit=0,readonly=on,file={U.KOD}',
           '-drive', f'if=pflash,format=raw,unit=1,file={zmienne}',
           '-drive', f'if=none,id=cd0,media=cdrom,readonly=on,format=raw,file={iso}',
           '-device', 'ide-cd,drive=cd0,bootindex=1', '-boot', 'strict=on',
           '-serial', f'file:{com1}',
           '-qmp', f'unix:{sock},server=on,wait=off', '-display', 'none']
    (kat / 'polecenie.json').write_text(json.dumps(pol, indent=1) + '\n')
    zapis = lambda: (kat / 'sesja.json').write_text(json.dumps(w, indent=1, ensure_ascii=False) + '\n')  # noqa: E731
    with WylacznoscQemu(60):
        with open(kat / 'qemu.log', 'w') as ql:
            proc = subprocess.Popen(pol, stdout=ql, stderr=subprocess.STDOUT)
        t0 = time.monotonic()
        termin = t0 + BUDZET_S
        # Twardy budzet wykonania QEMU (niezalezny od petli i audytu): kill po 300 s od startu procesu.
        straznik = threading.Timer(BUDZET_S, lambda: (w.__setitem__('budzet_przekroczony', True), proc.kill()))
        straznik.daemon = True
        straznik.start()
        qmp = None
        try:
            qmp = U.Qmp(sock, limit=30)
            w['query-kvm'] = qmp.polecenie('query-kvm').get('return')
            if not (w['query-kvm'] or {}).get('enabled') or not w['query-kvm'].get('present'):
                w['wynik'] = 'BLOCKED: KVM nieaktywne - bez powrotu do TCG'
                return 4
            stan, log = S4.czekaj(com1, proc, 'System operacyjny gotowy!', max(1, termin - time.monotonic()))
            w['rozruch'], w['rozruch_s'] = stan, round(time.monotonic() - t0, 1)
            if stan != 'SUKCES':
                w['wynik'] = 'BLOCKED: rozruch ' + stan
                return 1
            w['stan_cpu_pulpit'] = S4.stan_cpu(qmp)
            cpu = None
            obsluzone = set()
            seg = None
            koniec_testu = None
            while time.monotonic() < termin:
                log = com1.read_bytes().decode('latin-1') if com1.exists() else ''
                nowe = [m[1] for m in RE_OKNO.finditer(log) if m[1] not in obsluzone]
                if nowe and proc.poll() is None:
                    nazwa = nowe[0]
                else:
                    nazwa = None
                por = [p for p in PORAZKI if p in log] if nazwa is None else []
                if por:
                    koniec_testu = 'PORAZKA:' + por[0]
                    break
                if nazwa is None and '[6S5A-KVM] TESTY ZAKONCZONE' in log:
                    koniec_testu = 'SUKCES'
                    break
                if proc.poll() is not None:
                    koniec_testu = f'QEMU-ZAKONCZONY:{proc.returncode}'
                    break
                if nazwa is None:
                    time.sleep(0.2)
                    continue
                obsluzone.add(nazwa)
                tp = time.monotonic()
                qmp.polecenie('stop')
                log = com1.read_bytes().decode('latin-1')
                if cpu is None:
                    cpu = metadane_cpu(log, qmp)
                    w['cpu'] = cpu
                if seg is None:
                    seg = segmenty_audytora(elf, S4.baza_fizyczna(log, S4.segmenty()))
                    w['segmenty_audytora'] = [{k: (hex(v) if isinstance(v, int) and not isinstance(v, bool) else v)
                                               for k, v in s.items()} for s in seg]
                if termin - time.monotonic() > ZAPAS_AUDYTU_S:
                    qmp.s.settimeout(120)
                    try:
                        pk = Punkt(qmp, kat, uklad, symbole, log, seg, cpu, sym_s).wykonaj(nazwa)
                    except Exception as e:  # noqa: BLE001
                        pk = {'punkt': nazwa, 'blad': f'{type(e).__name__}: {e}'}
                    qmp.s.settimeout(10)
                else:
                    pk = {'punkt': nazwa, 'audyt': 'NIEWYKONANY: brak zapasu budzetu 300 s'}
                pk['czas_zatrzymania_s'] = round(time.monotonic() - tp, 2)
                pk['werdykt_punktu'] = werdykt_punktu(pk)
                pk['t_od_startu_qemu_s'] = round(tp - t0, 1)
                w['punkty'].append(pk)
                (kat / f'punkt-{nazwa}.json').write_text(json.dumps(pk, indent=1, ensure_ascii=False) + '\n')
                zapis()
                qmp.polecenie('cont')
                print(f'[t={time.monotonic() - t0:.1f}s] punkt {nazwa}: werdykt punktu {pk["werdykt_punktu"]} audyt '
                      f'{(pk.get("audyt") or {}).get("werdykt") if isinstance(pk.get("audyt"), dict) else pk.get("audyt") or pk.get("blad")} '
                      f'IST {(pk.get("ist_df") or {}).get("klasyfikacja")} ({pk["czas_zatrzymania_s"]} s)', flush=True)
            w['test'] = koniec_testu or 'TIMEOUT-BUDZETU-300s'
            log_k = com1.read_bytes().decode('latin-1') if com1.exists() else ''
            w['punkty_rozliczenie'] = {
                'oczekiwane': PUNKTY_OCZEKIWANE,
                'zatrzymane': [p['punkt'] for p in w['punkty']],
                'brak_okna_w_logu': [n for n in PUNKTY_OCZEKIWANE if f'PUNKT {n} OKNO' not in log_k],
                'okno_bez_zatrzymania': [m[1] for m in RE_OKNO.finditer(log_k) if m[1] not in obsluzone],
                'werdykty': {p['punkt']: p.get('werdykt_punktu') for p in w['punkty']}}
            w['test_s'] = round(time.monotonic() - t0, 1)
            if time.monotonic() < termin:
                qmp.polecenie('screendump', filename=str((kat / 'ekran-koniec.png').resolve()), format='png')
                qmp.polecenie('stop')
                w['stan_cpu_koniec'] = S4.stan_cpu(qmp)
                log = com1.read_bytes().decode('latin-1')
                if termin - time.monotonic() > 20:
                    qmp.s.settimeout(max(5, termin - time.monotonic() - 5))
                    try:
                        w['jadro_w_ram'] = S4.porownaj_ram(qmp, kat, log)
                    except Exception as e:  # noqa: BLE001
                        w['jadro_w_ram'] = {'blad': str(e)}
                    qmp.s.settimeout(10)
            log = com1.read_bytes().decode('latin-1') if com1.exists() else ''
            linie = [l.strip() for l in log.splitlines() if '[6S5A-' in l or '[6S4-' in l or '[SPRZATANIE]' in l or '[SHM]' in l]
            w['linie'] = linie
            w['wynik_6s4'] = next((l for l in reversed(linie) if '[6S4-KVM] WYNIK' in l), None)
            w['wynik_6s5a'] = next((l for l in reversed(linie) if '[6S5A-KVM] WYNIK' in l), None)
            w['bledy'] = [l for l in linie if '[6S4-KVM] BLAD' in l or '[6S5A-KVM] BLAD' in l or ' BLAD ' in l.split('-R3]')[-1][:24]]
            w['wykonanie_F_po_failstop'] = [l for l in linie if 'PO POWROCIE' in l or 'WYKRYL WYKONANIE' in l]
            w['sprzatanie_terminalne'] = [l for l in log.splitlines() if '[SPRZATANIE] BLAD TERMINALNY' in l]
            return 0
        finally:
            try:
                st = Path(f'/proc/{proc.pid}/status').read_text()
                w['qemu_vmhwm_kib'] = int(re.search(r'VmHWM:\s+(\d+)', st)[1])
            except Exception as e:  # noqa: BLE001
                w['qemu_vmhwm_kib'] = f'brak: {e}'
            if qmp is not None:
                try:
                    qmp.polecenie('quit')
                except Exception:  # noqa: BLE001
                    pass
            try:
                proc.wait(timeout=15)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
            straznik.cancel()
            w['qemu_kod'] = proc.returncode
            w['qemu_czas_s'] = round(time.monotonic() - t0, 1)
            w['czas_calkowity_s'] = round(time.monotonic() - t_start, 1)
            w['iso_po'] = 'NIEZMIENIONE' if sha(iso) == w['iso_sha256'] else 'ZMIENIONE'
            zapis()
            print(json.dumps({k: w.get(k) for k in ('query-kvm', 'rozruch', 'test', 'punkty_rozliczenie', 'wynik_6s4', 'wynik_6s5a', 'bledy',
                                                    'wykonanie_F_po_failstop', 'sprzatanie_terminalne', 'qemu_vmhwm_kib',
                                                    'qemu_czas_s')}, indent=1, ensure_ascii=False)[:6000], flush=True)


if __name__ == '__main__':
    sys.exit(main())
