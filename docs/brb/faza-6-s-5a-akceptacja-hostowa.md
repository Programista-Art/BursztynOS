# Faza 6-S.5a — końcowa bramka akceptacji hostowej

Data: 2026-12-07. Zakres: bramka wejścia obciążenia (wyścig startu), semantyka powrotu do Ring 3 po nierozstrzygniętym
wycofaniu `shm_map` (fail-stop), spójność rekordów SHM, architektoniczna walidacja tablic stron w audytorze (IA-32e,
zweryfikowane metadane CPU), budżet pamięci audytora, inwentarz ścieżek mapowań, kontrakt wyliczenia korzeni,
kampanie mutacji, regresje hosta i plan końcowej akceptacji natywnej (NIE wykonany).

**Faza 6-S.5a pozostaje NIEUKOŃCZONA. ZT-12 pozostaje OTWARTE. Referencyjny TCG pozostaje BLOCKED. Faza 6-R: PARTIAL.
Pełna Faza 8: niezaimplementowana. Gotowość produkcyjna: niepotwierdzona.** Świeża budowa produkcyjna: **NOT RUN**.
QEMU/KVM: **NOT RUN**. Bez commitów, bez zmian gałęzi.

## 1. Zweryfikowana linia bazowa

| Element | Stan (sprawdzony poleceniami git, nie z pamięci) |
|---|---|
| gałąź | `feature/bootloader` |
| HEAD | `67d02df2e032cdc4fe225c98f4a27ef7c55bbf93` (= `origin/feature/bootloader`, zsynchronizowane) |
| commit 6-S.5a-SHM | `6d65656` (właściciel zatwierdził 6-S.5a-SHM; `3e8a96b` NIE jest już HEAD) |
| commit `67d02df` | wyłącznie usunięcie artefaktów `.tarcza-test` z indeksu (bez zmian kodu) |
| drzewo przed pracą | czyste; skróty plików objętych `6d65656` zgodne z raportem 6-S.5a-SHM |
| kopie sprzed zmian | `.brb-build/6s5a-akc/przed/` (11 plików + `SHA256SUMS`) |
| dowody historyczne | `.brb-build/6s5a/`, `.brb-build/6s5a-h/`, `.brb-build/6s5a-shm/` — niezmienione (§16) |

Przeczytane: pakiet decyzyjny 6-S.1, raporty 6-S.4, 6-S.4-R, 6-S.5a-R, 6-S.5a-H, 6-S.5a-SHM (oraz warunek tożsamości
ramek SHM).

## 2. Ochrona zasobów (wszystkie kosztowne operacje)

Każde obciążenie uruchomiono przez `narzedzia/brb/uruchom_obciazenie.py` (scope systemd: MemoryHigh 768 MiB,
MemoryMax 1 GiB, MemorySwapMax 0, strażnik `straznik_zasobow_6r.py`), sekwencyjnie, jedno obciążenie i jeden podproces
mutacji naraz, kompilacja `g++-13` / `x86_64-linux-gnu-g++-13`, `-j1` (pojedyncze wywołania). Limitów nie zmieniano,
systemd-oomd i globalnego swapu nie dotykano.

| Obciążenie | Stan | Czas [s] | Szczyt scope [MiB] | Zdarzenia pamięci |
|---|---|---|---|---|
| `host-6s4-1` | ZAKONCZONE (kod 0) | 5,05 | 238,1 | 0 |
| `host-6s4-2` | ZAKONCZONE (kod 0) | 5,05 | 216,8 | 0 |
| `kampania-shm-1` | ZAKONCZONE (kod 1 — 3 błędy infrastruktury, §4.6) | 151,1 | 230,3 | 0 |
| `kampania-shm-2` | ZAKONCZONE (kod 0) | 155,1 | 235,5 | 0 |
| `audytor-fikstury-1` … `-4` | ZAKONCZONE (kod 0) | 5,6 / 17,1 / 5,6 / 5,6 | 32,3 / 254,4 / 31,2 / 31,1 | 0 |
| `pomiar-audytora-1` | ZAKONCZONE (kod 0) | 25,1 | 142,1 | 0 |
| `kampania-audytora-1` | ZAKONCZONE (kod 1 — A26 przeżył, A45 limit; §9) | 207,6 | 49,6 | 0 |
| `kampania-audytora-2` | ZAKONCZONE (kod 0) | 204,6 | 50,4 | 0 |
| `regresje-1` | ZAKONCZONE (kod 1 — błąd skryptu: brak argumentu testu runnera; §10) | 13,1 | 399,4 | 0 |
| `regresje-2` | ZAKONCZONE (kod 0) | 21,1 | 398,2 | 0 |

Zestaw strażnika (§3.3) uruchamiano bezpośrednio, jak w 6-S.5a-H i 6-S.5a-SHM: sam jest testem uruchamiacza i tworzy
własne małe scope; maxrss 22,6 MiB. Żadna bramka zasobów nie przerwała obciążenia.

Zdarzenia pamięci = suma `low/high/max/oom/oom_kill/oom_group_kill` z `memory.events` scope.

## 3. Bramka wejścia obciążenia (zamknięcie wyścigu startu)

### 3.1 Problem

Dotąd polecenie startowało w scope, zanim strażnik potwierdził nadzór; zwiększanie okresu karencji tylko zawężało okno.
Gdy scope pojawiał się po karencji albo uruchamiacz / strażnik ginął w tym czasie, obciążenie mogło działać bez nadzoru.

### 3.2 Rozwiązanie (fail-closed, przed właściwym obciążeniem)

1. Uruchamiacz generuje nonce kampanii (`secrets.token_hex(16)`), przekazuje strażnikowi `--nonce` i `--potwierdzenie`.
2. Po otwarciu pidfd strażnika i odczycie jego czasu startu zapisuje `ID.autoryzacja.json`: id, nonce, pid + czas startu
   uruchamiacza i strażnika, nazwa scope, `utworzona_boottime` (CLOCK_BOOTTIME), `wazna_s` = 30. Nieaktualne pliki
   autoryzacji / potwierdzenia z poprzedniego przebiegu są przenoszone do `.poprzedni` (nigdy nie są czytane).
3. Strażnik zapisuje potwierdzenie (`stan NADZOR`, nonce, scope, tożsamości) **wyłącznie** przy pierwszym pojawieniu się
   scope i tylko gdy pidfd uruchamiacza nadal żyje.
4. Opakowanie (`--wewnatrz`) przed `exec` polecenia wykonuje `bramka_wejscia`: komplet pól → zgodność nonce
   (`hmac.compare_digest`) → wiek 0…`wazna_s` → nazwa scope `brb-obc-{id}.scope` → własna cgroup = ten scope → oba
   nadzorcy żywi (pidfd + czas startu z `/proc/PID/stat` + brak zombie) → oczekiwanie na potwierdzenie z ponowną kontrolą
   nadzorców → zgodność potwierdzenia (nonce, scope, pidy, czasy startu) → końcowa ponowna kontrola nadzorców.
5. Odmowa = kod 97 i `stan ODMOWA-BRAMKI` w pliku wewnętrznym; uruchamiacz mapuje to na BLOCKED (kod 5). Obciążenie
   nie startuje bez nadzorcy.

### 3.3 Testy (małe, ograniczone podprocesy; bez realnej presji pamięci)

Nowa grupa M w `test_straznik_ogolny.py`: M1–M19 (+ M2b, M2c, M3b, M3c, M4b, M7b, M8b, M10b, M10c, M14b) — brak /
niepełna / nieaktualna / przeterminowana autoryzacja, inny nonce, zła cgroup, martwy lub podmieniony (inny czas startu)
uruchamiacz i strażnik, brak potwierdzenia, potwierdzenie innego strażnika, scope utworzony **po** karencji z martwym
uruchamiaczem (M15) i martwym strażnikiem (M16, prawdziwe scope systemd), śmierć uruchamiacza tuż po pojawieniu się
scope a przed potwierdzeniem (M19), normalne zakończenie. L1 zsynchronizowano z potwierdzeniem (oczekiwanie na
potwierdzenie i ≥ 2 procesy w scope); dawne zachowanie zachowano jako M19 (bramka poprawnie odmawia).

| Pomiar | Wynik |
|---|---|
| zestaw strażnika (przebieg końcowy, `.brb-build/6s5a-akc/straznik-testy-koncowe/`) | **90/0**, 45,0 s, maxrss 22,6 MiB |
| poprzednie przebiegi w tej fazie | 89/0 (dwukrotnie, przed dodaniem M3c) |
| progi / zachowanie regresji strażnika | bez zmian (grupy A–L zachowane) |

### 3.4 Mutacje bramki (`.brb-build/6s5a-akc/mutanty-bramki/`, kopia `narzedzia/brb` na mutanta)

| Mutant | Wynik |
|---|---|
| G0 oryginał | PRZEŻYŁ (31/0 w podzbiorze M) |
| G1 bez potwierdzenia | WYKRYTY (7 asercji) |
| G2 bez kontroli życia nadzorców | WYKRYTY (8) |
| G3 bez kontroli cgroup | WYKRYTY (1) |
| G4 bez kontroli nonce autoryzacji | WYKRYTY (1, M3c; w `przebieg-1` PRZEŻYŁ → dodano M3c) |
| G5 bez świeżości | WYKRYTY (2) |
| G6 potwierdzenie bez zgodności pól | WYKRYTY (2) |
| G7 strażnik potwierdza po śmierci uruchamiacza | **RÓWNOWAŻNY** (uzasadnienie niżej) |
| G8 odmowa bramki ignorowana | WYKRYTY (4) |
| G9 czas startu pominięty | WYKRYTY (1) |

G7: pętla strażnika przerywa się na śmierci uruchamiacza **przed** kodem potwierdzenia; mutacja usuwa tylko warunek
`uruch.zyje()` w gałęzi, do której po śmierci uruchamiacza nie dochodzi się poza oknem TOCTOU rzędu mikrosekund, a
nawet wtedy końcowa kontrola nadzorców w bramce odmawia. Historia `przebieg-1` (G4 PRZEŻYŁ) zachowana.

## 4. SHM: semantyka powrotu do Ring 3

### 4.1 Pełna ścieżka powrotu (zweryfikowana w kodzie)

`syscall.S`: wejście → `sti` (linia 240) → `call obsluga_wywolan_systemowych` → `_impl` → `bws_nowoczesne_obsluz`
(case `BWS_SHM_MAP`) → `shm_map`; powrót: `cli` (linia 250) → `sysretq`. W punkcie wycofania nie są trzymane blokady
ani strażniki RAII (`BlokadaVMM` jest lokalna w funkcjach VMM i zwolniona po ich powrocie). `shm_map` ma jedno wywołanie
w jądrze.

**Korekta raportu 6-S.5a-SHM (założenie A2 było błędne):** ciała wywołań systemowych wykonują się z **IF = 1**
(`sti` przed `call`), a nie z IF = 0 przez SYSCALL_FMASK. Rzeczywista podstawa atomowości: brak wywłaszczania Ring 0 —
`idt.cpp` (ok. 1020–1037) przełącza kontekst tylko przy przerwaniu z Ring 3, w idle, dla procesów PUSTY/KONCZACY,
ZABLOKOWANY_ZDARZENIE i oczekiwania sieciowego. Dodatkowe założenie **[H]**: procedury IRQ nie modyfikują liści dolnej
połowy bieżącego CR3 — nie zweryfikowane wyczerpująco, pozostaje ryzykiem do weryfikacji natywnej.

### 4.2 Stan przed poprawką

Przy warunku B (nierozstrzygnięte wycofanie, `VmmOdmapujStroneWspoldzielona` = Blad dla ≥ 1 utworzonej strony)
`shm_map` zwracało 0, ale pozostały liść U pod deterministycznym VA (`shm_baza + slot*stride`) nadal dawał procesowi
sprzętowy dostęp do ramki obiektu — także po `shm_close` (odebranie dostępu) — a `shm_unmap` pomijało rekordy
`wycofywane`, więc proces nie mógł go usunąć.

### 4.3 Polityka: fail-stop istniejącą ścieżką zakończenia

Nowa funkcja `shm_zakoncz_po_nierozstrzygnietym_wycofaniu()` (`bws_nowoczesne.cpp`, `[[noreturn]]`) wywołuje
`syscalls_zakoncz_proces_po_wyjatku()` → `bws_zakoncz_biezacy_proces()` — tę samą ścieżkę co SYS_EXIT (BWS 32) i
wyjątki Ring 3: sprzątanie GUI → `bws_nowoczesne_posprzataj_proces(pid, true)` w CR3 procesu →
`zakoncz_aktualny_proces()` (`cli`, snapshot zasobów, KONCZACY, pętla `sti; hlt`; nigdy nie wraca). Stos jądra i PML4
nie są niszczone w tej ścieżce — dopiero w odroczonym sprzątaniu w kontekście timera. Kolejność w `shm_map`: publikacja
rekordu `wycofywane` → `++o->mapowania` → fail-stop. Metadane zostają; proces nie wykonuje już kodu Ring 3. Brak nowej
architektury schedulera, brak przedwczesnego niszczenia stosu / przestrzeni, brak samego „oznaczenia” procesu.

Stan terminalny: gdy liść nadal nie daje się usunąć (Blad trwały), rekord i referencja zostają, slot pozostaje
KONCZACY (bez zwrotu ramek do PMM) — świadomy wyciek zamiast use-after-free.

### 4.4 `min(m.stron, o->stron)` → kontrola spójności rekordu

`shm_rekord_spojny(m, indeks, o)`: `m.obiekt == indeks` oraz `wycofywane` ⇒ 1 ≤ `stron` < `o.stron`; rekord pełny ⇒
`stron == o.stron`. Stare `min()` cicho obcinało zakres (np. rekord pełny ze `stron` = 0 zwalniał referencję bez
odmapowania). Teraz rekord niespójny w `shm_odmapuj_procesu` = `komplet = false` (bez odmapowania, bez zwolnienia
referencji), w `shm_unmap` = odmowa (0). **Nie jest to odporność na dowolne uszkodzenie pamięci jądra** — wyłącznie
wykrycie niespójności tych pól.

### 4.5 Fikstury hosta i wyniki

`testy/test_6s4_cykl_shm_host.cpp`: atrapa haka rzuca `ZakonczenieFailStop` z migawką rekordów i liczników; W9/W11 i
`w_blad_wycofania_strony` przechodzą przez samozakończenie; W1–W4 asercja braku fail-stop; nowe W23 (fail-stop przy
trwałym Blad, stan terminalny), W24a–f (rekordy niespójne), W25 (prawidłowy rekord częściowy). Nieoczekiwany fail-stop
= jawna linia FAIL (`scenariusz()`), stdout buforowany liniowo (oracle przed abortem sanitizera).

| Przebieg | Wynik |
|---|---|
| `host-6s4-1` (po poprawce) | 1844/0, ASan/UBSan czysto |
| `host-6s4-2` (po utwardzeniu uprzęży) | 1844/0, ASan/UBSan czysto |
| dowód historyczny 6-S.5a-SHM | 1712/0 (zachowany w `.brb-build/6s5a-shm/`) |

### 4.6 Mutacje SHM

| Kampania | Wynik |
|---|---|
| `6s5a-akc-shm-1` (zachowana) | 38 WYKRYTY, M1 WYKRYTY_SANITIZER, M16/R5/R15 BLAD_INFRASTRUKTURY (nieobsłużony `ZakonczenieFailStop` → `terminate`; M1 utracił linie oracle przez buforowanie stdout) — **nie liczone jako wykrycia** |
| `6s5a-akc-shm-2` (końcowa) | ORYGINAŁ przeżył; **42/42 WYKRYTY asercjami** (M1 wykryty asercją przed sanitizerem: `sanitizer_po_asercji=True`); drzewo niezmienione; 154 s; szczyt 235,5 MiB; 0 zdarzeń |
| dowód historyczny | 33/33 (`.brb-build/6s5a-shm/kampania-shm-2/`, niezmieniony) |

Nowe mutanty: R12 bez fail-stop, R13 fail-stop przed publikacją rekordu, R14 przed `++mapowania`, R15 fail-stop także
przy pełnym wycofaniu, R16 historyczne `min()` bez kontroli, R17 `shm_unmap` bez kontroli, R18 kontrola bez obiektu,
R19 `<=` dla `wycofywane`, R20 `wycofywane` ze `stron` 0.

## 5. Audytor: architektoniczna walidacja tablic stron (IA-32e)

Zmiany w `narzedzia/brb/audyt_tablic.py` (narzędzie hosta; produkcja CPU bez zmian):

- **Jawne metadane CPU gościa** `cpu = {maxphyaddr, page1gb, zweryfikowane, zrodlo}`; brak, `zweryfikowane != True`,
  MAXPHYADDR spoza 36…52 lub nie-liczba, brak Page1GB, brak `nxe`, brak `cr3_cpu` ⇒ **NIEKOMPLETNE** (zachowawczo
  M = 52 dla dalszej analizy, nigdy PASS).
- Bity adresu 51:M zarezerwowane w **każdym** wpisie (tablice i liście) oraz w CR3 ⇒ `zle-sformatowany`, wpis pominięty.
- Bit 63 zarezerwowany bez EFER.NXE; PS w PML4E zarezerwowany; PS w PDPTE zarezerwowany bez Page1GB (CPUID
  80000001h EDX[26]); 2 MiB zawsze dozwolone (CR4.PSE nie dotyczy trybu IA-32e — mutant A36 sprawdza brak reguły legacy).
- PAT: bit 12 w liściach 2 MiB / 1 GiB, bit 7 w liściach 4 KiB; bity 62:52 ignorowane.
- Kontrakt rozliczenia przedziałów (`kontrakt_przedzialu`) używa granicy z MAXPHYADDR, nie stałej 52-bitowej.
- Uprawnienia efektywne: W i U jako iloczyn wszystkich poziomów, NX jako suma (fikstury F33 dla każdego poziomu).
- MMIO i pamięć zarezerwowana: mapowania poniżej 2^M zachowane i oceniane jak dotąd (F30a, F30e: MMIO 64 GiB).

Fikstury `testy/test_audyt_ramek_6s5a.py`: domyślne zweryfikowane `cpu` w `Swiat.wejscie()` oraz nowe F12d, F13f, F29a–g,
F30a–e, F31a–b, F32a–b, F33a–d (z kontrolami dodatnimi), F34a–d, F35a–e, F36a–d.

| Przebieg | Wynik |
|---|---|
| `audytor-fikstury-3` | 210/0 |
| `audytor-fikstury-4` (końcowy, z F12d i poprawionym F36c) | **211/0** (przed fazą: 126) |
| atrapa QMP 4C-S2 | 12/0 |

## 6. Kontrakt wyliczenia korzeni i jednostka rozliczenia

Wejścia niezależne: rejestr VMM (`korzenie`, `liczba_rejestru` — dwa pola), tablica procesów schedulera
(`procesy`: pid, stan, CR3), baza jądra (`baza`) i CR3 CPU (`cr3_cpu`, rejestr gościa). Reguły:

| Warunek | Wynik |
|---|---|
| brak wyliczenia albo `len(korzenie) != liczba_rejestru` | NIEKOMPLETNE (`wyliczenie-korzeni-niespojne`) |
| CR3 CPU spoza {baza} ∪ rejestr | `korzen-niezarejestrowany` |
| proces wskazuje korzeń spoza rejestru | `korzen-niezarejestrowany` |
| proces w stanie wykonywalnym bez przestrzeni | `proces-zywy-bez-przestrzeni` (nowe) |
| proces na korzeniu bazy | `proces-na-korzeniu-bazy` (nowe) |
| dwa procesy na jednym korzeniu | `korzen-wielu-procesow` (nowe) |
| przestrzeń w rejestrze bez procesu / procesu PUSTY | `przestrzen-bez-procesu` / `przestrzen-zakonczonego-procesu` |
| rekord SHM `wycofywane`: liść brak | dozwolone; inna ramka ⇒ `shm-inna-ramka`; właściciel wykonywalny ⇒ `shm-wycofanie-procesu-zywego` (nowe) |

Założenia: metadane licznika z przyszłego 6-S.5b nie są wejściem audytora (nie ufamy im); rejestr i tablica procesów to
**twierdzenia** sprawdzane krzyżowo, nie źródła prawdy; CR3 CPU to jedyna próbka sprzętowa.

**Jednostka rozliczenia dla 6-S.5b (definicja, bez implementacji):** fizyczny wpis liścia (PTE 4 KiB albo przedział
liścia 2 MiB / 1 GiB) wskazujący ramkę z domeny alokowalnej PMM, liczony **raz** niezależnie od liczby korzeni, z
których tablica jest osiągalna. Widoczność logiczna (liczba korzeni widzących liść) liczona osobno
(`liscie_logiczne`, `logiczne_per_korzen`) i nie jest jednostką licznika. Wyłączone: autoryzowane aliasy bezpośrednie
(HHDM, tożsamość < 4 GiB nadzorcy RW+NX), tablice stron (osobna własność). Ramki SHM: liczone jak każdy liść, z
tożsamością weryfikowaną rekordem obiektu; rekord `wycofywane` dopuszcza brak liścia. Ramki kodu: istniejący licznik
`RamkiKodu` musi być równy liczbie fizycznych liści U+X (kontrola krzyżowa, nie nowy licznik).

Weryfikowane przez audytor: autoryzacja aliasów bezpośrednich (`hhdm-nieautoryzowany`), wolna ramka zmapowana,
własność ramek tablic (`tablica-z-aliasem-niebezposrednim`, tablice w wolnych ramkach), tożsamość SHM, aliasy zapisywalne
ramek wykonywalnych.

## 7. Budżet zasobów audytora (najgorszy przypadek)

Pomiar `narzedzia/brb/pomiar_zasobow_audytora_6s5a.py` (osobny podproces na punkt, tracemalloc + ru_maxrss), 3
warianty × 4 punkty (4096…32768 fizycznych liści; wejście jak w czytniku QEMU: lista 512 int na tablicę):

| Wariant | B/liść (szczyt sterty) | Ekstrapolacja do MAKS_LISCI = 2^19 |
|---|---|---|
| prywatne (stan legalny, 1/8 SHM) | 1527,9 | 764 MiB |
| współdzielone (PT osiągalna z 4 korzeni) | 1800,5 | 900 MiB |
| naruszenia (każdy liść = naruszenie, szczegóły ≤ 4096) | 1519,4 | 760 MiB |

Tablica wejściowa: 20 600 B (MAKS_TABLIC = 4096 ⇒ 80,5 MiB). Oszacowanie zachowawcze najgorszego przypadku:
**≈ 1045 MiB > MemoryHigh 768 MiB**. Granice strukturalne (6-S.5a-H) **nie** ograniczały pamięci do budżetu obciążenia.
Liczono przedziały, zdarzenia sortowania, segmenty, indeksy, zbiory `widoczny_z`, rekordy naruszeń i stan przejścia
(wszystko mieści się w szczycie tracemalloc).

Poprawka: jawny **budżet pamięci** `BUDZET_PAMIECI_MIB = 640` (zapas 128 MiB do MemoryHigh); szacunek
`lisci·2251 B + tablic·26 000 B + 64 MiB` (współczynniki × 1,25) sprawdzany przy każdej nowej tablicy, co 1024 liście i
po przejściu ⇒ przekroczenie = `LimitZasobow` ⇒ **NIEKOMPLETNE przed zużyciem pamięci**; `MemoryError` ⇒ NIEKOMPLETNE.
Mapowania nigdy nie są cicho pomijane. Weryfikacja: 65 536 liści, budżet 640 MiB — rzeczywisty szczyt 103,8 MiB przy
szacunku 236,4 MiB (2,3× zachowawczo), werdykt FAIL (zamierzone naruszenia wariantu); budżet 96 MiB — NIEKOMPLETNE przy
12 800 liściach, szczyt 11,2 MiB. Pojemność w budżecie: ≈ 268 000 fizycznych liści bez tablic — większy stan gościa
daje NIEKOMPLETNE (jawnie), nie fałszywy PASS. Fikstury F36a–d, mutanty A44/A45.

## 8. Inwentarz ścieżek mapowań (rewalidacja W1–W9 wobec bieżącego źródła)

Przeczytano kod (nie tylko grep): `vmm.cpp`, `vmm_synchronizacja.h`, `vmm_odmapowanie_shm.h`, `vmm_zakres.h`,
`ramki_kodu.h`, `obraz_jadra.h`, `plan_przejscia.h`, `pmm.cpp`, `shm_obiekty.inc`, `stos_jadra.cpp`, wywołujących API
VMM w `jadro/` i `sterowniki/`.

| Id | Ścieżka (bieżące położenie) | Rodzaj zapisu | Stan wobec 6-S.1 |
|---|---|---|---|
| W1 | `mapuj_strone_wewnetrznie` (vmm.cpp:1208) | jedyny twórca liścia 4 KiB; polityka obrazu, W⇒NX, NX nadzorcy, ramki kodu | bez zmian; wszyscy publiczni wywołujący (`ZmapujStrone*`, `VmmMapujNowaStrone*`, `VmmMapujStroneBurV2*`, `VmmMapujStroneWspoldzielona`, `VmmMapujNowaStroneJadra`, `OpsVmm::zapisz_lisc`) przechodzą przez W1 |
| W2 | `pobierz_lub_utworz_pdp/pd/pt` (1006/1055/1108) | wpisy pośrednie | bez zmian |
| W3 | `rozbij_strone_1g/2m` (887/955), `rozbij_do_4k` (1575) | podział dużego liścia, PA/uprawnienia/PAT/NX zachowane, tablica wypełniona przed przełączeniem | bez zmian |
| W4 | `sklonuj_hierarchie` (1734) | kopia liści przez wartość, PML4[256..511] współdzielone | bez zmian |
| W5 | `zniszcz_hierarchie_procesu` (1866) | zerowanie liści U | **zmienione w 6-S.4**: najpierw liść = 0, potem `ZwolnijRamke`; liście SHARED tylko zerowane (własność obiektu SHM); ramki kodu przez licznik odwołań |
| W6 | `VmmOdmapowanieShm::odmapuj` (szablon `vmm_odmapowanie_shm.h`) przez `VmmOdmapujStroneWspoldzielona` i `…WPrzestrzeni` | zerowanie liścia U+SHARED z weryfikacją tożsamości ramki | **skonsolidowane** (dawne `odmapuj_wspoldzielona_wewnetrznie` usunięte); wywołujący: `shm_unmap`, wycofanie `shm_map`, `shm_odmapuj_procesu`, testy w `kernel.cpp` |
| W7 | `VmmOdmapujStroneJadra` (3079), `VmmOdmapujBuforGrafiki` (3058) | zerowanie liścia nadzorcy w bieżącym CR3 | bez zmian; obserwacja w §8.2 |
| W8 | `VmmSynchronizacja::mapuj_globalnie/odmapuj_globalnie/zapewnij_slot_jadra` przez `OpsVmm` (`ustaw_lisc_surowy`, `ustaw_slot_celu`) | W1 w bazie i wszystkich klonach; wycofanie poprzedniej wartości | bez zmian; nowy wywołujący `VmmOdmapujStroneJadraGlobalnie` (2526) |
| W9 | `ramki_kodu.h` `pieczetuj` / `przywroc_aliasy_rw` / odpieczętowanie / `aktywuj_region` | W na aliasach bezpośrednich (HHDM + tożsamość każdej przestrzeni), podziały W3 | bez zmian |
| W10 | inicjalizacja wczesna: `przygotuj_mapowania_jadra` (1983, tablice statyczne `.bss` obrazu), `ObrazJadra` (`obraz_jadra.h:441–463`), `plan_przejscia.h` (pula BRB przed przełączeniem CR3) | budowa bazowej przestrzeni | **brak w tabeli 6-S.1** — dopisany; jednorazowy, przed rejestrem przestrzeni |

Dodatkowo `kernel.cpp:537` (`ZmapujStrone` przy starcie) i sterowniki (`hpet`, `hda`, `grafika`, `ahci`, `acpi`, `apic`,
`e1000`, `ohci`, `xhci`, `virtio`) — wszystkie przez W1 (część przez W8 w dolnej połowie).

### 8.1 PMM i domena rozliczenia

| Ścieżka alokacji | Limit | Wywołujący |
|---|---|---|
| `ZaalokujRamke` (pmm.cpp:1832) | `MAX_RAMEK_ALOKOWALNYCH` (< 1 GiB), ramka 0 rezerwowana | tablice stron (`alokuj_tabele_stron`), SHM, loader, ramki kodu, stosy |
| `ZaalokujRamkeWZakresie` (1943) | jw., zakres ∩ < 1 GiB | wolne ramki aktywnych regionów strefy kodu, test 4C-S2 |
| `ZaalokujCiagleRamki` (1976) | jw., od 1 MiB | `sterowniki/dma.cpp` |

PMM śledzi 4 GiB (`MAKS_ADRES_FIZYCZNY_PMM`), alokuje wyłącznie poniżej 1 GiB (`MAKS_ADRES_ALOKOWALNY`). **Domena
rozliczenia pozostaje: wszystkie alokowalne ramki < 1 GiB.** Ramki 1–4 GiB są śledzone, ale nigdy wydawane — ich
mapowanie niebezpośrednie to MMIO / pamięć zarezerwowana / firmware. Brak licznika produkcyjnego.

### 8.2 Obserwacje (bez zmian kodu — poza zakresem / zakaz przebudowy VMM)

- **W7**: `VmmOdmapujStroneJadra` nie ogranicza VA do górnej połowy; dla VA nadzorcy w dolnej połowie wyzerowałby liść
  tylko w bieżącym CR3 (klony mają prywatne kopie). Obecni wywołujący (`stos_jadra.cpp`, baza `0xFFFF940000000000`)
  używają wyłącznie górnej połowy. Ryzyko: UNKNOWN dla przyszłych wywołujących.
- **W3**: przy `fizyczny_adres_tabeli(...) == 0` po alokacji nowa tablica nie jest zwalniana (wyciek jednej ramki);
  warunek praktycznie nieosiągalny dla tablicy z `alokuj_tabele_stron`. Pre-existing.
- **W10**: czy pula `plan_przejscia` jest po przekazaniu oznaczona w PMM jako zajęta / zarezerwowana — **UNKNOWN**
  (do sprawdzenia audytem natywnym: tablice w wolnych ramkach są wykrywane).

## 9. Kampania mutacji audytora

Warunki wstępne spełnione przed startem: strażnik i bramka (§3), geometria i fikstury (§5), budżet zasobów (§7).
Nowa tożsamość `6s5a-akc-audytor-1`, katalog `.brb-build/6s5a-akc/kampania-audytora-1/`, runner
`mutanty_audytora_6s5a.py` (`--limit-s 60 --pamiec-mib 768`, dziennik z punktami kontrolnymi związanymi skrótami),
pod uruchamiaczem. Teksty A1–A31 identyczne z wersją sprzed fazy (porównanie programowe: `MUTANTY[:31]` równe), wzorce
47/47 jednoznaczne (`--sprawdz-wzorce`).

Nowe nierównoważne mutanty: A32 MAXPHYADDR ignorowany, A33 1 GiB bez Page1GB tolerowany, A34 brak metadanych CPU
tolerowany, A35 metadane niezweryfikowane tolerowane, A36 reguła PSE trybu legacy dla 2 MiB, A37 brak NXE tolerowany,
A38 brak CR3 CPU tolerowany, A39–A41 reguły korzeni, A42 rekord wycofania jak pełny, A43 wycofanie procesu żywego
tolerowane, A44 bez budżetu pamięci, A45 `MemoryError` nieobsłużony, A46 kontrakt rozliczenia 52-bitowy, A47 MAXPHYADDR
bez kontroli zakresu.

| Kampania | Wynik |
|---|---|
| `6s5a-akc-audytor-1` (zachowana, `.brb-build/6s5a-akc/kampania-audytora-1/`) | ORYGINAŁ przeżył; 45 WYKRYTY; **A26 PRZEŻYŁ**; **A45 LIMIT_ZASOBOW** (nie wykrycie); moduł niezmieniony; 206,5 s; szczyt 49,6 MiB; 0 zdarzeń |
| `6s5a-akc-audytor-2` (końcowa, `.brb-build/6s5a-akc/kampania-audytora-2/`) | ORYGINAŁ przeżył; **47/47 WYKRYTY asercjami** (min. 1 linia FAIL każdy, 0 traceback, 0 limitów, 0 błędów infrastruktury, 0 równoważnych); moduł niezmieniony; 203,5 s; szczyt 50,4 MiB; 0 zdarzeń |

Analiza kampanii 1:

- **A26** (usunięcie braku „brak wyliczenia korzeni”) — prawdziwa luka fikstur, nie mutant równoważny. W F12c
  `korzenie=None` współwystępowało z `liczba_rejestru=2`, więc rozbieżność licznika i tak dawała NIEKOMPLETNE i maskowała
  mutację. Historycznie A26 miał status NIEZNANY (6-S.5a-H §9) — to pierwszy pomiar. Dodano F12d (brak listy bez pola
  licznika): A26 wykryty w kampanii 2.
- **A45** — asercja F36c wykryła mutanta, ale tekst `MemoryError` w wyjściu runner zgodnie z regułami klasyfikuje jako
  limit zasobów (nie wykrycie). Wstrzyknięcie zmieniono na jawnie syntetyczną podklasę `WstrzyknietyBrakPamieci`
  (deterministyczną, bez realnej presji pamięci); prawdziwe `MemoryError` nadal byłoby klasyfikowane jako limit.
  Reguł runnera nie zmieniano.

Sumy kampanii 2: moduł `fd80c5fc…`, fikstury `cbee5f07…`, runner `8425db1b…`.

Historia zachowana bez zmian: przeżycia A3/A4 (6-S.5a) i ich zamknięcie (6-S.5a-H), przerwanie A27 (6-S.5a-R).

## 10. Regresje hosta (`.brb-build/6s5a-akc/regresje/`, `g++-13`, sekwencyjnie, pod uruchamiaczem)

| Test | Wynik |
|---|---|
| SHM 6-S.4 (ASan/UBSan) | **1844/0**, naruszenia zwolnień 0 |
| zakończenie procesu | **4063/0** |
| punkt zwrotu syscalla | **34/0** |
| synchronizacja VMM | **10752/0** |
| zakres VMM | **113/0** |
| K15 / 4C-S2 ramki kodu | **689/0** |
| audyt tablic 4C-S2 (atrapa QMP) | **12/0** |
| 4C-S W^X (host) | **114/0**; część zależna od ELF jądra: **NOT RUN** (brak świeżego ELF — do kroku 2 planu §12) |
| runner mutacji 6-S.5a-H | **14/0** |
| `bws_nowoczesne.cpp` `-fsyntax-only` z flagami jądra (`x86_64-linux-gnu-g++-13`) | **PASS**, 0 ostrzeżeń, 151 nagłówków, w tym `wyjatek_uzytkownika.h` |
| fikstury audytora ramek 6-S.5a | **211/0** (§5) |
| zestaw strażnika | **90/0** (§3.3) |

Zbiorczo `regresje-2`: **PASS**, 21,1 s, szczyt 398,2 MiB, 0 zdarzeń. Pierwszy przebieg (`regresje-1`, logi w
`regresje/pierwszy-przebieg/`) zakończył się kodem 1 wyłącznie przez błąd mojego skryptu (test runnera wywołany bez
wymaganego katalogu wyjścia → `IndexError` przed jakąkolwiek asercją) — to błąd infrastruktury, nie wynik testu;
pozostałe testy przebiegu 1 dały te same liczby co przebieg 2.

## 11. Dokładne zmiany źródeł

Produkcja (jądro):

| Plik | Zmiana | SHA-256 (prefiks) przed → po |
|---|---|---|
| `jadro/bws/bws_nowoczesne.cpp` | +8: `#include "wyjatek_uzytkownika.h"`, `shm_zakoncz_po_nierozstrzygnietym_wycofaniu()` | `c3188cf3` → `cbdae7a8` |
| `jadro/bws/shm_obiekty.inc` | +28/−6: `shm_rekord_spojny`, fail-stop w warunku B, kontrola spójności w `shm_unmap` i `shm_odmapuj_procesu` (zamiast `min()`) | `69466384` → `0e0201a5` |

Narzędzia i testy hosta:

| Plik | Po |
|---|---|
| `narzedzia/brb/uruchom_obciazenie.py` (bramka wejścia) | `6219dc7a` |
| `narzedzia/brb/straznik_zasobow_6r.py` (potwierdzenie nadzoru) | `3a0a7284` |
| `narzedzia/brb/test_straznik_ogolny.py` (grupa M) | `fdcdf8fe` |
| `narzedzia/brb/audyt_tablic.py` (IA-32e, metadane CPU, korzenie, SHM wycofanie, budżet) | `fd80c5fc` |
| `narzedzia/brb/mutanty_audytora_6s5a.py` (A32–A47) | `8425db1b` |
| `narzedzia/brb/mutanty_shm_6s5a.py` (R12–R20, klasyfikator) | `21388131` |
| `narzedzia/brb/pomiar_zasobow_audytora_6s5a.py` (nowy) | `d171d579` |
| `testy/test_6s4_cykl_shm_host.cpp` | `731a158f` |
| `testy/test_audyt_ramek_6s5a.py` | `cbee5f07` |

Bez zmian: linker, HHDM, CR3, PMM, VMM, scheduler, kontrakty BRB, Ring 3 / PZB / W^X / NX / WP / SMEP / SMAP, licznik
256 KiB (nie istnieje), odwrotne mapowanie (nie istnieje).

## 12. Plan końcowej akceptacji natywnej (przygotowany, **NIE wykonany**)

Wymaga osobnej akceptacji właściciela. Kolejność:

1. **Warunki wstępne hosta**: drzewo zgodne ze skrótami §11; `MemAvailable ≥ 4096 MiB` przed QEMU (odczyt
   `/proc/meminfo`, zapis w dowodzie); brak jednostek `brb-*`; wszystko pod uruchamiaczem (768 MiB / 1 GiB / swap 0),
   QEMU w osobnym scope z limitem zatwierdzonym przez właściciela.
2. **Świeża budowa produkcyjna** GCC 13, `-j1`, od czystego katalogu wyjściowego; świeży audyt stosu z **niezmienionymi
   progami**; tożsamość artefaktów (SHA-256 ELF, stripped, obraz) dla wariantu produkcyjnego i diagnostycznego, z
   jawnym rozróżnieniem; regresja W^X zależna od ELF na świeżym artefakcie.
3. **Jedna, osobno autoryzowana, ograniczona czasowo sesja KVM** (bez TCG — BLOCKED).
4. **Metadane CPU gościa**: MAXPHYADDR i Page1GB z CPUID gościa, EFER.NXE i CR3 z rejestrów, `zweryfikowane=True`
   tylko przy zgodności dwóch odczytów; inaczej audyt NIEKOMPLETNE.
5. **Niezależne wyliczenie korzeni**: rejestr VMM, tablica procesów, baza, CR3 CPU (§6) w każdym punkcie cyklu życia.
6. **Audyty tablic stron** w punktach: po starcie, po uruchomieniu procesów, po `shm_map`/`shm_unmap`, po zakończeniu
   procesu (normalnym i fail-stop, jeśli osiągalny wstrzyknięciem w wariancie diagnostycznym), po sprzątaniu
   odroczonym; tożsamość SHM i pokrycie rekordów wycofania; rozliczenie ramek fizycznych w domenie < 1 GiB.
7. **Trzecia ramka tablicy stron na aktywowany region strefy kodu**: rozliczyć licznik `g_tablice_przydzielone` przed
   i po `aktywuj_region` w bazie z 0, 1 i ≥ 2 klonami, przypisując każdą ramkę do podziału (HHDM / tożsamość bazy /
   tożsamość klonu) — rozstrzygnięcie, jeśli dane wystarczą; inaczej UNKNOWN.
8. **Wydajność** wariantu reprezentatywnego dla produkcji, oddzielnie od narzutu diagnostycznego: mediana, P95, P99,
   maksimum; liczność próby uzasadniona (≥ 1000 próbek na operację dla P99, rozgrzewka odrzucona, powtórzenie
   sesji przy rozrzucie > 10 %).
9. **Kontrakt akceptacji licznika 6-S.5b** oparty na dowodach: jednostka z §6, niezmiennik „licznik = liczba fizycznych
   liści domeny” sprawdzany audytem w każdym punkcie z kroku 6, zachowanie przy budżecie (NIEKOMPLETNE ≠ PASS).
10. Raport z dowodami; brak zmian w kodzie podczas sesji.

## 13. Założenia i ryzyka

- A1 jeden CPU; A2 (skorygowane) brak wywłaszczania Ring 0, IF = 1 w ciele syscalla; [H] IRQ nie modyfikują liści
  dolnej połowy bieżącego CR3; A3 przestrzeń wywołującego zarejestrowana i aktywna; A4 tożsamość ramek SHM.
- Fail-stop sprawdzony na modelu hosta (atrapa haka); zachowanie ścieżki zakończenia w jądrze — analiza kodu i
  `-fsyntax-only`, **bez wykonania natywnego**.
- Budżet audytora oparty na pomiarach syntetycznych i ekstrapolacji liniowej (bez alokacji pełnego najgorszego
  przypadku); struktura rzeczywistego gościa może mieć inny współczynnik — wtedy chroni szacunek zachowawczy i MemoryError.
- Audytor nie twierdzi odporności na dowolne uszkodzenie pamięci jądra.

## 14. Artefakty

`.brb-build/6s5a-akc/`: `przed/` (kopie + `SHA256SUMS`), `obciazenia/` (pliki uruchomień, autoryzacje, potwierdzenia,
logi strażnika), `straznik-testy/`, `mutanty-bramki/`, `host/`, `kampania-shm-1/`, `kampania-shm-2/`, `audytor/`,
`pomiar-audytora/`, `kampania-audytora-1/`, `regresje/`.

## 15. Werdykt

| Obszar | Wynik |
|---|---|
| linia bazowa (HEAD `67d02df`, zsynchronizowana) | **PASS** |
| bramka wejścia obciążenia (90/0, mutanty 8 wykrytych + 1 równoważny z uzasadnieniem) | **PASS** (host) |
| fail-stop SHM bez powrotu do Ring 3 | **PASS na modelu hosta**; ścieżka jądra — analiza kodu + składnia; natywnie **NOT RUN** |
| spójność rekordów SHM zamiast `min()` | **PASS** (host) |
| mutacje SHM 42/42 asercjami | **PASS** |
| walidacja IA-32e w audytorze, fikstury 211/0 | **PASS** (host, metadane CPU z fikstur) |
| budżet pamięci audytora | **PASS** (pomiar + ekstrapolacja; pełny najgorszy przypadek nie alokowany zgodnie z dyrektywą) |
| inwentarz ścieżek mapowań | **PASS** z obserwacjami (§8.2: W7 / W3 pre-existing, W10 pula BRB **UNKNOWN**) |
| kontrakt korzeni i jednostka 6-S.5b | **PASS** (definicja; brak implementacji licznika — zgodnie z zakazem) |
| kampania audytora 47/47 asercjami | **PASS** (kampania 1: **FAIL** — zachowana) |
| regresje hosta | **PASS** (W^X zależne od ELF: **NOT RUN**) |
| założenie [H] o IRQ i liściach dolnej połowy | **UNKNOWN** |
| trzecia ramka tablicy na region strefy kodu | **UNKNOWN** (krok 7 planu) |
| świeża budowa produkcyjna, audyt stosu, KVM, wydajność | **NOT RUN** (wymaga akceptacji) |
| TCG | **BLOCKED** |

Faza 6-S.5a: **NIEUKOŃCZONA**. ZT-12: **OTWARTE**. TCG: **BLOCKED**. Faza 6-R: **PARTIAL**. Pełna Faza 8:
**niezaimplementowana**. Gotowość produkcyjna: **niepotwierdzona**. Zmiany niezatwierdzone (bez commitów).
**Prośba o akceptację właściciela przed świeżą budową produkcyjną i weryfikacją natywną KVM (§12).**

## 16. Weryfikacja końcowa

| Kontrola | Wynik |
|---|---|
| gałąź / HEAD | `feature/bootloader` / `67d02df` = `origin/feature/bootloader` (bez commitów, przełączeń, resetów, stash) |
| `git status` | 10 zmodyfikowanych plików (§11) + 2 nowe (ten raport, `pomiar_zasobow_audytora_6s5a.py`) |
| jednostki `brb-obc-*` | brak (jedyna jednostka `brb-*` to `brb-claude.scope` sesji, nie obciążenie) |
| dowody historyczne `.brb-build/6s5a`, `6s5a-h`, `6s5a-shm` | niezmienione (`find -newer` względem kopii sprzed fazy: pusto) |
| kopie sprzed zmian | `sha256sum -c` OK |
