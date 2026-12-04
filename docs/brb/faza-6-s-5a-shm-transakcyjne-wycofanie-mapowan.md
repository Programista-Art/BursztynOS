# Faza 6-S.5a-SHM — transakcyjne wycofanie mapowań SHM

Data: 2026-12-04. Kamień obejmuje: warunek wstępny w strażniku zasobów (nadzór życia uruchamiacza) oraz minimalną
poprawkę wycofania `shm_map`.

**Faza 6-S.5a pozostaje NIEUKOŃCZONA. ZT-12 pozostaje OTWARTE. Referencyjny TCG pozostaje BLOCKED. Gotowość
produkcyjna niepotwierdzona.** Weryfikacja natywna: **NIE URUCHOMIONO**. Pełna budowa jądra: **NIE URUCHOMIONO**.
Pełna kampania mutacji audytora A1–A31: **NIE URUCHOMIONO**. Bez commitów.

## 1. Zweryfikowana linia bazowa

| Element | Stan (sprawdzony) |
|---|---|
| gałąź | `feature/bootloader` |
| HEAD | `3e8a96b5c031332415630c880f45eb2cf320320d` (= `origin/feature/bootloader`) |
| drzewo przed pracą | czyste (`git status` pusty) |
| commity właściciela | `6cc4e09` (tożsamość ramek SHM), `3e8a96b` (audytor i ochrona zasobów) |
| artefakty zaakceptowane | `prod-6s5a.stripped` = `058cc2b0…`, `prod-b26a61f.stripped` = `275932ed…` (bez zmian) |
| dowody historyczne | w `.brb-build/6s5a/` i `.brb-build/6s5a-h/` nic nie zmieniono (`find -newer` pusty) |
| kopie sprzed zmian | `.brb-build/6s5a-shm/przed/` (6 plików + `SHA256SUMS`) |

Przeczytane: `faza-6-s-5a-warunek-tozsamosc-ramki-shm.md`, `faza-6-s-5a-r-incydent-zasobow.md`,
`faza-6-s-5a-h-ochrona-zasobow-i-audytora.md`.

## 2. Warunek wstępny: nadzór życia uruchamiacza w strażniku

**Problem (z raportu 6-S.5a-H):** jeśli zginą Claude i uruchamiacz, obciążenie w osobnej scope działa dalej aż do
limitu czasu albo limitów zasobów.

**Poprawka (najmniejsza wystarczająca):**

- `uruchom_obciazenie.py` przekazuje strażnikowi swój PID, czas startu (pole 22 `/proc/PID/stat`) i ścieżkę pliku
  końca. Plik końca jest zapisywany **wyłącznie** w funkcji `koniec()`, czyli przy normalnym zakończeniu uruchamiacza.
- `straznik_zasobow_6r.py` (tryb ogólny):
  - otwiera `pidfd` uruchamiacza, a **potem** porównuje czas startu z podanym;
  - niezgodność albo brak procesu oznacza tożsamość nieaktualną: wynik BLOCKED przed gotowością, obciążenie nie
    startuje;
  - od tej chwili `pidfd` wskazuje dokładnie ten proces, więc ponowne użycie PID nie ma znaczenia; koniec procesu to
    POLLIN na `pidfd`;
  - śmierć uruchamiacza bez pliku końca oznacza zakończenie **wyłącznie** zweryfikowanej scope `brb-obc-ID` tą samą
    eskalacją co dotąd (SIGTERM, potem SIGKILL, potem `cgroup.kill`), z weryfikacją celu i PID-ów; wynik BLOCKED;
  - wyścig startu: jeśli scope jeszcze nie istnieje, strażnik czeka przez okres karencji (domyślnie 5 s) na scope,
    która może być w drodze;
  - normalne zakończenie z plikiem końca nie wywołuje żadnej akcji.
- Progi P1–P10, W1–W9, B1 i twarde limity są bez zmian. Tryb QEMU strażnika jest bez zmian.

**Testy (grupa L, małe procesy `sleep`/`print`, bez presji pamięci):**

| Test | Wynik |
|---|---|
| L1 | SIGKILL prawdziwego uruchamiacza w trakcie obciążenia: scope zakończona po **0,9 s**, SIGTERM do 2 PID-ów, odrzuconych 0, znacznik BLOCKED „nieoczekiwanie”, brak pliku końca |
| L2 | normalne zakończenie: plik końca obecny, brak znacznika, wynik OK |
| L2b | normalne zakończenie przed startem obciążenia (atrapa): brak BLOCKED |
| L3 | nieaktualna tożsamość (żywy obcy proces, zły czas startu): BLOCKED, brak gotowości, obcy proces **żyje** |
| L3b | uruchamiacz już nie istnieje: BLOCKED |
| L4 | uruchamiacz ginie przed obciążeniem, scope pojawia się w karencji: scope zakończona |
| L4b | uruchamiacz ginie, scope się nie pojawia: BLOCKED bez sygnałów, < 10 s |

Pełna regresja strażnika (S, V, C, D, E, L): **59 / 0**, 43,3 s, maxrss testu 16,2 MiB. Po testach nie zostały żadne
jednostki `brb-*`. Warunek wstępny **PASS**, więc prace SHM zostały rozpoczęte.

**Ograniczenie:** jeśli scope obciążenia pojawi się dopiero po upływie karencji od śmierci uruchamiacza, strażnik już
zakończył pracę (BLOCKED), a obciążenie ograniczają tylko limity scope. W praktyce wymagałoby to opóźnienia
`systemd-run` powyżej 5 s.

## 3. Przyczyna źródłowa niepełnego wycofania (stan HEAD `3e8a96b`)

`shm_map` (`jadro/bws/shm_obiekty.inc`):

```cpp
if (mapped != o->stron) {
    while (mapped != 0) { --mapped;
        (void)VmmOdmapujStroneWspoldzielona(va(mapped), o->fizyczne[mapped]); }   // wynik IGNOROWANY
    return 0;                                                                      // brak rekordu, brak referencji
}
```

1. Prymityw `bool VmmOdmapujStroneWspoldzielona` zwraca `true` tylko dla Usuniety. **Brak i Blad zlewają się w
   `false`**, więc nawet sprawdzenie wyniku nie odróżniłoby „liścia nie ma” od „liść może istnieć”.
2. Wynik jest ignorowany, a transakcja zwraca 0 **bez rekordu mapowania i bez referencji** (`o->mapowania`).
3. Jeśli wycofanie strony skończy się Blad, liść utworzony przez transakcję może pozostać w przestrzeni procesu bez
   żadnych metadanych własności. Później `shm_close` (albo odebranie dostępu przy zakończeniu) wywołuje
   `shm_sprobuj_zwolnic`, które przy `mapowania == 0` oddaje ramki do PMM **przy żywym liściu**, co prowadzi do użycia
   po zwolnieniu.

Na modelu hosta dowodzi tego mutant R0 (dokładne zachowanie historyczne przy wstrzykniętym Blad wycofania).
Niezależna wyrocznia zgłasza: `ramka 0x10002000 zwalniana do PMM przy ZYWYM lisciu w zarejestrowanej przestrzeni`
(W6, W7, W8, W9, W11, W18, W22).

## 4. Granice transakcji (stan zmierzony w kodzie)

| Zdarzenie | Miejsce (przed poprawką) |
|---|---|
| kontrola uchwytu, dostępu i flag | początek `shm_map` |
| tablica metadanych (`kmalloc`) | **przed** jakimkolwiek mapowaniem; porażka zwraca 0 bez skutków ubocznych (W13) |
| rezerwacja slotu | wybór pierwszego `!aktywne`; slot nie jest oznaczany do publikacji (nikt inny nie wejdzie, patrz niżej) |
| pierwszy wpis tablicy stron | `VmmMapujStroneWspoldzielona(strona 0)` |
| porażka częściowa, wycofanie | `mapped != o->stron` |
| rekord widoczny | `mapy[slot] = {...}` po pełnym sukcesie |
| ochrona życia obiektu i rozliczenie referencji | `++o->mapowania` razem z rekordem |
| wynik | `adres` (sukces) albo 0 |

**Atomowość:** wywołania systemowe wchodzą przez SYSCALL z `SYSCALL_FMASK`, który czyści IF (bit 9).
`bws_nowoczesne_obsluz` nie włącza przerwań w ścieżce SHM, a jądro jest jednoprocesorowe (założenie
`sprzatanie_procesu.h`). Cała transakcja przebiega więc bez wywłaszczenia.

**Czy prymityw mapowania może zawieść po zmianie tablic?** `VmmMapujStroneWspoldzielona` sprawdza najpierw, czy liść
już istnieje (odmowa bez zmian). Następnie `mapuj_strone_wewnetrznie` może utworzyć tablice pośrednie (PDP, PD, PT)
i odmówić później (polityka 4C-S, polityka ramek kodu). **Liść jest zapisywany jako ostatni krok**, po nim są tylko
`invlpg` i `return true`. Nieudane wywołanie nie tworzy więc liścia. Może zostawić puste tablice pośrednie, które nie
są ramkami SHM i są zwalniane przy zniszczeniu przestrzeni.

**Rozróżnienie stron przy porażce strony `k`:**

| Strona | Klasyfikacja |
|---|---|
| `[0, k)` | liście utworzone przez tę transakcję (VMM odmawia mapowania na obecny liść) |
| `k` | porażka: ta transakcja nie utworzyła liścia; pod VA może być **wcześniej istniejący niezwiązany** liść (W10, W10c) |
| `(k, stron)` | nietknięte |
| wynik wycofania Usuniety albo Brak | liść tej transakcji nie istnieje |
| wynik wycofania Blad | liść **może** istnieć: niezgodna ramka, obcy liść, niespójne tablice albo brak zarejestrowanej przestrzeni. Własności nie da się rozstrzygnąć, więc zachowanie jest konserwatywne |

## 5. Ocena osiągalności w produkcji

**Nie wykazano osiągalności.** Analitycznie Blad wycofania zaraz po udanym zmapowaniu w tej samej atomowej
transakcji wymagałby jednego z warunków:

- zmiany liścia między mapowaniem a wycofaniem (wyklucza IF = 0 i jeden CPU);
- `!vmm_zainicjalizowany` albo `pml4_z_cr3() == nullptr` w trakcie wywołania systemowego procesu użytkownika;
- przestrzeni procesu niezarejestrowanej w rejestrze VMM. Dotyczy to tylko nowego prymitywu trójwartościowego.
  Proces użytkownika ma zawsze `przestrzen_adresowa` (kontrola schedulera), a samozakończenie 6-S.4 używa tej samej
  ścieżki `nullptr`;
- liścia zapisanego z innymi flagami niż U i SHARED (`MASKA_FLAG_LISCIA_4K` zawiera `PTE_SHARED`, polityka 4C-S nie
  usuwa U ani SHARED dla danych użytkownika; nie badano wszystkich gałęzi polityki).

Wada była **utajona**: przy założeniach A1–A4 (§13) jest nieosiągalna, ale nie ma dowodu, że te założenia są zawsze
spełnione. Nie twierdzę ani osiągalności, ani możliwości wykorzystania. Fikstury z Blad wycofania są **wstrzyknięte**,
a W10c i W11 są oznaczone jako celowo niespójne.

## 6. Semantyka transakcji: przed i po

| Przypadek | Przed (`3e8a96b`) | Po |
|---|---|---|
| pełny sukces | rekord, `mapowania++`, adres | bez zmian; rekord ma `wycofywane = false`, `stron = o->stron` |
| brak pamięci na metadane | 0, bez skutków | bez zmian (W13) |
| porażka strony 0 | 0, bez wycofania | bez zmian (W2) |
| porażka strony `k`, wszystkie wycofania Usuniety/Brak | 0, brak rekordu | **warunek A:** 0, brak rekordu, TLB unieważnione, slot wolny (W3, W4, W5) |
| porażka strony `k`, co najmniej jedno wycofanie Blad | 0, **brak rekordu, brak referencji**, liść bez właściciela | **warunek B:** 0; rekord `wycofywane = true` obejmujący **tylko** strony `[0, k)`; `mapowania++`; slot zajęty; dokończenie w sprzątaniu procesu |
| prymityw wycofania | `bool`: Brak i Blad nierozróżnialne | trójwartościowy `VmmOdmapujStroneWspoldzielonaWPrzestrzeni(nullptr, …)`, ta sama weryfikacja VA, flag i tożsamości ramki, z `invlpg` |
| po Blad | pętla trwa (błąd ignorowany) | pętla trwa: każda utworzona strona jest próbowana dokładnie raz (ograniczone przez `stron ≤ 512`) |
| `shm_unmap` na adresie rekordu wycofania | nie dotyczy | odmowa (0), liście nietknięte (rekord nie jest mapowaniem użytkownika) |
| sprzątanie procesu | wszystkie strony `o->stron` | strony `[0, m.stron)`; dla pełnych rekordów `m.stron == o->stron`, więc bez zmian |

Powrót do Ring 3 przy nierozstrzygniętym rekordzie **nie jest blokowany**. Uzasadnienie:

- ewentualny pozostały liść wskazuje ramkę obiektu, do którego proces miał prawo dostępu w chwili mapowania;
- ramka jest chroniona referencją rekordu (`mapowania > 0`), więc nie wróci do PMM;
- przypadek niezgodnej ramki (W11) jest stanem niespójnym, który transakcja zastała, a nie utworzyła; jego ramki nie
  są zwalniane.

Blokada Ring 3 wymagałaby zmiany schedulera, a tej zmiany nie uzasadnia żadne ustalenie.

## 7. Niezmienniki własności i życia

1. Sukces publikuje dokładnie jeden rekord (`wycofywane = false`, `stron = o->stron`) i jedno `mapowania++` (W1).
2. Porażka spełnia A albo B. Rekord wycofania nie jest porzucany, dopóki jakaś strona `[0, stron)` może mieć liść.
   Dokończenie następuje tylko przy wyniku ≥ 0 każdej strony (W6–W9, W18).
3. Ramka SHM wraca do PMM wyłącznie przez `shm_sprobuj_zwolnic` przy `mapowania == 0`. Wyrocznia sprawdza tablice
   wszystkich zarejestrowanych przestrzeni i TLB przy każdym `ZwolnijRamke`.
4. Wcześniej istniejący liść pod VA strony porażki nie jest dotykany przez wycofanie ani przez sprzątanie rekordu
   (W10, W10b, W10c).
5. Referencja rekordu jest zmniejszana dokładnie raz, w chwili skasowania rekordu. Ponowienia z Brak nie liczą drugi
   raz (W9, W18: `mapowania` 2 → 2 → 2 → 1, ponowne wywołanie idempotentne).
6. Obiekt nie znika przy rekordzie wycofania, także po `shm_close` (W6–W8, W18).
7. Trwały Blad prowadzi do istniejącego stanu `BladTerminalny`: slot procesu nigdy nie wraca do puli, rekord, obiekt
   i jego generacja zostają, ramki nie wracają do PMM (W11).
8. Nieudane wycofanie nie jest raportowane jako sukces: `shm_map` zwraca 0, `shm_odmapuj_procesu` zwraca `false`,
   a etap Shm jest ponawiany do `MAKS_PROB`.

## 8. Dokładne zmiany produkcyjne

Jedyny zmieniony plik produkcyjny: `jadro/bws/shm_obiekty.inc` (`8444aade…` → `6946638414d6fc85…`, +27/−6). Pliki
`vmm.cpp`, `vmm_odmapowanie_shm.h`, `sprzatanie_procesu.h`, `bws_nowoczesne.cpp`, PMM, scheduler i PZB są bez zmian.

- `ShmMapowanie`: nowe pola `bool wycofywane` i `uint32_t stron` (zakres stron objętych rekordem). To istniejące
  rekordy mapowań; nowy podsystem nie powstał.
- `shm_map`, wycofanie: prymityw trójwartościowy, akumulacja wyniku, warunek B (rekord `{…, true, utworzone}` i
  `++o->mapowania`), zwrot 0. Pełny sukces: rekord `{…, false, o->stron}`.
- `shm_unmap`: pomija rekordy `wycofywane`.
- `shm_odmapuj_procesu`: iteracja po `min(m.stron, o->stron)` stronach; opis niezmienników uzupełniony.

Zachowane bez zmian:

- kolejność blokad (`BlokadaVMM` wewnątrz prymitywów, bez nowych blokad);
- unieważnienie TLB w aktywnej przestrzeni (prymityw: `cel == aktualne` → `invlpg`);
- kontrola tożsamości ramki 6-S.5a;
- rozróżnienie Brak i Blad;
- semantyka `shm_unmap` dla zwykłych mapowań (Brak nadal oznacza porażkę);
- brak pętli nieograniczonych.

Kontrola składni jednostki jądra (`x86_64-linux-gnu-g++-13 KERNEL_CXXFLAGS -Os -fsyntax-only
jadro/bws/bws_nowoczesne.cpp`, bez obiektu): kod 0, **0 ostrzeżeń** (`-Wall -Wextra -Wpedantic`). To nie jest budowa
jądra.

## 9. Fikstury hosta i wyniki

`testy/test_6s4_cykl_shm_host.cpp` (g++-13, ASan/UBSan) wykonuje **prawdziwe** `shm_obiekty.inc`,
`sprzatanie_procesu.h` i `vmm_odmapowanie_shm.h`.

Rozszerzenia atrap:

- porażka mapowania po N wywołaniach, bez tworzenia liścia (jak `vmm.cpp`);
- hak przed wycofaniem (wypełnienie TLB albo celowa niespójność);
- Blad per VA w obu prymitywach odmapowania, z liściem pozostawionym na miejscu;
- odmowa `kmalloc`.

Zmiany istniejących fikstur:

- T8 liczy wywołania prymitywu trójwartościowego, bo zmienił się prymityw wycofania;
- pomocnik `ramka_obiektu` zgłasza jawny FAIL dla przedwcześnie zwolnionego obiektu zamiast dereferencji `nullptr` (§10).

| Fikstura | Pokrycie (wymagania dyrektywy) | Wynik |
|---|---|---|
| W1 | pełne mapowanie, jeden rekord, zgodne liczniki | PASS |
| W2 | porażka przed pierwszym liściem | PASS |
| W3, W4 (+W5) | porażka po jednym i po kilku liściach; pełne wycofanie; TLB unieważnione; slot wolny; dokładne zasoby | PASS |
| W6, W7, W8 | Blad wycofania pierwszej, środkowej i ostatniej utworzonej strony; rekord nie jest mapowaniem; zamknięcie uchwytu w trakcie; zwykłe zakończenie i zakończenie po wyjątku (ta sama ścieżka) | PASS |
| W9 | wiele Blad; zakończenie wymuszone; liść usunięty w próbie 1 daje Brak przy prawowitym ponowieniu | PASS |
| W10, W10b | wcześniej istniejący niezwiązany liść pod stroną porażki; rekord nie obejmuje tej strony | PASS |
| W10c [NIESPÓJNA] | obcy liść U\|SHARED tej samej ramki pod stroną porażki: nieusunięty | PASS |
| W11 [NIESPÓJNA] | liść z nieoczekiwaną ramką; błąd terminalny; PID i generacja nieużyte ponownie; zmierzona retencja | PASS |
| W13 | brak pamięci na metadane przed mapowaniem | PASS |
| W18 | żywy niezwiązany uczestnik; ponowienie bez podwójnego liczenia; zamknięcie uchwytu | PASS |
| W22 | 24 cykle (sukces, Blad wycofania, pełne wycofanie, 3 tryby zakończenia): `g_zajete` puste, `kmalloc` 0, `shm_zajete` 0 | PASS |

Wynik: **`[6S4] asercje ok=1712 fail=0 naruszenia_zwolnien=0`** (6-S.5a: 1134). Mierzona retencja terminalna W11:
9 ramek zajętych (3 obiektu, 1 obca, prywatne procesów 2 + 2, nowy obiekt 1), 1 rekord, 3 bloki `kmalloc`. To
zamierzone: stan bezpieczny zamiast zwolnienia.

## 10. Mutacje

Runner `narzedzia/brb/mutanty_shm_6s5a.py` używa infrastruktury trwałości z 6-S.5a-H:

- dziennik JSONL z `fsync`, tożsamość kampanii, klucze SHA-256, PRZERWANY przy wznowieniu;
- jeden podproces naraz; `setsid`, PDEATHSIG, RLIMIT_FSIZE 64 MiB, CORE 0, limity czasu kompilacji 300 s i testu
  120 s;
- bez RLIMIT_AS, bo ASan rezerwuje terabajty przestrzeni cienia; pamięć ogranicza scope uruchamiacza.

Definicje 21 mutantów 6-S.4 i 6-S.5a są importowane z `mutanty_6s4.py`. Jedyna dostosowana to M16: ten sam błąd
(ramka strony 0) na nowym tekście wycofania. Historyczne katalogi kampanii nie są dotykane.

**Kampania `6s5a-shm-2` (rozstrzygająca):** ORYGINAL PRZEŻYŁ; **33/33 WYKRYTE asercjami**, 0 przeżyłych,
0 niepoliczonych, drzewo niezmienione, 108,8 s.

| Mutant | Celowana własność | Wykrywające fikstury (FAIL) |
|---|---|---|
| R0 historyczne wycofanie (stan `3e8a96b`) | brak rekordu i referencji przy Blad | W6, W7, W8 (wyrocznia: ramka do PMM przy żywym liściu), W9, W11, W18, W22; łącznie 114 |
| R1 ignorowany wynik wycofania | warunek B | W6–W11, W18, W22 (108) |
| R2 przedwczesne porzucenie rekordu | metadane własności | W6–W11, W18, W22 (85) |
| R3 referencja zwolniona przed odmapowaniem | ochrona życia | W6–W11, W18, W22 (290) |
| R4 niezgodność ramki jako Brak | tożsamość ramki | W11, T3, T3b, wyniki VMM (22) |
| R5 wycofanie obejmuje stronę porażki | niezwiązany liść | W10 (11), W2–W11, T8 (28) |
| R6 publikacja niekompletnego mapowania | brak sukcesu przy Blad | W6–W11, W18, W22 (39) |
| R7 podwójne zwolnienie referencji | dokładnie jedno zmniejszenie | W18, W22 (187) |
| R8 przedwczesne ponowne użycie slotu procesu | PID i generacja | W11 + 7 scenariuszy 6-S.4 (8) |
| R9 rekord obejmuje wszystkie strony | zakres rekordu | W6–W11 (17) |
| R10 sprzątanie ignoruje zakres rekordu | zakres rekordu | W6–W8, W10 (11) |
| R11 `shm_unmap` widzi rekord wycofania | rekord nie jest mapowaniem | W6 (1) |
| H0, M1–M19, M3b | regresje 6-S.4 i 6-S.5a | 21/21 asercjami |

**Kampania `6s5a-shm-1` (zachowana jako dowód):** 33/33 wykryte, ale 11 jako WYKRYTY_SANITIZER. W 5 przypadkach
(M2, M4, M10, M14, R4) jedynym sygnałem był UBSan `load of null pointer` w pomocniku testu `ramka_obiektu`
(odczyt ramek obiektu przedwcześnie zwolnionego przez mutanta), bez linii FAIL. Prawdopodobna przyczyna braku linii
FAIL: przerwanie przez UBSan przed opróżnieniem buforowanego stdout. Nie zostało to zweryfikowane. Ponieważ to
słabszy dowód niż wyrocznia, pomocnik zgłasza teraz jawny FAIL, a kampania została powtórzona pod nową tożsamością
(`-2`).

## 11. Pomiary zasobów

Wszystkie obciążenia uruchamiał uruchamiacz: osobna scope, High 768M / Max 1G / Swap 0, strażnik poza scope agenta.

| Obciążenie | Czas | `memory.peak` scope | Zdarzenia high/max/oom |
|---|---|---|---|
| host-6s4-1 (kompilacja + test) | 3,6 s | 225,7 MiB | 0 |
| kampania-shm-1 (34 przebiegi) | 108,3 s | 216,1 MiB | 0 |
| kampania-shm-2 (34 przebiegi) | 108,8 s | 216,6 MiB | 0 |
| regresje-1 (7 testów) | 11,6 s | 398,0 MiB | 0 |
| skladnia-1 (`-fsyntax-only`) | <1 s | 28,1 MiB | 0 |
| testy strażnika (59) | 43,3 s | proces testu 16,2 MiB | 0 |

Swap scope: 0 we wszystkich przebiegach. Wszystkie wyniki uruchamiacza: ZAKOŃCZONE, kod 0.

## 12. Regresje (g++ 13.4, polecenia receptur Makefile, wyjścia w `.brb-build/6s5a-shm/regresje/`)

| Test | Wynik |
|---|---|
| cykl życia SHM i maszyna stanów sprzątania (`test_6s4_cykl_shm_host`) | **1712 / 0** |
| zakończenie procesu (`test_zakonczenie_procesu_host`) | 4063 / 0 |
| punkt zwrotu wywołania systemowego | 34 / 0 |
| synchronizacja VMM | 10752 / 0 |
| walidacja zakresów VMM | 113 / 0 |
| **K15 / 4C-S2 (`test_4cs2_ramki_kodu_host`, historyczny)** | **689 PASS / 0 FAIL** |
| atrapa audytora 4C-S2 (ten sam przepis) | 12 / 0 |
| 4C-S W^X | 114 / 0 (część z ELF jądra: NIE URUCHOMIONO, brak ścieżki, bo nie budowano jądra) |

## 13. Założenia i decyzje

- **A1** jeden CPU. **A2** `shm_map` wykonywane z IF = 0 (SYSCALL_FMASK). **A3** przestrzeń procesu wywołującego jest
  zarejestrowana w rejestrze VMM (ta sama ścieżka co samozakończenie 6-S.4). **A4** liść SHM zawsze ma U\|SHARED i
  dokładny PA. A2 i A4 sprawdzono w kodzie; A1 i A3 przyjęto z dokumentacji 6-S.4; całości nie sprawdzono natywnie.
- Jeśli A3 nie zachodzi, wycofanie zwraca Blad dla każdej strony. Wynik jest konserwatywny (rekord zostaje,
  wyciek zamiast zwolnienia), ale nie jest regresją bezpieczeństwa. To ryzyko zmiany zachowania, którego nie można
  sprawdzić bez weryfikacji natywnej.
- Decyzja: nie dodano trójwartościowego prymitywu dla bieżącego CR3 w `vmm.cpp`. Istniejący prymityw
  `…WPrzestrzeni(nullptr, …)` daje tę samą semantykę bez zmian w VMM i bez nietestowalnego kodu.
- Decyzja: bez ponawiania wycofania w trakcie życia procesu. Rekord wycofania zajmuje jeden z 8 slotów do
  zakończenia procesu. Dokończenie odbywa się wyłącznie w istniejącej maszynie sprzątania (ograniczone `MAKS_PROB`).
- Decyzja: bez blokady powrotu do Ring 3 (uzasadnienie w §6).

## 14. Pozostałe ryzyka stanu terminalnego

- Trwały Blad: proces trafia w `BladTerminalny` z celowym wyciekiem (ramki obiektu, rekord, przestrzeń, slot PID).
  W11 mierzy to na hoście; zachowanie natywne nieznane.
- Obcy liść pod VA strony porażki (W10, W10c) zostaje w przestrzeni procesu do jej zniszczenia. Zniszczenie
  przestrzeni zeruje liście SHARED bez zwalniania ramek (`vmm.cpp`, 6-S.4), a liście prywatne zwalnia.
- Liść z niezgodną ramką (W11): ramka obca nie jest przypisana żadnemu rekordowi; jej los zależy od jej właściciela.
  Ten stan jest celowo niespójny i nieosiągalny przy A1–A4.
- Wyczerpanie 8 slotów mapowań przez rekordy wycofania jest możliwe tylko przy powtarzających się Blad
  (nieosiągalnych przy A1–A4).

## 15. Zadania audytora odłożone do końcowej fazy 6-S.5a (nie realizowane tutaj)

1. Walidacja MAXPHYADDR na podstawie zweryfikowanych możliwości CPU gościa.
2. Walidacja możliwości dużych stron (PSE, 1 GiB).
3. Szacunek najgorszego przypadku pamięci dla obecnych limitów audytora.
4. Pełne wykonanie kampanii A1–A31.
5. Kompletna inwentaryzacja ścieżek mapowania.
6. Niezależne wyliczanie korzeni.
7. Weryfikacja natywna audytora.
8. Linia bazowa wydajności.

## 16. Artefakty

| Plik | SHA-256 (prefiks) |
|---|---|
| `jadro/bws/shm_obiekty.inc` | `6946638414d6fc85` |
| `testy/test_6s4_cykl_shm_host.cpp` | `7c7a3d93f6560ef7` |
| `narzedzia/brb/mutanty_shm_6s5a.py` (nowy) | `5362530641e6d542` |
| `narzedzia/brb/straznik_zasobow_6r.py` | `bf28b5a1a1307530` |
| `narzedzia/brb/uruchom_obciazenie.py` | `a1cc54088e3d8412` |
| `narzedzia/brb/test_straznik_ogolny.py` | `4b765ac0519cd26c` |

Katalogi:

- `.brb-build/6s5a-shm/{przed, straznik-testy, host, kampania-shm-1, kampania-shm-2, regresje, skladnia, obciazenia}`.
- Dzienniki kampanii: `dziennik.jsonl` (68 rekordów każdy), `raport.json`, pełne `wyjscie.log` i źródła każdego
  mutanta.

## 17. Werdykt

| Obszar | Wynik |
|---|---|
| warunek wstępny: nadzór życia uruchamiacza (59/0) | **PASS** |
| poprawka transakcyjnego wycofania `shm_map` (host, 1712/0) | **PASS na modelu hosta** |
| mutacje SHM 33/33 asercjami | **PASS** |
| regresje hosta, w tym K15 689 | **PASS** |
| osiągalność historycznej wady w produkcji | **NIEUSTALONA** (analitycznie nieosiągalna przy A1–A4) |
| weryfikacja natywna, budowa jądra, świeże artefakty | **NIE URUCHOMIONO** (odłożone do końcowej integracji 6-S.5a) |
| pełna kampania audytora A1–A31 | **NIE URUCHOMIONO** |

Faza 6-S.5a: **NIEUKOŃCZONA**. ZT-12: **OTWARTE**. TCG: **BLOCKED**. Gotowość produkcyjna: **niepotwierdzona**.
Zmiany niezatwierdzone (bez commitów). **Prośba o akceptację właściciela przed dalszymi krokami.**
