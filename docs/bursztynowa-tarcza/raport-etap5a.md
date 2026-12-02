# Bursztynowa Tarcza — etap 5A: wspólna tożsamość obrazu BUR i inspekcja

2 grudnia 2026. **Identyfikacja i inspekcja 5A: PASS w zademonstrowanym zakresie. Zbiorcza regresja: PARTIAL — globalny audyt stosu FAIL (opis poniżej).** Zakres to dokładna tożsamość wykonywalnych bajtów i inspekcja tylko do odczytu. **Nie wdrożono trwałych polityk, ProductId, PublisherId, nowych profili admission ani PKI wydawców. Etap 4 pozostaje PARTIAL z powodu rezerwacji legacy. Tarcza 1.0: PARTIAL; produkcja: BLOCKED.** Raport nie stwierdza braku podatności OS.

## Zgoda i rzeczywisty baseline

Właściciel zatwierdził kierunek architektury i **wyłącznie etap 5A**. [Decyzje D01–D13 i ich granice](decyzje-etap5a.md) zapisano oddzielnie od [historycznego pakietu](decyzja-etap5/README.md). Etapy 5B–5F wymagają osobnej akceptacji. Nazwa BSTA pozostaje terminem roboczym; nie przemianowano modułów i nie dodano konkurencyjnego systemu tożsamości.

Zastano gałąź `feature/tarcza`, czyste drzewo i HEAD **`a51363a8c20a90453f0546ef7ec4917c0e789d87`**, nowszy niż `b7f8a60…` zapisany w decyzji architektonicznej. [Baseline](dowody/etap5a/baseline.json) zawiera rzeczywisty stan i SHA-256 śledzonych plików. Nie tworzono repozytorium, gałęzi ani worktree, nie przełączano gałęzi, nie używano reset/stash/clean/merge/cherry-pick, nie wykonano commit ani push.

Przed implementacją przeszły `make check-tools`, `make -j4 all`, `make -j4 iso-dev` oraz core regresje Tarczy, PZB, operatora, delegacji, podpisów i walidacji BUR. [Polecenia i statusy](dowody/etap5a/baseline-results.json). Ostatni dodatkowy cel `test-dzwieku-repair` ujawnił **zastany błąd linkowania fixture**: brak powiązania z aktualnymi funkcjami domen, generacji i SHA. W dalszej części tego celu znaleziono też brak aktualnych zależności delegacji i loggera w fixture GUI/HDA. To FAIL tego przebiegu, nie dowód wady izolacji jądra. Naprawiono granice fixture, zachowując istniejące asercje i używając rzeczywistego adaptera PZB/delegacji oraz vendored SHA. Logi nieudanych prób zachowano.

Pipeline Gemini zachowano: GCC/G++ 13, osobne `iso-dev`, `BursztynOS-dev.iso`, niezmieniony ścisły audyt produkcyjny. Audyt deweloperski nadal wykazuje sześć znalezisk GRUB; sukces `iso-dev` nie jest akceptacją wydania.

## Tożsamość i pochodzenie — co rzeczywiście oznaczają

`ImageId` jest krotką **(algorytm SHA-256, dokładna liczba oryginalnych bajtów BUR, pełny 32-bajtowy digest)**. Pola znajdują się w `TozsamoscObrazu::Obraz`; pozostałe pola tego opisu nie są częścią równości ImageId. SHA obejmuje nagłówek, wszystkie segmenty, padding, rekordy relokacji i pozostałe oryginalne bajty pliku. Nie identyfikuje pamięci procesu po relokacji, canary, argumentów, pobranych dokumentów ani zachowania aplikacji.

Loader korzysta z **tego samego prywatnego bufora** `bufor_pliku` do weryfikacji podpisu, haszowania i przygotowania obrazu. Relokacje i canary zapisuje do ramek procesu, bez zmieniania tego bufora. Nie ma ponownego odczytu ścieżki w celu identyfikacji. Przebudowa pliku źródłowego podczas mapowania lub jego podmiana/usunięcie po starcie nie zmienia zapisanej tożsamości.

`WeryfikacjaObrazu` rozwija obecny `podpis_paczki`: udany hash może być ponownie użyty w ramach **jednego niezmiennego bufora jednej próby loadera**. Nie istnieje cache po ścieżce/mtime, między procesami lub między uruchomieniami. Stare API podpisów pozostało wrapperem tego samego weryfikatora; nie powstała druga implementacja RSA. Zachowano weryfikację wszystkich dotychczasowych wyników `mbedtls_rsa_import_raw`, complete, check_pubkey i verify. `rsa_init`, set_padding i free mają dotychczasowy kontrakt void. Wynik SHA jest sprawdzany; skrót trafia do cache dopiero po sukcesie. Nieudana próba nie tworzy poprawnej tożsamości z zerowym digestem.

Dodatkowe haszowanie nie jest nowym wymogiem admission. Tam, gdzie dotychczas wymagany był podpis/tożsamość systemowa, błąd nadal powoduje dotychczasową odmowę. Gdy dodatkowy SHA na dawniej dopuszczanej ścieżce nie jest dostępny, proces może wystartować jak wcześniej, ale opis ma `BLAD_SKROTU`, algorytm 0 i pusty digest. GUI wyraźnie pokazuje niedostępność. Test wymusza ten przypadek bez zmiany praw lub PZB. Nie wymuszano obowiązkowej identyfikacji kosztem nowych odmów startu.

| Pole | Gwarancja i ograniczenie |
|---|---|
| `stan`, `algorytm`, `rozmiar`, `sha256` | Wynik obliczenia nad pełnym prywatnym BUR; tylko stan USTALONA i algorytm SHA256 dają ważną krotkę. |
| `format_bur` | Wersja rzeczywiście wczytanego i zaakceptowanego BUR v1/v2. |
| `pochodzenie` | Klasyfikacja zakresu ścieżki według istniejącego loadera. **Nie jest dowodem medium instalacji, produktu ani wydawcy.** |
| `podpis` | Nie sprawdzano; poprawny release; brak podpisu; błąd odczytu; zły rozmiar; niezgodność; błąd crypto — zgodnie z rzeczywiście wykonaną próbą. |
| `systemowa` | Nie potwierdzono; zgodność z dokładnym wbudowanym skrótem; albo zaakceptowany przez bieżący loader podpis release. Nie uogólniać tej ostatniej ścieżki na poświadczenie konkretnego produktu. |
| `rola` | Brak odrębnego poświadczenia; zweryfikowany komponent wbudowany uruchamiany przez istniejącą bramkę; lub dokładny obraz Tarczy. Nie nadaje prawa. |
| `produkt` | Zawsze BRAK_UWIERZYTELNIONEGO_PRODUKTU w 5A. Nie istnieje poświadczenie PublisherId; GUI mówi o jego braku. |

Nazwa, autor, wersja tekstowa, ikona i ścieżka pozostają opisem. Podpis release potwierdza pochodzenie bajtów od bieżącego klucza release, nie podpisany ProductId ani PublisherId. Nie wyprowadzono takich identyfikatorów z nazwy/katalogu. Rola w inspekcji nie uwierzytelnia człowieka i nie zastępuje bitu 12, PZB, domeny i bramki operatora.

## Cykl życia i integracja

Sidecar `TozsamoscObrazu::Tabela` jest własnością jądra, ma **16 slotów po 80 B**, jest związany z PID i 64-bitową generacją. Nie zmieniono `proces_t`, jego ABI ani schedulera. Odczyt przy innej generacji odrzuca wpis i zeruje lokalny wynik. Opis zostaje opublikowany tuż przed istniejącym store RELEASE `PROCES_GOTOWY`.

Usuwanie wpisu następuje przy rezerwacji nowego slotu, zwolnieniu nieudanej rezerwacji oraz istniejącym `bws_nowoczesne_posprzataj_proces` dla zakończenia/faultu i odroczonego cleanup. Nie ma nowego mechanizmu kończenia procesów. Podczas ładowania, dla PUSTY/KONCZACY/ZABLOKOWANY, inspekcja nie publikuje opisu. PID 0 nie jest obrazem BUR i nie jest celem 117.

Przejrzano wspólny loader i jego wrappery, BWS 10 i 101, start Menedżera okien z `kernel.cpp`, zwykłe starty pulpitu, ścieżkę workerów Husarza i starty systemowe. Przechodzą przez wspólną ścieżkę prywatnego obrazu. Zachowano dotychczasową single-instance i aktywację istniejącego procesu: nie reidentyfikuje to działających bajtów przez plik na dysku. Powiązanie przyszłego żądania nowej wersji z istniejącą instancją jest zadaniem późniejszych etapów, nie nową odmową w 5A.

Punkty audytu: `jadro/rdzen/kernel.cpp` uruchamia Menedżera okien przez `bws_uruchom_program_z_pliku`; `jadro/bws/syscalls.cpp::bws_uruchom_impl` obsługuje launch 10, manifest, delegację systemową oraz przekazanie argumentu istniejącej instancji; trzy wrappery `jadro/fs/loader.cpp` prowadzą do `uruchom_program_z_pliku_impl`. Natywne uruchomienia pulpitu oraz worker Husarza korzystają z tych samych bramek. `bws_nowoczesne.cpp` dla BWS 101 uruchamia okno informacyjne przez wrapper wbudowany; cleanup tego pliku usuwa sidecar. `jadro/diag/diagnostyka_systemu_boot.cpp` używa wrappera z pliku. Nie zmieniono funkcji wyboru poziomu/praw, manifestów ani aktywacji istniejącej instancji.

Szczególne traktowanie Tarczy nadal porównuje dokładny skrót z tabelą jądra i wiąże starą bramkę z generacją. Generic release nie daje bitu 12. Sidecar inspekcji **nie jest źródłem dodatkowej autoryzacji**. Nie zmieniono masek bazowych, poziomów PZB, czterech ograniczeń, mandatory protection, reguł obiektów ani BWS 115.

Rezerwacje legacy, 32-bitowe generacje IPC/SHM i ograniczenia 114/116 pozostały bez zmian. SHA obrazu nie jest tokenem delegacji, uchwytem transportu lub tożsamością domeny. Etap 4 pozostaje PARTIAL. Nie dodano completion dla legacy, arbitralnej delegacji między domenami, magazynu, profilu managed ani trwałego rejestru.

## BWS 117 v1 i zgodność

Przed przydziałem sprawdzono bieżący enum `bws_api.h`: 112–116 zajęte, 99 trwale błędny, pierwszy wolny 117. Nowy **BWS_TOZSAMOSC_OBRAZU = 117** przesuwa wyłącznie wskaźnik pierwszego wolnego na 118. Nie zmieniono ABI 103, 112 v1/v2, 113 v1/v2/v3, 114, 115 ani 116.

Wywołanie: `bws_wywolaj(117, bufor, 96, 1, 0)`. Struktura wejścia/wyjścia `Inspekcja`:

| Offset | Rozmiar | Dane |
|---:|---:|---|
| 0 | 4 | wersja = 1 |
| 4 | 4 | rozmiar = 96 |
| 8 | 4 | PID |
| 12 | 4 | rezerwa = 0 |
| 16 | 8 | oczekiwana generacja |
| 24 | 72 | opis obrazu; na wejściu wszystkie bajty muszą być zerem |

Wewnątrz opisu: status u32, algorytm u32, rozmiar u64, digest[32], następnie sześć u32 (format, pochodzenie, podpis, systemowa, rola, produkt). `static_assert` sprawdzają rozmiary i offsety. Nie ma wskaźników, kluczy, tokenów ani prywatnych buforów.

Autoryzacja poprzedza user-copy: istniejący bit 11 i PZB <=3, tak jak inspekcja 112/113. Nie przyznano tego prawa nowym aplikacjom. Walidowane są zewnętrzna wersja i dokładny rozmiar, arg4, pełny zakres wejścia i wyjścia, istniejące sprawdzenie mapowań R/W, kopia żądania, wewnętrzna wersja/rozmiar, zera rezerw/payloadu, PID/generacja, stan procesu i generacja sidecara. Odczyt nie oddaje CPU między sprawdzeniem celu i kopiowaniem odpowiedzi; obowiązuje istniejące założenie jednego CPU. SMP wymaga przyszłej wspólnej synchronizacji, której tu nie implementowano.

Wyniki: 1 OK (odczyt opisu, **nie gwarancja udanego SHA** — sprawdzić `obraz.stan`), 2 BRAK_UPRAWNIEN, 3 ZLY_BUFOR, 4 ZLA_WERSJA (także niezgodny wewnętrzny rozmiar), 5 BRAK_CELU, 6 NIEAKTUALNE, 7 ZLY_ARGUMENT. Na błędach preflight nie ma zapisu odpowiedzi; ewentualny błąd istniejącej końcowej kopii daje 3, bez publikacji nowych praw i bez gwarantowania transakcji pamięci po zewnętrznym uszkodzeniu mapowań. Nie rozszerzano implementacji walidacji pamięci.

## Natywne GUI

Karta **Szczegóły procesu** zachowuje dotychczasowe właściwości i dodaje stan dokładnego obrazu, pełne SHA-256, rozmiar BUR, format, pochodzenie, wynik podpisu, istniejącą weryfikację systemową, poświadczenie roli i jawny brak produktu/wydawcy. Dane 117 są przypisane do wybranej pary PID/generacja; zmiana lub zniknięcie celu usuwa wcześniejszy widok. Nie odczytuje się pliku, aby uzupełnić brakujące ID.

Kolumnę wartości poszerzono, aby cały 64-znakowy digest był czytelny w zwykłym oknie. Długie tabele zachowują pionowe i poziome przewijanie; nie zastępowano BursztynUI. Zachowano cztery kontrolki runtime, potwierdzanie, filtry zdarzeń i inspekcję domen. Nie dodano przycisków trwałej polityki, eksportu, uprawnień zapisu lub sieci.

[Zwykły natywny scenariusz](dowody/etap5a/gui-end.txt) porównuje wynik przekazany **do obiektu GUI** przez BWS 117 z sidecarem i pełnym hashem rzeczywistego BUR na hoście. Odczyt QMP jest wyłącznie obserwacyjny. Pierwszy zrzut ujawnił zbyt wąską kolumnę; zachowano go w `gui-pierwszy`, poszerzono kolumnę i wykonano ponowną weryfikację. Nie jest to mockup. [Końcowy widok z pełnym SHA i brakiem produktu/wydawcy](dowody/etap5a/gui/02-tozsamosc-podpis-produkt.png) sprawdzono wizualnie; [wynik kolejnego przebiegu](dowody/etap5a/gui-end.json) jest oddzielnym dowodem po poprawieniu przewijania testu.

## Weryfikacja

| Obszar | Status / zakres dowodu |
|---|---|
| Dokładne SHA, udany cache, błędy crypto, brak roli z generic release | PASS host: prawdziwy verifier RSA/SHA, testowy klucz wyłącznie w fixture; hash zmiany nagłówka, paddingu, relokacji i ostatniego bajtu. |
| Prywatny bufor loadera BUR v1/v2 | PASS host: rzeczywisty loader i PSF; podmiana źródła podczas mapowania, kopie w innych katalogach, zmiana paddingu, podmiana/usunięcie po starcie, reużycie PID, stan BLAD_SKROTU bez zmiany admission. CPU/PMM/VMM są makietami hosta. |
| Cleanup i brak przecieku starej generacji | PASS host i QEMU: odroczone zakończenie zwykłego Notatnika usuwa slot, ponowny start ma nową generację i ten sam digest. |
| ABI 117, nieprawidłowe wskaźniki i autoryzacja | PASS host rzeczywistego handlera oraz QEMU z kontrolowaną Tarczą i zwykłą aplikacją: brak prawa, RO/code, niekanoniczne/kernel/unmapped, granica strony, zła wersja/rozmiar, brak/stara generacja. |
| Cztery ograniczenia i restore przez GUI | PASS pełnego scenariusza QEMU: sieć, odczyt, zapis, własne ustawienia; brak optymistycznego sukcesu przy rezerwacji; stary TCP/zlecenie nie odzyskują ważności. |
| Epoka fokusu i dziennik v2 | PASS istniejącego pełnego scenariusza i regresji hostowych. |
| Zwykły Husarz i worker | PASS: pełne ImageId obu oryginalnych BUR; lokalny HTTP przed, odmowa nowego URL bez żądania na serwerze po ograniczeniu, nowy URL po przywróceniu. |
| Globalny audyt stosu | FAIL: 7 ramek ponad 6144 B, także w niezmienionych źródłach. Tarcza `odswiez` 13136 B przed i po; loader 1968→2096 B, dispatcher 496→592 B. Nie osłabiono progu; pełne szczegóły w pomiarach. |
| Historyczne mutacje | PASS 38 przypadków z przechodzącymi kontrolami; logi czterech zestawów i ich statusy w dowodach. |
| Mutacje etapu 5A | PASS 12 finalnych mutacji, wymagane kompilacja i porażka asercji. Błędy kompilacji, timeouty i infrastruktura nie są sukcesem. |
| ASan/UBSan i leak detection | PASS wykonanych końcowych celów według logów. Fixture PSF/system protection zachowują istniejące `detect_leaks=0`; nowy handler, crypto, loader, GUI/delegacje mają leak detection według poleceń. Brak twierdzenia o pełnym badaniu wycieków OS. |
| Fizyczny sprzęt, natywny BUR v1, SMP, osobny fuzz 5A | NOT RUN. Format v1 pokrywa rzeczywisty loader hostowy. Nie wdrożono SMP. |
| Trwałe polityki, publisher PKI, managed/recovery, BRB merge | NOT RUN / poza autoryzacją. |

Finalne polecenia i statusy hostowe są w [host-final.json](dowody/etap5a/host-final.json) i [uzupełnieniu](dowody/etap5a/host-post-stack.json). Pierwsza zbiorcza komenda przeszła wcześniejsze cele, lecz zwróciła 2 przez globalny audyt stosu; nie jest jako całość PASS. Testy pominięte po tym wyniku uruchomiono osobno. [Końcowe QEMU](dowody/etap5a/qemu-final.json); [38 mutacji](dowody/etap5a/mutacje-historyczne.json), [12 nowych mutacji](dowody/etap5a/mutacje-nowe-final.txt), [pełne QEMU](dowody/etap5a/qemu-runtime.txt), [dowody QEMU](dowody/etap5a/qemu-runtime/), [Husarz](dowody/etap5a/husarz-final.txt). Zwykłe obrazy zostały regenerowane w `finally` wrappera i [porównane przed/po](dowody/etap5a/zwykle-obrazy.json); normalny zestaw nie zawiera fixture wejścia testowej Tarczy ani zastępczych aplikacji próbnych.

Pierwsza mutacja skracająca tylko jedną redundantną kontrolę bufora przetrwała przy zachowaniu pozostałych pełnych walidacji; nie zaliczono jej jako wykrytej. Rozszerzono model o zakres odczytywalny z końcówką RO i sprawdzono mutację obu preflightów wyjścia. Nie usunięto żadnej istniejącej asercji. Błędy kompilacji uzupełnianych fixture i pierwszego nowego testu, oraz przerwany przebieg Husarza, pozostają w logach. Kontrola stosu wywołała pełną regenerację artefaktów; zbyt wcześnie uruchomiony Husarz został przerwany, a jego scenariusz powtórzono po zakończeniu budowania. Nie zalicza się tego przerwanego przebiegu jako PASS.

## Pomiary i budżet integracji

Pełne dane: [pomiary etapu 5A](dowody/etap5a/pomiary.md), [środowisko](dowody/etap5a/srodowisko.json), [sekcje i PT_LOAD](dowody/etap5a/pamiec.json). Czas hosta nie jest wydajnością fizycznego Bursztyn OS. Pomiary TCG zawierają zegar BWS i wpływ planowania.

Stały sidecar kosztuje **1280 B BSS** (16×80), opis **72 B**, odpowiedź **96 B**. Nie ma pełnej kopii obrazu poza istniejącym prywatnym buforem loadera ani dodatkowego registry/policy buffer dla 256 rekordów. Odczyt nie haszuje ponownie i nie wykonuje FS/crypto. SHA używa istniejącego prymitywu o stałym workspace, bez nowej alokacji proporcjonalnej do pliku. Koszt parsera, podpisu RSA i dotychczasowego loadera nie jest w całości nowym kosztem SHA etapu 5A.

Zachowano rozbieżność BRB: raport 4C-S2 z przypiętego commita podaje próg `0xE00000` i 424 KiB, a jego linker ASSERT ma `0xF00000`. Bieżące wartości Tarczy i oba arytmetyczne marginesy są podane w pomiarach. **Nie zweryfikowano właściwego budżetu przyszłej integracji, nie scalono gałęzi BRB i nie podniesiono limitów.** Samodzielne dwa buildy nie dowodzą, że wspólny obraz się zmieści.

## Inwentarz, ochrona i odtworzenie

[Kompletny inwentarz](dowody/etap5a/inwentarz.json) wymienia śledzone i nowe źródła z SHA-256 oraz materiały tego etapu. [Kontrola zakresu](dowody/etap5a/weryfikacja.json) porównuje stan z baseline. Zmienione obszary produkcyjne: wspólne typy i sidecar przy `jadro/fs`, kontekst istniejącego verifiera, punkty loadera, read-only handler/enum BWS, cleanup sidecara i karta szczegółów Tarczy. Makefile otrzymał dopisane cele hostowe; istniejący pipeline zachowano. Testy numeracji rozszerzono o 117 i następny wolny 118, zachowując starsze asercje.

Nie zmieniono PMM, VMM, HHDM, CR3, konstrukcji tablic stron, schedulera, linkerów, bootloadera, ASLR, NX, W^X, SMEP/SMAP i izolacji Ring 3. Historyczny raport etapu 4, projekt decyzji i archiwum decyzji pozostają bajtowo niezmienione. Potencjalne konflikty BRB dotyczą nadal loadera, Makefile i punktów cleanup/startu; przyszły integrator musi zachować obie gwarancje, a nie tylko rozwiązać konflikt tekstowy.

```sh
make check-tools
make -j4 all
make -j4 iso-dev
make test-tozsamosc-obrazu-host test-package-signature-host test-dzwieku-repair
make test-tarcza-host test-tarcza-ui-host test-tarcza-dziennik-v2-host
make test-pzb-domeny-host test-pzb-fs-host test-pzb-socket-host test-pzb-operator-host test-pzb-zarzadzanie-host test-pzb-delegacja-host test-tarcza-zarzadzanie-ui-host
python3 testy/test_pzb_operator_mutacje.py
python3 testy/test_pzb_domeny_mutacje.py
python3 testy/test_tarcza_mutacje.py
python3 testy/test_tarcza_etap4_mutacje.py
python3 testy/test_tozsamosc_mutacje.py
python3 narzedzia/test_build_system.py -v
make bench-tozsamosc-host
python3 testy/test_tarcza_etap4.py
python3 testy/test_tozsamosc_gui_qemu.py
python3 testy/test_tarcza_husarz_qemu.py
python3 testy/test_tarcza_gui_qemu.py BursztynOS-dev.iso .tarcza-test/etap5a/gui-regresja --etap4
git diff --check
python3 docs/bursztynowa-tarcza/dowody/etap5a/sprawdz_zakres.py
```

Układ obserwatora GUI dla testu tożsamości buduje `g++-13 -std=c++17 -fcoroutines -O0 -ffunction-sections -fdata-sections -I. -Ijadro/bws -Ijadro/gui -Ijadro/fs testy/tozsamosc_ui_layout.cpp -Wl,--gc-sections -o .tarcza-test/etap5a/ui-layout`. Zawiera wyłącznie offsety hostowego layoutu do odczytu, nie zmienia gościa. Pozostałe polecenia sprawdzenia stosu i ABI są wyszczególnione w `host-final.json` i dowodach.

Nie uruchamiać konkurencyjnych buildów/ISO przy wrapperach QEMU. `test-stos-jadra` usuwa i regeneruje ignorowane obiekty i pliki `.su`, dlatego należy go wykonać przed finalnym `all/iso-dev` i QEMU. Wszystkie próby używają wyłącznie deweloperskiego ISO, RAM gościa i ewentualnych jednorazowych fixture; nie podłączać obrazu danych użytkownika. Nie uruchomiono etapów 5B–5F.
