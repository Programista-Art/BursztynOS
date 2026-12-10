# Etap 2 — Ustawienia: raport implementacji i weryfikacji

Nie jest to ukończona realizacja zadania. Brak weryfikacji QEMU, obrazu
instalacyjnego oraz działającej polityki zasilania i systemowych toastów.

## Stan początkowy i narzędzia

Gałąź `feature/ustawienia`, HEAD `ba62305cb9f65027736c1264fcd281fd59cd98a2`.
Brak początkowych zmian śledzonych. Zastane nieśledzone `.brb-build/`, `.stos-test/`,
`README-MIGRACJA.txt`, `SHA256SUMS-MIGRACJA-DODATKI.txt`, `docs/brb/`,
`narzedzia/brb/` pozostawiono bez zmian. Nie wykonano commitów, push, merge,
zmian gałęzi, klonów ani worktree.
GCC i G++: Ubuntu 13.3.0-6ubuntu2~24.04.1. Budowanie sekwencyjne `make -j1`.
Host raportował 17962 MiB RAM; przed pracą 16530 MiB available, podczas kontroli
16196 MiB. To pomiary hosta, nie pamięci Bursztyn OS. Wolny dysk: początkowo
8.0 GiB, później 7.9 GiB. Nie uruchamiano równolegle QEMU i kompilacji.

## Przyczyny niesprawności

**Wygaszanie:** `programy/ustawienia/power_ui.h` zapisuje klucze `wygaszanie`
i `usypianie` przez `ustawienia_zapisz`. Implementacja w
`jadro/gui/bursztyn_gui.cpp` tworzy osobne pliki pod
`/uzytkownicy/domyslny/Ustawienia/ustawienia/`, a nie opisany wcześniej w komentarzu
`/ustawienia/system.cfg`. Wyszukanie obu kluczy nie wykazało odbiorcy poza stroną
ustawień. UI odtwarza wybór, lecz nie konfiguruje monitora bezczynności,
kompozytora ani DPMS. Brak połączenia zapisu z polityką systemową jest rzeczywistą
przyczyną; sam zapis liczby nie uruchamia wygaszania. Pełny audyt wszystkich
ścieżek wejścia, zegara monotonicznego i sprzętowego DPMS pozostaje niewykonany.
Nie dodano zastępczego monitora w aplikacji ani czarnej nakładki.

**Uśpienie:** występuje ten sam brak odbiorcy konfiguracji. Ponadto
`sterowniki/platforma/acpi.h` eksportuje HPET, restart i shutdown. Implementacja
rozpoznaje `_S5`; nie udostępnia kontraktu suspend/resume. Nie znaleziono `_S3`,
FACS ani waking vector w przeszukanych katalogach platformy i architektury.
Bez przygotowania stanu CPU, urządzeń, systemu plików i bezpiecznego wznowienia
nie wolno traktować zapisu PM1 jako implementacji snu. Bezpieczne automatyczne
uśpienie jest **BLOCKED** przez brak tej infrastruktury. Nie wykonano próby
wejścia do nieobsługiwanego stanu. Nie zastąpiono snu zatrzymaniem planisty.

**Toasty:** `bursztyn_ui/powiadomienie.h` zapewnia lokalne kontrolki używane przez
`programy/kontrolki4`. `bursztyn_ui/usluga_ui_protokol.h` opisuje zalążek IPC.
Wyszukanie `PowiadomieniePokaz` wykazało deklarację i test protokołu, bez
odbiorcy produkcyjnego. Nie podłączono fikcyjnego systemowego powiadomienia.
Pozostawiono etykietę statusu; usunięto z niej mylące twierdzenie o działającym
zasilaniu. Wymaganie usunięcia etykiety pozostaje **FAIL**.

## Wprowadzone zmiany

- Usunięto przycisk i placeholder „Wygląd”. Nie zawierał unikalnych ustawień.
  Motywy zachowano. Kolejność: System, Energia, Motywy, Czcionki, Wsparcie,
  Programiści. Poprawiono indeksy stron; wybrana kategoria otrzymuje kolor akcentu.
- Wspólny `ContentInset` zwiększono do 18 logicznych pikseli; korzysta z istniejącej
  skali UI. Nie jest to pełna weryfikacja układu wszystkich kontrolek.
- Poprawiono polskie napisy na stronie energii. Ograniczono arytmetykę odczytu
  progów; przy ponownym odczycie najpierw przywracany jest wybór „Nigdy”.
  Przywracanie domyślnych korzysta z zapisu zer i jego wyniku zamiast ignorowania
  błędów usuwania plików. Dwa klucze nadal nie tworzą transakcji atomowej.
- Nowa strona Programiści używa `TabelaWirtualna` i dostawcy danych wsparcia,
  osobnego modelu oraz przycisku Odśwież. Ma wymagane tytuły i komunikaty.
  Nie łączy programistów ze sponsorami. Nie zmieniono listy nazw w kodzie.
- Uogólniono istniejący ograniczony odczyt danych do `reload_path`; API wsparcia
  zachowano. Parser BSF obsługuje UTF-8, BOM, LF/CRLF, odstępy, kolejność i
  wieloczłonowe nazwy. Limity: 64 KiB, 256 wpisów, 160 bajtów na nazwę.
  Strona odrzuca listę z niepoprawnymi wierszami i czyści stare wpisy przy błędzie.
- Dodano pusty `dane/programisci/programisci.txt`. Nie ma w nim nazw testowych.
  Zasób ma regułę bloba w Makefile, zależność pakowania ISO, kopiowanie przez
  istniejący `package_support.py`, wpis w planie katalogów `psf_bootstrap.h`
  oraz w istniejącym planie plików jądra dla live/instalacji. Nie dodano
  uprawnień, poziomu zaufania ani BWS. Rzeczywista instalacja jest NOT RUN.

## Pliki

Zmodyfikowane: `Makefile`, `jadro/fs/psf_bootstrap.h`, `jadro/rdzen/kernel.cpp`,
`narzedzia/package_support.py`, `programy/ustawienia/content_metrics.h`,
`programy/ustawienia/layout.h`, `programy/ustawienia/power_ui.h`,
`programy/ustawienia/support_data.h`, `programy/ustawienia/support_ui.h`,
`programy/ustawienia/ustawienia.cpp`, `testy/test_desktop_ttf.cpp`.
Nowe: `dane/programisci/programisci.txt`,
`programy/ustawienia/developers_ui.h`, `testy/test_developers_data.cpp`, ten raport
oraz pliki dowodowe w jego katalogu.
Zmiany jądra dotyczą wyłącznie zasobu i katalogu. Brak zmian ABI, ACPI,
planisty, izolacji Ring 3, PZB/BZL, pamięci użytkownika czy mechanizmów ochronnych.

## Weryfikacja i ograniczenia

| Wymaganie | Status | Dowód / zakres |
|---|---|---|
| Właściwa gałąź, ochrona zmian, brak commit/push/merge | PASS | Kontrola Git |
| Usunięcie Wyglądu, indeksy i kolejność | PARTIAL | Kod i kompilacja; brak QEMU |
| Zachowanie Motywów | PARTIAL | Test hosta: 2729 asercji PASS |
| System, Energia, Czcionki, Wsparcie | PARTIAL | Zachowany kod; brak pełnego testu runtime |
| Padding wszystkich stron | PARTIAL | Wspólny token 18; brak zrzutów |
| Resize, maximize, minimize, restore | NOT RUN | Brak QEMU |
| Nawigacja klawiaturą i myszą | NOT RUN | Brak testu docelowej aplikacji |
| Wybrana kategoria | PARTIAL | Kolor akcentu przy zmianie strony; zmiana motywu nieweryfikowana |
| Lokalizacja wszystkich napisów | PARTIAL | Poprawiona Energia; pełny audyt niewykonany |
| Renderowanie wszystkich polskich liter | NOT RUN | Parser sprawdzony; ekran nie |
| HiDPI i przewijanie | PARTIAL | Istniejące mechanizmy; test hosta opisany poniżej |
| Próg wygasza ekran | FAIL | Brak systemowego odbiorcy konfiguracji |
| Klawiatura i mysz resetują bezczynność | NOT RUN | Nie wdrożono polityki |
| Wybudzanie ekranu bez uszkodzenia kompozytora | NOT RUN | Nie wdrożono wygaszania |
| Nigdy wyłącza automatyczne wygaszanie | NOT RUN | Brak mechanizmu runtime |
| Zamknięcie Ustawień nie wyłącza polityki | FAIL | Polityka nie istnieje |
| Aplikacje, sieć, audio działają przy wygaszeniu | NOT RUN | Brak mechanizmu |
| DPMS / udokumentowany fallback | FAIL | Nie wdrożono |
| Konfiguracja odtwarzana po restarcie | NOT RUN | Brak testu restartu |
| Automatyczny sen po czasie | BLOCKED | Brak bezpiecznej ścieżki ACPI suspend/resume |
| Aktywność odracza sen i Nigdy go wyłącza | BLOCKED | Jak wyżej |
| Wybudzenie sprzętowe | BLOCKED | Jak wyżej |
| Spójność FS, procesów i jądra po wznowieniu | NOT RUN | Nie wykonywano snu |
| Jawne wykrywanie nieobsługiwanego snu w UI | FAIL | Informacja dopiero po zapisie; brak API capabilities |
| Natychmiastowe stosowanie progów po zapisie | FAIL | Brak interfejsu systemowego |
| Toast sukcesu i błędu w rogu pulpitu | BLOCKED | Brak działającego brokera systemowego |
| Toast przywrócenia domyślnych | BLOCKED | Jak wyżej |
| Usunięcie statusu inline | FAIL | Zachowany do czasu integracji |
| Potwierdzenie trwałości przed sukcesem | PARTIAL | Istniejący wynik zapisu; brak testu awarii nośnika |
| Rozróżnienie zapisu i zastosowania | PARTIAL | Tekst informuje o braku obsługi runtime |
| Flooding, czas życia, fokus i animacje toastów | NOT RUN | Brak integracji |
| Programiści: tytuł, podtytuł, tabela, Odśwież | PARTIAL | Kod i kompilacja |
| Nazwy UTF-8, kolejność, spacje, BOM, LF/CRLF | PASS | Test izolowanego modelu |
| Błędy, pusty, brak, oversized, malformed | PARTIAL | Test modelu PASS; komunikaty UI nieweryfikowane |
| Odświeżanie bez duplikatów | PARTIAL | 1000 odczytów modelu PASS; brak testu GUI |
| Brak wycieków parsera | PASS | ASan/UBSan/LSan; test poza sandboxem z powodu ptrace |
| Brak nazw syntetycznych w dystrybucji | PASS | Pusty plik źródłowy |
| Pakowanie pliku do katalogu staging | PASS | package_support.py i cmp |
| Plik na ISO/live/BSP2/development | PARTIAL | Integracja kodu; obrazy i instalacja NOT RUN |
| Minimalne uprawnienia FS | PARTIAL | Nie zwiększano uprawnień; test polityki odczytu NOT RUN |
| Regresja uprawnień ustawień | PASS | 48 asercji istniejącego testu |
| Regresja protokołu powiadomień | PASS | Istniejący test hosta; nie dowodzi toastów |
| Regresja zasilania, wejścia, BWS i PZB całościowo | NOT RUN | Tylko wskazany test uprawnień |
| Zrzuty wszystkich stron i toastów | NOT RUN | Nie dostarczono wygenerowanych mockupów |
| Logi czasów wygaszania/snu i recovery | NOT RUN | Brak implementacji |
| Pomiar RAM Bursztyn OS przed/po | NOT RUN | Jedynie rozmiary struktur i pamięć hosta |
| Budowa pełnego jądra | PASS | make -j1 CXX=g++-13 CC=gcc-13 system_operacyjny.bin |
| ISO i zgodność sprzętowa | NOT RUN | Nie zbudowano ISO ani nie uruchomiono QEMU |

Test `test_developers_data.cpp`: izolowane syntetyczne nazwy, BOM, CRLF,
puste linie, kolejność, 1000 przeładowań, polskie litery, błędy odczytu/brak,
przekroczenie limitu, wadliwy UTF-8 i zmiana zawartości — PASS.
Model: 41240 B, bufor i model tymczasowy do 106776 B; nie obejmuje kontrolek,
alokatora i fontów. Brak pomiaru całkowitego przyrostu RAM.

`ustawienia.bin`: 378576 → 379800 B (+1224 B). BUR v2, 1489 relokacji.
Jądro: 14588984 → 14363480 B (−225504 B). Przebudowa istniejących zależnych
blobów nie pozwala przypisać całej różnicy tej implementacji.
Kompilacja Ustawień PASS; istnieją ostrzeżenia misleading-indentation, nie
wyłączano zabezpieczeń kompilacji. Pełna przebudowa jądra PASS; ISO niewykonane.
Logi: `settings-build.log`, `settings-regression.log`.

Test układu początkowo zatrzymał się na starej asercji wymagającej kategorii
Wygląd. Zmieniono wyłącznie oczekiwane nazwy i indeksy zgodnie z wymaganiami,
dodając kontrolę niewidocznej strony programistów i nagłówka tabeli.
Nie usuwano kontroli geometrii ani skalowania. Nowy parser ma odtwarzalny cel
`make -j1 test-developers-data-host` z GCC 13 i ASan/UBSan/LSan.

Ponowiony `test-desktop-ttf-host`: **PASS**, 188480 asercji, w tym 975
kontroli geometrii PNG/BSF. Obejmuje istniejące testy układu Ustawień przy
12/16/20/24 px, skalach 100/125/150/200% i szerokościach 800/950/1100.
Nie zastępuje testu QEMU ani kontroli resize/minimize na docelowym pulpicie.
Log: `settings-desktop-tests.log`.

Końcowa gałąź i HEAD pozostają bez zmian. `git diff --check`: PASS, brak wyjścia,
kod 0. `git-status.txt` zawiera końcowy status: modyfikacje opisanych źródeł,
nowe pliki implementacji/testów/raportu oraz zachowane początkowe pliki
nieśledzone. Nie utworzono commitów. Dowód kompilacji jądra:
`settings-kernel-build.log`.


## Uzupełnienie audytu etapu 2

Status całego zadania: **PARTIAL**. Ten etap dokumentacyjny nie wdraża nowych
funkcji, nie powtarza kompilacji ani testów funkcjonalnych. Weryfikuje zachowane
wyniki i bieżący stan plików. Historycznego raportu ani dowodów nie nadpisano.

### Pełna lista źródeł i ich przeznaczenie

| Plik | Rodzaj | Przeznaczenie |
|---|---|---|
| Makefile | zmieniony | Blob programistów, zależność ISO, cel testu parsera |
| jadro/fs/psf_bootstrap.h | zmieniony | Katalog /dane/programisci w istniejącym planie |
| jadro/rdzen/kernel.cpp | zmieniony | Symbole bloba i zapis zasobu do systemu plików |
| narzedzia/package_support.py | zmieniony | Kopiowanie listy do staging ISO |
| programy/ustawienia/content_metrics.h | zmieniony | Wspólny inset 18 jednostek logicznych |
| programy/ustawienia/layout.h | zmieniony | Sidebar, nowa strona, usunięcie placeholdera |
| programy/ustawienia/power_ui.h | zmieniony | Polskie napisy, ograniczenie parsowania, zapis domyślnych i uczciwy status |
| programy/ustawienia/support_data.h | zmieniony | Parametryzacja istniejącego odczytu przez ścieżkę |
| programy/ustawienia/support_ui.h | zmieniony | Konfigurowalny nagłówek wspólnego dostawcy tabeli |
| programy/ustawienia/ustawienia.cpp | zmieniony | Indeksy stron, inicjalizacja programistów, wyróżnienie kategorii |
| testy/test_desktop_ttf.cpp | zmieniony | Aktualizacja oczekiwanej kolejności, dodatkowe asercje |
| programy/ustawienia/developers_ui.h | nowy | Natywna strona, tabela, komunikaty i przeładowanie |
| dane/programisci/programisci.txt | nowy | Puste autorytatywne dane dystrybucyjne |
| testy/test_developers_data.cpp | nowy | Izolowane przypadki parsera i powtarzanego odczytu |

Nie usunięto żadnego pliku źródłowego; usunięto przycisk i kod placeholdera
wewnątrz istniejących plików. Wcześniejszy katalog raportu i nowy katalog raportu
zawierają dodatkową dokumentację oraz dowody, wymienione w manifeście.

### Polecenia i charakter dowodów

- `make -j1 CXX=g++-13 CC=gcc-13 ustawienia_blob.o programisci_blob.o`: PASS.
- `make -j1 CXX=g++-13 CC=gcc-13 ustawienia_blob.o`: PASS po zmianach aplikacji.
- `make -j1 CXX=g++-13 CC=gcc-13 system_operacyjny.bin`: PASS.
- `make -j1 test-settings-themes-power-host test-usluga-ui-protokol-host test-ustawienia-aplikacji-host`: PASS.
- `make -j1 test-desktop-ttf-host`: pierwsza próba FAIL na starym wymaganiu
  Wyglądu; po dostosowaniu oczekiwanej kolejności PASS 188480.
- Parser zbudowano bezpośrednio g++-13 z ASan/UBSan, sekcjami funkcji/danych
  i gc-sections. Wyjściowy program uruchomiono poza sandboxem, ponieważ LSan
  odmówił pracy pod ptrace. Kod 0. Dodany później cel Makefile nie był osobno
  wykonany; nie wolno utożsamiać jego obecności z wykonaniem.
- Test protokołu nie raportuje liczby asercji. Parser również nie raportuje
  sumy asercji; 1000 to liczba przeładowań, a nie liczba wszystkich asercji.
- Testy regresyjne używają ASan/UBSan. Ich istniejące receptury mają
  `ASAN_OPTIONS=detect_leaks=0`; zatem nie dowodzą braku wycieków GUI.
  LeakSanitizer zweryfikował osobny parser, nie całą aplikację.
- Wiersze „dawne oczekiwania ... porazek” w teście motywów są oczekiwanym
  odtworzeniem wad dawnych kryteriów; cały bieżący test kończy się PASS 2729.
- Testów mutacyjnych: NOT RUN. Nie ma deklaracji odporności na mutacje.

Ostrzeżenia kompilacji obejmują misleading-indentation (m.in. ustawienia.cpp,
Husarz, składacz obrazu), unused-function/unused-variable oraz mieszanie typu
enum i nie-enum w wyrażeniu warunkowym (syscalls.cpp, loader.cpp). Nie uznano
budowy za pozbawioną ostrzeżeń. Pełny zachowany log jest częścią dowodów.

### Architektura i bezpieczeństwo

Nie powstała usługa zasilania ani broker powiadomień. Nie dodano BWS ani IPC;
wykorzystano istniejące funkcje odczytu plików i prywatnej konfiguracji. Nie
wykonano pełnego audytu timerów, wszystkich źródeł wejścia, DPMS i przywracania
polityki podczas startu. Brak sprzętowego testu potwierdzającego stany ACPI.

Model listy ma własność w DevelopersPage i jest usuwany w destruktorze. Bufor
odczytu oraz model tymczasowy są zwalniane w istniejącym helperze. Tabela nie
wykonuje zawartości pliku. Odświeżanie zastępuje dane, nie dopisuje listy.
Nie powstał nowy dekoder UTF-8, renderer fontów ani format zasobów. Parser BSF
odrzuca nieprawidłowe skalary i kontrolne znaki; zbyt długie wiersze mają
limit bajtowy. Nie wykazano obsługi przycinania wszystkich kategorii białych
znaków Unicode — implementacja obcina spacje ASCII i tabulatory.

Nie zwiększano poziomu PZB ani praw plikowych. Zachowanie mechanizmów Ring 3,
BZL, walidacji pamięci BWS, ASLR, NX, W^X, ochrony stosu, SMEP/SMAP oznacza brak
ich zmian w diff, a nie pełny nowy audyt bezpieczeństwa lub test penetracyjny.
Nie sprawdzono wykonawczo minimalnej polityki odczytu zasobu programistów.
Zapis dwóch progów nie jest atomowy: możliwy częściowy zapis przy błędzie.
Nie testowano zaniku zasilania, błędów nośnika ani wyczerpania pamięci GUI.

### Dodatkowe wymagania i luki dowodowe

| Wymaganie | Status | Uzasadnienie |
|---|---|---|
| Wstępny audyt wszystkich wymaganych podsystemów | PARTIAL | Brak pełnego audytu wejścia, zegarów i DPMS |
| Brak nowych repozytoriów, gałęzi i worktree | PASS | Nie wykonano tych operacji |
| Brak zmian innych aplikacji źródłowych | PASS | Inne aplikacje tylko przebudowane jako zależności |
| Wspólne BursztynUI i motywy systemowe zachowane | PARTIAL | Brak usunięcia wspólnych mechanizmów; ograniczone regresje |
| Użycie istniejących metryk, fontów i skali | PASS | Wspólny token i istniejące kontrolki |
| Odstępy sekcji, etykiet i przycisków wszystkich stron | PARTIAL | Nie przebudowano całości układu |
| Brak poziomego overflow i obcięcia tekstu | NOT RUN | Brak pełnego testu docelowego GUI |
| Brak ciągłej alokacji podczas wygaszania | NOT RUN | Nie wdrożono wygaszania |
| Brak zbędnego renderowania podczas wygaszania | NOT RUN | Jak wyżej |
| Odtworzenie konfiguracji wygaszania po restarcie | NOT RUN | Nie testowano restartu |
| Odtworzenie konfiguracji snu po restarcie | NOT RUN | Nie testowano restartu |
| Zachowanie systemowej odpowiedzialności za energię | PARTIAL | Brak monitora w aplikacji, lecz brak implementacji systemowej |
| Autoryzowany interfejs BWS do polityki energii | FAIL | Nie dodano ani nie podłączono |
| Brak niebezpiecznego wejścia w sen lub pozornego sukcesu | PASS | Nie wykonano nieobsługiwanego przejścia |
| Toast respektuje taskbar i obszar roboczy | NOT RUN | Brak systemowego brokera |
| Toast respektuje motyw i HiDPI | NOT RUN | Jak wyżej |
| Toast nie przejmuje fokusu | NOT RUN | Jak wyżej |
| Toast bez duplikatów po wielokrotnym klikaniu | NOT RUN | Jak wyżej |
| Komunikat błędu zapisu z izolowanego fixture | NOT RUN | Brak integracji powiadomień |
| Strona programistów niezależna od sponsorów | PASS | Osobny model i osobna strona |
| Pełne nazwiska z wieloma imionami i myślnikami | PASS | Test modelu na syntetycznych nazwach |
| Przycinanie ASCII spacji i tabulatorów | PASS | Implementacja i test spacji |
| Przycinanie wszystkich białych znaków Unicode | NOT RUN | Nie wdrożono rozszerzonego przycinania |
| Zbyt wiele wpisów i za długa nazwa | PARTIAL | Limity parsera; nie testowano nowej strony wykonawczo |
| Brak danych z Internetu i brak ekstrakcji z Git | PASS | Pusty plik źródłowy, lokalny odczyt |
| Brak wykonania poleceń z pliku | PASS | Zawartość wyłącznie jako tekst tabeli |
| Własność zasobów i bounded allocations | PARTIAL | Test parsera PASS; pełny GUI i OOM NOT RUN |
| Wielokrotne Odśwież bez wycieków GUI | NOT RUN | Testowano model, nie pełny cykl GUI |
| Wykonanie rozwojowe BUR z plikiem | NOT RUN | Jedynie integracja i staging |
| ISO zawiera zasób i poprawnie startuje | NOT RUN | ISO nie zbudowano |
| Live odczytuje listę | NOT RUN | Brak QEMU |
| Zainstalowany BSP2 odczytuje listę | NOT RUN | Brak instalacji |
| Sponsorzy, mecenasi, wkład twórczy i rzeczowy | PARTIAL | Zachowany helper i regresje hosta; brak QEMU |
| Brak nowych zewnętrznych frameworków | PASS | Wyłącznie istniejąca architektura natywna |
| Sekwencyjne ciężkie operacje | PASS | make -j1; bez jednoczesnego QEMU |
| Zrzut strony System | NOT RUN | NIE UTWORZONO |
| Zrzut strony Energia | NOT RUN | NIE UTWORZONO |
| Zrzut strony Motywy | NOT RUN | NIE UTWORZONO |
| Zrzut strony Czcionki | NOT RUN | NIE UTWORZONO |
| Zrzut strony Wsparcie | NOT RUN | NIE UTWORZONO |
| Zrzut strony Programiści | NOT RUN | NIE UTWORZONO |
| Zrzut sukcesu zapisu | NOT RUN | NIE UTWORZONO |
| Zrzut błędu zapisu | NOT RUN | NIE UTWORZONO |
| Zrzut przywrócenia domyślnych | NOT RUN | NIE UTWORZONO |
| Zrzut po resize | NOT RUN | NIE UTWORZONO |
| Zrzut polskich znaków | NOT RUN | NIE UTWORZONO |
| Zachowanie historycznego raportu w tym etapie | PASS | Kopia dowodów, stary katalog bez zmian |
| Raport w wymaganym katalogu | PASS | Ten plik |
| Szczegółowe podsumowanie konsolowe | PARTIAL | Plik przygotowany; podsumowanie przekazywane w odpowiedzi końcowej |

### Pomiary i nieudane próby

Pamięć początkowa hosta: available 16530 MiB, obecnie 16491 MiB; swap użyty 0.
Zmiana hosta nie mierzy narzutu Bursztyn OS i zależy od innych procesów.
Rozmiary binariów ponownie potwierdzono poleceniem stat. Model 41240 B i
106776 B pamięci tymczasowej są rozmiarami struktur i bufora, nie wynikiem
profilowania całego systemu. Dane przed zmianą pochodzą z wcześniejszego
pomiaru w tej rozmowie; nie zachowano osobnej kopii starego binarium.

Nieudane próby są opisane w nieudane-proby.txt. Pierwszy surowy log testu
układu został nadpisany podczas wcześniejszego etapu; nie można go odzyskać
z dostępnych plików. Nie utworzono imitacji tego logu. Zachowano opis z
przebiegu rozmowy z jawnym oznaczeniem jego pochodzenia.

### Rekomendowany następny etap

1. Dokończyć audyt istniejącej pętli systemowej, monotonicznych timerów,
   wszystkich źródeł wejścia oraz DPMS. Zaprojektować jedną politykę systemową,
   autoryzowany kontrakt BWS i odtwarzanie konfiguracji na starcie.
2. Wdrożyć i przetestować wygaszanie niezależne od Ustawień. Preferować DPMS;
   ewentualny fallback kompozytora opisać jako czarny obraz, nie odcięcie zasilania.
3. Utrzymać sen jako niedostępny, dopóki jądro nie zapewni wykrycia stanów,
   przygotowania urządzeń/FS i bezpiecznego powrotu. Wymaga to osobnej pracy
   infrastrukturalnej; nie omijać kontroli ACPI.
4. Ustalić rzeczywisty punkt integracji brokera powiadomień i dopiero podłączyć
   wynik zapisu do desktopowego toasta, z obsługą częściowego zapisu i błędu
   zastosowania. Nie tworzyć równoległego mechanizmu w Ustawieniach.
5. Zbudować ISO, wykonać QEMU/live/instalację BSP2, restart, testy wejścia,
   odświeżania pliku, awarii zapisu, fokusu, resize i polskich glifów.
6. Zebrać rzeczywiste zrzuty, logi czasów i stany zasilania oraz pomiary RAM
   przed/po. Dopiero wtedy ponownie ocenić akceptację całego zadania.

Nie ma oczekującej zgody na commit, push lub merge: nie wykonywano ich.
Brak implementacji energii i toastów jest luką techniczną, nie odmową zgody
właściciela. Jedyna eskalacja w poprzednim etapie dotyczyła testu LSan poza
sandboxem i została zakończona powodzeniem.

## Końcowy bilans i lokalizacja dowodów

- Gałąź: feature/ustawienia.
- HEAD i commit bazowy: ba62305cb9f65027736c1264fcd281fd59cd98a2.
- Zmodyfikowane pliki śledzone: 11; usunięte: 0.
- Nowe pliki zadania widoczne dla Git: 21, w tym 3 pliki źródłowe/danych
  i 18 dokumentów/dowodów. Nie obejmuje zastanych nieśledzonych prac użytkownika.
- Nowe pliki zadania fizycznie obecne: 33; różnica wynika z ignorowanych logów.
  Logi trzeba jawnie uwzględnić przy ewentualnym przyszłym archiwizowaniu;
  w tym zadaniu niczego nie dodawano do indeksu i nie commitowano.
- git diff --check: PASS, kod 0.
- Raport: docs/ustawienia/raport-etap2-ustawienia.md.
- Dowody: docs/ustawienia/dowody-raport-etap2-ustawienia/.
- Logi: docs/ustawienia/dowody-raport-etap2-ustawienia/logi-testowe/.
- Kopia poprzedniego etapu: podkatalog etap1-zachowane/ w katalogu dowodów.
- Lista dowodów i ich skróty: SHA256SUMS.txt w katalogu dowodów.
- Katalog zrzutów: NIE UTWORZONO. QEMU: NOT RUN.

Pięć końcowych zestawów testów hosta zakończyło się PASS. Pierwsze uruchomienie
układu zakończyło się FAIL i zostało skorygowane zgodnie z nowym wymaganiem.
Pierwsze wykonanie parsera było przerwane przez ograniczenie LSan/ptrace.
Nie ma podstaw do deklarowania akceptacji wygaszania, snu, trwałości po restarcie,
toastów ani odczytu listy w natywnym środowisku.

SHA-256 tego raportu jest obliczany po jego ostatnim zapisie i podawany
w końcowej odpowiedzi; nie jest wpisany do własnej zawartości.
