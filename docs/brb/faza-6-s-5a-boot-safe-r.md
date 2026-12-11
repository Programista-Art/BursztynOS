# Faza 6-S.5a-BOOT-SAFE-R — rozliczanie zwalniania ramek (R-A1) i kontrakt dostępu HHDM (R-B1)

Etap wyłącznie hostowy. **Nie uruchamiano QEMU, KVM ani TCG.** Nie wykonywano commitów, pushy ani scaleń. Faza 6-S.5a i
ZT-12 pozostają otwarte. Historyczna natywna akceptacja (BOOT-SAFE-NATIVE) dotyczy wyłącznie artefaktu `34a712af…` —
**HISTORICAL NATIVE PASS IS NOT CURRENT PRODUCTION PASS.**

## 1. Punkt wyjścia

| Pozycja | Wartość |
|---|---|
| Gałąź | `feature/bootloader` |
| HEAD (przed zmianami) | `8803a5d` (na `46e8fc8`), drzewo czyste, `rev-list` względem `origin` 0/0 |
| Źródła jądra HEAD vs zaakceptowany commit | `git diff 46e8fc8 8803a5d -- jadro sterowniki Makefile '*.ld'` — **pusty** |
| Zaakceptowany ELF produkcyjny | `34a712afcd679dabc68d6c26438ebf5a25327d3816c4dec10b38bf6441fdae43` (sprawdzony ponownie) |
| Katalog dowodów | `.brb-build/6s5a-boot-safe-r/` (dowody historyczne nietknięte, patrz §13) |

Przeczytane raporty: `faza-6-s-5a-boot-safe.md`, `faza-6-s-5a-boot-safe-native.md`, `faza-6-s-5a-akceptacja-natywna-kvm3-v5.md`.

## 2. Status

| Wymaganie | Status |
|---|---|
| **R-A1** propagacja wyniku zwolnienia | **ZREALIZOWANE** dla wszystkich właścicieli zasobów; 19 z 49 wywołań zmigrowanych, 30 pozostałych sklasyfikowanych i zablokowanych testem inwentarza (§3, §4) |
| **R-B1** kontrakt dostępu HHDM | **ZREALIZOWANE** — API wykonawcze wymaga publikacji; walidacja rozruchowa wydzielona, statyczna i zawężona (§6) |
| Testy hosta + regresje | **PASS** (16/16 kroków, §8) |
| Mutanty skupione | **45/45 wykrytych** (43 asercją, 2 sanityzerem; 1 przeżywający w 1. przebiegu → test wzmocniony, zabity, §9) |
| Build produkcyjny GCC 13 `-j1` | **PASS** — ELF `b79f1642…`, granica +4 KiB (margines 409 600 B), PT 8/8, W^X, R1B, stos SUKCES, brak diag (§10) |
| Wykonanie natywne | **NOT RUN** (brak autoryzacji) |

## 3. Wspólny prymityw: `jadro/mm/wlasnosc_ramek.h` (nowy, czysta logika)

`enum class WynikZwolnieniaRamki` przeniesiono **bez zmian** z `pamiec.h` (który dołącza nowy nagłówek; interfejs PMM i
wartości bez zmian). Nagłówek nie ma alokacji, logów, blokad ani asemblera (sprawdzane, I5).

**Klasyfikacja dla właściciela** (`WlasnoscRamek::skutek`):

| Wynik PMM | Skutek | Obowiązek właściciela |
|---|---|---|
| `ZWOLNIONA` | ZWOLNIONA | usuń metadane, rozlicz zwolnienie |
| `ZATRZYMANA_BEZ_SANITYZACJI`, `ODMOWA_STRAZNIKA`, `PMM_NIEGOTOWY` | **ZACHOWANA** | ramka nadal zajęta i należy do właściciela: **zachowaj metadane** (PA / mapowanie), nie licz zwolnienia, bez automatycznego ponowienia |
| `JUZ_WOLNA`, `NIE_ZARZADZANA`, `ADRES_NIEPOPRAWNY`, wartość nieznana | **ANOMALIA** | metadane właściciela były niespójne; ramka **nie** jest jego własnością: nie zwalniaj ponownie, nie przywracaj mapowania (może należeć do kogoś innego); liczona osobno, nie jako zwolnienie |

Prymitywy:
- `Bilans` (zwolnione / zachowane / anomalie / utracone_mapowania), `calkowite()` = brak zachowanych i anomalii — obiekt
  może być fizycznie zakończony tylko wtedy.
- `zwolnij_wskaznik(void*&)` — pole właściciela (sterowniki): ZACHOWANA zostawia wskaźnik (jedyne metadane), pozostałe
  zerują.
- `zwolnij_strone_zmapowana(Ops, va)` — kolejność odmapuj → zwolnij → przy ZACHOWANA przywróć **to samo** mapowanie
  VA→PA (jedyne metadane). Ramki zwolnionej ani anomalnej nigdy nie mapujemy ponownie. Odmowa przywrócenia liczona jako
  `utracone_mapowania` (podzbiór zachowanych — brak dowodu nie jest zerem).
- `zniszcz_hierarchie(Ops, tabela, poziom)` — zniszczenie prywatnej hierarchii procesu z zachowaniem własności (§5.3).

## 4. Inwentarz 49 wywołań interfejsu zgodności (pełna klasyfikacja)

Wymiary: **W** = właściciel zasobu, **O** = oczekiwany wynik, **L** = liczniki, **P** = publikacja udanego sprzątania,
**M** = metadane do odzyskania, **F** = propagacja porażki, **Z** = możliwość bezpiecznego zachowania.

### 4.1 Zmigrowane (19)

| # | Miejsce | Zasób (W) | Przed | Po (L / P / M / F / Z) |
|---|---|---|---|---|
| 1–1 | `shm_obiekty.inc` `shm_sprobuj_zwolnic` (pętla, 1 wywołanie) | obiekt SHM, N ramek | `ZwolnijRamke` w pętli, potem **bezwarunkowo** `kfree(fizyczne)`, `shm_zajete -= stron*STRONA`, `o = {}` | per ramka `PmmZwolnijRamke`; `shm_zajete` −STRONA tylko dla ZWOLNIONA; PA zerowany tylko dla ZWOLNIONA/ANOMALIA; obiekt kończony (`kfree`, reset) tylko przy `calkowite()`; inaczej **obiekt terminalnie zatrzymany** (§5.1) |
| 2–4 | `shm_create` wycofanie (3 wywołania) | świeże ramki obiektu (nieopublikowane) | `ZwolnijRamke` + `kfree` (porzucenie PA przy porażce) | `shm_wycofaj_tworzenie`: ta sama funkcja per ramka; przy zachowaniu obiekt zatrzymany publikowany w slocie (bez dostępu, niewidoczny), `shm_zajete += zachowane*STRONA`; ramka rozliczana od chwili przydziału (`fizyczne[p] = pa` przed konwersją HHDM) |
| 5 | `bufory_grafiki.cpp` `bufor_grafiki_zwolnij` | slot bufora (n stron) | PA gubiony po odmapowaniu; **bezwarunkowo** `zajete -= n`, `rozmiary[i]=0`, `freed(n)` | `bufor_grafiki_zwolnij_sprawdzone`: strona po stronie przez `zwolnij_strone_zmapowana`; `zajete` i `GraphicsPerf::freed` tylko o strony zwolnione; ZACHOWANA → mapowanie przywrócone; slot z jakąkolwiek niezwolnioną stroną **terminalny** (`rozmiary[i]` bez zmian, `zatrzymane_sloty[i]`, kolejne wywołania nic nie robią); wariant void deleguje |
| 6 | `vmm.cpp` `zniszcz_hierarchie_procesu` (liść prywatny) | ramka prywatna procesu | liść zerowany, `ZwolnijRamke`, wynik ignorowany (metadane utracone) | szablon §5.3: ZACHOWANA → **liść przywrócony**, tablica i przodkowie zatrzymani; `VmmZniszczPrzestrzenProcesuSprawdzona` → **wynik 4** + ponowna rejestracja |
| 7 | `vmm.cpp` `zwolnij_odwolanie_kodu` | zapieczętowana ramka kodu (ostatnie odwołanie) | `ZwolnijRamke` po odpieczętowaniu (odmowa = wyciek bez stanu) | `zwolnij_odpieczetowana_ramke_kodu`: ZACHOWANA → **istniejąca** kwarantanna strefy kodu (`Stan::KWARANTANNA`, `st.kwarantanna`, log); ANOMALIA → tylko log; to samo w `VmmZwolnijRamkeKodu` (sukces tylko ZWOLNIONA, jak dotąd) |
| 8 | `stos_jadra.cpp` `stos_jadra_zwolnij` | stos Ring 0 slotu PID (16 stron) | PA gubiony po odmapowaniu | `stos_jadra_zwolnij_sprawdzone` (`zwolnij_strone_zmapowana`); ZACHOWANA → strona wraca pod VA slotu; kolejny `stos_jadra_przydziel` dla tego PID nie zmapuje stosu na zajętym VA i zwróci błąd (fail-closed); wariant void deleguje |
| 9 | `dma.cpp` `dma_release` | bufor DMA (zakres ciągły) | `ZwolnijCiagleRamki`, potem **bezwarunkowo** `*buffer = {}` | `dma_release_wynik`: `PmmZwolnijCiagleRamki` (PMM: całość albo nic, sanityzacja przed publikacją); ZACHOWANA → deskryptor **zostaje**, licznik `dma_bufory_zatrzymane`; ANOMALIA → deskryptor zerowany, `dma_bufory_anomalne`; `dma_release` (void) deleguje |
| 10–13 | `e1000.cpp` `zwolnij_zasoby_dma` (4) | ringi i bufory RX/TX | `ZwolnijRamke` + bezwarunkowe zerowanie wskaźników | `zwolnij_wskaznik` per pole; funkcja zwraca `bool` (brak zachowanych); `zaalokuj_zasoby_dma` odmawia, gdy wskaźniki zachowanych zostały (nie nadpisuje) |
| 14–17 | `ahci.cpp` `zwolnij_zasoby_dma` (4) | lista komend, FIS, tablica, dane | `ZwolnijRamke` + `dma = {}` | `zwolnij_wskaznik`; `dma = {}` tylko przy braku zachowanych (inaczej `gotowe=false`, wskaźniki zostają); pętla portów: `if (zatrzymaj_silnik && !zwolnij_zasoby_dma()) break;` (bez nadpisania `dma`). Istniejąca polityka „silnik niezatrzymany → nie zwalniaj” bez zmian |
| 18–19 | `hda.cpp` `zwolnij_dma` (2) | BDL i bufory | jak wyżej | `zwolnij_wskaznik`, `bool`; `zaalokuj_dma` odmawia przy zachowanych |

`zwolnij_ramke_tablicy` (`vmm.cpp`, już przed tym etapem na `PmmZwolnijRamke` z licznikiem tylko dla ZWOLNIONA) zwraca
teraz wynik, którego używa zniszczenie hierarchii (tablica nieprzyjęta zostaje w rodzicu).

### 4.2 Pozostałe wywołania interfejsu zgodności (30) — uzasadnione

Wszystkie należą do jednej z dwóch kategorii, dla których wariant void jest **wykazanie właściwy**:
**W** — wycofanie świeżo przydzielonej, nigdy nieopublikowanej ramki (jedyne metadane to zmienna lokalna; brak licznika
ani publikacji właściciela zależnych od wyniku; wynik rejestrowany w `PmmStatystykiZwalniania`); po publikacji HHDM ramka
świeża jest ZWYKLA i zarządzana, więc ZACHOWANA jest nieosiągalna (niezmiennik BOOT-SAFE), a przed publikacją PMM sam ją
zatrzymuje i liczy (`zatrzymane_przed_hhdm`). **T** — samotest / sonda diagnostyczna.

| Plik | Funkcja (wystąpień) | Kat. |
|---|---|---|
| `jadro/bws/syscalls.cpp` | `bws_alokuj_sterte` (1) — brak HHDM dla świeżej ramki sterty | W |
| `jadro/gui/bufory_grafiki.cpp` | `bufory_grafiki_inicjalizuj`, `bufor_grafiki_alokuj`, `bufor_grafiki_alokuj_strony` (3) — mapowanie nieudane | W |
| `jadro/mm/vmm.cpp` | `alokuj_tabele_stron` (2), `VmmZaalokujRamkeKodu` (2) | W |
| `jadro/mm/vmm.cpp` | `VmmTestujWspoldzieloneMapowanieJadra`, `st_ramka_ze_wzorcem`, `VmmSamotestSynchronizacji`, `vmm_test_tlb_4cd`, `vmm_test_4cs2_sondy` ×3 (7) | T |
| `jadro/mm/stos_jadra.cpp` | `OpsStosu::zwolnij_ramke` (IST `wycofaj`, 1), `stos_jadra_inicjalizuj` (2, strona testowa gałęzi), `stos_jadra_przydziel` (3, stos nieopublikowany) | W |
| `sterowniki/siec/e1000.cpp` | `zaalokuj_rx`, `zaalokuj_tx` (2) — ramka poza zasięgiem DMA | W |
| `jadro/fs/loader.cpp` | `mapuj_segment_z_pliku`, `mapuj_stos_uzytkownika` ×2, `mapuj_segment_v2` (4) — przed mapowaniem U | W |
| `sterowniki/dma.cpp` | `dma_allocate` (2) — zakres przed wydaniem | W |
| `sterowniki/grafika/grafika.cpp` | `mapuj_bufor_tapety` (1) | W |

Test `test_6s5a_boot_safe_r_struktura.py` (I1) porównuje te listy z kodem: każde nowe wywołanie albo przeniesienie = FAIL.
(Heurystyka nazw funkcji w teście dla dwóch pozycji wskazuje sąsiednią definicję: `uint_do_dec_str` = `OpsStosu`,
`VmmDiagnostykaWpisu` = samotest `VmmTestujWspoldzieloneMapowanieJadra`; liczności i pliki są dokładne.)

## 5. Semantyka własności, rozliczeń i częściowego sprzątania

### 5.1 SHM (reużycie istniejącej retencji terminalnej, bez nowej architektury)

- Nowe pola `ShmObiekt::ramki_zatrzymane` i `ramki_anomalne` (narzędzia migawki czytają pola po nazwie przez DWARF —
  dodanie pola jest bezpieczne). Obiekt z niezerowym którymkolwiek polem jest **terminalnie zatrzymany**: pozostaje
  `aktywny` (slot nigdy nie jest ponownie użyty), `shm_z_handle` go nie zwraca, `shm_sprobuj_zwolnic` wraca bez działania
  (brak automatycznego ponowienia — `shm_odbierz_dostep_procesu` iteruje wszystkie aktywne obiekty przy każdym zakończeniu
  procesu). To ten sam wzorzec co rekordy `wycofywane` (referencja zachowana na zawsze), nie druga architektura.
- Rozliczenie: `shm_zajete` zmniejszane per zwolniona strona; obiekt zatrzymany pozostaje w nim stronami niezwolnionymi.
- Liczniki globalne `shm_ramki_zwolnione/zatrzymane/anomalne`.
- **F1/F2 (fail-stop `shm_map`) bez zmian** — całe istniejące scenariusze PASS (§8).

### 5.2 Grafika, stos Ring 0, DMA, sterowniki — §4.1.

### 5.3 Zniszczenie przestrzeni procesu

- PT: liść SHM → tylko usunięcie; liść kodu → usunięcie + odwołanie (strefa kodu sama zachowuje metadane); liść prywatny
  → usunięcie → zwolnienie → ZACHOWANA: **przywrócenie liścia** (przestrzeń niezarejestrowana na czas operacji,
  nieaktywna, bez PCID — brak TLB); ANOMALIA: liść pozostaje usunięty.
- Poziomy wyższe: poddrzewo zwolnione w całości → wpis rodzica zerowany (ponowne wywołanie nie zwolni go drugi raz);
  zatrzymane → wpis zostaje, rodzic też zatrzymany. Tablica zwalniana tylko, gdy nic pod nią nie zostało zatrzymane;
  tablica nieprzyjęta przez PMM zostaje w rodzicu.
- `VmmZniszczPrzestrzenProcesuSprawdzona`: przy zatrzymaniu korzeń wraca do **istniejącego** rejestru przestrzeni (slot
  zwolniony chwilę wcześniej pod tą samą `BlokadaVMM`) — audyty mapowań widzą jego ramki, synchronizacja mapowań jądra
  obejmuje go dalej; wynik **4 = ZATRZYMANA** (nowy kod, udokumentowany w `pamiec.h` i `vmm.cpp`).
- Scheduler (`sprzatanie_procesu.h`, zmieniony tylko komentarz): wynik ≠ 0/1 → `Niepoprawna` → `BladTerminalny`: slot `KONCZACY`
  nigdy nie wraca do puli, `przestrzen_adresowa` zachowany (metadane), bez dalszych prób. Test potwierdza (C, SP1/SP2).
- Logiczne zniszczenie ≠ fizyczne zwolnienie: przestrzeń częściowo zniszczona nie jest raportowana jako zniszczona.

### 5.4 Brak podwójnego zwolnienia przy ponowieniu

Każdy właściciel zeruje metadane wyłącznie dla ZWOLNIONA/ANOMALIA; ponowienie (jawne — automatycznych nie ma) dotyka
tylko ramek zachowanych. Testy: SHM (`g_proby_zwolnienia`), hierarchia (pierwszy/środkowy/ostatni liść, tablica, korzeń),
grafika, DMA, wskaźniki (§8).

## 6. R-B1 — kontrakt dostępu HHDM

| Przypadek | Gdzie | Reguła |
|---|---|---|
| 1. czysta arytmetyka | `OpsRamekKodu::va_hhdm` (adres liścia do przejścia tablic), `diag_policz_liscie` (porównanie VA), `z4::hhdm` (samotest), `WirtualnyDoFizycznego` (odwrotna translacja) | bez dereferencji — bez bramki publikacji |
| 2. dostęp po publikacji | `FizycznyZakresDoWirtualnego` / `FizycznyDoWirtualnego` | **wymaga `direct_map_aktywny`** (odczyt acquire, zapis release w `PmmUstawDirectMapAktywny`) **przed** sprawdzeniem rejestru; potem `CzyZakresWMapowaniuFizycznym`: `rozmiar > 0`, brak przepełnienia, `< MAKS_ADRES_FIZYCZNY_PMM`, cały przedział w jednym zakresie RAM, bez przecięcia wyłączeń |
| 3. walidacja rozruchowa (H1) | `vmm.cpp` `static hhdm_walidacji_rozruchu`, jedyne wywołanie w `OpsInicjalizacjiVmm::hhdm_czytelny` | tylko gdy VMM nieopublikowany **i** PMM nie widzi publikacji, **CR3 = właśnie aktywowany bazowy PML4**, strona wyrównana w rejestrze; tylko odczyt; po publikacji zawsze `nullptr` — nie jest obejściem |
| 4. tożsamość przed VMM | `PamiecFizycznaDoOdczytu` (R1B) | bez zmian |

Przegląd wszystkich wywołań `FizycznyZakresDoWirtualnego` (dereferencje): scheduler PID 0 (`InicjalizujPlaniste`,
kernel.cpp:3670 — po `InicjalizujVMM` 3523), `shm_create`, `bws_alokuj_sterte`, loader (segmenty, stos), DMA, sterowniki
e1000/AHCI/HDA (`*_wirtualny_z_fizycznego`), tablice VMM (`pml4_z_cr3`, `tabela_z_wpisu`, `alokuj_tabele_stron`,
klonowanie, `VmmZakresWolnyWBazie`), samotest, diagnostyka kernel.cpp (`licznik`). Wszystkie wykonują się po publikacji
(start zatrzymuje się, gdy `InicjalizujVMM` ≠ OK) i obsługują `nullptr`. Między inicjalizacją PMM a VMM działa tylko
GDT/TSS/IDT — bez konwersji HHDM. Zapis: wynik nie daje prawa zapisu — aliasy ramek R/O podkładu obrazu są tylko do odczytu
(H1); zapisujący używają wyłącznie ramek z PMM (PMM nigdy nie wydaje ramek obrazu). Wyłączenia (framebuffer, ACPI, dziury)
odrzucane przez rejestr (test). BRB/Multiboot2: bez zmian ścieżek; `HHDM_BASE`, okno, granice Ring 3 i pula PT bez zmian.

## 7. Kolejność blokad, przerwania, ścieżki porażki

- VMM → PMM: zniszczenie hierarchii, kwarantanna kodu i walidacja rozruchowa (`PmmDirectMapAktywny`) działają pod
  `BlokadaVMM` i wołają wyłącznie PMM; `pmm.cpp` nie bierze `BlokadaVMM` i nie woła VMM (I5). Bez rekursji: PMM nie woła
  `FizycznyZakresDoWirtualnego` pod `BlokadaPMM` (bez zmian, S5).
- Pod blokadami własności brak nowych alokacji. Nowe logi: `log_hex` (VMM, zatrzymanie przestrzeni) — `SerialLog` bez
  alokacji, ten sam typ logu, który już był w tej funkcji; stos Ring 0: `serial_wypisz` jak dotąd.
- Jeden CPU, bez SMP. Grafika i stos: każde wywołanie VMM bierze własną blokadę (cli). Między odmapowaniem a przywróceniem
  VA jest krótko nieobecne; bufor/stos zwalniany nie ma użytkowników z kontraktu wywołującego (bez zmian względem stanu
  sprzed etapu, gdzie strona i tak była odmapowywana).
- Spójność publikacji: obiekt SHM zatrzymany nie jest widoczny przez uchwyty przed zakończeniem funkcji; przestrzeń
  zatrzymana jest ponownie rejestrowana pod tą samą `BlokadaVMM`, zanim ktokolwiek mógłby ją zaobserwować.

## 8. Testy (kod produkcyjny) i regresje

Wszystko pod uruchamiaczem: MemoryHigh 768M, MemoryMax 1G, swap 0, g++ 13, sekwencyjnie, jedno obciążenie naraz.

**Nowe / rozszerzone:**

| Test | Zakres | Wynik |
|---|---|---|
| `testy/test_6s5a_boot_safe_r_host.cpp` (nowy) | klasyfikacja 7 wyników + nieznany; `zwolnij_wskaznik` dla każdego wyniku i braku ponowienia; strona zmapowana (brak, każdy wynik, odmowa przywrócenia); hierarchia: pełne zwolnienie (jądro, nadzorca, SHM, kod, huge-page nietknięte), zatrzymanie **pierwszego/środkowego/ostatniego** liścia, jawne ponowienie bez podwójnych zwolnień, anomalia liścia, tablica/korzeń zatrzymane, anomalia tablicy, argumenty; **produkcyjny `bufory_grafiki.cpp`**: pełne, zatrzymanie pierwszej/środkowej/ostatniej strony, anomalia, odmowa przywrócenia, alokacja częściowa, wskaźniki niepoprawne; **produkcyjny `dma.cpp`**: zwolnienie, zatrzymanie (deskryptor zachowany, całość-albo-nic), anomalia | **232 OK / 0 FAIL** |
| `testy/test_6s4_cykl_shm_host.cpp` (rozszerzony) | atrapa `PmmZwolnijRamke` z wymuszaniem wyników (wyrocznia liść/TLB/double-free zachowana); zniszczenie przez **produkcyjny szablon**; R-A1: zatrzymanie pierwszej/środkowej/ostatniej ramki (3 wyniki ZACHOWANA), anomalia, wszystkie zatrzymane, brak automatycznego ponowienia, slot nieużyty, wycofanie `shm_create` (zatrzymane i pełne), przestrzeń: liść zatrzymany → wynik 4 → stan terminalny + ponowna rejestracja + jawne ponowienie bez podwójnego zwolnienia, anomalia liścia, tablica zatrzymana | **1971 OK / 0 FAIL**, naruszenia 0 (F1/F2 PASS) |
| `testy/test_r1a_pamiec_host.cpp` (rozszerzony, produkcyjny `pmm.cpp`) | R-B1: przed publikacją rejestr TAK, wskaźnik `nullptr`; po publikacji wskaźnik; przedziały niepoprawne: pusty, ACPI, koniec poza RAM, dziura < 1 MiB, framebuffer, przepełnienie adresu i długości, ≥ 4 GiB | **773 PASS / 0 FAIL** |
| `testy/test_6s5a_boot_safe_r_struktura.py` (nowy) | I1 inwentarz 30 wywołań, I2 migracja właścicieli, I3 wynik 4 + scheduler, I4 R-B1 (bramka, walidacja rozruchowa, arytmetyka HHDM tylko w sklasyfikowanych miejscach), I5 blokady, I6 sterowniki i warianty void | **37 PASS / 0 FAIL** |
| `testy/test_6s5a_boot_safe_struktura.py` (S6b zaktualizowany) | S6b sprawdza teraz delegację `VmmZwolnijRamkeKodu` → `zwolnij_odpieczetowana_ramke_kodu` (jedyny `return true` po ZWOLNIONA, kwarantanna) | **14 PASS** |
| `testy/test_punkt_audio_ahci_host.cpp` | dodana atrapa `PmmZwolnijRamke` (test dołącza `ahci.cpp`) | PASS |

**Regresje** (`.brb-build/6s5a-boot-safe-r/regresja/regresja.sh`, binaria tylko w katalogu etapu): 4C-S W^X (124/0), 4C-S2
ramki kodu + audyt tablic, R1B wejście (201/0), blokady init wejścia (4/0), punkt audio + AHCI, HDA tone, kompozytor
(kursor, popup, pasek), powitanie/splash, loader BUR, R1A PMM (773/0), BOOT-SAFE host (128/0) + granica (23/0) + struktura
(14/0), IST, SHM, BOOT-SAFE-R host i struktura — **16/16 PASS** (`regresja-1` + powtórka punktu audio `regresja-2`; po dopisaniu komentarzy w `pamiec.h`/`sprzatanie_procesu.h` testy strukturalne powtórzone w `regresja-3-struktura`: 37/0 i 14/0).
Szczyt pamięci obciążenia 449 MiB (regresja), 537 MiB (mutanty), swap 0, alarmy 0. 4C-S W^X i R1B czytają historyczne
ELF-y (tylko odczyt) — sprawdzają kod hosta; świeży ELF weryfikowany osobno (§10).

**Nie uruchamiano:** `test-virtio-pci` (osobny plan, §12.3), `test-splash-production-path` (buduje pełny zestaw obiektów
`.wm-test`; ścieżka bufora grafiki pokryta testem produkcyjnego `bufory_grafiki.cpp`), testy USB/VirtIO z własnymi
atrapami `dma_release` (sygnatura `void dma_release` zachowana — bez wpływu).

## 9. Mutanty (`narzedzia/brb/mutanty_boot_safe_r.py`)

45 mutantów, każdy osłabia jedną własność kodu produkcyjnego; wyrocznie R/C/P/T/S + K (składnia jądra wyłącznie do
klasyfikacji NIEWAŻNY; kontrola negatywna: błąd → kod 1). Linia bazowa PASS dla wszystkich wyroczni.

| Grupa | Mutanty | Wynik |
|---|---|---|
| `wlasnosc_ramek.h` | WR1–WR14 (klasyfikacja, wskaźnik, przywracanie, `calkowite`, liść/tablica/rodzic/korzeń, wpisy jądra, odpinanie) | 14/14 ZABITY |
| SHM | SH1–SH9 (rozliczenie, PA, zakończenie mimo zatrzymania, ponowienie, uchwyt, wycofanie, anomalia, kolejność przydziału) | 7 ZABITY + 2 ZABITY-SANITYZER |
| grafika / DMA / stos | GR1–GR4, DM1–DM2, ST1 | 7/7 ZABITY |
| VMM / PMM / scheduler / sterowniki | VM1–VM8, PB1–PB2, SP1–SP2, DR1–DR3 | 15/15 ZABITY |

Przebieg 1: 42 ZABITY, 2 ZABITY-SANITYZER, **1 PRZEŻYŁ** (VM8 — wrapper zwracający stały sukces zamiast wyniku szablonu).
Test strukturalny wzmocniono (wynik szablonu musi być zwrócony), przebieg 2 (`--tylko VM8`): ZABITY. Brak mutantów
NIEWAŻNY / TIMEOUT / BLAD-INFRA. Ograniczenie: integracja `vmm.cpp`, sterowników i stosu jest weryfikowana strukturalnie
(nie da się jej wykonać na hoście bez QEMU); logika jest w szablonach wykonywanych przez testy hosta.
Kampanii niezwiązanych (SHM 6-S.5a, IST, 4B) nie powtarzano.

## 10. Build produkcyjny (świeży, GCC 13, `-j1`)

Drzewo `prod-src` = HEAD `8803a5d6435dabc93e36f2d1a811a7ac7c1bde69` + nakładka 22 plików roboczych (manifest
`prod-nakladka.sha256`, SHA-256 manifestu `1c9aef616561e67e01bbe248f00cd9a23a23a0c157edaa942cb9e7c687df6b8a`; po budowie
każdy plik nakładki porównany bajtowo z drzewem roboczym — zgodny); 0 plików `.o` przed budową.
`make -j1 CC=x86_64-linux-gnu-gcc-13 CXX=x86_64-linux-gnu-g++-13 system_operacyjny.bin`, potem `audit-stos-jadra`.

| Pozycja | BOOT-SAFE (zaakceptowany) | **BOOT-SAFE-R (nowy)** |
|---|---|---|
| ELF SHA-256 | `34a712afcd679dabc68d6c26438ebf5a25327d3816c4dec10b38bf6441fdae43` | **`b79f1642db3693ba831df5137c34e6bd53273bd783d80dca4e1172f862c1f785`** |
| stripped SHA-256 | `199afe59ee933ba1b018e1a59c52fd4107c89dfa2b2b44ae41257aeba3aa84bd` | **`64e6d39e4315a2bf088e332bf5d39d5dd885d8aef16c5d5e3cbc8a85a32260a2`** |
| rozmiar ELF / stripped | 14 706 480 / 9 398 192 B | 14 736 056 / 9 402 288 B |
| `.text` / `.rodata` / `.bss` | 1 262 848 / 522 448 / 3 821 072 | 1 265 744 (+2 896) / 522 704 (+256) / 3 821 200 (+128) |
| `__kernel_end` | `0xD9B000` | **`0xD9C000`** (+4 096 B, jedna strona) |
| margines do `0xE00000` | 413 696 B | **409 600 B** (bramka granicy PASS) |
| pula PT okna obrazu | 8, maks. 8, odrzuconych 0 | **8, maks. 8, odrzuconych 0** (10 496 baz; hist. 6:107 / 7:3249 / 8:7140) |
| W^X z ELF (4C-S) | PASS | **124/0 PASS** |
| R1B kontrakt wejścia | PASS | **201/0 PASS**, skan instrukcji uprzywilejowanych PASS (`wejscie_jadra64` `0x1197ba`, `_start` `0x119592`) |
| audyt stosu (twardy 6144 / ostrzeżenie 3072) | SUKCES, 39 ostrzeżeń | **SUKCES**, maks. 5 536 B (`MenedzerZadan::Model::zastosuj`, bez zmian), **39 ostrzeżeń** (ten sam zbiór poziomu; żadna zmieniona funkcja) |
| ramki zmienionych funkcji | — | `zniszcz_hierarchie` 96 B (rekursja ≤ 4 poziomy), `VmmZniszczPrzestrzenProcesuSprawdzona` 448, `bufor_grafiki_zwolnij_sprawdzone` 112, `shm_sprobuj_zwolnic` 96, `stos_jadra_zwolnij_sprawdzone` 80, `dma_release_wynik` 16 B |
| instrumentacja diagnostyczna | brak | **brak**: makra `-D*DIAG*` 0, napisy diag 0; 12 symboli pasujących do wzorca jest **identycznych** z zaakceptowanym ELF (istniejące nazwy produkcyjne, np. `VmmDiagnostykaWpisu`) |
| ostrzeżenia kompilacji | 29 | 29 (żadne w zmienionych plikach) |
| czas / RSS budowy | — | 3:05,6 / 348 MB; szczyt obciążenia pod limitami, swap 0 |

Wcześniejsza budowa `prod-1` (z drzewa sprzed dopisania **wyłącznie komentarzy** w `pamiec.h` i `sprzatanie_procesu.h`;
rc=0, audyt stosu SUKCES) została przeniesiona do `zastapione-prod1/` z `POWOD.txt` — nie usunięta, nie jest artefaktem
etapu. **Artefakt `b79f1642…` nie ma żadnego dowodu natywnego** — historyczny PASS BOOT-SAFE-NATIVE go nie obejmuje.

## 11. Ograniczenia i blokery

1. **Wycofanie świeżych ramek** (30 wywołań, §4.2) — wynik wyłącznie w statystykach PMM. Zachowanie metadanych wymagałoby
   globalnego rejestru ramek zatrzymanych, czyli **nowego podsystemu kwarantanny — nieautoryzowanego**. Nieosiągalne po
   publikacji HHDM dla ramek zarządzanych (niezmiennik BOOT-SAFE).
2. **Klon przestrzeni odrzucony przez pełny rejestr** (`UtworzPrzestrzenAdresowaProcesu`): tablice nieopublikowanego klonu
   zatrzymane przez PMM nie mają miejsca w rejestrze — wynik tylko w statystykach (j.w., nieosiągalne po publikacji).
3. **Loader** (`posprzataj_przestrzen_po_bledzie` → `ZniszczPrzestrzenAdresowaProcesu`, void): przy wyniku 4 przestrzeń
   pozostaje zarejestrowana (metadane zachowane w rejestrze), ale loader porzuca swój wskaźnik.
4. **Wywołujący DMA** nadpisujący deskryptor po `dma_release` (np. `d = XhciDevice{}` w xHCI) porzucają metadane zakresu
   zatrzymanego. Zmiana sterowników USB/VirtIO wykracza poza etap; zakres zatrzymany jest dla buforów DMA nieosiągalny po
   publikacji (ramki ZWYKLA, zarządzane).
5. **AHCI**: istniejąca polityka „silnik nie potwierdził zatrzymania → nie zwalniaj, `dma = {}` przy kolejnym porcie”
   (celowy wyciek ze względów bezpieczeństwa DMA) — bez zmian.
6. **Kwarantanna kodu po odpieczętowaniu** zostawia alias HHDM z W=1 (przywrócony przez `odpieczetuj` przed zwolnieniem);
   ramka nigdy nie wraca do PMM. Audyt offline może oczekiwać W=0 dla stanu ≠ ZWYKLA — do weryfikacji przy porcie V5.
7. Ścieżki ZACHOWANA są po publikacji HHDM w praktyce nieosiągalne dla ramek zarządzanych; dowód jest hostowy (wstrzykiwanie
   wyników), natywnego brak (**NOT RUN**).
8. Brak automatycznych ponowień: zasoby zatrzymane są trwałym wyciekiem do restartu (świadomie — fail-closed).

## 12. Przygotowanie kolejnych etapów (tylko plany)

### 12.1 Port nakładki V5 na nową bazę (`diag-v6-bsr`)

1. Nakładka V5 (`.brb-build/6s5a-kvm3-v5/diag-v5`, łatki r4/r5) pozostaje nietknięta — tylko źródło portu. Nowa
   nakładka z własnym manifestem instrumentacji i świeżymi artefaktami.
2. **Wyniki zwolnień (krytyczne):** V5 przechwytuje wyłącznie `void ZwolnijRamke` i **wnioskuje** wynik ze stanu bitmapy
   (`zajeta_przed && wolna_po`). Po R-A1 właściciele wołają `PmmZwolnijRamke`/`PmmZwolnijCiagleRamki` bezpośrednio —
   przechwycenie musi przejść na te funkcje i rejestrować **jawny `WynikZwolnieniaRamki`** (7 wartości) oraz skutek
   właściciela; odmowa/zatrzymanie nigdy nie jest liczone jako zwolnienie. Rekord zwolnienia tablicy: `zwolnij_ramke_tablicy`
   zwraca teraz wynik (sygnatura zmieniona); `zniszcz_hierarchie_procesu` ma nową sygnaturę (bilans).
3. **R-B1 a magazyn:** `hhdm_zakres` magazynu V5 używa `FizycznyZakresDoWirtualnego` — przed publikacją zwraca teraz
   `nullptr`; magazyn musi być inicjalizowany po `publikuj_hhdm_pmm` (nie po `vmm_zainicjalizowany`, który poprzedza
   publikację HHDM). Porażka VMM = `zatrzymaj_start_pamieci` bez magazynu.
4. Zachować: 12 punktów kontrolnych, kompletność epok (PELNY×11 + TYLKO_STAN, przedział końcowy tylko stan), F1/F2, IST,
   model 4+k, W10/W11, IRQ-OFF.
5. **Nowe scenariusze regresji R-A1/R-B1** (w punktach migawki): liczniki `shm_ramki_*`, `bufory_grafiki_statystyki`,
   `dma_bufory_*`, `g_ramki_procesu_zatrzymane/anomalne`, `g_przestrzenie_zatrzymane`, kwarantanna kodu,
   `PmmStatystykiZwalniania`; audyt: obiekt SHM zatrzymany ↔ ramki zajęte i niemapowane U; przestrzeń zatrzymana ↔
   zarejestrowana, liście ramek zajętych; brak wskaźnika HHDM przed publikacją (sonda przed `InicjalizujVMM`).
6. **Margines:** BOOT-SAFE-R zmienia rozmiar obrazu (§10); prognoza V5 (+≈0x63000) daje margines rzędu kilku KiB albo
   ujemny — pomiar bramką po zbudowaniu; przy odrzuceniu przenosić duże statyczne bufory nakładki poza obraz (wzorzec
   magazynu HHDM z V4/V5). Limitu 0xE00000 ani puli PT (8) nie podnosimy.
7. Kolejność: testy hosta i mutanty → bramka, PT, stos → próba na sucho → jedna sesja KVM (osobna autoryzacja) → audyty.

### 12.2 Natywna walidacja ścieżek porażki H1 i H4 (nie wykonywać)

- Osobne jądro diagnostyczne z wstrzykiwaniem (makro kompilacji, brak w produkcji, manifest), jedna konfiguracja na sesję.
- **H1:** wymuszenie porażki każdego etapu `InicjalizujVMM` (PMM niegotowy, granica, pula PT, walidacja HHDM, walidacja
  okna, aktywacja CR3, `HHDM_NIEDOSTEPNY`): oczekiwane `zatrzymaj_start_pamieci` z kodem etapu, CR3 przywrócony, brak
  publikacji (`direct_map_aktywny == 0`, `vmm_zainicjalizowany == 0`), brak dostępu HHDM; COM1 + migawka zatrzymania.
- **H4 / R-A1:** wstrzyknięcie wyniku `PmmZwolnijRamke` (ZACHOWANA i ANOMALIA) dla wybranej ramki w: SHM (`shm_close`),
  buforze grafiki, stosie Ring 0, przestrzeni procesu (liść i tablica), ramce kodu, DMA, sterowniku; oczekiwane stany z §5
  (obiekt/slot/przestrzeń zatrzymane, metadane w migawce, liczniki, brak ponowień, brak wskaźnika HHDM przed publikacją).
- Zwolnienie przed publikacją HHDM (natywnie, po wstrzyknięciu zwolnienia między PMM a VMM): ramka zatrzymana,
  `zatrzymane_przed_hhdm` w logu startu.
- Audyt offline każdej migawki; kryteria fail-closed jak w BOOT-SAFE-NATIVE.

### 12.3 `test-virtio-pci` — osobno, bez zmian względem planu z BOOT-SAFE-NATIVE §13 (nie wykonywano).

## 13. Inwentarz dowodów (`.brb-build/6s5a-boot-safe-r/`)

- `wypakuj.sh`, `dev-*` (drzewo kompilacji kontrolnej), `dev-kompilacja-1.*` (obiekty jądra, GCC 13, bez ostrzeżeń w
  zmienionych plikach).
- `host/` — `host-shm-1`, `host-r1a-1`, `host-bsr-1`, `host-bs-1` (logi uruchamiacza), `r1a-polecenia.sh`,
  `bs-polecenia.sh`.
- `regresja/` — `regresja.sh`, `regresja-1.*`, `regresja-2-punkt-audio.*`.
- `mutanty/` — `kampania-1/wyniki.json`, `kampania-2-vm8/wyniki.json`, logi uruchamiacza.
- `prod-src/`, `prod-zrodlo-*`, `prod-nakladka*`, `prod-budowa.log`, `prod-audyt-stosu.log`, `prod-budowa-2.*`,
  `prod-artefakty-2.*`, `prod-weryfikacja-2.*`, `prod/` (ELF, stripped, skróty, sekcje, segmenty, symbole, diag), `elf/`
  (readelf, W^X, R1B), `pt/` (granica, przegląd PT), `buduj_prod.sh`, `artefakty.sh`, `zastapione-prod1/` — §10.

Dowody historyczne (`.brb-build/6s5a-boot-safe/`, `-native/`, `6s5a-kvm3-v5*/`, `r1a/`, `r1b/`, `4c-s*/`) tylko czytane.

## 14. Pełny inwentarz zmienionych plików

Zmienione: `jadro/bws/shm_obiekty.inc`, `jadro/bws/sprzatanie_procesu.h` (komentarz), `jadro/gui/bufory_grafiki.cpp`, `jadro/gui/bufory_grafiki.h`, `jadro/mm/pamiec.h`,
`jadro/mm/pmm.cpp`, `jadro/mm/stos_jadra.cpp`, `jadro/mm/stos_jadra.h`, `jadro/mm/vmm.cpp`, `sterowniki/dma.cpp`,
`sterowniki/dma.h`, `sterowniki/dzwiek/hda.cpp`, `sterowniki/magazyn/ahci.cpp`, `sterowniki/siec/e1000.cpp`,
`testy/test_6s4_cykl_shm_host.cpp`, `testy/test_6s5a_boot_safe_struktura.py`, `testy/test_r1a_pamiec_host.cpp`,
`testy/test_punkt_audio_ahci_host.cpp`.
Nowe: `jadro/mm/wlasnosc_ramek.h`, `testy/test_6s5a_boot_safe_r_host.cpp`, `testy/test_6s5a_boot_safe_r_struktura.py`,
`narzedzia/brb/mutanty_boot_safe_r.py`, `docs/brb/faza-6-s-5a-boot-safe-r.md`.
Bez zmian: interfejsy BRB, architektura Ring 3, PZB, Tarcza, instalator, aktualizacje, Makefile, linker, `HHDM_BASE`,
pula PT, limity. Nie zaimplementowano 6-S.5b ani SMP; nakładki nie portowano.

## 15. Prośba o akceptację

Proszę właściciela o akceptację etapu BOOT-SAFE-R w zakresie hostowym. Nowy artefakt produkcyjny nie ma natywnego
dowodu; natywna regresja wymaga osobnej autoryzacji (§12).
