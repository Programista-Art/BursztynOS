# Etap 5B.1 — kontrakt uwierzytelnionej tożsamości aplikacji

2 grudnia 2026. **PROPOZYCJA DO AKCEPTACJI, nie wdrożony protokół.** Właściciel przyjął 5A i 5A-S w wykazanym zakresie oraz zezwolił na przygotowanie i weryfikację 5B.1. Implementacja kontraktu w 5B.2 i integracja w 5B.3 wymagają oddzielnej, wyraźnej akceptacji. Nazwa BSTA pozostaje robocza. Nie przemianowano modułów ani nie utworzono konkurencyjnego systemu podpisów.

Dokument uszczegóławia [zatwierdzone kierunki D01–D13](decyzje-etap5a.md) i [projekt polityk](polityki-trwale-projekt.md); nie zmienia ich historii. Konkretne liczby i serializacja poniżej są nowymi decyzjami do zatwierdzenia. W szczególności identyfikator produktu z nieprzezroczystą częścią lokalną zastępuje **w propozycji** wcześniejszy szkic ASCII 1–96 znaków; nie jest istniejącym ABI.

## 1. Stan zweryfikowany i granica prac

Zastano `feature/tarcza`, HEAD `85c277f13fd484e234d0b0dd37ecf81a58010526`, czyste drzewo, około 415 GiB dostępnego miejsca. Commit `273d0045…` jest punktem historycznym korekty, nie aktualnym HEAD. [Raport weryfikacji i dowody](raport-etap5b1.md) podają dokładne polecenia, wyniki i ograniczenia. W 5B.1 nie zmieniono kodu produkcyjnego, Makefile, ABI, BUR, progów stosu ani zasad startu. Prototyp i wektory są wyłącznie hostową referencją pod dokumentacją.

| Mechanizm rzeczywisty | Co uwierzytelnia / czego nie dowodzi |
|---|---|
| BUR v1, `jadro/fs/loader.h` | Nagłówek 60 B, `BUR\0`, adresy i segmenty; sam format nie uwierzytelnia autora. |
| BUR v2, `jadro/fs/bur_v2.h` | Nagłówek 160 B, `BUR\x02`, wersja/architektura/ABI, segmenty, relokacje, kanarek, FNV-1a64 nagłówka. FNV nie jest podpisem. |
| ImageId i `WeryfikacjaObrazu` | SHA-256 **całego oryginalnego prywatnego bufora** + dokładny rozmiar. Ten sam bufor służy ładowaniu; relokacje i inicjalizacja kanarka dotyczą kopii wykonawczej. Sukces SHA jest cache'owany w kontekście jednej próby; błąd nie daje ważnego pustego digestu. |
| `podpis_paczki.cpp`, `<bur>.podpis` | Dokładnie 256 B RSA-2048 PKCS#1 v1.5 / SHA-256 pełnych bajtów BUR. Brak podpisania ścieżki, produktu, wydawcy, tekstowego manifestu i roli. Klucz release wspólny z OTA. Czytane do 257 B, nadmiar odrzucany. |
| `tozsamosc_systemowa.h` i generowana tabela | Przypisanie **ścieżki + rozmiaru + dokładnego SHA** do wbudowanego obrazu przez bieżące jądro. Fallback release w istniejącym loaderze jest osobnym, słabszym dowodem dopuszczenia, nie nową rolą produktu. |
| Tarcza i bit 12 | Pozostaje dokładny digest, wymagana ścieżka/tryb uruchomienia, generacja i istniejące kontrole zarządzania. Poprawny zwykły podpis release nie zastępuje tej autoryzacji. Bit 11 służy istniejącej inspekcji. |
| BWS 117 v1 | 96 B: 24 B zapytania PID/generacja + opis obrazu 72 B. Kernelowy sidecar 16 × 80 B. Brak uwierzytelnionych ProductId/PublisherId; pole produktu ma obecnie wyłącznie wartość „brak”. |
| OTA, `aktualizacja_format.h`, `aktualizacja.cpp` | Podpis SHA-256 kanonicznego tekstowego wykazu: `wersjaformatu=1`, `wersjasystemu`, `minimalnawersja`, `plik`, `rozmiar`, `sumasha256`, `kanal`, w tej kolejności, LF po każdym polu. Wersje X.Y.Z normalizowane, kanał jawny. Wykaz wiąże hash całego pakietu BAKT; tabela BAKT zawiera także hashe plików. Nie są to rekordy autoryzacji produktów. |
| Obecny klucz OTA | RSA 2048, e=65537. Odcisk w nagłówku to SHA-256 **DER SubjectPublicKeyInfo**; nie utożsamiać go z proponowanym poniżej KeyId o innej dziedzinie. Bieżący odcisk release: `aceba052f909631385b44e41468093b82cc27e109f979ec6d09b56ac743f2d86`. |
| `opis.aplikacji`, GUI AppIdentity | Nazwy, ścieżki, autor, tekstowe wersje i żądania aplikacji są opisowe. Nie ma kryptograficznego związku tych tekstów z zaufanym PublisherId/ProductId. Pułapy PZB i polityka startu nadal decydują o prawach. |
| `docs/07_ekosystem_i_formaty.md` | Opis ekosystemu i koncepcji kontenera Cebula; przykład katalogu BUR + opis + zasoby. Nie specyfikuje kanonicznego podpisanego kontraktu tożsamości. Opisy BZL i zapewnienia bezpieczeństwa w tym starszym dokumencie nie są dowodem aktualnej implementacji PZB. Nie znaleziono wdrożonej PKI Cebuli ani binarnego archiwum z niniejszym kontraktem. |

Obecny loader wymaga istniejącego podpisu poza rozpoznanym zakresem systemowym oraz w trybie `bursztyn.podpis=wymagaj`. Starty systemowe mają dodatkową kontrolę wbudowanego obrazu/fallback release. 5B nie ma zastępować tych reguł. Opcjonalny pomiar ImageId w zaakceptowanym 5A nie dodaje odmowy startu przy błędzie dodatkowego SHA; dotychczasowe obowiązkowe kontrole nadal odmawiają przy błędzie. Nie zmieniamy tego kontraktu.

Vendored Mbed TLS **2.28.8** dostarcza SHA-256, RSA/PKCS#1 v1.5 i v2.1, bignum oraz ECDSA dla TLS. Konfiguracja jądra ma bignum do 4096 bitów, a nie dowolne klucze. Nie ma systemowego FS_IO, zegara certyfikatów HAVE_TIME/HAVE_TIME_DATE, online PKI ani TPM. `BURSZTYN_CRYPTO_YIELD` w bignum oznacza możliwość oddania wykonania: pamięć dokumentu i kontekst weryfikacji muszą pozostać prywatne i żywe przez całą operację. Nie wolno zakładać nieprzerywalności RSA ani pożyczać wspólnego scratch.

Istnieją dwa wejścia weryfikacji RSA (aplikacje i OTA) używające tej samej biblioteki i profilu. Proponujemy w 5B.2 **wspólny wewnętrzny prymityw** SHA/RSA z jawnym kluczem/protokołem i kontrolą wszystkich kodów zwrotnych, z zachowaniem bajtów obu starszych protokołów. Nowy parser ma korzystać z niego, nie z nowej implementacji RSA. Przy okazji implementacji trzeba osobno sprawdzić wywołania OTA ignorujące wynik funkcji SHA; niniejszy przegląd nie naprawia ani nie poświadcza wszystkich ścieżek aktualizatora.

## 2. Model podmiotów i niezmienniki

| Podmiot | Konkretna reprezentacja proponowana | Znaczenie |
|---|---|---|
| ImageId | algorytm `u32=1`, rezerwa `u32=0`, rozmiar `u64`, SHA `byte[32]` — zapis kanoniczny 48 B LE | Dokładne oryginalne bajty BUR; żadnych ścieżek. Istniejący opis 5A ma własny zachowany układ. |
| PublisherId | niezerowe, nieprzezroczyste `byte[32]` | Stały podmiot w przestrzeni zaufania właściciela OS. Przydział poza kernelem, np. losowy identyfikator 256-bitowy, następnie **jawne wpisanie do zaufanej konfiguracji**. Sam identyfikator nie stanowi dowodu. Nie wyprowadzamy go z aktualnego klucza. |
| ProductId | `PublisherId[32] || ProductLocalId[32]` | Niezerowa lokalna część przydzielona przez upoważnionego wydawcę i wpisana w scope zaufania. Porównanie całych 64 B. Taki sam ProductLocalId u innego wydawcy to inny produkt. |
| ComponentId | niezerowe `byte[16]`, lokalne dla produktu | Stabilny składnik: GUI, worker, usługa, helper. Nie nadaje praw. |
| AuthorizedSigningKeyId | `SHA256(D_KEY || le16(1) || le16(1) || N[256]BE || E[3]BE)` | Identyfikator konkretnego klucza/profilu; autoryzacja wynika z zaufanego scope, nie z samego hasha. |
| ReleaseId | `SHA256(D_RELEASE || body)` | Digest kanonicznego dokumentu **bez podpisu**, identyfikuje dokładną deklarację wydania, 32 B. Nie ma pola ReleaseId w body, więc nie ma zależności cyklicznej. |
| ReleaseIdentity | ProductId + `(epoch:u64, sequence:u64)` + kanał `u32` + ReleaseId + ComponentId dla wybranego obrazu | Wydanie produktu i jego konkretny składnik. Podpis całej listy wiąże składniki jednego wydania. |
| SystemRole | identyfikator `u32` z wersjonowanej przestrzeni kernela; obecne 5A: 0 brak, 1 komponent wbudowany, 2 dokładny obraz Tarczy; oddzielnie RoleHint dokumentu | Deklaracja wydawcy nigdy nie jest nadaniem roli. Istniejące wartości roli 5A zachowują znaczenie. |
| Future InstallId | proponowane niezerowe `byte[16]` przydzielane przez przyszłego zaufanego instalatora | Instancja instalacji, nie produkt, nie nazwa katalogu i nie identyfikator woluminu. **Nie wdrażać w 5B.** |
| RuntimeIdentity | PID `u32` + generacja `u64`, ImageId i wynik autoryzacji z chwili ładowania | Żywy proces; generacji nie zwężać do 32 bitów. Bez trwałości po restarcie i bez ponownego odczytu pliku. |
| DomainId | istniejące `Domena.id:u64` (niezero); `rewizja:u64` i `epoka:u64` są odrębnymi licznikami PZB, nie częścią ProductId | Dziedziczony zakres ograniczeń runtime. Nie zastępuje PID/generacji ani produktu. Nie zmieniamy jego ABI czy lifecycle. |

RuntimeIdentity i DomainId obowiązują w jednym uruchomieniu kernela; nie są globalnie trwałe między restartami. Nie dodajemy BootId ani nowej tożsamości konta.

Wybrano nieprzezroczysty PublisherId zamiast hasha klucza założycielskiego: jasno oddziela stabilny podmiot od klucza, ale wymaga wiarygodnego przydziału w zaufanej konfiguracji. Alternatywa genesis-key hash jest możliwa; jej przyjęcie wymagałoby ustalenia kanonicznego klucza założycielskiego i dowodów ciągłości. To decyzja właściciela, nie istniejąca PKI.

Niezmienniki:

1. `authenticated=true` tylko gdy format jest kanoniczny, klucz jest jawnie upoważniony dla **wydawcy + produktu + każdego zadeklarowanego komponentu**, RSA jest poprawne, a dokładnie jeden wpis pasuje do rzeczywistego ImageId i formatu/ABI.
2. Nieznany klucz, poprawny podpis self-signed ani klucz release użyty w innym protokole nie ustanawiają zaufania wydawcy.
3. Podpisane dane mogą zawierać RoleHint, ale nie mogą zwiększyć praw, pułapu PZB, poziomu zaufania ani ról. Brak pola przyznającego uprawnienia.
4. Wynik jest przypisany do zarezerwowanego PID i pełnej generacji; publikacja przed `PROCES_GOTOWY`, czyszczenie przy każdej porażce, anulowaniu i zwolnieniu slotu. Nie wolno odświeżać go ze ścieżki żywego procesu.
5. Wszystkie błędy zerują pola **autorytatywnego** produktu/wydawcy/wydania/klucza/komponentu. Zachowuje się odrębny kod diagnostyczny, bez pozorowania „poprawnego pustego ID”.
6. Nie wybiera się pierwszej, najnowszej ani najbardziej uprzywilejowanej tożsamości spośród sprzecznych kandydatów.
7. Brak uwierzytelnienia nowego typu nie jest nową regułą odmowy startu standardowej aplikacji. Błąd starej obowiązkowej kontroli pozostaje błędem startu.
8. Prawidłowy PublisherId nie oznacza bezpiecznego kodu. Upoważniony wydawca może podpisać wadliwy lub złośliwy kod; istniejące PZB i izolacja pozostają konieczne.

## 3. Proponowany kontrakt binarny v1

### 3.1. Koperta i kanoniczność

Odłączony dokument zawiera **nagłówek 256 B, od 1 do 16 wpisów po 128 B oraz jeden podpis 256 B**. Długość `L = 512 + 128*N`: minimum 640 B, maksimum **2560 B**. Nie serializować struktur C/C++, paddingu, wskaźników ani hostowego `size_t`. Pola całkowite są bez znaku i little-endian; wyjątkiem są jawne bajty RSA N/E w opisie klucza. Identyfikatory są ciągami bajtów porównywanymi w całości; brak Unicode, nazw, dowolnego TLV, opcjonalnych duplikatów i alternatywnej kolejności.

Dokładny plik ma długość `L`. Odczyt do `2561 B` wykrywa nadmiar; nie wolno po cichu ignorować trailing bytes, dopisywać zer do truncation ani akceptować sklejonych dokumentów. Najpierw ograniczenie długości, następnie stały nagłówek, kontrola liczby 1–16, dopiero potem arytmetyka offsetów i wpisy. Liczenie w typie co najmniej 64-bitowym lub checked arithmetic. Żadna wartość długości z pliku nie steruje alokacją bez górnej granicy.

Wszystkie nieopisane bajty muszą być zerami. Nieznana wersja, profil, flaga, format wpisu lub RoleHint powoduje odrzucenie **tożsamości**, bez częściowej interpretacji. W v1 nie ma niekrytycznych rozszerzeń: każda nieznana semantyka jest krytyczna. Rozszerzenie wymaga nowej wersji. Brak „spróbuj innego parsera po błędzie”.

### 3.2. Nagłówek

| Offset dziesiętny | B | Pole i obowiązująca wartość/reguła |
|---:|---:|---|
| 0 | 8 | magic ASCII `BSTAID01`, hex `42 53 54 41 49 44 30 31` |
| 8 | 2 | format_version = 1 |
| 10 | 2 | header_bytes = 256 |
| 12 | 4 | total_bytes = L, dokładna długość |
| 16 | 2 | entry_bytes = 128 |
| 18 | 2 | entry_count = N, 1–16 |
| 20 | 2 | signature_algorithm = 1: RSA-2048 PKCS#1 v1.5 / SHA-256 |
| 22 | 2 | metadata_digest_algorithm = 1: SHA-256 |
| 24 | 2 | key_encoding = 1: N 256 B BE, E = `01 00 01` |
| 26 | 2 | signature_bytes = 256 |
| 28 | 4 | flags = 0 |
| 32 | 32 | PublisherId, niezerowy |
| 64 | 32 | ProductLocalId, niezerowy |
| 96 | 32 | AuthorizedSigningKeyId, niezerowy |
| 128 | 8 | epoch, 0…2^64−1 |
| 136 | 8 | sequence, 1…2^64−1 |
| 144 | 4 | channel: 0 stabilny, 1 testowy, 2 rozwojowy |
| 148 | 4 | target_architecture = 0x003e, x86-64 |
| 152 | 104 | zarezerwowane, wszystkie zero |

Nazwa produktu, nazwa wydawcy i wersja tekstowa nie występują w kontrakcie v1. W UI tożsamość można pokazać jako pełny hex, a zaufany alias wyłącznie z konfiguracji właściciela. Opisowe nazwy `opis.aplikacji` muszą być oznaczone oddzielnie. Pominięcie tekstu redukuje złożoność normalizacji i ryzyko podszycia przez podobne znaki.

### 3.3. Wpis obrazu

Wpis `i` zaczyna się na `256 + i*128`.

| Offset we wpisie | B | Pole i reguła |
|---:|---:|---|
| 0 | 16 | ComponentId, niezerowy |
| 16 | 2 | bur_format = 1 albo 2 |
| 18 | 2 | architecture = 0x003e, musi zgadzać się z nagłówkiem |
| 20 | 2 | bws_abi = 1; dla v1 jawna deklaracja obecnego ABI, dla v2 zgodność z BUR |
| 22 | 2 | image_digest_algorithm = 1: SHA-256 |
| 24 | 8 | executable_bytes, 60…128 MiB dla v1, 160…128 MiB dla v2; dalsze wymagania obecnego loadera nadal obowiązują |
| 32 | 32 | SHA-256 całego oryginalnego BUR, w tym nagłówka, paddingu, relokacji i pozostałych bajtów pliku |
| 64 | 4 | RoleHint: 0 brak deklaracji, 1 deklaracja komponentu zarządzania bezpieczeństwem; **nie nadanie roli** |
| 68 | 60 | zarezerwowane, wszystkie zero |

Wpisy muszą być uporządkowane ściśle rosnąco po leksykograficznych bajtach ComponentId; duplikat lub inna kolejność jest błędem. W jednym dokumencie zabronione są także dwa wpisy o tym samym `(size, SHA-256)`, nawet z różnymi formatami/komponentami. Zapobiega to niejednoznacznemu wyborowi komponentu. Algorytm SHA jest stały v1; digest złożony z samych zer nie jest osobnym „brakiem” — brak wynika ze statusu, a nie wartości hasha.

Produkt może zawierać różne wykonywalne obrazy. Dla Husarza dokument może mieć ComponentId GUI oraz ComponentId workera, z dwoma niezależnymi ImageId. Worker nie otrzymuje roli ani pułapu GUI przez wspólny ProductId. Obecne rodzicielstwo, domena, delegacje, ograniczenia i transport 32-bitowej generacji IPC/SHM pozostają bez zmian. BWS 117 zachowuje pełne 64 bity generacji; nie proponujemy przebudowy transportu.

Limit 16 oznacza, że v1 nie opisuje produktu z 17 obrazami. Nie wolno dzielić jednego wydania na sprzeczne fragmenty z tą samą sekwencją; potrzebna byłaby nowa zatwierdzona wersja/warstwa pakietu. To świadomy, wymagający zatwierdzenia limit protokołu, nie deklaracja uniwersalności Cebuli. Architektura podmiotów jest wspólna dla całego ekosystemu; przyszłe formaty mogą rozszerzyć liczbę i typy komponentów.

### 3.4. Podpis i separacja dziedzin

Wszystkie trzy etykiety są **dokładnie 32-bajtowe**, ASCII dopełnione zerami po prawej:

```text
D_SIGNATURE = ascii("BURSZTYN:APP-IDENTITY:1") || zero[9]
D_RELEASE   = ascii("BURSZTYN:APP-RELEASE:1")  || zero[10]
D_KEY       = ascii("BURSZTYN:APP-KEY:1")      || zero[14]
body = document[0 : 256 + 128*N]
message_digest = SHA256(D_SIGNATURE || body)
signature = RSASSA-PKCS1-v1_5-SIGN(key, SHA-256, message_digest)
ReleaseId = SHA256(D_RELEASE || body)
```

Wzór SIGN oznacza standardowe kodowanie DigestInfo SHA-256 i operację RSA nad **tym digestem**, nie ponowne haszowanie digestu. API hostowe `sign(D_SIGNATURE + body, PKCS1v15(), SHA256())` haszuje raz. API Mbed TLS `rsa_pkcs1_verify(..., MD_SHA256, 32, message_digest, signature)` dostaje już wyliczony digest. Podpis obejmuje magic, wszystkie długości, identyfikatory, profil, kanał, numery, listę obrazów, role deklarowane i rezerwy. Nie obejmuje własnych 256 B. RSA signature ma dokładnie 256 B w standardowym big-endian.

**Uwaga implementacyjna:** normatywne są 32 B etykiety i jej ASCII; [referencja](referencja-etap5b1/kontrakt.py) zapisuje je przez `ljust(32, b'\0')`, a wektory publikują pełny hex. Nie wolno haszować terminatora C ponad 32 B ani usuwać zer. KeyId używa odrębnej etykiety i jawnego `le16(alg=1), le16(key_encoding=1)`. Profil klucza: dodatni, nieparzysty modulus o dokładnie 2048 bitach (najstarszy bit N ustawiony), wykładnik 65537, bez alternatywnych DER/PEM w dokumencie. Publiczny klucz pochodzi z zaufanej tabeli, **nie z niezaufanego dokumentu**.

ReleaseId nie jest wersją do porządkowania. Obejmuje także SigningKeyId; podpisanie zmienionym kluczem wymaga innego dokumentu, a w proponowanych zasadach również nowej sekwencji. Sam podpis deterministycznego PKCS#1 nie jest częścią ReleaseId. Jeden logiczny dokument ma jeden zapis bajtowy; różne klucze, listy, epoch/sequence lub kanały oznaczają różne deklaracje. Odrzucenie niezerowych rezerw i duplikatów eliminuje alternatywne reprezentacje tej samej deklaracji.

Wybrano istniejący profil RSA, ponieważ kernel już go obsługuje i można wykazać zgodność z vendored Mbed TLS. PSS daje nowszy profil podpisu, lecz wymagałby dokładnego kontraktu parametrów soli/MGF i osobnej akceptacji. ECDSA ma inne reguły kodowania i kanoniczności; Ed25519 nie jest potwierdzonym obecnym mechanizmem. Żadnego nowego algorytmu nie aktywujemy w 5B.1. Klucz produktu powinien być wydzielony od klucza OTA; separacja dziedzin jest konieczna także przy omyłkowym użyciu tego samego klucza.

## 4. Minimalny model zaufania

Rekomendacja dla pierwszej implementacji: **jawne, wbudowane w zaufany build wpisy upoważnień**, bez automatycznego enrollment i bez przetwarzania łańcuchów certyfikatów. Właściciel projektu jest źródłem decyzji przez konfigurację jądra i dotychczasową dystrybucję systemu. Nie proponujemy nowego pliku prywatnego klucza root w repozytorium ani samoczynnego zaufania rootowi przysłanemu w paczce.

Logiczny kontrakt wpisu:

```text
TrustedKey { key_id[32], algorithm=1, key_encoding=1, N[256], E=65537 }
ProductAuthority { PublisherId[32], ProductLocalId[32], KeyId[32], ComponentId[16] }
TrustSnapshot { build_revision:u64, immutable_keys[], immutable_authorities[] }
```

Generator zaufanej konfiguracji musi wyliczyć KeyId z rzeczywistego klucza, odrzucić ten sam KeyId z różnymi parametrami oraz niespójne/nieobsługiwane profile, limity i duplikaty wpisów scope. Błąd konfiguracji ma zatrzymać przygotowanie zaufanej tabeli; resolver nie może wybierać pierwszego klucza po konflikcie. Referencja sprawdza również zgodność KeyId z kluczem pina.

Brak wildcardów wydawcy, produktu i komponentu, brak delegacji w v1. Każdy wpis dokumentu wymaga dokładnego scope. Weryfikator korzysta z jednego niezmiennego snapshotu; zapamiętuje jego rewizję diagnostyczną. Klucz może być upoważniony dla kilku produktów tylko przez osobne wpisy. Skopiowany ProductId bez właściwego klucza i scope nie zadziała. Można dopuścić kilka kluczy dla podmiotu tylko przez jawną zmianę konfiguracji; nie oznacza to wdrożenia protokołu rotacji.

| Wariant | Ocena i zakres |
|---|---|
| Pin klucza ownera dla całego ekosystemu | Mały koszt, ale szeroki skutek kompromitacji; sama sygnatura ownera nie ustala produktu bez jawnego scope. Nie rekomendujemy „każdy podpis release może wszystko”. |
| Jawne piny kluczy wydawców/produktów | **Minimum rekomendowane dla 5B.2.** Proste, deterministyczne, brak zależności sieci/czasu. Zmiany wymagają zaufanego buildu; skalowalność ograniczona. |
| Podpisany rekord upoważnienia wydawcy | Kierunek przyszły: root ownera podpisuje PublisherId, dozwolone produkty/komponenty, klucz, numer i domenę protokołu. Format, dystrybucja, expiry i rollback nie są częścią tego kontraktu v1. Nie implementować jako ukrytej PKI. |
| Rotacja | **Proponowana/deferred**, brak implementacji. Rekord ciągłości nie może zmieniać PublisherId ani poszerzać scope; nowy klucz nie może sam siebie upoważnić. |
| Odwołanie | **Deferred**. Usunięcie pina w nowym kernelu wpływa na przyszłe sprawdzenia, ale nie jest usługą revocation, nie dowodzi aktualności offline i nie kończy automatycznie żywych procesów. |
| Transfer produktu | **Deferred**. Zmiana wydawcy zmienia parę ProductId. Potrzebny jawnie autoryzowany most ciągłości, także polityk; nie wystarcza podpis nabywcy. |

Podpis poprawny matematycznie i tożsamość autoryzowana to dwa wyniki. Można odrzucić nieznany/nieupoważniony KeyId przed RSA; wtedy stan podpisu brzmi „nie sprawdzono”, a nie „niezgodność podpisu”. Dla znanego upoważnionego klucza błędny RSA oznacza „niezgodność podpisu”; błąd alokacji/crypto ma odrębny status. Nie przyjmować kluczy testowych z referencji w normalnym lub produkcyjnym obrazie.

Nie ma zaufanego zegara, online freshness, TPM, odporności na stary kernel ani offline rollback. Wbudowane upoważnienia mogą być cofnięte razem z całym obrazem systemu; nie wolno twierdzić inaczej.

## 5. Wydania, zmiany plików i niejednoznaczność

Porządek wydania jest leksykograficznym porządkiem **nieprzepełniającej** pary unsigned `(epoch, sequence)` w obrębie ProductId. Kanały nie tworzą osobnych produktów i nie resetują licznika. Ta sama para powinna oznaczać jeden niezmienny kanoniczny dokument; inny ReleaseId dla tej samej pary oznacza konflikt, nie automatycznie „nowsze”. Sekwencji nie zawijać: po wyczerpaniu potrzebna zatwierdzona zmiana epoki, a po wyczerpaniu epoki nowy kontrakt. Publikujący odpowiada za unikalność; bez rejestru lokalny verifier może wykryć tylko konflikty, które zobaczy.

Podpisany licznik to deklaracja wydawcy, nie gotowa ochrona downgrade. 5B nie przechowuje minimum wersji ani historii. Starsze poprawne wydanie pozostaje uwierzytelnione; dotychczasowy updater zachowuje własne reguły wersji X.Y.Z, których nie utożsamia się z tym licznikiem. Nie zwracamy zegara/wersji tekstowej jako anti-rollback.

| Zdarzenie | Wymagana semantyka |
|---|---|
| Rename/move/copy tych samych bajtów | Ten sam ImageId. Z dokumentem: ten sam produkt i wydanie, jeśli autoryzacja prawidłowa. Bez dokumentu: ImageId nadal ustalony, nowa tożsamość produktu niedostępna. Nazwa nie jest dowodem. Obecne reguły startu zależne od zakresu ścieżki pozostają osobną sprawą. |
| Podmiana/usunięcie pliku po starcie | Sidecar procesu pozostaje związany ze starymi bajtami. Nowy start bada nowy prywatny bufor; aktywacja istniejącej instancji nie przeładowuje jej ani nie zmienia tożsamości. |
| Modyfikacja choćby paddingu/relokacji | Inny ImageId; stary dokument nie pasuje. Nie wolno haszować samych mapowanych segmentów. |
| Nowe wydanie tego samego produktu | Ten sam ProductId, inny ReleaseId i zwykle ImageId; nowa sekwencja. Prawa/role nie rosną automatycznie. |
| Inny produkt tego samego wydawcy | Inny ProductId, niezależny scope. Ten sam klucz nie scala produktów. |
| Ten sam obraz w kilku deklaracjach | Dwa różne autoryzowane konteksty produktu, komponentu **lub wydania** bez zaufanego rozstrzygnięcia → „niejednoznaczna tożsamość”, zero autorytatywnego produktu. Dokładne duplikaty dokumentu można zredukować do jednego. |
| Nieznany/nieupoważniony klucz | Nieznana/nieupoważniona tożsamość, bez dodania zaufania; dotychczasowe reguły startu niezależne. |
| Zły podpis / brak / uszkodzone metadane | Osobne stany: niezgodność, brak dokumentu, niepoprawny dokument. Nie przedstawiać błędnego podpisu jako poprawnego unsigned produktu. |
| Wycofany/wymieniony klucz | Według bieżącej jawnej konfiguracji; bez protokołu odwołania brak gwarancji otrzymania świeżej decyzji. Żywy wynik opisuje dowód z chwili startu. |
| Downgrade | Nadal może być autoryzowany kryptograficznie. Zakaz wersji/minimum dopiero w przyszłej zatwierdzonej polityce. |
| Transfer wydawcy | Nowy ProductId, bez automatycznej migracji zaufania i ograniczeń; przyszły zatwierdzony most. |

W v1 wymagamy **jednego pełnego dokumentu** na wydanie. Identyczne bajty mogą należeć do różnych produktów, lecz ich samo SHA nie wskazuje produktu. Resolver otrzymujący wiele kandydatów deduplikuje dokładne kopie, sprawdza wszystkich w limicie i nie wybiera arbitralnie. Proponowany limit wejściowy przyszłego resolvera: 4 dokumenty, przetwarzane kolejno; nadmiar daje stan przekroczenia limitu, a nie obcięcie listy. Niepoprawni kandydaci nie tworzą uwierzytelnionej tożsamości; ich błędy muszą zostać zachowane diagnostycznie. Jeden poprawny i jeden zły dokument nie dają napastnikowi nowego, zaufanego produktu.

**Granica odkrywania:** pierwszy wariant 5B.3 proponuje tylko jeden sidecar `<bur>.tozsamosc`. Ścieżka służy odkryciu, nie autoryzacji. Nie istnieje chroniony globalny rejestr wszystkich oświadczeń. Usunięcie sidecara, dostarczenie innego prawidłowego dokumentu lub ukrycie pozostałych dokumentów może zmienić dostępny kontekst produktu przy kolejnym starcie. Nie wolno deklarować globalnej jednoznaczności ani trwałej ciągłości z samych metadanych. Zaufany kontekst instalacji i zachowane relacje ImageId→produkt należą do przyszłego instalatora/magazynu, wymagających oddzielnej akceptacji.

Przyszłe ograniczenia mogą być kluczowane pełnym ProductId, a ImageId pozostaje niezależnym kluczem zaostrzającym. Legalna aktualizacja zachowuje produkt, więc nie kasuje zakazów. W standardowym trybie brak rejestru/managed admission nie blokuje zastąpienia nieznanym obrazem; tego nie naprawia podpisana etykieta. Nie wdrażamy ani nie aktywujemy żadnego z tych profili w 5B. Rezerwacje legacy nadal mogą utrzymywać niedostępność do końca właściciela zasobu. Ograniczenia nałożone w przyszłości przed pierwszą instrukcją zmniejszą możliwość utworzenia nowych zasobów, lecz nie naprawią już żywych legacy rezerwacji i nie zastąpią ich lifecycle.

## 6. Role systemowe i aktualizacje systemu

Bieżąca autoryzacja Tarczy przez dokładny digest i bit 12 pozostaje bez zmian również w proponowanym pierwszym wdrożeniu 5B. Poprawny dokument z RoleHint=1 może zostać uwierzytelniony jako oświadczenie wydawcy; zweryfikowana rola nadal wynosi wyłącznie to, co nadał obecny kernel. ProductId/PublisherId/RoleHint nie są danymi wejściowymi pozwalającymi rozszerzyć PZB.

Ewentualne przyszłe zastąpienie konieczności wbudowywania digestu każdego wydania wymaga osobnego `SystemRoleGrant` pochodzącego od niezależnej zaufanej władzy jądra:

```text
SystemRoleGrant = (PublisherId, ProductLocalId, ComponentId,
                  allowed_KeyIds, allowed_release_scope,
                  granted_role, maximum_permission_mask, maximum_trust)
```

Grant musi wiązać **wszystkie** te elementy, posiadać własny kontrakt aktualizacji/odwołania i nigdy nie działać na podstawie samego RoleHint. Efektywne prawa to najwyżej przecięcie obecnego pułapu, grantu, żądania i ograniczeń domeny (dla poziomu PZB trzeba zachować jego semantykę: mniejsza liczba oznacza większe uprzywilejowanie, nie stosować bezmyślnie numerycznego minimum); migracja pułapu nie może automatycznie rozszerzyć praw. Komponent workera bez grantu nie dziedziczy roli uprzywilejowanego GUI. Tego mechanizmu nie implementować na podstawie niniejszego etapu.

Wspólna architektura nadaje się do BUR, Cebuli i usług natywnych: te same typy podmiotów, parser, profile kluczy i biblioteka weryfikacji. Nie oznacza to, że dokument aplikacji autoryzuje wymianę kernela lub bootloadera. OTA pozostaje osobnym protokołem z własnym upoważnieniem i coverage. BAKT może w przyszłości przenosić identyczne dokumenty aplikacji jako pliki, ale samo zaufanie do zewnętrznego pakietu nie zastępuje wewnętrznego scope produktu. Ujednolicenie warstwy crypto nie scala władz i ról.

## 7. Dostarczenie metadanych, loader i kompatybilność

| Wariant | Ocena |
|---|---|
| Osadzenie wewnątrz BUR | Zmieniłoby ImageId, wymagałoby reguł samopodpisu i wersjonowania formatu. **Odrzucone dla tego zakresu.** BUR v1/v2 bez zmian. |
| Odłączony dokument | **Rekomendowany v1.** Bez zmiany BUR. Jedna kopia dokumentu może opisywać wiele obrazów. Dla luźnego BUR odkrycie przez `<bur>.tozsamosc`, limit ścieżki istniejącego mechanizmu sidecara. Zmiana pliku dokumentu nie zmienia ImageId, lecz może zmienić dostępny kontekst produktu — jawna granica. |
| Manifest przyszłej Cebuli | Docelowo może zawierać **dokładnie te same bajty** dokumentu i podać kandydatów loaderowi przez zaufany broker. Kontrakt kontenera, ścieżek, zasobów, transakcji instalacji i zasobowych digestów pozostaje niezatwierdzony. Nie podpisujemy tu wszystkich ikon/danych pakietu. |
| Sam obecny `opis.aplikacji`/release signature | Nie wiąże autorytatywnie podmiotów. Odrzucone jako źródło produktu. |

Obecny loader ma bufor ścieżki 64 B, czyli najwyżej 63 bajty plus NUL. Sufiks ASCII `.tozsamosc` ma 10 B; pełna ścieżka sidecara wymaga najwyżej 74 B z NUL. Proponowany helper dostaje bufor 80 B, sprawdza każdą granicę i nie poszerza istniejącego limitu ścieżki BUR. Przekroczenie limitu jest jawnym błędem odkrycia tożsamości, bez nowej odmowy uruchomienia. Żadna ścieżka nie występuje w podpisanym kontrakcie v1.

Proponowane wewnętrzne interfejsy, **pseudokod, nie dodane API**:

```text
parse_identity_document(private_bytes, bounded_size) -> ParsedView | ParseError
resolve_authorized_key(TrustSnapshot, publisher, product, key, components) -> KeyRef | TrustError
verify_identity_signature(ParsedView, KeyRef, existing_crypto) -> CryptoStatus
match_loaded_image(ParsedView, WeryfikacjaObrazu, actual_format, actual_abi) -> Component | Mismatch
resolve_runtime_identity(...) -> BoundedIdentityResult
publish_runtime_identity(pid, full_generation, image_result, product_result)
```

`ParsedView` może wskazywać wyłącznie do prywatnego dokumentu żywego przez całą weryfikację. Nie przechowywać jego wskaźników w runtime sidecar. Kopiowany wynik zawiera tylko stałe pola. Widok nie jest obiektem C++ nałożonym na niezweryfikowany packed buffer; wszystkie pola odczytać z bajtów, bez niewyrównanych dereferencji.

Sekwencja przyszłej integracji:

1. Zachować obecne aktywowanie istniejącej instancji. Nowa próba rezerwuje slot/domenę i generację dotychczasowym mechanizmem.
2. Wczytać oryginalny BUR **raz** do obecnego prywatnego bufora. `WeryfikacjaObrazu` udostępnia pełny SHA tylko po sukcesie. Nie czytać ponownie BUR przez ścieżkę ani nie weryfikować dopiero po wejściu aplikacji.
3. Wykonać wszystkie dotychczasowe obowiązkowe kontrole podpisu/systemowego obrazu, bez zastępowania `.podpis` nowym dokumentem. To oznacza, że obraz z nowym podpisem wydawcy poza zakresem systemowym nadal potrzebuje starego release podpisu, jeśli wymagają go obecne reguły. Zmiana admission wymaga osobnej decyzji.
4. Prywatnie wczytać dokument z limitem + 1 B, obsłużyć brak, zły rozmiar, OOM, błąd odczytu, parsera, trust i crypto. Nie trzymać blokad PSF przez RSA/yield. Cała lista komponentów musi mieć scope; wybrany wpis musi pasować do tego samego SHA/rozmiaru i rzeczywiście zwalidowanego BUR.
5. Nie dodawać alokacji ani weryfikacji do IRQ. Kontekst próby jest właścicielem dokumentu i crypto, przeżywa yield, porażkę i anulowanie. Po możliwym oddaniu wykonania ponownie sprawdzić właściciela slotu/generację; brak publikacji do ponownie użytego PID. Snapshot trust jest niezmienny w danej próbie.
6. Skopiować ograniczony wynik do sidecara przed publikacją gotowości. Nie pozostać z wskaźnikiem do zwolnionego dokumentu. Zwalniać dokument i konteksty RSA na wszystkich wyjściach; błąd opcjonalnej tożsamości nie jest nową odmową startu.
7. Cleanup rezerwacji i procesu usuwa oba wyniki. Odczyt waliduje PID/generację oraz stan procesu. Również starty BWS, desktopu, workerów i aplikacji systemowych przechodzą tą ścieżką; testy muszą potwierdzić, nie zakładać tego na podstawie nazwy katalogu.

Dostarczanie nowego dokumentu nie jest transakcją instalacji ani gwarancją crash-consistency. W przerwanym zapisie dokumentu nowy start pokaże błąd tożsamości, a standardowe reguły admission pozostają stare. Nie implementujemy zapisu dokumentów przez kernel, slotów BSP2, atomic rename, fsync, polityk czy ochrony przed rollback. Gwarancje BSP2 opisane w historycznym projekcie pozostają ograniczone; sam rename nie daje dowodu trwałości.

## 8. BWS 117 i projekt UI

Bieżące przydziały: 103 — starsza inspekcja, 112 — dziennik, 113 — domeny/polityka runtime, 114 — tożsamość IPC, 115 — zarządzanie runtime, 116 — koniec zakresu, **117 — obraz v1**; kod wskazuje pierwsze wolne 118. Nie przydzielamy numeru. Rekomendujemy **wersję 2 istniejącego 117** zamiast nowego syscalla, gdy 5B.3 zostanie zatwierdzony. 117 v1 pozostaje dokładnie 96 B i zachowuje wszystkie wyniki/semantykę; stary kernel na v2 zwróci dotychczasowy błąd wersji. Nowy klient może jawnie wrócić do v1 i pokazać brak obsługi produktu.

Proponowany v2 ma **320 B**, wersja i rozmiar obowiązkowe, `arg3=2`, `arg4=0`. To projekt ABI, **nie bieżąca implementacja**:

| Offset | B | Pole |
|---:|---:|---|
| 0 | 4 | wersja = 2 |
| 4 | 4 | rozmiar = 320 |
| 8 | 4 | pid |
| 12 | 4 | rezerwa = 0 |
| 16 | 8 | pełna generacja |
| 24 | 72 | istniejący Obraz, układ v1 bez zmian |
| 96 | 4 | identity_status |
| 100 | 4 | signature_status: 0 nie sprawdzono, 1 poprawny, 2 niezgodny, 3 błąd crypto |
| 104 | 4 | authority_status: 0 brak, 1 upoważniony, 2 nieznany klucz, 3 brak scope |
| 108 | 4 | uwierzytelniony RoleHint, nigdy rola nadana |
| 112 | 32 | PublisherId |
| 144 | 32 | ProductLocalId |
| 176 | 32 | ReleaseId |
| 208 | 32 | AuthorizedSigningKeyId |
| 240 | 16 | ComponentId |
| 256 | 8 | epoch |
| 264 | 8 | sequence |
| 272 | 4 | channel |
| 276 | 4 | rezerwa = 0 |
| 280 | 8 | trust_build_revision, diagnostyka, nie anti-rollback |
| 288 | 4 | discovery_status: 0 brak źródła, 1 detached, 2 przyszły broker pakietu |
| 292 | 4 | document_bytes, 0 albo zaakceptowany rozmiar 640…2560 |
| 296 | 24 | rezerwa = 0 |

Proponowane identity_status: 0 brak dokumentu, 1 uwierzytelniony, 2 błędne metadane, 3 niezgodny obraz, 4 nieznany klucz, 5 brak upoważnienia, 6 niezgodność podpisu, 7 błąd crypto, 8 niejednoznaczność, 9 limit/OOM/I/O, 10 niedostępny ImageId, 11 nieobsługiwana wersja/profil. Preflight: brak ustalonego ImageId daje 10 bez próby autoryzacji dokumentu. Następnie priorytet diagnostyki: granice/format → scope → crypto → dopasowanie obrazu → konflikty. Jeżeli nie sprawdzono etapu, jego stan nie może sugerować sukcesu. Dla każdego stanu poza 1 zakres 108…275 oraz rewizja trust są zerowe; odrębne statusy opisują błąd. Zweryfikowana rola nadal pochodzi z `Obraz.rola`, a nie RoleHint. Informacje opisowe nie wchodzą do tego ABI.

Pole produktu w starej projekcji `Obraz` pozostaje 0 także w odpowiedzi v2; jedynym źródłem nowej tożsamości jest ogon v2 od offsetu 96. Odpowiedź v1 nadal nie udostępnia uwierzytelnienia produktu i nie dostaje nowych wartości enuma. Klient v2 nie może interpretować starego pola jako zaprzeczenia poprawnego wyniku ogona v2.

Wejście, jak v1: caller może ustawić tylko wersję/rozmiar/PID/generację; cała reszta zero. Zachować istniejące uprawnienie inspekcji, walidację pełnego zakresu R/W i map użytkownika, brak pointer overflow, exact size, wersję, rezerwy, stan procesu i pełną generację. Odczyt i kopia nie mogą oddać wykonania pomiędzy ostatecznym sprawdzeniem generacji i publikacją odpowiedzi. Wynik transportowy syscalla pozostaje odrębny od identity_status: poprawne odczytanie stanu „zły podpis” nie jest błędem user-copy. Brak wskaźników kernela, sekretów, dokumentu ani wewnętrznych buforów w odpowiedzi. Bez interfejsu mutacji.

W istniejącym natywnym widoku szczegółów Tarczy proponujemy sekcję przewijaną z etykietami:

- **Tożsamość obrazu** — pełny SHA-256, rozmiar, format BUR, PID/generacja z 117.
- **Tożsamość produktu** — pełne PublisherId + ProductLocalId, tylko po autoryzacji.
- **Tożsamość wydawcy** — pełne PublisherId; zaufany alias tylko z jawnej konfiguracji, oddzielony od opisowego autora aplikacji.
- **Uwierzytelnione wydanie** — epoch/sequence, kanał i ReleaseId. Opisowa wersja X.Y nie jest licznikiem bezpieczeństwa.
- **Klucz podpisujący** — KeyId po autoryzacji, wyraźnie inny niż wydawca.
- **Stan weryfikacji** — „Brak uwierzytelnionej tożsamości”, „Nieznany wydawca / klucz nieupoważniony”, „Niezgodność podpisu”, „Nieobsługiwane metadane”, „Tożsamość niejednoznaczna”, „Weryfikacja niedostępna” zgodnie z rzeczywistym statusem. Nie nazwać nieznanego klucza dowiedzionym złym podpisem.
- **Zweryfikowana rola systemowa** — tylko dotychczasowa rola kernela. Deklarację dokumentu ewentualnie pokazać jako „deklarowana, nie nadaje uprawnień”.

Nie zmieniać czterech kontroli runtime, filtrów zdarzeń, domen i odświeżania. Nie dodawać atrap trwałych polityk ani ikon „verified” dla samych metadanych opisowych. **W 5B.1 żadnych zmian GUI.**

## 9. Model zagrożeń i zachowanie awaryjne

Napastnik może dostarczyć lub podmienić BUR, `.tozsamosc`, `.podpis`, `opis.aplikacji`, ścieżki, nazwy, zasoby i tekst wersji; może dostarczyć poprawny podpis własnym nieupoważnionym kluczem, przekleić podpis OTA, kopiować wspólne binaria, powtarzać stare wydania i powodować OOM/I/O. Nie zakładamy tajności dokumentu ani digestów. Zaufane są bieżący kernel, jego piny/upoważnienia, poprawność istniejącej izolacji i prywatnego bufora. Kompromitacja kernela/roota projektu lub starego nieegzekwującego kernela pozostaje poza ochroną tego kontraktu.

| Zagrożenie | Obrona / jawna granica |
|---|---|
| Podszycie pod produkt/wydawcę | Scope `(publisher, product, key, component)`; brak wildcardów i automatycznego self-enrollment. |
| Zamiana pliku między weryfikacją i ładowaniem | Identyczny prywatny bufor BUR i cache SHA jednej próby; dokument wiąże size+hash, nie ścieżkę. |
| Signature substitution / cross-protocol | Stały profil, KeyId wewnątrz podpisu, domena 32 B, jawna autoryzacja klucza. Podpis OTA/BUR nie pasuje do nowego preimage. |
| Ambiguous parse, duplicate fields, overflow | Stałe offsety, exact length, limity, rezerwy zero, sort i unikalność, brak TLV i trailing bytes. |
| Forged system role | RoleHint nie ma skutku w PZB; niezależna władza kernela, stary digest Tarczy zachowany. |
| Stary PID/generacja, reuse slotu | Pełna generacja, sprawdzenie po yield, publikacja dopiero przed gotowością, cleanup wszystkich ścieżek. |
| Niezakończony zapis/corruption dokumentu | Błąd odczytu/formatu/signature/match; brak autorytatywnej tożsamości. Nie uruchamia nowego managed mode i nie rozluźnia starych reguł. |
| Wyczerpanie pamięci / za duży dokument | Limit wejścia przed alokacją, bounded parser i liczba kandydatów, prywatny lifetime, OOM jako jawny błąd tożsamości. Brak unbounded registry. |
| Usunięcie dokumentu / nieznany obraz | ImageId pozostaje możliwy; bez chronionego rejestru nie ma obietnicy ciągłości produktu/ograniczeń. |
| Podpisane złośliwe wydanie | Autoryzacja pochodzenia nie jest audytem kodu; PZB/role/ograniczenia nie zwiększają się. |
| Downgrade, stara konfiguracja trust | Brak offline anti-rollback; wymagane przyszłe decyzje i magazyn, nie fałszywy dowód z licznika. |

Żywy proces pokazuje dowód z chwili startu, nie bieżącą ocenę online „klucz nadal ważny”. Zmiana zaufania w przyszłości wymaga odrębnego wyniku dla nowych startów i istniejących domen. Nie dopisujemy kill/revoke do inspekcji.

## 10. Budżet zasobów i integracja BRB

**Koszt wykonany w 5B.1: zero nowego produkcyjnego text/rodata/data/BSS/heap/stosu.** Referencja hostowa nie jest linkowana do kernela ani aplikacji. Aktualny obraz: `.text=1243392`, `.rodata=516880`, `.data=7770208`, `.bss=3645168 B`, `__kernel_end=0xD94000`; szczegóły PT_LOAD w raporcie i dowodach. Nie mylić debug sections z pamięcią runtime ani 5A `0xD93000` z aktualnym 5A-S.

Budżet projektowy do potwierdzenia w 5B.2/3:

| Element | Limit / koszt planowany, nie pomiar kernela |
|---|---|
| Dokument | 2560 B + 1 B wykrywania nadmiaru, **heap właściciela próby**, bez pełnej drugiej kopii BUR. |
| Parser | Widoki na prywatny dokument, kilka skalarów; cel lokalnej ramki ≤512 B; żadnego `Entry[16]` na stosie. Do 16 wpisów i 120 porównań par ImageId. Czas O(N²) z N≤16, bez rekursji. |
| SHA dokumentu | Jeden przebieg D_SIGNATURE+body i jeden D_RELEASE+body, max 2304 B body; hash BUR ponownie tylko gdy cache nie ma poprawnego pełnego wyniku. Nie maskować błędu SHA. |
| RSA | Jedno RSA-2048 verify na dokument; istniejący mbedTLS alokuje bignum. Szczyt heap i najgłębszy stos **UNKNOWN przed implementacją i pomiarem**. Nie zakładać braku OOM. |
| Wynik / v2 | 224 B więcej niż v1, odpowiedź 320 B. Przy 16 slotach sidecar wzrósłby z 1280 do 4864 B, **+3584 B BSS**, jeżeli wybrano ten prosty układ. To rachunek projektu, nie dokonana alokacja. |
| Piny | Proponowany pilot: ≤16 kluczy po budżecie 320 B i ≤32 dokładne wpisy scope po 128 B: do 9216 B rodata. Realne `sizeof`, układ i liczby wymagają pomiaru/akceptacji. Brak mutowalnego scratch globalnego. |
| Wiele kandydatów | Maks. 4, przetwarzane kolejno, nie 4 pełne buforowane obrazy/dokumenty. Do 4 ograniczonych wyników; konflikty i nadmiar jawne. Pierwszy loader detached ma tylko jeden kandydat. |

Nie przydzielać 256 rekordów polityk ani rejestru instalacji. Weryfikacja opcjonalna nadal może mieć koszt operacyjny (alokacja, latencja, CPU), mimo braku nowych odmów admission. Potrzebne pomiary OOM, cleanup, przerwań i crypto-yield. Parser nie może korzystać ze wspólnej statycznej pamięci narażonej na reentrancy. Pełny dokument nie może leżeć na stosie BWS/loadera.

Zachować hard limit **6144 B**, warning **3072 B**, canaries i guards. Zastane 188 `.su`, 8923 funkcje, 166/166 expected, max **6032 B**, 37 warnings. Ponowny odczyt zastanych rekordów nie jest nowym pełnym rebuildem stosu. 5A-S ma PASS ramek i PARTIAL całych call-chainów; suma loadera 2096, dispatchera 592 i weryfikatora RSA 1264 B nie obejmuje wszystkich wywołań crypto/PSF/IRQ. Żaden wyliczony tu budżet parsera nie daje dowodu całego stosu.

Rzeczywisty ASSERT bieżącego linkera to `0xF00000`; BRB raportował osobny próg `0xE00000`. Zapas od obecnego końca wynosi odpowiednio 1490944 B i 442368 B, ale **stosowalność progu integracyjnego pozostaje nierozstrzygnięta**. Nie zwiększamy limitów. Nowe piny, kod parsera, metadane osadzonych aplikacji i BWS v2 zużyją część zapasu. Obie gałęzie budowane osobno nie dowodzą, że obraz po integracji się zmieści.

Ryzyka konfliktów z niezależnym `feature/bootloader`: generowanie kluczy/metadanych i digestów aplikacji, pakowanie release/dev, zmiany loadera/systemowego zaufania, crypto-yield, BWS allocation, layout obrazu i pokrycie `.su`. Dopiero wspólny zatwierdzony przegląd faktycznych wersji może rozstrzygnąć konflikt. Nie przełączano ani nie scalano BRB. PMM/VMM/HHDM/CR3/page tables, scheduler, linker, bootloader, GRUB, ASLR/NX/W^X/SMEP/SMAP i izolacja Ring 3 pozostają poza zmianą.

## 11. Wektory i plan weryfikacji implementacji

[Referencja hostowa](referencja-etap5b1/README.md) zawiera dokładny encoder, parser-oracle w Pythonie, wykonywalne przypadki i binarne dokumenty. Używa **jawnego historycznego klucza TESTOWEGO**, nie klucza produkcyjnego i nie nowego źródła zaufania. Te same dokumenty sprawdzono również przez vendored Mbed TLS w izolowanym adapterze hostowym. To potwierdza wykonalność profilu i bajtów, **nie implementację kernela ani bezpieczeństwo przyszłego parsera C++**.

Wektory obejmują valid main/worker v2/v1, błędny size/SHA/format, każdy zmieniony bajt syntetycznych oryginalnych obrazów, błędny publisher/product, brak scope komponentu, nieznany klucz, self-sign, generic signature misuse, RoleHint bez grantu, duplikaty komponentów/obrazów, złe wersje/profile/flagi/rezerwy, złe długości/count/size overflow, truncation/trailing bytes, substitution, złą domenę, brak dokumentu, błąd crypto, różne produkty i wydania, konflikty i limit kandydatów. Obrazy syntetyczne oznaczono jako **nie walidowane przez loader**. Referencja zawiera także dokument dla bieżących prawdziwych `przegladarka.bin` i `husarz_worker.bin`, sprawdzany hostowo; nie jest to dowód obsługi dokumentu przez loader. Przy implementacji C++ należy odtworzyć oba rodzaje wektorów.

Wymagane bramki 5B.2 — osobny etap po akceptacji kontraktu:

1. Testy bajt-po-bajcie encoder↔parser C/C++, wszystkie pozytywne i negatywne wektory. Sprawdzać exact preimage/ReleaseId/KeyId z niezależnym oracle, bez pożyczania tej samej wadliwej funkcji do oczekiwanego wyniku.
2. ASan + UBSan + LSan całego nowego parsera i wspólnego crypto; fault injection każdego `mbedtls_*`/alokacji, częściowy odczyt, crypto-yield i cleanup. Prawidłowy podpis nie może maskować nieupoważnionego podmiotu. Sprawdzać outstanding allocations=0 także po porażce.
3. Fuzzing raw/structured: długości 0…2561+, wszystkie count/offsety, rezerwy, duplikaty, podpisy, overflow u16/u32/u64, generator poprawnych podpisanych granicznych dokumentów. Limit czasu/heap/RSA calls na wejście; infrastruktura lub timeout nie są sukcesem testu.
4. Mutacje: wyłączyć każdą kontrolę size/hash/scope/sort/unique/domain/role/pointer/generation; test musi zabić mutanta przez asercję zachowania, nie błąd kompilacji. Zachować **50 dotychczasowych przypadków**, dodać nowe osobno z control run i jawnie odrębnymi nieudanymi eksperymentami.
5. Globalny świeży `make test-stos-jadra` z pełnym expected coverage i progami 6144/3072; dopiero potem normalny rebuild. Pomiary wszystkich sekcji/PT_LOAD/kernelend oraz żywego szczytu heap i stosu. Brak regresji stack guards/canaries i brak powiększania limitów.
6. Benchmark: warm-up, min. 1000 prób, median/p95/p99/max osobno parser, SHA metadata, RSA, cały resolver. Osobno host, QEMU guest i fizyczny sprzęt. Nie przenosić nanosekund Python hosta do kosztu kernela.

Wymagane bramki 5B.3 — **dodatkowa akceptacja przed integracją**:

1. Prawdziwy loader BUR1 i BUR2: ten sam prywatny buffer, wymiana pliku między odczytem i gotowością, post-start replace/delete/rename/copy, weryfikacja przed pierwszą instrukcją. Wszystkie dotychczasowe pułapy, maski i admission identyczne z kontrolą bez metadanych.
2. Desktop, BWS start, worker/service/system app, existing-instance activation. Błąd metadanych nie zmienia obecnego „already-running”; nowa próba nie przepina sidecara żywej instancji. Failed load, cancelled launch, OOM na każdym kroku, slot reuse, PID reuse i pełne stale generation; ponowna walidacja po crypto-yield.
3. Realny handler 117 v1/v2: dokładne rozmiary, zła wersja, rezerwy, wrap pointer, częściowo mapowany zakres, readonly output, caller bez uprawnienia, nieżywy proces i generation mismatch. Brak wycieku pointerów, sekretów i niezweryfikowanych pól.
4. Natywna Tarcza w izolowanym disposable QEMU na dev ISO: właściwe ID, signed/unknown/malformed/ambiguous/no-metadata; RoleHint bez roli; brak fikcyjnego wydawcy. Wszystkie filtry, domeny i cztery runtime controls, Husarz z workerem, telemetry i zwykła powłoka bez regresji. Stare aplikacje/klient v1 nadal działają.
5. Sfałszowany RoleHint/Tarcza produkt nie nadaje bitu 12. Do upoważnionego produktu można podpisać GUI i worker z innymi ImageId; ich pułapy/role pozostają niezależne. Podpis innego produktu tym samym kluczem bez scope nie uwierzytelnia go.
6. Badania przeciw usunięciu/ukryciu sidecara, kopii wspólnego binarium i konfliktom wydań mają wykazać **ograniczenie standard mode**, a nie pozorny sukces polityk. Downgrade pozostaje crypto-valid; anti-rollback, storage i migracja polityk są NOT IMPLEMENTED.

Testy przyszłych runtime generation/OOM/GUI nie są uznawane za wykonane przez referencję. Aktualnie uruchomione regresje 5A dowodzą zachowania niezmienionej implementacji, nie integracji produktu.

## 12. Alternatywy i decyzje właściciela

Odrzucone dla pierwszego kontraktu: JSON bez pełnej kanonizacji (kolejność, Unicode, liczby i duplikaty), ogólny TLV (duplikaty i reguły critical), CBOR z szerokim parserem (większy zakres walidacji), osadzanie w BUR (zmiana formatu i cykle hasha), produkt z nazwy/ścieżki/unsigned manifestu, automatyczna tożsamość wydawcy z self-signed klucza, automatyczny system role z release signature. Deterministyczny CBOR z bardzo małym profilem pozostaje alternatywą przyszłą, jeżeli limit stałej listy okaże się niewystarczający. Stałe pola kosztują rezerwy i mniej elastyczności, ale umożliwiają audyt offsetów i skończonych granic.

Poniższe decyzje wymagają **konkretnej akceptacji kontraktu**, nie są domniemane z D02:

| Decyzja | Rekomendacja / etap |
|---|---|
| B01 Serializacja | Zaakceptować 256 + N×128 + 256 B, N 1–16, dokładne tabele i reserved=0. **5B.2**: sam parser/encoder i testy. |
| B02 Profil i domain separation | RSA-2048/e65537/PKCS1v15/SHA256, dokładne etykiety 32 B, KeyId i ReleaseId. **5B.2**: wspólny prymityw istniejącego Mbed TLS; bez zmiany legacy protokołów. |
| B03 Podmioty | Opaque PublisherId32 i ProductLocalId32, ComponentId16, pełna para ProductId64; zmiana wobec szkicu ASCII/genesis-key wymaga zgody. |
| B04 Trust | Jawne immutable exact scopes w kernel build, bez automatycznego enrollment. **Osobno wskazać prawdziwe klucze i scope** przed wdrożeniem; testowy klucz nigdy domyślny. Pilot 16 keys/32 component scopes to budżet do potwierdzenia, nie gotowa tabela. |
| B05 Wydania | `(epoch,sequence)` globalne dla produktu/kanałów, ReleaseId=hash body; konflikt pary nie rozstrzygany „najbardziej liberalnie”. Brak anti-downgrade w tym etapie. |
| B06 Konflikty | Duplikaty obrazów w dokumencie zabronione; różne autoryzowane deklaracje tego samego obrazu bez kontekstu → ambiguous. Brak obietnicy wykrycia ukrytych sidecarów bez rejestru. |
| B07 Dostarczenie | Detached `<bur>.tozsamosc`, ta sama koperta później w Cebuli; obecne `.podpis` i admission bez zmian. **5B.3 dopiero po osobnej akceptacji integracji**. |
| B08 Odczyt/UI | 117 v2 320 B z zachowaniem v1; projekt native UI i +3584 B potencjalnego sidecara. **5B.3**, nie alokować syscalla i nie zmieniać GUI teraz. |
| B09 Role | RoleHint wyłącznie deklaracja; dokładny digest Tarczy/bit12 pozostaje. Nowy SystemRoleGrant i rezygnacja z digest pinningu wymagają **osobnej decyzji poza tym wdrożeniem**. |
| B10 Dalsze mechanizmy | Rotacja, revocation, transfer, signed authorizations, Cebula container/resources, InstallId, rejestr/magazyn/polityki, managed mode i rollback **odroczone**. Nie implementować ich jako „niezbędnych helperów”. |

Proponowana kolejność: akceptacja B01–B06 → 5B.2 izolowany kernel-compatible parser i wspólny crypto z testami oraz pomiarami → oddzielne przyjęcie wyników i B07–B08 → 5B.3 loader/sidecar/read-only 117/UI → akceptacja funkcjonalna i bezpieczeństwa. Samo przygotowanie niniejszego pakietu nie autoryzuje następnego kroku.

**Etap 4 pozostaje PARTIAL dla rezerwacji legacy. Etap 5A-S pozostaje PASS dla audytu indywidualnych ramek i PARTIAL dla pełnej analizy kumulacyjnej. Produkcja pozostaje BLOCKED przez niezależny audyt metadanych GRUB.** Nie deklarujemy trwałych polityk, uwierzytelnionych produktów w działającym OS, Tarczy 1.0 ani gotowości produkcyjnej.
