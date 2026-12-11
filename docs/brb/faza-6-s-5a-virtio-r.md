# Faza 6-S.5a-VIRTIO-R — kontrakt własności deskryptora DMA i weryfikacja sterowników w budżecie zasobów

Korekcyjna kontynuacja BOOT-SAFE-R2 (nie nowa faza). Wyłącznie host. **Nie uruchamiano QEMU, KVM ani TCG.** Bez commitów,
pushy, scaleń i nowych gałęzi. Faza 6-S.5a i ZT-12 pozostają otwarte. Bez 6-S.5b (refcount), SMP, IOMMU, globalnego
podsystemu kwarantanny i portu nakładki diagnostycznej. Artefakt R2 (ELF `9b1bfb43…`, stripped `3717cfa1…`) i wszystkie
dowody historyczne zachowane bez zmian; nowe dowody w `.brb-build/6s5a-virtio-r/`.

**STALE IDENTITY IS NOT RELEASE AUTHORITY. DEVICE STOP REQUEST IS NOT DMA QUIESCENCE. RETAINED OWNERSHIP IS NOT
SUCCESSFUL RELEASE. SANITIZER ENABLED IS NOT NECESSARILY IDENTICAL COVERAGE. HOST PASS IS NOT NATIVE PASS.**

## 1. Punkt wyjścia i status

| Pozycja | Wartość |
|---|---|
| Gałąź / HEAD | `feature/bootloader` / `06ded47b0e90d508ed1a33c38f58263d2daf1829` (= `origin/feature/bootloader`, drzewo czyste na starcie) |
| Źródła produkcyjne HEAD vs `6s5a-boot-safe-r2/prod-src` | 0 różnic; SHA artefaktu R2 potwierdzone |
| Nadpisanie deskryptora w `dma_allocate` (`*out = {}` bezwarunkowo) | **POPRAWIONE** — kontrakt stanu (§2) |
| Propagacja wyniku zwolnienia w sterownikach (27 wywołań `dma_release` + opakowania VirtIO) | **POPRAWIONE** (§3, §4); HDA/OHCI — bez zmian, uzasadnione |
| Wyciszenie DMA przed zwolnieniem (VirtIO, xHCI) | **POPRAWIONE** (§5) |
| Korekta loadera (PID ze stosem Ring 0 terminalnym) | **POPRAWIONE** (§7) |
| `test-virtio-pci` w budżecie | **PASS** — 197/197 przypadków, każdy w osobnym procesie, ASan/UBSan bez zmian (§8) |
| Testy DMA na produkcyjnym PMM | **PASS** (§9) |
| Regresje dotknięte | **PASS** (§10) |
| Mutanty skupione | **23/23 wykrytych** (mutanty-3; X1–X4 powtórzone w mutanty-4) (§11) |
| Build produkcyjny | **PASS** — ELF `d0a06e8f…`, stripped `169a93c0…`, `__kernel_end` 0xDD2000, margines 188 416 B, PT 8/8, W^X 124/0, R1B 201/0, stos SUKCES, brak diag (§12) |
| Wykonanie natywne | **NOT RUN** |

## 2. Kontrakt stanu deskryptora DMA (`sterowniki/dma.h`, `sterowniki/dma.cpp`)

`DmaBuffer` dostał pola `stan` (`DmaStan`), `wynik` (ostatni `WynikZwolnieniaRamki`) i `wlasciciel` (adres jedynego
uprawnionego deskryptora). Rozmiar 32 → 48 B.

| Stan | Skąd | Tożsamość (VA/PA/rozmiar/strony) | Prawo zwolnienia | Przyjmuje alokację |
|---|---|---|---|---|
| `PUSTY` | `DmaBuffer{}` | brak | — | tak |
| `ZYWY` | **wyłącznie** `dma_allocate` (i `dma_przenies`) | pełna | **tak**, gdy `wlasciciel == this` | nie (odmowa, licznik `dma_odmowy_nadpisania`) |
| `ZWOLNIONY` | PMM: `ZWOLNIONA` | **wymazana** | — | tak |
| `ZATRZYMANY` | PMM: `ZATRZYMANA_BEZ_SANITYZACJI`; właściciel bez wyciszenia (`DMA_WYNIK_BRAK_WYCISZENIA`) | zachowana | nie (terminalny) | nie |
| `NIEROZSTRZYGNIETY` | PMM: `PMM_NIEGOTOWY`, `ODMOWA_STRAZNIKA`, wartość spoza kontraktu | zachowana | nie (terminalny) | nie |
| `ANOMALIA` | PMM: `JUZ_WOLNA`, `NIE_ZARZADZANA`, `ADRES_NIEPOPRAWNY` | VA i strony wymazane; PA i rozmiar **tylko diagnostycznie** | nie (terminalny) | nie |

Reguły:

1. **Brak nadpisania.** `dma_allocate` odmawia (bez zmian deskryptora), gdy deskryptor nie jest wolny (`PUSTY`/`ZWOLNIONY`
   z zerową tożsamością). `*out = {}` wykonuje się dopiero po tej kontroli.
2. **Wycofanie przydziału z wynikiem.** Niewyrównany zakres albo brak wskaźnika HHDM (przed publikacją) → deskryptor
   wypełniony jako `ZYWY`, zwolnienie przez `PmmZwolnijCiagleRamki` i rozliczenie wyniku w deskryptorze (`rozlicz`).
   Przed publikacją HHDM wynik to `ZATRZYMANA` → deskryptor `ZATRZYMANY`, funkcja zwraca `false`. Wcześniej wycofanie
   używało interfejsu zgodności i porzucało tożsamość.
3. **Terminalny = bez ponowień.** `dma_release_wynik` na deskryptorze terminalnym zwraca zapamiętany wynik **bez
   wywołania PMM** (licznik `dma_odmowy_terminalne`). Zmiana warunków PMM (np. późniejsza publikacja HHDM) nie czyni go
   zwalnialnym. **Zmiana kontraktu względem R/R2:** wcześniej drugie jawne wywołanie zwalniało (test R `dma-zatrzymany`
   zaktualizowany, §10).
4. **Prawo zwolnienia nie wynika z tożsamości.** Deskryptor nie-`ZYWY` z tożsamością (odtworzony z pól) i **bajtowa kopia**
   deskryptora `ZYWY` pod innym adresem (`wlasciciel != this`) dostają `ADRES_NIEPOPRAWNY` bez wywołania PMM (licznik
   `dma_odmowy_bez_uprawnien`). Ochrona przed nieaktualnym deskryptorem wskazującym ramkę przydzieloną już innemu
   właścicielowi **nie opiera się na `JUZ_WOLNA`** (test §9: PA ponownie przydzielony właścicielowi B, stara kopia nie
   zwalnia).
5. **Przeniesienie** wyłącznie przez `dma_przenies(cel, zrodlo)`: cel musi być wolny, źródło czyszczone, prawo przechodzi
   na adres celu. Kopia struktur właściciela przez wartość **nie przenosi** prawa (fail-closed: zatrzymanie, nie ponowne
   użycie). Przegląd: wszystkie sterowniki przydzielają bezpośrednio do pola właściciela (HDA `c.corb/c.rirb`, OHCI
   `d.memory/d.data/hcca_dma`, xHCI pola kontrolera/urządzenia/pierścienia, AC97 tablica platformy); VirtIO przenosi
   lokalny deskryptor przez `dma_przenies` (`virtqueue_create`, RNG). Kopiowania żywych deskryptorów przez wartość nie
   znaleziono.
6. `dma_zwolnij_potwierdzone(b)` = `true` wyłącznie dla deskryptora wolnego albo wyniku `ZWOLNIONA`.
   `dma_zatrzymaj_bez_wyciszenia(b)`: `ZYWY` → `ZATRZYMANY` z wynikiem `DMA_WYNIK_BRAK_WYCISZENIA` (0xD4A00001), bez PMM.
   Wariant `dma_release` (void) zachowany dla zgodności — deskryptor zostaje przy wyniku ≠ `ZWOLNIONA`.
7. Liczniki (`dma_bufory_zatrzymane/anomalne/nierozstrzygniete`, `dma_odmowy_*`, `dma_zatrzymane_bez_wyciszenia`) są
   diagnostyką, nie metadanymi własności. Tożsamość diagnostyczna nie daje dostępu, mapowania ani prawa zwolnienia.
8. Hak hosta `BURSZTYN_DMA_HOST_TEST` (`dma_host_okno`): **decyzję podejmuje produkcyjne `FizycznyZakresDoWirtualnego`**,
   hak tylko podmienia adres HHDM jądra na pamięć procesu testu. Budowa jądra go nie definiuje (V8, §12).

Ograniczenie (świadome, §14): prawo zwolnienia jest kontraktem kodu, a nie ochroną pamięci — kod, który ręcznie ustawi
`stan = ZYWY` i `wlasciciel = this`, ominie kontrolę. Test strukturalny V2 pilnuje, że poza `dma.cpp` nikt nie zapisuje
pól tożsamości deskryptora.

## 3. Inwentarz wywołań zwolnienia (HEAD `06ded47`: 27 wywołań `dma_release` poza `dma.cpp`)

| # | Miejsce (HEAD) | Klasa (przed) | Rozstrzygnięcie VIRTIO-R |
|---|---|---|---|
| 1–6 | `virtqueue.cpp:64`, `virtio_blk.cpp:71`, `virtio_net.cpp:63`, `virtio_input.cpp:69`, `virtio_rng.cpp:59`, `virtio_gpu.cpp:96` | opakowania `X_dma_free(vaddr,paddr,pages)`: **deskryptor odtworzony z pól**, wynik porzucany | usunięte; `X_dma_free(dev, &deskryptor_wlasciciela)` → `virtio_dma_zwolnij` (wyciszenie, wynik, parkowanie). Wołający (blk 9, net 5, input 2, rng 3, gpu 8, virtqueue 6) przepisani, deskryptory w strukturach właścicieli (`ctrl_dma/data_dma`, `rx_dma/tx_dma`, `dma`, `cmd_dma/cursor_cmd_dma`, `VirtQueue::dma`) |
| 7 | `xhci_ring.cpp:70` `xhci_command_ring_destroy` (`*ring = {}`) | wynik porzucany | zwraca `bool`; przy braku potwierdzenia pierścień nie jest zerowany; `create` odmawia pierścienia z niewolnym buforem |
| 8–12 | `xhci.cpp:527–532` `release_structures` (kontroler) | wynik porzucany | `dma_zwolnij_potwierdzone` dla każdego; porażka → `c.dma_terminalny`, struktury zostają; `allocate_structures` odmawia na kontrolerze terminalnym. Wołane tylko przed `configure()` (kontroler nie zna adresów) |
| 13–17 | `xhci.cpp:756–757` `free_device` (`d = XhciDevice{}` bezwarunkowo) | wynik porzucany, slot zerowany | `free_device` zwraca `bool`: odmowa przy `d.enabled` (przed Disable Slot); `interface_storage` (pamięć opisów HID dodatkowych) zwalniana **tylko** gdy pierścienie/raporty HID zwolnione; porażka → `d.dma_terminalny`, **slot nie jest zerowany** |
| 18–20 | `xhci.cpp:829, 838, 848` wycofanie HID przed Configure Endpoint | wynik porzucany | `wycofaj_hid_przed_konfiguracja` (bufory nieprzekazane kontrolerowi), porażka → urządzenie terminalne |
| 21 | `xhci.cpp:374` `allocate_dma` (adres poza zasięgiem kontrolera) | wycofanie | **bez zmian (uzasadnione)**: bufor nieprzekazany sprzętowi; wariant void zachowuje deskryptor w polu właściciela przy odmowie PMM, właściciel staje się terminalny przy sprzątaniu (`dma_zwolnij_potwierdzone` → `false`) |
| 22–24 | `xhci_enumeration.inc:27, 55, 235` | `if(safe_to_free) dma_release` i bezwarunkowe `data={}` (**porzucenie przy `!safe_to_free`**) | `zachowaj_dane_enumeracji`: bez bezpiecznego stanu albo bez potwierdzenia bufor `ZATRZYMANY` i przeniesiony do `devices[slot].enum_zatrzymane` (albo kontrolera); kontroler terminalny nie enumeruje; 55/235 → `dma_zwolnij_potwierdzone` przed ponownym przydziałem |
| 25 | `ac97.cpp:54` `dma_zwolnij` (deskryptor odtworzony z widoku `Ac97::Dma`) | wynik porzucany | platforma trzyma **jedyny** deskryptor (`deskryptory[2]`), rdzeń dostaje widok; porażka → platforma terminalna (brak nowych przydziałów) |
| 26–27 | `hda_transport.cpp:480, 483` | wycofanie / `release` | **bez zmian (uzasadnione)**: deskryptory są polami kontrolera (`c.corb/c.rirb`); wariant void nie zeruje przy porażce; deskryptor terminalny nie przechodzi `dma_valid` (VA wymazane lub ponowny przydział odmówiony) i nie jest zwalniany ponownie przez PMM |
| — | `ohci.cpp:45` `allocate32` (wycofanie, adres > 4 GiB) | wycofanie | **bez zmian**: bufor nieprzekazany sprzętowi; deskryptor zostaje w polu właściciela; stop OHCI nigdy nie zwalnia |

AHCI i e1000 nie używają `dma_allocate` (zakres BOOT-SAFE-R: `WlasnoscRamek` z wynikiem) — przegląd bez zmian.
Pozostałe wywołania void po korekcie: 4 (`xhci.cpp` `allocate_dma`, `ohci.cpp`, `hda_transport.cpp` ×2), wszystkie na
deskryptorze pozostającym u właściciela (test V3).

## 4. Zmiany w sterownikach

- **Wspólna własność VirtIO** (`virtqueue.cpp`, `virtio_pci.h/.cpp`): `virtio_dma_przydziel` (odmowa dla urządzenia
  terminalnego i deskryptora niewolnego; wycofanie nieprzyjęte przez PMM → parkowanie), `virtio_dma_zwolnij` (brak
  wyciszenia → `dma_zatrzymaj_bez_wyciszenia` + parkowanie; porażka PMM → parkowanie). Parkowanie = przeniesienie
  deskryptora do `dev->dma_zatrzymane[8]` (lokalnie u właściciela, ograniczone) i `dev->dma_terminalny`. Urządzenie
  terminalne: brak przydziałów, kolejek (`virtqueue_create`) i ponownego `probe`; `cleanup`/`probe` nie zerują
  urządzenia z zaparkowanym DMA.
- **virtqueue**: przydział do lokalnego deskryptora, 5 ścieżek wycofania przez `virtio_dma_zwolnij`, przeniesienie do
  `vq->dma`; `virtqueue_destroy` zwraca `bool` (obiekt sterty zwalniany zawsze — nie jest DMA).
- **blk / net / input / rng / gpu**: deskryptory w strukturach sterowników; teardown kumuluje `dma_ok` i zwraca je
  (`virtio_*_reset`: `false` przy zaparkowaniu). GPU: `gpu_fb_free` → `bufor_grafiki_zwolnij_sprawdzone` (R2), wynik
  w `dma_ok`. Input: probe odmawia sterownika z niewolnym deskryptorem.
- **Odrzucenie DRIVER_OK (blk, gpu, net)**: zapis DRIVER_OK mógł uaktywnić DMA, więc przed zwolnieniem: blk/gpu
  `virtio_pci_reset(dev)`, net `drv->dev = dev` przed `virtio_net_reset_locked` (wcześniej reset był pomijany, bo
  `drv->dev` było puste — dotyczyło też maskowania MSI-X). Bez potwierdzonego resetu bufory są parkowane (nie zwalniane).
  Wykryte przez LSan na nowej semantyce (§8).
- **xHCI**: §3 (pierścienie, kontroler, `free_device`, enumeracja, wycofanie HID).
- **AC97**: §3 poz. 25.
- **HDA transport, OHCI**: bez zmian (§3).

## 5. Wymagania wyciszenia (quiescence)

| Sterownik | Warunek zwolnienia | Brak warunku |
|---|---|---|
| VirtIO | `virtio_pci_dma_wyciszone(dev)`: flaga `dma_moze_byc_aktywne` ustawiana przy **każdym zapisie** statusu z DRIVER_OK (żądanie ≠ potwierdzenie), kasowana **wyłącznie** odczytem `device_status == 0` (VirtIO 1.x §2.4.1, zakończony reset). Przed DRIVER_OK urządzenie nie konsumuje buforów (§3.1.1) — wycofanie inicjalizacji dozwolone | bufor `ZATRZYMANY` (`DMA_WYNIK_BRAK_WYCISZENIA`), zaparkowany, urządzenie terminalne, **bez restartu** |
| xHCI urządzenie | `!d.enabled` (Disable Slot potwierdzone) przed `free_device` | `free_device` odmawia; slot nie jest zerowany |
| xHCI enumeracja | `safe_to_free` (brak transferu w toku / slot wyłączony) | `zachowaj_dane_enumeracji` (zatrzymanie, przeniesienie do właściciela) |
| xHCI kontroler | `release_structures` tylko przed `configure()` | — |
| AC97 | rdzeń zwalnia wyłącznie bez własności sprzętu (`ac97_rdzen.h`, bez zmian) | — |
| HDA | stop bez DCH → bufory zostają (istniejąca polityka, test `test-ac97/hda`) | — |

Nieudane zatrzymanie/reset nigdy nie autoryzuje zwolnienia. Model hosta potwierdza politykę sterownika, **nie zachowanie
sprzętu** (§14).

## 6. Zasoby zatrzymane i nierozstrzygnięte

- Tożsamość zostaje w deskryptorze u właściciela (pole struktury sterownika, `dev->dma_zatrzymane`, `enum_zatrzymane`,
  tablica platformy AC97). Właściciel staje się terminalny: brak nowych przydziałów, brak ponownej inicjalizacji na tym
  samym deskryptorze, brak automatycznych ponowień. Pamięć zostaje zajęta do restartu (**zatrzymanie celowe — to nie jest
  wynik bezwyciekowego sprzątania**).
- Liczniki diagnostyczne nie są zmniejszane bez potwierdzonego zwolnienia (test §9: brak zmiany `pmm_pobierz_wolne_ramki`
  przy odmowach).
- Pojemność parkowania VirtIO 8: po pierwszym zdarzeniu terminalnym urządzenie nie przydziela nowych buforów, więc
  zaparkować można najwyżej bufory żywe w tej chwili (≤ 6 na sterownik). Przepełnienie (nieosiągalne) zostawia deskryptor
  u wołającego; jeśli to zmienna lokalna, tożsamość ginie, ale ramki pozostają zajęte w PMM (wyciek, **nie** ponowne
  użycie).

## 7. Korekta loadera

`jadro/fs/wybor_slotu_procesu.h` (`WyborSlotuProcesu::wybierz`, czysta logika współdzielona przez loader i test):
slot kwalifikuje się, gdy jest `PROCES_PUSTY` **i** `stos_jadra_slot_terminalny(pid) == false` (nowa funkcja
`stos_jadra.cpp`, odczyt rekordu R2). Niekwalifikujący się niższy slot nie blokuje utworzenia procesu; brak slotu → `-1`
(istniejąca ścieżka `no-process-slot`), jedno przejście bez pętli ponowień. PID 0 nigdy. Generacja PID, własność procesu,
stany terminalne, procesy chronione i reguły stosu bez zmian; rekordy terminalne nie są kasowane, pamięć stosu
terminalnego nie jest używana ponownie (`stos_jadra_przydziel` nadal odmawia). Test hosta z produkcyjnym
`stos_jadra.cpp` (środowisko R2): 24 asercje, w tym wyczerpanie wszystkich kwalifikujących się slotów → `-1` dwukrotnie,
stan bez zmian.

## 8. `test-virtio-pci` — zasoby

Kompilacja rozdzielona na jednostki (16 kroków + link + skan instrukcji uprzywilejowanych), sekwencyjnie, `g++-13`,
flagi z Makefile (ASan+UBSan bez zmian), każdy krok osobnym obciążeniem uruchamiacza (768M/1G/swap 0).

| Krok | baza (HEAD) | VIRTIO-R (`virtio-r-5`) |
|---|---|---|
| `test_virtio_pci.cpp` (kompilacja) | 364 MiB | 394 MiB |
| `virtio_input` / `virtio_gpu` / `virtio_blk` / `pmm` | 63 / 59 / 14 / 56 MiB | 63 / 59 / 58 / 56 MiB |
| pozostałe jednostki, link, skan | < 10 MiB (próbkowanie) | < 10 MiB |
| wykonanie w **jednym** procesie | **BLOCKED 782 MiB** po 90 PASS (`test_virtio_net_rx_malformed_packets`) | nieużywane |
| wykonanie **każdy przypadek osobno** | 188/190 rc=0 (2 błędy bazowe, niżej) | **197/197 PASS**, maks. RSS procesu 320 MiB (`test_virtio_gpu_runtime_modeset_and_rollback`) |

Ten sam przypadek osobno zużywał ~8 MiB — pamięć narastała w jednym procesie (kwarantanna ASan + sterta testów
poprzednich). **Nie zmieniano kwarantanny ASan ani innych opcji sanityzera.** Podział: zmienna
`BURSZTYN_HOST_TEST_DOKLADNIE` (dokładna nazwa; obok istniejącego `BURSZTYN_HOST_TEST_FILTER`), skrypt
`vpci/wykonaj_osobno.sh` liczy `[RUN]` — każdy przypadek dokładnie raz (196 domyślnych + 1 nowy; przypadek
`test_input_activation_emergency_exception_record` istnieje tylko z `BURSZTYNDIAGVIRTIOINPUTINIT`, 0 uruchomień jak na
bazie).

**Pokrycie sanityzera nie jest identyczne** (SANITIZER ENABLED IS NOT NECESSARILY IDENTICAL COVERAGE): LSan działa przy
wyjściu **każdego** przypadku (ostrzej — wykrył 3 wycieki ujawnione przez nową semantykę, §4), kwarantanna ASan jest
świeża dla każdego przypadku (okno UAF wewnątrz przypadku nie mniejsze), ale **użycie pamięci zwolnionej w poprzednim
przypadku** nie jest już wykrywalne (procesy rozdzielone). Wszystkie asercje i przypadki zachowane.

Błędy bazowe (HEAD, przebieg osobny): `test_input_installer_pmm_dma_addresses` i
`test_input_pmm_exhaustion_and_lock_release` — fikstura PMM nie publikowała HHDM, więc od BOOT-SAFE-R (R-B1) zwolnienie
zatrzymywało ramki. Korekta fikstury: `InitMultiboot::finish()` publikuje HHDM (stan osiągalny dla sterowników), opcja
`publikuj_hhdm = false` dla stanu wczesnego rozruchu. Oba przypadki PASS.

## 9. Pokrycie na produkcyjnym DMA i PMM

Fikstura `test_virtio_pci.cpp` w trybie PMM (`g_use_pmm_dma`) używa **produkcyjnych** `dma_allocate`/`dma_release_wynik`
(`sterowniki/dma.cpp`, dołączone do celu) i `pmm.cpp`; liczniki `g_host_dma_przydzialy_pmm/zwolnienia_pmm/okna` dowodzą
wykonania ścieżki PMM. Tryb mock emuluje kontrakt stanu z wymuszanym wynikiem per PA (polityka sterownika).

| Przypadek | Pokrywa |
|---|---|
| `test_virtio_r_pmm_backed_driver_lifecycle` | blk na PMM: przydział po publikacji HHDM, I/O, reset, zwolnienie; **bilans `pmm_pobierz_wolne_ramki` = 0**, brak parkowania, liczniki ścieżki PMM > 0 |
| `test_virtio_r_pmm_stale_descriptor_other_owner` | PA zwolniony przez A i przydzielony B; kopia A → `ADRES_NIEPOPRAWNY` bez PMM, ramka B zajęta, `dma_odmowy_bez_uprawnien` +1; sfałszowany `stan=ZYWY` bez właściciela — odmowa; B zwalnia swoją ramkę |
| `test_virtio_r_pmm_terminal_and_anomaly` | anomalia (`NIE_ZARZADZANA`): VA/strony wymazane, PA diagnostycznie, licznik; ponowne zwolnienie = zapamiętany wynik bez PMM; brak przydziału w deskryptor anomalii; `JUZ_WOLNA` → anomalia bez zmiany bilansu |
| `test_virtio_r_pmm_before_hhdm_rollback` | przydział przed publikacją: wycofanie `ZATRZYMANY` w deskryptorze, ramka zajęta (bilans −1 celowo); po publikacji **brak ponowienia**; brak nadpisania; ten sam przypadek na poziomie urządzenia → parkowanie |
| `test_virtio_r_descriptor_states_mock` | stany, odmowa nadpisania, kopia bez prawa, powtórne zwolnienie, terminalne (ZATRZYMANA/NIEGOTOWY/STRAŻNIK/NIE_ZARZADZANA) bez ponowień po zmianie warunków |
| `test_virtio_r_quiescence_flag` | flaga wyciszenia: przed DRIVER_OK, po DRIVER_OK, żądanie resetu ≠ wyciszenie, potwierdzony reset; zwolnienie bez wyciszenia → zatrzymanie z dokładną tożsamością, licznik, pamięć nie wraca; urządzenie terminalne bez przydziałów i kolejek |
| `test_virtio_r_blk_partial_cleanup_and_no_restart` | częściowe sprzątanie (ctrl odrzucony, kolejka i data zwolnione), `reset` → `false`, brak ponownej inicjalizacji i ponownego `probe`, park nienaruszony |
| `test_virtio_r_driver_ok_rejected_reset_before_release` | blk/gpu: odrzucone DRIVER_OK → reset potwierdzony przed zwolnieniem, bufory zwolnione, urządzenie nie terminalne |
| istniejące: `test_virtio_blk_dma_quarantine_on_stuck_reset`, `test_virtio_net_reset_quarantine_on_stuck_device` | nieudany reset → nic nie zwolnione |
| xHCI `dma_ownership_tests` (atrapa z wymuszoną odmową) | `free_device` przy niepotwierdzonym zwolnieniu: `false`, slot nie zerowany, tożsamość zachowana, brak ponowień; pierścień HID zatrzymany → `interface_storage` nie zwalniane |
| loader (`test_6s5a_virtio_r_host.cpp`) | §7 |

Bilans: ścieżki sukcesu — zero niezamierzonej nierównowagi (PMM i fikstura, LSan per przypadek); zatrzymania celowe
weryfikowane osobno (bilans −n, nie liczone jako sprzątanie bezwyciekowe).

## 10. Regresje dotknięte (pod uruchamiaczem, sekwencyjnie)

Skrypty `reg/regresja.sh` (kroki R2 + USB/audio/fikstura VirtIO), `reg/regresja-2.sh`, `reg/regresja-3.sh`; katalogi
historyczne `.brb-build` wyłącznie do odczytu (wyjścia przekierowane do `reg/out`, `reg/host`). Szczyty obciążenia:
regresja-1 767 MiB, regresja-2 642 MiB, regresja-3 273 MiB; swap 0, wynik uruchamiacza OK.

| Krok | Wynik końcowy | Uwagi |
|---|---|---|
| `test-4cs-wx-host`, `test-4cs2-ramki-kodu-host`, `test-r1b-wejscie-host`, `test-brb-4b` | PASS | W^X 124/0, 4C-S2 689/0 |
| `test-r1a-pamiec-host` (PMM, 6 obrazów MBI) | PASS | R1A PASS=773 |
| `test-6s5a-boot-safe-host`, `test-6s5a-ist-host`, `test-6s4-cykl-shm-host` | PASS | 6S4 2019/0 |
| `test-6s5a-boot-safe-r-host` | PASS | 171/0; przypadek `dma-zatrzymany` zaktualizowany do kontraktu „terminalny = bez ponowień” |
| `test-6s5a-boot-safe-r2-host` | PASS | 1181/0 (semantyka R2 zachowana) |
| `test-6s5a-boot-safe-r-struktura` / `-r2-struktura` | regresja-1 FAIL → **PASS** (36/0, 24/0) | sprawdzenia rozliczenia wyniku przeniesione do `rozlicz()` (ten sam niezmiennik); I1: `dma.cpp` nie używa już interfejsu zgodności (30 → 28) |
| `test-input-init-locks`, `test-splash-production-path`, `test-display-geometry-host`, `test-virtio-input-forensic-host` | PASS | cele dołączające fiksturę VirtIO: dodane `sterowniki/dma.cpp` + `-DBURSZTYN_DMA_HOST_TEST` (Makefile) |
| `test-bur-loader`, `test-menedzer-zadan-host` | PASS | BUR v2 rollback 1197 etapów |
| `test-dzwieku-repair` | regresja-1 FAIL → **PASS** | link `loader.cpp` w trybie runtime: brak atrapy `stos_jadra_slot_terminalny` w `test_dzwieku_loader.cpp` (dodana) |
| `test-punkt-audio-host` (AHCI), `test-hda-tone`, `test-hda-physical`, `test-ac97-host` | PASS | AC97 1273 sprawdzeń |
| `test-pointing-host` (w tym OHCI, xhci-pointer), `test-xhci-physical-mouse-host`, `test-xhci-multi-host` | regresja-1 FAIL → **PASS** | **błąd istniejący na HEAD**: `powiadomienie_systemowe` niezdefiniowane przy linkowaniu (wołanie dodane w 5ec2065, testy niezaktualizowane); dowód `head-xhci/head-xhci-2` (nakładka HEAD plików zmienionych — rc=1 dla obu); dodana atrapa w testach. Nowa sekcja „VIRTIO-R DMA ownership (free_device)” PASS |
| `test-usb-composite-host`, `test-usb-keyboard-repeat-host` | PASS | |
| `test-virtio-pci` | **PASS 197/197** | §8 (`vpci/virtio-r-5`) |
| test loadera + struktura VIRTIO-R (`host/loader.sh`) | PASS | 24/0; struktura 25/25 |
| składnia jądra 15 jednostek (`dev/skladnia-2`) | OK | jedyne ostrzeżenie `loader.cpp:1109` istnieje na HEAD |

e1000: brak celu hostowego poza testem QEMU (`test_e1000_qemu.py` — nieuruchamiany); e1000 nie używa `dma_allocate`.
Atrapy DMA testów USB (`test_xhci_pointer.cpp`, `test_xhci_physical_mouse.cpp`) uzupełnione o kontrakt stanu
(`testy/dma_atrapa_kontraktu.h`: `dma_zwolnij_potwierdzone`, `dma_zatrzymaj_bez_wyciszenia`, `dma_przenies`, wymuszona
odmowa per PA); atrapa zawsze potwierdza poza wymuszeniem — polityka sterownika, nie PMM.

## 11. Mutanty (`narzedzia/brb/mutanty_virtio_r.py`)

Silnik z `mutanty_boot_safe.py` (lustro drzewa, repozytorium nietknięte). Wyrocznie: **V** `test-virtio-pci`
(obiekty bazowe w lustrze, mutant = przebudowa jednej jednostki + link; 13 przypadków, każdy w osobnym procesie), **Q**
test loadera, **R** test BOOT-SAFE-R (produkcyjny `dma.cpp`), **X** `test-xhci-physical-mouse-host`, **S** struktura
VIRTIO-R, **K** składnia jądra (tylko klasyfikacja NIEWAŻNY). Błąd kompilacji, TIMEOUT i błąd infrastruktury **nie** są
wykryciem.

| Kampania | Wynik | Uwagi |
|---|---|---|
| mutanty-1 | NIEWAŻNA | przerwana na linii bazowej (X: flagi bez `-DBURSZTYN_VIRTIO_HOST_TEST`); brak wyników |
| mutanty-2 | 20 wykrytych, **2 przeżyły** (X1, X2), 1 NIEWAŻNY (L1) | ujawniła brak testu behawioralnego `free_device` i zbyt luźne V6; L1 = nieużyty parametr pod `-Werror` |
| **mutanty-3** (ostateczna) | **23/23 wykrytych** (20 asercją, 3 wyłącznie sanityzerem) | po dodaniu `dma_ownership_tests` (xHCI), `test_virtio_r_driver_ok_rejected_reset_before_release`, zaostrzeniu V6, poprawie L1 |
| mutanty-4 (X1–X4) | 4/4 | klasyfikacja X: `CHECK` → `abort()` (rc −6) z `FAIL testy/…` = asercja; X1, X2 wykryte także behawioralnie |

| Mutant | Własność | Wykrycie (mutanty-3/4) |
|---|---|---|
| D1 nadpisanie deskryptora | brak nadpisania żywego/terminalnego | V (sanityzer), S |
| D2 ponowienie terminalnego | brak automatycznych ponowień | V, R |
| D3 prawo z kopii | STALE IDENTITY IS NOT RELEASE AUTHORITY | V (sanityzer), S |
| D4 prawo z pól | odtworzony deskryptor bez prawa (nie tylko `JUZ_WOLNA`) | V, R, S |
| D5 wycofanie zerowane | tożsamość wycofania zachowana | V |
| D6 przeniesienie bez prawa | `dma_przenies` przenosi prawo | V (**tylko sanityzer**) |
| V1 brak kontroli wyciszenia | DEVICE STOP REQUEST IS NOT DMA QUIESCENCE | V, S |
| V2 DRIVER_OK bez flagi | zapis DRIVER_OK = DMA możliwe | V, S |
| V3 flaga czyszczona zawsze | wyciszenie = status 0 | V, S |
| V4 brak parkowania | tożsamość u właściciela | V (**tylko sanityzer**) |
| V5 terminalne przydziela | brak zasobów dla urządzenia terminalnego | V, S |
| V6 probe zeruje park | brak kasowania zaparkowanych | V, S |
| V7 blk wynik ignorowany | RETAINED OWNERSHIP IS NOT SUCCESSFUL RELEASE | V (**tylko sanityzer**) |
| V8 / V9 odrzucenie DRIVER_OK bez resetu (net / blk) | reset przed zwolnieniem | V, S |
| X1 `free_device` zeruje | slot z DMA niezwolnionym nie zerowany | X, S |
| X2 `interface_storage` mimo błędu | opis HID nie zwalniany przy zatrzymanych pierścieniach | X, S |
| X3 enumeracja bez bezpiecznego stanu | zwolnienie tylko w bezpiecznym stanie | **tylko S** |
| X4 kontroler terminalny przydziela | brak restartu kontrolera | **tylko S** |
| A1 AC97 wynik ignorowany | platforma terminalna | **tylko S** |
| L1 / L2 slot stosu terminalny / niższy blokuje | §7 | Q |
| L3 loader bez kontroli | integracja produkcyjna | **tylko S** |

Mutanty wykrywane wyłącznie strukturalnie (X3, X4, A1, L3) nie mają testu behawioralnego ścieżki produkcyjnej (AC97
`PlatformaJadra` i loader produkcyjny poza zakresem hostowym; xHCI enumeracja „niebezpieczna” i restart kontrolera bez
modelu w fiksturze). Kampanie R/R2 zachowane bez zmian (niepowtarzane).

## 12. Build produkcyjny

Izolowane drzewo `prod-src` = HEAD `06ded47` (`git archive` poza uruchamiaczem, jak R2) + nakładka 39 plików
roboczych (`prod-nakladka.txt`); świeża budowa GCC 13 `make -j1` pod uruchamiaczem (`prod-budowa-1`: OK, szczyt 394 MiB,
swap 0), potem audyt stosu. Artefakty w `prod/`; artefakt R2 tylko odczytany.

| Pozycja | R2 (`prod-6s5a-bsr2`) | VIRTIO-R (`prod-6s5a-vr`) |
|---|---|---|
| ELF SHA-256 | `9b1bfb43eb5540ae5005a07108e9e2ca0d7c310eb40046f83bf663218c9669cd` | **`d0a06e8f7bdf46e5358f1f6d0c4b1e06e78e4904849bc0f38566958b5deaa4a3`** |
| stripped SHA-256 | `3717cfa1c457cd4108205acdcb16c3878dece9396814597816c3733d186d0e39` | **`169a93c00476ed88b6f753542fa97ca0013ed59dff1494fced3b327dbff3856b`** |
| rozmiar ELF / stripped | 14 735 624 / 9 402 288 B | 14 963 192 / 9 610 736 B |
| `.text` | 1 266 256 | 1 268 848 (+2 592) |
| `.rodata` | 522 960 | 523 248 (+288) |
| `.data` | 7 599 552 | 7 808 000 (**+208 448**) |
| `.bss` | 3 826 448 | 3 833 488 (+7 040) |
| `__kernel_end` | 0xD9E000 | **0xDD2000** (+0x34000 = 212 992 B, 52 strony) |
| margines do 0xE00000 | 401 408 B | **188 416 B** (46 stron); bramka granicy PASS |

Przyrost danych = `DmaBuffer` 32 → 48 B w strukturach statycznych: xHCI `controllers[8]` **+207 040 B** (w `.data` już na
R2; dominują `scratchpad_buffers[1023]` × 8 kontrolerów × 16 B = 130 944 B oraz deskryptory urządzeń/HID/pierścieni i
`enum_zatrzymane` + `dma_terminalny` per urządzenie i kontroler), `g_virtio_devices` +6 144 B (parkowanie 8 × 48 B ×
16 urządzeń), sterowniki VirtIO +384…448 B, OHCI/HDA/AC97 drobne. Możliwe ograniczenie (niewdrożone, wymaga decyzji): spakowanie
`DmaBuffer` do 40 B (`page_count` 32-bit + `stan` + `wynik`) albo tablica scratchpadów jako jeden deskryptor ciągły —
zmiana ABI struktur sterowników poza zakresem tej korekty.

| Weryfikacja | Wynik |
|---|---|
| granica 0xE00000 (bramka `granica_obrazu`) | PASS, margines 188 416 B |
| pula PT 8 wpisów (`pt/przeglad_pt.sh`, 10 496 baz) | maks. 8 dla VR i R2; odrzuceń 0; histogram VR {6: 53, 7: 3 303, 8: 7 140} |
| W^X z ELF | 124/0 |
| R1B kontrakt wejścia | PASS=201 FAIL=0, skan 0 |
| audyt stosu (twardy 6 144 / ostrzeżenie 3 072) | SUKCES; 39 funkcji > 3 072 B — lista identyczna z R2; maks. 5 536 B (`MenedzerZadan::Model::zastosuj`) |
| brak instrumentacji diagnostycznej | napisy diag 0, makra `-D…DIAG…` 0; dopasowania symboli 12 = **identycznie jak R2** (produkcyjne `VmmDiag*` i `epoka*` składacza, nie nakładka) |
| hak hosta | `BURSZTYN_DMA_HOST_TEST`/`BURSZTYN_STOS_HOST_TEST` w logu budowy: 0 |
| ostrzeżenia kompilatora | 29 (jak R2) |
| napis BOOT-SAFE | obecny (1) |

## 13. Plan redukcji rozmiaru nakładki diagnostycznej (bez implementacji)

Pomiar (tylko odczyt): ELF diagnostyczny KVM-3 v5 (`6s5a-kvm3-v5/diag-v5`, `__kernel_end` 0xDFC000) względem
produkcji BOOT-SAFE (`prod-6s5a-bs`, 0xD9B000). Przyrost nakładki: `.bss` **+576 197 B**, `.text` +61 965 B, reszta
< 2 KiB. Główni konsumenci: `Diag6s4::obraz` **524 288 B** (91%), `Diag6s5a::ramki_kodu` 32 768 B, `Diag6s5a::ta/tb`
2 × 8 000 B, `Diag6s5a::przebieg()` 19 598 B kodu.

Bilans: produkcja VIRTIO-R kończy się na 0xDD2000; nakładka v5 bez zmian dałaby ok. 0xDD2000 + 0x63000 ≈ **0xE35000**
— przekroczenie granicy o ok. 217 KiB (bramka odrzuci link). Wymagana redukcja nakładki ≥ ~220 KiB + rezerwa.

Plan (do wdrożenia w osobnej fazie portu nakładki, po akceptacji):

1. **`Diag6s4::obraz` (512 KiB) poza obraz jądra**: przydział z PMM po publikacji HHDM (wzorzec magazynu v5:
   `pa/rozmiar/strony/stan_alokacji`), z jawnym trybem „niedostępny” przed publikacją; alternatywnie zmniejszenie
   rozdzielczości migawki (bitmapa 1 bit/ramkę zamiast bajtu: 64 KiB). Sam ten krok przywraca margines > 300 KiB.
2. `ramki_kodu` (32 KiB) → bitmapa albo ten sam przydział PMM; `ta/tb` → jeden bufor współdzielony (−8 000 B).
3. Kod: `Diag6s5a::przebieg()` i scenariusze tylko w wariancie wybranym makrem scenariusza (odcięcie nieużywanych przez
   `--gc-sections` już działa; podział na jednostki per scenariusz).
4. Bramka rozmiaru w skrypcie budowy nakładki: przewidywany `__kernel_end` z `nm` produkcji + budżet nakładki, odmowa
   przed linkiem diagnostycznym; budżet nakładki zapisany w manifeście.
5. Port musi uwzględnić nowe źródła (dma.cpp `rozlicz`, `DmaBuffer` 48 B, parkowanie VirtIO) — łatki v5 na `pmm.cpp`
   i sterowniki nie mają zastosowania bez przeglądu (BOOT-SAFE §10).

Żaden z kroków nie został zaimplementowany.

## 14. Ograniczenia i blokery

| # | Ograniczenie / bloker | Konsekwencja |
|---|---|---|
| O1 | **HOST PASS IS NOT NATIVE PASS.** Brak wykonania natywnego nowego artefaktu (zakaz QEMU/KVM/TCG w tej fazie) | wymagana natywna akceptacja (osobna faza) |
| O2 | Prawo zwolnienia = kontrakt kodu (`wlasciciel == this`), nie ochrona pamięci; demonstracja: deskryptor sfałszowany na stronie modułu MB2 jest przyjmowany przez PMM zgodnie z semantyką R1A (`ZYCIE_DO_ZWOLNIENIA_PRZEZ_KONSUMENTA`) — dlatego przypadek usunięto z testu anomalii | ochrona przed kodem wrogim w Ring 0 poza zakresem; V2 pilnuje zapisów pól tożsamości |
| O3 | Wskaźnik `wlasciciel` wymaga, by właściciele nie kopiowali żywych deskryptorów przez wartość (przegląd: brak); kopia nie zwolni (fail-closed: wyciek, nie podwójne zwolnienie) | przyszłe zmiany sterowników muszą używać `dma_przenies` |
| O4 | Parkowanie VirtIO ograniczone do 8; przepełnienie nieosiągalne przy obecnych sterownikach (§6), ale gdyby wystąpiło — utrata tożsamości przy zmiennej lokalnej, ramki zajęte | brak ponownego użycia; brak globalnej kwarantanny (zakaz) |
| O5 | Wyciszenie VirtIO opiera się na odczycie statusu 0 (specyfikacja); urządzenie wadliwe raportujące 0 przy aktywnym DMA nie jest wykrywalne bez IOMMU (zakaz) | ryzyko sprzętowe udokumentowane |
| O6 | xHCI: enumeracja „niebezpieczna” (X3), restart kontrolera terminalnego (X4), AC97 platforma (A1) i integracja loadera (L3) — wykrycie mutantów wyłącznie strukturalne | luka pokrycia behawioralnego, nie bloker |
| O7 | Podział `test-virtio-pci` na procesy: brak wykrywania UAF między przypadkami (§8) | pokrycie sanityzera nie jest identyczne z jednym procesem; jednoprocesowy przebieg przekracza budżet (BLOCKED 782 MiB na HEAD) |
| O8 | Zmiana kontraktu względem R/R2: drugie jawne zwolnienie deskryptora zatrzymanego nie zwalnia (wcześniej zwalniało po publikacji HHDM); pamięć zatrzymana do restartu | świadoma (dyrektywa: brak automatycznych ponowień, terminalny nie staje się zwalnialny); ścieżka odzysku = 6-S.5b |
| O9 | Błąd istniejący na HEAD: testy xHCI nie linkowały się (`powiadomienie_systemowe`, 5ec2065) — naprawione w testach, nie w produkcji | pozycja dla właściciela: regresja w historii od 5ec2065 do 06ded47 nieweryfikowana przez te cele |
| O10 | HDA/OHCI bez zmian: wariant void na deskryptorze właściciela; brak propagacji wyniku do stanu kontrolera (HDA nie staje się terminalny po nieudanym zwolnieniu, ale ponowny przydział jest odmawiany przez `dma_allocate`) | bezpieczne fail-closed; ewentualna diagnostyka — przyszła faza |

Blokerów uniemożliwiających bezpieczną korektę sterownika: **brak**.

## 15. Inwentarz zmian

Zmodyfikowane (33):

| Plik | Zmiana |
|---|---|
| `Makefile` | `test-virtio-pci`, `STARTUP_HOST_*`, `test-virtio-input-forensic-host`: `sterowniki/dma.cpp` + `-DBURSZTYN_DMA_HOST_TEST` (tylko cele hosta; flagi jądra bez zmian) |
| `sterowniki/dma.h`, `sterowniki/dma.cpp` | kontrakt stanu §2 |
| `sterowniki/virtio/virtio_pci.h/.cpp` | flaga wyciszenia, parkowanie, urządzenie terminalne |
| `sterowniki/virtio/virtqueue.h/.cpp` | `virtio_dma_przydziel/zwolnij/zaparkuj`, `virtqueue_destroy → bool` |
| `sterowniki/virtio/virtio_{blk,net,input,rng,gpu}.h/.cpp` | deskryptory u właścicieli, wynik w teardown, reset przed zwolnieniem po odrzuceniu DRIVER_OK |
| `sterowniki/usb/xhci.cpp`, `xhci_enumeration.inc`, `xhci_ring.h/.cpp` | §3 poz. 7–24 |
| `sterowniki/dzwiek/ac97.cpp` | §3 poz. 25 |
| `jadro/fs/loader.cpp`, `jadro/mm/stos_jadra.h/.cpp` | §7 |
| `testy/test_virtio_pci.cpp` | fikstura PMM/mock z kontraktem, `BURSZTYN_HOST_TEST_DOKLADNIE`, 8 nowych przypadków, `static_cast<void*>` w `memset` |
| `testy/test_virtio_input_activation.inc` | publikacja HHDM w fiksturze PMM |
| `testy/test_xhci_physical_mouse.cpp`, `testy/test_xhci_pointer.cpp` | atrapa DMA z kontraktem, atrapa `powiadomienie_systemowe`, `dma_ownership_tests` |
| `testy/test_dzwieku_loader.cpp` | atrapa `stos_jadra_slot_terminalny` |
| `testy/test_6s5a_boot_safe_r_host.cpp` | przypadek `dma-zatrzymany` → kontrakt terminalny |
| `testy/test_6s5a_boot_safe_r_struktura.py`, `testy/test_6s5a_boot_safe_r2_struktura.py` | sprawdzenia DMA na `rozlicz()` |

Nowe (7): `jadro/fs/wybor_slotu_procesu.h`, `testy/test_virtio_r_dma.inc`, `testy/test_6s5a_virtio_r_host.cpp`,
`testy/test_6s5a_virtio_r_struktura.py`, `testy/dma_atrapa_kontraktu.h`, `narzedzia/brb/mutanty_virtio_r.py`, ten raport.

Bez zmian: BRB (interfejsy, nazwa), granice Ring 3, PZB, Tarcza, instalator, aktualizacje, HDA, OHCI, AHCI, e1000,
`docs/brb/faza-6-s-5a-boot-safe-r2.md` (wersja właściciela).

## 16. Dowody (`.brb-build/6s5a-virtio-r/`)

| Katalog | Zawartość |
|---|---|
| `vpci/baza-1` | HEAD: pomiary kompilacji per jednostka, przebieg jednoprocesowy BLOCKED 782 MiB, przebieg per przypadek |
| `vpci/virtio-r-{2..5}` | budowy VIRTIO-R; `virtio-r-5` = ostateczna (`osobno-5.tsv`, `wykonanie-osobno-5`) |
| `reg/` | regresja-1/2/3 (+ `out/`, `host/`) |
| `head-xhci/` | dowód błędu istniejącego na HEAD (`head-xhci-1` NIEWAŻNY: page cache `git archive`; `head-xhci-2` ważny) |
| `host/loader-1` | test loadera + struktura |
| `mutanty/` | mutanty-1 (NIEWAŻNA), mutanty-2, mutanty-3 (ostateczna), mutanty-4 (X1–X4) |
| `dev/skladnia-2` | składnia jądra |
| `prod-src/`, `prod/`, `prod-budowa-1`, `elf/`, `pt/` | build produkcyjny §12 |

Wszystkie obciążenia: MemoryHigh 768M, MemoryMax 1G, swap 0, `-j1`, sekwencyjnie, jedno obciążenie naraz.

## 17. Prośba o akceptację

Proszę właściciela o akceptację VIRTIO-R w zakresie hostowym. Fazy 6-S.5a i ZT-12 nie są zamykane. Nowy artefakt nie ma
dowodu natywnego (HOST PASS IS NOT NATIVE PASS).
