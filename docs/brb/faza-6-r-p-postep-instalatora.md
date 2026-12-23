# Faza 6-R-P — poprawka wiersza postępu w logu instalatora (2026-12-03)

**Status: PASS** w zademonstrowanym zakresie: testy hosta oraz jedna instalacja KVM z ISO kandydata. Faza 6-R jako
całość pozostaje **PARTIAL**. Rozruch zainstalowanego systemu przez GRUB z S3 pozostaje **BLOCKED** (bez zmian).

## 1. Zmiana źródła

| Plik | Zmiana |
|---|---|
| `jadro/gui/instalator.cpp` (blok galerii w `INST_TAPETY`) | `klog_serial("[INSTALL] progress=75 stage=GALLERY");` zastąpione wierszem diagnostycznym `klog_serial("[INSTALL] galeria: start");` z komentarzem. Pozostała logika jest bez zmian. |
| `testy/test_instalator_postep_logu.py` (nowy) | Reguły stałych wierszy postępu (szczegóły w §2) oraz pozytywne i negatywne przypadki wykrywania. |
| `testy/test_instalator_postep_host.cpp` (nowy) | Wyczerpujące własności `instalator_postep_nowy` / `instalator_etap_postepu_poprawny` / `instalator_podpostep` (ASan + UBSan). |
| `Makefile` | Cel `test-instalator-postep-host` (bez ISO i QEMU). |
| `narzedzia/brb/instalacja_brb6r.py` (narzędzie testowe) | Manifest ISO czytany z katalogu ISO. Dla zaakceptowanego ISO to nadal `.brb-build/6/iso-brb6-manifest.json`, bez zmian. ISO kandydata ma manifest obok siebie. |

**Bez zmian:**
- maszyna stanów, obliczanie postępu, GUI, anulowanie, weryfikacja i warunki COMPLETE;
- procedura zapisu systemu plików;
- harness: `qemu_install.install` z asercją `all(a<=b<=100)` nie był modyfikowany ani łagodzony.

## 2. Weryfikacja

**Testy hosta** — `make test-instalator-postep-host`: PASS.

`test_instalator_postep_logu.py` — 8 testów, OK. Sprawdzane reguły:
- stały wiersz `progress=N stage=S` jest dozwolony tylko jako pierwsza instrukcja jednorazowego bloku wejścia
  w etap;
- N i S muszą być zgodne z przejściem `set_progress(N, POSTEP_Y); stage=INST_X;`;
- wiersz `COMPLETE` może wystąpić tylko bezpośrednio po `set_progress(100, …, true)`, a to wywołanie — po
  kontrolach stanu rozruchu, `grubenv`, znacznika instalacji i `Storage::complete`;
- `set_progress(…, true)` występuje dokładnie raz.

Przypadki negatywne testu:
- przywrócenie dawnego wiersza GALLERY → wykryte;
- wiersz z poprawną nazwą etapu poza blokiem wejścia → wykryte;
- przesunięty wiersz COMPLETE → wykryte;
- ciąg z dowodu `kvm1` jest malejący, a po usunięciu wiersza GALLERY — niemalejący (jedyne naruszenie).

`test_instalator_postep_host` (ASan/UBSan) — PASS, 0 błędów:
- 121 × 121 × 2 kombinacji;
- 100 000 losowych żądań;
- etapy 10 × 10;
- podpostęp 0–300.

`test_instalator_zrodla_planu.py` (regresja) — PASS (4 testy).

**Pełny `test-instalacja-host` — NOT RUN.** Wymaga katalogu `isodir` z `make iso`, czyli przebudowy ISO GRUB, której nie
autoryzowano. Zmiana nie dotyka kodu objętego tym testem (`storage_format.cpp`, `psf.cpp`).

**Instalacja natywna (KVM)** — jedna instalacja, przebieg `.brb-build/6r/instalacja/6rp-kvm1`:

| Kryterium | Wynik |
|---|---|
| Harness bez zmian (`assert all(a<=b<=100)`) | **PASS** (`etapy.instalacja = PASS`) |
| Ciąg postępu | 0, 0, 10, 12, 12, 20, 30, 30, 30, 40, 45, 45, 50, 60, 70, 75, 75, 80, 90, **92**, 92, 100, 100 — niemalejący |
| Wiersz galerii | `[INSTALL] galeria: start` → `galeria: zainstalowane=16` → `pominiete=0` (nie jest wierszem postępu) |
| 100 / COMPLETE | dopiero po weryfikacji; `[INSTALL] COMPLETE verified` po obu wierszach 100 |
| Zapisy przed potwierdzeniem | `wr_operations=0` (target, sentinel, media; 2 migawki) |
| VIRTIO-BLK TIMEOUT (limit 5000 ms bez zmian) | 0 |
| Sentinel | NIEZMIENIONY (`88d4b8a9…`) |
| CPU gościa | WP, NXE, SMEP i SMAP włączone; PCIDE wyłączony |
| Rozruch dysku przez GRUB (S3) | **NOT RUN** świadomie (`--bez-rozruchu-dysku`): znana blokada ACPI NVS, bez powtarzania niebezpiecznej ścieżki |

**Zasoby** (scope `brb-qemu-6r-kvm`: MemoryHigh 2816M, MemoryMax 3G, MemorySwapMax 256M, CPUQuota 300%; strażnik
`straznik_zasobow_6r.py`):
- bez przerwania;
- MemAvailable min. 5052 MiB;
- QEMU HWM 336 MiB, szczyt scope testowej 520 MiB;
- PSI ≤ 0,18;
- 0 zdarzeń high/max/oom.

## 3. Artefakty (nowe, oddzielne od zaakceptowanych)

| Artefakt | SHA-256 |
|---|---|
| Jądro ELF `.brb-build/6r-p/jadro/system_operacyjny.bin` | `d9f32fa32da0b241d0c3fe04a7dce24fba32b2c2906980c984586f44bb992ffb` |
| Jądro okrojone `.brb-build/6r-p/jadro/system_operacyjny.stripped` | `dc80aeda1b4f1da8b6b670053a4324d404e20216344c6a1662ee32b7f6440053` |
| `instalator.elf` (symbole obserwatora) | `e4da9c6d2ee67be5ac78eeead107ec9064978d2052e6ace190404e41652e1d16` |
| ISO kandydata `.brb-build/6/6r-p/BursztynOS-BRB-6r-p.iso` (walidacja Fazy 6: PASS) | `984e6de0bf6fa72aa890d00c4ba67f0325d80f0f71e826428e246a26418a09af` |
| Log instalacji `6rp-kvm1/instalator/serial.log` | `409210b1a3771df295f88881fbbed625c5d1fde29928c8216b51f043ce8a2253` |

**Wejścia ISO kandydata:**
- zaakceptowane BRB `b91f4044…`;
- ładunek instalatora `.installer-build/BOOTX64.EFI` `30d596b7…` (GRUB, bez zmian);
- `tapety.pak`.

Zaakceptowane ISO `0079343185b4…`, jądro `75668e08…` i dysk `kvm1` pozostają bez zmian. Obrazy `kvm1` i `6rp-kvm1` mają
teraz prawa tylko do odczytu.

**Toolchain:**
- Makefile używa `CROSS=x86_64-linux-gnu-`. Na tym hoście `x86_64-linux-gnu-g++` to **GCC 15.2**: pierwsza budowa
  zatrzymała się na `programy/husarz/work.h` (shim korutyn) i na linkowaniu `idt.o`.
- Zgodnie z poleceniem budowano jawnie GCC 13: `make -j1 CC=x86_64-linux-gnu-gcc-13 CXX=x86_64-linux-gnu-g++-13
  system_operacyjny.bin`. Czas 3:04, szczyt RSS 348 MB, wynik bez błędów.
- Zatwierdzona wcześniej zmiana shima w `work.h` okazała się zbędna (błąd pochodził z GCC 15, nie z 13.4) i została
  wycofana. Usunięto tylko ignorowane produkty nieudanej budowy GCC 15 z tej sesji (841 plików, żaden śledzony).
- Wcześniejsze zaakceptowane jądro pochodzi z GCC 13.3 na poprzednim hoście. Nowe — z GCC 13.4. To różne obrazy,
  a różnica nie dotyczy poprawki.

## 4. Odtworzenie

```bash
make test-instalator-postep-host
make -j1 CC=x86_64-linux-gnu-gcc-13 CXX=x86_64-linux-gnu-g++-13 system_operacyjny.bin
python3 narzedzia/brb/zbuduj_iso_brb6.py --brb .brb-build/uefi/brb-x64.efi \
  --jadro .brb-build/6r-p/jadro/system_operacyjny.stripped --tapety tapety.pak \
  --instalator-efi .installer-build/BOOTX64.EFI --katalog .brb-build/6/6r-p \
  --iso .brb-build/6/6r-p/BursztynOS-BRB-6r-p.iso --epoka 1796269790 --wideo 1280x720 --odswiezanie 60
systemd-run --user --scope --unit=brb-qemu-6r-kvm -p MemoryAccounting=yes -p MemoryHigh=2816M -p MemoryMax=3G \
  -p MemorySwapMax=256M -p CPUQuota=300% -- python3 narzedzia/brb/instalacja_brb6r.py \
  .brb-build/6/6r-p/BursztynOS-BRB-6r-p.iso --przebieg <NOWY> --akcel kvm --bez-rozruchu-dysku \
  --jadro-elf .brb-build/6r-p/jadro/system_operacyjny.bin --instalator-elf .brb-build/6r-p/jadro/instalator.elf
```

## 5. Ograniczenia

- Referencyjny TCG instalacji z poprawką: **NOT RUN**. Zasoby nie pozwalają na referencyjną konfigurację TCG
  (raport oomd/6-R §5).
- Podczas kopiowania galerii pasek stoi na najwyższej osiągniętej wartości (≤ 92), bo mianownik rośnie dopiero po
  `galeria_instaluj_start`. Wynik jest monotoniczny, ale bez widocznego postępu galerii. Ewentualna zmiana to osobne
  zadanie.
- Wiersze GUI (procent w kreatorze) nie były porównywane klatka po klatce. Monotoniczność stanu wynika
  z `instalator_postep_nowy` (test hosta).
