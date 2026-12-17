# Faza 6-S.5a-GPU-NATIVE: jedyna autoryzowana sesja natywna kvm-gpu-1 (GPU1-R) i obowiązkowa akceptacja offline

Data: 2026-12-16. Gałąź: `feature/bootloader`.

**Wynik: ODRZUCONE (kod 1), decyzja `natywna: false`. AKCEPTACJA-NATYWNA nie została uzyskana.**

Jądro diagnostyczne GPU1-R **nie zostało uruchomione**. Program rozruchowy BRB przerwał fazę 4B błędem `BRB-E805 GOP / bufor ramki` (`EFI_UNSUPPORTED`). Nie powstała żadna z 7 obserwacji. G3 i G5 nie zostały zweryfikowane.

- **Autoryzacja `kvm-gpu-1` jest ZUŻYTA.** Znacznik `ZUZYTA.json` istnieje i nie był zmieniany.
- **Uruchomienia QEMU: 1** (KVM). Ponowień nie było i nie będzie bez nowej decyzji właściciela.
- **Bloker:** kontraktowy profil maszyny `-vga none -device virtio-gpu-pci` nie udostępnia programowi rozruchowemu GOP z liniowym buforem ramki, którego wymaga natywna ścieżka BRB. Szczegóły i klasyfikacja dowodu są w sekcji 6.

Oznaczenia rodzaju dowodu używane w raporcie:
- **[GOŚĆ]** – zapis gościa (COM1);
- **[QMP]** – odpowiedź QEMU;
- **[OFFLINE]** – niezależna weryfikacja na hoście;
- **[SYNT]** – dowód syntetyczny;
- **[WNIOSEK]** – wnioskowanie.

## 1. Tożsamość repozytorium, kontraktu i narzędzi [OFFLINE]

| Element | Wartość |
|---|---|
| HEAD = origin/feature/bootloader | `1194f58ba0dd881dc42a66b2725fb75343bbf535` (= `narzedzia_commit` kontraktu); drzewo czyste przed sesją i po niej |
| Baza produkcyjna | `a2423e4214c5eaebc78a21d4fd5f57825a001838`; różnica `a2423e4..HEAD` wyłącznie w `narzedzia/`, `testy/`, `docs/` |
| Kontrakt końcowy | plik `4d483d946634cd5a5614d0af0e95124d1a293278b9f05bcf9fe3b6ee4d1c7802`, kanoniczny `d270c56750a6c344023c4c9a901411ecf0c4de7de962ed48c4bc83992ca75e49`, ZATWIERDZONY |
| Polityka | `POLITYKA_GPU_NATYWNA_6S5A_v3`, moduł `gpu_natywne_6s5a.py` `34c3915d793995fa831081b23cf50dbad7418f647aef2b8d1dde62f7ab230489` |
| Adapter | `gpu-adapter-1`, `sesja_gpu_6s5a.py` `1fe5fca48a949b04bd6ff78ae5d0b0c4ede8a16c9433f741ceb1bc2dfb86122c` (zapis dossier) |
| Manifest narzędzi | 25 plików = bloby `1194f58` (preflight `sprawdz`, `uruchom` i `akceptuj`) |
| Inwentarz wykonania | `c7ccad4080bc295ad91efd1b33134e91a12898652984cf527a764264efb84e54`, 104/104 zgodne przed sesją (brama) i po niej (`po-sesji-1`) |
| Rekord | wersja 2, 19016 B, zdarzenie 96 B (kontrakt, układ, ELF; bez danych natywnych, bo jądro nie wystartowało) |

**Artefakty GPU1-R**, niezmienione i nieprzebudowane (`dowody.json` adaptera oraz krok 4 procedury):

| Artefakt | SHA-256 |
|---|---|
| ELF | `58519fb8b733ea507128383351d69065a99455cd0fefe14bf1eac6d590d8ff0b` |
| stripped | `460cc88a06d49db2d79f340fe4a55efad118699593f285a2e59a77920a1dc7a2` |
| ISO (adapter: `iso_po: NIEZMIENIONE`) | `9adf37931b816dfea7703a76942f1894674e4b7c5a00a9f6b34f918e1b6be69e` |
| układ | `d699040e7660b666be3b082eede095618d111c41323ce1a62b05aec66d698051` |
| BRB EFI | `6aaf8dd2…` |

## 2. Autoryzacja właściciela [OFFLINE]

- Plik `.brb-build/6s5a-gpu-native-1/procedura/ZATWIERDZENIE-WLASCICIELA.txt` utworzył właściciel o 05:19; nie był modyfikowany.
- Ma 138 B, SHA-256 `4f2a01d02a19a60a5d65861bae7e24cac59785d520534c2065db8d72631abaea`.
- Zawiera dokładnie trzy wiersze z końcem LF i bez spacji (sprawdzone w `od -c`):
  ```
  ZATWIERDZAM INWENTARZ c7ccad4080bc295ad91efd1b33134e91a12898652984cf527a764264efb84e54
  SESJA kvm-gpu-1
  AUTORYZUJE JEDNA SESJE NATYWNA KVM
  ```
- Brama `brama_zatwierdzenia_gpu.py` zwróciła `{"kod": 0, "zatwierdzenie": "ZATWIERDZONE", …, "wpisy": 104}` w samodzielnym sprawdzeniu oraz w krokach 0 trybów `uruchom` i `akceptuj`.

## 3. Preflight [OFFLINE]

`bash .brb-build/6s5a-gpu-native-1/procedura/preflight-i-sesja.sh sprawdz` (05:35:24–05:35:29) dał **PREFLIGHT PASS**, kod 0. Wszystkie kroki 0–5 przeszły:
- inwentarz 104;
- repozytorium;
- przestrzeń nazw: brak `ZUZYTA.json`, `sesja/`, `obciazenia/`, `wyniki/`;
- kontrakt, polityka v3, adapter, manifest 25, próba na sucho 10/ZGODNA;
- profil;
- artefakty, okno 0x1ba640, granica 0xddb000 / 151552 B, PT 8;
- QEMU 10.2.1, KVM, brak innych obciążeń;
- zasoby: load1 0,38, dysk 370934 MiB, MemAvailable 5262 MiB (wymagane ≥ 4096).

Tryb `uruchom` (05:35:44) powtórzył wszystkie bramki z rzeczywistym zatwierdzeniem. Wynik PASS, MemAvailable 5272 MiB tuż przed zapisem `ZUZYTA.json`.

## 4. Wykonanie natywne

**`ZUZYTA.json`** zapisany o 05:35:49 z `noclobber`, przed startem obciążenia. SHA-256 `6000c79a2e88b67f5afcd90a8cf8c824b5e3c5cee8f96f81ea8ddf3e18864ff3`. Zawartość:
```
{"sesja": "kvm-gpu-1", "nonce": "a77f1ea959ceb965815186003596d7a0", "kontrakt_sha256": "d270c567…", "inwentarz_wykonania_sha256": "c7ccad40…", "start": "2026-12-16T05:35:49+01:00", "mem_available_mib": 5272, "ponowien": 0}
```

**Uruchomienie** przez `uruchom_obciazenie.py --id kvm-gpu-1 --qemu --memory-high 2816M --memory-max 3G --swap-max 256M --cpu-quota 300% --limit 400` pod `timeout 420`. Uruchamiacz, strażnik zasobów i wyłączność działały bez zmian:

| Element | Wartość |
|---|---|
| Liczba uruchomień QEMU | **1** (`polecenie.json`; [QMP] `query-kvm`: `enabled: true, present: true`; `query-version` 10.2.1, „Debian 1:10.2.1+ds-1ubuntu3.3”) |
| Faktyczne argumenty (`polecenie.json` `1fd20bc0…`) | zgodne z profilem: `-machine pc,hpet=on -cpu max -accel kvm -m 2G -smp 1 -nodefaults -no-user-config -vga none -device virtio-gpu-pci`, HDA, `-netdev user,restrict=on` + e1000, pflash CODE tylko do odczytu, prywatne VARS, cdrom `readonly=on`, `-boot strict=on`, jeden `-serial file:`, `-qmp unix:`, `-display none`; bez gdbstub i TCG |
| Koniec adaptera | `BUDZET-LUB-NIEKOMPLETNE`, `qemu_kod 0`, czas 280,1 s, `obserwacje: []`, kod wyjścia **2** |
| Uruchamiacz | `ZAKONCZONE`, kod 2, czas 281,7 s; scope `brb-obc-kvm-gpu-1.scope` |
| Strażnik | wynik **OK**: min MemAvailable 5125 MiB, PSI 0,0, szczyt scope 179,7 MiB, swap obciążenia 0 MiB, `oom` / `oom_kill` 0, brak znacznika interwencji |
| `qemu.log` | pusty (0 B) |

## 5. Przebieg rozruchu [GOŚĆ] (COM1 `19b05941…`, 31751 B)

1. OVMF (`BdsDxe`) uruchomił `Boot0002 "UEFI QEMU DVD-ROM"` z ISO GPU1-R.
2. BRB: etap 1 (UEFI 2.70) → etap 2 (`BRB.CFG` poprawny, 17 modułów) → wybór wpisu „Uruchom Bursztyn OS” (limit czasu menu) → odczyt jądra 9646160 B → etap 3 (ELF poprawny, wejście 64-bit 0x11984A, plan ładowania) → etap R2 (obraz zweryfikowany bajt po bajcie, tablice przejścia nieaktywne).
3. Faza 4B: wszystkie 17 modułów załadowane z odciskami FNV-1a, po czym:
   ```
   [BRB] blad fazy 4B: BRB-E805 GOP / bufor ramki
   [BRB] R2: zasoby zwolnione=28 wlasne_po=0 bledy_sprzatania=0
   [BRB] blad fazy R2: BRB-E617 faza 4B zakonczona bledem (zasoby wycofane) status=0x8000000000000003
   Jadro nie zostalo uruchomione.
   ```
4. Po 60 s oczekiwania na klawisz BRB wrócił do firmware (`EFI_UNSUPPORTED`). `BdsDxe: failed to start Boot0002 … Unsupported`.
5. Firmware uruchomił ten sam wpis drugi raz. To ponowienie wykonał OVMF wewnątrz jedynego procesu QEMU, a nie procedura. Wynik był identyczny: `BRB-E805`, 28 zasobów zwolnionych, „Jadro nie zostalo uruchomione”. Na koniec `BdsDxe: No bootable option or device was found`.
6. Adapter czekał na znaczniki `[6S5A-G]` do wyczerpania budżetu, po czym zakończył QEMU (kod 0).

COM1 nie zawiera ani jednego znacznika jądra (`[6S5A-G]`, `SONDA virtio_gpu=1`, `[KERNEL-PANIC]`). BRB poprawnie wycofał wszystkie zasoby: `wlasne_po=0`, `bledy_sprzatania=0`.

## 6. Bloker: profil `-vga none -device virtio-gpu-pci` a wymaganie GOP z liniowym buforem ramki

**[OFFLINE] Kod BRB w commicie 1194f58** (`rozruch/brb/uefi/faza_4b.cpp`, funkcja `grafika`; `rozruch/brb/wspolne/grafika_tryb.cpp`):
- **Brak uchwytów GOP** kończy się statusem z `LocateHandleBuffer`, czyli `EFI_NOT_FOUND`.
- **Status `EFI_UNSUPPORTED`** (0x8000000000000003, zarejestrowany w COM1) powstaje wyłącznie, gdy:
  - (a) uchwyt GOP istnieje, ale żaden tryb nie przechodzi `wybierz_tryb`, bo `format_zgodny` odrzuca `PixelBltOnly` („brak bufora ramki”), `PixelRedGreenBlueReserved8BitPerColor`, niezgodne maski lub wymiary; albo
  - (b) `waliduj_framebuffer` odrzuca wybrany tryb (adres lub rozmiar bufora).
- Ścieżki „brak protokołu” z `EFI_UNSUPPORTED` dotyczą braku wskaźników usług rozruchowych, a te istnieją, bo wcześniejsze etapy z nich korzystały.
- Wniosek z kodu: w gościu był co najmniej jeden GOP i BRB odrzucił go jako niezdolny do natywnego przekazania bufora ramki.
- `blad_grafiki` (szczegółowy podpowód) nie jest wypisywany do COM1, więc rozstrzygnięcie między (a) i (b) nie jest dostępne w dowodach.

**[OFFLINE] Porównanie z wcześniejszymi sesjami natywnymi.**
- Wszystkie wcześniejsze sesje (`sesja_6s4.py`, `sesja_6s5a.py`, V6, F-H1, F-DMA, F-H4) używały `-vga std -global VGA.vgamem_mb=64`.
- V6-OBS-R w COM1: `[BRB] 4B GOP: tryb 10 1280x720 pitch=5120 format=BGRX(XRGB8888) FB=0x0000000080000000 …`.
- Adapter GPU (`sesja_gpu_6s5a.py:16`) zmienił profil na `-vga none -device virtio-gpu-pci`. Ten profil nie przeszedł wcześniej natywnego rozruchu BRB: wszystkie dotychczasowe walidacje adaptera były próbami na sucho lub dowodami syntetycznymi.

**[WNIOSEK] Najbardziej prawdopodobna przyczyna:**
- Przy `-nodefaults -vga none` jedynym urządzeniem wyświetlania jest `virtio-gpu-pci`.
- Sterownik OVMF dla VirtIO-GPU (VirtioGpuDxe) udostępnia GOP wyłącznie w trybie `PixelBltOnly`, bez liniowego bufora ramki (`FrameBufferBase` 0).
- BRB celowo i fail-closed odrzuca taki GOP (wariant (a)), bo jądro wymaga bezpośredniego bufora ramki przekazanego w informacjach rozruchowych.
- To wnioskowanie opiera się na znanym zachowaniu OVMF i kodzie BRB. Nie zostało potwierdzone w tej sesji: QMP nie rejestrował trybów GOP, a ponowne uruchomienie jest niedozwolone.

**Klasyfikacja:**
- To defekt projektu kontraktu i profilu maszyny w zatwierdzonych narzędziach: profil adaptera `gpu-adapter-1` i jego wymaganie „brak VGA”. Profil jest niezgodny z natywną ścieżką rozruchu BRB.
- Nie jest to defekt GPU1-R, polityki v3 ani procedury: polityka poprawnie odmówiła akceptacji.
- Nie jest to również wynik dotyczący sterownika VirtIO-GPU jądra, bo jądro w ogóle nie zostało uruchomione.

**Możliwe kierunki** (nie są wdrożone ani przetestowane; każdy wymaga osobnej decyzji właściciela, nowego kontraktu i nowej autoryzacji):
1. **Urządzenie VirtIO-GPU z liniowym GOP:** profil `-device virtio-vga`, czyli VirtIO-GPU z kompatybilnym BAR VGA. Historyczne `diag_grub_ovmf.py` stosowało `virtio-vga,disable-legacy=on`. Wymaga to rewizji wymagania polityki v3 „brak kontrolera klasy 0x03xx innego niż VirtIO-GPU”: trzeba rozważyć, czy `virtio-vga` (według mojej wiedzy klasa PCI 0x0300; do weryfikacji offline bez uruchamiania) spełnia intencję „brak VGA fallback”.
2. **Drugi, niezależny kontroler z liniowym GOP dla BRB:** narusza obecne wymaganie „brak innego kontrolera grafiki”, więc wymagałby zmiany polityki.
3. **Obsługa `PixelBltOnly` w BRB lub jądrze:** zmiana produkcyjna poza zakresem 6-S.5a-GPU-NATIVE.

Nie wybieram żadnego z nich. Decyzja należy do właściciela.

## 7. Obserwacje, kontekst, G3, G5, PMM: brak danych natywnych

| Wymaganie dyrektywy | Stan |
|---|---|
| Tożsamość urządzenia VirtIO-GPU (surowe `query-pci`) | **brak**: adapter nie wykonał obserwacji; tylko [QMP] `query-version` i `query-kvm` w `sesja.json` |
| 7 obserwacji 00 G0-init … 06 G5R-reinit | **0 / 7** |
| Ścieżka kontekstu A/B, 512 B stosu, niezależna translacja stron stosu | **brak**; żadnego wyniku kontekstu nie wymyślono |
| G3 (DETACH, `used_len`, długość deskryptora, typ odpowiedzi, `FLAG_FENCE`, `fence_id`, zwolnienie backingu, PMM) | **niezweryfikowane** (`obowiazkowe.G3: null`) |
| G5 (żądanie resetu, odczyt statusu sterujący decyzją, wartość potwierdzająca, zwolnienia, PMM, status QMP) | **niezweryfikowane** (`obowiazkowe.G5: null`) |
| Bitmapy PMM, przejścia własności backingu, zasoby scanout / kursor / kolejki | **brak** |
| Rekord diagnostyczny v2 (19016 B) | **brak** (brak migawek pamięci) |

Brak tych danych nie jest sukcesem ani porażką sterownika. Sterownik GPU jądra nie został wykonany.

## 8. Akceptacja offline [OFFLINE]

`bash .brb-build/6s5a-gpu-native-1/procedura/preflight-i-sesja.sh akceptuj` (05:41:34–05:41:42). Bramki 0–5 dały PASS, MemAvailable 5282 MiB. Sekwencja:

| Krok | Plik | Wynik |
|---|---|---|
| 7A | `wyniki/dowody-kvm-gpu-1.sha256` | `bcf05261f8105ae306647af1a6dc3bac0e22110e7502dae1e87622334fd86fc2`, 6 plików dossier; zapisany przed decyzją i niezmieniony |
| 7B | `gpu_natywne_6s5a.py decyduj --tryb natywny` pod uruchamiaczem `kvm-gpu-1-akceptacja` (768M / 1G / swap 0; strażnik OK) → `wyniki/decyzja-kvm-gpu-1.json` | `9caedce3b3ba485f9b18e69437970fb7cfedbc84ca124120886ce16603ba2683` |
| 7C | `wyniki/dowody-koncowe-kvm-gpu-1.sha256` | `3bd5fcd94902b17404d9776c59bb8b278a68425699879969d7242f1a2b5f33c9`, 33 pliki przestrzeni (bez siebie) |

Kod procedury: **1**.

**Decyzja polityki v3:** `ODRZUCONE`, kod 1, `natywna: false`, `blokady: []`, `obowiazkowe: {G3: null, G5: null}`.

- **Odrzucenie:** `wykonanie: obciazenie (adapter) zakonczone kodem 0`. Tekst nazywa warunek wymagany przez politykę; rzeczywisty kod adaptera i uruchamiacza wynosił 2.
- **Braki:**
  - znacznik COM1 `[6S5A-G] SONDA virtio_gpu=1`;
  - obserwacje zgodne z 7 punktami kontraktu (otrzymano `[]`);
  - zakończenie sesji przez adapter po komplecie obserwacji.
- **Spełnione** (23):
  - dossier natywne;
  - scenariusz GPU1 i sesja kontraktu;
  - ELF i układ zgodne z kontraktem;
  - COM1 bez znaczników porażki;
  - wiązanie wykonania: nonce w dossier, ZUZYTA = sesja / nonce / kontrakt / inwentarz, inwentarz wiąże kontrakt, zatwierdzenie właściciela;
  - limity uruchamiacza 2816M / 3G / 256M;
  - strażnik OK bez OOM i bez interwencji;
  - kompletny inwentarz dossier (6 plików).

Warunki polityki (8) i cele (12) nie są spełnione w części obserwacyjnej, bo brak obserwacji. Wyniku ODRZUCONE nie interpretuję jako sukcesu. Nie powtarzam wykonania natywnego, żeby rozwiązać problem akceptacji.

## 9. Integralność dowodów [OFFLINE] (strumieniowo, `posix_fadvise(DONTNEED)`, pod uruchamiaczem)

`po-sesji-1` dał wynik OK:
- inwentarz wykonania 104/104 (skrót `c7ccad40…`);
- inwentarz finalizacji kontraktu `2d56ef5da488ba80a1e0775c9ed8f1070c36bef47b9df944c399b496b569dd95`: 382/382;
- 7A 6/6, 7C 33/33;
- zatwierdzenie i `ZUZYTA.json` jak w sekcjach 2 i 4.

`historia-po-1` (zachowany `weryfikuj_baze_i_artefakty.py`, bez zmian) dał WYNIK OK: 60 kontroli, 0 błędów. Wpisy REPO sprawdzono względem oryginalnych blobów.

| Inwentarz | Prefiks skrótu | Sprawdzone / wpisy |
|---|---|---|
| GPU-NATIVE-FINAL | `08890ed2f5e02017504121f8e15a0fc191ec8df5a9827af716d7fc6cb3f588d9` | 4724/4724 |
| GPU-MODESET-R | `6fa8a566` | 3418/3418 |
| GPU-DESKTOP-OWN-R | `c9cfabd6` | 9307/9307 |
| GPU-NATIVE-ADAPTER | `bf8abc8f` | 794/794 |
| GPU-NATIVE-PREP | `74a61356` | 192/192 |
| LOADER-OWN-FIX (2 udokumentowane niestabilne wpisy zachowane) | `34058670` | 200/202 |
| LOADER-OWN-R, -FINAL, -REAPER | — | zgodne |
| V6-OBS-R natywna | `fabaa050` | 507/507 |
| historyczne V6 | `91c78e9a` | 19957/19957 |
| F-H1 | — | 40 |
| F-DMA-1 | — | 53 |
| F-DMA-2 | — | 103 |
| F-H4 | — | 110 |

Pozostałe wyniki tego przebiegu:
- artefakty produkcyjne GMR `9ce5a26a` / `e6f00d15` i GPU1-R zgodne;
- analiza kontekstu GPU1-R powtórzona daje wynik identyczny z przyjętym;
- historyczne GPU1 zachowane.

Żadnego inwentarza ani decyzji historycznej nie regenerowano.

## 10. Inwentarze dowodów tego etapu

**Przestrzeń `.brb-build/6s5a-gpu-native-1/`** (wszystko zachowane, nic nie usunięte):
- `procedura/` (4 pliki, w tym zatwierdzenie);
- `ZUZYTA.json`;
- `sesja/kvm-gpu-1/`: `OVMF_VARS_4M.prywatna.fd` `c258aa80…`, `com1.log` `19b05941…`, `dowody.json` `92286db1…`, `polecenie.json` `1fd20bc0…`, `qemu.log` (pusty), `sesja.json` `cc21d67f…`;
- `obciazenia/` (zapisy uruchamiacza i strażnika sesji);
- `wyniki/` (7A, decyzja, 7C, zapisy uruchamiacza akceptacji).

**Katalog pomocniczy `.brb-build/6s5a-gpu-native-wykonanie/`.** Leży poza przestrzenią, bo procedura przed `uruchom` dopuszcza w przestrzeni wyłącznie `procedura/`. Zawiera:
- `konsola/01-sprawdz.txt`, `02-brama.txt`, `03-uruchom.txt`, `04-akceptuj.txt` (pełne wyjścia procedury);
- `weryfikuj_po_sesji.py`, `po-sesji-1/`, `historia-po-1/`, `historia-po-1.obc/`;
- `inwentarz-etapu.sha256`: powstaje po tym raporcie, obejmuje raport, a jego skrót jest podany w odpowiedzi dla właściciela.

## 11. Zmienione pliki

- **Repozytorium:** jedyny nowy plik to ten raport `docs/brb/faza-6-s-5a-gpu-native.md` (nieśledzony). Brak zmian w źródłach produkcyjnych i zatwierdzonych narzędziach. Brak commitu, pusha i merge.
- **Nowe pliki poza repozytorium:** przestrzeń `.brb-build/6s5a-gpu-native-1/` (`ZUZYTA.json`, `sesja/`, `obciazenia/`, `wyniki/`, utworzone przez zatwierdzoną procedurę) oraz `.brb-build/6s5a-gpu-native-wykonanie/` (sekcja 10).
- **Niezmienione:** `procedura/` (inwentarz, procedura, brama, zatwierdzenie właściciela), artefakty GPU1-R, kontrakt, inwentarze historyczne.

## 12. Ograniczenia i stan otwarty

1. Pozytywny scenariusz GPU1-R jest zaplanowany tak, że wykonuje się, zanim grafika pulpitu pożycza backing GPU. Nawet udana sesja nie walidowałaby ścieżek awaryjnych pulpitu tylko dlatego, że artefakt zawiera poprawione źródła produkcyjne. W tej sesji jądro nie wystartowało, więc nie ma żadnego wyniku dotyczącego pulpitu ani sterownika.
2. Podpowód `blad_grafiki` nie jest logowany. Przyczyna BltOnly jest wnioskowaniem (sekcja 6).
3. **G4 pozostaje otwarte. W11 pozostaje PARTIAL.** Sesje f1–f4 nie są przygotowane ani wykonane. Fazy 6-S.5a i ZT-12 nie są zamknięte. 6-S.5b, W-2 i Multiboot2 są poza zakresem.
4. Wyniki dotyczą wyłącznie QEMU/KVM. Nie dowodzą izolacji IOMMU ani braku DMA na rzeczywistym sprzęcie.
5. Autoryzacja `kvm-gpu-1` jest zużyta. Każda kolejna sesja wymaga nowej decyzji właściciela, nowego kontraktu (zmiana profilu lub polityki), nowego inwentarza, nowego zatwierdzenia i nowej nazwy sesji. `ZUZYTA.json` pozostaje niezmieniony.
