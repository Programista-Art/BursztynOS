# Faza 6-S.4 — cykl życia pamięci współdzielonej (SHM) i sprzątanie procesu (defekt F6)

Status kamienia: **implementacja i weryfikacja hosta zakończone; brama KVM = PARTIAL** (jedna sesja wykonana; werdykt
jądra diagnostycznego `FAIL 49/51` wyłącznie z powodu błędnego oczekiwania w sterowniku diagnostycznym — §10.3).
Oczekuje na akceptację właściciela. Brak commitów, gałęzi, worktree, push, stash, resetów.

> TWIERDZENIE TO NIE DOWÓD. PAMIĘĆ TO NIE STAN BIEŻĄCY. WYKONANIE TO NIE WYNIK. KONCEPCJA TO NIE IMPLEMENTACJA.
> DYSKUSJA TO NIE AUTORYZACJA. PEWNOŚĆ TO NIE POPRAWNOŚĆ. NIEZNANE JEST DOPUSZCZALNE. LOGIKA PRZED TECHNOLOGIĄ.

Status pozostałych bram (bez zmian): **6-R PARTIAL**, **TCG referencyjny BLOCKED**, **pełna Faza 8 niezaimplementowana**,
**gotowość produkcyjna niepotwierdzona**. ZT-12 **nie jest w pełni rozwiązane** (§14).

---

## 1. Zweryfikowana linia bazowa

| Element | Wartość |
|---|---|
| Gałąź / HEAD | `feature/bootloader` / `d1706f1` (commit właściciela z pakietem 6-S.1) |
| Kompilator | `x86_64-linux-gnu-gcc-13` / `x86_64-linux-gnu-g++-13` 13.4.0 (Ubuntu 13.4.0-10ubuntu1); host: `g++-13` 13.4.0 |
| Jądro bazowe (eksport `git archive d1706f1`, poza drzewem, GCC 13) | ELF `7776c226…5a12ad7`, okrojone `73bddf0b22398486f20c9c796cf65d4e220b7d0176e43722ab7bcf4daf3c1dc4` |
| BRB (tylko odczyt, zaakceptowany) | `.brb-build/uefi/brb-x64.efi` `b91f40441b3316c164596b6356d676fc5263d3940e1b1e8178fccb5960aeb62c` |
| `system_operacyjny.bin` w drzewie przed budową 6-S.4 | `d693a91b…7120d1c1` (kopia: `.brb-build/6s4/przed-budowa/`) |

Wszystkie wywołania kompilatora w budowach 6-S.4 to GCC 13 (`x86_64-linux-gnu-g++-13` ×122, `x86_64-linux-gnu-gcc-13`
×111 w pełnej budowie; zero `gcc-15`/`g++-15`). Wyjątek opisany w §16 (generator hosta wymuszony przez `make -B`).

## 2. Potwierdzona przyczyna źródłowa (F6)

Ścieżka zakończenia **zewnętrznego** (BWS 97 / eskalacja timera / `scheduler_zazadaj_zakonczenia`) kończyła się w
`posprzataj_zakonczone_procesy` (kontekst timera). Przed 6-S.4:

1. `bws_nowoczesne_posprzataj_proces(pid, false)` dla każdego rekordu mapowania SHM **zmniejszało `mapowania` i wołało
   `shm_sprobuj_zwolnic`**, ale liście usuwało wyłącznie przy `aktywny_cr3 == true`. Przy `false` (zawsze w reaperze)
   ostatni uczestnik zwracał ramki do PMM, gdy jego **zarejestrowana** przestrzeń nadal miała liście `U|SHARED`
   (`P|U|NX|[W]`) wskazujące te ramki.
2. Gałąź pominięcia zniszczenia przestrzeni (brak translacji korzenia, CR3 = 0, CR3 = bieżące, brak hooka) mimo to
   zwalniała stos jądra, kasowała `oczekuje`, zerowała `proces.przestrzen_adresowa` i ustawiała `PROCES_PUSTY` — PID
   wracał do puli, a przestrzeń zostawała zarejestrowana (osierocona) z liśćmi do ramek już wolnych w PMM.
3. Wynik `ZniszczPrzestrzenAdresowaProcesu` był `void` — reaper nie odróżniał „zniszczona” od „odmowa”.

Dowód wykonawczy (nie tylko analiza): fikstura historyczna **H0** (odtworzona dawna implementacja w strukturze po
wydzieleniu) w teście hosta daje **68 FAIL**, pierwszy: `ramka 0x10002000 zwalniana do PMM przy ZYWYM lisciu w
zarejestrowanej przestrzeni` (§9). Na nowym kodzie ta sama fikstura przechodzi.

Eksploatowalność **nie jest twierdzona**: w oknie (1) kod wykonuje się prostoliniowo przy IF = 0 na jednym CPU bez
alokacji ramek przed zniszczeniem przestrzeni. Gałąź (2) tworzy jednak trwały stan, w którym wolne ramki PMM pozostają
zmapowane U w zarejestrowanej przestrzeni (pieczętowanie K15 sprawdza tylko aliasy HHDM i VA = PA) — naruszenie
niezmienników niezależnie od tego, czy ktoś je dziś wykorzystuje.

Kolejność dla ramek prywatnych w `zniszcz_hierarchie_procesu`: przed 6-S.4 `ZwolnijRamke(fiz)` poprzedzało
`tabela[i] = 0` (przestrzeń już wyrejestrowana i nieaktywna, IF = 0 — bez wykonywalnego okna). Poprawione dla tego samego
niezmiennika (liść przed ramką); poza tym ścieżka bez zmian.

## 3. Dokładne zmiany źródeł

| Plik | Zmiana |
|---|---|
| `jadro/mm/vmm_odmapowanie_shm.h` (nowy, 51 l.) | Czysty szablon `VmmOdmapowanieShm::odmapuj(ops, pml4, va, aktywna)` → `Usuniety / Brak / Blad`. Sprawdza wyrównanie i dolną połowę, `U` na poziomach pośrednich, brak `PS`, liść `U|SHARED` (obcy liść = `Blad`, nie usuwany). Zerowanie liścia, potem `invlpg` tylko dla aktywnej przestrzeni. |
| `jadro/mm/vmm.cpp` | `zniszcz_hierarchie_procesu` (l. ~1942): `tabela[i] = 0` przed `ZwolnijRamke`. `przestrzen_procesu_zarejestrowana` (l. 2613). `VmmOdmapujStroneWspoldzielonaWPrzestrzeni(pml4, va)` (l. 2625): `BlokadaVMM`, tylko zarejestrowana przestrzeń procesu (nullptr = bieżące CR3), `static_assert` zgodności bitów. `VmmZniszczPrzestrzenProcesuSprawdzona(pml4)` (l. 2843): 0 zniszczona, 1 aktywna (= bieżące CR3), 2 niepoprawna/niezarejestrowana/baza, 3 VMM niegotowy. `ZniszczPrzestrzenAdresowaProcesu` = cienka otoczka (loader) — **zmiana zachowania**: przestrzeń niezarejestrowana nie jest już niszczona (każdy wywołujący tworzy przestrzeń przez `UtworzPrzestrzenAdresowaProcesu`, która rejestruje). Blok `#if BURSZTYN_DIAG_SHM_6S4` (domyślnie 0): `VmmDiagMapowaniaRamki`, `VmmDiagPrzestrzenZarejestrowana`. |
| `jadro/mm/pamiec.h` | Deklaracje dwóch nowych funkcji VMM. |
| `jadro/bws/shm_obiekty.inc` (nowy, 268 l.) | Sekcja SHM przeniesiona **bez zmian semantyki** z `bws_nowoczesne.cpp` (dołączana w jego anonimowej przestrzeni nazw), aby test hosta wykonywał ten sam kod. Nowe: `shm_odmapuj_procesu` (rekord zwalniany dopiero po `Usuniety/Brak` dla wszystkich stron; przy `Blad` rekord, licznik i ramki zostają), `shm_odbierz_dostep_procesu`, `shm_posprzataj_przy_zakonczeniu`, `shm_krok_sprzatania_odroczonego`. Hak `SHM_HAK_PRZED_ZWOLNIENIEM_RAMKI(pa)` — w produkcji `((void)0)`. |
| `jadro/bws/bws_nowoczesne.cpp` | `#include "shm_obiekty.inc"`; `bws_nowoczesne_posprzataj_proces` (l. 1477) woła `shm_posprzataj_przy_zakonczeniu(pid, aktywny_cr3)`: przy `true` (samozakończenie/wyjątek w CR3 procesu) usuwa liście z `invlpg`; przy `false` **nie** zwalnia rekordów (zostają dla etapu Shm). Nowe `extern "C" bws_nowoczesne_odmapuj_shm_procesu` (l. 1487). Blok diagnostyczny (hak + akcesory `bws_diag6s4_*`) pod `BURSZTYN_DIAG_SHM_6S4`. |
| `jadro/bws/sprzatanie_procesu.h` (nowy, 100 l.) | Czysta maszyna stanów sprzątania odroczonego (§4) + klasyfikacja etapu Przestrzeń. |
| `jadro/bws/scheduler.cpp` | `ZasobyDoZwolnienia` + `SprzatanieProcesu::Stan etap`, `blad_terminalny`. Reaper (l. 590–700) przepisany na maszynę stanów; `zglos_blad_terminalny_sprzatania` jako `noinline, cold` (bufor logu poza ramką przerwania). Słabe deklaracje `VmmZniszczPrzestrzenProcesuSprawdzona`, `bws_nowoczesne_odmapuj_shm_procesu`. Reset `etap` przy uzbrajaniu sprzątania (l. 1656, 1720). `zazadaj_zakonczenia_impl` (l. 1716): brak ponownego uzbrojenia slotu w stanie terminalnym. |
| `jadro/rdzen/kernel.cpp` | Wyłącznie `#if BURSZTYN_DIAG_SHM_6S4`: sterownik testu natywnego (pętla PID 0). Produkcja: kod nieobecny. |

Pliki testowe i narzędzia: `testy/test_6s4_cykl_shm_host.cpp` (639 l.), `narzedzia/brb/mutanty_6s4.py` (185 l.),
`narzedzia/brb/sesja_6s4.py` (232 l.), `narzedzia/fixtures/shm_6s4_program.cpp` (135 l., fikstura Ring 3).
Dokument: `docs/brb/faza-6-s-1-pakiet-decyzyjny.md` — dopisany §15.1 (rozstrzygnięcia D-01…D-09), historia nienaruszona.
Nie zmieniono: `coroutine_handle`, `programy/husarz/work.h`, skryptów linkera, HHDM, architektury CR3, wejścia
natywnego, BRB, PZB, limitów, progów watchdoga, timeoutów VirtIO-BLK.

**Dowód braku wpływu kodu diagnostycznego na produkcję:** okrojone jądro produkcyjne zbudowane przed dodaniem kodu
diagnostycznego i po nim jest **bajtowo identyczne** (`cmp`; `.text/.rodata/.data` identyczne SHA).

## 4. Poprawiona maszyna stanów (sprzątanie odroczone)

```
                 posprzataj_bws()==false (PCM czeka) -> Ponow (bez limitu, jak przed 6-S.4; dalej nie przechodzi)
   [Bws] --ok--> [Shm] --odmapuj_shm()==true--> [Przestrzen] --Zniszczona--> [Gotowe] -> zakoncz(): stos jadra,
                   |  false: Ponow (licznik)        |  Aktywna: Ponow (licznik)               slot PUSTY (PID do puli)
                   |                                |  Niepoprawna: -> [BladTerminalny]
                   +-- proby >= 64 --> [BladTerminalny] <-- proby >= 64 --+
   [BladTerminalny]: jeden log "[SPRZATANIE] BLAD TERMINALNY", blad_terminalny = true, oczekuje = false (jawnie),
                     slot pozostaje PROCES_KONCZACY (loader bierze tylko PUSTY), przestrzen niezniszczona, ramki
                     niezwolnione (wyciek zamiast aliasu), zazadaj_zakonczenia_impl nie uzbraja ponownie.
```

- Każdy etap kończy się sukcesem co najwyżej raz; ponowienie wznawia od etapu, na którym stanięto (BWS/GUI i
  `posprzataj_proces(pid,false)` nie są powtarzane po sukcesie; referencje SHM nie są zmniejszane ponownie).
- Jeden krok na tick na proces; ponowienia etapów Shm/Przestrzeń ograniczone `MAKS_PROB = 64` (≈ 0,64 s przy 100 Hz)
  — brak nieograniczonej pętli w ISR.
- Klasyfikacja etapu Przestrzeń: brak przestrzeni → Zniszczona; brak translacji korzenia / CR3 = 0 / brak hooka VMM /
  VMM 2 lub 3 → Niepoprawna; CR3 = bieżące lub VMM 1 → Aktywna; VMM 0 → Zniszczona (+ wyczyszczenie wskaźnika).
- Etap Shm z nieprzetłumaczalną przestrzenią nie zwalnia żadnej referencji (VMM odrzuca niezarejestrowaną przestrzeń).

## 5. Niezmienniki (każdy z testem i mutantem)

| # | Niezmiennik | Egzekwowanie | Test / mutant |
|---|---|---|---|
| N1 | Ramka SHM nie wraca do PMM, dopóki istnieje liść niebezpośredni zależny od jej życia | rekord i `mapowania` zwalniane po `Usuniety/Brak` dla wszystkich stron; `ZwolnijRamke` tylko przy `mapowania == 0`, braku dostępu i wiadomości | wyrocznia przy każdym `ZwolnijRamke`; M1, M2, M7, H0; KVM: hak `VmmDiagMapowaniaRamki` = 0 naruszeń |
| N2 | Brak zmniejszenia licznika, gdy liść istnieje | `Blad` → rekord zostaje | M2, M4; `blad-odmapowania-trwaly` |
| N3 | Sprzątanie nie jest „zakończone” przy niezniszczonej przestrzeni lub SHM | maszyna stanów; `oczekuje = false` tylko po `Gotowe` albo w jawnym stanie terminalnym | M3, M3b, M8, M9 |
| N4 | Brak ponownego użycia ramek przy możliwie ważnych translacjach | `invlpg` po zerowaniu liścia aktywnej przestrzeni; nieaktywna: przełączenie CR3 bez PCID zrzuciło wpisy nie-globalne | wyrocznia TLB; M6 |
| N5 | Ramki współdzielone z żywym uczestnikiem pozostają ważne | `shm_sprobuj_zwolnic` warunki; usuwane są tylko liście przestrzeni kończącego się procesu | M7, M10; KVM: B działa po zakończeniu twórcy |
| N6 | PID/generacja nie wracają do puli przedwcześnie | `PROCES_PUSTY` wyłącznie w `zakoncz()` po `Gotowe`; stan terminalny trzyma `KONCZACY` | M5; `pominiete-zniszczenie:*` |
| N7 | Brak zarejestrowanej przestrzeni wskazującej zwolnione ramki | wyrejestrowanie → liście → ramki → tablice; odmowa = stan terminalny bez zwolnień | `kontrola_po_sprzataniu`, `metadana:*`; KVM: `brak-zarejestrowanej-przestrzeni` |
| N8 | Ograniczone ponowienia w ISR | `MAKS_PROB` | M13 |

## 6. Blokady, przerwania i kolejność TLB; punkty linearyzacji

Model bez zmian: jeden CPU (BSP), syscalle wchodzą z IF = 0 (`IA32_FMASK`; `sti` tylko w jawnych punktach oczekiwania),
reaper działa w kontekście timera przy IF = 0, `BlokadaVMM` wyłącza przerwania, kolejność VMM → PMM, CR4.PCIDE = 0.
Operacje na tabeli SHM (syscall albo reaper) nie przeplatają się. Punkty linearyzacji:

1. **LP1 — usunięcie mapowania:** jeden zapis `lisc = 0` pod `BlokadaVMM`; dla aktywnej przestrzeni natychmiast
   `invlpg(va)`. Przestrzeń nieaktywna nie ma wpisów TLB (liście U bez bitu G, CR4.PCIDE = 0, przełączenie CR3 je zrzuca).
2. **LP2 — zwolnienie rekordu:** `m = {}` i `--mapowania` po LP1 dla wszystkich stron rekordu.
3. **LP3 — zwrot ramek:** `ZwolnijRamke` (blokada PMM) w `shm_sprobuj_zwolnic` po LP2 ostatniego rekordu.
4. **LP4 — zniszczenie przestrzeni:** wyrejestrowanie (koniec widoczności dla VMM/audytu) → zerowanie liści
   (`SHARED` bez zwolnienia; prywatne: liść, potem ramka) → tablice.
5. **LP5 — zwolnienie slotu:** stos jądra, potem `PROCES_PUSTY`.

Przy samozakończeniu/wyjątku SHM jest usuwane w CR3 procesu (`aktywny_cr3 = true`, `invlpg`), reaper widzi brak rekordów.

## 7. Zachowanie przy pominiętym lub nieudanym zniszczeniu

| Fikstura (host) | Wynik |
|---|---|
| brak translacji korzenia od początku | etap Shm nie może zweryfikować liści → ponowienia → po 64 terminalny; żadna referencja nie zwolniona; ramka współdzielona z żywym uczestnikiem zajęta |
| brak translacji / CR3 = 0 / brak hooka VMM **po** udanym etapie Shm (`metadana:*`) | terminalny natychmiast; przestrzeń nie uznana za zniszczoną (wskaźnik zachowany); ramki prywatne niezwolnione; slot `KONCZACY` |
| VMM 2 (niepoprawna) / 3 (niegotowy) | terminalny; jak wyżej |
| CR3 = bieżące (odroczenie) | `Ponow`; następny tick z innym CR3 kończy sprzątanie (`odroczone-zniszczenie-aktywnej`) |
| CR3 = bieżące trwale | po 64 próbach terminalny |
| trwały błąd odmapowania SHM | terminalny w etapie Shm; referencja, ramka, przestrzeń nietknięte |

## 8. Wyniki hosta

| Test (GCC 13, ASan/UBSan) | Wynik |
|---|---|
| `testy/test_6s4_cykl_shm_host.cpp` (nowy) | **1057 OK, 0 FAIL**, naruszenia zwolnień 0; 0,01 s, RSS 15,9 MiB |
| `test_4cs2_ramki_kodu_host` (K15/4C-S2) | 689 PASS, 0 FAIL |
| `test_audyt_tablic_4cs2.py` | 12 PASS, 0 FAIL |
| `test_4cs_wx_host` | 114 sprawdzeń, 0 błędów |
| `test_zakonczenie_procesu_host` | 4063, 0 błędów |
| `test_vmm_synchronizacja_host` | 10752, 0 błędów |
| `test_vmm_zakres_host` | 113, 0 błędów |
| `test_punkt_zwrotu_syscalla_host` | 34, 0 błędów |
| `test-file-watch-host` (kompiluje `bws_nowoczesne.cpp` z `.inc`) | 28/28 PASS |
| `test-r1a-pamiec-host` / `test-r1b-wejscie-host` | 507 / 195 PASS, skan instrukcji uprzywilejowanych 0 |
| `test-kursor-rozciagania-host` | rc = 0 |

Cztery z nich przy pierwszym wywołaniu z moimi ogólnymi flagami nie skompilowały się (brak definicji z ich receptur,
`-Werror` dla istniejącego kodu) — po uruchomieniu ich **własnych receptur Makefile** z podmienionym `g++-13` wszystkie
przechodzą. To nie były regresje.

Scenariusze testu 6-S.4 (wyrocznia: tablice stron wszystkich zarejestrowanych przestrzeni + TLB + bitmapa PMM przy
każdym zwolnieniu i w punktach pośrednich): zwykłe zakończenie (z jawnym `shm_unmap` żywego procesu), zakończenie po
wyjątku, wymuszone (ostatni uczestnik, dwa mapowania tej samej ramki), wielu uczestników z zakończonym twórcą,
zamknięcie uchwytu przy żywym mapowaniu, ostatni uczestnik, odroczone zniszczenie aktywnej przestrzeni, ponowienia
(PCM ×2 + 3 błędy VMM) bez podwójnego liczenia, cztery fikstury pominiętego zniszczenia, trzy fikstury metadanej po
etapie Shm, trwały błąd odmapowania, ponowne użycie PID (nowa instancja bez dostępu), zachowanie niezwiązanych
mapowań (prywatna strona innego procesu pod tym samym VA), 20 cykli bez wycieków (PMM, kmalloc, `shm_zajete`),
wyniki `odmapuj` (brak / obcy liść / bez `U` / aktywna z `invlpg` / niezarejestrowana / adresy spoza zakresu),
etapy maszyny stanów i limit prób.

## 9. Wyniki mutacji (`narzedzia/brb/mutanty_6s4.py`, g++-13 13.4.0, 34,1 s, RSS maks. 169 MiB)

Oryginał: przechodzi. **15/15 wykrytych asercją, 0 przeżyło, 0 niepoliczonych** (kompilacja/limit/infrastruktura nie
liczą się jako wykrycie). Drzewo robocze niezmienione (SHA-256 przed/po).

| Mutant | Wynik | Liczba FAIL | Pierwsza wykrywająca asercja |
|---|---|---|---|
| H0 implementacja historyczna | WYKRYTY | 68 | ramka zwalniana do PMM przy żywym liściu (`wymuszone-ostatni-uczestnik`) |
| M1 zwolnienie przed odmapowaniem | WYKRYTY | 50 | jw. |
| M2 referencja bez usunięcia liścia | WYKRYTY | 4 | jw. (`blad-odmapowania-trwaly`) |
| M3 przedwczesne zakończenie (niepoprawna przestrzeń) | WYKRYTY | 7 | `P[7].blad_terminalny && !P[7].oczekuje` |
| M3b zakończenie bez etapu Shm | WYKRYTY | 5 | `shm_mapowania[pid] == nullptr` |
| M4 podwójne liczenie przy ponowieniu | WYKRYTY | 7 | licznik obiektu w punkcie pośrednim |
| M5 przedwczesne ponowne użycie PID | WYKRYTY | 5 | `!P[7].slot_wolny` |
| M6 brak unieważnienia TLB | WYKRYTY | 5 | ramka zwalniana przy nieunieważnionym wpisie TLB |
| M7 zwolnienie ramki z żywym uczestnikiem | WYKRYTY | 185 | ramka zwalniana przy żywym liściu |
| M8 pominięte zniszczenie kończy sprzątanie | WYKRYTY | 3 | `metadana:brak-translacji-po-shm` |
| M9 aktywna przestrzeń jak zniszczona | WYKRYTY | 7 | `k == Krok::Ponow` |
| M10 odmapowanie w niewłaściwej przestrzeni | WYKRYTY | 12 | `liscie_ramki(f0) == 2` |
| M11 błędy VMM jako „brak” | WYKRYTY | 1 | posredni bez `U` → `Blad` |
| M12 obcy liść usuwany | WYKRYTY | 1 | obcy liść → `Blad` |
| M13 ponowienia bez limitu | WYKRYTY | 5 | stan terminalny po ograniczonej liczbie prób |

Historia: w pierwszym przebiegu M8 **przeżył** (fikstura złej metadanej kończyła się już w etapie Shm). Dodano fikstury
`metadana:*` po udanym etapie Shm; od tego czasu 15/15. Dowody mutacji K15 i 4C-S2 nie były modyfikowane (pliki
nietknięte; `test_4cs2_ramki_kodu_host` 689 PASS).

## 10. Wyniki KVM — jedna sesja `kvm-1`

### 10.1. Konfiguracja

- `qemu-system-x86_64 -machine pc,hpet=on -cpu max -accel kvm -m 2G -smp 1 -nodefaults` + std VGA, intel-hda (audio
  none), e1000 (`restrict=on`), OVMF CODE tylko do odczytu + prywatna kopia VARS, ISO jako `ide-cd` tylko do odczytu,
  `-boot strict=on`; **S3 włączone** (brak `disable_s3`). Polecenie: `.brb-build/6s4/sesje/kvm-1/polecenie.json`.
- `query-kvm`: `enabled: true, present: true`. MemAvailable przed startem: **4972 MiB** (≥ 4096). Jedno QEMU
  (`WylacznoscQemu`). Brak dysków instalacji. ISO po sesji niezmienione.
- Nośnik: ISO Live z BRB `b91f4044` i **jądrem diagnostycznym** (`BURSZTYN_DIAG_SHM_6S4=1`, `test.bur` = fikstura).

### 10.2. Produkcja kontra instrumentacja

Jądro diagnostyczne = źródła produkcyjne + flaga. Kod wykonujący sprzątanie jest identyczny z produkcją:
`scheduler.o .text` bajtowo identyczne (prod vs diag); `VmmOdmapujStroneWspoldzielonaWPrzestrzeni`,
`VmmZniszczPrzestrzenProcesuSprawdzona`, `bws_nowoczesne_odmapuj_shm_procesu`, `bws_nowoczesne_posprzataj_proces` —
identyczny deasembler po normalizacji adresów. Różnica tylko w `shm_sprobuj_zwolnic` (hak). Ścieżki produkcyjne użyte
natywnie: BWS 64/65 z Ring 3, `scheduler_zazadaj_zakonczenia` (BWS 97), zakończenie po `#PF` Ring 3, BWS 32.
**Instrumentacja:** przyznanie `dostep[B]` (zamiast IPC), odczyty `bws_diag6s4_*`, hak przed `ZwolnijRamke` z
`VmmDiagMapowaniaRamki` (niezależny przegląd tablic stron bazy i wszystkich zarejestrowanych przestrzeni, bez aliasów
HHDM i VA = PA nadzorcy), `CzyRamkaWolna`, odczyt licznika B przez HHDM.

### 10.3. Wynik

| Weryfikacja | Wynik |
|---|---|
| Uruchomione dokładnie zbudowane jądro | **TAK** — segmenty R, RE, R obrazu w RAM (baza fizyczna `0x7d12b000`) == ELF `c5716d5a…` (SHA-256 identyczne) |
| Wymuszone zakończenie z prawdziwymi mapowaniami SHM | A (pid 2): obiekt 2 strony, 2 liście/ramkę; po B: 3 liście ramki 0; po BWS 97: slot zwolniony, obiekt żywy (`mapowania` 1), 0 ramek zwolnionych, ramki zajęte w PMM, 1 liść (B) na ramkę, przestrzeń A wyrejestrowana, 0 rekordów |
| Pozostali uczestnicy działają | B: licznik `0x1b → 0xd6` w 1,5 s po zakończeniu twórcy; wzorzec `0x6534a11ce0000001` / `0x6534b0b000000002` nienaruszony |
| Mapowania usunięte przed zwolnieniem ramek | hak: **0 naruszeń** przy 6 zwolnieniach ramek SHM (B: 2, C: 1, D: 3) |
| Końcowe rozliczenie | obiekty zwolnione po ostatnim uczestniku; `shm_zajete` 0 → 0; liczba przestrzeni 1 → 1 |
| Brak osieroconych zarejestrowanych przestrzeni | A, B, C, D: `VmmDiagPrzestrzenZarejestrowana` = false |
| Wycieki / kwarantanna | kwarantanna 0 we wszystkich liniach VMM; odmowy strażnika PMM 0; brak `[SPRZATANIE] BLAD TERMINALNY`; bilans wolnych ramek 461954 → 461951 (informacyjnie: PSF zapisał 4 kopie `.bur`, sterta) |
| Zakończenie po wyjątku (C) i zwykłe bez `unmap` (D) | `[USER FAULT] pid=2 vector=14 … s6s4c.bur` (oczekiwane); obie ścieżki: obiekt zwolniony, ramki zwolnione po usunięciu liści |
| Globalny audyt W+X i aliasów zapisywalnych | 3 przestrzenie: `wx_nadzorca 0, wx_uzytkownik 0, alias_kodu_jadra 0, alias_kodu_uzytkownika 0, alias_ro_jadra 0, ramki_konfliktu 0, miedzy_przestrzeniami 0` |
| CPU (pulpit i koniec) | CR0 `0x80010033` (WP), CR4 `0x300668` (SMEP, SMAP; PCIDE = 0), EFER `0xd01` (NXE) |
| Stan końcowy | pulpit żywy po testach (zrzut `ekran-koniec.png`); rozruch 14,4 s, test do 37,0 s, sesja 38,3 s; QEMU kod 0 |
| **Werdykt jądra** | **`[6S4-KVM] WYNIK FAIL sprawdzen=51 bledow=2`** |

Dwa błędy: `licznik-przestrzeni a=1 b=1` w scenariuszach C i D. Przyczyna: **błąd oczekiwania w sterowniku
diagnostycznym** — `przestrzenie0` mierzone *przed* uruchomieniem procesu, a sprawdzenie oczekiwało
`przestrzenie0 - 1`. Zmierzone wartości (1 == 1) pokazują poprawny stan; niezależne sprawdzenie
`przestrzenie-bez-wycieku` (1 == 1) przeszło. Poprawka (`== przestrzenie0`) jest w drzewie roboczym (`kernel.cpp`, blok
diagnostyczny), **nie została wykonana natywnie** — druga sesja wymaga osobnej zgody. Wykonane źródła zachowane w
`.brb-build/6s4/diag-src` (ISO `15c8719f…`). Ponadto kosmetyka: część wartości `a=`/`b=` w liniach OK jest obliczana
przed oczekiwaniem (nieokreślona kolejność argumentów), np. `A-obiekt-i-dwa-mapowania a=0` mimo spełnionego warunku.

**Brama KVM: PARTIAL.** Wszystkie merytoryczne weryfikacje z autoryzacji wykonane i zgodne; formalny werdykt jądra FAIL
przez błąd wyroczni, bez natywnego potwierdzenia poprawionego sterownika.

## 11. Pomiary zasobów

| Pomiar | Wartość |
|---|---|
| Budowa jądra bazowego / pełna produkcyjna (`-j3`, GCC 13) | 1 min 27 s / 1 min 29 s (user ~4 min 10 s) |
| Budowa jądra diagnostycznego | 1 min 3 s |
| Test hosta 6-S.4 | 0,01 s, RSS 15,9 MiB |
| Kampania mutacji (16 kompilacji ASan) | 34,1 s, RSS maks. 169 MiB |
| Sesja KVM | 38,3 s; MemAvailable przed: 4972 MiB; szczytowego RSS QEMU nie mierzono |
| Katalog `.brb-build/6s4` | `baza-src` 1,5 GiB, `diag-src` 1,5 GiB (pełne kopie z obiektami; do decyzji właściciela), ISO 49 MiB, prod 23 MiB, mutanty 19 MiB |

## 12. Świeży audyt stosu jądra (`make audit-stos-jadra`, progi bez zmian: twardy 6144 B, ostrzeżenie 3072 B)

`[SUKCES]` — żadna funkcja nie przekracza 6144 B; 39 ostrzeżeń; największa ramka 5536 B
(`MenedzerZadan::Model::zastosuj`) — **identycznie jak w bazie `d1706f1`** (audyt bazy: 39 ostrzeżeń, 5536 B).

| Funkcja | Baza | 6-S.4 |
|---|---|---|
| obsługa timera (`scheduler.cpp:1391`, reaper wkompilowany) | 208 B | 224 B |
| `zglos_blad_terminalny_sprzatania` (cold, poza gorącą ścieżką) | — | 128 B |
| `VmmOdmapujStroneWspoldzielonaWPrzestrzeni` | — | 112 B |
| `VmmZniszczPrzestrzenProcesuSprawdzona` / otoczka | 368 B (stara funkcja) | 368 B / 8 B |
| `bws_nowoczesne_posprzataj_proces` | 80 B | 64 B |
| `bws_nowoczesne_odmapuj_shm_procesu` | — | 48 B |
| `shm_odmapuj_procesu` / `shm_odbierz_dostep_procesu` | — | 96 B / 32 B |

W pierwszej wersji bufor logu stanu terminalnego wkompilowany w reaper podniósł ramkę timera do 320 B; przeniesiony do
funkcji `noinline, cold` (224 B). Diagnostyka (tylko wariant diag): `diag_policz_liscie` 112 B × głębokość 4,
`VmmDiagMapowaniaRamki` 96 B.

## 13. Sekcje i układ (produkcja vs baza; limity linkera bez zmian, ASSERT-y linkera przechodzą)

| Sekcja | Baza `d1706f1` | 6-S.4 | Różnica |
|---|---|---|---|
| `.text` | 1 248 576 @ `0x101000` | 1 249 984 @ `0x101000` | +1 408 B |
| `.rodata` | 520 080 @ `0x232000` | 520 496 @ `0x233000` | +416 B; start +1 strona |
| `.data` | 7 599 552 @ `0x2b1000` | 7 599 552 @ `0x2b3000` | 0; start +2 strony |
| `.bss` | 3 820 816 @ `0x9f1000` | 3 820 816 @ `0x9f3000` | 0 |
| `__kernel_dynamic_end` | `0xd95d10` | `0xd97d10` | +8 KiB (wyrównanie stron) |
| plik okrojony | 9 377 712 | 9 385 904 | +8 192 B |

Obiekty: `vmm.o` text 34 382 → 35 118, `scheduler.o` 10 479 → 11 073, `bws_nowoczesne.o` 32 482 → 32 657.
Segmenty LOAD: R/RE/R/RW bez zmiany uprawnień.

## 14. ZT-12 — co się poprawia, co pozostaje otwarte

Poprawia się (dla ramek zarządzanych przez SHM i ramek prywatnych przy niszczeniu przestrzeni):
- ramka SHM nie wraca do PMM, gdy jakakolwiek zarejestrowana przestrzeń ma do niej liść — egzekwowane kolejnością i
  jawnym wynikiem VMM, potwierdzone wyrocznią hosta, 15 mutantami i natywnie (0 naruszeń);
- odroczone sprzątanie nie zwalnia slotu ani PID przy niezniszczonej przestrzeni; odmowa VMM jest widoczna;
- prywatne ramki: liść przed ramką.

Pozostaje otwarte (nie rozwiązane w 6-S.4):
- PMM nadal nie zna właściciela ani liczby mapowań ramki; ogólny dowód „żadna wolna ramka nie jest zmapowana” dla
  innych typów ramek (bufory grafiki, stosy, moduły, alokacje jądra) nie istnieje — to zakres opcji D (licznik
  mapowań, 6-S.5a/6-S.5b, nieautoryzowane);
- pieczętowanie K15 nadal sprawdza tylko aliasy HHDM i VA = PA (D-02: pełny skan pozostaje diagnostyczny);
- ścieżka wycofania loadera (`posprzataj_przestrzen_po_bledzie`) ignoruje wynik zniszczenia (wyciek przy odmowie, nie
  alias; dotyczy przestrzeni procesu, który nigdy nie działał i nie ma SHM);
- stan terminalny celowo wycieka zasoby i trwale zajmuje slot (z 16) — brak mechanizmu odzysku.

**ZT-12 nie jest w pełni rozwiązane.**

## 15. SHA-256 artefaktów (pomocnik `narzedzia/brb/skrot_zasobooszczedny.py`)

| Artefakt | SHA-256 |
|---|---|
| `.brb-build/6s4/prod/system_operacyjny.bin` (ELF produkcyjny, końcowy) | `a21307374bba8929701488d4148d124b36cb6b6d24ca62a97e775f7978ddb7be` |
| `.brb-build/6s4/prod/system_operacyjny.stripped` | `275932ed38b846ed6fa490f60360cd1d45ee701cd8b54976760042ca73ffed9a` |
| `.brb-build/6s4/baza-src/system_operacyjny.bin` / `.stripped` (baza `d1706f1`) | `7776c226d8d1538a7b393cee0346cc69de18ef573edf03ed617f292dd5a12ad7` / `73bddf0b22398486f20c9c796cf65d4e220b7d0176e43722ab7bcf4daf3c1dc4` |
| `.brb-build/6s4/diag-src/system_operacyjny.bin` (jądro diag uruchomione w KVM) | `c5716d5a54f506ea204d06b716c4d64354d27cc6474594b80943498446e6b5e5` |
| `.brb-build/6s4/iso/jadro-diag.stripped` | `7e95df325380191b899f72afaa1f222cdd586a2c5e4e11f75b98ce0b2ef2b487` |
| `.brb-build/6s4/iso/BursztynOS-BRB-6s4-diag.iso` | `15c8719feb62abd7641659feb632309c7357ea64fe0a39fd85b0fd595c933318` |
| `.brb-build/uefi/brb-x64.efi` (niezmieniony) | `b91f40441b3316c164596b6356d676fc5263d3940e1b1e8178fccb5960aeb62c` |
| `.brb-build/6s4/przed-budowa/system_operacyjny.bin` | `d693a91b8a1cb38c7cc451fc0fd126f4e0d5e67ce43e256c041ecf467120d1c1` |

ELF produkcyjny zmienił SHA między przebiegami (`ddd381b5…` → `a2130737…`) wyłącznie przez numery linii DWARF po
dodaniu bloków diagnostycznych; wersja okrojona identyczna (`cmp`).

## 16. Komendy odtworzenia

```bash
# host (GCC 13)
g++-13 -std=c++17 -O1 -g -Wall -Wextra -Wshadow -fsanitize=address,undefined -fno-sanitize-recover=all \
  -fno-omit-frame-pointer -I. testy/test_6s4_cykl_shm_host.cpp -o .brb-build/6s4/test-6s4 && .brb-build/6s4/test-6s4
python3 narzedzia/brb/mutanty_6s4.py .brb-build/6s4/mutanty .brb-build/6s4/mutanty-6s4.json
# regresje: receptury Makefile z podmienionym kompilatorem, np.
make -n test-4cs2-ramki-kodu-host | sed 's/^g++ /g++-13 /' | bash -e
# jądro produkcyjne i audyt stosu
make -j3 CC=x86_64-linux-gnu-gcc-13 CXX=x86_64-linux-gnu-g++-13 system_operacyjny.bin
make CC=x86_64-linux-gnu-gcc-13 CXX=x86_64-linux-gnu-g++-13 audit-stos-jadra
# baza do porównań (poza drzewem)
mkdir -p .brb-build/6s4/baza-src && git archive d1706f1 | tar -x -C .brb-build/6s4/baza-src
(cd .brb-build/6s4/baza-src && make -j3 CC=x86_64-linux-gnu-gcc-13 CXX=x86_64-linux-gnu-g++-13 system_operacyjny.bin)
# jądro diagnostyczne (kopia: d1706f1 + 8 zmienionych plików jądra + fikstura jako programy/test/test.cpp)
(cd .brb-build/6s4/diag-src && make -j3 CC=x86_64-linux-gnu-gcc-13 \
  "CXX=x86_64-linux-gnu-g++-13 -DBURSZTYN_DIAG_SHM_6S4=1" system_operacyjny.bin)
x86_64-linux-gnu-objcopy --strip-all .brb-build/6s4/diag-src/system_operacyjny.bin .brb-build/6s4/iso/jadro-diag.stripped
python3 narzedzia/brb/zbuduj_iso_brb6.py --brb .brb-build/uefi/brb-x64.efi --jadro .brb-build/6s4/iso/jadro-diag.stripped \
  --tapety tapety.pak --instalator-efi .installer-build/BOOTX64.EFI --katalog .brb-build/6s4/iso \
  --iso .brb-build/6s4/iso/BursztynOS-BRB-6s4-diag.iso --epoka 1796400000 --wideo 1280x720 --odswiezanie 60
# JEDNA sesja KVM (wykonana jako kvm-1; kolejna wymaga zgody i nowej nazwy)
python3 narzedzia/brb/sesja_6s4.py --sesja kvm-1
```

## 17. Błędy, odchylenia i ograniczenia

1. **Brama KVM PARTIAL** — werdykt jądra FAIL 49/51 przez błąd oczekiwania w sterowniku diagnostycznym (§10.3);
   poprawka niewykonana natywnie.
2. **Generator hosta zbudowany GCC 15:** `make -B` (wymuszenie pełnej przebudowy, by usunąć obiekty możliwie zbudowane
   wcześniej GCC 15) przebudował `narzedzia/generuj_napisy_powitania.cpp` poleceniem `g++` zapisanym na sztywno w
   Makefile (l. 1161). To narzędzie hosta, nie kod jądra; jego wyjście `jadro/gui/napisy_powitania_dane.h` jest
   wersjonowane i `git status` nie pokazuje zmiany (bajtowo identyczne). Wszystkie obiekty jądra/aplikacji: GCC 13.
3. Pierwsza kampania mutacji: M8 przeżył (§9) — luka w testach uzupełniona przed bramą KVM.
4. Pierwsza wersja reapera powiększyła ramkę timera (320 B) — poprawione (§12).
5. Cztery testy hosta nie skompilowały się z moimi ogólnymi flagami — przechodzą z własnymi recepturami (§8).
6. Natywnie nie wymuszono: odroczenia przy CR3 równym przestrzeni celu, trwałej odmowy VMM, stanu terminalnego,
   zakończenia przez eskalację timera — pokryte wyłącznie testem hosta i mutacjami.
7. Test hosta używa atrap tablic stron/TLB/PMM i lustrzanej kopii `zniszcz_hierarchie_procesu`; kod `vmm.cpp`
   (`VmmZniszczPrzestrzenProcesuSprawdzona`, otoczka w `VmmOdmapujStroneWspoldzielonaWPrzestrzeni`) nie jest mutowany
   na hoście — potwierdzony natywnie tylko w ścieżce pozytywnej.
8. Dostęp uczestnika B przyznany instrumentacją (nie IPC). Szczytowy RSS QEMU niezmierzony.
9. `ZniszczPrzestrzenAdresowaProcesu` nie niszczy już przestrzeni niezarejestrowanych (dziś brak takich wywołań).
10. Katalogi `.brb-build/6s4/baza-src` i `diag-src` (po 1,5 GiB) pozostawione jako dowód — do decyzji właściciela.
11. Nie wykonano: licznika 256 KiB, 6-S.5a/5b, zmian PZB/BRB/linkera/HHDM/CR3, integracji `feature/tarcza`, Fazy 7,
    pełnej Fazy 8, kampanii TCG, `drop_caches`/`swapoff`/`sudo`, zmian limitów. Zaakceptowane binaria i obrazy nie
    zostały nadpisane (`system_operacyjny.bin` w katalogu głównym to wynik budowy; poprzednia kopia zachowana).

## 18. Prośba o akceptację

Proszę o akceptację kamienia 6-S.4 (lub decyzję o jednej dodatkowej sesji KVM potwierdzającej poprawiony sterownik
diagnostyczny). Kolejny kamień według D-09 (6-S.5a) nie został rozpoczęty i wymaga osobnej zgody.
