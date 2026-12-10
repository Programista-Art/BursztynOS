# Faza 6-S.5a-KVM3 — niezależna natywna akceptacja diagnostyczna

Data: 2026-12-10. Autoryzacja właściciela: **jedna** kontrolowana sesja diagnostyczna KVM-3, pod warunkiem
pozytywnego preflightu. Dowody: `.brb-build/6s5a-kvm3/preflight/` (nowy katalog). Dowody `6s5a-nat/`, `6s5a-ist/`,
`6s5a-aud/`, `6s5a-aud-r/` są nienaruszone. Werdykty KVM-1 (BLOCKED) i KVM-2 (wg `faza-6-s-5a-akceptacja-natywna-kvm2.md`)
pozostają bez zmian.

## 0. Werdykt

**BLOCKED przed QEMU (preflight A).** Bufor zdarzeń diagnostycznych (8192 rekordy, uzbrajany przed K0) z pewnością
przepełni się **w oknie K4→K5**, czyli dokładnie tam, gdzie zachodzi aktywacja regionów: model 4 + k i dwie
niewyjaśnione tablice. Atrybucja pochodzenia tych tablic, główny cel instrumentacji, wyszłaby z sesji jako
NIEKOMPLETNE. Ponieważ autoryzacja obejmuje jedną sesję, nie uruchomiłem jej. Środowisko też nie spełniało
warunków: MemAvailable wynosiło 2812–3226 MiB, przy wymaganych ≥ 4096 MiB.

| Pozycja | Status |
|---|---|
| Linia bazowa / źródła produkcyjne | **PASS** (§1) |
| Tożsamości artefaktów | **PASS** (§2) |
| Preflight A — bufor zdarzeń | **BLOCKED** (§3) |
| Preflight B — IRQ | uzgodnione: **11** kandydatów (erratum AUD-R); **UNKNOWN** pozostaje (§4) |
| Preflight C — nadzór sesji | PASS z dwiema lukami proceduralnymi do domknięcia przed startem (§5) |
| Kontrakt tożsamości `kvm-3` | **NOT RUN** (niewygenerowany: artefakt może się zmienić po korekcie) |
| Sesja KVM-3 (QEMU) | **NOT RUN** — QEMU nie uruchomione, autoryzacja niewykorzystana |
| Punkty K0–K6, migawki, audyty offline | **NOT RUN** |
| IST natywnie, SHM / F1 / F2, W10, atrybucja, wydajność | **NOT RUN** |
| 6-S.5a / ZT-12 | **NIEZAMKNIĘTE** |

## 1. Linia bazowa

- Gałąź `feature/bootloader`, HEAD `b7f65e2132fc86f895c1960e3640464971d0256b` (commit właściciela
  „feat(brb,audyt): … (6-S.5a-AUD-R)”) zsynchronizowany z `origin/feature/bootloader`; drzewo robocze czyste.
- `git diff 63c3f30 b7f65e2`: tylko `narzedzia/` (16), `testy/` (10), `docs/` (2). `jadro rozruch sterowniki programy
  Makefile` są **identyczne** z linią bazową IST `63c3f30549e1c7fc147a288201c1f537ae2bdfaa`.
- **Rozróżnienie tożsamości.** Jądro diagnostyczne v2 zbudowano z `63c3f305…` (`diag-zrodlo-head.txt`; źródła
  wypakowane przez `git archive`, drzewo robocze AUD-R tylko w narzędziach). Bieżące narzędzia hosta pochodzą
  z `b7f65e21…`. Artefakt diagnostyczny **nie** jest skompilowany z `b7f65e2`. Ponieważ źródła jądra są identyczne,
  binarium przy przebudowie z `b7f65e2` nie zmieniłoby się. Tego jednak nie sprawdzono przebudową i tego nie
  twierdzę.
- Przeczytane raporty: IST, AUD, AUD-R, KVM-2.

## 2. Tożsamości artefaktów (`preflight/tozsamosci.txt`)

| Artefakt | Oczekiwany = rzeczywisty |
|---|---|
| ELF diag v2 | `28af62f95dd534d2340035da10992729289ad2f467f7cac25864a7fe955b1ae3` ✔ |
| stripped diag | `17b1fdc4a648f652d21bf291a7c1d5f66ab8129f225abf295ffdab293843a7a1` ✔ |
| ISO diag v2 | `28516e68f70084c3c7addeaa539f02d4a1881ef05edfed408c6f149645566c8a` ✔ |
| BRB EFI | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` ✔ |
| układ diag (`uklad_sha256`) | `de905402803feb1621b623dd7e140573421439b53fa0be370eee5a8e3eed8cd6` ✔ |
| manifest instrumentacji | `6b3c3942532aac4350cfa1c0c2e9b6ea694655f86d46bdff7a5be8e24653bc9d` ✔; 9/9 plików zgodnych w kopii budowy **i** w repozytorium `b7f65e2` |
| ELF / stripped produkcyjny IST | `dff9e44f…af95` ✔ / `26c76410…d59c` ✔ (nieprzebudowane) |
| OVMF CODE / VARS | `874f15a7…8aa7` / `5d2ac383…5d1e` — jak w KVM-2 ✔ |
| QEMU / OVMF (pakiety) | `1:10.2.1+ds-1ubuntu3.3` / `2025.11-3ubuntu7.3` — jak w KVM-2 ✔ |

Sumy adaptera i modułów importowanych też są zapisane w `tozsamosci.txt` (§5). Niczego nie przebudowywałem i nie
powtarzałem żadnej kampanii.

## 3. Preflight A — bufor zdarzeń: BLOCKED

### 3.1 Obciążenie i punkty

Bufor uzbraja `kernel.cpp:4149` po `Diag6s4::przebieg()`, przed `Diag6s5a::przebieg()`, więc 6-S.4 nie zużywa
pojemności. Kolejność (`diag6s5a_sterownik.inc`): K0 → E, A+B (K1, K2) → F1 (K3) → F2 (K4) → `ramki_tablic()`
(3 klony odniesienia + aktywacje regionów dla k = 0, 1, 2 + zwolnienie ramek kodu) → **K5** → `wydajnosc()`
(1032 cykle klon/zniszczenie, 1032 mapowania, 1032 pieczętowania, do 1016 procesów, SHM) → 64 klony + proces X →
**K6**.

Każda ramka tablicy daje **dwa** zdarzenia przy przydziale: `PMM_PRZYDZIAL` (1) z wnętrza `alokuj_tabele_stron`
i `VMM_TABLICA` (3). Przy zwolnieniu też dwa: (4) i `PMM_ZWOLNIENIE` (2) z wnętrza `zwolnij_ramke_tablicy`.
Klon w KVM-2 miał T = 176 tablic, więc cykl klon/zniszczenie to ≈ 4T = 704 zdarzenia.

### 3.2 Szacunek (`preflight/szacunek-bufora-zdarzen.json`)

| Odcinek | Zdarzenia |
|---|---|
| uzbrojenie → K4, **dolne ograniczenie** (tylko tablice: 7 utworzeń przestrzeni E, A, B, F, O, F, O + 5 zniszczeń) | ≥ 24T = **4224** |
| okno K4 → K5 (3 klony odniesienia 2112; k=0: 288; k=1: 1049; k=2: 1761; 940 zwolnień ramek kodu) | ≈ **6150** |
| uzbrojenie → K5 | ≥ **10 374** > 8192 |
| okno K5 → K6 (same cykle klon/zniszczenie) | ≥ **726 528** |

Bufor przepełnia się przed K5, jeśli 48T + 1880 > 8192, czyli przy **T ≥ 132**. Zmierzone T = 176. Margines jest
więc duży, a szacunek nie liczy w ogóle przydziałów nie-tablicowych w scenariuszach (segmenty, stosy, SHM).
Wniosek: okna K0→K1 … K3→K4 prawdopodobnie są kompletne. Okno **K4→K5 przepełni się z pewnością**, prawdopodobnie
przy aktywacjach k = 1 i k = 2. Okno K5→K6 przepełni się o rzędy wielkości.

### 3.3 Interpretacja zdarzeń: bez defektu narzędzia

- Indeksy i numery: rekord o indeksie `i` (od 0) ma `numer = i + 1`. Okno to indeksy
  `[zapisane_przed, zapisane_po)`, czyli numery `zapisane_przed + 1 … zapisane_po`. `zdarzenia_okna` sprawdza
  `numer == i + 1`.
- Przepełnienie widoczne w migawce PO daje NIEKOMPLETNE. Bufor nie jest zerowany ani zawijany, a utraconych
  zdarzeń nie odtwarzam.
- `PMM_ZWOLNIENIE` (2) zapisuje się **przed** decyzją strażnika, więc jest **żądaniem**, nie skutecznym zwolnieniem.
  Atrybucja nie używa go jako dowodu zwolnienia: stan zwolnienia pochodzi z mapy PMM migawki PO.
- Pole `cr3` to **aktywny CR3 sprzętu** w chwili zdarzenia, a nie korzeń modyfikowanej przestrzeni (klonowanie
  działa przy CR3 jądra). Atrybucja pokazuje je tylko informacyjnie. Przynależność do korzeni wynika z przejścia
  tablic w migawce.
- `zrodlo` to adres powrotu, czyli miejsce wywołania. Nie dowodzi pełnej własności ani pochodzenia tablicy.

### 3.4 Proponowana wąska korekta (wymaga osobnej decyzji właściciela, niewykonana)

Wszystkie warianty wymagają przebudowy jądra diagnostycznego (v3, nowe tożsamości, W^X / R1B / stos), drobnej
zmiany układu i atrybucji (nowe pola nagłówka), testów fikstury i podzbioru mutacji. Źródła produkcyjne zostają bez
zmian.

1. **Zalecana: epoki per punkt kontrolny.** Po `KONIEC-OKNA` (host przechwycił już migawkę z całym buforem
   w pauzie) jądro zapisuje `epoka++` i `baza_numeru = numer ostatniego zdarzenia`, a indeks wraca do 0.
   Numeracja zostaje globalna i ciągła. Host wymaga `epoka_po = epoka_przed + 1` oraz
   `baza_numeru_po = zapisane_łącznie_przed`. Żadne zdarzenie nie znika po cichu: reset następuje dopiero po
   przechwyceniu, a każda luka jest wykrywalna. Pojemność bez zmian. Okno K4→K5 ≈ 6150 / 8192 to wąski margines.
2. **Dodatkowo: usunięcie podwójnego zapisu tablic.** Gdy przydział PMM jest częścią przydziału tablicy, zapisać
   tylko `VMM_TABLICA`, bo samo zdarzenie (3) dokumentuje przydział ramki. Zwolnienia analogicznie. Okno K4→K5
   spada wtedy do ≈ 4000 / 8192.
3. **Alternatywa minimalna: uzbrojenie po K4.** Jedna linia w łatce. Okno K4→K5 się mieści, ale okna K0→K4
   tracą zdarzenia (w nich NIEKOMPLETNE).

Okno K5→K6 (pomiary wydajności) w każdym wariancie zostaje NIEKOMPLETNE w części zależnej od zdarzeń. Nie proponuję
wyłączania rejestracji w pomiarach.

**Opcja bez korekty** (decyzja właściciela): sesja z obecnym v2 przy jawnej zgodzie, że pochodzenie tablic w K4→K5
pozostanie NIEKOMPLETNE. Tożsamość fizyczna, poziom i przynależność do korzeni nowych tablic wynikają z migawek,
więc byłyby nadal dostępne.

## 4. Preflight B — IRQ (erratum AUD-R)

Wynik v3 (`6s5a-aud-r/irq/cele-pobrane-dff9e44f-v3.json`): **34** funkcje priorytetowe (35 przynależności do
kategorii, bo jedna funkcja należy do SHM i DOLNA-POŁOWA). **11** z nich ma adres możliwie uciekający: SHM 1 +
PMM 3 + DOLNA-POŁOWA 5 + NISZCZENIE 2 = 11, bez powtórzeń. Pozostałe 23 = 34 − 11. Raport AUD-R (§9) błędnie podaje
„12 funkcji” w jednym zdaniu. Tabela i liczba 23 są poprawne. Raportu AUD-R nie poprawiałem (zachowany jako
dowód); erratum jest tutaj.

44 miejsca WSKAŹNIK i 32 NIEZNANE pozostają nierozwiązane. 11 kandydatów: **UNKNOWN**. Brak zaobserwowanej ścieżki
nie dowodzi braku interferencji.

## 5. Preflight C — nadzór sesji

- **Strażnik niezależny.** Adapter sam sprawdza tylko MemAvailable, `WylacznoscQemu` i wątek z budżetem 300 s
  (`kill`). Limity zakresu i niezależnego strażnika daje wyłącznie
  `uruchom_obciazenie.py --qemu --memory-high 2816M --memory-max 3G --swap-max 256M --cpu-quota 300%`, tak jak
  w KVM-2. §13 AUD-R pisze tylko „pod zakresem z limitami KVM-3”. **Luka proceduralna:** polecenie startowe musi
  jawnie używać uruchamiacza. Proponowane:
  `timeout 420 python3 -I narzedzia/brb/uruchom_obciazenie.py --id kvm-3 --katalog .brb-build/6s5a-kvm3/obciazenia
  --qemu --memory-high 2816M --memory-max 3G --swap-max 256M --cpu-quota 300% --limit 400 --
  python3 -I narzedzia/brb/sesja_kvm3_6s5a.py … --wykonaj-kvm3`.
- **Brak fałszywej akceptacji.** Adapter nie wydaje werdyktu akceptacji, tylko `rozliczenie` przechwytywania
  i `test`. Po `kill` z budżetu `test` przyjmuje wartość `QEMU-ZAKONCZONY` lub `BUDZET-WYCZERPANY`, a punkty
  nieprzechwycone dają NIEKOMPLETNE. Migawka trafia do `migawka-NN-*` tylko po kompletnej weryfikacji, inaczej do
  `NIEKOMPLETNA-` lub `NIEUDANA-`. Akceptacja wynika wyłącznie z audytów offline po zatrzymaniu VM. Uwaga: adapter
  kończy się kodem 0 także przy `BUDZET-WYCZERPANY`, więc kodu wyjścia nie wolno czytać jako sukcesu.
- **Identyfikacja modułów.** Kontrakt obejmuje skrót samego adaptera. Moduły importowane (`audyt_tablic`,
  `migawka_6s5a`, `inspekcja_ist_6s5a`, `uklad_jadra_kvm3`, `blokada_qemu`, `uruchom_ovmf`, `sesja_6s4`,
  `sesja_6s5a`, `uruchom_obciazenie`) nie są w kontrakcie. **Luka proceduralna:** przed startem trzeba zapisać ich
  skróty i kopie w katalogu sesji. Można to zrobić bez zmiany kodu, w skrypcie startowym.

## 6. Zasoby

Przy preflighcie MemAvailable wynosiło **2812 MiB**, a przy zapisie dowodów **3226 MiB**. To poniżej progu
4096 MiB, więc start byłby BLOCKED także z tego powodu. Limitów, oomd, swapu ani pamięci podręcznej nie zmieniałem.
Na dysku jest 387 GiB wolnego miejsca. Preflight nie uruchamiał żadnego kosztownego obciążenia.

## 7. Inwentarz zmian

| Plik | Rodzaj |
|---|---|
| `docs/brb/faza-6-s-5a-akceptacja-natywna-kvm3.md` | nowy (ten raport) |
| `.brb-build/6s5a-kvm3/preflight/szacunek-bufora-zdarzen.json`, `tozsamosci.txt` | dowody (poza repozytorium) |

Bez zmian w źródłach produkcyjnych, narzędziach, testach i artefaktach. Bez commitów.

## 8. Decyzja właściciela

1. Wariant korekty bufora: 1, 1+2 albo 3 (§3.4) — każdy wymaga przebudowy diag v3 i krótkiej weryfikacji hostowej.
   Albo jawna zgoda na sesję z v2 i NIEKOMPLETNYM pochodzeniem w K4→K5.
2. Akceptacja uzupełnienia procedury o polecenie przez uruchamiacz i manifest modułów importowanych (§5).
3. Autoryzacja jednej sesji KVM-3 pozostaje **niewykorzystana**. Start nastąpi dopiero po decyzji i przy
   MemAvailable ≥ 4096 MiB.

6-S.5a i ZT-12 pozostają otwarte. Binarium produkcyjnego nie wykonano.

CLAIM IS NOT PROOF. HOST PASS IS NOT NATIVE PASS. DIAGNOSTIC EXECUTION IS NOT PRODUCTION EXECUTION.
MISSING EVIDENCE IS NOT ZERO. INCOMPLETE IS NOT PASS.
