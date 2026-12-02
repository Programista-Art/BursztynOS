# Faza 5 — eksperymentalne ISO UEFI Bursztyn OS z oryginalnym BRB

Status: **PASS w zakresie demonstrowanym (QEMU/OVMF, x86-64)** — eksperymentalne, nie produkcyjne. Gałąź `feature/bootloader`, baza `5253608`.
Bez commitów. ISO wyłącznie w `.brb-build/5/`; `BursztynOS.iso`, instalator i obrazy produkcyjne nietknięte.

## Punkty kontrolne

| # | Etap | Stan |
|---|---|---|
| 1 | Linia bazowa: Git, sumy artefaktów, miejsce, odtwarzalność BRB po sprzątaniu | ZAKOŃCZONY |
| 2 | Parser `BRB.CFG` + integracja w BRB + testy hosta | ZAKOŃCZONY |
| 3 | Generator konfiguracji, `iso-brb`, `efi.img`, El Torito, walidator niezależny | ZAKOŃCZONY |
| 4 | Rozruch optyczny QEMU/OVMF, diagnoza awarii AHCI | ZAKOŃCZONY |
| 5 | Macierz akceptacji (audyty W^X, NVS, aplikacje) | ZAKOŃCZONY |
| 6 | Regresje hosta, mutanty, regresje natywne | ZAKOŃCZONY |
| 7 | Raport końcowy | ZAKOŃCZONY |

## 1. Źródło wymagań

W historii rozmów nie ma osobnej, pełnej instrukcji Fazy 5 — wcześniejsze akceptacje faz zawierały wyłącznie zakaz jej
rozpoczęcia. Wymagania wiążące: `plan-rozwoju.md` (Faza 5: `BRB.CFG` — podzbiór, `iso-brb` z `efi.img`, generator,
nazwa ISO, ryzyko R-07), `plan-testow.md` §6 (kryteria 1–5), `architektura-uefi.md` §2.2 i §4 (ścieżki, brak
wyszukiwania po innych dyskach, konfiguracja wbudowana przy braku/uszkodzeniu pliku) oraz polecenie z 2026-12-01
(lista rezultatów, zakres, ograniczenia).

## 2. Architektura rozruchu ISO (bez GRUB)

```
firmware UEFI (OVMF)
  └─ El Torito: katalog rozruchowy, jedyny wpis platformy 0xEF (UEFI), bez emulacji -> /efi.img (FAT16, 22 MiB)
       └─ firmware montuje efi.img jako wolumin (Simple File System) i uruchamia \EFI\BOOT\BOOTX64.EFI = BRB
            ├─ \EFI\BURSZTYN\BRB.CFG        konfiguracja (generator) - jeden wpis, moduły, linia poleceń
            ├─ \boot\system_operacyjny.bin  zaakceptowane jądro 4C-S2 (stripped, 75668e08…)
            └─ \boot\tapety.pak             moduł tapet (make tapety.pak, ffa30925…)
       BRB: walidacja ELF/metadanych, R2 (baza fizyczna z firmware), 4B (MBI, mapa, GOP, ACPI, moduły),
            4C (ExitBootServices, tablice przejścia) -> wejscie_jadra64 (natywne wejście 64-bit, bez MB2/GRUB)
```

BRB czyta pliki **wyłącznie** z woluminu, z którego sam został uruchomiony (obraz El Torito) — bez czytnika ISO9660
(Faza 6) i bez przeszukiwania innych urządzeń (`architektura-uefi.md` §4). Jedynym plikiem drzewa ISO9660 poza
katalogiem rozruchowym jest `/efi.img`.

## 3. Format `BRB.CFG` (wersja 1, podzbiór Fazy 5)

Plik `\EFI\BURSZTYN\BRB.CFG`. Parser: `rozruch/brb/wspolne/konfiguracja.{h,cpp}` (czysta logika, bez alokacji, bez UEFI).

```
# komentarz (wiersz zaczynający się od '#', po pominięciu spacji)
wersja = 1                                   # pierwszy wpis, wymagany, wyłącznie 1
tytul = Bursztyn OS (BRB eksperymentalny)    # opcjonalny, ASCII 0x20-0x7E, <= 47 B
jadro = \boot\system_operacyjny.bin          # wymagany
linia = bursztyn.refresh=60 bursztyn.video=1280x720   # opcjonalna
modul = \boot\tapety.pak tapety.pak wymagany # 0..8 wpisów: ścieżka etykieta wymagany|opcjonalny
```

| Reguła | Wartość |
|---|---|
| Kodowanie | wyłącznie ASCII 0x20–0x7E i LF; CR tylko bezpośrednio przed LF; NUL, TAB, BOM, UTF-8 → błąd |
| Rozmiar pliku / wiersza | ≤ 4096 B / ≤ 255 B |
| Klucze | `wersja` (pierwszy), `tytul`, `jadro`, `linia`, `modul`; nieznany → błąd; każdy poza `modul` najwyżej raz |
| Ścieżka | prefiks `\boot\`, składniki `[A-Za-z0-9._-]+` rozdzielone `\`, bez pustych, `.` i `..`, bez końcowego `\`, ≤ 96 B |
| Moduł | dokładnie 3 pola rozdzielone pojedynczą spacją; etykieta = reguły tagu MB2 typu 3 (ASCII 0x21–0x7E, ≤ 63, bez powtórzeń); ≤ 8 modułów |
| Linia poleceń | parametry `bursztyn.<nazwa>=<wartość>`, nazwa `[a-z0-9.]` (bez kropki na brzegu), wartość `[A-Za-z0-9._-]{1,32}`, pojedyncze spacje, ≤ 16 parametrów, bez powtórzeń nazw, ≤ 255 B |

**Błąd albo brak pliku → konfiguracja wbudowana** (dotychczasowe zachowanie BRB: `\boot\system_operacyjny.bin`,
`bursztyn.refresh=60 bursztyn.video=1280x720`, `tapety.pak` wymagany, `test8k.bmp` opcjonalny). Parser nigdy nie
zwraca stanu częściowego (przy błędzie wynik jest nadpisywany konfiguracją wbudowaną). Log: `[BRB] konfiguracja:
BLAD BRB-E9xx wiersz=N <opis> - konfiguracja wbudowana`; ekran: „Konfiguracja: błąd BRB.CFG (BRB-E9xx, wiersz N) -
wbudowana.” Kody BRB-E9xx = `BladKonfiguracji` (1 = pusty … 22 = powtórzony parametr). Lista modułów z pliku przechodzi
dodatkowo przez `waliduj_opisy` (ten sam walidator co ładowanie 4B), a ładowanie modułów i weryfikacja informacji
rozruchu (MBI) używają tej samej linii poleceń.

Uzasadnienie zawężeń: konfiguracja leży na tym samym woluminie co jądro (ten sam poziom zaufania), ale parser jest
pierwszym kodem BRB przetwarzającym tekst z nośnika — dlatego zbiór znaków, klucze, ścieżki i parametry są zamknięte,
a każdy limit sprawdzany przed kopiowaniem do buforów o stałym rozmiarze.

## 4. Generator i cel `iso-brb`

- `narzedzia/brb/generuj_brb_cfg.py` — deterministyczny (stała kolejność, LF, bez czasu i ścieżek hosta); stosuje te
  same reguły co parser i odmawia zapisu konfiguracji, której BRB by nie przyjął.
- `narzedzia/brb/zbuduj_iso_brb.py` — `mkfs.fat -F 16 --invariant -i 42524235`, `mmd`/`mcopy` z `SOURCE_DATE_EPOCH`,
  `fsck.fat -n`, `xorriso -as mkisofs -R --modification-date=… -uid 0 -gid 0 -e efi.img -no-emul-boot`. Epoka = czas
  commita HEAD (`git log -1 --format=%ct`). Pośredni `efi.img` usuwany po budowie (zawarty w ISO; SHA w manifeście).
  Odmowa, gdy `efi.img` > 65535·512 B (R-07: 16-bitowe pole *Sector Count*).
- `narzedzia/brb/waliduj_iso_brb.py` — niezależny walidator (własne parsery ISO9660, El Torito, FAT12/16, PE32+).
- `make iso-brb` = BRB + `tapety.pak` + konfiguracja + `test-brb-konfiguracja` → budowa → walidacja → testy mutacyjne
  walidatora. Żaden cel produkcyjny nie zależy od `iso-brb`.
- `narzedzia/brb/uruchom_ovmf.py --iso … --iso-kontroler ide|virtio-scsi` — ISO jako napęd optyczny (tylko odczyt);
  wykrywanie samoistnego zakończenia procesu QEMU („AWARIA EMULATORA”, kod 3) zamiast mylącego TIMEOUT.

## 5. Zmiany w BRB

| Plik | Zmiana |
|---|---|
| `rozruch/brb/wspolne/konfiguracja.{h,cpp}` | nowy parser |
| `rozruch/brb/uefi/program.cpp` | `wczytaj_konfiguracje()` przed odczytem jądra; ścieżka jądra, moduły i linia poleceń z konfiguracji |
| `rozruch/brb/uefi/faza_4b.{h,cpp}` | `KontekstF4b::linia_polecen` (MBI i weryfikacja informacji) |
| `rozruch/brb/uefi/plik_jadra.{h,cpp}` | opcjonalna ścieżka ASCII do logu (wcześniej zawsze ścieżka jądra) |
| `Makefile` | `konfiguracja.cpp` w źródłach BRB; cele `iso-brb`, `test-brb-konfiguracja` |
| `testy/test_brb_host.cpp` | 5 oczekiwań zaktualizowanych o dodatkowe otwarcie `BRB.CFG` (dokładne liczniki, bez osłabienia) |

Zaakceptowany BRB 4C (`11c626b0…`, 137 728 B) pozostaje niezmieniony w `.brb-build/4c/pliki/`; odbudowa z drzewa
sprzed zmian Fazy 5 dała bajtowo identyczny plik (dowód, że sprzątanie nie usunęło nieodtwarzalnych wejść).

## 6. Artefakty

| Artefakt | Rozmiar | SHA-256 |
|---|---|---|
| **ISO** `.brb-build/5/BursztynOS-BRB-eksperymentalny.iso` | 23 445 504 | `5f9c72014edabcbc8c5d1697dbefaac3565572e545195a754458b34fe5d13021` |
| BRB Fazy 5 (`\EFI\BOOT\BOOTX64.EFI`, `.brb-build/uefi/brb-x64.efi`) | 147 968 | `a80c5632e9c28cc79848b8edee67c504a387e622023213da6152996891f1e3ce` |
| `BRB.CFG` (generator) | 355 | `e29eca4fbce60a9c85b10f93f7f01a7b2be623c95536b2ac07c45d7743f56d97` |
| jądro (`\boot\system_operacyjny.bin` = zaakceptowane 4C-S2 stripped) | 9 379 472 | `75668e080b40f4a435529800273ad4aeeb4a2548f60ef552c792a5f06681afb9` |
| `tapety.pak` (`make tapety.pak`, bajtowo = pakiet zaakceptowanych woluminów) | 10 977 056 | `ffa3092541786c066b4121354ad0f81d84f6e3da26268546b0e1b3bd64e432e1` |
| `efi.img` (FAT16, w ISO; kopia pośrednia usunięta) | 23 068 672 (45 056 × 512 B) | w `iso-brb-manifest.json` |
| zaakceptowany BRB 4C (niezmieniony) | 137 728 | `11c626b0c879b407b72467715c97ff3464422e2a3f0ab8874ed9b98bcb3358c6` |
| niezależna kopia ELF z zamrożonych źródeł 4C-S2 (niezmieniona) | 14 588 984 | `138f2e838710500d6accf0a1b1d985055fbe50ff6e95f719415267672a0e36f5` |

Odtwarzalność: dwie kolejne budowy `make iso-brb` dały identyczny SHA-256 ISO (epoka = commit `5253608`,
`1796157241`). BRB z drzewa sprzed zmian odtworzył się bajtowo jako `11c626b0…`; `tapety.pak` — jako `ffa30925…`.

## 7. Walidacja ISO i El Torito (niezależny walidator) — PASS

- PVD: etykieta `BURSZTYN_BRB`, 11 448 bloków × 2048 B = rozmiar pliku; drzewo ISO9660: `/BOOT.CAT`, `/EFI.IMG`.
- Boot Record El Torito; katalog rozruchowy LBA 33: wpis walidacyjny (Header ID 1, platforma **0xEF**, suma
  kontrolna 0, klucz 55 AA); jedyny wpis rozruchowy: 0x88, **bez emulacji**, LBA 34 = extent `/efi.img`,
  *Sector Count* 45 056 × 512 B = rozmiar `efi.img` (R-07: zmierzone 22 MiB < 32 MiB — mieści się w polu 16-bit).
- FAT16 (kopie FAT zgodne, łańcuchy bez pętli): dokładnie 4 pliki, SHA-256 każdego = wejście; `BOOTX64.EFI`: PE32+
  x86-64, podsystem 10, DYNAMIC_BASE + NX_COMPAT, sekcje `.text .rdata .bss .reloc` bez W+X.
- Brak GRUB: brak nazw `*grub*` w ISO9660 i FAT, brak sygnatur GRUB w BRB; łańcuch rozruchu nie zawiera GRUB.
- Testy mutacyjne walidatora (w pamięci): **31 PASS / 0 FAIL** — platforma, suma, klucz, wskaźnik, emulacja,
  Sector Count, LBA, Boot Record, CD001, rozmiar woluminu, bajt BRB, linia w `BRB.CFG`, nazwa GRUBX64, 55AA FAT,
  pętla FAT, rozbieżne kopie FAT, zestaw plików (nadmiar/brak), PE (podsystem, maszyna, W+X, NX, sygnatura GRUB, MZ).

## 8. Parser i generator — PASS

- `test-brb-konfiguracja` (ASan/UBSan): **5 865 sprawdzeń, 0 błędów** — konfiguracja wbudowana = dotychczasowe
  zachowanie, przypadki poprawne (CRLF, komentarze, spacje, granice: 8 modułów, 16 parametrów, ścieżka 96 B, wiersz
  255 B, plik 4096 B), wszystkie 22 kody błędów z numerem wiersza i powrotem do konfiguracji wbudowanej, 14 złych
  ścieżek, 12 niedozwolonych parametrów, fuzzing mutacyjny 200 000 iteracji (dokładne bufory pod ASan), plik z generatora.
- `test-brb-host`: 11 081 / 48 665 / 248 sprawdzeń, 0 błędów; T-PE i 32 mutacje PE odrzucone (nowy BRB).
- Mutanty parsera (zestaw `5`, wyrocznia `test-brb-konfiguracja`): kontrola PRZEŻYŁ; **P1–P12 wykryte (12/12)** —
  10 asercją; P3 (przepełnienie tablicy modułów) i P7 (brak kontroli prefiksu parametru) — sanitizer: usunięcie kontroli
  odsłania odczyt poza bufor, nieosiągalny w kodzie właściwym (chroniony właśnie tą kontrolą).

## 9. Rozruch optyczny w QEMU/OVMF — PASS (z udokumentowanym defektem emulatora AHCI)

Macierz `.brb-build/5/akceptacja.sh` (sekwencyjnie, S3 włączone, OVMF 2024.02, QEMU 8.2.2, TCG), ISO podłączone
wyłącznie jako napęd optyczny, bez innych dysków:

| Przebieg | Napęd | Wynik | Uwagi |
|---|---|---|---|
| q35-1g-scsi | virtio-scsi `scsi-cd` | PASS — pulpit, Kalkulator, Notatnik | audyty + NVS |
| pc-2g-ide | PIIX IDE `ide-cd` (DVD-ROM) | PASS — pulpit, aplikacje | audyty + NVS |
| std-q35-1g-scsi | `scsi-cd`, karta std (Bochs VBE) | PASS — pulpit, aplikacje | audyty + NVS |
| pc-2g-scsi | `scsi-cd` | PASS | audyty |
| q35-1g-ahci-1..3 | AHCI/SATA `ide-cd` | PASS ×3 | bez audytów |
| neg: błędny `BRB.CFG` (nieznany klucz) | `scsi-cd` | PASS — `BRB-E907 wiersz=8`, konfiguracja wbudowana, pulpit | ISO tymczasowe usunięte po teście (SHA `a4442026…`) |
| vvfat bez `BRB.CFG` (nowy BRB) | virtio-blk | PASS — „brak BRB.CFG - konfiguracja wbudowana”, pulpit | regresja ścieżki 4C |

Każdy PASS: `BdsDxe: starting Boot0001 "UEFI QEMU … CD-ROM/DVD-ROM"`, `[BRB] konfiguracja: BRB.CFG poprawny`,
`[BRB] 4C skok: wejscie_jadra64 VA=0x11960A`, `[WEJSCIE64] stan CPU i kontrakt poprawne`, moduł `tapety.pak`
znaleziony przez jądro, `[SYSTEM] Pulpit gotowy.`, kamienie rozruchu PASS. Zrzuty PNG (bezpośrednio z QMP, bez PPM):
`.brb-build/qemu/5-akc-*/ekran-{start,kalkulator,notatnik,koniec}.png`.

**Defekt emulatora (nie BRB):** pierwsza próba na q35+AHCI zakończyła się TIMEOUT; diagnoza: proces QEMU 8.2.2 ginie
SIGSEGV (NULL) w `ide_transfer_start_norecurse` ← `ide_atapi_cmd_reply_end` (ścieżka ATAPI kontrolera AHCI) podczas
dużych odczytów OVMF z CD (coredumpctl: 7 zrzutów; przebiegi diagnostyczne z domyślnym CPU: 5/6 awarii; profil
produkcyjny: 1/4). Gość się nie zawiesza — ginie emulator. Kontrolery PIIX IDE i virtio-scsi: 0 awarii. Runner
rozpoznaje teraz samoistne zakończenie QEMU („AWARIA EMULATORA”, kod 3). Na sprzęcie fizycznym nie badano.

## 10. Audyty bezpieczeństwa w czasie działania — PASS

- Audyt tablic (per CR3 i globalny, 4 konfiguracje, etapy: przejście BRB, po VMM, po planiście, pulpit z 4–8
  przestrzeniami procesów): **W+X nadzorcy 0 B, W+X użytkownika 0 B, alias kodu jądra 0 B, alias kodu użytkownika 0 B,
  alias RO jądra 0 B, ramki konfliktu 0, konflikty między przestrzeniami 0 B**; WP, NXE, SMEP, SMAP aktywne po VMM.
- **ACPI NVS: 33 porównania regionów (5 regionów q35, 5 pc, 3 std; etapy po przygotowaniu BRB, po przejściu, koniec)
  — 0 zmienionych bajtów.**

## 11. Regresje i mutanty — PASS

`.brb-build/5/regresje.sh`: 29/29 exit 0 — `test-brb-konfiguracja`, walidator ISO, `test-4cs2-ramki-kodu-host`,
`test-4cs-wx-host`, `test-brb-host`, `test-brb-r2`, `test-brb-4b`, `test-r1a-pamiec-host`, `test-r1b-wejscie-host`,
`test-brb-jadro` (+ jądro 4C-S2), `test-bur-loader`, `test-bur-v2-aslr-host`, `test-punkt-zwrotu-syscalla-host`,
`test-vmm-synchronizacja-host`, `test-vmm-zakres-host`, `test-zakonczenie-procesu-host`, `test-stos-jadra`
(maks. ramka 5 536 B ≤ 6 144), `test-psf-przenoszenie-host`, `test-dzwieku-repair`, `test-telemetria-urzadzen-host`,
`test-zasobnik-host`, `test-bsf-host`, `test-bsf-resources-host`, `test-shell-host`, `test-virtio-pci`; mutanty `5`,
`4cs2`, `4cs`. Usunięte wcześniej programy testów hosta odbudowały się procedurami Makefile; nie brakowało żadnego
nieodtwarzalnego wejścia.

Weryfikacja 4C-S2 (wymagania utrzymane): K1–K12 i L1–L4 wykryte asercją; **K13 — WYKRYTY_SANITIZER** (wykrycie, ale
nie asercja semantyczna); **K14 i K15 — PRZEŻYŁ, równoważne** (uzasadnienie bez zmian: `faza-4c-s2-aliasy-kodu-uzytkownika.md`
§15); zestaw `4cs` 12/12. Globalne fizyczne W^X: potwierdzone audytem globalnym na jądrze uruchomionym z ISO.

## 12. Statusy

| Kryterium | Status |
|---|---|
| Linia bazowa, artefakty referencyjne nienaruszone | PASS |
| Parser `BRB.CFG` (ograniczony, testy, fuzzing, mutanty) | PASS |
| Generator deterministyczny | PASS |
| Cel `iso-brb` odizolowany, ISO odtwarzalne | PASS |
| `efi.img` FAT, El Torito UEFI, BRB jako `EFI/BOOT/BOOTX64.EFI`, jądro 4C-S2, `tapety.pak` | PASS |
| Niezależna walidacja ISO (+ mutacje) | PASS |
| Rozruch optyczny QEMU/OVMF: PIIX IDE, virtio-scsi | PASS |
| Rozruch optyczny q35 AHCI | PARTIAL — PASS 3/3 w macierzy, ale sporadyczna awaria emulatora QEMU 8.2.2 |
| Natywne wejście `wejscie_jadra64`, pulpit, aplikacje BUR (Kalkulator, Notatnik) | PASS |
| W^X jądra i aplikacji (audyty globalne) | PASS |
| ACPI NVS | PASS |
| Regresje hosta i mutanty | PASS |
| Plan testów §6 pkt 1–5 | PASS (pkt 2/4: porównanie z GRUB z tego samego ISO nie dotyczy — ISO nie zawiera GRUB; porównanie z logiem zaakceptowanej ścieżki 4C-S2) |
| §6 pkt 6–7 (instalator, A/B) | NOT RUN — poza zakresem Fazy 5 |
| BUR v1 natywnie | NOT RUN — obraz zawiera wyłącznie aplikacje BUR v2 (pokrycie: test hosta loadera, mutant L4) |
| Stres cyklu życia procesów | NOT RUN w Fazie 5 (wynik i timeout cyklu 1 udokumentowane w 4C-S2 §13) |
| Sprzęt fizyczny, Secure Boot, BIOS | NOT RUN / poza zakresem |

## 13. Zużycie miejsca

Przed Fazą 5: 11 695 702 016 B wolnego; po zakończeniu: 11 398 594 560 B (−297 MB, w tym ISO 23 MB, przebiegi QEMU
Fazy 5 ok. 30 MB, odbudowane programy testów hosta i logi). Bez PPM, bez duplikatów ISO, bez pełnych zrzutów pamięci.

## 14. Ograniczenia i warunki wstępne Fazy 6

- Eksperymentalne; brak dowodów dla sprzętu fizycznego, innych firmware niż OVMF 2024.02 i Secure Boot.
- Wszystkie pliki rozruchowe w `efi.img` (22 MiB); większe zestawy modułów przekroczą 32 MiB (R-07) — Faza 6:
  czytnik ISO9660 na `BLOCK_IO` i mały `efi.img`.
- Brak menu i wielu wpisów; parser to podzbiór (jeden wpis). Powrót do konfiguracji wbudowanej przy błędzie jest
  zgodny z `architektura-uefi.md` §4, ale ukrywa błąd przed użytkownikiem poza komunikatem ekranowym i logiem.
- QEMU 8.2.2 + AHCI ATAPI: sporadyczna awaria emulatora; testy optyczne powinny używać PIIX/virtio-scsi albo nowszego QEMU.
- Fazy 6 nie rozpoczęto. Warunki: akceptacja Fazy 5; decyzja o kontrolerze referencyjnym CD w testach; projekt czytnika
  ISO9660 (fuzzing), pełny parser `BRB.CFG` (wiele wpisów, menu), wpisy Live/instalatora.
