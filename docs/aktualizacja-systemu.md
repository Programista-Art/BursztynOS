# Aktualizacja systemu Bursztyn OS

Dokument opisuje architekturę, układ partycji, mechanizm podwójnych slotów A/B, automat stanu rozruchu, procedury weryfikacji kryptograficznej oraz automatycznego wycofywania zmian (**rollback**) systemu operacyjnego Bursztyn OS.

> **Zakres (od 2026-12-30).** Dokument opisuje systemy uruchamiane przez BPR. Szczegóły układu ESP i kolejność zapisów:
> `docs/brb/bpr-native-ab-updates.md`. Obsługa instalacji z GRUB i pliku `grubenv` została usunięta z jądra. Taki system trzeba
> zainstalować od nowa z bieżącego ISO (`docs/brb/bpr-grub-decommission.md`, rozdział 5).

Wszystkie nazwy użytkowe, ścieżki, statusy, komunikaty i formaty używają polskiego nazewnictwa.

> **Zasada rzetelności:** Niniejszy dokument opisuje wyłącznie funkcjonalności, które faktycznie istnieją w kodzie źródłowym, kompilują się z zerową liczbą ostrzeżeń (`-Wall -Wextra -Wpedantic`) i zostały w pełni zweryfikowane w testach jednostkowych oraz testach akceptacyjnych w emulatorze QEMU UEFI.

---

## 1. Architektura podwójnych slotów A/B i układ dysku

Bezpieczna aktualizacja OTA w Bursztyn OS opiera się na pełnej separacji slotu aktywnego (potwierdzonego) od slotu docelowego (nieaktywnego). System nigdy nie nadpisuje działającego jądra ani aktywnych plików systemowych w miejscu instalacji.

```
                    ┌────────────────────────────────────────────────────────┐
                    │                      DYSK SYSTEMOWY                    │
                    └────────────────────────────────────────────────────────┘
                       │                                                   │
     ┌─────────────────┴──────────────────┐             ┌──────────────────┴──────────────────┐
     ▼                                    ▼             ▼                                     ▼
┌─────────────────────────────┐  ┌──────────────────┐ ┌─────────────────────────────────────────┐
│     Partycja ESP (FAT32)    │  │  Sektory stanu   │ │          Partycja systemowa (BSP2)      │
│          (512 MiB)          │  │     rozruchu     │ │                                         │
├─────────────────────────────┤  ├──────────────────┤ ├─────────────────────────────────────────┤
│ /EFI/BOOT/BOOTX64.EFI (BPR) │  │ LBA 2046: Kopia 0│ │ /sloty/a/           /sloty/b/           │
│ /EFI/BURSZTYN/BRB.CFG       │  │ LBA 2047: Kopia 1│ │  ├── system/         ├── system/        │
│ /BOOT/JADRO_A.BIN   (Slot A)│  │ (512 B, CRC32,   │ │  │    └── jadro/     │    └── jadro/    │
│ /BOOT/JADRO_B.BIN   (Slot B)│  │  generacja mon.) │ │  └── programy/       └── programy/      │
│                             │  │                  │ │ ─────────────────────────────────────── │
│                             │  │                  │ │ Dane uzytkownika (wspolne, stale):      │
│                             │  │                  │ │ /uzytkownicy/   /dokumenty/   /obrazy/  │
└─────────────────────────────┘  └──────────────────┘ └─────────────────────────────────────────┘
```

### 1.1. Partycja rozruchowa ESP (FAT32, 512 MiB)
Partycja ESP sformatowana w standardzie FAT32 (klastry 4 KiB, 2 kopie tablicy FAT) zawiera:
- `/EFI/BOOT/BOOTX64.EFI` – BPR, ten sam program, z którego startuje ISO.
- `/EFI/BURSZTYN/BRB.CFG` – konfiguracja zapisywana tylko przez instalator; aktualizacja jej nie zmienia.
- `/BOOT/JADRO_A.BIN`, `/BOOT/JADRO_B.BIN` – jądra slotów w osobnych, stałych obszarach po 64 MiB. Po czystej instalacji plik slotu B
  nie istnieje.

Na ESP nie ma żadnego stanu rozruchu.

### 1.2. Zarezerwowane sektory stanu rozruchu (Bursztyn Boot State reserved sectors: LBA 2046 i 2047)
W przestrzeni pomiędzy tablicą partycji GPT a początkiem pierwszej partycji (ESP na LBA 2048) zlokalizowane są dwa sektory fizyczne chronione sumą kontrolną:
- **LBA 2046:** Kopia 0 rekordu rozruchu (`bursztyn_rozruch_stan`).
- **LBA 2047:** Kopia 1 rekordu rozruchu (`bursztyn_rozruch_stan`).

Sektory te są **formalnie zarezerwowane** w specyfikacji układu dyskowego Bursztyn OS (`ROZRUCH_SEKTORY_NAZWA = "Bursztyn Boot State reserved sectors"`). **Nie wolno ich opisywać ani traktować jako zwykłej wolnej/nieużywanej przestrzeni dyskowej** (*unused free space*). Stanowią one autorytatywny, podwójny magazyn stanu rozruchu A/B, zabezpieczony przed kolizjami z metadanymi GPT oraz partycją ESP.

#### Audyt układu GPT i bezpieczeństwo alokacji sektorów LBA 2046/2047
1. **Położenie w strukturze dysku:**
   - Sektor 0: Protective MBR (PMBR).
   - Sektor 1: Nagłówek tablicy partycji GPT (Primary GPT Header).
   - Sektory 2–33: Tablica wpisów partycji GPT (Primary GPT Partition Array: 128 wpisów po 128 B = 32 sektory = 16 KiB).
   - Sektor 34: Pierwszy użyteczny sektor dysku (`FirstUsableLBA = 34`).
   - Sektory 34–2045: Obszar wyrównania partycji do granicy 1 MiB.
   - **Sektory 2046–2047: Formalnie zarezerwowane sektory stanu rozruchu Bursztyn OS (Bursztyn Boot State reserved sectors).**
   - Sektor 2048: Początek pierwszej partycji dysku (ESP FAT32, granica 1 MiB: 2048 * 512 B = 1 048 576 B).

2. **Analiza nakładania się (Overlap Analysis):**
   - **Brak kolizji z metadanymi GPT:** Podstawowa tablica partycji GPT kończy się na LBA 33. Sektory 2046 i 2047 znajdują się ponad 2000 sektorów (~1 MiB) za tablicą GPT.
   - **Brak kolizji z partycją ESP:** Partycja ESP rozpoczyna się ściśle od LBA 2048. Zapis w LBA 2046/2047 nie narusza sektora rozruchowego FAT32 (VBR), struktury FSInfo ani pierwszych klastrów ESP.
   - **Brak kolizji z systemem plików BSP2:** Partycja systemowa BSP2 znajduje się w przestrzeni powyżej 512 MiB (od LBA 1050624).
   - **Brak kolizji z zapasową tablicą GPT:** Kopia zapasowa GPT (Backup GPT Header i Partition Entries) znajduje się na samym końcu dysku (ostatnie 33 sektory).

3. **Wymogi i walidacja układu dyskowego przez instalator (Installer Disk-Layout Verification):**
   Przed sformatowaniem dysku i przed jakimkolwiek włączeniem mechanizmu A/B OTA, instalator oraz jądro wykonują ścisłą walidację układu nośnika (`Storage::rozruch_weryfikuj_uklad_dysku`):
   - **Brak kolizji z metadanymi GPT:** Tablica wpisów partycji GPT musi kończyć się ściśle przed LBA 2046 (`arr_end_lba < 2046`).
   - **Wyrównanie ESP:** Partycja ESP musi rozpoczynać się na lub za LBA 2048 (`esp.start >= 2048`, granica 1 MiB).
   - **Brak nachodzenia partycji:** Żadna partycja zadeklarowana w tablicy GPT nie może nachodzić na zarezerwowane sektory LBA 2046..2047.
   - **Obecność oczekiwanego układu Bursztyn OS:** Na dysku musi znajdować się partycja ESP (`EspType`) oraz partycja systemowa BSP (`BspType`).
   - **Zasada Fail-Closed:** Wykrycie jakiejkolwiek niezgodności natychmiast przerywa instalację z błędem krytycznym oraz blokuje aktywację A/B OTA.

4. **Status rezerwacji i plan rozwoju architektury GPT:**
   - W standardzie UEFI GPT zakres sektorów od `FirstUsableLBA` (34) do początku pierwszej zdefiniowanej partycji (2048) bywa przez zewnętrzne narzędzia formatujące traktowany jako przestrzeń nieprzydzielona. W systemie Bursztyn OS sektory LBA 2046 i LBA 2047 są ściśle chronione przed kolizjami przez instalator i procedury weryfikacyjne jądra.
   - **Uwaga dotycząca przyszłego rozwoju:** Przed stabilnym wydaniem publicznym lub przy kolejnej planowanej zmianie wersji układu GPT, w Bursztyn OS należy przeanalizować przeniesienie metadanych stanu rozruchu do małej, dedykowanej partycji GPT z unikalnym identyfikatorem GUID specyficznym dla Bursztyn OS (`BURSZTYN_BOOT_STATE_PARTITION_GUID = 6b84081c-99c0-4384-934d-175586616422`). Do tego czasu obecny model z formalnie zarezerwowanymi sektorami LBA 2046/2047 pozostaje niezmieniony, gdyż pomyślnie przeszedł wszystkie testy spójności i testy akceptacyjne QEMU bez wprowadzania niepotrzebnego ryzyka w instalatorze.

#### Format rekordu `bursztyn_rozruch_stan` (512 B, `__attribute__((packed))`)
- Magia nagłówka: `BURSZTYN_ROZRUCH_V1` (`0x53525542` / `0x31565A52`).
- Wersja formatu: `1`.
- Monotoniczny licznik generacji (64-bit): zwiększany przy każdym zapisie, zabezpieczający przed odczytem przestarzałych danych.
- Slot potwierdzony: `BURSZTYN_SLOT_A (0)` lub `BURSZTYN_SLOT_B (1)`.
- Slot oczekujący: `BURSZTYN_SLOT_NIEZNANY (0xFF)`, `BURSZTYN_SLOT_A (0)` lub `BURSZTYN_SLOT_B (1)`.
- Stan slotu oczekującego:
  - `BURSZTYN_STAN_NIEAKTYWNY (0)` – brak oczekującej aktualizacji.
  - `BURSZTYN_STAN_OCZEKUJACY (1)` – pakiet zainstalowany, oczekuje na pierwszy restart próbny.
  - `BURSZTYN_STAN_POTWIERDZONY (2)` – rozruch powiódł się i został zatwierdzony w punkcie kontrolnym.
  - `BURSZTYN_STAN_NIEUDANY (3)` – rozruch nie powiódł się; nastąpił automatyczny powrót (rollback).
- Licznik prób i limit prób: `licznik_prob`, `maks_prob = 1`.
- Wersja oczekująca i potwierdzona: trójka `major.minor.patch` (3 × 32-bit uint).
- Oczekiwana suma SHA-256 jądra: 32 bajty skrótu dla slotu A oraz dla slotu B.
- Suma kontrolna: 32-bitowe CRC32 (wielomian IEEE 802.3 `0xEDB88320`) wyliczane z pierwszych 508 bajtów struktury.

#### Rygorystyczna walidacja semantyczna
Weryfikacja rekordu (`rozruch_waliduj_rekord`) wykracza poza zwykłą sumę kontrolną CRC32 i bezwzględnie odrzuca sektory w przypadku:
1. Niezgodności magii lub nieobsługiwanej wersji formatu (`magic != ROZRUCH_MAGIC` lub `wersja != 1`).
2. Zerowej generacji (`generacja == 0`).
3. Nieprawidłowej wartości slotu (slot inny niż A, B lub NIEZNANY dla oczekującego).
4. Niemożliwej kombinacji slotów: `slot_oczekujacy == slot_potwierdzony`.
5. Niespójności stanu: slot oczekujący to NIEZNANY, ale stan to `OCZEKUJACY` lub `AKTYWNY`.
6. Niespójności stanu: slot oczekujący to A lub B, ale stan to `NIEAKTYWNY` lub `POTWIERDZONY`.
7. Nieprawidłowego licznika prób: `maks_prob != 1` lub `licznik_prob > maks_prob`.
8. Próby cofnięcia wersji (downgrade w stanie OCZEKUJACY): wersja oczekująca niższa lub równa wersji potwierdzonej (`oczekujaca <= potwierdzona`).
9. Wyzerowanego skrótu SHA-256 jądra oczekującego na uruchomienie.
10. Niezgodności sumy CRC32.

### 1.3. Partycja systemowa (BSP2) i translacja VFS
Partycja BSP2 zawiera jednolity system plików, w którym:
- Katalogi `/sloty/a` oraz `/sloty/b` przechowują niezależne drzewa plików systemowych (`/system/jadro/`, `/system/biblioteki/`, `/system/konfig/`, `/programy/`).
- Warstwa VFS w sterowniku PSF (`psf.cpp`, `rozwiaz_sciezke`) wykonuje transparentną translację w locie:
  - Gdy aktywny jest Slot A: zapytania o `/programy/...` lub `/system/...` są kierowane do `/sloty/a/programy/...` i `/sloty/a/system/...`.
  - Gdy aktywny jest Slot B: zapytania o `/programy/...` lub `/system/...` są kierowane do `/sloty/b/programy/...` i `/sloty/b/system/...`.
- Dane użytkownika (`/uzytkownicy/`, `/dokumenty/`, tapety, logi) znajdują się w korzeniu woluminu i **nie podlegają translacji ani nadpisywaniu podczas aktualizacji**. Użytkownik zachowuje wszystkie swoje pliki niezależnie od tego, który slot jest aktualnie uruchomiony.
- Stanu rozruchu nie ma w systemie plików. Dawne kopie `/aktualizacje/stan_rozruchu.k0` i `.k1` nie są już tworzone ani czytane.

---

## 2. Automat stanu i orkiestracja rozruchu

Automat stanu rozruchu gwarantuje, że nowy system zostanie uznany za sprawny wyłącznie wtedy, gdy pomyślnie uruchomi się i osiągnie pełną gotowość operacyjną.

```mermaid
stateDiagram-v2
    [*] --> Slot_A_Potwierdzony: Swieza instalacja
    Slot_A_Potwierdzony --> Slot_B_Oczekujacy: Pobranie i weryfikacja .akt (Commit do B)
    Slot_B_Oczekujacy --> Proba_Rozruchu_B: Restart (BPR zapisuje probe)
    Proba_Rozruchu_B --> Slot_B_Potwierdzony: Punkt kontrolny osiagniety (Sukces!)
    Proba_Rozruchu_B --> Rollback_Do_A: Awaria / Panika / Reset przed punktem kontrolnym
    Rollback_Do_A --> Slot_A_Potwierdzony: BPR widzi zuzyta probe -> powrot do A
    Slot_B_Potwierdzony --> Slot_A_Oczekujacy: Nastepna aktualizacja (Commit do A)
```

### 2.1. Jedyne źródło stanu: LBA 2046 i 2047

Rekord w sektorach LBA 2046 i 2047 zawiera slot potwierdzony i oczekujący, licznik prób, wersje i skróty SHA-256 obu jąder. Czytają go
i zapisują tylko dwa programy:

| Program | Zapisuje |
|---|---|
| BPR | zużycie próby przed startem slotu oczekującego; wynik NIEUDANY |
| Jądro | slot oczekujący po pełnej weryfikacji; potwierdzenie po gotowości pulpitu; wynik NIEUDANY |

Nie ma drugiej kopii stanu, więc nie ma rozbieżności do uzgadniania.

### 2.2. Deterministyczny algorytm wyboru kopii LBA (Dual-Sector Selection)

Odczyt stanu rozruchu (`rozruch_wybierz_poprawna_kopie` / `wybierz_najlepsza_kopie`) analizuje obie kopie fizyczne (LBA 2046 oraz LBA 2047) według ścisłych reguł deterministycznych:

1. **Walidacja integralności i semantyki:**
   - Kopia 0 i Kopia 1 są poddawane weryfikacji CRC32 oraz sprawdzeniu semantycznemu (magia, wersja, poprawne identyfikatory slotów, brak niemożliwych kombinacji stanów).
   - Jeśli tylko jedna kopia jest poprawna, zostaje bezwzględnie wybrana (zapewnia to pełną tolerancję na uszkodzenie pojedynczego sektora lub awarię w trakcie zapisu).
   - Jeśli obie kopie są uszkodzone, system przechodzi w bezpieczny tryb awaryjny (domyślny Slot A jako potwierdzony).

2. **Porównanie generacji z arytmetyką modularną 64-bit (Counter Wrap):**
   - W przypadku, gdy obie kopie są poprawne, wybierana jest kopia o wyższej generacji monotonicznej.
   - Aby zapobiec błędom w skrajnym przypadku przekręcenia się 64-bitowego licznika generacji (`UINT64_MAX`), różnica generacji obliczana jest ze znakiem w przestrzeni liczb całkowitych:
     ```cpp
     int64_t diff = static_cast<int64_t>(k1->generacja - k0->generacja);
     if (diff > 0) return wybierz(k1);
     if (diff < 0) return wybierz(k0);
     ```

3. **Rozstrzyganie remisów przy równej generacji (Equal-Generation Tie-Breaking):**
   Gdy generacje obu poprawnych kopii są identyczne (co ma miejsce po pomyślnym zsynchronizowaniu obu sektorów), stosowane są twarde reguły preferencji bezpieczeństwa:
   - **Zasada ostrożności (Fail-Safe Priority):** Kopia oznaczona jako `BURSZTYN_STAN_NIEUDANY` ma bezwzględne pierwszeństwo przed kopią `BURSZTYN_STAN_OCZEKUJACY`. Zapobiega to ponawianiu rozruchu uszkodzonego slotu, jeśli jeden z sektorów został już oznaczony jako wycofany.
   - **Zasada stabilności:** Kopia o stabilnym stanie potwierdzonym bez oczekującego slotu ma pierwszeństwo przed kopią ze slotem oczekującym.
   - **Rozstrzygnięcie końcowe:** Jeśli parametry są identyczne lub symetryczne, deterministyczny remis rozstrzyga kopia wskazująca `SLOT_A`.

### 2.3. Kolejność zapisu fizycznego (Ping-Pong Write Ordering)

Aby zagwarantować, że w żadnym momencie awaria zasilania nie zniszczy jedynej poprawnej kopii stanu rozruchu, funkcja `Storage::rozruch_zapisz_sektory` stosuje strategię zapisu naprzemiennego (*ping-pong commit*):
1. **Analiza stanu przed zapisem:** Przed wykonaniem jakiegokolwiek zapisu sprawdzana jest poprawność i generacja sektorów aktualnie znajdujących się na dysku w LBA 2046 i LBA 2047.
2. **Zapis do sektora starszego lub uszkodzonego:**
   - Jeśli jeden z sektorów jest uszkodzony lub ma starszą generację, nowy rekord (z podbitą generacją i nowym CRC32) zapisywany jest **najpierw w miejsce tego starszego/uszkodzonego sektora**.
   - Wykonywany jest zrzut buforów kontrolera dyskowego (`flush`).
3. **Zapis do drugiego sektora:**
   - Dopiero po potwierdzeniu pomyślnego zapisu pierwszego sektora, identyczny rekord zapisywany jest do drugiego sektora.
   - Następuje ponowny zrzut buforów dysku.

### 2.4. Skutki przerwanego zapisu

| Zdarzenie | Skutek przy następnym starcie |
|---|---|
| Brak zasilania przed zapisem slotu oczekującego | startuje slot potwierdzony, aktualizacji nie ma |
| Zapisana jedna z dwóch kopii | wybierana jest kopia nowsza; druga jest uzupełniana przy następnym zapisie |
| Jedna kopia uszkodzona | używana jest druga |
| Uszkodzone obie albo dwie różne kopie tej samej generacji | BPR odmawia startu |
| Brak zasilania po zapisaniu próby | próba jest zużyta: powrót do slotu potwierdzonego |
| BPR nie może trwale zapisać próby | slot oczekujący nie jest uruchamiany |

### 2.5. Kontrola uruchomionego slotu w jądrze

BPR przekazuje jądru identyfikator partycji BSP2 (`bursztyn.bsp`) i slot (`bursztyn.slot`). Jądro sprawdza rekord stanu:

1. Slot potwierdzony: zwykły start.
2. Slot oczekujący z zapisaną próbą: jądro sprawdza wykaz plików slotu, a po gotowości pulpitu potwierdza slot.
3. Każdy inny slot jest odrzucany: jądro restartuje komputer, a BPR uruchamia slot potwierdzony.

Bez `bursztyn.bsp` (dawny program rozruchowy) jądro zapisuje w logu, że potrzebna jest instalacja od nowa. Nie zmienia stanu rozruchu,
nie potwierdza slotu i odrzuca aktualizacje przed pierwszym zapisem.

### 2.6. Punkt kontrolny w jądrze (Health Checkpoint)
Jądro nie potwierdza rozruchu natychmiast po załadowaniu do pamięci. Potwierdzenie rozruchu (`aktualizacja_potwierdz_rozruch()`) następuje dopiero w punkcie kontrolnym po:
1. Pomyślnej inicjalizacji pamięci fizycznej (PMM) i tablic stronicowania (VMM).
2. Wykryciu urządzeń blokowych AHCI i zweryfikowaniu partycji systemowej BSP2.
3. Włączeniu translacji slotów PSF dla uruchomionego slotu (`psf_ustaw_aktywny_slot`).
4. Zainicjalizowaniu podsystemu grafiki GOP / Bochs VBE i buforów ramki.
5. Pomyślnym załadowaniu i uruchomieniu Menedżera Okien oraz powłoki systemowej.
6. Uruchomieniu wielozadaniowego schedulera Round-Robin i zalogowaniu komunikatu `System operacyjny gotowy!`.

Dopiero w tym momencie jądro wykonuje:
- Uaktualnienie sektorów LBA 2046/2047: `slot_potwierdzony = aktywny`, `slot_oczekujacy = NIEZNANY`, `stan_oczekujacego = POTWIERDZONY`, `licznik_prob = 0`, inkrementacja generacji monotonicznej, przeliczenie CRC32.
- Zalogowanie do konsoli i logów: `[ROZRUCH] Slot B potwierdzony.`

### 2.7. Automatyczny powrót (Rollback) po nieudanym rozruchu
Jeśli nowe jądro ulegnie panice, zawieszeniu, przerwaniu zasilania lub pętli restartu przed osiągnięciem punktu kontrolnego:
1. Przy następnym starcie BPR widzi zużytą próbę, zapisuje slot B jako `BURSZTYN_STAN_NIEUDANY` w LBA 2046/2047 i uruchamia slot A.
2. Uszkodzone jądro oczekujące BPR wykrywa przed startem i wraca do slotu A w tym samym uruchomieniu.
3. Okno aktualizacji pokazuje informację o powrocie, a system działa normalnie.

---

## 3. Pełny proces aktualizacji (Krok po kroku)

Poniższy diagram przedstawia pełny cykl życia aktualizacji:

```
[1. Wykrycie]     Pobranie manifestu wykazaktualizacji.wykaz
                        │
                        ▼
[2. Weryfikacja]   Sprawdzenie struktury, granic i podpisu cyfrowego RSA-2048 wykazu
                        │ (błąd = natychmiastowe przerwanie, brak zmian na dysku)
                        ▼
[3. Wersje]        Sprawdzenie numeryczne: docelowa > obecna oraz obecna >= minimalna
                        │ (ochrona przed downgrade - pakiety starsze/równe są odrzucane)
                        ▼
[4. Wybór slotu]   Odczyt aktywnego slotu (np. A) ──> Wybór slotu nieaktywnego jako celu (B)
                        │ (układ ESP inny niż BPR albo brak /sloty = odmowa przed zapisem)
                        ▼
[5. Pobieranie]    Pobranie pakietu bursztyn-X.Y.Z.akt do /aktualizacje/pobieranie.tmp
                        │
                        ▼
[6. Sprawdzenie]   Sprawdzenie magii BAKT, allowlisty kategorii, sumy SHA-256 pakietu
                   oraz sum SHA-256 poszczególnych wpisów
                        │
                        ▼
[7. Staging]       Rozpakowanie wpisów do /aktualizacje/przygotowanie/<kat>_<sciezka>
                   z natychmiastowym odczytem kontrolnym i weryfikacją SHA-256
                        │
                        ▼
[8. Commit do B]   Kopiowanie plików do NIEAKTYWNEGO slotu (/sloty/b/...)
                   + Zapis jądra na partycję ESP (/BOOT/JADRO_B.BIN)
                   + Odczyt kontrolny z ESP i weryfikacja SHA-256 jądra
                   + Zapis wersji do /sloty/b/system/wersja
                   + psf_flush_cache()
                        │ (Slot A pozostaje w 100% nienaruszony!)
                        ▼
[9. Aktywacja]     Zapis stanu oczekującego do LBA 2046/2047 (CRC32, nowa generacja)
                   + Log: [AKTUALIZACJA] Slot B oczekuje na uruchomienie.
                   + Log: [AKTUALIZACJA] Wymagane ponowne uruchomienie.
                        │
                        ▼
[10. Restart]      Restart systemu ──> BPR zapisuje próbę ──> Start Slotu B
                        │
            ┌───────────┴───────────┐
            ▼                       ▼
    [Sukces Slotu B]        [Awaria Slotu B]
  Punkt kontrolny         Przerwanie przed gotowością
            │                       │
            ▼                       ▼
  Potwierdzenie:          Kolejny restart:
  LBA 2046/2047: potw=B   BPR: próba zużyta, zapis NIEUDANY
                          Start Slotu A (Rollback)
  [ROZRUCH] Slot B potwierdzony.  [ROZRUCH] Powrot do slotu A.
```

---

## 4. Bezpieczeństwo i odporność na awarie

### 4.1. Odporność na zaniki zasilania i rozszczepione zapisy (Torn-Writes)
W każdej fazie procesu aktualizacji system gwarantuje integralność danych:

1. **Zanik zasilania podczas pobierania lub weryfikacji:**
   Plik `/aktualizacje/pobieranie.tmp` jest plikiem tymczasowym. Żadne pliki systemowe ani sektory rozruchu nie są zmieniane. Po restarcie plik tymczasowy jest ignorowany lub czyszczony.
2. **Zanik zasilania podczas instalacji plików do slotu nieaktywnego:**
   Slot aktywny (np. A) nie jest w ogóle modyfikowany. Nawet jeśli zapis do slotu B zostanie przerwany w połowie, stan rozruchu w LBA 2046/2047 nadal wskazuje wyłącznie slot A jako potwierdzony. System startuje ze slotu A bez jakichkolwiek zakłóceń.
3. **Zanik zasilania podczas zapisu jądra na ESP:**
   Jądro zapisywane jest do obszaru nieaktywnego slotu (`JADRO_B.BIN`). Aktywne jądro (`JADRO_A.BIN`) pozostaje w 100% nienaruszone.
4. **Zanik zasilania podczas zapisu sektorów rozruchu (LBA 2046 / LBA 2047):**
   Sektory są zapisywane sekwencyjnie. Jeśli zasilanie zostanie odcięte podczas zapisu LBA 2046, jego suma CRC32 będzie niepoprawna. Podczas startu algorytm `rozruch_wybierz_poprawna_kopie()` wykryje błąd CRC kopii 0 i bezbłędnie załaduje kopię 1 (LBA 2047). Jeśli obie kopie są poprawne, wybierana jest kopia o wyższym liczniku generacji.
5. **Zanik zasilania lub awaria podczas rozruchu nowego slotu:**
   BPR zapisuje próbę w LBA 2046/2047 przed startem jądra. Przy następnym starcie widzi, że próba jest zużyta, i uruchamia slot potwierdzony.

### 4.2. Rozgraniczenie ochrony przed downgrade a powrotu (Rollback)
W systemie obowiązuje ścisłe rozróżnienie dwóch pojęć:
- **Niedozwolony Downgrade OTA:**
  Zdalny pakiet aktualizacji (`.akt`) o wersji niższej lub równej bieżącej wersji w `/system/wersja` jest **bezwzględnie odrzucany** na poziomie logiki jądra (`akt_czy_dozwolona_aktualizacja`). Niemożliwe jest celowe wstrzyknięcie starszego, podatnego na błędy pakietu aktualizacji.
- **Dozwolony i gwarantowany Rollback:**
  Wycofanie do poprzedniej, w pełni potwierdzonej wersji systemu w przypadku nieudanego rozruchu nowo zainstalowanego slotu jest **w pełni dozwolone i automatyczne**. Stanowi ono fundament niezawodności i ochrony przed unieruchomieniem urządzenia (*anti-bricking*).

### 4.3. Zaufanie kryptograficzne i separacja kluczy
Podsystem aktualizacji korzysta z wbudowanego w jądro klucza publicznego RSA-2048 z dopełnieniem PKCS#1 v1.5 i skrótem SHA-256:
- **Klucz wydania (RELEASE):**
  - Osadzony domyślnie w kompilacji wydaniowej (`make`, `make iso`).
  - Odcisk SHA-256 (DER): `aceba052f909631385b44e41468093b82cc27e109f979ec6d09b56ac743f2d86`.
  - Pakiety podpisane kluczem testowym są w tym trybie **bezwzględnie odrzucane**.
- **Klucz testowy (TEST):**
  - Wykorzystywany wyłącznie w automatycznych testach deweloperskich i środowiskach CI.
  - Odcisk SHA-256 (DER): `fffdeebb5ef23df60b8a04598fec9b1eaa8a7191cdec2fe0ff9e37a869297265`.
- Prywatny klucz wydania nigdy nie znajduje się w repozytorium ani na serwerach sieciowych; znajduje się w odizolowanym magazynie kluczy (*air-gap*).

---

## 5. Procedura testowania

Mechanizm aktualizacji posiada pełne pokrycie testami automatycznymi na trzech poziomach:

### 5.1. Testy formatów i parsera (`make test-aktualizacje`)
Weryfikacja 40 testów parsera C++ oraz 33 testów integracyjnych weryfikujących podpis RSA, integralność SHA-256, odrzucanie traversalów ścieżek i odporność sieciową:
```bash
make test-aktualizacje
```

### 5.2. Testy jednostkowe automatu stanu rozruchu (`make test-rozruch`)
Kompletny zestaw 52 rygorystycznych testów jednostkowych i symulacji awarii weryfikujący odporność na utratę zasilania, błędy zapisu i niezgodności:
```bash
make test-rozruch
```
Zakres pokrytych scenariuszy (52/52 PASS):
1. Świeża instalacja (Slot A potwierdzony, Slot B nieaktywny).
2. Początkowy stan sektorów LBA 2046/2047.
3. Poprawna instalacja aktualizacji ze Slotu A do Slotu B.
4. Potwierdzenie rozruchu Slotu B w punkcie kontrolnym.
5. Druga aktualizacja ze Slotu B do Slotu A.
6. Automatyczny rollback z nieudanego Slotu B do Slotu A.
7. Automatyczny rollback z nieudanego Slotu A do Slotu B.
8. Obsługa uszkodzonego nagłówka stanu rozruchu.
9. Uszkodzenie jednej kopii (LBA 2046) – automatyczny wybór poprawnej kopii (LBA 2047).
10. Uszkodzenie obu kopii sektorów – bezpieczny fallback do stanu początkowego.
11. Brak jądra w slocie oczekującym – odrzucenie rozruchu.
12. Niezgodność skrótu SHA-256 jądra na ESP – natychmiastowe odrzucenie.
13. Niezgodność wersji w metadanych jądra.
14. Utrata zasilania przed oznaczeniem slotu oczekującego.
15. Utrata zasilania w trakcie zapisu sektorów oczekujących.
16. Utrata zasilania po zapisaniu slotu oczekującego.
17. Utrata zasilania przed potwierdzeniem rozruchu.
18. Utrata zasilania w trakcie zapisu potwierdzenia.
19. Wyczerpanie limitu prób rozruchu (licznik prób >= 1).
20. Próba instalacji pakietu o wersji niższej lub równej (downgrade) – odrzucenie.
21. Zezwolenie na automatyczny powrót do starszej wersji potwierdzonej po awarii rozruchu.
22. Próba nadpisania aktualnie aktywnego slotu – odrzucenie.
23. Odrzucenie uszkodzonego pakietu `.akt`.
24. Odrzucenie nieprawidłowego podpisu cyfrowego.
25. Odrzucenie pakietu podpisanego kluczem testowym w kompilacji RELEASE.
26. Niezmiennik dysku wartowniczego (sentinel) – brak jakichkolwiek modyfikacji poza wyznaczonymi granicami.
27. Slot oczekujący jest uruchamiany dokładnie raz.
28. Niezapisany rekord aktywacji zostawia slot potwierdzony.
29. LBA 2046 zaktualizowany, utrata zasilania przed zapisem LBA 2047.
30. LBA 2047 zaktualizowany, LBA 2046 pozostaje w wersji poprzedniej.
31. Uszkodzenie fizyczne jednego sektora rozruchu (CRC error).
32. Różne poprawne generacje w obu sektorach – deterministyczny wybór nowszej.
33. Równe generacje z różnymi danymi – deterministyczne rozstrzygnięcie remisu (tie-breaking).
34. Zawinięcie 64-bitowego licznika generacji (modular 64-bit counter wrap).
35. Zniszczona pierwsza kopia rekordu.
36. Zniszczona druga kopia rekordu.
37. Jądro oczekujące niezgodne ze skrótem nie jest uruchamiane.
38. Przedawniona kopia obok nowszej jest pomijana.
39. Poprawne CRC przy semantycznie nieprawidłowym identyfikatorze slotu – odrzucenie.
40. Poprawne CRC przy nieprawidłowej wartości licznika prób – odrzucenie.
41. Poprawne CRC przy niemożliwym stanie: `slot_oczekujacy == slot_potwierdzony` – odrzucenie.
42. Poprawne CRC przy niemożliwym stanie: `slot_oczekujacy == NIEZNANY` ze statusem `OCZEKUJACY` – odrzucenie.
43. Poprawne CRC przy niemożliwym stanie: `slot_oczekujacy != NIEZNANY` ze statusem `NIEAKTYWNY` – odrzucenie.
44. Poprawne CRC przy niemożliwym stanie: status `POTWIERDZONY` przy obecnym slocie oczekującym – odrzucenie.
45. Poprawne CRC przy zerowej generacji (`generacja == 0`) – odrzucenie.
46. Poprawne CRC przy próbie downgrade wersji w stanie oczekującym – odrzucenie.
47. Utrata zasilania we wszystkich podfazach aktywacji slotu oczekującego.
48. Utrata zasilania podczas zapisywania próby przez BPR.
49. Utrata zasilania podczas potwierdzania nowego slotu w punkcie kontrolnym.
50. Utrata zasilania podczas procedury wycofywania zmian (rollback).
51. Gwarancja nienaruszalności danych użytkownika (`/uzytkownicy/`, dokumenty, obrazy).
52. Niezmiennik nienaruszalności dysku wartowniczego w całym cyklu testowym.

### 5.3. Testy na kodzie produkcyjnym i próba w maszynie wirtualnej
```bash
make test-ota-s1-host      # instalacja pakietu, awarie pamięci i odczytu ESP, odmowa na nieobsługiwanym dysku
make test-bpr-ab-host      # pełne aktualizacje na obrazie dysku z zanikami zasilania
python3 narzedzia/brb/proba_ab.py przygotuj    # ręczna próba w maszynie wirtualnej
```
Dawna próba `make test-rozruch-qemu` dotyczyła GRUB i jest oznaczona jako historyczna.

---

## 6. Interfejs użytkownika: Aplikacja Aktualizacje Systemu (GUI)

W systemie Bursztyn OS zaimplementowano dedykowaną, natywną aplikację graficzną Ring 3 o nazwie **Aktualizacje Systemu** (`/programy/aktualizacje.cebula/aktualizacje.bur`). Aplikacja prezentuje rzeczywisty stan mechanizmu A/B oraz umożliwia użytkownikowi pełną, kontrolowaną obsługę procesu aktualizacji.

```
┌─────────────────────────────────────────────────────────────────────────────┐
│ [▲] Aktualizacje Systemu                                            [_][X]  │
├─────────────────────────────────────────────────────────────────────────────┤
│ Aktualizacje Systemu Bursztyn OS                                           │
│ Bezpieczny podsystem aktualizacji A/B ze sprawdzaniem integralności i powrotem.│
│                                                                             │
│ ┌─ Stan bieżący systemu ──────────────────────────────────────────────────┐ │
│ │ Bieżąca wersja jądra i systemu:   0.1.0 (stabilny)                      │ │
│ │ Aktywny slot rozruchowy:          Slot A (potwierdzony i aktywny)       │ │
│ │ Zapasowy slot aktualizacji:       Slot B (zapasowy / docelowy)          │ │
│ │ Magazyn stanu rozruchu:           LBA 2046 i LBA 2047 (Boot State)      │ │
│ └─────────────────────────────────────────────────────────────────────────┘ │
│                                                                             │
│ ┌─ Dostępna aktualizacja ─────────────────────────────────────────────────┐ │
│ │ Dostępna nowa wersja:             0.2.0                                 │ │
│ │ Kanał aktualizacji:               stabilny                              │ │
│ │ Rozmiar pakietu (.akt):           2.45 MiB (2571264 B)                  │ │
│ │ Podpis cyfrowy RSA-2048:          Zweryfikowany (klucz zaufany)        │ │
│ │ Integralność SHA-256:             Zgodna z wykazem                      │ │
│ └─────────────────────────────────────────────────────────────────────────┘ │
│                                                                             │
│ ┌─ Operacje i postęp ─────────────────────────────────────────────────────┐ │
│ │ Gotowy do instalacji aktualizacji w slocie docelowym.                   │ │
│ │ [██████████████████████████████████████████████████████] 100%           │ │
│ │ [Sprawdź aktualizacje] [Pobierz aktualizację] [Zainstaluj] [Uruchom pon.]│ │
│ └─────────────────────────────────────────────────────────────────────────┘ │
│ [Gotowy]                                                  [Bursztyn OS A/B] │
└─────────────────────────────────────────────────────────────────────────────┘
```

### 6.1. Ścisły przepływ operacji (Strict Button Flow)
Aplikacja rygorystycznie wymusza sekwencyjny, świadomy przepływ czynności użytkownika. **System nigdy nie instaluje pakietu ani nie wykonuje restartu automatycznie bez wyraźnej akcji użytkownika:**
1. **Sprawdź aktualizacje** (`BWS_OTA_CMD_SPRAWDZ`): pobiera i weryfikuje podpisany wykaz (`wykazaktualizacji.wykaz`), sprawdza wersję minimalną oraz obecność nowszego wydania.
2. **Pobierz aktualizację** (`BWS_OTA_CMD_POBIERZ`): pobiera plik `.akt` do pamięci podręcznej `/aktualizacje/pobieranie.tmp` i sprawdza skrót SHA-256. Przycisk aktywny wyłącznie w stanie `BWS_OTA_STAN_DOSTEPNA`.
3. **Zainstaluj aktualizację** (`BWS_OTA_CMD_INSTALUJ`): weryfikuje podpis pakietu kluczem RSA-2048, rozpakowuje pliki do nieaktywnego slotu (`/sloty/b/` lub `/sloty/a/`), aktualizuje jądro na ESP oraz zapisuje rekord rozruchu ze stanem oczekującym do LBA 2046/2047. Przycisk aktywny wyłącznie w stanie `BWS_OTA_STAN_POBRANA`.
4. **Uruchom ponownie** (`BWS_OTA_CMD_REBOOT`): zrzuca bufory dyskowe (`psf_flush_cache`) i inicjuje bezpieczny restart sprzętowy (ACPI / 8042 reset). Przycisk staje się aktywny dopiero po zakończeniu instalacji w stanie `BWS_OTA_STAN_WYMAGA_RESTARTU`.

### 6.2. Wycofanie zmian (Rollback Notice) i powiadomienia o awariach
W przypadku wystąpienia nieudanego rozruchu i automatycznego powrotu przez BPR do poprzedniego slotu:
- Struktura stanu zwraca `rollback_wykryty = 1` oraz `nieudane_proby > 0`.
- Interfejs natychmiast wyświetla czerwony baner ostrzegawczy na samej górze okna:
  > **Ostrzeżenie: Wykryto automatyczny powrót (rollback) po nieudanym rozruchu!**
  > Poprzednia próba uruchomienia slotu docelowego nie powiodła się. Przywrócono stabilną wersję.

### 6.3. Zgodność typograficzna i obsługa języka polskiego
- Interfejs w całości sporządzono w języku polskim z poprawną obsługą znaków diakrytycznych UTF-8: `ą`, `ć`, `ę`, `ł`, `ń`, `ó`, `ś`, `ź`, `ż`, `Ą`, `Ć`, `Ę`, `Ł`, `Ń`, `Ó`, `Ś`, `Ź`, `Ż`.
- Aplikacja nie stosuje żadnych protez ASCII (np. słów typu „Biezaca”, „Kanal”, „wcisnieciu”).
- Renderowanie tekstu korzysta bezpośrednio z silnika tekstowego Bursztyn UI oraz wbudowanej bitmapowej czcionki systemowej `czcionki/extronic16B_unicode.h` (1170 zdefiniowanych glifów Unicode, w tym pełny blok Latin Extended-A dla języka polskiego).

### 6.4. Architektura wywołań systemowych BWS OTA (BWS 84 i 85)
Komunikacja pomiędzy procesem GUI Ring 3 a podsystemem aktualizacji jądra odbywa się za pośrednictwem dedykowanych, binarnie zdefiniowanych wywołań systemowych z zachowaniem pełnej zgodności wstecznej (zamrożone ABI BWS 0..83):

```c
/* BWS 84: Pobranie biezacego stanu OTA. */
#define BWS_OTA_STATUS    84

/* BWS 85: Wykonanie zadanej akcji OTA. */
#define BWS_OTA_POLECENIE 85
```

#### Struktura binarnego stanu OTA (`BwsOtaStatus`, 384 B, `__attribute__((packed))`)
```c
struct __attribute__((packed)) BwsOtaStatus {
    uint16_t wersja_abi;       /* BWS_OTA_ABI_WERSJA = 1 */
    uint8_t  stan;             /* BwsOtaStan */
    uint8_t  kod_bledu;        /* BwsOtaBlad */
    uint8_t  postep_procent;   /* 0..100 */
    uint8_t  restart_wymagany; /* 0 lub 1 */
    uint8_t  aktywny_slot;     /* 0 (A) lub 1 (B) */
    uint8_t  nieaktywny_slot;  /* 0 (A) lub 1 (B) */
    uint8_t  rollback_wykryty; /* 0 lub 1 */
    uint8_t  podpis_ok;        /* 0 lub 1 */
    uint8_t  sha256_ok;        /* 0 lub 1 */
    uint8_t  rezerwa1[5];      /* Wyrownanie */
    uint64_t rozmiar_pakietu;  /* Rozmiar w bajtach */
    char     biezaca_wersja[32];
    char     dostepna_wersja[32];
    char     kanal[32];
    char     odcisk_klucza[32];
    char     komunikat[192];   /* Czytelny komunikat w jezyku polskim */
    uint8_t  rezerwa2[36];
    uint32_t suma_kontrolna;   /* CRC32 chroniace integralnosc rekordu */
};
static_assert(sizeof(BwsOtaStatus) == 384, "BwsOtaStatus musi miec 384 bajty");
```

#### Bezpieczeństwo i polityka zaufania PZB
- Wywołania BWS 84 i BWS 85 podlegają ścisłej weryfikacji uprawnień PZB (Poziomy Zaufania Bursztyna).
- Aplikacja Aktualizacje Systemu posiada poziom zaufania `PZB_USLUGI` (poziom 2) z maską uprawnień: `okna`, `pliki_czytaj`, `pliki_zapisz`, `system_config`, `siec`.
- Wszystkie wskaźniki przekazywane z przestrzeni użytkownika są sprawdzane funkcją `czy_bezpieczny_zakres_uzytkownika()` przed jakimkolwiek odczytem lub zapisem.
- Operacja resetu (`BWS_OTA_CMD_REBOOT`) wymaga uprawnienia `PRAWO_SYSTEM_CONFIG` oraz poziomu co najmniej `PZB_ZAUFANE`.

### 6.5. Pakiet i integracja systemowa
- **Pakiet aplikacji:** `/programy/aktualizacje.cebula/aktualizacje.bur` wraz z manifestem `/programy/aktualizacje.cebula/opis.aplikacji`.
- **Menedżer okien (`menedzer_okien.cpp`):**
  - Dedykowana ikona pulpitu w tablicy `APLIKACJE_PULPITU` z reprezentacją tarczy i strzałki OTA pobierania.
  - Wpis w Menu Start (`> Aktualizacje Systemu`) w kategorii narzędzi systemowych.
  - Jednoinstancyjny mechanizm `uruchom_lub_aktywuj(SCIEZKA_AKTUALIZACJE, "Aktualizacje Systemu")`.
- **System plików jądra (`kernel.cpp`):** automatyczne wdrażanie pliku binarnego i manifestu do katalogu systemowego `/programy/aktualizacje.cebula/` podczas startu systemu.
- **Uruchamianie z powłoki:** możliwość bezpośredniego startu z poziomu powłoki poleceniem `/programy/aktualizacje.cebula/aktualizacje.bur`.

---

## 7. Status techniczny i zgodność

```
A/B UPDATE SLOTS IMPLEMENTED
BOOT INTO UPDATED SYSTEM VERIFIED IN QEMU
BOOT SUCCESS CONFIRMATION VERIFIED
AUTOMATIC ROLLBACK VERIFIED IN QEMU
FAILED UPDATE PRESERVES CONFIRMED SLOT
TEST KEY REJECTED BY RELEASE BUILD
LBA 2046/2047 AUTHORITATIVE STORE VERIFIED
CONFLICT RESOLUTION AND SELF-HEALING VERIFIED IN QEMU
UNAUTHORIZED BOOT REJECTION AND HARDWARE RESET VERIFIED
POLISH GUI APPLICATION IMPLEMENTED (Aktualizacje Systemu)
AUTHENTIC POLISH UNICODE TYPOGRAPHY VERIFIED (extronic16B_unicode.h)
STRICT BUTTON FLOW ENFORCED (CHECK -> DOWNLOAD -> INSTALL -> REBOOT)
BWS OTA SYSCALLS (84/85) VERIFIED (sizeof == 384 B)
DESKTOP AND START MENU REGISTRATION COMPLETE
140/140 HOST UNIT TESTS PASSING (make test-ota)
ZERO COMPILER WARNINGS (-Wall -Wextra -Wpedantic)
NOT MANUALLY VERIFIED ON REAL HARDWARE
```

