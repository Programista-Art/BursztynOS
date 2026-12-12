# Faza 6-S.5a-FAIL-PREP — przygotowanie ograniczonej akceptacji ścieżek awaryjnych

Data: 2026-12-12. Gałąź `feature/bootloader` (HEAD = origin = `1bef5a7`, drzewo śledzone czyste). Źródło produkcyjne
artefaktów: `48f0f8d114ad8d83c3ef358d864937f36e7d2111`. Wyłącznie praca hostowa: **nie uruchamiano QEMU, KVM ani
TCG**, nie uruchamiano instalatora, brak commitów, pushy, scaleń i gałęzi. Dowody: `.brb-build/6s5a-fail-prep/`.

> EXPECTED FAILURE IS NOT AUTOMATIC SUCCESS · DEVICE STOP REQUEST IS NOT DMA QUIESCENCE · TERMINAL RETENTION IS NOT
> SUCCESSFUL RELEASE · POSITIVE NATIVE ACCEPTANCE IS NOT FAILURE-PATH ACCEPTANCE

**Wynik (host):**
- trzy osobne artefakty diagnostyczne (F-H1, F-H4, F-DMA), każdy z dokładnie jednym punktem wstrzyknięcia;
  wszystkie bramki obrazu PASS (§9);
- testy hosta na rzeczywistej logice produkcyjnej + nakładce: F-H1 19/19, F-H4 25/25, F-DMA 35/35;
- polityka akceptacji ścieżek awaryjnych i adapter obserwacji: 51/51 testów fikstur;
- mutacje: 15/15 wykrytych behawioralnie, wszystkie 10 wymaganych klas (§7);
- produkcja nietknięta (`git diff 48f0f8d HEAD -- jadro sterowniki Makefile *.ld` puste); artefakty i dowody V6
  bez zmian.

**Faza 6-S.5a i ZT-12 pozostają otwarte.** Sesje natywne są przygotowane (§10), nie wykonane; każda wymaga osobnej
autoryzacji właściciela.

---

## 1. Zakres i punkt wyjścia

| Pozycja | Stan |
|---|---|
| KVM3-V6-NATIVE-R + finalizacja offline (§14 V6-R) | zaakceptowane przez właściciela; **nie powtarzane**, brak jądra V7 |
| Polityka pozytywna `POLITYKA_NATYWNA_V6` (12 punktów) | **bez zmian**; nowa polityka nie importuje `akceptacja_kvm3v6` (test `test_polityka_v6_nienaruszona`) |
| Nowe sesje natywne | **0 wykonanych**; 3 przygotowane (F-H1, F-H4, F-DMA), bez rozszerzania liczby |
| F-RA1, F-RB1, W11 (niezgodna ramka), GPU G0–G5 | bez sesji w tym etapie; śledzenie w §11 |

### 1.1 Wyjaśnienie dokumentacyjne: różnica 528 (V6-R §14.2)

To wyjaśnienie dokumentacyjne. **Nie** zmienia zaakceptowanego łańcucha audytu ani raportu V6-R.

- 3627 = liczba **zapisanych** wyników ZWOLNIONA.
- 3099 = suma trzech kategorii, w których wynik jest przypisany do **adresu** ramki:
  - 1745: przejście netto potwierdzone bitmapą;
  - 1082: przydział i zwolnienie w tym samym przedziale;
  - 272: zwolnienie i ponowny przydział w K0→K1.
- 3627 − 3099 = **528**. Są to zwolnienia pośrednie w K4→T1: 799 operacji na 271 różnych ramkach. Każda z tych 271
  ramek ma jedno zwolnienie ostatnie, zaliczone do 1745. Pozostałe 799 − 271 = 528 to wcześniejsze zwolnienia tych
  samych ramek (przydział → zwolnienie → ponowny przydział → … w jednym przedziale).
- Te 528 wyników to **nie** brakujące zdarzenia i **nie** uszkodzenie PMM. Symulacja stanu z bitmapy PRZED (przydziały
  1, 5; zwolnienia 10, 11) sprawdza wyłącznie **stan końcowy** każdej dotkniętej ramki względem bitmapy PO (0
  niezgodności). Pośrednie przejścia tych 528 zwolnień są wyłącznie zapisane: bitmapa jest odczytywana tylko w punktach
  kontrolnych.

## 2. Punkty wstrzyknięcia (jedno na artefakt)

Nakładka `narzedzia/fixtures/diag6s5a_f/` jest nakładana na izolowaną kopię `git archive 48f0f8d` skryptem
`zastosuj_latke_f.py KATALOG --scenariusz FH1|FH4|FDMA`. Zasady:
- wszystkie kotwice są wyliczane w pamięci przed jakimkolwiek zapisem i każda musi wystąpić dokładnie raz;
- skrypt odmawia działania w repozytorium git i na kopii już załatanej;
- wygenerowany `diag6s5af_scenariusz.h` ustala `BURSZTYN_DIAG_6S5A_F_SCENARIUSZ` (FH1 = 1, FH4 = 4, FDMA = 7);
- `.diag6s5af.json` zapisuje skróty plików przed i po.

Plik `jadro/mm/vmm_inicjalizacja.h` (szablon produkcyjny inicjalizacji VMM) **nigdy** nie jest zmieniany; bramka
budowy porównuje go z `48f0f8d`.

### 2.1 F-H1: porażka `InicjalizujVMM` po zapisie CR3 (etap 7)

| Element | Treść |
|---|---|
| Plik / kotwica | `jadro/mm/vmm.cpp`, `OpsInicjalizacjiVmm::hhdm_czytelny` (kotwica `V_HHDM`) |
| Wstrzyknięcie | Odczyt HHDM nowej przestrzeni jest **rzeczywisty** (`v[0]`). Zniekształcane jest tylko **oczekiwanie**, z którym porównuje szablon: `st_pml4[0] ^ 0x200` (bit 9 AVL, bez znaczenia dla MMU). Funkcja `diag6s5af_fh1_oczekiwanie` zapisuje odczyty do rekordu i wypisuje linię `[6S5A-F] FH1 WSTRZYKNIECIE …` |
| Ścieżka po wstrzyknięciu | wyłącznie produkcyjna: szablon `InicjalizujVMM` → `hhdm_czytelny == false` → `zapisz_cr3(cr3_poprzedni)` → `return {HHDM_NIEDOSTEPNY (11), 0, pa}` → `kernel.cpp` → `zatrzymaj_start_pamieci` (`cli`, linie COM1, pętla `cli; hlt`) |
| Instrumentacja obserwacyjna (bez wpływu na decyzje) | liczniki odczytów i zapisów CR3, prób walidacji etapu 7, każdej publikacji (WP, strażnik, gotowość, HHDM PMM, zgłoszenie) |
| Czego **nie** robi | nie ustawia flag diagnostycznych ani wyników; nie dotyka `direct_map_aktywny`, `vmm_zainicjalizowany` ani CR3; nie wykonuje żadnego dostępu poza tym, który wykonuje produkcja |

### 2.2 F-H4: odmowa sanityzacji (kod 6) jednej dedykowanej ramki

| Element | Treść |
|---|---|
| Plik / kotwica | `jadro/mm/pmm.cpp`, predykat aliasu zapisywalnego w `decyzja_sanityzacji` (`P_PRED`) |
| Wstrzyknięcie | `diag6s5af_fh4_zapis(pa, produkcyjny)` zwraca `false` **tylko** dla PA uzbrojonej w `g_diag6s5af_pa` i tylko raz na trafienie; w pozostałych przypadkach zwraca wynik produkcyjny bez zmian |
| Ścieżka | produkcyjna: `PmmZwolnijRamke` → `decyzja_sanityzacji` = `ALIAS_TYLKO_DO_ODCZYTU` (5) → `ZATRZYMANA_BEZ_SANITYZACJI` (6) → ramka zostaje zajęta, `g_odmowy_sanityzacji` +1, `g_zatrzymane_ramki` +1 |
| Sterownik scenariusza (pętla PID 0, po „System operacyjny gotowy!”) | `ZaalokujRamke` → wzorzec 512 słów → K0 → uzbrojenie PA → **jedno** `PmmZwolnijRamke` → klasyfikacja `WlasnoscRamek::skutek` i `Bilans` → K1 → 64 przydziały kontrolne i ich zwolnienia → K2 |
| BOOT-SAFE-R2 | semantyka zachowana: decyzja „całość albo nic” bez zapisu; **brak** nieprawidłowego dereferencjowania HHDM i brak wywoływania błędu CPU |
| Zastrzeżenie | wstrzyknięcie fałszuje **wejście** decyzji (predykat) dla jednej ramki. Dowodzi obsługi odmowy w PMM i u właściciela. Nie dowodzi, że predykat wykrywa rzeczywisty alias tylko do odczytu; to pokrywają testy hosta BOOT-SAFE-R2 |

### 2.3 F-DMA: odmowa zwolnienia przy niepotwierdzonym wyciszeniu

| Element | Treść |
|---|---|
| Urządzenie | `virtio-rng-pci` z `rng-builtin` (jedyny dodatek profilu QEMU, tylko w F-DMA). Odstępstwo od planu (virtio-blk): brak obrazu dysku, zero ryzyka zapisu nośnika i instalatora; ta sama ścieżka transportu i DMA (`virtio_pci_*`, `virtio_dma_*`) |
| Plik / kotwica | `sterowniki/virtio/virtio_pci.cpp`, `virtio_pci_get_status` (`G_GET`) i `virtio_pci_set_status` (`G_SET`, tylko obserwacja) |
| Wstrzyknięcie | Dotyczy tylko uzbrojonego urządzenia i tylko po zapisie statusu 0. Odczyt 0 jest zastępowany statusem sprzed resetu, a flaga `dma_moze_byc_aktywne` **nie jest kasowana**. Zapis do urządzenia (reset) jest rzeczywisty |
| Ścieżka | produkcyjna: `virtio_rng_reset` → limit czasu bez potwierdzenia → zapis FAILED (0x80), kwarantanna bufora → sterownik scenariusza wywołuje `virtio_dma_zwolnij` → `dma_zatrzymaj_bez_wyciszenia` (`DMA_WYNIK_BRAK_WYCISZENIA` 0xD4A00001) → parkowanie deskryptora w `dma_zatrzymane[]` → urządzenie terminalne; **0 wywołań PMM** |
| Czego **nie** robi | nie ustawia flagi potwierdzenia; nie generuje zapisów urządzenia do pamięci; nie zwalnia ani nie restartuje urządzenia |

#### Podprzypadki F-DMA (rozróżnienie wymagane dyrektywą)

| Zjawisko | F-DMA (wybrany) | Dowód |
|---|---|---|
| żądanie resetu | tak, jedno (zapis status 0) | rekord `ZADANIA_RESETU == 1`, licznik zapisów statusu |
| zaobserwowane potwierdzenie | **nie** (odczyt maskowany) | `WYNIK_RESETU == 0`, `ODCZYTY_MASKOWANE > 0` |
| dostęp urządzenia, którego nie można wykluczyć | tak, w modelu sterownika | `dma_moze_byc_aktywne == 1` w K1/K2 (odczyt niezależny struktury urządzenia) |
| zachowana alokacja | tak | ramki rng i kolejki zajęte w bitmapie PMM (K0–K2), deskryptor zaparkowany z dokładną PA |
| próba zwolnienia | tak, jedna (`virtio_dma_zwolnij`) | wynik `false`, `dma_terminalny == 1`, `g_dma_bez_wyciszenia` +1 |
| terminalna odmowa PMM | **nie występuje**: zwolnienie odmówione przed PMM (0 wejść PMM w zakresach DMA) | `WEJSCIA_ZAKRESOW == 0`, `SANITYZACJE_ZAKRESOW == 0` |

- **F-DMA-B** (odmowa PMM przy zwolnieniu DMA po **potwierdzonym** resecie: kod 6, rekord `ODMOWA_PMM`) to osobny
  podprzypadek. Ma pokrycie hosta (VIRTIO-R, GPU-SAFE).
- Wymagałby **drugiego** artefaktu i **drugiej** sesji. Nie jest dodawany. Opcjonalny, tylko po osobnej decyzji
  właściciela.
- Stan urządzenia po stronie QEMU (`x-query-virtio-status`) jest zapisywany wyłącznie **informacyjnie**. QEMU rzeczywiście
  przyjmuje reset, więc status 0 po stronie urządzenia nie zmienia oceny. Polityka nie traktuje go jako dowodu
  wyciszenia ani jego braku (test `test_fdma_stan_qemu_nie_jest_dowodem_wyciszenia`).
- Wniosek ograniczony: sesja dowiedzie, że **sterownik** traktuje żądanie zatrzymania jako niewystarczające i zachowuje
  własność. Nie dowiedzie zachowania prawdziwego urządzenia, które ignoruje reset.

## 3. Rozdzielność artefaktów

| Kontrola | Mechanizm |
|---|---|
| jeden scenariusz na kopię | `PLAN[scenariusz]` w `zastosuj_latke_f.py`; test `test_jeden_scenariusz_jedno_wstrzykniecie` sprawdza, że hak każdego innego scenariusza jest **nieobecny** w źródle, a pliki spoza planu są bajtowo równe bazie |
| jeden scenariusz w ELF | bramka 3 budowy: hak scenariusza (nm/DWARF) obecny wyłącznie dla swojego scenariusza; `Diag6s5aF::przebieg` tylko w FH4 i FDMA; rekord w `.data` ma magię `FALPREP1`, wersję 1 i **kod scenariusza**; brak symboli kampanii pozytywnych (R3/R4/R6, 6S4) |
| brak wstrzyknięć w produkcji | `git diff 48f0f8d HEAD -- jadro sterowniki Makefile *.ld` puste; test `test_produkcja_bez_symboli_nakladki` (brak `diag6s5af` w plikach produkcyjnych drzewa) |
| brak łączenia błędów | F-H1 nie ma sterownika scenariusza (zatrzymanie przed startem); F-H4 i F-DMA mają osobne gałęzie `#if` i osobne punkty kontrolne |

## 4. Oczekiwania (zachowanie oczekiwane vs nieoczekiwane)

| Scenariusz | Oczekiwana porażka | Nieoczekiwane (odrzucenie) |
|---|---|---|
| F-H1 | znaczniki: `FH1 WSTRZYKNIECIE` → `[VMM] KRYTYCZNY … etap=0x…0B kod=0 szczegol=<pa nowego PML4>` → `[VMM] HHDM nieczytelny w aktywnym CR3` → `[KERNEL-PANIC] Start zatrzymany`; CR3 przywrócony; zero publikacji; IF = 0, CPL 0, RIP == adres pętli `cli; hlt` z ELF; stan nieruchomy w dwóch obserwacjach ≥ 5 s | jakiekolwiek wyjście COM1 po linii paniki (poza pustymi); `[VMM] przestrzeń jądra`, „System operacyjny gotowy”, `PUNKT`, `[PAMIEC] ramki zatrzymane`; `direct_map_aktywny`, `vmm_zainicjalizowany`, `bazowe_pml4_jadra`, `globalne_pml4` ≠ 0; zmiana liczników odmów/zatrzymań po porażce; inny etap; CR3 = nowy |
| F-H4 | jedno zwolnienie → kod 6 → `ZACHOWANA`, rekord terminalny, bilans 0/1; ramka zajęta w bitmapie i z nienaruszonym wzorcem w K1 i K2; liczniki odmów/zatrzymań +1 dokładnie raz; 64 przydziały kontrolne bez kolizji | ramka wolna; zapis do ramki (sanityzacja / ponowne użycie); bilans liczący porażkę jako zwolnienie; drugie trafienie / wejście PMM (ponowienie); panika |
| F-DMA | jedno żądanie resetu bez potwierdzenia; FAILED; kwarantanna; odmowa zwolnienia; deskryptor zaparkowany z dokładną PA, stanem ZATRZYMANY i wynikiem BRAK_WYCISZENIA; `dma_moze_byc_aktywne` nadal 1; kolejka nadal ŻYWA u właściciela; 0 wejść PMM; brak przydziału na urządzeniu terminalnym; K1→K2 bez zmian | reset uznany za potwierdzony; utrata/zerowanie deskryptora; jakiekolwiek wejście PMM w zakresie DMA; ponowienie lub restart; kolejka zwolniona |

## 5. Polityka akceptacji ścieżek awaryjnych (`narzedzia/brb/awaryjne_6s5a.py`)

- Minimalna, reużywa istniejącej infrastruktury:
  - tożsamość v1 i jej walidacja: `migawka_6s5a.wczytaj_kontrakt_tozsamosci`;
  - generator: `kontrakt_kvm3_6s5a.py` z adapterem `sesja_awaryjna_6s5a.py`;
  - manifest narzędzi: `manifest_narzedzi_kvm3p.zbuduj/sprawdz/sprawdz_zaladowane`;
  - układ: `uklad_jadra_kvm3.zbuduj` + sekcja `awaryjny`.
- Nie jest ogólnym frameworkiem audytu. Wymagań gotowości V6 nie nakłada na F-H1.
- Kontrakt awaryjny `bursztyn-kontrakt-awaryjny-6s5a` wiąże:
  - scenariusz i jego kod;
  - **oczekiwany punkt awarii** (tekst wiążący, porównywany z definicją scenariusza);
  - punkty obserwacji;
  - nazwę sesji;
  - SHA-256 pliku kontraktu tożsamości;
  - commit i manifest narzędzi.
- Decyzje:

| Decyzja | Kod | Kiedy |
|---|---|---|
| `AKCEPTACJA-AWARYJNA` | 0 | wszystkie warunki spełnione, zero braków, zero odrzuceń |
| `ODRZUCONE` | 1 | jakikolwiek warunek fałszywy (zachowanie niezgodne, rekord innego scenariusza, niezgodna tożsamość) |
| `NIEKOMPLETNE` | 2 | brak dowodu: brak pliku / skrótu / obserwacji / znacznika, VM nienieruchoma, timeout, sesja nie zakończona przez adapter |

Zasady:
- **Samo zatrzymanie gościa nigdy nie daje PASS**: F-H1 wymaga 74 niezależnych warunków (znaczniki, rejestry, bajty
  pętli z obrazu, rekord, zmienne publikacji odczytane osobno, liczniki PMM, dwie identyczne obserwacje). Test
  `test_fh1_sam_postoj_bez_dowodow_nie_jest_akceptacja`.
- Każdy brak znacznika oczekiwanego to `NIEKOMPLETNE` (nie PASS). Każde nieoczekiwane wyjście po fail-stop lub przy
  braku publikacji to `ODRZUCONE`.
- Każdy plik dowodu ma SHA-256 i długość. Ścieżki są sanityzowane (tylko wewnątrz katalogu sesji).
- Kontrakt leżący w katalogu sesji jest odrzucany jako niezależny.
- Liczba warunków przy kompletnym dossier: F-H1 74, F-H4 60, F-DMA 68.

Adapter `narzedzia/brb/sesja_awaryjna_6s5a.py`:
- obserwacja: `stop` przez QMP → weryfikacja wstrzymania → ścisłe parsowanie rejestrów → odczyt symboli z układu do
  plików `obs-NN-<punkt>/*.bin` ze skrótem → ponowny odczyt rejestrów (`vm_nieruchoma`);
- F-H1: bajty `RIP-2..RIP+1`;
- F-H4: ramka fizyczna z PA podanej w COM1;
- F-DMA: struktura kolejki oraz stan urządzenia z QEMU, wyłącznie informacyjnie;
- bez `--wykonaj-kvm` tylko kontrola tożsamości (kod 10, bez QEMU).

### 5.1 Procedura zewnętrznej obserwacji zatrzymanego gościa (F-H1)

1. Adapter czeka na linię `[KERNEL-PANIC] Start zatrzymany` (budżet ≤ 300 s), potem 2 s ciszy COM1.
2. **FH1-STOP-1**:
   - QMP `stop`; `query-status` == paused;
   - rejestry (`info registers`): IF, CPL, CR3, RIP, HLT;
   - 4 bajty pod `RIP-2`;
   - zmienne publikacji i liczniki PMM z adresów układu;
   - rekord `g_diag6s5af_dowod`;
   - liczba bajtów COM1 przed i po;
   - ponowny odczyt rejestrów (identyczność); `cont`.
3. Odstęp ≥ 5 s. **FH1-STOP-2**: to samo. Polityka wymaga stanu identycznego (brak postępu) i COM1 bez nowych bajtów.
4. Zakończenie: `quit` po komplecie, powód `ZAKONCZONO-PO-OBSERWACJACH`; inaczej `NIEKOMPLETNE`.

## 6. Testy hosta

| Zestaw | Wynik | Co testuje |
|---|---|---|
| `testy/test_6s5a_fail_prep_host.cpp` `-DFP_SCEN=1` (F-H1) | **19/19** | **Rzeczywisty** szablon `vmm_inicjalizacja.h` z modelem Ops zgodnym 1:1 z załataną kopią. Przypadek kontrolny bez wstrzyknięcia (OK, publikacja). Ze wstrzyknięciem: etap 11, `szczegol == pa`, zapisy CR3 [nowy, poprzedni], zero publikacji, COM1 bez kontynuacji |
| `-DFP_SCEN=4` (F-H4) | **25/25** | **Rzeczywisty** `pmm.cpp` (sekcja J mapy pamięci) i sterownik scenariusza. Obserwator w oknach K0–K2. Ramka kontrolna. Wyczerpanie puli bez kolizji z ramką zatrzymaną (`ZaalokujRamkeWZakresie(pa, pa+4K) == nullptr`). Rejestrator `zeruj` (0 zapisów) |
| `-DFP_SCEN=7` (F-DMA) | **35/35** | **Rzeczywiste** `virtio_pci.cpp`, `virtio_rng.cpp`, `virtqueue.cpp`, `dma.cpp` z atrapą urządzenia, której reset faktycznie zeruje status. Urządzenie kontrolne nieuzbrojone (reset potwierdzony). Obserwator czyta rejestr statusu atrapy |
| `testy/test_awaryjne_6s5a.py` | **51/51** | Fikstury dossier (§5): poprawne → AKCEPTACJA, każda wada → ODRZUCONE/NIEKOMPLETNE. Zgodność indeksów rekordu z nagłówkiem. Nakładka: jednoznaczność, odmowa, brak zapisu częściowego, wyłączność haków. Adapter z atrapą QMP. Profil QEMU. Pętla fail-stop z obrazu ELF |

- Uruchamiacz: `narzedzia/brb/fail_prep_host.py` (receptury z `make -n` kopii; g++-13; `-fno-sanitize-recover=all`).
- Skan instrukcji uprzywilejowanych: 0 we wszystkich trzech binariach.
- Wszystko przez chroniony uruchamiacz: 768 MiB / 1 GiB / swap 0, sekwencyjnie. Szczyt F-H4 249 MiB, F-DMA 445 MiB.

**Regresje dotknięte:** brak. Żaden plik produkcyjny ani istniejące narzędzie nie zostały zmienione (wszystkie zmiany
to nowe, nieśledzone pliki). Historycznych zestawów nie powtarzano.

## 7. Mutacje (`narzedzia/brb/mutanty_fail_prep.py`)

Zasady klasyfikacji:
- **ZABITY** tylko przy wykonanym teście zakończonym porażką asercji (C++ kod 1; unittest `FAILED` bez `errors`);
- błąd kompilacji, linkowania, skanu lub infrastruktury to **NIEWAŻNY**, nigdy zabity;
- kontrola niezmutowana każdego celu musi przejść, inaczej kampania jest nieważna.

Kampanie:

| Kampania | Wynik |
|---|---|
| `mutanty-1` | **NIEWAŻNA** (`mutanty-1.NIEWAZNY.txt`): błąd klasyfikacji kontroli Python w narzędziu |
| `mutanty-2` | 14/15 ZABITE. P03 PRZEŻYŁ, co ujawniło lukę testu: brak fikstury z błędnym wpisem zaparkowanym przy poprawnej liczbie. Dodano `test_fdma_utrata_tozsamosci_zaparkowanego_odrzucona` |
| `mutanty-3-polityka` | 5/5 ZABITE (powtórzenie mutantów polityki po dodaniu testu) |
| `mutanty-4` | pełna kampania na **końcowej** nakładce (po korekcie §14 B-3) — wynik w §7.1 |

### 7.1 Wynik końcowy (`mutanty-4`)

- Kontrole niezmutowane: F-H1 19/19, F-H4 25/25, F-DMA 35/35, polityka 51/51 OK.
- **15/15 ZABITE, 0 przeżyłych, 0 nieważnych; wykryte klasy 1–10 (wszystkie wymagane).**
- Kopie robocze: `src-FH1`, `src-FH4`, `src-FDMA` (końcowa nakładka). Każdy mutant to kopia twardych dowiązań i jedna
  zamiana tekstu, zapisywana jako nowy i-węzeł.
- Raport: `.brb-build/6s5a-fail-prep/mutanty-4/raport.json`.

| ID | Klasa dyrektywy | Mutacja | Wykrycie (przykładowe asercje) |
|---|---|---|---|
| M01 | 1 kontynuacja po porażce VMM | szablon: brak `return` po porażce etapu 7 | etap ≠ 11; publikacje ≠ 0; `[VMM] przestrzen jadra` w COM1 |
| M02 | 2 przedwczesna gotowość HHDM | `publikuj_hhdm_pmm()` przed walidacją etapu 7 | `PUB_HHDM_PMM ≠ 0`; `g_dm` ustawione przy porażce |
| M03 | 3 brak przywrócenia CR3 | usunięte `zapisz_cr3(cr3_poprzedni)` | zapisy CR3 ≠ [nowy, poprzedni]; CR3 modelu = nowy |
| M04 | 4 ramka zatrzymana wraca do puli | gałąź kodu 6 woła `ustaw_ramke_wolna` | ramka wolna w K1/K2; licznik wolnych zmieniony |
| M05 | 5 porażka liczona jako sukces | `skutek(6)` → ZWOLNIONA | `SKUTEK ≠ ZACHOWANA`; bilans 1/0; linia COM1 |
| M06 | 6 niepotwierdzony reset jako potwierdzony (sterownik) | `reset_confirmed = true` po limicie | brak kwarantanny/FAILED; brak parku |
| M06b | 6 (transport) | `virtio_pci_reset` zwraca `true` bez potwierdzenia | odmowa zwolnienia nie występuje; brak parku |
| M07 | 7 odrzucenie metadanych DMA | parkowanie zastąpione zerowaniem deskryptora | `dma_zatrzymanych ≠ 1`; brak PA w parku |
| M08a | 8 ponowienie zwolnienia terminalnego (PMM) | sterownik FH4 ponawia `PmmZwolnijRamke` | trafienia/wejścia = 2; liczniki odmów +2 |
| M08b | 8 (DMA) | `virtio_dma_zwolnij` ożywia zaparkowany i zwalnia | wejścia PMM w zakresie DMA; ramki wolne |
| M09 | 9 akceptacja brakujących dowodów | polityka ignoruje `braki` | 10 testów NIEKOMPLETNE |
| M10 | 10 akceptacja kontynuacji gościa | polityka pomija warunek ciszy po fail-stop | `test_fh1_kontynuacja_po_fail_stop_odrzucona` |
| P01 | 3 (polityka) | brak warunku CR3 == poprzedni | `test_fh1_brak_przywrocenia_cr3_odrzucony` |
| P02 | 4 (polityka) | brak warunku bitmapy PMM | `test_fh4_ramka_wrocila_do_puli_odrzucone` |
| P03 | 7 (polityka) | brak warunku tożsamości zaparkowanego | `test_fdma_utrata_tozsamosci_zaparkowanego_odrzucona` |

## 8. Tożsamości

Wspólne dla trzech artefaktów:
- źródło `48f0f8d114ad8d83c3ef358d864937f36e7d2111`;
- BRB EFI `6aaf8dd2…`, `tapety.pak` `ffa30925…`, instalator EFI `30d596b7…` — te same co V6;
- parametry ISO jak V6 (epoka 1796500000, 1280×720@60).

| Pozycja | F-H1 | F-H4 | F-DMA |
|---|---|---|---|
| ELF | `2d032929…` | `ca300024…` | `780ebd4a…` |
| jądro stripped | `28fdf213…` | `bc86ca2a…` | `2748138c…` |
| ISO | `04e2361c…` | `b4d90419…` | `57cfa9c2…` |
| plik układu / `uklad_sha256` | `49ce8670…` / `00470d06…` | `6e05bbc4…` / `99c5a17f…` | `38543cf4…` / `6eda22c2…` |
| lista instrumentacji (`pliki-instrumentacji.sha256`) | `8f5fe7da…` | `3b8833e7…` | `a2fd39fc…` |
| pliki zmienione (SHA po nałożeniu) | `vmm.cpp` `1b020b9c…`, `kernel.cpp` `ecf0b0e9…` | `pmm.cpp` `37544f3c…`, `kernel.cpp` `6b0c58a7…` | `pmm.cpp` `7fa663b0…`, `kernel.cpp` `6b0c58a7…`, `virtio_pci.cpp` `51244a21…` |
| kontrakt tożsamości v1 (`kontrakt_kvm3_6s5a.py`, 0 błędów) | `98ef3fb6…` | `f6f02a35…` | `13aa32f4…` |
| `rip_fail_stop` (F-H1) | `0x1b7e32` (`start_jadra`, `zatrzymaj_start_pamieci` wbudowana; bajty `fa f4 eb fc` od `0x1b7e30`) | — | — |
| próba na sucho adaptera (bez QEMU) | kod 10, ZGODNA | kod 10, ZGODNA | kod 10, ZGODNA |

- Pełne skróty: `.brb-build/6s5a-fail-prep/kontrakty/SCEN/artefakty-SCEN.sha256` oraz `artefakty/SCEN/skroty.txt`.
- Manifest narzędzi (projekt, 22 pliki z zależnościami przechodnimi): `kontrakty/manifest-narzedzi.PROJEKT.json`
  (`e36ae530…`).
- Kontrakty awaryjne `kontrakt-awaryjny-SCEN.PROJEKT.json` są związane z HEAD `1bef5a7`, który **nie zawiera** nowych
  narzędzi. Służą wyłącznie próbie na sucho. Przed sesją należy je wygenerować ponownie po commicie właściciela
  (§14 B-1).

## 9. Bramki budowy (GCC 13, `-j1`, chroniony uruchamiacz 768 MiB / 1 GiB / swap 0, sekwencyjnie)

Skrypty:
- `.brb-build/6s5a-fail-prep/artefakty/przygotuj_f.sh` — kopia strumieniowa + nakładka + bramka 0 (tylko I/O, przed
  uruchamiaczem);
- `buduj_f.sh SCEN [kontynuuj]` — tryb `kontynuuj` dotyczy istniejącego ELF i sprawdza jego skrót.

| Bramka | Kryterium |
|---|---|
| 0 źródło | skróty blobów kopii == `git ls-tree 48f0f8d` poza **dokładnie** plikami planu scenariusza; dodane wyłącznie pliki nakładki; `vmm_inicjalizacja.h` == baza |
| 1 granica obrazu | `granica_obrazu_kvm3v4.py`: werdykt PASS, `__kernel_end` z marginesem |
| 2 pula PT | `static_assert(MAKS_PT_OKNA_OBRAZU == 8)`; przegląd baz PT: `sukces`, maks 8 |
| 3 scenariusz | §3 |
| 4 W^X i R1B | `test_4cs_wx_host` na ELF; `test_r1b_wejscie_host` (kontrakt wejścia na ELF + stripped; skan uprzywilejowanych) |
| 5 stos | `make audit-stos-jadra` (progi bez zmian: 6144/3072) |
| układ | `awaryjne_6s5a.py uklad`: zero braków (symbole, pola DWARF F-DMA, adres pętli fail-stop F-H1) |

| Bramka | F-H1 | F-H4 | F-DMA |
|---|---|---|---|
| 0 źródło (bloby 3393, brakujące 0, dodane 7) | PASS (`vmm.cpp`, `kernel.cpp`) | PASS (`pmm.cpp`, `kernel.cpp`) | PASS (`pmm.cpp`, `kernel.cpp`, `virtio_pci.cpp`) |
| budowa (czas / RSS) | 3:02 / 340 MiB | 3:04 / 340 MiB | 3:03 / 340 MiB |
| 1 granica obrazu | PASS, `__kernel_end` 0xdd4000, margines 180224 B | PASS, 0xdd6000, 172032 B | PASS, 0xdd6000, 172032 B |
| 2 pula PT | 8 (maks 8) | 8 | 8 |
| 3 scenariusz | PASS (powtórzona poprawioną bramką na końcowym ELF) | PASS | PASS |
| 4 W^X / R1B | 124/0, 201/0 | 124/0, 201/0 | 124/0, 201/0 |
| 5 stos | PASS (maks. ramka 3376 B, progi bez zmian) | PASS | PASS |
| układ (braki) | 0 | 0 | 0 (9 symboli, 23 pola DWARF) |
| szczyt scope / min. MemAvailable | 548 MiB / 4869 MiB | 653 MiB / 4573 MiB | 566 MiB / 4813 MiB |

Przebiegi nieważne lub zastąpione: wszystkie zachowane i oznaczone (`artefakty/obciazenia/NIEWAZNY-1…7`,
`FH1.ZASTAPIONY-1`, `FH4.NIEWAZNY-1`). Przyczyny w §14 B-3. Limitów nie zmieniano.

## 10. Procedury natywne (przygotowane, **NIE wykonane**)

Skrypt: `.brb-build/6s5a-fail-prep/natywne/preflight-i-sesja-f.sh SCEN sprawdz|uruchom`. Jedna sesja na scenariusz.
**Każda wymaga osobnej autoryzacji.** Autoryzacja jednego scenariusza nie obejmuje pozostałych. Sesji jest 3 (F-H1,
F-H4, F-DMA). F-DMA-B, F-RA1, F-RB1 i GPU nie są dodawane.

| Krok | Treść |
|---|---|
| warunki wstępne (właściciel) | commit nowych narzędzi; wygenerowanie kontraktu tożsamości (`kontrakt_kvm3_6s5a.py`, adapter = `sesja_awaryjna_6s5a.py`, instrumentacja = `pliki-instrumentacji.sha256`) i kontraktu awaryjnego (`awaryjne_6s5a.py kontrakt`); zatwierdzenie skrótów w `kontrakty/oczekiwane-SCEN.sha256` |
| preflight (fail-closed) | HEAD == origin == `narzedzia_commit`; skróty artefaktów i kontraktów; kontrakt awaryjny poprawny i związany z tożsamością; układ bez braków i == tożsamość; powtórzone bramki granicy i PT; ISO: jądro == stripped, EFI == `brb-x64.efi`; profil QEMU: KVM, `-m 2G`, `-smp 1`, jeden `-serial` (bez COM2), CD/OVMF tylko do odczytu, brak dysków zapisywalnych, `virtio-rng-pci` wyłącznie w F-DMA; `/dev/kvm`; brak innego QEMU i obciążeń; katalog sesji nie istnieje; MemAvailable ≥ 4096 MiB; próba na sucho kod 10 |
| sesja | `uruchom_obciazenie.py --qemu --memory-high 2816M --memory-max 3G --swap-max 256M --cpu-quota 300% --limit 400`; budżet adaptera ≤ 300 s; **bez ponowień**; start QEMU zużywa autoryzację niezależnie od wyniku |
| decyzja | `awaryjne_6s5a.py decyduj` (kontrakty poza katalogiem sesji) → `decyzja-SCEN.json`; kod sesji **nie** jest akceptacją |

## 11. Śledzenie kryteriów (traceability)

| Kryterium | Oryginalne kryterium | Dowód hosta | Dowód natywny | Niepokryte zachowanie | Natywnie wymagane? | Wyjątek właściciela? |
|---|---|---|---|---|---|---|
| **F-H1** | porażka `InicjalizujVMM` po zapisie CR3: przywrócenie CR3, brak publikacji HHDM, brak #PF (plan §F-H1; V6-R §14.5 prio 1) | BOOT-SAFE etapy 1–6; ten etap 19/19 + mutanty M01–M03, P01, M10 | brak (sesja przygotowana) | realny przełącznik CR3/TLB i kolejność publikacji na sprzęcie | **tak** (obowiązkowa) | nie, jeśli sesja PASS |
| **F-H4** | odmowa sanityzacji: kod 6, ramka zajęta, klasa „zachowane” (V6-R §14.5 prio 3) | R / R2 / BOOT-SAFE-R2; ten etap 25/25 + M04, M05, M08a, P02 | V6: wyłącznie kod 0 | natywna klasa „zachowane” i liczniki | **tak** (obowiązkowa) | nie, jeśli sesja PASS |
| **F-DMA** | odmowa zwolnienia + nieudane wyciszenie: park, `dma_terminalny`, brak zwolnienia PMM (V6-R §14.5 prio 2) | VIRTIO-R; ten etap 35/35 + M06, M06b, M07, M08b, P03 | brak | prawdziwe urządzenie ignorujące reset (niemożliwe bez złośliwego urządzenia); F-DMA-B (odmowa PMM po potwierdzonym resecie) | **tak** (A); B opcjonalny | B: decyzja właściciela (pokrycie hostem) |
| **F-RA1** | terminalne zatrzymanie przestrzeni procesu przy zniszczeniu (kod ≠ 0 liścia) | host R 1971 OK | V6 F2: logika terminalna SHM PASS (przyczyna inna) | natywny kod ≠ 0 przy niszczeniu przestrzeni procesu | zalecana, nie obowiązkowa (V6-R §14.5 prio 4) | **tak**, aby zaliczyć jako ryzyko pokryte hostem |
| **F-RB1** | HHDM niedostępny przed publikacją (API wykonawcze przed publikacją) | host R-B1 773 PASS | V6: publikacja potwierdzona w każdym punkcie | natywne wywołanie przed publikacją (nieosiągalne w produkcji bez błędu kolejności) | opcjonalna (prio 5) | **tak** |
| **W11** | liść z niezgodną ramką → `BladTerminalny`, PID/generacja nieużyte, retencja | `test_6s4_cykl_shm_host` | V6 §14.4: PARTIAL (przyczyna F2 PASS; wariant niezgodnej ramki NOT RUN) | wariant niezgodnej ramki natywnie; bilans `kmalloc` natywnie | opcjonalna (stan nieosiągalny przy A1–A4) | **tak** (PARTIAL → decyzja) |
| **GPU G0–G2, G4** | init, kursor, modeset, rollback (plan GPU) | GPU-SAFE 25/25 + regresje 15/15 | brak | zgodność sprzętowa | nie (zgodność) | nie wymagany do 6-S.5a |
| **GPU G3 + G5** | zwolnienie backingu dopiero po fence w controlq; zwolnienie po **potwierdzonym** resecie | GPU-SAFE (fence, nieaktualny fence, odmowa PMM) | brak | czas życia backingu podczas modesetu; potwierdzony reset; FENCE dotyczy wyłącznie controlq (nie jest barierą globalną, nie obejmuje cursorq) | **tak**, bo VirtIO-GPU pozostaje wspieranym kandydatem; nie dodane w tym etapie (bez rozszerzania liczby sesji) | decyzja właściciela o terminie; **nie** jest przeklasyfikowane jako opcjonalne |
| **Multiboot2** | historyczna ścieżka MB2/GRUB: `InicjalizujPMM` → `zbuduj_z_multiboot2` (BOOT-SAFE §1) | testy hosta adaptera MB2 i kontraktu pamięci | V6/BOOT-SAFE-NATIVE: tylko BRB (MB2 NOT RUN) | rozruch MB2 natywnie | według statusu MB2 jako ścieżki wydania | **tak**, jeśli MB2 pozostaje wspierane bez sesji |
| **Końcowa akceptacja produkcyjna** | akceptacja-hostowa §12 (świeża budowa produkcyjna, jedna sesja KVM, audyty w punktach cyklu życia, wydajność, kontrakt 6-S.5b) | AUD-R, host PASS | BOOT-SAFE-NATIVE (produkcja, z brakami §10 tamtego raportu); V6 (diagnostyczny) | wydajność wariantu produkcyjnego, ścieżki awaryjne na artefakcie produkcyjnym (z definicji nieosiągalne bez wstrzyknięcia) | według §12 akceptacji hostowej | decyzja właściciela o zakresie |

Żadne kryterium obowiązkowe nie zostało przeklasyfikowane na opcjonalne.

## 12. ZT-12: macierz wymagań

Źródła:
- `faza-6-s-1-pakiet-decyzyjny.md` §0, §3, §5 (T12-01..20), §15–§16 (D-01..D-09, kamienie);
- `faza-6-s-4-cykl-zycia-shm.md` §14;
- V6-R §14.5.

Kamień 6-S.5a z §16: „audytor i skaner diag, testy T12 jako **oczekiwane wykrycia** bez zmiany produkcji; linia bazowa:
wszystkie legalne ścieżki 0 konfliktów”.

| Wymaganie | Źródło | Status | Uzasadnienie |
|---|---|---|---|
| audytor tablic `audytuj_globalnie` (wyrocznia niezależna od mechanizmu) | 6-S.1 §5, kamień 6-S.5a | **spełnione** | AUD/AUD-R, natywnie V6 (0 konfliktów U+X w punktach) |
| linia bazowa: legalne ścieżki 0 konfliktów | kamień 6-S.5a | **spełnione** (w zakresie V6: 1 vCPU, KVM, diag) | V6-R §1–§13 |
| F6: kolejność sprzątania SHM | 6-S.1 §3.5, 6-S.4 | **spełnione** | 6-S.4 + V6 F1/F2 |
| ramka SHM nie wraca do PMM przy żywym liściu | 6-S.4 §14 | **spełnione** | host 15 mutantów + natywnie 6-S.4/V6 |
| nieudana pieczęć / kwarantanna (T12-10, T12-11) jako ścieżki awaryjne pamięci | 6-S.1 §5 | **oczekuje na natywne scenariusze awaryjne** | F-H4 (klasa „zachowane”, brak ponowień) i F-DMA (retencja terminalna) są najbliższymi natywnymi dowodami zasady „retencja ≠ zwolnienie”. T12-10/11 dla ramek kodu pozostają testami hosta |
| porażka inicjalizacji pamięci bez publikacji (granica BOOT-SAFE) | BOOT-SAFE, V6-R §14.5 | **oczekuje na natywne scenariusze awaryjne** | F-H1 |
| T12-01..09, T12-12..17, T12-19 (licznik mapowań E1–E7, odmowa przy aliasie pod dowolnym VA) | 6-S.1 §5, D-01 | **zależne od 6-S.5b** | wymagają licznika (opcja D, warunkowo przyjęta, implementacja nieautoryzowana); **nie implementowane** |
| T12-18 / D-08 (progi wydajności) | D-08 | **zależne od 6-S.5b** | najpierw pomiar linii bazowej, potem licznik |
| PMM nie zna właściciela ani liczby mapowań (brak ogólnego dowodu „wolna ramka nie jest zmapowana” dla grafiki, stosów, modułów, alokacji jądra) | 6-S.4 §14 | **zależne od 6-S.5b** | zakres opcji D |
| K15 sprawdza tylko aliasy HHDM i VA == PA (D-02: pełny skan tylko diagnostyczny) | 6-S.1 §0, 6-S.4 §14 | **nierozstrzygnięte** | decyzja projektowa D-02 obowiązuje; domknięcie wymaga 6-S.5b albo jawnej akceptacji ryzyka |
| loader ignoruje wynik zniszczenia (`posprzataj_przestrzen_po_bledzie`) | 6-S.4 §14 | **nierozstrzygnięte** | wyciek przy odmowie, nie alias; brak sesji, która to zamknie; wymaga decyzji (naprawa vs akceptacja ryzyka) |
| stan terminalny celowo wycieka zasoby i trwale zajmuje slot (z 16) | 6-S.4 §14, W11 | **nierozstrzygnięte** | brak mechanizmu odzysku; decyzja projektowa; W11 PARTIAL |
| T12-20 (A3: brak liści U w bazie) | 6-S.1 §5 | **spełnione** | audyt bazy (AUD/V6) |

Proponowana macierz zamknięcia (do decyzji właściciela; **ZT-12 nie jest zamykane**):

| Grupa | Warunek zamknięcia |
|---|---|
| spełnione | potwierdzenie właściciela |
| oczekujące na scenariusze awaryjne | `AKCEPTACJA-AWARYJNA` F-H1, F-H4, F-DMA |
| zależne od 6-S.5b | jawne przeniesienie do 6-S.5b z zapisanym ryzykiem albo osobna autoryzacja implementacji (licznik **nie** jest implementowany w tym etapie) |
| nierozstrzygnięte | decyzja właściciela per pozycja: naprawa (osobna faza) albo akceptacja ryzyka z uzasadnieniem. Żadna pozycja nie jest przenoszona do innej fazy bez tej decyzji |

## 13. Inwentarz zmian

Wszystkie pliki są **nowe i nieśledzone**. Żaden plik śledzony nie został zmieniony.

| Plik | Wiersze | SHA-256 (prefiks) | Rola |
|---|---|---|---|
| `narzedzia/fixtures/diag6s5a_f/diag6s5af_wspolne.h` | 139 | `d6551f83…` | rekord dowodowy, indeksy |
| `narzedzia/fixtures/diag6s5a_f/diag6s5af_vmm.inc` | 58 | `f07bd3d7…` | F-H1 |
| `narzedzia/fixtures/diag6s5a_f/diag6s5af_pmm.inc` | 60 | `9341ff59…` | F-H4 + obserwacja PMM |
| `narzedzia/fixtures/diag6s5a_f/diag6s5af_virtio.inc` | 43 | `42b872ba…` | F-DMA |
| `narzedzia/fixtures/diag6s5a_f/diag6s5af_kernel.inc` | 251 | `282f4603…` | rekord, sterowniki scenariuszy FH4 / FDMA |
| `narzedzia/fixtures/diag6s5a_f/zastosuj_latke_f.py` | 184 | `fef1aa91…` | nakładanie (kotwice jednoznaczne) |
| `narzedzia/brb/awaryjne_6s5a.py` | 753 | `81f66b8a…` | polityka, układ, kontrakt awaryjny |
| `narzedzia/brb/sesja_awaryjna_6s5a.py` | 281 | `98021e18…` | adapter obserwacji |
| `narzedzia/brb/fail_prep_host.py` | 196 | `fe5de7d4…` | testy hosta na kopiach |
| `narzedzia/brb/mutanty_fail_prep.py` | 209 | `2332d74f…` | kampania mutacji |
| `testy/test_6s5a_fail_prep_host.cpp` | 406 | `9b139b58…` | testy hosta F-H1/F-H4/F-DMA |
| `testy/test_awaryjne_6s5a.py` | 716 | `c68e0536…` | fikstury polityki / adaptera / nakładki |
| `docs/brb/faza-6-s-5a-fail-prep.md` | — | — | ten raport |
| `.brb-build/6s5a-fail-prep/**` | — | — | kopie, artefakty, skrypty (`przygotuj_f.sh` `8c8ebf46…`, `buduj_f.sh` `add7aca6…`, `natywne/preflight-i-sesja-f.sh` `91f1d617…`, `kontrakty/przygotuj_tozsamosci.sh` `903bd18f…`), kampanie, obciążenia |

Bez zmian:
- źródła produkcyjne (`jadro/`, `sterowniki/`, `Makefile`, `*.ld`);
- `vmm_inicjalizacja.h`;
- istniejące narzędzia `narzedzia/brb/*` i testy;
- artefakty V6 (`.brb-build/6s5a-kvm3-v6-*`, `.brb-build/6s5a-kvm3/`);
- raporty V6 i V6-R;
- dowody historyczne;
- limity uruchamiacza i strażnika.

## 14. Blokery, odstępstwa i ograniczenia

Materialnego defektu produkcji **nie** stwierdzono.

| ID | Pozycja | Charakter | Potrzebna decyzja |
|---|---|---|---|
| B-1 | Nowe narzędzia są nieśledzone. Kontrakt awaryjny wiąże `narzedzia_commit`, a preflight wymaga HEAD == origin == ten commit | **blokuje sesje natywne**, nie przygotowanie | commit/push nowych plików przez właściciela (albo autoryzacja); potem `awaryjne_6s5a.py kontrakt` ×3 i zatwierdzenie `kontrakty/oczekiwane-SCEN.sha256` |
| B-2 | Urządzenie F-DMA: `virtio-rng-pci` zamiast virtio-blk z planu | odstępstwo | akceptacja (uzasadnienie §2.3) |
| B-3 | Błędy własnych narzędzi wykryte w trakcie, wszystkie poprawione i powtórzone: (a) `kopia` buforowała `git archive` w pamięci → W6 strażnika; (b) bramka 0 przez tymczasowy indeks zwracała pustą listę; (c) bramka 3 szukała znacznika przez `strings`, a linia F-H1 jest budowana na stosie; potem `gdb info functions` pomijał funkcje w pełni wbudowane; (d) wzorce nm dwóch symboli w przestrzeni anonimowej; (e) **nakładka**: `K_START` używał `Diag6s5aF` przed włączeniem `K_DEF`. Naprawa: deklaracja `K_DEKL` i zewnętrzne wiązanie `g_oczekuje`. Testy hosta tego nie wykryły, bo nie kompilują `kernel.cpp`. Dodano kontrolę składni załatanych źródeł z flagami jądra, a wszystkie artefakty i kampania mutacji zostały odbudowane na jednej wersji nakładki | zamknięte | brak (informacja) |
| B-4 | F-H4 fałszuje **wejście** decyzji (predykat aliasu) dla jednej ramki | ograniczenie dowodu | akceptacja zakresu: dowodzi obsługi kodu 6, nie detekcji rzeczywistego aliasu |
| B-5 | F-DMA nie dowodzi zachowania prawdziwego urządzenia ignorującego reset; QEMU reset przyjmuje (stan QEMU informacyjny) | ograniczenie dowodu | akceptacja zakresu |
| B-6 | F-DMA-B (odmowa PMM po potwierdzonym resecie) | nie dodany | decyzja: pokrycie hostem albo osobna sesja |
| B-7 | GPU G3 + G5: obowiązkowe przy GPU jako wspieranym kandydacie; nieprzygotowane w tym etapie (bez rozszerzania liczby sesji) | otwarte | decyzja o terminie i autoryzacja osobnego etapu |
| B-8 | F-RA1, F-RB1, W11 (niezgodna ramka), Multiboot2 | bez sesji | decyzja: ryzyko pokryte hostem (wyjątek) albo sesje |
| B-9 | `zatrzymaj_start_pamieci` jest wbudowana w `start_jadra`. Wiązanie RIP przez adres pętli z obrazu ELF (jedyne wystąpienie `fa f4 eb fc` w funkcji) | rozwiązane | brak |
| B-10 | Wszystkie wnioski natywne (po sesjach) dotyczą wyłącznie artefaktów **diagnostycznych**: 1 vCPU, KVM, bez SMP i IOMMU | ograniczenie | — |

**Prośba o akceptację właściciela** etapu FAIL-PREP w zakresie hostowym:
- polityka, adapter, nakładka, artefakty i procedury;
- decyzje B-1 (commit narzędzi), B-2, B-6, B-7, B-8;
- osobne autoryzacje sesji natywnych F-H1, F-DMA i F-H4 (kolejność wg planu: F-H1, F-DMA, F-H4).

Fazy 6-S.5a i ZT-12 **nie są zamykane**.
