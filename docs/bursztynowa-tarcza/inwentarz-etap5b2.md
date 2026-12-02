# Inwentarz źródeł i dowodów — etap 5B.2

2 grudnia 2026. Punkt odniesienia: gałąź `feature/tarcza`, HEAD `2a88128e2c54ea7d1e1741bdebe60d85a208bf25` (z zatwierdzonym pakietem 5B.1; commit `85c277f13fd484e234d0b0dd37ecf81a58010526` był stanem przed zacommitowaniem 5B.1). Wszystkie historyczne dokumenty, referencje, wektory binarne i dowody etapów 4, 5A, 5A-S oraz 5B.1 pozostały niezmienione.

## 1. Zmodyfikowane istniejące pliki śledzone (3 pliki)

| Plik | Rozmiar [B] | SHA-256 | Zakres zmiany |
|---|---:|---|---|
| `Makefile` | 196077 | `c899ea4419de1708402deac851d3bd9ea9f342942f57fe421ae809767d330d95` | Dodano `tozsamosc_produktu.o` do `OBJS`, zależność nagłówka `krypto_weryfikacja.h` dla `podpis_paczki.o`/`aktualizacja.o` oraz cel hostowy `test-tozsamosc-produktu-host`. Bez zmian flag linkera, progów stosu i pipeline Gemini. |
| `jadro/fs/podpis_paczki.cpp` | 7106 | `575178c7da20e3713c34820d148abefae46ec708f7ebfa77ba77c50987d3121f` | Przekierowanie bloku RSA-2048 PKCS#1 v1.5 / SHA-256 na wspólny prymityw `KryptoWeryfikacja::rsa_sha256` z zachowaniem identycznego preimage, pokrycia i kodów zwrotnych `PodpisPaczkiWynik`. |
| `jadro/aktualizacja/aktualizacja.cpp` | 76171 | `f260e409bf286b8244634a147a52ea4052f055c8bb59ba1a58e5c6a5345ce3fa` | Przekierowanie `aktualizacja_weryfikuj_podpis` na `KryptoWeryfikacja::rsa_sha256` z zachowaniem identycznego preimage i zwrotu `bool`. Pozostałe ścieżki OTA (w tym 3 wywołania `aktualizacja_sha256` bez kontroli zwrotu) niezmienione — zaraportowane do osobnej decyzji. |

## 2. Nowe pliki implementacji jądrowej (3 pliki)

| Plik | Rozmiar [B] | SHA-256 | Rola |
|---|---:|---|---|
| `jadro/fs/krypto_weryfikacja.h` | 3872 | `5f2383d9c58afcc6ff8c6c94b02cfc06c1fd70630d327fd2116861b974a26a6f` | Minimalny wspólny prymityw weryfikacji publicznej RSA-2048 PKCS#1 v1.5 i kontrolowanego SHA-256 na vendored Mbed TLS 2.28.8; pre-obliczanie `c.RN` z kontrolą błędów; zero kluczy prywatnych i globalnego scratch. |
| `jadro/fs/tozsamosc_produktu.h` | 4032 | `1db1938c9c019659be10101905815eefd2a4c2ca27094ab030941444308bdae0` | Interfejs kontraktu `BSTAID01` v1: stałe domenowe 32 B, widoki bez rzutowania, koder kanoniczny, walidator zaufania, dopasowanie rzeczywistych właściwości obrazu i ograniczony resolver (≤4 kandydatów). |
| `jadro/fs/tozsamosc_produktu.cpp` | 12526 | `822095f587a4c8539006ee6fbd2ddc03c4ad92d113aff889dd938da9b16243d4` | Implementacja parsera, kodera, wyliczania `KeyId`/`ReleaseId`, walidacji konfiguracji zaufania (z kontrolą separacji `N`/`E` wobec `AKTUALIZACJA_KLUCZ_N`), weryfikacji, dopasowania i konserwatywnego resolvera. |

## 3. Nowe pliki testowe, fuzzingu, mutacji i oracle (10 plików, wyłącznie host)

| Plik | Rozmiar [B] | SHA-256 | Rola |
|---|---:|---|---|
| `testy/test_tozsamosc_produktu.py` | 6835 | `9b2cc7813c7c74429e6dc8868cd5c997af4cc7c2aa5af75621044648571118e9` | Orkiestrator: 44 przypadki referencyjne 5B.1, kontrola bajt-po-bajcie wektorów, kompilacja GCC 13 (`-O1` ASan/UBSan/LSan + `-O2` benchmark), uruchomienie testów C++ i pełna weryfikacja względem `oracle.py`. |
| `testy/test_tozsamosc_produktu_fuzz.py` | 738 | `d66988f92b7c70b84e7cd770b1d0d5a362daaa4e3672188da5beb39629f3ebd4` | Budowa i uruchomienie fuzzerów raw/structured + crypto z `-fsanitize-coverage=trace-pc` i ASan/UBSan/LSan. |
| `testy/test_tozsamosc_produktu_mutacje.py` | 3892 | `573850cf85967e17245f7d805f9ff596eba1801d1874166c8ff0032ed621bf5c` | 17 nowych mutacji niezmienników bezpieczeństwa na kopiach tymczasowych; control run + zaliczanie wyłącznie zabicia przez asercję. |
| `testy/tozsamosc_produktu/host.cpp` | 20269 | `f0b6779a8459db150d4d66bc0c07e2cc52e82b5136691306f41225ddf1cdca17` | 5221 asercji C++: kanoniczność, round-trip, cross-protocol, `sig >= N`, separacja kluczy, konflikty, kolejność, 43 wstrzyknięcia błędów alokacji/crypto, zagnieżdżony `BURSZTYN_CRYPTO_YIELD`, benchmarki 1000 próbek. |
| `testy/tozsamosc_produktu/hooks.h` | 212 | `da4c7e1ad496065cd37be0b190f44127e0e55ec595c98015d6e4b161a3214dc4` | Deklaracje liczników alokacji, wstrzykiwania błędów i haka `yield_hook`. |
| `testy/tozsamosc_produktu/hooks.cpp` | 4236 | `125c4810a692492484505b7f123c8091fe9655b44c2b3f8ad1b63f84f4966bca` | Śledzenie alokacji Mbed TLS (`calloc`/`free`), `--wrap` dla funkcji SHA/RSA i realizacja `bursztyn_crypto_yield_point`. |
| `testy/tozsamosc_produktu/host_config.h` | 492 | `6b12ee150aaf31ed30eead201c80d7a03f4151adea321a7fa372c917380f7be5` | Konfiguracja hostowa vendored Mbed TLS 2.28.8 z `BURSZTYN_CRYPTO_YIELD` i alokatorem testowym. |
| `testy/tozsamosc_produktu/fuzz.cpp` | 4404 | `47cdd591924643584f01a4b141919c05ce74d6eb841433b7b4c3d9804f4f67ef` | Kampania 100 000 wejść parsera (raw + mutacje strukturalne) + 5 000 wywołań resolvera z limitami RSA/heap i zachowaniem korpusu reprodukcji. |
| `testy/tozsamosc_produktu/coverage.cpp` | 461 | `aaece17a05c8a04d9abb0594511ae324d0bda0dc515546663f6400b2d55fe92f` | Nieinstrumentowana bitmapa krawędzi dla `__sanitizer_cov_trace_pc`. |
| `testy/tozsamosc_produktu/oracle.py` | 1292 | `db4355e9a27d6cafb7b5388d94e42c8f83dd4796784c7efe20ed13ceee3adf7f` | Niezależny oracle Python 5B.2 sprawdzający pełny wynik (w tym `channel`, rzeczywiste `architecture`/`ABI`, `trust_revision` i wszystkie pola autorytatywne). |

## 4. Niezmienione materiały referencyjne 5B.1 oraz artefakty zbudowane

| Artefakt | Rozmiar [B] | SHA-256 | Uwagi |
|---|---:|---|---|
| `docs/bursztynowa-tarcza/kontrakt-tozsamosci-etap5b1.md` | 52230 | `3b32e44f12f1d9ef5bdbf4839afd08922c690f237ae0589327b276ee133529bd` | Historyczny kontrakt — niezmieniony. |
| `docs/bursztynowa-tarcza/referencja-etap5b1/kontrakt.py` | 16723 | `9024df51985c6380fd7c0b730eaa625bf85cea3e15b66f8d80e8ffd69ef06342` | Referencja 44 przypadków — niezmieniona. |
| `docs/bursztynowa-tarcza/referencja-etap5b1/mbedtls_oracle.cpp` | 2256 | `7a02e887d2c38cc5517f892aec639301e1d68b4465295b0a72c4a4c6ef931946` | Adapter referencyjny — niezmieniony. |
| `system_operacyjny.bin` | 14764328 | `90f69cde20fb6a3abd5d21738998df415a5c224aeae37b28a405f707ccda9db7` | Jądro z dodanym `tozsamosc_produktu.o` i wspólnym `krypto_weryfikacja.h`; `__kernel_end = 0xD96000`. |
| `BursztynOS-dev.iso` | 54319104 | `c2499544464b7da912edf4dd2c1a00c68ca5edb3c42327a182625ae21cedc5b3` | Obraz deweloperski po świeżym `make test-stos-jadra && make -j4 all && make -j4 iso-dev`. |
| `tarcza.bin` | 358392 | `04d29df812de2dfc7e0bd9eeffec6bf7e831211cf7b87c71c11391ba3fa08f6c` | Bajtowo identyczna z 5B.1. |
| `notatnik.bin` | 434296 | `08aa849264a60ed0572a8b8e2e275bc3192a773ddc8290e57b78f35cc0cf9863` | Bajtowo identyczny z 5B.1. |
| `przegladarka.bin` | 709144 | `05902c9e48f2b0a227a2897df1e4f43aee4fa632df2acc519884cf5436219d56` | Bajtowo identyczna z 5B.1. |
| `husarz_worker.bin` | 255560 | `1196a87e513e72bf65d2572a434b5e5779b2a240b8f466a22bafc806c67c7235` | Bajtowo identyczny z 5B.1. |

> [!NOTE]
> Pełna, maszynowo wygenerowana lista sum SHA-256 (łącznie z wszystkimi 8 binarnymi wektorami z `dowody/etap5b1/wektory/*.bin`) znajduje się w [dowody/etap5b2/inwentarz-sumy.json](dowody/etap5b2/inwentarz-sumy.json).

## 5. Dokumentacja i dowody etapu 5B.2

- [Raport główny 5B.2](raport-etap5b2.md)
- [Decyzje i uściślenia 5B.2](decyzje-etap5b2.md)
- [Inwentarz 5B.2](inwentarz-etap5b2.md)
- `docs/bursztynowa-tarcza/dowody/etap5b2/`:
  - baseline (`baseline-check-tools.txt`, `baseline-all.txt`, `baseline-iso-dev.txt`, `baseline-build.json`, `baseline.json`),
  - testy C++ i oracle (`referencja44.txt`, `host-pelny-oracle.txt`, `wektory-nowe.json`, `pelne-wyniki-oracle.json`),
  - benchmarki (`benchmark-sanitized.json`, `benchmark-o2.json`),
  - fuzzing i korpus reprodukcji (`fuzz.txt`, `fuzz-corpus/6.bin..13.bin`),
  - mutacje (`mutacje-nowe.txt`, `mutacje-nowe.json` oraz 5 historycznych logów `mutacje-*.txt`),
  - stos i budżet obrazu (`stos-jadra.txt`, `tozsamosc_produktu.su.txt`, `sekcje.txt`, `ptload.txt`, `kernelend.txt`, `final-all.txt`, `final-iso-dev.txt`),
  - regresje hosta, QEMU i strict audit (`regresje-host-final.txt`, `qemu-gui.txt`, `qemu-gui/`, `qemu-husarz.txt`, `qemu-husarz/`, `audyt-strict.txt`, `audyt-strict.json`),
  - sumy kontrolne (`inwentarz-sumy.json`).
- Kompletny pakiet do pobrania: `docs/bursztynowa-tarcza/dowody/etap5b2.zip`.
