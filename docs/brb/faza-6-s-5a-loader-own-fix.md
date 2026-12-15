# Faza 6-S.5a-LOADER-OWN-FIX — ograniczona korekta własności terminalnej przestrzeni adresowej w loaderze

Status: **KOREKTA WDROŻONA I ZWERYFIKOWANA NA HOŚCIE ORAZ W BUDOWIE PRODUKCYJNEJ; WERYFIKACJA KOŃCOWA (§20) ZAKOŃCZONA — READY FOR COMMIT, wymaga akceptacji właściciela.**

> Sekcja 21 (korekta spójności reapera) **zastępuje** w sekcji 20: tożsamości `scheduler.cpp` i plików testów/narzędzia, artefakty produkcyjne, inwentarz commitu oraz twierdzenie §20.3, że reaper nie dotyka slotu po odmowie przejęcia (to twierdzenie nie było ustalone — §21.1).
>
> Sekcje 1–19 opisują pierwszą weryfikację. Sekcja 20 (weryfikacja końcowa przed commitem) **zastępuje** w nich: tożsamości plików, artefakty produkcyjne, inwentarz commitu oraz opis odmowy przejęcia (§5.3). Wyniki sekcji 1–19 pozostają zachowane jako dowód historyczny.
- Nie wykonano commitu, push ani merge.
- Nie uruchomiono QEMU/KVM/TCG ani żadnej sesji natywnej.
- Faza 6-S.5a i ZT-12 pozostają otwarte; W11 pozostaje PARTIAL.

Oznaczenia klas dowodu:
- **[H]** — zachowanie przetestowane na hoście;
- **[K]** — wniosek statyczny z kodu;
- **[B]** — weryfikacja budowy produkcyjnej i ELF;
- **[N]** — dowód natywny (w tym etapie: **brak**).

HOST PASS NIE JEST NATYWNYM PASS. Żadna historyczna sesja natywna nie testowała skorygowanej implementacji.

## 1. Tożsamości repozytorium

| Element | Wartość |
|---|---|
| Gałąź | `feature/bootloader` (bez nowych gałęzi) |
| HEAD | `9ee1a1c0f8bb12a8cbbf84b0bdad3270aa7a2229` (== `origin/feature/bootloader`) |
| Rodzic HEAD | `378b316a03b6de77355ba57b76d28a88f646b22a` |
| Zawartość HEAD | wyłącznie `docs/brb/faza-6-s-5a-loader-own-r.md` |
| Drzewo przed pracą | czyste |
| Produkcja przed korektą | `git diff 48f0f8d114ad8d83c3ef358d864937f36e7d2111 HEAD -- jadro sterowniki Makefile rozruch` puste |
| Źródła przed korektą (HEAD) | `loader.cpp` `a389916e…`, `scheduler.cpp` `3752ed69…`, `sprzatanie_procesu.h` `f52b063d…` |
| Kompilator | GCC/G++ 13.4.0 (`g++-13`, `x86_64-linux-gnu-g++-13`) |

## 2. Integralność dowodów historycznych

Weryfikację wykonano strumieniowo (`sha256sum -c`, uruchamiacz 768M/1G/0) dwukrotnie: na początku (`own-fix-historia-1`) i po wszystkich pracach (`own-fix-historia-2`).

| Inwentarz | SHA-256 pliku | Wpisy | Wynik |
|---|---|---|---|
| `.brb-build/6s5a-loader-own-r/tozsamosci-loader-own-r.sha256` | `13512e0cc98604bce85ab00b45aef1a9961739d81b850bbd594b519ba81aae42` | 22 | 22/22 OK (oba razy) |
| `.brb-build/6s5a-v6-obs-r/natywna/dowody-kvm-3-v6-obs-r-1.sha256` | `fabaa0500bf1578a22fee44f7535582980439a065d55733a88fe18042d51d40f` | 507 | 507/507 OK (oba razy) |

Nie zmieniono:
- historycznych raportów, decyzji, kontraktów, inwentarzy ani artefaktów (ELF, stripped, ISO, EFI);
- pliku `ZUZYTA` ani pliku autoryzacji właściciela;
- wyciągów `.hda-test/repair/*.inc` (używane tylko do odczytu).

Wyniki natywne V6-OBS-R dotyczą artefaktów sprzed korekty.

W katalogu `.brb-build/6s5a-loader-own-r/` znajduje się plik `dowody.zip` (15.12, 03:18). Nie jest częścią inwentarza 22 wpisów, nie został utworzony w tym etapie i pozostał nietknięty.

## 3. Odtworzenie D-1 przed korektą [H]

- Rozszerzono istniejący `testy/test_dzwieku_loader.cpp`. Produkcyjny `loader.cpp` pozostał niezmieniony (`a389916e…` == HEAD, sprawdzane w skrypcie).
- Dodano sterowalną atrapę **sprawdzonego** interfejsu `VmmZniszczPrzestrzenProcesuSprawdzona`. Wrapper testowy `ZniszczPrzestrzenAdresowaProcesu` ma ten sam skład co `vmm.cpp:2995`: `(void)Vmm…Sprawdzona(pml4)`.
- Wynik 4 atrapy **nie zwalnia** ramek: hierarchia zostaje, przestrzeń jest „zarejestrowana” (`retained_spaces`).

Przebieg scenariusza `d1_reprodukcja`:
- przestrzeń utworzona, kod i dane zmapowane;
- błąd mapowania stosu Ring 3 (`map_budget = image_pages`);
- zniszczenie zwraca 4.

| Konfiguracja | Wynik testu (oczekiwana porażka) |
|---|---|
| trace=0 | `D-1 stan po wyniku 4: … stron=80 wlasciciel=-1 slot1.stan=0 slot1.przestrzen=(nil)` → `D-1 ODTWORZONY` → `FAIL 505: wl > 0`, rc=134 |
| trace=1 | identycznie, rc=134 |

Test rozróżnia zasoby zatrzymane od zwolnionych:
- wszystkie 80 ramek przestrzeni pozostały zajęte (`ramki_zatrzymane`);
- liczba zajętych ramek wzrosła;
- dokładnie jedna próba zniszczenia.

Zachowane dowody (`.brb-build/6s5a-loader-own-fix/reprodukcja/`):
- `reprodukcja.sh`;
- `test_dzwieku_loader.przed.cpp` (`549f5a5b…` == HEAD);
- `test_dzwieku_loader.reprodukcja.cpp` (`dbf2db12…`);
- `przebieg-przed-0.txt` (`3ad08e3c…`), `przebieg-przed-1.txt` (`d32b790f…`);
- pliki uruchamiacza `own-fix-reprodukcja-1.*`.

## 4. Analiza istniejących mechanizmów własności terminalnej [K]

| Ścieżka | Kod | Co może zrobić ze slotem 2 (ZABLOKOWANY) / 6 (KOŃCZĄCY) |
|---|---|---|
| Wybór do wykonania | `proces_moze_byc_uruchomiony` (`scheduler.cpp`) | tylko `PROCES_GOTOWY` oraz `kernel_rsp != 0` i poprawne CR3; 2 i 6 nigdy |
| Budzenie | `WybudzProcesyOczekujaceNaMysz`, `scheduler_wybudz_klawiature`, wstawianie zdarzeń, timeouty | wyłącznie ze stanów 3/4/5 → GOTOWY; 2 i 6 nigdy (test strukturalny W1) |
| Przejście w uruchamialny | publikacja loadera (`PROCES_GOTOWY`, RELEASE) i init PID 0 | jedynie po pełnym sukcesie ładowania |
| Zakończenie | `zazadaj_zakonczenia_impl` + `ZakonczenieProcesu::ocen_zadanie` | 2 → `Zajety` (odmowa); 6 → `JuzWTrakcie`; przy `blad_terminalny` zasoby nie są dopisywane ponownie |
| Samozakończenie | `zakoncz_aktualny_proces` | dotyczy tylko procesu bieżącego (slot terminalny nigdy nie jest bieżący) |
| Reaper / reset slotu | `posprzataj_zakonczone_procesy` | tylko rekordy `oczekuje`; `wykonaj()` dla `BladTerminalny` kończy bez operacji; PUSTY tylko po pełnym sukcesie |
| Nowa tożsamość | `zarezerwuj_slot_procesu` → `WyborSlotuProcesu` (PUSTY i stos nieterminalny) → `scheduler_nowy_proces_w_slocie` | slot 2/6 nie jest wybierany; generacja nadawana tylko przy rezerwacji |
| Ponowne użycie stosu Ring 0 | `stos_jadra_przydziel`, `stos_jadra_slot_terminalny` | slot stosu terminalny nigdy nie jest przydzielany; rekord nie jest kasowany |
| Zwolnienie zasobów zatrzymanych | reaper | brak (rekord `blad_terminalny` nie jest wznawiany; brak mechanizmu odzyskiwania) |
| Blokada ścieżki programu | `sciezka_juz_zarezerwowana` (loader), `scheduler` :1788 | **2 blokuje** ponowne uruchomienie programu o tej ścieżce; 6 nie blokuje |
| Pomiar pamięci BWS | `zmierz_pamiec` (`bws_nowoczesne.cpp`) | pomija 2; dla 6 czyta `proces.przestrzen_adresowa` (korekta zeruje to pole) |

**Wniosek: ZABLOKOWANY nie jest stanem terminalnym** (BLOCKED IS NOT NECESSARILY TERMINAL):
- oznacza rezerwację w budowie;
- nie ma rekordu zasobów;
- trwałe pozostawienie slotu w stanie 2 zablokowałoby na zawsze ponowne uruchomienie tego programu.

**Wybrany mechanizm: istniejący stan terminalny sprzątania schedulera.** Składa się z:
- `PROCES_KONCZACY`;
- `zasoby_do_zwolnienia[pid]` z `blad_terminalny = true`;
- etapu `SprzatanieProcesu::Etap::BladTerminalny`.

Ten mechanizm spełnia już wszystkie wymagane własności dla procesu zakończonego z błędem terminalnym. Brakowało jedynie wejścia dla rezerwacji loadera, bo `ZasobyDoZwolnienia` jest prywatne w `scheduler.cpp`, a `ocen_zadanie` odmawia rezerwacji (`Zajety`). Dlatego dodano najmniejsze rozszerzenie (§5):
- jedną funkcję schedulera;
- trzy pola rekordu.

Nie wprowadzono osobnego globalnego rejestru własności ani nowych wartości stanów (ABI stanów bez zmian, `scheduler.h` niezmieniony).

## 5. Wdrożona korekta [K]

### 5.1 `jadro/bws/sprzatanie_procesu.h` (+80 linii, czysta logika, wspólna dla jądra i testu)

Nowa przestrzeń nazw `SprzatanieProcesu::RezerwacjaTerminalna` zawiera:
- **stałe:** `WYNIK_ZNISZCZONA=0`, `WYNIK_ZATRZYMANA=4`, `WYNIK_BRAK_HOOKA=-1`, `WYNIK_BRAK_PRZESTRZENI=-2`, `STAN_REZERWACJI=2`, `STAN_TERMINALNY=6`, etapy `ETAP_MAPOWANIE=1`, `ETAP_CR3=2`, `ETAP_ARGUMENT=3`;
- **`Klasa`:** Zatrzymana(4), Aktywna(1), Niepoprawna(2), VmmNiegotowy(3), BrakHooka(−1), Nieznany(inne), oraz `klasyfikuj()` i `tozsamosc_potwierdzona()` (tylko Zatrzymana);
- **`stos_mozna_zwolnic(wynik)`:** true wyłącznie dla 0 i 4;
- **`przejmij(stan_slotu, z, przestrzen, stos, wynik, etap)`:**
  - odmawia, gdy slot nie jest rezerwacją (≠2), gdy wynik = 0, albo gdy rekord jest zajęty (`oczekuje` lub `blad_terminalny`) — istniejący rekord nigdy nie jest nadpisywany;
  - w przeciwnym razie wypełnia rekord: przestrzeń, stos, etap `BladTerminalny`/`Przestrzen`, klasa, etap loadera, wynik VMM, a `blad_terminalny = true` ustawia na końcu.

### 5.2 `jadro/bws/scheduler.cpp` (+58 linii)

- `ZasobyDoZwolnienia` dostaje pola `klasa_loadera`, `etap_loadera`, `wynik_vmm`. Wartość 0 oznacza rekord niepochodzący z loadera; dotychczasowa semantyka pozostaje bez zmian.
- `static_assert`: `STAN_REZERWACJI == PROCES_ZABLOKOWANY` i `STAN_TERMINALNY == PROCES_KONCZACY`.
- `extern "C" bool scheduler_rezerwacja_loadera_terminalna(pid, przestrzen, baza_stosu, wynik_vmm, etap)` działa w kolejności:
  1. wyłączenie IRQ;
  2. `przejmij` — **rekord przed publikacją**;
  3. wyzerowanie pól wykonania slotu: `przestrzen_adresowa`, `cr3`, `kernel_rsp`, baza i szczyt stosu, PZB → piaskownica, prawa → brak, kolejka zdarzeń i timeouty;
  4. `ustaw_stan_procesu(…, STAN_TERMINALNY)` (RELEASE);
  5. przywrócenie IRQ;
  6. **jeden** log `[LOADER] RETENCJA TERMINALNA pid= gen= wynik_vmm= klasa= etap= przestrzen= stos=` przez `klog_serial` (tylko port szeregowy).
- Ponowne wywołanie dla tego samego slotu zwraca false bez logu.
- PID i generacja (`g_generacja_procesu[pid]`) pozostają przypisane, bo slot nigdy nie wraca do puli.
- Wyzerowanie `proces.przestrzen_adresowa` sprawia, że żaden konsument (np. `zmierz_pamiec`) nie dereferencjonuje wskaźnika. Tożsamość pozostaje wyłącznie w rekordzie właściciela.

### 5.3 `jadro/fs/loader.cpp` (+100/−35 linii)

- Słaba deklaracja `ZniszczPrzestrzenAdresowaProcesu` zastąpiona słabą deklaracją `VmmZniszczPrzestrzenProcesuSprawdzona` (ten sam wzorzec co `scheduler.cpp:170`) oraz silną deklaracją `scheduler_rezerwacja_loadera_terminalna`.
- Wrapper `void` w `vmm.cpp` jest **niezmieniony** i zachowany dla innych użytkowników. ABI VMM bez zmian; `vmm.cpp` nietknięty.
- `posprzataj_przestrzen_po_bledzie()` zwraca `int`:
  - brak przestrzeni → `WYNIK_BRAK_PRZESTRZENI`;
  - brak symbolu → `WYNIK_BRAK_HOOKA` (nierozstrzygnięte, **nigdy sukces**);
  - w pozostałych przypadkach rzeczywisty wynik VMM.
- `wycofaj_proces_po_bledzie(pid, pml4, baza_stosu_jadra, etap)`:
  - wynik 0: **dotychczasowe zachowanie bez zmian** (`stos_jadra_zwolnij` + `zwolnij_rezerwacje_procesu`);
  - wynik ≠ 0: stos jest zwalniany sprawdzonym `stos_jadra_zwolnij_sprawdzone` tylko gdy `stos_mozna_zwolnic` (wynik 4); potem `zatrzymaj_rezerwacje_terminalnie`.
- `zatrzymaj_rezerwacje_terminalnie`:
  - działa pod blokadą loadera i przy IRQ off;
  - czyści argument startowy i wywołuje funkcję schedulera;
  - przy odmowie (fail-closed) slot zostaje `ZABLOKOWANY` (niepublikowany, nieuruchamialny, nie PUSTY) i loader zapisuje log `[LOADER] BLAD: rezerwacja nieprzejeta terminalnie`.
- Wszystkie trzy miejsca używają `wycofaj_proces_po_bledzie`:

| Etap | Linia | Przyczyna błędu |
|---|---|---|
| `ETAP_MAPOWANIE` | `loader.cpp:1618` | obraz albo stos Ring 3 |
| `ETAP_CR3` | `loader.cpp:1657` | translacja korzenia |
| `ETAP_ARGUMENT` | `loader.cpp:1698` | kopiowanie argumentu startowego |

  Etap ARGUMENT jest statycznie nieosiągalny: argument jest walidowany wcześniej (:1192) do bufora tego samego rozmiaru. Ścieżka korzysta jednak z tej samej poprawionej procedury.
- Semantyka błędów dla aplikacji jest zachowana: funkcja zwraca false, jest jeden rekord `[BUR FAIL]` i taki sam kod przyczyny.

## 6. Obsługa wyników zniszczenia VMM [K] + [H]

| Wynik | Klasa | Przestrzeń | Stos Ring 0 | Slot | Test |
|---|---|---|---|---|---|
| 0 | — | zniszczona | zwolniony jak dotąd | PUSTY (bez zmian) | wynik 0 w miejscach 1 i 2, bilans `clean()` |
| 4 | Zatrzymana | zachowana i zarejestrowana; tożsamość w rekordzie | zwolniony sprawdzonym wariantem; przy odmowie rekord terminalny stosu i baza w rekordzie | KOŃCZĄCY + rekord | miejsca 1 i 2, BUR v1 i v2, 15 powtórzeń |
| 1 | Aktywna | niezniszczona; wskaźnik diagnostyczny | **zachowany** (stan nierozstrzygnięty) | KOŃCZĄCY + rekord | tak |
| 2 | Niepoprawna | niezniszczona; wskaźnik wyłącznie diagnostyczny, bez dereferencji | zachowany | KOŃCZĄCY + rekord | tak |
| 3 | VmmNiegotowy | niezniszczona | zachowany | KOŃCZĄCY + rekord | tak |
| inne (5, −7) | Nieznany | niezniszczona | zachowany | KOŃCZĄCY + rekord | tak |
| brak hooka | BrakHooka (−1) | nie wywołano zniszczenia | zachowany | KOŃCZĄCY + rekord | wariant `-DTEST_BRAK_HOOKA_ZNISZCZENIA` |

Osiągalność z loadera nie zmieniła się względem LOADER-OWN-R:
- 0 jest typowe;
- 4 wymaga niezależnej odmowy PMM;
- 1, 2 i 3 są praktycznie nieosiągalne;
- brak hooka nie występuje w produkcji, bo symbol jest rozwiązany [B].

Obsłużono je mimo to w sposób fail-closed (NIEZNANE NIE JEST SUKCESEM).

## 7. Zachowanie słabego symbolu [B] + [H]

- ELF zawiera `T VmmZniszczPrzestrzenProcesuSprawdzona`, a `loader.o` ma słabą referencję `w VmmZniszczPrzestrzenProcesuSprawdzona`: symbol jest rozwiązany w produkcji.
- `scheduler_rezerwacja_loadera_terminalna`: `T` w ELF i silna referencja `U` w `loader.o`. Brak symbolu kończyłby się błędem linkowania, nie cichym pominięciem.
- `loader.o` nie odwołuje się do `ZniszczPrzestrzenAdresowaProcesu`; wrapper `T` pozostaje w ELF (wymagany przez `test_slabe_hooki_jadra.py`).
- `test_slabe_hooki_jadra.py` na świeżym ELF i 196 obiektach: 47 słabych referencji, 0 błędów.
- Na hoście wariant z nierozwiązanym symbolem (8 scenariuszy, 331 991 sprawdzeń) potwierdza, że brak hooka daje retencję, a nie zniszczenie.

## 8. Własność stosu jądra [K] + [H]

- Stos Ring 0 jest osobnym zasobem z własnym rekordem terminalnym (`g_stosy_zatrzymane`, `stos_jadra.cpp`); nie był wykonywany jako kontekst procesu (proces nigdy nie został opublikowany).
- Przy wyniku 4 stan przestrzeni jest rozstrzygnięty (zarejestrowana, nieaktywna, CR3 przywrócone przed sprzątaniem), więc zwolnienie stosu jest bezpieczne.
- Przy wynikach nierozstrzygniętych (1/2/3/nieznany/brak hooka) stos **nie jest zwalniany**, a jego baza trafia do rekordu.
- Brak automatycznych ponowień: `stos_jadra_zwolnij_sprawdzone` wywoływane co najwyżej raz (test `w.stosow == 1` albo `0`).
- Gdy przestrzeń zostaje zatrzymana (4) **i** zwolnienie stosu się nie powiedzie:
  - rekord terminalny stosu w `stos_jadra.cpp` zostaje (slot stosu terminalny, pomijany przez `WyborSlotuProcesu`);
  - baza stosu jest w `zasoby_do_zwolnienia[pid]`;
  - test sprawdza oba rekordy.
- Rekord terminalny stosu nigdy nie jest kasowany.

## 9. Niezmienniki A–J przed i po korekcie

| Nr | Przed (LOADER-OWN-R) | Po korekcie | Dowód |
|---|---|---|---|
| A brak uruchamialnego procesu częściowego | spełniony [K] | spełniony; slot terminalny KOŃCZĄCY, `kernel_rsp = cr3 = 0` | [H] `zaden_gotowy()` po każdym błędzie, M8 wykryty; [K] W1/W2 |
| B zatrzymana przestrzeń ma właściciela | częściowo | **spełniony**: rekord pid/generacja → przestrzeń, klasa (potwierdzona albo nierozstrzygnięta) | [H] `wlasciciel_przestrzeni`, M3 wykryty |
| C brak przedwczesnego zwrotu ramek | spełniony | spełniony; żadna ramka zatrzymanej przestrzeni nie trafia do PMM | [H] `freed_log` ∩ strony = ∅ |
| D brak wymazania rekordu terminalnego | częściowo (slot → PUSTY) | **spełniony**; brak `zwolnij_rezerwacje_procesu` po wyniku ≠ 0 | [H] + M2 wykryty; [K] L4/L6 |
| E jednoznaczność PID/generacji | spełniony | spełniony; generacja slotu terminalnego stała, nowy proces w innym slocie z wyższą generacją | [H] |
| F brak niebezpiecznego reuse stosu | spełniony | spełniony; stos zwalniany tylko przy 0/4, rekord terminalny stosu zachowany | [H] + M6 wykryty |
| G brak nadpisania rekordów | spełniony | spełniony; 15 niezależnych rekordów, odmowa przejęcia zajętego rekordu (slot zostaje ZABLOKOWANY) | [H] + M7 wykryty |
| H wyczerpanie retencji fail-closed | spełniony (z kosztem) | spełniony; po 15 slotach terminalnych kolejny start daje `no-process-slot` bez alokacji i bez zniszczeń | [H] |
| I sukces odróżnialny od porażki | **niespełniony** | **spełniony**: jawny wynik, inna ścieżka, rekord i log | [H] + M1/M5 wykryte |
| J brak zwolnienia z powodu niezwiązanego licznika | spełniony | spełniony; decyzje wyłącznie z wyniku VMM i stanu slotu | [K] |

Koszt korekty:
- slot procesu przy wyniku ≠ 0 jest trwale wycofany do restartu (15 slotów użytkownika);
- przestrzeń zatrzymana zajmuje nadal wpis rejestru VMM (z 256).

RETENCJA TERMINALNA JEST BEZPIECZNIEJSZA NIŻ PRZEDWCZESNE PONOWNE UŻYCIE.

## 10. Wyniki testów focused [H]

Przebieg `own-fix-regresja-1`: uruchamiacz OK, szczyt 628 MiB, swap 0, `oom` 0.

| Scenariusz w `test_dzwieku_loader.cpp` | Wynik (trace=0 i trace=1) |
|---|---|
| D-1 (wynik 4, mapowanie): właściciel = slot 1, KOŃCZĄCY, 80 stron zatrzymanych, rekord (klasa, etap, wynik 4), stos zwolniony, 1 zniszczenie, 1 log | PASS |
| slot terminalny nie wybierany; nowy proces w innym slocie, generacja rośnie, generacja slotu terminalnego stała | PASS |
| nieuruchamialny i niebudzony; `ocen_zadanie` → `JuzWTrakcie`; `SprzatanieProcesu::wykonaj` dla rekordu → `Blad` bez żadnej operacji | PASS |
| ponowne przejęcie tego samego slotu odrzucone bez logu, rekord nienaruszony | PASS |
| wynik 0 w miejscach mapowania i CR3: dotychczasowe wycofanie, pełny bilans | PASS |
| wynik 4 w miejscu CR3 | PASS |
| wynik 4 + nieudane zwolnienie stosu: oba rekordy | PASS |
| 15 niezależnych błędów: rekordy bez nadpisania; wyczerpanie slotów fail-closed | PASS |
| wyniki 1/2/3/5/−7: retencja nierozstrzygnięta, stos zachowany, brak 2. próby | PASS |
| istniejący rekord nie jest nadpisywany; slot fail-closed ZABLOKOWANY + log | PASS |
| BUR v2: wynik 4 → rekord terminalny | PASS |
| wariant bez hooka (osobna kompilacja) | PASS, 8 scenariuszy, 331 991 sprawdzeń |

Uwagi:
- Testy używają produkcyjnych: `loader.cpp`, `WyborSlotuProcesu`, `RezerwacjaTerminalna::przejmij`, `STAN_TERMINALNY`, `ZakonczenieProcesu::ocen_zadanie` i `SprzatanieProcesu::wykonaj`.
- `scheduler.cpp` nie jest kompilowany na hoście. Funkcja schedulera ma w teście atrapę z tą samą sekwencją (rekord → pola → publikacja), a jej kod produkcyjny pokrywa test strukturalny (S1–S6).

## 11. Istniejące regresje [H]

| Krok | Wynik |
|---|---|
| zgodność wyciągów `.hda-test/repair` ze świeżą ekstrakcją | PASS, różnice [] |
| `test_dzwieku_loader` trace=0 / trace=1 (ASan+UBSan) | PASS: 64 scenariusze, 13 668 612 / 13 668 617 sprawdzeń; **1197 etapów wycofania BUR v2 PASS** w obu |
| wariant bez hooka | PASS |
| `test_6s4_cykl_shm_host.cpp` | PASS, ok=2019 fail=0, naruszenia_zwolnien=0 |
| `test_6s5a_boot_safe_r_host.cpp` | PASS, ok=171 |
| `test_6s5a_boot_safe_r2_host.cpp` | PASS, ok=1181 |
| `test_6s5a_virtio_r_host.cpp` | PASS, ok=24 |
| `test_zakonczenie_procesu_host.cpp` | PASS, 4063 sprawdzeń |
| `test_r1a_pamiec_host.cpp` (produkcyjny `pmm.cpp`) | PASS=755 |
| `test_6s5a_loader_own_fix_struktura.py` (nowy) | 22/22 PASS |
| `test_6s5a_boot_safe_r_struktura.py` / `r2` / `virtio_r` | 36 / 24 / 25 PASS |
| brak nowych ostrzeżeń kompilacji hosta | PASS (jedyne ostrzeżenie `-Wextra` w `~ProbaUruchomienia` istniało wcześniej) |
| `test_slabe_hooki_jadra.py` | PASS na ELF produkcyjnym (§7) |

## 12. Ukierunkowana kampania mutacyjna [H]

Narzędzie `narzedzia/brb/mutanty_loader_own_fix.py`:
- lustro = `git archive HEAD` + nakładka; repozytorium nietknięte;
- wyrocznie: T (test loadera), H (wariant bez hooka), S (test strukturalny);
- błąd kompilacji nie jest wykryciem.

| Mutant | Własność | Wykryty przez |
|---|---|---|
| M1 ignorowany wynik zniszczenia | I | T, S |
| M2 zwolnienie slotu terminalnego | D | T, S |
| M3 wymazanie tożsamości przestrzeni | B | T |
| M4 ponowne użycie slotu terminalnego | E/F | T, S |
| M5 brak hooka jako sukces | UNKNOWN IS NOT SUCCESS | H, S |
| M6 zwolnienie stosu przy wyniku nierozstrzygniętym | F | T, H |
| M7 nadpisanie rekordu terminalnego | G | T, S |
| M8 publikacja GOTOWY zamiast KOŃCZĄCY | A | T |

**Wynik: 8/8 wykrytych.** Bazy T/H/S przechodzą. Przebieg `own-fix-mutanty-2`: OK, szczyt 633 MiB; `wynik.json` `fc872073…`.

Przebieg `own-fix-mutanty-1` jest **NIEWAŻNY**:
- strażnik W6 przerwał go przy 765 MiB (lustro i test w tym samym cgroupie), `oom`=0;
- żadnego wyniku mutanta nie zapisano;
- opis w `mutanty-1.NIEWAZNY.txt`, katalog `mutanty-1.NIEWAZNY/`.

Korekta procedury bez zmiany limitów: lustro tworzone w osobnym obciążeniu (`own-fix-lustro-2`).

## 13. Budowa produkcyjna i linkowanie [B]

Budowa:
- izolowane drzewo `.brb-build/6s5a-loader-own-fix/prod-src`: `git archive` HEAD `9ee1a1c0` + nakładka 6 plików;
- `x86_64-linux-gnu-g++-13`, flagi freestanding z `Makefile` (`KERNEL_CXXFLAGS`), `make -j1 system_operacyjny.bin`;
- wynik: rc=0, czas 3:04,8, RSS maks. 340 MiB, szczyt obciążenia 405 MiB.

Historyczne artefakty nie zostały nadpisane. Nowe artefakty:

| Plik | SHA-256 |
|---|---|
| `.brb-build/6s5a-loader-own-fix/prod/prod-6s5a-lof.elf` (14 992 208 B) | `3cc6e01edfec833514794c7833f6515b6453b94db86559412418baa1e8f6eeaa` |
| `.brb-build/6s5a-loader-own-fix/prod/prod-6s5a-lof.stripped` (9 618 928 B) | `602c9067faecbe948c3cfce08eda5ceb7a9c450095a901554e444e272dcf5061` |
| baza porównawcza (tylko odczyt): `.brb-build/6s5a-gpu-safe/prod/prod-6s5a-gs.elf` (14 979 672 B) | `ceb878b3…` |

Kontrole `weryfikacja.sh` (15/15 PASS):

| Kontrola | Wynik |
|---|---|
| S1–S5 symbole korekty i wrappera | PASS (§7) |
| S6 słabe hooki | 47 referencji, 0 błędów |
| S7 brak haków hosta (makra w budowie = 0, symbole testowe w ELF = 0) | PASS |
| S8 napis diagnostyczny retencji terminalnej w ELF | PASS (1) |
| S9 ostrzeżenia kompilatora | identyczne z GPU-SAFE (29; różnica tylko w numerach linii) |
| S10 audyt stosu (`--max-frame 6144 --warn-frame 3072`) | PASS; największa ramka 5536 B (bez zmian); `uruchom_program_z_pliku_impl` 1968 B (bez zmian); 0 funkcji o nieznanym dynamicznym zużyciu |
| S11 granica obrazu | PASS; `__kernel_end` 0xdd5000 (wcześniej 0xdd4000), margines 176 128 B (wcześniej 180 224 B) |
| S12 pula PT okna obrazu (pula 8) | PASS; `maks_pt=8`, brak odrzuconych układów (jak GPU-SAFE) |
| S13 W^X z ELF (4C-S) | PASS, 124 sprawdzenia, 0 błędów |
| S14 kontrakt wejścia R1B | PASS=201 |
| S15 nagłówki ABI (`scheduler.h`, `pzb.h`, `bws_procesy.h`, `loader.h`, `pamiec.h`) oraz `vmm.cpp`, `pmm.cpp` | bez zmian |

Bramka `[GRANICA] PASS` przeszła także w samej budowie.

## 14. Inwentarz zmienionych plików

| Plik | Zmiana | SHA-256 po |
|---|---|---|
| `jadro/fs/loader.cpp` | korekta D-1 | `7836c2533fca7b39fbf93ec10d85836c8f32ba2d041e477ac1863704e85cfda5` |
| `jadro/bws/scheduler.cpp` | wejście terminalne rezerwacji loadera, 3 pola rekordu | `30278663213acf012db6070e83f65831281f77aac10a9a0845c650c9371308a4` |
| `jadro/bws/sprzatanie_procesu.h` | czysta logika `RezerwacjaTerminalna` | `cba740e876c29991bbd803a68afe917de98c44b981e0479d3342f5fd42e75e8b` |
| `testy/test_dzwieku_loader.cpp` | atrapy sprawdzonego VMM, stosu, translacji; scenariusze D-1 i LOADER-OWN-FIX | `b24feaad9ac72c46860f643fbef6a542cacdbd869bb097ebd40ec654e3ae0030` |
| `testy/test_6s5a_loader_own_fix_struktura.py` | nowy test strukturalny | `967dd22fd0934b9a07889311f10f13474e23fb0a6eb5a751a83c50a01f8094a1` |
| `narzedzia/brb/mutanty_loader_own_fix.py` | nowe narzędzie mutacji | `23e4d8c2a76d94c1c3c81d3ad29442439e291947d5dff64123a071217657cdd1` |
| `docs/brb/faza-6-s-5a-loader-own-fix.md` | ten raport | — |

Statystyka: `git diff --stat` daje 4 pliki, +495/−35, oraz 2 nowe pliki (160 i 137 linii).

Źródła użyte w budowie i w lustrze mutacji są bajtowo identyczne z drzewem roboczym (sprawdzone `cmp`).

Fikstury i wejścia (tylko odczyt):

| Plik | SHA-256 |
|---|---|
| `test_dzwieku.bin` (BUR v2) | `ea0fbb20…` |
| `narzedzia/fixtures/bur_v1_legacy/aktualizacje.bin` | `e3e9bd67…` |
| `.hda-test/repair/vmm_actual.inc` | `89d34b20…` |
| `.hda-test/repair/package_actual.inc` | `96677707…` |
| `.hda-test/repair/filesystem_actual.inc` | `2e91eb20…` |

Pliki źródłowe niezmienione: `vmm.cpp` `a32bdff2…`, `stos_jadra.cpp` `60b34a74…`, `wybor_slotu_procesu.h` `88201af0…`, `zakonczenie_procesu.h` `b02fac25…`.

Dowody etapu (ignorowane przez git): `.brb-build/6s5a-loader-own-fix/`, inwentarz `tozsamosci-loader-own-fix.sha256` = `340586701799d4b316bce035cc9d75f90529a2b384bd86b986385b81aa086b5c` (202 wpisy).
- Pominięte lustra źródeł `prod-src/` i `mutanty/lustro/`: są odtwarzalne z HEAD + `prod-nakladka.sha256` / `mutanty/nakladka.txt`.
- **Korekta (§20.8):** to zdanie było błędne. Inwentarz zawiera 2 wpisy logów uruchamiacza samego przebiegu inwentarza (`historia/own-fix-inwentarz-1.obciazenie.log`, `.straznik.log`), dopisywanych po policzeniu skrótu; nie są weryfikowalne. Pozostałe 200 wpisów weryfikuje się poprawnie.

Wybrane skróty:

| Plik | SHA-256 |
|---|---|
| `reprodukcja/przebieg-przed-0.txt` | `3ad08e3c…` |
| `reprodukcja/przebieg-przed-1.txt` | `d32b790f…` |
| `mutanty/wynik.json` | `fc872073…` |
| `regresja/regresja.sh` | `a762a12b…` |
| `buduj_prod.sh` | `a5f65808…` |
| `weryfikacja.sh` | `9d2a8528…` |
| `wypakuj.sh` | `5f1eb635…` |
| `prod-budowa.log` | `75919ff8…` |
| `prod-audyt-stosu.log` | `0b8d634a…` |

## 15. Zasoby

Wszystkie obciążenia przeszły przez `narzedzia/brb/uruchom_obciazenie.py` z limitami MemoryHigh 768M, MemoryMax 1G, MemorySwapMax 0, sekwencyjnie, ze strażnikiem i blokadą wyłączności. Szczyty:

| Przebieg | Szczyt |
|---|---|
| reprodukcja | ok. 0,6 GiB |
| mutanty-2 | 633 MiB |
| regresja | 628 MiB |
| budowa | 405 MiB |
| weryfikacja | w limicie |

Swap 0, zdarzenia `oom` 0. Jedno przerwanie przez strażnika (mutanty-1, §12) opisano i oznaczono jako NIEWAŻNE.

Nie wyłączano `systemd-oomd`, nie czyszczono page cache, nie zmieniano swap, nie kończono obcych procesów. Nie uruchomiono QEMU, KVM ani TCG.

## 16. Pozostałe ograniczenia

1. **Brak dowodu natywnego [N]** dla skorygowanej implementacji. Wynik 4 w loaderze wymaga wstrzyknięcia odmowy PMM, więc natywnie nie jest osiągalny bez instrumentacji.
2. `scheduler.cpp` nie jest kompilowany w teście hosta. Funkcję `scheduler_rezerwacja_loadera_terminalna` weryfikują:
   - test strukturalny (kolejność IRQ → rekord → pola → publikacja);
   - wspólna czysta logika `przejmij`;
   - `static_assert`;
   - budowa produkcyjna.

   Test W1 (brak przejść do GOTOWY ze stanów 2/6) jest heurystyką strukturalną z oknem 30 linii.
3. Slot wycofany terminalnie i zatrzymane zasoby pozostają do restartu. Zgodnie z zakresem nie ma automatycznego odzyskiwania.
4. Slot terminalny jest widoczny w migawce procesów BWS jako stan 6 z zachowaną ścieżką; nie jest możliwy do zakończenia (`JuzWTrakcie`, bez skutku). ABI BWS bez zmian.
5. Miejsce ARGUMENT jest statycznie nieosiągalne i nie ma scenariusza wykonywalnego. Jego poprawność pokrywa test strukturalny L7.
6. Na hoście wykorzystano istniejący `test_dzwieku.bin` bez przebudowy artefaktu.

## 17. Ocena inżynierska F-RA1 po korekcie

D-1 jest skorygowany w kodzie i zweryfikowany na hoście oraz w budowie produkcyjnej:
- nieudane albo nierozstrzygnięte zniszczenie przestrzeni na ścieżce błędu loadera nie wymazuje już własności;
- rekord jest przypisany do PID i generacji, klasyfikowany i logowany raz;
- slot jest trwale wycofany przez istniejący mechanizm terminalny.

Proponowana klasyfikacja F-RA1: **„Production defect corrected — host and build verified; native validation not performed”**. Osobna walidacja natywna nie jest uzasadniona technicznie (patrz ograniczenie 1). Decyzja należy do właściciela.

## 18. Status W-2 i W11

- **W-2** (zwolnienia niezmapowanych ramek przez `void ZwolnijRamke`): **otwarte, poza zakresem.** Korekta D-1 nie zależy od W-2 — dotyczy wyniku zniszczenia przestrzeni, nie zwalniania pojedynczych niezmapowanych ramek. Nie zmieniono tych ścieżek.
- **W11: PARTIAL bez zmian.** Przyczyna niedopasowanych ramek nie jest wykonana natywnie; bilans ramek prywatnych i `kmalloc` nie jest zmierzony natywnie.

## 19. Proponowany inwentarz commitu (do akceptacji; NIE wykonano)

```
jadro/fs/loader.cpp
jadro/bws/scheduler.cpp
jadro/bws/sprzatanie_procesu.h
testy/test_dzwieku_loader.cpp
testy/test_6s5a_loader_own_fix_struktura.py
narzedzia/brb/mutanty_loader_own_fix.py
docs/brb/faza-6-s-5a-loader-own-fix.md
```

Razem 7 plików. Bez `.brb-build/` (ignorowany) i bez innych plików.

NIEUDANE SPRZĄTANIE NIE MOŻE WYMAZAĆ WŁASNOŚCI ZASOBU. PROCES TERMINALNY NIGDY NIE STAJE SIĘ URUCHAMIALNY. NIEZNANE NIE JEST SUKCESEM. HOST PASS NIE JEST NATYWNYM PASS.

---

## 20. Weryfikacja końcowa przed commitem (dyrektywa „FINAL BOUNDED OWNERSHIP VERIFICATION BEFORE COMMIT”)

Stan wyjściowy: gałąź `feature/bootloader`, HEAD `9ee1a1c0f8bb12a8cbbf84b0bdad3270aa7a2229` (== origin), siedem plików poprzedniej korekty niezmienionych względem §14. Dowody w osobnym katalogu `.brb-build/6s5a-loader-own-fix-final/`. Dowody poprzednie nie zostały nadpisane.

### 20.1 Odmowa przejęcia własności — zachowanie przed weryfikacją końcową [K]

Implementacja z §5 przy odmowie `przejmij`:
- `scheduler_rezerwacja_loadera_terminalna` zwracała false bez żadnego zapisu;
- `zatrzymaj_rezerwacje_terminalnie` zapisywała log loadera;
- slot pozostawał `ZABLOKOWANY`.

Gdzie była wtedy tożsamość nowej zatrzymanej przestrzeni:

| Miejsce | Czy trwałe? |
|---|---|
| lokalna zmienna `pml4_procesu` w `uruchom_program_z_pliku_impl` | nie — znika po powrocie loadera |
| `tablica_procesow[pid].przestrzen_adresowa` | zależnie od etapu: ustawiane po zbudowaniu przestrzeni (miejsca ARGUMENT/CR3 — tak, MAPOWANIE — nie); nigdy celowo jako rekord własności |
| `zasoby_do_zwolnienia[pid]` | nie — odmowa właśnie dlatego, że rekord jest zajęty innym zasobem albo slot nie jest rezerwacją |
| log | tylko diagnostyka, bez adresu |

**Wniosek: potwierdzona luka materialna** (ZABLOKOWANY SLOT NIE JEST REKORDEM WŁASNOŚCI). Przy odmowie na etapie MAPOWANIE tożsamość nowego zasobu była tracona — o ile ta ścieżka jest osiągalna (§20.2).

### 20.2 Osiągalność odmowy przy poprawnym działaniu [K]

`przejmij` odmawia w trzech przypadkach: (a) stan slotu ≠ `ZABLOKOWANY`, (b) wynik = 0, (c) rekord zajęty (`oczekuje` lub `blad_terminalny`).

- **(b)** Loader nie wywołuje przejęcia przy wyniku 0 (`wycofaj_proces_po_bledzie` wraca wcześniej).
- **(a)** Slot przechodzi w `ZABLOKOWANY` wyłącznie w `zarezerwuj_slot_procesu` (loader, z PUSTY, pod blokadą loadera i IRQ off). Przeanalizowano wszystkie zapisy stanu procesu w `jadro/` i `sterowniki/`:

  | Zapis | Czy może dotknąć slotu w stanie 2? |
  |---|---|
  | budzenie (`scheduler.cpp` :498, :526, :1062, :1115, :1159, :1253) | nie — tylko ze stanów 3/4/5 |
  | czekanie na mysz/zdarzenie/klawiaturę (:1024, :1202, :1235, :1245) | nie — tylko proces bieżący w stanie GOTOWY |
  | `zakoncz_aktualny_proces` (:1680) | nie — tylko `aktualny_pid` (proces wykonywany; slot rezerwacji nigdy nie jest bieżący) |
  | `zazadaj_zakonczenia_impl` (:1736) | nie — `ocen_zadanie(ZABLOKOWANY)` = `Zajety` |
  | reaper → PUSTY (:707) | nie — tylko rekordy `oczekuje` |
  | inicjalizacja (:747, :1376) | tylko przed wielozadaniowością |
  | loader: publikacja GOTOWY, `zwolnij_rezerwacje_procesu` | tylko własny PID tego samego wywołania loadera |

  Między rezerwacją a wycofaniem nic poza bieżącym wywołaniem loadera nie zmienia stanu slotu.
- **(c)** Rekord PID ma `oczekuje = true` tylko po `zakoncz_aktualny_proces` lub `zazadaj_zakonczenia_impl` (oba niemożliwe dla slotu w stanie 2, patrz wyżej). Gdy wcześniej ustawiono `oczekuje`, slot wraca do PUSTY wyłącznie po udanym sprzątaniu, które zeruje `oczekuje`. `blad_terminalny = true` ustawiają tylko reaper (slot zostaje `KONCZACY`) i `przejmij` (slot `KONCZACY`); slot `KONCZACY` nigdy nie wraca do PUSTY i nie jest wybierany. Inicjalizacja zeruje wszystkie rekordy. **Slot PUSTY ma więc zawsze rekord wolny.**
- Synchronizacja: przejęcie działa przy IRQ off; rezerwacja i wycofanie loadera pod blokadą loadera i przy IRQ off; system jednoprocesorowy pod względem schedulera.
- Brak niezgodności rezerwacji i rekordu: rekord jest indeksowany tym samym PID, a generacja nadawana tylko przy rezerwacji.

**Wniosek: odmowa jest nieosiągalna przy poprawnym działaniu.** Osiągalna byłaby tylko przy uszkodzeniu pamięci jądra lub błędzie logiki w innym miejscu. NIEZNANE NIE JEST SUKCESEM — dlatego mimo nieosiągalności luka została zamknięta (§20.3).

Pozostałe przypadki z dyrektywy:
- błąd przed ustawieniem `proces.przestrzen_adresowa` (MAPOWANIE): przejęcie nie korzysta z pól slotu — tożsamość pochodzi z argumentu (test: scenariusz 1 dla `pola = 0`);
- błąd po ustawieniu pól (CR3, ARGUMENT): to samo; pola wykonania są zerowane przed publikacją.

### 20.3 Minimalna korekta (tylko `jadro/bws/scheduler.cpp`; `loader.cpp` — wyłącznie komentarz)

W `scheduler_rezerwacja_loadera_terminalna`, przy odmowie, przy IRQ off, **gdy slot jest nadal rezerwacją (stan 2) i wynik ≠ 0**:
- tożsamość NOWEGO zasobu zostaje utrwalona w polach slotu tej rezerwacji: `przestrzen_adresowa = przestrzen`, `baza_stosu_jadra = baza` (0, gdy stos zwolniony);
- pola wykonania zerowane: `cr3`, `kernel_rsp`, `szczyt_stosu_jadra`; PZB → piaskownica; prawa → brak;
- istniejący rekord `zasoby_do_zwolnienia[pid]` **nie jest modyfikowany**;
- slot pozostaje `ZABLOKOWANY`, przypisany do PID i generacji.

Slot w stanie 2 jest trwały: `WyborSlotuProcesu` wymaga PUSTY; `ocen_zadanie` → `Zajety`; reaper go nie dotyka; `zmierz_pamiec` (BWS) pomija stan 2; `proces_moze_byc_uruchomiony` wymaga GOTOWY i `kernel_rsp ≠ 0`.

Slot w innym stanie (nie jest rezerwacją wołającego) nie jest modyfikowany.

W każdym przypadku odmowy powstaje **jeden** log szeregowy, wypisany po przywróceniu IRQ:

`[LOADER] ODMOWA RETENCJI TERMINALNEJ pid= gen= stan= wynik_vmm= etap= przestrzen=0x… stos=zachowany|zwolniony tozsamosc=slot-rezerwacji|brak-slotu`

Dla `brak-slotu` jedynym nośnikiem tożsamości jest log. Dotyczy to wyłącznie przypadku (a), w którym slot nie należy już do wywołującego; zapis do obcego slotu byłby gorszy (nadpisanie cudzej własności). Przypadek jest nieosiągalny (§20.2).

Koszt w ścieżce nieosiągalnej: zablokowanie ponownego uruchomienia programu o tej samej ścieżce do restartu (`sciezka_juz_zarezerwowana` liczy stan 2).

Bez nowego globalnego rejestru, bez polityki fail-stop, bez nowych stanów; ABI bez zmian (S15).

### 20.4 Semantyka własności stosu jądra [K] + [H]

`stos_jadra_zwolnij_sprawdzone(pid)` (`stos_jadra.cpp:311`):
- `true` — wszystkie strony odmapowane i przyjęte przez PMM, metryki wyzerowane;
- `false`:
  - niepoprawny PID;
  - slot stosu już terminalny (nieosiągalne dla świeżej rezerwacji, bo `WyborSlotuProcesu` pomija takie sloty);
  - odmowa PMM — strony przed odmówioną ramką zwolnione, odmówiona ramka i dalsze strony zatrzymane; tożsamość (VA, PA, wynik) w rekordzie terminalnym `g_stosy_zatrzymane[pid]`.

Adres przekazywany do rekordu schedulera (`loader.cpp`, `wycofaj_proces_po_bledzie`):

| Sytuacja | `baza_stosu_jadra` w rekordzie | Znaczenie |
|---|---|---|
| udane zwolnienie (wynik 4) | `nullptr` | stos nie jest już żywym zasobem |
| odmowa PMM (wynik 4) | baza stosu | stos niepotwierdzony jako zwolniony; autorytatywny stan per ramka w `g_stosy_zatrzymane[pid]` |
| brak próby (wynik 1/2/3/inny/brak hooka) | baza stosu | stos w całości żywy, własność w rekordzie |

Semantyka jest jawna i zgodna z istniejącym reaperem (`scheduler.cpp:681` zeruje `z.baza_stosu_jadra` po udanym zwolnieniu): **wartość niezerowa = stos niepotwierdzony jako zwolniony**.

Żaden konsument nie może potraktować tego adresu jako zgody na zwolnienie lub ponowne użycie:
- jedyny konsument pola w rekordzie to krok `zakoncz` reapera — nie wykonuje się dla `BladTerminalny`, a zwalnia po PID, nie po adresie;
- `stos_jadra.cpp` odmawia przydziału i zwolnienia dla slotu terminalnego;
- slot procesu nie wraca do puli.

Własność przestrzeni i stosu pozostaje rozdzielona (osobne pola i osobny rekord stosu).

Istniejące asercje już to potwierdzają (`test_dzwieku_loader.cpp:570-571, 631, 664, 697`). Nowa asercja dotyczy tylko ścieżki odmowy: zwolniony stos daje `baza_stosu_jadra == 0` w slocie (`:678`).

### 20.5 Wykonanie produkcyjnej funkcji schedulera [H]

Narzędzie `testy/test_6s5a_loader_own_fix_scheduler.py` (wzorzec istniejącej ekstrakcji `test_dzwieku_repair.py`):
- wycina z `jadro/bws/scheduler.cpp` 20 fragmentów **bez zmian**: rekord `ZasobyDoZwolnienia`, kolejki zdarzeń, odczyt/zapis stanu, `proces_moze_byc_uruchomiony` z zależnościami, `obsluz_timeouty_myszy`, `WybudzProcesyOczekujaceNaMysz`, `scheduler_wybudz_klawiature`, `scheduler_usun_zdarzenia_procesu`, `zazadaj_zakonczenia_impl`, `static_assert` stanów, oba logi oraz samą funkcję przejęcia;
- sprawdza, że każdy fragment jest bajtowym podciągiem źródła;
- zapisuje manifest SHA-256 (`wyciag.sha256` `d7cb5a72…`, źródło `d0fbaa12…`);
- kompiluje `testy/test_6s5a_loader_own_fix_scheduler_host.cpp` (g++-13, ASan/UBSan, `-Wall -Wextra`, 0 ostrzeżeń).

Zastąpiono wyłącznie: prymitywy IRQ (symulowany IF), `klog_serial` (zapis + stan IF w chwili logu) oraz HPET. Moment publikacji obserwowany jest przez **istniejący** w produkcyjnym `ustaw_stan_procesu` hak `BURSZTYNDIAGGUIRUNTIME` → `gui_perf_block`, wołany przed zapisem stanu. Logika przejęcia, zerowania i publikacji nie jest powielana.

Wynik (regresja końcowa): **PASS, 9 scenariuszy, 254 sprawdzenia.** Wcześniejszy przebieg `final-sched-1` (252 sprawdzenia) był przed dodaniem licznika publikacji.

| Właściwość | Wynik |
|---|---|
| udane przejęcie (wynik 4, pola slotu ustawione i nieustawione) | PASS |
| dokładna tożsamość: przestrzeń, stos, klasa, etap, wynik, `BladTerminalny`/`Przestrzen` | PASS |
| PID i generacja zachowane, ścieżka zachowana | PASS |
| rekord kompletny w chwili publikacji (stan jeszcze 2) | PASS |
| pola wykonania, kolejka, timeouty wyzerowane w chwili publikacji | PASS |
| publikacja przy IRQ off, dokładnie jedna; IRQ przywrócone (IF=1 → 1, IF=0 → 0); jedno wyłączenie | PASS |
| dokładnie jeden log, po przywróceniu IRQ, z pełną treścią | PASS |
| ponowne przejęcie odrzucone; rekord i slot bajtowo bez zmian; log `brak-slotu` | PASS |
| odmowa przy zajętym rekordzie (`oczekuje` / `blad_terminalny`, stos zwolniony / zachowany): rekord bez zmian, tożsamość nowego zasobu w slocie, slot 2, generacja stała | PASS |
| odmowa przy nieoczekiwanym stanie (0, 1, 3, 4, 5, 6): slot i rekord bajtowo bez zmian | PASS |
| wynik 0 i niepoprawny PID: brak skutku; dla PID brak IRQ i logu | PASS |
| wyniki 1/2/3/5/−7 i −1: klasyfikacja, stos | PASS |
| 15 slotów terminalnych niezależnie | PASS |
| żaden slot (terminalny ani po odmowie) nie staje się GOTOWY | PASS — produkcyjne `proces_moze_byc_uruchomiony`, budzenie myszy i klawiatury, timeouty myszy/zdarzeń, `zazadaj_zakonczenia_impl` (z syscalla i z timera); rekord nienaruszony |

Ograniczenie: główna pętla `PrzelaczKontekst` (asembler, TSS, CR3) nie jest wykonywana; jej warunek wyboru to wykonana tu funkcja `proces_moze_byc_uruchomiony`.

### 20.6 Zmiana implementacji produkcyjnej

**Tak, minimalna.**
- `jadro/bws/scheduler.cpp`: utrwalenie tożsamości przy odmowie oraz log odmowy (+52 linie względem §14).
- `jadro/fs/loader.cpp`: wyłącznie komentarz (+2 linie).
- `sprzatanie_procesu.h` bez zmian.

Lustrzana atrapa w `test_dzwieku_loader.cpp` została zaktualizowana, a scenariusz „obcy rekord” sprawdza teraz tożsamość w slocie.

### 20.7 Regresje skupione i mutanty [H]

Regresja `final-regresja-1` (szczyt 630 MiB, swap 0, `oom` 0):

| Krok | Wynik |
|---|---|
| `test_dzwieku_loader` trace=0 / trace=1 | PASS: 64 scenariusze, 13 668 614 / 13 668 619 sprawdzeń; **1197 etapów wycofania BUR v2 PASS w obu** |
| wariant bez hooka | PASS: 8 scenariuszy, 331 991 sprawdzeń |
| produkcyjna funkcja schedulera | PASS: 9 / 254 |
| `test_6s5a_loader_own_fix_struktura.py` | 22/22 |
| `test_6s5a_boot_safe_r2_struktura.py` (czyta `scheduler.cpp`) | 24/24 |
| brak nowych ostrzeżeń hosta | PASS |
| `test_wspolbieznosc.py` (czyta `scheduler.cpp`) | statyczny audyt blokad/IRQ 8/8 PASS; **host_kompilacja FAIL — istniejący wcześniej**: identycznie na czystym HEAD w izolowanym drzewie (`final-wspolbieznosc-head-1`: zdane 8, niezdane 1, `storage_format.h` nie znaleziony w ścieżce include testu); niezwiązane z korektą, nienaprawiane (poza zakresem) |

Pominięto `test_zakonczenie_qemu.py` (QEMU zabronione). Testy niedotknięte zmianą (6s4, boot-safe-r, virtio-r, zakończenie, r1a) zachowują wyniki z §11.

Kampania mutacyjna `final-mutanty-1` (lustro w osobnym obciążeniu `final-lustro-1`; szczyt 635 MiB):
- bazy T/H/S/P PASS;
- **14/14 wykrytych**: M1–M8 jak w §12 oraz nowe mutanty (wyrocznia P):

| Mutant | Wykryty przez |
|---|---|
| M9 odmowa bez utrwalenia tożsamości | P |
| M10 publikacja przed rekordem | P |
| M11 IRQ przywrócone przed publikacją | P |
| M12 odmowa zapisuje obcy slot | P |
| M13 pola wykonania niewyzerowane | P |
| M14 podwójny log | P |

`wynik.json` `7264cd0f…`.

### 20.8 Budowa produkcyjna i integralność [B]

Źródła produkcyjne zmieniły się, więc budowę powtórzono:
- izolowane drzewo `final-wypakuj-1`: 2190 plików, 0 `.o`, nakładka 8;
- `x86_64-linux-gnu-g++-13`, `make -j1`: rc=0, 3:04, RSS 339 MiB, szczyt 379 MiB;
- audyt stosu rc=0;
- źródła drzewa budowy i lustra mutacji bajtowo identyczne z drzewem roboczym (`cmp`).

| Artefakt | SHA-256 | Rozmiar |
|---|---|---|
| `.brb-build/6s5a-loader-own-fix-final/prod/prod-6s5a-lof2.elf` | `037f0bb1e4225d584a3c0caa01bc9535a719d4dd20b3cc7990b58ef0b1d5444b` | 15 000 672 B |
| `.brb-build/6s5a-loader-own-fix-final/prod/prod-6s5a-lof2.stripped` | `2c072ee8d4eeef7cc5468396197ce63b988bcac451d27bd9240bdbd0e149d3c1` | 9 623 024 B |

Artefakty `3cc6e01e…` / `602c9067…` (§13) są zachowane jako historyczne, ale **nie odpowiadają już końcowym źródłom**.

Weryfikacja `final-weryfikacja-1`: **15/15 PASS**.

| Kontrola | Wynik |
|---|---|
| S1–S5 symbole | PASS |
| S6 słabe hooki | 47 / 196 obiektów / 0 błędów |
| S7 brak haków hosta | PASS |
| S8 napisy retencji i odmowy | obecne |
| S9 ostrzeżenia | identyczne z GPU-SAFE (29) |
| S10 audyt stosu | największa ramka 5536 B; `uruchom_program_z_pliku_impl` bez zmian względem `lof`; `scheduler_rezerwacja_loadera_terminalna` 80 B, `zglos_odmowe_rezerwacji` 352 B, `zglos_rezerwacje_terminalna` 320 B (zimne, poza IRQ off) |
| S11 granica obrazu | PASS, `__kernel_end` 0xdd6000, margines 172 032 B |
| S12 pula PT | `maks_pt` 8, brak odrzuceń |
| S13 W^X | 124 / 0 błędów |
| S14 R1B | PASS=201 |
| S15 ABI | bez zmian |

Integralność dowodów (`final-historia-2`):

| Inwentarz | Wynik |
|---|---|
| `loader-own-r` (`13512e0c…`) | 22/22 OK |
| V6-OBS-R natywna (`fabaa050…`) | 507/507 OK |
| LOADER-OWN-FIX (`34058670…`) | 200/200 stabilnych wpisów OK |

Korekta raportu: inwentarz LOADER-OWN-FIX zawiera 2 wpisy samoodnoszące się — logi uruchamiacza przebiegu, który tworzył inwentarz, dopisywane po policzeniu skrótu. §14 błędnie twierdził, że są wyłączone. Inwentarza nie zmieniano.

Przebieg `final-historia-1` jest NIEWAŻNY: błąd skryptu, bo inwentarz `loader-own-r` ma ścieżki względne do własnego katalogu (opis w `historia-1.NIEWAZNY.txt`).

Inwentarz weryfikacji końcowej: `.brb-build/6s5a-loader-own-fix-final/tozsamosci-loader-own-fix-final.sha256`. Bez luster źródeł i bez logów samego przebiegu inwentarza: 207 wpisów, SHA-256 `7c525d6d675f8ddcf92c2046ff6d50372835ae2cc1b0046899622450edaf9aac` (zweryfikowany po utworzeniu).

### 20.9 Końcowe tożsamości plików

| Plik | SHA-256 |
|---|---|
| `jadro/fs/loader.cpp` | `85e1278ff789914016865e94482a5c66b51bfc0913f893ad4f9b648d34598eaf` |
| `jadro/bws/scheduler.cpp` | `d0fbaa12d9330cf66467d9dbc51408f4d955f9a22e29f67f1e1569c2d4c85be1` |
| `jadro/bws/sprzatanie_procesu.h` | `cba740e876c29991bbd803a68afe917de98c44b981e0479d3342f5fd42e75e8b` |
| `testy/test_dzwieku_loader.cpp` | `d4410edec4279e6dabcbd0c81795917747ca0d178b2ab479ee1c295c6fc3ff62` |
| `testy/test_6s5a_loader_own_fix_struktura.py` | `967dd22fd0934b9a07889311f10f13474e23fb0a6eb5a751a83c50a01f8094a1` |
| `testy/test_6s5a_loader_own_fix_scheduler.py` (nowy) | `8fa9e4eef2ee986dac5c9c3db769d40660ec46e04bd7acb46a69214433da56d0` |
| `testy/test_6s5a_loader_own_fix_scheduler_host.cpp` (nowy) | `0289a110ce157debd03ef267fc9b12ca4672adc64e090af46c515959d17b417f` |
| `narzedzia/brb/mutanty_loader_own_fix.py` | `e053201f9d3de776741d2d2b8ae62f5dcde68b02b61c11c9f80530f1712724d6` |
| `docs/brb/faza-6-s-5a-loader-own-fix.md` | ten raport |

`git diff --stat`: 4 pliki, +547/−35, oraz 4 nowe pliki.

### 20.10 Zaktualizowany inwentarz commitu (do akceptacji; NIE wykonano)

```
jadro/fs/loader.cpp
jadro/bws/scheduler.cpp
jadro/bws/sprzatanie_procesu.h
testy/test_dzwieku_loader.cpp
testy/test_6s5a_loader_own_fix_struktura.py
testy/test_6s5a_loader_own_fix_scheduler.py
testy/test_6s5a_loader_own_fix_scheduler_host.cpp
narzedzia/brb/mutanty_loader_own_fix.py
docs/brb/faza-6-s-5a-loader-own-fix.md
```

Razem 9 plików: 7 z poprzedniego zakresu plus 2 nowe pliki testu produkcyjnej funkcji schedulera. Bez `.brb-build/`.

### 20.11 Pozostałe ograniczenia

1. Brak dowodu natywnego [N] dla skorygowanej implementacji. HOST PASS NIE JEST NATYWNYM PASS.
2. `PrzelaczKontekst` (asembler, przełączenie CR3/TSS) nie jest wykonywany na hoście; wykonano jego warunek wyboru.
3. Przy odmowie dla slotu w obcym stanie (nieosiągalnej) tożsamość nowego zasobu jest tylko w logu szeregowym.
4. Przy odmowie dla slotu rezerwacji (nieosiągalnej) ścieżka programu zostaje zablokowana do restartu.
5. Przypadek odmowy PMM przy zwalnianiu stosu: rekord schedulera wskazuje bazę stosu, a stan per ramka jest wyłącznie w rekordzie `stos_jadra.cpp`.
6. `test_wspolbieznosc.py` ma istniejący wcześniej błąd kompilacji części hostowej (§20.7).
7. Ograniczenia 2–6 z §16 obowiązują nadal (z wyjątkiem ograniczenia 2, częściowo usuniętego przez §20.5).

### 20.12 Werdykt

Wszystkie niezmienniki własności są ustalone:
- tożsamość nowego zasobu nie jest wymazywana także przy odmowie przejęcia;
- odmowa jest nieosiągalna przy poprawnym działaniu;
- zwolniony stos nie jest reprezentowany jako żywy;
- produkcyjna funkcja schedulera została wykonana i przetestowana mutacyjnie.

**READY FOR COMMIT** (po akceptacji właściciela).

Klasyfikacja F-RA1: „Production defect corrected — host and build verified; native validation not performed”. W-2 otwarte, poza zakresem. W11 PARTIAL. Faza 6-S.5a i ZT-12 otwarte.

NIEUDANE PRZEJĘCIE WŁASNOŚCI NIE MOŻE WYMAZAĆ TOŻSAMOŚCI ZASOBU. ZABLOKOWANY SLOT NIE JEST REKORDEM WŁASNOŚCI. ZWOLNIONY ZASÓB NIE JEST JUŻ ŻYWYM ZASOBEM. ATRAPA PASS TO NIE WYKONANIE FUNKCJI PRODUKCYJNEJ. NIEZNANE NIE JEST SUKCESEM.

---

## 21. Korekta spójności reapera (dyrektywa „BOUNDED REAPER OWNERSHIP CONSISTENCY CORRECTION”)

Stan wyjściowy: HEAD `9ee1a1c0…` (== origin), `scheduler.cpp` `d0fbaa12…` (stan z §20). Dowody w osobnym katalogu `.brb-build/6s5a-loader-own-fix-reaper/`. Inwentarze `7c525d6d…` (207) i `34058670…` (202) pozostały bez zmian.

### 21.1 Potwierdzone zachowanie wyboru w reaperze [K]

Przed korektą `posprzataj_zakonczone_procesy()` (`scheduler.cpp`):
- pomijała tylko `pid_biezacy` oraz rekordy z `!zasoby.oczekuje`;
- nie sprawdzała stanu slotu ani `blad_terminalny`;
- po udanym `SprzatanieProcesu::wykonaj` zerowała pola slotu (`sciezka_pliku`, `przestrzen_adresowa`, `kernel_rsp`, `baza_stosu_jadra`, `szczyt_stosu_jadra`), resetowała FPU/PCM i publikowała `PROCES_PUSTY`.

Ścieżka odmowy przejęcia z §20.3 celowo tworzy kombinację: slot `ZABLOKOWANY` z tożsamością nowego zasobu, a w rekordzie `oczekuje == true` ze starym zasobem. Tę kombinację reaper by przetworzył.

**Twierdzenie §20.3 „reaper go nie dotyka” nie było ustalone.** Test `sciezki_istniejace()` nie wykonywał reapera. Ustalenie właściciela jest trafne.

Rozróżnienie: przy poprawnym działaniu loadera ta kombinacja jest nieosiągalna (§20.2 — rekord PID przy slocie PUSTY jest zawsze wolny). Defekt dotyczy **obrony przed stanem niespójnym**: ścieżka zaprojektowana właśnie na ten przypadek nie mogła być zniweczona przez kolejny tick reapera.

### 21.2 Odtworzenie bazowe [H]

Rozszerzono istniejący test wykonawczy produkcyjnych fragmentów schedulera (`testy/test_6s5a_loader_own_fix_scheduler.py`):
- ekstrakcja obejmuje teraz **produkcyjny** `posprzataj_zakonczone_procesy`, `zglos_blad_terminalny_sprzatania`, `jawne_czekanie_sieci` oraz bajtowo identyczne deklaracje słabych hooków reapera;
- weryfikacja bajtowa zachowana; manifest `wyciag.sha256`;
- zastąpiono wyłącznie operacje zewnętrzne (hooki BWS/GUI/PCM/SHM, `VmmZniszczPrzestrzenProcesuSprawdzona`, `WirtualnyDoFizycznego`, `stos_jadra_zwolnij_sprawdzone`, `fpu_reset_process`, odczyt CR3), jako rejestratory wywołań per PID;
- logika wyboru, sprzątania i publikacji pochodzi z produkcyjnego kodu.

Przebieg na niepoprawionym `scheduler.cpp` `d0fbaa12…` (`reaper-baza-3`, rc=250 — oczekiwana porażka). Fixture: rezerwacja PID 6 (gen 61) `ZABLOKOWANY`, rekord `oczekuje` ze starą przestrzenią `0x…456000`, odmowa przejęcia przez produkcyjną `scheduler_rezerwacja_loadera_terminalna` z nową przestrzenią `0x…123000` w slocie, następnie 16 ticków reapera.

```
REAPER NIEDOZWOLONE SPRZATANIE pid=6 gen=61 stan 2->0 slot.przestrzen 0xffff800000123000->(nil) slot.stos 0x0->0x0
rekord.przestrzen 0xffff800000456000->(nil) rekord.oczekuje 1->0 zniszcz=1 (przestrzen 0xffff800000456000) stos=1 bws=1 pcm=1 shm=1 fpu=1
FAIL 159: std::memcmp(&slot, &tablica_procesow[pid], sizeof slot) == 0
```

Reaper wykonał na tej rezerwacji:
- sprzątanie BWS/PCM/SHM;
- zniszczenie starej przestrzeni;
- zwolnienie stosu Ring 0 dla PID;
- wymazanie tożsamości nowej przestrzeni ze slotu;
- publikację `PROCES_PUSTY` dla zablokowanej rezerwacji — slot wróciłby do puli.

Zachowane dowody:
- `baza-3/`: `scheduler.przed-korekta.cpp` `d0fbaa12…`, `test_host.przed-korekta.cpp` `bd161855…`, `test.przed-korekta.py` `c87ef7b2…`, log `reaper-baza-3.obciazenie.log` `ecacb49a…`;
- `baza-1/` i `baza-2/` — te same porażki (`FAIL 147`/`159`), bez wydruku diagnostycznego (pierwszy z ostrzeżeniami `-Waddress` od zastępstw testu, drugi z wydrukiem utraconym przez buforowanie stdout przy `abort()`).

Jedno wcześniejsze polecenie zawisło na mojej zbędnej konstrukcji `cmp <(cat)` przed uruchomieniem uruchamiacza; przerwano je i nie utworzyło żadnych plików.

### 21.3 Analiza legalnych przejść stanu sprzątania [K]

| Ustawienie `oczekuje = true` | Stan slotu publikowany | Synchronizacja |
|---|---|---|
| `zakoncz_aktualny_proces` (proces bieżący) | `KONCZACY` zaraz po zapisie rekordu | `cli`; reaper pomija `pid_biezacy` i działa w kontekście timera |
| `zazadaj_zakonczenia_impl`, decyzja `Zakoncz` | `KONCZACY` | IRQ off |
| `zazadaj_zakonczenia_impl`, decyzja `JuzWTrakcie` | slot już `KONCZACY` | IRQ off |

Kasowanie `oczekuje`:
- reaper po sukcesie (→ PUSTY);
- reaper po błędzie (`blad_terminalny = true`, slot zostaje `KONCZACY`).

`przejmij` wymaga `!oczekuje && !blad_terminalny` i ustawia `oczekuje = false`. Inicjalizacja zeruje rekordy.

Wniosek: **każdy legalny rekord oczekujący widziany przez reaper ma slot `KONCZACY` i `blad_terminalny == false`.** Reaper działa w przerwaniu timera, więc nie widzi stanów przejściowych (zapis rekordu i publikacja `KONCZACY` są przy IRQ off). Jedynym wołającym reapera jest funkcja przełączania kontekstu (`scheduler.cpp`, wywołanie z `pid_biezacy`); `bws_nowoczesne.cpp:920` tylko o tym wspomina w komentarzu.

### 21.4 Minimalna korekta (`jadro/bws/scheduler.cpp`)

Po istniejącym `if (!zasoby.oczekuje) continue;` dodano:

```cpp
const int stan_slotu = odczytaj_stan_procesu(tablica_procesow[pid]);
if (zasoby.blad_terminalny || stan_slotu != PROCES_KONCZACY) {
    zglos_niespojnosc_sprzatania(pid, stan_slotu, zasoby);
    continue;
}
```

- Niespójny rekord nie jest sprzątany, czyszczony ani nadpisywany; slot nie jest modyfikowany ani publikowany jako PUSTY; stos i przestrzeń nie są zwalniane.
- `zglos_niespojnosc_sprzatania` (`noinline, cold`) zapisuje **jeden** log na PID: `[SPRZATANIE] REKORD NIESPOJNY pid= gen= stan= blad_terminalny= - pominiety, zasoby niezwolnione`. Pilnuje tego statyczna flaga `g_niespojnosc_sprzatania_zgloszona[MAKS_PROCESOW]`, która nie jest kasowana, bo taki slot nigdy nie wraca do puli. Log nie powtarza się co tick.
- Rekordy terminalne (`oczekuje == false`) są pomijane jak dotąd, bez logu.
- Bez nowego rejestru, bez nowych stanów, bez automatycznego odzyskiwania i bez fail-stop. ABI bez zmian (S15).

### 21.5 Wyniki wykonawcze [H]

Po korekcie (`reaper-po-1`, regresja `reaper-regresja-2`): **PASS — 17 scenariuszy (9 przejęcia + 8 reapera), 327 sprawdzeń**, 27 fragmentów bajtowo identycznych ze źródłem `8466b3e9…`.

| Scenariusz produkcyjnego reapera | Wynik |
|---|---|
| R1 poprawny proces: produkcyjne `zazadaj_zakonczenia_impl` → `KONCZACY` + rekord; proces bieżący pominięty; sprzątanie do PUSTY (1 zniszczenie właściwej przestrzeni, 1 zwolnienie stosu, BWS, FPU, wyzerowane pola i rekord); brak ponownego sprzątania w kolejnych tickach | PASS |
| R2 błąd zwolnienia stosu → `BladTerminalny`, jeden log; rekord terminalny nie jest ponawiany (8 ticków, zero operacji, bez logu) | PASS |
| R3 niespójność ×2 (stos zwolniony / zachowany): `ZABLOKOWANY` + `oczekuje` + odmowa przejęcia; 16 ticków: slot i rekord bajtowo bez zmian, tożsamość nowej przestrzeni w slocie, stary rekord nietknięty, zero zwolnień, nie PUSTY i nie GOTOWY, PID/generacja stałe, nieuruchamialny, dokładnie jeden log | PASS |
| R4 `oczekuje` przy stanach 0/1/2/3/4/5: nieprzetwarzany, jeden log | PASS |
| R5 `KONCZACY` + `oczekuje` + `blad_terminalny`: nieponawiany, jeden log | PASS |
| R6 rekord terminalny loadera (udane przejęcie): 16 ticków bez zmian i bez logu | PASS |
| R7 slot niespójny obok poprawnego: poprawny sprzątnięty do PUSTY, niespójny bajtowo bez zmian | PASS |

### 21.6 Mutanty ukierunkowane [H]

Kampania `reaper-mutanty-1` (lustro `reaper-lustro-1` w osobnym obciążeniu; szczyt 637 MiB):
- bazy T/H/S/P PASS;
- **18/18 wykrytych** (M1–M14 jak w §20.7 oraz nowe):

| Mutant | Wykryty przez |
|---|---|
| M15 usunięcie bramki | P |
| M16 bramka bez warunku stanu | P |
| M17 bramka bez warunku `blad_terminalny` | P |
| M18 log niespójności co tick | P |

`wynik.json` `a50c7ceb…`. Kampania obejmuje wyłącznie pliki tej korekty.

### 21.7 Regresje skupione [H]

`reaper-regresja-2` (szczyt 628 MiB, swap 0, `oom` 0): **9/9 PASS**.

| Krok | Wynik |
|---|---|
| `test_dzwieku_loader` trace=0 / trace=1 | 64 scenariusze, 13 668 614 / 13 668 619 sprawdzeń; **1197 etapów wycofania BUR v2 PASS w obu** |
| wariant bez hooka | 8 / 331 991 |
| `test_zakonczenie_procesu_host` (logika zakończenia/sprzątania) | 4063 sprawdzenia, 0 błędów |
| produkcyjny scheduler i reaper | 17 / 327 |
| struktura LOADER-OWN-FIX | 22/22 |
| struktura BSR2 (czyta `scheduler.cpp`) | 24/24 |
| `test_wspolbieznosc.py` | statyczny audyt 8/8; jedyny FAIL to istniejący wcześniej `host_kompilacja` (`storage_format.h`), poza zakresem, nienaprawiany; krok sprawdza, że to jedyny błąd |
| brak nowych ostrzeżeń hosta | PASS |

Przebieg `reaper-regresja-1` jest **NIEWAŻNY**: błąd mojego skryptu w kroku kontrolnym `test_wspolbieznosc` (`$(grep -c)` w cudzysłowie podwójnym rozwijany przed utworzeniem pliku). Wynik samego testu był identyczny; pozostałe kroki przeszły. Opis w `regresja-1.NIEWAZNY.txt`.

Wcześniejsze wyniki (§11, §20.7) pochodzą z poprzednich wersji źródeł i nie są tu przypisywane obecnej wersji.

### 21.8 Budowa produkcyjna [B]

Budowa:
- izolowane drzewo `reaper-wypakuj-1`: 2190 plików, 0 `.o`, nakładka 8;
- `x86_64-linux-gnu-g++-13`, `make -j1`: rc=0, 3:05, RSS 340 MiB, szczyt 405 MiB;
- audyt stosu rc=0;
- drzewo budowy i lustro mutacji bajtowo identyczne z drzewem roboczym.

| Artefakt (końcowy stan źródeł) | SHA-256 | Rozmiar |
|---|---|---|
| `.brb-build/6s5a-loader-own-fix-reaper/prod/prod-6s5a-lof3.elf` | `f93a02eac31f6ee692bd1ac0b00702840c12e344b77e9206deef7df5d9f16bfb` | 15 003 736 B |
| `.brb-build/6s5a-loader-own-fix-reaper/prod/prod-6s5a-lof3.stripped` | `b988d35f577919b468a776694311156153b3120d632e582b17719d7ab23578d0` | 9 623 024 B |

Zachowane, ale nieaktualne względem końcowych źródeł:
- `lof`: `3cc6e01e…` / `602c9067…`;
- `lof2`: `037f0bb1…` / `2c072ee8…`.

`reaper-weryfikacja-1`: **15/15 PASS**.

| Kontrola | Wynik |
|---|---|
| S1–S5 linkowanie i symbole | PASS |
| S6 słabe hooki | 47 / 196 / 0 błędów |
| S7 brak haków hosta | PASS |
| S8 napisy retencji, odmowy i niespójności reapera | obecne |
| S9 ostrzeżenia | identyczne z GPU-SAFE (29) |
| S10 budżet stosu | największa ramka 5536 B, bez różnic względem `lof2` dla `uruchom_program_z_pliku_impl`, `scheduler_rezerwacja_loadera_terminalna` i funkcji przełączania kontekstu; funkcja timera z wcielonym reaperem 224 B (bez zmian); `zglos_niespojnosc_sprzatania` 288 B (zimna, najwyżej raz na PID) |
| S11 granica obrazu | PASS, `__kernel_end` 0xdd6000, margines 172 032 B |
| S12 pula PT | `maks_pt` 8, brak odrzuceń |
| S13 W^X | 124 / 0 |
| S14 R1B | PASS=201 |
| S15 ABI | bez zmian |

Integralność (`reaper-historia-1`):

| Inwentarz | Wynik |
|---|---|
| `loader-own-r` | 22/22 |
| V6-OBS-R natywna | 507/507 |
| LOADER-OWN-FIX | 200/200 stabilnych (+2 udokumentowane samoodnoszące się) |
| LOADER-OWN-FIX-FINAL (`7c525d6d…`) | 207/207 |

Inwentarz tego etapu: `.brb-build/6s5a-loader-own-fix-reaper/tozsamosci-loader-own-fix-reaper.sha256`. Bez luster źródeł (`prod-src/`, `mutanty/lustro/`) i **bez katalogu przebiegu samego inwentarza** (`historia-2/`), więc bez logów zapisywanych w trakcie; zweryfikowany po utworzeniu: 302 wpisy, SHA-256 `be17d8b3a909559c1dd0c5193c09b8af40da992579fb6e70a2e7e1f453d7035e`.

### 21.9 Końcowe tożsamości źródeł

| Plik | SHA-256 |
|---|---|
| `jadro/fs/loader.cpp` | `85e1278ff789914016865e94482a5c66b51bfc0913f893ad4f9b648d34598eaf` |
| `jadro/bws/scheduler.cpp` | `8466b3e9ea79470e9f5fdb1003dfee8dac7e2fd5b0bff1ba7b21e006b8e29028` |
| `jadro/bws/sprzatanie_procesu.h` | `cba740e876c29991bbd803a68afe917de98c44b981e0479d3342f5fd42e75e8b` |
| `testy/test_dzwieku_loader.cpp` | `d4410edec4279e6dabcbd0c81795917747ca0d178b2ab479ee1c295c6fc3ff62` |
| `testy/test_6s5a_loader_own_fix_struktura.py` | `967dd22fd0934b9a07889311f10f13474e23fb0a6eb5a751a83c50a01f8094a1` |
| `testy/test_6s5a_loader_own_fix_scheduler.py` | `a945623ee0cdafe8dc457b15184223a453847b8d9bb04fc823fc0da8745d5022` |
| `testy/test_6s5a_loader_own_fix_scheduler_host.cpp` | `5bcb2ebd2343df63d95473a56378ccccb5619752f93786994c2670179e6fd3cc` |
| `narzedzia/brb/mutanty_loader_own_fix.py` | `cc9f398b1084217d58fb310268a4db3d305c82b5554c8b4518c0a7ec58555632` |
| `docs/brb/faza-6-s-5a-loader-own-fix.md` | ten raport |

`git diff --stat`: 4 pliki, +578/−35, oraz 5 nowych plików (w tym ten raport).

### 21.10 Zaktualizowany inwentarz commitu (do akceptacji; NIE wykonano)

```
jadro/fs/loader.cpp
jadro/bws/scheduler.cpp
jadro/bws/sprzatanie_procesu.h
testy/test_dzwieku_loader.cpp
testy/test_6s5a_loader_own_fix_struktura.py
testy/test_6s5a_loader_own_fix_scheduler.py
testy/test_6s5a_loader_own_fix_scheduler_host.cpp
narzedzia/brb/mutanty_loader_own_fix.py
docs/brb/faza-6-s-5a-loader-own-fix.md
```

Bez zmian względem §20.10: 9 plików; zmieniła się zawartość `scheduler.cpp`, testu schedulera i narzędzia mutacji. Bez `.brb-build/`.

### 21.11 Pozostałe ograniczenia

1. Brak dowodu natywnego [N]. HOST PASS NIE JEST NATYWNYM PASS.
2. Funkcja przełączania kontekstu (asembler, TSS, CR3), która woła reaper, nie jest wykonywana na hoście; wykonano sam reaper i warunek wyboru.
3. Kroki sprzątania BWS/GUI/PCM/SHM i VMM są w teście rejestratorami; ich własna poprawność jest pokryta testami z §11 (niezmienione pliki).
4. Rekord niespójny i zasoby pozostają przypisane do restartu (brak automatycznego odzyskiwania — zgodnie z zakresem).
5. Ograniczenia §20.11 (pkt 3–6) obowiązują nadal.

### 21.12 Werdykt

Luka spójności reapera jest zamknięta:
- rezerwacja zablokowana nie jest sprzątana jak proces kończący;
- przypisanie zasobu przetrwa kolejne cykle sprzątania;
- rekord niespójny nie upoważnia do zwolnienia pamięci;
- poprawne sprzątanie działa bez zmian.

**READY FOR COMMIT** (po akceptacji właściciela).

F-RA1: „Production defect corrected — host and build verified; native validation not performed”. W-2 otwarte. W11 PARTIAL. Faza 6-S.5a i ZT-12 otwarte.

ZABLOKOWANA REZERWACJA NIE MOŻE BYĆ SPRZĄTANA JAK PROCES KOŃCZĄCY. PRZYPISANIE ZASOBU MUSI PRZETRWAĆ KOLEJNE CYKLE SPRZĄTANIA. NIESPÓJNY REKORD NIE JEST UPOWAŻNIENIEM DO ZWOLNIENIA PAMIĘCI.
