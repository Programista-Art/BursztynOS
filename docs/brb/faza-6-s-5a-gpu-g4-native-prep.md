# Faza 6-S.5a-GPU-G4-NATIVE-PREP — przygotowanie pojedynczego wykonania G4

Data 21.12.2026. Sesja docelowa `kvm-gpu-f1`, scenariusz `GPU-G4`, kod 2. Zakres obejmuje przygotowanie rzeczywistej ścieżki wykonania i jej weryfikację offline. Uruchomienia emulatora, KVM i TCG: 0. Akceptacja natywna G4 pozostaje niewykonana.

## 1. Zweryfikowana baza i przypięte wejścia

Gałąź `feature/bootloader`, HEAD = `origin/feature/bootloader` = `0e735412fd1526c703e433467a0966d4e0f6f4e8`. Drzewo było czyste na wejściu. Rodzic `5a236ea7d755bbc3fdc2629765654e9fcd50785d` zawiera zatwierdzony GPU-G4-PREP. Commit ADAPTER zawiera dokładnie siedem zaakceptowanych plików. Wszystkie siedem skrótów z `pliki-proponowane.sha256` zweryfikowano względem plików i odpowiadających blobów Git. To samo wykonano dla dziewięciu plików PREP. Zatwierdzony adapter zachowuje identyfikator `gpu-g4-adapter-1`.

| Wejście | SHA-256 |
|---|---|
| Inwentarz GPU-G4-ADAPTER (14 593 wpisy) | `27e8baee800728c160b3b2ee5276727d858176d08cc9db5fbcc8e75234d02ec7` |
| Inwentarz GPU-G4-PREP (400 wpisów) | `1e012da75463e877d9e66fe01028084093115a375d344cd7d83d3e280bba41fd` |
| Źródło zatwierdzonej oceny G4 v2 | `3f6946bd866be5a3aaac69ec417144b15a8196c1a9469fd2875b4017a6e0b7bd` |
| Źródło zatwierdzonego adaptera GPU-G4 | `5eab91ac7412a5625c038115a6f7244c6155c0dd5f80dcd371a7fb9dc840809d` |
| Projekt ADAPTER-R2 (plik) | `a17c1e19777fee56c4f169b51d5e14ea54bc19a58b9f2a5f3a1f1585e72cd741` |
| ELF G4 (drugi artefakt) | `f1f8d2c1aadd73ca7c2c396bca05722967d1c3ec5c9c32f313ab015852606283` |
| ISO G4 (drugi artefakt) | `9ccdb61562d4b4c68e1819a7c94d73e4b713883453e609b6311ed7176c79488b` |
| Stripped G4 | `b6ba405451422bd67a5bd74b2bf00e5a163d1ac643f0a7d5517cca2237f7491d` |
| Układ G4 (plik) | `e5ea877a734baf4c5bf95e55be79011810427989bab24f44dfd1880976df9bf8` |
| Układ DMA (plik) | `622a2530cf66893182358d762bcf0e746c0ef38df433319a33b8414b56b56fa1` |
| Układ G4 (kanonicznie) | `a235775b3b136d14a6997269648c63e44b40ef28be9c82a2681fec661580625e` |
| Układ DMA (kanonicznie) | `5352729f799598104ae1b2b2e1c7455c36eb5d1d319af93e212705bfa8651f87` |

Weryfikacja `procedura_gpu_g4_6s5a.py sprawdz` na rzeczywistym projekcie ADAPTER-R2 zwróciła PROJEKT-ZGODNY, kod 0. Obejmuje wszystkie skróty projektu, profil, układ DMA odczytany ponownie z zatwierdzonego ELF i przypięte narzędzia. Pierwszy artefakt G4 zachowano z decyzją NIEWAŻNY. Żaden artefakt diagnostyczny ani GPU1-R nie był przebudowywany. Ścieżki odzyskanych referencji EFI zachowały atrybuty tylko do odczytu.

Zainstalowany pakiet QEMU `1:10.2.1+ds-1ubuntu3.4`, program `/usr/bin/qemu-system-x86_64` SHA-256 `0d87c85c1048193d224f8ae51b108fda7451ee7d702f3167e421eb357d8061ed` i moduł `/usr/lib/x86_64-linux-gnu/qemu/hw-display-virtio-gpu.so` SHA-256 `375a075bc46dd91b40886351ff9d6e9e34f7d180b488208b0737729417a27cdc` są zgodne z analizą ADAPTER i FINALIZATION-R4. W przypiętej deasemblacji wywołanie pod `b8d1` prowadzi do `ac70`: przekroczenie szerokości powoduje skok `acd4 → ae50 → ae5d` i ustawienie `0x1205` przed zapisem scanoutu pod `acf9`. Nagłówek odpowiedzi bez danych ma 24 B. Skróty deasemblacji w projekcie ADAPTER pozostają zgodne. Bramka rzeczywista sprawdza ponownie skróty modułu i programu przed wykonaniem. Zmiana tożsamości blokuje wykonanie.

Referencyjny zakres hosta R4 zweryfikowano offline, 1547 plików hosta oraz dwa przypięte inwentarze/referencje, 1549/1549 zgodne. Sprawdzono programy, mapowania rzeczywistych ścieżek, wersje pakietów, interpreter i ścieżki Python, pliki .pth. OVMF CODE SHA-256 `0d362a7daf354c9b16cf6b257f6853a3e4e10b274de414060652b33d4e8f3730`, wzorzec VARS `5d2ac383371b408398accee7ec27c8c09ea5b74a0de0ceea6513388b15be5d1e`. Ten odczyt stanowi weryfikację referencji, a wiązanie aktualnego kompletnego inwentarza hosta należy do późniejszej finalizacji po commicie.

## 2. Rzeczywista architektura wykonania

Nowy śledzony punkt wejścia `narzedzia/brb/procedura_gpu_g4_native_6s5a.py` implementuje publiczne tryby `sprawdz`, `uruchom`, `akceptuj`. Wewnętrzne tryby `_runner` i `_decyduj` mają własne bramki i przeznaczenie dla procesów potomnych. Przestrzeń właściwej sesji jest ustalona kodem jako `.brb-build/kvm-gpu-f1/`. Nie utworzono jej podczas tego etapu.

| Etap | Zachowanie |
|---|---|
| `sprawdz` | Sprawdzenie zatwierdzonego kontraktu i inwentarza, referencji projektu, rzeczywistych skrótów oraz blobów Git wszystkich modułów wykonawczych, hosta, profilu i zasobów. Brak zapisu sesji. |
| `uruchom` | Ponowna kontrola wraz z odrębną zgodą właściciela, zasobami, wyłącznością przestrzeni. Atomowo wyłączne utworzenie znacznika zużycia przed pierwszym wywołaniem chronionego uruchamiacza. |
| Chroniony uruchamiacz | Ponowne użycie śledzonych `uruchom_obciazenie.py`, `straznik_zasobow_6r.py`, `blokada_qemu.py` z architektury R4. Osobne scope agenta, strażnika i obciążenia. Kontrola żywych PID z czasem startu i potwierdzonym nadzorem. |
| `_runner` | Weryfikacja procesu nadrzędnego bramki, autoryzacji nadzoru, rzeczywistych limitów cgroup, kontraktu, zużycia i tożsamości. Własny katalog, prywatna kopia VARS, wyłączność QEMU. Jedno wywołanie Popen rzeczywistego przypiętego wektora argv. Odczyt rzeczywistego argv, exe, cgroup i czasu startu PID z /proc. |
| QMP | `gpu_g4_transport_6s5a.py` realizuje AF_UNIX, SO_PEERCRED (PID i UID procesu), powitanie, capabilities, numerację żądań, odpowiedzi z identycznym ID, oddzielne zdarzenia, ograniczony czas odczytu i pełny dziennik JSONL. Wczesne query-version, query-kvm i PCI/VirtIO. |
| Okna | `sesja_gpu_g4_native_6s5a.py` zachowuje algorytm adaptera ADAPTER i używa istniejących mechanizmów GPU, DMA, translacji CR3, zrzutu stosu i migawki. Tryb każdej migawki jest jawnie przekazywany przez runnera jako natywny lub syntetyczny w teście. |
| Zakończenie | QMP quit, ograniczone oczekiwanie, awaryjne kill, twardy licznik 300 s, zachowanie kodu QEMU, czasu, raw COM1 i zrzutów. Zapis inwentarza dossier oraz dokumentów uruchamiacza po powrocie procesu chronionego. |
| `akceptuj` | Ponowne sprawdzenie kontraktu, inwentarza i zużycia; oddzielna chroniona ocena offline w scope 768M/1G, swap 0, budżet 900 s. Kontrola zgodności decyzji surowej z kodem procesu, wynikiem uruchamiacza i strażnika oceny. Dodatkowa niezależna weryfikacja granicy wykonania przed publikacją dodatniej decyzji. Jednorazowy zapis inwentarza końcowego z przewidywanym skrótem decyzji, następnie publikacja decyzji jako ostatni zapis. |

Profil dokładnie odpowiada zatwierdzonemu szablonowi kvm-gpu-2. Po podstawieniu ścieżek procedura wymaga zgodności całego wektora argv, niezależnie od walidatora profilu GPU. `-vga none -device virtio-vga,disable-legacy=on,id=gpu0`, dokładnie jeden kontroler grafiki, `-accel kvm`, `-m 2G -smp 1`, `-nodefaults -no-user-config`, `-display none`, prywatna kopia OVMF VARS, CODE i diagnostyczne ISO tylko do odczytu, jeden COM1 i QMP. Brak dysku zapisywalnego gościa, TCG, gdbstub i `-S`. Liczba ponowień 0. Ograniczony okres oczekiwania na gotowość gniazda QMP nie inicjuje kolejnego procesu.

| Limit wykonawczy | Wartość |
|---|---|
| MemoryHigh | 2816M |
| MemoryMax | 3G |
| MemorySwapMax | 256M |
| CPUQuota | 300% |
| MemAvailable przed zużyciem oraz bezpośrednio przed Popen | ≥ 4096 MiB |
| Budżet adaptera / uruchamiacza / zewnętrzny timeout | 300 / 400 / 420 s |

Działające limity cgroup są porównywane bezpośrednio po wejściu do scope i przed Popen; żywy strażnik i uruchamiacz są ponownie weryfikowani. Wykonanie wymaga środowiska izolowanego Python `-I -B` z przypiętym PATH. Procesy potomne otrzymują ograniczone środowisko. Wywołanie rzeczywiste QEMU znajduje się wyłącznie w implementacji hosta natywnego, po spełnieniu powyższych bramek.

## 3. Dowody i odrębna polityka natywna

Zatwierdzone źródło oceny v2 oraz historyczne definicje polityk są zachowane bajtowo. Nowa warstwa `POLITYKA_GPU_G4_6S5A_NATYWNA_v1` ma oddzielną tożsamość w kontrakcie i oddzielny dokument decyzji. Wiąże pochodzenie nagłówka dossier, sesję, nonce zużycia, hash kontraktu, inwentarza i obu decyzji właściciela, rzeczywiste procesy, limit, QMP, tryb wszystkich migawek i wynik procedury. Następnie wywołuje wspólną funkcję predykatów `AK.ocen` z zatwierdzonej polityki. Historyczny warunek nagłówka syntetycznego tej funkcji jest obsłużony wyłącznie przez lokalny widok metadanych w pamięci, po niezależnej kontroli oryginalnego nagłówka i kontraktu. Zachowane są wszystkie predykaty merytoryczne, żadne pole surowych danych nie jest zastępowane. Warstwa natywna nie wywołuje funkcji wydającej historyczną decyzję AKCEPTACJA-TESTOWA w celu jej promocji. Każda sprzeczność lub brak w weryfikacji pochodzenia blokuje dodatni wynik.

Właściwy punkt wejścia konstruuje wyłącznie konkretną klasę hosta natywnego z ustalonym repozytorium i przestrzenią. Implementacja testowa znajduje się w module testów, jest odrębnym typem i trybem `testowy`. Próba przekazania hosta testowego jako natywnego jest blokowana. Wyniki pozytywnych symulacji mają status AKCEPTACJA-TESTOWA oraz `natywna=false`. Prawdziwy projekt ADAPTER-R2 nadal zwraca ZABLOKOWANE dla `uruchom` i `akceptuj`.

| Punkt | Zachowane dowody |
|---|---|
| G4-przed | Rekord poprzedniej publikacji A, tożsamość A i kursora, rzeczywista kolejka, obie bitmapy PMM, aktywne PCI/VirtIO, rejestry, stos, tablice stron |
| G4-odmowa | Własność A/B, surowe 48 B żądania SET_SCANOUT, 24 B odpowiedzi urządzenia, wpis avail i rzeczywisty id/len used, oba deskryptory, adresy DMA i tłumaczenie przez CR3, zrzuty pamięci i QMP zatrzymanej obserwacji |
| G4-po | Zgodny DETACH z fence, UNREF, kolejność rozstrzygnięcia i jedno zwolnienie B, zachowane A i kursor, oba liczniki pierścieni, obie bitmapy PMM i spójny kontekst |

Predykaty porównują całe żądanie z oczekiwaną komendą o jedynej różnicy szerokości 1024 → 1025 na granicy DMA, oznaczenie rozbrojenia i licznik 0→1→1 oraz dokładne przyrosty liczników controlq +3/+2. Zatwierdzony ELF instrumentuje wyłącznie żądanie. Odpowiedź urządzenia jest przechwytywana bez zmian. Jawna odmowa SET_SCANOUT wymaga rzeczywistego `ERR_INVALID_PARAMETER` i właściwej długości used. Nierozstrzygnięte zakończenie, zwykłe WZ, braki dowodów, sprzeczności oraz awarie uruchamiacza pozostają odrębnymi przypadkami. Wczesne i trzy zbiory QMP, statusy oraz rejestry są porównywane z dziennikiem rozmowy, a COM1 z surowym plikiem portu. Weryfikacja CFI, niezależny kontekst V6-OBS-R, oba PMM, fizyczne tożsamości i wszystkie historyczne warunki G4 realizuje zatwierdzona ocena.

## 4. Model zatwierdzenia, zużycia i przyszłej finalizacji

W tej chwili brak rzeczywistej przestrzeni sesji i zatwierdzonego kontraktu końcowego. Nie utworzono rzeczywistej zgody ani znacznika zużycia. Po decyzji właściciela i commicie odrębna finalizacja offline ma przygotować zestaw wejściowy w katalogu `.brb-build/kvm-gpu-f1/procedura/`.

| Plik finalizacji | Zawartość wymagana przez bramkę |
|---|---|
| kontrakt.json | `format=bursztyn-kontrakt-gpu-g4-native-1`, `status=ZATWIERDZONY`, `tryb=natywny`, `sesja=kvm-gpu-f1`, `polityka=POLITYKA_GPU_G4_6S5A_NATYWNA_v1`, `adapter=gpu-g4-adapter-1`, hash zatwierdzonego projektu ADAPTER-R2, dokładne `limity`, `argv_szablon` i `artefakty` projektu, `narzedzia_commit` po zatwierdzeniu, `narzedzia` z pełnego domknięcia manifestu, `host_sha256` pliku hosta |
| host.json | Pełny aktualny manifest hosta w strukturze R4, z programami, rzeczywistymi mapowaniami, pakietami, Python, plikami, zależnościami i firmware. Minimalny zakres jest przypięty do referencji R4; finalizacja zbiera aktualne domknięcie i skróty. |
| inwentarz.json | Dokładnie `sesja`, `kontrakt_sha256` kanoniczny, `pliki` jako mapa absolutnych ścieżek i SHA-256. Suma map narzędzi z manifestu, hosta, referencji R4 i inwentarza ADAPTER, wszystkich artefaktów z projektu, samego projektu, kontraktu i host.json. Każdy wpis sprawdzany, żadnych braków ani nadmiaru. |
| ZATWIERDZENIE-KONTRAKTU.json | Oddzielna decyzja właściciela wiążąca kontrakt kanoniczny, skrót pliku inwentarza, sesję i tryb; bramka oczekuje wartości decyzji `ZATWIERDZAM KONTRAKT I INWENTARZ`. |
| ZGODA-WLASCICIELA.json | Odrębna, jednorazowa decyzja właściciela o wykonaniu tej sesji, z tymi samymi identyfikatorami, oczekiwany identyfikator decyzji `AUTORYZUJE JEDNA SESJE`. Wymagana do uruchomienia i oceny. |

Domknięcie narzędzi tworzy istniejąca funkcja `manifest_narzedzi_kvm3p.zbuduj` dla stałej `WEJSCIA` z nowej procedury. Repozytorium musi mieć czyste drzewo, zatwierdzony commit równy origin oraz zawierać zatwierdzony commit ADAPTER jako przodka. Hash każdego pliku narzędzia musi zgadzać się z blobem commita. Kontrakt powiązany z niezatwierdzonym drzewem lub bieżącym starym HEAD jest odrzucany. Dwa dokumenty decyzji są odrębne od inwentarza, aby uniknąć cyklicznej zależności skrótów.

Po odrębnej zgodzie właściciela procedura zapisuje `ZUZYTA.json` w trybie tworzenia wyłącznego, przed pierwszym wywołaniem uruchamiacza, z sesją, nonce, skrótami obydwu decyzji, kontraktu i inwentarza, czasem startu oraz MemAvailable. Awaria po zużyciu zachowuje znacznik i wszystkie częściowe dowody. Ponowne uruchomienie, zaakceptowana lub częściowa sesja, obce pliki i dowiązania blokują nowy przebieg. Wpisy uruchamiacza są oddzielnie wiązane z chronioną scope i nonce nadzoru. Sam dokument autoryzacji bramki zasobów nie jest zgodą właściciela na wykonanie natywne. Po zakończeniu runnera inwentarz plików dossier oraz uruchamiacza jest zapisany przed oceną, a przy ocenie weryfikowany ponownie.

Przyszłe polecenie sprawdzające po finalizacji to `/usr/bin/python3 -I -B narzedzia/brb/procedura_gpu_g4_native_6s5a.py sprawdz`. Tryby `uruchom` i `akceptuj` są przygotowane, ale pozostają niedostępne bez spełnienia warunków finalizacji. Model zaufania jak R4 obejmuje lokalną przestrzeń właściciela, ochronę przed kolizją, podmianą i użyciem obcego przebiegu; dokumenty są skrótowo powiązane, bez podpisu kryptograficznego.

## 5. Integracja offline, mutacje i regresje

Testy `testy/test_6s5a_gpu_g4_native_prep.py` uruchamiają właściwą klasę procedury i wszystkie trzy publiczne tryby. Host testowy przechwytuje wyłącznie granice zależne od rzeczywistego hosta, procesu chronionego i urządzenia. W testach pełnej integracji uruchamiacz jest odrębnym procesem testowym, runner i ocena działają jako osobne procesy, a urządzenie to kontrolowany serwer AF_UNIX na odrębnym PID z syntetycznym ELF i pamięcią fizyczną modelu. Rzeczywisty transport QMP negocjuje capabilities, kontroluje PID/UID i ID odpowiedzi. Polecenia stop/cont/pmemsave oraz odczyty tablic stron i rejestrów przechodzą przez ten transport. Runner tworzy rzeczywiste pliki dossier, ocena odczytuje je z dysku. W kontrolowanym serwerze analizowane odpowiedzi są fiksturami, zawierają jawne oznaczenia testowe, a kontrakty wiążą odrębne testowe artefakty i tryb testowy. Granica procesu nigdy nie wywołuje QEMU.

### Wyniki końcowych prób integracji

**29/29 zgodnych, 0 błędów, 45,331 s.** Poprawny przebieg testowy daje AKCEPTACJA-TESTOWA, 5566 spełnionych kontroli (wliczając indywidualne odpowiedzi protokołu), brak odrzuceń i brak braków; trzy obserwacje, prawidłowy kod procesu 0. Żadna pozytywna symulacja nie została opublikowana jako natywna.

| Przypadek | Wynik |
|---|---|
| Komplet poprawnej symulacji | AKCEPTACJA-TESTOWA, kod 0 |
| Brak osobnej zgody; brak końcowego zatwierdzenia | ZABLOKOWANE, kod 3 przed zużyciem |
| Niepełny inwentarz, także ponownie związany ze zgodami testowymi | ZABLOKOWANE |
| Obca sesja w kontrakcie lub w zgodzie | ZABLOKOWANE |
| Zmienione ISO | ZABLOKOWANE |
| Obcy profil GPU / dodatkowe `-S`, także ponownie związane | ZABLOKOWANE |
| MemAvailable 4095 MiB | ZABLOKOWANE przed zużyciem |
| Awaria uruchamiacza przy kompletnym dossier | ODRZUCONE, kod 1 |
| ALARM strażnika przy kompletnym dossier | ODRZUCONE |
| Brak QMP | NIEKOMPLETNE, kod 2 |
| Odmowa rozruchu BRB przed jądrem | Kod runnera 5, ocena NIEKOMPLETNE |
| Pominięcie G4-odmowa | NIEKOMPLETNE |
| Przekroczenie budżetu pętli | NIEKOMPLETNE |
| Zewnętrzny timeout uruchamiacza (124) przed sesją | Zachowane zużycie; ocena i powtórzenie ZABLOKOWANE |
| Kontrolowana awaria zapisu końcowego inwentarza przy dodatniej surowej decyzji | ZABLOKOWANE, brak opublikowanej decyzji końcowej |
| Sprzeczna rzeczywista długość used w DMA | ODRZUCONE |
| Zmieniona surowa odpowiedź w dzienniku QMP po ponownym związaniu inwentarza | ODRZUCONE |
| Dodatnia surowa decyzja i kod procesu 1 | ZABLOKOWANE, brak końcowej decyzji |
| Fałszywie dodatnia surowa decyzja mimo awarii uruchamiacza | ZABLOKOWANE przez niezależną bramkę |
| Istniejące wyniki; istniejący znacznik zużycia | ZABLOKOWANE |
| Druga próba uruchomienia, druga ocena i bezpośrednia próba runnera po zakończeniu | ZABLOKOWANE |
| Podmiana trybu testowego na natywny; nagłówek syntetyczny przy ponownie obliczonym inwentarzu | ODRZUCONE |
| Próba przekazania hosta testowego jako natywnego | ZABLOKOWANE |
| Rzeczywisty punkt wejścia bez końcowego kontraktu i zgody | Wszystkie trzy tryby ZABLOKOWANE, kod 3, brak przestrzeni docelowej |

Przeprowadzono dodatkową próbę `bramka/proba.py` przechodzącą przez faktyczny `uruchom_obciazenie.py`, działającego strażnika i prawdziwą systemd scope z limitami GPU. Proces testowy sprawdził metodami właściwej procedury `Host.ochrona` i `Host.nadzor_zywy` tożsamość rzeczywistej bramki nadrzędnej, żywych nadzorców oraz odczytał cgroup: memory.high = 2952790016, memory.max = 3221225472, memory.swap.max = 268435456 i cpu.max = 300000 100000. MemAvailable 4150 MiB. Uruchamiacz i strażnik zakończyły pracę poprawnie, kod 0. Próba dotyczyła wyłącznie lekkiego obciążenia hostowego o identyfikatorze `g4-np-bramka`. Nie uruchamiano urządzenia. Dokumenty rozruchu scope w tym i pozostałych testach hostowych są dokumentami nadzoru testów, nie zgodą na natywne kvm-gpu-f1.

### Mutacje

**Dziewięć nowych mutantów wykrytych, dziewięć kontrolowanych przypadków bazowych zgodnych.** Każdy mutant jest osobną kopią źródła, uruchamianą wyłącznie w uprzęży offline. Za wykrycie zaliczono dokładnie nieudaną asercję testu, po poprawnym teście bazowym; awaria importu lub infrastruktury nie stanowi wykrycia.

| Mutant nowej procedury | Wynik |
|---|---|
| Pominięcie kontroli tożsamości zgody właściciela | WYKRYTY |
| Pominięcie dokładności inwentarza, przy ponownie związanych decyzjach testowych | WYKRYTY |
| Pominięcie profilu kontraktu, przy ponownie związanym kontrakcie testowym | WYKRYTY |
| Pominięcie wymogu powodzenia uruchamiacza | WYKRYTY |
| Pominięcie pozytywnego wyniku strażnika | WYKRYTY |
| Pominięcie zgodności kodu procesu i decyzji | WYKRYTY |
| Pominięcie pochodzenia dossier syntetycznego | WYKRYTY |
| Wymuszenie natywnej decyzji dla symulacji | WYKRYTY |
| Publikacja dodatniej decyzji przed kompletnym inwentarzem końcowym | WYKRYTY |

`mutacje-r2/wyniki.json` SHA-256 `a4851a91d0ad8833f567eb603fc98403fc930c371b33bc053be8b8ff4a3aaf08`. Mutant wymuszający natywną surową decyzję jest nieważną, wydzieloną próbą wykrywania błędu; końcowa bramka odmawia jej publikacji i test rozpoznaje sprzeczność. Tego wyniku ani żadnego innego z fikstur nie zaliczono do akceptacji natywnej.

Powtórzona w oryginalnym, zatwierdzonym kodzie kampania ADAPTER daje **17/17 mutantów wykrytych, 21/21 przypadków mutacji i 21/21 bazowych przebiegów zgodnych**. Plik wyników `mutacje-adapter/wyniki.json` SHA-256 `ed7a55781ee5214e27d20d016d74e92b66e2aa086242ce21bf8932bcb3d8661e` jest bajtowo identyczny z końcowym wynikiem z GPU-G4-ADAPTER.

### Regresja i nadzór hostowy

| Przebieg | Wynik | Szczyt scope / min. MemAvailable |
|---|---|---|
| `g4-np-regresja`, pełne `test_6s5a_gpu_*.py` | 274/274, 207,501 s (250 historycznych i 24 wcześniejszej wersji integracji) | 706,9 MiB / 3570 MiB |
| `g4-np-integracja-final`, wcześniejsza integracja | 27/27, 38,929 s | 191,1 MiB / 3982 MiB |
| `g4-np-integracja-r2`, końcowa integracja | 29/29, 45,331 s | 206,7 MiB / 3936 MiB |
| `g4-np-mutacje`, wcześniejsza kampania | 8/8 + 8/8 | 217,0 MiB / 4027 MiB |
| `g4-np-mutacje-r2`, końcowa kampania | 9/9 + 9/9 | 255,1 MiB / 3962 MiB |
| `g4-np-mutacje-adapter`, kampania historyczna | 17/17 | 352,7 MiB / 4079 MiB |
| `g4-np-bramka`, rzeczywista scope hostowa | kod 0, nadzór OK | 25,7 MiB |

Regresja, integracja i kampanie mutacji były wykonywane sekwencyjnie pod rzeczywistym uruchamiaczem hostowym 768M/1G, swap 0. Wszystkie podsumowania strażników mają wynik OK, bez alarmów agenta i OOM. Próg 4096 MiB dotyczy przyszłego wykonania natywnego, próby hostowe korzystają z odrębnego progu 2048 MiB. Ustawiono pułapkę na wywołania QEMU w PATH. Żadnego wywołania nie odnotowano. Kontrolowany serwer testowy uruchamia jedynie interpreter Python, a rzeczywisty punkt wejścia posiada ustaloną absolutną ścieżkę programu i został zablokowany przed uruchomieniem.

Wcześniejsze przebiegi `t/` i `t2/` przeszły po 20/20 testów. Zachowano je wraz z `testy-1.log`, `testy-2.log` jako zastąpione przez `t4/`, po rozszerzeniu niezależnej kontroli chronionej bramki, utrwalania skrótów inwentarza i powiązania QMP. `t3/` należy do pełnej regresji wcześniejszego zestawu 24 testów. Przebieg `t4/` (27/27) zachowano po korekcie kolejności publikacji końcowej decyzji. Ostateczny `t5/` obejmuje dodatkowo timeout zewnętrzny i awarię zapisu inwentarza. Wersje źródeł przed korektą i ich wcześniejszy inwentarz znajdują się w `wersja-przed-korekta/`. Każdy wynik negatywny, mutowany oraz częściowy pozostał w swojej przestrzeni testowej. Powtórzenie integracji automatycznie wybiera nowy krótki katalog albo korzysta z nowego katalogu podanego przez zmienną testową `G4_NATIVE_TESTY`. Kampania mutacji wymaga nowego katalogu wyników. Oryginalny punkt wejścia nie korzysta z tych zmiennych.

## 6. Integralność historyczna

Weryfikacje przed i po wszystkich testach są bajtowo zgodne. Pliki `historia-przed.log`, `historia-po.log` i `historia-po-r2.log` mają SHA-256 `cb810142a0b82fe16891a15c1ccba40e67a3c5b2a05c9b836d7e740f3ebe45a2`. Zweryfikowano wszystkie udokumentowane inwentarze wcześniejszych etapów GPU metodą R4, z historycznymi skrótami źródeł odnoszonymi do właściwych commitów. Trzy różnice systemowe oraz dwie współdzielone ścieżki EFI w starym inwentarzu kvm-gpu-1 odpowiadają dokładnie zapisowi R3/R4. Odzyskane referencje pozostały tylko do odczytu.

| Inwentarz / decyzja | Wynik |
|---|---|
| GPU-G4-PREP | 400/400 zgodnych |
| GPU-G4-ADAPTER | 14 593/14 593 zgodnych |
| kvm-gpu-2 końcowy | 301/301 zgodnych, SHA-256 `ac15e95314fe58fe8a60112ace4be120c7134482f961b65b3c0b50b45ad70e4e` |
| kvm-gpu-2 | Historyczna AKCEPTACJA-NATYWNA, 7/7, G3/G5 potwierdzone, zachowane zużycie i decyzja |
| kvm-gpu-1 | Historyczne ODRZUCONE, zachowane zużycie i decyzja |
| GPU-NATIVE-PREP, ADAPTER, DESKTOP-OWN-R, MODESET-R, NATIVE-FINAL, PROFILE-R i PROFILE-AUD-R; wcześniejsze finalizacje i dossier | Wszystkie zweryfikowane wg list R3/R4, bez nowej rozbieżności |

| GPU1-R i EFI | SHA-256 |
|---|---|
| ELF | `58519fb8b733ea507128383351d69065a99455cd0fefe14bf1eac6d590d8ff0b` |
| Stripped | `460cc88a06d49db2d79f340fe4a55efad118699593f285a2e59a77920a1dc7a2` |
| ISO | `9adf37931b816dfea7703a76942f1894674e4b7c5a00a9f6b34f918e1b6be69e` |
| Odzyskany BRB EFI | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` |
| Odzyskany instalator EFI | `30d596b7fe3eebab917da381edff280744b14854d573b226ef421721b8b2a06e` |

Polityki historyczne i pliki zatwierdzone ADAPTER pozostały w swoich tożsamościach. Nie zmieniono produkcji, nie wykonano instalatora, nie zastąpiono żadnych wcześniejszych autoryzacji lub decyzji. Nie wykonano commitu, pushowania ani tworzenia gałęzi.

## 7. Pliki proponowane do commitu

| Plik | SHA-256 |
|---|---|
| `narzedzia/brb/procedura_gpu_g4_native_6s5a.py` | `ac6571cbd94eea327e29de0ed89997c495fe5d0f679197fc92a2adec4baca8a2` |
| `narzedzia/brb/gpu_g4_transport_6s5a.py` | `640d84bfeaeea25ae2687d4baf15976fbe1556b0514670d64d96cdba125328ab` |
| `narzedzia/brb/sesja_gpu_g4_native_6s5a.py` | `614b461610cf25ac47459fe55290d308512ab49d5e73a1fb35ead98b88798fa6` |
| `narzedzia/brb/mutanty_gpu_g4_native_6s5a.py` | `3484536912b195648e4399ffb67724c01d54f52741a55c76d0131bda5ca2434f` |
| `testy/test_6s5a_gpu_g4_native_prep.py` | `4dbb740ffe1a673aa161a325307331edf63bacbaeda8879b128aa37bfff2f4c2` |
| `docs/brb/faza-6-s-5a-gpu-g4-native-prep.md` | niniejszy raport, skrót w oddzielnym wykazie plików |

Projektowane domknięcie wykonawcze obejmuje 33 moduły; `manifest-narzedzi-PROJEKT.json` SHA-256 `d8b0dde412afe00312df4111d887b35e73d3b614e1650837a1089d29a55262b4`. Ten plik jest materiałem do przeglądu, nie końcowym manifestem wykonania. Niezatwierdzony commit został poprawnie zablokowany przy rzeczywistej kontroli repozytorium.

## 8. Ograniczenia i decyzja

Integracja pętli, transportu, polityki, bramek i granicy procesu została sprawdzona z syntetycznym urządzeniem i rzeczywistymi procesami hostowymi. Właściwe zachowanie natywnego QEMU, rzeczywiste trzy obserwacje i rzeczywista odpowiedź urządzenia w sesji kvm-gpu-f1 wymagają odrębnej autoryzowanej sesji. QMP ujawnia tożsamość kontrolera i stan VirtIO, a wniosek o zachowaniu scanoutu A opiera się na surowym zakończeniu, śladzie, stanie sterownika i przypiętej analizie modułu. Dodatkowy surowy bufor DMA sprzed modyfikacji szerokości nie jest przechwytywany w zatwierdzonym ELF; jego wartości wynikają z instrumentacji, struktury i zatwierdzonego śladu. Nie deklaruje się bezpośredniego niezależnego pomiaru aktualnego zasobu scanoutu ani walidacji fizycznego sprzętu/IOMMU. Brak lub awaria pomiaru pozostają podstawą odmowy akceptacji.

Po decyzji i commicie właściciela konieczna jest odrębna finalizacja offline z kompletnym aktualnym inwentarzem hosta oraz kontraktem przypiętym do zatwierdzonych blobów. Następnie wymagana jest osobna zgoda właściciela na jedno rzeczywiste wykonanie. Stan wejściowy jest obecnie celowo niezwiązany z końcowym kontraktem. ZT-12 i 6-S.5a pozostają otwarte. Nie przygotowano f2–f4 i nie rozpoczęto 6-S.5b.

Dowody etapu zachowano w `.brb-build/6s5a-gpu-g4-native-prep/`. Końcowy inwentarz `inwentarz-native-prep.sha256` zawiera 20 386 wpisów, 20 386/20 386 zgodnych, SHA-256 `bf09c2b65c6f99c3af35a000706eb6731f58c779c95f145d4024b21683018241`. Obejmuje pliki dowodów, wszystkie zachowane przebiegi i proponowane źródła, z wyłączeniem samego inwentarza, wykazu `pliki-proponowane.sha256` i niniejszego raportu.

**READY FOR COMMIT GPU-G4-NATIVE-PREP**

QEMU launches 0

Native acceptance NOT PERFORMED

Future native execution authorization NOT GRANTED

Oczekiwanie na decyzję właściciela.
