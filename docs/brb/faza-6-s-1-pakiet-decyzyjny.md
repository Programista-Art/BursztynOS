# Faza 6-S.1 — pakiet decyzyjny (projekt i analiza źródeł)

Data: 2026-12-04. Gałąź `feature/bootloader`, HEAD `77964d36c750187a3faeb382f675cf3dbc19444b`, drzewo czyste.
Charakter: **wyłącznie projekt i analiza**. Nic nie skompilowano, nie zbudowano BRB ani ISO, nie uruchomiono QEMU.
Nie zmieniono kodu produkcyjnego, testów ani infrastruktury zasobów. Brak commitów.

> TWIERDZENIE TO NIE DOWÓD. LOGIKA PRZED TECHNOLOGIĄ.

Oznaczenia w całym dokumencie:
- **[F]**: fakt odczytany z kodu lub artefaktu, ze wskazaniem miejsca;
- **[W]**: wniosek wyprowadzony z faktów;
- **[H]**: hipoteza albo założenie, które wymaga weryfikacji.

---

## 0. Streszczenie dla właściciela

1. **ZT-12.** W obecnym kodzie nie znaleziono osiągalnej ścieżki produkcyjnej, która wytwarza zabroniony alias przy
   pieczętowaniu. Własność wymagana w Części 2 **nie jest jednak udowodniona**. K15 sprawdza tylko aliasy HHDM i
   aliasy pod VA == PA. Brak aliasów pod innymi VA wynika wyłącznie z dyscypliny wywołujących: PMM nie zna mapowań i
   nie egzekwuje własności (§3.3, A1). Znaleziono jedno naruszenie niezmiennika czasowego: przy wymuszonym zakończeniu
   procesu ramki SHM wracają do PMM, zanim zostanie zniszczona przestrzeń, która nadal je mapuje (§3.5, F6).
2. **Rekomendacja ZT-12: wariant D (hybryda ograniczona).**
   - Produkcyjnie: licznik mapowań niebezpośrednich na ramkę (1 B na ramkę, 256 KiB statycznie). Utrzymuje go
     wyłącznie VMM. Egzekwowany w trzech punktach: przy zwolnieniu do PMM, przy przydziale ramki kodu i przy
     pieczętowaniu.
   - Rolę wyroczni pełni istniejący, niezależny audytor tablic `narzedzia/brb/audyt_tablic.py` (`audytuj_globalnie`),
     uzupełniony o diagnostyczny skaner w jądrze.
   - Pełny skan przy każdym pieczętowaniu (wariant A) i reverse-map (wariant B) zostały odrzucone. Uzasadnienie
     liczbowe w §4.
3. **Moduły.** Wszystkie sześć zgłoszonych limitów potwierdzono w źródłach. Kontrakt jest niespójny: producenci
   dopuszczają 120 MiB i 160 MiB, a BRB tylko 64 MiB. Zbyt duży moduł opcjonalny powoduje dziś odmowę całego
   rozruchu z mylącym komunikatem „plik jadra przekracza limit 64 MiB”. Propozycja: jeden kontrakt z odrzuceniem
   na etapie budowy i jawnym pominięciem modułu opcjonalnego w BRB (§6–§7).
4. **ZT-04.** Po odmowie BRB czeka na klawisz albo na upływ limitu czasu, potem zwraca status błędu do firmware.
   Status błędu **nie zapobiega** przejściu do kolejnej pozycji BootOrder. Decyzja należy do właściciela (§8).
5. **ZT-06/07.** Wartości stosu BRB (7328 B i pozostałe) pochodziły z plików `.su` w scratchpadzie, które już nie
   istnieją. W tym kamieniu nie da się ich odtworzyć bez kompilacji, więc mają status **zgłoszone, niezweryfikowane**.
   Reguła 6144 B dotyczy jądra, nie BRB. Projekt budżetu i metodyki w §9.
6. **TCG.** Najgorszy przypadek referencyjnej konfiguracji TCG to około 3,3–3,5 GiB, więcej niż MemoryMax 3G scope.
   Szczyt 489 MiB z KVM niczego tu nie dowodzi. Referencyjny TCG pozostaje BLOCKED do decyzji właściciela (§10).
7. **Plan.** Sześć małych kamieni 6-S.2 … 6-S.5, każdy weryfikowalny osobno (§16). Lista decyzji właściciela w §15.

---

## 1. Linia bazowa (Część 1)

| Pozycja | Wartość | Źródło |
|---|---|---|
| Gałąź | `feature/bootloader` | `git rev-parse` |
| HEAD | `77964d3` „fix(brb,test): ograniczenie zuzycia page cache podczas weryfikacji artefaktow (8-R0-H)” | [F] commit właściciela |
| Drzewo | czyste przed rozpoczęciem i w trakcie analizy | [F] `git status --short` |
| Poprzednie HEAD-y w tej serii | `1878abc` → `77964d3` (oba commity właściciela, zweryfikowane wcześniej) | [F] |
| Zaakceptowane | 6-R-P, 8-R0, 8-R0-K15, 8-R0-H, drugi rozruch (zamyka weryfikację trwałości) | polecenie właściciela |

Założenie, że `1878abc` jest bieżący, sprawdzono i odrzucono: bieżący jest `77964d3`.

---

## 2. Pierwotny zakres 6-S i nowe wymagania

### 2.1 Pierwotne wymagania 6-S (dosłownie)

[F] Wiadomość właściciela z 2026-12-03T02:05:08Z, PART 9:

> „PART 9 PRESERVE PHASE 6-S REQUIREMENTS. The following issues remain pending: K15 executable-frame sealing weakness.
> Conflicting mappings at arbitrary virtual addresses and across process address spaces. Inconsistent BRB module size
> limits. Incorrect oversized optional-module handling. Misleading module-loading diagnostic messages. Do not implement
> these changes yet. Prepare the evidence needed for a separate Phase 6-S implementation milestone. Do not reduce the
> K15 correction to only the special case VA == PA.”

[F] `RAPORT-ZBIORCZY.md` z pakietu akceptacji (`pakiet-akceptacji-k15-8r0-2026-12-03/`) rekomendował dla 6-S
wąskie poprawki:
- limity modułów i polityka modułów opcjonalnych (ZT-11);
- komunikaty diagnostyczne;
- decyzja architektoniczna ZT-12;
- decyzja właściciela w sprawie referencyjnego TCG.

| # | Pierwotne wymaganie 6-S | ZT | Rozdział |
|---|---|---|---|
| P1 | Słabość pieczętowania K15 | ZT-12 | §3–§5 |
| P2 | Konfliktowe mapowania pod dowolnym VA i między przestrzeniami | ZT-12 | §3–§5 |
| P3 | Niespójne limity rozmiaru modułów BRB | ZT-11 | §6 |
| P4 | Błędna obsługa zbyt dużego modułu opcjonalnego | ZT-11 | §7 |
| P5 | Mylące komunikaty ładowania modułów | ZT-11 | §7.3 |

### 2.2 Wymagania dodane przez zlecenie 6-S.1 (nie należały do pierwotnego 6-S)

| # | Nowe wymaganie | ZT | Rozdział |
|---|---|---|---|
| N1 | Zachowanie po odmowie BRB | ZT-04 | §8 |
| N2 | Budżet stosu BRB UEFI | ZT-06, ZT-07 | §9 |
| N3 | Budżet zasobów referencyjnego TCG | (ZT-15 pośrednio) | §10 |
| N4 | Sprawy niepowiązane, które trzeba utrzymać osobno | ZT-01/02/10 i inne | §11 |

[F] `docs/brb/plan-rozwoju.md` nie zawiera fazy „6-S”. Fazy 1–15, Faza 7 = BRBI (wiersz 134), Faza 8 = rozruch
zainstalowanego systemu (145), Faza 13 = utwardzanie bezpieczeństwa (195), status Fazy 6 = PARTIAL (85).
[W] 6-S to kamień naprawczy wewnątrz Fazy 6, nie nowa faza planu. Kolejności faz nie zmieniono.

### 2.3 Identyfikatory ZT-01..15 (znaczenia zachowane bez zmian)

| ID | Znaczenie |
|---|---|
| ZT-01 | ~27 MB zapisów jądra na rozruch |
| ZT-02 | reinstalacja aplikacji wbudowanych przy każdym rozruchu |
| ZT-03 | ConnectController / wykrywanie kontrolerów (`uefi_typy.h:339` = `EFI_NIEUZYWANE`) |
| ZT-04 | zachowanie firmware po odmowie BRB |
| ZT-05 | sektory inne niż 512 B (`cel_zainstalowany.cpp:46,99`) |
| ZT-06 | budżet stosu BRB |
| ZT-07 | ramka 7328 B `sprawdz_jadro`; bufory statyczne `cel_zainstalowany.cpp:13–17` |
| ZT-08 | autorytet skrótu |
| ZT-09 | niespójne kopie stanu |
| ZT-10 | powiązanie woluminu BSP2 między jądrem a BRB (`blokowy.cpp:195–216`, `blokowy_znajdz_bsp`) |
| ZT-11 | limity modułów (`faza_4b.cpp:120–134`; mylący komunikat `plik_jadra.cpp:78`) |
| ZT-12 | K15 poza przypadkiem VA == PA |
| ZT-13 | GCC 15.2 |
| ZT-14 | brak logu testu hosta 6-R-P |
| ZT-15 | margines pamięci hosta |

---

## 3. ZT-12: analiza ścieżek (Część 2)

### 3.1 Wymagana własność i zakres

> W jawnie wspieranym środowisku wykonania żadna ramka fizyczna nie może stać się wykonywalna, jeśli zachowuje
> nieautoryzowane zapisywalne mapowanie CPU w jakiejkolwiek istotnej przestrzeni adresowej, niezależnie od VA tego
> mapowania.

Wspierany zakres:
- jeden CPU (BSP);
- przestrzenie zarejestrowane w `g_rejestr_przestrzeni` plus baza jądra;
- bieżąca konfiguracja bez PCID (`uniewaznij_tlb` = invlpg, inne przestrzenie przez przeładowanie CR3);
- ochrona przez tablice stron CPU (CR0.WP = 1, EFER.NXE = 1).

Poza zakresem: SMP, DMA, IOMMU.

„Istotna przestrzeń” to baza jądra i każdy zarejestrowany klon. Uprawnienie efektywne liczy się jako iloczyn bitów
R/W oraz U/S na wszystkich poziomach, a NX działa, jeśli występuje na którymkolwiek poziomie (Intel SDM t. 3A §4.6).

### 3.2 Model K15 (fakty)

[F] `jadro/mm/ramki_kodu.h`:
- Strefa kodu: do 64 regionów po 2 MiB poniżej `LIMIT_PA` = 4 GiB.
- 1 bajt metadanych na ramkę: 3 bity stanu i 5 bitów licznika wykonywalnych odwołań (`MAKS_ODWOLAN` = 31).
- Stany: ZWYKLA, INICJALIZACJA, PIECZETOWANIE, ZAPIECZETOWANA, ODPIECZETOWYWANIE, KWARANTANNA.
- `mapowanie_dozwolone(s,u,w,x)`:
  - ZWYKLA → wszystko oprócz U+X;
  - ZAPIECZETOWANA → wyłącznie U+X bez W;
  - pozostałe stany → nic.
- `pieczetuj`:
  - INICJALIZACJA → PIECZETOWANIE;
  - test obcego liścia U **tylko pod VA == PA** (`jest_obcy_lisc` → `lisc_tozsamosci(i, pa)`);
  - W = 0 na liściu HHDM;
  - W = 0 na aliasach tożsamościowych nadzorcy w każdej przestrzeni;
  - invlpg HHDM-VA i PA;
  - ponowny przegląd weryfikacyjny;
  - porażka → przywrócenie RW (`przywroc_aliasy_rw`) albo KWARANTANNA.
- `zwolnienie_do_pmm_dozwolone` = stan ZWYKLA. Strażnik PMM czyta bajt bez blokady VMM.

[F] `jadro/mm/vmm.cpp:1207–1340` (`mapuj_strone_wewnetrznie`). Polityka K15 jest stosowana do **każdego** nowego
liścia 4 KiB w dowolnej przestrzeni:
- odmowa, gdy stan ramki na to nie pozwala;
- odmowa nadpisania liścia U ramki w stanie innym niż ZWYKLA;
- `dodaj_odwolanie` dla U+X ramki ZAPIECZETOWANEJ.

[W] Polityka chroni przed **nowymi** mapowaniami ramki, która jest już w stanie innym niż ZWYKLA. Nie chroni przed
mapowaniem, które **istniało, zanim** ramka opuściła ZWYKLA. Mapowanie pod VA ≠ PA i ≠ HHDM, utworzone, gdy ramka
była ZWYKLA, przetrwa przejście do INICJALIZACJA i pieczętowanie, a `pieczetuj` go nie zobaczy.

### 3.3 Domknięcie zbioru zapisów PTE

[F] Pliki zapisujące wpisy tablic stron w kodzie produkcyjnym (grep `PTE_PRESENT|PTE_WRITE` w `jadro/` i
`sterowniki/`, poza `vmm.cpp` i `ramki_kodu.h`): tylko `jadro/mm/pamiec_procesu.h`, a ten tylko czyta. Pełna lista
miejsc zapisu:

| # | Miejsce | Rodzaj | Przez politykę? | Uwagi |
|---|---|---|---|---|
| W1 | `mapuj_strone_wewnetrznie` (vmm.cpp:1207) | tworzenie/nadpisanie liścia 4K | **tak** (jedyne wejście) | `ZmapujStrone*`, `VmmMapujNowaStrone*`, `VmmMapujStroneBurV2*`, `VmmMapujStroneWspoldzielona`, `mapuj_jadro_z_routingiem`, `OpsVmm::zapisz_lisc` |
| W2 | `pobierz_lub_utworz_pdp/pd/pt` (1005–1107) | wpisy pośrednie, dodaje U/W | nie dotyczy | rozszerza prawa efektywne tylko liściom, które już mają U/W |
| W3 | `rozbij_strone_1g/2m` (886, 954) | podział dużego liścia | nie | zachowuje PA, uprawnienia, PAT, NX; pośredni dostaje U/W (jak W2) |
| W4 | `sklonuj_hierarchie` (1764) | kopia liści bazy przez wartość | **nie**, bez rozliczania K15 | bezpieczne przy założeniu A3 |
| W5 | `zniszcz_hierarchie_procesu` (1896) | zerowanie liści U | nie dotyczy (usuwanie) | ramka ZWYKLA → `ZwolnijRamke` **przed** wyzerowaniem liścia; przestrzeń wyrejestrowana i nieaktywna, pod blokadą |
| W6 | `odmapuj_wspoldzielona_wewnetrznie` (1352) | zerowanie liścia U+SHARED | nie dotyczy | nie zwalnia ramki |
| W7 | `VmmOdmapujStroneJadra` (3040), `VmmOdmapujBuforGrafiki` (3019) | zerowanie liścia nadzorcy w **bieżącym** CR3 | nie dotyczy | stosy jądra i bufory grafiki leżą w górnej połowie (wspólne poddrzewa), więc wyzerowanie działa we wszystkich przestrzeniach |
| W8 | `VmmSynchronizacja::mapuj_globalnie/odmapuj_globalnie` przez `OpsVmm` | W1 + `ustaw_lisc_surowy` (wycofanie, zerowanie) | W1 tak; wycofanie przywraca poprzednią wartość pod tą samą blokadą | |
| W9 | `ramki_kodu.h` `pieczetuj/odpieczetuj/aktywuj_region` | W na aliasach bezpośrednich, podziały | — | sam mechanizm K15 |

[W] Zbiór zapisów PTE jest **zamknięty**: dziewięć miejsc w dwóch plikach i jednym nagłówku. Każde nowe
mapowanie liścia przechodzi przez W1. Obejściem polityki może być tylko kopia (W4) albo przywrócenie (W8, W9).

### 3.4 Cykl życia ramki: założenia, od których zależy własność

| ID | Założenie | Status |
|---|---|---|
| A1 | Ramka wolna w PMM nie ma żadnego mapowania poza liściem HHDM i liśćmi tożsamościowymi nadzorcy pod VA == PA | **[H] konwencja wywołujących, nieegzekwowana** |
| A2 | `VmmZaalokujRamkeKodu` bierze ramki wyłącznie z PMM (`ZaalokujRamke` / `ZaalokujRamkeWZakresie`) | [F] vmm.cpp:2447–2485 |
| A3 | Baza jądra nie zawiera liści U ani liści ramek w stanie innym niż ZWYKLA poza aliasami bezpośrednimi | [W] wynika z kodu (żaden producent nie mapuje U w bazie), **brak testu** |
| A4 | PMM nigdy nie wydaje ramek MMIO (BAR-y, LFB, LAPIC/IOAPIC, HPET) mapowanych przez `ZmapujStrone` | [F] PMM rezerwuje framebuffer i LAPIC/IOAPIC (`pmm.cpp` nagłówek); BAR-y spoza RAM to [H] zgodne z mapą firmware |
| A5 | Pojedynczy CPU, wszystkie mutacje pod `BlokadaVMM` z wyłączonymi IRQ | [F] vmm.cpp:342, `vmm_synchronizacja.h:12` |

[F] PMM (`jadro/mm/pmm.cpp`):
- bitmapa 1 bit na ramkę;
- ochrona przed double-free;
- przydział wyłącznie poniżej 1 GiB (`MAKS_ADRES_ALOKOWALNY`), śledzenie pierwszych 4 GiB;
- **brak** właściciela ramki i **brak** licznika mapowań;
- strażnik zwalniania (`pmm_ustaw_straznika_zwalniania`) sprawdza tylko stan K15.

[W] A1 nie jest niezmiennikiem udowodnionym. Wynika z tego, że każdy wywołujący odmapowuje przed zwolnieniem.

### 3.5 Przegląd ścieżek zwalniania i mapowania pod dowolnym VA

| Ścieżka | Mapowanie niebezpośrednie | Zwolnienie | Ocena |
|---|---|---|---|
| Stosy jądra (`stos_jadra.cpp:120–196`) | nadzorca RW, górna połowa 0xFFFF94… | `VmmOdmapujStroneJadra`, potem `ZwolnijRamke` | [W] zgodne z A1; poddrzewo wspólne |
| Bufory grafiki (`bufory_grafiki.cpp`) | nadzorca RW, górna połowa 0xFFFF90… | `VmmOdmapujBuforGrafiki`, potem `ZwolnijRamke` | [W] zgodne z A1 |
| Tapety/BMP, framebuffer, sterta, RAM-dysk (`grafika.cpp:118`, `kernel.cpp:531`) | nadzorca RW, dolna połowa (okna z `zarezerwowane_va.h`), kopiowane do klonów | **nigdy** | [W] ramki trwałe, nie mogą stać się ramkami kodu |
| MMIO (`ZmapujStrone`: e1000, ahci, virtio_pci, xhci, ohci, hda, apic, hpet, LFB, ACPI) | nadzorca RW/PCD, VA == PA albo okna | nie dotyczy | [W] zależy od A4 |
| Sterta procesu (`syscalls.cpp:2877–2930`) | U RW NX, bieżąca przestrzeń | `ZwolnijRamke` tylko przed mapowaniem; po nieudanej weryfikacji ramka zostaje (wyciek, nie alias) | [W] zgodne z A1 |
| Loader BUR v1/v2 (`loader.cpp:951–1060, 1126–1160`) | dane: U RW NX; kod: ramka K15 przez HHDM, pieczęć przed U+X | `VmmZwolnijRamkeKodu` albo `ZwolnijRamke` przed mapowaniem | [W] zgodne |
| Zniszczenie procesu (vmm.cpp:1896) | — | liście U: ramka zwykła → PMM, ramka kodu → `zwolnij_odwolanie_kodu`, SHARED → tylko zerowanie | [W] zgodne przy założeniu, że każdy liść U nie-SHARED należy wyłącznie do tej przestrzeni (nie wykryto ścieżki, która by to łamała) |
| DMA sterowników (`dma.cpp`, e1000, ahci, hda) | dostęp przez HHDM | `ZwolnijCiagleRamki` / `ZwolnijRamke` | [W] zgodne z A1 po stronie CPU; DMA urządzenia poza zakresem |
| **SHM** (`bws_nowoczesne.cpp:249–263, 1609–1660`, `scheduler.cpp:605–628`) | U RW/R NX SHARED w wielu przestrzeniach | `shm_sprobuj_zwolnic` przy `mapowania == 0` i braku dostępu | **F6, niżej** |

**F6. Kolejność sprzątania SHM przy wymuszonym zakończeniu procesu.**
1. [F] `scheduler.cpp:605–606` wywołuje `bws_nowoczesne_posprzataj_proces(pid, false)`. Przy
   `aktywny_cr3 = false` liście SHM **nie są** odmapowywane (`bws_nowoczesne.cpp:1644`), ale `mapowania` jest
   zmniejszane, a `shm_sprobuj_zwolnic` może zwrócić ramki do PMM.
2. [F] Dopiero później `scheduler.cpp:624` wywołuje `ZniszczPrzestrzenAdresowaProcesu`.
3. [F] Jeśli warunek `stare_cr3_poprawne && stare_cr3 != 0 && stare_cr3 != biezacy_cr3` jest fałszywy, zniszczenie
   jest pomijane, a mimo to `zasoby.oczekuje = false` (wiersz 643). Przestrzeń zostaje wtedy na stałe w rejestrze
   razem z liśćmi U RW do ramek zwróconych do PMM.

[W] Między krokami 1 a 2 ramka jest wolna w PMM i jednocześnie zmapowana U RW w zarejestrowanej przestrzeni. To
narusza A1. Krok 1→2 jest kodem liniowym w kontekście sprzątania timera, bez wywołania `VmmZaalokujRamkeKodu`, więc
przy A5 ramka nie może w tym oknie stać się ramką kodu. **Nie stwierdzono osiągalnego naruszenia własności ZT-12.**

[H] Gałąź pominięcia zniszczenia (krok 3) uważam za nieosiągalną: sprzątanie pomija `stary_pid`
(`scheduler.cpp:1399`), więc CR3 innego oczekującego procesu nie powinno być bieżące. Nie jest to udowodnione. Gdyby
gałąź była osiągalna, ramka SHM mogłaby zostać przydzielona jako ramka kodu i zapieczętowana z zachowanym aliasem
U RW w osieroconej przestrzeni. To byłoby naruszenie własności pod dowolnym VA, którego obecny K15 nie wykrywa.

**Pozostałe obserwacje (drobne, bez wpływu na ZT-12):**
- [F] `rozbij_strone_1g/2m` gubią nową tablicę, gdy `fizyczny_adres_tabeli` zwraca 0 (vmm.cpp:942, 989). [W]
  Praktycznie nieosiągalne, bo tablica pochodzi z HHDM.
- [F] `pobierz_lub_utworz_pd/pt` przy `user = true` dodają U/W wpisom pośrednim, w tym przy podziale tożsamości
  < 4 GiB w klonie. [W] Liście zachowują brak U, więc prawa efektywne aliasów nadzorcy się nie zmieniają. Przypadek
  „dziedziczenie uprawnień rodzica” trafia do testów (§5, T12-06).

### 3.6 Wynik ZT-12

| Pytanie | Odpowiedź |
|---|---|
| Czy K15 pokrywa aliasy pod dowolnym VA? | **Nie.** [F] Tylko HHDM i VA == PA (§3.2). |
| Czy istnieje osiągalny stan produkcyjny z zabronionym aliasem przy pieczęci? | **Nie znaleziono** [W]. Brak dowodu nieistnienia, bo A1 nie jest egzekwowane. |
| Co jest udowodnione? | Domknięcie zbioru zapisów PTE (§3.3). Polityka W1 dla nowych liści. Atomowość klon + rejestracja i pieczęć pod jedną blokadą (A5). |
| Co jest założeniem? | A1, A3, A4 oraz nieosiągalność gałęzi z F6/3. |
| Czy diagnostyczne fikstury dowodzą czegoś o produkcji? | Nie. Fikstury K15 (np. `test_k15_lisc_uzytkownika_pod_va_rowne_pa`) wstrzykują liście surowo. Pokazują tylko zachowanie mechanizmu, nie osiągalność stanu. |
| Podatność możliwa do wykorzystania? | **Nie twierdzę** jej istnienia. Brak dowodu osiągalności. |

---

## 4. Porównanie architektur (Część 3)

Rzeczywiste limity implementacji:
- [F] `MAKS_PROCESOW = PZB_MAKS_PROCESOW = 16` (`pzb.h:144`, `scheduler.h:47–53`);
- rejestr przestrzeni ma 256 miejsc (`VMM_MAKS_PRZESTRZENI`);
- ramki alokowalne < 1 GiB = **262 144**;
- strefa kodu: 64 regiony × 512 ramek;
- SHM: 16 obiektów, 8 MiB łącznie, 8 mapowań na proces.

Szacunek wielkości tablic jednej przestrzeni [W, rząd wielkości]:
- dolna połowa: tożsamość < 4 GiB (2048 wpisów PD) plus do 64 × 512 PTE strefy kodu po podziałach `aktywuj_region`;
- okna jądra: sterta 4096, RAM-dysk 32 768, surowy BMP 8192 i framebuffer do 16 384 PTE;
- liście użytkownika: zwykle kilka tysięcy;
- razem około **60–100 tys. wpisów na przestrzeń**.

| Kryterium | A: pełny skan przy pieczęci | B: reverse-map | C: pełna centralna własność PMM/VMM + audytor | **D: hybryda (rekomendacja)** |
|---|---|---|---|---|
| Mechanizm | przy każdej pieczęci przegląd wszystkich liści wszystkich przestrzeni w poszukiwaniu PA z W | lista mapowań (pv) na ramkę | typ właściciela na ramkę, licznik mapowań, egzekwowanie w PMM i VMM, wszystkie ścieżki przez API własności | licznik mapowań niebezpośrednich (1 B/ramkę) utrzymywany w W1/W5–W8; egzekwowany w PMM (zwolnienie), przy przydziale ramki kodu i przy pieczęci; audytor niezależny |
| Pokrycie | pełne względem tablic (także błędy VMM i surowe fikstury) | pełne, jeśli każda ścieżka rejestruje pv | pełne przy domkniętym API | pełne względem domkniętego zbioru zapisów (§3.3); błędy VMM i surowe fikstury łapie audytor, nie produkcja |
| Pamięć | 0 | ~16 B × liczba mapowań + nagłówek na ramkę (≥ 1–2 MiB, dynamicznie) | 2–4 B/ramkę (0,5–1 MiB) + przebudowa API | **256 KiB statycznie** (262 144 × 1 B) |
| Złożoność najgorsza | O(Σ PTE) na pieczęć: 17 przestrzeni × ~100 tys. ≈ 1,7 mln wpisów, przy 256 ramkach aplikacji 256 skanów (bez wsadu) | O(1) map/unmap + alokacja pv | O(1) | O(1) na map/unmap; klon O(liści kopiowanych z liczeniem), tylko poza aliasami bezpośrednimi |
| Start/stop aplikacji | pieczęć ramka po ramce (`loader.cpp:1002, 1154`): setki ms IRQ-off bez przebudowy na wsad | + alokacja pv przy każdym mapowaniu | bez zauważalnego wpływu | klon +~45 tys. inkrementacji (okna jądra w dolnej połowie, jeśli liczone), zniszczenie analogicznie; ≈ dziesiątki–100 µs [H, do pomiaru] |
| Blokada / IRQ-off | ms na pieczęć (skan pod `BlokadaVMM`) | krótkie, ale alokacja pod IRQ-off | krótkie | krótkie (inkrement/dekrement bajtu) |
| Alokacje | brak | **tak, w ścieżce mapowania pod IRQ-off** (ryzyko, nowe tryby porażki) | brak (statyczne) | brak (statyczne) |
| Atomowość porażki i kwarantanna | istniejące wycofanie K15 | wycofanie pv przy każdej porażce | nowe stany | licznik ≠ 0 → odmowa pieczęci / przydziału albo kwarantanna zwalnianej ramki (istniejące stany K15) |
| TLB | bez zmian | bez zmian | bez zmian | dekrement po invlpg / po wyrejestrowaniu przestrzeni (jak W5) |
| Zgodność ze strukturami | pełna | nowa struktura | przebudowa PMM i wszystkich sterowników | **reuse**: wzorzec `RamkiKodu::Metadane`, strażnik PMM, jedyne wejście W1 |
| SMP/PCID | skan wymaga zatrzymania innych CPU | blokady pv | wymaga atomików | licznik pod `BlokadaVMM`; strażnik PMM czyta bez blokady (jak dziś). Przy SMP/PCID konieczne atomiki i shootdown; poza zakresem |
| Złożoność implementacji | średnia (przebudowa loadera na wsad) | wysoka | **bardzo wysoka** | niska–średnia: ~9 miejsc zapisu + 3 punkty egzekwowania |
| Ryzyko migracji | latencja IRQ (audio, PCM) | regresje alokacji | regresje sterowników | rozjazd licznika (wykrywany audytorem i mutacjami) |

**Dlaczego nie A produkcyjnie.** [W] Koszt IRQ-off rzędu ms na pieczęć, mnożony przez liczbę ramek kodu, wymaga
przebudowy loadera na pieczęć wsadową i nadal skaluje się z liczbą przestrzeni. A zostaje jako **wyrocznia**
(audytor zewnętrzny QEMU `audyt_tablic.py` + diagnostyczny skaner w jądrze), nie jako mechanizm produkcyjny.

**Dlaczego nie B.** [W] Alokacja w ścieżce mapowania pod wyłączonymi IRQ, nowe tryby porażki i pamięć zależna od
obciążenia. Nie daje nic ponad D, bo zbiór zapisów PTE jest już domknięty.

**Dlaczego nie pełne C.** [W] Typowanie każdej ramki i przebudowa wszystkich sterowników wykracza poza minimalne
rozwiązanie. Nie jest konieczne, bo własność ZT-12 dotyczy tylko ramek, które mogą stać się ramkami kodu, a te
pochodzą wyłącznie z PMM (A2).

**Licznik a brak aliasów.** [W] Sam licznik **nie dowodzi** braku aliasów. Dowodzi go dopiero razem z domknięciem
zbioru zapisów (§3.3), co wymaga stałej weryfikacji:
- inwariant „licznik = liczba liści niebezpośrednich” sprawdza niezależny audytor;
- testy mutacyjne usuwające każdy inkrement i dekrement z osobna;
- statyczny test „brak zapisów PTE poza listą §3.3” (grep w CI).

### 4.1 Rekomendowana minimalna implementacja (D)

Reguła liczenia: liczony jest **każdy obecny liść 4 KiB**, z wyjątkiem dwóch rodzajów liści:
- liść nadzorcy HHDM (`VA = BAZA_MAPOWANIA_FIZYCZNEGO + PA`);
- liść nadzorcy tożsamości (`VA == PA`, `PA < 4 GiB`).

Liść U pod VA == PA **jest** liczony. Duże liście (2 MiB/1 GiB) poza aliasami bezpośrednimi: tworzenie
niedozwolone (fail-closed) i sprawdzane audytorem. Ramki ≥ 1 GiB (nieprzydzielane przez PMM) nie są liczone.

| Punkt | Zmiana (opis, bez implementacji) |
|---|---|
| E1 `mapuj_strone_wewnetrznie` | nowy liść liczony → `++licznik[pa]`; nasycenie (255) → odmowa. Nadpisanie liczonego liścia → `--licznik[stary_pa]` |
| E2 `zniszcz_hierarchie_procesu` | każdy liczony liść (także SHARED) → dekrement **przed** `ZwolnijRamke` (kolejność W5 odwrócona) |
| E3 `odmapuj_wspoldzielona_wewnetrznie`, `VmmOdmapujStroneJadra`, `VmmOdmapujBuforGrafiki`, `OpsVmm::ustaw_lisc_surowy` | dekrement przy zerowaniu albo przywracaniu |
| E4 `sklonuj_hierarchie` | inkrement dla każdego skopiowanego liczonego liścia (albo odmowa klonu przy nasyceniu, z wycofaniem); `zwolnij_sklonowane_tabele_bez_lisci` odpowiednio dekrementuje |
| E5 strażnik PMM (`straznik_zwalniania_ramek`) | dodatkowo `licznik[pa] == 0`, inaczej odmowa i ramka **nie wraca** do puli (kwarantanna, licznik diagnostyczny) |
| E6 `VmmZaalokujRamkeKodu` | `licznik[pa] == 0`, inaczej ramka zatrzymana (jak przy niespójnych metadanych, vmm.cpp:2480–2483) |
| E7 `pieczetuj` | warunek wstępny `licznik[pa] == 0` (ramka w INICJALIZACJA nie ma prawa mieć liczonych liści). Odmowa → istniejąca ścieżka powrotu do INICJALIZACJA |
| E8 F6 | `scheduler.cpp`: zniszczenie przestrzeni **przed** `bws_nowoczesne_posprzataj_proces(pid,false)` albo odmapowanie liści SHM w docelowej (nieaktywnej) przestrzeni. Gałąź pominięcia zniszczenia nie może ustawiać `oczekuje = false` bez wyrejestrowania |
| E9 diagnostyka | `VmmDiagStatystykiRamekKodu` +2 pola: odmowy licznika, nasycenia. Diagnostyczny skaner jądra (`BURSZTYN_DIAG_VMM_SELFTEST`) porównuje licznik z rzeczywistymi liśćmi |

Szacunek rozmiaru [H]: ~150–250 wierszy w `vmm.cpp` i `ramki_kodu.h`, ~20 w `scheduler.cpp`, testy hosta i
diagnostyka osobno.

---

## 5. Specyfikacja testów akceptacyjnych ZT-12 (Część 4)

**Wyrocznia (niezależna od mechanizmu).**
- Produkcja: `audytuj_globalnie` z `narzedzia/brb/audyt_tablic.py`. Czyta tablice z pamięci fizycznej przez monitor
  QEMU, liczy prawa efektywne przez wszystkie poziomy, agreguje ramki przez wszystkie przestrzenie i oznacza ramki
  U+X, które mają zapisywalny alias pod dowolnym VA.
- Testy hosta: wyrocznia w C++ przegląda atrapę wszystkich przestrzeni (jak `Atrapa` w
  `testy/test_4cs2_ramki_kodu_host.cpp`), **nie czytając** licznika ani PMM.

**Reguła wyroczni.** Wynik „brak aliasu” wolno ogłosić tylko na podstawie przeglądu tablic. Fikstura, która łamie
założenie A1 (surowy zapis PTE z pominięciem licznika), **nie może** dać PASS z argumentem „PMM by do tego nie
dopuścił”. Dopuszczalne są dwa wyniki:
- pieczęć odrzucona;
- wyrocznia zgłasza alias i test kończy się **FAIL własności**, a w testach wariantu D oczekiwanym wynikiem jest
  wykrycie przez audytor.

| ID | Przypadek | Fikstura | Oczekiwany wynik |
|---|---|---|---|
| T12-01 | prawidłowa transakcja | przydział → zapis przez HHDM → pieczęć → U+X | OK; licznik = 0 przed pieczęcią i 1 po mapowaniu U+X; wyrocznia 0 konfliktów |
| T12-02 | alias VA == PA (K15) | liść U pod VA == PA ramki | odmowa (zachowane K15) |
| T12-03 | alias pod dowolnym VA, ta sama przestrzeń | ramka ZWYKLA zmapowana RW nadzorcy pod VA_x **przez API**, potem próba `VmmZwolnijRamke`/przydziału kodu | E5/E6: odmowa; ramka nie wraca do puli |
| T12-04 | alias w innej żywej przestrzeni | jak T12-03, mapowanie U RW w klonie 2 | odmowa przydziału/pieczęci; wyrocznia 0 konfliktów U+X |
| T12-05 | alias we wspólnych mapowaniach jądra (górna połowa) | bufor grafiki / slot stosu na ramce | odmowa zwolnienia do PMM bez odmapowania; po odmapowaniu licznik 0 |
| T12-06 | dziedziczone uprawnienia rodzica | liść W = 0, pośredni W = 1 i odwrotnie; U na pośrednim po `pobierz_lub_utworz_*` | wyrocznia liczy iloczyn; liść nadzorcy pod pośrednim U/W nie staje się U |
| T12-07 | alias dużej strony | liść 2 MiB poza aliasem bezpośrednim obejmujący ramkę | tworzenie odrzucone; surowa fikstura → wyrocznia zgłasza, test FAIL własności (nie PASS) |
| T12-08 | niezwiązane ramki pod tym samym VA | VA == PA ramki X mapuje inną ramkę F (U) | brak fałszywej odmowy (jak `test_aliasy_niebedace_tozsamoscia`) |
| T12-09 | niespójna własność | surowy liść RW do ramki z licznikiem 0 (pominięcie E1) | produkcja D: pieczęć przechodzi, **wyrocznia zgłasza alias**, test oczekuje wykrycia przez wyrocznię; wariant diagnostyczny ze skanerem: odmowa |
| T12-10 | nieudana pieczęć | wstrzyknięta porażka weryfikacji | powrót do INICJALIZACJA albo KWARANTANNA; brak X nigdzie |
| T12-11 | wycofanie / kwarantanna | porażka `odpieczetuj` i licznik ≠ 0 przy zwolnieniu | KWARANTANNA; ramka poza pulą; statystyka +1 |
| T12-12 | TLB | mapowanie RW, odmapowanie, pieczęć; aktywna i nieaktywna przestrzeń | invlpg dla aktywnej, przeładowanie CR3 dla innych; sonda zapisu po pieczęci → #PF |
| T12-13 | liczniki | 120 mapowań SHM jednej ramki (15 procesów × 8), nasycenie 255 w fiksturze | brak przepełnienia; nasycenie → odmowa mapowania |
| T12-14 | zakończenie procesu | zwykłe i wymuszone (`aktywny_cr3 = false`) z SHM | F6 usunięte: żadna ramka wolna w PMM nie jest zmapowana (skan w chwili po `posprzataj` i po zniszczeniu) |
| T12-15 | zwolnienie i ponowne użycie | cykl 20× start/stop aplikacji | liczniki wracają do 0; brak ramek z licznikiem ≠ 0 w puli; wolne ramki = linia bazowa |
| T12-16 | testy wykonania + / − | `vmm_test_4cs2_sondy` | wykonanie ramki zapieczętowanej OK; zapis przez każdy alias → #PF; wykonanie ramki w INICJALIZACJA → #PF |
| T12-17 | mutacje | usunięcie każdego z E1–E8 z osobna; odwrócenie warunku E5/E6/E7 | każdy mutant wykryty przez co najmniej jeden test (T12-03..15) |
| T12-18 | zasoby i wydajność | pomiar czasu klonu i zniszczenia (`DiagOpoznieniaIrq` Site VmmClone), max IRQ-off, start aplikacji | regresja ≤ ustalony próg (decyzja D-08) |
| T12-19 | domknięcie zbioru zapisów | test statyczny w CI: zapisy PTE tylko w miejscach z §3.3 | PASS |
| T12-20 | A3 | audyt bazy: brak liści U | PASS |

**Zachowanie testów K15.** Wszystkie funkcje `testy/test_4cs2_ramki_kodu_host.cpp` (`test_przejscia`,
`test_polityka`, `test_aliasy_niebedace_tozsamoscia`, `test_tlb`, `test_aktywacja_i_rozbicia`, `test_wycofanie`,
`test_wspoldzielenie_i_procesy`, `test_ponowne_uzycie`, `test_k14_*`, `test_k15_*`) zostają bez zmian.

Jedyna przewidywana zmiana oczekiwań: atrapa `Ops` musi udostępnić licznik. Fikstury, które dziś pieczętują ramkę
z surowo wstrzykniętym liściem RW pod VA ≠ PA, będą oczekiwały odmowy (wariant ze skanerem) albo wykrycia przez
wyrocznię (produkcja D), a nie sukcesu. Każdą taką zmianę trzeba wymienić w raporcie implementacji z uzasadnieniem.

---

## 6. Kontrakt rozmiaru modułów (Część 5)

### 6.1 Rzeczywiste limity (wszystkie potwierdzone w źródłach)

| Warstwa | Limit | Źródło [F] | Zgłoszone wcześniej |
|---|---|---|---|
| BRB: pojedynczy moduł | 64 MiB | `rozruch/brb/wspolne/moduly_rozruchu.h:28` (`MODUL_MAKS_ROZMIAR`) | 64 MiB ✔ |
| BRB: suma modułów | 128 MiB | `moduly_rozruchu.h:29` (`MODULY_MAKS_LACZNIE`) | 128 MiB ✔ |
| BRB: liczba modułów | 32 | `moduly_rozruchu.h:27` | — |
| BRB: adres | koniec < `0xFFFFF000` (pola 32-bit tagu MB2 typu 3) | `moduly_rozruchu.h:31` | — |
| BRB: plik jądra ELF | 64 MiB | `elf64.h:24` | — |
| BRB: komunikat | „plik jadra przekracza limit 64 MiB” (także dla modułów) | `plik_jadra.cpp:78` | ✔ (mylący) |
| Producent galerii | suma 120 MiB, plik 64 MiB | `narzedzia/package_galeria.py:23–24` | 120 MiB ✔ |
| Producent muzyki | suma 160 MiB, plik 64 MiB | `narzedzia/package_muzyka.py:28–29` | 160 MiB ✔ |
| Skaner galerii | kontener 200 MiB, plik 64 MiB | `narzedzia/galeria_skaner.py:21–22` | — |
| Jądro: kontener BZP3 | 200 MiB, wpis 64 MiB, 256 wpisów | `jadro/fs/galeria_pak.h:29–32` | 200 MiB ✔ |
| Jądro: adapter modułów MB2 | pomija moduł > 256 MiB (D-01) | `jadro/mm/kontrakt_pamieci.h:108, 656` | — |
| Jądro: RAM-dysk PSF | 128 MiB (wspólny); rezerwa przy imporcie muzyki 24 MiB | `zarezerwowane_va.h` `RAM_DYSK_PSF_ROZMIAR`; `kernel.cpp` `REZERWA_RAM_DYSKU_MUZYKA` | — |
| Instalator: `installer.efi` / `installer.kernel` | 64 MiB | `jadro/gui/instalator.cpp:347` | 64 MiB ✔ |
| BUR v2 obraz | 128 MiB | `narzedzia/elftoburv2.py:11` | — |
| PMM | przydział < 1 GiB, śledzenie 4 GiB | `pmm.cpp:55–80` | — |

Bieżące rozmiary [F]:
- `tapety.pak` 10 977 056 B;
- `zdjecia.pak` (artefakt testowy) 5 758 561 B;
- `muzyka.pak` z 6-R wariant A 96 046 907 B, który dał FAIL (`faza-6-r-akceptacja-instalacji.md` §9).

[F] Generator `narzedzia/brb/generuj_brb_cfg6.py:18` oznacza jako opcjonalne wyłącznie `zdjecia.pak`, `muzyka.pak`
i `test8k.bmp`.

### 6.2 Rozróżnienie wielkości

| Wielkość | Definicja | Obecny limit | Proponowany kontrakt |
|---|---|---|---|
| R1 zasób | pojedynczy plik wewnątrz pakietu | 64 MiB (galeria, muzyka, jądro) | 64 MiB bez zmian |
| R2 pakiet | serializowany plik `.pak` (= moduł BRB) | 120 / 160 (producenci) vs 64 (BRB) vs 200 (jądro) | **≤ 64 MiB = `MODUL_MAKS_ROZMIAR`**, egzekwowane przy budowie |
| R3 wpis wewnętrzny | wpis tabeli BZP3 | 64 MiB | bez zmian |
| R4 suma modułów | Σ R2 wpisu BRB.CFG | 128 MiB | **≤ 128 MiB**, egzekwowane przy budowie dla każdego wpisu (Live, Instalator) |
| R5 pamięć fizyczna modułów | Σ stron (`ceil(R2/4096)`) w EfiLoaderData < 4 GiB | wynika z R4 | ≤ 128 MiB + 32 strony zaokrągleń |
| R6 bufory tymczasowe | BRB czyta bezpośrednio do bufora docelowego; jądro importuje do RAM-dysku | — | import ≤ wolne miejsce RAM-dysku − rezerwa |
| R7 całkowita pamięć rozruchu | obraz + moduły + MBI + RAM-dysk 128 MiB + sterta 16 MiB + bufory | — | ≤ RAM gościa − margines (D-03) |

### 6.3 Kontrakt jednolity (propozycja)

1. Jedno źródło prawdy: `rozruch/brb/wspolne/moduly_rozruchu.h`. Python odczytuje je przez mały parser stałych
   albo przez generowany plik `narzedzia/kontrakt_modulow.py`, a test CI sprawdza zgodność wartości.
2. Producenci (`package_galeria.py`, `package_muzyka.py`, `generujpakiet.py` tapet) odrzucają pakiet > R2 kodem
   błędu ≠ 0, zamiast tylko ostrzegać.
3. `generuj_brb_cfg6.py` i `zbuduj_iso_brb6.py` sumują R2 dla każdego wpisu i odrzucają przekroczenie R4 oraz
   liczbę > 32. Budowa ISO kończy się błędem, ISO nie powstaje.
4. Jądro: `galeria_pak.h` `MAKS_KONTENER` może zostać 200 MiB (obrona w głąb), ale dokumentacja wskazuje R2 jako
   limit wiążący.
5. **Bez podnoszenia limitów.** [W] Podniesienie R2 do 120/160 MiB wymagałoby R4 ≥ 160 MiB i pamięci gościa
   ≥ obraz + 160 MiB + RAM-dysk 128 MiB. Przy domyślnym `--pamiec 256` w `uruchom_ovmf.py:105` to niewykonalne,
   a RAM-dysk 128 MiB i tak nie przyjmie pakietu 120 MiB po imporcie.

### 6.4 Konfiguracje pamięci gościa i testy brzegowe

| Gość | Moduły ≤ 128 MiB + RAM-dysk 128 MiB + sterta 16 MiB | Ocena [W] |
|---|---|---|
| 256 MiB (`uruchom_ovmf.py` domyślnie) | > 256 MiB w najgorszym przypadku | najgorszy przypadek niewykonalny; jądro musi odmówić czytelnie albo pominąć import (do weryfikacji, [H]) |
| 512 MiB | ~272 MiB + obraz i bufory | mieści się |
| 2 GiB (sesje KVM/TCG) | mieści się | — |

Testy brzegowe (budowa, bez QEMU):

| Test | Wejście | Oczekiwane |
|---|---|---|
| B-01 | pakiet = 64 MiB − 1 B | przyjęty |
| B-02 | pakiet = 64 MiB (67 108 864 B) | przyjęty (warunek BRB: `rozmiar > maks` → odmowa, więc równość dozwolona; `plik_jadra.cpp:144`) |
| B-03 | pakiet = 64 MiB + 1 B | budowa odrzucona |
| B-04 | suma = 128 MiB | przyjęta |
| B-05 | suma = 128 MiB + 1 B | budowa odrzucona |
| B-06 | 32 / 33 moduły | przyjęte / odrzucone |
| B-07 | zasób w pakiecie = 64 MiB + 1 B | producent odrzuca |
| B-08 | stała w Pythonie ≠ stała w `.h` | test zgodności CI: FAIL |

Testy rozruchowe (kamień z QEMU, za zgodą): B-02 i B-04 na gościu 2 GiB i 512 MiB, oraz B-04 na 256 MiB jako
negatywny z oczekiwaną czytelną odmową lub pominięciem.

---

## 7. Macierz porażek modułów opcjonalnych (Część 6)

### 7.1 Stan obecny [F] (`faza_4b.cpp:95–172`)
- Moduł opcjonalny nieobecny (`BrakPliku`) → pominięcie z logiem.
- Każdy inny błąd pliku modułu opcjonalnego (w tym `ZaDuzyPlik`, `Alokacja`, `Odczyt`) → `porazka` → odmowa rozruchu.
- Przekroczenie sumy (`ZaDuzoLacznie`), zły magic, cień okna, kolizja → odmowa rozruchu niezależnie od `wymagany`.
- Zasoby wycofywane (`zwolnij_bufor_jadra`, rejestr), a 6-R potwierdził „zasoby wycofane”.

### 7.2 Proponowana polityka

Zasady:
- uszkodzenia nigdy nie traktujemy jak sukcesu;
- wymagania obowiązkowe pozostają bez zmian;
- każde pominięcie zwalnia wszystkie zasoby: strony, wpis rejestru i nie zostawia tagu MB2.

| Błąd | Moduł wymagany | Moduł opcjonalny | Uzasadnienie |
|---|---|---|---|
| brak pliku | **odmowa** | pominięcie (bez zmian) | — |
| za duży (> R2) | **odmowa** | **pominięcie** (nowe) + log + ostrzeżenie na ekranie | rozmiar to brak zgodności z kontraktem, nie uszkodzenie; budowa i tak odrzuca (§6.3) |
| przekroczona suma (R4) | **odmowa** | pominięcie tego modułu (kolejność BRB.CFG, deterministyczna) | jak wyżej |
| zniekształcony (zły magic, nagłówek BZP3) | **odmowa** | pominięcie z błędem i funkcją niedostępną; **nie** wolno przekazać jądru | treść niespójna, ale odczyt nośnika był spójny |
| błąd odczytu / `PrzedwczesnyKoniec` / `NiespojnyOdczyt` / `PlikDluzszyNizZgloszono` | **odmowa** | **odmowa** | nośnik niewiarygodny, co dotyczy też modułów obowiązkowych |
| brak pamięci (`Alokacja`) | **odmowa** | pominięcie z logiem (po pełnym zwolnieniu) | zasób opcjonalny nie może blokować rozruchu |
| błąd integralności (przyszły podpisany manifest, Faza 13) | **odmowa** | **odmowa** | możliwa manipulacja; FNV-1a jest wyłącznie diagnostyczny (`moduly_rozruchu.h:59–61`) |
| nieobsługiwany format / wersja | **odmowa** | pominięcie | — |
| sprzeczna konfiguracja (duplikat etykiety, `opcjonalny` dla modułu wymaganego przez politykę, zła ścieżka) | **odmowa** (`waliduj_opisy`) | **odmowa** | konfiguracja jest wejściem zaufanym; sprzeczność to błąd konfiguracji |
| kolizja z żywym zasobem / cień okna VA | **odmowa** | **odmowa** | błąd układu pamięci BRB, nie właściwość modułu |

Konsumenci w jądrze [F]: `kernel.cpp:1319–1328` (galeria) i `1410–1419` (muzyka) już tolerują brak modułu i
odrzucony kontener. Zasada rozdziału: BRB pomija, jądro waliduje. Obie warstwy niezależnie.

### 7.3 Proponowane komunikaty (bez implementacji)

Log szeregowy BRB (ASCII, jak obecnie):
- `[BRB] 4B modul opcjonalny pominiety: /BOOT/MUZYKA.PAK rozmiar 96046907 B > limit modulu 67108864 B`
- `[BRB] 4B modul opcjonalny pominiety: /BOOT/ZDJECIA.PAK - suma modulow przekroczylaby 134217728 B`
- `[BRB] 4B modul opcjonalny pominiety: /BOOT/ZDJECIA.PAK znieksztalcona tresc (naglowek BZP3)`
- `[BRB] 4B modul wymagany /boot/tapety.pak: blad odczytu nosnika - rozruch przerwany`

Ekran (UTF-16, polskie znaki jak w `program.cpp`):
- „Pominięto moduł opcjonalny MUZYKA.PAK: przekracza limit 64 MiB. Funkcja będzie niedostępna.”

Poprawka `plik_jadra.cpp:78`: komunikat zależny od kontekstu, „plik przekracza limit rozmiaru (64 MiB)”. Opis
`BrakPliku` dla modułów: „brak pliku”, zamiast „brak pliku jadra”.

---

## 8. Zachowanie po odmowie BRB (Część 7, ZT-04)

[F] Rzeczywiste zachowanie (`rozruch/brb/uefi/program.cpp`):
1. Odmowa ustawia `stan.status_jadra` (np. `EFI_NOT_FOUND` dla celu 8-R0, wiersze 390, 413, 442) i wypisuje komunikat
   „… Jądro nie zostało uruchomione.”
2. Stopka: „Naciśnij dowolny klawisz, aby powrócić do oprogramowania układowego. (Automatyczny powrót po N s …)”
   (wiersze 134–145).
3. `czekaj_na_klawisz` (708–750): `WaitForEvent` na klawiaturze i timerze, maksymalnie 16 pobudzeń; awaryjnie
   `Stall` + `ReadKeyStroke`.
4. Powrót z `efi_main` ze statusem: błąd jądra ma pierwszeństwo (wiersze 933, 940). Bez ConIn: oczekiwanie
   `czekanie_bez_klawiatury_s`, potem status błędu (917–921).
5. `ResetSystem` tylko na jawne polecenie z menu (wiersze 369–373).

| Opcja | Co daje | Czego **nie** daje |
|---|---|---|
| O1 zwrot statusu błędu (obecnie) | firmware odzyskuje kontrolę, użytkownik widzi komunikat | **nie zapobiega** przejściu Boot Managera do kolejnej pozycji BootOrder; zachowanie zależy od firmware (OVMF i większość implementacji próbuje następnej opcji) [H, zgodne z UEFI 2.x §3.1, do potwierdzenia cytatem] |
| O2 powrót do Boot Managera (np. `BootNext` + zwrot) | kontrolowany wybór | wymaga zapisu NVRAM, a w 8-R0 obowiązuje zakaz zapisów BRB |
| O3 kontrolowane zatrzymanie (pętla `Stall` / `ResetSystem Shutdown` po potwierdzeniu) | brak niekontrolowanego fallbacku | blokuje maszynę bez ingerencji; zła wygoda przy błędzie przejściowym |
| O4 wybór odzyskiwania (menu: ponów, wyłącz, firmware) | jawna decyzja użytkownika | wymaga UI; fallback do GRUB nadal możliwy, jeśli użytkownik wybierze firmware |

[W] Ryzyko: kolejną pozycją BootOrder może być GRUB, którego ścieżka nakłada się na ACPI NVS przy S3. Tej ścieżki
w tym kamieniu nie uruchamiano. O1 nie chroni przed tym ryzykiem.

Rekomendacja do decyzji D-05: O4 z domyślnym O3 po limicie czasu dla wpisów `Zainstalowany`. Live/ISO bez zmian
(O1). Bez zapisu NVRAM. Zachowania nie zmieniono.

---

## 9. Budżet stosu BRB UEFI (Część 8, ZT-06/07)

| Wartość | Źródło | Status |
|---|---|---|
| `sprawdz_jadro` 7328 B | 8-R0 §5.4, `-fstack-usage` w scratchpadzie | **zgłoszone, niezweryfikowane** (`.su` nie zachowane; ponowna kompilacja zabroniona w tym kamieniu) |
| `znajdz_cel_zainstalowany` 1328 B, `rozstrzygnij_stan` 1056 B | jw. | jw. |
| łańcuch 8-R0 ≈ 9,7 KiB | jw. (oszacowanie sumy) | jw. |
| jądro: limit ramki 6144 B, największa 5536 B | `.brb-build/8r0/audyt-stosu-jadra.txt` | [F] dotyczy **wyłącznie jądra** |

[F] Flagi BRB (`Makefile:3723–3729`): `-O2 -mno-red-zone -mgeneral-regs-only -fno-stack-protector
-fno-stack-clash-protection`. W budowie BRB **nie ma** `-fstack-usage`, `-Wstack-usage` ani `-Wframe-larger-than`.
Nic nie jest więc gwarantowane statycznie.

[F] Lokalne struktury z dużymi buforami:
- `Tekst` = 160 B + `size_t` (`program.cpp:86–89`), wiele egzemplarzy w `sprawdz_jadro`;
- `static CelZainstalowany cel` (program.cpp:386) jest statyczny, nie na stosie;
- bufory sektorów i ścieżek są statyczne: `g_blok`, `g_tablica` (16 KiB), `g_stan[2]`, `g_sciezka_brb`,
  `g_sciezka_dysku` (`cel_zainstalowany.cpp:13–17`).

[W] Co jest gwarantowane:
- [H] specyfikacja UEFI (x64, usługi rozruchowe) wymaga co najmniej 128 KiB stosu dla obrazu; do potwierdzenia
  dokładnym cytatem;
- firmware wykonuje wywołania usług na stosie BRB, więc część budżetu należy do firmware i jest nieznana (OVMF:
  typowo kilka KiB, [H]).

Własność buforów statycznych:
- [W] BRB jest jednowątkowy;
- [F] oba wywołania `CreateEvent` (`program.cpp:322, 714`) tworzą `EVT_TIMER` z `NotifyFunction = nullptr`, więc
  BRB nie ma callbacków;
- bufory `g_*` należą wyłącznie do `znajdz_cel_zainstalowany` i jej pomocników. Reentrancja jest niemożliwa, jeśli
  nie ma callbacków. Przeniesienie kolejnych danych do buforów globalnych **nie jest** proponowane.

**Proponowany budżet i metodyka** (do kamienia z kompilacją):
1. W budowie BRB: `-fstack-usage` i `-fcallgraph-info=su` (GCC ≥ 10) zapisywane do `.brb-build/stos/`.
2. Analiza łańcuchów istniejącym `narzedzia/analiza_stosu.py` (rozszerzonym o graf BRB):
   - najgłębsza ścieżka od `efi_main`;
   - wywołania pośrednie wyliczone jawnie (tablica funkcji i protokoły firmware jako liście z rezerwą);
   - wykrycie rekurencji (cykl = FAIL);
   - alokacje generowane przez kompilator (`dynamic` w `.su` = FAIL).
3. Budżet:
   - własny łańcuch BRB ≤ **32 KiB** (twardy limit testu);
   - pojedyncza ramka ≤ **8 KiB** (`-Wstack-usage=8192 -Werror`);
   - rezerwa dla firmware ≥ 96 KiB z gwarantowanych 128 KiB.
4. Testy mutacyjne:
   - dodanie bufora 16 KiB na stosie → FAIL budowy;
   - sztuczna rekurencja → FAIL analizy.
5. Bez zmian stosu, linkera i audytora w 6-S.1.

---

## 10. Budżet zasobów referencyjnego TCG (Część 9)

[F] Konfiguracja referencyjna: `-accel tcg` (`uruchom_ovmf.py:198`: `tcg,thread=single`; plan 6-R §8:
`thread=multi`), gość 2 GiB, 1 vCPU. Scope: MemoryHigh 2816M, MemoryMax 3G, MemorySwapMax 256M, CPUQuota 300%.
Próg MemAvailable ≥ 4096 MiB. Host: MemTotal 7 433 232 kB (≈ 7,09 GiB), swap 4 GiB, 8 CPU. QEMU 10.2.1
(pakiet `1:10.2.1+ds-1ubuntu3.3`). [F] Szczyt sesji KVM `k15-poz-2`: 489 MiB, fazy 28/484/177 MiB.

| Składnik | Najlepszy przypadek | Najgorszy przypadek | Uwagi |
|---|---|---|---|
| RAM gościa (strony dotknięte) | ~0,4 GiB (jak KVM) | 2,0 GiB | PMM przydziela < 1 GiB, ale OVMF, jądro, RAM-dysk i zerowanie mogą dotknąć więcej [H] |
| Bufor translacji TCG (`tb-size`) | ~0,1–0,3 GiB dotkniętych | ~1,0 GiB | [H] domyślne `tb-size` w QEMU ≥ 5.0 to 1 GiB albo mniej przy małej pamięci hosta; RSS rośnie leniwie; do potwierdzenia w źródłach QEMU 10.2 (bez uruchamiania) |
| Narzut QEMU (softmmu TLB, urządzenia, wątki) | ~0,15 GiB | ~0,3 GiB | [H] |
| Firmware (OVMF, pflash) | < 0,01 GiB | < 0,05 GiB | |
| Page cache obrazów w scope | ~0 (fadvise 8-R0-H) | do 0,2 GiB | `skrot_zasobooszczedny.py` ogranicza |
| Weryfikacja przed i po sesji | 28 / 177 MiB (zmierzone, KVM) | jw. | [F] |
| **Suma scope** | **~0,7–0,9 GiB** | **~3,3–3,5 GiB** | |
| Margines hosta i agenta | ≥ 1 GiB | ≥ 1 GiB | ZT-15 |

[W]
- Najgorszy przypadek przekracza MemoryMax 3G i MemoryHigh 2816M. Strażnik przerwałby sesję po ≥ 5 s dławienia.
- Szczyt KVM 489 MiB obejmuje tylko dotknięte strony gościa, bez bufora TCG, więc **nie dowodzi**, że TCG się zmieści.
- Bez zmiany `tb-size`, RAM, CPU ani limitów referencyjny TCG nie jest dowodliwie bezpieczny na tym hoście.
- Status **BLOCKED** do decyzji D-07.

Warianty (każdy **nie-referencyjny**, wymaga zgody):
- (a) `tb-size=256` + gość 2 GiB: najgorszy przypadek ~2,6 GiB;
- (b) gość 1 GiB + `tb-size=256`: ~1,6 GiB;
- (c) host z MemAvailable ≥ 6 GiB i osobną scope 4G: konfiguracja referencyjna bez zmian.

Żadna z tych zmian nie zastępuje cicho konfiguracji referencyjnej.

---

## 11. Sprawy niepowiązane, utrzymane osobno (Część 10)

| Sprawa | Fakty | Status |
|---|---|---|
| ZT-01 zapisy jądra | [F] 6611 operacji / 27 078 656 B, flush 339; 9 klastrów (576 KiB) zmienionej treści w BSP2 (LBA 1 051 392–1 052 415 i 1 134 720–1 134 847) | **Nie twierdzę**, że pozostałe zapisy są dowodliwie zbędne |
| ZT-02 reinstalacja aplikacji | osobno od ZT-01 | otwarte |
| Utrata zasilania / przerwany zapis | nieznane | otwarte, bez testu |
| Kopia qcow2 | [F] zależy od **bezwzględnej** ścieżki pliku bazowego | otwarte; przeniesienie kopii psuje łańcuch |
| ZT-10 | Faza 7 musi powiązać dysk wybrany przez BRB z BSP2 jądra (`blokowy.cpp:195–216`) | wymaganie Fazy 7, nie 6-S |

---

## 12. Dokładne proponowane modyfikacje źródeł (nie wykonane)

| ID | Plik | Zmiana | Kamień |
|---|---|---|---|
| M1 | `rozruch/brb/wspolne/moduly_rozruchu.h` | bez zmian wartości; komentarz „źródło prawdy kontraktu” | 6-S.2 |
| M2 | `narzedzia/kontrakt_modulow.py` (nowy) + test zgodności z `.h` | stałe R2/R4/liczba | 6-S.2 |
| M3 | `narzedzia/package_galeria.py:23`, `package_muzyka.py:29` | `MAKS_SUMA` → R2 = 64 MiB z kontraktu; przekroczenie = błąd | 6-S.2 |
| M4 | `narzedzia/brb/generuj_brb_cfg6.py`, `zbuduj_iso_brb6.py` | suma R4 i liczba modułów na wpis; błąd budowy | 6-S.2 |
| M5 | `rozruch/brb/uefi/faza_4b.cpp:120–160` | polityka §7.2 dla modułów opcjonalnych; pełne zwolnienie przy pominięciu | 6-S.3 |
| M6 | `rozruch/brb/uefi/plik_jadra.cpp:72–78` | komunikaty kontekstowe (§7.3) | 6-S.3 |
| M7 | `jadro/bws/scheduler.cpp:605–643` | E8: kolejność zniszczenie → sprzątanie SHM; gałąź pominięcia bez `oczekuje = false` | 6-S.4 |
| M8 | `jadro/mm/vmm.cpp` (W1, W4–W8), `ramki_kodu.h` (`pieczetuj` E7) | licznik mapowań niebezpośrednich E1–E7 | 6-S.5 |
| M9 | `jadro/mm/vmm.cpp` diagnostyka | skaner jądra (diag) i statystyki E9 | 6-S.5 |
| M10 | `testy/test_4cs2_ramki_kodu_host.cpp` + nowy `testy/test_zt12_aliasy_host.cpp` | T12-01..20 | 6-S.5 |
| M11 | CI: test statyczny zapisów PTE (T12-19) | grep listy §3.3 | 6-S.5 |

---

## 13. Kryteria akceptacji, testy negatywne, mutacje

- ZT-12: T12-01..20 PASS. Mutanty E1–E8 wykryte w 100%. `audytuj_globalnie` po sesji KVM: 0 konfliktów U+X z
  zapisywalnym aliasem we wszystkich przestrzeniach i 0 ramek wolnych w PMM z licznikiem ≠ 0 (skaner diag).
- Moduły: B-01..08 PASS; testy hosta polityki §7.2 dla każdego wiersza macierzy; mutanty: odwrócenie
  `wymagany`, pominięcie zwolnienia bufora, przepuszczenie zniekształconego modułu → wykryte.
- K15: wszystkie istniejące testy bez regresji, a zmiany oczekiwań wymienione z uzasadnieniem (§5).
- Zasoby: start aplikacji i klon procesu w granicach progu D-08; maksymalny IRQ-off nie gorszy od linii bazowej
  `DiagOpoznieniaIrq`.

---

## 14. Zależności i nierozstrzygnięte założenia

Zależności:
- 6-S.5 zależy od 6-S.4 (F6 musi zniknąć, zanim E5 zacznie odmawiać, inaczej F6 objawi się kwarantanną ramek SHM);
- 6-S.3 zależy od 6-S.2 (kontrakt stałych);
- KVM wymaga MemAvailable ≥ 4096 MiB i strażnika 8-R0-H.

Założenia nierozstrzygnięte: A1 (do zastąpienia egzekwowaniem), A3 (test T12-20), A4 (BAR-y poza RAM), F6/3
(nieosiągalność), gwarancja 128 KiB stosu UEFI (cytat), domyślne `tb-size` QEMU 10.2, zachowanie Boot Managera po
zwrocie błędu (cytat UEFI + obserwacja OVMF), zachowanie jądra na gościu 256 MiB przy module ~128 MiB.

---

## 15. Decyzje właściciela

| ID | Decyzja | Rekomendacja |
|---|---|---|
| D-01 | Architektura ZT-12 | D (licznik + audytor) |
| D-02 | Czy w produkcji włączać skaner przy pieczęci (A) | nie; tylko diagnostyka |
| D-03 | Limit R2 i R4 | R2 = 64 MiB, R4 = 128 MiB bez podnoszenia; producenci dostosowani |
| D-04 | Polityka modułu opcjonalnego | macierz §7.2 |
| D-05 | Zachowanie po odmowie BRB | O4 + domyślne O3 dla `Zainstalowany`; Live bez zmian |
| D-06 | Budżet stosu BRB | ≤ 32 KiB łańcuch, ≤ 8 KiB ramka, rezerwa firmware ≥ 96 KiB |
| D-07 | Referencyjny TCG | BLOCKED; wybór (a)/(b)/(c) |
| D-08 | Próg regresji wydajności (klon, start aplikacji, IRQ-off) | do ustalenia po pomiarze linii bazowej |
| D-09 | Kolejność kamieni §16 | jak niżej |

### 15.1. Rozstrzygnięcia właściciela (zapis po 6-S.1, przed 6-S.4; tabela powyżej bez zmian - historia)

| ID | Rozstrzygnięcie |
|---|---|
| D-01 | Opcja D **warunkowo** przyjęta jako preferowana architektura ZT-12 - wymaga dalszej weryfikacji i osobnej autoryzacji implementacji. |
| D-02 | Wyczerpujący skan tablic stron pozostaje diagnostyczny; nie wchodzi do produkcyjnej szybkiej ścieżki pieczętowania. |
| D-03 | Bez zmian: 64 MiB na moduł rozruchowy, 128 MiB łącznie, 32 moduły. |
| D-04 | Moduły opcjonalne mogą być pomijane z jawnie zatwierdzonych powodów zgodności i zasobów; wymagane mają priorytet. Błędy odczytu, integralności, sprzeczna konfiguracja i kolizje zasobów - fail-closed. |
| D-05 | Odmowa rozruchu zainstalowanego systemu: jawny wybór odzyskiwania i bezpieczne domyślne zatrzymanie; brak automatycznego powrotu do znanej niebezpiecznej ścieżki GRUB. |
| D-06 | Stos BRB: 32 KiB na pełny łańcuch, 8 KiB na funkcję, ostrzeżenie od 4 KiB (UEFI 2.11 §2.3.4: ≥ 128 KiB stosu w środowisku boot services x64). |
| D-07 | Referencyjny TCG pozostaje BLOCKED; bez zmian limitów hosta, RAM gościa i konfiguracji bufora translacji. |
| D-08 | Najpierw pomiar linii bazowej wydajności, potem licznik mapowań. Proponowane progi regresji startu aplikacji: mediana 10 %, P95 15 %, P99 20 % (z zastrzeżeniem jakości pomiaru i analizy wartości bezwzględnych). |
| D-09 | Kolejność wykonania: 6-S.4, 6-S.5a, 6-S.5b, 6-S.2, 6-S.3, 6-S.6 (identyfikatory bez zmian); 6-S.4 pierwszy. Żaden kamień poza autoryzowanym nie jest rozpoczynany bez osobnej zgody. |

Wykonanie 6-S.4: `docs/brb/faza-6-s-4-cykl-zycia-shm.md`. Pozostałe decyzje nie są implementowane w 6-S.4.

---

## 16. Sekwencja kamieni (każdy weryfikowalny osobno)

| Kamień | Zakres | Weryfikacja | QEMU |
|---|---|---|---|
| 6-S.2 | kontrakt modułów przy budowie (M1–M4) | B-01..08, testy hosta, `make` artefaktów pakietów | nie |
| 6-S.3 | polityka modułów opcjonalnych i komunikaty BRB (M5–M6) | testy hosta + mutanty; jedna sesja KVM: `muzyka.pak` 96 MB → pominięcie i pulpit | 1 × KVM |
| 6-S.4 | F6: kolejność sprzątania SHM (M7) | test hosta + sesja KVM z wymuszonym zakończeniem procesu z SHM i skanem | 1 × KVM |
| 6-S.5a | audytor i skaner diag, testy T12 jako **oczekiwane wykrycia** bez zmiany produkcji | linia bazowa: wszystkie legalne ścieżki 0 konfliktów | 1 × KVM |
| 6-S.5b | licznik E1–E7 (M8–M11) | T12-01..20, mutanty, pomiary D-08 | 1 × KVM |
| 6-S.6 | ZT-04 (D-05), narzędzia stosu (D-06), decyzja TCG (D-07) | według decyzji | według decyzji |

---

## 17. Ograniczenia tego kamienia

- Brak kompilacji, budowy BRB/ISO i QEMU.
- Wartości stosu BRB i założenia [H] nie zostały zweryfikowane.
- Szacunki pamięci i czasu w §4 i §10 to rzędy wielkości z analizy kodu, nie pomiary.
- Nie zmieniono kodu produkcyjnego, testów, infrastruktury zasobów, kolejności faz ani gałęzi. Brak commitów.

> TWIERDZENIE TO NIE DOWÓD. LOGIKA PRZED TECHNOLOGIĄ.
