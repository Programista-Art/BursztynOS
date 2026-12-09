# Faza 6-S.5a — akceptacja natywna, sesja odtworzeniowa `kvm-2`

Data: 2026-12-09. Autoryzacja: **jedna** dodatkowa kontrolowana sesja KVM z przygotowanym wariantem diagnostycznym v2.
Raport uzupełnia `faza-6-s-5a-akceptacja-natywna.md` (kvm-1 BLOCKED), którego treść i dowody pozostały
nienaruszone. Bez 6-S.5b, bez licznika mapowań, bez zmian kodu produkcyjnego, bez commitów.

**Werdykt skrócony.**

| Obszar | Status |
|---|---|
| Rozruch BRB i wejście do jądra | **PASS** |
| Testy wewnętrzne jądra diagnostycznego | **PASS** (6-S.4: 68/0, 6-S.5a: 54/0) |
| Fail-stop F1/F2 z wyrocznią negatywną | **PASS** |
| Wyliczenie korzeni i W10 | **PASS** |
| Niezależny audyt fizyczny/PMM | **NIEKOMPLETNE** (nie PASS) |
| Strona ochronna IST #DF (**6-S.5a-IST**) | **CONFIRMED (nieskuteczna)**, na podstawie dowodu pośredniego |
| Hipoteza trzeciej ramki „2 + k” | **ODRZUCONA** (zmierzono 4 + k) |

Niezależny audyt fizyczny/PMM nie dał PASS z dwóch powodów. Po pierwsze, reguła autoryzacji HHDM w audytorze jest
niezgodna z udokumentowaną polityką PMM (R1A). Po drugie, przy ≥ 3 korzeniach audytor przekracza własny budżet
pamięci.

**Faza 6-S.5a pozostaje NIEUKOŃCZONA. ZT-12 pozostaje OTWARTE.** Blokują ją: potwierdzone 6-S.5a-IST, wymagające
odrębnie autoryzowanej korekty, oraz brak niezależnego audytu PASS.

Rozróżnienie stosowane w całym raporcie:
- **weryfikacja budowy produkcyjnej**: wynik z poprzedniego raportu, bez zmian;
- **wykonanie natywne jądra diagnostycznego**: ta sesja;
- **wykonanie natywne binarki produkcyjnej `20fdd5e7…`**: **NOT RUN**.

Sukces jądra diagnostycznego nie dowodzi natywnego wykonania produkcyjnego ELF.

## 1. Linia bazowa i tożsamości (zweryfikowane przed sesją)

| Element | Oczekiwane | Stan |
|---|---|---|
| gałąź / HEAD | `feature/bootloader` / `b20339894a0a…` | zgodne; `= origin` (`git ls-remote`) |
| drzewo | 5 oczekiwanych pozycji nieśledzonych (raport natywny, 3 narzędzia, `fixtures/diag6s5a/`) | zgodne |
| ELF produkcyjny | `20fdd5e7…a517` | zgodny |
| jądro produkcyjne okrojone | `3312cffb…1a11` | zgodny |
| ELF diag. v2 | `e5ee51da…5624` | zgodny |
| jądro diag. v2 okrojone | `149dd2c1…15f7` | zgodny |
| ISO diag. v2 | `eb6e30af…a3ca` | zgodny (po sesji: NIEZMIENIONE) |
| BRB EFI | `6aaf8dd2…a736` | zgodny |
| OVMF CODE / VARS | `874f15a7…8aa7` / `5d2ac383…5d1e` | zgodne |
| QEMU | 10.2.1 (Debian 1:10.2.1+ds-1ubuntu3.3) | zgodne |
| instrumentacja (7 plików) | `v2/diag-pliki-instrumentacji.sha256` | wszystkie zgodne |
| układ struktur | `v2/uklad-jadra-diag.json` `9d7a2dbc…` | zgodny |
| skrypt sesji | `v2/sesja-v2.sh` `56e0f175…` | zgodny |

Budowy produkcyjnej i kampanii hostowych nie powtarzano, bo tożsamości się nie zmieniły. Dowody kvm-1 (`sesje/kvm-1/`,
v1 źródła, odtworzony adapter v1, nieudane przygotowanie zasobów) pozostały nienaruszone. Adapter v1 jest
**odtworzony** odwrotną zamianą; jego tożsamości z plikiem użytym w kvm-1 nie da się ustalić skrótem, bo skrót
v1 nie został zapisany przed modyfikacją.

## 2. Przegląd mechanizmu punktów kontrolnych v2 i zmiany adaptera przed sesją

Przegląd przed uruchomieniem:

| Wymóg | Ustalenie |
|---|---|
| dokładnie jeden interfejs szeregowy | `polecenie.json`: jedno `-serial file:com1.log`, brak COM2 |
| zegar wirtualny gościa | okno `diag6s5a_okno_audytu` kręci się na `czas_monotoniczny_ns` (HPET; QEMU_CLOCK_VIRTUAL, stoi przy `stop`) |
| okno ograniczone | stałe 4000 ms czasu wirtualnego, IF=0 |
| dowód zatrzymania w oknie | brak „KONIEC-OKNA” w COM1 w chwili `stop`, IF=0, ring 0, CR3 = baza, RIP w oknie (`diag6s5a_okno_audytu` / `czas_monotoniczny` / `hpet`) |
| odczyt sprzętowego CR3/RIP/IF | `info registers` przez QMP po `stop` |
| spójna migawka | VM zatrzymana przez cały odczyt; `cont` dopiero po zapisaniu punktu |
| pominięty punkt ≠ PASS | patrz poprawki niżej |
| separacja czasów | pomiary wydajności (rdtsc) w gościu nie obejmują żadnego punktu kontrolnego; czasy zatrzymania i audytu raportowane osobno (§10) |

Znalezione luki zostały **poprawione wyłącznie w adapterze hosta**. Jądra i ISO nie zmieniano. Kopia wersji sprzed
zmian: `v2/sesja_6s5a-v2-przed-kvm2.py` (`0d5e4a04…`). Wersja użyta w kvm-2 ma skrót `da2ea8c8…`; jej kopia bajtowo
identyczna to `v2/sesja_6s5a-uzyty-w-kvm-2.py`, a skrót zapisano w `v2/adapter-kvm2.sha256` przed startem.

1. Linia OKNO musi być **kompletna**, łącznie z `\n`. Inaczej host mógłby zatrzymać VM w trakcie wypisywania i
   dostać RIP poza oknem.
2. Zaległe punkty są obsługiwane **przed** sprawdzeniem warunku końca testu.
3. Dodano rozliczenie punktów (`oczekiwane` / `zatrzymane` / `brak_okna_w_logu` / `okno_bez_zatrzymania`).
4. Dodano `werdykt_punktu`, który jest PASS tylko wtedy, gdy spełnione są jednocześnie warunki:
   - migawka spójna;
   - rejestr odczytany;
   - twierdzenia PROC zgodne z pamięcią;
   - rekordy SHM kompletne;
   - audyt PASS.

   W przeciwnym razie wynik to FAIL albo NIEKOMPLETNE.
5. Dodano inspekcję IST: przejście tablic z uprawnieniami efektywnymi per poziom, TSS, TR, aliasy i kanarek.
   Rozwiązanie jest tylko po stronie hosta, bez wyzwalania #DF.

Test offline (`mock-adapter-v2-2`, sztuczna pamięć) dał następujące wyniki:
- klasyfikacja IST rozróżnia korzenie niespójne;
- `werdykt_punktu` daje FAIL przy FAIL audytu;
- niepełna linia OKNO nie wyzwala zatrzymania.

**Błąd adaptera wykryty po sesji.** Parsowanie `nm -C -S` dzieliło linię po białych znakach, a nazwa
`(anonymous namespace)::stos_ist_double_fault` zawiera spację. Symbol stosu IST nie został znaleziony i inspekcja
IST w sesji zwróciła błąd. Poprawka dotyczy tylko narzędzia (`split(None, 3)`, `b5a1460b…`). Dowody kvm-2 opierają
się na wersji `da2ea8c8…`.

## 3. Ochrona zasobów

| Obciążenie / sesja | Stan | Czas [s] | Szczyt [MiB] | memory.events |
|---|---|---|---|---|
| `mock-adapter-v2-2` (host, 768M/1G/0) | ZAKONCZONE (0) | 1,05 | 18,7 | 0 |
| **`kvm-2`** (scope QEMU: MemoryHigh 2816M, MemoryMax 3G, MemorySwapMax 256M, CPUQuota 300% — odczytane `systemctl show` wewnątrz scope) | **ZAKONCZONE rc=0, przerwano=NIE** | QEMU 115,2 (budżet 300) | scope **885** (QEMU RSS HWM 341,4 + adapter/audytor) | high/max/oom = 0 |
| `irq-posrednie-1`, `graf-irq-4`, `irq-posrednie-2` (host, 768M/1G/0) | ZAKONCZONE (0) | 3,05 / 2,05 / 3,05 | 109,7 / 62,7 / 108,4 | 0 |

Kontrola wstępna kvm-2:
- MemAvailable 5057 MiB (≥ 4096);
- `/dev/kvm` rw;
- brak innego QEMU;
- jedyna jednostka `brb-*` to `brb-claude.scope` (agent);
- load average 0,02.

Strażnik w trybie QEMU zebrał 115 próbek. Minimalne MemAvailable w trakcie wyniosło **4219 MiB**, a PSI some/full
0,0/0,0. Audytor działał wewnątrz scope QEMU (łączne ciśnienie mierzone razem) z własnym budżetem 640 MiB
(§6.3). Wykonano jedno wywołanie QEMU, bez TCG (`query-kvm` enabled=true, present=true) i bez ponowień.
Limitów nie zmieniano.

## 4. Polecenie QEMU (`sesje-v2/kvm-2/polecenie.json`)

```
qemu-system-x86_64 -machine pc,hpet=on -cpu max -accel kvm -m 2G -smp 1 -nodefaults -no-user-config -vga std
 -global VGA.vgamem_mb=64 -audiodev none,id=snd -device intel-hda -device hda-output,audiodev=snd
 -netdev user,id=n1,restrict=on -device e1000,netdev=n1
 -drive if=pflash,format=raw,unit=0,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd
 -drive if=pflash,format=raw,unit=1,file=<sesja>/OVMF_VARS_4M.prywatna.fd
 -drive if=none,id=cd0,media=cdrom,readonly=on,format=raw,file=<ISO v2>
 -device ide-cd,drive=cd0,bootindex=1 -boot strict=on
 -serial file:<sesja>/com1.log -qmp unix:<sesja>/qmp.sock,server=on,wait=off -display none
```

Jedyna różnica wobec kvm-1 to brak `-serial unix:com2.sock`. Profil QEMU jest identyczny z 6-S.4-R `kvm-2`.

## 5. Rozruch i wejście do jądra — PASS

BRB (`6aaf8dd2…`) wypisał „konsola: gotowa”. Wolumin, konfiguracja i jądro zostały załadowane, a pulpit był gotowy
po 14,6 s. Jądro w RAM po teście jest bajtowo zgodne z ELF diag. v2 dla segmentów bez W: R/RE/R identyczne, baza
fizyczna `0x7d10a000`. Stan CPU (pulpit i koniec) był taki sam: CR0 `0x80010033`, CR4 `0x300668`, EFER `0xd01`,
WP/SMEP/SMAP/NXE = 1, PCIDE = 0.

**Interpretacja kvm-1.** Ten sam BRB, OVMF, QEMU i profil bez COM2 dał poprawny rozruch. To **wspiera** hipotezę,
że przyczyną BLOCKED w kvm-1 był COM2, ale **nie dowodzi wyłącznej przyczynowości**: ISO różni się jądrem, a próba
z COM2 nie była powtarzana (to celowe, bo autoryzowano tylko jedną sesję).

**Obserwacja BRB (zadanie przyszłe, bez implementacji).** Obecne zachowanie jest takie: błąd `ConOut->OutputString`
jest krytyczny. Proponowany kierunek:
- łagodna degradacja przy błędzie wyłącznie nieistotnego wyjścia;
- fail-closed dla integralności jądra, obowiązkowej konfiguracji, własności pamięci i kontraktu rozruchu;
- tryb bez konsoli nigdy nie może po cichu wybrać akcji destrukcyjnej ani instalacyjnej.

Zarejestrowano jako odrębne zadanie utwardzenia BRB. BRB nie przemianowano.

## 6. Punkty kontrolne K0–K6

### 6.1 Spójność migawek — wszystkie 7 PASS

Rozliczenie:
- oczekiwane = zatrzymane = 7;
- `brak_okna_w_logu` = [];
- `okno_bez_zatrzymania` = [];
- w każdym punkcie gość raportuje `pauza_ms=4000`, czyli zegar wirtualny stał podczas audytu.

| Punkt | t [s] | RIP | RFLAGS / CS | CR3 sprzęt = baza | Zatrzymanie [s] | Audyt [s] | Tablice odczytane |
|---|---|---|---|---|---|---|---|
| K0-baza | 39,9 | `hpet_odczytaj_tick()+0x39` | 0x2 (IF=0) / 0x8 | `0x7db3f000` = tak | 2,01 | 1,90 | 443 |
| K1-A-B-zywe | 46,4 | jw. | jw. | tak | 1,51 | 1,41 | 592 |
| K2-po-zakonczeniu-A | 52,1 | jw. | jw. | tak | 1,65 | 1,56 | 592 |
| K3-po-F1 | 60,1 | jw. | jw. | tak | 2,25 | 2,15 | 443 |
| K4-F2-stan-terminalny | 68,2 | jw. | jw. | tak | 1,49 | 1,40 | 592 |
| K5-po-aktywacjach-regionow | 73,9 | jw. | jw. | tak | 1,63 | 1,54 | 592 |
| K6-koniec | 111,2 | jw. | jw. | tak | 1,69 | 1,59 | 595 |

### 6.2 Wyliczenie korzeni — PASS (niezależnie od audytu)

Rejestr VMM (`g_rejestr_przestrzeni`) i tablica procesów były czytane z pamięci gościa, a nie z twierdzeń jądra,
i porównane z twierdzeniami PROC/SHM z COM1.

| Punkt | Rejestr (pamięć) | Twierdzenie jądra `przestrzenie` | Procesy (pamięć) | PROC vs pamięć | Rekordy SHM (tw./kompletne) |
|---|---|---|---|---|---|
| K0 | 1: `0xc9b3000` | 1 | 0 GOTOWY (baza), 1 ZABLOKOWANY_ZDARZENIE `0xc9b3000` | ZGODNE | 0 / tak |
| K1 | 3: `0xc9b3000`, `0xd7e3000`, `0xd8f8000` | 3 | + 2 GOTOWY `0xd7e3000` (A), 3 GOTOWY `0xd8f8000` (B) | ZGODNE | 6 / tak |
| K2 | 2: `0xc9b3000`, `0xd8f8000` | 2 | A usunięty | ZGODNE | 2 / tak |
| K3 | 1: `0xc9b3000` | 1 | jak K0 | ZGODNE | 0 / tak |
| K4 | 3: `0xc9b3000`, `0xd7e3000`, `0xd8f9000` | 3 | 2 **KONCZACY** `0xd7e3000` (F), 3 GOTOWY `0xd8f9000` (O) | ZGODNE | 3 / tak (2 × `wyc=1` F, 1 × O) |
| K5 | 2: `0xc9b3000`, `0xd7e3000` | 2 | 2 KONCZACY `0xd7e3000` | ZGODNE | 2 / tak (`wyc=1`) |
| K6 | 2: jw. | 2 | jw. | ZGODNE | 2 / tak |

Wnioski:
- W żadnym punkcie nie było korzenia spoza rejestru ani procesu na korzeniu bazy (PID > 0). Każdy żywy proces ma
  zarejestrowaną przestrzeń, a sprzętowy CR3 zawsze był równy bazie.
- Baza `0x7db3f000` leży w `.bss` obrazu (zgodne z `przygotuj_mapowania_jadra`).

### 6.3 Niezależny audyt fizyczny/PMM — NIEKOMPLETNE

| Punkt | Werdykt audytu | Werdykt punktu | Przyczyna |
|---|---|---|---|
| K0, K3 (2 korzenie: baza + `0xc9b3000`) | FAIL | FAIL | `hhdm-nieautoryzowany` 4084, `tablica-z-aliasem-niebezposrednim` 39, `wolna-ramka-zmapowana` 1 (4096 zapisanych naruszeń, 28 pominiętych powyżej limitu szczegółów) |
| K1, K2, K4, K5, K6 (3–4 korzenie) | NIEKOMPLETNE | NIEKOMPLETNE | `LimitZasobow`: szacunek 640 MiB dla ≈ 261 800 liści i 593–596 tablic — budżet audytora przekroczony **przed** zużyciem pamięci (zgodnie z projektem 6-S.5a-H) |

K0 przeszedł pełne drzewa: 188 785 fizycznych liści (200 545 logicznych), 443 tablice, 74 751 ramek liczonych.
Klasy: tożsamość 44 980, obraz 6 640, jądro-dynamiczne 126 517, HHDM 4 039, nieautoryzowany 4 084, użytkownik 2 525.
`rozbiezne_wpisy_jadra` = 0, `max_licznik_ramki` = 2.

**Analiza FAIL w K0/K3: błąd modelu audytora, nie dowód defektu jądra.** Dowód jest źródłowy, a zrzutów pamięci
nie zachowano, więc nie da się go potwierdzić ponownym audytem.

1. Reguła audytora (`audyt_tablic.py:762–767`) autoryzuje liść HHDM tylko nad ramkami z bitem `mapa_dostepnosci`.
2. Semantyka bitu w PMM (`pmm.cpp:126–131`) to „ramka może trafić do alokatora”, a nie „ramka należy do HHDM”.
   Jądro **celowo** mapuje w HHDM ramki z bitem 0:
   - podkład obrazu (`pmm.cpp:604–611`, R1A, `dodaj_zakres_direct_map`, etap 4);
   - zakresy stale zarezerwowane, które pozostają w `zakresy_hhdm`: niski 1 MiB (etap 3), zakresy BRB rodzaju 2/3/6
     (etap 5) i ramki pod VA okna obrazu (etap 6).
3. Wszystkie flagowane zakresy w K0 pasują do tych rezerwacji:
   - `0x0–0xa0000`: niski 1 MiB;
   - `0x100000–0x201000`, liście 2 MiB `0x400000`/`0x600000`/`0xc00000` i `0x808000–0x814000`, `0x900000–0xa01000`:
     ramki pod VA okna obrazu `0x100000–0xdf8000`;
   - `0x7d0b0000–0x7d0b7000`: BRB rodzaj 6 + kontrakt rodzaj 3;
   - `0x7d0c6000–0x7de02000`: BRB rodzaj 6 + pula tablic rodzaj 2 + obraz `0x7d10a000–0x7de02000`;
   - liść 2 MiB `0x7ea00000`: zawiera ramki BRB rodzaju 6 i moduł.

   Wszystkie flagowane liście są nadzorcy i NX (`u=false`, `x=false`), a VA = HHDM + PA.
4. Pozostałe dwa rodzaje to **kaskada**. Klasa `nieautoryzowany` nie jest bezpośrednia (`audyt_tablic.py:788`),
   więc liście są liczone:
   - liść 2 MiB `0x7ea00000` pokrywa 507 wolnych ramek, co daje `wolna-ramka-zmapowana`;
   - tablice bazowe w `.bss` obrazu (`0x7db3f000…`) są widoczne przez HHDM obrazu, co daje
     `tablica-z-aliasem-niebezposrednim`.

Wniosek:
- **Audytor z 6-S.5a-R/H nie był dotąd konfrontowany z rzeczywistym gościem.** Jego reguła HHDM wymaga korekty, czyli
  autoryzacji względem zakresów HHDM jądra (`zakresy_hhdm` − `wylaczenia_hhdm`) zamiast mapy dostępności, oraz
  ponownej walidacji mutantami.
- Jego budżet pamięci (≈ 268 000 liści) jest mniejszy niż rzeczywisty stan gościa przy ≥ 3 korzeniach. Potrzebne jest
  przetwarzanie strumieniowe albo inna reprezentacja, **bez** podnoszenia limitów.
- Obie zmiany wymagają autoryzacji. W tej sesji niczego nie zmieniano. **NIEKOMPLETNE ≠ PASS.**

## 7. Metadane CPU gościa — PASS (zweryfikowane)

| Źródło | MAXPHYADDR | Page1GB | Pozostałe |
|---|---|---|---|
| CPUID gościa (jądro diag., COM1) | 39 | 1 | LM=1, NX=1, SMEP=1, SMAP=1, LA57(CPUID)=0 |
| rejestry gościa (jądro) | — | — | IA-32e (EFER.LMA=1), PAE=1, LA57=0 ⇒ 4 poziomy, NXE=1, WP=1, SMEP=1, SMAP=1, PCIDE=0, PG=1 |
| QOM vCPU (QMP) | `phys-bits` = 39 | `pdpe1gb` = true | `host-phys-bits` = true |
| host `/proc/cpuinfo` (kontekst, nie dowód) | 39 | pdpe1gb | — |

Audytor używał `maxphyaddr=39` i `page1gb=True`, przy `zweryfikowane=True` (2 niezależne zgodności z QOM).
CPUID hosta służył tylko jako kontekst.

## 8. SHM w Ring 3 — PASS (jądro diagnostyczne)

Scenariusz E (jawny cykl życia):
- create + map: 1 mapowanie, jeden liść na ramkę, wzorzec Ring 3 widoczny przez HHDM;
- `shm_unmap` usuwa liście, obiekt żyje, a ramki pozostają zajęte (uchwyt);
- `shm_close` zwalnia 2 ramki **przed** wyjściem;
- zwykłe zakończenie odbywa się bez dodatkowych zwolnień i naruszeń.

Scenariusz A+B:
- 3 żywe mapowania (K1);
- po wymuszonym zakończeniu twórcy A liść B pozostaje (K2);
- po B obiekt jest zwolniony.

Pozostałe wyniki:
- Ponowne użycie slotów z rosnącą generacją: 5 ponownych użyć, 0 błędów generacji.
- Łącznie: 0 naruszeń „zwolnienie zmapowanej ramki” i 0 odmów strażnika PMM.
- 6-S.4 (powtórka w tym samym przebiegu): PASS 68/0.
- Dwa `[USER FAULT] … s6s4c.bur` to zamierzony wyjątek roli C z 6-S.4.

## 9. Fail-stop F1 i F2 — PASS

Wspólne dla F1 (2 wstrzyknięte błędy wycofania) i F2 (trwały błąd wycofania):

| Sprawdzenie | F1 | F2 |
|---|---|---|
| fail-stop wykonany w procesie F (pid 2) | OK (gen 14) | OK (gen 16) |
| w chwili decyzji: CR3 = przestrzeń F `0xd7e3000`, zarejestrowana | OK | OK |
| RSP `0xffff940000050c90` w stosie jądra F `[0xffff940000041000, 0xffff940000051000)` | OK | OK |
| rekord `wycofywane` (2 strony) opublikowany przed zakończeniem | OK | OK |
| referencja obiektu T utrzymana (mapowania = 1) | OK | OK |
| liść strony 0 usunięty, liść strony 1 trwa (`0x800000000d8e7207` = P, W, U, SHARED, NX → `0xd8e7000`) | OK | OK |
| **wyrocznia negatywna** po 1,5 s: `M[0]` = 1, `M[2]` = 0 (F nie wykonał żadnej instrukcji Ring 3 po powrocie z `shm_map`); w COM1 brak „F WYKONANIE PO POWROCIE” | OK | OK |
| obserwator O wykonuje się (`M[4]`: 0xc → 0xca w F1; 0xb → 0x131 w F2) | OK | OK |
| stan F nigdy nie wrócił do wykonywalnego (tylko KONCZACY / PUSTY) | OK | OK |

Różnica między scenariuszami:
- **F1 to udane sprzątanie odroczone.** Slot jest PUSTY, wstrzyknięcia wynoszą 1 mapowanie i 2 wycofania, a
  liście T zostały usunięte. T jest zwolniony (3 ramki, bez naruszeń), rekord wycofania usunięty. W K3 w rejestrze
  została tylko przestrzeń stała.
- **F2 to celowe, terminalne zatrzymanie zasobów, a NIE działanie bez wycieku.** Po wyczerpaniu prób
  (0x42 wstrzyknięć ≥ `MAKS_PROB` = 64) stan to KONCZACY i pojawia się
  `[SPRZATANIE] BLAD TERMINALNY pid=02 etap=shm - slot wycofany, zasoby niezwolnione`. Zatrzymane zasoby:
  - liść strony 1;
  - 3 ramki T (niezwolnione) i obiekt T z referencją;
  - przestrzeń `0xd7e3000` (zarejestrowana);
  - rekord wycofania.

  Stan ten utrzymuje się do końca sesji (K4, K5, K6: pid 2 KONCZACY, 2 rekordy `wyc=1`). To zamierzone fail-stop
  wobec nierozstrzygniętego stanu, kosztem trwale zajętych zasobów.

## 10. Wydajność — linia bazowa diagnostyczna (nie produkcyjna)

Metodologia bez zmian: `lfence; rdtsc`, kalibracja HPET 200 ms (480 047 146 cykli / 200,019 ms ⇒ **2,400 GHz**),
min/P50/P95/P99/max. Żaden pomiar nie obejmuje punktu kontrolnego. Zatrzymania VM i czas audytu (§6.1) są poza
mierzonymi przedziałami.

Ograniczenia:
- jądro **diagnostyczne** (wstrzykiwanie i instrumentacja wkompilowane, `DiagOpoznieniaIrq` wyłączony podczas
  pomiarów);
- gość KVM z jednym vCPU (zakłócenia hosta, wyjścia VM);
- TSC gościa biegnie także w pauzach VM, dlatego żaden pomiar nie przekracza punktu kontrolnego.

**To nie są wyniki dokładnej binarki produkcyjnej.** Tymczasowe progi 6-S.5b pozostają bez zmian i nie były
oceniane tymi danymi.

| Operacja | n / rozgrzewka | min | P50 | P95 | P99 | max |
|---|---|---|---|---|---|---|
| klon przestrzeni (`UtworzPrzestrzenAdresowaProcesu`) | 1000 / 32 | 2,529 ms | 2,581 ms | 2,767 ms | 3,043 ms | 4,355 ms |
| zniszczenie (`VmmZniszczPrzestrzenProcesuSprawdzona`) | 1000 / 32 | 2,714 ms | 2,766 ms | 2,975 ms | 3,356 ms | 4,750 ms |
| `VmmMapujNowaStroneJadra` | 1000 / 32 | 0,523 µs | 0,562 µs | 0,563 µs | 0,564 µs | 0,572 µs |
| `VmmOdmapujStroneJadra` | 1000 / 32 | 0,192 µs | 0,194 µs | 0,195 µs | 0,195 µs | 0,195 µs |
| `VmmZapieczetujRamkeKodu` | 1000 / 32 | 1,767 µs | 1,798 µs | 1,809 µs | 1,814 µs | 4,363 µs |
| `VmmZwolnijRamkeKodu` (odpieczętowanie + zwolnienie) | 1000 / 32 | 1,361 µs | 1,370 µs | 1,401 µs | 1,407 µs | 6,265 µs |
| uruchomienie procesu (`bws_uruchom_program_z_pliku`) | 1000 / 16 | 2,922 ms | 3,033 ms | 5,403 ms | 8,319 ms | 9,385 ms |
| zakończenie + sprzątanie do PUSTY (odpytywanie co 10 ms — kwantyzacja) | 1000 / 16 | 12,27 ms | 20,05 ms | 23,81 ms | 23,91 ms | 23,99 ms |
| `shm_map` z Ring 3 (rola P, wywołanie systemowe) | 1000 / 64 | — | 0,384 µs | 0,387 µs | 0,397 µs | 5,555 µs |
| `shm_unmap` z Ring 3 | 1000 / 64 | — | 0,275 µs | 0,277 µs | 0,280 µs | 0,297 µs |

Uwagi do pomiarów:
- Cykl klon/zniszczenie: 1000 cykli, d_tablice_netto = +0, d_wolne = +0, czyli **bez wycieku na cykl**.
- Wszystkie operacje miały 0 błędów.

Najdłuższe sekcje IF=0 (instrumentowane, osobny przebieg):

| Przebieg | Timer | VMM | VmmClone | PSF | Sterta | PMM | Najdłuższa przerwa timera | Interwały ≥ 12 ms |
|---|---|---|---|---|---|---|---|---|
| scenariusze SHM | 5,42 ms | 0,84 ms | 2,75 ms | 0,08 ms | 0,02 ms | 0,03 ms | 5,57 ms | 0 / 1316 |
| klon + proces + bezczynność | 3,00 ms | 2,87 ms | 2,68 ms | 0,10 ms | 0,01 ms | 0,01 ms | 5,58 ms | 0 / 592 |

Klonowanie przestrzeni trzyma IF=0 przez około 2,7 ms (`BlokadaVMM`). To obserwacja do budżetu opóźnień 6-S.5b,
a nie defekt w tej fazie.

## 11. Trzecia ramka tablic — hipoteza „2 + k” ODRZUCONA

| Aktywacja regionu | Żywe klony k | Przyrost tablic netto (pomiar) | 2 + k |
|---|---|---|---|
| `0xda00000` | 0 | **4** | 2 |
| `0xdc00000` | 1 | **5** | 3 |
| `0xde00000` | 2 | **6** | 4 |

Klony odniesienia: 176 przydzielonych / 176 zwolnionych tablic. Klony z podziałem tożsamości zwalniają 178 i 179
tablic (+k względem odniesienia), czyli przyrost „per klon” wraca przy zniszczeniu klonu. Bilans całego etapu:
d_netto = +12 = 3 × 4 (15 − 3 tablic klonów) i d_wolne = −12.

- **Model zmierzony: przyrost = 4 + k, w tym trwale 4 na region.** Składnik „+k” jest strukturalny i zwalniany
  razem z klonem. Wzrost na cykl wynosi 0 (1000 cykli klon/zniszczenie: +0).
- Ze źródła (`ramki_kodu.h:214–233`) wynika, że `aktywuj_region` dzieli HHDM (1) oraz tożsamość w każdej
  przestrzeni rejestru (1 + k), czyli 2 + k. **Atrybucja dodatkowych 2 trwałych tablic na region: UNKNOWN.** Sonda
  zapisała tylko liczniki i wpisy liści, a nie adresy nowych tablic. Pełny audyt K5 nie zakończył się (budżet),
  a zrzutów tablic nie zachowano. Hipotezy do sprawdzenia (bez dowodu): tablice pośrednie w ścieżce
  `rozbij_*`/`pobierz_lub_utworz_*` albo alokacje tablic przez ramki kodu przydzielane w trakcie sondy
  (280–331 alokacji przed aktywacją).

## 12. W10: pula tablic programu rozruchowego — PASS

W każdym punkcie K0–K6 sprawdzono kopię kontraktu jądra (`kopia_natywna`). Pula tablic to `0x7d0ca000`
(rodzaj 2, 64 ramki). Zakresy odzyskiwalne rodzaju 6 to `0x7d0c6000` (4 ramki), `0x7d0b0000` (6) oraz `0x7ea66000`,
`0x7ea67000`, `0x7ea68000` i `0x7ea6f000` (po 1). Łącznie **78 ramek**.

| Pytanie | Wynik (każdy punkt) |
|---|---|
| bit wolny w PMM | 0 / 78 |
| bit dostępności (alokowalne) | 0 / 78 |
| aktywna tablica któregokolwiek odczytanego korzenia | 0 / 78 |
| `cr3_rozruchu` (`0x7d0ca000`) aktywną tablicą | nie |

Klasyfikacja:
- **wycofane, ale zarezerwowane** (nie aktywne struktury stronicowania i nie ramki alokowalne);
- brak przedwczesnego zwolnienia;
- brak odzyskiwania, zgodnie ze źródłem (nie jest to defekt).

Zastrzeżenie: w K0 i K3 przejście tablic było pełne. W pozostałych punktach audyt przerwał przejście na budżecie
(592–595 tablic wobec szacunku 593–596), więc wynik „0 aktywnych” dotyczy odczytanych tablic. Pula BRB była jednak
wyłączona z PMM i nieaktywna we wszystkich pełnych przejściach. Ramki puli nadal mają alias HHDM (nadzorca, NX).

## 13. 6-S.5a-IST: strona ochronna stosu IST #DF — CONFIRMED (dowód pośredni)

| Element | Wartość | Źródło |
|---|---|---|
| `stos_ist_double_fault` | VA `0xa2b000`, 0x8000 B, wyrównanie 4 KiB, koniec `0xa33000` | `nm -S` ELF diag. v2 |
| zamierzona strona ochronna | `[0xa2b000, 0xa2c000)` (pierwsza strona; `stos_jadra.cpp:98–104`) | źródło |
| IST1 w TSS | wg źródła = `0xa33000` (`tss.cpp:473`, `szczyt_stosu_ist`) | **natywnie NOT RUN** (błąd adaptera §2) |
| `globalny_tss` / TR | `0xa1a000`, 0x68 B | ELF; TR natywnie nieodczytany |
| ramka fizyczna strony ochronnej | `0x7da35000` (= `pa_od` segmentu RW `0x7d2c9000` + (`0xa2b000` − `0x2bf000`)) | układ segmentów zweryfikowany audytem: 0 × `obraz-zla-ramka` |
| **obecność w bazie `0x7db3f000` i w korzeniu `0xc9b3000`** | **P=1 w obu (K0 i K3)** | dowód licznikowy poniżej |
| uprawnienia efektywne | nadzorca (U=0), niewykonywalna (0 × `obraz-uprawnienia` przy segmencie bez X), zapis: **niepotwierdzony** (dozwolony przez segment RW, audytor go nie flaguje) | audyt K0/K3 |
| alias HHDM | `0xffff80007da35000` → `0x7da35000`, obecny, nadzorca, NX | rekord naruszenia K0 (`hhdm-nieautoryzowany`, model §6.3) |
| alias tożsamości `0x7da35000` | UNKNOWN (brak danych per-VA) | — |

Dowód licznikowy:
- Okno obrazu ELF diag. v2 ma dokładnie 3320 stron. Segmenty audytora: `0x100000–0x101000`, `0x101000–0x23e000`,
  `0x23e000–0x2bf000`, `0x2bf000–0xdf8000`, z czego `0xa2b000` leży w ostatnim.
- W K0 i K3 audytor przeszedł **pełne** drzewa 2 korzeni (bez `LimitZasobow`). Naliczył dokładnie **6640 = 2 × 3320**
  fizycznych liści klasy `obraz`. Klasa wymaga liścia 4 KiB nadzorcy w oknie, z PA zgodnym z układem.
- Liście są kluczowane fizycznie (tablica, indeks). Jeden korzeń może więc dać najwyżej 3320 różnych VA okna, a
  tablica współdzielona między korzeniami zmniejszyłaby sumę.
- Suma 6640 wymaga, aby **każda** strona okna, w tym `0xa2b000`, była obecna w obu korzeniach.

Wniosek: zamierzona strona ochronna pozostaje zmapowana (P=1). `VmmOdmapujStroneJadra(ist_df_baza)` jest odrzucane
dla VA w oknie obrazu, a wynik jest ignorowany (`(void)`). **Finding 6-S.5a-IST: CONFIRMED.** Przepełnienie stosu #DF
nie trafi w stronę ochronną, tylko nadpisze `.bss` poniżej `0xa2b000`. Bezpośrednio poniżej leży
`stos_ist_nmi` (`0xa23000–0xa2b000`), a pod nim `stos_ist_machine_check` (`0xa1b000–0xa23000`) i `globalny_tss`
(`0xa1a000`), zgodnie z `nm -n`.

Zastrzeżenie dowodowe: dokładne wartości PTE na każdym poziomie, IST1 z TSS i TR **nie zostały zapisane** (błąd
parsowania symbolu w adapterze). Klasyfikacja opiera się na rygorystycznym dowodzie licznikowym z pełnego przejścia
audytora oraz na źródle.

Nie wyzwalano #DF ani przepełnienia. Nie zmieniono `VmmOdmapujStroneJadra`, ochrony okna obrazu, położenia stosu IST
ani linkera. **Potwierdzone 6-S.5a-IST blokuje końcowe zamknięcie 6-S.5a do czasu odrębnie autoryzowanej korekty.**

## 14. Ścieżki przerwań — wywołania pośrednie

### 14.1 Błąd narzędzia grafu (wykryty i poprawiony)

`graf_wywolan_irq_6s5a.py` (v1, użyty w poprzednim raporcie) kluczował funkcje nazwą. Statyczne funkcje
przestrzeni anonimowej o tej samej nazwie w różnych jednostkach (np. `serial_wypisz(char const*) [clone .part.0]`)
nadpisywały adres, więc `movabs` wskazujące nadpisaną kopię **nie tworzyło krawędzi**. Dla dowodu nieosiągalności
to błąd niebezpieczny.

Poprawka v2 tworzy mapę adres→nazwa ze wszystkich nagłówków, a scalenie po nazwie służy jako nadmierna
aproksymacja. Kopia v1 jest w `irq/graf_wywolan_irq_6s5a-v1.py`, a wyniki v1 zachowano.

Ponowny przebieg na ELF produkcyjnym `20fdd5e7…` (`irq/graf-prod-v2.json`):
- 239 funkcji osiągalnych (było 236; nowe to 3 funkcje logowania);
- **zbiór ujść identyczny** (7: bufory grafiki w górnej połowie, alokacja/zwolnienie ramek, podziały, W1);
- wierzchołki odcięte bez zmian.

Wnioski z poprzedniego raportu §4 utrzymują się na poprawionym narzędziu.

### 14.2 Klasyfikacja miejsc (`narzedzia/brb/posrednie_irq_6s5a.py`, `irq/posrednie-prod.json`)

Poprzednie „155 funkcji z wywołaniami pośrednimi” liczyło każde `call *%reg`, także zwykłe wywołania modelu
dużego. Klasyfikacja per miejsce (1083 miejsca w 159 funkcjach osiągalnych):

| Klasa | Miejsc | Znaczenie |
|---|---|---|
| ROZWIĄZANE | 925 | `movabs $funkcja,%reg; call *%reg` (krawędź bezpośrednia, już w grafie) |
| WSKAŹNIK | 44 | cel ładowany z pamięci (pole struktury / zmienna; baza nieustalona statycznie) |
| NIEZNANE | 114 | liniowa analiza wsteczna nie ustaliła definicji (głównie wartości odtwarzane ze stosu, gałęzie) |

Mechanizmy wskaźników zidentyfikowane w kodzie osiągalnym z IRQ:

| Mechanizm | Miejsca rejestracji / dozwolone cele | Czy cel osiąga ujścia groźne dla SHM |
|---|---|---|
| dynamiczne IRQ (`dynamiczne_irq[v].handler`, `idt.cpp:961`) | dokładnie 8 wywołań `idt_zarejestruj_irq` (xhci, virtio-input/rng/blk/gpu/net ×3) = 8 korzeni grafu | nie (graf) |
| metody wirtualne sterowników ekranu (`call *0x18…0x70(%rax)` w `grafika_*`, `PrzeniesNaEkran*`) | w całym jądrze są **tylko 3** tablice wirtualne: `SterownikGOP`/`VESA`/`VirtioGPU` | jedyne metody osiągające ujście (`kfree`) to destruktory (vtable+0x30/0x38 = slot vptr+0x20/0x28); miejsca IRQ używają slotów 0x18 i 0x38–0x70 ⇒ nie |
| eskalacja okien podrzędnych `okna_podrzedne_tick` → `scheduler_zazadaj_zakonczenia_z_timera` (zapis stanu → KONCZACY z kontekstu timera) | wywoływane wyłącznie z `PrzelaczKontekst` (`scheduler.cpp:1452`) | tylko za odcięciem (warunki `PrzelaczKontekst` nie zachodzą w ciele wywołania systemowego). **Doprecyzowanie poprzedniego raportu:** z IRQ istnieje zapis → KONCZACY, ale wyłącznie za `PrzelaczKontekst`. |
| platforma audio (`Ac97::Kontroler`, `pcm_*`, `hda_*`), kompozytor (`skladacz_obrazu_*`, wartości ze stosu), tablice klawiatury | nie zamknięte statycznie | nie wykazano; UNKNOWN |

Kontrola odwrotna (nadmierna aproksymacja zbioru celów). Z 671 funkcji o pobranym adresie 297 sięga ujść z listy
zakazanej, w tym 256 wejść ISR przez `tablica_isr`. Ujścia **groźne dla transakcji SHM** (`shm_*`, odmapowanie SHM,
niszczenie przestrzeni, `UstawPrzestrzenAdresowa`, sprzątanie procesu, żądanie zakończenia, klonowanie, ramki kodu,
synchronizacja VMM) osiąga tylko 7 funkcji:

| Funkcja | Gdzie jej adres jest pobierany |
|---|---|
| `wejscie_jadra64` | wejście jądra |
| `brama_wywolan_systemowych` | MSR wywołań systemowych |
| `mapuj_segment_z_pliku` | loader |
| `ZniszczPrzestrzenAdresowaProcesu` | loader, test symbolu słabego |
| `zniszcz_hierarchie_procesu` | rekurencja |
| `VmmOdmapujStroneWspoldzielonaWPrzestrzeni` | `shm_obiekty.inc:183/272`, wywołanie bezpośrednie z rejestrem zachowywanym |
| `scheduler_zazadaj_zakonczenia_z_timera` | za odcięciem |

**Żaden z tych adresów nie jest pobierany w kodzie osiągalnym z IRQ.** Sprawdzone „ucieczki” to artefakty
heurystyki: wywołania bezpośrednie przez rejestr zachowywany albo test symbolu słabego, a nie zapisy do gniazd
wskaźników.

**Status: PASS warunkowy, pełny dowód NIEOSIĄGNIĘTY.** Pozostałe założenie: 158 nierozwiązanych miejsc (44 + 114)
nie wywołuje żadnej z 7 funkcji groźnych dla SHM. Obecne dowody nie wskazują ścieżki naruszającej. Materialność dla
bezpieczeństwa transakcji SHM: **niska, ale niewykluczona (UNKNOWN)**. Natywnie przerwania działały przez cały test,
a wszystkie migawki i wyrocznie były spójne, ale to obserwacja, nie dowód.

## 15. Kontrakt rozliczenia 6-S.5b — doprecyzowanie (propozycja, **bez implementacji**)

Uzupełnia §13 raportu natywnego. Jest to propozycja oczekująca na akceptację właściciela i nie stanowi autoryzacji
licznika.

1. **Przepełnienie przed publikacją PTE.** `L(f) + 1` sprawdzane (i rezerwowane) **przed** zapisem liścia. Przy
   przepełnieniu odmowa, bez zapisu PTE, a operacja VMM zwraca błąd. Kolejność „najpierw PTE, potem +1” obowiązuje
   tylko po udanej kontroli pojemności pod tą samą `BlokadaVMM`.
2. **Niedopełnienie i niespójność.**
   - Dekrement przy `L(f) == 0` oznacza stan terminalny: brak zwolnienia ramki, ramka w kwarantannie, log, operacja
     wycofana, licznik nie przechodzi poniżej 0.
   - Rozbieżność z audytorem oznacza FAIL/NIEKOMPLETNE, nigdy autokorektę licznika.
3. **Odmowa mapowania wolnych ramek alokatora.** Zapis liścia nieobjętego wyjątkiem dla ramki z bitem wolnym w PMM
   jest odrzucany przed publikacją (dotyczy W1 i W8).
4. **Alokacje ciągłe i zakresowe.** Własność sprawdzana per ramka. `ZaalokujCiagleRamki` i `ZaalokujRamkeWZakresie`
   nie zmieniają `L(f)`. Mapowania DMA liczone per ramka. Zwolnienie zakresu wymaga `L(f) == 0` dla **każdej**
   ramki, w przeciwnym razie odmowa całego zakresu.
5. **Wycofanie i zamiana.**
   - Transakcja przywraca poprzednie PTE i poprzednie `L`.
   - Zamiana liścia to −1 dla starej ramki i +1 dla nowej, z kontrolą przepełnienia (+1) przed zapisem.
   - Wycofanie po częściowym sukcesie (jak `shm_map`) dekrementuje tylko liście faktycznie usunięte, a `Blad`
     pozostawia `L` bez zmian (rekord `wycofywane`).
6. **Unieważnienie TLB.** Kolejność: wyzerowanie PTE, `invlpg` / flush (wszystkie przestrzenie, w których liść
   istniał; jeden CPU), −1. Dekrement nigdy przed unieważnieniem.
7. **Zwolnienie ramki.** Dopiero po −1 i tylko przy `L(f) == 0` (PMM / obiekt SHM / ramka kodu). Ramki z rekordem
   `wycofywane` są nieusuwalne.
8. **Aliasy bezpośrednie.** Autoryzacja względem **zakresów HHDM jądra** (`zakresy_hhdm` − `wylaczenia_hhdm`), a nie
   mapy dostępności PMM (lekcja z §6.3). Tożsamość i okno obrazu jak w §13. Każdy inny alias jest liczony.
9. **Kod zapieczętowany.** Wszystkie aliasy bezpośrednie (HHDM i tożsamość w każdej przestrzeni) mają W=0.
   Weryfikacja przy pieczętowaniu (`pieczetuj`) i w audycie. `RamkiKodu.odwolania(f)` = liczba liści U+X.
10. **Kompletność bootstrapu.** Jeden pełny skan bazy (W10, obraz, HHDM, tożsamość) **przed** utworzeniem pierwszej
    przestrzeni procesu i przed rejestrem. `UtworzPrzestrzenAdresowaProcesu` odmawia, dopóki bootstrap nie jest
    zakończony.
11. **Pamięć spoza domeny (≥ 1 GiB, MMIO, firmware, BRB).** Nie jest liczona, ale każde mapowanie niebezpośrednie
    takiej ramki wymaga jawnej klasy (MMIO sterownika z typem cache, framebuffer). Bez klasy oznacza naruszenie.
    Ramek spoza domeny nigdy nie zwraca się do PMM.
12. **Duże liście niebezpośrednie: nadal ZABRONIONE** (jawne ograniczenie bez zmian).

## 16. Inwentarz zmian (nieśledzone, bez commitów)

| Plik | Zmiana w tym etapie |
|---|---|
| `docs/brb/faza-6-s-5a-akceptacja-natywna-kvm2.md` | nowy (ten raport) |
| `docs/brb/faza-6-s-5a-akceptacja-natywna.md` | dopisany §18 (odsyłacz); treść kvm-1 bez zmian |
| `narzedzia/brb/sesja_6s5a.py` | przed sesją: §2 pkt 1–5 (`da2ea8c8…`, użyty w kvm-2); po sesji: poprawka parsowania symbolu (`b5a1460b…`) |
| `narzedzia/brb/graf_wywolan_irq_6s5a.py` | poprawka rozwiązywania adresów (§14.1) |
| `narzedzia/brb/posrednie_irq_6s5a.py` | nowy (§14.2) |

Źródła produkcyjne, linker, BRB, instalator, Tarcza, PZB, aktualizacje, Makefile, jądro diagnostyczne i ISO v2: **bez
zmian**.

Dowody: `.brb-build/6s5a-nat/sesje-v2/kvm-2/` (COM1, `sesja.json`, `punkt-K*.json`, `polecenie.json`, zrzut ekranu),
`sesje-log-v2/kvm-2.out` i `kvm-2-straznik.log`, `v2/sesja-kvm-2-konsola.log`, `irq/graf-prod-v2.*`,
`irq/posrednie-prod*.*`.

## 17. Werdykt

| Pozycja | Status |
|---|---|
| Weryfikacja budowy produkcyjnej (poprzedni raport) | PASS (bez zmian) |
| Wykonanie natywne binarki produkcyjnej | **NOT RUN** |
| Sesja `kvm-2` (jedyna autoryzowana) | wykonana, 115 s, bez ingerencji strażnika |
| Rozruch BRB i wejście do jądra diag. | **PASS** (hipoteza COM2 wsparta, niedowiedziona) |
| Metadane CPU gościa | **PASS** (zweryfikowane QOM) |
| Spójność migawek K0–K6 | **PASS** (7/7) |
| Wyliczenie korzeni (rejestr, procesy, CR3) | **PASS** |
| Niezależny audyt fizyczny/PMM | **NIEKOMPLETNE** (K0/K3 FAIL — błąd modelu HHDM audytora; K1/K2/K4–K6 limit budżetu) |
| Cykl życia SHM w Ring 3 | **PASS** (jądro diag.) |
| Fail-stop F1 (sprzątanie odroczone) | **PASS** |
| Fail-stop F2 (zatrzymanie terminalne zasobów) | **PASS** jako fail-stop; **nie** działanie bez wycieku |
| W10 | **PASS** (wycofane, zarezerwowane, nieaktywne) |
| 6-S.5a-IST | **CONFIRMED** (pośrednio; dokładne PTE/TSS: NOT RUN) — **blokuje** |
| Trzecia ramka | hipoteza **ODRZUCONA** (4 + k); atrybucja 2 tablic **UNKNOWN**; brak wycieku na cykl |
| Wydajność | **PASS jako linia bazowa diagnostyczna** (n = 1000); produkcyjna: NOT RUN |
| Nieingerencja IRQ | **PASS warunkowy** (158 miejsc nierozwiązanych, UNKNOWN) |
| Kontrakt 6-S.5b | doprecyzowany (propozycja) |
| Faza 6-S.5a | **NIEUKOŃCZONA**; ZT-12 **OTWARTE** |
| Referencyjny TCG | **BLOCKED** |
| Faza 6-R | **PARTIAL** |
| Pełna Faza 8 | **NIEZAIMPLEMENTOWANA** |
| Gotowość produkcyjna | **NIEPOTWIERDZONA** |

**Decyzje do podjęcia przez właściciela:**
1. Autoryzacja korekty 6-S.5a-IST (np. przeniesienie stosu IST poza okno obrazu albo dopuszczenie odmapowania tej
   jednej strony). Wymaga zmiany produkcyjnej i ewentualnie linkera, więc nie została wykonana.
2. Autoryzacja korekty audytora: autoryzacja HHDM względem zakresów jądra, przetwarzanie mieszczące ≥ 4 korzenie
   w budżecie bez podnoszenia limitów, ponowna walidacja mutantami.
3. Ewentualna kolejna sesja natywna po 1–2 (z zapisem zrzutów tablic dla atrybucji trzeciej ramki i dokładnych
   PTE strony ochronnej).
4. Zadanie utwardzenia konsoli BRB (§5).

Nie przechodzę do 6-S.5b.
