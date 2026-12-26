# BPR: jeden limit rozmiaru `BRB.CFG`

Data: 2026-12-25. Gałąź `integracja/ustawienia-tarcza-brb`, baza `255b08a2b1a2fa57a0ab983ca47d8890362e5457`.
Status: **zaakceptowane**. Ręczna walidacja właściciela z 2026-12-26: 9/9 PASS (rozdział 7).

## 1. Przyczyna

Kod miał dwie stałe dla jednego pliku. Parser pełnego formatu (Faza 6), specyfikacja i generator dopuszczały 16384 B.
Czytnik UEFI w `program.cpp` używał stałej starszego formatu Fazy 5, czyli 4096 B. Plik od 4097 do 16384 B był więc
poprawny dla narzędzi, a odrzucany przez BPR przed parserem.

Drugi błąd dotyczył opisu. `opis_bledu_pliku` miał jeden zestaw tekstów dla wszystkich plików, więc za duży `BRB.CFG` był
zgłaszany jako „plik jadra przekracza limit 64 MiB”. Potem BPR używał konfiguracji wbudowanej i szukał jądra pod ścieżką,
której w ISO nie ma (BRB-E204). Tak zatrzymała się próba `20261225-123501` z plikiem 4293 B.

## 2. Limity przed zmianą i po niej

| Limit | Przed | Po |
|---|---|---|
| `BRB.CFG` w czytniku UEFI | 4096 B | 16384 B |
| `BRB.CFG` w parserze pełnego formatu | 16384 B, osobna stała | 16384 B, ta sama stała co w czytniku |
| Generator (Faza 6) i walidator ISO | 4096 B, z wywołania w `program.cpp` | 16384 B, z `konfiguracja.h` |
| Starszy format Fazy 5 (`wersja = 1`) w parserze | 4096 B | 4096 B, bez zmian, pod własną nazwą |
| Jądro, moduł | 64 MiB | bez zmian |
| Liczba modułów, wpisów menu, długość wiersza | 32, 16, 256 B | bez zmian |

**Źródło limitu:** `CFG_MAKS_ROZMIAR_PLIKU` w `rozruch/brb/wspolne/konfiguracja.h`. Czytnik i parser używają stałej
bezpośrednio. Skrypty Pythona odczytują jej wartość z tego pliku przez `stala_brb`, a testy C++ dołączają nagłówek.
Teksty z liczbą „16 KiB” chroni `static_assert`: zmiana stałej bez zmiany tekstu nie skompiluje się.

Limit 4096 B starszego formatu to reguła jego gramatyki, opisana w `faza-5-eksperymentalne-iso.md` i sprawdzana testem.
Działa tylko w parserze (BRB-E902) i nie dotyczy konfiguracji z sekcją `[globalne]`.

`STARY_LIMIT_CFG` w walidatorze służy wyłącznie do rozpoznania historycznych obrazów. ISO sprzed tej zmiany zawiera stary
BPR i nadal czyta najwyżej 4096 B, więc walidator ocenia je według programu, który w nim jest.

## 3. Pamięć

- Bufor pochodzi jak dotąd z `AllocatePages` (`EfiLoaderData`), w pełnych stronach. Dla 16384 B są to 4 strony.
- Na stosie nie ma tablicy na plik. Ramka nowego czytnika ma 48 B, a czytnika wspólnego 768 B, tyle co wcześniej.
  Ramka `sprawdz_jadro` wzrosła z 7328 do 7344 B.
- Rozmiar pliku i pojemność bufora to osobne wartości. Parser dostaje długość i nie szuka NUL, więc plik 16384 B nie
  potrzebuje dodatkowego bajtu. Test parsera używa bufora o dokładnie tej długości pod ASan.
- Rozmiar jest sprawdzany przed przydziałem. Po odczycie sonda końca pliku wykrywa plik dłuższy niż w metadanych.
- Testy potwierdzają zwolnienie bufora i zamknięcie uchwytów po każdym z błędów z rozdziału 4.

## 4. Komunikaty

Za duży `BRB.CFG`, przed zmianą:

```
Błąd odczytu BRB.CFG (BRB-E210): plik jadra przekracza limit 64 MiB. Używana jest konfiguracja wbudowana.
```

Po zmianie:

```
Błąd odczytu BRB.CFG (BRB-E210): plik BRB.CFG przekracza dopuszczalny rozmiar 16 KiB.
Rozmiar pliku: 16385 B, limit: 16384 B.
Używana jest konfiguracja wbudowana.
```

| Sytuacja | Kod | Opis |
|---|---|---|
| brak `BRB.CFG` | bez kodu | „Konfiguracja: wbudowana (brak BRB.CFG).”, jak dotąd |
| pusty | BRB-E209 | plik BRB.CFG jest pusty |
| za duży | BRB-E210 | jak wyżej, z rozmiarem i limitem |
| brak pamięci | BRB-E211 | brak pamieci na bufor pliku |
| błąd odczytu | BRB-E212 | blad odczytu pliku |
| plik krótszy niż w metadanych | BRB-E213 | nieoczekiwany koniec pliku |
| plik dłuższy niż w metadanych | BRB-E216 | plik dluzszy niz rozmiar w metadanych |
| zła składnia | BRB-E9nn | opis reguły i numer wiersza |
| brak jądra | BRB-E204 | brak pliku jadra |
| za duże jądro | BRB-E210 | plik jadra przekracza limit 64 MiB, z rozmiarem i limitem |
| za duży moduł | BRB-E8nn | plik modulu przekracza limit 64 MiB |

Kody BRB-E i zachowanie awaryjne są takie same. Jeżeli jądra zabraknie przy konfiguracji wbudowanej, dochodzi wiersz
„Szukano pliku … z konfiguracji wbudowanej (bez BRB.CFG).”, który wskazuje prawdziwą przyczynę.

Konfiguracja wbudowana ma menu tekstowe, więc błędy `BRB.CFG` pojawiają się na konsoli tekstowej. Gdy czcionka firmware nie
ma polskich liter, ten sam tekst jest wypisywany w ASCII.

## 5. Wyniki testów

Wszystkie testy szły po kolei, z `make -j1`, ASan i UBSan, w osobnym katalogu budowy.

| Rozmiar `BRB.CFG` | Wynik (poprawna składnia) |
|---|---|
| 4095, 4096, 4097, 4293, 16383, 16384 B | przyjęte |
| 16385 B | odrzucone, BRB-E210 |
| 16385 B w samym parserze | odrzucone, BRB-E902 |
| oryginalny plik 4293 B z próby `20261225-123501` | przyjęty |
| ucięty w połowie wiersza, bajt NUL w treści | odrzucone, BRB-E9nn |

Granice sprawdzono w czterech miejscach: pełny przebieg `brb::uruchom` na modelu firmware, sam parser, generator z
walidatorem oraz czytnik i parser wykonane z gotowego pliku `BOOTX64.EFI`. EFI z testów i z ISO to ten sam plik.
Z konfiguracją 4097, 4293 i 16384 B przechodzą też testy menu graficznego, a menu tekstowe na wszystkich granicach.

| Zestaw | Wynik |
|---|---|
| `test-brb-host` | 12 739 + 48 665 + 248 sprawdzeń, 0 błędów; fuzzing ELF i walidator PE poprawne |
| `test-brb-konfiguracja` | 79518 sprawdzeń, 0 błędów, w tym fuzzing 2 × 1 000 000 wykonań |
| `test-brb-menu` | 294 115 sprawdzeń, 0 błędów |
| `test-brb-grafika`, `test-brb-grafika-efi` | 45 401 i 1146 sprawdzeń, 0 błędów |
| `test-brb-iso9660`, `test-brb-blok-iso` | 1953 i 56 sprawdzeń, 0 błędów |
| `test-brb-r2`, `test-brb-4b` | 333 i 752 sprawdzenia, 0 błędów |
| `test-brb-8r0-host` | 101 648 PASS, 0 FAIL |
| `test_waliduj_iso_brb.py` | 31 PASS, 0 FAIL |
| `test_brb_dev_workflow.py` | 42 testy, OK |
| `test_rozruch_iso_proby.py` | PASS |
| `test_instalator_przebieg.py` | OK |

`test_rozruch_iso_proby.py` oczekiwał wcześniej odrzucenia konfiguracji 4293 B. Zmienione oczekiwanie wynika wprost z
nowego limitu; test nadal wymaga odrzucenia pliku ponad limit i starego ISO z dawnym BPR.

## 6. Obrazy ISO

| Obraz | `BRB.CFG` | Rozmiar ISO | SHA-256 |
|---|---|---|---|
| `glowne` | 2870 B | 42852352 B | `846abd385e0c43c81cf4fc02c1b19c1b8692686d4a811c9b24edab6d237ab9fd` |
| `grafika` | 16384 B | 42850304 B | `25c5cb490728d43379f731e9f79089041c5ad74df51c045635a790161884fca8` |
| `tekst` | 4293 B | 42850304 B | `94c937316ce17c9bdc282fa0979b5ce7e9f9adf7df2adb39eb3df65a4fa49a2e` |
| `za-duzy` | 16385 B | 42850304 B | `3bc9c69934cc4743786520a6263a6eba8684b8a15a1524e3124019bdafe07eab` |

`glowne` to `BursztynOS-BRB-Live-DEV.iso` w katalogu głównym, zbudowany przez `make -j1 iso-brb-live MUZYKA_W_ISO=0`.
Pozostałe leżą w `.brb-build/bpr-limit-konfiguracji/proba-20261225-190416/`.

- BPR w każdym ISO: 282624 B, `4430bae27c31cfc208deff4189829c2d0fc7f8be2ec72e9f558102a6f0848c78` (baza: 280576 B, `d0f8fb79…`).
- Jądro w każdym ISO: `7beae7c188cb249f0c5f84703c8bdeec5a8af3695096ae4d6b387ba394086f94`, bajtowo takie samo jak w bazie.
- Trzy poprawne obrazy przeszły walidator struktury i weryfikator offline. `za-duzy` został odrzucony przez oba, tylko z
  powodu rozmiaru `BRB.CFG`.
- Główne ISO przeszło też kontrolę czcionek i Ustawień. Audyt wydania zgłasza te same dwa dopuszczone znaleziska GRUB.
- Kopia ISO bazowego leży w `.brb-build/bpr-limit-konfiguracji/baza/`. Sumy historycznych dowodów są niezmienione.

**Budowa z bazy:** w `255b08a` polecenie `make iso-brb-live` kończyło się błędem importu, bo `verify_bsf_iso.py --brb`
nie znajdował modułu `waliduj_iso_brb`. ISO nie było publikowane. Poprawka jest częścią tej zmiany.

## 7. Ręczna walidacja

Polecenia uruchamiające maszynę wypisuje narzędzie próby; samo jej nie uruchamia:

```
cd /home/programista-art/Pulpit/Bursztyn/BursztynOS
python3 narzedzia/brb/proba_konfiguracji.py polecenia proba-20261225-190416
```

Polecenia należy uruchamiać pojedynczo. Każde ma limity pamięci i blokadę drugiej maszyny, ISO jest tylko do odczytu, a
dysku nie ma w żadnym etapie.

| Etap | Co zrobić | Czego oczekiwać |
|---|---|---|
| `glowne` | poczekać na menu, wybrać „Uruchom Bursztyn OS” | menu graficzne i pulpit |
| `grafika` | tak samo | menu graficzne z pliku 16384 B i pulpit |
| `tekst` | tak samo | menu tekstowe z pliku 4293 B i pulpit |
| `za-duzy` | przeczytać komunikat | trzy wiersze z rozdziału 4, potem BRB-E204; jądro nie startuje |

Po czterech etapach:

```
python3 narzedzia/brb/proba_konfiguracji.py sprawdz proba-20261225-190416
```

**Wynik (2026-12-26, próba `proba-20261225-190416`, uruchomienia właściciela): 9/9 PASS.**

| Sprawdzenie | Wynik |
|---|---|
| główne ISO: BPR i start do pulpitu | TAK |
| `BRB.CFG` 16384 B odczytany w całości | TAK |
| `BRB.CFG` 16384 B: menu graficzne | TAK |
| `BRB.CFG` 16384 B: start do pulpitu | TAK |
| `BRB.CFG` 4293 B: menu tekstowe | TAK |
| `BRB.CFG` 4293 B: start do pulpitu | TAK |
| za duży `BRB.CFG`: właściwy komunikat i rozmiary | TAK |
| za duży `BRB.CFG`: jądro nie wystartowało | TAK |
| brak awarii jądra | TAK |

Logi zostają w katalogu próby, poza repozytorium. Sumy ISO po walidacji są zgodne z rozdziałem 6.

Wynik poprawny to dziewięć razy `TAK`. Czytelność ekranu trzeba ocenić wzrokowo, bo narzędzie sprawdza tylko logi.

## 8. Ograniczenia

- Start potwierdzono tylko w maszynie wirtualnej (OVMF, 2048 MiB RAM). Sprzęt fizyczny pozostaje niesprawdzony.
- ISO sprzed zmiany, w tym `20261225-123501`, nadal zawierają stary BPR i nie zaczną działać. Potrzebna jest nowa budowa.
- Generator odmawia zapisu pliku ponad limit. ISO `za-duzy` powstaje przez podmianę `BRB.CFG` w gotowym obrazie próby.
- Kampania instalatora nie była powtarzana.

## 9. Zmienione pliki

- `docs/brb/architektura-uefi.md`
- `docs/brb/bursztyn-installer-capacity.md`
- `docs/brb/specyfikacja-techniczna.md`
- `narzedzia/brb/dev_workflow.py`
- `narzedzia/brb/generuj_brb_cfg.py`
- `narzedzia/brb/generuj_brb_cfg6.py`
- `narzedzia/brb/mutanty_4b.py`
- `narzedzia/brb/proba_instalatora.py`
- `narzedzia/brb/sprawdz_rozruch_brb.cpp`
- `narzedzia/brb/waliduj_iso_brb.py`
- `rozruch/brb/uefi/blok_iso.cpp`
- `rozruch/brb/uefi/faza_4b.cpp`
- `rozruch/brb/uefi/plik_jadra.cpp`
- `rozruch/brb/uefi/plik_jadra.h`
- `rozruch/brb/uefi/program.cpp`
- `rozruch/brb/wspolne/konfiguracja.cpp`
- `rozruch/brb/wspolne/konfiguracja.h`
- `testy/test_brb_8r0_host.cpp`
- `testy/test_brb_host.cpp`
- `testy/test_brb_konfiguracja.cpp`
- `testy/test_rozruch_iso_proby.py`
- nowy: `docs/brb/bpr-config-limit-unification.md`
- nowy: `narzedzia/brb/proba_konfiguracji.py`
