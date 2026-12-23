# 6-S.5a — lokalny przepływ deweloperski BRB

**BLOCKED BRB-DEV-WORKFLOW** — 18 grudnia 2026 r.

## Baza i zakres

Przed zmianami gałąź `feature/bootloader` miała czyste drzewo robocze, a HEAD i `origin/feature/bootloader` wskazywały na `f544385861f581c82749510bc746e8ac20462d51`. Rodzic: `74e419a2e0a506090dee8d7e6548b06e5474e44d`. Zmiany obejmują wyłącznie przepływ budowania, pakowania, walidacji ISO i przygotowania polecenia lokalnego QEMU. Źródła produkcyjnego jądra, PMM, VMM, planisty, sterowników GPU, BRB i instalatora są zgodne z bazą. Nie modyfikowano polityk akceptacji GPU ani kontraktów.

## Blokada materialna

Bieżące jądro, aplikacje, EFI BRB i próbne ISO zostały zbudowane. Walidator ISO BRB Fazy 6 i kontrola BSF przeszły. Obowiązkowy `verifyreleasemetadata.py` zakończył się kodem 1, z dwoma znaleziskami `source-path` w `BOOT/INSTALLER/BOOTX64.EFI` (41 plików w inwentarzu). Próbne ISO pozostaje w katalogu pakowania. Publikacja docelowego ISO została wstrzymana.

| Przesunięcie w ładunku EFI | Odcisk znaleziska | Źródło identycznej sygnatury w pakiecie GRUB |
|---:|---|---|
| 1839152 | `6be2ff4c458a3a3b` | `/usr/lib/grub/x86_64-efi/gcry_hwfeatures.mod` (600) |
| 3488493 | `d3dbb089a254c28e` | `/usr/lib/grub/x86_64-efi/pubkey.mod` (33045) |

Ładunek jest bajtowo identyczny z istniejącym `.installer-build/BOOTX64.EFI`. Wersje pakietów: `grub-common` `2.14-2ubuntu2.1`, `grub-efi-amd64-bin` `2.14-2ubuntu1`. Znaleziska pochodzą z zainstalowanych składników GRUB, nie z nowego BRB. Wymaga to odrębnej decyzji dotyczącej zgodnego ładunku instalatora i ewentualnego zakresu weryfikacji jego funkcjonalności. Zachowano wszystkie kontrole wydania i konfigurację instalatora. Nie zmieniano pakietów hosta.

## Zależności i proponowane cele

`iso-brb-live` wywołuje `narzedzia/brb/dev_workflow.py buduj`. Skrypt synchronizuje aktualne pliki źródłowe z drzewa roboczego Git (również lokalne modyfikacje i nowe nieignorowane pliki w katalogach budowy) oraz zasoby użytkownika z katalogów czcionek, tapet, galerii i muzyki. Kopie znajdują się w wydzielonym drzewie `.brb-build/local-brb-dev/workflow/budowa/`. Współbieżne wywołania tego przepływu są serializowane blokadą plikową.

Zależności ustalono z rzeczywistych reguł Makefile:

- `all` buduje `system_operacyjny.bin` i `tapety.pak`. Jądro zależy od `OBJS`, w tym aplikacji Ring 3, których pliki ELF są konwertowane na BUR, kompresowane i linkowane jako obiekty blob. `ustawienia_blob.o` wytwarza również `ustawienia.bin`, wymagany przez `package_bsf.py` jako zasób `ustawienia.bur`.
- Jądro przechodzi istniejącą bramkę granicy obrazu podczas linkowania. `package_release_kernel.py` tworzy okrojoną kopię i zachowuje zgodność punktu wejścia i wszystkich PT_LOAD oraz prywatny ELF i symbole wewnątrz lokalnego drzewa.
- `brb-uefi` kompiluje źródła BRB i uruchamia `sprawdz_obiekty_brb.py`, linkuje EFI z istniejącymi flagami. `.installer-build/BOOTX64.EFI` jest niezależnym celem `grub-mkstandalone`, z konfiguracją `narzedzia/instalator/grub-embedded.cfg`.
- `zbuduj_iso_brb6.py` otrzymuje jawnie lokalny stripped ELF, aktualne EFI BRB, aktualny pakiet tapet i lokalny ładunek instalatora. Produkcyjne skrypty pakują licencje, BSF, wsparcie, ikony, pulpit, galerię i opcjonalnie muzykę. Generator mapuje nazwy na podstawową przestrzeń ISO 9660 i generuje BRB.CFG. Mały obraz FAT `efi.img` zawiera jedynie BRB i BRB.CFG. Jądro i moduły znajdują się bezpośrednio w ISO 9660.
- Walidacja obejmuje `waliduj_iso_brb.py --faza6`, niezależne porównanie czcionek i Ustawień przez `verify_bsf_iso.py --brb` oraz `verifyreleasemetadata.py` bez `--report-only`. Końcowa funkcja sprawdza również skrót całego ISO, zgodność PT_LOAD i skróty aktualnych plików wejściowych z manifestem. Publikacja następuje dopiero po wszystkich bramkach.

Przepływ nie wymaga `iso`, `uefi`, `isodir` ani `grub-mkrescue`. Historyczny domyślny `BRB6_JADRO` w `iso-brb6` nadal wskazuje na jądro Fazy 4C-S2. Nowy przepływ korzysta z osobnego, jawnie wskazanego jądra po bieżącej kompilacji. Zachowano `brb-uefi`, `iso-brb`, `iso-brb6`, `brb-uefi-8r0` i `runuefi`. `runuefi-grub` jest aliasem dotychczasowego `runuefi`.

Przyrostowa synchronizacja zachowuje znaczniki czasu niezmienionych plików. Zmiany plików powodują ponowne rozpatrzenie zależności Makefile. Zmiany skryptów budowy, Makefile, konfiguracji lub brakujące/niezgodne wyjścia wymuszają pełną przebudowę lokalną. Osobne stany `budowa.json` i `pakowanie.json` pozwalają zachować poprawnie zbudowane pliki po odmowie pakowania. Niezmienione kompletne wejścia i wyjścia pozwalają pominąć kompilację i pakowanie, przy ponownej walidacji ISO.

## Użycie po usunięciu blokady

```sh
make iso-brb-live
make runuefi-brb-argv
make runuefi-brb
make runuefi-grub
```

Domyślne kompilatory nowego przepływu to zainstalowane `x86_64-linux-gnu-gcc-13` i `x86_64-linux-gnu-g++-13` (13.4.0). Pisownia `x8664-linux-gnu-*` z opisu właściciela nie występuje w PATH tego hosta. Można jawnie przekazać:

```sh
make -j1 CC=x86_64-linux-gnu-gcc-13 CXX=x86_64-linux-gnu-g++-13 iso-brb-live
```

Wewnętrzne `make -j1` otrzymuje oba kompilatory jawnie, a generator napisów powitania również otrzymuje wybrane G++. Wersja główna inna niż 13 powoduje odmowę. Nie ma wymogu GCC 15. Wybrano standardowe flagi lokalnej budowy, bez dziedziczenia wariantów diagnostycznych z zewnętrznego Makefile. Parametry `BURSZTYN_VIDEO_MODE`, `BURSZTYN_REFRESH_HZ` i `MUZYKA_W_ISO` są przekazywane do pakowania.

## Artefakty lokalne i profil uruchomienia

Wszystkie nowe artefakty są pod `.brb-build/local-brb-dev/workflow/`.

- `budowa/system_operacyjny.bin` — bieżący ELF z symbolami.
- `budowa/lokalne/system_operacyjny.bin` — stripped ELF.
- `budowa/.brb-build/uefi/brb-x64.efi` — bieżący BRB.
- `budowa/.installer-build/BOOTX64.EFI` — istniejący format ładunku instalatora GRUB.
- `budowa/lokalne/BursztynOS-BRB-Live-DEV.iso` — próbne ISO, odmowa publikacji.
- `budowa/lokalne/iso-brb6-manifest.json`, `walidacja-iso6.json`, `release-inventory.json` — dowody weryfikacji.
- `BursztynOS-BRB-Live-DEV.iso` — docelowa ścieżka lokalnego ISO po przejściu bramek. Obecnie plik nie istnieje.
- `uruchomienia/` — przyszłe logi lokalnego strażnika i konsoli szeregowej. Każde uruchomienie przewiduje nową prywatną kopię OVMF VARS w katalogu tymczasowym lokalnego przepływu.

Nowy profil QEMU ma `-accel kvm -m 2048 -smp 1`, dwa napędy pflash CODE (tylko do odczytu) i prywatne VARS, `-vga std -global VGA.vgamem_mb=64 -display sdl -serial stdio -monitor none`, urządzenia `virtio-keyboard-pci`, `virtio-mouse-pci`, `virtio-tablet-pci`, `-nic none`, `-drive media=cdrom,format=raw,readonly=on,file=...` i `-boot order=d`. Brak dysku gościa do zapisu. Konsola szeregowa będzie w pliku `*.obciazenie.log` istniejącego uruchamiacza. SDL pozostaje wyświetlaczem interaktywnym.

Uruchamianie przewidziano przez `uruchom_obciazenie.py --qemu` z `MemoryHigh=2816M`, `MemoryMax=3G`, `MemorySwapMax=256M`, `CPUQuota=300%` i limitem 86400 s dla pracy deweloperskiej. Istniejący strażnik zapewnia kontrolę PSI, scope, nadzór i reakcję na presję pamięci. `blokada_qemu.WylacznoscQemu(0)` odmawia współbieżnego uruchomienia. Próg `MemAvailable >= 4096 MiB` jest sprawdzany także bezpośrednio przed QEMU w chronionej scope, po utworzeniu VARS. Nie ma mechanizmu przełączenia akceleratora na TCG. To przepływ lokalny, bez autoryzacji lub markerów GPU.

## Pozostałe zależności GRUB

GRUB w Live ISO BRB występuje jako ładunek `/BOOT/INSTALLER/BOOTX64.EFI` oraz informacje licencyjne, a nie w obrazie FAT El Torito. Generator BRB.CFG zachowuje wpis instalatora z etykietami `installer.efi` i `installer.kernel`. Aktualny `jadro/gui/instalator.cpp` wykorzystuje je do zapisu ESP i kontroluje `grubenv`. Standalone GRUB ma konfigurację wyboru slotów A/B, potwierdzania i powrotu do poprzedniego slotu. Instalacja nadal zależy od GRUB. Nie wdrażano obsługi instalacji BRB.

## Weryfikacja offline i hosta

| Próba | Wynik |
|---|---|
| Audyt Git, zachowanie starych celów | Zgodny. `make -n runuefi-grub` i `make -n runuefi` dały identyczny wynik. |
| Czysta budowa lokalna | Początkowa próba ujawniła zależność od `testy/test_tapety_size.py`. Po uwzględnieniu `testy/` kompilacja jądra, aplikacji i EFI zakończyła się prawidłowo. |
| GCC/G++ 13 | W logu bieżącej kompilacji widoczne `/usr/bin/x86_64-linux-gnu-gcc-13` oraz `/usr/bin/x86_64-linux-gnu-g++-13`. Domyślny `g++` generatora w tej próbie również miał wersję 13.4.0. |
| Zależności przyrostowe Makefile | `make -n -W jadro/mm/pmm.cpp all`, analogiczne dla `programy/notatnik/notatnik.cpp`, `rozruch/brb/uefi/efi_main.cpp`, `obrazy/tapety/Kosmos.jpg` i `narzedzia/instalator/grub-embedded.cfg` wskazały właściwe ponowne kompilacje lub pakowanie. |
| Synchronizacja syntetyczna | Zmiana jednego źródła i usunięcie źródła wykryte, znacznik czasu drugiego źródła zachowany. |
| Granica obrazu | PASS, koniec efektywny `0xdd6000`, limit `0xe00000`, margines 172032 B. |
| Relokacje BRB | OK, 45 `R_X86_64_64`, 0 nierozwiązanych symboli. EFI 171008 B. |
| Walidacja ISO BRB | PASS, 42565632 B, jeden wpis El Torito UEFI, FAT12, dwa pliki, 19 plików modułów, 18 informacyjnych. |
| BSF i Ustawienia | Zgodność 12 plików czcionek/licencji i Ustawień. |
| Metadane wydania | **ODMOWA**, dwa znaleziska wymienione powyżej. Końcowa funkcja walidacji została ponownie wykonana na rzeczywistym kandydacie i również odmówiła. |
| W^X hosta | 124 sprawdzenia, 0 błędów, w tym aktualny ELF. |
| R1B hosta | PASS=201, FAIL=0, ELF i stripped ELF, metadane wejścia `0x11984a`, test PMM, skan instrukcji uprzywilejowanych PASS. |
| Limit pamięci | 4095 MiB odmowa, 4096 MiB dopuszczenie przez sam próg, 0 i brak `MemAvailable` odmowa. Syntetyczny spadek poniżej progu po skopiowaniu VARS odmówił przed wywołaniem QEMU, plik źródłowy VARS pozostał identyczny. |
| Profil QEMU | Wydruk argumentów i `make -n runuefi-brb`, z atrapą QEMU. Zero wywołań QEMU. |

Pierwsza próba testu W^X w piaskownicy zatrzymała się na ograniczeniu LeakSanitizer pod ptrace. Po zgodzie na sam test hosta poza piaskownicą oba testy zakończyły się kodem 0 z aktywnymi ASan/UBSan i wykrywaniem wycieków. Nie uruchomiono QEMU. Logi kompilacji, prób suchych i pierwszej próby hosta znajdują się w `workflow/weryfikacja/`.

Ograniczenia: pełna próba pozytywna nowej procedury i rzeczywista ponowna publikacja przy braku zmian pozostają niewykonane z powodu bramki wydania. Końcowy skrypt zawiera dopracowaną obsługę stanów budowy i pakowania; rzeczywisty kandydat powstał w poprzedniej iteracji tego skryptu, a końcową funkcję walidacji sprawdzono ponownie na jego bajtach. Weryfikacja przyrostowa obejmuje suche reguły i syntetyczną synchronizację. Nie potwierdzono sesji SDL/KVM, współdziałania rzeczywistych scope podczas QEMU ani rozruchu aktualnego ISO. Wynik hosta nie stanowi akceptacji natywnej.

## Integralność dowodów historycznych

Ponownie sprawdzono wszystkie wpisy w poniższych inwentarzach `sha256sum -c --quiet` (kod 0). Nie nadpisano żadnego historycznego artefaktu, raportu, kontraktu ani znacznika autoryzacji.

```text
e3063f308b11374772e51f0ee8e30268dbe6ecc0f70f74250aefacc8fd203c4c  6s5a-gpu-profile-aud-r/inwentarz-gpu-profile-aud-r.sha256 (163 wpisy)
5ffdb3604728d1ea8f1395c71c37ec6bda804f11e6eeaf1f4c9d01c36ff57601  6s5a-gpu-profile-r/finalizacja/inwentarz-finalizacji-kvm-gpu-2.sha256 (27 wpisów)
60645e5ebb5aa1bd1afb6b98e58e54fe26a33628f2c5e0b37f22485f3c3d4cb3  6s5a-gpu-native-wykonanie/inwentarz-etapu.sha256
```

Wynik `kvm-gpu-1` pozostaje ODRZUCONE, 0/7, G3/G5 niezweryfikowane, autoryzacja zużyta. `kvm-gpu-2` nie był uruchamiany, jego przestrzeń wykonawcza nie istnieje.

## Tożsamości SHA-256 artefaktów próbnych i narzędzi

```text
fe0eddcb9a81d5141728374de3f34b8dd9c5986abaab3bd9346229a8f608db83  budowa/system_operacyjny.bin
41ed6514437f218e64d517d3a18a5bbf7d5b0131dc348072299162664564a3a6  budowa/lokalne/system_operacyjny.bin
1e888e00ea053aecf076983f91474437b5d14b01ce558cf911360fdcd0b10fa7  budowa/lokalne/BursztynOS-BRB-Live-DEV.iso
6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736  budowa/.brb-build/uefi/brb-x64.efi
3adf8203fb81d1fe9b793a0738db896d85197ead1076d4990e8755f38a3c1b19  budowa/.installer-build/BOOTX64.EFI
391c4cf08b3032c16a9733e5becade6a4a1b7502bf21f8b2dc2bf4759b3a5a7a  budowa/lokalne/iso-brb6-manifest.json
36d11b73b0bbfc5d1488c4ba859630a79de305c0c8292d9d5f9e15db99c3d23e  budowa/lokalne/walidacja-iso6.json
89e31b3a7e96d3bfaafbd572c0c99a6592eec722537e9281c5c040d907b6b0a7  budowa/lokalne/release-inventory.json
ce54036f9c38831301bef29ecc26f99030204edaf82f244b58a5678f5e47c158  /usr/bin/x86_64-linux-gnu-gcc-13
83cacdccb44bd4eb233f4c004bd843c248a674aef165cfcd99a8275c67151e1c  /usr/bin/x86_64-linux-gnu-g++-13
0d362a7daf354c9b16cf6b257f6853a3e4e10b274de414060652b33d4e8f3730  /usr/share/OVMF/OVMF_CODE_4M.fd
5d2ac383371b408398accee7ec27c8c09ea5b74a0de0ceea6513388b15be5d1e  /usr/share/OVMF/OVMF_VARS_4M.fd
```

## Dokładny wykaz plików proponowanych do commitu po usunięciu blokady

1. `Makefile` — nowe cele i pomoc.
2. `narzedzia/brb/dev_workflow.py` — lokalna synchronizacja, budowa, pakowanie, walidacja i przygotowanie chronionego startu.
3. `narzedzia/verify_bsf_iso.py` — obsługa nazw podstawowych ISO BRB z istniejącego generatora mapowania; nadal porównywane są pełne skróty każdego oczekiwanego pliku.
4. `narzedzia/verifyreleasemetadata.py` — rozpoznanie ścieżki galerii BZP3 bez rozróżnienia wielkości liter, aby w ISO BRB zastosować ten sam istniejący parser i skaner metadanych. Żadne znaleziska ładunku GRUB nie są wyłączane.
5. `docs/brb/faza-6-s-5a-brb-dev-workflow.md` — niniejszy raport (jego SHA-256 podano osobno, aby uniknąć samoodniesienia).

```text
100c6087714f4cf45d017eb27ec8da7327db972fd9832d7abf75fb1a67a290a4  Makefile
d61b9d10a25901b4e5047245a9b9172eed2fbd67e1bd0a119158598682a803a6  narzedzia/brb/dev_workflow.py
7a400c46305961acdc81b69676b3758921b06f17392d73238894214289db9379  narzedzia/verify_bsf_iso.py
fc9b41f4db36cca552c7209557e14b9b93433cc39d0b6edcb8352c463cdabca2  narzedzia/verifyreleasemetadata.py
```

## Stan końcowy

QEMU 0, KVM 0, TCG 0; akceptacja natywna nieprzeprowadzona. Nie wykonano commitu, pushu ani nowej gałęzi. Fazy 6-S.5a i ZT-12 pozostają otwarte. Oczekuje decyzja właściciela dotycząca zgodnego ładunku GRUB. Żadne uruchomienie natywne nie zostało autoryzowane w ramach tego zadania.

**BLOCKED BRB-DEV-WORKFLOW**
