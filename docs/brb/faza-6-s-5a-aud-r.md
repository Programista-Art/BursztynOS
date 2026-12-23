# Faza 6-S.5a-AUD-R — korekty niezależnego przeglądu i końcowa akceptacja hostowa

Data: 2026-12-09. Gałąź `feature/bootloader`, HEAD `63c3f30549e1c7fc147a288201c1f537ae2bdfaa`, zmiany
**niezatwierdzone** w drzewie roboczym (bez commitów, gałęzi, push). Dowody: `.brb-build/6s5a-aud-r/`
(dowody `.brb-build/6s5a-aud/`, `.brb-build/6s5a-ist/`, `.brb-build/6s5a-nat/` — nienaruszone). Raport AUD
(`docs/brb/faza-6-s-5a-aud.md`) zachowany bez zmian; werdykty KVM-2 bez zmian.

## 0. Status

| Pozycja | Status |
|---|---|
| R1 — tożsamość artefaktów | **POPRAWIONE (host)** — tryb syntetyczny / natywny rozdzielony; akceptacja natywna wymaga niezależnego kontraktu tożsamości |
| R2 — atrybucja bez PMM = WYJAŚNIONE | **POPRAWIONE (host)** — obowiązkowy zestaw dowodów, zgodność migawek, kody 0/1/2 |
| Kompletność migawki / zasoby | **POPRAWIONE (host)** — lista źródeł natywnych zdefiniowana w narzędziu, surowe struktury SHM / strefy kodu / ACPI, limity wejścia |
| Adapter KVM-3 (`sesja_kvm3_6s5a.py`, `kvm3-1`) | **GOTOWY (atrapy QMP)** — QEMU **nie uruchomione** |
| Jądro diagnostyczne KVM-3 | **ZBUDOWANE** (GCC 13, `-j1`), ISO zbudowane, **nie uruchomione**; W^X / R1B / stos PASS |
| Przegląd IRQ / MMIO | MMIO z MADT (nie ze stałych); cele priorytetowe — §9; **UNKNOWN pozostaje** |
| Regresje / mutacje | **99/0, 57/0, 45/0; mutanty 65/65 wykrytych** (§10–§11) |
| Akceptacja natywna (KVM-3) | **NOT RUN** — procedura §13, wymaga osobnej autoryzacji |
| 6-S.5a / ZT-12 | **NIEZAMKNIĘTE** |
| Gotowość produkcyjna | **UNCONFIRMED** |

CLAIM IS NOT PROOF. INCOMPLETE IS NOT PASS. MISSING EVIDENCE IS NOT ZERO. INTERNAL CONSISTENCY IS NOT PROVENANCE.
HOST PASS IS NOT NATIVE PASS. Wszystkie PASS w tym raporcie dotyczą fikstur, atrap QMP i artefaktów na dysku hosta.

## 1. Odtworzenie defektów (moduły sprzed R, `.brb-build/6s5a-aud-r/odtworzenie/rob-1/odtworzenie.json`)

Uruchomione na kopiach modułów sprzed korekt (sha: `migawka_6s5a` `e160e89d…`, `audyt_offline_6s5a` `5ec72255…`,
`atrybucja_tablic_6s5a` `2b841f54…`, `audyt_tablic` `9a399f07…`), obciążenie `audr-odtworzenie-1`.

| Defekt | Wejście | Wynik (przed R) |
|---|---|---|
| R1 | migawka fikstury (`artefakty = {"fikstura":"pomiar"}`) | `audyt_offline` **PASS, kod 0** |
| R1 | ta sama, `artefakty = {}` i przeliczony manifest | **PASS, kod 0** — brak jakiejkolwiek tożsamości |
| R2 | ta sama migawka bez `pmm-wolne` / `pmm-dostepne` jako przed i po | tablice 387/387, `ramki_przydzielone` **0**, **WYJAŚNIONE, kod 0**, `braki []` |
| R2 (kontrast) | `audyt_offline` tej samej migawki bez PMM | NIEKOMPLETNE, kod 2 (audytor wiedział, atrybucja nie) |

Przyczyny: (R1) offline nie rozróżniał fikstury od maszyny, a jedyne „tożsamości” pochodziły z samej migawki;
(R2) `porownaj` używał `pmm=None` jako „brak zmian”, brak listy obowiązkowych dowodów, `main` zawsze zwracał 0.

## 2. Korekta R1 — tożsamość artefaktów (`migawka_6s5a.py` v2, `audyt_offline_6s5a.py`)

- Format migawki **v2** (v1 czytany tylko syntetycznie): `meta.tryb ∈ {syntetyczny, natywny}`.
- `audyt_offline_6s5a.py --tryb` **wymagany**; natywny wymaga `--kontrakt` i `--punkt`, syntetyczny ich nie przyjmuje (kod 64).
  Kody: **0 = PASS natywny**, **10 = PASS-SYNTETYCZNY** (fikstura nigdy nie daje 0), 1 = FAIL, 2 = NIEKOMPLETNE / odrzucona,
  3 = błąd wewnętrzny, 130 = przerwanie.
- **Kontrakt tożsamości** (`bursztyn-kontrakt-tozsamosci-kvm3`, ≤ 64 KiB): commit (40 hex), `rodzaj_artefaktu`
  (produkcyjny / diagnostyczny), SHA-256: ELF, stripped, ISO, BRB EFI, układ struktur (`uklad_sha256`), adapter;
  `instrumentacja_sha256` (wymagana dla diagnostycznego, null dla produkcyjnego), `sesja`, uporządkowana lista `punkty`.
  Generator: `narzedzia/brb/kontrakt_kvm3_6s5a.py` — skróty liczone **z plików na dysku**, nie z migawki.
- `sprawdz_tozsamosc`: migawka v2, tryb natywny, bez znacznika fikstury; każde pole artefaktów == kontrakt;
  tożsamość układu **liczona z danych układu w migawce** (`uklad_jadra_kvm3.kanoniczny`), nie z deklarowanego pola;
  układ z ELF kontraktu; rodzaj zgodny; punkt oczekiwany przez operatora ∈ kontrakt, == punkt migawki, numer == pozycja;
  kontrakt **nie może leżeć w katalogu migawki**. Każdy błąd → `werdykt_akceptacji = NIEKOMPLETNE`.
- `werdykt_akceptacji` natywny = PASS tylko przy: tożsamość zgodna ∧ wszystkie źródła natywne kompletne ∧ brak
  konfliktów ∧ audyt ramek PASS ∧ inspekcja IST PASS. Syntetyczny: zawsze `NIE-DOTYCZY (fikstura syntetyczna)`.

**Granica zaufania.** Kontrakt jest zaufany, bo powstaje z artefaktów przed sesją i jest przechowywany poza katalogiem
sesji; migawka jest zaufana tylko w zakresie, w jakim jej dane (układ, artefakty, surowe bajty) zgadzają się
z kontraktem i między sobą. Narzędzie **nie** dowodzi, że bajty migawki pochodzą z maszyny: migawka o identycznych
danych i tożsamościach, spreparowana na hoście, jest nierozróżnialna (test I3b dokumentuje to jawnie). Pochodzenie
gwarantuje proces (adapter, katalog sesji, dziennik QMP, skróty), nie format.

## 3. Korekta R2 — atrybucja (`atrybucja_tablic_6s5a.py`)

- Obowiązkowy zestaw obu migawek: `WYMAGANE_ATRYBUCJA` (rejestry, tablice, PMM wolne + dostępne, rejestr VMM, procesy,
  HHDM zakresy / wyłączenia / liczby, kontrakt, mapa MB2, MMIO). Brak albo niekompletne → **NIEKOMPLETNE**;
  brak dowodu nie jest zerem przydziałów.
- Zgodność pary: ten sam układ, ELF, commit, sesja (wymagana); punkty różne i uporządkowane (`numer przed < numer po`);
  mapy PMM o długości = `mapa_rozmiar` z układu; **identyczna domena dostępności**; wolne ⊆ dostępne w obu;
  natywnie obie migawki zgodne z kontraktem (`--punkt-przed`, `--punkt-po`).
- Przejście: każdy korzeń (baza, rejestr VMM, przestrzenie procesów) w całości — 512 wpisów (przed R: dolna połowa dla
  korzeni procesów) — przynależność tablic górnej połowy do każdego korzenia zachowana (test A7). Liście poddrzewa
  przetwarzane raz na (tablica, VA, U, połowa); przynależność rejestrowana zawsze; przedziały scalane (pamięć:
  57 MiB → 0,5 MiB na migawkę testową).
- Liście: alias bezpośredni **autoryzowany** — HHDM (U=0, górna połowa, PA = VA − HHDM, w autoryzacji modelu HHDM
  audytora) albo tożsamość nadzorcy (U=0, dolna połowa, VA = PA < 4 GiB) — nie wyjaśnia ramki; ten sam kształt
  liczbowy poza autoryzacją = **alias-nieautoryzowany** (→ NIEWYJAŚNIONE, test A6).
- Kategorie przydzielonych ramek: tablica / liść / pochodzenie-ze-zdarzenia / alias-nieautoryzowany / niewyjaśniona.
- Kody: **0 WYJAŚNIONE, 1 NIEWYJAŚNIONE, 2 NIEKOMPLETNE** (także migawka odrzucona), 3 błąd, 64 argumenty.
- Pole `ograniczenia` w każdym wyniku: dwie migawki dają stan **netto** — przydziały zwolnione w oknie i kolejność
  operacji są niewidoczne bez kompletnego bufora zdarzeń; „tablica/liść” mówi, czym ramka jest w migawce PO, nie kto ją
  przydzielił. **Pełnego pochodzenia z dwóch migawek nie twierdzimy.**
- Zdarzenia diagnostyczne (§6): okno = numery `[zapisane_przed, zapisane_po)` z migawki PO; przepełnienie, bufor
  nieuzbrojony, licznik malejący, luka w numeracji, brak bufora w artefakcie diagnostycznym → NIEKOMPLETNE.

## 4. Kompletność migawki i zasoby (`migawka_6s5a.py`)

**Obowiązkowe źródła natywne** (`WYMAGANE_NATYWNE`, zdefiniowane w narzędziu — usunięcie wpisu z manifestu daje
`brak wymaganego zrodla … (brak dowodu nie jest zerem)`): rejestry, tablice, PMM wolne / dostępne, rejestr VMM,
procesy + `proc-generacje`, HHDM zakresy / wyłączenia / liczby, kontrakt BMPK + mapa MB2, MBI, ACPI XSDT/RSDT + MADT,
MMIO (z MADT), SHM: obiekty, wskaźniki tablic mapowań, generacje, zajęte, tablice mapowań per proces
(`shm-mapowania-pN`, w tym `wycofywane`), tablice ramek per obiekt (`shm-fizyczne-oN`), metadane strefy kodu
(stan + licznik odwołań), TSS / GDT / IDT / stosy awaryjne, segmenty obrazu, CPU z dowodem hiperwizora;
diagnostycznie dodatkowo `diag-zdarzenia`.

Kontrole:
- **SHM z surowych struktur** (`shm_z_surowych`): rekordy dla audytora rekonstruowane z obiektów, tablic mapowań i
  tablic ramek; generacja obiektu == `shm_generacje`; licznik `mapowania` == liczba rekordów; brak tablic,
  nadmiarowe pliki, obiekt nieaktywny w mapowaniu, proces bez przestrzeni, pola bool spoza 0/1 → konflikt;
  twierdzenia (`dodatki['shm']`) tylko **porównywane** z rekonstrukcją.
- **Strefa kodu** (`kontrola_ramek_kodu`): liść U+X na ramce niezapieczętowanej → **FAIL**
  (`kod-U-X-na-ramce-niezapieczetowanej`); stan przejściowy w punkcie kontrolnym, licznik odwołań ≠ liczba liści U+X
  → konflikt.
- **ACPI/MMIO**: MBI (tag końcowy wymagany) → RSDP (tag 15 / 14, sumy) → XSDT/RSDT (adres == RSDP, suma) → MADT
  (adres ∈ wpisy SDT, suma) → LAPIC (+ override typ 5) + IOAPIC (typ 1); `meta.mmio` musi być równe MADT.
- **CPU**: MAXPHYADDR == QOM `phys-bits` (albo host przy `host-phys-bits`), Page1GB == QOM `pdpe1gb`; bez dowodu → konflikt.
- **Generacje procesów**: żywy proces z generacją 0 albo powtórzone generacje → konflikt.
- **Domena PMM**: wolne poza dostępnymi → konflikt (audyt i atrybucja).
- **Zasoby**: rozmiar manifestu (≤ 1 MiB) sprawdzany `stat()` **przed** odczytem; ≤ 160 plików / źródeł; każdy plik ≤ 64 MiB;
  suma deklarowanych długości ≤ **96 MiB** sprawdzana **przed** odczytem danych; odczyt `read(n+1)` ograniczony;
  nieznany obszar / plik / format → odrzucenie; **schemat długości** każdego obszaru z układu / rejestrów / nagłówków;
  sprzeczne źródła (dynamiczne nazwy) → odrzucenie. Budżet audytora 640 MiB bez zmian.

## 5. Adapter sesji KVM-3 (`narzedzia/brb/sesja_kvm3_6s5a.py`, wersja `kvm3-1`)

Historyczny `sesja_6s5a.py` i kopie z `.brb-build/6s5a-nat/v2/` — **bez zmian**. Nowy adapter:
- przed startem: kontrakt + skróty ELF / stripped / ISO / EFI / adaptera + tożsamość układu (kvm3-1, bez braków,
  z ELF kontraktu, rodzaj zgodny) — niezgodność = odmowa (kod 4); bez `--wykonaj-kvm3` tylko ta kontrola;
- adresy wyłącznie z artefaktu: `uklad_jadra_kvm3` (DWARF + `nm -C -S`) i `inspekcja_ist_6s5a.parsuj_nm` (nazwy ze
  spacjami); zakresy okna z rozmiarów symboli `diag6s5a_okno_audytu`, `czas_monotoniczny_ns()`, `hpet_odczytaj_tick()`
  (dokładnie jedno dopasowanie z rozmiarem); `stos_ist_double_fault` **nieużywany**;
- punkt rozpoznawany tylko po kompletnej linii `PUNKT <n> OKNO ms=<d>\n`; kolejność = kontrakt;
- po `stop`: `query-status` (running = false, status = paused); ponowny odczyt COM1 (brak `KONIEC-OKNA`); rejestry
  parsowane **ściśle** (RIP, RFL, RSP, CS, CR0, CR3, CR4, EFER — każde dokładnie raz, pełna szerokość); IF = 0, CPL = 0,
  CR3 = baza z twierdzenia punktu; RIP w oknie albo w funkcji zegara z adresem powrotu do okna w 64 słowach stosu;
- przechwycenie **nowym czytnikiem** (`ZrodloQMP` + nowy plik tymczasowy) per punkt, z tymi samymi zweryfikowanymi
  rejestrami; po przechwyceniu ponownie status + rejestry (VM nieruchoma);
- publikacja: `.staging-NN-<n>` → `wczytaj_migawke` (weryfikacja zapisu) → `rename`: `migawka-NN-<n>` tylko gdy
  komplet + VM nieruchoma; inaczej `NIEKOMPLETNA-NN-<n>`; błąd zapisu → `NIEUDANA-NN-<n>`; istniejący katalog nigdy
  nadpisywany;
- `cont` **dopiero po** przechwyceniu (także po błędzie); `punkt-NN-<n>.json` zapisywany atomowo z rejestrami surowymi;
- punkty pominięte jawnie: POMINIĘTY (okno minęło / dwa okna naraz / QEMU nie działa), POZA-KOLEJNOŚCIĄ,
  NIEOCZEKIWANY; rozliczenie: każdy punkt kontraktu PRZECHWYCONY albo sesja **NIEKOMPLETNA**;
- audyty odroczone: `audyty-odroczone.json` z poleceniami `audyt_offline` (każdy punkt) i `atrybucja` (kolejne pary),
  wykonywane po zatrzymaniu VM;
- profil QEMU identyczny z KVM-2 (jeden port szeregowy, bez COM2, 2 GiB, 1 vCPU, `-accel kvm`), budżet 300 s
  (wątek-strażnik `kill`), `query-kvm` enabled/present, MemAvailable ≥ 4096 MiB, `WylacznoscQemu`.

## 6. Jądro diagnostyczne KVM-3 (izolowana kopia, bez zmian źródeł produkcyjnych)

Nakładka `narzedzia/fixtures/diag6s5a_r/` (`diag6s5ar_zdarzenia.h`, `zastosuj_latke_r.py`): najpierw łatka 6-S.5a
(bez zmian), potem — wyłącznie pod `-DBURSZTYN_DIAG_6S5A_R=1` — bufor zdarzeń ramek:
- statyczny `g_diag6s5ar_bufor` (.bss, 8192 × 40 B, nagłówek 64 B, rozmiar 327 744 B, `extern "C"`), liniowy **bez
  zawijania**: po zapełnieniu tylko `przepelnienie++`; numer = indeks + 1; zapis przy IF = 0 (pushfq/cli/przywrócenie);
  brak alokacji, blokad, wywołań PMM/VMM w rejestratorze; uzbrajany `diag6s5ar_uzbroj()` tuż przed
  `Diag6s5a::przebieg()` (przed K0);
- opakowania (oryginalne ciała bez zmian, przemianowane): `ZaalokujRamke`, `ZaalokujRamkeWZakresie` (1),
  `ZwolnijRamke` (2, żądanie — strażnik może odmówić), `ZaalokujCiagleRamki` / `ZwolnijCiagleRamki` (5 / 6, poziom =
  liczba ramek), `alokuj_tabele_stron` (3, PA przez `WirtualnyDoFizycznego`), `zwolnij_ramke_tablicy` (4);
  `zrodlo` = adres powrotu (funkcja wywołująca → poziom tablicy offline z symboli), `cr3` = korzeń aktywny;
- brak licznika produkcyjnego, mapy odwrotnej, zmiany polityki.

Budowa: `.brb-build/6s5a-aud-r/diag-v2/` (`wypakuj_diag.sh`, `buduj_diag.sh`, `weryfikacja.sh`), źródło HEAD
`63c3f305…` (`git archive`, bez docs), GCC/G++ 13, `-j1`, pod uruchamiaczem (768M/1G/swap 0).
Pierwsza budowa `diag/` (zachowana): ostrzeżenie `'used' attribute ignored` z nakładki (atrybut na deklaracji) →
poprawka nakładki → `diag-v2`. v2: 29 ostrzeżeń = tyle samo co KVM-2 (żadne z nakładki), 2:55,7, szczyt 340 MiB.

| Artefakt diagnostyczny v2 | SHA-256 |
|---|---|
| ELF `system_operacyjny.bin` | `28af62f95dd534d2340035da10992729289ad2f467f7cac25864a7fe955b1ae3` |
| stripped `jadro-diag-kvm3.stripped` | `17b1fdc4a648f652d21bf291a7c1d5f66ab8129f225abf295ffdab293843a7a1` (= v1) |
| ISO `BursztynOS-BRB-kvm3-diag.iso` (41 506 816 B) | `28516e68f70084c3c7addeaa539f02d4a1881ef05edfed408c6f149645566c8a` (= v1) |
| BRB EFI `brb-x64.efi` | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` |
| układ kvm3 diag (`uklad-kvm3-diag-v2.json`) | `uklad_sha256 de905402803feb1621b623dd7e140573421439b53fa0be370eee5a8e3eed8cd6`, braki [] |
| lista plików instrumentacji | `6b3c3942532aac4350cfa1c0c2e9b6ea694655f86d46bdff7a5be8e24653bc9d` |
| `diag-latka.diff` | `4ade9a67343cd5a016fbbfdd5ad2bc2f533c4667fbd4e4d8af08d8fd77177dee` |

Weryfikacja (`audr-diag2-weryfikacja`): **W^X z ELF** 124/0, **R1B** PASS 201 / FAIL 0 (skan 0), **audyt stosu** PASS
(max ramka 5536 B < 6144). Symbole: `g_diag6s5ar_bufor` 0xabf940 (0x50040 B), `diag6s5a_okno_audytu` 0x1bb7f0 (0x32),
`czas_monotoniczny_ns()` 0x11bb00, `hpet_odczytaj_tick()` 0x11ba60. Przesunięcia DWARF bufora = fikstura testowa.
Korekta narzędzia układu: `gdb set max-value-size unlimited` (bufor > 64 KiB); układ produkcyjny IST po korekcie
**identyczny** (`25d207e6…` v2 = v3).

Artefakty produkcyjne IST **niezmienione**, nieprzebudowane: ELF `dff9e44fc6f252ed5df2259e5fffb9c35f7e3957dbc9adabceca2b795897af95`,
stripped `26c7641026312ed17accb45877ae7e813e18abe57758ab4f5463f04078a8d59c`.

## 7. Fikstura natywna i testy

`testy/fikstura_kvm3.py` — świat syntetyczny zakodowany do surowej pamięci fizycznej przez **niezależny koder**
(bajty wg przesunięć DWARF IST): procesy, rejestr VMM, PMM, HHDM, BMPK, MBI (RSDP 2.0 → XSDT → MADT), SHM (serie
ciągłe → obiekty / mapowania / tablice ramek), generacje, strefa kodu, bufor diag; źródło protokołu migawki i atrapa QMP
(`info registers`, `xp`, `pmemsave`, `stop/cont`, `query-status`, `qom-get`, usterki wstrzykiwane).

| Test | Wynik | Szczyt |
|---|---|---|
| `testy/test_aud_r_6s5a.py` (I: R1, C: kompletność / zasoby, A: R2) | **PASS 94/0** (`audr-test-r-5`) | 282,5 MiB |
| `testy/test_sesja_kvm3_6s5a.py` (S1–S14, adapter) | **PASS 57/0** (`audr-test-sesja-4`) | 91 MiB |
| `testy/test_migawka_6s5a.py` (regresja, dostosowana do v2) | **PASS 45/0** (`audr-test-mig-3`) | 280 MiB |

Zmiany w `test_migawka_6s5a.py`: wersja nieobsługiwana 99 (2 jest teraz poprawna); CLI z `--tryb syntetyczny`,
PASS fikstury = kod 10 / `PASS-SYNTETYCZNY`; P1–P3 z metadanymi sesji i numerów punktów; **P4 (ta sama migawka)
oczekuje teraz NIEKOMPLETNE** (było WYJAŚNIONE — to był defekt R2).

Pomiar k4 natywny v2 (`pomiar-2/`): 4 korzenie, 340 000 liści, 694 tablice, wszystkie źródła natywne kompletne,
tożsamość zgodna, audyt ramek **PASS**, **73,4 MiB** (budżet 640), 2,39 s; akceptacja **FAIL** wyłącznie z inspekcji IST
fikstury (zerowy TSS) — zgodnie z zasadą „naruszenie sklasyfikowane nie jest PASS”. Przebieg 1 (`pomiar/`) dał
NIEKOMPLETNE: koder SHM fikstury łączył nieciągłe VA w jedno mapowanie — rekonstrukcja z surowych wykryła
niezgodność z twierdzeniami (13 = 13 rekordów, różna treść); naprawiony koder fikstury, nie narzędzie.
`audyt_tablic.py` **niezmieniony** → pomiar czterech korzeni AUD (76,2 MiB) obowiązuje; nie powtarzano.

## 8. MMIO

Jądro: LAPIC 0xFEE00000 i IOAPIC 0xFEC00000 są stałymi w `jadro/mm/pmm.cpp` (komentarz: MADT powinno je zastąpić).
Stałe konwencjonalne **nie są dowodem**. Migawka natywna wylicza MMIO z ACPI MADT odczytanego z pamięci gościa
(MBI → RSDP → XSDT/RSDT → MADT, sumy kontrolne, adresy krzyżowo) i wymaga `meta.mmio == MADT`. Rozbieżność
stałych jądra z MADT ujawni się jako różnica wykluczeń HHDM (narusza model) albo konflikt — nie jest maskowana.
HPET (ACPI `HPET`) nie jest wejściem modelu wykluczeń audytora; jego mapowanie, jeśli istnieje w oknie HHDM, podlega
zwykłym regułom audytora.

## 9. Przegląd IRQ — cele priorytetowe

Narzędzie `irq_cele_pobrane_aud_r.py` (ELF IST `dff9e44f`): czy funkcja z kategorii SHM / PMM / mapowania dolnej
połowy / niszczenia przestrzeni może być celem któregokolwiek z **44 WSKAŹNIK + 32 NIEZNANE** miejsc. Warunek
konieczny: adres funkcji **ucieka** (zapis do pamięci, argument, push, porównanie) albo leży w danych statycznych.
Jądro używa `-mcmodel=large`: wywołanie bezpośrednie = `movabs $f,%REG; call *%REG` — pierwszy przebieg narzędzia
liczył to jako pobranie (wszystkie trafienia `movabs`) i został **odrzucony**; v2 analizuje użycia rejestru (skan do
redefinicji; przy skoku wstecz — cała funkcja; podrejestry; każde inne użycie = ucieczka, konserwatywnie).

Wynik końcowy **v3** (`irq/cele-pobrane-dff9e44f-v3.json`, `audr-irq-cele-3`, 22 MiB, 1,6 s). Między v2 a v3
dodano semantykę ABI SysV: `call` niszczy rejestry ulotne (rax, rcx, rdx, rsi, rdi, r8–r11), więc skan na nim się
kończy; `nop*` nie jest użyciem. v2 (`-v2.json`) zachowano: wartość zwracana po `call *%rax` liczyła się tam jako
pobranie adresu.

| Kategoria | Funkcji | Adres możliwie uciekający (konserwatywnie) |
|---|---|---|
| SHM | 6 | 1 — `bws_nowoczesne_odmapuj_shm_procesu` |
| PMM | 8 | 3 — `ZaalokujRamke`, `ZaalokujRamkeWZakresie`, `ZwolnijRamke` |
| DOLNA-POŁOWA | 18 | 5 — `mapuj_segment_z_pliku`, `mapuj_strone_wewnetrznie`, `VmmMapujNowaStroneJadra`, `VmmOdmapujStroneJadra`, `VmmOdmapujStroneWspoldzielonaWPrzestrzeni` |
| NISZCZENIE | 3 | 2 — `VmmZniszczPrzestrzenProcesuSprawdzona`, `ZniszczPrzestrzenAdresowaProcesu` |

Pozostałe trafienia to głównie `push` rejestru nieulotnego (zapis rejestru przed ponownym użyciem; narzędzie nie
śledzi `pop`), `test`/`cmp` po wywołaniu (wartość zwracana w rejestrze nieulotnym jest nierozróżnialna od adresu
bez analizy przepływu danych), jeden fałszywy podrejestr (`out %al,(%dx)` po `movabs …,%rdx`) i zapisy do ramki
stosu w `uruchom_program_z_pliku_impl`. Żadne z nich **nie jest dowodem** pobrania adresu ani jego braku. Wszystkie
12 funkcji pozostaje kandydatami (UNKNOWN). Pozostałe 23 funkcje kategorii priorytetowych w tym binarium mają tylko
wywołania bezpośrednie (`movabs` + `call` bez ucieczki) i nie występują w danych statycznych (4 i 8 bajtów).

**44 miejsca WSKAŹNIK nie są liczone jako rozwiązane** (prawdziwe wywołania przez wskaźniki — grafika, AC97,
klawiatura); **32 NIEZNANE pozostają UNKNOWN**. Wynik zawęża tylko zbiór możliwych celów priorytetowych przy
założeniach Z1–Z3; nie jest dowodem braku ścieżki IRQ → SHM/PMM.

## 10. Mutacje

Definicje: `narzedzia/brb/mutanty_aud_r_6s5a.py` → `.brb-build/6s5a-aud-r/mutanty-definicje-2/` (wszystkie wzorce
jednoznaczne); runner `mutanty_audytora_6s5a.py` (bez zmian), opakowanie `testy/mutant_modulu_aud_r_6s5a.py`.

| Kampania | Moduł (sha) | Mutanty | Wynik | Czas | Szczyt |
|---|---|---|---|---|---|
| `mutanty-2-sesja-r` | `sesja_kvm3_6s5a` `e8df3090…` | 18 | **18/18 WYKRYTY** | 109 s | 546,5 MiB |
| `mutanty-3-offline-r` | `audyt_offline_6s5a` `6203273f…` | 6 | 5 wykrytych, **OR6 przeżył** | 518 s | 296,5 MiB |
| `mutanty-3-atrybucja-r` | `atrybucja_tablic_6s5a` `abe38046…` | 16 | 15 wykrytych, **AR15 przeżył** | 1231 s | 302,4 MiB |
| `mutanty-3-migawka-r` | `migawka_6s5a` `d389be55…` | 25 | 23 wykryte, **MR10, MR25 przeżyły** | 1872 s | 311,5 MiB |
| `mutanty-5-*` (powtórka: OR6, AR15, MR10, MR25 + oryginał) | j.w. | 4 | **4/4 WYKRYTY**, oryginał czysty | ~300 s | — |

Przeżyłe mutanty pokazały luki w testach, nie w narzędziach. Dodano asercje w `test_aud_r_6s5a.py`:
- **I4c** — offline bez `--tryb` → 64, bez pliku wyniku;
- **C3** — nieznany obszar odrzucony już na manifeście, przed odczytem danych (MR10: dawniej odrzucała go dopiero późniejsza kontrola schematu);
- **A5d** — przy domenie wolne ⊄ dostępne atrybucja odmawia przed liczeniem przydziałów (`ramki_przydzielone = null`);
- **C14 / C14b** — źródło oznaczone jako niekompletne daje jawny brak, a obszar obecny przy źródle niekompletnym oznacza sprzeczność i odrzucenie.

Pierwsza wersja C14 (`audr-test-r-6`, seria 4) błędnie zostawiała obszar w migawce. Narzędzie słusznie odrzuciło taką
migawkę, a wynik tej serii zachowano. Mutanty wykryte w serii 3 oceniono testem sprzed tych asercji; asercje tylko
dochodzą, więc wcześniejsze wykrycia pozostają ważne. **Łącznie 65/65 mutantów wykrytych.**

Przebiegi niediagnostyczne (zachowane): `mutanty-sesja-r` (1): 16 wykrytych, 2 BŁĄD_INFRASTRUKTURY (test kończył się
wyjątkiem zamiast FAIL — poprawka: `sys.excepthook` → FAIL, ochrona odczytów); `mutanty-{offline,atrybucja,migawka}-r`
(1) i `mutanty-2-*` (offline/atrybucja/migawka): **BLOCKED przez strażnika W6** (`memory.current` zakresu → 767 MiB:
pamięć podręczna stron ~122 MB plików fikstur na mutanta). Limity **nie** zostały zmienione; opakowanie usuwa po
przebiegu odtwarzalny katalog roboczy (`rob-usuniety.txt`), test atrybucji zużywa mniej pamięci (§3). W przebiegu 1
AR1 przeżył: test A1 porównywał migawkę z samą sobą (NIEKOMPLETNE z porządku, nie z braku PMM) — dodano A1b
(para uporządkowana, usunięte tylko PMM).

## 11. Regresje i niezmienność

- Źródła produkcyjne: `git status` — zmienione tylko `narzedzia/`, `testy/`, `docs/` (jądro, rozruch, sterowniki,
  programy, Makefile, linker — bez zmian względem `63c3f30`).
- Moduły rdzenia sprzed R (`przed-R/SHA256SUMS`): `audyt_tablic.py`, `inspekcja_ist_6s5a.py`, `irq_przeglad_aud_6s5a.py`,
  `uklad_jadra_6s5a.py`, `sesja_6s5a.py` — **bez zmian**; raport AUD bez zmian.
- Testy: §7. Kampanie: §10.

- Końcowo: `test_aud_r_6s5a.py` **99/0** (`audr-test-r-7`, 287 MiB, 75 s); `test_sesja_kvm3_6s5a.py` 57/0;
  `test_migawka_6s5a.py` 45/0 (moduły od tych przebiegów bez zmian — sumy jak w kampaniach).
- Próba na sucho (`proba-na-sucho/`, bez QEMU): kontrakt z artefaktów diag v2 (`ed3fc449…`, błędy []), adapter bez
  `--wykonaj-kvm3`: `tozsamosc: ZGODNA`, okna z symboli (`diag6s5a_okno_audytu` 0x1bb7f0–0x1bb822,
  `czas_monotoniczny_ns()` 0x11bb00–0x11bbfa, `hpet_odczytaj_tick()` 0x11ba60–0x11baf2), `qemu: NIE URUCHOMIONO`;
  brak procesów qemu. Ten kontrakt jest **tylko próbny** (sesja `proba-na-sucho`) i nie służy do KVM-3.
- Artefakty IST: ELF `dff9e44f…` i stripped `26c76410…` — zgodne. Pliki AUD (`audyt_tablic.py`,
  `uklad_jadra_6s5a.py`, `test_audyt_ramek_6s5a.py`, `inspekcja_ist_6s5a.py`, `irq_przeglad_aud_6s5a.py`,
  `sesja_6s5a.py`, `mutanty_aud_6s5a.py`, `pomiar_audytora_aud_6s5a.py`, raport AUD) — **identyczne** z `przed-R/`;
  `przed-R/SHA256SUMS` OK. Pomiar czterech korzeni nie był powtarzany (rdzeń audytora niezmieniony).

## 12. Inwentarz zmian (drzewo robocze, bez commitów)

Zmienione w tej fazie (sha256 — pierwsze 16 znaków):

| Plik | Rodzaj | sha256 |
|---|---|---|
| `narzedzia/brb/migawka_6s5a.py` | zmieniony (v2) | `d389be55d0e2a86c` |
| `narzedzia/brb/audyt_offline_6s5a.py` | zmieniony | `6203273fabc56ac2` |
| `narzedzia/brb/atrybucja_tablic_6s5a.py` | zmieniony | `abe3804665b65692` |
| `narzedzia/brb/uklad_jadra_kvm3.py` | nowy | `7ae92aea898c7208` |
| `narzedzia/brb/sesja_kvm3_6s5a.py` | nowy | `e8df30905273fe0c` |
| `narzedzia/brb/kontrakt_kvm3_6s5a.py` | nowy | `2ccf75f3c464514a` |
| `narzedzia/brb/irq_cele_pobrane_aud_r.py` | nowy | `d6647f8a5d25bacb` |
| `narzedzia/brb/mutanty_aud_r_6s5a.py` | nowy | `c4cacd64c013d4ee` |
| `narzedzia/fixtures/diag6s5a_r/diag6s5ar_zdarzenia.h` | nowy (tylko diag) | `d353d4467ee619cd` |
| `narzedzia/fixtures/diag6s5a_r/zastosuj_latke_r.py` | nowy (tylko diag) | `e5a055a1461de4b5` |
| `testy/fikstura_kvm3.py` | nowy | `8f595e189f032b1e` |
| `testy/test_aud_r_6s5a.py` | nowy | `87ca9b5af658b4ec` |
| `testy/test_sesja_kvm3_6s5a.py` | nowy | `2ddcdbb25bb349a3` |
| `testy/test_migawka_6s5a.py` | zmieniony | `4f2c96e738ff580b` |
| `testy/mutant_modulu_aud_r_6s5a.py` | nowy | `353ff860a4781708` |
| `docs/brb/faza-6-s-5a-aud-r.md` | nowy (ten raport) | — |

Pozostałe nieśledzone / zmienione pliki pochodzą z AUD (bez zmian w tej fazie). Kopie przed R:
`.brb-build/6s5a-aud-r/przed-R/` (z `SHA256SUMS`).

## 13. Procedura KVM-3 (NIE WYKONANA — wymaga osobnej autoryzacji właściciela)

Warunki: KVM jedynym akceleratorem, jeden port szeregowy (bez COM2), gość 2048 MiB, 1 vCPU; zakres hosta
**MemoryHigh 2816M, MemoryMax 3G, Swap 256M, CPUQuota 300%**; MemAvailable ≥ 4096 MiB; budżet wykonania ≤ 300 s.
Uruchamiany jest **artefakt diagnostyczny v2** (nie produkcyjny).

1. Kontrola niezmienności przed: `sha256sum` artefaktów z §6, `git status` (bez zmian w źródłach produkcyjnych),
   ELF IST `dff9e44f…` / `26c76410…`.
2. Kontrakt (poza katalogiem sesji), np. `.brb-build/6s5a-kvm3/kontrakt-kvm-3.json`:
   ```
   python3 -I narzedzia/brb/kontrakt_kvm3_6s5a.py --commit 63c3f30549e1c7fc147a288201c1f537ae2bdfaa \
     --rodzaj diagnostyczny --elf .brb-build/6s5a-aud-r/diag-v2/diag-src/system_operacyjny.bin \
     --stripped .brb-build/6s5a-aud-r/diag-v2/iso/jadro-diag-kvm3.stripped \
     --iso .brb-build/6s5a-aud-r/diag-v2/iso/BursztynOS-BRB-kvm3-diag.iso --efi .brb-build/uefi/brb-x64.efi \
     --uklad .brb-build/6s5a-aud-r/diag-v2/uklad-kvm3-diag-v2.json --adapter narzedzia/brb/sesja_kvm3_6s5a.py \
     --instrumentacja .brb-build/6s5a-aud-r/diag-v2/diag-pliki-instrumentacji.sha256 --sesja kvm-3 \
     --punkty K0-baza,K1-A-B-zywe,K2-po-zakonczeniu-A,K3-po-F1,K4-F2-stan-terminalny,K5-po-aktywacjach-regionow,K6-koniec \
     --wyjscie .brb-build/6s5a-kvm3/kontrakt-kvm-3.json
   ```
   Właściciel zapisuje SHA-256 kontraktu poza repozytorium.
3. Kontrola na sucho (bez QEMU): `sesja_kvm3_6s5a.py --kontrakt … --iso … --elf … --stripped … --efi … --uklad …
   --katalog .brb-build/6s5a-kvm3/sesje` → `tozsamosc: ZGODNA`, zakresy okna.
4. Sesja (jedno wywołanie, pod zakresem z limitami KVM-3): to samo z `--wykonaj-kvm3`. Adapter: `query-kvm`, rozruch,
   7 punktów, `stop` → weryfikacja → przechwycenie → `cont`, rozliczenie, `audyty-odroczone.json`, `quit`.
5. Po zatrzymaniu VM — każdy audyt osobno pod uruchamiaczem (768M/1G/swap 0, audytor 640 MiB):
   `audyt_offline_6s5a.py <migawka> --tryb natywny --kontrakt <K> --punkt <P> --budzet-mib 640 --wyjscie …`,
   `atrybucja_tablic_6s5a.py <przed> <po> --tryb natywny --kontrakt <K> --punkt-przed … --punkt-po … --wyjscie …`.
6. Interpretacja: PASS punktu tylko `werdykt_akceptacji = PASS`; sklasyfikowane naruszenie nie jest PASS;
   NIEWYJAŚNIONE nie jest wyjaśnione; brak punktu / NIEKOMPLETNA migawka = sesja NIEKOMPLETNA.
   Inspekcja TSS/IDT/tablic stron **nie dowodzi** rzeczywistego wejścia wyjątku na stos IST; eksperymenty
   destrukcyjne (wywołanie #DF/NMI/#MC) **nie** są częścią procedury.
7. **Wykonanie diagnostyczne ≠ binarium produkcyjne.** Jądro diagnostyczne różni się instrumentacją; wynik KVM-3
   dotyczy artefaktu `28af62f9…`. Dla twierdzenia o produkcyjnym `dff9e44f…` potrzebny jest **osobny rozruch
   produkcyjny** (ISO z jądra stripped `26c76410…` — obecnie nie istnieje i nie był budowany; wymaga autoryzacji) co
   najmniej z kontrolą rozruchu i niezmienności obrazu w RAM; audyt ramek w punktach kontrolnych jest możliwy tylko w
   wariancie diagnostycznym.

## 14. Zasoby

Wszystkie obciążenia pod `uruchom_obciazenie.py` (MemoryHigh 768M, MemoryMax 1G, swap 0), sekwencyjnie, `-j1`.
Budowy diag: 370 / 340 MiB; testy: 282 / 91 / 280 MiB; k4: 28 (generacja) / 73 MiB (audyt); kampanie: 296–312 MiB (offline / atrybucja / migawka), 546 MiB (sesja); IRQ 22 MiB; test końcowy 287 MiB.
Przerwania strażnika (W6, pamięć podręczna stron) — §10, zachowane jako dowód; limity nie zwiększane.

## 15. Akceptacja

Proszę właściciela o akceptację korekt R1 / R2 / kompletności / adaptera / budowy diagnostycznej oraz o decyzję
w sprawie osobnej autoryzacji sesji KVM-3 (§13). Nie zamyka to 6-S.5a ani ZT-12; Faza 6-S.5b nie jest realizowana.
