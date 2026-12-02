# Pomiary etapu 5A

Wszystkie czasy w ns. Środowisko i granice: [srodowisko.json](srodowisko.json). To nie są pomiary Bursztyn OS na sprzęcie fizycznym. Host: GCC/G++ 13, -O2 bez sanitizerów, steady_clock. Mediana dla parzystego N jest średnią środkowych; p95/p99: nearest-rank.

## SHA-256 pełnych obrazów na hoście

32 rozgrzewki + 256 próbek na obraz, bez batchingu. Rzeczywisty `podpis_sha256` i istniejące vendored źródło SHA, bez RSA i kosztu loadera/FS. Bufor w RAM, pomiar ciepły.

| Obraz | Bajty | N | Min | Mediana | p95 | p99 | Max |
|---|---:|---:|---:|---:|---:|---:|---:|
| tarcza.bin | 358392 | 256 | 1556337 | 1579584.0 | 1646237 | 1671030 | 1692172 |
| przegladarka.bin | 709144 | 256 | 3003987 | 3118946.0 | 3291938 | 4075791 | 5337343 |
| husarz_worker.bin | 255560 | 256 | 1084199 | 1125850.5 | 1267642 | 1957905 | 2092461 |

[Dane](hash-host.json), [polecenia](benchmark-final.txt). Dla ścieżek z już udanym wspólnym SHA nie dodaje się kolejnego haszowania. Dla dotąd zwolnionych z podpisu zwykłych obrazów jest jeden dodatkowy przebieg pełnego bufora. Nie wyizolowano całej latencji startu w QEMU ani SHA jako osobnego mikrobenchmarku gościa: NOT RUN.

## Odczyt inspekcji

| Środowisko i zakres | N | Min | Mediana | p95 | p99 | Max |
|---|---:|---:|---:|---:|---:|---:|
| Host: rzeczywisty handler, makiety pamięci/schedulera | 256 | 69 | 70.0 | 71 | 71 | 136 |
| QEMU TCG: rzeczywisty BWS 117 i BWS 60 | 128 | 19780 | 19970.0 | 35890 | 53540 | 26698890 |

Host: 32 rozgrzewki, 256 próbek w partiach 128 odczytów, czas na operację. Nie jest to koszt rzeczywistej walidacji tablic stron. QEMU: 16 rozgrzewek + 128 próbek, zawiera koszt odczytu zegara i planowania. Maksimum może obejmować przerwę wykonania; pojedynczy wynik TCG nie opisuje sprzętu. [Host](inspection-host.json), [gość wraz z surowymi próbkami](qemu-runtime/benchmark-117.json).

## Pamięć i sekcje

| Obiekt | Bajty |
|---|---:|
| Sidecar 16 × (generacja 8 B + opis 72 B) | 1280 BSS |
| Opis obrazu / odpowiedź BWS117 | 72 / 96 |
| Lokalny kontekst pojedynczego bufora | 56 |
| Ramka `podpis_sha256` / `mbedtls_sha256_ret` / funkcji kompresji bloku SHA | 16 / 176 / 480 |

Liczby ramek to osobne wyniki .su, nie suma dowolnych funkcji i nie pomiar szczytu całego stosu. Nie dochodzi alokacja pełnego obrazu; istniejący bufor loadera i dotychczasowe zasoby mapowania zachowano. Test loadera sprawdza liczbę/rozmiar alokacji, podmianę źródła i rollback.

| Sekcja | Przed | Po | Różnica B |
|---|---:|---:|---:|
| .text | 1240976 | 1243312 | 2336 |
| .rodata | 516816 | 516816 | 0 |
| .data | 7766144 | 7767456 | 1312 |
| .bss | 3643856 | 3645168 | 1312 |

`__kernel_end`: 0xd92000 → 0xd93000; wzrost zaokrąglonego obrazu 4096 B. ASSERT niezmieniony 0xF00000, zapas 1460.0 KiB; arytmetyczny zapas wobec progu raportu BRB 0xE00000: 436.0 KiB.

To różnice konkretnych artefaktów przed/po, z osadzonymi skompresowanymi aplikacjami i wyrównaniem; nie sumować ich z pełnymi kosztami już istniejącego loggera. Plik ELF z debug info nie jest rozmiarem mapowania. [PT_LOAD przed](baseline-ptload.txt), [PT_LOAD po](final-ptload.txt), [sekcje i symbol sidecara](pamiec.json). Zapas po przyszłej integracji BRB pozostaje UNKNOWN; nie zwiększano limitów.

## Stos — wynik ograniczony i nieudany globalny audyt

| Funkcja | Przed | Po | Różnica B |
|---|---:|---:|---:|
| Loader | 1968 | 2096 | 128 |
| Dispatcher BWS | 496 | 592 | 96 |
| Tarcza odświeżanie (Ring 3) | 13136 | 13136 | 0 |

`make test-stos-jadra`: **FAIL**, siedem ramek ponad globalny limit 6144 B (analizator obejmuje również jednostki Ring 3). Niezmienione `OknoTarczy::odswiez` ma 13136 B zarówno przed, jak i po; potwierdzono ponowną kompilacją źródła baseline w jednorazowym fixture bez checkout. Pozostałe przekroczenia: Task Manager 11824, pulpit 9312, VirtIO block stress 8816, PSF move 8672, BSF examine 7600, shell 6896 B. Źródła tych modułów nie zostały zmienione. Nie osłabiono analizatora/progu i nie naprawiano podsystemów poza zakresem. To jawne ograniczenie całości regresji i brak produkcyjnej akceptacji, nie PASS audytu stosu.

[Pełny nieudany audyt](host-final-1.txt), [baseline UI .su](baseline-tarcza-odtworzone.su), [loader](final-loader.su), [dispatcher](final-syscalls.su), [SHA](final-sha256.su).
