# Faza 6-S.5a-GPU-G4-PREP — odmowa SET_SCANOUT i własność backingu

Data 18.12.2026. Przygotowanie offline projektu `kvm-gpu-f1`. Uruchomienia QEMU, KVM i TCG: 0. Akceptacja natywna G4 pozostaje niewykonana. Autoryzacja przyszłej sesji nie została udzielona.

## 1. Baza i integralność

Gałąź `feature/bootloader`, HEAD i `origin/feature/bootloader` = `62b98c57066b9f9b1bc37860707ed1f2dafea4b4`. Drzewo było czyste na wejściu. Rodzic `563b4a60f028800d5161687884080e20d7cb2e85`. Jedyny plik najnowszego commitu to `docs/brb/faza-6-s-5a-gpu-native-2.md`, SHA-256 `d98320670fc3e6b7f0dbf4f7c7588b033d59ea1437603e0df20b1d96f335eec0`. Treść zgodna z Git. Sprawdzono także 7/7 plików AUD-R i 9/9 BRB-DEV-WORKFLOW-R wg zatwierdzonych skrótów oraz brak różnic produkcji (`jadro`, `sterowniki`, `rozruch`) i nakładki GPU1-R od `1194f58ba0dd881dc42a66b2725fb75343bbf535`.

| Historyczna sesja | Zachowany werdykt | Autoryzacja |
|---|---|---|
| `kvm-gpu-1` | ODRZUCONE, 0/7, G3/G5 niezweryfikowane | zużyta, 0 ponowień |
| `kvm-gpu-2` | AKCEPTACJA-NATYWNA, 7/7, 332 spełnione kontrole, G3 i G5 potwierdzone | zużyta, 0 ponowień |

Sprawdzono każdy z 301 wpisów końcowego inwentarza `kvm-gpu-2`, SHA-256 `ac15e95314fe58fe8a60112ace4be120c7134482f961b65b3c0b50b45ad70e4e`, pod właściwym katalogiem wykonania. Znaczniki i pliki autoryzacji objęte inwentarzami końcowymi mają zgodne tożsamości. Kontrola historii powtarza metodę R4 (pliki repozytorium z właściwych blobów Git).

| Inwentarz historyczny | Liczba wpisów | Weryfikacja |
|---|---:|---|
| GPU-NATIVE-PREP | 192 | zgodny |
| GPU-NATIVE-ADAPTER | 794 | zgodny |
| GPU-DESKTOP-OWN-R | 9307 | zgodny |
| GPU-MODESET-R | 3418 | zgodny |
| GPU-NATIVE-FINAL | 4724 | zgodny |
| GPU-PROFILE-R | 212 | zgodny |
| GPU-PROFILE-AUD-R | 163 | zgodny |
| zablokowana finalizacja | 27 | zgodny |
| finalizacja `kvm-gpu-1` | 382 | zgodny |
| dossier i dowody końcowe `kvm-gpu-1` | 6 + 33 | zgodne |
| etap wykonania `kvm-gpu-1` | 65 | zgodny |

Historyczny inwentarz wykonania (104 wpisy) zachowuje udokumentowane R4 trzy różnice systemowe i dwie różnice współdzielonych ścieżek EFI. Referencje odzyskane w R4 zweryfikowano jako tylko do odczytu. Raporty R3 i R4 oraz 12 śledzonych raportów GPU przed dodaniem niniejszego raportu zgodne ze skrótami historycznymi lub właściwymi blobami. Sprawdzono ponadto 6/6 skrótów z `GPU-SAFE/prod-nakladka.sha256` względem commita `48f0f8d114ad8d83c3ef358d864937f36e7d2111`. Żadna decyzja nie była ponownie wydawana.

| GPU1-R, zachowane wejścia | SHA-256 |
|---|---|
| ELF | `58519fb8b733ea507128383351d69065a99455cd0fefe14bf1eac6d590d8ff0b` |
| stripped | `460cc88a06d49db2d79f340fe4a55efad118699593f285a2e59a77920a1dc7a2` |
| ISO | `9adf37931b816dfea7703a76942f1894674e4b7c5a00a9f6b34f918e1b6be69e` |
| układ GPU1-R (plik) | `7d167a157ab99a562502e5fdc553d0cd6cc487b6428f56eb08b845c282cb1510` |
| odzyskany BRB EFI | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` |
| odzyskany instalator EFI | `30d596b7fe3eebab917da381edff280744b14854d573b226ef421721b8b2a06e` |
| polityka v5 (kanonicznie) | `1eccd5f20870c22cb6d6ef69db28a8c6caadb1373a63bd912beb82e1c428cc04` |
| polityka v4 (kanonicznie) | `b15e4380a497fec3d9cb645250449865f9a8154850bc1db1d12b6036dcffada4` |
| polityka v3 (kanonicznie) | `b829f597730caaec791e5730af151d961068358c41e6430a82e1e34fc6e20538` |
| adapter gpu-adapter-3 (źródło) | `2f2d51402a3a9eb1abb5467c5260fd38f2e5edebc7cd3edc8f17512fc87fc84d` |

Dowody etapu znajdują się w `.brb-build/6s5a-gpu-g4-prep/`. `historia-przed.log`, `historia-po.log` i `raporty-historyczne.sha256` dokumentują weryfikację.

## 2. Odzyskany kontrakt G4

Źródła wymagań to GPU-SAFE §3–5 i §9, GPU-NATIVE-PREP §3–7 oraz wcześniejszy plan `6s5a-kvm3-v6-resume/plany/plan-scenariusza-virtio-gpu.md`. G4 odpowiada odrzuceniu SET_SCANOUT nowego zasobu B i zachowaniu poprzednio opublikowanego A. W wariancie bezpośrednim `virtio_gpu_setup_framebuffer` (kod produkcyjny, krok 6/7) wywołuje `virtio_gpu_cmd_set_scanout` przed przeniesieniem pól `old_*` i publikacją nowego zasobu w kroku 8. Poniższe wymagania są skutkiem tej kolejności.

| Przebieg | Wymagana własność i wynik |
|---|---|
| Jawna odmowa SET_SCANOUT B, kolejka spójna | Stary A pozostaje opublikowany, jego backing i kursor są zajęte. SET_SCANOUT zwraca `false`; sprzątanie B wykonuje DETACH z fence, best effort UNREF i rozstrzygnięcie. Po poprawnym DETACH i sukcesie PMM backing B jest zwolniony raz. Cały modeset zwraca `false`. |
| Nierozstrzygnięte zakończenie SET_SCANOUT B | Urządzenie mogło wykonać B. Pola A zachowują własność A, backing B pozostaje w rekordzie `DOSTEP_MOZLIWY`, jeśli brak potwierdzenia zakończenia dostępu. Przy błędzie kolejki komendy naprawcze nie są skutecznie wysyłane. Retencja blokuje nową alokację i ponowne użycie id. |
| DETACH B nierozstrzygnięty albo odrzucony | Zatrzymanie B według GPU-SAFE, nawet gdy UNREF zwróci odpowiedź pozytywną. |
| PMM odmawia po potwierdzonym DETACH | `ODMOWA_PMM`, terminalny rekord, bez ponawiania zwolnienia. Osobny przypadek f4. |

Wymagany dowód kolejności jest oparty na surowym zakończeniu polecenia controlq, rzeczywistym `used_len`, echu fence ATTACH i DETACH, śladzie rozstrzygnięć oraz obu bitmapach PMM. Własność fizyczna A i B jest sprawdzana dla każdej ramki. Potwierdzenie zatrzymania maszyny jest wyłącznie warunkiem przechwycenia.

| Powiązana ścieżka | Zakres |
|---|---|
| WZ | Przygotowanie `prepare_only` i zwykłe wycofanie przed próbą SET_SCANOUT, zaakceptowane w kvm-gpu-2. |
| G3 | Udane przełączenie i potwierdzony DETACH starego A, zaakceptowane w kvm-gpu-2. |
| G5 | Potwierdzony reset przed zwolnieniem, zaakceptowany w kvm-gpu-2. |
| F-DMA | Oddzielna ścieżka ogólnej pamięci DMA/kolejek, zaakceptowany `fail-FDMA-2`; odrzucenie `fail-FDMA-1` pozostaje historyczne. |

## 3. Projekt pojedynczego wstrzyknięcia

Projekt wybiera kontrolowaną nieprawidłową szerokość prostokąta SET_SCANOUT na granicy bufora żądania DMA, następnie zupełnie rzeczywistą odpowiedź urządzenia na granicy `virtio_gpu_finish_completion_locked`. To decyzja projektowa do oceny właściciela przy akceptacji narzędzi. Wybór pozwala uniknąć sytuacji, w której urządzenie wykonałoby poprawne przełączenie, a diagnostyka dopiero później podmieniłaby jego odpowiedź.

- Po początkowej pełnej klatce A kończymy stan inicjalizacji prezentacji przez istniejące `PrezentacjaStartu::zakoncz_inicjalizacje()`. Bez tego `virtio_gpu_setup_framebuffer` przed aktywacją pulpitu odroczyłoby SET_SCANOUT (tak jak w GPU1-R).
- Dokładnie jedno wywołanie `virtio_gpu_setup_framebuffer(drv, 1024, 768, false)`, B inne niż A. Po sprawdzeniu poprawnego typu, tożsamości i geometrii oraz jednorazowego uzbrojenia diagnostyka zmienia szerokość 1024 na 1025 w kopii polecenia DMA bezpośrednio przed `virtqueue_submit`. Pozostałe bajty są identyczne. Uzbrojenie zostaje skasowane, licznik wynosi 1.
- QEMU zwraca błąd `ERR_INVALID_PARAMETER` (`0x1205`) jako surowe zakończenie urządzenia. Zachowane są pierwotna i wysłana geometria, tożsamość zasobu B oraz surowe pola zakończenia, przed walidacją produkcyjną.
- W przypiętej instalacji QEMU `1:10.2.1+ds-1ubuntu3.4` odczytano moduł `hw-display-virtio-gpu.so` (SHA-256 `375a075bc46dd91b40886351ff9d6e9e34f7d180b488208b0737729417a27cdc`). `virtio_gpu_simple_process_cmd` pod `b8d1` wywołuje funkcję pod `ac70`, która porównuje szerokość zasobu z szerokością prostokąta. Przy przewyższeniu następuje skok z `acd4` do `ae50`, gdzie `ae5d` ustawia `0x1205`; ścieżka poprzedza zapis stanu scanoutu pod `acf9`. Dowód binarny w `qemu-gpu-disasm.txt` i `qemu-scanout-disasm.txt`. QEMU nie uruchamiano.
- Wywołanie produkcyjne rozpoznaje odmowę; obserwacja `G4-odmowa` odbywa się w istniejącej gałęzi błędu przed DETACH, a `G4-po` po powrocie z `setup_framebuffer`. Nie ma ponowienia, resetu ani późniejszej aktywacji pulpitu w udanym przebiegu scenariusza.

Przyczyna jest kontrolowana, odpowiedź jest rzeczywistą odpowiedzią urządzenia. Zasięg ogranicza się do testu jawnego odrzucenia. Tożsamość scanoutu jest rekonstruowana z początkowej poprawnej komendy A, surowej odmowy B, niezmienionego stanu właściciela i sprawdzonej gałęzi błędu QEMU; używane zapytania QMP przekazują tożsamość kontrolera, bez identyfikatora bieżącego zasobu scanoutu. Nierozstrzygnięte zakończenie, niepotwierdzony reset i odmowa PMM mają osobne projekty f2–f4; ich natywne dowody pozostają otwarte. Bez obserwacji urządzenia z przyszłej sesji natywnej opis zachowania QEMU pozostaje wnioskiem statycznym z modułu.

## 4. Wymagania obserwacji i polityka

Plan trzech okien przed aktywacją pulpitu; `GPU-G4`, kod scenariusza 2, ten sam rozmiar rekordu v2 (19016 B, zdarzenie 96 B), odrębne słowa 34–46, których GPU1-R nie używa do celów G4. Haki obserwacji z GPU1-R są włączane wyłącznie w świeżej kopii, bez zmian historycznych plików.

| Okno | Dowód |
|---|---|
| `G4-przed` | Początkowa udana publikacja A, ATTACH A oraz kursora z fence, `g_gpu_drivers`, obie mapy PMM, aktywne QMP 1af4:1050. Flaga zakończenia inicjalizacji prezentacji potwierdzona. |
| `G4-odmowa` | CREATE/ATTACH B; surowe zakończenie SET_SCANOUT B (typ `0x1205`, długość 24, brak fence dla tej komendy); oryginalny i wysłany prostokąt. Tożsamość backingu B z produkcyjnej gałęzi sprzątania (VA, liczba stron), zakresy alokacji, A i B w bitmapach zajęte. Brak DETACH/zwolnienia do tego punktu. |
| `G4-po` | Potwierdzenie DETACH B z właściwym fence, UNREF B, rozstrzygnięcie B i jedno zwolnienie jego zakresów, B wolny, A/kursor zajęte. Zwrócono `false`, A nadal aktywny w sterowniku, brak zmian tożsamości A, brak ponowień lub resetu. |

Polityka `POLITYKA_GPU_G4_6S5A_PROJEKT_v1` w `narzedzia/brb/gpu_g4_6s5a.py` jest odrębnym projektem. Wymaga narastającego spójnego śladu, poprawnej tożsamości rekordu, surowych długości i typów odpowiedzi, niezależnej klasyfikacji fence, zgodności zakresów fizycznych alokacji/zwolnienia, rozłączności backingów, poprawnego wyniku PMM oraz tożsamości PCI/VirtIO. Sprawdza wczesne i późniejsze surowe QMP. Dane COM1 są pomocnicze. Wszystkie okna muszą wykazać spójne surowe rejestry przed i po zatrzymaniu, `IF=0`, `CPL=0`, rzeczywiste powiązanie stosu z obserwacją, ELF/CFI i translację przez CR3 z tej migawki, zgodnie z mechanizmami V6-OBS-R. FAIL-AUD-R definiuje `mapa_bitowa` bit 1 = wolna i `mapa_dostepnosci` bit 1 = zarządzana, LSB-first; wolne ⊆ zarządzane. Sam bit 0 nie stanowi dowodu własności.

Brak danych daje `NIEKOMPLETNE`, jawna sprzeczność daje `ODRZUCONE`. W szczególności nieudokumentowane zakończenie nie autoryzuje zwolnienia. Predykat bez kontekstu może zwrócić `PREDYKAT-SPELNIONY`; pełne dossier syntetyczne przez tę politykę maksymalnie `AKCEPTACJA-TESTOWA`. Tryb natywny jest zablokowany bezwarunkowo w projekcie. Przyszła finalizacja musi zatwierdzić adaptację ogólnej pętli obserwacji gpu-adapter-3, odrębny zapis dossier G4 i bramkę wykonania z kontraktem oraz konsumowaniem autoryzacji. Ten krok nie uruchamia istniejącego adaptera jako runnera.

## 5. Weryfikacja hostowa

Kompilator GCC/G++ 13, ASan/UBSan, dzielona receptura Makefile, chroniony uruchamiacz `MemoryHigh=768M`, `MemoryMax=1G`, `MemorySwapMax=0`, sekwencyjnie. W pierwszej pełnej regresji VirtIO-PCI 239 wykonanych przypadków, 239 PASS, 0 FAIL, jeden warunkowo niewykonany. Następnie skompilowano ponownie jednostkę testową z dodatkowym przypadkiem retencji; cztery nowe przypadki G4/WZ przeszły. Maksimum pamięci kompilacji jednostki testowej 530 MiB w scope. Testy hostowe używają rzeczywistego kodu sterownika z modelowaną kolejką urządzenia i niezależną wyrocznią zasobów/stron. Fizyczne PMM natywnego gościa oraz rzeczywisty scanout pod QEMU pozostają przedmiotem przyszłej sesji.

| Test | Wynik |
|---|---|
| `test_gpu_g4_odmowa_scanout` | PASS, jeden SET_SCANOUT odrzucony, A zachowany, B zwolniony po DETACH; 768 stron B, bez naruszeń |
| `test_gpu_g4_scanout_bez_odpowiedzi` | PASS, urządzenie modelowe wykonało B bez odpowiedzi; A i B zachowane, rekord `DOSTEP_MOZLIWY`, brak nowej zmiany |
| `test_gpu_g4_wz_bez_odmowy` | PASS, zwykłe wycofanie bez SET_SCANOUT |
| `test_gpu_g4_retencja_blokuje_id` | PASS, jawne odmowy SET_SCANOUT i DETACH, sprawna kolejka; retencja blokuje ponowne CREATE/ATTACH |
| `test_gpu_g4_iniekcja_host.cpp` | PASS, porównanie wszystkich bajtów komendy, obcy zasób i obcięte żądanie bez wstrzyknięcia, brak drugiej iniekcji |
| `test_6s5a_gpu_g4_prep.py` | 17 testów jednostkowych/integracyjnych; test pełnej syntetycznej ścieżki B używa rzeczywistego odczytu przez atrapę QMP, zrzutu stosu i oceny K1–K5; próby braków i sprzeczności oraz blokada trybu natywnego |

| Mutant produkcyjnego źródła w izolowanej kopii | Wynik |
|---|---|
| M1 ignorowanie odmowy | WYKRYTY |
| M2 zwolnienie bez potwierdzenia | WYKRYTY |
| M3 pominięcie blokady retencji | WYKRYTY po uzupełnieniu testu (pierwszy wariant przeżył, ponieważ `has_error` niezależnie blokował kolejne komendy) |
| M4 pominięcie DETACH | WYKRYTY |

Zmiany danych w testach polityki obejmują m.in. odpowiedź OK w miejsce błędu, brak surowego zakończenia, obciętą odpowiedź, obcy fence, zajętą ramkę zwolnionego B, obcą tożsamość, dwie iniekcje, rekord GPU1, brak mapy, brak punktu, zmianę prefiksu śladu, brak stosu, rozdźwięk rejestrów i brak wczesnej tożsamości VirtIO. Wyniki znajdują się w katalogu dowodów. W badanym zakresie nie wykazano nowej wady materialnej źródeł produkcyjnych.

## 6. Artefakt diagnostyczny

Pierwsza izolowana budowa `artefakt/` przeszła bramki statyczne, lecz oznaczono ją `NIEWAZNY.txt`: brak zakończenia inicjalizacji prezentacji oznaczał odroczenie SET_SCANOUT. Zachowano wszystkie pierwsze pliki i skróty. W drugim przebiegu użyto właściwego, istniejącego API prezentacji i odrębnego katalogu `artefakt-2/`. Świeża kopia Git i dokładnie dwa zmienione pliki produkcji w kopii (`kernel.cpp`, `virtio_gpu.cpp`) oraz trzy pliki obserwacyjne w kopii; 3493 sprawdzone bloby. Nie zmieniano tych plików w drzewie repozytorium. GPU1-R nie był przebudowywany. Drugi artefakt jest kandydatem do projektu.

| Artefakt GPU-G4 (drugi build) | SHA-256 |
|---|---|
| ELF | `f1f8d2c1aadd73ca7c2c396bca05722967d1c3ec5c9c32f313ab015852606283` |
| stripped | `b6ba405451422bd67a5bd74b2bf00e5a163d1ac643f0a7d5517cca2237f7491d` |
| ISO | `9ccdb61562d4b4c68e1819a7c94d73e4b713883453e609b6311ed7176c79488b` |
| `uklad.json` (plik) | `e5ea877a734baf4c5bf95e55be79011810427989bab24f44dfd1880976df9bf8` |
| układ kanoniczny | `a235775b3b136d14a6997269648c63e44b40ef28be9c82a2681fec661580625e` |
| manifest ISO | `1feb139237e5a1aa35d4ac3a6a7f142721a62cc84922ee7ca8a1c11e5a45833c` |
| manifest nakładki | `d237c6e469215e7b81134586120ce36a5bcd2d1a42eb7e8288366bf4a4a7299e` |

Bramki drugiej budowy: granica obrazu `0xE00000`, `__kernel_end=0xDDB000`, margines 151 552 B (PASS); pula PT = 8, W^X 124/0, R1B 201/0, maksymalna ramka statyczna 5536 B przy limicie 6144 B (audyt stosu PASS). ELF: rekord magiczny `0x3150455250555047`, wersja 2, kod scenariusza 2, 64 słowa, rozmiar 19016 B, zdarzenie 96 B, symbole haków G4 i okna obecne, brak obcych scenariuszy. Ostrzeżenia kompilatora 29 jak w GPU1-R. Kompilacja sekwencyjna z GCC 13 i G++ 13.

ISO zweryfikowano istniejącym walidatorem BRB6 względem własnego manifestu i rzeczywistą ekstrakcją bezpośrednio z sektorów. Kernel `/BOOT/SYSTEM_OPERACYJNY.BIN` identyczny ze stripped, EFI instalatora zgodne z odzyskaną referencją, jedyny rozruchowy El Torito UEFI (LBA 35) zawiera dokładnie odzyskany BRB EFI. SHA-256 obrazu FAT El Torito `4c3a32b6c0b1a07c256202de673625139d3e88467b2d1b8debda085981f66787` (dowody `iso-kontrola.log`, `walidacja-iso.json`). Współdzielone wyjścia EFI nie były używane ani zastępowane.

Budowę i bramki można odtworzyć z lokalnych skryptów `buduj-g4-2.sh`, `bramki-g4-2.sh`, z nakładką przechowywaną w repozytorium i identyczną bazą Git. Właściwe pliki przechowywane są w `artefakt-2/`.

## 7. Projekt sesji i granice zatwierdzenia

`kvm-gpu-f1` jest odrębnym projektem, bez pliku autoryzacji, bez znacznika zużycia i bez wykonywalnej procedury. Przewidziany profil `-vga none -device virtio-vga,disable-legacy=on,id=gpu0`, OVMF z prywatną kopią VARS, ISO tylko do odczytu, KVM wyłącznie, RAM 2 GiB, jeden vCPU, COM1 i QMP, bez TCG, gdbstub i dodatkowego kontrolera. Te same limity co kvm-gpu-2: `MemoryHigh=2816M`, `MemoryMax=3G`, swap 256M, `CPUQuota=300%`, przed uruchomieniem `MemAvailable>=4096 MiB`, adapter 300 s, uruchamiacz 400 s, zewnętrzny timeout 420 s, zero ponowień. Pełny manifest zależności wykonawczych, wiążący commit zatwierdzonych narzędzi, zatwierdzony kontrakt oraz odrębna autoryzacja są zadaniami finalizacji po decyzji właściciela.

Projekt `.brb-build/6s5a-gpu-g4-prep/projekt/kontrakt-kvm-gpu-f1.PROJEKT.json` SHA-256 `8f798aafdd7e0ea9080a5fe2269874cc5bc32529ac14b6f35e17f4b46db79bfa`, identyfikator kanoniczny `651480cb88b7063930c1021db68fe40edc95d9fdfdb4b4348080434e9bba5360`. SHA-256 projektu polityki `3754eb0fce0ef13d09d24df7fdf46f4b875c290642a3aac3caa755d2554852c8`. Szablon argv z kvm-gpu-2 (parametry runtime zastąpione znacznikami) przeszedł istniejącą offline walidację profilu; zawiera dokładnie jedną kartę, bez `-S`. Próba przekazania projektu do bramki historycznej jest odrzucana, tryb natywny G4 zwraca `ZABLOKOWANE`. Projekt wymaga osobnego narzędzia finalizacji.

## 8. Proponowana macierz akceptacji 6-S.5a

| Wymaganie | Stan / zakres |
|---|---|
| V6 oraz V6-OBS-R | Przyjęte historyczne dowody natywne w zakresie odpowiednich raportów, w tym F1/F2 i niezależna weryfikacja kontekstu obserwacji |
| F-H1, F-DMA, F-H4 | Natywne AKCEPTACJA-AWARYJNA `fail-FH1-1`, `fail-FDMA-2`, `fail-FH4-1`; wcześniejsze `fail-FDMA-1` ODRZUCONE zachowane |
| GPU G0/G1/G2/G3/WZ/G5/G5R | AKCEPTACJA-NATYWNA kvm-gpu-2, 7/7, 332 kontrole, G3 i G5 obowiązkowe potwierdzone |
| GPU G4 | Host PASS, projekt odrębnej polityki i artefaktu, oczekuje decyzji oraz przyszłej sesji kvm-gpu-f1 |
| GPU-DESKTOP-OWN-R / GPU-MODESET-R | Korekty produkcyjne host/build zweryfikowane; natywna ścieżka błędu aktywnego pulpitu pozostaje poza zasięgiem G4 i GPU1-R |
| GPU f2, f3, f4 | Odrębne przypadki natywne: nierozstrzygnięcie, brak potwierdzenia resetu, odmowa PMM; brak wykonanych sesji, silne dowody hostowe |
| F-RA1 | LOADER-OWN-FIX, wada skorygowana, host/build zweryfikowane, brak natywnego wariantu; decyzja właściciela wg raportu |
| F-RB1 | Host PASS, wariant natywny opcjonalny według planu V6; pozostaje odroczony |
| W11 | PARTIAL. Natywnie F2, wariant niezgodnej ramki i bilans `kmalloc`/ramek prywatnych niewykonane |
| Loader W-2 | Otwarte zwalnianie niezmapowanych ramek przez `void ZwolnijRamke`; oddzielne od skorygowanej semantyki bitmap FAIL-AUD-R |
| K15 / aliasy | HHDM oraz VA == PA pokryte, dowolne VA nadal poza osłoną; D-02 i pełny skan diagnostyczny |
| ZT-12, 6-S.5b | PMM bez licznika właścicieli/mapowań; decyzja projektowa D i aliasy; terminalna retencja zasobów i świadoma akceptacja ograniczeń wymagają rozstrzygnięcia |
| Ograniczenia eksperymentalne | QEMU/KVM 2D; brak walidacji fizycznego GPU / IOMMU lub Multiboot2. Fence controlq ma ustalony zakres, status resetu 0 ma ograniczone znaczenie, migawki PMM są chwilowe. |

G4 pozytywnie przechodzące hostowe i przyszłe natywne kontrole nie domykają pełnego bezpieczeństwa GPU ani fazy 6-S.5a. ZT-12 pozostaje otwarte. 6-S.5b nie rozpoczęto.

## 9. Pliki proponowane do commitu

| Plik | SHA-256 |
|---|---|
| `narzedzia/brb/gpu_g4_6s5a.py` | `3754eb0fce0ef13d09d24df7fdf46f4b875c290642a3aac3caa755d2554852c8` |
| `narzedzia/brb/mutanty_gpu_g4.py` | `345eb53ca8836fbb6309c6de091db9b73ba0992453d69bc665d931aa91321777` |
| `narzedzia/fixtures/diag6s5a_g4/zastosuj_latke_g4.py` | `67371e429fafece8e5a131b451bfb366bb688834c0c762d8b55a7a59a2999d49` |
| `narzedzia/fixtures/diag6s5a_g4/g4_wstrzykniecie.inc` | `ccb0b90d69436f362d873345538fa3425b1a00a32a2d8d131beb330fd37a85ac` |
| `testy/test_gpu_g4_iniekcja_host.cpp` | `f6f3563e3a2cb1efb999cc2a359000d33ab3ca2e24f2795fae4d8c30c6ad04e8` |
| `testy/test_gpu_g4.inc` | `907fa5e4d2c0861430fafa2faab30e1f0312fae9310e3e5dcda2c58aba84e7a5` |
| `testy/test_6s5a_gpu_g4_prep.py` | `8cb9830afc662c98e1c09cd8bd0db533abe40fb171164a0caa0f79e8643dc910` |
| `testy/test_virtio_pci.cpp` | `9b311be197643ea2429a7f9f8bd391cca2e0abbd729490b1bd1cc7df3a661911` |
| `docs/brb/faza-6-s-5a-gpu-g4-prep.md` | niniejszy raport (skrót w oddzielnym wykazie plików) |

Inwentarz dowodów przygotowania `.brb-build/6s5a-gpu-g4-prep/inwentarz-g4-prep.sha256` ma 400 wpisów, SHA-256 `1e012da75463e877d9e66fe01028084093115a375d344cd7d83d3e280bba41fd`. Obejmuje wyniki i źródła, bez siebie i bieżącego raportu.

Dowody lokalne, kopie źródeł, ELF/ISO i projekty kontraktów zachowane w `.brb-build/6s5a-gpu-g4-prep/`. Nie wykonano commitu, pushowania ani tworzenia gałęzi. Produkcja, narzędzia i polityki historyczne pozostają w zweryfikowanych tożsamościach.

**READY FOR COMMIT GPU-G4-PREP**

QEMU launches 0

Native acceptance NOT PERFORMED

Future native execution authorization NOT GRANTED

Oczekiwanie na decyzję właściciela dotyczącą projektu i commitu.
