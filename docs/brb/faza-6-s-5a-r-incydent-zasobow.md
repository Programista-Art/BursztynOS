# Faza 6-S.5a-R — incydent zasobów (systemd-oomd, 2026-12-04 10:35:00)

Data: 2026-12-04. Gałąź `feature/bootloader`, HEAD `b26a61f0c8ad8d5692d349fcd2cb9fbea3708fcc`. Kamień **wyłącznie
dochodzeniowy (tylko odczyt)**: bez kompilacji, ISO, QEMU, kampanii mutacji, zmian kodu, commitów. Drzewo robocze
zachowane bez zmian (9 zmodyfikowanych plików śledzonych, 3 nieśledzone; dodany tylko ten dokument). **ZT-12 pozostaje
otwarte.** Czasy lokalne (CET, UTC+1).

Źródła: `journalctl` (systemd-oomd, systemd --user), sysstat `sa04`, znaczniki czasu plików (`stat`, ns), artefakty
`.brb-build/6s5a/`, plik wyjścia zadania w tle `bs0fn9yca.output`, ograniczone odczyty (`tail`/`sed -n`/`grep`)
transkryptu przerwanej sesji `8c6fbb51-40dc-4d4c-9c4e-a380b0dfbbbd.jsonl`. Uwaga: przerwana sesja to `8c6fbb51…`,
a nie `a9e93a8c…` (ten transkrypt kończy się 2026-12-03 21:10).

## 1. Potwierdzona oś czasu

| Czas | Zdarzenie | Dowód |
|---|---|---|
| 10:17:38 | zachowane zaakceptowane jądro b26a61f (`zaakceptowane/`) | mtime, SHA-256 (§2) |
| 10:19:00–10:19:14 | edycje produkcyjne warunku (vmm_odmapowanie_shm.h, pamiec.h, shm_obiekty.inc, sprzatanie_procesu.h, kernel.cpp) | mtime |
| 10:21:05 | test hosta SHM: `[6S4] asercje ok=1134 fail=0 naruszenia_zwolnien=0` | transkrypt 09:21:05Z; binarium `host/test-6s4` 10:21:05 |
| 10:22:59 | kampania C++ `mutanty_6s4.py`: 21/21 | `mutanty-6s5a.json` (identyczny z kopią w `warunek/`) |
| 10:23:05–10:23:42 | budowa prod. GCC 13 (**`make -j3`**), `prod/prod-6s5a.{elf,stripped}` | `prod-budowa.log`, transkrypt |
| 10:23:53–10:24:17 | regresje hosta | logi `host/*.log` |
| 10:28:08 | **zmiana tylko komentarza** w `vmm.cpp`; przebudowa 10:28:10, stripped nadal `058cc2b0…` | transkrypt; `p2.str` zweryfikowany dziś |
| 10:28:47 | raport warunku `faza-6-s-5a-warunek-tozsamosc-ramki-shm.md` | mtime |
| 10:30:46 | dopisanie audytora ramek do `audyt_tablic.py` (369 linii, tylko dopisanie); atrapa 4C-S2: 12 PASS / 0 FAIL | transkrypt |
| 10:31:21 | dalsza edycja `audyt_tablic.py` (sekcja 6-S.5a) | mtime, transkrypt |
| 10:32:31–10:33:16 | testy fikstur audytora: dwa przebiegi z FAIL, poprawki fikstur, potem **`[6S5A-AUDYTOR] fikstury ok=87 fail=0`** | transkrypt 09:33:16Z |
| 10:33:48 | start kampanii: `python3 -I narzedzia/brb/mutanty_audytora_6s5a.py … 2>&1 \| grep -v ": WYKRYTY"` w **scope agenta**, przejęta jako zadanie w tle `bs0fn9yca` | transkrypt (ostatni zapis 10:33:48), katalog zadań |
| 10:33:48.2 → 10:34:20.0 | utworzone katalogi `oryginal`, A1 … A26 (co ok. 1,2–1,3 s) | `stat` |
| 10:34:21.31 | utworzony `A27-PS-w-PML4-tolerowany/audyt_tablic.py`; 10:34:21.34 skompilowany `.pyc` (moduł zaimportowany) | `stat` |
| 10:35:00.002 | systemd-oomd: presja `user@1000.service` **81,19% > 50% przez > 20 s**; zabity `brb-claude.scope` (6 procesów), wynik `oom-kill`; scope: szczyt 2,6 G, szczyt swapu 512 M; PSI scope avg10 80,21 / avg60 31,80, stall łącznie 25 s | journal |
| 10:40:11 | sysstat: MemAvailable ≈ 3,55 GiB, swap użyty 74 MiB (po incydencie) | `sar -r -S` |

Sysstat próbkuje co 10 min: **brak próbki hosta z okna 10:34–10:35** (MemAvailable hosta w chwili incydentu: NIEZNANY).
Limity scope agenta (odczyt dziś, ta sama jednostka): `MemoryHigh=2560M`, `MemoryMax=3G`, `MemorySwapMax=512M`;
polityka oomd na `user@1000.service`: `ManagedOOMMemoryPressure=kill`, próg 50%.

## 2. Zweryfikowana ukończona praca (warunek SHM)

Skróty policzone dziś przez `skrot_zasobooszczedny.py`:

| Artefakt | SHA-256 | Zgodność z raportem |
|---|---|---|
| `prod/prod-6s5a.stripped` | `058cc2b0055cbb2e95c9dd47f11cc6ae1e995cf297181b63541548d2da276e3b` | TAK |
| `prod/prod-6s5a.elf` | `87a6b99b…5572b` | TAK |
| `zaakceptowane/prod-b26a61f.stripped` | `275932ed38b846ed6fa490f60360cd1d45ee701cd8b54976760042ca73ffed9a` | TAK (nienaruszony) |
| `zaakceptowane/prod-b26a61f.elf` | `203e0247…4eaa0` | TAK |
| `jadro/mm/vmm_odmapowanie_shm.h`, `jadro/bws/shm_obiekty.inc` | `c65b7155…`, `8444aade…` | TAK |
| `system_operacyjny.bin` (katalog główny, 10:28:10) | `6f56980f…7be15` | ≠ `prod-6s5a.elf`: oczekiwane, bo przebudowa po zmianie komentarza przesuwa numery linii w `-g`. Stripped tej przebudowy (`p2.str`) = `058cc2b0…`, zweryfikowane dziś |

Wyniki testów zgodne z utrwalonymi dowodami:

| Wynik | Dowód utrwalony | Aktualność względem drzewa |
|---|---|---|
| SHM host 1134/0 | **tylko transkrypt** (brak pliku logu) | test 10:21:02 i produkcja (≤ 10:19:14) poprzedzają przebieg; późniejsza zmiana w `vmm.cpp` dotyczy tylko komentarza → aktualny |
| mutacje C++ 21/21, 0 przeżyłych | `mutanty-6s5a.json` | aktualny |
| K15 689/0, zakończenie 4063/0, synchronizacja VMM 10752/0, zakres 113/0, punkt zwrotu 34/0, R1A 507/0, R1B 195/0, 4C-S-WX 124/0 | `host/*.log` | aktualne (produkcja zmieniona potem tylko w komentarzu) |
| atrapa audytora 4C-S2 12/0 | log 10:23:56 i transkrypt 10:30:46 | **NIEPOTWIERDZONY** dla bieżącego `audyt_tablic.py`, zmienionego o 10:31:21. Diff względem HEAD to wyłącznie dopisanie (`@@ -279,0 +280,369 @@`), więc istniejące funkcje 4C-S2 są tekstowo nietknięte, ale przebiegu po 10:31:21 nie ma |
| budowa prod. GCC 13 | `prod-budowa.log` rc=0 | wykonana z `-j3`, nie `-j1` |

## 3. Praca przerwana

- **Testy hosta audytora** (`testy/test_audyt_ramek_6s5a.py`): ostatni przebieg 10:33:16 → `ok=87 fail=0`
  na bieżących wersjach (test 10:33:14, moduł 10:31:21). Dowód **tylko w transkrypcie**, bez utrwalonego logu.
  Przebieg ORYGINAL w kampanii (10:33:48) nie zostawił wyniku.
- **Kampania mutacji audytora: NIEUKOŃCZONA.** Runner trzyma wyniki w liście w pamięci i zapisuje JSON
  (`.brb-build/6s5a/mutanty-audytora.json`) dopiero po wszystkich mutantach. **Pliku nie ma.**

## 4. Rzeczywisty postęp kampanii (ORYGINAL + 28 mutantów)

Wnioskowanie z kolejności: `uruchom()` usuwa i tworzy katalog mutanta przed jego testem, a pętla jest sekwencyjna.
Utworzenie katalogu *n+1* dowodzi, że **wrócił** podproces mutanta *n* (z dowolnym wynikiem, także LIMIT/WYJĄTEK).
Nie dowodzi to, jaki był wynik.

| Mutant | Stan | Wynik |
|---|---|---|
| ORYGINAL | zakończony | **NIEZNANY** (runner nie drukuje wiersza ORYGINAL) |
| A1, A2 | zakończone | **NIEZNANY** |
| **A3-NX-tylko-z-liscia** | zakończony | **PRZEŻYŁ** (wiersz w `bs0fn9yca.output`) |
| **A4-HHDM-autoryzowany-liczbowo** | zakończony | **PRZEŻYŁ** (wiersz w `bs0fn9yca.output`) |
| A5 … A26 | zakończone (A26 do 10:34:21,3) | **NIEZNANY** |
| **A27-PS-w-PML4-tolerowany** | **PRZERWANY** (uruchomiony ok. 10:34:21; brak powrotu) | brak; **nie wykryty** |
| A28-tablica-na-dwoch-poziomach-tolerowana | **NIEURUCHOMIONY** | brak |

Wyjście kampanii filtrowano `grep -v ": WYKRYTY"`, więc brak wiersza oznaczałby WYKRYTY tylko przy pewności, że
grep opróżniał bufor po każdej linii. Tego nie ustalono: ostatni zapis pliku nastąpił o 10:33:55,1, czyli 0,4 s po
starcie A5 (10:33:54,7). Dlatego A1, A2 i A5–A26 mają stan **NIEZNANY**, a nie WYKRYTY. Niezależnie od reszty
kampania **nie spełniłaby** własnego kryterium (`przezyle == 0`): A3 i A4 przeżyły. Przyczyna (luka fikstur czy
mutant równoważny) nie jest przeanalizowana.

## 5. Przyczyna presji pamięci

**Atrybucja na poziomie procesu: NIEDOSTĘPNA.** oomd raportuje tylko cgroup. Brak atop, psacct i próbki sysstat z
okna incydentu, a w scope nie działał strażnik zasobów. **Przyczyna dokładna formalnie: NIEZNANA.**

Mechanizm wykazany analitycznie, bez uruchamiania:

1. Fikstura F13a (`testy/test_audyt_ramek_6s5a.py:244`) ustawia `s.t[k2][5] = 0x9000 | P | PS`, czyli wpis PML4
   z bitem PS.
2. Oryginał (`audyt_tablic.py:399`) zgłasza `zle-sformatowany` i robi `continue`. Mutant A27 zastępuje warunek
   przez `if False:`.
3. Wpis trafia wtedy do gałęzi liścia (`:402`) z `rozmiar = 1 << 39` (512 GiB), `pa = 0`. Nie ma U, VA leży poza
   HHDM i tożsamością, więc klasa to `jadro-dynamiczne`, niebezpośrednia.
4. Pętla rozliczenia (`:533`) `for f in range(pa >> 12, (pa + rozm) >> 12)` przechodzi **2^27 = 134 217 728 ramek**.
   Dla każdej wstawia klucze do `liczone` i `logiczne_ramek` (słowniki). Bez NX dochodzi `exe.add(f)`, a przy W także
   `zap`. Słownik ze 134 mln kluczy int przekracza kilka GiB, a limit to `MemoryHigh` 2,5 GiB.
5. Zgodność z obserwacją: start A27 o 10:34:21; ok. 14–19 s narastania do `MemoryHigh` (dławienie, odzysk, wypełnienie
   `MemorySwapMax` 512 M, szczyt swapu = limit); ponad 20 s presji rodzica > 50%; zabicie o 10:35:00. Szczyt scope
   2,6 G mieści się między `MemoryHigh` (2,5 G) a `MemoryMax` (3 G). Ponieważ dławienie memory.high nie zabija, presja
   rosła aż do interwencji oomd.

Przegląd runnera (`mutanty_audytora_6s5a.py`) pod kątem wskazanych przyczyn:

| Kandydat | Ustalenie |
|---|---|
| współbieżne podprocesy | **nie**: `subprocess.run` sekwencyjnie, jeden naraz |
| nieograniczony stdout/stderr | `capture_output=True` **bez limitu**, ale fikstury drukują mało; w incydencie nieistotne (brak dowodu dużego wyjścia) |
| akumulacja wyników w pamięci | **tak**, lista `wyniki`, ale mała (≤ 29 słowników); brak trwałego zapisu przyrostowego **spowodował utratę wyników**, nie presję |
| duże obiekty między mutantami | **nie**: każdy mutant w osobnym procesie |
| rozwijanie dużych stron w ramki 4 KiB | **TAK, przyczyna wiodąca**: `audytuj_ramki` rozwija każdy liść na ramki 4 KiB w słownikach i zbiorach, bez limitu; liść 512 GiB = 2^27 wpisów. Ten sam wzorzec dotyczy liści 1 GiB (2^18 wpisów, akceptowalne) |
| nieograniczone pamięci podręczne tablic | nie stwierdzono w fiksturze (tablice w słowniku fikstury) |
| brak sprzątania podprocesów | `timeout=120` z `subprocess.run` zabija dziecko po upływie czasu, ale **120 s > czas do interwencji oomd (~39 s)** |
| rozmiar fikstur | małe; problem wynika z interpretacji wpisu przez mutanta, nie z rozmiaru fikstury |
| limit pamięci podprocesu | **brak** (`RLIMIT_AS` ani osobny scope) |

Ryzyko otwarte: nie oceniono, czy A28 (`if False` dla tablicy na dwóch poziomach) albo inne mutanty mogą
doprowadzić do podobnego rozwinięcia. Dopóki nie ma limitów, trzeba to traktować jako możliwe.

## 6. Luki pokrycia strażnika zasobów

`straznik_zasobow_6r.py` (Fazy 6-R/8-R0-H) działał poprawnie w sesjach QEMU. W incydencie **nie działał wcale**
(ostatnie logi strażnika: `.brb-build/6s4r/…` z 09:15–09:16).

1. **Cykl życia związany z QEMU**: czeka na scope testową i kończy pracę po jej zniknięciu. Budowy, testy hosta i
   kampanie mutacji nie są monitorowane.
2. **Działa w scope agenta**: agenta wyznacza z `/proc/self/cgroup`, więc oomd zabija go razem z agentem, a jego
   pamięć obciąża agenta.
3. **Jedyna akcja to SIGTERM/SIGKILL `qemu-system-*`**. Uciekające obciążenie w scope agenta (np. podproces Pythona)
   nie ma reakcji. Zdarzenia scope agenta tylko zatrzymują QEMU.
4. **Nie monitoruje presji `user@1000.service`**, czyli wielkości, na którą reaguje oomd (50% / 20 s). Monitoruje
   PSI hosta (`/proc/pressure/memory`), które może pozostawać niskie przy dławieniu jednego cgroup.
5. Brak `memory.swap.current` i `memory.swap.events` scope agenta. Wypełnienie swapu do 512 M było sygnałem
   wyprzedzającym.
6. Brak kontroli wstępnej przed obciążeniami innymi niż QEMU. Próg 4096 MiB istnieje tylko w `sesja_6s4.py` i
   `rozruch_8r0.py`.

## 7. Proponowane minimalne korekty infrastruktury (NIE wdrożone)

**K1. Rozszerzenie istniejącego strażnika, bez nowego.** `straznik_zasobow_6r.py` dostaje tryb ogólny
`--scope-obciazenia NAZWA` (dowolne obciążenie, nie tylko QEMU) i jawny `--scope-agenta ŚCIEŻKA` (zamiast
`/proc/self/cgroup`). Progi 6-R pozostają bez zmian. Dochodzą próbki i progi **wcześniejsze niż oomd**:
- PSI `user@1000.service/memory.pressure` some avg10 ≥ 30 przez ≥ 5 s (oomd: 50% przez 20 s);
- `memory.current` scope agenta lub obciążenia ≥ 90% `memory.high`, przez ≥ 3 s;
- `memory.swap.current` ≥ 50% `memory.swap.max` (agent albo obciążenie);
- przyrosty `memory.events` (high/max/oom/oom_kill) i `memory.swap.events` obu scope;
- dotychczasowe MemAvailable hosta, PSI hosta, tempo swapu i puls;
- czas życia procesów obciążenia (`cgroup.procs`, start i koniec PID).

Akcja: **wyłącznie** zakończenie scope obciążenia (`cgroup.kill` tej jednej cgroup albo SIGTERM i po 10 s SIGKILL
jej PID-ów), znacznik `PRZERWANO` ze stanem BLOCKED. Strażnik nigdy nie dotyka scope agenta ani procesów spoza
scope obciążenia.

**K2. Strażnik poza scope agenta.** Uruchamiany jako osobna jednostka użytkownika, np.
`systemd-run --user --unit=brb-straznik-<id> -p MemoryMax=64M …`, poza `brb-claude.scope`. Ma mały ślad pamięci i
nie dzieli losu agenta. Bez zmian konfiguracji oomd i bez zwiększania limitów.

**K3. Obciążenia w osobnym scope z twardym limitem i bez swapu.** Każda budowa, test hosta i kampania przez
`systemd-run --user --scope --unit=brb-obc-<id> -p MemoryHigh=… -p MemoryMax=… -p MemorySwapMax=0`, z limitem
**poniżej** dotychczasowego budżetu agenta (propozycja: kampania Pythona 1G/1.25G, budowa `-j1` 1.5G/2G). Przy
`MemorySwapMax=0` przekroczenie kończy się szybkim OOM jądra **wewnątrz** cgroup obciążenia, bez długiej presji
dławienia i swapu, którą widzi oomd. Swap i limity agenta pozostają bez zmian.

**K4. Runner mutacji (`mutanty_audytora_6s5a.py`, wzorzec także dla `mutanty_6s4.py`)**:
- `preexec_fn` z `resource.setrlimit(RLIMIT_AS, 768 MiB)` i `timeout=30 s`; `MemoryError` lub limit →
  stan `LIMIT_PAMIECI`, **niepoliczony**, nigdy WYKRYTY;
- stdout i stderr do pliku w katalogu mutanta (nie `capture_output`); runner strumieniowo liczy linie `FAIL` i
  czyta ogon (≤ 64 KiB);
- trwały dziennik JSONL z `fsync`. Przed testem: rekord `START`. Po teście: rekord końcowy `WYKRYTY`, `PRZEZYL`,
  `WYJATEK`, `LIMIT`, `LIMIT_PAMIECI` albo `INFRASTRUKTURA`. `START` bez rekordu końcowego oznacza **PRZERWANY**,
  brak rekordu **NIEURUCHOMIONY**;
- klucz punktu kontrolnego: SHA-256 `audyt_tablic.py` (oryginału), pliku fikstur, runnera, krotki mutanta
  (nazwa, wzorzec, zamiana) oraz wersja Pythona. Wznowienie pomija mutanta tylko przy rekordzie końcowym
  z identycznym kluczem. Każda zmiana źródła unieważnia wynik;
- drukowanie wszystkich wyników, bez `grep -v`.

**K5. Decyzja projektowa (nie infrastruktura) do podjęcia przed ponowną kampanią.** Rozliczanie ramek w audytorze
jest O(liczba ramek 4 KiB liścia). Do rozważenia: rozliczanie przedziałami albo jawne odrzucenie liścia większego
niż 1 GiB jako `zle-sformatowany` (obrona w głąb niezależna od kontroli `:399`). Bez tego A27 przy K4 da
`LIMIT_PAMIECI` (niepoliczony), a kampania nie osiągnie 0 niepoliczonych. Zmiana audytora to zmiana narzędzia
dowodowego, więc wymaga własnej akceptacji.

## 8. Przegląd warunku SHM: wycofanie `shm_map` (`shm_obiekty.inc:149–165`)

Stan faktyczny (kod, bez uruchamiania):
- Pętla mapowania wywołuje `VmmMapujStroneWspoldzielona` (`vmm.cpp:2548`). Pod jedną `BlokadaVMM` funkcja
  **odmawia, gdy VA jest już zmapowany** (`sprawdz_mapowanie(...).obecna`), i dopiero wtedy tworzy liść
  `(pa & MASKA_ADRESU_4K) | flagi`. `MASKA_FLAG_LISCIA_4K` zawiera `PTE_SHARED`, więc liść ma `P|U|SHARED` i ramkę
  `o->fizyczne[i]`.
- Wycofanie obejmuje tylko indeksy `0 … mapped-1`, czyli strony, które **ta transakcja** utworzyła po stwierdzeniu
  braku mapowania. Strona `mapped`, na której nastąpiła porażka, **nie jest wycofywana**. Jeśli porażką był
  istniejący liść, to ten **niezwiązany, wcześniej istniejący liść jest zawsze nietknięty**. Rozróżnienie wynika
  z kolejności, nie z porównania ramek. Porównanie ramek (6-S.5a) dodatkowo chroni przed usunięciem liścia innej
  ramki.
- `VmmOdmapujStroneWspoldzielona` zwraca `true` tylko dla `Usuniety`. Wynik jest ignorowany (`(void)`).
  Przy `Brak` nic nie zostaje zmapowane, co jest nieszkodliwe. Przy **`Blad`** liść zostaje: `return 0`, rekord
  `mapy[slot]` **nie powstaje**, `o->mapowania` **nie rośnie**. Zostaje wtedy mapowanie utworzone przez nieudaną
  transakcję **bez rekordu własności**.
- Skutek takiego osieroconego liścia: sprzątanie procesu (`shm_odmapuj_procesu`) iteruje tylko po rekordach, więc
  liść nie zostanie usunięty ścieżką SHM. Po zwolnieniu obiektu SHM jego ramka wróciłaby do PMM, a w przestrzeni
  procesu nadal byłby liść U, czyli potencjalny use-after-free. Audytor wykryłby to jako `shm-lisc-bez-rekordu`.
- **Osiągalność `Blad` dla liścia własnej transakcji**: przy spójnym stanie wymaga zmiany liścia albo struktur
  pośrednich (U, PS) między mapowaniem a wycofaniem, albo zmiany CR3. Każde wywołanie bierze `BlokadaVMM`
  oddzielnie, więc między stronami blokada jest zwalniana. **Nieustalone**, czy inny kontekst (wątek tej samej
  przestrzeni, wymuszone zakończenie BWS 97 w trakcie syscallu, przerwanie) może w tym oknie zmienić te tablice.
  Nie znaleziono takiej ścieżki, ale też nie wykluczono jej formalnie.

Wniosek: przy obecnym kodzie odmowa wycofania **może** zostawić mapowanie bez rekordu, ale tylko w stanie, który
sam w sobie jest niespójny. Osiągalność: **NIEZNANA, nieudowodniona w żadną stronę.** Produkcji nie zmieniano.
Kandydat do 6-S.5b: obsłużyć wynik wycofania (np. zachować rekord „do sprzątnięcia” albo oznaczyć proces terminalnie).

## 9. Bezpieczny plan kontynuacji (krok po kroku; nic nie wykonano)

1. Akceptacja tego raportu. Decyzja w sprawie K5 i sposobu klasyfikacji A27.
2. Wdrożenie K1+K2 (rozszerzenie strażnika, uruchamianie poza scope agenta) z testami jednostkowymi w istniejącym
   `test_straznik_fazy.py`, na danych syntetycznych, bez obciążenia.
3. Wdrożenie K3 (opakowanie `systemd-run --scope`, `MemorySwapMax=0`) i K4 (runner: RLIMIT, plik wyjścia, JSONL,
   stany, klucze SHA-256). Test runnera na 2–3 sztucznych mutantach, w tym jednym celowo alokującym ponad limit.
   Oczekiwane: `LIMIT_PAMIECI`, agent nienaruszony.
4. Kontrola wstępna każdego kroku: MemAvailable, PSI `user@1000.service`, `memory.current` agenta zapisane do
   logu. **Przed QEMU MemAvailable ≥ 4096 MiB (bez zmian).** Jeden ciężki proces naraz: bez równoległej budowy
   i QEMU, bez równoległych kampanii.
5. Ponowny przebieg fikstur audytora (87) w scope obciążenia, z trwałym logiem.
6. Ponowny przebieg atrapy 4C-S2 (12) na bieżącym `audyt_tablic.py`, z trwałym logiem.
7. Analiza A3 i A4 (luka fikstur czy mutant równoważny) **przed** ponowną kampanią. Ewentualne nowe fikstury
   unieważniają klucze punktów kontrolnych.
8. Kampania audytora od zera, sekwencyjnie, pod strażnikiem K1. Wyniki wyłącznie z JSONL. Raport podaje każdy stan.
9. Budowy wyłącznie z `-j1`. Skróty dużych plików wyłącznie przez `skrot_zasobooszczedny.py`. Zaakceptowane
   artefakty (`zaakceptowane/`, `prod/`) są tylko do odczytu.
10. Dopiero potem sesja KVM 6-S.5a (linia bazowa). 6-S.5b nie zaczyna się w tym kamieniu.

## 10. Nierozstrzygnięte założenia

- Atrybucja presji do podprocesu A27: **wnioskowana** z kodu i osi czasu, bez pomiaru RSS procesu. Udziału innych
  procesów scope (klient agenta, powłoka) nie zmierzono.
- MemAvailable hosta i PSI hosta w oknie 10:34–10:35: nieznane (brak próbek).
- Wyniki ORYGINAL, A1, A2, A5–A26: nieznane (utracone w pamięci zabitego procesu).
- Wyniki SHM 1134/0 i fikstur audytora 87/0 opierają się wyłącznie na transkrypcie, bez utrwalonego logu.
- Czy A28 lub inne mutanty grożą podobnym rozwinięciem: nieocenione.
- Osiągalność `Blad` przy wycofaniu `shm_map` dla liścia własnej transakcji: nieustalona (§8). Dotyczy też tego,
  czy `ObrazJadra::zastosuj_polityke_mapowania` może zmienić bit SHARED (nie sprawdzono; test T8 hosta działa na
  fiksturze).
- Proponowane progi K1, K3, K4 to wartości wyjściowe do walidacji, nie wartości zmierzone.

**ZT-12: OTWARTE.** Kamień zakończony raportem; wdrożeń brak.
