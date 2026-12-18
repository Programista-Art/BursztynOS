#!/usr/bin/env python3
"""Faza 6-S.5a-GPU-NATIVE-ADAPTER: fikstura integracji SYNTETYCZNEJ (bez QEMU) sesji kvm-gpu-<n>.

Bez drugiego frameworku - ponowne uzycie:
  fikstura_kvm3.Natywna / QmpNatywny - swiat stron zakodowany do surowej pamieci fizycznej, atrapa QMP (stop / cont /
                                       query-status / info registers / xp / pmemsave);
  elf_v6_obs_r.zbuduj              - syntetyczny ELF (okno audytu 0x12d400..0x12d440, CFI, stos wokol RSP 0xD80000);
  test_6s5a_gpu_native_prep.Model  - przebieg GPU1 zgodny z produkcyjnym sterownikiem (rekord, sterownik, mapy PMM).
Bajty rekordu / sterownika / urzadzen / map PMM kazdego punktu sa zapisywane w pamieci swiata pod PA tlumaczonym z
tablic swiata (VA symboli GPU jak w tescie PREP); adapter odczytuje je RZECZYWISTA sciezka (ZrodloQMP -> pmemsave).
Surowe odpowiedzi QMP query-pci / x-query-virtio / x-query-virtio-status maja schemat QEMU 10.2 (qemu-qmp-ref).

6-S.5a-GPU-NATIVE-FINAL: (1) SCIEZKA B - bajty stosu punktu (adres powrotu do czas_monotoniczny_ns, adres powrotu do
okna, zachowane rejestry) zapisywane w pamieci swiata pod PA tlumaczonym z tablic swiata dla RSP atrapy; RIP w
hpet_odczytaj_tick, R12 = czas_monotoniczny_ns (ten sam syntetyczny ELF co V6-OBS-R). Adapter przechwytuje stos
rzeczywistym zrzut_stosu, polityka ocenia kontekst kontekst_v6_6s5a (CFI, K1-K5) - wynik nie jest wstawiany.
(2) M11 - drugie 'info registers' TEJ SAMEJ obserwacji zwraca poprawnie sformatowane rejestry ze zmieniona wartoscia
(drugie_rejestry: {punkt: funkcja(tekst) -> tekst}); dziennik atrapy zapisuje kazde polecenie adaptera.
"""
import copy
import hashlib
import importlib
import json
import pathlib
import sys

KORZEN = pathlib.Path(__file__).resolve().parents[1]
for p in (KORZEN / 'narzedzia/brb', KORZEN / 'testy'):
    if str(p) not in sys.path:
        sys.path.insert(0, str(p))
import audyt_tablic as A  # noqa: E402
import awaryjne_6s5a as AW  # noqa: E402
import gpu_natywne_6s5a as GN  # noqa: E402

SCIEZKA_VIRTIO = '/machine/peripheral-anon/device[0]/virtio-backend'
SESJA = 'kvm-gpu-1'
ADR_REKORD, ADR_ODMOWY, ADR_ZATRZ = 0x1400000, 0x1404000, 0x1404008
STATUSY_OK = ['VIRTIO_CONFIG_S_ACKNOWLEDGE: Valid virtio device found',
              'VIRTIO_CONFIG_S_DRIVER: Guest OS compatible with device',
              'VIRTIO_CONFIG_S_FEATURES_OK: Feature negotiation complete',
              'VIRTIO_CONFIG_S_DRIVER_OK: Driver setup and ready']
CECHY = ['VIRTIO_GPU_F_EDID: EDID support available', 'VIRTIO_F_VERSION_1: Device compliant for v1 spec (legacy)',
         'VIRTIO_RING_F_INDIRECT_DESC: Indirect descriptors supported']


def tp():
    """Modul testu PREP (Model, bajty_*, com1, POLA) - import leniwy (brak cyklu z testem PREP)."""
    return importlib.import_module('test_6s5a_gpu_native_prep')


# ------------------------------------------------------------------------------------------------ surowe QMP
def urzadzenie_pci(slot, vendor, device, klasa, opis, qdev=''):
    return {'bus': 0, 'slot': slot, 'function': 0, 'class_info': {'class': klasa, 'desc': opis},
            'id': {'vendor': vendor, 'device': device, 'subsystem-vendor': 0x1af4 if vendor == 0x1af4 else 0x1234,
                   'subsystem': 0x1100}, 'irq_pin': 1, 'qdev_id': qdev, 'regions': []}


def profil_qmp(profil=GN.PROFIL_V3):
    """(klasa PCI, qdev_id, sciezka virtio) urzadzenia wyswietlania profilu (v3: virtio-gpu-pci anonimowe; v4: virtio-vga
    id=gpu0 - QEMU: qdev_id 'gpu0', /machine/peripheral/gpu0/virtio-backend)."""
    pr = GN.PROFILE_GRAFIKI[profil]
    return pr['klasa'], pr['qdev'] or '', pr['sciezka_virtio'] or SCIEZKA_VIRTIO


def odp_pci(gpu_id=GN.DEVICE_GPU, gpu_klasa=GN.KLASA_GPU, dodatkowe=(), bez_gpu=False, gpu_qdev=''):
    dev = [urzadzenie_pci(0, 0x8086, 0x1237, 0x0600, 'Host bridge'), urzadzenie_pci(1, 0x8086, 0x7000, 0x0601, 'ISA bridge'),
           urzadzenie_pci(2, 0x8086, 0x100e, 0x0200, 'Ethernet controller')]
    if not bez_gpu:
        dev.append(urzadzenie_pci(3, GN.VENDOR_VIRTIO, gpu_id, gpu_klasa, 'Display controller', gpu_qdev))
    dev.append(urzadzenie_pci(4, 0x8086, 0x2668, 0x0403, 'Audio controller'))
    dev += list(dodatkowe)
    return {'return': [{'bus': 0, 'devices': dev}]}


def odp_virtio(sciezka=SCIEZKA_VIRTIO):
    return {'return': [{'path': sciezka, 'name': 'virtio-gpu'}]}


def odp_status(i, statusy=None, cechy=None):
    st = (STATUSY_OK if i != 5 else []) if statusy is None else statusy
    return {'return': {'name': 'virtio-gpu', 'device-id': GN.VIRTIO_ID_GPU, 'vhost-dev': None, 'backend-features': {},
                       'broken': False, 'disabled': False, 'disable-legacy-check': False, 'started': i != 5,
                       'use-started': True, 'start-on-kick': False, 'use-guest-notifier-mask': True, 'vm-running': False,
                       'host-features': {'transports': [], 'dev-features': list(CECHY if cechy is None else cechy)},
                       'status': {'statuses': list(st)}, 'num-vqs': 2, 'queue-sel': 1, 'isr': 0,
                       'bus-name': 'virtio-pci-bus', 'device-endian': 'little'}}


def surowe_qmp(i):
    """Odpowiedzi QMP obserwacji i (jak zapisuje adapter): {'polecenie', 'argumenty', 'odpowiedz'}."""
    return {'query-pci': {'polecenie': 'query-pci', 'argumenty': {}, 'odpowiedz': odp_pci()},
            'x-query-virtio': {'polecenie': 'x-query-virtio', 'argumenty': {}, 'odpowiedz': odp_virtio()},
            'x-query-virtio-status': {'polecenie': 'x-query-virtio-status', 'argumenty': {'path': SCIEZKA_VIRTIO},
                                      'odpowiedz': odp_status(i)}}


def bajty_json(x):
    return json.dumps(x, sort_keys=True, ensure_ascii=True).encode()


# ------------------------------------------------------------------------------------------------ swiat GPU
class Swiat:
    """Wspolny swiat stron + uklad (kvm3 z sekcja gpu) + syntetyczny ELF; 7 punktow z jednego przebiegu Model."""
    _cache = {}

    def __init__(self, kat_elf, liscie=2000):
        import fikstura_kvm3 as F
        import elf_v6_obs_r as ELX
        self.F = F
        k = ('swiat', liscie)
        if k not in Swiat._cache:
            Swiat._cache[k] = F.G.zbuduj(2, liscie, 'legalny')
        self.swiat = Swiat._cache[k]
        self.elf, self.sym = ELX.zbuduj(kat_elf)
        self.elf_sha = hashlib.sha256(self.elf.read_bytes()).hexdigest()
        n0 = F.Natywna(swiat=self.swiat)
        P = tp()
        cz = A.CzytnikSlownikowy(self.swiat[0].t)
        self.baza = n0.wej['baza']
        u = copy.deepcopy(n0.u)
        sym = {'g_diag6s5ag_dowod': ADR_REKORD, 'g_gpu_drivers': P.GPU_VA, 'g_virtio_devices': P.VD_BAZA,
               'mapa_bitowa': u['symbole']['mapa_bitowa'], 'mapa_dostepnosci': u['symbole']['mapa_dostepnosci'],
               'g_odmowy_sanityzacji': ADR_ODMOWY, 'g_zatrzymane_ramki': ADR_ZATRZ}
        self.pa = {}
        for n, va in sym.items():
            pa = A.tlumacz(cz, self.baza, va)
            self.pa[n] = pa if isinstance(pa, int) else pa[0]
        u['gpu'] = {'kod': GN.KOD_GPU1, 'pola': P.POLA, 'rozmiary': dict(P.ROZM),
                    'funkcje': {'diag6s5a_okno_audytu': ['0x12d400', '0x12d440']},
                    'symbole': {n: hex(v) for n, v in sym.items()}}
        u['elf_sha256'] = self.elf_sha
        u['uklad_sha256'] = None
        u['uklad_sha256'] = AW.sha256_json(u)
        self.u = u
        self.wolne0 = bytes(n0.wej['pmm']['wolne'])
        self.dost0 = bytes(n0.wej['pmm']['dostepne'])

    def model(self, mut=None):
        """Model GPU1 na mapach PMM swiata: alokacje z ciaglego obszaru ramek wolnych i zarzadzanych."""
        P = tp()
        m = P.Model()
        m.dost, m.mapa = bytearray(self.dost0), bytearray(self.wolne0)
        f, run = 0x10000, 0
        while run < 0x1000:
            run = run + 1 if A.bit_mapy(m.mapa, f) and A.bit_mapy(m.dost, f) else 0
            f += 1
        m.nast = (f - 0x1000) << 12
        m.przebieg(mut)
        return m

    def pa_va(self, va):
        pa = A.tlumacz(A.CzytnikSlownikowy(self.swiat[0].t), self.baza, va)
        return pa if isinstance(pa, int) else pa[0]

    def natywna(self, mg, stos=None):
        """Swiat punktu: bajty GPU i obie mapy PMM z migawki modelu pod PA symboli; stos (sciezka B): bajty od RSP
        atrapy QMP pod PA tlumaczonym z tablic swiata."""
        P = tp()
        n = self.F.Natywna(swiat=self.swiat)
        if stos is not None:
            n.blok(self.pa_va(RSP), stos)
        n.wej = dict(n.wej, pmm=dict(n.wej['pmm'], wolne=mg['mapa'], dostepne=mg['dost']))
        n.u = self.u
        pam = {'g_diag6s5ag_dowod': P.bajty_rekordu(mg), 'g_gpu_drivers': P.bajty_sterownika(mg['d'], mg['rek']),
               'g_virtio_devices': P.bajty_urzadzen(), 'mapa_bitowa': mg['mapa'], 'mapa_dostepnosci': mg['dost'],
               'g_odmowy_sanityzacji': mg['odmowy'].to_bytes(8, 'little'), 'g_zatrzymane_ramki': (3).to_bytes(8, 'little')}
        for nz, b in pam.items():
            n.blok(self.pa[nz], b)
        return n


class QmpSesji:
    """Atrapa QMP calej sesji: punkt i obslugiwany przez QmpNatywny swiata i; 'cont' konczy okno i publikuje
    kolejne linie COM1 (jak gosc). Surowe odpowiedzi urzadzenia z odp_* (mod(i, nazwa, arg, odp) -> odp).
    drugie_rejestry {i: f}: DRUGI i kazdy kolejny odczyt 'info registers' w obserwacji i zwraca f(tekst) (M11)."""
    def __init__(self, swiaty, log, kw=None, mod=None, pomin=(), drugie_rejestry=None, profil=GN.PROFIL_V3):
        self.klasa, self.qdev, self.sciezka = profil_qmp(profil)
        self.q = [n.qmp(**((kw or {}).get(i, {}))) for i, n in enumerate(swiaty)]
        self.log, self.i, self.mod, self.dziennik, self.pomin = log, 0, mod, [], set(pomin)
        self.drugie, self.odczyty_rej = dict(drugie_rejestry or {}), {}
        self.log.append(linie_punktu(0))

    def polecenie(self, nazwa, **arg):
        self.dziennik.append((self.i, nazwa, arg))
        i = min(self.i, len(self.q) - 1)
        if nazwa == 'human-monitor-command' and arg.get('command-line') == 'info registers':
            n = self.odczyty_rej[i] = self.odczyty_rej.get(i, 0) + 1
            odp = self.q[i].polecenie(nazwa, **arg)
            if n >= 2 and i in self.drugie:
                odp = dict(odp, **{'return': self.drugie[i](odp['return'])})
            return self.mod(i, nazwa, arg, odp) if self.mod else odp
        if nazwa == 'query-pci':
            odp = odp_pci(gpu_klasa=self.klasa, gpu_qdev=self.qdev)
        elif nazwa == 'x-query-virtio':
            odp = odp_virtio(self.sciezka)
        elif nazwa == 'x-query-virtio-status':
            odp = odp_status(i) if arg.get('path') == self.sciezka else {'error': {'class': 'GenericError',
                                                                                     'desc': 'Path does not exist'}}
        elif nazwa == 'cont':
            odp = self.q[i].polecenie('cont')
            p = GN.PUNKTY[i]
            self.log.append(f'[6S5A-G] PUNKT {p} KONIEC-OKNA pauza_ms=7000\n')
            self.i += 1
            while self.i in self.pomin:          # gosc pominal okno (bez linii OKNO tego punktu)
                self.i += 1
            self.log.append(linie_punktu(self.i) if self.i < len(GN.PUNKTY) else '[6S5A-G] SCENARIUSZ ZAKONCZONY\n')
        else:
            odp = self.q[i].polecenie(nazwa, **arg)
        return self.mod(i, nazwa, arg, odp) if self.mod else odp


def linie_punktu(i):
    p = GN.PUNKTY[i]
    return (f'[6S5A-G] PUNKT {p} STAN scenariusz=1 etap={i + 1} zdarzen=1 cr3=0x0000000000100000\n'
            f'[6S5A-G] PUNKT {p} OKNO ms=4000\n')


POCZATEK = ('[VIRTIO-GPU] Karta graficzna gotowa do pracy w trybie 2D.\n[6S5A-G] SONDA virtio_gpu=1\n'
            '[6S5A-G] SCENARIUSZ START GPU1\n')


def kontrakt(sw, status='PROJEKT', profil=GN.PROFIL_V3, wersja=None, **zm):
    k = GN.kontrakt_projekt({'commit': 'c' * 40}, '1' * 64, sw.u, profil, wersja)
    k.update(status=status, sesja=SESJA)
    k.update(zm)
    return k


def sesja(baza, sw, mut=None, kw=None, mod=None, modyfikuj_model=None, kg=None, tryb='syntetyczny', pomin=(),
          stosy=None, drugie_rejestry=None, poczatek=None, wczesne=None):
    """Rzeczywisty adapter (sesja_gpu_6s5a.petla_obserwacji + zapisz_dossier) na swiatach punktow. -> (kat, kg).
    stosy {i: bajty}: stos punktu w pamieci swiata (sciezka B); drugie_rejestry: QmpSesji (M11)."""
    import sesja_gpu_6s5a as SG
    m = sw.model(mut)
    if modyfikuj_model:
        modyfikuj_model(m)
    swiaty = [sw.natywna(mg, (stosy or {}).get(i)) for i, mg in enumerate(m.migawki)]
    kg = kg or kontrakt(sw)
    kat = SG.katalog_sesji(baza, kg['sesja'])
    kat.mkdir(parents=True)
    pr = GN.profil_kontraktu(kg) or GN.PROFIL_V3
    log = [POCZATEK if poczatek is None else poczatek]
    q = QmpSesji(swiaty, log, kw, mod, pomin, drugie_rejestry, pr)
    czytaj = lambda: ''.join(log)  # noqa: E731
    zegar = iter(range(10 ** 6)).__next__
    obs, koniec = SG.petla_obserwacji(q, kat, list(kg['punkty']), sw.u, czytaj, kg['sesja'], tryb, lambda: True, 10 ** 6,
                                      zegar=lambda: float(zegar()), spij=lambda s: None,
                                      wczesne=(pr == GN.PROFIL_V4) if wczesne is None else wczesne,
                                      wersja=SG.wersja_adaptera(kg))
    (kat / 'com1.log').write_bytes(czytaj().encode())
    art = {'elf_sha256': sw.elf_sha, 'uklad_sha256': sw.u['uklad_sha256'], 'adapter_sha256': '5' * 64}
    SG.zapisz_dossier(kat, kg, obs, koniec, tryb, None, art)
    return kat, kg, q


RSP = 0xD80000      # RSP atrapy QmpNatywny (fikstura_kvm3) - stos jadra syntetycznego ELF (stack_bottom..stack_top)


def stos(slowa, n=512):
    return (b''.join(x.to_bytes(8, 'little') for x in slowa) + bytes(n))[:n]


def sciezka_b(sw, ra=None, slowa=None):
    """SCIEZKA B dla 7 punktow (jak V6-OBS-R ZB): RIP = hpet_ret (hpet_odczytaj_tick), R12 = czas_monotoniczny_ns;
    stos: [ns_ra, ra okna, rbx, rbp, r12]; ra okna naprzemiennie okno_ra1 / okno_ra2 (oba wywolania zegara w oknie).
    ra {i: adres} / slowa {i: lista}: podmiana dla punktu (przypadki negatywne). -> (kw, stosy)."""
    s, ns = sw.sym, sw.sym['czas_monotoniczny_ns']
    kw, st = {}, {}
    for i in range(len(GN.PUNKTY)):
        r_ok = (ra or {}).get(i, s['okno_ra2'] if i % 2 == 0 else s['okno_ra1'])
        kw[i] = {'rip': s['hpet_ret'], 'ogolne': {'R12': ns}}
        st[i] = stos((slowa or {}).get(i, [s['ns_ra'], r_ok, 0x1111, 0x2222, ns]))
    return kw, st


def decyzja(kat, kg, sw, tryb='syntetyczny', wykonanie=None):
    return GN.decyduj(kat, kg, sw.u, sw.elf_sha, sw.elf.read_bytes(), sw.elf, tryb, wykonanie)


def przepisz(kat, f):
    """Modyfikacja dossier po fakcie (falszerstwo / brak): f(d) na dowody.json."""
    p = pathlib.Path(kat) / 'dowody.json'
    d = json.loads(p.read_text())
    f(d)
    p.write_text(json.dumps(d))
