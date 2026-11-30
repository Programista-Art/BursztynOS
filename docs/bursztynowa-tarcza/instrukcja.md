# Korzystanie z Bursztynowej Tarczy

Uruchom „Bursztynowa Tarcza” z menu Start albo wybierz „Otwórz Bursztynową Tarczę” w sekcji Bezpieczeństwo w Ustawieniach; dotychczasowy przycisk na stronie System również pozostał. Skrót jest także na pulpicie. Ta wersja umożliwia inspekcję bezpieczeństwa; nie pozwala zmieniać ani przywracać praw aplikacji.

Wybierz proces na karcie Aplikacje. PID razem z generacją odróżnia uruchomienia. Jeśli aplikacja zakończy się, wybór znika. Karta Uprawnienia pokazuje maskę przyznaną procesowi. „Przyznane przez jądro” nie oznacza dostępu do każdego pliku: nadal obowiązują reguły PZB i ochrona zasobów. Brak ogólnego prawa odczytu nie wyłącza wyjątków dla zasobów czcionek GUI.

Szczegóły procesu pokazują dane udostępnione przez jądro. Niedostępne pola są oznaczone wprost. Nie można zmieniać poziomu PZB. Poziomy 0–5 oznaczają kolejno jądro, sterowniki, usługi systemowe, aplikacje zaufane, aplikacje użytkownika i piaskownicę.

Zdarzenia bezpieczeństwa obejmują ostatnie 64 bezpośrednie odmowy sieci za brak prawa oraz odmowy odczytu dziennika. Zakres plikowy i usługowy jest częściowy. Numer BWS określa wywołanie; sekwencja określa kolejność, nie czas zegarowy. Użyj filtru procesu i kategorii. Zdarzenia starej generacji nie są przypisywane nowemu procesowi o tym samym PID. Licznik nadpisanych wpisów wskazuje utraconą historię.

Dane odświeżają się co około sekundę; przycisk Odśwież pobiera je od razu. Błąd odczytu oznacza niedostępność danych, a nie brak incydentów. Zamknięcie okna nie wyłącza ochrony jądra. Dziennik znika po restarcie i nie jest wysyłany na zewnątrz.


W etapie drugim karta Uprawnienia pokazuje także prawa bazowe i maski własne, odziedziczone oraz wspólnej domeny, pobrane z jądra. Nazwa, PID, generacja, domena i liczba jej procesów opisują zaznaczoną aplikację. Przewiń tabelę poziomo, aby zobaczyć dalsze kolumny. „—” oznacza brak danego bitu w pokazanej masce, nie brak wszystkich możliwych operacji na zasobach.

Publiczne zmienianie ograniczeń i przywracanie praw są nadal niedostępne. Nie zatwierdzono jeszcze modelu autoryzacji człowieka obsługującego Tarczę. Zweryfikowany obraz programu nie jest zalogowanym administratorem. Nie ma trwałych polityk: niezależny start aplikacji z pulpitu tworzy nową domenę, a żyjące potomstwo poprzedniej zachowuje jej stan.

Zdarzenia obejmują teraz również wybrane odmowy plikowe, ochronę zasobów, odrzucone delegowanie oraz wewnętrzne zmiany polityki jądra. BWS 0 w takim zdarzeniu nie oznacza wywołania użytkownika. Nie wszystkie usługi są objęte rejestracją. Nie ma agregacji liczby powtórzeń; licznik nadpisań pokazuje utratę historii.
