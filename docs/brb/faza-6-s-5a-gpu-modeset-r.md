# Faza 6-S.5a-GPU-MODESET-R — tożsamość zasobu VirtIO-GPU w transakcji modesetu

**Klasyfikacja inżynierska: DEFECT CONFIRMED AND CORRECTED HOST VERIFIED.**

| Pozycja | Wartość |
|---|---|
| Defekt | potwierdzony wykonawczo na niezmienionym sterowniku: po wycofaniu w kroku 0 ATTACH trafia do identyfikatora usuniętego przez UNREF (bez udanego CREATE tej tożsamości) |
| Poprawka | `sterowniki/virtio/virtio_gpu.cpp` (+12/−1): ponowna ocena stanu po wycofaniu oraz tożsamość zamiast wymiarów w `virtio_gpu_cmd_resource_create_2d` |
| Wyrocznia | minimalne rozszerzenie `testy/gpu_wyrocznia_backingu.h` o model istnienia zasobów (włączany jawnie) |
| Testy ukierunkowane | baza 8 PASS / 6 FAIL → poprawka **14/14 PASS** |
| `test-virtio-pci` (procedura dzielona) | baza 231/237 (wszystkie 223 dawne PASS, 6 nowych FAIL) → poprawka **237/237**, 0 naruszeń wyroczni |
| GPU-DESKTOP-OWN-R | **16/16 PASS** (ochrona pulpitu bez zmian) |
| Mutacje | **6/7 WYKRYTE**, 1 PRZEŻYŁ (równoważny z konstrukcji, §12) |
| Budowa produkcyjna | GCC 13, `make -j1`, rc=0; weryfikacja **13/13 PASS**; margines obrazu **172 032 B** (bez zmian) |
| GPU1 | nie przebudowany; nakładka stosuje się bez zmian (15/15 kotwic dokładnie raz) |
| QEMU / KVM / TCG | **0 uruchomień** |
| Weryfikacja natywna | **NIE WYKONANA** (HOST PASS IS NOT NATIVE PASS) |
| Commit, push, gałąź | brak |

Przestrzeń dowodów: `.brb-build/6s5a-gpu-modeset-r/` (inwentarz końcowy `inwentarz-gpu-modeset-r.sha256`).

---

## 1. Linia bazowa repozytorium i tożsamości produkcji

- HEAD = `origin/feature/bootloader` = `db919426ecfd409d680550dd9c8b3e9af681b6f1` („fix(gpu): ochrona czasu zycia backbuffera pulpitu VirtIO-GPU (6-S.5a)”); rodzic `1f552ad0dae4ce7f83e55230addc34ca85492e6f` (zgodnie z dyrektywą). Drzewo czyste przed implementacją.
- Commit `db91942` zawiera dokładnie 5 zatwierdzonych plików GPU-DESKTOP-OWN-R (tryb 100644, 3 dodane + 2 zmienione); każdy blob = skrót `REPO:` z inwentarza DESKTOP-OWN-R. Brak innych zmian produkcyjnych i zmian trybów.
- `db91942` jest bieżącą linią produkcyjną; artefakty `prod-6s5a-gdo.elf` `1ff7343f…` i `.stripped` `bf142a32…` zachowane i zgodne (§16).

## 2. Lokalizacje (bieżące numery linii)

| Element | Lokalizacja |
|---|---|
| `virtio_gpu_cmd_resource_create_2d` (wczesny powrót) | `sterowniki/virtio/virtio_gpu.cpp:740–772` (warunek przed: `:751`; po: `:751–754`) |
| `virtio_gpu_cmd_resource_attach_backing_wynik` / `_attach_backing` | `:786–834` / `:836–843` |
| `virtio_gpu_free_stale_resource_locked` / `_free_stale_resource` | `:1380–1405` / `:1407–1414` |
| `virtio_gpu_rollback_modeset_locked` | `:1419–1473` (bez zmian) |
| `virtio_gpu_rollback_modeset` | `:1475–1479` (bez zmian) |
| `virtio_gpu_setup_framebuffer` | `:1511`; wczesny powrót `:1517`; krok 0 `:1532–1544`; blokada zatrzymań `:1547`; wybór id `:1574`; CREATE `:1580`; ATTACH `:1622`; ścieżka błędu ATTACH `:1623–1634` |
| wołający `setup_framebuffer` | `virtio_gpu_init` `:2102/:2110`; testy trybu `virtio_gpu_test_runtime_modeset` (pętle `setup_framebuffer` do `:2850`); `grafika_zmien_sprzet` (`sterowniki/grafika/grafika.cpp:4573`, za ochroną pulpitu `:4562–4572`) |
| inne wołanie `create_2d` | kursor `CURSOR_RESOURCE=3` (`:1269`) |

## 3. Analiza transakcji i własności

Wybór identyfikatora jest naprzemienny (`new_res_id = (resource_id == 1) ? 2 : 1`), więc nowy zasób dostaje identyfikator poprzedniego „drugiego” zasobu. Krok 0 (`:1532`) dla `old && initial_scanout_pending && !old_scanout_pending` wycofuje aktywny zasób B: DETACH z fence, UNREF, rozstrzygnięcie backingu (zwolnienie tylko po potwierdzonym DETACH) i przywrócenie A jako aktywnego (`resource_id = old_resource_id`, wymiary A, `scanout_set = true`). Następnie transakcja jest kontynuowana **bez ponownej oceny**: wczesny powrót „aktywny już ma żądane wymiary” (`:1517`) był sprawdzony przed krokiem 0, gdy aktywny był B.

Sekwencja dyrektywy A–H (żądanie wymiarów A):

| Krok | Stan sterownika | Polecenie / skutek urządzenia |
|---|---|---|
| A–C | aktywny B=2 (pending), old A=1 (potwierdzony scanout) | — |
| D | `setup(wymiary A)`: `:1517` nie zachodzi (aktywny B ma inne wymiary) | — |
| E–F | krok 0: wycofanie; aktywny := A=1; B zwolniony | `DETACH(2)=OK`, `UNREF(2)=OK` (zasób 2 usunięty) |
| G | `new_res_id = 2`; `create_2d(2, wymiary A)` zwraca `true` **bez CREATE**, bo *aktywny* (A=1) ma te wymiary | brak CREATE |
| H | ATTACH backingu do id 2 | `ATTACH(2)=ERR_INVALID_RESOURCE_ID` |
| skutek | odrzucony ATTACH → DETACH z fence → odpowiedź błędu (nie potwierdzenie) → backing **zatrzymany**; `backing_zatrzymanych=1` blokuje każdy kolejny modeset do potwierdzonego resetu | `DETACH(2)=ERR…`, `UNREF(2)=ERR…` |

Przyczyna: **kombinacja** (a) wczesnego powrotu w `create_2d` opartego wyłącznie na wymiarach *aktywnego* zasobu, a nie na tożsamości żądanego identyfikatora (równe wymiary traktowane jako tożsamość), oraz (b) braku ponownej oceny stanu transakcji po wycofaniu, które zmieniło aktywny zasób. Identyfikator 2 nie jest sam w sobie „nieaktualny” — jego ponowne użycie po potwierdzonym UNREF jest poprawne (przypadek C); błędem jest ATTACH bez udanego CREATE tej tożsamości.

Własność pamięci w bazie: B zwolniony poprawnie (potwierdzony DETACH); nowy backing nigdy nie był przyłączony (ATTACH odrzucony), lecz — zgodnie z GPU-SAFE (odpowiedź błędu nie dowodzi braku skutków) — pozostaje zatrzymany. Brak zapisu po zwolnieniu i brak zwolnienia stron dostępnych dla urządzenia; skutkiem jest **utrata dostępności modesetu** (fail closed do resetu) i polecenia do nieistniejącego zasobu.

## 4. Osiągalność

| Wołający | Osiągalność warunku kroku 0 | Ocena |
|---|---|---|
| `grafika_zmien_sprzet` (pulpit) | od `db91942` ochrona publikuje B albo odmawia przed `setup_framebuffer` — krok 0 nie wykonuje się | **nieosiągalne** (wnioskowanie źródłowe + 16/16 DESKTOP-OWN-R; przypadki `cofnij-nieudane`, `powrot-do-wymiarow-A` odmawiają przed sterownikiem) |
| `virtio_gpu_init` | pierwszy modeset `resource_id=0`, brak `old` (fallback 640x480 też bez `old`) | **nieosiągalne** |
| `virtio_gpu_test_runtime_modeset` (tylko `tryb_testowy`, `kernel.cpp:3787`) | `prepare_only=false`, ale `defer_scanout` przy inicjalizacji prezentacji ustawia pending; po potwierdzeniu scanoutu klatką startową i kolejnym oczekującym zasobie warunek może zajść, a pętla wraca do wymiarów początkowych | **warunkowo osiągalne** (wnioskowanie źródłowe, zależne od kolejności klatek startu; nie wykonano natywnie) |
| bezpośrednie API sterownika | — | **osiągalne** (wykonawczo, §5) |

Wniosek: w produkcyjnej ścieżce pulpitu defekt jest utajony (zamaskowany ochroną GPU-DESKTOP-OWN-R), w trybie testów automatycznych warunkowo osiągalny, w kontrakcie API sterownika — osiągalny i potwierdzony.

## 5. Odtworzenie wykonawcze na niezmienionym sterowniku

Binarka bazowa `test-virtio-pci` (`2437c27b…`) zbudowana z blobu HEAD `virtio_gpu.cpp` (`6099c2f6…`) i rozszerzonych testów (te same źródła testów co w budowie poprawionej — porównanie `zrodla.sha256`). Przebieg `gmr-reprodukcja-bazowa-1` (`reprodukcja/bazowa-1.{tsv,szczegoly}`), produkcyjne ścieżki wysyłania poleceń sterownika na atrapie controlq:

```
[STAN] przed: aktywny=2(UTWORZONY-PRZYLACZONY) 1024x768 pending=1 old=1(UTWORZONY-PRZYLACZONY) zatrzymanych=0 scanout_urz=1 backingi=2
[SLAD] zadanie wymiarow A: DETACH(2)=OK UNREF(2)=OK ATTACH(2)=ERR_INVALID_RESOURCE_ID DETACH(2)=ERR_INVALID_RESOURCE_ID UNREF(2)=ERR_INVALID_RESOURCE_ID
[STAN] po:    aktywny=1(UTWORZONY-PRZYLACZONY) 1280x720 pending=0 old=0 zatrzymanych=1 scanout_urz=1 backingi=2 zwolnien=1
              attach_nieistn=1 komend_nieistn=3 naruszen=1
[FAIL] brak ATTACH do nieistniejacego zasobu
[STAN] create_2d(7, wymiary aktywnego 1280x720) = 1, CREATE wyslanych=0, zasob 7: NIGDY-NIEUTWORZONY
```

Zarejestrowane: tożsamości zasobów (A=1, B=2, nowy=2), wymiary (A 1280x720, B 1024x768), kolejność poleceń, odpowiedzi urządzenia (model), backingi (2 żywe po zdarzeniu: A i zatrzymany nowy; 1 zwolnienie: B), stan końcowy sterownika (aktywny A, `backing_zatrzymanych=1`) i własności (nowy backing w zatrzymaniu `DOSTEP_MOZLIWY`). Odpowiedzi `ERR_INVALID_RESOURCE_ID` pochodzą z **modelu** wg źródła QEMU, nie z obserwacji natywnej.

## 6. Zmiany wyroczni urządzenia

`testy/gpu_wyrocznia_backingu.h` (+80): opcjonalny model istnienia zasobów `model_zasobow` (domyślnie wyłączony — 223 dawne przypadki bez zmian zachowania; baza 223/223). Stany: **nigdy nieutworzony** (brak wpisu), **utworzony**, **utworzony z backingiem** (`przylaczone`), **usunięty** (UNREF lub potwierdzony reset), **nieokreślony dla sterownika** (komenda wykonana bez odpowiedzi). Semantyka wg `hw/display/virtio-gpu.c` (`virtio_gpu_find_resource`): CREATE id 0 lub istniejącego → `ERR_INVALID_RESOURCE_ID` bez skutku; ATTACH/DETACH/UNREF/SET_SCANOUT(id≠0)/TRANSFER/FLUSH nieistniejącego → `ERR_INVALID_RESOURCE_ID` bez skutku; ATTACH do zasobu z backingiem → `ERR_UNSPEC`; UNREF usuwa zasób i backing. **ATTACH bez udanego CREATE tej tożsamości jest naruszeniem** niezależnie od istnienia alokacji backingu. Dodatkowo: zasób ostatniego udanego SET_SCANOUT, liczniki i ślad poleceń.

`testy/test_virtio_pci.cpp` (+30/−2): wpięcie `sprawdz_zasob` przed skutkiem komendy w atrapie controlq (błąd → brak skutku, odpowiedź błędu z echem fence jak w QEMU), oznaczanie komend bez odpowiedzi, `static_assert` przesunięć `resource_id` w strukturach poleceń, rejestracja 14 przypadków.

## 7. Poprawka

```cpp
// virtio_gpu_cmd_resource_create_2d
-    if(drv->resource_id&&drv->fb_vaddr&&drv->fb_width==width&&drv->fb_height==height)
+    if(drv->resource_id==resource_id&&drv->resource_created&&drv->fb_vaddr&&drv->fb_width==width&&drv->fb_height==height)
         return true;

// virtio_gpu_setup_framebuffer, krok 0
+    const uint32_t przywracany=drv->old_resource_id;
     if(drv->old_resource_id&&drv->initial_scanout_pending&&!drv->old_scanout_pending) {
         if(!virtio_gpu_rollback_modeset(drv))return false;
+        if(drv->resource_id==przywracany&&drv->resource_created&&drv->backing_attached&&drv->fb_vaddr&&
+           drv->scanout_set&&!drv->initial_scanout_pending&&drv->fb_width==width&&drv->fb_height==height){
+            gpu_klog("[VIRTIO-GPU] Modeset: zadanie spelnia przywrocony zasob po wycofaniu (bez nowego zasobu).");
+            return true;
+        }
     }
```

1. **Po wycofaniu — ponowna ocena rzeczywistego stanu transakcji.** Żądanie spełnia przywrócony zasób wyłącznie, gdy to dokładnie ta tożsamość (`przywracany`), istnieje z backingiem, ma potwierdzony scanout i żądane wymiary. Wtedy wynik jest taki sam jak dla istniejącego wczesnego powrotu (`:1517`) — bez CREATE i ATTACH. Semantyka `prepare_only` zachowana: zwrócony stan to aktywny, potwierdzony zasób o żądanych wymiarach (identycznie jak przy wczesnym powrocie). Nieudane lub nierozstrzygnięte wycofanie nadal kończy transakcję (`return false`).
2. **Tożsamość zamiast wymiarów w `create_2d`.** CREATE jest pomijany tylko dla zasobu o tym samym identyfikatorze, który już istnieje jako aktywny; inny identyfikator wymaga rzeczywistego, udanego CREATE, zanim ATTACH zostanie wysłany (istniejąca ścieżka: niepowodzenie CREATE → `return false` przed alokacją). Dla obecnych wołających (setup: `new_res_id ≠ resource_id`; kursor: id 3) gałąź nie jest już nigdy brana bez tej samej tożsamości.
3. Tekst bloku kroku 0 (`if(...) {\n        if(!virtio_gpu_rollback_modeset(drv))return false;`) pozostaje identyczny — zaakceptowana kontrola tekstowa predykatu GPU-DESKTOP-OWN-R przechodzi (wersja pośrednia, która go zmieniała, została zastąpiona, §15).

Zachowane bez zmian: fence ATTACH/DETACH, potwierdzenie resetu, obsługa nierozstrzygniętych poleceń, retencja terminalna i blokada nowego backingu przy zatrzymaniu (ograniczenie ponownego użycia id), wycofanie w sterowniku, kursor, scanout. Brak drugiego sterownika, rejestru własności, automatycznego odzyskiwania. Ochrona pulpitu (`grafika.cpp`, `ekran.cpp`) nietknięta. `virtio_gpu.h` i publiczne ABI bez zmian.

## 8. Niezmienniki przed i po

| Niezmiennik | Przed | Po |
|---|---|---|
| zasób musi istnieć przed przyłączeniem backingu | **NARUSZONY** (`ATTACH(2)` po `UNREF(2)`) | spełniony (0 ATTACH do nieistniejącego w 237 przypadkach) |
| równe wymiary nie ustanawiają tożsamości | **NARUSZONY** (`create_2d(7)` bez CREATE) | spełniony |
| wycofanie ponownie ocenia stan transakcji | **NARUSZONY** | spełniony |
| udane wycofanie bez zbędnego zasobu | — (transakcja kończyła się błędem) | spełniony (polecenia = `DETACH(B)`, `UNREF(B)`) |
| nierozstrzygnięte wycofanie przerywa transakcję | spełniony | spełniony (MR5 wykryty) |
| brak zwolnienia backingu dostępnego dla urządzenia | spełniony | spełniony (0 naruszeń wyroczni) |
| retencja blokuje ponowne użycie id | spełniony | spełniony |
| dostępność modesetu po pojedynczym wycofaniu | **NARUSZONY** (zatrzymanie po odrzuconym ATTACH) | spełniony |
| ochrona backbuffera pulpitu | spełniony | spełniony (16/16) |

## 9. Ukierunkowane przypadki regresyjne (`testy/test_gpu_safe.inc`, sekcja GPU-MODESET-R)

Każdy przypadek weryfikuje tożsamość po stronie urządzenia (model) **i** własność pamięci (żywe/zwolnione backingi, zatrzymania); sukces nie jest przyjmowany na podstawie samego `true`.

| Przypadek | Baza | Poprawka |
|---|---|---|
| `wymiary_a` (A potwierdzony, B oczekujący, wymiary A) | FAIL — ATTACH do nieistniejącego, zatrzymanie | PASS |
| `wymiary_c` (wymiary C) | PASS | PASS (`CREATE(2)=OK` przed `ATTACH(2)`) |
| `wycofanie_bez_create` (dokładna sekwencja poleceń) | FAIL | PASS |
| `wycofanie_potem_nowy` (CREATE tej tożsamości przed ATTACH) | FAIL | PASS |
| `te_same_wymiary_inna_tozsamosc` | FAIL — CREATE(7) pominięty | PASS |
| `create_odrzucony` | PASS | PASS (brak ATTACH, brak alokacji) |
| `attach_odrzucony` | PASS | PASS (DETACH z fence, zwolnienie po potwierdzeniu) |
| `nierozstrzygniete` (CREATE i ATTACH bez odpowiedzi) | PASS | PASS (brak ATTACH; nowy backing zatrzymany) |
| `detach_odrzucony_przy_wycofaniu` | PASS | PASS (B zatrzymany, brak kontynuacji) |
| `retencja_blokuje_id` | PASS | PASS (brak CREATE i alokacji) |
| `powtarzane` (4 cykle) | FAIL | PASS (1 backing, 0 zatrzymań) |
| `pozytywny` (prezentacja + zatwierdzenie) | PASS | PASS |
| `zwykle_wycofanie` | PASS | PASS |
| `kursor_i_scanout` | FAIL | PASS (kursor id 3 z backingiem, scanout na A) |
| **Razem** | **8/14** | **14/14** |

Przebiegi: `gmr-reprodukcja-bazowa-1`, `gmr-test-poprawiony-2` (binarka `444d9be5…`).

## 10. Regresje GPU-SAFE / VirtIO-PCI

`test-virtio-pci` (komenda celu Makefile, g++-13, ASan/UBSan, procedura dzielona — każdy `RUN_TEST` w osobnym procesie): **poprawka 237/237 rc=0, 0 FAIL, 0 naruszeń** (`gmr-vpci-poprawiona-2`); baza 231/237 (`gmr-vpci-bazowa-1`) — niezdane wyłącznie 6 nowych przypadków. Obejmuje GPU-SAFE (klasyfikacja wyników, ATTACH/DETACH z fence, potwierdzenie resetu, nierozstrzygnięte polecenia, retencja, pojemność), cykle modesetu i wycofania, VIRTIO-R. Skan instrukcji uprzywilejowanych: 0. Ostrzeżenia kompilacji: 0.

## 11. Regresje GPU-DESKTOP-OWN-R i grafiki (`regresja.sh`, `gmr-regresja-2`)

| Zestaw | Wynik |
|---|---|
| D1 `test_6s5a_gpu_desktop_own_host` (16 scenariuszy, ASan/UBSan) | **16/16 PASS** — brak UAF pożyczonego backingu, brak nieaktualnego `framebuffer_fizyczny`, odmowa przy pożyczonym backingu zachowana, kontrola predykatu PASS |
| R2 `test-display-geometry-host` | 634 PASS |
| R3 `test-splash-production-path` | 12 985 106/12 985 106 PASS |
| R5 `test-gpu-quiesce-host` | 41/41 PASS |
| R6 `display-mode-policy` | PASS |
| `pointer-graphics` | nieuruchamiany — usterka linkowania istniejąca w HEAD (GPU-DESKTOP-OWN-R §13), nie blokuje weryfikacji |

## 12. Kampania mutacyjna (`narzedzia/brb/mutanty_gpu_modeset.py`, `gmr-mutanty-1`)

Mutacja wyłącznie kopii `virtio_gpu.cpp` w katalogu wyniku (repozytorium nietknięte, skrót sprawdzony po kampanii); wyrocznia: 39 przypadków `test_gpu_modeset_r_*` + `test_gpu_safe_*`, procedura dzielona. Baza 39/39. Wynik `mutanty/kampania-1/wynik.json` (`b47fdddb…`).

| Mutant | Wynik | Wykryły |
|---|---|---|
| MR1 nieaktualny identyfikator (wyznaczony przed wycofaniem) | **WYKRYTY** | `wymiary_c`, `nierozstrzygniete` |
| MR2 pominięty wymagany CREATE | **WYKRYTY** | 14 przypadków |
| MR3 równe wymiary jako tożsamość (`create_2d` jak w bazie) | **WYKRYTY** | `te_same_wymiary_inna_tozsamosc` |
| MR3b ponowna ocena bez porównania tożsamości | PRZEŻYŁ | — równoważny z konstrukcji: udane `rollback_modeset_locked` zawsze ustawia `resource_id = old_resource_id` (= `przywracany`); sprawdzenie tożsamości jest obronne (chroni przed przyszłą zmianą wycofania), nie rozstrzygające w obecnym kodzie |
| MR4 ATTACH po nieudanym CREATE | **WYKRYTY** | `create_odrzucony` |
| MR5 kontynuacja po nierozstrzygniętym wycofaniu | **WYKRYTY** | `detach_odrzucony_przy_wycofaniu`, `retencja_blokuje_id` |
| MR6 brak ponownej oceny po wycofaniu | **WYKRYTY** | `wymiary_a`, `wycofanie_bez_create`, `powtarzane`, `kursor_i_scanout` |

Wynik: **6/7 wykryte**, 0 nieważnych. Wyniki zapisane bez korekt.

## 13. Budowa produkcyjna

Izolowane drzewo `prod-src` (HEAD `git archive` bez `docs/` + nakładka 5 plików: `virtio_gpu.cpp` oraz 4 pliki testów/narzędzi niekompilowane przez `make`), 2203 pliki, 0 `.o`. `x86_64-linux-gnu-g++-13`, `make -j1 system_operacyjny.bin`: rc=0, 3:05, RSS 339 MiB; audyt stosu rc=0.

| Artefakt | SHA-256 | Rozmiar |
|---|---|---|
| `.brb-build/6s5a-gpu-modeset-r/prod/prod-6s5a-gmr.elf` | `9ce5a26a16e9312ce151c8bb1483f4e51654fe795289ee6a05c9b2b861cb8550` | 15 004 080 B |
| `.brb-build/6s5a-gpu-modeset-r/prod/prod-6s5a-gmr.stripped` | `e6f00d158a0d658afc5c57cd5ecad79643ab53d58098328731cd3001c891de1a` | 9 623 024 B |
| bieżąca produkcja (zachowana) `prod-6s5a-gdo.elf` / `.stripped` | `1ff7343f…` / `bf142a32…` | bez zmian |

Weryfikacja `gmr-prod-weryfikacja-1` — **13/13 PASS** (etykiety G1–G4 i S6–S15 z lukami numeracji, jak w skrypcie wzorcowym): G1 napis ponownej oceny obecny; G2 symbole `virtio_gpu_rollback_modeset`, `virtio_gpu_cmd_resource_create_2d`; G3 ochrona pulpitu zachowana (napis odmowy obecny); G4 `grafika.cpp`, `ekran.cpp` = HEAD; S6 słabe hooki 47/196/0; S7 brak haków hosta (makra 0, symbole 0, w tym symboli wyroczni); S9 ostrzeżenia identyczne z GDO (29, brak nowych); S10 największa ramka 5536 B, 0 różnic ramek `virtio_gpu_setup_framebuffer`, `virtio_gpu_cmd_resource_create_2d`, `virtio_gpu_rollback_modeset`, `grafika_zmien_sprzet`; S11 granica obrazu PASS, `__kernel_end` 0xdd6000, **margines 172 032 B**; S12 pula PT `maks_pt` 8 dla nowego ELF i odniesienia, brak odrzuceń (etykieta pierwszego wpisu `prod-gdo` jest odziedziczona po skrypcie wzorcowym i oznacza nowy ELF `prod-6s5a-gmr`); S13 W^X 124/0; S14 R1B 201/0; S15 nagłówki/ABI (`virtio_gpu.h`, grafika, ekran, kompozytor, PMM/VMM) bez zmian. Granica obrazu i pula PT nie zostały rozszerzone.

Zużycie statyczne względem GDO: `.text` +96 B, `.rodata` +96 B, `.data`/`.bss` bez zmian (pozostałe różnice: `.debug_*`).

## 14. Inwentarz zmian (proponowany commit)

| Plik | Rodzaj | SHA-256 przed (HEAD) | SHA-256 po |
|---|---|---|---|
| `sterowniki/virtio/virtio_gpu.cpp` | zmieniony (produkcja) | `6099c2f633571de866dd797e68bbbf2e0527c940ecb76fbb45657935bb4e16d3` | `bb2ea9724331f032e68f457a78edbc0c90216c0013dbe61222a76c45a4141848` |
| `testy/gpu_wyrocznia_backingu.h` | zmieniony (wyrocznia) | `0ad3a454746edc3bbe6674cb8f969ea93d4216095b20baf48f315c932855eb14` | `42e5a7a6257463c8e87659bb7d3cd4fb206d6406b947c3fb8b6cd5e26cbcbcef` |
| `testy/test_gpu_safe.inc` | zmieniony (14 przypadków) | `041aad14142c86de509ad6cfd17028f86359d1e66092f3f28ea2a0dd710b015a` | `a56b13726046239a5163965a41a8eaac302913ed276edee75818bb52aa01f588` |
| `testy/test_virtio_pci.cpp` | zmieniony (wpięcie modelu, rejestracja) | `ae3e2afea17a1fdcda100526d91b5ccc98788607bf558bffe0c252c8440d48d3` | `8c1525897355628073017556a60ecd2be767c41f6f9180919d920eabb67a025e` |
| `narzedzia/brb/mutanty_gpu_modeset.py` | nowy | — | `247f812d37158d3d6d3f74fe1b05b6281525bcc0a9f463521b0add09bf67a7a2` |
| `docs/brb/faza-6-s-5a-gpu-modeset-r.md` | nowy (ten raport) | — | w inwentarzu końcowym |

Binarki dowodowe: `test-virtio-pci` baza `2437c27b0b8e71f33adda97c5f28affbecf8ea4c84b44a84e5a11abfcd22cb73`, poprawka `444d9be5e882805938d5505e6c4a8202c4a40b9ae401c836a7b62e78d800e609`; `test_6s5a_gpu_desktop_own_host` `0af8842a0d4d38db761080f55fc434f5b81e1ca16ba0b3c4938fac9089040f47` (pozostałe w `regresja/binarki.sha256`).

## 15. Przebiegi oznaczone

- **ZASTĄPIONE** (wersja pośrednia `virtio_gpu.cpp` `9cb3c98b…` zmieniała tekst bloku kroku 0 i łamała zaakceptowaną kontrolę predykatu DESKTOP-OWN-R; logika identyczna): `gmr-budowa-poprawiona-1` (+ katalog `budowa/poprawiona-1.ZASTAPIONY`), `gmr-test-poprawiony-1`, `gmr-vpci-poprawiona-1`, `gmr-regresja-1` (+ `regresja/budowa-grafiki-1.ZASTAPIONY`, logi `*-1.ZASTAPIONY.log`). Powtórzone jako `*-2` na wersji końcowej.
- Przebieg bazowy `gmr-reprodukcja-bazowa-1` i `gmr-vpci-bazowa-1` zachowane jako dowód defektu.

## 16. Integralność dowodów historycznych

`gmr-historia-1` (`historia/weryfikuj_historie_modeset.py` = skrypt GPU-DESKTOP-OWN-R rozszerzony o inwentarz i artefakty DESKTOP-OWN-R; tylko odczyt, `posix_fadvise(DONTNEED)`): **WYNIK OK**.

| Inwentarz | SHA-256 | Wpisy | Wynik |
|---|---|---|---|
| GPU-DESKTOP-OWN-R | `c9cfabd6f398a1e53e7a61a889a83229380532ecea4ae43a164d3e6be9ea87ac` | 9307 | 9307/9307 zgodne |
| GPU-NATIVE-ADAPTER | `bf8abc8f4fcd139edf830f58f354e6794dbf20a44ec9bfee58e7d00161450113` | 794 | 794/794 |
| GPU-NATIVE-PREP | `74a6135627a7064463e06b3b58a930914f9f90096093abbbaba0c7bd2910c982` | 192 | 192/192 (2 wpisy `REPO:` zgodne z blobami `0679088`, pliki zmienione później) |
| LOADER-OWN-FIX | `34058670…` | 202 | 200 + 2 udokumentowane niestabilne |
| pozostałe 9 inwentarzy (LOADER-OWN-R, -FINAL, -REAPER, V6-OBS-R, F-H1, F-DMA-1/2, F-H4, historyczne V6) | — | — | zgodne |

Artefakty zgodne: produkcja lof3 `f93a02ea`/`b988d35f`, GDO `1ff7343f`/`bf142a32`, GPU1 ELF `55c7a903…`, stripped `445875ae…`, ISO `350e8a0b…`, kontrakty PREP/ADAPTER. Nic nie regenerowano. Wpisy `REPO:` inwentarza DESKTOP-OWN-R (5 plików) odpowiadają blobom `db91942`, a nie drzewu roboczemu tego etapu (żaden z nich nie jest zmieniany w tym etapie).

## 17. Ocena zgodności nakładki GPU1

GPU1 nie został przebudowany; ELF, stripped, ISO, układ i kontrakty zachowane. Nakładka `narzedzia/fixtures/diag6s5a_g/zastosuj_latke_g.py` (plan GPU1: 2 kotwice `kernel.cpp`, 15 kotwic `virtio_gpu.cpp`) zastosowana tekstowo (bez budowy) do poprawionego drzewa: **każda kotwica występuje dokładnie raz** — tak samo jak w `15c1329` i `db91942`; zmienione regiony (`create_2d` `:751–754`, krok 0 `:1532–1544`) nie pokrywają się z żadną kotwicą. Haki `G_KOM`/`G_ATT`/`G_DET` obserwują wszystkie polecenia, więc w przyszłym artefakcie CREATE pomijany dotąd przez `create_2d` będzie widoczny w obserwacji. Scenariusz GPU1 (pozytywny, przed pulpitem) nie dochodzi do kroku 0 — dowody G0–G5 pozostają reprezentatywne dla sterownika, lecz istniejący artefakt nie zawiera tej poprawki ani poprawki DESKTOP-OWN-R.

Etap finalizacji artefaktu (osobna autoryzacja) powinien jednorazowo połączyć: zaakceptowaną linię produkcyjną po commicie tego etapu, poprawkę DESKTOP-OWN-R, poprawkę MODESET-R, rzeczywisty `used_len`, rzeczywisty `resp_len` lub autorytatywną oczekiwaną długość, rzeczywisty odczytany status resetu, pełną syntetyczną integrację ścieżki B i dynamiczną fiksturę rejestrów QMP dla mutanta M11 — a następnie zregenerować tożsamość i kontrakt. Niczego z tej listy nie wdrożono.

## 18. Zasoby

Wszystkie obciążenia sekwencyjnie przez `uruchom_obciazenie.py` (768M / 1G / swap 0), kopiowanie drzewa (`gmr-wypakuj-1`) oddzielone od obciążeń sanitizera i budowy. Szczyty scope: regresje grafiki 608 MiB, mutacje 477 MiB, budowa produkcyjna ~340 MiB RSS; MemAvailable min. 4277 MiB; swap obciążeń 0; **0 interwencji strażnika**. `test-virtio-pci` wyłącznie procedurą dzieloną (ograniczenie pamięci z GPU-DESKTOP-OWN-R). systemd-oomd, swap i page cache nietknięte; brak QEMU/KVM/TCG. Logi aktywnie zapisywane wyłączone z inwentarza końcowego.

## 19. Pozostałe ograniczenia

- Odpowiedzi urządzenia dla nieistniejącego zasobu są **modelem** źródła QEMU, nie obserwacją natywną. Osiągalność przez `virtio_gpu_test_runtime_modeset` — wnioskowanie źródłowe.
- Nierozstrzygnięty CREATE (wykonany bez odpowiedzi) pozostawia zasób po stronie urządzenia; kolejny CREATE tego id dostanie `ERR_INVALID_RESOURCE_ID` i modeset zakończy się bezpiecznie błędem do resetu — zachowanie bez zmian (fail closed), poza zakresem.
- Wynik UNREF jest nadal ignorowany (`(void)`); ponowne użycie id po nieudanym UNREF kończy się odrzuconym CREATE (bez ATTACH) — bezpieczne, bez zmian.
- MR3b równoważny z konstrukcji (§12); wiązka hosta jednowątkowa (jak M7 DESKTOP-OWN-R — brak twierdzeń o równoważności współbieżnej).
- Ograniczenie fail closed pulpitu (DESKTOP-OWN-R) celowo pozostawione; przywrócenie nieograniczonego wycofania na pulpicie wymaga osobnej decyzji.
- **Errata do raportu GPU-DESKTOP-OWN-R (bez zmiany zaakceptowanego dokumentu):** jego weryfikacja produkcyjna (`gdo-prod-weryfikacja-1`) obejmowała **13** kontroli (G1–G4, S6, S7, S9–S15), wszystkie PASS; podane tam „15/15” wynikało z numeracji etykiet, nie z liczby kontroli. Wynik merytoryczny bez zmian.
- W11 PARTIAL; faza 6-S.5a i ZT-12 niezamknięte; brak sesji natywnych, f1–f4, Multiboot2, IOMMU, W-2, 6-S.5b.

## 20. Rekomendowany następny etap

1. Akceptacja i commit właściciela (inwentarz §14).
2. Etap finalizacji artefaktu GPU1 z nowego commitu wraz z instrumentacją z §17 i regeneracją kontraktu `kvm-gpu-1` — osobna autoryzacja.
3. Opcjonalnie osobna decyzja o złagodzeniu ograniczenia fail closed pulpitu, teraz gdy wycofanie w sterowniku zachowuje tożsamość zasobu.
4. Walidacja natywna wyłącznie po osobnej autoryzacji.

**QEMU launches 0. Native validation NOT PERFORMED. Host verification only.**
