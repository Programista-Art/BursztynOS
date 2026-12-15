# Faza 6-S.5a-GPU-NATIVE-PREP — przygotowanie natywnej walidacji bezpieczeństwa VirtIO-GPU

**Status:** PRZYGOTOWANIE ZAKOŃCZONE, WERYFIKACJA HOSTA ZAKOŃCZONA — oczekuje akceptacji właściciela.

| Pozycja | Wartość |
|---|---|
| QEMU launches | **0** (QEMU / KVM / TCG nie były uruchamiane) |
| Native acceptance | **NOT PERFORMED** |
| Future native execution authorization | **NOT GRANTED** |
| Defekt produkcyjny GPU | nie wykryto |
| Zmiany produkcyjne | brak (żaden plik śledzony nie został zmieniony) |
| Commit / push / gałąź | brak |

Przestrzeń dowodów: `.brb-build/6s5a-gpu-native-prep/` (inwentarz końcowy: `inwentarz-gpu-native-prep.sha256`).

---

## 1. Linia bazowa repozytorium

- HEAD = `origin/feature/bootloader` = `15c132985586c97eed63fffa48976ad54c4630c1` (rodzic `9ee1a1c`). Drzewo śledzone czyste.
- Commit LOADER-OWN-FIX zawiera dokładnie 9 zatwierdzonych plików (tryb 100644). 8 plików źródłowych/testowych jest identycznych z `zrodla-koncowe.sha256` sekcji 21; dziewiąty to raport.
- **LOADER-OWN-FIX = nowa produkcyjna linia bazowa.** Wcześniejsze sesje natywne (BOOT-SAFE*, VIRTIO-R, GPU-SAFE, V6, FH1/FH4/FDMA) **nie testowały** LOADER-OWN-FIX.
- Różnica produkcyjna względem GPU-SAFE `48f0f8d114ad8d83c3ef358d864937f36e7d2111` obejmuje wyłącznie trzy pliki kodu jądra:

| Plik | Zmiana |
|---|---|
| `jadro/fs/loader.cpp` | +72/−30 (terminalna retencja zasobów loadera, F-RA1) |
| `jadro/bws/scheduler.cpp` | +130 (spójność reapera) |
| `jadro/bws/sprzatanie_procesu.h` | +80 (spójność reapera) |

  Pozostałe pliki różnicy `48f0f8d..15c1329` to narzędzia, testy i dokumentacja (łącznie 77 plików).
- Katalogi `sterowniki/virtio/`, `jadro/grafika`, `jadro/gui` są bajtowo identyczne z 48f0f8d:
  - `virtio_gpu.cpp`: `6099c2f633571de866dd797e68bbbf2e0527c940ecb76fbb45657935bb4e16d3`;
  - `virtio_gpu.h`: `df2beff51ed44f377915040c0ef0a6a9c485153ff4e4d6926a67c84f73b94654`.
- Artefakt produkcyjny **nie był przebudowywany**:
  - ELF `f93a02eac31f6ee692bd1ac0b00702840c12e344b77e9206deef7df5d9f16bfb` (`prod-6s5a-lof3.elf`, skrót sprawdzony ponownie);
  - stripped `b988d35f577919b468a776694311156153b3120d632e582b17719d7ab23578d0`.

## 2. Zachowanie dowodów historycznych

Weryfikacja: strumieniowa, ograniczona, bez regeneracji. Skrypt `historia/weryfikuj_historie.py`, przebieg `historia-1`. Wynik: **OK**, 0 błędów.

| Inwentarz | SHA-256 (= raport) | Wpisy |
|---|---|---|
| LOADER-OWN-R | `13512e0c…` | 22/22 |
| V6-OBS-R | `fabaa050…` | 507 |
| LOADER-OWN-FIX | `340586701799d4b316bce035cc9d75f90529a2b384bd86b986385b81aa086b5c` | 200 sprawdzonych + 2 niestabilne wykluczone (zgodnie z raportem) |
| FINAL | `7c525d6d…` | 207 |
| REAPER | `be17d8b3…` | 302 |
| FH1 / FDMA-1 / FDMA-2 / FH4 | `3d33f1f7…` / `80e9f2d1…` / `5fc3ab01…` / `aa7c5dd5…` | 40 / 53 / 103 / 110 |
| historyczne V6 | `91c78e9a2e15cfb9525794821b4a3f2aa0978c5ba73f9838a409544738c77588` | 19 957 |

Dodatkowo zgadza się 12 tożsamości artefaktów (ELF + stripped): BOOT-SAFE, BOOT-SAFE-R, BOOT-SAFE-R2, VIRTIO-R, GPU-SAFE, lof3. Szczyt strażnika: min_avail 5152 MiB. Pliku nieznanego `.brb-build/6s5a-loader-own-r/dowody.zip` nie dotykano.

## 3. Odzyskany kontrakt G0–G5

Źródła: raport GPU-SAFE, `virtio_gpu.cpp` (GPU-SAFE) i dekoder `stan_v6_6s5a.py`. Znaczenia nie zostały wymyślone: każdy punkt odpowiada istniejącej ścieżce produkcyjnej.

| Id | Znaczenie (z produkcji) | Status |
|---|---|---|
| G0 | init: urządzenie, kolejki, bufor ramki z backingiem, opóźniony SET_SCANOUT przy pierwszym pełnym TRANSFER+FLUSH | warunek |
| G1 | kursor sprzętowy: zasób 3, backing 4 strony z fence, UPDATE/MOVE na cursorq | warunek |
| G2 | zmiana trybu: nowy zasób (1↔2) opublikowany, stary zachowany w `old_*` | warunek |
| **G3** | **potwierdzenie**: DETACH z fence (echo `FLAG_FENCE` + ten sam `fence_id`), dopiero potem zwolnienie starego backingu | **OBOWIĄZKOWY** |
| G4 | historyczne: urządzenie odrzuca SET_SCANOUT nowego zasobu, powrót do starego | wymaga wstrzyknięcia; propozycja `kvm-gpu-f1` |
| **G5** | **reset**: zapis statusu 0, potwierdzający odczyt 0, dopiero potem zwolnienie backingów; bez potwierdzenia nic nie jest zwalniane | **OBOWIĄZKOWY** |

Luki infrastruktury:
- adapter `sesja_awaryjna_6s5a.py` jest związany ze scenariuszami FH1/FH4/FDMA;
- brakuje profilu GPU (`-vga none -device virtio-gpu-pci`), wykrywania okien `[6S5A-G]` i zapisów QMP `query-pci` / `x-query-virtio`.

Lukę zgłaszam jako ograniczenie narzędzi i jej nie rozszerzam (O6). Luka natywna: G3 i G5 nigdy nie były walidowane natywnie na linii LOADER-OWN-FIX.

## 4. Przegląd implementacji GPU (bez zmian)

Zachowane klasy wyniku `GpuWynikKomendy`: `NIE_WYSLANA`=0, `POTWIERDZONA`=1, `ODRZUCONA`=2, `NIEROZSTRZYGNIETA`=3. Od chwili wysłania łańcucha wynik wynosi NIEROZSTRZYGNIETA. Zachowane są też stany backingu: rekord `DOSTEP_MOZLIWY` i terminalny `ODMOWA_PMM`.

Kluczowe właściwości:
- `virtio_gpu_backing_wynik_fence`: POTWIERDZONA wyłącznie przy echu `FLAG_FENCE` i równym `fence_id`.
- `backing_rozstrzygnij_locked`:
  - brak zakończenia dostępu → rekord `DOSTEP_MOZLIWY`;
  - zakończenie → `gpu_fb_free` (`bufor_grafiki_zwolnij_sprawdzone`) albo rekord `ODMOWA_PMM`.
- `backing_po_resecie_locked`: jedna próba na rekord.
- `virtio_gpu_reset`:
  - potwierdzenie = odczyt statusu 0 w ciągu 100 ms;
  - brak potwierdzenia → `has_error` i nic nie jest zwalniane.
- `setup_framebuffer` i `cursor_init` są blokowane przy dowolnym rekordzie zatrzymanym, więc brak ponownego użycia id (H) wynika strukturalnie z kodu.

**Ważne ustalenie projektowe.** Podsystem grafiki pożycza bufor GPU jako backbuffer (`backbuffer_pozyczony`). Reset pod aktywnym pulpitem zostawiłby zapisy do zwolnionych ramek. Scenariusz uruchamia się więc dokładnie raz, po `virtio_gpu_probe_and_init()`, a przed `grafika_aktywuj_virtio_gpu`. To to samo miejsce, w którym produkcyjny tryb testowy wywołuje `virtio_gpu_test_teardown_reinit`. To ograniczenie scenariusza, nie defekt.

**Defekt produkcyjny: nie wykryto.**

## 5. Cele natywne A–L → G0–G5

| Cel | Opis | Punkt / warunek |
|---|---|---|
| A | init i reinit | G0, G5R |
| B | własność scanoutu i kursora | G0, G1, G2 |
| C | backing zachowany, gdy urządzenie może mieć dostęp | G3 (+ informacyjna kontrola retencji) |
| D | udana wymiana zasobu | G2, G3 |
| E | zgodność zakresów PA (alokacja = zwolnienie) | G3, WZ, G5 |
| F | wycofanie trybu | WZ (zwykłe), G4 (odmowa, `kvm-gpu-f1`) |
| G | wynik fence liczony z surowej odpowiedzi | G3, WZ, G4 |
| H | brak ponownego użycia id przy retencji | G3, WZ, globalnie |
| I | reset potwierdzony przed zwolnieniem | G5 |
| J | zwolnienie dopiero po potwierdzeniu | G5 |
| K | stan slotu po resecie (bez rekordów i backingów) | G5 |
| L | tożsamość urządzenia, brak fallbacku VGA | wszystkie (QMP `query-pci`) |

## 6. Profil maszyny (dla przyszłego wykonania; NIE uruchamiano)

- x86-64, QEMU + **KVM wyłącznie** (bez TCG), 1 vCPU, 2048 MiB.
- UEFI: OVMF z prywatną kopią VARS → BRB.
- `-vga none -device virtio-gpu-pci`: 2D, bez virgl, bez blob. `-display none`.
- Jeden port szeregowy; ISO tylko do odczytu; QMP i gdbstub do obserwacji w oknie audytu.
- **Ochrona przed fałszywym PASS z VGA:**
  - dokładnie jedno urządzenie `1af4:1050` w `query-pci`;
  - żadne inne urządzenie klasy 0x0300;
  - `x-query-virtio` zawiera `virtio-gpu`;
  - COM1 musi zawierać `[VIRTIO-GPU] Karta graficzna gotowa…` oraz `[6S5A-G] SONDA virtio_gpu=1`.

## 7. Sesje

| Sesja | Treść | Status |
|---|---|---|
| **kvm-gpu-1** | scenariusz GPU1, punkty G0-init, G1-kursor, G2-modeset, G3-potwierdzenie, WZ-wycofanie, G5-reset, G5R-reinit | **przygotowana** (artefakt + ISO + projekt kontraktu) |
| kvm-gpu-f1 | odmowa SET_SCANOUT (G4) | PROPOZYCJA — wymaga wstrzyknięcia; NIE przygotowana |
| kvm-gpu-f2 | nierozstrzygnięte zakończenie (brak echa / timeout) | PROPOZYCJA — NIE przygotowana |
| kvm-gpu-f3 | niepotwierdzony reset GPU | PROPOZYCJA — NIE przygotowana |
| kvm-gpu-f4 | odmowa PMM (terminalna retencja DMA) | PROPOZYCJA — NIE przygotowana |

Uzasadnienie liczby sesji. Wszystkie obowiązkowe warunki (G3, G5) i ścieżki pozytywne da się wykazać w jednej sesji, bez wstrzykiwania. QEMU nie odrzuca poprawnego SET_SCANOUT, nie zostawia poleceń nierozstrzygniętych, potwierdza reset i nie wymusza odmowy PMM. Każdy z wariantów f1–f4 wymaga więc wstrzyknięcia na udokumentowanej granicy, osobnego artefaktu i osobnej autoryzacji.

Rozróżnienia klas:

| Klasa | Gdzie i jak |
|---|---|
| zmiana rozdzielczości | G2 |
| zwykłe wycofanie | WZ (`prepare_only` + `rollback_modeset`; to NIE jest G4) |
| jawna odmowa SET_SCANOUT | f1 |
| nierozstrzygnięcie | f2; w sesji pozytywnej = ODRZUCONE |
| reset potwierdzony | G5 |
| reset niepotwierdzony | f3; w sesji pozytywnej = ODRZUCONE |
| terminalna retencja DMA | f4 |

## 8. Instrumentacja diagnostyczna (nakładka, nieobecna w produkcji)

Pliki `narzedzia/fixtures/diag6s5a_g/`:

| Plik | Rola |
|---|---|
| `diag6s5ag_wspolne.h` | rekord `Diag6s5aGDowod`: magia `GPUPREP1`, 64 słowa, 128 zdarzeń, 384 zakresy PA; 13 896 B |
| `diag6s5ag_virtio_gpu.inc` | haki **wyłącznie obserwacyjne**; zapis tylko do rekordu |
| `diag6s5ag_kernel.inc` | punkty, okna audytu (4000 ms, `diag6s5a_okno_audytu`), przebieg GPU1 wywołujący tylko publiczne API produkcji |
| `zastosuj_latke_g.py` | nakłada nakładkę na kopię `git archive 15c1329` |

Działanie `zastosuj_latke_g.py`:
- 17 kotwic; każda musi wystąpić dokładnie raz, inaczej nic nie jest zapisywane;
- odmawia ponownego nałożenia i działania w repozytorium git;
- zapisuje `.diag6s5ag.json` ze skrótem łatki.

Niezmienniki, sprawdzane testami:
- haki nie wywołują VirtIO/PMM/alokatorów i nie zapisują do sterownika;
- jedyne usunięte linie produkcji to udokumentowane zastąpienia (przekazanie `&diag_w` do opcjonalnego parametru `wynik`, opakowanie zwolnienia);
- brak pomijania rzeczywistego wysłania VirtIO i decyzji PMM, brak fabrykowanych potwierdzeń;
- wynik fence jest liczony ponownie przez politykę z surowej odpowiedzi (flags, fence_id), nie przyjmowany z jądra.

## 9. Wymagania dowodowe i kontekst obserwacji

Semantyka bitmap FAIL-AUD-R:
- `mapa_bitowa` 1 = wolna, `mapa_dostepnosci` 1 = zarządzana;
- ramka „zwolniona” musi być WOLNA i zarządzana; ramka żywego backingu ZAJĘTA;
- `pmm_pobierz_wolne_ramki()` w punkcie musi być równe popcount bitmapy zarządzanej;
- zero w bicie alokacji nie dowodzi własności.

Kontekst V6-OBS-R:
- surowe rejestry (RIP, RFL, CS, CR3, RSP);
- RIP w oknie `diag6s5a_okno_audytu` albo udowodniona ścieżka powrotu (stos / CFI); boolean adaptera bez dowodu = NIEKOMPLETNE;
- `vm_nieruchoma`;
- tożsamość sesji w dossier i w każdej obserwacji;
- skróty plików;
- ciągłość śladu: każda migawka jest prefiksem następnej, bez przepełnień.

Ograniczenia urządzenia: brak twierdzeń o IOMMU i o sprzęcie rzeczywistym; fence nie jest globalną barierą DMA; status 0 nie jest jawnym zatrzymaniem DMA.

## 10. Polityka akceptacji (`narzedzia/brb/gpu_natywne_6s5a.py`, `POLITYKA_GPU_NATYWNA_6S5A_v1`)

- Werdykty: `AKCEPTACJA-NATYWNA` 0, `ODRZUCONE` 1, `NIEKOMPLETNE` 2, `ZABLOKOWANE` 3.
- Tabela warunków ma dla każdego warunku: obserwację, dowody, źródło, kryteria akceptacji/odrzucenia/niekompletności, sesję i ograniczenie (`polityka-gpu-natywna.json`, sha `f08cb103…`).
- G3 i G5 są obowiązkowe. `obowiazkowe = True` wyłącznie przy pełnej akceptacji.
- ODRZUCONE:
  - sprzeczność (wynik jądra ≠ wynik wyliczony; twierdzenie PMM ≠ bitmapa);
  - przedwczesne zwolnienie;
  - zły resource_id;
  - zwolnienie przed potwierdzeniem resetu;
  - ponowne użycie id przy retencji; rekord terminalny traktowany jako zwolniony;
  - dowody innej sesji lub innego scenariusza (`[6S5A-F]`, kod rekordu);
  - fallback VGA lub brak virtio-gpu-pci;
  - zakazane znaczniki COM1 (`GPU-SAFE: odmowa|backing zatrzymany|…`, `Reset sprzetu niepotwierdzony`, `[VIRTIO-GPU-RECOVERY]`, `[VIRTIO-GPU] BLAD`);
  - polecenie z fence ODRZUCONE lub NIEROZSTRZYGNIETE albo reset niepotwierdzony, jako porażka nieoczekiwana w sesji pozytywnej (konwencja FAIL-PREP). Poprawność retencji jest raportowana wtedy osobno.
- NIEKOMPLETNE: brak obserwacji, pliku, pola, zdarzenia lub `query-pci`; zmieniony skrót; przepełnienie śladu; RIP poza oknem bez dowodu powrotu; brak paniki to nie sukces.
- ZABLOKOWANE: kontrakt nie jest `ZATWIERDZONY` albo brak 40-znakowego `narzedzia_commit`, czyli finalizacja względem niezatwierdzonych narzędzi jest niemożliwa.

## 11. Testy hosta (`testy/test_6s5a_gpu_native_prep.py`)

Uruchomienie przez chroniony uruchamiacz.

**`gpuprep-testy-1`: 36/40.** 4 porażki były błędami samych testów, nie polityki:
- regex zapisu łapał `return`;
- komentarz zawierał `virtio_gpu_probe_and_init`;
- dwa testy nie miały naniesionej poprawki klasyfikacji ODRZUCONA/NIEROZSTRZYGNIETA.

Przebieg zachowany jako ważny wynik historyczny.

**`gpuprep-testy-2`: Ran 40, OK.**

| Grupa | Przypadki |
|---|---|
| nagłówek ↔ polityka | stałe, enumy ZD/G, kolejność punktów, haki bez zapisów do sterownika, wywołania wyłącznie publicznego API |
| łatka (kopia plików HEAD) | nałożenie; dozwolone usunięcia; kolejność include; odmowa ponownego nałożenia; kotwica niejednoznaczna bez zapisu; odmowa repozytorium git |
| sukces | model idealnego przebiegu GPU1 → AKCEPTACJA-NATYWNA (>100 kontroli dodatnich) |
| odrzucenie / nierozstrzygnięcie | DETACH ODRZUCONA i NIEROZSTRZYGNIETA z poprawną retencją → ODRZUCONE z osobnym powodem; retencja wykazana; bez fałszywego „przedwczesnego zwolnienia” |
| sprzeczność | wynik fence jądra bez echa; PMM ≠ bitmapa |
| brak dowodu | brak pliku, brak obserwacji, zmieniony skrót, sam COM1 bez obserwacji, boolean adaptera RIP bez dowodu, brak `vm_nieruchoma`, brak `query-pci`, przepełnienie |
| zły id / przedwczesne | DETACH zasobu 2; zwolnienie przed DETACH; nierozstrzygnięty a zwolniony |
| reset | zwolnienie przed potwierdzeniem; niepotwierdzony a zwolnienie |
| terminalna / ponowne użycie | CREATE przy retencji; rekord terminalny w G5; ramka zwolniona niewidoczna jako WOLNA |
| inna sesja | dossier, obserwacja, COM1 `[6S5A-F]`, rekord innego scenariusza, inny kontrakt |
| urządzenie | dodatkowe VGA 0x0300; brak 1af4:1050 |
| kontrakt | PROJEKT, brak commitu narzędzi, zła polityka → ZABLOKOWANE |

Niezwiązana awaria include `storageformat.h` w innym teście nie była naprawiana (zgodnie z zakazem).

## 12. Artefakt diagnostyczny GPU1

Przygotowanie (`przygotuj_g.sh`):
- `git archive 15c1329` → kopia + łatka;
- bramka 0: zmienione dokładnie `jadro/rdzen/kernel.cpp` i `sterowniki/virtio/virtio_gpu.cpp`, dodane dokładnie 5 plików nakładki, 0 brakujących, 3458 sprawdzonych blobów.

Budowa (`buduj_g.sh`): GCC 13, `make -j1`, 3:05, RSS 347 MB.

| Bramka | Wynik |
|---|---|
| ostrzeżenia kompilatora | 29 = produkcja, identyczne (pomijając numery linii) |
| granica obrazu | **PASS**: `__kernel_end` 0xdda000, margines **155 648 B** (produkcja 172 032 B, 0xdd6000; −16 384 B = 4 strony: rekord 13 896 B + kod haków). Granica nie poszerzona |
| pula PT | maks 8 (bez zmiany puli) |
| izolacja | rekord w ELF `[0x3150455250555047, 1, 1, 64]`, rozmiar 13 896; brak symboli `diag6s5af_`, V6 i kampanii |
| W^X | `[4C-S]` sprawdzenia=124, błędy=0 |
| R1B | PASS=201, FAIL=0 |
| stos | brak ramki > 6144 B; największa 5536 B (bez zmian) |
| symbole słabe | diag 162 = prod 162, różnica nazw 0 |

Symbole względem lof3:
- dodane 24: wyłącznie `diag6s5ag_*`, `Diag6s5aG::*`, `g_diag6s5ag_dowod`, `diag6s5a_okno_audytu`, `virtio_gpu_send_command_locked` (wydzielenie przez kompilator) oraz przenumerowane `CSWTCH.*`;
- usunięte 8: wyłącznie przenumerowane `CSWTCH.*`;
- zmieniony rozmiar 18: funkcje z hakami, `start_jadra` i dwie funkcje `hda_*_regression_krok` (najpewniej inne decyzje inline po zmianie jednostki `kernel.cpp`; źródło tych funkcji bez zmian).

Tożsamości:

| Pozycja | SHA-256 |
|---|---|
| ELF diagnostyczny | `55c7a90371969acde42a2ee69a8328519284bcd8ec209de6d50c3b72506948e3` |
| stripped | `445875ae5fc5f88b40f1320dae041e8263d1ce48db7c22666f7ca2b28819c53a` |
| ISO (`iso_g.sh`) | `350e8a0bc4286364e9b2574d3b63f1d7838f415a7772d87add39813f13aa6607` |
| BRB EFI | `6aaf8dd2…` |
| tapety | `ffa30925…` |
| instalator | `30d596b7…` |
| łatka (`zastosuj_latke_g.py`) | `ebe0422b1cda90646ff416e523db880b85c56e6f25fa38be7e0399b40339d347` |
| układ (`uklad-gpu-GPU1.json`, pliku) | `681d143e…` |
| układ (`uklad_sha256`) | `afe64cd34aeeefd5db857efce29c498aa915ced2eddf7ba451d4a606ec5aa239` |

ISO powstało z tymi samymi wejściami i parametrami co V6 / FAIL-PREP; wejścia sprawdzone skrótem przed budową. Układ ma 71 pól, 8 symboli i `braki: []`.

## 13. Projekt kontraktu (NIE sfinalizowany)

| Plik | SHA-256 |
|---|---|
| `kontrakt/tozsamosc-kvm-gpu-1.json` | `cc65fb32198924ec3317968b9626071f31cd6f25c4d59b9202525e287d5c9c7b` |
| `kontrakt/kontrakt-kvm-gpu-1.PROJEKT.json` | `38752ff4f060ef4b3b130d49616a223d5fc155d2a54af4c984456a19954acc3a` |

- Tożsamość obejmuje: sesję `kvm-gpu-1`, bazę 15c1329, artefakt, łatkę, nakładkę (zgodna z drzewem), skróty 12 plików narzędzi, profil maszyny, limity i `autoryzacja_wykonania: NIE UDZIELONA`.
- Kontrakt: `status: PROJEKT`, `narzedzia_commit: null`. Narzędzia GPU są nieśledzone, więc kontrakt **nie może** być sfinalizowany przed commitem.
- Demonstracja `decyduj` na projekcie: **ZABLOKOWANE (kod 3)**.
- Po commicie narzędzi należy ponownie wygenerować tożsamość i kontrakt (skróty narzędzi, `narzedzia_commit`) i przedstawić je właścicielowi do zatwierdzenia.

## 14. Zasady przyszłego wykonania (do osobnej autoryzacji)

- Wyłącznie KVM; jedno uruchomienie na zatwierdzoną sesję; bez ponowień.
- Przed startem MemAvailable ≥ 4096 MiB.
- Limity: MemoryHigh 2816M, MemoryMax 3G, swap 256M, CPUQuota 300%.
- Bez wyłączania systemd-oomd, bez czyszczenia globalnego page cache, bez zmian swapu, bez zabijania niezwiązanych procesów.
- Aktywnie zapisywane logi nie trafiają do inwentarzy końcowych.
- Przed sesją wymagane rozszerzenie adaptera o profil GPU (O6) — osobna praca.

## 15. Zasoby i przebiegi

Wszystkie przebiegi szły przez `uruchom_obciazenie.py` (768M / 1G / swap 0), sekwencyjnie.

| Przebieg | Wynik | min_avail MiB |
|---|---|---|
| historia-1 | OK | 5152 |
| gpuprep-kopia-1 | NIEWAŻNY (detekcja nakładki F) | — |
| gpuprep-kopia-2 / budowa-1 | NIEWAŻNY (kolejność include K_DEF) | — |
| gpuprep-kopia-3 | NIEWAŻNY: strażnik W6 (page cache kopii liczony do scope, 767 MiB / 1 GiB) | 4945 |
| gpuprep-kopia-4 | OK | 5013 |
| gpuprep-budowa-2 | OK (wszystkie bramki) | 4525 |
| gpuprep-testy-1 | 36/40 (błędy testów) | — |
| gpuprep-testy-2 | 40/40 OK | — |
| gpuprep-uklad-1 / iso-1 / kontrakt-1 | OK | — |
| gpuprep-inwentarz-1 | NIEWAŻNY: objął aktywnie zapisywany plik wyjścia i własny plik `.tmp` | — |
| gpuprep-inwentarz-2 | ZASTĄPIONY (przed dopisaniem tego wiersza do raportu) | — |
| gpuprep-inwentarz-3 | OK — inwentarz końcowy (skrót podany w odpowiedzi końcowej; raport go nie zawiera, by uniknąć cykliczności) | — |

Każdy przebieg nieważny ma wyjaśnienie `*.NIEWAZNY.txt`. Korekta po kopii 3: page cache jest zwalniany wyłącznie dla plików kopii (`posix_fadvise(DONTNEED)` po `sync`), a skróty blobów git są liczone w Pythonie. Globalnego cache nie dotykano.

## 16. Ograniczenia

- **O1** Fence potwierdza wyłącznie polecenia controlq tej samej kolejki; to nie jest globalna bariera DMA.
- **O2** Status 0 po resecie nie jest jawnym zatrzymaniem DMA; brak IOMMU.
- **O3** Tylko QEMU; brak twierdzeń o sprzęcie rzeczywistym.
- **O4** cursorq nie ma fence, więc dla G1 brak dowodu zakończenia DMA kursora (wyłącznie obserwacja).
- **O5** G4 i warianty negatywne f1–f4 wymagają wstrzyknięcia; nie przygotowane.
- **O6** Adapter sesji nie ma profilu GPU ani zapisów QMP `query-pci` / `x-query-virtio`; nie rozszerzano.
- **O7** Scenariusz działa przed aktywacją pulpitu (pożyczony backbuffer); nie obejmuje resetu pod aktywnym pulpitem.

Nie zamykam W11, ZT-12 ani fazy 6-S.5a. Nie dotykam W-2, 6-S.5b ani Multiboot2.

## 17. Proponowany inwentarz commitu

| Plik | SHA-256 |
|---|---|
| `narzedzia/brb/gpu_natywne_6s5a.py` | `25c850c93660a343ae411daff2cc021001ec5301c0f921068a3fdcce47237b37` |
| `narzedzia/fixtures/diag6s5a_g/zastosuj_latke_g.py` | `ebe0422b1cda90646ff416e523db880b85c56e6f25fa38be7e0399b40339d347` |
| `narzedzia/fixtures/diag6s5a_g/diag6s5ag_wspolne.h` | `982166b3ff98c42fc5a134002d1f60d13718eb15094ffc1e42c4cda6f3c8d495` |
| `narzedzia/fixtures/diag6s5a_g/diag6s5ag_kernel.inc` | `8663ecdeef4c42e76accdd4dc30b47e09e0ef4b72656ba63e7e039d4bdbb06c0` |
| `narzedzia/fixtures/diag6s5a_g/diag6s5ag_virtio_gpu.inc` | `06ae17f0f69b053b73bc9e1d75e2c4dfb72efcba3423427d0bc543449fdb0628` |
| `testy/test_6s5a_gpu_native_prep.py` | `358da565b2e372a109552dbc86998965e2cd1c0aeadd86cf6904cd4e60095193` |
| `docs/brb/faza-6-s-5a-gpu-native-prep.md` | (ten raport) |

Bez zmian produkcyjnych. `.brb-build/` pozostaje poza repozytorium.
