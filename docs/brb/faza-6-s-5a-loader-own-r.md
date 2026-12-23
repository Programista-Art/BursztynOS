# Faza 6-S.5a-LOADER-OWN-R — ograniczony przegląd własności zasobów na ścieżkach błędów loadera

Status: **PRZEGLĄD ZAKOŃCZONY — wymaga akceptacji właściciela.** Faza 6-S.5a i ZT-12 pozostają otwarte.
Ten etap obejmował wyłącznie:
- przegląd źródeł;
- uruchomienie wybranych istniejących testów hosta.

Nie zmieniono żadnego pliku produkcyjnego, nie uruchomiono QEMU/KVM/TCG i nie wykonano żadnej sesji natywnej.

Oznaczenia klasy wniosku:
- **[D]** — właściwość udowodniona testem albo dowodem natywnym;
- **[K]** — wniosek wyprowadzony z kodu (statyczna analiza bieżącego HEAD);
- **[T]** — wynik testu hosta z tego etapu;
- **[H]** — hipoteza, niezweryfikowana.

HOST PASS NIE JEST NATYWNYM PASS. DEKLARACJA NIE JEST DOWODEM.

## 1. Tożsamości

| Element | Wartość |
|---|---|
| Gałąź | `feature/bootloader` |
| HEAD | `378b316a03b6de77355ba57b76d28a88f646b22a` (== `origin/feature/bootloader`) |
| Rodzic HEAD | `2bb78f2` (V6-OBS-R) |
| Zawartość HEAD | wyłącznie `docs/brb/faza-6-s-5a-v6-obs-r-natywna.md` (316 wstawień) |
| Drzewo robocze na starcie | czyste (`git status --porcelain` puste) |
| Źródła produkcyjne | `git diff 48f0f8d HEAD -- jadro sterowniki Makefile` puste |
| Inwentarz dowodów natywnych V6-OBS-R | `dowody-kvm-3-v6-obs-r-1.sha256` = `fabaa050…`, 507 wpisów, 0 błędów (weryfikacja strumieniowa pod uruchamiaczem 768M/1G/0) |
| Kompilator | `g++-13` / `g++` 13.4.0 (Ubuntu 13.4.0-10ubuntu1) |

Skróty SHA-256 (pierwsze 16 znaków) przeglądanych plików:

| Plik | SHA-256 |
|---|---|
| `jadro/fs/loader.cpp` | `a389916eb568ec66` |
| `jadro/mm/vmm.cpp` | `a32bdff296d3caa4` |
| `jadro/mm/stos_jadra.cpp` | `60b34a7430d37500` |
| `jadro/mm/wlasnosc_ramek.h` | `39c48018158eee1d` |
| `jadro/mm/pmm.cpp` | `15ebf026e01e9108` |
| `jadro/bws/sprzatanie_procesu.h` | `f52b063dc26caa31` |
| `jadro/bws/scheduler.cpp` | `3752ed69b5da3ba0` |
| `jadro/fs/wybor_slotu_procesu.h` | `88201af0854352e1` |
| `testy/test_dzwieku_loader.cpp` | `549f5a5b07e4da1d` |

## 2. Pliki i funkcje objęte przeglądem

### Loader — `jadro/fs/loader.cpp`

| Element | Lokalizacja | Rola |
|---|---|---|
| deklaracja słaba `ZniszczPrzestrzenAdresowaProcesu` | :69 | wrapper `void` z VMM |
| `wyzeruj_znane_pola_procesu` | :495 | zeruje `przestrzen_adresowa`, `cr3` i inne pola |
| `zarezerwuj_slot_procesu` | :551 | wybór slotu; stan `PROCES_ZABLOKOWANY`; nowa generacja |
| `zwolnij_rezerwacje_procesu` | :605 | zerowanie pól i argumentu; slot → `PROCES_PUSTY` |
| `posprzataj_przestrzen_po_bledzie` | :1081-1095 | jedyna funkcja sprzątania przestrzeni w loaderze |
| `uruchom_program_z_pliku_impl` | ok. :1200-1700 | sekwencja ładowania |

Wywołania `posprzataj_przestrzen_po_bledzie` są w trzech miejscach:
- :1571 — błąd mapowania obrazu albo stosu Ring 3;
- :1614 — błąd translacji CR3;
- :1658 — błąd kopiowania argumentu startowego.

### VMM — `jadro/mm/vmm.cpp`

| Element | Lokalizacja | Rola |
|---|---|---|
| `VMM_MAKS_PRZESTRZENI = 256`, `g_rejestr_przestrzeni` | :1191-1192 | rejestr przestrzeni procesów |
| `g_przestrzenie_zatrzymane` | :1928 | licznik przestrzeni zatrzymanych |
| `zniszcz_hierarchie_procesu` | :1938 | wywołuje `WlasnoscRamek::zniszcz_hierarchie` i dolicza liczniki ramek |
| `VmmZniszczPrzestrzenProcesuSprawdzona` | :2888 | zwraca wynik 0–4 |
| `ZniszczPrzestrzenAdresowaProcesu` | :2995 | wywołuje powyższą funkcję w formie `(void)…` |

### Pozostałe moduły

- **Logika własności ramek** (`jadro/mm/wlasnosc_ramek.h`):
  - klasyfikacja `Skutek`: ZWOLNIONA / ZACHOWANA / ANOMALIA / NIEROZSTRZYGNIĘTA;
  - szablon `zniszcz_hierarchie`.
- **PMM** (`jadro/mm/pmm.cpp:2109-2125`): kolejność odmów w `PmmZwolnijRamke`.
- **Stos jądra** (`jadro/mm/stos_jadra.cpp`):
  - `stos_jadra_przydziel` (:242), `stos_jadra_zwolnij_sprawdzone` (:311);
  - `stos_jadra_slot_terminalny`;
  - `stos_jadra_zwolnij` (wrapper `void`).
- **Wybór slotu** (`jadro/fs/wybor_slotu_procesu.h`): pomija slot PUSTY, którego stos jest terminalny.
- **Scheduler**:
  - `jadro/bws/sprzatanie_procesu.h` — maszyna stanów sprzątania, `zniszcz_przestrzen_procesu`;
  - `jadro/bws/scheduler.cpp` :640-695 (reaper), :1711-1735 (`zazadaj_zakonczenia_impl`), :1810 (`scheduler_nowy_proces_w_slocie`).

## 3. Graf wywołań (ścieżka błędu po utworzeniu przestrzeni)

```
uruchom_program_z_pliku_impl
 ├─ zarezerwuj_slot_procesu ─ WyborSlotuProcesu::wybierz(PUSTY && !stos_jadra_slot_terminalny)
 │                           └─ scheduler_nowy_proces_w_slocie (g_generacja_procesu[pid] = g_nastepna_generacja++)
 ├─ stos_jadra_przydziel(pid)           (odmawia dla slotu stosu terminalnego)
 ├─ UtworzPrzestrzenAdresowaProcesu     (rejestracja w g_rejestr_przestrzeni; pełny rejestr -> nullptr)
 ├─ mapuj_segment_* / mapuj_stos_uzytkownika / WirtualnyDoFizycznego / kopiuj_argument_startowy
 │    └─ [błąd] posprzataj_przestrzen_po_bledzie(pml4)
 │              └─ ZniszczPrzestrzenAdresowaProcesu(pml4)         [void]
 │                   └─ (void)VmmZniszczPrzestrzenProcesuSprawdzona(pml4)  -> 0..4 ODRZUCONY
 │                        └─ zniszcz_hierarchie_procesu -> WlasnoscRamek::zniszcz_hierarchie
 │                             └─ PmmZwolnijRamke / zwolnij_odwolanie_kodu / zwolnij_ramke_tablicy
 │         stos_jadra_zwolnij(pid)       [void, wewnątrz rekord terminalny stosu]
 │         zwolnij_rezerwacje_procesu(pid) -> wyzeruj_znane_pola_procesu; stan PROCES_PUSTY
 └─ [sukces] __atomic_store(PROCES_GOTOWY, RELEASE)   (publikacja)
```

Ścieżka schedulera dla porównania:

```
posprzataj_zakonczone_procesy -> SprzatanieProcesu::wykonaj
  -> zniszcz_przestrzen_procesu: 0 -> wyczysc_przestrzen; 1 -> ponów; 2/3/4 -> Niepoprawna -> BladTerminalny
  -> BladTerminalny: zasoby.blad_terminalny = true, slot KONCZACY (nigdy PUSTY), wskaźnik przestrzeni zachowany
```

## 4. Przejścia własności [K]

| Zasób | Właściciel przed błędem | Operacja sprzątania | Właściciel po błędzie (wynik 0) | Właściciel po błędzie (wynik 4) |
|---|---|---|---|---|
| PML4 i tablice prywatne | rejestr VMM + `pml4_procesu` (zmienna lokalna loadera) | `VmmZniszczPrzestrzenProcesuSprawdzona` | brak (zwolnione do PMM) | **rejestr VMM** (ponowna rejestracja) + wpisy tablic; loader gubi wskaźnik |
| Ramki prywatne (dane, BSS, stos Ring 3) | wpisy PT przestrzeni | jak wyżej (liść po liściu) | PMM | ramka nieprzyjęta: wpis PT przywrócony (tożsamość PA w tablicy) |
| Ramki kodu (zapieczętowane) | strefa kodu + wpis PT | `zwolnij_odwolanie_kodu` (przed zwolnieniem ramek prywatnych) | strefa kodu (odwołanie zdjęte) | strefa kodu (odwołanie zdjęte; liść usunięty) |
| Stos Ring 0 | `g_metryki[pid]` + mapowania jądra | `stos_jadra_zwolnij_sprawdzone` (przez `void`) | PMM | niezależny od wyniku przestrzeni: przy odmowie PMM rekord terminalny `g_stosy_zatrzymane[pid]` |
| Slot procesu (PID) | loader (`PROCES_ZABLOKOWANY`) | `zwolnij_rezerwacje_procesu` | pula (`PROCES_PUSTY`) | **pula (`PROCES_PUSTY`)** — rekord „pid → przestrzeń” wymazany |
| Generacja | `g_generacja_procesu[pid]` | brak | przy ponownym użyciu slotu nowa, monotoniczna | jak obok |

## 5. Analiza `posprzataj_przestrzen_po_bledzie()`

```cpp
static void posprzataj_przestrzen_po_bledzie(void* pml4_procesu) {
    if (!pml4_procesu) return;
    if (ZniszczPrzestrzenAdresowaProcesu) { ZniszczPrzestrzenAdresowaProcesu(pml4_procesu); }
}
// vmm.cpp:2995
extern "C" void ZniszczPrzestrzenAdresowaProcesu(void* pml4) { (void)VmmZniszczPrzestrzenProcesuSprawdzona(pml4); }
```

**Wynik zniszczenia jest ignorowany [K].**
- Nie jest propagowany ani obsługiwany inaczej.
- Wrapper ma typ `void` i odrzuca wynik jawnym `(void)`.
- Loader nie loguje wyniku i nie zmienia na jego podstawie ani stanu slotu, ani kolejności dalszych kroków.
- Jedyny ślad niepowodzenia to log VMM „przestrzen procesu ZATRZYMANA” oraz licznik `g_przestrzenie_zatrzymane`.

Osiągalność wyników z loadera [K, częściowo H]:

| Wynik | Znaczenie | Osiągalny z loadera? |
|---|---|---|
| 0 | zniszczona | tak — ścieżka typowa |
| 1 | aktywna w CR3 | [H] praktycznie nie. Loader przełącza CR3 na przestrzeń procesu tylko w krótkiej sekcji SSP (:1525-1537, IF=0) i przywraca je przed jakimkolwiek wywołaniem sprzątania. |
| 2 | niepoprawna (baza, niezarejestrowana, korzeń poza Direct-Map) | nie — przestrzeń utworzył i zarejestrował `UtworzPrzestrzenAdresowaProcesu` w tym samym wywołaniu |
| 3 | VMM niegotowy | nie — loader działa po inicjalizacji VMM |
| 4 | ZATRZYMANA (PMM nie przyjął ramki prywatnej albo tablicy) | tak, warunkowo — patrz niżej |

Kiedy wynik 4 jest możliwy [K, osiągalność praktyczna H]? Gdy `PmmZwolnijRamke` dla ramki prywatnej albo tablicy zwróci jedną z odmów:
- **`ZATRZYMANA_BEZ_SANITYZACJI`**: decyzja sanityzacji HHDM ≠ ZWOLNIJ. To domena F-RB1 — w produkcji nieosiągalne bez błędu kolejności inicjalizacji.
- **`ODMOWA_STRAZNIKA`**: ramka w stanie strefy kodu ≠ ZWYKŁA, a nie została rozpoznana jako ramka kodu. Wymaga niespójności metadanych.
- **`PMM_NIEGOTOWY`**: niemożliwe po rozruchu.

Wniosek: wynik 4 w loaderze wymaga równoczesnego, niezależnego defektu. Kod go jednak nie wyklucza.

Skutek wyniku 4 w loaderze [K]:
1. Hierarchia zostaje zachowana i ponownie zarejestrowana w `g_rejestr_przestrzeni`. Ramki nieprzyjęte mają tożsamość PA we wpisach tablic stron, a licznik `g_przestrzenie_zatrzymane` rośnie.
   - **Własność ramek jest zachowana.** Nie dochodzi do przedwczesnego zwrotu ramek do PMM, aliasu ani użycia po zwolnieniu.
2. Loader porzuca `pml4_procesu` (zmienna lokalna) i wywołuje:
   - `stos_jadra_zwolnij(pid)` — stos jest osobnym zasobem z własnym rekordem terminalnym, więc to jest poprawne;
   - `zwolnij_rezerwacje_procesu(pid)` — slot staje się `PROCES_PUSTY`, a pola `przestrzen_adresowa` i `cr3` są wyzerowane.
3. **Rekord własności na poziomie procesu (pid/generacja → przestrzeń) zostaje wymazany.** Przestrzeń pozostaje w rejestrze VMM, ale:
   - bez przypisanego właściciela-procesu;
   - bez rekordu terminalnego slotu;
   - bez ścieżki ponowienia albo odzyskania.

   To **anonimowe, zachowawcze zatrzymanie** do restartu: bezpieczne i fail-closed, ale bez atrybucji.
4. Ścieżka schedulera zachowuje się inaczej: wynik 4 → `BladTerminalny`, slot zostaje `KONCZACY` na zawsze, wskaźnik przestrzeni pozostaje w `zasoby_do_zwolnienia[pid]`.

**Retencja zachowawcza czy nieśledzony wyciek?**
- Na poziomie **ramek** to retencja zachowawcza. Tożsamość każdej nieprzyjętej ramki jest we wpisie tablicy przestrzeni, która nadal jest w rejestrze VMM, więc nie jest to wyciek nieśledzony.
- Na poziomie **przestrzeni adresowej jako zasobu procesu** to wyciek bez właściciela. Żaden rekord procesu ani rekord terminalny loadera nie wskazuje tej przestrzeni. Jedyne odniesienia to wpis rejestru VMM (anonimowy) i licznik.

## 6. Ścieżki błędów (tylko przypadki występujące w kodzie)

Legenda kolumn:
- **Wł.** — właściciel w chwili błędu;
- **Stan końcowy** — stan własności i procesu po sprzątaniu;
- **Reuse?** — czy zasób może zostać ponownie użyty;
- **Dowód** — czy istniejące dowody wystarczają.

| # | Przypadek | Punkt błędu | Wł. | Sprzątanie i jego wynik | Stan końcowy | Reuse? | Dowód |
|---|---|---|---|---|---|---|---|
| 1 | Brak slotu / już uruchomiony | `zarezerwuj_slot_procesu` → -1 / -2 | — | brak (nic nie zarezerwowano) | brak zasobów, brak procesu | — | [T] testy runtime loadera (scenariusze negatywne) |
| 2 | Błędy weryfikacji obrazu, podpisu, ASLR, relokacji (przed alokacjami) | ok. :1200-1420 | loader (slot) | `zwolnij_rezerwacje_procesu` (`void`, bez porażki) | slot PUSTY | PID: tak, z nową generacją | [T] 17 scenariuszy negatywnych + 1197 etapów wycofania v2 |
| 3 | Kernel stack | `stos_jadra_przydziel` = false | loader (slot); ramki stosu lokalnie w `stos_jadra_przydziel` | wewnątrz: `ZwolnijRamke` / `VmmOdmapujStroneJadra` (`void`); potem `zwolnij_rezerwacje_procesu` | slot PUSTY, stos nieprzydzielony | tak | [T] runtime loadera (`frame_budget`); patrz uwaga W-2 |
| 4 | Address-space allocation | `UtworzPrzestrzenAdresowaProcesu` = nullptr (brak ramki, brak klona albo pełny rejestr 256) | loader + stos Ring 0 | `stos_jadra_zwolnij` (`void`, rekord terminalny przy odmowie PMM); `zwolnij_rezerwacje_procesu` | slot PUSTY; stos zwolniony albo terminalny (wtedy slot pomijany przy wyborze) | PID: tak, jeśli stos nieterminalny | [T] `fail_allocation`, [T] VIRTIO-R 24 asercji (pominięcie slotu terminalnego) |
| 5 | Page-table allocation | `VmmMapujNowaStroneWPrzestrzeniProcesu` → false w trakcie mapowania | przestrzeń (rejestr VMM) + stos Ring 0 + slot | ramka nienależąca jeszcze do przestrzeni: `ZwolnijRamke` / `VmmZwolnijRamkeKodu`; następnie `posprzataj_przestrzen_po_bledzie` (**wynik ignorowany**), `stos_jadra_zwolnij`, `zwolnij_rezerwacje_procesu` | wynik 0: wszystko zwolnione, slot PUSTY. Wynik 4: przestrzeń zatrzymana anonimowo, slot PUSTY | ramki: nie; PID: tak | [T] tylko dla wyniku 0 (`map_budget` 0/2/text/image); **brak testu wyniku 4** |
| 6 | Private user memory (dane, BSS, stos Ring 3) | `mapuj_segment_*` / `mapuj_stos_uzytkownika` | jak 5 | jak 5 | jak 5 | jak 5 | jak 5 |
| 7 | Image mapping (kod, v1/v2) | `mapuj_segment_z_pliku` / `mapuj_segment_v2` | jak 5; ramki kodu w strefie kodu | ramka kodu niezmapowana: `VmmZwolnijRamkeKodu`; zmapowana: odwołanie zdejmowane w `zniszcz_hierarchie` | wynik 0: strefa kodu rozlicza (kwarantanna) | jak 5 | [T] runtime (straż PMM: ramka kodu nigdy nie trafia do `ZwolnijRamke`) |
| 8 | Translacja CR3 | `WirtualnyDoFizycznego` = false | jak 5 | jak 5 | jak 5 | jak 5 | [K]; brak dedykowanego scenariusza |
| 9 | Argument startowy | `kopiuj_argument_startowy` = false (po wypełnieniu pól procesu) | jak 5 + pola `proces` | jak 5; `wyzeruj_znane_pola_procesu` zeruje `przestrzen_adresowa` / `cr3` | jak 5 | jak 5 | [K]; brak dedykowanego scenariusza |
| 10 | PID / scheduler registration | `scheduler_nowy_proces_w_slocie` | — | funkcja `void`, bez porażki (pid ∈ (0, MAKS)) | — | — | nie występuje jako przypadek błędu |
| 11 | Częściowe sprzątanie / odmowa VMM | wynik 4 z `VmmZniszczPrzestrzenProcesuSprawdzona` w przypadkach 5–9 | rejestr VMM | **odrzucony** przez wrapper `void` | przestrzeń zatrzymana (rejestr + licznik), slot PUSTY, rekord procesu wymazany | ramki: nie (bezpieczne); przestrzeń: nigdy (anonimowa); PID: tak | **brak testu loadera**; [T] logika VMM/hierarchii i schedulera przy wyniku 4 |
| 12 | Terminal retention | wynik 4 albo odmowa stosu | — | stos: rekord terminalny + pominięcie slotu [T]; przestrzeń z loadera: brak rekordu terminalnego | patrz 11 | — | stos: [T]; przestrzeń z loadera: [K] tylko |

Wyniki 1, 2 i 3 nie są osiągalne z loadera (§5), więc nie tworzą osobnych przypadków.

## 7. Ocena niezmienników A–J

| Nr | Niezmiennik | Ocena | Klasa | Uzasadnienie |
|---|---|---|---|---|
| A | brak uruchamialnego procesu częściowego | **SPEŁNIONY** | [K] | Publikacja `PROCES_GOTOWY` (atomic RELEASE) dopiero po wszystkich krokach; slot w budowie ma stan `ZABLOKOWANY`; każda ścieżka błędu kończy się stanem PUSTY |
| B | zatrzymana przestrzeń ma właściciela albo rekord terminalny | **CZĘŚCIOWO** | [K] | Ramki: tak (wpisy tablic w przestrzeni zarejestrowanej w VMM). Przestrzeń: tylko anonimowy wpis rejestru VMM i licznik; brak właściciela-procesu i brak rekordu terminalnego loadera |
| C | brak przedwczesnego zwrotu do PMM | **SPEŁNIONY** | [K] + [T] | `zniszcz_hierarchie` zwalnia tablicę tylko wtedy, gdy nic pod nią nie zatrzymano; ramka nieprzyjęta wraca jako liść. Testy BOOT-SAFE-R 171, R2 1181, 6S4 2019 asercji |
| D | nieudane zniszczenie nie wymazuje jedynego rekordu własności | **CZĘŚCIOWO** | [K] | Rekord ramek przetrwa (rejestr VMM), ale **rekord procesu jest wymazany** (`zwolnij_rezerwacje_procesu` po wyniku 4). Rekord VMM nie jest „jedynym”, więc ramki nie są osierocone; atrybucja jest utracona |
| E | jednoznaczność ponownego użycia PID/generacji | **SPEŁNIONY** | [K] | `g_generacja_procesu[pid] = g_nastepna_generacja++` przy każdej rezerwacji; zatrzymana przestrzeń nie jest skojarzona z PID, więc nowy proces w tym slocie nie dziedziczy przestrzeni |
| F | terminalne stosy jądra nie są niebezpiecznie ponownie używane | **SPEŁNIONY** | [K] + [T] | `stos_jadra_przydziel` odmawia slotu terminalnego; `WyborSlotuProcesu` go pomija (VIRTIO-R 24 asercji, R2 scenariusze `stos-odmowa-*`) |
| G | powtarzane błędy nie nadpisują rekordów | **SPEŁNIONY** | [K] | Każda zatrzymana przestrzeń zajmuje osobny wpis rejestru; rekord terminalny stosu nie jest kasowany (`if (r.terminalny) return false`) |
| H | wyczerpanie pojemności retencji kończy się fail-closed | **SPEŁNIONY** (z kosztem) | [K] | Zatrzymane przestrzenie zajmują wpisy rejestru (256). Pełny rejestr → `UtworzPrzestrzenAdresowaProcesu` = nullptr → przypadek 4 (bez publikacji). Koszt: trwała utrata pojemności do restartu |
| I | błąd sprzątania odróżnialny od sukcesu | **NIESPEŁNIONY na poziomie loadera** | [K] | `void` + `(void)`; loader wykonuje identyczne kroki po 0 i po 4. Odróżnialność istnieje tylko globalnie (log VMM, `g_przestrzenie_zatrzymane`, `VmmDiagLiczbaPrzestrzeni`) |
| J | brak zwalniania z powodu wyzerowania niezwiązanego licznika | **SPEŁNIONY** | [K] | Zwolnienie przestrzeni zależy wyłącznie od wyniku PMM dla każdej ramki; ramki kodu — od własnej liczby odwołań w strefie kodu; brak decyzji na podstawie licznika procesu |

Własność przestrzeni adresowej ≠ własność ramek:
- ramki są chronione (C, J spełnione);
- przestrzeń jako zasób procesu traci atrybucję (B i D częściowo, I niespełniony).

## 8. Pokrycie testami i wyniki focused

Przebieg `loader-own-regresja-1` — uruchamiacz `narzedzia/brb/uruchom_obciazenie.py` z limitami MemoryHigh 768M, MemoryMax 1G, MemorySwapMax 0.

**Zasoby przebiegu:**
- sekwencyjnie, bez QEMU;
- wynik uruchamiacza OK, kod 0;
- czas 87,1 s;
- szczyt pamięci obciążenia 647 MiB, swap 0;
- min. MemAvailable 4058 MiB;
- 0 alarmów, 0 zdarzeń `oom`/`oom_kill`.

| Krok | Plik testu | Pokrywa | Wynik [T] |
|---|---|---|---|
| test-6s4-cykl-shm-host | `testy/test_6s4_cykl_shm_host.cpp` | F-RA1 dla **schedulera**: wynik 4 → BladTerminalny, ponowna rejestracja, ponowienia bez podwójnego liczenia | PASS, ok=2019 fail=0, naruszenia_zwolnien=0 |
| test-6s5a-boot-safe-r-host | `testy/test_6s5a_boot_safe_r_host.cpp` | `zniszcz_hierarchie`: pełne, liść zatrzymany, tablica zatrzymana, korzeń zatrzymany, anomalie | PASS, ok=171 fail=0 |
| test-6s5a-boot-safe-r2-host | `testy/test_6s5a_boot_safe_r2_host.cpp` | odmowy PMM (stos jądra, strony, grafika, DMA, kod, hierarchia NIEROZSTRZYGNIĘTA), scheduler-stos | PASS, ok=1181 fail=0 |
| test-6s5a-virtio-r-host | `testy/test_6s5a_virtio_r_host.cpp` | W11 / VIRTIO-R: wybór slotu z pominięciem terminalnego stosu (produkcyjne `wybor_slotu_procesu.h` + `stos_jadra.cpp`) | PASS, ok=24 fail=0 |
| test-r1a-pamiec-host | `testy/test_r1a_pamiec_host.cpp` + produkcyjny `pmm.cpp` | PMM refusal, sanityzacja HHDM (F-RB1 / R-B1) | PASS=755 FAIL=0 |
| test-6s5a-boot-safe-r-struktura | `.py` | struktura R-A1 | PASS=36 FAIL=0 |
| test-6s5a-boot-safe-r2-struktura | `.py` | struktura R2 | PASS=24 FAIL=0 |
| test-6s5a-virtio-r-struktura | `.py` | struktura VIRTIO-R | 25/25 PASS |
| ekstrakcja-zgodna | świeża ekstrakcja `vmm_actual.inc`, `package_actual.inc`, `filesystem_actual.inc` do `.brb-build/…/wyciag`, porównanie bajtowe z `.hda-test/repair` | aktualność wyciągów używanych przez test loadera | PASS, różnice: [] |
| test-loader-runtime-0 / -1 | `jadro/fs/loader.cpp` (produkcyjny) + `testy/test_dzwieku_loader.cpp`, ASan+UBSan | ścieżki błędów loadera z **udanym** zniszczeniem: alokacja, ramki, tablice stron, kod / dane / stos Ring 3, 17 negatywnych, 1197 etapów wycofania v2, bilans `kmalloc` / ramek / przestrzeni / stosów, sloty PUSTE | PASS: 35 scenariuszy, 13632091 / 13632096 sprawdzeń |

Uwagi do wyników:
- Liczby asercji różnią się od historycznych zapisów (1971 / 773 / 37), bo testy rozwijano w kolejnych podfazach. Przytoczone wartości to wynik bieżącego HEAD.
- Test runtime loadera użył istniejącego `test_dzwieku.bin` (`ea0fbb2074dabbcf`, BUR v2) bez przebudowy artefaktu.

**Luka pokrycia [K]:**
- Atrapa `ZniszczPrzestrzenAdresowaProcesu` w `testy/test_dzwieku_loader.cpp:188` jest `void` i zawsze kończy się sukcesem.
- **Żaden istniejący test nie wymusza wyniku 4 na ścieżce błędu loadera** ani nie sprawdza stanu slotu, rekordu przestrzeni i stosu po takim wyniku.
- Testy schedulera i VMM pokrywają ten sam wynik w innym właścicielu.
- `testy/test_slabe_hooki_jadra.py` sprawdza tylko obecność słabego symbolu.

## 9. Defekty

### D-1 (potwierdzony w kodzie, niska waga): utrata atrybucji przestrzeni po odmowie zniszczenia na ścieżce błędu loadera

- **Lokalizacja**:
  - `jadro/fs/loader.cpp:1081-1095` (`posprzataj_przestrzen_po_bledzie`);
  - wywołania :1571, :1614, :1658, każde z następującymi bezwarunkowo `stos_jadra_zwolnij(pid)` i `zwolnij_rezerwacje_procesu(pid)`;
  - `jadro/mm/vmm.cpp:2995` (wrapper `void` z `(void)`).
- **Mechanizm**:
  - wynik `VmmZniszczPrzestrzenProcesuSprawdzona` (w szczególności 4 = ZATRZYMANA) jest odrzucany;
  - loader traktuje odmowę jak sukces: zeruje pola procesu i oddaje slot do puli;
  - przestrzeń pozostaje zarejestrowana w VMM bez rekordu procesu i bez rekordu terminalnego.
- **Skutek**:
  - brak uszkodzenia pamięci, brak aliasu, brak przedwczesnego zwrotu ramek (C, J spełnione);
  - naruszenie I oraz częściowe naruszenie B/D na poziomie procesu;
  - trwałe zajęcie wpisu rejestru VMM (z 256) i ramek do restartu;
  - brak powiązania przestrzeni z PID/generacją w diagnostyce.
- **Osiągalność** [H]: wymaga równoczesnego, niezależnego defektu powodującego odmowę PMM dla ramki prywatnej albo tablicy (§5).
- **Status historyczny**: zgodny z otwartą pozycją BOOT-SAFE-R §11 ograniczenie 3, `faza-6-s-5a-fail-prep.md:354` („nierozstrzygnięte”) i 6-S.4 §302. Ten przegląd **potwierdza** ją w bieżącym HEAD; nie jest to nowy defekt.

### W-2 (obserwacja, poza ścisłym zakresem, niska waga): zwolnienia przez `void ZwolnijRamke` dla ramek jeszcze niezmapowanych

Dotyczy miejsc:
- `loader.cpp:953, :1042, :1058, :1130`;
- `stos_jadra.cpp` w `stos_jadra_przydziel` przy wycofaniu.

Mechanizm [K]:
- ramka nieprzyjęta przez PMM zostaje zajęta;
- jej jedynym śladem są liczniki `PmmStatystykiZwalniania` — „LICZNIKI NIE SĄ METADANYMI WŁASNOŚCI”.

Osiągalność ta sama co D-1. Odnotowane dla kompletności; nie jest elementem decyzji F-RA1.

## 10. Luki dowodowe

1. Brak testu hosta: ścieżka błędu loadera z wymuszonym wynikiem 4 (D-1). Dotyczy stanu slotu, wpisu rejestru, rekordu stosu i braku ponownego użycia ramek.
2. Brak dedykowanych scenariuszy dla przypadków 8 (CR3) i 9 (argument startowy). Ich sprzątanie jest identyczne z 5–7 [K].
3. Brak dowodu natywnego dla jakiejkolwiek odmowy PMM na ścieżce loadera. Zgodnie z §5 jest to nieosiągalne bez wstrzyknięcia błędu.
4. W11: przyczyna niedopasowanych ramek nie została wykonana natywnie; bilans ramek prywatnych i `kmalloc` nie jest zmierzony natywnie (§14.4 dokumentu akceptacji KVM3-V6-R). Ten etap tego nie zmienia.

## 11. Decyzje

### F-RA1 — rekomendacja: **Production defect confirmed** (D-1, niska waga, bez zagrożenia własności ramek)

- Uzasadnienie: kod jednoznacznie odrzuca wynik zniszczenia i wymazuje rekord procesu po wyniku 4 [K]. Istniejące testy pokrywają ten wynik tylko w schedulerze i VMM [T].
- Dodatkowa weryfikacja hosta sama nie zmieni wniosku. Może jedynie udokumentować obecne zachowanie albo zweryfikować poprawkę.
- **Osobna walidacja natywna nie jest uzasadniona**: wynik 4 w loaderze wymaga wstrzyknięcia odmowy PMM.

Propozycja minimalnej korekty — **NIEWDROŻONA, wymaga osobnej zgody właściciela**:

1. `posprzataj_przestrzen_po_bledzie` zwraca `int` / `bool` i woła `VmmZniszczPrzestrzenProcesuSprawdzona` bezpośrednio (słaba deklaracja jak w schedulerze), zamiast wrappera `void`. ABI VMM bez zmian; wrapper `void` pozostaje dla innych użytkowników.
2. Na trzech ścieżkach :1571 / :1614 / :1658, przy wyniku ≠ 0:
   - zwolnić stos Ring 0 jak dotąd — osobny zasób z własnym rekordem terminalnym;
   - **nie** wywoływać `zwolnij_rezerwacje_procesu`;
   - pozostawić slot jako trwale wycofany (niepublikowany, nigdy PUSTY) z zachowanym `proces.przestrzen_adresowa`;
   - zapisać jeden log z pid, generacją, wynikiem i adresem przestrzeni.
3. Rozszerzyć istniejący `testy/test_dzwieku_loader.cpp`: atrapa zniszczenia z wymuszanym wynikiem 4 oraz asercje — slot ≠ PUSTY, przestrzeń zachowana, brak zwolnień ramek, kolejne uruchomienie wybiera inny slot.

Kwestie do rozstrzygnięcia przed wdrożeniem [H]:
- Czy slot w stanie `PROCES_ZABLOKOWANY` jest wykluczony ze wszystkich ścieżek planowania i resetu? `zazadaj_zakonczenia_impl` traktuje rezerwację loadera jako „0 — brak procesu”, więc reaper go nie przejmie.
- Czy potrzebny jest odrębny stan albo flaga terminalna widoczna dla `WyborSlotuProcesu`?

To zmiana zachowania loadera i nie mieści się w zakresie tego etapu.

Alternatywa: **akceptacja ryzyka przez właściciela** (przewidziana w `fail-prep.md` §11). Uzasadnienie: własność ramek jest zachowana, a osiągalność wymaga drugiego defektu.

### F-RB1 — **bez zmian: opcjonalny, istniejące dowody hosta wystarczające**

- R-B1 / R1A: 755 PASS na produkcyjnym `pmm.cpp` [T].
- HHDM niedostępny przed publikacją jest w produkcji nieosiągalny bez błędu kolejności inicjalizacji [K].
- Ten przegląd ustalił, że F-RB1 jest jedynym realnym źródłem `ZATRZYMANA_BEZ_SANITYZACJI`, więc warunkuje osiągalność D-1. Nie wymaga to osobnej pracy.

### W11 — **pozostaje PARTIAL**

- Pokryte [T]: pominięcie slotu terminalnego (VIRTIO-R 24 + 25 struktura) i rekordy terminalne stosu (R2).
- Niezamknięte luki: przyczyna niedopasowanych ramek nie wykonana natywnie; bilans ramek prywatnych i `kmalloc` nie zmierzony natywnie.
- Wynik hosta „bilans `kmalloc` i ramek zero po każdej ścieżce błędu” (test runtime loadera) dotyczy wyłącznie hosta.

## 12. Minimalna praca pozostała przed zamknięciem 6-S.5a

1. Decyzja właściciela w sprawie D-1 / F-RA1:
   - **(a)** zatwierdzić korektę minimalną z §11 jako osobny etap (zmiana loadera + rozszerzenie istniejącego testu hosta, bez sesji natywnej); albo
   - **(b)** formalnie zaakceptować ryzyko z odnotowaniem w dokumentacji fazy.
2. Decyzja właściciela w sprawie W11: zaakceptować PARTIAL z udokumentowanymi lukami albo zlecić osobny, ograniczony pomiar.
3. Formalne zamknięcie 6-S.5a i ZT-12 — wyłącznie decyzją właściciela, po punktach 1–2.

## 13. Inwentarz zmienionych plików

| Plik | Status |
|---|---|
| `docs/brb/faza-6-s-5a-loader-own-r.md` | nowy (ten raport); jedyny plik śledzony przez git |
| `.brb-build/6s5a-loader-own-r/regresja/regresja.sh` | nowy, ignorowany |
| `.brb-build/6s5a-loader-own-r/regresja/loader-own-regresja-1.*` (autoryzacja, gotowość, potwierdzenie, uruchomienie, wewnątrz, obciążenie.log, strażnik.log, podsumowanie, koniec-uruchamiacza) | nowe, ignorowane |
| `.brb-build/6s5a-loader-own-r/regresja/regresja-1.wyjscie.txt` | nowy, ignorowany |
| `.brb-build/6s5a-loader-own-r/regresja/{test-shm,test-bsr,test-bsr2,test-virtio-r,test-r1a,loader-0,loader-1}` | binaria testów, ignorowane |
| `.brb-build/6s5a-loader-own-r/regresja/wyciag/*` | świeże wyciągi do porównania, ignorowane |
| `.brb-build/6s5a-loader-own-r/tozsamosci-loader-own-r.sha256` | inwentarz SHA-256 dowodów tego etapu (`13512e0cc98604bc`, 22 wpisy), ignorowany |

Wcześniejszy krok weryfikacji inwentarza natywnego (`loader-own-dowody`) również zapisał swoje pliki uruchamiacza pod `.brb-build/6s5a-loader-own-r/`.

Skróty kluczowych dowodów (pierwsze 16 znaków):

| Plik | SHA-256 |
|---|---|
| `regresja.sh` | `fbe0265e347726fa` |
| `loader-own-regresja-1.obciazenie.log` | `418ec9c48ab7ede9` |
| `loader-own-regresja-1.podsumowanie.json` | `82f85515b42cbc20` |

Nie zmieniono:
- źródeł produkcyjnych, testów, `Makefile`;
- `.hda-test/repair/*` (tylko odczyt i porównanie);
- `test_dzwieku.bin`;
- pliku `ZUZYTA` ani pliku autoryzacji właściciela.

## 14. Zasoby

- Wszystkie kroki pracy wykonano sekwencyjnie przez uruchamiacz z limitami 768M / 1G / swap 0.
- Nie wyłączano `systemd-oomd`, nie czyszczono page cache, nie zmieniano konfiguracji swap, nie kończono obcych procesów.
- Nie uruchomiono QEMU, KVM ani TCG.
- Strażnik i mechanizm wyłączności uruchamiacza pozostały aktywne.

## 15. Ograniczenia

- Przegląd jest ograniczony do ścieżek bezpośrednio związanych z loaderem: tworzenie przestrzeni, inicjalizacja procesu, sprzątanie, zniszczenie VMM i własność w schedulerze. Nie przeglądano BWS, SHM poza schedulerem, sterowników ani rozruchu.
- Osiągalność wyników 1 i 4 z loadera jest hipotezą [H]. Nie ma testu wstrzykującego odmowę PMM w loaderze.
- Testy hosta zastępują PMM, VMM i operacje uprzywilejowane atrapami albo wyciągami. HOST PASS NIE JEST NATYWNYM PASS.
- Propozycja korekty nie została skompilowana ani przetestowana. Kwestie otwarte wymieniono w §11.

NIEUDANE SPRZĄTANIE NIE MOŻE WYMAZAĆ WŁASNOŚCI ZASOBU. RETENCJA TERMINALNA JEST BEZPIECZNIEJSZA NIŻ PRZEDWCZESNE PONOWNE UŻYCIE. ZATRZYMANY ZASÓB MUSI MIEĆ IDENTYFIKOWALNEGO WŁAŚCICIELA.
