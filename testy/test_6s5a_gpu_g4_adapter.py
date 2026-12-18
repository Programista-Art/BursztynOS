#!/usr/bin/env python3
"""Integracja pełnej procedury G4 z kontrolowaną atrapą QMP i uruchamiacza."""
import copy
import json
import pathlib
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / 'narzedzia/brb'))
import akceptacja_gpu_g4_6s5a as AK
import awaryjne_6s5a as AW
import fikstura_gpu_6s5a as Q
import gpu_g4_6s5a as F
import gpu_g4_dma_6s5a as DMA
import gpu_natywne_6s5a as G
import procedura_gpu_g4_6s5a as PR
import sesja_gpu_g4_6s5a as S
import test_6s5a_gpu_g4_prep as P4
import test_6s5a_gpu_native_prep as P
import uklad_jadra_kvm3 as UK

QVA, DESC, AVAIL, USED, CMD = 0x1405000, 0x1406000, 0x1407000, 0x1408000, 0x1410000


def linie(i):
    p = F.PUNKTY[i]
    return f'[6S5A-G] PUNKT {p} STAN scenariusz=2 etap={i+1} zdarzen=1 cr3=0x100000\n[6S5A-G] PUNKT {p} OKNO ms=4000\n'


class QmpG4(Q.QmpSesji):
    def polecenie(self, nazwa, **arg):
        if nazwa != 'cont':
            return super().polecenie(nazwa, **arg)
        odp = self.q[self.i].polecenie('cont')
        self.log.append(f'[6S5A-G] PUNKT {F.PUNKTY[self.i]} KONIEC-OKNA pauza_ms=7000\n')
        self.i += 1
        while self.i in self.pomin:
            self.i += 1
        self.log.append(linie(self.i) if self.i < len(F.PUNKTY) else '[6S5A-G] SCENARIUSZ ZAKONCZONY\n')
        return odp


def uklad_fikstury(sw):
    w = dict(DMA.ROZMIARY)
    for t, lista in DMA.POLA.items():
        off = P.POLA['gpu_rozmiar'] if t == 'VirtioGpuDriver' else 0
        for p in lista:
            w[t+'_'+p], w[t+'_'+p+'_n'] = off, 8
            off += 8
        w[t+'_rozmiar'] = off
    u = copy.deepcopy(sw.u)
    u['gpu']['pola']['gpu_rozmiar'] = w['VirtioGpuDriver_rozmiar']
    u['gpu']['rozmiary']['g_gpu_drivers'] = 4 * w['VirtioGpuDriver_rozmiar']
    u['gpu'].update(kod=2, scenariusz='GPU-G4')
    u['uklad_sha256'] = UK.kanoniczny(u)
    ud = dict(format='g4-dma-1', elf_sha256=sw.elf_sha, offset_odpowiedzi=DMA.OFFSET_ODPOWIEDZI, pola=w)
    return u, ud


def koduj(b, w, typ, pola):
    for n, val in pola.items():
        off, size = w[typ+'_'+n], w[typ+'_'+n+'_n']; b[off:off+size] = val.to_bytes(size, 'little')
    return b


def model(mut):
    m = P4.model()
    for r in m.migawki: r['p'][G.G['W_WZORZEC_G0']] = 1
    if mut == 'flush-odrzucony':
        for r in m.migawki:
            e = next(z for z in r['z'] if z['polecenie'] == G.C['FLUSH'] and z['a']==1)
            e.update(b=0,e=2,c=0x1205,i=0x1205<<32)
    def z(i, cmd):
        return next(e for e in m.migawki[i]['z'] if e['polecenie'] == G.C[cmd] and e['a'] == 2 and
                    e['rodzaj'] in (G.ZD['KOMENDA'], G.ZD['BACKING']))
    for i in (1, 2):
        r = m.migawki[i]
        if mut == 'ok':
            z(i, 'SET_SCANOUT').update(b=1,e=1,c=G.RESP_OK_NODATA,i=G.RESP_OK_NODATA << 32)
        if mut in ('brak-odpowiedzi','nierozstrzygniete'):
            z(i, 'SET_SCANOUT').update(f=0,g=0,h=0,i=0,j=0)
            r['p'][G.G['ZAKONCZEN']] -= 1
            if mut=='nierozstrzygniete': z(i, 'SET_SCANOUT').update(e=3,c=0)
        if mut == 'wz':
            r['z'].remove(z(i, 'SET_SCANOUT'))
            for j,e in enumerate(r['z']):e['seq']=j+1
            r['p'][G.G['ZAKONCZEN']] -= 1
            r['p'][F.WSTRZYKNIECIA] = 0
        if mut == 'typ':
            z(i, 'SET_SCANOUT').update(c=0x1234,i=0x1234 << 32)
        if mut == 'dlugosc':
            z(i, 'SET_SCANOUT')['f'] = (24 << 32) | 23
        if mut == 'bez-iniekcji': r['p'][F.WSTRZYKNIECIA] = 0
        if mut == 'dwie-iniekcje': r['p'][F.WSTRZYKNIECIA] = 2
        if mut == 'ponowne-uzbrojenie' and i==1: r['p'][F.UZBROJENIE] = 1
        if mut == 'wczesne-zwolnienie':
            # Zwolnienie tuż po ATTACH, przed odrzuceniem SET_SCANOUT.
            e = dict(m.migawki[2]['z'][-2]); e['seq'] = z(i, 'SET_SCANOUT')['seq']
            for x in r['z']:
                if x['seq'] >= e['seq']: x['seq'] += 1
            r['z'].insert(e['seq']-1,e)
    if mut == 'fence': z(2, 'DETACH')['j'] += 1
    if mut == 'wolne-przy-retencji':
        m.migawki[2]['d']['backing_zatrzymanych'] = 1
        m.migawki[2]['rek'] = [dict(stan=1, resource_id=2, vaddr=m.migawki[2]['p'][F.NOWY_VA], pages=768)]
    if mut == 'retencja-a':
        for i in (1, 2):
            r=m.migawki[i]; pa=r['zk'][1][0]; b=bytearray(r['mapa']); b[(pa>>12)>>3] |= 1 << ((pa>>12)&7); r['mapa']=bytes(b)
    if mut == 'wolny-A-spojne-map':
        r = m.migawki[2]; pa = r['zk'][1][0]; b = bytearray(r['mapa'])
        b[(pa >> 12) >> 3] |= 1 << ((pa >> 12) & 7)
        r['mapa'] = bytes(b)
        r['p'][G.G['WOLNE0']+2] += 1; r['z'][-1]['a'] += 1
    if mut == 'kolejnosc-zwolnienia':
        r = m.migawki[2]; a = next(i for i,e in enumerate(r['z']) if e['rodzaj'] == G.ZD['ZWOLNIENIE']); b = next(i for i,e in enumerate(r['z']) if e['polecenie'] == G.C['DETACH'] and e['a']==2)
        r['z'].insert(b, r['z'].pop(a))
        for i,e in enumerate(r['z']): e['seq']=i+1
    if mut == 'zle-zwolnienie':
        m.migawki[2]['zk'][-1]=(m.migawki[2]['zk'][-1][0]+4096,768)
    return m


def przygotuj(kat, mut=None):
    sw = Q.Swiat(kat / 'elf'); u, ud = uklad_fikstury(sw)
    sw.u = u
    m = model(mut); kw, stosy = Q.sciezka_b(sw); swiaty=[]
    w=ud['pola']
    for i, mg in enumerate(m.migawki):
        n=sw.natywna(mg, stosy[i]); n.blok(sw.pa['g_diag6s5ag_dowod'], P.bajty_rekordu(mg, scen=2))
        ncmd = sum(e['rodzaj'] in (G.ZD['KOMENDA'], G.ZD['BACKING']) for e in mg['z'])
        if mut == 'licznik' and i == 1: ncmd += 1
        raw = bytearray(P.bajty_sterownika(mg['d'], mg['rek'])).ljust(w['VirtioGpuDriver_rozmiar'],b'\0')
        n.blok(sw.pa['g_gpu_drivers'], bytes(koduj(raw,w,'VirtioGpuDriver',dict(cmd_vaddr=CMD,cmd_paddr=sw.pa_va(CMD),cmd_pages=36,
                            controlq=QVA,cmd_count=ncmd,cmd_state=0,pending_head=0xffffffff))) + bytes(3*w['VirtioGpuDriver_rozmiar']))
        n.blok(sw.pa_va(QVA),koduj(bytearray(w['VirtQueue_rozmiar']),w,'VirtQueue',dict(dev=P.DEV,queue_index=0,queue_size=256,
                         outstanding_heads=0, desc=DESC,avail=AVAIL,used=USED,desc_phys=sw.pa_va(DESC),driver_phys=sw.pa_va(AVAIL),
                         device_phys=sw.pa_va(USED),last_used_idx=ncmd,num_free=256,initialized=1)))
        av=bytearray(4+512);us=bytearray(4+2048);struct.pack_into('<H',av,2,ncmd);struct.pack_into('<H',us,2,ncmd)
        dl=23 if mut in ('dlugosc','used-len') and i==1 else 24
        struct.pack_into('<II',us,4+8*((ncmd-1)&255),0,dl)
        n.blok(sw.pa_va(AVAIL),av);n.blok(sw.pa_va(USED),us)
        desc=struct.pack('<QIHHQIHH',sw.pa_va(CMD),48,0 if mut=='bad-desc' and i==1 else 1,1,sw.pa_va(CMD)+DMA.OFFSET_ODPOWIEDZI,24,2,0)
        n.blok(sw.pa_va(DESC),desc)
        req=bytearray(struct.pack('<IIQIIIIIIII',G.C['SET_SCANOUT'],0,0,0,0,0,0,1025,768,0,2))
        if mut=='obcy-zasob':struct.pack_into('<I',req,44,1)
        if mut=='zmienione-flagi':struct.pack_into('<I',req,4,1)
        if mut=='zmieniony-x':struct.pack_into('<I',req,24,1)
        if mut in ('szerokosc','wz'):struct.pack_into('<I',req,32,1024)
        n.blok(sw.pa_va(CMD),req)
        if mut not in ('brak-odpowiedzi','nierozstrzygniete'):
            typ=G.RESP_OK_NODATA if mut=='ok' else 0x1234 if mut=='typ' else 0x1205
            n.blok(sw.pa_va(CMD)+DMA.OFFSET_ODPOWIEDZI,struct.pack('<IIQII',typ,1 if mut=='malformed' else 0,99 if mut=='malformed' else 0,0,1 if mut=='padding-odpowiedzi' else 0))
        swiaty.append(n)
    log=['[6S5A-G] SONDA virtio_gpu=1\n[6S5A-G] SCENARIUSZ START GPU-G4\n']
    wczesny_virtio, wczesny_pci, rej1 = True, True, 0
    def mod(i,nazwa,arg,odp):
        nonlocal wczesny_virtio, wczesny_pci, rej1
        if nazwa == 'query-pci' and wczesny_pci:
            wczesny_pci = False
            if mut == 'wczesne-pci': return Q.odp_pci(gpu_qdev='inne',gpu_klasa=G.KLASA_VGA)
        if i==1 and nazwa=='human-monitor-command' and arg.get('command-line')=='info registers':
            rej1 += 1
            if mut=='kontekst-po-dma' and rej1>=3:return dict(odp, **{'return':odp['return']+'\n'})
        if nazwa == 'x-query-virtio' and wczesny_virtio:
            wczesny_virtio = False
            if mut == 'brak-wczesne': return {'error': {'class':'GenericError','desc':'Brak wczesnego backendu'}}
        if mut in ('brak-odpowiedzi','nierozstrzygniete') and i==1 and nazwa=='pmemsave' and arg.get('val')==sw.pa_va(CMD)+DMA.OFFSET_ODPOWIEDZI:
            return {'error': {'class': 'GenericError', 'desc': 'Brak odpowiedzi w fiksturze'}}
        if mut=='pci' and nazwa=='query-pci':return Q.odp_pci(gpu_qdev='inne',gpu_klasa=G.KLASA_VGA)
        if mut=='virtio' and nazwa=='x-query-virtio':return Q.odp_virtio('/obcy')
        return odp
    q=QmpG4(swiaty,log,kw,mod=mod,profil=G.PROFIL_V4,pomin=(1,) if mut=='brak-punktu' else (),
             drugie_rejestry={1:lambda t:t+'\n'} if mut=='kontekst' else None)
    log[-1]=linie(0)
    kg=dict(format=S.FORMAT,status='PROJEKT',sesja=F.SESJA,scenariusz='GPU-G4',kod_scenariusza=2,punkty=list(F.PUNKTY),
            polityka=AK.POLITYKA,polityka_sha256=AW.sha256_bajtow(pathlib.Path(AK.__file__).read_bytes()),elf_sha256=sw.elf_sha,
            uklad_sha256=u['uklad_sha256'],dma_sha256=AW.sha256_json(ud),modul_qemu_sha256=DMA.SHA_MODULU)
    return q,log,kg,u,ud,sw.elf


def przebieg(kat, mut=None):
    q,log,kg,u,ud,elf=przygotuj(kat,mut)
    def launcher(f):
        k=f(); return k,dict(tryb='syntetyczny',sesja=F.SESJA,kod=7 if mut=='launcher' else 0,
                             podsumowanie=dict(wynik='OK',alarmy_agenta=0))
    zegar=iter(range(10000)).__next__
    dossier,w=PR.wykonaj_syntetycznie(kat/'sesje',kg,u,ud,elf,launcher,qmp=q,czytaj=lambda:''.join(log),
                                    trwa=lambda:True,termin=10000,zegar=lambda:float(zegar()),spij=lambda _:None)
    return dossier,w


class TestIntegracja(unittest.TestCase):
    def sprawdz(self, mut, oczek):
        with tempfile.TemporaryDirectory() as t:
            d,w=przebieg(pathlib.Path(t),mut)
            self.assertEqual(w['decyzja'],oczek,w['odrzucenia']+w['braki'])
            self.assertFalse(w['natywna'])
            self.assertEqual(json.loads((d/'decyzja.json').read_text()),w)
    def test_pozytywny(self):self.sprawdz(None,'AKCEPTACJA-TESTOWA')
    def test_poczatkowy_flush_odrzucony(self):self.sprawdz('flush-odrzucony','ODRZUCONE')
    def test_zamiast_odmowy_ok(self):self.sprawdz('ok','ODRZUCONE')
    def test_brak_odpowiedzi(self):self.sprawdz('brak-odpowiedzi','NIEKOMPLETNE')
    def test_nierozstrzygniete(self):self.sprawdz('nierozstrzygniete','ODRZUCONE')
    def test_wz_nie_jest_g4(self):self.sprawdz('wz','ODRZUCONE')
    def test_nieprawidlowy_typ(self):self.sprawdz('typ','ODRZUCONE')
    def test_znieksztalcona_odpowiedz(self):self.sprawdz('malformed','ODRZUCONE')
    def test_nieprawidlowa_dlugosc(self):self.sprawdz('dlugosc','ODRZUCONE')
    def test_sprzeczny_used_len(self):self.sprawdz('used-len','ODRZUCONE')
    def test_nieprawidlowy_deskryptor(self):self.sprawdz('bad-desc','ODRZUCONE')
    def test_zmienione_dopelnienie_odpowiedzi(self):self.sprawdz('padding-odpowiedzi','ODRZUCONE')
    def test_obcy_zasob(self):self.sprawdz('obcy-zasob','ODRZUCONE')
    def test_zmienione_flagi(self):self.sprawdz('zmienione-flagi','ODRZUCONE')
    def test_zmieniony_x(self):self.sprawdz('zmieniony-x','ODRZUCONE')
    def test_brak_wstrzykniecia(self):self.sprawdz('bez-iniekcji','ODRZUCONE')
    def test_dwa_wstrzykniecia(self):self.sprawdz('dwie-iniekcje','ODRZUCONE')
    def test_ponowne_uzbrojenie(self):self.sprawdz('ponowne-uzbrojenie','ODRZUCONE')
    def test_niewlasciwa_szerokosc(self):self.sprawdz('szerokosc','ODRZUCONE')
    def test_przedwczesne_zwolnienie(self):self.sprawdz('wczesne-zwolnienie','ODRZUCONE')
    def test_nieprawidlowy_fence(self):self.sprawdz('fence','ODRZUCONE')
    def test_retencja_jako_wolna(self):self.sprawdz('wolne-przy-retencji','ODRZUCONE')
    def test_wolny_A(self):self.sprawdz('retencja-a','ODRZUCONE')
    def test_wolny_A_spojne_liczniki(self):self.sprawdz('wolny-A-spojne-map','ODRZUCONE')
    def test_kolejnosc_zwolnienia(self):self.sprawdz('kolejnosc-zwolnienia','ODRZUCONE')
    def test_obca_ramka_zwolnienia(self):self.sprawdz('zle-zwolnienie','ODRZUCONE')
    def test_brak_okna(self):self.sprawdz('brak-punktu','NIEKOMPLETNE')
    def test_sprzeczny_kontekst(self):self.sprawdz('kontekst','ODRZUCONE')
    def test_sprzeczny_kontekst_po_dma(self):self.sprawdz('kontekst-po-dma','ODRZUCONE')
    def test_obce_pci(self):self.sprawdz('pci','ODRZUCONE')
    def test_obce_wczesne_pci(self):self.sprawdz('wczesne-pci','ODRZUCONE')
    def test_obce_virtio(self):self.sprawdz('virtio','ODRZUCONE')
    def test_brak_wczesnego_virtio(self):self.sprawdz('brak-wczesne','NIEKOMPLETNE')
    def test_niezgodny_licznik(self):self.sprawdz('licznik','ODRZUCONE')
    def test_awaria_launchera(self):self.sprawdz('launcher','ODRZUCONE')
    def test_bramka_natywna(self):
        self.assertEqual(AK.ocen_dossier(None,{},None,None,None,tryb='natywny')['decyzja'],'ZABLOKOWANE')
        self.assertEqual(PR.main(['uruchom']),3)
        self.assertEqual(PR.main(['akceptuj']),3)
        with self.assertRaises(ValueError):
            S.przebieg(None, {}, None, None, None, None, None, None,tryb='natywny')


if __name__=='__main__':unittest.main()
