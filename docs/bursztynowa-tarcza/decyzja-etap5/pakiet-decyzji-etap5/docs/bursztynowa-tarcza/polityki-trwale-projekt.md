# Etap 5 — trwała tożsamość aplikacji Bursztyn OS: pakiet decyzji architektonicznych

**2 grudnia 2026. Status: PROPOZYCJA DO PRZEGLĄDU. Implementacja etapu 5: NOT RUN. Zatwierdzenie architektury przez właściciela: OCZEKUJE.** Dokument nie upoważnia do implementacji. Etap 4 pozostaje **PARTIAL**, w tym dostępność zmian polityki przy żywych rezerwacjach legacy; Tarcza 1.0 nie jest ukończona, produkcja pozostaje BLOCKED według historycznego raportu. Nie wdrożono trwałego magazynu, nowego formatu aplikacji, kont ani integracji BRB.

Dokument dotyczy wspólnej architektury całego ekosystemu: BUR v1/v2, pakietów Cebula, programów spoza pakietów, usług, komponentów aplikacji i aktualizacji systemu. Tarcza jest klientem inspekcji i zarządzania tej architektury. Weryfikator i resolver jądra muszą rozwijać istniejące `podpis_paczki` i `tozsamosc_systemowa`, a ograniczenia — istniejące domeny PZB. Nie powstaje drugi system tożsamości lub egzekwowania praw.

Pełny pakiet i historia: [indeks decyzji](decyzja-etap5/README.md), [raport etapu 4](raport-etap4.md), [historyczny inwentarz etapu 4](dowody/etap4/inwentarz.json), [pomiary etapu 4](dowody/etap4/pomiary.md), [poprzednia wersja tego projektu](decyzja-etap5/polityki-trwale-projekt-etap4-historyczny.md). Wyniki etapu 4 są dowodami historycznymi jego zakresu, nie testami nieistniejącej implementacji etapu 5.

## 1. Stan zweryfikowany i korekty wcześniejszych założeń

Punkt odniesienia: `feature/tarcza`, HEAD `b7f8a60ad4b93f2c1aae98185ebe743a72a9d5cb`; drzewo czyste przed przeglądem. [Stan początkowy](decyzja-etap5/stan-poczatkowy.json) zawiera rozmiary i SHA-256 wszystkich 3490 śledzonych plików. Jest to stan bieżący, a nie dawny baseline `6879a9c…` z raportu etapu 4. Raport, testy i dowody etapu 4 pozostają bez edycji.

| Obszar i źródło | Rzeczywista implementacja | Konsekwencja dla projektu |
|---|---|---|
| [BUR v1](../../jadro/fs/loader.h), [BUR v2](../../jadro/fs/bur_v2.h) | v1: nagłówek 60 B; v2: 160 B, ABI, segmenty, relokacje, deklaracje praw i hint PZB; FNV-1a nagłówka | Format obrazu i kontrola uszkodzeń nie ustanawiają wydawcy ani produktu. Zachować oba ABI. |
| [Parser manifestu i loader](../../jadro/fs/loader.cpp) | `PakietManifest`: nazwa, autor, wersja, plik startowy, poziom i prawa; `opis.aplikacji` nie jest objęty obecnym podpisem BUR | Tekst wersji/autora, nawet przy podpisanym BUR, pozostaje nieautorytatywny. Nie dodawać uprawnień na podstawie nowej etykiety. |
| [Podpisy](../../jadro/fs/podpis_paczki.cpp), [tabela tożsamości](../../jadro/fs/tozsamosc_systemowa.h) | SHA-256 pełnych bajtów BUR; plik `.podpis` to 256 B RSA-2048/PKCS#1 v1.5, ten sam klucz release co OTA; tabela wiąże ścieżkę, rozmiar i digest; weryfikator ma fallback do podpisu release | Podpis jest poświadczeniem obrazu od tego klucza. Nie zawiera podpisanego produktu, komponentu ani roli systemowej. Ścieżka tabeli jest selektorem obecnej autoryzacji, nie uniwersalną tożsamością. |
| [BWS 10](../../jadro/bws/syscalls.cpp), [tablica startu](../../jadro/bws/uruchamianie_polityka.h) | Uprzywilejowane programy mają zestawy praw w jądrze; zwykły start używa manifestu z dodatkowymi bramkami PZB. Loader weryfikuje ten sam prywatny bufor, który mapuje | Zachować istniejące bramki i pułapy. Sama rejestracja produktu niczego nie nadaje. |
| Rola Tarczy w loaderze i BWS 115 | Zarządzanie wymaga bitu 12, dokładnego wbudowanego skrótu Tarczy, generacji, właściwej domeny i bramki operatora | Podpis innego programu release nie daje tej roli. Nie uogólniać tej silniejszej gwarancji na wszystkie starsze role systemowe. |
| [PZB](../../jadro/bws/pzb_domeny.h), [adapter](../../jadro/bws/pzb_domeny.cpp) | 16 slotów procesów/domen, PID 0 zarezerwowany; baza, maski własne/dziedziczone/domenowe, rewizja, epoka, bariera cleanup; 32 rezerwacje legacy | Brak osobnego trwałego źródła maski. Nie wystarczy wypełnić dzisiejszego `wlasne`, które można później zmienić. |
| [Delegacje](../../jadro/bws/pzb_delegacja.h), [IPC/SHM](../../jadro/bws/bws_nowoczesne.cpp) | 114 v2 i 116 dotyczą zweryfikowanego zakresu; completion zachowuje tryb oczekiwania. Nie ma ogólnego completion dla legacy ani dowolnej delegacji między domenami | Tożsamość produktu nie zastępuje PID/generacji/domeny/epoki. Zgodność produktu nie upoważnia do cudzego zakresu. |
| [AppIdentity](../../jadro/gui/app_identity.h), [ustawienia aplikacji](../../jadro/bws/ustawienia_aplikacji.h) | `AppIdentity` to stałe ścieżek do GUI/single-instance; identyfikator katalogu ustawień pochodzi z nazwy katalogu `.cebula` | Nazwy tych interfejsów nie są dowodem kryptograficznej tożsamości. Migracja katalogów danych jest osobnym problemem. |
| [Cebula](../07_ekosystem_i_formaty.md), [opis BSP2](../05_bursztynowy_system_plikow.md) | Działające pakiety to katalogi z BUR, manifestem i zasobami. Starszy opis nazywa Cebulę także archiwum i opisuje stary BUR | Nie znaleziono w przejrzanym drzewie wdrożonego kontraktu podpisanej tożsamości produktu/publisher PKI. Stare zapewnienie o eliminacji błędów konfiguracji nie jest dowodem bezpieczeństwa. |
| [OTA](../../jadro/aktualizacja/aktualizacja_format.h), [implementacja](../../jadro/aktualizacja/aktualizacja.cpp), [stan rozruchu](../../jadro/aktualizacja/aktualizacja_rozruch.h) | Podpisany kanoniczny wykaz wersji/hashów, weryfikacja pakietu, kontrola ścieżki aktualizacji, A/B; rekord rozruchu ma CRC32, mimo nazwy `rozruch_podpisz_rekord` | Mechanizm A/B nie jest rejestrem produktów ani zaufanym monotonicznym licznikiem antyrollback. |
| [BSP2/PSF](../../jadro/fs/psf.cpp), [warstwa Storage](../../jadro/fs/storage_format.cpp) | Brak journala; zapis wielu bloków metadanych i danych, następnie flush urządzenia; tryb RAM-only; część publicznych operacji zwraca sukces zmiany RAM mimo zignorowanego wyniku zapisu | Ani sukces BWS pliku, ani rename, ani odczyt z cache nie dowodzi trwałości transakcji polityki. |

Korekty projektu etapu 4: (1) produkt musi mieć stabilną linię wydawcy niezależną od aktualnego klucza podpisującego; (2) potrzebna jest trwała maska oddzielona od maski sesji; (3) kopiowanie bez metadanych nie może obchodzić polityki produktu; (4) nie wolno bezwarunkowo wracać do starszej poprawnej kopii po uszkodzeniu nowszej; (5) założenie o chronionych plikach trzeba oprzeć na obecnych BWS, nie komentarzu w starszym kodzie — `OchronaSciezek` chroni m.in. `/programy` przed zwykłymi procesami. Nie oznacza to ochrony przed wszystkimi usługami PZB 2/3 lub atakiem offline.

## 2. Osiem różnych tożsamości

| Pojęcie | Proponowana reprezentacja / źródło | Czego nie oznacza |
|---|---|---|
| Tożsamość wykonywalnego obrazu | `ImageId = (SHA256, rozmiar_u64, sha256(wszystkich_bajtow_BUR))`, przed relokacjami i inicjalizacją canary | Nie identyfikuje autora, produktu, danych wejściowych ani zachowania procesu. |
| Tożsamość produktu aplikacji | `ProductId = (PublisherId, kanoniczny_id_produktu)` z uwierzytelnionych metadanych | Nie pochodzi z nazwy pliku, katalogu, ikony lub niepodpisanego manifestu. |
| Tożsamość wydawcy | Stabilny identyfikator linii zaufania zakotwiczonej zatwierdzonym kluczem; osobne `SigningKeyId` dla klucza bieżącego | Odcisk dowolnego samopodpisanego klucza nie znaczy „wydawca zaufany”. Nie identyfikuje człowieka przy klawiaturze. |
| Wersja aplikacji | Podpisana epoka bezpieczeństwa i monotoniczny numer wydania; wersja tekstowa do wyświetlania, digest konkretnego wydania/komponentu | Ten sam `1.2` nie gwarantuje tych samych bajtów. Wersja z `opis.aplikacji` nie ustanawia ochrony downgrade. |
| Zaufana rola systemowa | Osobne upoważnienie kotwicy systemu: produkt + komponent + dopuszczona wersja/epoka/digest + pułap roli | Poprawny podpis wydawcy aplikacji nie daje prawa aktualizacji systemu, bitu 12 ani PZB 2. |
| Tożsamość instalacji | Rekord zaufanego instalatora: lokalny `InstallId`, produkt/obrazy, wersja, wolumin i lokalizacja jako wskazówki | Kopia katalogu i ponowna instalacja nie tworzą uprawnienia do zresetowania globalnej polityki produktu/obrazu. |
| Tożsamość procesu runtime | Istniejące `(PID, generacja)` i w razie eksportu kontekst sesji rozruchowej | Nie jest trwałym kluczem polityki. Inna generacja tego samego produktu nie przejmuje tokenu operatora/IPC. |
| Tożsamość domeny ograniczeń | Istniejący identyfikator domeny w sesji, skład członków, rewizja i epoka | Domena może zawierać różne produkty i workerów; nie jest rekordem produktu lub instalacji. |

Dodatkowo `ComponentId` określa podpisany element produktu (np. GUI/worker), a `SigningKeyId` — odcisk konkretnego klucza z algorytmem. Są to pola relacji, nie dziewiąty konkurencyjny system. Proces dostaje niezmienny wynik identyfikacji w sidecarze jądra związanym z generacją; zmiana pliku na dysku nie zmienia tożsamości już działających bajtów. Przy restarcie nie zachowuje się domen, PID ani tokenów.

Pierwszy profil polityk jest globalny dla instalacji OS, zgodnie z obecnym lokalnym operatorem. Nazwa katalogu `/uzytkownicy/<u>` nie ustanawia uwierzytelnionego użytkownika ani osobnego zakresu polityki. Polityki per konto, współdzielone urządzenia i synchronizacja między komputerami nie są wdrażane ani zakładane. `InstallId` aplikacji różni się od UUID magazynu polityk całej instalacji OS.

Rekomendowany `PublisherId` to odcisk kanonicznie zakodowanego klucza założycielskiego wraz z identyfikatorem schematu. Rotacja do nowego klucza wymaga podpisanego przez dotychczasowe upoważnienie przejścia i nowego dowodu posiadania; zachowuje `PublisherId`, zmienia `SigningKeyId`. Awaryjna rotacja po kompromitacji wymaga wyższej kotwicy zaufania lub jawnej lokalnej procedury właściciela. Nie akceptować zmiany wydawcy przez sam podpis nowego klucza. Odwołanie klucza blokuje nowe starty nim poświadczone, ale nie usuwa zapisanych zakazów produktu. Wszystkie te mechanizmy są projektowane, nie wdrożone.

## 3. Model zagrożeń, zaufanie i niezmienniki

Chronione wartości: trwałość intencji operatora ograniczającej aplikację, pochodzenie roli systemowej, brak chwilowego wykonania bez wymaganej maski, spójność audytu i możliwość bezpiecznego odzyskania. Napastnik może kontrolować zwykłą aplikację, własne pliki, tekst manifestu, nazwę/path, przygotować kopie i zmienione obrazy, dostarczać stare poprawnie podpisane wydania, usuwać metadane własnego pakietu, zalewać rejestr próbami, kończyć procesy i przekazywać legacy. Osobno rozpatruje się błędy I/O, przerwany zapis, utratę zasilania i odtworzenie starego dysku. Zaufany podpisany program również może być złośliwy; podpis nie jest testem bezpieczeństwa.

Bazowe TCB: uruchomione jądro, istniejące egzekwowanie PZB/Ring 3, weryfikator i zatwierdzone kotwice, zaufana ścieżka lokalnego operatora oraz przyszły broker instalacji/magazynu. Kompromitacja jądra lub usługi mającej surowy zapis całego dysku wykracza poza ochronę samych rekordów plikowych. Nie deklaruje się ochrony przed DMA, fizycznym przeprogramowaniem urządzenia, socjotechniką GUI ani pełnej izolacji przepływu informacji. Obecny lokalny operator nie jest uwierzytelnionym kontem człowieka; nie dodaje się haseł i kont.

Niezmienniki wymagane do późniejszej akceptacji:

1. **I1 — te same bajty:** digest, podpis, identyfikacja i mapowany obraz pochodzą z jednego prywatnego bufora loadera. Nie identyfikować przez ponowne czytanie ścieżki.
2. **I2 — identyfikacja nie nadaje praw:** wynik resolvera nie podnosi PZB, nie zwiększa praw bazowych i nie obchodzi bramek roli/rodzica. Podpisane deklaracje są najwyżej dodatkowym pułapem.
3. **I3 — zakazy składają się:** polityka obrazu, produktu, instalacji, dziecka i domeny nie może zostać osłabiona wyborem innego, mniej restrykcyjnego pasującego rekordu. Wyjątki przyznające prawa poza pułapem nie należą do pierwszej implementacji.
4. **I4 — przed pierwszą instrukcją:** albo proces zostaje opublikowany z pełnym obowiązującym zestawem ograniczeń, albo nie zostaje GOTOWY. Nie ma okna „start, a potem dosłanie polityki”.
5. **I5 — ciągłość:** rename/copy/reinstall, usunięcie podpisanej metadanej, downgrade lub rotacja klucza nie resetują znanego zakazu. Nieznany zmieniony obraz w trybie zarządzanym nie startuje bez decyzji.
6. **I6 — runtime nie kasuje trwałego zakazu:** 115 przywraca wyłącznie warstwę sesji; zmiana trwała ma oddzielną autoryzację, rewizję i wynik zapisu. Brak automatycznej migracji obecnych masek do trwałych rekordów.
7. **I7 — kompletność wyniku:** „trwale zapisano”, „zastosowano do startów” i „zastosowano do wszystkich żywych instancji” są odrębnymi twierdzeniami. `ZAJETY` i skutki cleanup pozostają widoczne.
8. **I8 — brak przywracania starych uprawnień delegowanych:** zmiana polityki trwale lub sesyjnie unieważnia odpowiednie epoki; restore nie wskrzesza tokenów, starych uchwytów ani completion.
9. **I9 — granice kosztów:** limity rozmiaru metadanych, rekordów, kluczy, startów oczekujących i stron odpowiedzi; brak alokacji, crypto i operacji FS w krytycznej ścieżce odmowy zwykłego BWS.
10. **I10 — uszkodzenie nie znaczy zgoda:** brak/błąd magazynu w trybie zarządzanym nie prowadzi do pustej tabeli zezwalającej. Nieznany format lub nieznane obowiązkowe flagi oznaczają bezpieczną odmowę.
11. **I11 — brak milczącego downgrade zaufania:** niepoprawne zadeklarowane podpisane metadane nie są ignorowane jako „zwykły niepodpisany program”. Konflikt uwierzytelnionych przypisań wymaga rozstrzygnięcia lub konserwatywnej odmowy.
12. **I12 — niezależne stany:** produkt/instalacja nie zastępuje transportowej generacji, domeny, epoki lub tożsamości operatora. Wyczerpanie licznika nie zawija tożsamości.

Podpis wydawcy nie potwierdza „aplikacja jest bezpieczna”. Suma SHA/CRC magazynu bez sekretu nie uwierzytelnia go przeciw edycji offline. Zgodność konceptu z niezmiennikami nie jest wynikiem testu kodu.

## 4. Wspólny resolver i uwierzytelnione metadane produktu

### 4.1. Obrazy bez uwierzytelnionego produktu

Identyfikacja dokładnym SHA-256 pełnego BUR jest wykonalna dla obecnego limitu pliku 128 MiB i wykorzystuje istniejący prymityw `podpis_sha256`. Nie haszować samego `.text`, obrazu po relokacji, skompresowanego bloba systemowego ani niepodpisanego manifestu. Długość i algorytm są częścią klucza; błąd kryptografii kończy start. Pomiar kosztu haszowania wszystkich rozmiarów nie został wykonany w tym przeglądzie.

„Bez uwierzytelnionego produktu” obejmuje także poprawny stary podpis release, który uwierzytelnia obraz, ale nie produkt. Nie oznacza to wyłączenia obecnych wymagań podpisu: standardowy start spoza systemowych katalogów nadal go wymaga. SHA identyfikuje również obecne obrazy systemowe niekorzystające z zewnętrznego `.podpis`.

Samo przypisanie zakazu H1 nie powstrzyma zmodyfikowanej binarki H2: zmiana nieistotnego bajtu wystarcza do nowego hasha. Rekomendowany **tryb zarządzany** odmawia startu nieznanej tożsamości do jawnego dopuszczenia przez operatora. Dopuszczenie potwierdza konkretny obraz lub uwierzytelniony produkt i nie znosi wymogu poprawnego formatu/podpisu. Sama redukcja czterech praw zamiast odmowy nie jest równoważną kwarantanną: pozostają inne kanały i interpretacja danych przez usługi. Opcjonalny tryb zgodności z permisywnymi nieznanymi obrazami musi jawnie mieć słabszą gwarancję ciągłości; nie może być reklamowany jako ochrona przed podmianą H1→H2. Decyzja o trybie jest otwarta.

### 4.2. Produkt podpisany

Propozycja rozwija Cebulę przez wersjonowane, podpisane metadane tożsamości obok niezmienionego BUR. To rozszerzenie kontraktu pakietu, **nie nowy format wykonywalny**; nazwa pliku, kodowanie i wdrożenie wymagają zatwierdzenia. Stary `opis.aplikacji` zachowuje czytelność, lecz jego pola nie mogą nadpisać uwierzytelnionych danych. Minimalny podpisany dokument zawiera:

- typ protokołu i wersję schematu, identyfikator algorytmów oraz jednoznaczny kontekst podpisu, np. `BURSZTYN:CEBULA:IDENTITY:1`;
- `PublisherId`, `SigningKeyId`, kanoniczny `ProductId`, identyfikatory komponentów i ich zadeklarowane przeznaczenie;
- epokę bezpieczeństwa, monotoniczny numer wydania, tekst wersji, architekturę i ABI;
- dokładną listę komponentów i zasobów istotnych dla bezpieczeństwa: względna kanoniczna ścieżka, rozmiar, digest; kompletność listy i sposób traktowania dodatkowych plików;
- pułap deklarowanych praw i wymagania kompatybilności; osobne odwołanie do systemowego upoważnienia roli, jeżeli istnieje;
- podpis oraz ograniczone poświadczenia delegowania klucza w przestrzeni danego wydawcy/produktu.

Rekomendowane kodowanie kanoniczne: proste pola binarne z długościami i little-endian, posortowane jednoznacznie, bez duplikatów, aliasów ścieżek i niejawnej normalizacji Unicode. Identyfikator produktu: ograniczony alfabet ASCII (np. małe litery, cyfry, kropka, myślnik), jawna długość do 96 B; nazwa dla człowieka osobno. Alternatywa: ścisły kanoniczny tekst z parserem o identycznych zasadach. Nie podpisywać zależnego od kolejności/whitespace dowolnego parsera `opis.aplikacji`. Limit roboczy dokumentu 16 KiB, 64 wpisy komponentów/zasobów i 4 ogniwa delegacji jest propozycją profilu, nie obecnym ABI. Większe pakiety wymagają odrębnego pomiaru lub podpisanego indeksu, nie cichego obcięcia listy.

Weryfikacja ma przejść od zaufanej kotwicy przez dozwolony zakres klucza do konkretnego produktu, komponentu i digestu. Identyfikator wpisany przez samego wydawcę nie daje mu cudzego namespace. Używać obecnego zaplecza mbedTLS; wybór algorytmu przyszłego podpisu, parametrów i profilu kluczy jest decyzją architektoniczną, nie pretekstem do wymiany crypto w tym zadaniu. Bieżące RSA-2048 zachowuje kompatybilność starych podpisów; nie jest automatycznie zatwierdzonym profilem na całe przyszłe PKI.

Podpis listy zasobów nie zabezpiecza późniejszego odczytu pliku, który można zmienić po weryfikacji. Zasoby wpływające na rolę, kod wtyczki lub interpretację zaufanej konfiguracji muszą pochodzić ze zweryfikowanej, chronionej instalacji albo być sprawdzane przy użyciu zgodnie z kontraktem komponentu. Zwykłe dokumenty i dane użytkownika pozostają danymi. Do czasu zapewnienia tego kontraktu tożsamość BUR opisuje wyłącznie obraz, a nie integralność całego zachowania pakietu. Cache weryfikacji nie może być autorytatywny po samej ścieżce/mtime; musi wiązać niezmienne bajty lub sprawdzaną generację chronionego obiektu i rewizję zaufania.

Dokumenty produktu, upoważnienia roli i wykazy aktualizacji muszą mieć różne konteksty podpisu i zakresy kluczy. Jeden klucz może początkowo występować w kilku jawnie dopuszczonych zakresach, ale poprawny podpis BUR/OTA nie może być parsowany jako nadanie roli albo produktu. Nie wprowadzać drugiego weryfikatora o innych regułach.

### 4.3. Usunięcie metadanych, kopiowanie i konflikty

Przy pierwszej poprawnej weryfikacji zaufany broker utrwala relację `ImageId → ProductId/ComponentId/wydanie`, w tej samej generacji rejestru co dopuszczenie. Kopia tych samych bajtów bez sidecara zachowuje znane zakazy produktu dzięki relacji w chronionym rejestrze. Jeżeli relacji nie ma, obraz jest nieznany; w trybie zarządzanym odmawia startu. Jeśli utrwalenie relacji jest niemożliwe, nie uruchamiać obrazu w trybie zakładającym trwałą ciągłość.

Dla tego samego digestu znanego wcześniej jako samodzielny obraz nie wolno ominąć późniejszej polityki produktu, wybierając starsze dopuszczenie obrazu. Obowiązuje suma zakazów dokładnego obrazu i wszystkich zachowanych autorytatywnych powiązań wymagających zastosowania. Metadane z inną nazwą produktu nie kasują istniejących zakazów. Zaufany transfer produktu między wydawcami wymaga jawnego mostu ciągłości i zachowania obu ograniczeń do zakończenia migracji.

Identyczne uniwersalne binaria mogą być prawidłowo składnikiem kilku produktów. Dla podpisanego, jednoznacznego kontekstu instalatora można wskazać komponent, ale nie wolno tym znieść zakazów dokładnego obrazu. Dla luźnej kopii z wieloma powiązaniami rekomendowana odmowa `TOZSAMOSC_NIEJEDNOZNACZNA`, zamiast wyboru pierwszego/najbardziej liberalnego produktu. Alternatywa sumy wszystkich zakazów jest bezpieczna dla praw, lecz może nadmiernie ograniczać wspólne komponenty; wymaga decyzji właściciela. Nie wolno nadawać roli systemowej luźnej kopii tylko z relacji digest→produkt.

Wyrejestrowanie instalacji nie usuwa relacji bezpieczeństwa, zakazu ani minimalnej epoki produktu. Kompaktowanie rekordów nie może umożliwiać powrotu do „nieznane = dozwolone”. Przy skończonym magazynie granica jest jawna: brak miejsca blokuje nowe dopuszczenia/instalacje, a nie wypiera najstarszy zakaz. Nie da się utrzymać nieskończonej historii przy skończonej pojemności.

## 5. Proponowane struktury danych i limity

Poniższe struktury są pseudokodem kontraktu, nie dodanymi nagłówkami ani przydzielonym ABI BWS. Nie serializować surowych struktur C++ z paddingiem/wskaźnikami.

```text
ImageId { algorithm:u32=SHA256, reserved:u32=0, size:u64, digest:byte[32] }
Publisher { stable_id:byte[32], signing_key_id:byte[32], scope, trust_revision,
            rotation_sequence, revoked, evidence_digest }
Product { publisher_id:byte[32], product_name:ascii[1..96] }
Release { product_key:byte[32], epoch:u64, release_sequence:u64,
          identity_document_digest:byte[32], component_id }
Installation { install_id:byte[16], product_key, release_ref, volume_ref,
               locator_hint, install_revision, state }
RuntimeIdentity { pid:u32, generation:u64, image_ref, product_ref?, component_ref?,
                  install_ref?, role_grant_ref?, trust_revision, policy_revision }
```

Klucze stałej długości do indeksów: `image_key = SHA256("BURSZTYN:IMAGE:1" || le64(size) || digest)` oraz `product_key = SHA256("BURSZTYN:PRODUCT:1" || PublisherId || le32(name_length) || name)`. To osobne etykiety haszowania z jednoznacznymi granicami, nie zamiana SHA obrazu na nazwę. Weryfikowane kanoniczne preimage trzeba zachować w ograniczonym rejestrze/weryfikowanym dokumencie, aby wyjaśnić decyzję i nie utożsamiać różnych typów kluczy. Same hashe nie poświadczają pochodzenia.

Proponowana koperta rekordu polityki, **256 B na dysku**, jawne offsety do późniejszego zatwierdzenia:

| Offset | Rozmiar | Pole |
|---:|---:|---|
| 0 | 2 | typ rekordu (polityka obrazu/produktu/instalacji, dopuszczenie, powiązanie, odwołanie) |
| 2 | 2 | flagi znane schematowi |
| 4 | 4 | długość = 256 |
| 8 | 32 | klucz podmiotu |
| 40 | 8 | rewizja rekordu |
| 48 | 8 | maska zakazów (dla rekordów polityki) |
| 56 | 8 | minimalna epoka bezpieczeństwa |
| 64 | 8 | minimalny numer wydania w tej epoce |
| 72 | 4 | decyzja uruchomienia: odmowa / dopuszczony znany podmiot |
| 76 | 4 | rodzaj źródła/proweniencji |
| 80 | 32 | klucz relacji/digest dowodu, znaczenie zależne od typu |
| 112 | 144 | ściśle typowany payload lub zera; nie dowolne uprawnienia |

Typy relacji, odwołań i dopuszczeń wymagają osobnych walidatorów payload; pole maski w rekordzie niepolityki musi być zerem. Nie kodować sekretów, dokumentów użytkownika, tokenów operatora ani uchwytów IPC. Interfejs prezentacji powinien umieć zwrócić dokładne ImageId i kanoniczny ProductId, a nie wyłącznie hash klucza indeksu.

Slot magazynu: nagłówek 512 B (`magic`, schemat, długości, typ profilu, generacja, UUID magazynu, wymagane możliwości czytnika, liczba rekordów, CRC nagłówka, SHA-256 kanonicznej treści, zarezerwowane zera), następnie ograniczona tablica rekordów. Generacje 64-bit bez zawijania. Limit początkowy do pomiaru: **256 rekordów łącznie** dla zakazów, dopuszczeń i relacji; `512 + 256×256 = 66048 B`, po wyrównaniu do 4 KiB **69632 B (68 KiB)** na slot, dwa sloty **136 KiB**. Dawne „około 128 KiB” nie obejmowało wyrównania i nagłówków.

Nie zakładać, że 256 rekordów wystarczy całemu ekosystemowi: jeden produkt z wieloma wersjami i komponentami zużywa wiele relacji. Profil pojemności, polityka compact/tombstone i limity wydawców/instalacji wymagają pomiaru przed wdrożeniem. Przykładowe górne limity robocze: 32 wydawców, 64 instalacje, 16 sidecarów runtime, jedna operacja trwałego zapisu i ograniczona kolejka odpytań; nie mnożyć pełnych buforów na proces/klienta. Wzrost pojemności odbywa się przez zatwierdzony profil z obsługą migracji, nie przez automatyczny przyrost lub wyparcie zakazu.

## 6. Zachowanie przy zmianach i aktualizacjach aplikacji

| Zdarzenie | Proponowane zachowanie w trybie zarządzanym |
|---|---|
| Rename/move tych samych bajtów | Ta sama polityka obrazu i znanych powiązań; lokalizacja instalacji może wymagać aktualizacji przez brokera. Obecna ochrona ścieżek i wymogi podpisów nadal obowiązują, więc przeniesienie nie musi oznaczać dozwolonego startu. |
| Kopia BUR lub całego katalogu | Globalny zakaz produktu/obrazu nadal obowiązuje. Nieznany `InstallId` nie przyznaje praw. Rola systemowa wymaga odrębnego upoważnienia i dozwolonego kontekstu startu. |
| Zmiana jednego bajtu BUR | Nowy ImageId; podpis starego obrazu nie pasuje. Bez poprawnego nowego dowodu lub jawnego dopuszczenia — odmowa, a nie pusta polityka. |
| Zmiana samego niepodpisanego manifestu | Nie zmienia produktu. Pułapy i role nie rosną; konflikt z uwierzytelnionym manifestem/komponentem jest błędem. |
| Podmiana pod tą samą nazwą przez inny produkt/wydawcę | Nowa tożsamość; starej roli i dopuszczenia nie dziedziczy. Zaufana instalacja wymaga jawnej operacji zastąpienia; ścieżka służy wykryciu podejrzanej podmiany, nie nadaniu starego ID. |
| Prawidłowa podpisana aktualizacja produktu | Zachować zakazy produktu, dodać relację nowych digestów; sprawdzić klucz, scope, epokę, numer wydania, ABI i pułap. Nowe prawa nie wynikają automatycznie z zaufania produktowi. |
| Zmieniony niepodpisany produkt „aktualizuje się” | Nie ma kryptograficznego dowodu ciągłości. Operator może jawnie powiązać H2 z lokalną grupą polityki H1, ale to lokalna decyzja, bez nadawania statusu podpisanego produktu lub wydawcy. Domyślnie H2 nieznany. |
| Downgrade do starego podpisanego wydania | Polityka produktu i stare zakazy obrazu pozostają; wersja poniżej minimum epoka/numer wydania — odmowa. Numer tekstowy nie jest kryterium. |
| Reinstall po odinstalowaniu | Przywrócić znaną politykę produktu/obrazu; nowa instalacja nie usuwa tombstone ani minimalnej wersji. Reset polityki wymaga osobnego działania operatora. |
| Rotacja/unieważnienie klucza | Ciągłość wymaga zaufanego łańcucha; odwołanie blokuje nowe starty bez usuwania zakazów. Offline bez nowych informacji nie da się wykryć jeszcze nieotrzymanego odwołania. |
| Wymiana pliku przy żywym procesie | Żywy proces zachowuje stare ImageId/wydanie; nowe uruchomienie weryfikuje nowe bajty. Nie przepinać sidecara żywego procesu na nowy plik. |
| Równoległe wydania produktu | Polityka produktu obejmuje oba; osobne zakazy obrazów mogą tylko zaostrzyć. Stabilny/kanał testowy nie omija polityki przez zmianę nazwy, chyba że właściciel jawnie zatwierdzi różne produkty. |

Dla produktu podpisanego „znany” nie znaczy „dowolnie nowa wersja zawsze dopuszczona”. Rekomendacja: automatyczna ciągłość **zakazów**, a dopuszczanie nowych wersji tylko w zatwierdzonym kanale/zakresie wydawcy i pułapie; wzrost pułapu lub zmiana roli wymaga zgody. Ujawniona kompromitacja wydawcy blokuje kolejne wydania mimo poprawnego podpisu. Polityka wersji i zasady aktualizacji offline wymagają decyzji właściciela.

Aktualizator musi zweryfikować kompletny staging, a przed jego aktywacją utrwalić związki tożsamości i zabezpieczyć start równoległych/pośrednich stanów. Nie uznawać samego skopiowania BUR+manifest za transakcję instalacji. Po restarcie niedokończona instalacja ma stan oczekujący/niespójny i nie jest dopuszczona. Nie trzeba zmieniać BUR, lecz potrzebne są nowe kontrakty brokera i magazynu; ich wdrożenie czeka na decyzję.

## 7. Egzekwowanie przed pierwszą instrukcją i zachowanie PZB

Obecny loader rezerwuje slot, inicjalizuje PZB, wczytuje prywatny bufor BUR, weryfikuje pochodzenie, przygotowuje proces i publikuje `PROCES_GOTOWY` przez store RELEASE. Przyszła integracja ma rozbudować przygotowanie i końcową walidację, bez zmian wnętrza planisty, PMM/VMM, tablic stron czy mechanizmów Ring 3.

Proponowana sekwencja:

1. Zaufany kod kopiuje żądanie startu i rezerwuje zablokowany slot. Wczytuje pojedynczy, kompletny BUR do prywatnego bufora. Zachowuje dzisiejszą walidację v1/v2 i wymagania podpisu.
2. Weryfikator wylicza ImageId, dowód produktu/komponentu i ewentualne upoważnienie roli nad tymi samymi bajtami. Powiązanie dowodu metadanych z digestem BUR zabezpiecza przed podmianą między odczytami. Metadane też muszą mieć prywatną spójną kopię; nie ufać ich późniejszemu ponownemu odczytowi.
3. Resolver pod jedną logiczną rewizją pobiera stan zaufania, dopuszczenie, powiązania, minimalne wersje i polityki. Odczyt startowy używa ograniczonej tabeli w RAM przygotowanej przed startem zarządzanych aplikacji; nie czyta plików polityk w każdym BWS. Przy brakującym lub uszkodzonym magazynie — tryb odzyskiwania.
4. Z istniejących reguł startu ustala nieprzekraczalną bazę praw i PZB. Obecne manifesty nadal są deklaracją, a podwyższona rola wymaga odpowiedniej bramki. Dla podpisanego pakietu zweryfikowany pułap dodatkowo ogranicza bazę. Deklaracja BUR v2 żądająca praw ponad dopuszczony pułap ma być odrzucona, nie podnoszona do swoich wymagań.
5. Sidecar generacji procesu otrzymuje niezmienne referencje tożsamości i **oddzielną trwałą maskę**. Tworzenie niezależnej domeny albo wejście dziecka do istniejącej domeny zachowuje dzisiejsze reguły. Ograniczenia dziecka dodaje się do jego warstwy trwałej; nie rozdziela to automatycznie domeny rodzica.
6. Po operacjach mogących oddać CPU ponownie sprawdza się generację, rodzica, członkostwo/barierę domeny, rewizje polityki/zaufania i tożsamość zarezerwowanego slotu. Końcowa publikacja ograniczeń i GOTOWY musi być bez yield. Jeśli rewizja się zmieniła — ograniczona liczba ponowień albo jawne `NIEAKTUALNE`; nigdy start ze starą, luźniejszą maską.
7. Każdy błąd przed GOTOWY zwalnia wszystkie rezerwacje i istniejące zasoby zgodnie z kontraktem loadera. Nie dodawać osobnej ścieżki mapowania lub wyjątków dla Tarczy.

Proponowane składanie:

```text
B = prawa bazowe ustalone przez dotychczasowe bramki loadera/PZB/rodzica/roli
T = zakazy obrazu | produktu | instalacji | profilu nieznanych
R = maska sesyjna procesu
H = utrwalony zakaz odziedziczony przy starcie od rodzica
D = maska domeny | przejsciowa bariera cleanup
E = B & ~(T | R | H | D)
wynik = istniejaca_walidacja_PZB_i_delegowanego_kontekstu(E)
```

B nie rośnie przy „Przywróć”. Istniejące obowiązkowe reguły PZB, ochrony obiektów i kontekstu delegacji nadal działają poza samym równaniem maski. Pierwszy profil trwałych zakazów obejmuje te same cztery kategorie co etap 4: sieć, odczyt, zapis, własne ustawienia. Polityka startu może odmówić uruchomienia, lecz nie nadaje dodatkowych kategorii praw.

Wymagana zmiana modelu PZB: oddzielić `T` od istniejącego modyfikowalnego `wlasne` i wskazać źródła w inspekcji. Aktualizacja trwałej polityki żywego procesu musi mieć własną kontrolowaną ścieżkę, wraz z unieważnieniem epoki i cleanup. 115 nadal zmienia wyłącznie warstwę sesji; dotychczasowe ABI może dalej zwracać efektywną maskę, a nowa wersja inspekcji rozdzieli składniki. Dzisiejszy brak pola `T` jest zależnością implementacyjną, nie dowodem, że zapis do pliku wystarczy.

Wspólna domena z różnymi produktami: dziecko nie może odłączyć się od zakazów domeny/rodzica. Jego własna polityka produktu nie powinna bezwarunkowo stać się maską całej domeny, bo zmieniłaby prawa obcych członków. Musi natomiast propagować się jako odziedziczone minimum do jego potomków. Przy ograniczaniu rodzica po starcie potomków trzeba objąć istniejące zależne generacje albo jawnie zgłosić stan częściowy. Ustalenie zakresu „wszystkie instancje produktu” wymaga snapshotu generacji i walidacji po każdym cleanup, a nie listy PID bez generacji.

Start przez wszystkie wejścia — pulpit, BWS 10, powłokę, usługę, worker, BWS 101 i start jądrowy — musi przechodzić przez wspólny resolver. Trzeba też kontrolować aktywację istniejącej instancji: dzisiejszy forwarding argumentu może ominąć nowe wczytanie obrazu, dlatego należy sprawdzić tożsamość i aktualny stan odbiorcy zapisany w sidecarze. Wymiana pliku na nową wersję nie może spowodować dostarczenia nowego zlecenia starej instancji wyłącznie po zgodności ścieżki. Zgodność bieżącego single-instance z nową tożsamością trzeba rozstrzygnąć jawnie; brak bezpiecznej zgodności oznacza odmowę przekazania, nie automatyczne zakończenie procesu.

Podpisany interpreter, przeglądarka, host wtyczek lub inna usługa uruchamiająca treści nie zamienia tych treści w uwierzytelniony natywny produkt. Ten etap identyfikuje BUR i podpisane składniki pakietu; polityki skryptów/wtyczek i pochodzenia dokumentów wymagają późniejszego projektu na tej samej architekturze. Nie deklarować kompletnej kontroli przepływu danych.

## 8. Rezerwacje legacy, delegacje i ograniczenia transportu

Status etapu 4 pozostaje **PARTIAL**. Żywe źródło może utrzymywać rezerwację do długo żyjącej domeny odbiorcy przez argument forwarding lub pobranie typowanych ścieżek schowka. Powtórzenia do tego samego odbiorcy są scalane; potomkowie i dalsze przekazania mogą przedłużać retencję. Są 32 wpisy, a wyczerpanie powoduje bezpieczne odrzucenie przekazania. Usunięcie martwego źródła sprząta jego rezerwacje, ale nie jest protokołem końca pracy żywego źródła. Nie zmieniono tej implementacji.

Ograniczenia zastosowane od startu zmniejszają problem: źródło nie wykonuje wcześniej operacji delegującej wymagającej zabronionego prawa, więc dla takiego prawa nie powstaje nowa rezerwacja. Nie dowodzi to usunięcia wszystkich rezerwacji: pozostałe dozwolone kategorie i długo żyjące istniejące procesy nadal mogą je tworzyć. Nowa instancja z trwałą maską nie dowodzi, że wcześniej uruchomiona instancja/jej odbiorca utraciły zasoby.

Przykład: proces A bez zakazu przekazał pracę domenie pulpitu B; operator zapisuje trwały zakaz sieci dla produktu A. Nowe starty A można blokować/ograniczać, lecz zmiana już żywej domeny A może nadal zwrócić ZAJETY. Interfejs ma pokazać „zapisano dla nowych startów; żywa domena A niezmieniona, blokuje B” i nie ogłaszać pełnego cofnięcia. Wybranie tylko „następne starty” musi być jawnym zakresem potwierdzenia. Brak automatycznego zabijania B, czyszczenia rezerwacji timeoutem ani przyjmowania deklaracji zwykłego odbiorcy.

BWS 114 v2 i 116 pozostają istniejącym mechanizmem zakresu; obecny IPC odrzuca m.in. nieobsługiwaną obcą domenę i samonadanie, a po 116 zasoby nie wracają bez nowego ważnego zakresu. Trwały produkt nie upoważnia do obsługi starego zlecenia. Rozszerzenie dla zaufanego brokera między domenami wymaga osobnego, późniejszego zatwierdzenia i egzekwowanej revokacji; nie jest częścią samej tożsamości etapu 5.

Transportowe IPC i SHM kodują 32-bitową generację w górnej połowie uchwytu; inkrementacja pomija zero, lecz nie zamyka ścieżki przy pełnym obrocie. To znane ograniczenie po 2^32 cyklach, odmienne od 64-bitowej generacji procesu i tokenu zakresu. Nie wolno używać takiego uchwytu jako trwałego ID, poświadczenia produktu ani dowodu ważności operacji instalatora. Broker po każdej granicy transportu ponownie wiąże żądanie z PID/generacją, uprawnioną rolą, boot-session, własnym niepowtarzanym w sesji identyfikatorem operacji, rewizją i kanonicznym digestem żądania. Powrót starej odpowiedzi nie nadaje prawa publikacji; klient odczytuje autorytatywny wynik z jądra.

Nie daje to dowodu globalnego braku aliasowania transportu. Docelowe zamykanie IPC/SHM po wyczerpaniu generacji wymaga oddzielnego utwardzenia i testów; nie projektuje się tu całego transportu. Trwałe API nie może zależeć wyłącznie od uchwytu SHM nawet przed takim utwardzeniem. Dla nowych krytycznych mutacji preferować skopiowane, małe żądanie BWS zamiast przekazywania autoryzacji przez pamięć współdzieloną.

## 9. Trwałość, ochrona i odzyskiwanie na BSP2

### 9.1. Co zapewnia aktualny kod

`bsp_zapisz_zmiany` w `psf.cpp` ma dwa przebiegi: zapis całych metadanych plus brudnego cache danych albo zapis listy brudnych bloków; na końcu `Storage::partition_flush` deleguje do `BlockDevice::flush`. Gdy zapis się nie powiedzie, dalszy zapis trwały jest wyłączany. Przy braku dysku tryb RAM-only może poprawnie zwrócić sukces flush dla danych nietrwałych. `psf_zapis_trwaly_aktywny` i `psf_ostatni_flush_ok` są sygnałami diagnostycznymi, nie protokołem commit.

`psf_porzuc_czyste_bloki_cache` pomaga wymusić odczyt danych z nośnika po flush, ale nie porzuca metadanych RAM i nie rekonstruuje całej operacji z dysku. `psf_lba_bloku_pliku` jest diagnostycznym odczytem mapowania — nie kontraktem rezerwacji, pinowania, blokady rename/unlink i spójności dwóch slotów. Same nazwy tych funkcji nie realizują brakującego magazynu.

Nie znaleziono journala, gwarancji transakcji obejmującej inode/bitmapę/katalog/dane ani udowodnionej atomowości sektora przy utracie zasilania. Ścieżka AHCI dobiera polecenie flush z możliwości dysku; sukces sterownika jest konieczny, ale fizyczna trwałość nadal zależy od uczciwego wykonania polecenia przez urządzenie. `rename(temp, final)` nie rozwiązuje niezależnych zapisów metadanych. Publiczna operacja plikowa może zmienić RAM i zwrócić sukces mimo nieudanego flush; BWS persistent musi mieć silniejszy kontrakt.

### 9.2. Preferowany kierunek bez zmiany formatu dysku

**Rekomendacja warunkowa:** przygotowane przy zaufanej instalacji dwa pliki o stałym rozmiarze i rozłącznych blokach na istniejącym BSP2; bez zmiany formatu BSP2. Potrzebny nowy, wąski kontrakt PSF dla chronionego, zarezerwowanego obiektu: stabilne rozmiary i extenty, zakaz zwykłego truncate/unlink/move, zapis nieaktywnej kopii bez alokacji, modyfikowania katalogu/rozmiaru i nadpisania aktywnej kopii. Pinowanie musi być odtwarzalne i weryfikowane po restarcie, a nie tylko trzymane w RAM. Błąd wspólnych metadanych dwóch plików musi przechodzić do odzyskiwania.

To nie istnieje w obecnym API; bez dowodu kontraktu **trwały zapis polityk jest BLOCKED**. Nie wystarczy wywołać `psf_lba_bloku_pliku` i zacząć pisać do losowo odczytanego LBA. Bezpośredni zapis blokowy bez spójności cache/PSF może uszkodzić system plików. Proponowany kontrakt i jego testy muszą uzyskać zatwierdzenie przed zmianą PSF. Nie jest wymagane wdrożenie journala całego BSP2.

Chronione miejsce logiczne można umieścić pod `/system`, ale ochrona nie może polegać wyłącznie na obecnym rozróżnieniu PZB 4/5. Wymagane wyłączne prawo brokera/jądra do właściwych obiektów i wszystkich operacji mutujących, także kopiowania/przenoszenia/usuwania drzewa i wyższego katalogu. Zaufany updater nie powinien móc przypadkowo nadpisać polityk ogólną instalacją `/system`. Tarcza otrzymuje tylko wąski interfejs zarządzania, bez ogólnego prawa zapisu dla eksportu lub magazynu. Nie projektuje się nowej bazy kont.

Alternatywa: obszar poza BSP2 wymaga jawnego zatwierdzenia właściciela, mapy nośnika, integracji instalatora i ochrony przed formatowaniem/OTA; nie wolno uznać go za „wolne sektory” ani użyć miejsc rekordów rozruchu BRB/GRUB. Zmiana formatu BSP2, nowa partycja lub kotwica sprzętowa nie są autoryzowane w tym przeglądzie.

### 9.3. Protokół zapisu i niepewny wynik

Projektowany automat: `NIEAKTYWNY → PRZYGOTOWANY → ZAPIS_W_TOKU → ODCZYT_Z_NOSNIKA → ZWERYFIKOWANY → OPUBLIKOWANY`. Żądanie wiąże oczekiwaną generację magazynu i digest całej nowej treści. Jedna operacja commit naraz, bez trzymania blokady nieprzerywalnej przez I/O.

1. Zablokować konkurencyjny commit i odczytać znaną zdrową generację. Zweryfikować pełną treść oraz wszystkie referencje do dopuszczeń, relacji i minimalnych wersji. Brak miejsca lub przepełnienie — odmowa przed zapisem.
2. Zapisać nieaktywny slot bez modyfikacji aktywnego. Nie usuwać ani nie skracać poprzedniej kopii. Wymaga to kontraktu z §9.2.
3. Wykonać sprawdzony flush urządzenia i niezależny odczyt całego slotu z nośnika; zweryfikować nagłówek, hash, rekordy i generację. Odczyt z tego samego cache nie jest dowodem.
4. W krótkiej sekcji bez yield opublikować nową rewizję RAM i wynik operacji, odblokować starty czekające na spójność. Potwierdzenie `ZAPIS_TRWALY_OK` wydawać dopiero po spełnieniu zatwierdzonego kontraktu trwałości.
5. Błąd po rozpoczęciu I/O może oznaczać **nieznany wynik trwały**: część lub całość nowego slotu mogła dotrzeć do dysku mimo braku potwierdzenia. Oznaczyć magazyn jako wymagający ponownej walidacji, wstrzymać nowe zarządzane starty; identyfikator operacji służy do sprawdzenia wyniku, nie do ślepego ponowienia rozluźnienia polityki.

Starty i zmiany globalne wymagają bariery logicznej: start przygotowany na starej rewizji musi ponowić resolution przed GOTOWY; podczas niepewnego commitu nie może opublikować się z rozluźnioną maską. Nie wykonywać disk I/O z IRQ wyłączonymi. Reguły dla jednego CPU nie stanowią gotowej synchronizacji SMP.

Nie da się uczciwie nazwać commit-u dysku i cofnięcia zasobów wszystkich procesów jedną atomową transakcją. Rekomendacja zakresów API: najpierw zatwierdzony zapis **dla następnych startów**, potem osobno każda żywa domena, z tokenem obejmującym wybrany zakres. Zwrócić listę sukcesów, ZAJETY i skutków cleanup. Rozluźnienie trwałej polityki nie usuwa masek sesji ani odziedziczonych, nie przywraca uchwytów i nie wznawia starych delegacji. Zapis trwały nie powinien niejawnie zależeć od zakończenia obcej legacy rezerwacji.

Jeżeli utrwalony zakaz jest na dysku, a procesy nadal korzystają ze starej maski z powodu rezerwacji, stan ten ma być jawny także po ponownym otwarciu Tarczy. Nie wystarczy jednorazowy toast. Dopuszczone działanie to nowy ograniczony start po zakończeniu starych domen albo osobno potwierdzona zmiana ich runtime; brak automatycznego restartu. Częściowy sukces nie może być zamieniony na całkowitą porażkę dysku ani na pełny sukces egzekwowania.

### 9.4. Awaria, rollback i recovery

| Stan | Wymagane zachowanie projektu |
|---|---|
| Obie kopie poprawne, spójne, kolejne generacje | Wybrać najnowszą kompletną generację; zdiagnozować poprzednią. Nieporównywalne profile/UUID lub konflikt tej samej generacji — recovery. |
| Przerwanie zapisu nieaktywnego slotu | Poprzedni slot pozostaje nienadpisany; nie ogłaszać nowej polityki jako zapisanej. Odtworzenie wymaga oceny kompletności i stanu zdegradowanego. |
| Jedna kopia uszkodzona lub brakująca | Nie wracać milcząco do starej liberalnej polityki. Tryb zdegradowany, blokada nowych zarządzanych startów i jawna procedura operatora. |
| Obie kopie uszkodzone/brak magazynu w trybie zarządzanym | Recovery, bez automatycznego formatowania lub pustej polityki. |
| Pełny dysk/inode/tabela rekordów, limit kluczy/powiązań | Odmowa nowego zapisu/dopuszczenia/instalacji z przyczyną. Zachować stare zakazy i uruchomione ograniczone procesy; nie wypierać historii zakazów. |
| Błąd flush / nośnik tylko do odczytu / RAM-only | Brak `ZAPIS_TRWALY_OK`; dotychczasowy runtime może działać z istniejącą znaną polityką, a nowe niepewne zmiany mają jawny status. |
| Odtworzono stare poprawne kopie | Bez niezależnej kotwicy nie da się tego wykryć samym SHA/CRC/generacją na tym samym dysku. Gwarancja antyrollback offline: BLOCKED. |
| Starsze jądro nie obsługuje trwałej polityki | Nie wolno traktować startu starego systemu jako egzekwowania polityk. Potrzebna zgodność minimum czytnika i późniejsza decyzja o granicy rollback całego OS. |

Dwa sloty pozwalają zachować poprzednią spójną treść przy poprawnym kontrakcie zapisu, ale nie dowodzą, że starsza kopia zawiera ostatni **potwierdzony** zakaz. Po późniejszym uszkodzeniu nowszej kopii poprzednia może go nie zawierać. Bez zaufanej kotwicy/oddzielnego potwierdzenia niemożliwe jest rozróżnienie „niedokończona nowa kopia” od „utracona już potwierdzona kopia” we wszystkich przypadkach. Konserwatywne recovery przy jednej złej kopii płaci dostępnością za brak cichego rozluźnienia. Także dwie stare poprawne kopie mogą być odtworzone offline bez śladu; ten przypadek wymaga osobnej kotwicy albo jawnie węższego modelu zagrożeń.

CRC i SHA wykrywają uszkodzenia, nie zapobiegają fałszowaniu po uzyskaniu surowego zapisu. Klucz MAC w zwykłym pliku obok bazy nie rozwiązuje problemu. TPM/NV/licznik sprzętowy, zaufany zewnętrzny checkpoint lub ręczna kontrola odtworzenia to alternatywy do zatwierdzenia, nie obecne możliwości. Nie zakłada się sieci, czasu kalendarzowego ani aktualnych list odwołań w każdym starcie offline.

Rozróżnienie „pierwsza instalacja” od „ktoś usunął bazę” nie może opierać się wyłącznie na braku pliku. Profil zarządzany powinien być wymagany przez zatwierdzoną konfigurację systemu i obecność sprawdzonego rejestru; brak rejestru uruchamia recovery. Dokładna kotwica aktywacji i ochrona przed uruchomieniem starszego, nieegzekwującego jądra wymagają decyzji właściciela i osobnego projektu aktualizacji/rozruchu. W tej pracy nie zmienia się bootloadera.

Recovery: uruchomić minimalną zaufaną infrastrukturę i inspektor magazynu, pokazać dostępne generacje oraz przyczynę, umożliwić weryfikację kopii/odtworzenie i ponowne dopuszczenie. Każde świadome wyzerowanie/rollback wymaga lokalnej autoryzacji z dokładnym zakresem i zapisania wyniku do istniejącego loggera. Log RAM nie jest niezależnym trwałym audytem recovery; nie przedstawiać go jako takiego. Nie odblokowywać automatycznie wszystkich usług, nie usuwać starej bazy i nie restartować cudzych aplikacji bez działania operatora.

## 10. Proponowane interfejsy i wyniki operacji

Nazwy są propozycją, numery BWS **nie są przydzielone**. Przed implementacją sprawdzić aktualną mapę ABI; nie wykorzystywać samowolnie kolejnego numeru. Nie zmieniać BWS 112 v1/v2, 113 v1/v2/v3 ani 115/114/116 w sposób łamiący starych klientów.

| Warstwa | Proponowany kontrakt | Kontrole i wynik |
|---|---|---|
| Rozszerzenie obecnego weryfikatora | `identyfikuj_obraz(bufor, dowod, wynik)` | Pełny digest, źródło zaufania, zakres klucza, produkt/komponent/wydanie lub dokładny obraz bez produktu; brak ponownego odczytu BUR. |
| Resolver wspólny | `rozstrzygnij_start(identity, rodzic, rewizje)` | Tabela RAM, dopuszczenie, maski źródeł, minima wersji, stan magazynu; brak nadania praw. |
| PZB/loader | `przygotuj_podmiot(pid, generacja, identity, maska_trwala)`; `zatwierdz_start(rewizje)` | Sidecar generacji, obecna domena, końcowa rewalidacja, sukces przed GOTOWY lub cleanup. |
| Inspekcja BWS | `pobierz_tozsamosc_procesu(pid,generacja)`; stronicowany odczyt polityk | Jawne `wersja`, `rozmiar`, pojemność i kursor rewizji; tylko uprawnieni inspektorzy, ograniczona informacja publiczna o sobie. |
| Mutacja trwała BWS | `przygotuj_zmiane(podmiot, oczekiwana_rewizja, maska, zakres)`; `potwierdz(token)`; `stan_operacji(id)` | Rozszerzyć istniejącą bramkę operatora o typ celu trwałego i zakres. Dwie różne świeże interakcje, fokus, TTL, PID/generacja operatora, digest żądania, rewizje zaufania/magazynu. |
| Instalator/updater | `zweryfikuj_staging`; `zarejestruj_instalacje`; `aktywuj_wydanie` | Rola instalacji z ograniczonym zakresem; to samo źródło tożsamości co loader, żadnych dowolnych ID z Ring 3. |
| Chroniony PSF | `otworz_zarezerwowane_sloty`; `zapisz_nieaktywny_i_flush`; `odczytaj_z_nosnika` | Stabilne extenty, rozdzielone kopie, sprawdzenie urządzenia/pojemności, brak ogólnego surowego zapisu dla aplikacji. |
| Dziennik 112 | Zdarzenia identyfikacji i polityki w istniejącym loggerze | Rzeczywiste odmowy i wyniki commit; PID/generacja/domena gdy znane. Rozszerzenie wersji dla klucza podmiotu tylko po pomiarze kosztu i zgodności. |

Token operatora dla trwałego celu nie może opierać się wyłącznie na żywym PID: podmiot może nie mieć uruchomionej instancji. Musi wiązać kanoniczny klucz obrazu/produktu, zakres (`następne starty`, osobne żywe domeny), maskę, oczekiwaną rewizję, generację magazynu i rolę operatora. Zmiana tych danych po przygotowaniu unieważnia token. Niedozwolone jest wykorzystanie starego tokenu 115 do zapisu nowej klasy operacji. Po rozpoczęciu I/O utrata fokusu lub śmierć klienta może uniemożliwić dostarczenie wyniku, ale nie gwarantuje cofnięcia rozpoczętego zapisu; klient po powrocie sprawdza stan operacji. Autoryzację ponownie sprawdzać tuż przed przekroczeniem tej nieodwracalnej granicy.

Odpowiedź mutacji powinna rozdzielać co najmniej:

```text
request_id (tylko w sesji), subject_key, expected_revision, resulting_revision,
persistence = NIE_ROZPOCZETO | ZAPIS_TRWALY_OK | BLAD_PRZED_ZAPISEM |
              WYNIK_NIEZNANY | MAGAZYN_NIEDOSTEPNY,
new_launches = OGRANICZENIA_OBOWIAZUJA | ODMOWA_DO_WALIDACJI | BEZ_ZMIAN,
live_domains[] = (id, cel_pid/generacja, wynik_115, skutki_cleanup, blokujacy_odbiorca?),
reason, capabilities, wymagane_dzialanie_operatora
```

Dodatkowe przyczyny: nieznany obraz, zły podpis produktu, odwołany wydawca, konflikt tożsamości, wersja poniżej minimum, nieobsługiwany schemat, brak miejsca, uszkodzony magazyn i niepewna trwałość. Nie każda odmowa startu lub błąd dysku jest incydentem ataku. Sekwencja/czas zdarzenia nie jest numerem wersji produktu. Nie logować tokenów, pełnych ścieżek dokumentów, kluczy prywatnych i treści użytkownika; nie wykonywać FS/crypto z denial path. Zdarzenie o trwałym podmiocie bez PID nie powinno udawać zweryfikowanego celu procesu.

## 11. Migracja i wspólne użycie w ekosystemie

Migracja musi zachować obecny BUR v1/v2 i dotychczasowe podpisy `.podpis`. Nie podmieniać magic/ABI, linkerów aplikacji ani manifestu wszystkich programów tylko po to, aby uzyskać trwałe ID. Nowy dowód produktu jest opcjonalną zdolnością formatu pakietu; brak dowodu oznacza tożsamość obrazu, a nie automatyczną odmowę w dzisiejszym, jeszcze niezarządzanym systemie.

1. **Stan obecny:** runtime 112–116, systemowe digests i bit 12 bez zmian. Domyślne działanie istniejących aplikacji zachowane. Operator nie wyraził jeszcze zgody na zapis obecnych masek jako trwałych.
2. **Po zatwierdzeniu — resolver tylko do inspekcji:** ten sam digest i dowód pochodzenia dla wszystkich wejść loadera; brak trwałego magazynu i zmian praw. Stare aplikacje nadal działają, a UI rozróżnia „obraz bez produktu” od „produkt uwierzytelniony”. Wynik tego etapu nie oznacza wdrożonych trwałych polityk.
3. **Zaufane mapowanie produktów systemowych:** podczas budowy wygenerować z tych samych obrazów co tabela SHA jawne przypisania produktów/komponentów do bieżących digestów i ról. To jest kernelowy katalog bootstrap istniejącego resolvera, a nie drugi parser lub system autoryzacji. Nie wnioskować produktu z polskiej nazwy czy ścieżki.
4. **Pilotaż pakietowych dowodów i brokera:** stare podpisy nadal sprawdzane; nowe produkty wyłącznie po poprawnej weryfikacji zatwierdzonego profilu. Brak automatycznej zmiany właściciela katalogu danych lub roli systemowej. Stare exact-image zakazy pozostają przy wprowadzeniu ProductId.
5. **Magazyn i inicjalizacja z decyzją operatora:** utworzenie zdrowych kopii, potwierdzony profil zgodności i recovery. Zaufany skan może zaproponować listę zastanych obrazów, ale nie może hurtowo uznać całego zapisywalnego katalogu za zaufany. Aktywacja trybu zarządzanego wymaga konkretnej listy dopuszczeń i osobnego potwierdzenia.
6. **Trwałe ograniczenia startowe, później żywe domeny:** najpierw brak okna przed pierwszą instrukcją, potem osobno rozszerzenie aktualizacji warstwy trwałej istniejących procesów z zachowaniem 115 i rezerwacji. Tarcza musi pokazywać zakres oraz częściowe wyniki.
7. **Migracja danych i integracja usług:** katalogi ustawień po starym ID są jedynie wskazówką migracji; kopiowanie właściciela/ACL wymaga zaufanego mapowania obrazu/produktu i zatwierdzonego protokołu. Nie dawać nowemu produktowi dostępu do starych danych tylko dlatego, że nazywa się tak samo. GUI/skojarzenia/single-instance przechodzą stopniowo na referencje tożsamości, zachowując ścieżki jako lokalizatory.

Zastana aplikacja nie może być uznana za produkt podpisany wyłącznie dlatego, że obecnie ma rolę lub leży w `/programy`. Wbudowany katalog może być autorytatywnym świadectwem dokładnych obrazów z danego wydania systemu, lecz publikowanie ogólnego zaufania przyszłym aktualizacjom wymaga osobnego zakresu upoważnienia.

| Konsument przyszłej wspólnej architektury | Sposób integracji | Granica |
|---|---|---|
| Bursztynowa Tarcza | Inspekcja podmiotów i wąskie API polityk | Obraz/produkt Tarczy nie uwierzytelnia człowieka i nie daje automatycznie bitu 12. |
| Cebula i zewnętrzne programy BUR | Wspólny resolver obrazów i podpisanych komponentów, dopuszczenie i rejestr instalacji | Stare paczki nie stają się produktami przez sam tekst manifestu. |
| Aktualizacje systemu | Wspólne klucze/zakresy i walidacja metadanych tożsamości; nadal własny kontrakt A/B i weryfikacja całego pakietu | Release OS, aplikacja, rola i minimalna wersja czytnika są różnymi obiektami. Nie zastępować dziś formatu OTA podpisem aplikacji. |
| Menedżer okien, ustawienia, Task Manager | Mapowanie zweryfikowanego produktu/komponentu na zatwierdzoną rolę i pułap | Usługi nie mogą same deklarować roli lub nadawać jej potomkom po zgodności nazwy. |
| Usługi natywne i workerzy | Immutable sidecar tożsamości + istniejące zakresy PZB/IPC | Ten sam wydawca/produkt nie oznacza wspólnej autoryzacji wszystkich zleceń. |

Aktualizacja lub rollback OS nie może milcząco instalować jądra nieznającego aktywnego formatu polityk i nadal obiecywać ich egzekwowania. Potrzebne sprawdzane wymaganie czytnika w profilu aktualizacji i odrębna decyzja, jak współdziała ono z ratunkowym rollback A/B. System może potrzebować kontrolowanego trybu odzyskiwania zamiast zwykłego uruchomienia starszego slotu. Jest to zależność architektury aktualizacji/rozruchu, nie upoważnienie do zmiany BRB w tym zadaniu.

## 12. Integracja z feature/bootloader i budżet pamięci

Przegląd wykonano **bez checkout/fetch/merge**. Lokalny remote-tracking wskazuje `cb86fcf8084a26c4ca8601a36b3a16fa9b9081d3` (4B, 30 listopada), więc nie był wystarczającym źródłem bieżącego 4C-S2. Odczyt GitHub przez połączone narzędzie, następnie plików przypiętych do commita, potwierdził `feature/bootloader` przy `52536085d1291079930b15ba9747c1b09fe61ca2`. [Kopia raportu](decyzja-etap5/brb-4cs2-raport-zrodlowy.md) i [identyfikatory blobów/wyciągi kodu](decyzja-etap5/brb-odczyt.json) pozwalają odtworzyć źródło oceny. Nie odtwarzano ani nie uruchamiano testów tej gałęzi.

[Raport BRB 4C-S2 §13](https://github.com/Programista-Art/BursztynOS/blob/52536085d1291079930b15ba9747c1b09fe61ca2/docs/brb/faza-4c-s2-aliasy-kodu-uzytkownika.md) podaje `__kernel_end = 0xD96000`, limit `0xE00000` i **424 KiB** zapasu. Jest to raport innej gałęzi, nie pomiar przyszłego wspólnego obrazu. Co więcej, [linker w tym samym commicie](https://github.com/Programista-Art/BursztynOS/blob/52536085d1291079930b15ba9747c1b09fe61ca2/jadro/arch/linker.ld) ma ASSERT do `0xF00000` i komentarz o wcześniejszym podniesieniu z 14 do 15 MiB. Zapas 424 KiB jest poprawny arytmetycznie dla limitu E00000, ale ten limit nie zgadza się z odczytanym skryptem. **Rozbieżność raport–źródło pozostaje otwarta.** Bez weryfikacji konfiguracji historycznego kandydata nie wolno uznać 424 KiB ani większego zapasu za zatwierdzony budżet integracji.

Na obecnej Tarczy, po udanym pipeline GCC 13, inspekcja istniejącego ELF przez `nm/size/readelf` daje `__kernel_end = 0xD92000`; ASSERT linkera w tej gałęzi również wynosi `0xF00000`: **1464 KiB** arytmetycznego zapasu, albo **440 KiB** względem konserwatywnego progu `0xE00000`. Rozmiar pliku ELF z debug info nie jest rozmiarem mapowanego obrazu; `.bss` i `p_memsz` wchodzą do zajętości mimo braku takich bajtów w pliku. [Bieżąca inspekcja artefaktu](decyzja-etap5/pamiec.json) zawiera dokładne sumy, sekcje, symbole i zastrzeżenia.

Rzeczywiste koszty struktur etapu 4 ([pomiary](dowody/etap4/pomiary.md), potwierdzone symbolami ELF):

| Obiekt | Bajty | Znaczenie dla obrazu |
|---|---:|---|
| `Tarcza::Dziennik` | 71736 | Stałe BSS, w tym v1, 512 rekordów v2 i indeksy |
| Statyczna odpowiedź BWS 112 v2 | 65584 | Osobne BSS; nie jest tym samym buforem co logger |
| Suma powyższych | 137320 (około 134,1 KiB) | Nie pełny koszt Tarczy i nie zmierzony przyrost przyszłej integracji |
| Domeny + rezerwacje | 3856 | Obecna tabela PZB |
| Konteksty / operator / router | 1160 / 2184 / 112 | Sidecary o stałych limitach |

Logger i odpowiedź stanowią około 31,6% **raportowanych** 424 KiB, jeżeli byłyby w całości dodatkowym narzutem. Nie odejmować ich ponownie, jeśli dana baza już je zawiera. Nie sumować końców obrazów ani różnicy rozmiarów ELF z debug info. Nie wykonano kompletnego porównania wszystkich osadzonych blobów i zależności obu gałęzi, więc końcowy przyrost i zapas po scaleniu są **UNKNOWN / NOT RUN**.

Sam projekt magazynu 136 KiB dotyczy dysku. RAM wymaga osobnego budżetu: aktywny indeks/rekordy, kopia przygotowywana do commit, weryfikator i bufor odczytu, sidecary, katalog wydawców/instalacji. Dwie pełne tablice po 64 KiB to dodatkowe około 128 KiB jeszcze przed kodem i pozostałymi strukturami. Powielanie snapshotu 64 KiB na klienta jest niedopuszczalnym domyślnym rozwiązaniem przy tak małym zapasie. Preferować stronicowane odpowiedzi i ograniczony współdzielony workspace; decyzję static BSS kontra kontrolowany `kmalloc` podjąć na podstawie pomiaru, bez zmian alokatorów. Nie przenosić dużego bufora na stos i nie usuwać kontroli bezpieczeństwa dla zmniejszenia obrazu.

Ryzyka wymagające przyszłej kontroli integratora:

- **Loader:** BRB 4C-S2 wprowadza pieczętowanie ramek kodu dla BUR v1/v2, inny cleanup i naprawę błędu argumentu po mapowaniu; Tarcza ma kontrolę digestu roli, domeny i przyszłe punkty resolvera. Scalenie tekstu nie dowodzi zachowania obu gwarancji. Nową identyfikację umieścić wokół istniejących etapów, bez obchodzenia pieczęci i bez przenoszenia weryfikacji za GOTOWY.
- **Makefile:** odczytana gałąź BRB ma nieprzypięte `$(CROSS)gcc/g++` i komendy hostowe `g++`, a Tarcza ma pipeline Gemini z GCC/G++ 13 oraz `iso-dev/runuefi-dev`. Przyszłe scalenie musi zachować to przypięcie i rozdzielenie audytu dev/produkcja, bez kopiowania starego Makefile w całości.
- **Start systemu i aktualizacje:** bootstrap pakietów, katalog zaufania, minimum czytnika polityk, tryb Live/RAM-only i A/B wymagają wspólnego kontraktu. Samo wystartowanie przez BRB nie dowodzi uwierzytelnienia całego systemu lub magazynu.
- **Pamięć:** potrzebny wspólny build i mapa PT_LOAD/BSS, budget regresji także osadzonych aplikacji/crypto, kontrola limitów stosu. Różne bazy i ułożenie blobów uniemożliwiają zatwierdzenie „zmieści się” z dwóch osobnych wyników.
- **Testy:** regresje Tarczy i oryginalny audyt pieczętowania/aliasów BRB muszą przejść na tym samym obrazie, gdy integracja zostanie osobno autoryzowana. Obecny przegląd nie uruchamia gałęzi BRB i nie modyfikuje chronionych podsystemów.

Nie podnosić limitów linkera, nie zmieniać mapowań, PMM/VMM ani bootloadera w celu zmieszczenia polityk. Jeśli zatwierdzony budżet zostanie przekroczony, etap jest BLOCKED do osobnej decyzji o zakresie/pojemności/architekturze. Nie osłabiać obecnego loggera, audytu produkcyjnego ani ochrony Ring 3, aby uzyskać pozorny PASS.

## 13. Alternatywy i kompromisy

| Wariant | Zalety | Koszt / granica | Rekomendacja |
|---|---|---|---|
| Polityka po nazwie/path/unsigned ID | Mały koszt, łatwa prezentacja | Rename/copy/podmiana/impersonacja; brak bezpiecznej ciągłości | Odrzucić jako klucz bezpieczeństwa. |
| Wyłącznie exact SHA-256 | Mała zmiana wobec obecnego weryfikatora; ścisła tożsamość obrazu | Każdy update nowym obrazem; H2 obchodzi H1 przy permisywnych nieznanych; brak autora/roli | Zachować jako podstawę legacy, z jawnym admission. |
| Produkt = bieżący odcisk klucza + nazwa | Prosty podpisany identyfikator | Rotacja klucza tworzy nowy produkt i może ominąć zakazy | Rozwinąć o stabilną linię wydawcy i autoryzowaną rotację. |
| Dowolny poprawny release = zaufany produkt/rola | Wykorzystuje istniejący klucz | Jeden podpis obejmuje wiele programów; brak rozdzielenia produktu/roli | Odrzucić tę interpretację podpisu. |
| Wspólny resolver, dokładny obraz + podpisany produkt + odrębna rola | Ciągłość dla ekosystemu, kompatybilność BUR i PZB | Metadane, katalog zaufania, bindingi, migracja, nowe testy | Preferowany kierunek po zatwierdzeniu. |
| Nieznane obrazy domyślnie działają | Najmniejsza zmiana UX | Podmiana na nieznany obraz może obejść intencję zakazu | Tylko jawny tryb zgodności o słabszej gwarancji. |
| Nieznane obrazy nie startują | Zamyka automatyczny reset przez nowy digest | Obsługa operatora, CLI/usługi, ryzyko zalewu rejestru | Preferowane dla aktywnego trybu zarządzanego. |
| Tylko runtime, bez magazynu | Brak nowego ryzyka crash consistency | Brak ograniczeń po restarcie i przed startem | Obecny działający stan do czasu spełnienia bramek. |
| Dwa zwykłe pliki + rename | Mały kod | Wspólne metadane i brak transakcyjności; fałszywa trwałość | Niewystarczające bez silniejszego kontraktu PSF. |
| Stałe rozłączne sloty na BSP2 | Bez zmiany formatu dysku; ograniczony koszt | Wymaga rezerwacji, ochrony obiektów i dowodu zapisu/recovery | Preferencja warunkowa, obecnie BLOCKED. |
| Wydzielony obszar/nowy format/TPM | Może dać inne granice trwałości/rollback | Zmiana instalacji/TCB, duży zakres i nowe zależności | Wyłącznie osobna decyzja, nieautoryzowane do wdrożenia. |

## 14. Decyzje właściciela wymagane przed implementacją

Każda pozycja jest otwarta. Akceptacja etapu 4 lub samo omówienie projektu nie jest akceptacją tych wyborów.

| ID | Decyzja | Proponowany wybór | Skutek braku decyzji |
|---|---|---|---|
| D01 | Czy zatwierdzić wspólny model obrazu/produktu/wydawcy/roli/instalacji? | Rozszerzenie istniejących weryfikatorów i PZB, bez nowego BUR | Brak startu implementacji etapu 5. |
| D02 | Format i limit podpisanych metadanych Cebula, kanonikalizacja, algorytmy i zakres kluczy | Wersjonowany dowód obok BUR; osobne konteksty podpisów | Podpisany ProductId pozostaje projektem. |
| D03 | Kotwice wydawców, rotacja, odwołanie, transfer produktu i offline | Stabilny PublisherId, autoryzowana ciągłość, ograniczone scope | Brak automatycznej ciągłości aktualizacji. |
| D04 | Nieznane obrazy i nowe produkty zaufanego wydawcy | Zarządzany profil: odmowa do dopuszczenia konkretnego podmiotu | Nie można twierdzić, że SHA sam zapobiega obejściu podmianą. |
| D05 | Minimum wersji/epoki, kanały i wzrost pułapu | Zachowanie zakazów, wzrost praw/zmiana roli wymagają zgody | Nie projektować automatycznych grantów. |
| D06 | Wspólne binaria i niejednoznaczne powiązania | Odmowa luźnej kopii; rozstrzyganie tylko w zaufanej instalacji | Brak wyboru najbardziej liberalnej tożsamości. |
| D07 | Trwałość i ochrona slotów bez zmiany BSP2 | Wąski kontrakt PSF stałych obiektów + testy przerwań | Produkcyjny zapis trwały BLOCKED. |
| D08 | Model ataku offline i antyrollback, w tym starsze jądro | Jawnie ograniczyć gwarancję albo zatwierdzić niezależną kotwicę | Antyrollback offline BLOCKED/UNKNOWN. |
| D09 | Recovery, aktywacja zarządzanego profilu i bootstrap infrastruktury | Brak magazynu ≠ czysta instalacja; zdegradowane kopie wymagają decyzji | Nie wolno uruchomić pustej liberalnej tabeli. |
| D10 | Zakres mutacji do żywych domen | Rozdzielić zapis dla startów i zastosowanie per domena; zachować legacy PARTIAL | Nie obiecywać atomowości wszystkich procesów. |
| D11 | Pojemność rekordów, compact/tombstones, RAM i budżet integracji BRB | Pomiar 256 rekordów jako profil pilotażu, bez wyparcia zakazów | Wyższy profil i wzrost obrazu wymagają decyzji. |
| D12 | Migracja katalogów danych, ról i starych obrazów | Zaufane mapowanie dokładnych bajtów, jawne przejęcie danych | Bez automatycznego dziedziczenia po nazwie/path. |
| D13 | Kolejność wdrożenia i oddzielne dopuszczenie magazynu | Najpierw inspekcja tożsamości, później polityki po spełnieniu bramek | Niniejszy dokument nadal nie autoryzuje etapu 5. |

## 15. Etapy późniejszej implementacji i wymagane testy

Poniższy plan zaczyna się **dopiero po jednoznacznej zgodzie właściciela**. Każdy etap ma osobną akceptację; status wszystkich testów nowej architektury teraz: **NOT RUN**.

| Etap | Praca po zatwierdzeniu | Bramka akceptacji |
|---|---|---|
| 5A — identyfikacja do inspekcji | Typy/sidecar, pełny digest, źródło pochodzenia, kompatybilny odczyt BWS | BUR v1/v2, generacje, ten sam bufor, wszystkie wejścia startu, brak zmiany praw. |
| 5B — uwierzytelnione produkty | Parser dowodu Cebula, scope kluczy, rotacja, role i bindingi | Testy poniżej; brak roli z generic release; brak fallback po złym dowodzie. |
| 5C — protokół magazynu | Zatwierdzony kontrakt PSF, limity, ochrona i recovery | Crash injection + restart z dysku na każdym zapisie; bez deklaracji trwałości z RAM/cache. |
| 5D — trwałe ograniczenia przed startem | Resolver polityk, oddzielne T, finalna rewalidacja loadera | Sonda pierwszej instrukcji/BWS, brak okna praw, brak obejść kopiowaniem/wersją. |
| 5E — operator i żywe instancje | Wąski BWS, GUI Tarczy, zakresy, raport częściowego zastosowania | Dwie interakcje, fokus/replay/expiry, cleanup/legacy, bez fałszywych sukcesów. |
| 5F — ekosystem i aktualizacje | Migracja instalacji/danych, role usług, update/rollback i kompatybilność | Zatwierdzony kontrakt starych systemów, recovery i macierz aktualizacji. BRB integracja osobno. |

Wymagany katalog prób, rozbudowujący istniejące testy:

- **Tożsamość:** BUR v1/v2 i brak metadanych; rename/move/copy; hash całego pliku w tym padding/relokacje; podmiana między weryfikacją i mapowaniem; podpis dobrego pliku przy złym BUR; błędy crypto; niedostępne źródło; zbyt duże pliki; podpisany BUR z niezaufanym tekstem manifestu; próba zwiększenia praw przez metadane v2.
- **Produkt i wydawca:** zła przestrzeń identyfikatora, inny wydawca/produkt pod starą nazwą; jeden klucz release podpisuje dwie aplikacje; usunięty sidecar; H1 dopuszczony jako obraz przed związaniem z produktem; wspólny komponent w wielu produktach; niedozwolona rola; duplikaty, ucięcia, złe długości, kanoniczność, unknown mandatory flags, przepełnienia; rotacja poprawna/fałszywa/cofnięta i odwołanie; stare klucze offline; konflikt tej samej wersji z innymi bajtami.
- **Ciągłość polityki:** H1→H2, produkt bez dowodu, ponowna instalacja/nowy InstallId, downgrade poniżej minimum, update z nowymi prawami, zmiana kanału lub wydawcy, zachowanie exact-image zakazu przy produkcie; zastąpienie aplikacji innym wcześniej dopuszczonym produktem wymaga jawnego kontekstu instalacji. Architektura nie rozpoznaje dowolnej intencji użycia innego dozwolonego programu jako tej samej czynności użytkownika.
- **Start/PZB:** pierwsza instrukcja próbuje każdej z czterech zabronionych operacji; równoległa zmiana polityki podczas przygotowania; śmierć rodzica/zmiana domeny; wyczerpanie slotów, liczników i sidecarów; potomkowie różnych produktów, role chronione; wszystkie ścieżki startu i aktywacja istniejącej instancji po podmianie pliku; restore 115 nie kasuje T/H ani pułapu.
- **Delegacja/legacy:** rezerwacja sprzed aktywacji trwałej polityki, długowieczny odbiorca i potomkowie/cykle, 32 wpisy, forwarding po odmowie i przy stałej masce startowej, ZAJETY przy żywych domenach; completion nie uwalnia legacy; po restore stare zlecenie nieważne; generacja procesu nie jest 32-bitowym uchwytem transportu. Wymuszone granice IPC/SHM pokazują ograniczenie, nie są liczone jako jego naprawa.
- **Magazyn:** obcięcie/torn write/reorder/drop każdego zapisu, błąd flush i niezależnego odczytu, loss of ACK i nieznany wynik, konflikt tego samego request_id, awaria przed/po publikacji RAM, uszkodzenie każdej kopii po potwierdzonym zakazie, dwie stare poprawne kopie, uszkodzone wspólne inode/katalog/bitmapa, brak miejsca/i-węzłów/rekordów, RAM-only, read-only, brak magazynu i downgrade czytnika. Restart ma odczytywać faktyczny obraz nośnika, nie fixture RAM. Testy zaniku zasilania QEMU nie dowodzą uczciwości flush fizycznego dysku.
- **Ochrona:** próby zapisu/truncate/delete/move/copy/rekurencyjnego usunięcia magazynu przez zwykły proces, inną usługę i updater poza swoim zakresem; zmiana nazwy rodzica; bezpośrednia mutacja rekordów/kluczy; sfałszowane tokeny; brak automatycznego przejęcia danych ustawień. Podpisany program bez roli brokera nie uzyskuje prawa modyfikacji rejestru.
- **Operator/BWS/audyt:** replay/TTL/fokus/auto-repeat/syntetyczne wejście; cel bez żywego PID, zmiana maski/podmiotu/rewizji po przygotowaniu; śmierć operatora przed i po granicy I/O; osobne wyniki trwałość/runtime, częściowe zamknięcie TCP; flood/aggregacja/history loss; zgodność 112 v1/v2 i 113/114/115/116; brak niepotrzebnych danych prywatnych.
- **Regresje i pomiary:** stary Husarz i worker z lokalnym serwerem bez mylenia cache z dostępem; Eksplorator, Notatnik, Ustawienia, Task Manager, pulpit i wszystkie cztery kategorie GUI. Koszt SHA/weryfikacji/startu/cold i warm, retrieval stronicowany, commit+flush, GUI i denial path: warm-up, N, min/mediana/p95/p99/max, pamięć i rozmiar obrazu; osobno host, QEMU i sprzęt. Nie usunąć kontroli bezpieczeństwa dla wyniku wydajności.

Testy hosta z GCC/G++ 13, ASan/UBSan i leak detection tam, gdzie fixture na to pozwala; fuzz parserów i formatów; mutacje I1–I12 z przechodzącą kontrolą. Błąd kompilacji/timeout/infrastruktury nie jest wykryciem mutanta. QEMU tylko deweloperskie ISO i jednorazowe dyski, brak fixture uprzywilejowanych w zwykłych obrazach. Przed osobno zatwierdzoną integracją BRB trzeba ponowić na wspólnym obrazie jej audyt aliasów, testy pieczętowania i cleanup obok regresji Tarczy. Nie modyfikować w tym celu chronionych podsystemów w bieżącym przeglądzie.

## 16. Wynik przeglądu i granice dowodu

| Przedmiot | Status tego zadania |
|---|---|
| Przegląd aktualnych źródeł i zgodności założeń | PASS w udokumentowanym zakresie; nie jest pełnym audytem podatności OS. |
| Etap 4 i pozostałe rezerwacje legacy | PARTIAL, zachowany status i niezmieniony raport. |
| Propozycja wspólnej architektury i decyzje | Dokument przygotowany; zatwierdzenie OCZEKUJE. |
| Pipeline GCC/G++ 13: check-tools, all, iso-dev | PASS, świeże logi w pakiecie; dev audit nie oznacza produkcyjnego PASS. |
| Wybrane istniejące regresje hosta | PASS: pipeline (13 testów), polityka startu, podpisy, domeny, delegacje i logger v2; [polecenia i logi](decyzja-etap5/regresje.json). Nie są testami etapu 5. |
| Trwały magazyn i jego crash consistency | BLOCKED do zatwierdzenia kontraktu; implementacja/testy nowego protokołu NOT RUN. |
| Antyrollback offline i stare jądro nieegzekwujące | BLOCKED/UNKNOWN do decyzji o kotwicy i granicy zaufania. |
| Pomiary nowego resolvera/magazynu i QEMU etapu 5 | NOT RUN; nie istnieje implementacja. Pomiary etapu 4 pozostają historyczne. |
| Integracja BRB i budżet wspólnego obrazu | PARTIAL analiza źródeł; wspólny build/merge/testy NOT RUN. Rozbieżność limitu 424 KiB pozostaje otwarta. |
| Kod produkcyjny, testy i dowody etapu 4 | Bez zmian; [końcowa kontrola](decyzja-etap5/weryfikacja.json). |

Dokładne polecenia wykonane przy przeglądzie, hashe, nowe pliki i wyniki sprawdzenia odnośników są w [indeksie pakietu](decyzja-etap5/README.md) i plikach JSON. Nie wykonano commit/push, przełączania gałęzi, tworzenia repo/gałęzi/worktree ani scalania BRB. Pozostawiono pipeline Gemini i limity linkera. Zapis tego dokumentu jest jedyną zmianą istniejącego śledzonego pliku; nowe materiały są wyłącznie dokumentacją/dowodami przeglądu.
