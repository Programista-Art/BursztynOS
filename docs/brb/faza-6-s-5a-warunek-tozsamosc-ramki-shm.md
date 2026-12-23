# Faza 6-S.5a — warunek wstępny: tożsamość ramki fizycznej przy usuwaniu mapowania SHM

Data: 2026-12-04. Gałąź `feature/bootloader`, baza HEAD `b26a61f0c8ad8d5692d349fcd2cb9fbea3708fcc` (drzewo czyste,
zsynchronizowane z `origin`). Dokument zamyka warunek wstępny **przed** linią bazową 6-S.5a
(`faza-6-s-5a-audyt-ramek-i-linia-bazowa.md`). Zmiany niezatwierdzone.

## 1. Problem (6-S.4-R)

`VmmOdmapowanieShm::odmapuj` sprawdzał VA i bity `U|SHARED`, ale nie porównywał adresu fizycznego liścia z ramką
obiektu SHM. Celowo niespójna fikstura T3b wykazała przedwczesne zwolnienie ramki (1 naruszenie). Nie ustalono
osiągalnej ścieżki produkcyjnej; **nieosiągalność nie została formalnie udowodniona**.

## 2. Poprawka (minimalna, bez nowego podsystemu własności)

| Plik | Zmiana |
|---|---|
| `jadro/mm/vmm_odmapowanie_shm.h` | `odmapuj(o, pml4, va, oczekiwana_ramka, aktywna)`: odrzuca niewyrównaną / zerową ramkę oczekiwaną (Blad przed dotknięciem tablic); obecny liść `U|SHARED` z `(liść & 0x000FFFFFFFFFF000) != oczekiwana_ramka` → **Blad** (liść nietknięty, bez invlpg) |
| `jadro/mm/vmm.cpp` | `VmmOdmapujStroneWspoldzielona(va, oczekiwana_ramka)` i `VmmOdmapujStroneWspoldzielonaWPrzestrzeni(pml4, va, oczekiwana_ramka)` używają jednego prymitywu; usunięty zdublowany `odmapuj_wspoldzielona_wewnetrznie` (W6) bez weryfikacji ramki; `static_assert` maski adresu |
| `jadro/mm/pamiec.h` | sygnatury i opis kontraktu |
| `jadro/bws/shm_obiekty.inc` | trzy wywołania przekazują `o->fizyczne[p]` (ramki zapisane w obiekcie; brak nowych metadanych) |
| `jadro/bws/sprzatanie_procesu.h` | poprawiony komentarz `MAKS_PROB` (patrz §5) — bez zmiany kodu |
| `jadro/rdzen/kernel.cpp` | tylko blok diagnostyczny `BURSZTYN_DIAG_SHM_6S4` (nowa sygnatura) |

Pokryte ścieżki (wszystkie używają tego samego prymitywu):

| Ścieżka | Wywołanie | Zachowanie przy niezgodnej ramce |
|---|---|---|
| zwykłe zakończenie / zakończenie po wyjątku (aktywne CR3) | `shm_posprzataj_przy_zakonczeniu` → `shm_odmapuj_procesu(pid, nullptr)` | −1: rekord i licznik zachowane, rekordy pozostają dla etapu Shm schedulera |
| wymuszone (BWS 97) / odroczone (scheduler, nieaktywna przestrzeń) | `shm_krok_sprzatania_odroczonego` → `shm_odmapuj_procesu(pid, przestrzeń)` | −1: ograniczone ponowienia (`MAKS_PROB`), potem błąd terminalny; slot nie wraca do puli |
| jawne `shm_unmap` | `VmmOdmapujStroneWspoldzielona` | `false` → `shm_unmap` zwraca 0, rekord/licznik bez zmian |
| wycofanie `shm_map` przy częściowej porażce | `VmmOdmapujStroneWspoldzielona` (wynik ignorowany jak dotąd) | usuwane są wyłącznie liście z ramką tego obiektu |

Zachowane: rozróżnienie `Brak` (brak liścia po prawowitym częściowym sprzątaniu → idempotencja) od `Blad`
(obecny niespójny liść); niezarejestrowany cel nigdy nie jest przekierowywany na bieżące CR3 (nullptr tylko w
ścieżce samozakończenia); semantyka IPC/SHM/generacji bez zmian. Przegląd wywołujących: jedyni wywołujący to
`shm_obiekty.inc` (3 miejsca) i blok diagnostyczny `kernel.cpp` (grep po całym `jadro/`, `sterowniki/`, `programy/`,
`testy/`); brak przekierowań przez wskaźniki funkcji.

## 3. Testy hosta (`testy/test_6s4_cykl_shm_host.cpp`, g++-13, ASan/UBSan)

Wynik: **`[6S4] asercje ok=1134 fail=0 naruszenia_zwolnien=0`** (6-S.4-R: 1102).

| Fikstura | Oczekiwanie po poprawce | Wynik |
|---|---|---|
| T1 poprawny liść | usunięty, ramka zwolniona po usunięciu | PASS |
| T2 prywatny liść pod VA rekordu | Blad → terminalny; obcy liść, rekord, ramka zachowane | PASS |
| T3 liść U\|SHARED z ramką obiektu Y | **odrzucony**: liść, rekord X, licznik X, ramka X zachowane; Y nietknięty; proces terminalny | PASS |
| T3b podwójna niespójność | **0 przedwczesnych zwolnień** (wyrocznia w trybie zliczania); przed poprawką: 1 | PASS |
| T4 brak liścia po częściowym sprzątaniu | `Brak` → sprzątanie dokończone | PASS |
| T5 niezarejestrowany cel | brak zwolnienia | PASS |
| T6 nullptr w ścieżce nieaktywnej | VMM niewołany; z bazą CR3 → −1 | PASS |
| T7 `shm_unmap` z liściem innej ramki | 0; liść, rekord, licznik, ramki zachowane; po przywróceniu sprzątanie kończy się | PASS |
| T8 wycofanie `shm_map` | usuwa tylko własne liście (2 wywołania), obcy liść zostaje, brak rekordu | PASS |
| wyniki prymitywu | bity W/NX/A/D poza porównaniem; ramka 0, niewyrównana, z bitami spoza 51:12 → Blad; liść PA 0; liść > 4 GiB zgodny tylko w niższych bitach → Blad; brak liścia przy złej ramce → Brak | PASS |

## 4. Mutacje (`narzedzia/brb/mutanty_6s4.py`)

21 mutantów: 15 historycznych + 6 nowych. **21/21 wykrytych asercjami, 0 przeżyłych, 0 niepoliczonych**, drzewo
niezmienione, 52,8 s, g++-13 13.4.0. Wzorzec M2 dostosowany do nowej sygnatury (ta sama semantyka: `< 0` → `< -1`);
pierwsze uruchomienie dało dla M2 `INFRASTRUKTURA` — poprawnie **niepoliczone**. H0 przekazuje ramkę oczekiwaną
(wymóg sygnatury), co nie usuwa błędu H0 (82 asercje FAIL).

| Mutant | Opis | Wykrycie |
|---|---|---|
| M14 | usunięte porównanie ramki | 20 FAIL, m.in. **T3b `g_wykryte_naruszenia == 0`**, T3, T7 |
| M15 | `shm_unmap` z ramką strony 0 dla wszystkich stron | 1 FAIL |
| M16 | wycofanie z ramką strony 0 | T8 |
| M17 | sprzątanie z ramką strony 0 | 312 FAIL |
| M18 | brak walidacji ramki oczekiwanej | 1 FAIL (liść PA 0) |
| M19 | maska 32-bitowa | 2 FAIL (liść > 4 GiB) |

## 5. Komentarz limitu ponowień

`MAKS_PROB = 64` opisany jako limit **liczby prób**, nie gwarantowany termin: reaper wykonuje jedną próbę przy każdym
wejściu schedulera (tyk 250 Hz albo dobrowolne oddanie CPU); gdy każde wejście jest tykiem — co najwyżej ok. 256 ms.

## 6. Regresje (g++-13, receptury Makefile)

| Test | Wynik |
|---|---|
| `test_4cs2_ramki_kodu_host` (K15/4C-S2, historyczny) | **689 PASS / 0 FAIL** |
| `test_audyt_tablic_4cs2.py` (atrapa audytora, osobny krok tej samej receptury) | 12 PASS / 0 FAIL |
| test-4cs-wx | 124 / 0 |
| test-zakonczenie-procesu | 4063 / 0 |
| test-vmm-synchronizacja | 10752 / 0 |
| test-vmm-zakres | 113 / 0 |
| test-punkt-zwrotu-syscalla | 34 / 0 |
| test-r1a-pamiec / r1b-wejscie | 507 / 0, 195 / 0 |

Niejasność z raportu 6-S.4-R rozstrzygnięta: receptura `test-4cs2-ramki-kodu-host` wykonuje **oba** programy, a
tamten raport przytoczył tylko ostatnią linię (audytor, 12). Test 689 był i jest wykonywany.

## 7. Artefakty

| Artefakt | SHA-256 |
|---|---|
| zaakceptowane jądro prod. stripped (b26a61f, zachowane w `.brb-build/6s5a/zaakceptowane/`) | `275932ed38b846ed6fa490f60360cd1d45ee701cd8b54976760042ca73ffed9a` |
| zaakceptowany ELF prod. | `203e024720dfcbb8444fc4aaf10bddce536b1689e91ab9dba2e8a068f6c4eaa0` |
| **nowe** jądro prod. stripped z poprawką (`.brb-build/6s5a/prod/prod-6s5a.stripped`) | `058cc2b0055cbb2e95c9dd47f11cc6ae1e995cf297181b63541548d2da276e3b` |
| nowy ELF prod. | `87a6b99b360002b7ef2efb9bf026bc6de96006a306b742665db2ab439bb5572b` |
| `jadro/mm/vmm_odmapowanie_shm.h` | `c65b715595c11134c567e58db5f152af171a458874bfc588230cde5c15f63b7b` |
| `jadro/bws/shm_obiekty.inc` | `8444aadead0723f9c7fe5fc60d8a6c3650971cd7cdd2b0e0465974cc01be8be4` |

Łatki: `.brb-build/6s5a/warunek/produkcja.diff`, `testy.diff`; raport mutacji `mutanty-6s5a.json`.

## 8. Werdykt

Warunek wstępny: **PASS na hoście** (testy, mutacje, regresje, budowa GCC 13). Weryfikacja natywna — w sesji KVM
6-S.5a (raport główny). Nieosiągalność stanu niespójnego w produkcji: **nieudowodniona formalnie**; poprawka czyni
go nieszkodliwym dla rozliczenia ramek, a nie niemożliwym.
