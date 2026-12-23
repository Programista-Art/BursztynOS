# Integracja BRB z Ustawieniami i Bursztynową Tarczą

**Wynik: READY FOR MERGE COMMIT.** Blokady B-1 i B-2 są usunięte, a system się buduje. Scalenie czeka w indeksie, bez commita. Testy hosta: 166 ze 170 celów PASS, cztery pozostałe z ograniczonym lub negatywnym wynikiem (sekcja 0.5). Akceptacji natywnej nie przeprowadzono.

Sekcja 0 opisuje stan po poprawkach. Sekcje 1–10 to historyczny raport z wyniku BLOCKED, pozostawiony bez zmian.

## 0. Poprawki po raporcie BLOCKED (2026-12-23)

Dowody i logi: `.brb-build/integracja-fix/` (katalog ignorowany przez git).

### 0.1 Zmiany

- **B-1.** Usunięto nieużywaną funkcję `bsp_wczytaj_plik_do_pamieci`, bufor `bufor_wymiany_plikow` (512 KiB), stałą `MAX_LOADER_BUF` i deklarację w `psf.h`. Nie znaleziono odwołań w źródłach, asemblerze, skryptach linkera, narzędziach, instalatorze ani skompilowanych obiektach.
- **B-2.** Prawie całą ramkę `_start()` zajmował obiekt okna Ustawień (7976 B w kompilacji hosta). Okno żyje teraz na stercie, tak jak w Tarczy i Menedżerze zadań. Brak pamięci kończy proces z komunikatem. Destruktor najpierw zamyka otwarty dialog, a potem zwalnia drzewo kontrolek. Funkcje i strony Ustawień są bez zmian.
- **Test `test-ustawienia-start-host`.** Kompiluje prawdziwy `ustawienia.cpp`: 127 kontroli pod ASan/UBSan, bez wycieków, w tym zniszczenie okna z otwartym dialogiem i odmowa alokacji.

Poprawka retencji loadera i domen PZB pozostała, jej test przechodzi.

### 0.2 Pomiary

| Wielkość | Przed | Po | Limit |
|---|---|---|---|
| `__kernel_end` | `0xE30000` | `0xDB0000` | `0xE00000` |
| Margines obrazu | −196 608 B | **+327 680 B** | ≥ 0 |
| Tablice stron, najgorsza z 10 496 baz | 9 | **8** (żadna baza odrzucona) | 8 |
| Ramka `_start()` Ustawień | 8672 B | **704 B** | 6144 B |
| Najgłębsza ścieżka wywołań bezpośrednich od `_start()` | 9848 B | **1880 B** | bez limitu |
| Największa ramka całego audytu | 8672 B | **5536 B** | 6144 B |

Ścieżki przez wywołania wirtualne i wskaźniki są poza pomiarem. Audyt pośrednich ścieżek pozostaje PARTIAL. Limitów nie zmieniono.

### 0.3 Budowa i artefakty

GCC/G++ 13, `-j1`, limity 768M/1G/bez wymiany. Budowa powtórzona z końcowego kodu i testów dała identyczne bajt w bajt jądro bez symboli, BRB EFI i ISO BRB.

| Artefakt | SHA-256 |
|---|---|
| Jądro w ISO, bez symboli (9 846 656 B) | `2d768da9f1be3008e581cfe50551cacd27e3df492e203024923e5693f070e5fd` |
| Jądro ELF z symbolami, pierwsza budowa | `dfbb9bb598b72e267b51cee44e0e9b6e7020601c9636ab82a4743462a7a860bf` |
| BRB EFI (171 008 B) | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` |
| ISO BRB Live DEV (42 825 728 B) | `62c67646d3e109800ae2ba66fbb63f67d2c7363aed91b2c14f92320c1eb81efe` |
| ISO GRUB deweloperskie (52 539 392 B) | `4ca7b062ce01358cd02dd9c71ef53a98f874f3665fab6ba25f802c0df61279e2` |

ELF z symbolami różni się między katalogami budowy (`03b44f49…` w drugiej). W zbadanej kopii różnił się jeden obiekt, a segmenty ładowane do pamięci były równe. Oba ISO zawierają to samo jądro.

| Kontrola | Wynik |
|---|---|
| Granica obrazu, pula tablic stron, audyt stosu | PASS |
| W^X | PASS, 124 sprawdzenia |
| R1B | PASS, 201 |
| Słabe haki | PASS, 47 referencji, 0 błędów |
| Układ DWARF, brak instrumentacji testowej, makra budowy | PASS |
| Walidator ISO BRB, jądro z ISO równe artefaktowi | PASS |
| Ustawienia, tapety i ładunek instalatora w obu ISO | identyczne z budową |
| Multiboot2 (`grub-file`) | PASS |

**To są obrazy deweloperskie, bez certyfikacji wydania.** Ścisły audyt metadanych odrzuca oba: 2 znaleziska w ISO BRB i 6 w ISO GRUB, wszystkie to ścieżki źródłowe w binariach GRUB. Zaakceptowane ISO `fpa-prod-1` ma te same dwa znaleziska. Audytu nie osłabiono.

### 0.4 Cztery historyczne błędy: naprawione

Przyczyny leżały w infrastrukturze testów. Kodu produkcyjnego, przypiętych skrótów ani plików wektorów nie zmieniono.

| Cel | Przyczyna | Poprawka |
|---|---|---|
| `test-input-coexistence-host` | scenariusz własności DMA zwalniał dwa bufory poza licznikiem, a dalsze scenariusze wymagają bilansu | zwolnienia są liczone; warunek `allocated==released` bez zmian |
| `test-dzwieku-repair` | wycinany kod zapisu pliku używa polityki wygaszania, a test nie dołączał jej nagłówka | dołączony prawdziwy `bezczynnosc.h` |
| `test-tozsamosc-produktu-host`, `test-tozsamosc-5b3-host` | wektor `husarz-current-build.bin` opisuje obrazy z 2 grudnia; po zmianach nagłówków UI przeglądarka ma inny skrót | wektor nadal jest sprawdzany (skrót, wydanie, podpis); dokument bieżącego buildu musi być równy bajt w bajt historycznemu ze zmienionymi tylko rozmiarami i skrótami obrazów |

`husarz_worker.bin` nadal ma dokładnie skrót z wektora, co potwierdza tę diagnozę. 

**Zachowane wymagania.** Kod produkcyjny tożsamości i konfiguracja zaufania są identyczne z gałęzią Tarczy. Nadal sprawdzane są podpisy, skróty, rozmiary, role, klucze i odrzucanie niezgodnych obrazów (5221 kontroli kontraktu, 8923 kontrole integracji). Zmieniony fragment testu sprawdzono mutacjami na kopiach:

| Mutacja | Wynik testu |
|---|---|
| bez zmian | przyjęty |
| zmieniona treść lub podpis wektora historycznego | odrzucony |
| zmieniony podpis razem z zapisanym skrótem w `wynik.json` | odrzucony przez weryfikację podpisu |
| zmieniony wektor syntetyczny | odrzucony |
| generator z błędnym skrótem obrazu lub błędnym podpisem | odrzucony |
| zmieniony `husarz_worker.bin` na dysku | **przyjęty** jako nowy obraz buildu |

**Co przestało być wymagane:** równość bieżących `przegladarka.bin` i `husarz_worker.bin` z obrazami z buildu 5B.1. Był to zapis stanu jednego buildu, a nie kontrola autentyczności: dokument używa jawnego klucza testowego i według README 5B.1 nie jest instalowany ani nie nadaje ról. Ten test nie wykryje więc podmiany pliku przed testem.

### 0.5 Testy hosta

**166 ze 170 celów: PASS.** Cztery pozostałe mają wynik ograniczony lub negatywny i nie są liczone jako PASS:

| Cel | Wynik | Ustalenie |
|---|---|---|
| `test-tapety-bur` | **NEGATYWNY**, 40 warunków PASS, 1 FAIL | Segment kodu Tapet ma `0x50000` B, a test dopuszcza `0x49000` B. Tak samo na obu gałęziach i w zaakceptowanym jądrze. Budżet całej aplikacji jest zachowany (452 472 z 524 288 B). Progu nie zmieniono. Znaczenie progu: niżej. |
| `test-importer` | **OGRANICZONY**, 21 z 22 | Test okna wymaga `tkinter`, którego nie ma na hoście. |
| `test-virtio-input-qemu-parity-host` | **OGRANICZONY**, cel niewykonany | Przebieg w jednym procesie przekracza limit pamięci. Test oczekuje też 185 przypadków, a zestaw jest większy. Ten sam kod przeszedł wcześniej w wersji podzielonej: 240/240. |
| `test-brb-konfiguracja` | **OGRANICZONY**, 200 000 z 1 000 000 losowych wejść | 15 743 sprawdzenia, 0 błędów. Pełny milion przekracza limit czasu, bez zgłoszonych błędów. |

**Znaczenie progu `0x49000` w `test-tapety-bur`.** W budowanym formacie BUR v2 to wyłącznie historyczny budżet rozmiaru:

- wartość pochodzi z układu BUR v1 i była podnoszona wraz z aplikacją: `0x40000`, `0x44000`, `0x48000`, `0x49000`;
- budowa v2 używa `bur_v2_linker.ld`, który tego progu nie zawiera, i nie korzysta z `tapety_linker.ld`;
- loader dopuszcza segment do 64 MiB; walidator nagłówka jądra przyjmuje obecne `tapety.bin` bez błędu;
- rozdział segmentów (kod RX, stałe tylko do odczytu, dane bez wykonywania) nie zależy od tego progu.

W formacie BUR v1 (`BUR_FORMAT=1`, niebudowany domyślnie) ta sama wartość wyznacza położenie danych, więc jest warunkiem poprawności. Pilnuje jej tam linker, który przerywa budowę. Obiekty z budowy v2 przekraczają ten układ o 90 656 B, więc wariant v1 Tapet prawdopodobnie się nie zbuduje. Pełnej budowy v1 nie wykonano. Rozmiar Tapet jest odziedziczony z obu gałęzi.

Przechodzi też osiem testów strukturalnych i metadanych. Nie uruchomiono `test_tarcza_etap3.py` i `test_tarcza_etap4.py`, bo startują QEMU.

Pozostałe poprawki testów:

- `test-pointing-host`: usunięta atrapa zdublowana przez scalenie (jedyna z nich regresja integracji);
- `test-pointer-graphics-host`, `test-mouse-pipeline-host`: zakaz zwalniania pamięci dotyczy też nowej funkcji PMM;
- `test-desktop-files-host`: atrapa zna BWS 53 w trybie samego stanu; lista skrótów zawiera Tarczę;
- `test-instalacja-host`: narzędzie manifestu widzi dane programistów i testerów; scenariusz długości nazwy zwalnia jedno miejsce w planie;
- `test-importer`: dołączona `libcrypto`; `test-wspolbieznosc`, `test-tapety-bur`: aktualne ścieżki.

Warunki przebiegu: nagłówki FreeType i OpenSSL pochodziły z pakietów rozpakowanych do katalogu dowodów, bez instalacji. Od pewnego momentu testy kompilowano bez informacji debugowych, żeby zmieścić się w limicie pamięci. Na próbnym pliku kod maszynowy był identyczny. Przebiegi przerwane przez strażnika powtórzono.

### 0.6 Dowody historyczne

Pięć inwentarzy jest zgodnych. Główny weryfikator wykazuje tylko znaną różnicę: scalony `testy/test_virtio_pci.cpp`. Wszystkie 28 referencji git ma wartości sprzed scalenia.

### 0.7 Pozostałe ograniczenia

- **Limit plików instalatora.** Plan zajmuje 128 ze 128 miejsc. Instalacja działa, ale kolejny plik systemowy ją zepsuje. Plan pochodzi bez zmian z gałęzi Tarczy.
- Próg rozmiaru w `test-tapety-bur` i dalsze wsparcie BUR v1 dla Tapet wymagają decyzji.
- W11 PARTIAL, W-2 OPEN, X6 bez zmian, ZT-12 OPEN, Faza 6-S.5b NOT STARTED.
- Scalone jądro wymaga osobnej, zatwierdzonej walidacji natywnej. QEMU, KVM i TCG: 0 uruchomień.

### 0.8 Proponowany opis commita

Zastępuje opis z sekcji 10. Zakres commita: cały indeks z sekcji 11.

```
Integracja BRB z Ustawieniami i Bursztynową Tarczą

Scala feature/bootloader (6466d41) z integracja/ustawienia-tarcza (1713c5b).
Zachowuje natywny rozruch UEFI, ISO BRB Live, ścieżkę GRUB, PZB, Tarczę i Ustawienia.

- retencja terminalna loadera zwalnia domenę PZB i tożsamość obrazu
- jeden limit obrazu jądra: 14 MiB; usunięty nieużywany bufor PSF 512 KiB
- okno Ustawień na stercie zamiast na stosie, z testem cyklu życia
- naprawiona infrastruktura testów hosta obu gałęzi
- zamknięcie Fazy 6-S.5a; ZT-12 pozostaje otwarte
```

---

# Raport historyczny: wynik BLOCKED

**Wynik: BLOCKED.** Konflikty są rozwiązane, ale scalone jądro nie przechodzi dwóch obowiązkowych bramek. Scalenie czeka w indeksie, bez commita. Limitów nie zmieniono ani nie ominięto.

| Blokada | Wartość | Limit | Pochodzenie |
|---|---|---|---|
| **B-1** granica obrazu jądra | `__kernel_end` = `0xE30000` | `0xE00000` (14 MiB) | dopiero po scaleniu |
| **B-2** audyt stosu, `_start()` w `programy/ustawienia/ustawienia.cpp:421` | 8672 B | 6144 B | gałąź Tarczy, identycznie przed scaleniem |

Dowody i logi są w `.brb-build/integracja-tarcza-brb/` (katalog ignorowany przez git).

## 1. Tożsamości

| Element | Wartość |
|---|---|
| Gałąź źródłowa | `feature/bootloader` = `6466d41ba22d462b6078078dc9b29b469345d027` (lokalna = zdalna) |
| Gałąź docelowa | `origin/integracja/ustawienia-tarcza` = `1713c5bccb7a92ff66f5d7db01417356c9e4ba1d` |
| Wspólny przodek | `ba62305cb9f65027736c1264fcd281fd59cd98a2` (= `main`) |
| Gałąź integracyjna | `integracja/ustawienia-tarcza-brb`, HEAD = `1713c5b`, `MERGE_HEAD` = `6466d41` |
| Commity unikalne | 65 (BRB), 14 (Tarcza) |
| Pliki zmienione | 517 (BRB), 1113 (Tarcza), 17 wspólnych |

Użyto `git merge --no-ff --no-commit`. Referencje gałęzi przed scaleniem i po nim są identyczne.

Gałąź integracyjna śledzi `origin/integracja/ustawienia-tarcza`. Przyszły push musi jawnie wskazać gałąź docelową, inaczej może trafić do gałęzi Tarczy.

## 2. Konflikty: 12 plików, 23 miejsca

Pozostało nierozwiązanych: **0**. Każde miejsce rozstrzygnięto osobno.

| Plik | Miejsc | Rozwiązanie |
|---|---|---|
| `.gitignore` | 1 | suma obu list, bez duplikatu |
| `Makefile` | 7 | bramka granicy BRB i zależność `TOOLCHAIN_CONFIG` z Tarczy; źródła testów VirtIO z BRB z kompilatorem `HOST_CXX`; wszystkie cele obu gałęzi (żaden cel nie zginął) |
| `jadro/bws/bws_nowoczesne.cpp` | 1 | haki SHM z BRB; usunięta podwójna definicja `SYSTEM_IPC` |
| `jadro/fs/psf.cpp` | 1 | kopia zapasowa na stercie z Tarczy (równoważna wersji BRB) |
| `jadro/gui/instalator.cpp` | 1 | etap galerii z Tarczy i wiersz diagnostyczny z BRB |
| `jadro/gui/zasobnik_panele.h` | 1 | odczyt w miejscu z BRB (bez 9 KiB na stosie) i zerowanie bufora przed żądaniem z Tarczy |
| `narzedzia/verify_bsf_iso.py` | 2 | tryb `--brb` i obsługa `BURSZTYN_SETTINGS_BINARY` |
| `programy/menedzer_zadan/urzadzenia.h` | 2 | wersja BRB; Tarcza zmieniała tylko zasięg nazw |
| `programy/shell/shell.cpp` | 1 | oba komentarze |
| `sterowniki/virtio/virtio_blk.cpp` | 2 | wspólny pomocnik `virtio_blk_scratch.h` z Tarczy (równoważny, ma własny test) |
| `sterowniki/virtio/virtio_gpu.cpp` | 1 | kontrola tożsamości zasobu przy zmianie trybu z BRB |
| `testy/test_dzwieku_loader.cpp` | 3 | oba zestawy scenariuszy na wspólnym liczniku generacji |

## 3. Przegląd semantyczny plików scalonych automatycznie

| Obszar | Wynik |
|---|---|
| `loader.cpp` | **wada integracji, naprawiona** (niżej) |
| `scheduler.cpp` | Tarcza go nie zmieniała; obowiązuje wersja BRB z retencją terminalną |
| `kernel.cpp` | zmiany rozłączne: start pamięci BRB; pakiet Tarczy, dane testerów i bezczynność |
| `grafika.cpp` | rozłączne: kontrola niepublikowanego bufora GPU (BRB); wygaszanie ekranu i zaufane wejście (Tarcza) |
| `bsf/runtime.cpp` | podział ramek BRB i zmiany sterty Tarczy współistnieją |
| Tożsamość procesu | sprzątanie usuwa delegację, domenę i tożsamość, a potem obiekty SHM |

### Wada: retencja terminalna zostawiała domenę PZB

Gdy start procesu się nie uda, a VMM nie potwierdzi zniszczenia przestrzeni adresowej, BRB zatrzymuje slot na stałe. Tarcza rejestruje wtedy proces w domenie PZB, ale ścieżka retencji jej nie zwalniała. Martwy proces zostawał członkiem domeny na zawsze, blokował delegacje, a kolejne przypadki zapełniały tabelę domen.

Poprawka w `zatrzymaj_rezerwacje_terminalnie` zwalnia domenę, znacznik weryfikacji Tarczy i tożsamość obrazu. Rekord własności pamięci zostaje bez zmian. Nowy scenariusz `retencja_zwalnia_domene` to sprawdza. Bez poprawki ten sam test kończy się błędem.

### Ścieżka bez zmian

Tarcza dodała wcześniejszy powrót, gdy slot zmieni właściciela podczas budowy procesu. Nie zwalnia on zasobów. Według `ZakonczenieProcesu::ocen_zadanie` rezerwacji loadera nikt inny nie może przejąć, więc uznano go za kontrolę obronną. Nie ma na to osobnego testu.

### Zmiany w testach

- `test_instalator_postep_logu.py`: etapy publikuje teraz samo `set_progress`; test sprawdza ich komplet, kolejność i wartości.
- `test_dzwieku_loader.cpp`: zastępnik weryfikatora produktu, który zawsze odmawia, oraz dwie alokacje zamiast jednej. Na gałęzi Tarczy test się nie linkował.
- `test_pzb_socket_host.cpp`: zastępnik `PmmZwolnijRamke`, którego wymaga SHM z BRB.
- `test_xhci_physical_mouse.cpp`: usunięty zastępnik zdublowany przez obie gałęzie.

## 4. Zachowana funkcjonalność

**Sprawdzone w kodzie i dostępnymi testami hosta:**

- BRB: cele rozruchu UEFI i ISO Live, PMM/VMM, HHDM, W^X, własność w loaderze, retencja w planiście, VirtIO-GPU.
- Tarcza i Ustawienia: aplikacja, poziomy i domeny PZB, tożsamość z generacją, uprawnienia sieci i plików, IPC, wywołania BWS, dane testerów i programistów.
- Ścieżka GRUB pozostała w `Makefile`.

Nie potwierdzono jej na zbudowanym systemie, bo jądro się nie linkuje.

## 5. Budowa produkcyjna: FAIL

`make iso-brb-live`, GCC 13, `-j1`, limity 768M/1G/bez wymiany, odizolowana kopia indeksu. Wszystkie obiekty jądra się skompilowały. Linkowanie odrzuciła asercja granicy.

Nie powstały: jądro produkcyjne, BRB EFI, ISO BRB Live, ISO GRUB. Nie sprawdzono więc zawartości instalatora, zasobów BSF w ISO ani audytu metadanych wydania na ISO. **Nie ma artefaktów do podania SHA-256.**

### Pomiary

Rozmiar zmierzono osobnym linkowaniem z granicą zmienioną tylko w katalogu dowodów. Ten plik nie jest jądrem produkcyjnym (SHA-256 `5ead7dd3ba8bdedd96f0d7d89c7e3f13d46f714e640a91722f701fa06167f3be`).

| Wielkość | Zaakceptowane BRB | Scalone | Limit |
|---|---|---|---|
| `__kernel_end` | `0xDD6000` | `0xE30000` | `0xE00000` |
| Margines | +172 032 B | **−196 608 B** | ≥ 0 |
| Pula tablic stron (najgorszy przypadek) | ≤ 8 | **9** | 8 |
| Największa ramka, cały audyt | 5536 B | **8672 B** | 6144 B |
| Największa ramka poza `_start()` Ustawień | 5536 B | 5536 B | 6144 B |

Obraz urósł o 368 640 B. Główne składniki:

| Składnik | Bajty |
|---|---|
| skompresowana aplikacja Tarczy | 168 369 |
| `Tarcza::dziennik` | 71 736 |
| statyczny bufor w obsłudze wywołań systemowych | 65 584 |
| kod jądra | ok. 42 300 |

To rzeczywista funkcjonalność. Scalenie niczego nie zdublowało.

### Dlaczego git nie pokazał B-1

Wspólny przodek i Tarcza mają limit 15 MiB. BRB zaostrzył go do 14 MiB, bo większy obraz może nie zmieścić się w puli 8 tablic stron. Pomiar to potwierdza: scalony obraz potrzebuje 9 tablic dla 6630 z 10 496 sprawdzonych baz ładowania. Samo podniesienie limitu dałoby jądro, które przy części adresów nie wystartuje.

## 6. Regresje hosta: FAIL

Cztery cele nie przechodzą. Każdy z tych błędów występuje też na niezmienionej gałęzi źródłowej.

| Cel | Błąd | Pochodzenie |
|---|---|---|
| `test-input-coexistence-host` | `allocated==released` w `test_xhci_physical_mouse.cpp` | BRB (Tarcza przechodzi) |
| `test-dzwieku-repair`, krok `gui` | brak deklaracji `Bezczynnosc` w teście | Tarcza |
| `test-tozsamosc-produktu-host` | skrót `husarz-current-build.bin` przypięty do dawnej przeglądarki | Tarcza |
| `test-tozsamosc-5b3-host` | ta sama przyczyna | Tarcza |

Przeszły:

| Grupa | Zakres |
|---|---|
| A. Jądro i pamięć | bezpieczny start, R1A, zakresy i synchronizacja VMM, W^X, ramki kodu, kończenie procesów, własność w loaderze i planiście |
| A. Loader | 66 scenariuszy, dwa warianty śledzenia, ASan i UBSan |
| B. Bezpieczeństwo | Tarcza (4 cele), PZB (6 celów), tożsamość obrazu, polityka uruchamiania, ochrona plików systemowych |
| C. Sterowniki | VirtIO 240/240 wykonanych, 1 przypadek warunkowy pominięty; wyciszanie GPU, HDA z BWS, AC97, wejście VirtIO |
| D. Pakowanie | testy metadanych wydania i metadanych BRB-DEV (same narzędzia, nie ISO) |
| Ustawienia i GUI | etapy 2 i 2b, dane programistów, zasobnik (20 010 kontroli), postęp instalatora |

**Nie uruchomiono:**

- R1B, słabych haków, układu DWARF i testów instalacji, bo wymagają jądra lub ISO;
- `test_tarcza_etap3.py` i `test_tarcza_etap4.py`, bo budują jądro;
- `test-stos-wlasnosc-host`, `test-ota-s1-host`, `test-psf-przenoszenie-host` i pozostałych celów hosta spoza tabel powyżej.

Strażnik zasobów przerwał kilka przebiegów. Powtórzono je po kolei, bez zmiany limitów.

## 7. Dowody historyczne

- Pięć inwentarzy (fpa-prod-1, DEV, przegląd zamknięcia, G4 r2, przygotowanie akceptacji): zgodne.
- Główny weryfikator: jedna różnica, `testy/test_virtio_pci.cpp`. To oczekiwany skutek scalenia, bo Tarcza dodała tam własne sprawdzenia. Wersja z `6466d41` jest niezmieniona w historii git.
- Raportów historycznych, znaczników `ZUZYTA` i plików zgody nie zmieniono.

## 8. Pozostałe ograniczenia

Ograniczenia Fazy 6-S.5a obowiązują bez zmian: [faza-6-s-5a-zamkniecie.md](faza-6-s-5a-zamkniecie.md). ZT-12 jest OTWARTE, Faza 6-S.5b NIEROZPOCZĘTA. Akceptacja `fpa-prod-1` nie obejmuje jądra scalonego. QEMU, KVM i TCG nie uruchomiono.

`narzedzia/brb/test_virtio_pci_podzielony.py` wymaga teraz zmiennej `HOST_CXX=g++`. Narzędzia nie zmieniono, bo jego skrót jest w historycznych inwentarzach.

## 9. Proponowane odblokowanie

Wymaga decyzji właściciela. Nic z tego nie wykonano.

1. **B-1: usunąć nieużywaną funkcję `bsp_wczytaj_plik_do_pamieci`** (`jadro/fs/psf.cpp:4087`) i jej statyczny bufor `bufor_wymiany_plikow` (524 288 B). Nic jej nie wywołuje, ani w źródłach, ani w skompilowanych obiektach. Szacowany koniec obrazu to `0xDB0000`, a margines ok. 327 680 B. Żadna funkcja systemu nie znika, limity zostają.
2. **B-2: podzielić `_start()` w Ustawieniach** na mniejsze funkcje albo przenieść duże obiekty poza stos, bez zmiany działania.

Potem: ponowna budowa, pełny audyt artefaktów, walidacja GRUB i brakujące testy z punktu 6. Dopiero na końcu osobno zatwierdzona walidacja natywna, z nową zgodą.

Same bufory Tarczy (137 320 B) nie wystarczą do usunięcia B-1.

## 10. Proponowany opis commita scalającego

Do użycia dopiero po usunięciu blokad:

```
Integracja BRB z Ustawieniami i Bursztynową Tarczą

Scala feature/bootloader (6466d41) z integracja/ustawienia-tarcza (1713c5b).
Zachowuje natywny rozruch UEFI, ISO BRB Live, ścieżkę GRUB, PZB, Tarczę i Ustawienia.

- retencja terminalna loadera zwalnia domenę PZB i tożsamość obrazu
- jeden limit obrazu jądra: 14 MiB
- zamknięcie Fazy 6-S.5a; ZT-12 pozostaje otwarte
```

## 11. Pełna lista zmian

Lista aktualna, po poprawkach z sekcji 0. Zmiany poza indeksem: **brak**.

Zmiany w indeksie względem `1713c5b`: **533** (438 dodanych, 95 zmienionych). A = dodany, M = zmieniony.

```
M .gitignore
A BursztynOS-BRB-migracja-Ubuntu.zip.sha256
M Makefile
A README-MIGRACJA.txt
A SHA256SUMS-MIGRACJA-DODATKI.txt
M bsf/runtime.cpp
A docs/brb/architektura-bios.md
A docs/brb/architektura-uefi.md
A docs/brb/audyt-rozruchu.md
A docs/brb/bezpieczenstwo.md
A docs/brb/decyzja-relokacja-jadra.md
A docs/brb/faza-4b-informacje-rozruchowe.md
A docs/brb/faza-4c-d-diagnostyka-jadra.md
A docs/brb/faza-4c-przekazanie-sterowania.md
A docs/brb/faza-4c-s-bezpieczenstwo-vmm.md
A docs/brb/faza-4c-s2-aliasy-kodu-uzytkownika.md
A docs/brb/faza-4c-s2-k15-pieczetowanie.md
A docs/brb/faza-5-eksperymentalne-iso.md
A docs/brb/faza-6-pelne-srodowisko-live.md
A docs/brb/faza-6-r-akceptacja-instalacji.md
A docs/brb/faza-6-r-analiza-rozruchu-zainstalowanego.md
A docs/brb/faza-6-r-p-postep-instalatora.md
A docs/brb/faza-6-s-1-pakiet-decyzyjny.md
A docs/brb/faza-6-s-4-cykl-zycia-shm.md
A docs/brb/faza-6-s-4-r-weryfikacja-koncowa.md
A docs/brb/faza-6-s-5a-akceptacja-hostowa.md
A docs/brb/faza-6-s-5a-akceptacja-natywna-kvm2.md
A docs/brb/faza-6-s-5a-akceptacja-natywna-kvm3-v4.md
A docs/brb/faza-6-s-5a-akceptacja-natywna-kvm3-v5.md
A docs/brb/faza-6-s-5a-akceptacja-natywna-kvm3-v6-r.md
A docs/brb/faza-6-s-5a-akceptacja-natywna-kvm3-v6.md
A docs/brb/faza-6-s-5a-akceptacja-natywna-kvm3.md
A docs/brb/faza-6-s-5a-akceptacja-natywna.md
A docs/brb/faza-6-s-5a-aud-r.md
A docs/brb/faza-6-s-5a-aud.md
A docs/brb/faza-6-s-5a-boot-safe-native.md
A docs/brb/faza-6-s-5a-boot-safe-r.md
A docs/brb/faza-6-s-5a-boot-safe-r2.md
A docs/brb/faza-6-s-5a-boot-safe.md
A docs/brb/faza-6-s-5a-brb-dev-workflow-R.md
A docs/brb/faza-6-s-5a-brb-dev-workflow.md
A docs/brb/faza-6-s-5a-closure-review.md
A docs/brb/faza-6-s-5a-fail-aud-r.md
A docs/brb/faza-6-s-5a-fail-prep.md
A docs/brb/faza-6-s-5a-fail-proc-r.md
A docs/brb/faza-6-s-5a-fdma-2-natywna.md
A docs/brb/faza-6-s-5a-fdma-natywna.ERRATA-1.md
A docs/brb/faza-6-s-5a-fdma-natywna.md
A docs/brb/faza-6-s-5a-fh1-natywna.md
A docs/brb/faza-6-s-5a-fh4-natywna.md
A docs/brb/faza-6-s-5a-final-production-acceptance-prep.md
A docs/brb/faza-6-s-5a-final-production-acceptance.md
A docs/brb/faza-6-s-5a-gpu-desktop-own-r.md
A docs/brb/faza-6-s-5a-gpu-g4-adapter.md
A docs/brb/faza-6-s-5a-gpu-g4-native-prep.md
A docs/brb/faza-6-s-5a-gpu-g4-natywna.md
A docs/brb/faza-6-s-5a-gpu-g4-prep.md
A docs/brb/faza-6-s-5a-gpu-g4-process-r.md
A docs/brb/faza-6-s-5a-gpu-g4-session-r2-natywna.md
A docs/brb/faza-6-s-5a-gpu-g4-session-r2-prep.md
A docs/brb/faza-6-s-5a-gpu-modeset-r.md
A docs/brb/faza-6-s-5a-gpu-native-2.md
A docs/brb/faza-6-s-5a-gpu-native-adapter.md
A docs/brb/faza-6-s-5a-gpu-native-final.md
A docs/brb/faza-6-s-5a-gpu-native-prep.ERRATA-1.md
A docs/brb/faza-6-s-5a-gpu-native-prep.md
A docs/brb/faza-6-s-5a-gpu-native.md
A docs/brb/faza-6-s-5a-gpu-profile-aud-r.md
A docs/brb/faza-6-s-5a-gpu-profile-r.ERRATA-1.md
A docs/brb/faza-6-s-5a-gpu-profile-r.md
A docs/brb/faza-6-s-5a-gpu-safe.md
A docs/brb/faza-6-s-5a-h-ochrona-zasobow-i-audytora.md
A docs/brb/faza-6-s-5a-ist.md
A docs/brb/faza-6-s-5a-kvm3-przygotowanie-v3.md
A docs/brb/faza-6-s-5a-kvm3-przygotowanie-v4.md
A docs/brb/faza-6-s-5a-kvm3-przygotowanie-v5.md
A docs/brb/faza-6-s-5a-kvm3-przygotowanie-v6-r.md
A docs/brb/faza-6-s-5a-kvm3-przygotowanie-v6.md
A docs/brb/faza-6-s-5a-kvm3-v6-aud-r.md
A docs/brb/faza-6-s-5a-loader-own-fix.md
A docs/brb/faza-6-s-5a-loader-own-r.md
A docs/brb/faza-6-s-5a-r-incydent-zasobow.md
A docs/brb/faza-6-s-5a-shm-transakcyjne-wycofanie-mapowan.md
A docs/brb/faza-6-s-5a-v6-obs-r-natywna.md
A docs/brb/faza-6-s-5a-v6-obs-r.md
A docs/brb/faza-6-s-5a-virtio-r.md
A docs/brb/faza-6-s-5a-warunek-tozsamosc-ramki-shm.md
A docs/brb/faza-6-s-5a-zamkniecie.md
A docs/brb/faza-8-r0-h-zasoby-weryfikacji.md
A docs/brb/faza-8-r0-k15-drugi-rozruch.md
A docs/brb/faza-8-r0-k15-weryfikacja-zintegrowana.md
A docs/brb/faza-8-r0-rozruch-zainstalowanego.md
A docs/brb/integracja-instalatora.md
A docs/brb/integracja-ustawienia-tarcza-brb.md
A docs/brb/licencje-i-zaleznosci.md
A docs/brb/migracja-ubuntu.md
A docs/brb/plan-rozwoju.md
A docs/brb/plan-testow.md
A docs/brb/propozycja-4c-s2-aliasy-kodu-uzytkownika.md
A docs/brb/protokol-rozruchowy.md
A docs/brb/r1a-rozdzielenie-adresow.md
A docs/brb/r1b-wejscie-64bit.md
A docs/brb/r2-elastyczne-ladowanie.md
A docs/brb/specyfikacja-techniczna.md
M docs/grajek.md
M jadro/arch/idt.cpp
M jadro/arch/linker.ld
A jadro/arch/metadane_jadra.h
A jadro/arch/metadane_jadra_asm.h
A jadro/arch/stan_wejscia64.h
M jadro/arch/tss.cpp
A jadro/arch/wejscie64.S
M jadro/bws/bws_nowoczesne.cpp
M jadro/bws/pcm_api.h
M jadro/bws/pcm_jadro_api.h
M jadro/bws/scheduler.cpp
A jadro/bws/shm_obiekty.inc
A jadro/bws/sprzatanie_procesu.h
M jadro/dzwiek/mikser_pcm.h
M jadro/dzwiek/pcm_aplikacji.h
M jadro/dzwiek/wyjscie_audio.cpp
M jadro/fs/loader.cpp
M jadro/fs/psf.cpp
M jadro/fs/psf.h
A jadro/fs/wybor_slotu_procesu.h
M jadro/gui/bufory_grafiki.cpp
M jadro/gui/bufory_grafiki.h
M jadro/gui/ekran.cpp
M jadro/gui/instalator.cpp
M jadro/gui/zasobnik_panele.h
A jadro/mm/adresy.h
A jadro/mm/hhdm_kontrakt.h
A jadro/mm/kontrakt_pamieci.h
A jadro/mm/obraz_jadra.h
M jadro/mm/pamiec.h
A jadro/mm/plan_przejscia.h
M jadro/mm/pmm.cpp
A jadro/mm/ramki_kodu.h
M jadro/mm/stos_jadra.cpp
M jadro/mm/stos_jadra.h
A jadro/mm/stosy_awaryjne.h
M jadro/mm/vmm.cpp
A jadro/mm/vmm_inicjalizacja.h
A jadro/mm/vmm_odmapowanie_shm.h
M jadro/mm/vmm_zakres.h
A jadro/mm/wlasnosc_ramek.h
A jadro/rdzen/diag6s4_wyrocznia.h
M jadro/rdzen/kernel.cpp
A jadro/rdzen/start_natywny.cpp
M narzedzia/analiza_stosu.py
A narzedzia/brb/akceptacja_gpu_g4_6s5a.py
A narzedzia/brb/akceptacja_kvm3v6.py
A narzedzia/brb/analiza_wx.py
A narzedzia/brb/analizuj_diag_grub.py
A narzedzia/brb/atrybucja_tablic_6s5a.py
A narzedzia/brb/audyt_offline_6s5a.py
A narzedzia/brb/audyt_tablic.py
A narzedzia/brb/awaryjne_6s5a.py
A narzedzia/brb/blokada_qemu.py
A narzedzia/brb/burv1_6r.py
A narzedzia/brb/czytaj_psf_8r0.cpp
A narzedzia/brb/dev_metadata.py
A narzedzia/brb/dev_workflow.py
A narzedzia/brb/diag_grub_ovmf.py
A narzedzia/brb/fail_prep_host.py
A narzedzia/brb/fikstury_iso_brb.py
A narzedzia/brb/generuj_brb_cfg.py
A narzedzia/brb/generuj_brb_cfg6.py
A narzedzia/brb/gpu_g4_6s5a.py
A narzedzia/brb/gpu_g4_dma_6s5a.py
A narzedzia/brb/gpu_g4_transport_6s5a.py
A narzedzia/brb/gpu_natywne_6s5a.py
A narzedzia/brb/graf_wywolan_irq_6s5a.py
A narzedzia/brb/granica_obrazu_kvm3v4.py
A narzedzia/brb/inspekcja_ist_6s5a.py
A narzedzia/brb/instalacja_brb6.py
A narzedzia/brb/instalacja_brb6r.py
A narzedzia/brb/irq_cele_pobrane_aud_r.py
A narzedzia/brb/irq_przeglad_aud_6s5a.py
A narzedzia/brb/kontekst_v6_6s5a.py
A narzedzia/brb/kontrakt_kvm3_6s5a.py
A narzedzia/brb/lancuch_ist_6s5a.py
A narzedzia/brb/manifest_migracji.py
A narzedzia/brb/manifest_narzedzi_kvm3p.py
A narzedzia/brb/migawka_6s5a.py
A narzedzia/brb/monitor_hosta6r.py
A narzedzia/brb/mutanty_4b.py
A narzedzia/brb/mutanty_6s4.py
A narzedzia/brb/mutanty_6s5a_ist.py
A narzedzia/brb/mutanty_8r0.py
A narzedzia/brb/mutanty_aud_6s5a.py
A narzedzia/brb/mutanty_aud_r_6s5a.py
A narzedzia/brb/mutanty_audytora_6s5a.py
A narzedzia/brb/mutanty_boot_safe.py
A narzedzia/brb/mutanty_boot_safe_r.py
A narzedzia/brb/mutanty_boot_safe_r2.py
A narzedzia/brb/mutanty_fail_prep.py
A narzedzia/brb/mutanty_gpu_adapter_6s5a.py
A narzedzia/brb/mutanty_gpu_desktop_own.py
A narzedzia/brb/mutanty_gpu_final_6s5a.py
A narzedzia/brb/mutanty_gpu_g4.py
A narzedzia/brb/mutanty_gpu_g4_adapter_6s5a.py
A narzedzia/brb/mutanty_gpu_g4_native_6s5a.py
A narzedzia/brb/mutanty_gpu_g4_process_6s5a.py
A narzedzia/brb/mutanty_gpu_g4_session_r2_6s5a.py
A narzedzia/brb/mutanty_gpu_modeset.py
A narzedzia/brb/mutanty_gpu_profile_6s5a.py
A narzedzia/brb/mutanty_gpu_profile_aud_r_6s5a.py
A narzedzia/brb/mutanty_gpu_safe.py
A narzedzia/brb/mutanty_kvm3p.py
A narzedzia/brb/mutanty_kvm3v4.py
A narzedzia/brb/mutanty_kvm3v5.py
A narzedzia/brb/mutanty_kvm3v6.py
A narzedzia/brb/mutanty_kvm3v6_audr.py
A narzedzia/brb/mutanty_loader_own_fix.py
A narzedzia/brb/mutanty_shm_6s5a.py
A narzedzia/brb/mutanty_v6_obs_r.py
A narzedzia/brb/mutanty_virtio_r.py
A narzedzia/brb/pomiar_audytora_aud_6s5a.py
A narzedzia/brb/pomiar_skrotu_scope.py
A narzedzia/brb/pomiar_zasobow_audytora_6s5a.py
A narzedzia/brb/porownaj_plan_readelf.py
A narzedzia/brb/posrednie_irq_6s5a.py
A narzedzia/brb/procedura_gpu_g4_6s5a.py
A narzedzia/brb/procedura_gpu_g4_native_6s5a.py
A narzedzia/brb/przygotowanie_kvm3v5.py
A narzedzia/brb/przygotuj_woluminy.py
A narzedzia/brb/rozruch_8r0.py
A narzedzia/brb/sesja_6s4.py
A narzedzia/brb/sesja_6s5a.py
A narzedzia/brb/sesja_awaryjna_6s5a.py
A narzedzia/brb/sesja_dysku_6r.py
A narzedzia/brb/sesja_gpu_6s5a.py
A narzedzia/brb/sesja_gpu_g4_6s5a.py
A narzedzia/brb/sesja_gpu_g4_native_6s5a.py
A narzedzia/brb/sesja_kvm3_6s5a.py
A narzedzia/brb/sesja_prod_6s5a.py
A narzedzia/brb/skrot_zasobooszczedny.py
A narzedzia/brb/sprawdz_kamienie_rozruchu.py
A narzedzia/brb/sprawdz_obiekty_brb.py
A narzedzia/brb/stan_v6_6s5a.py
A narzedzia/brb/straznik_zasobow_6r.py
A narzedzia/brb/test_mutanty_runner_6s5ah.py
A narzedzia/brb/test_skrot_zasobooszczedny.py
A narzedzia/brb/test_straznik_fazy.py
A narzedzia/brb/test_straznik_ogolny.py
A narzedzia/brb/test_virtio_pci_podzielony.py
A narzedzia/brb/uklad_jadra_6s5a.py
A narzedzia/brb/uklad_jadra_kvm3.py
A narzedzia/brb/uruchom_obciazenie.py
A narzedzia/brb/uruchom_ovmf.py
A narzedzia/brb/waliduj_iso_brb.py
A narzedzia/brb/zbuduj_fixture_grub.sh
A narzedzia/brb/zbuduj_iso_brb.py
A narzedzia/brb/zbuduj_iso_brb6.py
A narzedzia/fixtures/bur_v1_natywny_6r.cpp
A narzedzia/fixtures/diag6s5a/diag6s5a_bws_api.inc
A narzedzia/fixtures/diag6s5a/diag6s5a_shm.inc
A narzedzia/fixtures/diag6s5a/diag6s5a_shm_po.inc
A narzedzia/fixtures/diag6s5a/diag6s5a_sterownik.inc
A narzedzia/fixtures/diag6s5a/diag6s5a_wspolne.h
A narzedzia/fixtures/diag6s5a/shm_6s5a_program.cpp
A narzedzia/fixtures/diag6s5a/zastosuj_latke.py
A narzedzia/fixtures/diag6s5a_f/diag6s5af_kernel.inc
A narzedzia/fixtures/diag6s5a_f/diag6s5af_pmm.inc
A narzedzia/fixtures/diag6s5a_f/diag6s5af_virtio.inc
A narzedzia/fixtures/diag6s5a_f/diag6s5af_vmm.inc
A narzedzia/fixtures/diag6s5a_f/diag6s5af_wspolne.h
A narzedzia/fixtures/diag6s5a_f/zastosuj_latke_f.py
A narzedzia/fixtures/diag6s5a_g/diag6s5ag_kernel.inc
A narzedzia/fixtures/diag6s5a_g/diag6s5ag_virtio_gpu.inc
A narzedzia/fixtures/diag6s5a_g/diag6s5ag_wspolne.h
A narzedzia/fixtures/diag6s5a_g/zastosuj_latke_g.py
A narzedzia/fixtures/diag6s5a_g4/g4_wstrzykniecie.inc
A narzedzia/fixtures/diag6s5a_g4/zastosuj_latke_g4.py
A narzedzia/fixtures/diag6s5a_r/diag6s5ar_zdarzenia.h
A narzedzia/fixtures/diag6s5a_r/zastosuj_latke_r.py
A narzedzia/fixtures/diag6s5a_r3/diag6s5ar3_epoki.h
A narzedzia/fixtures/diag6s5a_r3/zastosuj_latke_r3.py
A narzedzia/fixtures/diag6s5a_r4/diag6s5ar4_epoki.h
A narzedzia/fixtures/diag6s5a_r4/zastosuj_latke_r4.py
A narzedzia/fixtures/diag6s5a_r5/diag6s5ar5_epoki.h
A narzedzia/fixtures/diag6s5a_r5/diag6s5ar5_magazyn.h
A narzedzia/fixtures/diag6s5a_r5/zastosuj_latke_r5.py
A narzedzia/fixtures/diag6s5a_r6/diag6s5ar6_epoki.h
A narzedzia/fixtures/diag6s5a_r6/diag6s5ar6_magazyn.h
A narzedzia/fixtures/diag6s5a_r6/zastosuj_latke_r6.py
A narzedzia/fixtures/shm_6s4_program.cpp
A narzedzia/granica_obrazu_ld.py
M narzedzia/instalator/manifest_instalacji.py
M narzedzia/test_bur_v2_qemu.py
M narzedzia/verify_bsf_iso.py
M narzedzia/verifyreleasemetadata.py
M programy/grajek/dekoder.h
M programy/grajek/dekoder_mp3.cpp
A programy/grajek/histogram.h
M programy/grajek/kontroler.h
M programy/grajek/mp3_info.h
M programy/grajek/okno.h
M programy/grajek/silnik.h
M programy/grajek/widoki.h
M programy/menedzer_zadan/urzadzenia.h
M programy/shell/shell.cpp
M programy/ustawienia/ustawienia.cpp
A rozruch/brb/uefi/blok_iso.cpp
A rozruch/brb/uefi/blok_iso.h
A rozruch/brb/uefi/brb_uefi.ld
A rozruch/brb/uefi/cel_zainstalowany.cpp
A rozruch/brb/uefi/cel_zainstalowany.h
A rozruch/brb/uefi/efi_main.cpp
A rozruch/brb/uefi/faza_4b.cpp
A rozruch/brb/uefi/faza_4b.h
A rozruch/brb/uefi/ladowanie_jadra.cpp
A rozruch/brb/uefi/ladowanie_jadra.h
A rozruch/brb/uefi/ladowanie_natywne.cpp
A rozruch/brb/uefi/ladowanie_natywne.h
A rozruch/brb/uefi/mapa_uefi.cpp
A rozruch/brb/uefi/mapa_uefi.h
A rozruch/brb/uefi/plik_jadra.cpp
A rozruch/brb/uefi/plik_jadra.h
A rozruch/brb/uefi/program.cpp
A rozruch/brb/uefi/program.h
A rozruch/brb/uefi/przejscie_4c.cpp
A rozruch/brb/uefi/przejscie_4c.h
A rozruch/brb/uefi/test_konflikt.cpp
A rozruch/brb/uefi/uefi_typy.h
A rozruch/brb/wspolne/acpi_rsdp.cpp
A rozruch/brb/wspolne/acpi_rsdp.h
A rozruch/brb/wspolne/arytmetyka.h
A rozruch/brb/wspolne/elf64.cpp
A rozruch/brb/wspolne/elf64.h
A rozruch/brb/wspolne/finalizacja_mapy.cpp
A rozruch/brb/wspolne/finalizacja_mapy.h
A rozruch/brb/wspolne/grafika_tryb.cpp
A rozruch/brb/wspolne/grafika_tryb.h
A rozruch/brb/wspolne/informacje_mb2.cpp
A rozruch/brb/wspolne/informacje_mb2.h
A rozruch/brb/wspolne/iso9660.cpp
A rozruch/brb/wspolne/iso9660.h
A rozruch/brb/wspolne/konfiguracja.cpp
A rozruch/brb/wspolne/konfiguracja.h
A rozruch/brb/wspolne/kontrakt_natywny.cpp
A rozruch/brb/wspolne/kontrakt_natywny.h
A rozruch/brb/wspolne/ladowanie.cpp
A rozruch/brb/wspolne/ladowanie.h
A rozruch/brb/wspolne/log_szeregowy.cpp
A rozruch/brb/wspolne/log_szeregowy.h
A rozruch/brb/wspolne/mapa_normalizowana.cpp
A rozruch/brb/wspolne/mapa_normalizowana.h
A rozruch/brb/wspolne/mapa_pamieci.cpp
A rozruch/brb/wspolne/mapa_pamieci.h
A rozruch/brb/wspolne/metadane_jadra.cpp
A rozruch/brb/wspolne/metadane_jadra.h
A rozruch/brb/wspolne/moduly_rozruchu.cpp
A rozruch/brb/wspolne/moduly_rozruchu.h
A rozruch/brb/wspolne/pamiec_podstawowa.cpp
A rozruch/brb/wspolne/pamiec_podstawowa.h
A rozruch/brb/wspolne/rejestr_zasobow.cpp
A rozruch/brb/wspolne/rejestr_zasobow.h
A rozruch/brb/wspolne/sha256.cpp
A rozruch/brb/wspolne/sha256.h
A rozruch/brb/wspolne/srodowisko_przejscia.cpp
A rozruch/brb/wspolne/srodowisko_przejscia.h
A rozruch/brb/wspolne/umiejscowienie.cpp
A rozruch/brb/wspolne/umiejscowienie.h
A rozruch/brb/wspolne/utf8.cpp
A rozruch/brb/wspolne/utf8.h
A rozruch/brb/wspolne/wersja.h
A rozruch/brb/wspolne/weryfikacja_informacji.cpp
A rozruch/brb/wspolne/weryfikacja_informacji.h
A rozruch/brb/wspolne/weryfikacja_tablic.cpp
A rozruch/brb/wspolne/weryfikacja_tablic.h
A rozruch/brb/wspolne/wyjscie_uslug.cpp
A rozruch/brb/wspolne/wyjscie_uslug.h
A rozruch/brb/wspolne/zainstalowany.cpp
A rozruch/brb/wspolne/zainstalowany.h
M sterowniki/dma.cpp
M sterowniki/dma.h
M sterowniki/dzwiek/ac97.cpp
M sterowniki/dzwiek/ac97.h
M sterowniki/dzwiek/ac97_pcm.h
M sterowniki/dzwiek/hda.cpp
M sterowniki/dzwiek/hda_pcm_aplikacji.h
M sterowniki/grafika/grafika.cpp
M sterowniki/magazyn/ahci.cpp
M sterowniki/platforma/acpi.cpp
M sterowniki/siec/e1000.cpp
M sterowniki/usb/xhci.cpp
M sterowniki/usb/xhci_enumeration.inc
M sterowniki/usb/xhci_ring.cpp
M sterowniki/usb/xhci_ring.h
M sterowniki/virtio/virtio_blk.cpp
M sterowniki/virtio/virtio_blk.h
M sterowniki/virtio/virtio_gpu.cpp
M sterowniki/virtio/virtio_gpu.h
M sterowniki/virtio/virtio_input.cpp
M sterowniki/virtio/virtio_input.h
M sterowniki/virtio/virtio_net.cpp
M sterowniki/virtio/virtio_net.h
M sterowniki/virtio/virtio_pci.cpp
M sterowniki/virtio/virtio_pci.h
M sterowniki/virtio/virtio_rng.cpp
M sterowniki/virtio/virtio_rng.h
M sterowniki/virtio/virtqueue.cpp
M sterowniki/virtio/virtqueue.h
A testy/brb_elf_fixture.h
A testy/brb_fuzz_elf.cpp
A testy/brb_pe_walidator.cpp
A testy/dane/uklad-kvm3v6-diag-stan.json
M testy/desktop_display_shortcut_cases.h
A testy/dma_atrapa_kontraktu.h
A testy/elf_v6_obs_r.py
A testy/fikstura_gpu_6s5a.py
A testy/fikstura_kvm3.py
A testy/fikstura_kvm3v6.py
M testy/file_operations_host_fixture.h
A testy/gpu_wyrocznia_backingu.h
M testy/grajek_srodowisko_testowe.h
A testy/integracja_6s5a_fail_proc.py
A testy/integracja_6s5a_fail_proc/adapter_bez_qemu.py
A testy/integracja_6s5a_fail_proc/historia.py
A testy/integracja_6s5a_fail_proc/stuby/git
A testy/integracja_6s5a_fail_proc/stuby/qemu-system-x86_64
A testy/integracja_6s5a_fail_proc/stuby/straznik-qemu
A testy/integracja_6s5a_fail_proc/stuby/systemctl
A testy/integracja_6s5a_fail_proc/stuby/timeout
A testy/integracja_6s5a_fail_proc/syntetyczne_dossier.py
A testy/integracja_6s5a_fail_proc/wewnatrz.sh
A testy/integracja_kvm3v6_f5.py
A testy/mutant_modulu_aud_6s5a.py
A testy/mutant_modulu_aud_r_6s5a.py
A testy/mutant_modulu_kvm3p.py
A testy/mutant_modulu_kvm3v4.py
A testy/mutant_modulu_kvm3v5.py
A testy/mutant_modulu_kvm3v6.py
A testy/mutant_modulu_kvm3v6_audr.py
A testy/mutant_modulu_v6_obs_r.py
A testy/nm_6s5a_ist_wycinek.txt
A testy/nm_6s5a_ist_wycinek_S.txt
A testy/odtworzenie_pf_kvm3v4_host.cpp
A testy/ring3_sonda/sonda.mk
A testy/ring3_sonda/sonda_r3.cpp
A testy/test_4cs2_ramki_kodu_host.cpp
A testy/test_4cs_wx_host.cpp
A testy/test_6s4_cykl_shm_host.cpp
A testy/test_6s5a_boot_safe_granica.py
A testy/test_6s5a_boot_safe_host.cpp
A testy/test_6s5a_boot_safe_r2_host.cpp
A testy/test_6s5a_boot_safe_r2_struktura.py
A testy/test_6s5a_boot_safe_r_host.cpp
A testy/test_6s5a_boot_safe_r_struktura.py
A testy/test_6s5a_boot_safe_struktura.py
A testy/test_6s5a_fail_prep_host.cpp
A testy/test_6s5a_gpu_desktop_own_host.cpp
A testy/test_6s5a_gpu_g4_adapter.py
A testy/test_6s5a_gpu_g4_native_prep.py
A testy/test_6s5a_gpu_g4_prep.py
A testy/test_6s5a_gpu_g4_process_r.py
A testy/test_6s5a_gpu_g4_session_r2.py
A testy/test_6s5a_gpu_native_adapter.py
A testy/test_6s5a_gpu_native_final.py
A testy/test_6s5a_gpu_native_prep.py
A testy/test_6s5a_gpu_profile_aud_r.py
A testy/test_6s5a_gpu_profile_r.py
A testy/test_6s5a_ist_host.cpp
A testy/test_6s5a_loader_own_fix_scheduler.py
A testy/test_6s5a_loader_own_fix_scheduler_host.cpp
A testy/test_6s5a_loader_own_fix_struktura.py
A testy/test_6s5a_virtio_r_host.cpp
A testy/test_6s5a_virtio_r_struktura.py
M testy/test_ac97_host.cpp
A testy/test_akceptacja_kvm3v6.py
A testy/test_analiza_stosu.py
A testy/test_aud_r_6s5a.py
A testy/test_audyt_ramek_6s5a.py
A testy/test_audyt_tablic_4cs2.py
A testy/test_awaryjne_6s5a.py
A testy/test_brb_4b.cpp
A testy/test_brb_4b_e2e.inc
A testy/test_brb_4c.inc
A testy/test_brb_4c_e2e.inc
A testy/test_brb_8r0_host.cpp
A testy/test_brb_blok_iso.cpp
A testy/test_brb_dev_metadata.py
A testy/test_brb_elf.cpp
A testy/test_brb_host.cpp
A testy/test_brb_iso9660.cpp
A testy/test_brb_konfiguracja.cpp
A testy/test_brb_ladowanie.cpp
A testy/test_brb_r2.cpp
M testy/test_dzwieku_gui.cpp
M testy/test_dzwieku_loader.cpp
A testy/test_epoki_kvm3p.py
A testy/test_gpu_g4.inc
A testy/test_gpu_g4_iniekcja_host.cpp
A testy/test_gpu_safe.inc
A testy/test_grajek_ciaglosc_host.cpp
M testy/test_hda_tone.cpp
M testy/test_input_boot_order.py
M testy/test_input_init_locks.cpp
A testy/test_inspekcja_ist_6s5a.py
M testy/test_instalacja_host.cpp
A testy/test_instalator_postep_host.cpp
A testy/test_instalator_postep_logu.py
A testy/test_kontekst_v6_6s5a.py
A testy/test_kvm3v4.py
A testy/test_kvm3v6.py
A testy/test_magazyn_kvm3v5_host.cpp
A testy/test_magazyn_kvm3v6_host.cpp
A testy/test_migawka_6s5a.py
M testy/test_mouse_pipeline_host.cpp
M testy/test_pointer_graphics.cpp
A testy/test_przygotowanie_kvm3v5.py
A testy/test_psf_przenoszenie_host.cpp
M testy/test_punkt_audio_ahci_host.cpp
M testy/test_pzb_socket_host.cpp
A testy/test_r1a_pamiec_host.cpp
A testy/test_r1b_wejscie_host.cpp
A testy/test_sesja_kvm3_6s5a.py
A testy/test_sesja_prod_6s5a.py
M testy/test_startup_policy.py
M testy/test_tapety_regression.py
M testy/test_tozsamosc_produktu.py
A testy/test_ustawienia_start.cpp
M testy/test_virtio_input_activation.inc
M testy/test_virtio_pci.cpp
A testy/test_virtio_r_dma.inc
A testy/test_waliduj_iso_brb.py
M testy/test_wspolbieznosc.py
M testy/test_xhci_physical_mouse.cpp
M testy/test_xhci_pointer.cpp
A testy/wyrocznia_pmm_6s5a_dostep.cpp
A testy/wyrocznia_pmm_6s5a_host.cpp
```
