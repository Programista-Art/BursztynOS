# Faza 6-S.5a-GPU-G4-SESSION-R2-PREP: przygotowanie sesji kvm-gpu-f1-r2 (offline)

Data: 2026-12-22. Etap wyłącznie offline. Sesja kvm-gpu-f1-r2 to nowa próba tego samego scenariusza diagnostycznego G4, a nie scenariusz f2. Nie została wykonana.

## 1. Stan bazowy

- Gałąź `feature/bootloader`, HEAD = origin = `1251e0265f817bfabef106a01ce77b89034ee9a9` (GPU-G4-PROCESS-R), rodzic `2c4fa16`, czyste drzewo.
- Commit zawiera dokładnie pięć zatwierdzonych plików. Skróty blobów i plików na dysku są zgodne: `0cef81ac…`, `95fa0c1d…`, `53ccf070…`, `5a8e5118…`, `a384562b…`.
- Inwentarz PROCESS-R: 16644 wpisy, SHA-256 `3ca6328b26da8df6ab983774d7ffe966c491f6f4c6a9ff86646199facfa8981e`, zgodny.
- kvm-gpu-f1: NIEKOMPLETNE, kod 2, zgoda trwale zużyta. Przyczyna historycznego odrzucenia procesu pozostaje **NIEZNANA**.

## 2. Ustalenie: fałszywa odmowa po zimnym starcie (W-S1)

Przegląd wymagań rodzica i czasu startu względem uruchamiacza nie wykazał niezgodności (§4). Wykazał natomiast wadę odczytu `cmdline`, obecną zarówno w kodzie z sesji kvm-gpu-f1, jak i w zatwierdzonym PROCESS-R.

- `subprocess.Popen` wraca, gdy `exec` zamknie potok błędu. Jądro ustawia wiersz poleceń nowego obrazu nieco później. W tym oknie `/proc/PID/exe` jest już poprawne, a `/proc/PID/cmdline` ma 0 bajtów.
- Okno wydłuża się, gdy stron programu nie ma w pamięci podręcznej. Procedura liczy skrót pliku QEMU z `POSIX_FADV_DONTNEED` przed startem, więc sama sprzyja zimnemu startowi.
- Pomiar w rzeczywistej architekturze uruchamiacza, na pomocniku: po zimnym starcie ocena z PROCESS-R odrzuciła **40/40** poprawnych procesów (`cmdline=BRAK-DOWODU`), po gorącym 0/40.

Bez poprawki sesja r2 mogłaby zużyć zgodę i zostać odrzucona mimo poprawnego procesu.

To wykazany mechanizm, a nie ustalona przyczyna zdarzenia historycznego. Sesja kvm-gpu-f1 nie zapisała odczytów, więc nie można tego potwierdzić.

## 3. Zmiany i uzasadnienie

`narzedzia/brb/procedura_gpu_g4_native_6s5a.py`:
- `SID = 'kvm-gpu-f1-r2'` jest jedyną wykonywalną sesją, a przestrzeń to `.brb-build/kvm-gpu-f1-r2`. Wcześniej SID pochodził ze stałej historycznej polityki.
- Punkt wejścia wymaga jawnej sesji: `kvm-gpu-f1-r2 sprawdz|uruchom|akceptuj`. `kvm-gpu-f1` jest odrzucana jako zużyta, każda inna nazwa i jej brak również (kod 3). Dotyczy to też trybów wewnętrznych. Nie ma dowolnego wyboru sesji; kolejna sesja wymaga zmiany kodu.
- Projekt sesji jest przypięty skrótem. Dodatkowo musi być równy zatwierdzonemu projektowi bazowemu poza polami `sesja`, `baza_commit` i `projekt_bazowy`.
- Wymaganą bazą w historii git jest `1251e02`.
- `sesja_predykatow`: pliki zatwierdzonej polityki G4 są bajtowo niezmienione i porównują dowody ze stałą `F.SESJA`. Na czas oceny stała wskazuje SID, a potem jest przywracana. Obserwacje, stos i migawki innej sesji są więc odrzucane.
- `czekaj_na_exec` i `diagnoza_po_exec` (naprawa W-S1): ograniczone do 5 s czekanie na niepusty wiersz poleceń, a potem jedna pełna ocena niezmienioną funkcją `tozsamosc_procesu`. Samo oczekiwanie niczego nie zatwierdza. Zapis `oczekiwanie_exec` trafia do `proces-diagnoza.json`, a akceptacja wymaga w nim stanu GOTOWY. Format diagnozy: `bursztyn-diagnoza-procesu-g4-2`.

`narzedzia/brb/sesja_gpu_g4_native_6s5a.py`: sesja jest jawnym, wymaganym parametrem pętli. Wcześniej obserwacje dostawały stałą `kvm-gpu-f1`.

`testy/test_6s5a_gpu_g4_native_prep.py`: jawna sesja w wywołaniach, 11 nowych testów rozdzielenia sesji, rozszerzony test rzeczywistego punktu wejścia. Nowe pliki: `testy/test_6s5a_gpu_g4_session_r2.py` i `narzedzia/brb/mutanty_gpu_g4_session_r2_6s5a.py`.

Bez zmian: polityka G4, adapter, wymagania akceptacji, scenariusz, artefakty, limity, profil virtio-vga, uruchamiacz i źródła produkcyjne.

## 4. Weryfikacja procesu w architekturze uruchamiacza

Próba `nadzor-1` użyła polecenia uruchamiacza sesji (2816M / 3G / swap 256M / CPU 300% / 400 s / timeout 420) z innym id, katalogiem i runnerem próby. W scope działały rzeczywiste `Host.ochrona`, `Host.nadzor_zywy`, `Host.start_qemu` i `Host.diagnoza_procesu`. Startowała wyłącznie kopia interpretera Pythona.

| Ocena (po 40 startów) | Zimny start | Gorący start |
|---|---|---|
| `tozsamosc_procesu` bez oczekiwania (PROCESS-R) | 40/40 BRAK-DOWODU (`cmdline`) | 40/40 ZGODNY |
| `diagnoza_po_exec` | 40/40 ZGODNY, najdłuższe oczekiwanie 1,4 ms | 40/40 ZGODNY |
| `Host.diagnoza_procesu` (oczekuje QEMU) | 40/40 NIEZGODNY wyłącznie `exe` | 40/40 NIEZGODNY wyłącznie `exe` |

- **Rodzic:** uruchamiacz startuje bramkę w scope, bramka runnera, a runner bezpośrednio QEMU. PPid potomka = PID runnera, także przy działającym wątku pobocznym.
- **Czas startu:** potomek startuje nie wcześniej niż runner, a `exec` nie zmienia czasu startu. Warunek „nie wcześniej” obejmuje start w tym samym takcie zegara.
- **Grupa zasobów:** potomek dziedziczy scope `brb-obc-*` runnera.

Ograniczenia:
- Nie badano rzeczywistego procesu QEMU. Zgodność jego `cmdline` i czasu `exec` potwierdzi dopiero autoryzowana sesja.
- Przekroczenie 5 s oczekiwania daje odmowę. Zmierzony czas pomocnika (do 1,4 ms) nie jest gwarancją dla większego pliku QEMU.
- Diagnoza opisuje chwilę po starcie. Późniejszą tożsamość wiąże PID gniazda QMP, jak dotychczas.
- Przyczyna historyczna pozostaje **NIEZNANA**.

## 5. Izolacja sesji

| Próba | Wynik |
|---|---|
| `kvm-gpu-f1` (sprawdz, uruchom, akceptuj) na rzeczywistym punkcie wejścia | kod 3, przestrzeń historyczna bez zmian (skróty, tryby, czasy) |
| brak sesji, `kvm-gpu-f2`, `kvm-gpu-f1-r3`, `../kvm-gpu-f1` | kod 3 |
| `kvm-gpu-f1-r2` bez finalizacji | kod 3, przestrzeń nie powstaje |
| komplet dokumentów r2 bez zgody właściciela | `uruchom` kod 3, bez zużycia i katalogu sesji |
| zgoda, zatwierdzenie, kontrakt lub inwentarz kvm-gpu-f1 (także kopie rzeczywistych dokumentów) w przestrzeni r2 | kod 3 |
| projekt podstawiony jako kontrakt | kod 3 |
| istniejące `sesja`, `obciazenia` lub `wyniki` | kod 3, zawartość nienaruszona |
| zużycie oznaczone kvm-gpu-f1 | akceptacja zablokowana, kod 3 |
| nagłówek, obserwacja, stos lub całe dossier oznaczone kvm-gpu-f1 | ODRZUCONE |
| brak diagnozy lub zapisu exec / zapis sprzeczny | NIEKOMPLETNE / ODRZUCONE |

Próby z dokumentami wykonano w przestrzeniach testowych. Żaden test nie dał AKCEPTACJI-NATYWNEJ.

## 6. Testy i mutacje

Wszystkie przebiegi z tabeli wykonano kolejno przez uruchamiacz (768M / 1G / swap 0), strażnik OK, 0 alarmów. Pułapka QEMU w PATH nie zarejestrowała wywołań.

| Przebieg | Wynik |
|---|---|
| `g4r2-session-1` (nowe testy) | 11/11 |
| `g4r2-native-prep-1` (32 dotychczasowe i 11 nowych) | 43/43 |
| `g4r2-process-r-1` (plik testów bez zmian) | 18/18 |
| `g4r2-reg-g4-prep-1` | 17/17 |
| `g4r2-reg-g4-adapter-1` | 36/36 |
| `g4r2-mutanty-session-1` (nowe S1–S16) | 16/16 wykryte |
| `g4r2-mutanty-process-1` (P1–P12) | 12/12 wykryte |
| `g4r2-mutanty-hist-1` | 18/18 zgodne |

Przebiegi zastąpione, zachowane z opisem: `g4r2-session-proba-1` i `g4r2-prep-proba-1` (próby, wynik OK) oraz `g4r2-mut-proba-1` (15/16). W tej ostatniej mutant S9 przeżył, bo test nie obejmował dossier w całości oznaczonego jako kvm-gpu-f1. Test wzmocniono i kampanię powtórzono w całości.

## 7. Dowody historyczne

Przebieg `g4r2-historia-1`, tylko odczyt. Pliki źródłowe zmienione w tym etapie porównano z blobami zatwierdzonych commitów.

| Inwentarz | SHA-256 pliku | Wpisy | Wynik |
|---|---|---|---|
| PROCESS-R | `3ca6328b…` | 16644 | 16642 na dysku, 2 zgodne z `1251e02` |
| dowody kvm-gpu-f1 | `b6e3530c…` | 112 | 112 |
| wykonanie kvm-gpu-f1 | `2c569629…` | 2041 | 2039 na dysku, 2 zgodne z `7b3735a` |
| finalizacja G4 | `6b5fb704…` | 1538 | 1538 |
| G4-PREP | `1e012da7…` | 400 | 400 |
| G4-ADAPTER | `27e8baee…` | 14593 | 14593 |
| G4-NATIVE-PREP | `bf09c2b6…` | 20386 | 20383 na dysku, 3 zgodne z `7b3735a` |
| kvm-gpu-2, dowody końcowe | `ac15e953…` | 301 | 301 |

Decyzje bez zmian: kvm-gpu-f1 NIEKOMPLETNE (`dd9debf3…`), kvm-gpu-2 AKCEPTACJA-NATYWNA (`f02c5452…`). `ZUZYTA.json` (`f1257833…`), zgoda (`25616b7d…`) i zatwierdzenie (`5929e679…`) kvm-gpu-f1 bez zmian.

## 8. Projekt kontraktu kvm-gpu-f1-r2

| Element | Tożsamość |
|---|---|
| `.brb-build/6s5a-gpu-g4-session-r2-prep/projekt/kontrakt-kvm-gpu-f1-r2.PROJEKT.json` | SHA-256 pliku `96be3580ed019cdfe223700adfea3e33056c162cfa1b38a72a0c57fb414b01d0` |
| ten sam projekt, postać kanoniczna | `2802413b94ec3d3d672750e54ed3be9dcb739bc322f6a2618eb20ec120c2c562` |
| projekt bazowy ADAPTER-R2 | `a17c1e19777fee56c4f169b51d5e14ea54bc19a58b9f2a5f3a1f1585e72cd741` |
| `.brb-build/6s5a-gpu-g4-session-r2-prep/projekt/manifest-narzedzi-PROJEKT.json` (33 pliki) | `f31ef6fbc0f57dd455f4bd0aceba67b47d6780f266dc970c4353e77b2a9a3b58` |
| ISO G4 | `9ccdb61562d4b4c68e1819a7c94d73e4b713883453e609b6311ed7176c79488b` |
| polityka G4 | `3f6946bd866be5a3aaac69ec417144b15a8196c1a9469fd2875b4017a6e0b7bd` |

Projekt zachowuje artefakt G4, trzy obserwacje (G4-przed, G4-odmowa, G4-po), politykę, limity, budżety 300/400/420 s, zero ponowień i profil virtio-vga. Osobna akceptacja offline (`akceptuj`) pozostaje obowiązkowa. Manifest różni się od wykonanego w kvm-gpu-f1 tylko procedurą i pętlą sesji.

Projekt jest niewykonywalny: status PROJEKT, wykonanie ZABLOKOWANE, commit narzędzi i autoryzacja puste, a przestrzeń r2 nie istnieje. Przed wykonaniem potrzebne są kolejno:
1. commit narzędzi przez właściciela;
2. osobny etap finalizacji: aktualny manifest hosta, kontrakt końcowy związany z commitem i dokładny inwentarz w nowej przestrzeni;
3. zatwierdzenie kontraktu i inwentarza przez właściciela;
4. osobna zgoda właściciela na jedną sesję.

Katalog `.brb-build/6s5a-gpu-g4-session-r2-prep/projekt/` jest wejściem procedury i nie może zostać usunięty ani zmieniony.

## 9. Proponowany commit (6 plików)

| SHA-256 | Plik | Rodzaj |
|---|---|---|
| `6a82ab02ac0ac39c17f42fbc47fa317d3c19855311afc48780164d1b7c9ff625` | `narzedzia/brb/procedura_gpu_g4_native_6s5a.py` | zmieniony |
| `f483f07c184a1d511849fafbdb30a7565c2d8192a9f56f790116a0dd76492847` | `narzedzia/brb/sesja_gpu_g4_native_6s5a.py` | zmieniony |
| `04a3e6098f963301d8b7769296f44fadd655f452164cae191f734c6776ebef84` | `narzedzia/brb/mutanty_gpu_g4_session_r2_6s5a.py` | nowy |
| `37c1601c17f2b0d18e351c4fdeb581a0332d105caf5a7d8b3fe63f24f65c0f2f` | `testy/test_6s5a_gpu_g4_native_prep.py` | zmieniony |
| `e87f3d326681f27e66bd65868c68c8a8901df6aea16dcd8518d550a7d32a1de3` | `testy/test_6s5a_gpu_g4_session_r2.py` | nowy |
| (podany w przekazaniu) | `docs/brb/faza-6-s-5a-gpu-g4-session-r2-prep.md` | nowy, ten raport |

Dowody: `.brb-build/6s5a-gpu-g4-session-r2-prep/` i `.brb-build/g4r2/`. Inwentarz: `.brb-build/6s5a-gpu-g4-session-r2-prep/inwentarz-gpu-g4-session-r2-prep.sha256`; jego SHA-256 jest podany w przekazaniu.

## 10. Status

**READY FOR COMMIT GPU-G4-SESSION-R2-PREP**

QEMU launches 0
KVM sessions 0
TCG sessions 0
Native acceptance NOT PERFORMED
Future native execution authorization NOT GRANTED

Fazy 6-S.5a i ZT-12 pozostają otwarte. f2, f3 i f4 niewykonane. 6-S.5b nierozpoczęta. Oczekiwanie na decyzję właściciela.
