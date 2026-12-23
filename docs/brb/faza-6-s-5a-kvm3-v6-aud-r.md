# Faza 6-S.5a-KVM3-V6-AUD-R — ograniczona korekta łańcucha akceptacji formatu 5 (D1, D2, D3)

Data: 2026-12-11. Gałąź `feature/bootloader`. Dowody: `.brb-build/6s5a-kvm3-v6-aud-r/`.

> INDIVIDUAL BUFFER VALIDITY IS NOT DISJOINT OWNERSHIP · DECODED IS NOT VALIDATED · AVAILABLE RESULTS ARE NOT NECESSARILY
> COMPLETE RESULTS · CAPTURE COMPLETE IS NOT AUDIT PASS · SYNTHETIC PASS IS NOT NATIVE PASS · MISSING EVIDENCE IS NOT ZERO

**Wynik: korekta hosta zakończona, weryfikacja hosta PASS — prośba o akceptację właściciela.**

- QEMU, KVM ani TCG nie były uruchamiane.
- Autoryzacja jednej sesji natywnej `kvm-3-v6` pozostaje **niezużyta**. Jej użycie wymaga: akceptacji, commitu, pushu,
  świeżego `kontrakt-2` i udanego preflightu wykonawczego (§12).
- Historyczny raport BLOCKED (`docs/brb/faza-6-s-5a-akceptacja-natywna-kvm3-v6.md`) zachowany bez zmian werdyktu.

## 1. Baza i tożsamości (przed modyfikacją)

| Kontrola | Wynik |
|---|---|
| HEAD = origin/feature/bootloader | `fbae5c07f6d39c49ce98ca881327d24dafc37cee` (narzędzia V6); rodzic `48f0f8d114ad8d83c3ef358d864937f36e7d2111` (źródło produkcyjne) |
| Drzewo | czyste, poza oczekiwanym nieśledzonym raportem BLOCKED |
| ELF diag `8a52bae5…`, stripped `cce162cc…`, ISO `6f75548c…`, EFI `6aaf8dd2…`, plik układu `8de00e68…`, manifest instrumentacji `d4b29a7a…` (+ ELF produkcyjny `ceb878b3…`) | **OK** przed i po korekcie (`baza.txt`, `oczekiwane.sha256`, §11) |
| Kanoniczna tożsamość układu | `59b9bae9558019fc76a91e9f909c161d0724dd3bf8f110b31c07e73ebe0e21ad` |

Nie przebudowywano, nie podmieniano i nie strippowano artefaktów. Źródła produkcyjne, nakładka R6 i limity architektoniczne
są bez zmian. Dowody `.brb-build/6s5a-kvm3-v6-native/` i `.brb-build/6s5a-kvm3-v6-resume/` (w tym `kontrakt-1`,
`tozsamosci-v6.txt` i `preflight/integracja_f5.py` z wynikiem 29 OK / 2 FAIL) nie były modyfikowane.

## 2. Pierwotne dowody D1–D3 (preflight KVM3-V6-NATIVE)

Z `.brb-build/6s5a-kvm3-v6-native/preflight/rob-4/wyniki.json`:
- **D1:** obraz zaczynający się w 40. stronie magazynu przeszedł adapter, audyt, atrybucję i dekoder (AKCEPTACJA). Każdy
  bufor był sprawdzany osobno, nigdzie nie porównywano zakresów.
- **D2:** wyzerowany `stan-v6` (`pmm_zainicjalizowany = 0`, `direct_map_aktywny = 0`) dawał `ZDEKODOWANE`, kod 0.
- **D3:** `Przechwytywanie.audyty_odroczone` generowało tylko audyt i atrybucję. Dekoder stanu był krokiem ręcznym, a
  decyzja końcowa nie była skodyfikowana.

## 3. Dokładne poprawki

| Plik | Zmiana |
|---|---|
| `narzedzia/brb/stan_v6_6s5a.py` | D1: `ramki_bufora`, `przedzial_stron`, `rozlaczne`, `kontrola_rozlacznosci`. D2: `walidacja_punktu`, profil `pozytywny-v6`, statusy ZDEKODOWANE / ZWALIDOWANE / NARUSZENIE / NIEKOMPLETNE, tożsamość wyniku. CLI: `--profil --kontrakt --punkt`, kody 0/1/2/64, odmowa przy istniejącym pliku wyniku (wcześniej `FileExistsError` dawał kod 1 kolidujący z nowym znaczeniem). Pętla kontroli stron obrazu przeniesiona do wspólnej `ramki_bufora` (reguły bez zmian). |
| `narzedzia/brb/akceptacja_kvm3v6.py` (nowy) | D3: polityka natywna (stała), inwentarz z kontraktu, `wykonaj` (rejestr kodów i SHA-256) i `decyduj`. |
| `narzedzia/brb/sesja_kvm3_6s5a.py` | D3: `audyty_odroczone` dla formatu 5 zwraca jedno obowiązkowe polecenie `akceptacja_kvm3v6.py wykonaj` z wymaganym inwentarzem (35). Formaty historyczne bez zmian. Stała `LANCUCH_AKCEPTACJI`; `WERSJA_ADAPTERA` celowo bez zmian (znaczniki historycznych opakowań mutacji). |
| `narzedzia/brb/atrybucja_tablic_6s5a.py` | D3: pole `tozsamosc_wyniku` (manifest i punkt obu migawek, sesja, SHA-256 kontraktu, SHA-256 modułu). Logika atrybucji bez zmian. |
| `narzedzia/brb/manifest_narzedzi_kvm3p.py` | `akceptacja_kvm3v6.py` dodane do punktów wejścia. |

## 4. Rozłączność fizyczna (D1)

`stan_v6_6s5a.kontrola_rozlacznosci` działa zawsze dla formatu 5:
1. **Obraz:** deskryptor `diag-obraz` z układu (magia, wersja, stan GOTOWY, kod 0, rozmiar 512 KiB, **dokładnie 128
   stron**, metadane zatrzymania == przydział). Następnie `migawka.przedzial_magazynu`: `pa > 0` i wyrównane, `n > 0` i
   wielokrotność strony, domena PMM z układu, okno HHDM, `VA == HHDM + pa`, kanoniczność, brak przepełnienia.
2. **Magazyn:** deskryptor `diag-zdarzenia` walidowany istniejącym `migawka.magazyn_v4` (stan, uzbrojenie, rozmiary z
   DWARF, przedział PA/VA). Wymagane **dokładnie 80 stron** i surowy magazyn o długości z układu.
3. **Każda strona obu buforów** (`ramki_bufora`): translacja przez rzeczywiste tablice migawki (CR3), VA = HHDM + pa +
   i·4096 → pa + i·4096. Uprawnienia efektywne: supervisor, RW, NX (EFER.NXE wymagane). Ramka przydzielona w PMM
   (dostępna i niewolna).
4. **Przedziały fizyczne** `[pa, pa + strony·4096)` (`przedzial_stron`: liczby całkowite bez zawijania, `bool` nie jest
   liczbą, koniec ≤ 2^64) muszą być rozłączne (`rozlaczne`: przylegające są rozłączne).
5. **Zbiór ramek z translacji** musi mieć dokładnie **208** elementów. Aliasowanie translacji też jest naruszeniem,
   niezależnie od porównania przedziałów.

Klasyfikacja:
- brak, obcięty albo niepoprawny deskryptor, brak map PMM, błędna liczba stron lub translacja → `NIEZWERYFIKOWANA`
  (brak dowodu; **nigdy pusty przedział**);
- nakładanie albo inna liczba ramek → `NARUSZENIE`.

Indywidualne kontrole buforów zostają: atrybucja nadal sprawdza magazyn w obu migawkach, a dekoder obraz.

## 5. Warunki semantyczne punktu (D2)

- Dekodowanie i walidacja są rozdzielone: pola `dekodowanie`, `walidacja.status` i `status`. Zdekodowane dane zostają w
  wyniku także przy naruszeniu.
- Profil `pozytywny-v6` (tylko na żądanie) wymaga:
  - `pmm_zainicjalizowany == 1`;
  - `direct_map_aktywny == 1`;
  - zgodnej tożsamości migawki z kontraktem (`migawka.sprawdz_tozsamosc`, kontrakt v2);
  - rozłączności `ZWERYFIKOWANA`.
- Wartość 0 → **NARUSZENIE** (kod 1). Kodowanie spoza bool, brak pola, obcięcie albo niezgodna tożsamość →
  **NIEKOMPLETNE** (kod 2). Oba stany blokują akceptację.
- Bez profilu warunki punktu **nie są narzucane**: formaty historyczne, migawki wczesnego rozruchu i przyszłe sesje
  ścieżek awaryjnych. Status jest wtedy `ZDEKODOWANE`, z jawnym „walidacja NIEWYKONANA”. Naruszenie rozłączności daje
  NARUSZENIE także bez profilu.

## 6. Polityka akceptacji końcowej (D3)

`akceptacja_kvm3v6.py`:
- **Polityka natywna** `POLITYKA_NATYWNA_V6` jest stałą modułu: 12 punktów w kolejności kontraktu, plan PEŁNY ×11 +
  TYLKO_STAN. Daje to 10 przedziałów śledzonych (K0…K5) i dokładnie 1 stanowy (K5→K6).
  - `Polityka` odrzuca TYLKO_STAN poza ostatnim przedziałem.
  - Nie ma pola ani opcji wyłączającej IST.
- **`wykonaj`** wykonuje kolejno:
  1. kontrakt v2 == polityka;
  2. narzędzia == manifest kontraktu (pliki i załadowane moduły);
  3. artefakty == kontrakt (ELF, stripped, ISO, EFI, adapter, kanoniczny układ z pliku);
  4. **nowy** katalog `akceptacja/` (istniejący oznacza odmowę: wynik historyczny nie zasila sesji);
  5. pełny inwentarz z **kontraktu**, wykonywany sekwencyjnie: 12 × audyt offline (natywny, 640 MiB), 12 × walidacja
     stanu (`--profil pozytywny-v6`), 11 × atrybucja;
  6. `rejestr.json`: rzeczywisty kod procesu, SHA-256 pliku wyniku, nonce;
  7. decyzja.
- **`decyduj`** (tylko odczyt, powtarzalne) wymaga:
  - kontrakt == polityka;
  - **przechwycenie osobno**: `punkt-NN.json` PRZECHWYCONY i opublikowana migawka dla każdego punktu, migawka tej
    sesji, punktu i numeru, brak `NIEKOMPLETNA-*` / `NIEUDANA-*`;
  - rejestr: ta sama sesja, SHA-256 kontraktu, polityka i manifest narzędzi; weryfikacja artefaktów bez błędów;
    **dokładnie oczekiwany inwentarz w kolejności** (brak, duplikat, nadmiar, zamiana polecenia = odrzucenie);
    SHA-256 pliku == rejestr (podmiana = odrzucenie); identyczny plik dla dwóch wpisów = kopia;
  - każdy wynik: poprawny JSON, znany werdykt, **kod procesu zgodny z werdyktem JSON**, tożsamość wyniku == oczekiwany
    punkt. SHA-256 manifestu migawki jest liczony z plików, sprawdzane są numer punktu, sesja i SHA-256 kontraktu.
    Wynik innego punktu lub historyczny nie przechodzi;
  - liczby: 12 audytów pamięci PASS (kod 0, werdykt akceptacji PASS, tożsamość zgodna, `braki == []`), **12 inspekcji
    IST PASS** (FAIL = naruszenie, brak = brak dowodu), 12 walidacji ZWALIDOWANE (rozłączność 208, flagi punktu), 11
    atrybucji: 10 WYJAŚNIONE z historią KOMPLETNA i zdarzeniami oraz dokładnie 1 WYJAŚNIONE-STANOWO
    (CELOWO_NIEZBIERANA, tryb TYLKO_STAN) dla ostatniego przedziału;
  - przedział stanowy także musi mieć pełny dowód stanu: zgodność migawek, `braki == []`, struktura tablic obu migawek
    i magazyn zweryfikowany w obu migawkach. CELOWO_NIEZBIERANA nie zwalnia z dowodu stanu ani z walidacji stanu K5/K6.
- Werdykty: `AKCEPTACJA-NATYWNA` (0, wyłącznie dla stałej polityki natywnej), `ODRZUCONE` (1: wykazane niepowodzenie),
  `NIEKOMPLETNE` (2). Polityka testowa daje co najwyżej `AKCEPTACJA-TESTOWA`.
- **Wywołanie w procedurze natywnej:** adapter zapisuje w `audyty-odroczone.json` polecenie `akceptacja_kvm3v6.py
  wykonaj` i wymagany inwentarz. Procedura §12 uruchamia je po zakończeniu QEMU.

## 7. Rozdzielenie dowodu syntetycznego i natywnego

- Fikstura nie modeluje GDT, TSS ani IDT, więc IST jest FAIL w każdej migawce fikstury.
- Wyłączenie IST istnieje **wyłącznie** w infrastrukturze testów:
  - funkcja `decyzja_syntetyczna` w `testy/integracja_kvm3v6_f5.py`;
  - `ist_model_testowy` w `testy/test_akceptacja_kvm3v6.py`.
- Narzędzie nie ma przełącznika. Test Z2 dowodzi, że na rzeczywistej ścieżce (adapter, rzeczywiste narzędzia) natywna
  polityka odrzuca sesję **wyłącznie** z powodu IST. Z3 i Z4b: dane syntetyczne nigdy nie dają `AKCEPTACJA-NATYWNA`.
- Testy K3 potwierdzają brak pola lub opcji IST: nieznana flaga CLI daje kod 64.

## 8. Wyniki integracji (syntetyczne)

`testy/integracja_kvm3v6_f5.py` to śledzona, odtwarzalna wersja 31 kontroli preflightu. Używa rzeczywistego układu V6
z `testy/dane/uklad-kvm3v6-diag-stan.json` (wyciąg sekcji `diag` i `stan_v6` z `uklad-kvm3-diag-v6-r2.json`, SHA-256
źródła zapisany w pliku) i rzeczywistych narzędzi.

**Wynik: 31/31** (`testy/regresje-1/integracja_kvm3v6_f5`, szczyt 161 MiB, 73 s). Zmiany względem 29/2:
- nakładanie: teraz odrzucane przez `stan_v6` (NARUSZENIE, „nakładają się”);
- wyzerowany stan: teraz odrzucany (NARUSZENIE, „pmm_zainicjalizowany == 0”);
- przypadki odrzucenia sprawdzają też **powód** (kod i fraza narzędzia), a nie tylko odrzucenie;
- walidacja stanu w ścieżce pozytywnej: `ZWALIDOWANE`; rozłączność potwierdzona przez narzędzie i niezależną kontrolę
  testu;
- **poprawiony model testu (nie narzędzia):** przypadki „strona dostępna z Ring 3” i „bez NX” w preflighcie zmieniały
  bity tylko w liściu. Uprawnienia efektywne się nie zmieniały (U = iloczyn, NX = suma po poziomach), więc dekoder
  słusznie widział stronę jako supervisor/NX, a odrzucał ją tylko audytor ramek. Fikstura zmienia teraz bity na całej
  ścieżce translacji.

Przebiegi nieważne i częściowe są zachowane w `testy/`:
- `integracja-1.NIEWAZNY.txt`: błąd importu fikstury;
- `integracja-2.CZESCIOWY.txt`: 29/31 — model uprawnień efektywnych;
- `akceptacja-1/-2.CZESCIOWY.txt`: błędy testu; narzędzia wtedy bez zmian;
- `mutanty-1.CZESCIOWY.txt`: kampania częściowa (§9).

## 9. Regresje i mutacje

**Testy ukierunkowane** `testy/test_akceptacja_kvm3v6.py`: **126/126** (sekcje R, D, P, Z, K; sesja adaptera z 3
punktami, rzeczywiste narzędzia, atrapa QMP).

**Regresje narzędzi dotkniętych zmianą** (`regresje.sh 1`, pod uruchamiaczem 768M/1G/swap 0):

| Test | Wynik |
|---|---|
| test_akceptacja_kvm3v6 | 121/121 w `regresje-1`; po uzupełnieniu testów **126/126** (`akceptacja-4`, ORYGINAL obu kampanii) |
| integracja_kvm3v6_f5 | 31/31 |
| test_kvm3v6 | 56/56 |
| test_kvm3v4 (format 4) | 143/143 |
| test_przygotowanie_kvm3v5 | 91/91 |
| test_epoki_kvm3p (format 3) | 99/99 |
| test_aud_r_6s5a | 99/99 |
| test_migawka_6s5a (format 1) | 45/45 |
| test_sesja_kvm3_6s5a | 57/57 |
| test_sesja_prod_6s5a | OK |

**Mutacje:** `narzedzia/brb/mutanty_kvm3v6_audr.py`: 58 mutantów, runner `mutanty_audytora_6s5a.py`, opakowanie
`testy/mutant_modulu_kvm3v6_audr.py`, test `test_akceptacja_kvm3v6.py`; drzewo niezmienione (SHA-256).

Za zabitego liczony jest wyłącznie mutant z kodem 1 testu i **co najmniej jedną behawioralną linią FAIL**. Kompilacja,
limit czasu, wyjątek i wykrycie samym hakiem wyjątku testu nie są zabiciem (`analiza.json`).

| Kampania | Stan (WYKRYTY / PRZEŻYŁ) | Uwagi |
|---|---|---|
| `mutanty-1` (częściowa) | 54 / 4 | luki testów: D1-8 (wymaganie dokładnie 80 stron magazynu przy spójnym deskryptorze 81 stron) i D1-15 (własność PMM ramki bufora); D3-20 i D3-21 wykryte **wyłącznie wyjątkiem** — nie liczone. Testy uzupełnione: D6b, D9, Z8–Z10 bez wyjątku |
| **`mutanty-2`** (końcowa) | **56 / 2**, wszystkie 56 behawioralnie | stan 26/26, akceptacja 26/28, sesja 1/1, atrybucja 2/2, manifest 1/1 |

Przeżyły D3-2 i D3-11 (usunięcie wymaganej liczby walidacji stanu i inspekcji IST z liczników końcowych). Są
**równoważne**: każda ścieżka `ocen_stan` i `ocen_audyt`, która nie zwiększa licznika, dodaje brak albo naruszenie, a
inwentarz jest wymagany dokładnie. Licznik jest więc obroną w głębi, nie jedynym mechanizmem.

Mutanty wymagane dyrektywą (wszystkie wykryte):
- usunięcie rozłączności: D1-1, D1-2;
- błędna łączna liczba ramek: D1-3, D1-4;
- brak deskryptora jako pusty przedział: D1-5, D1-6, D1-7;
- ignorowanie PMM i HHDM: D2-1, D2-2;
- pominięcie walidacji stanu w inwentarzu: D3-1;
- pominięcie punktu: D3-3, D3-4;
- duplikat lub niezgodna tożsamość: D3-6, D3-7, D3-19, D3-A1, D3-A2;
- brak lub FAIL IST: D3-9, D3-10;
- przedział stanowy poza K5→K6: D3-12, D3-13;
- brak dowodu stanu ostatniego przedziału: D3-14;
- przechwycenie jako akceptacja: D3-15;
- łańcuch nieobowiązkowy w adapterze: D3-S1.

Nie powtarzano kampanii produkcyjnych, GPU-SAFE, VirtIO ani historycznych kampanii mutacji. Nie budowano jądra.

## 10. Zgodność formatów historycznych

- Formaty 1, 3 i 4: regresje (§9) bez zmian.
- `audyty_odroczone` dla formatu 4: lista poleceń identyczna jak przed korektą (test K7).
- Profil semantyczny nie jest narzucany bez żądania (P2).
- Rozwiązane ustalenie VirtIO zachowane:
  - `g_virtio_devices` 11 904 B / 744 B = 16 wpisów;
  - `g_gpu_drivers` 3 264 B / 816 B = 4;
  - dekodowanie indeksu > 3 przetestowane (I3h);
  - struktury produkcyjne bez zmian.
- Korekta dokumentacji: §9 raportu V6-R („4 × 744 B”) jest błędna, poprawna wartość to 16 × 744 B. Historycznego raportu
  nie przepisywano.

## 11. Nowy manifest narzędzi

Manifest z drzewa roboczego (`manifest-narzedzi-drzewo-robocze.json`, **20 plików**, SHA-256 `07cd1599…`;
`manifest-inwentarz.txt`). Stary manifest `ed350678…` (19 plików) należy do bazy przygotowania V6-R i **nie został
nadpisany**.

| Status | Plik | SHA-256 (drzewo robocze) |
|---|---|---|
| NOWY | `akceptacja_kvm3v6.py` | `d5620b6b…` |
| ZMIENIONY | `atrybucja_tablic_6s5a.py` | `73800374…` |
| ZMIENIONY | `manifest_narzedzi_kvm3p.py` | `00e1c066…` |
| ZMIENIONY | `sesja_kvm3_6s5a.py` | `5145c58b…` |
| ZMIENIONY | `stan_v6_6s5a.py` | `775f39e9…` |
| bez zmian | pozostałe 15 (audytor, migawka, IST, układ, kontrakt, przygotowanie, uruchamiacze, strażnik…) | jak w `ed350678…` |

- Niezmanifestowana implementacja akceptacji nie może być użyta. `wykonaj` odmawia przed audytami, gdy w manifeście
  kontraktu brakuje `akceptacja_kvm3v6.py` albo ma ono inny skrót (Z9, Z10).
- `manifest.sprawdz` zgłasza brak narzędzia jako zależność spoza manifestu (K9).
- Audytor i walidator stanu w trybie natywnym sprawdzają narzędzia względem manifestu kontraktu
  (`migawka.sprawdz_tozsamosc`).

Hashe artefaktów diagnostycznych po korekcie i po obu kampaniach (`sha256sum -c oczekiwane.sha256`): wszystkie 7 **OK**, bez zmian.

## 12. Procedura po commicie (do wykonania przez właściciela / po akceptacji)

1. Właściciel commituje i pushuje korektę (pliki z §13) na `feature/bootloader`. Commit narzędzi będzie nowym commitem
   korekty; źródło produkcyjne pozostaje `48f0f8d…`.
2. `bash .brb-build/6s5a-kvm3-v6-aud-r/po-commicie-kontrakt-2.sh` (fail-closed):
   - HEAD == origin, gałąź, czyste drzewo śledzone;
   - `fbae5c0` jest przodkiem;
   - zmiany od `48f0f8d` wyłącznie w narzędziach, testach, dokumentacji i nakładce z `fbae5c0`; nakładka niezmieniona
     od `fbae5c0`;
   - hashe artefaktów i kanoniczny układ;
   - manifest zawiera narzędzia akceptacji;
   - **nowy** `kontrakt-2` (w katalogu AUD-R, nie w `-resume`), `przygotowanie_kvm3v5.py kontrakt` + `weryfikuj`;
   - kontrakt == polityka natywna, manifest kontraktu == narzędzia HEAD, commity rozdzielone, próba na sucho: kod 10,
     ZGODNA, ZGODNE;
   - inwentarz `tozsamosci-kontrakt-2.txt`.
3. Preflight wykonawczy fail-closed (jak w dyrektywie NATIVE): hashe, kontrakt i próba, narzędzia, granica obrazu, pula
   PT, symbole, ISO/EFI, KVM, brak QEMU i obciążeń, MemAvailable ≥ 4096 MiB, brak `.brb-build/6s5a-kvm3/sesja-v6`.
4. Jedna sesja zgodnie z §14 V6-R z `K=.brb-build/6s5a-kvm3-v6-aud-r/kontrakt-2`.
5. Po zakończeniu QEMU, pod uruchamiaczem:
   ```
   K=.brb-build/6s5a-kvm3-v6-aud-r/kontrakt-2; D=.brb-build/6s5a-kvm3-v6-resume/diag-v6
   timeout 7300 python3 -I narzedzia/brb/uruchom_obciazenie.py --id kvm-3-v6-akceptacja --katalog .brb-build/6s5a-kvm3/obciazenia \
     --memory-high 768M --memory-max 1G --swap-max 0 --limit 7200 -- \
     python3 -I narzedzia/brb/akceptacja_kvm3v6.py wykonaj --katalog .brb-build/6s5a-kvm3/sesja-v6/kvm-3-v6 \
       --kontrakt $K/zatwierdzone/kontrakt-kvm-3-v6.json --elf $D/diag-src/system_operacyjny.bin \
       --stripped $D/iso/jadro-diag-kvm3.stripped --iso $D/iso/BursztynOS-BRB-kvm3-diag-v6.iso \
       --efi .brb-build/uefi/brb-x64.efi --uklad $D/uklad-kvm3-diag-v6-r2.json
   ```
   Wymagany kod 0 i `AKCEPTACJA-NATYWNA` w `akceptacja/decyzja.json`. Każdy inny wynik blokuje akceptację natywną.
   Analizy dodatkowe (wolumen zdarzeń, 4 + k, wydajność) są osobne i nie zastępują decyzji.

## 13. Inwentarz zmienionych plików (bez commitu)

| Plik | Stan |
|---|---|
| `narzedzia/brb/stan_v6_6s5a.py` | zmieniony (D1, D2) |
| `narzedzia/brb/akceptacja_kvm3v6.py` | nowy (D3) |
| `narzedzia/brb/sesja_kvm3_6s5a.py` | zmieniony (D3: `audyty_odroczone`) |
| `narzedzia/brb/atrybucja_tablic_6s5a.py` | zmieniony (D3: tożsamość wyniku) |
| `narzedzia/brb/manifest_narzedzi_kvm3p.py` | zmieniony (punkt wejścia) |
| `narzedzia/brb/mutanty_kvm3v6_audr.py` | nowy (definicje i analiza kampanii; poza manifestem sesji) |
| `testy/fikstura_kvm3v6.py` | nowy (fikstura formatu 5 z rzeczywistym układem V6) |
| `testy/dane/uklad-kvm3v6-diag-stan.json` | nowy (wyciąg układu V6) |
| `testy/integracja_kvm3v6_f5.py` | nowy (31 kontroli) |
| `testy/test_akceptacja_kvm3v6.py` | nowy (D1, D2, D3) |
| `testy/mutant_modulu_kvm3v6_audr.py` | nowy (opakowanie kampanii) |
| `docs/brb/faza-6-s-5a-kvm3-v6-aud-r.md` | nowy (ten raport) |
| `docs/brb/faza-6-s-5a-akceptacja-natywna-kvm3-v6.md` | nieśledzony raport BLOCKED — zachowany bez zmian |
| `.brb-build/6s5a-kvm3-v6-aud-r/` | dowody (nieśledzone): baza, przebiegi testów, regresje, mutacje, manifest, skrypt `po-commicie-kontrakt-2.sh` |

Bez zmian: źródła produkcyjne, nakładka R6 (`narzedzia/fixtures/diag6s5a_r6/`), artefakty, limity pamięci,
`kontrakt-1`, `tozsamosci-v6.txt`, dowody NATIVE i V6-R.

## 14. Ograniczenia i blokery

- Wszystkie wyniki tej fazy są **syntetyczne lub hostowe**. Natywny PASS wymaga jednej sesji i decyzji §12.
- Fikstura nie modeluje IST, więc pozytywna decyzja na danych testowych wymaga testowego modelu IST. Natywnie IST musi
  przejść w rzeczywistym audycie.
- Adresy symboli `stan_v6` są w fiksturze przeniesione; rozmiary i pola są rzeczywiste.
- Walidacja pamięci nie dowodzi braku zapisów DMA po zwolnieniu. Standard VGA nie waliduje GPU modeset ani resetu
  (GPU-SAFE natywnie poza zakresem).
- Klasyfikacja „strona bufora wolna w PMM” pozostaje NIEKOMPLETNE (zgodność z testami V6). Blokuje akceptację tak samo
  jak NARUSZENIE.
- Inwentarz `audyty_odroczone` adaptera zawsze używa polityki natywnej. Kontrakt innego kształtu jest odrzucany przez
  `wykonaj`. Przyszłe sesje awaryjne będą wymagały własnej polityki.
- Blokery: brak technicznych. Wymagana akceptacja właściciela, commit i push, po nich §12.

Fazy 6-S.5a i ZT-12 nie są zamykane. Faza 6-S.5b, SMP i IOMMU nie są implementowane.

**Prośba do właściciela:** akceptacja korekty D1–D3. Po akceptacji: commit, push i procedura §12. Jedna autoryzowana
sesja pozostaje niezużyta.
