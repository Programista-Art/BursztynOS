# Raport etapu 5B.2 — implementacja kontraktu uwierzytelnionej tożsamości aplikacji

2 grudnia 2026. **Implementacja etapu 5B.2 (samodzielny, zgodny z jądrem parser, koder kanoniczny, walidator konfiguracji zaufania, wspólny prymityw weryfikacji kryptograficznej i ograniczony resolver): PASS w zatwierdzonym zakresie. Etap 5B.2 jest gotowy do akceptacji właściciela.**

Nie wykonano integracji etapu 5B.3: w działającym systemie nadal nie ma ładowania plików `.tozsamosc`, publikacji uwierzytelnionego `ProductId`/`PublisherId` dla żywych procesów, rozszerzenia `BWS 117 v2`, zmian w natywnym GUI Tarczy, trwałych polityk ani chronionego magazynu. Nazwa **BSTA** (*Bursztynowy System Tożsamości Aplikacji*) pozostaje terminem roboczym.

Dokumenty powiązane:
- [Zatwierdzony kontrakt 5B.1](kontrakt-tozsamosci-etap5b1.md) (niezmieniony)
- [Decyzje i uściślenia 5B.2](decyzje-etap5b2.md) (osobny wersjonowany dokument decyzji + procedura kontrolowanego enrollmentu)
- [Inwentarz źródeł i sumy SHA-256](inwentarz-etap5b2.md)
- Kompletny pakiet decyzji i dowodów do pobrania: `docs/bursztynowa-tarcza/dowody/etap5b2.zip`

## 1. Zweryfikowany punkt wyjścia (Faza 1)

| Element | Zweryfikowany stan rzeczywisty |
|---|---|
| Gałąź | `feature/tarcza` |
| Commit `HEAD` | `2a88128e2c54ea7d1e1741bdebe60d85a208bf25` (zacommitowany pakiet 5B.1; historyczny `85c277f13fd484e234d0b0dd37ecf81a58010526` był wcześniejszym punktem odniesienia raportu 5B.1) |
| Miejsce na dysku | `415 GiB` wolne (7% zajętości z `466 GiB`) |
| Kompilatory | GCC/G++ `13.4.0` (`x86_64-linux-gnu-gcc-13`, `x86_64-linux-gnu-g++-13`, `gcc-13`, `g++-13`), zachowany pipeline Gemini |
| Baseline build | `make check-tools`, `make -j4 all`, `make -j4 iso-dev` — wszystkie exit 0 ([baseline-build.json](dowody/etap5b2/baseline-build.json)) |
| Ochrona historii i gałęzi | Nie przełączano gałęzi, nie scalano BRB, nie modyfikowano dokumentów/wektorów 4/5A/5A-S/5B.1, nie utworzono repo/gałęzi/worktree, nie wykonywano commit/push/merge/reset/stash |

## 2. Zatwierdzone decyzje B01–B06 i pliki implementacji

Szczegółowy zapis decyzji `B01–B06` oraz dodatkowych uściśleń bezpieczeństwa znajduje się w [decyzje-etap5b2.md](decyzje-etap5b2.md).

### 2.1. Rzeczywiste pliki i interfejsy C++

1. **[jadro/fs/krypto_weryfikacja.h](../../jadro/fs/krypto_weryfikacja.h)** — minimalny, współdzielony wewnętrzny prymityw oparty wyłącznie na vendored Mbed TLS `2.28.8`:
   - `KryptoWeryfikacja::Stan`: `Ok`, `NiezgodnyPodpis`, `BrakPamieci`, `ZlyKlucz`, `Niedostepne`, `Blad`, `ZlyArgument`.
   - `KryptoWeryfikacja::sha256(const Fragment*, size_t, uint8_t out[32])` — kontrolowane strumieniowe SHA-256 do 4 fragmentów, wynik publikowany wyłącznie po całkowitym sukcesie, bufor pośredni zerowany na wyjściu.
   - `KryptoWeryfikacja::sprawdz_klucz(const uint8_t* n, size_t nb, const uint8_t* e, size_t eb)` — walidacja publicznego klucza RSA przez `mbedtls_rsa_import_raw`, `mbedtls_rsa_complete` i `mbedtls_rsa_check_pubkey`.
   - `KryptoWeryfikacja::rsa_sha256(const uint8_t* n, size_t nb, const uint8_t* e, size_t eb, const uint8_t hash[32], const uint8_t sig[256])` — weryfikacja RSA-2048 PKCS#1 v1.5 nad gotowym 32-bajtowym skrótem SHA-256 (bez podwójnego haszowania), z kontrolowanym pre-obliczeniem `c.RN` przed `mbedtls_rsa_rsassa_pkcs1_v15_verify` i sprzątaniem `mbedtls_rsa_free(&c)` na każdej ścieżce wyjścia.
   - Wykorzystywany wspólnie przez `jadro/fs/podpis_paczki.cpp`, `jadro/aktualizacja/aktualizacja.cpp` oraz `jadro/fs/tozsamosc_produktu.cpp` bez duplikacji kodu RSA i bez zmiany bajtów ani semantyki zwrotów istniejących protokołów BUR/OTA.

2. **[jadro/fs/tozsamosc_produktu.h](../../jadro/fs/tozsamosc_produktu.h)** i **[jadro/fs/tozsamosc_produktu.cpp](../../jadro/fs/tozsamosc_produktu.cpp)** — samodzielny moduł kontraktu `BSTAID01` v1 (kompiluje się z `0` ostrzeżeniami pod `-Wall -Wextra -Wpedantic` jako `tozsamosc_produktu.o`, bez wywołań w loaderze, BWS i UI):
   - Stałe: `MAKS_DOKUMENT=2560`, `MAKS_KOMPONENTOW=16`, `MAKS_KANDYDATOW=4`, `MAKS_KLUCZY=16`, `MAKS_ZAKRESOW=32`, 32-bajtowe etykiety `D_SIGNATURE`, `D_RELEASE`, `D_KEY` ze `static_assert(sizeof(...) == 32)`.
   - `parsuj(Bufor, Widok&) -> Stan` — ograniczony parser kanoniczny z jawnym dekodowaniem bajtów LE, sprawdzaniem pełnej dostępności bufora i brakiem przepełnienia adresu (`zakres`).
   - `Widok::naglowek(Naglowek&)`, `Widok::wpis(size_t, Wpis&)`, `Widok::body()`, `Widok::podpis()` — widoki wyłącznie pożyczające prywatny niezmienny bufor właściciela.
   - `koduj(const Naglowek&, const Wpis*, size_t, Bufor podpis, uint8_t*, size_t) -> Stan` — koder kanoniczny z kontrolą nakładania buforów, round-trip walidacją przez `parsuj` i zerowaniem bufora wyjściowego przy błędzie. Brak operacji podpisu prywatnego i brak kluczy prywatnych w jądrze.
   - `identyfikator_klucza(const Klucz&, uint8_t out[32]) -> Stan` — `SHA256(D_KEY || le16(1) || le16(1) || N[256]BE || E[3]BE)`.
   - `waliduj(const Konfiguracja&, Zaufanie&) -> Stan` — walidator niezmiennej konfiguracji zaufania.
   - `autoryzuj(const Widok&, const Zaufanie&, const KluczZaufany*&) -> Stan` — weryfikacja znanego klucza oraz dokładnych zakresów dla **wszystkich** zadeklarowanych komponentów dokumentu.
   - `skrot_dokumentu(const Widok&, bool release, uint8_t out[32]) -> Stan` — `SHA256(D_SIGNATURE || body)` oraz `ReleaseId = SHA256(D_RELEASE || body)`.
   - `weryfikuj(const Widok&, const KluczZaufany&) -> Stan` — weryfikacja podpisu RSA-2048 nad `SHA256(D_SIGNATURE || body)`.
   - `dopasuj(const Widok&, const Obraz&, Wpis&) -> Stan` — dokładne dopasowanie pełnego `ImageId`, formatu BUR, architektury i rzeczywiście zwalidowanego ABI BWS.
   - `rozstrzygnij(const Bufor*, size_t, const Zaufanie&, const Obraz&) -> Wynik` — ograniczony resolver (≤4 kandydatów) z deterministyczną, niezależną od kolejności semantyką błędów i `static_assert(sizeof(Tozsamosc) == 176)`.

## 3. Gwarancje formatu, separacji władz, dopasowania obrazu i resolvera

### 3.1. Kanoniczność i ograniczenia parsera (Faza 3)
- Brak reinterpretacji bajtów jako struktur C/C++, brak rekursji, brak `Entry[16]` lub całego dokumentu na stosie (ramka `parsuj` = **64 B**).
- Kolejność kontroli: rozmiar `[640, 2560]` i brak wrap wskaźnika → magic `BSTAID01` → `format_version=1` → `header_bytes=256`, `entry_bytes=128`, `signature_bytes=256`, `entry_count ∈ [1, 16]` → `total_bytes == b.rozmiar == 512 + 128 * count` → profile `1/1/1`, `flags=0` → niezerowe `PublisherId`, `ProductLocalId`, `AuthorizedSigningKeyId`, `sequence != 0` → `channel <= 2`, `target_architecture == 0x003e` → `104 B` rezerw zero → dla każdego wpisu: niezerowy i ściśle rosnący `ComponentId`, `bur_format ∈ {1,2}`, `architecture == 0x003e`, `bws_abi == 1`, `image_digest_algorithm == 1`, `RoleHint ∈ {0,1}`, `executable_bytes ∈ [60|160, 128 MiB]`, `60 B` rezerw zero oraz brak duplikatów par `(executable_bytes, SHA-256)`.
- Odrzucane są obcięcia (sprawdzono wszystkie `0..767 B`), bajty nadmiarowe (`+1 B`), dokumenty sklejone (`2×`), `count=0`, `count=17`, przepełnienia długości (`SIZE_MAX`) oraz pojedyncza zmiana każdego z `768` bajtów dokumentu.

### 3.2. Separacja władz kryptograficznych i bezpieczeństwo konfiguracji zaufania (Fazy 4–6)
- `waliduj()` odrzuca ponowne użycie bieżącego klucza release BUR/OTA jako klucza tożsamości aplikacji poprzez bezpośrednie porównanie kanonicznych parametrów RSA **`N[256]` i `E[3]`** z `AKTUALIZACJA_KLUCZ_N` i `AKTUALIZACJA_KLUCZ_E` (z `static_assert` rozmiaru 256 B i `e=65537`), niezależnie od różnic domen haszowania między odciskiem DER SPKI a `KeyId`.
- Walidacja odrzuca również: nieobsługiwane profile (`algorytm != 1`, `kodowanie != 1`), błędny profil RSA (brak najstarszego bitu `N`, parzyste `N`, `E != {1,0,1}`), błędy `mbedtls_rsa_check_pubkey`, niezgodny `KeyId`, duplikaty i konflikty `KeyId`, duplikaty rekordów `Zakres`, zerowe identyfikatory, rekordy `Zakres` wskazujące nieistniejący klucz oraz przekroczenie limitów `16` kluczy / `32` zakresów.
- Pusta konfiguracja `{}` jest poprawna (`waliduj({}, empty) == Stan::Ok`) i nie uwierzytelnia żadnego wydawcy (`Stan::NieznanyKlucz`, `rsa == 0`).
- Nie utworzono żadnego klucza prywatnego ani nie wbudowano testowego klucza referencyjnego do jądra lub dev ISO. Procedura kontrolowanego przez właściciela przyszłego enrollmentu znajduje się w [decyzje-etap5b2.md §3](decyzje-etap5b2.md#3-procedura-kontrolowanego-przez-właściciela-wpisywania-materiału-zaufania-przyszłe-wdrożenie).
- **Oddzielne znalezisko audytu OTA:** w `jadro/aktualizacja/aktualizacja.cpp` potwierdzono 3 niezmienione wywołania `aktualizacja_sha256` ignorujące wynik `bool` (linie **839**, **940** i **1192**). Zgodnie z Fazą 4 nie zmieniono zachowania OTA bez osobnej autoryzacji właściciela.

### 3.3. Dokładne dopasowanie obrazu (Faza 7)
- `dopasuj()` porównuje dostarczony autorytatywny `TozsamoscObrazu::Obraz` (`stan == USTALONA`, `algorytm == SHA256`, dokładny rozmiar, pełne `sha256[32]`, rzeczywisty `format_bur`) oraz dostarczone przez wywołującego rzeczywiste `architektura` (`0x003e`) i zwalidowane `abi` (`1`).
- Brak ponownego czytania ścieżek, brak drugiej definicji skrótu pliku wykonywalnego, brak wnioskowania ABI z dokumentu.
- Wynik autorytatywny `Tozsamosc` (`176 B`) zachowuje dokładnie: `wydawca`, `produkt`, `komponent`, `klucz`, `wydanie` (`ReleaseId`), `epoka`, `sekwencja`, `kanal`, `rola_deklarowana` (`RoleHint`) i `rewizja_zaufania`. Nie zawiera żadnych pól uprawnień PZB ani nadanej roli systemowej.

### 3.4. Semantyka wielu kandydatów i niepowodzeń (Faza 8)
- Limit `MAKS_KANDYDATOW = 4` sprawdzany przed przetwarzaniem; `5+` kandydatów daje natychmiast `Stan::Limit` (bez obcinania).
- Przetwarzanie sekwencyjne (szczytowy heap identyczny dla 1 i 4 kandydatów: `3160 B`); maksymalnie `4` wywołania RSA na wywołanie `rozstrzygnij`.
- Exact-copy deduplikacja wyłącznie dla buforów o legalnym rozmiarze `[640, 2560]` i poprawnym zakresie adresu.
- Wiele różnych uwierzytelnionych deklaracji pasujących do tego samego obrazu (np. różne sekwencje, kanały lub różne autoryzowane produkty) → `Stan::Niejednoznaczna` i wyzerowana `Tozsamosc`.
- Jeden kandydat poprawny + jeden rozstrzygająco niepoprawny (np. `NiezgodnyPodpis`, w tym `sig >= N`, lub `ZlyFormat`) → zachowany wynik `Uwierzytelniona` oraz bit diagnostyczny błędu w `diagnostyka`, niezależnie od kolejności kandydatów.
- Jeden kandydat poprawny + jeden nierozstrzygnięty (`BrakPamieci`, `CryptoBlad`, `CryptoNiedostepne`, `ZlaKonfiguracja`) → **tłumienie** poprawnego wyniku i zwrot jawnego błędu niepewnego z wyzerowaną `Tozsamosc`, w obu kolejnościach (`[niepewny, poprawny]` i `[poprawny, niepewny]`).
- **Jawna granica:** lokalny resolver nie może wykryć dokumentów nieprzedstawionych (ukrytych) ani globalnych konfliktów wydań bez przyszłego autorytatywnego rejestru produktów.

### 3.5. Własność, zasoby i `BURSZTYN_CRYPTO_YIELD` (Faza 9)
- Brak mutowalnego globalnego scratch, brak blokad PSF podczas RSA (moduł nie wykonuje I/O).
- Pre-obliczenie `c.RN` w `KryptoWeryfikacja::rsa_sha256` omija niekontrolowaną ścieżkę `mbedtls_mpi_get_mont_r2_unsafe` w vendored Mbed TLS 2.28.8.
- Wstrzykiwanie błędów objęło **100% alokacji Mbed TLS** (`2/2` w `waliduj` i `18/18` w `rozstrzygnij`) oraz **100% wywołań SHA/RSA** (`23` punkty operacji; łącznie **43** pojedyncze wstrzyknięcia błędów) — za każdym razem `zero_outstanding == 0`, brak wycieków ASan/LSan i wyzerowana `Tozsamosc`.
- Test zagnieżdżonego wywołania `rozstrzygnij` z prawdziwego haka `BURSZTYN_CRYPTO_YIELD` (wyzwalanego w `mbedtls_mpi_mul_mpi` przy żywym zewnętrznym kontekście RSA i żywych buforach wejściowych) potwierdził niezależną własność obu wywołań, brak naruszenia bufora wejściowego i `live == 0`.

## 4. Wyniki weryfikacji, fuzzingu i mutacji (Fazy 10–11)

| Sprawdzenie | Wynik | Zakres i dowód |
|---|---|---|
| Historyczna referencja 5B.1 | **PASS** | `44/44` nazwanych przypadków + kontrola bajt-po-bajcie wszystkich wektorów `*.bin` z 5B.1 ([referencja44.txt](dowody/etap5b2/referencja44.txt)). |
| Testy C++ (GCC 13 `-O1` ASan/UBSan/LSan + `-O2`) | **PASS** | `5221` asercji C++, `43` wstrzyknięcia błędów alokacji/crypto, `0` wycieków (`zero_outstanding=0`), w tym wektory syntetyczne, rzeczywiste `przegladarka.bin`/`husarz_worker.bin`, `N=16` (`2560 B`), cross-protocol (raw/release-domain/BUR/OTA), `sig >= N`, ABI/arch/format mismatch, separacja klucza release, pusty trust, konflikty produktów i wydań, obie kolejności `[niepewny, poprawny]` i `[poprawny, niepewny]`, zagnieżdżony `BURSZTYN_CRYPTO_YIELD` ([host-pelny-oracle.txt](dowody/etap5b2/host-pelny-oracle.txt)). |
| Niezależny oracle Python 5B.2 | **PASS** | Zgodność wszystkich 10 pól autorytatywnych (`publisher`, `product_local`, `component`, `authorized_key`, `release_id`, `epoch`, `sequence`, `channel`, `role_hint`, `trust_revision`) dla 6 pełnych wektorów + odrzucenie niezgodnego ABI ([pelne-wyniki-oracle.json](dowody/etap5b2/pelne-wyniki-oracle.json), [wektory-nowe.json](dowody/etap5b2/wektory-nowe.json)). |
| Fuzzing coverage-guided (host GCC 13 ASan/UBSan/LSan) | **PASS** | Mechanizm: `-fsanitize-coverage=trace-pc` (bitmapa krawędzi 64 KiB, ziarno `0x5b025b02`). Parser raw + structured: **100 000** iteracji (`5 438` zaakceptowanych z pełnym round-trip `parsuj→koduj == input`, `227` slotów bitmapy parsera, `8` nowych wejść korpusu zachowanych w `dowody/etap5b2/fuzz-corpus/`). Kampania crypto/resolver (z OOM i ABI mismatch): **5 000** iteracji (`415` końcowych slotów bitmapy, `max_rsa_calls=4`, `peak_heap=3160 B`, `outstanding=0`, **`0` crashy**) ([fuzz.txt](dowody/etap5b2/fuzz.txt)). |
| Nowe mutacje 5B.2 | **PASS (17/17)** | Control run PASS; wszystkie 17 mutacji (granice kandydatów, granice parsera, pominięcie RSA, separacja domen, wszystkie zakresy komponentów, zakres produktu, rzeczywiste ABI, separacja klucza release, wykrywanie konfliktów, tłumienie poprawnego przez niepewny błąd, zerowanie wyjścia przy błędzie, zachowanie kanału, sprzątanie RSA, sprawdzenie błędu SHA, kolejność komponentów, duplikat obrazu, zerowe rezerwy nagłówka) zabite wyłącznie asercją, `0` błędów kompilacji/infrastruktury ([mutacje-nowe.txt](dowody/etap5b2/mutacje-nowe.txt), [mutacje-nowe.json](dowody/etap5b2/mutacje-nowe.json)). |
| Historyczne mutacje (Etapy 4 i 5A) | **PASS (50/50)** | 15 operator + 8 domeny + 4 Tarcza + 11 etap 4 + 12 tożsamość obrazu — wszystkie 5 niezmienionych skryptów przeszło z exit 0 (`dowody/etap5b2/mutacje-*.txt`). |

## 5. Stos, pamięć, wydajność i budżet obrazu jądra (Faza 12)

### 5.1. Świeży globalny audyt stosu (`make test-stos-jadra`)
- Przeanalizowane pliki `.su`: **189** (5B.1: 188, `+1` `tozsamosc_produktu.su`).
- Oczekiwane jednostki C/C++ (`OBJS`): **167 / 167** (100% pokrycia, `+1` `tozsamosc_produktu.o`).
- Przeanalizowane funkcje: **8 939** (5B.1: 8 923, `+16`).
- Twardy limit `6144 B`: **PASS** — maksymalna ramka statyczna pozostaje **6 032 B** (`MenedzerZadan::ModelUrzadzen::zastosuj`), brak funkcji w pełni dynamicznych.
- Próg ostrzegawczy `3072 B`: **37** ostrzeżeń (bez zmian; `0` nowych ostrzeżeń).
- Rzeczywiste ramki nowego kodu ([tozsamosc_produktu.su.txt](dowody/etap5b2/tozsamosc_produktu.su.txt)):
  - `TozsamoscProduktu::parsuj`: **64 B** `static` (cel ≤ 512 B — zachowany z 8× zapasem),
  - `Widok::naglowek`: **8 B** `static`, `Widok::wpis`: **96 B** `static`, `koduj`: **112 B** `static`,
  - `identyfikator_klucza`: **288 B** `static`, `autoryzuj`: **8 B / 288 B** `static`, `skrot_dokumentu`: **8 B / 256 B** `static`,
  - `weryfikuj`: **80 B** `static`, `dopasuj`: **176 B** `static`, `rozstrzygnij`: **560 B** `static`,
  - `waliduj`: **528 B** `dynamic,bounded`, `KryptoWeryfikacja::rsa_sha256`: **464 B** `dynamic,bounded`.
  - Istniejący `podpis_paczki.cpp` `zweryfikuj_kontekst`: **1 264 B** `dynamic,bounded` (bez regresji względem 5A-S/5B.1).

### 5.2. Budżet obrazu jądra (`system_operacyjny.bin`)

| Metryka | 5B.1 (baseline) | 5B.2 (po przebudowie) | Różnica |
|---|---:|---:|---:|
| `.boot` | `80 B` | `80 B` | `0 B` |
| `.text` | `1 243 392 B` | `1 253 200 B` | **`+9 808 B`** |
| `.rodata` | `516 880 B` | `517 552 B` | **`+672 B`** |
| `.data` | `7 770 208 B` | `7 770 208 B` | **`0 B`** |
| `.bss` | `3 645 168 B` | `3 645 168 B` | **`0 B`** |
| `PT_LOAD[0]` (`.boot`, R) | `0x50 / 0x50` | `0x50 / 0x50` | `0` |
| `PT_LOAD[1]` (`.text`, RX) | `0x12f900 / 0x12f900` | `0x131f50 / 0x131f50` | `+0x2650` |
| `PT_LOAD[2]` (`.rodata`, R) | `0x7e310 / 0x7e310` | `0x7e5b0 / 0x7e5b0` | `+0x2a0` |
| `PT_LOAD[3]` (`.data+.bss`, RW) | `0x769060 / 0xae3ef0` | `0x769060 / 0xae3ef0` | `0` (baza `0x2b0000 → 0x2b2000`) |
| `__kernel_end` | `0xD94000` | **`0xD96000`** | **`+0x2000` (`+8 192 B`)** |
| Zapas do ASSERT linkera `0xF00000` | `1 490 944 B` | `1 482 752 B` | `-8 192 B` |
| Zapas do nierozstrzygniętego progu BRB `0xE00000` | `442 368 B` | `434 176 B` | `-8 192 B` |

Limit linkera nie został podniesiony; kwestia integracji z BRB (`0xE00000` vs `0xF00000`) pozostaje otwarta. Zero alokacji przyszłego rejestru polityk lub sidecara produktu w `.bss`.

### 5.3. Pomiary wydajności i pamięci (heap) rzeczywistej implementacji C++

Metodyka: `100` iteracji rozgrzewkowych + `1 000` iteracji pomiarowych na operację, rzeczywisty kod `tozsamosc_produktu.cpp` + `krypto_weryfikacja.h` + vendored Mbed TLS `2.28.8`. Poniżej podano osobno pomiary hostowe zoptymalizowane (`-O2`, bez sanitizerów) oraz z sanitizerami (`-O1 -fsanitize=address,undefined`).

**Środowisko A — host GCC 13 `-O2` (bez sanitizerów; [benchmark-o2.json](dowody/etap5b2/benchmark-o2.json)):**

| Operacja | Mediana [ns] | p95 [ns] | p99 [ns] | Maks. [ns] | Szczyt heap [B] | Alokacje |
|---|---:|---:|---:|---:|---:|---:|
| `parse` (`2560 B`, `N=16`) | `1 196` | `1 227` | `2 057` | `7 237` | `0` | `0` |
| `metadata_sha256` (`2304 B` + domena) | `9 566` | `16 812` | `18 846` | `20 799` | `0` | `0` |
| `lookup_scope` (`16` komp. × `16` zakresów) | `1 706` | `1 729` | `1 733` | `7 738` | `0` | `0` |
| `rsa_verify_cleanup` (RSA-2048) | `68 553` | `73 765` | `105 672` | `130 087` | `3 160` | `18` |
| `image_match` | `58` | `59` | `60` | `68` | `0` | `0` |
| `single_resolve` (1 kandydat) | `69 772` | `72 487` | `110 401` | `141 229` | `3 160` | `18` |
| `max_resolve` (4 kandydatów) | `281 465` | `305 841` | `335 560` | `371 531` | `3 160` | `72` |
| `invalid_signature_cleanup` | `65 932` | `67 634` | `69 009` | `136 861` | `3 160` | `18` |
| `oom_cleanup` (błąd na alokacji #3) | `2 983` | `3 018` | `3 089` | `21 662` | `264` | `3` |

**Środowisko B — host GCC 13 `-O1` ASan/UBSan/LSan ([benchmark-sanitized.json](dowody/etap5b2/benchmark-sanitized.json)):**
`parse` `17 723 ns`, `metadata_sha256` `61 109 ns`, `lookup_scope` `86 080 ns`, `rsa_verify_cleanup` `299 872 ns`, `image_match` `500 ns`, `single_resolve` `322 115 ns`, `max_resolve` `1 300 980 ns`, `invalid_signature_cleanup` `300 759 ns`, `oom_cleanup` `20 816,5 ns` (szczyt heap i liczby alokacji identyczne z `-O2`).

| Kategoria pomiaru nowego weryfikatora | Status |
|---|---|
| Host C++ (`-O2` i `-O1` ASan/UBSan/LSan) | **PASS** (powyższe tabele) |
| Izolowane wykonanie gościa QEMU (nowy weryfikator) | **NOT RUN** — wymagałoby przedwczesnej integracji lub ścieżki BWS z etapu 5B.3 |
| Sprzęt fizyczny | **NOT RUN** |

## 6. Regresje istniejącego systemu i audyt wydania (Faza 13)

Wyraźne rozróżnienie: poniższe testy dowodzą **niezmienionego zachowania dotychczasowego Bursztyn OS** na przebudowanym jądrze i `BursztynOS-dev.iso` (ze wspólnym `KryptoWeryfikacja`), a nie integracji 5B.3.

| Test regresyjny | Wynik | Dowód |
|---|---|---|
| 16 celów hostowych (`tozsamosc_obrazu`, `podpis_paczki`, `launch_policy`, `bur_v2_aslr`, `bur_loader`, `tarcza`, `tarcza_ui`, `dziennik_v2`, `pzb_domeny`, `pzb_operator`, `pzb_zarzadzanie`, `pzb_delegacja`, `tarcza_zarzadzanie_ui`, `stos_wlasnosc`, `stos_shell`, `aktualizacje`) | **PASS (16/16)** | [regresje-host-final.txt](dowody/etap5b2/regresje-host-final.txt) |
| QEMU: natywna Tarcza i `BWS 117 v1` (disposable dev ISO, bez dysków użytkownika) | **PASS** | [qemu-gui.txt](dowody/etap5b2/qemu-gui.txt), [wynik.json](dowody/etap5b2/qemu-gui/wynik.json), zrzut `qemu-gui/02-tozsamosc-podpis-produkt.png` zweryfikowany wizualnie: dokładny SHA-256 i rozmiar BUR, rola Tarczy `2`, brak uwierzytelnionego `ProductId`/`PublisherId` (`product=0`), cleanup sidecara i świeża generacja po restarcie Notatnika. |
| QEMU: zwykły Husarz i worker (lokalny HTTP, ograniczenie sieci, przywrócenie, dziennik v2) | **PASS** | [qemu-husarz.txt](dowody/etap5b2/qemu-husarz.txt), `qemu-husarz/identities.json`, 5 zrzutów ekranu `01–05*.png`. |
| Pozostałe 3 runtime controls w QEMU | **NOT RUN w 5B.2** | Pokryte istniejącymi testami hostowymi (`test-pzb-zarzadzanie-host`, `test-tarcza-zarzadzanie-ui-host`); brak zmian w PZB/UI. |
| Ścisły audyt metadanych `BursztynOS-dev.iso` (`verifyreleasemetadata.py`) | **FAIL audytu / produkcja BLOCKED** | Exit `1`: `662` pliki, `6` znalezisk ścieżek źródłowych wyłącznie w zewnętrznym GRUB (`i386-pc`/`x86_64-efi` `gcry_hwfeatures.mod`, `pubkey.mod`, `BOOTX64.EFI`) — identyczne z 5B.1, `0` nowych znalezisk ([audyt-strict.txt](dowody/etap5b2/audyt-strict.txt), [audyt-strict.json](dowody/etap5b2/audyt-strict.json)). |

## 7. Polecenia odtworzenia

Z katalogu głównego repozytorium (sekwencyjnie, bez równoległych buildów lub QEMU):

```bash
make check-tools
make test-tozsamosc-produktu-host
python3 testy/test_tozsamosc_produktu_fuzz.py
python3 testy/test_tozsamosc_produktu_mutacje.py
make test-stos-jadra
make -j4 all
make -j4 iso-dev
make FREETYPE_CFLAGS=-I.bsf-test/deps/usr/include/freetype2 FREETYPE_LIBS=-l:libfreetype.so.6 \
  test-tozsamosc-obrazu-host test-package-signature-host test-launch-policy-host \
  test-bur-v2-aslr-host test-bur-loader test-tarcza-host test-tarcza-ui-host \
  test-tarcza-dziennik-v2-host test-pzb-domeny-host test-pzb-operator-host \
  test-pzb-zarzadzanie-host test-pzb-delegacja-host test-tarcza-zarzadzanie-ui-host \
  test-stos-wlasnosc-host test-stos-shell-host test-aktualizacje
python3 testy/test_pzb_operator_mutacje.py
python3 testy/test_pzb_domeny_mutacje.py
python3 testy/test_tarcza_mutacje.py
python3 testy/test_tarcza_etap4_mutacje.py
python3 testy/test_tozsamosc_mutacje.py
python3 testy/test_tozsamosc_gui_qemu.py --out /tmp/bursztyn-5b2-gui
python3 narzedzia/verifyreleasemetadata.py BursztynOS-dev.iso --output /tmp/bursztyn-5b2-strict.json
```

## 8. Ograniczenia, statusy ogólne i gotowość do akceptacji

- **Etap 5B.2:** **PASS** — gotowy do akceptacji właściciela.
- **Etap 5B.3 (integracja loadera, runtime sidecar, BWS 117 v2, natywne GUI):** **NOT IMPLEMENTED / wymaga osobnej akceptacji** (lista wymaganych decyzji w [decyzje-etap5b2.md §5](decyzje-etap5b2.md#5-pozostałe-decyzje-wymagane-przed-etapem-5b3)).
- **Etap 4:** pozostaje **PARTIAL** dla rezerwacji legacy.
- **Etap 5A-S:** pozostaje **PASS** dla indywidualnych ramek stosu i **PARTIAL** dla pełnej kumulacyjnej analizy łańcuchów wywołań.
- **Produkcja:** pozostaje **BLOCKED** przez niezależny audyt metadanych GRUB (`6` znalezisk).
- **Jawne ograniczenia obecnego kontraktu:** brak wykrywania ukrytych dokumentów bez globalnego rejestru produktów; brak anti-rollback i trwałej historii wydań; brak rotacji, odwołania, transferu i PKI wydawców; pomiary nowego weryfikatora na gościu QEMU i sprzęcie fizycznym są **NOT RUN**.
