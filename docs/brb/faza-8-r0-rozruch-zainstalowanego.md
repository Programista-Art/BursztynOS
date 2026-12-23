# Faza 8-R0 (EKSPERYMENTALNA): natywny rozruch BRB zainstalowanego systemu testowego z osobnego nośnika

Data: 2026-12-03. Gałąź `feature/bootloader`, HEAD `8e526b7` (bez commitów; zmiany w drzewie roboczym).
Zakres: wąski wyjątek od kolejności faz (Faza 7 nie jest wymagana wcześniej). Poza zakresem: pełna Faza 8, 6-S, 7,
12, 15, migracja, usunięcie GRUB-a. **6-R nie zostaje uznana za zaliczoną.**

## 1. Wynik

| Obszar | Status | Dowód |
|---|---|---|
| BRB z osobnego nośnika → zainstalowany system (KVM, S3 włączone) do pulpitu | **PASS** | §6.3, sesje `poz-1`, `poz-2` |
| Identyfikacja celu: GUID dysku/ESP/BSP2, GPT z kontrolą, para z jednego dysku | **PASS** | log `[BRB] 8R0:`; testy hosta §5.1 |
| Stan rozruchu LBA 2046/2047 tylko do odczytu, odmowa stanów nieobsługiwanych | **PASS** | §6.2 (uszkodzony, oczekujący) |
| Przypięty skrót SHA-256 całego pliku jądra przed ELF | **PASS** | §6.2 (uszkodzone jądro), §6.3 |
| Brak zapisów BRB (Block I/O, stan, grubenv, ESP, NVRAM systemu) | **PASS** | `wr_operations=0` na wszystkich urządzeniach przy przekazaniu i przy każdej odmowie |
| Brak `OBRAZ_NA_ACPI_NVS`; przydziały BRB poza ACPI NVS | **PASS** | `[BRB] R2: zaden wlasny przydzial nie nachodzi na ACPI NVS` |
| WP, NXE, SMEP, SMAP; audyt globalny tablic stron | **PASS** | CR0 `0x80010033`, CR4 `0x300668`, EFER `0xd01`; W+X=0, aliasy=0 |
| Klawiatura, mysz, Notatnik, Kalkulator | **PASS** | zrzuty `poz-1/02…08`, `7×6=42` |
| Trwałość pliku przez drugi rozruch BRB + odczyt na hoście | **PASS** | §6.4 |
| Oryginalny dysk `kvm1`, sentinel, zaakceptowany BRB | **NIEZMIENIONE** | §6.6 |
| Fikstury negatywne (stan uszkodzony, slot oczekujący, brak jądra, jądro uszkodzone) | **PASS** (4/4) | §6.2 |
| Produkcyjny BRB bez zmian semantyki | **PASS** | obiekty produkcyjne bajtowo identyczne z HEAD (§4) |
| Testy hosta 8-R0, regresje BRB, mutanty, audyt stosu | **PASS** | §5 |
| Referencyjny przebieg TCG | **BLOCKED** | nie podjęto próby (§8) |
| Gotowość produkcyjna | **NIE** | §7 |

## 2. Linia bazowa (zweryfikowana, nie założona)

- HEAD `8e526b73501c4354c65f798cc17a5aba6ac2331e`. Zaakceptowany BRB `.brb-build/uefi/brb-x64.efi`
  `b91f40441b33…aeb62c` — bez zmian po wszystkich krokach.
- Dysk testowy `.brb-build/6r/instalacja/kvm1/target.img` (prawa `0444`) `d3dbbe8e5f81…d328f`;
  sentinel `sentinel.img` (prawa `0444`) `88d4b8a95099…bc7e`.
- Na dysku `kvm1`:
  - stan LBA 2046/2047: obie kopie identyczne, generacja 1, potwierdzony A, oczekujący `0xFF`, CRC poprawne;
  - grubenv: `potwierdzony=A`, `oczekujacy=BRAK`, `proby=0`;
  - `jadro_a.bin` = `jadro_b.bin` = `system_operacyjny.bin` = `75668e080b40…81afb9` (jądro 4C-S2, nie K15 — dysk
    zainstalowano przed K15; jego symbole: `.brb-build/4c-s2/jadro-v1/system_operacyjny.bin`).
- Zainstalowany GRUB podaje jądru tylko `bursztyn.installed=1`.

## 3. Projekt

### 3.1 Konfiguracja (`BRB.CFG`, tylko wariant `BRB_ZAINSTALOWANY_8R0`)

```
[wpis]
rodzaj = zainstalowany
dysk_guid = adcae0d5-5829-4bda-bd88-f255010002a3
esp_guid  = adcae0d4-5829-4bda-bd88-f255010002a3
bsp_guid  = adcae0d7-5829-4bda-bd88-f255010002a3
skrot_a   = 75668e08…81afb9        # (opcjonalnie skrot_b)
parametry = "bursztyn.installed=1 bursztyn.video=1280x720 bursztyn.refresh=60"
```

- Klucze `dysk_guid`/`esp_guid`/`bsp_guid`/`skrot_a`/`skrot_b` są dozwolone wyłącznie w tym wpisie; w innych
  rodzajach → `PoleZakazane`. GUID wyłącznie małymi literami, niezerowy, trzy różne. Skrót: 64 znaki hex, niezerowy.
- Wpis zainstalowany: zakaz `jadro` i jakichkolwiek modułów (brak modułów Live); `parametry` wymagane i muszą zawierać
  `bursztyn.installed=1`.
- `bursztyn.installed` (`1`) i `bursztyn.slot` (`A`/`B`) — tylko w tym wpisie, bez duplikatów (reguły `DOZWOLONE`).
  Pozostałe parametry: istniejąca biała lista (`refresh`, `video`). Limity parsera bez zmian.
- Semantyka Live i instalatora bez zmian (testy regresji §5.2).

### 3.2 Identyfikacja celu (`rozruch/brb/uefi/cel_zainstalowany.cpp`)

1. Ścieżka urządzenia nośnika BRB (`LoadedImage->DeviceHandle`). Dysk, którego ścieżka jest jej prefiksem, jest
   nośnikiem BRB i nie może być celem (`DyskJestNosnikiemBrb`).
2. Wszystkie uchwyty Block I/O całych nośników (`!LogicalPartition`, `MediaPresent`, blok 512 B). Nagłówek GPT LBA 1:
   CRC, `MyLBA=1`, `AlternateLBA=ostatni`, zakres użytkowy, tablica wpisów. GUID dysku = `dysk_guid` — dokładnie jeden
   (klon → `WieleDyskow`).
3. Tablica wpisów (CRC, granice, brak nakładania, brak duplikatów GUID, nie obejmuje LBA 2046/2047): ESP i BSP2
   o zadanych GUID i właściwym typie — dokładnie raz.
4. Stan LBA 2046/2047 (`ReadBlocks` z kontrolą `MediaId`).
5. SFS ESP: ostatni węzeł Media/HD z podpisem `esp_guid`, start/rozmiar = GPT, węzły przed nim identyczne ze ścieżką
   dysku celu — dokładnie jeden. HD z tym GUID na innym dysku albo z innym zakresem = niejednoznaczność → odmowa.
6. Partycja Block I/O BSP2 na tym samym dysku — dokładnie jedna.

Nigdy: „pierwszy wolumin FAT”, kolejność enumeracji, dopasowanie po nazwie pliku. Wyłącznie `ReadBlocks`
(w `uefi_typy.h` `WriteBlocks`/`FlushBlocks` nie mają nawet typu funkcji).

### 3.3 Stan rozruchu (tylko odczyt, istniejąca semantyka `aktualizacja_rozruch.h`)

| Stan | Decyzja 8-R0 |
|---|---|
| Obie kopie poprawne i równe, brak oczekującego | slot = potwierdzony |
| Jedna kopia poprawna, brak oczekującego | slot = potwierdzony z poprawnej kopii |
| Obie kopie niepoprawne (CRC, wersja, pola) | **odmowa** (`ObieKopieUszkodzone`) |
| Równa generacja, różna treść | **odmowa** (`Niejednoznaczny`) — bez domyślnego A |
| Slot oczekujący ≠ `0xFF` (aktywacja, licznik, rollback) | **odmowa** (`SlotOczekujacy`) — nieobsługiwane w 8-R0 |

BRB nie aktywuje slotu oczekującego, nie zwiększa licznika prób, nie wykonuje rollbacku ani naprawy. Slot pochodzi ze
stanu. `bursztyn.slot` w konfiguracji musi się z nim zgadzać, a gdy go brak, BRB dopisuje `bursztyn.slot=<slot>`
(z kontrolą długości). Brak skrótu dla wybranego slotu → odmowa.

### 3.4 Integralność jądra

- Ścieżka `\boot\jadro_a.bin` / `\boot\jadro_b.bin` na ESP celu (SFS, tylko odczyt).
- SHA-256 (FIPS 180-4, `rozruch/brb/wspolne/sha256.cpp`, porównanie w czasie stałym) **całego pliku** przed
  parsowaniem ELF. Niezgodność → zwolnienie bufora, status `EFI_BLAD(26)`, odmowa.
- Następnie bez zmian: walidacja ELF, plan ładowania, R2 (przydziały poza ACPI NVS), 4B, kontrakt natywny 4C.
- Autorytet skrótu: wartość przypięta dla fikstury w `BRB.CFG` na nośniku tylko do odczytu. To nie jest Secure Boot ani
  łańcuch zaufania: kto może zmienić nośnik, może zmienić skrót.

### 3.5 Jądro po przekazaniu (analiza kodu, nie zmiana)

`aktualizacja.cpp`: przy `bursztyn.slot=A` = potwierdzony A i grubenv `potwierdzony=A` jądro nie zapisuje stanu
LBA ani grubenv (brak rollbacku, brak samonaprawy). Rozruch przez GRUB bez `bursztyn.slot` daje domyślnie slot 0 (A),
więc dopisanie slotu nie zmienia zachowania. Potwierdzone pomiarem (§6.5): po rozruchu brak zapisów w ESP i LBA
2046/2047.

## 4. Zmiany w kodzie

| Plik | Zmiana |
|---|---|
| `rozruch/brb/wspolne/zainstalowany.{h,cpp}` (nowe) | GUID, skróty, walidacja GPT, partycje celu, stan, ścieżki urządzeń — czysta logika |
| `rozruch/brb/wspolne/sha256.{h,cpp}` (nowe) | SHA-256 |
| `rozruch/brb/uefi/cel_zainstalowany.{h,cpp}` (nowe) | identyfikacja celu przez protokoły UEFI |
| `rozruch/brb/wspolne/konfiguracja.{h,cpp}` | rodzaj `zainstalowany`, klucze celu — **wyłącznie pod `#if defined(BRB_ZAINSTALOWANY_8R0)`** |
| `rozruch/brb/uefi/program.cpp` | wybór celu, ścieżka jądra, skrót — **wyłącznie pod `#if`** |
| `Makefile` | warianty `brb-uefi-8r0` (`.brb-build/8r0/uefi/brb-x64-8r0.efi`), `test-brb-8r0-host` |
| `testy/test_brb_8r0_host.cpp` (nowy) | testy hosta (§5.1) |
| `narzedzia/brb/rozruch_8r0.py`, `mutanty_8r0.py`, `czytaj_psf_8r0.cpp` (nowe) | harness KVM, mutanty, hostowy czytnik PSF (tylko odczyt, produkcyjny `psf.cpp`) |

**Produkcja bez zmian:**
- wszystkie 31 obiektów produkcyjnego BRB zbudowanych z bieżącego drzewa jest bajtowo identycznych z obiektami
  z HEAD, zbudowanymi tym samym GCC 13.4 (`.brb-build/8r0/porownanie-obiektow-prod-head.txt`, `roznych=0`);
- obraz `.brb-build/8r0/uefi-prod/brb-x64.efi` `6aaf8dd2…` zbudowano z bieżących źródeł 07:13, po ostatniej zmianie
  `konfiguracja.cpp`;
- różnica względem `b91f4044` wynika tylko z toolchainu (GCC 13.3 na poprzednim hoście → 13.4);
- nie zmieniano: kontraktu MB2, linkera, HHDM, stronicowania, PMM/VMM (poza K15), S3, NVS, W^X, SMEP/SMAP/NX/WP,
  Ring 3, limitu VIRTIO-BLK 5000 ms, limitów modułów; nie integrowano `feature/tarcza`.

Wariant 8-R0: `brb-x64-8r0.efi` `958374399ddace6c75a4a72b0e2a176454679efebc63c3fb93a153b6b4e39ac1`
(`[BRB-OBJ] OK`, 51 relokacji `R_X86_64_64`, 0 nierozwiązanych).

## 5. Testy hosta

### 5.1 `make test-brb-8r0-host` (ASan/UBSan, `-Werror`)

Wynik: **101 660 PASS, 0 FAIL** (`.brb-build/8r0/test-host-8r0-koncowy.log`, fuzz 200 000).

Zakres:
- SHA-256: wektory NIST, 1 mln × `a`, porcje; cały plik `jadro_a.bin` z ESP `kvm1` → `75668e08…`;
- GUID i skróty: wielkie litery, zero, długość;
- GPT: około 30 mutacji nagłówka i wpisów (CRC, MyLBA, AlternateLBA, zakres, rozmiar/liczba wpisów, nakładanie,
  kolizja ze stanem, duplikaty, typy, brak ESP/BSP);
- stan: obie kopie, jedna kopia, CRC, wersja, równa generacja z różną treścią, slot oczekujący;
- konfiguracja: poprawne i niepoprawne wpisy, parametry (duplikaty, wartości, `installed` w innym wpisie), regresje Live,
  konfiguracja mieszana, plik nośnika `BRB.CFG`;
- ścieżki urządzeń: prefiks na granicy węzła, multi-instance, MBR, inny dysk, inny zakres (także sam start);
- atrapa firmware (`cel_zainstalowany`):
  - poprawny cel przy nośniku BRB, sentinelu losowym i dysku 4K;
  - odrzucenia: dysk BRB z GUID celu, klon, ESP lub BSP2 na innym dysku, brak SFS, wiele ESP;
  - zmiana nośnika, także gdy firmware nie sprawdza `MediaId`;
  - brak zapisów: atrapa nie ma ścieżki zapisu;
- bounded fuzzing: GPT, stan i konfiguracja.

### 5.2 Regresje BRB (`.brb-build/8r0/regresje-brb.log`, wszystkie rc=0)

| Cel | Sprawdzenia | Błędy |
|---|---|---|
| `test-brb-konfiguracja` (fuzz 1M ×2) | 79 495 | 0 |
| `test-brb-blok-iso` | 56 | 0 |
| `test-brb-r2` | 333 | 0 |
| `test-brb-4b` | 752 | 0 |
| `test-brb-host` (host + ELF + 4A + walidator PE i mutacje PE) | 11 081 + 48 665 + 248 | 0 |

Wcześniej niedokończona regresja hosta została tu dokończona. `test-brb-konfiguracja` trwał 1575 s, szczyt RSS 472 MB.

### 5.3 Mutanty (`narzedzia/brb/mutanty_8r0.py`, `.brb-build/8r0/mutanty-8r0-v2.txt`)

- Kontrola przeszła. **Wykryto 39/39 mutantów nierównoważnych.** Grupy: GPT ×10, stan ×4, ścieżki ×4, GUID/skrót ×3,
  SHA ×3, cel UEFI ×9, konfiguracja ×7. Źródła drzewa roboczego niezmienione (kontrola sum).
- Pierwszy przebieg: 37/40. Przeżyły:
  - **P2** (zakres HD: sam start): luka w teście — test zmieniał też rozmiar. Dodano przypadek „ten sam rozmiar, inny
    początek”.
  - **C8** (kontrola `MediaId` w BRB): atrapa firmware sama zwracała `EFI_MEDIA_CHANGED`. Dodano scenariusz firmware
    bez tej kontroli; wtedy jedyną ochroną jest kontrola BRB.
  - **S4**: mutant **równoważny**. Po usunięciu wczesnego powrotu `rozruch_wybierz_poprawna_kopie()` zwraca `false`,
    a kolejny warunek daje ten sam wynik `ObieKopieUszkodzone`.

### 5.4 Audyt stosu

- **Jądro** (`make audit-stos-jadra`, GCC 13, `.brb-build/8r0/audyt-stosu-jadra.txt`): **PASS**. Największa ramka
  5536 B przy limicie 6144 B, brak funkcji w pełni dynamicznych. Wynikowy ELF jest identyczny z produkcyjnym K15
  (`d693a91b…`).
- **BRB 8-R0** (`-fstack-usage`, scratchpad):
  - `sprawdz_jadro` 7328 B — identycznie w wariancie produkcyjnym i 8-R0;
  - `znajdz_cel_zainstalowany` 1328 B, `rozstrzygnij_stan` 1056 B;
  - bufory sektorów i ścieżek są statyczne;
  - najgłębsza ścieżka 8-R0 (≈ 9,7 KiB) jest płytsza niż istniejąca ścieżka R2/4B.

## 6. Akceptacja KVM

### 6.1 Konfiguracja

- `systemd-run --user --scope` (MemoryHigh 2816M, MemoryMax 3G, MemorySwapMax 256M, CPUQuota 300%) +
  `straznik_zasobow_6r.py` (bez zmian). Wyłączność QEMU (`blokada_qemu`), MemAvailable ≥ 4 GiB sprawdzane przed
  startem.
- Maszyna: `pc,hpet=on`, `-cpu max`, `-accel kvm` (jedyny akcelerator), `query-kvm` = `{enabled: true, present: true}`
  w każdej sesji, 2 GiB, 1 vCPU, `-vga std`. **S3 włączone** (brak `disable_s3`; OVMF publikuje ACPI NVS
  0x800000–0x900000).
- OVMF: `OVMF_CODE_4M.fd` tylko do odczytu, prywatna kopia `OVMF_VARS_4M` w katalogu sesji. Brak wpisów NVRAM
  w systemie; `BOOTX64.EFI` i ESP celu bez zmian.
- Nośnik: `.brb-build/8r0/nosnik/nosnik-8r0.img` (FAT16 bez tablicy partycji, `readonly=on`, prawa `0444`)
  `a3057ec0dfaaff88725c319dcf01ba2c72d2cc0baf8c4ac4abbb3c0829e01289` = `EFI/BOOT/BOOTX64.EFI` (`brb-x64-8r0.efi`)
  + `EFI/BURSZTYN/BRB.CFG` (`89df9630…`).
- Kolejność rozruchu: nośnik `bootindex=1`, dysk celu `bootindex=2`, sentinel `bootindex=3`, `-boot strict=on`.
  Uzasadnienie w §7.3.
- Dyski:
  - pozytywny: nakładki qcow2 (`-F raw -b` oryginał; QEMU otwiera backing tylko do odczytu);
  - negatywne: rzadkie kopie raw zmienione na hoście, `readonly=on`, `0444`;
  - sentinel zawsze jako nakładka qcow2.
- Zatrzymanie przy odmowie: harness zatrzymuje maszynę od razu po znaczniku odmowy BRB albo po linii `BdsDxe:` po
  wejściu BRB. BRB czeka 60 s na klawisz, więc przejście do GRUB-a celu jest wykluczone. Ścieżki GRUB z nakładaniem NVS
  nie uruchamiano.

### 6.2 Fikstury negatywne (sesje `neg-*`, `.brb-build/8r0/sesje/`)

| Fikstura | Wynik BRB | Zapisy | Jądro |
|---|---|---|---|
| `stan-uszkodzony` (obie kopie: zły CRC) | `ODMOWA celu - stan rozruchu (obie kopie stanu LBA 2046/2047 niepoprawne)` | 0 | nie uruchomione |
| `stan-oczekujacy` (poprawne CRC, slot B `OCZEKUJACY`, gen. 2) | `ODMOWA celu - stan rozruchu (slot oczekujacy (aktywacja/licznik/rollback) nieobslugiwany w 8-R0)` | 0 | nie uruchomione |
| `brak-jadra` (`jadro_a.bin` usunięty z ESP) | `blad pliku: BRB-E204 brak pliku jadra (EFI_NOT_FOUND)` | 0 | nie uruchomione |
| `jadro-uszkodzone` (1 bajt, ten sam rozmiar) | `SHA-256 … = 067243e3…` → `ODMOWA - skrot jadra niezgodny z przypietym (przed parsowaniem ELF)` | 0 | nie uruchomione |

W każdej sesji:
- `wr_operations=0` na dysku celu, sentinelu i nośniku;
- kopia fikstury, oryginały i nośnik niezmienione.

Liczniki `flush_operations` (nośnik 11, cel 3–5) pochodzą od firmware: sterownik FAT/DiskIo przy zamykaniu plików na
urządzeniu tylko do odczytu. BRB nie woła `FlushBlocks`.

### 6.3 Rozruch pozytywny (`poz-1`, `poz-2`, nakładka `.brb-build/8r0/dyski/ok/target.qcow2`)

Obie sesje dały identyczny przebieg BRB:

```
[BRB] 8R0: nosniki 512 B=3 z GPT=1 zgodne z dysk_guid=1
[BRB] 8R0: GPT poprawny ESP LBA 2048-1050623 BSP2 LBA 1050624-5244927
[BRB] 8R0: stan kopie_poprawne=3 generacja=1 slot_potwierdzony=A
[BRB] 8R0: cel zidentyfikowany jednoznacznie (dysk, ESP przez SFS, BSP2 na tym samym dysku)
[BRB] 8R0: slot=A jadro=\boot\jadro_a.bin … linia="bursztyn.installed=1 bursztyn.video=1280x720 bursztyn.refresh=60 bursztyn.slot=A"
[BRB] 8R0: SHA-256 jadra (caly plik) = 75668e080b40…81afb9
[BRB] 8R0: skrot jadra zgodny z przypietym - dalej walidacja ELF i kontrakt natywny
[BRB] R2: zaden wlasny przydzial nie nachodzi na ACPI NVS
[BRB] 4B wlasnosc: wszystkie wlasne zasoby na deskryptorach EfiLoader*, zaden na ACPI NVS
[ROZRUCH] Wejscie natywne 64-bit: kontrakt przyjety.
[BSP] Wybrano kompletny wolumin GPT … Trwaly BSP2 pomyslnie zaladowany z nosnika blokowego.
[SYSTEM] Pulpit gotowy
```

- Baza fizyczna obrazu jądra: `0x7C8C1000` (poza NVS). Brak `OBRAZ_NA_ACPI_NVS`, brak trybu instalatora, 0 timeoutów
  VIRTIO-BLK.
- CPU na pulpicie: CR0 `0x80010033` (WP), CR4 `0x300668` (SMEP, SMAP), EFER `0xd01` (NXE).
- Audyt globalny (3 przestrzenie): W+X nadzorcy i użytkownika = 0, aliasy kodu jądra, kodu użytkownika i RO jądra = 0,
  ramki konfliktu = 0.
- GUI (`poz-1`):
  - zamknięcie okna Diagnostyki myszą (Diagnostyka: 0 błędów, 0 ostrzeżeń);
  - Notatnik dwuklikiem; tekst z klawiatury; Ctrl+S i dialog zapisu → „Zapisano: brb8r0.txt”;
  - Kalkulator myszą: 7 × 6 = 42.
- COM1: `poz-1` `309f8eb2d78c24b0…`, `poz-2` `79ea9aeb1e972032…`.

### 6.4 Trwałość

1. `poz-1`: Notatnik zapisał `/uzytkownicy/domyslny/Dokumenty/brb8r0.txt` z treścią
   `BRB8R0 trwalosc 20261203 kvm1-a7f3` (34 B).
2. Host, QEMU zatrzymany: `qemu-img convert` nakładki → `czytaj-psf-8r0` (produkcyjny `psf.cpp`, urządzenie tylko do
   odczytu) → `ROZMIAR_ODCZYTANY 34`, treść zgodna, `ZAPISY_PROBOWANE 0`.
3. `poz-2` (drugi rozruch BRB tej samej nakładki): dialog „Otwórz” pokazuje `brb8r0.txt` 34 B; Notatnik otwiera go
   z identyczną treścią.
4. Host po `poz-2`: ponowny odczyt zgodny (`.brb-build/8r0/odczyt-hosta-po-2.txt`).

### 6.5 Zapisy — BRB i jądro osobno

| Moment | Dysk celu | Sentinel | Nośnik |
|---|---|---|---|
| Przekazanie (maszyna zatrzymana przy `[BRB] etap 4C:`) — **zapisy BRB** | **0** | **0** | **0** |
| Pulpit `poz-1` — zapisy jądra | 6612 operacji / 27,1 MB | 0 | 0 |
| Koniec `poz-1` (po zapisie pliku) | 6618 / 27,1 MB | 0 | 0 |
| Pulpit / koniec `poz-2` | 6611 / 27,1 MB | 0 | 0 |

- Po każdej sesji `qemu-img map` nakładki celu daje 30 zakresów zapisanych, wszystkie w BSP2 (LBA 1050624–1134847,
  granulacja klastra 64 KiB). Brak zapisów w GPT, LBA 2046/2047 i ESP: grubenv nie był zapisywany, stan nie był
  zmieniany. Nakładka sentinela pusta.
- Około 27 MB na każdy rozruch to zachowanie jądra, a nie BRB. Jądro przy starcie instaluje wbudowane programy na BSP2
  (`[BSP] Wbudowana Powloka zainstalowana`, `/cytaty.txt zainstalowany`). Wcześniejsze sesje 6-R nie mierzyły
  blockstats, więc porównanie z rozruchem przez GRUB to UNKNOWN. Kandydat do osobnego zadania (zużycie nośnika).

### 6.6 Integralność po wszystkich sesjach

- `kvm1/target.img` `d3dbbe8e…` i `kvm1/sentinel.img` `88d4b8a9…`: NIEZMIENIONE, prawa `0444`; sprawdzane pełnym
  SHA-256 przed i po każdej sesji oraz przy przygotowaniu każdej fikstury.
- Nośnik 8-R0: niezmieniony po każdej sesji. `brb-x64.efi` `b91f4044…`: niezmieniony.
- Zasoby (strażnik):
  - bez przerwania; min. MemAvailable 4925 MiB; QEMU HWM ≤ 301 MiB; szczyt scope testowej ≤ 1694 MiB;
  - PSI ≤ 0,18; 0 zdarzeń `high`/`max`/`oom` w scope testowej.
  - Licznik `high` scope agenta rósł, ale bez `max`/`oom`.

## 7. Rozróżnienia wymagane przez zlecenie

| Pojęcie | Ocena |
|---|---|
| Instalacja | Bez zmian i bez ponownego uruchamiania. Dysk `kvm1` pochodzi z 6-R (instalator GRUB `30d596b7…`). 8-R0 jej nie dotyczy. |
| Rozruch natywny | **PASS** eksperymentalnie: BRB 8-R0 z osobnego nośnika, KVM, S3 on, do pulpitu ×2. |
| Zachowanie BRB tylko do odczytu | **PASS**: 0 zapisów w 6 sesjach przy przekazaniu lub odmowie; w kodzie tylko `ReadBlocks`. |
| Zapisy jądra | Istnieją (≈ 27 MB/rozruch, tylko BSP2); bez zapisów stanu i grubenv w tym stanie. Poza zakresem BRB. |
| Zarządzanie A/B | **Nie zaimplementowane w BRB** (świadomie): tylko potwierdzony slot bez oczekującego. Aktywacja, liczniki, rollback i naprawa → odmowa. |
| Integracja z instalatorem | **Brak.** Instalator nadal instaluje GRUB; BRB nie trafia na ESP; brak wpisów NVRAM. Wpis `BRB.CFG` napisano ręcznie dla fikstury. |
| Gotowość produkcyjna | **NIE**. Powody w §7.1–7.3 i §8. |

### 7.1 Stany i przypadki nieobsługiwane (odmowa, udokumentowane)

- Slot oczekujący w dowolnym stanie, w tym `NIEUDANY`.
- Niejednoznaczne kopie stanu.
- Obie kopie uszkodzone. Jądro w tym przypadku czyta jeszcze kopie stanu z PSF; BRB tego nie robi, bo nie czyta BSP2.
- Bloki inne niż 512 B; dyski bez GPT; więcej niż jeden dysk o danym GUID (klony).
- Brak skrótu dla slotu ze stanu.
- Moduły dla wpisu zainstalowanego.

### 7.2 Autorytet skrótu

Skrót jest przypięty w konfiguracji nośnika dla fikstury. Produkcyjnie potrzebne jest źródło zaufane: podpis albo
skróty w stanie (`sha256_jadro_a/b` w rekordzie LBA są dziś zerowe dla potwierdzonego slotu). To decyzja projektowa
Fazy 8, nie 8-R0. Nie zgłaszamy żadnej własności Secure Boot.

### 7.3 Podłączanie kontrolerów przez firmware (nowe ustalenie)

Przy liście rozruchowej (`bootindex`) OVMF podłącza (`ConnectController`) tylko urządzenia z tej listy. W sesji
z samym nośnikiem w kolejności BRB widział jeden nośnik i odmówił fail-closed: `brak dysku z GPT o dysk_guid`,
0 odczytów celu. Sesja jest zarchiwizowana jako `sesje/x-dysk-niepodlaczony-przez-firmware`.

Akceptację przeprowadzono z dyskiem celu na liście rozruchowej, co odpowiada typowej zainstalowanej maszynie.
Produkcyjnie BRB musiałby jawnie podłączać kontrolery pamięci masowej albo udokumentować ten wymóg. Decyzja należy do
Fazy 8.

## 8. Ograniczenia, odchylenia i zdarzenia procesu

- **Referencyjny TCG: BLOCKED.** Nie podjęto próby. Na tym hoście referencyjna konfiguracja TCG z gościem 2 GiB była
  wcześniej źródłem presji pamięci (incydent oomd, raport 6-R §5), a zlecenie dopuszcza TCG tylko przy wystarczających
  zasobach. Bez cichego zastępowania KVM przez TCG ani odwrotnie.
- **Nieaktualny nośnik (błąd procesu, wykryty i naprawiony):**
  - pierwszy obraz nośnika zawierał EFI zbudowane przed zmianą nazw kluczy `sha256_a`→`skrot_a`;
  - BRB poprawnie odrzucił `BRB.CFG` (`BRB-E907 nieznany klucz`) i użył konfiguracji wbudowanej, a jądro na nośniku
    nie istniało;
  - przebudowano EFI i nośnik; harness sprawdza teraz `BOOTX64.EFI` nośnika względem bieżącego buildu;
  - sesja zarchiwizowana jako `sesje/x-nieaktualne-efi-neg-stan-uszkodzony`; nieaktualny obraz zachowano jako
    `nosnik-8r0-v1-nieaktualne-efi.img`.
- **Znacznik firmware w harnessie (błąd narzędzia, naprawiony):**
  - `BdsDxe: loading` pojawia się już przy ładowaniu samego BRB, więc trzy sesje negatywne zostały zatrzymane za
    wcześnie; odmowy zdążyły się pojawić, ale pomiar był niewiarygodny;
  - sesje zarchiwizowano jako `sesje/x-znacznik-bdsdxe-*` i powtórzono z regułą „`BdsDxe:` po wejściu BRB”.
- **Fikstura slotu oczekującego (błąd fikstury, naprawiony):**
  - pierwsza wersja (`stan=AKTYWNY`) nie przechodziła walidacji rekordu, więc testowała stan uszkodzony;
  - zarchiwizowano ją jako `dyski/x-neg-stan-oczekujacy-niepoprawny-rekord`;
  - nowa wersja przed użyciem została sprawdzona na hoście produkcyjną walidacją (`SlotOczekujacy`, obie kopie
    poprawne).
- **Obserwatory GUI:** `qemu_install.Qmp` czyta pamięć fizyczną pod adresem symbolu, co jest poprawne tylko przy
  GRUB (VA = PA). Przy natywnym BRB obraz leży fizycznie pod `0x7C8C1000`, więc klient GUI 8-R0 przelicza VA→PA.
  `qemu_install.py` bez zmian.
- **Rozdzielczość:** `bursztyn.video=1280x720` (natywny BRB), w 6-R przez GRUB 1920×1080. Parametr z istniejącej białej
  listy.
- **Jądro na dysku** to 4C-S2 (`75668e08`), a nie K15. 8-R0 uruchamia to, co zainstalowano, i weryfikuje skrót.
- **Limity modułów (niespójność, bez zmian):**
  - BRB: moduł ≤ 64 MiB, suma ≤ 128 MiB, ELF jądra ≤ 64 MiB;
  - `package_galeria.py`: suma ≤ 120 MiB; `package_muzyka.py`: suma ≤ 160 MiB;
  - jądro: kontener galerii ≤ 200 MiB, moduł instalatora ≤ 64 MiB;
  - pakiet dozwolony przez producenta może zostać odrzucony przez BRB;
  - 8-R0 nie ładuje modułów, więc problem tu nie występuje, ale pozostaje otwarty (analiza 6-R).
- **VIRTIO-BLK:** limit 5000 ms bez zmian; 0 timeoutów w 2 rozruchach.
- **Zarchiwizowane sesje `x-*`** zachowano jako dowód; nie liczą się do wyników.

## 9. Odtworzenie

```bash
make CC=x86_64-linux-gnu-gcc-13 CXX=x86_64-linux-gnu-g++-13 brb-uefi-8r0
make test-brb-8r0-host BRB_FUZZ_8R0=200000 \
  BRB_8R0_PLIK_SKROTU=.brb-build/8r0/esp-kvm1/boot_jadro_a.bin=75668e080b40f4a435529800273ad4aeeb4a2548f60ef552c792a5f06681afb9 \
  BRB_8R0_CFG=.brb-build/8r0/nosnik/cfg/BRB.CFG
python3 narzedzia/brb/mutanty_8r0.py <KATALOG_POZA_REPO> .brb-build/8r0/mutanty-8r0-v2.txt --fuzz 2000
# nośnik: mkfs.fat -F 16 + mcopy brb-x64-8r0.efi -> EFI/BOOT/BOOTX64.EFI, BRB.CFG -> EFI/BURSZTYN/BRB.CFG
python3 narzedzia/brb/rozruch_8r0.py przygotuj --dysk ok --fikstura ok      # oraz fikstury negatywne
.brb-build/8r0/sesja.sh poz-1 ok 2400        # systemd-run scope + straznik; potem GUI:
python3 narzedzia/brb/rozruch_8r0.py qmp --sesja poz-1 klik|dwuklik|tekst|klawisz|ekran|zakoncz ...
python3 narzedzia/brb/rozruch_8r0.py czytaj --dysk ok --sciezka /uzytkownicy/domyslny/Dokumenty/brb8r0.txt
```

## 10. Artefakty (`.brb-build/8r0/`)

- `uefi/brb-x64-8r0.efi`, `uefi-prod/brb-x64.efi`, `porownanie-obiektow-prod-head.txt`, `budowa-brb-v2.log`
- `nosnik/nosnik-8r0.img`, `nosnik/cfg/BRB.CFG`, `nosnik/sumy.txt`
- `dyski/<fikstura>/fikstura.json` (łańcuch backing `qemu-img info --backing-chain`, SHA kopii, bajty LBA 2046/2047)
- `sesje/<sesja>/` z plikami `sesja.json`, `com1.log`, `polecenie.json`, `audyt-global-pulpit.txt` i zrzutami;
  `sesje-log/*-straznik.log`
- `test-host-8r0-koncowy.log`, `regresje-brb.log`, `mutanty-8r0-v2.txt`, `audyt-stosu-jadra.txt`,
  `odczyt-hosta-po-{1,2}.txt`
