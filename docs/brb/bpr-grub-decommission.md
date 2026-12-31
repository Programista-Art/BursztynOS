# Pełne wycofanie GRUB

**Stan: gotowe do ostatecznej akceptacji** (READY FOR FINAL ACCEPTANCE, 2026-12-31; wyniki w rozdziale 10). Baza: gałąź `main`, commit `7834d4a83858ffa1eb730d595d4fbf820a36828a`.

Produkcyjny Bursztyn OS buduje się, startuje z ISO, instaluje i aktualizuje bez GRUB. Jedynym programem rozruchowym jest natywny BPR
dla UEFI x86-64. Pierwszy etap usunął GRUB z budowy, ISO i instalatora. Drugi, zlecony przez właściciela 2026-12-30, usunął z jądra
obsługę dawnych instalacji z GRUB razem z `grubenv` i dodał start ISO z pendrive'a. Rozdziały 1-9 opisują zmiany i sprawdzenia offline
z 2026-12-30. Próby w maszynie wirtualnej z 2026-12-30 i 2026-12-31 są w rozdziale 10.

## 1. Do czego służył GRUB

| Miejsce | Użycie przed zmianą |
|---|---|
| `make iso`, `make iso-dev`, `make iso8k`, trzy ISO testów CI | `grub-mkrescue`: hybrydowe ISO dla BIOS i UEFI |
| `.installer-build/BOOTX64.EFI` | `grub-mkstandalone`: ładunek starszego instalatora |
| `make check-kernel` | `grub-file --is-x86-multiboot2` |
| skrypty pakujące | wpisy modułów w `isodir/boot/grub/grub.cfg`; z tego pliku powstawał też `BRB.CFG` |
| `package_release_notices.py` | kopiował plik licencji z pakietu `grub-common`, także do ISO BPR |
| audyt metadanych | wyjątki dla modułów GRUB; test polityki budował GRUB programem `grub-mkstandalone` |
| instalator | przyjmował dwa ładunki: natywny BPR albo GRUB (`installer.efi`) |
| launchery | tryby z dyskiem i wszystkie tryby BIOS używały `BursztynOS.iso` z GRUB |

Dwie zależności były ukryte w samym potoku BPR: plik licencji z `grub-common` i inwentarz modułów zapisany jako `grub.cfg`. Bez pakietu
GRUB na komputerze budowa ISO BPR też by się nie powiodła.

## 2. Inwentarz

Kategorie: **A** aktywna zależność produkcyjna, **B** zgodność z istniejącymi instalacjami, **C** test lub dokument historyczny,
**D** licencja, **E** ogólny protokół rozruchu używany przez BPR, **F** plik odtwarzalny.

| Element | Kat. | Przed | Po |
|---|---|---|---|
| `Makefile`: `GRUB_MKRESCUE`, `GRUB_FILE`, `GRUB_CFG`, receptury ISO, `runuefi-grub`, `iso8k` | A | aktywne | usunięte |
| `.installer-build/BOOTX64.EFI`, `installer.efi` w ISO i `BRB.CFG` | A | aktywne | usunięte; parser BPR, instalator i audyt odrzucają taki ładunek |
| `isodir/boot/grub/grub.cfg` jako inwentarz modułów | A | aktywne | `isodir/boot/moduly.cfg` (`narzedzia/inwentarz_modulow.py`); nie trafia do ISO |
| `GRUB-copyright.txt` i GPL-3 z hosta w nowym ISO | A/D | aktywne | usunięte, bo ISO nie zawiera GRUB |
| wyjątki GRUB w audycie metadanych | A | aktywne | usunięte; ślad GRUB jest zawsze błędem |
| tworzenie układu ESP z GRUB w jądrze | A | w jądrze | usunięte, także wariant testowy (`BURSZTYN_TEST_UKLAD_GRUB`) |
| programy `grub-*` w testach QEMU obecnych funkcji | A | 11 skryptów | 0; `narzedzia/brb/iso_testowe.py` |
| `esp_odczytaj_uklad`, `esp_*_grubenv`, `EspLayout` i ich użycie w `aktualizacja.cpp` | B | aktywne | usunięte (rozdział 5) |
| kopie `/aktualizacje/stan_rozruchu.k0` i `.k1` | B | zapis i odczyt | usunięte; jedyny stan to LBA 2046/2047 |
| `narzedzia/instalator/grub-embedded.cfg` | B | źródło ładunku | usunięty; treść w historii gita (`7834d4a`) |
| 17 skryptów dawnych etapów z `grub-mkrescue` | C | ręczne | bez zmian w działaniu; jawna lista w `testy/test_brak_grub_produkcja.py` |
| dokumenty, raporty, logi i fikstury (`docs/**`, `.bws-test`, `isodir_virtio_forensic`) | C | 220 dokumentów ze słowem GRUB | zostają |
| licencje GRUB w śledzonych fiksturach | D | są | zostają |
| nieaktywne testy QEMU aktualizacji przez GRUB (`qemu_aktualizacja_test.py`, `test_16k_bws84_irq.py`) | C | ręczne | zostają jako historia; cele Makefile kończą się kodem 2 |
| nagłówek i tagi Multiboot2, wejście `_start`, `informacje_mb2` | E | używane przez BPR | bez zmian |
| `BursztynOS.iso`, `BursztynOS-dev.iso`, `.installer-build/` | F | artefakty | nie powstają; historycznych obrazów nie odtwarzano |

W skryptach i Makefile programy GRUB wywoływało 31 plików, w tym 14 aktywnych. Zostało 17 historycznych oraz test, który ich pilnuje.
Słowo GRUB w `docs`, `programy` (np. „grubość”) i fiksturach nie jest zależnością.

## 3. Budowa

Jest jeden potok: `narzedzia/brb/dev_workflow.py`.

| Polecenie | Działanie |
|---|---|
| `make iso` = `iso-brb-live` = `iso-dev` = `uefi` | `BursztynOS-BRB-Live-DEV.iso` |
| `make runuefi` = `runuefi-brb` = `runuefi-dev` | przyrostowa budowa i system Live w KVM, bez dysku |
| `make runuefi-virtio`, `make runuefi-legacy` | to samo ISO z dyskiem wirtualnym, TCG |
| `make iso-testowe PARAMETRY="…"` | osobne ISO diagnostyczne `.bursztyn_testowe.iso` |
| `make test-bez-grub` | test regresji z rozdziału 7 |
| `make bios`, `run`, `run-dev`, `run-legacy`, `runusb*`, `run-test`, `run8k` | komunikat o wymaganym UEFI, kod 2 |

`INTERFEJS`, `MUZYKA_W_ISO`, `RAM`, `SIEC` i `DZWIEK` działają jak dotąd. Zależności budowy: GCC/G++ 13, binutils, Make, Python 3
z Pillow i `cryptography`, `xorriso`, `mtools`, `dosfstools`. Pakiety GRUB nie są potrzebne; na komputerze niczego nie odinstalowano.

- Nagłówek Multiboot2 sprawdza `narzedzia/sprawdz_multiboot2.py`. Kontrola jest teraz częścią budowy ISO; wcześniej potok BPR jej nie miał.
- Potok sprawdza też klucz zaufania tożsamości. Dotąd robiło to tylko dawne `make iso`.
- `make iso8k` nie ma odpowiednika: moduł 8K przekracza limit BPR 64 MiB, którego nie zmieniano.
- Testy QEMU potrzebują parametrów `bursztyn.test=…`, a produkcyjny BPR je odrzuca. Używają więc osobnego wariantu
  `make brb-uefi-testowy`. Nie trafia on do ISO produkcyjnego.

## 4. Platforma i launchery

- **Wymagane jest UEFI x86-64.** BPR nie ma wersji dla Legacy BIOS, a dotychczasowy start na BIOS zapewniał wyłącznie GRUB.
- **ISO startuje z płyty i z pendrive’a.** Obraz ma wpis El Torito dla UEFI oraz MBR z jedną partycją 0xEF, która wskazuje ten sam
  obraz FAT. W MBR nie ma kodu, więc start w trybie BIOS/CSM nadal nie działa. Zasady:
  - obraz trzeba zapisać bajt w bajt (`dd`, w Rufusie tryb „DD”). Skopiowanie plików na pendrive nie wystarczy: BPR odmówi startu;
  - BPR rozpoznaje oba sposoby, w jakie firmware pokazuje pendrive: jako płytę (El Torito) i jako dysk z partycją MBR;
  - obsługiwane są pendrive’y z blokiem 512 B. Nośnik z blokiem 4096 B jest odrzucany;
  - BPR wczytuje jądro i moduły przed ich startem, a jądro nie ma sterownika pamięci USB. Pendrive nie jest więc potrzebny po starcie i
    nie pojawia się na liście dysków instalatora. Nośniki ISO 9660 instalator i tak odrzuca jako cel;
  - start sprawdzono w QEMU jako `usb-storage` (rozdział 10); na sprzęcie nie.
- `runwindows.ps1` i `rununix_virtio_latest.sh` w każdym trybie używają ISO BPR i UEFI. Tryby BIOS (Linux: 1, 3, 5, 7, 9, 11, 16;
  Windows: 1, 3, 5, 7, 9, 16) kończą się kodem 2 i podają odpowiednik.
- Tryby z dyskiem sprawdzają ISO przed utworzeniem dysku. Istniejącego dysku nie zastępują bez potwierdzenia.
- `rununix.sh` przekierowuje do `rununix_virtio_latest.sh`. Stara wersja uruchamiała BIOS z GRUB i usuwała dysk bez pytania.
- Wybór KVM, HVF, WHPX i TCG, pamięć, sieć, dźwięk i suma ISO są bez zmian. Na Windows i macOS niczego nie uruchomiono.

## 5. Istniejące instalacje z GRUB

**Systemy zainstalowane z GRUB wymagają instalacji od nowa z bieżącego ISO. Usuwa ona zawartość dysku, więc dane trzeba wcześniej
skopiować.** Przejścia z zachowaniem danych nie ma. Dyski uruchamiane przez BPR działają bez zmian.

| Sytuacja | Zachowanie |
|---|---|
| Stary system na dysku z GRUB, bez aktualizacji | działa dalej na własnym jądrze i własnej kopii GRUB |
| Stare jądro instaluje pakiet z nowym jądrem | nowe jądro startuje raz, zapisuje w logu odmowę i nie potwierdza slotu; przy następnym starcie GRUB wraca do starego jądra |
| Nowe jądro uruchomione przez GRUB | nie zmienia stanu rozruchu, nie potwierdza slotu, odrzuca aktualizacje |
| Aktualizacja na dysku bez układu ESP programu BPR | odmowa przed pierwszym zapisem; okno: „Ta starsza instalacja nie obsługuje aktualizacji A/B. Zainstaluj system od nowa z bieżącego ISO.” |
| Pierwsze instalacje BPR, bez obszarów A/B | jak dotąd: start działa, aktualizacja jest odrzucana przed zapisem; dysk przenosi `migruj_natywna_ab.cpp` |
| Nośnik z samym `installer.efi` | odmowa przed zapisem: brak ładunku BPR |

Drugi wiersz wynika z kodu starych wersji; nie sprawdzono go w maszynie wirtualnej. Pakietów z nowym jądrem nie należy udostępniać
dawnym instalacjom.

Format dysku natywnego się nie zmienił. Nowa instalacja nie tworzy tylko dwóch nieczytanych już kopii stanu w `/aktualizacje`.

## 6. ISO

`make -j1 iso MUZYKA_W_ISO=0`, 38 676 480 B, bez muzyki. Budowę wykonano z podstawionymi programami `grub-mkrescue`, `grub-mkstandalone`,
`grub-mkimage`, `grub-file`, `grub-install` i `grub-editenv`, które zapisują wywołanie i kończą się błędem. Żaden nie został wywołany.
Druga pełna budowa (3 min 35 s) dała obraz identyczny bajt w bajt.

| Plik | Bajty | SHA-256 |
|---|---|---|
| `BursztynOS-BRB-Live-DEV.iso` | 38 676 480 | `b91aa44498d237ed504303731a06dd6d1c748dd44fb8770bd46fec22baa6b7bc` |
| jądro | 9 903 712 | `bbaaaa401fa7029fe5007500240736f22d48a430111e3df0dc2811c1fd904784` |
| BPR: startowy i `BPRX64.EFI` | 307 712 | `d7c36c4c9be9c2437bfc210aa9465b6209c7ee3e9b7b6addf3142ce3c88d99b8` |

- Katalog rozruchowy: jeden wpis, platforma UEFI. Obszar systemowy: MBR z jedną partycją 0xEF, bez kodu; reszta to zera.
- `efi.img` (1 MiB) zawiera tylko `EFI/BOOT/BOOTX64.EFI` i `EFI/BURSZTYN/BRB.CFG` (2925 B z 16 384 B).
- Wpis instalatora: `installer.brb`, `installer.manifest`, `installer.kernel`. BPR do instalacji jest tym samym plikiem co startowy.
- Audyt metadanych: 43 pliki, 0 znalezisk, bez wyjątków. Śladów GRUB brak.
- Kod BPR (czytnik ISO i parser) załadował oba wpisy z gotowego obrazu i odrzucił każdą z jego uszkodzonych kopii.
- Licencje zachowane w `/licenses`: BursztynOS, DejaVu, Unicode, dr_mp3, Mbed TLS, stb-image, stb-truetype; w `/CZCIONKI/TTF` licencje
  czcionek. Znikły tylko teksty dotyczące GRUB.
- Obraz nadal ma znacznik `TYLKO-ROZWOJ.txt` i nie jest zatwierdzonym wydaniem.

Skutek usunięcia obsługi GRUB z jądra (pomiar na plikach, bez uruchamiania systemu):

| Wielkość | Przed drugim etapem | Po | Różnica |
|---|---|---|---|
| Cztery główne pliki jądra i instalatora | 3863 wiersze | 3290 | −573 |
| Plik jądra | 9 916 000 B | 9 903 712 B | −12 288 B |
| Kod i dane tylko do odczytu | 1 907 136 B | 1 893 920 B | −13 216 B |
| Pamięć zerowana (BSS) | 3 484 112 B | 3 480 016 B | −4096 B |
| Koniec obrazu w pamięci (granica `0xe00000`) | `0xdc69d0` | `0xdc29d0` | −16 384 B |
| Zapas do granicy | 235 056 B | 251 440 B | +16 384 B |
| ISO | 38 688 768 B | 38 676 480 B | −12 288 B |
| BPR | 307 712 B | 307 712 B | 0 (z obsługą pendrive’a) |

Cztery pliki to `aktualizacja.cpp`, `storage_format.cpp`, `storage_format.h` i `instalator.cpp`; „przed” to stan commita `7834d4a`.
Największa ramka stosu to nadal 5536 B z 6144 B, a sterta 16 MiB. Zużycia pamięci w działającym systemie nie mierzono.

## 7. Testy offline

`make test-bez-grub` pilnuje, żeby GRUB nie wrócił. Sprawdza:

- polecenia 18 celów Makefile i pełnej przebudowy;
- wszystkie skrypty: nowe wywołanie programu GRUB poza jawną listą historyczną jest błędem;
- że potok i launchery nie sięgają do skryptów historycznych;
- listy pakietów w instrukcjach;
- pakowanie ISO z podstawionymi programami GRUB;
- źródła jądra, sterowników, programów i BPR: żadnej obsługi GRUB ani `grubenv`;
- gotowe ISO, jego obraz FAT i MBR dla pendrive’a.

Niezależnie od tego sama budowa odrzuca ISO ze śladem GRUB.

Wyniki z 2026-12-30, kompilator GCC/G++ 13, bez maszyny wirtualnej. Program QEMU i narzędzia GRUB były zastąpione strażnikami, które
zapisują każde uruchomienie; żaden test ich nie uruchomił. Wszystkie wymienione testy przeszły.

| Obszar | Test | Wynik |
|---|---|---|
| Brak GRUB | `test-bez-grub` (z gotowym ISO) | 14 testów |
| Potok, metadane, wydanie | `test_brb_dev_workflow`, `test_brb_dev_metadata`, `test_build_system`, `test_release_metadata` | 45, 22, 13, 17 testów |
| `BRB.CFG` | `test-brb-konfiguracja` (z fuzzingiem), `test_rozruch_iso_proby` (limit 16 KiB, uszkodzone ISO) | 79 355 sprawdzeń; PASS |
| Menu | `test-brb-menu`, `test-brb-grafika`, `test-brb-grafika-efi` | 294 131, 45 401, 1146 sprawdzeń |
| BPR | `test-brb-host`, `-r2`, `-4b`, `-jadro`, `-iso9660`, `-blok-iso` | PASS, 333, 752, PASS, 1953, 90 |
| Start z dysku, integralność jądra | `test-brb-zainstalowany-host`, `test-brb-8r0-host`, `test-bpr-natywny-host` | 101 991, 101 649, 4940 |
| Instalator | `installer-unit-test`, `test-instalacja-host`, `test-instalator-przebieg`, `test-instalator-postep-host` | 10 677, 29 352, 9 części, PASS |
| Pojemność planu | `test-instalator-pojemnosc` | 3 części: 37 505, 33 811, 15 075 |
| Aktualizacje A/B i powrót | `test-bpr-ab-host` (także zanik zasilania i sterta 16 MiB), `test-proba-ab-starty` | PASS; 40 przypadków |
| Stan rozruchu, podpisy, odmowa na dawnych dyskach | `test-rozruch`, `test-aktualizacje`, `test-ota-s1-host`, `test-tozsamosc-5b3-host` | 52, 33, 877 i 12 z 12 mutacji, PASS |
| Pamięć i jądro | `test-r1a-pamiec-host`, `test-r1b-wejscie-host`, `test-4cs-wx-host`, `test-6s5a-boot-safe-host`, audyt stosu | 773, 201, 124, PASS, PASS |
| Launchery | `test_unix_launcher`, `test_launcher_audio`, `test_bpr_launchers`, `test_windows_launcher_config`, `test_launcher_parity` | 100, 248, 40 (11 pominiętych), 16, 9 |

Testy opisujące usunięty układ GRUB przeniesiono na układ BPR. Sprawdzają te same awarie (pamięć, odczyt, SHA-256, zanik zasilania), a
dodatkowo odmowę na dysku z GRUB bez żadnego zapisu.

W pierwszym etapie poprawiono dwa testy z założeniami sprzed wycofania: `test_instalator_postep_logu.py` wymagał odczytu `grubenv`, a teraz
wymaga weryfikacji ESP przed ukończeniem; `test-brb-menu` czyta `BRB.CFG` z bieżącej budowy zamiast pliku z Fazy 6 z ładunkiem GRUB.

- `test-instalacja-host` i `test-muzyka-pak-host` wymagają nagłówków OpenSSL (`libssl-dev`), których na tym komputerze nie ma. Użyto kopii
  pakietu rozpakowanej w katalogu tymczasowym, bez instalowania.
- `test-ota-s1-host`, `test-tozsamosc-5b3-host` i `test-launcher-parity` zapisują wyniki w katalogach z historycznymi dowodami.
  Uruchomiono je z katalogiem wyników przeniesionym poza repozytorium. `test_tozsamosc_5b3.py` mimo to zmienia
  `dowody/etap5b2/referencja44.txt`; plik przywrócono z gita.

**Nieuruchomione:**

- zautomatyzowane testy QEMU z repozytorium (próby z rozdziału 10 to osobna procedura). Przeniesiono je na BPR i UEFI, ale sprawdzono tylko importy i budowę ich ISO. Adresy symboli przeliczają z logu BPR, a
  współrzędne kreatora w `qemu_install.py` nie były sprawdzone na obecnym interfejsie;
- część Windows w `test_bpr_launchers.py` (11 pominiętych, brak PowerShell);
- `test-aktualizacja-qemu`, `test-rozruch-qemu` i `test-16k-bws84`: badały aktualizacje przez GRUB i są oznaczone jako historyczne.
  Reguły wyboru slotu nadal sprawdza `make test-rozruch`, a natywne A/B `make test-bpr-ab-host`.

## 8. Ograniczenia

- Brak Legacy BIOS; start z pendrive’a jest sprawdzony w QEMU, nie na sprzęcie (rozdziały 4 i 10).
- Dawne instalacje z GRUB wymagają instalacji od nowa, z utratą danych na dysku (rozdział 5).
- Skrypty historyczne i ręczne skrypty oparte na `desktop_qemu_lib.py` zakładają dawne ISO i stały adres jądra. Bez historycznych
  obrazów, które właściciel usunął, nie zadziałają.
- `make drzewo-testowe` i testy z niego korzystające czytają pliki z drzewa budowy ISO, nie z głównego katalogu.
- Sprzęt fizyczny, zanik zasilania na prawdziwym dysku i Secure Boot nie były sprawdzane.

Faza 6-S.5a pozostaje zamknięta, 6-S.5b nierozpoczęta, a ZT-12 otwarte.

## 9. Ręczna walidacja

Polecenia uruchamiaj w katalogu projektu. Próby używają wyłącznie nowych plików dysków w `.brb-build/`; dyski hosta nie są podłączane.

**A i H. Standardowe polecenia i start Live**

```bash
make -j1 iso MUZYKA_W_ISO=0
sha256sum BursztynOS-BRB-Live-DEV.iso
make test-bez-grub
make runuefi MUZYKA_W_ISO=0
```

Oczekiwane: suma jak w rozdziale 6, menu BPR, pulpit, wyłączenie z menu bez błędu. Suma jest taka sama tylko przed commitem: daty plików w
ISO pochodzą z ostatniego commita, więc po nim będzie inna także bez zmian w kodzie.

**B. Menu graficzne i tekstowe**

```bash
make runuefi MUZYKA_W_ISO=0 INTERFEJS=grafika
make runuefi MUZYKA_W_ISO=0 INTERFEJS=tekst
make -j1 iso MUZYKA_W_ISO=0
```

Każda zmiana `INTERFEJS` pakuje ISO od nowa. Ostatnie polecenie przywraca domyślne `auto`. Sprawdź strzałki, Enter, odliczanie i polskie
znaki.

**C i D. Instalacja produkcyjnego ISO na nowym dysku i start bez ISO**

```bash
python3 narzedzia/brb/proba_natywna.py przygotuj
python3 narzedzia/brb/proba_natywna.py polecenia NAZWA_PRÓBY
python3 narzedzia/brb/proba_natywna.py sprawdz NAZWA_PRÓBY
```

Pierwsze polecenie wypisuje nazwę próby. Drugie uruchamiaj po każdym zakończonym kroku: podaje polecenie następnego.

**E, F i G. Aktualizacja A/B, automatyczny powrót i zimny start**

```bash
python3 narzedzia/brb/proba_ab.py przygotuj
python3 narzedzia/brb/proba_ab.py polecenia NAZWA_PRÓBY
python3 narzedzia/brb/proba_ab.py sprawdz NAZWA_PRÓBY
```

`przygotuj` buduje trzy jądra próbne z kluczem testowym (kilkanaście minut) i nowy pusty dysk. `polecenia` uruchamiaj po każdym zakończonym kroku.

Pięć kroków: instalacja, aktualizacja do 1.0.2, zimny start ze slotu B, na kopii dysku nieudana wersja 1.0.3 z automatycznym
powrotem i zimny start po powrocie. Na końcu `sprawdz` wypisuje wynik wszystkich punktów.

**USB. Start z pendrive’a**

W maszynie wirtualnej, bez fizycznego nośnika:

```bash
cp /usr/share/OVMF/OVMF_VARS_4M.fd .brb-build/usb-vars.fd
qemu-system-x86_64 -machine pc,hpet=on -cpu max -accel kvm -m 2048 -smp 1 \
  -drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd \
  -drive if=pflash,format=raw,file=.brb-build/usb-vars.fd \
  -vga std -global VGA.vgamem_mb=64 -serial stdio -monitor none \
  -device virtio-keyboard-pci -device virtio-tablet-pci \
  -object rng-builtin,id=rng0 -device virtio-rng-pci,rng=rng0,disable-legacy=on \
  -drive if=none,id=usb,format=raw,readonly=on,file=BursztynOS-BRB-Live-DEV.iso \
  -device qemu-xhci -device usb-storage,drive=usb,bootindex=1
```

Oczekiwane: menu BPR, a po wyborze systemu pulpit. Na prawdziwym komputerze zapisz obraz na pustym pendrivie. `dd` kasuje całą
zawartość wskazanego urządzenia, więc najpierw sprawdź jego nazwę:

```bash
lsblk -o NAME,SIZE,MODEL,TRAN
sudo dd if=BursztynOS-BRB-Live-DEV.iso of=/dev/NAZWA_PENDRIVE bs=4M conv=fsync status=progress
```

W ustawieniach komputera wyłącz Secure Boot i wybierz start UEFI z USB.

**Launcher i odmowa BIOS** (bez uruchamiania maszyny)

```bash
./rununix_virtio_latest.sh --bpr --dry-run
./rununix_virtio_latest.sh --mode 1; echo $?      # komunikat o UEFI, kod 2
make run; echo $?                                 # komunikat o UEFI, kod 2
```

## 10. Wyniki prób w maszynie wirtualnej

QEMU 10.2.1, KVM, 2048 MiB, 1 CPU, OVMF 4M bez Secure Boot. Każdy start szedł przez `uruchom_obciazenie.py` i `blokada_qemu.py`, po
jednej maszynie naraz. Dyski hosta nie były podłączane. Próbę natywną i menu wykonał właściciel. Próbę A/B i USB wykonał Claude na
zlecenie właściciela: poleceniami narzędzi prób z dodanym kanałem QMP, przez który klikał w GUI i robił zrzuty ekranu.

| Próba | Wynik | Dowody w `.brb-build/` |
|---|---|---|
| Menu `auto`, graficzne i tekstowe | pulpit (potwierdził właściciel) | - |
| Instalacja produkcyjnego ISO, start z dysku, start z włączonym S3 | 19/19 | `bpr-natywny/proba-20261230-210515` |
| Aktualizacja A/B, powrót po awarii, zimne starty | 13/13 | `bpr-ab/proba-20261231-170020` |
| Produkcyjne ISO jako USB, tylko do odczytu, bez innych dysków | pulpit, wyłączenie ACPI S5 | `bpr-usb/proba-20261231-170617` |

**A/B.** 1.0.1 ze slotu A; podpisana 1.0.2 w slocie B, potwierdzona po gotowym pulpicie; zimny start z B; jądro 1.0.1 w slocie A bez zmian.
Na kopii dysku 1.0.3 uruchomiono raz, BPR sam wrócił do 1.0.2 i kolejny zimny start też dał 1.0.2. SHA-256 głównego dysku się nie zmienił.
Jądra próbne mają klucz testowy; to nie są jądra z produkcyjnego ISO.

**USB.** Firmware uruchomił `UEFI QEMU QEMU USB HARDDRIVE`. BPR rozpoznał nośnik o bloku 512 B i wczytał jądro 9 903 712 B. Nośnik: 665
odczytów, 0 zapisów. OVMF podał obraz przez wpis El Torito (`obraz_el_torito=148`), więc rozpoznanie przez partycję MBR
(`partycja_mbr=`) nadal jest sprawdzone tylko offline. Sumy ISO, jądra i BPR po próbach są takie jak w rozdziale 6.

**Pamięć.** W dniach 2026-12-30 i 2026-12-31 najniższa dostępna pamięć hosta to 3810 MiB z 7259 MiB (start S3), a szczyt grupy QEMU to
539 MiB. Bez OOM i bez użycia swapu przez QEMU.

**Próby nieudane, zachowane jako dowód:**

- `proba-20261230-211218`: nie wybrano instalatora. Menu BPR po 3 s samo uruchomiło system Live, a dysk pozostał pusty; stąd „Logical
  sector size is zero”.
- `proba-20261231-165008`: QEMU uruchomiono z `-display none`. Odczyt wirtualnej płyty trwał średnio 27 ms zamiast 0,04 ms i BPR zgłosił
  BRB-E212 (`EFI_DEVICE_ERROR`). Po powrocie do `-display sdl`, przy tym samym ISO, błąd nie wystąpił. Przyczyny w QEMU nie ustalono.
- `proba-20261231-165346`: trzy etapy przeszły. Czwarty przerwał strażnik zasobów w menu BPR, bo pamięć podręczna plików po kopiowaniu
  dysku przekroczyła próg grupy procesów Claude (85% z 2560 MiB). Limitów nie zmieniono; całość powtórzono od nowa.

**Nadal niesprawdzone:** sprzęt fizyczny, prawdziwy pendrive, Secure Boot, usypianie i wybudzanie, pamięć gościa inna niż 2048 MiB,
instalacja po starcie z USB.
