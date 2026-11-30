# Bursztynowa Tarcza — architektura wdrożonej inspekcji

Stan etapu drugiego: jądro utrzymuje Domeny Ograniczeń PZB i prywatny adapter cofania praw. Publiczne zarządzanie i przywracanie praw są niedostępne do zatwierdzenia modelu operatora. Inspekcja pozostaje funkcją użytkową; egzekwowanie nowych ograniczeń sprawdzono w kontrolowanych konfiguracjach testowych. Nie jest to ukończona wersja 1.0 ani izolacja przepływu informacji. Poniżej opisano najpierw zachowany interfejs inspekcji, następnie rozszerzenie domen.

## Zaufanie i interfejsy

Jądro i loader są zaufane. Obraz Tarczy jest weryfikowany istniejącym mechanizmem SHA-256 aplikacji systemowych. Manifest dyskowy nie nadaje prawa inspekcji. To prawo, bit 11 istniejącej maski PZB, jest w PRAWA_ZNANE i PRAWA_UPRZYWILEJOWANE; parser manifestu nie rozpoznaje jego nazwy. Zwykłe dzieci mają usuwane prawa uprzywilejowane. Tabela uruchamiania nadaje Tarczy PZB 3, GUI, odczyt plików i inspekcję. Tarcza nie otrzymuje SYSTEM_CONFIG ani prawa zarządzania procesami. Istniejące procesy z pełną maską praw jądra pozostają zaufanymi administratorami; nie jest to model uwierzytelniania człowieka i nie dodano hasła administratora.

BWS 103 zachowuje ABI v2, rozmiary i dotychczasowe uprawnienia. Dodatkowo akceptuje prawo inspekcji z PZB <=3. Dla samego czytnika nie ustawia flagi możliwości kończenia procesu. Autoryzacja BWS 104 i starszego BWS 97 nie została rozszerzona.

BWS 10 dodatkowo dopuszcza wąską delegację z Ustawień do Tarczy: PZB <=3, SYSTEM_CONFIG, kernelowa ścieżka obrazu Ustawień i dokładna ścieżka Tarczy. Dla tej delegacji arg2 musi być zerem. Nie nadaje to ogólnego prawa uruchamiania. Obraz celu nadal wymaga wbudowanego SHA-256, prawa i poziom pochodzą z istniejącej tabeli. Żaden inny cel nie przechodzi tą ścieżką. Testy obejmują poziomy 0–255, brak prawa, innego wywołującego, inny cel i niekanoniczny alias.

BWS 112, BWS_TARCZA_ZDARZENIA:

- arg1: bufor zapisywalny w Ring 3, arg2: co najmniej 2064 bajty, arg3: wersja 1; arg4 niewykorzystywany.
- Wyniki: 1 sukces, 2 brak uprawnień, 3 błędny bufor, 4 błędna wersja.
- Autoryzacja przed odczytem argumentów bufora. Brak uprawnień rejestruje odmowę i nie ujawnia stanu dziennika.
- Kopia do użytkownika przez istniejący skopiuj_do_przestrzeni_uzytkownika. Nie używa mnożenia rozmiaru od użytkownika. Nie eksportuje struktur procesu, adresów ani wskaźników.
- Odpowiedź: uint32 wersja, liczba; uint64 nadpisane; 64 wpisy po 32 bajty. Nieaktywna część jest zerowana.
- Wpis: uint64 sekwencja i generacja; uint32 PID, PZB, numer BWS, kategoria (1 sieć, 2 inspekcja). Sekwencja jest monotoniczna, nie jest czasem kalendarzowym. Po UINT64_MAX zapis ustaje, decyzje nadal obowiązują.

Żaden publiczny interfejs nie mutuje polityki. Nie ma numeru BWS do zmiany praw ani poziomu PZB. Nie przeniesiono aplikacji do Ring 0. Nie zmieniono istniejących numerów, numer 99 pozostał trwale błędny. Rozszerzenia 113 i 114 opisano poniżej; pierwszy wolny numer to 115.

## Odmowy i zasoby

W dispatcherze przed istniejącymi handlerami rejestrowany jest brak PRAWO_SIEC dla 11, 12, 13, 28–31, 79–83, 94–95. Wynik pozostaje 0 jak w istniejących handlerach. Oryginalne kontrole właściciela, parametrów i praw nadal działają. Nowa kontrola nie jest firewall'em ani mechanizmem zarządzania prawem sieci. Nasłuchiwanie i accept nie istnieją w publicznym ABI.

Bufor ma 2072 bajty, odczytowy bufor odpowiedzi 2064 bajty w BSS. Odmowa zapisuje jeden wpis O(1), bez alokacji, formatowania, operacji dyskowej lub wywołania GUI. Nadpisanie zwiększa licznik. Zapis i odczyt opierają się na istniejącym, jednoprocesorowym, niewywłaszczanym wykonaniu BWS w Ring 0, jak inne statyczne bufory tego modułu. Rozbudowa do SMP wymaga synchronizacji. Nie stosować tego kontraktu do loggera z IRQ.

Dziennik nie zawiera ścieżek, adresów IP, treści użytkownika ani skrótów dokumentów. PID/generacja identyfikują sesję procesu, nie trwałą aplikację. Dziennik nie jest kompletnym zapisem wszystkich odmów PZB. Etap drugi dodaje wybrane rzeczywiste odmowy plikowe i delegowania; pokrycie nadal nie obejmuje wszystkich ścieżek, w tym wszystkich błędów własności gniazda. Jest lokalny i ulotny.

## Interfejs i żywotność

BursztynUI: Okno, Karty, TabelaWirtualna, WidokPrzewijany, Etykieta i Przycisk. Model procesów jest współdzielony z Menedżerem zadań, zachowuje wybór po PID/generacji i usuwa go po ponownym wykorzystaniu PID. Nazwy/ścieżki są wyłącznie opisami. Rodzic, deklaracja manifestu i historyczna domyślna maska pozostają niedostępne. Bazowe i efektywne prawa oraz maski domeny pochodzą z BWS 113. Pamięć jest pokazywana wyłącznie przy fladze pomiaru z jądra.

Odświeżanie co 250 ticków (~1 s), trzy odczyty BWS (103, 112, 113), bez nowych alokacji w samym pobieraniu danych. Dwa dodatkowe BWS 60 mierzą czas odświeżenia modelu; pomiar nie obejmuje renderowania. BWS 103 nadal może mierzyć tablice pamięci istniejącą funkcją; koszt tej operacji nie został zoptymalizowany ani wyeliminowany. Zadanie działa w pętli GUI, więc nie ma osobnego wątku; pomiar opóźnień na docelowym sprzęcie pozostaje wymagany. Błąd odczytu usuwa widoczne dane zamiast przedstawiać je jako aktualne. Brak danych nie jest statystyką zerowej liczby incydentów.

Filtry dziennika wybierają kategorię oraz zaznaczoną parę PID/generacja. Zmiana kategorii nie wpływa na zapis. Zamknięcie Tarczy nie wpływa na egzekwowanie praw ani dziennik jądra.

## Niezmienniki i ograniczenia dowodu

1. Inspekcja nie daje prawa zakończenia procesu ani zmiany polityki.
2. Brak prawa odczytu dziennika powoduje odmowę przed kopiowaniem odpowiedzi.
3. Przepełnienie bufora nie zmienia decyzji odmowy.
4. Zdarzenie zachowuje generację; filtr nie przypisuje starego zdarzenia nowemu procesowi.
5. Maska praw procesu nie obchodzi obowiązkowych reguł PZB ani ochrony obiektów.
6. Nie zapisuje się trwałych przypisań na podstawie samej nazwy/ścieżki.

Testy hostowe nie stanowią dowodu bezpieczeństwa całego OS. Macierz wykonanych weryfikacji znajduje się w raporcie. W szczególności pełne zarządzanie prawami i wymagania akceptacji 1.0 pozostają niespełnione.


## Domeny Ograniczeń PZB

`pzb_domeny.h/.cpp` dodają 16 slotów polityki oraz 16 domen, łącznie 1032 B. `proces_t`, scheduler, generacje schedulera i mechanizmy pamięci pozostają bez zmian. Slot wiąże PID z generacją, identyfikatorem domeny, bazową maską, ograniczeniami własnymi i odziedziczonymi ograniczeniami procesu. Domena zawiera niepowtarzany 64-bitowy identyfikator, maskę oraz liczbę członków. Wyzerowanie ostatniego członka zwalnia wpis. Identyfikator nie zawija się: wyczerpanie licznika powoduje odmowę utworzenia domeny.

Efektywne = bazowe AND NOT (własne OR dziedziczone OR domenowe). Bazowe pochodzą z dotychczasowej decyzji BWS/loadera, nie z nowego modelu uprawnień. `proces_t.uprawnienia` jest lustrem efektywnej maski, dzięki czemu istniejące predykaty PZB i serwisy nadal korzystają z jednego źródła decyzji. Obowiązkowe PZB, własność i ochrona obiektów nadal działają niezależnie. Nowa domena nie nadaje żadnego prawa.

Obsługiwane maski: PRAWO_SIEC, PRAWO_PLIKI_CZYTAJ, PRAWO_PLIKI_ZAPISZ, PRAWO_USTAWIENIA_APLIKACJI. Samo odjęcie ogólnego zapisu nie usuwa osobnego prawa własnych ustawień. Odczyt nie obejmuje wyjątków dla zasobów czcionek GUI i nie usuwa danych już dostarczonych aplikacji. Nie dodano ACL ścieżek ani nowego formatu BSP2.

Loader rejestruje politykę po rezerwacji generacji, przed budową i publikacją gotowego procesu. Nie zmienia kodu budowania przestrzeni adresowej. Błędy ładowania zwalniają politykę; istniejący cleanup BWS usuwa członkostwo przy wyjściu. Przy ponownej rezerwacji slotu usuwany jest wyłącznie jego stary wpis. Żyjący potomkowie utrzymują własne członkostwa i maskę domeny.

Zwykłe uruchomienia BWS 10 oraz okna podrzędne BWS 101 przechodzą wspólny loader i dziedziczą domenę aktualnego procesu. Dotyczy to również podwyższonych aplikacji z istniejącej tabeli systemowej: zachowują własne prawa bazowe i PZB, ale nie otrzymują wyjątku od jawnych ograniczeń domeny. Nie zastosowano ślepego AND z prawami rodzica. Dziecko może legalnie mieć prawo bazowe, którego rodzic nigdy nie miał; jawna maska domeny nadal je odcina.

Bezpośredni start przez kernel PID 0 tworzy nową domenę. Zweryfikowana przez istniejący rozruch rola Menedżera okien (PZB <=2, SYSTEM_CONFIG, URUCHOM_PROGRAM i ścieżka obrazu roli) tworzy osobne domeny aplikacji. Nie ma publicznego tworzenia/zmiany członkostwa. Ten punkt nie rozstrzyga jeszcze pochodzenia wszystkich akcji delegowanych przez pulpit, popupy i przeciąganie. Pełna gwarancja przenoszenia kontekstu przez takie akcje pozostaje niezweryfikowana i blokuje publiczne zarządzanie.

Przekazanie argumentu do istniejącej instancji nie scala domen. Ograniczony inicjator może przekazać argument tylko w tej samej domenie; przekazanie do niezależnej domeny jest odrzucane przed zmianą argumentu. Brak ograniczeń zachowuje dotychczasowe zachowanie. Domyślne przywrócenie wewnętrznego modelu oznacza wyzerowanie maski domeny, nigdy nadanie praw poza bazą ani usunięcie maski dziedziczonej procesu. Modelowe maski własne są testowane, lecz nie mają publicznego interfejsu ustawiania.

## Autoryzacja operatora pozostaje otwarta

Bit 11 nadal oznacza wyłącznie inspekcję. Nie dodano bitu zarządzania ani publicznego syscalla mutacji. BWS 113 zwraca `zarzadzanie_dostepne=0`. Prywatne `PzbDomeny::zastosuj` może wywołać tylko kod jądra; testy używają osobno linkowanego fixture, nie produkcyjnego backdoora. W produkcyjnym obrazie nie ma symboli `__wrap_*`.

W analizowanym kodzie nie znaleziono autorytatywnej, uwierzytelnionej sesji administratora. SHA-256 ustala tożsamość obrazu, nie człowieka. Do właściciela skierowano pytanie o model lokalnego operatora; brak odpowiedzi nie jest zgodą.

Wariant A: właściciel zatwierdza lokalny model zaufanej aplikacji. Osobny bit zarządzania, np. wolny bit 12, otrzymałaby wyłącznie zweryfikowana Tarcza, z kernelową kontrolą PID/generacji i potwierdzaniem rozszerzenia dostępu w GUI. Każdy człowiek mogący obsługiwać tę lokalną sesję byłby operatorem; to nie jest uwierzytelnienie administratora.

Wariant B: pozostawić inspekcję do czasu osobnego projektu autorytatywnych sesji. Wariant C: ograniczone, krótkotrwałe upoważnienia po potwierdzeniu przez zaufany pulpit, związane z celem i zmianą; nadal wymaga świadomej decyzji o zaufaniu do lokalnego operatora. Żadnego z tych wariantów nie włączono bez zgody.

Jedynym procesem z wszystkimi PRAWA_ZNANE w analizowanych inicjalizacjach jest PID 0. Menedżer okien ma maskę jawną, bez bitu 11. Bity zarządzania nie zostały automatycznie nadane żadnej aplikacji. Nie dodano kont, haseł ani globalnych alternatyw kompilatora.

## Revokacja i operacje oczekujące

Prywatny adapter odmawia zmiany, gdy `siec_operacja_trwa()`. HTTP/TLS/DNS mogą jawnie oddawać CPU; żądanie zmiany nie jest wtedy sukcesem ani odroczoną obietnicą. Należy ponowić je po zakończeniu bieżącej operacji. To ograniczenie dotyczy obecnego wewnętrznego adaptera, nie niedostępnego jeszcze GUI zarządzania.

Dla aktywnego gniazda dodano generację procesu właściciela, niezależną od generacji uchwytu. Cofnięcie sprawdza PID i generację, przejmuje istniejącą dzierżawę sieciową, odłącza uchwyt przed protokołowym close i zwalnia sesję TCP. Cleanup nie wymaga prawa sieci. Inna generacja lub inny właściciel nie jest zamykany. BWS 83 pozwala właścicielowi zamknąć zasób bez PRAWO_SIEC. Po cleanup adapter ponownie sprawdza cel i publikuje maski członków; to jest punkt skuteczności. Jeśli cel zniknie podczas oczekiwania, zmiana nie jest publikowana; zamknięta sesja pozostaje zamknięta.

Nie można cofnąć danych wcześniej wysłanych lub zakolejkowanych do transmisji. FIN/ACK i inne czynności protokołowego cleanup są działaniem jądra. Test QEMU z lokalnym serwerem potwierdził dane przed cofnięciem, odmowę wysyłania po nim i odzyskanie globalnego zasobu przez inny proces. Nie pokryto wszystkich stanów oczekiwania DNS/HTTP/HTTPS na rzeczywistym połączeniu.

Publiczne BWS plikowe są operacjami ścieżkowymi, bez eksportowanych trwałych deskryptorów plików. Kolejna operacja sprawdza nowe lustro praw. Bufor już odczytany przez aplikację nie znika. Istniejące obserwatory plików ponownie sprawdzają prawo odczytu przed powiadomieniem. SHM i schowek pozostają mechanizmami współpracy, nie są blokowane globalnie.

## IPC, mediacja i granice przepływu informacji

Stary BWS 70 zachowuje dokładnie 544 B. Nowy BWS 114: `(endpoint, bufor, rozmiar>=576, wersja=1)` zwraca starą wiadomość oraz generację nadawcy, domenę, bieżącą maskę i flagę aktualności. Metadane zapisuje kernel przy wysyłaniu. Przy odbiorze martwy nadawca lub ponownie użyty PID daje nieaktualny kontekst i prawa 0. Przy żyjącym nadawcy odczytywane są bieżące ograniczenia, nie przesłana przez użytkownika maska. Nie wykorzystuje się wskaźników z payloadu jako tożsamości. Sprawdzany jest rozmiar wiadomości i dostępność całego bufora.

Te metadane nie są tokenem delegacji. Nie nadają odbiorcy prawa do działania za nadawcę i nie przenoszą automatycznie pierwotnego inicjatora przez zagnieżdżone przesłania. Wiadomości ogólne nie utrzymują domeny przy życiu, bo nie stanowią autoryzowanych operacji zasobowych; martwy kontekst jest jawnie nieaktualny. Dane nadal mogą zostać doręczone jako dane. Stary BWS 70 nie otrzymuje automatycznie ochrony aplikacyjnego protokołu, który traktuje PID jako autorytet.

Współpracująca niezależna aplikacja nadal może świadomie przesłać plik lub dane przez IPC/SHM/schowek. To nie jest izolacja przepływu informacji. Nie dowiedziono, że każdy rozważany proxy jest osiągalną podatnością: Husarz worker sprawdza nonce, a nowe uruchomienia jego procesu dziedziczą domenę. Nie modyfikowano Husarza w celu dopasowania kompilatora.

Mediowane operacje z pewnym inicjatorem: wspólny loader i przekazywanie argumentów oraz synchroniczny kernelowy endpoint Tapet, który już otrzymuje rzeczywisty proces wywołujący. Dla Tapet jawne ograniczenie odczytu blokuje dostęp; jawne ograniczenie ogólnego/prywatnego zapisu blokuje operacje zmieniające tapetę i utrwalające wybór. Sam odczyt stanu nie jest blokowany maską zapisu. Brak jawnych masek zachowuje dotychczasową semantykę. Testuje się rzeczywistą bramkę IPC z mockiem wykonawcy grafiki.

Pozostałe protokoły usług, popupy/pulpit, nested delegation oraz pełna mediacja dowolnych serwerów są PARTIAL/BLOCKED. Konkretny kierunek dalszy: jawnie oznaczone endpointy usług z ograniczonym zbiorem operacji, niepodrabialne konteksty PID/generacja/domena/rewizja, ponowna walidacja przy dequeue i wykonaniu oraz ograniczone referencje dla autoryzowanych operacji. Taki kontrakt wymaga migracji wskazanych usług i decyzji właściciela; nie zaimplementowano go jako ukrytej globalnej blokady IPC.

## Inspekcja polityki i log

BWS 113: `(bufor, rozmiar>=1040, wersja=1)` wymaga bitu inspekcji i PZB <=3, stosuje kody 1–4 jak BWS 112. Nagłówek 16 B: wersja, liczba, dostępność zarządzania, rezerwa. Do 16 rekordów po 64 B: PID, liczba członków, generacja, domena, bazowe, własne, dziedziczone, domenowe, efektywne. Wszystko jest zerowane przed kopiowaniem. Deklaracja manifestu nie jest eksportowana ani utożsamiana z bazą. Nie ma surowych struktur lub adresów.

BWS 112 nadal ma 2064 B i wersję 1. Kategorie 1 sieć i 2 inspekcja zachowano, dodano 3 pliki, 4 zasób chroniony PZB, 5 jawne ograniczenie, 6 odrzucone delegowanie, 7 wewnętrzna zmiana polityki. Nie ma nowych pól ani reinterpretacji. Wewnętrzne zmiany zapisuje kernel jako PID 0, generacja 0, BWS 0; nie udaje się uwierzytelnionego operatora ani pełnych danych celu.

Wybrane odmowy są rejestrowane w gałęziach rzeczywiście odmawiających uprawnień; nie wyciąga się ich z dowolnego wyniku 0. Pokrycie plikowe i usługowe nadal jest częściowe. Bufor pozostaje 64-elementowy, z licznikiem nadpisań i monotoniczną sekwencją. Nie wdrożono agregacji ani liczników powtórzeń: napastnik może wyprzeć historię, lecz nie wyłączyć kontroli. W przyszłości agregacja wymaga wersjonowanego formatu z liczbą wystąpień i zakresem sekwencji.

Odczyty i zapisy samej tabeli/bufora nie oddają CPU. Cleanup TCP może oddawać CPU, lecz utrzymuje dzierżawę; po nim cel jest ponownie walidowany. Ten kontrakt dotyczy jednego CPU. SMP wymaga przyszłej synchronizacji tabeli, maskowania procesów i kolejki; nie implementowano SMP.
