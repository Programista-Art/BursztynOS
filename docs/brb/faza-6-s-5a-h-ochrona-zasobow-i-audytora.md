# Faza 6-S.5a-H — ochrona zasobów całego przepływu pracy i utwardzenie audytora ramek

Data: 2026-12-04. Kamień naprawczy po incydencie 6-S.5a-R (`faza-6-s-5a-r-incydent-zasobow.md`). **Faza 6-S.5a
pozostaje NIEUKOŃCZONA. ZT-12 pozostaje OTWARTE. Referencyjny TCG pozostaje BLOCKED.** Bez budowy jądra, ISO, QEMU
i pełnej kampanii mutacji. Bez zmian kodu produkcyjnego (PMM, VMM, SHM, scheduler, PZB). Bez commitów.

## 1. Zweryfikowana linia bazowa

| Element | Stan |
|---|---|
| gałąź / HEAD | `feature/bootloader` / `b26a61f0c8ad8d5692d349fcd2cb9fbea3708fcc` |
| zmiany 6-S.5a (produkcja, testy SHM) | zachowane; `jadro/`, `sterowniki/`, `test_6s4_cykl_shm_host.cpp`, `mutanty_6s4.py` bez zmian w tym kamieniu (`find -newer` pusty); `vmm_odmapowanie_shm.h` = `c65b7155…`, `shm_obiekty.inc` = `8444aade…` |
| artefakty | `prod-6s5a.stripped` = `058cc2b0…`, zaakceptowany `prod-b26a61f.stripped` = `275932ed…` (bez zmian); w `.brb-build/6s5a/` nic nie zmieniono po 10:35:00 |
| kopie sprzed zmian | `.brb-build/6s5a-h/przed/` (audytor, runner, strażnik, fikstury + `SHA256SUMS`) |

## 2. Zmiany infrastruktury (dokładnie)

| Plik | Zmiana |
|---|---|
| `narzedzia/brb/straznik_zasobow_6r.py` | **+446 / −0**. Tryb QEMU **bez zmian tekstowych**; jedyny punkt styku to przekierowanie na początku `main()` (`--scope-obciazenia` → `main_ogolny`). Dodane: pomiary (`pomiar`, `pomiar_cgroup`), logika `OcenaOgolna`, weryfikacja celu (`zweryfikuj_cel`), eskalacja (`zakoncz_scope`), log ograniczony, `main_ogolny` |
| `narzedzia/brb/uruchom_obciazenie.py` (nowy) | uruchamiacz: kontrola wstępna → strażnik jako osobna jednostka → weryfikacja rzeczywistej cgroup → obciążenie w `brb-obc-ID.scope` → nadzór życia strażnika; pomiar `memory.peak` scope od środka |
| `narzedzia/brb/audyt_tablic.py` (sekcja 6-S.5a) | rozliczanie przedziałami, kontrakt zasobowy, walidacja geometrii, kontrakt warstwy rozliczenia (§6–7); funkcje 4C-S2 nietknięte |
| `narzedzia/brb/mutanty_audytora_6s5a.py` | trwały dziennik, stany, klucze, limity, tożsamość kampanii (§10); definicje dostosowane do nowego kodu + A29–A31 |
| `testy/test_audyt_ramek_6s5a.py` | +39 asercji: F6d, F6e (A3), F15e, F15f (A4), F23–F28, F13d, F13e |
| `narzedzia/brb/test_straznik_ogolny.py`, `test_mutanty_runner_6s5ah.py` (nowe) | lekkie testy (§4, §10) |

## 3. Architektura zewnętrznego strażnika i rzeczywista separacja cgroup

```
user@1000.service (rodzic; ocenia go systemd-oomd: PSI > 50% przez 20 s)
└── app.slice
    ├── brb-claude.scope              agent + uruchamiacz (MemoryHigh 2560M, Max 3G, Swap 512M - bez zmian)
    ├── brb-straznik-ID.service       strażnik (systemd-run --user; MemoryMax 128M, Swap 0)
    └── brb-obc-ID.scope              obciążenie (systemd-run --user --scope; np. High 768M, Max 1G, Swap 0)
```

- Separacja **sprawdzona, nie zakładana**. Uruchamiacz czyta `/proc/<PID strażnika>/cgroup` i wymaga
  `…/app.slice/brb-straznik-ID.service` różnego od agenta i niebędącego jego potomkiem. Strażnik sam też odmawia
  gotowości (BLOCKED, kod 5), gdy jego własna cgroup to cgroup agenta (test C4). Zmierzone w E1: strażnik
  `…/app.slice/brb-straznik-tst-e1-43447.service`, obciążenie `…/app.slice/brb-obc-tst-e1-43447.scope`, agent
  `…/app.slice/brb-claude.scope`.
- Obciążenie zaczyna się **dopiero po** pliku gotowości strażnika i po weryfikacji cgroup. Proces obciążenia jest
  sprawdzany przez `/proc/PID/cgroup` (`== …/brb-obc-ID.scope`); inaczej BLOCKED.
- Sygnały wyłącznie do jawnie wskazanej scope. Warunki: nazwa `brb-obc-*.scope`, katalog bezpośrednio w
  `user@1000.service/app.slice`, ścieżka absolutna i kanoniczna (bez `..` i dowiązań), różna od agenta i strażnika,
  niebędąca ich przodkiem ani potomkiem. Każdy PID jest weryfikowany przez `/proc/PID/cgroup` po otwarciu `pidfd`
  (brak pomyłki z ponownie użytym PID). Eskalacja ograniczona: SIGTERM → po `--czas-term` (10 s) SIGKILL → po
  `--czas-kill` (5 s) `cgroup.kill` tej jednej cgroup, po ponownej weryfikacji.
- Presja agenta **bez** aktywnego obciążenia: tylko alarm (`ID.alarm.json`, „kontrolowane zatrzymanie”), bez
  sygnałów. Z aktywnym obciążeniem: zakończenie obciążenia (zmniejsza presję wspólnego rodzica).
- Awaria strażnika w trakcie obciążenia: uruchamiacz (pidfd) kończy obciążenie tą samą zweryfikowaną eskalacją, a
  wynik to BLOCKED (E2).
- **Ograniczenie:** jednostka strażnika jest rodzeństwem agenta, **nie jest odporna** na zdarzenia ogólnosystemowe.
  oomd może ją wybrać (mała pamięć i presja czynią to mało prawdopodobnym, ale nie niemożliwym), OOM jądra także.
  Niezależnie od strażnika obciążenie ma twardy `MemoryMax` i `MemorySwapMax=0`: przekroczenie kończy się OOM jądra
  **wewnątrz** scope obciążenia, bez długiej presji swapu (tego nie testowano w praktyce, bo nie wolno wywoływać OOM).

## 4. Testy strażnika: wyniki zmierzone

Pomiary syntetyczne, atrapy `/proc` i cgroup, prawdziwe scope zawierające tylko `sleep` i `print`. Bez alokacji
pamięci i bez wywoływania OOM.

| Grupa | Scenariusze | Wynik |
|---|---|---|
| S (logika, syntetyczne) | normalny przebieg; niski MemAvailable (W2 po 3 s, P1 nadal aktywny); PSI hosta (W3, P3); PSI rodzica (W1 full 25 / some 35 po 3 s; 19,9 / 29,9 bez akcji; profil rosnący 10/s → W1 przy t = 5 s, zanim spełniony byłby warunek oomd 50% / 20 s); agent bez obciążenia → tylko alarm, z obciążeniem → zakończenie; dławienie agenta P8; presja obciążenia W6 (90% max, przyrost high), oom_kill → natychmiast, swap W7; brak pomiaru → BLOCKED po 3 s; brak postępu W8; limit W9; skoki 2 s nie wyzwalają | **PASS** |
| V (weryfikacja celu) | poprawny cel; Firefox, nazwa agenta, scope agenta, inny slice, potomek, `..`, cała sesja, pusty, przodek agenta → odrzucone | **PASS** |
| C (proces strażnika na atrapach) | C1 brak `memory.events` agenta przy starcie → BLOCKED, bez gotowości; C2 obciążenie znika w trakcie → OK; C3 utrata PSI rodzica w trakcie → BLOCKED, a PID spoza scope (proces kontrolny) **odrzucony i żywy**; C4 strażnik w scope agenta → BLOCKED | **PASS** |
| D (prawdziwa scope) | proces ignorujący SIGTERM: SIGTERM, po 1,0 s SIGKILL, scope usunięta; proces kontrolny poza scope żyje | **PASS** |
| E (uruchamiacz) | E1 normalne obciążenie (separacja zmierzona, §3; `memory.peak` scope 9,9 MiB); E2 SIGKILL jednostki strażnika → obciążenie zakończone, BLOCKED; E3 brak postępu 3 s → strażnik SIGTERM 2 PID-ów, BLOCKED | **PASS** |

Razem **51 / 0**. Grupy S, V, C: 8,4 s, maxrss procesu testu 18,5 MiB. Grupy D, E: 17,6 s, 15,7 MiB. Pierwszy przebieg
wykrył **prawdziwy błąd**: ścieżka z `..` przechodziła weryfikację celu, bo była normalizowana przed porównaniem.
Po poprawce (wymagana ścieżka absolutna i kanoniczna) wynik 40/0. Po testach nie zostały żadne jednostki
`brb-obc-*` ani `brb-straznik-*`.

## 5. Progi interwencji

Przyjęte progi 6-R/8-R0-H obowiązują **bez zmian** także w trybie ogólnym (P1–P10). Nowe progi wczesne są osobne
(W1–W9, B1). Czasy trwania liczone zegarem monotonicznym, próbkowanie co 1 s.

| Kod | Warunek | Czas | Uzasadnienie |
|---|---|---|---|
| P1–P10 | MemAvailable < 1,25 GiB; PSI hosta some ≥ 20 / full ≥ 10; swap ≥ 10 MiB/s; odzysk ≥ 50k/s; dławienie high obciążenia 5 s / agenta 10 s; PSI scope ≥ 20; max/oom/oom_kill; puls | 5/10/5/5/5/5/10/10/0/– s | przyjęte (6-R), bez zmian |
| **W1** | rodzic `user@1000.service`: PSI full avg10 ≥ 20 **albo** some avg10 ≥ 30 | 3 s | oomd zabił przy 81,19% > 50% przez > 20 s; próg o 30–40 pkt niższy i ponad 6× krótszy. Oba wskaźniki, bo nie ustalono, czy oomd ocenia `some`, czy `full` |
| **W2** | MemAvailable hosta < 2048 MiB | 3 s | P1 (1,25 GiB) reaguje za późno dla hosta 7,1 GiB |
| **W3** | PSI hosta some ≥ 10 | 5 s | połowa P2, połowa czasu |
| **W4** | agent `memory.current` ≥ 85% `memory.high` (≈ 2176 MiB) | 3 s | w incydencie agent przekroczył high (2,6 G) |
| **W5** | agent `memory.swap.current` ≥ 50% `memory.swap.max` (256 MiB) | 3 s | w incydencie swap scope doszedł do limitu 512 M |
| **W6** | obciążenie ≥ 90% `memory.max` albo przyrost `high` | 3 s | ostrzejsze niż P6 (5 s) |
| **W7** | obciążenie swap ≥ 50% swap.max (gdy > 0) | 3 s | domyślnie swap 0 |
| **W8 / W9** | brak postępu (`--brak-postepu`) / limit czasu (`--limit`) | param. | zawieszenia |
| **B1** | wymagany pomiar niedostępny | 3 s | brak monitoringu = BLOCKED, obciążenie kończone |

PSI avg10 jest średnią opóźnioną: bardzo szybki wzrost (GiB w sekundach) może wyprzedzić W1. Ograniczeniem
niezależnym od strażnika pozostaje twardy limit scope obciążenia (§3).

## 6. Algorytm rozliczania dużych mapowań w audytorze

- **Geometria (walker, niezależnie od rozliczenia):**
  - PML4 nie ma liści: PS w PML4 daje `zle-sformatowany` (bez zmian; cel A27).
  - Liść występuje tylko na poziomach 3, 2 i 1 (1 GiB / 2 MiB / 4 KiB), a jego rozmiar wynika z poziomu.
  - Duży liść: bit 12 to **PAT, nie adres** (`pa = wpis & 51:12 & ~(rozmiar−1)`). Bity zarezerwowane 20:13 (2 MiB)
    i 29:13 (1 GiB) muszą być zerami, inaczej `zle-sformatowany` (F25a/b/c).
  - Bit 63 przy EFER.NXE = 0 daje `zle-sformatowany` (F13d).
  - Adres tablicy ≥ 2^52 albo niewyrównany: bez zmian.
- **Rozliczanie przedziałami:**
  - każdy fizyczny wpis-liść to **jeden przedział** `[pa>>12, (pa+rozmiar)>>12)` z wektorem (liczone, logiczne,
    X, W, U, X nadzorcy);
  - zamiatanie granic (`rozlicz_przedzialy`): O(n log n) czasu i O(n) pamięci w liczbie liści, **niezależnie od
    rozmiaru stron**;
  - z rozłącznych segmentów o stałym pokryciu wynikają: alias W+X, kod nadzorcy dostępny dla U, liczniki ramek i
    zapytanie `_liczone.get(ramka)` (bisect).
  - Liść 1 GiB to 1 przedział zamiast 262 144 wpisów słownika, a hipotetyczny liść 512 GiB zamiast 134 217 728.
- **Mapy PMM:**
  - kontrola wolnych ramek: operacje bajtowe na oknie bitów (`int.from_bytes`), tylko w domenie PMM (2^20 ramek);
    segmenty są rozłączne, więc razem ≤ 2^20;
  - kontrola dostępności HHDM: ta sama technika;
  - ramki powyżej 4 GiB (MMIO, pamięć zarezerwowana) **nie są odrzucane**: są liczone i oceniane pod względem
    uprawnień i aliasów, a pomija się tylko ocenę względem map PMM (jak wcześniej).
- **Kontrakt warstwy rozliczenia** (`kontrakt_przedzialu`, obrona w głąb): przyjmowane są wyłącznie rozmiary
  4 KiB, 2 MiB i 1 GiB, wyrównany PA i koniec ≤ 2^52. Przedział spoza kontraktu nie trafia do rozliczenia i daje
  brak `kontrakt rozliczenia: …`, czyli **NIEKOMPLETNE, nigdy PASS**.
- **Zmiana semantyki diagnostyki:** naruszenia ramek są zgłaszane raz na maksymalny segment (pole `ramek` to
  długość), nie raz na ramkę. Zbiory rodzajów naruszeń są bez zmian, liczności mniejsze.
- Inne pętle kwadratowe usunięte: kontrola kopii tożsamości bazy (`Pokrycie`: bisect + maksimum prefiksowe,
  semantyka identyczna z dotychczasowym `any(...)`), indeks liści dla rekordów SHM, zbiór rozbieżnych korzeni.

## 7. Jawne granice obliczeniowe i pamięciowe (kontrakt zasobowy)

| Granica | Wartość | Uzasadnienie (konfiguracja Bursztyn OS) |
|---|---|---|
| korzenie klonów | 256 (+ baza) | `VMM_MAKS_PRZESTRZENI = 256`; procesów `MAKS_PROCESOW = 16` |
| unikalne tablice | 4096 | obserwowane 433 (6-R, 16 procesów); liście 4 KiB dla wszystkich 2^18 ramek alokowalnych to 512 PT; ×9,5 zapasu |
| odwiedziny wpisów | 512 × 4096 = 2 097 152 | legalnie ≤ 512 × liczba (tablica, korzeń); ogranicza struktury multiplikatywne (F27: 2,6 s) |
| fizyczne liście | 2^19 | 2^18 ramek alokowalnych + ~2·10^4 bezpośrednich + 16 × ~2560 kopii tożsamości; przy 433 tablicach możliwych wpisów ≤ 221 696 |
| przedziały / segmenty | 1 na liść / ≤ 2 na liść | wynika z algorytmu |
| operacje na mapach PMM | 2^24 ramek | domena 2^20; nadwyżka dla nakładających się liści wejścia zniekształconego |
| segmenty okna obrazu | 64 | |
| szczegóły naruszeń | 4096 | liczniki `rodzaje` zawsze pełne; nadwyżka w `naruszenia_pominiete`; werdykt z liczników (F28) |
| pamięć tymczasowa | O(liście) | zmierzona: pełny zestaw fikstur (w tym 1 GiB, 512 GiB pod A27 i struktura multiplikatywna) ≤ 31 MiB RSS |

Przekroczenie dowolnej granicy daje wynik NIEKOMPLETNE z opisem `limit zasobow audytora: …` (F26: 6 granic). To nie
jest PASS ani dowód bezpieczeństwa stanu. Prawidłowe mapowania nie są cicho pomijane. Legalna konfiguracja
przekraczająca granice dałaby jawne NIEKOMPLETNE, co wymagałoby decyzji o podniesieniu granicy.

## 8. A27: wyniki celowane

Kampania `6s5ah-celowana-A3-A4-A27-1`, `.brb-build/6s5a-h/kampania-celowana-1/`. Pod uruchamiaczem: scope
High 768M / Max 1G / Swap 0, limit 600 s, brak postępu 120 s. Na mutanta: RLIMIT_AS 768 MiB, limit 60 s.

| Mutant | Stan | Czas | Szczegóły |
|---|---|---|---|
| ORYGINAL | PRZEŻYŁ (126/0) | 3,57 s | — |
| **A27** | **WYKRYTY** (2 FAIL) | 3,52 s | F13a: `werdykt NIEKOMPLETNE != FAIL`, braki: `kontrakt rozliczenia: lisc 0x4010000[5] rozmiar 0x8000000000 nie jest rozmiarem liscia - pominiety w rozliczeniu ramek`; rodzaje `{zle-sformatowany (bity zarezerwowane 0x9000 dla rozmiaru 512 GiB), duza-strona-poza-bezposrednim}` |

Całe obciążenie (4 przebiegi): 14,2 s, `memory.peak` scope **42,0 MiB**, maxrss podprocesów ≤ 31,1 MiB, zero zdarzeń
high/max/oom. Grupy procesów sprzątnięte, moduł w drzewie niezmieniony. Dla porównania incydent: > 2,5 GiB w
ok. 15 s, zakończony przez oomd.

Wykazane:
1. Wpis PML4 z PS jest odrzucany bezpiecznie (oryginał: F13a FAIL `zle-sformatowany`).
2. Warstwa rozliczenia nie traktuje przedziału 512 GiB jako zwykłego liścia: kontrakt go odrzuca pod A27, a F13e
   sprawdza kontrakt bezpośrednio.
3. Brak nieograniczonego rozwinięcia: 3,5 s i ≤ 31 MiB.
4. Prawidłowe liście 1 GiB i 2 MiB działają (F23 PASS, F25a PASS z PAT).
5. Alias zapisywalny przez duże liście jest wykrywany (F7: 2 MiB, F24: 1 GiB).

A27 **nie jest równoważny**: mutant traci precyzyjną diagnozę i zmienia werdykt z FAIL na NIEKOMPLETNE. Wykrycie
pochodzi z istniejącej asercji werdyktu F13a, nie z asercji dodanej pod mutację.

## 9. A3 i A4: badanie

| | A3 `NX-tylko-z-liscia` | A4 `HHDM-autoryzowany-liczbowo` |
|---|---|---|
| oryginał | `nx2 = nx or (nxe and bit63)`: NX dziedziczony z każdego poziomu | HHDM autoryzowany, gdy: nie U **i** nie X **i** PA = VA − HHDM **i** górna połowa **i** korzeń bazy **i** ramki dostępne w PMM |
| mutant | NX tylko z bieżącego wpisu, czyli na liściu tylko NX liścia | tylko PA = VA − HHDM (+ PMM) |
| własność | efektywne prawo wykonania = suma NX ze wszystkich poziomów (SDM) | HHDM jest wyłącznie nadzorczy i niewykonywalny |
| dlaczego przeżył | jedyna fikstura z NX rodzica (F6c) mapuje ramkę `KOD`, która **już jest** wykonywalna w klonie 1, więc błędne „X” nie zmienia zbioru naruszeń | żadna fikstura nie miała liścia HHDM z **poprawną** ramką i U albo X (F15a: zła ramka, wykrywana obiema wersjami) |
| fikstury rozróżniające | F6d (NX tylko w PD, liść bez NX, ramka `DANE2` zapisywalna gdzie indziej → PASS); F6e (NX tylko w PML4, dwa poziomy wyżej → PASS) + kontrola dodatnia bez NX → FAIL alias | F15e (HHDM, poprawna ramka, wykonywalny → `{hhdm-nieautoryzowany, alias, wolna-ramka}`); F15f (HHDM, poprawna ramka, efektywnie U → `{hhdm-nieautoryzowany, wolna-ramka}`) |
| wynik (celowany) | **WYKRYTY**, 4 FAIL (F6d, F6e: `werdykt FAIL != PASS`, alias), 3,47 s | **WYKRYTY**, 3 FAIL (F15e: rodzaje bez `hhdm-nieautoryzowany`; F15f: `PASS != FAIL`), 3,52 s |
| odtworzenie historii | PRZEŻYŁ na zachowanych kopiach starego modułu i fikstur (`2650e48d…`, `21000421…`), 1,37 s | PRZEŻYŁ, jw. |
| równoważność | **brak** (wykazana różnica semantyczna) | **brak**. Uwaga: koniunkcje „górna połowa” i „korzeń bazy” są w obecnym walkerze nieosiągalne jako fałszywe dla VA HHDM (górna połowa jest przechodzona tylko z bazy), więc to obrona w głąb. Ich usunięcie byłoby równoważne, ale A4 usuwa też „nie U” i „nie X” |
| ograniczenia | brak fikstury NX tylko w PDPT; brak przypadku nadzorcy (liść S bez NX pod rodzicem NX) | brak fikstury HHDM U+X jednocześnie (pokryte osobno) |

## 10. Trwałość i wznawianie kampanii mutacji

Runner `mutanty_audytora_6s5a.py`:
- **Tożsamość kampanii** (`--kampania`, plik `kampania.json`). Katalog innej kampanii albo niepusty katalog bez
  tożsamości jest odrzucany. Katalog historyczny `.brb-build/6s5a/mutanty-audytora` → `ODMOWA`, kod 2 (sprawdzone).
- **Dziennik JSONL** z `fsync`: `URUCHOMIONY` przed mutantem, stan końcowy po nim, z numerem próby i kluczem.
  Raport JSON jest pochodną dziennika, zapisywaną atomowo.
- **Stany:** NIEURUCHOMIONY, URUCHOMIONY, WYKRYTY, PRZEŻYŁ, RÓWNOWAŻNY (tylko PRZEŻYŁ z jawnym uzasadnieniem;
  obecnie brak wpisów), PRZERWANY, LIMIT_ZASOBÓW, BŁĄD_INFRASTRUKTURY, NIEZNANY. Wykrycie oznacza wyłącznie kod 1
  z liniami FAIL bez wyjątku. Limit czasu, pamięci lub pliku, sygnał, wyjątek albo brak wzorca **nie są wykryciem**.
- **Wznowienie:** `URUCHOMIONY` bez wyniku końcowego dostaje dopisany `PRZERWANY` (nigdy WYKRYTY), a mutant jest
  wykonywany od nowa jako kolejna próba. Wynik jest ponownie używany tylko przy identycznym kluczu = SHA-256
  (moduł, fikstury, runner, definicja mutanta, konfiguracja wykonania z wersją Pythona). Inny klucz oznacza wynik
  nieaktualny, pomijany jawnie i liczony. Urwany ostatni zapis jest tolerowany.
- **Wykonanie:** jeden podproces naraz; `python -I -u`; RLIMIT_AS 768 MiB (zmierzone ≤ 31 MiB RSS, kilkunastokrotny
  zapas na narzut wirtualny Pythona), RLIMIT_FSIZE 16 MiB, RLIMIT_CORE 0; limit 60 s (zmierzone 3,5 s); `setsid`
  i `PR_SET_PDEATHSIG=SIGKILL`; po zakończeniu sprawdzenie, że grupa procesów nie istnieje.
- **Wyjście:** pełne, w pliku `KATALOG/<mutant>/wyjscie.log`, także dla wykrytych. W dzienniku pierwsze 3 linie
  FAIL, liczba FAIL i ogon. Bez filtrowania `grep`.
- **Wzorce A1–A31:** sprawdzone statycznie (`--sprawdz-wzorce`), każdy występuje dokładnie raz. A29–A31 to nowe
  mutanty kontraktu, bitów zarezerwowanych i PAT; **nie uruchamiane**.

Testy runnera (syntetyczne, `test_mutanty_runner_6s5ah.py`, pod uruchamiaczem): **14 / 0**, 7,8 s, `memory.peak`
scope 43,8 MiB.

| Test | Wynik |
|---|---|
| R1 | 7 stanów zgodnych (w tym LIMIT_ZASOBÓW dla zawieszenia i dla `MemoryError` pod RLIMIT 128 MiB; BŁĄD_INFRASTRUKTURY dla wyjątku i braku wzorca), dziennik 14 rekordów, pełne wyjście w plikach |
| R2 | wznowienie: 7/7 użytych ponownie, bez nowych uruchomień |
| R3 | SIGKILL runnera w trakcie mutanta: dziecko zginęło (PDEATHSIG); wznowienie dopisało `URUCHOMIONY → PRZERWANY → URUCHOMIONY → LIMIT_ZASOBÓW` (próba 2), nigdy WYKRYTY |
| R4 | zmiana fikstur: 0 ponownie użytych, ≥ 7 nieaktualnych pominiętych |
| R5 | inna tożsamość kampanii: odmowa |
| R6 | urwany zapis: tolerowany |

## 11. Zmierzone szczyty pamięci (cgroup `memory.peak` scope obciążenia, od środka)

| Obciążenie | Czas | Szczyt | Zdarzenia |
|---|---|---|---|
| fikstury audytora (MAKS_TABLIC 16384, F27 10,3 s) | 11,1 s | 30,8 MiB | 0 |
| fikstury audytora (MAKS_TABLIC 4096, F27 2,6 s) — **126 / 0** | 3,4 s | 30,9 MiB | 0 |
| atrapa audytora 4C-S2 — **12 / 0** (bieżący `audyt_tablic.py`; zamyka punkt „niepotwierdzony” z 6-S.5a-R) | <1 s | — | 0 |
| testy runnera — 14 / 0 | 7,8 s | 43,8 MiB | 0 |
| celowana A3/A4/A27 (4 przebiegi) | 14,2 s | 42,0 MiB | 0 |
| odtworzenie historyczne A3/A4 | ~4 s | — | 0 |

Agent w czasie prac: `memory.current` ok. 0,97 GiB, swap 0, zero zdarzeń.

## 12. Zachowane dowody historyczne

`.brb-build/6s5a-h/historia-kampanii-6s5a.json`: A3, A4 = PRZEŻYŁ; A27 = PRZERWANY; A28 = NIEURUCHOMIONY;
ORYGINAL, A1, A2, A5–A26 = **NIEZNANY**. Wyników nie odtworzono z istnienia katalogów ani z braku linii wyjścia.
Katalog `.brb-build/6s5a/mutanty-audytora` jest nienaruszony; nowy runner odmawia zapisu do niego. Poprawiona
kampania ma osobną tożsamość. Definicje historyczne są w `.brb-build/6s5a-h/przed/mutanty_audytora_6s5a.py`.

## 13. Pozostały problem SHM: wycofanie `shm_map` (nie naprawiany w 6-S.5a-H)

Ustalenie 6-S.5a-R pozostaje bez zmian: przy `Blad` z `VmmOdmapujStroneWspoldzielona` w wycofaniu `shm_map` liść
utworzony przez nieudaną transakcję może pozostać **bez rekordu własności**. Osiągalność w produkcji i możliwość
wykorzystania **nie zostały ustalone**.

Wymaganie na przyszłość: nieudana transakcja mapowania musi albo usunąć **wszystkie** utworzone przez siebie
mapowania, albo zachować metadane własności wystarczające, by zapobiec przedwczesnemu zwolnieniu ramki i umożliwić
bezpieczne odroczone sprzątanie albo kwarantannę. Zadanie oczekujące, osobne. Kodu produkcyjnego nie zmieniano.

## 14. Bezpieczne polecenia dla właściciela

Każde polecenie z katalogu repozytorium. Uruchamiacz sam zakłada strażnika poza scope agenta i weryfikuje
separację. Wynik `BLOCKED` (kod 5) oznacza, że obciążenie nie wystartowało albo zostało zatrzymane; trzeba wtedy
przeczytać `KATALOG/ID.uruchomienie.json`.

```bash
# 0. kontrola strażnika przed pracą (lekka, ~30 s)
python3 -I narzedzia/brb/test_straznik_ogolny.py .brb-build/6s5a-h/straznik-testy

# 1. dowolne obciążenie (test hosta, skrypt) - jedno naraz
python3 -I narzedzia/brb/uruchom_obciazenie.py --id ID --katalog .brb-build/FAZA/obciazenia \
    --memory-high 768M --memory-max 1G --swap-max 0 --limit 1800 -- POLECENIE ARG...

# 2. przyszła budowa: najpierw -j1; przy BLOCKED z W6 limit podnosi tylko właściciel
python3 -I narzedzia/brb/uruchom_obciazenie.py --id budowa-j1 --katalog .brb-build/FAZA/obciazenia \
    --memory-high 768M --memory-max 1G --swap-max 0 --limit 3600 -- \
    make -j1 CC=x86_64-linux-gnu-gcc-13 CXX=x86_64-linux-gnu-g++-13 NAPISY_POWITANIA_HOSTCXX=g++-13 system_operacyjny.bin

# 3. przyszła pełna kampania audytora (NIE w tym kamieniu; wymaga akceptacji)
touch .brb-build/6s5a-h/obciazenia/postep-pelna-1
python3 -I narzedzia/brb/uruchom_obciazenie.py --id kampania-pelna-1 --katalog .brb-build/6s5a-h/obciazenia \
    --memory-high 768M --memory-max 1G --swap-max 0 --limit 3600 \
    --brak-postepu 180 --plik-postepu .brb-build/6s5a-h/obciazenia/postep-pelna-1 -- \
    python3 -I narzedzia/brb/mutanty_audytora_6s5a.py .brb-build/6s5a-h/kampania-pelna-1 \
    --kampania 6s5ah-pelna-1 --limit-s 60 --pamiec-mib 768 --plik-postepu .brb-build/6s5a-h/obciazenia/postep-pelna-1
#    przerwana kampania: to samo polecenie wznawia (PRZERWANY -> ponowne wykonanie; zgodne klucze uzyte ponownie)

# 4. obciążenie z QEMU: dodać --qemu (MemAvailable >= 4096 MiB) - nadal tylko po osobnej zgodzie
```

Ręcznie z osobnego terminala: te same polecenia. Strażnik i obciążenie zawsze trafiają do własnych jednostek
`app.slice`, niezależnie od terminala. Podgląd na żywo: `tail -f .brb-build/FAZA/obciazenia/ID.straznik.log`.
Alarm agenta: `ID.alarm.json` oznacza prośbę o kontrolowane zatrzymanie sesji Claude. Strażnik nikogo nie zabija.

## 15. Założenia, porażki i ograniczenia

- Ścieżki W1–W7 sprawdzono **wyłącznie na pomiarach syntetycznych**. Na prawdziwych scope sprawdzono pełną ścieżkę
  wykonania (W8 → eskalacja → BLOCKED) oraz awarię strażnika. Reakcji na rzeczywistą presję pamięci nie testowano
  (zakaz jej wywoływania).
- Nie ustalono, czy systemd-oomd ocenia linię `some`, czy `full` PSI; W1 obejmuje obie.
- Strażnik nie jest odporny na zdarzenia ogólnosystemowe (§3). Jeśli oomd zabije scope agenta, zginie uruchamiacz.
  Strażnik i limity scope nadal ograniczają obciążenie (`--limit`, MemoryMax, swap 0), ale obciążenie nie jest wtedy
  kończone z powodu śmierci agenta.
- `memory.peak` obejmuje page cache scope. `maxrss_dzieci_mib` w runnerze to maksimum narastające po wszystkich
  dzieciach, nie per mutant.
- MAXPHYADDR platformy nie jest walidowany (sprawdzane bity 51:12). Bity ponad MAXPHYADDR nie są zgłaszane.
- Granice z §7 wynikają z obecnej konfiguracji. Zmiana `MAKS_PROCESOW` albo rejestru wymaga ich przeglądu.
- Pełna kampania A1–A31 **nie została wykonana**. A29–A31 sprawdzono tylko statycznie (wzorce). Stany A1, A2 i
  A5–A26 dla nowego kodu nie są znane.
- `test_straznik_fazy.py` (tryb QEMU, wywołuje rzeczywistą presję page cache w małej scope) nie był ponownie
  uruchamiany. Kod trybu QEMU nie zmienił się tekstowo; jego przebieg kontrolny (scope nie istnieje → kod 2) jest
  zgodny.
- Przyczyna procesowa historycznego incydentu: **NIEZNANA** (bez zmian względem 6-S.5a-R). Mechanizm A27 jest
  potwierdzony analitycznie i usunięty konstrukcyjnie.

## 16. Werdykt

| Obszar | Wynik |
|---|---|
| zewnętrzny strażnik całego przepływu (separacja zmierzona, 51/0) | **PASS** (w zakresie z §15) |
| utwardzenie audytora dla dużych mapowań i kontrakt zasobowy (126/0, 4C-S2 12/0) | **PASS** |
| A27 celowany | **WYKRYTY**, 3,5 s, ≤ 31 MiB |
| A3 / A4 | **WYKRYTE** po dodaniu fikstur; historyczne przeżycie odtworzone; nie są równoważne |
| trwałość i wznawianie runnera (14/0) | **PASS** |
| poprawka SHM rollback | **NIE WYKONANA** (zgodnie z decyzją 4; zadanie oczekujące) |

Faza 6-S.5a: **NIEUKOŃCZONA**. ZT-12: **OTWARTE**. TCG: **BLOCKED**. Pełna kampania: nie rozpoczęta. Zmiany
niezatwierdzone. **Prośba o akceptację właściciela przed dalszymi krokami.**
