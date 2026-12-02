# Referencja kontraktu 5B.1 — tylko host

To materiał do oceny [proponowanego kontraktu](../kontrakt-tozsamosci-etap5b1.md), **nie zaakceptowana implementacja 5B.2**, narzędzie wydania, moduł BSTA ani parser jądra. Normalny Makefile go nie buduje i żaden plik referencji nie trafia do ISO. Nie używać go do produkcyjnego podpisywania.

`kontrakt.py` implementuje jawny encoder i oracle parsera w Pythonie, z `cryptography` jako niezależnym dostawcą RSA. `mbedtls_oracle.cpp` sprawdza jedynie preimage/podpis przez istniejący vendored Mbed TLS 2.28.8. Nie zawiera drugiej implementacji algorytmu i nie parsuje nowego formatu w C++. To celowo mniejszy zakres niż przyszła implementacja kernela.

Klucz pochodzi z istniejącego, **jawnego testowego** `narzedzia/aktualizacje/klucz-testowy-prywatny.pem`. Nie utworzono ani nie ujawniono żadnego nowego prywatnego klucza. Testowy PublisherId/ProductLocalId wyliczony z etykiet fixture nie jest sposobem ustanawiania zaufania w OS. Wykorzystanie tego testowego klucza w normalnym obrazie jest zabronione przez proponowany model trust.

Z katalogu głównego repozytorium:

```bash
make check-tools
make -j4 all
make -j4 iso-dev
python3 docs/bursztynowa-tarcza/referencja-etap5b1/kontrakt.py --out /tmp/bursztyn-5b1-wektory
```

Wymagany hostowy Python z `cryptography`. Dwa bieżące BUR (`przegladarka.bin`, `husarz_worker.bin`) muszą pochodzić z normalnego buildu. W pliku `wynik.json` zapisane są ich dokładne size/SHA i wszystkie wyniki. Dokument `husarz-current-build.bin` opisuje te prawdziwe obrazy, lecz nie jest instalowany, nie nadaje ról i nie dowodzi integracji loadera z nowym dokumentem. Syntetyczne BUR1/BUR2 w pozostałych fixture testują tylko powiązanie dowolnych bajtów i nie są poprawnymi programami do uruchomienia.

Referencja sprawdza 44 nazwane przypadków, wszystkie 392 pozycje syntetycznych obrazów, wszystkie 768 skrócenia oraz 768 jednobajtowych modyfikacji dokumentu dwóch obrazów, 20 000 deterministycznych wejść random/structured (`seed=0x5b01`) i dokument maksymalny 2560 B. Nie nazywamy tego fuzzingiem coverage-guided ani mutantami implementacji polityk. Brak awarii procesu testowego nie wystarcza: każde oczekiwane odrzucenie ma kontrolowany wynik, a nieoczekiwany sukces lub wyjątek infrastruktury kończy test błędem.

Sprawdzenie tej samej sygnatury w vendored Mbed TLS, po istniejącym teście podpisów kompilującym izolowane obiekty z sanitizerami:

```bash
make test-package-signature-host
g++-13 -std=c++17 -O1 -g -fsanitize=address,undefined -fno-pie -no-pie \
  -I.signature-test -Ibiblioteki/mbedtls/include \
  -DMBEDTLS_CONFIG_FILE='"podpis_host_config.h"' \
  docs/bursztynowa-tarcza/referencja-etap5b1/mbedtls_oracle.cpp \
  .signature-test/rsa-host.o .signature-test/rsa_internal-host.o \
  .signature-test/bignum-host.o .signature-test/sha256-host.o \
  .signature-test/md-host.o .signature-test/oid-host.o \
  .signature-test/platform_util-host.o .signature-test/constant_time-host.o \
  -Wl,--gc-sections -o .signature-test/etap5b1-oracle
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
  .signature-test/etap5b1-oracle /tmp/bursztyn-5b1-wektory/signed-body.bin \
  /tmp/bursztyn-5b1-wektory/signature.bin /tmp/bursztyn-5b1-wektory/modulus.bin
```

Prototyp C++ sprawdza podpis poprawny i odrzucenie zmiany domeny, końca body, podpisu i usunięcia domeny. Nie mierzy zasobów parsera kernela. ASan/UBSan/LSan dotyczy adaptera oraz tych hostowych obiektów Mbed TLS; Python oracle nie staje się przez to parserem C++ sprawdzonym sanitizerami.

Materiały binarne w [dowodach](../dowody/etap5b1/wektory/) są dokładnymi wektorami: magic, pełne body, podpis, jawny modulus i SHA/ReleaseId w `wynik.json`. Klucz testowy i deterministyczny podpis PKCS#1 pozwalają odtworzyć identyczne bajty dla tych samych obrazów. Czas wykonania oczywiście nie jest deterministyczny. Test używa pełnego preimage z domeną, nie podwójnego haszowania.

Dla przyszłego C/C++ trzeba powtórzyć te wektory, wprowadzić fault injection alokacji/crypto, coverage-guided fuzzing i nową kampanię mutantów. Dla loadera/BWS v2 trzeba osobno wykonać generation reuse, OOM, user-copy i natywne GUI; obecna referencja oznacza je jako NOT RUN. Plan i wymagane wyniki zawiera specyfikacja. Nie zalicza się kompilacji, timeoutu ani błędu infrastruktury jako wykrycia mutanta.
