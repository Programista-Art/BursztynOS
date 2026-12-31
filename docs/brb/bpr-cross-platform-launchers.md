# Launchery BPR dla Windows, Linuksa i macOS

**Stan: READY FOR MANUAL VALIDATION** (2026-12-25). Zmiany sprawdzono offline, na atrapach. Ani jeden launcher nie uruchomił jeszcze maszyny z tym kodem.

BPR (Bursztynowy Program Rozruchowy) to nazwa dla użytkownika. Wewnętrzne nazwy BRB, cele Makefile i etykiety ISO są bez zmian.

## 1. Dwa tryby pracy

| | Tryb zwykły | Tryb deweloperski |
|---|---|---|
| Dla kogo | tester z gotowym ISO | osoba pracująca w repozytorium |
| Windows | `.\runwindows.ps1 -Bpr` | brak; budowa wymaga Linuksa |
| Linux | `./rununix_virtio_latest.sh --bpr` | `./rununix_virtio_latest.sh --bpr-dev` |
| macOS | `./rununix_virtio_latest.sh --bpr` | brak; budowa wymaga Linuksa |
| Potrzebne | QEMU, firmware UEFI, launcher, ISO | GCC/G++ 13, Make, Python, KVM, systemd |
| Budowa ISO | nigdy | tak, istniejącym celem `make runuefi-brb` |

- Launcher bez opcji otwiera menu. Enter uruchamia gotowe ISO BPR.
- `--bpr-buduj` (Linux) wywołuje tylko `make iso-brb-live`.
- Domyślny obraz to `BursztynOS-BRB-Live-DEV.iso` obok launchera.
- Brak obrazu BPR to błąd z instrukcją. Launcher sam nie buduje ISO.
- Tryby numerowane (`--mode`, `-Mode`) używają tego samego ISO BPR i zawsze UEFI. Dawne tryby Legacy BIOS (Linux: 1, 3, 5, 7, 9, 11, 16;
  Windows: 1, 3, 5, 7, 9, 16) kończą się kodem 2 i podają odpowiednik UEFI.
- Tryby z dyskiem sprawdzają ISO, zanim utworzą nowy dysk.
- `rununix.sh` tylko przekierowuje do `rununix_virtio_latest.sh`.

## 2. Windows

**Wymagania**

- Windows 10 2004 lub nowszy albo Windows 11, procesor x86-64.
- QEMU dla Windows. Launcher szuka go w `PATH`, `C:\Program Files\qemu` i `C:\qemu`; inną lokalizację podaje `-QemuPath`.
- Windows PowerShell 5.1 albo PowerShell 7. Uprawnienia administratora nie są potrzebne.
- Dla akceleracji: włączona funkcja systemu „Platforma funkcji Hypervisor”. Jej włączenie to jednorazowa zmiana w Windows, wymaga administratora i restartu. Launcher jej nie wykonuje.

**Uruchomienie**

```powershell
cd "C:\Bursztyn OS"
.\runwindows.ps1 -Bpr
.\runwindows.ps1 -Bpr -Akceleracja tcg              # emulacja programowa
.\runwindows.ps1 -Bpr -Ram 1024 -Siec 0 -Dzwiek 0
.\runwindows.ps1 -Bpr -PrintArgv                    # tylko pokaż polecenie (JSON)
```

Jeśli Windows blokuje skrypt, tę jedną sesję odblokowuje `powershell -ExecutionPolicy Bypass -File .\runwindows.ps1 -Bpr`.

## 3. Linux

**Wymagania:** bash, QEMU dla x86 (Debian, Ubuntu: `qemu-system-x86`), firmware UEFI (`ovmf` albo `edk2-ovmf`). Dla akceleracji dostęp do `/dev/kvm`, zwykle przez członkostwo w grupie `kvm`.

```bash
./rununix_virtio_latest.sh --bpr                         # gotowe ISO
./rununix_virtio_latest.sh --bpr --dry-run               # tylko pokaż polecenie
./rununix_virtio_latest.sh --bpr-dev                     # zbuduj przyrostowo i uruchom
./rununix_virtio_latest.sh --bpr-dev --interfejs tekst
./rununix_virtio_latest.sh --bpr-buduj --muzyka-w-iso 0
```

- `--bpr-dev` zachowuje całą ochronę `make runuefi-brb`: strażnika zasobów, osobną scope, limity pamięci i jedno QEMU naraz.
- `--bpr` uruchomione w repozytorium używa tych samych zabezpieczeń i limitów.
- `--bpr` poza repozytorium sprawdza tylko dostępną pamięć. Strażnika tam nie ma.

## 4. macOS

**Wymagania:** QEMU z Homebrew albo MacPorts (zawiera firmware UEFI). Skrypt jest napisany z myślą o systemowym bash 3.2 i nie potrzebuje GNU coreutils.

```bash
./rununix_virtio_latest.sh --bpr
```

| Mac | Akceleracja | CPU gościa |
|---|---|---|
| Procesor Intel | HVF; gdy niedostępne, TCG z komunikatem | `max` |
| Apple Silicon | zawsze TCG | `max` |

**Bursztyn OS jest systemem x86-64 i nie ma wersji dla procesorów ARM.** Na Apple Silicon każda instrukcja jest emulowana. System będzie wielokrotnie wolniejszy, start może trwać minuty, a dźwięk się rwać. Launcher rozpoznaje Apple Silicon także wtedy, gdy terminal działa pod Rosettą.

## 5. Opcje

**Maszyna.** Działają od razu i nie zmieniają ISO.

| Makefile | Linux, macOS | Windows | Wartości |
|---|---|---|---|
| `RAM` | `--ram`, zmienna `RAM` | `-Ram` | 1024, **2048**, 4096 |
| `SIEC` | `--siec`, `SIEC` | `-Siec` | **1**, 0 |
| `DZWIEK` | `--dzwiek`, `DZWIEK` | `-Dzwiek` | **auto**, 1 (wymagany), 0 |
| `AUDIO_BACKEND` | `--audio`, `AUDIO_BACKEND` | `-AudioMode` | zob. `docs/qemu-dzwiek-launchery.md` |
| `QEMU_GUEST_AUDIO` | `--guest-audio` | `-GuestAudio` | **hda**, ac97 |
| – | `--akceleracja`, `AKCELERACJA` | `-Akceleracja` | **auto**, tcg, a także kvm (Linux), hvf (Mac Intel), whpx i whpx-irqchip-off (Windows) |

**Obraz** (tylko tryb zwykły): `--iso` i `--sha256`, na Windows `-Iso` i `-IsoSha256`.

**Budowa** (tylko `--bpr-dev` i `--bpr-buduj`): `--interfejs auto|grafika|tekst` i `--muzyka-w-iso 0|1`.

Wygląd menu i muzyka są zapisane w ISO przy budowie. Żadna opcja launchera nie zmieni ich w gotowym obrazie, więc w trybie zwykłym te opcje kończą się wyjaśnieniem. Limity pakowania muzyki są bez zmian.

Kody wyjścia: kod QEMU; 1 – brak pliku, programu, pamięci albo akceleratora; 2 – zła opcja; 3 – dźwięk (Linux, macOS; Windows zwraca 1); 5 – odmowa strażnika zasobów; 6 – jądro zgłosiło awarię.

## 6. Konfiguracja maszyny

Wzorcem jest zaakceptowana maszyna `make runuefi-brb`: `pc,hpet=on`, 1 procesor, standard VGA 64 MiB, klawiatura, mysz i tablet VirtIO, `virtio-net` w sieci użytkownika, Intel HDA, ISO jako napęd tylko do odczytu.

| Host | Akcelerator | CPU | Firmware | Entropia |
|---|---|---|---|---|
| Linux, `--bpr-dev` | KVM | `max` | pflash | RDRAND (bez zmian) |
| Linux, `--bpr` | KVM albo TCG | `max` | pflash | RDRAND i VirtIO-RNG |
| Mac Intel | HVF albo TCG | `max` | pflash | RDRAND i VirtIO-RNG |
| Mac Apple Silicon | TCG | `max` | pflash | RDRAND i VirtIO-RNG |
| Windows, WHPX | WHPX | `qemu64,+smep,+smap` | `-bios` | VirtIO-RNG |
| Windows, TCG | TCG | `max` | pflash | RDRAND i VirtIO-RNG |

### Entropia

Jądro wymaga RDRAND albo VirtIO-RNG i bez nich celowo zatrzymuje start. Tryb zwykły zawsze dodaje `virtio-rng-pci` z `rng-builtin`, czyli generatorem kryptograficznym systemu hosta. Urządzenie jest ostatnie, więc adresy PCI pozostałych są takie jak w trybie deweloperskim. Polityka jądra, ASLR, W^X, SMEP i SMAP są bez zmian.

Start na standard VGA z samym VirtIO-RNG i CPU `qemu64` potwierdzono wcześniej na KVM (`faza-4c-d-diagnostyka-jadra.md`, wariant 3). Dla WHPX tego nie potwierdzono.

### Dlaczego WHPX ma inną konfigurację

- **CPU.** W kodzie QEMU 10.2 WHPX nie zgłasza listy obsługiwanych funkcji procesora, więc `max` ogłasza gościowi wszystkie. Odpowiada to zgłoszeniu [QEMU 1043](https://gitlab.com/qemu-project/qemu/-/issues/1043), w którym `whpx` z `-cpu max` nie startuje. SMEP i SMAP są podane wprost, bo `qemu64` ich nie zawiera.
- **Firmware.** W kodzie QEMU 10.0 WHPX mapuje gościowi tylko regiony RAM, a pflash nim nie jest. Podobny objaw opisuje zgłoszenie [QEMU 934](https://gitlab.com/qemu-project/qemu/-/issues/934), dziś zamknięte. `-bios` działa niezależnie od wersji.

To wnioski z kodu i zgłoszeń QEMU, a nie z próby na Windows.

### Zmienne UEFI

Wzorzec firmware jest tylko czytany. Każda sesja dostaje prywatną kopię, usuwaną po zamknięciu QEMU. Przy WHPX firmware trzyma zmienne w pamięci. Ustawienia UEFI nie przechodzą więc między sesjami, tak samo jak w `make runuefi-brb`.

## 7. Akceleracja i emulacja

- `auto` wybiera akcelerację sprzętową, gdy QEMU i system ją potwierdzą. W przeciwnym razie włącza TCG i podaje powód.
- Jawnie wybrany akcelerator nigdy nie jest zamieniany. Gdy go brakuje, launcher odmawia startu.
- Jeśli akcelerator zawiedzie dopiero po starcie, launcher nie ponawia próby sam, tylko podpowiada `tcg`.
- `whpx-irqchip-off` przenosi kontroler przerwań do QEMU. Dokumentacja QEMU opisuje tę opcję jako diagnostyczną.

## 8. Sieć i dźwięk

- **Sieć** działa w trybie użytkownika QEMU: bez uprawnień, mostów i przekierowań portów. System ma dostęp do Internetu i do usług hosta pod `10.0.2.2`. `SIEC=0` usuwa kartę.
- **Dźwięk `auto`:** Linux wybiera PipeWire, PulseAudio albo ALSA, macOS CoreAudio, a Windows SDL i dopiero potem DirectSound. SDL ma pierwszeństwo, bo w próbach na Windows 11 działał, a DirectSound kończył się błędem DirectSoundCapture.
- Gdy host nie ma wyjścia dźwięku, `auto` uruchamia maszynę bez dźwięku i informuje o tym. `DZWIEK=1` odmawia startu.
- Jawnie wybrane wyjście nie jest zamieniane na inne.

## 9. Przekazanie ISO testerom

1. **Zbuduj obraz bez muzyki.** ISO zbudowane z `MUZYKA_W_ISO=1` zawiera prywatne utwory i nie wolno go przekazywać.

   ```bash
   make iso-brb-live MUZYKA_W_ISO=0
   sha256sum BursztynOS-BRB-Live-DEV.iso > BursztynOS-BRB-Live-DEV.iso.sha256
   ```

2. Budowa musi wypisać `Muzyka: brak w ISO`.
3. Przekaż cztery pliki w jednym katalogu: ISO, plik `.sha256`, `runwindows.ps1` i `rununix_virtio_latest.sh`.

Launcher sam odczytuje plik `.sha256` obok ISO i przy niezgodności nie uruchamia QEMU. Po każdej budowie trzeba utworzyć go ponownie. Bez niego launcher tylko wypisuje sumę.

Oprócz sumy sprawdzane są podpis ISO, etykieta BPR i kompletność pliku. Pełna walidacja odbywa się przy budowie. Obraz ma oznaczenie „tylko rozwój” i nie jest zatwierdzonym wydaniem.

## 10. Typowe błędy

| Komunikat | Co zrobić |
|---|---|
| Nie znaleziono obrazu BPR | skopiuj ISO obok launchera albo podaj `--iso` / `-Iso` |
| To nie jest obraz BPR | to inny albo dawny obraz (np. z GRUB); zbuduj nowy: `make iso` |
| Obraz jest niepełny, suma się nie zgadza | skopiuj plik ponownie; po własnej budowie odśwież `.sha256` |
| Brak programu, nie znaleziono QEMU | zainstaluj QEMU albo podaj `QEMU=` / `-QemuPath` |
| Nie znaleziono firmware UEFI | zainstaluj OVMF albo podaj `OVMF_CODE` i `OVMF_VARS`, `OVMF_DIR`, na Windows `-FirmwarePath` |
| Akceleracja jest niedostępna | powód jest w komunikacie; wolniejsza droga to `tcg` |
| Za mało pamięci | zamknij programy albo użyj 1024 MiB; wymagane jest RAM + 1792 MiB |
| Brak prawa zapisu w katalogu launchera | przenieś launcher i ISO do własnego katalogu |
| Jądro zgłosiło awarię | zachowaj log z `logi_qemu` |

## 11. Ograniczenia

- **Żadna platforma nie ma jeszcze próby z nowym launcherem.** Na Linuksie zaakceptowana jest maszyna `make runuefi-brb`, którą wywołuje `--bpr-dev`. Dodanie VirtIO-RNG w `--bpr` czeka na próbę.
- Windows: testy wykonano w PowerShell 7 na Linuksie. Windows PowerShell 5.1, WHPX, okno i dźwięk są niesprawdzone.
- macOS: system był symulowany w bash 5. Bash 3.2, HVF, Cocoa i CoreAudio są niesprawdzone.
- RAM 1024 i 4096 MiB nadal nie ma potwierdzonego startu do pulpitu.
- `--bpr` uruchamia system Live bez dysku. Do instalacji służą tryby z dyskiem, np. `--mode 2` / `-Mode 2`.
- Bursztyn OS wymaga UEFI; ISO nie startuje na Legacy BIOS. Launchery podłączają je jako płytę. Zapis na pendrive: `bpr-grub-decommission.md`, rozdział 4.
- macOS porównuje wymagania z całkowitą pamięcią, nie z wolną.
- Na Windows ISO spoza katalogu launchera ze znakami spoza ASCII w ścieżce może się nie otworzyć. Launcher ostrzega.
- To nie jest certyfikacja wydania ani potwierdzenie zgodności ze sprzętem fizycznym. ZT-12 pozostaje otwarte, a Faza 6-S.5b nierozpoczęta.

## 12. Ręczna walidacja

Dla każdej próby zapisz: system i procesor hosta, `qemu-system-x86_64 --version`, polecenie, wynik i log z `logi_qemu`.

**Wspólne kroki**

1. Pokaż polecenie bez startu: `--bpr --dry-run` albo `-Bpr -PrintArgv`. Sprawdź akcelerator i firmware.
2. Uruchom bez dodatkowych opcji.
3. Menu BPR: logo, wyśrodkowanie, polskie znaki, odliczanie, strzałki, Enter.
4. Pulpit: klawiatura z polskimi znakami, mysz, adres sieci, Grajek.
5. Zamknij system z menu. Launcher ma wypisać „start do pulpitu potwierdzony” i zakończyć się kodem 0 (`echo $?`, w PowerShell `$LASTEXITCODE`).
6. Powtórz z wyłączoną siecią i dźwiękiem.
7. Zmień na chwilę nazwę ISO. Oczekiwany jest błąd z kodem 1.

**Dodatkowo**

| Host | Próba | Oczekiwany wynik |
|---|---|---|
| Linux | `--bpr` w repozytorium | log w `logi_qemu/bpr`, praca pod strażnikiem |
| Linux | `--bpr` z launcherem i ISO w innym katalogu | start bez repozytorium |
| Linux | `--bpr-dev` | jak `make runuefi-brb` |
| Windows | `-Bpr` w Windows PowerShell 5.1 | `Akceleracja: whpx`, pulpit |
| Windows | gdy WHPX zawiedzie: `whpx-irqchip-off`, potem `tcg` | zapisz pełny komunikat QEMU |
| Windows | katalog z odstępem i polskimi znakami | start bez zmian |
| Mac Intel | `--bpr` | `Akceleracja: hvf`, pulpit |
| Mac Apple Silicon | `--bpr` | ostrzeżenie o TCG; zmierz czas do pulpitu |

## 13. Testy offline

```bash
python3 testy/test_bpr_launchers.py                      # Linux, macOS (symulacja), Windows gdy jest pwsh
PWSH=/ścieżka/pwsh python3 testy/test_bpr_launchers.py   # PowerShell spoza PATH
python3 testy/test_unix_launcher.py
python3 testy/test_launcher_audio.py
python3 testy/test_windows_launcher_config.py
```

Bez PowerShella część Windows jest oznaczana jako pominięta. Nowego celu w Makefile nie ma, bo każda zmiana tego pliku wymusza pełną przebudowę lokalnego ISO.
