#!/usr/bin/env python3
"""Odrębna polityka integracji G4. Bramka natywna pozostaje zamknięta do finalizacji."""
import pathlib
import re
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import awaryjne_6s5a as AW
import gpu_g4_6s5a as F
import gpu_g4_dma_6s5a as DMA
import gpu_natywne_6s5a as G
import sesja_gpu_g4_6s5a as S
import uklad_jadra_kvm3 as UK

POLITYKA = 'POLITYKA_GPU_G4_6S5A_ADAPTER_v2'


def wynik(oc, blokada=False):
    dec = 'ZABLOKOWANE' if blokada else ('ODRZUCONE' if oc.odrzucenia else
                 'NIEKOMPLETNE' if oc.braki or not oc.spelnione else 'AKCEPTACJA-TESTOWA')
    return dict(decyzja=dec, natywna=False, kod={'ZABLOKOWANE': 3, 'ODRZUCONE': 1, 'NIEKOMPLETNE': 2, 'AKCEPTACJA-TESTOWA': 0}[dec],
                odrzucenia=oc.odrzucenia, braki=oc.braki, spelnione=oc.spelnione)


def ocen_dossier(kat, kg, uklad, u_dma, elf_sciezka, *, tryb='syntetyczny'):
    oc = AW.Ocena(); k = G.Kontekst(oc)
    if tryb != 'syntetyczny' or kg.get('status') != 'PROJEKT':
        return wynik(oc, blokada=True)
    dw = F.Dowody(kat)
    try:
        k.w(kg.get('format') == S.FORMAT and kg.get('sesja') == F.SESJA and kg.get('scenariusz') == 'GPU-G4' and
            kg.get('kod_scenariusza') == F.SCENARIUSZ and kg.get('punkty') == list(F.PUNKTY) and
            kg.get('polityka') == POLITYKA and kg.get('polityka_sha256') == AW.sha256_bajtow(pathlib.Path(__file__).read_bytes()),
            'Tożsamość projektu adaptera i polityki G4')
        if dw.d is None:
            k.w(None, 'Brak dossier G4')
        else:
            ocen(k, dw, kg, uklad, u_dma, elf_sciezka)
    except (OSError, KeyError, TypeError, ValueError, IndexError, AttributeError, *G.BLEDY_STRUKTURY) as ex:
        oc.braki.append(f'Nieczytelne dane G4: {type(ex).__name__}: {ex}')
    oc.braki.extend(dw.braki); oc.odrzucenia.extend(dw.odrzucenia)
    return wynik(oc)


def ocen(k, dw, kg, uklad, u_dma, elf_sciezka):
    d = dw.d
    k.w(d.get('tryb') == 'syntetyczny' and d.get('sesja') == F.SESJA and d.get('scenariusz') == 'GPU-G4' and
        d.get('kod_scenariusza') == F.SCENARIUSZ and d.get('adapter') == S.ADAPTER and d.get('wykonanie') is None,
        'Dossier syntetyczne właściwego adaptera')
    elf_bytes = pathlib.Path(elf_sciezka).read_bytes(); sha = AW.sha256_bajtow(elf_bytes)
    elf = G._elf(elf_bytes, sha)
    art = d.get('artefakty') or {}
    k.w(sha == kg.get('elf_sha256') == uklad.get('elf_sha256') == u_dma.get('elf_sha256') == art.get('elf_sha256'), 'Tożsamość ELF')
    k.w(UK.kanoniczny(uklad) == uklad.get('uklad_sha256') == kg.get('uklad_sha256') == art.get('uklad_sha256') and
        uklad['gpu']['kod'] == F.SCENARIUSZ and uklad['gpu'].get('scenariusz') == 'GPU-G4' and not uklad.get('braki'), 'Tożsamość układu')
    k.w(AW.sha256_json(u_dma) == art.get('dma_sha256') == kg.get('dma_sha256') and u_dma.get('offset_odpowiedzi') == DMA.OFFSET_ODPOWIEDZI and
        u_dma.get('format') == 'g4-dma-1' and all(u_dma['pola'].get(n) == v for n, v in DMA.ROZMIARY.items()), 'Tożsamość dodatkowego układu DMA')
    k.w(art.get('kontrakt_sha256') == AW.sha256_json(kg), 'Dossier przypięte do kontraktu')
    k.w(kg.get('modul_qemu_sha256') == DMA.SHA_MODULU, 'Przypięta tożsamość modułu analizy odmowy')
    obs = d.get('obserwacje') or []
    zd = []
    nazwy = [o['punkt'] for o in obs]
    if nazwy != list(F.PUNKTY):
        k.w(False if len(set(nazwy)) != len(nazwy) or any(x not in F.PUNKTY for x in nazwy) or
            nazwy != [x for x in F.PUNKTY if x in nazwy] else None, 'Trzy punkty G4 w ustalonej kolejności')
    dma = []
    for i, o in enumerate(obs):
        if i >= len(F.PUNKTY) or o.get('punkt') != F.PUNKTY[i]:
            k.w(False, 'Obcy punkt lub nieprawidłowa kolejność obserwacji'); continue
        k.w(o.get('sesja') == F.SESJA and o.get('numer') == i, 'Tożsamość obserwacji')
        k.w(o.get('status') == 'PRZECHWYCONY' or None, 'Komplet obserwacji')
        F.ocen_kontekst(k, dw, o, i, elf, elf_sciezka)
        s, st = o.get('rejestry_po_dma'), o.get('status_po_dma')
        k.w(s == o.get('rejestry_surowe') and st.get('running') is False and st.get('status') == 'paused' if
            s is not None and isinstance(st, dict) else None, 'Stabilizacja również po odczycie dodatkowego DMA')
        z = F.dekoduj(k, dw, o, uklad); zd.append(z)
        dma.append(DMA.ocen_punkt(k, dw, o, u_dma, z, i == 1) if z['rek'] is not None and z['drv'] is not None else None)
    if nazwy == list(F.PUNKTY):
        F.ocen_punkty(k, zd)
        if zd[0]['rek'] is not None and zd[0]['drv'] is not None:
            ocen_publikacje(k, zd[0])
        if all(o['rek'] is not None for o in zd):
            k.w(all(o['rek']['p'][F.UZBROJENIE] == 0 for o in zd) and
                all(v == 0 for v in zd[0]['rek']['p'][F.UZBROJENIE:F.WYNIK_SETUP+1]),
                'Jednorazowe uzbrojenie tylko pomiędzy oknami, brak ponownego uzbrojenia')
        if all(x is not None for x in dma):
            for i, przyrost in enumerate((3, 2)):
                a, b = dma[i], dma[i+1]
                k.w(b[0]-a[0] == przyrost and (b[1]-a[1]) & 0xffff == przyrost and (b[2]-a[2]) & 0xffff == przyrost and
                    a[3:] == b[3:], 'Liczba rzeczywistych zakończeń i tożsamość controlq pomiędzy oknami')
        else:
            k.w(None, 'Komplet odczytów controlq')
    if zd:
        F.ocen_wczesne(k, dw, d, zd)
    else:
        ocen_wczesne_bez_punktow(k, dw, d)
    koniec = d.get('koniec') or {}
    wq = koniec.get('wczesne_qmp') or {}
    for n in ('query-pci', 'x-query-virtio', 'x-query-virtio-status'):
        k.w(True if n in wq else None, f'Surowa wczesna odpowiedź {n}')
    if 'x-query-virtio-status' in wq:
        raw = dw.plik(wq['x-query-virtio-status'], 'wczesny status')
        if raw is not None:
            import json
            st = json.loads(raw)
            k.w(st.get('argumenty', {}).get('path') == '/machine/peripheral/gpu0/virtio-backend', 'Wczesny status właściwego backendu')
    powod = koniec.get('powod')
    k.w(True if powod == 'ZAKONCZONO-PO-OBSERWACJACH' else False if powod == 'POZA-KOLEJNOSCIA' else None, 'Zakończenie po komplecie obserwacji')
    if dw.com1 is None:
        k.w(None, 'Brak COM1')
    else:
        ls = AW.linie(dw.com1)
        wz = [r'^\[6S5A-G\] SONDA virtio_gpu=1$', r'^\[6S5A-G\] SCENARIUSZ START GPU-G4$']
        for p in F.PUNKTY:
            wz.extend([rf'^\[6S5A-G\] PUNKT {p} STAN scenariusz=2 ', rf'^\[6S5A-G\] PUNKT {p} OKNO '])
        wz.append(r'^\[6S5A-G\] SCENARIUSZ ZAKONCZONY$')
        AW.sekwencja(k.oc, ls, wz, 'COM1 G4')
        okna = [m.group(1) for l in ls if (m := re.match(r'^\[6S5A-G\] PUNKT (\S+) OKNO ', l))]
        k.w(okna == list(F.PUNKTY) if len(okna) >= len(F.PUNKTY) else None, 'Bez nadmiarowych okien G4')
        k.w(not any('[6S5A-G] SCENARIUSZ BLAD' in l or '[KERNEL-PANIC]' in l for l in ls), 'COM1: bez nieoczekiwanej awarii')


def ocen_publikacje(k, o):
    z = o['rek']['zdarzenia']; d = o['drv']; a = d['resource_id']; c = d['cursor_resource_id']
    k.w(o['rek']['p'][G.G['W_WZORZEC_G0']] == 1, 'Początkowa pełna klatka wykonana')
    def zwykle(n, rid):
        zd = F.jeden(k, z, f'Początkowe {n} zasobu {rid}', rodzaj=G.ZD['KOMENDA'], polecenie=G.C[n], a=rid)
        F.odpowiedz(k, zd, G.RESP_OK_NODATA, f'Początkowe {n} zasobu {rid}')
        return zd
    create = zwykle('CREATE_2D', a)
    attach = F.jeden(k, z, 'Początkowy ATTACH A', rodzaj=G.ZD['BACKING'], polecenie=G.C['ATTACH'], a=a)
    seq = [create, attach, *(zwykle(x, a) for x in ('TRANSFER', 'SET_SCANOUT', 'FLUSH'))]
    if all(seq):
        nr = [x['seq'] for x in seq]
        k.w(nr == sorted(nr), 'A opublikowany po utworzeniu, przyłączeniu i transferze przed FLUSH')
    create_c = zwykle('CREATE_2D', c)
    attach_c = F.jeden(k, z, 'Początkowy ATTACH kursora', rodzaj=G.ZD['BACKING'], polecenie=G.C['ATTACH'], a=c)
    if create_c and attach_c:
        k.w(create_c['seq'] < attach_c['seq'], 'Kursor utworzony przed przyłączeniem')


def ocen_wczesne_bez_punktow(k, dw, d):
    """Jawna sprzeczność wczesnych danych jest rozpoznawana również bez kompletu okien."""
    w = (d.get('koniec') or {}).get('wczesne_qmp')
    odp = G._wczesny_plik(k, dw, w, 'query-pci')
    if odp is not None:
        pci = G.urzadzenia_pci(odp)
        if pci is None:
            k.w(False, 'Niepoprawny wczesny schemat PCI')
        else:
            G.tozsamosc_vga(k, 'Wczesne PCI', pci, None, 'query-pci')
    odp = G._wczesny_plik(k, dw, w, 'x-query-virtio')
    if odp is not None:
        lst = odp.get('return')
        if not isinstance(lst, list) or not all(isinstance(x, dict) and isinstance(x.get('name'), str) and
                                                isinstance(x.get('path'), str) for x in lst):
            k.w(False, 'Niepoprawny wczesny schemat VirtIO')
        else:
            sc = [x['path'] for x in lst if x['name'] == 'virtio-gpu']
            k.w(sc == ['/machine/peripheral/gpu0/virtio-backend'] if sc else None, 'Wczesna tożsamość backendu GPU')
    odp = G._wczesny_plik(k, dw, w, 'x-query-virtio-status')
    if odp is not None:
        st = odp.get('return')
        k.w(isinstance(st, dict) and st.get('name') == 'virtio-gpu' and st.get('device-id') == G.VIRTIO_ID_GPU and
            st.get('broken') is False, 'Wczesny status właściwego urządzenia')
