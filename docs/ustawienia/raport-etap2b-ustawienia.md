# Ustawienia — etap 2B: integracja i odbiór funkcjonalny

Data prac: 10–11 grudnia 2026. **Status ogólny: PARTIAL — brak pełnej akceptacji.**
Funkcjonalność Ustawień potwierdzono w rzeczywistym Bursztyn OS uruchomionym w QEMU.
Nierozstrzygnięte błędy magazynu danych i wskazane niżej luki testowe pozostają oddzielnymi ograniczeniami.

## Stan i zachowanie istniejącej pracy

Gałąź przed pracami i po implementacji: `feature/ustawienia`.
HEAD: `0fbc4ce828114b0857315ad2df778e5b7359305d`; zastano niezacommitowaną implementację etapu 2.
Nie wykonywano checkout, commit, push, merge, clone, tworzenia repozytorium, gałęzi ani worktree.
Przeczytano poprzedni raport i jego dowody. Zachowano je bez zastępowania.

Dowody tego etapu: `docs/ustawienia/dowody-etap2b-2026-12-10/` (dalej: **D**).
`D/stan-poczatkowy.patch`, `stan-poczatkowy.json`, `zrodla-poczatkowe.sha256`
utrwalają zastaną pracę; `.stage2b-build/before/` zachowuje wcześniejsze obrazy i programy.
Nowe obrazy mają odrębne ścieżki. Nie zmieniano BRB ani artefaktów migracji BRB.
Wyniki generowane przez fuzzing odłożono do `D/fuzz-generated/`; historyczne,
początkowo czyste pliki metryk i ziarna przywrócono bajtowo z zastanego HEAD.

## Wprowadzone zmiany funkcjonalne

* Instalator: usunięto sztywne komunikaty procentowe z `jadro/gui/instalator.cpp`.
  Istniejące `set_progress` jest wspólnym źródłem stanu dla GUI i portu szeregowego.
  Tapety obejmują 75–90, osobna faza galerii 90–92, weryfikacja 92–99.
  Stan COMPLETE/100 następuje dopiero po istniejącej weryfikacji instalacji.
  Nie zastosowano filtrowania błędnych wartości ani maskowania regresji przez obcinanie postępu.
* Broker: rozszerzono istniejący protokół i kolejkę BWS, bez nowej usługi lub drugiej kolejki.
  Walidacja obejmuje dokładny rozmiar, wersję, flagi, pola zarezerwowane, brak SHM,
  terminację napisów i ścisły UTF-8. Tożsamość nadawcy nadal pochodzi z jądra.
  Generacja procesu usuwa stare wpisy PID; zakończenie procesu nie zeruje budżetu
  3 zgłoszeń/30 s. Dodano globalny budżet 24/30 s do tej samej stałej struktury.
  Pozostają ograniczenia 16 wpisów i 4 wpisów aplikacji na PID oraz ochrona nieprzeczytanych wpisów systemowych.
* Zapis polityki wygaszania: publikacja do monitora następuje po udanym zapisie i FLUSH.
  Niepotwierdzonego kandydata z cache nie stosuje opóźniona flaga MODIFY.
  Monitor po pierwszym odczycie startowym przyjmuje wyłącznie zatwierdzone publikacje.
  Błąd FLUSH pozostawia poprzednią politykę runtime; nie obiecuje transakcyjnego
  wycofania kandydata z cache ani jego niemożności późniejszego utrwalenia.
* Ustawienia: odrzucenie toastu nie zmienia udanego zapisu w błąd.
  Pojedyncze, ponownie używane natywne `OknoDialogowe` zapewnia przejściową informację
  przez istniejący mechanizm aplikacji. Nie przywrócono stałego komunikatu inline.
* Bezczynność: atomowy stan fizycznych klawiszy, rozróżnienie powtórzeń i zwolnienia,
  tłumienie całego gestu wybudzającego klawiatury/myszy oraz tekstu.
  Przytrzymany klawisz lub przycisk uniemożliwia wygaszenie.
  Brak HPET jest jawnie logowany i wyłącza automatyczną politykę.
  Użyto istniejących zaufanych wejść i pętli PID 0; nie dodano wątku ani pętli aktywnego oczekiwania.
* DPI: niezmaksymalizowane Ustawienia mieszczą się w obszarze roboczym po zmianie skali.
  Wykorzystano istniejący Viewport; pionowy krok przewijania odpowiada wysokości pisma,
  poziomy istniejącej skali. Zachowano logiczny rozmiar okna i wygląd BursztynUI.
  Końcowa kontrola zrzutów wykazała, że akcent wybranej kategorii ginął w stanach
  hover/focus/pressed. Poprawiono te stany wyłącznie w nawigacji Ustawień;
  dodano osiem asercji zachowania koloru dla aktywnej i pozostałej kategorii.
* Narzędzia: odczytowa weryfikacja instalacji korzysta z istniejącego czytnika BSP2
  obsługującego bloki pośrednie. Usuwa to ograniczenie 1 MiB starego pomocniczego
  czytnika podczas sprawdzania czcionki emoji 4 813 824 B. Walidator/importer nie został zmieniony.

## Instalator i VirtIO-BLK

**PASS — poprawność postępu i jedna zakończona instalacja AHCI.**
Jednorazowy nośnik `.bsf-test/installed-sec-195tsgq6`:
`0,10,12,20,30,30,40,45,50,60,70,75,80,90,90,92,100`.
Surowy log: `D/qemu/installer-ahci-02/serial.log`.
Po 90 WALLPAPERS jest 90 GALLERY, następnie 92 VERIFY. Przed 100 COMPLETE
zweryfikowano 126 plików, 21 353 258 bajtów i 422 segmenty.
Istniejące asercje monotoniczności wykonały się bez osłabienia.

Pierwsze wywołanie wrappera tej instalacji zakończyło się kodem 1 dopiero w hostowym
odczycie dużej czcionki przez stary limit 1 MiB. Zachowano ten log.
Nowy niezależny weryfikator potwierdził 16 zasobów, dokładne bajty/hash plików,
GPT, BSP2, metadane, marker, bloki pośrednie i pliki ESP.
Dowód: `D/qemu/installed-files-ahci-02.json`, `D/logi/installed-files-ahci-02.log`.
SHA-256 nietkniętego 64-MiB sentinela:
`3b6a07d0d404fab4e23b6d34bc6696a6a312dd92821332385e5af7c01c421351`.
Nie jest to stwierdzenie, że pierwotny wrapper zakończył się kodem 0.

**PARTIAL — niezawodność AHCI.** Wcześniejsza próba
`.bsf-test/installed-sec-pdh1r97a` przerwała się przy 80 WALLPAPERS z timeoutem AHCI.
Nie było fałszywego 100; sentinel pozostał bez zmian.
Dowody: `D/qemu/installer-ahci-01/`, `ahci-failed-integrity.json`.

**BLOCKED — przyczyna timeoutu VirtIO-BLK nie została dowiedziona ani naprawiona.**
Nowa reprodukcja `.bsf-test/installed-sec-t6qetr8y`:

```text
TIMEOUT op=read lba=16 sectors=1 elapsed_ms=5031 limit_ms=5000 reason=deadline
QUEUE avail=50956 used=50955
QUEUE lastused=50955 free=253
QUEUE irqs=49761 msix=1
```

Źródła i dowody: `sterowniki/virtio/virtio_blk.cpp`,
`D/qemu/installer-virtio-01/`, `D/qemu/virtio-failed-host-and-sentinel.json`.
Przy timeoutcie urządzenie nie opublikowało kolejnego wpisu used; pozostawało
jedno żądanie z trzema deskryptorami. Sam brak IRQ nie wyjaśnia tego obrazu:
sterownik sprawdza również used przez polling. Reprodukcja przy LBA 16 osłabia
hipotezę błędu wyłącznie na granicy geometrii (wcześniej LBA 8388601), lecz nie
rozstrzyga transportu, publikacji kolejki, urządzenia QEMU ani harmonogramowania.
Brak throttlingu CPU i niskie średnie PSI po zdarzeniu nie wykluczają opóźnienia
hosta w dokładnym momencie żądania ani wpływu TCG.

Kod algorytmu VirtIO-BLK jest taki jak w HEAD; zmiana tego etapu dodaje wyłącznie
ograniczone logi stanu przed resetem, bez adresów DMA. Ostatnie dodatkowe pola
capacity/outstanding skompilowano, lecz nie mają kolejnej natywnej reprodukcji.
Zachowano termin 5000 ms, reset, walidację completion/cookie/długości,
własność DMA i cleanup; nie dodano retry ani ignorowania błędów.

Wcześniejszy obraz etapu 2 już odtwarzał timeout. Nie ma zweryfikowanego, czystego
obrazu zbudowanego z samego wskazanego commita: zachowane prywatne ELF-y i zgodność
LOAD nie dowodzą czystości źródeł. Przy zakazie checkout/worktree i nadpisania
buildów nie wykonano wiarygodnego porównania czystych baseline'ów. Nie można
przypisać usterki do rozwoju Ustawień ani dowieść, że poprzedza cały etap 2.
Duży redesign sterownika pozostaje poza tym etapem i wymaga osobnego zakresu prac.

## Dowody natywne Ustawień i powiadomień

* `D/qemu/normal-final/results.json` — **PASS**, normalny obraz build-05:
  wszystkie piksele czarne po zamknięciu Ustawień, wybudzenie klawiaturą i myszą,
  brak pozostawionych stanów wciśnięcia, kliknięcie wybudzające nie otwiera Start,
  natychmiastowe domyślne 0, brak wygaszenia przez kolejne 65 s,
  zmiana motywu `baltyckanoc`, sześć kategorii, 850×500, minimalizacja/odtworzenie tego samego PID,
  toast równocześnie z interaktywną listą; bez wykrytych faultów jądra/aplikacji.
  Późniejszy build-07 zmienia tylko style zaznaczenia nawigacji; kod zapisu,
  monitora, brokera i sterowników jest ten sam. Końcowy obraz ma osobną ścieżkę
  `.stage2b-build/final/`; starszy build-05 pozostaje zachowany.
* `D/qemu/persistence-save-final/` i `persistence-verify-final/` — **PASS**:
  normalne finalne pliki na prywatnej kopii zakończonej instalacji AHCI,
  zapis 60, zimny start, runtime 60. Odczyt offline potwierdza `b"60"`, poprawne
  metadane i sentinel (`persistence-offline-final.json`). To aktualizacja fixture,
  a nie kolejna świeża instalacja. Jej pochodzenie zapisano w
  `.bsf-test/stage2b-persistence-final-02/stage2b-fixture.json`.
* Ten sam scenariusz zapisu — **PASS**: odrzucenie czwartego toastu przez limit
  powoduje przejściowe natywne potwierdzenie sukcesu; polityka nadal 60,
  zapis nie jest błędnie zgłaszany jako nieudany, aplikacja reaguje na nawigację.
* `D/qemu/save-failure-01/` — **PASS, diagnostyczny błąd przed mutacją**:
  rzeczywiste IPC pokazuje „Nie udało się zapisać ustawień energii.”,
  bez sukcesu i bez zastosowania 60; runtime pozostaje 0, aplikacja responsywna.
  Osobny ELF/ISO zawiera compile-only `BURSZTYN_DIAG_SETTINGS_WRITE_FAIL`.
  Brak interfejsu przełączania w runtime i brak tego kodu w normalnym publicznym
  kernelu. Nie jest to dowód fizycznej awarii FLUSH ani odzyskiwania po odcięciu zasilania.
* `D/qemu/notifications-03/` — **PASS**, osobna aplikacja PZB 4, wyłącznie GUI,
  rzeczywiste IPC: poprawne info/sukces/ostrzeżenie; błąd typu 3 przyjmowany
  jako ostrzeżenie aplikacji zgodnie z ochroną alarmów systemowych.
  Odrzucono błędne wersje koperty i treści, rozmiary 343/345, flagi,
  reserved, brak NUL, niepoprawny UTF-8, typ i timeout. Odrzucono odczyt kolejki,
  przejęcie pasywnej powierzchni i zamknięcie stałego endpointu.
  Tytuł „System” nie podszywa się pod system: faktyczny nagłówek „Aplikacja: Probe”.
  Osobny proces bez GUI otrzymał odmowę IPC. Automatyczne znikanie i zachowanie
  fokusu klawiatury/myszy potwierdzono natywnie.
* `D/qemu/notifications-flood-final/` — **PASS**, ponowny kompletny scenariusz IPC
  i trzy serie łącznie 15 000 odrzuconych żądań. Przy dwóch kolejnych seriach
  10 000 żądań: 456750 wolnych ramek przed i po, 257634304 B zarządzanych,
  276635648 B zajętych lub zarezerwowanych; fokus zachowany. Jest to test
  ograniczonej pamięci w tej próbie, bez deklaracji nieograniczonego testu długotrwałego.
* `D/qemu/dpi-09/` — sześć kategorii i minimalizacja/odtworzenie przy 100/125/150%
  **PASS jako podzakres**; cały stary przebieg zakończył się błędem następnej skali.
  `D/qemu/dpi-final/` — **PASS całego przebiegu** przy 175/200%, sześć kategorii,
  przewijanie poziome w obie strony i odtworzenie tego samego PID.
  Zawartość większa od ekranu przy 200% pozostaje przewijalna, nie jest automatycznie
  pomniejszana. Starsze błędne próby narzędzia DPI zachowano, nie zaliczono ich w całości.
* `D/qemu/minimum-final/` — **PASS**, końcowy build-07, wszystkie sześć kategorii
  przy 800×480, maksymalizacja/odtworzenie i polskie treści. Zrzut
  `resized-energia.png` pokazuje trwały akcent wybranej kategorii pod fokusem,
  dostępne przyciski zapisu i poprawne zawinięcie wyjaśnienia uśpienia.
* `D/qemu/dpi-final-build07/` — **PASS**, końcowy build-07 przy 200%:
  wszystkie kategorie, przewijanie poziome w obie strony i minimalizacja/odtworzenie
  tego samego PID. Poprawkę stanów nawigacji sprawdzono na końcowym ISO.
* `D/qemu/notifications-lifecycle-final-02/` — **PASS dla podzakresu PID**:
  PID 4, generacja 5→6, brak obejścia limitu, brak starych wpisów nowego procesu,
  sprzątanie zakończonego nadawcy i ponowne otwarcie okna czasu.
  **PARTIAL dla całego scenariusza**: osiem osobnych pakietów uruchomiło się,
  kolejka osiągnęła 16 wpisów; końcowa asercja limitu nie przeszła, bo upłynęło
  okno 30 s (epoch 81370→114990). Nie dowodzi to błędu limitu.
  Wcześniejszą próbę przerwał prawidłowy zakaz drugiej instancji tego samego pliku.
  Oba nieudane przebiegi zachowano.
* `D/qemu/notifications-lifecycle-manual/` — **PASS dla natywnego limitu globalnego**:
  osiem aplikacji uruchomiono przed rozpoczęciem serii. Jedna epoka 147869,
  dokładnie 24 przyjęte zgłoszenia i 16 wpisów kolejki; kolejne zgłoszenia
  odrzucono także dla nadawcy z odnowionym budżetem indywidualnym.
  Po 60 000 odrzuconych żądań ostatnie 10 000 nie zmieniło pamięci:
  318 836 736 B zarządzanych przed i po. **PARTIAL całego przebiegu**:
  późniejsze zamykanie dziewięciu okien zakończyło się `probe termination` timeout.
  `notifications-lifecycle-manual-02/` również potwierdził 24 zgłoszenia w jednej
  epoce, lecz asercja pamięci wykryła przyrost 31 ramek / 126 976 B.
  Zachowano oba wyniki; nie ukryto niezaliczonej asercji.
* `D/qemu/notifications-lifecycle-resumed-01/` — limit, PID i pamięć **PASS**,
  ale zamykanie okien ponownie zakończyło się timeoutem. Obserwacja ujawniła,
  że fokus zmieniał się jeszcze po wywołaniu QMP `send-key` z opóźnionym
  zwolnieniem klawiszy. Nie zaliczono całego tego przebiegu.
* `D/qemu/notifications-lifecycle-resumed-02/` — **PASS całego scenariusza**:
  automat potwierdza każde fizyczne naciśnięcie i zwolnienie Alt/Tab oraz
  zakończenie nadawcy przed zwolnieniem kliknięcia zamykającego.
  Nie zapisuje pamięci gościa ani nie nadaje uprawnień. Zachowano wszystkie
  asercje; pomiar bazowy następuje po aktywacji okna wysyłającego flood.
  PID 4 zmienił generację 5→6 bez obejścia limitu i bez starych wpisów.
  Dziewięć procesów, globalne 24 zgłoszenia w jednej epoce 142387,
  kolejka 16 wpisów, łącznie 60 000 odrzuconych żądań.
  Podczas ostatnich 10 000: pamięć zarządzana 318 709 760→318 332 928 B
  (441839→441931 wolnych ramek), brak wzrostu. Zamknięto wszystkie dziewięć
  procesów i potwierdzono brak ich wpisów w kolejce. Po zakończeniu nadawców:
  250 126 336 B zarządzanych, wobec 250 048 512 B przed pierwszym uruchomieniem
  (pozostałość 77 824 B obejmuje cache i inne procesy, nie przypisano jej brokerowi).
  Osobny proces bez GUI otrzymał odmowę. Brak PF/GP/panic/user fault w logu.
  To ograniczona czasowo próba, nie dowód braku dowolnego wycieku długotrwałego.
* `D/qemu/activity-final/` — **PASS, osobny diagnostyczny obraz, normalne zapisy**:
  działająca aplikacja Ring 3, istniejące PCM/HDA i zaakceptowany toast podczas
  wygaszenia. Ekran pozostaje czarny, licznik odtworzonych ramek rośnie
  2 852 864→2 900 992, callbacki 6780→6890, błędów PCM 0.
  WAV z okresu czarnego ekranu: 49 152 ramek, szczyt 3765, dźwięk niezerowy.
  Wybudzenie przywraca ten sam proces.
* `D/qemu/network-final/` — **PASS, końcowe normalne ISO build-07**:
  istniejący Husarz, bez nowych praw, uruchamia odroczony fetch po 65 s.
  Host odnotował payload po wygaszeniu, następnie `/ack.txt` wysłany dopiero po
  odebraniu i przetworzeniu 1024 bajtów przez natywny runtime JS. Oba zrzuty
  w tym okresie pozostają całkowicie czarne; klawiatura przywraca ten sam PID.
  Test dotyczy HTTP/VirtIO-Net w QEMU, nie wszystkich protokołów lub długich transferów.
* `D/qemu/developers-final/` — **PASS**: trzy i dwa nazwiska, polskie znaki,
  nazwiska wieloczłonowe i łączniki, zmiana treści widoczna po Refresh,
  pusty/brakujący/uszkodzony UTF-8/za duży plik 65 537 B.
  Po 10 odświeżeniach poprawnego i za dużego pliku: 455826 wolnych ramek
  przed i po, bez duplikatów. W normalnym systemie zasób wdrożony pod
  `/dane/programisci/programisci.txt`; dystrybuowany plik pozostaje pusty,
  bez syntetycznych nazwisk. Fixture czasowy działa wyłącznie w prywatnym ELF-ie.

## Pamięć i rozmiary

Pomiary odczytują bitmapy PMM w zatrzymanym gościu, bez zapisów do pamięci gościa.
`managed = (available_frames − free_frames) × 4096` oznacza zajęte zarządzane ramki.
`used_or_reserved = guest RAM − free_frames × 4096` obejmuje również rezerwacje,
firmware i ramki poza pulą dostępności. To nie jest RSS QEMU ani sama sterta aplikacji.
RAM przydzielony gościowi: 2 GiB; nie należy przedstawiać tej pojemności jako zużycia.
Cache BSP2, grafika, fonty i inne aktywne procesy są uwzględnione w pomiarze.

Porównywalny jeden przebieg normalnego build-05, przed ostatnią zmianą stylu
(`D/pomiary-pamieci-normal-final.json`; nie mieszano go z diagnostycznymi buildami):

| Stan | Zajęte zarządzane B | Zajęte lub zarezerwowane B |
|---|---:|---:|
| Pulpit bez Ustawień | 235003904 | 254005248 |
| Ustawienia otwarte | 254722048 | 273723392 |
| Programiści | 261079040 | 280080384 |
| Jeden toast przy Ustawieniach | 262230016 | 281231360 |
| Wygaszenie po zamknięciu Ustawień | 238374912 | 257376256 |
| Pulpit przywrócony | 238374912 | 257376256 |

W `normal-01` po 20 odświeżeniach Programistów liczba wolnych ramek pozostała
455910. W odrębnym diagnostycznym `notifications-03` stan Shell+Probe+kilka toastów
zajął 257576960 B zarządzanych, po zniknięciu toastów 257327104 B.
Ten pomiar obejmuje uruchomienie dodatkowych aplikacji; nie jest kosztem samych toastów.
Pojedynczy bufor pasywnego toastu w normalnym przebiegu: 94 224 B.
Nie dodano bufora obrazu do samego wygaszania; ramki przed/po wybudzeniu są identyczne.
Brak wzrostu w tych próbach nie dowodzi braku wszystkich możliwych wycieków.

Końcowe artefakty i SHA-256: `D/artefakty-koncowe-03.json` (wersje 01/02 zachowane):

| Plik | Bajty |
|---|---:|
| `.stage2b-build/final/BursztynOS-etap2b.iso` | 52725760 |
| `.stage2b-build/final/system_operacyjny.bin` — prywatny ELF z symbolami | 14383216 |
| `.stage2b-build/final/isodir/boot/system_operacyjny.bin` — publiczny kernel | 9343968 |
| `ustawienia.bin` / `ustawienia.elf` | 401248 / 497512 |
| `menedzer_okien.bin` / `menedzer_okien.elf` | 610040 / 757224 |
| `instalator.bin` / `instalator.elf` | 356112 / 416768 |

## Build i regresje

**PASS** — GCC/G++ 13.3.0, sekwencyjne `make -j1`, odrębne KERNEL/ISO/ISO_DIR,
istniejący pipeline ISO, strip/public-private, walidacja BSF i wdrożenia zasobów.
`D/logi/final-build-07.log` jest końcowym buildem produkcyjnym; wcześniejszy
`final-build-06.log` zawiera błąd brakującego include wyłącznie w nowym teście hostowym,
poprawiony bez usuwania asercji. Obrazy diagnostyczne nie podmieniają normalnego ISO.
Ponowna kontrola hash po wznowieniu: `D/resume-artifact-checks.json`; wszystkie
końcowe pliki zgodne z manifestem 03, `git diff --check` bez błędów. Po build-07
zmieniano tylko automat testu cyklu życia i raport; nie wymagało to nowego ISO.
Kontrola hash potwierdziła odrębne artefakty oraz brak kodu fault-injection i modułów
testowych w normalnym obrazie.
Przed ciężkimi operacjami sprawdzano RAM/dysk; wykonywano pojedynczy build lub QEMU.
Ostatnie kontrole wykazywały około 15–16 GiB dostępnego RAM hosta i 4,7–5 GiB dysku.
Nie zmieniano globalnych ustawień hosta ani istniejących parametrów sanitizerów.

`D/logi/final-build-regressions-01.log` oraz `final-build-05.log`:

* Stage 2B core: 10 000 cykli zalewania, generacje PID, UTF-8, budżety, granice czasu,
  wybudzenie, publikacja tylko po utrwaleniu, postęp instalatora.
* Settings Stage 2: 22 600 asercji, ASan/UBSan/LSan; zasobnik 1468 sprawdzeń.
* Storage/BSP2 10 718; przenoszenie katalogów/plików 138; motywy/energia 2734.
* Programiści 1000 przeładowań; model 41 240 B, pamięć chwilowa ≤106 776 B
  (są to rozmiary struktur hostowych, nie zużycie RAM gościa).
* Klawiatura USB, produkcyjne TEXTINPUT/dialogi 7293; SSP 2007.
* BUR v2/W^X i 10 000 losowań ASLR; osiem istniejących zestawów fuzz smoke.
* Kompozytor 8 708 969; przywracanie popupów 98 492; autoryzacja BWS56 3089;
  rejestracja taskbara 86. Wszystkie wymienione testy zakończyły się PASS.

Końcowy build-07: Settings **22 608** asercji ASan/UBSan/LSan, Stage 2B core PASS,
VirtIO PCI **189 PASS / 0 FAIL**, izolacja konfiguracji aplikacji **48 / 0**,
parzystość diagnostyki wejścia **12 porównań PASS** (odrębny katalog UUID, bez
zastępowania historycznych wyników). Regresje obejmują istniejące timeouty,
reset i zasady kolejki/DMA; nie dowodzą braku usterki obserwowanej wyłącznie w QEMU.

`D/logi/mutations-final-02/results.json`: **PASS**, kontrola i 15 odrzuconych mutantów:
UTF-8, wersja, flagi, reserved, rozmiar, timer 0/underflow, gest wybudzający,
przytrzymany klawisz, utrwalenie, opóźniona publikacja, reset PID, globalny limit,
autoryzacja i przedwczesne 100. Starsze nieudane przebiegi testów także zachowano.

Ring 3, PZB/BZL, ASLR, NX, fizyczne W^X, SMEP/SMAP, SSP, walidacja BWS i własność
zasobów pozostają w istniejącej architekturze; nie usuwano kontroli, by zaliczyć testy.
Zwykłe pakiety testowe nie otrzymują uprawnień systemowych. Zaliczone regresje
nie stanowią pełnego audytu bezpieczeństwa całego OS.

## Ograniczenia i macierz pozostałej akceptacji

| Wymaganie | Status | Granica dowodu / dalsza praca |
|---|---|---|
| Jedno źródło postępu, brak cofania, uczciwe 100 | PASS | Natywny zakończony AHCI + asercje i sprawdzenie plików/sentinela |
| Niezawodność instalacji AHCI | PARTIAL | Jedna próba timeout, jedna zakończona; nie ukryto błędu wrappera hostowego |
| Timeout VirtIO-BLK i przypisanie do baseline | BLOCKED | Brak dowiedzionej przyczyny i czystego porównawczego obrazu |
| Zapis, runtime po sukcesie, zimny restart | PASS | Normalny finalny kod na zainstalowanym BSP2/AHCI |
| Błąd zapisu i polski toast | PASS | Kontrolowany diagnostyczny błąd przed mutacją |
| Rzeczywista awaria FLUSH/utrata zasilania | NOT RUN | Host sprawdza odmowę publikacji; nie wykonano natywnego power-cut |
| Udany zapis przy odrzuconym toaście | PASS | Natywny limit i przejściowy dialog sukcesu |
| Niedostępny broker / restart WM | PARTIAL | Wspólna ścieżka błędu transportu; natywny fixture bez WM zatrzymuje splash handshake, nie potwierdza reakcji po utracie WM |
| Poprawne/błędne IPC, brak GUI, podszywanie | PASS | Osobne procesy Ring 3; typ błędu aplikacji zachowuje poziom ostrzeżenia |
| Cztery odrębne wizualne poziomy aplikacyjne | PARTIAL | Zgłoszenie error przyjęte, lecz mapowane na ostrzeżenie przez istniejącą ochronę alarmów systemowych; nie przyznano nowego prawa |
| PID reuse, generacja, sender exit | PASS | Lifecycle-resumed-02: generacja 5→6, brak obejścia budżetu; zamknięcie dziewięciu nadawców i usunięcie ich wpisów |
| Globalny limit w jednym natywnym oknie | PASS | Pełny przebieg lifecycle-resumed-02: 24 przyjęte, jedna epoka; wcześniejsze błędy testu zachowane |
| Pełna kolejka i ochrona 16 nieprzeczytanych systemowych | PARTIAL | Native 16 wpisów i wymiana aplikacyjnych; odmowa przy samych systemowych hostowo |
| Fokus, auto-dismiss, popup interaktywny + toast | PASS | Natywnie, normalne ISO i osobna aplikacja |
| Aktywny toast podczas zmiany DPI, rozdzielczości i motywu | PARTIAL | Sprawdzono osobno toasty, motyw i skale Ustawień; nie wykonano pełnej natywnej macierzy zmian przy widocznym toaście |
| Ręczne zamykanie pasywnego toastu | BLOCKED | Odroczone z powodu opisanej niżej architektury wejścia |
| Timer, zły config, HPET unavailable | PARTIAL | Host/granice i jawna ścieżka w kodzie; natywny brak HPET nieuruchomiony |
| Zaufane wejście i brak fabrykowania przez Ring 3 | PARTIAL | Native USB, źródła systemowe współdzielą istniejącą ścieżkę; wszystkich urządzeń fizycznych nie odtworzono natywnie |
| Niezależność od Settings, keyboard/mouse wake, brak ukrytych kliknięć | PASS | Normalny finalny obraz, pełne terminy 60 s |
| Modeset przy wygaszonym ekranie | PARTIAL | Obsługa generacji/geometry w kodzie i kompozytorze hosta, brak natywnego scenariusza |
| Aplikacja, PCM i toast podczas wygaszenia | PASS | Natywny licznik PCM + WAV + czarne zrzuty; osobny diagnostyczny obraz |
| Sieć podczas wygaszenia | PASS | Natywny HTTP/VirtIO-Net i potwierdzenie odbioru przez Husarza; długi transfer/protokoły inne niż HTTP nieweryfikowane |
| Programiści: wszystkie żądane fixture i Refresh | PASS | Natywne fixture, brak nazw syntetycznych w dystrybucji |
| Motyw, polskie znaki, wyrównanie, 6 kategorii, 850×500 | PASS | Normalny finalny obraz i zrzuty; duże DPI osobno |
| Minimalne 800×480 i trwałe zaznaczenie nawigacji pod fokusem | PASS | Natywny końcowy build-07, minimum-final i osiem asercji hostowych |
| Sześć kategorii, maksymalizacja, scrolling, min/restore w 100/125/150/175/200% | PASS | Udane podzakresy dpi-09 i cały dpi-final; historyczne błędy testów zachowano |
| Powtarzany flood i Refresh bez wzrostu PMM | PASS | Natywne 15 000 i 60 000 odrzuconych żądań, ścisły pomiar ostatnich 10 000, odświeżenia; wcześniejszy wzrost 31 ramek zachowany i opisany |
| Fizyczny sprzęt, DPMS, pełne ACPI | NOT RUN | Poza zakresem etapu |

Ręczne zamykanie: istniejący BWS56 daje zaufanemu WM pasywną warstwę wizualną,
bez odrębnego zaufanego routingu kliknięć do nieaktywnego toastu. Interaktywny
popup aplikacji ma inne zasady przechwytywania wejścia/fokusu. Dodanie przycisku
zamknięcia przez globalne przechwytywanie kliknięć stworzyłoby nową powierzchnię
interaktywną lub zabierało fokus. Zachowano automatyczne znikanie i wyłączono
pozorny przycisk ręcznego zamykania; nie dodano niebezpiecznego obejścia.

Wygaszanie jest operacją kompozytora; nie jest DPMS, blokadą sesji ani uśpieniem
ACPI. Kontrolka uśpienia jest wyłączona, z prawdziwym polskim wyjaśnieniem braku
bezpiecznego uśpienia i wznowienia. Pełnego ACPI nie implementowano.
