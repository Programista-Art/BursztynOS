# Bursztynowa Tarcza — etap 4: utwardzenie, życie delegacji i audyt

1 grudnia 2026. **Etap: PARTIAL — wdrożone utwardzenie runtime i audyt v2, z zachowaną konserwatywną blokadą części operacji legacy. Tarcza 1.0: PARTIAL. Produkcja: BLOCKED.** Raport nie stwierdza braku podatności OS. [Etap 3](raport.md) pozostaje zapisem historycznym; [projekt trwałych polityk](polityki-trwale-projekt.md) nie jest ich implementacją.

## Zweryfikowany punkt wyjścia

Rzeczywista gałąź: `feature/tarcza`. HEAD: `6879a9c7f4f27813b13fb2e44dfc71383387672d`. Zastano niezacommitowane i nieśledzone źródła etapu 3 oraz dowody pipeline’u. [Baseline](dowody/etap4/baseline.json) zawiera status i SHA-256 3323 plików, a [początkowa różnica](dowody/etap4/baseline.diff) umożliwia odtworzenie zmian śledzonych. Nie tworzono gałęzi, repozytorium, klonu ani worktree; bez przełączania gałęzi, reset, stash, clean, merge, cherry-pick, commit i push. Nie usuwano zmian użytkownika.

Przed implementacją wykonano `make check-tools`, `make -j4 all`, `make -j4 iso-dev`, dziewięć celów hostowych Tarczy/PZB z sanitizerami i trzy zestawy mutacji. Wszystkie zakończyły się kodem 0. Bazowy zwykły scenariusz QEMU potwierdził pulpit, start Tarczy z menu i Ustawień, zmianę rozmiaru oraz ponowne otwarcie. [Wyniki i polecenia](dowody/etap4/baseline-results.json), [bazowe GUI](dowody/etap4/baseline-gui.txt). Bazowy audyt deweloperskiego ISO zachował sześć znalezisk GRUB; nie był to produkcyjny PASS. Do odtworzenia źródeł bazowych służą HEAD, zapisany diff i [archiwum 14 pierwotnie nieśledzonych źródeł](dowody/etap4/baseline-niesledzone-zrodla.tar.xz). Archiwum uzupełniono po implementacji wyłącznie bajtami o sumach zgodnych z początkowym baseline; [weryfikacja](dowody/etap4/baseline-archiwum.json). Nie odtwarzano ich w roboczej gałęzi.

Nazwy plików podane w zleceniu bez podkreśleń odpowiadają istniejącym `pzb_operator.h`, `pzb_delegacja.{h,cpp}`, `pzb_domeny.{h,cpp}`, `pzb_polityka_api.h`, `bws_nowoczesne.cpp`. Przegląd objął ich rzeczywiste wersje, handler 115, integrację loadera, schowka, IPC/TCP, routera grafiki oraz pracownika Husarza. Nie zastąpiono domen PZB innym podsystemem.

## Niezależny przegląd i odkryte problemy

| Ustalenie | Klasyfikacja i działanie |
|---|---|
| 116 usuwał cały sidecar, więc odbiorca po zakończeniu starego zakresu odzyskiwał prawa bazowe bez nowego 114 v2. | Rzeczywista luka w gwarancji lifecycle. Wprowadzono stan oczekiwania do końca generacji: 116 zużywa token, ale sam nie odblokowuje zasobów. Nowy poprawny kontekst jest wymagany; samonadanie i legacy receive nie wystarczają. |
| Token sprawdzał bieżący fokus, ale nie ciągłość fokusu między przygotowaniem a potwierdzeniem. | Utwardzono wiązaniem z epoką routera; odejście i powrót nie przywracają tokenu. Host i QEMU sprawdzają tę ścieżkę. |
| Znak klawiatury był dowodem interakcji bez odróżniania auto-repeat. | Dowodem jest pierwszy fizyczny make, z globalną bitmapą przytrzymanych klawiszy w routerze. Powtórzenie i zdarzenie tekstowe nie zasilają bramki; mysz wymaga sprzętowego UP. Nie zmieniono ABI zdarzenia 40 B. |
| Niepoprawny indeks schowka mógł stworzyć rezerwację przed odrzuceniem odczytu. | Walidacja indeksu poprzedza rejestrację. Test rzeczywistego BWS/PSF sprawdza brak skutku. |
| Odczyt ścieżki tylko w celu włączenia „Wklej” mógł przypiąć domenę do długowiecznego pulpitu/Eksploratora. | BWS 53 arg4=1 udostępnia wyłącznie stan, generację i liczbę elementów, bez ścieżek i rezerwacji. Menu używa tego trybu; rzeczywiste wklejanie nadal pobiera dane z rezerwacją. |
| Martwe domeny źródłowe były trzymane referencjami żyjącego odbiorcy. | Gdy źródło nie ma żadnego członka, usuwa się jego rezerwacje i domenę. Nie ma procesu, któremu można jeszcze zmieniać politykę; identyfikator nie zostanie ponownie użyty. Nie zwalnia to rezerwacji żywych źródeł. |
| Cleanup TCP może oddawać CPU przed publikacją maski. | Dodano przejściową blokadę zasobów domeny, członkostwa, kolejnej mutacji, nowego zakresu 114 v2 i rejestracji delegacji. Po cleanup ponownie sprawdza się cel, stan, generację, rewizję i autoryzację operatora. |
| Epoka mogła być wyczerpana, mimo że rewizja jeszcze nie była, co pozwalało rozpocząć niepotrzebny cleanup. | Oba limity sprawdzane przed cleanup. Test wymusza UINT64_MAX bez krążenia liczników. |
| Ogólny podpis release nie wiąże podpisanego obrazu z produktem Tarcza. | Sidecar zarządzania wymaga dokładnego wbudowanego SHA-256 dla roli Tarczy, nad tym samym wczytanym buforem. Podpis innego programu pod tą ścieżką nie wystarczy do bitu 12. |
| Globalny „ostatni BWS” może zostać nadpisany podczas oddania CPU. | Zdarzenia handlera polityki mają jawny identyfikator 115; test zmienia globalną wartość w kontrolowanym cleanup i sprawdza poprawną atrybucję. |
| Dziennik 64 wpisów nie miał celu i agregacji. | Rozszerzenie istniejącego loggera i BWS 112 o v2, opisane poniżej. Zachowano v1 i jego test miliona surowych zdarzeń. |

Dodatkowy limit przeglądu: istniejące transportowe uchwyty endpointów IPC i SHM korzystają z generacji 32-bitowych z pominięciem zera; nie jest to dowód globalnej niereużywalności wszystkich uchwytów OS po 2^32 cyklach. Autoryzacja 114 v2 nie opiera się wyłącznie na takim uchwycie: ponownie sprawdza PID/generację nadawcy, domenę, epokę oraz osobny 64-bitowy token zakresu. TCP ma odrębną bramkę odrzucenia przy UINT32_MAX. Ten etap nie zmienia całego alokatora IPC/SHM ani nie deklaruje pełnej izolacji danych; globalne wyczerpanie transportowych numerów pozostaje ograniczeniem do odrębnego utwardzenia.

To nie jest wykaz wszystkich możliwych błędów OS. Dla niektórych ścieżek etap 3 miał bezpieczny wynik końcowy, ale niewystarczający opis skutków ubocznych lub zbyt słabe testy. Nie zalicza się tego automatycznie jako wykazanego podniesienia uprawnień.

## Operator i granice interfejsu graficznego

Bit 12 nadal wymaga oddzielnego prawa, PZB 3, aktualnej generacji, chronionej domeny oraz sidecara loadera. Bit 11 pozostaje inspekcją. Maski bazowej, PZB i ochrony infrastruktury nie można zmienić przez 115. **Tożsamość obrazu nie uwierzytelnia człowieka.** Nie dodano haseł, kont ani eksportu wymagającego nowych praw plikowych.

Przygotowanie zużywa świeżą interakcję. Potwierdzenie wymaga innej, późniejszej interakcji sprzętowej, utworzonej po przygotowaniu, w tej samej epoce fokusu. Token wiąże PID/generację operatora, PID/generację celu, domenę, rewizję i dokładną maskę. Bramka zużywa token także przy odrzuconym potwierdzeniu. Stare zdarzenie z kolejki, powtórzenie klawisza, IPC i ponownie użyty PID nie dostarczają świeżego potwierdzenia. Ważność wejścia: do 1250 ticków, tokenu: 7500 ticków; przy 250 Hz odpowiednio 5 i 30 s. Dodatkowo sprawdza się czas utworzenia sprzętowego zdarzenia. Wyczerpanie tokenów/epok zamyka ścieżkę, nie zawija tożsamości. Testy wymuszają wyczerpanie epoki/rewizji domeny; nie wykonano 2^64 rzeczywistych interakcji. Pozostałe limity liczników zweryfikowano przeglądem gałęzi odrzucenia.

Przejrzano BWS 33/34/39/40/43/56 i router: zwykły program może tworzyć własne okno, zmienić jego położenie, tytuł i odtworzyć wizualnie cudze kontrolki. Utworzenie/aktywacja okna może odebrać fokus — to jest też możliwość zakłócenia dostępności. Capture wymaga własnego aktywnego okna; interaktywny popup wymaga fokusu, popup bez wejścia i powierzchnie systemowe są dodatkowo chronione. Nie znaleziono publicznego BWS pozwalającego zwykłej aplikacji wstawić sprzętowe potwierdzenie do kolejki Tarczy. Nie dowodzi to odporności całej grafiki na dowolny błąd lub podszycie wizualne.

Nie ma w tym etapie niezależnego sprzętowego secure-attention ani zarezerwowanego, kryptograficznie potwierdzanego obrazu dialogu. Złośliwy program może próbować oszukać człowieka podobnym wyglądem lub wywoływać przełączenia fokusu. Fałszywa kontrolka w innym procesie nie ma bitu 12/sidecara, a utrata fokusu unieważnia stary token, lecz **pełna odporność na socjotechnikę i dowolne nakładanie obrazu pozostaje nieudowodniona**. Utrzymano zatwierdzony lokalny model operatora. Gwarancja dotyczy dokładnego żądania przygotowanego przez zaufany kod, nie zdolności rozpoznawania intencji człowieka.

Dokładny digest ma świadome ograniczenie aktualizacji: osobno podpisany, zmieniony obraz Tarczy może zachować inspekcję, ale nie otrzymuje zarządzania tylko z ogólnego podpisu release. Nowy obraz zarządzający wymaga aktualizacji przypisania w jądrze; przyszłe aktualizacje po podpisanej tożsamości produktu wymagają osobnego projektu.

## Życie rezerwacji i dostępność

[Powtarzalna reprodukcja](dowody/etap4/reprodukcja-rezerwacji.txt) używa dokładnego modelu etapu 3 odtworzonego z HEAD i zapisanego diff, z weryfikacją SHA-256 baseline. Żywy odbiorca i kolejne niezależne generacje źródła: etap 3 zatrzymuje się po 15 generacjach, bez wolnej domeny; etap 4 wykonuje 1000 i zachowuje 15 wolnych domen. To **pomiar modelu hostowego**, nie scenariusz zaniku procesów na sprzęcie. Tworzenie niezależnych domen podlega regułom zaufanego pulpitu; zwykły potomek nie może sam dowolnie odłączyć się od domeny rodzica.

Zwykła aplikacja bez aktywnych ograniczeń może zaakceptowanym przekazaniem argumentu do istniejącej obcej instancji przypiąć własną żywą domenę. Powtarzanie do tej samej domeny scala zakres zamiast dodawać wpisy; tabela nadal ma 32 wpisy, sprawdzenie pojemności poprzedza publikację. Dalsze przekazania przenoszą zależności, potomkowie odbiorcy utrzymują ją po śmierci samego odbiorcy, cykle bez żywych domen są sprzątane. Testy obejmują generacje, nasycenie i brak częściowej publikacji po braku miejsca. Dawne oczekiwanie retencji martwego źródła zastąpiono silnym sprawdzeniem zwolnienia domeny/rezerwacji oraz 1000 cykli; zachowano asercje retencji żywego źródła, potomków i limitu 32 wpisów.

Dla żywego źródła, które przekazało dane legacy, powrót ZAJETY aż do końca całej domeny odbiorcy nadal jest **ograniczeniem dostępności**. Nie jest to udane cofnięcie, za którym ukryto dostęp do zasobu. Kernel nie zgłasza sukcesu polityki. Nie wycofuje się rezerwacji na podstawie upływu czasu, wyczyszczenia schowka, śmierci jednego z kilku odbiorców ani deklaracji zwykłego programu „skończyłem”. Dane mogą nadal istnieć w pamięci, u potomka lub dalszego odbiorcy.

BWS 116 kończy wyłącznie własny zakres IPC zlecenia dla bieżącej generacji. Po pierwszym odbiorze v2 proces pozostaje w trybie zleceń do końca generacji: completion zachowuje sidecar oczekiwania z tokenem 0, więc operacje sieci i plików są nadal odrzucane do nowego ważnego odbioru 114 v2. Próba wystawienia zlecenia samemu sobie ma status NIEOBSLUGIWANY. Odbiór 70/114 v1 nie usuwa tego stanu. Uruchamianie potomka/okna informacyjnego i zarządzanie 115 są w trybie zleceń zablokowane także między zakresami. Cleanup generacji usuwa stan; nowy proces nie dziedziczy starego sidecara.

To nie jest dowód zapomnienia danych: nowy, poprawny nadawca z tej samej domeny może przesłać nowe zlecenie o podobnej treści, a świadomie współpracujące procesy mogą przekazać już odczytane dane. Nie obiecuje się kompletnej izolacji przepływu informacji. Wymusza się ważność zakresu i przejście przez nowe autorytatywne metadane IPC, zamiast polegać wyłącznie na poprawnym RAII odbiorcy. Numer rezerwacji legacy, obcy token i stary zakończony token nie zwalniają rezerwacji. Tarcza pokazuje wskazaną przez jądro domenę blokującą, liczbę jej członków i zakres; informuje o potrzebie decyzji operatora. Jest to **jeden z możliwych blokerów**, nie pełny graf wszystkich zależności. Nie kończy automatycznie odbiorcy. Same metadane menu już nie tworzą tej zależności.

Nie zmigrowano pulpitu/Notatnika/Eksploratora do pozornego protokołu completion. Obecne 114 v2/116 dotyczą ograniczającego kontekstu PZB >=4 **w tej samej domenie**. PZB 0–3, obca domena i zagnieżdżona delegacja są odrzucane jako autoryzowane zlecenie. Te interfejsy nie są gotowym, ogólnym mechanizmem cross-domain. Husarz już używa ich we własnej domenie z RAII. Migracja odrębnej zaufanej usługi wymaga zweryfikowanej tożsamości usługi, protokołu bez zachowanych kopii pracy i kontroli każdej operacji pod odwoływalnym kontekstem. Bez takiego dowodu completion legacy pozostaje BLOCKED. Nie wprowadzono globalnego zakazu IPC/SHM ani pełnej izolacji przepływu informacji.

## Semantyka 115 i cofania zasobów

Publikacja maski następuje po cleanup. Przejściowa blokada domeny nie pozwala rozpocząć nowych operacji zasobowych pod starymi prawami podczas oddania CPU. Tworzenie potomka i rejestracja dalszego przekazania w tej domenie są wtedy odrzucane. Zwykłe IPC innych domen działa dalej. Śmierć członka jest dozwolona, zmienia rewizję i unieważnia końcową decyzję. Strażnik czyści blokadę także przy błędzie; identyfikatory domen nie są ponownie używane, więc nie odblokuje innej domeny po ponownym użyciu slotu.

Po cleanup sprawdza się generację i stan celu, rewizję domeny oraz prawo/tożsamość/generację operatora, fokus, epokę fokusu i termin tokenu. Obie kontrole limitu rewizji/epoki poprzedzają nieodwracalną część. Potem następuje krótka publikacja bez oddania CPU i aktualizacja efektywnych masek członków; przejściowa blokada nie zostaje omyłkowo utrwalona jako odebrane prawa bazowe.

| Wynik | Obserwowalny skutek |
|---|---|
| OK | Kernel potwierdził maskę całej domeny. Wszystkie cztery kategorie działają zgodnie ze stanem i dotychczasowymi wyjątkami PZB. |
| Anulowanie | Token znika, brak mutacji i cleanup. GUI ponownie pobiera autorytatywny stan. |
| ZAJETY przed cleanup | Zachowana rezerwacja lub zajęta operacja; nie ogłasza się ograniczenia. |
| Stary cel/rewizja przed cleanup | Brak publikacji i brak cleanup wywołanego przez to żądanie. |
| COFNIECIE_NIEUDANE (13) | Polityka bez zmian; część połączeń TCP mogła już zostać zamknięta. |
| NIEAKTUALNE_PO_COFNIECIU (14) | Cel/generacja/stan/członkostwo zmieniły się podczas cleanup; polityka nie zatwierdzona, TCP mogły zostać zamknięte. |
| AUTORYZACJA_PO_COFNIECIU (15) | Ponowna autoryzacja, fokus lub TTL nie przeszły; polityka bez publikacji, możliwy częściowy skutek cleanup. |
| Przywrócenie | Usuwa wyłącznie obsługiwaną maskę domenową. Nie odtwarza starego uchwytu TCP ani epoki starego zlecenia. Nowe operacje wymagają nowych uchwytów/kontekstów. |

**Cała operacja nie jest transakcją atomową zasobów i polityki.** Zamknięcia TCP przed ostatnią decyzją nie można cofnąć. Możliwa jest bezpieczna częściowa utrata połączenia przy nieudanej mutacji. Komunikaty jądra i GUI mówią o tym wprost; brak optymistycznego sukcesu. Oryginalny pułap, maski własne/dziedziczone, obowiązkowa ochrona plików i infrastruktury pozostają wiążące.

## Dziennik v2 i zgodność ABI

BWS 112 v1: bez zmiany rozmiarów 32 B/wpis, 2064 B/migawka, 64 surowe wpisy, ta sama autoryzacja inspekcji i kody wyników. Każda rzeczywista rejestracja nadal przesuwa v1; agregacja v2 nie zmienia jego kontraktu. V1 nie został zastąpiony drugim serwisem.

BWS 112 arg3=2: `ZdarzenieV2` **128 B**, `MigawkaV2` **65584 B**, 512 rekordów. `Dziennik` z v1 i indeksami ma **71736 B**. Same rekordy dla 1024 zajęłyby 128 KiB zamiast 64 KiB, z dodatkowym kosztem migawki i indeksów. Wybrano 512 wobec zaledwie 16 slotów procesów oraz zmierzonego kosztu pełnego odczytu. Bufory odpowiedzi są statyczne, nie na stosie jądra. Pozostałe zmierzone sidecary: domeny/rezerwacje 3856 B, konteksty 1160 B, operator 2184 B, router 112 B; [rozmiary](dowody/etap4/rozmiary.json). Brak alokacji, formatowania, operacji plikowych i transmisji w ścieżce loggera.

V2 zawiera pierwszą i ostatnią sekwencję, pierwszy/ostatni czas monotoniczny, jednostkę ns lub tick, inicjatora PID/generacja/domena/PZB, zweryfikowany cel PID/generacja/domena, BWS, kategorię, decyzję, powód, licznik wystąpień i rewizję polityki. Flaga celu oznacza dane potwierdzone przez jądro; nie odbija się arbitralnych identyfikatorów z niezwalidowanego żądania jako prawdziwego celu. Nie ma wskaźników jądra, tokenów, nazw dokumentów, treści, kluczy czy payloadów.

Pola kalendarzowe są zarezerwowane i zerowe bez flagi ważności. Sterownik RTC istnieje, lecz nie wykazano autorytatywnego, bezpiecznie buforowanego powiązania czasu kalendarzowego z decyzją. Nie czyta się RTC w każdej odmowie i nie przedstawia przypadkowego czasu jako uwierzytelnionego. Ta część pozostaje PARTIAL.

Agregacja wymaga równości wszystkich dostępnych kluczy decyzji: proces/generacja/domena, cel/generacja/domena, PZB, BWS, kategoria, decyzja, powód, rewizja i flagi. Zapis zachowuje pierwszy czas/sekwencję oraz aktualizuje ostatni czas/sekwencję i nasycany licznik. Oddzielne próby operatora przez 115 nie są agregowane: sam kod błędu nie opisuje całej intencji zmiany maski. Odmowy nieuprawnionego zarządzania mogą być agregowane, także dla procesu PZB 3 bez prawa/zweryfikowanej roli.

448 miejsc przeznaczono na zwykłe decyzje; 64 na publikacje polityki i wyniki uprawnionego zarządzania. Odmowa bitu 12 nie trafia do chronionej puli tylko dlatego, że używa numeru 115 lub PZB 3. Powódź identycznych odmów zostaje jednym agregatem; powódź różnych generacji zwykłych aplikacji nie usuwa puli polityki. Zaufany operator nadal może wyczerpać własne 64 miejsca, a różne zwykłe zdarzenia wyprzeć inne zwykłe zdarzenia — to nie archiwum bez strat. V2 pokazuje liczbę nadpisanych agregatów, utraconych wystąpień i odrzuconych zdarzeń. Sekwencje nie zawijają się.

Indeks to stała tablica haszująca z listami slotów. Zwykle sprawdza niewiele rekordów; skrajny łańcuch jest ograniczony do 512. Wypieranie ma stały koszt aktualizacji indeksu. Odczyt sortuje ograniczony zbiór według pierwszej sekwencji; ostatnia sekwencja pozostaje osobnym polem. Nie ma obietnicy stałego czasu kryptograficznego ani pełnej odporności na każdą formę DoS.

Publiczny handler rejestruje decyzję operatora z celem i powodem. Niskopoziomowy adapter zachowuje historyczny wpis publikacji maski przez jądro (BWS 0), teraz także z celem, czasem i rewizją v2. Są to dwa różne poziomy obserwacji jednej zmiany; nie należy sumować ich jako dwóch incydentów. Nie są agregowane między innymi celami lub rewizjami. Zwykły błąd aplikacji zwracający 0 nie staje się automatycznie zagrożeniem; instrumentowane są rzeczywiste gałęzie decyzji bezpieczeństwa.

Nowy BWS 113 v3: **1824 B**, pierwsze 1312 B to dotychczasowy układ v2 z wersją 3, dalej 16 opisów blokady po 32 B. Zawiera jeden blokujący zakres, domenę odbiorcy i liczbę członków na wiersz; brak wskaźników. Zachowano układ 113 v1/v2, 114 v1/v2 i 116; nie dodano prawa działania w obcej domenie. W 114 v2 i 116 zaostrzono opisaną wyżej semantykę zakończenia i odrzucono samonadanie.

## GUI i pomiary

Natywne BursztynUI, systemowa typografia i polskie napisy zostały zachowane. Widok v2 pokazuje wynik i opis operacji przed numerami technicznymi, inicjatora, cel i licznik; dalsze kolumny zawierają domeny, powód, rewizję i czas. Filtry obejmują kategorię, zaznaczoną tożsamość PID/generacja (inicjator lub zweryfikowany cel), domenę i wynik. Dostępny jest fallback v1. Rozróżniane są odmowa, zmiana polityki, przywrócenie, nieautoryzowana próba, nieaktualne zlecenie, zajęty zasób i błąd operacji.

BWS 103 przyjmuje addytywny arg4=1: bez kosztownego pomiaru pamięci, z dotychczasowymi licznikami CPU/PMM i metadanymi. Arg4=0 nadal zachowuje pełny pomiar i istniejące ABI v2. Tarcza używa szybkiego trybu poza kartą szczegółów; karta szczegółów ponownie mierzy pamięć, więc funkcja nie została usunięta. Menedżer zadań zachowuje dotychczasowy tryb. Nie modyfikowano implementacji walidacji pamięci, PMM, VMM ani tablic stron.

Pełne środowisko: [JSON](dowody/etap4/srodowisko.json). Intel i5-9300H, Linux x86-64, GCC/G++ 13.4.0. Host: -O2 bez sanitizerów w benchmarku, steady_clock, 32 rozgrzewki + 256 próbek; krótkie operacje w partiach 128. To rzeczywiste funkcje z makietami transportu, zegara i pamięci użytkownika, **nie koszt instrukcji syscall na sprzęcie**. QEMU: 10.2.1, TCG, CPU max, jeden CPU, 2048 MiB RAM, OVMF, HPET, development ISO readonly, bez dysków użytkownika. W BWS benchmarku 16 rozgrzewek + 128 próbek, czas mierzony przez BWS 60. Wynik zawiera również koszt odczytu zegara i planowania. Fizyczny OS na sprzęcie: NOT RUN.

Rozkłady hosta, gościa i odświeżania są w [pomiarach](dowody/etap4/pomiary.md), razem z minimum, medianą, maksimum, p95, p99 i liczbą próbek. Rzeczywiste przygotowania/potwierdzenia GUI mają mniejszą liczbę próbek i różne ścieżki (anulowanie, busy, sukces, TCP); nie są jednorodnym mikrobenchmarkiem. Czas odświeżania obejmuje BWS i model, nie pełne renderowanie do ekranu. Nie przedstawia się pojedynczego QEMU wyniku jako wydajności sprzętu.

## Weryfikacja i ograniczenia dowodu

| Zakres | Status | Dowód / ograniczenie |
|---|---|---|
| Baseline GCC 13, deweloperski pipeline i host Stage 3 | PASS | Zapisane logi przed implementacją i bazowy scenariusz GUI. |
| Autoryzacja, replay, TTL, stary input, fokus, syntetyczny IPC, nieobsługiwane maski | PASS w badanym zakresie | Rozszerzone testy rzeczywistego handlera i bramki, testy routera, mutacje; QEMU zwykłej odmowy i interakcji. |
| Retencja/exhaustion, duplikaty, potomkowie, cykle, nieautoryzowane completion | PASS | Model, rzeczywiste BWS schowka i IPC/116, 1000 generacji, kontrolowane aplikacje QEMU. |
| Bezpieczne zwalnianie legacy przez completion | BLOCKED | Brak protokołu dowodzącego końca zachowanej pracy; nie usuwano rezerwacji żywego źródła. |
| Cleanup, target termination, zmiana członkostwa, autoryzacja po yield, częściowy błąd | PASS w badanym zakresie | Kontrolowane scheduling points w rzeczywistym adapterze; zachowanie bez publikacji i z czyszczeniem bariery. Nie zmieniano schedulera. |
| Wszystkie cztery kontrolki natywnego GUI | PASS | Pełny QEMU: cofnięcie/przywrócenie, cancel, busy, odtworzenie zasobu, stare TCP i stare zlecenie 114 v2 po restore. |
| Zwykły Husarz + worker i lokalny HTTP | PASS | Nowy, niebuforowany URL nie dociera do serwera przy ograniczeniu, a pobranie kończy się błędem; kolejny URL działa po restore. [HTTP/GUI](dowody/etap4/husarz-siec.txt). |
| LocalStorage/sessionStorage zwykłego Husarza | PASS | Trzy restarty procesu, izolacja origin, sesje kart; [wynik](dowody/etap4/husarz-storage-result.json), brak błędu gościa. |
| V1 compatibility, agregacja, generacje/domeny/cel, flood, wyczerpanie bufora | PASS | Test miliona v1, testy v2 i mutacje wszystkich kluczy, oddzielnych pul i liczników. |
| Sanity GUI, Ustawienia, pulpit i regresje natywnych aplikacji | PASS w opisanym zakresie | Scenariusze QEMU i regresje hostowe; nie oznacza kompletnego testu wszystkich funkcji aplikacji. |
| ASan/UBSan | PASS w wykonanych testach końcowych | Leak detection włączone dla domen/operatora/115/delegacji/IPC-TCP/UI/v2/kryptografii; dotychczasowe fixture RAM PSF/file-watch/HDA zachowują detect_leaks=0. Brak twierdzenia o pełnym badaniu wycieków OS. |
| Mutacje | PASS końcowego zestawu | Każdy mutant musi się skompilować i zakończyć porażką asercji. Błędy kompilacji nie są wykryciem mutacji. **38 mutantów: 15 operator/delegacja, 8 domeny/TCP, 4 historyczne Tarcza i 11 etapu 4.** Zestawy najpierw uruchamiają przechodzący test bazowy, aby jego niezależny błąd nie udawał wykrycia mutanta. Liczby i logi w dowodach. |
| Pomiary całej ścieżki loggera i renderowania | PARTIAL | Mierzono generator/odczyt loggera na hoście oraz BWS i model GUI w gościu. Nie wyizolowano pełnej atrybucji z HPET ani czasu całego renderowania do ekranu. |
| Kalendarzowa atrybucja zdarzeń, testy fizyczne, SMP | NOT RUN / PARTIAL | Brak zaufanego cache czasu kalendarzowego, brak uruchomienia OS na sprzęcie i brak implementacji SMP. |
| Trwałe polityki | NOT RUN | Tylko [projekt architektury](polityki-trwale-projekt.md); wdrożenie wymaga decyzji właściciela. |
| Produkcja i Tarcza 1.0 | BLOCKED / PARTIAL | Sześć znalezisk niezmienionego audytu; brak deklaracji kompletności produktu. |

Regresje hostowe obejmują także ochronę binariów i ścieżek, Task Manager, Ustawienia, operacje przenoszenia/BSP2, popup plikowy, dzierżawę sieci, fizyczny router wejścia w fixture hosta, Notatnik, file-watch, rekurencyjne usuwanie i HDA. Osobne logi podają liczbę asercji i ustawienia sanitizerów. Nie uruchomiono całej nocnej kolekcji repozytorium.

Niepowodzenia w trakcie pracy zachowano w dowodach roboczych: osobny zwykły scenariusz GUI przerwał się kodem 143 bez tracebacku po zmianie rozmiaru (przyczyna sygnału nieustalona); kolejny potwierdził ponowne otwarcie, Eksplorator i Notatnik, ale nie znalazł Task Managera po zapytaniu bez polskich znaków. Poprawiono wybór na jednoznaczny fragment „zada”, bez usuwania asercji startu/zamknięcia.

Test ujawnił utrwalanie przejściowej blokady w efektywnych prawach po pierwszej wersji publikacji — poprawiono i dodano regresję restore. Dodanie znacznika czasu wymagało uzupełnienia zegarów fixture hostowych. Bezpośrednie dołączenie całego dispatchera do testu completion pociągało niepowiązane sterowniki; wydzielono mały rzeczywisty handler `ipc_finish` używany przez dispatcher i test. Pierwszy mutant pomijający kontrolę stanu celu przeżył, ponieważ test wcześniej usuwał też slot domeny; dodano osobną ścieżkę KONCZACY bez cleanup slotu i mutant jest teraz wykrywany. Nie policzono wcześniejszego przetrwania jako PASS. Nowa próba samonadania początkowo miała w fixture odbiorcę ze stanem PUSTY; otrzymywała odmowę martwego nadawcy zamiast badanej odmowy samonadania. Ustawiono rzeczywisty stan GOTOWY i potwierdzono przechodzący test bazowy przed ponownymi mutacjami.

Test podpisu zastawał systemową bibliotekę Mbed TLS 3.x przy nagłówkach vendored 2.x i nie linkował `mbedtls_sha256_ret`. Fixture buduje teraz właściwe vendored źródła kryptografii kompilatorem 13 z sanitizerami, bez podmiany klucza produkcyjnego i bez zmian biblioteki OS. Uzupełniono hostowe `<limits.h>`. Stare selektory tekstowe testów mutacji zaktualizowano do nowej implementacji; błąd selektora lub linkowania pozostał FAIL danego przebiegu, nie sukces mutacji.

## Źródła, konflikty i podsystemy chronione

[Kontrola hashy](dowody/etap4/chronione-i-pipeline.json): 57 plików PMM/VMM/architektury, schedulera, ochrony i skryptów linkera — brak zmian względem początku etapu 4. Zachowano HHDM, CR3, konstrukcję/mapowania stron, ASLR, NX, W^X, SMEP/SMAP, canary, Ring 3, bootloader i wejście jądra. Kod loadera zmienia wyłącznie rozpoznawanie roli Tarczy; nie procedurę mapowania. Router grafiki otrzymał licznik fokusu i oznaczenie pierwszego make. Nie zmieniano mechanizmów planowania ani nie integrowano BRB.

Skrypty pipeline’u i audytu Gemini pozostały bez zmian; Makefile otrzymał dopisane cele hostowe testu v2 i benchmarku. Zachowano kompilator 13, profile ISO i walidatory. Produkcyjnego audytu i GRUB nie zmieniano.

Kompletny status wszystkich śledzonych i nieśledzonych plików, inwentarz źródeł z sumami oraz rozróżnienie zmian zastanych i etapu 4: [inwentarz](dowody/etap4/inwentarz.json). [Końcowy diff check](dowody/etap4/git-diff-check.txt) i [diff stat](dowody/etap4/git-diff-stat.txt) nie zastępują wykazu nieśledzonych plików. Pliki binarne i tymczasowe próby pozostają w ignorowanym `.tarcza-test`; dowody są w docs. Wrapper zawsze regeneruje zwykłe bloby i `iso-dev` w `finally`; [porównanie obrazów](dowody/etap4/zwykle-obrazy.json) sprawdza pięć sum przed i po próbach. Obraz produkcyjny nie jest publikowany.

Możliwe konflikty integracji: Makefile; `pzb_domeny`, `pzb_operator`, `pzb_delegacja`, `syscalls.cpp`, `bws_nowoczesne.cpp`, `tarcza.h`, `procesy_migawka.h`, `loader.cpp`, `grafika.cpp`, `plik_operacje_ui.h`, GUI Tarczy i wspólne fixture testowe. Stan oczekiwania po 116 zmienia semantykę zakończenia zakresu bez zmiany ABI: konsument v2 nie może zakładać, że wraca do pracy zasobowej bez nowego zlecenia. Testowa aplikacja odbiorcy żąda teraz nowej wiadomości od pierwotnego nadawcy, zamiast wystawiać ją sobie. Nowe pola domeny wymagają zachowania inicjalizacji i reguł cleanup. Nie porównywano ani nie łączono gałęzi BRB; nie można deklarować braku konfliktów z jej bieżącym stanem.

Założenie wykonania: jeden CPU, krótkie nieoddające CPU ścieżki BWS i routera. Przyszłe SMP wymaga wspólnej synchronizacji tabel domen, kontekstów, tokenów, wejścia i loggera, z zachowaniem walidacji po operacji oddającej wykonanie. Nie wolno trzymać przyszłego spinlocka loggera/tabel przez oczekiwanie sieci. SMP nie jest zaimplementowane.

## Dokładne odtwarzanie

```sh
make check-tools
make -j4 all
make -j4 iso-dev
python3 narzedzia/test_build_system.py -v
make test-tarcza-host test-tarcza-ui-host test-tarcza-dziennik-v2-host
make test-pzb-domeny-host test-pzb-fs-host test-pzb-socket-host
make test-pzb-operator-host test-pzb-zarzadzanie-host test-pzb-delegacja-host test-tarcza-zarzadzanie-ui-host
python3 testy/test_tarcza_rezerwacje_baseline.py
python3 testy/test_pzb_operator_mutacje.py
python3 testy/test_pzb_domeny_mutacje.py
python3 testy/test_tarcza_mutacje.py
python3 testy/test_tarcza_etap4_mutacje.py
make bench-tarcza-etap4-host
python3 testy/test_tarcza_etap4.py
python3 testy/test_tarcza_gui_qemu.py BursztynOS-dev.iso .tarcza-test/etap4/gui-final --etap4
python3 testy/test_tarcza_husarz_qemu.py
python3 testy/test_husarz_qemu.py --iso BursztynOS-dev.iso --javascript-storage-only --output .tarcza-test/etap4/husarz-storage --timeout 720
make test-launch-policy-host test-system-binary-protection-host test-ochrona-sciezek-host test-menedzer-zadan-host
make test-desktop-settings-host test-filesystem-move-host test-file-popup-host test-network-lease-host test-package-signature-host
make test-mouse-pipeline-host test-pointer-graphics-host test-notatnik-polski-host test-file-watch-host test-recursive-delete-host
make test-hda-diag test-security-host
git diff --check
```

Końcowa korekta etykiety skróciła opis blokady do limitu 256 B BursztynUI, bez zmiany sterowania polityką. Sprawdzono skrajny 20-cyfrowy identyfikator i widoczność decyzji operatora w teście hostowym oraz zwykłe GUI QEMU; pełny przebieg czterech kategorii po poprawce completion wykonano przed tą korektą tekstową.

Nie edytować źródeł i nie uruchamiać konkurencyjnego build/ISO podczas wrappera QEMU; jego dowód porównuje zwykłe artefakty przed i po kontrolowanych próbach. Kolejne QEMU uruchamiać po regeneracji zwykłego ISO. Nie podłączać dysku użytkownika. Powyższe polecenia nie obchodzą bramki wydania i nie upoważniają do publikacji.
