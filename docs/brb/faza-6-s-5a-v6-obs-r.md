# Faza 6-S.5a-V6-OBS-R — ograniczona korekta weryfikacji kontekstu obserwacji V6

Data: 2026-12-14/15. Gałąź `feature/bootloader`. Uzupełnienie: końcowa ograniczona weryfikacja integracyjna przed commitem (§21), 2026-12-15.

**Repozytorium**
- HEAD == `origin/feature/bootloader` == `59db9eaa27eb225cb0e5ced95073b68974587edf`, rodzic `bc5cd2b`.
- Commit `59db9ea` zawiera wyłącznie dwa raporty (F-DMA-2, F-H4).
- Źródło produkcyjne `48f0f8d114ad8d83c3ef358d864937f36e7d2111`: `git diff 48f0f8d HEAD -- jadro sterowniki Makefile` jest pusty, a drzewo robocze nie ma zmian w tych ścieżkach.

**Uruchomienia QEMU w tym etapie: 0** (KVM 0, TCG 0). Testy używają wyłącznie atrapy QMP z fikstur.

**Stan bez zmian**
- Werdykt historyczny `kvm-3-v6` pozostaje **AKCEPTACJA-NATYWNA** (polityka `kvm3-v6-pozytywna-natywna`).
- Ocena inżynierska kontekstu okna audytu V6 pozostaje **CZĘŚCIOWA**.
- Wyniki F: `fail-FH1-1` 74/74, `fail-FDMA-1` **ODRZUCONE 62/68**, `fail-FDMA-2` 73/73, `fail-FH4-1` 65/65. Wszystkie cztery autoryzacje są zużyte; żadna sesja nie była powtarzana.
- Nie wykonano commitu, wypchnięcia ani scalenia. Nie przebudowano żadnego artefaktu. Kontrakt wykonawczy nie został sfinalizowany; istnieje wyłącznie projekt (§15).

---

## 1. Podsumowanie

| Obszar | Wynik |
|---|---|
| Ograniczenie | Potwierdzone: heurystyka `rip_w_oknie` (adapter `kvm3-3`) dotyczy **12/12** punktów `kvm-3-v6`. Bajtów stosu nie zachowano w żadnym punkcie. |
| Punkty historyczne | **12/12: kontekst NIEWERYFIKOWALNY** (`B: brak dowodu stosu tej obserwacji`). Niczego nie rekonstruowano. |
| Korekta | Heurystyka usunięta. Dopuszczalne są tylko dwie ścieżki: A (RIP w oknie, na granicy instrukcji) albo B (zweryfikowana ścieżka powrotu). Weryfikacja zachodzi w adapterze **i niezależnie** w akceptacji. Brak lub niejednoznaczność oznacza odrzucenie. |
| Ponowne użycie | `awaryjne_6s5a.py` (W-3 FAIL-AUD-R) i `sesja_awaryjna_6s5a.zrzut_stosu` są **bez zmian**: `6fb20c43…`, `b5a56e85…`. Walker tablic to `audyt_tablic.tlumacz`. Bez drugiego frameworka rozwijania stosu i bez drugiego frameworka tablic. |
| Nowe tożsamości | Adapter `kvm3-4`; łańcuch `kvm3v6-obs-r-1`; polityka `kvm3-v6-pozytywna-natywna-obs-r`; weryfikator `v6-obs-r-1`. |
| Testy | Nowe `test_kontekst_v6_6s5a`: **53/53**. Akceptacja: **133/133** (było 126). Pełne regresje: **12/12 zestawów** (§11). |
| Mutanty | **21/22 zabitych behawioralnie**. 1 przeżył (X6: warunek nadmiarowy wobec dekodowania AW, §11.3). |
| Integralność | Historyczne V6: 19957 plików zgodnych przed i po. Inwentarze F: 4/4 zgodne (także po weryfikacji końcowej, §21.5). |
| Weryfikacja końcowa (§21) | Pełna integracja **ścieżki B** przez adapter → migawkę → `wykonaj` → rejestr → `decyduj`: **AKCEPTACJA-TESTOWA**. 5 przypadków negatywnych: 2 × NIEKOMPLETNE, 3 × ODRZUCONE. Punkty wejścia CLI (`python3 -I`) bez cyklu importów. Liczba przedziałów potwierdzona. Kod wykonawczy **bez zmian**. **READY FOR COMMIT.** |

## 2. Rozróżnienie źródeł wiedzy

- **NATYWNE**: wyłącznie historyczne dowody `kvm-3-v6`, czytane bez zmian. W tym etapie nie powstał żaden nowy dowód natywny.
- **ANALIZA STATYCZNA**: niezmieniony ELF diagnostyczny V6 (`objdump` od rzeczywistych początków funkcji, `.symtab`, `.debug_frame`).
- **SYNTETYCZNE**: obejmują
  - fikstury testów, w tym syntetyczny ELF (GNU as/ld, `testy/elf_v6_obs_r.py`);
  - stosy zbudowane w testach;
  - atrapę QMP;
  - kampanię mutacji.

  Testy na rzeczywistym ELF V6 (R2/R3) używają **syntetycznych bajtów stosu**. **SYNTHETIC PASS IS NOT NATIVE PASS.**

---

## 3. Ograniczenie i wpływ na 12 punktów

### 3.1 Mechanizm historyczny (adapter `kvm3-3`, `sesja_kvm3_6s5a.py` 5145c58b)

`rip_w_oknie(ktx, rej, zrodlo)` przyjmowało kontekst w dwóch przypadkach:
- RIP w `diag6s5a_okno_audytu`;
- RIP w funkcji z listy `FUNKCJE_ZEGARA = ('czas_monotoniczny_ns()', 'hpet_odczytaj_tick()')`, jeśli **dowolne** z 64 pierwszych słów (`SLOWA_STOSU`) od RSP leżało w zakresie okna.

Wada ma trzy składniki:
1. Skan stosu przyjmuje adres okna leżący gdziekolwiek: w nieaktualnej ramce, w danych albo w zapisanym rejestrze.
2. Lista nazw zegara przyjmuje wywołanie zegara przez dowolną funkcję. W ELF V6 adres `czas_monotoniczny_ns` występuje w **238 funkcjach** (374 odwołania; `analiza-historyczna.json`). Jedno z nich pochodzi z okna (`movabs $0x11bdd0,%r12` @ 0x1c0702).
3. Wynik był zapisywany jako wartość logiczna (`spojnosc['RIP w oknie']`) i opis (`rip_opis`), **bez bajtów stosu**. Akceptacja (`akceptacja_kvm3v6.decyduj`) sprawdzała jedynie status `PRZECHWYCONY` i nie weryfikowała kontekstu.

### 3.2 Stan 12 punktów (tylko odczyt, `analiza-historyczna.json` 5ea5c53841f7…)

| punkt | RIP | RSP | CR3 | R12 | twierdzenie adaptera | `stos` / `stos-*.bin` | ocena V6-OBS-R |
|---|---|---|---|---|---|---|---|
| K0-baza, K1, K2, K2b, T1, T2, T3, T4, K5, K6 (10) | 0x11bd69 | 0xa55650 | 0x7db81000 | 0x11bdd0 | „RIP w oknie” True (powrót do okna na stosie) | brak / brak | **None — brak dowodu stosu** |
| K3-po-F1, K4-F2-stan-terminalny (2) | 0x11bd69 | 0xa55480 | 0x7db81000 | 0x11bdd0 | jw. | brak / brak | **None** |

Pozostałe ustalenia:
- 0x11bd69 to `ret` w `hpet_odczytaj_tick` [0x11bd30, 0x11bdc2).
- We wszystkich 12 punktach `rejestry_surowe` == `meta.rejestry_tekst` migawki tej samej obserwacji.
- Rejestry są zgodne z oczekiwaną ścieżką (R12 = `czas_monotoniczny_ns`). **Nie są jednak dowodem**: brak adresów powrotu oznacza, że wywołującego nie da się ustalić.

**Wniosek:** wszystkie 12 punktów dotyczy ta sama wada. Bez bajtów stosu ścieżka B jest niemożliwa. Ścieżka A nie zachodzi, bo RIP leży poza oknem.

### 3.3 Konsekwencja dla oceny (bez zmiany werdyktu)

Decyzja historyczna `akceptacja/decyzja.json` (13831eb8…): AKCEPTACJA-NATYWNA, liczniki 12/12/12/11/10/1. **Pozostaje bez zmian.**

Ta sama sesja oceniona bieżącą polityką (`A6.decyduj`, tylko odczyt) daje **NIEKOMPLETNE** (kod 2), z 14 brakami:
- `rejestr: inna sesja / kontrakt / polityka` (zmiana nazwy polityki);
- 12 × `kontekst <punkt>: B: brak dowodu stosu tej obserwacji`;
- `liczba kontekst_obserwacji: 0 != wymagane 12`.

Naruszeń jest 0, a liczniki audytu, IST, stanu i atrybucji są niezmienione: 12/12/12/11, w tym 10 przedziałów śledzonych i 1 stanowy. Jest to konsekwencja zgodności, a nie nowy werdykt sesji historycznej. Nowa sesja nie naprawia wstecz brakujących dowodów.

## 4. Wnioski zależne i pomiary niezależne

**Zależne od kontekstu obserwacji (pozostają CZĘŚCIOWE):**
- twierdzenie, że każda migawka powstała, gdy jądro było w oknie audytu (punkt kontrolny zatrzymany w instrumentacji, a nie w dowolnym wywołaniu zegara);
- interpretacja migawek jako stanu w uzgodnionych punktach kontrolnych;
- przypisanie przedziałów K→K do kolejnych faz scenariusza, w tym 10 przedziałów śledzonych i stanowy K5→K6, gdy opiera się na tym, że obserwacja zaszła w punkcie kontrolnym.

**Pomiary niezależne od tej wady (zachowują wartość dowodową jako surowe pomiary):**
- surowe rejestry każdej obserwacji: IF=0, CPL=0, CR3 = baza z twierdzenia punktu (sprawdzane przed przechwyceniem);
- zawartość każdej migawki jako bajtów zatrzymanej maszyny (manifesty §6 raportu V6);
- wyniki audytu tablic (W^X, HHDM, PMM, IST, retencja) jako własności przechwyconej pamięci;
- dekodowanie stanu V6, rejestr/epoki oraz atrybucja zdarzeń z magazynu zdarzeń;
- ograniczenia W11 i rozróżnienie przedziałów kompletnych od stanowych bez zmian. Żaden przedział stanowy nie został podniesiony do kompletnego.

Rozdzielenie pomiaru od interpretacji wynika z tego, że IF=0 wyklucza wywłaszczenie przez przerwanie. Wywołanie `czas_monotoniczny_ns` z sekcji z wyłączonymi przerwaniami poza oknem jest jednak strukturalnie możliwe: 238 funkcji odwołuje się do tego adresu. Bez stosu tego nie rozstrzygnięto.

---

## 5. Tożsamości artefaktów (zweryfikowane, niezmienione)

| element | SHA-256 |
|---|---|
| kontrakt `kontrakt-kvm-3-v6.json` (kontrakt-2) | `6059624e7b711f5040d25f50a4c0a3b1105655493091eff0be70027012223a0b` |
| ELF diagnostyczny V6 `diag-v6/diag-src/system_operacyjny.bin` | `8a52bae566167b674ad9f032563c7d914b808e1930359bae8f15cafb4dfe1e15` |
| stripped / ISO / EFI | `cce162cc…` / `6f75548c…` / `6aaf8dd2…` |
| układ (kanoniczny) / instrumentacja | `59b9bae9…` / `d4b29a7a…` |
| rejestr akceptacji `kvm-3-v6` | `1fda099e9671631a340c3a8276e3d2c90d42a1a37a28e4efbc661323c67bdd1e` |
| decyzja `kvm-3-v6` | `13831eb83a63fdbcbcb0d39decfa4baa0ba31d051c1ccb2c52eb5fdf981c494c` |
| inwentarz historyczny V6 (ten etap) | `historyczne-v6-przed.sha256` `91c78e9a…`, 19957 plików |

Kontrole spójności:
- `aud-r/tozsamosci-kontrakt-2.txt`: 12/12 OK; `aud-r/oczekiwane.sha256`: 7/7 OK.
- `native-r/finalizacja/tozsamosci-finalizacji.sha256`: 6/6 OK.
- 12 manifestów migawek jest zgodnych z §6 raportu V6.
- 18 rekordów obciążeń `kvm-3-v6*` jest obecnych.
- Sesja wykonana 2026-12-11 przy narzędziach `8b3a875`.

## 6. Analiza niezmienionego ELF V6 (statyczna; artefakt nieprzebudowany)

Narzędzia:
- `elf-v6/weryfikacja_wywolan_v6.py` (5f2ec970…), wynik `weryfikacja-wywolan-V6.json` (f12c8218…): **PASS**;
- `elf-v6/weryfikacja_r12_v6.py` (823b3605…), wynik `weryfikacja-r12-V6.json` (0c5d1d68…): **PASS**.

Deasemblacja liniowa przebiega od rzeczywistych początków funkcji z `.symtab`. Adresy z F-DMA/F-H4 **nie** zostały przyjęte.

**Okno `diag6s5a_okno_audytu` [0x1c0700, 0x1c0732)**
- `push %r12`; `movabs $0x11bdd0,%r12` @0x1c0702; `push %rbp`; `push %rbx`;
- `call *%r12` @0x1c0711 (RA **0x1c0714**); pętla z `pause`;
- `call *%r12` @0x1c0722 (RA **0x1c0725**); `ret`.
- Dokładnie 2 wywołania, oba pośrednie przez r12.

**Przepływ r12:** jedyna wartość w obu miejscach to 0x11bdd0 (`czas_monotoniczny_ns`). Wołane funkcje nie zapisują r12.

**Funkcje zegara**

| funkcja | zakres | rola na ścieżce |
|---|---|---|
| `hpet_odczytaj_tick` | [0x11bd30, 0x11bdc2) | liść; 0x11bd69 = `ret` |
| `czas_monotoniczny_ns` | [0x11bdd0, 0x11beca) | `movabs $0x11bd30,%rax; call *%rax`, RA **0x11bddc** |
| `czas_monotoniczny_us` | [0x11bed0, 0x11bef5) | RA 0x11bedc → 0x11bdd0 |

**CFI (`.debug_frame`):**
- okno przy wywołaniu: CFA = RSP+32, r12 @CFA-16, rbp @CFA-24, rbx @CFA-32, RA @CFA-8;
- funkcje zegara: CFA = RSP+8, RA @CFA-8.

**Semantyka RA:** dla wszystkich czterech RA `funkcja(ra) == funkcja(ra-1)` oraz `CFI(ra) == CFI(ra-1)`. Każda instrukcja `call` kończy się dokładnie na RA (deasemblacja ciągła).

**Granice stosu:** `stack_bottom` 0xa46000, `stack_top` 0xa56000. Okno 512 B od RSP 0xa55650 / 0xa55480 mieści się w tych granicach.

**Oczekiwana ścieżka natywna B:**
- 0x11bd69 → RA 0x11bddc (`czas_monotoniczny_ns`) → RA 0x1c0714 albo 0x1c0725 (okno);
- 2 krawędzie, w limicie `MAKS_GLEBOKOSC` = 3.

**Blokada artefaktu:** brak. ELF ma `.symtab`, `.debug_frame` i ciągły kod funkcji na ścieżce.

---

## 7. Implementacja użyta ponownie i zależności współdzielone

### 7.1 Użyte bez zmian
- **`awaryjne_6s5a.py` (6fb20c43…, polityka v2):** `Elf`, `cfi_wiersz`, `cele_wywolania`, `rejestry_ogolne`, `sciezka_powrotu`, `ocen_stos`. `ocen_stos` wiąże stos z obserwacją (punkt, numer, sesja, SHA-256 surowych rejestrów), wymaga zgodności `va == RSP` i `cr3 == CR3`, granic stosu z ELF, listy stron i okna równego funkcji ELF.
- **`sesja_awaryjna_6s5a.py` (b5a56e85…, adapter `fail-aud-r-1`):** `zrzut_stosu` (strony tłumaczone przez aktywny CR3, bajty spod PA).
- **`audyt_tablic.tlumacz` i `migawka_6s5a.CzytnikMigawki`:** istniejący walker tablic i czytnik migawki.
- **Runner mutacji `mutanty_audytora_6s5a.py` oraz `mutanty_kvm3v6_audr.analiza`:** kryterium zabicia bez zmian.

### 7.2 Uzupełnienia W-3 wymagane dyrektywą

Uzupełnienia są w nowym module `narzedzia/brb/kontekst_v6_6s5a.py`. AW pozostaje nietknięte.

| id | uzupełnienie | luka AW, którą zamyka |
|---|---|---|
| K1 | Dla każdej krawędzi funkcja i wiersz CFI pod `ra-1` muszą być **identyczne** z tymi pod `ra`; inaczej stan nieobsługiwany. | AW szuka funkcji i CFI pod `ra`. Test U20: `przed_oknem` kończy się `call` tuż przed oknem; `ra` = początek okna, więc AW **przyjmuje**, a K1 odrzuca. |
| K2 | Liniowa deasemblacja (`objdump`) funkcji `ra-1` od jej początku, ciągła i bez `(bad)`. Instrukcja kończąca się **dokładnie** na `ra` musi być `call`, a jej forma (`rel32` / `call *%reg`) ma należeć do dekodowań AW. `call *mem` jest nieobsługiwane. | AW dekoduje wzorzec bajtów. Test U9: wzorzec `e8 rel32 → ns` wewnątrz `movabs` okna; AW **przyjmuje**, K2 odrzuca. |
| K3 | RIP jest początkiem instrukcji w deasemblacji liniowej swojej funkcji (ścieżki A i B). | — |
| K4 | Rekord, migawka i stos pochodzą z tej samej obserwacji: `rejestry_surowe` punktu == `meta.rejestry_tekst` migawki; `artefakty` migawki (sesja, punkt, numer) == punkt; rejestry rekordu == surowe; zadeklarowany stos ma plik zgodny co do długości i SHA-256. | — |
| K5 | Niezależna translacja każdej strony stosu z tablic migawki tej obserwacji (§9). | — |

Pola adaptera (`spojnosc`, `kontekst`, `rip_opis`, `rip_powrot_do_okna`) **nie są dowodem**. Wynik liczony jest wyłącznie z surowych dowodów.

### 7.3 Zależność współdzielona (do decyzji właściciela)

`sesja_awaryjna_6s5a.py` importuje `sesja_kvm3_6s5a.py` (funkcje pomocnicze: `wstrzymana`, `parsuj_rejestry_scisle`, `odmowa`, `sprawdz_artefakty_startowe`, `polecenie_qemu`…). Funkcje używane przez adapter awaryjny **nie zostały zmienione**.

**Tożsamości polityki v2 i adaptera awaryjnego są zachowane** (`6fb20c43…`, `b5a56e85…`); `test_awaryjne_6s5a` 88/88.

Zmienia się jednak **domknięcie importów**: manifest awaryjny `kontrakty-bc5cd2b` (kanoniczny `8220d639…`) przestaje odpowiadać drzewu roboczemu. Różnice:
- dochodzi `kontekst_v6_6s5a.py`;
- zmieniają się `sesja_kvm3_6s5a.py` i `akceptacja_kvm3v6.py`.

Konsekwencje:
- Kontrakty awaryjne `kontrakty-bc5cd2b` **nie przeszłyby** preflightu na nowym drzewie.
- Wszystkie cztery autoryzacje F są zużyte, więc dziś nic nie jest blokowane.
- Każda przyszła sesja awaryjna wymagałaby nowych kontraktów, czyli nowego manifestu.

Jest to decyzja zakresu dla właściciela. **Nie** zmieniono polityki ani adaptera awaryjnego.

---

## 8. Projekt przechwytywania stosu (adapter `kvm3-4`)

Kolejność w `obsluz_punkt`:
1. Sprawdzenie IF=0, CPL=0 i CR3 = baza z twierdzenia punktu. Niespełnienie oznacza odrzucenie **bez przechwycenia** i bez odczytu stosu (zachowanie S5 bez zmian).
2. **Zawsze**, także dla ścieżki A: `KX.zrzut_stosu` → `SA.zrzut_stosu`.
   - Zakres: 512 B od RSP, strony tłumaczone przez aktywny CR3 (`ZrodloQMP.tlumacz`), bajty przez `pmemsave` spod PA.
   - Plik `stos-NN-<punkt>.bin` jest zapisywany w trybie `xb` z `fsync`.
   - Rekord `pk['stos']` zawiera: `va`, `cr3`, `punkt`, `numer`, `sesja`, `rejestry_sha256`, `strony[{va,pa}]`, `plik`, `sha256`, `dlugosc`.
   - Błąd zrzutu jest zapisywany jako `kontekst.stos_blad`; stos nigdy nie jest zgadywany.
3. Kontekst: ścieżka A, gdy RIP w oknie (`nm` rzeczywistego ELF, a w `main` porównanie z `.symtab`). W przeciwnym razie ścieżka B przez `KX.ocen_sciezke`. Bez ELF ścieżka B jest niemożliwa i punkt zostaje odrzucony.
4. Zapis `pk['kontekst']` (wyłącznie informacyjnie). Gdy wynik ≠ True, punkt jest odrzucany **bez migawki**; dowód stosu zostaje zachowany.
5. Migawka i manifest bez zmian. Surowe rejestry, stos i migawka pochodzą z **tego samego zatrzymania** (jedno `stop`, odczyty, jedno `cont`). Stos innej obserwacji jest odrzucany przez wiązanie AW (U12) i K4 (T12, T13).

## 9. Translacja stron stosu (K5)

Translacja korzysta z istniejących tablic migawki (`ramki.bin` zawiera wszystkie tablice osiągalne z CR3) i walkera `audyt_tablic.tlumacz`. Nie wykonuje się zrzutu całej pamięci fizycznej.

Dla każdej strony rekordu `stos.strony`:
- zapisuje się 4 poziomy wpisów (tablica, indeks, wpis);
- każdy poziom musi być obecny;
- uprawnienia efektywne: W = iloczyn poziomów, U = iloczyn poziomów;
- PA ze ścieżki == PA walkera `A.tlumacz` == PA zapisane przez adapter;
- liść musi być zapisywalny i nadzorcy (U=0);
- CR3 stosu == CR3 migawki tej obserwacji.

**Wyniki**

| zakres | wynik |
|---|---|
| syntetyczne (T2, adapter → migawka → `ocen_punkt`) | 1 strona, 4 poziomy, PA == adapter, W=1, U=0 → True |
| usterki T7–T16 | PA ≠ adapter → False; tablica poza migawką → None; strona nieobecna → False; U=1 na wszystkich poziomach → False; U=1 tylko w liściu → True (semantyka x86, T10b); tylko do odczytu → False; inne rejestry migawki → False; inny punkt / sesja → False; brak migawki → None; brak stron → None; CR3 ≠ → False |
| historyczne (wykonalność, nie weryfikacja stosu) | K0 i K3, CR3 0x7db81000, strona stosu 0xa55000: PML4 0x7db81000 → 0x7db80023 → PDPT 0x7db7c023 → PD 0x7db5a023 → PT `0x800000007da64063` (P, RW, NX, U=0, 4K) → **PA 0x7da64000** |

Wiersz historyczny pokazuje wyłącznie, że migawki V6 **wystarczają** do niezależnej translacji. **Nie** jest weryfikacją żadnych historycznych bajtów stosu, bo takich nie ma. Niezależnej weryfikacji translacji stosu historycznego **nie** wykonano i nie jest ona możliwa.

## 10. Semantyka adresu powrotu

| reguła | realizacja |
|---|---|
| `ra-1` dla funkcji wywołującej i wiersza CFI | K1: wymagana równość z `ra`; inaczej None (U20). |
| Rzeczywista granica instrukcji | K2 (wywołanie kończy się na `ra`, U9) i K3 (RIP, U2). |
| Wywołania pośrednie | Cel z AW: wartość rejestru zachowywanego po rozwinięciu albo przylegające `movabs`; sprzeczność daje False (U10, R3). Dla V6 przepływ r12 został zweryfikowany statycznie (§6). |
| Rejestry zachowywane | AW `ZACHOWYWANE` (rbx, rbp, r12–r15) odtwarzane z reguł CFI ramki. |
| Stany niejednoznaczne | Odrzucenie: rejestr podwójnie w surowych (U17), brak CFI (U14), stos obcięty (U13), łańcuch bez okna (U19), inny ELF (U18). |

---

## 11. Wyniki testów, mutacji i integracji

Wszystkie przebiegi szły pod `uruchom_obciazenie.py` (768M / 1G / swap 0), sekwencyjnie, bez QEMU.

### 11.1 Testy ukierunkowane `testy/test_kontekst_v6_6s5a.py`: **53/53** (`regresje-4`)

| grupa | przypadki wymagane dyrektywą |
|---|---|
| U1–U3 | bezpośredni RIP w oknie; RIP wewnątrz instrukcji; poprawna ścieżka B (okno_ra1 / okno_ra2) |
| U4 / H1 | wywołujący zegar niezwiązany z oknem (`obcy_wolajacy`), adres okna dalej na stosie. Heurystyka kvm3-3 **przyjmuje** (odtworzona w teście), nowa weryfikacja odrzuca |
| U5 / H2 | mylący adres okna gdzie indziej na stosie: heurystyka przyjmuje, nowa weryfikacja odrzuca |
| U6, U15 | brak stosu; sfabrykowane pola logiczne adaptera |
| U7a–d | stos od adresu ≠ RSP; RSP niewyrównany; poza `[stack_bottom, stack_top)`; poza stosem jądra |
| U8, U9, U10 | błędny RA; błędna granica instrukcji; błędny cel pośredni |
| U11, U12 | inny CR3; stos innej obserwacji / punktu / numeru / sesji / rejestrów |
| U13, U14, U16–U20 | stos obcięty (8 / 4 / 0 B); nieobsługiwane CFI; rejestry rekordu ≠ surowe; niejednoznaczne surowe; inny ELF; łańcuch bez okna; `ra-1` ≠ `ra` |
| R0–R4 | rzeczywisty ELF V6: tożsamość, okno, ścieżki 0x11bd69 → 0x11bddc → 0x1c0725 / 0x1c0714 (stos syntetyczny), r12 ≠ ns → False, 12/12 punktów historycznych None (brak stosu, wykrycie wady) |
| T1–T18 | adapter → stos → migawka → translacja (§9); ścieżka A z migawką innej obserwacji → False; zadeklarowany stos bez zgodnego pliku → None |

### 11.2 Regresje (`regresje-4`, końcowy stan kodu)

| test | wynik |
|---|---|
| test_kontekst_v6_6s5a (nowy) | 53/53 |
| test_akceptacja_kvm3v6 | **133/133** (126 + 7 nowych: K0, 6 przypadków Z5 kontekstu) |
| integracja_kvm3v6_f5 | 31/31 |
| test_kvm3v6 | 56/56 |
| test_kvm3v4 | 143/143 |
| test_przygotowanie_kvm3v5 | 91/91 |
| test_epoki_kvm3p | 99/99 |
| test_aud_r_6s5a | 99/99 |
| test_migawka_6s5a | 45/45 |
| test_sesja_kvm3_6s5a | 57/57 |
| test_sesja_prod_6s5a | OK |
| test_awaryjne_6s5a | 88/88 OK |

**Zmienione oczekiwania istniejących testów** (świadome, wynikają z korekty):
- **S6a**: dawniej PRZECHWYCONY przez heurystykę, teraz **odrzucony** (heurystyka wykryta).
- **S13**: `zakresy_okna` zwraca tylko okno; `FUNKCJE_ZEGARA` nie istnieje.
- **S5-rip**: odrzucenie bez migawki; dopuszczony wyłącznie `pmemsave` stron stosu.
- **Z**: plik ELF sesji jest syntetycznym ELF zamiast atrapy tekstowej.
- **Fikstura `fikstura_kvm3.rejestry_tekst`**: pełny zestaw GPR, jak `info registers` QEMU.

Brak wyników przebiegów 0–3: przebieg 0 to stan przed dostosowaniem testów, przebiegi 1–3 dotyczą poprzednich wersji testów. Logi są zachowane w `testy/regresje-{0..3}`.

**Integracja adapter → polityka (syntetyczna)**

Z0–Z6 obejmują:
- prawdziwy adapter na fikstury (3 punkty, ścieżka A, zachowany stos);
- `wykonaj` (8 poleceń);
- `decyduj` z `kontekst_obserwacji` 3/3 → AKCEPTACJA-TESTOWA (nigdy NATYWNA).

Przypadki kontekstu:

| przypadek | wynik |
|---|---|
| RIP spoza okna i sfabrykowane pola adaptera | ODRZUCONE |
| rejestry rekordu ≠ surowe | ODRZUCONE |
| niejednoznaczne surowe rejestry | NIEKOMPLETNE |
| ELF z rejestru ≠ kontrakt (poprawny ELF, inny SHA-256) | NIEKOMPLETNE |
| plik stosu podmieniony | NIEKOMPLETNE |
| plik stosu usunięty | NIEKOMPLETNE |

Ścieżka B: w tym przebiegu zintegrowana na poziomie adapter → migawka → `KX.ocen_punkt` (T1, T2). **Uzupełnione w §21.1:** pełna integracja ścieżki B przez `wykonaj` i `decyduj`.

### 11.3 Mutanty (`mutanty-2`; runner bez zmian, opakowanie `testy/mutant_modulu_v6_obs_r.py`)

| zestaw | mutanty | zabite behawioralnie | oryginał |
|---|---|---|---|
| kontekst_v6_6s5a (X1–X15) | 15 | 14 | przechodzi |
| sesja_kvm3_6s5a (S1–S3) | 3 | 3 | przechodzi |
| akceptacja_kvm3v6 (K1–K4) | 4 | 4 | przechodzi |
| **razem** | **22** | **21** | — |

Kryterium zabicia: stan WYKRYTY runnera i co najmniej jedna linia FAIL inna niż `FAIL wyjatek`. Moduły pozostały niezmienione (`modul_niezmieniony: true`).

**`mutanty-1`** jest zachowany razem z `mutanty-1.UWAGA.txt`.
- X13 został tam wykryty wyłącznie wyjątkiem (KeyError), więc nie liczył się jako zabity.
- Uzupełnienie testu: `z_usterka()` zamienia wyjątek weryfikatora na jawne FAIL.

**Przeżył X6 (`forma not in rodzaje_aw` → `False`).** Warunek jest nadmiarowy:
- AW dekoduje `rel32` zawsze, gdy `ra-5` = `e8`, oraz `call *%reg` zawsze, gdy `ra-2/ra-3` = `[REX] ff d0+r`.
- Instrukcja `call` kończąca się na `ra`, rozpoznana przez `objdump`, ma więc zawsze swoją formę wśród dekodowań AW. `call *%rsp` AW pomija, ale wtedy brak celów już wcześniej daje None.

Pozostawiony jako obrona w głąb i **nie** liczony jako zabity.

## 12. Mapowanie wymagań: stare → nowe

| wymaganie | historyczne (kvm3-3 / `kvm3-v6-pozytywna-natywna`) | V6-OBS-R (kvm3-4 / `…-obs-r`) |
|---|---|---|
| IF=0, CPL=0, CR3 = baza | adapter, przed przechwyceniem | **bez zmian** |
| Kontekst okna | heurystyka: RIP w oknie albo (RIP w funkcji zegara i dowolne z 64 słów w oknie) | A (RIP w oknie + K3) albo B (AW `ocen_stos` + K1 + K2); bez skanu stosu, bez listy zegara |
| Dowód kontekstu | wartość logiczna + opis w `punkt-NN.json` | `stos-NN-<p>.bin` (512 B) + rekord `stos` + `kontekst` (informacyjnie) |
| Kontekst w akceptacji | brak (tylko status PRZECHWYCONY) | **niezależnie, każdy punkt**: A/B + K4 + K5 z ELF z rejestru (SHA-256 == kontrakt). Brak → NIEKOMPLETNE, sprzeczność → ODRZUCONE; wymagane 12/12 |
| Audyt tablic, PMM, HHDM, W^X, IST, retencja | 12 PASS, IST 12 | **bez zmian** |
| Walidacja stanu (profil pozytywny) | 12 | **bez zmian** |
| Atrybucje / epoki / rejestr | 12 punktów, 11 przedziałów = 10 śledzonych (PELNY) + 1 stanowy K5→K6 (TYLKO_STAN) | **bez zmian**; przedziały stanowe nie są podnoszone (§21.3) |
| Inwentarz poleceń i artefakty | 35 poleceń, artefakty == kontrakt, manifest == kontrakt | **bez zmian** |
| Tożsamość | polityka `kvm3-v6-pozytywna-natywna`, łańcuch `kvm3v6-aud-r-1` | `kvm3-v6-pozytywna-natywna-obs-r`, `kvm3v6-obs-r-1`; stała `POLITYKA_HISTORYCZNA_V6` zachowuje nazwę historyczną |

Żaden warunek nie został usunięty.

**Zgodność wsteczna**
- Dossier historyczne oceniane bieżącą polityką daje NIEKOMPLETNE (§3.3).
- Adapter formatu 4 (K7) i tryb produkcyjny działają bez zmian.
- Polityka v2 i adapter awaryjny są bez zmian (§7.3).

## 13. Zmienione pliki

| plik | zmiana |
|---|---|
| `narzedzia/brb/kontekst_v6_6s5a.py` | **nowy**: K1–K5, `ocen_sciezke`, `ocen_tlumaczenie`, `ocen_punkt`, `zrzut_stosu` (przez SA) |
| `narzedzia/brb/sesja_kvm3_6s5a.py` | `kvm3-4`, `kvm3v6-obs-r-1`; usunięte `FUNKCJE_ZEGARA`, `SLOWA_STOSU`, `rip_w_oknie`; `kontekst_obserwacji`; `Kontekst(…, elf, elf_sciezka)`; `main`: ELF + zgodność okna nm/.symtab |
| `narzedzia/brb/akceptacja_kvm3v6.py` | nowa polityka, `POLITYKA_HISTORYCZNA_V6`, `elf_z_rejestru`, `stos_punktu`, `ocen_konteksty`, licznik `kontekst_obserwacji` |
| `narzedzia/brb/mutanty_v6_obs_r.py` | **nowy**: definicje 22 mutantów; analiza przez `mutanty_kvm3v6_audr.analiza` |
| `testy/test_kontekst_v6_6s5a.py` | **nowy** (53 przypadki) |
| `testy/elf_v6_obs_r.py` | **nowy**: syntetyczny ELF (deterministyczny, `6a33e9f2…`) |
| `testy/mutant_modulu_v6_obs_r.py` | **nowy**: opakowanie mutacji |
| `testy/fikstura_kvm3.py` | pełny zestaw GPR w `rejestry_tekst`, parametr `ogolne` atrapy QMP |
| `testy/test_akceptacja_kvm3v6.py` | ELF syntetyczny, K0, 6 przypadków kontekstu, licznik 3/3; **§21:** pełna integracja ścieżki B (ZB0–ZB5) |
| `testy/fikstura_kvm3v6.py` | **§21:** `SwiatV6(qmp_kw=…)` (RIP / GPR atrapy QMP), `sesja(…, elf, elf_sciezka)` |
| `testy/test_sesja_kvm3_6s5a.py` | S5-rip, S6a, S13 (§11.2) |
| `docs/brb/faza-6-s-5a-v6-obs-r.md` | ten raport |

Niezmienione (sprawdzone SHA-256):
- `awaryjne_6s5a.py`, `sesja_awaryjna_6s5a.py`;
- `migawka_6s5a.py`, `audyt_tablic.py`;
- `mutanty_audytora_6s5a.py`, `mutanty_kvm3v6_audr.py`, `manifest_narzedzi_kvm3p.py`;
- `testy/mutant_modulu_kvm3v6_audr.py`.

**Uwaga do ostatniego pliku:** jego znacznik `LANCUCH_AKCEPTACJI = 'kvm3v6-aud-r-1'` nie rozpozna już nowego adaptera. Dotyczy to wyłącznie odtwarzania historycznej kampanii AUD-R; plik pozostawiono bez zmian.

## 14. Testowane tożsamości (SHA-256)

Pełna lista: `.brb-build/6s5a-v6-obs-r/tozsamosci.sha256`, zaktualizowana po §21 (skrót inwentarza podany w odpowiedzi końcowej, bo inwentarz zawiera skrót tego raportu). Wersja przed §21: `tozsamosci-przed-21.sha256` (`c2e61366…`, 52 wpisy).

| plik | SHA-256 |
|---|---|
| `narzedzia/brb/kontekst_v6_6s5a.py` | `48b0aa18c4cf58e352f4b7150cff521cb2295c5cbf0ee13d2ea02a4692e30a21` |
| `narzedzia/brb/sesja_kvm3_6s5a.py` | `9deb1908de6e478df022a023e2be62f86a27fd2114396f8b262fd6fef67ba107` |
| `narzedzia/brb/akceptacja_kvm3v6.py` | `2577d726e0223d752df899f70b27b71e714fef2b3e46732e4d38801c2f9cda4f` |
| `narzedzia/brb/mutanty_v6_obs_r.py` | `1f37fc4393409d1f247a0d2af99b525ee60c187e5b55cb9ad131705ab2a2d453` |
| `narzedzia/brb/awaryjne_6s5a.py` (bez zmian) | `6fb20c43776b07ef346bdbd3d59dc6bf11dcedd3cd1c8cb828e88efbd5577ec1` |
| `narzedzia/brb/sesja_awaryjna_6s5a.py` (bez zmian) | `b5a56e856f69f6ef70d1562abff3a1ef9ef15cf261d9dbd561aca7a7d92fc4fd` |
| `testy/test_kontekst_v6_6s5a.py` | `802822d0ecbcc6dd6cc75cefd42b900806298dfe1dc34c36b86d7191eb933da5` |
| `testy/elf_v6_obs_r.py` | `062705812db0869ca1aa3e44cda4f705953476f2c7eed95a87869f0fc44ff3c9` |
| `testy/mutant_modulu_v6_obs_r.py` | `7a64210a390d7489064ddb345d646a9638fa31014d160c15e6ae7536a7d1c271` |
| `testy/fikstura_kvm3.py` | `486f316e99d8aea07e2231f8b05b07942139c35ea4f1c64c3bdd85e0a5059ea2` |
| `testy/test_akceptacja_kvm3v6.py` (§21; poprzednio `cf92e02e…`) | `af982f100814079bc25512bb73c0b05e4c2febf8b122cd45269a5a1400780f4c` |
| `testy/fikstura_kvm3v6.py` (§21) | `0d7d3720fb6bac551cf3859909ef58e9d682ea7f8a8fa37cb199699c65d0cd72` |
| `testy/test_sesja_kvm3_6s5a.py` | `06b399517bde252b375ef6e838b98cc07ffb4743ca0db6ce81391d8790ea1cff` |
| syntetyczny ELF testów (zbudowany: binutils 2.46) | `6a33e9f2b8b0d4bfb256939df0021a367e57bb1d4c747a38dfd3f6e52a383dc1` |
| ELF diagnostyczny V6 | `8a52bae566167b674ad9f032563c7d914b808e1930359bae8f15cafb4dfe1e15` |
| `mutanty-2/analiza.json` | `d1fabfe461d45cfac201ba75fc3eb936211f3639949a3855a3929dbe54af1b7c` |
| `analiza-historyczna.json` | `5ea5c53841f7405571eef34a53fedafa3393e53a319433d82903d3b5b5d45003` |

Środowisko: Python 3.14.4, GNU objdump 2.46.

---

## 15. Projekt kontraktu i konsekwencje (NIEFINALNY)

`.brb-build/6s5a-v6-obs-r/projekt-kontraktu/` (`projekt_kontraktu.py` `768e77ed…`):

- **`kontrakt-kvm-3-v6-obs-r-1.PROJEKT.json`** (`caa02664…`):
  - sesja `kvm-3-v6-obs-r-1`; 12 punktów i plan śledzenia z polityki;
  - artefakty identyczne z kontraktem-2 (commit `48f0f8d`, ELF `8a52bae5…`, ISO, EFI, układ, instrumentacja);
  - `adapter_sha256` = `9deb1908…`;
  - `narzedzia_commit: null` i `_status: PROJEKT - NIEWYKONYWALNY`.
- **`manifest-narzedzi.PROJEKT.json`**: 23 pliki, kanoniczny `5f3dc4d6d854…`, `MN.sprawdz` = [].
  - wobec historycznego manifestu V6 (`eac17850…`): dochodzą `awaryjne_6s5a.py`, `kontekst_v6_6s5a.py`, `sesja_awaryjna_6s5a.py`; zmieniają się `sesja_kvm3_6s5a.py` i `akceptacja_kvm3v6.py`; punkty wejścia bez zmian;
  - wobec manifestu awaryjnego `bc5cd2b` (`8220d639…`): dochodzi `kontekst_v6_6s5a.py`; zmieniają się te same dwa pliki.

Kontrakt wykonawczy **nie** został sfinalizowany, bo narzędzia są niezatwierdzone. Po commicie właściciela finalizacja wymaga:
- nowego kontraktu-2 z `narzedzia_commit` = nowy HEAD i manifestem zatwierdzonego drzewa;
- nowego kontraktu próby na sucho;
- nowego inwentarza oczekiwań.

## 16. Integralność dowodów historycznych

Weryfikacja strumieniowa (`weryfikuj_inwentarze.py`, `posix_fadvise(DONTNEED)`; przebieg `v6obsr-hist-po-2`):

| inwentarz | SHA-256 | wpisy | błędy |
|---|---|---|---|
| historyczne V6 (przed/po) | `91c78e9a…` | 19957 | 0 |
| dowody-fail-FH1-1 | `3d33f1f7…` | 40 | 0 |
| dowody-fail-FDMA-1 | `80e9f2d1…` | 53 | 0 |
| dowody-fail-FDMA-2 | `5fc3ab01…` | 103 | 0 |
| dowody-fail-FH4-1 | `aa7c5dd5…` | 110 | 0 |

W korzeniach historycznych nie przybył żaden plik (19957 == 19957).

Przebiegi oznaczone jako nieważne (`*.NIEWAZNY.txt`):
- `v6obsr-hist-po-1`: przerwany przez strażnik W6, bo `sha256sum -c` wypełniał page cache w cgroup; tę samą przyczynę miał `fin-aud-r-1`;
- `v6obsr-historia-1`: błędna ścieżka `decyzja.json`, wynik niezapisany.

## 17. Proponowana przyszła sesja natywna (wymaga osobnej autoryzacji)

- **Sesja:** `kvm-3-v6-obs-r-1`, nowa przestrzeń `.brb-build/6s5a-kvm3-v6-obs-r/`, bez kolizji z `sesja-v6/kvm-3-v6`.
- **Artefakt:** niezmieniony (ELF `8a52bae5…`, ISO `6f75548c…`, EFI `6aaf8dd2…`, układ `59b9bae9…`), bez przebudowy.
- **Punkty i przedziały:** wszystkie 12 punktów, **11 przedziałów: 10 śledzonych (PELNY) + 1 stanowy K5→K6 (TYLKO_STAN)**. Wektor `sledzenie` w kontrakcie ma 12 pozycji (11 × `PELNY` + `TYLKO_STAN`), bo pozycja 0 (K0) nie otwiera przedziału (§21.3).
- **Narzędzia:** adapter `kvm3-4`, łańcuch `kvm3v6-obs-r-1`, polityka `kvm3-v6-pozytywna-natywna-obs-r`.
- **Oczekiwanie (hipoteza do weryfikacji, nie wynik):**
  - w każdym punkcie ścieżka A (RIP w pętli okna) albo B: 0x11bd69 / 0x11bddc → 0x1c0714 albo 0x1c0725;
  - 512 B stosu, 1 strona (0xa55000), PA z tablic migawki;
  - akceptacja z `kontekst_obserwacji` 12/12 oraz wszystkimi dotychczasowymi warunkami.
- **Kolejność:**
  1. commit właściciela;
  2. finalizacja kontraktu i manifestu po commicie;
  3. próba na sucho (bez QEMU);
  4. bramka MemAvailable ≥ 4096 MiB;
  5. **osobna autoryzacja**;
  6. dokładnie jedno uruchomienie;
  7. `akceptacja_kvm3v6.py wykonaj`.
- **Wynik nie naprawia wstecz `kvm-3-v6`.** Byłby nową, niezależną obserwacją tego samego artefaktu.

## 18. Zasoby

Wszystkie obciążenia szły przez `uruchom_obciazenie.py` z `MemoryHigh 768M`, `MemoryMax 1G`, `MemorySwapMax 0`, sekwencyjnie.

Szczyty:
- obciążenie: ≤ 572 MiB (regresje), mutacje ≤ 127 MiB;
- minimalne MemAvailable: 4624 MiB;
- swap: 0 we wszystkich przebiegach.

Nie wyłączano systemd-oomd, nie czyszczono globalnego page cache, nie zmieniano konfiguracji swap i nie kończono cudzych procesów. Próg natywny 4096 MiB zostaje zachowany na przyszłość. Bieżące MemAvailable: ~5011 MiB.

## 19. Ograniczenia

1. **12 punktów historycznych pozostaje niezweryfikowanych.** Brakujących bajtów stosu nie rekonstruowano i nie łączono dowodów z różnych sesji.
2. ~~Pełne `decyduj` ze ścieżką B nie zostało wykonane~~ — **usunięte w §21.1**: pełna integracja ścieżki B wykonana na danych syntetycznych (3 punkty). Nadal jest to wynik **syntetyczny**, nie natywny.
3. K2 i K3 zależą od `objdump` (deasemblacja liniowa, jak w weryfikacjach F-H4). Równość celu wywołania nadal wynika z AW (rel32, wartość rejestru, przylegające `movabs`). Dla V6 przepływ r12 jest dodatkowo zweryfikowany statycznie.
4. `MAKS_GLEBOKOSC` = 3 pochodzi z AW (bez zmian). Ścieżka V6 wymaga 2 krawędzi.
5. Syntetyczny ELF jest budowany przez binutils hosta (deterministyczny przy 2.46). Inna wersja może dać inny skrót, przy tej samej semantyce testów.
6. Ścieżka A wymaga jedynie granicy instrukcji. Nie rozwija stosu, ale stos jest zawsze zachowywany jako dowód.
7. X6 przeżył (§11.3).
8. Zależność manifestu awaryjnego (§7.3): **zaakceptowana przez właściciela**. Konsekwencja potwierdzona w §21.2: CLI `awaryjne_6s5a.py decyduj` na historycznym dossier daje dziś ODRZUCONE (manifest narzędzi ≠ kontrakt `bc5cd2b`), choć logika polityki v2 daje nadal 65/65. Kontraktów awaryjnych nie regenerowano.
9. CLI `akceptacja_kvm3v6.py` drukuje najwyżej 12 braków / naruszeń (zachowanie istniejące); pełna lista dostępna z funkcji `decyduj`.
10. Adapter V6 uruchomiony jako `__main__` ładuje przy zrzucie stosu drugą instancję modułu `sesja_kvm3_6s5a` (przez leniwy import `sesja_awaryjna_6s5a`). Zweryfikowane jako nieszkodliwe (§21.2), ale jest to podwójne załadowanie, nie pojedynczy moduł.

## 20. Pliki proponowane do commitu

```
narzedzia/brb/kontekst_v6_6s5a.py
narzedzia/brb/sesja_kvm3_6s5a.py
narzedzia/brb/akceptacja_kvm3v6.py
narzedzia/brb/mutanty_v6_obs_r.py
testy/test_kontekst_v6_6s5a.py
testy/elf_v6_obs_r.py
testy/mutant_modulu_v6_obs_r.py
testy/fikstura_kvm3.py
testy/fikstura_kvm3v6.py
testy/test_akceptacja_kvm3v6.py
testy/test_sesja_kvm3_6s5a.py
docs/brb/faza-6-s-5a-v6-obs-r.md
```

**12 plików** (było 11). Dodany `testy/fikstura_kvm3v6.py`: istniejąca fikstura integracji V6, rozszerzona o rejestry atrapy QMP i ELF dla ścieżki B (§21.1). Zmiana dotyczy wyłącznie testów; kod wykonawczy bez zmian.

Dowody z `.brb-build/6s5a-v6-obs-r/` (nieśledzone) pozostają lokalnie. Fazy 6-S.5a i ZT-12 **nie** są zamknięte.

**Uruchomienia QEMU w tym etapie: 0.**

---

## 21. Końcowa ograniczona weryfikacja integracyjna przed commitem (2026-12-15)

Decyzja właściciela: kierunek V6-OBS-R zaakceptowany w udokumentowanym zakresie. X6 zaakceptowany jako ograniczenie (wynik 21/22 bez zmian). Konsekwencja domknięcia importów dla manifestów awaryjnych zaakceptowana. Kontraktów awaryjnych nie regenerowano; sesji awaryjnych nie uruchamiano.

**Kod wykonawczy w tym kroku: BEZ ZMIAN.** Skróty `kontekst_v6_6s5a.py` `48b0aa18…`, `sesja_kvm3_6s5a.py` `9deb1908…`, `akceptacja_kvm3v6.py` `2577d726…` są identyczne jak w §14. `awaryjne_6s5a.py` `6fb20c43…` i `sesja_awaryjna_6s5a.py` `b5a56e85…` bez zmian. Zmieniono wyłącznie testy: `testy/fikstura_kvm3v6.py`, `testy/test_akceptacja_kvm3v6.py`.

HEAD == `59db9eaa…`; `git diff 48f0f8d HEAD -- jadro sterowniki Makefile` pusty; brak zmian roboczych w tych ścieżkach. **QEMU: 0.**

### 21.1 Pełna integracja ścieżki B (syntetyczna, 3 punkty)

Istniejąca fikstura (`fikstura_kvm3v6.SwiatV6`, `V.sesja`) i istniejący test (`test_akceptacja_kvm3v6.py`, sekcja ZB). Bez nowego frameworka.

Przebieg (wszystko kodem produkcyjnym; kontekst nie jest nigdzie wpisywany ręcznie):
1. Rzeczywisty adapter `Przechwytywanie` na atrapie QMP. RIP = `ret` syntetycznego `hpet_odczytaj_tick` (0x11b9d5, poza oknem), R12 = `czas_monotoniczny_ns`, stos zmapowany pod RSP 0xD80000 z ramkami `ns` → okno.
2. Surowe rejestry, 512 B stosu (`stos-NN-*.bin`), migawka — z tego samego zatrzymania.
3. `A6.wykonaj`: 8 obowiązkowych poleceń offline (3 audyty, 3 walidacje stanu, 2 atrybucje), rzeczywisty rejestr akceptacji.
4. Model IST testowy (istniejący `ist_model_testowy`, jak w Z4).
5. `A6.decyduj` z niezależną weryfikacją kontekstu (`kontekst_v6_6s5a.ocen_punkt`) i translacją z tablic migawki.

Wynik (`regresje-5/test_akceptacja_kvm3v6/integracja-sciezki-b.json`, `76f979fb…`):

| punkt | ścieżka | adresy powrotu | PA strony stosu | wynik |
|---|---|---|---|---|
| K0-baza | B | 0x11b9ec → 0x12d416 | 0xd80000 | True |
| K1-A-B-zywe | B | 0x11b9ec → 0x12d411 | 0xd80000 | True |
| K2-koniec | B | 0x11b9ec → 0x12d416 | 0xd80000 | True |

**Decyzja: AKCEPTACJA-TESTOWA (kod 0)**; liczniki: audyt 3, IST 3, stan 3, atrybucje 2 (1 śledzony + 1 stanowy), `kontekst_obserwacji` 3 == wymagane. Ta sama sesja oceniona polityką natywną: nie AKCEPTACJA-NATYWNA (ZB3).

**Przypadki negatywne** (dowody punktu K1 zmienione po przechwyceniu tak, jak zostawiłby je wadliwy adapter; rekord adaptera `kontekst.wynik == True` **pozostaje**; pełne `decyduj`):

| przypadek | decyzja | kod | przyczyna (kontekst K1) |
|---|---|---|---|
| brak dowodu stosu (rekord i plik usunięte) | **NIEKOMPLETNE** | 2 | `B: brak dowodu stosu tej obserwacji` |
| wywołujący zegar niezwiązany z oknem (`obcy_wolajacy`), adres okna głębiej na stosie | **NIEKOMPLETNE** | 2 | `0x12d511: 0x0 nie jest zweryfikowanym adresem powrotu` |
| niespójna translacja fizyczna (PA w rekordzie ≠ tablice migawki) | **ODRZUCONE** | 1 | ścieżka powrotu poprawna, ale `K5: … walker 0xd80000 != adapter 0xd81000` |
| stos innej obserwacji (rekord i plik punktu K0) | **ODRZUCONE** | 1 | `dowod stosu z innej obserwacji / sesji / innych rejestrow` |
| stos innej sesji | **ODRZUCONE** | 1 | jw. |

We wszystkich pięciu przypadkach `kontekst_obserwacji` = 2 (≠ 3), a pozytywny wynik adaptera nie zmienił decyzji. Po przywróceniu dowodów decyzja ponownie AKCEPTACJA-TESTOWA (ZB5). Integracja ścieżki A (Z0–Z7, przypadki kontekstu Z5) zachowana bez zmian.

Przypadek „zegar niezwiązany z oknem” daje NIEKOMPLETNE, nie ODRZUCONE: rozwinięcie ramki `obcy_wolajacy` trafia na słowo, które nie jest adresem powrotu, więc łańcuch jest nierozstrzygnięty (brak dowodu), a nie sprzeczny. Obie decyzje wykluczają akceptację.

### 21.2 Rzeczywiste punkty wejścia CLI (bez QEMU)

Tryb wywołania jak w kontraktach wykonania: `python3 -I narzedzia/brb/<narzędzie>.py …`; część z katalogu `/`. Strażnik: atrapa `qemu-system-x86_64` na początku `PATH` zapisuje znacznik i kończy się kodem 99 — **znacznik nieobecny** we wszystkich przebiegach; katalogi sesji nie zostały utworzone. Skrypty: `punkty_wejscia.sh` (`e726cc2e…`), `punkty_wejscia_2.sh` (`0166e949…`).

| punkt wejścia | wynik |
|---|---|
| `--help` dla `sesja_kvm3_6s5a`, `akceptacja_kvm3v6`, `sesja_awaryjna_6s5a`, `awaryjne_6s5a`, `audyt_offline_6s5a`, `stan_v6_6s5a`, `atrybucja_tablic_6s5a`, `manifest_narzedzi_kvm3p` (z `/`) | wszystkie: moduł `__main__` załadowany, domknięcie importów bez cyklu, `usage` wydrukowane (kod 0; `akceptacja_kvm3v6` i `stan_v6_6s5a` kończą się kodem 64 — istniejące mapowanie argparse) |
| `sesja_kvm3_6s5a.py` na sucho, **projekt** kontraktu | ODMOWA (kod 4): `narzedzia_commit (40 hex)` — projekt jest poprawnie odrzucany jako kontrakt wykonawczy |
| `sesja_kvm3_6s5a.py` na sucho (z `/`), **ATRAPA-TESTOWA** kontraktu (kopia projektu z `narzedzia_commit = '0'*40`, oznaczona, w katalogu wyników, nie jest kontraktem) + rzeczywiste artefakty V6 | **tożsamość ZGODNA**, narzędzia zgodne z manifestem, ELF V6 załadowany, okno `nm` == `.symtab` = [0x1c0700, 0x1c0732), `qemu: NIE URUCHOMIONO`, kod 10 (`v6-na-sucho-atrapa.json` `49ce5b39…`) |
| `sesja_awaryjna_6s5a.py` na sucho, kontrakt `bc5cd2b/FH4` | ODMOWA (kod 4): manifest ≠ drzewo (`kontekst_v6_6s5a.py` spoza manifestu; `sesja_kvm3_6s5a.py`, `akceptacja_kvm3v6.py` ≠ manifest). Łańcuch importów `sesja_awaryjna → sesja_kvm3 → kontekst_v6 → awaryjne` działa; odmowa = zaakceptowana konsekwencja |
| `awaryjne_6s5a.py decyduj` na historycznym `fail-FH4-1` | ODRZUCONE (kod 1), `utrwalona: false`: kontrola manifestu narzędzi (ta sama konsekwencja). Historyczna `decyzja-awaryjna.json` **nie** została nadpisana (zapis w trybie `x`; inwentarz FH4 zgodny) |
| logika polityki v2 (`AW.decyduj` w procesie, bez kontroli manifestu, bez utrwalania) na `fail-FH4-1` | **AKCEPTACJA-AWARYJNA, 65 spełnionych**, lista warunków identyczna z decyzją historyczną (`fh4-logika-v2.json` `93d4763c…`) |
| `akceptacja_kvm3v6.py decyduj` na historycznym `kvm-3-v6` | NIEKOMPLETNE (kod 2), liczniki 12/12/12/11/10/1, `kontekst_obserwacji` 0 — zgodnie z §3.3; brak zapisu (CLI decyduj nie zapisuje plików; decyzja historyczna `13831eb8…` bez zmian) |
| `sesja_kvm3_6s5a.py` jako `__main__` (runpy) + leniwy `kontekst_v6_6s5a.zrzut_stosu` | zrzut 512 B, 1 strona; import `sesja_awaryjna_6s5a` w trakcie działania powiódł się; ładuje drugą instancję `sesja_kvm3_6s5a` (obok `__main__`) — bez błędu i bez wpływu na wynik zrzutu (`main-zrzut-stosu.json` `7d379b48…`) |

Rozróżnienie: import w runnerze testów (testy 1–4 z §11) ≠ wykonanie punktu wejścia. Tu wykonano rzeczywiste punkty wejścia jako `__main__` w trybie `-I`. Nie odtworzono żadnej awarii, więc architektury współdzielonej nie zmieniano.

Przebieg nieważny: `punkty-wejscia-2`, część b (błąd ścieżki w skrypcie: `$PWD` wewnątrz `(cd /)`) — `punkty-wejscia-2.NIEWAZNY-czesc-b.txt`; powtórzony jako `punkty-wejscia-3`.

### 21.3 Liczba przedziałów (zweryfikowana)

| źródło | punkty | wektor `sledzenie` | przedziały (`Polityka.przedzialy()`) |
|---|---|---|---|
| kontrakt historyczny `kontrakt-kvm-3-v6.json` (`6059624e…`, nie modyfikowany) | 12 | 12 pozycji: 11 × `PELNY` + `TYLKO_STAN` | 11: 10 × PELNY + 1 × TYLKO_STAN (K5→K6) |
| projekt `kontrakt-kvm-3-v6-obs-r-1.PROJEKT.json` | 12 | identyczny | identycznie; `kontrola_kontraktu` = [] |
| polityka `kvm3-v6-pozytywna-natywna-obs-r` | 12 | `('PELNY',)*11 + ('TYLKO_STAN',)` | 11: 10 + 1 |

Przedział i ma tryb `sledzenie[i]` dla i = 1..11; pozycja 0 (K0) nie otwiera przedziału. Zapis „11 × PELNY + TYLKO_STAN” w §17 opisywał wektor planu, nie przedziały — sformułowanie poprawione. **Projekt kontraktu był poprawny; nie zmieniono go.** Przedział stanowy K5→K6 nie jest podnoszony.

### 21.4 Regresje ukierunkowane (`regresje-5`)

Tylko testy zależne od zmienionej fikstury (`grep fikstura_kvm3v6 testy/*.py`):

| test | wynik |
|---|---|
| `test_akceptacja_kvm3v6` | **143/143** (133 + 10: ZB0, ZB1, ZB2, ZB3, 5 × ZB4, ZB5) |
| `integracja_kvm3v6_f5` | 31/31 |

Kod wykonawczy niezmieniony, więc pełnych 12 zestawów regresji (§11.2) ani 22 mutantów (§11.3) nie powtarzano; tamte wyniki obowiązują dla tych samych skrótów narzędzi. Syntetyczny ELF zbudowany ponownie w teście: `6a33e9f2…` (identyczny).

Zasoby (768M / 1G / swap 0, sekwencyjnie): wszystkie przebiegi tego kroku bez interwencji strażnika; swap 0.

### 21.5 Integralność dowodów po weryfikacji końcowej (`v6obsr-hist-po-3`, strumieniowo)

Historyczne V6 `91c78e9a…` 19957/19957; FH1 `3d33f1f7…` 40; FDMA-1 `80e9f2d1…` 53; FDMA-2 `5fc3ab01…` 103; FH4 `aa7c5dd5…` 110 — **0 błędów**. Liczba plików w korzeniach V6: 19957 (bez nowych). Brak nowych plików w dossier `fail-FH4-1`.

### 21.6 Tożsamości dodane w tym kroku

| plik | SHA-256 |
|---|---|
| `testy/test_akceptacja_kvm3v6.py` | `af982f100814079bc25512bb73c0b05e4c2febf8b122cd45269a5a1400780f4c` |
| `testy/fikstura_kvm3v6.py` | `0d7d3720fb6bac551cf3859909ef58e9d682ea7f8a8fa37cb199699c65d0cd72` |
| `integracja-sciezki-b.json` (regresje-5) | `76f979fbeaa18b1bb299e027674c6325dbe57bc1423d26327989869594d4c716` |
| `regresje-5/test_akceptacja_kvm3v6.log` | `68e9a71b72fbec899ded2108f60ca9db338df99c4bd4808a3e2368b7081a5047` |
| `regresje-5/integracja_kvm3v6_f5.log` | `04de125c9801a2c1d7a08d4cd6155bef8fa5c35b3ce2d7996a59b1c90cf1a4c2` |
| `punkty-wejscia-3/v6-na-sucho-atrapa.json` | `49ce5b39d9145fa8691478fad241ab86b06de76b05e9a1c4c1cbdf326d2f7260` |
| `punkty-wejscia-3/fh4-logika-v2.json` | `93d4763cf2fd2d23348f7811a7afc89c315cc3a2c9abfdb58c08e96d11ba16c1` |
| `punkty-wejscia-3/kontrakt-ATRAPA-TESTOWA.json` (nie jest kontraktem) | `9aba6096017f95c3dc0f43e4c277f2dd65e7a134ce8e419b6df6a04ea6b7668e` |
| `punkty-wejscia-1/main-zrzut-stosu.json` | `7d379b4898a6f3656d3624aed993bb8bb59c9d8119ee4ca883eb9d7723edac77` |
| syntetyczny ELF (regresje-5) | `6a33e9f2b8b0d4bfb256939df0021a367e57bb1d4c747a38dfd3f6e52a383dc1` |

Projekt kontraktu bez zmian (`caa02664…`). Pełny inwentarz: `tozsamosci.sha256` (§14).

### 21.7 Werdykt

Nie znaleziono wady materialnej. Kod wykonawczy bez zmian; zmiany wyłącznie w dwóch istniejących plikach testów. **READY FOR COMMIT** — 12 plików z §20.

**SYNTHETIC PASS IS NOT NATIVE PASS.** Ocena V6 dla kontekstu obserwacji pozostaje CZĘŚCIOWA do czasu osobno autoryzowanej sesji `kvm-3-v6-obs-r-1`. **Uruchomienia QEMU w tym kroku: 0.**
