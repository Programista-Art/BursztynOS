# Faza 6-S.5a-KVM3-V5 — inicjalizacja magazynu diagnostycznego z polityką FAIL-STOP (przygotowanie)

Status: **PRZYGOTOWANE — HOST PASS, NATIVE NOT RUN.** QEMU/KVM/TCG nie były uruchamiane. Werdykty V3 (FAIL)
i V4-NATIVE (BLOCKED) bez zmian. Faza 6-S.5a i ZT-12 pozostają otwarte. Wymagana akceptacja właściciela.

> UNSAFE CLEANUP IS NOT RECOVERY. MISSING EVIDENCE IS NOT ZERO. HOST PASS IS NOT NATIVE PASS.

## 1. Stan bazowy

| Pozycja | Wartość |
|---|---|
| Gałąź / HEAD | `feature/bootloader` / `2de2fa0a60979fde6ba0bfe7a5b2cb46a0c569ea` (zgodne z oczekiwanym; 0/0 z origin) |
| Źródło artefaktu (IST produkcyjne) | `63c3f30549e1c7fc147a288201c1f537ae2bdfaa` — diff kodu produkcyjnego (jadro, sterowniki, programy, rozruch, Makefile, *.ld) względem 63c3f30: **pusty** |
| Raport V4-NATIVE (nieskomitowany) | `docs/brb/faza-6-s-5a-akceptacja-natywna-kvm3-v4.md` — zachowany bez zmian |
| Dowody V1–V4, `.brb-build/6s5a-kvm3-v4-nat/` | zachowane; `sha256sum -c tozsamosci-v4.txt`: wszystkie OK |
| Nowy katalog dowodów | `.brb-build/6s5a-kvm3-v5/` |

## 2. Korekta V4N-1 — polityka fail-stop

### 2.1 Gdzie

Nowa nakładka diagnostyczna `narzedzia/fixtures/diag6s5a_r5/` (nakładka r4 nienaruszona, artefakty V4 odtwarzalne):

* `diag6s5ar5_epoki.h` — deskryptor **formatu 4** (te same przesunięcia, magia `EKOP4RDZ`, wersja 4, 256 B); dawne
  `zarezerwowane[4]` (224..255) nazwane: `pa_zatrzymane` (224), `strony_zatrzymane` (232), `strona_bledu` (240),
  `zarezerwowane` (248); `static_assert` każdego pola. Narzędzia hosta formatu 4 rozpoznają V5 bez zmian
  (układ: format 4, `uklad_sha256` liczone z DWARF).
* `diag6s5ar5_magazyn.h` — **jeden** szablon `diag6s5ar5_uzbroj_z(deskryptor, środowisko)` kompilowany zarówno w jądrze
  (kopia `pmm.cpp`), jak i w teście hosta (środowisko-atrapa). Środowisko **nie ma żadnej operacji zwolnienia** —
  zwolnienie ramek magazynu jest strukturalnie niemożliwe.
* `zastosuj_latke_r5.py` — łatka na izolowanej kopii: środowisko jądra (`Diag6s5aR5SrodowiskoJadra`), funkcja
  `diag6s5ar5_zatrzymanie_diagnostyczne`, hak w `kernel.cpp`. Pozostała instrumentacja v4 (epoki, rejestracja
  PMM/VMM, punkty K0–K6) bez zmian.

### 2.2 Dokładna semantyka inicjalizacji

Wejście z IF = 0 (CLI). Kolejność:

1. `stan_alokacji != BRAK` → **kod 5** (ponowna inicjalizacja): bez drugiej alokacji, bez zerowania, `uzbrojony = 0`.
2. Reset deskryptora; `uzbrojony = 0` (rejestrator wyłączony do publikacji); `pa_zatrzymane = strony_zatrzymane = 0`,
   `strona_bledu = ~0`, `magazyn = nullptr`.
3. PMM lub VMM niegotowe → **kod 1**; CPU bez NX (`!VmmNxGotowy()`) → **kod 6** (fail-closed; v4 pomijało wymaganie NX).
   Brak alokacji.
4. `ZaalokujCiagleRamki(80)` (wewnętrzna, nierejestrująca ścieżka) = 0 → **kod 2**. Nic nie zatrzymano.
5. **Natychmiast po udanej alokacji:** `pa_zatrzymane = pa`, `strony_zatrzymane = 80` (bariera kompilatora).
6. Zakres PA: niewyrównany lub `pa + n` przepełnia 2^64 → **kod 11**.
7. Zakres HHDM: `pa > 2^64 − 1 − HHDM` → **kod 3**; `FizycznyZakresDoWirtualnego(pa, n)` = 0, ≠ `HHDM + pa`
   lub `va + n − 1` przepełnia 2^64 → **kod 3**. Przedział półotwarty `[va, va + n)`; wyłączny koniec równy dokładnie
   2^64 jest arytmetycznie poprawny (ostatni bajt 2^64 − 1), o jego dopuszczeniu decydują dalsze kontrole mapowania.
8. Każda z 80 stron po kolei, efektywne mapowanie (`VmmDiagEfektywneMapowanie`, AND U/W, OR NX po ścieżce): brak
   mapowania lub nieudane zapytanie → **kod 4**; user → **7**; tylko do odczytu → **8**; bez NX → **9**; translacja na
   inną ramkę (z uwzględnieniem liści 2 MiB / 1 GiB) → **10**. Zapis `strona_bledu = i`, natychmiastowy powrót.
9. Dopiero po weryfikacji **wszystkich** stron: zerowanie 327 680 B przez HHDM (jedyny zapis do magazynu), publikacja
   `pa_magazynu`, `rozmiar`, `strony`, `magazyn`, potem `stan_alokacji = GOTOWY`, `kod_bledu = 0`, na końcu `uzbrojony = 1`.

Przy kodach 3, 4, 7–11 (porażka po alokacji):
* **nie** wołamy `ZwolnijCiagleRamki` ani `ZwolnijRamke` (potwierdzone w deasemblacji, §2.5);
* **brak** zapisu przez odrzucone mapowanie (zerowanie jest wyłącznie w kroku 9);
* **brak** ręcznego czyszczenia bitów PMM, brak nowej kwarantanny, brak naprawy HHDM;
* `stan_alokacji = BLAD`, `kod_bledu` jak wyżej, `magazyn = nullptr`, `pa_magazynu = 0`, rejestrator nieuzbrojony.

### 2.3 Własność ramek — celowe, terminalne zatrzymanie zasobów

Po udanej alokacji 80 ramek pozostaje **przydzielonych w PMM** (bity zajętości ustawione przez alokator, nigdy nie
czyszczone) do końca maszyny diagnostycznej. Opis przydziału (`pa_zatrzymane`, `strony_zatrzymane`) jest w małym
deskryptorze w `.bss` obrazu (znane, bezpieczne miejsce; nie przez HHDM). Jest to **celowe, terminalne zatrzymanie
zasobów** — nie sprzątanie i nie przebieg bez wycieków. Po porażce maszyna jest zatrzymywana (§2.4), więc
„wyciek” nie ma żadnego dalszego konsumenta.

### 2.4 Zatrzymanie

`diag6s5ar5_wymaga_zatrzymania(d)` = NIE (`stan == GOTOWY ∧ kod == 0 ∧ uzbrojony == 1 ∧ magazyn ≠ null ∧
strony == 80 ∧ pa_magazynu == pa_zatrzymane`). Każdy inny stan (także deskryptor niezainicjowany) wymaga zatrzymania.

Wywołania: (a) wewnątrz `diag6s5ar4_uzbroj` **przed** przywróceniem przerwań (STI); (b) w `kernel.cpp` przed
`Diag6s5a::przebieg()` (druga, niezależna kontrola). Funkcja `diag6s5ar5_zatrzymanie_diagnostyczne` (`[[noreturn]]`):
`cli`; składa ograniczoną linię (bufor 256 B na stosie, własne formatowanie hex, bez biblioteki) i wypisuje ją bezpośrednio
`outb` na COM1 (0x3F8) i port 0xE9; następnie `for (;;) cli; hlt`. Nie korzysta z alokacji, grafiki, magazynu zdarzeń ani
HHDM; nie przywraca przerwań; nie generuje wyjątku wtórnego. Żaden scenariusz, pomiar ani dalsza inicjalizacja nie
jest wykonywana.

Linia (≤ 255 znaków, sprawdzone testem L1/L2):
```
[6S5A-R5] KRYTYCZNY BLAD - ZATRZYMANIE DIAGNOSTYCZNE: magazyn BLAD kod=0x… stan=0x… strona=0x… pa_zatrzymane=0x… strony_zatrzymane=0x… (ramki zatrzymane; brak akceptacji)
```
`KRYTYCZNY BLAD` to istniejący znacznik porażki adaptera (`sesja_6s4.PORAZKI`). Linia `System operacyjny gotowy!`
pojawia się **przed** hakiem diagnostycznym, więc bez tego znacznika adapter czekałby do wyczerpania budżetu 300 s.
Ze znacznikiem przerywa od razu z `test = PORAZKA:KRYTYCZNY BLAD` → **kod 2 NIEKOMPLETNA**. Adapter nie był zmieniany.
Sukces nadal wypisuje `[6S5A-R4] magazyn zdarzen: GOTOWY (80 stron, HHDM, uzbrojony)`. Linia v4 „BLAD ALOKACJI”
usunięta (porażka nie może być kontynuowana).

### 2.5 Dowód w zbudowanym ELF (deasemblacja, `diag-v5/elf/dis-*.txt`)

| Funkcja | Wywołania (rozwiązane `movabs`+`call *%rax`) | Inne |
|---|---|---|
| `diag6s5ar4_uzbroj` (0x4E5 B) | `diag6s5ar4_wewn_ZaalokujCiagleRamki`, `diag6s5ar4_vmm_gotowy`, `VmmNxGotowy`, `CzyZakresWMapowaniuFizycznym` (inline `FizycznyZakresDoWirtualnego`, tylko odczyt), `PobierzAktualnePML4`, `VmmDiagEfektywneMapowanie`, `diag6s5ar5_zatrzymanie_diagnostyczne` ×2, `__stack_chk_fail` | 1× `cli`, 1× `sti` (za zatrzymaniem); **0 wywołań funkcji zwalniających** |
| `diag6s5ar5_zatrzymanie_diagnostyczne` (0x406 B) | **brak** | `cli` ×2, `hlt`, `out` 0x3F8 / 0xE9; **brak `sti`** |

Kontrola statyczna kopii źródeł (`diag-v5/elf/statyczne-latki.json`): brak `Zwolnij*` w kodzie inicjalizacji, zatrzymanie
przed STI, pętla `cli; hlt` bez STI, zatrzymanie w `kernel.cpp` przed `przebieg()`, brak linii v4 — wszystkie **true**.

## 3. Korekta V4N-2 — narzędzia hosta (migawka, atrybucja)

`migawka_6s5a.przedzial_magazynu(pa, va, n, mapa_rozmiar)` — walidacja **przed** jakimkolwiek odczytem magazynu.
Arytmetyka na liczbach całkowitych Pythona (bez zawijania; przepełnienie = jawne porównanie z 2^64):

* domena 64-bit: każdy z `pa`, `va`, `n` całkowity i `0 ≤ x < 2^64`;
* `n > 0`, wielokrotność 4 KiB; `pa > 0`, wyrównany;
* `[pa, pa + n) ⊆ [0, min(mapa_rozmiar·8·4096, OKNO_HHDM))` — **domena PMM z układu artefaktu** (DWARF, 4 GiB)
  i okno HHDM 4 GiB (`ROZMIAR_MAPOWANIA_FIZYCZNEGO`), **nie** MAXPHYADDR / `MAKS_PHYS`; brak lub niepoprawna
  domena → odrzucenie (fail-closed);
* `va == HHDM + pa` dokładnie (bez mod 2^64);
* `va + n ≤ 2^64`; `va` i ostatni bajt `va + n − 1` kanoniczne i w tej samej połówce (brak przecięcia granicy);
* `HHDM ≤ va ∧ va + n ≤ HHDM_KONIEC`.

**Koniec wyłączny = 2^64:** arytmetycznie dopuszczalny, ale `HHDM_KONIEC = HHDM + 4 GiB < 2^64`, więc taki przedział
zawsze jest odrzucany (test D7c). Dawny przypadek MG10 (pa 0x7FFFFFFFF000, koniec VA > 2^64) i pa 2^47 − n
(koniec VA == 2^64) są **odrzucane** (D7). Brak polegania na błędzie odczytu QMP.

`magazyn_v4(deskryptor, ud, mapa_rozmiar)` — domena obowiązkowa; dodatkowo `strony·4096 == n`. Wywołujący przekazują
`mapa_rozmiar` z układu (`zbierz_surowe`: `u`, atrybucja: `meta.uklad`). Kontrole per strona (translacja, uprawnienia,
bity PMM) bez zmian. **NX fail-closed:** `EFER.NXE = 0` → NIEKOMPLETNA; strona bez NX zawsze naruszeniem
(v4 dopuszczało brak NX przy NXE = 0 — zmiana oczekiwania testu D6d).

## 4. Utwardzenie skryptów przygotowania

Nowy moduł `narzedzia/brb/przygotowanie_kvm3v5.py` (w manifeście narzędzi; 18 plików) zastępuje `kontrakt.sh`
i `preflight/przeglad_pt.py` z V4-NAT (zachowane jako dowód):

* **`przeglad-pt`** — sukces wyłącznie gdy dla **każdej** bazy: kod planu 0, wyjście = poprawny obiekt JSON,
  `uklad == 'OK'`, `zbuduj_dolne_4gib is True`, `potrzebne_pt` typu int > 0 i ≤ pula; `nm` z kodem 0 i kompletem
  symboli; liczba ocenionych baz == liczba baz. Plik wyniku tworzony tylko przy sukcesie (tryb `x`); kod 1 w każdym
  innym przypadku (w V4-NAT `json.loads` bez kontroli kodu, odrzucone układy tylko liczone).
* **`kontrakt`** — świeży katalog (istniejący → kod 1, poprzednie pliki nietknięte); commit źródła i commit narzędzi
  (40 hex) zapisywane oddzielnie; sesja ≠ próba; kroki w `robocze/`: manifest (kod 0 + zgodność z dyskiem) →
  dwa kontrakty (kod 0 + `wczytaj_kontrakt_tozsamosci` + **każda** tożsamość obowiązkowa przeliczona niezależnie:
  ELF, stripped, ISO, EFI, instrumentacja, `uklad_sha256`, adapter, commity, punkty, śledzenie, manifest) → próba na
  sucho na **zweryfikowanym** kontrakcie próby: kod **dokładnie 10** i JSON `kod_wyjscia == 10`, kontrakt niezmieniony.
  Dopiero wtedy `robocze/ → zatwierdzone/` i `procedura.json` ze skrótami. Porażka → `BLAD.json` (dowód), brak
  `zatwierdzone/` i `procedura.json`, kod 1. Każdy podproces z limitem 600 s.
* **`weryfikuj`** — ponowne przeliczenie skrótów kontraktów, manifestu i artefaktów z `procedura.json` + zgodność
  narzędzi na dysku; kod 0 tylko przy pełnej zgodności. Procedura natywna wykonuje je bezpośrednio przed startem.
* `.brb-build/6s5a-kvm3-v5/kontrakt.sh` — `set -euo pipefail`, tylko `kontrakt` + `weryfikuj`.
* Bramka 2 budowy (`diag-v5/buduj_diag.sh`) = `przeglad-pt` (pełny zbiór baz, fail-closed) zamiast `grep -c` dla 2 baz;
  dodatkowo pula ≠ 8 w kopii → BLOCKED.

## 5. Testy i mutacje (host)

| Zestaw | Wynik |
|---|---|
| `testy/test_magazyn_kvm3v5_host.cpp` (g++-13, ASan/UBSan, `-Werror`), ten sam kod co jądro | **206/0** |
| `testy/test_kvm3v4.py` (D7/D7b/D7c/D7d/D7e, D6d odwrócony, D6g, D6h) | **143/0** (było 114) |
| `testy/test_przygotowanie_kvm3v5.py` (P*, C*) | **91/0** |
| Regresje: AUD-R / epoki KVM3-P / migawka / sesja | 99/0, 99/0, 45/0, 57/0 |

Pokrycie testu hosta: sukces (4 KiB, 2 MiB, 1 GiB liście); PMM niegotowy, VMM niegotowy, brak NX w CPU (bez alokacji);
brak ramek; brak zakresu HHDM; VA ≠ HHDM + pa; dla **pierwszej, pośredniej (37) i ostatniej (79)** strony: brak
mapowania, nieudane zapytanie, RO, zła translacja, user, brak NX; pa niewyrównany, przepełnienia pa + n, HHDM + pa
(także zawinięcie do niezerowego VA — F10b), koniec VA poza 2^64, koniec dokładnie 2^64; ponowna inicjalizacja po
sukcesie; każdy niespójny stan wymaga zatrzymania; linia COM1 ograniczona. Dla każdej porażki po alokacji sprawdzane:
brak zwolnienia (licznik przydzielonych ramek 80, brak operacji), brak zerowania, rejestrator nieuzbrojony, brak
publikacji GOTOWY/wskaźnika, poprawny kod i strona, zatrzymane ramki zapisane, weryfikacja przerwana na stronie błędu,
wymagane zatrzymanie. **Test hosta sprawdza żądanie zatrzymania, nie natywne `cli; hlt`.**

| Kampania mutacji | Wynik | Ocalałe / uzasadnienie |
|---|---|---|
| nagłówek C++ (HM1–HM25) + kontrola statyczna łatki | **25/25** | — (seria 1: HM24 przeżył → F10b; HM8 zastąpiony mutantem kompilowalnym) |
| magazyn-v5 (MV1–16, `migawka_6s5a.py`) | 12/16 | MV3, MV11, MV12, MV13 — **równoważne przez redundancję**: `pa + n ≤ min(domena, okno)` i `va == HHDM + pa` implikują kanoniczność, brak przepełnienia i okno VA; `min` i kontrola okna wzajemnie się pokrywają. Zachowane jako niezależne bariery (istotne przy zmianie bazy/okna HHDM). Seria 1: MV15/MV16 przeżyły → D7d/D7e → wykryte |
| atrybucja-v5 (AV1–5) | **5/5** | — |
| przygotowanie (PZ1–42) | 37/42 | PZ9/PZ10 — wzajemna redundancja (pominięta baza ↔ licznik baz); PZ15 — pula ≤ 0 nigdy nie przechodzi `p > pula`; PZ16 — `mkdir(exist_ok=False)` odrzuca istniejący katalog; PZ25 — `wczytaj_kontrakt_tozsamosci` zwraca `None` przy błędach. Seria 1: PZ1/PZ20 przeżyły → testy uzupełnione → wykryte |

Definicje V4 MG8–MG11, MA7–MA10 dotyczą kodu zastąpionego w V5 (zastąpione przez MV*/AV*); pozostałe kampanie V4/KVM3-P
nie dotyczą zmienionych miejsc i nie były powtarzane. Uwaga dowodowa: pierwszy przebieg `test_kvm3v4` (`kvm3v5-test-v4-1`,
„ok=61”) zaniżał licznik — zmienna pętli `ok` w nowym kodzie D7 nadpisywała licznik globalny; poprawione (141 → 143
asercji), log zachowany. `kvm3v5-host-1` (198/1): linia COM1 dłuższa niż bufor (utrata `\n`) — poprawione, log zachowany.

## 6. Artefakty V5 (izolowana budowa z 63c3f30 + nakładka r5; `.brb-build/6s5a-kvm3-v5/diag-v5/`)

| Artefakt | SHA-256 | Rozmiar |
|---|---|---|
| ELF `diag-src/system_operacyjny.bin` | `534f30fd0bca058668314eb9da2c7b28e3ee5a3f1698f43144d28965127d0820` | 14 688 296 B |
| jądro stripped | `dea232c17be6683fe7ea6b6ce669fdf89cf4fff4ecfd9b054686c611908a1828` | 9 218 160 B |
| ISO `BursztynOS-BRB-kvm3-diag-v5.iso` | `4a6be3cdfeec69225799f9c525798b963a8954591f3d72cf78d3cf7a5f0fb62a` | |
| BRB EFI (bez zmian) | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` | |
| układ `uklad-kvm3-diag-v5.json` (plik) / `uklad_sha256` | `00aca44c…a103` / `291a3b7043b43329949729dd47e29f4d389d895743b90e6768b6650206676b2b` | format 4, 80 stron, 327 680 B |
| manifest instrumentacji `diag-pliki-instrumentacji.sha256` | `7e2e383d7e4e81897b41d71fb51b895bebfacd5736514f9f1b725c799b2a7110` | |
| manifest narzędzi (zatwierdzony) | `6c7e712da81abc2864d36368013533d3837df83b8cb9c6cb460b9c93db52fb85` | 18 plików |

Pełna lista: `.brb-build/6s5a-kvm3-v5/tozsamosci-v5.txt`. Rozmiar względem V4: `.text` +1 488 B, `.data`/`.bss` bez zmian.
Budowa 2:55, RSS maks. 344 MB. Ostrzeżenia kompilatora 29 (= v4). W^X **124/0**, R1B **PASS=201 FAIL=0**, audyt stosu
**SUKCES** (twardy 6144 B, maks. ramka 5 536 B; 39 funkcji > 3072 B — jak v3/v4).

## 7. Margines obrazu i pula PT

| | V4 | V5 |
|---|---|---|
| `__kernel_end` | 0xDFB000 | **0xDFC000** |
| margines do 0xE00000 | 20 480 B | **16 384 B** (4 strony) |
| bramka granicy | PASS | **PASS** |

Układ zmienił się (+1 strona), więc ponowiono kontrolę rozmieszczeń, tym razem jako bramkę przed ISO: **10 496 baz**
(te same co V4-NAT), histogram PT 6: 11, 7: 3 345, **8: 7 140**, maks. **8 = pula `MAKS_PT_OKNA_OBRAZU`**, brak odrzuceń;
każde wywołanie z kodem 0 i poprawnym wynikiem. Ograniczenie analityczne bez zmian: okno VA ≤ 0xE00000 daje ≤ 6 regionów
2 MiB + ≤ 2 krawędzie PA = ≤ 8 dla każdej bazy wyrównanej do 4 KiB. RING3_BASE, margines ochronny, pula, linker,
Makefile — bez zmian. H1–H4 — **OTWARTE**. Uwaga: margines maleje z każdą wersją diagnostyczną (4 strony zostały).

## 8. Kontrakt i procedura natywna V5 (NIE URUCHOMIONO)

Kontrakt wygenerowany narzędziem utwardzonym (`kontrakt.sh 1` → `.brb-build/6s5a-kvm3-v5/kontrakt-1/`):

| Plik | SHA-256 |
|---|---|
| `zatwierdzone/kontrakt-kvm-3-v5.json` (sesja `kvm-3-v5`) | `bdc717b590ea47895ac1ce08bad1a77ac60a47b61337e64c0087735c77a4361a` |
| `zatwierdzone/kontrakt-proba-na-sucho-v5.json` | `d7e0f943835053983cde386bade99c5e85313b490e120e1ef0b740d5d579e6f4` |
| `procedura.json` | `98af0b2f9a713f77a02a0c58a6b359de25beb54f37874bce12dcc9700ae387b7` |

Próba na sucho: **kod 10**, tożsamość ZGODNA, narzędzia ZGODNE. Commit źródła `63c3f30…` i commit narzędzi `2de2fa0…`
zapisane oddzielnie. **Narzędzia V5 są nieskomitowane** — manifest opisuje stan dysku; po commicie właściciela kontrakt
należy wygenerować ponownie (`kontrakt.sh 2`; nowy katalog, kontrakt-1 zachowany). Kontrakty V3/V4 nie są używane.

Warunki: (1) akceptacja tego raportu i **osobna autoryzacja jednej sesji V5** (autoryzacja V4 jej nie obejmuje);
(2) `MemAvailable ≥ 4096 MiB` (w chwili raportu ≈ 4 686 MiB, wartość chwilowa); (3) brak innego obciążenia i QEMU;
(4) `.brb-build/6s5a-kvm3/sesja-v5` nie istnieje.

```
cd /home/programista-art/Pulpit/Bursztyn/BursztynOS
V=.brb-build/6s5a-kvm3-v5; D=$V/diag-v5; K=$V/kontrakt-2      # kontrakt wygenerowany po commicie narzedzi
sha256sum -c $V/tozsamosci-v5.txt
python3 -I narzedzia/brb/przygotowanie_kvm3v5.py weryfikuj --procedura $K/procedura.json; echo weryfikuj=$?   # wymagane 0
python3 -I narzedzia/brb/granica_obrazu_kvm3v4.py $D/diag-src/system_operacyjny.bin --pamiec-h jadro/mm/pamiec.h; echo granica=$?   # wymagane 0
grep MemAvailable /proc/meminfo
timeout 420 python3 -I narzedzia/brb/uruchom_obciazenie.py --id kvm-3-v5 --katalog .brb-build/6s5a-kvm3/obciazenia \
  --qemu --memory-high 2816M --memory-max 3G --swap-max 256M --cpu-quota 300% --limit 400 -- \
  python3 -I narzedzia/brb/sesja_kvm3_6s5a.py --kontrakt $K/zatwierdzone/kontrakt-kvm-3-v5.json \
    --iso $D/iso/BursztynOS-BRB-kvm3-diag-v5.iso --elf $D/diag-src/system_operacyjny.bin \
    --stripped $D/iso/jadro-diag-kvm3.stripped --efi .brb-build/uefi/brb-x64.efi \
    --uklad $D/uklad-kvm3-diag-v5.json --katalog .brb-build/6s5a-kvm3/sesja-v5 --wykonaj-kvm3
echo kod=$?
```
Profil adaptera: tylko KVM (bez TCG), bez COM2, 2048 MiB, 1 vCPU, budżet 300 s, strażnik zasobów i wyłączność
uruchamiacza, 12 punktów K0…K6. Kody: 0 przechwycenie kompletne (nie akceptacja), 2 NIEKOMPLETNA (także zatrzymanie
diagnostyczne V5), 4 odmowa / KVM nieaktywne, 5 blokada. Wymagane w `com1.log`: `[VMM] przestrzen jadra`
i `[6S5A-R4] magazyn zdarzen: GOTOWY`; obecność `[6S5A-R5] KRYTYCZNY BLAD - ZATRZYMANIE DIAGNOSTYCZNE` = porażka
inicjalizacji (kod, strona, zatrzymane ramki w linii) — wynik NIEKOMPLETNY, bez powtórki bez decyzji właściciela.
Następnie audyty offline po zatrzymaniu QEMU (atrybucja 11 par z kontraktem V5, weryfikacja magazynu z pełnym
przedziałem i NX fail-closed). Bez automatycznych powtórek.

## 9. Pomiary zasobów

Wszystkie obciążenia przez uruchamiacz: 768M/1G/swap 0, `-j1`, GCC/G++ 13, sekwencyjnie. Szczyty: budowa 340 MiB,
weryfikacja (W^X, R1B, audyt stosu) 558 MiB, regresje AUD-R/migawka 289/273 MiB, kampanie ≤ 88 MiB, testy ≤ 62 MiB.
Swap obciążeń 0 MiB. Minimalne MemAvailable w trakcie 4 030 MiB (weryfikacja). Limity, oomd, swap i page cache bez zmian;
żadne dowody nie zostały usunięte.

## 10. Inwentarz zmian (bez commitu)

| Plik | Zmiana V5 |
|---|---|
| `narzedzia/fixtures/diag6s5a_r5/diag6s5ar5_epoki.h` | nowy — deskryptor formatu 4 z polami zatrzymanych ramek |
| `narzedzia/fixtures/diag6s5a_r5/diag6s5ar5_magazyn.h` | nowy — inicjalizacja fail-stop (kod wspólny jądro/host), decyzja o zatrzymaniu, linia COM1 |
| `narzedzia/fixtures/diag6s5a_r5/zastosuj_latke_r5.py` | nowy — łatka v5 (środowisko jądra bez zwolnień, zatrzymanie, hak kernel.cpp) |
| `narzedzia/brb/migawka_6s5a.py` | `przedzial_magazynu`, `magazyn_v4(…, mapa_rozmiar)`, `OKNO_HHDM`, `DOMENA_64` |
| `narzedzia/brb/atrybucja_tablic_6s5a.py` | NX fail-closed (EFER.NXE wymagane), domena PMM z układu migawki |
| `narzedzia/brb/manifest_narzedzi_kvm3p.py` | `przygotowanie_kvm3v5.py` w punktach wejścia |
| `narzedzia/brb/przygotowanie_kvm3v5.py` | nowy — przegląd PT, kontrakt, weryfikacja (fail-closed) |
| `narzedzia/brb/mutanty_kvm3v5.py` | nowy — definicje kampanii V5 |
| `testy/test_magazyn_kvm3v5_host.cpp` | nowy — test hosta polityki fail-stop |
| `testy/test_przygotowanie_kvm3v5.py`, `testy/mutant_modulu_kvm3v5.py` | nowe |
| `testy/test_kvm3v4.py` | D7–D7e, D6d (NX fail-closed), D6g, D6h; `magazyn_v4` z domeną |
| `docs/brb/faza-6-s-5a-kvm3-przygotowanie-v5.md` | ten raport |
| `docs/brb/faza-6-s-5a-akceptacja-natywna-kvm3-v4.md` | bez zmian (nieskomitowany raport V4-NATIVE) |

Skrypty i dowody: `.brb-build/6s5a-kvm3-v5/` (diag-v5/{wypakuj,buduj,weryfikacja}.sh, elf/, kontrakt.sh, kontrakt-1/,
test_host.sh, kampanie-{1,2}.sh, regresje.sh, budowa.sh, mutanty-*, testy/, obciazenia/, tozsamosci-v5.txt).
Kod produkcyjny jądra, PMM/VMM, linker, Makefile, SHM, IST, scheduler, BRB, układ Ring 3, Tarcza, PZB, instalator,
aktualizacje — **bez zmian**. Brak commitów, gałęzi, push. BOOT-SAFE i 6-S.5b nie były implementowane.

## 11. Ograniczenia i UNKNOWN

* **NATIVE NOT RUN.** Zachowanie `cli; hlt` w KVM, kompletność linii COM1 przy zatrzymaniu i rzeczywisty wynik weryfikacji
  HHDM w gościu — UNKNOWN do sesji natywnej. Test hosta dowodzi decyzji i polityki, nie zatrzymania CPU.
* NMI / SMI nie są maskowane przez `cli`; po NMI pętla wraca do `hlt` (IST NMI z 63c3f30). Zatrzymanie ≠ wyłączenie
  maszyny — sesję kończy adapter (znacznik porażki) lub budżet.
* `__stack_chk_fail` w `diag6s5ar4_uzbroj` — ścieżka produkcyjna ochrony stosu (nie przez HHDM magazynu); nieanalizowana
  natywnie.
* Kontrole VA w `przedzial_magazynu` są redundantne przy obecnej bazie i oknie HHDM (mutanty równoważne, §5).
* Margines obrazu 16 384 B — każda kolejna rozbudowa instrumentacji może przekroczyć granicę (bramka to zablokuje).
* Kontrakt kontrakt-1 opisuje nieskomitowane narzędzia; wymaga ponownego wygenerowania po commicie.
* Przyczyna źródłowa V3: 3 elementy UNKNOWN z raportu V4 (§2.4) bez zmian. H1–H4, V4N-3 (= H3) — OTWARTE.

## 12. Klasyfikacja

| Pozycja | Klasyfikacja |
|---|---|
| V4N-1 (niebezpieczny rollback) | **POPRAWIONE (host + ELF statycznie)**; natywnie NOT RUN |
| V4N-2 (przedział VA/PA) | **POPRAWIONE (host)** |
| Utwardzenie skryptów | **POPRAWIONE (host)** |
| Budowa V5, bramki, W^X, R1B, stos | **PASS** |
| Sesja natywna KVM-3 v5 | **NIE URUCHOMIONO — wymaga decyzji właściciela** |
| 6-S.5a, ZT-12 | OTWARTE |
