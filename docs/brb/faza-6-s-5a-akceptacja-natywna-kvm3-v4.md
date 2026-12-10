# Faza 6-S.5a-KVM3-V4-NATIVE — akceptacja natywna diag v4: BLOCKED przed QEMU

Status: **BLOCKED — sesja KVM-3 v4 NIE została uruchomiona.** Przegląd preflight nr 1 ujawnił konkretną wadę
ścieżki wycofania alokacji magazynu diagnostycznego (§3.1). Zgodnie z dyrektywą zatrzymano pracę przed QEMU; jądro nie
było modyfikowane, wariant v5 nie był przygotowywany. QEMU/KVM/TCG nie były uruchamiane, katalog sesji
`.brb-build/6s5a-kvm3/sesja-v4` nie istnieje. Warunkowa autoryzacja jednej sesji **nie została wykorzystana**; jej dalszy
los zależy wyłącznie od decyzji właściciela (brak automatycznego ponowienia). Sesja v3 pozostaje nienaruszonym dowodem
historycznym. Faza 6-S.5a i ZT-12 — **otwarte**. Ustalenia produkcyjne H1–H4 — **OPEN**.

Zasady: HOST PASS IS NOT NATIVE PASS · DIAGNOSTIC EXECUTION IS NOT PRODUCTION EXECUTION · INCOMPLETE IS NOT PASS ·
PRESERVE EVIDENCE.

## 1. Stan bazowy — PASS

| Element | Wynik |
|---|---|
| Gałąź / HEAD | `feature/bootloader` / `2de2fa0a60979fde6ba0bfe7a5b2cb46a0c569ea` |
| Drzewo robocze | czyste (przed tą fazą) |
| Synchronizacja | `origin/feature/bootloader...HEAD` = 0/0; względem `origin/main`: 0 za, 27 przed |
| Kod produkcyjny vs IST `63c3f30` | `git diff 63c3f30 HEAD -- jadro rozruch sterowniki programy bsf biblioteki Makefile` = puste |
| ELF / stripped / ISO v4 | `b200e7b4…d75e` / `8cda6950…b5e4` / `11ceb814…7a5e` — zgodne |
| `__kernel_end` / limit / margines | 0xDFB000 / 0xE00000 (z `pamiec.h`) / 20 480 B — bramka granicy PASS |
| Tożsamości `tozsamosci-v4.txt` (15 pozycji, w tym OVMF CODE/VARS, EFI, układ, manifest instrumentacji) | wszystkie OK |
| Narzędzia zatwierdzone vs manifest V4 | zbiór i skróty 17 plików identyczne |
| MemAvailable (kontrola) | ≈ 4844 MiB |

## 2. Kontrakt tożsamości — odtworzony (NIE użyty)

Katalog `.brb-build/6s5a-kvm3-v4-nat/` (procedura `kontrakt.sh`, obciążenie `kvm3v4n-kontrakt`):

| Plik | SHA-256 (prefiks) | Uwagi |
|---|---|---|
| `kontrakt/kontrakt-kvm-3-v4.json` | `90855c51aa970074` | sesja `kvm-3-v4`; `commit` źródła 63c3f30 (bez zmian); `narzedzia_commit` **2de2fa0a**; ELF b200e7b4, ISO 11ceb814; 17 plików narzędzi |
| `kontrakt/kontrakt-proba-na-sucho-v4n.json` | `ed2ec7ab390e426f` | kontrakt próby (nie jest kontraktem wykonania) |
| `kontrakt/manifest-narzedzi.json` | `7b19f7995a4538ca` | identyczny z manifestem V4 |

Próba na sucho: **kod 10**, tożsamość ZGODNA, narzędzia ZGODNE, QEMU nie uruchomione. Kontrakty V4-prep
(`.brb-build/6s5a-kvm3-v4/kontrakt/`) zachowane bez zmian.

## 3. Trzy przeglądy przed uruchomieniem

### 3.1 Bezpieczeństwo wycofania przy porażce inicjalizacji magazynu — **FAIL (konkretna wada)**

Ścieżka sukcesu jest poprawna: `diag6s5ar4_przydziel_magazyn` zeruje magazyn przez HHDM **dopiero po** weryfikacji
efektywnego mapowania każdej z 80 stron; sama alokacja (`ZaalokujCiagleRamki`, ciało wewnętrzne) nie pisze przez HHDM.

Wada dotyczy wycofania po alokacji (kody 3 i 4). Oba wywołują `diag6s5ar4_wewn_ZwolnijCiagleRamki`, czyli **niezmienione
ciało produkcyjnego `ZwolnijCiagleRamki`** (pmm.cpp, 63c3f30). Przed `ustaw_ramke_wolna` wykonuje ono higienę pamięci:

```
if (koniec_bajtow <= ROZMIAR_MAPOWANIA_FIZYCZNEGO && !zakresy_hhdm_przepelnione)
    zeruje n*4096 B pod BAZA_MAPOWANIA_FIZYCZNEGO + adres
```

Warunek opiera się wyłącznie na księgowości PMM, nie na stanie aktywnych tablic stron (ta sama klasa co H4 i przyczyna
#PF v3):
- **kod 3** (`FizycznyZakresDoWirtualnego` = null): `CzyZakresWMapowaniuFizycznym` stwierdził, że zakres nie leży w
  zarejestrowanych zakresach HHDM albo nachodzi na wyłączenie. Warunek zerowania jest słabszy (tylko górna granica okna HHDM),
  więc wycofanie i tak zapisuje przez HHDM poza potwierdzonym mapowaniem. Skutek: `#PF` albo zapis do wyłączonego obszaru.
- **kod 4** (weryfikacja per strona nieudana) — wycofanie zapisuje dokładnie przez mapowanie, które właśnie uznano za
  niepoprawne:
  - strona nieobecna albo tylko do odczytu (CR0.WP): `#PF`;
  - translacja na inną ramkę: **ciche wyzerowanie niezwiązanej ramki fizycznej** (uszkodzenie stanu i dowodów);
  - brak NX albo bit U: zapis przechodzi.

Wniosek: deklaracja raportu V4 §4 („ramki zwracane przed publikacją … jedyny alias to stały HHDM”) jest **niepoprawna**
w scenariuszu niepoprawnego HHDM. Wymóg dyrektywy — porażka inicjalizacji nie może wywołać zerowania przez nieobecne, tylko
do odczytu lub inne niepoprawne mapowanie HHDM — **nie jest spełniony**.

Osiągalność: warunek wstępny `diag6s5ar4_vmm_gotowy()` wyklucza scenariusz v3 (VMM niezainicjalizowany). Wada ujawnia się
tylko wtedy, gdy HHDM jest niespójny z księgowością PMM — a to dokładnie ten przypadek, który kontrole 3/4 mają wykrywać.
Przy spójnym HHDM ścieżka nie jest wykonywana. Prawdopodobieństwo w KVM jest niskie, ale wada jest konkretna, w kodzie
wykonywanym w gościu, i podważa fail-safe instrumentu. Klasyfikacja: **materialna dla akceptacji**. Zatrzymano przed QEMU.

Możliwe kierunki (do decyzji właściciela; **nie** zaimplementowane, v5 nie przygotowany):
(a) po porażce weryfikacji nie zwalniać ramek (świadomy wyciek 80 ramek, zapisany w deskryptorze — brak zapisu przez HHDM);
(b) diagnostyczne zwolnienie bez zerowania przez HHDM;
(c) jawna akceptacja ryzyka przez właściciela dla obecnego v4.

### 3.2 Pula tablic stron dla dopuszczalnych umiejscowień fizycznych — **PASS (margines zerowy)**

Reguła BRB: podkład z `AllocatePages(AllocateMaxAddress < 4 GiB)`, baza wybierana w przydziale z wyrównaniem
`WYROWNANIE_PODKLADU = 0x1000` (`jadro/arch/metadane_jadra.h:39`). Dopuszczalna jest więc każda baza wyrównana do 4 KiB
poniżej 4 GiB, przy której obraz się mieści.

Przeszukanie kodem produkcyjnym `obraz_jadra.h` (`preflight/przeglad_pt.py`, obciążenie `kvm3v4n-przeglad-pt`, wynik
`preflight/przeglad-pt.json`). Zakres: 10 496 baz —
- dwa pełne okresy 2 MiB (512 przesunięć przy 0x7D000000 i przy 0x40000000),
- wszystkie bazy 1–32 MiB co 4 KiB (w tym nachodzące na okno VA),
- 1024 bazy przez granicę 1 GiB,
- 1024 bazy kończące obraz tuż pod 4 GiB.

| Artefakt | PT: 6 / 7 / 8 | maks | porażki / układ odrzucony |
|---|---|---|---|
| diag v4 | 12 / 3344 / 7140 | **8** (pula 8) | 0 / 0 |
| prod IST | 110 / 3246 / 7140 | 8 | 0 / 0 |
| diag v1 (KVM-2) | 15 / 3341 / 7140 | 8 | 0 / 0 |

Ograniczenie analityczne (zgodne z przeszukaniem):
- strona VA: okno [0x100000, `__kernel_end`) przy `__kernel_end` ≤ 0xE00000 przecina zawsze dokładnie 6 regionów 2 MiB
  ≠ 0 (0x200000…0xC00000);
- strona PA: obraz ciągły ma najwyżej 2 regiony brzegowe niewyrównane do 2 MiB (początek, koniec);
- razem ≤ 8 dla **każdej** dopuszczalnej bazy; przy pokryciu regionów — mniej.

Wniosek: konfiguracja jest bezpieczna dla wszystkich umiejscowień, ale **bez zapasu**. Każdy wzrost `__kernel_end` powyżej
0xE00000 dodaje region VA 0xE00000 i daje 9 PT (mechanizm v2/v3). H3 pozostaje OPEN.

### 3.3 Uzasadnienie MG10 wobec rzeczywistego `MAKS_PHYS` i pełnego przedziału — **PARTIAL (uzasadnienie poprawne; ujawniona luka narzędzia, niematerialna)**

`MAKS_PHYS = 1 << 52` (`audyt_tablic.py:320`). `magazyn_v4` wymaga VA == HHDM + pa oraz kanonicznego VA (< 2^64). Stąd
pa < 2^64 − 0xFFFF800000000000 = 2^47, a wyłączny koniec fizyczny pa + 327 680 < 2^47 + 2^19 < 2^52. Arytmetyka
w Pythonie jest bez przepełnień. Sprawdzenie `pa + strony·4096 > MAKS_PHYS` jest więc implikowane — **MG10 jest równoważny**
względem końca **fizycznego** (próba: pa = MAKS_PHYS − 4 KiB odrzucone; bez MG10 odrzuca je warunek VA).

Ujawniona luka: `magazyn_v4` sprawdza tylko **początek** przedziału VA. Przyjmuje pa = 0x7FFFFFFFF000, dla którego
wyłączny koniec VA = 0x1_0000_0000_0004F000 > 2^64 (przedział VA zawija się). Wartość graniczna pa = 0x7FFFFFFB0000
(koniec dokładnie 2^64) też jest przyjmowana.

Kontrole kompensujące, które zapobiegają fałszywemu PASS:
1. odczyt fizyczny magazynu (`pmemsave`) poza RAM gościa kończy się błędem → NIEKOMPLETNE;
2. atrybucja wymaga dla każdej z 80 ramek własności PMM (`bit_mapy` poza długością mapy = brak dostępności → NIEKOMPLETNA)
   oraz translacji tablic migawki na pa + i·4096;
3. w gościu `FizycznyZakresDoWirtualnego` ogranicza zakres do rzeczywistego okna HHDM.

Klasyfikacja: luka narzędzia hosta, **OPEN, niematerialna** dla sesji (narzędzi nie zmieniano — tożsamość zatwierdzona).

## 4. Bramki obrazu — PASS

Bramka granicy: PASS, 0xDFB000 ≤ 0xE00000, margines 20 480 B (`preflight/granica-obrazu.json`). Bramka planu PT: PASS dla
wszystkich 10 496 baz (§3.2), w tym obu historycznych.

## 5. Sesja natywna, punkty kontrolne, migawki, audyty offline — NOT RUN

Nie uruchomiono, bo preflight nie przeszedł. Nie ma więc:
- wejścia natywnego przez BRB, znaczników `[VMM] przestrzen jadra` i `[6S5A-R4] … GOTOWY`;
- 12 punktów kontrolnych, migawek, epok K0…K5 i przedziału TYLKO_STAN K5→K6;
- audytów (HHDM, PMM, strefa kodu, SHM, F1/F2, W10, IST, atrybucja tablic, model 4 + k, dwie niewyjaśnione ramki PT,
  80 ramek magazynu);
- pomiarów zasobów i wydajności gościa.

**Brak tych wyników nie jest wynikiem pozytywnym.**

## 6. Ustalenia otwarte

| Id | Opis | Status |
|---|---|---|
| V4N-1 | Wycofanie magazynu (kody 3/4) zeruje ramki przez HHDM bez potwierdzonego mapowania (§3.1) | **OPEN — blokuje sesję** |
| V4N-2 | `magazyn_v4` nie sprawdza końca przedziału VA (§3.3) | OPEN, niematerialne (kompensowane) |
| V4N-3 | Pula PT okna obrazu 8/8 dla wszystkich umiejscowień — zero marginesu (§3.2) | OPEN (= H3) |
| H1 | Cichy fail-open `InicjalizujVMM` | OPEN |
| H2 | Asercja linkera 15 MiB słabsza niż kontrakt 14 MiB | OPEN |
| H3 | `MAKS_PT_OKNA_OBRAZU = 8` bez marginesu | OPEN |
| H4 | Zerowanie w `ZwolnijRamke`/`ZwolnijCiagleRamki` oparte na księgowości HHDM, nie na tablicach | OPEN (V4N-1 jest jego bezpośrednią konsekwencją w instrumentacji) |

## 7. Dowody i zmiany

Nowe (wyłącznie `.brb-build/6s5a-kvm3-v4-nat/`, ignorowane przez Git):
- `kontrakt.sh`, `kontrakt/` (3 pliki), `proba-na-sucho-v4n.json`;
- `preflight/przeglad_pt.{py,sh}`, `preflight/przeglad-pt.json`, `preflight/granica-obrazu.json`;
- obciążenia `kvm3v4n-*`.

Repozytorium: dodany wyłącznie ten raport. Kod produkcyjny, linker, Makefile, PMM/VMM, IST, SHM, scheduler, BRB,
narzędzia i artefakty v4 — **bez zmian**. Brak commitów, gałęzi, push. ISO produkcyjne nie było uruchamiane.

## 8. Decyzja wymagana od właściciela

1. Rozstrzygnięcie V4N-1: wariant (a)/(b) — wymaga nowego wariantu diagnostycznego, budowy i ponownej weryfikacji hostowej —
   albo (c) jawna akceptacja ryzyka dla obecnego v4.
2. Ewentualna nowa (lub potwierdzona) autoryzacja jednej sesji — obecna, warunkowa, nie została wykorzystana i nie będzie
   użyta automatycznie.
