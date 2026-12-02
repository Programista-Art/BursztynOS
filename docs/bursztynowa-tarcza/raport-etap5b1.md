# Raport etapu 5B.1 — przygotowanie kontraktu tożsamości

2 grudnia 2026. **Przygotowanie i weryfikacja pakietu kontraktu: PASS w opisanym zakresie. Kontrakt gotowy do decyzji właściciela.** Nie rozpoczęto implementacji 5B.2 ani integracji 5B.3. W działającym OS nadal nie ma uwierzytelnionych ProductId/PublisherId; zaimplementowany pozostaje zaakceptowany ImageId i odczyt 117 v1.

[Pełna specyfikacja i decyzje B01–B10](kontrakt-tozsamosci-etap5b1.md) zawierają dokładne offsety, magic, algorytmy, preimage podpisu, kanoniczność, model zaufania, semantykę podmiotów, zagrożenia, failure behavior, budżety, projekty loadera/BWS/UI i bramki testowe. [Inwentarz](inwentarz-etap5b1.md) wskazuje źródła i dowody. Historycznych projektów, raportów, testów i materiałów 4/5A/5A-S nie nadpisano.

## Baseline i zakres zmian

Aktualne `feature/tarcza`, HEAD **85c277f13fd484e234d0b0dd37ecf81a58010526**, drzewo początkowo czyste, około 415 GiB wolnego miejsca. [Baseline](dowody/etap5b1/baseline.json) zawiera hashe 3878 zastanych śledzonych plików. [Końcowa kontrola](dowody/etap5b1/weryfikacja.json) potwierdza ich niezmienność i ten sam HEAD/branch. Nie oparto stanu na historycznym `273d0045…` ani samej pamięci poprzedniej sesji.

Dodano wyłącznie dokumentację, referencję hostową i nowe dowody pod `docs/bursztynowa-tarcza`. **Zmiany kodu produkcyjnego, ABI i pipeline: brak.** Nie zmieniano BUR, uprawnień, startu, domen, roli Tarczy, bitu 12, BSP2 ani mechanizmów Ring 3. Nie utworzono repozytorium/gałęzi/worktree i nie wykonano switch/commit/push/merge/cherry-pick/reset/stash. Nie scalono BRB. Nie implementowano trwałych polityk, magazynu, managed admission, kont, rotacji, revocation ani transferu.

GCC/G++ 13.4.0 potwierdzony przez istniejący `check-tools`. [Pipeline](dowody/etap5b1/pipeline.json): `make check-tools`, `make -j4 all`, `make -j4 iso-dev` — wszystkie exit 0. Używano wyłącznie `BursztynOS-dev.iso`, disposable RAM gościa i testowego lokalnego HTTP; bez dysków użytkownika. Nie uruchamiano równoległych buildów regenerujących app blobs ani buildów podczas QEMU.

## Najważniejsze ustalenia techniczne

Obecny `.podpis` uwierzytelnia pełny BUR kluczem release RSA-2048/PKCS#1 v1.5/SHA-256 wspólnym z OTA. OTA uwierzytelnia własny kanoniczny wykaz i pośrednio cały BAKT, a nie przestrzeń PublisherId/ProductId. Wbudowane digests wiążą konkretne obrazy i ścieżki z bieżącym jądrem. Tarcza nadal ma niezależne przypisanie dokładnego obrazu. Starsza dokumentacja Cebuli opisuje kierunek ekosystemu; nie znaleziono wdrożonego kontraktu autoryzacji wydawcy, kluczy i produktów, który można by uznać za gotowy mechanizm.

Propozycja: odłączony dokument **256 + N×128 + 256 B**, N=1…16, limit 2560 B. Dokładne typy i trzy 32-bajtowe domeny podpisu/ReleaseId/KeyId są w specyfikacji i wektorach. Nieprzezroczysty stabilny PublisherId32, ProductId jako PublisherId32+ProductLocalId32, ComponentId16 oraz indywidualne ImageId. ReleaseId to hash kanonicznego body w osobnej dziedzinie; `(epoch,sequence)` porządkuje wydania, ale bez magazynu nie chroni przed rollback.

Minimalna autoryzacja: jawne immutable piny kluczy i scope dla **wydawcy, produktu i każdego komponentu**, zatwierdzone przez właściciela w zaufanym buildzie. Sama sygnatura, klucz release, nazwa, manifest i RoleHint nie nadają produktu lub systemowej władzy. Proponowane pierwsze wdrożenie utrzymuje wszystkie stare reguły admission, także konieczność starego podpisu release tam, gdzie obecnie jest wymagana. Proponowany 117 v2 jest wyłącznie projektem, 320 B, bez przydziału numeru i bez zmiany 117 v1. RoleHint nie zastępuje niezależnego przyszłego grantu roli.

Dwa jawne ograniczenia projektu: bez chronionego rejestru nie wykrywa się wszystkich ukrytych deklaracji wspólnego obrazu i nie zachowuje produktu po usunięciu sidecara; bez zaufanego minimum/hardware anchor nie wykrywa się offline rollback. Nie wdrażamy magazynu, aby ukryć te ograniczenia. Potwierdzone pochodzenie nie dowodzi bezpieczeństwa kodu.

## Wyniki wykonanych sprawdzeń

| Sprawdzenie | Wynik i granica dowodu |
|---|---|
| `check-tools`, `all`, `iso-dev` | **PASS**, GCC/G++13, [logi i exit codes](dowody/etap5b1/pipeline.json). Zachowano Gemini i dev audit. |
| ImageId/loader/117, podpisy, BUR v1/v2, launch policy | **PASS host**, rzeczywiste istniejące źródła i ich fixture, [host.txt](dowody/etap5b1/host.txt). Nie test nowego parsera w kernelu. |
| Tarcza, domeny, operator, runtime management, delegacje, GUI i dziennik v2 | **PASS wykonanych celów hostowych**, ASan/UBSan i leak detection według flag w logu. Istniejący `test-tarcza-host` zachowuje własne `detect_leaks=0`; nie deklarujemy pełnego LSan OS. |
| Zbiorcze pierwsze `make` testów | **Nie jest PASS jako całość: exit 2**. Wcześniejsze cele przeszły, GPT scratch przeszedł, kompilację BSF zatrzymał brak systemowego `freetype2.pc`/`ft2build.h`. Błąd infrastruktury pozostawiono w logu, nie zaliczono jako regresji zachowania ani zabitego mutanta. |
| BSF ownership po odtworzeniu lokalnej zależności | **PASS** po zastosowaniu dokładnych override FreeType z raportu 5A-S, bez instalowania pakietów lub zmian Makefile. [Log](dowody/etap5b1/host-wlasnosc-lokalne-deps.txt): 792 checks, 28 allocations, fault injection, zero outstanding; GPT również PASS. Początkowa blokada zależności jest rozwiązana dla tego celu. |
| Pominięte po pierwszej porażce shell i OTA | **PASS osobnego uruchomienia**, [uzupełnienie](dowody/etap5b1/host-uzupelnienie.txt): powłoka 2003/2003 i OOM entry, OTA 33/33. |
| Historyczne mutanty | **PASS 50/50**: 15 operator + 8 domeny + 4 Tarcza + 11 etap4 = 38; dodatkowe 12 ImageId. Pięć niezmienionych skryptów, exit 0, [zapis poleceń](dowody/etap5b1/regresje.json). Kompilacje i kontrole poprzedzają asercje mutantów; nie zaliczano timeoutów ani infrastruktury. |
| Referencja kontraktu, host-only | **PASS 44 nazwanych przypadków**, w tym bieżące BUR Husarza/workera, oraz 392 zmiany oryginalnych bajtów syntetycznych obrazów, 768 truncations, 768 zmian bajtu dokumentu, 20 000 deterministycznych wejść random/structured, max 2560 B. [Wynik](dowody/etap5b1/wektory/wynik.json). To walidacja kontraktu/oracle, nie 44 mutanty produkcji ani coverage-guided fuzzing. |
| Zgodność podpisu z vendored Mbed TLS | **PASS ASan/UBSan/LSan**, [adapter hostowy](referencja-etap5b1/mbedtls_oracle.cpp), [wynik](dowody/etap5b1/mbedtls-oracle.txt): poprawny preimage przechodzi, zmiana domeny/body/podpisu i brak domeny dają dokładnie RSA_VERIFY_FAILED. Nie traktuje OOM jako oczekiwanego złego podpisu. |
| Kanoniczność dokumentacji | **PASS**: odczyt tabel Markdown potwierdza pełne pokrycie 256/128/320 B bez luk/nakładania; literalne długości domen zgodne z 32 B kodu i wektorami; dokładne fixture size/hash/ReleaseId. [Skrypt](dowody/etap5b1/sprawdz_pakiet.py). Nie zastępuje przeglądu semantycznego. |
| Odczyt zastanych rekordów stosu | **PASS**, 188 `.su`, 8923 funkcje, expected 166/166, max6032, 37 ostrzeżeń, progi6144/3072 bez zmian. [Log](dowody/etap5b1/stos-zastany.txt). Nie wykonano nowego pełnego `make test-stos-jadra` dla zmiany wyłącznie dokumentacyjnej; świeży pełny rebuild i analiza kumulacyjna nowego kodu będą bramką 5B.2/3. |
| Natywne GUI/117 v1 i lifecycle | **PASS QEMU**, [log](dowody/etap5b1/qemu-gui.txt), [sidecary](dowody/etap5b1/qemu-gui/wynik.json), [zrzut sprawdzony wizualnie](dowody/etap5b1/qemu-gui/02-tozsamosc-podpis-produkt.png). SHA i size rzeczywistych bajtów BUR, rola dokładnego obrazu Tarczy, jawny brak produktu/wydawcy, cleanup i nowa generacja po restarcie Notatnika. |
| Zwykły Husarz i worker | **PASS QEMU**, [log](dowody/etap5b1/qemu-husarz.txt), [ImageId](dowody/etap5b1/qemu-husarz/identities.json): lokalny HTTP przed, blokada nowego URL bez żądania na serwerze po ograniczeniu sieci, nowy URL po przywróceniu, natywny dziennik. Zmieniono tylko lokalizację wyników testu w pamięci wrappera, żadnych źródeł gościa. |
| Pozostałe trzy runtime controls w nowym QEMU | **NOT RUN w 5B.1**; przeszły istniejące hostowe testy zarządzania, zachowano historyczne pełne QEMU i niezmieniony artefakt 5A-S. Nie twierdzimy, że nowy scenariusz sieci sprawdził wszystkie cztery kontrolki. |
| Strict metadata na bieżącym dev ISO | **FAIL audytu / produkcja BLOCKED**, exit1, 662 pliki i 6 znalezisk ścieżek źródłowych w GRUB: i386-pc oraz x86_64-efi `gcry_hwfeatures.mod`/`pubkey.mod`, dwa w installer BOOTX64.EFI. [Raport](dowody/etap5b1/audyt-strict.json). Dev audit przechodzi z dotychczasowym kontraktem; nie osłabiono strict ani nie wykonano zmian GRUB. Nie zbudowano wydania produkcyjnego. |
| Nowy parser C/C++, runtime auth produktu, 117 v2, nowe GUI | **NOT RUN / NOT IMPLEMENTED** — wymagają zaakceptowania kontraktu i kolejnych etapów. OOM i stale PID dla nowej integracji są w planie, nie jako pozornie wykonane fixture. |
| Sprzęt fizyczny, anti-rollback, PKI/rotation/revocation/transfer, BRB integration | **NOT RUN / poza zakresem**. |

## Pamięć i pomiar referencyjny

[Kontrola hashy](dowody/etap5b1/weryfikacja.json) wykazała, że aktualny `system_operacyjny.bin` jest **bajtowo identyczny** z zapisanym artefaktem 5A-S: `96c9574ded090b8d7cc4affd934028e934965c8d4d74215f24e5c4c1ccde2119`. Także sześć porównanych app BUR zachowało dokładne hashe i rozmiary. ISO ma inny pełny hash po ponownym pakowaniu; nie jest to zmiana ImageId aplikacji. Bieżące hashe są w kontroli.

| Sekcja | 5A-S → teraz, B | Różnica |
|---|---:|---:|
| .text | 1243392 → 1243392 | 0 |
| .rodata | 516880 → 516880 | 0 |
| .data | 7770208 → 7770208 | 0 |
| .bss | 3645168 → 3645168 | 0 |

[PT_LOAD](dowody/etap5b1/ptload.txt): file/mem `0x50/0x50` R, `0x12f900/0x12f900` RX, `0x7e310/0x7e310` R, `0x769060/0xae3ef0` RW. `kernelend=0xD94000`; linker ASSERT `0xF00000` daje arytmetyczny zapas 1490944 B, niezależny próg raportu BRB `0xE00000` — 442368 B. Który budżet obowiązuje po integracji, pozostaje nierozstrzygnięte. Nie scalano BRB i nie zmieniano linkerów. Nie wolno dodawać niezależnych zapasów obu gałęzi.

**Nowy produkcyjny koszt 5B.1: 0 B**, brak nowej alokacji, haszowania lub kodu wykonawczego w OS. Projekt v2 zakłada potencjalnie +3584 B sidecara i ≤9216 B pilotażowych pinów, dokument heap ≤2561 B, parser bez dużych obiektów automatycznych. To rachunek propozycji, nie dokonana rezerwacja; szczyt heap/stack RSA i realne rozmiary kodu pozostają UNKNOWN przed 5B.2.

Hostowy Python oracle (parse + sprawdzenie pina + RSA + match) mierzył 100 warm-up + 1000 próbek: **median 42039,5 ns, p95 47981 ns, p99 77627 ns, max 116084 ns**. [Surowy wynik parametrów](dowody/etap5b1/wektory/wynik.json). To czas procesu hosta, obejmuje Python i `cryptography`, **nie wynik parsera C++/kernela, QEMU guest ani sprzętu fizycznego z Bursztyn OS**. Pomiary kodu nowej tożsamości w guest/hardware są NOT RUN, bo nie jest wdrożony. Nie wywodzimy z tej próbki maksymalnego kosztu RSA ani granicy czasu rzeczywistego.

## Odtworzenie

Z głównego katalogu repo, bez konkurencyjnych buildów:

```bash
make check-tools
make -j4 all
make -j4 iso-dev
make test-tozsamosc-obrazu-host test-package-signature-host test-launch-policy-host test-bur-v2-aslr-host
make test-tarcza-host test-tarcza-ui-host test-pzb-domeny-host test-pzb-operator-host test-pzb-zarzadzanie-host test-tarcza-zarzadzanie-ui-host test-pzb-delegacja-host test-tarcza-dziennik-v2-host
make FREETYPE_CFLAGS=-I.bsf-test/deps/usr/include/freetype2 FREETYPE_LIBS=-l:libfreetype.so.6 test-stos-wlasnosc-host
make test-stos-shell-host test-aktualizacje
python3 testy/test_pzb_operator_mutacje.py
python3 testy/test_pzb_domeny_mutacje.py
python3 testy/test_tarcza_mutacje.py
python3 testy/test_tarcza_etap4_mutacje.py
python3 testy/test_tozsamosc_mutacje.py
python3 narzedzia/analiza_stosu.py --dir . --makefile Makefile --fail-on-missing --max-frame 6144 --warn-frame 3072
python3 docs/bursztynowa-tarcza/referencja-etap5b1/kontrakt.py --out /tmp/bursztyn-5b1-wektory
```

Lokalne nagłówki FreeType pochodzą z wcześniejszego 5A-S; dokładne odtworzenie ich przygotowania opisuje [jego raport](raport-etap5a-s.md). Nie są nową zależnością produkcyjnego kernela. Komendy adaptera RSA z sanitizerami i rozróżnienie referencji od implementacji: [README referencji](referencja-etap5b1/README.md).

Odtworzenie GUI 117:

```bash
mkdir -p .tarcza-test/etap5a
g++-13 -std=c++17 -fcoroutines -O0 -ffunction-sections -fdata-sections -I. -Ijadro/bws -Ijadro/gui -Ijadro/fs testy/tozsamosc_ui_layout.cpp -Wl,--gc-sections -o .tarcza-test/etap5a/ui-layout
python3 testy/test_tozsamosc_gui_qemu.py --out /tmp/bursztyn-5b1-gui
```

Dokładny wrapper użyty dla istniejącego testu Husarza zachowuje źródło produkcyjne i kieruje dowody do nowego katalogu:

```python
from pathlib import Path
p = Path('testy/test_tarcza_husarz_qemu.py').resolve()
s = p.read_text()
old = "OUT=ROOT/'.tarcza-test/etap4/husarz-siec'"
assert s.count(old) == 1
s = s.replace(old, "OUT=ROOT/'docs/bursztynowa-tarcza/dowody/etap5b1/qemu-husarz'")
exec(compile(s, str(p), 'exec'), {'__file__': str(p), '__name__': '__main__'})
```

Przy powtórzeniu wybrać nowy katalog, aby nie nadpisać zachowanych dowodów. Strict audit uruchomiono bez `--report-only`:

```bash
python3 narzedzia/verifyreleasemetadata.py BursztynOS-dev.iso --output /tmp/bursztyn-5b1-strict.json
# Oczekiwany w zastanym srodowisku exit 1 / 6 znalezisk GRUB; nie zamieniac na PASS.
python3 docs/bursztynowa-tarcza/dowody/etap5b1/sprawdz_pakiet.py
git diff --check
```

## Decyzja i ograniczenia

Pakiet **5B.1 jest gotowy do akceptacji konkretnego kontraktu**. Właściciel powinien rozstrzygnąć B01–B06 przed implementacją 5B.2, w tym identyfikatory, serializację, profil RSA, scope i limity; następnie osobno przyjąć integrację B07–B08 przed 5B.3. Rotacja, odwołanie, transfer, przyszła Cebula, granty ról i trwałe mechanizmy pozostają jawnie odroczone zgodnie z B09–B10. Nie traktujemy przyjęcia ogólnego kierunku jako akceptacji tych konkretnych bajtów.

Etap 4 pozostaje **PARTIAL** dla rezerwacji legacy. Etap 5A-S pozostaje **PASS** dla audytu indywidualnych ramek i **PARTIAL** dla pełnego zużycia kumulacyjnego. Produkcja pozostaje **BLOCKED** przez niezależny audyt GRUB. Nie deklarujemy kompletnego bezpieczeństwa stosów, trwałych polityk, uwierzytelnionych produktów w działającym systemie, Tarczy 1.0 ani gotowości produkcyjnej. Nie rozpoczynamy 5B.2/3 bez kolejnej decyzji właściciela.
