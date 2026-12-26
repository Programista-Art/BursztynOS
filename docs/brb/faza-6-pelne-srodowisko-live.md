# Faza 6 — pełne środowisko Live, natywny czytnik ISO 9660, moduły rozruchowe i wpis instalatora

Status: **ZAKOŃCZONA — PARTIAL** (jedno kryterium BLOCKED przez środowisko hosta: ukończenie instalacji, §10).
Gałąź `feature/bootloader`, baza `5253608` + niezatwierdzone zmiany Fazy 5 i 6. Bez commitów. Jądro bez zmian
(`jadro/` nietknięte). Wyniki wyłącznie w `.brb-build/6/`; ISO Fazy 5, `BursztynOS.iso`, instalator i obrazy
produkcyjne nietknięte. Faza 7 **nierozpoczęta** — wymaga wyraźnej zgody.

Skala statusów: PASS / PARTIAL / FAIL / BLOCKED / NOT RUN / UNKNOWN.

## Punkty kontrolne

| # | Etap | Stan |
|---|---|---|
| 0 | Linia bazowa, kopie referencyjne, blokada jednego QEMU | PASS |
| 1 | Luki Fazy 5: K14, K15, K13, przegląd parsera (lista dozwolonych), polityka zasobów | PASS |
| 2 | Luki Fazy 5: stres cyklu życia na ścieżce optycznej, fikstury awaryjne | PASS; BUR v1 natywnie: PASS (Faza 6-R, obraz diagnostyczny) |
| 3 | Czytnik ISO 9660 + T-ISO + fuzzing 1M | PASS |
| 4 | Adapter Block I/O i tożsamość urządzenia nadrzędnego (w tym wiele nośników) | PASS |
| 5 | Pełna gramatyka `BRB.CFG` (T-CFG), menu tekstowe, akcje | PASS |
| 6 | Inwentarz modułów Live, generator, builder ISO Fazy 6, walidator, odtwarzalność | PASS |
| 7 | Akceptacja natywna Live (kontrolery, karty, pamięć, aplikacje) | PASS |
| 8 | Instalator na jednorazowym dysku + rozruch zainstalowanego systemu | **BLOCKED** (zamrożenia hosta) |
| 9 | Regresje R1A–6, mutanty, raport | PASS |

## 1. Linia bazowa i ochrona artefaktów

- Kopie niezależne (osobne i-węzły, tylko do odczytu) w `.brb-build/5/pliki/`: ISO Fazy 5 `5f9c7201…` (23 445 504 B),
  BRB Fazy 5 `a80c5632…` (147 968 B), jądro 4C-S2 `75668e08…` (9 379 472 B). Oryginał ISO Fazy 5 ustawiony tylko do
  odczytu; builder Fazy 5 i 6 odmawia nadpisania pliku tylko do odczytu.
- **Wyłączność QEMU** (`narzedzia/brb/blokada_qemu.py`, wpięta w `uruchom_ovmf.py`): `flock` na
  `.brb-build/qemu/.blokada-qemu` przez cały przebieg + skan `/proc` (każdy inny `qemu-system-*`, także ręczny = odmowa
  z PID i poleceniem). Ręczne uruchomienia diagnostyczne wyłącznie przez `blokada_qemu.py -- qemu-system-x86_64 …`.
  Test: fałszywy proces `qemu-system-x86_64` → runner i opakowanie odmawiają; drugi posiadacz `flock` → odmowa po limicie.

## 2. Luki Fazy 5

### 2.1. K14 (weryfikacja ponownym spacerem) i K15 (liść użytkownika pod VA = PA)
- `test_k14_niespojnosc_przed_weryfikacja`: atrapa przywraca W w liściu (baza, klon albo HHDM) **między** modyfikacją
  uprawnień a weryfikacją (w `uniewaznij`). Wymagane: `WERYFIKACJA`, wycofanie (wszystkie aliasy RW), stan
  `INICJALIZACJA`, brak dopuszczenia U+X, liczniki; ponowna próba po usunięciu niespójności — sukces.
- `test_k15_lisc_uzytkownika_pod_va_rowne_pa`: liść U pod VA == PA zapieczętowanej ramki — niezwiązany (inna PA) oraz
  wskazujący **tę samą** ramkę (U+W+NX, U, U+W); pieczętowanie, odpieczętowanie i wycofanie nie zmieniają liścia.
- Wynik mutantów (`.brb-build/6/mutanty/4cs2-K13-K15.txt`): **K14 WYKRYTY_ASERCJA (24 FAIL), K15 WYKRYTY_ASERCJA
  (4 FAIL)** — wcześniej oba PRZEŻYŁ jako „równoważne”. **K13 — WYKRYTY_SANITIZER** (zachowany; brak niezależnej asercji
  semantycznej). Etykieta mutanta K14 zmieniona z „-ROWNOWAZNY” na „-bez-weryfikacji”.

### 2.2. Przegląd granic bezpieczeństwa parsera Fazy 5
Jądro dopasowuje parametry **podłańcuchem** (`zadano_automatyczne_testy`, `akt_tekst_zawiera`). Parser Fazy 5
przyjmował każdy składniowo poprawny `bursztyn.<nazwa>=<wartość>` — np. `bursztyn.abursztyn.installed=1` zawiera
podłańcuch `bursztyn.installed=1` (tryb systemu zainstalowanego), a `bursztyn.test=automated`, `bursztyn.install=1`,
`bursztyn.slot=…`, `bursztyn.podpis=…` przechodziły bez ograniczeń. Poziom zaufania: plik leży na tym samym nośniku co
jądro, więc nie jest to krytyczna luka (atakujący z zapisem nośnika podmienia jądro), ale była to obejście polityki.
**Naprawa (oba formaty):** lista dozwolonych z dokładną nazwą i wartością na podstawie faktycznych konsumentów:

| Parametr | Wartości (źródło) | Rodzaje wpisów |
|---|---|---|
| `bursztyn.refresh` | 60, 120, 144, 165, 240 (`kernel.cpp` `odczytaj_odswiezanie_klatek`) | system, instalator, diagnostyczny |
| `bursztyn.video` | 800x600, 1024x768, 1280x720, 1280x800, 1366x768, 1600x900, 1920x1080, 2560x1440, 3440x1440, 3840x2160 (`startup_modes`) | system, instalator, diagnostyczny |
| `bursztyn.install` | 1 — **wymagany** w instalatorze, zakazany gdzie indziej (`instalator.cpp`) | instalator |
| `bursztyn.test` | automated | diagnostyczny (tylko wariant `BRB_KONFIGURACJA_DIAGNOSTYCZNA`) |
| `bursztyn.display` | host, observe | diagnostyczny (j.w.) |
| `bursztyn.splash` | 0 | diagnostyczny (j.w.) |

Nigdy: `bursztyn.installed`, `bursztyn.slot`, `bursztyn.awaria_slotu`, `bursztyn.test_rollback`, `bursztyn.podpis`,
`bursztyn.test=stack_guard`, `bursztyn.test.gpu-capture`, `bursztyn.test.diskdestructive`.

### 2.3. Zasoby wymagane nie mogą zostać osłabione ani pominięte
Polityka BRB (oba formaty): `opcjonalny` wyłącznie dla `zdjecia.pak`, `muzyka.pak`, `test8k.bmp` (specyfikacja §7);
wpis `system`/`instalator` musi zawierać wymagane `tapety.pak` (Faza 5: tylko ten), a w pełnym formacie także
`bsf-settings` i ≥ 1 czcionkę `bsf/`; instalator dodatkowo `installer.kernel` i jeden
komplet rozruchowy: `installer.brb` z `installer.manifest` (BPR, od 2026-12-26) albo `installer.efi` (GRUB). Naruszenie =
`ModulPolityka` → cała konfiguracja odrzucona → wbudowana. Zaostrzenie zmienia oczekiwania 6 przypadków testu Fazy 5
(np. konfiguracja bez modułów, parametry `bursztyn.p*`), opisane w teście.
Zachowanie awaryjne Fazy 5 bez zmian: brak pliku (`brak … - konfiguracja wbudowana`) i plik błędny (`BLAD BRB-E9xx
wiersz=N`) są rozróżnialne. Na nośniku Fazy 6 konfiguracja wbudowana wskazuje `\boot\…` na woluminie EFI, którego
mały `efi.img` nie zawiera — wynik: jawna odmowa startu, nie cicha zmiana polityki.

## 3. Czytnik ISO 9660 (`rozruch/brb/wspolne/iso9660.{h,cpp}`)

Oryginalna implementacja wg ECMA-119 (bez kodu GRUB/Linux), niezależna od platformy (odczyt przez wywołanie zwrotne),
bez alokacji i rekurencji. **Obsługiwany podzbiór:**

| Element | Zachowanie |
|---|---|
| Deskryptory od LBA 16 | Boot Record (0) akceptowany; PVD (1) dokładnie jeden, przed SVD; SVD (2, Joliet) pomijany; Partition (3) i 4–254 odrzucane; terminator (255) wymagany w ≤ 32 deskryptorach |
| PVD | CD001, wersja 1, bajt 7 = 0, struktura pliku 1, zestaw/numer woluminu 1, **blok logiczny 2048** (inne odrzucane), rozmiar woluminu ≥ 18 i ≤ nośnik |
| Pola dwukierunkowe | LE i BE muszą być zgodne (rozmiar woluminu, blok, extent, rozmiar, numer woluminu) |
| Rekord katalogu | długość ≥ 34 i w granicach sektora (bez przekraczania granicy), EAR = 0, unit size = gap = 0 (bez przeplotu), numer woluminu 1, **multi-extent (0x80) odrzucany** (bez częściowej obsługi), plik skojarzony (0x04) odrzucany, pierwsze rekordy `.` (extent = własny katalog) i `..` |
| Identyfikatory | katalogi `[A-Z0-9_]{1,31}`; pliki `[A-Z0-9_]*.[A-Z0-9_]*` (≤ 31) z opcjonalnym `;1..32767`; porównanie ze składnikiem ścieżki bez rozróżniania wielkości liter ASCII; dwa rekordy pasujące do składnika (wersje, plik i katalog) = niejednoznaczność |
| Rozszerzenia | Rock Ridge/SUSP i Joliet ignorowane — wyłącznie przestrzeń podstawowa (P-06: poziom 3 dla plików BRB) |
| Ścieżki | `/` + składniki, ≤ 128 B, głębokość ≤ 8, bez pustych, `.`, `..`, kropki tylko w ostatnim składniku |
| Zakresy | extent ≥ LBA 16, `lba + ⌈rozmiar/2048⌉ ≤ wolumin` (64-bit; zawinięcie niemożliwe), katalog ≤ 1 MiB i wielokrotność 2048 |
| Odczyt | ≤ 256 sektorów na wywołanie, ogon ostatniego sektora zerowany, bufor ≥ pełne sektory |

## 4. Urządzenie nadrzędne i Block I/O (`rozruch/brb/uefi/blok_iso.{h,cpp}`)

Identyfikacja bez przeszukiwania innych urządzeń: `LoadedImage->DeviceHandle` (partycja El Torito) → ścieżka urządzenia
(≤ 32 węzły, ≤ 1024 B) → ostatni węzeł **musi** być Media/CD-ROM (inaczej jawna odmowa) → ścieżka rodzica (węzły przed
CD-ROM) → `LocateDevicePath(BlockIo)` musi zwrócić uchwyt o **identycznej** ścieżce (reszta = węzeł końca; prefiks nie
wystarcza), różny od uchwytu obrazu → Block I/O: `MediaPresent`, `!LogicalPartition`, `BlockSize` 512/2048,
`IoAlign` 0/1/potęga 2 ≤ 4096, `LastBlock`; `MediaId` zapamiętany, każdy `ReadBlocks` z nim, zmiana nośnika = błąd.
Po otwarciu ISO: katalog El Torito na **tym** nośniku musi mieć dokładnie jeden rozruchowy wpis UEFI (0xEF), którego
RBA = `PartitionStart` węzła CD-ROM. Tylko `ReadBlocks`; LBA urządzenia = LBA ISO × (2048 / BlockSize), sprawdzane.

## 5. Pełna gramatyka `BRB.CFG`

Zgodna ze `specyfikacja-techniczna.md` §8 z doprecyzowaniami: UTF-8 spoza ASCII tylko w `nazwa` (ścisła walidacja:
bez nadmiarowych kodowań, surogatów, znaków sterujących); `#` wyłącznie na początku wiersza (w wartości niecytowanej
`#` = błąd); `parametry` ≤ 1023 B (1023 + NUL = tag MB2); ścieżki ISO zamiast ścieżek z małymi literami z przykładu
specyfikacji — d-znaki przestrzeni podstawowej (porównanie bez wielkości liter, więc `/boot/system_operacyjny.bin`
też działa); `awaryjny` odrzucany do decyzji P-07; `diagnostyczny` tylko w wariancie diagnostycznym BRB; `slot`
odrzucany (Faza 8); `domyslny` musi wskazywać wpis uruchamiający jądro; ≤ 32 moduły na wpis (pojemności §6).
Format Fazy 5 (`wersja = 1`) nadal przyjmowany jako jeden wpis ze ścieżkami SFS.
Menu (minimalne, pełne — Faza 11): ≥ 2 wpisy i `limit_czasu` > 0 → lista na konsoli, cyfra wybiera, Enter = domyślny,
brak klawisza = domyślny; `uruchom_ponownie`/`wylacz` → `ResetSystem`.

## 6. Inwentarz modułów Live i polityka zasobów

Źródło: **produkcyjne skrypty pakujące** (`package_release_notices`, `package_bsf`, `package_support`,
`package_power_icons`, `package_desktop_images`, `package_galeria`, `package_muzyka`) uruchomione przez builder na
izolowanym stagingu z szablonem dwóch wpisów `grub.cfg` (Live, Instalator) — lista `module2` identyczna jak w produkcji
(bez zgadywania nazw). Inwentarz zapisywany w `.brb-build/6/inwentarz-grub-cfg.txt`.

| Etykieta (jądro) | Plik ISO (przestrzeń podstawowa) | Live | Instalator | Polityka |
|---|---|---|---|---|
| `tapety.pak` | `/BOOT/TAPETY.PAK` | ✔ | ✔ | wymagany (BRB) |
| `bsf-settings` | `/BOOT/USTAWIENIA.BUR` | ✔ | ✔ | wymagany (BRB) |
| `bsf/*` (7 czcionek + 5 informacji licencyjnych) | `/CZCIONKI/{TTF,OTF}/…` (np. `NOTOCOLOREMOJI_COLRV1.TTF`) | ✔ | ✔ | wymagane; ≥ 1 czcionka wymuszana przez BRB |
| `pulpit/test.bmp`, `pulpit/test1.bmp` | `/BOOT/PULPIT/TEST.BMP`, `TEST1.BMP` | ✔ | ✔ | wymagane |
| `zdjecia.pak` (galeria, 16 plików) | `/BOOT/ZDJECIA.PAK` | ✔ | ✔ | **opcjonalny** |
| `muzyka.pak` | — | — | — | opcjonalny; produkcja domyślnie wyłączona (`MUZYKA_W_ISO=0`) |
| `installer.efi` | `/BOOT/INSTALLER/BOOTX64.EFI` (GRUB standalone) | — | ✔ | wymagany w instalatorze |
| `installer.kernel` | `/BOOT/SYSTEM_OPERACYJNY.BIN` (ten sam plik co jądro) | — | ✔ | wymagany w instalatorze |

Live: 17 modułów, Instalator: 19. Pliki informacyjne poza modułami (jak w produkcji, jądro ma własne kopie wbudowane):
`licenses/`, `ikonki/przycisk*.png`, `dane/sponsorze/*.txt` — w drzewie ISO (nazwy Rock Ridge), nieczytane przez BRB.

### 6.1. Pojemności BRB (analiza przed podniesieniem limitów)
- `MODULY_MAKS` 8 → 32; kontrakt jądra `KontraktV1::MAKS_ZAKRESOW = 64` (jądro bez zmian): 7 zasobów bazowych +
  framebuffer + 32 moduły + obraz + informacje = 42 ≤ 64.
- `REJESTR_MAKS` 32 → 64 (test 4B wymaga `7 + 6 + MODULY_MAKS + 1 ≤ REJESTR_MAKS`), `WERYFIKACJA_MAKS_ZASOBOW`
  16 → 48 (9 zasobów tożsamościowych + 32 moduły).
- **Znaleziony defekt pojemności (naprawiony przed podniesieniem limitu):** `Pakiet::zasoby[24]` wypełniane bez
  kontroli granic (7 + moduły + framebuffer) — przy 19 modułach zapis poza tablicą; `przejmowane[24]` z cichym
  obcięciem `np < 24`. Teraz rozmiar `F4B_MAKS_ZASOBOW = 8 + MODULY_MAKS`, kontrola granic z jawną odmową
  (`BRB-E8xx Kontrakt`), bez obcinania.
- Tablice tożsamości planu przejścia `t[16 + MODULY_MAKS]`; pula ramek tablic (64) — wyczerpanie = jawny błąd planu.
- MBI 64 KiB: tag modułu ≤ 16 + 64 B → 32 moduły ≤ 2,5 KiB. Suma modułów ≤ `MODULY_MAKS_LACZNIE` (128 MiB): Live
  ok. 26 MB, instalator ok. 39 MB. Adresy < 4 GiB (tag MB2 typu 3), strony 4 KiB.

## 7. Struktura ISO Fazy 6 (`make iso-brb6`, `narzedzia/brb/zbuduj_iso_brb6.py`)

- El Torito: jeden wpis UEFI (0xEF), bez emulacji → `/EFI.IMG` — **mały** FAT (1 MiB) wyłącznie z
  `\EFI\BOOT\BOOTX64.EFI` (BRB) i `\EFI\BURSZTYN\BRB.CFG`. Zgodnie z poleceniem limit 65535 sektorów jest polityką
  buildera, nie ograniczeniem UEFI — przy małym obrazie nie ma znaczenia.
- ISO 9660 poziom 3 + Rock Ridge: jądro i wszystkie moduły pod nazwami d-znakowymi (czytane przez BRB), pliki
  informacyjne jak w produkcji. Brak `grub.cfg` w ISO (szablon inwentarza usuwany przed budową).
- Jedna kopia konfiguracji (tylko `efi.img`), jedna kopia jądra (moduł `installer.kernel` wskazuje ten sam plik),
  żadnych modułów w `efi.img` — walidator Fazy 6 sprawdza brak duplikatów i niejednoznacznych nazw.
- Determinizm: `SOURCE_DATE_EPOCH`, `mkfs.fat --invariant`, daty plików = epoka (kopie w stagingu, nie dowiązania —
  źródła nie są dotykane), `xorriso -iso-level 3 -R --modification-date -uid 0 -gid 0`. Staging usuwany po budowie.
- Fikstury natywne (wyłącznie `.brb-build/6/fikstury-natywne/`): `--usun`, `--obetnij`, `--zastap`, `--latka`.

## 8. Kontrolery optyczne i defekt emulatora

Referencja podstawowa: **VirtIO SCSI + `scsi-cd`**; wtórna: **PIIX IDE** (`pc`, `ide-cd`); zgodność: q35 AHCI/ATAPI.
Awaria z Fazy 5 odpowiada zgłoszeniu **QEMU #3216** („qemu crash: null-ptr dereference on AHCICmdHdr in
`ahci_pio_transfer`”, https://gitlab.com/qemu-project/qemu/-/issues/3216): stos `ahci_pio_transfer` (`ad->cur_cmd`
== NULL) ← `ide_transfer_start_norecurse` ← `ide_atapi_cmd_reply_end` ← `ide_buffered_readv_cb`, OVMF, AHCI +
`ide-cd`, zgłoszone na QEMU 10.1.2, zależne od czasu (zgłaszający: opóźnienie I/O usuwa objaw — obserwacja, nie
potwierdzona przyczyna). Na stronie zgłoszenia brak stanu, poprawki i commitu naprawczego (stan na 2026-12-02).
Lokalnie: QEMU 8.2.2 (Ubuntu), ramka #0 bez symbolu (+0x55c176) z tym samym łańcuchem wywołań — zgodne z #3216.
Klasyfikacja wyników: awaria procesu emulatora ≠ niepowodzenie gościa/firmware/BRB/harness; runner zgłasza ją jako
„AWARIA EMULATORA” (kod 3) i nigdy jako udany rozruch. Bez aktualizacji QEMU (brak autoryzacji).

## 9. Akceptacja natywna Live (`.brb-build/6/akceptacja6.sh`, wyniki `.brb-build/6/akceptacja/wyniki.txt`)

ISO `0079343185b4…`, prawdziwy rozruch optyczny OVMF → El Torito → BRB → menu (3 wpisy, domyślny po czasie) → ISO 9660
(18 plików przez `ReadBlocks` urządzenia nadrzędnego) → `wejscie_jadra64` → pulpit. Jeden QEMU naraz (blokada runnera).

| Przebieg | Kontroler / maszyna / VGA / RAM | Wynik |
|---|---|---|
| `scsi-q35-1g` | VirtIO SCSI `scsi-cd`, q35, virtio-vga, 1 GiB; aplikacje (Start, Kalkulator, Notatnik + klawiatura) | PASS |
| `ide-pc-2g` | PIIX IDE `ide-cd`, pc, virtio-vga, 2 GiB; aplikacje | PASS |
| `std-scsi-q35-2g` | VirtIO SCSI, q35, **std VGA**, 2 GiB; aplikacje | PASS |
| `scsi-q35-512m` / `scsi-q35-4g` / `ide-pc-8g` | 512 MiB / 4 GiB / 8 GiB | PASS / PASS / PASS |
| `scsi-q35-192m` | za mało RAM | PASS (kontrolowane: `[KERNEL-PANIC] Brak pamieci fizycznej dla ramdysku PSF. Start systemu zatrzymany.`) |
| `menu-instalator` | klawisz `2` w menu BRB → wpis „Instalator Bursztyn OS” (19 plików) | PASS (`[INSTALL] Installer mode ready`, okno kreatora) |
| `ahci-q35-1g` | q35 AHCI/ATAPI (zgodność; QEMU #3216) | PASS (w tym przebiegu bez awarii emulatora; defekt zależny od czasu — nie uznany za usunięty) |

- Audyty globalne W^X / aliasów (24 punkty: przejście, po VMM, po planiście, pulpit): **W+X nadzorca 0 B, W+X
  użytkownik 0 B, alias kodu jądra 0 B, alias kodu użytkownika 0 B, alias RO jądra 0 B, ramki konfliktu 0**.
- ACPI NVS (42 porównania przed / po przygotowaniu / po przejściu / koniec): **0 zmienionych bajtów**.
- Kamienie rozruchu: PASS we wszystkich przebiegach pulpitu (FAIL tylko 192M i menu-instalator — oczekiwane, inny
  punkt końcowy). Galeria (16 zdjęć z `zdjecia.pak`), tapety, czcionki BSF, mysz/klawiatura, aplikacje — zrzuty
  `ekran-*.png` w `.brb-build/qemu/6-akc-*/`.
- Referencja bezpieczna: porównanie z Fazą 5/4C-S2 (te same audyty 0 B, ten sam NVS 0 B), nie z niebezpieczną ścieżką
  GRUB NVS.

## 10. Instalator na jednorazowym dysku (`narzedzia/brb/instalacja_brb6.py`) — **BLOCKED**

Łańcuchy rozdzielone: **Live BRB** (OVMF → El Torito → BRB → `wejscie_jadra64`), **ładunki instalatora** (moduły
`installer.efi` = GRUB standalone + `installer.kernel` z ISO 9660, kopiowane przez instalator na dysk), **zainstalowany
system** (dysk → GRUB z ładunku — bez zmian, Faza 6 nie instaluje BRB). Dysk docelowy: nowy rzadki 4 GiB +
dysk kontrolny 64 MiB (SHA) w `.brb-build/6/instalacja/<przebieg>/`; automatyka produkcyjna `qemu_install.py` bez zmian.

| Próba | Wynik | Klasyfikacja |
|---|---|---|
| 1, 2 | harness nie widział postępu / procesu GUI | **harness**: `qemu_install.py` czyta symbole jądra `xp` pod PA = VA (założenie GRUB); BRB umieszcza jądro elastycznie (R2, tu PA = VA + 0x7D160000). Nakładka przelicza wyłącznie adresy symboli obrazu jądra (jedna delta R2 dla wszystkich segmentów, inaczej odmowa) |
| 3 | `page did not advance` mimo przejścia GUI | **harness**: nieaktualne `.bsf-test/installer-observer.json` (13.11; `page` 2432 → 2528) — nakładka regeneruje jak `test_bsf_installed_qemu.py` |
| 4–7 | kreator przechodzi wszystkie strony (dysk, podsumowanie, potwierdzenie „bursztyn”), zapis GPT/ESP/SYSTEMFILES do 50 %, potem `[VIRTIO-BLK] TIMEOUT … elapsed_ms≈5030 limit_ms=5000` → kontrolowany błąd instalatora | **środowisko hosta**: puls `testy/heartbeat_hosta.py` rejestruje zamrożenie całej VM hosta 5,1–5,2 s kończące się 0,06–1,6 s przed zgłoszeniem gościa (próby 5, 6, 7; próba 4 bez pulsu, ten sam objaw). Znany problem (11.2026, także na czystym HEAD przez GRUB) |

- `[INSTALL] progress=100 stage=COMPLETE` **nieosiągnięte** → rozruch zainstalowanego systemu: **NOT RUN**.
- Bezpieczeństwo: dysk kontrolny niezmieniony we wszystkich próbach (`88d4b8a9…`); zapisy wyłącznie na nowym dysku;
  żadnego zapisu przed potwierdzeniem (asercje automatyki); żaden dysk produkcyjny/hosta nie był podłączony.
- Limit 5 s w sterowniku VIRTIO-BLK jądra **nie** został zmieniony (zmiana jądra nieuzasadniona wąsko).
  Wymaga powtórzenia na hoście bez zamrożeń (lub sprzęt fizyczny).
- **Faza 6-R (2026-12-02, `faza-6-r-akceptacja-instalacji.md`):** próby 4–7 używały `ide-cd` (domyślne w
  `qemu_install.Guest`), nie virtio-scsi. Kontrolowana próba r1 z virtio-scsi zakończyła się tak samo:
  TIMEOUT `elapsed_ms=5055` 86 ms po zamrożeniu całej VM 5,1 s, zmierzonym na wszystkich 4 vCPU. Samo obciążenie CPU
  bez QEMU wywołało zamrożenia 9–287 s (soft lockup potwierdzony przez jądro Linux). Środowisko: **NIESTABILNE**;
  status pozostaje **BLOCKED**.

## 11. Fikstury awaryjne na ścieżce optycznej (`.brb-build/6/fikstury6.sh`)

Każda fikstura: osobne ISO (builder Fazy 6, `--usun/--obetnij/--latka`) w `.brb-build/6/fikstury-natywne/<nazwa>/`,
jeden QEMU, ISO usuwane po przebiegu (SHA w `sha256.txt`).

| Fikstura | Oczekiwane | Wynik |
|---|---|---|
| brak jądra | odmowa przed przejściem | PASS — `BRB-E204` (EFI_NOT_FOUND z ISO), powrót do monitu |
| jądro obcięte (4 000 000 B) | odmowa ELF | PASS — `BRB-E118` |
| metadane natywne zniszczone (łatka 0x1050) | odmowa metadanych | PASS — `BRB-E702` |
| brak wymaganego `USTAWIENIA.BUR` | odmowa wpisu | PASS — `BRB-E804`, zasoby zwolnione |
| moduł pusty (`TEST.BMP` = 0 B) | odmowa wpisu | PASS — `BRB-E804` („plik … jest pusty”) |
| brak opcjonalnego `ZDJECIA.PAK` | pulpit | PASS — „modul opcjonalny nieobecny”, pulpit gotowy |
| CPU bez NX (`qemu64,-nx`) | odmowa | PASS — `BRB-E602` (R2 cpu) |
| brak entropii (`-rdrand,-rdseed`, bez virtio-rng) | kontrolowane zatrzymanie jądra | PASS — `KERNEL-PANIC Brak bezpiecznej entropii … ASLR` |
| wiele nośników: 2. CD (ISO z jądrem 4C-D, ta sama ścieżka) + dysk FAT z `\boot\system_operacyjny.bin` (4C-D) | jądro wyłącznie z nośnika rozruchowego | PASS — rodzic zidentyfikowany (ścieżka identyczna), wczytane 9 379 472 B (4C-S2), nie 9 367 184 B (wabik), pulpit |

Pierwsze uruchomienie trzech ostatnich zakończyło się kodem 2 (błąd składni `--qemu-arg` w moim skrypcie —
infrastruktura, nie wynik); powtórzone z `--qemu-arg=…`.

**BUR v1 natywnie: NOT RUN.** Produkcyjne ISO nie zawiera aplikacji BUR v1 do uruchomienia na ścieżce optycznej bez
budowy diagnostycznego obrazu z aplikacją v1; nie oznaczam PASS. Pokrycie hosta: `test-bur-loader` PASS, mutant
`L4-loader-v1-bez-pieczeci` WYKRYTY_ASERCJA.

## 12. Stres cyklu życia na ścieżce optycznej (`.brb-build/6/luki/`)

Diagnostyczne jądro (`0186b6c6…`, wyłącznie w ISO diagnostycznym `luki/stres/diag-stres.iso`), audyty
zsynchronizowane NMI: **20/20 cykli PASS**; linia bazowa 94 zapieczętowane ramki, 202 999 wolnych, różnica tablic
312 stała; cykl 12 przejściowo `ZYWE-PO-LIMICIE` (**naruszenie limitu czasu oczekiwania na zakończenie procesów** — procesy zakończyły się po limicie, zasoby wróciły do linii bazowej; 20/20 oznacza odzysk w każdym cyklu, nie dotrzymanie limitu w każdym cyklu); audyty globalne 0 B poza celowymi wstrzyknięciami
kontrolnymi (wykryte i wycofane). Pierwsza próba (2 cykle, timeout) unieważniona — moje równoległe obciążenie
(fuzzing) spowalniało TCG; powtórzona bez obciążenia.

## 13. Testy hosta, fuzzing i mutanty

**Regresje hosta R1A–6** (`.brb-build/6/regresje6.sh`, sekwencyjnie, bez QEMU, źródła zamrożone): 28 celów,
**wszystkie exit=0**: `test-brb-konfiguracja` (T-CFG + fuzz 1M), `test-brb-iso9660` (T-ISO + fuzz 1M),
`test-brb-blok-iso`, `test_waliduj_iso_brb.py` (ISO Fazy 5 z kopią referencyjną BRB), `test-4cs2-ramki-kodu-host`,
`test-4cs-wx-host`, `test-brb-host`, `test-brb-r2`, `test-brb-4b`, `test-r1a-pamiec-host`, `test-r1b-wejscie-host`,
`test-brb-jadro`, `test-brb-jadro-4cs2`, `test-bur-loader`, `test-bur-v2-aslr-host`, `test-punkt-zwrotu-syscalla-host`,
`test-vmm-synchronizacja-host`, `test-vmm-zakres-host`, `test-zakonczenie-procesu-host`, **`test-stos-jadra` (limit
6144 B)**, `test-psf-przenoszenie-host`, `test-dzwieku-repair`, `test-telemetria-urzadzen-host`, `test-zasobnik-host`,
`test-bsf-host`, `test-bsf-resources-host`, `test-shell-host`, `test-virtio-pci`. ASan/UBSan tam, gdzie cele je włączają.

**Fuzzing (≥ 1M wykonań na cel parsera):**

| Cel | Wykonania | Ziarno | Wynik |
|---|---|---|---|
| ISO 9660 (mutacje struktur na korpusie) | 1 000 000 | `0x42524236` | poprawne 696 923 / odrzucone 303 077, 0 błędów (ASan/UBSan) |
| `BRB.CFG` format Fazy 5 | 1 000 000 | `0x42524235` (stałe w teście) | poprawne 10 332 / odrzucone 989 668, 0 błędów |
| `BRB.CFG` pełna gramatyka | 1 000 000 | `0xd3c2743521500d5b` (wypisywane) | poprawne 68 938 / odrzucone 931 062, 0 błędów |

Korpus ISO (`.brb-build/6/fikstury/`, `regresje/korpus-iso-sha256.txt`): `el-torito.iso d3448f42…`,
`poprawny-rr.iso 9017d839…`, `poprawny-joliet.iso 1ee29814…`, `poprawny-goly.iso 8aaba533…`, `manifest.txt 718b29bb…`
(307 plików). **Defekt fikstury znaleziony i naprawiony:** `xorriso -as mkisofs` domyślnie dodaje Rock Ridge —
„goły” był identyczny z RR; teraz `--norock` (inne fikstury bitowo bez zmian); T-ISO 1M powtórzony: PASS.

**Mutanty** (sanitizer raportowany osobno; INFRASTRUKTURA nie jest wykryciem):

| Zestaw | Wynik |
|---|---|
| 6 (nowe kontrole: ISO I1–I12, Block I/O B1–B6, BRB.CFG C1–C10) | 27/28 WYKRYTY_ASERCJA; **I9 przeżył — równoważny** (ścieżka walidowana ≤ 8 składników przed przejściem; kontrola głębokości w przejściu nieosiągalna, zostaje jako obrona w głąb). Pierwszy przebieg: przeżyły I11, B3, B4 → dopisane testy (śmieci w ogonie sektora na nośniku; MediaId zmieniony przy firmware, które go nie sprawdza; odczyt za `LastBlock` wprost przez adapter); B3 najpierw tylko WYKRYTY_SANITIZER (wydruk FAIL ginął w buforze przy `_exit` LSan) → stdout niebuforowane + zwolnienie stron |
| 5 (parser Fazy 5, P1–P12 + P3b/P4b/P8b dla pełnej gramatyki) | patrz §13.1 |
| 4cs2 (K1–K15, L0–L4) | 19 WYKRYTY_ASERCJA, **K13 WYKRYTY_SANITIZER**, kontrole przeżyły, drzewo niezmienione |
| 4cs | wszystkie wykryte, kontrola przeżyła |

### 13.1. Zestaw 5 po przepisaniu parsera

Pierwszy przebieg Fazy 6 przerwany: kontrola TIMEOUT — `test-brb-konfiguracja` z domyślnym fuzzingiem 1M przekraczał
limit 600 s na mutanta (**infrastruktura**, nie wykrycie) → mutanty dostają `BRB_FUZZ_CFG=20000` (1M tylko w regresji).
Drugi przebieg: P3/P4/P8/P11 = INFRASTRUKTURA (wzorce nie istniały po przepisaniu) → wzorce przeniesione na nowy kod,
dodane P3b/P4b/P8b dla pełnej gramatyki; P4b przeżył → dopisany test samotnego CR i granicy 16 384 B w pełnym formacie.

| Mutant | Wynik końcowy |
|---|---|
| P1, P2, P3, P4, P4b, P5, P6, P8, P9, P10, P11, P12 | WYKRYTY_ASERCJA |
| P3b (limit 32 modułów, pełny) | **WYKRYTY_SANITIZER** — test 33 modułów istnieje, ale zapis poza tablicą przerywa proces (ASan) przed asercją |
| P7 (prefiks `bursztyn.`) | PRZEŻYŁ — **równoważny**: lista dozwolonych porównuje pełne nazwy `bursztyn.…` (kontrola prefiksu redundantna) |
| P8b (limit rozmiaru na wejściu, pełny) | PRZEŻYŁ — **równoważny** tylko w tej postaci (`* 2`): pełny `uint64_t` nadal sprawdzany przed zawężeniem do `uint32_t`, a 16–32 KiB odrzuca `parsuj_pelny`. Faza 6-R: usunięcie kontroli (P8c) **nie** jest równoważne (2^32 + k → k B) — dodany test i mutant P8c: WYKRYTY_ASERCJA |

## 14. ISO Fazy 6 — artefakty, odtwarzalność, inwentarz GRUB

| Artefakt | Rozmiar | SHA-256 |
|---|---|---|
| `.brb-build/6/BursztynOS-BRB-eksperymentalny.iso` | 41 674 752 B | `0079343185b40c7eb6f963350df342f5916441f03faed20ac39eacc8f59c2270` |
| BRB Fazy 6 (`.brb-build/uefi/brb-x64.efi`, kopia `.brb-build/6/pliki/brb-x64-b91f4044-6.efi` r/o) | 173 056 B | `b91f40441b3316c164596b6356d676fc5263d3940e1b1e8178fccb5960aeb62c` |
| Jądro (4C-S2, niezmienione) | 9 379 472 B | `75668e080b40f4a435529800273ad4aeeb4a2548f60ef552c792a5f06681afb9` |
| ISO Fazy 5 (niezmienione, r/o) + kopia | 23 445 504 B | `5f9c72014edabcbc8c5d1697dbefaac3565572e545195a754458b34fe5d13021` |
| BRB Fazy 5 (kopia r/o) | 147 968 B | `a80c5632e9c28cc79848b8edee67c504a387e622023213da6152996891f1e3ce` |

- **Odtwarzalność: PASS.** `make -n iso-brb6` posłużył tu tylko do wydobycia polecenia buildera. Faza 6-R wykonała
  rzeczywistą drugą budowę pełnym builderem z epoką `1796157241` (`.brb-build/6r/odtwarzalnosc/ponowna.iso`): wynik
  `0079343185b4…`, identyczny bajt w bajt (`cmp`).
- Walidacja Fazy 6 (`waliduj_iso_brb.py --faza6`): PASS — mały `efi.img` (1 MiB FAT12: BRB + `BRB.CFG`), wszystkie
  ścieżki konfiguracji rozwiązane w ISO 9660 z SHA, brak niejednoznacznych/zdublowanych kopii.
- **Inwentarz GRUB (ISO zawiera bajty GRUB):** `/BOOT/INSTALLER/BOOTX64.EFI` 3 809 280 B (`30d596b7…`, sygnatura GNU
  GRUB — ładunek instalatora instalowany na dysk; licencja GPLv3+), `/LICENSES/GRUB_COPYRIGHT.TXT`; jądro zawiera
  tekst „GRUB ” w łańcuchach (komunikaty). Łańcuch rozruchu Live nie używa GRUB. Artefakt **nie jest
  dystrybuowany**; dystrybucja wymagałaby spełnienia GPLv3 dla ładunku GRUB (źródła/oferta).

## 15. Bezpieczeństwo — regresje (stan)

| Kontrola | Wynik |
|---|---|
| W^X jądra i aplikacji, aliasy (audyty globalne, wszystkie przebiegi natywne) | PASS — 0 B |
| WP/NXE/SMEP/SMAP (stan CPU po `wejscie_jadra64`, `[WEJSCIE64] stan CPU i kontrakt poprawne`) | PASS |
| Entropia (brak → kontrolowane zatrzymanie) | PASS |
| PZB (instalator: `[PZB] … DENY` dla nieuprawnionych operacji w trakcie instalacji, testy hosta) | PASS |
| ACPI NVS | PASS — 0 B |
| Cykl życia ramek / zakończenie procesów (stres 20/20, testy hosta) | PASS |
| Limit stosu 6144 B | PASS |
| Pieczętowanie ramek kodu, własność pamięci (mutanty 4cs2, testy 4B/R2) | PASS |
| Regresje hosta R1A–6 | PASS |

## 16. Ograniczenia, miejsce na dysku, stan Git, warunki Fazy 7

- Ograniczenia: instalacja nieukończona (§10, BLOCKED — host; potwierdzone w Fazie 6-R); BUR v1 natywnie: PASS w
  Fazie 6-R; luka K15 w obronie w głąb (Faza 6-R §10, propozycja osobnej poprawki); AHCI/ATAPI zależne od defektu
  QEMU #3216 (bez aktualizacji QEMU); sprzęt fizyczny niezweryfikowany; menu tekstowe minimalne (pełne — Faza 11);
  `muzyka.pak` nieobecna (produkcja `MUZYKA_W_ISO=0`; wariant z muzyką NOT RUN).
- Dysk: `.brb-build/6` ≈ 311 MB (dyski instalacyjne rzadkie), `.brb-build/qemu` ≈ 206 MB; wolne ≈ 10,6 GB (≥ 2 GiB
  zachowane przez cały czas). Bez dodatkowego sprzątania historycznych artefaktów.
- Git: brak commitów; 16 zmienionych plików śledzonych (+602/−37), 20 nowych (kod BRB, narzędzia, testy, dokumenty);
  `jadro/` bez zmian.
- Warunki przed Fazą 7: (1) powtórzenie instalacji z ISO BRB do `COMPLETE` + rozruch zainstalowanego dysku na hoście
  bez zamrożeń; (2) decyzja o BUR v1 natywnie (diagnostyczny obraz albo akceptacja pokrycia hosta); (3) wyraźna zgoda
  użytkownika.
