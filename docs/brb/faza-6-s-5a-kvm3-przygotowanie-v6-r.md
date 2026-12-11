# Faza 6-S.5a-KVM3-V6-PORT (wznowienie po GPU-SAFE) — przygotowanie hosta V6

Data: 2026-12-11. Gałąź `feature/bootloader`. Bez commitu, bez QEMU/KVM/TCG.

Raport pierwotny V6 (`faza-6-s-5a-kvm3-przygotowanie-v6.md`, BLOCKED) pozostaje bez zmian. Dowody historyczne
GPU-SAFE, VIRTIO-R, BOOT-SAFE i V5 nie były modyfikowane. Nowe dowody leżą wyłącznie w `.brb-build/6s5a-kvm3-v6-resume/`.

> GPU-SAFE HOST PASS IS NOT NATIVE GPU PASS · FENCED COMMAND COMPLETION IS NOT AN UNCONDITIONAL GLOBAL DMA BARRIER ·
> RETAINED OWNERSHIP IS NOT SUCCESSFUL RELEASE · STATIC FOOTPRINT REDUCTION IS NOT RUNTIME MEMORY REDUCTION

**Wynik: przygotowanie hosta zakończone (HOST-READY).** Natywna sesja V6 i plan ścieżek awaryjnych są przygotowane, ale
**nie zostały wykonane**. Do decyzji właściciela pozostają: akceptacja tego raportu i osobna autoryzacja sesji natywnej.

## 1. Tożsamość produkcyjna

| Pozycja | Wartość | Weryfikacja |
|---|---|---|
| HEAD = origin/feature/bootloader | `48f0f8d114ad8d83c3ef358d864937f36e7d2111` | na starcie drzewo czyste (`baza.txt`) |
| ELF produkcyjny GPU-SAFE | `ceb878b36009c605e6d9bcd747c99130789ac0130e6751716aca1f7a42866e46` | zgodny z wartością zaakceptowaną |
| stripped | `7f482d29734378590d00fc95b8003a57f4da5b4c8679aed2a7f4272cef76c699` | zgodny |
| `__kernel_end` / margines / limit | 0xDD4000 / 180 224 B / 0xE00000 | bez zmian |
| źródło → artefakt | `git archive HEAD` (bez `docs`) kontra `.brb-build/6s5a-gpu-safe/prod-src` | **0 różnic treści**; `prod-nakladka.sha256` (6 plików) OK |

Produkcji nie przebudowywano. W tej fazie **nie zmieniono żadnego pliku źródłowego produkcji** (§15).

## 2. Granica GPU-SAFE (przegląd ograniczony, bez powtarzania kampanii)

- Źródła zatwierdzone w `48f0f8d` są identyczne z testowanym artefaktem (§1). Kopia diagnostyczna V6 ma pliki
  `virtio_gpu.cpp/.h`, `dma.cpp` i `bufory_grafiki.cpp` bajtowo równe bazie (`diag-v6/diag-zrodla-produkcyjne.txt`).
- Kontrakt fence (VirtIO 1.3 §5.7.6.5/5.7.6.7) nie został osłabiony; łatka V6 nie dotyka sterowników.
- Pozostają rozróżnione:
  - **DOSTEP_MOZLIWY**: zatrzymane, urządzenie może mieć dostęp;
  - **ODMOWA_PMM**: zatrzymanie terminalne po nieudanym zwolnieniu fizycznym; potwierdzony reset **nie** autoryzuje
    ponownego terminalnego zwolnienia PMM.

  Dekoder stanu V6 rozdziela obie klasy (§8).
- Model urządzenia hosta (atrapa VirtIO w testach) **nie jest** dowodem natywnym.
- Przegląd backendu QEMU 10.2.1 virtio-gpu 2D (źródła publiczne tagu v10.2.1;
  `qemu-virtio-gpu-przeglad.md`):
  - **Reset:** z wątku vCPU czeka na `reset_bh`, który niszczy wszystkie zasoby z odmapowaniem backingu; cmdq/fenceq są
    opróżniane bez odpowiedzi.
  - **Zasoby i backing:** UNREF i DETACH odmapowują backing. ATTACH działa na zasadzie „całość albo nic”.
    TRANSFER_TO_HOST_2D jest synchroniczny.
  - **controlq:** działa jako FIFO; w 2D polecenia z fence kończą się natychmiast, chyba że renderer jest zablokowany.
  - **cursorq:** nie ma fence; piksele kursora są kopiowane z obrazu hosta w chwili polecenia.

  Wniosek: zakończenie późniejszego polecenia z fence w tym modelu oznacza przetworzenie wcześniejszych poleceń
  **z tej samej controlq**. Nie obejmuje cursorq i nie jest globalną barierą DMA. Status części przeglądu:
  - kolejność wewnątrz `virtio_reset` jest [STRESZCZENIE];
  - łatki dystrybucji Ubuntu (1:10.2.1+ds-1ubuntu3.3) nie były przeglądane (NIEZWERYFIKOWANE).
- Z poprzednich poleceń nic nie jest wnioskowane na podstawie niezwiązanego polecenia z fence.

## 3. Wyniki przeglądu DMA

Bez zmian produkcyjnych. Stan DMA trafia do surowej migawki V6 (`stan-v6`):
- siedem liczników `g_dma_*`;
- `VirtioPciDevice::{dma_moze_byc_aktywne, dma_terminalny, dma_zatrzymanych, dma_zatrzymane[8]}`.

Dekoder oznacza zaparkowane deskryptory etykietą „tożsamość fizyczna nie jest uprawnieniem do zwolnienia”. DmaBuffer nie
był zmieniany, struktury xHCI nie były przeprojektowane.

## 4. Zmiany nakładki (wyłącznie kopia diagnostyczna)

Nakładka `narzedzia/fixtures/diag6s5a_r6/` (nowa) jest stosowana na kopii po bazowej `diag6s5a` (bez zmian). Nakładki
v2–v5 nie są stosowane.

| Element | V5 (r5) | V6 (r6) |
|---|---|---|
| Makro | `BURSZTYN_DIAG_6S5A_R4` | `BURSZTYN_DIAG_6S5A_R6` (wyłączne; artefakt z dwoma rejestratorami jest odrzucany przez układ) |
| Format zdarzeń | 4 (`EKOP4RDZ`) | **5** (`EKOP5RDZ`, wersja 5; deskryptor 256 B i rekord 40 B bez zmian) |
| Punkt rejestracji zwolnień | `ZwolnijRamke` / `ZwolnijCiagleRamki` (z pominięciem adresu 0) | **`PmmZwolnijRamke` / `PmmZwolnijCiagleRamki`**: każde wywołanie, także adres 0 i niepoprawne |
| Wynik | rekord 8/9 z flagą wnioskowaną | **10 / 11 z rzeczywistym kodem PMM** (0..6), żądanie i wynik w jednej sekcji IF=0 |
| Opakowania zgodności | rejestrowały | **nie rejestrują** (w ELF: 2 instrukcje, skok ogonowy do `PmmZwolnij*`) — brak podwójnego liczenia |
| Tablice VMM | rekord 4 | rekord 4 (żądanie właściciela) **plus** para PMM 2+10; atrybucja nie dubluje |
| `Diag6s4::obraz` | 524 288 B w `.bss` | **128 ramek PMM po publikacji HHDM** (§5, §6) |

Kontrola statyczna kopii (`mutanty_kvm3v6.statyczne`): wszystkie warunki `true`.
- Środowisko inicjalizacji nie ma operacji zwolnienia.
- Zatrzymanie: `cli; hlt` bez `sti`.
- Inicjalizacja obrazu i jego warunek zatrzymania leżą przed `Diag6s4::przebieg`, a warunek magazynu przed
  `Diag6s5a::przebieg`.
- Opakowania zgodności nie rejestrują; dokładnie 2 punkty rejestracji; brak rejestratora v4/v5.

Dowód w ELF (`diag-v6/elf/wywolania-v6.json`, wywołania pośrednie `movabs`+`call *%rax` rozwiązane):
- `diag6s5ar6_uzbroj` i `diag6s5ar6_obraz_inicjuj` wołają wyłącznie `przydziel_zakres<Diag6s5aR6SrodowiskoJadra>`,
  `diag6s5ar6_zatrzymanie_diagnostyczne` i `__stack_chk_fail`. Mają **0 wywołań funkcji zwalniających**. Każda gałąź
  niespełnionego warunku GOTOWY skacze do zatrzymania przed warunkowym `sti`.
- `diag6s5ar6_zatrzymanie_diagnostyczne`: `cli` ×2, `hlt`, `out` 0x3F8/0xE9, brak `sti`.
- `PmmZwolnijRamke`: jedyne wywołanie pośrednie spoza tablicy symboli to produkcyjny wskaźnik `g_straznik_zwalniania`
  (sprawdzany na NULL).

## 5. Redukcja statyczna

| Symbol (ELF diag) | V5 | V6 |
|---|---|---|
| `Diag6s4::obraz` | 0x80000 B (`.bss` @0xc6ccc0) | 8 B (wskaźnik) |
| `Diag6s4::obraz_obcy` (obca fikstura VMM, lokalna w obrazie) | — | 64 B |
| `g_diag6s5ar6_obraz` (deskryptor) | — | 80 B |
| **Netto `.bss` obrazu** | 524 288 B | 152 B (**−524 136 B**) |

| ELF | `.text` | `.data` | `.bss` | `__kernel_end` | margines do 0xE00000 |
|---|---|---|---|---|---|
| produkcja GPU-SAFE | 1 271 648 | 7 808 000 | 3 834 448 | 0xDD4000 | 180 224 |
| diag V5 (baza 63c3f30) | 1 311 200 | 7 366 272 | 4 397 072 | 0xDFC000 | 16 384 |
| **diag V6** (baza 48f0f8d) | 1 328 560 | 7 574 720 | 3 886 224 | **0xDB7000** | **299 008** |

Bez relokacji obraz w `.bss` przesunąłby koniec do około 0xE37000, czyli **ponad limit 0xE00000**. Relokacja jest więc
warunkiem koniecznym portu. Mniejsze `.data` artefaktów diag niż w produkcji wynika z podmiany programu Ring 3 na
fiksturę (jak w V5).

## 6. Narzut czasu wykonania (STATIC FOOTPRINT REDUCTION IS NOT RUNTIME MEMORY REDUCTION)

| Bufor | Ramki PMM | Bajty | Czas życia |
|---|---|---|---|
| obraz fikstury | 128 | 524 288 | od inicjalizacji (PID 0, po HHDM) do końca sesji, **zatrzymany** (nigdy nie zwalniany) |
| magazyn zdarzeń | 80 | 327 680 | j.w. |
| **razem** | **208** | **851 968** | |

Pamięć fizyczna zajęta w czasie wykonania **nie maleje**: obraz przeniesiono z obrazu jądra do PMM. Zysk dotyczy
wyłącznie granicy obrazu jądra. Treść bufora jest bez zmian: 512 KiB, ten sam odczyt i ta sama fikstura obca.

## 7. Kontrakt inicjalizacji buforów (wzorzec V5, fail-closed)

Wspólny rdzeń `diag6s5ar6_przydziel_zakres` (logika V5, parametr: liczba stron):
- PMM/VMM niegotowe → kod 1; brak NX → 6; brak ramek → 2.
- **Natychmiast po alokacji** zapisywane są `pa_zatrzymane` i `strony_zatrzymane` (dokładne metadane własności).
- Kontrole zakresu: PA (11), HHDM (3, w tym `va == baza + pa`).
- Każda strona przez tablice VMM (uprawnienia efektywne): nieobecna (4), user (7), RO (8), bez NX (9),
  inna ramka (10). Pierwsza porażka zapisuje `strona_bledu` i natychmiast wraca.
- Po porażce: brak zerowania (jedyny zapis po weryfikacji całości), brak publikacji wskaźnika, ramki **zatrzymane**
  (środowisko nie ma operacji zwolnienia — strukturalnie). Brak sanityzacji przez niezweryfikowany HHDM.
- Ponowna inicjalizacja → 5 bez drugiej alokacji.

Kolejność w pętli PID 0:
1. Obraz: przy porażce linia `[6S5A-R6] KRYTYCZNY BLAD - ZATRZYMANIE DIAGNOSTYCZNE: obraz BLAD kod=… stan=… strona=…
   pa_z=… strony_z=… (ramki zatrzymane)` (COM1 + 0xE9), potem `cli; hlt` **przed** `Diag6s4::przebieg`. Przy sukcesie
   `[6S5A-R6] obraz fikstury: GOTOWY (128 stron, HHDM)` i publikacja `Diag6s4::obraz`.
2. Magazyn zdarzeń, analogicznie, **przed** `Diag6s5a::przebieg`. Przy sukcesie `[6S5A-R4] magazyn zdarzen: GOTOWY` oraz
   `[6S5A-R6] magazyn zdarzen format 5: GOTOWY`.

Częściowa inicjalizacja (obraz OK, magazyn BLAD) kończy się zatrzymaniem; obie alokacje zostają zatrzymane, Diag6s5a
się nie wykonuje. Adapter sesji traktuje `KRYTYCZNY BLAD` jako porażkę (`S4.PORAZKI`).

## 8. Format zdarzeń i analiza pojemności

Format 5:
- rodzaje 1/3/5/7 (przydziały), 4 (żądanie zwolnienia tablicy VMM);
- 2 + 10 (żądanie i wynik pojedynczy z kodem w `poziom`) oraz 6 + 11 (ciągły; liczba ramek obcięta do 2³²−1, nie
  zawijana);
- 8 i 9 nie są emitowane. Pary są ścisłe: żądanie, potem bezpośrednio wynik o tym samym `pa`.

Atrybucja (`zwolnienia_v5`) rozdziela:
- żądania i **potwierdzone** zwolnienia (wyłącznie kod 0; ciągłe: całość albo nic);
- klasy skutku `WlasnoscRamek::skutek`: zwolnione / zachowane (6) / anomalie (1, 3, 4) / nierozstrzygnięte (2, 5).

Niespójności oznaczają historię NIEKOMPLETNĄ:
- ZWOLNIONA dla adresu 0, niewyrównanego albo 0 ramek;
- kod spoza 0..6;
- brak pary;
- rekord formatu 4 w artefakcie formatu 5.

Czytniki formatów 1/3/4 są bez zmian (regresje §10).

Wolumen (`analiza/wolumen-v6-projekcja.json`):
- Baza: natywna V5, maksimum **3385** rekordów (przedział K4→T1) przy pojemności 8192.
- Projekcja 1:1 (2+8 → 2+10, 6+9 → 6+11): 3385, wykorzystanie 41,3%, zapas 4807. Nawet podwojenie mieści się
  (6770 ≤ 8192).
- Statyczne porównanie miejsc wywołań (V5 kontra HEAD; `analiza/wywolania-*`): część ścieżek przeszła z `ZwolnijRamke`
  na `PmmZwolnijRamke`; rejestracja nadal odbywa się raz na wywołanie.

Niepewności: wywołania z adresem 0 (dotąd nierejestrowane) i różnice zachowania baz 63c3f30 → 48f0f8d. Projekcja nie jest
pomiarem. Przepełnienie jest fail-closed (`odrzucone > 0` → przedział NIEKOMPLETNY).

Zakres śledzenia: K0…K5 PEŁNY (10 przedziałów śledzonych do K5), K5→K6 TYLKO_STAN (12 punktów, 11 przedziałów). Pojemność i liczba stron bez zmian (zakaz zwiększania
limitów).

## 9. Dowody stanu i pokrycie audytu

Migawka formatu 5 wymaga obszarów `diag-zdarzenia`, `diag-magazyn`, `diag-obraz` i `stan-v6`. Brak któregokolwiek oznacza
NIEKOMPLETNE; brak dowodu nie jest zerem.

`stan-v6` to surowa konkatenacja 27 symboli z ELF w porządku kluczy (adres i rozmiar z ELF, układ z DWARF):
- PMM/HHDM: `pmm_zainicjalizowany`, `direct_map_aktywny`, zatrzymane i odmowy;
- SHM: zatrzymane i nierozstrzygnięte;
- grafika: rekordy i rozmiary;
- stosy, przestrzenie, ramki procesu, tablice;
- siedem liczników DMA, `g_virtio_devices` (4 × 744 B), `g_gpu_drivers` (4 × 816 B), kontrolery xHCI.

Układ GPU (DWARF, `uklad-kvm3-diag-v6-r2.json`):
- `VirtioGpuDriver` 816 B; `backing_zatrzymane` @584 (4 × 48 B), `backing_zatrzymanych` @776, `backing_fence_id` @784;
- liczniki @792/800/808; `cmd_dma` @64, `cursor_cmd_dma` @280;
- `VirtioPciDevice` 744 B, `dma_zatrzymane[8]` @360.

`stan_v6_6s5a.py` dekoduje:
- **ZYWY**: fb, kursor, stary fb z vaddr ≠ 0;
- **DOSTEP_MOZLIWY**;
- **ODMOWA_PMM**;
- **POTWIERDZONE**: wyłącznie licznik `backing_licznik_zwolnione`.

Spójność licznika rekordów z rekordami i pojemnością jest sprawdzana; nieznany stan oznacza NIEKOMPLETNE. Tożsamość
fizyczna (`resource_id`, vaddr, strony) jest raportowana **bez uprawnień**.

Bufor obrazu przechodzi te same reguły co każda ramka, **bez wyjątków audytora**:
- przedział PA/VA w domenie PMM i oknie HHDM;
- każda ze 128 stron przez tablice migawki: translacja, supervisor, RW, NX, przy wymaganym EFER.NXE;
- każda ramka przydzielona w PMM.

Pozytywny przebieg V6 używa std VGA i **nie** wykonuje modesetu ani resetu GPU. Rekordy backingu są tam oczekiwanie
puste, co nie stanowi dowodu GPU-SAFE.

## 10. Testy hosta i wyniki mutacji

| Test | Wynik |
|---|---|
| `testy/test_magazyn_kvm3v6_host.cpp` (ASan/UBSan, `-Werror`): oba bufory | **424 OK / 0 FAIL** |
| `testy/test_kvm3v6.py`: układ formatu 5 i `stan_v6`, migawka (obraz, stan, schemat, wymagalność), atrybucja formatu 5 (pary, kody, klasy, 13 przypadków niespójności), dekoder stanu (klasy GPU, VirtIO, obraz: 128 stron i 6 przypadków odrzucenia) | **56 OK / 0 FAIL** |
| Regresje narzędzi (formaty 1/3/4): `test_kvm3v4` 143/0, `test_przygotowanie_kvm3v5` 91/0, `test_epoki_kvm3p` 99/0, `test_aud_r_6s5a` 99/0, `test_migawka_6s5a` 45/0, `test_sesja_kvm3_6s5a` 57/0, `test_sesja_prod_6s5a` OK | **wszystkie rc 0** (powtórzone po wzmocnieniu testów: `regresje-2`) |
| `test-virtio-pci` podzielony (śledzony `narzedzia/brb/test_virtio_pci_podzielony.py`, flagi z receptury Makefile, g++-13, ASan+UBSan, każdy przypadek w osobnym procesie) | **PASS**: 223 przypadki w `main`; **wykonane 222 / PASS 222 / FAIL 0**; **warunkowe niewykonane 1** (`test_input_activation_emergency_exception_record`, 0 `[RUN]`, zależne od flagi kompilacji); w tym 25/25 `test_gpu_safe_*`; skan instrukcji 0; szczyt RSS 329 MiB |

Pokrycie testu hosta dla obu buforów (obraz, magazyn):
- S1–S6 i F1–F12;
- porażka na pierwszej, środkowej i ostatniej stronie × 6 klas;
- brak alokacji, HHDM niedostępny, zła translacja i uprawnienia;
- ponowna inicjalizacja (R1/R2);
- Q1–Q4: sekwencja jądra. Q2: obraz BLAD, brak Diag6s4. Q3: częściowa inicjalizacja, brak Diag6s5a, obie alokacje
  zatrzymane;
- rejestracja zwolnień E1–E10;
- linia błędu L1–L3.

Mutacje (kompilacja i limit czasu **nie** są zabiciem):

| Kampania | Kampania 1 | Kampania 2 (po wzmocnieniu testów) |
|---|---|---|
| nagłówek r6 (35) | 32 wykryte; R6H18, R6E5 przeżyły (słabe testy: brak przypadku `strony_zatrzymane` obrazu; wartość 0x1FFFFFFFF dawała ten sam wynik przy obcięciu i zawinięciu); R6H24 = błąd kompilacji mutanta (`-Werror`) | **35/35** wykryte; kontrola statyczna `true`; drzewo niezmienione |
| atrybucja-v6 (14) | 12; A6-1, A6-2 przeżyły (brak przypadków przydział↔wynik) | **14/14** |
| stan-v6 (13) | 12; S6-13 przeżył (brak niespójnego słownika `stan_v6`) | **13/13** |
| migawka-v6 (4) | 2; MG6-1/MG6-2 przeżyły (test M2 tautologiczny wobec stałej) | **4/4** |
| uklad-v6 (4) | 4 | **4/4** |

Wyniki kampanii 1 zachowano (`mutanty-1/`, `mutanty-1.WYNIK-CZESCIOWY.txt`).

## 11. Skróty V6

Plik pełny: `.brb-build/6s5a-kvm3-v6-resume/tozsamosci-v6.txt`.

| Artefakt | SHA-256 |
|---|---|
| ELF diag V6 (`diag-v6/diag-src/system_operacyjny.bin`) | `8a52bae566167b674ad9f032563c7d914b808e1930359bae8f15cafb4dfe1e15` |
| stripped (`diag-v6/iso/jadro-diag-kvm3.stripped`) | `cce162ccb6728a9b38dce390221adba04456fd37bb5f7c95c883d160c1e611e6` |
| ISO `BursztynOS-BRB-kvm3-diag-v6.iso` | `6f75548c308a71e0aa26b6f3f442571f489aadfd33cb9662498f969b6bd46e52` |
| BRB EFI | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` |
| układ `uklad-kvm3-diag-v6-r2.json` | `8de00e68b7312bba052775809ed07ec9e1bdcdd9fddb5b5f999db0d0c7d92233` |
| manifest instrumentacji | `d4b29a7a32c12d7c7e2950953e417589aa6c27a203aece229e420703348f0004` |
| manifest narzędzi (19 plików) | `ed350678fc04e9e9233981278f4f77768f74a6b8b3d33329f04581fb52629994` |
| kontrakt `kontrakt-kvm-3-v6.json` | `972ca2a4f3328ddff19c88c65fbf9af19115b9a62b55bd58616fea7c8e311f8a` |
| kontrakt próby na sucho | `706d6ab972c7f1753076cb4bc05bc831a89c656af70f7ddf7d4b1ea76024c666` |
| `procedura.json` | `a7331fc89da886afc4c2d882655ad227a9dc1a6213fdbe2c6937c4c8a76b9c6f` |
| nakładka r6: `diag6s5ar6_epoki.h` | `1a589340ee8a305eff40743afbbe514d8a8fc7d5738052db4549257bbf13d275` |
| `diag6s5ar6_magazyn.h` | `f19b3c455da9992204ee59b85c5ba5289da69dd5a59174e634926309f5b0418a` |
| `zastosuj_latke_r6.py` | `9e6324846dedd33daa86296435ad7710e7f4ac82af03631ec80b1cbc86ba26fc` |

## 12. Margines i PT

- Bramka granicy obrazu (`granica-obrazu.json`): **PASS**. `__kernel_end` 0xDB7000, PT_LOAD do 0xDB6C90, margines
  **299 008 B** do 0xE00000.
- Pula PT okna obrazu w HEAD jest wyprowadzana (`maks_pt_okna_dla_granicy(KERNEL_MAX_END_ALLOWED)`) i zablokowana
  `static_assert(MAKS_PT_OKNA_OBRAZU == 8)`. Utwardzony przegląd PT: **sukces**, maks 8 (`przeglad-pt.json`).
- Pierwszy przebieg budowy zatrzymał się fail-closed na **błędzie skryptu**: grep stałej z V5 nie pasował do HEAD.
  ELF nie był zmieniany (skrót sprawdzony), a kontynuacja `bramki_pakowanie.sh` objęła PT, ISO i skróty
  (`obciazenia/v6r-buduj.CZESCIOWY.txt`).
- W^X z ELF (4C-S): 124/0. Kontrakt wejścia R1B: 201/0 (skan 0). Audyt stosu: PASS, największa ramka 5536 B
  (bez zmian względem produkcji).
- Układ: pierwszy przebieg odrzucony z powodu błędu narzędzia (osadzone struktury `DmaBuffer` w `ptype /o`); po poprawce
  r2 brak braków (`uklad-kvm3-diag-v6.NIEWAZNY.txt`).

## 13. Pomiary zasobów

Wszystko przez uruchamiacz (768M/1G/swap 0), sekwencyjnie, GCC/G++ 13, `-j1`.

| Obciążenie | Szczyt | Uwagi |
|---|---|---|
| budowa diag | 340 MiB (RSS make 344 MB, 2:56) | swap 0 |
| bramki + ISO | 107 MiB | |
| weryfikacja (układ, ELF, audyt stosu) | 658 MiB | min MemAvailable 3996 MiB (chwilowo, host) |
| regresje | 450 MiB | |
| test-virtio-pci podzielony | 444 MiB | min MemAvailable 4315 MiB |
| mutanty | 85 MiB (min MemAvailable 4428 MiB) | |

Unieważnione przebiegi oznaczono `*.NIEWAZNY.txt`:
- `v6r-skladnia-1`: pętla zjadła stdin;
- `v6r-narzedzia-1`, `-2`, `-4`: błędy atrapy i oczekiwań testu oraz kolizja klucza `ob_rozmiar` w narzędziu,
  wykryta testem;
- pierwszy układ.

## 14. Procedura natywna V6 i plany (NIE WYKONANO)

Kontrakt wygenerowano utwardzonym narzędziem (`kontrakt.sh 1` → `kontrakt-1/`). Wynik:
- próba na sucho: **kod 10**;
- tożsamość ZGODNA, narzędzia ZGODNE;
- sesja `kvm-3-v6`, 12 punktów, plan PEŁNY ×11 + TYLKO_STAN;
- źródło `48f0f8d…`.

Warunki uruchomienia:
1. akceptacja raportu i **osobna autoryzacja jednej sesji `kvm-3-v6`**;
2. po commicie narzędzi przez właściciela: nowy kontrakt (`kontrakt.sh 2`);
3. `MemAvailable ≥ 4096 MiB`;
4. brak innego obciążenia i brak działającego QEMU;
5. `.brb-build/6s5a-kvm3/sesja-v6` nie istnieje.

```
cd /home/programista-art/Pulpit/Bursztyn/BursztynOS
V=.brb-build/6s5a-kvm3-v6-resume; D=$V/diag-v6; K=$V/kontrakt-2      # kontrakt po commicie narzedzi
sha256sum -c $V/tozsamosci-v6.txt     # (wpisy kontraktu-1 zastapione nowymi po kontrakt.sh 2)
python3 -I narzedzia/brb/przygotowanie_kvm3v5.py weryfikuj --procedura $K/procedura.json; echo weryfikuj=$?   # wymagane 0
python3 -I narzedzia/brb/granica_obrazu_kvm3v4.py $D/diag-src/system_operacyjny.bin --pamiec-h $D/diag-src/jadro/mm/pamiec.h; echo granica=$?
grep MemAvailable /proc/meminfo
timeout 420 python3 -I narzedzia/brb/uruchom_obciazenie.py --id kvm-3-v6 --katalog .brb-build/6s5a-kvm3/obciazenia \
  --qemu --memory-high 2816M --memory-max 3G --swap-max 256M --cpu-quota 300% --limit 400 -- \
  python3 -I narzedzia/brb/sesja_kvm3_6s5a.py --kontrakt $K/zatwierdzone/kontrakt-kvm-3-v6.json \
    --iso $D/iso/BursztynOS-BRB-kvm3-diag-v6.iso --elf $D/diag-src/system_operacyjny.bin \
    --stripped $D/iso/jadro-diag-kvm3.stripped --efi .brb-build/uefi/brb-x64.efi \
    --uklad $D/uklad-kvm3-diag-v6-r2.json --katalog .brb-build/6s5a-kvm3/sesja-v6 --wykonaj-kvm3
echo kod=$?
```
Profil V5 bez zmian:
- tylko KVM, bez TCG, bez COM2;
- 2048 MiB, 1 vCPU, budżet ≤ 300 s;
- strażnik zasobów i wyłączność uruchamiacza.

Kody wyjścia:
- 0: przechwycenie kompletne (to nie jest akceptacja);
- 2: NIEKOMPLETNA, także zatrzymanie diagnostyczne V6;
- 4: odmowa albo KVM nieaktywne;
- 5: blokada.

Wymagane w `com1.log`:
- `[VMM] przestrzen jadra`;
- `[6S5A-R6] obraz fikstury: GOTOWY (128 stron, HHDM)`;
- `[6S5A-R4] magazyn zdarzen: GOTOWY`;
- `[6S5A-R6] magazyn zdarzen format 5: GOTOWY`.

Linia `KRYTYCZNY BLAD - ZATRZYMANIE DIAGNOSTYCZNE` oznacza wynik NIEKOMPLETNY; bez powtórki bez decyzji właściciela.

Po zatrzymaniu QEMU audyty offline:
1. atrybucja formatu 5: 10 sparowanych przedziałów K0…K5 plus TYLKO_STAN, `zwolnienia_v5` (żądania kontra potwierdzone,
   klasy skutku);
2. weryfikacja magazynu i obrazu: przedział, 208 stron, NX fail-closed, PMM;
3. `stan_v6_6s5a.py` na każdej migawce.

Bez automatycznych powtórek.

Plan ograniczonej walidacji ścieżek awaryjnych (`plany/plan-sciezek-awaryjnych.md`): pięć sesji, po jednej na klasę
bezpieczeństwa. Każda wymaga osobnej autoryzacji i osobnego artefaktu z jednym punktem wstrzyknięcia:
- **F-H1:** porażka VMM po zapisie CR3;
- **F-H4:** odmowa sanityzacji, kod 6;
- **F-RA1:** terminalne zatrzymanie przestrzeni procesu;
- **F-RB1:** HHDM niedostępny;
- **F-DMA:** odmowa i nieudane wyciszenie.

Gałęzie równoważne, pokryte testami hosta, nie dostają osobnej sesji.

Osobny scenariusz natywny VirtIO-GPU (`plany/plan-scenariusza-virtio-gpu.md`): `virtio-gpu-pci` 2D, bez virgl i bez blob.
Kroki G0–G5 obejmują init, kursor, modeset, potwierdzenie z fence, wycofanie i wspierany reset. Wstrzykiwanie błędów GPU
wymaga osobnej autoryzacji.

## 15. Inwentarz zmian (bez commitu)

Źródła produkcyjne: **brak zmian**.

| Plik | Stan | Zmiana |
|---|---|---|
| `narzedzia/fixtures/diag6s5a_r6/{diag6s5ar6_epoki.h, diag6s5ar6_magazyn.h, zastosuj_latke_r6.py}` | nowy | nakładka V6 (wyłącznie kopia diag) |
| `narzedzia/brb/uklad_jadra_kvm3.py` | zmieniony | format 5, deskryptor obrazu, sekcja `stan_v6` (DWARF GPU/VirtIO/DMA), wyłączność rejestratorów |
| `narzedzia/brb/migawka_6s5a.py` | zmieniony | obszary `diag-obraz` i `stan-v6`, wymagalność i schemat długości dla formatu 5 |
| `narzedzia/brb/atrybucja_tablic_6s5a.py` | zmieniony | format 5: rekordy 10/11 z kodem, pary, klasy skutku, `zwolnienia_v5` |
| `narzedzia/brb/kontrakt_kvm3_6s5a.py` | zmieniony | format 5 wymaga kontraktu v2 (jak 3/4) |
| `narzedzia/brb/manifest_narzedzi_kvm3p.py` | zmieniony | `stan_v6_6s5a.py` w manifeście narzędzi |
| `narzedzia/brb/stan_v6_6s5a.py` | nowy | dekoder surowego stanu V6 (GPU-SAFE backing, VirtIO DMA, obraz fikstury) |
| `narzedzia/brb/test_virtio_pci_podzielony.py` | nowy | śledzona procedura podzielonego `test-virtio-pci` |
| `narzedzia/brb/mutanty_kvm3v6.py`, `testy/mutant_modulu_kvm3v6.py` | nowe | definicje mutacji V6 i opakowanie |
| `testy/test_magazyn_kvm3v6_host.cpp`, `testy/test_kvm3v6.py` | nowe | testy hosta V6 |
| `docs/brb/faza-6-s-5a-kvm3-przygotowanie-v6-r.md` | nowy | ten raport |

## 16. Blokery i ograniczenia

- **Brak dowodu natywnego** V6, GPU i ścieżek awaryjnych; nic nie zostało uruchomione.
- Projekcja wolumenu nie jest pomiarem. Liczba wywołań `PmmZwolnij*` z adresem 0 jest nieznana do czasu sesji
  natywnej; przepełnienie jest fail-closed.
- Przegląd QEMU obejmuje tylko źródła upstream v10.2.1: łatki Ubuntu i część `virtio.c` są NIEZWERYFIKOWANE.
- Pozytywny przebieg V6 nie ćwiczy GPU-SAFE (std VGA).
- Narzędzia V6 są nieskomitowane, więc manifest opisuje stan dysku. Po commicie właściciela kontrakt należy wygenerować
  ponownie (`kontrakt.sh 2`; nowy katalog, poprzedni zachowany).
- Faza 6-S.5a i ZT-12 **nie są zamykane**. 6-S.5b, SMP i IOMMU nie są implementowane.

**Prośba o akceptację:** akceptacja przygotowania hosta V6-R (§1–§16) oraz decyzja o osobnej autoryzacji jednej natywnej
sesji `kvm-3-v6` według §14.
