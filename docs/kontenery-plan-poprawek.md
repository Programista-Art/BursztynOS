# Plan poprawek: gotowe podwaliny pod kontenery UAK

Gałąź `UNITRONIX`, stan po fazie F1 (2026-12-12). Dokument uzgadnia **kolejność prac**, które
doprowadzą od „format udowodniony narzędziami” do „kontener faktycznie startuje w systemie”.
Architektura i uzasadnienie: [kontenery-uak.md](kontenery-uak.md). Ten plan nie opisuje modelu —
opisuje, co trzeba naprawić, w jakiej kolejności i czym to zmierzyć.

## 0. Uczciwy stan wyjściowy

| Warstwa | Stan | Dowód |
|---|---|---|
| Format archiwum (`.uak` = BZP3 + predykat) | **gotowy** | `kontener_archiwum: 47 PASS, 0 FAIL`, bundla 11923 B `ACCEPTED przez GaleriaPak::parsuj` |
| Semantyka `kontener.cfg` | **gotowa** | `kontener_manifest: 137 PASS, 0 FAIL`, 14 klas błędu |
| Rejestr kontenerów, widok ścieżek, `/dane` | **brak** | F2 nie rozpoczęte |
| Uruchomienie kontenera (slot, prawa, okno) | **brak** | w logu startu ISO zero linii `kontener` |
| Ikona z bundli widoczna na pulpicie | **brak** | rejestr to tabela `constexpr` (`app_icons.h:19`) |
| Tier S (strumień klatek) | **brak** | BWS 114/115 wolne, `BWS_PIERWSZY_WOLNY = 112` |
| Tier V (VT-x) | **brak** | zero `VMX`/`VMCS`/`EPTP` w źródłach |
| Sanitizers w testach F1 | **ZAMKNIĘTE 2026-12-12** | `make test-kontenery-host` w WSL (5 celów): `137 PASS` + `47 PASS` + `51 checks, 0 failed`, KOD=0, zero raportów ASan/UBSan |
| P0.2–P0.4 (luka R12 opisana asercją) | **ZAMKNIĘTE 2026-12-13** | różnica `Blad::OK` ↔ `Blad::Rozszerzenie` na czterech wpisach; ikona tieru N w bundli |

Cztery błędy, które plan koryguje, a które wyszły z pomiaru, nie z dyskusji:

1. `opis.aplikacji` ma limit **2047 B**, nie 4096 B (`loader.cpp:2005`) — narzędzia już zawężone.
2. Nazwa pliku podpisu to `jadro/fs/podpis_paczki.h`, nie `podsig_paczki.h`.
3. Alpine virt 3.25 **mieści się w 128 MiB** do powłoki (`free -m`: total=88 used=32 available=36
   przy `-m 128`), więc sufit `MAKS_PAMIEC_KIB` nie jest przeszkodą startu.
4. Gość wychodzi w **1280×800**, a bundla deklaruje `skala_logiczna = 1024x640` — przy N3
   rysik odrzuciłby każdą klatkę tier S/V.

## 1. Środowisko weryfikacji — ustalenie z dzisiejszego pomiaru

Maszyna jest wystarczająca, trzeba tylko używać dwóch powłok:

| Co | Windows | WSL Ubuntu-22.04 (root) |
|---|---|---|
| `make` | **brak** | `/usr/bin/make` |
| Compiler jądra | `x86_64-w64-mingw32-g++` | `x86_64-linux-gnu-g++` 11.4 (`CROSS ?= x86_64-linux-gnu-`) |
| `grub-mkrescue`, `xorriso`, `mtools` | brak | **są** → `make iso` działa |
| `libasan` / `libubsan` | brak | **są** (gcc 10 i 11) → F1 §7 „NOT RUN” do zamknięcia |
| QEMU | 11.1.0 w `C:\Program Files\QEMU` (WHPX), poza PATH | 6.2.0 + `/dev/kvm` (root) |
| Testy hosta C++ | działają, budować bez `-fsanitize` | działają z sanitizerami |

Reguła robocza: **P0 cały w WSL** (bez dotykania jądra), **P1+ = build i start w WSL,
oglądanie okna na Windows** (`runwindows.ps1 -Mode 2`). `make -n iso` w WSL przechodzi
(KOD=0), więc żaden krok poniżej nie jest zablokowany środowiskowo.

## 2. P0 — domknięcie F1 (zero zmian w jądrze, ~½ dnia) — **ZAMKNIĘTY 2026-12-13**

| # | Poprawka | Gdzie | Kryterium |
|---|---|---|---|
| P0.1 | **ZROBIONE** — testy F1 pod ASan/UBSan w WSL | `make test-kontenery-host` | `kontener_manifest: 137 PASS, 0 FAIL`, `kontener_archiwum: 47 PASS, 0 FAIL`, dwa `OBIEG OK`, `test_ochrona_sciezek_host: 51 checks, 0 failed`, KOD=0, build `-Wall -Wextra -Wpedantic` bez ostrzeżeń |
| P0.2 | **ZROBIONE 2026-12-13** — [test_kontener_archiwum_host.cpp:185](file:///F:/GitHub/BursztynOS/testy/test_kontener_archiwum_host.cpp#L185) mierzy różnicę: ten sam archiwum, raz z domyślnym predykatem galerii, raz z jawnym | [test_kontener_archiwum_host.cpp:138](file:///F:/GitHub/BursztynOS/testy/test_kontener_archiwum_host.cpp#L138) | 4 wpisy (`zasoby~..~ikona.png`, `..~ikona.png`, `zasoby~..~..~ikona.png`, `a~..~b~c.png`): `nazwa_poprawna` + `rozszerzenie_obrazu` = true i archiwum `Blad::OK` (2 wpisy) **bez** predykatu; **z** predykatem → `Blad::Rozszerzenie`. Plan zakładał `zasoby~..~opis.txt` — ten przypadek się do różnicy nie nadaje, bo pada na `.txt` przez białą listę rozszerzeń, nie przez `..`; to samo zjawisko test nazywa wprost (`R12: ... z '.txt' pada na rozszerzeniu`) |
| P0.3 | **ZROBIONE 2026-12-13** — te same cztery nazwy na warstwie decyzji ścieżki jądra: [test_ochrona_sciezek_host.cpp:46](file:///F:/GitHub/BursztynOS/testy/test_ochrona_sciezek_host.cpp#L46) | [Makefile:3728](file:///F:/GitHub/BursztynOS/Makefile#L3728) (`test-ochrona-sciezek-host`) | `PASS test_ochrona_sciezek_host: 51 checks, 0 failed`. Udowodnione: `sciezka_kanoniczna("/kontenery/mikro-edytor.uak/<wpis>")` = **true** dla każdej ucieczki, więc broną jest predykat bundli, a nie translacja; sześć aliasów (`/kontenery/../`, `//kontenery`, `/kontenery/./`, `/kontenery/x.d/../../jadro/x`) odrzucone przez `zapis()`; stan `/kontenery` **mierzony i wypisywany**, nie zaszyty w asercji: dziś `R12/P1.3 OTWARTE`, po P1.3 wiersz sam zmienia się na `KONTENERY CHRONIONE` |
| P0.4 | **ZROBIONE 2026-12-13** — decyzja „dodać”, koszt 1 plik: `kontenery/mikro-edytor.uak/ikona.png` (742 B, 128×128 RGBA, depth=8 ctype=6 interlace=0, CRC chunków przeliczone) | [Makefile:3677](file:///F:/GitHub/BursztynOS/Makefile#L3677) (prerekwizyt celu) | bundla tier N: `spakowano 5 plikow, 6032 B`, `OBIEG OK: 5 plikow bajt w bajt`, sha256 `29e4e8436edc6797`; walidator i `GaleriaPak::parsuj` przyjmują, layout §3 i realne drzewo zgodne w obu bundlach |
| P0.5 | **ZROBIONE 2026-12-13** (sprawdzone, bez zmian) — konwencja zgodna z resztą repo: [Makefile:2790](file:///F:/GitHub/BursztynOS/Makefile#L2790) `test-grajek`, `:3389` `test-bsf2-host`, `:3173` `test-security-host` to te same agregaty „prerekwizyty bez recepty” | [Makefile:3705](file:///F:/GitHub/BursztynOS/Makefile#L3705) | `make test-kontenery-host` = 5 celów (`manifest`, `archiwum`, `obieg`, `tier-v`, `ochrona-sciezek`), każdy pojedynczo wywoływalny i każdy z członem `-host`; do agregatu dołączony `test-ochrona-sciezek-host`, bo decyzja ścieżki kontenera jest ustaleniem jądra, nie narzędzia |

Rollback P0: `git checkout` tylko plików testowych oraz `kontenery/mikro-edytor.uak/ikona.png`; nic nie zmienia semantyki jądra — liczby bundli tier N
(6032 B, sha256 `29e4e8436edc6797`) wracają wtedy do 5268 B/4 plików, a bundla tier V (`11923 B`, `0049e13e6ba36e01`) ani drgnie.

## 3. P1 — F2: rejestr + widok ścieżek + prywatny `/dane` (jądro, ~2–3 dni)

Bez tego kroku nie ma izolacji, więc nie ma „podwalin” — tylko format.

1. **Rejestr `/system/konfig/kontenery.cfg`.** Źródło prawdy o polityce (N2). Parser:
   **ten sam** `jadro/kontener/kontener_manifest.h`, dodany do `JADRO_INCLUDES` i do listy
   jednostek buildu. Wzorzec „tabeli zamkniętej, nigdy z manifestu na dysku” jest już w repo:
   [uruchamianie_polityka.h:31](file:///F:/GitHub/BursztynOS/jadro/bws/uruchamianie_polityka.h#L31)
   — rejestr kontenerów go powtarza, bo manifest w `/programy` ma etykietę PZB 4 i może go przepisać
   zwykły proces z `PRAWO_PLIKI_ZAPISZ`.
2. **Widok ścieżek kontenera** w `psf_przetlumacz_sciezke_slotu`
   ([psf.cpp:2194](file:///F:/GitHub/BursztynOS/jadro/fs/psf.cpp#L2194)), wywołania
   `:2241`, `:4667`, `:4914`. Kolejność: `bezpieczna_sciezka` → widok kontenera (PZB ≥ 4) →
   slot A/B. Warunek wejścia: proces ma `kontener_id != 0`, inaczej stara ścieżka bez zmian.
3. **Ochrona drzewa** — `/kontenery` **nie jest** na liście chronionej
   ([ochrona_sciezek.h:45-49](file:///F:/GitHub/BursztynOS/jadro/bws/ochrona_sciezek.h#L45)):
   dopisać `segment_prefiksu(sciezka, "/kontenery")` oraz osobno zezwolić zapis **tylko**
   w `/kontenery/<id>.d/` właściciela. Bez tego każdy proces z `PRAWO_PLIKI_ZAPISZ` podmienia
   bundlę, z której system później startuje aplikację.
4. **Prywatny `/dane`** z `mapowania = ["/dane=uzytkownik", "/zasoby=readonly"]`: dwa nowe
   przedrostki w translacji, reszta przez istniejący PSF w RAM.
5. **Flaga wdrożeniowa** (wymóg odwracalności): `bursztyn.kontenery=0|1` w linii komend GRUB,
   **domyślnie 0** → przy `0` kod ścieżek zachowuje się dokładnie jak dziś.

Kryteria akceptacji P1:

- test hosta: translacja `/dane/x.txt` dla kontenera `mikro-edytor` →
  `/kontenery/mikro-edytor.d/x.txt`, dla procesu bez kontenera → bez zmian;
- test hosta: `..` po translacji nie istnieje, zapis do `/kontenery/*.uak` odrzucony;
- `make iso` w WSL, start QEMU: log bez nowych błędów, pulpity i aplikacje działają jak przed
  (`bursztyn.kontenery=0`), a przy `=1` widać zamontowany widok;
- porównanie czasu startu pulpitu: `desktop_ready_time_us` nie rośnie o więcej niż ~2%
  (baseline dzisiejszy: **6 572 325 µs**).

Rollback P1: flaga na `0` przywraca stare zachowanie bez revertu; `git revert` commita z
translacją nie rusza formatów danych.

## 4. P2 — F3: tier N uruchamialny, ikona widoczna (jądro, ~3–4 dni)

Dopiero po P1 ma sens. Zakres:

1. **BWS 112/113** (`BWS_KONTENER_START`, `BWS_KONTENER_STATUS`) w dispatcherze
   ([syscalls.cpp:3957](file:///F:/GitHub/BursztynOS/jadro/bws/syscalls.cpp#L3957) — rejon
   `case 33`), numery z `bws_api.h:165`; rezerwacja 114–117 (tier S) i 118–121 bez kolizji.
   Strażnik numeracji: `static_assert` na `BWS_PIERWSZY_WOLNY == 112` + test, że 112/113 nie są
   już wolne.
2. **Prawa**: `PRAWO_KONTENER = UINT64_C(1) << 11`, `PRAWO_KONTENER_GOSC = 1 << 12` w
   [pzb.h:68-72](file:///F:/GitHub/BursztynOS/jadro/bws/pzb.h#L68); wpisanie ich do masek poziomów
   (`:99`, `:103`, `:117`) wyłącznie dla `PZB_KONTENER`, oraz do zbioru nazw w loaderze
   ([loader.cpp:1923-1942](file:///F:/GitHub/BursztynOS/jadro/fs/loader.cpp#L1923)) — dziś zna
   dziesięć, więc `uprawnienia = ["kontener"]` jest po cichu odrzucane.
3. **Montowanie bundli**: `GaleriaPak::parsuj` z **jawnym** predykatem UAK (R12), ścieżka startowa
   liczona centralnie (`kontener_manifest.h:663`), limit `opis.aplikacji` 2047 B pilnowany też
   po stronie jądra, nie tylko narzędzi.
4. **Slot = kontener (N1)**: jeden pid na kontener tier N; `PZB_MAKS_PROCESOW = 16U` zostaje,
   a walidator startu odmawia, jeśli brakuje wolnego slotu — bez cichego wypierania procesów.
5. **Telemetria**: `kontener_id` w PZB + grupowanie w Menedżerze Zadań (BWS 103/104 już czytają
   telemetrię) i `BWS_ZDARZENIE_KONTENER = 31` (najwyższy zajęty to 30, `bws_zdarzenia.h:39`).
6. **Ikona z bundli widoczna**: klucz `ikona` rozpoznawany przez loader, rejestr kontenera
   dopisuje wiersz do `AppIcons` zamiast tabeli `constexpr` być jedynym źródłem
   ([app_icons.h:19](file:///F:/GitHub/BursztynOS/jadro/gui/app_icons.h#L19)), blob PNG przez
   istniejący wzorzec `ikona_*_blob.o` (`Makefile:2667`). Bez tego kroku `ikona.png` w bundli
   zostaje dekoracją (R18).

Kryteria akceptacji P2:

- `mikro-edytor.uak` odpalony **z obrazu ISO** tworzy własne okno (BWS 33/57), jego `/dane`
  jest niewidoczne dla drugiego procesu, a wpis w bundli `zasoby~..~x` nie montuje się wcale;
- zrzut `screendump` pokazuje ikonę Alpine/edytora na pulpicie lub w menu Start;
- Menedżer Zadań grupuje proces po `kontener_id`;
- negatywy: manifest z `poziom_zaufania = 0` w bundli **nie** podnosi praw (prawo z rejestru),
  bundla bez predykatu odrzucana, `pamiec=256MiB` odrzucane przez `Blad::Limity`;
- testy hosta pod sanitizerami + `make test-kontenery-host` + start ISO na QEMU bez
  `[KERNEL-PANIC]`, `[PF]`, `[USER FAULT]` w serialu.

Rollback P2: BWS 112/113 są nowe, więc ich brak nie rusza starych aplikacji; wyłączenie rejestru
flagą cofa system do stanu P1.

## 5. P3 — F4: tier S (strumień klatek) — brama ostrości

Kolejność wymuszona przez pomiar: **najpierw zdecydować, co jest ramką odniesienia**.

- Opcja A: manifest deklaruje **1280×800** (to, co gość realnie wypuszcza) — zero pracy po
  stronie gościa, skalowanie integer-only względem ekranu 1920×1080.
- Opcja B: zostaje 1024×640, a F7 wymusza tryb gościa (`video=1024x640` w linii komend).

Wybrać A dla pierwszego działającego tier S, B zostawić jako docelowy kontrakt. Decyzja pada tu,
nie w F7, bo N3 zabrania naprawiania skali w rysiku. Zakres techniczny: BWS 114/115,
powierzchnia SHM (2 MiB/kafelek, ≤ 4 kafelki, ≤ 16 obiektów SHM/proc), plakietka NIEAKTUALNE,
limity `obrot`/`zaleganie` z `kontener.cfg`.

## 6. P4 — F5: instalacja, odinstalowanie, ekran zgody

Rejestr → `/kontenery/<id>.d/`, kopiowanie obrazu gościa **poza** archiwum (R17: `MAKS_PLIK`
64 MiB i brak rozszerzenia `iso`), weryfikacja `obraz_skrot_sha256` przed startem, ekran zgody
na uprawnienia, grupowanie w Menedżerze Zadań gotowe z P2.

## 7. P5 — F6: `PZB_MAKS_PROCESOW` 16 → 32 — **wymaga zgody właściciela**

Rusza [pzb.h:144](file:///F:/GitHub/BursztynOS/jadro/bws/pzb.h#L144) i zdejmuje
`static_assert(SKLADACZ_MAKS_WARSTW == 16)`
([skladacz_obrazu.h:42,48](file:///F:/GitHub/BursztynOS/jadro/gui/skladacz_obrazu.h#L42)).
To zmiana strukturalna, nie dodanie funkcji: jeden slot = jedna warstwa, więc podwojenie slotów
podwaja pesymistyczną powierzchnię kompozytora. Nie zaczynać bez jawnej decyzji.

## 8. P6 — F7: spike VT-x — **wymaga zgody właściciela**

Wejście ma zmierzone dziś parametry, nie zgadywane: gość 128 MiB wystarcza do powłoki,
ramka 1280×800, obraz 71 303 168 B spoza bundli, `start = "cdrom"`. Wynik `BLOCKED` jest
akceptowalny i ma być zapisany jako wynik, nie jako porażka.

## 9. Co jest „gotowymi podwalinami”

Definicja końca, do której ten plan prowadzi:

- [x] P0.1 testy F1 czyste pod ASan/UBSan (WSL, 2026-12-12)
- [x] P0.2–P0.5 luka R12 opisana asercją i różnicą pomiaru (WSL, 2026-12-13): `Blad::OK` bez predykatu ↔ `Blad::Rozszerzenie` z predykatem, 47 PASS w archiwum, 51 checks ochrony ścieżek, ikona tieru N w bundli
- [ ] P1: rejestr kontenerów, widok ścieżek, prywatny `/dane`, `/kontenery` pod ochroną, flaga
- [ ] P2: tier N startuje z ISO, okno własne, ikona widoczna, telemetria i Menedżer Zadań wiedzą,
      że to kontener, negatywy odrzucane
- [ ] dokumentacja: `kontenery-uak.md` §1 pokazuje F2 i F3 jako ZROBIONE z dowodami

P3 (tier S) i P6 (tier V) są **następstwem** podwalin, nie ich częścią: bez działającego tier N
nie ma czym porównać, czy strumień klatek jest ostry i czy budżet slotów trzyma.

## 10. Mapowanie ryzyk na kroki

| Ryzyko | Krok, które je zamyka |
|---|---|
| R12 (predykat niepodany = ucieczka z bundli) | **P0.2 i P0.3 zamknięte 2026-12-13** (różnica pomiarowa, nie opis); zostaje P2.3 — jawny predykat w jądrowej ścieżce montowania |
| R13 (`opis.aplikacji` > 2047 B ucięty po cichu) | P0.1 (już zawężone), P2.3 (limit w jądrze) |
| R14 (`linia 0` myli przy diagnozie) | P0.5 (walidator wypisuje pole) |
| R15 (`~` w nazwie dla narzędzi zewnętrznych) | P0.4 (ikona w bundle tier N: plik o normalnej nazwie) — reszta w P4 |
| R16 (budżet RAM od sufitu, nie od wolnych ramek) | P1.2, P3 |
| R17 (obraz gościa poza bundlą) | P4 |
| R18 (ikona dekoracyjna) | P2.6 |
| R19 („przeszedł walidator” = „działa”) | P2 kryteria na ISO, nie na narzędziach |
| R20 (1280×800 vs 1024×640) | P3 (decyzja A/B) |
