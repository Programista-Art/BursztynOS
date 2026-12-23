# Faza 6-S.5a-BOOT-SAFE-R2 — ograniczone domknięcie własności ramek zatrzymanych

Korekcyjna kontynuacja BOOT-SAFE-R (nie nowa faza). Wyłącznie host. **Nie uruchamiano QEMU, KVM ani TCG.** Bez commitów,
pushy i scaleń. Faza 6-S.5a i ZT-12 pozostają otwarte. Raport BOOT-SAFE-R (`faza-6-s-5a-boot-safe-r.md`, SHA-256
`aef2f0c8…`) i dowody `.brb-build/6s5a-boot-safe-r/` zachowane bez zmian; dowody R2 w `.brb-build/6s5a-boot-safe-r2/`.

**COUNTERS ARE NOT OWNERSHIP METADATA. REFUSAL IS NOT PROOF OF OWNERSHIP. UNKNOWN IS NOT RELEASED.**

## 1. Punkt wyjścia i status

| Pozycja | Wartość |
|---|---|
| Gałąź / HEAD | `feature/bootloader` / `8803a5d6435dabc93e36f2d1a811a7ac7c1bde69` (zgodny z oczekiwanym) |
| Stan wyjściowy | niezatwierdzona implementacja BOOT-SAFE-R (R-B1 zaakceptowane, R-A1 PARTIAL) |
| F1 tożsamość ramki przy odmowie przywrócenia mapowania (grafika, stos Ring 0) | **POTWIERDZONY → POPRAWIONY** |
| F1b stos Ring 0 częściowo zniszczony a scheduler / ponowne użycie | **POTWIERDZONY → POPRAWIONY** |
| F2 semantyka wyniku nieznanego / odmowy bez dowodu własności | **POTWIERDZONY → POPRAWIONY** |
| F3 kwarantanna odpieczętowanej ramki kodu z aliasem HHDM W=1 | **ZGODNA Z KONTRAKTEM — uzasadnione odrzucenie korekty** (wydzielono testowalne przejście, bez zmiany semantyki dla ZACHOWANA) |
| F4 DMA | **brak nowej osiągalnej regresji**; ograniczenia zachowane i doprecyzowane dla VIRTIO-R |
| Testy hosta / regresje dotknięte | **PASS** (§8) |
| Mutanty skupione | **26/26 wykrytych** (§9) |
| Build produkcyjny | **rc=0**, granica/PT/W^X/R1B/stos/diag PASS, nowy ELF `9b1bfb43…` (§10) |
| Wykonanie natywne | **NOT RUN** |

## 2. F1 — utrata tożsamości ramki przy nieudanym przywróceniu mapowania

### Dowód ze źródła (stan R)

`jadro/mm/wlasnosc_ramek.h` (R), `zwolnij_strone_zmapowana`:

```cpp
const uint64_t pa = o.odmapuj(va);          // liść usunięty - PA tylko w zmiennej lokalnej
const Skutek s = skutek(o.zwolnij(pa));
b.dolicz(s);
if (s == Skutek::ZACHOWANA && !o.przywroc(va, pa)) ++b.utracone_mapowania;   // PA ginie, zostaje licznik
```

Wołający (`bufor_grafiki_zwolnij_sprawdzone`, `stos_jadra_zwolnij_sprawdzone`) nie zapisywali PA nigdzie poza
mapowaniem. Przy porażce `przywroc` (`VmmMapujNowaStroneJadra`) jedynym śladem był licznik — **tożsamość ramki zajętej w
PMM tracona**. Stos (R): `g_metryki[pid] = {}`; jeśli przywrócenie się nie udało, VA było wolne i kolejny
`stos_jadra_przydziel(pid)` mapował nowe ramki — **slot z nierozstrzygniętą ramką ponownie używany**.

### Osiągalność

- Warunek wstępny: PMM odmawia zwolnienia ramki zarządzanej przez właściciela. Po publikacji HHDM `ZATRZYMANA_BEZ_SANITYZACJI`
  jest dla ramek ZWYKLA nieosiągalna (niezmiennik BOOT-SAFE), `PMM_NIEGOTOWY` też — więc ścieżka wymaga wcześniejszego
  naruszenia niezmiennika (metadane właściciela wskazują ramkę cudzą/strefy kodu).
- **Przy tym warunku porażka przywrócenia jest deterministyczna dla `ODMOWA_STRAZNIKA`:** ramka w stanie strefy kodu ≠ ZWYKLA,
  a polityka `mapuj_strone_wewnetrznie` (`RamkiKodu::mapowanie_dozwolone`, `default: return false`) odrzuca KAŻDE mapowanie
  takiej ramki — `przywroc` zawsze zwraca false i PA ginie.
- Klasyfikacja: **osiągalny warunkowo** (po naruszeniu niezmiennika), wynik deterministyczny — defekt rzeczywisty.

### Korekta (najmniejsza bezpieczna, metadane lokalne właściciela)

- `zwolnij_strone_zmapowana` (z przywracaniem) **usunięta**; nowa `WlasnoscRamek::zwolnij_strony_zmapowane` (ten sam
  nagłówek, czysta logika) **nie mapuje niczego ponownie** — tożsamość nie zależy od powodzenia mapowania.
- `WlasnoscRamek::RekordZasobu` — jeden rekord terminalny **na zasób** (slot grafiki: `rekordy[48]` w
  `bufory_grafiki.cpp`; slot stosu: `g_stosy_zatrzymane[PZB_MAKS_PROCESOW]` w `stos_jadra.cpp`; ~3,6 KiB BSS łącznie):
  `terminalny`, `wlasnosc` = **dokładne** VA, PA, wynik PMM i skutek ramki nieprzyjętej; `anomalia` = pierwsza anomalia
  (diagnostyka); `pozostawione` = liczba stron nietkniętych.
- Algorytm: strona po stronie odmapowanie → zwolnienie. ZWOLNIONA → dalej. ANOMALIA → licz, zapisz pierwszą, zasób
  terminalny, dalej (bez ponownego mapowania). **ZACHOWANA / NIEROZSTRZYGNIETA → tożsamość do rekordu, zasób terminalny,
  STOP**: strony za nią nie są dotykane, więc ich istniejące mapowania (VA → PA w tablicy slotu) pozostają ich
  metadanymi. Dzięki STOP jeden rekord na zasób wystarcza — bez globalnego rejestru i bez nowej kwarantanny.
- Zasób terminalny nie jest przetwarzany ponownie (kontrola na początku; brak automatycznych ponowień, brak podwójnych
  zwolnień).
- **Grafika:** slot terminalny zachowuje `rozmiary[i] != 0` → alokatory go pomijają (nigdy nie wraca do puli); `zajete` i
  `GraphicsPerf::freed` tylko o strony zwolnione; `bufory_grafiki_rekord(slot, &kopia)` do diagnostyki/testów.
- **Stos Ring 0:** `stos_jadra_przydziel` odmawia slotu terminalnego **przed** jakąkolwiek alokacją i mapowaniem (VA
  ramki nieprzyjętej jest wolne — mapowanie nad nim zgubiłoby jej tożsamość); `stos_jadra_rekord(pid, &kopia)`.
- Licznik `utracone_mapowania` usunięty; statystyki grafiki: `ramki_nierozstrzygniete` w jego miejsce.
- Metadane diagnostyczne nie dają uprawnień: żaden kod nie używa rekordu do mapowania, dostępu ani zwalniania (U/K1–K3).

## 3. F1b — scheduler a porażka stosu Ring 0 (niezależnie od porażki przestrzeni)

### Dowód (stan R)

`scheduler.cpp` `OpsSprzatania::zakoncz()` wołał **`void stos_jadra_zwolnij(pid)`**, a `SprzatanieProcesu::wykonaj`
po `o.zakoncz()` bezwarunkowo zwracał `Zakonczono` → slot procesu `PROCES_PUSTY`, PID do puli, mimo stosu częściowo
zniszczonego. (Porażka przestrzeni — wynik 4 — była już obsłużona: `BladTerminalny`, `zakoncz` niewołane.)

### Korekta

- `sprzatanie_procesu.h`: kontrakt `bool zakoncz()`; `false` → `BladTerminalny` z `etap_bledu = Gotowe`, jeden log,
  bez ponowień (slot `KONCZACY` nigdy nie wraca do puli, PID i generacja nieużywane).
- `scheduler.cpp`: `zakoncz()` = `stos_jadra_zwolnij_sprawdzone(pid)`; przy porażce `baza_stosu_jadra` zostaje w
  zasobach; log terminalny rozróżnia `etap=stos-ring0`.
- Wrapper `void stos_jadra_zwolnij` pozostaje wyłącznie dla ścieżek błędów loadera — slot i tak jest terminalny
  (przydział odmawia), więc powrót wrappera nie czyni stosu ponownie używalnym.

## 4. F2 — wynik nieznany i odmowa bez dowodu własności

### Dowód (stan R)

`skutek()` (R): `ODMOWA_STRAZNIKA`, `PMM_NIEGOTOWY` → ZACHOWANA (odmowa traktowana jak dowód własności); wartość spoza
kontraktu → **ANOMALIA** → wszyscy konsumenci zerowali metadane (SHM `fizyczne[p] = 0`, wskaźniki sterowników, deskryptor
DMA, liść procesu usunięty). Kolejność sprawdzeń w `pmm.cpp` (`PmmZwolnijRamke`, linie 2106–2134): `PMM_NIEGOTOWY` zwracane
przed jakąkolwiek walidacją ramki; `ODMOWA_STRAZNIKA` — ramka zarządzana i zajęta, ale w stanie strefy kodu ≠ ZWYKLA (pod
władzą strefy kodu, nie wołającego).

### Korekta: cztery rozłączne klasy (`WlasnoscRamek::Skutek`)

| Klasa | Wyniki | Co potwierdza PMM | Obowiązek właściciela |
|---|---|---|---|
| ZWOLNIONA | `ZWOLNIONA` | ramka wyzerowana i wolna | usuń metadane, rozlicz |
| ZACHOWANA | `ZATRZYMANA_BEZ_SANITYZACJI` | zarządzana, zajęta, nie strefa kodu, niezwolniona | zachowaj tożsamość, zasób terminalny |
| ANOMALIA | `JUZ_WOLNA`, `NIE_ZARZADZANA`, `ADRES_NIEPOPRAWNY` | ramka NIE jest zajętą ramką zarządzaną | usuń metadane, licz osobno, bez ponownego zwalniania/mapowania |
| **NIEROZSTRZYGNIETA** | `PMM_NIEGOTOWY`, `ODMOWA_STRAZNIKA`, **każda inna wartość** | nic o własności wołającego | zachowaj tożsamość **wyłącznie diagnostycznie**, zasób terminalny, bez ponowień, bez mapowania |

`tozsamosc_zachowana(s)` = ZACHOWANA ∨ NIEROZSTRZYGNIETA; `Bilans::nierozstrzygniete`, `utrzymane()`, `calkowite()`
wymaga zera we wszystkich trzech klasach niezwolnionych. Kontrakt PMM bez zmian (te same 7 wartości, ta sama kolejność).

Konsumenci (każdy sprawdzony testem strukturalnym K5 — kto rozpoznaje ZACHOWANA, obejmuje też NIEROZSTRZYGNIETA):
SHM (`ramki_nierozstrzygniete` w obiekcie + licznik globalny, PA zostaje), wskaźniki e1000/AHCI/HDA (`utrzymane()`), DMA
(deskryptor zostaje, `dma_bufory_nierozstrzygniete()`), hierarchia procesu (liść i tablica zostają; wynik 4), strony jądra
(rekord terminalny), ramka kodu (kwarantanna strefy kodu, §5).

Hierarchia procesu (bez zmian algorytmu): liść wraca jako przypisanie lokalnej kopii `wpis` — nie może się nie udać, bez
VMM i bez alokacji; przestrzeń niezarejestrowana, nieaktywna, pod `BlokadaVMM` — żaden obserwator nie widzi chwili bez
liścia, więc nie jest to „ponowne mapowanie z powodu nierozstrzygnięcia”, tylko zachowanie istniejącego wpisu w
terminalnej przestrzeni (scheduler: `BladTerminalny`, przestrzeń nigdy nieaktywowana).

## 5. F3 — kwarantanna odpieczętowanej ramki kodu z zapisywalnym aliasem HHDM

Ścieżka: `zwolnij_odwolanie_kodu` → licznik 0 → `RamkiKodu::odpieczetuj` (K15: brak obcego liścia U; HHDM spójny →
`przywroc_aliasy_rw`: W=1 aliasom HHDM i tożsamości, stan ZWYKLA) → `PmmZwolnijRamke` odmawia → KWARANTANNA.

| Pytanie | Odpowiedź (dowód) |
|---|---|
| Alias wykonywalny? | **Nie.** Liść U procesu usunięty przed odwołaniem; licznik 0; K15 wyklucza obcy liść U pod VA = PA; aliasy nadzorcy mają NX (`przywroc_aliasy_rw` zmienia tylko W; test: P, W, NX, bez U) |
| Alias dostępny dla użytkownika? | **Nie.** Jak wyżej; HHDM i tożsamość to liście nadzorcy (U=0) |
| Licznik pozwala na dalszy dostęp? | **Nie.** `dodaj_odwolanie`/`usun_odwolanie` wymagają ZAPIECZETOWANA → `STAN`; `mapowanie_dozwolone(KWARANTANNA, *)` = false dla wszystkich 8 kombinacji U/W/X (polityka każdego mapowania) |
| Powrót do alokatora? | **Nie.** Straznik PMM: `zwolnienie_do_pmm_dozwolone` tylko ZWYKLA; ramka nadal zajęta w PMM, więc `ZaalokujRamke*` jej nie wyda; `rozpocznij_inicjalizacje`/`pieczetuj`/`odpieczetuj`/`porzuc_inicjalizacje` → `STAN` |
| Zgodność z kontraktem strefy kodu? | **Tak.** Kontrakt (`ramki_kodu.h`): W^X dotyczy ramek z mapowaniem wykonywalnym; ZAPIECZETOWANA = brak zapisywalnych aliasów dopóki istnieje U+X. Po odpieczętowaniu ramka legalnie jest ZWYKLA z RW+NX (jak każda ramka danych); KWARANTANNA tylko blokuje jej dalszy cykl. Istniejący kontrakt już dopuszcza KWARANTANNA z W=1 (np. `pieczetuj` po częściowym `przywroc_aliasy_rw`). Audytor offline (`migawka_6s5a.py`) sprawdza, że liście U+X wskazują stan 3 — kwarantanna bez U+X nie jest naruszeniem; brak reguły „W=0 dla KWARANTANNA”, więc **nie potrzeba wyjątku audytora** (żadnego nie dodano) |

Warunki konieczne (utrzymywane): licznik 0, brak liścia U ramki w jakiejkolwiek przestrzeni, aliasy nadzorcy NX, stan
KWARANTANNA trwały. **Korekta semantyki: nie.** Zmiana mechaniczna: przejście ZWYKLA→KWARANTANNA wydzielone do
`RamkiKodu::kwarantanna_po_odmowie_pmm` (testowalne na hoście; stan ≠ ZWYKLA i ≠ KWARANTANNA nie jest przejmowany) i
objęcie nim także NIEROZSTRZYGNIETA (wcześniej ANOMALIA → tylko log, ramka zostawała ZWYKLA bez właściciela).
W^X niezmienione; historyczne wyniki audytów niezmienione.

## 6. F4 — DMA (ograniczone)

- Nowa semantyka (`dma_release_wynik`): ZACHOWANA i NIEROZSTRZYGNIETA zostawiają deskryptor; ZWOLNIONA/ANOMALIA zerują.
- **Dodatkowej osiągalnej regresji brak**: przed R każdy wynik zerował deskryptor; wołający, którzy nadpisują strukturę po
  `dma_release`, tracą teraz tę samą informację co wcześniej (nic gorszego). Brak pętli „zwalniaj, aż deskryptor pusty”
  (przegląd wszystkich 27 wywołań `dma_release`); ponowne `dma_release` na zachowanym deskryptorze jest jawnym ponowieniem,
  PMM nie zwolni ramki wolnej (wynik JUZ_WOLNA, bez podwójnego zwolnienia).
- **Nie twierdzimy, że ścieżki własności DMA są domknięte.** Zachowane ograniczenia (R §11): xHCI, VirtIO, AHCI (polityka
  „silnik niezatrzymany → nie zwalniaj”), loader (wynik 4 porzucany przez `posprzataj_przestrzen_po_bledzie`), 30 wycofań
  nieopublikowanych przydziałów.
- **Korekty wymagane w przyszłym etapie VIRTIO-R** (ownership-sensitive, niewykonane):
  1. `dma_allocate` wykonuje `*out = {}` bezwarunkowo — nadpisuje deskryptor zachowany; wymaga odmowy dla deskryptora
     niepustego albo jawnego wyniku zwolnienia u wołającego.
  2. `virtqueue.cpp` `virtq_dma_free`, `virtio_blk.cpp` `blk_dma_free`, `virtio_net/input/rng/gpu` (linie z
     `dma_release(&dma)` na deskryptorze tymczasowym): wynik i deskryptor porzucane; pola właściciela (vaddr/paddr/pages)
     muszą zostać przy wyniku ≠ ZWOLNIONA.
  3. `xhci_ring.cpp` `xhci_command_ring_destroy` (`*ring = {}`), `xhci.cpp:757` (`d = XhciDevice{}`), `xhci.cpp:527–532`
     (kontroler), `xhci_enumeration.inc` — wynik i deskryptory porzucane; stan terminalny urządzenia potrzebny.
  4. `ac97.cpp` `dma_zwolnij` (`*d = {}`), `hda_transport.cpp` `dma()/release()`, `ohci.cpp` `allocate32` — jak wyżej.
  5. Stan terminalny sterownika po zachowaniu (brak ponownej inicjalizacji na tym samym deskryptorze).

## 7. Kolejność blokad i przerwania (bez zmian względem R)

Nowy kod nie bierze blokad: grafika i stos wołają VMM (własna `BlokadaVMM`, cli) i PMM (własna `BlokadaPMM`) osobno, bez
zagnieżdżenia; kwarantanna kodu pod `BlokadaVMM` → PMM (VMM → PMM). Brak alokacji i rekursji logowania pod blokadami
własności (`serial_hex` stosu poza blokadami; `log_ramek_kodu` jak dotąd). Rekordy zapisywane tylko przez właściciela,
jeden CPU. Porażka sprzątania nie publikuje niespójnej własności: rekord terminalny jest kompletny zanim funkcja wróci,
slot grafiki zachowuje `rozmiary[i]`, scheduler przechodzi w `BladTerminalny` w tym samym kroku.

## 8. Testy hosta i regresje dotknięte

Wszystko pod uruchamiaczem (MemoryHigh 768M, MemoryMax 1G, swap 0, g++ 13, `-j1`, sekwencyjnie), sanityzery włączone.

**Nowy `testy/test_6s5a_boot_safe_r2_host.cpp`** — kod produkcyjny: `wlasnosc_ramek.h`, `bufory_grafiki.cpp`,
`stos_jadra.cpp` (hak COM1 `BURSZTYN_STOS_HOST_TEST`, w jądrze niezdefiniowany — K7), `sprzatanie_procesu.h`,
`ramki_kodu.h`, `dma.cpp`. Kompilacja z `-Wno-shadow` (produkcyjny `stos_jadra.cpp` ma globalny i lokalne `stack_top`;
jądro nie buduje z `-Wshadow`). **1181 OK / 0 FAIL**:

| Wymaganie | Pokrycie |
|---|---|
| odmowa zwolnienia + porażka przywrócenia | grafika i stos z atrapą odrzucającą KAŻDE mapowanie: tożsamość w rekordzie, **zero wywołań mapowania** |
| zachowanie dokładnej tożsamości PA | `rekord.wlasnosc.{va, pa, wynik}` dla 5 wyników (ZATRZYMANA, PMM_NIEGOTOWY, ODMOWA, 7, 99) × pierwsza/środkowa/ostatnia strona |
| częściowe sprzątanie | strony przed: zwolnione i odmapowane; strona odmówiona: odmapowana, zajęta, niemapowana; strony za: nietknięte, mapowanie = PA |
| slot grafiki terminalny nie wraca | po ustąpieniu przyczyny: brak ponowienia, kolejne alokacje omijają slot, rekord nienaruszony |
| slot stosu terminalny nie wraca | `stos_jadra_przydziel` odmawia bez alokacji i mapowania; wrapper void bez skutku; inny PID nienaruszony; slot zwolniony w pełni wraca |
| wynik nieznany | klasyfikacja 7/8/99/0xFFFFFFFF; wskaźnik, DMA, hierarchia (liść i tablica), SHM (C), strony jądra |
| anomalia bez nieuprawnionego mapowania | grafika/stos/strony: zero mapowań, rekord diagnostyczny, zasób terminalny |
| powtórne sprzątanie bez podwójnego zwolnienia | liczniki prób per PA, wyrocznia podwójnego zwolnienia = 0 |
| kwarantanna kodu i efektywne uprawnienia | pełny łańcuch `usun_odwolanie` → `odpieczetuj` → `kwarantanna_po_odmowie_pmm`; aliasy P+W+NX bez U; 8 kombinacji polityki odrzuconych; `dodaj/usun_odwolanie`, `pieczetuj`, `odpieczetuj`, `rozpocznij/porzuc_inicjalizacje` → STAN; straznik PMM odmawia; idempotencja; stan inny niż ZWYKLA nieprzejmowany |
| propagacja do właściciela | maszyna stanów (stos niezwolniony → `BladTerminalny`/`Gotowe`, jeden log, bez ponowień) + integracja z produkcyjnym `stos_jadra_zwolnij_sprawdzone` |

**Zmienione:** `test_6s4_cykl_shm_host.cpp` (kontrakt `bool zakoncz()`; cztery klasy w scenariuszach R-A1; nowe: SHM wynik
nieznany pierwsza/środkowa, przestrzeń z liściem `PMM_NIEGOTOWY`/99 → wynik 4 → stan terminalny bez ponowień; reset
licznika `shm_ramki_nierozstrzygniete` w fiksturze) — **2019 OK / 0 FAIL, naruszenia 0 (F1/F2 PASS)**;
`test_6s5a_boot_safe_r_host.cpp` (sekcja przywracania mapowania i scenariusze grafiki z przywróceniem usunięte —
zastąpione testem R2; klasyfikacja ODMOWA/PMM_NIEGOTOWY/nieznany → NIEROZSTRZYGNIETA); `test_6s5a_boot_safe_r_struktura.py`
(nowa funkcja szablonu, `utrzymane()`); `test_6s5a_boot_safe_struktura.py` (S6b akceptuje przejście z `ramki_kodu.h`).
**Nowy `test_6s5a_boot_safe_r2_struktura.py`** K1–K7 — **24 PASS / 0 FAIL**.

**Regresje dotknięte** (`regresja/regresja.sh`, wybór wg plików dołączających zmienione źródła): 4C-S W^X, 4C-S2 ramki
kodu + audyt tablic (`ramki_kodu.h`), R1B, blokady init wejścia, BRB-4B, loader BUR (`pamiec.h`), punkt audio + AHCI,
HDA tone, splash production path (`hda.cpp`, `bufory_grafiki.h`), menedżer zadań i naprawa dźwięku (`stos_jadra.h`), R1A
PMM, BOOT-SAFE host/granica/struktura, IST, SHM, BOOT-SAFE-R host/struktura, BOOT-SAFE-R2 host/struktura.
Przebiegi: `regresja-1` — wynik FAIL, ale log obcięty (`tee /dev/stderr` w kroku R2 otwierał log z obcięciem) → krok
poprawiony; `regresja-2` — 19/20 PASS, **FAIL SHM: błąd fikstury testu** (licznik globalny nowej klasy niezerowany między
scenariuszami — nie kod produkcyjny) → poprawiona fikstura; `regresja-3-shm` — **NIEWAŻNY** (błąd infrastruktury skryptu:
brak definicji `krok`, test nieuruchomiony; plik `regresja-3-shm.NIEWAZNY.txt`); `regresja-4-shm` — SHM 2019/0 PASS.
**Wynik: 20/20 PASS.** Nieuruchamiane: `test-virtio-pci` (osobno, plan R §12.3), kompozytor/powitanie (nie dołączają
zmienionych plików).

## 9. Mutanty (`narzedzia/brb/mutanty_boot_safe_r2.py`)

26 mutantów odtwarzających wykryte defekty; wyrocznie Q (test R2), C (SHM), T (struktura R), U (struktura R2),
K (składnia jądra — tylko NIEWAŻNY). Linia bazowa PASS. **25 ZABITY + 1 ZABITY-SANITYZER, 0 przeżyło, 0 NIEWAŻNY / TIMEOUT
/ INFRA.**

| Defekt | Mutanty |
|---|---|
| tożsamość tylko w liczniku / brak STOP / ponowienie terminalnego / anomalia | M1–M5 |
| nieznany jako anomalia, odmowa jako dowód własności, tożsamość tylko dla ZACHOWANA, `calkowite`, liść | M6–M10 |
| SHM / DMA nierozstrzygnięte | M11–M13 |
| slot grafiki wraca do puli, przywracanie mapowania (grafika, stos), rozliczenie, przydział slotu terminalnego, kasowanie rekordu | M14–M19 |
| scheduler / maszyna stanów ignoruje stos | M20–M21 |
| kwarantanna kodu (tylko ZACHOWANA, bez stanu, dowolnego stanu) | M22–M24 |
| AHCI/e1000 tylko `zachowane` | M25–M26 |

Kampania R (`mutanty_boot_safe_r.py`, 45/45) jest związana ze źródłami R (wzorce `zwolnij_strone_zmapowana` itd.) —
historyczna, niepowtarzana i niezmieniana.

## 10. Build produkcyjny

Skrypty `wypakuj.sh`, `buduj_prod.sh`, `artefakty.sh`, `elf/weryfikuj_elf.sh`, `pt/przeglad_pt.sh` (kopie R ze ścieżkami
R2). Drzewo `prod-src` = HEAD `8803a5d` + nakładka 27 plików (`prod-nakladka.sha256`). GCC 13, `make -j1` +
`audit-stos-jadra`, pod uruchamiaczem (`prod-budowa-1`: wynik OK, szczyt obciążenia 394 MiB, swap 0). Budowa rc=0, audyt rc=0.

| Pozycja | R2 | R (porównanie) |
|---|---|---|
| ELF SHA-256 | `9b1bfb43eb5540ae5005a07108e9e2ca0d7c310eb40046f83bf663218c9669cd` | `b79f1642…` |
| stripped SHA-256 | `3717cfa1c457cd4108205acdcb16c3878dece9396814597816c3733d186d0e39` | `64e6d39e…` |
| rozmiar ELF / stripped | 14 735 624 / 9 402 288 B | 14 736 056 / 9 402 288 B |
| `__kernel_end` | 0xD9E000 | 0xD9C000 |
| granica 0xE00000 | PASS, margines **401 408 B** | 409 600 B |
| pula PT okna obrazu | `st_pt_okna_obrazu` 0x8000 (8 stron); przegląd 10 496 baz, maks. **8**, odrzuconych 0 | maks. 8 |
| W^X z ELF (4C-S) | 124 sprawdzenia, 0 błędów | — |
| kontrakt wejścia R1B | PASS=201 FAIL=0, skan 0 | — |
| stos jądra | twardy limit 6144 B: brak przekroczeń; 39 funkcji > 3072 B (ostrzeżenie, jak dotąd); maks. 5536 B (`MenedzerZadan::Model::zastosuj`, niezmienione) | — |
| ramki zmienionych jednostek | `stos_jadra` 352 B (R: 336), pozostałe identyczne z R (`vmm` 4272, `bws_nowoczesne` 4320) | — |
| instrumentacja diag | symbole 12 (= linia bazowa R, te same), napisy 0, makra 0; hak `BURSZTYN_STOS_HOST_TEST` w budowie: 0 | 12 |
| ostrzeżenia kompilacji | 29 (jak w R), 0 w plikach zmienionych | 29 |

Artefakt ma **nową tożsamość** i **nie ma dowodu natywnego** (QEMU/KVM/TCG nieuruchamiane).

## 11. Pozostałe ograniczenia

1. Ścieżki ZACHOWANA/NIEROZSTRZYGNIETA są po publikacji HHDM osiągalne wyłącznie po naruszeniu niezmiennika; dowód
   hostowy (wstrzykiwanie), natywnego brak (**NOT RUN**).
2. Strony jądra: po pierwszej odmowie zasób zatrzymuje się — strony za nią pozostają zmapowane i zajęte (świadomie: ich
   mapowania są metadanymi; brak drugiego rekordu). Pamięć slotu terminalnego jest wyciekiem do restartu (fail-closed).
3. Loader: ścieżki błędów po `stos_jadra_przydziel` używają wrappera void; slot stosu terminalny jest bezpieczny, ale loader
   zwraca rezerwację PID, a wybiera najniższy wolny slot — dopóki ten PID jest najniższy wolny, kolejne uruchomienia
   kończą się `stos_jadra_przydziel-failed` (utrata dostępności, nie bezpieczeństwa). Korekta loadera poza zakresem
   (lista ograniczeń loadera z R zachowana).
4. DMA i sterowniki USB/VirtIO — §6 (VIRTIO-R).
5. 30 wycofań nieopublikowanych przydziałów i klon odrzucony przez pełny rejestr — bez zmian (R §11.1–2).
6. Rekord terminalny nie jest jeszcze eksportowany do migawki diagnostycznej (plan portu V5, R §12.1: dodać
   `bufory_grafiki_rekord`, `stos_jadra_rekord`, `shm_ramki_nierozstrzygniete`, `dma_bufory_nierozstrzygniete`).

## 12. Inwentarz zmian R2 (względem stanu BOOT-SAFE-R)

Kod produkcyjny (zmienione): `jadro/mm/wlasnosc_ramek.h`, `jadro/gui/bufory_grafiki.cpp`, `jadro/gui/bufory_grafiki.h`,
`jadro/mm/stos_jadra.cpp`, `jadro/mm/stos_jadra.h`, `jadro/bws/scheduler.cpp`, `jadro/bws/sprzatanie_procesu.h`,
`jadro/bws/shm_obiekty.inc`, `jadro/mm/vmm.cpp`, `jadro/mm/ramki_kodu.h`, `sterowniki/dma.cpp`, `sterowniki/dma.h`,
`sterowniki/dzwiek/hda.cpp`, `sterowniki/magazyn/ahci.cpp`, `sterowniki/siec/e1000.cpp`.
Testy (zmienione): `testy/test_6s4_cykl_shm_host.cpp`, `testy/test_6s5a_boot_safe_r_host.cpp`,
`testy/test_6s5a_boot_safe_r_struktura.py`, `testy/test_6s5a_boot_safe_struktura.py`.
Nowe: `testy/test_6s5a_boot_safe_r2_host.cpp`, `testy/test_6s5a_boot_safe_r2_struktura.py`,
`narzedzia/brb/mutanty_boot_safe_r2.py`, `docs/brb/faza-6-s-5a-boot-safe-r2.md`.
Bez zmian: `pmm.cpp`, `pamiec.h` (kontrakt PMM), raport R, interfejsy BRB, Ring 3, PZB, Tarcza, instalator, granice pamięci,
`HHDM_BASE`, pula PT, Makefile, linker, limity. Bez 6-S.5b, SMP, VIRTIO-R i portu nakładki.

## 13. Dowody (`.brb-build/6s5a-boot-safe-r2/`)

`dev/` (kompilacja kontrolna 9 jednostek jądra — 0 ostrzeżeń; iteracje testu R2), `host/` (polecenia R1A i BOOT-SAFE),
`regresja/` (regresja-1…4 z opisem wyżej), `mutanty/` (`kampania-1/wyniki.json`, log), `prod*`, `prod/`, `elf/`, `pt/`.

## 14. Prośba o akceptację

Proszę właściciela o akceptację domknięcia R-A1 (BOOT-SAFE-R2) w zakresie hostowym. Nowy artefakt nie ma dowodu
natywnego.
