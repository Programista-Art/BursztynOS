# Faza 6-S.5a-KVM3-P — ograniczone przechwytywanie zdarzeń diagnostycznych i końcowa korekta preflight (diag v3)

Status: **PRZYGOTOWANE — OCZEKUJE NA AKCEPTACJĘ WŁAŚCICIELA.** QEMU/KVM/TCG nie były uruchamiane. Faza 6-S.5a i ZT-12
pozostają otwarte. Raport preflight BLOCKED (`docs/brb/faza-6-s-5a-akceptacja-natywna-kvm3.md`) oraz wszystkie artefakty
diag v1/v2 zachowane bez zmian.

Zasady: CLAIM IS NOT PROOF · CHECKPOINT COMPLETION IS NOT SNAPSHOT PERSISTENCE · INTENTIONALLY UNOBSERVED IS NOT
VERIFIED · MISSING EVIDENCE IS NOT ZERO · INCOMPLETE IS NOT PASS · PRESERVE EVIDENCE.

## 1. Stan bazowy

| Element | Wartość |
|---|---|
| Gałąź | `feature/bootloader` |
| HEAD (narzędzia) | `b7f65e2132fc86f895c1960e3640464971d0256b` |
| Źródło produkcyjne IST (źródło budowy v3) | `63c3f30549e1c7fc147a288201c1f537ae2bdfaa` |
| Kod produkcyjny HEAD vs 63c3f30 | identyczny (`git diff 63c3f30 HEAD -- jadro sterowniki rozruch programy bsf biblioteki Makefile` puste; brak zmian w drzewie roboczym tych katalogów) |
| ELF produkcyjny IST | `dff9e44f…af95` — bez zmian |
| Katalog dowodów | `.brb-build/6s5a-kvm3-p/` |
| Wybrany wariant | rozszerzony wariant 1 (epoki per punkt kontrolny); wariant 2 (deduplikacja) nieautoryzowany; wariant 3 odrzucony; diag v2 nie był wykonywany |

## 2. Architektura

### 2.1 Bufor epok (gość, wyłącznie `BURSZTYN_DIAG_6S5A_R3`)

Nagłówek `narzedzia/fixtures/diag6s5a_r3/diag6s5ar3_epoki.h`, łatka `zastosuj_latke_r3.py` (stosowana tylko na izolowanej
kopii źródeł). Pojemność stała **8192 rekordy × 40 B**, bufor w `.bss` (`g_diag6s5ar_bufor`, 327 872 B); brak alokacji
dynamicznej i brak nadpisywania cyklicznego — po zapełnieniu rekordy są **odrzucane i liczone**.

Metadane epoki (przesunięcia potwierdzone DWARF w ELF v3, identyczne z fiksturą):

| Pole | Off | Znaczenie |
|---|---|---|
| magia / wersja / pojemnosc | 0 / 8 / 12 | `0x5A445233504F4B45`, 3, 8192 |
| epoka | 16 | numer epoki; epoka kończąca się w punkcie *i* ma numer *i* |
| punkt_poczatku / punkt_konca | 24 / 32 | tożsamość punktów granicznych (`~0` = brak) |
| sekwencja | 40 | **globalny, monotoniczny** licznik zdarzeń (nie resetowany między epokami) |
| baza_sekwencji | 48 | wartość `sekwencja` w chwili otwarcia epoki |
| zapisane / odrzucone | 56 / 64 | rekordy zapisane / odrzucone w bieżącej epoce |
| odrzucone_lacznie, epoki_przepelnione, maska_przepelnionych | 72 / 80 / 88 | **historia przepełnień** — nigdy nie zerowana |
| nieobserwowane | 96 | operacje w trybie TYLKO_STAN (liczone, nie rejestrowane) |
| stan / tryb / uzbrojony | 104 / 108 / 112 | OTWARTA=1 / ZAMKNIETA=2; PELNY=1 / TYLKO_STAN=2 |
| punkt_nazwa[64] | 128 | nazwa punktu zamykającego (NUL-dopełniona) |
| zdarzenia | 192 | rekordy: numer (globalny), pa, zrodlo, cr3, rodzaj, poziom |

### 2.2 Semantyka zdarzeń PMM/VMM (bez tłumienia)

| Rodzaj | Znaczenie |
|---|---|
| 1 / 5 | udany przydział ramki PMM (pojedynczej / ciągłej) |
| 7 | **nieudany** przydział (żądanie bez wyniku; `pa`=0, nie jest przydziałem) |
| 3 | VMM: przydział ramki jako tablicy stron (rekord PMM 1 zachowany osobno) |
| 4 | VMM: zwolnienie ramki tablicy (rekord PMM 2/8 zachowany osobno) |
| 2 → 8 | **żądanie** zwolnienia PMM, a następnie **zaobserwowany wynik** (poziom 1 = zwolniona, 0 = niezwolniona: strażnik / podwójne zwolnienie) — w jednej sekcji IF=0 |
| 6 → 9 | żądanie zwolnienia ciągłego; wynik = liczba faktycznie zwolnionych ramek (≤ żądanych) |

Żądanie zwolnienia nie jest dowodem zwolnienia: narzędzie offline wymaga pary 2→8 / 6→9 z tym samym `pa`; samotne
żądanie, samotny wynik, inny adres lub wynik ciągły większy niż żądanie → NIEKOMPLETNA. Pole `cr3` = aktywny CR3 w chwili
operacji (kontekst wykonania), **nie** przynależność do korzenia ani pochodzenie przydziału — narzędzie zapisuje to jawnie
(`uwaga_cr3`); przynależność do korzenia i pochodzenie ustala wyłącznie analiza migawek + atrybucja.

### 2.3 Punkty kontrolne (12, unikalne i uporządkowane w kontrakcie)

| # | Punkt | Nowy | Tryb epoki kończącej się w punkcie |
|---|---|---|---|
| 0 | K0-baza | | PELNY (od uzbrojenia) |
| 1 | K1-A-B-zywe | | PELNY |
| 2 | K2-po-zakonczeniu-A | | PELNY |
| 3 | K2b-po-zakonczeniu-B | **tak** (margines bufora) | PELNY |
| 4 | K3-po-F1 | | PELNY |
| 5 | K4-F2-stan-terminalny | | PELNY |
| 6 | T1-po-klonach-odniesienia | **tak** | PELNY |
| 7 | T2-po-aktywacji-k0 | **tak** | PELNY |
| 8 | T3-po-aktywacji-k1 | **tak** | PELNY |
| 9 | T4-po-aktywacji-k2 | **tak** | PELNY |
| 10 | K5-po-aktywacjach-regionow | | PELNY (ostatni punkt atrybucji; sprzątanie ramek kodu k=2 w T4→K5) |
| 11 | K6-koniec | | **TYLKO_STAN** (wydajność + obciążenie) |

K0–K6 zachowane bez zmian; T1–T4 są wąskimi punktami atrybucji wokół klonów odniesienia i aktywacji k=0/1/2, a T4→K5
obejmuje sprzątanie.

## 3. Kontrakt epok i śledzenia

### 3.1 Gość

`punkt(nazwa, tryb_nastepnej)`: (1) `diag6s5ar3_zamknij_epoke(n, nazwa)` — zapis nazwy, `punkt_konca=n`, `stan=ZAMKNIETA`
(IF=0); (2) linia `OKNO ms=4000` i okno audytu (host przechwytuje migawkę); (3) **po** oknie
`diag6s5ar3_otworz_epoke(n, tryb)` — `epoka+1`, `punkt_poczatku=n`, `baza_sekwencji=sekwencja`, wyzerowanie liczników
lokalnych (nie historycznych), ustawienie trybu. Gość nie dowiaduje się, czy host utrwalił migawkę —
**zakończenie punktu nie jest utrwaleniem migawki**; nie wprowadzono nowego protokołu gość–host.

### 3.2 Host (offline, `atrybucja_tablic_6s5a.historia_epok`)

Dla pary migawek (punkt *a*, punkt *b*) historia jest **KOMPLETNA** wyłącznie gdy:
- oba surowe bufory obecne, o długości z układu, z tym samym układem bufora; magia/wersja/pojemność zgodne; uzbrojony;
- każda epoka ZAMKNIETA, `epoka == punkt_konca == numer_punktu` migawki, nazwa poprawna (NUL-dopełniona) i równa punktowi,
  `punkt_poczatku` = poprzedni punkt (BRAK dla epoki 0);
- liczniki w zakresie (< 2^62), `zapisane ≤ pojemność`, `sekwencja − baza == zapisane + odrzucone` (PELNY);
- `nb == na + 1` (brak pominiętych migawek), `epoka_b == epoka_a + 1`, `baza_b == sekwencja_a` (żadne zdarzenie nie
  zginęło między zamknięciem a otwarciem; brak resetu);
- historia przepełnień spójna: `odrzucone_lacznie`, `epoki_przepelnione`, `maska` rosną dokładnie o przepełnienie epoki *b*;
- `odrzucone_b == 0` (przepełnienie = NIEKOMPLETNA; późniejsza poprawna epoka **nie** naprawia wcześniejszej);
- tryb zgodny z planem kontraktu v2; brak powrotu TYLKO_STAN → PELNY;
- rekordy: numer = `baza + i + 1`, znany rodzaj, reguły poziomu, wyrównanie 4 KiB (poza 7), pary 2→8 / 6→9.

Status **CELOWO_NIEZBIERANA**: epoka *b* w trybie TYLKO_STAN zgodnie z planem — zero rekordów, `sekwencja` niezmieniona,
`nieobserwowane` zapisane jako liczba. Brak migawki, nieudana publikacja, brak epoki, duplikat → **NIEKOMPLETNA**;
historii nie rekonstruuje się z późniejszych migawek.

### 3.3 Werdykty atrybucji

| Werdykt | Kod CLI | Warunek |
|---|---|---|
| WYJASNIONE | 0 | historia KOMPLETNA i wszystkie zmiany wyjaśnione |
| NIEWYJASNIONE | 1 | jakakolwiek zmiana niewyjaśniona |
| NIEKOMPLETNE | 2 | brak dowodu (w tym historia NIEKOMPLETNA) |
| **WYJASNIONE-STANOWO** | **4** | przedział CELOWO_NIEZBIERANY; zmiany wyjaśnione wyłącznie stanem (tablica/liść), **bez** twierdzeń o pochodzeniu i kolejności operacji |

### 3.4 Przedział wydajności i obciążenia (K5 → K6)

**Pochodzenie (provenance) przydziałów i zwolnień w przedziale K5→K6 jest celowo niedostępne.** Po K5 gość przechodzi
w tryb TYLKO_STAN: brak rekordów per operacja podczas pomiarów wydajności i obciążenia (1032 cykle klonowania, 64 klony,
X). K6 nadal przechwytuje **pełny stan** pamięci i wszystkie niezmienniki migawki/audytu są weryfikowane; atrybucja tego
przedziału może dać co najwyżej WYJASNIONE-STANOWO (kod 4, nigdy 0). Ramka, której nie wyjaśnia stan (nie-tablica,
nie-liść), pozostaje NIEWYJASNIONA — stan nie zastępuje historii (test P2b).

## 4. Szacunki per epoka (model konserwatywny)

Model: T=190 tablic na klon (KVM-2: 176, +8 % zapasu), L=16, współczynnik ×1,5; utworzenie procesu ≈ 595 zdarzeń,
zniszczenie ≈ 984 (z parami żądanie+wynik).

| Epoka (koniec w punkcie) | Szacunek | Wykorzystanie 8192 |
|---|---|---|
| uzbrojenie → K0 | ≈ 1148 | 14 % |
| K0 → K1 | ≈ 4184 | 51 % |
| K1 → K2 | ≈ 1506 | 18 % |
| K2 → K2b | ≈ 1476 | 18 % |
| K2b → K3 | ≈ 4767 | **58 %** (maksimum) |
| K3 → K4 | ≈ 3453 | 42 % |
| K4 → T1 | ≈ 4275 | 52 % |
| T1 → T2 | ≈ 515 | 6 % |
| T2 → T3 | ≈ 1949 | 24 % |
| T3 → T4 | ≈ 3395 | 41 % |
| T4 → K5 | ≈ 2820 | 34 % |
| K5 → K6 | TYLKO_STAN | 0 rekordów |

Bez K2b przedział K2→K3 wyniósłby ≈ 6243 (76 %) — stąd dodatkowy punkt. Dla porównania v2 (jeden bufor): 10 374 przed K5
i 726 528 łącznie — przepełnienie pewne (raport BLOCKED §3). Szacunki są **modelem, nie pomiarem**; jeśli rzeczywistość
je przekroczy, narzędzie zgłosi PRZEPELNIENIE → NIEKOMPLETNE (fail-closed), nie fałszywą kompletność.

## 5. Czas przechwytywania i narzut

- Pauza punktu w KVM-2: 1,5–2,3 s; okno gościa 4 s; sesja KVM-2 (7 punktów): 115,2 s.
- v3: 12 punktów (+5); górna granica ≈ 14 s na dodatkowy punkt (okno + przechwycenie + zapis migawki) ⇒ łącznie
  **≈ 195–243 s** wobec wewnętrznego budżetu **300 s** (bez zmian). Zewnętrzny `timeout 420` / `--limit 400` nie jest
  zgodą na wydłużenie budżetu — przekroczenie 300 s kończy sesję jako BUDZET-WYCZERPANY z kodem 2.
- Bufor epok w migawce: +327 872 B na migawkę (12 migawek ≈ 3,9 MB).
- Narzut w gościu: w PELNY jeden zapis 40 B + liczniki w sekcji IF=0; w TYLKO_STAN jedna inkrementacja licznika.

## 6. Nadzór sesji i kod wyjścia

- `kod_wyjscia(w)`: **0 wyłącznie** gdy: brak zabicia przez budżet, rozruch SUKCES, test SUKCES, przechwycenie KOMPLETNE,
  ISO NIEZMIENIONE; w przeciwnym razie **2** (status NIEKOMPLETNA z listą powodów). 0 oznacza „przechwycenie kompletne”,
  **nie** akceptację. Poprzedni błąd (kod 0 przy BUDZET-WYCZERPANY) usunięty; `main` zwraca `w['kod_wyjscia']`;
  kontrola na sucho = kod 10; odmowa tożsamości/kontraktu = kod 4.
- `rozliczenie.okna_zdarzen`: dla każdej pary kolejnych punktów NIEKOMPLETNE (brak/nieudana migawka po którejkolwiek
  stronie), CELOWO-NIEZBIERANE (plan TYLKO_STAN) albo DO-AUDYTU-OFFLINE.
- Adapter `kvm3-2` odrzuca kontrakt v1 i kontrakt v2 z niezgodnym manifestem narzędzi przed czymkolwiek innym.

## 7. Tożsamość narzędzi

- `manifest_narzedzi_kvm3p.py`: domknięcie przechodnie (importy AST + literały skryptów podprocesów) od
  `sesja_kvm3_6s5a.py`, `migawka_6s5a.py`, `atrybucja_tablic_6s5a.py`, `audyt_offline_6s5a.py` itd. — **16 plików**
  (lista ze skrótami: `.brb-build/6s5a-kvm3-p/tozsamosci-v3.txt`).
- Kontrakt v2 (`wersja_kontraktu: 2`): `commit` = źródło budowy (63c3f30), **oddzielne** `narzedzia_commit` (b7f65e2),
  `narzedzia` (manifest) i `sledzenie` (plan per punkt).
- Wykonanie używa zweryfikowanych wersji: adapter sprawdza manifest na dysku **przed i po** leniwych importach oraz każdy
  załadowany moduł z `narzedzia/brb` (spoza manifestu lub z innym skrótem → kod 4); kopiuje moduły manifestu do
  `KATALOG_SESJI/kopia-narzedzi/`. Migawka zapisuje skrót manifestu i commit narzędzi; audyt offline porównuje je z
  kontraktem i ponownie weryfikuje swoje własne narzędzia.
- Kontrakt generowany dopiero po ustaleniu v3 i narzędzi; kontrakt próby na sucho jest osobnym plikiem (różni się tylko
  `sesja`); stary kontrakt próby (`.brb-build/6s5a-aud-r/proba-na-sucho/`) nie jest używany.

## 8. Testy i mutacje

Wszystkie pod `uruchom_obciazenie.py` (768M / 1G / swap 0), deterministycznie, bez QEMU (QMP tylko atrapy).

| Zestaw | Wynik | Dowód |
|---|---|---|
| `testy/test_epoki_kvm3p.py` (nowy) | **ok=99 fail=0** (4,7 s, 81 MiB) | `obciazenia/kvm3p-test-epoki-3.*` |
| `test_aud_r_6s5a.py` (regresja) | ok=99 fail=0 | `obciazenia/kvm3p-reg-aud-r-1.*` |
| `test_sesja_kvm3_6s5a.py` (regresja) | ok=57 fail=0 | `obciazenia/kvm3p-reg-sesja-1.*` |
| `test_migawka_6s5a.py` (regresja) | ok=45 fail=0 | `obciazenia/kvm3p-reg-mig-1.*` |

Pokrycie wymagań dyrektywy (identyfikatory testów): epoki kolejne E1; > 8192 rekordów łącznie E2; ciągłość sekwencji
E1b/E9/E12; pojemność−1 / pełny / +1 E3; historia przepełnień E4–E4d; brak migawki E5/S1b; nieudana publikacja S1; brak
epoki E7; duplikat E8; zła baza E9; reset E10/E17b; licznik E11–E11c; przejście TYLKO_STAN E13–E13g; odrzucenie
kompletności dla przedziałów nieśledzonych E13/P2/P2b; semantyka PMM/VMM E15; interpretacja zwolnień E16; uszkodzone
nagłówki/rekordy/brak bufora E17–E19c; przebiegi końcowe przez migawkę v3 P1–P4; timeout i kod wyjścia S2–S4; kontrakt v1 /
zły manifest w adapterze S5/S7; tożsamość modułów N1–N8.

Mutacje (`narzedzia/brb/mutanty_kvm3p.py`, opakowanie `testy/mutant_modulu_kvm3p.py`), seria 2 (końcowa):

| Kampania | Moduł | Wynik |
|---|---|---|
| epoki | atrybucja_tablic_6s5a.py | 34/35 wykryte; AE2 przeżył — **równoważny** (patrz niżej) |
| sesja-p | sesja_kvm3_6s5a.py | 12/12 |
| narzedzia | manifest_narzedzi_kvm3p.py | 6/6 |
| kontrakt-v2 | migawka_6s5a.py | 11/11 |
| generator | kontrakt_kvm3_6s5a.py | 1/1 |

Łącznie **64/65 wykrytych, 0 niepoliczonych, 0 błędów infrastruktury**; oryginał przechodzi w każdej kampanii.
- **AE2 (równoważny):** usuwa kontrolę `epoka_b == epoka_a + 1`. Wynika ona z dwóch innych kontroli: per migawka
  `epoka == punkt_konca == numer_punktu` oraz w parze `nb == na + 1`. Kontrola pozostaje jako obrona w głąb.
- Seria 1 (zachowana: `mutanty-1-*`) ujawniła trzy przeżywające, usunięte przed serią 2: AE21 (przypadek testu bez
  poprzedzającego żądania był wykrywany inną kontrolą), NM2 (brak bezpośredniego testu literałów skryptów — dodano N1b),
  KG1 — **fałszywy przeżywający z przyczyn infrastrukturalnych**: `fikstura_kvm3.py` wstawia repozytoryjne `narzedzia/brb`
  na początek `sys.path`, więc moduł importowany po fiksturze pochodził z repozytorium zamiast zmutowanej kopii. Test
  importuje teraz wszystkie badane moduły przed fiksturą i kończy się kodem 3 (BLAD-INFRASTRUKTURY), jeśli którykolwiek
  pochodzi spoza katalogu modułów. Wcześniejsze zestawy (AUD-R, sesja, migawka) sprawdzone: mutowane moduły importują
  przed fiksturą — ich kampanie nie były tym dotknięte.

## 9. Budowa diag v3

Źródło: `git archive 63c3f30` (bez docs) + nakładki `diag6s5a` i `diag6s5a_r3` (nakładka v2 `diag6s5a_r` **nie** jest
stosowana), łatka tylko w kopii. GCC 13, `-j1`, `-DBURSZTYN_DIAG_SHM_6S4=1 -DBURSZTYN_DIAG_6S5A=1
-DBURSZTYN_DIAG_6S5A_R3=1`; budowa 178 s, szczyt 385 MiB. Ostrzeżenia kompilatora: 29 = 29 w v2 (identyczny zbiór,
wszystkie w kodzie istniejącym).

| Artefakt | SHA-256 | Rozmiar |
|---|---|---|
| ELF `diag-v3/diag-src/system_operacyjny.bin` | `8badc32d280f3c6377b75f7ab5dd6f3007483022ffd6c33040ad9fa8f9aa6155` | 14 668 976 B |
| stripped `diag-v3/iso/jadro-diag-kvm3.stripped` | `990e6e0174a3622b0a4b59ce290a57a84214dbda68ecad254d45eb1d1c8a578a` | 9 214 064 B |
| ISO `diag-v3/iso/BursztynOS-BRB-kvm3-diag-v3.iso` | `3428a9ed1d360658c7efa052ec00d3ca36ed4cd5e26a0f212b8a887ad392aa2a` | 41 510 912 B |
| EFI `.brb-build/uefi/brb-x64.efi` | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` | bez zmian |
| układ `uklad-kvm3-diag-v3.json` (plik) | `52d655bc…93b0`; `uklad_sha256` = `3023aa167a472e113a7c77d4eb638ada0fa0440174995bff0f989ff161e7bfb7`; braki [] | |
| manifest instrumentacji `diag-pliki-instrumentacji.sha256` | `9d749d779894ba0d1ba69fc2efa563d88978e963a2c7cf1d880dcc35f7fbddb4` | |
| manifest narzędzi `kontrakt/manifest-narzedzi.json` | `50550dd89c87fbef8567f689fefd59af19e94797b30cd8769d989f6c77635cb5` | 16 plików |
| kontrakt `kontrakt/kontrakt-kvm-3.json` | `fa5dadaea8662d5387cf5f4e5c848703cf5cf3febf2d989009842b41941c03cd` | |
| kontrakt próby `kontrakt/kontrakt-proba-na-sucho-v3.json` | `8d15457699b34b7f2d78cb6793eaa4bc18cf544d0a9b8eeb6a54454648c2e09b` | |
| OVMF CODE / VARS | `874f15a7…8aa7` / `5d2ac383…5e1d` (pakiet 2025.11-3ubuntu7.3) | |
| QEMU | `qemu-system-x86 1:10.2.1+ds-1ubuntu3.3` | |

Weryfikacja (`diag-v3/weryfikacja.sh` pod uruchamiaczem): układ rc=0 (przesunięcia bufora = fikstura co do bajtu,
format 3, pojemność 8192); **W^X** 124 sprawdzenia, 0 błędów; **R1B** PASS=201 FAIL=0, skan instrukcji 0; **audyt stosu**
SUKCES — największa ramka 5536 B < 6144 B, lista ostrzeżeń > 3072 B identyczna z v2 (39), nowe funkcje rejestratora
≤ 128 B. Symbole `diag6s5ar3_uzbroj/_zamknij_epoke/_otworz_epoke`, `g_diag6s5ar_bufor` obecne; wszystkie 12 nazw punktów
w ELF. Próba na sucho adaptera z kontraktem próby: **kod 10**, tożsamość ZGODNA, narzędzia ZGODNE z manifestem kontraktu,
QEMU nie uruchomione. Artefakty v2 (ELF `28af62f9…`, ISO `28516e68…`) nienaruszone; ELF IST `dff9e44f…` nienaruszony.

## 10. Dokładna procedura uruchomienia KVM-3 (v3) — NIE URUCHOMIONO

Warunki wstępne (wszystkie muszą być spełnione; inaczej nie uruchamiać):
1. Pisemna akceptacja właściciela tego raportu i autoryzacja jednej sesji.
2. **`MemAvailable ≥ 4096 MiB`** (wymóg trybu `--qemu`, Faza 6-R). Stan w chwili raportu: **≈ 3090–3200 MiB — za mało**;
   uruchamiacz odmówi na kontroli wstępnej. Właściciel musi zwolnić pamięć (zamknięcie aplikacji); zabronione: czyszczenie
   globalnej pamięci podręcznej, wyłączanie oomd/swap, podnoszenie limitów.
3. Brak innego obciążenia uruchamiacza (blokada: kod 5); brak działającego QEMU.
4. Drzewo bez zmian względem manifestu (każda zmiana któregokolwiek z 16 plików → adapter odmówi, kod 4). Jeśli właściciel
   zatwierdzi narzędzia commitem przed sesją, należy ponownie wygenerować oba kontrakty z nowym `--narzedzia-commit`
   (skróty plików bez zmian, ale pole commit musi być prawdziwe).
5. Katalog sesji `.brb-build/6s5a-kvm3/sesja-v3` **nie istnieje**.

Kontrola tożsamości bezpośrednio przed startem:

```
cd /home/programista-art/Pulpit/Bursztyn/BursztynOS
sha256sum -c <(grep -E '  (\.brb-build|/usr)' .brb-build/6s5a-kvm3-p/tozsamosci-v3.txt)
grep MemAvailable /proc/meminfo
```

Start (jedna sesja; zewnętrzny timeout to tylko bezpiecznik — budżet wewnętrzny 300 s):

```
D=.brb-build/6s5a-kvm3-p/diag-v3
timeout 420 python3 -I narzedzia/brb/uruchom_obciazenie.py --id kvm-3-v3 --katalog .brb-build/6s5a-kvm3/obciazenia \
  --qemu --memory-high 2816M --memory-max 3G --swap-max 256M --cpu-quota 300% --limit 400 -- \
  python3 -I narzedzia/brb/sesja_kvm3_6s5a.py \
    --kontrakt .brb-build/6s5a-kvm3-p/kontrakt/kontrakt-kvm-3.json \
    --iso $D/iso/BursztynOS-BRB-kvm3-diag-v3.iso --elf $D/diag-src/system_operacyjny.bin \
    --stripped $D/iso/jadro-diag-kvm3.stripped --efi .brb-build/uefi/brb-x64.efi \
    --uklad $D/uklad-kvm3-diag-v3.json --katalog .brb-build/6s5a-kvm3/sesja-v3 --wykonaj-kvm3
echo kod=$?
```

Interpretacja: kod 0 = przechwycenie kompletne (nie akceptacja); 2 = NIEKOMPLETNA (np. budżet, brak punktu, ISO zmienione);
4 = odmowa tożsamości; 5 = blokada uruchamiacza. Następnie offline, dla każdej pary kolejnych migawek
`migawka-NN` (12 migawek → 11 par):

```
python3 -I narzedzia/brb/atrybucja_tablic_6s5a.py PRZED PO --tryb natywny \
  --kontrakt .brb-build/6s5a-kvm3-p/kontrakt/kontrakt-kvm-3.json --punkt-przed P_A --punkt-po P_B --wyjscie atrybucja-NN.json
```

Oczekiwane: pary K0…K5 → WYJASNIONE (0) z historią KOMPLETNA; para K5→K6 → co najwyżej WYJASNIONE-STANOWO (4). Każde
NIEKOMPLETNE/NIEWYJASNIONE blokuje akceptację; nie powtarzać sesji bez osobnej decyzji właściciela.

## 11. Inwentarz zmienionych plików (bez commitu)

| Plik | Zmiana |
|---|---|
| `narzedzia/fixtures/diag6s5a_r3/diag6s5ar3_epoki.h` | nowy — bufor epok (diagnostyczny) |
| `narzedzia/fixtures/diag6s5a_r3/zastosuj_latke_r3.py` | nowy — łatka v3 na kopii źródeł |
| `narzedzia/brb/atrybucja_tablic_6s5a.py` | historia epok v3, WYJASNIONE-STANOWO (kod 4), semantyka zwolnień; formaty v1/v2 zachowane |
| `narzedzia/brb/migawka_6s5a.py` | kontrakt v2 (narzędzia, plan śledzenia), tożsamość narzędzi w audycie |
| `narzedzia/brb/sesja_kvm3_6s5a.py` | adapter kvm3-2: kod wyjścia, okna zdarzeń, odmowa v1, weryfikacja i kopia narzędzi |
| `narzedzia/brb/kontrakt_kvm3_6s5a.py` | `--narzedzia-commit`, `--sledzenie`; v3 wymaga kontraktu v2 |
| `narzedzia/brb/uklad_jadra_kvm3.py` | rozpoznanie formatu diag 3 (układ v2 bez zmian: `de905402…`) |
| `narzedzia/brb/manifest_narzedzi_kvm3p.py` | nowy — manifest narzędzi hosta |
| `narzedzia/brb/mutanty_kvm3p.py` | nowy — definicje kampanii |
| `testy/fikstura_kvm3.py` | model gościa `EpokiGoscia`, układ diag v3, kontrakt v2 |
| `testy/test_epoki_kvm3p.py`, `testy/mutant_modulu_kvm3p.py` | nowe |
| `docs/brb/faza-6-s-5a-kvm3-przygotowanie-v3.md` | ten raport |

Kod produkcyjny jądra, PMM, polityki VMM, SHM, IST, linker, konsola BRB, Tarcza, PZB, instalator, aktualizacje — **bez
zmian**. Audytor HHDM (`audyt_tablic.py`) bez zmian.

## 12. Ograniczenia

1. v3 nie był wykonany; poprawność łatki jądra potwierdzają: budowa, W^X, R1B, audyt stosu, układ DWARF i model w Pythonie
   (`EpokiGoscia`) — nie wykonanie. Pierwsza sesja jest zarazem pierwszym testem rejestratora w gościu.
2. Szacunki per epoka i czas sesji są modelem; przepełnienie zostanie wykryte (NIEKOMPLETNE), nie ukryte.
3. Pochodzenie w przedziale K5→K6 celowo niedostępne (§3.4); K6 weryfikuje tylko stan.
4. `cr3` w rekordzie = kontekst wykonania, nie przynależność ani pochodzenie.
5. Maska przepełnień nasyca się na bicie 63 (epoki ≥ 63); przy 12 punktach bez znaczenia, liczniki pozostają dokładne.
6. `narzedzia_commit` = b7f65e2, a narzędzia są w drzewie roboczym (niezatwierdzone); wiążąca jest tożsamość skrótów
   manifestu (§10 pkt 4).
7. `MemAvailable` hosta poniżej progu 4096 MiB w chwili raportu (§10 pkt 2).
8. AE2 — mutant równoważny (§8).

## 13. Prośba o akceptację

Proszę właściciela o: (a) akceptację architektury epok, planu śledzenia (PELNY ×11 + TYLKO_STAN) i jawnej niedostępności
pochodzenia w przedziale wydajności/obciążenia; (b) akceptację tożsamości v3 i kontraktu `kontrakt-kvm-3.json`;
(c) osobną autoryzację jednej sesji KVM-3 wg §10 po spełnieniu warunku `MemAvailable ≥ 4096 MiB`. Do tego czasu nic nie
jest uruchamiane.
