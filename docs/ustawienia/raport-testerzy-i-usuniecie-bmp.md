# Testerzy i usunięcie BMP — 12 grudnia 2026

**Status: PARTIAL.** Strona, produkcyjne ISO i ograniczone testy natywne działają; poniżej podano nieuruchomione scenariusze. Początek: `feature/ustawienia`, HEAD `329cc2082ace1a0c2f0ce0e541b5fd60a8c764cf`; jedyna zastana zmiana użytkownika to `dane/programisci/programisci.txt`, zachowana bez zmian.

## Zmiany

Strona „Testerzy” jest siódmą i ostatnią kategorią. `DevelopersPage` parametryzuje nagłówki, ścieżkę i komunikaty; każda instancja ma osobny model danych, wspólny parser UTF-8 i tabelę oraz niezależny przycisk odświeżenia. Istniejący `Viewport` ma wyliczane minimum wysokości dla siedmiu przycisków; w razie potrzeby przewija zawartość bez zmniejszania czcionek.

Plik źródłowy `dane/testerzy/testerzy.txt` jest pakowany przez `package_support.py` i linkowany jako `testerzy_blob.o`. Bootstrap tworzy `/dane/testerzy`, a istniejący plan plików dostarcza `/dane/testerzy/testerzy.txt` do Live i instalatora. Przy zwykłym starcie zainstalowanego systemu jego zawartość nie jest nadpisywana. Nie zmieniano uprawnień.

Moduły `test.bmp` i `test1.bmp` usunięto z produkcyjnego pakowania GRUB i z planu bootstrapu/instalatora. Obrazy zachowano w `testy/fixtures/desktop_bmp/` dla testów dekodowania; narzędzie diagnostyczne i test ABI wskazują nowe miejsce. Żadne istniejące pliki w BSP2 nie są usuwane.

Pliki zmienione: `Makefile`, `jadro/fs/psf_bootstrap.h`, `jadro/rdzen/kernel.cpp`, `narzedzia/package_support.py`, `narzedzia/package_desktop_images.py`, `programy/ustawienia/{developers_ui.h,layout.h,ustawienia.cpp}`, `testy/{test_bsf2_kernel_abi.cpp,test_desktop_ttf.cpp,test_developers_data.cpp}`. Nowe: `dane/testerzy/testerzy.txt`, `testy/test_testerzy_qemu.py`, dwa fixture BMP, ten raport i dowody. Usunięte z `obrazy/`: `test.bmp`, `test1.bmp` (przeniesione jako fixture).

## Budowa i dowody

GCC/G++ 13, `make -j1`, osobny nowy katalog ISO `.stage2b-build/testerzy-2026-12-12/`; budowa PASS wraz z walidacją BSF i metadanych. Obiekty w zwykłym katalogu roboczym były używane przez istniejący Makefile: nie jest to dowód pełnego clean buildu wszystkich obiektów. Przed budową dostępne było 16 GiB RAM i 2,6 GiB dysku. Bez zmiany sanitizerów.

| Artefakt | Przed, B | Po, B | Różnica, B |
|---|---:|---:|---:|
| ISO | 52 725 760 | 50 616 320 | −2 109 440 |
| Publiczne jądro | 9 344 000 | 9 339 968 | −4 032 |

Porównanie z wcześniejszym obrazem integracji, nie kontrolowany benchmark samej zmiany BMP: różnica jądra obejmuje inne zmiany, a obrazy były wcześniej modułami ISO, nie częścią jądra. BMP miały 750 056 oraz 1 350 056 B. `dowody-testerzy-2026-12-12/verification.json` zawiera SHA-256 i pomiary. Listing rzeczywistego ISO nie zawiera tych nazw; pełnych sekwencji obu oryginałów nie znaleziono w ISO ani publicznym jądrze. Tablica symboli nie zawiera symboli starych BMP, a rzeczywista komenda linkera nie zawiera `test_bmp_blob.o` ani `test1_bmp_blob.o`. Plik `test_blob.o` jest odrębną aplikacją testową i pozostał. `iso-file-list.txt` i `kernel-link.txt` zachowują dowody.

Host: test parsera i 1000 odświeżeń dwóch niezależnych modeli PASS; Settings Stage 2 22 628 asercji PASS z ASan/UBSan/LSan; Desktop TTF/Settings 188 912 sprawdzeń PASS z ASan/UBSan (istniejąca receptura ma `detect_leaks=0`); BSF2 kernel ABI/BMP 41 018 PASS z sanitizerami; PSF/bootstrap 25 188 102 i 25 187 747 kontroli PASS (wariant normalny i diagnostyczny, ASan/UBSan). Parser testuje BOM, LF/CRLF, Unicode, pusty, brak, błąd odczytu, nadmiar i niepoprawne UTF-8. Nie są to pomiary pamięci natywnego GUI.

QEMU Live: rzeczywisty wybór kategorii Testerzy, pusty stan i polski tekst PASS. Zrzuty: `dowody-testerzy-2026-12-12/testerzy-empty.png` i `testerzy-small.png` (okno 800×480). Wybrane Testerzy zachowuje akcent; obecny pasek przewijania jest widoczny. Nie wykonywano instalacji na dysku.

## Macierz odbioru

| Wymaganie | Stan | Dowód lub ograniczenie |
|---|---|---|
| Siedem pozycji i niezależne modele | PASS | Test hostowy kolejności i QEMU pustego stanu |
| Parser, UTF-8, BOM, granice i wielokrotne odświeżanie | PASS | Test hostowy, wspólna implementacja parsera |
| Zmieniony plik, błędy i wielokrotny Refresh w natywnym OS | NOT RUN | Brak osobnego natywnego fixture z danymi |
| Populowany Testerzy i zrzut | PASS | Osobny obraz diagnostyczny, dwa syntetyczne wpisy; zrzut poniżej |
| Dane produkcyjne bez syntetycznej fixture | PASS | Aktualny plik użytkownika spakowano bez zmian; fixture jest w osobnym obrazie |
| Live resource i pusty interfejs | PASS | Natywny zrzut QEMU |
| BSP2 i wdrożenie przez instalator | PARTIAL | Zmiana planu i katalogu; świeżej instalacji nie uruchomiono |
| Zachowanie danych przy normalnym starcie zainstalowanego systemu | PARTIAL | Warunek w kodzie; brak natywnego restartu z danymi |
| BMP: brak w linku, symbolach i zawartości obrazu | PASS | Listing, polecenie linkera, symbole i wyszukiwanie pełnych bajtów |
| BMP: brak automatycznego tworzenia Live/instalator | PARTIAL | Usunięto kod planu i moduły; brak osobnego odczytu BSP2 po instalacji |
| Dekodowanie BMP | PASS | Regresja hostowa ABI i fixture |
| Małe okno i siedem pozycji | PASS | QEMU 800×480 i test hostowy |
| Skale 100/125/150/175/200, motywy, min/max/restore | PARTIAL | Część geometrii hostowo; pełna macierz natywna NOT RUN |
| Sprzęt fizyczny | NOT RUN | Poza tą próbą |

Pełny `git diff --check` zgłasza istniejący przed zadaniem pusty wiersz na końcu `dane/programisci/programisci.txt`; ten plik użytkownika pozostawiono. `git diff --check -- . ':!dane/programisci/programisci.txt'` PASS. Bez commit, push, merge, nowej gałęzi ani worktree.

Stan końcowy `git status --short` (pliki dowodowe objęte lokalnymi regułami ignorowania są obecne na dysku):

```text
 M Makefile
 M dane/programisci/programisci.txt
 M jadro/fs/psf_bootstrap.h
 M jadro/rdzen/kernel.cpp
 M narzedzia/package_desktop_images.py
 M narzedzia/package_support.py
 D obrazy/test.bmp
 D obrazy/test1.bmp
 M programy/ustawienia/developers_ui.h
 M programy/ustawienia/layout.h
 M programy/ustawienia/ustawienia.cpp
 M testy/test_bsf2_kernel_abi.cpp
 M testy/test_desktop_ttf.cpp
 M testy/test_developers_data.cpp
?? dane/testerzy/
?? docs/ustawienia/raport-testerzy-i-usuniecie-bmp.md
?? testy/fixtures/desktop_bmp/
?? testy/test_testerzy_qemu.py
```

## Uzupełnienie po wznowieniu — 13 grudnia 2026

Źródłowy plik `dane/testerzy/testerzy.txt` zmienił się po poprzednim przebiegu: ma 44 B i zawiera dane użytkownika. Zachowano je bez zmian. Poprzednie stwierdzenia o pustym pliku i rozmiarach odnoszą się do obrazu z 12 grudnia. Nie przypisujemy pochodzenia wpisów użytkownika testom syntetycznym.

Utworzono osobny diagnostyczny kernel i ISO z dwiema syntetycznymi nazwami, z BOM i CRLF, bez zmiany pliku źródłowego. Natywne QEMU pokazało oba wpisy we właściwej kolejności, polskie znaki i wybraną kategorię. Zrzuty: [wypełniona strona](dowody-testerzy-2026-12-12/testerzy-populated.png), [małe okno](dowody-testerzy-2026-12-12/testerzy-populated-small.png). Próba potwierdza wyświetlanie; nie sprawdza modyfikacji pliku podczas działania ani odświeżania.

Zbudowano `make -j1 iso` w nowym katalogu `.stage2b-build/testerzy-aktualne/`, używając istniejących obiektów: PASS, wraz z weryfikacją BSF i metadanych. Plik wyodrębniony z ISO jest bajtowo identyczny z aktualną listą; jej bajty są również w jądrze. Faktyczna zawartość obu oryginalnych BMP nie występuje w nowym ISO ani publicznym jądrze, a lista plików ISO nie zawiera tych nazw. Nowe ISO ma 50 618 368 B, publiczne jądro 9 340 032 B. Względem historycznego obrazu sprzed zmian (52 725 760 i 9 344 000 B) różnice wynoszą odpowiednio −2 107 392 i −3 968 B; obejmują także inne zmiany, w tym aktualizację danych, więc nie są izolowanym pomiarem BMP.

Ograniczenia z macierzy pozostają aktualne poza wypełnioną stroną: odświeżanie zmodyfikowanego pliku i pełna natywna macierz skal nie były testowane. Świeżej instalacji w tym zadaniu nie wykonano; wcześniejsze timeouty instalacji są udokumentowane oddzielnie i nie dowodzą wyniku dla tego obrazu. Stan gałęzi i plików pozostaje jak wyżej; `git diff --check -- . ':!dane/programisci/programisci.txt'` PASS, pełny diff nadal zgłasza zastany pusty wiersz użytkownika. Bez commit i push.

## Uzupełnienie: ukierunkowana akceptacja natywna — 13 grudnia 2026

Poprzednią wersję raportu zachowano w `dowody-testerzy-2026-12-12/raport-przed-akceptacja.md`. Wyniki poniżej uzupełniają starszą macierz; nie zastępują wcześniejszych wyników hostowych ani nie stanowią testu instalacji. Wykorzystano istniejące produkcyjne ISO `.stage2b-build/testerzy-aktualne/BursztynOS.iso` oraz wcześniejsze diagnostyczne ISO. Dla binarnych przypadków błędnych wykonano osobne diagnostyczne jądro i ISO `.stage2b-build/testerzy-runtime-fixture/`, GCC/G++ 13, `make -j1`; tylko jego kod czasowo zmienia plik w Live. Produkcyjnego ISO nie przebudowywano z tym kodem ani syntetycznymi nazwami. Dane początkowe w repozytorium pozostawiono bez zmian: lista testerów ma 44 B i nie jest pusta. Są to zastane wpisy; nie zweryfikowano, czy wszystkie są rzeczywistymi nazwiskami dostarczonymi przez właściciela. Nie usuwano ich ani nie dodawano syntetycznych wpisów do produkcji.

| Kontrola | Wynik | Dowód i zakres |
|---|---|---|
| Polski Unicode, wiele imion, nazwiska z łącznikiem, kolejność | PASS | Natywny Live, osobne fixture BOM/CRLF, trzy wpisy; [zrzut](dowody-testerzy-2026-12-12/akceptacja-natywna/testerzy-fixture-0.png) |
| Zmieniony plik i Odśwież | PASS | Zmiana przez fixture, a osobno zwykły zapis z powłoki; dane przed kliknięciem pozostają stare, po kliknięciu pojawiają się nowe. [Zrzut](dowody-testerzy-2026-12-12/akceptacja-natywna/refreshed.png) |
| Niezależność Programistów i Testerów | PASS | Modele obserwowane osobno we wszystkich fazach fixture; przełączanie stron po zapisie i odświeżeniu |
| Pusty, brak, błędny UTF-8 i 65 537 B | PASS | Natywny Live, kolejne fazy; [pusty](dowody-testerzy-2026-12-12/akceptacja-natywna/testerzy-fixture-2.png), [błąd braku](dowody-testerzy-2026-12-12/akceptacja-natywna/testerzy-fixture-3.png), [błędne UTF-8](dowody-testerzy-2026-12-12/akceptacja-natywna/testerzy-fixture-4.png), [zbyt duży](dowody-testerzy-2026-12-12/akceptacja-natywna/testerzy-fixture-5.png) |
| Powtarzanie odświeżenia i pamięć | PASS z ograniczeniem pomiaru | Po 30 kliknięć przy danych i przy błędzie: za każdym razem 456 120 wolnych ramek; osobny test zwykłego zapisu: 20 kliknięć, 455 162 przed i po. Brak duplikatów. Wcześniejsza próba po 10 kliknięciach odnotowała spadek o 258 ramek; pomiar obejmuje cały system i nie pozwala ustalić przyczyny. Dalsze serie były stabilne; to nie dowód zachowania przy dowolnie długim czasie. |
| Wszystkie kategorie i skale 100/125/150/175/200 | PASS dla zmaksymalizowanego okna | Natywne wybieranie siedmiu kategorii w każdej skali, minimalizacja i odtworzenie tego samego PID; przewijanie poziome przy 175 i 200%. [200%](dowody-testerzy-2026-12-12/akceptacja-natywna/200-testerzy.png) |
| Małe okna, przewijanie i motywy | PARTIAL | Poprzednio natywnie 800×480 przy 100%; przy 200% zmaksymalizowany obszar 1280×640 wymaga przewijania. Osobno zmiana motywu przy 100% zachowała dane Testerów: [zrzut](dowody-testerzy-2026-12-12/akceptacja-natywna/testerzy-theme.png). Nie wykonano pełnej macierzy ręcznie zmniejszonych okien i zmian motywu dla każdej skali. |
| Brak BMP w Live | PASS dla dawnej lokalizacji bootstrapu | Na produkcyjnym ISO powłoka wykonała `pliki /uzytkownicy/Pulpit`: katalog pusty; [zrzut](dowody-testerzy-2026-12-12/akceptacja-natywna/live-pulpit.png). To autoryzowany odczyt w systemie, uzupełniający wcześniejsze badanie plików ISO, symboli i pełnych sekwencji bajtów. |
| Instalator, instalacja i restart zainstalowanego systemu | NOT RUN | Nie powtarzano kampanii instalacyjnych z powodu wcześniej udokumentowanych timeoutów; wynik Live nie dowodzi zachowania instalatora. |

Pierwszy automat używał nieaktualnego offsetu `DevelopersPage.reload` i klikał podpis; tę próbę zachowano, a wyniku jej kliknięć nie zaliczono. Offset wygenerowano ponownie z aktualnych nagłówków (2096); właściwa próba i wynik są w `akceptacja-natywna/results.json`, poprzedni pomiar w `pomiar-wstepny-results.json`. Osobna próba usunięcia z powłoki trafiła do okna bez fokusu: zachowano jej wynik, nie zaliczając jej jako testu usunięcia. Poprawne wyniki braku i pustego pliku pochodzą z fixture. Dane, zrzuty i wyniki DPI oraz Live są w `dowody-testerzy-2026-12-12/akceptacja-natywna/`; skrypty testowe w `testy/test_testerzy_{dpi,fixtures,runtime,live_bmp}_qemu.py`. Fixture dekodera pozostają w faktycznym katalogu `testy/fixtures/desktop_bmp/`.

SHA-256 obu list na początku i końcu: programiści `855e883d1bda3b7a33ceed9355318780f2c617fde6cde5ac3445d19620950cb9`, testerzy `7d55aea90f405077e5edf8ed926d60ced5e3fd293807e6463218e0743feb7741`. `git diff --check` dla zmian z pominięciem zastanej listy programistów PASS; jej końcowy pusty wiersz zachowano. Gałąź nadal `feature/ustawienia`, bez commit, push lub instalacji.
