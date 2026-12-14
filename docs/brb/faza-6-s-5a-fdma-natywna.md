# Faza 6-S.5a — F-DMA: natywna sesja ścieżki awaryjnej `fail-FDMA-1`

**Wynik procedury: `DECYZJA-POLITYKI`, kod 1, `akceptacja_procedury: false`. Decyzja polityki: `ODRZUCONE`: 62/68 warunków spełnionych, 6 odrzuceń, 0 braków. Konflikty proceduralne: brak.**

**Uruchomienia QEMU: 1** (KVM; TCG nie użyto). **Autoryzacja `fail-FDMA-1` została ZUŻYTA.** Nie było ponowień. F-H4 nie był wykonywany, F-H1 nie był powtarzany.

Wynik oficjalny to **ODRZUCONE** i ten raport go nie zmienia. W §7 jest analiza przyczyn, wykonana offline wyłącznie na zachowanych dowodach. Wskazuje ona, że wszystkie 6 odrzuceń wynika z dwóch wad narzędzi oceny (polityka i adapter), a nie z zachowania jądra. To jest **wniosek do oceny przez właściciela, nie akceptacja**: niczego nie reinterpretowano i niczego nie generowano ponownie.

Oznaczenia:
- **[N]** — dowód natywny z tej sesji;
- **[I]** — zachowanie instrumentacji diagnostycznej;
- **[S]** — dowód syntetyczny lub wcześniejszy hosta;
- **[W]** — wnioskowanie.

## 1. Tożsamość repozytorium, narzędzi, artefaktów i kontraktów

| | |
|---|---|
| gałąź | `feature/bootloader` |
| commit narzędzi | `182740efb6793dbc0a5f60627fed0647fec6fcee` == `origin/feature/bootloader` (po `git fetch`, przed sesją i po niej) |
| źródło produkcyjne artefaktu | `48f0f8d114ad8d83c3ef358d864937f36e7d2111` (`git diff … -- jadro sterowniki Makefile` puste) |
| drzewo | 0 zmian śledzonych przed sesją i po niej; jedyny plik nieśledzony przed sesją: `docs/brb/faza-6-s-5a-fh1-natywna.md` |
| `awaryjne_6s5a.py` | `2500b386f58e81d187010fb0a14a9191415b96b9e23f46c79d07f9262ce052ca` |
| adapter `sesja_awaryjna_6s5a.py` | `98021e1858e0b6d31955903fc21f1b3dd6e63ca502c4e8b1c28f0bffa0133898` |
| preflight v3.2 | `f05e95a5ab8c2ab738c51318b16d90cbe00b06faa6ae802e9af85dafea89d4ba` |
| manifest narzędzi | plik `f1523efefd334e3fd0e7aa4e78477a1955644aa2e8bf154c8ea060229c1f731e`, kanoniczny `6ba8eddb008426d92ddcd7e4b89dc655afdf8f0c79c76d7c4d10069c554ca6eb`; 22 wpisy == bloby w HEAD |
| ELF diagnostyczny | `780ebd4a9be7be22123840c8ec4115f04c0d9e6e573d8c20706578ebe2b94c02` |
| stripped | `2748138c39981b4addb87700a8b4c53a2f2c404cde1056a24b4f20f5982dd04a` |
| ISO | `57cfa9c2d636be830dd2a626f1bac6341cd0f9ba1e0204a2829b8e8be6e9781c` |
| EFI BRB | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` |
| układ: plik / kanoniczny | `38543cf4d6f40ab55ffb2c6a1338a084b01baa71193405d094d2a8b508a914a2` / `6eda22c2229e1344cbae759fafb8597bdd73ed3b3da032f9d75da7035c249d10` |
| instrumentacja | `a2fd39fc3552ab0871149f85d923a2dc9752abd27800e4dee6721f22b59128f9` |
| kontrakt tożsamości | `13aa32f450988fe9a8c2d640fdfdf66a5bfeff6fe9742d476340a4aa086f8510` (bajtowo == `kontrakty-0953255`) |
| kontrakt awaryjny | plik `7fb6905885a4fea076e7a05434bf0b78decbffc9037eff6f0c3ba3f8a08204ea`, kanoniczny `7d46e0ad138a881c91065aa5977843c67b9b00d74fa91dc28c3448623a02add3`; scenariusz FDMA, kod 7, sesja `fail-FDMA-1`, walidacja 0 błędów |
| zatwierdzony inwentarz | `kontrakty-182740e/oczekiwane-FDMA.sha256` = `add64c57708ae92400ac556d6276512486605553856cf89795f91ab3210913b9`, 32 wpisy, `sha256sum -c --strict` OK |

Raport F-H1 nie wymagał archiwizacji. Bramka czystości v3.2 używa `git status --porcelain --untracked-files=no`, więc plik nieśledzony jej nie narusza. Raport pozostał w `docs/brb/faza-6-s-5a-fh1-natywna.md` (sha `1ab0b8636468341b22843fcf31732cb58c44c9a06820d56d40a46315acf6bafb`, bez zmian).

## 2. Preflight

Log: `natywne/wyniki/preflight-FDMA-sprawdz-1.log`, kod 0. MemAvailable przed preflight: 5363 MiB.

```
PASS: repozytorium 182740efb6793dbc0a5f60627fed0647fec6fcee == origin, czyste
PASS: kontrakty FDMA zgodne, uklad bez brakow, manifest narzedzi zgodny z dyskiem
PASS: dossier sesji: .brb-build/6s5a-fail/sesja-FDMA/fail-FDMA-1
PASS: granica obrazu, pula PT 8
qemu-system-x86_64 -machine pc,hpet=on -cpu max -accel kvm -m 2G -smp 1 -nodefaults -no-user-config -vga std -global VGA.vgamem_mb=64 -audiodev none,id=snd -device intel-hda -device hda-output,audiodev=snd -netdev user,id=n1,restrict=on -device e1000,netdev=n1 -object rng-builtin,id=rng0 -device virtio-rng-pci,rng=rng0 -drive if=pflash,format=raw,unit=0,readonly=on,file=/k -drive if=pflash,format=raw,unit=1,file=/z -drive if=none,id=cd0,media=cdrom,readonly=on,format=raw,file=/i.iso -device ide-cd,drive=cd0,bootindex=1 -boot strict=on -serial file:/c -qmp unix:/s,server=on,wait=off -display none
PASS: ISO i profil QEMU (FDMA)
PASS: host gotowy, MemAvailable 5316 MiB
PREFLIGHT PASS FDMA (bez QEMU)
```

- **Profil F-DMA** (inny niż F-H1):
  - `-object rng-builtin,id=rng0 -device virtio-rng-pci,rng=rng0`;
  - brak `virtio-blk`, NVMe i AHCI oraz zapisywalnych dysków; CD i OVMF_CODE tylko do odczytu;
  - KVM, 2G, 1 vCPU, VGA std, jeden `-serial` (bez COM2).
- Bramka hosta sprawdza tylko `.brb-build/6s5a-fail/sesja-FDMA`. Zakończone dossier F-H1 (`sesja-FH1/`) nie przeszkadzało i nie zostało ruszone.
- Próba na sucho: kod 10, werdykt `ZGODNA`.

## 3. Wykonanie

`bash .brb-build/6s5a-fail-prep/natywne/preflight-i-sesja-f.sh FDMA uruchom`. Log: `natywne/wyniki/sesja-fail-FDMA-1.log`.

```
PASS: host gotowy, MemAvailable 5311 MiB
START FDMA 2026-12-13T23:54:32+01:00 MemAvailable 5311 MiB
OBCIAZENIE fail-FDMA: ZAKONCZONE (kod 0)
SESJA KONIEC 2026-12-13T23:55:14+01:00 kod=0 (bez ponowien; kod sesji NIE jest akceptacja)
{"decyzja": "ODRZUCONE", "kod": 1, "utrwalona": true}
PROCEDURA FDMA: DECYZJA-POLITYKI kod=1
```

| | |
|---|---|
| uruchomienia QEMU | 1; `query-kvm` = `{"enabled": true, "present": true}` |
| adapter | `ZAKONCZONO-PO-OBSERWACJACH`, `qemu_kod` 0, 38,9 s (budżet 300 s), ISO `NIEZMIENIONE` |
| uruchamiacz | kod **0**, 40,3 s wewnątrz, 41 s całość (limit 400 s, `timeout 420`) |
| limity | MemoryHigh 2816M, MemoryMax 3G, MemorySwapMax 256M (zapis); CPUQuota 300% przez `systemd-run -p` [W: z kodu, zapis nie zawiera pola] |
| MemAvailable | 5311 (skrypt), 5315 (uruchamiacz), 5289 (adapter); minimum w trakcie 4986; po sesji 5364 MiB |
| zużycie | szczyt scope 356,1 MiB, swap 0, zdarzenia `high`, `max`, `oom` = 0 |
| strażnik | `wynik: OK`, alarmy 0, PSI 0,0 |
| wyłączność, systemd-oomd, swap, page cache | zachowane i nie zmieniane; nie zatrzymano żadnego obcego procesu |

## 4. Obserwacje natywne [N]

### 4.1 Urządzenie i COM1

`com1.log`: 27480 B, sha `5487c675…`.

```
[VIRTIO-RNG] Device initialized successfully (queue 0, DRIVER_OK)
[6S5A-F] FDMA URZADZENIE bdf=0x0000000000000500 status=0x000000000000000f rng_pa=0x0000000002571000 vq_pa=0x0000000002570000
[6S5A-F] PUNKT FDMA-K0-przed OKNO ms=4000
[VIRTIO-RNG] ERROR: device reset timed out (status != 0)
[VIRTIO-RNG] CRITICAL: DMA buffer quarantined due to unconfirmed device reset
[6S5A-F] FDMA RESET wynik=0 zadania=1 maskowane=5723 zwolnij=0 terminalny=1 zaparkowane=1 pmm_wejscia=0
[6S5A-F] PUNKT FDMA-K1-po-resecie OKNO ms=4000
[6S5A-F] PUNKT FDMA-K2-koniec OKNO ms=4000
[6S5A-F] SCENARIUSZ ZAKONCZONY
```

Urządzenie:
- Jedno urządzenie VirtIO (`g_virtio_device_count` = 1), `g_virtio_devices[0]` pod VA `0xcbaa00`.
- BDF `00:05.0` (`0x500`).
- Status przed resetem `0xf`, czyli ACKNOWLEDGE, DRIVER, FEATURES_OK i DRIVER_OK.
- `g_virtio_rng.dev` wskazuje dokładnie to urządzenie.
- Kolejka: `vq_va` `0x500000030`.

QEMU (`query`, informacyjnie, NIE dowodzi wyciszenia):
- K0: `ACKNOWLEDGE | DRIVER | FEATURES_OK | DRIVER_OK`;
- K1 i K2: `VIRTIO_CONFIG_S_FAILED`.

Brak `[KERNEL-PANIC]` i `KRYTYCZNY BLAD`. Dokładnie jedno `device reset timed out`.

### 4.2 Reset: rozróżnienie warstw

| warstwa | dowód |
|---|---|
| żądanie resetu przez produkcyjny transport [N] | `ZADANIA_RESETU` = 1; `ZAPISY_STATUSU` = 2; ostatni zapis statusu `0x80` (FAILED) |
| maskowanie potwierdzenia [I] | `ODCZYTY_MASKOWANE` = 5723 (`0x165b`). Instrumentacja przedstawiała sterownikowi odczyt statusu ≠ 0. |
| rzeczywiste zachowanie resetu w QEMU | **nieustalone niezależnie**. [W] Brak przesłanek, że emulowane urządzenie odmówiło resetu. Status FAILED po stronie QEMU w K1 i K2 odpowiada zapisowi `0x80` sterownika po porażce, a nie odmowie urządzenia. |
| reakcja sterownika produkcyjnego [N] | `WYNIK_RESETU` = 0 (reset nieudany), `has_error` 0→1, `initialized` 1→0, urządzenie oznaczone FAILED, kwarantanna (COM1) |

Nie twierdzę, że urządzenie fizycznie odmówiło resetu. Nie obserwowano złośliwych zapisów DMA. IOMMU nie było testowane.

### 4.3 Zasoby DMA w K0, K1 i K2

| | K0-przed | K1-po-resecie | K2-koniec |
|---|---|---|---|
| `dma_moze_byc_aktywne` | 1 | **1** | 1 |
| `dma_terminalny` | 0 | 1 | 1 |
| liczba zaparkowanych | 0 | 1 | 1 |
| park[0] | PUSTY | **PA `0x2571000`, 1 strona, ZATRZYMANY (3), wynik `0xD4A00001` (`DMA_WYNIK_BRAK_WYCISZENIA`)** | identycznie |
| `rng.dma` (u właściciela) | PA `0x2571000`, 1 strona, ZYWY | PUSTY (przeniesiony do parku) | PUSTY |
| `vq.dma` | PA `0x2570000`, 1 strona, ZYWY | PA `0x2570000`, 1 strona, ZYWY (nie zwolniona) | identycznie |
| `g_dma_bez_wyciszenia` | 0 | 1 | 1 |
| `g_diag6s5af_urzadzenie` / zakresy | 0 / — | `0xcbaa00` / PA `[0x2571000, 0x2570000]`, n `[1, 1]` | identycznie |
| `rng.initialized` / `has_error` | 1 / 0 | 0 / 1 | 0 / 1 |

Rekord jądra w K1 i K2 jest identyczny:
- `WYNIK_ZWOLNIJ` 0 (odmowa zwolnienia), `TERMINALNY_PO` 1, `ZATRZYMANYCH_PO` 1;
- `PARK0_PA` `0x2571000`, `PARK0_STAN` 3, `PARK0_WYNIK` `0xd4a00001`;
- `WEJSCIA_ZAKRESOW` 0 (zero wejść PMM dla zakresów DMA), `SANITYZACJE_ZAKRESOW` 0;
- `PRZYDZIAL_PO_TERMINALNYM` 0 (przydział odrzucony, brak restartu);
- `DMA_AKTYWNE_PO` 1, `BEZ_WYCISZENIA_PRZED` / `PO` 0 / 1.

Zaparkowany deskryptor ma tożsamość dokładnego zasobu, nie tylko zgodną liczbę: PA `0x2571000` == `rng_pa` z COM1 == `RNG_PA` rekordu z K0, a rozmiar to 1 strona.

### 4.4 PMM i własność ramek

Semantyka `mapa_bitowa` według źródła produkcyjnego `jadro/mm/pmm.cpp:117-121`: **1 = ramka wolna, 0 = zajęta / niedostępna**.

| | K0 | K1 | K2 |
|---|---|---|---|
| bit ramki rng `0x2571000` | 0 (zajęta) | 0 (zajęta) | 0 (zajęta) |
| bit ramki kolejki `0x2570000` | 0 (zajęta) | 0 (zajęta) | 0 (zajęta) |
| liczba bitów 1 w zrzucie bitmapy | 461945 | 461945 | 461945 |
| `WOLNE_PRZED` / `WOLNE_PO` (rekord jądra) | 461945 / — | 461945 / 461945 | 461945 / 461945 |

- Liczba bitów 1 w niezależnie odczytanym zrzucie bitmapy jest dokładnie równa licznikowi wolnych ramek PMM w rekordzie jądra. To niezależnie potwierdza semantykę 1 = wolna.
- Obie ramki DMA są zajęte we wszystkich trzech punktach. Liczba wolnych ramek się nie zmieniła, więc PMM nie zwolnił zatrzymanego bufora ani kolejki.
- [W] To ograniczona obserwacja, trzy punkty w ~11 s. Nie dowodzi retencji pod dowolnym przyszłym obciążeniem.

### 4.5 CPU

| | K0 | K1 | K2 |
|---|---|---|---|
| czas (s, monotoniczny hosta) | 13910,798 | 13915,092 | 13922,194 |
| RIP | `0x11bd69` | `0x11bd69` | `0x11bd69` |
| funkcja (addr2line) | `hpet_odczytaj_tick()` (`sterowniki/czas/hpet.cpp:29`) | = | = |
| RFLAGS / IF | `0x2` / 0 | `0x2` / 0 | `0x2` / 0 |
| CS / CPL | `0x8` / 0 | `0x8` / 0 | `0x8` / 0 |
| CR3 | `0x7db62000` (== `cr3` w znaczniku PUNKT) | = | = |
| HLT | 0 (aktywna pętla oczekiwania) | 0 | 0 |
| VM nieruchoma w trakcie odczytu; COM1 bez zmian | tak | tak | tak |

Kolejność obserwacji i zakończenie sesji są poprawne: K0 → K1 → K2 → `SCENARIUSZ ZAKONCZONY`, a adapter zakończył po komplecie obserwacji.

## 5. Decyzja obowiązkowa i wynik procedury

| | |
|---|---|
| dossier | `.brb-build/6s5a-fail/sesja-FDMA/fail-FDMA-1/` |
| proces decyzji | `awaryjne_6s5a.py decyduj`, kod **1** |
| stdout (`.brb-build/6s5a-fail-prep/decyzja-FDMA.json`, sha `ee364e7f…`) | `{"decyzja": "ODRZUCONE", "kod": 1, "utrwalona": true}` |
| utrwalona (`…/fail-FDMA-1/decyzja-awaryjna.json`, sha `7820e080…`) | `ODRZUCONE`, kod 1, FDMA, `fail-FDMA-1`, spełnione 62, odrzucenia 6, braki 0 |
| procedura (`.brb-build/6s5a-fail-prep/procedura-FDMA.json`, sha `7644aaa5…`) | `wynik` `DECYZJA-POLITYKI`, `kod_sesji` 0, `kod_decyzji` 1, `kod_wyjscia` **1**, `konflikt` [], `akceptacja_procedury` **false** |

Warunki akceptacji proceduralnej, które nie są spełnione: decyzja `AKCEPTACJA-AWARYJNA`, kod końcowy 0, `akceptacja_procedury == true`. Spełnione: uruchamiacz zakończył się kodem 0, decyzja ma poprawną tożsamość, jest utrwalona, a JSON jest zgodny z kodem procesu.

## 6. 68 warunków polityki

**Odrzucone (6):**
1. FDMA-K0-przed: RIP w oknie audytu (albo funkcja zegara z powrotem do okna)
2. FDMA-K0-przed: wszystkie ramki rng i kolejki zajęte w bitmapie PMM (niezależnie)
3. FDMA-K1-po-resecie: RIP w oknie audytu (…)
4. FDMA-K1-po-resecie: wszystkie ramki rng i kolejki zajęte w bitmapie PMM (…)
5. FDMA-K2-koniec: RIP w oknie audytu (…)
6. FDMA-K2-koniec: wszystkie ramki rng i kolejki zajęte w bitmapie PMM (…)

**Spełnione (62):**
- tożsamość i wiązanie (17):
  - kontrakt poprawny;
  - scenariusz;
  - sesja;
  - 9 × `artefakty.*` == tożsamość;
  - dowody związane z kontraktem;
  - narzędzia == manifest;
  - układ == tożsamość;
  - ELF == tożsamość;
  - układ awaryjny scenariusza;
- obserwacje == punkty kontraktu (kolejność, komplet);
- 3 × przechwycona kompletnie, 3 × VM nieruchoma;
- COM1 bez `[6S5A-F] SCENARIUSZ BLAD`, `[6S5A-KVM]`, `[6S5A-R`; 8 znaczników w kolejności;
- urządzenie DRIVER_OK przed resetem;
- COM1 bez `[KERNEL-PANIC]` i bez `KRYTYCZNY BLAD`;
- dokładnie jedno niepotwierdzone żądanie resetu;
- dla K0, K1 i K2 (po 4): IF = 0 i CPL = 0; rekord PA rng/vq i BDF == COM1; urządzenie wskazane przez sterownik == BDF; stan QEMU zarejestrowany;
- K0: DMA możliwe, deskryptory ŻYWE, brak parku;
- K1:
  - jedno żądanie resetu, potwierdzenie nieobserwowane, reset nieudany;
  - kwarantanna (`has_error`, `!initialized`);
  - FAILED;
  - `dma_moze_byc_aktywne` nadal true;
  - odmowa zwolnienia, urządzenie terminalne, jeden deskryptor zaparkowany;
  - zaparkowany deskryptor = dokładna PA rng, ZATRZYMANY, BRAK_WYCISZENIA;
  - bufor w parku, kolejka ŻYWA u właściciela;
  - zero wejść PMM i sanityzacji;
  - przydział na urządzeniu terminalnym odrzucony;
- K0→K1: `g_dma_bez_wyciszenia` +1 (niezależnie == rekord);
- K1→K2 bez zmian: `ZADANIA_RESETU`, `WEJSCIA_ZAKRESOW`, `ZAPISY_STATUSU`, `ZATRZYMANYCH_PO`, `SANITYZACJE_ZAKRESOW`;
- K2: park, kolejka i liczniki bez zmian;
- sesja zakończona przez adapter po komplecie obserwacji.

Pełna lista dosłowna: `decyzja-awaryjna.json` → `spelnione`, `odrzucenia`.

## 7. Analiza przyczyn odrzucenia (offline, wyłącznie na zachowanych dowodach) [W]

**W-2 — odwrócona semantyka bitmapy PMM w polityce (dotyczy warunków 2, 4, 6).**
- `awaryjne_6s5a.py:490` `bit_zajety()` zwraca `True`, gdy bit = 1, a w PMM produkcyjnym bit 1 oznacza ramkę **wolną** (`jadro/mm/pmm.cpp:117-121`).
- Niezależne potwierdzenie z tej sesji: liczba bitów 1 w zrzucie (461945) == `WOLNE_PRZED`/`WOLNE_PO` jądra (461945).
- Ramki `0x2571000` i `0x2570000` mają bit 0, czyli są **zajęte**. To jest zachowanie oczekiwane, a polityka oceniła je odwrotnie.
- Testy syntetyczne powielały to założenie: `testy/test_awaryjne_6s5a.py:48` `mapa_z()` ustawia bit 1 dla ramki zajętej. To błąd wspólny polityki i testów, którego kampanie syntetyczne nie mogły wykryć.

**W-3 — warunek „RIP w oknie” nieosiągalny w swojej alternatywie (dotyczy warunków 1, 3, 5).**
- Okno `diag6s5a_okno_audytu` (`[0x1b9c10, 0x1b9c42)`) w pętli woła `czas_monotoniczny_ns()` → `hpet_odczytaj_tick()`, czyli odczyt MMIO HPET z wyjściem do VMM.
- Zatrzymanie QMP trafiło we wszystkich trzech punktach w `hpet_odczytaj_tick()` (`0x11bd69`).
- Polityka dopuszcza „funkcję zegara z powrotem do okna” (`o.get('rip_powrot_do_okna') is True`), ale adapter **nigdy nie ustawia** pola `rip_powrot_do_okna`: w `narzedzia/` i `testy/` to pole występuje tylko w polityce. Adapter zapisuje jedynie `rip_w_oknie: false`.
- Dowody nie zawierają zrzutu stosu ani adresu powrotu, więc powrót do okna **nie jest tu udowodniony**. Wspierają go tylko pośrednio:
  - IF = 0, zgodne z `cli` w oknie;
  - CR3 == znacznik PUNKT;
  - COM1 stabilny;
  - znaczniki `OKNO ms=4000` i `KONIEC-OKNA`.
- Syntetyczne RIP w testach zawsze leżały wewnątrz okna.

**Wniosek [W]:** pozostałe 62 warunki, w tym wszystkie warunki tożsamości zasobu, kwarantanny, parkowania, `DMA_WYNIK_BRAK_WYCISZENIA`, braku wejść PMM i stabilności K1→K2, zostały spełnione natywnie. Bitmapa poprawnie odczytana pokazuje retencję ramek. Mimo to oficjalny wynik to `ODRZUCONE`, a rozstrzygnięcie, czy i jak skorygować W-2 i W-3, należy do właściciela.

**Skutek dla F-H4:** ocena F-H4 używa tych samych funkcji: `w_oknie()` oraz `bit_zajety()` (`awaryjne_6s5a.py:532-541`, warunek „ramka zajęta w bitmapie PMM”). [W] Wykonanie F-H4 z obecną polityką najpewniej dałoby to samo odrzucenie. **F-H4 jest zablokowany do czasu korekty.**

## 8. Weryfikacja po wykonaniu i zachowanie dowodów F-H1

- `sha256sum -c --strict` na `oczekiwane-FH1/FDMA/FH4.sha256` dał OK. Artefakty, kontrakty, manifest, narzędzia i v3.2 są niezmienione.
- `dowody-fail-FH1-1.sha256` (`3d33f1f7…`): OK przed sesją i po niej. Raport F-H1 jest niezmieniony.
- HEAD == origin == `182740e…`, 0 zmian śledzonych, produkcja == `48f0f8d`, brak procesów QEMU po sesji.

## 9. Inwentarz dowodów F-DMA

Plik `.brb-build/6s5a-fail-prep/natywne/wyniki/dowody-fail-FDMA-1.sha256`: sha `80e9f2d1a1653ae069d4797a82509842a68c4a20e79bcc2a1430316e3b569fec`, 53 wpisy, `sha256sum -c --strict` OK. Obejmuje:
- **Dossier** `.brb-build/6s5a-fail/sesja-FDMA/fail-FDMA-1/`:
  - `com1.log` 5487c675…, `dowody.json` ad1984c5…, `decyzja-awaryjna.json` 7820e080…;
  - `polecenie.json`, `sesja.json`, `qemu.log` (pusty);
  - `OVMF_VARS_4M.prywatna.fd`;
  - `obs-0{0,1,2}-*/` (po 10 plików pamięci);
  - `tmp-*.bin`.
- **Uruchamiacz:** `.brb-build/6s5a-fail/obciazenia/fail-FDMA.*`.
- **Wyniki procedury:** `.brb-build/6s5a-fail-prep/decyzja-FDMA.json` (ee364e7f…), `procedura-FDMA.json` (7644aaa5…).
- **Logi:** `natywne/wyniki/sesja-fail-FDMA-1.log`, `preflight-FDMA-sprawdz-1.log`.

Żaden dowód nie został zmieniony ani usunięty.

## 10. Zmienione pliki

- Pliki śledzone: **brak zmian**.
- Nowe nieśledzone: `docs/brb/faza-6-s-5a-fdma-natywna.md` (ten raport); `docs/brb/faza-6-s-5a-fh1-natywna.md` istniał już wcześniej i jest bez zmian.
- Poza Git (`.brb-build`): dossier F-DMA, zapis uruchamiacza, `decyzja-FDMA.json`, `procedura-FDMA.json`, logi i inwentarz w `natywne/wyniki/`.

## 11. Ograniczenia i blokady

1. **Wynik F-DMA: ODRZUCONE** (kod 1). Autoryzacja `fail-FDMA-1` jest zużyta. Każda ponowna sesja F-DMA wymaga osobnej autoryzacji.
2. **Blokada:** wady narzędzi oceny W-2 (odwrócona bitmapa) i W-3 (nieosiągalna gałąź „powrót do okna” oraz brak zrzutu stosu w adapterze) wymagają decyzji właściciela i osobnej korekty. Korekta oznacza zmianę narzędzi, a więc nowy commit, nowe kontrakty i nowe inwentarze. Nic nie zostało zmienione.
3. **Blokada F-H4:** te same funkcje polityki (§7).
4. **Zakres F-DMA:** zaobserwowano programową obsługę niepotwierdzonego resetu przy zamaskowanym [I] potwierdzeniu. Nie obserwowano rzeczywistej odmowy resetu przez urządzenie ani zapisów DMA. IOMMU nie było testowane. Retencja jest potwierdzona tylko w ograniczonych punktach.
5. CPUQuota nie jest zapisane w rekordzie uruchamiacza.
6. Faza 6-S.5a i ZT-12 pozostają otwarte. 6-S.5b nie jest rozpoczęta. Nic nie zostało zacommitowane.

DEVICE RESET REQUEST IS NOT RESET CONFIRMATION. UNCONFIRMED DMA QUIESCENCE IS NOT PERMISSION TO FREE MEMORY. RETAINED RESOURCE COUNT IS NOT RESOURCE IDENTITY. BOUNDED OBSERVATION IS NOT UNBOUNDED PROOF. RAW DECISION SUCCESS IS NOT COMPLETE PROCEDURE SUCCESS.
