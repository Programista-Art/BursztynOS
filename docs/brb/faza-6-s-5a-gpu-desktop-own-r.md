# Faza 6-S.5a-GPU-DESKTOP-OWN-R — czas życia backbuffera pulpitu względem backingu VirtIO-GPU

**Klasyfikacja inżynierska: DEFECT CONFIRMED AND CORRECTED HOST VERIFIED.**

| Pozycja | Wartość |
|---|---|
| Defekt | potwierdzony wykonawczo na niezmienionej produkcji (`heap-use-after-free` ASan na produkcyjnym przepływie sterowania) |
| Poprawka | minimalna, 2 pliki produkcyjne (`sterowniki/grafika/grafika.cpp` +11, `jadro/gui/ekran.cpp` +2/−4) |
| Testy ukierunkowane | baza 6 PASS / 10 FAIL → poprawka **16/16 PASS** (ASan/UBSan) |
| Mutacje | 7/8 WYKRYTE, 1 PRZEŻYŁ (równoważny w jednowątkowej wiązce hosta, §12) |
| Regresje GPU-SAFE/grafiki | `test-virtio-pci` 223/223, geometria 634, splash 12 985 106, quiesce 41/41, polityka trybu PASS; `pointer-graphics` NIE URUCHOMIONY (usterka linkowania istniejąca w HEAD, §13) |
| Budowa produkcyjna | GCC 13, `make -j1`, rc=0; weryfikacja 15/15 PASS; margines obrazu 172 032 B (bez zmian) |
| QEMU / KVM / TCG | **0 uruchomień** |
| Weryfikacja natywna | **NIE WYKONANA** (HOST PASS IS NOT NATIVE PASS) |
| GPU1 | nie przebudowany; nie reprezentuje nowej linii bazowej dla ścieżek pulpitu (§16) |
| Commit, push, gałąź | brak |

Przestrzeń dowodów: `.brb-build/6s5a-gpu-desktop-own-r/` (inwentarz końcowy `inwentarz-gpu-desktop-own-r.sha256`).

---

## 1. Linia bazowa repozytorium i tożsamości źródeł

- HEAD = `origin/feature/bootloader` = `1f552ad0dae4ce7f83e55230addc34ca85492e6f`; rodzic `067908818b714d817710bec2e87e7e5887fd92ef` (zgodnie z dyrektywą). Drzewo czyste przed implementacją.
- Commit `1f552ad` zawiera dokładnie 8 zatwierdzonych plików adaptera (tryb 100644); każdy blob = skrót z inwentarza ADAPTER (`bf8abc8f…`).
- `git diff 15c1329..HEAD -- jadro sterowniki programy biblioteki Makefile` = pusty: źródła produkcyjne niezmienione przed tym etapem; brak zmian trybów plików.
- Linia produkcyjna `15c132985586c97eed63fffa48976ad54c4630c1`, historyczna GPU-SAFE `48f0f8d1…` — bez zmian.

| Plik (stan przed → po) | SHA-256 przed (HEAD) | SHA-256 po |
|---|---|---|
| `jadro/gui/ekran.cpp` | `48adee2e6fcaf128215a489f543b5ee0bd9bf0c6b08959d57ded45d937e54d6f` | `b0ab14052356b12d14484fd40dfc5c4559848ae93d761bf6c11045a374479cd3` |
| `sterowniki/grafika/grafika.cpp` | `b8759e05be52f33c650cade6ff1767c3b1bee4dbd1deb1fde9c67e84edae3e75` | `f7ed419771c575a2e37cee051bbef0440b4e44f290f1acdf9868055520b425fb` |
| `sterowniki/virtio/virtio_gpu.cpp` | `6099c2f633571de866dd797e68bbbf2e0527c940ecb76fbb45657935bb4e16d3` | bez zmian |
| `testy/test_6s5a_gpu_desktop_own_host.cpp` (nowy) | — | `2b2ccd8fdbf96a665b915d85ddc5c16efb14444d07852dfed3a46d0f7fe7fca5` |
| `narzedzia/brb/mutanty_gpu_desktop_own.py` (nowy) | — | `2a8f16c0f595a85a5cbbb5109a7378db83245e23f09d312c5b4cad0aaf84ed81` |

## 2. Dokładne lokalizacje (bieżące numery linii)

| Element | Lokalizacja (przed → po) |
|---|---|
| gałąź błędu `zastosuj` | `jadro/gui/ekran.cpp:119–129` (zgłoszone 119–127); po poprawce 119–127 |
| `cofnij` (druga instancja) | `jadro/gui/ekran.cpp:66–93` |
| krok 0 `virtio_gpu_setup_framebuffer` | `sterowniki/virtio/virtio_gpu.cpp:1530–1532` (bez zmian) |
| `virtio_gpu_rollback_modeset_locked` | `virtio_gpu.cpp:1417–1471` (bez zmian) |
| `virtio_gpu_cmd_resource_create_2d` (wczesny `return true`) | `virtio_gpu.cpp` — warunek `drv->resource_id&&drv->fb_vaddr&&drv->fb_width==width&&drv->fb_height==height` |
| pożyczenie w `przygotuj_wlasnosc_sceny` | `sterowniki/grafika/grafika.cpp:1379–1386` (zgłoszone; zgodne) |
| `grafika_zmien_sprzet` | `grafika.cpp:4555` (ochrona 4562–4572) |
| `grafika_wymien_stan` (ponowny odczyt `fb_vaddr`) | `grafika.cpp:4774–4788` (wcześniej 4763–4777) |
| `grafika_przygotuj_ekran` / `grafika_zwolnij_stan` | `grafika.cpp:4542` / `4829` |
| `backbuffer_pozyczony` | `grafika.cpp:692` |
| `SterownikVirtioGPU::Inicjalizuj` / `KopiujNaEkran` | `grafika.cpp:542–640` (cel kopii `framebuffer_fizyczny`) |
| zwolnienie produkcyjne backingu | `jadro/gui/bufory_grafiki.cpp` `bufor_grafiki_zwolnij_sprawdzone` (odmapowanie slotu VA + `PmmZwolnijRamke`) |
| kolejność startu | `jadro/rdzen/kernel.cpp:3999` `ekran_inicjalizuj` → `:4004` `PrezentacjaStartu::zakoncz_inicjalizacje` |

## 3. Graf wywołań własności grafiki (rzeczywisty)

```
ekran_zastosuj_tryb / ekran_obsluz ──► zastosuj (ekran.cpp)
   grafika_pobierz_stan(&tx.stary)           ── migawka stanu (może zawierać pożyczony wskaźnik)
   grafika_przygotuj_ekran(t,&tx.nowy)       ── VirtIO po splashu: backbuffer_pozyczony=true, bez alokacji
   skladacz_przygotuj_ekran
   zablokuj_ekran()
   grafika_zmien_sprzet(t)                   ── jedyny wołający setup_framebuffer po aktywacji grafiki
       [POPRAWKA] ochrona: publikacja albo odmowa
       virtio_gpu_setup_framebuffer(prepare_only=true)
           krok 0: old && initial_scanout_pending && !old_scanout_pending
                   ──► virtio_gpu_rollback_modeset ──► rollback_modeset_locked
                        DETACH(fence) ► UNREF ► backing_rozstrzygnij_locked ► gpu_fb_free  (ZWOLNIENIE aktywnego B)
                        aktywny := stary A
           free_stale ► ... ► CREATE (pomijany dla wymiarów aktywnego) ► ATTACH ► (old := aktywny) ► aktywny := nowy, pending
   sukces: grafika_wymien_stan(tx.nowy)      ── JEDYNE miejsce uzgodnienia: backbuffer i SterownikEkranu := drv->fb_vaddr
           skladacz_obrazu_zloz_klatke ► ... ► transfer_and_flush (pierwsza pełna klatka: TRANSFER ► SET_SCANOUT ► FLUSH)
           odblokuj_ekran(); free_stale (pominięte, gdy pending)
   błąd:   [PRZED] virtio_gpu_rollback_modeset (usunięte)
           grafika_zmien_sprzet(tx.stary.tryb); odblokuj_ekran()   ── BEZ uzgodnienia grafiki
cofnij (ekran.cpp)
   grafika_zmien_sprzet(tx.stary.tryb) ── błąd: odblokuj, return false (BEZ uzgodnienia)
   sukces: grafika_wymien_stan(tx.stary) ► ... ► free_stale
kompozytor: skladacz_obrazu_zloz_klatke ► grafika_rozpocznij_skladanie ► przygotuj_wlasnosc_sceny (może pożyczyć)
            ► grafika_odtworz_tlo_skladania (zapis backbuffer) ► ... ► KopiujNaEkran (zapis do framebuffer_fizyczny)
```

Inni wołający `setup_framebuffer`: `virtio_gpu_init` (przed aktywacją grafiki), funkcje testowe w `tryb_testowy` (przed `grafika_aktywuj_virtio_gpu`). Po poprawce `virtio_gpu_rollback_modeset` nie ma wołających produkcyjnych poza krokiem 0.

## 4. Przejścia czasu życia backbuffera; pamięć pożyczona a własna

| Stan | `backbuffer` | cel kopii `SterownikEkranu::framebuffer_fizyczny` | Właściciel pamięci |
|---|---|---|---|
| splash / boot | własny (`bufor_grafiki_alokuj`) | `drv->fb_vaddr` | grafika / sterownik |
| pulpit VirtIO, wymiary zgodne | **pożyczony** = `drv->fb_vaddr` (`przygotuj_wlasnosc_sceny`) | `drv->fb_vaddr` | **sterownik** (CPU: grafika jest pożyczającym) |
| po udanym modesecie | pożyczony = nowy `drv->fb_vaddr` (`grafika_wymien_stan`) | nowy `drv->fb_vaddr` | sterownik |
| `tx.stary` / `tx.nowy` z `backbuffer_pozyczony` | wskaźnik w migawce niewiarygodny; `grafika_wymien_stan` odczytuje `fb_vaddr` ponownie; `grafika_zwolnij_stan` go nie zwalnia | — | sterownik |

Sterownik ma więc **dwóch pożyczających po stronie CPU**: pożyczony `backbuffer` (zapisy kompozytora) oraz `framebuffer_fizyczny` (zapisy `KopiujNaEkran`, także przy backbufferze własnym). Oba są uzgadniane z `drv->fb_vaddr` wyłącznie w `grafika_wymien_stan` / `grafika_aktywuj_virtio_gpu`; żadna gałąź błędu ich nie uzgadnia.

## 5. Analiza osiągalności

Warunek wejścia: aktywny zasób B z `initial_scanout_pending` przy starym A z potwierdzonym scanoutem (`old_scanout_pending=false`). Każdy runtime modeset używa `prepare_only=true`, więc `pending` jest zawsze ustawione po `setup`; kasuje je pierwsza udana pełna prezentacja w `zastosuj` (`skladacz_obrazu_zloz_klatke`). Prezentacja może się nie udać w poprawnym wykonaniu produkcyjnym: odpowiedź błędu urządzenia na TRANSFER_TO_HOST_2D lub SET_SCANOUT (ODRZUCONA, bez `has_error`, więc kolejne polecenia — w tym DETACH — działają), odrzucenie klatki przez `virtio_gpu_frame_gate` przy `TIMED_OUT_PENDING` z późniejszym odzyskaniem. Wtedy `free_stale` pomija A, a grafika pożycza B.

Następnie (ekran zablokowany) kolejna zmiana trybu albo `cofnij` (także automatyczne po 15 s bez potwierdzenia):

1. krok 0 wycofuje B: DETACH z fence potwierdzony → `gpu_fb_free(B)`; aktywny := A;
2. dalsze przygotowanie zawodzi → gałąź błędu nie wywołuje `grafika_wymien_stan`; po `odblokuj_ekran` oba wskaźniki grafiki wskazują zwolniony B.

Krok 2 zachodzi (a) przy dowolnym błędzie przydziału/CREATE/ATTACH trybu C albo (b) **deterministycznie przy żądaniu wymiarów A** (powrót, `cofnij`, limit 15 s): po kroku 0 aktywny jest A, więc `virtio_gpu_cmd_resource_create_2d` zwraca `true` bez wysłania CREATE, a ATTACH trafia do identyfikatora B usuniętego właśnie przez UNREF. QEMU (`virtio_gpu_resource_attach_backing`) odpowiada na nieistniejący zasób `ERR_INVALID_RESOURCE_ID` → `setup` = false. W wariancie (b) wystarcza **jedna** awaria urządzenia (pierwsza prezentacja B). Ślad poleceń bazy (`cofnij`): `DETACH(B) UNREF(B) ATTACH(bez CREATE) DETACH UNREF` — wnioskowanie o odpowiedzi QEMU jest źródłowe (atrapa nie modeluje istnienia zasobu; odpowiedź modelowana jednorazową regułą ODRZUC dla ATTACH).

Odróżnienie dowodów: sekwencja A–L, zwolnienie i zapis po zwolnieniu — **wykonawcze** (host, produkcyjny przepływ); odpowiedź QEMU na ATTACH do nieistniejącego zasobu oraz skutki w jądrze (§7) — **wnioskowanie źródłowe**.

## 6. Reprodukcja bazowa

Wiązka: `testy/test_6s5a_gpu_desktop_own_host.cpp` — wzorzec `test_display_geometry_host.cpp` (dołącza `test_splash_production_path.cpp` i produkcyjny `jadro/gui/ekran.cpp`); produkcyjne obiekty `grafika.cpp`, `skladacz_obrazu.cpp`, `virtio_gpu.cpp`, `virtio_pci.cpp`, `virtqueue.cpp`, `dma.cpp`, `pmm.cpp`; atrapa urządzenia i wyrocznia GPU-SAFE (`gpu_wyrocznia_backingu.h`) bez zmian. Backing: `host_fb_alloc` / `host_fb_free_wynik` (zwolnienie = `std::free` → ASan). Wstrzyknięcia wyłącznie na istniejących granicach: jednorazowe reguły wyroczni, `g_mock.gpu_fail_cmd_type`, opakowanie stubu `bufor_grafiki_alokuj`. Kolejność startu produkcyjna (`zakoncz_inicjalizacje` po `ekran_inicjalizuj`). Każdy przypadek w osobnym procesie (`fork`) od wspólnego stanu „tryb A aktywny, pożyczony”.

Wyrocznia: (1) strukturalna — klasyfikacja wskaźnika grafiki: `POZYCZONY-AKTYWNY` / `STARY-ZACHOWANY` / `ZATRZYMANY-TERMINALNY` / `ZWOLNIONY` / `WLASNY` oraz niezmienniki A, B, D, E, F, H, I; (2) wykonawcza — rzeczywista pełna klatka kompozytora (E1) i kopia `SterownikEkranu` (E2).

Przebieg `gdo-test-bazowy-3` (lustro HEAD `lustro-bazowe-3`: 305 śledzonych plików `jadro`/`sterowniki` = blob HEAD), sekwencja A–L:

```
A  bb=…9e9000 POZYCZONY-AKTYWNY 1280x720  drv.res=1                                   NIEZMIENNIKI-OK
B–E A.fb=…9e9000 B.fb=…faa000 B.res=2; bb=B POZYCZONY-AKTYWNY 1920x1080 pending=1 old.res=1  NIEZMIENNIKI-OK
F–I zastosuj(C)=3 (EKRAN_SPRZET)  B.zwolniony=1  A.aktywny=1
J–K bb=…faa000 klasa=ZWOLNIONY pozyczony=1 tryb=1920x1080 | drv.res=1 fb=A 1280x720   NARUSZENIE I-A, I-B/D
L  ERROR: AddressSanitizer: heap-use-after-free WRITE size 4 at B
     #0 wypelnij_wiersz32 grafika.cpp:280  #1 grafika_odtworz_tlo_skladania grafika.cpp:1549  #2 skladacz_obrazu_zloz_klatke
   freed by: host_fb_free_wynik ◄ gpu_fb_free virtio_gpu.cpp:55 ◄ virtio_gpu_backing_rozstrzygnij_locked :1085
     ◄ virtio_gpu_rollback_modeset_locked :1439 ◄ virtio_gpu_rollback_modeset :1476 ◄ virtio_gpu_setup_framebuffer :1531
     ◄ grafika_zmien_sprzet grafika.cpp:4562 ◄ zastosuj ekran.cpp:120
```

(pełny stos zwolnienia: `gdo-reprodukcja-bazowa-stos-1`, dowód pomocniczy, §15).

Rozróżnienie zasobów w bazie: zwolnione — B (`zwolnien=1`); zachowane — A jako `old` do kroku 0, potem aktywny; żywe własne — tapety/bufory grafiki (`wlasne=2`); pożyczone — B (nieaktualnie); nierozstrzygnięty dostęp urządzenia — przypadek DETACH bez echa fence: B → rekord zatrzymany (terminalny), a grafika nadal pisze do niego (naruszenie I-H, bez UAF).

## 7. Mechanizm i ocena wagi

Mechanizm: **zwolnienie aktywnego backingu przez krok 0 sterownika przy aktywnym pożyczającym po stronie CPU** (naruszenie niezmienników B i C) połączone z **brakiem uzgodnienia stanu grafiki w gałęziach błędu** `zastosuj` i `cofnij` (D, I). Potwierdzenie DETACH po stronie urządzenia kończy dostęp urządzenia, ale nie własność CPU.

Skutek w jądrze (wnioskowanie źródłowe, nie natywne): `bufor_grafiki_zwolnij_sprawdzone` odmapowuje slot VA (64 MiB, 48 slotów, przydział first-fit) i oddaje ramki do PMM. Kolejna klatka kompozytora pisze więc pod odmapowany VA (wyjątek strony w trybie jądra w kontekście kompozytora — utrata dostępności) albo, po ponownym przydziale tego slotu (np. tapeta, nowy backing D, bufor własny), do innego bufora grafiki — w tym backingu przyłączonego do urządzenia (naruszenie integralności grafiki/DMA). Ramki PMM poza slotem nie są osiągalne przez nieaktualny VA.

Waga: **wysoka** dla dostępności i integralności podsystemu grafiki; prawdopodobieństwo **niskie–umiarkowane** (wymaga błędu urządzenia przy pierwszej prezentacji nowego trybu; potem w wariancie (b) zwykły powrót/limit 15 s wystarcza). Nie dotyczy diagnostyki GPU1 (pre-desktop) i nie unieważnia G0–G5.

## 8. Ocena kierunków i wybrana poprawka minimalna

| Kierunek | Ocena |
|---|---|
| D1: przejście grafiki na bufor własny przed potencjalnie zwalniającym wycofaniem | **niewystarczający sam**: drugi pożyczający (`framebuffer_fizyczny`) nadal wskazuje B → `KopiujNaEkran` kopiuje do zwolnionej pamięci; po nieudanym przywróceniu wymiary sterownika (A) ≠ wymiary trybu grafiki (B), więc ponowna inicjalizacja `SterownikEkranu` z wymiarów sterownika groziłaby przepełnieniem; dodatkowo awaria alokacji bufora zastępczego prowadziłaby do `ekran.cpp:123`, które wycofałoby pożyczony B |
| D2: uzgodnienie grafiki z rzeczywistym backingiem przed odblokowaniem | **niewystarczający sam**: gdy przywrócenie się nie uda, sterownik jest w trybie A, a dla A nie istnieje przygotowany stan grafiki (tapeta, warstwy, geometria) — uzgodnienie wymagałoby przeprojektowania transakcji |
| **Wybrana: zapobieżenie zwolnieniu przy aktywnym pożyczającym** | krok 0 nie może zwolnić backingu, do którego odwołuje się grafika: grafika najpierw publikuje oczekującą zamianę istniejącym potokiem (`PrzeniesNaEkran` → TRANSFER/SET_SCANOUT/FLUSH); jeśli scanout nadal niepotwierdzony — odmowa zmiany **bez dotykania sterownika** (fail closed) |

Zmiana 1 — `sterowniki/grafika/grafika.cpp`, `grafika_zmien_sprzet` (VirtIO), przed `virtio_gpu_setup_framebuffer`:

```cpp
if(drv->old_resource_id&&drv->initial_scanout_pending&&!drv->old_scanout_pending){
    PrzeniesNaEkran();
    if(drv->initial_scanout_pending){
        SerialLog("[GRAFIKA] Zmiana trybu odrzucona: aktywny bufor VirtIO-GPU nieopublikowany.\n");
        return false;
    }
}
```

Predykat jest dokładnie warunkiem kroku 0 (sprawdzane testem `predykat-zgodny-z-krokiem-0`). Po poprawce krok 0 nie wykonuje się z pulpitu, gdy grafika odwołuje się do B: albo B zostaje opublikowany (krok 0 pominięty, A zwolniony zwykłym `free_stale` — grafika do A się nie odwołuje), albo zmiana jest odrzucona i B pozostaje aktywny, żywy i przyłączony.

Zmiana 2 — `jadro/gui/ekran.cpp`, gałąź błędu `zastosuj`: usunięte bezpośrednie `virtio_gpu_rollback_modeset(gdrv)`. Analiza przypadków (bez poprawki): po nieudanym `setup` pola `old_*` są albo wyzerowane przez krok 0 / `free_stale`, albo wycofanie jest odmówione tym samym warunkiem (brak miejsca na zatrzymanie, wyciszanie) — wywołanie nie miało skutku w żadnym osiągalnym stanie. Po zmianie 1 (odmowa przy `old=A`, B pending) wywołanie zwolniłoby pożyczony B (mutant M3 to potwierdza).

Kolejność względem pozostałych operacji (zastosuj/cofnij): `zablokuj_ekran` → [publikacja B lub odmowa] → (wycofanie sterownika już niemożliwe przy pożyczającym) → DETACH/zwolnienie dotyczy wyłącznie starego A (grafika go nie używa) → przygotowanie nowego backingu → przy sukcesie `grafika_wymien_stan` (przejście własności) → kompozytor → `odblokuj_ekran`; przy błędzie przywrócenie = wymiary B równe aktywnemu → `true` bez zmian sterownika → `odblokuj_ekran` publikuje spójny stan. Bufor zastępczy nie jest alokowany (J: nie dotyczy; awaria alokacji w `grafika_przygotuj_ekran` kończy transakcję przed blokadą — test `awaria-alokacji`). Warunki GPU-SAFE (fence, reset, retencja, wycofanie w sterowniku) są nietknięte; `virtio_gpu.cpp` i `virtio_gpu.h` bez zmian. Brak rejestru własności, liczników referencji i automatycznego odzyskiwania.

Zmiana zachowania (świadoma, fail closed): gdy urządzenie trwale odrzuca pierwszą prezentację nowego trybu, kolejna zmiana trybu (lub `cofnij`) zwraca błąd zamiast wycofania w sterowniku; po odzyskaniu prezentacji zmiany działają normalnie (`odmowa-nieopublikowanego`, `kolejna-udana`). Odrzucenie jest logowane.

## 9. Niezmienniki przed i po

| Niezmiennik | Przed | Po |
|---|---|---|
| A brak dostępu do zwolnionego backingu | **NARUSZONY** (UAF w 7 przypadkach) | spełniony (16/16, E1/E2 OK) |
| B pożyczony backing ważny przez cały czas pożyczki | **NARUSZONY** | spełniony |
| C zakończenie po stronie urządzenia nie autoryzuje zwolnienia przy pożyczającym CPU | **NARUSZONY** (krok 0) | spełniony (publikacja albo odmowa) |
| D stan grafiki = rzeczywisty stan sterownika po nieudanym modesecie | **NARUSZONY** | spełniony |
| E przywrócenie trybu nie przywraca nieaktualnego wskaźnika | spełniony przy sukcesie; **NARUSZONY** w `cofnij` z błędem | spełniony (`normalny-rollback`, `cofnij-nieudane`) |
| F nowy backing o tych samych wymiarach ≠ zwolniony | **NARUSZONY** (D przy grafice na B) | spełniony (`te-same-wymiary-inna-tozsamosc`) |
| G nierozstrzygnięty wynik → retencja GPU-SAFE | spełniony w sterowniku | spełniony (bez zmian sterownika) |
| H rekord terminalny nigdy jako pamięć wielokrotnego użytku | **NARUSZONY** (grafika pisała do zatrzymanego B) | spełniony (zatrzymany backing żywy, nieużywany, nigdy nie zwolniony) |
| I odblokowanie nie publikuje nieważnego stanu | **NARUSZONY** | spełniony |
| J awaria alokacji zastępczego bufora → fail closed | nie dotyczy (poprawka nie alokuje); awaria alokacji transakcji: spełniony | spełniony |
| K udane zmiany trybu działają | spełniony | spełniony (regresje §13) |
| L brak nowego rejestru własności | — | spełniony |

## 10. Wykonywalne testy ukierunkowane

`gdo-test-bazowy-3` (lustro HEAD) vs `gdo-test-poprawiony-3` (drzewo robocze); identyczna binarka testu, ASan/UBSan, `halt_on_error=1`.

| Przypadek | Baza | Poprawka |
|---|---|---|
| `reprodukcja-A-L` (C: CREATE trwale odrzucony) | FAIL — UAF | PASS |
| `kolejna-nieudana-jednorazowa` (C: CREATE odrzucony raz; baza tworzy D o wymiarach B) | FAIL — UAF | PASS |
| `sukces-A-B` | PASS | PASS |
| `niepelna-prezentacja-B` (+ późniejsza udana klatka, A→zwolniony) | PASS | PASS |
| `kolejna-udana` (B pending → C sukces) | PASS | PASS |
| `normalny-rollback` (`cofnij`, nowy backing ≠ A) | PASS | PASS |
| `nierozstrzygniety-DETACH` (każdy DETACH bez echa fence) | FAIL — I-H, grafika na zatrzymanym B | PASS (retencja A, nigdy nie zwolniony) |
| `odmowa-nieopublikowanego` (prezentacja trwale odrzucana) | FAIL — B zatrzymany, grafika na nim | PASS (B żywy, przyłączony, brak DETACH) |
| `cofnij-nieudane` (ATTACH do nieistniejącego zasobu) | FAIL — UAF | PASS |
| `powrot-do-wymiarow-A` | FAIL — UAF | PASS |
| `awaria-alokacji` (bufor trybu C) | PASS | PASS |
| `te-same-wymiary-inna-tozsamosc` | PASS | PASS |
| `predykat-zgodny-z-krokiem-0` | FAIL (brak ochrony) | PASS |
| `powtarzane-niepowodzenia` (4 cykle; ≤2 backingi) | FAIL — UAF | PASS |
| `odzyskanie` (po awarii poprawna zmiana) | FAIL — UAF | PASS |
| `kursor-i-scanout` (ruch kursora, wyrocznia 0 naruszeń) | FAIL — UAF | PASS |
| **Razem** | **6 PASS / 10 FAIL** | **16/16 PASS**, 301 asercji, 26 punktów dowodowych NIEZMIENNIKI-OK |

Wyrocznia urządzenia GPU-SAFE była aktywna we wszystkich przypadkach: 0 naruszeń (żadne zwolnienie strony przyłączonej ani objętej oczekującym ATTACH).

## 11. Ograniczenia testów

- Wiązka jednowątkowa: brak współbieżnego kompozytora; blokada ekranu jest modelowana asercją (`zablokuj/odblokuj`).
- Atrapa nie modeluje istnienia zasobu (ATTACH do nieistniejącego id) — odpowiedź QEMU wstrzyknięta jawnie.
- Backing hosta to `posix_memalign`, nie sloty `bufory_grafiki` z odmapowaniem; produkcyjna semantyka zwolnienia (§7) jest wnioskowaniem źródłowym.

## 12. Ukierunkowana kampania mutacyjna

`narzedzia/brb/mutanty_gpu_desktop_own.py` — lustro `mutanty/lustro-1` (osobne obciążenie), obiekty wzorcowe, wyrocznia = test ukierunkowany. Przebieg `gdo-mutanty-1`: baza 16/16 PASS, 273 s, wynik `kampania-1/wynik.json` (`88ded11d…`).

| Mutant | Wynik | Wykryły (przykłady) |
|---|---|---|
| M1 usunięcie przejścia własności przed zwolnieniem | **WYKRYTY** | 10 przypadków (UAF) |
| M2 wynik publikacji ignorowany | **WYKRYTY** | `odmowa-nieopublikowanego` |
| M3 bezpośredni rollback w gałęzi błędu ekranu | **WYKRYTY** | `odmowa-nieopublikowanego` |
| M4 osłabiony predykat (bez `old_scanout_pending`) | **WYKRYTY** | `predykat-zgodny-z-krokiem-0` (wyłącznie kontrola tekstowa: osłabienie zaostrza odmowę, behawioralnie nieodróżnialne w wiązce) |
| M5 publikacja nieaktualnego pożyczonego wskaźnika | **WYKRYTY** | 15 przypadków |
| M6 pożyczony traktowany jako własny (zwolnienie) | **WYKRYTY** | 13 przypadków |
| M7 odblokowanie przed przywróceniem stanu | PRZEŻYŁ | równoważny w jednowątkowej wiązce (brak kompozytora między odblokowaniem a przywróceniem; ponadto po poprawce przywrócenie nie zmienia sterownika) — granica wyroczni |
| M8 odmowa bez próby publikacji | **WYKRYTY** | `kolejna-udana` i 4 inne |

Mutant „ignorowanie awarii alokacji bufora zastępczego” nie ma odpowiednika — poprawka nie alokuje bufora (J nie dotyczy). Wynik: **7/8 wykryte**, 1 przeżył z udokumentowanym powodem, 0 nieważnych.

## 13. Regresje GPU-SAFE i grafiki (`regresja.sh`, `gdo-regresja-2`, obiekty bieżących źródeł)

| Zestaw | Wynik |
|---|---|
| R1 `test-virtio-pci` (GPU-SAFE: klasyfikacja wyników, ATTACH/DETACH z fence, potwierdzenie resetu, nierozstrzygnięte polecenia, ograniczenia ponownego użycia id, retencja terminalna, cykle modesetu/rollbacku) — procedura dzielona | **223/223 rc=0, 0 FAIL, 0 naruszeń wyroczni**; skan instrukcji uprzywilejowanych 0 |
| R2 `test-display-geometry-host` (transakcja ekranu, zwykłe zmiany i `cofnij`) | 634 checks PASS |
| R3 `test-splash-production-path` (inicjalizacja, kompozytor, scanout, modeset startowy) | 12 985 106/12 985 106 PASS |
| R4 `test-pointer-graphics-host` | **NIE URUCHOMIONY**: cel nie linkuje się także na obiektach bazowych (`dma.cpp` → `PmmZwolnijCiagleRamki` od `bf9605e` VIRTIO-R; cel nie linkuje PMM) — usterka istniejąca, nienaprawiana; kursor pokrywają R2, R3 i `kursor-i-scanout` |
| R5 `test-gpu-quiesce-host` | 41/41 PASS |
| R6 `display-mode-policy` | PASS |

Nie uruchamiano kampanii V6, loadera ani natywnych kampanii awaryjnych.

## 14. Budowa produkcyjna

Izolowane drzewo `prod-src` (HEAD `git archive` bez `docs/` + nakładka 4 plików: `ekran.cpp`, `grafika.cpp` oraz dwa pliki testowe niekompilowane przez `make`), 2202 pliki, 0 `.o`. `x86_64-linux-gnu-g++-13`, `make -j1 system_operacyjny.bin`: rc=0, 3:05, RSS 340 MiB (szczyt scope 407 MiB); audyt stosu rc=0. Drzewo budowy = drzewo robocze = lustro mutacji (skróty zmienionych plików identyczne).

| Artefakt | SHA-256 | Rozmiar |
|---|---|---|
| `.brb-build/6s5a-gpu-desktop-own-r/prod/prod-6s5a-gdo.elf` | `1ff7343f136d04e2ad7cc06621112d5bb85c5f8196733c5f469f4374d5ef20a9` | 15 004 096 B |
| `.brb-build/6s5a-gpu-desktop-own-r/prod/prod-6s5a-gdo.stripped` | `bf142a326879686d0c0245b9aa24fc1d203ae54dd33650c3455eafccd4dee2e8` | 9 623 024 B |
| zatwierdzona produkcja (zachowana) `prod-6s5a-lof3.elf` / `.stripped` | `f93a02ea…` / `b988d35f…` | bez zmian |

Weryfikacja `gdo-prod-weryfikacja-1`: **15/15 PASS** — G1 `ekran.o` bez odwołania do `virtio_gpu_rollback_modeset`; G2 funkcja zachowana w ELF (krok 0); G3 symbole; G4 napis odmowy obecny; S6 słabe hooki 47/196/0; S7 brak haków hosta (makra 0, symbole 0); S9 ostrzeżenia identyczne z lof3 (29, żadnych nowych); S10 największa ramka 5536 B, 0 różnic dla `grafika_zmien_sprzet`, `PrzeniesNaEkran`, `zastosuj`, `cofnij`, `grafika_wymien_stan`; S11 granica obrazu PASS, `__kernel_end` 0xdd6000, **margines 172 032 B (bez zmian)**; S12 pula PT `maks_pt` 8, brak odrzuceń; S13 W^X 124/0; S14 R1B PASS=201; S15 nagłówki/ABI grafiki, ekranu, VirtIO-GPU, kompozytora, PMM/VMM i `virtio_gpu.cpp` bez zmian.

Zużycie statyczne względem lof3: `.text` +128 B, `.rodata` +64 B, `.data`/`.bss` bez zmian (reszta różnic: sekcje `.debug_*`). Publiczne ABI grafiki i aplikacji bez zmian.

## 15. Inwentarz zmian, przebiegi i integralność

Proponowany commit (4 pliki + raport):

| Plik | Rodzaj | SHA-256 |
|---|---|---|
| `sterowniki/grafika/grafika.cpp` | zmieniony (produkcja) | `f7ed4197…` |
| `jadro/gui/ekran.cpp` | zmieniony (produkcja) | `b0ab1405…` |
| `testy/test_6s5a_gpu_desktop_own_host.cpp` | nowy (test ukierunkowany) | `2b2ccd8f…` |
| `narzedzia/brb/mutanty_gpu_desktop_own.py` | nowy (kampania mutacyjna) | `2a8f16c0…` |
| `docs/brb/faza-6-s-5a-gpu-desktop-own-r.md` | nowy (ten raport) | w inwentarzu |

Integralność historyczna (`gdo-historia-1`, tylko odczyt, `posix_fadvise(DONTNEED)`): 12 inwentarzy zgodnych — w tym **GPU-NATIVE-PREP `74a6135627a7…` 192/192** (2 wpisy `REPO:` plików zmienionych później przez commit ADAPTER zgodne z blobami `0679088`), **GPU-NATIVE-ADAPTER `bf8abc8f4fcd…` 794/794**, LOADER-OWN-FIX 202 wpisy (200 + 2 udokumentowane niestabilne logi) — oraz 30 tożsamości artefaktów (produkcja lof3 `f93a02ea`/`b988d35f`, GPU1 ELF `55c7a903`, stripped, ISO, kontrakty PREP/ADAPTER) ZGODNE. Żadnego inwentarza, kontraktu ani decyzji nie regenerowano.

Przebiegi oznaczone (każdy z plikiem `.txt`):
- **ZASTĄPIONE**: `gdo-budowa-bazowa-1…2` (błędy kompilacji/linkowania testu), `lustro-bazowe` + `gdo-budowa-bazowa-4`, `lustro-bazowe-2` + `gdo-budowa-bazowa-5` (lustro `git archive` bez `czcionki/` i nagłówków generowanych), `gdo-budowa-bazowa-6` (brak `obrazy/`), `gdo-reprodukcja-bazowa-1` i `-stos-1` (fikstura bez `zakoncz_inicjalizacje`; wynik UAF pozostaje dowodem pomocniczym), `gdo-test-bazowy-2`, `gdo-test-poprawiony-2`, `gdo-test-bazowy-cofnij-1` (przypadek `cofnij` wstrzykiwał CREATE, którego sterownik w tym stanie nie wysyła);
- **NIEWAŻNE**: `gdo-test-poprawiony-1` (fikstura w stanie startowym — publikacja zawsze zablokowana), `gdo-regresja-1` (strażnik W6 przy całej binarce `test-virtio-pci` w jednym procesie; powtórzone procedurą dzieloną), wynik R4 w `gdo-regresja-2` (błąd skryptu);
- **NIE URUCHOMIONY**: `gdo-regresja-r4-1` (usterka istniejąca; potwierdzenie bazowe `gdo-regresja-r4-baza-1`).

## 16. Zgodność artefaktu GPU1

GPU1 (ELF `55c7a903…`, ISO `350e8a0b…`) zbudowano z `15c1329` + nakładki diagnostycznej (`virtio_gpu.cpp`, `kernel.cpp`); **nie zawiera** zmian `grafika.cpp` i `ekran.cpp`. Scenariusz GPU1 działa przed aktywacją grafiki pulpitu, nie wywołuje `grafika_zmien_sprzet` ani gałęzi błędu `zastosuj`/`cofnij`, a `virtio_gpu.cpp` jest niezmieniony — dowody G0–G5 pozostają merytorycznie reprezentatywne dla sterownika. GPU1 **nie** reprezentuje jednak nowej linii bazowej produkcji jako całości i nie testuje zmienionych źródeł. Nie przebudowano go.

Rekomendacja dla etapu finalizacji artefaktu (po akceptacji i commicie): przebudować GPU1 z nowego commitu (nakładka GPU bez konfliktu — zmienione pliki nie są przez nią łatane), zregenerować tożsamość i kontrakt. W tym samym etapie zaplanowane usprawnienia obserwacji (nie wdrażane teraz): rzeczywisty `used_len` odpowiedzi BACKING; rzeczywisty `resp_len` lub autorytatywna oczekiwana długość; rzeczywisty odczytany status resetu zamiast stałej; pełna syntetyczna integracja ścieżki B; dynamiczna fikstura rejestrów QMP dla mutanta M11.

## 17. Zasoby

Wszystkie obciążenia sekwencyjnie przez `uruchom_obciazenie.py` (768M / 1G / swap 0), z separacją kopiowania drzew (`gdo-lustro-*`, `gdo-mutanty-lustro-1`, `gdo-wypakuj-1`) od obciążeń sanitizera i budowy. Szczyty: test ukierunkowany 366 MiB; regresje 496 MiB; budowa produkcyjna 407 MiB; MemAvailable minimum 4130 MiB; swap 0; jedna interwencja strażnika (`gdo-regresja-1`, oznaczona). systemd-oomd, swap i globalny page cache nietknięte. Brak QEMU/KVM/TCG. Logi aktywnie zapisywane nie weszły do inwentarza końcowego.

## 18. Pozostałe ograniczenia

- Brak weryfikacji natywnej; skutki w jądrze (§7) i odpowiedź QEMU na ATTACH do nieistniejącego zasobu — wnioskowanie źródłowe.
- **Odrębne ustalenie źródłowe (niepoprawione, sterownik poza zakresem przebudowy):** po wycofaniu w kroku 0 `virtio_gpu_setup_framebuffer` nie sprawdza ponownie wymiarów aktywnego zasobu, a `virtio_gpu_cmd_resource_create_2d` pomija CREATE dla wymiarów aktywnego — ATTACH trafia do zwolnionego identyfikatora. Po poprawce ścieżka nie jest osiągalna z pulpitu; pozostaje utajona dla wołających przed aktywacją grafiki (init, `tryb_testowy`). Zalecana osobna decyzja.
- Predykat ochrony powiela warunek kroku 0 (bez zmiany `virtio_gpu.cpp`, by nie naruszać nakładki GPU1); zgodność pilnuje test tekstowy — zmiana kroku 0 bez zmiany ochrony zostanie wykryta.
- Fail closed: przy trwałej niezdolności urządzenia do prezentacji nowego trybu zmiany trybu (i `cofnij`) są odmawiane do czasu udanej prezentacji.
- Wiązka jednowątkowa (M7); `pointer-graphics` nieuruchamialny w HEAD (usterka istniejąca).
- W11 PARTIAL; faza 6-S.5a i ZT-12 niezamknięte; brak sesji natywnych, f1–f4, Multiboot2, IOMMU, W-2, 6-S.5b.

## 19. Rekomendowany następny etap

1. Akceptacja i commit właściciela (inwentarz §15).
2. Etap finalizacji artefaktu GPU1 z nowego commitu wraz z usprawnieniami obserwacji (§16) i ponowną regeneracją kontraktu `kvm-gpu-1` — osobna autoryzacja.
3. Osobna decyzja w sprawie ustalenia źródłowego kroku 0 / `create_2d` (§18).
4. Weryfikacja natywna ścieżki pulpitu (np. wymuszona odmowa pierwszej prezentacji) — wyłącznie po osobnej autoryzacji.

**QEMU launches 0. Native validation NOT PERFORMED. Host verification only.**
