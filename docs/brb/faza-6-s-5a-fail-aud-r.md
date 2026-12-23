# Faza 6-S.5a-FAIL-AUD-R — ograniczona korekta interpretacji bitmapy PMM (W-2) i dowodu okna audytu (W-3)

Data: 2026-12-14. Gałąź `feature/bootloader`. HEAD == origin == `182740efb6793dbc0a5f60627fed0647fec6fcee` (narzędzia). Źródło produkcyjne `48f0f8d114ad8d83c3ef358d864937f36e7d2111`.

**Uruchomienia QEMU w tym etapie: 0** (KVM 0, TCG 0).
- Historyczna autoryzacja F-DMA: **zużyta**. Werdykt `fail-FDMA-1` bez zmian: **ODRZUCONE 62/68**, 6 odrzuceń, 0 braków, kod procedury 1, `akceptacja_procedury == false`.
- Nowa autoryzacja F-DMA: **nieudzielona**. Autoryzacja F-H4: **nieudzielona**. F-H1 nie był powtarzany.

Nic nie zostało zatwierdzone (commit), wypchnięte ani scalone. Kontrakty wykonania nie zostały sfinalizowane, istnieją tylko projekty.

---

## 1. Podsumowanie

| Obszar | Wynik |
|---|---|
| W-2: interpretacja bitmapy PMM | Poprawiona do semantyki produkcyjnej (1 = wolna, LSB-first, `mapa_dostepnosci`). Interpretacja Pythona zgadza się z niezależną wyrocznią zbudowaną z produkcyjnego `pmm.cpp`. Zero bitu nie dowodzi własności. |
| W-3: dowód okna audytu | Ścieżka A: RIP w oknie. Ścieżka B: weryfikowana z surowego stosu obserwacji, CFI `.debug_frame` i bajtów kodu ELF. Bez skanu stosu, bez listy nazw, bez pola logicznego. Adapter zrzuca stos przez aktywny CR3. |
| Testy jednostkowe | `testy/test_awaryjne_6s5a.py`: **88/88 OK**. Wyrocznia budowana w teście: 3/3 OK. |
| Mutanty polityki | **23/23 zabite**: 5 dawnych klas oraz 10 nowych W-2 i 8 nowych W-3. Pierwsza kampania miała 3 ocalałe; luki testów zostały uzupełnione (§8). |
| Integracja syntetyczna v3.3 (bwrap, bez QEMU) | **PASS**: 45 przypadków podstawowych i 18 przypadków przestrzeni nazw PASS, 27 regresji WYKRYTYCH, `host_ok == true`. |
| Inwentarze historyczne | FH1 `3d33f1f7…` i FDMA `80e9f2d1…` (53 wpisy) zgodne przed korektą i po niej (`sha256sum -c --strict`). |
| Erratum F-DMA | Osobny plik `docs/brb/faza-6-s-5a-fdma-natywna.ERRATA-1.md`. Rekord K1/K2 różni się wyłącznie polem `ETAP`. Werdykt bez zmian. |
| Wpływ na V6 | Ta sama klasa wady co W-3 (skan stosu i lista funkcji zegara) w 12/12 punktach V6. Stosu nie zachowano. **Zgłoszone, nie unieważnione i nie naprawione** — decyzja należy do właściciela (§6.2). |

## 2. Rozróżnienie źródeł wiedzy

- **NATYWNE** — wyłącznie dowody historyczne `fail-FH1-1`, `fail-FDMA-1` i sesji V6, odczytane bez zmian. W tym etapie nie powstał żaden nowy dowód natywny.
- **RETROSPEKTYWNE** — `.brb-build/6s5a-fail-aud-r/retrospektywa/` (etykieta „ANALIZA RETROSPEKTYWNA — NIE JEST WYNIKIEM AKCEPTACJI”): odczyt historycznych bajtów, bez decyzji polityki i bez zapisu do dossier.
- **SYNTETYCZNE** — fikstury testów jednostkowych, wyrocznia PMM (host, ASan/UBSan), kampania mutantów oraz uprząż integracyjna w bwrap (kontrakty, dossier i stan historyczny w tmpfs). **SYNTHETIC PASS IS NOT NATIVE PASS.**
- **WNIOSKOWANIE** — oznaczone w tekście słowem „wniosek”.

## 3. Weryfikacja dowodów historycznych

### 3.1 Inwentarze

| plik | SHA-256 | przed | po |
|---|---|---|---|
| `natywne/wyniki/dowody-fail-FH1-1.sha256` | `3d33f1f7ad9edab5fe1529e87674efb2947d36a919018e692314e1efd30fc664` | zgodny, `-c --strict` OK | zgodny, `-c --strict` OK |
| `natywne/wyniki/dowody-fail-FDMA-1.sha256` (53 wpisy) | `80e9f2d1a1653ae069d4797a82509842a68c4a20e79bcc2a1430316e3b569fec` | zgodny, `-c --strict` OK | zgodny, `-c --strict` OK |

Niezmienione:
- `dowody.json`;
- historyczne raporty (`faza-6-s-5a-fh1-natywna.md` `1ab0b863…`, `faza-6-s-5a-fdma-natywna.md` `dc6f8250…`);
- historyczne układy i kontrakty.

Uprząż integracyjna sprawdza też drzewo `.brb-build/6s5a-fail`: skrót listy (ścieżka, rozmiar, mtime, SHA-256) 86 plików jest identyczny przed i po (`9d5468b2…`).

### 3.2 Migawki F-DMA

- Trzy pliki `mapa_bitowa` (K0/K1/K2) są bajtowo identyczne (`da3d7acb…`, 131072 B, popcount 461945). Trzy pliki `virtqueue` też są identyczne (`b900bac5…`).
- **Identyczność migawek nie dowodzi ciągłej własności między punktami.** Są to trzy chwilowe obrazy. Między nimi bity mogły się zmienić i wrócić. Ciągłość opiera się na rekordzie jądra i deskryptorach, nie na bitmapie.
- Fakt retrospektywny: wszystkie ramki poniżej najniższej wolnej `0xcfd9000` (~207 MiB) mają bit 0; najwyższa wolna to `0x7fef3000`. Bit 0 ramek rng `0x2571000` i vq `0x2570000` niczego więc nie wyróżnia — tak samo wyglądają ramki obrazu, zarezerwowane i spoza puli.
- `mapa_dostepnosci` nie była przechwytywana. Dlatego w nowej semantyce stan tych ramek jest **nieustalony** (`stan_ramki(...) is None`).

### 3.3 Rozbieżność K1/K2 (`g_diag6s5af_dowod.bin`)

| punkt | SHA-256 | `ETAP` (słowo 0, bajt 32) |
|---|---|---|
| K0 | `9c204ec55b72c4739c46c06521341b246bdec0c67d65928301a756b3db5ddbc1` | 1 |
| K1 | `bcfb35bbe4f2926cde5c76c63d9e4195883049aefee35045c976a3b556dfb69d` | 3 |
| K2 | `012111fd43804214d24da76416c63d5bbf290db7b187c404e75899aa50d2b250` | 5 |

- `cmp -l` K1/K2 daje **jedną różnicę: bajt 33 (1-based), czyli offset 32, wartości 3 → 5**. Nagłówek i słowa 1–63 są identyczne.
- Według nakładki `diag6s5af_kernel.inc`: ETAP=3 jest ustawiane przed próbą zwolnienia i punktem K1, potem ETAP=4 i `czekaj_ms(3000)`, potem ETAP=5 przed K2. To metadana przebiegu diagnostyki, a nie stan zasobu.
- Skutek: żadne pole DMA ani PMM się nie różni, a polityka nie sprawdza `ETAP` w warunkach K1→K2. **Werdykt 62/68 bez zmian.**
- Zdanie raportu „Rekord jądra w K1 i K2 jest identyczny” jest nieścisłe. Utworzyłem **osobny** plik `docs/brb/faza-6-s-5a-fdma-natywna.ERRATA-1.md` (`1b78b816…`) według precedensu `BLOKADA-fail-FH1-1.ERRATA.md`. Oryginalnego raportu nie zmieniałem.

## 4. W-2 — interpretacja bitmapy PMM

### 4.1 Semantyka produkcyjna (`jadro/mm/pmm.cpp` @48f0f8d; diff 48f0f8d..HEAD w `jadro`, `sterowniki` i `Makefile` jest pusty)

- `mapa_bitowa`: **1 = ramka wolna, 0 = zajęta lub niedostępna**. Kolejność LSB-first: `bajt = n >> 3`, `maska = 1 << (n & 7)`.
- Pokrycie: `MAKS_ADRES_FIZYCZNY_PMM` = 4 GiB, czyli `ROZMIAR_MAPY_BITOWEJ` = 0x20000 B.
- `mapa_dostepnosci`: 1 = ramka zarządzana. `ustaw_ramke_wolna` wymaga dostępności, więc zbiór wolnych ⊆ zbiór dostępnych.
- `pmm_pobierz_wolne_ramki()` = popcount całej `mapa_bitowa`.
- Domeny przydziału:
  - `ZaalokujRamke`: [1, `MAX_RAMEK_ALOKOWALNYCH`) (1 GiB);
  - `ZaalokujCiagleRamki`: od 1 MiB do 1 GiB.

**Przyczyna W-2:** dawne `bit_zajety()` traktowało bit 1 jako „zajęta”, czyli odwrotnie do produkcji, i nie znało `mapa_dostepnosci`. Odwrotność jest pewna z kodu źródłowego i z wyroczni. Równość popcount z licznikiem jest w produkcji tautologiczna (licznik *jest* popcountem). Potwierdza więc integralność przechwycenia, a nie kolejność bitów.

### 4.2 Korekta (`narzedzia/brb/awaryjne_6s5a.py`, POLITYKA v2)

**`stan_ramki`** zwraca:
- `WOLNA` lub `ZAJETA` (zarządzana);
- `NIEDOSTEPNA` (zarezerwowana lub spoza puli);
- `NIESPOJNA` (wolna, a niedostępna);
- `None` przy braku map, obcięciu, niewyrównanym PA lub PA poza pokryciem 4 GiB.

**`zasob_zachowany(mapa, dost, pa, strony, domena)`**:
- wymaga, by **każda** ramka zasobu wielostronicowego była `ZAJETA` i leżała w domenie alokatora;
- `False` przy: ramce wolnej, ramce niedostępnej przedstawionej jako zasób, niewyrównaniu, liczbie stron spoza [1, 64], wyjściu poza domenę;
- `None` przy wyjściu poza pokrycie lub obciętych danych — **nigdy nie liczy się wtedy jako zachowany**.

**`mapy_spojne`**: wolne ⊆ dostępne na pełnych mapach.

**Liczniki**: popcount porównywany z licznikiem **tylko tam, gdzie jądro go zmierzyło**:
- F-H4: K0 ↔ `WOLNE_PRZED`, K1 ↔ `WOLNE_PO`;
- F-DMA: K0 ↔ `WOLNE_PRZED`, K1 ↔ `WOLNE_PO`;
- `WOLNE_PO_KONTROLI` poprzedza 3 s oczekiwania, więc nie jest używany.

**F-DMA**: liczba stron zasobu jest brana **niezależnie z deskryptorów**:
- K0: `g_virtio_rng.dma`;
- później: wpis zaparkowany;
- kolejka: `VirtQueue.dma`.

Musi się zgadzać z `RNG_STRONY`/`VQ_STRONY` rekordu. Tożsamość zasobu potwierdzają deskryptory, a nie bit 0.

**Zakres zmian**:
- Nowy symbol układu: `mapa_dostepnosci` (FH4, FDMA).
- `WERSJA_DOWODOW = 2`. Dowody wersji 1 są odrzucane, więc historyczne dossier nie zostanie przeocenione po cichu.
- Produkcja niezmieniona.

### 4.3 Niezależna wyrocznia (produkcyjny `pmm.cpp`)

**Źródła.**
- `testy/wyrocznia_pmm_6s5a_host.cpp` (`829f71b6…`) oraz `testy/wyrocznia_pmm_6s5a_dostep.cpp` (`b9da37c5…`).
- Druga jednostka kompilacji zawiera `#include "jadro/mm/pmm.cpp"` i akcesory `extern "C"`.
- Kompilacja: g++ C++17, `-fsanitize=address,undefined`, `BURSZTYN_PMM_HOST_TEST`, istniejąca infrastruktura `test_r1a_pamiec_host.cpp`.
- Binarka: `wyrocznia-pmm-6s5a.4` (`44a0d0b7…`). Wynik: `wyrocznia/wyrocznia.json` (`27bda1b6…`).

**Sekwencja.** Init (obraz 0x3000000) → `ZaalokujRamke` → `ZaalokujCiagleRamki(3)` → `PmmZwolnijRamke` → `PmmZwolnijCiagleRamki`. Liczniki:
- 517643 (po init);
- 517642 (po alokacji pojedynczej, PA 0xD6F000);
- 517639 (po alokacji ciągłej, 0xD70000);
- 517640 (po zwolnieniu pojedynczym);
- 517643 (po zwolnieniu ciągłym).

**Test `TestWyroczniaPmm`.** Wyrocznia daje listy ramek z produkcyjnych predykatów (`CzyRamkaWolna`, dostępność), a nie bitmapę. Test sprawdza, że:
- interpretacja surowych bajtów przez narzędzie **jest równa** tym listom;
- popcount == licznik;
- MSB-first i dawna interpretacja **nie** dają zgodności;
- alokacja daje `ZAJETA`, a zwolnienie `WOLNA` (także zasób 3-stronicowy);
- obraz, ACPI i ramki informacji rozruchu dają `NIEDOSTEPNA`, a `zasob_zachowany` zwraca dla nich False.

Odrzucone przebiegi wyroczni:
- kompilacja 1 nieudana;
- uruchomienie 1 z kodem 4 (źródło `MB2_ZGODNOSC`);
- uruchomienie 2: błąd przecinka JSON (`wyrocznia.NIEWAZNA-1`);
- kompilacje 2–3 zastąpione.

Każdy taki przebieg ma `*.NIEWAZNY.txt`.

### 4.4 Testy regresji W-2 (`TestW2BitmapaPmm`, ścieżki F-DMA i F-H4)

Pokryte przypadki:
- zajęta = bit 0 przy dostępności; wolna = bit 1;
- zasób wielostronicowy; zwolniona ramka DMA (wszędzie, po K0, tylko w K2); zwolniona kolejka tylko w K2;
- błędna tożsamość ramki; ramka poza pokryciem (PA 4 GiB);
- obcięta mapa; brak `mapa_dostepnosci`;
- odwrócona kolejność bitów;
- licznik niezgodny we wszystkich punktach, tylko w K0, tylko w K1;
- ramka zarezerwowana przedstawiona jako zasób;
- niespójność map (także izolowana, poza zasobem);
- liczba stron deskryptora niezgodna z rekordem;
- dawna interpretacja wykryta (jednostkowo i przez wyrocznię).

Fikstury `mapa_z()` (stara semantyka) zostały zastąpione przez `mapy_z()` w semantyce produkcyjnej.

## 5. W-3 — dowód okna audytu

### 5.1 Ścieżka wywołań w ELF (zatwierdzone artefakty FAIL-PREP)

**FDMA** (`780ebd4a…`). Okno `diag6s5a_okno_audytu` [0x1b9c10, 0x1b9c42):
- `movabs $0x11bdd0,%r12`;
- `call *%r12` w 0x1b9c21 (adres powrotu 0x1b9c24) i w pętli w 0x1b9c32 (adres powrotu 0x1b9c35).

**FH4** (`ca300024…`). Okno [0x1b9940, 0x1b9972); adresy powrotu 0x1b9954 i 0x1b9965.

**Funkcje zegara** (wspólne dla obu ELF):
- `czas_monotoniczny_ns` (0x11bdd0): `movabs $0x11bd30,%rax; call *%rax`, adres powrotu 0x11bddc;
- `hpet_odczytaj_tick` [0x11bd30, 0x11bdc2): RIP 0x11bd69 to `ret` po odczycie MMIO;
- `czas_monotoniczny_us` wywołuje `czas_ns` (adres powrotu 0x11bedc).

**Ograniczenie CFI**: inline `pushf` w 0x11bd70 nie jest opisany w CFI. RIP 0x11bd71 daje ścieżkę niejednoznaczną i **zawsze NIEKOMPLETNE**.

**Stan natywny F-DMA** (3 punkty, NATYWNE):

| rejestr | wartość |
|---|---|
| RIP | 0x11bd69 |
| RSP | 0xa80860 (w [stack_bottom 0xa71000, stack_top 0xa81000)) |
| R12 | 0x11bdd0 |
| RBP | 0xee6b2800 (= 4·10⁹ ns, OKNO 4000 ms) |
| CR3 | 0x7db62000 |

**Bajtów stosu nie przechwycono.**

### 5.2 Implementacja

**Ścieżka A**: RIP w kontraktowym oknie.

**Ścieżka B** (`sciezka_powrotu`, `ocen_stos`). Elementy:
- ścisły parser ELF64 (`Elf`) i interpreter CFA DWARF `.debug_frame` (`cfi_wiersz`);
- parser odrzuca wyrażenia, augmentację, reguły `undefined`/`register` oraz CFA spoza RSP;
- wiersze CFI są zgodne z `readelf --debug-dump=frames-interp` (test `test_cfi_zgodne_z_readelf`).

Każda krawędź musi spełnić warunki:
- adres powrotu = `[CFA-8]` z **przechwyconego** stosu tej obserwacji;
- bezpośrednio przed nim instrukcja wywołania w bajtach ELF (`e8 rel32` albo `[REX] ff d0+r`);
- cel wywołania jest ustalony z rejestru odtworzonego (zachowywanego przez wołanego) albo z `movabs` bezpośrednio przed wywołaniem; sprzeczność daje -1;
- cel == **dokładnie** funkcja ramki poniżej.

Głębokość wynosi ≤ 3. Wyniki:
- True: łańcuch zweryfikowany i kończy się w oknie;
- False: miejsce wywołania woła inną funkcję albo zweryfikowany łańcuch 3 krawędzi nie dochodzi do okna;
- None: brak lub niejednoznaczność.

**Wiązanie dowodu stosu**:
- `punkt`, `numer`, `sesja`, `rejestry_sha256` (SHA-256 surowych rejestrów);
- CR3 stosu == CR3 obserwacji; `va` == RSP;
- wyrównanie do 8; długość 8..4096 B;
- zakres w [stack_bottom, stack_top) **z ELF**;
- lista tłumaczeń stron (aktywny CR3) kompletna i wyrównana;
- okno z układu == funkcja ELF;
- surowe rejestry ogólne: każdy dokładnie raz, w przeciwnym razie None.

Pole `rip_powrot_do_okna` jest **ignorowane**.

**Adapter** (`sesja_awaryjna_6s5a.py`, `WERSJA_ADAPTERA = 'fail-aud-r-1'`):
- `zrzut_stosu`: 512 B od RSP, strona po stronie przez `tlumacz` (aktywny CR3) i `fiz`; zapis `stos.bin` ze skrótem oraz metadane wiązania;
- niepowodzenie zrzutu zapisuje `stos_blad` i nie psuje obserwacji;
- F-H1 nie ma stosu;
- `katalog_sesji`: regex `fail-SCEN-[1-9]\d{0,5}`, brak dowiązań w ścieżce i jej rodzicach, katalog sesji nie może istnieć.

**Narzędzie offline**: weryfikuje stos samodzielnie z ELF (SHA zgodny z kontraktem). Zapis adaptera nie jest dla niego dowodem.

### 5.3 Testy regresji W-3 (`TestW3SciezkaPowrotu`, rzeczywiste ELF FDMA i FH4)

Poprawne (akceptacja):
- RIP w oknie (A);
- poprawna ścieżka B (2 krawędzie; także adres powrotu pierwszego wywołania);
- RIP w `czas_ns`.

Niepoprawne (odrzucenie albo NIEKOMPLETNE):
- niezwiązany wywołujący (`czas_us`); `czas_ns` z innego wywołującego;
- pominięta ramka `czas_ns`;
- łańcuch o maksymalnej głębokości poza oknem (`hpet ← czas_ns ← czas_us ← 0x1180eb`, 3 zweryfikowane krawędzie);
- błędny adres powrotu; adres powrotu okna drugiego artefaktu;
- wiarygodny adres okna głębiej na stosie;
- RSP poza stosem; RSP niewyrównany; R12 niezgodny;
- `pushf` (niejednoznaczne CFI);
- brak stosu; stos obcięty; plik stosu zmieniony;
- inny CR3, inna obserwacja, inny numer, inna sesja, inne rejestry, inny RSP;
- brak tłumaczenia; PA niewyrównany;
- rejestry niespójne lub zduplikowane;
- **pole logiczne bez dowodu**;
- brak ELF; wyzerowane CFI;
- okno układu ≠ ELF;
- **dawna heurystyka skanu stosu** (zestaw słów, który przyjęłaby, ścieżka B odrzuca).

Testy adaptera (`TestAdapterStos`, `TestKatalogSesji`):
- zrzut powiązany z obserwacją; stos niezmapowany; F-H1 bez stosu; schemat dowodów v2;
- przestrzeń nazw: traversal, `0`/`02`, inny scenariusz, spacja, za długi numer, dowiązanie sesji, dowiązanie bazy, baza = plik.

### 5.4 Ograniczenia (nie blokada)

- Rekonstrukcja jest wiarygodna **dla przyszłych sesji** z przechwyconym stosem.
- `fail-FDMA-1` (oraz V6) **nie da się zweryfikować retrospektywnie**, bo nie ma bajtów stosu.
  - **Wniosek:** R12 = 0x11bdd0 i RBP = 4e9 ns zgadzają się z wywołaniem z okna, ale są poszlaką, nie dowodem.
- Nie odbudowywałem artefaktów.

## 6. Przegląd narzędzi współdzielonych

### 6.1 Zakres W-2 i W-3

- `bit_zajety` i `w_oknie` istnieją tylko w `awaryjne_6s5a.py`.
- **F-H1** nie korzysta z żadnej z tych funkcji. Liczba warunków jest bez zmian (74), a wynik `fail-FH1-1` bez wpływu. F-H1 nie był powtarzany.
- Pozostałe narzędzia PMM z V6 używają **poprawnej** semantyki:
  - `audyt_tablic.bit_mapy`;
  - `inspekcja_ist` („dostępna ∧ ¬wolna”);
  - `stan_v6`;
  - `kontrola_domeny_pmm` w migawce.

  Retencja PMM V6 nie jest dotknięta W-2.

### 6.2 V6 — zgłoszenie, bez zmian

- `sesja_kvm3_6s5a.rip_w_oknie` łączy listę nazw `FUNKCJE_ZEGARA` ze skanem 64 słów stosu w poszukiwaniu dowolnego adresu okna. To ta sama klasa co W-3.
- Wszystkie **12/12** punktów natywnych V6 przyjęto przez `rip_opis` = „hpet_odczytaj_tick() (powrot do diag6s5a_okno_audytu na stosie)”:
  - RIP 0x11bd69, CR3 0x7db81000;
  - stosu nie zachowano (retrospektywa: `stos_przechwycony_gdziekolwiek == false`).
- Nie unieważniam V6 automatycznie i nie zmieniam `sesja_kvm3_6s5a.py`. Rozszerzenie zakresu (naprawa adaptera V6 albo ponowna ocena V6) **wymaga decyzji właściciela**.

### 6.3 Kampania mutantów (`mutanty_fail_prep.py`)

- Kotwica P02 wskazywała usunięty kod W-2, więc ją zaktualizowałem.
- Dodałem mutanty A01–A10 i B01–B08.
- Klasy wymagane wynikają teraz z wybranych mutantów, a sortowanie przyjmuje mieszane typy.
- Wyrocznię przekazuję przez `AW_WYROCZNIA_KAT`.
- Mutanty C++ (M01–M08) nie były ponownie uruchamiane, bo kopii źródeł diagnostycznych nie odbudowywałem.

## 7. Polityka: liczby warunków i mapowanie (W-1 i kody 0/1/2 zachowane)

| scenariusz | POLITYKA v1 (182740e) | POLITYKA v2 | zmiana |
|---|---|---|---|
| FH1 | 74 | 74 | brak |
| FH4 | 60 | **65** | 6 zastąpionych 1:1, +3, +2 |
| FDMA | 68 | **73** | 6 zastąpionych 1:1, +3, +2 |

Mapowanie (FH4/FDMA, każdy z punktów K0/K1/K2):

| v1 | v2 |
|---|---|
| „RIP w oknie audytu (albo funkcja zegara z powrotem do okna)” | „RIP w oknie audytu albo zweryfikowana ścieżka powrotu do okna (CFI ELF + stos obserwacji)” |
| „ramka zajęta w bitmapie PMM” / „wszystkie ramki rng i kolejki zajęte w bitmapie PMM” | „…zarządzana i zajęta w PMM, w domenie alokatora (DMA: liczba stron z deskryptorów == rekord); warunek konieczny retencji” |
| — | **+** „{punkt}: mapy PMM pełne (4 GiB) i spójne (wolne ⊆ dostępne)” ×3 |
| — | **+** „K0: bity wolne bitmapy == licznik PMM WOLNE_PRZED” |
| — | **+** „K1: bity wolne bitmapy == licznik PMM WOLNE_PO” |

- Tożsamość polityki zmieniła się **jawnie**: `POLITYKA_AWARYJNA_6S5A_v2`, `WERSJA_DOWODOW = 2`.
- Kontrakt decyzji W-1, kody 0/1/2 i procedura fail-closed są bez zmian. Potwierdzają to integracja (45 przypadków podstawowych) i regresja `R-W1-oryginal` (wykryta).
- Historyczne 62/68 dotyczy POLITYKI v1 i nie jest przeliczane.

## 8. Mutanty polityki (`.brb-build/6s5a-fail-aud-r/mutanty-2/raport.json`, `e4e6da36…`)

**Wynik: 23 zabite, 0 ocalałych, 0 nieważnych.** Wymagane klasy {3, 4, 7, 9, 10, W2, W3} zostały wykryte. Każdy mutant uruchamiano w chronionym uruchamiaczu (768M/1G/swap 0, sekwencyjnie). Szczyt pamięci: 194 MiB.

W-2:
- A01: dawna interpretacja;
- A02: wolna ramka DMA przyjęta jako zachowana;
- A03: bit 0 = własność;
- A04: brak domeny;
- A05: MSB-first;
- A06/A07: licznik K0 F-DMA / F-H4 pominięty;
- A08: spójność pominięta;
- A09: liczba stron deskryptora ignorowana;
- A10: obcięta mapa przyjęta.

W-3:
- B01: skan stosu;
- B02: pole logiczne;
- B03: lista dozwolonych funkcji HPET/czas;
- B04: brak weryfikacji miejsca wywołania;
- B05: brak wiązania;
- B06: brak CR3;
- B07: stos spoza granic;
- B08: łańcuch maksymalnej głębokości przyjęty.

Kampania `mutanty-1` (zachowana, `mutanty-1.UWAGA.txt`) miała 3 ocalałe mutanty:
- A06 i A07: test zmieniał liczniki K0 i K1 jednocześnie, więc warunek K1 maskował mutanta;
- B08: nie było testu zweryfikowanego łańcucha poza oknem.

Dodałem izolowane przypadki `licznik-niezgodny-tylko-K0/K1` oraz `lancuch-maks-glebokosci-poza-oknem` (rzeczywisty łańcuch z ELF).

## 9. Przestrzeń nazw `fail-FDMA-2` (propozycja, nic nie uruchomiono)

### 9.1 Dlaczego v3.2 nie może przeprowadzić `fail-FDMA-2`

v3.2 (`f05e95a5…`, nietknięty, kopia `.v3.2`) blokuje się, ponieważ:
1. `[ ! -e $SES ]`, a `sesja-FDMA` istnieje (dowody historyczne);
2. istnieją `decyzja-FDMA.json` i `procedura-FDMA.json`;
3. id obciążenia `fail-$SCEN` ponownie użyłoby `obciazenia/fail-FDMA.*`;
4. (nowe) bierze układ z `artefakty/` (historyczny, bez `mapa_dostepnosci`), niezgodny z kontraktem v2.

Integracja potwierdza powody 1 i 4: `R-v2-historyczny` jest WYKRYTY. Dla FH1 blokada to `sesja-FH1 istnieje`, dla FDMA niezgodność kontraktu i układu.

### 9.2 Kandydat v3.3

`.brb-build/6s5a-fail-aud-r/kandydat-skryptu/preflight-i-sesja-f.sh.v3.3.PROPOZYCJA`, `f66219b362ad9007e872201b84f41a3cb82a1c428f9cac75095ecdcef00c9ddd`, tryb 0444. Różnica względem v3.2: `v3.2-do-v3.3.diff`.

- Dossier `$SES/$SESJA`, gdzie sesja pochodzi **wyłącznie** ze zwalidowanego kontraktu i ma postać `^fail-SCEN-[1-9][0-9]{0,5}$`. `$SES` może istnieć.
- `.brb-build/6s5a-fail`, `$SES`, `wyniki-sesji` i `obciazenia` nie mogą być dowiązaniami i muszą być katalogami.
- `$DOS` nie może istnieć ani jako dowiązanie, także wiszące. `realpath $DOS` musi leżeć pod `$SES`.
- Wyniki procedury trafiają do `$F/wyniki-sesji/$SESJA/{decyzja,procedura}.json`. Katalog nie może istnieć; powstaje przez `mkdir` (bez `-p`) tuż przed sesją. Historyczne `decyzja-/procedura-SCEN.json` nie blokują i **nie są dotykane**.
- Id obciążenia = `$SESJA`. Zapis `obciazenia/$SESJA.*` nie może istnieć.
- Układ jest brany z katalogu kontraktów commitu narzędzi (`$Z/uklad-fail-SCEN.json`).
- Linia wyniku: `PROCEDURA SCEN SESJA: …`.
- **Brak opcji wymuszenia.**

### 9.3 Integracja syntetyczna (`testy/integracja_6s5a_fail_proc.py --przestrzen --zestaw-przestrzen`)

Uprząż (bwrap, tmpfs) przed **każdym** przypadkiem tworzy stan historyczny przez `historia.py`:
- dossier `fail-SCEN-1`;
- `decyzja-/procedura-SCEN.json`;
- zapis obciążenia `fail-SCEN.*`.

Skróty tego stanu muszą być identyczne po przebiegu.

**Przebieg `integracja-3`** (`3b8ee76e…`): **PASS**.

| zestaw | wynik |
|---|---|
| podstawowy (15 × 3) | 45 PASS; `pelne` = akceptacja z kompletem v2 (74/65/73) przy obecnej historii |
| przestrzen (6 × 3) | 18 PASS: sesja użyta, dowiązanie dossier, wiszące dowiązanie, dowiązanie `$SES`, stare wyniki sesji, zapis obciążenia sesji → `BLOCKED` przed krokiem 6, bez plików procedury |
| regresje (9 × 3) | 27 WYKRYTO: W-1 oryginał, dossier v2, akceptacja po błędzie uruchamiacza, bez kontroli sesji / dowiązań / wyników / obciążenia, wyniki per scenariusz (nadpisanie historii wykryte skrótami), rzeczywisty v3.2 |
| host | `.brb-build/6s5a-fail` niezmieniony (86 plików, skrót przed == po), pliki przygotowania niezmienione, git status niezmieniony, 0 procesów QEMU, 0 znaczników strażnika |

**Wniosek.** Mutanty `bez-kontroli-wynikow` i `bez-kontroli-obciazenia` kończą się akceptacją (kod 0). Bez tych kontroli sesja przebiegłaby na kolidujących zapisach — kontrole są konieczne.

Przebiegi nieważne:
- `integracja-1.NIEWAZNA`: mój błąd w uprzęży — zgubiony warunek znacznika strażnika, przez co komunikat był bezwarunkowy. Znacznika nie było i QEMU nie uruchomiono. Przerwany.
- `integracja-2`: wszystkie 90 przypadków poprawne, ale `host_ok == false` z przestarzałego założenia uprzęży („`.brb-build/6s5a-fail` nie istnieje”). Zastąpiłem je kontrolą skrótu całego drzewa (`integracja-2.UWAGA.txt`).

## 10. Tożsamość — projekty (niesfinalizowane)

- `adapter_sha256` jest w kontrakcie tożsamości. Adapter zmienił się z `98021e18…` na `b5a56e85…`, więc **wszystkie** kontrakty tożsamości i awaryjne wymagają odtworzenia po commicie.
- Układy odtworzyłem z niezmienionych ELF (`awaryjne_6s5a.py uklad`, przez strażnika) do `projekt-tozsamosci/`:

| scenariusz | różnica | `uklad_sha256` |
|---|---|---|
| FH1 | identyczny z historycznym | `00470d06…` bez zmian |
| FH4 | +symbol i rozmiar `mapa_dostepnosci` | `99c5a17f…` → `116e1158…` |
| FDMA | +symbol i rozmiar `mapa_dostepnosci` | `6eda22c2…` → `b1a94a10…` |

Projekty kontraktów tożsamości:
- `FDMA/tozsamosc-FDMA.PROJEKT.json` (`02d23b20…`, sesja `fail-FDMA-2`);
- `FH4/tozsamosc-FH4.PROJEKT.json` (`64caccbf…`, sesja `fail-FH4-1`).

Różnią się wyłącznie polami `adapter_sha256`, `uklad_sha256` i (FDMA) `sesja`. ELF, stripped, ISO, EFI, instrumentacja i commit źródła są bez zmian.

**Do odtworzenia po commicie** (z nowego HEAD; **nie** przeciwko nieskomitowanym narzędziom):
- manifest narzędzi (`awaryjne_6s5a.py`, `sesja_awaryjna_6s5a.py`);
- kontrakty awaryjne (`narzedzia_commit`, `tozsamosc_sha256`, POLITYKA v2, dowody v2);
- `oczekiwane-SCEN.sha256` (układ z katalogu kontraktów, skrypt v3.3);
- katalog `kontrakty-<HEAD[:7]>`.

Wejście uprzęży `integracja-wejscie-SYNTETYCZNE/` jest SYNTETYCZNE (sesje `fail-SCEN-2`) i nie służy do wykonania.

## 11. Weryfikacja hosta i zasoby

Wszystkie obciążenia działały przez `uruchom_obciazenie.py` (MemoryHigh 768M, MemoryMax 1G, MemorySwapMax 0), sekwencyjnie. Nie zmieniałem systemd-oomd, page cache ani swapu. Nie zabijałem cudzych procesów. Próg 4096 MiB jest niezmieniony. QEMU/KVM/TCG: 0.

| obciążenie | wynik | szczyt MiB | min MemAvailable MiB |
|---|---|---|---|
| `aud-r-testy-koncowe-1` (88 testów) | OK | 160 | 4933 |
| `aud-r-testy-koncowe-wyrocznia-wbudowana-1` | OK | 210 | 4801 |
| `aud-r-wyrocznia-kompilacja-4` / `-uruchomienie-3` | OK | 197 / 8 | 4991 / 5114 |
| kampania `mutanty-2` (24 obciążenia) | OK | 194 | — |
| `aud-r-integracja-3` | OK | 236 | 4847 |
| `aud-r-retrospektywa-1`, `aud-r-uklad-*-1` | OK | 8 | ≥5116 |

## 12. Skróty SHA-256

| plik | przed (182740e) | po |
|---|---|---|
| `narzedzia/brb/awaryjne_6s5a.py` (polityka) | `2500b386f58e81d187010fb0a14a9191415b96b9e23f46c79d07f9262ce052ca` | `6fb20c43776b07ef346bdbd3d59dc6bf11dcedd3cd1c8cb828e88efbd5577ec1` |
| `narzedzia/brb/sesja_awaryjna_6s5a.py` (adapter) | `98021e1858e0b6d31955903fc21f1b3dd6e63ca502c4e8b1c28f0bffa0133898` | `b5a56e856f69f6ef70d1562abff3a1ef9ef15cf261d9dbd561aca7a7d92fc4fd` |
| `narzedzia/brb/mutanty_fail_prep.py` | `2332d74feae806ab82fa99d9fd3596fd27606bdd438af169977847aa1d8e3f26` | `3627edce0f89039892c04a30038b930a2a2e27d9f6e4367ab16fafde2385fc30` |
| `testy/test_awaryjne_6s5a.py` | `e32172d9f445880f14c7a59dc90ab226e6dee4f9d52d63907075acd73cf6858e` | `860c449d4ea4d7083dab771f6ece97071fbda63c32b661218f0f7401645ae7d1` |
| `testy/wyrocznia_pmm_6s5a_host.cpp` | — | `829f71b6a60360afb45bed363ccdebe4701cdeea0af1723d16d87879e95b3c88` |
| `testy/wyrocznia_pmm_6s5a_dostep.cpp` | — | `b9da37c5a2b19d715e020f79e4bc2e34a96c73b929d3ec68dd61095f487a3942` |
| `testy/integracja_6s5a_fail_proc.py` | `fb1b248c6abcd6ede2627d75ab7443ae88607c66a9d391a9ae33b510ca656b19` | `1e34240591e7970133374c8bf29cfbdaee73965de86347855b783e589ac537cc` |
| `testy/integracja_6s5a_fail_proc/historia.py` | — | `e9318b76b37f181ff1121ba6a019e4f87e041a00b5f126874766e571eba192c8` |
| `testy/integracja_6s5a_fail_proc/stuby/timeout` | `0a14d64b82f5839a4d70743ebf4f08aac483152fa96a6c57f7c263357ef5d2d3` | `8ada0e873d79b26464db083634edc61fe017ea870cebe732650f3f2de6cdd438` |
| `testy/integracja_6s5a_fail_proc/syntetyczne_dossier.py` | `4e17e70f3797749c459d52387ef94941c803528fa672a89e77327ab8a209cb7c` | `b8eff0110f453abcf6dba36c3f1fb057068e5bd601bbd0c685e70ea1536ab834` |
| `testy/integracja_6s5a_fail_proc/wewnatrz.sh` | `9eb7fb2611acaf20ef618a0231c55438208c3c0a0f33aba385fcc7d9b75ca8d4` | `abed680f73c06cf334fd36eb54b9bb71a3df824af29ff3fbd06e6e6c1b8801af` |
| `docs/brb/faza-6-s-5a-fdma-natywna.ERRATA-1.md` | — | `1b78b816474e9b76d7e2fc18f3fe9442b6f5385719a5ebe767d39743a2788808` |
| kandydat v3.3 | — | `f66219b362ad9007e872201b84f41a3cb82a1c428f9cac75095ecdcef00c9ddd` |
| skrypt v3.2 (nietknięty) | `f05e95a5ab8c2ab738c51318b16d90cbe00b06faa6ae802e9af85dafea89d4ba` | `f05e95a5…` |
| binarka wyroczni `.4` / `wyrocznia.json` | — | `44a0d0b708754f7424745267f2fbfe7420dcd932e3f2b5ecd48a541aac42596a` / `27bda1b6dd200ad2d9531a5fc564c47a61a5b53f8bfb5f0992bd530439a499c0` |
| `mutanty-2/raport.json` | — | `e4e6da361c40b9333035978dcd69bf4d5202ea6ab8b507a86201314c958273e5` |
| `integracja-3/wyniki-SYNTETYCZNE.json` | — | `3b8ee76efe5db0279a10ca8bea17d651c7fe5ddd93278e8e3c4b3dcf9febcec9` |
| `retrospektywa/retrospektywa.json` / `analiza.py` | — | `ee6cbaaabc4fb65a3d18d94273938884ee9d421bf76aa0fbb6534fea78a5a77e` / `217a27145db0a640d86b8a3970fc631f3b79f67eb3c71a231abcf7b73434c79f` |
| projekty układów FH1 / FH4 / FDMA | — | `49ce8670…` / `a277c14e…` / `f66c7c6a…` |

## 13. Pliki do następnego commitu (propozycja)

Zmienione:
- `narzedzia/brb/awaryjne_6s5a.py`
- `narzedzia/brb/sesja_awaryjna_6s5a.py`
- `narzedzia/brb/mutanty_fail_prep.py`
- `testy/test_awaryjne_6s5a.py`
- `testy/integracja_6s5a_fail_proc.py`
- `testy/integracja_6s5a_fail_proc/stuby/timeout`
- `testy/integracja_6s5a_fail_proc/syntetyczne_dossier.py`
- `testy/integracja_6s5a_fail_proc/wewnatrz.sh`

Nowe:
- `testy/integracja_6s5a_fail_proc/historia.py`
- `testy/wyrocznia_pmm_6s5a_host.cpp`
- `testy/wyrocznia_pmm_6s5a_dostep.cpp`
- `docs/brb/faza-6-s-5a-fail-aud-r.md` (ten raport)
- `docs/brb/faza-6-s-5a-fdma-natywna.ERRATA-1.md`

Raporty `faza-6-s-5a-fh1-natywna.md` i `faza-6-s-5a-fdma-natywna.md` (nieśledzone) wymagają osobnej decyzji właściciela, czy dołączyć je do tego commitu. Nie zmieniałem ich.

Kandydat v3.3 leży poza Git (`.brb-build`). Jeśli właściciel go przyjmie, należy go zainstalować jako `natywne/preflight-i-sesja-f.sh` dopiero przy finalizacji kontraktów, po commicie.

## 14. Prośba o akceptację

Proszę właściciela o:
1. akceptację korekty W-2/W-3 (POLITYKA v2, dowody v2, adapter `fail-aud-r-1`) i powyższej listy plików do commitu;
2. decyzję o erracie F-DMA (dołączyć do commitu czy pozostawić poza nim);
3. decyzję w sprawie V6 (§6.2): pozostawić ze zgłoszonym ograniczeniem, poprawić adapter V6 w osobnym etapie albo ocenić ponownie;
4. decyzję o kandydacie v3.3 i o etapie finalizacji kontraktów `fail-FDMA-2` po commicie.

**Stan na STOP:**
- brak commitu, pushu i scalenia;
- kontrakty niesfinalizowane;
- F-DMA i F-H4 nie uruchamiane, F-H1 nie powtarzany;
- artefakty nie odbudowywane;
- jądro, nakładki i dowody historyczne bez zmian;
- brak nowych gałęzi;
- 6-S.5b nie rozpoczęta;
- 6-S.5a i ZT-12 nie zamknięte.
