# Faza 6-S.5a-AUD — korekta niezależnego audytora mapowań fizycznych, pamięć audytora i dowody offline

Data: 2026-12-09. Gałąź `feature/bootloader`, HEAD `63c3f30549e1c7fc147a288201c1f537ae2bdfaa` (= origin), zmiany
**niezatwierdzone** w drzewie roboczym (bez commitów, bez gałęzi, bez push). Dowody: `.brb-build/6s5a-aud/`.

## 0. Status

| Pozycja | Status |
|---|---|
| Korekta modelu HHDM audytora | **ZAKOŃCZONA (host)** — model niezależny pokrycie − wyłączenia; dowód na fiksturach i światach syntetycznych |
| Pamięć audytora (4 korzenie, ≥ 340k liści, budżet 640 MiB) | **PASS (host, syntetycznie)** — szczegóły w §5 |
| Migawka offline + re-audyt bez QMP | **GOTOWE (host)** — równoważność ścieżka żywa = offline na atrapie QMP; **brak migawki z prawdziwej maszyny** |
| Inspekcja IST | **GOTOWA (host)** — nie wykonana na żywym jądrze |
| Atrybucja tablic stron | **GOTOWA (narzędzie porównania migawek)** — 4+k / 2 ramki: **UNKNOWN** do KVM-3 |
| Przegląd IRQ (ograniczony) | **PASS warunkowy** — 0 groźnych celów w nadzbiorze; **32 miejsca UNKNOWN** pozostają |
| Mutacje | **PASS** — audytor 75/75, migawka 13/13, offline 3/3, IST 13/13 (wykryte asercjami fikstur); 0 równoważnych |
| Regresje hosta | **PASS** (strażnik: PASS samodzielnie; przebieg zagnieżdżony niediagnostyczny — §12) |
| Źródła produkcyjne | **NIEZMIENIONE** względem `63c3f30` (zweryfikowane, §12) |
| Wyniki KVM-2 K0/K3 (FAIL) i K1/K2/K4–K6 (NIEKOMPLETNE) | **ZACHOWANE bez zmian** — wyjaśnienie = **HIPOTEZA** |
| KVM-3 | **NOT RUN** — tylko plan (§13) |
| 6-S.5a-IST | **korekta oczekująca na potwierdzenie natywne** |
| 6-S.5a / ZT-12 | **NIEZAMKNIĘTE** |
| Referencyjny TCG | **BLOCKED** |
| Faza 6-R | **PARTIAL** |
| Pełna Faza 8 | **NOT IMPLEMENTED** |
| Gotowość produkcyjna | **UNCONFIRMED** |

CLAIM IS NOT PROOF. HOST PASS IS NOT NATIVE PASS. INCOMPLETE IS NOT PASS. Nic w tym raporcie nie potwierdza stanu
żadnej rzeczywistej maszyny; wszystkie PASS dotyczą fikstur, światów syntetycznych i atrap.

## 1. Stan wyjściowy (zweryfikowany)

- HEAD `63c3f305…` = `origin/feature/bootloader`; `origin/main` 0 za / 25 przed; drzewo czyste na starcie.
- Artefakty IST: ELF `dff9e44fc6f2…af95`, stripped `26c76410…d59c` — zgodne (sprawdzone ponownie na końcu, §12).
- Lista blobów HEAD bez `docs/`: `.brb-build/6s5a-aud/drzewo-HEAD-bez-docs.txt` (kontrola niezmienności).
- Kopie stanu przed zmianą: `audyt_tablic-przed-63c3f30.py` (sha `fd80c5fc…`), `test_audyt_ramek_6s5a-przed-63c3f30.py`
  (`cbee5f07…`).

## 2. Rekonstrukcja awarii audytora z KVM-2 (werdykty historyczne bez zmian)

Werdykty KVM-2 **pozostają**: K0/K3 = FAIL, K1/K2/K4–K6 = NIEKOMPLETNE. Poniżej wyjaśnienie, które jest **HIPOTEZĄ**
(brak surowej mapy MB2 i `zakresy_hhdm` w dowodach KVM-2).

### 2.1 4084 × `hhdm-nieautoryzowany` (FAKT ze źródeł + HIPOTEZA co do K0)

FAKT (źródła `jadro/mm/vmm.cpp`, `pmm.cpp`): jądro autoryzuje okno HHDM przez `CzyZakresWMapowaniuFizycznym` =
zakres zawarty w `zakresy_hhdm` (RAM AVAILABLE z MB2, pełne strony < 4 GiB, + podkład obrazu przez
`dodaj_zakres_direct_map`) i rozłączny z `wylaczenia_hhdm` (framebuffer, zakresy BEZ_DIRECT_MAP, LAPIC, IOAPIC).
`zarezerwuj_ramke_na_stale` zeruje bit w mapie dostępności PMM, **ale ramka zostaje w HHDM**.

FAKT (stary audytor): gałąź HHDM wymagała bitu `pmm['dostepne']` dla całego liścia — mapa dostępności była
traktowana jako autorytet pokrycia HHDM. To błąd modelu: każda trwała rezerwacja (niski 1 MiB, obraz, MBI, struktury
BRB) dawała fałszywe `hhdm-nieautoryzowany`.

HIPOTEZA (K0): wszystkie 4084 zapisane rekordy mają U=0, X=0, VA = HHDM + PA (`klasyfikacja-hhdm-kvm2-K0.txt`);
zakresy PA odpowiadają niskiemu RAM 0–0xA0000, obszarowi obrazu/BRB i pojedynczym liściom — zgodne z tym
mechanizmem. Niepotwierdzone wobec kontraktu rozruchu. Otwarte: K0 mapuje 160 ramek w 0x0–0xA0000; czy mapa MB2
zgłaszała ten zakres jako AVAILABLE — **UNKNOWN**.

### 2.2 39 × `tablica-z-aliasem-niebezposrednim`, 1 × `wolna-ramka-zmapowana` (HIPOTEZA)

`klasyfikacja-pozostale-kvm2-K0.txt`: 3388 ramek = 4 ramki struktur BRB typu 6 + 64 tablice rozruchowe + 3320 ramek
podkładu obrazu (dokładnie). Liść 2 MiB @0x7ea00000 zawiera 4 ramki typu 6, więc 507 „wolnych” ramek w nim jest
skutkiem wtórnym błędnej klasyfikacji HHDM. Z 39 tablic: 11 leży w podkładzie obrazu pod nieautoryzowanymi liśćmi HHDM
(wtórne), **28 = UNKNOWN**.

### 2.3 NIEKOMPLETNE K1/K2/K4–K6 (FAKT)

Stary audytor przekraczał budżet: słownik na liść (~1,1 KiB) + zbiory ramek. Odtworzone syntetycznie: przy 4 korzeniach
stary audytor osiąga NIEKOMPLETNE przy 262 153 liściach (§5).

## 3. Kategorie pamięci (rozróżnienie)

Wynik audytu zawiera `kategorie_pamieci` (liczone tylko gdy model HHDM poprawny; statystyka, werdykt wynika wyłącznie
z naruszeń), w ramkach 4 KiB:

- z mapy rozruchu (źródło niezależne): `ram`, `firmware_i_zarezerwowane_mapy`, `niska_pamiec_ram`;
- z kontraktu: `obraz_podklad`, `tablice_rozruchu`, `informacje_rozruchu`, `moduly`, `framebuffer`,
  `struktury_brb_odzyskiwalne`; `mmio`;
- z map PMM (twierdzenie jądra): `pod_alokatorem`, `wolne`, `przydzielone`, `ram_stale_zarezerwowany` (RAM mapy bez
  bitu dostępności — w HHDM, poza alokatorem), `dostepne_poza_ram_mapy` (powinno być 0);
- `hhdm_autoryzowane` (model z §4).

Kategorie nie są wzajemnie rozłączne (np. podkład obrazu leży w RAM). Liczby z przedziałów (`Przedzialy`).

## 4. Poprawiony model HHDM (`narzedzia/brb/audyt_tablic.py`)

`model_hhdm(rozruch, hhdm_jadra)`:

```
pokrycie_n  = RAM z mapy MB2 (typ 1, przycięty DO WEWNĄTRZ do stron, < 4 GiB) ∪ podkład obrazu z kontraktu
wyl_n       = MMIO niezależne (LAPIC 0xFEE00000, IOAPIC 0xFEC00000 — architektonicznie, framebuffer, BEZ_DIRECT_MAP z kontraktu), wyrównane NA ZEWNĄTRZ
pokrycie_j  = zakresy_hhdm jądra;  wyl_j = wylaczenia_hhdm jądra
autoryzowane = (pokrycie_n ∩ pokrycie_j) − (wyl_n ∪ wyl_j)
```

- Brak niezależnych danych (mapa, kontrakt, MMIO) lub twierdzenia jądra, wpisy zniekształcone, liczba wpisów ponad
  limit formatu, przepełnienie `zakresy_hhdm` zgłoszone przez jądro, liczba podkładów obrazu ≠ 1 → **NIEKOMPLETNE**
  (`braki`), nigdy PASS. Niewyrównany/pusty zakres jądra → naruszenie `hhdm-zakres-znieksztalcony` (zakres przycinany
  do wewnątrz, wyłączenie rozszerzane na zewnątrz — na niekorzyść autoryzacji).
- Rozbieżności jądro/model niezależny → naruszenia: `hhdm-pokrycie-bez-podstawy` (jądro deklaruje pokrycie poza
  niezależnym), `hhdm-brak-wylaczenia` (jądro nie wyklucza niezależnego MMIO), `hhdm-zakres-znieksztalcony`,
  `obraz-poza-podkladem`.
- Liść HHDM: forma (U=0, X=0, PA = VA − HHDM, górna połowa, korzeń bazowy) **i** pełny przedział
  `[pa, pa+rozmiar)` zawarty w `autoryzowane` — dla liści 2 MiB/1 GiB sprawdzana jest każda ramka, w tym ostatnia
  (fikstura G6). Rekord `hhdm-nieautoryzowany` zawiera `powod` (forma / wylaczenie / poza-pokryciem) i `rozmiar`.
- Mapa dostępności PMM **nie** jest już autorytetem pokrycia; nadal służy kontrolom wolnych ramek.

Wszystkie wcześniejsze kontrole bezpieczeństwa zachowane (aliasy W+X, kod nadzorcy dla U, tablice na dwóch poziomach,
SHM, współdzielone struktury prywatne, tożsamość, wolne ramki mapowane itd.) — potwierdzone kampanią A1–A47 (§11).

## 5. Pamięć audytora — przebudowa i pomiary

Przebudowa: kolumnowe `array` (VA, PA, flagi, korzeń, rozmiar na liść), indeks liści tablicy `array('i',[-1])*512`,
konteksty dodatkowe (każda kolejna wizyta (korzeń, VA) = kontekst, oceniany z **własnym** korzeniem), zdarzenia
zamiatania kodowane liczbą `ramka<<22 | koniec<<21 | idx`, zbiory przedziałów. Bez obcinania: limity strukturalne
(`MAKS_KONTEKSTOW = 2^19`, limit odwiedzin, `szacunek_pamieci` = `B_STALY 64 MiB + 210 B/liść + 26 000 B/tablica`)
dają **NIEKOMPLETNE**, nigdy PASS. `B_LISC = 210` = zmierzone 160,8 B/liść × 1,25.

Pomiary (uruchamiacz: MemoryHigh 768M, MemoryMax 1G, swap 0; budżet wewnętrzny 640 MiB; generator
`narzedzia/brb/pomiar_audytora_aud_6s5a.py`, dane `.brb-build/6s5a-aud/pomiar/`):

| Przypadek | Werdykt | Liście | Szczyt scope | Czas | Uwagi |
|---|---|---|---|---|---|
| k2-legalny | PASS | 189 000 (387 tablic) | 51,6 MiB | 2,6 s | |
| k3-legalny | PASS | 265 000 | 63,3 MiB | 3,2 s | |
| k4-legalny | PASS | 345 001 (703 tablice) | 75,3 MiB | 3,8 s | wymaganie ≥ 340k w 640 MiB: spełnione |
| k2/k3/k4-tm (tracemalloc) | PASS | jw. | 89 / 126 / 148 MiB | | szczyt alokacji Pythona 28,98 / 40,14 / 52,87 MiB |
| k4-gesty | FAIL (oczekiwany) | | 77,5 MiB | | 2900 naruszeń |
| k4-znieksztalcony | FAIL (oczekiwany) | | 89,2 MiB | | 22 303 naruszeń (4096 zapisanych), 119 162 kontekstów |
| k4-konteksty | FAIL (oczekiwany) | | 229 MiB (z tracemalloc) | | 178 743 kontekstów, szczyt alokacji 76,6 MiB |
| **stary** k2 | FAIL | | 298,3 MiB | | 6806 × fałszywe `hhdm-nieautoryzowany` — odtwarza wzorzec KVM-2 |
| **stary** k4 | NIEKOMPLETNE | | 216,4 MiB | | budżet przekroczony przy 262 153 liściach — odtwarza K1/K2/K4–K6 |

Świat syntetyczny odwzorowuje układ KVM-2 (RAM do 0x7FFE0000, dziura 0x9F000–0x100000, obraz @0x7D10A000 6640 stron,
framebuffer @0x80000000, HHDM tylko-do-odczytu nad tekstem obrazu). Powyższe pomiary wykonano przed ostatnimi
poprawkami modułu (zachowane); **pomiary końcowe** na ostatecznej wersji (`audyt_tablic.py` sha `9a399f0753411c33…`):

| Przypadek końcowy | Werdykt | Liście fiz. / log. | Tablice | Szczyt scope | Czas audytu | Zdarzenia `high` |
|---|---|---|---|---|---|---|
| `kon-k2` (2 korzenie) | PASS | 189 000 | 387 | 51,6 MiB | 1,32 s | 0 |
| `kon-k3` (3 korzenie, > 262 144) | PASS | 262 500 | 537 | 61,9 MiB | 1,81 s | 0 |
| `kon-k4` (4 korzenie, ≥ 340 000) | **PASS** | 340 000 | 694 | **76,2 MiB** (budżet 640) | 2,36 s | 0 |
| `kon-k4-tm` (tracemalloc) | PASS | 340 000 / 771 304 | 694 | 147,2 MiB | 29,1 s | 0 |
| `kon-k4-konteksty` | FAIL (oczekiwany) | 340 000 | 694 | 96,3 MiB | 3,07 s | 0 |

`kon-k4-tm`: szczyt alokacji audytu 51,37 MiB = 158,4 B/liść (faza zamiatania), wejście (tablice) 3,26 MiB, szacunek
budżetu 149 MiB ≥ zmierzonego — szacunek konserwatywny. `kon-k4-konteksty`: 173 742 kontekstów dodatkowych, 22 182
naruszeń, w budżecie.

## 6. Ograniczenia fail-closed

- `LimitZasobow` / `BrakDanych` / przekroczenie limitu kontekstów lub odwiedzin → NIEKOMPLETNE z opisem w `braki`.
- Przerwanie (`KeyboardInterrupt`) w CLI offline → wynik zapisany z `werdykt: NIEKOMPLETNE`, `przerwano: true`, kod 130.
- Migawka odrzucona (suma, długość, format, nadmiarowe pliki, dowiązania) → NIEKOMPLETNE, kod 2.
- Pod presją budżetu żaden korzeń nie jest pomijany (fikstura G14, mutant B11).

## 7. Migawka offline i re-audyt bez QMP

Narzędzia: `narzedzia/brb/migawka_6s5a.py` (format `bursztyn-migawka-6s5a` v1), `narzedzia/brb/audyt_offline_6s5a.py`.

- Pliki: `manifest.json` (SHA-256 i długość każdego pliku, kompletność per źródło), `metadane.json`, `ramki-indeks.json`,
  `ramki.bin`, `obszar-<nazwa>.bin` (rejestry QEMU w tym TR/GDT/IDT, rejestr VMM, procesy, przedziały, kontrakt
  rozruchu, mapa MB2, obszary IST).
- `ZrodloQMP` wyłącznie czyta (QMP read-only); zapis tylko do nowego katalogu.
- `wczytaj_migawke` waliduje wszystko (format/wersja, suma i długość, brak plików nadmiarowych, brak dowiązań, PA
  wyrównane i unikalne, liczba ramek, kompletność źródeł); źródło niekompletne → NIEKOMPLETNE.
- Ta sama funkcja `wej_z_migawki` buduje wejście audytora w ścieżce żywej i offline.
- **Dowód równoważności (host)**: E1/E2 — audyt bezpośredni = ścieżka żywa (atrapa QMP) = offline, dla świata
  legalnego (PASS, 189 000 liści) i wariantów naruszeń (FAIL); porównanie wszystkich pól wyniku. E3 — CLI. T1–T22 —
  manipulacje migawką. Wynik `testy/test_migawka_6s5a.py`: 43/0 (`aud-migawka-4`; przebiegi 1–3 zachowane), 44/0 po dodaniu T22 (regresje).
- Ograniczenie: równoważność wykazana na atrapie QMP, **nie** na QEMU. EXECUTION IS NOT OUTCOME.

## 8. Gotowość inspekcji IST (`narzedzia/brb/inspekcja_ist_6s5a.py`)

Kontrole: TR, deskryptor TSS w GDT (typ 9/B, limit ≥ 0x67), baza = `globalny_tss` = TR.baza, IST1–3 = szczyty slotów,
IST4–7 = 0, IDT 8→IST1 / 2→IST2 / 18→IST3, żaden inny wektor z IST, układ 16 stron na slot we wszystkich korzeniach
(strażnik niezmapowany, ramki W, NX, U=0), ramki zgodne z listą jądra, 24 różne ramki, przydzielone w PMM, liczność
mapowań = 1 (audytor), `Stan` opublikowany.

Parser `nm` obsługuje nazwy ze spacjami (`(anonymous namespace)::…`, zmienne statyczne funkcji z sygnaturą). Fikstury
regresyjne z prawdziwego `nm` ELF `dff9e44f`: `testy/nm_6s5a_ist_wycinek_S.txt`, `testy/nm_6s5a_ist_wycinek.txt`.
Test: `testy/test_inspekcja_ist_6s5a.py` 28/0.

Znany błąd historyczny (nie poprawiany, by nie zmieniać narzędzia użytego w zachowanych sesjach):
`narzedzia/brb/sesja_6s5a.py:357` — `l.split()[2]` obcina nazwy ze spacjami przy symbolizacji; ponadto szuka symbolu
`stos_ist_double_fault`, którego nie ma w ELF IST (zastąpiony `g_stosy_awaryjne`). Zastępstwo: `inspekcja_ist_6s5a.parsuj_nm`.

## 9. Atrybucja tablic stron (gotowość) i propozycja instrumentacji

`narzedzia/brb/atrybucja_tablic_6s5a.py`: `porownaj(migawka_przed, migawka_po)` — nowe/usunięte tablice per poziom,
przypisanie każdej nowo przydzielonej ramki: tablica / liść / **niewyjaśniona**; werdykt WYJAŚNIONE / NIEWYJAŚNIONE /
NIEKOMPLETNE. Model 4+k i 2 niewyjaśnione ramki z KVM-2: **UNKNOWN** do czasu migawek KVM-3.

**Propozycja instrumentacji — wyłącznie diagnostyczna, NIE wdrożona, wymaga osobnej autoryzacji:** budowa
diagnostyczna (osobny cel, nie produkcja) z pierścieniem zdarzeń w BSS jądra: `{licznik, PA ramki, źródło (adres
powrotu wołającego), poziom tablicy, korzeń}` zapisywanym w ścieżce przydziału ramki tablicy VMM; tylko odczyt przez
migawkę QMP; bez wpływu na politykę PMM/VMM, bez licznika mapowań w produkcji, bez odwrotnego mapowania. Do akceptacji
właściciela przed jakąkolwiek implementacją.

## 10. Przegląd IRQ (ograniczony)

Narzędzie `narzedzia/brb/irq_przeglad_aud_6s5a.py` (analiza definicji rejestru w funkcji, niewrażliwa na przepływ;
jawna lista `POLA_LICZBOWE`; skan danych statycznych pod adresy 7 funkcji groźnych dla SHM).

| ELF | miejsc | ROZWIĄZANE | WSKAŹNIK | NIEZNANE wejściowo | po przeglądzie |
|---|---|---|---|---|---|
| 20fdd5e7 (KVM-2) — `przeglad-20fdd5e7-v3.json` | 1083 | 925 | 44 | 114 | 44 WSKAŹNIK, 82 NADZBIÓR-ROZWIĄZANY, **32 NIEZNANE** |
| dff9e44f (IST) — `przeglad-dff9e44f.json` | 1083 | 925 | 44 | 114 | 44 WSKAŹNIK, 82 NADZBIÓR-ROZWIĄZANY, **32 NIEZNANE** |

- 67 miejsc `call *%rbp` w `WspolnaObslugaPrzerwan`: definicje `%rbp` = pole wektora `0x78(%rdi)` (liczba),
  `movabs serial_wypisz`, `movabs stos_czy_adres_w_guard_page`, `xor %ebp,%ebp`, `mov %eax,%ebp` po
  `call hda_pcm_pilny_w_toku; xor $1,%eax` — wartość logiczna `!hda_pcm_pilny_w_toku()` (`jadro/arch/idt.cpp:1000`,
  funkcja kończy się `setne %al`). Nadzbiór celów = {serial_wypisz, stos_czy_adres_w_guard_page} — **żaden nie osiąga
  ujść zakazanych dla SHM**. Reguła zweryfikowana na obu ELF (IST: @0x12d0e3, ta sama sekwencja).
- Groźne cele w nadzbiorze: **0**. Jedyny adres funkcji groźnej w danych statycznych: `wejscie_jadra64` @`.boot+0x68`
  (punkt wejścia).
- **32 NIEZNANE pozostają** (m.in. 13 w `WspolnaObslugaPrzerwan`: 12 × `%r15` z `0x90(%rdi)` przy możliwym nadpisaniu
  `%rdi`, 1 × `lea`; 3 × `zloz_snapshot_region`, 3 × `skladacz_obrazu_obsluz_dirty`, pojedyncze w GUI/grafice, `ZwolnijRamke`,
  `rozbij_strone_2m/1g`, `__stack_chk_fail`). UNKNOWN IS VALID — nie są zaliczane jako bezpieczne.
- 44 WSKAŹNIK: prawdziwe wywołania przez wskaźniki (głównie składacz obrazu/grafika, AC97, klawiatura) — poza zakresem
  ograniczonego przeglądu.

Status: **PASS warunkowy** (brak dowodu ścieżki IRQ→SHM w rozwiązanym nadzbiorze; UNKNOWN pozostaje).

## 11. Mutacje

Runner `narzedzia/brb/mutanty_audytora_6s5a.py` (bez zmian), definicje `narzedzia/brb/mutanty_aud_6s5a.py` →
`.brb-build/6s5a-aud/mutanty-definicje/`. Liczone wyłącznie wykrycia asercjami fikstur (linia FAIL, bez traceback).
Historyczna kampania 47/47 (`.brb-build/6s5a-akc/kampania-audytora-2/`) zachowana bez zmian.

Przegląd A1–A47 (`przeglad-A1-A47.json`): 38 wzorców tekstowo bez zmian; 9 zastąpionych semantycznie (ta sama
własność, nowy tekst po przebudowie):

| Mutant | Zamiennik (`-AUD`) — własność |
|---|---|
| A4 | autoryzacja HHDM samą równością VA = HHDM + PA (bez U/X/poddrzewa/korzenia) |
| A5 | tożsamość autoryzowana samym VA == PA |
| A8 | brak porównania ramki SHM |
| A9 | widoczność logiczna = 1 |
| A12 | duży liść rozliczany jako jedna ramka |
| A21 | brak kontroli aliasu zapisywalnego kodu |
| A22 | brak kontroli kodu nadzorcy dostępnego dla U |
| A28 | tablica na dwóch poziomach tolerowana |
| A44 | budżet pamięci ignorowany |

Nowe: B1–B24 (audytor: HHDM z mapy dostępności, wyłączenia ignorowane — wszystkie/jądra/niezależne, zaufanie
pokryciu jądra, nadmiar pokrycia / brak wyłączenia tolerowany, podkład obrazu poza pokryciem, tylko pierwsza ramka
dużego liścia, podprzedział zakazany, konteksty pomijane, zła deduplikacja, liczenie per korzeń, pomijanie korzenia
pod presją, limit jako PASS, braki modelu ignorowane, brak tablicy ignorowany, limit kontekstów, przepełnienie
zakresów, obraz poza podkładem, MMIO niezależne ignorowane, RAM wyrównany na zewnątrz, brak modelu bez NIEKOMPLETNE,
tłumienie wolnej ramki / aliasu tablicy / struktury prywatnej, kontekst bez własnego korzenia), M1–M13 (migawka),
O1–O3 (offline), I1–I13 (IST).

| Kampania | Wynik | Uwagi |
|---|---|---|
| `aud-audytor-1` | 74/75, **B22 PRZEŻYŁ** (zachowana) | luka fikstur: kontekst dodatkowy z innym korzeniem; dodano G16 |
| `aud-audytor-2` (końcowa) | **75/75 WYKRYTY**; oryginał przeżył; moduł niezmieniony | 191,5 s; szczyt 93,1 MiB |
| `aud-ist-1` | 11 + 2 BŁĄD_INFRASTRUKTURY (zachowana) | I8, I13: wyjątek w fiksturach (nie liczone jako wykrycie); fikstury utwardzone |
| `aud-ist-2` (końcowa) | **13/13 WYKRYTY** | 44,7 s; szczyt 93,7 MiB |
| `aud-offline-1` | 2/3, **O3 PRZEŻYŁ** (zachowana) | `main` sprawdza istnienie pliku przed `zapisz()`; dodano T22 (kontrakt `zapisz`) |
| `aud-offline-2` (końcowa) | **3/3 WYKRYTY** | 137,2 s; szczyt 501,5 MiB |
| `aud-migawka-1` | **13/13 WYKRYTY** | 487,1 s; szczyt 768,2 MiB, **273 zdarzenia memory.high** (patrz niżej) |

Równoważne mutanty: **0** (żadnego nie zgłoszono jako równoważny).

Obserwacja zasobowa (FAKT): kampania migawki osiągnęła MemoryHigh (273 × `high`, 0 × `max`/OOM, swap 0, PSI 0,
strażnik OK, MemAvailable ≥ 3140 MiB). Maksymalny RSS procesów 315,1 MiB — reszta to page cache plików migawek
zapisywanych przez fikstury, liczony do cgroup. Limity nie były zmieniane. Pozostałe przebiegi AUD: 0 zdarzeń `high`.

## 12. Regresje i niezmienność

Skrypt `.brb-build/6s5a-aud/regresje/regresje.sh` (g++-13, kolejno, wyjścia wyłącznie w `.brb-build/6s5a-aud/regresje/`,
bez budowy jądra), przebieg `aud-regresje-1` pod uruchamiaczem: 158 s, szczyt 472,4 MiB, 0 zdarzeń `high`/`max`/OOM.

| Test | Wynik |
|---|---|
| fikstury audytora `testy/test_audyt_ramek_6s5a.py` | **PASS** 285/0 |
| migawka / offline / atrapa QMP `testy/test_migawka_6s5a.py` | **PASS** 44/0 (z T22) |
| inspekcja IST + parser `nm` `testy/test_inspekcja_ist_6s5a.py` | **PASS** 28/0 |
| 4C-S2 audyt tablic `testy/test_audyt_tablic_4cs2.py` | **PASS** 12/0 |
| runner mutacji `test_mutanty_runner_6s5ah.py` | **PASS** 14/0 |
| strażnik/bramka `test_straznik_ogolny.py` — pod uruchamiaczem | **FAIL 80/10 — niediagnostyczny, zachowany**: zagnieżdżone uruchomienia odrzucone przez bramkę („aktywne inne obciążenie: brb-obc-aud-regresje-1.scope”) — zachowanie zgodne z projektem |
| strażnik/bramka `test_straznik_ogolny.py` — samodzielnie (jak w 6-S.5a akceptacji hostowej) | **PASS 90/0**, 45,0 s, maxrss 22,4 MiB |
| IST host `testy/test_6s5a_ist_host.cpp` (ASan/UBSan) | **PASS** 918/0 |
| SHM `testy/test_6s4_cykl_shm_host.cpp` | **PASS** 1844/0, 0 naruszeń zwolnień |
| K15 / 4C-S2 ramki kodu `testy/test_4cs2_ramki_kodu_host.cpp` | **PASS** 689/0 |
| zakończenie procesu, VMM synchronizacja, VMM zakres | **PASS** 4063/0, 10752/0, 113/0 |

`test_straznik_fazy.py` nie był uruchamiany: celowo wywołuje presję pamięci (page cache), a narzędzia strażnika są
niezmienione względem `63c3f30`.

Niezmienność (FAKT):

- `git diff 63c3f30` poza `narzedzia/brb`, `testy`, `docs` — pusty; zmienione pliki śledzone: wyłącznie
  `narzedzia/brb/audyt_tablic.py`, `narzedzia/brb/uklad_jadra_6s5a.py`, `testy/test_audyt_ramek_6s5a.py`.
- `git ls-tree -r 63c3f30` bez `docs/` identyczne z `drzewo-HEAD-bez-docs.txt`; HEAD = `63c3f305…`.
- ELF IST `dff9e44fc6f252ed…`, stripped `26c7641026312ed1…` — zgodne. Jądro nie było przebudowywane.

## 13. Plan KVM-3 (NIEURUCHOMIONY — wymaga osobnej autoryzacji)

Konfiguracja:

- Tylko KVM; jeden port szeregowy, bez COM2; 2048 MiB RAM gościa; 1 vCPU.
- Scope: MemoryHigh 2816M, MemoryMax 3G, swap 256M, CPUQuota 300%. Warunek startu: MemAvailable ≥ 4096 MiB
  (inaczej BLOCKED). Budżet czasu 300 s.
- Artefakty: ELF/ISO IST `dff9e44f` / `26c76410` (bez przebudowy).

Przebieg:

1. Każdy punkt kontrolny K0…K6: `stop` (VM wstrzymana), pełne przechwycenie `zbierz_migawke` (rejestry z TR/GDT/IDT,
   kontrakt rozruchu, mapa MB2, `zakresy_hhdm`/`wylaczenia_hhdm`, PMM, rejestr VMM, procesy, SHM, obszary IST, wszystkie
   tablice stron), zapis do nowego katalogu z manifestem SHA-256, `cont`.
2. **Żadnego audytu w trakcie działania VM.** Audyty (`audyt_offline_6s5a.py`, `inspekcja_ist_6s5a.py`,
   `atrybucja_tablic_6s5a.py` między kolejnymi migawkami) dopiero po zatrzymaniu VM, sekwencyjnie, pod uruchamiaczem
   (MemoryHigh 768M / MemoryMax 1G / swap 0, budżet 640 MiB).

Szacunki zasobów (do potwierdzenia):

| Pozycja | Szacunek |
|---|---|
| Migawka | ~1000–1500 tablic × 4 KiB ≈ 4–6 MiB + obszary < 1 MiB |
| 7 punktów | < 50 MiB na dysku |
| Re-audyt offline 4 korzeni | ≈ 76–150 MiB (§5) |
| Pamięć hosta w trakcie VM | QEMU ~2,3 GiB w scope 3G |

Kryteria: K0–K6 audyt offline PASS **albo** naruszenia sklasyfikowane; inspekcja IST PASS; atrybucja 4+k / 2 ramek
WYJAŚNIONE albo jawnie UNKNOWN. Każdy brak źródła → NIEKOMPLETNE.

## 14. Fakty i hipotezy

FAKTY: semantyka HHDM jądra (źródła); błąd modelu starego audytora (kod); odtworzenie FAIL/NIEKOMPLETNE starego
audytora i PASS nowego na światach syntetycznych; wyniki mutacji i regresji; niezmienność źródeł i artefaktów.
HIPOTEZY: że 4084 / 39 / 1 z K0 wynikają z tego błędu modelu (brak mapy MB2 w dowodach); 28 z 39 tablic i 2 ramki
atrybucji — UNKNOWN. Przegląd IRQ — 32 miejsca UNKNOWN.

## 15. Zachowanie dowodów i zasobów

- Nie usunięto ani nie nadpisano dowodów: `.brb-build/6s5a-nat/`, `.brb-build/6s5a-ist/`, kampanie historyczne, ELF, ISO.
  Kampanie z wynikiem przeżycia/błędu (`aud-audytor-1`, `aud-ist-1`, `aud-offline-1`) i wczesne przebiegi testów
  (`migawka-testy-1..3`) zachowane.
- Wszystkie obciążenia pod uruchamiaczem: MemoryHigh 768M, MemoryMax 1G, swap 0, sekwencyjnie; 0 zdarzeń `max`/OOM.
  Bez QEMU/KVM/TCG, bez przebudowy jądra, bez zmian limitów, oomd, swap, page cache.

## 16. Zmienione i nowe pliki (niezatwierdzone)

Zmienione: `narzedzia/brb/audyt_tablic.py`, `narzedzia/brb/uklad_jadra_6s5a.py`, `testy/test_audyt_ramek_6s5a.py`.
Nowe: `narzedzia/brb/{atrybucja_tablic,audyt_offline,inspekcja_ist,irq_przeglad_aud,migawka,mutanty_aud,pomiar_audytora_aud}_6s5a.py`,
`testy/{test_migawka_6s5a.py,test_inspekcja_ist_6s5a.py,mutant_modulu_aud_6s5a.py,nm_6s5a_ist_wycinek.txt,nm_6s5a_ist_wycinek_S.txt}`,
`docs/brb/faza-6-s-5a-aud.md`.

## 17. Prośba o akceptację

Proszę właściciela o przegląd i akceptację 6-S.5a-AUD. **Nie przechodzę do KVM-3** ani do commitu bez decyzji.
