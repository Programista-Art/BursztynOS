# Faza 6-S.5a-KVM3-V5-NATIVE — kontrolowana natywna akceptacja diagnostyczna (sesja KVM-3 v5)

Status: **SESJA WYKONANA (jedna) — PRZECHWYCENIE KOMPLETNE, AUDYTY OFFLINE PASS / WYJAŚNIONE.** Wymagana akceptacja
właściciela. Werdykty historyczne V3 (FAIL) i V4 (BLOCKED) bez zmian. Faza 6-S.5a i ZT-12 pozostają otwarte;
H1–H4 otwarte. Autoryzacja sesji została zużyta.

> HOST PASS IS NOT NATIVE PASS. SUCCESSFUL INITIALIZATION IS NOT PROOF OF FAILURE-PATH EXECUTION.
> CAPTURE SUCCESS IS NOT ACCEPTANCE. DIAGNOSTIC EXECUTION IS NOT PRODUCTION EXECUTION.

## 1. Tożsamości repozytorium i artefaktów

| Pozycja | Wartość / wynik |
|---|---|
| Gałąź / HEAD (narzędzia) | `feature/bootloader` / `c726dd70c4dc412d828452bb8cf2b7243ee062fc` (commit V5 właściciela); drzewo czyste; 0/0 z origin |
| Źródło artefaktu | `63c3f30549e1c7fc147a288201c1f537ae2bdfaa`; diff `jadro sterowniki programy rozruch Makefile *.ld` 63c3f30..HEAD: **pusty** |
| ELF | `534f30fd0bca058668314eb9da2c7b28e3ee5a3f1698f43144d28965127d0820` ✔ |
| jądro stripped | `dea232c17be6683fe7ea6b6ce669fdf89cf4fff4ecfd9b054686c611908a1828` ✔ |
| ISO | `4a6be3cdfeec69225799f9c525798b963a8954591f3d72cf78d3cf7a5f0fb62a` ✔ (po sesji: NIEZMIENIONE) |
| BRB EFI | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` ✔ |
| OVMF CODE / VARS (wzorzec) | `874f15a7…8aa7` / `5d2ac383…5d1e` ✔ (zgodne z `tozsamosci-v4.txt`) |
| `uklad_sha256` | `291a3b7043b43329949729dd47e29f4d389d895743b90e6768b6650206676b2b` ✔ |
| manifest instrumentacji | `7e2e383d7e4e81897b41d71fb51b895bebfacd5736514f9f1b725c799b2a7110` ✔; pliki instrumentacji 10/10 OK |
| `__kernel_end` / limit / margines | 0xDFC000 / 0xE00000 / **16 384 B** (bramka PASS, powtórzona w preflight) |
| PT okna obrazu | maks. **8/8** na 10 496 bazach (dowód budowy `przeglad-pt.json` dla tego samego ELF) |

Artefakty nie były przebudowywane.

## 2. Kontrakt wykonania (kontrakt-2)

`.brb-build/6s5a-kvm3-v5/kontrakt.sh 2` (utwardzone `przygotowanie_kvm3v5.py`): manifest OK, kontrakty OK, niezależna
weryfikacja tożsamości OK, próba na sucho: kod procesu **10** i JSON `kod_wyjscia` **10**, weryfikacja procedury OK.
Kontrakt-1 (nieskomitowane narzędzia) zachowany i **nieużyty**.

| Plik | SHA-256 |
|---|---|
| `kontrakt-2/zatwierdzone/kontrakt-kvm-3-v5.json` | **`a7eb7699d8456bd1377020687e50a4a49e99520f4dcc80a302675b4f654953c9`** |
| `kontrakt-2/procedura.json` | weryfikowana w preflight (`weryfikuj` = 0) |

Kontrakt: `commit` = 63c3f30 (źródło artefaktu), `narzedzia_commit` = c726dd7 (oddzielnie), 18 plików narzędzi
lokalnych projektu (zgodnych z dyskiem i z kopią w sesji `kopia-narzedzi/` — porównanie bajtowe 18/18), 12 punktów,
śledzenie PELNY ×11 (do K5) + TYLKO_STAN (K5→K6).

## 3. Preflight końcowy (fail-closed)

Skrypt `.brb-build/6s5a-kvm3-v5-nat/sesja.sh` (`set -euo pipefail`, każda kontrola `|| blok` → kod 3 przed QEMU):
repo; skróty artefaktów + wartości oczekiwane dyrektywy + OVMF; pliki instrumentacji; `weryfikuj` procedury; treść
kontraktu (tożsamości, 18 plików, punkty, śledzenie, próba 10, układ formatu 4 / 80 stron / domena 4 GiB); bramka
granicy (0xDFC000, 16 384 B); dowód PT (8/8); kontrole statyczne łatki r5 i symbol zatrzymania; brak `sesja-v5`
i dowodów `kvm-3-v5`; brak QEMU; `/dev/kvm`; MemAvailable ≥ 4096.

**Przebieg 1: BLOCKED przed QEMU** (`preflight-1.log`): kontrola symbolu `nm | grep -q` przy `pipefail` dała fałszywy
alarm (grep kończy po trafieniu → `nm` SIGPIPE 141; symbol `diag6s5ar5_zatrzymanie_diagnostyczne` jest w ELF —
zweryfikowane). Przy analizie wykryto dwie dalsze wady **mojego skryptu preflight** (nie artefaktów ani narzędzi):
`pgrep -x qemu-system-x86_64` nigdy nie dopasowuje (nazwa > 15 znaków — kontrola wyłączności była pusta) oraz
`! ls | grep -q` mogło przepuścić istniejące dowody. Poprawiono wyłącznie te trzy kontrole (plik wynikowy nm,
`pgrep -f`, `find`); artefakty, narzędzia i kontrakt bez zmian; wersja 1 zachowana (`preflight-1-sesja.sh`).
QEMU nie startowało, więc autoryzacja nie została zużyta.

**Przebieg 2: PREFLIGHT PASS** 2026-12-10 21:58:59, MemAvailable 4660 MiB → jedna sesja.

## 4. Wykonanie, zasoby, strażnik

Uruchamiacz `kvm-3-v5`, katalog `.brb-build/6s5a-kvm3/sesja-v5/`, autoryzacja startowa i blokada wyłączności QEMU.

| Pozycja | Wartość |
|---|---|
| Limity | MemoryHigh 2816M, MemoryMax 3G, MemorySwapMax 256M, CPUQuota 300% |
| Kontrola wstępna | avail 4660 MiB ≥ 4096; PSI rodzica 0,0 |
| Czas: obciążenie / QEMU | 134,1 s / 132,5 s (budżet 300 s) |
| Szczyt scope | 413,1 MiB; swap 0; zdarzenia memory (low/high/max/oom/oom_kill) **0** |
| QEMU VmHWM | 355 208 KiB |
| Strażnik | wynik OK; min avail 4331 MiB; maks. PSI some10 0,32 / rodzic full10 0,36 |
| Kod adaptera / uruchamiacza | **0** (PRZECHWYCENIE-KOMPLETNE — nie jest akceptacją) |

Rzeczywiste polecenie QEMU (`polecenie.json`):
```
qemu-system-x86_64 -machine pc,hpet=on -cpu max -accel kvm -m 2G -smp 1 -nodefaults -no-user-config -vga std
 -global VGA.vgamem_mb=64 -audiodev none,id=snd -device intel-hda -device hda-output,audiodev=snd
 -netdev user,id=n1,restrict=on -device e1000,netdev=n1
 -drive if=pflash,format=raw,unit=0,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd
 -drive if=pflash,format=raw,unit=1,file=.brb-build/6s5a-kvm3/sesja-v5/kvm-3-v5/OVMF_VARS_4M.prywatna.fd
 -drive if=none,id=cd0,media=cdrom,readonly=on,format=raw,file=…/diag-v5/iso/BursztynOS-BRB-kvm3-diag-v5.iso
 -device ide-cd,drive=cd0,bootindex=1 -boot strict=on -serial file:…/com1.log -qmp unix:…/qmp.sock,server=on,wait=off -display none
```
Tylko KVM (`query-kvm`: enabled/present), bez TCG, bez COM2, 2 GiB, 1 vCPU. CPU gościa: MAXPHYADDR 39, 1 GiB strony;
zgodne z QOM i hostem (zweryfikowane).

## 5. Rozruch i inicjalizacja magazynu diagnostycznego

| Dowód (`com1.log`, SHA-256 `b67df21d…83dc`) | Wynik |
|---|---|
| Wejście natywne przez BRB | SUKCES |
| `[VMM] przestrzen jadra baza-cr3=0x7DB3B000` | obecne |
| `[6S5A-R4] magazyn zdarzen: GOTOWY (80 stron, HHDM, uzbrojony)` | **obecne** |
| `[6S5A-R5] KRYTYCZNY BLAD - ZATRZYMANIE DIAGNOSTYCZNE` | **nieobecne** |
| `System operacyjny gotowy!` | obecne (nie jest dowodem inicjalizacji magazynu) |
| Test jądra | SUKCES (`[6S5A-KVM] TESTY ZAKONCZONE`, `[6S4-KVM] TESTY ZAKONCZONE`) |
| Linie FAIL | 0; 122 linie OK; 2× `[USER FAULT] … s6s4c.bur` — zamierzony wyjątek roli C z 6-S.4 (jak w KVM-2) |

Natywnie wykonała się **ścieżka sukcesu** inicjalizacji. Ścieżka porażki (zatrzymanie, zatrzymane ramki) **nie była
wykonana natywnie — NOT RUN** (dowód wyłącznie hostowy i statyczny z raportu przygotowania V5).

## 6. Punkty kontrolne i migawki

Wszystkie 12 punktów: **PRZECHWYCONY**, VM `paused` w trakcie, IF=0, CPL=0, RIP w oknie audytu, CR3 = baza
(twierdzenie), `zrodla_niekompletne` puste.

| # | Punkt | SHA-256 `manifest.json` migawki | korzenie | tablice |
|---|---|---|---|---|
| 00 | K0-baza | `a4c08cddf9445cb017fd466b159c5a96b274ef13b4bafcde8a7c89f09fcf3a20` | 2 | 443 |
| 01 | K1-A-B-zywe | `2fb8080075320c5b96bf8ee246caf7493e39a7aa9bc6f21e61969e67978dfcc6` | 4 | 815 |
| 02 | K2-po-zakonczeniu-A | `764c5e3db611680aeb79fe09639cd926f49c973d4189c38149051153eea0dc0f` | 3 | 630 |
| 03 | K2b-po-zakonczeniu-B | `33cc541273fc7e7a6df0f9690fd2d0e70b00afb7d677644044c9cf2b446c0c12` | 2 | 446 |
| 04 | K3-po-F1 | `62d8ffceb44c4dd7f35e27276c23be961cafd3ad8fe531ab0e3210c1be618b8e` | 2 | 446 |
| 05 | K4-F2-stan-terminalny | `49033a503082e58a56f354f2cff789cb5fb05d48155ee2cb656edcb52be5d456` | 4 | 815 |
| 06 | T1-po-klonach-odniesienia | `ba7d17c126e82ac66192f1fad13504210815826e9fd639b2157ba086d28146d1` | 3 | 631 |
| 07 | T2-po-aktywacji-k0 | `5fb066e468a005a3826d29cee8e1653db57e5155a8117ef90e2293e35e12fafd` | 3 | 635 |
| 08 | T3-po-aktywacji-k1 | `bf9ec1f8380834b8a04dd328167840ea1631d4f6b284665e596477aa61ebdd3f` | 3 | 639 |
| 09 | T4-po-aktywacji-k2 | `9c2ded374a520815445f197b1f51505b708578b72539ca6c000ac2741f1f849e` | 3 | 643 |
| 10 | K5-po-aktywacjach-regionow | `d9a218545c628eff725f9466f295692fbc05809c152baa662756c300c743e8aa` | 3 | 643 |
| 11 | K6-koniec | `3c38ea3992a9bb6f9a6b0fca38591d449f1e94558d6eedb76609da4ea37b7afa` | 3 | 646 |

Skrót manifestu w każdym wyniku audytu == skrót pliku migawki (12/12).

## 7. Niezależne audyty offline

23 polecenia z `audyty-odroczone.json` (zapisane przez adapter), sekwencyjnie, każde przez uruchamiacz
(768M/1G/swap 0), audyt migawki z `--budzet-mib 640`; szczyt obciążeń 75 MiB, min. MemAvailable 4841 MiB, swap 0.

### 7.1 Audyt migawek (12/12 **PASS**, tryb natywny, kontrakt-2, punkt oczekiwany)

Każdy punkt: tożsamość zgodna z kontraktem; **0 naruszeń**; wymagane źródła kompletne (rejestry, tablice, PMM,
rejestr VMM, procesy, HHDM, kontrakt, mapa MB2, MMIO, segmenty obrazu, SHM ×8, TSS/GDT/IDT, stosy awaryjne,
generacje, ramki kodu); niezmienniki mapowań fizycznych we **wszystkich** korzeniach (maks. licznik ramki = liczba
korzeni, brak tablic wielu korzeni, brak rozbieżnych wpisów jądra); HHDM: model niezależny (mapa MB2 + kontrakt +
MMIO) zgodny z twierdzeniem jądra, brak niedoboru; uprawnienia efektywne i W^X liści; własność PMM; brak
nieautoryzowanych aliasów użytkownika; zapieczętowane ramki kodu (własność i mapowania); cykl życia SHM.
Czas audytu 1,4–2,4 s na punkt.

### 7.2 IST (12/12 PASS, 14/14 kontroli w każdym punkcie)

TR = 0x28, deskryptor TSS 64-bit (typ 11, obecny, limit 103), baza TSS == `globalny_tss` (0xA1E000); stan IST
opublikowany; IST1..3 == szczyty slotów regionu 0xFFFF940000200000 (0x…209000 / 0x…219000 / 0x…229000); IST4..7 = 0;
IDT 8→IST1, 2→IST2, 18→IST3 (bramki przerwań, obecne); inne wektory bez IST; układ regionu: **24 strony stosu**
(4 KiB, zapis, NX, nadzorca, ta sama ramka we wszystkich korzeniach), strony strażnika i wypełnienia nieobecne,
0 błędów; 24 różne ramki, przydzielone w PMM, bez innych mapowań niebezpośrednich. **Zweryfikowana konfiguracja
sprzętowa, nie wykonanie wejścia wyjątku** — #DF/NMI/#MC nie były wyzwalane (NOT RUN); okno wczesnego rozruchu
(stosy `.bss`) poza zakresem.

### 7.3 SHM F1 / F2 (fail-stop)

F1: wstrzyknięcie 1 mapowania / 2 błędy wycofania → `[SHM] nierozstrzygniete wycofanie shm_map: zakonczenie procesu`,
fail-stop w procesie F (CR3 = zarejestrowana przestrzeń F 0xD059000), sprzątanie odroczone zakończone (slot PUSTY),
brak liści T, T zwolniony (3 ramki) bez naruszeń, rekord wycofania usunięty, stan nigdy wykonywalny. F2 (błędy
wycofania 0xFFFFFFFF): fail-stop w procesie F; stan terminalny utrzymany do końca (pid 2 KONCZACY, 2 rekordy `wyc=1`
w K5/K6) — zamierzone zatrzymanie zasobów wobec nierozstrzygniętego stanu (jak KVM-2). Audyty K3/K4/K5/K6: PASS.

### 7.4 W10 — pula tablic rozruchu (12/12 PASS; `w10-offline.json`)

Definicja jak `sesja_6s5a.w10` (KVM-2), obliczona offline z kopii kontraktu w każdej migawce (adapter KVM-3 nie liczy
W10 w trakcie sesji): pula rodzaju 2 0x7D0C2000 (64 ramki) + rodzaj 6: 0x7D0BE000 (4), 0x7D0A8000 (6), 0x7EA66000,
0x7EA67000, 0x7EA68000, 0x7EA6F000 (po 1) = **78 ramek**: wolne w PMM 0/78, dostępne 0/78, aktywne tablice 0/78 w każdym
punkcie; CR3 rozruchu (0x7D0C2000) nie jest aktywną tablicą żadnego odczytanego korzenia.

### 7.5 Magazyn diagnostyczny — 80 ramek

Weryfikacja w każdej z 11 par (obie migawki, więc wszystkie 12 punktów), te same reguły co dla każdej ramki (bez
wyjątków dla ramek diagnostycznych): deskryptor GOTOWY, kod 0, uzbrojony; **przedział** `[0xCFF9000, 0xD049000)`
i `[HHDM+0xCFF9000, +327 680)` poprawny (domena PMM 4 GiB z układu, okno HHDM, kanoniczność — V4N-2); każda z 80 stron:
translacja przez rzeczywiste tablice migawki (CR3 z rejestrów) na pa + i·4096, nadzorca, zapis, **NX** (EFER.NXE = 1,
0xD01); każda ramka przydzielona w PMM (dostępna, niewolna); **pa stałe 0xCFF9000 we wszystkich parach**. Audyty
mapowań (§7.1) nie zgłosiły naruszeń dla tych ramek.

### 7.6 Atrybucja 11 par i kompletność epok

| Para | Werdykt | Historia | Epoka | Numery (globalnie) | Zapisane | Odrzucone | Wykorzystanie |
|---|---|---|---|---|---|---|---|
| K0→K1 | WYJASNIONE | KOMPLETNA | 1 | 1–2116 | 2116 | 0 | 25,8 % |
| K1→K2 | WYJASNIONE | KOMPLETNA | 2 | 2117–2847 | 731 | 0 | 8,9 % |
| K2→K2b | WYJASNIONE | KOMPLETNA | 3 | 2848–3579 | 732 | 0 | 8,9 % |
| K2b→K3 | WYJASNIONE | KOMPLETNA | 4 | 3580–5964 | 2385 | 0 | 29,1 % |
| K3→K4 | WYJASNIONE | KOMPLETNA | 5 | 5965–6882 | 918 | 0 | 11,2 % |
| K4→T1 | WYJASNIONE | KOMPLETNA | 6 | 6883–10267 | 3385 | 0 | 41,3 % |
| T1→T2 | WYJASNIONE | KOMPLETNA | 7 | 10268–10726 | 459 | 0 | 5,6 % |
| T2→T3 | WYJASNIONE | KOMPLETNA | 8 | 10727–11966 | 1240 | 0 | 15,1 % |
| T3→T4 | WYJASNIONE | KOMPLETNA | 9 | 11967–13781 | 1815 | 0 | 22,2 % |
| T4→K5 | WYJASNIONE | KOMPLETNA | 10 | 13782–15331 | 1550 | 0 | 18,9 % |
| K5→K6 | **WYJASNIONE-STANOWO** | CELOWO_NIEZBIERANA | 11 | — | 0 | 0 | 0 % (nieobserwowane: 2 199 495) |

Sekwencja globalna ciągła 1…15 331, epoki 1…11 kolejne, `odrzucone_lacznie` = 0, brak przepełnień, braki 0 we
wszystkich parach. K5→K6: wyłącznie własności stanowe (migawki), **bez twierdzeń o pochodzeniu zdarzeń**.

## 8. Atrybucja tablic: model 4 + k — wyjaśnienie z surowych rekordów

Pomiar sondy jądra (jak w KVM-2): `przydzielone_netto` = **4 / 5 / 6** dla k = 0 / 1 / 2 (model 4 + k potwierdzony).
Analiza surowych rekordów magazynu (`analiza-4k.json`; historia KOMPLETNA w każdej parze):

| Para (k) | przydziały tablic | żądania zwolnienia tablic | trwałe (migawka PO) | przejściowe | potwierdzone zwolnienia PMM |
|---|---|---|---|---|---|
| T1→T2 (0) | 4 | 0 | **4** — wszystkie `rozbij_strone_2m` | 0 | 0 / 0 |
| T2→T3 (1) | 183 | 179 | **4** — `rozbij_strone_2m` | 179 = 178 `sklonuj_hierarchie` + **1** `rozbij_strone_2m` | 179 / 179 |
| T3→T4 (2) | 364 | 360 | **4** — `rozbij_strone_2m` | 360 = 358 `sklonuj_hierarchie` + **2** `rozbij_strone_2m` | 360 / 360 |

Własność netto (z migawek, nie ze zdarzeń) — każda aktywacja dodaje 4 tablice poziomu 1:

| Aktywacja | górna (HHDM), wspólna 3 korzeniom | dolna (tożsamość) w korzeniu 0x7DB3B000 (baza) | … 0xC9D0000 (pid 1) | … 0xD059000 (pid 2) |
|---|---|---|---|---|
| k = 0 (region 0xD400000) | 0xD401000 | 0xD402000 | 0xD403000 | 0xD404000 |
| k = 1 (region 0xD600000) | 0xD601000 | 0xD602000 | 0xD603000 | 0xD604000 |
| k = 2 (region 0xDC00000) | 0xDDCF000 | 0xDDD0000 | 0xDDD1000 | 0xDDD2000 |

**Wyjaśnienie 4 + k:** `aktywuj_region` dzieli stronę 2 MiB w HHDM (1, wspólna górna połowa) oraz w tożsamości
**każdej przestrzeni zarejestrowanej w rejestrze VMM** — w tym punkcie są ich 3: przestrzeń bazowa jądra, pid 1
(0xC9D0000) i pid 2 (0xD059000, KONCZACY po F2, nadal zarejestrowana) → **1 + 3 = 4** trwałe. Składnik **+k** to dokładnie
k podziałów `rozbij_strone_2m` w żywych klonach odniesienia, przejściowych: zwolnionych razem z klonami w tym samym
przedziale (żądanie i potwierdzone fizyczne zwolnienie: rekord wyniku „zajęta przed ∧ wolna po” = 1 dla 179/179 i
360/360). Model KVM-2 „2 + k” zakładał jedną przestrzeń w rejestrze; **dwie wcześniej nieprzypisane tablice to podziały
tożsamości w przestrzeniach pid 1 i pid 2** — rozstrzygnięte surowym dowodem (adresy, korzenie, źródło, numer zdarzenia).
Wcześniejsze hipotezy KVM-2 (tablice pośrednie `pobierz_lub_utworz_*`, alokacje ramek kodu sondy) **odrzucone** dla tych
4 tablic: wszystkie przydziela `rozbij_strone_2m` (przez `alokuj_tabele_stron`). Uwaga: „4” zależy od liczby
zarejestrowanych przestrzeni, więc nie jest stałą architektury — w tym scenariuszu wynosi 1 + 3.

Rozróżnienia: CR3 w rekordach (0x7DB3B000 dla wszystkich przydziałów) to **aktywny CR3 sprzętu**, nie korzeń
modyfikowanej przestrzeni — przypisanie do korzeni pochodzi z migawki PO. Żądania zwolnienia odróżnione od wyników
(liczone osobno). Tablice trwałe leżą fizycznie w obrębie aktywowanych regionów 2 MiB
(0xD401000…) — obserwacja z PMM; audyty nie zgłosiły konfliktu własności. Pozostałe ramki niewyjaśnione: **0**
(atrybucja wszystkich par WYJASNIONE; K5→K6 stanowo).

Inne zdarzenia: `pmm-przydzial-nieudany` 7/7/6 w T1…T4 — źródło `VmmZaalokujRamkeKodu` (próby w sondzie przy
wyczerpanym regionie; obsłużone, bez skutku dla bilansu).

## 9. Wydajność i zasoby (diagnostyczne, nie produkcyjne)

Kalibracja TSC/HPET: 480 044 950 cykli / 200,018 ms ⇒ **2,400 GHz**. Jądro diagnostyczne V5 (rejestracja zdarzeń
w magazynie aktywna w epokach PELNY, instrumentacja wkompilowana), 1 vCPU KVM; żaden pomiar nie obejmuje punktu
kontrolnego. Porównanie z KVM-2 (inne jądro diagnostyczne, bez magazynu epok) — tylko orientacyjne.

| Operacja (n / rozgrzewka) | min | P50 | P95 | P99 | max | P50 KVM-2 |
|---|---|---|---|---|---|---|
| klon przestrzeni (1000/32) | 2,536 ms | 2,584 ms | 2,624 ms | 2,708 ms | 4,525 ms | 2,581 ms |
| zniszczenie (1000/32) | 2,774 ms | 2,828 ms | 2,869 ms | 2,959 ms | 6,784 ms | 2,766 ms |
| `VmmMapujNowaStroneJadra` | 0,564 µs | 0,567 µs | 0,568 µs | 0,568 µs | 5,414 µs | 0,562 µs |
| `VmmOdmapujStroneJadra` | 0,192 µs | 0,192 µs | 0,194 µs | 0,194 µs | 0,207 µs | 0,194 µs |
| `VmmZapieczetujRamkeKodu` | 1,692 µs | 1,705 µs | 1,725 µs | 1,727 µs | 6,393 µs | 1,798 µs |
| `VmmZwolnijRamkeKodu` | 1,336 µs | 1,347 µs | 1,351 µs | 1,356 µs | 1,442 µs | 1,370 µs |
| uruchomienie procesu (1000/16) | 2,906 ms | 3,006 ms | 5,371 ms | 8,327 ms | 9,248 ms | 3,033 ms |
| zakończenie + sprzątanie (kwantyzacja 10 ms) | 12,71 ms | 20,05 ms | 23,80 ms | 23,86 ms | 24,05 ms | 20,05 ms |
| `shm_map` Ring 3 | — | 0,389 µs | 0,391 µs | 0,402 µs | 5,889 µs | 0,384 µs |
| `shm_unmap` Ring 3 | — | 0,276 µs | 0,277 µs | 0,277 µs | 0,308 µs | 0,275 µs |

Stres: cykl klon/zniszczenie 1000×: błędy 0, d_tablice_netto +0, d_wolne +0 (bez wycieku na cykl); mapowanie,
pieczętowanie, proces, SHM — 0 błędów. IRQ-OFF: scenariusze SHM — timer 5,31 ms, VmmClone 2,63 ms, maks. przerwa
timera 5,90 ms, interwały ≥ 12 ms 0/1310; klon+proces+bezczynność — VmmClone 2,66 ms, maks. przerwa 5,61 ms, 0/592.
Różnice względem KVM-2 w granicach kilku procent (zniszczenie P50 +2,3 %); narzut rejestracji zdarzeń niewyodrębniony
(brak przebiegu porównawczego bez magazynu — UNKNOWN). Zasoby hosta: §4 (sesja) i §7 (audyty).

## 10. Zestawienie ustaleń

| Pozycja | Klasyfikacja |
|---|---|
| Preflight końcowy | PASS (przebieg 2); przebieg 1 BLOCKED — wada skryptu preflight, nie artefaktu |
| Rozruch natywny KVM przez BRB | **PASS** |
| Inicjalizacja magazynu (ścieżka sukcesu) | **PASS (natywnie)** |
| Ścieżka porażki / zatrzymanie `cli; hlt` (V4N-1) | **NOT RUN natywnie** (tylko host + statyka) |
| 12 punktów kontrolnych | **PRZECHWYCONE** (kod 0) |
| Audyty migawek (mapowania, HHDM, W^X, PMM, aliasy, kod, SHM) | **PASS 12/12** |
| IST — konfiguracja | **PASS 12/12**; wykonanie wejścia wyjątku **NOT RUN** |
| W10 | **PASS 12/12** (offline) |
| Magazyn 80 ramek (własność, przedział, uprawnienia, NX, stabilność) | **PASS** |
| Historia zdarzeń K0…K5 | **KOMPLETNA** (10/10), 0 odrzuceń, 0 przepełnień |
| K5→K6 | **WYJASNIONE-STANOWO** (celowo bez historii) |
| 4 + k | **WYJAŚNIONE** (surowe rekordy); 0 ramek niewyjaśnionych |
| Wydajność | zmierzona (diagnostyczna); narzut instrumentacji UNKNOWN |
| H1–H4, V4N-3 (= H3) | **OTWARTE** |
| UNKNOWN | narzut rejestracji; zachowanie przy NMI/SMI po zatrzymaniu; okno wczesnego rozruchu IST; 3 elementy przyczyny V3 (raport V4 §2.4) |

Wynik jest diagnostyczny: dotyczy jądra z instrumentacją V5, a nie binarki produkcyjnej. Nie zamyka fazy 6-S.5a,
ZT-12 ani H1–H4.

## 11. Inwentarz zmian

Brak zmian w repozytorium (drzewo czyste na c726dd7). Kod produkcyjny, PMM/VMM, linker, Makefile, IST, SHM,
scheduler, BRB, układ Ring 3 — bez zmian. Adapter i jądro nie były modyfikowane. Brak commitów, gałęzi, push.

Nowe (poza drzewem kontroli wersji):
* `docs/brb/faza-6-s-5a-akceptacja-natywna-kvm3-v5.md` — ten raport (nieskomitowany);
* `.brb-build/6s5a-kvm3-v5/kontrakt-2/` — kontrakt wykonania;
* `.brb-build/6s5a-kvm3-v5-nat/` — `sesja.sh` (preflight + start), `preflight-1-*` (zachowany przebieg 1), `sesja.log`,
  `granica-obrazu.json`, `nm-v5.txt`, `audyty.py` / `audyty.log` / `audyty-wynik.json`, `analiza_4k.py` /
  `analiza-4k.json`, `w10_offline.py` / `w10-offline.json`, `obciazenia/`, `ZUZYTA` (znacznik zużycia autoryzacji);
* `.brb-build/6s5a-kvm3/sesja-v5/kvm-3-v5/` — dowody sesji (com1.log, polecenie.json, sesja-25384415.json, 12 migawek,
  12 audytów, 11 atrybucji, kopia narzędzi, audyty-odroczone.json); `.brb-build/6s5a-kvm3/obciazenia/kvm-3-v5.*`.

Dowody V1–V5 (przygotowanie i wykonanie) zachowane bez zmian. Druga sesja natywna wymaga osobnej autoryzacji.
