# Etap 5A-S — globalny audyt stosu i poprawki lokalne

2 grudnia 2026. **Audyt pojedynczych ramek: PASS** przy niezmienionych progach 6144/3072 B i kompletnym pokryciu 166/166 oczekiwanych jednostek. **Weryfikacja funkcjonalna i bezpieczeństwa tego zakresu: PASS. Stage 5A oraz korekta 5A-S są gotowe do końcowej akceptacji właściciela w opisanym zakresie.** Decyzja o przyjęciu należy do właściciela. PASS audytu ramek nie oznacza dowodu pełnego bezpieczeństwa stosów OS.

Etap 5A jest warunkowo przyjęty w zakresie dokładnego obrazu BUR i odczytu. Nie uruchomiono 5B ani trwałych polityk. **Etap 4 pozostaje PARTIAL dla rezerwacji legacy. Produkcja pozostaje BLOCKED przez niezależny audyt metadanych GRUB.** Nie deklaruje się Tarczy 1.0 ani gotowości produkcyjnej Bursztyn OS.

## Stan rzeczywisty i odtworzenie baseline

Zastano `feature/tarcza`, HEAD `273d00455b33336452e123e153c3a61c976384a6`, czyste drzewo — właściciel zapisał Stage 5A w nowszym commicie niż `a51363a8…`. [Baseline z hashami](dowody/etap5a-s/baseline.json) zachowuje stan przed tą korektą. Nie przełączano gałęzi, nie tworzono repo/worktree, nie wykonano commit/push/merge/cherry-pick/reset/stash ani odrzucenia zmian. Historyczne materiały 4 i 5A zachowano.

`make test-stos-jadra` odtworzył wszystkie siedem podanych ramek: 188 plików `.su`, 8923 funkcje, 166/166 oczekiwanych jednostek C/C++, 0 braków, 34 ostrzeżenia i 7 błędów. [Pełny log](dowody/etap5a-s/baseline-stos.txt), [wszystkie rekordy](dowody/etap5a-s/baseline-ramki.json). Przed poprawkami przeszły cztery cele inspekcji i GUI: [baseline-host](dowody/etap5a-s/baseline-host.txt).

Sześć źródeł poza Tarczą jest bajtowo identycznych w `a51363a8…` i zastanym `273d004…`: [porównanie SHA-256](dowody/etap5a-s/przed-5a.json). Świeży build zastanego stanu odtworzył ich ramki; Stage 5A nie wprowadził tych sześciu naruszeń. Ramkę Tarczy 13136 B przed 5A odtworzono już w [historycznym pomiarze](dowody/etap5a/baseline-tarcza-odtworzone.su). Nie użyto historycznego wyniku jako zamiennika bieżącej kompilacji.

## Przyczyny, kontekst i wynik kompilatora

| Funkcja / rzeczywista lokalizacja | Przyczyna | Kontekst wykonania | Przed → po, B |
|---|---|---|---|
| `programy/tarcza/okno.h`, `OknoTarczy::odswiez` | Domyślny tymczasowy `Model` 12784 B przy błędzie odczytu, następnie przypisanie do istniejącej instancji. | Ring 3, natywny `tarcza.elf`; BWS działa na oddzielnym stosie Ring 0. | **13136 → 352** |
| `programy/menedzer_zadan/urzadzenia.h`, `ModelUrzadzen::zastosuj` | Jednocześnie żywe `Dysk[8]` (5888 B), `Siec[8]` (5312 B) i obiekt grafiki. | Ring 3, `menedzer_zadan.elf`; deterministyczna część modelu bez BWS/callbacków. | **11824 → 6032** |
| `jadro/gui/zasobnik_panele.h`, `Kontroler::pobierz_liste` | Lokalna kopia pełnej odpowiedzi powiadomień oraz przypisanie warunkowe dużego agregatu. | Ring 3 w `menedzer_okien.elf`, mimo ścieżki `jadro/gui`. | **9312 → włączona do `odswiez` 1136** |
| `sterowniki/virtio/virtio_blk.cpp`, `virtio_blk_stress_test` | Włączenie walidatora scratch przez kompilator: `Storage::Table` 6168 B i bufory sektorów zwiększały wspólną ramkę. | Ring 0, diagnostyka startowa `kernel_main`, stos BOOTSTACK; nie ścieżka IRQ. Zwykły start nie uruchamia stress testu. | **8816 → 2656** |
| `jadro/fs/psf.cpp`, `psf_przenies_twor_wynik` | Dwie kopie inode po 4096 B do rollbacku. | Ring 0, BWS przenoszenia/schowka, istniejąca blokada PSF i wyłączone IRQ. API używane też bezpośrednio w fixture hosta; nie w IRQ. | **8672 → 480** |
| `bsf/runtime.cpp`, `BSF::{anonymous}::examine` | Cztery zapamiętane katalogi tabel po 776 B oraz inne lokalne obiekty i kod `with_large_face` włączany przez optymalizator. | Ring 3: wspólny runtime GUI linkowany do aplikacji; inicjalizacja/odświeżanie katalogu fontów przez odczyty BWS. | **7600 → włączona do `init` 4736** |
| `programy/shell/shell.cpp`, `_start` | Bufor wejścia 2048 B i kod edytora/poleceń włączany w funkcję wejścia. | Ring 3, rzeczywiste `shell.elf`, główna pętla aplikacji. | **6896 → 160** |

„Włączona” nie oznacza ramki 0 B. W finalnym buildzie kompilator nie emituje osobnej funkcji `pobierz_liste` ani `examine`; podano **całą ramkę emitowanego wywołującego**, obejmującą ich kod. Przed poprawką `Kontroler::odswiez` miał już 1136 B, a `BSF::init` 912 B. Powłoka emituje teraz istniejące `pobierz_linie` 2160 B i `wykonaj_polecenie` 4720 B. Nie dodano `noinline`, sztucznego dzielenia funkcji ani flag zmieniających optymalizację, aby ukryć współistnienie ramek.

GCC/G++ 13: normalne flagi jądra `-O2 -mgeneral-regs-only -mno-red-zone -fstack-protector-strong -mstack-protector-guard=global -fstack-usage`; badane aplikacje i BSF mają końcowe `-Os` oraz dotychczasowe flagi Ring 3. Pozostawiono canary, sprawdzenia i izolację. Pełne argv znajdują się w obu logach przebudowy.

## Własność pamięci i zachowanie błędów

- **Tarcza:** `Model::wyzeruj` kończy życie bezalokacyjnego modelu i konstruuje domyślny model w tym samym obszarze przez placement new. Nie alokuje i nie zmienia layoutu. Reset usuwa wybór i dane tak jak wcześniejsze przypisanie. GUI nie zachowuje wskaźników do starych wierszy między tymi operacjami. BWS 117, PID/generacja, domeny, filtry i cztery ograniczenia pozostają bez zmian.
- **Menedżer zadań:** skrócono czas życia tablic. Po pełnej walidacji wejścia model oblicza i zatwierdza dyski, kończy ten zakres, potem robi to samo dla sieci. Te fazy nie mają błędów alokacji, BWS, yield ani callbacków; stary zestaw danego typu pozostaje dostępny podczas jego dopasowywania. Nie dodano pól ani alokacji. Próby pełnej pojemności i permutacji identyfikatorów sprawdzają historię i izolację dwóch instancji.
- **Zasobnik:** bufor należy do `dane.lista` konkretnego kontrolera. Przed odczytem jest zerowany i oznaczany jako nieważny; po pełnym sukcesie walidowany. Błąd, także częściowa odpowiedź, daje pustą nieważną listę. BWS nie pompuje zdarzeń GUI; panel czyta wynik po powrocie. Inna instancja ma odrębny bufor, również przy zagnieżdżonym fixture callback. Nie wprowadzono wspólnego scratch ani alokacji.
- **PSF:** pojedynczy backup 8192 B pochodzi z istniejącego `kmalloc`; RAII zwalnia go na każdej ścieżce. Alokacja jest po preflight/no-op/kolizji, przed pierwszą mutacją. Brak pamięci daje `PSF_MOVE_PREPARE_FAILED` bez zmiany katalogów. Backup żyje przez cały prepare, zapis i rollback pod tą samą `BlokadaPSF`. Alokator nie wywołuje PSF; kolejność blokad to PSF → heap. Istniejący statyczny bufor translacji ścieżki pozostał pod tą blokadą i wyłączonymi IRQ; nie dodano nowego globalnego bufora. Format BSP2, PZB, ochrona ścieżek i ograniczenia crash consistency nie zmieniły się.
- **VirtIO:** wewnętrzny helper `virtio_blk_scratch.h` zarządza wyłącznie tabelą metadanych CPU 6168 B. Wynik rozróżnia brak pamięci, znalezione GPT i dotychczasowy wynik „nie wykryto GPT”. Brak pamięci pomija destrukcyjny etap. RAII zwalnia tabelę również przy wykryciu GPT i przed resetem/porównaniem PMM. Nie jest to bufor DMA i nie przekazuje się go urządzeniu. `BlockDevice` i istniejący driver nadal używają własnego wyrównanego fizycznie bounce/control buffer, synchronicznego zakończenia oraz starych ścieżek timeout/reset. Nie zmieniono wyrównania, pinowania, descriptorów ani zasad completion. Stare bufory sektorów pozostają lokalne.
- **BSF:** cztery katalogi 3104 B mają jednego właściciela — jedno `examine` dużego pliku. Żyją przez odczyty BWS i pętlę faces, po czym `delete[]`. Brak pamięci zwiększa odrzucenia i zachowuje fallback. Nie zmienia parsera ani rozmiarów/limitów walidacji fontu. Nie ma procesu-globalnego scratch; odrębne procesy mają odrębne sterty. Sam runtime katalogu ma dotychczasowe założenie synchronicznego użycia w procesie, nie nowe wsparcie wielowątkowego `rescan`.
- **Powłoka:** 2048 B jest alokowane raz na instancję przed pętlą. Nie ma nowej alokacji na polecenie; wskaźniki parsera odnoszą się do tego samego bufora. Brak pamięci kończy aplikację przez dotychczasową bramkę GUI. `_start` nie wraca; stertę odzyskuje zakończenie procesu. Historia, roboczy tekst edytora, Unicode i limit 2047 B pozostają bez zmian.

Nie ma nowych nieograniczonych tablic, wspólnych mutowalnych buforów scratch ani nowej bazy trwałej polityki. Dodatkowy koszt sterty i częstotliwość opisuje [raport pomiarów](dowody/etap5a-s/pomiary.md).

## Audytor i różnica względem BRB

`narzedzia/analiza_stosu.py` nie zmienił się. Makefile otrzymał tylko dodatkowe cele fixture hostowych; pierwotny prefiks, OBJS i cel audytu pozostają niezmienione. Audyt usuwa stare główne i mbedTLS `.o/.su`, po czym przebudowuje jądro i aplikacje oraz sprawdza pokrycie. Nie wykluczono Ring 3 ani diagnostyki. 188 `.su` obejmuje też obiekty aplikacji poza 166 oczekiwanymi C/C++ z OBJS; cztery obiekty assembler-only i 69 blobów są wykazywane osobno, nie jako C++ o zerowym stosie.

[Finalny przebieg](dowody/etap5a-s/final-stos.txt): **PASS**, 8923 funkcje, 166/166, 0 braków, 0 nieznanych dynamicznych, maksimum 6032 B. **37 ostrzeżeń** ponad 3072 B pozostało jawnych. [Surowe rekordy](dowody/etap5a-s/final-ramki.json) i kopie `.su` obejmują cały wynik, także nowe ramki wynikające z decyzji kompilatora. Duże ramki ostrzegawcze BSF/loadera nie są automatycznie uznane za bezpieczne. Model urządzeń ma tylko 112 B do progu pojedynczej ramki; kolejne zmiany wymagają świeżej kompilacji, nie zwiększenia limitu. [Zmiany ramek](dowody/etap5a-s/zmiany-ramek.json) pokazują nowe ostrzeżenia: `BSF::init` 912→4736 B i osobno emitowane polecenia powłoki 4720 B; model urządzeń 6032 B przeszedł z kategorii błędu do ostrzeżenia. Nie ma nowego przekroczenia 6144 B.

Odczytano przez GitHub API pliki z dokładnie tego commita, na który powołuje się raport BRB 4C-S2: `52536085d1291079930b15ba9747c1b09fe61ca2`. Nie wykonywano checkout, fetch ani merge. [Identyfikatory blobów i źródła](dowody/etap5a-s/brb/odczyt.json), [porównanie](dowody/etap5a-s/brb/porownanie.json). W tej wersji BRB sześć problemów było już poprawionych w kodzie z komentarzami „4C-D”: bufory instancji modelu urządzeń, bezpośredni bufor Zasobnika, heap dla PSF/GPT, odrębne funkcje BSF z `noinline` i heap dla wejścia powłoki. Plik Tarczy jest tam nieobecny (404). To **potwierdzona różnica źródeł**, a nie pomiar identycznego kandydata z maksimum 5536 B.

BRB ma też inny Makefile i audytor: uwzględnia `wejscie64.o` jako assembler-only, sprawdza świeżość `.su` i nie używa tego samego destrukcyjnego celu odtwarzania artefaktów. Nie posiadamy kompletu historycznych `.su` BRB ani odtworzenia tamtego builda, więc identyczność pokrycia/konfiguracji i przyczynę każdej różnicy pozostawiamy UNKNOWN. Nie przeniesiono tamtych zasad ani kodu przez merge. Przyszła integracja musi wybrać spójną własność buforów; nie dokładać obu backupów/tablic ani zakładać, że kod obu gałęzi mieści się razem.

## Stosy rzeczywiste i łańcuchy wywołań

Budżety ustalono z kodu i nagłówków rzeczywistych BUR, nie z katalogów źródeł:

- Ring 0 procesu: 16 stron, **64 KiB**, dolna niezmapowana strona 4 KiB, canary i istniejący watermark `0xCC`. Diagnostyczne 16 KiB jest opt-in i nie zostało włączone do normalnego ISO.
- BOOTSTACK z `boot.S`: 64 KiB. VirtIO stress jest wywoływany z `kernel_main` po inicjalizacji heap w trybie automated; nie z IRQ.
- Ring 3 v1: loader przydziela 256 KiB. Bieżące BUR v2 Tarczy, Menedżera zadań, WM, powłoki, Husarza i workera podają **16 stron = 64 KiB** w polu `domyślne_strony_stosu`. Loader v2 używa tego pola, zakres walidacji to 4–256 stron i strażnicy dolny/górny. Komentarz 256 KiB ścieżki v1 nie jest budżetem tych v2. Nie zmieniono rozmiarów.
- IST #DF/#NMI/#MC: po 32 KiB w TSS; IDT wybiera odpowiednio IST1/2/3. Inicjalizacja wywołuje odmapowanie dolnej strony IST1 dla #DF (co przy sukcesie pozostawia 28 KiB), ale pomija wynik tego wywołania. Runtime mapowania IST1 nie sprawdzono w tym zadaniu; nie wywodzić z opisów przyszłych guardów kompletnej ochrony wszystkich IST. To ograniczenie istniejącej architektury, nie zmiana wykonana w 5A-S.

SYSCALL wykonuje `swapgs/lfence`, zmienia RSP na prywatny stos Ring 0, zapisuje 15 qword (120 B) i 8 B wyrównania przed wejściem C++. IRQ z Ring 3 korzysta z RSP0 TSS; zwykły IRQ w Ring 0 dodaje ramę do aktywnego stosu. Wspólne ISR zapisuje GPR, normalizację/hardware i do 15 B wyrównania. Brama włącza IRQ dopiero po zapisaniu stanu. Timer nie przełącza zwykłego wykonania Ring 0; blokujący BWS38, jawne oczekiwanie HLT sieci oraz idle/zakończenie są osobnymi dotychczasowymi warunkami przełączenia w `idt.cpp`. PSF wyłącza IRQ i przywraca poprzedni stan; nie usuwa to wyjątków CPU ani NMI/MC.

Przykład rzeczywiście powiązanych fragmentów: brama → BWS wrapper 80 B → dispatcher 592 → `bws_przenies` 1136 → PSF move 480 → `rozwiaz_sciezke` 704: suma wymienionych ramek C++ **2992 B**, plus brama i dalsze wywołania. To **nie górna granica całego przenoszenia**: są też lookup, commit/I/O, alokator, logger, obsługa wyjątku i ewentualne IRQ przed blokadą. `bsp_zapisz_zmiany` ma 80 B, `Storage::gpt_read` 176 B, `virtio_blk_submit_request_locked` 256 B; same te wartości nie pokrywają ich wszystkich zależności.

Loader zachował 2096 B, dispatcher 592 B i verifier RSA 1264 B; wymagają dodania wywołań BSP2/crypto i wejścia BWS, nie tylko porównania jednej ramki z limitem. BSF `init` 4736 B może wywołać `Face::open_tables` 3024 B lub `open_index` 5408 B; to stos aplikacji, z dalszymi zależnościami parsera/renderera. Powłoka nadal ma wywołania edytora i poleceń, choć ramka `_start` ma 160 B.

Nie obliczono kompletnej mechanicznej górnej granicy całego grafu z wywołaniami pośrednimi, rekursją parserów, punktami audio i wszystkimi wyjątkami. **Analiza sumaryczna: PARTIAL.** Nie modyfikowano wejścia jądra, schedulera, ochrony stron ani izolacji Ring 3. Pomiary watermark w QEMU są opisane oddzielnie i nie zastępują tej granicy. [Natywny scenariusz](dowody/etap5a-s/qemu-native-final.txt) zakończył się PASS: pięć istniejących stosów Ring 0 miało watermark 3496–6056 B, canary i dolną guard page poprawne. Nie zapisano surowych stosów ani adresów w wyniku. Runtime high-water Ring 3/BOOTSTACK/IST i sprzęt fizyczny pozostają NOT RUN.

## Testy i dowody wykonania

| Obszar | Wynik i granica dowodu |
|---|---|
| Świeży globalny audyt | **PASS**, 188 `.su`, 166/166 C/C++, 8923 funkcje; limit 6144 B, ostrzeżenia 3072 B bez zmian. |
| ImageId/loader/117 | **PASS host**: rzeczywisty handler, private-buffer SHA, podpisy, BUR v1/v2, błędy SHA bez nowych odmów startu, stale PID/generacje i walidacja pamięci. [Pierwszy zestaw hosta](dowody/etap5a-s/host-final.txt). |
| Tarcza/PZB/delegacje | **PASS** celowanych hostowych i [pełnego QEMU czterech ograniczeń](dowody/etap5a-s/qemu-runtime.txt): ograniczanie/przywracanie sieci, odczytu, zapisu i własnych ustawień, aktywne TCP, potomkowie, fałszywe cofnięcie, busy legacy, BWS114/116, epoka fokusu i dziennik. |
| Nowe granice własności | **PASS ASan/UBSan/LSan**: OOM i zwolnienie GPT, zagnieżdżone oddzielne bufory; OOM workspace BSF i powrót katalogu po rescan; rzeczywiste `_start` powłoki kończy się przy OOM; dwa kontrolery powiadomień i błędna częściowa odpowiedź; pełne permutacje 8+8 urządzeń. |
| PSF/BSP2 | **PASS**: 10516 testów storage, 142 asercje move; brak pamięci przed mutacją, rollback faz 1/2/3, realny backend błędów zapisu i autoryzacja BWS/ochrona ścieżek. [Uzupełnienie](dowody/etap5a-s/host-uzupelnienie.txt). Globalny fixture cache zachowuje dotychczasowe `detect_leaks=0`; nowe backupy mają własne sprawdzenie outstanding=0. |
| BSF TTF/OTF/TTC/WOFF/colour/variable/emoji | **PASS** pełnego `test-bsf22-host`, ASan/UBSan i leak detection według logu; także 3000 mutacji tabel zmiennych i 6000 colour w istniejących testach wejść. To odrębne testy parsera, nie dodatkowe zabite mutanty polityki. |
| Historyczne mutanty | **PASS 38/38**, cztery niezmienione zestawy; kompilacje i kontrole przechodzą przed uruchomieniem mutantów. |
| Mutanty Stage 5A | **PASS 12/12**, wymagane poprawne kompilacje i porażki asercji. Błędów infrastruktury, kompilacji i timeoutów nie zaliczono. |
| Native Task Manager/Zasobnik/powłoka/Explorer | **PASS** [144-sekundowego scenariusza](dowody/etap5a-s/qemu-native-final.json): odczyt/GUI powiadomień, rzeczywiste próbki modelu urządzeń, karta wydajności i lista dysków, Unicode `zażółć`, edycja i historia, ponowne użycie heap input; move folderu z dzieckiem, rename i brak źródła. Rzeczywiste katalogi BSF w procesach i renderowane GUI. |
| Natywna tożsamość w zwykłej Tarczy | **PASS** [59-sekundowego przebiegu](dowody/etap5a-s/qemu-identity.json): pełny BUR SHA, dane faktycznie dostarczone do GUI przez 117, poświadczenie dokładnej Tarczy, cleanup po zakończeniu i nowa generacja z tym samym ImageId po restarcie Notatnika. |
| Zwykły Husarz/worker | **PASS** [94-sekundowego scenariusza](dowody/etap5a-s/qemu-husarz.json): normalne oryginalne obrazy i ich ImageId, HTTP przed, odmowa nowego URL bez żądania na serwerze po cofnięciu, nowe pobranie po przywróceniu oraz prawdziwy GUI/dziennik. |
| VirtIO stress | **PASS host 189/0** dotychczasowego szerokiego harnessu. **PASS 4/4** [rzeczywistego QEMU](dowody/etap5a-s/qemu-virtio.txt): brak flagi, brak automated, nieprawidłowy marker i prawidłowy scratch. Ostatni wykonuje write/flush/readback, 1024 transakcje, reset i PMM delta=0. DMA/bounce/completion nie były zmieniane. |
| Stack protector i pipeline | **PASS**: test SSP i 13 testów systemu budowania; `check-tools`, `all`, `iso-dev`. Produkcyjny audyt nadal blokuje GRUB — deweloperskie ISO nie jest wydaniem. |
| Sprzęt fizyczny / pełny graf / runtime R3 i IST | **NOT RUN / PARTIAL** zgodnie z analizą powyżej; nie są zerowym użyciem stosu. |

Pierwsza zbiorcza komenda hosta zwróciła **FAIL** przy linkowaniu fixture `test_move_authorization.cpp`, któremu brakowało `kfree` dla nowego, rzeczywistego backupu PSF. Dodano adapter `std::free`, zachowując wszystkie asercje; brakujące końcowe cele uruchomiono w [host-uzupelnienie.json](dowody/etap5a-s/host-uzupelnienie.json), exit 0. Wcześniejsze cele tego zestawu przeszły. Nie przedstawia się pierwotnego exit 2 jako PASS całej komendy.

Pierwszy nowy native scenariusz miał **FAIL**: test wpisywał nazwę pliku bez wyczyszczenia domyślnego `Nowy plik.txt`, a warunek obecności `proof.txt` nie został spełniony (timeout fixture, nie wykryty mutant). Poprawiono sekwencję wejścia Ctrl+A, zachowując tę asercję; [pierwszy log](dowody/etap5a-s/qemu-native.txt) i `qemu-native-proba1/` zachowano. Poprawiono też współrzędne przejścia na kartę wydajności w fixture. Nie zmieniano produkcyjnego Eksploratora, aby dopasować go do testu.

Logi wcześniejszych nieudanych prób kompilacji lokalnych fixture i błędów ich zależności pozostają w `proba-*`/`*-proba*`. Są materiałem historycznym, nie PASS ani wykrytymi mutantami. Pakiet nagłówków FreeType pobrano i rozpakowano wyłącznie w ignorowanym `.bsf-test/deps`, bez instalacji systemowej; [wersja/hash i opis](dowody/etap5a-s/zaleznosci.json).

Obserwacja natywna używa wyłącznie QMP read-only oraz wejścia myszy/klawiatury; nie podmienia pamięci procesu, modelu ani wyniku BWS. Zrzuty [powłoki](dowody/etap5a-s/qemu-native/03-powloka-unicode.png), [wydajności](dowody/etap5a-s/qemu-native/02-menedzer-zadan.png) i [wyniku przeniesienia/rename](dowody/etap5a-s/qemu-native/04-psf-przeniesiony-katalog.png) sprawdzono wizualnie.

## Zmodyfikowane źródła i zgodność

Kod produkcyjny: `programy/tarcza/okno.h`, bezalokacyjny helper w `programy/menedzer_zadan/model.h`, zakresy w `programy/menedzer_zadan/urzadzenia.h`, `jadro/gui/zasobnik_panele.h`, `sterowniki/virtio/virtio_blk.cpp` z wąskim wewnętrznym `virtio_blk_scratch.h`, `jadro/fs/psf.cpp`, `bsf/runtime.cpp` i `programy/shell/shell.cpp`. Pozostałe zmiany to testy, obserwator layoutu, pomiar i dokumentacja.

Nie zmieniono `proces_t`, layoutu modeli, numeracji/struktur BWS, uprawnień, pułapów PZB, ImageId, loadera lub verifiera podpisów. Publiczny helper źródłowy `Model::wyzeruj` nie dodaje pola ani wirtualnej funkcji. BWS117 nadal używa 96 B/wersji 1 i opisu 72 B. Nie modyfikowano PMM/VMM/HHDM/CR3, tablic stron, schedulera, linkerów, bootloadera/GRUB, wejścia jądra, ASLR/NX/W^X/SMEP/SMAP ani izolacji Ring 3.

Test tożsamości GUI otrzymał parametr `--out` i domyślny katalog ignorowany, aby nowe przebiegi nie nadpisywały historycznych dowodów 5A. Test VirtIO QEMU tworzy **oba** dyski w nowym `TemporaryDirectory`; nie otwiera już istniejącego `wirtualny_dysk.img`. Nie usunięto żadnej asercji, aby uzyskać wynik pozytywny. [Inwentarz z SHA-256](dowody/etap5a-s/inwentarz.json) i [kontrola zakresu](dowody/etap5a-s/weryfikacja.json) dokumentują końcowy stan. Historyczne dokumenty i dowody są bajtowo niezmienione; nie było zmian poza zatwierdzonymi plikami.

## Odtworzenie

Używać tylko deweloperskiego ISO i nowych dysków tymczasowych. Nie uruchamiać jednocześnie buildów ani wrapperów przebudowujących aplikacje. Najpierw `make test-stos-jadra` (lub ten sam cel z `-j4`), dopiero potem `make check-tools`, `make -j4 all`, `make -j4 iso-dev` i finalne QEMU. Poniżej polecenia; dokładne argv długich zestawów i ich statusy zapisano także w JSON dla każdego przebiegu; [uruchom.py](dowody/etap5a-s/uruchom.py) zapisuje argv, exit code, czas i pełny stdout/stderr.


```sh
# Baseline przed poprawkami (historyczny FAIL z siedmioma naruszeniami):
make test-stos-jadra
# Finalny, ten sam cel i te same kryteria, swieza przebudowa:
make -j4 test-stos-jadra
make check-tools
make -j4 all
make -j4 iso-dev

# Pełny zbiór hostowy: dokładne argv w host-final.json; po naprawie fixture
# ten sam zestaw może przejść w całości. Odrębny końcowy zakres:
make FREETYPE_CFLAGS=-I.bsf-test/deps/usr/include/freetype2 FREETYPE_LIBS=-l:libfreetype.so.6 test-filesystem-move-host test-psf-bootstrap-host test-virtio-pci test-explorer-host test-bsf22-host
make FREETYPE_CFLAGS=-I.bsf-test/deps/usr/include/freetype2 FREETYPE_LIBS=-l:libfreetype.so.6 test-stos-wlasnosc-host
make test-stos-shell-host test-telemetria-urzadzen-host test-zasobnik-host
python3 testy/test_pzb_operator_mutacje.py
python3 testy/test_pzb_domeny_mutacje.py
python3 testy/test_tarcza_mutacje.py
python3 testy/test_tarcza_etap4_mutacje.py
python3 testy/test_tozsamosc_mutacje.py
make test-stack-protector-host
python3 narzedzia/test_build_system.py -v
python3 testy/bench_stos_s.py

# Obserwatory hostowe — tylko layout, GCC13, bez kodu gościa:
mkdir -p .tarcza-test/etap5a-s .tarcza-test/etap5a
g++-13 -std=c++17 -fcoroutines -O0 -ffunction-sections -fdata-sections -I. -Ijadro/bws -Ijadro/gui -Ijadro/fs -Ijadro/aktualizacja -Isterowniki/magazyn -Isterowniki/siec testy/stos_qemu_layout.cpp -Wl,--gc-sections -o .tarcza-test/etap5a-s/ui-layout
g++-13 -std=c++17 -fcoroutines -O0 -ffunction-sections -fdata-sections -I. -Ijadro/bws -Ijadro/gui -Ijadro/fs testy/tozsamosc_ui_layout.cpp -Wl,--gc-sections -o .tarcza-test/etap5a/ui-layout
python3 testy/test_stos_s_qemu.py
python3 testy/test_tarcza_etap4.py
python3 testy/test_tozsamosc_gui_qemu.py --out docs/bursztynowa-tarcza/dowody/etap5a-s/qemu-identity
python3 testy/test_tarcza_husarz_qemu.py
make -j4 .bursztyn_ci_test.iso .bursztyn_ci_blk_destructive.iso .bursztyn_ci_destructive_only.iso
python3 testy/test_virtio_blk_qemu.py
python3 narzedzia/analiza_stosu.py --dir . --makefile Makefile --fail-on-missing --max-frame 6144 --warn-frame 3072
python3 docs/bursztynowa-tarcza/dowody/etap5a-s/pomierz.py
python3 docs/bursztynowa-tarcza/dowody/etap5a-s/sprawdz_iso.py
python3 docs/bursztynowa-tarcza/dowody/etap5a-s/sprawdz.py
```

Nagłówki testowego FreeType: w `.bsf-test` wykonano `apt-get download libfreetype-dev=2.14.2+dfsg-1ubuntu0.2`, a następnie z katalogu repo `dpkg-deb -x .bsf-test/libfreetype-dev_2.14.2+dfsg-1ubuntu0.2_amd64.deb .bsf-test/deps`. Przy systemowym pakiecie deweloperskim można korzystać z istniejącego pkg-config. Nie jest to nowa zależność normalnego jądra/ISO, tylko już istniejących referencyjnych testów BSF. Wersję kompilatora obserwatora `bsf-process-layout` potwierdzono przez `.comment`: GCC 13.4.0, tak jak jawne `g++-13`.

[Zestaw hostowy z dokładnym argv](dowody/etap5a-s/host-final.json), [uzupełnienie](dowody/etap5a-s/host-uzupelnienie.json), [log odczytowego audytu po regresjach](dowody/etap5a-s/audyt-po-regresjach.txt), [normalne obrazy przed/po wrapperze](dowody/etap5a-s/zwykle-obrazy.json). Ostatni odczyt audytora po wrapperach nadal wykazuje 188/8923, 166/166 i maksimum 6032 B. Oryginalny `make test-stos-jadra` wykonano przed finalnymi zwykłymi buildami/QEMU; nie zmieniano kryteriów, aby dopasować wynik.

Dodatkowa kontrola ISO najpierw dała **FAIL** przy błędnym założeniu identyczności całego ELF z roboczym plikiem z symbolami: [pierwsza kontrola](dowody/etap5a-s/obrazy-iso-pierwsza-kontrola.json). Istniejący pipeline Gemini używa `package_release_kernel.py --strip-all` dla deweloperskiego ISO. Użyto więc **istniejącego** helpera `loads` do sprawdzenia entry point, wszystkich atrybutów PT_LOAD i hashy ich pełnych bajtów. [Końcowa kontrola czterech ISO](dowody/etap5a-s/obrazy-iso.json): **PASS**; różne pełne hashe jawnie zapisano. Nie zmieniono pakowania ani audytu metadanych. To sprawdzenie pakowania ELF jądra, nie reguła ImageId BUR — ImageId nadal obejmuje wszystkie oryginalne bajty BUR.

## Ocena do akceptacji właściciela

**Stage 5A i korekta 5A-S: gotowe do końcowej akceptacji w zademonstrowanym zakresie.** Siedem naruszeń usunięto, niezmieniony globalny audyt z kompletnym pokryciem przechodzi, a istniejąca inspekcja i egzekwowanie runtime działają w regresjach hosta i rzeczywistym GUI/QEMU. Nie twierdzimy, że udowodniono kompletną bezpieczną granicę stosu wszystkich ścieżek.

Nadal pozostają: 37 ostrzeżeń ramek, częściowy graf wywołań i IRQ/wyjątków, brak runtime high-water Ring 3/BOOTSTACK/IST i sprzętu fizycznego, brak dowodu latencji IRQ oraz skrajnej fragmentacji kernelowego heap, niezależna integracja BRB i rozbieżność budżetów `0xE00000`/`0xF00000`. Zapas obu gałęzi badanych osobno nie dowodzi pojemności wspólnego obrazu. Ewentualna zmiana polityki budżetów stosów wymaga osobnej decyzji właściciela.

Etap 4 pozostaje PARTIAL dla rezerwacji legacy. Produkcyjny GRUB/metadata blocker pozostaje BLOCKED. Etapu 5B ani trwałych polityk nie rozpoczęto; nie wykonano commitów ani publikacji.
