#!/usr/bin/env python3
"""Surowe dowody DMA w oknach zatwierdzonego artefaktu GPU-G4."""
import hashlib
import pathlib
import struct
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import audyt_tablic as A
import gpu_natywne_6s5a as G
import migawka_6s5a as M
import uklad_jadra_kvm3 as UK

POLA = {'VirtioGpuDriver': ('cmd_vaddr', 'cmd_paddr', 'cmd_pages', 'controlq', 'cmd_count', 'cmd_state', 'pending_head'),
        'VirtQueue': ('dev', 'queue_index', 'queue_size', 'outstanding_heads', 'desc', 'avail', 'used', 'desc_phys',
                      'driver_phys', 'device_phys', 'last_used_idx', 'num_free', 'initialized')}
ROZMIARY = {'req_size': 48, 'resp_size': 24, 'desc_size': 16, 'used_elem_size': 8}
OFFSET_ODPOWIEDZI = 128 * 1024  # VIRTIO_GPU_CMD_RESP_OFFSET, potwierdzony w źródle i ELF
MODUL_QEMU = pathlib.Path('/usr/lib/x86_64-linux-gnu/qemu/hw-display-virtio-gpu.so')
SHA_MODULU = '375a075bc46dd91b40886351ff9d6e9e34f7d180b488208b0737729417a27cdc'


def wyrazenia():
    w = {}
    for t, pola in POLA.items():
        w[t + '_rozmiar'] = f'sizeof({t})'
        for p in pola:
            w[t + '_' + p] = f'(long)&(({t}*)0)->{p}'
            w[t + '_' + p + '_n'] = f'sizeof((({t}*)0)->{p})'
    w.update(req_size='sizeof(VirtioGpuSetScanout)', resp_size='sizeof(VirtioGpuCtrlHdr)',
             desc_size='sizeof(VirtqDesc)', used_elem_size='sizeof(VirtqUsedElem)')
    return w


def zbuduj_uklad(elf):
    wyr = wyrazenia()
    w, err = UK.gdb(elf, wyr, {})
    if set(wyr) != set(w) or any(w[k] != n for k, n in ROZMIARY.items()):
        raise ValueError(f'Niekompletny układ DMA G4: {sorted(set(wyr)-set(w))} {err}')
    return {'format': 'g4-dma-1', 'elf_sha256': hashlib.sha256(pathlib.Path(elf).read_bytes()).hexdigest(),
            'offset_odpowiedzi': OFFSET_ODPOWIEDZI, 'pola': w}


def pola(b, u, typ):
    w = u['pola']
    rozmiar = w[typ + '_rozmiar']
    if typ == 'VirtioGpuDriver' and rozmiar > 0 and len(b) >= rozmiar and len(b) % rozmiar == 0:
        b = b[:rozmiar]  # g_gpu_drivers jest tablicą; scenariusz używa slotu 0
    if len(b) != rozmiar:
        raise ValueError(f'Niepoprawny rozmiar {typ}')
    d = {}
    for p in POLA[typ]:
        off, n = w[typ + '_' + p], w[typ + '_' + p + '_n']
        if not (0 <= off < len(b) and n in (1, 2, 4, 8) and off + n <= len(b)):
            raise ValueError(f'Pole {typ}.{p} poza strukturą')
        d[p] = int.from_bytes(b[off:off+n], 'little')
    return d


def fragmenty(va, n, tlumacz):
    """Ograniczone fragmenty odczytu, z adresami wyliczonymi z tablic tej obserwacji."""
    if not (0 < n <= 8192 and 0 < va < 2**64 and va + n <= 2**64 and
            M.va_kanoniczny(va) and M.va_kanoniczny(va+n-1) and va >> 47 == (va+n-1) >> 47):
        raise ValueError('Zakres odczytu DMA poza domeną')
    frag = []
    while n:
        pa = tlumacz(va)
        dl = min(n, 4096 - (va & 4095))
        if not isinstance(pa, int) or not (0 < pa < 0x100000000 and pa + dl <= 0x100000000):
            raise A.BrakDanych(f'Brak prawidłowej translacji DMA {va:#x}')
        frag.append({'va': va, 'pa': pa, 'n': dl})
        va, n = va + dl, n - dl
    return frag


def kolejka_poprawna(q):
    n = q['queue_size']
    return 0 < n <= 32768 and n & (n - 1) == 0


def przechwyc(z, drv_raw, u, odmowa, zapisz, wynik):
    """Czyta tylko pamięć w zatrzymanym oknie. Nie interpretuje odpowiedzi jako sukcesu."""
    d = pola(drv_raw, u, 'VirtioGpuDriver')
    def czytaj(nazwa, va, n):
        fr = fragmenty(va, n, z.tlumacz)
        b = b''.join(z.fiz(f['pa'], f['n']) for f in fr)
        wynik[nazwa] = dict(zapisz(nazwa, b), fragmenty=fr)
        return b
    q = pola(czytaj('controlq', d['controlq'], u['pola']['VirtQueue_rozmiar']), u, 'VirtQueue')
    if not kolejka_poprawna(q):
        return wynik
    avail = czytaj('avail', q['avail'], 4)
    used = czytaj('used', q['used'], 4)
    if not odmowa:
        return wynik
    idx_a, idx_u = struct.unpack_from('<H', avail, 2)[0], struct.unpack_from('<H', used, 2)[0]
    maska = q['queue_size'] - 1
    head = struct.unpack('<H', czytaj('avail-ostatni', q['avail'] + 4 + 2 * ((idx_a - 1) & maska), 2))[0]
    czytaj('used-ostatni', q['used'] + 4 + 8 * ((idx_u - 1) & maska), 8)
    czytaj('zadanie', d['cmd_vaddr'], ROZMIARY['req_size'])
    if head < q['queue_size']:
        b = czytaj('deskryptor-zadania', q['desc'] + 16 * head, 16)
        next_id = struct.unpack_from('<H', b, 14)[0]
        if next_id < q['queue_size']:
            czytaj('deskryptor-odpowiedzi', q['desc'] + 16 * next_id, 16)
    czytaj('odpowiedz', d['cmd_vaddr'] + OFFSET_ODPOWIEDZI, ROZMIARY['resp_size'])
    return wynik


def ocen_punkt(k, dw, o, u, zdek, odmowa):
    """Niezależna translacja i dekodowanie bajtów zapisanych w dossier."""
    opis = o.get('dma') or {}
    drv_raw = dw.plik((o.get('pamiec') or {}).get('g_gpu_drivers'), 'sterownik DMA')
    mig = G.migawka_obserwacji(k, dw, o, o['punkt'])
    rs = G.rejestry_stanu(o.get('rejestry_surowe'))
    if drv_raw is None or mig is None or rs is None:
        k.w(None, 'Brak sterownika lub tablic DMA'); return None
    cz = M.CzytnikMigawki(mig['ramki'])
    def czytaj(nazwa, va, n, pa=None):
        rek = opis.get(nazwa)
        b = dw.plik(rek, f'{o["punkt"]}/DMA/{nazwa}')
        if b is None:
            return None
        try:
            f = fragmenty(va, n, lambda a: A.tlumacz(cz, rs['CR3'], a))
        except A.BrakDanych as ex:
            k.w(None, f'{nazwa}: brak translacji ({ex})'); return None
        except ValueError as ex:
            k.w(False, f'{nazwa}: sprzeczny zakres ({ex})'); return None
        k.w(rek.get('fragmenty') == f, f'{o["punkt"]}/{nazwa}: translacja DMA z tablic obserwacji')
        if pa is not None:
            k.w(all(x['pa'] == pa + x['va'] - va for x in f), f'{nazwa}: adres fizyczny DMA zgodny z polem sterownika')
        if len(b) != n:
            k.w(False, f'{nazwa}: niepoprawna długość zrzutu'); return None
        return b
    d = pola(drv_raw, u, 'VirtioGpuDriver')
    qb = czytaj('controlq', d['controlq'], u['pola']['VirtQueue_rozmiar'])
    if qb is None:
        return None
    q = pola(qb, u, 'VirtQueue')
    if not k.w(kolejka_poprawna(q), 'Prawidłowa wielkość controlq'):
        return None
    k.w(q['dev'] == zdek['drv']['dev'] and q['queue_index'] == 0 and q['initialized'] == 1 and
        q['outstanding_heads'] == 0 and q['num_free'] == q['queue_size'] and d['cmd_state'] == 0 and
        d['pending_head'] == 0xffffffff, 'Controlq spójna po zakończeniu polecenia')
    k.w(d['cmd_pages'] * 4096 >= OFFSET_ODPOWIEDZI + 16384, 'Bufor polecenia obejmuje obszar odpowiedzi')
    av = czytaj('avail', q['avail'], 4, q['driver_phys'])
    us = czytaj('used', q['used'], 4, q['device_phys'])
    if av is None or us is None:
        return None
    ai, ui = struct.unpack_from('<H', av, 2)[0], struct.unpack_from('<H', us, 2)[0]
    k.w(ai == ui == q['last_used_idx'], 'Indeksy avail / used / last_used spójne')
    if odmowa:
        ocen_odmowe(k, czytaj, d, q, ai, ui, zdek)
    return d['cmd_count'], ai, ui, d['controlq'], d['cmd_vaddr'], d['cmd_paddr']


def ocen_odmowe(k, czytaj, d, q, ai, ui, zdek):
    maska = q['queue_size'] - 1
    ab = czytaj('avail-ostatni', q['avail'] + 4 + 2*((ai-1)&maska), 2, q['driver_phys'] + 4 + 2*((ai-1)&maska))
    ub = czytaj('used-ostatni', q['used'] + 4 + 8*((ui-1)&maska), 8, q['device_phys'] + 4 + 8*((ui-1)&maska))
    req = czytaj('zadanie', d['cmd_vaddr'], 48, d['cmd_paddr'])
    resp = czytaj('odpowiedz', d['cmd_vaddr'] + OFFSET_ODPOWIEDZI, 24, d['cmd_paddr'] + OFFSET_ODPOWIEDZI)
    rec = zdek['rek']; drv = zdek['drv']
    b = 3 - drv['resource_id']
    # Oryginał wynika z zerowanej struktury req{} i stałego, przypiętego wywołania setup(1024,768,false).
    # Porównujemy KAŻDY bajt końcowego żądania, w tym flagi, ctx_id, padding i identyfikatory.
    oryginal = struct.pack('<IIQIIIIIIII', G.C['SET_SCANOUT'], 0, 0, 0, 0, 0, 0, 1024, 768, drv['scanout_id'], b)
    oczek = bytearray(oryginal); struct.pack_into('<I', oczek, 32, 1025)
    k.w(req == oczek if req is not None else None, 'DMA SET_SCANOUT: dokładnie jeden zmieniony parametr, wszystkie pozostałe bajty zgodne')
    if ab is not None and ub is not None:
        head = struct.unpack('<H', ab)[0]; id_used, used_len = struct.unpack('<II', ub)
        k.w(head == id_used and head < q['queue_size'], 'Tożsamość ostatniego łańcucha avail/used')
        k.w(used_len == 24, 'Rzeczywista długość odpowiedzi z used ring')
        if head < q['queue_size']:
            db = czytaj('deskryptor-zadania', q['desc'] + 16*head, 16, q['desc_phys'] + 16*head)
            if db is not None:
                pa, n, flagi, nxt = struct.unpack('<QIHH', db)
                k.w((pa, n, flagi) == (d['cmd_paddr'], 48, 1) and nxt != head and nxt < q['queue_size'], 'Deskryptor żądania SET_SCANOUT')
                if nxt < q['queue_size']:
                    rb = czytaj('deskryptor-odpowiedzi', q['desc'] + 16*nxt, 16, q['desc_phys'] + 16*nxt)
                    if rb is not None:
                        k.w(struct.unpack('<QIHH', rb) == (d['cmd_paddr'] + OFFSET_ODPOWIEDZI, 24, 2, 0), 'Deskryptor odpowiedzi SET_SCANOUT')
        z = [x for x in rec['zdarzenia'] if x['rodzaj'] == G.ZD['KOMENDA'] and x['polecenie'] == G.C['SET_SCANOUT'] and x['a'] == b]
        if len(z) == 1 and G.zakonczenie(z[0])['obserwowane']:
            raw = G.zakonczenie(z[0])
            k.w(raw['used_len'] == used_len, 'Długość rekordu zgodna z surowym used ring')
            if resp is not None:
                typ, flagi, fence, _, _ = struct.unpack('<IIQII', resp)
                k.w((typ, flagi, fence) == (raw['typ'], raw['flagi'], raw['fence_id']), 'Nagłówek DMA zgodny z surowym zakończeniem rekordu')
        else:
            k.w(None if not z or len(z) == 1 else False, 'Brak jednoznacznego zakończenia SET_SCANOUT B')
    if resp is not None:
        k.w(struct.unpack('<IIQII', resp) == (0x1205, 0, 0, 0, 0), 'Zachowana rzeczywista odpowiedź ERR_INVALID_PARAMETER')
