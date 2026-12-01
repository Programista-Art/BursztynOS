# Pomiary etapu 4

Wszystkie wartości czasu: ns. Nie są to pomiary OS na fizycznym sprzęcie. Środowisko, rozgrzewkę i granice opisuje [raport](../../raport-etap4.md). Mediana to średnia dwóch środkowych próbek dla parzystego N; p95/p99: nearest-rank.

## Host – funkcje z fixture

32 rozgrzewki + 256 próbek, -O2 bez sanitizerów. Krótkie operacje w partiach 128; podano czas na operację. Transport, zegar jądra i pamięć użytkownika są makietami. Odczyt v2: 448 zajętych rekordów.

| Operacja | N | Min | Mediana | Max | p95 | p99 |
|---|---:|---:|---:|---:|---:|---:|
| 115-przygotuj | 256 | 38 | 40.0 | 44 | 43 | 43 |
| 115-zatwierdz | 256 | 251 | 271.0 | 391 | 298 | 329 |
| walidacja-delegacji | 256 | 17 | 17.0 | 17 | 17 | 17 |
| log-identyczne | 256 | 27 | 27.0 | 63 | 27 | 27 |
| log-rozne | 256 | 49 | 51.0 | 95 | 52 | 53 |
| log-odczyt-v2-448 | 256 | 92622 | 92738.0 | 109788 | 95583 | 99535 |

## QEMU TCG – rzeczywiste BWS

16 rozgrzewek + 128 próbek. Pomiar przez BWS 60 zawiera koszt odczytu czasu i planowania. Odczyt v2 kopiuje pełny bufor 65584 B, w tym początkowe zdarzenia autoryzacji.

| Operacja | N | Min | Mediana | Max | p95 | p99 |
|---|---:|---:|---:|---:|---:|---:|
| 103-pelny | 128 | 2682250 | 4763935.0 | 27116110 | 9312260 | 22605020 |
| 103-bez-pamieci | 128 | 884550 | 928440.0 | 5295130 | 5176610 | 5290450 |
| 113-v3 | 128 | 18670 | 18870.0 | 4345160 | 20730 | 37800 |
| 112-v1 | 128 | 13550 | 13745.0 | 4376590 | 26360 | 32780 |
| 112-v2 | 128 | 319030 | 323315.0 | 4840430 | 4419390 | 4641150 |
| 115-anuluj | 128 | 8190 | 8340.0 | 36470 | 8670 | 28490 |

## QEMU TCG – pełny scenariusz GUI

Naturalne interakcje dwóch generacji Tarczy; brak jednolitej rozgrzewki. Przygotowanie i potwierdzanie mają różne wyniki i skutki. Odświeżanie: BWS + model, bez pełnego renderowania do ekranu. Pierścienie pomiarów mają limity 64/128; to próbka scenariusza, nie pomiar każdej ramki.

| Operacja | N | Min | Mediana | Max | p95 | p99 |
|---|---:|---:|---:|---:|---:|---:|
| przygotuj | 16 | 21250 | 22535.0 | 131410 | 131410 | 131410 |
| zatwierdz | 13 | 39350 | 69400 | 15402060 | 15402060 | 15402060 |
| odswiezanie | 147 | 1355470 | 1497630 | 71489810 | 32318680 | 65829650 |

Walidacja delegacji i generowanie zdarzeń zostały wyizolowane na hoście. Cała atrybucja z HPET i pełne renderowanie GUI: NOT RUN jako osobne mikrobenchmarki. Pojedynczy wynik TCG nie opisuje wydajności sprzętu.

Rozmiary struktur (bajty): `{"domeny_rezerwacje":3856,"konteksty":1160,"operator":2184,"router":112,"dziennik":71736,"migawka112v2":65584}`. Same rekordy 1024 × 128 B kosztowałyby 131072 B, wobec 65536 B dla 512; dochodzą migawka i indeksy.
