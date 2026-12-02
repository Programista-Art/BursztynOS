# Pakiet decyzji przed etapem 5 — trwała tożsamość aplikacji

2 grudnia 2026. **Przegląd architektury; wdrożenie NOT RUN; zgoda właściciela na etap 5 OCZEKUJE.** Etap 4 pozostaje PARTIAL z powodu ograniczeń rezerwacji legacy. Gałąź `feature/tarcza`, HEAD `b7f8a60ad4b93f2c1aae98185ebe743a72a9d5cb`.

## Dokumenty do przeglądu

| Materiał | Pełna treść |
|---|---|
| Zaktualizowana architektura dla całego ekosystemu, struktury, niezmienniki, interfejsy, awarie i migracja | [polityki-trwale-projekt.md](../polityki-trwale-projekt.md) |
| 13 decyzji właściciela D01–D13 | Rozdział 14 projektu; wszystkie otwarte |
| Dotychczasowy raport etapu 4, bez edycji | [raport-etap4.md](../raport-etap4.md) |
| Historyczny pełny inwentarz etapu 4, bez edycji | [inwentarz.json](../dowody/etap4/inwentarz.json) |
| Historyczny raport pomiarów, bez edycji | [pomiary.md](../dowody/etap4/pomiary.md) i [środowisko](../dowody/etap4/srodowisko.json) |
| Poprzedni projekt zachowany dosłownie | [wersja z etapu 4](polityki-trwale-projekt-etap4-historyczny.md) |
| Rzeczywisty stan początkowy: 3490 śledzonych plików z SHA-256 | [stan-poczatkowy.json](stan-poczatkowy.json) |
| Aktualny inwentarz źródeł i plików nieśledzonych przeglądu | [inwentarz-zrodel.json](inwentarz-zrodel.json) |
| Kotwice źródłowe i hashe 26 plików przeglądu | [mapa-zrodel.json](mapa-zrodel.json) |
| Inspekcja pamięci istniejącego artefaktu Tarczy | [pamiec.json](pamiec.json) |
| Raport BRB 4C-S2 odczytany przez GitHub, kopia dokumentacyjna | [raport źródłowy](brb-4cs2-raport-zrodlowy.md) i [przypięte źródła](brb-odczyt.json) |
| Świeży pipeline i regresje istniejącego kodu | [pipeline.json](pipeline.json), [regresje.json](regresje.json) |
| Końcowe sprawdzenie zakresu zmian, sum i odnośników | [weryfikacja.json](weryfikacja.json) |

Archiwum [pakiet-decyzji-etap5.zip](pakiet-decyzji-etap5.zip) zawiera **pełne treści**, nie streszczenia: bieżący projekt, raport etapu 4, historyczny i aktualny inwentarz, raport pomiarów, dane środowiska/rozmiarów oraz dokumenty i wyniki tego przeglądu. Zachowano ścieżki względem korzenia repozytorium. `SHA256SUMS` wewnątrz archiwum pozwala zweryfikować każdy dołączony plik. [Suma archiwum](pakiet-decyzji-etap5.zip.sha256) jest obok niego.

Archiwum jest pakietem dokumentów do decyzji, nie kopią całego repozytorium ani wszystkich historycznych zrzutów QEMU. Pozostałe źródła i dowody wskazane przez historyczne raporty zachowano w repozytorium. Odnośniki do kodu i niezałączonych dowodów wymagają oryginalnego drzewa; zewnętrzne odnośniki w kopii raportu BRB opisują jego własne środowisko.

## Najważniejsze ustalenia do decyzji

- Obecny SHA-256 i podpis release identyfikują bajty BUR; nie zawierają uwierzytelnionego ProductId. Dokładny digest Tarczy jest dodatkową bramką bitu 12, nie wspólną tożsamością wszystkich produktów.
- Ciągłość wymaga zachowania polityki obrazu i produktu, ograniczenia nieznanych obrazów oraz ochrony przed usunięciem metadanych. Sam SHA nie zatrzyma podmiany H1→H2 przy permisywnych nieznanych.
- Trwała maska musi być oddzielona od modyfikowanej maski sesji. Zapis dla przyszłych startów i zastosowanie do żywych domen muszą mieć osobne wyniki; legacy nadal może zwracać ZAJETY.
- Dwa zwykłe pliki i rename na BSP2 nie dowodzą crash consistency. Brakuje wąskiego kontraktu PSF dla chronionych stałych slotów; zapis trwały jest BLOCKED do zatwierdzenia i weryfikacji. Antyrollback offline wymaga osobnej decyzji o kotwicy.
- BRB 4C-S2 raportuje 424 KiB przy progu `0xE00000`, lecz linker z tego samego commita ma limit `0xF00000`. Rozbieżność jest jawna. Wspólny obraz Tarczy/BRB nie został zbudowany ani przetestowany.

## Co wykonano i czego dowodzą wyniki

PASS: odczyt aktualnego kodu, weryfikacja bieżącego HEAD/gałęzi, `check-tools`, `all`, `iso-dev`, 13 testów pipeline oraz wybrane istniejące testy polityki startu, podpisów, domen, delegacji i loggera v2 z sanitizerami według logów. Dev ISO ma nadal sześć znalezisk audytu GRUB; nie jest wydaniem produkcyjnym. Nie powtarzano pełnego QEMU, fuzzingu i mutacji etapu 4, ponieważ nie zmieniono implementacji. Nowy resolver, magazyn, tożsamości produktu i ich testy nie istnieją — NOT RUN.

Przegląd zmienił wyłącznie `polityki-trwale-projekt.md` oraz dodał materiały dokumentacyjne w tym katalogu. Kontrola SHA-256 sprawdza wszystkie pozostałe śledzone pliki względem stanu początkowego, w tym produkcję, testy, dowody, Makefile, boot, PMM/VMM, scheduler i linkery. Nie wykonano commit/push, zmiany gałęzi, repo/worktree ani integracji BRB.

## Odtworzenie sprawdzeń

Z korzenia tego repozytorium:

```sh
git branch --show-current
git rev-parse HEAD
git status --short
make check-tools
make -j4 all
make -j4 iso-dev
python3 narzedzia/test_build_system.py -v
make test-launch-policy-host test-package-signature-host test-pzb-domeny-host test-pzb-delegacja-host test-tarcza-dziennik-v2-host
nm -n system_operacyjny.bin
nm -S --size-sort system_operacyjny.bin | c++filt
size -A system_operacyjny.bin
readelf -lW system_operacyjny.bin
git diff --check
```

Narzędzia inspekcji symboli nie uruchamiają OS ani nie dowodzą ochrony pamięci. Sumy i wynik zapisanych poleceń dotyczą artefaktu opisanego w `pamiec.json`; powtórzenie build może zmienić pliki ignorowane i debug info. Nie podłączać obrazu dysku użytkownika do przyszłych prób QEMU.

Odczyt BRB używał narzędzi GitHub `fetch`/`fetch_file` wyłącznie do odczytu. Przypięty commit: `52536085d1291079930b15ba9747c1b09fe61ca2`; ścieżki i identyfikatory blobów w `brb-odczyt.json`. Nie zmieniano lokalnego remote-tracking `cb86fcf…` i nie uruchamiano `git fetch`.
