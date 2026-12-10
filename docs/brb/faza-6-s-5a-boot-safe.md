# Faza 6-S.5a-BOOT-SAFE — produkcyjna inicjalizacja pamięci i utwardzenie zwalniania ramek (H1–H4)

Status: **weryfikacja hosta zakończona — czeka na akceptację właściciela.** Etap wyłącznie hostowy: QEMU, KVM i TCG
nie były uruchamiane. Nic nie zostało zatwierdzone, wypchnięte ani scalone. Faza 6-S.5a i ZT-12 **pozostają otwarte**.
Diagnostyczna V6 nie była przygotowywana, sesja KVM-3 V5 nie była powtarzana.

Gałąź `feature/bootloader`, HEAD `e4c98dd920e0a56699d6b8da1f5ef78706b38972`, na starcie czysta i zgodna z
`origin/feature/bootloader` (0/0). Bazy: narzędzia `c726dd70c4dc412d828452bb8cf2b7243ee062fc`, źródła produkcyjne IST
`63c3f30549e1c7fc147a288201c1f537ae2bdfaa`. Nowe dowody: `.brb-build/6s5a-boot-safe/`. Dowody historyczne
(V3/V4/V5, 12 migawek V5, kontrakty, wyniki mutacji, werdykty) zostały nienaruszone.

> UNSAFE CLEANUP IS NOT RECOVERY · INITIALIZATION FAILURE MUST NOT BECOME RUNTIME CORRUPTION ·
> HISTORICAL NATIVE PASS IS NOT CURRENT PRODUCTION PASS · MISSING EVIDENCE IS NOT ZERO · INCOMPLETE IS NOT PASS

## 1. Status H1–H4

| Ustalenie | Status | Istota |
|---|---|---|
| **H1** fail-open `InicjalizujVMM` | **USUNIĘTE (host)** | Kontrakt 8 etapów w `vmm_inicjalizacja.h`. Wynik `[[nodiscard]]`. Pierwsza porażka kończy inicjalizację bez publikacji. Po zapisie CR3 każda porażka przywraca poprzedni CR3. `kernel.cpp` zatrzymuje start minimalną ścieżką szeregową. |
| **H2** granica 15 MiB w linkerze ≠ 14 MiB w `pamiec.h` | **USUNIĘTE** | Jedno źródło: `pamiec.h`. Generator `granica_obrazu.ld` używa tego samego parsera co bramka. Linker ma asercję kanoniczną 14 MiB i asercję spójności. Bramka PT_LOAD (z BSS) działa po linkowaniu i przed `mv`/ISO. |
| **H3** pula PT okna obrazu (8 z 8) | **ZWERYFIKOWANE MECHANICZNIE, bez powiększenia** | `maks_pt_okna_dla_granicy(KERNEL_MAX_END_ALLOWED)` = 8, `static_assert` w `vmm.cpp`. Plan sprawdzany przed budową tablic (etapy `GRANICA_OBRAZU`, `POJEMNOSC_PT_OKNA`). Przegląd 9 473 + 10 496 baz daje maksimum 8. |
| **H4** zerowanie przez HHDM na podstawie samej księgowości PMM | **USUNIĘTE (host)** | Decyzja sanityzacji typu „całość albo nic” (`hhdm_kontrakt.h`): HHDM opublikowany, każda strona w rejestrze i z zapisywalnym aliasem. Brak decyzji oznacza, że ramka pozostaje zajęta (`ZATRZYMANA_BEZ_SANITYZACJI`) i trafia do statystyk. Nie ma ścieżki „zwolnij bez zerowania”. |

## 2. Kontrakt inicjalizacji pamięci (H1)

Jedyny wywołujący to `kernel.cpp` (sprawdzone strukturalnie, S1). Ścieżka natywna BRB
(`InicjalizujPMMZKontraktem`) i historyczna Multiboot2 (`InicjalizujPMM` → `zbuduj_z_multiboot2` →
`InicjalizujPMMZKontraktem`) zbiegają się w tym samym PMM i tym samym `InicjalizujVMM`. Nie powstała druga
architektura pamięci.

Kolejność w `VmmInicjalizacja::inicjalizuj` (szablon testowany na hoście; `vmm.cpp` dostarcza tylko operacje
sprzętowe przez `OpsInicjalizacjiVmm`, a całość działa pod `BlokadaVMM`):

| # | Etap | Warunek | Kod porażki (`Etap`) |
|---|---|---|---|
| 0 | już gotowy | `vmm_zainicjalizowany` → OK bez żadnej akcji | — |
| 1 | gotowość PMM | `PmmGotowyDlaVmm()`: zainicjalizowany, status 0, rejestr HHDM niepusty i nieprzepełniony, układ obrazu opublikowany | `PMM_NIEGOTOWY` |
| 2 | plan obrazu | `va_koniec ≤ KERNEL_MAX_END_ALLOWED`, `va_poczatek ≥ 1 MiB`, `potrzebne_tablice_pt ≤ 8` — **przed** budową | `GRANICA_OBRAZU`, `POJEMNOSC_PT_OKNA` |
| 3 | ochrony | NX, SMEP, SMAP (jak dotąd) | — |
| 4 | budowa tablic | `przygotuj_mapowania_jadra` zwraca wynik (wcześniej `void`) | `BUDOWA_DOLNYCH_4GIB`, `POJEMNOSC_PT_HHDM`, `BRAK_RAM_HHDM`, `PA_TABELI_STATYCZNEJ` |
| 5 | walidacja | PA PML4 ≠ 0 i wyrównany; `waliduj_hhdm` (tablice statyczne wobec rejestru PMM); `waliduj_okno_obrazu` (każda strona okna = plan R1A, flagi dokładnie) | `PA_TABELI_STATYCZNEJ`, `WALIDACJA_HHDM`, `WALIDACJA_OKNA_OBRAZU` |
| 6 | aktywacja CR3 | zapis i odczyt zwrotny; przy niezgodności przywrócenie poprzedniego CR3 | `AKTYWACJA_CR3` |
| 7 | HHDM w nowym CR3 | PML4 czytany przez HHDM == PML4 przez okno obrazu (wpisy 0 i 256); przy porażce przywrócenie CR3 | `HHDM_NIEDOSTEPNY` |
| 8 | publikacja | kolejno `CR0.WP`, strażnik zwalniania 4C-S2, `bazowe_pml4_jadra`/`globalne_pml4`/`vmm_zainicjalizowany`, a **na końcu** `PmmUstawDirectMapAktywny()` i log `baza-cr3` | — |

Walidacja HHDM (`waliduj_hhdm`) sprawdza:
- PML4[256] jako poprawny wpis pośredni (P, W, bez U, bez PS);
- PDP[4..511] == 0;
- wpis nieobecny jest dokładnie zerem i nie przecina rejestru;
- liść 2 MiB tłumaczy na swój region, ma W, nie ma U, a NX zgadza się z `EFER.NXE`; każda strona leży w rejestrze i ma
  zapisywalny alias;
- liść 4 KiB jest obecny wtedy i tylko wtedy, gdy strona jest w rejestrze; PA się zgadza;
  `W == ramka_dopuszcza_zapis` (W^X dla podkładu obrazu); brak U; NX się zgadza.

Wynik to pierwszy błąd z adresem.

**Niezmienniki po publikacji** (udokumentowane w nagłówku `hhdm_kontrakt.h`):
- Rejestr HHDM jest zapisywany wyłącznie przy inicjalizacji PMM.
- Górna połowa HHDM zmienia się później tylko przez:
  - `rozbij_strone_1g/2m` — to samo tłumaczenie i te same flagi;
  - pieczętowanie kodu, które ustawia alias R/O. Taką ramkę strażnik odrzuca przed decyzją, a odpieczętowanie
    przywraca W przed stanem `ZWYKLA`.
- `mapuj_strone_wewnetrznie` i `VmmOdmapujStroneJadra` odrzucają teraz VA w oknie HHDM (wcześniej mogły nadpisać lub
  odmapować liść HHDM).

## 3. Propagacja porażki

- `InicjalizujVMM` → `VmmInicjalizacja::Wynik {etap, kod, szczegol}`. Żaden etap nie publikuje stanu częściowego.
  Testy E sprawdzają, że po każdej z 11 porażek nie wywołano `publikuj_*` i że CR3 jest równy stanowi sprzed wywołania.
- `kernel.cpp`: `etap != OK` → `zatrzymaj_start_pamieci(wynik)` (`[[noreturn]]`). Kolejno: `cli` przed jakimkolwiek
  logiem; `serial_wypisz` (COM1 i 0xE9, czyste `outb`) z etapem, kodem, szczegółem i opisem; pętla `cli; hlt`. Bez
  grafiki, sterty, `diag_log`, HHDM i magazynu diagnostycznego (S2 to sprawdza, a mutanty KR1–KR3 są zabite).
- Dotychczasowe sprawdzenie `PobierzAktualnePML4()` zostało, ale nie jest już jedyną barierą (pod CR3 BRB i tak
  dawało niezerowy wynik).
- Po publikacji `kernel.cpp` raportuje na COM1 liczbę ramek zatrzymanych przed publikacją HHDM, jeżeli jest
  niezerowa.
- Łańcuch v3 (obraz 0xE4B000 → 9 PT → ciche `return` → praca na tablicach BRB → `ZwolnijRamke` przez nieistniejący
  HHDM → #PF) jest teraz przerywany wcześniej, na kilku poziomach:
  1. linker odmawia (L5b);
  2. gdyby nie odmówił, bramka PT_LOAD odmawia przed ISO (L10b);
  3. gdyby obraz dotarł do rozruchu, etap `GRANICA_OBRAZU` zatrzymuje start;
  4. zwolnienie ramki przed publikacją jest zatrzymywane bez zapisu.

## 4. Sanityzacja i własność ramek (H4)

`PmmZwolnijRamke(pa)` / `PmmZwolnijCiagleRamki(pa, n)` zwracają `WynikZwolnieniaRamki`. Poprzednie `void
ZwolnijRamke` / `ZwolnijCiagleRamki` są zachowane jako zgodne nakładki z tym samym kontraktem (stuby testowe
z sygnaturą `void` nadal się linkują).

Kolejność kontroli:
1. Adres: 0 lub niewyrównany → `ADRES_NIEPOPRAWNY`. Uszkodzony wskaźnik nie jest zaokrąglany.
2. `BlokadaPMM` (cli + spinlock); PMM niezainicjalizowany → `PMM_NIEGOTOWY`.
3. Własność, dla każdej ramki zakresu **przed** jakimkolwiek zapisem:
   - poza `mapa_dostepnosci` (obraz, firmware, ACPI, framebuffer, moduły, stałe rezerwacje) → `NIE_ZARZADZANA`;
   - już wolna → `JUZ_WOLNA` (powtórne zwolnienie nie zmienia stanu);
   - strażnik 4C-S2 (ramka kodu zapieczętowana, w przejściu albo w kwarantannie) → `ODMOWA_STRAZNIKA`.
4. Decyzja `ocen_sanityzacje` dla **całego** zakresu. Bez `ZWOLNIJ` → `ZATRZYMANA_BEZ_SANITYZACJI`, ramki pozostają
   zajęte, a liczniki rosną (`zatrzymane_ramki`, `zatrzymane_przed_hhdm`, `odmowy_sanityzacji`, ostatnia decyzja,
   błędna PA). Powody:
   - `HHDM_NIEOPUBLIKOWANY` — przed publikacją VMM;
   - `REJESTR_PRZEPELNIONY`;
   - `POZA_REJESTREM` — dziura, wyłączenie, ≥ 4 GiB;
   - `ALIAS_TYLKO_DO_ODCZYTU`;
   - `ZAKRES_NIEPOPRAWNY`.
5. Zerowanie przez HHDM (`volatile`, cały zakres), **potem** oznaczenie ramek jako wolnych, nadal pod tą samą blokadą.

Zasady:
- Przynależność do PMM nie jest dowodem mapowania. Dowodem jest publikacja przez VMM po walidacji (§2) plus rejestr.
- Porażka na pierwszej, środkowej lub ostatniej stronie oznacza brak zapisu i brak zwolnienia dla całości (testy A i J).
- Nie ma fałszywego sukcesu:
  - `zwolnij_ramke_tablicy` liczy zwolnienie tylko dla `ZWOLNIONA`;
  - `VmmZwolnijRamkeKodu` zwraca `true` tylko dla `ZWOLNIONA`.
- Ramka zatrzymana nie wraca do puli. To jawny, policzony wyciek zamiast niebezpiecznego ponownego użycia.

Ścieżki objęte przeglądem:
- **Wczesny rozruch:** zwolnienia przed publikacją są zatrzymywane.
- **Runtime:** po publikacji ramki są zerowane.
- **Porażka alokacji tablicy:** `rozbij_strone_*` przy porażce `fizyczny_adres_tabeli` zatrzymuje tablicę. To
  nieosiągalne i nie daje cichego sukcesu.
- **Porażka mapowania:** wywołujący zwalnia ramkę przez kontrakt (przypadek `bufory_grafiki`).
- **Wycofania:** IST już wcześniej zwracało ramkę tylko po odmapowaniu tej samej ramki.
- **Zakresy ciągłe:** traktowane jako całość.
- **Ramki zarezerwowane:** `NIE_ZARZADZANA`.
- **Ramki kodu zapieczętowane:** strażnik.
- **Oczekujące sprzątanie SHM:** bez zmian w SHM. Zwalnia przez ten sam kontrakt, a retencja terminalna W11 nadal
  przechodzi (k-6s4).

## 5. Kolejność blokad, współbieżność, kontekst przerwań

- Kolejność: **VMM → PMM** (bez zmian). `PmmZwolnij*` trzyma tylko `BlokadaPMM`. Decyzja i zerowanie nie alokują,
  nie zwalniają i nie biorą innych blokad, więc nie ma rekursji ani inwersji. Strażnik czyta bajt stanu ramki kodu
  pod `BlokadaPMM`, bez blokady VMM (projekt 4C-S2, test J sprawdza wywołanie pod blokadą).
- TOCTOU:
  - decyzja, zerowanie i oznaczenie wolnej wykonują się pod jedną blokadą;
  - rejestr jest niezmienny po inicjalizacji;
  - `direct_map_aktywny` jest ustawiany raz (reset tylko przy ponownej inicjalizacji PMM, sprawdzone testem J5);
  - aliasy R/O ramek kodu: strażnik przed decyzją.
- Przerwania: `BlokadaPMM` wyłącza IRQ, więc handler IRQ na tym samym CPU nie wejdzie w PMM podczas trzymania
  blokady. NMI, #MC i #DF nie zwalniają ramek.
- SMP: jądro zakłada jeden CPU (bez zmian). Spinlock jest poprawny dla SMP, ale założenie „HHDM zmienia się tylko
  pod VMM” nie było rozważane wieloprocesorowo.
- `test_input_init_locks` (produkcyjny heap/PMM/PCI, wątki, IRQ): PASS 4/4. Zmiana w teście: jawna publikacja HHDM
  po inicjalizacji PMM, odpowiadająca kolejności rozruchu.

## 6. Weryfikacja granicy i pojemności

**H2.** `narzedzia/granica_obrazu_ld.py` czyta `pamiec.h` parserem bramki (`granica_obrazu_kvm3v4.limit_ze_zrodla`),
który krzyżowo sprawdza `static_assert`. Generator zapisuje `.granica-obrazu/granica_obrazu.ld` atomowo:
- `ring3_base = 0x1000000`;
- `straz_min = 0x200000`;
- `kernel_max_end = ring3_base − straz_min` (jako wyrażenie).

Linker (`INCLUDE granica_obrazu.ld`) ma trzy asercje: spójność, margines ≥ 2 MiB i
`__kernel_end ≤ kernel_max_end`. Asercja 15 MiB została usunięta. `$(KERNEL)` linkuje do `.tmp`, uruchamia bramkę
PT_LOAD i dopiero po PASS wykonuje `mv`; przy FAIL usuwa `.tmp`. Generator i bramka są zależnościami, a zmiana
`pamiec.h` przebudowuje plik granicy (`-MMD -MP` bez zmian). RING3_BASE, margines i limit pozostały bez zmian.

Test `test_6s5a_boot_safe_granica.py` (prawdziwy GNU ld i produkcyjny `linker.ld`): **23/23 PASS**, w tym:
- dokładna granica (`__kernel_end` == 0xE00000) przechodzi;
- +1 B, +1 strona, +2 MiB BSS i przypadek v3 0xE4B000 są odrzucane przez ld;
- ręcznie podniesiona granica jest odrzucana (spójność);
- margines 1 MiB jest odrzucany;
- brak pliku granicy oznacza odmowę (bez domyślnej granicy);
- `make -n`: generator → link `.tmp` → bramka → `mv`;
- receptura wykonana linia po linii jak w make: obraz na granicy jest przenoszony; obraz +1 strona daje FAIL, bez
  obrazu i bez `.tmp`.

Istniejące testy bramki G1–G10 (V4) zostały zachowane.

**H3.** Dowód z przeglądu V4, zmechanizowany:
- regiony okna z PT ≤ ceil(granica/2 MiB) − 1 = 6, plus ≤ 2 regiony brzegowe aliasu PA, razem 8;
- region 0 ma osobną `st_pt_pierwsze_2m`;
- pula `st_pt_okna_obrazu[MAKS_PT_OKNA_OBRAZU]` = 32 KiB (`.bss` 0xB3A000), wyrównana, bez zmiany rozmiaru.

Wyniki:
- test B: 9 473 bazy dla obrazu kończącego się **dokładnie** na 14 MiB (dwa okresy 2 MiB wysoko, 1–32 MiB, granica
  1 GiB, pod 4 GiB), 0 odrzuceń, maks. **8** (ograniczenie ścisłe);
- produkcyjny `zbuduj_dolne_4gib` z pulą 8 daje `uzyte == potrzebne`;
- obraz +1 strona daje `GRANICA_OBRAZU`; plan 9 PT przy luźniejszej granicy daje `POJEMNOSC_PT_OKNA`, a budowa
  z pulą 8 odmawia;
- świeży ELF: 10 496 baz, histogram 6:108 / 7:3248 / 8:7140, maks. 8, 0 odrzuceń (IST: 110 / 3246 / 7140).

Pula **nie** została powiększona i nie ma potrzeby jej powiększać. Zapas wynosi zero, co jest wymuszone przez
granicę.

## 7. Testy i mutacje

| Zestaw | Wynik |
|---|---|
| `test_6s5a_boot_safe_host.cpp` (A rejestr i decyzja, B pojemność, C walidacja HHDM z 21 mutacjami tablic, D okno obrazu ×3 bazy, E sekwencja z 11 porażkami) | **128 OK / 0 FAIL** (ASan/UBSan, g++-13, `-Werror`) |
| R1A + sekcja J (produkcyjny PMM: przed i po publikacji, pojedyncza i ciągła, powtórne zwolnienie, własność, porażka 1./środkowej/ostatniej ramki — własność i strażnik, blokada, reinicjalizacja, nieudana inicjalizacja, widok rejestru == `CzyZakresWMapowaniuFizycznym`) | **671 / 0** |
| `test_6s5a_boot_safe_granica.py` | **23 / 0** |
| `test_6s5a_boot_safe_struktura.py` (S1–S7) | **14 / 0** |
| Regresje: 6s4 (SHM 1844), zakończenie 4063, punkt zwrotu 34, vmm-sync 10752, vmm-zakres 113, 4C-S2 689+12, 4C-S W^X 114, runner 6s5a-h 14, IST 918, składnia bws/ist, R1B 195, BRB-4B 254, input-init-locks 4 | **PASS** (`bs-regresje-2`) |
| W^X na świeżym ELF (4C-S) | **124 / 0** |
| R1B na świeżym ELF (+ skan instrukcji uprzywilejowanych) | **201 / 0**, skan 0 |
| `test-virtio-pci` | **NIE URUCHOMIONO w budżecie**: kompilacja w jednym wywołaniu i sam test (`rx_malformed_packets` z ASan) przekraczają 768 MiB; strażnik przerwał przebiegi `bs-pmmuz-1/2`, `bs-virtio-1`. Ścieżka PMM w teście jest martwa (`g_use_pmm_dma` nigdy nie jest ustawiane). Limitów nie podnoszono. |

Zmienione testy (z uzasadnieniem):
- `test_r1a`: oczekiwanie powtórnego zwolnienia działa teraz po jawnej publikacji HHDM; dodano asercję zatrzymania
  przed publikacją.
- `test_input_init_locks`: jawna publikacja HHDM.

**Kampania mutacyjna** (`narzedzia/brb/mutanty_boot_safe.py`, lustro pełnego drzewa, linia bazowa 5/5 wyroczni PASS,
`bs-mutanty-4`). Dane: 84 mutanty, **79 ZABITYCH** (asercje wyroczni; 0 wykryć wyłącznie przez sanitizer),
**5 PRZEŻYŁO**, 0 nieważnych, 0 timeoutów, 0 błędów infrastruktury. Błędy kompilacji i timeouty nie liczą się jako
wykrycia.

| Plik | Zabite / razem |
|---|---|
| `hhdm_kontrakt.h` | 13 / 13 |
| `vmm_inicjalizacja.h` | 38 / 38 |
| `pmm.cpp` | 13 / 17 |
| `vmm.cpp` (wyrocznia strukturalna) | 6 / 6 |
| `kernel.cpp` (strukturalna) | 3 / 3 |
| `linker.ld` | 3 / 3 |
| generator granicy | 2 / 2 |
| `Makefile` | 1 / 2 |

Przeżywające — uzasadnienie równoważności:
- **PM4** (zerowanie po oznaczeniu wolnej): obie operacje wykonują się pod `BlokadaPMM` z wyłączonymi IRQ na jednym
  CPU. Żaden alokator nie obserwuje stanu pośredniego, więc mutant jest równoważny obserwacyjnie. Kolejność pozostaje
  w kodzie jako obrona na wypadek przyszłego SMP.
- **PM12 / PM13** (`PmmGotowyDlaVmm` bez `uklad_obrazu.poprawny` / bez `liczba_zakresow_hhdm > 0`): udane
  `InicjalizujPMMZKontraktem` zawsze rejestruje podkład obrazu (`dodaj_zakres_direct_map`, porażka zwraca `false`) i
  ustawia `uklad_obrazu` przed `pmm_zainicjalizowany = true`. Te koniunkty są redundantne w stanach osiągalnych (obrona
  w głąb).
- **PM14** (zapis zawsze dozwolony w decyzji PMM): ramki z aliasem R/O to wyłącznie podkład obrazu, który nie należy do
  `mapa_dostepnosci`, więc kontrola własności odrzuca go wcześniej. Na poziomie nagłówka ten sam warunek zabijają
  HK9 i VI12.
- **MK1** (`exit 1` → `true` w bramce): make wykonuje linie receptury osobno. Po `rm -f $@.tmp` linia `mv` zawodzi,
  build kończy się błędem i obraz nie powstaje, więc mutant jest równoważny wynikowo. Wczesny przebieg testu (linie
  złączone) był tu mniej wierny. Poprawiono go, a mutant MK2 (link bez `.tmp`) jest zabity.

Wcześniejsze przebiegi (zachowane):
- `bs-mutanty-1/2`: przerwane przez niejednoznaczny wzorzec i ubogie lustro, przed jakimkolwiek mutantem;
- `bs-mutanty-3`: 72 zabite / 7 przeżyło / 5 nieważnych, `wyniki-przebieg3.json`.

Przebieg 3 ujawnił dwie luki testów, które uzupełniono:
- rejestr z zakresem ≥ 4 GiB (HK4);
- brak `cli` (KR3).

## 8. Build produkcyjny i tożsamości

Świeże drzewo `prod-src` = `git archive HEAD` bez `docs/` + nakładka 18 plików (skróty zgodne). Build:
`x86_64-linux-gnu-gcc/g++-13`, `make -j1`, czas 3:05, RSS 340 MiB. Wbudowana bramka: `[GRANICA] PASS`. Ostrzeżenia
kompilacji: 29, zbiór **identyczny** z buildem IST (0 nowych).

| Artefakt | SHA-256 | Rozmiar |
|---|---|---|
| ELF BOOT-SAFE `prod/prod-6s5a-bs.elf` | `34a712afcd679dabc68d6c26438ebf5a25327d3816c4dec10b38bf6441fdae43` | 14 706 480 B |
| stripped BOOT-SAFE | `199afe59ee933ba1b018e1a59c52fd4107c89dfa2b2b44ae41257aeba3aa84bd` | 9 398 192 B |
| ELF IST (porównanie) | `dff9e44fc6f252ed5df2259e5fffb9c35f7e3957dbc9adabceca2b795897af95` | 14 655 800 B |
| stripped IST | `26c7641026312ed17accb45877ae7e813e18abe57758ab4f5463f04078a8d59c` | 9 390 000 B |

| Metryka | IST | BOOT-SAFE | Δ |
|---|---|---|---|
| `.text` | 1 255 984 | 1 262 848 | +6 864 B |
| `.rodata` | 521 552 | 522 448 | +896 B |
| `__kernel_end` | 0xD99000 | 0xD9B000 | +8 KiB (2 strony) |
| margines do 14 MiB (bramka) | — | 0x65000 = 413 696 B | — |
| statyczne tablice PT (`st_pt_okna_obrazu` 8, `st_hhdm_pt` 24, `st_pt_pierwsze_2m`) | bez zmian | bez zmian | 0 |
| maks. ramka stosu (audyt 6144/3072) | 5 536 B | 5 536 B | 0, SUKCES |
| nowe funkcje: `inicjalizuj<Ops>` 288 B, `waliduj_hhdm` 112 B, `PmmZwolnijRamke` 112 B, `InicjalizujVMM` 80 B, `decyzja_sanityzacji` 48 B | — | — | wszystkie < 3072 B |

Brak instrumentacji diagnostycznej:
- 0 symboli `diag6s5a*` (diagnostyczny v4 ma ich 49);
- 0 napisów DIAG, 0 makr `-D*DIAG*` w logu buildu;
- 12 symboli `VmmDiag*`/`epoka*` to produkcyjne API, zbiór identyczny z IST.

Napis zatrzymania BOOT-SAFE jest obecny (1).

Narzut na hoście (`narzut/`, g++-13 `-O2`, 3 powtórzenia, model z 12 zakresami RAM i 14 częściowymi PT):
- `waliduj_hhdm` ≈ **6,5 ms** (raz przy starcie);
- decyzja sanityzacji ≈ **3 ns** na 1 ramkę i ≈ **27 ns** na 16 ramek (na każde zwolnienie, plus samo zerowanie jak
  dotąd).

To liczby hosta, **nie** pomiar runtime jądra. Wydajność runtime nie jest deklarowana. Historyczne wyniki V5 (§9
raportu V5) pozostają bazą porównawczą.

## 9. Dowody V5 — zachowane, bez nowych twierdzeń

V5 dotyczy wyłącznie artefaktu historycznego i **nie jest** weryfikacją nowego jądra. Zestaw 12 migawek nie został
zmieniony. Historia zdarzeń: KOMPLETNA K0…K5. K5→K6: celowo nieobserwowana (`TYLKO_STAN`, 2 199 495 zdarzeń
nieobserwowanych). QEMU nie było ponownie uruchamiane.

**Stanowe wyjaśnienie +3 tablic K5→K6 (643 → 646)** z istniejących dowodów, bez twierdzeń o pochodzeniu zdarzeń:
- `atrybucja-10-11.json`: nowe 0xD13E000 (L3), 0xD13F000 (L2), 0xD140000 (L1), wszystkie w górnej połowie i we
  wszystkich 3 korzeniach; 0 zwolnień, 0 nowych liści.
- Przejście tablic migawki K6 (odczyt `ramki.bin`): PML4[320] = 0xD13E003 w korzeniach 0x7DB3B000, 0xC9D0000 i
  0xD059000; L3[0] → L2, L2[0] → L1; **L1 bez obecnych liści**. W K5 PML4[320] = 0 (obecne górne sloty: 256, 288,
  292, 296).
- Slot 320 = VA 0xFFFFA00000000000 = `ZarezerwowaneVA::VMM_SAMOTEST_WYSOKIE`.
- COM1 V5: licznik `tablice=612` zmienia się na `615` bezpośrednio po fazie diagnostycznej `PERF mapowanie-jadra`. Ta
  faza (`diag6s5a_sterownik.inc`) wykonuje 1 032 razy `VmmMapujNowaStroneJadra` / `VmmOdmapujStroneJadra` pod tym VA.
- `VmmOdmapujStroneJadra` celowo zostawia puste tablice pośrednie wspólne („Puste PT pozostaja wspolne”).
- Wniosek stanowy: jedna ścieżka PDP/PD/PT nowego slotu górnej połowy powstała przy pierwszym mapowaniu i jest
  propagowana do wszystkich korzeni; liść jest usunięty. Klasyfikacja **WYJASNIONE-STANOWO** jest utrzymana.

## 10. Pozostałe ustalenia: zakłócenia IRQ i IST

- **IRQ:** zerowanie zakresu ciągłego wykonuje się pod `BlokadaPMM` z wyłączonymi IRQ, a czas jest liniowy względem
  `n`. Tak samo było przed zmianą (stara implementacja też zerowała pod blokadą), a nowe okno nie powstało.
  Historyczne okna IRQ-OFF z V5 (VmmClone 2,6 ms, maks. przerwa timera 5,9 ms, 0 interwałów ≥ 12 ms) **nie były
  ponownie mierzone**, więc dla nowego jądra ich wartość jest nieznana (MISSING EVIDENCE IS NOT ZERO). Walidacja HHDM
  wydłuża jednorazowo start (≈ ms) przed włączeniem przerwań.
- **IST, wczesny rozruch (bez zmian, FAKT z fazy IST):** od `ltr` do `stos_jadra_inicjalizuj` jądro działa na stosach
  `.bss` bez strażników, więc przepełnienie IST w tym oknie jest niewykrywane. Nadal pozostaje hipoteza pętli #DF przy
  przepełnieniu w handlerze #DF. Ścieżka zatrzymania BOOT-SAFE działa na bieżącym stosie i nie zależy od IST.
- **Pozostałe ryzyka:**
  - `FizycznyZakresDoWirtualnego` nie jest bramkowany publikacją HHDM (dotyczy wywołujących sprzed publikacji;
    zwalnianie jest już bramkowane);
  - założenie jednego CPU;
  - historyczne narzędzie `narzedzia/brb/burv1_6r.py` (pozostawione bez zmian) nie zlinkuje bieżących źródeł bez
    `-L .granica-obrazu`;
  - nakładka diagnostyczna `narzedzia/fixtures/diag6s5a_r5/zastosuj_latke_r5.py` łata dawne ciało `pmm.cpp`
    (63c3f30) i na nowych źródłach się nie zastosuje, co jest oczekiwane;
  - zwolnienia przed publikacją HHDM (jeżeli wystąpią) stają się trwałym, raportowanym wyciekiem.

## 11. Wymagania akceptacji natywnej (plan — NIE wykonany)

Produkcyjny ELF `34a712af…` / stripped `199afe59…` (albo przebudowa z identycznych źródeł i porównanie skrótów).
Ścieżki: natywna BRB pod KVM i historyczna MB2/GRUB.

1. **Rozruch pozytywny:**
   - na COM1 log `[VMM] przestrzen jadra baza-cr3=0x…`;
   - brak `KRYTYCZNY BLAD INICJALIZACJI PAMIECI`;
   - brak lub zerowy licznik `[PAMIEC] ramki zatrzymane…`;
   - start do powłoki.
2. **Audyt mapowań offline (6-S.5a-AUD-R)** na migawce po starcie:
   - HHDM == rejestr PMM;
   - W^X okna obrazu;
   - brak U w górnej połowie;
   - PML4[256] wspólny dla wszystkich korzeni.
3. **Ścieżka porażki (osobny, oznaczony obraz testowy, nie produkcyjny):** wymuszony etap (np. pula PT 7 albo
   `GRANICA_OBRAZU`), oczekiwany komunikat etapu na COM1, zatrzymanie `cli; hlt`, brak #PF i brak grafiki.
4. **Regresje diagnostyczne do powtórzenia na nowym jądrze:**
   - IST 12/12;
   - model tablic 4 + k;
   - cykl klon/zniszczenie bez wycieku (d_tablice_netto 0, d_wolne 0);
   - pieczętowanie i zwalnianie ramek kodu;
   - cykl SHM i retencja W11;
   - proces i zakończenie;
   - okna IRQ-OFF i opóźnienia timera;
   - wydajność `VmmZwolnijRamkeKodu`, `map/unmap` i klonu względem V5.

   Powód: zmieniły się kod zwalniania (wszystkie ścieżki), publikacja HHDM, ochrona okna HHDM i układ `.bss`.
5. **Nakładka diagnostyczna** musi zostać przeniesiona na nowe źródła (§10) przed jakąkolwiek sesją diagnostyczną.
   Wymaga to osobnej decyzji właściciela.

## 12. Inwentaryzacja zmian (niezatwierdzone)

| Plik | Zmiana |
|---|---|
| `jadro/mm/hhdm_kontrakt.h` (**nowy**) | rejestr HHDM, `strona_w_rejestrze`, `przecina_rejestr`, `ocen_sanityzacje`, niezmienniki |
| `jadro/mm/vmm_inicjalizacja.h` (**nowy**) | `Etap`/`Wynik`, `maks_pt_okna_dla_granicy`, `sprawdz_plan_obrazu`, `waliduj_hhdm`, `waliduj_okno_obrazu`, `inicjalizuj<Ops>` |
| `jadro/mm/pmm.cpp` | kontrakt zwalniania `PmmZwolnij*` i nakładki zgodności, decyzja pod blokadą, liczniki, hak hosta `zeruj`, `PmmGotowyDlaVmm`, `PmmRejestrHhdm`, `PmmDirectMapAktywny`, reset publikacji przy reinicjalizacji |
| `jadro/mm/pamiec.h` | `WynikZwolnieniaRamki`, `PmmStatystykiZwalniania`, nowe deklaracje, `[[nodiscard]] Wynik InicjalizujVMM()`; stałe RING3/KERNEL bez zmian |
| `jadro/mm/vmm.cpp` | `przygotuj_mapowania_jadra` → `Wynik`; `OpsInicjalizacjiVmm` + `InicjalizujVMM`; `MAKS_PT_OKNA_OBRAZU` z funkcji + `static_assert`; `statyczna_tabela_z_pa`; ochrona okna HHDM w mapuj/odmapuj; sukces zwolnień tylko dla `ZWOLNIONA` |
| `jadro/rdzen/kernel.cpp` | `zatrzymaj_start_pamieci`, sprawdzenie wyniku, raport ramek zatrzymanych |
| `jadro/mm/kontrakt_pamieci.h` | deklaracja haka hosta `PmmHost::zeruj` (tylko `BURSZTYN_PMM_HOST_TEST`) |
| `jadro/arch/linker.ld` | `INCLUDE granica_obrazu.ld`; asercja 15 MiB zastąpiona trzema asercjami kontraktu |
| `narzedzia/granica_obrazu_ld.py` (**nowy**) | generator pliku granicy z `pamiec.h` |
| `Makefile` | reguła generatora, `-L .granica-obrazu`, link do `.tmp` + bramka + `mv`, cel `test-6s5a-boot-safe-host` |
| `.gitignore` | `.granica-obrazu/` |
| `narzedzia/test_bur_v2_qemu.py` | `-Wl,-L,.granica-obrazu` (zgodność linkowania jądra) |
| `testy/test_6s5a_boot_safe_host.cpp` (**nowy**) | test nagłówków A–E |
| `testy/test_6s5a_boot_safe_granica.py` (**nowy**) | test H2 (ld, generator, Makefile) |
| `testy/test_6s5a_boot_safe_struktura.py` (**nowy**) | niezmienniki integracji S1–S7 |
| `narzedzia/brb/mutanty_boot_safe.py` (**nowy**) | runner kampanii mutacyjnej |
| `testy/test_r1a_pamiec_host.cpp` | sekcja J, publikacja HHDM przed oczekiwaniem powtórnego zwolnienia |
| `testy/test_input_init_locks.cpp` | jawna publikacja HHDM po inicjalizacji PMM |
| `docs/brb/faza-6-s-5a-boot-safe.md` (**nowy**) | ten raport |

Bez zmian: SHM, planista, IST, PZB, interfejsy BRB, Tarcza, instalator, aktualizacje, `burv1_6r.py`, dowody
historyczne. Dowody nowego etapu w `.brb-build/6s5a-boot-safe/`:
- obciążenia `bs-*`;
- `host/`, `regresje/`, `mutanty/`;
- `prod-src/`, `prod/`;
- `elf/`, `pt/`, `granica/`, `narzut/`;
- `skladnia/`.

Limity zasobów: wszystkie obciążenia przez launcher (768M/1G/swap 0), sekwencyjnie, GCC 13, `-j1`. Strażnik przerwał 3
obciążenia (virtio, §7) i limitów nie podnoszono.

## 13. Prośba o akceptację

Proszę właściciela o decyzję w sprawie:
1. akceptacji H1–H4 na poziomie hosta (wynik powyżej) i zmian w plikach z §12;
2. dalszej ścieżki: natywna akceptacja produkcyjna wg §11 (czy i kiedy), ewentualne przeniesienie nakładki
   diagnostycznej, rozstrzygnięcie `test-virtio-pci` w budżecie pamięci.

Faza 6-S.5a i ZT-12 nie są zamykane automatycznie.
