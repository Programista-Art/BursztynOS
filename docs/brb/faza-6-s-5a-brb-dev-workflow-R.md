# 6-S.5a — korekta lokalnej walidacji metadanych BRB (BRB-DEV-WORKFLOW-R)

**READY FOR COMMIT BRB-DEV-WORKFLOW-R** — 18 grudnia 2026 r.

## Baza i decyzja

Gałąź `feature/bootloader`, HEAD i `origin/feature/bootloader` = `f544385861f581c82749510bc746e8ac20462d51`. Na wejściu drzewo robocze zawierało pięć plików zgłoszonych w poprzednim etapie. Właściciel zaakceptował przeprowadzone sprawdzenia i upoważnił do ograniczonej lokalnej polityki metadanych. Poprzedni raport `docs/brb/faza-6-s-5a-brb-dev-workflow.md` zachowano bez zmian, razem z jego wynikiem BLOCKED. Korekta nie obejmuje zmian produkcyjnego jądra, algorytmów PMM/VMM, BRB, instalatora, sterowników, polityk GPU ani kontraktów natywnych.

## Przyczyna blokady i dowód pochodzenia

Rygorystyczny audyt `narzedzia/verifyreleasemetadata.py` zgłasza dokładnie dwa znaleziska `source-path` w pliku ISO `BOOT/INSTALLER/BOOTX64.EFI` (ścieżka bez początkowego `/` zgodnie z formatem raportu). Pełny SHA-256 ładunku EFI to `3adf8203fb81d1fe9b793a0738db896d85197ead1076d4990e8755f38a3c1b19`, rozmiar 4456448 B.

| Komponent GRUB | Przesunięcie w EFI | Odcisk w raporcie | Początek całego modułu w EFI | Przesunięcie w module | Długość fragmentu |
|---|---:|---|---:|---:|---:|
| `gcry_hwfeatures.mod` | 1839152 | `6be2ff4c458a3a3b` | 1838552 | 600 | 17 B |
| `pubkey.mod` | 3488493 | `d3dbb089a254c28e` | 3455448 | 33045 | 11 B |

Pełne tożsamości fragmentów i modułów:

```text
6be2ff4c458a3a3b660deb601c06b4171d64525c22fd9b3e50006acda5e6d4e9  fragment gcry_hwfeatures.mod
d3dbb089a254c28e9f9395fada290b381971998b2b31733f6220b1bbe1d108e8  fragment pubkey.mod
11a91f8a15e54b65257dc872acbc944f71f9e6295cbb5e9b3b190256c4474299  /usr/lib/grub/x86_64-efi/gcry_hwfeatures.mod
3d2ef613b6efc2216ebebf3e02a64da75e989ecf61d14eae2d5a2f1868f79362  /usr/lib/grub/x86_64-efi/pubkey.mod
```

Dowód z rzeczywistego ISO poprzedniej próby: niezależna ekstrakcja ładunku przez xorriso, zgodność pełnego SHA-256 z raportem skanera oraz ze zbudowanym wcześniej ładunkiem instalatora. Każdy z kompletnych zainstalowanych modułów (odpowiednio 2112 B i 56776 B) występuje w ładunku dokładnie raz jako identyczna sekwencja bajtów. W obrębie tych sekwencji odciski pełne i skrócone są zgodne z fragmentami zgłoszonymi przez skaner. `readelf -p .modname` identyfikuje odpowiednio moduły `gcry_hwfeatures` i `pubkey`. Oba są składnikami bibliotek i obsługi kryptograficznej GRUB, dostarczonymi przez pakiet `grub-efi-amd64-bin` (`2.14-2ubuntu1`, architektura amd64, pakiet źródłowy `grub2-unsigned` w tej samej wersji). Własność plików potwierdzono przez `dpkg-query -S`, a rejestr pakietów przez `dpkg-query -W`. Skróty MD5 plików są zgodne z `/var/lib/dpkg/info/grub-efi-amd64-bin.md5sums` (`e522f448fd2886a9e69d44faaf7330e7` i `1bfa393d69b0964fddfb67bb5eeb1428`). `dpkg -V grub-efi-amd64-bin grub-common` zwróciło 0 i pusty wynik. `grub-common` ma wersję `2.14-2ubuntu2.1`, pakiet źródłowy `grub2`; zainstalowane `grub-mkstandalone` ma SHA-256 `a92dc29cf358f40aad6aaaeb9995fd96d772bc1334934d44f7d4d6040aa239c0`.

Wynika z tego, że bajty wywołujące dwa konkretne znaleziska pochodzą z zainstalowanych komponentów GRUB, a ich lokalizacja w dostarczanym EFI jest jednoznaczna. Klasyfikacja `source-path` pochodzi z wyrażenia regularnego skanera. Dowód pochodzenia dotyczy fragmentów bajtów w module, bez przypisywania im znaczenia faktycznej ścieżki kompilacji Bursztyn OS. Surowe ciągi pozostają zredagowane zgodnie z dotychczasowym formatem audytu. Dowód `proweniencja.json` przechowuje pełne tożsamości, pozycje, własność pakietu i wynik kontroli pakietów.

## Rozdzielenie polityk

`iso-brb-live`, `runuefi-brb` i `runuefi-brb-argv` pozostają celami lokalnymi. Ich ISO występuje w `.brb-build/local-brb-dev/workflow/BursztynOS-BRB-Live-DEV.iso`, z etykietą woluminu `BURSZTYN_BRB_DEV` i plikiem `TYLKO-ROZWOJ.txt` wewnątrz ISO, informującym po polsku o statusie niezatwierdzonego wydania. `zbuduj_iso_brb6.py` otrzymał opcję `--lokalne-dev`, ograniczoną do konkretnego lokalnego drzewa i nazwy pliku. Domyślna ścieżka pakowania Fazy 6 zachowuje wcześniejszy wynik bajtowo (odtworzenie w katalogu testowym dało SHA-256 `1e888e00ea053aecf076983f91474437b5d14b01ce558cf911360fdcd0b10fa7`, identyczny z zachowanym ISO sprzed korekty).

Nowy moduł `narzedzia/brb/dev_metadata.py` realizuje wyłącznie politykę `BRB-DEV-METADANE-R1`. Przed lokalną publikacją i na każdym ponownym użyciu ISO:

1. Uruchamia istniejący skaner metadanych z jawnym `--brb-dev-iso9660`, bez `--report-only`, na rzeczywistym pliku ISO. Raport powstaje w świeżym katalogu tymczasowym. Oryginalne bajty trafiają do `release-inventory-dev-r.json` i pozostają bez zmian. Rzeczywisty kod wyjścia, SHA-256 skanera, raportu i ISO zapisuje oddzielnie `walidacja-metadanych-dev.json`.
2. Wymaga kodu 1 oraz dokładnie dwóch oczekiwanych obiektów `findings`, z identycznym `path`, `kind`, `offset`, `fingerprint`. Wymaga zgodnego SHA-256 ISO oraz poprawnych i spójnych `inventory` i `string_baseline`, w tym zgodnej liczby znalezisk ścieżek i wpisu ładunku instalatora z pełnym zatwierdzonym SHA-256.
3. Weryfikuje ograniczoną ścieżkę lokalną, etykietę deweloperską i treść wewnętrznego oznaczenia ISO. Ponownie ekstrahuje rzeczywisty ładunek EFI, sprawdza jego rozmiar i pełny SHA-256, wersję, architekturę i pochodzenie pakietu oraz własność i pełne SHA-256 obu zainstalowanych modułów. Porównuje kompletne moduły na wskazanych przesunięciach oraz pełne skróty dwóch fragmentów. Sprawdza też ponownie niezmienność ISO podczas audytu.
4. Zapisuje `DOPUSZCZONE-LOKALNIE` i `zatwierdzone_wydanie: false` wyłącznie po komplecie kontroli. Każda odmowa blokuje dalsze działanie lokalnego przepływu. Brak lub błąd raportu, nieoczekiwany kod, trzeci wpis, inny odcisk, inny plik lub zmieniona tożsamość GRUB prowadzą do odmowy. W trybie budowy kandydat jest przenoszony do ścieżki użytkowej dopiero po przejściu wszystkich bramek. Stan kompilacji i pakowania pozostaje oddzielny, a zmiana samej polityki pakowania nie wymaga wymuszonej pełnej rekompilacji.

Domyślna semantyka rygorystycznego skanera po przeglądzie bezpieczeństwa jest zgodna z wersją bazową. Wyjątek strukturalny BZP3 dotyczy dokładnie `boot/zdjecia.pak`, a inne warianty ścieżki są skanowane surowo. Obsługa kanonicznej ścieżki `/BOOT/ZDJECIA.PAK` została ograniczona do jawnego `--brb-dev-iso9660`, przekazywanego przez lokalną politykę i wymagającego nazwy oraz etykiety deweloperskiego ISO, jednoznacznego drzewa i niezależnej kontroli bajtów galerii z podstawowej przestrzeni ISO 9660. Zwykła receptura GRUB ISO nadal wywołuje rygorystyczny audyt bez tej opcji. Przed przeglądem rygorystyczna próba po skopiowaniu ISO pod nazwę `BursztynOS.iso` dała kod 1. Po przywróceniu semantyki domyślnej ponowny rygorystyczny audyt tego samego obrazu również zwrócił 1 i dokładnie oba historyczne znaleziska GRUB. Raport trybu jawnego BRB jest identyczny bajtowo z zachowanym raportem sprzed przeglądu. Funkcja lokalna odmawia dla nazwy wydania i ścieżek spoza przewidzianego przepływu. Wersja lokalna nie zawiera mechanizmu zatwierdzania wydania publicznego.

## Wyniki automatyczne i budowa

`python3 testy/test_brb_dev_metadata.py -v` — **12/12 OK przed przeglądem, 24/24 OK po przeglądzie**. Fikstury ISO budowano przy użyciu xorriso i rzeczywistego ładunku z `grub-mkstandalone` (ten sam SHA-256 co w produkującej go recepturze). Wykorzystywano rzeczywisty rygorystyczny skaner. Symulacje odczytu raportu obejmowały tylko awarie i niespójność raportu/proweniencji.

| Próba | Wynik |
|---|---|
| Dwa zweryfikowane wpisy — dopuszczenie lokalne | OK; kod audytu wydania 1, raport niezmieniony, wydanie niezatwierdzone |
| Dodatkowy `source-path` z takim samym odciskiem w innym pliku | Odmowa |
| Zmieniony odcisk w rzeczywistym EFI | Odmowa |
| Zmienione EFI z identycznym zestawem dwóch znalezisk | Odmowa |
| Syntetyczna ścieżka źródłowa Bursztyn OS w jądrze | Odmowa |
| Brak raportu, uszkodzony JSON, niepełny raport po wcześniejszym dopuszczeniu | Odmowa |
| Niepełny inwentarz audytu | Odmowa |
| Nieoczekiwany kod skanera 0 lub 2 | Odmowa |
| Brak weryfikacji pochodzenia modułu | Odmowa |
| Zmieniony zainstalowany moduł | Odmowa |
| Brak zgodnej etykiety lub oznaczenia deweloperskiego | Odmowa |
| Kopia pod nazwą wydania | Rygorystyczna odmowa i odmowa polityki lokalnej |

`python3 narzedzia/test_release_metadata.py -v` — **16/16 OK**, istniejący rygorystyczny zestaw, w tym mutacje galerii, diagnostyka, symbole, ścieżki i sekret w danych.

| Weryfikacja rzeczywistego przepływu | Wynik |
|---|---|
| `make iso-brb-live`, pełna budowa | PASS, GCC/G++ 13.4.0, jawne CC/CXX przekazane do `make -j1`; 1947 wejść źródłowych w końcowym stanie |
| Ponowna budowa z końcowymi wersjami polityki i skryptów | PASS, tożsame ISO i artefakty jądra |
| Ponowna próba bez zmian | PASS, pominięto kompilację i pakowanie, wszystkie bramki uruchomiono ponownie |
| Granica obrazu | PASS, `0xdd6000` przy limicie `0xe00000`, margines 172032 B |
| W^X i R1B | Zachowano wyniki 124/124 i 201/201 zaakceptowane przez właściciela, ELF i stripped ELF identyczne bajtowo z poprzednią próbą |
| Walidacja BRB ISO | PASS, 42567680 B, jeden wpis El Torito UEFI, FAT12 z BRB i BRB.CFG, 19 plików modułów, 19 informacyjnych |
| BRB EFI | SHA-256 zgodny z aktualnie zbudowanym EFI, 171008 B, 45 relokacji `R_X86_64_64`, 0 nierozwiązanych symboli |
| BSF i Ustawienia | Zgodne, 12 plików czcionek/licencji i Ustawienia |
| Rygorystyczne metadane rzeczywistego ISO | 42 pliki, dokładnie 2 znaleziska, kod 1 |
| Metadane lokalne | DOPUSZCZONE-LOKALNIE, wydanie niezatwierdzone |
| Domyślny tryb pakowania Fazy 6 | Odtworzone ISO identyczne bajtowo z wersją sprzed korekty, w izolowanym katalogu testowym |
| `make runuefi-brb` | Sucha próba z pułapką QEMU, prawidłowe wywołanie lokalnego przepływu |
| `make runuefi-brb-argv` | Rzeczywisty wydruk polecenia, KVM, 2048 MiB, 1 vCPU, OVMF, standard VGA, 64 MiB VGA, SDL, COM1, VirtIO klawiatura/mysz/tablet, ISO tylko do odczytu, brak zapisywalnego dysku gościa |
| `make runuefi-grub` | Sucha próba identyczna bajtowo z `make -n runuefi` |

Nie ma zależności od zwykłego ISO GRUB. W pełnym logu budowy nie występuje `grub-mkrescue`. Kompilacja odbywa się w `workflow/budowa`, a pakowanie używa jawnie bieżącego lokalnego pliku stripped ELF, bez użycia historycznego jądra 4C-S2. Instalator jest wytwarzany odrębną istniejącą recepturą standalone GRUB. Dotychczasowy profil strażnika, prywatne OVMF VARS oraz próg `MemAvailable >= 4096 MiB` pozostały zachowane. Historii wykonania natywnego i wcześniejszych dowodów nie modyfikowano.

## Tożsamości artefaktów i dowodów

Ścieżki poniżej względem `.brb-build/local-brb-dev/workflow/`.

```text
084724e1e719c5d88425665aad62876d67aff94d4f9265533a130f028a342ce5  BursztynOS-BRB-Live-DEV.iso
fe0eddcb9a81d5141728374de3f34b8dd9c5986abaab3bd9346229a8f608db83  budowa/system_operacyjny.bin
41ed6514437f218e64d517d3a18a5bbf7d5b0131dc348072299162664564a3a6  budowa/lokalne/system_operacyjny.bin
6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736  budowa/.brb-build/uefi/brb-x64.efi
3adf8203fb81d1fe9b793a0738db896d85197ead1076d4990e8755f38a3c1b19  budowa/.installer-build/BOOTX64.EFI
ffa3092541786c066b4121354ad0f81d84f6e3da26268546b0e1b3bd64e432e1  budowa/tapety.pak
daaeecbfcd8e1d085bf38a524a5e8a65801f6f287461272bae2a735418b50204  budowa/ustawienia.bin
653ab43aece945a2f85c2d23084f780d82413e1e2767798c5e1d72bf7ecf0e79  budowa/lokalne/iso-brb6-manifest.json
799d11395519157716716543a9a14c5d318e9a94b1771208959059bcd1a5204a  budowa/lokalne/walidacja-iso6.json
6f4f23c80770643094c5ff91e0938ebca29f9b4466d9a1ba5302f9b3b0595abf  budowa/lokalne/release-inventory-dev-r.json
6738bac2a742e120b7b3e31ab18b14328c1aa4a77d8935b8d0d0b0315fd8f5da  budowa/lokalne/walidacja-metadanych-dev.json
ba935b9f20d5deb2f1ca6687a5d01bd2ce751fbe19b9b3d2b5e01b63eb4d2acd  budowa.json
ba935b9f20d5deb2f1ca6687a5d01bd2ce751fbe19b9b3d2b5e01b63eb4d2acd  pakowanie.json
bc2db06adb8f7ec983d6856cd79e826451b27843fbce871b9127f1ba1f50c0bd  zrodla.json
3b1abc384bb4dea806cdd4440263c7b83350e48d1c38696f29006908f8aef363  weryfikacja/korekta-r/proweniencja.json
6f4f23c80770643094c5ff91e0938ebca29f9b4466d9a1ba5302f9b3b0595abf  weryfikacja/korekta-r/rygorystyczny-po-zmianie-nazwy.json
290536036a402dee17b19bbcfc385b2825eed6d411a8390fed012937b920b68b  weryfikacja/korekta-r/testy-metadanych-r2.log
a7f958ba6f6f710e539866a3aaca13bd351cf95196c0050efa2996543acae0e0  weryfikacja/korekta-r/testy-wydania.log
d61a847f2c9ad3f49d5d0b36303cf0d5ecda962b7a52524c7a6640a2869aa4c6  weryfikacja/korekta-r/budowa.log
e24472af92a39460c384a67310c0da1c0b9291d1f9084f483b9da7b50596a0ca  weryfikacja/korekta-r/budowa-koncowa.log
52fbb70c96efac12203161e9d1296de30047523f29d3bddaaa816a323cc100f3  weryfikacja/korekta-r/budowa-przyrostowa.log
```

Kompilatory hosta (wersja 13.4.0):

```text
ce54036f9c38831301bef29ecc26f99030204edaf82f244b58a5678f5e47c158  /usr/bin/x86_64-linux-gnu-gcc-13
83cacdccb44bd4eb233f4c004bd843c248a674aef165cfcd99a8275c67151e1c  /usr/bin/x86_64-linux-gnu-g++-13
```

## Integralność historii

Zachowano poprzednie próbne ISO i trzy raporty w `workflow/weryfikacja/korekta-r/przed/` z identycznymi tożsamościami. Pierwotny `budowa/lokalne/release-inventory.json` pozostaje bez zmian, a bieżący rygorystyczny raport zapisano osobno. SHA-256 pierwotnego raportu tekstowego: `cb288e873008c7b4ca82f30bfb6858af3ba987ed25a7495d9959107d4b2f49ef`.

```text
1e888e00ea053aecf076983f91474437b5d14b01ce558cf911360fdcd0b10fa7  przed/BursztynOS-BRB-Live-DEV.iso
391c4cf08b3032c16a9733e5becade6a4a1b7502bf21f8b2dc2bf4759b3a5a7a  przed/iso-brb6-manifest.json
36d11b73b0bbfc5d1488c4ba859630a79de305c0c8292d9d5f9e15db99c3d23e  przed/walidacja-iso6.json
89e31b3a7e96d3bfaafbd572c0c99a6592eec722537e9281c5c040d907b6b0a7  przed/release-inventory.json
```

Przed i po budowie wszystkie wpisy w trzech historycznych inwentarzach przeszły `sha256sum -c --quiet` (kod 0). Ich pełne skróty:

```text
e3063f308b11374772e51f0ee8e30268dbe6ecc0f70f74250aefacc8fd203c4c  6s5a-gpu-profile-aud-r/inwentarz-gpu-profile-aud-r.sha256 (163 wpisy)
5ffdb3604728d1ea8f1395c71c37ec6bda804f11e6eeaf1f4c9d01c36ff57601  6s5a-gpu-profile-r/finalizacja/inwentarz-finalizacji-kvm-gpu-2.sha256 (27 wpisów)
60645e5ebb5aa1bd1afb6b98e58e54fe26a33628f2c5e0b37f22485f3c3d4cb3  6s5a-gpu-native-wykonanie/inwentarz-etapu.sha256
```

## Dokładny spis plików proponowanych do commitu

Łącznie dziewięć plików, z wliczeniem pięciu z poprzedniego etapu. Wszystkie pozostają w drzewie roboczym do decyzji właściciela.

```text
100c6087714f4cf45d017eb27ec8da7327db972fd9832d7abf75fb1a67a290a4  Makefile
3aba0ad3a088dbf0ea52336c25829eb24212451ad20ecd392e26ea695bfe6a3b  narzedzia/brb/dev_workflow.py
d0e6b10c6dd509cef1e663c3f734c28e975633fff4323a5b2252c28cb5815f05  narzedzia/brb/dev_metadata.py
9132b0a902f85148743cd8bd19b16dc4948bf395234f895710ff6053a8e88ec1  narzedzia/brb/zbuduj_iso_brb6.py
cbef49d029d01cc1765285e1b63a69570130ee0a801931859aed1c8cd7bb34fb  narzedzia/verify_bsf_iso.py
5462fc897546e9103fb2c23851eb17877f65a06a5d9278ef181b048b04333a7f  narzedzia/verifyreleasemetadata.py
09284fc2c2c419c1edd208c225ab7d8331136db024b932fbd2a8c8e752c48b96  testy/test_brb_dev_metadata.py
cb288e873008c7b4ca82f30bfb6858af3ba987ed25a7495d9959107d4b2f49ef  docs/brb/faza-6-s-5a-brb-dev-workflow.md
```

Dziewiąty plik to `docs/brb/faza-6-s-5a-brb-dev-workflow-R.md`, czyli niniejszy raport. Jego SHA-256 podano osobno, aby uniknąć samoodniesienia. Pliki z `.brb-build/` są lokalnymi artefaktami i dowodami, poza listą do commitu. `git diff --check` zakończył się pomyślnie.

## Skupiony przegląd bezpieczeństwa przed commitem

Globalne `rel.lower() == 'boot/zdjecia.pak'` nie jest równoważne pierwotnemu warunkowi. Pozwalało dowolnemu wariantowi wielkości liter skorzystać z istniejącego wyłączenia regionów pikseli BZP3, również poza zamierzonym lokalnym BRB. Przywrócono dokładny historyczny warunek `rel == 'boot/zdjecia.pak'` z kontrolą sygnatury BZP3. W trybie domyślnym nie wprowadzono nowych wyjątków ani warunków akceptacji. W szczególności duża lub mieszana nazwa jest nadal skanowana surowo.

Jawny tryb `--brb-dev-iso9660` jest ograniczony do następujących warunków:

- Nazwa `BursztynOS-BRB-Live-DEV.iso`, wolumin `BURSZTYN_BRB_DEV`, plik ISO oraz brak `--report-only`. Lokalny uruchamiacz dodatkowo weryfikuje ograniczoną ścieżkę i wewnętrzny znacznik deweloperski.
- Odczyt podstawowego drzewa ISO 9660 z istniejącego parsera BRB, odmowa zduplikowanych nazw po porównaniu bez uwzględnienia wielkości liter oraz wymaganie dokładnie kanonicznej ścieżki galerii `/BOOT/ZDJECIA.PAK`, jeśli występuje. Skrót oblicza się z bajtów pliku wskazanych przez to drzewo, z kontrolą zakresu obrazu.
- W wyodrębnionym drzewie wymagany jest dokładnie ten sam jednoznaczny zwykły plik, bez dowiązania symbolicznego. Mieszana wielkość liter, aliasy, brak pliku i konflikty są odrzucane (`gallery-path-ambiguous`). Rozbieżność zawartości wynikająca np. z mapowania Rock Ridge powoduje `gallery-identity-mismatch`. W obu przypadkach dostępna zawartość jest skanowana surowo.
- Wyłącznie zgodne bajty kanonicznej galerii trafiają do istniejącego `galeria_skaner.skanuj`. Zły nagłówek, integralność tabeli, układ zakresów, CRC, nadmiarowe dane, niedozwolone typy wpisów i duplikaty nazw są rozliczane przez istniejący parser. Niepoprawny kontener jest skanowany surowo, niepoprawny wpis jest raportowany i skanowany w całości. Nagłówek, tabela i metadane obrazów są nadal skanowane. W zagnieżdżonym obrazie FAT tryb BRB nie dziedziczy wyjątku galerii.

Przegląd dotyczył zakresu nowego wyjątku i zachowania istniejącego parsera. Nie przeprojektowywano walidatorów obrazów. Dotychczasowa strukturalna identyfikacja regionów pikseli nadal pomija je przy skanie tekstowym, w tym PNG IDAT bez pełnego dekodowania strumienia. Nie stanowi to dowodu braku dowolnych danych ukrytych w regionach uznanych przez istniejącą politykę za piksele. Nowy tryb ogranicza to istniejące zachowanie do rzeczywistej kanonicznej galerii lokalnego BRB. Nie rozszerza go na ścieżki wydania, aliasy ani inne pliki.

### Regresje przeglądu

Końcowy zestaw `testy/test_brb_dev_metadata.py` przeszedł **24/24**, a istniejący `narzedzia/test_release_metadata.py` przeszedł **16/16**. Fikstury obejmują rzeczywiste ISO tworzone przez xorriso oraz rzeczywisty EFI GRUB w zestawie testowym. W szczególności:

| Kontrola | Wynik |
|---|---|
| `boot/zdjecia.pak` w trybie historycznym | Istniejące rozpoznanie BZP3, zachowana semantyka |
| `BOOT/ZDJECIA.PAK` domyślnie | Surowy skan, kontrolny `source-path` wykryty |
| `BOOT/ZDJECIA.PAK` w trybie jawnym | Wyjątek tylko dla zgodnego pliku; dwa znaleziska GRUB nadal raportowane |
| Niespodziewana mieszana wielkość liter | Surowy skan, odmowa w trybie BRB |
| Powtórzone nazwy w podstawowej przestrzeni i aliasy po ekstrakcji | Odmowa |
| Podmiana Rock Ridge przy niezmienionej nazwie podstawowej | `gallery-identity-mismatch`, surowy skan i odmowa |
| Uszkodzone kontenery, duplikaty wpisów, niewłaściwy typ wpisu lub obraz, brak sygnatury, dane za końcem kontenera | Odmowa, kontrolna ścieżka wykryta |
| PNG tEXt, JPEG COM, inny plik BZP3 i nieoczekiwana galeria wewnątrz FAT | Znaleziska `source-path`, odmowa |
| Rygorystyczny audyt po zmianie nazwy na wydanie | Odmowa; jawny tryb BRB również niedostępny dla nazwy wydania |
| BSF, oba tryby, ttf/otf/ttc/otc, licencje, dokument źródłowy, Ustawienia | Zgodne dane przechodzą; każda pojedyncza zmiana lub brak powoduje odmowę (28 negatywnych kombinacji) |
| Kolizja nazw BSF po mapowaniu na ISO 9660, nawet przy identycznej zawartości | Odmowa w trybie BRB; rozróżniane nazwy historyczne zachowują zgodność |

`verify_bsf_iso.py` nadal pobiera ten sam wykaz przez `bsf_release_assets.assets(root)`, obejmuje pełny SHA-256 każdego wskazanego pliku czcionki, licencji, dokumentu źródłowego i `ustawienia.bin`, używa równoważnego przypisania rozszerzeń do katalogów i wymaga powodzenia ekstrakcji. Zmiana dotyczy ekstrakcji i jawnego mapowania nazw, z dodatkowym sprawdzeniem kolizji w trybie BRB. Rzeczywiste istniejące ISO przeszło finalny weryfikator BSF oraz niezależną walidację BRB.

Na rzeczywistym ISO o niezmienionym SHA-256 `084724e1e719c5d88425665aad62876d67aff94d4f9265533a130f028a342ce5` oba tryby rygorystycznego skanera zwróciły 1 i dokładnie oba znaleziska GRUB. Tryb domyślny nie zawiera wpisu `gallery` dla `BOOT/ZDJECIA.PAK`, a tryb jawny raportuje 16 wpisów, 18 regionów i 14197 B skanowanych regionów. Ponowne wywołanie pełnej lokalnej polityki na tym pliku zakończyło się `DOPUSZCZONE-LOKALNIE`, z `zatwierdzone_wydanie: false`. Nie przeprowadzano ponownego budowania ISO ani artefaktów diagnostycznych; stan kompilacji i pakowania pozostawiono jako dowód wcześniejszej rzeczywistej budowy. Kolejne wywołanie Make uwzględni zmianę narzędzi. W czasie przeglądu nie wykonywano startu QEMU, nie wykonano także żadnej operacji Git zmieniającej commit lub gałąź.

Przed aktualizacją raportu i decyzji zachowano poprzednią wersję w `workflow/weryfikacja/przeglad-bezpieczenstwa/przed/`. Końcowe dowody przeglądu (ścieżki względem `workflow/weryfikacja/przeglad-bezpieczenstwa/`):

```text
4edacb8cb10ed1a4e5c2c94585619c3f7737ceb8316f365c0bcb1b95d9f4936d  domyslny.json
6f4f23c80770643094c5ff91e0938ebca29f9b4466d9a1ba5302f9b3b0595abf  brb.json
7d1ee46a4718dd514cb8c238de8a4cf2558c3425d5b5b8526ac130f0a60ac0a6  testy-ostateczne.log
350fc24a2681f305378f991b9585af4bc0b49a7418615c4430d1bbda0ce0b56a  testy-wydania.log
799d11395519157716716543a9a14c5d318e9a94b1771208959059bcd1a5204a  walidacja-iso6.json
```

Wszystkie trzy historyczne inwentarze ponownie zweryfikowane bez błędów. Wykaz nadal obejmuje dziewięć plików. Przegląd po korekcie: **READY FOR COMMIT BRB-DEV-WORKFLOW-R**.

## Polecenia właściciela i ograniczenia

```sh
make iso-brb-live
make runuefi-brb-argv
python3 testy/test_brb_dev_metadata.py -v
python3 narzedzia/test_release_metadata.py -v
```

Po odrębnej decyzji o uruchomieniu lokalnej maszyny:

```sh
make runuefi-brb
# Dotychczasowy przepływ GRUB:
make runuefi-grub
```

Zmiana ładunku EFI, wersji lub modułów GRUB wymaga ponownego potwierdzenia tożsamości i pochodzenia dwóch wyjątków przed lokalnym dopuszczeniem. Instalacja nadal opiera się na ładunku GRUB; obsługa instalowania przez BRB nie była przedmiotem zadania. Rygorystyczna bramka publicznego wydania nadal odmawia dla tego lokalnego ISO. Utrzymano istniejące ograniczenia W^X, R1B, granicy obrazu i ochrony własności pamięci. Wynik budowy i przebieg testów offline nie stanowią akceptacji natywnej. Rzeczywisty start SDL/KVM pozostaje niewykonany. Nie tworzono autoryzacji przyszłej sesji `kvm-gpu-2` ani jej przestrzeni wykonawczej.

Uruchomienia QEMU, KVM i TCG: **0**. Commitów, pushy i nowych gałęzi: **0**. Fazy 6-S.5a i ZT-12 pozostają otwarte. Oczekuje decyzja właściciela o commicie.

**READY FOR COMMIT BRB-DEV-WORKFLOW-R**
