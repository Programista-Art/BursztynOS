# Bursztynowa Tarcza — audyt i decyzje architektoniczne

Stan bazowy: ba62305cb9f65027736c1264fcd281fd59cd98a2, feature/tarcza.
Zastany stan: usunięty biblioteki/mbedtls/library/Makefile. Wolne 421 GiB.
Audyt poprzedza implementację. Dokumentacja nie zastępuje testów.

## Zweryfikowane mechanizmy

| Obszar | Źródła i rzeczywiste zachowanie | Wykorzystanie i testy |
|---|---|---|
| PZB | jadro/bws/pzb.h: 0 jądro, 1 sterowniki, 2 usługi systemowe, 3 aplikacje zaufane, 4 użytkownik, 5 piaskownica. Mniejszy numer oznacza większe zaufanie. Maska praw jest osobnym polem; sam poziom nie nadaje wszystkich praw. | Zachować semantykę i układ proces_t (asercje ABI). Pokazywać maskę oddzielnie od ograniczeń obiektowych. |
| BWS | syscalls.cpp i bws_nowoczesne.cpp: dwa dispatchery i dwa predykaty praw. bezpieczenstwo.cpp wywołuje walidator mapowań i kopiowanie użytkownika; komentarz o opcjonalnym hooku jest nieaktualny. | Użyć istniejących kopii, nie zmieniać walidacji pamięci. Autoryzacja przed kopiowaniem odpowiedzi; test złego bufora i wersji. |
| Procesy | scheduler.cpp/h: 16 slotów, osobne generacje. procesy_migawka.h i BWS 103 udostępniają PID, generację, ścieżkę, stan, PZB, maskę, czasy, liczniki pamięci. Nie ma rodzica w tym ABI. BWS 104 sprawdza generację i ochronę. BWS 96/97 to starsze uprzywilejowane interfejsy. | Ponownie użyć 103 i modelu Menedżera zadań; wybór przez PID i generację. Nie nadawać Tarczy prawa kończenia procesów. |
| Ładowanie | syscalls.cpp bws_uruchom_impl, uruchamianie_polityka.h, loader.cpp, pakiet.cpp: manifest ustala żądane prawa; prawa dziecka są OR z manifestem, potem AND z żądaniem. Dla poziomów >=4 usuwane PRAWA_UPRZYWILEJOWANE. Aplikacje systemowe mają tabelę jądra i SHA-256 tego samego bufora, który jest mapowany (tozsamosc_systemowa.h). | Dodać wyłącznie prawo inspekcji do znanej tabeli i do zbioru uprzywilejowanego. Test manifestu podszywającego się pod aplikację systemową. |
| Tożsamość | SHA-256 i rozmiar są weryfikowane przy ładowaniu uprzywilejowanych obrazów. Publiczna migawka nie eksportuje skrótu ani trwałego identyfikatora zwykłej aplikacji. Ścieżka/nazwa służą wyłącznie prezentacji. | Nie wiązać trwałych decyzji ze ścieżką. Identyfikator sesji = PID + generacja; nie jest to trwała tożsamość aplikacji. |
| Pliki | syscalls.cpp: 2 tworzenie, 3 zapis, 5 odczyt, 6 listowanie, 7 usuwanie, 8 zmiana nazwy, 44 rozmiar, 46 katalog, 47 metadane, 48 przenoszenie, 55 kopiowanie, 59 odczyt fragmentu, 98 zapis fragmentu; 13 zapis pobrania HTTP. | Prawa odczytu/zapisu nie oznaczają dostępu do każdego obiektu. Nie udostępniać osobnych przełączników tworzenia/usuwania, bo brak osobnych praw. |
| Ochrona plików | ochrona_sciezek.h, ustawienia_aplikacji.h: granice segmentów i odrzucanie niekanonicznych ścieżek, ochrona /system, /jadro, /programy, /gry, /aktualizacje, /sloty i obrazów w korzeniu; prywatny zapis ustawień ma osobne prawo. Metadane PZB ograniczają modyfikację. | Nie rozszerzać ochrony przez nowe prefiksy. Nie dodawać ACL ani formatu BSP2. Testy ochrony ścieżek i podmiany aplikacji. |
| Wyjątki odczytu | 5/6/44/59 pozwalają na wybrane zasoby BSF z PRAWO_GUI bez ogólnego prawa odczytu. Schowek 52–54, 73–76, watch 72 oraz przekazywanie argumentu 10 są pośrednimi ścieżkami. | Nie opisywać wyzerowania bitu odczytu jako całkowitego braku dostępu do danych. |
| Sieć | 11 ping, 12/28 DNS, 13 HTTP do pliku, 29/30 HTTP(S), 31 diagnostyka TLS, 94/95 bufory 64-bit, 79–83 socket TCP IPv4. socket_connect/send/recv sprawdzają PRAWO_SIEC i właściciela PID + generację uchwytu. Jeden globalny socket; cleanup procesu zamyka TCP. Brak publicznego listen/accept. | Można obserwować odmowy braku PRAWO_SIEC. Nie wnioskować o filtracji IP/domen. Cofnięcie prawa musiałoby także zwolnić rezerwację stosu; samo zablokowanie close może ją zatrzymać. |
| IPC/SHM | 64–71: ograniczone obiekty i kolejki, właściciel endpointu, dane kopiowane; ipc_send przenosi PID nadawcy, bez generacji i kontekstu polityki. Stałe endpointy tapet, ekranu, instalatora wywołują osobne usługi. | Brak kompletnego mechanizmu propagowania ograniczeń inicjatora do odbiorcy. Niezależny audyt każdego zaufanego zastępcy jest wymagany przed obietnicą odporności na delegowanie. |
| Logi | SerialLog, diagnostyka systemowa, kolejki bws_zdarzenie i powiadomienia mają inne cele i formaty; brak trwałego, typowanego dziennika odmów PZB z generacją. | Minimalny bufor odmów BWS w RAM; nie przeznaczać kolejki GUI na źródło decyzji bezpieczeństwa. Brak ścieżek i treści użytkownika w zdarzeniach. |
| Trwałość | /ustawienia przechowuje preferencje; prawo własnych ustawień nie stanowi uprawnienia administratora. BSP2/PSF i aktualizacje mają własne mechanizmy zapisu; brak zweryfikowanej transakcji trwałej polityki i identyfikatora wszystkich aplikacji. | Trwałe przypisania BLOCKED. Brak pliku polityki jest świadomym stanem, nie funkcją przywracania domyślnych praw. |
| GUI/build | programy/menedzer_zadan, programy/ustawienia, bursztyn_ui: Okno, Karty, TabelaWirtualna, zadanie okresowe. Makefile tworzy BUR v2, kompresuje i osadza; kernel.cpp instaluje pakiety; desktop_entries i start_menu_model definiują skróty. | Użyć tych komponentów i cyklu życia Ring 3, bez frameworków zewnętrznych. |
| Testy | Makefile: test-menedzer-zadan-host, test-launch-policy-host, test-system-binary-protection-host, test-ochrona-sciezek-host, test-security-host, test-normal-boot, test-bws-abuse-qemu. Host ASan/UBSan i QEMU istnieją. | Rozszerzyć testy decyzji inspekcji i bufora; wykonać istniejące regresje; oddzielić kompilację od dowodu działania w QEMU. |

## Granice i blokady

Zarządzanie prawami runtime jest BLOCKED w obecnym projekcie Tarczy: odjęty bit można ponownie otrzymać w dziecku z manifestu; istniejące dzieci i IPC nie są objęte kontekstem ograniczenia. Projekt wymaga decyzji właściciela o dziedziczonym kontekście ograniczeń, zaufanym delegowaniu i zakresie istniejących potomków. Alternatywy: ograniczenie całej domeny pochodzenia albo zakaz delegacji w domenie ograniczonej. Zmiana samego p.uprawnienia i reklamowanie pełnej izolacji byłoby błędem. To brak rozstrzygniętego projektu, nie twierdzenie o niemożliwości rozbudowy systemu.

Trwała polityka zwykłych aplikacji jest BLOCKED: potrzebuje trwałej uwierzytelnionej tożsamości powiązanej z wersją/aktualizacją oraz odzyskiwania po przerwanym zapisie. Sam SHA obrazu systemowego nie rozwiązuje tożsamości wszystkich pakietów.

ACL obiektów, rozdzielenie tworzenia/usuwania oraz pełna rejestracja wszystkich odmów wymagają dalszych rozszerzeń istniejącego PZB. Nie są implementowane jako pozorne opcje GUI. Brak zachowanej maski początkowej procesu oznacza brak autorytatywnego runtime przywracania domyślnych praw.

## Projekt bezpiecznego zakresu

Tarcza jest czytnikiem bezpieczeństwa w Ring 3. Nowe prawo inspekcji pochodzi wyłącznie z tabeli uwierzytelnionych aplikacji jądra; nie daje SYSTEM_CONFIG, sieci, zapisu, uruchamiania ani kończenia procesów. BWS 103 pozostaje źródłem danych procesów. Nowy interfejs odczytu zdarzeń musi sprawdzać prawo i PZB <=3 oraz wersję i cały bufor. Żadna operacja nie zmienia PZB ani praw celu.

Maska przyznana procesowi jest tylko jednym warunkiem decyzji. Obowiązkowe PZB, chronione zasoby, własność i walidacja argumentów nadal obowiązują. GUI nie nazywa maski pełną polityką obiektową. Brak skonfigurowanej polityki i pułapu w ABI jest jawnie komunikowany.

Bufor zdarzeń ma stałą pojemność, sekwencje i licznik nadpisanych wpisów. Zapis O(1), bez alokacji, dysku, treści plików, adresów sieciowych i wskaźników. Odmowa jest niezależna od bufora i istnienia GUI. Zdarzenie identyfikuje wykonanie przez PID/generację; nie udaje trwałej tożsamości aplikacji. Pierwszy zakres obejmuje bezpośrednie odmowy sieci za brak prawa i nieautoryzowany odczyt dziennika; pozostałe kategorie muszą być jawnie oznaczone jako nieobjęte.

Zakazane podsystemy pozostają bez zmian. Inspekcja korzysta z istniejącego pomiaru pamięci przez BWS 103, bez modyfikowania PMM/VMM ani mapowań. Zmiany wspólnych plików integracji i dispatcherów mogą powodować konflikty tekstowe z BRB; nie należy rozwiązywać ich przez zastępowanie wersji pamięci z tej gałęzi.


## Weryfikacja etapu drugiego

Poprzednie blokady są punktem wyjścia, nie opisem obecnego zakresu. Na bieżących źródłach sprawdzono cały łańcuch `prawa_dziecka |= manifest.uprawnienia`, końcowe AND, usuwanie praw uprzywilejowanych, loader i metadane BUR v2. Test QEMU rzeczywistego loadera: rodzic bez sieci, dziecko z siecią z manifestu, wnuk z siecią i zapisem. To normalna baza uprawnień, a nie dowód obejścia cofnięcia, którego w etapie pierwszym nie było.

Kontrolowane konfiguracje etapu drugiego wykazały: domena blokuje te operacje u dziecka i wnuka; ograniczenie działa na istniejących członków po ustanowieniu TCP, zamyka zasób i pozostaje po śmierci rodzica. Serwer odbiera wyłącznie syntetyczny tekst „przed”. Stary nadawca w kolejce IPC ma zachowaną generację, lecz nie ma już aktualnego kontekstu. Testy hostowe weryfikują ponowne użycie PID, domen i odtwarzanie masek. Nie utożsamia się tego z pełnym dowodem odporności wszystkich aplikacyjnych protokołów IPC.

Weryfikacja gniazda skorygowała wcześniejszy opis: pierwotny SocketStan miał PID i generację uchwytu, nie generację procesu. Dodano tę ostatnią. Sprawdzono też jawne oczekiwanie sieciowe `scheduler_odstap_w_czekaniu_sieci`; założenie o całym BWS jako zawsze niewywłaszczalnym byłoby nieprawdziwe.

Wszystkie zwykłe i systemowe wrappery ładowania oraz BWS 101 przechodzą przez wspólny loader. Scheduler nie ma drugiego ogólnego interfejsu tworzenia aplikacji. Zmieniono tylko przyłączenie/odłączenie polityki i publikację maski, bez modyfikacji mapowania, ASLR i izolacji. Pozostaje nierozstrzygnięte pochodzenie wszystkich startów inicjowanych przez pulpit na skutek popupów i innych delegacji; nie uznano tego za zamkniętą gwarancję.

Inspekcja bitu 11 pozostaje odrębna od zarządzania. Nie znaleziono autorytatywnej sesji administratora. Publiczna mutacja i nowy bit zarządzania nie zostały wprowadzone. Szczegóły wariantów autoryzacji i kontraktu delegacji są w zaktualizowanej architekturze.

Produkcja ISO: odtworzono cztery wskazania bez jakiejkolwiek binarki Tarczy, korzystając z systemowych modułów GRUB i minimalnego obrazu grub-mkstandalone. Pakiet GRUB przeszedł `dpkg -V`. Przyczyna to dosłowne ciągi `/src/hwfeatures.c` i `/src/sexp.c` dopasowywane przez niezmienioną regułę PATH. Usunięty biblioteki/mbedtls/library/Makefile nie jest wywoływany przez główny build: źródła C kompiluje główny Makefile przez CC. Nie przywrócono pliku użytkownika.
