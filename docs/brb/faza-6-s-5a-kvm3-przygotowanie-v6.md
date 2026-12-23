# Faza 6-S.5a-KVM3-V6-PORT — przygotowanie diagnostyczne V6 (STATUS: BLOCKED na przeglądzie DMA)

Status: **BLOCKED przed dalszym przygotowaniem.** Przegląd ograniczony integracji DMA (pytanie A) wykazał konkretną,
osiągalną w produkcji wadę: ścieżki zmiany trybu i inicjalizacji kursora VirtIO-GPU zwracają do PMM strony backingu
bez dowodu, że urządzenie nie ma już do nich dostępu. Zgodnie z dyrektywą: bez modyfikacji źródeł produkcyjnych, bez
portu nakładki i bez budowy V6 do osobnej decyzji właściciela. QEMU/KVM/TCG nieuruchamiane. Brak commitów, gałęzi,
push. Faza 6-S.5a i ZT-12 otwarte.

> DEVICE STOP REQUEST IS NOT DMA QUIESCENCE. RELEASE REQUEST IS NOT SUCCESSFUL RELEASE. HOST PASS IS NOT NATIVE PASS.

## 1. Tożsamość źródła produkcyjnego

| Pozycja | Wartość |
|---|---|
| Gałąź / HEAD | `feature/bootloader` / `bf9605e057e8e8c7e0a5a2d2f8d4d2f9a4663c84` (VIRTIO-R) = `origin/feature/bootloader` (po `git fetch`) |
| Drzewo robocze | czyste poza jednym nieśledzonym plikiem **`e HEAD`** (6 491 B, 15:56, treść = wyjście `git show --stat`, nie moje; **nie ruszany** — do decyzji właściciela) |
| Zgodność commitu z artefaktem | 758 plików (`jadro sterowniki biblioteki bursztyn_ui programy Makefile boot narzedzia/granica_obrazu_ld.py`) z `bf9605e` == drzewo `.brb-build/6s5a-virtio-r/prod-src` bajtowo (0 różnic) |
| ELF / stripped | `d0a06e8f7bdf46e5358f1f6d0c4b1e06e78e4904849bc0f38566958b5deaa4a3` / `169a93c00476ed88b6f753542fa97ca0013ed59dff1494fced3b327dbff3856b` — zgodne |
| `__kernel_end` / margines | 0xDD2000 / 188 416 B |
| Nowy katalog dowodów | `.brb-build/6s5a-kvm3-v6/` |

Przeczytane raporty: KVM3-V5 przygotowanie i natywny, BOOT-SAFE, BOOT-SAFE-R, BOOT-SAFE-R2, VIRTIO-R.

## 2. Przegląd ograniczony integracji DMA

### A. Pamięć backingu VirtIO-GPU — **WADA (BLOCKED)**

Strony bufora ramki i kursora nie są `DmaBuffer`; w produkcji `gpu_fb_free` → `bufor_grafiki_zwolnij_sprawdzone`
(R2) zwraca ramki do PMM (zerowanie, pula). Funkcja nie wie nic o dostępie urządzenia, więc dowód wyciszenia musi
dostarczyć wołający. Wystarczający dowód: **potwierdzone** `RESOURCE_DETACH_BACKING` (odpowiedź `OK_NODATA`) albo
**potwierdzony** reset urządzenia (status odczytany jako 0). Niewystarczające: odrzucona/przeterminowana komenda,
stan `has_error`, samo żądanie resetu.

| Ścieżka (`sterowniki/virtio/virtio_gpu.cpp`, `bf9605e`) | Zachowanie | Ocena |
|---|---|---|
| `virtio_gpu_reset` (2158) | zwalnia kolejki, `cmd_dma`, bufor ramki, kursor (`cursor_release_locked(drv,true)`) i stary zasób (`free_stale_resource_locked(drv,true)`) **wyłącznie po potwierdzonym resecie**; niepotwierdzony → `has_error`, nic nie zwolnione | **poprawne** |
| `virtio_gpu_free_stale_resource_locked(drv, false)` (1236–1244) | przy `has_error` **pomija DETACH i zwalnia** stary backing (1244); bez błędu wynik DETACH (1240) **ignorowany**, potem zwolnienie | **wada** |
| `virtio_gpu_rollback_modeset_locked` (1272–1289) | DETACH nowego zasobu pomijany przy `has_error`, wynik ignorowany; `gpu_fb_free` (1289) bezwarunkowo | **wada** |
| `virtio_gpu_setup_framebuffer` (1364): porażka `attach_backing` (1459–1461) | zwolnienie backingu po nieudanym ATTACH — przy przekroczeniu czasu urządzenie mogło komendę przetworzyć (stan przyłączenia nieznany) | **wada** |
| `virtio_gpu_setup_framebuffer`: porażka `set_scanout` (1472–1475) | wynik DETACH ignorowany, potem `gpu_fb_free` | **wada** |
| `virtio_gpu_cursor_init` (1078; wołane z inicjalizacji, 1852): porażka create/attach (1133–1140) | DETACH pomijany przy `has_error`, wynik ignorowany, potem `gpu_fb_free` | **wada** |
| porażka `gpu_fb_alloc` (1104, 1431) | strony nigdy nieprzyłączone | poprawne |
| `virtio_gpu_cursor_release_locked` | wołane tylko z `virtio_gpu_reset` po potwierdzonym resecie | poprawne |

Osiągalność w produkcji (bez trybu testowego): zmiana trybu ekranu `sterowniki/grafika/grafika.cpp:4562` →
`virtio_gpu_setup_framebuffer` (1388: `free_stale_resource`); zatwierdzenie/wycofanie trybu
`jadro/gui/ekran.cpp:89, 123, 144` → `virtio_gpu_free_stale_resource` / `virtio_gpu_rollback_modeset`; inicjalizacja
kursora przy rozruchu. `has_error` ustawia m.in. trwała awaria komendy (309: `PERMANENT_FAILURE`, z komentarzem
„DMA, descriptors and framebuffer stay allocated until a confirmed reset”), błąd kolejki kursora (1003) i przekroczenia
czasu wyciszenia (2063–2105). Kod jest więc niespójny z własnym kontraktem: w stanie, w którym sterownik deklaruje
zatrzymanie, ścieżki zmiany trybu zwalniają backing. Skutek: ramki wracają do PMM (i mogą trafić do innego właściciela),
podczas gdy urządzenie może nadal mieć przyłączony backing i do niego pisać lub z niego czytać.

Wada pochodzi sprzed VIRTIO-R; VIRTIO-R zmieniło tylko sposób zwolnienia (`bufor_grafiki_zwolnij_sprawdzone`),
nie warunek. Testy hosta VIRTIO-R (`gpu_runtime_modeset_and_rollback`, `gpu_confirmation_lifecycle…`) tego warunku
nie sprawdzają.

**Proponowany zakres korekty (wymaga osobnej autoryzacji; niewdrożony):** w pięciu ścieżkach zwalniać backing tylko
po potwierdzonym DETACH (wynik `true`) albo gdy ATTACH został odrzucony odpowiedzią urządzenia (nie przekroczeniem
czasu); w pozostałych przypadkach zatrzymać backing przy sterowniku (np. pozostawić `old_*` / przenieść do pól
zatrzymania, oznaczyć sterownik jako terminalny dla nowych zasobów) aż do potwierdzonego resetu w `virtio_gpu_reset`,
który już dziś zwalnia poprawnie. Test hosta z wymuszoną porażką/przekroczeniem DETACH/ATTACH i `has_error` dla
każdej ścieżki + mutanty.

### B. Pojemność zaparkowanych deskryptorów — **PASS (z korektą liczby)**

Rzeczywiste maksimum jednocześnie żywych `DmaBuffer` VirtIO na urządzenie (kolejki = `VirtQueue::dma`):

| Sterownik | Deskryptory | Maks. |
|---|---|---|
| blk | `vq`, `ctrl_dma`, `data_dma` | 3 |
| net | `rx_vq`, `tx_vq`, `rx_dma`, `tx_dma` | 4 |
| input | `eventq`, `dma` (`statusq` nie jest tworzona; obsłużona tylko w teardown) | 2 |
| rng | `vq`, `dma` | 2 |
| gpu | `controlq`, `cursorq`, `cmd_dma`, `cursor_cmd_dma` (`fb_dma` w nagłówku — nieużywane w produkcji) | 4 |

Deskryptor tymczasowy `virtqueue_create` jest deskryptorem tworzonej kolejki (nie dodatkowym). Po pierwszym zdarzeniu
terminalnym urządzenie odmawia nowych przydziałów i kolejek, więc zaparkować można najwyżej deskryptory żywe w tej
chwili: **≤ 4 < 8**. Raport VIRTIO-R podawał „≤ 6” — oszacowanie zawyżone, wniosek bez zmian. Gałąź przepełnienia
`virtio_dma_zaparkuj` (`virtqueue.cpp:66`, deskryptor lokalny `virtqueue_create` porzucony) jest nieosiągalna; probe
i ponowna inicjalizacja urządzenia z parkiem są odrzucane. Parkowanie odbywa się w ścieżkach inicjalizacji/teardown
(jeden CPU, bez przerwań modyfikujących park). Ramki GPU (A) nie są parkowane — to przedmiot wady A.

### C. Czas życia deskryptora — **PASS**

* Nadpisanie: `dma_allocate` odmawia niewolnemu deskryptorowi; jedyne zerowanie struktury z deskryptorem
  (`virtio_input_prepare`, `memset`) jest poprzedzone `!dma_wolny(drv->dma)` → odmowa.
* Rekonstrukcja / przywrócenie nieaktualnej kopii: pola tożsamości zapisuje tylko `dma.cpp` (test strukturalny V2);
  kopia nie ma prawa (`wlasciciel != this`); nie znaleziono przypisań zapisanych kopii do pierwotnego miejsca.
* Restart z nierozstrzygniętymi zasobami: urządzenie VirtIO terminalne odmawia probe/kolejek; xHCI/AC97 terminalne
  nie przydzielają. GPU: `virtio_gpu_init` zeruje slot (`gpu_secure_zero`) dopasowany po `dev` — niebezpieczne po
  nieudanym resecie, ale ponowna inicjalizacja występuje wyłącznie w `virtio_gpu_test_teardown_reinit` (tryb testowy)
  **po potwierdzonym** resecie (porażka resetu → powrót przed `init`, 2360/2394); w zwykłym rozruchu `init` raz na
  urządzenie. Odnotowane jako ograniczenie (zależność od wołającego), nie wada.
* Mechanizm `wlasciciel` pozostaje kontraktem kodu, nie ochroną przed dowolnym uszkodzeniem pamięci w Ring 0.

## 3. Prace przygotowawcze wykonane przed zatrzymaniem (bez zmian w repozytorium)

* **Semantyka `Diag6s4::obraz`** (`jadro/rdzen/kernel.cpp:3043`, tylko `BURSZTYN_DIAG_SHM_6S4`): bufor na plik fikstury
  `test.bur` (≤ 512 KiB; zapis `czytaj_fragment_pliku`, odczyt przy tworzeniu 4 kopii w `Diag6s4::przebieg` i 5 kopii
  w `Diag6s5a::przebieg` przed K0); dodatkowo **adres** bufora jako obcy, niezarejestrowany wskaźnik w odmowach VMM
  (`VmmZniszczPrzestrzenProcesuSprawdzona` → 2, `VmmOdmapujStroneWspoldzielonaWPrzestrzeni` → −1). Kolejność w kopii V5:
  `Diag6s4::przebieg()` **przed** `diag6s5ar4_uzbroj()` (pętla PID 0, długo po publikacji HHDM) — bufor wymaga więc
  własnej inicjalizacji przed `Diag6s4::przebieg`, nie wspólnej z magazynem zdarzeń. Wskaźnik HHDM ramki PMM
  przeszedłby w odmowie zniszczenia inną gałęzią (translacja + `tabela_fizyczna_bezposrednio_dostepna` → rejestr) niż
  adres `.bss` (ten sam kod 2) — projekt V6: obcy wskaźnik pozostaje obiektem `.bss` obrazu (bez przyrostu), bufor
  danych → PMM (128 stron) ze wzorcem inicjalizacji V5.
* **Próba łatki r5 na `bf9605e`** (`.brb-build/6s5a-kvm3-v6/proba-r5/`, kopia izolowana): łatka bazowa 6-S.5a i
  opakowania przydziałów — kotwice zgodne; opakowanie `ZwolnijRamke` — kotwica nie istnieje (0 wystąpień: PMM ma teraz
  `PmmZwolnijRamke`/`PmmZwolnijCiagleRamki` z wynikiem, a `ZwolnijRamke`/`ZwolnijCiagleRamki` są opakowaniami
  zgodności). Projekt V6: opakować wyłącznie `PmmZwolnij*` (żądanie + rekord z **kodem wyniku**; opakowania zgodności
  bez instrumentacji — brak podwójnego liczenia); `zwolnij_ramke_tablicy` zwraca teraz wynik i woła `PmmZwolnijRamke`
  — rekord żądania tablicy (4) łączony z parą PMM (ten sam PA, kolejne numery), bez osobnego rekordu wyniku tablicy.
* **Wolumen zdarzeń** z surowych rekordów sesji V5 (oryginalne narzędzia formatu 4, tylko odczyt;
  `.brb-build/6s5a-kvm3-v6/analiza/wolumen-v5.json`, obciążenie `wolumen-v5-2`): maks. **3 385** rekordów w parze
  K4→T1 (41,3 % z 8 192); brak rekordów ciągłych (5/6/9) w przedziałach śledzonych; K5→K6 celowo niezbierana.
  Projekcja kontraktu V6 1:1 (2+8 → 2+kod, 6+9 → 6+kod, 4 bez zmian) → zapas ×2,4. Przebieg `wolumen-v5-1` przerwany
  na parze K5→K6 (błąd mojego skryptu: brak rekordów traktowany jak lista) — zachowany jako
  `wolumen-v5-1.PRZERWANY-K5K6.log`.

Niewykonane (wstrzymane przez BLOCKED): nakładka r6, przeniesienie `obraz` do PMM, format zdarzeń 5, nowe dowody
stanu, testy i mutanty V6, budowa/ISO/kontrakt V6, procedura natywna, plan ścieżek porażki, skrypt śledzony dla
podzielonego `test-virtio-pci`.

## 4. Zasoby

Jedno obciążenie przez uruchamiacz (768M/1G/swap 0): `wolumen-v5-1` (przerwane), `wolumen-v5-2` (OK). Wypakowanie
próbne poza uruchamiaczem (jak w poprzednich etapach). Limity, oomd, page cache bez zmian; dowody historyczne
nienaruszone.

## 5. Inwentarz zmian

Repozytorium: tylko ten raport (nowy, nieskomitowany). Poza drzewem: `.brb-build/6s5a-kvm3-v6/` (`proba-r5/`,
`analiza/`). Źródła produkcyjne, nakładki V1–V5, narzędzia i artefakty historyczne — bez zmian.

## 6. Decyzja wymagana od właściciela

1. Autoryzacja korekty produkcyjnej wady A (5 ścieżek backingu VirtIO-GPU, zakres w §2.A) jako osobnego etapu z
   testem hosta, mutantami i nowym buildem produkcyjnym — po jego akceptacji port V6 musiałby ruszyć z nowej bazy;
   **albo** jawna decyzja o kontynuacji przygotowania V6 na `bf9605e` ze znaną wadą (sesja diagnostyczna nie
   wykonuje zmiany trybu ekranu ani błędów GPU, ale wynik nie byłby dowodem dla bieżącej produkcji w tym zakresie).
2. Los nieśledzonego pliku `e HEAD`.
