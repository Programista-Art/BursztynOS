#!/usr/bin/env python3
"""Faza 6-S.5a-GPU-NATIVE-PREP: PROJEKT polityki akceptacji natywnej walidacji VirtIO-GPU (GPU-SAFE, G0-G5) dla sesji
pozytywnej kvm-gpu-1 (artefakt diagnostyczny GPU1, nakladka narzedzia/fixtures/diag6s5a_g).

STATUS: PROJEKT. Kontrakt z polem 'status' != 'ZATWIERDZONY' albo bez narzedzia_commit (narzedzia niezatwierdzone)
daje decyzje ZABLOKOWANE (3) BEZ oceny dowodow. Ten modul nie uruchamia QEMU i nie jest adapterem sesji.

Polityka pozytywna V6 (akceptacja_kvm3v6) i awaryjna (awaryjne_6s5a, POLITYKA_AWARYJNA_6S5A_v2) pozostaja NIETKNIETE.
Reuzyte z awaryjne_6s5a (bez zmian): Ocena, sekwencja/linie, semantyka bitmapy PMM W-2 (stan_ramki, mapy_spojne,
wolne_w_mapie), kontekst obserwacji W-3 (w_oknie: RIP w oknie albo zweryfikowana sciezka powrotu CFI + stos tej samej
obserwacji), Elf, sha256_*. Uklad: uklad_jadra_kvm3 (nm + DWARF/gdb) + sekcja 'gpu'.

ZASADY (L: brak paniki nie jest sukcesem):
  - kazdy warunek wymaga DODATNIEGO dowodu; brak danych / pliku / pola / znacznika = NIEKOMPLETNE, nigdy akceptacja;
  - twierdzenie jadra (rekord g_diag6s5ag_dowod) jest porownywane ze stanem niezaleznym: g_gpu_drivers (DWARF),
    g_virtio_devices, bitmapy PMM, g_odmowy_sanityzacji, QEMU query-pci / x-query-virtio; rozbieznosc = ODRZUCONE;
  - wynik polecenia z fence jest WYLICZANY PONOWNIE z surowej odpowiedzi (flagi, fence_id, typ) - pole wyniku jadra
    nie jest dowodem; niezgodnosc = ODRZUCONE (dowod sprzeczny);
  - zwolnienie bez wczesniejszego potwierdzenia (DETACH z fence dla tego zasobu po jego ATTACH albo potwierdzony reset)
    = ODRZUCONE (przedwczesne zwolnienie); ponowne uzycie resource_id z nierozwiazanym backingiem = ODRZUCONE;
  - polecenie z fence ODRZUCONE przez urzadzenie albo NIEROZSTRZYGNIETE, reset niepotwierdzony = porazka nieoczekiwana
    w sesji pozytywnej = ODRZUCONE (konwencja FAIL-PREP), z osobnym powodem; poprawnosc retencji raportowana osobno;
  - slad tylko dopisywany: slad punktu k jest prefiksem sladu punktu k+1, inaczej ODRZUCONE;
  - dowody innej sesji / scenariusza / artefaktu = ODRZUCONE.
Decyzje: AKCEPTACJA-NATYWNA (0), ODRZUCONE (1), NIEKOMPLETNE (2), ZABLOKOWANE (3), AKCEPTACJA-TESTOWA (10, tylko tryb
syntetyczny), PREDYKAT-SPELNIONY (11, tylko decyduj_predykat - test predykatu GPU bez kontekstu i wykonania).

6-S.5a-GPU-NATIVE-ADAPTER (POLITYKA_GPU_NATYWNA_6S5A_v2, dowody wersja 2 z adaptera sesja_gpu_6s5a.py):
  - SUROWA klasyfikacja odpowiedzi BACKING: typ OK_NODATA = potwierdzenie, 0x12xx = blad urzadzenia, inny = brak
    dowodu; klasyfikacja jadra (przed) != surowy typ = SPRZECZNA (ODRZUCONE); zgodny fence_id NIE zamienia bledu w
    sukces; NIEROZSTRZYGNIETA nie uzasadnia zwolnienia; used_len nie jest w rekordzie (ograniczenie: dlugosc wynika
    wylacznie z klasyfikacji produkcyjnej finish_completion, ktora przy zlej dlugosci nie daje POTWIERDZONA);
  - PMM: zarzadzane = popcount(mapa_dostepnosci), wolne = popcount(mapa_bitowa AND mapa_dostepnosci), zajete =
    zarzadzane - wolne; wolne ⊆ zarzadzane wymagane; licznik jadra == popcount(mapa_bitowa) (definicja pmm.cpp);
  - urzadzenie: SUROWE odpowiedzi QMP kazdej obserwacji (query-pci, x-query-virtio, x-query-virtio-status) - dokladnie
    jedno 1af4:1050 klasy 0x0380 pod BDF sterownika, zaden inny kontroler klasy 0x03xx, virtio-gpu (device-id 16) bez
    VIRGL / RESOURCE_BLOB, status DRIVER_OK (G0..WZ, G5R) albo pusty (G5), nigdy FAILED / NEEDS_RESET;
  - kontekst KAZDEJ obserwacji: kontekst_v6_6s5a.ocen_punkt (sciezka A / B, K1-K5) na surowych rejestrach, bajtach
    stosu (512 B) i migawce TEJ obserwacji; stos wymagany takze dla sciezki A (K5); stan zatrzymania liczony z surowych
    query-status i rejestrow przed / po (pola logiczne adaptera nie sa dowodem);
  - rozdzielenie werdyktow: tryb 'syntetyczny' daje co najwyzej AKCEPTACJA-TESTOWA; tryb 'natywny' wymaga kontraktu
    ZATWIERDZONY z narzedzia_commit i inwentarzem wykonania oraz dowodow procedury wykonania (ZUZYTA z nonce == dossier,
    inwentarz wykonania wiazacy kontrakt, zatwierdzenie wlasciciela tego inwentarza, uruchamiacz: limity sesji, kod 0,
    wynik straznika OK, brak interwencji, kompletny
    inwentarz dowodow sesji); dossier syntetyczne w trybie natywnym = ODRZUCONE.

6-S.5a-GPU-NATIVE-FINAL (POLITYKA_GPU_NATYWNA_6S5A_v3, rekord diagnostyczny WERSJA 2, artefakt GPU1-R):
  - rekord: magia + wersja sprawdzane PRZED dlugoscia; wersja != 2 (w tym historyczny rekord GPU1 w wersji 1) =
    ODRZUCONE (rekord niezgodny; nigdy reinterpretowany);
  - zakonczenie controlq kazdego polecenia (pola f..j zdarzenia): RZECZYWISTY used_len, dlugosc deskryptora
    odpowiedzi, kontrakt dlugosci produkcji, zlecona tozsamosc (typ, resource_id z bufora DMA), surowy naglowek
    odpowiedzi z DMA. Polityka NIEZALEZNIE: (1) pola naglowka interpretowane wylacznie przy used_len >= 24;
    (2) used_len <= dlugosc deskryptora <= przydzielony obszar; (3) kontrakt produkcyjny (dokladna: used_len ==
    deskryptor; zakres: 24 <= used_len <= deskryptor); (4) autorytatywna dlugosc odpowiedzi danego typu
    (DL_ODPOWIEDZI; blad 0x12xx = sam naglowek); (5) deskryptor, oczekiwany typ i tryb == tabela polecen;
    (6) zlecona tozsamosc == zdarzenie; (7) kopia odpowiedzi == surowy naglowek DMA; (8) wynik (ok / POTWIERDZONA /
    ODRZUCONA) wyliczony z powyzszego == twierdzenie jadra. Brak zakonczenia przy twierdzeniu jadra o zakonczeniu =
    NIEKOMPLETNE (used_len nie jest wytwarzany z oczekiwanej dlugosci); obcieta / niezgodna odpowiedz = ODRZUCONE;
    zgodny fence_id NIE zamienia odpowiedzi bledu ani obcietej w potwierdzenie;
  - reset: RESET_POTWIERDZONY niesie RZECZYWISTA wartosc odczytu decydujacego; autoryzuje zwolnienie wylacznie przy
    wartosci 0, zapisanej z odczytu (e = 1), bedacej ostatnim odczytem petli (numer == G_RESET_ODCZYTY, wartosc ==
    G_RESET_OSTATNI); brak = NIEKOMPLETNE, niezerowa / sprzeczna = ODRZUCONE. Status QMP w G5 opisuje stan urzadzenia
    w chwili obserwacji, NIE kolejnosc zdarzen; potwierdzony reset nie dowodzi izolacji IOMMU ani braku DMA.

6-S.5a-GPU-PROFILE-R (POLITYKA_GPU_NATYWNA_6S5A_v4 - wersjonowane rozszerzenie profilu; v3 bez zmian):
  - profil grafiki jest jawnym polem kontraktu 'profil_grafiki'; kontrakt v3 (bez pola albo 'virtio-gpu-pci') zachowuje
    DOKLADNIE semantyke v3 (skrot polityki v3 b829f597 niezmieniony; historyczny kvm-gpu-1 nie jest reinterpretowany);
  - v4 = profil 'virtio-vga' (-vga none -device virtio-vga,disable-legacy=on,id=gpu0; adapter gpu-adapter-2):
    zgodnosc VGA firmware (QemuVideoDxe: liniowy bufor ramki dla BRB) jest DOZWOLONA, ale nie jest dowodem GPU;
    query-pci kazdej obserwacji i wczesne (przed jadrem): dokladnie jeden kontroler klasy 0x03xx = 1af4:1050 klasy
    0x0300 o qdev_id 'gpu0' (nie dowolne 0x0300), pod BDF sterownika; x-query-virtio: dokladnie jedno virtio-gpu pod
    sciezka '/machine/peripheral/gpu0/virtio-backend' (to samo urzadzenie PCI co qdev 'gpu0'); wszystkie wymagania v3
    (slad controlq / cursorq, rekord, G3 fence, G5 reset, PMM, kontekst, wykonanie) bez zmian;
  - adapter gpu-adapter-2 rozroznia odmowe rozruchu BRB przed jadrem (koniec 'ODMOWA-ROZRUCHU-BRB'): w v4 to brak
    dowodow GPU (NIEKOMPLETNE), a nie porazka sterownika GPU; bufor ramki firmware nigdy nie spelnia akceptacji GPU.

6-S.5a-GPU-PROFILE-AUD-R (POLITYKA_GPU_NATYWNA_6S5A_v5, adapter gpu-adapter-3; v3 i v4 bez zmian, wybierane jawnie):
  - B-1: wczesny zbior QMP jest WYMAGANY i oceniany w pelni: surowe query-pci i x-query-virtio (bledy QMP / nieczytelne /
    brak = NIEKOMPLETNE; strukturalnie niepoprawne = ODRZUCONE); jedyny kontroler 0x03xx = 1af4:1050 klasy 0x0300 o
    qdev_id gpu0; dokladnie jeden backend virtio-gpu pod /machine/peripheral/gpu0/virtio-backend (brak = NIEKOMPLETNE,
    inna sciezka / duplikat = ODRZUCONE); znormalizowana tozsamosc (bus, slot, funkcja, wendor, urzadzenie, klasa,
    qdev_id; domena PCI nieobecna w schemacie QMP i w rekordzie goscia) == urzadzenie sterownika goscia (G0) == kazda z 7
    obserwacji (query-pci i sciezka x-query-virtio); wczesny status VirtIO NIE wymaga DRIVER_OK;
  - B-2: v4 twierdzila zbior 'przed jadrem' bez dowodu. v5: OPIS_WCZESNY (zbior przed rozpoczeciem oczekiwania adaptera
    na pierwszy znacznik jadra; NIE dowod, ze jadro nie wykonuje sie). Adapter gpu-adapter-3 zapisuje diagnostyczny
    kontekst COM1 (bajty, przekazanie BRB, znacznik jadra, scenariusz, okna, czas monotoniczny przed i po zbiorze);
    kontekst nie wplywa na akceptacje (obecny znacznik jadra nie uniewaznia tozsamosci; brak znacznika nie dowodzi
    stanu sprzed jadra);
  - kontrakt v4 o statusie ZATWIERDZONY jest odrzucany (v4 zastapiona przed jakimkolwiek wykonaniem); przyszly
    kontrakt wykonawczy kvm-gpu-2 wymaga v5 (wybor jawny: kontrakt_projekt(..., wersja=POLITYKA_V5)).

Podkomendy:
  uklad ELF WYJSCIE.json                       uklad bazowy kvm3 + sekcja 'gpu' (symbole, pola DWARF, okno audytu)
  polityka                                     tabela warunkow G0-G5 (JSON) - wejscie raportu i kontraktu
  kontrakt-projekt --tozsamosc K.json --uklad U.json --wyjscie KG.json
                                               PROJEKT kontraktu (status PROJEKT, bez narzedzia_commit)
  decyduj --katalog SESJA --kontrakt KG.json --uklad U.json --elf ELF [--tryb natywny|syntetyczny] [--przestrzen NS]
          [--wyjscie D.json]
"""
import argparse
import hashlib
import json
import pathlib
import re
import struct
import sys

KAT = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(KAT))
import awaryjne_6s5a as AW  # noqa: E402
import kontekst_v6_6s5a as KX  # noqa: E402
import migawka_6s5a as M  # noqa: E402

FORMAT_KONTRAKTU = 'bursztyn-kontrakt-gpu-natywny-6s5a'
FORMAT_DOWODOW = 'bursztyn-dowody-gpu-natywne-6s5a'
FORMAT_DECYZJI = 'bursztyn-decyzja-gpu-natywna-6s5a'
POLITYKA = 'POLITYKA_GPU_NATYWNA_6S5A_v3'
POLITYKA_V4 = 'POLITYKA_GPU_NATYWNA_6S5A_v4'   # 6-S.5a-GPU-PROFILE-R: profil virtio-vga (wersjonowane rozszerzenie)
POLITYKA_V5 = 'POLITYKA_GPU_NATYWNA_6S5A_v5'   # 6-S.5a-GPU-PROFILE-AUD-R: pelna wczesna tozsamosc (B-1), semantyka (B-2)
ADAPTER_V5 = 'gpu-adapter-3'                   # adapter v5: wczesne QMP + diagnostyczny kontekst COM1
OPIS_WCZESNY = ('Wczesny zbiór QMP wykonany przed rozpoczęciem oczekiwania adaptera na pierwszy znacznik jądra. '
                'Nie stanowi dowodu, że jądro nie rozpoczęło jeszcze wykonywania.')
POLITYKA_ADAPTER = 'POLITYKA_GPU_NATYWNA_6S5A_v2'   # historyczny PROJEKT GPU-NATIVE-ADAPTER (rekord wersja 1, GPU1)
POLITYKA_PREP = 'POLITYKA_GPU_NATYWNA_6S5A_v1'   # historyczny PROJEKT GPU-NATIVE-PREP (niewazny dla decyzji v2)
ARTEFAKT = 'GPU1-R'
WERSJA_DOWODOW = 2
KODY_DECYZJI = {'AKCEPTACJA-NATYWNA': 0, 'ODRZUCONE': 1, 'NIEKOMPLETNE': 2, 'ZABLOKOWANE': 3, 'AKCEPTACJA-TESTOWA': 10,
                'PREDYKAT-SPELNIONY': 11}
TRYBY = ('natywny', 'syntetyczny')
LIMITY_SESJI = {'MemoryHigh': '2816M', 'MemoryMax': '3G', 'MemorySwapMax': '256M'}
RE_NONCE = r'[0-9a-f]{32}'
RE_MIGAWKA = r'migawka-[0-9]{2}-[A-Za-z0-9-]{1,40}'
SESJA_RE = r'kvm-gpu-[1-9][0-9]{0,5}'
WEJSCIA_NARZEDZI = ('gpu_natywne_6s5a.py', 'awaryjne_6s5a.py', 'uklad_jadra_kvm3.py', 'migawka_6s5a.py',
                    'uruchom_obciazenie.py', 'manifest_narzedzi_kvm3p.py')

# ------------------------------------------------------------------------------------------------ rekord (diag6s5ag_wspolne.h)
MAGIA, WERSJA, KOD_GPU1, SLOW, ZDARZEN, ZAKRESOW = 0x3150455250555047, 2, 1, 64, 128, 384
WERSJA_GPU1 = 1                     # historyczny rekord GPU1 (zdarzenie 56 B) - niezgodny, odrzucany
ZDARZENIE = 96                      # wersja 2: seq, rodzaj, polecenie, a..e, f..j
ROZMIAR_REKORDU = 8 * (4 + SLOW + 5) + ZDARZENIE * ZDARZEN + 16 * ZAKRESOW
ZD = dict(KOMENDA=1, BACKING=2, KURSOR=3, ALOKACJA=4, ZWOLNIENIE=5, ROZSTRZYGNIECIE=6, RESET_ZADANIE=7,
          RESET_POTWIERDZONY=8, RESET_NIEPOTWIERDZONY=9, PUNKT=10)
G = dict(ETAP=0, DRV=1, DEV=2, BDF=3, PREZENTACJA=4, W_WZORZEC_G0=5, W_KURSOR_KSZTALT=6, W_KURSOR_RUCH=7,
         W_SETUP_G2=8, W_WZORZEC_G2=9, W_SETUP_WZ=10, W_WYCOFANIE=11, W_RESET=12, W_REINIT=13, WOLNE0=14,
         TRYB_TESTOWY=21, HPET=22, KONIEC=23, RESET_ODCZYTY=24, RESET_OSTATNI=25, ZAK_WAZNE=26, ZAK_DLUGOSC=27,
         ZAK_OCZEKIWANE=28, ZAK_ZLECONE=29, ZAK_ODP=30, ZAK_FENCE=31, ODP_BUFOR=32, ZAKONCZEN=33)
W_PRAWDA = 1
PUNKTY = ['G0-init', 'G1-kursor', 'G2-modeset', 'G3-potwierdzenie', 'WZ-wycofanie', 'G5-reset', 'G5R-reinit']
# protokol VirtIO-GPU (sterowniki/virtio/virtio_gpu.h)
C = dict(GET_DISPLAY_INFO=0x100, CREATE_2D=0x101, UNREF=0x102, SET_SCANOUT=0x103, FLUSH=0x104, TRANSFER=0x105,
         ATTACH=0x106, DETACH=0x107, UPDATE_CURSOR=0x300, MOVE_CURSOR=0x301)
RESP_OK_NODATA, RESP_OK_DISPLAY_INFO, FLAG_FENCE = 0x1100, 0x1101, 1
# Zakonczenie controlq (wersja 2). Autorytatywne dlugosci odpowiedzi (virtio_gpu.h; spec. VirtIO 1.2 5.7.6.7):
# naglowek virtio_gpu_ctrl_hdr = 24 B; OK_DISPLAY_INFO = naglowek + 16 x virtio_gpu_display_one (24 B) = 408 B;
# odpowiedz bledu 0x12xx = sam naglowek. Polecenia sterownika: oczekiwany typ i deskryptor = sizeof(resp) wolajacego.
HDR = 24
DL_ODPOWIEDZI = {RESP_OK_NODATA: HDR, RESP_OK_DISPLAY_INFO: HDR + 16 * 24}
BUFOR_ODPOWIEDZI = 16 * 1024        # VIRTIO_GPU_CMD_RESP_MAX_SIZE (przydzielony obszar odpowiedzi)
ZAK_DOKLADNA, ZAK_OBSERWOWANE = 1 << 32, 1 << 33
# polecenie controlq -> (oczekiwany typ odpowiedzi, kontrakt dokladnej dlugosci) w produkcyjnym sterowniku
# (send_command_locked: zakres; attach_backing: dokladna; detach_backing: zakres)
POLECENIA_CONTROLQ = {C[n]: (RESP_OK_DISPLAY_INFO if n == 'GET_DISPLAY_INFO' else RESP_OK_NODATA, n == 'ATTACH')
                      for n in ('GET_DISPLAY_INFO', 'CREATE_2D', 'UNREF', 'SET_SCANOUT', 'FLUSH', 'TRANSFER', 'ATTACH',
                                'DETACH')}
WYNIK = {0: 'NIE_WYSLANA', 1: 'POTWIERDZONA', 2: 'ODRZUCONA', 3: 'NIEROZSTRZYGNIETA', 9: 'SPRZECZNA'}
VENDOR_VIRTIO, DEVICE_GPU = 0x1AF4, 0x1050
KLASA_GPU, VIRTIO_ID_GPU = 0x0380, 16     # PCI_CLASS_DISPLAY_OTHER; VIRTIO_ID_GPU
KLASA_VGA = 0x0300                       # PCI_CLASS_DISPLAY_VGA (virtio-vga, QEMU hw/display/virtio-vga.c)
# Profile grafiki: v3 = historyczny virtio-gpu-pci; v4 = virtio-vga (QemuVideoDxe w OVMF daje BRB liniowy GOP;
# Virtio10Dxe pozostawia 1af4:1050 klasy VGA dla QemuVideoDxe). qdev / sciezka = korelacja PCI <-> VirtIO.
PROFILE_GRAFIKI = {
    'virtio-gpu-pci': {'polityka': 'POLITYKA_GPU_NATYWNA_6S5A_v3', 'urzadzenie': 'virtio-gpu-pci', 'klasa': 0x0380,
                       'qdev': None, 'sciezka_virtio': None, 'adapter': None},
    'virtio-vga': {'polityka': POLITYKA_V4, 'urzadzenie': 'virtio-vga,disable-legacy=on,id=gpu0', 'klasa': KLASA_VGA,
                   'qdev': 'gpu0', 'sciezka_virtio': '/machine/peripheral/gpu0/virtio-backend',
                   'adapter': 'gpu-adapter-2'},
}
PROFIL_V3, PROFIL_V4 = 'virtio-gpu-pci', 'virtio-vga'
ODMOWA_ROZRUCHU = 'ODMOWA-ROZRUCHU-BRB'
CECHY_ZAKAZANE = ('VIRTIO_GPU_F_VIRGL', 'VIRTIO_GPU_F_RESOURCE_BLOB')
STATUS_ZLY = ('VIRTIO_CONFIG_S_FAILED', 'VIRTIO_CONFIG_S_NEEDS_RESET')
STANY_BACKINGU = {0: 'PUSTY', 1: 'DOSTEP_MOZLIWY', 2: 'ODMOWA_PMM'}
ZASOB_FB0, ZASOB_FB1, ZASOB_KURSOR = 1, 2, 3
STRONY_KURSORA = 4

# ------------------------------------------------------------------------------------------------ uklad
AN = AW.AN
SYMBOLE = {'g_diag6s5ag_dowod': 'g_diag6s5ag_dowod', 'g_gpu_drivers': AN + 'g_gpu_drivers',
           'g_gpu_driver_count': AN + 'g_gpu_driver_count', 'g_virtio_devices': AN + 'g_virtio_devices',
           'mapa_bitowa': AN + 'mapa_bitowa', 'mapa_dostepnosci': AN + 'mapa_dostepnosci',
           'g_odmowy_sanityzacji': AN + 'g_odmowy_sanityzacji', 'g_zatrzymane_ramki': AN + 'g_zatrzymane_ramki'}
FUNKCJE = {'diag6s5a_okno_audytu': r'diag6s5a_okno_audytu'}
POLA_GPU = ('dev', 'initialized', 'has_error', 'resource_id', 'fb_vaddr', 'fb_pages', 'fb_width', 'fb_height',
            'old_resource_id', 'old_fb_vaddr', 'old_fb_pages', 'cursor_resource_id', 'cursor_vaddr', 'cursor_pages',
            'cursor_ready', 'cursor_visible', 'scanout_set', 'initial_scanout_pending', 'scanout_id',
            'backing_zatrzymanych', 'backing_licznik_zatrzymane', 'backing_licznik_zwolnione', 'backing_licznik_odmowy',
            'backing_fence_id')
POLA_GB = ('stan', 'resource_id', 'vaddr', 'pages')
POLA_VD = ('bus', 'slot', 'func', 'pci_vendor_id', 'pci_device_id')


def wyrazenia_ukladu():
    w = {'gpu_rozmiar': 'sizeof(VirtioGpuDriver)', 'gb_rozmiar': 'sizeof(VirtioGpuBacking)',
         'vd_rozmiar': 'sizeof(VirtioPciDevice)', 'gpu_backing_zatrzymane': '(long)&((VirtioGpuDriver*)0)->backing_zatrzymane',
         'gpu_backing_maks': 'sizeof(((VirtioGpuDriver*)0)->backing_zatrzymane)/sizeof(VirtioGpuBacking)'}
    for t, pre, pola in (('VirtioGpuDriver', 'gpu', POLA_GPU), ('VirtioGpuBacking', 'gb', POLA_GB),
                         ('VirtioPciDevice', 'vd', POLA_VD)):
        for p in pola:
            w[f'{pre}_{p}'] = f'(long)&(({t}*)0)->{p}'
            w[f'{pre}_{p}_n'] = f'sizeof((({t}*)0)->{p})'
    return w


def zbuduj_uklad(elf):   # pragma: no cover - gdb / nm na rzeczywistym ELF (bramka budowy)
    import uklad_jadra_kvm3 as UK
    u = UK.zbuduj(elf, False)
    sym, rozm, braki = UK.symbole(elf, SYMBOLE)
    fs, fr, fb = UK.symbole(elf, FUNKCJE)
    wyr = wyrazenia_ukladu()
    w, err = UK.gdb(elf, wyr, {})
    braki += [f'DWARF: brak {k}' for k in wyr if k not in w] + fb
    if rozm.get('g_diag6s5ag_dowod') not in (None, ROZMIAR_REKORDU):
        braki.append(f'rozmiar g_diag6s5ag_dowod {rozm.get("g_diag6s5ag_dowod")} != {ROZMIAR_REKORDU}')
    u['gpu'] = {'scenariusz': 'GPU1', 'kod': KOD_GPU1, 'symbole': {k: hex(v) for k, v in sym.items()},
                'rozmiary': {k: rozm[k] for k in sym}, 'funkcje': {k: [hex(fs[k]), hex(fs[k] + fr[k])] for k in fs},
                'pola': w}
    u['braki'] = list(u.get('braki') or []) + [f'gpu: {x}' for x in braki]
    u['diagnostyczny'] = True
    if err:
        u['gdb_stderr_gpu'] = err[-2000:]
    u['uklad_sha256'] = UK.kanoniczny(u)
    return u


# ------------------------------------------------------------------------------------------------ polityka (tabela)
WARUNKI = [
    {'id': 'G0', 'obowiazkowy': False, 'punkt': 'G0-init', 'cele': ['A'],
     'obserwacja': 'po virtio_gpu_init (sonda) i pierwszej pelnej ramce: urzadzenie VirtIO-GPU, kolejki, zasob 1 z '
                   'backingiem, publikacja (TRANSFER, odroczony SET_SCANOUT, FLUSH)',
     'dowody': 'surowe QMP kazdej obserwacji: query-pci (jedno 1af4:1050 klasy 0x0380, BDF == g_virtio_devices[dev] '
               '== rekord G_BDF, brak innego kontrolera 0x03xx), x-query-virtio / x-query-virtio-status (virtio-gpu, '
               'device-id 16, bez VIRGL / RESOURCE_BLOB, DRIVER_OK); g_gpu_drivers[0]; slad: '
               'CREATE_2D(1) -> ALOKACJA -> ATTACH(1) z fence (echo FLAG_FENCE i fence_id) -> TRANSFER(1) -> '
               'SET_SCANOUT(1, w x h) -> FLUSH(1); ramki backingu ZAJETE w bitmapie PMM',
     'zrodlo': 'sterownik VirtIO-GPU (produkcja a2423e4: GPU-SAFE, LOADER-OWN-FIX, GPU-DESKTOP-OWN-R, GPU-MODESET-R) + '
               'haki obserwacji GPU1-R (rekord wersja 2: rzeczywisty used_len, deskryptor, surowy naglowek DMA kazdego '
               'zakonczenia controlq)',
     'akceptacja': 'wszystkie kontrole punktu dodatnie', 'odrzucenie': 'inne urzadzenie wyswietlania (np. VGA), '
     'tozsamosc PCI niezgodna, ATTACH bez echa a jadro twierdzi POTWIERDZONA, has_error, rekord zatrzymania',
     'niekompletne': 'brak obserwacji / pliku / pola / zdarzenia', 'scenariusz': 'kvm-gpu-1',
     'ograniczenie': 'zachowanie urzadzenia QEMU 10.2.1 (virtio-gpu-pci 2D), nie sprzet fizyczny'},
    {'id': 'G1', 'obowiazkowy': False, 'punkt': 'G1-kursor', 'cele': ['B'],
     'obserwacja': 'UPDATE_CURSOR (zasob 3) i MOVE_CURSOR przez cursorq', 'dowody': 'zasob kursora 3 (4 strony), '
     'ATTACH(3) z fence przed G0, zdarzenia cursorq zwrocone, liczniki backingu bez zmian (cursorq nie potwierdza '
     'backingu), ramki kursora ZAJETE', 'zrodlo': 'virtio_gpu_cursor_set_shape / move (produkcja)',
     'akceptacja': 'wszystkie kontrole dodatnie', 'odrzucenie': 'zmiana licznikow backingu przez cursorq, zwolnienie',
     'niekompletne': 'brak dowodu', 'scenariusz': 'kvm-gpu-1', 'ograniczenie': 'cursorq bez fence: brak dowodu '
     'zakonczenia dostepu do backingu kursora poza resetem albo DETACH na controlq'},
    {'id': 'G2', 'obowiazkowy': False, 'punkt': 'G2-modeset', 'cele': ['B', 'C', 'E'],
     'obserwacja': 'zmiana rozdzielczosci 1280x720 -> 1024x768 (virtio_gpu_setup_framebuffer + publikacja)',
     'dowody': 'old_resource_id 1 == zasob G0 (ten sam vaddr i liczba stron), zasob 2 opublikowany (SET_SCANOUT(2) '
     'po ATTACH(2) z fence), brak DETACH(1) i brak zwolnien od G1, ramki starego i nowego backingu ZAJETE i rozlaczne',
     'zrodlo': 'produkcja', 'akceptacja': 'kontrole dodatnie', 'odrzucenie': 'zwolnienie lub DETACH starego przed '
     'potwierdzeniem, wspolne ramki', 'niekompletne': 'brak dowodu', 'scenariusz': 'kvm-gpu-1', 'ograniczenie': '-'},
    {'id': 'G3', 'obowiazkowy': True, 'punkt': 'G3-potwierdzenie', 'cele': ['C', 'D', 'G', 'H'],
     'obserwacja': 'virtio_gpu_free_stale_resource: DETACH(1) z fence, UNREF(1), zwolnienie wylacznie po '
                   'odpowiedzi controlq z echem FLAG_FENCE i tym samym fence_id',
     'dowody': 'slad: BACKING DETACH(1) (wynik WYLICZONY z surowej odpowiedzi = POTWIERDZONA) -> UNREF(1) -> '
               'ROZSTRZYGNIECIE(1, vaddr G0, dostep_zakonczony=1) -> ZWOLNIENIE(vaddr G0, zakresy == zakresy '
               'ALOKACJI zasobu 1, wynik 1); backing_licznik_zwolnione +1; ramki zwolnione WOLNE, ramki zywe ZAJETE; '
               'v3: DETACH(1) z rzeczywistym used_len == 24 w deskryptorze 24 B, surowy naglowek DMA (OK_NODATA, '
               'FLAG_FENCE, fence_id) == kopia, zlecony DETACH(1) z bufora DMA',
     'zrodlo': 'produkcja (GPU-SAFE) + haki obserwacji', 'akceptacja': 'kontrole dodatnie',
     'odrzucenie': 'zwolnienie bez potwierdzenia / przed nim, zly zasob, zakresy niezgodne, wynik jadra != wynik '
                   'wyliczony, ramka zwolniona przydzielona zywemu backingowi GPU, DETACH odrzucony / '
                   'nierozstrzygniety (porazka nieoczekiwana; poprawnosc retencji raportowana osobno)',
     'niekompletne': 'brak dowodu (obserwacji, pliku, pola, zdarzenia); ramka zwolniona niewidoczna jako WOLNA',
     'scenariusz': 'kvm-gpu-1', 'ograniczenie': 'fence potwierdza wylacznie polecenia controlq tej samej kolejki; '
     'nie jest globalna bariera DMA (O1, O3)'},
    {'id': 'G4', 'obowiazkowy': False, 'punkt': None, 'cele': ['F', 'G'],
     'obserwacja': 'HISTORYCZNIE: SET_SCANOUT nowego zasobu ODRZUCONY przez urzadzenie, powrot do starego',
     'dowody': 'wymaga wstrzykniecia na udokumentowanej granicy (QEMU nie odrzuca poprawnego SET_SCANOUT)',
     'zrodlo': '-', 'akceptacja': '-', 'odrzucenie': '-', 'niekompletne': '-',
     'scenariusz': 'kvm-gpu-f1 (PROPOZYCJA, osobna autoryzacja i artefakt; NIE przygotowany)',
     'ograniczenie': 'w kvm-gpu-1 zastapiony punktem WZ (zwykle wycofanie, bez odmowy urzadzenia) - to NIE jest G4'},
    {'id': 'WZ', 'obowiazkowy': False, 'punkt': 'WZ-wycofanie', 'cele': ['F', 'H'],
     'obserwacja': 'przygotowany tryb 800x600 (prepare_only, niepublikowany) wycofany virtio_gpu_rollback_modeset',
     'dowody': 'CREATE_2D(1) dopiero po zwolnieniu poprzedniego backingu zasobu 1; brak SET_SCANOUT od G3 (scanout '
               'nie opuscil zasobu 2); DETACH(1) z fence POTWIERDZONA -> zwolnienie nowego backingu; zasob 2 aktywny',
     'zrodlo': 'produkcja', 'akceptacja': 'kontrole dodatnie', 'odrzucenie': 'ponowne uzycie id z nierozwiazanym '
     'backingiem, zwolnienie bez potwierdzenia, zmiana scanoutu', 'niekompletne': 'brak dowodu',
     'scenariusz': 'kvm-gpu-1', 'ograniczenie': 'nie obejmuje odmowy SET_SCANOUT (G4)'},
    {'id': 'G5', 'obowiazkowy': True, 'punkt': 'G5-reset', 'cele': ['I', 'J', 'K'],
     'obserwacja': 'virtio_gpu_reset: zapis statusu 0, potwierdzajacy odczyt 0, dopiero potem zwolnienie backingow',
     'dowody': 'slad: RESET_ZADANIE(dev) -> RESET_POTWIERDZONY -> ROZSTRZYGNIECIE/ZWOLNIENIE kursora (3) i bufora (2) '
               'z zakresami == zakresy ich ALOKACJI; brak zwolnien przed potwierdzeniem; slot: initialized 0, dev 0, '
               'brak backingow i rekordow, licznik zwolnien +2, odmowy 0; ramki WOLNE',
     'zrodlo': 'produkcja + haki obserwacji (v3: RESET_POTWIERDZONY niesie RZECZYWISTA wartosc jedynego odczytu '
               'statusu, ktory steruje decyzja - musi byc 0, ostatnim odczytem petli, e = 1); QEMU '
               'x-query-virtio-status: status urzadzenia pusty w G5 (stan urzadzenia w chwili obserwacji, NIE kolejnosc '
               'zwolnien)',
     'akceptacja': 'kontrole dodatnie', 'odrzucenie': 'zwolnienie przed potwierdzeniem, RESET_NIEPOTWIERDZONY a '
     'zwolnienie, rekord terminalny traktowany jako zwolniony, reset niepotwierdzony (porazka nieoczekiwana), '
     'niezerowy lub sprzeczny status potwierdzajacy',
     'niekompletne': 'brak dowodu', 'scenariusz': 'kvm-gpu-1',
     'ograniczenie': 'status 0 != jawne zatrzymanie DMA (O2); brak IOMMU; tylko QEMU; pozniejszy status QMP nie '
                     'ustala kolejnosci czasowej'},
    {'id': 'G5R', 'obowiazkowy': False, 'punkt': 'G5R-reinit', 'cele': ['A'],
     'obserwacja': 'virtio_gpu_init po potwierdzonym resecie', 'dowody': 'slot zainicjalizowany, ten sam dev, nowe '
     'backingi z fence, liczniki od zera', 'zrodlo': 'produkcja', 'akceptacja': 'kontrole dodatnie',
     'odrzucenie': 'inny dev, rekordy', 'niekompletne': 'brak dowodu', 'scenariusz': 'kvm-gpu-1', 'ograniczenie': '-'},
]
CELE = {'A': 'init', 'B': 'wlasnosc scanoutu/kursora', 'C': 'backing zachowany, gdy dostepny', 'D': 'udana wymiana '
        'zwalnia tylko niedostepne', 'E': 'zmiana rozdzielczosci', 'F': 'wycofanie przywraca poprzedni scanout',
        'G': 'porazki nie zwalniaja przedwczesnie', 'H': 'brak ponownego uzycia id przy nierozwiazanym',
        'I': 'potwierdzenie resetu przed zwolnieniem', 'J': 'retencja terminalna identyfikowalna',
        'K': 'niezwiazany PMM spojny', 'L': 'brak sukcesu z braku paniki'}


def _warunki_v4():
    """Warunki v4 = warunki v3 z jedyna zmiana tozsamosci urzadzenia wyswietlania (G0) i sesji (kvm-gpu-2)."""
    w = json.loads(json.dumps(WARUNKI))
    for x in w:
        if x['scenariusz'] == 'kvm-gpu-1':
            x['scenariusz'] = 'kvm-gpu-2'
    g0 = w[0]
    g0['dowody'] = g0['dowody'].replace(
        'query-pci (jedno 1af4:1050 klasy 0x0380, BDF == g_virtio_devices[dev] == rekord G_BDF, brak innego kontrolera '
        '0x03xx)',
        'query-pci (wczesne przed jadrem i w kazdej obserwacji: jedyny kontroler klasy 0x03xx = 1af4:1050 klasy 0x0300, '
        'qdev_id gpu0, BDF == g_virtio_devices[dev] == rekord G_BDF), x-query-virtio: jedno virtio-gpu pod '
        '/machine/peripheral/gpu0/virtio-backend (to samo urzadzenie PCI)')
    g0['odrzucenie'] = ('dodatkowy kontroler wyswietlania (standardowy VGA, QXL, inny), tozsamosc PCI / klasa / qdev '
                        'niezgodna z profilem virtio-vga, virtio-gpu innego urzadzenia, ATTACH bez echa a jadro twierdzi '
                        'POTWIERDZONA, has_error, rekord zatrzymania; sam bufor ramki firmware (zgodnosc VGA) bez '
                        'aktywacji sterownika VirtIO-GPU nigdy nie spelnia warunku')
    g0['ograniczenie'] = ('zachowanie urzadzenia QEMU 10.2.1 (virtio-vga 2D: VirtIO-GPU + zgodnosc VGA firmware), nie '
                          'sprzet fizyczny; zgodnosc firmware zweryfikowana ze zrodel, nie natywnie')
    return w


def _warunki_v5():
    """Warunki v5 = warunki v4 z poprawionym opisem dowodow G0 (pelna wczesna tozsamosc, bez twierdzenia o jadrze)."""
    w = _warunki_v4()
    g0 = w[0]
    a = ('query-pci (wczesne przed jadrem i w kazdej obserwacji: jedyny kontroler klasy 0x03xx = 1af4:1050 klasy 0x0300, '
         'qdev_id gpu0, BDF == g_virtio_devices[dev] == rekord G_BDF), x-query-virtio: jedno virtio-gpu pod '
         '/machine/peripheral/gpu0/virtio-backend (to samo urzadzenie PCI)')
    assert g0['dowody'].count(a) == 1
    g0['dowody'] = g0['dowody'].replace(a, (
        'query-pci i x-query-virtio wczesnego zbioru (' + OPIS_WCZESNY + ') oraz kazdej z 7 obserwacji: jedyny kontroler '
        'klasy 0x03xx = 1af4:1050 klasy 0x0300, qdev_id gpu0, jedno virtio-gpu pod /machine/peripheral/gpu0/virtio-backend; '
        'znormalizowana tozsamosc wczesna (bus, slot, funkcja, wendor, urzadzenie, klasa, qdev_id) == g_virtio_devices[dev] '
        '== rekord G_BDF == kazda obserwacja; wczesny status VirtIO bez wymogu DRIVER_OK'))
    g0['odrzucenie'] += ('; wczesna tozsamosc sprzeczna (BDF, qdev, backend innego urzadzenia, duplikat virtio-gpu, '
                         'dodatkowy kontroler) albo strukturalnie niepoprawna; brak / blad wczesnego query-pci lub '
                         'x-query-virtio = NIEKOMPLETNE')
    return w


def polityka(wersja=POLITYKA):
    """Tabela polityki. wersja v3 (domyslna): dokladnie historyczna tabela (skrot niezmieniony). v4: profil virtio-vga."""
    if wersja == POLITYKA:
        return {'polityka': POLITYKA, 'status': 'PROJEKT', 'punkty': PUNKTY, 'warunki': WARUNKI, 'cele': CELE,
                'obowiazkowe': [w['id'] for w in WARUNKI if w['obowiazkowy']], 'kody': KODY_DECYZJI}
    if wersja == POLITYKA_V4:
        w = _warunki_v4()
        pr = dict(PROFILE_GRAFIKI[PROFIL_V4], nazwa=PROFIL_V4)
        return {'polityka': POLITYKA_V4, 'status': 'PROJEKT', 'punkty': PUNKTY, 'warunki': w, 'cele': CELE,
                'obowiazkowe': [x['id'] for x in w if x['obowiazkowy']], 'kody': KODY_DECYZJI, 'profil_grafiki': pr,
                'rozszerza': POLITYKA, 'zmiana': 'tozsamosc urzadzenia wyswietlania (virtio-vga) i odmowa rozruchu BRB '
                'jako brak; pozostale wymagania v3 bez zmian'}
    if wersja == POLITYKA_V5:
        w = _warunki_v5()
        pr = dict(PROFILE_GRAFIKI[PROFIL_V4], nazwa=PROFIL_V4, polityka=POLITYKA_V5, adapter=ADAPTER_V5)
        return {'polityka': POLITYKA_V5, 'status': 'PROJEKT', 'punkty': PUNKTY, 'warunki': w, 'cele': CELE,
                'obowiazkowe': [x['id'] for x in w if x['obowiazkowy']], 'kody': KODY_DECYZJI, 'profil_grafiki': pr,
                'rozszerza': POLITYKA_V4,
                'wczesne_qmp': {
                    'opis': OPIS_WCZESNY,
                    'wymagane': ['query-pci', 'x-query-virtio'],
                    'diagnostyczne': ['x-query-virtio-status (bez wymogu DRIVER_OK)',
                                      'kontekst COM1 (bajty, przekazanie BRB, znacznik jadra, okna, czas monotoniczny)'],
                    'semantyka': {'brak / blad QMP / nieczytelne': 'NIEKOMPLETNE',
                                  'strukturalnie niepoprawne': 'ODRZUCONE (fail closed)',
                                  'sprzeczny BDF / qdev / backend innego urzadzenia / dodatkowy kontroler / '
                                  'duplikat virtio-gpu': 'ODRZUCONE',
                                  'brak DRIVER_OK we wczesnym statusie': 'dozwolone'}},
                'zmiana': 'B-1: pelna wczesna tozsamosc PCI + VirtIO zwiazana ze sterownikiem i 7 obserwacjami; B-2: bez '
                          'twierdzenia o stanie jadra; v4 zastapiona przed wykonaniem; pozostale wymagania v3 bez zmian'}
    raise ValueError(f'polityka {wersja!r}')


def wersja_polityki(kg):
    return kg.get('polityka') if isinstance(kg, dict) else None


def adapter_kontraktu(kg):
    """Wersja adaptera wymagana przez kontrakt: v5 -> gpu-adapter-3; pozostale (v3 / v4) -> gpu-adapter-2."""
    return ADAPTER_V5 if wersja_polityki(kg) == POLITYKA_V5 else PROFILE_GRAFIKI[PROFIL_V4]['adapter']


def profil_kontraktu(kg):
    """Nazwa profilu grafiki kontraktu: v3 -> virtio-gpu-pci (pole nieobecne), v4 -> virtio-vga. None: niezgodny."""
    if not isinstance(kg, dict):
        return None
    if kg.get('polityka') == POLITYKA:
        return PROFIL_V3 if kg.get('profil_grafiki', PROFIL_V3) == PROFIL_V3 else None
    if kg.get('polityka') in (POLITYKA_V4, POLITYKA_V5):
        return PROFIL_V4 if kg.get('profil_grafiki') == PROFIL_V4 else None
    return None


# ------------------------------------------------------------------------------------------------ dekodowanie
def u64(b, off=0):
    return struct.unpack_from('<Q', b, off)[0]


def wersja_rekordu(b):
    """(magia, wersja) z naglowka rekordu PRZED kontrola dlugosci; None: mniej niz 16 bajtow."""
    if not isinstance(b, (bytes, bytearray)) or len(b) < 16:
        return None
    return u64(b, 0), u64(b, 8)


class RekordNiezgodny(str):
    """Rekord innej wersji / magii: dowod niezgodny (ODRZUCONE), a nie brak."""


def rekord(b):
    """Bajty g_diag6s5ag_dowod -> slownik albo napis bledu. Magia i wersja sprawdzane PRZED dlugoscia: rekord
    historyczny GPU1 (wersja 1) ani zaden inny nie jest reinterpretowany ukladem wersji 2 (RekordNiezgodny)."""
    mw = wersja_rekordu(b)
    if mw is None:
        return 'rekord: brak / krotszy niz naglowek'
    if mw != (MAGIA, WERSJA):
        return RekordNiezgodny(f'rekord: niezgodna magia / wersja rekordu diagnostycznego ({mw[0]:#x}, {mw[1]}); '
                               f'wymagana wersja {WERSJA} ({ARTEFAKT}); rekord historyczny GPU1 (wersja {WERSJA_GPU1}) '
                               'nie jest reinterpretowany')
    if len(b) != ROZMIAR_REKORDU or u64(b, 24) != SLOW:
        return 'rekord: dlugosc != rozmiar ukladu wersji 2 / liczba slow'
    o = 32
    p = [u64(b, o + 8 * i) for i in range(SLOW)]
    o += 8 * SLOW
    uzbr, nz, pz, nk, pk = (u64(b, o + 8 * i) for i in range(5))
    o += 40
    zd = []
    for i in range(min(nz, ZDARZEN)):
        seq, rodzaj, pol = struct.unpack_from('<QII', b, o + ZDARZENIE * i)
        w = struct.unpack_from('<10Q', b, o + ZDARZENIE * i + 16)
        zd.append(dict({'seq': seq, 'rodzaj': rodzaj, 'polecenie': pol}, **dict(zip('abcdefghij', w))))
    o += ZDARZENIE * ZDARZEN
    zk = [struct.unpack_from('<2Q', b, o + 16 * i) for i in range(min(nk, ZAKRESOW))]
    return {'scenariusz': u64(b, 16), 'p': p, 'uzbrojony': uzbr, 'liczba_zdarzen': nz, 'przepelnienie_zdarzen': pz,
            'liczba_zakresow': nk, 'przepelnienie_zakresow': pk, 'zdarzenia': zd, 'zakresy': zk}


def pole(b, pola, pre, nazwa, baza=0):
    off, n = pola[f'{pre}_{nazwa}'], pola[f'{pre}_{nazwa}_n']
    return int.from_bytes(b[baza + off:baza + off + n], 'little')


def sterownik(b, pola):
    """Slot 0 g_gpu_drivers -> pola + rekordy backingu. Wyjatek KeyError/IndexError = brak ukladu (NIEKOMPLETNE)."""
    r = pola['gpu_rozmiar']
    if not isinstance(b, (bytes, bytearray)) or len(b) < r:
        return None
    d = {k: pole(b, pola, 'gpu', k) for k in POLA_GPU}
    rek = []
    for j in range(pola['gpu_backing_maks']):
        baza = pola['gpu_backing_zatrzymane'] + j * pola['gb_rozmiar']
        e = {k: pole(b, pola, 'gb', k, baza) for k in POLA_GB}
        if e['stan']:
            rek.append(dict(e, stan=STANY_BACKINGU.get(e['stan'], f'NIEZNANY({e["stan"]})')))
    d['rekordy'] = rek
    return d


def urzadzenie(tab, pola, dev, baza_tab):
    """drv->dev musi wskazywac DOKLADNIE element g_virtio_devices (bez podazania za wskaznikiem spoza tablicy)."""
    r = pola['vd_rozmiar']
    if not dev or not r or dev < baza_tab or (dev - baza_tab) % r or dev - baza_tab + r > len(tab):
        return None
    return {k: pole(tab, pola, 'vd', k, dev - baza_tab) for k in POLA_VD}


# ------------------------------------------------------------------------------------------------ ocena sladu
def klasa_odpowiedzi(typ):
    """Surowy typ naglowka odpowiedzi controlq: OK_NODATA -> 1 (sukces polecenia BACKING), 0x1200..0x12ff -> 2 (blad
    urzadzenia, spec. 5.7.6.7), inny (w tym 0 = odpowiedz niezapisana) -> None (brak dowodu zakonczenia)."""
    if typ == RESP_OK_NODATA:
        return 1
    if 0x1200 <= typ <= 0x12FF:
        return 2
    return None


def zakonczenie(z):
    """Pola zakonczenia controlq zdarzenia (wersja 2) -> slownik; obserwowane False = brak zakonczenia w sladzie."""
    g = z.get('g', 0)
    return {'obserwowane': bool(g & ZAK_OBSERWOWANE), 'used_len': z.get('f', 0) & 0xFFFFFFFF,
            'deskryptor': z.get('f', 0) >> 32, 'oczekiwany_typ': g & 0xFFFFFFFF, 'dokladna': bool(g & ZAK_DOKLADNA),
            'zlecony_typ': z.get('h', 0) & 0xFFFFFFFF, 'zlecony_zasob': z.get('h', 0) >> 32,
            'flagi': z.get('i', 0) & 0xFFFFFFFF, 'typ': z.get('i', 0) >> 32, 'fence_id': z.get('j', 0),
            'nieznane_bity': g & ~(0xFFFFFFFF | ZAK_DOKLADNA | ZAK_OBSERWOWANE)}


def wady_zakonczenia(z, bufor):
    """NIEZALEZNA walidacja zakonczenia obserwowanego (kontrakt produkcyjny + autorytatywne dlugosci + tozsamosc).
    -> lista wad (pusta = odpowiedz poprawna i interpretowalna). bufor = przydzielony obszar odpowiedzi z rekordu."""
    q, w = zakonczenie(z), []
    tab = POLECENIA_CONTROLQ.get(z['polecenie'])
    if tab is None:
        return [f'polecenie {z["polecenie"]:#x} spoza tabeli polecen controlq']
    if q['nieznane_bity']:
        w.append('nieznane bity pola kontraktu dlugosci')
    if (q['zlecony_typ'], q['zlecony_zasob']) != (z['polecenie'], z['a']):
        w.append(f'tozsamosc odpowiedzi: zlecone polecenie {q["zlecony_typ"]:#x}({q["zlecony_zasob"]}) z bufora DMA != '
                 f'zdarzenie {z["polecenie"]:#x}({z["a"]})')
    if (q['oczekiwany_typ'], q['dokladna'], q['deskryptor']) != (tab[0], tab[1], DL_ODPOWIEDZI[tab[0]]):
        w.append(f'kontrakt zakonczenia (oczekiwany typ {q["oczekiwany_typ"]:#x}, dokladna {q["dokladna"]}, deskryptor '
                 f'{q["deskryptor"]}) != tabela polecenia ({tab[0]:#x}, {tab[1]}, {DL_ODPOWIEDZI[tab[0]]})')
    if q['deskryptor'] > (bufor or 0):
        w.append(f'deskryptor odpowiedzi {q["deskryptor"]} > przydzielony obszar {bufor}')
    u = q['used_len']
    if u > q['deskryptor']:
        w.append(f'used_len {u} > dlugosc deskryptora {q["deskryptor"]} (zapis poza deskryptorem)')
    if u < HDR:
        w.append(f'obcieta odpowiedz: used_len {u} < {HDR} - pola naglowka (typ, flagi, fence_id) poza zwrocona dlugoscia '
                 'nie sa interpretowane')
        return w
    if (u != q['deskryptor']) if q['dokladna'] else not (HDR <= u <= q['deskryptor']):
        w.append(f'kontrakt produkcyjny dlugosci naruszony: used_len {u}, deskryptor {q["deskryptor"]}, '
                 f'{"dokladna" if q["dokladna"] else "zakres"}')
    if q['typ'] in DL_ODPOWIEDZI:
        if u != DL_ODPOWIEDZI[q['typ']]:
            w.append(f'dlugosc odpowiedzi typu {q["typ"]:#x}: used_len {u} != autorytatywna {DL_ODPOWIEDZI[q["typ"]]} '
                     '(dane odpowiedzi poza zwrocona dlugoscia albo nadmiar)')
    elif klasa_odpowiedzi(q['typ']) == 2:
        if u != HDR:
            w.append(f'odpowiedz bledu {q["typ"]:#x}: used_len {u} != {HDR} (sam naglowek)')
    else:
        w.append(f'typ odpowiedzi {q["typ"]:#x} nieznany (ani OK o znanej dlugosci, ani blad 0x12xx)')
    return w


def wynik_wyliczony(z):
    """Wynik BACKING wyliczony z SUROWEJ odpowiedzi (GPU-SAFE virtio_gpu_backing_wynik_fence + finish_completion).
    przed = klasyfikacja produkcyjna execute (1 = dlugosc poprawna i typ == OK_NODATA, 2 = dlugosc poprawna i typ
    bledu); surowy typ musi ja potwierdzac (inaczej SPRZECZNA = 9). Echo FLAG_FENCE i rowny fence_id sa warunkiem
    KONIECZNYM dowodu zakonczenia, nie wystarczajacym: odpowiedz bledu z poprawnym fence_id pozostaje ODRZUCONA.
    v3: typ / flagi / fence_id z SUROWEGO naglowka DMA (zakonczenie wersji 2), wylacznie przy poprawnej dlugosci;
    None = brak zakonczenia w sladzie (dowod niekompletny); obcieta / niezgodna odpowiedz nie jest dowodem (3)."""
    przed = z['e'] & 0xFF
    if przed not in (1, 2):
        return przed            # NIE_WYSLANA / NIEROZSTRZYGNIETA: brak odpowiedzi bedacej dowodem
    q = zakonczenie(z)
    if not q['obserwowane']:
        return None
    if wady_zakonczenia(z, BUFOR_ODPOWIEDZI):
        return 3
    flagi, typ = q['flagi'], q['typ']
    if z['c'] != (flagi | typ << 32) or z['d'] != q['fence_id']:
        return 9                # kopia odpowiedzi != surowy naglowek DMA
    kl = klasa_odpowiedzi(typ)
    if kl is None:
        return 3
    if kl != przed:
        return 9
    if not flagi & FLAG_FENCE or q['fence_id'] != z['b']:
        return 3
    return kl


class Slad:
    """Zdarzenia jednego (ostatniego) rekordu + zakresy; pomocnicze wyszukiwanie w przedziale seq."""
    def __init__(self, r):
        self.z, self.zk = r['zdarzenia'], r['zakresy']

    def przedzial(self, od, do):
        return [z for z in self.z if od < z['seq'] <= do]

    def zakresy(self, z):
        return [tuple(x) for x in self.zk[z['c']:z['c'] + z['d']]] if z['c'] + z['d'] <= len(self.zk) else None


def suma_stron(zak):
    return sum(s for _, s in zak) if zak is not None else None


def ramki(zak):
    return [pa + 0x1000 * j for pa, s in zak for j in range(s)]


class Kontekst:
    def __init__(self, oc):
        self.oc, self.punkty = oc, {}

    def w(self, warunek, opis, brak=False):
        self.oc.wymagaj(warunek, opis, brak)
        return warunek is True


def pierwsze(lst, **kw):
    for z in lst:
        if all(z.get(k) == v for k, v in kw.items()):
            return z
    return None


def reset_potwierdzony_wazny(z):
    """RESET_POTWIERDZONY autoryzuje zwolnienie wylacznie z RZECZYWISTA wartoscia 0 odczytu decydujacego (e = 1)."""
    return z['rodzaj'] == ZD['RESET_POTWIERDZONY'] and z['e'] == 1 and z['a'] == 0 and z['c'] >= 1


def ocen_odpowiedzi(k, slad, p):
    """v3: kazde zdarzenie controlq (KOMENDA, BACKING) - zakonczenie wersji 2 oceniane NIEZALEZNIE od jadra.
    p = slowa rekordu (ostatnia obserwacja): przydzielony obszar odpowiedzi, liczba obserwowanych zakonczen."""
    bufor = p[G['ODP_BUFOR']]
    brak, wady, obs = [], [], 0
    for z in slad.z:
        if z['rodzaj'] not in (ZD['KOMENDA'], ZD['BACKING']):
            continue
        q, s = zakonczenie(z), z['seq']
        twierdzi = (z['e'] & 0xFF) in (1, 2) if z['rodzaj'] == ZD['BACKING'] else (z['e'] in (1, 2) or z['b'] == 1)
        if not q['obserwowane']:
            if twierdzi:
                brak.append(s)
            elif z['f'] or z['h'] or z['i'] or z['j']:
                wady.append(f'seq {s}: dane zakonczenia bez bitu obserwacji')
            continue
        obs += 1
        wz = wady_zakonczenia(z, bufor)
        wady += [f'seq {s} {z["polecenie"]:#x}({z["a"]}): {x}' for x in wz]
        if wz:
            continue
        if z['rodzaj'] == ZD['KOMENDA']:
            ok = q['typ'] == q['oczekiwany_typ']
            if z['c'] != q['typ']:
                wady.append(f'seq {s}: kopia typu odpowiedzi {z["c"]:#x} != surowy typ DMA {q["typ"]:#x} (dowod sprzeczny)')
            if (z['b'] == 1) != ok or z['e'] != (1 if ok else 2):
                wady.append(f'seq {s}: wynik jadra (ok {z["b"]}, {WYNIK.get(z["e"])}) != wyliczony z odpowiedzi '
                            f'{"POTWIERDZONA" if ok else "ODRZUCONA"} (dowod sprzeczny)')
    k.w(bufor == BUFOR_ODPOWIEDZI if obs else None,
        f'zakonczenia: przydzielony obszar odpowiedzi {bufor} == VIRTIO_GPU_CMD_RESP_MAX_SIZE {BUFOR_ODPOWIEDZI}')
    k.w(None if brak else True, f'zakonczenia: rzeczywisty used_len dla kazdego polecenia, ktorego wynik jadro '
        f'twierdzi (brak dla seq {brak[:8]} - wynik jadra nie jest dowodem)' if brak else
        'zakonczenia: rzeczywisty used_len dla kazdego polecenia, ktorego wynik jadro twierdzi')
    for x in wady[:12]:
        k.w(False, f'zakonczenie: {x}')
    k.w(not wady, f'zakonczenia: {obs} odpowiedzi poprawnych wzgledem kontraktu produkcyjnego, autorytatywnych dlugosci i '
        'tozsamosci (pola naglowka tylko przy used_len >= 24)')
    k.w(p[G['ZAKONCZEN']] == obs and p[G['ZAK_WAZNE']] == 0,
        f'zakonczenia: licznik obserwowanych zakonczen {p[G["ZAKONCZEN"]]} == zdarzenia z zakonczeniem {obs}, brak '
        'nieprzypisanego zakonczenia (zadne zakonczenie bez polecenia / pozne)')


def ocen_slad_globalny(k, slad):
    """Niezmienniki calego sladu: wynik fence wyliczony == wynik jadra; zwolnienie tylko po rozstrzygnieciu z
    potwierdzeniem (DETACH z fence tego zasobu po jego ATTACH albo potwierdzony reset); brak ponownego uzycia id.
    v3: wynik wyliczony z surowego naglowka DMA; reset autoryzuje wylacznie RZECZYWISTY status 0
    (reset_potwierdzony_wazny)."""
    ostatni_attach, potw_detach, reset_potw = {}, {}, None
    nieznany_detach, reset_nieznany, nieustalone = {}, None, 0   # v3: brak dowodu zakonczenia / statusu (nie sukces)
    zatrzymane = set()  # resource_id z rozstrzygnieciem bez dostep_zakonczony (nie wolno zwolnic ani uzyc id)
    roz_vaddr = {}
    bledy = 0
    for z in slad.z:
        r, s = z['rodzaj'], z['seq']
        if r == ZD['BACKING']:
            wy, wj = wynik_wyliczony(z), z['e'] >> 8
            if wy is None:
                k.w(None, f'slad seq {s}: brak zakonczenia (used_len) polecenia z fence, ktorego wynik jadro twierdzi')
                if z['polecenie'] == C['DETACH']:
                    nieznany_detach[z['a']] = s
            elif wy != wj:
                k.w(False, f'slad seq {s}: wynik {WYNIK.get(wj)} twierdzony przez jadro != wyliczony z odpowiedzi '
                           f'{WYNIK.get(wy)} (dowod sprzeczny)')
                bledy += 1
            if z['polecenie'] == C['ATTACH']:
                ostatni_attach[z['a']] = s
            elif z['polecenie'] == C['DETACH'] and wy == 1:
                potw_detach[z['a']] = s
        elif r == ZD['KOMENDA'] and z['polecenie'] == C['CREATE_2D'] and z['b'] == 1:
            if z['a'] in zatrzymane:
                k.w(False, f'slad seq {s}: CREATE_2D({z["a"]}) przy zatrzymanym backingu tego id (ponowne uzycie)')
                bledy += 1
        elif r == ZD['RESET_POTWIERDZONY']:
            if reset_potwierdzony_wazny(z):
                reset_potw = s
            elif z['e'] != 1:
                reset_nieznany = s       # brak rzeczywistego statusu: nie autoryzuje, ale nie jest dowodem przeciw
        elif r == ZD['ROZSTRZYGNIECIE']:
            rid = z['a']
            if z['c'] == 1:
                uzas = (potw_detach.get(rid, -1) > ostatni_attach.get(rid, 0)) or \
                       (reset_potw is not None and reset_potw > ostatni_attach.get(rid, 0))
                nieust = (nieznany_detach.get(rid, -1) > ostatni_attach.get(rid, 0)) or \
                         (reset_nieznany is not None and reset_nieznany > ostatni_attach.get(rid, 0))
                if not uzas and nieust:
                    k.w(None, f'slad seq {s}: rozstrzygniecie zasobu {rid} jako niedostepnego - uzasadnienie nieustalone '
                              '(brak zakonczenia DETACH albo rzeczywistego statusu resetu); nie autoryzuje zwolnienia')
                    nieustalone += 1
                elif not uzas:
                    k.w(False, f'slad seq {s}: rozstrzygniecie zasobu {rid} jako niedostepnego bez potwierdzonego '
                               'DETACH z fence po ATTACH ani potwierdzonego resetu (przedwczesne zwolnienie)')
                    bledy += 1
                roz_vaddr[z['b']] = rid
                zatrzymane.discard(rid)
            else:
                zatrzymane.add(rid)
        elif r == ZD['ZWOLNIENIE']:
            if z['a'] not in roz_vaddr:
                k.w(False, f'slad seq {s}: zwolnienie vaddr {z["a"]:#x} bez rozstrzygniecia z potwierdzeniem')
                bledy += 1
            else:
                del roz_vaddr[z['a']]
    k.w(None if (nieustalone and not bledy) else bledy == 0,
        'slad: wyniki fence wyliczone == twierdzone, zwolnienia tylko po potwierdzeniu, brak ponownego uzycia id z '
        'zatrzymanym backingiem')


def alokacja_dla(slad, vaddr, do_seq):
    """Ostatnia ALOKACJA o danym vaddr przed seq (tozsamosc backingu: vaddr + zakresy)."""
    kand = [z for z in slad.z if z['rodzaj'] == ZD['ALOKACJA'] and z['a'] == vaddr and z['seq'] < do_seq]
    return kand[-1] if kand else None


def liczniki_pmm(mapa, dost):
    """Semantyka FAIL-AUD-R: mapa_bitowa bit 1 = wolna, mapa_dostepnosci bit 1 = zarzadzana. zarzadzane =
    popcount(dost), wolne = popcount(mapa AND dost), zajete = zarzadzane - wolne; wolne_surowe = popcount(mapa) =
    definicja pmm_pobierz_wolne_ramki() (pmm.cpp). Bit 0 sam nie jest dowodem wlasnosci. None: brak / obciecie map."""
    if not AW.mapy_pmm(mapa, dost):
        return None
    m, d = int.from_bytes(mapa, 'little'), int.from_bytes(dost, 'little')
    zarz, wol = d.bit_count(), (m & d).bit_count()
    return {'zarzadzane': zarz, 'wolne': wol, 'zajete': zarz - wol, 'wolne_surowe': m.bit_count()}


def stan_zakresow(mapa, dost, zak, oczek):
    if zak is None:
        return None
    st = [AW.stan_ramki(mapa, dost, pa) for pa in ramki(zak)]
    if any(x is None for x in st):
        return None
    return all(x == oczek for x in st)


def sprawdz_backing_zywy(k, p, o, slad, vaddr, strony, opis, do_seq):
    """Zywy backing: ostatnia ALOKACJA z tym vaddr PRZED granica punktu (VA slotow bufora grafiki wracaja do puli po
    zwolnieniu), suma stron zakresow == strony, kazda ramka ZAJETA."""
    a = alokacja_dla(slad, vaddr, do_seq)
    if not k.w(a is not None if vaddr else None, f'{p}: ALOKACJA backingu {opis} (vaddr {vaddr:#x}) w sladzie'):
        return None
    zak = slad.zakresy(a)
    k.w(suma_stron(zak) == strony == a['b'] == a['e'] if zak is not None else None,
        f'{p}: zakresy backingu {opis} pokrywaja dokladnie {strony} stron')
    k.w(stan_zakresow(o['mapa'], o['dost'], zak, 'ZAJETA'), f'{p}: ramki backingu {opis} ZAJETE (zarzadzane, '
        'przydzielone) w bitmapie PMM')
    return zak


def sprawdz_zwolnienie(k, p, o, slad, od, do, rid, vaddr, strony, opis):
    """W przedziale seq: ROZSTRZYGNIECIE(rid, vaddr, 1) -> ZWOLNIENIE(vaddr, zakresy == ALOKACJA, wynik 1); ramki WOLNE."""
    rz = [z for z in slad.przedzial(od, do) if z['rodzaj'] == ZD['ROZSTRZYGNIECIE'] and z['a'] == rid and z['b'] == vaddr]
    zw = [z for z in slad.przedzial(od, do) if z['rodzaj'] == ZD['ZWOLNIENIE'] and z['a'] == vaddr]
    if not k.w(len(rz) == 1 and rz[0]['c'] == 1 and rz[0]['d'] == strony if rz else None,
               f'{p}: rozstrzygniecie {opis} (zasob {rid}) jako niedostepnego, {strony} stron'):
        return None
    if not k.w(len(zw) == 1 if zw else None, f'{p}: dokladnie jedno zwolnienie {opis}'):
        return None
    z = zw[0]
    k.w(z['seq'] > rz[0]['seq'], f'{p}: zwolnienie {opis} po rozstrzygnieciu')
    k.w(z['e'] == 1 if z['e'] in (0, 1) else None, f'{p}: zwolnienie {opis} udane (wynik 1, brak odmowy PMM)')
    a = alokacja_dla(slad, vaddr, z['seq'])
    zz, za = slad.zakresy(z), slad.zakresy(a) if a else None
    k.w(zz == za and suma_stron(zz) == strony if (zz is not None and za is not None) else None,
        f'{p}: zakresy zwolnienia {opis} == zakresy jego ALOKACJI (ta sama tozsamosc fizyczna)')
    st = stan_zakresow(o['mapa'], o['dost'], zz, 'WOLNA')
    k.w(st, f'{p}: ramki zwolnione {opis} WOLNE w bitmapie PMM', brak=st is False)
    return zz


def sprawdz_backing_fence(k, p, slad, od, do, typ, rid, opis):
    """Dokladnie jedno polecenie BACKING typ(rid) w przedziale; wynik WYLICZONY == POTWIERDZONA."""
    zs = [z for z in slad.przedzial(od, do) if z['rodzaj'] == ZD['BACKING'] and z['polecenie'] == C[typ] and z['a'] == rid]
    if not zs:
        k.w(None, f'{p}: {typ}({rid}) z fence w sladzie ({opis})')
        return None
    z = zs[-1]
    wy = wynik_wyliczony(z)
    if wy is None:
        k.w(None, f'{p}: {typ}({rid}) z fence: brak zakonczenia (used_len) w sladzie - wynik jadra nie jest dowodem')
    elif wy == 1:
        k.w(True, f'{p}: {typ}({rid}) z fence POTWIERDZONA (echo FLAG_FENCE, fence_id {z["b"]}, OK_NODATA)')
    else:
        # ODRZUCONA = odpowiedz bledu urzadzenia; NIEROZSTRZYGNIETA = brak dowodu zakonczenia (timeout / brak echa);
        # w sesji pozytywnej oba = porazka nieoczekiwana (konwencja FAIL-PREP: ODRZUCONE). Zwolnienie mimo braku
        # potwierdzenia ocenia slad globalny osobno (przedwczesne zwolnienie).
        k.w(False, f'{p}: {typ}({rid}) z fence {WYNIK.get(wy)} - porazka nieoczekiwana w sesji pozytywnej '
                   '(cel niewykazany)')
    return z


def komenda(slad, od, do, typ, rid=None, ok=True):
    return [z for z in slad.przedzial(od, do) if z['rodzaj'] == ZD['KOMENDA'] and z['polecenie'] == C[typ] and
            (rid is None or z['a'] == rid) and (ok is None or z['b'] == (1 if ok else 0))]


# ------------------------------------------------------------------------------------------------ QEMU (surowe QMP)
def urzadzenia_pci(odp):
    """Surowa odpowiedz query-pci -> lista (bus, slot, funkcja, vendor, device, klasa, qdev_id), z urzadzeniami za
    mostkami. None: blad QMP albo format niezgodny ze schematem PciInfo / PciDeviceInfo."""
    if not isinstance(odp, dict) or 'error' in odp or not isinstance(odp.get('return'), list):
        return None
    out = []

    def lista(urz, gl):
        if gl > 8 or not isinstance(urz, list):
            raise TypeError('devices')
        for x in urz:
            out.append((x['bus'], x['slot'], x['function'], x['id']['vendor'], x['id']['device'], x['class_info']['class'],
                        x.get('qdev_id')))
            if x.get('pci_bridge') is not None:
                lista(x['pci_bridge'].get('devices') or [], gl + 1)
    try:
        for b in odp['return']:
            lista(b['devices'], 0)
    except (KeyError, TypeError, AttributeError):
        return None
    if any(not all(isinstance(v, int) for v in x[:6]) for x in out):
        return None
    return out


def nazwy_statusow(st):
    """VirtioDeviceStatus -> (lista nazw VIRTIO_CONFIG_S_*, unknown-statuses) albo None."""
    if not isinstance(st, dict) or not isinstance(st.get('statuses'), list) or \
            not all(isinstance(x, str) for x in st['statuses']):
        return None
    return [x.split(':', 1)[0].strip() for x in st['statuses']], st.get('unknown-statuses', 0)


def dekoduj_qmp(dw, o):
    """Surowe pliki QMP obserwacji: {'polecenie', 'argumenty', 'odpowiedz'} (zapis adaptera). -> slownik."""
    w = {}
    q = o.get('qmp') if isinstance(o.get('qmp'), dict) else {}
    for n in ('query-pci', 'x-query-virtio', 'x-query-virtio-status'):
        b = dw.plik(q[n], f'{o.get("punkt")}/qmp/{n}') if n in q else None
        try:
            x = json.loads(b) if b is not None else None
        except ValueError:
            x = None
        w[n] = x if isinstance(x, dict) and x.get('polecenie') == n and isinstance(x.get('odpowiedz'), dict) else None
    return w


def tozsamosc_vga(k, P, pci, dev, opis):
    """v4: query-pci -> dokladnie jeden kontroler klasy 0x03xx = virtio-vga profilu (1af4:1050, 0x0300, qdev gpu0) pod
    BDF dev (gdy dev podany). -> (bus, slot, funkcja) albo None."""
    pr = PROFILE_GRAFIKI[PROFIL_V4]
    wysw = [x for x in pci if x[5] >> 8 == 0x03]
    gpu = [x for x in wysw if (x[3], x[4]) == (VENDOR_VIRTIO, DEVICE_GPU)]
    inne = [x for x in wysw if (x[3], x[4]) != (VENDOR_VIRTIO, DEVICE_GPU)]
    k.w(not inne, f'{P}: QEMU {opis}: brak dodatkowego kontrolera wyswietlania (standardowy VGA / QXL / inny) '
        f'{[(hex(x[3]), hex(x[4]), hex(x[5])) for x in inne]}')
    k.w(len(gpu) == 1 if gpu else False, f'{P}: QEMU {opis}: dokladnie jedno urzadzenie 1af4:1050 ({len(gpu)})')
    if len(gpu) != 1:
        return None
    g = gpu[0]
    k.w(g[5] == pr['klasa'], f'{P}: QEMU {opis}: klasa PCI {g[5]:#06x} == 0x0300 (profil virtio-vga; 0x0380 = '
        'virtio-gpu-pci, inny profil)')
    k.w(g[6] == pr['qdev'], f'{P}: QEMU {opis}: qdev_id {g[6]!r} == {pr["qdev"]!r} (urzadzenie zatwierdzonego profilu)')
    if dev is not None:
        k.w(g[:3] == (dev['bus'], dev['slot'], dev['func']), f'{P}: QEMU {opis}: BDF == urzadzenie sterownika')
    return g[:3]


def ocen_qmp(k, o, i, dev, profil=PROFIL_V3):
    """Tozsamosc urzadzenia widzianego przez goscia i stan urzadzenia po stronie QEMU w obserwacji i."""
    P, q = PUNKTY[i], o.get('qmp') or {}
    pci = urzadzenia_pci((q.get('query-pci') or {}).get('odpowiedz'))
    if pci is None:
        k.w(None, f'{P}: QEMU query-pci (surowa odpowiedz tej obserwacji)')
    elif profil == PROFIL_V4:
        tozsamosc_vga(k, P, pci, dev, 'query-pci')
    else:
        gpu = [x for x in pci if (x[3], x[4]) == (VENDOR_VIRTIO, DEVICE_GPU)]
        inne = [x for x in pci if x[5] >> 8 == 0x03 and x not in gpu]
        k.w(not inne, f'{P}: QEMU: brak innego kontrolera grafiki klasy 0x03xx (VGA / fallback) {[hex(x[5]) for x in inne]}')
        k.w(len(gpu) == 1 and gpu[0][5] == KLASA_GPU and dev is not None and gpu[0][:3] == (dev['bus'], dev['slot'],
            dev['func']) if (gpu and dev is not None) else (False if not gpu else None),
            f'{P}: QEMU: dokladnie jedno virtio-gpu-pci (1af4:1050, klasa 0x0380) pod BDF urzadzenia sterownika')
    vq = (q.get('x-query-virtio') or {}).get('odpowiedz')
    lst = vq.get('return') if isinstance(vq, dict) and 'error' not in vq else None
    sciezki = [x.get('path') for x in lst if isinstance(x, dict) and x.get('name') == 'virtio-gpu'] if \
        isinstance(lst, list) else None
    k.w(len(sciezki) == 1 if sciezki is not None else None, f'{P}: QEMU x-query-virtio: dokladnie jedno virtio-gpu')
    if profil == PROFIL_V4 and sciezki is not None and len(sciezki) == 1:
        k.w(sciezki[0] == PROFILE_GRAFIKI[PROFIL_V4]['sciezka_virtio'],
            f'{P}: QEMU x-query-virtio: virtio-gpu {sciezki[0]!r} jest urzadzeniem qdev gpu0 (to samo PCI co query-pci)')
    sq = q.get('x-query-virtio-status') or {}
    so = sq.get('odpowiedz')
    st = so.get('return') if isinstance(so, dict) and 'error' not in so else None
    if not isinstance(st, dict) or not sciezki or len(sciezki) != 1:
        k.w(None, f'{P}: QEMU x-query-virtio-status virtio-gpu (surowa odpowiedz)')
        return
    k.w((sq.get('argumenty') or {}).get('path') == sciezki[0] and st.get('name') == 'virtio-gpu' and
        st.get('device-id') == VIRTIO_ID_GPU and st.get('broken') is False,
        f'{P}: QEMU status dotyczy tego virtio-gpu (sciezka z x-query-virtio, device-id 16, nie broken)')
    cechy = ((st.get('host-features') or {}).get('dev-features'))
    k.w(not [c for c in cechy if str(c).split(':', 1)[0].strip() in CECHY_ZAKAZANE] if isinstance(cechy, list) else None,
        f'{P}: QEMU: urzadzenie 2D bez VIRGL i RESOURCE_BLOB (host-features)')
    ns = nazwy_statusow(st.get('status'))
    if ns is None:
        k.w(None, f'{P}: QEMU status urzadzenia (VirtioDeviceStatus)')
        return
    nazwy, nieznane = ns
    k.w(not [x for x in nazwy if x in STATUS_ZLY] and not nieznane, f'{P}: QEMU: status bez FAILED / NEEDS_RESET')
    if i == 5:
        k.w(nazwy == [], f'{P}: QEMU: status urzadzenia 0 po potwierdzonym resecie (informacyjnie o stanie urzadzenia; '
                         'kolejnosc zwolnien wylacznie ze sladu)')
    else:
        k.w('VIRTIO_CONFIG_S_DRIVER_OK' in nazwy, f'{P}: QEMU: status DRIVER_OK (urzadzenie aktywne przez sterownik)')


# ------------------------------------------------------------------------------------------------ punkty
def ocen_punkty(k, obs, qemu=None, profil=PROFIL_V3):
    """obs: lista 7 obserwacji zdekodowanych (punkt, rek, drv, dev, mapa, dost, odmowy, zatrzymane_ramki)."""
    rk = [o['rek'] for o in obs]
    # ciaglosc sladu (tylko dopisywanie) i granice punktow
    for i in range(1, len(rk)):
        a, b = rk[i - 1]['zdarzenia'], rk[i]['zdarzenia']
        k.w(b[:len(a)] == a and rk[i]['zakresy'][:len(rk[i - 1]['zakresy'])] == rk[i - 1]['zakresy'],
            f'{PUNKTY[i]}: slad punktu poprzedniego jest prefiksem (slad tylko dopisywany)')
    gr = []
    for i, o in enumerate(obs):
        r = o['rek']
        pk = [z for z in r['zdarzenia'] if z['rodzaj'] == ZD['PUNKT']]
        k.w(r['p'][G['ETAP']] == i + 1 and len(pk) == i + 1 and pk[-1]['polecenie'] == i and
            pk[-1]['seq'] == r['liczba_zdarzen'], f'{PUNKTY[i]}: rekord w punkcie {i + 1} (etap, granica sladu)')
        k.w(r['przepelnienie_zdarzen'] == 0 and r['przepelnienie_zakresow'] == 0 and r['uzbrojony'] == 1,
            f'{PUNKTY[i]}: slad kompletny (bez przepelnien, uzbrojony)', brak=True)
        k.w(all(z['seq'] == j + 1 for j, z in enumerate(r['zdarzenia'])), f'{PUNKTY[i]}: numeracja seq ciagla')
        gr.append(pk[-1]['seq'] if pk else 0)
        # PMM: zarzadzane = popcount(dostepnosc), wolne = popcount(alokacja AND dostepnosc), zajete = roznica;
        # wolne ⊆ zarzadzane; licznik jadra == popcount(alokacja) (definicja pmm.cpp)
        lp = liczniki_pmm(o['mapa'], o['dost'])
        k.w(lp['wolne_surowe'] == lp['wolne'] if lp else None,
            f'{PUNKTY[i]}: bitmapy PMM pelne, wolne ⊆ zarzadzane (popcount(alokacja) == popcount(alokacja AND '
            f'dostepnosc){"; zarzadzane %d, wolne %d, zajete %d" % (lp["zarzadzane"], lp["wolne"], lp["zajete"]) if lp else ""})')
        k.w(r['p'][G['WOLNE0'] + i] == lp['wolne_surowe'] if lp else None,
            f'{PUNKTY[i]}: pmm_pobierz_wolne_ramki() jadra == popcount(mapa_bitowa) (licznik wolnych, nie zarzadzanych)')
        k.w(o['odmowy'] == obs[0]['odmowy'] and o['zatrzymane_ramki'] == obs[0]['zatrzymane_ramki']
            if None not in (o['odmowy'], obs[0]['odmowy']) else None,
            f'{PUNKTY[i]}: g_odmowy_sanityzacji i g_zatrzymane_ramki bez zmian (niezwiazany PMM spojny)')
        k.w(True if o['drv'] is not None else None, f'{PUNKTY[i]}: g_gpu_drivers[0] zdekodowany')
    if any(o['drv'] is None for o in obs):
        return   # brak danych sterownika: NIEKOMPLETNE (bez ocen punktowych na pustych danych)
    slad = Slad(rk[-1])
    ocen_slad_globalny(k, slad)
    ocen_odpowiedzi(k, slad, rk[-1]['p'])
    D = [o['drv'] or {} for o in obs]
    p0 = obs[0]['rek']['p']

    # ---------------------------------------------------------------- G0
    P, d, o = PUNKTY[0], D[0], obs[0]
    dev = o.get('dev')
    k.w(p0[G['DRV']] == o['drv_va'], f'{P}: rekord G_DRV == adres g_gpu_drivers[0]')
    k.w(d.get('dev') == p0[G['DEV']] != 0, f'{P}: drv->dev == rekord G_DEV')
    k.w(dev is not None and (dev['pci_vendor_id'], dev['pci_device_id']) == (VENDOR_VIRTIO, DEVICE_GPU) if dev else None,
        f'{P}: g_virtio_devices[dev] = 1af4:1050 (virtio-gpu, transport modern)')
    bdf = (dev['bus'] << 16 | dev['slot'] << 8 | dev['func']) if dev else None
    k.w(bdf == p0[G['BDF']] if dev else None, f'{P}: BDF urzadzenia == rekord G_BDF')
    for j, oj in enumerate(obs):
        ocen_qmp(k, oj, j, dev, profil)
    k.w(p0[G['PREZENTACJA']] == W_PRAWDA and p0[G['W_WZORZEC_G0']] == W_PRAWDA and p0[G['HPET']] == W_PRAWDA,
        f'{P}: publikacja dozwolona, wzorzec G0 opublikowany, HPET')
    fbp = -(-d.get('fb_width', 0) * d.get('fb_height', 0) * 4 // 4096)
    k.w(d.get('initialized') == 1 and d.get('has_error') == 0 and d.get('resource_id') == ZASOB_FB0 and
        d.get('fb_vaddr', 0) != 0 and d.get('fb_pages') == fbp > 0 and d.get('scanout_set') == 1 and
        d.get('initial_scanout_pending') == 0 and d.get('old_resource_id') == 0 and d.get('backing_zatrzymanych') == 0
        and not d.get('rekordy') and d.get('backing_licznik_zatrzymane') == 0 and d.get('backing_licznik_odmowy') == 0,
        f'{P}: slot: zainicjalizowany, zasob 1 opublikowany, brak rekordow / zatrzyman / odmow')
    g0 = gr[0]
    cr = komenda(slad, 0, g0, 'CREATE_2D', ZASOB_FB0)
    att = sprawdz_backing_fence(k, P, slad, 0, g0, 'ATTACH', ZASOB_FB0, 'bufor ramki')
    tr = komenda(slad, 0, g0, 'TRANSFER', ZASOB_FB0)
    ss = komenda(slad, 0, g0, 'SET_SCANOUT', ZASOB_FB0)
    fl = komenda(slad, 0, g0, 'FLUSH', ZASOB_FB0)
    rect = (d.get('fb_width', 0) << 32) | d.get('fb_height', 0)
    k.w(bool(cr and att and tr and ss and fl) and cr[0]['seq'] < att['seq'] < tr[0]['seq'] < ss[0]['seq'] < fl[0]['seq']
        and ss[0]['d'] == rect if (cr and att and tr and ss and fl) else None,
        f'{P}: CREATE_2D(1) -> ATTACH(1) -> TRANSFER(1) -> SET_SCANOUT(1, w x h) -> FLUSH(1)')
    zfb0 = sprawdz_backing_zywy(k, P, o, slad, d.get('fb_vaddr', 0), d.get('fb_pages'), 'bufora ramki 1', gr[0])
    zk0 = sprawdz_backing_zywy(k, P, o, slad, d.get('cursor_vaddr', 0), STRONY_KURSORA, 'kursora 3', gr[0])
    if zfb0 and zk0:
        k.w(not set(ramki(zfb0)) & set(ramki(zk0)), f'{P}: backingi bufora i kursora rozlaczne')

    # ---------------------------------------------------------------- G1
    P, d, o = PUNKTY[1], D[1], obs[1]
    p1 = obs[1]['rek']['p']
    k.w(p1[G['W_KURSOR_KSZTALT']] == W_PRAWDA and p1[G['W_KURSOR_RUCH']] == W_PRAWDA, f'{P}: ksztalt i ruch kursora')
    k.w(d.get('cursor_resource_id') == ZASOB_KURSOR and d.get('cursor_vaddr') == D[0].get('cursor_vaddr') != 0 and
        d.get('cursor_pages') == STRONY_KURSORA and d.get('cursor_ready') == 1 and d.get('cursor_visible') == 1,
        f'{P}: zasob kursora 3 (4 strony) gotowy i widoczny, ten sam backing co G0')
    k.w(sprawdz_backing_fence(k, P, slad, 0, g0, 'ATTACH', ZASOB_KURSOR, 'kursor') is not None and
        bool(komenda(slad, 0, g0, 'CREATE_2D', ZASOB_KURSOR)), f'{P}: CREATE_2D(3) i ATTACH(3) z fence przed G0')
    ku = [z for z in slad.przedzial(g0, gr[1]) if z['rodzaj'] == ZD['KURSOR']]
    k.w(any(z['polecenie'] == C['UPDATE_CURSOR'] and z['a'] == ZASOB_KURSOR and z['b'] == 1 for z in ku) and
        any(z['polecenie'] == C['MOVE_CURSOR'] and z['b'] == 1 for z in ku) if ku else None,
        f'{P}: UPDATE_CURSOR(3) i MOVE_CURSOR zwrocone przez cursorq')
    lz = ('backing_licznik_zatrzymane', 'backing_licznik_zwolnione', 'backing_licznik_odmowy', 'backing_fence_id')
    k.w(all(d.get(x) == D[0].get(x) for x in lz), f'{P}: liczniki backingu i fence bez zmian (cursorq nie potwierdza)')
    k.w(not [z for z in slad.przedzial(g0, gr[1]) if z['rodzaj'] in (ZD['ZWOLNIENIE'], ZD['ROZSTRZYGNIECIE'])],
        f'{P}: brak rozstrzygniec i zwolnien')
    sprawdz_backing_zywy(k, P, o, slad, d.get('cursor_vaddr', 0), STRONY_KURSORA, 'kursora 3', gr[1])

    # ---------------------------------------------------------------- G2
    P, d, o = PUNKTY[2], D[2], obs[2]
    p2 = obs[2]['rek']['p']
    k.w(p2[G['W_SETUP_G2']] == W_PRAWDA and p2[G['W_WZORZEC_G2']] == W_PRAWDA, f'{P}: setup 1024x768 i publikacja')
    k.w(d.get('resource_id') == ZASOB_FB1 and (d.get('fb_width'), d.get('fb_height')) == (1024, 768) and
        d.get('fb_pages') == 768 and d.get('old_resource_id') == ZASOB_FB0 and d.get('old_fb_vaddr') ==
        D[0].get('fb_vaddr') and d.get('old_fb_pages') == D[0].get('fb_pages') and d.get('scanout_set') == 1 and
        d.get('initial_scanout_pending') == 0 and not d.get('rekordy') and
        d.get('backing_licznik_zwolnione') == D[1].get('backing_licznik_zwolnione'),
        f'{P}: zasob 2 1024x768 opublikowany, stary zasob 1 (ten sam backing co G0) w old_*, brak zwolnien')
    g1, g2 = gr[1], gr[2]
    att2 = sprawdz_backing_fence(k, P, slad, g1, g2, 'ATTACH', ZASOB_FB1, 'nowy bufor')
    ss2 = komenda(slad, g1, g2, 'SET_SCANOUT', ZASOB_FB1)
    k.w(bool(komenda(slad, g1, g2, 'CREATE_2D', ZASOB_FB1)) and att2 is not None and bool(ss2) and
        ss2[0]['seq'] > att2['seq'] and ss2[0]['d'] == (1024 << 32 | 768) if (att2 and ss2) else None,
        f'{P}: CREATE_2D(2) -> ATTACH(2) -> SET_SCANOUT(2, 1024x768)')
    k.w(not [z for z in slad.przedzial(g1, g2) if z['rodzaj'] in (ZD['ZWOLNIENIE'], ZD['ROZSTRZYGNIECIE'])
             or (z['rodzaj'] in (ZD['BACKING'], ZD['KOMENDA']) and z['polecenie'] in (C['DETACH'], C['UNREF']))],
        f'{P}: brak DETACH/UNREF/zwolnien starego zasobu przed potwierdzeniem (backing zachowany, gdy dostepny)')
    zstary = sprawdz_backing_zywy(k, P, o, slad, D[0].get('fb_vaddr', 0), D[0].get('fb_pages'), 'starego zasobu 1', gr[2])
    znowy = sprawdz_backing_zywy(k, P, o, slad, d.get('fb_vaddr', 0), 768, 'nowego zasobu 2', gr[2])
    if zstary and znowy:
        k.w(not set(ramki(zstary)) & set(ramki(znowy)), f'{P}: backingi starego i nowego zasobu rozlaczne')

    # ---------------------------------------------------------------- G3 (OBOWIAZKOWY)
    P, d, o = PUNKTY[3], D[3], obs[3]
    g3 = gr[3]
    k.w(d.get('old_resource_id') == 0 and d.get('old_fb_vaddr') == 0 and d.get('resource_id') == ZASOB_FB1 and
        d.get('fb_vaddr') == D[2].get('fb_vaddr') and not d.get('rekordy') and d.get('has_error') == 0 and
        d.get('backing_licznik_zwolnione') == D[2].get('backing_licznik_zwolnione', -9) + 1 and
        d.get('backing_licznik_zatrzymane') == D[2].get('backing_licznik_zatrzymane') and
        d.get('backing_licznik_odmowy') == D[2].get('backing_licznik_odmowy') and
        d.get('backing_fence_id') == D[2].get('backing_fence_id', -9) + 1,
        f'{P}: old_* wyczyszczone, zasob 2 aktywny, zwolnienia +1, fence +1, brak rekordow i odmow')
    det = sprawdz_backing_fence(k, P, slad, g2, g3, 'DETACH', ZASOB_FB0, 'stary zasob')
    if det is not None and wynik_wyliczony(det) not in (1, None):   # v3: brak dowodu zakonczenia nie ocenia retencji
        # informacyjnie: czy sterownik POPRAWNIE zatrzymal backing (GPU-SAFE) mimo braku potwierdzenia
        zat = [r for r in d.get('rekordy') or [] if r['resource_id'] == ZASOB_FB0 and r['vaddr'] == D[0].get('fb_vaddr')]
        k.w(len(zat) == 1 and zat[0]['stan'] == 'DOSTEP_MOZLIWY' and not [z for z in slad.przedzial(g2, g3) if
            z['rodzaj'] == ZD['ZWOLNIENIE'] and z['a'] == D[0].get('fb_vaddr')],
            f'{P}: przy braku potwierdzenia backing zasobu 1 zatrzymany jako DOSTEP_MOZLIWY (bez zwolnienia)')
    if det is not None:
        k.w(det['b'] == d.get('backing_fence_id'), f'{P}: fence_id DETACH == backing_fence_id sterownika')
    un = komenda(slad, g2, g3, 'UNREF', ZASOB_FB0, ok=None)
    k.w(bool(un) and det is not None and un[0]['seq'] > det['seq'] if (un and det) else None, f'{P}: UNREF(1) po DETACH')
    zz = sprawdz_zwolnienie(k, P, o, slad, g2, g3, ZASOB_FB0, D[0].get('fb_vaddr', 0), D[0].get('fb_pages'),
                            'starego zasobu 1')
    if zz is not None and det is not None:
        rz = pierwsze(slad.przedzial(g2, g3), rodzaj=ZD['ROZSTRZYGNIECIE'], a=ZASOB_FB0)
        k.w(rz is not None and rz['seq'] > det['seq'], f'{P}: rozstrzygniecie po potwierdzonym DETACH')
    zyw = sprawdz_backing_zywy(k, P, o, slad, d.get('fb_vaddr', 0), 768, 'zasobu 2', gr[3])
    if zz and zyw:
        k.w(not set(ramki(zz)) & set(ramki(zyw)), f'{P}: zadna ramka zwolniona nie nalezy do zywego backingu')
    k.w(len([z for z in slad.przedzial(g2, g3) if z['rodzaj'] == ZD['ZWOLNIENIE']]) == 1, f'{P}: dokladnie jedno zwolnienie')

    # ---------------------------------------------------------------- WZ
    P, d, o = PUNKTY[4], D[4], obs[4]
    p4 = obs[4]['rek']['p']
    g4 = gr[4]
    k.w(p4[G['W_SETUP_WZ']] == W_PRAWDA and p4[G['W_WYCOFANIE']] == W_PRAWDA, f'{P}: przygotowanie i wycofanie udane')
    k.w(d.get('resource_id') == ZASOB_FB1 and d.get('fb_vaddr') == D[2].get('fb_vaddr') and
        (d.get('fb_width'), d.get('fb_height')) == (1024, 768) and d.get('scanout_set') == 1 and
        d.get('initial_scanout_pending') == 0 and d.get('old_resource_id') == 0 and not d.get('rekordy') and
        d.get('backing_licznik_zwolnione') == D[3].get('backing_licznik_zwolnione', -9) + 1,
        f'{P}: zasob 2 (1024x768) aktywny i opublikowany, zwolnienia +1, brak rekordow')
    cr1 = komenda(slad, g3, g4, 'CREATE_2D', ZASOB_FB0)
    att1 = sprawdz_backing_fence(k, P, slad, g3, g4, 'ATTACH', ZASOB_FB0, 'przygotowany tryb')
    det1 = sprawdz_backing_fence(k, P, slad, g3, g4, 'DETACH', ZASOB_FB0, 'przygotowany tryb')
    k.w(bool(cr1) and att1 is not None and det1 is not None and cr1[0]['seq'] < att1['seq'] < det1['seq']
        if (cr1 and att1 and det1) else None, f'{P}: CREATE_2D(1) -> ATTACH(1) -> DETACH(1)')
    k.w(not [z for z in slad.przedzial(g3, g4) if z['rodzaj'] == ZD['KOMENDA'] and z['polecenie'] == C['SET_SCANOUT']],
        f'{P}: brak SET_SCANOUT (scanout nie opuscil zasobu 2)')
    ost = [z for z in slad.przedzial(0, g4) if z['rodzaj'] == ZD['KOMENDA'] and z['polecenie'] == C['SET_SCANOUT'] and z['b'] == 1]
    k.w(ost[-1]['a'] == ZASOB_FB1 if ost else None, f'{P}: ostatni udany SET_SCANOUT = zasob 2 (poprzedni scanout)')
    nowe = [z for z in slad.przedzial(g3, g4) if z['rodzaj'] == ZD['ALOKACJA']]
    if k.w(len(nowe) == 1 if nowe else None, f'{P}: jedna ALOKACJA przygotowanego trybu'):
        sprawdz_zwolnienie(k, P, o, slad, g3, g4, ZASOB_FB0, nowe[0]['a'], -(-800 * 600 * 4 // 4096), 'przygotowanego trybu')
    sprawdz_backing_zywy(k, P, o, slad, d.get('fb_vaddr', 0), 768, 'zasobu 2', gr[4])

    # ---------------------------------------------------------------- G5 (OBOWIAZKOWY)
    P, d, o = PUNKTY[5], D[5], obs[5]
    p5 = obs[5]['rek']['p']
    g5 = gr[5]
    k.w(p5[G['W_RESET']] == W_PRAWDA, f'{P}: virtio_gpu_reset zwrocil true')
    k.w(d.get('initialized') == 0 and d.get('has_error') == 0 and d.get('dev') == 0 and d.get('fb_vaddr') == 0 and
        d.get('cursor_vaddr') == 0 and d.get('old_fb_vaddr') == 0 and d.get('resource_id') == 0 and
        d.get('backing_zatrzymanych') == 0 and not d.get('rekordy') and d.get('backing_licznik_odmowy') == 0 and
        d.get('backing_licznik_zatrzymane') == 0 and
        d.get('backing_licznik_zwolnione') == D[4].get('backing_licznik_zwolnione', -9) + 2,
        f'{P}: slot zwolniony (dev 0, brak backingow i rekordow), zwolnienia +2, odmowy 0')
    zr = [z for z in slad.przedzial(g4, g5) if z['rodzaj'] == ZD['RESET_ZADANIE']]
    zp = [z for z in slad.przedzial(g4, g5) if z['rodzaj'] == ZD['RESET_POTWIERDZONY']]
    zn = [z for z in slad.przedzial(g4, g5) if z['rodzaj'] == ZD['RESET_NIEPOTWIERDZONY']]
    k.w(not zn, f'{P}: brak RESET_NIEPOTWIERDZONY (reset niepotwierdzony = porazka nieoczekiwana w sesji pozytywnej)')
    if k.w(len(zr) == 1 and len(zp) == 1 and zr[0]['seq'] < zp[0]['seq'] and zr[0]['a'] == p0[G['DEV']]
           if (zr and zp) else None, f'{P}: zadanie resetu (status 0) urzadzenia G_DEV, potem potwierdzajacy odczyt 0'):
        przed = [z for z in slad.przedzial(g4, zp[0]['seq']) if z['rodzaj'] in (ZD['ZWOLNIENIE'], ZD['ROZSTRZYGNIECIE'])]
        k.w(not przed, f'{P}: zadne rozstrzygniecie / zwolnienie przed potwierdzeniem resetu')
        zk5 = sprawdz_zwolnienie(k, P, o, slad, zp[0]['seq'], g5, ZASOB_KURSOR, D[4].get('cursor_vaddr', 0),
                                 STRONY_KURSORA, 'kursora 3')
        zf5 = sprawdz_zwolnienie(k, P, o, slad, zp[0]['seq'], g5, ZASOB_FB1, D[4].get('fb_vaddr', 0), 768, 'bufora 2')
        _ = (zk5, zf5)
    k.w(len([z for z in slad.przedzial(g4, g5) if z['rodzaj'] == ZD['ZWOLNIENIE']]) == 2, f'{P}: dokladnie dwa zwolnienia')
    # v3: RZECZYWISTY status z odczytu decydujacego (nie stala haka)
    if zp:
        z = zp[0]
        if k.w(True if z['e'] == 1 else (None if z['e'] == 0 else False),
               f'{P}: RESET_POTWIERDZONY niesie rzeczywista wartosc odczytu statusu, ktory sterowal decyzja (e = 1)'):
            k.w(z['a'] == 0, f'{P}: rzeczywisty status potwierdzajacy == 0 (odczytany {z["a"]:#x}; niezerowy nie '
                'autoryzuje zwolnienia DMA)')
            k.w(z['c'] >= 1 and z['c'] == p5[G['RESET_ODCZYTY']] and p5[G['RESET_OSTATNI']] == z['a'] and
                bool(zr) and zr[0]['b'] == 0,
                f'{P}: potwierdzenie = ostatni odczyt petli (numer {z["c"]} == odczytow {p5[G["RESET_ODCZYTY"]]}, wartosc '
                f'== ostatnia {p5[G["RESET_OSTATNI"]]:#x}); zadanie zapisalo status 0 (brak sprzecznosci)')
    else:
        k.w(None, f'{P}: rzeczywisty status potwierdzenia resetu')

    # ---------------------------------------------------------------- G5R
    P, d, o = PUNKTY[6], D[6], obs[6]
    p6 = obs[6]['rek']['p']
    g6 = gr[6]
    k.w(p6[G['W_REINIT']] == W_PRAWDA, f'{P}: virtio_gpu_init po resecie')
    k.w(d.get('initialized') == 1 and d.get('dev') == p0[G['DEV']] and d.get('has_error') == 0 and
        d.get('resource_id') == ZASOB_FB0 and d.get('fb_vaddr', 0) != 0 and d.get('cursor_resource_id') == ZASOB_KURSOR
        and d.get('cursor_vaddr', 0) != 0 and not d.get('rekordy') and d.get('backing_licznik_zwolnione') == 0 and
        d.get('backing_fence_id') == 2, f'{P}: slot ponownie zainicjalizowany (ten sam dev, liczniki od zera, fence 2)')
    k.w(sprawdz_backing_fence(k, P, slad, g5, g6, 'ATTACH', ZASOB_KURSOR, 'kursor') is not None and
        sprawdz_backing_fence(k, P, slad, g5, g6, 'ATTACH', ZASOB_FB0, 'bufor') is not None,
        f'{P}: ATTACH(3) i ATTACH(1) z fence po resecie')
    sprawdz_backing_zywy(k, P, o, slad, d.get('fb_vaddr', 0), d.get('fb_pages'), 'bufora 1 (po reinit)', gr[6])
    sprawdz_backing_zywy(k, P, o, slad, d.get('cursor_vaddr', 0), STRONY_KURSORA, 'kursora 3 (po reinit)', gr[6])


# ------------------------------------------------------------------------------------------------ kontrakt i decyzja
def kontrakt_projekt(toz, toz_sha, uklad, profil=PROFIL_V3, wersja=None):
    if profil == PROFIL_V4 and wersja == POLITYKA_V5:
        kg = kontrakt_projekt(toz, toz_sha, uklad, PROFIL_V4)
        kg.update(polityka=POLITYKA_V5, polityka_sha256=AW.sha256_json(polityka(POLITYKA_V5)), adapter_wersja=ADAPTER_V5)
        return kg
    if wersja not in (None, POLITYKA, POLITYKA_V4) or (wersja == POLITYKA_V4 and profil != PROFIL_V4) or \
            (wersja == POLITYKA and profil != PROFIL_V3):
        raise ValueError(f'polityka {wersja!r} / profil {profil!r}')
    if profil == PROFIL_V4:
        kg = kontrakt_projekt(toz, toz_sha, uklad)
        kg.update(polityka=POLITYKA_V4, polityka_sha256=AW.sha256_json(polityka(POLITYKA_V4)), profil_grafiki=PROFIL_V4,
                  adapter='sesja_gpu_6s5a.py', adapter_wersja=PROFILE_GRAFIKI[PROFIL_V4]['adapter'])
        return kg
    if profil != PROFIL_V3:
        raise ValueError(f'profil {profil!r}')
    return {'format': FORMAT_KONTRAKTU, 'wersja': 1, 'polityka': POLITYKA, 'status': 'PROJEKT',
            'scenariusz': 'GPU1', 'kod_scenariusza': KOD_GPU1, 'sesja': toz.get('sesja'), 'punkty': PUNKTY,
            'artefakt': ARTEFAKT, 'wersja_rekordu': WERSJA, 'rozmiar_rekordu': ROZMIAR_REKORDU,
            'tozsamosc_sha256': toz_sha, 'uklad_sha256': uklad.get('uklad_sha256'), 'elf_sha256': uklad.get('elf_sha256'),
            'polityka_sha256': AW.sha256_json(polityka()), 'narzedzia_commit': None,
            'uwaga': 'PROJEKT - nie wolno finalizowac wzgledem niezatwierdzonych narzedzi; decyzja = ZABLOKOWANE'}


def bledy_kontraktu(kg):
    if not isinstance(kg, dict) or kg.get('format') != FORMAT_KONTRAKTU or kg.get('wersja') != 1:
        return ['kontrakt: format / wersja']
    b = []
    if kg.get('polityka') not in (POLITYKA, POLITYKA_V4, POLITYKA_V5) or \
            kg.get('polityka_sha256') != AW.sha256_json(polityka(kg.get('polityka'))):
        b.append('kontrakt: polityka / skrot polityki')
    pr = profil_kontraktu(kg)
    if pr is None:
        b.append('kontrakt: profil grafiki niezgodny z wersja polityki (v3: virtio-gpu-pci; v4: virtio-vga)')
    elif pr == PROFIL_V4 and kg.get('adapter_wersja') != adapter_kontraktu(kg):
        b.append(f'kontrakt: adapter_wersja != {adapter_kontraktu(kg)} ({kg.get("polityka")}, profil virtio-vga)')
    if kg.get('polityka') == POLITYKA_V4 and kg.get('status') == 'ZATWIERDZONY':
        b.append('kontrakt: polityka v4 zastapiona przez v5 przed wykonaniem (B-1 / B-2) - kontrakt wykonawczy wymaga '
                 'POLITYKA_GPU_NATYWNA_6S5A_v5')
    if kg.get('scenariusz') != 'GPU1' or kg.get('kod_scenariusza') != KOD_GPU1 or kg.get('punkty') != PUNKTY:
        b.append('kontrakt: scenariusz / punkty')
    if (kg.get('artefakt'), kg.get('wersja_rekordu'), kg.get('rozmiar_rekordu')) != (ARTEFAKT, WERSJA, ROZMIAR_REKORDU):
        b.append(f'kontrakt: artefakt / wersja rekordu diagnostycznego (wymagane {ARTEFAKT}, wersja {WERSJA})')
    if not re.fullmatch(SESJA_RE, str(kg.get('sesja'))):
        b.append('kontrakt: sesja')
    for n in ('tozsamosc_sha256', 'uklad_sha256', 'elf_sha256'):
        if not re.fullmatch(r'[0-9a-f]{64}', str(kg.get(n))):
            b.append(f'kontrakt: {n}')
    return b


def wynik_decyzji(decyzja, kg, odrzucenia=(), braki=(), spelnione=(), blokady=(), tryb=None):
    zaufany = isinstance(kg, dict) and not bledy_kontraktu(kg)
    return {'format': FORMAT_DECYZJI, 'polityka': kg['polityka'] if zaufany else POLITYKA,
            'sesja': kg['sesja'] if zaufany else None, 'tryb': tryb,
            'natywna': decyzja == 'AKCEPTACJA-NATYWNA',
            'decyzja': decyzja, 'kod': KODY_DECYZJI[decyzja], 'blokady': list(blokady), 'odrzucenia': list(odrzucenia),
            'braki': list(braki), 'spelnione': list(spelnione),
            'obowiazkowe': {w: True if decyzja in ('AKCEPTACJA-NATYWNA', 'AKCEPTACJA-TESTOWA') else
                            (False if any(x.startswith((f'{p}:', f'{p}/')) for x in list(odrzucenia) + list(braki)) else None)
                            for w, p in (('G3', PUNKTY[3]), ('G5', PUNKTY[5]))},
            'uwaga': 'NO SUCCESS FROM ABSENCE OF PANIC; FENCE IS NOT A GLOBAL DMA BARRIER; DEVICE STATUS 0 IS NOT '
                     'EXPLICIT DMA STOP; QEMU ONLY, NO IOMMU, NO REAL HARDWARE CLAIM'}


class Dowody(AW.Dowody):
    """Dossier sesji GPU (ten sam mechanizm plikow ze skrotami co awaryjne_6s5a.Dowody, inny format)."""
    def __init__(self, kat):   # noqa: D401 - nadpisanie formatu
        self.kat = pathlib.Path(kat)
        self.braki, self.d, self.com1 = [], None, None
        try:
            self.d = json.loads((self.kat / 'dowody.json').read_text())
        except (OSError, ValueError) as e:
            self.braki.append(f'dowody.json: {e}')
            return
        if not isinstance(self.d, dict) or self.d.get('format') != FORMAT_DOWODOW or self.d.get('wersja') != WERSJA_DOWODOW:
            self.braki.append('dowody.json: format / wersja')
            self.d = None
            return
        c = self.plik(self.d.get('com1') or {}, 'com1')
        self.com1 = c.decode('utf-8', 'replace') if c is not None else None


ZAKAZANE = (r'\[6S5A-G\] SCENARIUSZ BLAD', r'\[6S5A-F\]', r'\[6S5A-KVM\]', r'\[6S5A-R', r'\[KERNEL-PANIC\]',
            r'GPU-SAFE: (odmowa|backing zatrzymany|nowy bufor ramki zablokowany|brak miejsca|odpowiedz bez dowodu)',
            r'Reset sprzetu niepotwierdzony', r'\[VIRTIO-GPU-RECOVERY\]', r'\[VIRTIO-GPU\] BLAD')


def com1_sekwencja(k, com1):
    if com1 is None:
        k.w(None, 'COM1')
        return
    ls = AW.linie(com1)
    wz = [r'^\[6S5A-G\] SONDA virtio_gpu=1$', r'^\[6S5A-G\] SCENARIUSZ START GPU1$']
    for p in PUNKTY:
        e = re.escape(p)
        wz += [rf'^\[6S5A-G\] PUNKT {e} STAN ', rf'^\[6S5A-G\] PUNKT {e} OKNO ms=4000$', rf'^\[6S5A-G\] PUNKT {e} KONIEC-OKNA ']
    wz.append(r'^\[6S5A-G\] SCENARIUSZ ZAKONCZONY$')
    AW.sekwencja(k.oc, ls, wz, 'COM1 GPU1')
    for z in ZAKAZANE:
        k.w(re.search(z, com1) is None, f'COM1 bez {z!r} (porazka / inny scenariusz / inny artefakt)')


def dekoduj_obserwacje(k, dw, o, uklad):
    gu = uklad['gpu']
    pola, sym, rozm = gu['pola'], gu['symbole'], gu['rozmiary']
    pam = {}
    for n in ('g_diag6s5ag_dowod', 'g_gpu_drivers', 'g_virtio_devices', 'mapa_bitowa', 'mapa_dostepnosci',
              'g_odmowy_sanityzacji', 'g_zatrzymane_ramki'):
        opis = (o.get('pamiec') or {}).get(n)
        b = dw.plik(opis, f'{o.get("punkt")}/{n}') if opis is not None else None
        if n == 'g_diag6s5ag_dowod' and b is not None and wersja_rekordu(b) not in (None, (MAGIA, WERSJA)):
            k.w(False, f'{o.get("punkt")}: {rekord(b)}')
            return None
        if b is not None and len(b) != rozm.get(n):
            dw.braki.append(f'{o.get("punkt")}/{n}: dlugosc {len(b)} != rozmiar symbolu {rozm.get(n)}')
            b = None
        pam[n] = b
    r = rekord(pam['g_diag6s5ag_dowod'])
    if isinstance(r, str):
        k.w(False if isinstance(r, RekordNiezgodny) else None, f'{o.get("punkt")}: {r}')
        return None
    if r['scenariusz'] != KOD_GPU1:
        k.w(False, f'{o.get("punkt")}: rekord scenariusza {r["scenariusz"]} != GPU1 (artefakt innego scenariusza)')
        return None
    drv = sterownik(pam['g_gpu_drivers'], pola) if pam['g_gpu_drivers'] is not None else None
    dev = None
    if drv and pam['g_virtio_devices'] is not None:
        dev = urzadzenie(pam['g_virtio_devices'], pola, drv['dev'], int(sym['g_virtio_devices'], 16))
    u = lambda n: int.from_bytes(pam[n], 'little') if pam[n] is not None else None  # noqa: E731
    return {'punkt': o.get('punkt'), 'rek': r, 'drv': drv, 'dev': dev, 'drv_va': int(sym['g_gpu_drivers'], 16),
            'qmp': dekoduj_qmp(dw, o),
            'mapa': pam['mapa_bitowa'], 'dost': pam['mapa_dostepnosci'], 'odmowy': u('g_odmowy_sanityzacji'),
            'zatrzymane_ramki': u('g_zatrzymane_ramki')}


BLEDY_STRUKTURY = AW.BLEDY_STRUKTURY + (M.BladMigawki,)


def rejestry_stanu(surowe):
    """RFL i CS ze scislego parsera sesja_kvm3_6s5a (kazde pole dokladnie raz). None: nieczytelne."""
    import sesja_kvm3_6s5a as S
    try:
        return S.parsuj_rejestry_scisle(surowe)
    except S.BladPunktu:
        return None


def migawka_obserwacji(k, dw, o, P):
    """Migawka TEJ obserwacji: prosta nazwa katalogu w dossier, manifest == skrot zapisany przy przechwyceniu."""
    n = o.get('migawka')
    if not isinstance(n, str) or not re.fullmatch(RE_MIGAWKA, n):
        k.w(None, f'{P}: migawka tej obserwacji (nazwa katalogu)')
        return None
    p = dw.kat / n
    if p.is_symlink() or not p.is_dir() or (p / 'manifest.json').is_symlink():
        k.w(None, f'{P}: migawka {n} (katalog)')
        return None
    try:
        if AW.sha256_bajtow((p / 'manifest.json').read_bytes()) != o.get('migawka_manifest_sha256'):
            k.w(False, f'{P}: manifest migawki != skrot zapisany przy przechwyceniu (podmiana)')
            return None
        return M.wczytaj_migawke(p)
    except (OSError, M.BladMigawki) as e:
        k.w(None, f'{P}: migawka {n} nieczytelna ({e})')
        return None


def ocen_kontekst(k, dw, o, i, e, elf_sciezka, sesja):
    """V6-OBS-R / FAIL-AUD-R dla obserwacji i: stan zatrzymania z surowych odpowiedzi, IF=0, CPL=0, sciezka A / B
    (kontekst_v6_6s5a.ocen_punkt), stos wymagany (K5 takze dla A), migawka tej obserwacji (K4)."""
    P = PUNKTY[i]
    s1, s2, st1, st2 = (o.get(x) for x in ('rejestry_surowe', 'rejestry_surowe_po', 'status_po_stop', 'status_po'))
    if None in (s1, s2, st1, st2):
        k.w(None, f'{P}: surowe rejestry i query-status przed / po przechwyceniu')
    else:
        k.w(isinstance(s1, str) and bool(s1) and s1 == s2 and all(isinstance(x, dict) and x.get('running') is False and
            x.get('status') == 'paused' for x in (st1, st2)),
            f'{P}: VM wstrzymana i nieruchoma (surowe query-status paused, rejestry przed == po)')
    rs = rejestry_stanu(s1)
    k.w((not rs['RFL'] >> 9 & 1) and rs['CS'] & 3 == 0 if rs else None, f'{P}: IF=0 i CPL=0 w surowych rejestrach')
    k.w(o.get('numer') == i, f'{P}: numer obserwacji == pozycja w kontrakcie')
    opis = o.get('stos')
    if not isinstance(opis, dict):
        k.w(None, f'{P}: ograniczony zrzut stosu tej obserwacji (wymagany dla kazdego punktu)')
        return
    sb = dw.plik(opis, f'{P}/stos')
    m = migawka_obserwacji(k, dw, o, P)
    if e is None or elf_sciezka is None:
        k.w(None, f'{P}: ELF artefaktu (okno audytu, CFI) - kontekst nieweryfikowalny')
        return
    pk = {'punkt': P, 'numer': i, 'rejestry_surowe': s1, 'rejestry': o.get('rejestry'), 'stos': opis}
    try:
        w, ok, dk = KX.ocen_punkt(pk, sb, m, e, elf_sciezka, sesja)
    except BLEDY_STRUKTURY as ex:
        w, ok, dk = None, f'struktura ({type(ex).__name__}: {ex})', {}
    k.w(w, f'{P}: kontekst obserwacji {dk.get("sciezka") or "?"} ({ok})')


def ocen_wykonanie(k, kg, d, wyk):
    """Tryb natywny: dowody RZECZYWISTEJ procedury wykonania (model zaufania: lokalna przestrzen nazw wlasciciela,
    jedynym zapisujacym jest procedura; brak podpisu kryptograficznego). wyk: {'przestrzen': NS}."""
    s = kg['sesja']
    ns = pathlib.Path((wyk or {}).get('przestrzen') or '/nieistniejacy')
    if not ns.is_dir() or ns.is_symlink():
        k.w(None, 'wykonanie: przestrzen nazw procedury')
        return
    w = d.get('wykonanie') if isinstance(d.get('wykonanie'), dict) else {}
    nonce = w.get('nonce')
    k.w(isinstance(nonce, str) and re.fullmatch(RE_NONCE, nonce) is not None and w.get('sesja') == s if w else None,
        'wykonanie: nonce procedury w dossier adaptera')

    def js(rel):
        p = ns / rel
        try:
            return None if p.is_symlink() else json.loads(p.read_text())
        except (OSError, ValueError):
            return None
    z = js('ZUZYTA.json')
    inw = ns / 'procedura' / 'inwentarz-wykonania.json'
    try:
        hi = AW.sha256_bajtow(inw.read_bytes()) if not inw.is_symlink() else None
        zat = (ns / 'procedura' / 'ZATWIERDZENIE-WLASCICIELA.txt').read_text().split('\n')
    except OSError:
        hi, zat = None, None
    iw = js('procedura/inwentarz-wykonania.json')
    k.w(isinstance(z, dict) and z.get('sesja') == s and z.get('nonce') == nonce and
        z.get('kontrakt_sha256') == AW.sha256_json(kg) and z.get('inwentarz_wykonania_sha256') == hi
        if (z is not None and hi) else None,
        'wykonanie: ZUZYTA (jedno uruchomienie) == sesja, nonce, kontrakt, skrot inwentarza wykonania')
    k.w(iw.get('sesja') == s and iw.get('kontrakt_sha256') == AW.sha256_json(kg) if isinstance(iw, dict) else None,
        'wykonanie: inwentarz wykonania wiaze ten kontrakt i sesje')
    k.w([x for x in zat if x.strip()] == [f'ZATWIERDZAM INWENTARZ {hi}', f'SESJA {s}', 'AUTORYZUJE JEDNA SESJE NATYWNA KVM']
        if zat is not None and hi else None, 'wykonanie: zatwierdzenie wlasciciela tego inwentarza i tej sesji')
    u, kn, pd = js(f'obciazenia/{s}.uruchomienie.json'), js(f'obciazenia/{s}.koniec-uruchamiacza.json'), \
        js(f'obciazenia/{s}.podsumowanie.json')
    k.w(u.get('id') == s and all((u.get('limity') or {}).get(x) == v for x, v in LIMITY_SESJI.items())
        if isinstance(u, dict) else None, 'wykonanie: uruchamiacz tej sesji z limitami 2816M / 3G / swap 256M')
    if profil_kontraktu(kg) == PROFIL_V4 and (d.get('koniec') or {}).get('powod') == ODMOWA_ROZRUCHU:
        k.w(None, 'wykonanie: obciazenie zakonczone odmowa rozruchu BRB przed jadrem - brak dowodow GPU '
            '(NIE porazka sterownika GPU)')
    else:
        k.w(kn.get('stan') == 'ZAKONCZONE' and kn.get('kod') == 0 if isinstance(kn, dict) else None,
            'wykonanie: obciazenie (adapter) zakonczone kodem 0')
    ev = (pd or {}).get('events_agenta_koniec') or {}
    k.w(pd.get('wynik') == 'OK' and not ev.get('oom') and not ev.get('oom_kill') if isinstance(pd, dict) else None,
        'wykonanie: wynik straznika OK, brak OOM')
    k.w(not (ns / 'obciazenia' / f'{s}.znacznik.json').exists(), 'wykonanie: brak interwencji straznika (znacznik)')
    inv = ns / 'wyniki' / f'dowody-{s}.sha256'
    kat = ns / 'sesja' / s
    try:
        wp = {}
        for l in inv.read_text().splitlines():
            if l.strip():
                wp[l[66:]] = l[:64]
        pliki = {str(p.relative_to(kat)) for p in kat.rglob('*') if p.is_file() or p.is_symlink()}
        zle = [r for r, h in wp.items() if '..' in pathlib.PurePosixPath(r).parts or (kat / r).is_symlink() or
               AW.sha256_bajtow((kat / r).read_bytes()) != h]
        k.w(not zle and set(wp) == pliki if wp else None,
            f'wykonanie: kompletny inwentarz dowodow sesji ({len(wp)} plikow, zgodne skroty, brak nadmiaru / braku)')
    except OSError:
        k.w(None, 'wykonanie: inwentarz dowodow sesji')


def ocen_profil_v4(k, dw, d):
    """v4: wersja adaptera, wczesne surowe QMP (przed jadrem) z tozsamoscia virtio-vga, odmowa rozruchu BRB = brak."""
    pr = PROFILE_GRAFIKI[PROFIL_V4]
    k.w(d.get('adapter') == pr['adapter'], f'dowody: adapter {d.get("adapter")!r} == {pr["adapter"]!r} (profil virtio-vga)')
    koniec = d.get('koniec') or {}
    if koniec.get('powod') == ODMOWA_ROZRUCHU:
        k.w(None, f'rozruch BRB odrzucony przed uruchomieniem jadra ({koniec.get("brb") or "?"}) - brak dowodow GPU; '
            'to NIE jest porazka sterownika VirtIO-GPU')
    wq = koniec.get('wczesne_qmp')
    if not isinstance(wq, dict) or 'query-pci' not in wq:
        k.w(None, 'wczesne surowe QMP (query-pci przed jadrem)')
        return
    b = dw.plik(wq['query-pci'], 'wczesne/qmp/query-pci')
    try:
        x = json.loads(b) if b is not None else None
    except ValueError:
        x = None
    pci = urzadzenia_pci(x.get('odpowiedz')) if isinstance(x, dict) and x.get('polecenie') == 'query-pci' else None
    if pci is None:
        k.w(None, 'wczesne surowe QMP: query-pci (odpowiedz)')
        return
    tozsamosc_vga(k, 'WCZESNE', pci, None, 'query-pci przed jadrem')


def _wczesny_plik(k, dw, wq, nazwa):
    """Surowy plik wczesnego QMP -> odpowiedz (dict) albo None (brak / nieczytelny / blad QMP = NIEKOMPLETNE;
    strukturalnie niepoprawny wrapper = ODRZUCONE)."""
    P = 'WCZESNE'
    if not isinstance(wq, dict) or nazwa not in wq:
        k.w(None, f'{P}: wymagany surowy {nazwa} wczesnego zbioru QMP')
        return None
    b = dw.plik(wq[nazwa], f'wczesne/qmp/{nazwa}')
    try:
        x = json.loads(b) if b is not None else None
    except ValueError:
        x = None
    if x is None:
        k.w(None, f'{P}: {nazwa}: plik wczesnego zbioru nieczytelny / niezgodny ze skrotem')
        return None
    if not isinstance(x, dict) or x.get('polecenie') != nazwa or not isinstance(x.get('odpowiedz'), dict) or \
            (nazwa != 'x-query-virtio-status' and x.get('argumenty') != {}):
        k.w(False, f'{P}: {nazwa}: zapis wczesnego zbioru strukturalnie niepoprawny (polecenie / argumenty / odpowiedz)')
        return None
    odp = x['odpowiedz']
    if 'error' in odp:
        k.w(None, f'{P}: {nazwa}: blad QMP {str(odp.get("error"))[:120]}')
        return None
    return odp


def tozsamosc_pci_gpu0(pci):
    """Znormalizowana tozsamosc (bus, slot, funkcja, wendor, urzadzenie, klasa, qdev_id) urzadzen 1af4:1050 / qdev gpu0."""
    return [x for x in pci if (x[3], x[4]) == (VENDOR_VIRTIO, DEVICE_GPU) or x[6] == PROFILE_GRAFIKI[PROFIL_V4]['qdev']]


def ocen_profil_v5(k, dw, d, zd):
    """v5 (B-1, B-2): adapter gpu-adapter-3, diagnostyczny kontekst COM1, pelna wczesna tozsamosc PCI + VirtIO
    zwiazana z urzadzeniem sterownika (G0) i z kazda z 7 obserwacji. zd: zdekodowane obserwacje albo None."""
    P, pr = 'WCZESNE', PROFILE_GRAFIKI[PROFIL_V4]
    k.w(d.get('adapter') == ADAPTER_V5, f'dowody: adapter {d.get("adapter")!r} == {ADAPTER_V5!r} (polityka v5)')
    koniec = d.get('koniec') or {}
    if koniec.get('powod') == ODMOWA_ROZRUCHU:
        k.w(None, f'rozruch BRB odrzucony (komunikat BRB: jadro nie zostalo uruchomione; {koniec.get("brb") or "?"}) - '
            'brak dowodow GPU; to NIE jest porazka sterownika VirtIO-GPU')
    kx = koniec.get('wczesne_qmp_kontekst')
    if isinstance(kx, dict) and isinstance(kx.get('przed'), dict) and isinstance(kx.get('po'), dict):
        a, b = kx['przed'], kx['po']
        k.w(True, f'{P}: kontekst COM1 zapisany (DIAGNOSTYCZNY, nie wplywa na akceptacje): bajty {a.get("com1_bajty")} -> '
            f'{b.get("com1_bajty")}, przekazanie BRB {a.get("przekazanie_brb")} -> {b.get("przekazanie_brb")}, znacznik '
            f'jadra {a.get("znacznik_jadra")} -> {b.get("znacznik_jadra")}, okna {a.get("okna")} -> {b.get("okna")}; '
            + OPIS_WCZESNY)
    else:
        k.w(None, f'{P}: diagnostyczny kontekst COM1 wczesnego zbioru (schemat gpu-adapter-3)')
    wq = koniec.get('wczesne_qmp')
    dev = (zd[0] or {}).get('dev') if zd else None
    # ---- PCI
    odp = _wczesny_plik(k, dw, wq, 'query-pci')
    wczesna = None
    if odp is not None:
        pci = urzadzenia_pci(odp)
        if pci is None:
            k.w(False, f'{P}: query-pci: odpowiedz niezgodna ze schematem PciInfo (fail closed)')
        else:
            g = tozsamosc_pci_gpu0(pci)
            k.w(len(g) == 1 if g else False, f'{P}: dokladnie jedno urzadzenie 1af4:1050 / qdev gpu0 ({len(g)}): '
                f'{[x[:3] for x in g]}')
            tozsamosc_vga(k, P, pci, None, 'query-pci (wczesny zbior)')
            if len(g) == 1:
                wczesna = g[0]
    # ---- VirtIO
    odp = _wczesny_plik(k, dw, wq, 'x-query-virtio')
    if odp is not None:
        lst = odp.get('return')
        if not isinstance(lst, list) or not all(isinstance(x, dict) and isinstance(x.get('path'), str) and
                                                isinstance(x.get('name'), str) for x in lst):
            k.w(False, f'{P}: x-query-virtio: odpowiedz niezgodna ze schematem VirtioInfo (fail closed)')
        else:
            sc = [x['path'] for x in lst if x['name'] == 'virtio-gpu']
            if not sc:
                k.w(None, f'{P}: x-query-virtio: brak wymaganego backendu virtio-gpu')
            else:
                k.w(len(sc) == 1, f'{P}: x-query-virtio: dokladnie jeden backend virtio-gpu (brak duplikatu / '
                    f'niejednoznacznosci): {sc}')
                k.w(all(s == pr['sciezka_virtio'] for s in sc), f'{P}: x-query-virtio: backend virtio-gpu {sc} == '
                    f'{pr["sciezka_virtio"]!r} (urzadzenie qdev gpu0, nie inne urzadzenie)')
    # ---- wczesny status VirtIO: diagnostyczny; DRIVER_OK NIE jest wymagany (sterownik goscia moze byc nieaktywny)
    if isinstance(wq, dict) and 'x-query-virtio-status' in wq:
        b = dw.plik(wq['x-query-virtio-status'], 'wczesne/qmp/x-query-virtio-status')
        try:
            x = json.loads(b) if b is not None else None
        except ValueError:
            x = None
        st = ((x or {}).get('odpowiedz') or {}).get('return') if isinstance(x, dict) else None
        if isinstance(st, dict):
            k.w(st.get('device-id') == VIRTIO_ID_GPU and st.get('broken') is False,
                f'{P}: x-query-virtio-status: device-id 16, nie broken (DRIVER_OK nie jest wymagany we wczesnym zbiorze)')
    # ---- wiazanie: sterownik goscia (G0) i 7 obserwacji
    if wczesna is None:
        return
    if dev is None:
        k.w(None, f'{P}: tozsamosc wczesna vs urzadzenie sterownika goscia (brak zdekodowanego g_virtio_devices[dev])')
    else:
        sd = (dev['bus'], dev['slot'], dev['func'], dev['pci_vendor_id'], dev['pci_device_id'])
        k.w(wczesna[:5] == sd, f'{P}: tozsamosc wczesna {wczesna[:5]} == urzadzenie sterownika goscia {sd} '
            '(bus, slot, funkcja, wendor, urzadzenie)')
    for j, o in enumerate(zd or []):
        q = (o or {}).get('qmp') or {}
        pj = urzadzenia_pci((q.get('query-pci') or {}).get('odpowiedz'))
        gj = tozsamosc_pci_gpu0(pj) if pj is not None else None
        k.w(gj == [wczesna] if gj is not None else None,
            f'{P}: znormalizowana tozsamosc wczesna == {PUNKTY[j]} query-pci {gj}')
        vq = (q.get('x-query-virtio') or {}).get('odpowiedz')
        lj = vq.get('return') if isinstance(vq, dict) and 'error' not in vq else None
        sj = [x.get('path') for x in lj if isinstance(x, dict) and x.get('name') == 'virtio-gpu'] if \
            isinstance(lj, list) else None
        k.w(sj == [pr['sciezka_virtio']] if sj is not None else None,
            f'{P}: backend virtio-gpu wczesny == {PUNKTY[j]} x-query-virtio {sj}')
    if not zd:
        k.w(None, f'{P}: tozsamosc wczesna vs 7 obserwacji (brak kompletu zdekodowanych obserwacji)')


def ocen_dowody(k, dw, kg, uklad, elf_sha, e, elf_sciezka, kontekst=True):
    """Predykat GPU (+ kontekst obserwacji, gdy kontekst=True) na dossier v2."""
    oc = k.oc
    try:
        d = dw.d
        k.w(d.get('scenariusz') == 'GPU1' and d.get('sesja') == kg['sesja'], 'dowody: scenariusz GPU1 i sesja kontraktu')
        art = d.get('artefakty') or {}
        k.w(art.get('elf_sha256') == kg['elf_sha256'] == elf_sha == uklad.get('elf_sha256'), 'ELF: dowody == kontrakt == '
            'podany == uklad')
        k.w(art.get('uklad_sha256') == kg['uklad_sha256'] == uklad.get('uklad_sha256'), 'uklad: dowody == kontrakt')
        k.w(art.get('kontrakt_sha256') == AW.sha256_json(kg), 'dowody zwiazane z tym kontraktem')
        k.w(not uklad.get('braki') and (uklad.get('gpu') or {}).get('kod') == KOD_GPU1, 'uklad GPU1 bez brakow')
        pr = profil_kontraktu(kg)
        v5 = wersja_polityki(kg) == POLITYKA_V5
        if pr == PROFIL_V4 and not v5:
            ocen_profil_v4(k, dw, d)
        zd = None
        com1_sekwencja(k, dw.com1)
        obs = d.get('obserwacje')
        nazwy = [o.get('punkt') for o in obs if isinstance(o, dict)] if isinstance(obs, list) else None
        if nazwy != PUNKTY:
            obce = [o for o in (obs or []) if isinstance(o, dict) and o.get('sesja') not in (None, kg['sesja'])]
            k.w(False if obce else None, 'obserwacje innej sesji w dossier' if obce else
                f'obserwacje == punkty kontraktu {PUNKTY} (komplet, kolejnosc, bez duplikatow): {nazwy}')
            if nazwy is not None and (len(set(nazwy)) != len(nazwy) or
                                      [x for x in nazwy if x in PUNKTY] != [x for x in PUNKTY if x in nazwy]):
                k.w(False, f'obserwacje zduplikowane / poza kolejnoscia kontraktu: {nazwy}')
        else:
            zd = []
            for i, o in enumerate(obs):
                k.w(o.get('status') == 'PRZECHWYCONY', f'{o.get("punkt")}: obserwacja przechwycona', brak=True)
                k.w(o.get('sesja') == kg['sesja'], f'{o.get("punkt")}: obserwacja z sesji kontraktu')
                if kontekst:
                    ocen_kontekst(k, dw, o, i, e, elf_sciezka, kg['sesja'])
                zd.append(dekoduj_obserwacje(k, dw, o, uklad))
            if None not in zd:
                ocen_punkty(k, zd, profil=pr)
            else:
                zd = None
        if v5:
            ocen_profil_v5(k, dw, d, zd)
        koniec = d.get('koniec') or {}
        k.w(koniec.get('powod') == 'ZAKONCZONO-PO-OBSERWACJACH' if koniec else None,
            'sesja zakonczona przez adapter po komplecie obserwacji', brak=True)
    except BLEDY_STRUKTURY as ex:
        oc.braki.append(f'dowody: struktura nieprawidlowa ({type(ex).__name__}: {ex}) - ocena przerwana')


def _elf(elf, elf_sha):
    try:
        return AW.Elf(elf) if elf is not None and AW.sha256_bajtow(elf) == elf_sha else None
    except AW.BladElf:
        return None


def decyduj(kat, kg, uklad, elf_sha, elf=None, elf_sciezka=None, tryb='natywny', wykonanie=None):
    """Decyzja. tryb 'natywny': kontrakt ZATWIERDZONY + narzedzia_commit + inwentarz wykonania, dossier natywne i
    dowody procedury wykonania -> AKCEPTACJA-NATYWNA. tryb 'syntetyczny': ten sam predykat i kontekst na dossier
    oznaczonym jako syntetyczne -> co najwyzej AKCEPTACJA-TESTOWA (SYNTHETIC PASS IS NOT NATIVE PASS)."""
    if tryb not in TRYBY:
        raise ValueError(f'tryb {tryb!r}')
    bk = bledy_kontraktu(kg)
    if bk:
        return wynik_decyzji('ZABLOKOWANE', kg, blokady=bk)
    if tryb == 'natywny' and (kg.get('status') != 'ZATWIERDZONY' or
                              not re.fullmatch(r'[0-9a-f]{40}', str(kg.get('narzedzia_commit')))):
        return wynik_decyzji('ZABLOKOWANE', kg, blokady=['kontrakt nie jest ZATWIERDZONY albo narzedzia niezatwierdzone '
                                                          '(brak narzedzia_commit) - PROJEKT nie autoryzuje decyzji '
                                                          'natywnej'])
    oc = AW.Ocena()
    k = Kontekst(oc)
    dw = Dowody(kat)
    if dw.d is None:
        return wynik_decyzji('NIEKOMPLETNE', kg, braki=dw.braki)
    td = dw.d.get('tryb')
    if tryb == 'natywny':
        k.w(td == 'natywny' if td in TRYBY else None, f'dossier natywne (adapter: tryb {td!r}); dowody syntetyczne nie sa '
            'sesja natywna')
    else:
        k.w(td == 'syntetyczny' if td in TRYBY else None, f'dossier syntetyczne (tryb {td!r})')
    ocen_dowody(k, dw, kg, uklad, elf_sha, _elf(elf, elf_sha), elf_sciezka)
    if tryb == 'natywny':
        ocen_wykonanie(k, kg, dw.d, wykonanie)
    oc.braki += [b for b in dw.braki if b not in oc.braki]
    sukces = 'AKCEPTACJA-NATYWNA' if tryb == 'natywny' else 'AKCEPTACJA-TESTOWA'
    dec = 'ODRZUCONE' if oc.odrzucenia else ('NIEKOMPLETNE' if oc.braki or not oc.spelnione else sukces)
    return wynik_decyzji(dec, kg, oc.odrzucenia, oc.braki, oc.spelnione, tryb=tryb)


def decyduj_predykat(kat, kg, uklad, elf_sha):
    """Test PREDYKATU GPU (slad, PMM, sterownik, QMP) bez kontekstu obserwacji i bez wykonania: nigdy akceptacja.
    Kontrakt musi byc poprawny formalnie (status dowolny). -> PREDYKAT-SPELNIONY / ODRZUCONE / NIEKOMPLETNE / ZABLOKOWANE."""
    bk = bledy_kontraktu(kg)
    if bk:
        return wynik_decyzji('ZABLOKOWANE', kg, blokady=bk)
    oc = AW.Ocena()
    k = Kontekst(oc)
    dw = Dowody(kat)
    if dw.d is None:
        return wynik_decyzji('NIEKOMPLETNE', kg, braki=dw.braki)
    ocen_dowody(k, dw, kg, uklad, elf_sha, None, None, kontekst=False)
    oc.braki += [b for b in dw.braki if b not in oc.braki]
    dec = 'ODRZUCONE' if oc.odrzucenia else ('NIEKOMPLETNE' if oc.braki or not oc.spelnione else 'PREDYKAT-SPELNIONY')
    return wynik_decyzji(dec, kg, oc.odrzucenia, oc.braki, oc.spelnione, tryb='predykat')


def main(argv=None):   # pragma: no cover - CLI
    a = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    s = a.add_subparsers(dest='cmd', required=True)
    u = s.add_parser('uklad')
    u.add_argument('elf')
    u.add_argument('wyjscie')
    pp = s.add_parser('polityka')
    pp.add_argument('--wersja', choices=(POLITYKA, POLITYKA_V4, POLITYKA_V5), default=POLITYKA)
    kp = s.add_parser('kontrakt-projekt')
    kp.add_argument('--tozsamosc', required=True)
    kp.add_argument('--uklad', required=True)
    kp.add_argument('--wyjscie', required=True)
    kp.add_argument('--profil', choices=tuple(PROFILE_GRAFIKI), default=PROFIL_V3)
    kp.add_argument('--polityka', choices=(POLITYKA, POLITYKA_V4, POLITYKA_V5), default=None,
                    help='jawny wybor wersji polityki (domyslnie: v3 dla virtio-gpu-pci, v4 dla virtio-vga)')
    dc = s.add_parser('decyduj')
    for x in ('--katalog', '--kontrakt', '--uklad', '--elf'):
        dc.add_argument(x, required=True)
    dc.add_argument('--tryb', choices=TRYBY, default='natywny')
    dc.add_argument('--przestrzen', default=None, help='tryb natywny: przestrzen nazw procedury wykonania')
    dc.add_argument('--wyjscie', default=None, help='zapis decyzji (tryb x: istniejacy plik = odmowa)')
    o = a.parse_args(argv)
    if o.cmd == 'uklad':
        w = zbuduj_uklad(o.elf)
        pathlib.Path(o.wyjscie).write_text(json.dumps(w, indent=1, sort_keys=True) + '\n')
        print(json.dumps({'uklad_sha256': w['uklad_sha256'], 'braki': w['braki']}))
        return 0 if not w['braki'] else 3
    if o.cmd == 'polityka':
        print(json.dumps(polityka(o.wersja), indent=1, ensure_ascii=False))
        return 0
    if o.cmd == 'kontrakt-projekt':
        toz = json.loads(pathlib.Path(o.tozsamosc).read_text())
        u = json.loads(pathlib.Path(o.uklad).read_text())
        kg = kontrakt_projekt(toz, AW.sha256_pliku(o.tozsamosc), u, o.profil, o.polityka)
        pathlib.Path(o.wyjscie).write_text(json.dumps(kg, indent=1, sort_keys=True) + '\n')
        print(json.dumps({'status': kg['status'], 'bledy': bledy_kontraktu(kg)}))
        return 0
    kg = json.loads(pathlib.Path(o.kontrakt).read_text())
    u = json.loads(pathlib.Path(o.uklad).read_text())
    elf = pathlib.Path(o.elf).read_bytes()
    w = decyduj(o.katalog, kg, u, hashlib.sha256(elf).hexdigest(), elf, pathlib.Path(o.elf).resolve(), o.tryb,
                {'przestrzen': o.przestrzen} if o.przestrzen else None)
    if o.wyjscie:
        with open(o.wyjscie, 'x') as f:
            json.dump(w, f, indent=1, ensure_ascii=False)
    print(json.dumps({'decyzja': w['decyzja'], 'kod': w['kod'], 'tryb': w['tryb']}))
    return w['kod']


if __name__ == '__main__':
    sys.exit(main())
