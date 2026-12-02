## Zmiany etapu 4

Zdarzenia pokazują opisy operacji i wyników, inicjatora, cel oraz liczbę powtórzeń. Dostępne są filtry kategorii, zaznaczonego PID i generacji, domeny i wyniku. Pozostałe kolumny są dostępne przez przewijanie poziome. Bufor RAM ma 512 agregatów; liczniki pokazują utraconą historię. Błędy operacji nie są automatycznie zagrożeniami.

Przy ZAJETY polityka nie jest zatwierdzona. Sprawdź podaną domenę odbiorcy i zakres; może być potrzebna świadoma decyzja o zamknięciu aplikacji odbiorcy wraz z jej potomkami. Tarcza nie robi tego automatycznie. Samo odczekanie lub wyczyszczenie schowka nie dowodzi zakończenia przekazanej pracy. Menu „Wklej” sprawdza teraz sam stan schowka bez tworzenia rezerwacji; rzeczywisty odbiór ścieżek zachowuje konserwatywną rezerwację.

Przełączenie fokusu unieważnia przygotowane potwierdzenie. Przytrzymanie klawisza nie zastępuje nowej interakcji. Po błędzie cleanup polityka może pozostać bez zmian, mimo zamknięcia TCP; kieruj się dokładnym komunikatem jądra i ponownie odczytanym stanem. Stare połączenia i zlecenia nie odżywają po przywróceniu praw.

Pełny pomiar pamięci pozostaje na karcie szczegółów procesu; inne karty odświeżają lżejszą migawkę. Ustawienia runtime nie są zapisywane trwale i nie uwierzytelniają człowieka. [Raport etapu 4](raport-etap4.md) opisuje gwarancje i ograniczenia.

---

# Korzystanie z Bursztynowej Tarczy

Uruchom „Bursztynowa Tarcza” z menu Start, skrótu pulpitu lub przyciskiem „Otwórz Bursztynową Tarczę” w sekcji Bezpieczeństwo w Ustawieniach. Zachowano również przycisk na stronie System.

Ta wersja używa modelu lokalnego operatora: osoba korzystająca z zaufanej sesji graficznej może przez zweryfikowaną Tarczę zmieniać obsługiwane ograniczenia. Nie jest to uwierzytelnienie administratora. Instancja uruchomiona przez zwykłą aplikację może mieć wyłącznie inspekcję; wtedy uruchom Tarczę z zaufanego pulpitu.

Na karcie Aplikacje wybierz proces. Nazwa jest opisem; PID i generacja odróżniają uruchomienia. Jeśli proces zakończy się lub PID zostanie wykorzystany ponownie, wybór znika. Nagłówki tabel pozwalają sortować; dalsze kolumny można przewijać poziomo.

Karta Uprawnienia pokazuje wybraną aplikację, PID, generację, PZB, domenę i liczbę procesów. Tabela rozróżnia prawa bazowe i efektywne oraz ograniczenia własne, odziedziczone i domenowe. Brak prawa w bazie oznacza, że przywrócenie go nie nada. Reguły ochrony obiektów PZB pozostają obowiązujące. Nie można zmienić poziomu PZB ani ograniczyć chronionej infrastruktury systemowej.

Aby ograniczyć dostęp:

1. Zaznacz odpowiednią kategorię ograniczenia. Zaznaczenie oznacza zakaz, nie przyznanie prawa.
2. Wybierz „Zastosuj ograniczenia”.
3. Przeczytaj potwierdzenie: cel, domenę, procesy objęte zmianą i różnice masek. Zmiana obejmuje **całą domenę**, także już działających potomków.
4. Zatwierdź lub anuluj. Anulowanie pozostawia politykę bez zmian. Przy zmianie składu/polityki domeny albo wygaśnięciu potwierdzenia odśwież i potwierdź ponownie.
5. Odczytaj wynik jądra. Dopiero potwierdzona i odczytana polityka jest obowiązującym stanem; samo zaznaczenie pola nie włącza ograniczenia.

Kategorie mają następujący zakres:

- Sieć: blokuje nowe operacje sieciowe i po skutecznym zatwierdzeniu unieważnia TCP domeny. Danych wcześniej wysłanych nie można wycofać.
- Odczyt plików: blokuje ogólne odczyty i informacje plikowe. Wyjątki czcionek GUI i dane już w pamięci pozostają dostępne.
- Ogólny zapis plików: obejmuje także tworzenie, usuwanie, zmiany nazw, przenoszenie i kopiowanie. Osobne prawo własnych ustawień może nadal pozwalać na zapis prywatnego katalogu.
- Własne ustawienia: ogranicza osobną ścieżkę prywatnego zapisu. Jeśli aplikacja nadal ma ogólne prawo zapisu, może ono pozwalać na ten sam zapis. Aby odebrać obie ścieżki, zaznacz oba pola.

„Zasób zajęty” oznacza, że zmiana **nie została zatwierdzona**. Zakończ trwającą operację sieciową lub domenę aplikacji, która wcześniej przyjęła obce argumenty/pliki, i ponów. Przy starszych przekazaniach do pulpitu może być wymagane zakończenie sesji/systemu; nie ma automatycznego odwołania już przekazanej pracy. Nie usuwaj ręcznie plików ani konfiguracji, aby obejść ten komunikat.

„Przywróć domyślne uprawnienia” wymaga potwierdzenia. Usuwa obsługiwane ograniczenia domenowe; nie usuwa maski własnej/odziedziczonej ani ochrony PZB i nie przekracza pierwotnej bazy. Nowe połączenia trzeba otworzyć normalnie. Stare uchwyty TCP, unieważnione zlecenia i stare publikacje schowka nie odzyskują ważności.

Polityka jest **wyłącznie runtime**. Zamknięcie lub ponowne otwarcie Tarczy jej nie usuwa. Kończy się po wygaśnięciu całej domeny i nie jest zachowywana po restarcie ani dla przyszłego niezależnego uruchomienia aplikacji. Nie jest to trwała polityka instalowanego programu. Nie zapewnia pełnej izolacji świadomie współpracujących aplikacji.

Przegląd pokazuje dane jądra: procesy, domeny, wolne wpisy, ograniczone domeny i zdarzenia. Niedostępne dane są opisane wprost. Szczegóły procesu pokazują wyłącznie dostępne pola, a czas CPU ma czytelne jednostki. Poziomy 0–5 oznaczają jądro, sterowniki, usługi, aplikacje zaufane, użytkownika i piaskownicę.

Zdarzenia bezpieczeństwa zawierają ostatnie 64 zarejestrowane decyzje, m.in. odmowy sieci/plików/delegowania, zarządzanie i przywracanie. Filtruj po kategorii lub wybranej parze PID/generacja. Sekwencja oznacza kolejność, nie czas zegarowy. Licznik nadpisanych wpisów wskazuje utraconą historię. Dziennik jest częściowy, ulotny i lokalny; nie wysyła danych na zewnątrz. Nie zawiera treści plików lub pakietów.

Dane odświeżają się co około sekundę i po zmianie. Błąd odczytu nie oznacza braku incydentów. Nie ma wskaźnika gwarantującego całkowite bezpieczeństwo systemu. Testy i ograniczenia tej wersji opisuje [raport](raport.md).


## Tożsamość wykonywanego obrazu — etap 5A

Na karcie **Aplikacje** wybierz proces, a następnie otwórz **Szczegóły procesu**. Nowe wiersze pokazują dokładny SHA-256 pełnego oryginalnego BUR, rozmiar i format, stan podpisu oraz dostępne poświadczenie systemowe. Tabela przewija się pionowo i poziomo; kliknięcie wiersza i klawisz End pozwalają przejść do końca listy właściwości.

Digest pochodzi z jądra i dotyczy bajtów rzeczywiście wczytanych dla widocznej pary PID/generacja. Podmiana pliku na dysku nie zmienia tożsamości już działającego procesu. Stan „Niedostępna” nie jest poprawnym pustym SHA i nie oznacza uwierzytelnienia aplikacji. PID 0 nie jest obrazem BUR.

Pochodzenie „zakres systemowy loadera” opisuje klasyfikację lokalizacji, nie uwierzytelniony produkt. „Poprawny podpis release” dotyczy obrazu; sam nie poświadcza konkretnego produktu, wydawcy ani nowej roli. „Brak uwierzytelnionego ProductId/PublisherId” jest aktualnym stanem implementacji. Nazwa i ścieżka pozostają opisem, a rola obrazu nie nadaje dodatkowych praw.

Etap 5A niczego nie zapisuje na przyszłość i nie zmienia zasad uruchamiania. Dotychczasowe kontrolki ograniczeń runtime i ich potwierdzenia pozostają osobne. [Raport, wyniki i ograniczenia](raport-etap5a.md).
