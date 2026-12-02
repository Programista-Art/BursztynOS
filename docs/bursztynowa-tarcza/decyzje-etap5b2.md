# Decyzje właściciela i uściślenia kontraktu — etap 5B.2

2 grudnia 2026. Dokument rejestruje zatwierdzone przez właściciela decyzje **B01–B06** z [kontraktu 5B.1](kontrakt-tozsamosci-etap5b1.md) oraz dodatkowe wymagania bezpieczeństwa wprowadzone dla realizacji **wyłącznie etapu 5B.2** (samodzielny, zgodny z jądrem parser, koder kanoniczny, walidator konfiguracji zaufania, weryfikator kryptograficzny i ograniczony resolver tożsamości aplikacji). Historyczne dokumenty (`decyzje-etap5a.md`, `kontrakt-tozsamosci-etap5b1.md`, `raport-etap5b1.md`, referencja i wektory 5B.1) pozostały niezmienione.

Nazwa **BSTA** (*Bursztynowy System Tożsamości Aplikacji*) pozostaje terminem roboczym; nie przemianowano modułów ani nie dodano konkurencyjnego podsystemu weryfikacji podpisów.

## 1. Status decyzji B01–B10

| Decyzja | Status w 5B.2 | Zakres i dodatkowe uściślenia bezpieczeństwa |
|---|---|---|
| **B01** Serializacja | **ZATWIERDZONA** | Dokładny format binarny `BSTAID01` v1: nagłówek `256 B`, `N=1..16` wpisów po `128 B`, podpis `256 B`, rozmiar `640–2560 B`, little-endian, rezerwy zero, ścisłe sortowanie `ComponentId`, zakaz duplikatów `(rozmiar, SHA-256)`. Dekodowanie wyłącznie jawnie po bajtach (bez rzutowania bufora na struktury C/C++). BUR v1 i BUR v2 bez zmian. |
| **B02** Profil i separacja dziedzin | **ZATWIERDZONA z obowiązkową separacją kluczy** | RSA-2048, `e=65537`, PKCS#1 v1.5, SHA-256; dokładne 32-bajtowe etykiety `D_SIGNATURE`, `D_RELEASE`, `D_KEY` dopełnione zerami; niezmienne wyliczanie `KeyId` i `ReleaseId`. Wspólny prymityw `KryptoWeryfikacja` na vendored Mbed TLS 2.28.8 bez alternatywnych algorytmów i fallbacków. Weryfikacja separacji władz po **kanonicznych parametrach `N` i `E`** (nie po odcisku DER SPKI vs `KeyId`). |
| **B03** Podmioty | **ZATWIERDZONA** | Nieprzezroczyste niezerowe `PublisherId[32]`, `ProductLocalId[32]`, pełna para `ProductId = PublisherId || ProductLocalId`, lokalne `ComponentId[16]`. Tożsamość wydawcy niezależna od bieżącego klucza podpisującego. |
| **B04** Model zaufania | **ZATWIERDZONA wyłącznie jako mechanizm** | Niezmienne, dokładne zakresy `(PublisherId, ProductLocalId, KeyId, ComponentId)` bez wildcardów, bez automatycznego enrollmentu i bez zaufania z metadanych opisowych. Pilotażowy budżet `16` kluczy / `32` zakresów. **Brak zatwierdzonych kluczy produkcyjnych i zakresów.** Pusta konfiguracja `{}` jest poprawna i nikogo nie uwierzytelnia. |
| **B05** Wydania | **ZATWIERDZONA** | `(epoch:u64, sequence:u64)` ze wspólną sekwencją między kanałami produktu; kanał (`0..2`) zachowywany w wyniku autorytatywnym; `ReleaseId = SHA256(D_RELEASE || body)` nie jest numerem porządkowym wersji. Brak trwałej historii wydań i anti-rollback. |
| **B06** Rozstrzyganie konfliktów | **ZATWIERDZONA z zaostrzoną semantyką konserwatywną** | Maksymalnie `4` kandydatów przetwarzanych kolejno; nadmiar → `Stan::Limit` bez obcinania; deduplikacja wyłącznie dokładnych kopii poprawnych rozmiarów; wiele różnych uwierzytelnionych deklaracji tego samego obrazu → `Stan::Niejednoznaczna` (nigdy wybór pierwszego, najnowszego ani bardziej uprzywilejowanego). **Nowe uściślenie 5B.2:** niepewny błąd kandydata (`BrakPamieci`, `CryptoBlad`, `CryptoNiedostepne`, `ZlaKonfiguracja`) tłumi odrębnego poprawnego kandydata i wymusza jawny wynik niepewny zamiast pozornej jednoznaczności. Nieodkryty dokument pozostaje poza zasięgiem lokalnego resolvera. |
| **B07** Dostarczenie i loader | **ODROCZONA do 5B.3** | Brak integracji z loaderem BUR, brak odkrywania `<bur>.tozsamosc`, brak zmian admission i `.podpis`. |
| **B08** Odczyt BWS 117 v2 i GUI | **ODROCZONA do 5B.3** | Brak nowego numeru BWS, brak implementacji 117 v2, brak zmian w natywnym GUI Tarczy, brak sidecara produktu w procesach. |
| **B09** Role systemowe | **BEZ ZMIAN** | `RoleHint` jest wyłącznie podpisaną deklaracją wydawcy i nie nadaje roli ani uprawnień PZB. Autoryzacja Tarczy przez dokładny digest i bit 12 pozostaje nienaruszona. |
| **B10** Mechanizmy zaawansowane | **ODROCZONA w całości** | Brak PKI wydawców, rotacji, odwołania, transferu, trybu zarządzanego, trwałego magazynu, trwałych polityk i instalacji Cebuli. |

## 2. Dodatkowe uściślenia kontraktowe udokumentowane w 5B.2

1. **Kompletne dopasowanie rzeczywistych właściwości obrazu:** wynik wymaga zgodności pełnego `ImageId` (algorytm `SHA-256`, dokładny rozmiar oryginalnego BUR, pełne 32 B SHA-256), rzeczywistego formatu BUR (`1` lub `2`), rzeczywistej architektury (`0x003e`) oraz **rzeczywiście zwalidowanego ABI BWS (`1`)** dostarczonego przez wywołującego — nigdy wywodzonego z niezaufanego dokumentu.
2. **Autoryzacja całej listy komponentów:** każdy z `N` wpisów w podpisanym dokumencie musi posiadać dokładny wpis `Zakres`, nie tylko komponent dopasowany do badanego obrazu.
3. **Wyzerowanie pól autorytatywnych przy każdym błędzie:** każdy wynik inny niż `Stan::Uwierzytelniona` zwraca w pełni wyzerowaną strukturę `Tozsamosc`, bez zachowywania częściowo zdekodowanych pól i bez wskaźników do buforów wejściowych.
4. **Deterministyczny, niezależny od kolejności priorytet diagnostyki:** `ZlaKonfiguracja (100) > BrakPamieci (99) > CryptoBlad (98) > CryptoNiedostepne (97) > Niejednoznaczna (90) > NiezgodnyPodpis (80) > BrakZakresu (70) > NieznanyKlucz (60) > Nieobslugiwane (50) > ZlyFormat (40) > NiezgodnyObraz (30)`; pole `diagnostyka` jest niezależną od kolejności bitmapą bitów `1ULL << uint32_t(Stan)`.
5. **Reprezentant podpisu `>= N`:** błąd Mbed TLS `MBEDTLS_ERR_RSA_PUBLIC_FAILED + MBEDTLS_ERR_MPI_BAD_INPUT_DATA` jest klasyfikowany jako rozstrzygająco niepoprawny podpis (`NiezgodnyPodpis`), a nie jako niepewny błąd wewnętrzny crypto — dzięki temu nie pozwala napastnikowi sztucznie zablokować poprawnego kandydata spreparowanym podpisem `0xFF…FF`.
6. **Zabezpieczenie przed luką OOM w vendored Mbed TLS 2.28.8 (`exp_mod`):** `mbedtls_mpi_exp_mod` w vendored 2.28.8 wywołuje `mbedtls_mpi_get_mont_r2_unsafe(&RR, N)` bez sprawdzenia kodu zwrotnego. Wspólny prymityw `KryptoWeryfikacja::rsa_sha256` oblicza `c.RN` przed wywołaniem `mbedtls_rsa_rsassa_pkcs1_v15_verify` ze sprawdzeniem każdego wywołania MPI, dzięki czemu każdy OOM daje deterministyczne `BrakPamieci` i pełne sprzątanie bez korupcji stanu.
7. **Kontrakt czasu życia przy `BURSZTYN_CRYPTO_YIELD`:** zarówno `Widok`, jak i `Zaufanie` wyłącznie pożyczają niezmienne bufory/tablice właściciela; nie istnieje żaden mutowalny globalny bufor roboczy; wywołujący musi utrzymać bufory i snapshot zaufania przy życiu przez całą synchroniczną operację (w tym przez punkty oddania wykonania).

## 3. Procedura kontrolowanego przez właściciela wpisywania materiału zaufania (przyszłe wdrożenie)

W etapie 5B.2 **nie utworzono żadnego klucza prywatnego ani nie wpisano żadnych kluczy lub zakresów produkcyjnych** (domyślna konfiguracja pozostaje pusta `{}`). Gdy właściciel zdecyduje o włączeniu zaufanych podmiotów w przyszłym etapie (5B.3+):

1. **Wygenerowanie odrębnej pary kluczy poza repozytorium (offline):** klucz RSA-2048 (`e=65537`, najstarszy bit `N` ustawiony, `N` nieparzyste) przeznaczony wyłącznie dla BSTA — **bezwzględnie różny** od klucza release BUR/OTA (`AKTUALIZACJA_KLUCZ_N`, odcisk DER `aceba052f909631385b44e41468093b82cc27e109f979ec6d09b56ac743f2d86`). Klucz prywatny nigdy nie trafia do repozytorium ani do jądra.
2. **Przydział nieprzezroczystych identyfikatorów przez właściciela:** losowe niezerowe `PublisherId[32]`, `ProductLocalId[32]` oraz `ComponentId[16]` dla każdego komponentu z osobna (bez współdzielenia między niepowiązanymi produktami).
3. **Wyznaczenie i niezależna weryfikacja `KeyId`:** wyliczenie `SHA256(D_KEY || le16(1) || le16(1) || N[256]BE || 01 00 01)` z publicznych bajtów `N, E` oraz weryfikacja dwoma niezależnymi narzędziami.
4. **Wygenerowanie stałych tablic `const` (rodata) z jawną rewizją:** wpisanie wyłącznie publicznych `KluczZaufany` (≤16) i jawnych `Zakres` (≤32) oraz podniesienie `rewizja` (diagnostyka, nie anti-rollback) w pliku zatwierdzonym w przeglądzie zmian właściciela.
5. **Obowiązkowa bramka walidacji build/boot:** uruchomienie `TozsamoscProduktu::waliduj()` nad wygenerowaną konfiguracją w testach buildowych oraz przy inicjalizacji zaufanego snapshotu (fail-closed: każdy błąd konfiguracji blokuje użycie tabeli i jest odrzucany przed weryfikacją dokumentów). Historyczny klucz testowy (`narzedzia/aktualizacje/klucz-testowy-prywatny.pem`) **nigdy** nie może zostać wpisany do normalnego jądra ani obrazu deweloperskiego/produkcyjnego.

## 4. Niezależne znalezisko w OTA wymagające osobnej decyzji

Podczas audytu kryptograficznego (Faza 4) potwierdzono w niezmodyfikowanych fragmentach `jadro/aktualizacja/aktualizacja.cpp` trzy wywołania `aktualizacja_sha256(...)`, które ignorują zwracaną wartość `bool`:

- `jadro/aktualizacja/aktualizacja.cpp:839` — weryfikacja zapisanego pliku w ESP (`h_esp` pozostaje niezainicjalizowaną zawartością stosu w razie błędu SHA-256),
- `jadro/aktualizacja/aktualizacja.cpp:940` — obliczanie skrótu jądra slotu (`sha_jadra`),
- `jadro/aktualizacja/aktualizacja.cpp:1192` — ścieżka autotestu OTA.

Zgodnie z ograniczeniem zakresu etapu 5B.2 **nie dokonano cichej przebudowy OTA**. Ewentualna naprawa tych trzech wywołań (sprawdzenie zwrotu `bool` i fail-closed w ESP/slot verification) wymaga osobnej akceptacji właściciela.

## 5. Pozostałe decyzje wymagane przed etapem 5B.3

1. **B07:** formalna akceptacja integracji z loaderem BUR (odkrywanie `<bur>.tozsamosc`, limit ścieżki 80 B, brak zastępowania `.podpis`, zachowanie istniejących reguł admission i aktywacji istniejącej instancji).
2. **B08:** formalna akceptacja rozszerzenia `BWS 117 v2` (`320 B`, zachowanie `v1` `96 B`), układu sidecara produktu w procesach (`+3584 B` BSS w modelu 16 slotów) oraz zmian w natywnym GUI Tarczy.
3. **Materiał zaufania dla 5B.3:** decyzja, czy w 5B.3 jądro startuje z pustą tablicą zaufania `{}` (testy integracyjne na odizolowanych konfiguracjach testowych), czy właściciel zatwierdzi pierwszy zestaw jawnych publicznych kluczy/zakresów według sekcji 3.
4. **Budżet obrazu przy integracji BRB:** rozstrzygnięcie progu `0xE00000` (BRB) vs `0xF00000` (aktualny linker `feature/tarcza`), przy obecnym `__kernel_end = 0xD96000`.
5. **Niezależna poprawka OTA SHA:** zgoda (lub odroczenie) na naprawę ignorowanych kodów zwrotnych `aktualizacja_sha256` w liniach 839, 940 i 1192 `jadro/aktualizacja/aktualizacja.cpp`.
6. **Produkcja pozostaje BLOCKED:** niezależny audyt metadanych GRUB (`6` znalezisk ścieżek źródłowych w modułach GRUB i `BOOTX64.EFI`) pozostaje nierozstrzygnięty poza zakresem 5B.
