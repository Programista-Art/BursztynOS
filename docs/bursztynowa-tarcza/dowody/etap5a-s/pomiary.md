# Pomiary 5A-S

Środowisko: [srodowisko.json](srodowisko.json). Fizyczny Bursztyn OS: **NOT RUN**. Czasy hosta nie są czasami BWS ani sterty jądra w gościu.

## Sekcje i PT_LOAD

Porównanie z rzeczywistym baseline Stage 5A na `273d004…`, nie z wersją przed 5A.

| Sekcja | Przed, B | Po, B | Delta, B |
|---|---:|---:|---:|
| .text | 1243312 | 1243392 | +80 |
| .rodata | 516816 | 516880 | +64 |
| .data | 7767456 | 7770208 | +2752 |
| .bss | 3645168 | 3645168 | +0 |

`__kernel_end`: **0xd93000 → 0xd94000**, wzrost zaokrąglonego obrazu 4096 B. Zapas do niezmienionego ASSERT `0xF00000`: **1456 KiB**. Arytmetyczny zapas do raportowanego progu BRB `0xE00000`: **432 KiB**. Rozbieżność progów pozostaje nierozstrzygnięta; nie jest to budżet przyszłego wspólnego obrazu BRB/Tarcza.

Nie przybyło BSS. `.data` obejmuje osadzone skompresowane aplikacje; zmiana skompresowanych bajtów nie jest nowym buforem scratch jądra. Pełne segmenty (FileSiz/MemSiz/VA/flags): [przed](baseline-ptload.txt), [po](final-ptload.txt); [sekcje i hashe zwykłych artefaktów](pamiec.json). ELF z debug info nie jest rozmiarem pamięci ładowania.

## Zastępcza pamięć — pojemność i częstotliwość

| Właściciel | Żądany payload | Częstotliwość / kres życia | Sprawdzenie |
|---|---:|---|---|
| PSF move | 8192 B | Jedna alokacja po preflight, zero dla no-op/kolizji; zwolnienie przy każdym return/rollback | 576 alokacji / 576 przeniesień w benchmarku, outstanding 0; OOM i trzy fazy rollbacku host |
| VirtIO GPT metadata | 6168 B | Jedna na walidację po markerze, tylko diagnostyka dopuszczenia destrukcyjnego testu; wolna przed resetem/PMM delta | Helper: 4 udane alokacje, także dwa zagnieżdżone bufory (12336 B payload peak), outstanding 0; OOM odrębny wynik |
| BSF cztery katalogi | 3104 B | Jedna na duży plik w `examine`, nie na face/glyph; zwolnienie po pętli | 28 alokacji w scenariuszu katalogu, jeden wymuszony OOM, outstanding 0 |
| Powłoka wejście | 2048 B | Raz na proces; ponowne użycie w każdej iteracji, odzyskanie przez zakończenie procesu | Test realnego `_start` przy OOM; normalny native test sprawdza ten sam bufor po Unicode/history |
| Tarcza / Zasobnik / model urządzeń | 0 nowych B | Istniejące obiekty i skrócone czasy życia | Bez dodatkowego scratch/registry |

Kernel `kmalloc` wyrównuje do 16 B; nagłówek bloku to 48 B. W typowej ścieżce split oznacza to 8240 B dla backupu PSF oraz 6224 B dla tabeli GPT wraz z wyrównaniem/nagłówkiem. To opis kosztu alokatora, nie gwarancja dokładnego przyrostu fizycznych stron. Alokator Ring 3 ma nagłówek 32 B i wyrównanie 16 B; analogiczne koszty bloków to 3136 B i 2080 B. Rozwój mapowania sterty jest stronicowy i zależy od istniejących wolnych bloków. Nie zmieniano alokatorów.

Nie wykazano narastania outstanding tych nowych obiektów w sprawdzonych przebiegach. Nie jest to dowód braku dowolnego wycieku lub fragmentacji OS. Testy wymuszają brak pamięci bez nieograniczonego wypełniania sterty; nie przeprowadzono globalnego stress exhaustion systemu.

## Powtarzane pomiary hostowe

GCC/G++ 13, `-O2`, bez sanitizerów, rzeczywiste PSF i model urządzeń przy granicach fixture; zegar `steady_clock`, ns. Dwa przebiegi przed i dwa po w kolejności przed/po/po/przed. Każdy ma 32 rozgrzewki i 256 próbek. PSF: próbka pary ruchów pliku między dwoma katalogami w RAM; model: partia 16 aktualizacji po 8 dysków i 8 interfejsów, wynik na aktualizację. Mediana średnia środkowych; p95/p99 nearest rank. Bez affinity i blokady częstotliwości.

| Wariant | Operacja | Min | Mediana | p95 | p99 | Max |
|---|---|---:|---:|---:|---:|---:|
| 1: baseline | PSF-move-pair | 5792 | 5875.5 | 9240 | 32244 | 33570 |
| 1: baseline | device-model-8-plus-8 | 1807 | 1814.5 | 3498 | 4754 | 5157 |
| 2: after | PSF-move-pair | 5875 | 5942.5 | 13759 | 26017 | 42628 |
| 2: after | device-model-8-plus-8 | 1733 | 1772.5 | 3361 | 4294 | 6752 |
| 3: after | PSF-move-pair | 5877 | 5925.0 | 6057 | 24019 | 30262 |
| 3: after | device-model-8-plus-8 | 1701 | 1729.5 | 3440 | 4840 | 5854 |
| 4: baseline | PSF-move-pair | 6808 | 7062.0 | 25215 | 32211 | 42747 |
| 4: baseline | device-model-8-plus-8 | 1759 | 1808.0 | 3785 | 4825 | 5039 |

[Surowe próbki statystyczne i liczby alokacji](benchmark-probki.json), [log przebiegu](benchmark-final.txt), [polecenia kompilacji przed](bench-build-baseline.txt), [po](bench-build-after.txt). Źródła baseline są odczytywane przez `git show` do jednorazowego katalogu, bez checkout/worktree.

Mediany PSF dla pary ruchów wynoszą 5,88–7,06 µs przed i 5,93–5,94 µs po. To mały fixture metadanych w RAM z hostowym malloc; nie dowód kosztu kernelowego first-fit, IRQ latency ani nośnika BSP2. Ogony wyraźnie zmieniają się między przebiegami. Model nie wykazał wzrostu mediany w tym pomiarze; nie wywodzić z tego gwarancji wydajności na sprzęcie. Brak osobnego benchmarku realnego destrukcyjnego zapisu sprzętu, kernelowego malloc i odrzucenia przy skrajnej fragmentacji: **NOT RUN**.

## Stos i runtime

Pełna tabela siedmiu ramek, konteksty, sumy fragmentów ścieżek i ograniczenia są w [raporcie](../../raport-etap5a-s.md). Nie sumować arbitralnych największych ramek wszystkich aplikacji ani utożsamiać limitu 6144 B z wielkością stosu. Obserwator zatrzymał pojedynczy vCPU TCG po scenariuszu natywnym i odczytał istniejące `g_metryki` oraz wzorzec `0xCC` na przydzielonych stosach Ring 0. Nie dodał instrumentacji, nie zmienił pamięci gościa i nie zapisał surowych stosów ani adresów do wyniku. Sprawdził canary i brak mapowania dolnej guard page.

| PID w tym przebiegu | Watermark, B | Próbkowany max, B | Pozostało, B | Canary / guard |
|---:|---:|---:|---:|---|

| 1 | 6056 | 6056 | 59480 | PASS / PASS |
| 2 | 3496 | 3496 | 62040 | PASS / PASS |
| 3 | 3496 | 3496 | 62040 | PASS / PASS |
| 4 | 3496 | 3496 | 62040 | PASS / PASS |
| 5 | 6056 | 6056 | 59480 | PASS / PASS |

[Wynik natywnego QEMU](qemu-native/wynik.json). Maksimum 6056 B dotyczy **obserwowanych stosów Ring 0**, a największa ramka 6032 B z audytu dotyczy **modelu Ring 3** — nie porównywać tych liczb jako tego samego budżetu. Nie badano wszystkich ścieżek, wszystkich stanów IRQ lub danych wejściowych. Watermark jest dolnym dowodem osiągniętej głębokości, nie granicą najgorszego przypadku; zapis bajtów zgodnych z `0xCC` może ją zaniżyć. Ring 3, BOOTSTACK i IST runtime high-water: **NOT RUN**.

## Inspekcja 117 w TCG po poprawkach

16 rozgrzewek i 128 próbek rzeczywistego BWS117, wraz z BWS60 i planowaniem: min 19690 ns, mediana 19900 ns, p95 21720 ns, p99 55750 ns, max 8384230 ns. [Surowe próbki](qemu-runtime/benchmark-117.json). Historyczna mediana 5A wynosiła 19970 ns; te różne przebiegi nie dowodzą niewielkich różnic ani gwarantowanej latencji. Nie dodano haszowania do odczytu 117; jego implementacja i loader pozostają niezmienione w 5A-S.
