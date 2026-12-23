# Sieć i dźwięk w roboczym uruchamianiu BRB (BRB-DEV-NETWORK-AUDIO)

**Stan: zaakceptowane przez właściciela 23.12.2026 w sprawdzonej konfiguracji** (KVM, 2048 MiB, sieć użytkownika QEMU, Intel HDA, PipeWire, `MUZYKA_W_ISO=1`). To nie jest certyfikacja wydania.

## 0. Wyniki w działaniu

Końcową próbę wykonał właściciel poleceniem `make runuefi-brb MUZYKA_W_ISO=1`. Zapisała się jako sesja `brb-dev-78dac45d75a6` (23 min, ISO `6e331e2c…`). Cztery rodzaje wyników są rozdzielone.

### Potwierdzone przez właściciela

- System startuje przez BRB.
- Sieć działa, a Husarz otwiera strony.
- Odtwarzany dźwięk słychać.
- Utwory dołączone do ISO są dostępne w systemie po usunięciu za dużych plików z `dane/muzyka`.

### Potwierdzone niezależnie w logu tej sesji

| Element | Zapis |
|---|---|
| ISO | SHA-256 w poleceniu startu zgodne z plikiem w katalogu głównym |
| Moduł muzyki | BRB wczytał `muzyka.pak`, 43 603 438 B |
| Import | `[MUZYKA] utwory zaimportowane: 3`, pominięte: 0 |
| Start | trzy znaczniki pulpitu obecne |
| Sieć | adres `10.0.2.15` z DHCP, brama odpowiada |
| HTTPS | 17 połączeń, wszystkie z `VERIFY=OK`; żadnego odrzuconego |
| Dźwięk | `[AUDIO] Wyjscie PCM: Intel HDA.` |
| Stabilność | brak paniki i wyjątków, 0 alarmów strażnika, szczyt pamięci scope 488 MiB, zamknięcie przez ACPI S5, kod 0 |

Log nie zapisuje odtwarzania ani działań w Grajku. Słyszalność opiera się wyłącznie na potwierdzeniu właściciela.

### Sprawdzone tylko offline

Dobór utworów, limity, SHA-256 w ISO, przyrostowe pakowanie, odmowy przy złych wartościach oraz polecenia QEMU dla pozostałych opcji (rozdziały 7 i 8).

### Nadal niesprawdzone

- Głośność, pauza, wznowienie i stop w Grajku oraz sprzątanie po jego zamknięciu: brak osobnego wyniku.
- Odtworzenie każdego z trzech utworów oraz osobno WAV i MP3: brak osobnego wyniku.
- Odrzucenie strony z wadliwym certyfikatem: osobnej próby nie było. W sesji `brb-dev-696a8cc5e69d` widać tylko dwa nieudane uzgodnienia TLS (`0x00002700`).
- Start z `RAM=1024`, `RAM=4096`, `QEMU_GUEST_AUDIO=ac97` i z innym `AUDIO_BACKEND` niż PipeWire.

## 1. Repozytorium

| Element | Wartość |
|---|---|
| Gałąź | `integracja/ustawienia-tarcza-brb` |
| HEAD i origin przed zmianą | `ecff2a7d4e70d60b8072db9867a1da0af7b54b57` |
| Drzewo przed pracą | czyste |

## 2. Przyczyna

**Maszyna uruchamiana przez `make runuefi-brb` nie miała ani karty sieciowej, ani kontrolera dźwięku.** Polecenie zawierało `-nic none` i żadnego urządzenia audio. Jądro ma potrzebne sterowniki i samo to zgłaszało w logu `brb-dev-d631411b0287`:

```text
[SIEC] Brak zarejestrowanej karty sieciowej.
[AUDIO] Brak wyjscia PCM:
```

To brak w konfiguracji QEMU, nie wada jądra. Kodu jądra, BRB i sterowników nie zmieniono.

## 3. Porównanie GRUB i BRB

| Element | `make runuefi` (GRUB) | BRB przedtem | BRB teraz |
|---|---|---|---|
| Karta sieciowa | `virtio-net-pci,disable-legacy=on` | brak | jak GRUB |
| Sieć hosta | `-netdev user` | brak | jak GRUB |
| Kontroler dźwięku | `intel-hda` i `hda-output` | brak | jak GRUB |
| Wyjście dźwięku hosta | ALSA na stałe | brak | wykrywane: PipeWire, PulseAudio, ALSA |
| Akceleracja | TCG | KVM | KVM |
| Grafika | virtio-vga | std VGA | bez zmian |
| VirtIO-RNG, dysk | są | brak | bez zmian; entropia z RDRAND |

### Co system już potrafi

- **Karty sieciowe:** VirtIO-net i Intel 82540EM (e1000).
- **Protokoły:** ARP, ICMP, DHCP, DNS, UDP, TCP, HTTP i HTTPS (mbedTLS).
- **Kontrolery dźwięku:** Intel HDA, a zamiast niego AC97 do pracy nad sterownikiem.
- **Odtwarzanie:** mikser PCM jądra 48 kHz stereo, API dźwięku dla aplikacji, Grajek (WAV, MP3) i aplikacja „Test dźwięku”.
- **`MUZYKA_W_ISO`:** decyduje tylko, czy pliki z `dane/muzyka` trafią do ISO dla Grajka. Nie włącza ani nie wyłącza dźwięku. Nazwa zawiera podkreślenia; `make` po cichu pomija nieznane zmienne, np. `MUZYKAWISO`.
- **Dźwięk przy starcie:** jądro celowo go nie odtwarza. Cisza podczas startu nie oznacza awarii.

## 4. Zmienne

| Zmienna | Wartości | Domyślnie | Działanie |
|---|---|---|---|
| `SIEC` | `1`, `0` | `1` | sieć użytkownika QEMU albo brak karty |
| `DZWIEK` | `auto`, `1`, `0` | `auto` | `auto`: włączony, gdy host ma działające wyjście; `1`: wymagany; `0`: brak kontrolera |
| `AUDIO_BACKEND` | `auto`, `pipewire`, `pa`, `alsa`, `sdl` | `auto` | wyjście hosta |
| `QEMU_GUEST_AUDIO` | `hda`, `ac97` | `hda` | kontroler w maszynie; istniała wcześniej |
| `MUZYKA_W_ISO` | `0`, `1` | `0` | utwory z `dane/muzyka` w ISO (rozdział 7) |
| `RAM` | bez zmian | `2048` | bez zmian |

- Inne wartości są odrzucane przed budową.
- `DZWIEK=auto` bez działającego wyjścia uruchamia maszynę bez dźwięku i pokazuje ostrzeżenie z przyczyną. `DZWIEK=1` w tej sytuacji kończy się błędem przed budową.
- `wav` i `none` nie są przyjmowane jako wyjście, bo niczego nie odtwarzają.
- `SIEC=0 DZWIEK=0` daje dokładnie dawne polecenie QEMU.
- `SIEC`, `DZWIEK`, `AUDIO_BACKEND` i `RAM` nie zmieniają budowy ani ISO.
- `make runuefi-brb-argv` używa tej samej funkcji co start. Różni się tylko ścieżka tymczasowej kopii OVMF VARS. Informacja o dźwięku idzie na stderr.

Wykrywanie wyjścia pozostaje w jednym miejscu, w `rununix_virtio_latest.sh`. Nowy przełącznik `--audio-wybor` tylko wypisuje wynik.

### Po zamknięciu maszyny

Polecenie podaje, co potwierdza konsola: adres z DHCP i gotowość kontrolera dźwięku. Zaznacza też, że nie dowodzi to dostępu do Internetu ani słyszalności. Brak sieci lub dźwięku daje ostrzeżenie. O błędzie nadal decyduje start do pulpitu.

## 5. Sieć a izolacja

**Domyślnie maszyna robocza nie jest już odizolowana.**

- System i jego aplikacje mogą łączyć się z Internetem i z siecią lokalną hosta.
- Adres `10.0.2.2` prowadzi do hosta, także do usług słuchających tylko na `127.0.0.1`. W chwili sprawdzenia były to CUPS (631) i jeden port programu użytkownika (41519). Tryb `user` w QEMU 10.2.1 nie ma osobnej opcji, która blokuje tylko ten dostęp.
- Z zewnątrz nie można połączyć się z maszyną. Nie ma przekierowań portów, mostu, TAP, przekazywania urządzeń ani uprawnień roota.
- `SIEC=0` usuwa kartę całkowicie. Należy go użyć przy testowaniu niezaufanych plików.
- Reguły PZB, Tarczy i weryfikacja TLS są bez zmian.

Zmiana dotyczy tylko ścieżki roboczej. Sesje formalne mają własne polecenia i kontrakty, których nie zmieniono.

## 6. Dźwięk na hoście

| Element | Stan |
|---|---|
| QEMU | 10.2.1; obsługuje m.in. `pipewire`, `pa`, `alsa`, `sdl` |
| Serwer | PipeWire 1.6.2, odpowiada; ALSA także prowadzi do PipeWire |
| Wybór automatyczny | `pipewire,id=snd` |
| Domyślne wyjście | Wbudowany dźwięk, analogowe stereo |

**Głośność hosta była ustawiona na 4%.** Przed próbą trzeba ją podnieść, inaczej odtwarzanie może być niesłyszalne. Ustawień hosta nie zmieniano.

Ścieżka GRUB używa ALSA. Gdyby PipeWire sprawiał kłopoty, można wybrać `AUDIO_BACKEND=alsa`.

## 7. Muzyka w ISO

### Przyczyna

**Muzyka trafiała do ISO, ale w module większym, niż przyjmuje BRB, więc system w ogóle nie startował.** Zmienna i pakowanie działały. Budowa z 23.12.2026, 19:37, utworzyła `muzyka.pak` o rozmiarze 166 407 248 B (6 utworów). Dwa uruchomienia właściciela skończyły się tak:

```text
[BRB] 4B modul /BOOT/MUZYKA.PAK (opcjonalny): plik jadra przekracza limit 64 MiB
[BRB] blad fazy 4B: BRB-E804 modul rozruchu
Jadro nie zostalo uruchomione.
```

Limit pakowania, 160 MiB, pochodzi ze ścieżki GRUB. BRB przyjmuje 64 MiB na moduł i 128 MiB na wszystkie moduły, a za duży moduł przerywa start, nawet gdy jest opcjonalny. Tę rozbieżność opisano już w raporcie Fazy 6-R (rozdział 9), lecz jej nie usunięto. Budowa przechodziła, bo nic nie porównywało modułów z limitami BRB.

### Przebieg po kolei

| Pytanie | Ustalenie |
|---|---|
| Katalog źródłowy | `dane/muzyka/`, bez podkatalogów; pomijany przez git |
| Formaty | `.wav` i `.mp3`; nazwa do 55 bajtów, plik do 64 MiB |
| Makefile → `dev_workflow.py` | poprawnie, `--muzyka "$(MUZYKA_W_ISO)"` |
| → budowanie ISO | poprawnie, przez środowisko do `package_muzyka.py` |
| Unieważnianie | działało, ale zbyt szeroko: dodanie utworu albo zmiana `MUZYKA_W_ISO` wymuszały pełną kompilację, a muzyka unieważniała ISO także przy `0` |
| Obecność w ISO | była, w za dużym module |
| `BRB.CFG` | poprawny wpis `modul = /BOOT/MUZYKA.PAK muzyka.pak opcjonalny`, tylko w Live |
| Jądro | kopiuje moduł do `/dane/muzyka` na RAM-dysku 128 MiB, od najmniejszych, z rezerwą 24 MiB |
| Grajek i Eksplorator | oba czytają `/dane/muzyka` |

W GRUB moduł 158 MiB jest przyjmowany, a nadmiar pomija dopiero jądro. Także tam nie zmieszczą się wszystkie utwory.

### Poprawka

- Budowanie ISO BRB czyta limity z `moduly_rozruchu.h` i przekazuje pakowaniu to, co zostało po innych modułach, najwyżej 64 MiB. Utwory są wybierane od najmniejszych, jak w jądrze.
- Wpis, którego moduły przekraczają limity BRB, przerywa budowę zamiast startu.
- Po spakowaniu utwory są odczytywane z gotowego ISO i porównywane ze źródłem przez SHA-256. Przy niezgodności ISO nie jest publikowane.
- Konsola wymienia utwory dołączone i pominięte. `MUZYKA_W_ISO=1` bez plików WAV i MP3 kończy się błędem przed budową.
- Zmiana utworów i przełączanie `MUZYKA_W_ISO` powtarzają tylko pakowanie. Przy `0` nagrania nie są czytane.
- Loader, jądro, format BZP3 i limity są bez zmian. Bez limitu BRB pakowanie dla GRUB daje moduł identyczny jak przed zmianą.

### Zawartość ISO

Utwory wyodrębnił osobny skrypt przez `xorriso`. Moduł przeszedł przez kod jądra skompilowany na hoście (`galeria_pak.h`, `galeria_kopiowanie.h`): przyjęty, 3 utwory skopiowane do `/dane/muzyka/`, 0 błędów, przy założonych 90 MiB wolnego miejsca.

| Utwór w ISO (`muzyka.pak`, 43 603 438 B) | SHA-256, zgodny ze źródłem |
|---|---|
| `2 Bursztyn OS.mp3` | `54599a09e0e7c16707ebfd5983bb9a5680c331b7ac4af716607967900ffb501d` |
| `Bursztyn OS 2.mp3` | `187c6762c59de233b86b98f798d30a237d058c45bf0a1fc6a5043680a7a25bc0` |
| `Cyberpunk Adrenaline.wav` | `2e969c8fe55cc4838799332209c3d146ac341ed7e143303bb4f675f9cfe87801` |

W chwili budowy katalog miał 7 utworów (208 MiB) i cztery największe pominięto z ostrzeżeniem. Właściciel usunął je potem z `dane/muzyka`; zostały trzy powyższe, a ponowne pakowanie dało identyczne ISO.

### Limity i zalecenia

| Limit | Wartość | Skutek |
|---|---|---|
| Jeden moduł BRB | 64 MiB | cały `muzyka.pak` razem z nagłówkiem |
| Wszystkie moduły wpisu BRB | 128 MiB | muzyka dostaje najwyżej to, co zostanie po innych modułach |
| System plików Live (RAM-dysk) | 128 MiB, wspólny dla całego systemu | jądro zostawia 24 MiB rezerwy i pomija utwory ponad nią |
| Jeden plik | 64 MiB, nazwa do 55 bajtów | większy plik jest pomijany |

- **Zalecany format to MP3.** Minuta WAV (44,1 kHz, 16 bitów, stereo) zajmuje około 10 MiB, a minuta MP3 192 kb/s około 1,4 MiB. W module mieści się więc około 6 minut WAV albo 45 minut MP3.
- Dobór jest powtarzalny: od najmniejszych plików, aż do limitu. Ten sam zestaw daje identyczne ISO.
- Po każdej budowie warto przeczytać w konsoli wiersze `[BRB-DEV] Muzyka:` i `UWAGA: pominięto`.
- Limitów loadera i jądra nie zwiększono.

### Próby na prawdziwej budowie

| Krok | Wykonano | Czas | Utwory w ISO | Początek SHA-256 ISO |
|---|---|---|---|---|
| Dodanie utworu, `1` | tylko pakowanie | 19 s | 4 z 8 | `3467a0e7` |
| Zmiana utworu, `1` | tylko pakowanie | 19 s | 4 z 8, nowa treść | `169b8115` |
| Usunięcie utworu, `1` | tylko pakowanie | 18 s | 3 z 7 | `6e331e2c`, jak przed dodaniem |
| Powtórzenie, `1` | tylko walidacja | 15 s | 3 z 7 | bez zmian, ten sam plik |
| Wyłączenie, `0` | tylko pakowanie | 11 s | brak modułu i wpisu w `BRB.CFG` | `8e9dcd5a`, jak przed poprawką |
| Powtórzenie, `0` | tylko walidacja | 9 s | brak | bez zmian, ten sam plik |
| Ponowne włączenie, `1` | tylko pakowanie | 79 s | 3 z 7 | `6e331e2c` |

Jądra w tych krokach nie kompilowano ponownie.

Plik testowy był własnym tonem `zz-test-przyrostowy.wav`; usunięto go po próbie. Utwory właściciela mają te same sumy SHA-256 przed próbami i po nich.

## 8. Wyniki prób offline

| Próba | Wynik |
|---|---|
| `testy/test_brb_dev_workflow.py` | 39/39, w tym 11 dla sieci i dźwięku oraz 9 dla muzyki |
| Mutacje zabezpieczeń sieci i dźwięku | 14/14 wykrytych |
| Mutacje zabezpieczeń muzyki | 16/16 wykrytych; wcześniej dwie przeżyły, bo dwa sprawdzenia się dublowały, więc jedno usunięto |
| `testy/test_muzyka_opcjonalna.py` | 22 sprawdzenia PASS |
| `testy/test_launcher_audio.py` | 288 sprawdzeń PASS (284 przedtem) |
| `testy/test_brb_dev_metadata.py` | 24/24 |
| `narzedzia/test_release_metadata.py` | 16/16 |
| `testy/test_launcher_parity.py` | 9 sprawdzeń PASS |
| `testy/test_windows_launcher_config.py` | PASS |
| `testy/test_unix_launcher.py` | **nie wykonano**: wymaga niezbudowanego `BursztynOS.iso`; tak samo przed zmianą |
| Polecenie `make runuefi` | identyczne przed zmianą i po niej; `runuefi-grub` jest nadal jego aliasem |
| `make iso-brb-live MUZYKA_W_ISO=1`, GCC/G++ 13 | PASS, 261 s, pełna walidacja z audytem wydania |

Dawne testy RAM, strażnika, walidacji ISO i odrzucania starych plików nadal przechodzą. W dwóch poprawiono atrapy do nowych opcji, a sprawdzenie stałego `-nic none` zastąpiły testy sieci. Zestawy workflow, metadanych, muzyki i launchera audio powtórzono przed commitem z tym samym wynikiem. Test niezależności muzyki od dźwięku sprawdza teraz zawartość ISO zamiast zapisu konfiguracji.

### Tożsamości

| Artefakt | SHA-256 |
|---|---|
| ISO z muzyką (`MUZYKA_W_ISO=1`), obecnie w katalogu głównym | `6e331e2cbdeb005e49fb25f9a5c2d2907745c7f36487a8b618fdcbcf97454fae` |
| ISO bez muzyki (`MUZYKA_W_ISO=0`) | `8e9dcd5a8e43e9282662c0dc7ecbaa1dc768d3d23521663591d572b080715b2c` |

ISO bez muzyki jest identyczne z obrazem sprzed tej poprawki, więc jądro, BRB i pozostałe moduły się nie zmieniły.

## 9. Ograniczenia

- **HTTPS:** system ufa tylko jednemu głównemu certyfikatowi, ISRG Root X1 (Let's Encrypt). Strony z certyfikatami innych wystawców zostaną odrzucone. To istniejące zabezpieczenie, a nie skutek tej zmiany. Rozszerzenie listy wymaga zmiany jądra i osobnej zgody.
- **Muzyka:** do ISO BRB wchodzi najwyżej 64 MiB (rozdział 7). Więcej wymagałoby zmiany loadera, a powyżej około 80 MiB także RAM-dysku w jądrze, za osobną zgodą.
- `RAM=1024` i `RAM=4096` nadal nie mają potwierdzonego startu.
- ZT-12 OPEN, Faza 6-S.5b NOT STARTED. To nie jest certyfikacja wydania.

## 10. Końcowa próba ręczna

| Nr | Krok | Wynik |
|---|---|---|
| 1 | Start do pulpitu, trzy zaimportowane utwory | zaliczone: właściciel i log |
| 2 | Utwory dostępne w systemie | zaliczone: właściciel; import w logu |
| 3 | Słyszalne odtwarzanie | zaliczone: właściciel |
| 4 | Głośność, pauza, wznowienie, stop | brak osobnego wyniku |
| 5 | Cisza i sprzątanie po zamknięciu Grajka | brak osobnego wyniku |
| 6 | Husarz otwiera strony | zaliczone: właściciel; HTTPS w logu |
| 7 | Brak paniki i awarii | zaliczone: log |

## 11. Codzienna praca

```sh
make runuefi-brb                      # zbuduj zmiany i uruchom z siecią i dźwiękiem
make runuefi-brb SIEC=0               # bez sieci
make runuefi-brb DZWIEK=0             # bez dźwięku
make runuefi-brb SIEC=0 DZWIEK=0      # pełna izolacja, jak dotychczas
make runuefi-brb MUZYKA_W_ISO=1       # z utworami z dane/muzyka dla Grajka
make runuefi-brb-argv                 # tylko pokaż polecenie QEMU
make iso-brb-live                     # tylko zbuduj ISO
```

## 12. Zmienione pliki

```text
Makefile
narzedzia/brb/dev_workflow.py
narzedzia/brb/zbuduj_iso_brb6.py
narzedzia/package_muzyka.py
rununix_virtio_latest.sh
testy/test_brb_dev_workflow.py
testy/test_launcher_audio.py
docs/qemu-dzwiek-launchery.md
docs/brb/brb-dev-network-audio.md
```

Pliki pomocnicze poza git: `.brb-build/dev-siec-dzwiek/`.

Uruchomienia maszyn przez wykonawcę: **QEMU 0, KVM 0, TCG 0**. Właściciel wykonał cztery uruchomienia KVM z zapisanym logiem:

| Sesja | Wynik |
|---|---|
| `brb-dev-696a8cc5e69d` | udana, bez muzyki |
| `brb-dev-220a4e5931bb`, `brb-dev-33110992cf04` | z muzyką przed poprawką, błąd BRB-E804 |
| `brb-dev-78dac45d75a6` | udana, z muzyką po poprawce |

Nagrania, obrazy ISO, wyniki budowy i logi nie należą do commita. ZT-12 pozostaje OPEN, a Faza 6-S.5b NOT STARTED.
