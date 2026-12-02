# Raport etapu OTA-S1 — wąsko zakrojona korekta bezpieczeństwa weryfikacji SHA-256 i jądra docelowego

2 grudnia 2026. **Etap OTA-S1: PASS w zatwierdzonym wąskim zakresie. Brak nierozstrzygniętych blokerów bezpieczeństwa blokujących przejście do etapu 5B.3. Gotowy do akceptacji właściciela.**

Punkt odniesienia: gałąź `feature/tarcza`, HEAD `ab90da36141414f281c96e3cbf7aebdb4e7c27cd` (z zatwierdzonym etapem 5B.2), wolne miejsce `415 GiB`, kompilatory GCC/G++ `13.4.0`. Nie przełączano gałęzi, nie scalano BRB, nie modyfikowano BSP2, BAKT, architektury stanu rozruchu ani GRUB.

## 1. Zweryfikowane miejsca błędu i wprowadzone poprawki

Audyt pełnego przepływu sterowania w [jadro/aktualizacja/aktualizacja.cpp](../../jadro/aktualizacja/aktualizacja.cpp) oraz [jadro/aktualizacja/aktualizacja_rozruch.h](../../jadro/aktualizacja/aktualizacja_rozruch.h) potwierdził trzy niekontrolowane wywołania `aktualizacja_sha256` (historyczne linie 839, 940, 1192) oraz luki w ścieżce rezerwowej docelowego jądra i w `rozruch_ustaw_oczekujacy`:

1. **Zadanie 1 — weryfikacja jądra zapisanego na ESP (`aktualizacja_zainstaluj_zweryfikowany`):**
   - `aktualizacja_sha256` zeruje bufor `wynik[32]` na starcie, zapobiegając wyciekowi niezainicjalizowanych lub starych bajtów przy błędzie.
   - Dodano sprawdzenie zakresu rozmiaru jądra (`roz == 0 || roz > 16 MiB`), zerowanie `h_esp[32]`, jawne sprawdzenie zwrotu `bool hok = aktualizacja_sha256(...)`, bezwarunkowe `kfree(check_esp)` przed gałęziami błędów oraz pełne 32-bajtowe porównanie z uwierzytelnionym wpisem BAKT (w tym odrzucenie zerowego skrótu).
   - Błąd SHA-256 kończy się jawnym komunikatem `BLAD obliczania SHA-256 jadra na ESP.` i `return false` **przed** jakimkolwiek porównaniem bajtów lub oznaczeniem `sha_jadra_ok = true`.

2. **Zadanie 2 — ścieżka istniejącego jądra docelowego slotu ESP (brak nowego jądra w paczce) oraz `rozruch_ustaw_oczekujacy`:**
   - Wprowadzono jawną flagę `bool sha_jadra_ok = false;`.
   - Gdy paczka nie zawiera nowego jądra (`!jadro_zapisane_esp`), każda z sytuacji: błąd `esp_odczytaj_uklad`, `target_ksize == 0 || > 16 MiB`, błąd alokacji `kmalloc(target_ksize)`, błąd `esp_odczytaj_jadro_slotu`, niepełny/niezgodny odczyt `g != target_ksize` oraz błąd `aktualizacja_sha256` (lub zerowy wynik) zwalnia bufor `cur_k` i natychmiast zwraca `false` **przed** zapisem `/sloty/.../system/wersja`, LBA 2046/2047, `stan_rozruchu.k0/k1` i `grubenv`.
   - Dodano jawną bramkę `if (!sha_jadra_ok) return false;` przed publikacją stanu rozruchu.
   - Utwardzono `rozruch_ustaw_oczekujacy` w [aktualizacja_rozruch.h](../../jadro/aktualizacja/aktualizacja_rozruch.h): odrzuca `sha_jadra == nullptr`, odrzuca wyzerowany 32-bajtowy skrót, modyfikuje lokalną kopię `nowy`, podpisuje CRC32 i **waliduje `rozruch_waliduj_rekord(&nowy)` przed zapisem do `*s`** (na błędzie `*s` pozostaje nienaruszone).
   - **Uczciwa granica protokołu:** przy paczce zawierającej nowe jądro (`jadro_zapisane_esp == true`), `sha_jadra` jest zweryfikowane względem uwierzytelnionego wpisu BAKT (podpisanego RSA-2048). Przy paczce bez nowego jądra (`!jadro_zapisane_esp`), obliczenie `sha_jadra` daje **wiarygodnie zmierzony skrót istniejącego jądra w docelowym slocie ESP**, a nie weryfikację przeciwko niezależnie podpisanemu oczekiwanemu skrótowi (bieżący format wykazu OTA nie przenosi osobnego podpisanego skrótu nietkniętego jądra).

3. **Zadanie 3 — samotest OTA (`aktualizacja_samotest_automatyczny`):**
   - Zamiast ignorować wynik `aktualizacja_sha256(tresc, 4, h)` i budować paczkę testową z niezainicjalizowanych bajtów stosu, wynik jest sprawdzany (`raport("pakiet-sha256", hok, true)`); w razie błędu SHA-256 test struktury jest jawnie oznaczany jako nieudany i logowane jest `[AKTUALIZACJA] BLAD samotestu.`.

4. **Pozostałe granice transakcyjności:**
   - Poprawka gwarantuje brak publikacji niezweryfikowanego stanu oczekującego (LBA 2046/2047, `stan_rozruchu.k0/k1`, `grubenv`, `/sloty/.../system/wersja`) oraz zachowanie poprzedniego aktywnego stanu rozruchu. **Nie deklarujemy pełnego transakcyjnego wycofania plików już zapisanych wcześniej do nieaktywnego slotu lub ESP** w przypadku awarii w połowie fazy 2.

## 2. Wyniki weryfikacji (Zadanie 4)

| Sprawdzenie | Status | Wynik i dowód |
|---|---|---|
| Testy hostowe OTA-S1 na rzeczywistym `aktualizacja.cpp` + vendored Mbed TLS `2.28.8` (GCC 13 ASan/UBSan/LSan) | **PASS** | `193` asercji, `live_allocs = 0` (`0` wycieków). Pokrycie: oba poprawne scenariusze (z nowym jądrem i bez nowego jądra), wszystkie wstrzyknięcia błędów (alokacja, odczyt ESP, odczyt częściowy, błąd rozmiaru/układu, błędny digest, SHA init/update/finish w ESP, w ścieżce fallback oraz w samoteście), `rozruch_ustaw_oczekujacy` (NULL, zera, downgrade) — [host-ota-s1.txt](dowody/ota-s1/host-ota-s1.txt). |
| Mutacje OTA-S1 | **PASS (9/9)** | Wszystkie 9 celowanych mutacji (pominięcie kontroli SHA na ESP, ignorowanie niezgodności digestu ESP, niekontrolowane `kmalloc`/odczyt/SHA w ścieżce fallback, pominięcie walidacji/zera/NULL w `rozruch_ustaw_oczekujacy`, pominięcie kontroli SHA w samoteście) zabite wyłącznie przez asercję, `0` błędów kompilacji/infrastruktury — [mutacje-ota-s1.txt](dowody/ota-s1/mutacje-ota-s1.txt), [mutacje-ota-s1.json](dowody/ota-s1/mutacje-ota-s1.json). |
| Istniejące regresje OTA (`test-aktualizacje`, `test-rozruch`) | **PASS** | `test-aktualizacje`: `40/40` C++ format + `33/33` Python/krypto/sieć; `test-rozruch`: `52/52` testów automatu stanu A/B — [regresje-ota-host.txt](dowody/ota-s1/regresje-ota-host.txt). |
| Istniejący `test-aktualizacje-gui` | **FAIL (zastany, niezwiązany)** | `32/33` PASS; 1 zastany błąd `aktualizacje_include_bws_ota` w niezmienionym `programy/aktualizacje/` (poza zakresem OTA-S1). |
| Izolowany test QEMU: samotest OTA w `BursztynOS-dev.iso` (`bursztyn.test=automated`, bez dysków użytkownika) | **PASS** | Potwierdzone w logu szeregowym gościa: `[AKTUALIZACJA] Podpis testowy prawidlowo odrzucony w wydaniu (ochrona klucza).` oraz `[AKTUALIZACJA] Samotest: wszystkie kontrole przeszly.` — [qemu-samotest-serial.log](dowody/ota-s1/qemu-samotest-serial.log). |
| Istniejący `qemu_aktualizacja_test.py` (pełna instalacja UEFI + A/B) | **BLOCKED (zastany błąd instalatora)** | Krok 1 (`qemu_install.py`) zatrzymany przez zastaną asercję monotoniczności paska postępu instalatora `[0, ..., 90, 75, 92, 100]` przed osiągnięciem kroku OTA — [qemu-ota-s1.txt](dowody/ota-s1/qemu-ota-s1.txt). Nie modyfikowano instalatora poza zakresem OTA-S1. |
| Kompilacja jądra `aktualizacja.o` (GCC 13 `-Wall -Wextra -Wpedantic`) | **PASS** | `0` ostrzeżeń; ramki stosu: `aktualizacja_sha256` `208 B`, `aktualizacja_zainstaluj_zweryfikowany` `2400 B`, `aktualizacja_samotest_automatyczny` `2912 B` (poniżej progu `3072 B`). |

## 3. Inwentarz źródeł OTA-S1 (SHA-256)

| Plik | Rozmiar [B] | SHA-256 |
|---|---:|---|
| `jadro/aktualizacja/aktualizacja.cpp` | 78531 | `b34a108a8f6dc74221d0f524747e189e29c6c5c443789f09330a5768519f3a0d` |
| `jadro/aktualizacja/aktualizacja_rozruch.h` | 15267 | `815f68992a86795f706e23008bbcbe2ba1ccf543dc7f833bcadf0207e6046a64` |
| `testy/test_ota_s1_host.cpp` | 19587 | `f28f2cb67cc4d65a8b467ec0956fe1a21305da2d13c143f4ba43302d9e4fe1fe` |
| `testy/test_ota_s1_mutacje.py` | 7707 | `dcd08b35a68103bde2533e902824f4c17c60f493d5f6b38944805dbd8dd92ed2` |

Maszynowy inwentarz: [dowody/ota-s1/inwentarz-ota-s1.json](dowody/ota-s1/inwentarz-ota-s1.json). Archiwum dowodowe: `docs/bursztynowa-tarcza/dowody/ota-s1.zip`.

## 4. Polecenia odtworzenia

```bash
make aktualizacja.o
python3 testy/test_ota_s1_mutacje.py
make test-aktualizacje test-rozruch
```

## 5. Werdykt i przejście do etapu 5B.3

Wszystkie kryteria akceptacyjne **OTA-S1** są spełnione (**PASS**). Nie wykryto nowego blokera bezpieczeństwa wymagającego wstrzymania prac. **Przechodzimy do realizacji etapu 5B.3.**
