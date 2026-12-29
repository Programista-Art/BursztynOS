# Aktualizacje A/B na dysku uruchamianym przez BPR

Status: próba w maszynie wirtualnej `proba-20261229-103348` przeszła w całości (rozdz. 14). Okno aktualizacji zostało potem
przebudowane na standardowe kontrolki BursztynUI i czeka na ręczne potwierdzenie wyglądu (rozdz. 10). Sprzęt fizyczny nie był
sprawdzany. Rozdziały 1-8 to projekt zapisany przed zmianą kodu, uzupełniony o narzędzie migracji.

## 1. Dotychczasowa architektura

| Element | Miejsce | Zależność od GRUB |
|---|---|---|
| Pliki systemu | BSP2 `/sloty/a`, `/sloty/b`; `/programy` i `/system` są tłumaczone na aktywny slot | brak |
| Jądra slotów | ESP `\BOOT\JADRO_A.BIN`, `\BOOT\JADRO_B.BIN` | układ ESP rozpoznawany po `GRUBENV` |
| Stan rozruchu | LBA 2046 i 2047: rekord 512 B, CRC-32, generacja, skróty SHA-256 obu jąder | brak |
| Pakiet | `BAKT`, wykaz podpisany RSA-2048/SHA-256, skrót każdego pliku | brak |
| Licznik prób | `GRUBENV`, zwiększany przez skrypt GRUB przed startem | tak |
| Wybór slotu | skrypt GRUB według `GRUBENV` | tak |
| Potwierdzenie | jądro po gotowości pulpitu | zapisuje też `GRUBENV` |

BPR umiał uruchomić tylko slot potwierdzony, odrzucał każdy slot oczekujący i brał skrót jądra z `BRB.CFG`.
Dlatego jądro odmawiało aktualizacji na natywnym dysku.

Audyt wykazał dwie luki, które dotyczą także aktualizacji natywnych:

- aplikację Ustawienia zapisuje tylko instalator i tylko w slocie A; jądro nie ma jej w sobie, więc slot B by jej nie miał;
- nieudany zapis stanu przy potwierdzaniu rozruchu był zgłaszany jako sukces.

## 2. Zasada rozwiązania

Pakiet, podpis, polityka wersji, rekord stanu, układ `/sloty` i kryterium udanego rozruchu zostają bez zmian. BPR
przejmuje dwie rzeczy, które robił GRUB: wybór slotu i trwałe odnotowanie próby. Nie powstaje drugi system aktualizacji.

- Skróty jąder BPR bierze z rekordu stanu, więc skrót i wybór slotu zmieniają się jednym zapisem sektora.
- `BRB.CFG` jest zapisywany tylko przez instalator. Zawiera `skroty = stan` zamiast `skrot_a`. To także znacznik, że dysk
  obsługuje A/B. Aktualizacja nigdy nie zastępuje jedynego pliku konfiguracji.
- BPR zapisuje wyłącznie LBA 2046 i 2047 dysku, z którego sam wystartował.

Skrót SHA-256 w rekordzie wykrywa uszkodzenie, ale nie dowodzi pochodzenia. Pochodzenie sprawdza jądro podpisem RSA
przed zapisaniem slotu. Osoba, która może zapisywać na dysku, może podmienić jądro razem ze skrótem. Chroni przed tym
dopiero Secure Boot, który nie należy do tego zadania.

## 3. Układ ESP

| Klastry (4 KiB) | Zawartość |
|---|---|
| 2-6 | katalogi |
| od 7 | BPR, potem `BRB.CFG` |
| 16384-32767 | obszar jądra A (64 MiB, tyle wynosi limit jądra w BPR) |
| 32768-49151 | obszar jądra B |

Obszary są stałe i zaczynają się na granicy sektora FAT, więc sloty nie mają wspólnych sektorów FAT. Wpisy
`JADRO_A.BIN` i `JADRO_B.BIN` leżą w różnych sektorach katalogu. Zapis jednego slotu nie zmienia żadnego sektora danych,
FAT ani katalogu drugiego. Rozmiar partycji się nie zmienia. Po czystej instalacji `JADRO_B.BIN` nie istnieje.

## 4. Przejścia stanu

| Stan rekordu | Kto zapisuje | Co robi BPR |
|---|---|---|
| potwierdzony X, brak oczekującego | instalator, potwierdzenie | uruchamia X |
| oczekujący Y, próby 0 | jądro po pełnej weryfikacji slotu Y | sprawdza Y, zapisuje próbę, uruchamia Y |
| oczekujący Y, próby 1 | BPR przed startem Y | poprzednia próba się nie udała: zapisuje NIEUDANY, uruchamia X |
| Y nieudany | BPR albo jądro | uruchamia X |
| potwierdzony Y | jądro po gotowości pulpitu | uruchamia Y |

Limit wynosi jedną próbę, jak dotąd. BPR nie startuje slotu oczekującego, jeżeli nie zdołał trwale zapisać próby, więc
nie ma pętli. Uszkodzone obie kopie rekordu albo dwie różne kopie o tej samej generacji oznaczają odmowę startu.

## 5. Weryfikacja i aktywacja

Kolejność w jądrze na natywnym dysku:

1. podpis wykazu, SHA-256 pakietu i wersja (bez zmian);
2. układ dysku i ESP, zgodność slotu działającego z potwierdzonym, wolne miejsce, dopiero potem pierwszy zapis;
3. wcześniejszy niedokończony slot oczekujący zostaje unieważniony;
4. slot docelowy jest czyszczony, uzupełniany plikami aktywnego slotu, a na to trafiają pliki pakietu;
5. jądro trafia na ESP: dane, FLUSH, obie kopie FAT, FLUSH, wpis katalogu, FLUSH, a potem odczyt i SHA-256;
6. powstaje wykaz slotu `/system/pliki.slotu`: rozmiar i SHA-256 każdego pliku, wersja, slot i skrót jądra;
7. FLUSH BSP2, porzucenie pamięci podręcznej i ponowne sprawdzenie całego wykazu odczytem z dysku;
8. na końcu zapis rekordu stanu. Dopiero on aktywuje slot.

Pakiet bez jądra dostaje kopię jądra aktywnego slotu, sprawdzoną skrótem z rekordu.

Przed startem slotu oczekującego BPR sprawdza plik jądra, jego SHA-256, strukturę ELF i metadane wejścia. Jądro próbne
sprawdza na samym początku, zanim cokolwiek zapisze na BSP2, wykaz slotu: skrót jądra, wersję, slot i każdy plik. Dzięki
temu jądro nie zadziała z plikami innego slotu ani innej wersji.

## 6. Powrót do poprzedniego systemu

- Uszkodzone jądro oczekujące: BPR oznacza slot jako nieudany i w tym samym uruchomieniu startuje slot potwierdzony.
- Uszkodzone pliki slotu: jądro próbne oznacza slot jako nieudany i restartuje komputer.
- Awaria przed gotowością pulpitu: przy następnym uruchomieniu BPR widzi zużytą próbę i startuje slot potwierdzony.
- Nieudany zapis potwierdzenia: slot pozostaje niepotwierdzony, a następny start wraca do poprzedniego.

BPR nie wraca sam ze slotu potwierdzonego do starszego. Uszkodzenie slotu potwierdzonego kończy się odmową startu.
Nic nie jest formatowane.

## 7. Istniejące instalacje natywne

Dysk zainstalowany wcześniejszą wersją ma `skrot_a` w `BRB.CFG`. Uruchamia się jak dotąd, a aktualizacja jest odrzucana
przed pierwszym zapisem. Sam pakiet nie może tego zmienić, bo wymagałoby to podmiany jedynego BPR i `BRB.CFG`.

Migrację wykonuje narzędzie hosta `narzedzia/brb/migruj_natywna_ab.cpp` na nowej kopii obrazu dysku: zapisuje od nowa ESP
i rekord stanu, a BSP2 zostawia bez zmian. Ponowna instalacja nie jest potrzebna. Narzędzie otwiera źródło tylko do
odczytu, odrzuca urządzenia, instalacje GRUB, dyski już przeniesione i dyski z oczekującą aktualizacją, a po błędzie
usuwa niedokończoną kopię.

```
g++-13 -std=gnu++17 -O2 -I. -Ijadro/{fs,mm,arch,bws,gui,rdzen,diag,aktualizacja} -Isterowniki/{magazyn,czas} \
  -DBURSZTYN_PSF_HOST_TEST -DBRB_TEST_HOSTA narzedzia/brb/migruj_natywna_ab.cpp jadro/fs/storage_format.cpp \
  rozruch/brb/wspolne/{sha256,pamiec_podstawowa}.cpp -o migruj_natywna_ab
./migruj_natywna_ab stary.img nowy.img brb-x64.efi system_operacyjny.bin
```

Dysku fizycznego nie da się przenieść tym narzędziem wprost; trzeba pracować na jego obrazie. Jądro podane w poleceniu
musi pasować do plików w slocie A, czyli pochodzić z tego samego wydania co instalacja.

## 8. Starsze instalacje GRUB

Ścieżka GRUB (układ ESP, `GRUBENV`, licznik prób) pozostaje bez zmian. Nowe kroki działają tylko na natywnym dysku.

## 9. Przerwane aktualizacje i kolejność zapisów BSP2

BSP2 nie ma dziennika. Testy zaniku zasilania wykryły dwie wady istniejące przed tą zmianą:

- zapis bitmapy, danych i węzłów szedł bez ustalonej kolejności. Po przerwaniu węzeł mógł wskazywać blok wolny w bitmapie,
  a wtedy walidacja odrzuca cały wolumin i nie startuje żaden slot;
- naprawa licznika wpisów katalogu przy montowaniu nie trafiała na dysk, więc każdy kolejny start był odrzucany.

Bez usunięcia obu nie dałoby się zachować startowalnego slotu, dlatego zmienił się `jadro/fs/psf.cpp`. Zapis idzie teraz
w czterech etapach zakończonych FLUSH: rezerwacja nowych bloków w bitmapie, dane z katalogami i tablicami, węzły, bitmapa
ostateczna. Przerwanie zostawia najwyżej zajęte, nieużywane bloki. Format dysku i surowość walidacji są bez zmian.
Instalator zapisuje jak dotąd. Kosztem są dodatkowe operacje FLUSH przy każdym trwałym zapisie na zainstalowanym systemie.

| Moment przerwania | Skutek |
|---|---|
| przed zapisem rekordu stanu | działa dotychczasowy slot, aktualizację można powtórzyć |
| między kopiami rekordu | ważna jest poprawna kopia o wyższej generacji; obie prowadzą do kompletnego slotu |
| po aktywacji, przed startem | BPR uruchamia nowy slot |
| po odnotowaniu próby, przed potwierdzeniem | następny start wraca do poprzedniego slotu |

## 10. Pamięć podczas aktualizacji

### Nieudana próba z 26 grudnia 2026

W próbie `proba-20261226-150532` przeszły punkty A i B. W punkcie C aplikacja Aktualizacje pokazała pobraną wersję 1.0.2,
a po wybraniu instalacji: "Brak pamieci jadra do instalacji pakietu."

| Ustalenie | Wartość |
|---|---|
| Nieudany przydział | `kmalloc(plen)` w obsłudze `BWS_OTA_CMD_INSTALUJ` (`jadro/aktualizacja/aktualizacja.cpp`): cały pakiet, 9 908 840 B w jednym bloku |
| Sterta jądra | 16 777 216 B |
| Zajęte na stałe | 8 230 112 B: pamięć podręczna BSP2 1 052 672 B i trzy bufory diagnostyki HDA po 2 392 480 B |
| Największy możliwy wolny blok | 8 546 864 B, czyli o 1 361 976 B za mało |

Bufory HDA powstają także bez karty dźwiękowej: `inicjalizuj_hda()` woła `hda_diag_inicjalizuj()`, zanim sprawdzi liczbę
kontrolerów. Przydział nie mógł się więc udać w żadnej konfiguracji i nie zależał od pamięci RAM maszyny. Zajętość wynika
z kodu i została odtworzona w teście na prawdziwym alokatorze; log nieudanej próby nie zawierał jej pomiaru.

Ten sam przydział zawiódł już przy "Pobierz". Jądro to przemilczało i pokazało 100%, a napis o zgodności SHA-256
wynikał z samego porównania rozmiaru pliku.

Dysk próby, odczytany bez zapisu, ma tę samą sumę przed odczytem i po nim. Slot A jest potwierdzony i nienaruszony, nie ma slotu
oczekującego, `pobieranie.tmp` ani plików w slocie B. Awaria nastąpiła przed pierwszym zapisem aktualizacji.

### Poprawka

Pakiet nigdy nie leży w pamięci w całości. Jądro trzyma jedną strukturę o stałym rozmiarze: nagłówek z tabelą (do 65 552 B)
i jedną porcję danych (65 536 B).

1. Pierwszy odczyt liczy SHA-256 całego pliku. Nagłówek i tabela są zachowywane z tych samych bajtów i nie są czytane drugi raz.
2. Tabela jest używana dopiero, gdy skrót zgadza się z podpisanym wykazem. Potem sprawdzany jest każdy wpis. Do tego
   miejsca nic nie jest zapisywane.
3. Każde późniejsze użycie wpisu czyta go z dysku od nowa i porównuje z SHA-256 z tabeli w pamięci jądra. Zmiana pliku
   między weryfikacją a instalacją kończy się odmową.
4. Jądro trafia na ESP porcjami, a wpis katalogu slotu zmienia się dopiero, gdy wszystkie bajty zgodziły się z tabelą.
   Tak samo działa ścieżka GRUB, która wcześniej trzymała w pamięci drugą kopię jądra.
5. "Pobierz" kopiuje porcjami, sprawdza kopię odczytem z dysku, a po błędzie ją usuwa i zgłasza przyczynę.
6. Aplikacja widzi zgodność SHA-256 tylko wtedy, gdy jądro naprawdę sprawdziło treść po starcie systemu.
7. Przed sprawdzeniem i instalacją jądro zapisuje w logu zajętość sterty i największy wolny blok.

Podpis RSA, format pakietu, układ dysku, limity i rozmiar sterty są bez zmian. Pakiet jest nadal ograniczony do 16 MiB,
teraz wyłącznie przez dotychczasowy limit w kodzie, a nie przez wolną pamięć.

| Pomiar na pakiecie z nieudanej próby | Przed | Po |
|---|---|---|
| Największy pojedynczy przydział | 9 908 840 B | 197 152 B |
| Dodatkowa pamięć w szczycie | co najmniej 9 908 840 B | 524 880 B |
| Wynik na stercie zajętej jak w systemie | odmowa | instalacja w slocie B |
| Wynik na stercie rozdrobnionej, największy wolny blok 716 800 B | odmowa | instalacja w slocie B |

### Dlaczego wcześniejsze testy tego nie wykryły

- Zajętość sterty była założona, a nie zmierzona: test przyjmował 2 MiB na działający system. Naprawdę jest to 8,2 MB.
- Sterta była licznikiem sumy bajtów. Nie sprawdzała, czy istnieje jeden ciągły blok.
- Pakiet był podawany funkcji instalującej z pamięci testu, więc przydział z obsługi polecenia BWS w ogóle się nie wykonywał.

Nowa część testu `sterta` używa prawdziwego `heap.cpp` na 16 MiB, rzeczywistej zajętości, pakietu z podpisem i tych samych
poleceń BWS, które wysyła aplikacja. Kod sprzed poprawki w tym teście nie przechodzi.

### Druga próba, 29 grudnia 2026: "Brak pliku wykazu aktualizacji"

W próbie `proba-20261229-064254` system uruchomił się z dysku, ale "Sprawdź aktualizacje" zgłosiło brak wykazu. Komunikat był
prawdziwy: na dysku nie było ani wykazu, ani pakietu. Zawinił program przygotowujący próbę, a nie jądro, BSP2, instalator,
aplikacja ani poprawka pamięci.

| Ustalenie | Dowód |
|---|---|
| Katalog `/aktualizacje` istnieje, zawiera tylko `przygotowanie` i dwie kopie stanu rozruchu | odczyt dysku produkcyjnym kodem PSF, bez zapisu; suma obrazu ta sama przed i po |
| W poprzedniej próbie oba pliki leżą na dysku, zgodne bajt w bajt | ten sam odczyt dysku `proba-20261226-150532` |
| Pliki na komputerze budującym były poprawne | porównanie podpisu, rozmiaru i SHA-256 |
| Pliki wgrywał dopiero krok po etapie `start-a`, a okno otwarto już w tym etapie | `proba_ab.py` i logi: są tylko etapy `instalacja` i `start-a` |

Test jądra nie mógł tego wykryć, bo sam kładł pliki we właściwe miejsce i nie sprawdzał kolejności kroków próby.

Zmiany:

1. `proba_ab.py` wgrywa wykaz i pakiet od razu po instalacji, przed pierwszym startem z dysku, i odczytuje je z dysku do porównania.
   Osobnego etapu `start-a` już nie ma.
2. `proba_ab.py przecwicz PRÓBA` wykonuje całą próbę bez maszyny wirtualnej, na jej prawdziwym ISO i pakietach: instalacja, system
   bez wykazu (odtworzone zgłoszenie), wgranie, 1.0.2 w slocie B, wycofanie 1.0.3.
3. Jądro ma jedną drogę odczytu wykazu i osobny kod, komunikat i wpis w logu dla każdej przyczyny:

| Kod | Przyczyna |
|---|---|
| 3 | brak pliku wykazu |
| 4 | wykaz pusty, za duży lub nieczytelny |
| 5 | niepoprawny podpis |
| 6 | niedozwolona wersja |
| 8 | wykaz poprawny, brak pliku pakietu |
| 9 | rozmiar lub SHA-256 pakietu niezgodne z wykazem |
| 13 | system plików nie odczytał danych albo po błędzie dysku wyłączył zapis |
| 14 | brak pamięci jądra |
| 15 | brak katalogu `/aktualizacje` albo pod ścieżką nie ma zwykłego pliku |

Po błędzie odczytu dysku BSP2 wyłącza trwały zapis do ponownego uruchomienia (zasada sprzed tego zadania). Pobieranie i instalacja
odmawiają teraz od razu i mówią o tym, zamiast zgłaszać błąd zapisu. Każda odmowa zeruje postęp.

### Okno Aktualizacje Systemu

Okno (`programy/aktualizacje/okno.h`) pokazuje stan, dwie kolumny informacji, osobny obszar błędu, przyciski właściwe dla stanu
i zwijane "Szczegóły techniczne". Cały stan pochodzi z BWS 84. Podpis i integralność są zielone tylko wtedy, gdy potwierdziło je
jądro. Procent pojawia się tylko, gdy poda go jądro. Polecenia jądra są synchroniczne, więc podczas pobierania i instalacji
okno nie reaguje i mówi o tym. Struktura `BwsOtaStatus` ma nadal 384 B; jeden bajt rezerwy podaje potwierdzony slot.

#### Migotanie i zmiana kolorów po kliknięciu

Właściciel zauważył je w próbie `proba-20261229-103348`. Przyczyny w kodzie okna:

| Przyczyna | Skutek |
|---|---|
| Kontrolka BursztynUI domyślnie reaguje na wciśnięcie, a `ustaw_kolor_*` ustawia tylko stan normalny. Tło, karty i teksty nie wyłączały tej reakcji | kliknięcie w tło zmieniało jego kolor (`191c20` na `20242a`) i odrysowywało 420 280 z 486 400 pikseli przy wciśnięciu i drugi raz przy zwolnieniu |
| Każdy odczyt stanu układał i unieważniał całe okno | pełne odrysowanie także bez zmiany danych |
| Pasek postępu i liczba wierszy opisu zmieniały wysokość karty | tabela przesuwała się na czas krótkiego polecenia |
| Przycisk główny na czas polecenia dostawał styl wyłączonego | błysk bursztyn, szary, bursztyn |
| Sztuczna zwłoka 120 ms przed poleceniem | przedłużała stan przejściowy |

Osobna wada była we wspólnej kontrolce `WidokPrzewijany`: zajmowała jedyną funkcję zwrotną modelu paska, przez co
`PasekPrzewijania` nie odrysowywał uchwytu po przewinięciu z klawiatury, kółkiem albo z kodu. Uchwyt zostawał w starym miejscu
w każdym oknie z tą kontrolką. Teraz `WidokPrzewijany` używa przeznaczonego do tego zdarzenia `przy_przewijaniu`.

#### Co jest z BursztynUI, a co jest układem aplikacji

| Element okna | Kontrolka BursztynUI | Dawniej |
|---|---|---|
| tytuł, opis, etykiety, wartości, komunikaty | `Etykieta` | podklasa `Tekst` |
| znak stanu w kole | `Etykieta` z tłem i zaokrągleniem | `ZnakStanu` z własnym rysowaniem |
| karty, linie oddzielające, obszar błędu | `Panel` | `Powierzchnia`, `KartaStanu`, `ObszarBledu`, linie rysowane ręcznie w `TabelaDanych` |
| przycisk główny i dodatkowy | `Przycisk`; kolory akcentu motywu przez API stanów | podklasa `PrzyciskGlowny` |
| nagłówek "Szczegóły techniczne" | `Przycisk` | `PrzyciskSekcji` z własnym rysowaniem |
| postęp | `PasekPostepu` | bez zmian |
| przewijanie | `WidokPrzewijany`, `PasekPrzewijania` | podklasa `Przewijanie` |
| fokus, Tab, mysz, motyw, unieważnianie | `Okno` i `Kontrolka` | częściowo własne |

Po stronie aplikacji zostały dwie klasy: `OknoAktualizacji` (samo okno) i `PanelAktualizacji` (rozmieszczenie, wybór treści,
przewijanie klawiszami, okresowy odczyt stanu). Okno nie rysuje niczego samo.

Braki w BursztynUI, zgłoszone zamiast dodawania nowych kontrolek: nie ma sekcji zwijanej, przycisku w kolorze akcentu ani obsługi
klawiszy w `WidokPrzewijany`, a `Siatka` mierzy komórki bez szerokości kolumny, więc ucina zawinięty tekst. Dlatego rozwijanie
to zwykły przycisk pokazujący panel, a wiersze rozmieszcza aplikacja.

Podglądy: `docs/brb/podglady-aktualizacje/` (`przed-*` pierwotne okno, `po-*` okno z próby 103348, `bursztynui-*` obecne).

## 11. Pomiary zasobów

| Zasób | Wartość |
|---|---|
| Jądro (plik publiczny) | 9 920 096 B |
| Zapas obrazu jądra do granicy `0xe00000` | 226 864 B (przed integracją A/B 335 872 B; 64 KiB zajmuje kopia bitmapy BSP2) |
| Program Aktualizacje | 299 440 B (okno z próby 103348: 315 728 B, pierwotne: 286 480 B) |
| Program BPR | 307 712 B |
| Największa ramka stosu | 5536 B, limit 6144 B; w zmienionych plikach najwyżej 4192 B |
| `BRB.CFG` na dysku | 725 B, limit 16 384 B |
| Sterta podczas aktualizacji, łącznie z pakietem | 524 880 B |

Rozmiary partycji, limity jądra, modułów i konfiguracji oraz zabezpieczenia pamięci nie zostały zmienione.

## 12. Wyniki testów

Wszystkie poniższe wyniki pochodzą z komputera budującego, bez QEMU i bez sprzętu docelowego.

| Test | Wynik |
|---|---|
| `test-bpr-ab-host`, część `sterta`: Sprawdź, Pobierz, Zainstaluj przez BWS na prawdziwym `heap.cpp`, pakiet z nieudanej próby | PASS; kod sprzed poprawki: FAIL z tym samym komunikatem |
| jw., sterta rozdrobniona, 6 odmów i udana instalacja w jednej sesji, podmieniony i uszkodzony pakiet | PASS, bez wycieku pamięci |
| jw., brak pamięci w kolejnych przydziałach całej sesji | 7 z 7: 5 odmów (działa slot A), 2 instalacje (kompletny slot B) |
| jw., zanik zasilania w całej sesji z pakietem 9,9 MB | tylko próbka: 7 z 12 779 zdarzeń, 0 bez startu |
| `test-bpr-ab-host`: A→B→A sześć razy, jądro 9,6 MiB, pakiet bez jądra, limit 576 KiB pamięci | PASS |
| jw., usterki: uszkodzone jądro, pliki, wykaz i stan, brak miejsca, zły lub niejednoznaczny dysk, zawieszenie przed pulpitem | 15 scenariuszy PASS |
| jw., usterka w każdym zdarzeniu pierwszego startu nowego slotu | 150 prób, 0 bez startu |
| jw., zanik zasilania i błędy dysku w każdym zdarzeniu aktualizacji (mały pakiet) | 6 trybów po 303 próby: 1818, 0 bez startu |
| `test-ota-s1` z mutacjami, także zmiana pliku pakietu przed każdym odczytem | PASS, 476 kontroli, 11 z 11 mutacji wykrytych |
| `test-psf-bootstrap-host`, `test-recursive-delete-host`, `test-wspolbieznosc` | PASS po naprawie (niżej) |
| `test-bpr-natywny-host`, `installer-unit-test`, `test-instalator-{przebieg,pojemnosc,postep-host}`, `test-input-init-locks` | PASS |
| `test-instalacja-host` | PASS z tymczasowymi deklaracjami OpenSSL (na komputerze brak nagłówków) |
| `test-magazyn-host`, `test-filesystem-move-host`, `test-psf-przenoszenie-host`, `test-pzb-fs-host`, `test-system-binary-protection-host`, `test-desktop-settings-host` | PASS |
| `test-aktualizacje`, `test-rozruch` | PASS |
| `test-brb-zainstalowany-host`, `test-brb-8r0-host`, `test-brb-konfiguracja`, `test-brb-menu`, `test-brb-host` | PASS przed poprawką pamięci; BPR się od tego czasu nie zmienił, więc nie powtarzano |
| `test-importer` | niepełny: przypadek okna graficznego wymaga modułu `tkinter`, którego brak; pozostałe PASS |
| `test-aktualizacje-gui`, w tym zakaz własnych kontrolek, rysowania i obsługi myszy w `okno.h` | 49 PASS |
| `test-proba-ab-starty`: ocena startów w logach próby | 40 przypadków PASS |
| `test-bpr-ab-host`, części `diagnostyka` i `diagnostyka-nosnik`: każda przyczyna odmowy, potem udana aktualizacja | PASS |
| `test-aktualizacje-ui-ttf-host`: 32 stany w 32 układach (4 rozmiary, 100 i 150%, dwa motywy, szczegóły) z prawdziwą czcionką, klawiatura | PASS |
| jw., stabilność w obu motywach: kliknięcia w każdy bierny element w każdym stanie, ruch myszy po całym oknie, fokus, 12 przełączeń szczegółów, przewijanie, 40 zmian rozmiaru, postęp, zmiana motywu; obraz przyrostowy porównany z pełnym | PASS; kliknięcie w tło 0 odrysowanych pikseli, ruch myszy najwyżej 13 580 |
| `proba_ab.py przecwicz` na plikach nieudanej próby, próby 103348 i nowej próby 143726 | PASS |
| `test-kontrolki4`, `test-bursztyn-ui-polecenia`, `test-settings-{themes-power,stage2,stage2b}-host`, `test-tarcza-ui-host`, `test-desktop-settings-host` po zmianie `WidokPrzewijany` | PASS |

Dwa testy przestały przechodzić już po wcześniejszym etapie integracji, czego poprzedni raport nie wykazał, bo nie zostały
wtedy uruchomione. `test-psf-bootstrap-host` nie linkował się, a po naprawie pokazał, że nieudany pośredni FLUSH był
w dzienniku startu nazywany błędem zapisu; `psf.cpp` nazywa go teraz poprawnie. `test-recursive-delete-host` zakładał jeden
FLUSH na usunięcie; teraz mierzy ich liczbę.

Model zaniku zasilania gubi, zachowuje albo miesza zapisy niepotwierdzone przez FLUSH, z dokładnością do całego żądania
zapisu. Nie obejmuje sektorów zapisanych częściowo ani dysków, które potwierdzają FLUSH przed trwałym zapisem.

## 13. Ograniczenia

- Sprzęt fizyczny nie był sprawdzany; wyniki dotyczą maszyny wirtualnej i testów na komputerze budującym.
- Przebudowane okno nie było jeszcze uruchomione w działającym systemie. Zachowanie obrazu potwierdza tylko test na komputerze budującym.
- Polecenia Sprawdź, Pobierz i Zainstaluj są synchroniczne: aplikacja nie reaguje do ich końca, a pasek postępu stoi.
- Zanik zasilania z pełnym pakietem 9,9 MB był tylko próbkowany (7 z 12 779 zdarzeń). Wszystkie zdarzenia sprawdzono na małym pakiecie.
- Nie ma Secure Boot, więc osoba z dostępem do zapisu na dysku może podmienić BPR, jądro i skróty.
- Aktualizacja nie wymienia BPR ani `BRB.CFG`.
- BPR nie wraca ze slotu już potwierdzonego do starszego.
- Zawieszenie bez restartu wymaga ręcznego wyłączenia komputera; dopiero następny start wraca do poprzedniego slotu.
- Obsługiwane są sektory 512 B, jak w całym instalatorze.
- Pakiet może mieć najwyżej 16 MiB.
- Bufory diagnostyki HDA nadal zajmują 7,2 MB sterty także bez karty dźwiękowej. To zadanie ich nie zmienia.
- Granica z programem użytkownika jest w teście atrapą: kopiowania z SMAP test na hoście nie obejmuje. Okno ma osobny test.
- W motywie jasnym biały napis na bursztynowym przycisku ma kontrast 3,9:1. Kolory pochodzą z motywu systemu.

## 14. Próba ręczna

### Wynik próby proba-20261229-103348

Właściciel wykonał wszystkie etapy. Narzędzie pokazało 12 razy TAK i jeden raz NIE, przy punkcie "wszystkie starty przez BPR, bez GRUB
i bez awarii jądra". Zawinił warunek narzędzia, nie system: szukał gołego słowa "GRUB", a instalator sam pisze w logu etapu
`instalacja` (wiersz 347):

```
[INSTALL] BOOT PAYLOAD: BPR (natywny, bez GRUB), SHA-256 BPR i jadra zgodne z manifestem.
```

Kontrolowana awaria 1.0.3 nie miała z tym związku. Stary warunek miał też lukę: nie zauważał restartu bez zapowiedzi. Teraz `ocen_starty()`
dzieli log na starty firmware i ocenia każdy osobno: jedno wejście BPR, jeden skok BPR do jądra ścieżką natywną, pulpit
i zapowiedziany restart albo wyłączenie. Dozwolona jest tylko dokładna awaria kontrolowana 1.0.3 po próbie odnotowanej przez BPR. Każda
inna wzmianka o GRUB i każdy znacznik awarii jądra nadal daje NIE. Test regresji: `testy/test_proba_ab_starty.py`.

| Etap | Starty maszyny | Starty jądra | Pulpit |
|---|---|---|---|
| instalacja | 1 | 1 | 1 |
| aktualizacja | 3 | 3 | 3 |
| po-aktualizacji | 1 | 1 | 1 |
| awaria (dwie sesje) | 6 | 5 | 4 oraz jedna awaria kontrolowana |
| po-awarii | 1 | 1 | 1 |
| razem | 12 | 11 | 10 |

Po ponownej ocenie tych samych plików wynik to 13 razy TAK. Starsza próba `proba-20261226-150532` nadal daje NIE. W etapie `awaria`
jeden start BPR nie doszedł do jądra, bo w menu wybrano "Uruchom ponownie"; następny start sam odrzucił slot A i wrócił do B.

Sterta jądra zmierzona w działającym systemie przed pobieraniem i przed instalacją: zajęte 8 253 072 B, największy wolny blok
8 519 856 B, tak samo w etapach `aktualizacja` i `awaria`. Aktualizacja potrzebuje 524 880 B.

Jądro i BPR tej próby pochodzą z tych samych źródeł, co obecne. Kod jądra różni się tylko kluczem testowym, numerem wersji
i kontrolowaną awarią. Po próbie zmieniły się wyłącznie `programy/aktualizacje/okno.h` i `bursztyn_ui/widok_przewijany.h`.

### Przebieg

Próba używa osobnych jąder z publicznym kluczem testowym z repozytorium. Główne ISO zachowuje klucz wydania. Jądro 1.0.3
celowo restartuje komputer przed potwierdzeniem i działa tylko na kopii dysku. Narzędzie nie uruchamia QEMU; wypisuje
polecenia z limitami pamięci i wyłącznością jednej maszyny.

```
python3 narzedzia/brb/proba_ab.py polecenia proba-20261229-143726    # powtarzać po każdym zakończonym kroku
python3 narzedzia/brb/proba_ab.py sprawdz proba-20261229-143726      # wynik punktów A-I
```

Próba `proba-20261229-143726` zawiera przebudowane okno. Jej BPR jest bajt w bajt taki sam jak w próbie 103348. Wszystkie
wcześniejsze próby zostają bez zmian jako dowód.

W oknie, podczas etapu `aktualizacja`, trzeba sprawdzić:

1. Kilka szybkich kliknięć w puste tło, w karty i w teksty: obraz nie miga i nie zmienia kolorów.
2. Ruch myszy po całym oknie: zmienia się tylko przycisk pod kursorem.
3. Tab kilka razy: ramka fokusu przechodzi między przyciskami, reszta okna stoi.
4. "Szczegóły techniczne" kilka razy: panel otwiera się i zamyka bez resztek obrazu.
5. Zmniejszone okno: kółko i klawisze strzałek oraz PgUp/PgDn przewijają treść, a uchwyt paska idzie razem z nią.
6. Zmiana rozmiaru i maksymalizacja: nic nie jest ucięte ani nałożone.
7. Zmiana motywu przy otwartym oknie: wszystkie kolory zmieniają się razem.
8. "Sprawdź aktualizacje": widać "Sprawdzanie aktualizacji", tabela się nie przesuwa, przycisk nie robi się szary.

| Krok | Co zrobić |
|---|---|
| instalacja (A) | w menu BPR "Instalator Bursztyn OS", instalacja na dysku testowym, wyłączenie |
| aktualizacja (B-E) | start z dysku; "Aktualizacje Systemu": sprawdź, pobierz, zainstaluj, uruchom ponownie; pulpit z wersji 1.0.2; wyłączenie |
| po-aktualizacji (F) | zimny start ze slotu B, pulpit, wyłączenie |
| awaria (G-H) | na kopii dysku to samo z wersją 1.0.3; po dwóch restartach wraca wersja 1.0.2; wyłączenie |
| po-awarii (I) | na kopii zimny start, pulpit, wyłączenie |

Nową próbę tworzy `make -j1 iso-brb-live MUZYKA_W_ISO=0`, a potem `python3 narzedzia/brb/proba_ab.py przygotuj` i `przecwicz`.

## 15. Zmienione pliki

- Jądro: `jadro/aktualizacja/{aktualizacja.cpp,aktualizacja_rozruch.h,wykaz_slotu.h}`, `jadro/fs/{psf.cpp,storage_format.cpp,storage_format.h}`,
  `jadro/gui/{instalator.cpp,rozruch_natywny.h}`.
- BPR: `rozruch/brb/uefi/{cel_zainstalowany,program}.{cpp,h}`, `rozruch/brb/uefi/uefi_typy.h`,
  `rozruch/brb/wspolne/{konfiguracja,zainstalowany}.{cpp,h}`.
- Narzędzia: `narzedzia/brb/{proba_ab.py,proba_natywna.py,sprawdz_dysk_bpr.cpp,migruj_natywna_ab.cpp,wgraj_aktualizacje_ab.cpp}`, `Makefile`.
- Testy: `testy/{test_bpr_ab_host,test_bpr_natywny,test_brb_8r0_host,test_ota_s1_host,test_instalator_przebieg,test_psf_bootstrap_host,test_recursive_delete_host}.cpp`,
  `testy/test_ota_s1_mutacje.py`. Poprawka pamięci zmieniła też `jadro/mm/heap.{cpp,h}` (pomiar największego wolnego bloku),
  `jadro/gui/cel_instalacji.h` i `jadro/aktualizacja/aktualizacja.h`. Zmiany w dotychczasowych testach dotyczą nowego układu ESP, nowych atrap i kopiowanego nagłówka.
- Odczyt wykazu i okno: `jadro/bws/bws_ota.h`, `programy/aktualizacje/{aktualizacje.cpp,okno.h}`, `testy/test_aktualizacje_ui_ttf_host.cpp`,
  `testy/test_instalator_przebieg.py`, `narzedzia/aktualizacje/test_gui_aktualizacje.py`, `docs/brb/podglady-aktualizacje/`.
- Okno na standardowych kontrolkach i ocena próby: `bursztyn_ui/widok_przewijany.h`, `programy/aktualizacje/okno.h`,
  `narzedzia/brb/proba_ab.py`, `testy/test_proba_ab_starty.py`.
