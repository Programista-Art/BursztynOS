# Etap 2 Ustawień — implementacja i weryfikacja, 10.12.2026

**Status całego zadania: PARTIAL.** Funkcjonalności etapu 2 zaimplementowano i zweryfikowano na hoście oraz w działającym Bursztyn OS. Wygaszanie, oba sposoby wybudzenia, zapis i odtworzenie polityki po zimnym starcie BSP2/AHCI mają dowody wykonawcze. Pełnego odbioru bez zastrzeżeń nie ogłaszam: instalacja VirtIO zakończyła się timeoutem, a test instalacji AHCI wykrył niespójne logi postępu mimo zakończenia i weryfikacji instalacji. Błędu zapisu nie wymuszono w natywnym QEMU; jego ścieżka UI/IPC przeszła test hostowy.

## Punkt wyjścia i zakres

Gałąź `feature/ustawienia`, HEAD bazowy i końcowy `0fbc4ce828114b0857315ad2df778e5b7359305d`. Początkowe drzewo robocze było czyste. Zachowano implementację z commitu `0fbc4ce`, poprzednie raporty, listę programistów i artefakty migracji BRB. Nie tworzono gałęzi, repozytoriów ani worktree; nie wykonano commitów, push ani merge.

GCC/G++: Ubuntu 13.3.0. Budowy wykonywano sekwencyjnie z `make -j1 CXX=g++-13 CC=gcc-13`. Początkowo host miał 17 962 MiB RAM, 16 587 MiB dostępnej pamięci i 7,6 GiB wolnego dysku. Przed ciężkimi operacjami sprawdzano RAM i dysk; nie uruchamiano równocześnie ciężkiej kompilacji i QEMU. Końcowy odczyt zasobów zapisano w [dowody-etap2-implementacja-2026-12-10/pomiary-i-git.json](dowody-etap2-implementacja-2026-12-10/pomiary-i-git.json). W obserwowanych odczytach swap nie był używany.

## Implementacja i decyzje

1. **Bezczynność i wygaszanie:** znacznik czasu pochodzi ze wspólnej zaufanej ścieżki fizycznej klawiatury, ruchu/przycisków myszy oraz koła. Używany jest istniejący zegar monotoniczny HPET. IRQ zapisuje jedynie znacznik; operacje ekranu wykonuje istniejąca pętla PID 0 pod blokadą ekranu. Nie dodano procesu ani drugiego mechanizmu odbierającego wejście.
2. **Polityka:** źródłem jest istniejący `/uzytkownicy/domyslny/Ustawienia/ustawienia/wygaszanie`. Odbiorca działa bez aplikacji Ustawienia. Odczyt następuje po gotowości pulpitu i po sygnale istniejącej ścieżki powiadamiania o zmianach pliku. Zmiana rozpoczyna nowy okres bezczynności. Obsługiwane wartości to 0/60/300/600/1800 sekund. Parser dopuszcza do czterech cyfr i znane progi; brak pliku, błąd lub niepoprawne dane wyłączają automatykę. Potwierdzenie prawidłowego zapisu progu obejmuje `psf_flush_cache()`.
3. **Prezentacja:** wygaszanie jest programowym czarnym obrazem z ukrytym kursorem, bez dodatkowego pełnego bufora sceny. Normalna prezentacja jest wstrzymana; aktualna scena pozostaje w istniejącym backbufferze. Wejście przywraca scenę i kursor. Obsłużono zmianę generacji framebufferu. Nie wdrażano sprzętowego DPMS ani suspend/resume. Monitor wymaga działającego HPET.
4. **Powiadomienia:** istniejący protokół `UslugaUi` otrzymał endpoint i walidację, a BWS IPC przekazuje żądanie do istniejącej kolejki zasobnika. WM jest brokerem pulpitu i korzysta z istniejącego `MenedzerPowiadomien`/`Powiadomienie`. Nie dodano drugiej kolejki powiadomień ani nowej usługi. Przyjęcie żądania budzi WM; timeout animacji jest potrzebny podczas aktywnego toastu/dymka, normalna pętla pozostaje zdarzeniowa.
5. **Powierzchnie:** ten sam mechanizm popupów otrzymał osobny slot wizualny. Interaktywny popup innej aplikacji może współistnieć z toastem. Autoryzacja powierzchni bez wejścia pozostaje ograniczona do uprawnionego WM. Toast nie przejmuje klawiatury/myszy, znika automatycznie i nie pokazuje nieczynnego przycisku zamykania. Geometria i motyw są aktualizowane istniejącymi kontrolkami.
6. **Ustawienia:** zapis energii, odmowa zapisu i przywrócenie domyślnych wysyłają różne polskie komunikaty. Usunięto liniowy status zapisu energii; zapisy motywów i czcionek także używają brokera. Przywracanie domyślnej czcionki stosuje i zapisuje wartości. Pozostawiono potrzebne komunikaty podglądu motywu i diagnostyki importu.
7. **Sen:** kontrolka jest wyłączona, pokazuje „Nigdy” i wyjaśnienie: „Usypianie jest niedostępne: system nie obsługuje bezpiecznego uśpienia i wznowienia.” Nie wykonywano prób ACPI suspend. Stary klucz `usypianie` nie jest wykonywany ani modyfikowany przez nowy zapis energii.
8. **Układ:** zachowano wspólny odstęp treści 18 jednostek logicznych, usunięto kolidujące ramki paneli, puste wiersze sprzętu nie zajmują miejsca, opisy energii zawijają się, etykiety są wyśrodkowane względem pól. Czcionki dostały przewijany widok. Wyróżnienie kategorii przetrwa aktualizację motywu. „Regular/Bold” zastąpiono „Zwykła/Pogrubiona”; wielojęzyczne próbki czcionek pozostawiono jako materiał podglądu.
9. **Programiści:** wykorzystano istniejącą stronę, parser i tabelę. Zweryfikowano jej odświeżanie w live oraz po instalacji, a także fizyczny plik w BSP2: 0 B, SHA-256 `e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855`. Nie dodano fikcyjnych nazwisk.

## Bezpieczeństwo i własność

Nowy odbiorca IPC kontroluje prawa GUI, wersję, rozmiar, nagłówek, rodzaj operacji, typ, termin 1000–10000 ms, NUL w ograniczonych polach oraz brak SHM/flag/rezerw. Całe dane są kopiowane istniejącymi funkcjami walidacji BWS. Nadawca jest ustalany z procesu przez jądro. Nagłówek toastu aplikacji ma postać „Aplikacja: …”; tytuł dostarczony przez aplikację nie zmienia źródła na System. Poziom błędu aplikacji mapuje się na istniejące ostrzeżenie, zachowując systemowy charakter alarmów jądra.

Zachowano limity kolejki: 16 wpisów, 4 na aplikację/PID i 3 zgłoszenia na 30 s. Limity mogą powodować pominięcie toastu przy częstych zapisach. Czas toastu mieści się w górnych bitach istniejącego pola flag; rozmiary struktur ABI pozostają bez zmian. Tekst jest oczyszczany istniejącym filtrem UTF-8. Nie jest wykonywany.

Nowa powierzchnia ma istniejące limity wymiarów/alokacji, właściciela PID i generację okna. Jest zwalniana przy zamknięciu, minimalizacji właściciela i zmianie ekranu. Regresje obejmują tło, generacje i odmowy cudzych operacji. Nie zmieniano poziomów PZB, manifestów praw, BZL, Ring 3, ASLR, NX, fizycznego W^X, SMEP, SMAP ani ochrony stosu. Nie wyłączano walidacji BWS lub sanitizerów. Nie jest to nowy pełny audyt wszystkich tych podsystemów.

## Kompilacja

Wykonano kompilacje integracyjne obiektów grafiki, BWS, aplikacji i WM, następnie `make -j1 CXX=g++-13 CC=gcc-13 iso`. Ostatnia budowa produkcyjnych zmian i generatora instalatora: [dowody-etap2-implementacja-2026-12-10/logi/iso-nadawca.log](dowody-etap2-implementacja-2026-12-10/logi/iso-nadawca.log), kod zakończenia 0. ISO przeszło kontrole Multiboot2, BSF, metadanych wydania i zgodności zasobów.

Zachowano logi wcześniejszych nieudanych kompilacji. Poprawiono brak widoczności funkcji logującej WM i stare typy/odwołania do panelu po dodaniu `FontViewport`. Logi zawierają również ostrzeżenia istniejących aplikacji oraz ostrzeżenia `offsetof` w generatorach obserwatorów; budowa nie była wolna od ostrzeżeń.

## Testy hostowe — końcowe wyniki

| Test | Wynik / zakres |
|---|---|
| `test-settings-stage2-host` | PASS, 2056 asercji; ASan/UBSan/LSan; parser/terminy, zapisy i odmowa, domyślne, limity, IPC, ochrona źródła toastu |
| `test-compositor-cursor` | PASS: 8 708 969 lifecycle/scene, 98 492 przywracania tła, 3089 autoryzacji BWS 56, 86 cyklu paska |
| `test-zasobnik-host` | PASS, 1468 sprawdzeń; ASan/UBSan/LSan |
| `test-usluga-ui-protokol-host` | PASS, liczba asercji nieraportowana |
| `test-settings-themes-power-host` | PASS, 2734 sprawdzenia |
| `test-developers-data-host` | PASS, w tym 1000 przeładowań; ASan/UBSan, wykrywanie wycieków włączone przez środowisko przebiegu |
| `test-ustawienia-aplikacji-host` | PASS, 48 sprawdzeń, 0 błędów |
| `test-gui-text-input-host` | PASS, 7293 sprawdzenia |
| `test-input-coexistence-host` | PASS, 15 wariantów i 12 porównań zgodności efektów, także powiadomień; ASan/UBSan/LSan |
| `test-desktop-ttf-host` | PASS, 188 608 sprawdzeń, w tym 975 PNG/BSF; fonty 12/16/20/24 i skale 100/125/150/200% |

Logi: [dowody-etap2-implementacja-2026-12-10/logi/regresje-koncowe.log](dowody-etap2-implementacja-2026-12-10/logi/regresje-koncowe.log), [dowody-etap2-implementacja-2026-12-10/logi/regresje-input-uklad.log](dowody-etap2-implementacja-2026-12-10/logi/regresje-input-uklad.log), [dowody-etap2-implementacja-2026-12-10/logi/regresje-uklad-2.log](dowody-etap2-implementacja-2026-12-10/logi/regresje-uklad-2.log). Cele GUI zgodnie z istniejącymi recepturami mają `detect_leaks=0`; wynik LSan parsera, etapu 2, zasobnika i wejścia nie jest pomiarem wycieków całego natywnego GUI.

Nieudane próby zachowano: stara asercja liniowego statusu motywu została zastąpiona kontrolą rzeczywistego IPC; brakująca atrapa powiadomień uniemożliwiała linkowanie xHCI; wspólny transport kolidował z lokalną atrapą IPC testu układu; asercje rodzica strony czcionek wymagały aktualizacji do widoku przewijanego. Kontrole geometrii zachowano i rozszerzono o zasięg przewijania. Błąd kodu monitora gotowości opisano niżej. Testów mutacyjnych nie wykonywano.

Test wejścia początkowo nadpisał robocze, śledzone pliki `.pointingtest/.../parity/*.txt`. Nowe wyniki skopiowano do `dowody-etap2-implementacja-2026-12-10/host-input-parity/`, a wszystkie 16 historycznych plików przywrócono bajtowo z niezmienionego HEAD. Bieżących wariantów jest 15; starszy `boot-baseline.txt` jest osobno w `history/`. Kolejne uruchomienia narzędzia tworzą unikatowy katalog `parity-runs/<UUID>`.

## QEMU i BSP2 — fakty wykonawcze

Użyto TCG, CPU `max`, 2 GiB RAM, rzeczywistego wejścia HID, natywnych aplikacji oraz obserwacji pamięci wyłącznie do odczytu. Próg 60 s nie był testowo skracany. Ciężkie scenariusze wykonywano pojedynczo.

| Scenariusz | Wynik / dowód |
|---|---|
| Sześć kategorii, polskie napisy, maksymalizacja | PASS, zrzuty `qemu/live-final/` |
| Wdrożony pusty plik programistów i Odśwież | PASS w live, BSP2/AHCI i po zimnym starcie |
| Wyłączony sen i opis | PASS: stan kontrolki oraz obraz |
| Zapis 60 s od razu trafia do polityki systemowej | PASS live i zainstalowany system |
| Toast i rozwinięta lista równocześnie | PASS live i BSP2; bez przejmowania wejścia przez toast |
| Zamknięcie Ustawień, następnie wygaszenie | PASS: zrzut ma wszystkie piksele RGB równe zero |
| Wybudzenie klawiaturą oraz myszą | PASS, dwa rzeczywiste okresy bezczynności |
| Przywrócenie domyślnych / Nigdy | PASS, polityka 0 i osobny toast; obserwacja 65 s bez ponownego wygaszenia |
| Rzeczywiste zmniejszenie i sześć kategorii | PASS, okno 850 × 500 w (100,100), `qemu/layout-2/results.json` |
| Fizyczne dane BSP2 | PASS, plik programistów 0 B, aplikacja identyczna z ISO, nienaruszony dysk kontrolny |
| Zapis i zimny start z samego AHCI, bez ISO | PASS, plik zawiera `60`, po nowym uruchomieniu monitor ma próg 60 |
| Natywna wymuszona odmowa zapisu | NOT RUN; odrębnie PASS test hostowy odmowy i treści żądania |
| Instalacja VirtIO | FAIL: timeout odczytu ESP, opis poniżej |
| Pełny test instalatora AHCI | PARTIAL: kernel COMPLETE i pliki zweryfikowane, kontrola logów postępu FAIL |

W pierwszym uruchomieniu monitor czekał na flagę animacji powitalnej, która nie jest ustawiana przy starcie bez animacji. Poprawiono warunek na istniejący zaufany rygiel gotowości pulpitu. Kolejne pełne testy wykazały działające wygaszanie i wybudzanie.

Inne nieudane próby dotyczyły automatyzacji: proces jednego scenariusza zakończył się sygnałem 143 przed końcem; próba odłączenia procesu nie utworzyła sesji gościa; użycie rogu poza zaokrąglonym kształtem okna nie inicjowało resize; współrzędne kontrolek były lokalne względem okna. Poprawiono wybór prostych krawędzi i translację o położenie okna. Pełny scenariusz `live-final` przeszedł funkcje energii, lecz zakończył się starym błędem automatu resize; osobny poprawiony `layout-2` przeszedł wszystkie kategorie. Nie przedstawiam pierwszego scenariusza jako testu zakończonego kodem 0.

Próba instalatora najpierw zatrzymała się na niespójnej obserwacji inicjalizowanej sterty GUI, przed zapisem dysku. Obserwator otrzymał zatrzymanie/wznowienie spójnej migawki i ponawianie. Druga próba VirtIO dotarła do ESP: `op=read lba=8388601 sectors=1 elapsed_ms=5029 limit_ms=5000`. Przyczyna timeoutu poniżej tej warstwy nie została ustalona; nie wykonano porównania z przebudowanym bazowym commitem. Nie zmieniano limitu ani sterownika.

Instalacja AHCI zakończyła w jądrze weryfikację 126 plików, 21 333 034 B, 421 segmentów. Zestaw testowy mimo tego zwrócił błąd, ponieważ surowe logi zawierają sekwencję 90 → 75 przy przejściu do GALLERY. Źródło: ręczny `klog_serial("[INSTALL] progress=75 stage=GALLERY")` w `jadro/gui/instalator.cpp`; właściwa zmienna postępu korzysta z monotonicznego `instalator_postep_nowy`. To niespójność logowania względem kontrolera testu; nie wykazano cofnięcia samego paska GUI. Asercji nie usuwano. Podczas instalacji pojawiały się też odmowy PZB zapisu układu pulpitu WM; nie obchodzono ich przez zwiększenie uprawnień.

Obraz użyty do rzeczywistego uruchomienia: `.bsf-test/installed-sec-gpqm8alz/target.img`. Odrębny odczyt po zakończeniu QEMU potwierdził pliki i niezmieniony dysk kontrolny; dopiero potem wykonano uruchomienie, zapis i zimny start. Wyniki: [dowody-etap2-implementacja-2026-12-10/instalacja-weryfikacja.json](dowody-etap2-implementacja-2026-12-10/instalacja-weryfikacja.json), [dowody-etap2-implementacja-2026-12-10/zapis-polityki-bsp2.json](dowody-etap2-implementacja-2026-12-10/zapis-polityki-bsp2.json), [dowody-etap2-implementacja-2026-12-10/qemu/installed-save/results.json](dowody-etap2-implementacja-2026-12-10/qemu/installed-save/results.json), [dowody-etap2-implementacja-2026-12-10/qemu/installed-restart/results.json](dowody-etap2-implementacja-2026-12-10/qemu/installed-restart/results.json). Zrzuty/logi instalacji oraz prób nieudanych są w katalogach `instalator-*` dowodów. Obrazy są nowymi plikami testowymi; nie podłączano dysków użytkownika.

Wybrane rzeczywiste zrzuty:

- [Zapis i toast na BSP2](dowody-etap2-implementacja-2026-12-10/qemu/installed-save/toast-and-dropdown.png)
- [Czarny ekran po wyjściu z Ustawień](dowody-etap2-implementacja-2026-12-10/qemu/live-final/blank-without-settings.png)
- [Wybudzenie klawiaturą](dowody-etap2-implementacja-2026-12-10/qemu/live-final/keyboard-wake.png)
- [Wybudzenie myszą](dowody-etap2-implementacja-2026-12-10/qemu/live-final/mouse-wake.png)
- [Domyślne i toast](dowody-etap2-implementacja-2026-12-10/qemu/live-final/defaults-toast.png)
- [Czcionki po resize](dowody-etap2-implementacja-2026-12-10/qemu/layout-2/resized-czcionki.png)
- [Programiści po resize](dowody-etap2-implementacja-2026-12-10/qemu/layout-2/resized-programisci.png)
- [Zimny start BSP2](dowody-etap2-implementacja-2026-12-10/qemu/installed-restart/installed-persistence.png)

## Rozmiary i granice pomiarów

| Artefakt | Bajty |
|---|---:|
| `BursztynOS.iso` | 52 707 328 |
| `system_operacyjny.bin` | 14 373 384 |
| `isodir/boot/system_operacyjny.bin` | 9 344 000 |
| `ustawienia.bin` | 381 024 |
| `menedzer_okien.bin` | 610 040 |

Lokalne jądro zawiera symbole; publiczny plik w ISO jest osobnym artefaktem. SHA-256 ISO: `af67ab798b4bc01f0db51d8f0cfda9b57153cc2a4a670d7399abb312dca07c2d`. Sumy wszystkich powyższych plików i źródeł są w `logi/artefakty-koncowe.sha256`, `logi/zrodla.sha256` oraz `pomiary-i-git.json`.

Względem 379 800 B podanych w poprzednim raporcie aplikacja ma +1224 B; to porównanie do historycznego wyniku, nie do ponownej budowy bazowej w tym przebiegu. Zmierzony kernelowy bufor jednego toastu w działającym zainstalowanym systemie miał **94 224 B**. Nie mierzono pełnego kosztu RAM systemu ani całej sterty WM. Wygaszanie nie alokuje dodatkowego framebufferu. Parser programistów raportuje model 41 240 B i tymczasowe dane do 106 776 B; są to rozmiary struktur testu, nie natywny RSS.

## Tabela wymagań i pozostałe ograniczenia

| Wymaganie etapu 2 | Status |
|---|---|
| Zaufane wejście i monotoniczna bezczynność | PASS |
| Samodzielne wygaszanie, klawiatura i mysz | PASS w QEMU VirtIO-GPU |
| Natychmiastowa zmiana i trwałość konfiguracji | PASS, live oraz zimny start BSP2/AHCI |
| Broker BursztynUI przez istniejący IPC/kolejkę | PASS |
| Toast sukcesu i domyślnych | PASS host + natywny system |
| Toast odmowy zapisu | PARTIAL: host PASS, wymuszenie natywne NOT RUN |
| Usunięty liniowy komunikat zapisu | PASS |
| Wyłączony niebezpieczny sen i polski opis | PASS; pełne ACPI poza zakresem |
| Lokalizacja, odstępy, wyróżnienie i resize | PASS w zweryfikowanych scenariuszach; DPI 100–200% na hoście, natywnie 100% |
| Programiści i wdrożony plik w systemie | PASS live i BSP2, także odczyt fizyczny |
| ISO GCC 13 i natywne testy QEMU | PASS dla budowy i scenariuszy Ustawień; odbiór instalacji ogółem PARTIAL |
| Regresje i skupione testy nowych funkcji | PASS po opisanych poprawkach atrap i oczekiwań układu |
| Zachowanie prac, gałęzi i zabezpieczeń | PASS w zakresie diffu, testów i wykonanych scenariuszy |

Nierozwiązane: timeout VirtIO-BLK podczas instalacji oraz niespójne logi postępu instalatora. Niezweryfikowane: wymuszony błąd zapisu w natywnym GUI, pełna macierz fontów/DPI w QEMU, sprzęt fizyczny, sprzętowy DPMS i zachowanie bez HPET. Live używa RAM i nie zapewnia trwałości po zimnym starcie; trwałość sprawdzono na BSP2. Testy hostowe i kompilacja nie są traktowane jako zamiennik opisanych dowodów natywnych.

Zalecany następny krok: osobno zdiagnozować odczyt ESP VirtIO z zachowaniem limitów i porównaniem bazowego commitu; ujednolicić ręczne logi postępu z monotonicznym stanem instalatora; wymusić odmowę zapisu na prywatnym obrazie i rozszerzyć natywną macierz DPI. Nie jest potrzebna kolejna faza samej dokumentacji.

## Pliki i stan końcowy Git

27 zmienionych plików źródeł/narzędzi/testów, 6 nowych plików źródłowych, 0 usuniętych. Osobno nowy raport i katalog dowodów; część logów jest pomijana przez ogólne reguły Git. Historyczne raporty pozostają bez zmian.

| Plik | Rodzaj | Cel |
|---|---|---|
| `Makefile` | zmiana | Cele testu etapu 2 i generatora metadanych obserwatora. |
| `bursztyn_ui/popup.h` | zmiana | Wstrzykiwany rejestrator istniejącej powierzchni popup, także przy zamykaniu. |
| `bursztyn_ui/powiadomienie.h` | zmiana | Przeliczanie geometrii toastów i tryb bez ręcznego zamykania. |
| `bursztyn_ui/usluga_ui_protokol.h` | zmiana | Stały endpoint istniejącego IPC i walidacja żądania powiadomienia. |
| `jadro/bws/bws_nowoczesne.cpp` | zmiana | Most IPC do kolejki zasobnika oraz budzenie uprawnionego WM. |
| `jadro/bws/powiadomienia.h` | zmiana | Ograniczony czas toastu w istniejącym wpisie kolejki. |
| `jadro/bws/syscalls.cpp` | zmiana | Sygnał zmiany klucza energii i kontrola utrwalenia BSP2 przed sukcesem zapisu. |
| `jadro/bws/zasobnik_api.h` | zmiana | Dokumentacja rozszerzenia znaczenia bitów flag; rozmiary ABI zachowane. |
| `jadro/gui/skladacz_obrazu.cpp` | zmiana | Drugi slot tego samego mechanizmu popupów dla powierzchni wizualnej; składanie i sprzątanie. |
| `jadro/rdzen/kernel.cpp` | zmiana | Wywołanie monitora w istniejącej pętli PID 0 po zaufanym potwierdzeniu pulpitu. |
| `narzedzia/bsf_installer_observer.cpp` | zmiana | Metadane wyboru dysku testowego po pojemności. |
| `narzedzia/desktop_qemu_lib.py` | zmiana | Rozruch testu z samego prywatnego dysku, VirtIO lub AHCI. |
| `narzedzia/instalator/qemu_install.py` | zmiana | Spójna obserwacja sterty, dobór prywatnego dysku i opcjonalne AHCI w teście. |
| `narzedzia/install_private_image.py` | zmiana | Opcja backendu nowego prywatnego obrazu testowego. |
| `programy/menedzer_okien/menedzer_okien.cpp` | zmiana | Broker toastów pulpitu, tożsamość nadawcy, animacja, geometria i motyw. |
| `programy/ustawienia/layout.h` | zmiana | Przewijany widok czcionek i zachowanie wyróżnienia aktywnej kategorii. |
| `programy/ustawienia/power_ui.h` | zmiana | Zapisy/toasty, wyłączony sen, usunięty status liniowy, układ i zawijanie. |
| `programy/ustawienia/system_ui.h` | zmiana | Usunięcie ramki kolidującej z odstępem treści. |
| `programy/ustawienia/themes_ui.h` | zmiana | Systemowy toast zapisu motywu zamiast liniowego komunikatu zapisu. |
| `programy/ustawienia/ustawienia.cpp` | zmiana | Integracja widoku czcionek, zapisu i domyślnych wartości; polskie nazwy odmian. |
| `sterowniki/grafika/grafika.cpp` | zmiana | Znaczniki zaufanego wejścia, wygaszanie prezentacji i odtwarzanie obrazu/kursora. |
| `testy/bursztyn_ui_host_fixture.h` | zmiana | Wspólny transport IPC do istniejącego haka BWS testu. |
| `testy/pointing_host_stubs.h` | zmiana | Brakująca atrapa powiadomień xHCI z kontrolą argumentów i rejestrem zdarzeń. |
| `testy/test_compositor_cursor.cpp` | zmiana | Współistnienie popupu i toastu, własność, generacje oraz przywracanie tła. |
| `testy/test_desktop_ttf.cpp` | zmiana | Geometria nowego widoku przewijanego, zachowane kontrole układu, wspólne IPC. |
| `testy/test_input_diagnostic_parity.py` | zmiana | Porównywanie powiadomień oraz oddzielny katalog każdego przyszłego przebiegu. |
| `testy/test_settings_themes_power.cpp` | zmiana | Kontrola żądania toastu zamiast oczekiwania usuniętego statusu. |
| `jadro/gui/bezczynnosc.h` | nowy | Ograniczony parser, monotoniczny warunek terminu i atomowy znacznik wejścia/zmiany pliku. |
| `jadro/gui/zasobnik_toast.h` | nowy | Tekst toastu z nagłówkiem nadawcy ustalonego przez jądro. |
| `narzedzia/ustawienia_stage2_layout.cpp` | nowy | Metadane rzeczywistych kontrolek dla obserwacji QEMU. |
| `programy/ustawienia/notifications.h` | nowy | Klient istniejącego protokołu IPC dla aplikacji Ustawienia. |
| `testy/test_settings_stage2.cpp` | nowy | Testy polityki, zapisu/odmowy/domyślnych, limitów, walidacji IPC i nadawcy. |
| `testy/test_settings_stage2_qemu.py` | nowy | Rzeczywiste wejście, obrazy, wygaszanie/wybudzanie, resize oraz zimny start BSP2. |

Gałąź `feature/ustawienia`, HEAD `0fbc4ce828114b0857315ad2df778e5b7359305d`, zmiany niezacommitowane. `git diff --check`: PASS. Nie ma zmian w śledzonych historycznych wynikach `.pointingtest`, starych raportach ani artefaktach BRB. Sumy źródeł, wyniki i obrazy pozwalają ocenić implementację bez przypisywania jej pełnego odbioru wszystkich konfiguracji sprzętu.
