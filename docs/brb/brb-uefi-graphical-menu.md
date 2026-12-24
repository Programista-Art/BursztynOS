# Menu rozruchu BPR i ekran startowy (BRB-UEFI-GRAPHICAL-MENU, BPR-FINAL-BOOT-EXPERIENCE-POLISH)

**Stan: zaakceptowane przez właściciela 2026-12-24 jako wersja rozwojowa.** Domyślny interfejs lokalnego workflow to `INTERFEJS=auto`. To nie jest certyfikacja wydania ani potwierdzenie działania na fizycznym komputerze.

| Element | Wartość |
|---|---|
| Gałąź | `integracja/ustawienia-tarcza-brb` |
| Punkt wyjścia | `30b3e2eb2422b6db966c62c4ba3cd1a669d13245` |
| Uruchomienia QEMU przez agenta (etap 4 i akceptacja) | 0; wszystkie próby wykonał właściciel |
| Kompilator | GCC i G++ 13.4.0 |

## A. Akceptacja

### A.1. Decyzje właściciela

- Zaakceptowane: wygląd, wyśrodkowana lista, neutralne kolory menu tekstowego, komunikaty ekranu startowego, licznik na żywo i opisane zmiany watchdoga (rozdział 7).
- Zaakceptowane po próbie ręcznej tryby: graficzny, tekstowy i automatyczny.
- **Odrzucony** minimalny czas ekranu startowego. Nie wolno go dodawać.
- Domyślnie `INTERFEJS=auto`. `INTERFEJS=tekst` zostaje jako wybierany jawnie tryb awaryjny.

### A.2. Domyślny interfejs

| Miejsce | Domyślnie |
|---|---|
| `make runuefi-brb`, `make iso-brb-live`, `dev_workflow.py` | `auto` (było `tekst`) |
| `BRB.CFG` bez klucza `interfejs` | `tekst`, bez zmian |
| Generator `BRB.CFG`, profile formalne (`iso-brb`, `iso-brb6`) i historyczne konfiguracje | bez zmian, bez nowego klucza |

W trybie `auto` grafika pojawia się na odpowiednim ekranie od 800×600, a w pozostałych przypadkach menu tekstowe. Testy offline sprawdzają domyślne polecenie, wszystkie trzy wartości i brak zmian w poleceniu profilu formalnego.

### A.3. Dowody z uruchomień właściciela

QEMU/KVM, OVMF, 2048 MiB, jądro `4e93031f…` i EFI `d0f8fb79…`, czyli te same co w commicie. Czas liczy zegar jądra do gotowego pulpitu.

| Sesja | ISO | Menu w logu | Przebieg | Pulpit |
|---|---|---|---|---|
| `74d2291a6514`, 10:36 | `2bec30ed…` | tekstowe | system (Enter), system (po odliczaniu), ponowne uruchomienie, instalator | 4,78 s; 4,75 s; instalator 3,97 s |
| `ef63a4a1a25a`, 10:56 | `191901ad…` | graficzne | system (Enter), instalator, ponowne uruchomienie, system (po odliczaniu) | 4,79 s; 4,79 s; instalator 4,04 s |
| `a606bd856a6b`, 11:01 | `2bec30ed…` | tekstowe | system (Enter) | 4,72 s |

- Wszystkie sesje zakończyły się wynikiem OK, bez awarii jądra. Przy każdym z 7 startów system dostał adres IP, a karta HDA była gotowa. Przy każdym z 5 startów systemu zaimportowano 3 utwory. Słyszalności i dostępu do Internetu log nie potwierdza.
- Watchdog był wyłączany po użyciu strzałek i ustawiany na 300 s przed startem.
- **Tryb `auto` w wersji końcowej nie ma zapisu w logach.** Trzecia sesja użyła ISO tekstowego. Akceptacja tego trybu opiera się na oświadczeniu właściciela, testach offline i sesji `bfd100fec9ba` z poprzednią wersją (etap 3), w której `auto` wybrało grafikę.
- Wygląd i czytelność komunikatów ekranu startowego potwierdził właściciel. Logi nie zapisują chwil ich pokazania.

### A.4. Bramki jądra przed commitem

Po zmianie domyślnej wartości zbudowano wszystko od nowa. Jądro i EFI wyszły bajt w bajt takie same jak w próbach właściciela.

| Bramka | Wynik |
|---|---|
| Granica obrazu | PASS; koniec `0xDB1000`, limit `0xE00000`, zapas 323 584 B |
| W^X, test polityki na tym jądrze | 124 sprawdzenia, 0 błędów; W+X=0, aliasy=0, user=0 |
| W^X w uruchomieniach | wszystkie 7 startów: W+X=0 i U=0, także po `ExitBootServices` |
| R1B, wejście natywne na tym jądrze | 201 z 201 |
| Stos jądra | PASS; największa ramka 5536 B przy limicie 6144 B, brak ramek o nieznanym rozmiarze; 39 funkcji powyżej progu ostrzegawczego 3072 B |
| Pula tablic stron rozruchu | 12 z 64 ramek, w każdym z 7 startów |

Największa ramka stosu należy do menedżera zadań, którego te zmiany nie dotyczą.

### A.5. Testy powtórzone przed commitem

| Próba | Wynik |
|---|---|
| `test-brb-menu` | 294 115 sprawdzeń, 0 błędów |
| `test-brb-grafika`, `test-brb-grafika-efi` | 45 401 i 1146, 0 błędów |
| `test-brb-host` | bez błędów; 32 z 32 uszkodzonych plików PE odrzucone |
| Ładowanie nowego jądra (Faza 4A) | 248, 0 błędów |
| Testy workflow, metadanych i pomiaru (Python) | 68 z 68 |
| `test-brb-r2` z **nowym** jądrem | **330 z 333; 3 błędy**, opis niżej |

Pozostałe testy z punktu 0.5 (między innymi ekran startowy, 4B, 8-R0) przeszły wcześniej na tych samych źródłach i nie były powtarzane.

### A.6. Testy z ograniczeniami

Tych wyników **nie należy traktować jako pełnego PASS**:

- **`make test-muzyka-pak-host` nie działa na tym komputerze.** Brakuje nagłówków OpenSSL. Test przeszedł (17 sprawdzeń) tylko po ręcznej kompilacji z zastępczym nagłówkiem spoza repozytorium.
- **`test-brb-host` z prawdziwym jądrem: 15 błędów.** Scenariusz ma wpisane adresy dawnego jądra. Kod z `30b3e2e` daje te same 15 błędów.
- **`test-brb-r2` z nowym jądrem: 3 błędy.** Asercje mają wpisane adresy historycznego jądra R1B. Z tamtym jądrem test przechodzi (333 z 333), a jądro sprzed etapu 4 daje te same 3 błędy.

Testów nie zmieniano. Dostosowanie ich do nowych jąder to osobne zadanie.

### A.7. Lokalne ISO po zmianie domyślnej wartości

`BursztynOS-BRB-Live-DEV.iso`, `auto`, z muzyką: 86 433 792 B, `f02c8d21921b379c5907b81f9a50526d3069589e7f2904a009eaa99c4c1899c0`. Walidacja przeszła. Tego pliku nie uruchamiano. ISO, muzyka i logi nie należą do commita.

## 0. Etap 4: końcowe dopracowanie

Zastano kompletny, niezacommitowany etap 3 i sprawny test produkcyjnego pliku EFI. Etap 4 zmienia układ i kolory menu, tempo ekranu startowego oraz dodaje narzędzie do pomiaru czasu.

### 0.1. Wyrównanie menu

**Przyczyna:** szerokość paska wyboru nie zależała od nazw. W grafice miał co najmniej 400 px, a w tekście był znacznie szerszy od najdłuższej nazwy. Pasek był na środku, ale napisy w nim stały przy lewej krawędzi, więc cała lista wyglądała na przesuniętą w lewo.

**Poprawka, w obu widokach:**

- Szerokość bloku wynika z najdłuższej nazwy zmierzonej czcionką albo liczbą znaków konsoli. Blok ma po obu stronach ten sam margines i stoi na wspólnej osi z logo, nagłówkiem, odliczaniem, opisem klawiszy i stopką.
- Cyfry są w jednej kolumnie, nazwy w drugiej. Zmiana wyboru niczego nie przesuwa, a pasek ma zawsze tę samą szerokość.
- W menu tekstowym pozycje są w kolejnych wierszach, a opis klawiszy jest bliżej listy. Stopka ma margines od dołu i nie przewija konsoli.
- Liczba pozycji, przewijanie, przycinanie długich nazw i układy dla małych ekranów działają jak wcześniej.

Przed i po, grafika:

![Grafika przed i po](menu-graficzne/porownanie-grafika.png)

Przed i po, tekst:

![Tekst przed i po](menu-graficzne/porownanie-tekst.png)

### 0.2. Kolory menu tekstowego

| Element | Kolor |
|---|---|
| Tło | czarne |
| Nagłówek | biały |
| Pozycje, odliczanie, opis klawiszy, stopka | jasnoszary |
| Zaznaczenie | czarny tekst na szarym pasku |
| Znacznik `>` | żółty, jeden znak obok paska |

**Ograniczenia firmware:** konsola UEFI ma 16 stałych kolorów tekstu i tylko 8 kolorów tła. Jedyna szarość dostępna jako tło to jasnoszary. Bursztynu nie ma; najbliżej są jaskrawy żółty i brąz, więc żółty został tylko w jednym znaku. Ciemnoszary tekst na czarnym tle jest prawie niewidoczny, dlatego opis i stopka są jasnoszare. Dokładne odcienie zależą od firmware.

Konsola OVMF używana przez `runuefi-brb` ma 160×42 znaki:

![Menu tekstowe 160×42](menu-graficzne/tekst-160x42.png)

### 0.3. Ekran startowy

**Dlaczego animacja była krótka:** komunikaty pojawiały się późno.

1. Nagłówek zajmował 1,8 s, a oba napisy były nominalnie gotowe po 3,25 s.
2. Przed uruchomieniem planisty ekran odświeża się tylko w wybranych punktach startu. Każdy etap trwał więc dłużej niż nominalnie.
3. Import zdjęć i muzyki nie miał takich punktów. Z muzyką zatrzymywał animację na około 0,7 s.

**Zmiana:**

| | Było | Jest |
|---|---|---|
| Kolejne elementy nagłówka | co 0,6 s | co 0,25 s |
| Pierwszy komunikat | 1,8 s | 0,75 s |
| Drugi komunikat | 2,8 s | 1,35 s |
| Oba w pełni widoczne (nominalnie) | 3,25 s | 1,6 s |
| Odświeżanie podczas importu multimediów | brak | po każdej porcji, najwyżej co 100 ms |
| Najdłuższa pozostała przerwa w imporcie muzyki | cały import | około 0,2 s (SHA-256 pakietu 43,6 MB, pomiar na komputerze budującym) |

Jak długo oba komunikaty są w pełni widoczne, zanim zacznie się zanikanie. To wynik symulacji produkcyjnego automatu, nie pomiar w QEMU:

| Pulpit gotowy po | Odświeżanie co 100 ms: było → jest | Co 300 ms: było → jest |
|---|---|---|
| 2,5 s | 0 → 0,7 s | 0 → 0,1 s |
| 3,0 s | 0 → 1,2 s | 0 → 0,6 s |
| 3,5 s | 0 → 1,7 s | 0 → 1,1 s |
| 4,0 s | 0,4 → 2,2 s | 0 → 1,6 s |
| 4,5 s | 0,9 → 2,7 s | 0 → 2,1 s |

Symulacja „było” ma jedną przerwę 0,7 s, a „jest” 0,3 s. Czas liczy się od pierwszej klatki ekranu startowego.

- **Start nie jest opóźniony.** Zanikanie zaczyna się i kończy w tych samych chwilach co wcześniej: najwcześniej po 1,5 s, przez 0,6 s. Nie ma czekania, pętli ani udawanego postępu.
- Przy bardzo szybkim starcie oba komunikaty pojawiają się razem, tak jak w etapie 3.
- W `kernel.cpp` doszły trzy wywołania istniejącej, nieblokującej funkcji odświeżania. Kolejność startu, planista, przerwania, zegary, zabezpieczenia i pamięć są bez zmian.

![Kolejne etapy](menu-graficzne/plansza-sekwencja.png)

Pulpit gotowy po 1,5 s; ostatnia klatka to początek zanikania:

![Szybki start](menu-graficzne/plansza-szybki-start.png)

**Czas minimalny (niewdrożony).** Gwarantowane minimum wydłużałoby start tylko wtedy, gdy pulpit jest gotowy przed około 2,4 s: najwyżej o około 0,9 s, gdyby oba napisy miały stać 0,8 s. Obecne starty (4,1–4,8 s) nic by nie zyskały. **Decyzja właściciela: odrzucony.**

### 0.4. Tekst czy grafika: co jest szybsze

**Zapisy nie potwierdzają różnicy.** Porównano starty właściciela z 2026-12-24 z tym samym EFI (`43551f20…`), jądrem (`65fc6ac9…`), RAM-em 2048 MiB, siecią, dźwiękiem i muzyką:

| Etap | Tekst | Grafika | Auto (wybrało grafikę) |
|---|---|---|---|
| Od wyboru do jądra, próbka co 1 s | około 8 s | około 8 s | około 8 s |
| Jądro → pulpit, pierwszy start systemu | 4,768 s | 4,754 s | 4,793 s |
| Jądro → pulpit, instalator | 4,077 s | 4,070 s | brak próby |
| Jądro → pulpit, system po restarcie | 4,714 s | 4,726 s | brak próby |

- **Jądro:** różnice 7–25 ms, bez stałego kierunku. Menu nie wpływa na ten etap.
- **BPR:** log nie ma znaczników czasu. Czas ładowania odczytano ze wzrostu pamięci maszyny, więc z dokładnością do 1 s. Większość to czytanie modułów, w tym 43,6 MB muzyki.
- **Rysowanie:** całe menu graficzne około 0,8 ms, ekran „Uruchamianie…” 0,6 ms, takt licznika 0,02 ms (kod produkcyjny na komputerze budującym, zapis do zwykłej pamięci). Zapis do bufora ekranu w QEMU może być wolniejszy.
- **Kod:** grafika nie zmienia trybu ekranu, nie czeka i nie przydziela pamięci przed menu. Nie znaleziono wady do naprawienia, więc niczego nie optymalizowano.
- **Możliwe źródło wrażenia:** w pierwszej próbie tekst wystartował sam po odliczaniu, a grafika po naciśnięciu Enter. W trybie tekstowym podczas ładowania przewijają się wiersze techniczne, a w grafice obraz stoi. To przypuszczenie, nie pomiar.

**Czego nie wiadomo:** różnicy poniżej 1 s przed startem jądra nie można wykluczyć. Do jej zmierzenia służy nowe narzędzie. Czyta log szeregowy na bieżąco, liczy czas od wyboru pozycji i niczego nie uruchamia ani nie zmienia w systemie:

```text
python3 narzedzia/brb/pomiar_startu.py               # drugi terminal, przed startem maszyny
python3 narzedzia/brb/pomiar_startu.py --porownaj    # mediany: tekst i grafika
```

Odtworzenie trzech zapisanych logów rozpoznało wszystkie 7 startów. Samo porównanie wymaga uruchomień QEMU, najlepiej po 5 na tryb, i osobnej zgody.

### 0.5. Testy i artefakty etapu 4

Logi: `.brb-build/grafika/dowody/bpr-final/`.

| Próba | Wynik |
|---|---|
| `test-brb-menu` | 294 115 sprawdzeń, 0 błędów; z prawdziwym `BRB.CFG` 294 131, 0 błędów |
| `test-brb-grafika` (źródła) | 45 401, 0 błędów |
| `test-brb-grafika-efi` (produkcyjny plik EFI) | 1146, 0 błędów |
| `test-brb-host` | 11 107 + ELF 48 665 + Faza 4A 233, 0 błędów |
| `test-brb-r2`, `test-brb-4b`, `test-brb-8r0-host` | 333, 752 i 101 648, 0 błędów |
| Testy workflow, metadanych i pomiaru (Python) | 68/68 |
| `test-powitanie` z kolejnością etapów, `test-powitanie-reboot` | bez błędów |
| `test-splash-timing`, `-first-frame`, `-snapshots`, `-production-path`, `test-startup-visibility` | bez błędów |
| Import zdjęć i muzyki (hosta) | 25, 70 i 17, 0 błędów |
| Wejście R1B na nowym jądrze | 201, 0 błędów |

Testy C++ działają z ASan i UBSan. Sześć celowych usterek (lista poza osią, żółty pasek, dawna szerokość panelu, wolny nagłówek, dłuższe minimum, import bez odświeżania) zostało wykrytych.

Uwagi do przebiegów:

- `make test-muzyka-pak-host` nie kompiluje się na tym komputerze, bo brakuje nagłówków OpenSSL. Ten sam test przeszedł z zastępczym nagłówkiem spoza repozytorium.
- Opcjonalny scenariusz `test-brb-host` z podanym prawdziwym jądrem daje 15 błędów. Ma wpisane na sztywno adresy dawnego jądra. Kod z HEAD daje te same 15 błędów, więc to nie jest skutek tych zmian. Testu nie zmieniano.
- Trzy przebiegi były nieważne i zostały powtórzone: jeden przerwał strażnik pamięci, a w dwóch zawiodła kontrola kopii źródeł do prób z usterkami. Są oznaczone `NIEWAZNY`.

| Artefakt | Rozmiar | SHA-256 |
|---|---|---|
| BRB EFI | 280 576 B | `d0f8fb79ceca3bb26e7cd8c5dff45f5bcb25595f666a69d86608e5556ac23d62` |
| Jądro | 15 456 280 B | `4e93031f5edea96578a8c292d251bd4112402037d11e737a9563c3f3653b02f8` |
| Jądro w ISO, bez symboli | 9 850 752 B | `9c47e5ddf2248326d2d47668398d7b70c60bb0947f0e3904f4ea4a31f7153f4c` |
| ISO `INTERFEJS=tekst`, z muzyką, użyte w próbach | 86 433 792 B | `2bec30ed66cf7733c0215584ed115cda1c5850b878e270b5584c58c905da705d` |
| ISO `INTERFEJS=grafika`, z muzyką, użyte w próbach | 86 433 792 B | `191901ade5d73fb42f9bba1542b3136bc39da836be38f227374aa6d26cefd313` |

- Oba ISO przeszły walidację. EFI w budowie ISO ma tę samą sumę co plik sprawdzony przez `test-brb-grafika-efi`.
- Od ostatniego ISO właściciela różnią się zawartością tylko jądro i `efi.img`.
- Ostatnie ISO właściciela (`adc9e56e…`) jest zachowane w `.brb-build/grafika/poprzednie/`, a poprzednie jądro i EFI w `dowody/bpr-final/przed/`. Historyczny EFI `eb659ec3…` jest nietknięty.
- ISO zawiera prywatne utwory właściciela, więc nie nadaje się do udostępniania.

| Kontrola jądra | Wynik |
|---|---|
| Kod | +112 B; dane i pamięć bez zmian |
| Koniec obrazu | `0xDB1000`, bez zmian; zapas 323 584 B; `[GRANICA] PASS` |
| W^X segmentów | żaden segment nie jest jednocześnie zapisywalny i wykonywalny |
| Pula tablic stron rozruchu | segmenty mają te same adresy, uprawnienia i liczbę stron co w poprzednim jądrze; tamto używało 12 z 64 ramek |
| Własność pamięci | bez nowych przydziałów i zakresów |
| Stos menu | największa ramka tekstu 2112 B (było 1792 B), grafiki 1792 B |

Powyższe wyniki powstały przed uruchomieniem nowego jądra. Potwierdzenie z uruchomień jest w punkcie A.4.

### 0.6. Zmienione pliki w etapie 4

- Menu: `rozruch/brb/uefi/menu_rozruchu.cpp`, `menu_rozruchu.h`, `ekran_graficzny.cpp`, `ekran_graficzny.h`, `program.cpp`
- Ekran startowy: `jadro/gui/ekran_powitalny.h`, `jadro/rdzen/kernel.cpp`
- Narzędzie: `narzedzia/brb/pomiar_startu.py` (nowe)
- Testy: `test_brb_menu.cpp`, `test_brb_grafika.cpp`, `test_brb_host.cpp`, `test_powitanie.cpp`, `test_powitanie_policy.py`, `test_splash_sekwencja.cpp`, `test_splash_timing.cpp`, `test_splash_snapshots.cpp`, `test_brb_pomiar_startu.py` (nowy)
- Ten dokument i podglądy w `menu-graficzne/`

Pełna lista plików ze wszystkich etapów jest w rozdziale 13.

## 0A. Etap 3: ekran startowy, menu tekstowe, stopka BPR

Zapis poprzedniego etapu. Tempo ekranu startowego, kolory i układ menu zastąpił rozdział 0.

### 0A.1. Dlaczego zniknął drugi komunikat

**System zaczął startować szybciej, niż trwała animacja.** To nie jest wina menu graficznego ani przekazania bufora ramki. Kod ekranu startowego nie zmienił się od 2026-11-16.

1. Drugi komunikat zaczynał się pojawiać dopiero 4,0 s po pierwszej klatce, a był pełny po 4,45 s.
2. Gotowy pulpit po 1,5 s od razu rozpoczyna zanikanie. Niedokończone etapy były wtedy celowo pomijane. Do 2026-11-16 obowiązywało minimum 6,4 s, więc skrót był niemożliwy.
3. Przy emulacji TCG pulpit był gotowy po 8–14 s i cała animacja się mieściła. 2026-12-03 doszła obsługa KVM. Od tego czasu pulpit jest gotowy po około 4–6 s, czyli mniej więcej wtedy, gdy drugi komunikat miał się dopiero zacząć.

| Zapisy startów | Pulpit gotowy (mediana) | Od jądra do pulpitu |
|---|---|---|
| 11-27 … 12-02, TCG | 8,5–13,8 s | 2,6–2,9 s |
| 12-03, TCG | 14,1 s | 4,1 s |
| 12-03, sesje po dodaniu KVM | 6,2 s | 0,3 s |
| 12-23 i 12-24, `runuefi-brb` | 4,3–4,5 s | 0,2–0,3 s |

Wiersze TCG obejmują tylko starty, przy których tryb był zapisany. Dla sesji z 12-03 po dodaniu KVM wynika z opisu commitów `8e526b7` i `1878abc`.

Czas liczy zegar jądra, zerowany przy jego starcie. Czas spędzony w menu się do niego nie wlicza. Starty z 12-24 sprzed menu graficznego i po jego dodaniu mają takie same czasy. Zapisy nie zawierają chwil pokazania poszczególnych napisów, więc sam moment pominięcia wynika z kodu i z tych czasów, a nie z nagrania ekranu.

W kodzie napis brzmiał zawsze „Niezależny system”. Zgodnie z wymaganiem brzmi teraz „Niezależny system operacyjny”.

### 0A.2. Poprawka

Zmieniony jest tylko automat etapów w `jadro/gui/ekran_powitalny.h` i maska napisu. Kolejność startu jądra, planista, zegary, pamięć i zabezpieczenia są bez zmian.

- **Szybszy nagłówek.** Logo, tytuł i linia pojawiają się co 0,6 s zamiast co 1 s. Między komunikatami zostaje pełna sekunda. Oba są w pełni widoczne po 3,25 s zamiast 4,45 s.
- **Układ zwarty.** Gdy pulpit jest gotowy wcześniej, brakujące elementy pojawiają się razem. Zanikająca plansza zawsze ma oba komunikaty.
- **Bez opóźnień.** Zanikanie zaczyna się w tej samej chwili i trwa tyle samo co wcześniej: najwcześniej po 1,5 s, przez 0,6 s. Nie ma czekania, pętli ani udawanego postępu.

Podglądy z obecnym tempem są w punkcie 0.3. Klatki narysował produkcyjny renderer jądra uruchomiony na komputerze budującym.

| Pulpit gotowy po | Oba komunikaty w pełni | W tym przed zanikaniem |
|---|---|---|
| 0,5 s | 1,1 s | 0,5 s |
| 1,2–3,0 s | 0,6 s, podczas zanikania | 0 |
| 3,5 s | 0,7 s | 0,1 s |
| 4,0 s | 1,2 s | 0,6 s |
| 4,5 s | 1,7 s | 1,1 s |
| 5,3 s | 2,5 s | 1,9 s |

Tabela zakłada regularne odświeżanie. Przy długiej przerwie w odświeżaniu komunikaty mogą pojawić się dopiero razem, na początku zanikania.

### 0A.3. Propozycja czasu minimalnego (niewdrożona)

Gdyby pulpit był gotowy między 1,2 a 3,5 s, oba napisy byłyby widoczne tylko podczas zanikania. Można wtedy przytrzymać planszę, aż oba będą w pełni widoczne przez 0,8 s. Przy obecnych czasach startu dodałoby to najwyżej około 0,3 s. Przy pulpicie gotowym po 1,5 s start wydłużyłby się o około 1,3 s.

**Decyzja właściciela: odrzucona.**

### 0A.4. Menu tekstowe

![Menu tekstowe](menu-graficzne/tekst-80x25.png)

Po użyciu strzałki odliczanie znika:

![Zaznaczona druga pozycja](menu-graficzne/tekst-strzalka-80x25.png)

Obraz powstał z siatki znaków wypisanej przez kod menu, narysowanej czcionką i kolorami konsoli z pliku OVMF używanego przez `runuefi-brb`. To nie jest zrzut z QEMU.

- Usunięto podtytuł, linię z kresek i długie opisy. Teksty są takie same jak w menu graficznym.
- „Start za N s” odlicza na żywo. Co sekundę zmienia się tylko ten wiersz, bez migotania ekranu.
- Strzałki i kropka „·” są używane, gdy konsola je potwierdza. W czcionce OVMF są na pewno. W przeciwnym razie pojawia się „Gora/dol” i „-” ([podgląd](menu-graficzne/tekst-ascii-80x25.png)).
- Nazwy pozycji nadal pochodzą z `BRB.CFG`. Klawisze, skróty 1–9 i układy dla małych konsol działają jak wcześniej. Konsola bez pozycjonowania kursora pokazuje listę z nieruchomym licznikiem.
- Po wyborze widać „Uruchamianie Bursztyn OS...”, jak w grafice. Techniczne wiersze ładowania zostały w trybie tekstowym, bo pomagają w diagnozie.

### 0A.5. Skrót BPR

Stopka obu menu to `BPR 0.1.0 · UEFI`, z numerem z `wersja.h`. Ten sam skrót ma nagłówek ładowania w trybie tekstowym. Nazwy wewnętrzne, pliki, polecenia, `BRB.CFG`, kody `BRB-E…` i logi pozostają bez zmian. Porównanie podglądów zaakceptowanego menu graficznego wykazało różnicę tylko w prostokącie z tymi trzema literami.

## 1. Podgląd

Poniższe obrazy narysował **kod maszynowy z produkcyjnego pliku `brb-x64.efi`**, wykonany na komputerze budującym na modelu firmware. To nie są zrzuty z QEMU ani z prawdziwego firmware.

Menu, dwie sekundy przed startem:

![Menu graficzne](menu-graficzne/menu-1280x800.png)

Po użyciu strzałki odliczanie znika:

![Zaznaczona druga pozycja](menu-graficzne/menu-strzalka-1280x800.png)

Ekran startu:

![Uruchamianie](menu-graficzne/uruchamianie-1280x800.png)

Błąd rozruchu:

![Rozruch przerwany](menu-graficzne/blad-1280x800.png)

Pozostałe: [start instalatora](menu-graficzne/uruchamianie-instalatora-1280x800.png), [800×600](menu-graficzne/menu-800x600.png), [1920×1080](menu-graficzne/menu-1920x1080.png), [najmniejszy ekran 480×360](menu-graficzne/menu-480x360.png), [16 pozycji](menu-graficzne/menu-16-1280x800.png).

## 2. Włączenie

Nowy opcjonalny klucz w sekcji `[globalne]` pliku `BRB.CFG`:

| Wartość | Działanie |
|---|---|
| `interfejs = tekst` | domyślne w `BRB.CFG`, także przy braku klucza. BRB nie sięga po GOP przed menu |
| `interfejs = grafika` | grafika na ekranie od 480×360; w przeciwnym razie tekst |
| `interfejs = auto` | grafika na ekranie od 800×600; w przeciwnym razie tekst |

Inna wartość albo powtórzony klucz to błąd konfiguracji, jak przy pozostałych kluczach. Dotychczasowe pliki `BRB.CFG` działają bez zmian. Starsze wersje BRB odrzucą plik z nowym kluczem, dlatego generator zapisuje go tylko dla `grafika` i `auto`.

W lokalnym ISO wybiera się to zmienną Makefile, domyślnie `auto`. Zmiana ponawia tylko pakowanie, bez kompilacji. Tryb awaryjny:

```text
make runuefi-brb INTERFEJS=tekst
```

## 3. Błędne napisy: przyczyna i poprawka

Zamiast „BURSZTYN OS” pojawiało się „B????”, zamiast podtytułu „BB”, a w stopce „B?$\\?”. Obraz odtworzono bez QEMU, wykonując kod z tego samego pliku EFI:

![Wada przed poprawką](menu-graficzne/wada-przed-poprawka.png)

### Przyczyna

Zawiódł linker, a nie Unicode, czcionka ani długości napisów.

1. Tytuł, podtytuł i stopka były stałymi `inline constexpr` w nagłówku, wspólnymi dla dwóch plików źródłowych.
2. G++ oznacza takie stałe symbolem `STB_GNU_UNIQUE`.
3. GNU ld 2.46, gdy łączy obiekty ELF w plik PE, nie uzupełnia odwołań do takiego symbolu z drugiego i kolejnych plików obiektowych. Zostawia przesunięcie 0 i nie zgłasza błędu.
4. Program czytał więc jako tekst własne instrukcje, leżące tuż za odwołaniem. Pierwszą literę „B” kompilator wpisał w kod na stałe. Dla podtytułu następne bajty to `ba 42 00`, czyli „B” i koniec napisu: stąd „BB”.

Menu tekstowe leżało w pierwszym z tych plików, dlatego było poprawne. Pozycje menu i pozostałe napisy nie były takimi stałymi. Porównanie wszystkich sprawdzalnych odwołań w starym pliku wykazało 5 błędnych (tytuł i podtytuł po dwa razy, stopka raz) i 1626 poprawnych. Wadę odtwarza też program z dwóch plików po jednej linii, a przy zwykłym wyjściu ELF ona nie występuje.

### Dlaczego testy tego nie wykryły

Testy hosta kompilowały te same źródła, ale łączyły je do zwykłego programu ELF. Wada powstawała dopiero przy łączeniu pliku EFI, którego żaden test nie wykonywał. Wcześniejsze podglądy też pochodziły z kodu hosta, więc pokazywały poprawne napisy.

### Poprawka i zabezpieczenia

- **Flaga `-fno-gnu-unique`** w budowie BRB. Stałe dostają zwykłe oznaczenie, które ld obsługuje poprawnie. W nowym pliku zgodnych jest wszystkie 1618 porównanych odwołań.
- **Kontrola przed łączeniem** (`sprawdz_obiekty_brb.py`) przerywa budowę, gdy pojawi się symbol tego rodzaju.
- **`make test-brb-grafika-efi`** wczytuje produkcyjny plik EFI jak firmware, wykonuje jego menu i porównuje każdą klatkę z oczekiwaną.

Po celowym usunięciu flagi budowa kończy się błędem. Gdy ominie się także tę kontrolę, test na pliku EFI wskazuje błędne klatki menu i ekranu startu.

## 4. Wygląd

| Element | Było | Jest |
|---|---|---|
| Tło | `#101010` | grafit `#17181B` |
| Logo (do 1080p) | 150 px | 124 px |
| Nagłówek | 42 px i podtytuł | 36 px, bez podtytułu |
| Zaznaczenie | pełny pomarańczowy pasek | tło `#282A2F` i bursztynowy znacznik 3 px |
| Odliczanie | „Automatyczny start zaznaczonej pozycji po 3 s” | „Start za 3 s” |
| Po użyciu strzałki | „Automatyczny start zatrzymany” | pusty wiersz |
| Klawisze | długi opis | „↑ ↓ Wybierz   Enter Uruchom” |
| Stopka | „BRB 0.1.0 \| x86-64 \| UEFI” | „BPR 0.1.0 · UEFI”, numer z `wersja.h` |
| Ekran startu | „Wybrano: Uruchom Bursztyn OS” | „Uruchamianie Bursztyn OS…” |

- Bursztyn mają tylko logo, znacznik wyboru i tytuł ekranu błędu. Delikatna obwódka logo pochodzi z oryginalnego pliku.
- Cyfry przy pozycjach zostały. Pokazują skróty 1–9, choć opis już ich nie wymienia.
- Tekst ekranu startu wynika z rodzaju wpisu: „Uruchamianie instalatora…”, „Ponowne uruchamianie…”, „Wyłączanie…”. Dla systemu powstaje z nazwy w `BRB.CFG`.
- Ekran startu ma logo i nagłówek w tym samym miejscu co menu. Nie ma sztucznych opóźnień ani udawanego postępu.
- Kontrast na tle: nazwy 10,9:1, wybrana nazwa 12,8:1, opisy 6,8:1, stopka 4,9:1.
- Kolory menu tekstowego opisuje punkt 0.2.

## 5. Architektura

Menu ma jeden stan, jedną obsługę klawiatury, jeden licznik i jedno zarządzanie watchdogiem, w `menu_rozruchu.cpp`. Widok tekstowy i graficzny tylko czytają ten stan.

| Plik | Rola |
|---|---|
| `uefi/menu_rozruchu.*` | stan, pętla, klawiatura, odliczanie, watchdog, widok tekstowy |
| `uefi/menu_widok.h` | wspólny stan i teksty obu widoków |
| `uefi/ekran_graficzny.*` | wybór i kontrola ekranu, układ, menu, ekran ładowania i błędu |
| `wspolne/plotno.*` | prostokąt, tekst i maska z przycinaniem; bez zależności od UEFI |
| `wspolne/zasoby_grafiki_dane.h` | wygenerowane maski logo i liter |

### Kontrola ekranu

- BRB rysuje w **bieżącym** trybie. Nie wywołuje przed menu `SetMode` ani `Blt`. Tryb dla jądra ustawia później faza 4B, tak jak dotychczas.
- Format, wymiary, długość wiersza, rozmiar i adres sprawdza ta sama funkcja, która sprawdza bufor dla jądra (`waliduj_framebuffer`). Przyjmowane są te same formaty: BGRX i zgodna z nim maska bitów.
- Dodatkowo bufor musi być wyrównany, nie może nachodzić na obraz BRB ani na pamięć operacyjną według mapy UEFI.
- Przy więcej niż jednym ekranie sprzętowym BRB wybiera tekst, bo nie wiadomo, na który patrzy użytkownik.
- Przed każdym rysowaniem BRB sprawdza, czy firmware nie zmieniło trybu, adresu ani rozmiaru. Po zmianie nie zapisuje już ani jednego piksela.
- Bufor ramki nie jest odczytywany. Nie ma bufora pełnoekranowego ani stałych przydziałów pamięci.
- Po pierwszej próbie `ExitBootServices` BRB nie wraca do kodu menu, więc nie wywołuje już usług firmware ani nie rysuje.

### Powrót do tekstu

Działa w każdej chwili. Menu tekstowe przejmuje zaznaczoną pozycję, pozostały czas i zatrzymanie odliczania. Gdy grafika zawiedzie podczas ładowania albo na ekranie błędu, konsola tekstowa pokazuje kod błędu i wyjaśnienie, każdą linię raz. Przyczyna odrzucenia ekranu jest w logu: `[BRB] grafika: niedostepna - …; menu tekstowe`.

## 6. Logo i czcionka

| Zasób | Pochodzenie | SHA-256 |
|---|---|---|
| Logo | `obrazy/logo.png`, 840×916, dodane w `5a2c35b`; to samo źródło co ekran powitalny jądra | `1dd577f1bc7baf9ce70e4e61963813cb83d67f5d04d73c0e48c829837cf43ee9` |
| Noto Sans Regular v2.015 | `czcionki/otf/`, SIL OFL 1.1 | `bfb44de2c2031c391ff856943fe8f105ebb5d725cb9a04d493d211d5bbd5c21b` |
| Noto Sans Bold v2.015 | jak wyżej | `ad862ec2c77ce672bd9013dc756d058e77b8b49f0a70f6c3be5148017c99c5ed` |
| DejaVu Sans, tylko ↑ i ↓ | `czcionki/ttf/`, licencja DejaVu; Noto Sans nie ma strzałek | `ae7b7855e115a5966d8b1b3f80f254ccc117ec86f9965e202ee2940453837280` |

- Obrazy i litery przelicza na maski narzędzie hosta (`make brb-zasoby-grafiki`). BRB nie zawiera dekodera PNG ani czcionek TTF/OTF. `test-brb-grafika` sprawdza, że wersjonowany plik jest zgodny z ponownie wygenerowanym.
- Zestaw liter: ASCII, wszystkie polskie litery, podstawowa interpunkcja i dwie strzałki. Inny znak jest rysowany jako `?`.
- Logo podlega `TRADEMARKS.md`. Licencje obu czcionek są już na ISO, a wykaz `licencje-i-zaleznosci.md` jest uzupełniony.

## 7. Zmiany wspólne dla obu widoków

Dotyczą także zaakceptowanego menu tekstowego. **Właściciel zaakceptował je 2026-12-24.** Klawisze menu tekstowego się nie zmieniły.

| Obszar | Było | Jest |
|---|---|---|
| Zegar | jeden limit na cały czas | takt co 1 s; start następuje dokładnie wtedy, gdy licznik dojdzie do 0 |
| Kod watchdoga | `0`, zarezerwowany dla firmware | `0x42524200`, poza zakresem `0–0xFFFF` |
| Błędy watchdoga | niewidoczne | zapisywane w logu |
| Gdy wyłączenie watchdoga się nie uda | licznik ustawiany potem na 300 s | BRB nie rusza go drugi raz |
| Powrót do firmware po błędzie | uzbrojony licznik zostawał włączony | BRB wyłącza licznik, który sam uzbroił |

- UEFI nie pozwala odczytać poprzedniego ustawienia watchdoga. BRB nie twierdzi więc, że je przywraca. Log mówi „ustawiony na 300 s (poprzedni stan nieznany)”.
- Zakres kodów, sekundy i wyłączanie zerem potwierdzają komentarze w źródłach EDK II (`SetWatchdogTimer.c`). Strona uefi.org blokuje automatyczne pobieranie, więc tekstu samej specyfikacji nie udało się odczytać.
- Licznik na ekranie maleje w obu widokach.
- **Esc** nadal nie działa, choć przewiduje go specyfikacja (rozdział 9.2). To osobna zmiana, nie wykonano jej.

## 8. Przebieg prac

**Etap 1 (2026-12-24, do 06:15).** Poprzednia sesja urwała się o 05:11 podczas testów mutacyjnych, a o 05:19 komputer uruchomił się ponownie. Zastano kompletną implementację, generator zasobów, opcję `INTERFEJS` i testy. Uzupełniono wtedy:

- wiersz logu przy awarii grafiki tuż po wyborze pozycji,
- testy utraty grafiki po wyjściu z menu i powrotu wyjaśnienia błędu na konsolę,
- ISO, podglądy i raport.

**Etap 2 (POLISH).** Usunięto przyczynę błędnych napisów, dodano test produkcyjnego pliku EFI, odświeżono wygląd i teksty. Nowe testy wykryły po drodze jedną regresję: większy odstęp nie mieścił ekranu błędu na 480×360. Poprawiono ją.

**Etap 3 (FINAL-POLISH, 2026-12-24).** Przywrócono oba komunikaty ekranu startowego, odświeżono menu tekstowe i wprowadzono skrót BPR. Punkty 3–6 opisują etapy 1 i 2.

**Etap 4 (BPR-FINAL, 2026-12-24).** Wyśrodkowano listę, zmieniono kolory menu tekstowego, przyspieszono komunikaty ekranu startowego i porównano czasy. Opisuje go rozdział 0.

## 9. Testy offline etapu 3

Wyniki etapu 4 są w punkcie 0.5.

Logi etapu 3: `.brb-build/grafika/dowody/final-polish/`. Testy źródeł działają z ASan i UBSan.

| Próba | Wynik |
|---|---|
| `test-brb-grafika` (źródła) | 31 223 sprawdzenia, 0 błędów |
| `test-brb-grafika-efi` (produkcyjny plik EFI) | 1080, 0 błędów |
| `test-brb-menu` | 133 551, 0 błędów; z prawdziwym `BRB.CFG` 133 567, 0 błędów |
| `test-brb-host` | 11 107 + ELF 48 665 + Faza 4A 233, 0 błędów |
| Walidator PE | 32 uszkodzone obrazy, wszystkie odrzucone |
| `test-brb-r2`, `test-brb-4b` | 333 i 752, 0 błędów |
| `test-brb-8r0-host` | 101 648, 0 błędów |
| `test_brb_dev_workflow.py`, `test_brb_dev_metadata.py` | 66/66 |
| `test-powitanie` (wygląd, maski, zasady, kolejność etapów) | bez błędów; kolejność etapów 19 599 |
| `test-splash-timing`, `-first-frame`, `-snapshots`, `-production-path` | bez błędów |
| `test-powitanie-reboot`, `test-startup-visibility` | bez błędów |

- Zmieniono celowo dawną asercję, która wymagała pomijania komunikatów przy szybkim starcie. Nowy test sprawdza 13 chwil gotowości pulpitu od 0 do 9 s: oba komunikaty są na ekranie, a zanikanie zaczyna się i kończy tam, gdzie wcześniej.
- Test menu tekstowego porównuje cały ekran wiersz po wierszu przy każdym takcie, w pięciu rozmiarach konsoli i sześciu zestawach znaków.
- Sześć celowo wprowadzonych usterek (między innymi brak układu zwartego, dłuższe minimum i stojący licznik) zostało wykrytych.
- Pierwszy wspólny przebieg przerwał strażnik pamięci, a drugi przekroczył limit czasu. Powtórzono je z mniejszą równoległością i wszystkie próby zakończyły się wynikiem.

`test-brb-grafika` porównuje piksel w piksel każdy wiersz ekranu z napisem zapisanym w teście: nagłówek, pozycje, odliczanie, klawisze, stopkę i ekran startu, w 11 rozdzielczościach od 480×360 do 3840×2160. Obcy znak w którymkolwiek z tych wierszy jest błędem. Sprawdza też wspólną lewą krawędź pozycji, środkowanie, przycinanie, kontrast i powrót do tekstu.

`test-brb-grafika-efi` powtarza przebieg menu, ekrany startu, ekran błędu i menu tekstowe kodem z pliku EFI, w pięciu rozdzielczościach.

Bez podanego katalogu ten cel buduje EFI w `.brb-build/uefi/` i zastąpiłby historyczny plik `eb659ec3…`. Dlatego należy go uruchamiać tak:

```text
make BRB_BUILD=.brb-build/grafika/budowa test-brb-grafika-efi
```

Wyniki z etapu 1, których zmiany nie dotyczą (te same źródła): konfiguracja (milion iteracji fuzzingu), ISO 9660 i odczyt blokowy, bez błędów. Mutacje z etapu 1 (36 z 37 wykrytych) dotyczą poprzedniej wersji wyglądu i nie były powtarzane.

## 10. Zasoby i tożsamości etapu 3

Obecne tożsamości są w punkcie 0.5.

| Artefakt | Rozmiar | SHA-256 |
|---|---|---|
| BRB EFI, nowy | 280 064 B | `43551f2059f865d835c0c8dc745fc157c579dc838d043316ce79da40c245b455` |
| BRB EFI z etapu 2 | 277 504 B | `19aa8df60bc321723749cccfa3d05800aeeba11dc4b4cc45e19efab7083dd79e` |
| BRB EFI, zaakceptowany (tylko tekst) | 186 880 B | `8f76962c5d76e04c4df3fd86fcddfcba9f4db1bb9805cb6cc5e7adecda474c5f` |
| Jądro, nowe | 15 456 240 B | `65fc6ac9a13e3bd7d1a10379a36c9fa84be660001b555fdaafdb9aa5221aacdb` |
| Jądro, poprzednie | 15 446 136 B | `fa82773ffd39a1e80d1bbfb709d6abf579590d397f09995c087897b495db23ae` |
| ISO domyślne (`tekst`, bez muzyki), opublikowane | 42 829 824 B | `6c4163dc511b66cdab6ecf77e681ae04f6198fe635d0a1a22d2128061b480072` |
| ISO z `INTERFEJS=grafika`, bez muzyki | 42 829 824 B | `4c57dc9ae7479168e71a080b85c315d888a9f3a05907f2324de2f0cd5200c060` |

- Oba ISO przeszły walidację. Od poprzedniego ISO właściciela różnią się tylko jądrem i `efi.img`; wariant graficzny ma dodatkowo jeden wiersz w `BRB.CFG`.
- EFI w ISO ma tę samą sumę co plik sprawdzony testem `test-brb-grafika-efi`.
- Wcześniejsze ISO `79bbb24c…` i `9cd1fc90…` są w `.brb-build/grafika/poprzednie/`. Historyczny `.brb-build/uefi/brb-x64.efi` (`eb659ec3…`) jest nietknięty.

| Zużycie | Było | Jest |
|---|---|---|
| Kod i dane stałe jądra | 1 843 008 B | 1 848 624 B (+5616 B, z tego 5408 B to dłuższy napis) |
| Pamięć zajęta przez obraz jądra | do `0xDB0000` | do `0xDB1000` (+4 KiB) |
| Zapas do granicy `0xE00000` | 327 680 B | 323 584 B; kontrola `[GRANICA] PASS` |
| Przydziały pamięci ekranu startowego | jedna powierzchnia | bez zmian |
| Pełne klatki przed gotowością pulpitu po 4 s | do 17 | do 23 |
| Rysowanie klatki 1280×800 na komputerze budującym | 1,36 ms | 1,41 ms |
| Program BRB w pamięci (`SizeOfImage`) | 573 440 B | 577 536 B |
| Największa ramka stosu menu tekstowego | 1688 B | 1792 B |

Dodatkowe klatki to łącznie około 8 ms rysowania, do tego dochodzi wysłanie ich na ekran. Wpływu na czas startu w QEMU nie zmierzono. Maski menu graficznego mają nadal 72 548 B.

## 11. Ograniczenia

- Etap 3 właściciel sprawdził w QEMU/KVM. Etap 4 sprawdził w menu tekstowym i graficznym (punkt A.3). Na fizycznym komputerze nie sprawdzano żadnej wersji. Testy offline tego nie zastępują.
- Nie zmierzono, jak często jądro odświeża ekran podczas startu pod KVM. Od tego zależy, ile dłużej od nominalnych trwają etapy ekranu startowego.
- Konsola może nie potwierdzić strzałek lub kropki, na przykład przez dołączony terminal szeregowy. Wtedy menu tekstowe pokaże wersję ASCII.
- Test pliku EFI obejmuje menu, ekran startu i ekran błędu, a nie cały rozruch.
- Karta `virtio-gpu-pci` bez zgodności z VGA zwykle nie udostępnia w GOP liniowego bufora, więc tam powinien pojawić się tekst. `make runuefi-brb` używa standardowej karty VGA.
- Format RGBX nie jest obsługiwany, tak samo jak dotychczas dla jądra.
- Menu graficzne nie jest widoczne na terminalu szeregowym. Log `[BRB]` działa jak wcześniej.
- Na bardzo wolnym buforze ramki rysowanie może wydłużyć sekundę. Licznik i chwila startu pozostają zgodne.
- Rzadkie błędy bez osobnego wyjaśnienia (m.in. wariant 8-R0) pokazuje konsola tekstowa.
- Czekania dłuższego niż 5 minut nie sprawdzano w firmware.
- ZT-12 OPEN, Faza 6-S.5b NOT STARTED. To nie jest certyfikacja wydania.

## 12. Próba ręczna

Instrukcja do powtórzenia. Próbę akceptacyjną opisuje punkt A.3.

QEMU uruchamia właściciel albo agent po osobnej zgodzie. Zmiana trybu tylko przepakowuje ISO, bez kompilacji.

```text
make runuefi-brb INTERFEJS=tekst   MUZYKA_W_ISO=1
make runuefi-brb INTERFEJS=grafika MUZYKA_W_ISO=1
make runuefi-brb INTERFEJS=auto    MUZYKA_W_ISO=1
```

W każdym trybie:

1. Lista stoi pod środkiem nagłówka. Po naciskaniu strzałek napisy się nie przesuwają, a pasek ma stałą szerokość.
2. W trybie tekstowym nagłówek jest biały, pozycje jasnoszare, a pasek szary. Nie ma żółtego paska.
3. Cała stopka „BPR 0.1.0 · UEFI” jest widoczna.
4. Bez klawiszy licznik schodzi do 1 i startuje system. Strzałka chowa licznik, Enter i cyfry 1–3 działają.
5. Ekran startowy pokazuje oba komunikaty na tyle długo, że da się je przeczytać. Potem pojawia się pulpit.
6. Grafika nie wydaje się wolniejsza od tekstu. Dla liczb: przed każdym startem uruchom w drugim terminalu `python3 narzedzia/brb/pomiar_startu.py`.
7. Sieć, dźwięk i muzyka działają jak wcześniej.

**Automatyczny powrót do tekstu** (opcjonalnie): wymaga osobnego, zatwierdzonego polecenia QEMU z ISO `INTERFEJS=grafika` i kartą bez liniowego bufora (`-vga none -device virtio-gpu-pci`).

8. Oczekiwany wynik: menu tekstowe i wiersz logu `[BRB] grafika: niedostepna - …`. Na takiej karcie sam start systemu może zakończyć się błędem grafiki fazy 4B. To dotychczasowe zachowanie.

## 13. Zmienione pliki

Nowe:

- `docs/brb/brb-uefi-graphical-menu.md`
- `docs/brb/menu-graficzne/` (18 plików PNG)
- `narzedzia/brb/generuj_zasoby_grafiki.cpp`
- `rozruch/brb/uefi/ekran_graficzny.cpp`, `ekran_graficzny.h`, `menu_widok.h`
- `rozruch/brb/wspolne/plotno.cpp`, `plotno.h`, `zasoby_grafiki_dane.h`
- `narzedzia/brb/pomiar_startu.py`
- `testy/test_brb_grafika.cpp`, `testy/brb_obraz_efi.h`, `testy/test_brb_pomiar_startu.py`

Zmienione poza BRB (ekran startowy jądra):

- `jadro/gui/ekran_powitalny.h`, `jadro/gui/napisy_powitania_dane.h` (generowany), `jadro/rdzen/kernel.cpp`
- `narzedzia/generuj_napisy_powitania.cpp`
- `testy/test_powitanie.cpp`, `test_powitanie_policy.py`, `test_napisy_powitania.py`, `test_splash_sekwencja.cpp`, `test_splash_timing.cpp`, `test_splash_snapshots.cpp`

Zmienione w BRB i narzędziach:

- `Makefile`
- `docs/brb/licencje-i-zaleznosci.md`, `docs/brb/specyfikacja-techniczna.md`
- `narzedzia/brb/dev_workflow.py`, `narzedzia/brb/generuj_brb_cfg6.py`, `narzedzia/brb/sprawdz_obiekty_brb.py`
- `rozruch/brb/uefi/menu_rozruchu.cpp`, `menu_rozruchu.h`, `program.cpp`, `program.h`
- `rozruch/brb/wspolne/konfiguracja.cpp`, `konfiguracja.h`
- `testy/test_brb_dev_workflow.py`, `test_brb_host.cpp`, `test_brb_konfiguracja.cpp`, `test_brb_menu.cpp`

W etapie 3 zmieniły się z tej listy: `menu_rozruchu.cpp`, `menu_widok.h`, `ekran_graficzny.cpp`, `program.cpp`, `test_brb_menu.cpp`, `test_brb_host.cpp`, `test_brb_grafika.cpp`, ten dokument i podglądy.

Kolejności startu jądra, planisty, zegarów, zarządzania pamięcią, zabezpieczeń, faz ładowania, limitów, sieci, dźwięku i pakowania muzyki nie zmieniono.

BPR-FINAL ACCEPTED
