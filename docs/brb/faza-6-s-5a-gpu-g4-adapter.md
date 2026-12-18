# Faza 6-S.5a-GPU-G4-ADAPTER — integracja obserwacji i akceptacji

Data 18.12.2026. Przygotowanie offline `kvm-gpu-f1`, `GPU-G4`, kod scenariusza 2. Właściciel zatwierdził GPU-G4-PREP i pojedynczą kontrolowaną zmianę szerokości prostokąta SET_SCANOUT, po której urządzenie zwraca rzeczywistą odpowiedź błędu. Uruchomienia QEMU, KVM, TCG: 0. Akceptacja natywna G4 pozostaje niewykonana.

## 1. Zweryfikowana baza i dowody

Gałąź `feature/bootloader`, HEAD i `origin/feature/bootloader` = `5a236ea7d755bbc3fdc2629765654e9fcd50785d`. Rodzic `62b98c57066b9f9b1bc37860707ed1f2dafea4b4`. Drzewo było czyste na wejściu. Dokładnie dziewięć plików commita PREP zgodnych z zatwierdzonymi skrótami `pliki-proponowane.sha256` oraz z blobami Git (`baza.json`).

- Inwentarz GPU-G4-PREP `.brb-build/6s5a-gpu-g4-prep/inwentarz-g4-prep.sha256`: 400/400 wpisów zgodnych, SHA-256 `1e012da75463e877d9e66fe01028084093115a375d344cd7d83d3e280bba41fd`.
- Końcowy inwentarz kvm-gpu-2 `.brb-build/6s5a-gpu-native-2/wyniki/dowody-koncowe-kvm-gpu-2.sha256`: 301/301 wpisów zgodnych, SHA-256 `ac15e95314fe58fe8a60112ace4be120c7134482f961b65b3c0b50b45ad70e4e`, weryfikacja z katalogu sesji. HISTORYCZNY wynik AKCEPTACJA-NATYWNA, 7/7 obserwacji, 332 spełnione kontrole, G3/G5 potwierdzone, zużyta autoryzacja, 0 ponowień.
- Historia `kvm-gpu-1` zachowuje ODRZUCONE, 0/7 obserwacji, G3/G5 niezweryfikowane, autoryzacja zużyta. Ponownie przeprowadzono weryfikację wcześniejszych inwentarzy GPU, R3/R4 i odzyskanych referencji metodą R4. Historyczne wpisy źródłowe weryfikowano względem właściwych commitów, trzy różnice systemowe i dwie różnice współdzielonych ścieżek EFI zgodne z udokumentowanym stanem R4. Wynik w `historia.log` w przestrzeni dowodów tego etapu.
- GPU1-R zachował pełne tożsamości ELF `58519fb8b733ea507128383351d69065a99455cd0fefe14bf1eac6d590d8ff0b`, stripped `460cc88a06d49db2d79f340fe4a55efad118699593f285a2e59a77920a1dc7a2`, ISO `9adf37931b816dfea7703a76942f1894674e4b7c5a00a9f6b34f918e1b6be69e`. Polityka pozytywna v5 (kanonicznie) `1eccd5f20870c22cb6d6ef69db28a8c6caadb1373a63bd912beb82e1c428cc04`, gpu-adapter-3 (źródło) `2f2d51402a3a9eb1abb5467c5260fd38f2e5edebc7cd3edc8f17512fc87fc84d` oraz przygotowawcza polityka G4 pozostają zgodne z zatwierdzonymi tożsamościami.

Dane nowego etapu są w `.brb-build/6s5a-gpu-g4-adapter/`. Wszelkie syntetyczne dossier mają osobne katalogi pod tą przestrzenią. Historyczne artefakty, logi, inwentarze, kontrakty, znaczniki autoryzacji i decyzje pozostają w zweryfikowanych tożsamościach.

## 2. Właściwy artefakt i statyczna analiza urządzenia

Używany jest wyłącznie drugi, zatwierdzony build w `.brb-build/6s5a-gpu-g4-prep/artefakt-2/`. Pierwszy build oznaczony `NIEWAZNY.txt` zachowano historycznie.

| Przypięty plik | SHA-256 |
|---|---|
| ELF G4 | `f1f8d2c1aadd73ca7c2c396bca05722967d1c3ec5c9c32f313ab015852606283` |
| stripped | `b6ba405451422bd67a5bd74b2bf00e5a163d1ac643f0a7d5517cca2237f7491d` |
| ISO G4 | `9ccdb61562d4b4c68e1819a7c94d73e4b713883453e609b6311ed7176c79488b` |
| `uklad.json` | `e5ea877a734baf4c5bf95e55be79011810427989bab24f44dfd1880976df9bf8` |
| kanoniczny układ | `a235775b3b136d14a6997269648c63e44b40ef28be9c82a2681fec661580625e` |
| manifest nakładki | `d237c6e469215e7b81134586120ce36a5bcd2d1a42eb7e8288366bf4a4a7299e` |
| manifest ISO | `1feb139237e5a1aa35d4ac3a6a7f142721a62cc84922ee7ca8a1c11e5a45833c` |
| odzyskany BRB EFI | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` |
| odzyskany instalator EFI | `30d596b7fe3eebab917da381edff280744b14854d573b226ef421721b8b2a06e` |
| dodatkowy `uklad-dma.json` | `622a2530cf66893182358d762bcf0e746c0ef38df433319a33b8414b56b56fa1` |
| kanoniczna tożsamość DMA | `5352729f799598104ae1b2b2e1c7455c36eb5d1d319af93e212705bfa8651f87` |

Dodatkowy układ pochodzi z DWARF **tego samego ELF** (`gdb -nx -batch`, bez uruchamiania programu). `VirtioGpuDriver` ma 816 B, tablica `g_gpu_drivers` 3264 B (slot 0); `VirtQueue` ma 184 B. `VirtioGpuSetScanout` = 48 B, `VirtioGpuCtrlHdr` = 24 B, `VirtqDesc` = 16 B, `VirtqUsedElem` = 8 B. Offset bufora odpowiedzi = `0x20000`, potwierdzony ze źródła i deasemblacji rzeczywistego ELF (np. `197a4b` i `197a8d` w `elf-controlq-disasm.txt`). Sprawdzono rzeczywiste pola i rozmiary bez modyfikacji wcześniej zatwierdzonego układu.

Zainstalowany QEMU `1:10.2.1+ds-1ubuntu3.4` i moduł `/usr/lib/x86_64-linux-gnu/qemu/hw-display-virtio-gpu.so` SHA-256 `375a075bc46dd91b40886351ff9d6e9e34f7d180b488208b0737729417a27cdc` są zgodne z analizą GPU-G4-PREP. Powtórzone deasemblacje są bajtowo identyczne z PREP. Wywołanie pod `b8d1` prowadzi do `ac70`, gdzie porównywana jest geometria zasobu i prostokąta. Przy przewyższeniu szerokości przypada skok `acd4` → `ae50` → `ae5d` (ustawienie `0x1205`) przed zmianą scanoutu pod `acf9`. Dodatkowo `virtio_gpu_ctrl_response_nodata` pod `8f60..8fac` konstruuje zerowany nagłówek zakończenia o długości `0x18` i ustawia jego typ, po czym wywołuje `virtio_gpu_ctrl_response`. Pliki `qemu-gpu-disasm.txt`, `qemu-scanout-disasm.txt`, `qemu-odpowiedz-disasm.txt` wiążą analizę ze skrótem modułu; projekt `sprawdz` blokuje zmianę jego tożsamości.

Nie wykonywano QEMU ani nie zmieniano modułu. To dowód statyczny zachowania odrzucenia przed aktualizacją scanoutu. Dostępne QMP dostarcza PCI BDF, klasę, identyfikatory, backend i status VirtIO. Nie udostępnia bezpośrednio identyfikatora zasobu bieżącego scanoutu. Projekt ocenia starą tożsamość A z poprawnej publikacji, surowej komendy B, odmowy, stanu sterownika i przypiętej analizy modułu. Niezależna wizualna kontrola scanoutu nie jest deklarowana.

## 3. Architektura i ścieżka dowodowa

`sesja_gpu_g4_6s5a.py` (`gpu-g4-adapter-1`) samodzielnie prowadzi trzy okna `G4-przed`, `G4-odmowa`, `G4-po`, wykorzystując sprawdzone funkcje `sesja_gpu_6s5a.obserwuj`, `zbierz_qmp`, odczyt przez CR3 i istniejące mechanizmy V6-OBS-R. Nowy adapter ma odrębną nazwę, scenariusz, kod 2 oraz atomową publikację `dowody.json`. Nie zmieniano gpu-adapter-3 ani pozytywnej polityki v5. Katalog syntetycznej sesji musi być nowy, bez dowiązań; brak automatycznych ponowień. Odczyty wykonuje się w zatrzymanym oknie. Dodatkowe surowe rejestry i status po zrzucie DMA muszą również zgadzać się ze stanem sprzed zrzutu.

`gpu_g4_dma_6s5a.py` przechwytuje i niezależnie dekoduje dodatkowe surowe dowody DMA. Dane czytane są poprzez QMP `pmemsave` z adresów fizycznych wyliczanych z aktywnego CR3. W ocenie każdy zakres jest ponownie tłumaczony niezależnie z tablic w tej migawce; porównywana jest także jego tożsamość z polami fizycznymi sterownika.

| Okno | Dodatkowy zrzut poza standardowym rekordem i migawką |
|---|---|
| Przed | Surowy `VirtQueue` controlq, nagłówki avail i used, `cmd_count`, `last_used_idx`, wskaźniki i adresy fizyczne DMA z `VirtioGpuDriver`. Początkowa publikacja A potwierdzana przez CREATE/ATTACH/TRANSFER/SET_SCANOUT/FLUSH, osobno CREATE i ATTACH kursora. |
| Odmowa | Oprócz powyższego ostatni wpis avail, rzeczywisty wpis used (id/len), dwa deskryptory ostatniego łańcucha oraz pełne 48 B polecenia i 24 B odpowiedzi z obszaru DMA. |
| Po | Surowa controlq i oba indeksy, porównanie liczby zakończeń. Dane muszą wykazać dokładnie +3 komendy przed odmową (CREATE, ATTACH, SET_SCANOUT) i +2 później (DETACH, UNREF), stabilną tożsamość kolejki i bufora. |

W każdym oknie utrwalono także surowe QMP PCI/VirtIO, rejestry przed i po, pełny rekord diagnostyczny, surową tablicę sterowników i urządzeń, komplet dwóch bitmap PMM, stos i migawkę tablic stron. Polityka niezależnie korzysta z ELF/CFI i mechanizmu K1–K5 z V6-OBS-R. Surowe wczesne QMP poprzedza pętlę obserwacji; kontekst COM1 jest diagnostyczny.

### Granica wstrzyknięcia

W `G4-odmowa` produkcja zakończyła walidację SET_SCANOUT i wróciła do gałęzi sprzątania przed kolejnym poleceniem. Źródło `virtqueue_pop_used` zwraca deskryptory do puli, zachowując ich pola DMA i wpisy pierścieni; odczyt w tym oknie może zatem powiązać cały łańcuch z ostatnim zakończeniem bez przebudowy jądra.

- Oryginalny prostokąt 1024×768 pochodzi z przypiętego kodu stałego wywołania `setup_framebuffer` i z niezmienionego lokalnego żądania w śladzie rekordu. `VirtioGpuSetScanout req{}` zeruje pozostałe pola, źródło nadaje typ, scanout_id, resource_id i prostokąt. Sam pierwotny bufor DMA sprzed modyfikacji nie jest dodatkowo przechwytywany w zatwierdzonym artefakcie.
- Oczekiwana pełna komenda DMA jest wyliczana z tej struktury i bieżącej tożsamości B, ze zmianą tylko 32-bitowej szerokości na 1025 pod offsetem 32. Porównanie całych 48 B obejmuje także flagi, fence, kontekst, dopełnienie, x/y, wysokość i oba ID. Żądanie wykracza o jeden piksel poza szerokość zasobu B utworzonego przez stałe wywołanie przygotowania 1024×768. Oryginalną szerokość i rzeczywistą szerokość DMA sprawdza również historyczny predykat PREP.
- Niezależnie sprawdza się znacznik jednorazowego uzbrojenia (0→1→1 licznik wstrzyknięć, stan rozbrojony), dokładny ślad bez dodatkowych komend i trzy surowe liczniki controlq. Ostatnie wpisy avail i used muszą wskazywać tę samą głowę, deskryptory muszą opisywać dokładne bufory i długości. Rzeczywista długość pochodzi z used ring i wynosi 24. Odpowiedź DMA musi być nagłówkiem `ERR_INVALID_PARAMETER` (`0x1205`), zgodnym z zapisanym surowym zakończeniem, z zerowymi pozostałymi polami zgodnie z analizą modułu.
- Odpowiedź urządzenia nie jest modyfikowana. Instrumentacja jedynie odczytuje odpowiedź w `finish_completion_locked`. Dodatkowy zrzut sprawdza ją niezależnie od rekordu. Przyczyna odmowy jest kontrolowana przez scenariusz; odpowiedź pochodzi z urządzenia w granicach tej przyczyny. Brak lub brak rozstrzygnięcia nie dowodzi jawnej odmowy.

### Akceptacja

`akceptacja_gpu_g4_6s5a.py`, `POLITYKA_GPU_G4_6S5A_ADAPTER_v2`, wywołuje zatwierdzony predykat PREP i niezależne kontrole DMA. Warunki A, kursora i B obejmują rozłączność i tożsamość alokowanych/zwalnianych zakresów, stan zarządzanej i wolnej bitmapy według FAIL-AUD-R, odrzucenie przez urządzenie, brak publikacji B przez sterownik, kolejność i potwierdzony fence DETACH, jedno zwolnienie po rozstrzygnięciu, `false` z modesetu. Zwykłe WZ (brak próby SET_SCANOUT) oraz jawnie nierozstrzygnięte zakończenie nie są zaliczane. Brak dowodu = `NIEKOMPLETNE`, jawna sprzeczność = `ODRZUCONE`.

Ocena integracyjna działa w trybie syntetycznym i daje co najwyżej AKCEPTACJA-TESTOWA. `procedura_gpu_g4_6s5a.py` sprawdza dodatkowo niezależny wynik kontrolowanego uruchamiacza oraz strażnika; jawna awaria procesu przekreśla pozytywne dossier. Decyzja jest utrwalana atomowo i nie podlega ponownemu zapisowi. Tryb natywny zwraca ZABLOKOWANE przed uruchomieniem; nie posiada kodu startującego QEMU.

## 4. Integracja syntetyczna i regresje

Końcowy przebieg `g4-adapter-integracja-final` — **36/36 PASS**, 0 FAIL, 20,652 s. Pełna regresja `g4-adapter-regresja` — **249/249 PASS** (214 historycznych testów, w tym 17 PREP G4, i 35 testów wcześniejszej wersji integracji), 0 FAIL, 173,431 s. Po ostatnim uzupełnieniu kontroli rozbrojenia i stabilizacji ponowiono cały aktualny zestaw integracji (36 testów).

Uruchamiacz hostowy pracował sekwencyjnie z `MemoryHigh=768M`, `MemoryMax=1G`, `MemorySwapMax=0`. Regresja osiągnęła maksimum scope 648 MiB, min. MemAvailable 4625 MiB. Końcowa integracja 50 MiB, min. MemAvailable 5214 MiB. Końcowa kampania mutacji 348 MiB, min. MemAvailable 4997 MiB. Strażnik zakończył przebiegi poprawnie. W `PATH` umieszczono pułapkę QEMU; brak prób uruchomienia emulatora.

Dodatkowe przypadki obejmują zmianę dopełnienia odpowiedzi DMA, zmianę długości tylko w used ring, błędny deskryptor, ponowne uzbrojenie w oknie odmowy, nieudaną początkową klatkę i wolną ramkę A przy skorygowanym liczniku PMM. Własność oraz sprzeczność są weryfikowane niezależnie od prostego bilansu liczników.

Regresje używają rzeczywistego nowego adaptera, mechanizmu zapisu dossier oraz tej samej oceny procedury z kontrolowanym transportem QMP. Fikstura ma syntetyczny ELF z rzeczywistym sprawdzaniem CFI, syntetyczny świat tablic i fizyczne bloki DMA, tablicę czterech slotów sterownika, odrębną tożsamość kontraktu oraz kompletną sekwencję COM1. Wszystkie pozytywne przypadki wydają wyłącznie AKCEPTACJA-TESTOWA. Surowe dane fikstury stanowią test mechanizmów oceny, a nie pomiar sprzętu.

W pierwszym przebiegu brak bloku odpowiedzi był realizowany przez model pamięci zwracający zera; polityka słusznie odrzuciła surowy sprzeczny nagłówek. Fiksturę braku poprawiono na błąd QMP odczytu. Ponadto pominięte okno rozróżniono od jawnie obcego lub zduplikowanego punktu. Zachowano pierwotny wynik testów i jego log.

| Przypadek całego łańcucha | Wymagany wynik |
|---|---|
| Komplet poprawnych dowodów G4 | AKCEPTACJA-TESTOWA |
| SET_SCANOUT OK zamiast odmowy, błędny typ, malformed nagłówek, błędna długość lub sprzeczny użyty wpis used | ODRZUCONE |
| brak odpowiedzi i brak zakończenia w rekordzie | NIEKOMPLETNE |
| nierozstrzygnięte zakończenie, WZ | ODRZUCONE |
| obcy zasób, zmienione flagi/x, brak lub dwie iniekcje, niewłaściwa szerokość | ODRZUCONE |
| przedwczesne zwolnienie, przestawiona kolejność, zły fence, obca fizyczna ramka, retencja oznaczona wolną, wolny A | ODRZUCONE |
| brak okna, brak wczesnego backendu | NIEKOMPLETNE |
| sprzeczny kontekst (także po zrzucie DMA), obce PCI/VirtIO, obce wczesne PCI, niewłaściwy licznik, początkowa nieudana klatka | ODRZUCONE |
| udane dowody i niezerowy kod uruchamiacza | ODRZUCONE |
| tryb natywny w projekcie | ZABLOKOWANE |

## 5. Mutacje ukierunkowane

**17/17 mutantów wykrytych, 21/21 kontrolowanych przypadków mutacji; 21/21 przebiegów bazowych zgodnych.**

| Mutant | Przypadki | Wynik |
|---|---|---|
| M1-bajty-zadania | zmienione-flagi → AKCEPTACJA-TESTOWA, zmieniony-x → AKCEPTACJA-TESTOWA, obcy-zasob → AKCEPTACJA-TESTOWA, szerokosc → AKCEPTACJA-TESTOWA | WYKRYTY |
| M2-naglowek-odpowiedzi | padding-odpowiedzi → AKCEPTACJA-TESTOWA | WYKRYTY |
| M3-dlugosc-z-used | used-len → AKCEPTACJA-TESTOWA | WYKRYTY |
| M4-deskryptor-zadania | bad-desc → AKCEPTACJA-TESTOWA | WYKRYTY |
| M5-rejestry-po-dma | kontekst-po-dma → NIEKOMPLETNE | WYKRYTY |
| M6-licznik-polecen | licznik → AKCEPTACJA-TESTOWA | WYKRYTY |
| M7-licznik-iniekcji | bez-iniekcji → AKCEPTACJA-TESTOWA, dwie-iniekcje → AKCEPTACJA-TESTOWA | WYKRYTY |
| M8-ramki-zwolnienia | zle-zwolnienie → AKCEPTACJA-TESTOWA | WYKRYTY |
| M9-retencja | wolne-przy-retencji → AKCEPTACJA-TESTOWA | WYKRYTY |
| M10-fence | fence → AKCEPTACJA-TESTOWA | WYKRYTY |
| M11-awaria-launchera | launcher → AKCEPTACJA-TESTOWA | WYKRYTY |
| M12-wczesne-pci | wczesne-pci → AKCEPTACJA-TESTOWA | WYKRYTY |
| M17-ponowne-uzbrojenie | ponowne-uzbrojenie → AKCEPTACJA-TESTOWA | WYKRYTY |
| M16-publikacja-A | flush-odrzucony → AKCEPTACJA-TESTOWA | WYKRYTY |
| M14-wlasnosc-pmm | wolny-A-spojne-map → AKCEPTACJA-TESTOWA | WYKRYTY |
| M15-kolejnosc-zwolnienia | kolejnosc-zwolnienia → AKCEPTACJA-TESTOWA | WYKRYTY |
| M13-promocja-natywna | pozytywny → AKCEPTACJA-NATYWNA | WYKRYTY |

Końcowy plik `mutanty-final/wyniki.json` SHA-256 `ed7a55781ee5214e27d20d016d74e92b66e2aa086242ce21bf8932bcb3d8661e`. Mutant M5 ujawnił zmianę klasyfikacji jawnej sprzeczności na NIEKOMPLETNE, ponieważ niezależna bramka adaptera zatrzymała dalsze przechwytywanie. M13 wykrył zabronione podniesienie wyniku syntetycznego do natywnego w izolowanej kopii polityki.

Mutacje wykonywano na osobnych kopiach modułów w osobnych procesach, po przejściu równoważnych niemutowanych przypadków. Pierwsze uruchomienie uprzęży mutacyjnej jest nieważne z powodu kolizji argumentu `--modul` z historycznym generatorem fikstur. Zmieniono nazwę argumentu uprzęży. Nie zaliczono awarii infrastruktury jako wykrycia mutanta. Wyniki poprawionego przebiegu wiążą skróty wersji źródeł i testów; oryginalne narzędzia pozostają bez zmian.

## 6. Projekt wykonania i ograniczenia

`procedura_gpu_g4_6s5a.py sprawdz` weryfikuje tożsamości drugiego artefaktu, układ DMA ponownie z rzeczywistego ELF, dokładny szablon profilu, hasze narzędzi projektu, limity, inwentarze historyczne, przypięty moduł i dowody deasemblacji. `uruchom` i `akceptuj` dla rzeczywistej sesji są w projekcie bezwarunkowo zablokowane. Syntetyczny punkt wejścia `wykonaj_syntetycznie` korzysta z dostarczonego przez test transportu i uruchamiacza; nie zawiera startu emulatora ani połączenia z gniazdem QMP maszyny produkcyjnej.

Końcowy projekt `.brb-build/6s5a-gpu-g4-adapter/projekt/kontrakt-kvm-gpu-f1.ADAPTER-R2.PROJEKT.json`, SHA-256 `a17c1e19777fee56c4f169b51d5e14ea54bc19a58b9f2a5f3a1f1585e72cd741`, kanoniczny `90e86531845362208b6cd93d497d7d623e242e1b7d117d4598d7900ec10b30a4`. SHA-256 źródła polityki `3f6946bd866be5a3aaac69ec417144b15a8196c1a9469fd2875b4017a6e0b7bd`. Wcześniejszy projekt `ADAPTER.PROJEKT.json` zachowano z wcześniejszymi tożsamościami narzędzi; zastępuje go ADAPTER-R2. `sprawdz` zwróciło PROJEKT-ZGODNY, kod 0. `uruchom` i `akceptuj` zwracają ZABLOKOWANE, kod 3. Pięć prób nieprawidłowego profilu, pierwszego artefaktu, obcego modułu, obcej autoryzacji lub zmiany narzędzia zostało zablokowanych; dane `projekt-r2-mutacje.json`.

Zachowany szablon kvm-gpu-2: `-vga none -device virtio-vga,disable-legacy=on,id=gpu0`, OVMF z prywatną kopią VARS, ISO tylko do odczytu, KVM wyłącznie, 2 GiB RAM, jeden vCPU, COM1 i QMP, `-display none`, brak gdbstub i dodatkowego kontrolera. `MemoryHigh=2816M`, `MemoryMax=3G`, swap 256M, `CPUQuota=300%`, przed uruchomieniem `MemAvailable>=4096 MiB`, adapter 300 s, uruchamiacz 400 s, zewnętrzny timeout 420 s, zero ponowień. Szablon zawiera nierozwiązane znaczniki ścieżek i nie jest wykonywalną procedurą natywną. Finalizacja musi zatwierdzić źródła, pełną aktualną tożsamość środowiska hosta, kontrakt, inwentarz wykonania, implementację bramki rzeczywistego uruchamiacza i konsumpcję odrębnej autoryzacji właściciela. Autor etapu nie tworzył autoryzacji ani znacznika zużycia.

Potwierdzenie przyszłego rzeczywistego zachowania z zatwierdzonym profilem wymaga sesji natywnej. G4 nie obejmuje f2, f3 ani f4, przełączenia przy aktywnym pulpicie, fizycznego sprzętu czy IOMMU. G3 i G5 mają zaakceptowany wynik w kvm-gpu-2. W11 PARTIAL, W-2 własności loadera, ograniczenia K15 i pozycje zależne od 6-S.5b pozostają w macierzy PREP bez zmiany. Fazy 6-S.5a i ZT-12 pozostają otwarte. Nie rozpoczęto 6-S.5b.

## 7. Pliki proponowane do commitu

| Plik | SHA-256 |
|---|---|
| `narzedzia/brb/akceptacja_gpu_g4_6s5a.py` | `3f6946bd866be5a3aaac69ec417144b15a8196c1a9469fd2875b4017a6e0b7bd` |
| `narzedzia/brb/gpu_g4_dma_6s5a.py` | `9e16fc237e020b7ecee300570cb45215beadc7f447f777a59181fe538b5b006d` |
| `narzedzia/brb/mutanty_gpu_g4_adapter_6s5a.py` | `bfe27e2a8820a329b92a93cc64ef29b080cf8d77d733598eaae48e3fa96ec9ac` |
| `narzedzia/brb/procedura_gpu_g4_6s5a.py` | `d2c5dae31d9c4c09b19281f277182bc512cf760027df3a9b347006a32c1e1a4d` |
| `narzedzia/brb/sesja_gpu_g4_6s5a.py` | `5eab91ac7412a5625c038115a6f7244c6155c0dd5f80dcd371a7fb9dc840809d` |
| `testy/test_6s5a_gpu_g4_adapter.py` | `288826836eb62039a0de1f69aac29d6e38d4faf3cbec672c51913ad2b5237859` |
| `docs/brb/faza-6-s-5a-gpu-g4-adapter.md` | niniejszy raport (skrót w oddzielnym wykazie plików) |

Inwentarz nowego etapu `.brb-build/6s5a-gpu-g4-adapter/inwentarz-adapter.sha256` ma 14593 zgodnych wpisów, SHA-256 `27e8baee800728c160b3b2ee5276727d858176d08cc9db5fbcc8e75234d02ec7`. Obejmuje zakończone przebiegi, syntetyczne dossier i surowe dane, wyniki, projekty, narzędzia oraz zachowane wcześniejsze nieudane próby; nie zawiera siebie ani bieżącego raportu.

Dowody offline i projekty pozostają w lokalnej przestrzeni `.brb-build/6s5a-gpu-g4-adapter/`. Nie wykonano commitu, pushowania, zmiany gałęzi, zmian produkcyjnych ani przebudowy żadnego artefaktu.

**READY FOR COMMIT GPU-G4-ADAPTER**

QEMU launches 0

Native acceptance NOT PERFORMED

Future native execution authorization NOT GRANTED

Oczekiwanie na decyzję właściciela przed commitem i późniejszą finalizacją.
