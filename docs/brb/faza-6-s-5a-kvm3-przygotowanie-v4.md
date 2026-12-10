# Faza 6-S.5a-KVM3-V4 — analiza przyczyny #PF sesji KVM-3 v3, relokacja bufora diagnostycznego, bramka granicy obrazu

Status: **PRZYGOTOWANE (weryfikacja hostowa) — OCZEKUJE NA AKCEPTACJĘ WŁAŚCICIELA.** QEMU/KVM/TCG nie były uruchamiane w
tej fazie. Autoryzacja sesji KVM-3 v3 została zużyta; nowa sesja wymaga osobnej, jawnej autoryzacji. Faza 6-S.5a i ZT-12
pozostają **otwarte**. Raporty historyczne (`faza-6-s-5a-kvm3-przygotowanie-v3.md`, `faza-6-s-5a-akceptacja-natywna-kvm3.md`)
i wszystkie dowody v1/v2/v3 zachowane bez zmian.

Zasady: CLAIM IS NOT PROOF · CORRELATION IS NOT ROOT CAUSE · IMAGE FILE SIZE IS NOT LOADED IMAGE SIZE · HOST PASS IS NOT
NATIVE PASS · DIAGNOSTIC FAILURE DOES NOT PROVE PRODUCTION SAFETY · INCOMPLETE IS NOT PASS · PRESERVE EVIDENCE.

Klasyfikacje: PASS / FAIL / BLOCKED / PARTIAL / UNKNOWN / NOT RUN.

## 1. Stan bazowy i dowody

| Element | Wartość |
|---|---|
| Gałąź | `feature/bootloader` |
| HEAD | `b7f65e2132fc86f895c1960e3640464971d0256b` (= oczekiwana baza narzędzi) |
| Baza produkcyjna IST (źródło budowy) | `63c3f30549e1c7fc147a288201c1f537ae2bdfaa`; `git diff HEAD -- jadro rozruch sterowniki programy Makefile jadro/arch/linker.ld` = puste |
| ELF produkcyjny IST | `dff9e44fc6f252ed…` — bez zmian |
| Nowy katalog dowodów | `.brb-build/6s5a-kvm3-v4/` |
| Zachowane | `.brb-build/6s5a-kvm3-p/` (ELF v3 `8badc32d…`, ISO `3428a9ed…`, kontrakty, manifest), `.brb-build/6s5a-kvm3/sesja-v3/kvm-3/` (com1.log, `sesja-10339479.json`, polecenie, kopia narzędzi, OVMF_VARS, pusty qemu.log), `obciazenia/kvm-3-v3.*`, artefakty diag v1/v2 |
| Nieudana próba budowy v4 #1 | zachowana: `.brb-build/6s5a-kvm3-v4/diag-v4-proba1-blad-linkera/` (§6.1) |

Zmiany KVM3-P (z poprzedniej fazy, niezatwierdzone) oraz V4 — inwentarz w §11.

## 2. Rekonstrukcja #PF sesji KVM-3 v3 — przyczyna źródłowa

**Klasyfikacja: USTALONA na podstawie dowodów statycznych (dokładny ELF v3 + kod produkcyjny + odtworzenie hostowe);
elementy wyłącznie runtime — UNKNOWN (§2.4).** Żadna VM nie była uruchamiana w celu rekonstrukcji.

### 2.1 Fakty z sesji
`#PF`, kod błędu `0x2` (zapis, strona nieobecna, tryb nadzorcy), `RIP 0x1549B8`, `CR2 0xFFFF800000E4B000`,
`RSP 0xA1B5D0`, `[RSP+8] = 0x1597F9`. Brak w COM1: `[VMM] przestrzen jadra …`, `[BOCHS VBE]`.

### 2.2 Symbolizacja i stos (bez założenia, że wartości stosu są adresami powrotu)
- `0x1549B8` ∈ `ZwolnijRamke` (0x1544a0): pętla zerowania ramki przez HHDM (pmm.cpp, blok `#ifndef BURSZTYN_PMM_HOST_TEST`
  ok. l. 2092–2105 w 63c3f30).
- `CR2 − HHDM = PA 0xE4B000`. W VA jest to **wyłączny koniec okna obrazu** v3 (`__kernel_end`), ale zapis dotyczy
  **PA** 0xE4B000 przez HHDM; obraz v3 leży fizycznie pod 0x7D0B4000. Zbieżność liczbowa VA-końca i PA ramki wynika z
  rezerwacji PMM (§2.3 krok 5), nie z odwołania do obrazu.
- Prolog `ZwolnijRamke` = 6×push + `sub 0x48` = 0x78 B → prawdziwy adres powrotu leży pod `RSP+0x78` (nieprzechwycony →
  **UNKNOWN**). `0x1597F9` pod `RSP+8` to **resztka** ramki `VmmMapujNowaStroneJadra` (prolog 4×push + `sub 0x48` = 0x68):
  adres powrotu z wywołania destruktora `BlokadaVMM` przy wczesnym `return false` — pozostaje dokładnie pod `RSP+8`, gdy obie
  funkcje są kolejno wywoływane z tej samej ramki wołającego. `stack[7]` = kanarek.
- Deasemblacja `bufory_grafiki_inicjalizuj` (0x110e40): `call 0x1534a0` (ZaalokujRamke) → `call 0x159750`
  (VmmMapujNowaStroneJadra, `rdi=0xffff900000000000`) → `test al; je` → `call 0x1544a0` (ZwolnijRamke). Jedyny wzorzec
  zgodny z resztką i z `CR2`.

### 2.3 Łańcuch przyczynowy
1. Okno VA obrazu v3 = [0x100000, 0xE4B000) przekracza `KERNEL_MAX_END_ALLOWED` = 0xE00000 (`jadro/mm/pamiec.h:78`,
   = `RING3_BASE` 0x1000000 − `KERNEL_RING3_GUARD_MIN` 0x200000).
2. `vmm.cpp:239` `MAKS_PT_OKNA_OBRAZU = 8`. `ObrazJadra::zbuduj_dolne_4gib` potrzebuje jednej PT 4K na każdy region 2 MiB
   przecięty przez okno (oraz regiony brzegowe podkładu PA). Odtworzenie kodem produkcyjnym (`testy/odtworzenie_pf_kvm3v4_host.cpp`,
   `.brb-build/6s5a-kvm3-v4/odtworzenie/`, obciążenie `kvm3v4-odtworzenie-1`, oba PA bazowe 0x7D0B4000 / 0x7D10A000):

   | Artefakt | ELF | `__kernel_end` | `zbuduj_dolne_4gib` (pula 8) | potrzebne PT |
   |---|---|---|---|---|
   | prod IST | dff9e44f | 0xD99000 | true | 8 |
   | diag v1 (oba egzemplarze: 4ad44511, e5ee51da wykonany w KVM-2) | | 0xDF8000 | true | 8 |
   | diag v2 | 28af62f9 | 0xE4A000 | **false** | 9 (dodatkowy region 0xE00000) |
   | diag v3 | 8badc32d | 0xE4B000 | **false** | 9 |
   | **diag v4** | b200e7b4 | **0xDFB000** | **true** | 8 |
3. `przygotuj_mapowania_jadra()` zwraca false → `InicjalizujVMM` (vmm.cpp ok. l. 2682) **cicho** wraca: brak wypisu
   „[VMM] przestrzen jadra”, `vmm_zainicjalizowany = false`, CR3 pozostaje na tablicach przejściowych BRB, które mapują
   tylko okno obrazu i jawne zakresy tożsamościowe — **bez HHDM** (`plan_przejscia.h`).
4. Rozruch trwa dalej; `InicjalizujGrafike` → `bufory_grafiki_inicjalizuj()` (`sterowniki/grafika/grafika.cpp:3658`, przed
   `bochs_wykryj` — stąd brak „[BOCHS VBE]”).
5. `ZaalokujRamke()` zwraca **0xE4B000**: PMM (etap rezerwacji obrazu nietożsamościowego) rezerwuje PA
   [va_poczatek, va_poczatek+rozmiar) = [0x100000, 0xE4B000), kursor startuje od 1 MiB → pierwsza wolna ramka = 0xE4B000.
6. `VmmMapujNowaStroneJadra` → wczesne `return false` (`!vmm_zainicjalizowany`) → `ZwolnijRamke(0xE4B000)`.
7. Zerowanie przy zwalnianiu sprawdza tylko `numer_ramki < ROZMIAR_MAPOWANIA_FIZYCZNEGO/strona && !zakresy_hhdm_przepelnione`
   (księgowość PMM), **nie** faktyczne mapowanie w aktywnym CR3 → zapis pod HHDM+0xE4B000 przy tablicach BRB → `#PF` (0x2).

### 2.4 UNKNOWN (nieodtwarzalne bez wykonania)
1. Dokładny adres powrotu pod `RSP+0x78` (nie przechwycony).
2. Że 0xE4B000 był **pierwszym** przydziałem od inicjalizacji PMM (zgodne z CR2 i kursorem, nie udowodnione).
3. `PobierzAktualnePML4()` zwraca niezerowy wskaźnik przy CR3 BRB (wnioskowane z braku wcześniejszego błędu).

## 3. Kontrakt granicy obrazu

| Element | Wartość / miejsce |
|---|---|
| `RING3_BASE` | 0x1000000 (`pamiec.h:76`, static_assert l. 89) |
| `KERNEL_RING3_GUARD_MIN` | 0x200000 (`pamiec.h:77`, static_assert ≥ 2 MiB l. 90) |
| `KERNEL_MAX_END_ALLOWED` | `RING3_BASE − KERNEL_RING3_GUARD_MIN` = 0xE00000 (`pamiec.h:78`, static_assert l. 91) |
| `__kernel_start` / `__kernel_end` | symbole linkera; `__kernel_end` = koniec `.bss` zaokrąglony do strony |
| Asercje linkera | `jadro/arch/linker.ld:595` `__kernel_end <= 0x01000000 − 0x00100000` (**15 MiB**, margines 1 MiB); l. 477 `≤ 4 GiB` |

Dlaczego obrazy v2/v3 zostały zaakceptowane: (a) linker sprawdza 15 MiB, a nie architektoniczne 14 MiB z `pamiec.h` —
0xE4B000 < 0xF00000; (b) W^X (4C-S) i R1B sprawdzają uprawnienia segmentów i kontrakt wejścia, nie granicę względem Ring 3;
(c) `KERNEL_MAX_END_ALLOWED` jest stałą C++ bez żadnego sprawdzenia `__kernel_end` w czasie budowy (static_asserty dotyczą
tylko stałych). Rozmiar pliku jest mylący: stripped v3 i v4 mają **identyczny** rozmiar 9 214 064 B, a obrazy różnią się
o 320 KiB BSS.

| Wielkość | v3 | v4 |
|---|---|---|
| PT_LOAD RW filesz / memsz | 0x706680 / **0xB88810** | 0x706680 / **0xB38810** |
| koniec PT_LOAD (p_vaddr+p_memsz) | 0xE4A810 | 0xDFA810 |
| zaokrąglony do strony = `__kernel_end` | 0xE4B000 | 0xDFB000 |
| margines do 0xE00000 | −307 200 B | **+20 480 B** |

Ustalenia hardeningowe produkcji (**udokumentowane, NIE poprawiane** w tej fazie — zakaz zmian produkcyjnych):
1. **H1** `InicjalizujVMM` przy porażce `przygotuj_mapowania_jadra()` wraca cicho (fail-open) zamiast zatrzymać system.
2. **H2** asercja linkera 15 MiB jest słabsza niż kontrakt 14 MiB z `pamiec.h`; należy wyprowadzić ją z tej samej wartości
   (np. symbol `KERNEL_MAX_END_ALLOWED` w linker.ld lub bramka poniżej).
3. **H3** `MAKS_PT_OKNA_OBRAZU = 8` ma **zerowy margines** już dla produkcji (8/8) i dla v1/v4.
4. **H4** zerowanie w `ZwolnijRamke` polega na księgowości HHDM PMM, nie na stanie aktywnych tablic.
5. Rekomendacja: włączyć `granica_obrazu_kvm3v4.py` (lub jego odpowiednik) do produkcyjnego Makefile po linkowaniu
   i przed pakowaniem — **wyłącznie za osobną decyzją właściciela**.

## 4. Relokacja bufora zdarzeń (tylko diagnostyczna, `BURSZTYN_DIAG_6S5A_R4`) — PASS (host), NOT RUN (natywnie)

Pliki: `narzedzia/fixtures/diag6s5a_r4/diag6s5ar4_epoki.h`, `zastosuj_latke_r4.py` (stosowana wyłącznie na izolowanej kopii).
Semantyka epok, 8192 rekordy × 40 B, klasy zdarzeń PMM/VMM, przejście TYLKO_STAN po K5 i 12 punktów — **bez zmian** względem v3.

- **Deskryptor** `g_diag6s5ar4_deskryptor` (`.bss`, 256 B, wyrównany do 64): pola v3 bez tablicy rekordów +
  `stan_alokacji` (BRAK 0 / GOTOWY 1 / BLAD 2), `kod_bledu`, `rozmiar_rekordu`, `pa_magazynu`, `magazyn` (VA HHDM),
  `rozmiar_magazynu`, `strony_magazynu`. Każde przesunięcie zabezpieczone `static_assert` i potwierdzone DWARF artefaktu.
- **Magazyn** `Diag6s5aR4Magazyn` = 327 680 B = **dokładnie 80 ramek**, poza obrazem.
- **Alokacja jednorazowa** w `diag6s5ar4_uzbroj()` (bezpośrednio przed `Diag6s5a::przebieg()`, późny rozruch), IF=0,
  rejestrator **nieuzbrojony** przez cały czas (brak rekursji: używane jest wewnętrzne, nierejestrujące ciało
  `ZaalokujCiagleRamki`; nowego alokatora nie ma):
  1. wymagane `pmm_zainicjalizowany` i `diag6s5ar4_vmm_gotowy()` (akcesor tylko do odczytu dodany do **kopii** vmm.cpp) — inaczej kod 1;
  2. 80 ramek ciągłych — brak → kod 2;
  3. `FizycznyZakresDoWirtualnego(pa, 327680) == BAZA_MAPOWANIA_FIZYCZNEGO + pa` — inaczej kod 3;
  4. dla **każdej** strony `VmmDiagEfektywneMapowanie(PobierzAktualnePML4(), va)`: obecna, nadzorca, zapis, NX (gdy
     `VmmNxGotowy()`), translacja == pa+i·4096 (także liście 2M/1G) — inaczej kod 4;
  5. zerowanie przez HHDM; publikacja pól → bariera → `GOTOWY` → bariera → `uzbrojony = 1`.
  Porażka po alokacji: ramki zwracane **przed** publikacją (deskryptor nigdy na nie nie wskazał; jedyny alias to stały HHDM),
  `BLAD` + kod, rejestrator wyłączony. Ponowne uzbrojenie → `BLAD` kod 5, bez drugiej alokacji. Magazyn nigdy nie jest
  zwalniany ani zmieniany. Brak alloc/free w ścieżce zapisu rekordu. COM1: jedna linia
  `[6S5A-R4] magazyn zdarzen: GOTOWY …` albo `… BLAD ALOKACJI - rejestrator nieuzbrojony (brak akceptacji)`.
- **Narzut**: statyczny `.bss` −327 616 B (0x500C0 → 0x100), `__kernel_end` −0x50000; kod +672 B `.text`, +160 B `.rodata`;
  runtime 80 ramek PMM (327 680 B), **0** nowych tablic stron (istniejące mapowanie HHDM, weryfikowane w gościu); ramki funkcji
  rejestratora ≤ 160 B.
- Porażka alokacji ⇒ brak magazynu w migawce ⇒ historia **NIEKOMPLETNA** ⇒ blokada akceptacji (nie „zero zdarzeń”).

## 5. Migawka i atrybucja (format 4) — PASS (host)

- `uklad_jadra_kvm3.py`: format 4 wykrywany po `T diag6s5ar4_uzbroj` (oba rejestratory v3+v4 → błąd); typy `Diag6s5aR4*`
  z DWARF; `pojemnosc = sizeof(Magazyn)/sizeof(Zdarzenie)`, `strony = ceil(/4096)`; rozmiar symbolu deskryptora == sizeof.
  Układ v4: `uklad_sha256 = 522d381e37118bbd…`, braki []. Układy v2/v3 bez zmian.
- `migawka_6s5a.py`: obszar `diag-zdarzenia` (deskryptor 256 B) + nowy **`diag-magazyn`** czytany fizycznie **dopiero po**
  `magazyn_v4()`: długość deskryptora, `GOTOWY` i kod 0, uzbrojony, rozmiar/strony/pojemność/rozmiar rekordu == układ
  artefaktu, pa ≠ 0, wyrównany, < MAKS_PHYS, koniec ≤ MAKS_PHYS, VA == HHDM+pa i kanoniczny (nowy predykat
  `va_kanoniczny`; `A.kanoniczny` rozszerza znak i nie sprawdza). Magazyn jest źródłem **wymaganym** dla formatu 4;
  schemat długości z układu. v1–v3 bez zmian.
- `atrybucja_tablic_6s5a.py`: format 4 dzieli logikę epok z v3 (magia/wersja v4) + `kontrola_magazynu_v4` dla **obu**
  migawek: niezależne przejście tablic migawki od CR3 z rejestrów (uprawnienia **efektywne**: AND U/W, OR NX; NX wymagany
  przy EFER.NXE), translacja każdej z 80 stron, własność PMM każdej ramki (dostępna i niewolna), ten sam pa w parze,
  rekordy czytane **z magazynu**. Bez wyjątku dla ramek diagnostycznych. 12 punktów kontrolnych zachowanych.

## 6. Bramka granicy obrazu — PASS

`narzedzia/brb/granica_obrazu_kvm3v4.py` (włączona do manifestu narzędzi). Limit **wyprowadzany ze źródła**
(`RING3_BASE − KERNEL_RING3_GUARD_MIN`, potwierdzony static_assert; brak stałej w narzędziu — test G0b). Własny parser ELF
(bez nm): PT_LOAD z **p_memsz**, zaokrąglenie do strony, przepełnienia, nachodzenie segmentów, zakresy pliku; symbole
`__kernel_start`/`__kernel_end` (dokładnie jedna definicja, `SHN_UNDEF` = brak), start == min p_vaddr, koniec wyrównany,
`__kernel_end ≥` koniec PT_LOAD. Kody: 0 PASS / 1 FAIL / 2 BŁĄD WEJŚCIA (nigdy PASS).

| Artefakt | Wynik | `__kernel_end` | margines |
|---|---|---|---|
| prod IST dff9e44f | PASS | 0xD99000 | 421 888 B |
| diag v1 4ad44511 / e5ee51da | PASS / PASS | 0xDF8000 | 32 768 B |
| diag v2 28af62f9 | **FAIL** | 0xE4A000 | −303 104 B |
| diag v3 8badc32d | **FAIL** | 0xE4B000 | −307 200 B |
| **diag v4 b200e7b4** | **PASS** | 0xDFB000 | 20 480 B |

Integracja: `diag-v4/buduj_diag.sh` uruchamia bramkę granicy **i** bramkę planu tablic okna obrazu (pula
`MAKS_PT_OKNA_OBRAZU` czytana ze źródła kopii) **przed** okrojeniem i ISO; porażka = BLOCKED, brak ISO. Produkcyjny
Makefile/linker bez zmian. Uwaga: bramka granicy sama nie wykrywa wyczerpania puli PT (v1 i v4 mają PT 8/8) — dlatego druga bramka.

### 6.1 Budowa v4, próba 1 — FAIL (zachowana)
Linkowanie: `undefined reference to vmm_zainicjalizowany` (zmienna w przestrzeni anonimowej vmm.cpp). Poprawka: akcesor
`diag6s5ar4_vmm_gotowy()` w kopii vmm.cpp (tylko odczyt). Katalog próby przeniesiony do `diag-v4-proba1-blad-linkera/`.

## 7. Kod wyjścia adaptera (`sesja_kvm3_6s5a.py`, kvm3-3) — PASS (host)

Przyczyna niespójności v3: `return 1`/`return 4` w bloku `try` omijały kod policzony w `finally` (JSON 2, proces 1).
Teraz: wczesne zakończenia → `PrzerwanieSesji` (przez `finally`); wyjątki wewnętrzne, `KeyboardInterrupt`, SIGTERM
(`Przerwano`) przechwytywane i zapisywane w JSON; finalizacja chroniona (`wyjatek_finalizacji`); odmowy przed sesją →
`odmowa()` drukuje JSON z tym samym kodem; globalne opakowanie `main()` → JSON + 2. Kody: 0 przechwycenie kompletne
(nie akceptacja), 2 NIEKOMPLETNA, 4 odmowa/KVM nieaktywne, 10 próba na sucho. **QEMU kod 0 ≠ sukces** (K8).
Testy K1–K14 (atrapy QMP/Popen/blokady): rozruch nieudany (przypadek v3), KVM nieaktywne, limit rozruchu, wyjątek QMP,
przerwanie, brak punktów, QEMU 0, błąd finalizacji, bramka zasobów, tożsamość, kontrakt, wyjątek globalny — wszędzie
kod procesu == `kod_wyjscia` JSON sesji == JSON stdout.

## 8. Testy i mutacje — PASS (z udokumentowanymi mutantami równoważnymi)

Wszystko pod uruchamiaczem (768M/1G/swap 0), sekwencyjnie.

| Zestaw | Wynik |
|---|---|
| `testy/test_kvm3v4.py` (G/D/U/K) | **114 ok / 0 fail** (przebieg r5; r1–r4: błąd fikstury VA, regex nagłówka — poprawione, zachowane) |
| `test_epoki_kvm3p.py` | 99/0 (także po zmianie manifestu) |
| `test_sesja_kvm3_6s5a.py` / `test_aud_r_6s5a.py` / `test_migawka_6s5a.py` | 57/0, 99/0, 45/0 |

Kampanie v4 (`narzedzia/brb/mutanty_kvm3v4.py`, `testy/mutant_modulu_kvm3v4.py`):

| Kampania | Seria 1 | Seria 2 (po uzupełnieniu testów) |
|---|---|---|
| magazyn-mig (15) | 14 | 14 — MG10 równoważny |
| magazyn-atr (21) | 20 (MA13) | **21** |
| granica (20) | 17 | 18 — GR4, GR11 równoważne |
| sesja-v4 (15) | 10 + 2 limit czasu (SV14/15) | **15** |
| uklad-v4 (5) | 2 | **5** |

Równoważne: **MG10** (koniec ≤ MAKS_PHYS wynika z VA == HHDM+pa i kanoniczności ⇒ pa < 2^47); **GR4** (efektywny = symbol
jest równoważny przy obecnym sprawdzeniu `__kernel_end ≥ koniec PT_LOAD`); **GR11** (przepełnienie p_vaddr+p_memsz zawsze
wychwytuje sprawdzenie zaokrąglenia ≥ 2^64). Seria 1 i jej ocalałe zachowane (`mutanty-1-*`).
Powtórzone kampanie KVM3-P dotknięte zmianami (wzorce dostosowane do bieżących źródeł): epoki 34/35 (AE2 — równoważny,
jak w v3), sesja-p 12/12, kontrakt-v2 11/11, generator 1/1, narzędzia 6/6.

## 9. Budowa diag v4 — PASS (host)

`git archive 63c3f30` + nakładki `diag6s5a` i `diag6s5a_r4` (v2/v3 nie stosowane), GCC 13, `-j1`,
`-DBURSZTYN_DIAG_SHM_6S4=1 -DBURSZTYN_DIAG_6S5A=1 -DBURSZTYN_DIAG_6S5A_R4=1`; 173 s, szczyt 336 MiB; ostrzeżenia 29 = 29 (v3).

| Artefakt | SHA-256 |
|---|---|
| ELF `diag-v4/diag-src/system_operacyjny.bin` (14 672 432 B) | `b200e7b4e765ea0241414b9dc80d7bc7562b63b47d6950b1ebc502410274d75e` |
| stripped `diag-v4/iso/jadro-diag-kvm3.stripped` (9 214 064 B) | `8cda6950edc76389ab3fe8a2cae3c63d68d033ab7c07b5ef89eb4a358171b5e4` |
| ISO `diag-v4/iso/BursztynOS-BRB-kvm3-diag-v4.iso` | `11ceb814d04a35715e2f37791abc697fb1793d693b1a97a195add6c731f67a5e` |
| EFI `.brb-build/uefi/brb-x64.efi` | `6aaf8dd2…a736` (bez zmian) |
| układ `uklad-kvm3-diag-v4.json` | `uklad_sha256 522d381e37118bbd61722d5b41cf0c411a4759253c54e9e70a92438caa35c020` |
| manifest instrumentacji | `12b68fe1d323486f…53d` |
| manifest narzędzi `kontrakt/manifest-narzedzi.json` (17 plików, + bramka granicy) | `7b19f7995a4538ca…070` |
| kontrakt `kontrakt/kontrakt-kvm-3-v4.json` (sesja **kvm-3-v4**, v2, plan 11×PELNY + TYLKO_STAN) | `32e397e1805c1e9d…387` |
| kontrakt próby `kontrakt-proba-na-sucho-v4.json` | `93c322b49df5be06…cda` |

Pełne skróty: `.brb-build/6s5a-kvm3-v4/tozsamosci-v4.txt`. Weryfikacja (obciążenie `kvm3v4-weryfikacja`): bramka granicy
PASS (margines 20 480 B do 0xE00000); plan PT okna obrazu true (8/8) dla obu PA bazowych; układ rc 0; **W^X** 124/0;
**R1B** PASS=201 FAIL=0, skan 0; **audyt stosu** SUKCES, max ramka 5536 B < 6144, ostrzeżenia > 3072 B: 39 (= v3).
Próba na sucho: **kod 10**, tożsamość ZGODNA, narzędzia ZGODNE, QEMU nie uruchomione. Kontrakt v3 nie jest używany.

## 10. Procedura następnej sesji natywnej (KVM-3 v4) — NIE URUCHOMIONO

Warunki: (1) pisemna akceptacja tego raportu **i osobna autoryzacja jednej sesji**; (2) `MemAvailable ≥ 4096 MiB`
(w chwili raportu ≈ 5050 MiB — wartość chwilowa); (3) brak innego obciążenia uruchamiacza i działającego QEMU;
(4) drzewo zgodne z manifestem (zmiana dowolnego z 17 plików → kod 4; przy commicie narzędzi wygenerować kontrakty
ponownie: `.brb-build/6s5a-kvm3-v4/kontrakt.sh`); (5) `.brb-build/6s5a-kvm3/sesja-v4` nie istnieje; nowy id obciążenia.

Preflight (bezpośrednio przed startem):
```
cd /home/programista-art/Pulpit/Bursztyn/BursztynOS
V=.brb-build/6s5a-kvm3-v4; D=$V/diag-v4
sha256sum -c $V/tozsamosci-v4.txt
python3 -I narzedzia/brb/granica_obrazu_kvm3v4.py $D/diag-src/system_operacyjny.bin --pamiec-h jadro/mm/pamiec.h; echo granica=$?   # wymagane 0
grep MemAvailable /proc/meminfo
```
Start (KVM jedynym akceleratorem, bez COM2, 2048 MiB, 1 vCPU — profil adaptera; strażnik zasobów w trybie `--qemu`;
budżet wewnętrzny 300 s):
```
timeout 420 python3 -I narzedzia/brb/uruchom_obciazenie.py --id kvm-3-v4 --katalog .brb-build/6s5a-kvm3/obciazenia \
  --qemu --memory-high 2816M --memory-max 3G --swap-max 256M --cpu-quota 300% --limit 400 -- \
  python3 -I narzedzia/brb/sesja_kvm3_6s5a.py --kontrakt $V/kontrakt/kontrakt-kvm-3-v4.json \
    --iso $D/iso/BursztynOS-BRB-kvm3-diag-v4.iso --elf $D/diag-src/system_operacyjny.bin \
    --stripped $D/iso/jadro-diag-kvm3.stripped --efi .brb-build/uefi/brb-x64.efi \
    --uklad $D/uklad-kvm3-diag-v4.json --katalog .brb-build/6s5a-kvm3/sesja-v4 --wykonaj-kvm3
echo kod=$?
```
Kody: 0 przechwycenie kompletne (nie akceptacja), 2 NIEKOMPLETNA, 4 odmowa / KVM nieaktywne, 5 blokada uruchamiacza.
Dowód wczesnego rozruchu: `com1.log` sesji (ograniczony budżetem) — wymagane linie `[VMM] przestrzen jadra`
i `[6S5A-R4] magazyn zdarzen: GOTOWY`; ich brak = NIEKOMPLETNA. Rejestrów CPU przy wyjątku przed K0 adapter nie
przechwytuje (PARTIAL — dostępne tylko to, co jądro wypisze na COM1). Następnie offline atrybucja 11 par migawek
(jak w v3 §10, z kontraktem v4); K0…K5 → WYJASNIONE z historią KOMPLETNA i weryfikacją magazynu; K5→K6 co najwyżej
WYJASNIONE-STANOWO. Każde NIEKOMPLETNE/NIEWYJASNIONE blokuje akceptację; bez powtórek bez decyzji właściciela.

## 11. Inwentarz zmian (bez commitu)

| Plik | Zmiana V4 |
|---|---|
| `narzedzia/fixtures/diag6s5a_r4/diag6s5ar4_epoki.h` | nowy — deskryptor + magazyn, static_assert każdego pola |
| `narzedzia/fixtures/diag6s5a_r4/zastosuj_latke_r4.py` | nowy — łatka v4 (alokacja transakcyjna, akcesor VMM, wypis COM1) |
| `narzedzia/brb/granica_obrazu_kvm3v4.py` | nowy — bramka granicy obrazu |
| `narzedzia/brb/uklad_jadra_kvm3.py` | format 4 |
| `narzedzia/brb/migawka_6s5a.py` | `magazyn_v4`, `va_kanoniczny`, obszar `diag-magazyn` |
| `narzedzia/brb/atrybucja_tablic_6s5a.py` | format 4, `efektywne_mapowanie`, `kontrola_magazynu_v4` |
| `narzedzia/brb/sesja_kvm3_6s5a.py` | kvm3-3: jeden autorytatywny kod wyjścia |
| `narzedzia/brb/kontrakt_kvm3_6s5a.py` | format 4 wymaga kontraktu v2 |
| `narzedzia/brb/manifest_narzedzi_kvm3p.py` | bramka granicy w punktach wejścia |
| `narzedzia/brb/mutanty_kvm3p.py` | wzorce dostosowane do bieżących źródeł |
| `narzedzia/brb/mutanty_kvm3v4.py`, `testy/mutant_modulu_kvm3v4.py`, `testy/test_kvm3v4.py` | nowe |
| `testy/mutant_modulu_kvm3p.py` | znacznik adaptera kvm3-3 |
| `testy/fikstura_kvm3.py` | układ/model formatu 4 (magazyn w RAM, HHDM, PMM) |
| `testy/odtworzenie_pf_kvm3v4_host.cpp` | nowy — odtworzenie planu PT kodem produkcyjnym |
| `docs/brb/faza-6-s-5a-kvm3-przygotowanie-v4.md` | ten raport |

Kod produkcyjny jądra, PMM/VMM, linker, Makefile, układ Ring 3, margines ochronny, SHM, IST, scheduler, konsola BRB,
Tarcza, PZB, instalator, aktualizacje — **bez zmian**. Brak commitów, gałęzi, push.

## 12. Podsumowanie klasyfikacji

| Pozycja | Klasyfikacja |
|---|---|
| Przyczyna źródłowa #PF v3 | USTALONA (statycznie); 3 elementy UNKNOWN (§2.4) |
| Kontrakt granicy / wyjaśnienie akceptacji v2/v3 | PASS (udokumentowane); hardening H1–H4 — otwarte, poza zakresem |
| Relokacja bufora | PASS (host: budowa, DWARF, testy, mutacje); NOT RUN natywnie |
| Migawka / atrybucja format 4 | PASS (host) |
| Bramka granicy obrazu | PASS (prod/v1 PASS, v2/v3 FAIL, v4 PASS) |
| Kod wyjścia adaptera | PASS (host, atrapy) |
| Budowa v4 + W^X + R1B + stos | PASS (próba 1 FAIL — zachowana) |
| Sesja natywna KVM-3 v4 | NOT RUN — wymaga osobnej autoryzacji |
| Faza 6-S.5a, ZT-12 | **otwarte** |

Ograniczenia: rejestrator v4 nie był wykonany (pierwsza sesja jest jego pierwszym testem w gościu); margines obrazu v4
to tylko 20 KiB, a pula PT okna 8/8 — dalszy wzrost instrumentacji wymaga ponownego przejścia obu bramek; host PASS nie
jest natywnym PASS.
