# Faza 6-R — analiza blokady rozruchu zainstalowanego systemu i pakiet decyzyjny

Status: **analiza źródeł i dowodów, bez wykonania.** Faza 6-R pozostaje **PARTIAL**. Rozruch zainstalowanego systemu
w profilu produkcyjnym (S3 włączone) pozostaje **BLOCKED**. Wyniki diagnostyczne T-R1A-UEFI nie są akceptacją
produkcyjną. Referencyjna regresja TCG pozostaje nieukończona. Faza 6-S i Faza 7 nie zostały rozpoczęte.

W tej analizie nie wykonano kompilacji, nie uruchomiono QEMU ani nie przebudowano żadnych artefaktów. Kod produkcyjny jest bez zmian.

Oznaczenia: **[FAKT]** — sprawdzone w źródłach, artefaktach lub zachowanych logach; **[WNIOSEK]** — wynika z faktów,
nie zmierzono bezpośrednio; **[NIEZNANE]** — brak dowodu.

## 1. Linia bazowa (sprawdzona 2026-12-03)

| Element | Stan |
|---|---|
| Gałąź / HEAD | `feature/bootloader` / `d2f59f7` |
| Drzewo robocze | `M narzedzia/brb/instalacja_brb6r.py` (opcja `--akcel kvm`, tryb bez kompilacji); nowe: `straznik_zasobow_6r.py`, `sesja_dysku_6r.py`, ten dokument; pliki migracji (nieśledzone, cudze) |
| ISO Fazy 6 | `0079343185b40c7eb6f963350df342f5916441f03faed20ac39eacc8f59c2270` |
| BRB | `b91f40441b3316c1…` |
| Jądro (strip) / ELF z symbolami | `75668e080b40f4a4…` / `eebf7dc9e1f2b28a…` |
| ELF instalatora | `d02abb5e75fee3a2…` |
| Dysk docelowy KVM (odcisk zakresów danych) | `6460330f673a2f308aad0fefe349f11dc058b3b74619d5b1d4e2d07bbeb660ef` |
| Sentinel | `88d4b8a9509984d2…` |
| QEMU | nie działa |

Kopia ESP (`.brb-build/6r/instalacja/kvm1-weryfikacja/esp.img`) pochodzi z 03:53, czyli sprzed rozruchów T-R1A.
`grubenv` mógł od tego czasu zostać zmieniony przez jądro.

## 2. Łańcuch rozruchu i przyczyna blokady

### 2.1. Dlaczego ISO startuje przez BRB, a zainstalowany ESP zawiera GRUB [FAKT]

- **ISO:** obraz El Torito UEFI to BRB (`efi_img /EFI/BOOT/BOOTX64.EFI` = `b91f4044…`, manifest ISO).
- **Wpis „Instalator” w `BRB.CFG`** przekazuje jądru moduł
  `modul = /BOOT/INSTALLER/BOOTX64.EFI installer.efi`. Ten plik powstaje z reguły `Makefile:1396–1398`
  (`grub-mkstandalone -O x86_64-efi … "boot/grub/grub.cfg=narzedzia/instalator/grub-embedded.cfg"`). Jest to samodzielny
  GRUB 2 z wbudowaną konfiguracją A/B; SHA `30d596b7…` jest identyczny z plikiem na zainstalowanym ESP.
- **Wybór modułu:** `jadro/gui/instalator.cpp:345` (`instalator_boot`) wybiera moduły MB2 o etykietach `installer.efi`
  i `installer.kernel`. Limit ≤ 64 MiB; większe moduły są pomijane bez komunikatu.
- **Zapis ESP:** `jadro/fs/storage_format.cpp:327–414` (`fat_install_start`) zapisuje pięć plików:
  - `EFI/BOOT/BOOTX64.EFI` ← `installer.efi`;
  - `BOOT/SYSTEM_OPERACYJNY.BIN` (alias `SYSTEM~1.BIN`) i `BOOT/JADRO_A.BIN` — te same klastry;
  - `BOOT/JADRO_B.BIN`;
  - `BOOT/GRUB/GRUB.CFG` ← stała `instalator.cpp:44–45`;
  - `BOOT/GRUB/GRUBENV` (`bursztyn_potwierdzony=A`, `bursztyn_oczekujacy=BRAK`, `bursztyn_proby=0`).
- **To decyzja planu:** `docs/brb/plan-rozwoju.md:130` (Faza 6 „instaluje dzisiejszy GRUB, bez zmian instalatora”),
  `narzedzia/brb/instalacja_brb6.py` („Faza 6 nie instaluje BRB”). Instalacja BRB na dysk to Faza 12, usunięcie GRUB
  to Faza 15.

### 2.2. Łańcuch rozruchu zainstalowanego systemu

1. **[FAKT]** OVMF → brak wpisu NVRAM utworzonego przez instalator (jądro nie ma usług runtime UEFI, w `jadro/`
   i `sterowniki/` nie ma `SetVariable`) → ścieżka awaryjna nośnika wymiennego. Log: `BdsDxe: starting Boot0002
   "UEFI Misc Device"` → `\EFI\BOOT\BOOTX64.EFI`.
2. **[FAKT]** `BOOTX64.EFI` = GRUB standalone. Konfiguracja wbudowana (memdisk `boot/grub/grub.cfg` =
   `grub-embedded.cfg`):
   - `search --file /EFI/BOOT/BOOTX64.EFI`, potem `load_env -f /boot/grub/grubenv`;
   - wybór slotu z licznikiem prób (`save_env bursztyn_proby` / `NIEUDANY`);
   - `multiboot2 /boot/jadro_a.bin bursztyn.installed=1 bursztyn.slot=A`.
   - Zainstalowana konfiguracja przekazuje **zero modułów** (`module2` nie występuje).
3. **[WNIOSEK]** Plik `BOOT/GRUB/GRUB.CFG` na ESP (z `instalator.cpp:44`, ładuje `system_operacyjny.bin` bez slotu)
   **nie jest używany**. Konfiguracja wbudowana nie wywołuje `configfile`, a `grub-mkstandalone` ustawia prefiks na
   memdisk. Nie zmierzono: GRUB pisze na konsolę graficzną, nie na COM1.
4. **[FAKT]** Jądro jest typu `EXEC` bez relokacji. Nagłówek MB2 (plik, offset 0x1000, 0x50 B) ma znaczniki:
   1 (żądanie informacji) ×2, 5 (framebuffer 1920×1080×32) i 0. **Nie ma znacznika 10 (relokowalny) ani 2
   (adres)**, więc zgodnie ze specyfikacją MB2 GRUB ładuje segmenty pod `p_paddr`.

### 2.3. Zakresy fizyczne [FAKT, `readelf -l` na `75668e08…`]

| PT_LOAD | p_paddr (= p_vaddr) | filesz | memsz | prawa |
|---|---|---|---|---|
| 0 `.boot` (MB2) | 0x100000–0x100090 | 0x90 | 0x90 | R |
| 1 `.text` | 0x101000–0x231B80 | 0x130B80 | 0x130B80 | R E |
| 2 `.rodata` | 0x232000–0x2B10D0 | 0x7F0D0 | 0x7F0D0 | R |
| 3 `.data`(INIT_ARRAY) + `.bss` | 0x2B2000–0xD95D10 (dane z pliku do 0x9F0CA0, `.bss` 0x9F1000–0xD95D10) | 0x73ECA0 | 0xAE3D10 | RW |

**Pełny zasięg obrazu:** 0x100000–0xD95D10, po wyrównaniu do strony 0x100000–0xD96000 (3222 strony, ≈ 12,6 MiB). Liczba
3222 stron zgadza się z zasobem `podklad-jadra` w logu BRB.

**Mapa firmware z S3 włączonym**:
- źródło: log BRB rozruchu instalatora `kvm1` (ta sama maszyna `pc,hpet=on`, 2 GiB, KVM, ten sam plik OVMF.fd), wiersze
  63–68 i 86–91 `instalator/serial.log`; deskryptory ACPI NVS (typ 4) — [FAKT]:

| ACPI NVS | Strony | Przecięcie z obrazem jądra |
|---|---|---|
| 0x800000–0x808000 | 8 | **tak** (dane `.data` z pliku) |
| 0x80B000–0x80C000 | 1 | **tak** |
| 0x814000–0x900000 | 236 | **tak** |
| 0x7FB7F000–0x7FBFF000 | 128 | nie |
| 0x7FF78000–0x80000000 | 136 | nie |

- **Kolizja:** 245 stron (980 KiB) w 0x800000–0x900000, całość wewnątrz plikowej części PT_LOAD 3.
- **Nie ma kolizji** w 0x808000–0x80B000 i 0x80C000–0x814000 (inne typy).
- 0x900000–0xD96000 to w OVMF `EfiBootServicesData` [FAKT dla QEMU 8.2 z `decyzja-relokacja-jadra.md` §2;
  [NIEZNANE] dla bieżącego OVMF]. Po EBS jest to dozwolone.
- Dawny pomiar (QEMU 8.2) dawał 0x810000–0x900000, bieżący daje 0x814000–0x900000. Dokładne granice zależą od
  wersji firmware.

**Mapa MB2 przekazana zainstalowanemu jądru:**
- **[NIEZNANE]** w całości. Jądro wypisuje tylko najniższą kolizję: `kod=29 typ_mapy=4 adres=0x800000`.
- **[WNIOSEK]** To ten sam region: ten sam OVMF i ta sama maszyna, a pierwszy adres kolizji jest identyczny.
- W rozruchach T-R1A (S3 wyłączone) kontrola PMM **przeszła**, czyli cały zakres 0x100000–0xD96000 był pokryty typem 1
  [FAKT z semantyki `klasyfikuj_wobec_mapy_mb2`]. Zgadza się to z pomiarem z 4A-R: bez S3 zakres
  0x800000–0x900000 to BS data albo pamięć wolna.

### 2.4. Kontrola odrzucająca [FAKT]

- **Miejsce:** `jadro/mm/pmm.cpp:1673–1683` (etap 2 `InicjalizujPMMZKontraktem`). Dla każdego zakresu kontraktu
  wymagającego RAM (obraz jądra) wywoływane jest
  `KontraktPamieci::klasyfikuj_wobec_mapy_mb2` (`jadro/mm/kontrakt_pamieci.h:495–540`).
- **Reguła:** każde przecięcie z typem ≠ 1 jest błędem (wygrywa najniższy adres), a niepokryta dziura daje
  `OBRAZ_POZA_RAM`.
- **Skutek:** `blad_dla_typu(4)` = `OBRAZ_NA_ACPI_NVS`, a `kernel.cpp:3150–3170` wypisuje komunikat i wywołuje
  `zatrzymaj_start`.
- **Ta kontrola nie dotyczy S3.** Jądro odrzuca każdy obraz na NVS, zarezerwowanej, ACPI reclaimable albo uszkodzonej
  pamięci. S3 decyduje tylko o tym, czy OVMF oznacza 0x800000–0x900000 jako ACPI NVS.

### 2.5. Przyczyna źródłowa

**[FAKT]** Konflikt wynika z połączenia trzech czynników:
- (1) nierelokowalnego obrazu jądra o stałym `p_paddr` sięgającym 0xD96000;
- (2) ładowania przez GRUB MB2 pod `p_paddr` (brak znacznika 10 i 2);
- (3) rezerwacji przez OVMF (przy S3) obszaru 0x800000–0x900000 jako `EfiACPIMemoryNVS`.

**Przyczyną nie jest:**
- **tłumaczenie mapy:** typ 4 w MB2 odpowiada `EfiACPIMemoryNVS` w migawce GetMemoryMap BRB;
- **błąd jądra:** kontrola działa zgodnie z intencją R1A.

**[FAKT]** Jądro wykonuje się pod tymi adresami (wejście MB2: PA = VA), więc jego `.data` zajmuje 245 stron NVS
firmware. Wcześniejsza analiza 4A-R zaobserwowała, że GRUB ładuje przez bufor pośredni i nadpisuje NVS po EBS
(`plan-rozwoju.md:61`).

**[WNIOSEK]** Na innym firmware UEFI wynik zależy od rozmieszczenia regionów w 1–14 MiB, więc ścieżka GRUB nie daje
gwarancji. BRB ten problem omija: R2 przydziela obraz w stronach `EfiLoaderData` (log `kvm1`: „zaden wlasny
przydzial nie nachodzi na ACPI NVS”, przesunięcie R2 0x7D041000).

## 3. Czy BRB obsługuje rozruch zainstalowanego systemu

**Odpowiedź: nie.** Samo skopiowanie BRB jako `BOOTX64.EFI` nie wystarczy.

| Wymaganie | Stan w BRB `b91f4044` | Dowód |
|---|---|---|
| Odczyt plików z woluminu, z którego uruchomiono BRB (FAT ESP przez SFS) | **jest** (Faza 5) | `uefi/plik_jadra.cpp` (`EFI_SIMPLE_FILE_SYSTEM_PROTOCOL`, `OpenVolume`); `program.cpp:385–388` |
| `BRB.CFG` z `\EFI\BURSZTYN\BRB.CFG` | **jest** | `program.cpp:216–281` |
| Pełny format `BRB.CFG` ze ścieżką jądra na ESP | **brak** | `konfiguracja.cpp:102–104` (`jadro` wymaga `iso_sciezka_poprawna` = ścieżka ISO zaczynająca się od `/`); krótki format Fazy 5 obsługuje `\boot\…`, ale bez wpisów, slotów i polityki |
| Parametry `bursztyn.installed=1`, `bursztyn.slot=A/B` | **brak** (odrzucane przez listę dozwolonych) | `konfiguracja.cpp:94–99` |
| Wybór slotu A/B | **brak**; klucz `slot` jest jawnie odrzucany („system zainstalowany: Faza 8”) | `konfiguracja.cpp:643–646`, `konfiguracja.h:22` |
| Licznik prób i rollback (odpowiednik `save_env`) | **brak**: BRB nie zapisuje niczego (`WriteBlocks` nieużywane) | `uefi_typy.h:262` |
| Zgodność z mechanizmem aktualizacji | **brak** | jądro odczytuje slot wyłącznie z `bursztyn.slot=` (`aktualizacja.cpp:494–497`) i uzgadnia go z `grubenv` na ESP (`aktualizacja.cpp:546–622, 1041`); sektory stanu LBA 2046/2047 na BSP są już zapisywane przez instalator (`instalator.cpp:300–306`) |
| Wpis „system” bez modułów Live | **brak** | polityka wymaga `tapety.pak`, `bsf-settings` i ≥ 1 czcionki `bsf/` we wpisie `system` (`konfiguracja.h:24–26`); zainstalowany GRUB nie przekazuje modułów |
| Weryfikacja integralności jądra slotu (SHA-256) | **brak** (plan Fazy 8) | `plan-rozwoju.md:150` |
| Instalator kopiujący BRB i `BRB.CFG` na ESP | **brak**: stały zestaw 5 plików, `installer.efi` = GRUB | `storage_format.cpp:335`; moduł `installer.brb` dopiero w Fazie 12 |
| Wpis rozruchowy UEFI / zachowanie ścieżki awaryjnej | **brak** NVRAM; zastąpienie `\EFI\BOOT\BOOTX64.EFI` usuwa jedyną drogę rozruchu GRUB (brak zapasu) | §2.2 |
| Zachowanie ACPI NVS i pamięci firmware | **jest** (R2, rejestr zasobów, 4B/4C) | log `kvm1` (wiersze 102, 151, 165) |
| Bezpieczna porażka przy braku lub uszkodzeniu pliku | **jest** dla jądra i modułów wymaganych (fail-closed, testy T-CFG/T-ISO, mutanty) | Fazy 5–6 |
| Bezpieczna porażka z przejściem na drugi slot | **brak** | — |
| Jądro uruchomione przez BRB w trybie zainstalowanym (BSP2 z dysku, bez RAM FS Live) | **[NIEZNANE] — NOT RUN** | nigdy nie testowano |

## 4. Porównanie wariantów

| | A. Poprawić konfigurację GRUB bez osłabiania S3 | B. Natywny rozruch dysku przez BRB | C. Zachować stan diagnostyczny |
|---|---|---|---|
| Wykonalność | **Brak rozwiązania w samej konfiguracji GRUB.** `multiboot2` nie przesunie `EXEC` bez znacznika 10. Znacznik 10 + wejście MB2 z PA ≠ VA to zmiana jądra (`boot.S`, linker, PMM/VMM) — sprzeczne z decyzją R1A (MB2 tylko PA = VA) i z zakazem tej analizy. `chainloader` BRB z GRUB to w praktyce wariant B. | Wykonalne etapami zgodnie z planem (Fazy 8 → 12 → 15) | Natychmiastowe |
| Zgodność z celem (zastąpienie GRUB) | sprzeczne | zgodne | neutralne |
| Ryzyko | regresja wejścia MB2, praca porzucana w Fazie 15 | R-06 (semantyka prób), R-09 (migracja) | brak rozruchu produkcyjnego |
| Zakres zmian | jądro | BRB (konfiguracja, slot, stan), potem instalator | brak |

**Rekomendacja:** **C teraz, B jako następny osobno zatwierdzany etap**, rozpoczęty od najmniejszego kroku z planu
(Faza 8):
- BRB uruchamiany **z osobnego nośnika testowego** uruchamia zainstalowany dysk;
- ESP, instalator i GRUB na dysku pozostają bez zmian;
- najpierw tylko odczyt (slot potwierdzony, bez zapisu licznika), potem licznik prób w LBA 2046/2047;
- **A odrzucone.**

Uwaga: plan zakłada wymaganie Fazy 8 „Faza 7 (lub 6 w trybie MB2)”. Rozstrzygnięcie, czy Faza 8 wymaga Fazy 7, należy
do właściciela. Ta analiza nie rozpoczyna Fazy 7.

## 5. Defekt postępu instalatora

**Sekwencja [FAKT]** (`jadro/gui/instalator.cpp`):
- Każdy etap ma na wejściu stały wpis `klog_serial("[INSTALL] progress=N stage=X")`: wiersze 158, 177, 193, 220, 234,
  **246**, 259 i 329.
- Niezależnie od tego stan postępu publikuje `set_progress` → `log_progress` (wiersze 125–133).
- Stan jest monotoniczny: `instalator_postep_nowy` (`instalator_format.h:21–26`) zwraca maksimum i dopuszcza 100
  tylko z `complete=true`. `instalator_etap_postepu_poprawny` nie pozwala cofnąć etapu.
- **Wiersz 246** (`"[INSTALL] progress=75 stage=GALLERY"`) wykonuje się w etapie `INST_TAPETY` dopiero wtedy, gdy
  tapety są gotowe (`done && galeria_phase==0`). W tym momencie `set_progress(instalator_podpostep(75,92,…))` opublikował
  już 80 i 90 (galeria jeszcze nie ma rozmiaru, więc mianownik obejmuje same tapety).
- `GALLERY` nie jest etapem postępu (`progress_name`: PREPARE…COMPLETE); galeria należy do `POSTEP_TAPETY`.
- Log `kvm1`: `…80, 90, 75 (GALLERY), 92 (VERIFY), 100, 100`.

**Zasięg [FAKT]:**
- Defekt dotyczy wyłącznie **wiersza logu szeregowego**. Wiersz 246 nie zmienia `progress`, `stage`, `status` ani
  błędów.
- Stan widoczny w GUI (`snapshot` → `procent`) nie maleje.
- Przejścia etapów, anulowanie (`instalator_zamknij_proces`), obsługa błędów (`fail`) i raport ukończenia są
  nienaruszone.
- COMPLETE jest publikowane dopiero po zapisie i odczycie stanu rozruchu, kopiach k0/k1, weryfikacji `grubenv`
  i znaczniku ukończenia (`instalator.cpp:300–331`).
- Podwójny wiersz `progress=100 stage=COMPLETE` to `log_progress` + stała z wiersza 329 (równe wartości, nie
  łamią monotoniczności).

**Skutek:** zautomatyzowana akceptacja (`qemu_install.install`: `assert all(a<=b<=100 …)`) kończy się FAIL, mimo że
instalacja przebiegła poprawnie.

**Minimalna poprawka (wymaga zgody, niewdrożona):**
- W `instalator.cpp:246` zamienić `klog_serial("[INSTALL] progress=75 stage=GALLERY");` na wiersz, który nie jest
  wiersz postępu, np. `klog_serial("[INSTALL] galeria: start");`. Taki wiersz nie pasuje do wyrażenia
  `\[INSTALL\] progress=(\d+) stage=`.
- Bez zmiany stanu, progów, kolejności, warunków COMPLETE i asercji harnessu.
- Wiersze 158–259 publikują wartość równą bieżącemu stanowi i mogą zostać.
- Opcjonalne uporządkowanie, poza poprawką minimalną: usunięcie wszystkich stałych wierszy na rzecz `log_progress`.
- Znane zachowanie po poprawce: w czasie kopiowania galerii pasek stoi na najwyższej osiągniętej wartości (≤ 92),
  bo mianownik rośnie dopiero po `galeria_instaluj_start`. Wynik jest monotoniczny, ale postęp galerii jest
  niewidoczny. Ewentualna osobna zmiana: wyznaczenie `galeria_total` przed rozpoczęciem tapet.
- Wymagane testy: istniejąca asercja harnessu bez osłabienia; test hosta sprawdzający, że ciąg wartości
  `[INSTALL] progress=` w logu jest niemalejący i że 100 pojawia się wyłącznie po `COMPLETE verified`.
- Grep: żadne narzędzie ani test nie konsumuje `stage=GALLERY`.

## 6. Pozostałe ustalenia bezpieczeństwa i zasobów

| Ustalenie | Stan | Fakty / zastrzeżenia |
|---|---|---|
| **K15** — pieczętowanie a liść użytkownika tej samej ramki | **PARTIAL (luka w obronie w głąb, otwarta)** | Szczegóły pod tabelą. |
| Sprzeczne mapowania wirtualne i aliasy między procesami | **PASS w zbadanych scenariuszach (TCG, Faza 6-R BUR v1)**; **NOT RUN na KVM** | Audyty tablic w 6-R: alias kodu użytkownika 0 B, W+X 0 B, konflikty 0, odzysk ramek bez wycieku 9/9. Przebieg KVM nie uruchamiał audytów. |
| Limit VIRTIO-BLK 5000 ms | **bez zmian; PASS na KVM** | `virtio_blk.h:83` = 5000; strażnik iteracji 50 mln. KVM: instalacja (36 038 zapisów) + 4 rozruchy, **0 TIMEOUT**. Wcześniejsze zdarzenia TIMEOUT były skorelowane z zamrożeniami VirtualBox. Słabość odporności (termin liczony czasem ściennym, z pauzami hosta) jest udokumentowana, ale nie jest defektem bezpieczeństwa. **Nie zwiększać limitu.** Propozycja wykrywania pauz pozostaje opcjonalna i odłożona. |
| Limit modułu BRB 64 MiB | **FAKT, egzekwowany** | Szczegóły pod tabelą. |
| Spójność limitów producent ↔ konsument | **FAIL (niespójne)** | `package_galeria.py`: plik ≤ 64 MiB, suma ≤ 120 MiB; `package_muzyka.py`: plik ≤ 64 MiB, suma ≤ 160 MiB; jądro `galeria_pak.h:31` kontener ≤ 200 MiB; BRB moduł ≤ 64 MiB, suma ≤ 128 MiB; jądro (instalator) moduł ≤ 64 MiB (`instalator.cpp:345`). Pakiet dozwolony przez producenta może więc zostać odrzucony przez BRB. Potwierdzone w 6-R: `muzyka.pak` 96 MB → odmowa. |
| Za duży moduł opcjonalny | **FAIL (polityka), potwierdzone** | `faza_4b.cpp:120–134`: pominąć można tylko `BrakPliku`; `ZaDuzyPlik` przy module opcjonalnym → `porazka` → **odmowa całego rozruchu**. |
| Mylące komunikaty ładowania modułów | **potwierdzone, niski priorytet** | `plik_jadra.cpp:78`: `ZaDuzyPlik` = „plik jadra przekracza limit 64 MiB” także dla modułów; `faza_4b.cpp:127–129` klasyfikuje go jako `BladModulu::Odczyt` zamiast `ZaDuzy`. |

**K15 — szczegóły:**
- **Sprawdzone:** mutant `K15-pieczec-nadpisuje-uzytkownika` = WYKRYTY_ASERCJA (4 FAIL), `.brb-build/6/regresje/mutanty-4cs2-v2.txt`.
  Pieczętowanie nie modyfikuje liścia użytkownika.
- **Obalone założenie:** dawna klasyfikacja „równoważny” (Faza 5) okazała się błędna.
- **Niezweryfikowane:**
  - odmowa pieczętowania, gdy pod VA = PA istnieje **zapisywalny** liść `U` tej samej ramki. Test
    `test_4cs2_ramki_kodu_host.cpp:532–557` (`ta_sama=1`, `PTE_P|PTE_U|PTE_W`) **oczekuje `OK`**. Mutant nie może
    tego wykryć, bo odmowy nie ma — luka pokrycia wynika ze specyfikacji testu.
  - gwarancja globalna, która opiera się na niezmienniku PMM: świeża ramka nie ma żywych mapowań, a
    `mapowanie_dozwolone` odrzuca mapowania w stanach innych niż ZWYKLA/ZAPIECZETOWANA. Transakcja pieczętowania tego
    nie sprawdza.
- **Poprawka:** zmiana jądra, wymaga zgody.

**Limit modułu BRB 64 MiB — szczegóły:**
- `moduly_rozruchu.h:27–29`: `MODULY_MAKS=32`, `MODUL_MAKS_ROZMIAR=64 MiB`, `MODULY_MAKS_LACZNIE=128 MiB`.
- Egzekwowanie: `moduly_rozruchu.cpp:48–49` (`ZaDuzy` / `ZaDuzoLacznie`) i limit odczytu w
  `faza_4b.cpp:113/116` (`MODUL_MAKS_ROZMIAR`).
- Jądro ELF: `elf64.h:24` `ELF_MAKS_ROZMIAR_PLIKU=64 MiB`.

## 7. Następny etap implementacji (rekomendacja)

**Etap „8-R0”** (nazwa robocza; wymaga osobnej zgody i decyzji, czy zależy od Fazy 7):
- **Zakres:** BRB z osobnego nośnika uruchamia jądro z ESP zainstalowanego dysku testowego (kopia `kvm1`, oryginał
  nietknięty) w profilu produkcyjnym **z S3**.
- **Bez zmian na dysku:** pierwszy krok bez zapisu, czyli slot potwierdzony z LBA 2046/2047.
- **Osobno i wcześniej:** minimalna poprawka postępu instalatora (§5).

**Zmiany źródeł wymagające zgody właściciela:**

1. **BRB `wspolne/konfiguracja.{h,cpp}`:**
   - nowy rodzaj wpisu „zainstalowany” z jądrem na woluminie ESP (ścieżka SFS);
   - dopuszczenie `bursztyn.installed=1` i `bursztyn.slot=A|B` wyłącznie w tym rodzaju;
   - brak wymogu modułów Live;
   - klucz `slot` lub wybór z LBA.
2. **BRB:** odczyt stanu A/B z LBA 2046/2047 BSP (format `bursztyn_rozruch_stan`) przez Block I/O, tylko odczyt.
   W drugim kroku zapis licznika prób, czyli pierwsza zdolność zapisu w BRB — osobna decyzja.
3. **BRB:** weryfikacja SHA-256 jądra slotu (wymaga ustalenia, gdzie zapisywany jest wzorzec).
4. **Jądro:** brak zmian w 8-R0. Później (Faza 12) `aktualizacja.cpp` ma przestać zależeć od `grubenv`, gdy BRB stanie
   się programem rozruchowym.
5. **Instalator i `storage_format.cpp`:** dopiero w Fazie 12 (`installer.brb`, nowy układ ESP, zachowanie zapasu GRUB).
6. **Instalator `instalator.cpp:246`:** poprawka postępu (§5), niezależnie.
7. **Osobno (nie w 8-R0):**
   - K15;
   - polityka za dużego modułu opcjonalnego;
   - komunikat `ZaDuzyPlik` dla modułów;
   - uzgodnienie limitów `package_*.py` ↔ BRB.

## 8. Testy akceptacyjne następnego etapu

**Host (bez QEMU):**
- T-CFG dla nowego rodzaju wpisu: lista dozwolonych, odrzucenie `bursztyn.install=1` w zainstalowanym, odrzucenie
  modułów Live, granice ścieżek SFS, fuzz ≥ 1 mln.
- Parser stanu A/B z LBA: uszkodzone CRC, nieznana wersja, sloty poza A/B → odmowa albo slot potwierdzony zgodnie z
  ustaloną polityką.
- Mutanty: wybór slotu, pominięcie weryfikacji SHA, przyjęcie parametru spoza listy.
- Test postępu instalatora (§5).

**KVM** (backend jawny, `query-kvm` wymagane, scope `brb-qemu-6r-kvm` z dotychczasowymi limitami, MemAvailable ≥ 4 GiB,
strażnik):
1. Kopia dysku `kvm1` + nowy sentinel; oryginał i jego odcisk bez zmian.
2. **S3 włączone**, BRB z drugiego nośnika: brak kolizji NVS w logu R2, jądro bez `OBRAZ_NA_ACPI_NVS`, `[BSP] Wybrano
   kompletny wolumin GPT`, slot A z `bursztyn.slot=A`, pulpit.
3. Klawiatura, mysz, Notatnik, Kalkulator; plik testowy; drugi rozruch → ta sama treść (także `read_psf_file` z hosta).
4. Uszkodzone lub brakujące `JADRO_A.BIN` → jawna odmowa albo slot B, zgodnie z decyzją; sentinel bez zmian po każdym
   kroku.
5. Rozruch GRUB z dysku nadal kończy się jawną odmową z S3 (regresja ochrony NVS niedozwolona).

**Referencyjny TCG:**
- te same kroki 2–5 z `-accel tcg,thread=multi`, 2 GiB, CD przez virtio-scsi;
- **BLOCKED zasobowo w obecnym środowisku:** potrzebne MemAvailable i scope mieszczące 2 GiB gościa + bufor TCG (do
  około 1 GiB). Decyzja o scope lub `tb-size` należy do właściciela; `tb-size` zmienia konfigurację referencyjną.

## 9. Statusy końcowe

| Pozycja | Status |
|---|---|
| Instalacja z ISO Fazy 6 (KVM) | PASS (KVM-specyficzne; harness FAIL z powodu §5) |
| Rozruch zainstalowanego systemu, profil produkcyjny S3 | **BLOCKED** (przyczyna źródłowa ustalona, §2.5) |
| Rozruch, GUI, trwałość w T-R1A-UEFI | PASS (wyłącznie diagnostycznie) |
| Natywny rozruch zainstalowanego systemu przez BRB | NOT RUN; funkcjonalność niekompletna (§3) |
| Referencyjna regresja TCG | NOT RUN / BLOCKED (zasoby) |
| Kampania regresji 2026-12-03 | 6 PASS, `test-brb-host` INCOMPLETE, pozostałe NOT RUN |
| Faza 6-R | **PARTIAL** |

## 10. Nierozstrzygnięte założenia

- [NIEZNANE] Pełna mapa MB2 rozruchu GRUB z S3 (zalogowana tylko najniższa kolizja).
- [NIEZNANE] Typy pamięci 0x900000–0xD96000 w bieżącym OVMF (QEMU 10.2); dawny pomiar dotyczył QEMU 8.2.
- [WNIOSEK] Nieużywanie `BOOT/GRUB/GRUB.CFG` przez zainstalowany GRUB — nie zmierzono na konsoli GRUB.
- [NIEZNANE] Zachowanie jądra uruchomionego przez BRB w trybie zainstalowanym (BSP2, aktualizacja, `grubenv`).
- [NIEZNANE] Czy Faza 8 wymaga ukończenia Fazy 7 (decyzja właściciela).
- [NIEZNANE] Zachowanie na sprzęcie fizycznym.
