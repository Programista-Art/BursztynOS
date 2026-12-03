# Faza 8-R0-K15: natywna weryfikacja zainstalowanego systemu z najnowszym poprawionym jądrem (2026-12-03)

Etap izolowanej weryfikacji integracyjnej. Nie wprowadzono zmian w implementacji produkcyjnej, nie było kompilacji.
Zakres: świeża instalacja KVM z nowego ISO zawierającego jądro K15, a potem rozruch tego systemu przez
eksperymentalny BRB 8-R0 z osobnego nośnika, z włączonym S3.

**Status etapu: PASS** w zademonstrowanym zakresie (KVM, jeden rozruch pozytywny). Zastrzeżenia: §10 i §11.
**Bez zmian:** Faza 6-R — **PARTIAL**; referencyjny TCG — **BLOCKED**; ZT-12 — **otwarte (PARTIAL)**; pełna Faza 8 —
**niezaimplementowana**; gotowość produkcyjna — **niepotwierdzona**.

## 1. Linia bazowa (zweryfikowana)

| Element | Wartość |
|---|---|
| Gałąź / HEAD | `feature/bootloader` / `7210d89bb93ebda5a8a0eb8aaa42485606ca6ddf` (bez zmian względem pakietu) |
| Drzewo robocze na starcie | czyste |
| Drzewo robocze po etapie | `M narzedzia/brb/rozruch_8r0.py` (narzędzie testowe, §3.5) + `?? docs/brb/faza-8-r0-k15-weryfikacja-zintegrowana.md` (ten raport). Bez commitów. |
| Pakiet akceptacyjny | `pakiet-akceptacji-k15-8r0-2026-12-03.zip` `cda87b701270c1b362b93895d954060cd572cbe90a47d013910bd79b3a171d9e`, manifest plików OK; przeczytane `RAPORT-ZBIORCZY.md` i `zadania-otwarte.md` |
| Zasoby na starcie | `MemAvailable` **3172 MiB < 4096** → etap **BLOCKED** do czasu zwolnienia pamięci przez właściciela (zamknięcie przeglądarki). Po wznowieniu 5130 MiB; 403 GB wolnego miejsca; brak innego QEMU i budowy. |

## 2. Artefakty: pełne skróty i pochodzenie

### 2.1 Wejścia (pełne SHA-256 sprawdzone na starcie i po zakończeniu: `.brb-build/8r0-k15/integralnosc-koncowa.txt`)

| Artefakt | Ścieżka | SHA-256 |
|---|---|---|
| Jądro K15 ELF (symbole) | `.brb-build/4c-s2-k15/prod/system_operacyjny.bin` | `d693a91b8a1cb38c7cc451fc0fd126f4e0d5e67ce43e256c041ecf467120d1c1` |
| Jądro K15 okrojone | `.brb-build/4c-s2-k15/prod/system_operacyjny.stripped` | `2ff0889387b2d2be1207009970717f29de08354f6c5b6501dd9a87c12c0bbfe5` |
| `instalator.elf` | `instalator.elf` (= `.brb-build/6r-p/jadro/instalator.elf`) | `e4da9c6d2ee67be5ac78eeead107ec9064978d2052e6ace190404e41652e1d16` |
| BRB 8-R0 (zaakceptowany eksperymentalny) | `.brb-build/8r0/uefi/brb-x64-8r0.efi` | `958374399ddace6c75a4a72b0e2a176454679efebc63c3fb93a153b6b4e39ac1` |
| BRB produkcyjny | `.brb-build/uefi/brb-x64.efi` | `b91f40441b3316c164596b6356d676fc5263d3940e1b1e8178fccb5960aeb62c` |
| Dysk historyczny `kvm1` | `.brb-build/6r/instalacja/kvm1/target.img` | `d3dbbe8e5f815fad54317cb2b3f48904fca68de862fcc0b69c551cd6d8da328f` |
| Sentinel `kvm1` | `.brb-build/6r/instalacja/kvm1/sentinel.img` | `88d4b8a9509984d2347ce7a5bfb94dcebe0f256243e1bb876c23cca6754dbc7e` |
| ISO historyczne Fazy 6 | `.brb-build/6/BursztynOS-BRB-eksperymentalny.iso` | `0079343185b40c7eb6f963350df342f5916441f03faed20ac39eacc8f59c2270` |
| ISO 6-R-P | `.brb-build/6/6r-p/BursztynOS-BRB-6r-p.iso` | `984e6de0bf6fa72aa890d00c4ba67f0325d80f0f71e826428e246a26418a09af` |
| Ładunek instalatora (GRUB) | `.installer-build/BOOTX64.EFI` | `30d596b7fe3eebab917da381edff280744b14854d573b226ef421721b8b2a06e` |
| `tapety.pak` | `tapety.pak` | `ffa3092541786c066b4121354ad0f81d84f6e3da26268546b0e1b3bd64e432e1` |

### 2.2 Pochodzenie jądra K15 (łańcuch źródło → ELF → okrojone → ISO → dysk → RAM)

1. **Źródło:** HEAD `7210d89` (zmiany K15 i 6-R-P w `jadro/mm/ramki_kodu.h`, `jadro/mm/vmm.cpp` — tylko blok sond,
   `jadro/gui/instalator.cpp`). Pliki źródeł jądra nie zmieniły się po 05:41 (poza `Makefile`, którego cele 8-R0
   nie dotyczą jądra — pakiet §0).
2. **ELF:** `make -j1 CC=x86_64-linux-gnu-gcc-13 CXX=x86_64-linux-gnu-g++-13 system_operacyjny.bin`, exit 0,
   2026-12-03 05:41:58 (`.brb-build/4c-s2-k15/budowa-prod.log`: 123 wywołania `x86_64-linux-gnu-g++-13` 13.4.0, zero
   wywołań GCC 15). `nm`: `VmmZapieczetujRamkeKodu` 0x69d (K15; 6-R-P/4C-S2: 0x585).
3. **Okrojone:** `objcopy --strip-all d693a91b… → 2ff08893…` — **odtworzone w tym etapie bajt w bajt** (GNU objcopy 2.46,
   wynik w scratchpadzie, potem usunięty).
4. **Instalator w jądrze:** `instalator.elf` (05:39:03, ta sama budowa) → `instalator.bin.bz`
   `5c3402afc73434a68298720ba6b48e1fd0a53580d92f9b41aa248c58b412c8dc` występuje **dokładnie 1×** w `2ff08893…`.
5. **ISO** (§3.1) → `/BOOT/SYSTEM_OPERACYJNY.BIN` = `2ff08893…`.
6. **Dysk** (§4.2) → ESP `\boot\jadro_a.bin` = `jadro_b.bin` = `system_operacyjny.bin` = `2ff08893…`.
7. **Rozruch** (§5) → BRB: `SHA-256 jadra (caly plik) = 2ff0889387b2…bbfe5` przed parsowaniem ELF.
8. **RAM gościa** (§5.3) → segmenty R i R+X obrazu pod bazą fizyczną `0x7C8BF000` **bajtowo identyczne** z ELF
   `d693a91b…`. Segment R+X: `2215df2d9653df8ec048123b59c3009adad693f32fa4c7b82f727f8ede03c948`, wobec
   6-R-P `d9c38f89…` i 4C-S2 `3411e31d…`.

### 2.3 Wyjaśnienie niejasności „diagnostyka K15 na TCG: PASS” a „jądro K15 nigdy nie uruchomione natywnie”

Przebieg `.brb-build/qemu/k15-diag` (TCG) uruchomił **inny plik binarny**: jądro diagnostyczne, budowa
`BURSZTYN_TEST_WX=1 BURSZTYN_TEST_4CS2=1` (`.brb-build/4c-s2-k15/budowa-diag-2.log`, GCC 13).

*Korekta (Faza 8-R0-H, 2026-12-03): poprzednie sformułowanie „`3056ef78…` (okrojony ELF `fed89ef3…`)” było
niejednoznaczne. Tożsamości sprawdzone na plikach (bez ich modyfikacji):*

| Artefakt diagnostyczny | Ścieżka | SHA-256 |
|---|---|---|
| ELF z symbolami (14 673 848 B, „with debug_info”) — **nie** był uruchamiany | `.brb-build/4c-s2-k15/diag/system_operacyjny.bin` | `fed89ef336e23c9f6550616ca420057c2a0337bece5416a5db7de3a035b533e1` |
| Jądro okrojone (9 406 416 B, „stripped”) | `.brb-build/4c-s2-k15/diag/system_operacyjny.stripped` | `3056ef78103ddda4fbb696ec0d149a65c479e7f3ac2c34ebf661bf498171dcbf` |
| Plik **faktycznie ładowany** w przebiegu TCG | `.brb-build/4c-s2-k15/wolumin-diag/boot/system_operacyjny.bin` | `3056ef78…` (identyczny z jądrem okrojonym) |

`objcopy --strip-all fed89ef3…` odtwarza `3056ef78…` bajt w bajt (sprawdzone ponownie w Fazie 8-R0-H). Nazwa
`system_operacyjny.bin` oznacza więc w `diag/` ELF z symbolami, a w `wolumin-diag/boot/` jądro okrojone.

Jądro okrojone leżało w katalogu-woluminie `wolumin-diag/boot/` i było ładowane przez produkcyjny BRB `b91f4044…` jako
wpis typu Live, bez instalacji.

Wynik TCG to zatem **wykonanie kodu źródłowego K15 w budowie diagnostycznej**: wejście natywne 64-bit przez BRB, ale
procesor emulowany przez TCG, a nie wirtualizowany przez KVM. Nie dotyczy jądra
produkcyjnego `2ff08893…` ani zainstalowanego systemu. Ten etap jest **pierwszym** natywnym wykonaniem
`2ff08893…`. Sondy N1–N13 i `[SONDA-WX]` istnieją tylko w jądrze diagnostycznym (ciąg `[SONDA-WX]`: prod 0×,
diag 9×), więc ich wyników nie przenosi się na jądro produkcyjne (§6.3).

## 3. Przygotowanie (bez kompilacji)

### 3.1 Nowe ISO

```
python3 narzedzia/brb/zbuduj_iso_brb6.py --brb .brb-build/uefi/brb-x64.efi \
  --jadro .brb-build/4c-s2-k15/prod/system_operacyjny.stripped --tapety tapety.pak \
  --instalator-efi .installer-build/BOOTX64.EFI --katalog .brb-build/6/k15 \
  --iso .brb-build/6/k15/BursztynOS-BRB-k15.iso --epoka 1796269790 --wideo 1280x720 --odswiezanie 60
```

- **ISO:** `.brb-build/6/k15/BursztynOS-BRB-k15.iso` (41 676 800 B, prawa `0444`), SHA-256
  **`b7d837e1e9a2510cec8312244f516984cb98a3dc147e9ed9924624d914c4fc76`**.
- **Walidacja Fazy 6** (`waliduj_iso_brb.py --faza6`): **PASS**.
- **Brak kompilacji (dowód):** `strace -f -e execve`; udane wywołania wyłącznie `python3`, `mkfs.fat`, `mmd`, `mcopy`,
  `fsck.fat`, `xorriso`. Zero `gcc`/`g++`/`cc1`/`make`/`ld`/`objcopy`. Podskrypty `package_*` nie używają `subprocess`.
  Bloby aplikacji nie były generowane.
- **Niezależna weryfikacja zawartości:** wypakowanie `xorriso -osirrox` obu ISO.
  - 39 plików; jedyna różnica względem ISO 6-R-P: `/BOOT/SYSTEM_OPERACYJNY.BIN` `dc80aeda…` → `2ff08893…`;
  - `/BOOT/INSTALLER/BOOTX64.EFI` = `30d596b7…`;
  - `efi.img` → `BOOTX64.EFI` = `b91f4044…`.
- Historyczne ISO nie były nadpisywane.

### 3.2 Toolchain

- Diagnoza GCC13-COMPAT-01 była **błędna**: błąd pochodził z GCC 15.2, a nie z 13.4.
- Zmiana `work.h` została wycofana i **nie została przywrócona**; semantyki korutyn i flag nie zmieniano.
- W tym etapie nic nie kompilowano. Jedyne narzędzia binutils to `objcopy --strip-all` (odtworzenie pochodzenia i
  istniejąca kontrola w `instalacja_brb6r.py`) oraz `readelf`/`nm`.
- Istniejący binarny test hosta `.brb-build/host/test-brb-8r0` (zbudowany 07:21) posłużył tylko do sprawdzenia
  parsowania nowego `BRB.CFG`.

### 3.3 Nośnik BRB

| Element | Wartość |
|---|---|
| Obraz | `.brb-build/8r0-k15/nosnik/nosnik-8r0-k15.img` (FAT16 16 MiB, `0444`) `16051365251bc4e1fbae47f21bf3b1f7b09e025ab44f60a869303f6308116133` |
| `EFI/BOOT/BOOTX64.EFI` (odczytany z obrazu) | `958374399ddace6c75a4a72b0e2a176454679efebc63c3fb93a153b6b4e39ac1` = zaakceptowany BRB 8-R0, **bez przebudowy** |
| `EFI/BURSZTYN/BRB.CFG` (odczytany z obrazu) | `116ed4690a125060d89445690962cbe34d4bafc0e4f596b1362cf735cd24df48` |
| Parser hosta (`test-brb-8r0`, istniejący plik binarny) | `blad=0 wiersz=0 wpisy=1`; 1254 PASS / 0 FAIL (fuzz 2000) |

```
rodzaj = zainstalowany
dysk_guid = fe7d197d-5829-4bda-9571-4506010002a3   # odczytane z GPT dysku k15-kvm2 (§4.2)
esp_guid = fe7d197c-5829-4bda-9571-4506010002a3
bsp_guid = fe7d197f-5829-4bda-9571-4506010002a3
skrot_a = 2ff0889387b2d2be1207009970717f29de08354f6c5b6501dd9a87c12c0bbfe5
parametry = "bursztyn.installed=1 bursztyn.video=1280x720 bursztyn.refresh=60"
```

ESP zainstalowanego dysku nie był modyfikowany, GRUB na dysku nie był zastępowany, nie tworzono wpisów NVRAM (prywatna
kopia `OVMF_VARS` w katalogu sesji).

### 3.4 Fikstura

`dyski/ok/target.qcow2` to nakładka z bazą `.brb-build/6r/instalacja/k15-kvm2/target.img` (`0444`); sentinel również
jako nakładka. Oryginał `k15-kvm2` sprawdzany pełnym SHA-256 przed i po każdym kroku: **NIEZMIENIONY**.

### 3.5 Zmiana narzędzia testowego (jedyna zmiana w śledzonym pliku)

`narzedzia/brb/rozruch_8r0.py` (+13 wierszy): opcjonalna zmienna `BRB_8R0_PROFIL` (plik JSON) przełącza dysk bazowy,
sentinel, nośnik, **ELF symboli jądra** (z kontrolą pełnego SHA-256) i katalog sesji. Bez zmiennej zachowanie 8-R0 jest
identyczne. Bez tej zmiany audyt i obserwatory GUI używałyby symboli historycznego jądra `75668e08…` z innym plikiem
binarnym, czego zakazuje zlecenie. Profil: `.brb-build/8r0-k15/profil.json`.

Pomocnicze skrypty (nieśledzone, `.brb-build/8r0-k15/`):
- `inspekcja_dysku.py` — GPT, ESP i stan, tylko odczyt; sprawdzony najpierw na `kvm1` ze znanymi wartościami;
- `audyt_punkt.py` — audyt w wybranym punkcie, ta sama funkcja `audyt_globalny`;
- `porownaj_pamiec.py` — `pmemsave` vs ELF;
- `zwolnij_cache.py` — `posix_fadvise DONTNEED`;
- `sesja.sh` — scope + strażnik, limity jak 8-R0.

## 4. Świeża instalacja KVM

### 4.1 Przebiegi

| Przebieg | Wynik | Uwagi |
|---|---|---|
| `k15-kvm1` | **PRZERWANY przez strażnika** po 55,6 s | Powód: „scope agenta: dławienie memory.high przez 10 s”. Scope agenta (`brb-claude.scope`, MemoryHigh 2560 MiB) zawierał **2306 MiB pamięci podręcznej plików** z wcześniejszych odczytów SHA-256 obrazów 4 GiB (błąd procesu agenta). Scope testowy: 513 MiB, 0 zdarzeń high/max/oom. Dysk docelowy: **0 zaalokowanych bloków** (brak zapisów); sentinel `88d4b8a9…` niezmieniony; `complete=false`. Obrazy zachowane jako dowód (`0444`). |
| `k15-kvm2` | **PASS** | Po zwolnieniu pamięci podręcznej **wyłącznie plików czytanych przez agenta** (`posix_fadvise DONTNEED`; scope agenta 2558 → 849 MiB) — limity, scope i strażnik bez zmian, żaden proces nie był kończony. |

**Polecenie** (`k15-kvm2`):
```
python3 -I narzedzia/brb/straznik_zasobow_6r.py --scope-testowa brb-qemu-6r-kvm.scope --wyjscie $G/straznik.log \
  --znacznik $G/PRZERWANO.json --limit 9000 &
systemd-run --user --scope --unit=brb-qemu-6r-kvm -p MemoryAccounting=yes -p MemoryHigh=2816M -p MemoryMax=3G \
  -p MemorySwapMax=256M -p CPUQuota=300% -- python3 narzedzia/brb/instalacja_brb6r.py \
  .brb-build/6/k15/BursztynOS-BRB-k15.iso --przebieg k15-kvm2 --akcel kvm --bez-rozruchu-dysku \
  --jadro-elf .brb-build/4c-s2-k15/prod/system_operacyjny.bin --instalator-elf instalator.elf
```

### 4.2 Wynik `k15-kvm2` (`.brb-build/6r/instalacja/k15-kvm2/wynik.json`)

| Kryterium | Wynik |
|---|---|
| `query-kvm` | `enabled: true, present: true` |
| Harness (`assert all(a<=b<=100)`, bez zmian) | **PASS** |
| Ciąg postępu | 0,0,10,12,12,20,30,30,30,40,45,45,50,60,70,75,75,80,90,92,92,100,100 — niemalejący; `galeria: start / zainstalowane=16 / pominiete=0` |
| Zapisy przed potwierdzeniem | target 0, sentinel 0, media 0 (2 migawki) |
| Ukończenie | `complete=true`, `COMPLETE verified` po obu wierszach 100 (po stanie k0/k1, `grubenv`, znaczniku i `Storage::complete`) |
| Zapisy instalacji | target 36 040 op. / 147 343 872 B; sentinel 0 |
| Timeouty VIRTIO-BLK (5000 ms bez zmian) | 0 |
| CPU instalatora | CR0 `0x80010033`, CR4 `0x300668`, EFER `0xd01`: WP, SMEP, SMAP, NXE; PCIDE=0 |
| Symbole | ELF `d693a91b…` (po strip = jądro ISO `2ff08893…`, sprawdzone przez harness), `instalator.elf` `e4da9c6d…` |
| Sentinel | NIEZMIENIONY `88d4b8a9…` |
| Dysk po instalacji (`0444`) | target `14be433ece5ca7e85c17b4749d93da97c5b51127b68e67b23551a16a4f69a271` |

**Inspekcja dysku na hoście** (`inspekcja-k15-kvm2.json`, tylko odczyt):
- **GPT:** CRC nagłówka i wpisów poprawne; `MyLBA=1`, `AlternateLBA=8388607`, zakres użytkowy 34–8388574; dysk
  `fe7d197d-5829-4bda-9571-4506010002a3`.
- **ESP** `fe7d197c-…`: LBA 2048–1050623. **BSP2** `fe7d197f-…` (typ `b21fe73c-…`): LBA 1050624–5244927.
- **Pliki na ESP:**
  - `\BOOT\JADRO_A.BIN` = `\BOOT\JADRO_B.BIN` = `\BOOT\system_operacyjny.bin` = **`2ff0889387b2…bbfe5`** (9 381 808 B);
  - `\EFI\BOOT\BOOTX64.EFI` = GRUB `30d596b7…`;
  - `GRUB.CFG` `317c86cf…` (jak w `kvm1`);
  - `GRUBENV`: `bursztyn_potwierdzony=A`, `bursztyn_oczekujacy=BRAK`, `bursztyn_proby=0`.
- **Stan LBA 2046/2047:** obie kopie identyczne; magic `STAN`, wersja 1, generacja 1, potwierdzony A, oczekujący `0xFF`,
  `maks_prob=1`, CRC poprawne; skróty slotów w rekordzie zerowe (ZT-08).
- **Rozruch zainstalowanego GRUB-a** (ścieżka S3/NVS): **NOT RUN** świadomie.

## 5. Natywny rozruch zainstalowanego systemu przez BRB 8-R0 (sesja `k15-poz-1`)

**Konfiguracja:**
- KVM (jedyny akcelerator), `pc,hpet=on`, `-cpu max`, 2 GiB, 1 vCPU, **S3 włączone**;
- nośnik `bootindex=1` (`readonly=on`), dysk `bootindex=2`, sentinel `bootindex=3`, `-boot strict=on`;
- scope `brb-qemu-8r0k15-k15-poz-1` (MemoryHigh 2816M, MemoryMax 3G, MemorySwapMax 256M, CPUQuota 300%) +
  `straznik_zasobow_6r.py`;
- `MemAvailable` przed startem 5155 MiB.

Polecenie: `.brb-build/8r0-k15/sesja.sh k15-poz-1 ok 2400`.

### 5.1 BRB (COM1, `sesja.json`)

```
[BRB] 8R0: cel dysk=fe7d197d-… esp=fe7d197c-… bsp=fe7d197f-… (tylko odczyt)
[BRB] 8R0: nosniki 512 B=3 z GPT=1 zgodne z dysk_guid=1
[BRB] 8R0: GPT poprawny ESP LBA 2048-1050623 BSP2 LBA 1050624-5244927
[BRB] 8R0: stan kopie_poprawne=3 generacja=1 slot_potwierdzony=A
[BRB] 8R0: cel zidentyfikowany jednoznacznie (dysk, ESP przez SFS, BSP2 na tym samym dysku)
[BRB] 8R0: slot=A jadro=\boot\jadro_a.bin … linia="… bursztyn.slot=A"
[BRB] 8R0: SHA-256 jadra (caly plik) = 2ff0889387b2d2be1207009970717f29de08354f6c5b6501dd9a87c12c0bbfe5
[BRB] 8R0: skrot jadra zgodny z przypietym - dalej walidacja ELF i kontrakt natywny
[BRB] R2: baza fizyczna obrazu=0x000000007C8BF000 (VA 0x0000000000100000)
[WEJSCIE64] stan CPU i kontrakt poprawne; baza fizyczna obrazu=0x000000007C8BF000
[ROZRUCH] Wejscie natywne 64-bit: kontrakt przyjety.
[ROZRUCH] Stan rozruchu odczytany pomyslnie.
[BSP] Wybrano kompletny wolumin GPT (kolejnosc HBA/port/wpis).
[BSP] Trwaly BSP2 pomyslnie zaladowany z nosnika blokowego.
[SYSTEM] Pulpit gotowy.
```

**Rozmieszczenie fizyczne:** obraz 0x7C8BF000–≈0x7D556000 (memsz do VA 0xD96D10). Najbliższy region ACPI NVS
zaczyna się pod 0x7FB7F000; pozostałe NVS: 0x800000–0x900000 i 0x7FF78000–0x80000000. Brak `OBRAZ_NA_ACPI_NVS`. Brak
trybu instalatora, 0 timeoutów VIRTIO-BLK.

### 5.2 Zapisy: BRB i jądro osobno (`query-blockstats`)

| Moment | Dysk celu | Sentinel | Nośnik |
|---|---|---|---|
| Start | 0 | 0 | 0 |
| **Przekazanie** (maszyna zatrzymana przy `[BRB] etap 4C:`) — zapisy BRB | **0** | **0** | **0** |
| Pulpit — zapisy jądra | 6710 op. / 27 484 160 B | 0 | 0 |
| Koniec (po zapisie pliku) | 6717 op. / 27 512 832 B | 0 | 0 |

Nakładka celu: 30 zakresów zapisanych, **wszystkie w BSP2** (LBA 1050624–1134847). Zero zapisów w GPT, LBA 2046/2047
i ESP. Nakładka sentinela pusta. `flush_operations` (cel 5, nośnik 11 przy przekazaniu) pochodzą od firmware
(sterownik FAT przy zamykaniu plików), jak w 8-R0.

**ZT-01 odtwarza się z jądrem K15:** ~27,5 MB zapisów jądra na rozruch.

### 5.3 Wykonanie dokładnie jądra K15

- BRB zweryfikował pełny plik (`2ff08893…`) przed walidacją ELF.
- Niezależnie: `pmemsave` (tylko odczyt gościa) segmentów nie-zapisywalnych pod bazą `0x7C8BF000` i porównanie z ELF
  `d693a91b…` (`porownanie-pamieci-elf.json`):

| Segment | VA | PA | Rozmiar | Wynik |
|---|---|---|---|---|
| R | 0x100000 | 0x7C8BF000 | 144 B | identyczny (0 różnych bajtów) |
| **R+X** | 0x101000 | 0x7C8C0000 | 1 248 576 B | **identyczny**, `2215df2d…` (6-R-P: `d9c38f89…`, 4C-S2: `3411e31d…`) |
| R | 0x232000 | 0x7C9F1000 | 520 400 B | identyczny |
| RW | 0x2B2000 | — | — | pominięty (dane zmienne) |

### 5.4 CPU

Na pulpicie, przy aplikacjach i po ich zamknięciu niezmiennie: CR0 `0x80010033` (WP), CR4 `0x300668` (SMEP, SMAP;
PCIDE=0, UMIP=0), EFER `0xd01` (NXE). Wartości identyczne z instalatorem i z historycznym 8-R0, więc bez nieoczekiwanej
zmiany konfiguracji.

## 6. K15: natywna weryfikacja bezpieczeństwa (jądro produkcyjne `2ff08893…`)

### 6.1 Audyt tablic stron

Narzędzie `audyt_tablic.audytuj_globalnie`, symbole ELF `d693a91b…`, baza fizyczna z COM1 (`0x7C8BF000`), maszyna
zatrzymana na czas audytu.

| Punkt | Przestrzenie | W+X nadzorca / użytk. | Zapisywalne aliasy kodu jądra / kodu użytk. / RO jądra | Ramki w konfliktach | Konflikty między przestrzeniami | Kod użytk. |
|---|---|---|---|---|---|---|
| Pulpit | 3 | 0 / 0 | 0 / 0 / 0 | 0 | 0 | 647 168 B |
| Notatnik + Kalkulator działają | 4 | 0 / 0 | 0 / 0 / 0 | 0 | 0 | 880 640 B |
| Po zamknięciu obu | 2 | 0 / 0 | 0 / 0 / 0 | 0 | 0 | 385 024 B |

Pliki: `audyt-global-{pulpit,aplikacje,po-zamknieciu}.txt`, `audyt-{aplikacje,po-zamknieciu}.json`.

### 6.2 Cykl życia pieczętowania i rozliczanie ramek (log jądra produkcyjnego)

Wartości z wierszy `[VMM]` (licznik w wierszu tworzenia przestrzeni to stan **przed** pieczętowaniem kodu nowego
procesu). Przypisanie CR3 do aplikacji wynika z kolejności zdarzeń GUI (WNIOSEK z korelacji czasowej).

| Wiersz COM1 | Zdarzenie | `zapieczetowane` | `kwarantanna` | `wolne_ramki` | `regiony_kodu` |
|---|---|---|---|---|---|
| 240–247 | proces startowy `0xCB24000` utworzony i zniszczony przed pulpitem | 94 | 0 | 467 559 → 467 619 | 1 |
| 254–262 | okno Diagnostyki `0x219F000` (zamknięte myszą) | 94 | 0 | 465 184 → 465 356 | 2 |
| 263 | Notatnik `0x219F000` utworzony | 94 | 0 | 465 178 | 3 |
| 266 | Kalkulator `0xE091000` utworzony (94 + kod Notatnika = 169) | 169 | 0 | 461 812 | 3 → 4 |
| 268–269 | Kalkulator zamknięty: przestrzeń zniszczona | 169 (kod Kalkulatora odpieczętowany) | 0 | 461 985 | — |
| 270–271 | Notatnik zamknięty: przestrzeń zniszczona | **94** (powrót do stanu sprzed aplikacji) | **0** | 465 351 | — |

Przez całą sesję: `kwarantanna=0`, brak `[PF]`, `USER FAULT` i `KERNEL-PANIC`. Zwykłe uruchamianie i kończenie
aplikacji przeszło przez pieczętowanie i odpieczętowanie bez kwarantanny. Liczniki odwołań per ramka nie są logowane
przez jądro produkcyjne (UNKNOWN poza powyższymi sumami).

### 6.3 Diagnostyka negatywna (zapis do pamięci wykonywalnej)

**NOT RUN dla jądra produkcyjnego.** Sondy `[SONDA-WX]`, `[SONDA-4CS2]` (N1–N13) i sondy Ring 3 istnieją tylko w budowach
z `BURSZTYN_TEST_WX` / `BURSZTYN_TEST_4CS2` / `BURSZTYN_TEST_RING3_SONDY`, a w `2ff08893…` ich ciągi występują 0×.
Uruchomienie ich wymagałoby innego pliku binarnego, a przebudowa nie była autoryzowana. Wynik diagnostyczny TCG
(`3056ef78…`) pozostaje wynikiem **jądra diagnostycznego** (§2.3).

### 6.4 Granice wniosków

- Czyste migawki tablic w trzech punktach **nie dowodzą**, że każde możliwe przejście mapowań jest bezpieczne.
- Aliasy pod VA ≠ PA istniejące przed pieczętowaniem: **nie wykrywane** przez K15. **ZT-12 pozostaje PARTIAL.**
- Brak gwarancji SMP (1 vCPU), PCID (PCIDE=0) i IOMMU.

## 7. Akceptacja funkcjonalna (`k15-poz-1`)

| Krok | Wynik | Dowód |
|---|---|---|
| Okno Diagnostyki: Stan Sprawny, 0 błędów, 0 ostrzeżeń; zamknięcie myszą | PASS | `01-pulpit.png` |
| Notatnik dwuklikiem; tekst z klawiatury `BRB8R0K15 trwalosc 20261203 k15kvm2-c4e1` | PASS | `02-notatnik.png`, `04-zapisano.png` |
| Ctrl+S, dialog, nazwa `brb8r0k15-c4e1.txt`, „Zapisz” → „Zapisano: brb8r0k15-c4e1.txt” | PASS | `03-zapisz.png`, `04-zapisano.png` |
| Kalkulator dwuklikiem; 7 × 6 = **42** myszą | PASS | `05-kalkulator.png`, `06-kalkulator-wynik.png` |
| Zamknięcie obu aplikacji przyciskiem X | PASS | `07-zamkniete.png`, log `[VMM] przestrzen procesu zniszczona` |
| Odczyt pliku na hoście po czystym zatrzymaniu QEMU (`qemu-img convert` → `czytaj-psf-8r0`, produkcyjny `psf.cpp`, tylko odczyt) | **PASS**: `ROZMIAR_ODCZYTANY 40`, treść zgodna, `ZAPISY_PROBOWANE 0` | `odczyt-hosta-po-1.txt` |
| Drugi rozruch | **NOT RUN** — trwałość wykazana odczytem z hosta | — |
| Przypadek negatywny (uszkodzone jądro / stan) | **NOT RUN** (opcjonalny). Powód: harness hashuje obrazy 4 GiB w scope testowym, co doprowadza go do `memory.high` (§9). Historyczne fikstury 8-R0 4/4 pozostają dowodem logiki odmowy. | — |

**Wybór woluminu BSP2:** jądro wybrało jedyny kompletny wolumin BSP (sentinel nie ma GPT). Plik zapisany w sesji
pojawił się w BSP2 nakładki dysku celu (zakresy zapisów §5.2), a sentinel miał 0 zapisów. Przy wielu poprawnych
woluminach zgodność nie jest zagwarantowana (ZT-10, niezbadane).

## 8. Integralność artefaktów po etapie (pełne SHA-256)

Niezmienione:
- `kvm1/target.img` `d3dbbe8e…`, `kvm1/sentinel.img` `88d4b8a9…`;
- BRB `b91f4044…`, BRB 8-R0 `95837439…`, nośnik 8-R0 `a3057ec0…`;
- ISO `00793431…`, ISO 6-R-P `984e6de0…`, `6rp-kvm1/target.img` `b65a1b06…`;
- jądro K15 `d693a91b…`/`2ff08893…`;
- nowe: ISO `b7d837e1…`, `k15-kvm2` `14be433e…`/`88d4b8a9…`, nośnik `16051365…`.

Harness potwierdził przed i po sesji: oryginał `k15-kvm2` i nośnik NIEZMIENIONE.

## 9. Zasoby

| Przebieg | Wynik strażnika | QEMU HWM | Szczyt scope testowego | Min. MemAvailable | PSI maks. | Zdarzenia scope testowego |
|---|---|---|---|---|---|---|
| Instalacja `k15-kvm1` | przerwanie: dławienie scope **agenta** 10 s | 362 MiB | 513 MiB | 4736 MiB | 0,00 | high 0, max 0, oom 0 |
| Instalacja `k15-kvm2` (1:54,6) | bez przerwania | 363 MiB | 574 MiB | 4787 MiB | 0,00 | brak (scope zakończona) |
| Sesja `k15-poz-1` | **znacznik przerwania o 16:35:34, 7 s po zakończeniu QEMU** (`qemu=[]`, `rss=0`): „dławienie memory.high scope QEMU przez 5 s” | 334 MiB | 2818 MiB | 4667 MiB | 0,18 | high 4221, max 0, oom 0 |

**Analiza sesji `k15-poz-1`:**
- scope testowy osiągał `memory.high` (2815 MiB) od 16:31:50;
- zdarzenia `high` rosły tylko w dwóch oknach:
  - 16:31:35–16:32:05 (0 → 1006): start harnessu, który przed uruchomieniem QEMU liczy pełne SHA-256 oryginałów
    (obraz 4 GiB), oraz rozruch;
  - po 16:35:27, po wyjściu QEMU (1006 → 4221): końcowe SHA-256 i `qemu-img map`;
- przez całą fazę pulpitu, GUI i audytów (16:32:05–16:35:20) licznik stał;
- QEMU zakończył się poleceniem `quit` (nie przez strażnika), a wszystkie dowody sesji zebrano przed znacznikiem;
- przyczyną jest pamięć podręczna plików odczytywanych przez narzędzie hosta w scope testowym, a nie pamięć gościa;
- limity nie zostały przekroczone (0 `max`, 0 `oom`).

**Ocena zasobów: PARTIAL** (limity dotrzymane, ale reguła strażnika zadziałała). Scope agenta w czasie sesji:
`high` 30 287 bez przyrostu.

Ograniczenie narzędzia, zarejestrowane bez poprawki: hashowanie obrazów 4 GiB w scope testowym zapełnia jego
`memory.high` pamięcią podręczną. To samo w scope agenta spowodowało przerwanie `k15-kvm1`.

## 10. Statusy

| Obszar | Status |
|---|---|
| Linia bazowa i pochodzenie artefaktów | **PASS** |
| Niejasność diagnostyki TCG K15 | **ROZSTRZYGNIĘTA** (§2.3): inne jądro (diagnostyczne) |
| Nowe ISO bez kompilacji + niezależna weryfikacja zawartości | **PASS** |
| Instalacja KVM (`k15-kvm2`) | **PASS**; pierwsza próba `k15-kvm1` przerwana przez strażnika (błąd procesu agenta), bez zapisów |
| Inspekcja zainstalowanego dysku (GPT, ESP, pliki, stan, sentinel) | **PASS** |
| Nośnik BRB 8-R0-K15 (EFI bez przebudowy, nowe GUID-y, przypięty pełny skrót) | **PASS** |
| Natywny rozruch zainstalowanego jądra K15 przez BRB 8-R0, KVM, S3 on | **PASS** (1 rozruch) |
| Wykonanie dokładnie jądra K15 | **PASS** (skrót przed ELF + identyczność segmentów RAM) |
| Zapisy BRB | **PASS** (0) |
| Audyt K15/W^X jądra produkcyjnego w 3 punktach | **PASS** (migawki; nie dowód wszystkich przejść) |
| Cykl pieczętowania i rozliczanie (sumy z logu) | **PASS**; liczniki odwołań per ramka **UNKNOWN** |
| Diagnostyka negatywna na jądrze produkcyjnym | **NOT RUN** (sondy nieobecne) |
| Funkcje (klawiatura, mysz, Notatnik, Kalkulator, plik) | **PASS** |
| Trwałość (odczyt z hosta) | **PASS**; drugi rozruch **NOT RUN** |
| Przypadek negatywny | **NOT RUN** (opcjonalny) |
| Zasoby | **PARTIAL** (§9) |
| Referencyjny TCG | **BLOCKED** (nie podejmowano) |
| ZT-12 | **PARTIAL / otwarte** |
| Faza 6-R | **PARTIAL** |
| Pełna Faza 8 | **niezaimplementowana** |
| Gotowość produkcyjna | **niepotwierdzona** |

## 11. Ograniczenia i nieudane próby (pełna lista)

1. **Start etapu: BLOCKED** (MemAvailable 3172/3062/3091 MiB < 4096). Wznowiono po zwolnieniu pamięci przez właściciela.
2. **`k15-kvm1`:** przerwany przez strażnika z powodu pamięci podręcznej w scope agenta (§4.1). Naprawa procesu: zwolnienie
   pamięci podręcznej własnych odczytów, bez zmian limitów.
3. **Pierwsza wersja `porownaj_pamiec.py`:** wyjątek przy wyszukiwaniu symbolu w kliencie QMP (`Missing kernel observer`)
   po wykonaniu zrzutów. Usunięto tę część i powtórzono; adres sprawdzono `nm`.
4. **Znacznik strażnika po sesji** (§9).
5. Jeden rozruch pozytywny; brak drugiego rozruchu, brak nowego przypadku negatywnego.
6. Diagnostyka negatywna i sondy N13 niedostępne w jądrze produkcyjnym.
7. Stan pamięci systemu gościa sprawdzano migawkami, a nie ciągłym śledzeniem przejść.
8. Środowisko: QEMU/OVMF, KVM, 1 vCPU, jeden dysk zainstalowany. Brak sprzętu fizycznego.

## 12. Pozostałe ustalenia ZT-01…ZT-15 (bez zmian, żadna poprawka nie wdrożona)

- **ZT-01:** ~27,5 MB zapisów jądra na rozruch — **potwierdzone ponownie z K15**.
- **ZT-02:** ponowna instalacja wbudowanych aplikacji przy starcie (`Wbudowana Powloka zainstalowana`,
  `/cytaty.txt zainstalowany`) — **potwierdzone ponownie**.
- **ZT-03:** `ConnectController` — akceptacja nadal wymaga `bootindex` dysku celu.
- **ZT-04:** zachowanie firmware po odmowie BRB — niezbadane.
- **ZT-05:** sektory ≠ 512 B.
- **ZT-06:** budżet stosu UEFI BRB.
- **ZT-07:** ramka 7328 B `sprawdz_jadro` i bufory statyczne.
- **ZT-08:** autorytet skrótów — tu skrót przypięty ręcznie w `BRB.CFG`; rekord stanu ma zerowe skróty slotów
  (potwierdzone na `k15-kvm2`).
- **ZT-09:** wybór przy niespójnych kopiach stanu.
- **ZT-10:** zgodność BSP2 jądra i BRB przy wielu woluminach — niezbadane.
- **ZT-11:** limity modułów.
- **ZT-12:** K15 poza VA == PA — **PARTIAL**.
- **ZT-13:** GCC 15.2.
- **ZT-14:** brak pliku logu testu hosta 6-R-P.
- **ZT-15:** margines pamięci hosta — **potwierdzony** (blokada na starcie etapu). Dodatkowo: pamięć podręczna
  hashowania obrazów w scope (§9).

## 13. Odtworzenie

```bash
# 0. zasoby: MemAvailable >= 4096 MiB, brak QEMU/budowy
# 1. ISO (bez kompilacji) + walidacja
python3 narzedzia/brb/zbuduj_iso_brb6.py --brb .brb-build/uefi/brb-x64.efi \
  --jadro .brb-build/4c-s2-k15/prod/system_operacyjny.stripped --tapety tapety.pak \
  --instalator-efi .installer-build/BOOTX64.EFI --katalog .brb-build/6/k15 \
  --iso .brb-build/6/k15/BursztynOS-BRB-k15.iso --epoka 1796269790 --wideo 1280x720 --odswiezanie 60
python3 narzedzia/brb/waliduj_iso_brb.py .brb-build/6/k15/BursztynOS-BRB-k15.iso \
  --faza6 .brb-build/6/k15/iso-brb6-manifest.json --raport .brb-build/8r0-k15/walidacja-iso.json
# 2. instalacja KVM (polecenie §4.1), potem chmod a-w target/sentinel
# 3. inspekcja (tylko odczyt)
python3 -I .brb-build/8r0-k15/inspekcja_dysku.py .brb-build/6r/instalacja/k15-kvm2/target.img
# 4. nosnik: mkfs.fat -C -F 16 -n BRBK15 -i 4B313530 --invariant IMG 16384; mmd ::/EFI ::/EFI/BOOT ::/EFI/BURSZTYN;
#    mcopy brb-x64-8r0.efi ::/EFI/BOOT/BOOTX64.EFI; mcopy BRB.CFG ::/EFI/BURSZTYN/BRB.CFG; chmod 0444
# 5. fikstura i sesja
export BRB_8R0_PROFIL=.brb-build/8r0-k15/profil.json
python3 narzedzia/brb/rozruch_8r0.py przygotuj --dysk ok --fikstura ok
.brb-build/8r0-k15/sesja.sh k15-poz-1 ok 2400
P="python3 narzedzia/brb/rozruch_8r0.py qmp --sesja k15-poz-1"
python3 -I .brb-build/8r0-k15/porownaj_pamiec.py k15-poz-1 .brb-build/4c-s2-k15/prod/system_operacyjny.bin 7C8BF000
$P klik 1123 43; $P dwuklik 79 30; $P tekst "BRB8R0K15 trwalosc 20261203 k15kvm2-c4e1"; $P klawisz ctrl-s
$P tekst "brb8r0k15-c4e1.txt"; $P klik 719 588; $P dwuklik 79 152
$P klik 141 226; $P klik 358 297; $P klik 287 297; $P klik 287 439
python3 -I .brb-build/8r0-k15/audyt_punkt.py k15-poz-1 aplikacje
$P klik 383 113; $P klik 763 113
python3 -I .brb-build/8r0-k15/audyt_punkt.py k15-poz-1 po-zamknieciu
$P zakoncz
python3 narzedzia/brb/rozruch_8r0.py czytaj --dysk ok --sciezka /uzytkownicy/domyslny/Dokumenty/brb8r0k15-c4e1.txt
```

## 14. Dowody

- **Lokalnie:**
  - `.brb-build/8r0-k15/` (ISO-log, ślad `execve`, walidacja, inspekcja, nośnik, profil, sesja, logi strażnika,
    integralność);
  - `.brb-build/6r/instalacja/k15-kvm{1,2}/`;
  - `.brb-build/6/k15/`.
- **Archiwum poza repozytorium:**
  - `/home/programista-art/Pulpit/Bursztyn/dowody-8r0-k15-2026-12-03.zip`;
  - bez obrazów dysków, ISO, binariów jąder/EFI i kopii `OVMF_VARS`;
  - z manifestem SHA-256.

## 15. Uzupełnienie akceptacji (2026-12-03, po etapie 8-R0-H): drugi rozruch

Wpisy §7, §10 i §11 powyżej pozostają zapisem historycznym, łącznie z przerwaniem `k15-kvm1` i znacznikiem strażnika
po `k15-poz-1`. Na podstawie jedynej dodatkowej, autoryzowanej sesji `k15-poz-2` (raport
`docs/brb/faza-8-r0-k15-drugi-rozruch.md`) statusy zmieniają się następująco:

| Obszar | Było (§10) | Jest |
|---|---|---|
| Drugi rozruch | NOT RUN | **PASS** (KVM, S3 on, ta sama nakładka, bez reinstalacji) |
| Trwałość | PASS (odczyt hosta) | **PASS**: host przed rozruchem 2 + GUI gościa + host po rozruchu 2, bajtowo równe |
| Zapisy BRB w rozruchu 2 | — | **0**; zapisy jądra wyłącznie w BSP2 (9 klastrów zmienionej treści) |
| Audyt K15 / W^X w rozruchu 2 | — | **PASS** (3 punkty, 2–4 przestrzenie; migawki) |
| Zasoby | PARTIAL (znacznik po QEMU) | **PASS** dla `k15-poz-2` z infrastrukturą 8-R0-H (0 zdarzeń high we wszystkich fazach); historyczne PARTIAL `k15-poz-1` bez zmian |
| Przypadek negatywny | NOT RUN | NOT RUN |
| Faza 6-R / referencyjny TCG / ZT-12 / pełna Faza 8 / gotowość produkcyjna | PARTIAL / BLOCKED / otwarte / niezaimplementowana / niepotwierdzona | **bez zmian** |
