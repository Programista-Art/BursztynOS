# Projekt przyszłych trwałych polityk aplikacji — analiza etapu 4

**Status: PROPOZYCJA, implementacja NOT RUN.** Osobna decyzja właściciela projektu jest warunkiem rozpoczęcia wdrożenia. Etap 4 nie zapisuje polityk na dysku, nie dodaje kont ani haseł. Nadal obowiązują domeny PZB i model lokalnego operatora.

## Ustalenia z aktualnych źródeł

- `jadro/fs/bur_v2.h`: BUR v2 opisuje architekturę, ABI, segmenty, relokacje, prawa i wymagane funkcje loadera. FNV nagłówka wykrywa pewne uszkodzenia; nie uwierzytelnia produktu ani wydawcy. Nie znaleziono uwierzytelnionej tożsamości produktu w nagłówku.
- `PakietManifest` w `jadro/fs/loader.h` ma nazwę, autora, wersję, plik startowy, poziom i prawa. Parser `opis.aplikacji` nie zamienia tych tekstów w kryptograficzne poświadczenie tożsamości. Nazwa katalogu `.cebula` także nim nie jest.
- `jadro/fs/loader.cpp` wczytuje i waliduje obraz do bufora, sprawdza jego podpis/tożsamość przed uruchomieniem. To właściwe miejsce przyszłego rozstrzygnięcia polityki **tych samych bajtów**, przed publikacją gotowego procesu. Ponowne czytanie ścieżki po sprawdzeniu skrótu tworzyłoby TOCTOU.
- `podpis_paczki.cpp`: SHA-256 i RSA-2048/PKCS#1 v1.5 podpisują dokładny BUR. Wbudowana tabela wiąże ścieżkę, rozmiar i skrót z obrazem jądra. Alternatywny podpis release potwierdza pochodzenie bajtów od posiadacza tego klucza. Nie zawiera osobnego podpisanego identyfikatora produktu ani roli Tarczy. Etap 4 wymaga dodatkowo dokładnego wbudowanego skrótu dla bitu 12. Sam podpis innego programu nie nadaje roli zarządzającej.
- `aktualizacja_format.h`, `aktualizacja.cpp`, `aktualizacja_rozruch.h`: istnieją podpisany wykaz aktualizacji, skróty plików, kontrola wersji i sloty A/B. Nie jest to gotowy rejestr tożsamości produktów Cebula, certyfikatów wydawców aplikacji lub odporny na dowolny rollback licznik polityk.
- Obecny loader wymaga podpisów w określonych lokalizacjach poza zaufanymi zasobami systemowymi. Projekt identyfikacji aplikacji niepodpisanych nie oznacza, że etap 4 dodał możliwość uruchamiania dowolnego niepodpisanego pliku.

## Tożsamość wersji i produktu

Dla obrazu bez uwierzytelnionej tożsamości produktu: klucz `(algorytm SHA-256, długość, skrót wszystkich bajtów BUR)`. To identyfikuje konkretny obraz, nie rodzinę aplikacji. Zmiana nazwy lub przeniesienie tych samych bajtów zachowuje tożsamość; podmiana choćby jednego bajtu tworzy nową. Nie haszować wyłącznie `.text`, nazwy ani manifestu. Obecny limit rozmiaru BUR ogranicza koszt haszowania.

**Ograniczenie:** polityka przypisana tylko do skrótu nie powstrzyma zmodyfikowanej aplikacji przed zgłoszeniem się jako nowy produkt. Przykład: zakaz sieci dla H1, zmiana nieistotnego bajtu → H2. Permisywne uruchamianie nieznanych H2 byłoby obejściem zamierzonej ciągłości ograniczeń. Potrzebna jest jawna polityka nieznanych obrazów: proponowany tryb zarządzany odmawia startu lub ogranicza wszystkie cztery kategorie do decyzji operatora. Wybór domyślnego trybu i obsługi aplikacji bez GUI wymaga właściciela projektu. Wskazówki ścieżkowe mogą pomóc pokazać „plik zastąpiony”, ale nie mogą automatycznie nadać tożsamości ani zwiększyć praw.

Dla przyszłego uwierzytelnionego produktu: `(odcisk zweryfikowanego klucza wydawcy, podpisany namespace/identyfikator paczki)`, osobno `(digest wersji, numer wersji, epoka bezpieczeństwa)`. Podpis musi obejmować kanoniczny manifest produktu, listę plików i skróty, role wykonywalnych komponentów, zakres wydawcy, wersję i epokę. Tekst `autor` nie wystarcza. Jeden klucz release podpisujący wiele aplikacji nie daje sam z siebie rozróżnienia produktów. Potrzebne reguły delegowania kluczy wydawców, rotacji, unieważnienia, konfliktów identyfikatorów i aktualizacji offline. Obecny format podpisu BUR nie realizuje tego kontraktu.

| Zdarzenie | Proponowana decyzja |
|---|---|
| Identyczne bajty, inna nazwa/ścieżka | Ta sama polityka dokładnego obrazu; dotychczasowe zasady loadera i ochrony ścieżek nadal obowiązują. |
| Inne bajty bez podpisanego produktu | Nowa, nieznana tożsamość; nigdy automatyczne przywrócenie praw starej aplikacji. |
| Prawidłowa aktualizacja podpisanego produktu | Zachować ograniczenia produktu, osobno zweryfikować nową wersję/epokę i pułap manifestu; nie nadawać nowych praw poza bazą. |
| Podpis innego produktu pod starą nazwą | Inny produkt; brak dziedziczenia roli lub przywilejów. |
| Downgrade | Dokładny stary digest może mieć zachowaną politykę; produkt z epoką niższą od minimalnej jest odrzucany. Sam numer z niepodpisanego manifestu nie służy do tej decyzji. |
| Usunięcie i ponowna instalacja | Usunięcie pliku nie usuwa automatycznie restrykcji; oczyszczanie rekordów wymaga zaufanej operacji i limitu magazynu. |

## Zastosowanie przed pierwszą instrukcją

1. Loader pobiera i waliduje jeden bufor obrazu; istniejąca weryfikacja pochodzenia pozostaje obowiązkowa.
2. Resolver ustala dokładny digest i ewentualny zweryfikowany produkt. Nie korzysta z danych Ring 3 jako autorytatywnej tożsamości.
3. Odczytuje spójną rewizję ograniczonej tabeli polityk z RAM jądra. Brak lub błąd magazynu nie może cicho przywrócić zabronionych praw.
4. Tworzy istniejącą domenę/slot z maską trwałą, połączoną OR z ograniczeniami rodzica i istniejącymi obowiązkowymi ograniczeniami PZB; efektywne prawa nadal są bazą AND NOT maska. Nie można wystartować z luźną maską i „dopiero później” dosłać ograniczenia.
5. Dopiero po sukcesie wszystkich etapów procesu loader może publikować stan gotowości. Brak slotu domeny lub błąd polityki oznacza odmowę startu i zwykły cleanup zasobów. Brak potrzeby zmieniania mechanizmów Ring 3, PMM/VMM lub planisty.

Wymagany kontrakt wewnętrzny: `identyfikuj_obraz(bufor, wynik)`, `pobierz_polityke(tozsamosc, rewizja)`, `utworz_domene_z_polityka(...)`. To projekt nazw/interfejsów, nie obecne symbole. Potrzebne testy przerwań startu i zmiany globalnej rewizji polityk podczas ładowania. Obecny model potomków zachowuje domenę rodzica; polityka innego produktu potomnego może tylko dodać ograniczenia indywidualne/dziedziczone. Nie może odłączyć dziecka od ograniczeń rodzica.

Runtime 115 i zapis trwały muszą mieć odrębne wyniki. Nie wolno pokazać „zapisano na przyszłość” po samym sukcesie maski runtime. Należy zdecydować, czy trwała zmiana ma dotyczyć już działających niezależnych instancji produktu. Rezerwacje legacy mogą wstrzymać część takich mutacji; nie wolno ogłaszać sukcesu wszystkich instancji po częściowym zastosowaniu.

## Rzeczywiste gwarancje BSP2 i magazyn

`psf.cpp` jawnie opisuje brak journala. Przy flush zapisuje wiele bloków metadanych i danych, następnie wywołuje `Storage::partition_flush`; błąd wyłącza dalszy zapis trwały. Zmiana katalogu, bitmapy i inode nie stanowi jednej transakcji zasilaniowej. RAM-only może poprawnie przyjąć zapis bez trwałego nośnika. Zwrócenie sukcesu operacji RAM ani sama zmiana nazwy nie są dowodem trwałego zapisu. `psf_flush_cache()` i `psf_ostatni_flush_ok()` dają informację o próbie flush, ale nie journal ani uwierzytelnioną historię.

W istniejącym A/B aktualizacji oraz znacznikach instalacji są wzorce wielokrotnych kopii i flush. Nie dowodzą automatycznie odporności nowego pliku polityk na zerwanie zapisu katalogu/bitmapy BSP2. Nie przeprowadzono w tym etapie symulacji zaniku zasilania magazynu polityk, ponieważ magazyn nie istnieje.

Propozycja minimalnego magazynu: dwa uprzednio zaalokowane, stałej wielkości sloty, ograniczona liczba 256 rekordów, format wersjonowany z długościami, numerem generacji, CRC do wykrywania błędów i SHA-256 całej zawartości. Szacunkowo 256 rekordów po 256 B → 64 KiB/slot plus nagłówek; dwa sloty około 128 KiB. Limit jest propozycją do pomiaru, nie zaalokowaną strukturą etapu 4. Brak dynamicznego wzrostu, ścieżek lub opisów dokumentów w rekordach. Nie nadawać Tarczy ogólnego zapisu na potrzeby tego magazynu.

Kolejność projektu: zapisać nieaktywny slot → flush nośnika → ponowny odczyt i pełna walidacja → opublikować nową generację w RAM. Po restarcie wybrać najwyższą spójną generację, zachować starą kompletną kopię. Do wdrożenia trzeba zagwarantować, że zapis nowego slotu nie nadpisze starego przez wspólne bloki, aktualizację rozmiaru, alokatora lub katalogu. Zwykłe pliki BSP2 bez dodatkowego protokołu nie zapewniają jeszcze tej gwarancji; alternatywą jest jawnie wydzielony, zweryfikowany obszar nośnika. Decyzja o interfejsie transakcyjnym PSF lub takim obszarze jest blokadą architektoniczną, nie powodem osłabienia dzisiejszego audytu.

PZB chronionego magazynu i operacje wyłącznie jądrowe utrudniają modyfikację zwykłym aplikacjom. CRC/SHA bez sekretu nie uwierzytelniają danych przeciw napastnikowi mającemu bezpośredni zapis dysku. Nie należy przechowywać w zwykłym pliku klucza MAC i twierdzić, że to rozwiązuje atak offline. Bez osobnego zaufanego licznika monotonicznego atakujący może odtworzyć obie starsze poprawne kopie. Brak wykazanego takiego licznika w obecnej architekturze. Odporność na rollback offline pozostaje BLOCKED do decyzji o modelu zagrożeń i kotwicy zaufania; nie wymaga się tu wdrożenia TPM ani zmian bootloadera.

Uszkodzenie obu kopii: tryb bezpieczny, czytelny błąd i odmowa uruchamiania zarządzanych aplikacji do lokalnej procedury odzyskania. Nie formatować automatycznie. Odzyskanie i świadome wyzerowanie muszą przechodzić przez zaufany interfejs operatora, być logowane i nie udawać uwierzytelnienia człowieka. Rollback do wcześniejszej kopii musi być widoczny; utrata nowszego zakazu nie może być pomijana jako zwykłe „domyślne”.

## Decyzje i migracja

Wymagane decyzje właściciela: domyślne zachowanie nieznanego obrazu, tożsamość produktu i format podpisu paczki, rotacja wydawców, zabezpieczenie rollback, kontrakt trwałego zapisu i odzyskiwania, działające instancje produktu, zachowanie infrastruktury chronionej i limit magazynu. Nie wystarczy wybrać nazwy pliku konfiguracji.

Migracja: zachować runtime 113/115 oraz 112 v1/v2; dodać wersjonowane interfejsy trwałej polityki z własnym wynikiem trwałości. Zastane maski sesji nie są automatycznie zgodą na zapis trwały. Rejestr produktów musi być osobno sprawdzany kryptograficznie, a stare nazwy/ścieżki mogą być wyłącznie opisem. Weryfikacja wymaga testów podmiany tego samego bufora, błędnego wydawcy/produktu, aktualizacji/downgrade, wyczerpania, dwóch uszkodzonych kopii, błędów flush i zaniku zasilania na każdym etapie. Nic z tego nie jest deklaracją wdrożenia w etapie 4.
