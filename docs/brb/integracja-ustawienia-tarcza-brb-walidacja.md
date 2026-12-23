# Walidacja końcowa integracji: BRB, Bursztynowa Tarcza, Ustawienia

**Decyzja właściciela: DEVELOPMENT INTEGRATION ACCEPTED** (2026-12-23, sekcja 7).

**Wynik walidacji: READY FOR DEVELOPMENT INTEGRATION ACCEPTANCE.** Jedyna autoryzowana sesja KVM `int-walid-1` (2026-12-23) spełniła wszystkie kryteria P1–P9, w tym 15 z 15 kroków P9. Wynik dotyczy tylko wskazanego ISO i konfiguracji maszyny. Nie jest certyfikacją wydania.

## 1. Stan bazowy (potwierdzony 2026-12-23)

| Element | Wartość |
|---|---|
| Opublikowany merge commit | `6c7bd131eddacd478b0f18b82308d69c6845610e` |
| Rodzic 1, `integracja/ustawienia-tarcza` | `1713c5bccb7a92ff66f5d7db01417356c9e4ba1d` |
| Rodzic 2, `feature/bootloader` | `6466d41ba22d462b6078078dc9b29b469345d027` |
| Gałąź zdalna `integracja/ustawienia-tarcza-brb` | równa merge commitowi |
| Gałęzie źródłowe i `main` na origin | bez zmian (`main` = `ba62305`) |
| Drzewo robocze przed tym raportem | czyste |

## 2. Artefakty

Użyto ponownie artefaktów z [raportu integracji](integracja-ustawienia-tarcza-brb.md). Nic nie przebudowano.

| Artefakt | SHA-256 |
|---|---|
| ISO BRB Live DEV | `62c67646d3e109800ae2ba66fbb63f67d2c7363aed91b2c14f92320c1eb81efe` |
| Jądro z ISO, bez symboli | `2d768da9f1be3008e581cfe50551cacd27e3df492e203024923e5693f070e5fd` |
| Jądro ELF z symbolami | `dfbb9bb598b72e267b51cee44e0e9b6e7020601c9636ab82a4743462a7a860bf` |
| BRB EFI | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` |

Pliki ELF Ustawień, Tarczy i Notatnika, z których sesja odczytuje adresy symboli, po konwersji dają pliki identyczne z budową. Obrazy Tarczy i Notatnika są też identyczne z osadzonymi w jądrze.

## 3. Plan sesji `int-walid-1`

Jedno uruchomienie, bez ponowień. Katalog: `.brb-build/integracja-walidacja/` (ignorowany przez git).

- **Gość:** OVMF, KVM bez przejścia na TCG, 2 GiB, 1 vCPU. ISO tylko do odczytu, brak dysków. Karta sieciowa z `restrict=on`, bez dostępu do sieci zewnętrznych. Bez okna na ekranie.
- **Limity hosta:** 2816M/3G, wymiana 256M, CPU 300%, jak w `fpa-prod-1`. Budżet QEMU podniesiono z 300 do 600 s, bo sesja obejmuje obsługę okien.
- **Narzędzia:** niezmienione adaptery `sesja_prod_6s5a`, `migawka_6s5a`, `audyt_offline_6s5a` oraz `desktop_qemu_lib` i `bsf_process_observer`. Nowy jest tylko skrypt łączący je w scenariusz. Pamięć gościa jest wyłącznie czytana.

| Kryterium | Dowód |
|---|---|
| P1 tożsamość i KVM | skróty, `query-kvm`, ISO niezmienione |
| P2 OVMF → BRB → jądro | kamienie COM1 i ich kolejność |
| P3 PMM, VMM, HHDM | COM1, audyt |
| P4 pulpit i system gotowy | COM1 |
| P5 brak paniki i błędów krytycznych | COM1 do końca sesji |
| P6 ochrona pamięci i własność ramek | liczniki PMM, rejestry CPU, COM1 |
| P7 niezależny audyt pamięci | migawka po zamknięciu aplikacji, audyt po wyłączeniu QEMU |
| P8 zasoby hosta | strażnik zasobów |
| P9 okna i procesy, 15 kroków | stan odczytany z pamięci jądra i zrzuty ekranu |

Kroki P9: pulpit; otwarcie Ustawień i 7 kategorii; Tarcza otwarta z Ustawień i 4 karty; Notatnik; PZB: anulowana zmiana nic nie zmienia, ograniczenie „Odczyt plików” Notatnika odbiera prawo w jądrze i nie rusza innych domen, przywrócenie je oddaje; zamknięcie każdego okna zwalnia proces, domenę PZB i przestrzeń adresową; ponowne otwarcie i zamknięcie Ustawień; końcowa lista procesów równa początkowej.

Błąd dowolnego kroku oznacza ODRZUCONE. Krok niewykonany oznacza NIEKOMPLETNE.

## 4. Sprawdzone bez QEMU

- Scenariusz na symulowanym gościu: 7/7 przypadków, w tym 6 z wstrzykniętą wadą, którą musi wykryć.
- Połączenie adaptera i decyzja: 12/12.
- Procedura na atrapie: 17/17, w tym odrzucenie poprzedniej zgody, zmienionego skryptu i drugiego uruchomienia.
- Kontrola wstępna na właściwym kontrakcie: PASS.

Symulator potwierdza logikę skryptu, a nie zachowanie systemu.

Kontrakt wykonania: `efc5f098ff0e9dc57237de2dabef98cd8025485d36a338dc0dd2720fcd85be72`.

## 5. Wynik sesji

Jedno uruchomienie, zero ponowień, KVM aktywne. QEMU działało 95,3 s i zakończyło się zwykłym poleceniem. Zgoda została zużyta.

### 5.1 Kryteria (72 z 72 kontroli)

| Kryterium | Wynik | Pomiar |
|---|---|---|
| P1 tożsamość i KVM | PASS 8/8 | ISO niezmienione po sesji, brak linii diagnostycznych |
| P2 OVMF → BRB → jądro | PASS 8/8 | wszystkie etapy raz i w kolejności |
| P3 PMM, VMM, HHDM | PASS 3/3 | inicjalizacja w COM1; pokrycie HHDM potwierdza audyt (P7) |
| P4 pulpit i system gotowy | PASS 3/3 | gotowość po 13,4 s |
| P5 brak paniki i błędów krytycznych | PASS 16/16 | żadnego znacznika w 321 liniach COM1 |
| P6 ochrona pamięci i własność ramek | PASS 12/12 | liczniki zatrzymanych ramek i kwarantanna = 0; WP, NX, SMEP, SMAP włączone |
| P7 niezależny audyt pamięci | PASS 6/6 | 659 tablic, 0 naruszeń, 0 braków, IST 14/14 |
| P8 zasoby hosta | PASS 1/1 | szczyt 446 MiB z 3 GiB, wymiana 0, bez alarmów |
| P9 okna i procesy | PASS 15/15 | sekcja 5.2 |

### 5.2 Kroki P9

| # | Krok | Wynik | Co stwierdzono |
|---|---|---|---|
| 1 | Pulpit | PASS | 1280×720, procesy 0, 1, 2 |
| 2 | Otwarcie Ustawień | PASS | PID 3, okno aktywne |
| 3 | Kategorie Ustawień | PASS | 7 z 7 |
| 4 | Tarcza z Ustawień | PASS | PID 4, dane z jądra odświeżane |
| 5 | Karty Tarczy | PASS | 4 karty; „Szczegóły procesu” otwarte bez wybranego procesu, więc puste |
| 6 | Notatnik | PASS | PID 5, własna domena 5, bez ograniczeń |
| 7 | PZB: anulowanie | PASS | ograniczenia, prawa i rewizja bez zmian |
| 8 | PZB: ograniczenie | PASS | prawo odczytu plików odebrane (maska 523 → 522), inne domeny bez zmian |
| 9 | PZB: przywrócenie | PASS | prawo oddane (522 → 523), ograniczenia = 0 |
| 10 | Zamknięcie Tarczy | PASS | proces, wpis PZB i przestrzeń adresowa zwolnione |
| 11 | Zamknięcie Notatnika | PASS | jak wyżej |
| 12 | Zamknięcie Ustawień | PASS | jak wyżej; wolne ramki 457 982 |
| 13 | Ponowne otwarcie Ustawień | PASS | nowa generacja procesu i nowa domena |
| 14 | Ponowne zamknięcie Ustawień | PASS | wolne ramki znów 457 982, różnica 0 |
| 15 | Stan końcowy | PASS | procesy 0, 1, 2, jak na początku |

Przejrzano 18 zrzutów ekranu: okna i dane są czytelne i zgodne ze stanem jądra. Jedna usterka kosmetyczna: podpisy pól wyboru na karcie „Uprawnienia” są ucięte od dołu. Było tak już na zrzutach z 1 grudnia, przed scaleniem.

### 5.3 Rodzaj dowodu

- **Potwierdzone w działaniu:** rozruch, pulpit, Ustawienia i Tarcza w zakresie kroków P9, zmiana praw PZB w jądrze, zwalnianie procesów i pamięci w tych cyklach.
- **Potwierdzone offline:** stan tablic stron, W^X, własność ramek i stosy IST w jednej migawce po zamknięciu aplikacji; tożsamość artefaktów; testy hosta.
- **Nieprzetestowane:** sekcja 6.

### 5.4 Integralność po sesji

- Artefakty, narzędzia i procedura mają skróty z kontraktu. Wszystkie referencje git są bez zmian.
- Dowody integracji i pięć inwentarzy historycznych są zgodne. Główny weryfikator historii zwraca kod 1 wyłącznie przez `testy/test_virtio_pci.cpp`, zmieniony przez samo scalenie. Jego wynik jest identyczny jak przed sesją.

| Dowód | SHA-256 |
|---|---|
| `com1.log` | `5eda1ca6736c9c9fb51d7609293bd4fdafd20c41878450e102277008cad8e1c2` |
| `sesja.json` | `16e9cd1a2f5c7abd1b5dec96e7e482abbcc4c34b128b66b27efdb9abe03c3866` |
| `scenariusz.json` | `d9b34c47b84285ca322d21afb6ee6091a36172b051f694f978f974958f6c774d` |
| `audyt.json` | `81e4a8e0928dca3c09c05385be1ef032f5190e360de9cada5fceb5646a77b5d0` |
| `DECYZJA.json` | `b608bb4b74fcf5c7533aad6b02c7a0d6a17264b7a2983e950cb1a94c9bd68427` |

## 6. Ograniczenia

- Wynik dotyczy tylko tego ISO i tej konfiguracji maszyny. Nie jest certyfikacją wydania.
- Jeden przebieg i jedna migawka nie wykluczają błędów zależnych od czasu lub długiej pracy.
- Poza zakresem sesji: zapisywanie zmian w Ustawieniach, odmowa odczytu pliku na żądanie ograniczonej aplikacji, sieć z ograniczeniami PZB, instalacja na dysk, rozruch GRUB, sprzęt fizyczny.
- Testy hosta: 166/170 celów PASS, cztery z ograniczonym lub negatywnym wynikiem.
- Zgodność z BUR v1 niezweryfikowana.
- Pojemność instalatora: 128/128.
- Ścisły audyt metadanych wydania nierozwiązany.
- W11 PARTIAL, W-2 OPEN, ograniczenia X6 bez zmian, ZT-12 OPEN.
- Faza 6-S.5a CLOSED, Faza 6-S.5b NOT STARTED.

## 7. Decyzja właściciela

**DEVELOPMENT INTEGRATION ACCEPTED**, 2026-12-23.

- Właściciel akceptuje wynik sesji `int-walid-1` oraz integrację BRB, Bursztynowej Tarczy i Ustawień jako zweryfikowaną wersję rozwojową Bursztyn OS.
- Akceptacja obejmuje merge commit `6c7bd131eddacd478b0f18b82308d69c6845610e` i artefakty z sekcji 2, w zakresie przeprowadzonych testów (sekcja 5).
- Gałąź `integracja/ustawienia-tarcza-brb` jest podstawową gałęzią dalszego rozwoju. Gałęzie źródłowe i `main` pozostają bez zmian.
- Wszystkie ograniczenia z sekcji 6 pozostają w mocy. To nie jest certyfikacja wydania. ZT-12 pozostaje OPEN, a Faza 6-S.5b NOT STARTED.
- Usterki kosmetyczne odłożono: ucięte podpisy pól wyboru na karcie „Uprawnienia” oraz prawdopodobna literówka „Krszysztof” w `dane/programisci/programisci.txt`.
