# Menu rozruchu BRB (BRB-BOOT-MENU-UI)

**Stan: zaakceptowane przez właściciela 2026-12-24.** Właściciel uruchomił menu ręcznie w QEMU/KVM, potwierdził wygląd i działanie klawiszy. Wyniki i ich źródła są w rozdziale 9.

| Element | Wartość |
|---|---|
| Gałąź | `integracja/ustawienia-tarcza-brb` |
| Punkt wyjścia | `ae9df6384bc0f9566b36fcc8c992e2c851930c5c` |
| Próba ręczna | 2 uruchomienia właściciela, 4 starty BRB |
| Commit i push | zatwierdzone przez właściciela |

## 1. Podgląd

Poniższy tekst wypisał prawdziwy kod menu na modelu konsoli 80×25 (`test-brb-menu --podglad 80 25`). Konsola pokazuje polskie litery bez ogonków, tak jak dotychczas.

```text
                                  BURSZTYN OS
                         Bursztynowy Program Rozruchowy
                  --------------------------------------------

                   > 1  Uruchom Bursztyn OS

                     2  Instalator Bursztyn OS

                     3  Uruchom ponownie

                 Automatyczny start zaznaczonej pozycji po 3 s
        Strzalki gora/dol: wybor   Enter: uruchom   1-3: uruchom od razu



                         BRB 0.1.0  |  x86-64  |  UEFI
```

| Element | Kolor |
|---|---|
| Tło | czarne |
| Nagłówek `BURSZTYN OS` | żółty |
| Podtytuł, linia, stopka | brązowy (najbliższy bursztynowi) |
| Pozycje | biały |
| Pozycja zaznaczona | czarny tekst na brązowym pasku i znak `>` |
| Podpowiedzi | jasnoszary |

Konsola tekstowa UEFI ma stałą paletę 16 kolorów, a jako tło dopuszcza tylko 8. Dokładnego odcienia bursztynu nie da się na niej ustawić. Ciemnoszarego nie użyto, bo na czarnym tle jest prawie niewidoczny.

## 2. Klawiatura

| Klawisz | Działanie |
|---|---|
| ↑ / ↓ | przesuwa zaznaczenie, z przejściem między końcem a początkiem listy; zatrzymuje odliczanie |
| Enter | uruchamia zaznaczoną pozycję (na początku domyślną) |
| `1`–`9` | uruchamia pozycję od razu, jak dotychczas |
| inny | bez skutku |

- **Odliczanie nie jest nowe.** To istniejący klucz `limit_czasu` z `BRB.CFG`, domyślnie 3 s. Bez użycia klawiszy nadal startuje pozycja domyślna.
- **Pierwsza strzałka zatrzymuje odliczanie na stałe.** Inaczej po 3 s mogłaby wystartować pozycja, której nikt nie zatwierdził. Tak przewiduje specyfikacja (rozdział 9.2).
- **Startuje zawsze pozycja zaznaczona.** Także po naciśnięciu cyfry zaznaczenie najpierw przechodzi na wybraną pozycję.
- **Awaria klawiatury** po użyciu strzałek przywraca zaznaczenie pozycji domyślnej i ją uruchamia. Oczekiwanie jest ograniczone, jak wcześniej.
- **Watchdog firmware:** firmware zwykle resetuje komputer po 5 minutach działania programu rozruchowego. Po użyciu strzałek menu może czekać dłużej, więc wyłącza ten licznik, a przy wyjściu ustawia go ponownie na 300 s. Bez strzałek licznik pozostaje nietknięty.

### Watchdog: przegląd obsługi awarii

| Sytuacja | Skutek |
|---|---|
| Firmware nie udostępnia `SetWatchdogTimer` (za krótka tablica albo pusty wskaźnik) | funkcja nie jest wywoływana, menu działa dalej |
| Wyłączenie się nie udało | licznik firmware działa dalej; po ok. 5 minutach w menu komputer może się zresetować; przy wyjściu menu go nie zmienia |
| Wyłączenie się udało, menu kończy się dowolną drogą (Enter, cyfra, awaria klawiatury) | licznik jest zawsze ustawiany ponownie na 300 s, przed ładowaniem jądra |
| Ponowne ustawienie się nie udało | jądro ładuje się bez tej ochrony; rozruch nie jest przerywany |

Błędy watchdoga nie są zapisywane w logu. Udane `ExitBootServices` samo wyłącza licznik, więc nie działa on już w systemie.

Dwie znane granice:

- Wywołanie używa kodu 0, a specyfikacja UEFI rezerwuje kody do `0xFFFF` dla firmware. Firmware sprawdzający ten kod mogłoby odrzucić wywołanie; skutki są wtedy takie jak w tabeli.
- UEFI nie pozwala odczytać poprzedniego ustawienia. Gdy licznik był wcześniej wyłączony, np. przy starcie z powłoki UEFI, po użyciu strzałek zostanie włączony na 300 s.

Wyłączenie, przywrócenie i brak funkcji sprawdzają testy hosta. W prawdziwym firmware nie sprawdzano czekania dłuższego niż 5 minut.

Klawisz naciśnięty po wyświetleniu menu nie ginie: bufor jest teraz opróżniany przed rysowaniem, a nie po nim.

## 3. Rozmiary konsoli

BRB pyta firmware o rozmiar bieżącego trybu. Trybu nie zmienia, bo mogłoby to zmienić rozdzielczość ekranu. Ostatni wiersz i skrajne kolumny pozostają puste, więc ekran się nie przewija.

| Konsola | Układ |
|---|---|
| od 32 kolumn, dla 3 pozycji od 15 wierszy | pełny: odstępy między pozycjami, stopka na dole |
| od 32 kolumn, dla 3 pozycji 13–14 wierszy | zwarty: jak wyżej, bez odstępów między pozycjami |
| od 32 kolumn, od 4 do 12 wierszy | minimalny: nagłówek, pozycje, podpowiedź |
| mniejsza albo o nieznanym rozmiarze | lista wypisywana wiersz po wierszu |

- Gdy pozycje się nie mieszczą, lista przewija się za zaznaczeniem. Konfiguracja dopuszcza do 16 pozycji.
- Za długa nazwa kończy się znakami `...`. Nazwa o maksymalnej długości 64 znaków mieści się cała od 73 kolumn.
- Na większych konsolach menu jest wyśrodkowane, a panel nie rozciąga się na cały ekran.
- W układzie minimalnym nie ma informacji o odliczaniu ani stopki, choć odliczanie działa.
- Lista jest też trybem zapasowym, gdy zawiedzie czyszczenie ekranu albo ustawianie kursora, również w trakcie pracy.
- Bez kolorów pozycję wskazuje znak `>`.

## 4. Komunikaty błędów

Kody i dotychczasowe opisy zostały. Doszedł nagłówek i jedno zdanie wyjaśnienia:

```text
ROZRUCH PRZERWANY
Blad fazy 4B (BRB-E804): modul rozruchu - plik jadra przekracza limit 64 MiB. Wszystkie zasoby zwolnione.
Nie udalo sie wczytac jednego z plikow systemu z nosnika startowego.
Jadro nie zostalo uruchomione.
```

- Dla `BRB-E804` ekran podaje teraz przyczynę, która wcześniej była tylko w logu.
- Zdanie „Jądro nie zostało uruchomione.” pojawia się także przy błędach pliku jądra (E2xx) i formatu ELF (E1xx).
- Po błędzie nie ma już mylącego zdania o zakończonej inicjalizacji.
- Błąd `BRB.CFG` pokazuje kod, wiersz i opis. Dalej używana jest konfiguracja wbudowana, jak wcześniej.
- Po wyborze ekran jest czyszczony i pokazuje nagłówek oraz `Wybrano: …`.

Obsługi paniki jądra nie zmieniono.

## 5. Wykonanie

| Plik | Zmiana |
|---|---|
| `rozruch/brb/uefi/menu_rozruchu.cpp`, `.h` | nowe: układ, rysowanie, klawiatura |
| `rozruch/brb/uefi/program.cpp` | wywołanie menu, nagłówek, komunikaty błędów |
| `rozruch/brb/uefi/uefi_typy.h` | kody strzałek i typ `SetWatchdogTimer`; układ tablicy bez zmian |
| `Makefile` | nowy plik źródłowy i cel `test-brb-menu` |
| `testy/test_brb_menu.cpp` | nowe testy menu |
| `testy/test_brb_host.cpp` | menu w pełnym przebiegu; oczekiwany nagłówek |
| `docs/brb/brb-boot-menu-ui.md` | ten raport |

Menu dostaje nazwy pozycji, pozycję domyślną i limit czasu z wczytanego `BRB.CFG`. Zwraca tylko numer. Nie zna treści pozycji i niczego samo nie uruchamia.

Bez zmian są: parser i generator `BRB.CFG`, ładowanie jądra i modułów, limity, własność pamięci, `ExitBootServices`, kody błędów, instalator, jądro, sieć, dźwięk i muzyka.

### Log szeregowy

Dotychczasowe wiersze `[BRB]` zostały, w tym `menu: wpisy=…` i `wpis wybrany: …`, których używają narzędzia testowe. Doszedł wiersz `[BRB] menu: konsola=80x25 uklad=pelny`. Zmienił się opis jednego przypadku: awaria oczekiwania na klawisz ma teraz własną przyczynę zamiast „limit czasu”.

## 6. Testy

GCC i G++ 13.4.0; testy hosta z ASan i UBSan.

| Próba | Wynik |
|---|---|
| `test-brb-menu` (nowy) | 90 609 sprawdzeń, 0 błędów |
| Mutacje menu | 20/20 wykrytych; dwie początkowo przeżyły, więc zaostrzono model |
| `test-brb-host` | 11 111 + ELF 48 665 + Faza 4A 248 sprawdzeń, 0 błędów; fuzzing i walidator PE PASS |
| `test-brb-konfiguracja` | 7 987, 0 błędów |
| `test-brb-r2` | 333, 0 błędów |
| `test-brb-4b` (z 4C i `ExitBootServices`) | 752, 0 błędów |
| `test-brb-8r0-host` | 25 504, 0 błędów |
| `test_brb_dev_workflow.py`, `test_brb_dev_metadata.py` | 39/39 i 24/24 |
| `make iso-brb-live`, GCC/G++ 13 | PASS, 253 s; pełna walidacja i audyt, 0 alarmów pamięci |

`test-brb-menu` obejmuje konsole od 32×4 do 250×75, klawiaturę, pozycję domyślną, złe klawisze, 16 pozycji, długie i polskie nazwy, pozycje z prawdziwego `BRB.CFG` oraz awarie firmware. Model wykrywa zawijanie, przewijanie i pisanie poza ekranem.

W `test_brb_host.cpp` zmieniono trzy stare oczekiwania związane z krótszym nagłówkiem: treść ekranu, liczbę ostrzeżeń o znakach i numer psutego wiersza.

## 7. Tożsamości

| Artefakt | Rozmiar | SHA-256 |
|---|---|---|
| BRB EFI | 186 880 B | `8f76962c5d76e04c4df3fd86fcddfcba9f4db1bb9805cb6cc5e7adecda474c5f` |
| BRB EFI przed zmianą | — | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` |
| `BursztynOS-BRB-Live-DEV.iso`, bez muzyki | 42 825 728 B | `36ba6d85afb3b508f1ccce698fcffc575fad91710e6d9814f916f86463255c74` |
| Jądro z budowy | — | `fa82773ffd39a1e80d1bbfb709d6abf579590d397f09995c087897b495db23ae` |

BRB zbudowany osobno w dwóch katalogach jest identyczny, a plik wyjęty z ISO ma tę samą sumę. Jądro, tapety, ustawienia i program rozruchowy instalatora są identyczne jak przed zmianą.

Właściciel testował ISO przepakowane później z muzyką: 86 429 696 B, SHA-256 `79bbb24cb0392cdf0ab1dc731863c39c753300d0cf441ed4f6ab0c3b828a52cd`. Zawiera ono ten sam BRB EFI `8f76962c…`. Obrazów ISO nie ma w repozytorium.

Testy hosta budowano w `.brb-build/menu-ui/`, więc dawny `.brb-build/uefi/brb-x64.efi` jest nienaruszony.

## 8. Ograniczenia

- Menu sprawdzono w OVMF pod QEMU/KVM, na konsoli 160×42 w układzie pełnym. Pozostałe układy i rozmiary sprawdziły tylko testy hosta. Na fizycznym komputerze menu nie uruchamiano.
- Ekranów błędów nie oglądano w prawdziwym firmware; sprawdziły je testy hosta.
- Na dużych rozdzielczościach znaki konsoli są małe. Ich rozmiar wybiera firmware.
- Polskie litery są zastępowane łacińskimi, bo czcionka firmware ich nie gwarantuje. Zmiana wymaga własnej czcionki, czyli menu graficznego (Faza 11).
- Liczba sekund jest stała, nie maleje na ekranie.
- Esc nie zatrzymuje odliczania, choć specyfikacja go przewiduje. Wcześniej też nie działał.
- Przy starcie nagłówek BRB może mignąć przed pokazaniem menu.
- ZT-12 OPEN, Faza 6-S.5b NOT STARTED. To nie jest certyfikacja wydania.

## 9. Wyniki próby ręcznej

Właściciel wykonał dwa uruchomienia `make runuefi-brb` 2026-12-24: `brb-dev-50267ae26f9c` (03:46) i `brb-dev-ff76f3c7d1ae` (03:52). Logi pozostają lokalnie, poza repozytorium. Oba zakończyły się zwykłym wyłączeniem systemu, bez błędów `BRB-E` i paniki jądra.

| Funkcja | Potwierdzenie właściciela | Dowód w zachowanym logu |
|---|---|---|
| Wygląd menu | tak, zaakceptowany | nie dotyczy; log potwierdza tylko układ `160x42 uklad=pelny` |
| Strzałki | tak | ruch w obie strony i przejście przez oba końce listy |
| Zatrzymanie odliczania strzałką | nie zgłoszono osobno | napis „Automatyczny start zatrzymany”, 2 razy |
| Enter | tak | pozycja 2 wybrana strzałkami i uruchomiona Enterem |
| Cyfra `1` | tak | brak |
| Cyfra `2` | tak | uruchomiony instalator |
| Cyfra `3` | tak | brak |
| Automatyczny start | tak | 2 razy pozycja 1 po limicie czasu, potem „Pulpit gotowy” |
| Wybór instalatora | przez cyfrę `2` | 2 razy „Installer mode ready” i „Pulpit gotowy” |
| Pozycja „Uruchom ponownie” | przez cyfrę `3` | brak |

- Oba powroty do menu widoczne w logu to restarty z działającego systemu (`[POWER] Restart`), a nie pozycja 3 menu. Działanie tej pozycji potwierdza więc tylko właściciel.
- Próba objęła uruchomienie instalatora, nie samą instalację na dysku.
- Reakcji na niewłaściwy klawisz nie potwierdzono w tej próbie. Sprawdziły ją testy hosta.

Akceptacja dotyczy wersji rozwojowej. Nie jest certyfikacją wydania.
