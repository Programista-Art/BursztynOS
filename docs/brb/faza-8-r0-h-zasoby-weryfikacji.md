# Faza 8-R0-H: weryfikacja artefaktów bez presji na pamięć podręczną plików (2026-12-03)

Etap korygujący infrastrukturę weryfikacji (narzędzia testowe hosta). Bez zmian kodu produkcyjnego, bez QEMU, bez
kompilacji jądra i BRB, bez przebudowy ISO, bez modyfikacji zaakceptowanych artefaktów, bez commitów.

**Status etapu: PASS** w zakresie infrastruktury (szczegóły: §8). Statusy, których ten etap nie zmienia:

| Obszar | Status |
|---|---|
| Faza 6-R | PARTIAL |
| ZT-12 | otwarte |
| Pełna Faza 8 | nieukończona |
| Drugi rozruch | NOT RUN — czeka na zgodę właściciela (§9) |

## 1. Linia bazowa

| Element | Stan |
|---|---|
| Gałąź | `feature/bootloader` |
| HEAD | **`1878abc0887233deea2e0a6bf0ce583a32bcd0b1`**, a nie oczekiwany `7210d89`. Właściciel zacommitował wyniki 8-R0-K15 o 17:53 (rodzic `1878abc` = `7210d89`). Treść commita zgodna bajtowo z materiałem etapu 8-R0-K15: raport `9950e664…` = kopia w archiwum dowodów, diff `rozruch_8r0.py` identyczny z `rozruch_8r0.py.diff` z archiwum. Zmiany „niezacommitowane” są więc zachowane (w historii). |
| Drzewo na starcie | czyste |
| Zasoby | `MemAvailable` 5308 MiB na starcie, przed każdym pomiarem ≥ 5162 MiB; brak QEMU |

Przeczytane:
- `docs/brb/faza-8-r0-k15-weryfikacja-zintegrowana.md`;
- `narzedzia/brb/rozruch_8r0.py`, `narzedzia/brb/instalacja_brb6r.py`, `narzedzia/brb/straznik_zasobow_6r.py`;
- funkcje `sha`, `target_fingerprint` i `install` w `narzedzia/instalator/qemu_install.py`.

## 2. Przyczyna źródłowa (zmierzona)

**Mechanizm.** Odczyt buforowany (`read()`) pliku wprowadza każdą przeczytaną stronę do pamięci podręcznej plików
(page cache). Strony są przypisywane cgroup procesu, który je wczytał, i liczą się do jej `memory.current`. Dotyczy to
także **dziur plików rzadkich**: jądro wstawia do page cache strony zerowe.

**Pomiar przez `mincore`** (plik rzadki 256 MiB bez danych, ext4):

| Odczyt | Strony w page cache |
|---|---|
| zwykły | 65 536 / 65 536 (256 MiB) |
| przez helper | 0 |

Obraz dysku 4 GiB (np. `k15-kvm2/target.img`, zaalokowane ~64 MiB) czytany w całości wnosi więc do cgroup do 4 GiB
pamięci podręcznej. To więcej niż `MemoryHigh` 2816 MiB scope sesji i 2560 MiB scope agenta.

### 2.1 Ścieżki w scope testowym (procesy uruchamiane w `systemd-run --scope` z limitami sesji)

| Plik:funkcja | Co czytało | Kiedy |
|---|---|---|
| `rozruch_8r0.py:sha()` przez `oryginaly()` | obraz bazowy 4 GiB + sentinel 64 MiB | `uruchom`: przed startem QEMU; w `finally` **po** zakończeniu QEMU; `przygotuj`: 2× |
| `rozruch_8r0.py:sha(NOSNIK)` | nośnik BRB 16 MiB | przed i po QEMU |
| `rozruch_8r0.py:sha(d/'target.raw')` | kopia fikstury negatywnej 4 GiB | `przygotuj`, przed i po QEMU (fikstury negatywne) |
| `rozruch_8r0.py` (profil) | `JADRO_ELF.read_bytes()` — ELF 14 MiB w całości w pamięci anonimowej | przy imporcie |
| `instalacja_brb6r.py` → `qemu_install.sha` | ISO 41 MiB, sentinel 64 MiB (kilkukrotnie w `Q.install`) | instalacja; mały wkład (szczyt scope instalacji 574 MiB, 0 zdarzeń high) — **bez zmian** |

Dowód historyczny (`k15-poz-1`, strażnik):
- scope testowy doszedł do `memory.high` (2815 MiB) od 16:31:50;
- zdarzenia `high` przyrastały **tylko** w dwóch oknach:
  - start harnessu, przed QEMU: 0 → 1006;
  - weryfikacja po wyjściu QEMU: 1006 → 4221, a 5 kolejnych sekund dławienia wywołało przerwanie o 16:35:34;
- w fazie pulpitu i GUI licznik stał w miejscu.

### 2.2 Ścieżki w scope agenta

Ręczne `sha256sum` dużych obrazów w poleceniach agenta (np. weryfikacja integralności 14 artefaktów, w tym trzech po
4 GiB). Skutki:
- **przerwanie instalacji `k15-kvm1`** (8-R0-K15 §4.1): scope agenta miał 2306 MiB pamięci podręcznej z wcześniejszych
  odczytów;
- licznik `high` scope agenta wzrósł z 30 287 (koniec `k15-poz-1`, 16:35) do 43 544 przed pierwszym testem tego etapu.
  Przez cały etap 8-R0-H pozostał na **43 544** — przyrost 0 we wszystkich 7 przebiegach ze strażnikiem.

[WNIOSEK z korelacji czasowej] Przyrost +13 257 pochodzi od końcowego `sha256sum` integralności z 8-R0-K15. To była
jedyna operacja na dużych plikach w tym oknie.

## 3. Helper `narzedzia/brb/skrot_zasobooszczedny.py`

`sha256_pliku(sciezka, *, bufor=1 MiB, okno=16 MiB, zwalniaj=True, toleruj_bledy_fadvise=False) -> (hex, statystyki)`.

**Pełność skrótu:**
- Czyta **każdy bajt logiczny** przez `preadv`, także dziury.
- Nie używa `SEEK_DATA`/`SEEK_HOLE`, próbkowania ani metadanych.
- Wynik równy `sha256sum` (§6).

**Ograniczona pamięć:**
- stały bufor 1 MiB, `POSIX_FADV_SEQUENTIAL`;
- po każdym ukończonym oknie 16 MiB `POSIX_FADV_DONTNEED` tego zakresu, na końcu `DONTNEED` od ostatniej granicy do
  końca pliku (długość 0 obejmuje niepełną ostatnią stronę).

**Błędy nie są przemilczane:**
- Błąd `posix_fadvise` domyślnie przerywa (`BladZarzadzaniaPamiecia`).
- W trybie tolerancyjnym skrót jest liczony dalej, ale błędy trafiają do `statystyki['bledy_fadvise']`, a CLI wypisuje
  je na stderr i kończy kodem 3.
- Zmiana pliku w trakcie (rozmiar, `mtime_ns`, i-węzeł albo liczba bajtów ≠ `st_size`) → `PlikZmienionyPodczasSkrotu`.

**Bezpieczeństwo obsługi plików:**
- tylko zwykłe pliki (`S_ISREG`);
- otwarcie z `O_NONBLOCK`, więc FIFO nie blokuje;
- `O_CLOEXEC`;
- deskryptor zamykany w `finally`.

**Dodatkowe funkcje:**
- `strony_w_cache()` (`mmap` + `mincore`) mierzy faktyczny skutek bez czytania treści;
- `zwolnij_cache()` wykonuje `DONTNEED` całego pliku, a błąd zgłasza wyjątkiem.

**CLI** (wyjście zgodne z `sha256sum`):
- `skrot_zasobooszczedny.py PLIK…`
- `--tylko-cache` / `--tylko-zwolnij`
- `--bez-zwalniania` (tylko do porównań)
- `--statystyki`

**Celowo NIE użyto:**
- globalnego `drop_caches`, `sudo`, `swapoff` ani zmian limitów cgroup;
- `O_DIRECT` (wymogi wyrównania, zależność od systemu plików);
- pomijania dziur (zaufanie do `SEEK_HOLE` zamiast odczytu).

### 3.1 Zmienione ścieżki weryfikacji

**`narzedzia/brb/rozruch_8r0.py`** (+6/−6):
- `sha()` deleguje do `sha256_pliku` — dotyczy `oryginaly()`, nośnika, kopii fikstur i EFI;
- kontrola ELF profilu przez `sha256_pliku` zamiast `read_bytes()`;
- interfejs i semantyka (pełny SHA-256, porównanie z oczekiwanym) bez zmian.

**`narzedzia/brb/straznik_zasobow_6r.py`** (+27/−5), tylko etykiety faz (§4).

**Bez zmian:**
- `instalacja_brb6r.py` i `narzedzia/instalator/qemu_install.py` (ścieżki TCG/KVM i referencyjne), uzasadnienie w §2.1;
- `uruchom_ovmf.py`, limity scope, progi strażnika.

## 4. Cykl życia strażnika zasobów

**Wyznaczanie fazy.** Każda próbka dostaje fazę wyznaczoną z procesów scope testowego (dokładność około 1 s):

| Faza | Znaczenie |
|---|---|
| `przed-qemu` | przygotowanie: QEMU jeszcze niewidziany |
| `qemu` | działa `qemu-system-*` |
| `po-qemu` | QEMU już był i nie działa: weryfikacja po wykonaniu |

**Bez zmian:**
- progi: dławienie `memory.high` 5 s dla scope QEMU i 10 s dla scope agenta, PSI, swap, odzysk, `MemAvailable`, puls;
- reakcja: SIGTERM, potem SIGKILL procesu QEMU, znacznik `BLOCKED (zasoby)`.

**Nowe:**
- `faza=` na końcu każdego wiersza logu (dotychczasowy prefiks wierszy zachowany);
- w wierszu `# PRZERWANIE` faza; przy braku QEMU dodatkowy wiersz „brak procesu QEMU do zatrzymania; wynik = BLOCKED
  (zasoby), nie PASS”;
- znacznik `PRZERWANO` z polami `faza` i `fazy`;
- podsumowanie `# koniec` z `faza_przerwania` i statystykami każdej fazy: próbki, sekundy z high, high, max, oom,
  szczyt `memory.current`, PSI, min. `MemAvailable`.

Presja po wykonaniu nadal jest widoczna i nadal daje BLOCKED. Nie jest przeklasyfikowywana na PASS.

## 5. Testy

### 5.1 Testy jednostkowe helpera

Polecenie: `test_skrot_zasobooszczedny.py`, 19 testów, największa fikstura to plik rzadki 64 MiB.

| Przypadek | ext4 (`.brb-build/8r0-h/tmp`) | tmpfs (`/tmp`) |
|---|---|---|
| plik zwykły (3 MiB + 12 345 B) = `sha256sum` | OK | OK |
| plik pusty = SHA pustego ciągu = `sha256sum`; `strony_w_cache` = (0, 0) | OK | OK |
| plik rzadki 64 MiB, 4 wstawki: = `sha256sum` = niezależny model bajtowy; zmiana 1 bajtu **w dziurze** zmienia skrót | OK | OK |
| granice bufora i okna: 9 rozmiarów (1 … 16·4096+1) × 3 okna; liczba wywołań fadvise = model | OK | OK |
| bez zwalniania: ten sam skrót, 0 wywołań fadvise | OK | OK |
| plik zmodyfikowany (1 bit): inny skrót, nadal = `sha256sum` | OK | OK |
| dopisanie w trakcie → `PlikZmienionyPodczasSkrotu` | OK | OK |
| zmiana treści bez zmiany rozmiaru (mtime) w trakcie → wykryta | OK | OK |
| brak pliku → `FileNotFoundError`; prawa 000 → `PermissionError` | OK | OK |
| katalog → `IsADirectoryError`; FIFO → `ValueError` bez blokady | OK | OK |
| błąd EIO w trakcie odczytu → wyjątek, deskryptor zamknięty | OK | OK |
| deskryptory: `/proc/self/fd` przed = po, w **każdym** teście (`tearDown`) | OK | OK |
| błąd `fadvise` (1., 2., 4. wywołanie), tryb ścisły → `BladZarzadzaniaPamiecia` | OK | OK |
| błąd `fadvise`, tryb tolerancyjny → skrót poprawny, błąd w statystykach (`EINVAL`) | OK | OK |
| `zwolnij_cache` z błędem → wyjątek | OK | OK |
| pomiar `mincore` (szczegóły niżej) | OK | **SKIP** z jawnym powodem |
| CLI: wyjście identyczne z `sha256sum` (2 pliki); brak pliku → kod 1 i pozostałe pliki przetworzone; `--tylko-cache` / `--tylko-zwolnij` | OK | OK |
| **Razem** | **19/19 OK** | **18 OK + 1 SKIP** |

**Pomiar `mincore` na ext4:**
- 8 MiB świeżo zapisane (brudne): 2048/2048 stron, po helperze nadal 2048 — `DONTNEED` nie zwalnia stron brudnych;
- po `fsync`: zwykły odczyt zostawia 2048, helper 0;
- plik rzadki 64 MiB: zwykły odczyt 16384/16384, helper 0.

**Na tmpfs** `DONTNEED` nie zwalnia niczego (pamięć współdzielona), dlatego asercje pomiarowe są tam pomijane.

Log: `.brb-build/8r0-h/test-skrot.log`.

### 5.2 Strażnik z symulowanym QEMU (`test_straznik_fazy.py`): 4/4 PASS

**Konfiguracja:**
- Bez QEMU: proces o nazwie `qemu-system-sim` (`prctl PR_SET_NAME`) tylko śpi.
- Presja to wielokrotny zwykły odczyt pliku rzadkiego 256 MiB w **mniejszej** scope fikstury (MemoryHigh 64M,
  MemoryMax 96M, bez swapu).
- Progi strażnika bez zmian.

| Scenariusz | Wynik | Przerwanie | Fazy (high / sekundy z high / szczyt `memory.current`) |
|---|---|---|---|
| A: brak presji, helper | PASS | brak | przed 0/0/7 MiB · qemu 0/0/15 MiB · po 0/0/8 MiB |
| B: presja w trakcie QEMU, zwykły odczyt | PASS | „dławienie memory.high przez 5 s”, faza **qemu**; symulowany QEMU zakończony SIGTERM (rc −15) | qemu 38 727/5/64 MiB |
| C: presja po QEMU, zwykły odczyt | PASS | to samo, faza **po-qemu**, znacznik `BLOCKED (zasoby)`; QEMU zakończony sam (rc 0) | po 41 461/5/64 MiB |
| D: ta sama weryfikacja po QEMU helperem (19 pełnych skrótów 256 MiB w 10 s) | PASS | brak | po **0**/0/24 MiB |

Log i katalogi: `.brb-build/8r0-h/test-straznik-fazy.log`, `.brb-build/8r0-h/straznik-fazy/{A,B,C,D}/`.

## 6. Pomiary pamięci i równoważność skrótów

Wszystkie pomiary w scope o **limitach sesji 8-R0** (MemoryHigh 2816M, MemoryMax 3G, MemorySwapMax 256M,
CPUQuota 300%) ze strażnikiem. Przed każdym pomiarem: `MemAvailable` ≥ 4096 MiB, brak QEMU, `DONTNEED` badanego pliku
(celowane) i kontrola `mincore` = 0 stron, czyli zimny start. Narzędzie: `pomiar_skrotu_scope.py`.

| Pomiar | Metoda | SHA-256 | Czas | `memory.peak` scope | `file` po | Strony pliku w cache po | `memory.events` high/max/oom | Min. MemAvailable | PSI hosta maks. | Strażnik |
|---|---|---|---|---|---|---|---|---|---|---|
| plik rzadki 256 MiB (syntetyczny, usunięty) | dotychczasowa `sha()` (8 MiB buforowo) | `a6d72ac7…6484` = `sha256sum` | 0,58 s | **283 MiB** | 256 MiB | 65 536 / 65 536 | 0/0/0 | 5162 MiB | 0,02 | bez przerwania |
| ten sam | helper | `a6d72ac7…6484` | 0,55 s | **28 MiB** | 0 | 0 / 65 536 | 0/0/0 | 5168 MiB | 0,01 | bez przerwania |
| **`k15-kvm2/target.img` 4 GiB** (jedyny duży pomiar, tylko odczyt) | helper | **`14be433ece5ca7e85c17b4749d93da97c5b51127b68e67b23551a16a4f69a271`** = zarejestrowany | 8,86 s | **28 MiB** (próbki co 0,25 s: maks. 27 MiB, w tym `file` 16 MiB) | 0 | 0 / 1 048 576 | 0/0/0 | 5164 MiB | 0,00 | bez przerwania; faza `przed-qemu` 0 high |
| odniesienie historyczne `k15-poz-1` (16:31–16:35) | dotychczasowa `sha()` | — | — | **2818 MiB** (`memory.high` osiągnięte) | — | — | high 4221 | 4667 MiB | 0,18 | przerwanie po QEMU |

**Obraz `k15-kvm2/target.img`** (`stat` przed i po identyczny):
- prawa 0444, rozmiar 4 294 967 296 B;
- 130 328 bloków;
- mtime 1796311788, i-węzeł 28967085.

**Równoważność skrótów:**
- testy jednostkowe (§5.1): `sha256sum` i niezależny model bajtowy;
- obraz 4 GiB: skrót zarejestrowany w 8-R0-K15;
- harness (`.brb-build/8r0-h/integracja-harnessu.log`, bez QEMU): `rozruch_8r0.sha()` = `sha256sum` dla nośnika
  `16051365…`, sentinela `88d4b8a9…` i ELF `d693a91b…`;
- kontrola ELF profilu K15 przechodzi;
- bez profilu `sha(nosnik-8r0.img)` = `a3057ec0…` (zachowanie 8-R0 bez zmian).

**Skala na sesję.** Sesja 8-R0 haszuje obraz bazowy 2× (przed i po QEMU). Szczyt z tego źródła spada z ~2,8 GiB
(ograniczony tylko przez `memory.high`) do ~28 MiB.

## 7. Ograniczenia, które pozostają

1. **`POSIX_FADV_DONTNEED` jest poradą.** Nie zwalnia stron:
   - **brudnych** (plik świeżo zapisany, przed writeback) — zmierzone;
   - **zmapowanych** przez inny proces;
   - na **tmpfs** — zmierzone.

   Skutek dla `przygotuj` fikstur negatywnych (`cp --sparse=always` + modyfikacja + natychmiastowy skrót kopii): część
   stron kopii może zostać w page cache aż do writeback. Wpływ ograniczony do zaalokowanej części (~64 MiB danych),
   bo dziury kopii rzadkiej nie są brudne. Niezmierzone w tym etapie (fikstur negatywnych nie przygotowywano).
2. Ścieżki **zapisu** niezwiązane ze skrótami nie zostały zmienione:
   - `czytaj` (`qemu-img convert` do surowego obrazu 4 GiB, potem odczyt BSP2);
   - `cp --sparse=always` w `przygotuj`.

   Mogą obciążać page cache scope, w której działają. Niezmierzone; poza zakresem.
3. **`qemu_install.target_fingerprint`** (istniejący kod instalacyjnego harnessu TCG/KVM) haszuje zaalokowane zakresy
   z przesunięciami, nie pełny dysk. To zastany projekt z jawną kontrolą zapisów QMP. Nie zmieniony, niczego nie
   zastąpiono skrótem tego typu.
4. **`instalacja_brb6r.py`** nadal używa `qemu_install.sha` (ISO 41 MiB, sentinel 64 MiB). Wkład zmierzony jako mały,
   ścieżka nie zmieniona (zachowanie runnera).
5. **Scope agenta.** Helper działa tylko wtedy, gdy jest używany. Ręczne `sha256sum` dużych obrazów w poleceniach
   agenta nadal obciąża scope agenta. Procedura od teraz:
   - zamiast `sha256sum` używać `python3 -I narzedzia/brb/skrot_zasobooszczedny.py PLIK…` (wyjście identyczne);
   - dla plików już wczytanych używać `--tylko-zwolnij`.
6. **Etykiety faz** pochodzą z próbkowania co ~1 s. Faza `po-qemu` obejmuje też przerwy między kolejnymi QEMU
   w jednym przebiegu (instalacja 6-R z rozruchami dysku).
7. **Liczniki scope agenta** (`memory.peak` 2561 MiB, `high` 43 544) są narastające od utworzenia scope agenta i nie
   mogą być wyzerowane bez jej restartu. Ocena opiera się na przyroście w trakcie przebiegów, który wynosi 0.

## 8. Statusy

| Obszar | Status |
|---|---|
| Linia bazowa (HEAD `1878abc` zamiast `7210d89`, zmiany zachowane w commicie właściciela) | **PASS** z odnotowaną rozbieżnością |
| Identyfikacja ścieżek (scope testowy i agenta) | **PASS** |
| Helper: pełny SHA-256, ograniczona pamięć, obsługa błędów | **PASS** |
| Testy jednostkowe (19) | **PASS** (ext4 19/19; tmpfs 18 + 1 SKIP z powodem) |
| Strażnik: fazy przed / w trakcie / po (symulacja, 4 scenariusze) | **PASS** |
| Pomiar porównawczy (mały) | **PASS**: 283 → 28 MiB |
| Pomiar duży (jedyny, tylko odczyt, 4 GiB) | **PASS**: 28 MiB, 0 zdarzeń high |
| Integracja w `rozruch_8r0.py` (bez QEMU) | **PASS** |
| Sesja QEMU z nową infrastrukturą | **NOT RUN** (niedozwolone w tym etapie) |
| Fikstury negatywne z helperem | **NOT RUN** (§7 pkt 1: UNKNOWN) |
| Korekta niejasności hashy diagnostycznych K15 | **PASS** (§10) |

## 9. Procedura następnego, autoryzowanego drugiego rozruchu (wymaga zgody właściciela)

**Cel:** drugi rozruch tej samej instalacji `k15-kvm2` przez BRB 8-R0 z tej samej nakładki
(`.brb-build/8r0-k15/dyski/ok/target.qcow2`). Plik testowy `brb8r0k15-c4e1.txt` (40 B) zapisany w pierwszym rozruchu
musi zostać zachowany.

**Zasady:**
- **Nie** uruchamiać `przygotuj --dysk ok`. Harness i tak odmawia, bo katalog istnieje, a nowa nakładka utraciłaby
  plik.
- Nie usuwać katalogu `dyski/ok`.
- W gościu nie modyfikować ani nie usuwać pliku.

```bash
cd ~/Pulpit/Bursztyn/BursztynOS
export BRB_8R0_PROFIL=.brb-build/8r0-k15/profil.json
H="python3 -I narzedzia/brb/skrot_zasobooszczedny.py"
# 0. warunki: MemAvailable >= 4096 MiB, brak QEMU i budowy
grep MemAvailable /proc/meminfo; pgrep -a qemu-system || echo brak-qemu
# 1. zachowanie stanu po rozruchu 1 (kopia nakladki 13 MiB, tylko do odczytu) + skroty
mkdir .brb-build/8r0-k15/dyski-kopie
cp --sparse=always .brb-build/8r0-k15/dyski/ok/target.qcow2 .brb-build/8r0-k15/dyski-kopie/target-po-rozruchu-1.qcow2
chmod 0444 .brb-build/8r0-k15/dyski-kopie/target-po-rozruchu-1.qcow2
$H .brb-build/8r0-k15/dyski/ok/target.qcow2 .brb-build/8r0-k15/dyski-kopie/target-po-rozruchu-1.qcow2 \
   .brb-build/6r/instalacja/k15-kvm2/target.img .brb-build/6r/instalacja/k15-kvm2/sentinel.img \
   .brb-build/8r0-k15/nosnik/nosnik-8r0-k15.img
#    oczekiwane: target.img 14be433e…a271, sentinel 88d4b8a9…dbc7e, nosnik 16051365…6133; obie kopie qcow2 rowne
# 2. odczyt pliku na hoscie PRZED rozruchem 2 (oczekiwane: ROZMIAR_ODCZYTANY 40, ZAPISY_PROBOWANE 0)
python3 narzedzia/brb/rozruch_8r0.py czytaj --dysk ok --sciezka /uzytkownicy/domyslny/Dokumenty/brb8r0k15-c4e1.txt
# 3. sesja (nowa nazwa; ten sam dysk 'ok'; limity i straznik bez zmian; teraz z fazami w logu)
.brb-build/8r0-k15/sesja.sh k15-poz-2 ok 2400          # w tle; czekac na 'SESJA GOTOWA'
# 4. w gosciu: Eksplorator -> Dokumenty -> otwarcie brb8r0k15-c4e1.txt (wspolrzedne ustalic ze zrzutu ekranu
#    'qmp --sesja k15-poz-2 ekran X.ppm'; nie zakladac z gory); zrzut z trescia; zamkniecie bez zapisu
# 5. czyste zatrzymanie i odczyt hosta PO rozruchu 2
python3 narzedzia/brb/rozruch_8r0.py qmp --sesja k15-poz-2 zakoncz
python3 narzedzia/brb/rozruch_8r0.py czytaj --dysk ok --sciezka /uzytkownicy/domyslny/Dokumenty/brb8r0k15-c4e1.txt
# 6. ocena straznika: grep '# koniec' .brb-build/8r0-k15/sesje-log/k15-poz-2-straznik.log
#    (oczekiwane: brak przerwania; fazy przed-qemu/qemu/po-qemu z 'sekundy_z_high' < 5;
#     kazde przerwanie = BLOCKED z podana faza - nie PASS)
```

**Kryteria:**
- Plik obecny przed i po rozruchu 2: 40 B, treść `BRB8R0K15 trwalosc 20261203 k15kvm2-c4e1`.
- Zapisy BRB przy przekazaniu: 0.
- Zapisy jądra wyłącznie w BSP2 (oczekiwane ~27,5 MB, ZT-01).
- Sentinel bez zapisów; `oryginaly_po` NIEZMIENIONY; nośnik NIEZMIENIONY.
- `query-kvm` włączony i obecny; WP/SMEP/SMAP/NXE.

Audyt W^X można powtórzyć tym samym `audyt_punkt.py`.

Etap ten **nie** uruchamia tej procedury.

## 10. Korekta dokumentacji: tożsamość diagnostycznego ELF i jądra okrojonego K15

**Niejednoznaczność.** W `faza-8-r0-k15-weryfikacja-zintegrowana.md` §2.3 było: „jądro diagnostyczne `3056ef78…`
(okrojony ELF `fed89ef3…`)”. Można to było odczytać tak, jakby okrojonym plikiem był `fed89ef3…`.

**Sprawdzono na plikach** (bez ich modyfikacji; strip w scratchpadzie, wynik usunięty):

| Plik | SHA-256 |
|---|---|
| `.brb-build/4c-s2-k15/diag/system_operacyjny.bin` (ELF 14 673 848 B, „with debug_info”, ELF z symbolami) | `fed89ef3…33e1` |
| `.brb-build/4c-s2-k15/diag/system_operacyjny.stripped` (9 406 416 B, „stripped”) | `3056ef78…dcbf` |
| `objcopy --strip-all fed89ef3…` (wynik) | `3056ef78…dcbf` |
| `.brb-build/4c-s2-k15/wolumin-diag/boot/system_operacyjny.bin` (plik ładowany w przebiegu TCG) | `3056ef78…dcbf` |

Dodatkowe ustalenia:
- **Flagi budowy:** `budowa-diag-2.log` zawiera 72× `BURSZTYN_TEST_WX=1 BURSZTYN_TEST_4CS2=1` przy 123 wywołaniach
  `g++-13`.
- **Akcelerator przebiegu:** `.brb-build/qemu/k15-diag` używał `accel tcg,thread=single`.

**Poprawka.** Sekcja §2.3 raportu 8-R0-K15 ma teraz tabelę tożsamości i notę korekty. Sformułowanie „natywne
wykonanie… w budowie diagnostycznej” zastąpiono opisem „wejście natywne 64-bit przez BRB, procesor emulowany przez
TCG”. Wnioski 8-R0-K15 się nie zmieniają.

`docs/brb/faza-4c-s2-k15-pieczetowanie.md` („ELF `fed89ef3…`, okrojone `3056ef78…`”) był poprawny i nie wymagał
zmian. Archiwum dowodów 8-R0-K15 (ZIP) zawiera kopię raportu sprzed korekty i nie było modyfikowane.

## 11. Odtworzenie

```bash
cd ~/Pulpit/Bursztyn/BursztynOS
mkdir -p .brb-build/8r0-h/tmp
SKROT_TEST_KATALOG=$PWD/.brb-build/8r0-h/tmp python3 -I narzedzia/brb/test_skrot_zasobooszczedny.py -v
python3 -I narzedzia/brb/test_skrot_zasobooszczedny.py -v                     # tmpfs: 1 SKIP oczekiwany
python3 -I narzedzia/brb/test_straznik_fazy.py $PWD/.brb-build/8r0-h/straznik-fazy-N $PWD/.brb-build/8r0-h/tmp
T=$PWD/.brb-build/8r0-h/tmp/porownanie-rzadki-256m.img; truncate -s 256M $T
for m in zwykly helper; do
  python3 -I narzedzia/brb/skrot_zasobooszczedny.py --tylko-zwolnij $T
  python3 -I narzedzia/brb/pomiar_skrotu_scope.py --unit brb-8r0h-maly-$m-N --metoda $m --plik $T \
    --oczekiwany a6d72ac7690f53be6ae46ba88506bd97302a093f7108472bd9efc3cefda06484 --katalog $PWD/.brb-build/8r0-h/pomiar-maly-$m-N
done; rm $T
P=$PWD/.brb-build/6r/instalacja/k15-kvm2/target.img
python3 -I narzedzia/brb/skrot_zasobooszczedny.py --tylko-zwolnij $P; python3 -I narzedzia/brb/skrot_zasobooszczedny.py --tylko-cache $P
python3 -I narzedzia/brb/pomiar_skrotu_scope.py --unit brb-8r0h-duzy-N --metoda helper --plik $P \
  --oczekiwany 14be433ece5ca7e85c17b4749d93da97c5b51127b68e67b23551a16a4f69a271 --katalog $PWD/.brb-build/8r0-h/pomiar-duzy-N
```

## 12. Pliki etapu

**Nowe** (nieśledzone):

| Plik | Wiersze | SHA-256 |
|---|---|---|
| `narzedzia/brb/skrot_zasobooszczedny.py` | 220 | `bfad6937…8a47` |
| `narzedzia/brb/test_skrot_zasobooszczedny.py` | 315 | `8f43a947…2e1b` |
| `narzedzia/brb/test_straznik_fazy.py` | 148 | `d5df7481…ae00` |
| `narzedzia/brb/pomiar_skrotu_scope.py` | 166 | `228f2a5c…fe1f` |

**Zmienione:**

| Plik | Zmiana | SHA-256 |
|---|---|---|
| `narzedzia/brb/rozruch_8r0.py` | — | `ffe446f2…bcf0` |
| `narzedzia/brb/straznik_zasobow_6r.py` | — | `8c01be02…f1aa` |
| `docs/brb/faza-8-r0-k15-weryfikacja-zintegrowana.md` | §2.3 | — |
| ten raport | — | — |

**Dowody:** `.brb-build/8r0-h/` (196 KiB: logi testów, katalogi pomiarów z próbkami i logami strażnika, `stat` obrazu
przed i po). Brak obrazów dysków, brak plików tymczasowych (fikstury usunięte).

Bez commitów. Etap zakończony; QEMU i dalszy rozwój wymagają wyraźnej zgody właściciela.

## 13. Uzupełnienie (2026-12-03): integracja w rzeczywistym przepływie KVM

Wiersz §8 „Sesja QEMU z nową infrastrukturą — NOT RUN” był prawdziwy w chwili zamknięcia etapu. Po akceptacji 8-R0-H
procedurę §9 wykonano w jedynej autoryzowanej sesji `k15-poz-2` (`docs/brb/faza-8-r0-k15-drugi-rozruch.md` §9).

**Wyniki:**
- Fazy strażnika: przed QEMU maks. 28 MiB, QEMU 484 MiB, po QEMU 177 MiB, wszędzie 0 zdarzeń high/max/oom.
- Strażnik nie przerwał przebiegu.
- Scope agenta: przyrost `high` 0.
- `qemu-img convert` w `czytaj` (ścieżka niezmierzona w 8-R0-H): `memory.peak` 181 i 167 MiB, 0 zdarzeń.

Status integracji: **PASS**. Ograniczenia §7 pozostają aktualne.
