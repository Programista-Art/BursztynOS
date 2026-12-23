# Faza 6-S.4-R — końcowa weryfikacja cyklu życia SHM (akceptacja)

Data: 2026-12-04. Gałąź `feature/bootloader`, HEAD `b848295ee60d8aeb323fc8bc6e2e87cd96c27160` (commit właściciela 6-S.4).
Zakres: przegląd źródeł, poprawki diagnostyki, kompilacja (GCC/G++ 13), ISO, **jedna** sesja KVM `kvm-2`.
Bez commitów, bez nowych gałęzi; zmiany pozostają w drzewie roboczym do decyzji właściciela.

> CLAIM IS NOT PROOF · EXECUTION IS NOT OUTCOME · UNKNOWN IS VALID

## 0. Podsumowanie werdyktów

| Obszar | Wynik |
|---|---|
| kvm-1 (historyczny, 6-S.4) | **FAIL** `sprawdzen=51 bledow=2` — zachowany bez zmian; przyczyna: błędne oczekiwanie sterownika diagnostycznego |
| kvm-2 (ten kamień) | **PASS** — werdykt jądra `[6S4-KVM] WYNIK PASS sprawdzen=68 bledow=0` (51 pierwotnych + 17 dodanych, żadne nie usunięte) |
| Jądro w RAM == ELF diag | PASS (segmenty R/RE/R identyczne; RW pominięty z założenia) |
| Audyt globalny W+X / aliasy | PASS (0 we wszystkich kategoriach, 3 przestrzenie) |
| WP / NXE / SMEP / SMAP | PASS (CR0=0x80010033, CR4=0x300668, EFER=0xd01) |
| Testy hosta 6-S.4 | PASS 1102/0 (historycznie 1057/0, zachowane jako podzbiór) |
| Kampania mutacji | PASS 15/15 wykrytych (H0 wykryty, 75 asercji), 0 przeżyłych, 0 niepoliczonych |
| Tożsamość jądra produkcyjnego | PASS stripped `275932ed…ffed9a` (bez zmian) |
| Audyt stosu | PASS (max 5536 B < 6144 B; progi bez zmian) |
| Przegląd tożsamości mapowań | brak potwierdzonego defektu produkcyjnego; luka obrony w głąb (PARTIAL) |
| Odmowa aktywnej przestrzeni + odroczone sprzątanie (natywnie) | **NOT RUN** natywnie (nieosiągalne bez stanu niebezpiecznego); pokryte na hoście |
| Bilans ramek | PASS dla wycieku (przebieg rozgrzany Δ=0); przypisanie 3. tablicy na region **PARTIAL** |
| Zasoby | PASS (bez High/Max/OOM, straznik nie przerwał) |

Stan programu bez zmian: **ZT-12 otwarte, 6-R PARTIAL, TCG BLOCKED, Faza 8 niezaimplementowana, gotowość produkcyjna niepotwierdzona.**

## 1. Linia bazowa

- Drzewo przed pracą: czyste na `b848295`. Po pracy zmienione (niezatwierdzone):
  `Makefile`, `jadro/rdzen/kernel.cpp` (tylko blok `#if BURSZTYN_DIAG_SHM_6S4`), `narzedzia/brb/mutanty_6s4.py`,
  `narzedzia/brb/sesja_6s4.py`, `testy/test_6s4_cykl_shm_host.cpp`; nowy `jadro/rdzen/diag6s4_wyrocznia.h`; ten raport.
- Dowody kvm-1 nienaruszone: `.brb-build/6s4/sesje/kvm-1/`, `.brb-build/6s4/diag-src`, `.brb-build/6s4/iso/` (skróty w §11).
- kvm-2 zapisano do nowego katalogu `.brb-build/6s4/sesje/kvm-2/` (harness odmawia istniejących katalogów sesji).

## 2. Poprawki diagnostyki

### 2.1 Pierwotne nieudane asercje (kvm-1)

```
[6S4-KVM] BLAD licznik-przestrzeni a=0x1 b=0x1      (scenariusz C)
[6S4-KVM] BLAD licznik-przestrzeni a=0x1 b=0x1      (scenariusz D)
```
Sterownik oczekiwał `przestrzenie0 - 1`, gdzie `przestrzenie0` zmierzono **przed** uruchomieniem procesu. Poprawny
cykl to N → N+1 → N. Wartości z kvm-1 (`a=1`, czyli N) pokazują, że jądro zachowywało się poprawnie, a błędne było
oczekiwanie. Potwierdzone ponownym odczytem źródła migawki `.brb-build/6s4/diag-src/jadro/rdzen/kernel.cpp`.

### 2.2 Poprawiona semantyka (bez osłabiania)

- `diag6s4_wyrocznia.h` — czysta funkcja `ocen(CyklPrzestrzeni)` z bitami: `LICZNIK_ZYWY` (≠N+1), `LICZNIK_PO` (≠N),
  `ZAREJESTROWANA_ZYWY` (ta konkretna przestrzeń niezarejestrowana za życia), `ZAREJESTROWANA_PO` (nadal
  zarejestrowana po sprzątaniu), `WSKAZNIK` (brak wskaźnika). Sprawdzana jest **tożsamość** przestrzeni
  (`VmmDiagPrzestrzenZarejestrowana(wskaźnik)`), nie tylko licznik zbiorczy.
- Zachowane nazwy pierwotne `licznik-przestrzeni` i `brak-zarejestrowanej-przestrzeni` (z poprawionym oczekiwaniem N);
  dodane `licznik-przestrzeni-zywy`, `przestrzen-zarejestrowana-zywa`, a w scenariuszu A/B pełna sekwencja
  N, N+1, N+2, N+1, N wraz z rejestracją każdej przestrzeni i zachowaniem przestrzeni B po zakończeniu A.
- Kolejność obliczeń: wszystkie oczekiwania (`czekaj`) wykonywane najpierw, wartości zapisywane do zmiennych
  lokalnych, dopiero potem `sprawdz(...)`. Usunięty problem nieokreślonej kolejności argumentów (kvm-1 drukowało
  np. `A-obiekt-i-dwa-mapowania a=0` sprzed oczekiwania). W kvm-2 wszystkie wartości a=/b= opisują stan oceniany.
- Fikstura negatywna: na hoście 6 przypadków wyroczni (OK, wyciek, wyciek z podmianą, nigdy niezarejestrowana,
  dawne oczekiwanie kvm-1 — wykrywane jako błąd, brak wskaźnika); natywnie `wyrocznia-wykrywa-wyciek-przestrzeni`
  (`a=0xa` = `LICZNIK_PO|ZAREJESTROWANA_PO`).
- Pliki fikstury (`s6s4a..d.bur`) zapisywane raz **przed** migawką bazową (`przygotowanie-plikow-fikstury`).
- Dodane bezpieczne natywne odmowy VMM (sprawdzone w źródle: odmowa przed jakąkolwiek modyfikacją):
  `VmmZniszczPrzestrzenProcesuSprawdzona(nullptr | baza | niezarejestrowany)` = 2,2,2;
  `VmmOdmapujStroneWspoldzielonaWPrzestrzeni(nullptr z PID 0 | niezarejestrowany)` = −1,−1.

### 2.3 Dodane asercje (17; 51 pierwotnych zachowanych)

| Nazwa | Liczba | Cel |
|---|---|---|
| przygotowanie-plikow-fikstury | 1 | pliki przed migawką bazową |
| vmm-odmowy-zniszczenia-null-baza-niezarejestrowana | 1 | brak wyboru złej przestrzeni |
| vmm-odmowy-odmapowania-null-niezarejestrowana | 1 | jw. dla odmapowania |
| wyrocznia-wykrywa-wyciek-przestrzeni | 1 | negatyw wyroczni |
| A-licznik-przestrzeni-zywy, A-przestrzen-zarejestrowana-zywa | 2 | N+1, tożsamość A |
| B-licznik-przestrzeni-zywy, B-przestrzen-zarejestrowana-zywa | 2 | N+2, tożsamość B ≠ A |
| licznik-przestrzeni-po-A, B-przestrzen-zachowana-po-A | 2 | N+1, B nienaruszona |
| licznik-przestrzeni-po-B | 1 | powrót do N |
| licznik-przestrzeni-zywy, przestrzen-zarejestrowana-zywa | 2+2 | C i D za życia |
| powtorka-wszystkie-sprzatniete, powtorka-bez-naruszen-i-wyciekow | 2 | przebieg rozgrzany |

Werdykt nie jest zakodowany: `WYNIK` liczy się z liczników `sprawdzen/bledow` w jądrze.

## 3. Przegląd tożsamości mapowań

`VmmOdmapowanieShm::odmapuj` sprawdza VA rekordu i bity `U|SHARED` liścia, **nie porównuje** PA liścia z
`o->fizyczne[p]`. Fikstury hosta (`s_tozsamosc_mapowan`):

| Fikstura | Wynik |
|---|---|
| T1 poprawny liść | usunięty, ramka zwolniona po odmapowaniu |
| T2 prywatny liść pod VA rekordu | stan terminalny; rekord, ramka i obcy liść zachowane |
| T3 liść U\|SHARED z ramką obiektu Y | liść usunięty, X zwolnione, Y zachowane (`mapowania==1`), brak naruszenia |
| T3b podwójna niespójność | wyrocznia wykrywa dokładnie 1 przedwczesne zwolnienie — **luka obrony w głąb** |
| T4 brak liścia po częściowym sprzątaniu | sprzątanie kończy się poprawnie |
| T5 niezarejestrowany cel | brak zwolnienia |
| T6 nullptr w ścieżce nieaktywnej | VMM nie jest wołany; wrapper z bazą CR3 → −1 |

Osiągalność produkcyjna: liście `U|SHARED` tworzy wyłącznie `shm_map` pod VA = baza + slot × `SHM_SLOT_STRIDE`
(unikalny slot, wycofanie przy częściowej porażce), rekord żyje dłużej niż liść. Stan T3/T3b wymaga naruszenia tych
niezmienników — **nieosiągalny w produkcji**; brak potwierdzonego defektu, więc brak STOP. Żaden niepoprawny cel nie
wybiera przestrzeni aktywnej (nullptr tylko w ścieżce samozakończenia z `aktywny_cr3=true`). Rekomendacja
utwardzenia (NIE zaimplementowana): w `odmapuj` porównać PA liścia z `o->fizyczne[p]` i zwrócić `Blad` przy
niezgodności.

## 4. Semantyka porażek i ponowień

- Stan terminalny: slot pozostaje `PROCES_KONCZACY`; uruchamialny jest tylko `PROCES_GOTOWY`; wybudzenia przechodzą
  tylko ze stanów BLOCKED; `PROCES_PUSTY` ustawia wyłącznie reaper (`scheduler.cpp:698`) i wycofanie spawnu loadera.
  Slot terminalny nie wraca do puli — **ryzyko wyczerpania**: każdy zajmuje 1 z 16 slotów (`MAKS_PROCESOW`).
- Etapy zakończone nie wykonują się ponownie (host: `ponowienia-bez-podwojnego-liczenia`, M3b/M4 wykryte);
  `zazadaj_zakonczenia_impl` nie uzbraja ponownie slotu terminalnego.
- Ograniczone ponowienia SHM/przestrzeni (64) ≠ oczekiwanie BWS/PCM (oddzielny mechanizm, bez zmian).
- Zegar: rzeczywiście **250 Hz** (`[TIMER] Scheduler=250 Hz`, `timer_scheduler_hz()`), reaper przy każdym wejściu
  schedulera (tyk i dobrowolne oddanie). 64 próby to **≤ ~256 ms**, krócej przy oddaniach. Raport 6-S.4 i komentarz
  `sprzatanie_procesu.h` („ok. 0,64 s przy 100 Hz”) są nieścisłe; komentarza nie zmieniano (zakaz zmian produkcji).
- Brak automatycznego odzyskiwania, semantyka IPC/SHM/generacji bez zmian.

## 5. Bilans ramek fizycznych (kvm-2)

Migawki (po przygotowaniu plików, przed pierwszym uruchomieniem):

| Migawka | wolne | wolne < 1 GiB | tablice netto | regiony | zapieczętowane | heap B | przestrzenie |
|---|---|---|---|---|---|---|---|
| baza | 461953 | 206916 | 407 | 2 | 94 | 8230112 | 1 |
| po A/B | 461947 | 206910 | 413 | 4 | 94 | 8230112 | 1 |
| po przebiegu 1 | 461947 | 206910 | 413 | 4 | 94 | 8230112 | 1 |
| po przebiegu 2 (rozgrzany) | 461947 | 206910 | 413 | 4 | 94 | 8230112 | 1 |

- Przebieg 1: Δwolne = −6 = Δtablice_netto +6, Δregiony +2. Ramki SHM (2+1+3) zwolnione w całości, ramki prywatne,
  stosy jądra i przestrzenie wróciły (`[VMM] po zniszczeniu wolne_ramki=461931` stabilne w każdym cyklu), heap Δ=0,
  kwarantanna 0, PSF/RAM-dysk poza bilansem (pliki przed bazą). Ubytek to trwałe tablice stron po aktywacji dwóch
  nowych regionów strefy kodu (rozbicie liści 2 MiB nigdy nie jest scalane — zachowanie projektowe).
- Przebieg 2 (identyczne scenariusze): **wszystkie Δ = 0** → brak wycieku na cykl.
- Przypisanie 3 tablic/region: ze źródła (`aktywuj_region`) wynikają 2 trwałe w bazie (HHDM + tożsamość); trzecia nie
  została rozstrzygnięta odczytem źródła — **PARTIAL/UNKNOWN**.
- kvm-1 (461954 → 461951, Δ=−3): pliki pisane w trakcie przebiegu (PSF w bilansie) i inna liczba aktywacji regionów;
  wobec braku migawek etapowych w kvm-1 dokładny rozkład pozostaje **UNKNOWN**; kvm-2 zastępuje go pomiarem.
- Zakres licznika: `pmm_pobierz_wolne_ramki` liczy całą bitmapę 4 GiB (`dostepne=516110`), a `ZaalokujRamke`
  przydziela tylko < 1 GiB. Alokowalne wolne: **206916** ramek (~808 MiB); 255037 wolnych ramek powyżej 1 GiB jest
  nieosiągalnych dla alokatora. Dla budżetu 6-S.5b należy używać liczby < 1 GiB.

## 6. Toolchain

- Wszystkie ścieżki budowy: `x86_64-linux-gnu-gcc-13`/`g++-13` (prod: 5× g++-13; diag: 123× g++-13, 112× gcc-13;
  audyt stosu: g++-13; testy hosta: g++-13; mutacje: `g++-13 (Ubuntu 13.4.0-10ubuntu1) 13.4.0`). 0 wywołań domyślnego gcc/g++.
- **Osobna poprawka** `Makefile`: nowa zmienna `NAPISY_POWITANIA_HOSTCXX ?= g++` w recepturze
  `generuj_napisy_powitania` (wcześniej brak zmiennej kompilatora hosta). Generator g++-13 daje nagłówek bajtowo
  identyczny z wersjonowanym `jadro/gui/napisy_powitania_dane.h` (sha256 `95b96771…2298c6a`); w budowie diag
  nagłówek identyczny. `programy/husarz/work.h` nietknięty.

## 7. Wyniki hosta

| Test | Wynik |
|---|---|
| test_6s4_cykl_shm_host | 1102 ok / 0 fail, `naruszenia_zwolnien=0` |
| test-4cs2-ramki-kodu | 12 PASS / 0 FAIL |
| test-4cs-wx | 124 / 0 (z ELF `R4CS_JADRO_ELF`; uruchomienie z niewłaściwą ścieżką ELF dało 116/1 — błąd wywołania, nie kodu) |
| test-zakonczenie-procesu | 4063 / 0 |
| test-vmm-synchronizacja | 10752 / 0 |
| test-vmm-zakres | 113 / 0 |
| test-punkt-zwrotu-syscalla | 34 / 0 |
| test-file-watch | 28/28 |
| test-r1a-pamiec / r1b-wejscie | 507/0, 195/0 |
| test-kursor-rozciagania | rc=0 (brak linii podsumowania) |

Testy 6-S.4 kompilują produkcyjne nagłówki `shm_obiekty.inc`, `sprzatanie_procesu.h`, `vmm_odmapowanie_shm.h`.
`zniszcz_hierarchie_procesu` jest lustrem; poza pokryciem mutacji hosta: `VmmZniszczPrzestrzenProcesuSprawdzona`,
wrapper rejestracji/blokady `VmmOdmapujStroneWspoldzielonaWPrzestrzeni`, klej Ops schedulera — weryfikowane
natywnie w kvm-2 (identyczny kod maszynowy w prod i diag, §8).

## 8. Mutacje

`mutanty_6s4.py` (lista źródeł uzupełniona o `diag6s4_wyrocznia.h`, bez tego budowa się nie udawała — 15× „niepoliczone”,
co poprawnie **nie** zostało policzone jako zabicia). Wynik: oryginał przeżył; 15/15 wykrytych asercjami
(H0 75, M1 56, M2 11, M3 7, M3b 8, M4 10, M5 5, M6 5, M7 205, M8 3, M9 7, M10 19, M11 1, M12 5, M13 6);
0 błędów budowy/timeoutów; drzewo niezmienione; 35,9 s, RSS 173 MiB.

## 9. kvm-2

- Warunki: MemAvailable 4943 MiB (≥ 4096), brak innego QEMU, `query-kvm` enabled=true present=true, S3 włączone,
  brak konfiguracji TCG, dyski instalacyjne nietknięte (tylko prywatna kopia OVMF_VARS), ISO po sesji NIEZMIENIONE.
- Rozruch 15,6 s, test 38,9 s, łącznie 40,2 s, kod QEMU 0, brak timeoutów VirtIO.
- Scenariusze PASS: wymuszone zakończenie twórcy A przy żywym B (liście A usunięte przed zwolnieniem, ramki zajęte
  w PMM, `mapowania==1`, licznik B rósł 0x1b→0xd6, wzorce nienaruszone); ostatni uczestnik B (2 ramki zwolnione
  po usunięciu liści); C (#PF Ring 3, 1 ramka); D (zwykłe zakończenie bez unmap, 3 ramki). `brak-odmow-straznika-PMM`,
  0 zwolnień zmapowanej ramki, PID-y wracają do `PROCES_PUSTY` dopiero po sprzątaniu (A=2 ponownie użyty przez C
  po zwolnieniu slotu — brak przedwczesnego użycia).
- Odmowa aktywnej przestrzeni w reaperze: **NOT RUN** natywnie — reaper pomija `stary_pid`, więc stan nie jest
  osiągalny bez instrumentacji wymuszającej stan niebezpieczny; pokrycie: host (`odroczone-zniszczenie-aktywnej`, M9).
- Ochrona: CR0.WP, EFER.NXE, CR4.SMEP, CR4.SMAP aktywne na pulpicie i na końcu; audyt globalny 0 W+X, 0 aliasów.

## 10. Zasoby

| Faza | Szczyt scope | min MemAvailable | High/Max/OOM | Straznik |
|---|---|---|---|---|
| przygotowanie (budowa diag + ISO) | 2188 MiB | 4236 MiB | 0/0/0 | nie przerwał |
| kvm-2 (QEMU + weryfikacja po) | 495 MiB | 4529 MiB | 0/0/0 | nie przerwał |

QEMU VmHWM 351712 kB; budowa diag max RSS 343932 kB, 1:05; limity scope bez zmian
(MemoryHigh=2816M, MemoryMax=3G, MemorySwapMax=256M, CPUQuota=300%). Weryfikacja po stronie hosta zakończona.

## 11. Skróty SHA-256 i pochodzenie

| Artefakt | SHA-256 |
|---|---|
| prod stripped (bieżący, bez zmian) | `275932ed38b846ed6fa490f60360cd1d45ee701cd8b54976760042ca73ffed9a` |
| prod ELF `system_operacyjny.bin` (bieżący; ELF różni się tylko debug/liniami) | `203e024720dfcbb8444fc4aaf10bddce536b1689e91ab9dba2e8a068f6c4eaa0` |
| kvm-1 diag ELF | `c5716d5a54f506ea204d06b716c4d64354d27cc6474594b80943498446e6b5e5` |
| kvm-1 jadro-diag.stripped | `7e95df325380191b899f72afaa1f222cdd586a2c5e4e11f75b98ce0b2ef2b487` |
| kvm-1 ISO | `15c8719feb62abd7641659feb632309c7357ea64fe0a39fd85b0fd595c933318` |
| kvm-1 com1.log / sesja.json | `f07a7001…cbb1b4` / `fae73c27…6ddb6112` |
| kvm-2 diag ELF `.brb-build/6s4r/diag-src/system_operacyjny.bin` | `2060ab78bcfa41edcbcc1ee213f1b9683b0a211f3c20b40a49bd00d54da7705e` |
| kvm-2 jadro-diag-6s4r.stripped | `ca8c3146c2772c9ddb6e3f9aace98ad6841dc79dacc173d0984bf2ff12c9ca2c` |
| kvm-2 ISO `BursztynOS-BRB-6s4r-diag.iso` | `ef24cf1b856fab0308332628dc6b1941e5cf633453f4412c89c508280b8d7de5` |
| kvm-2 com1.log / sesja.json | `14fcf69ef345ac32847a33f457f63af6fc3a98f6e12e17974964eecef7bcf622` / `70b266043ee58554f5f1b5fd5a1fabaf11b3d7c5ff5b4794458d0cbb036a7d38` |
| brb-x64.efi | `b91f40441b3316c164596b6356d676fc5263d3940e1b1e8178fccb5960aeb62c` |
| tapety.pak | `ffa3092541786c066b4121354ad0f81d84f6e3da26268546b0e1b3bd64e432e1` |
| BOOTX64.EFI (instalator) | `30d596b7fe3eebab917da381edff280744b14854d573b226ef421721b8b2a06e` |
| diag6s4_wyrocznia.h | `0aa49a3a65c336ffa1ad3a1c9ae086f9274bb4ed26cd9e5771735fdee7155541` |

Pochodzenie diag kvm-2: `git archive b848295` + robocze `kernel.cpp`, `diag6s4_wyrocznia.h`, `Makefile` + fikstura
`narzedzia/fixtures/shm_6s4_program.cpp` jako `programy/test/test.cpp`; `CXX="x86_64-linux-gnu-g++-13 -DBURSZTYN_DIAG_SHM_6S4=1"`.
Diagnostyka nie zmienia kodu produkcyjnego: `scheduler.o .text` identyczne prod/diag; znormalizowany kod
`VmmOdmapujStroneWspoldzielonaWPrzestrzeni`, `VmmZniszczPrzestrzenProcesuSprawdzona`, `bws_nowoczesne_odmapuj_shm_procesu`,
`bws_nowoczesne_posprzataj_proces` identyczny w obu ELF.

## 12. Inwentarz przechowywania (nic nie usunięto)

| Ścieżka | Rozmiar | Klasa |
|---|---|---|
| `.brb-build/6s4/sesje/kvm-1`, `kvm-2` | 3,5 MiB | **niezastępowalne** (logi COM1, sesja.json, zrzut ekranu, audyt) |
| `.brb-build/6s4/iso`, `.brb-build/6s4r/iso` | 49 + 49 MiB | dowód (ISO/stripped dokładnie uruchomione); odtwarzalne tylko przy identycznych wejściach |
| `.brb-build/6s4/diag-src/system_operacyjny.bin`, `.brb-build/6s4r/diag-src/system_operacyjny.bin` | 14 MiB każdy | **zachować** (weryfikacja RAM↔ELF, symbole) |
| `.brb-build/6s4/diag-src/jadro/rdzen/kernel.cpp` | mały | **zachować** (dowód błędnego oczekiwania kvm-1) |
| `.brb-build/6s4/{baza-src,diag-src}`, `.brb-build/6s4r/diag-src` (reszta) | ~1,5 GiB każdy, w tym `docs/` 583 MiB, *.o ~35 MiB | odtwarzalne z `git archive` + diff + fikstura |
| `host`, `mutanty`, `prod`, `przed-budowa` | ≤ 23 MiB | pośrednie, odtwarzalne |

Minimum do odtworzenia kvm-1 i porównania bazowego: HEAD `d1706f1`/`b848295`, migawka `kernel.cpp` diag kvm-1,
fikstura, ELF+stripped+ISO kvm-1 i katalog sesji. Rekomendowane (do decyzji właściciela, **nie wykonane**):

```bash
# po akceptacji: zachowaj ELF-y i migawki źródeł diagnostycznych, usuń pośrednie drzewa
mkdir -p .brb-build/6s4-archiwum
cp -p .brb-build/6s4/diag-src/system_operacyjny.bin .brb-build/6s4-archiwum/kvm1-diag.elf
cp -p .brb-build/6s4/diag-src/jadro/rdzen/kernel.cpp .brb-build/6s4-archiwum/kvm1-kernel.cpp
cp -p .brb-build/6s4r/diag-src/system_operacyjny.bin .brb-build/6s4-archiwum/kvm2-diag.elf
rm -rf .brb-build/6s4/baza-src .brb-build/6s4/diag-src .brb-build/6s4r/diag-src   # ~4,5 GiB
```

## 13. Odtworzenie

```bash
make -j3 CC=x86_64-linux-gnu-gcc-13 CXX=x86_64-linux-gnu-g++-13 NAPISY_POWITANIA_HOSTCXX=g++-13 system_operacyjny.bin
x86_64-linux-gnu-objcopy --strip-all system_operacyjny.bin /tmp/x && sha256sum /tmp/x       # 275932ed…
make CC=x86_64-linux-gnu-gcc-13 CXX=x86_64-linux-gnu-g++-13 audit-stos-jadra
python3 narzedzia/brb/mutanty_6s4.py .brb-build/6s4r/mutanty .brb-build/6s4r/mutanty-6s4r.json
.brb-build/6s4r/nadzor.sh przygotowanie .brb-build/6s4r/przygotuj.sh    # odmawia, gdy diag-src/iso istnieją
.brb-build/6s4r/sesja.sh kvm-2                                           # odmawia istniejącej sesji
```

## 14. Ograniczenia i ścieżki niezweryfikowane

- Odmowa aktywnej przestrzeni w reaperze — NOT RUN natywnie (tylko host).
- Brak weryfikacji PA w `odmapuj` — luka obrony w głąb, nieosiągalna w produkcji; utwardzenie niezaimplementowane.
- Wyczerpanie slotów przez sloty terminalne — ryzyko udokumentowane, niezmierzone.
- Trzecia tablica stron na aktywowany region strefy kodu — UNKNOWN; rozkład Δ=−3 z kvm-1 — UNKNOWN.
- Jedna sesja, jedna konfiguracja KVM, jeden CPU; brak TCG (BLOCKED), brak sprzętu fizycznego.
- Komentarz „0,64 s przy 100 Hz” w `sprzatanie_procesu.h` pozostaje nieścisły (poprawa poza zakresem).
- ZT-12 otwarte, 6-R PARTIAL, Faza 8 niezaimplementowana, gotowość produkcyjna niepotwierdzona.
  Nie rozpoczęto 6-S.5a/6-S.5b; licznik mapowań 256 KiB nie zaimplementowany.
