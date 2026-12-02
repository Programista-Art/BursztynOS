# Inwentarz przeglądu 5B.1

Punkt odniesienia: `feature/tarcza`, `85c277f13fd484e234d0b0dd37ecf81a58010526`. **Żaden zastany śledzony plik nie został zmieniony.** [Baseline 3878 hashy](dowody/etap5b1/baseline.json) i [kontrola źródeł oraz artefaktów](dowody/etap5b1/weryfikacja.json) pozwalają to sprawdzić. Pole `source_inventory` zawiera dokładne ścieżki, wielkości i SHA-256 źródeł użytych w przeglądzie. Nie jest listą zmian produkcji.

| Obszar | Źródła i ustalenie |
|---|---|
| Decyzje i historia | `decyzje-etap5a.md`, `polityki-trwale-projekt.md`, `raport-etap4.md`, `raport-etap5a.md`, `raport-etap5a-s.md`; zachowano oryginały oraz ich dowody. |
| Ekosystem Cebuli | `docs/07_ekosystem_i_formaty.md`; dokument koncepcji/struktury, nie wdrożony kanoniczny kontrakt zaufania. |
| BUR i loader | `jadro/fs/loader.h`, `loader.cpp`, `bur_v2.h`; formaty v1/v2, prywatny bufor, wymagania podpisu i ścieżek, ImageId, system role, publikacja oraz cleanup. |
| Istniejąca kryptografia aplikacji | `jadro/fs/podpis_paczki.h/.cpp`, `tozsamosc_systemowa.h`, `skroty_systemowe.generated.h`; podpis całego BUR i dokładne wbudowane digests. |
| Identity sidecar i ABI | `jadro/fs/tozsamosc_obrazu.h`, `tozsamosc_runtime.h`; opis72/odpowiedź96/sidecar1280 B, pełna generacja. |
| BWS/PZB | `jadro/bws/bws_api.h`, `syscalls.cpp`, `bws_nowoczesne.cpp`, `uruchamianie_polityka.h`, `pzb.h`, `pzb_domeny.h`, `tarcza.h`; aktualne numery, uprawnienie inspekcji, pamięć użytkownika, role i generacje. |
| Natywne UI | `programy/tarcza/okno.h`, `programy/menedzer_zadan/model.h`; obecna karta szczegółów i bezwarunkowo jawny brak ProductId/PublisherId. Brak zmian GUI. |
| OTA i klucze | `jadro/aktualizacja/aktualizacja.cpp`, `aktualizacja_format.h`, `aktualizacja_klucz.h`; `narzedzia/aktualizacje/podpisz_aktualizacje.py`, `generuj_naglowek_klucza.py`; rzeczywiste preimage i fingerprint SPKI. |
| Mbed TLS | `biblioteki/mbedtls/bursztyn_mbedtls_config.h`, `include/mbedtls/version.h`, `library/rsa.c`, `library/sha256.c`; 2.28.8, profil, kontrola wyników, alokacje i crypto-yield. |
| Build i ograniczenia | `Makefile`, `narzedzia/analiza_stosu.py`, `jadro/arch/linker.ld`, `narzedzia/verifyreleasemetadata.py`, `verify_dev_iso_audit.py`; zachowane progi i pipeline. |
| Regresje | `testy/test_tozsamosc_inspekcja.cpp`, `test_podpis_paczki.py`, pięć skryptów mutacji, `test_tozsamosc_gui_qemu.py`, `test_tarcza_husarz_qemu.py`; wszystkie zachowano, wykonania w nowych dowodach. |

Nowe materiały:

- [Kontrakt 5B.1](kontrakt-tozsamosci-etap5b1.md) — normatywna propozycja bajtów i decyzje do akceptacji.
- [Raport](raport-etap5b1.md) — rzeczywiste wyniki, ograniczenia i odtworzenie.
- [Referencja hostowa](referencja-etap5b1/README.md), `kontrakt.py`, `mbedtls_oracle.cpp` — materiał eksperymentalny poza produkcyjnym buildem.
- `dowody/etap5b1`: baseline, logi kompilacji, regresji i mutantów, wektory binarne/JSON, pomiar hosta, sekcje/PT_LOAD, audyty i nowe scenariusze QEMU/screenshoty. Skrypt `sprawdz_pakiet.py` odtwarza kontrolę zakresu i spójności dokumentacji.

Wektory zawierają tylko podpisy i publiczny modulus testowego klucza; nie dodano kluczy prywatnych. Binarne fixture nie są aplikacjami instalowanymi w ISO. Nie dodano nagłówka produkcyjnego, syscalla, tabeli uprawnień, wpisów wydawcy ani nowego formatu BUR/BSP2.
