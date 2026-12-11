# Faza 6-S.5a-BOOT-SAFE-NATIVE — kontrolowana akceptacja natywna produkcyjnego jądra

**Status: sesja wykonana (1/1), przechwycenie KOMPLETNE, audyt offline PASS. Wymaga akceptacji właściciela.**
Faza 6-S.5a i ZT-12 **nie** są zamykane tym raportem.

> PRODUKCYJNY ROZRUCH NIE JEST PEŁNYM POKRYCIEM DIAGNOSTYCZNYM. ZATRZYMANA WŁASNOŚĆ NIE JEST UDANYM ZWOLNIENIEM.
> SUKCES INICJALIZACJI NIE JEST DOWODEM ŚCIEŻKI PORAŻKI. NIEKOMPLETNE TO NIE PASS.

Katalog dowodów: `.brb-build/6s5a-boot-safe-native/`. Dowody BOOT-SAFE (`.brb-build/6s5a-boot-safe/`) nie były
modyfikowane, tylko czytane. Źródła produkcyjne jądra nie były zmieniane. Nie było commitów, pushy, merge ani nowych gałęzi.

## 1. Repozytorium i tożsamość źródeł

| Pozycja | Wynik |
|---|---|
| Gałąź / HEAD | `feature/bootloader` / `46e8fc818f68aa9a9c24aeafa3f419d05e6fae84` (commit BOOT-SAFE właściciela) |
| Synchronizacja | `git fetch`; `HEAD...origin/feature/bootloader` = 0 0 |
| Drzewo | czyste na starcie; w chwili sesji tylko 2 nowe, nieśledzone pliki narzędzi/testu (§16); preflight wymagał dokładnie tego stanu |
| Wiązanie źródeł | `git archive HEAD` (bez `docs/`): 2123 pliki, **wszystkie bajtowo identyczne** z izolowanym drzewem budowy `.brb-build/6s5a-boot-safe/prod-src` (`wiazanie/prod-src-vs-head.txt`: 0 niezgodności). Pozostałe 889 plików drzewa to wyłącznie produkty budowy (`wiazanie/nadmiarowe.txt`). |
| Zależności generowane | 3 źródła generowane: `.granica-obrazu/granica_obrazu.ld`, `jadro/fs/skroty_systemowe.generated.h`, `jadro/gui/kursor_rozciagania.generated.h`. `granica_obrazu.ld` wygenerowany na nowo z `pamiec.h` z HEAD jest identyczny z kopią budowy. |
| Kontrakt granicy linkera | bramka PASS (powtórzona w preflight): `koniec_pt_load` 0xD9AE10, `__kernel_end` 0xD9B000, limit 0xE00000, margines **413 696 B** |
| Instrumentacja diagnostyczna | ELF: 0 symboli `diag6s5a`/`Diag6s5a`. Jądro: 0 napisów `6S5A-R*`, `PUNKT … OKNO`, `[6S5A-KVM]` (preflight). COM1 sesji: 0 linii diagnostycznych (§7). |

## 2. Tożsamości artefaktów i ISO

| Artefakt | SHA-256 | Rozmiar |
|---|---|---|
| ELF `prod/prod-6s5a-bs.elf` (= `prod-src/system_operacyjny.bin`) | `34a712afcd679dabc68d6c26438ebf5a25327d3816c4dec10b38bf6441fdae43` ✔ | — |
| jądro stripped | `199afe59ee933ba1b018e1a59c52fd4107c89dfa2b2b44ae41257aeba3aa84bd` ✔ | 9 398 192 B |
| odtworzenie stripped (`objcopy --strip-all`, GNU objcopy 2.46) | identyczne `199afe59…` (deterministycznie) | — |
| ISO `iso/BursztynOS-BRB-6s5a-bs-prod.iso` (nowe) | `1302024f1536e1e4865d7205b3c4d3f951da95ebb636efc81a4a9b6d660dfb74` | 41 693 184 B |
| jądro **wypakowane z ISO** `/BOOT/SYSTEM_OPERACYJNY.BIN` | `199afe59…` — bajtowo identyczne | 9 398 192 B |
| `efi.img` (El Torito, UEFI, bez emulacji, LBA 35) | `4c3a32b6c0b1a07c256202de673625139d3e88467b2d1b8debda085981f66787` | 1 048 576 B |
| BRB EFI w `efi.img` `\EFI\BOOT\BOOTX64.EFI` | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` = `.brb-build/uefi/brb-x64.efi` (jak V5) | 171 008 B |
| `BRB.CFG` (w `efi.img` = wygenerowany) | `38b11cd4689ece4f56b8a33b17022a5bf71f34949127a832aefa01310867c925`; treść poza komentarzami identyczna z V5 | 2 853 B |
| układ struktur (DWARF, `uklad_jadra_kvm3`, `kvm3-1`, produkcyjny, bez braków) | `uklad_sha256` `6fefed8e8821dfc8c1cb310e93490ea593f82062951fa5ff839b4a5ad94e5bcb` | — |
| OVMF CODE / VARS (wzorzec) | `874f15a7…8aa7` / `5d2ac383…5d1e` (jak V5) | — |
| QEMU | 10.2.1 (Debian 1:10.2.1+ds-1ubuntu3.3), binarka `fa552a45…44cb` | — |

Budowa ISO odbyła się przez istniejący `zbuduj_iso_brb6.py` pod uruchamiaczem (`bsn-iso`, kod 0). Użyto dokładnie
zaakceptowanego jądra stripped, bez przebudowy jądra. Wejścia `tapety.pak` (`ffa30925…`) i `.installer-build/BOOTX64.EFI`
(`30d596b7…`) mają te same skróty co w V5. `waliduj_iso_brb.py --faza6 iso-brb6-manifest.json`: **PASS** (1 wpis
El Torito, FAT12, skróty modułów zgodne z manifestem). ISO zawiera 38 plików, w tym 19 modułów
(`iso-weryfikacja/lista-iso.txt`). Wpis domyślny BRB: `Uruchom Bursztyn OS` (17 modułów + `zdjecia.pak` opcjonalny),
parametry `bursztyn.refresh=60 bursztyn.video=1280x720`. Po sesji ISO jest **niezmienione**.

**Historyczne składniki instalatora/GRUB nadal obecne** (ich obecność **nie** oznacza zakończenia usuwania GRUB):
- `/BOOT/INSTALLER/BOOTX64.EFI` (3 809 280 B; ładunek instalatora = samodzielny GRUB; nie jest w łańcuchu rozruchu Live);
- `/licenses/GRUB-copyright.txt`;
- wpis `Instalator Bursztyn OS` w `BRB.CFG` (moduły `installer.efi`, `installer.kernel`);
- generator ISO nadal wyprowadza `BRB.CFG` z szablonu `grub.cfg` (`inwentarz-grub-cfg.txt`; `grub.cfg` usuwany przed spakowaniem).

Instalatora nie uruchamiano.

## 3. Ograniczony przegląd końcowy kodu (przed QEMU)

Wynik: **brak konkretnej materialnej wady bezpieczeństwa**, więc nie było podstaw do BLOCKED. Ryzyka resztkowe opisane niżej.
Poprawek produkcyjnych nie wprowadzano.

### A. Propagacja wyniku zwolnienia

Sklasyfikowano 49 wywołań void `ZwolnijRamke` / `ZwolnijCiagleRamki` w 11 plikach.

**Niezmiennik kluczowy (z kodu PMM).**
- Ramka staje się zarządzana wyłącznie w `dodaj_dostepny_zakres`. Ta funkcja dodaje ten sam wyrównany zakres do `zakresy_hhdm` i oznacza ramki jako RAM.
- Wyłączenia (framebuffer, `ZAKRES_BEZ_DIRECT_MAP`, LAPIC, IOAPIC) są zaokrąglane na zewnątrz i zawsze idą w parze z `zarezerwuj_zakres_na_stale`.
- Przepełnienie rejestru powoduje porażkę inicjalizacji PMM. Wtedy `PmmGotowyDlaVmm` = false i VMM się nie publikuje.
- Ramki obrazu i aliasów okna VA są zarezerwowane na stałe.

Wniosek: **po publikacji HHDM `ZATRZYMANA_BEZ_SANITYZACJI` jest nieosiągalna dla ramek zarządzanych**. Pozostałe wyniki
porażki to `NIE_ZARZADZANA`, `JUZ_WOLNA`, `ODMOWA_STRAZNIKA` i `ADRES_NIEPOPRAWNY`.

**Przed publikacją.** Między `InicjalizujPMM` a `InicjalizujVMM` w `kernel.cpp` wykonują się tylko `InicjalizujGDT`,
`inicjalizuj_tss`, `zaladuj_tss` i `InicjalizujIDT`. W `gdt.cpp`, `tss.cpp`, `idt.cpp` nie ma alokacji, zwolnień ani
konwersji HHDM, więc na tej ścieżce nie ma zwolnień przed publikacją.

**Klasyfikacja wywołujących:**
- Poprawnie rozliczające wynik:
  - `vmm.cpp:815` `zwolnij_ramke_tablicy` liczy tylko `ZWOLNIONA`;
  - `vmm.cpp:2520` `VmmZwolnijRamkeKodu` zwraca sukces tylko dla `ZWOLNIONA`.
- Bezpieczne zatrzymanie (odmowa = ramka zostaje zajęta, brak ponownego użycia):
  - `zwolnij_odwolanie_kodu` (niespójność → KWARANTANNA, ramka nigdy nie wraca do PMM; odmowa strażnika po odpieczętowaniu = wyciek, nie reuse).
- Liczniki publikowane **bez względu na wynik**:
  - SHM `shm_obiekty.inc:79` (`kfree(o.fizyczne)`, `shm_zajete -= …`);
  - `bufory_grafiki.cpp:86–88` (`zajete -= n`);
  - teardown procesu `vmm.cpp:1937` (najpierw usunięcie liścia, potem zwolnienie).

  Fałszywy sukces jest tu możliwy **tylko** przy wyniku innym niż `ZWOLNIONA`. Po publikacji oznacza to wcześniejszą
  niespójność (podwójne zwolnienie, ramka niezarządzana) albo ramkę strefy kodu w stanie ≠ ZWYKLA. Ramki SHM i grafiki
  pochodzą z `ZaalokujRamke`, więc w stanach osiągalnych nie są ramkami kodu.

  **Ryzyko resztkowe R-A1 (niematerialne dla tej sesji):** licznik może zgłosić zwolnienie, którego nie było, jeśli stan jest
  już niespójny. Zalecenie na przyszłą fazę: migracja tych wywołań na `PmmZwolnijRamke` z wynikiem i fail-stop / kwarantannę
  dla wyniku ≠ `ZWOLNIONA`.
- Wycofania alokacji (rollback): `shm_obiekty.inc:123/130/132`, `syscalls.cpp:2895`, `vmm.cpp:841/854/2459/2471/3319`,
  `stos_jadra.cpp` (7), `loader.cpp` (4), `dma.cpp` (3), `e1000.cpp` (6), `ahci.cpp` (4), `hda.cpp` (2), `grafika.cpp` (1).
  Zwalniają własną, świeżo przydzieloną ramkę i nie publikują liczników sukcesu.
- Samotesty / sondy: `vmm.cpp:3369/3468/3689/3843/3885/3922`.

### B. Dostęp przez HHDM przed publikacją

- `FizycznyZakresDoWirtualnego` sprawdza wyłącznie rejestr zakresów (`CzyZakresWMapowaniuFizycznym`), a **nie** publikację.
  Samo wyliczenie adresu przed publikacją jest więc możliwe (**ryzyko API R-B1**, utajone).
- **Dereferencje przed publikacją: brak osiągalnych.**
  - `przygotuj_mapowania_jadra` używa wyłącznie tablic statycznych okna obrazu (`pa_tabeli_statycznej`, `WyzerujStrone` na `st_*`, `statyczna_tabela_z_pa`).
  - `alokuj_tabele_stron` i `tabela_z_wpisu` (dereferencja HHDM) nie są wołane w etapach 1–6.
  - `hhdm_czytelny` (etap 7) czyta PML4 przez HHDM **po** aktywacji CR3 i po `waliduj_hhdm`. Porażka przywraca poprzedni CR3.
  - `PamiecFizycznaDoOdczytu` przed publikacją używa tylko ścieżek tożsamościowych (bramka `direct_map_aktywny`).
  - `kernel.cpp:3052` należy do testu natywnego 6-S.4 (artefakt nie zawiera `[6S4-KVM]`).
  - `kernel.cpp:3311` jest pod `BURSZTYN_TEST_RING3_SONDY` i tylko wylicza adres.

### C. Zachowanie niezmienników HHDM

- `mapuj_strone_wewnetrznie` odrzuca VA w oknie obrazu i w oknie HHDM.
- `VmmOdmapujStroneJadra` odrzuca okno HHDM.
- `mapuj_globalnie` / `odmapuj_globalnie` (`VmmSynchronizacja`) działają tylko w dolnej połowie, a HHDM jest w górnej.
- `VmmOdmapujBuforGrafiki` jest ograniczony do okna buforów.
- Odwzorowania procesu wymagają `adres ≥ RING3_BASE` i kanonicznego adresu użytkownika.
- Rozbicie stron dużych (`rozbij_strone_1g/2m`, `wypelnij_pt_z_liscia_2m`) zachowuje P/W/U/PWT/PCD/A/D/G/NX (i PAT).
  Tablica pośrednia ma P|W (U tylko przy `user`), więc efektywne uprawnienia wyznacza liść.
- Pieczętowanie/odpieczętowanie (`OpsRamekKodu::lisc_hhdm`, `rozbij_do_4k`) zmienia tylko bit W aliasu HHDM ramki kodu (z założenia).
- Korzenie procesów kopiują górną połowę bazy. Audyt potwierdził 0 rozbieżnych wpisów jądra w 3 korzeniach (§9).
- Dostępy walidacyjne po CR3 są bezpieczne: IDT jest zainicjalizowana przed VMM, a odczyt dotyczy strony zwalidowanej w etapie 6.

## 4. Procedura migawki produkcyjnej (narzędzia hosta)

Artefakt produkcyjny nie ma okien punktów kontrolnych, rejestratora zdarzeń V5 ani twierdzeń COM1. Adapter KVM-3
(`sesja_kvm3_6s5a.py`) rozpoznaje tylko okna `PUNKT n OKNO`, a jego `metadane_cpu_kvm3` wymaga linii CPUID diagnostyki.
Nie da się go więc użyć bez zmian i nie był modyfikowany. Dodano **nowy** adapter `narzedzia/brb/sesja_prod_6s5a.py`
(wersja `prod-1`). Importuje historyczne moduły (profil QEMU, ścisły parser rejestrów, czekanie na rozruch, segmenty)
i ich nie zmienia.

- **Punkt** `PROD-PO-ROZRUCHU`: po `System operacyjny gotowy!` i 8 s ustalenia (w tym czasie tylko kontrola porażek).
- **Spokój nie jest zakładany.** Migawka może być opublikowana jako kompletna tylko przy jednoczesnym spełnieniu warunków:
  1. wolne spinlocki `blokada_pmm`, `blokada_vmm`, `blokada_loadera`, `blokada_sterty`, `blokada_psf` (odczyt z pamięci gościa);
  2. IF=1 (na 1 vCPU sekcje SHM/procesów działają z wyłączonymi przerwaniami);
  3. CPL=0 i pętla bezczynności (bajt pod RIP−1 = HLT 0xF4);
  4. CR3 = baza z **jedynej** linii `[VMM] przestrzen jadra baza-cr3=`.

  Warunek 4 wynika z tego, że audytor traktuje CR3 jako korzeń bazy: CR3 procesu dałby fałszywy obraz korzeni. Usterkę tę
  wykryłem przy przeglądzie przed sesją i usunąłem, odrzucając wcześniejszą alternatywę CPL=3. Po przechwyceniu status,
  rejestry (bajtowo) i warunki są sprawdzane ponownie. Przy braku spokoju: `cont`, pauza 0,37 s, nowa próba w tym samym
  przebiegu QEMU (maks. 40). Wyczerpanie prób = `NIESPOJNY`, bez migawki kompletnej.

  **Ograniczenie:** kryterium nie wyklucza ścieżek jądra wykonywanych z IF=1 bez blokady i wywłaszczonych. To heurystyka
  spokoju, nie dowód transakcyjny.
- **CPU:** metadane audytora pochodzą z hiperwizora (QOM `phys-bits` / `pdpe1gb`, host). **CPUID gościa nie jest obserwowany**
  (produkcja nie drukuje linii CPUID), co jest jawnie oznaczone w metadanych. Kontrola CPU audytora jest w tej sesji
  tautologiczna względem QOM.
- **Kontrakt tożsamości v1** (`rodzaj_artefaktu = produkcyjny`, `instrumentacja = null`, `punkty = [PROD-PO-ROZRUCHU]`).
  Nie użyto v2, bo wymusza `sledzenie=PELNY`, co sugerowałoby historię zdarzeń, której produkcja nie ma. Tożsamość narzędzi
  zapewnia osobny manifest (`manifest_narzedzi_kvm3p`, 19 plików z domknięciem przechodnim), sprawdzany przed startem,
  po imporcie leniwym i przed audytem offline. `kopia-narzedzi/` sesji jest zgodna z manifestem.
- **Liczniki PMM** (`g_zatrzymane_ramki`, `g_zatrzymane_przed_hhdm`, `g_odmowy_sanityzacji`, `g_ostatnia_decyzja`,
  `g_ostatnia_bledna_pa`) są czytane w zatrzymaniu migawki.
- **Weryfikacja na atrapach przed sesją:**
  - `testy/test_sesja_prod_6s5a.py` — 24/24 OK;
  - w tym end-to-end na `fikstura_kvm3.Natywna`: prawdziwy `ZrodloQMP` → `zbierz_migawke` → zapis → `wczytaj_migawke` →
    `audytuj_migawke` natywnie z kontraktem produkcyjnym = PASS; inny punkt = NIEKOMPLETNE; zajęta blokada / brak HLT /
    CR3 procesu / IF=0 / CPL=3 = NIESPOJNY; zmiana rejestrów lub blokady w trakcie odczytu = NIEKOMPLETNA;
  - regresje niezmienionych narzędzi: `test_sesja_kvm3_6s5a` 57/0, `test_aud_r_6s5a` 99/0, `test_migawka_6s5a` 45/0;
  - próba na sucho adaptera: kod 10, tożsamość zgodna (`kontrakt/proba-na-sucho.log`).
- Kontrakt i manifest z pierwszej próby na sucho zostały unieważnione zmianą adaptera (dodanie warunku 4) i przeniesione
  bez usuwania do `kontrakt/zastapione-r1/`.

## 5. Preflight końcowy (fail-closed)

`.brb-build/6s5a-boot-safe-native/sesja.sh` (`set -euo pipefail`, każda kontrola `|| blok` → kod 3 przed QEMU) sprawdza:
1. repo (gałąź, HEAD 46e8fc8, drzewo = dokładnie 2 nowe pliki, synchronizacja 0/0);
2. skróty ELF / stripped / kopii / jądra z ISO / ISO / BRB EFI ×2 / BRB.CFG, kontraktu, manifestu, adaptera, OVMF; manifest narzędzi i układ;
3. świeżą bramkę granicy na ELF, dowód PT (8/8 na 10 496 bazach), `static_assert(MAKS_PT_OKNA_OBRAZU == 8`, brak symboli i napisów diagnostycznych;
4. tożsamości środowiska (`preflight-srodowisko.txt`: QEMU 10.2.1, Python 3.14.4, gcc-13/g++-13 13.4.0, jądro hosta 7.0.0-44);
5. brak katalogu i dowodów sesji, brak działającego QEMU, `/dev/kvm`, systemd-oomd aktywny (bez zmian), MemAvailable ≥ 4096.

**Przebieg 1: BLOCKED przed QEMU** (`preflight-1.log`, skrypt zachowany jako `preflight-1-sesja.sh`). Przyczyną była wada
**mojego skryptu**: kontrola z V5 szukała `MAKS_PT_OKNA_OBRAZU = 8`, a w BOOT-SAFE pula jest wyliczana
(`= maks_pt_okna_dla_granicy(...)`) z `static_assert(... == 8)`. Poprawiono wyłącznie tę kontrolę. Następnie wykonano
wariant „tylko preflight” (`preflight-tylko.sh`, kończy się przed zużyciem): PASS. QEMU nie startowało, więc autoryzacja
nie została zużyta.

**Przebieg 2: PREFLIGHT PASS** 2026-12-11 09:00:15, MemAvailable 5313 MiB → jedna sesja (`ZUZYTA`).

## 6. Wykonanie, polecenie QEMU, strażnik

Uruchamiacz `bsn-prod-1` (autoryzacja startowa z nonce, blokada wyłączności QEMU `WylacznoscQemu`), z limitami
`--qemu --memory-high 2816M --memory-max 3G --swap-max 256M --cpu-quota 300% --limit 400` i `timeout 420`.
Adapter ma budżet QEMU 300 s.

Rzeczywiste polecenie (`sesja/bsn-prod-1/polecenie.json`, SHA `b4d873e1…`):
```
qemu-system-x86_64 -machine pc,hpet=on -cpu max -accel kvm -m 2G -smp 1 -nodefaults -no-user-config -vga std
 -global VGA.vgamem_mb=64 -audiodev none,id=snd -device intel-hda -device hda-output,audiodev=snd
 -netdev user,id=n1,restrict=on -device e1000,netdev=n1
 -drive if=pflash,format=raw,unit=0,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd
 -drive if=pflash,format=raw,unit=1,file=.brb-build/6s5a-boot-safe-native/sesja/bsn-prod-1/OVMF_VARS_4M.prywatna.fd
 -drive if=none,id=cd0,media=cdrom,readonly=on,format=raw,file=…/6s5a-boot-safe-native/iso/BursztynOS-BRB-6s5a-bs-prod.iso
 -device ide-cd,drive=cd0,bootindex=1 -boot strict=on -serial file:…/com1.log -qmp unix:…/qmp.sock,server=on,wait=off -display none
```
Konfiguracja: wyłącznie KVM (`query-kvm` enabled/present), bez TCG, jeden port szeregowy (bez COM2), 2 GiB, 1 vCPU.

| Pozycja | Wartość |
|---|---|
| MemAvailable przed (adapter) | 5257 MiB |
| Czas QEMU / obciążenia | 27,2 s / 29,0 s (budżet 300 s) |
| QEMU VmHWM | 354 192 KiB |
| Szczyt scope | 365 MiB; swap 0; zdarzenia memory low/high/max/oom/oom_kill **0** |
| Strażnik | wynik **OK**; min. avail 4917 MiB; PSI 0,0; alarmy 0 |
| Kod QEMU / adaptera / uruchamiacza / skryptu | 0 / 0 (`PRZECHWYCENIE-KOMPLETNE` — to nie jest akceptacja) / 0 / 0 |

Jedna sesja, bez ponowień, bez drugiej VM, bez testów destrukcyjnych.

## 7. Wynik rozruchu (COM1)

COM1: 301 linii, SHA-256 `d941f67dfd290179205adc2f604d129ec6742509298f18fa96ca35ff7640a9d0`. Analizator offline
`analiza_com1.py` → `offline/analiza-com1.json`: **PASS**.

| Kamień milowy | Linia |
|---|---|
| wejście UEFI (`[BRB] etap 1: wejscie UEFI`) | 3 |
| relokacja BRB (`relokacja=OK`) | 6 |
| ELF jądra poprawny (`etap 3: ELF64 poprawny`) | 48 |
| ładowanie ELF zweryfikowane bajt po bajcie (R2) | 79 |
| ExitBootServices (`stan=uslugi-zakonczone`) | 160 |
| skok do jądra (`4C skok: wejscie_jadra64`) | 163 |
| natywne wejście (`[WEJSCIE64] stan CPU i kontrakt poprawne; baza fizyczna obrazu=0x7D137000`) | 164 |
| VMM / publikacja HHDM: `[VMM] przestrzen jadra baza-cr3=0x000000007DB9C000` (dokładnie 1×) | 166 |
| PMM: `[PMM] Skan pamieci fizycznej. Wykryto: 2046 MB RAM` | 178 |
| `[VMM] Paging 4-poziomowy aktywowany.` | 179 |
| `[SYSTEM] Pulpit gotowy.` | 291 |
| `System operacyjny gotowy!` | 292 |

Kolejność rozruchu (pierwsze 8 kamieni) jest rosnąca.

Znaczniki zakazane — **0 wystąpień**: `KRYTYCZNY BLAD INICJALIZACJI PAMIECI`, `KRYTYCZNY BLAD`, `[KERNEL-PANIC]`,
`[PANIC]`, `BSOD`, `#PF`, `#DF`, `Nieznany wyjatek`, `[BRB-WYJATEK]`, `[WEJSCIE64] KRYTYCZNY`,
`KRYTYCZNY BLAD WLASNOSCI PAMIECI ROZRUCHU`, `VMM nie opublikowal gotowosci`. Linii `[USER FAULT]`: 0. Linii
diagnostycznych: 0. Przez 5 s po przechwyceniu (gość wznowiony) nie było porażek.

Linia `[VMM] przestrzen jadra baza-cr3=` pochodzi z `zglos_gotowosc`. Ta funkcja wykonuje się po `publikuj_hhdm_pmm`
(ostatnim kroku publikacji), więc jej obecność dowodzi przejścia etapów 1–7 i publikacji. Kolejność linii `[PMM]`
po `[VMM]` wynika z momentu drukowania komunikatu, nie z kolejności inicjalizacji: PMM jest warunkiem etapu 1 VMM.

**Wczesny licznik zatrzymanych ramek:** linia `[PAMIEC] ramki zatrzymane…` jest nieobecna. `kernel.cpp` drukuje ją
wyłącznie przy `st.zatrzymane_ramki != 0`, więc brak linii oznacza zero. Potwierdza to niezależny odczyt pamięci (§8).

## 8. Statystyki PMM i zasoby zatrzymane

Odczyt z pamięci gościa w zatrzymaniu migawki (`punkt-00-PROD-PO-ROZRUCHU.json`, `meta.liczniki_pmm` migawki):

| Licznik | Wartość |
|---|---|
| `g_zatrzymane_ramki` (ramki pozostawione zajęte bez sanityzacji) | **0** |
| `g_zatrzymane_przed_hhdm` | **0** |
| `g_odmowy_sanityzacji` (wywołania odrzucone) | **0** |
| `g_ostatnia_decyzja` / `g_ostatnia_bledna_pa` | 0 / 0 (nie było żadnej odmowy) |
| Liczba **żądań** i **udanych** zwolnień | **UNKNOWN** — produkcja nie ma takich liczników (nie raportowane jako 0) |
| Odrzucenia z innych powodów (`JUZ_WOLNA`, `NIE_ZARZADZANA`, `ODMOWA_STRAZNIKA`) | **UNKNOWN** — nie są liczone w produkcji (void wrappery ignorują wynik) |
| Ramki wolne / przydzielone w chwili migawki (audytor, z map PMM) | 458 960 / 57 292 (pod alokatorem 516 252) |
| Ramki kodu w kwarantannie (COM1 `[VMM]`) | 0 |

Zasoby zatrzymane: brak zatrzymanych ramek. Ścieżka zatrzymania (`ZATRZYMANA_BEZ_SANITYZACJI`) **nie była natywnie
wykonana: NOT RUN**. Zero oznacza „nie wystąpiło w tym rozruchu”, a nie „ścieżka działa”.

## 9. Migawka i niezależny audyt offline

- **Przechwycenie.** Próba 1/40: blokady 0/0/0/0/0, IF=1, CPL=0, bajt przed RIP 0xF4 (RIP 0x1B77F8), CR3 0x7DB9C000 = baza z COM1.
  Zatrzymanie trwało 0,867 s. Odczytano 629 tablic, wszystkie źródła kompletne. Po odczycie rejestry identyczne, warunki
  spełnione. Opublikowano `migawka-00-PROD-PO-ROZRUCHU` (2,9 MiB, manifest `1cdc5db0…`).
- **Audyt offline.** Pod uruchamiaczem `bsn-audyt-offline`: 768M/1G/swap 0, budżet audytora 640 MiB, szczyt 45 MiB, 1,74 s.
  Kroki: manifest narzędzi zgodny, potem `audyt_offline_6s5a.py --tryb natywny --kontrakt kontrakt-bsn-prod-1.json --punkt PROD-PO-ROZRUCHU`.
  Wynik (`offline/audyt-migawka-00-PROD-PO-ROZRUCHU.json`, `6b743271…`):
  **werdykt PASS, werdykt akceptacji PASS**, tożsamość zgodna (0 błędów), 0 braków, **0 naruszeń** we wszystkich
  30 rodzajach audytora.

| Własność z dyrektywy | Kontrola audytora (0 naruszeń) | Wynik |
|---|---|---|
| autoryzacja HHDM i efektywne uprawnienia | `hhdm-nieautoryzowany`, `sprzeczne-uprawnienia`, `duza-strona-poza-bezposrednim`. Model HHDM z niezależnych źródeł (kopia kontraktu BRB, tag MB2 6 z pamięci fizycznej, MADT): pokrycie jądra == pokrycie niezależne (7 zakresów, 2 140 979 200 B); wyłączenia == niezależne (framebuffer 0x80000000–0x80384000, IOAPIC, LAPIC); `niedobor_jadra` pusty | PASS |
| W^X obrazu | `obraz-uprawnienia`, `alias-zapisywalny-ramki-wykonywalnej`, `obraz-zla-ramka`, `obraz-poza-podkladem` | PASS |
| translacje fizyczne | `zle-sformatowany`, `obraz-zla-ramka`, `tozsamosc-nieautoryzowana` | PASS |
| własność PMM | `wolna-ramka-zmapowana`, `tablica-wolna-w-PMM`, `tablica-z-aliasem-niebezposrednim` | PASS |
| brak nieautoryzowanych aliasów użytkownika | `lisc-U-w-bazie`, `lisc-U-w-gornej-polowie`, `shm-*` (rekonstrukcja z surowych struktur) | PASS |
| spójność mapowań jądra między korzeniami | `rozbiezny-wpis-jadra` (0 w 3 korzeniach: baza + 2 procesy), `korzen-*`, `proces-*`, `przestrzen-*`, `wyliczenie-korzeni-niespojne` | PASS |
| konfiguracja i własność IST | inspekcja IST 14/14: TR≠0, deskryptor TSS, baza = `globalny_tss`, stan opublikowany, IST1..3 = szczyty slotów, IST4..7 = 0, IDT 8→IST1, 2→IST2, 18→IST3, brak IST na innych wektorach, 24 różne ramki przydzielone w PMM bez innych mapowań | PASS |
| rezerwacje rozruchu | kategorie: informacje rozruchu 1, tablice rozruchu 64, struktury BRB odzyskiwalne 14, obraz/podkład 3227, moduły 6569, firmware i zarezerwowane 2520, MMIO 2 (strony) | PASS (bez naruszeń) |
| gotowość HHDM | CR3 = baza opublikowana; `hhdm_autoryzowane` = `ram` = 522 700 stron | PASS |

Klasy liści: HHDM 7101, jądro dynamiczne 188 419, obraz 9681, tożsamość 64 962, użytkownik 5007. Tablice: 629
(80 w górnej połowie), maks. licznik ramki 3.

## 10. Dowody niekompletne / NOT RUN / UNKNOWN

| Własność | Status |
|---|---|
| historia zdarzeń ramek (rejestrator V5), epoki, atrybucja 4+k | **NOT RUN** — brak w produkcji (nie „pusta historia”) |
| 12 punktów kontrolnych V5 | **NOT RUN** — produkcja ma 1 punkt po rozruchu |
| ścieżka porażki `InicjalizujVMM` (8 etapów, przywrócenie CR3) natywnie | **NOT RUN** (tylko host) |
| `ZATRZYMANA_BEZ_SANITYZACJI` natywnie | **NOT RUN** |
| SHM F1/F2 fail-stop, cykl SHM, stres klonowania/niszczenia, cykl kodu zapieczętowanego, W10/W11, IRQ-OFF, wydajność | **NOT RUN** |
| CPUID gościa (MAXPHYADDR, 1 GiB) | **UNKNOWN** w tej sesji — metadane z hiperwizora |
| liczby żądań/sukcesów zwolnień PMM | **UNKNOWN** (brak liczników) |
| spójność transakcyjna migawki | heurystyka spokoju spełniona; **nie** jest dowodem transakcyjnym (§4) |
| autentyczność dowodów wobec podmiany jednocześnie danych i wzorca | poza zakresem (brak podpisu); kontrola dostępu do katalogów |

Nie deklaruję pokrycia V5 ani dowodu ścieżek porażki.

## 11. Pozostałe wymagania H1–H4

- **H1:** ścieżka sukcesu potwierdzona natywnie (publikacja, baza CR3, audyt PASS). Ścieżka porażki pozostaje dowodem hostowym.
  Do natywnego potwierdzenia wymaga osobnej autoryzacji wstrzykiwania porażek (poza tą fazą).
- **H2:** bramka granicy działa. Obraz natywny mieści się w limicie 0xE00000 z marginesem 413 696 B. Bez zmian limitu.
- **H3:** pula 8/8 bez powiększenia. Natywny rozruch zbudował tablice okna obrazu, a audyt potwierdził poprawne mapowania obrazu.
  Pozostaje utrzymywanie `static_assert` przy każdej zmianie granicy.
- **H4:** decyzja „całość albo nic” jest aktywna; liczniki 0. Pozostają:
  - **R-A1:** liczniki wywołujących (SHM, bufory grafiki) publikowane bez względu na wynik zwolnienia;
  - **R-B1:** `FizycznyZakresDoWirtualnego` nie sprawdza publikacji;
  - natywny dowód zatrzymania (NOT RUN).

## 12. Plan regresji diagnostycznej (port nakładki V5 na BOOT-SAFE) — tylko plan

1. **Tożsamość.** Nowa nakładka `diag-v6-bs` z własnym manifestem instrumentacji, nowym `instrumentacja_sha256` i świeżymi
   artefaktami (ELF/stripped/ISO/układ). Stara nakładka V5 (`.brb-build/6s5a-kvm3-v5/diag-v5`, łatki r4/r5) pozostaje
   nietknięta i jest tylko źródłem portu. Bazą jest commit 46e8fc8 (lub późniejszy zaakceptowany).
2. **Margines (krytyczne).** V5 diag miał `__kernel_end` 0xDFC000 przy bazie produkcyjnej 0xD99000, czyli przyrost nakładki
   ≈ 0x63000 (405 504 B). Na BOOT-SAFE (0xD9B000) prognoza liniowa daje ≈ 0xDFE000, a **margines ≈ 8 KiB**. Limitu
   (0xE00000) ani puli (8) nie podnosimy. Plan:
   - pomiar rzeczywisty bramką po zbudowaniu (prognoza nie jest dowodem);
   - jeśli bramka odrzuci: przeniesienie kolejnych dużych statycznych buforów nakładki poza obraz (wzorzec deskryptora i magazynu HHDM z V4/V5) zamiast zmian limitu;
   - przegląd PT dla nowego `__kernel_end` (maks. 8);
   - przegląd stosu (maks. ramka).
3. **Zgodność z kontraktem wyniku zwolnienia.**
   - Rekordy magazynu i retencji V5 zakładały void `ZwolnijRamke`. Port musi rejestrować `WynikZwolnieniaRamki`
     (w tym `ZATRZYMANA_BEZ_SANITYZACJI` i odmowy) i nie liczyć zatrzymania jako zwolnienia.
   - Zatrzymanie diagnostyczne V5 (`diag6s5ar5_zatrzymanie_diagnostyczne`) musi współistnieć z fail-closed `InicjalizujVMM`:
     magazyn inicjalizowany po publikacji HHDM, porażka VMM = `zatrzymaj_start_pamieci` bez magazynu.
   - Kolejność publikacji (`publikuj_hhdm_pmm` ostatnia) nie może zostać naruszona przez uzbrojenie magazynu.
4. **Zachowane scenariusze:** cykl SHM i F1/F2 fail-stop, IST, model 4+k (z wyjaśnieniem PML4[320] po
   `PERF mapowanie-jadra`), stres klonowania/niszczenia, cykl kodu zapieczętowanego, cykl procesu, W10/W11, IRQ-OFF,
   wydajność. Kontrakt v2 z planem śledzenia jak w V5 (PELNY×11 + TYLKO_STAN).
5. **Nowe przypadki zgodne z BOOT-SAFE:** etapy porażki VMM (po osobnej autoryzacji wstrzyknięć) i liczniki
   `g_zatrzymane_*` w każdym punkcie migawki.
6. **Kolejność:** testy hosta (mutanty `mutanty_kvm3v5` → nowy zestaw) → bramka, PT, stos → próba na sucho → jedna sesja
   KVM (osobna autoryzacja) → audyty offline.

## 13. Plan `test-virtio-pci` w limitach — tylko plan (nie wykonywano)

Stan (raport BOOT-SAFE §7): kompilacja w jednym wywołaniu `g++` (13 plików z ASan+UBSan) i sam test
(`rx_malformed_packets`) przekraczają 768 MiB. Ścieżka PMM jest martwa, bo `g_use_pmm_dma` nigdy nie jest ustawiane.

1. **Kompilacja rozbita na jednostki** (`-c` per plik do `.virtiotest/obj/`, `-j1`, g++-13, te same flagi
   `-fsanitize=address,undefined`, `-O1 -g`), potem osobne linkowanie. Każdy krok pod uruchamiaczem 768M/1G/swap 0.
   Pomiar szczytu per jednostka; flag sanitizerów nie wyłączamy.
2. **Wykonanie testu z ograniczeniem pamięci ASan w ramach budżetu**, bez wyłączania sanitizerów:
   - `ASAN_OPTIONS` z mniejszą kwarantanną (`quarantine_size_mb`) i `malloc_context_size`;
   - podział zestawu na przypadki (filtr argumentem, jeśli test go obsługuje; inaczej osobny plik wejściowy per grupa),
     tak by `rx_malformed_packets` szedł osobno;
   - limity uruchamiacza bez zmian.
3. **Rzeczywista ścieżka DMA przez PMM.**
   - Zmiana tylko po stronie testu: wariant uruchomienia ustawiający `g_use_pmm_dma = true` po `InicjalizujPMMZKontraktem`
     na syntetycznym kontrakcie (jak `test_r1a_pamiec_host`).
   - Weryfikacja przydziału/zwolnienia `DmaBuffer` przez `ZaalokujCiagleRamki` / `ZwolnijCiagleRamki` oraz wyniku
     `PmmZwolnijCiagleRamki` (w tym zatrzymania przy braku publikacji HHDM w hoście).
   - Licznik nieszczelności ramek po teście = 0.
4. Jeśli mimo podziału przypadek przekracza 1 GiB: raport BLOCKED z pomiarem szczytu. Limitów nie podnosimy.

## 14. Inwentarz dowodów (`.brb-build/6s5a-boot-safe-native/`)

- `wiazanie/` — wiązanie źródeł (HEAD vs `prod-src`, generowane, `granica_obrazu.ld`).
- `buduj_iso.sh`, `iso/` (ISO, stripped, BRB.CFG, manifest, mapa, inwentarz), `iso-budowa.log`.
- `iso-weryfikacja/` — wypakowane jądro, `efi.img`, BOOTX64.EFI, BRB.CFG, El Torito, `skroty.txt`, walidator.
- `uklad/` — układ produkcyjny (`29e899df…`) i log.
- `kontrakt/` — kontrakt `kontrakt-bsn-prod-1.json` (`87327a0c…`), manifest narzędzi (`f9a47aa0…`), próba na sucho; `zastapione-r1/`.
- `test-sesja-prod.log`, `regresje/`.
- `preflight-1-sesja.sh` / `preflight-1.log` (BLOCKED, przed QEMU), `preflight-tylko.sh` / `.log`, `sesja.sh` (`d72df280…`) / `sesja.log`.
- `preflight-*` — granica, nm, strings, środowisko, status.
- `ZUZYTA` (09:00:15).
- `sesja/bsn-prod-1/` — `polecenie.json`, `com1.log`, `qemu.log`, `sesja.json` (`35717dcc…`), punkt, migawka, `audyty-odroczone.json`, `kopia-narzedzi/`, prywatne OVMF_VARS.
- `analiza_com1.py`, `audyt_offline.sh`, `offline/` (analiza COM1, wynik audytu).
- `obciazenia/` — wszystkie obciążenia pod uruchamiaczem (`bsn-*`), w tym `bsn-prod-1.*` (autoryzacja, potwierdzenie, strażnik, podsumowanie).

## 15. Ustalenia

1. Jedna sesja produkcyjna KVM przez BRB: rozruch do pulpitu (13,2 s), publikacja VMM/HHDM, brak błędów krytycznych i wyjątków.
2. Niezależny audyt offline migawki po rozruchu: PASS (HHDM, W^X, translacje, własność PMM, aliasy, korzenie, IST, rezerwacje).
3. Liczniki zatrzymania PMM: 0. Ścieżki porażki: NOT RUN.
4. Przegląd A/B/C: brak materialnej wady. Ryzyka resztkowe R-A1 (liczniki wywołujących) i R-B1 (API konwersji bez bramki publikacji).
5. ISO zawiera historyczne składniki instalatora/GRUB — usuwanie GRUB niezakończone.

## 16. Pełny inwentarz zmienionych plików repozytorium

| Plik | Stan | Opis |
|---|---|---|
| `narzedzia/brb/sesja_prod_6s5a.py` | **nowy** (nieśledzony) | adapter jednej sesji produkcyjnej i migawki po rozruchu (`2e17fd9c…`) |
| `testy/test_sesja_prod_6s5a.py` | **nowy** (nieśledzony) | 24 testy hosta, w tym end-to-end na `fikstura_kvm3` (`63015d26…`) |
| `docs/brb/faza-6-s-5a-boot-safe-native.md` | **nowy** | ten raport |

Źródła jądra, sterowników, Makefile, linkera, Tarczy, PZB, instalatora i aktualizacji: **bez zmian**. Narzędzia historyczne
(`sesja_kvm3_6s5a.py`, `migawka_6s5a.py`, `audyt_tablic.py` itd.): **bez zmian**. Brak commitów, pushy i merge.

## 17. Prośba o akceptację

Proszę właściciela o:
1. akceptację wyniku natywnej sesji produkcyjnej (§6–§9) z jawnymi brakami (§10);
2. decyzję o włączeniu do repozytorium 3 nowych plików (§16);
3. decyzję w sprawie ryzyk R-A1 / R-B1 (przyszła faza) oraz planów §12 i §13 (każdy wymaga osobnej autoryzacji).

Faza 6-S.5a i ZT-12 pozostają otwarte do decyzji właściciela.
