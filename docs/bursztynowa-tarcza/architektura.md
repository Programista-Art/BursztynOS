> Aktualizacja: [etap 5A — wspólna tożsamość obrazu BUR i odczyt 117](raport-etap5a.md). [Decyzje właściciela](decyzje-etap5a.md) zatwierdzają tylko 5A; trwałe polityki nadal nie są wdrożone. Etap 4 pozostaje PARTIAL dla rezerwacji legacy.

> Uzupełnienie aktualnej architektury: [etap 4](raport-etap4.md), w szczególności epoka fokusu, blokada cleanup, 112 v2 i 113 v3. Poniżej historyczny opis etapu 3. [Projekt trwałych polityk](polityki-trwale-projekt.md) nie jest wdrożeniem.

# Bursztynowa Tarcza — architektura etapu 3

Tarcza jest natywnym interfejsem Ring 3 do PZB. Jądro utrzymuje i egzekwuje politykę niezależnie od okna. Etap 3 dodaje zarządzanie **ulotnymi ograniczeniami domen**, nie trwałe polityki aplikacji ani zmianę poziomu PZB. Wyniki wykonanych weryfikacji i ich granice opisuje [raport](raport.md). Historyczne raporty etapów 1 i 2 zachowano w tym samym pliku.

## Model zaufania i autoryzacja

Właściciel zatwierdził model **lokalnego operatora zaufanej sesji graficznej**. Każda osoba uprawniona do korzystania z tej lokalnej sesji może przez zweryfikowaną Tarczę zarządzać obsługiwanymi ograniczeniami runtime. Nie jest to uwierzytelnienie człowieka ani administratora. Nie dodano haseł, kont ani sesji wieloużytkownikowych. Przyszłe uwierzytelnienie może dołożyć warunek w bramce jądra.

Zaufane są jądro, loader, wbudowana tabela skrótów systemowych, router sprzętowego wejścia, Menedżer okien i kod zweryfikowanej Tarczy. Niezaufane są dane Ring 3, manifesty dyskowe, ścieżki podane przez aplikację, PID bez generacji, treść IPC i SHM oraz argumenty BWS. Nie zakłada się kompromitacji samego jądra lub zaufanego obrazu Tarczy. Nie zapewnia się izolacji przepływu informacji między świadomie współpracującymi niezależnymi aplikacjami ani ochrony przed socjotechniką imitującą wygląd okna.

Poziomy z `pzb.h` pozostają bez zmian: 0 jądro, 1 sterowniki, 2 usługi systemowe, 3 aplikacje zaufane, 4 aplikacje użytkownika, 5 piaskownica. Poziom, maska praw, tożsamość wykonywalnego obrazu, tożsamość procesu i prawa obiektu są różnymi warunkami.

Bit 11 `PRAWO_INSPEKCJA_BEZPIECZENSTWA` zachowuje wyłącznie inspekcję. Nowy bit 12 `PRAWO_ZARZADZANIE_POLITYKA` jest uprzywilejowany; parser manifestu nie nadaje go. Tabela `uruchamianie_polityka.h` przyznaje go wyłącznie Tarczy. Loader usuwa go z innych obrazów, również ładowanych szeroką maską. Zarządzanie wymaga łącznie:

- PZB 3 i bitu 12;
- sidecaru loadera potwierdzającego SHA-256 **tego samego wczytanego bufora**, związany z PID i generacją;
- chronionej, niezarządzalnej domeny instancji Tarczy.

Sama nazwa, ścieżka, PZB 3, SYSTEM_CONFIG lub bit inspekcji nie wystarczają. Jedyna inicjalizacja z całym `PRAWA_ZNANE` dotyczy PID 0; istniejące aplikacje mają jawne maski. Bit 12 nie trafił do Menedżera okien, Ustawień ani innych zaufanych aplikacji. Tarcza uruchomiona przez zwykłą domenę dziedziczy jej ograniczenia i **nie otrzymuje zarządzania**, zachowując inspekcję. Nie dostaje sieci, zapisu, kończenia procesów lub ogólnego uruchamiania programów.

## Zaufana interakcja

BWS 37/38 rejestrują dla autoryzowanej Tarczy tylko poprawnie skopiowane zdarzenia sprzętowego routera: zwolnienie myszy lub klawisz. Wymagany jest aktualny fokus, wiek do 5 s i prawidłowy znacznik pochodzenia. IPC_READY, drag, TIMER i wiadomości o oknach nie są aktywacją. Nie istnieje komenda IPC Tarczy zmieniająca politykę. Samo ustawienie tytułu podobnego do Tarczy niczego nie autoryzuje.

Przygotowanie BWS 115 zużywa świeżą interakcję. Zwrócony token jest jednorazowy, związany z procesem operatora i jego generacją, celem PID/generacja/domena, rewizją oraz dokładną maską. Termin to 7500 ticków, obecnie 30 s. Zatwierdzenie wymaga **nowej** interakcji wygenerowanej po przygotowaniu; stary klawisz dopiero wyjęty z kolejki nie wystarcza. Przed mutacją ponownie sprawdza się cel, członkostwo i rewizję. Zmiana składu domeny wymaga ponownego potwierdzenia. Anulowanie usuwa tylko oczekujące potwierdzenie tego operatora.

Natywne okno dialogowe pokazuje nazwę, PID, generację, domenę, rewizję, członków i zmianę każdej maski. Domyślnym przyciskiem jest Anuluj. Nazwa prezentowana w potwierdzeniu ma usuwane znaki sterujące i znaki sterowania kierunkiem tekstu. Jądro egzekwuje związek potwierdzenia ze zmianą; GUI jest zaufane w kwestii treści dialogu. Dialog nie jest uwierzytelnieniem człowieka ani mechanizmem bezpiecznej sekwencji uwagi.

## Domeny i życie procesu

Istniejąca tabela `pzb_domeny.h/.cpp` ma 16 slotów procesów i 16 domen. Nie zmieniono `proces_t`, schedulera ani mapowania pamięci. Slot przechowuje generację, domenę, bazę oraz własną i odziedziczoną maskę. Domena ma niepowtarzany 64-bitowy identyfikator, maskę, członków, referencje, rewizję i epokę polityki.

`efektywne = bazowe AND NOT (własne OR dziedziczone OR domenowe)`

Baza pochodzi z istniejącego BWS/loadera i autoryzacji manifestu. Jawna maska domeny nie może zostać usunięta przez OR manifestu. `proces_t.uprawnienia` jest lustrem wyniku. Obowiązkowe PZB, ochrona obiektów, własność i walidacja argumentów nadal działają niezależnie. Dodatkowy aktywny kontekst zlecenia może tylko dalej ograniczyć operację.

Loader inicjalizuje politykę przed runnable. Błąd przydziału kończy ładowanie; nigdy nie publikuje procesu bez polityki. Wszystkie wrappery, BWS 10 i BWS 101 przechodzą wspólny loader. Start przez PID 0 lub istniejącą zaufaną rolę Menedżera okien tworzy niezależną domenę. Zwykłe uruchomienie, również dziecka systemowego, dziedziczy domenę. Nie zastosowano ślepego AND baz dziecka i rodzica: obecna architektura pozwala autoryzowanemu manifestowi dziecka deklarować inne prawa bazowe. Nadal obowiązują dziedziczone jawne ograniczenia.

Domena pozostaje po śmierci rodzica, dopóki ma członków lub zabezpieczone referencje. PID jest zawsze łączony z generacją; ID domeny i tokeny nie zawijają się. Wyjście usuwa zakres zlecenia i członkostwo przez istniejący cleanup BWS. Wyczerpanie tabel/liczników powoduje odmowę. Rewizja zmienia się przy członkostwie i polityce; **epoka** zmienia się przy zmianie maski, także jej usunięciu, nie przy samym utworzeniu rodzeństwa. Model testuje również własne/odziedziczone maski; GUI nie ma publicznej mutacji własnej maski procesu.

## Delegowanie: zakres rzeczywistej gwarancji

Rozróżniamy bezpośrednią operację BWS, potomka domeny, obsługiwane zlecenie usługi i dobrowolne przekazanie danych między niezależnymi aplikacjami. Same metadane nadawcy nie nadają zastępcy uprawnień. Nie przekształcono dowolnego IPC lub SHM w system izolacji przepływu danych.

### Przekazania bez protokołu zakończenia

Argumenty do istniejącej obcej instancji oraz typowany schowek plikowy mogą pozostawić pracę w pamięci odbiorcy. Kernel rejestruje takie zaakceptowane przekazanie jako **rezerwację**, a nie token nadający prawa. Jest 32 wpisów. Przekazanie do następnej domeny przenosi również wcześniejsze zależności; przydział jest atomowo sprawdzany przed skutkiem. Zarezerwowany zakres blokuje zmianę odpowiedniej maski nadawcy wynikiem ZAJETY, dopóki nie skończy się **cała domena odbiorcy**. Śmierć tylko odbiorcy przy żyjących potomkach nie wystarcza. Źródłowa domena jest utrzymywana referencją, a cykle bez żywych odbiorców są sprzątane.

Już ograniczony nadawca nie może wysłać argumentu do obcej domeny. Przekazanie do uruchomionej infrastruktury PZB <=3 jest odrzucone; obecne uprzywilejowane aplikacje nie mają konsumentów takich argumentów plikowych. Sama aktywacja okna bez argumentu pozostaje dostępna. Schowek plikowy wiąże nadawcę z generacją, domeną i rewizją, ponownie sprawdza ograniczenia i dostępność całego bufora przed odbiorem. Cofnięcie i przywrócenie nie ożywia starej publikacji; trzeba opublikować ją ponownie. Odebrany wcześniej rezultat utrzymuje rezerwację.

To celowo konserwatywny kontrakt. Jeśli odbiorcą był pulpit, brak protokołu zakończenia może wymagać zakończenia sesji/systemu przed skuteczną zmianą. GUI nie deklaruje w takim przypadku aktywnego ograniczenia. Tekstowy/MIME schowek i ogólne IPC/SHM pozostają kanałami danych współpracujących aplikacji.

### Ograniczający zakres zlecenia BWS 114 v2

Dla pracownika Husarza w tej samej domenie dodano zakres, który nie nadaje żadnych praw ani nowej roli zaufanej. Tabela ma 16 wpisów, po jednym na proces. Odbiorca wybiera v2; kernel wiąże zakres z rzeczywistym nadawcą PID/generacja, domeną, epoką w chwili wysłania, odbiorcą PID/generacja, endpointem i niepowtarzanym tokenem. Nie przyjmuje tych pól z payloadu.

Odbiór jest dozwolony jako autoryzowane zlecenie tylko pomiędzy żywymi procesami PZB >=4 w tej samej domenie, z aktualną epoką i bez luźniejszych jawnych masek odbiorcy. Kolejka z jądra oznacza przesłania pochodzące z aktywnego zakresu; zagnieżdżone delegowanie jest jawnie nieobsługiwane. Jednoczesny drugi zakres odbiorcy jest odrzucany. Nie jest to ogólny token upoważniający zaufane serwisy PZB 0–3.

Każda późniejsza operacja zasobowa sprawdza żywotność pierwotnego nadawcy, generacje, domenę, aktualne ograniczenia i epokę. Zmiana i przywrócenie polityki unieważniają dawny zakres trwale. TTL zakresu od odbioru to 30000 ticków, obecnie 120 s. Nieaktualny/nieobsługiwany zakres odbiera cztery zarządzane kategorie operacji; GUI i cleanup pozostają dostępne. Nie można rozpoczynać zagnieżdżonego programu lub mutacji polityki z aktywnego zakresu. BWS 116 kończy tylko własny zakres o pasującym tokenie/generacji, również po utracie praw. Nowa praca wymaga nowego odbioru. Odbiorca nie uzyskuje prawa przekraczającego swoją bazę; dotychczasowe bazowe uprawnienia autoryzowanego manifestu pracownika nie są zmieniane ani nadawane przez IPC.

Husarz zachowuje dotychczasowe sprawdzanie nonce, typu, rozmiaru i SHM. Zakres kończy strażnik RAII na wszystkich ścieżkach. Odrzucone zlecenie zwraca aplikacji niepowodzenie zamiast zawieszać oczekiwanie. Kernelowe kontrole chronią również operacje po zmianie epoki już po odebraniu żądania. Inspekcja 103/113 pokazuje dodatkowo ograniczony wynik i flagę unieważnionego zlecenia.

### Inwentarz zastępców

| Ścieżka | Inicjator i punkt egzekwowania | Kontrakt |
|---|---|---|
| Start/skróty/popup pulpitu | sprzętowe wejście -> WM -> BWS 10 -> loader | Niezależny start operatora. WM nie posiada endpointu polecenia „uruchom” dla aplikacji. |
| BWS 10/101 zwykłej aplikacji | bieżący proces -> loader | Dziedziczenie domeny, jawne maski nieusuwalne manifestem. |
| Istniejąca instancja/argument | bieżący proces -> loader_przekaz_argument_uruchomionemu | Kontrola generacji/domeny; obca praca utrzymuje rezerwację. |
| Przeciąganie BWS 49/50 | rzeczywisty proces źródłowy -> BWS 50 | Przeniesienie wykonuje kernel z prawami źródła, sprawdza oba obiekty; zdarzenie WM tylko odświeża. |
| Schowek plikowy 52/53 | nadawca zweryfikowany przez kernel -> odbiorca | Ponowna kontrola plus rezerwacja pracy już przekazanej. |
| Tapety / Ekran, stałe endpointy BWS 69 | bieżący proces -> kernelowy handler | Jawne ograniczenia przed usługą; zmiana tapet wymaga braku maski zapisu/ustawień, odczyt stanu nie udaje zapisu. Test ekranu z maskami plikowymi jest odrzucany; APPLY/SAVE respektują zapis. |
| Instalator | bieżący proces, istniejący właściciel PID/CR3, tryb instalacji i SYSTEM_CONFIG | Chroniona infrastruktura, brak publicznego proxy zwykłej aplikacji; mechanizmy bez zmian. |
| OTA, BSF config, motyw | bieżący proces -> istniejący BWS usługi | Rzeczywiste komendy zmieniające stan respektują dodatkowy jawny zakaz ogólnego zapisu. Pierwotne uprawnienia usługi pozostają wymagane. |
| Husarz worker | kernelowe IPC 114 v2, SHM danych | Wspólna domena, epoka i ograniczający zakres; nonce nadal wymagany. |
| Dowolne niezależne IPC/SHM/MIME | aplikacje o własnych bazowych prawach | Dane i świadoma współpraca, bez obietnicy pełnej izolacji informacji. |

## Sieć i punkt skuteczności

PRAWOSIEC jest sprawdzane dla BWS 11 ping, 12/28 DNS, 13 HTTP do pliku, 29/30 HTTP(S), 31 diagnostyka TLS, 94/95 bufory 64-bit oraz 79–82 TCP. Publicznych listen/accept nie ma. BWS 83 pozwala właścicielowi zamknąć zasób po cofnięciu prawa.

Adapter domeny serializuje mutacje. Zajęta dzierżawa DNS/HTTP/HTTPS/TCP powoduje ZAJETY, bez sukcesu w tle. Dla każdej tożsamości w domenie cofnięcie sieci odłącza uchwyt TCP, sprawdza PID i generację, wykonuje protokołowy cleanup i zwalnia globalny zasób. Po możliwym oddaniu CPU ponownie waliduje rewizję/cel. Dopiero publikacja maski domeny i luster praw jest punktem skuteczności. Nieudany cleanup zwraca błąd, nie zatwierdza ograniczenia. W razie zmiany celu zamknięta już sesja może pozostać zamknięta, choć polityka nie została opublikowana.

Nie można cofnąć danych już wysłanych. FIN/ACK i inne działania protokołowego cleanup należą do jądra. Przywrócenie nie odtwarza uchwytu; licznik uchwytów nie zawija się. Inny właściciel/generacja nie jest zamykany. Nie dodano firewalla, filtrów IP lub domen. Pełne testy pozytywne wszystkich protokołów i każdego stanu timeout pozostają osobnym zakresem weryfikacji.

## Pliki i dokładna semantyka kontrolek

| Kontrolka ograniczenia | Rzeczywisty zakres |
|---|---|
| Dostęp do sieci | Przyszłe operacje sieciowe wskazane wyżej oraz unieważnienie TCP domeny po skutecznym zatwierdzeniu. |
| Odczyt plików | Ogólne odczyty, rozmiar, metadane, katalogi, fragmenty i obserwacja plików. Zachowane jawne wyjątki zasobów czcionek z PRAWO_GUI. Nie usuwa pamięci już odczytanej ani kanałów współpracy. |
| Ogólny zapis plików | Tworzenie, zapis, usuwanie, zmiana nazwy, katalog, przenoszenie, kopiowanie, fragmenty i plik pobrania. Osobne prawo własnych ustawień nadal może pozwalać na zapis do prywatnego katalogu. |
| Własne ustawienia aplikacji | Usuwa osobną, istniejącą ścieżkę prywatnego zapisu. Jeśli nadal jest ogólne prawo zapisu, może ono pozwalać na te same operacje. Aby odebrać obie ścieżki, zaznaczyć oba ograniczenia. |

BWS 2,3,5–8,44,46–48,49/50,55,59,72,98 oraz zapis HTTP 13 korzystają z bieżących predykatów. Nie ma publicznego trwałego deskryptora pliku wymagającego osobnego unieważnienia. Każda kolejna operacja ścieżkowa weryfikuje maskę i obiekt. Nie dodano ACL, osobnych praw tworzenia/usuwania, prefiksów autoryzujących katalog lub zmian formatu BSP2. Zachowano ochronę /system, /jadro, /programy, /gry, /aktualizacje, /sloty i obrazów, normalizację, poziomy obiektów oraz istniejące reguły prywatnych ustawień.

Przywrócenie usuwa tylko maskę domenową z obsługiwanego zakresu, nigdy bazę, PZB, maski własne/odziedziczone lub reguły obiektowe. Chronione domeny systemowe nie są celami publicznej mutacji. Zamknięcie Tarczy nie zmienia polityki. Zakończenie całej domeny lub restart usuwa ulotną politykę; przyszły niezależny start otrzyma dotychczasową bazę. Trwała tożsamość/polityka i bezpieczny zapis pozostają poza tym etapem.

## BWS i kompatybilność

| BWS | ABI i wynik |
|---|---|
| 103 | Dotychczasowe v2 bez zmiany rozmiarów; bit 11 daje inspekcję, nie kończenie procesów. |
| 112 | Wersja 1, bufor co najmniej 2064 B, kody 1 sukces/2 brak prawa/3 bufor/4 wersja. 64 wpisy, PID/generacja/PZB/BWS/kategoria/sekwencja i licznik nadpisań. |
| 113 v1 | Zachowane 1040 B i kody 1–4. |
| 113 v2 | Co najmniej 1312 B: nagłówek 32 B, 16 wpisów po 80 B. Dostępność zarządzania, pojemność/wolne domeny, obsługiwana maska, pola v1, rewizja, flagi: 1 zarządzalna, 2 rezerwacja delegacji, 4 unieważniony zakres, 8 aktywny zakres. Reszta zerowana. |
| 114 v1 | Zachowane 576 B: stary IPC 544 B + zweryfikowana tożsamość. Nie nadaje autorytetu. |
| 114 v2 | `(endpoint, bufor, >=616 B, 2)`: v1 + epoka nadania/bieżąca, domena odbiorcy, token zakresu, status i rezerwa. Wynik 1 oznacza odebraną wiadomość; **status 1** oznacza dozwolone zlecenie. 2 martwy nadawca, 3 stara epoka, 4 obca domena, 5 zagnieżdżenie, 6 nieobsługiwane. Odrzucona wiadomość nadal ma zakres blokujący zasoby do cleanup. Błąd copyout nie usuwa wiadomości i usuwa nowy zakres. |
| 115 | `(żądanie*, dokładnie 56 B, wersja=1, rezerwa=0)`. Struktura: 4 x u32 (wersja, operacja, PID, zero), 5 x u64 (generacja, domena, rewizja, maska, token). Operacje 1 przygotuj, 2 przygotuj domyślne, 3 zatwierdź, 4 anuluj. Przygotowanie zwraca token >=1024. |
| 116 | `(token, wersja=1, 0, 0)`, bez wskaźników. Wynik 1: zakończono własny zakres; 0: brak/dane niepoprawne. Nie mutuje domeny ani nie nadaje praw. |

115: 1 OK, 2 BRAK_UPRAWNIEN, 3 ZLY_BUFOR, 4 ZLA_WERSJA, 5 BRAK_CELU, 6 NIEAKTUALNE, 7 NIEOBSLUGIWANE, 8 CHRONIONY, 9 ZAJETY, 10 BLAD, 11 BRAK_INTERAKCJI, 12 ZLE_POTWIERDZENIE, 13 COFNIECIE_NIEUDANE. Szczegóły wiązania są w `pzb_polityka_api.h` i `pzb_operator.h`. Autoryzacja poprzedza user-copy, zakres pamięci sprawdzają istniejące interfejsy. Nie zmieniono ich implementacji. Numery starszych BWS i trwale błędny numer 99 zachowano; pierwszy wolny to 117.

## Dziennik i koszty

ABI 112 pozostaje bez zmian. Kategorie 1–16 oznaczają: sieć, inspekcja, pliki, zasób chroniony, jawne ograniczenie, delegacja, zmiana polityki, nieuprawnione zarządzanie, nieaktualna polityka, zasób zajęty, przywrócenie, niepoprawne żądanie, odrzucone potwierdzenie, nieudany cleanup, wewnętrzny błąd polityki, własność zasobu. Rejestruje się rzeczywistą gałąź odmowy, nie dowolny wynik 0. Nie wszystkie stare błędy PZB są instrumentowane; nie jest to pełny audyt wszystkich operacji OS.

Zmianę publiczną zapisuje PID/generacja operatora; adapter zapisuje też decyzję kernelową PID 0/BWS 0. ABI v1 nie zawiera celu zmiany, ścieżki, zasobu ani liczby powtórzeń. Nie należy ich rekonstruować z sąsiednich wpisów. Informacja o aktualnej polityce pochodzi z 113. Wybrano zachowanie prostego bufora zamiast niezgodnej agregacji: napastnik może wyprzeć historię, lecz nie wyłączyć odmów. Nie ma dysku, sieci, alokacji, formatowania ani sekretów w ścieżce loggera.

Pamięć statyczna: tabela domen/rezerwacji 3728 B, tabela zakresów 1160 B, bramka operatora 2056 B, dziennik 2072 B. Przyrost metadanych wiadomości IPC to 16 B na wiadomość, maksymalnie 8192 B dla 32 kolejek po 16 wpisów. Brak nowych nieograniczonych struktur. Rezerwacje mają ograniczone przejście po 32 wpisach/16 domenach poza gorącą ścieżką. Brak zakresu zlecenia oznacza szybki test bez zegara lub przeszukiwania domen. Aktywny zakres wykonuje ograniczone sprawdzenie tożsamości i maksymalnie 16 domen.

Kontrakt pozostaje jednoprocesorowy. Krótkie operacje tabel nie oddają CPU. Sieć może oddawać CPU; blokada mutacji/dzierżawa i ponowna walidacja po cleanup są obowiązkowe. Przyszłe SMP wymaga wspólnej synchronizacji tabel, epok, publikacji masek, kolejek i dziennika. Nie wdrożono SMP, nowego planisty ani zmian mechanizmów pamięci.

GUI pobiera 103/112/113 okresowo co około sekundę i po mutacji. Nie raportuje sukcesu przed potwierdzeniem jądra. Wybrany PID jest związany z generacją; błąd/wyjście usuwa wybór. Operacja jest ograniczona liczbą 16 procesów, ale odczyt 103 nadal mierzy pamięć przez istniejący mechanizm i może opóźniać pętlę GUI. Wyniki TCG w raporcie nie są latencją rzeczywistego sprzętu; benchmark loggera hostowego nie mierzy syscalla.
