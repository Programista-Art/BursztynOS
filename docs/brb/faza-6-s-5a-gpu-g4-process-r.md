# Faza 6-S.5a-GPU-G4-PROCESS-R — korekta weryfikacji tożsamości procesu QEMU w procedurze natywnej G4

Data: 2026-12-21. Gałąź `feature/bootloader`. Etap wyłącznie offline.

**QEMU launches 0. KVM sessions 0. TCG sessions 0. Native acceptance NOT PERFORMED. Future native execution authorization NOT GRANTED.**

Wynik kvm-gpu-f1 pozostaje bez zmian: NIEKOMPLETNE, kod 2, natywna = false, obserwacje 0/3, autoryzacja zużyta. **Przyczyna historycznej blokady pozostaje NIEZNANA (UNKNOWN).** Ten etap nie twierdzi, że ją usunął.

---

## 1. Stan bazowy

| Element | Wartość |
|---|---|
| Gałąź | `feature/bootloader` |
| HEAD = origin/feature/bootloader | `2c4fa16a56c1d76f4f0ec21fbc8a71007130165a` („zapis niekompletnej sesji natywnej G4”), czyste drzewo |
| Pochodzenie | `2c4fa16` jest potomkiem `7b3735a`; jedyna różnica względem `7b3735a` to `docs/brb/faza-6-s-5a-gpu-g4-natywna.md` |
| Raport G4 | `c13e11b7ddeacd03d2c486e17138911c72ed28c3782725ff66c808100f880a6b` (zgodny) |
| Inwentarz dowodów kvm-gpu-f1 | `b6e3530c0f4f148b10cd13a17dcb7640348ae2c2a52bbfe1213deaa851b2b4bf`, 112 wpisów (zgodny, §6) |

## 2. Przegląd `Host.proces` i ustalenia

### 2.1 Stan przed korektą (`7b3735a`)

`Host.proces` czytał po kolei `/proc/PID/exe`, `/proc/PID/cmdline` i cgroup procesu. Wszystkie trzy porównania łączył w jednym `wymagaj(exe == QEMU and cmd == argv and cgroup == cgroup(self), 'Niezgodny rzeczywisty proces QEMU')`.

Potwierdzone wady (narzędzia, nie produkcji):

1. **W-P1: brak diagnostyki.** Odczytane wartości nie były zapisywane, a trzy warunki dawały jeden wspólny komunikat. Po odrzuceniu nie da się ustalić, który warunek zawiódł.
2. **W-P2: brak rozróżnienia stanów.** Błąd odczytu `exe` (np. EACCES, ENOENT dla zakończonego procesu) wychodził jako wyjątek `OSError`, czyli inny komunikat. Pusty `cmdline` zakończonego procesu był porównywany jak zwykła wartość. Zakończenie procesu, ponowne użycie PID ani brak dowodu nie były odróżniane od rzeczywistej niezgodności.
3. **W-P3: brak pokrycia testami.** Uprząż NATIVE-PREP podmieniała `start_qemu`, `proces` i `proces_zgodny`. Rzeczywista metoda nie była wykonana w żadnym teście.
4. **W-P4: test punktu wejścia zależny od stanu.** `test_rzeczywisty_punkt_wejscia` zakładał, że przestrzeń `kvm-gpu-f1` nie istnieje. Po zużyciu autoryzacji test przestał odpowiadać stanowi repozytorium.

### 2.2 Przyczyna historycznej blokady: NIEZNANA

Dowody kvm-gpu-f1 zawierają tylko komunikat `Niezgodny rzeczywisty proces QEMU`, `qemu_kod −9` i czas 15,02 s. Brak `proces.json` i brak QMP. Odczyty `/proc` nie zostały zapisane.

Wiadomo tyle:
- komunikat pochodzi z porównania, a nie z błędu odczytu (inaczej byłby to tekst `OSError`);
- plik `/usr/bin/qemu-system-x86_64` jest zwykłym plikiem, nie dowiązaniem;
- poprzednia diagnoza na `/usr/bin/sleep` wykazała, że mechanizm startu i odczytu `/proc` po `Popen` działa w tym środowisku.

Dowody nie rozstrzygają, czy zawiódł plik wykonywalny, wiersz poleceń czy grupa zasobów. **Przyczyna: UNKNOWN.** Rozstrzygnąć to może dopiero diagnoza zapisana w przyszłej, osobno autoryzowanej sesji.

## 3. Zakres zmian narzędzi

### 3.1 `narzedzia/brb/procedura_gpu_g4_native_6s5a.py`

- **`tozsamosc_procesu(pid, exe, argv, cgroup, rodzic, nie_wczesniej_niz)`.** Każdy odczyt `/proc` jest wykonywany osobno i zapisywany surowo:
  - `exe` (readlink, z dodatkowym porównaniem urządzenia i i-węzła z oczekiwanym plikiem);
  - `cmdline` (lista i liczba bajtów);
  - `cgroup`;
  - `PPid`;
  - `stat` przed odczytami i po nich (stan, czas startu).
- **Stan warunku:** `ZGODNY`, `NIEZGODNY` (potwierdzona niezgodność), `BRAK-DOWODU` (pusta lub nieobecna wartość) albo `BLAD-ODCZYTU` (errno i nazwa błędu).
- **Warunki:** `exe`, `cmdline`, `cgroup`, `rodzic`, `start`.
- **Stan procesu:**
  - `ZAKONCZONY`: proces zombie albo `stat` po odczytach daje ENOENT/ESRCH;
  - `NIESPOJNY`: inny rodzic niż runner, inny czas startu przed i po odczytach albo start wcześniejszy niż start runnera (model ponownego użycia PID);
  - `ZYWY` w pozostałych przypadkach.
- **Wynik:** `ZGODNY` wyłącznie przy wszystkich warunkach ZGODNY i procesie ZYWY. W pozostałych przypadkach obowiązuje pierwszeństwo: `ZAKONCZONY`, `NIESPOJNY`, `NIEZGODNY`, `BLAD-ODCZYTU`, `BRAK-DOWODU`.
- **`Host.diagnoza_procesu`** wywołuje funkcję z oczekiwaniami natywnymi: `/usr/bin/qemu-system-x86_64`, dokładny argv, cgroup runnera, PID runnera i start runnera.
- **`Host.proces(proc, argv, diag)`** tworzy rekord procesu tylko wtedy, gdy diagnoza dotyczy tego PID, tego pliku QEMU i tego argv, a wszystkie pięć warunków jest ZGODNY. W przeciwnym razie `Blokada` z komunikatem `opis_diagnozy`, np. `wynik NIEZGODNY, proces ZYWY; exe=NIEZGODNY, cmdline=ZGODNY, …`. Wartości rekordu pochodzą z diagnozy, bez ponownego odczytu.
- **Runner** zapisuje najpierw `sesja/proces-diagnoza.json` (zawsze), a `sesja/proces.json` dopiero po pozytywnym `Host.proces`. Kolejne kroki (QMP, obserwacje) i obsługa wyjątku są bez zmian. Blokada daje nadal `BLAD-TRANSPORTU-LUB-BUDZETU` z kodem 2, a komunikat zawiera teraz stany warunków.
- **Ocena pochodzenia** (`ocen_pochodzenie`) wymaga dodatkowo diagnozy w formacie `bursztyn-diagnoza-procesu-g4-1`, z wynikiem ZGODNY, procesem ZYWY, pięcioma warunkami ZGODNY oraz PID, exe, argv i startem równymi rekordowi `proces.json`. Brak diagnozy daje NIEKOMPLETNE, a sprzeczna diagnoza ODRZUCONE.

Wymagania nie zostały osłabione. Nadal obowiązują dokładny plik `/usr/bin/qemu-system-x86_64`, dokładny argv i ta sama scope. Dodano dwa nowe wymagania: proces musi być bezpośrednim potomkiem runnera i musi mieć spójny czas startu. Wymagania akceptacji G4 (`akceptacja_gpu_g4_6s5a.py`, polityka), scenariusz, profil, limity i artefakty są bez zmian.

### 3.2 `testy/test_6s5a_gpu_g4_native_prep.py`

- `HostTestowy.diagnoza_procesu` używa **rzeczywistej** `tozsamosc_procesu` na rzeczywistym potomku (serwer fikstury). Poprzednio odczyt był podmieniony.
- Mutacja `proces-obcy` i trzy testy: `test_proces_obcy`, `test_diagnoza_procesu_podmieniona`, `test_brak_diagnozy_procesu`.
- `test_rzeczywisty_punkt_wejscia` zamiast nieistnienia przestrzeni wymaga, by `sprawdz`, `uruchom` i `akceptuj` na zużytej przestrzeni kvm-gpu-f1 dały kod 3 bez żadnej zmiany: skróty, tryby i czasy modyfikacji identyczne, `ZUZYTA.json` obecny.

### 3.3 Nowe pliki

- `testy/test_6s5a_gpu_g4_process_r.py`: 18 testów bezpośrednich (§4).
- `narzedzia/brb/mutanty_gpu_g4_process_6s5a.py`: kampania P1–P12 (§5).

## 4. Testy na rzeczywistych nieszkodliwych procesach

Pomocnikami są lokalny interpreter `python3 -I -B -c 'time.sleep(30)'`, natychmiast kończący się `pass`, PID 1 (tylko odczyt) i proces nadrzędny testu (tylko odczyt). Implementacja weryfikacji nie jest podmieniana. Plik QEMU występuje wyłącznie jako oczekiwana ścieżka (`stat`) i nigdy nie jest wykonywany.

Przebieg końcowy `gpr-process-r-1` (uruchamiacz 768M / 1G / swap 0, pułapka QEMU w PATH): **18/18 OK**.

| Przypadek | Wynik rzeczywistej diagnozy |
|---|---|
| poprawny potomek | ZGODNY, 5/5 ZGODNY, ten sam i-węzeł exe |
| obcy plik wykonywalny (oczekiwany QEMU) | NIEZGODNY, tylko `exe` |
| obcy lub skrócony wiersz poleceń | NIEZGODNY, tylko `cmdline` |
| inna grupa zasobów (oczekiwana nadrzędna) / PID 1 w `init.scope` | NIEZGODNY `cgroup` |
| brak oczekiwanej cgroup lub startu | BRAK-DOWODU |
| PID 1: odczyt exe odmówiony (EACCES) | BLAD-ODCZYTU, tylko `exe` |
| proces zakończony, niezebrany (zombie) | ZAKONCZONY (exe ENOENT, cmdline BRAK-DOWODU) |
| proces zakończony i zebrany | ZAKONCZONY |
| proces nadrzędny jako „potomek” | NIESPOJNY (`rodzic`, `start`) |
| `Host.diagnoza_procesu` + `Host.proces` na pomocniku | Blokada, komunikat `exe=NIEZGODNY … cmdline=ZGODNY` |
| podrobiona diagnoza „ZGODNY” z niespełnionym warunkiem, obcym PID, zakończonym procesem lub obcym argv | Blokada |

## 5. Regresje i mutacje

Wszystkie przebiegi szły przez chroniony uruchamiacz (768M / 1G / swap 0), sekwencyjnie, z pułapką QEMU (`qemu-system-x86_64`, `qemu-system-i386`, `qemu-kvm`, `kvm` na początku PATH). Plik `pulapka-qemu/WYWOLANIA` nie powstał, a po przebiegach nie działał żaden proces QEMU. Strażnik we wszystkich przebiegach: OK, 0 alarmów, szczyt obciążenia ≤ 247 MiB, MemAvailable ≥ 4816 MiB.

| Przebieg | Wynik |
|---|---|
| `gpr-process-r-1` — nowe testy bezpośrednie | **18/18 OK** |
| `gpr-native-prep-1` — NATIVE-PREP (29 dotychczasowych + 3 nowe; procedura `sprawdz` / `uruchom` / `akceptuj` przez odrębne procesy i gniazdo UNIX) | **32/32 OK** |
| `gpr-reg-g4-prep-1` — G4-PREP | **17/17 OK** |
| `gpr-reg-g4-adapter-1` — G4-ADAPTER | **36/36 OK** |
| `gpr-mutanty-2` — nowa kampania P1–P12 (`.brb-build/g4pr/m1/wynik.json`) | **12/12 WYKRYTY**, baza przechodzi (P i N = 0) |
| `gpr-mutanty-hist-2` — historyczna kampania `mutanty_gpu_g4_native_6s5a.py`, bez zmian skryptu (`.brb-build/g4pr/hist/wyniki.json`) | **18/18 zgodne** (9 mutacji: baza przechodzi, każdy mutant wykryty) |

Mutanty P1–P12 symulują kolejno:
- P1–P5: ignorowanie każdego z pięciu warunków;
- P6: niewykrywanie zakończenia procesu;
- P7: błąd odczytu traktowany jako zgodność;
- P8: akceptację pustego dowodu;
- P9: `Host.proces` bez wymogu kompletu warunków;
- P10: diagnozę innego procesu;
- P11: ocenę pochodzenia bez diagnozy;
- P12: wynik bez pierwszeństwa stanów.

Przebiegi nieważne lub zastąpione, zachowane z opisem:
- `gpr-proba-1` i `gpr-native-prep-proba-1`: ZASTĄPIONE (próby przed końcowym stanem źródeł, wynik OK);
- `gpr-mutanty-1` i `gpr-mutanty-hist-1`: NIEWAŻNE. Katalogi danych w `.brb-build/6s5a-gpu-g4-process-r/mutanty/` dawały ścieżkę gniazda fikstury dłuższą niż 108 B. Procedura słusznie blokowała („Niedozwolona ścieżka w profilu QEMU”), co jest wadą ścieżek uprzęży, nie procedury. W powtórzeniu użyto krótkiej ścieżki `.brb-build/g4pr/`.

Wymagania autoryzacji pozostają egzekwowane. Testy `brak_zgody`, `obca_zgoda`, `brak_zatwierdzenia`, `zuzyta`, `istniejace_wyniki`, `inwentarz`, `profil`, `pamiec` i `proba_host_natywny` przechodzą.

Zużyta autoryzacja nie może zostać użyta ponownie. Rzeczywisty punkt wejścia na przestrzeni kvm-gpu-f1 daje kod 3 dla `sprawdz`, `uruchom` i `akceptuj`, a przestrzeń pozostaje bez zmian.

Żaden test syntetyczny nie daje AKCEPTACJI-NATYWNEJ. Każdy przebieg sprawdza `natywna = false`, uprząż nie może utworzyć procedury z natywnym hostem, a `test_promocja` i `test_syntetyczny_naglowek` przechodzą.

## 6. Weryfikacja dowodów historycznych

Weryfikacja `weryfikuj_historie.py` przez uruchamiacz (przebieg `gpr-historia-2`, po wszystkich testach) jest tylko do odczytu i używa `posix_fadvise(DONTNEED)`. Wpisy wskazujące pliki zmienione w tym etapie porównano z blobem zatwierdzonego commita `7b3735a`.

| Inwentarz | SHA-256 pliku | Wpisy | Wynik |
|---|---|---|---|
| dowody kvm-gpu-f1 | `b6e3530c0f4f148b10cd13a17dcb7640348ae2c2a52bbfe1213deaa851b2b4bf` | 112 | 112/112 zgodne |
| wykonanie kvm-gpu-f1 (`procedura/inwentarz.json`) | `2c5696298d7a21a9f7f000498412f1f7547526a12709fe99444f78e14a25de51` | 2041 | 2040 zgodnych na dysku; 1 (`procedura_gpu_g4_native_6s5a.py`) zmieniony w tym etapie, zgodny z blobem `7b3735a` (`ac6571cb…`) |
| finalizacja G4 | `6b5fb7044957f28ddd86c4c7728b42eba82d43d127b6cbce6a46fa33d85071f1` | 1538 | 1538/1538 |
| G4-PREP | `1e012da75463e877d9e66fe01028084093115a375d344cd7d83d3e280bba41fd` | 400 | 400/400 |
| G4-ADAPTER | `27e8baee800728c160b3b2ee5276727d858176d08cc9db5fbcc8e75234d02ec7` | 14593 | 14593/14593 |
| G4-NATIVE-PREP | `bf09c2b65c6f99c3af35a000706eb6731f58c779c95f145d4024b21683018241` | 20386 | 20384 zgodnych; 2 zmienione w tym etapie (procedura i `test_6s5a_gpu_g4_native_prep.py`), zgodne z blobami `7b3735a` |

Wszystkie pliki inwentarzy są bajtowo identyczne z zatwierdzonymi skrótami.

Decyzja kvm-gpu-f1 (`wyniki/decyzja.json` `dd9debf3…`, identyczna z surową) jest bez zmian: NIEKOMPLETNE, kod 2, natywna false. Ponownej oceny nie wykonano: procedura wymaga HEAD = `narzedzia_commit` kontraktu (`7b3735a`), a przestrzeń ma już wyniki.

Dokumenty bez zmian:
- `ZATWIERDZENIE-KONTRAKTU.json` `5929e679…`;
- `ZGODA-WLASCICIELA.json` `25616b7d…`;
- `kontrakt.json` `3aa76b9e…`;
- `host.json` `f6e957c3…`;
- `ZUZYTA.json` `f1257833…`;
- raport G4 `c13e11b7…`.

## 7. Przyszła sesja kvm-gpu-f1-r2 (wymagania, bez tworzenia)

1. Commit tego etapu wykonany przez właściciela.
2. Nowa przestrzeń wykonania (np. `.brb-build/kvm-gpu-f1-r2/`). Przestrzeń `kvm-gpu-f1` pozostaje nienaruszona i zużyta.
3. Nowy identyfikator sesji (`SID`), nowy kontrakt związany z nowym commitem narzędzi i nowym manifestem narzędzi (procedura ma nowy skrót), nowy manifest hosta oraz nowy, w pełni zweryfikowany inwentarz wykonania.
4. Bez zmian: polityka G4 i adapter, profil virtio-vga, ISO G4, limity, scenariusz.
5. Kontrakt i inwentarz zatwierdzone osobnym dokumentem właściciela, a wykonanie osobną zgodą. Ten etap nie tworzy żadnego z nich.
6. Wymagany zapis `proces-diagnoza.json` przed decyzją. W razie ponownej blokady diagnoza wskaże warunek, stan procesu i surowe odczyty.
7. Przed autoryzacją: preflight `sprawdz` nowej przestrzeni, kontrola historii (nowa, bo `historia.py` finalizacji wymaga HEAD `7b3735a`) i próba nadzoru.

Obecny kod procedury ma stałe `SID = kvm-gpu-f1` i przestrzeń `.brb-build/kvm-gpu-f1`. Sesja r2 wymaga więc osobnej, zatwierdzonej zmiany parametrów sesji w etapie finalizacji. Ten etap jej nie wprowadza.

## 8. Ograniczenia

- Przyczyna historycznej blokady pozostaje **NIEZNANA**. Testy na pomocnikach dowodzą poprawności diagnostyki, a nie zachowania rzeczywistego procesu QEMU.
- Nie badano, czy rzeczywisty QEMU 10.2.1 zmienia swój `cmdline` lub inne atrybuty. Wymagałoby to uruchomienia QEMU.
- Nowe wymaganie „bezpośredni potomek runnera” jest spełnione przez obecny sposób startu (`subprocess.Popen` w runnerze), ale nie zostało potwierdzone natywnie.
- Przypadek ponownego użycia PID jest modelowany procesem nadrzędnym. Rzeczywistego wyścigu PID nie odtworzono.

## 9. Proponowany commit

Pięć plików:

| SHA-256 | Plik | Rodzaj |
|---|---|---|
| `0cef81ac8c4c10c88c97a14c5db82518160b67c35c9a21309c8fe16b91ea69d2` | `narzedzia/brb/procedura_gpu_g4_native_6s5a.py` | zmieniony (było `ac6571cb…`) |
| `95fa0c1d8f9906f82b9ddfd7927e3332c449bc0372a80dff46120726a03c23d0` | `testy/test_6s5a_gpu_g4_native_prep.py` | zmieniony (było `4dbb740f…`) |
| `53ccf070e3396fa99e1edcb9543539f2c7fe9e74ead80b8ab2ea9568b0ac2403` | `testy/test_6s5a_gpu_g4_process_r.py` | nowy |
| `5a8e51184c2f4ae141908dbab9374a249076952fe11ae34cc64cb659e597ef67` | `narzedzia/brb/mutanty_gpu_g4_process_6s5a.py` | nowy |
| (podany w przekazaniu) | `docs/brb/faza-6-s-5a-gpu-g4-process-r.md` | nowy, ten raport |

Skróty trzech pierwszych plików i skryptu mutantów są identyczne z tymi zapisanymi w `.brb-build/g4pr/m1/wynik.json` (`zrodla`). Kampania i testy końcowe objęły więc dokładnie te pliki.

Dowody znajdują się w `.brb-build/6s5a-gpu-g4-process-r/` i `.brb-build/g4pr/`. Inwentarz dowodów to `.brb-build/6s5a-gpu-g4-process-r/inwentarz-gpu-g4-process-r.sha256`; jego SHA-256 jest podany w przekazaniu.

## 10. Status

**READY FOR COMMIT GPU-G4-PROCESS-R**

Potwierdzone wady W-P1 do W-P4 zostały poprawione: osobne stany warunków, zapis diagnozy przed decyzją, rekord procesu tylko po pełnej zgodności i pokrycie testami rzeczywistej implementacji. Przyczyna historycznej blokady kvm-gpu-f1 pozostaje **NIEZNANA**. Etap tego nie zmienia i nie twierdzi, że ją usunął.

QEMU launches 0. KVM sessions 0. TCG sessions 0. Native acceptance NOT PERFORMED. Future native execution authorization NOT GRANTED. Production changes NONE. Artifact rebuilds NONE. Fazy 6-S.5a i ZT-12 otwarte. f2–f4 niewykonane. 6-S.5b nierozpoczęta. Oczekiwanie na decyzję właściciela.
