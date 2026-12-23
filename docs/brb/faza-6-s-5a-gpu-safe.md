# Faza 6-S.5a-GPU-SAFE — własność backingu VirtIO-GPU i wyciszenie dostępu urządzenia

Wąska korekta produkcyjna (wyjątek wady materialnej od zamrożenia produkcji) pięciu niebezpiecznych ścieżek zwalniania
backingu VirtIO-GPU, wykazanych w raporcie KVM3-V6-PORT (BLOCKED). Wyłącznie host. **Nie uruchamiano QEMU, KVM ani TCG.**
Bez commitów, gałęzi, push i merge. Faza 6-S.5a i ZT-12 pozostają otwarte; przygotowanie V6 nie zostało wznowione.
Wszystkie obciążenia: chroniony uruchamiacz (`MemoryHigh` 768 MiB, `MemoryMax` 1 GiB, `MemorySwapMax` 0), GCC 13, `-j1`,
sekwencyjnie, ASan/UBSan bez zmian. Dowody: `.brb-build/6s5a-gpu-safe/`.

**HOST PASS IS NOT NATIVE PASS.**

## 0. Podsumowanie

| Pozycja | Wynik |
|---|---|
| Baza | `feature/bootloader`, HEAD = origin = `bf9605e`; plik `e HEAD` nieobecny (przeniesiony przez właściciela) |
| Odtworzenie wady (sterownik `bf9605e`) | **wszystkie 5 ścieżek** zwalnia backing, do którego urządzenie ma lub może uzyskać dostęp — 13 przypadków z naruszeniem niezależnej wyroczni (§1) |
| Po korekcie: przypadki GPU-SAFE | 25/25 PASS, 0 naruszeń wyroczni (§9) |
| `test-virtio-pci` (procedura dzielona) | 223 przypadki, wszystkie rc=0, 0 FAIL (VIRTIO-R: 198) (§9) |
| Regresje GPU/ekran/R2/struktura | 15/15 PASS (§9) |
| Mutanty | 10: zabite 9 (7 asercją, 2 sanityzerem — oba potwierdzone także asercją bez LSan), 1 równoważny (§9) |
| Build produkcyjny | ELF `ceb878b3…`, stripped `7f482d29…`; koniec obrazu 0xDD4000 (+8 192 B), margines **180 224 B** (§10, §11) |
| Bramki | granica 0xE00000 PASS, pula PT 8 (maks. 8, 0 odrzuceń), W^X 124/0, R1B 201/0, stos 6 144/3 072 SUKCES, instrumentacja diag 0 |

## 1. Odtworzenie wady

**Wyrocznia** (`testy/gpu_wyrocznia_backingu.h`, wpięta w atrapę controlq `testy/test_virtio_pci.cpp`) modeluje stan
**urządzenia**, nie sterownika:
- które strony gościa są przyłączone do którego zasobu;
- które polecenia ATTACH czekają w kolejce niewykonane (avail ring poza licznikiem przetworzonych; po resecie urządzenia,
  status 0, kolejka jest porzucona);
- które strony sterownik już zwolnił.

Ta wyrocznia odróżnia zakończenie polecenia widziane przez sterownik od rzeczywistej zdolności urządzenia do dostępu
do pamięci. Reguły atrapy dla kolejnych poleceń:

| Reguła | Zachowanie atrapy |
|---|---|
| `OK` | wykonaj, odpowiedz |
| `ODRZUC` | nie wykonuj, odpowiedz błędem |
| `ODRZUC_PO_WYKONANIU` | przyłącz, mimo to odpowiedz `ERR_UNSPEC` (częściowe przyłączenie, którego spec. nie wyklucza) |
| `WYKONAJ_BEZ_ODPOWIEDZI` | wykonaj, bez wpisu w used ring |
| `WSTRZYMAJ` | polecenie zostaje w kolejce; wykona się później |
| `BEZ_FENCE` | odpowiedź bez echa flagi FENCE |
| `ZNIEKSZTALCONA` | zniekształcona długość odpowiedzi |
| `NIEOCZEKIWANA` | odpowiedź nieoczekiwanego typu |
| `OBCE_ID` | wpis used z identyfikatorem innego łańcucha |
| `NIEAKTUALNY_FENCE` | `fence_id` wcześniejszego polecenia |

Model urządzenia jest zgodny z QEMU `hw/display/virtio-gpu.c` (v8.2/master):
- ATTACH przyłącza wszystkie wpisy albo nic;
- DETACH i UNREF odłączają backing;
- odpowiedź na polecenie z FENCE niesie flagę FENCE, `fence_id` i `ctx_id`.

Naruszenie oznacza jedno z dwóch: zwolnienie strony przyłączonej lub objętej oczekującym ATTACH, albo przyłączenie strony już zwolnionej (opóźnione polecenie).

**Przebieg dowodowy** (`.brb-build/6s5a-gpu-safe/dowod-wady/`, `DOWOD-WADY.txt`):
- kopia `virtio_gpu.cpp@bf9605e` z jedną dopisaną zakładką testową `virtio_gpu_host_test_cursor_init` (diff w dowodzie);
- źródło produkcyjne nietknięte; testy bez `GPU_SAFE_API`;
- przebiegi `wykonanie-1` i `wykonanie-2` oznaczone `*.NIEWAZNY.txt` z powodu błędów fikstury (brak cursorq w buildzie hostowym, UNREF wykonany po odrzuconym DETACH, ten sam rozmiar drugiego modesetu, wyciek fikstury); obowiązuje `wykonanie-3`.

| Ścieżka | Przypadki z naruszeniem na `bf9605e` |
|---|---|
| 1 `free_stale_resource_locked` | `s1_has_error` (900 stron), `s1_detach_odrzucony`, `s1_detach_timeout`, `s1_detach_znieksztalcona`, `s1_detach_obce_id` |
| 2 `rollback_modeset_locked` | `s2_rollback_nierozstrzygniety`, `s2_rollback_has_error` (768 stron) |
| 3 `setup_framebuffer` / ATTACH | `s3_attach_timeout_wykonany`, `s3_attach_timeout_opozniony`, `s3_attach_odrzucony_po_wykonaniu`, `s3_attach_obce_id_i_znieksztalcona` |
| 4 `setup_framebuffer` / SET_SCANOUT | `s4_scanout_i_detach_nieudane` |
| 5 `cursor_init` (wycofanie) | `s5_kursor_attach_timeout` (4 strony) |

Przypadki bez naruszenia na `bf9605e` (zachowanie poprawne albo ryzyko niewidoczne w synchronicznym modelu QEMU):
- `s1_detach_nieoczekiwana`, `s1_detach_bez_fence`;
- `s3_attach_spozniony_w_terminie`, `s3_attach_odrzucony`;
- `s4_scanout_nieudany_detach_ok`, `s5_kursor_create_odrzucony`;
- `reset_niepotwierdzony`, `zwykly_cykl`.

## 2. Dowody źródłowe pięciu ścieżek (`bf9605e`, `virtio_gpu.cpp` sha `e052de00…`)

| Ścieżka | Kod przed korektą |
|---|---|
| `free_stale_resource_locked` (1236–1260) | przy `has_error` pomija DETACH; wynik DETACH ignorowany; `gpu_fb_free` bezwarunkowo |
| `rollback_modeset_locked` (1272–1289) | DETACH pomijany przy `has_error`, wynik ignorowany; `gpu_fb_free` bezwarunkowo; wynik `true` po przywróceniu pól |
| `setup_framebuffer`, porażka ATTACH (1459–1461) | `gpu_fb_free` natychmiast; timeout ATTACH traktowany jak odrzucenie |
| `setup_framebuffer`, porażka SET_SCANOUT (1472–1475) | DETACH wysłany, wynik ignorowany, `gpu_fb_free` |
| `cursor_init`, porażka create/attach (1133–1140) | DETACH pomijany przy `has_error`, wynik ignorowany, `gpu_fb_free` |

Zasięg produkcyjny:
- `grafika.cpp:4562` → `setup_framebuffer`;
- `ekran.cpp:89,123,144` → `free_stale_resource` i `rollback_modeset`;
- `cursor_init` z `virtio_gpu_init`.

Poprawne już przed korektą:
- `virtio_gpu_reset`: zwalnia tylko po potwierdzonym resecie;
- `cursor_release_locked`: wołane tylko z resetu.

Dodatkowo wykryte i domknięte:
- `virtio_gpu_init` zerował slot (`gpu_secure_zero`) bez sprawdzenia nierozwiązanego backingu;
- `virtio_gpu_reset_all` zerował licznik slotów.

## 3. Kontrakt własności backingu

Wspólna polityka w `virtio_gpu.cpp` (sekcja „6-S.5a-GPU-SAFE”) i typy w `virtio_gpu.h`:
- `GpuBackingStan { PUSTY, DOSTEP_MOZLIWY, ODMOWA_PMM }`;
- `VirtioGpuBacking { stan, resource_id, vaddr, frames, pages, mem_entries, nr_entries }`;
- tablica `backing_zatrzymane[4]` w `VirtioGpuDriver`, lokalnie u właściciela (bez globalnej kwarantanny);
- liczniki rozdzielone: `backing_licznik_zatrzymane`, `backing_licznik_zwolnione`, `backing_licznik_odmowy`.

**Retained ownership is not successful release.**

Stany logiczne (dyrektywa) i ich realizacja:

| Stan | Realizacja |
|---|---|
| przydzielony, nigdy niewysłany | `GpuWynikKomendy::NIE_WYSLANA` dla ATTACH → zwolnienie od razu (urządzenie nie widziało łańcucha) |
| ATTACH potwierdzony | `POTWIERDZONA` (z echem fence) → backing aktywny |
| ATTACH odrzucony ostatecznie | `ODRZUCONA` z echem fence → spec. 5.7 nie wyklucza częściowego przyłączenia → **DETACH z fence**; zwolnienie tylko po jego potwierdzeniu, inaczej zatrzymanie |
| ATTACH nierozstrzygnięty | timeout, błąd kolejki, zniekształcona lub obca odpowiedź, brak echa fence → `NIEROZSTRZYGNIETA` → zatrzymanie |
| DETACH potwierdzony | odpowiedź OK z flagą FENCE i tym samym `fence_id`, dla jedynego łańcucha w locie (głowę i sekwencję sprawdza `try_pop`) → koniec dostępu → próba zwolnienia |
| DETACH wysłany lub nierozstrzygnięty | każdy inny wynik → zatrzymanie (`DOSTEP_MOZLIWY`) |
| reset potwierdzony | odczytany status 0 → jedna próba zwolnienia (§7) |
| zatrzymany | rekord z tożsamością: zasób, VA, ramki, liczba stron, wpisy SG, stan |
| próba fizycznego zwolnienia | `gpu_fb_free` → `bufor_grafiki_zwolnij_sprawdzone` (R2); `true` = zwolniony, `false` = rekord `ODMOWA_PMM` (§8) |

Zasady:
- `has_error` nigdy nie uprawnia do zwolnienia: przy `has_error` DETACH nie jest wysyłany, a backing przechodzi do zatrzymania;
- nieudany DETACH nigdy nie jest ignorowany;
- pola `old_*` z nierozwiązanym zasobem nie są nadpisywane: `setup_framebuffer` odmawia, gdy po sprzątaniu `old_resource_id != 0`;
- identyfikatory zasobów nie są używane ponownie, dopóki istnieje zatrzymanie: każdy nowy backing jest blokowany, więc naprzemienność 1/2 nie wraca do zasobu z nierozstrzygniętym poleceniem;
- **PHYSICAL IDENTITY IS NOT RELEASE AUTHORITY**: zwolnienie wymaga dowodu końca dostępu, nie samej znajomości ramek.

Warunki przed zwolnieniem (dyrektywa):

| Warunek | Jak jest spełniony |
|---|---|
| urządzenie nie ma już dostępu | potwierdzony DETACH z fence, brak wysyłki ATTACH albo potwierdzony reset |
| żadne oczekujące polecenie nie przywróci dostępu | kanał controlq ma jeden łańcuch w locie; DETACH wysyłany tylko w stanie IDLE; ATTACH także z fence (zakończony przed zwrotem) |
| zakończenie pasuje do polecenia i zasobu | głowa łańcucha (`try_pop`/`pop_used`) i `fence_id` polecenia nazywającego zasób |
| brak właściciela CPU | backing poza `fb_*`/`old_*`/`cursor_*` w chwili zwolnienia |
| autoryzacja R2 | `bufor_grafiki_zwolnij_sprawdzone` |

## 4. Semantyka zakończenia polecenia i wyciszenia

- `virtio_gpu_execute_locked` zwraca klasyfikację `GpuWynikKomendy` (`NIE_WYSLANA` / `POTWIERDZONA` / `ODRZUCONA` / `NIEROZSTRZYGNIETA`). Wynik zmienia się na `NIEROZSTRZYGNIETA` w chwili, gdy łańcuch trafił do avail ring. Dotychczasowa polityka odzyskiwania (miękki termin 500 ms, twardy 10 s, `TIMED_OUT_PENDING`, trwała awaria) jest bez zmian.
- ATTACH i DETACH backingu niosą `VIRTIO_GPU_FLAG_FENCE` i rosnący `backing_fence_id`. Specyfikacja (5.7): „The device MAY process controlq commands asynchronously and return them to the driver before the processing is complete”. Tylko polecenie z fence „MUST finish the processing before returning”. Dlatego **odpowiedź OK bez echa fence nie jest dowodem** (`s1_detach_bez_fence`), a nieaktualny `fence_id` też nie (`s1_detach_nieaktualny_fence`).
- Mottа dyrektywy i odpowiadające im przypadki:
  - ATTACH TIMEOUT IS NOT ATTACH REJECTION — `s3_attach_timeout_*`, mutant G2;
  - DETACH REQUEST IS NOT DETACH CONFIRMATION — `s4_scanout_i_detach_nieudane`, mutanty G1 i G9;
  - DEVICE STOP REQUEST IS NOT DMA QUIESCENCE — `reset_niepotwierdzony`, mutant G4.
- Opóźnione zakończenie po decyzji sterownika jest ignorowane (sterownik po twardym terminie już nie patrzy). Backing pozostaje zatrzymany do potwierdzonego resetu (`s1_detach_timeout`, `s3_attach_timeout_opozniony`: opóźniony ATTACH wykonany po rezygnacji sterownika nie sięga do pamięci zwolnionej).

## 5. Zmiana trybu i wycofanie

- **Zatwierdzenie** (`free_stale_resource`): DETACH z fence starego zasobu, UNREF (best effort), rozstrzygnięcie backingu. Pola `old_*` są czyszczone dopiero po przeniesieniu do rekordu.
- **Wycofanie**: SET_SCANOUT na stary zasób (wynik sprawdzany), DETACH z fence nowego, UNREF, rozstrzygnięcie. Stary zasób zawsze wraca jako aktywny, bo jego backing nigdy nie był odłączany. Wynik `true` tylko wtedy, gdy scanout wrócił (albo nie był ustawiony) i nowy backing został zwolniony; w przeciwnym razie `false`. Lokalne przywrócenie pól nie oznacza sukcesu.
- **`setup_framebuffer`**:
  - po sprzątaniu odmawia nowego backingu, gdy istnieje zatrzymanie lub nierozwiązany stary zasób;
  - porażka ATTACH lub SET_SCANOUT jest obsługiwana według §3.
- **Kursor**: `cursor_init` odmawia przy zatrzymaniu. Porażka create/attach jest obsługiwana według §3: CREATE odrzucony oznacza ATTACH niewysłany, więc zwolnienie natychmiastowe (`s5_kursor_create_odrzucony`).
- Zwykłe zachowanie modesetu, potwierdzenia, wycofania i kursora jest zachowane (`zwykly_cykl`; `test_virtio_gpu_confirmation_lifecycle_and_injected_failures` i cała regresja virtio-pci PASS). Wywołujący w `ekran.cpp` i `grafika.cpp` są bez zmian.

## 6. Pojemność zatrzymań

Pojemność `VIRTIO_GPU_BACKING_ZATRZYMANE_MAKS = 4` wynika z osiągalnych stanów, nie z dowodu 4 deskryptorów DMA (VIRTIO-R):
- jednocześnie istnieją co najwyżej 4 backingi: bieżący, stary, nowy/oczekujący i kursor;
- po pierwszym zatrzymaniu każdy nowy backing jest blokowany (`setup_framebuffer`, `cursor_init`);
- każdy rekord pochodzi więc z backingu istniejącego wcześniej;
- przy zatrzymaniu pole `old` jest puste (zatrzymanie starego czyści `old`; wycofanie przenosi `old` do bieżącego; porażka `setup` następuje przed krokiem 8). Po resecie potrzeba więc najwyżej 3 dodatkowych rekordów: bieżący, kursor i ewentualnie stary, gdy zatrzymań nie było.

Blokada mechaniczna: każda operacja, która mogłaby utworzyć rekord, sprawdza miejsce przed rozpoczęciem (`free_stale`, `rollback`, `cursor_release`, rekordy po resecie). Bez miejsca niczego nie zwalnia ani nie nadpisuje i zwraca porażkę (`test_gpu_safe_pelna_struktura`: wymuszona pełna struktura → stary zasób nietknięty, brak DETACH, wycofanie i nowy backing odmówione, reset bez zmian backingu, rekordy nienaruszone).

Dodatkowe ograniczenia:
- brak globalnej kwarantanny;
- `virtio_gpu_init` odmawia restartu, gdy slot ma rekordy albo backing pozostawiony po niepotwierdzonym resecie, i nie zeruje tych metadanych;
- `virtio_gpu_reset_all` nie zwalnia slotów z rekordami i nie resetuje ponownie slotu z rekordem terminalnym.

## 7. Zachowanie po potwierdzonym resecie

Wykorzystana istniejąca procedura `virtio_gpu_reset`: zapis statusu 0 i potwierdzenie przez odczyt 0 w ciągu 100 ms. **Żądanie resetu nie jest potwierdzonym resetem**: niepotwierdzony reset oznacza `has_error`, cały backing zostaje, wynik `false`, a `init` odmawia restartu.

Kolejność:

1. blokada nowych operacji: istniejąca bramka `quiescing`/`initialized`;
2. wyłączenie scanoutu, DETACH i UNREF best effort, wyłączenie MSI-X;
3. reset i potwierdzenie;
4. **backing**: rekordy `DOSTEP_MOZLIWY` → dokładnie jedna próba zwolnienia każdego; potem stary, kursor, bieżący;
5. bufor kursora i kolejki, `cmd_dma`;
6. publikacja stanu.

Przy rekordach slot zachowuje powiązanie z urządzeniem (`drv->dev`).

**CONFIRMED RESET IS NOT AUTHORIZATION TO RETRY TERMINAL PMM RELEASE**: rekordy `ODMOWA_PMM` nigdy nie są ponawiane (mutant G7).

Ograniczenie specyfikacji: status 0 oznacza, że urządzenie nie korzysta z kolejek. Wprost nie mówi o zaprzestaniu DMA do buforów. Przyjęte jako kontrakt projektu (ten sam co w VIRTIO-R).

## 8. Obsługa wyniku fizycznego zwolnienia

- Produkcja: `gpu_fb_free` → `bufor_grafiki_zwolnij_sprawdzone(va)` (R2).
  - Porażka oznacza slot terminalny: ramki są zachowane i nigdy nie wracają do puli; kolejne wywołania zwracają `false` bez ponowienia.
  - W GPU-SAFE każda porażka tworzy rekord `ODMOWA_PMM` z pełną tożsamością (tablice `frames`/`mem_entries` nie są zwalniane) i zwiększa `backing_licznik_odmowy`. Wynik resetu to wtedy `false`.
- Host: `host_fb_free_wynik` modeluje wynik (zbiór VA z wymuszoną odmową, licznik prób per VA); każde udane zwolnienie jest sprawdzane przez wyrocznię.
- **Granica pokrycia:** w `test-virtio-pci` backing alokuje `host_fb_alloc` (fałszywe PA), a nie `bufory_grafiki` z PMM. Produkcyjna semantyka `bufor_grafiki_zwolnij_sprawdzone` i terminalnych slotów jest pokryta niezmienionym `test-6s5a-boot-safe-r2-host` (1181/0) i strukturą R2 (24/0). Rozliczenie PMM/DMA dla deskryptorów VirtIO pokrywają przypadki VIRTIO-R w tej samej binarce.

## 9. Testy i mutanty

### Przypadki GPU-SAFE (`testy/test_gpu_safe.inc`, produkcyjny sterownik, atrapa urządzenia, każdy w osobnym procesie)

| Wymaganie dyrektywy | Przypadek |
|---|---|
| ATTACH, potem DETACH | `zwykly_cykl`, `s4_scanout_nieudany_detach_ok` |
| ostateczne odrzucenie ATTACH | `s3_attach_odrzucony` (DETACH z fence → zwolnienie), `s3_attach_odrzucony_po_wykonaniu` (DETACH odrzucony → zatrzymanie) |
| timeout ATTACH, urządzenie przyłączyło | `s3_attach_timeout_wykonany` |
| timeout ATTACH, polecenie niewykonane | `s3_attach_timeout_opozniony` (+ późne wykonanie) |
| późne zakończenie ATTACH | `s3_attach_spozniony_w_terminie`, `s3_attach_timeout_opozniony` |
| odrzucony DETACH | `s1_detach_odrzucony` |
| timeout DETACH z backingiem dostępnym | `s1_detach_timeout`, `s2_rollback_nierozstrzygniety` |
| zniekształcona lub nieoczekiwana odpowiedź | `s1_detach_znieksztalcona`, `s1_detach_nieoczekiwana`, `s3_attach_obce_id_i_znieksztalcona` |
| nieaktualne zakończenie innego polecenia lub zasobu | `s1_detach_obce_id`, `s1_detach_nieaktualny_fence`, `s1_detach_bez_fence` |
| porażka SET_SCANOUT, potem nieudany DETACH | `s4_scanout_i_detach_nieudane` |
| `has_error` przed sprzątaniem | `s1_has_error_przed_sprzataniem`, `s2_rollback_has_error` |
| wycofanie z nierozwiązanym nowym backingiem | `s2_rollback_nierozstrzygniety` |
| porażka inicjalizacji kursora | `s5_kursor_attach_timeout`, `s5_kursor_create_odrzucony` |
| reset niepotwierdzony | `reset_niepotwierdzony` (+ brak restartu) |
| reset potwierdzony, potem udane zwolnienie | `s1_has_error_przed_sprzataniem`, `s1_detach_timeout`, `pojemnosc_i_blokada` |
| reset potwierdzony, potem odmowa | `reset_potwierdzony_odmowa_pmm` |
| powtórne sprzątanie | `reset_potwierdzony_odmowa_pmm` (drugi reset, `reset_all`: jedna próba) |
| brak nadpisania metadanych | `s1_has_error` (`old_*` przeniesione), `reset_potwierdzony_odmowa_pmm`, `pelna_struktura` |
| brak restartu z nierozwiązanym backingiem | `reset_potwierdzony_odmowa_pmm`, `reset_niepotwierdzony` |
| pojemność | `pojemnosc_i_blokada`, `pelna_struktura` (blokada mechaniczna) |
| zwykły cykl życia | `zwykly_cykl` |

Każdy przypadek sprawdza także:
- brak zwolnienia przy możliwym dostępie urządzenia (wyrocznia: `przy_zwolnieniu`);
- że opóźnione polecenie nie sięga pamięci zwolnionej (wyrocznia: `wykonaj`);
- rozdzielenie zatrzymań od zwolnień (liczniki).

### Wyniki

| Przebieg | Wynik |
|---|---|
| `vpci/po-2` (kod sterownika końcowy; testy przed dodaniem `s1_detach_nieaktualny_fence`) | GPU-SAFE 24/24, 0 naruszeń; virtio-pci dzielone 222/222 rc=0, 221 PASS / 0 FAIL (1 przypadek warunkowy bez uruchomienia — ten sam co w VIRTIO-R); skan instrukcji uprzywilejowanych 0 |
| `vpci/po-3` (źródła końcowe, tożsamości z `zrodla-po.txt`) | patrz §9a |
| `reg/regresja-1` (sekwencyjnie, szczyt 555 MiB) | `test-gpu-quiesce-host`, `test-display-geometry-host`, `test-splash-production-path`, `test-virtio-input-forensic-host`, `test-input-init-locks`, `test-compositor-cursor`, `test-cursor-host`, `test-display-snapshot-host`, `test-display-mode-policy`, `test-splash-first-frame`, `test-6s5a-boot-safe-r2-host` (1181/0), struktura R (36/0), R2 (24/0), VIRTIO-R, składnia jądra `virtio_gpu.cpp`/`ekran.cpp`/`grafika.cpp` — **15/15 PASS** |

Pozostałe przebiegi:
- `vpci/po-1/gpu-safe-1` NIEWAZNY: artefakt wyroczni (skaner oczekujących ATTACH nie uwzględniał resetu urządzenia); poprawiony model.
- `po-2/link` (1) NIEWAZNY: brak obiektów.

### §9a. Przebieg końcowy po-3

Binarka `test-virtio-pci` sha `91366b55…`, źródła = `zrodla-po.txt`:
- procedura dzielona: **223 przypadki, wszystkie rc=0, 222 PASS / 0 FAIL**; 1 przypadek warunkowy bez uruchomienia (`test_input_activation_emergency_exception_record`), ten sam co w VIRTIO-R `osobno-5` (198/197);
- maks. RSS 329 336 KiB, szczyt obciążenia 99 MiB;
- skan instrukcji uprzywilejowanych 0;
- GPU-SAFE 25/25, **0 naruszeń wyroczni**.

`reg/regresja-2` powtórzyła cele włączające fiksturę (`test-splash-production-path`, `test-display-geometry-host`, `test-virtio-input-forensic-host`) na źródłach końcowych: 3/3 PASS. Szczyty obciążenia: regresja-1 555 MiB, regresja-2 556 MiB; swap 0.

### Mutanty (`narzedzia/brb/mutanty_gpu_safe.py`, `.brb-build/6s5a-gpu-safe/mutanty/`)

Wyrocznie mutantów:
- **V**: `test-virtio-pci` z przebudowaną jednostką `virtio_gpu.cpp`; przypadki GPU-SAFE oraz `confirmation_lifecycle`;
- **K**: składnia jądra.

Błąd kompilacji, TIMEOUT i błąd infrastruktury nie są wykryciem.

| Mutant | Własność | Wynik |
|---|---|---|
| G1 ignorowany błąd DETACH | DETACH request ≠ confirmation | ZABITY (asercja + naruszenie wyroczni) |
| G2 timeout = odrzucenie ATTACH | — | ZABITY (naruszenie) |
| G3 zwolnienie przy `has_error` | — | ZABITY (naruszenie) |
| G4 żądanie resetu = potwierdzenie | — | ZABITY (`reset_niepotwierdzony`) |
| G5 utrata tożsamości zatrzymania | — | ZABITY-SANITYZER; behawioralnie bez LSan: asercja `gs_zatrzymany` |
| G6 nadpisanie slotu terminalnego (`init` bez kontroli) | — | ZABITY-SANITYZER; behawioralnie: asercja |
| G7 ponowienie terminalnego zwolnienia | — | ZABITY (licznik prób = 2) |
| G8 obce zakończenie przyjęte (`popped != head` usunięte) | — | PRZEŻYŁ — **równoważny**: przy jednym łańcuchu w locie `virtqueue_pop_used` odrzuca każdy identyfikator, który nie jest przydzieloną głową (−3 → `Corrupt`); kontrola nadmiarowa |
| G9 brak echa fence przyjęty | — | ZABITY (`s1_detach_bez_fence`) |
| G10 nieaktualny `fence_id` przyjęty | stale completion | ZABITY (`s1_detach_nieaktualny_fence`) |

Kampanie:
- `mutanty-1`: 9 mutantów (wynik w `mutanty/wyniki-1.json`);
- `mutanty-2`: G1–G10 z potwierdzeniem behawioralnym (`mutanty/wyniki.json`);
- linia bazowa V/K: PASS.

## 10. Tożsamości artefaktów

| Pozycja | Wartość |
|---|---|
| HEAD | `bf9605e057e8e8c7e0a5a2d2f8d4d2f9a4663c84` |
| `virtio_gpu.cpp` przed / po | `e052de00…` / `6099c2f6…` |
| `virtio_gpu.h` przed / po | `439f64ed…` / `df2beff5…` |
| `test_virtio_pci.cpp` przed / po | `cd04347e…` / `ae3e2afe…` |
| `ekran.cpp`, `grafika.cpp`, `bufory_grafiki.cpp` | bez zmian (`48adee2e…`, `b8759e05…`, `512931ff…`) |
| Drzewo produkcyjne | `prod-src` = `git archive HEAD` (poza uruchamiaczem) + nakładka 6 plików (`prod-nakladka.sha256`) |
| ELF `prod-6s5a-gs.elf` | `ceb878b36009c605e6d9bcd747c99130789ac0130e6751716aca1f7a42866e46` (14 979 672 B) |
| stripped | `7f482d29734378590d00fc95b8003a57f4da5b4c8679aed2a7f4272cef76c699` (9 614 832 B) |
| VIRTIO-R (odniesienie, tylko odczyt) | ELF `d0a06e8f…`, stripped `169a93c0…` |

Pełne listy: `zrodla-przed.txt`, `zrodla-po.txt`, `prod/skroty.txt`.

## 11. Przyrost i margines

| Pozycja | VIRTIO-R | GPU-SAFE | Δ |
|---|---|---|---|
| `__kernel_end` | 0xDD2000 | **0xDD4000** | +8 192 B (zaokrąglenie strony) |
| margines do 0xE00000 | 188 416 B | **180 224 B** | −8 192 B |
| `.text` | 1 268 848 | 1 271 648 | +2 800 |
| `.rodata` | 523 248 | 524 208 | +960 |
| `.bss` | 3 833 488 | 3 834 448 | +960 (`g_gpu_drivers` 0x920 → 0xCC0 = 4 sloty × 232 B) |
| okno PT | 0xCD2000 | 0xCD4000 | maks. 8 PT dla obu, odrzuceń 0 (10 496 baz; histogram GS {6: 51, 7: 3 305, 8: 7 140}) |

Bramki:
- granica 0xE00000 PASS (`pt/granica-obrazu.json`);
- pula PT 8: `static_assert` w źródle;
- W^X z ELF 124/0;
- R1B 201/0 (skan 0);
- stos: twardy limit 6 144 i ostrzeżenie 3 072, SUKCES; 39 funkcji > 3 072 B — lista identyczna z VIRTIO-R; maks. 5 536 B;
- największa ramka w `virtio_gpu.cpp`: `virtio_gpu_init` 752 B;
- ostrzeżenia kompilatora 29 (jak VIRTIO-R);
- instrumentacja diagnostyczna: napisy 0, makra 0, symbole 12 (identycznie jak VIRTIO-R);
- zakładki hosta GPU w ELF: 0; `BURSZTYN_*_HOST_TEST` w budowie: 0.

Bez zmian: rozmiar `DmaBuffer`, struktury xHCI, granica obrazu, pula PT, przerwa Ring 3 (`RING3_BASE` 0x1000000, strażnik 0x200000 w bramce granicy).

## 12. Ograniczenia i blokery

| # | Ograniczenie | Status |
|---|---|---|
| O1 | Echo FENCE/`fence_id` jest wymagane do potwierdzenia ATTACH/DETACH. QEMU je zapewnia (`virtio_gpu_ctrl_response`, v8.2/master — odczytane). Zachowanie natywne (crosvm, cloud-hypervisor, inne) **niezweryfikowane**. Urządzenie bez echa → każdy modeset kończy się zatrzymaniem i blokadą nowych backingów do resetu (bezpieczne, ale funkcjonalnie degradujące) | do weryfikacji natywnej |
| O2 | Specyfikacja nie mówi wprost, że status 0 kończy DMA do buforów; przyjęte jako kontrakt projektu (jak VIRTIO-R) | ograniczenie kontraktu |
| O3 | Kontrakt zakłada porządek przetwarzania controlq dla poleceń z fence (fenced DETACH po fenced ATTACH). QEMU przetwarza cmdq sekwencyjnie; specyfikacja nie gwarantuje kolejności ogólnie (2.6) | ograniczenie kontraktu |
| O4 | Atrapa urządzenia i alokacja backingu na hoście (fałszywe PA); semantyka PMM/R2 pokryta osobnymi testami (§8). Reset urządzenia w QEMU nie odczytany dosłownie przez subagenta (fragment poza pobraną częścią pliku) | HOST PASS IS NOT NATIVE PASS |
| O5 | Zatrzymany backing (do 4 × ≤ 64 MiB) pozostaje do potwierdzonego resetu; rekord `ODMOWA_PMM` do restartu systemu (ścieżka odzysku = 6-S.5b, niewdrożona) | świadome |
| O6 | UNREF po niepotwierdzonym DETACH wysyłany best effort; jego wynik nie wpływa na zwolnienie (spec. milczy o backingu przy UNREF) | świadome |
| O7 | Mutant G8 równoważny (§9) | udokumentowane |

Blokerów dla akceptacji hostowej brak. Weryfikacja natywna nie była w zakresie (zakaz QEMU/KVM/TCG).

## 13. Zaktualizowane wymagania zgodności V6 (nota, bez portu nakładki)

GPU-SAFE zmienia wyłącznie `virtio_gpu.cpp`/`.h`. Nie dotyka `kernel.cpp`, `pmm.cpp`, VMM ani kotwic nakładki r5 (próba r5 zawodzi na kotwicy `ZwolnijRamke` w PMM, niezależnie od GPU).

Ustalenia V6 zachowane jako wymagania:
- `Diag6s4::obraz` → 128 stron PMM przydzielanych po publikacji HHDM;
- fikstura obcego wskaźnika pozostaje osobnym obiektem lokalnym obrazu;
- backing `obraz` inicjalizowany przed `Diag6s4::przebieg`;
- rejestrator obserwuje rzeczywiste wyniki `PmmZwolnijRamke`/`PmmZwolnijCiagleRamki` bez podwójnego liczenia wrapperów zgodności;
- 3 385 to linia bazowa, nie dowód nowego wolumenu;
- pojemność parkowania 8 i maks. 4 żywe deskryptory DMA bez zmian.

Nowe dla V6:
- (a) zwolnienia backingu GPU zmieniają moment, nie mechanizm: zatrzymany backing nie generuje wywołań `PmmZwolnijRamke` do potwierdzonego resetu, potem jedna próba na stronę przez `bufor_grafiki_zwolnij_sprawdzone`;
- (b) rekordy `ODMOWA_PMM` nie generują ponowień — rejestrator nie powinien oczekiwać drugiej próby;
- (c) polecenia z fence nie dodają operacji PMM/DMA;
- (d) przyrost obrazu +8 192 B zmniejsza margines do 180 224 B — budżet nakładki V6 liczyć od tej wartości;
- (e) `VirtioGpuDriver` zmienił układ (ODR): nakładka musi być budowana pełnym przebiegiem.

Port nakładki nie był wykonywany; V6 nie wznowiono automatycznie.

## 14. Pełny wykaz zmienionych plików

| Plik | Zmiana |
|---|---|
| `sterowniki/virtio/virtio_gpu.cpp` | klasyfikacja wyniku polecenia; ATTACH/DETACH z fence; wspólna polityka rozstrzygnięcia i zatrzymania; korekta 5 ścieżek; reset (kolejność, jedna próba, rekordy terminalne, zachowanie `dev`); kontrola `init`; `reset_all`; zakładki hosta (`#ifdef BURSZTYN_VIRTIO_HOST_TEST`) |
| `sterowniki/virtio/virtio_gpu.h` | `GpuBackingStan`, `VirtioGpuBacking`, `VIRTIO_GPU_BACKING_ZATRZYMANE_MAKS`, `GPU_SAFE_API`; pola zatrzymań i liczników w `VirtioGpuDriver` |
| `testy/test_virtio_pci.cpp` | wpięcie wyroczni w atrapę controlq (reguły, echo fence, skutki wykonania, reset); `host_fb_free_wynik`; skaner oczekujących ATTACH; rejestracja przypadków |
| `testy/gpu_wyrocznia_backingu.h` (nowy) | niezależna wyrocznia urządzenia |
| `testy/test_gpu_safe.inc` (nowy) | 25 przypadków GPU-SAFE |
| `narzedzia/brb/mutanty_gpu_safe.py` (nowy) | kampania mutacyjna |
| `docs/brb/faza-6-s-5a-gpu-safe.md` (nowy) | ten raport |

Niezmienione:
- `ekran.cpp`, `grafika.cpp`, `bufory_grafiki.cpp`, PMM, VMM, xHCI, `DmaBuffer`, Makefile;
- raport V6 BLOCKED (`docs/brb/faza-6-s-5a-kvm3-przygotowanie-v6.md`, nieśledzony) — werdykt nienadpisany;
- historyczne katalogi `.brb-build` (tylko odczyt).

Dowody: `.brb-build/6s5a-gpu-safe/` (`zrodla-przed.txt`, `zrodla-po.txt`, `dowod-wady/`, `vpci/po-1…po-3`, `reg/`, `mutanty/`, `prod/`, `elf/`, `pt/`, logi uruchamiacza).

**Prośba o akceptację właściciela.** Etap zatrzymany po weryfikacji hostowej.
