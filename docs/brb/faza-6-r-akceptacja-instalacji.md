# Faza 6-R — dokończenie akceptacji instalacji i diagnostyka środowiska hosta

Status: **ZAKOŃCZONA — Faza 6 pozostaje PARTIAL.** Instalacja z ISO Fazy 6 jest **BLOCKED**. Środowisko hosta jest
udowodnienie niestabilne: zamrożenia całej maszyny wirtualnej Linux występują pod każdym trwałym obciążeniem CPU, także
bez QEMU. Gałąź `feature/bootloader`, baza `237cf72` (Fazy 5 i 6 zatwierdzone przez właściciela). Bez commitów.
Jądro produkcyjne, BRB i ISO Fazy 6 są bez zmian. Faza 7 **nierozpoczęta**.

Skala statusów: PASS / PARTIAL / FAIL / BLOCKED / NOT RUN / UNKNOWN.

## Podsumowanie

| Część | Zakres | Stan |
|---|---|---|
| 1 | Linia bazowa, ochrona artefaktów | PASS |
| 2 | Diagnostyka zamrożeń hosta | PASS (przyczyna: warstwa hosta poniżej VM Linux) |
| 3 | Kontrolowany test środowiska | **NIESTABILNE** |
| 4 | Semantyka limitu VIRTIO-BLK | PASS (brak defektu bezpieczeństwa; słabość odporności udokumentowana, propozycja osobna) |
| 5 | Instalacja z ISO Fazy 6 (virtio-scsi + virtio-blk) | **BLOCKED** (1 próba kontrolowana, przerwana zgodnie z regułą) |
| 6 | Konfiguracja kontrolna (GRUB / inny kontroler) | NOT RUN (środowisko niestabilne — porównanie bez wartości) |
| 7 | Rozruch zainstalowanego systemu, trwałość plików, drugi restart | NOT RUN (brak instalacji COMPLETE) |
| 7 | Dysk kontrolny | PASS (niezmieniony) |
| 8 | BUR v1 natywnie (izolowany obraz diagnostyczny) | **PASS** |
| 9 | Opcjonalny moduł muzyki (izolowane warianty ISO) | **PARTIAL**: pakiet 96 MB → odmowa rozruchu (limit BRB 64 MiB, FAIL); pakiet 8,4 MB → PASS; Grajek GUI NOT RUN |
| 10 | Luki raportowania (odtwarzalność, cykl 12, K15, P8b) | odtwarzalność PASS; cykl 12 udokumentowany; **K15: luka potwierdzona** (propozycja osobnej poprawki); P8b: P8b równoważny, nowy P8c wykryty |
| 11 | Kryteria PASS Fazy 6 | niespełnione → **PARTIAL** |

## 1. Linia bazowa

- Drzewo robocze czyste na starcie (`237cf72`). Artefakty bez zmian (sprawdzone sha256 przed pracą i na końcu):

| Artefakt | Rozmiar | SHA-256 |
|---|---|---|
| `.brb-build/6/BursztynOS-BRB-eksperymentalny.iso` | 41 674 752 B | `0079343185b40c7eb6f963350df342f5916441f03faed20ac39eacc8f59c2270` |
| BRB Fazy 6 `.brb-build/uefi/brb-x64.efi` (+ kopia r/o `.brb-build/6/pliki/`) | 173 056 B | `b91f40441b3316c164596b6356d676fc5263d3940e1b1e8178fccb5960aeb62c` |
| Jądro 4C-S2 `.brb-build/4c-s2/jadro-v1/system_operacyjny.stripped` | 9 379 472 B | `75668e080b40f4a435529800273ad4aeeb4a2548f60ef552c792a5f06681afb9` |

- GCC/G++ 13.3.0 (Ubuntu 13.3.0-6ubuntu2~24.04.1). Nowe wyniki wyłącznie w `.brb-build/6r/`.

## 2. Diagnostyka zamrożeń hosta (tylko odczyt)

**Obserwowalne warstwy.** Widoczna jest tylko VM Linux Mint (jądro 7.0.0-42, 4 vCPU, 17 GiB RAM, swap 2 GiB, użyty
0 B). Hipernadzorca to VirtualBox 7.0 (Guest Additions 7.0.16) z interfejsem paravirt KVM („Hypervisor detected: KVM”,
clocksource `tsc`). `/dev/kvm` nie istnieje, więc QEMU pracuje w trybie TCG. Fizyczny host Windows i sam VirtualBox
**nie są obserwowalne** z tego miejsca: `VBoxControl guestproperty` odmawia („Could not contact the host system”). Nie
twierdzę niczego o stanie hosta Windows.

**Dziennik jądra Linux (`journalctl -k`, 3 ostatnie uruchomienia):**
- `watchdog: BUG: soft lockup` na **wszystkich** CPU naraz, także w `swapper/N` (wątek bezczynności), trwające 23–277 s.
  Przykłady: 2026-12-02 11:32:49 (253 s), 13:10:50 (277 s), 06:25:36 (57 s na 3 CPU, w tym `qemu-system-x86`).
- `rcu_preempt self-detected stall`, `rcu_preempt kthread starved for 297539 jiffies`, wraz z zabiciem przez watchdog
  usług `systemd-journald/udevd/logind/resolved` (13:10:50).
- `clocksource: Long readout interval, skipping watchdog check` z interwałami 1,1 s; 1,7 s; 1,9 s; 2,5 s; 3,5 s;
  99,5 s; 261,8 s; 267,6 s.
- Wątek bezczynności „zablokowany” przez setki sekund oznacza, że vCPU **nie były uruchamiane** przez warstwę poniżej
  jądra Linux. Jest to cecha zamrożenia całej VM, a nie przeciążenia wewnątrz Linuksa.

**Zasoby w spoczynku:** PSI pamięci i I/O ≈ 0, PSI CPU `some` ≈ 1%. `steal` w `/proc/stat` = 0 (VirtualBox go nie
raportuje — brak tej metryki to nie dowód braku podkradania). Dysk: 9,9 GB wolne (79%). Brak aktywnych aktualizacji:
`unattended-upgrades` nieaktywne, `mintupdate` nieaktywne, `apt-daily.timer` aktywny jako zegar, `fwupd` działa
(bez obciążenia). Brak `scaling_governor` (VM nie udostępnia cpufreq).

**Procesy tła agenta:** trzy osierocone procesy `ugrep` z moich wcześniejszych monitorów (≈1% CPU każdy). Próba ich
zatrzymania została odrzucona przez politykę uprawnień, więc pozostały. Udział: ok. 3% jednego vCPU.

**Opóźniony proces czy zamrożenie VM.** Nowy monitor `narzedzia/brb/monitor_hosta6r.py` przypina po jednym wątku pulsu
do każdego vCPU (co 0,1 s) i grupuje przerwy w oknie 0,5 s. Wynik „CALA-VM” oznacza, że wszystkie vCPU przestały
działać jednocześnie. W Fazie 6 dwa niezależne procesy pulsu (`puls-6.log`, `puls-7.log`) zarejestrowały przerwę 5,0 s
i 5,1 s w tej samej milisekundzie (`realtime=1796196175.67x`).

## 3. Kontrolowany test środowiska (`.brb-build/6r/monitor-*.log`)

| Pomiar | Obciążenie | Czas | Zdarzenia CALA-VM | Najdłuższa przerwa |
|---|---|---|---|---|
| A0 spoczynek | brak (bez QEMU, kompilacji, fuzzingu) | 600 s | **0** | 0 s; dysk śr. 4,2 ms odczyt / 4,4 ms zapis |
| r1 instalacja | 1 QEMU (TCG) | ok. 160 s do błędu | **4** (1,1 s; 1,6 s; 3,3 s; 5,1 s) | 5,126 s |
| A obciążenie CPU | 3 wątki `while True` w Pythonie, **bez QEMU** | 300 s | **4** (45,2 s; 56,4 s; 9,3 s; 287,5 s) + 1 częściowe (1,5 s) | 287,5 s |

W pomiarze A jądro Linux zgłosiło niezależnie `soft lockup - CPU#0..3 stuck for 53s` i `267s` dla wątków `python3` i
`swapper`. **Wniosek:** każde trwałe obciążenie CPU w VM Linux wywołuje zamrożenia całej VM, od 1 s do prawie 5 min.
Zjawisko nie zależy od QEMU ani od Bursztyn OS. Środowisko sklasyfikowano jako **NIESTABILNE**. Zgodnie z Częścią 3 nie
uruchamiałem kolejnych drogich prób instalacji ani konfiguracji kontrolnych. Pomiar „QEMU bez zapisu na dysk” okazał
się zbędny, bo pomiar A rozstrzyga sprawę.

### Instrukcje dla właściciela (host Windows / VirtualBox — poza moim zasięgiem)

1. Na hoście Windows: `bcdedit /enum {current}`. Sprawdzić `hypervisorlaunchtype`, a w `msinfo32` pozycję
   „Zabezpieczenia oparte na wirtualizacji”. Jeśli Hyper-V/VBS/WSL2 jest aktywne, VirtualBox działa w trybie NEM
   (na hipernadzorcy Microsoftu). W `VBox.log` maszyny widać wtedy `NEM:` / `HM: HMR3Init: Attempting fall back to NEM`.
   Ten tryb jest znanym źródłem długich zatrzymań vCPU. Decyzja o wyłączeniu VBS/Hyper-V należy do właściciela.
2. `VBox.log` maszyny (Menedżer VirtualBox → Pokaż log) z okresu 2026-12-02 15:25–15:34 CET: szukać `TM: Giving up
   catch-up`, `VMEmt`, `HM`/`NEM`, `Paused`, ostrzeżeń o pamięci.
3. Menedżer zadań i Monitor zasobów Windows podczas obciążenia VM: obciążenie CPU hosta, RAM (stronicowanie pamięci
   gościa?), dysk z plikiem `.vdi`. Sprawdzić też plan zasilania (Zrównoważony/Oszczędzanie → Wysoka wydajność) i
   temperatury/dławienie CPU.
4. Ustawienia VM: liczba vCPU (4) vs rdzenie fizyczne (nie przydzielać wszystkich), „Limit wykonywania” = 100%,
   paravirt = KVM, pamięć gościa 17 GiB vs RAM hosta (brak przewymiarowania).
5. Test powtórny: `python3 narzedzia/brb/monitor_hosta6r.py wynik.log 300 1.0` równolegle z
   `for i in 1 2 3; do timeout 295 python3 -c "while True: pass" & done`. Środowisko jest stabilne, gdy
   `# koniec ... cala_vm=0 maks<1.0s`.
6. Następnie dokładnie ten sam test akceptacji: `python3 narzedzia/brb/instalacja_brb6r.py
   .brb-build/6/BursztynOS-BRB-eksperymentalny.iso --przebieg r2` (nowa nazwa = nowy dysk). Alternatywnie na
   natywnym Linuksie z KVM lub na sprzęcie fizycznym.

## 4. Semantyka limitu VIRTIO-BLK (`sterowniki/virtio/virtio_blk.cpp`, bez zmian)

| Pytanie | Ustalenie |
|---|---|
| Zegar limitu | `blk_monotonic_ns()` = `czas_monotoniczny_ns()` z licznika HPET; bez HPET zwraca 0 i działa tylko strażnik iteracji `VIRTIO_BLK_MAX_SPINS_GUARD` = 50 mln. Limit `VIRTIO_BLK_DEFAULT_TIMEOUT_MS` = 5000. |
| Czy zegar biegnie w czasie pauzy hosta | **Tak.** HPET w QEMU TCG wynika z zegara wirtualnego QEMU, a ten z `CLOCK_MONOTONIC` VM Linux. TSC VM również biegnie przez zamrożenie (`Long readout interval: cs_nsec 267 s`). Dowód z r1: zamrożenie 5,126 s → `elapsed_ms=5055`. W tym czasie nie działał ani vCPU gościa, ani emulacja urządzenia. |
| Sprawdzenie zakończenia przed timeoutem | Tak. Pętla sprawdza `request_done`/`virtqueue_has_used` przed odczytem zegara w każdej iteracji. Po wyjściu z pętli jest jeszcze jedna końcowa kontrola `virtqueue_has_used`. W trybie MSI-X dochodzi dodatkowa pętla do 100 000 prób bez terminu. |
| Zakończenie po timeoucie | Możliwe w zasadzie (QEMU przetwarza żądanie po wznowieniu). Sterownik nie interpretuje go, tylko natychmiast resetuje urządzenie (`device_status = 0`) i czeka na potwierdzenie `status == 0` (≤ 100 ms + strażnik). Reset VirtIO w QEMU synchronicznie opróżnia żądania w toku, więc po potwierdzeniu urządzenie nie ma dostępu DMA. |
| Ważność buforów i deskryptorów | Bufory DMA należą do sterownika (`ctrl`, bufor pośredni `data`), a nie do wywołującego. Są zwalniane wyłącznie po **potwierdzonym** resecie, po wyzerowaniu. Brak potwierdzenia → **kwarantanna DMA**: bufory nie wracają do puli, urządzenie `FAILED`. |
| Przestarzały DMA / use-after-free | Nie znalazłem ścieżki. Bufor wywołującego jest kopiowany dopiero po poprawnym zakończeniu (walidacja id deskryptora, cookie, `used.len`, statusu). Przy błędzie odczytu bufor wywołującego jest zerowany. |
| Stan instalacji po błędzie | Fail-closed, bez automatycznego ponawiania. Urządzenie zostaje wyłączone do końca sesji (`initialized=false`), instalator raportuje etap i blok (`[INSTALL DIAG] … persistent=0`) i kończy. Dysk docelowy pozostaje częściowo zapisany (w r1: tylko GPT). Jest jednorazowy, a ponowna instalacja zaczyna od GPT. Zapis niejednoznaczny nie jest ponawiany. |

**Wniosek:** brak defektu bezpieczeństwa pamięci ani DMA. **Słabość odporności (nie defekt bezpieczeństwa):** termin
liczony jest czasem ściennym, w który wlicza się czas, gdy gość w ogóle nie był wykonywany. Po wznowieniu wątek vCPU
QEMU może odczytać upłynięty termin, zanim pętla główna QEMU obsłuży żądanie. W r1 TIMEOUT padł 86 ms po końcu
zamrożenia. **Propozycja osobnej, wąskiej poprawki (wymaga zgody, niezaimplementowana):** wykrywanie skoku zegara
między kolejnymi odczytami w pętli oczekiwania (np. różnica > 1 s przy iteracji trwającej mikrosekundy) i
niezaliczanie tego odcinka do limitu, z twardym górnym ograniczeniem liczby takich wyłączeń. Bez zmiany 5000 ms, bez
wyłączania limitu, bez ponawiania zapisów. Na sprzęcie fizycznym bez pauz hipernadzorcy zachowanie pozostaje
identyczne.

## 5. Instalacja z ISO Fazy 6 — **BLOCKED**

Nakładka `narzedzia/brb/instalacja_brb6r.py` korzysta z `instalacja_brb6.py` i `qemu_install.py` bez ich zmiany.
Ustalenie: próby 4–7 z Fazy 6 używały **`ide-cd`** (domyślne w `qemu_install.Guest`), a nie virtio-scsi.
Nakładka 6-R podmienia wyłącznie urządzenie CD na `virtio-scsi-pci` + `scsi-cd` (konfiguracja referencyjna).
Zachowuje dysk docelowy i kontrolny `virtio-blk-pci,disable-legacy=on`, maszynę `pc,hpet=on`, 2 GiB i `-cpu max`.
Dodaje monitor hosta, znaczniki czasu hosta dla każdej linii COM1 i migawki `query-blockstats`.

**Przebieg r1** (`.brb-build/6r/instalacja/r1/`, ISO `0079343185b4…`, nowy rzadki dysk 4 GiB, nowy sentinel):
- BRB: wpis 2 „Instalator Bursztyn OS” (klawisz), R2 przesunięcie `0x7d160000`.
- **Brak zapisów przed potwierdzeniem:** dwie migawki `query-blockstats` (po wyborze dysku i po wpisaniu potwierdzenia)
  pokazały `wr_operations=0` dla `target`, `sentinel` i `media`. Odcisk dysku docelowego był niezmieniony. Jądro:
  `[INSTALL] Explicit final confirmation accepted. No disk sectors written before this point.`
- Postęp: `progress=0 stage=GPT` → `progress=10 stage=GPT` → `[VIRTIO-BLK] TIMEOUT op=read lba=25 sectors=1
  elapsed_ms=5055 limit_ms=5000 reason=deadline` → `GPT: zapis / FLUSH / odczyt kontrolny nie powiódł się`.
- Korelacja (zegar monotoniczny hosta): zamrożenie całej VM zakończone w 15116,634–15116,659 s (dt 5,056–5,126 s na
  vCPU 0–3). Linia TIMEOUT w COM1 pojawiła się w 15116,745 s, **86 ms po wznowieniu**.
- `[INSTALL] progress=100 stage=COMPLETE`: **nie osiągnięto**. Dysk kontrolny `88d4b8a9…`: **niezmieniony**.

Łącznie z Fazą 6 było 5 prób z błędem przy limicie 5 s, każda skorelowana z zamrożeniem ≥ 5 s. Zgodnie z regułą
przerwałem po jednej kontrolowanej próbie, gdy pomiar A wykazał niestabilność. Dowody zachowane w `.brb-build/6r/`.

## 6. Konfiguracja kontrolna — NOT RUN

Każde porównanie (GRUB vs BRB, IDE vs virtio-scsi) w środowisku z zamrożeniami do 287 s mierzyłoby zamrożenia hosta,
a nie różnicę konfiguracji. Uwaga do przyszłego porównania: ścieżka GRUB UEFI z S3 jest historycznie niebezpieczna
(nadpisuje ACPI NVS; jądro R1A odmawia `OBRAZ_NA_ACPI_NVS`). Bezpieczna kontrola GRUB to tylko T-R1A-UEFI (S3
wyłączone, obraz na pamięci typu 1) — wyłącznie jako konfiguracja testowa, nie obejście.

## 7. Rozruch zainstalowanego systemu — NOT RUN

Brak instalacji COMPLETE. Nakładka 6-R ma gotowe etapy, uruchamiane dopiero po COMPLETE:
- (a) S3 włączone: oczekiwana jawna odmowa `OBRAZ_NA_ACPI_NVS` — historyczny konflikt GRUB UEFI, **osobny bloker**:
  zainstalowany system nadal startuje przez GRUB;
- (b) i (c) bezpieczna konfiguracja T-R1A-UEFI (`PIIX4_PM.disable_s3=1`), dwa kolejne rozruchy, pulpit, GPT, tapeta,
  brak trybu instalatora;
- sentinel po każdym etapie.

Weryfikacja trwałości plików, klawiatury, myszy i aplikacji na dysku zainstalowanym: NOT RUN. Prawdopodobny bloker po
COMPLETE: (a) — zainstalowany system z GRUB UEFI na OVMF z S3 nie wystartuje bezpiecznie. To nie jest regresja BRB.

## 8. BUR v1 natywnie — **PASS** (`.brb-build/6r/burv1/`, obraz wyłącznie diagnostyczny)

- **Jądro diagnostyczne:** `narzedzia/brb/burv1_6r.py` najpierw linkuje **te same obiekty** co jądro zaakceptowane i
  sprawdza, że okrojony wynik = `75668e08…` (odtworzone dokładnie). Potem podmienia **tylko dwa bloby** aplikacji:
  - `menedzer_okien` → launcher v1;
  - `test` → dziecko v1.

  Źródło: `narzedzia/fixtures/bur_v1_natywny_6r.cpp`, format BUR v1 bez zmian (magia `BUR\0`, nagłówek
  z `bur_v1_launcher_prefix.inc`).
- **Artefakty:**
  - jądro `3d76fcf6ef96dde24275bce441d64851fbac533e3cca90bf2fa7b5935c697b65`;
  - ISO `burv1-diag.iso` `57bb034b292d717119d7a036e0b6f8e53c6de8113e21dcb78e1bae5346891bd6`, zbudowane builderem
    Fazy 6, poza ISO Fazy 6.
- **Konfiguracja uruchomienia:** BRB → ISO 9660 → virtio-scsi, q35 1 GiB, S3, profil produkcyjny.

| Wymaganie | Dowód | Stan |
|---|---|---|
| Ładowanie | launcher v1 (blob jądra) i dziecko v1 (z systemu plików, loader) startują | PASS |
| Wykonanie w Ring 3 | `[BURV1-6R] launcher v1 start CPL=3`, `dziecko v1 … CPL=3` (CS & 3) | PASS |
| Pieczętowanie ramek kodu | każde dziecko +78 ramek `zapieczetowane` (= segment tekstu 0x4E000) | PASS |
| Brak zapisywalnych aliasów | audyty tablic: launcher (3 przestrzenie) i dziecko (2 CR3, 4 przestrzenie): W+X nadzorca/użytkownik 0 B, alias kodu jądra 0 B, **alias kodu użytkownika 0 B**, alias RO jądra 0 B, konflikty 0; WP/NXE/SMEP/SMAP = 1 | PASS |
| Zapis do strony kodu z Ring 3 | `[USER FAULT] … vector=14 … bur=v1` — #PF, proces zakończony przez jądro | PASS |
| Zakończenie procesu | 9/9 cykli uruchom → `BWS_ZAKONCZ_PROCES` → zniknięcie z listy | PASS |
| Bezpieczny odzysk ramek | po każdym zniszczeniu (cykle 3–8 i po #PF) identycznie: `wolne_ramki=200133 tablice=433 zapieczetowane=158 kwarantanna=0`. 158 ramek = kod żywych procesów (158 × 4096 = 647 168 B = „kod użytkownika” z audytu globalnego). Wyciek na cykl: 0. | PASS |

Uwaga: licznik RAM z BWS 103 w launcherze wynosi 0, bo fikstura nie ma `PRAWO_ZARZADZANIE_PROCESAMI` (odmowa,
zachowanie poprawne). Odzysk wykazano z logów VMM jądra, a nie z tego licznika.

## 9. Opcjonalny moduł muzyki

Ogólny stan: **PARTIAL**. ISO Fazy 6 bez zmian (`MUZYKA_W_ISO=0`). Oba warianty budowane builderem Fazy 6 wyłącznie
w `.brb-build/6r/`. Prywatne nagrania z `dane/muzyka/` były tylko czytane; ISO nie są dystrybuowane.

| Wariant | Moduł | Wynik | Stan |
|---|---|---|---|
| A: pełny `MUZYKA_W_ISO=1` (`.brb-build/6r/muzyka/muzyka.iso`, `45d8db86…`, 137 721 856 B) | `/BOOT/MUZYKA.PAK` 96 046 907 B (2 WAV + 2 MP3), w `BRB.CFG` jako `opcjonalny` | `[BRB] 4B modul /BOOT/MUZYKA.PAK (opcjonalny): plik jadra przekracza limit 64 MiB` → `BRB-E804` → `BRB-E617` → **„Jadro nie zostalo uruchomione”** (zasoby wycofane) | **FAIL** |
| B: mały pakiet (`.brb-build/6r/fikstury-natywne/muzyka-mala/`, `d01a70be…`; 2 MP3, 8 356 268 B, tym samym budowniczym BZP3 `package_galeria.zbuduj`) | `/BOOT/MUZYKA.PAK` z ISO 9660 przez urządzenie nadrzędne | `4B modul muzyka.pak … 8356268`, `[MUZYKA] utwory zaimportowane: 2`, `[SYSTEM] Pulpit gotowy.` | **PASS** (ładowanie modułu i import) |

Dostęp z aplikacji Grajek (odtwarzanie przez GUI): **NOT RUN**.

**Ustalenia (wymagają decyzji, bez zmian w 6-R):**
1. **Rozbieżność pojemności.** BRB ogranicza pojedynczy plik/moduł do 64 MiB (`plik_jadra.cpp`, `moduly_rozruchu.h`)
   i sumę modułów do 128 MiB. Producent pakietu (`package_muzyka.py`: `MAKS_SUMA` 160 MiB) i jądro
   (`galeria_pak.h`: `MAKS_KONTENER` 200 MiB) dopuszczają więcej. Pakiet zgodny z polityką produkcyjną może więc nie
   dać się wczytać przez BRB.
2. **Polityka modułu opcjonalnego.** Brak pliku → pominięcie (PASS w Fazie 6). Plik **obecny, ale za duży** → odmowa
   całego rozruchu. Fail-closed chroni spójność, ale dla przekroczenia limitu modułu opcjonalnego rozsądniejsze
   byłoby jawne pominięcie z komunikatem.

   Propozycja osobnej, wąskiej poprawki (BRB, nie jądro): albo (a) builder/generator odrzuca na etapie budowy moduł
   przekraczający limit BRB, albo (b) BRB pomija opcjonalny moduł przekraczający limit rozmiaru z jawnym logiem. Błędy
   integralności (obcięcie, niezgodność) nadal oznaczają odmowę. Do tego ustalenie wspólnego limitu z
   `package_muzyka.py`.

## 10. Luki raportowania

- **Odtwarzalność ISO (PASS, rzeczywista druga budowa):** pełny builder `zbuduj_iso_brb6.py` z epoką `1796157241`
  (czas commitu `5253608`, baza budowy Fazy 6) do `.brb-build/6r/odtwarzalnosc/ponowna.iso`. Wynik `0079343185b4…`,
  `cmp` = identyczne bajt w bajt. Raport Fazy 6 opisywał to mylnie jako „`make -n`”: wtedy `make -n` służył tylko do
  wydobycia polecenia buildera.
- **Cykl 12 stresu 20/20:** cykl 12 przejściowo przekroczył limit oczekiwania na zakończenie procesów
  (`ZYWE-PO-LIMICIE`), po czym procesy zakończyły się i zasoby wróciły do linii bazowej. To naruszenie limitu czasu
  w trakcie przebiegu, ujawnione wprost w §12 raportu Fazy 6. Wynik 20/20 oznacza odzysk w każdym cyklu, nie
  dotrzymanie limitu czasu w każdym cyklu.
- **K15 — luka potwierdzona.** `test_k15_lisc_uzytkownika_pod_va_rowne_pa` w wariancie `ta_sama=1` z liściem
  `PTE_P|PTE_U|PTE_W` wskazującym **tę samą** ramkę **oczekuje** `pieczetuj(...) == OK` i pozostawia liść zapisywalny.
  Prymityw pieczętowania sprawdza więc tylko aliasy nadzorcy (HHDM, tożsamość VA = PA). Natrafiając na zapisywalny
  liść użytkownika tej ramki w tej samej pozycji, nie odmawia publikacji wykonywalnej.
  - **Mitygacja w jądrze:** ramka trafia do pieczętowania tylko jako świeżo przydzielona z PMM
    (`VmmZaalokujRamkeKodu`, stan INICJALIZACJA). Polityka `mapowanie_dozwolone` odrzuca **każde** nowe mapowanie
    w stanach innych niż ZWYKLA/ZAPIECZETOWANA. Niezmiennik „wolna ramka PMM nie ma żywych mapowań” zapewnia
    niszczenie przestrzeni przed zwolnieniem ramek.
  - Gwarancja opiera się więc na niezmienniku globalnym, którego transakcja pieczętowania nie weryfikuje.
  - **Propozycja osobnej, wąskiej poprawki (wymaga zgody, poza 6-R):** w `pieczetuj` liść znaleziony w pozycji
    tożsamości wskazujący `pa` z `PTE_U` (z W lub bez) → odmowa (`WERYFIKACJA`, wycofanie). Do tego zmiana oczekiwań
    K15 dla `ta_sama=1` i nowy mutant.
  - Zmiana dotyka jądra (nowy obraz zamiast `75668e08`), więc nie została wprowadzona.
- **P8b — klasyfikacja doprecyzowana:**
  - Mutant P8b (`> CFG_PELNY_MAKS_ROZMIAR * 2`) nadal sprawdza **pełny `uint64_t`** przed zawężeniem `uint32_t(rozmiar)`
    (32 768 < 2^32). Przedział 16–32 KiB wyłapuje druga kontrola w `parsuj_pelny`, więc P8b **jest** równoważny.
  - Usunięcie kontroli nie byłoby równoważne: rozmiar 2^32 + k zostałby obcięty do k i krótki prefiks przeszedłby
    jako poprawny plik.
  - Dodano test (`testy/test_brb_konfiguracja.cpp`): rozmiary `2^32 + n`, `2^33 + n`, `0xFFFFFFFF00000000 + n`
    i `16385` → `ZaDuza` i konfiguracja wbudowana, dla obu formatów.
  - Dodano mutant **P8c** (`if (false) return`) → **WYKRYTY_ASERCJA (6 FAIL)**; P8b → PRZEŻYŁ (równoważny).
    Raport: `.brb-build/6r/mutanty/p8.txt`.
  - T-CFG: 1769 sprawdzeń, 0 błędów (fuzz 20 000).

## 11. Kryteria Fazy 6

| Kryterium | Stan |
|---|---|
| Rozruch Live przez BRB | PASS (Faza 6) |
| Instalacja z ISO Fazy 6, COMPLETE | **BLOCKED** (środowisko) |
| Rozruch zainstalowanego systemu bezpieczną ścieżką | NOT RUN |
| Dysk kontrolny niezmieniony | PASS |
| Gwarancje bezpieczeństwa pamięci | PASS (BUR v1 natywnie, audyty 0 B) — z luką K15 w obronie w głąb (§10) |
| Brak nierozwiązanego krytycznego defektu pamięci/dysku | brak defektu krytycznego; słabość VIRTIO-BLK i luka K15 z propozycjami osobnych poprawek |
| Moduły Live (dodatkowo) | opcjonalny `muzyka.pak` > 64 MiB blokuje rozruch BRB (§9) — niekrytyczne dla domyślnego ISO (`MUZYKA_W_ISO=0`) |

**Faza 6: PARTIAL** (bez zmiany).

## 12. Zmiany w repozytorium (bez commitów)

- **Nowe pliki:**
  - `narzedzia/brb/monitor_hosta6r.py`;
  - `narzedzia/brb/instalacja_brb6r.py`;
  - `narzedzia/brb/burv1_6r.py`;
  - `narzedzia/fixtures/bur_v1_natywny_6r.cpp`;
  - ten dokument.
- **Zmienione:**
  - `testy/test_brb_konfiguracja.cpp` (test P8b/P8c);
  - `narzedzia/brb/mutanty_4b.py` (mutant P8c);
  - `narzedzia/brb/uruchom_ovmf.py` (lista dozwolonych katalogów ISO + `.brb-build/6r/`);
  - `docs/brb/faza-6-pelne-srodowisko-live.md`, `docs/brb/plan-rozwoju.md`.
- **Bez zmian:** jądro, sterowniki, BRB, instalator, `qemu_install.py`, `instalacja_brb6.py`, ISO i obrazy produkcyjne.

## 13. Stan końcowy

- **Artefakty:** sumy kontrolne ISO Fazy 6, BRB Fazy 6, jądra 4C-S2 oraz kopii Fazy 5 (`5f9c7201…`, `a80c5632…`) są
  sprawdzone na końcu i niezmienione.
- **Nowe artefakty diagnostyczne:** `.brb-build/6r/` (322 MB):
  - `burv1/iso/burv1-diag.iso` `57bb034b…`;
  - `muzyka/muzyka.iso` `45d8db86…`;
  - `fikstury-natywne/muzyka-mala/fikstura.iso` `d01a70be…`;
  - `odtwarzalnosc/ponowna.iso` `00793431…`;
  - `instalacja/r1/` (rzadki dysk docelowy, sentinel, logi, monitor, `wynik.json`).

  Żaden z nich nie jest dystrybuowany.
- **Git:** brak commitów. 5 zmienionych plików śledzonych (+29/−9) i 5 nowych (§12).
- **Dysk:** wolne 9,6 GB (≥ 2 GiB przez cały czas). Bez sprzątania historycznych artefaktów.
- **Procesy:** brak działającego QEMU. Pozostały trzy osierocone procesy `ugrep` z wcześniejszych monitorów agenta
  (zatrzymanie odrzucone przez politykę uprawnień).

## 14. Blokery i warunki przed Fazą 7

1. **Stabilne środowisko testowe** (bloker główny): host bez zamrożeń VM (instrukcje §3) albo natywny Linux z KVM /
   sprzęt fizyczny. Kryterium: `monitor_hosta6r.py` pod obciążeniem 3 rdzeni → `cala_vm=0`.
2. Instalacja z **dokładnego** ISO `0079343185b4…` do `[INSTALL] progress=100 stage=COMPLETE` i `COMPLETE verified`
   (`instalacja_brb6r.py`, nowy przebieg).
3. Rozruch zainstalowanego dysku bezpieczną ścieżką. Dla zainstalowanego GRUB UEFI z S3 spodziewany osobny bloker
   `OBRAZ_NA_ACPI_NVS` — decyzja właściciela, czy T-R1A-UEFI (S3 wyłączone, tylko testowo) jest akceptowalną ścieżką
   weryfikacji. Potem: GPT/ESP/zawartość, pulpit, klawiatura/mysz/aplikacje, trwały plik, drugi restart, sentinel.
4. Decyzje właściciela w sprawie propozycji osobnych poprawek:
   - K15 — pieczętowanie odrzuca liść użytkownika tej samej ramki (zmiana jądra);
   - VIRTIO-BLK — limit bez czasu, gdy gość nie był wykonywany (zmiana sterownika);
   - BRB — limit/polityka opcjonalnego modułu ponad 64 MiB.
5. Wyraźna zgoda właściciela na Fazę 7.
