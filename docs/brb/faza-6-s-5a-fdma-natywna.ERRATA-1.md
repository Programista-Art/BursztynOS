# ERRATA-1 do `faza-6-s-5a-fdma-natywna.md` (6-S.5a-FAIL-AUD-R, 2026-12-14)

Raport F-DMA pozostaje bez zmian. Werdykt `fail-FDMA-1` bez zmian: **ODRZUCONE**.
- 62 z 68 warunków spełnione, 6 odrzuceń, 0 braków.
- Kod procedury 1, `akceptacja_procedury == false`.

Autoryzacja F-DMA została zużyta. Ta errata niczego nie wykonuje ponownie i nie zmienia dowodów.

## Sprostowanie

Raport (§4.3) mówi: „Rekord jądra w K1 i K2 jest identyczny”. To twierdzenie jest **nieścisłe**. Pliki `g_diag6s5af_dowod.bin` mają różne skróty:

| punkt | plik | SHA-256 (prefiks) | słowo 0 (`ETAP`) |
|---|---|---|---|
| K0-przed | `obs-00-FDMA-K0-przed/g_diag6s5af_dowod.bin` | `9c204ec55b72c473…` | 1 |
| K1-po-resecie | `obs-01-FDMA-K1-po-resecie/g_diag6s5af_dowod.bin` | `bcfb35bbe4f2926c…` | 3 |
| K2-koniec | `obs-02-FDMA-K2-koniec/g_diag6s5af_dowod.bin` | `012111fd43804214…` | 5 |

**Porównanie binarne K1 i K2.** Pliki mają po 544 B i różnią się **wyłącznie bajtem 32**:
- 32-bajtowy nagłówek (`MAGIA`, wersja, kod, liczba słów) jest identyczny;
- słowo 0 to pole `ETAP` i ma wartość 3 w K1 oraz 5 w K2;
- pozostałe 63 słowa są identyczne bajt w bajt, w tym wszystkie pola DMA i PMM wymienione w §4.3.

**Znaczenie `ETAP`.** Według nakładki `narzedzia/fixtures/diag6s5a_f/diag6s5af_kernel.inc` jest to metadana przebiegu diagnostyki:
- ETAP = 3 jest ustawiane przed próbą zwolnienia i przed punktem K1;
- potem ustawiane jest ETAP = 4 i następuje `czekaj_ms(3000)`;
- ETAP = 5 jest ustawiane przed punktem K2.

Różnica jest więc oczekiwana. Nie oznacza zmiany stanu zasobów.

## Skutek

- Żadne pole DMA ani PMM nie różni się między K1 a K2. Lista pól w §4.3 jest poprawna.
- Polityka nie porównuje `ETAP` w warunkach K1→K2. Werdykt i liczby warunków (62/68) się nie zmieniają.
- Poprawne sformułowanie brzmi: „Rekord jądra w K1 i K2 jest identyczny we wszystkich polach DMA/PMM. Różni się wyłącznie polem `ETAP` (3 → 5), które oznacza postęp przebiegu diagnostyki.”

Szczegóły: `docs/brb/faza-6-s-5a-fail-aud-r.md`, sekcja o weryfikacji dowodów historycznych.
