# Pojemność planu instalatora Bursztyn OS

Stan: 2026-12-25, gałąź `integracja/ustawienia-tarcza-brb`, baza `5c77ccd`. **Status: ACCEPTED** — właściciel wykonał
pełną ręczną walidację w maszynie wirtualnej (próba `proba-20261225-170740`), wynik **9/9 PASS** (rozdział 13).
Zainstalowany system uruchomił się z dysku wirtualnego bez ISO. Wcześniejsza próba zatrzymała się przed startem jądra
przez wadę ISO próbnego (rozdział 12). **Na sprzęcie fizycznym instalacji nie sprawdzono.**

Zainstalowany system nadal startuje przez GRUB, więc to **nie jest** ukończona natywna instalacja BPR. Faza 6-S.5a
pozostaje CLOSED, faza 6-S.5b NOT STARTED, a ZT-12 OPEN.

**Czy cała obowiązkowa kontrola źródeł kończy się przed pierwszym niszczącym zapisem? Tak.** Dotyczy to wszystkich
plików systemowych, tapet i plików rozruchowych. Zastrzeżenie: program rozruchowy i jądro nie mają własnej sumy
kontrolnej, więc sprawdzana jest ich budowa, a nie każdy bajt (rozdział 9).

## 1. Przyczyna limitu

Limit 128 plików wynikał wyłącznie z dwóch tablic statycznych w `jadro/rdzen/kernel.cpp`:

| Tablica | Rozmiar | Rola |
|---|---|---|
| `planowane_pliki[128]` | ok. 168 B na plik | plan: ścieżka, źródło, rozmiar |
| `pliki_kontrolne[128]` | 144 B na plik | CRC-32 do weryfikacji |

Stałą podnoszono ręcznie (96 → 112 → 128). Plan produkcyjny ma dziś **dokładnie 128 plików systemowych**, więc
następny plik zatrzymałby instalację. Limitu nie ma w BSP2, pakietach BUR, API instalatora ani konfiguracji rozruchu.
Rzeczywista granica formatu to 1024 węzły BSP2 na partycję.

Przegląd ujawnił też trzy wady tej samej ścieżki:

1. Plan powstawał dopiero po zapisaniu GPT, ESP i BSP2 — błąd planu zostawiał dysk już sformatowany.
2. Każdy błąd planu był zgłaszany jako przekroczony limit.
3. Uszkodzony lub brakujący plik źródłowy bywał tylko odnotowany w logu i pominięty.

## 2. Poprzednia i nowa architektura

| | Poprzednio | Teraz |
|---|---|---|
| Pamięć planu | tablice statyczne, zawsze zajęte | sterta jądra, rośnie co 64 pliki, zwalniana po instalacji |
| Granica | 128 | 640, wyprowadzona z formatu BSP2 |
| Moment budowy | po formatowaniu | podgląd, przed potwierdzeniem i przed pierwszym zapisem |
| Treść źródeł | dopiero przy zapisie | w całości po potwierdzeniu, przed pierwszym zapisem |
| Dysk docelowy | odcisk przy potwierdzeniu | pełna tożsamość: podgląd, potwierdzenie, tuż przed pierwszym zapisem |
| Galeria | bez obliczeń | liczona w podglądzie; mieści się w całości albo jest pomijana z komunikatem |
| Kontrola | liczba i długość ścieżki | pełna (rozdział 5) |
| Błąd | „limit” | konkretna przyczyna i plik |

Nowy moduł `jadro/gui/plan_instalacji.h` zawiera kolekcję `Kolekcja<T>` i kontrolę `sprawdz_plan`. Przebieg:
`kernel_przygotuj_plan_instalacji` (podgląd) → potwierdzenie → `przygotuj_zapis` (źródła, tapety, pliki rozruchowe,
tożsamość dysku) → GPT, ESP, BSP2 → `kernel_instaluj_system_start/step` → `kernel_weryfikuj_system_*` →
`kernel_zwolnij_plan_instalacji`. Tożsamość dysku opisuje `jadro/gui/cel_instalacji.h`. Format pakietów, BSP2 i API są
bez zmian; w GUI doszły tylko teksty.

## 3. Uzasadnienie

Większa stała tylko przesunęłaby problem i powiększyła obraz jądra, którego limit jest stały. Zapis strumieniowy bez
planu uniemożliwiłby sprawdzenie całości przed formatowaniem. Rosnący plan na istniejącej stercie nie wymaga nowego
mechanizmu i zwalnia miejsce w obrazie jądra.

## 4. Limity

| Limit | Wartość | Powód |
|---|---|---|
| Pliki w planie | 640 | 1024 węzły − korzeń − katalogi − 128 tapet − 8 plików stanu − 128 dla użytkownika (`static_assert`) |
| Ścieżka / nazwa | 127 B / 55 B | pole planu / wpis katalogu BSP2 |
| Rezerwa miejsca | 256 bloków (1 MiB) | dane tworzone po instalacji |
| Sumy CRC segmentów | 2048 | jak dotąd; dalsze pliki sprawdza CRC całości |

Pakiet z więcej niż 640 plikami wymagałby powiększenia tablicy węzłów BSP2, czyli zmiany formatu.

Przegląd granicy 640 (węzły BSP2, najgorszy przypadek):

| Pozycja | Węzły |
|---|---|
| Korzeń i katalogi systemowe | 1 + 73 |
| Tapety (największy dozwolony pakiet) | 128 |
| Pliki stanu: konfiguracja i wykaz tapet, dwie kopie stanu rozruchu, zapas | 8 |
| Rezerwa użytkownika | 128 |
| Pliki planu | 640 |
| **Razem** | **978 z 1024** |

Galeria nie wchodzi do tej sumy, bo jest opcjonalna: dostaje tylko węzły i bloki, które zostają obok części
obowiązkowej i rezerwy użytkownika. Rzeczywista liczba węzłów partycji jest sprawdzana osobno, więc mały dysk
odrzuca plan także poniżej 640 plików. Granica i tablica węzłów pozostają bez zmian.

## 5. Kontrola planu przed zapisem

Odrzucane są: plan pusty, ponad 640 plików, brakujące lub uszkodzone nagłówki źródeł, dane na stosie, wpis bez danych
lub za duży dla BSP2, ścieżka względna, z `..`, `.`, `//`, `\`, znakiem sterującym, błędnym UTF-8 lub za długa, ścieżki
`/sloty` (drugie nazwy `/system` i `/programy`), duplikaty, konflikt plik–katalog, brak katalogu nadrzędnego,
przepełnienie sum, za mało bloków lub węzłów, brak pamięci. Miejsce liczone jest z blokami pośrednimi, katalogami
i tapetami. Planowanie niczego nie zapisuje ani nie usuwa, także w działającym systemie live.

### Treść źródeł (po potwierdzeniu, przed GPT)

Filtr zapisu na dysk jest w tym czasie zamknięty. Kontrola idzie porcjami do 64 KiB, więc nie blokuje systemu.

| Źródło | Kontrola |
|---|---|
| Programy skompresowane | pełne rozpakowanie istniejącym `BlobZ`, dokładny rozmiar, Adler-32 i CRC-32 |
| Pliki nieskompresowane | CRC-32 całości; zapis musi potem odtworzyć te same bajty |
| Ustawienia (osobny moduł) | dodatkowo SHA-256 znane jądru |
| Tapety | budowa pakietu, ścieżki i CRC-32 każdego pliku |
| Program rozruchowy i jądro | budowa PE i ELF, zakresy sekcji, zmieszczenie się na ESP |

Rozpakowanie używa jednego bufora wielkości największego programu, przydzielonego już w podglądzie. Tego samego
bufora używa później zapis, więc po sformatowaniu dysku plan nie prosi o pamięć.

### Dysk docelowy

Podgląd zapamiętuje urządzenie, typ, model, numer seryjny, liczbę i rozmiar sektorów, możliwość zapisu, układ partycji
i odcisk pierwszych oraz ostatnich 34 sektorów. Całość jest porównywana trzy razy: przy potwierdzeniu, po kontroli
źródeł i w tym samym kroku, w którym zmienia się pierwszy sektor. Różnica przerywa instalację z podaniem powodu.

### Galeria zdjęć

Instalator nie ma osobnego wyboru galerii: jest ona wybrana, gdy ISO zawiera `zdjecia.pak`. Podgląd liczy jej bloki
i węzły. Jeśli mieści się w całości, pokazuje liczbę zdjęć i rozmiar. Jeśli nie, podaje powód z liczbami i instaluje
system bez galerii. Uszkodzone zdjęcie jest pomijane, a wynik jest podany na końcu instalacji.

## 6. Pamięć i rozmiary

| | Przed (`5c77ccd`) | Po |
|---|---|---|
| Koniec obrazu jądra | `0xdb1000` | `0xdaa000` |
| Margines do `0xe00000` | 323 584 B | 352 256 B (+28 672 B) |
| Publiczne jądro w ISO | — | 9 871 424 B |
| Plan produkcyjny (128 plików) | ok. 48 KiB na stałe | 41 528 B na stercie, tylko podczas instalacji |
| Plan 640 plików (test) | niemożliwy | 202 744 B z 16 MiB sterty |
| Bufor rozpakowania | przydzielany w trakcie zapisu | 712 464 B, przydzielony w podglądzie |
| Razem na stercie, plan produkcyjny (obliczone) | — | 753 992 B |

Ramki stosu: `kernel_przygotuj_plan_instalacji` 704 B, `kernel_sprawdz_zrodla_step` 112 B, `tapety_sprawdz_start` 400 B,
`instalator_obsluz` 160 B, `perform` 1408 B. Największa ramka w audycie to 5536 B (Menedżer zadań, bez związku z tą
zmianą) przy limicie 6144 B. Limity obrazu, stosu, tablic stron i mechanizmy ochrony pamięci są bez zmian.

## 7. Obsługa błędów

| Sytuacja | Skutek |
|---|---|
| Błąd planu, pamięci, miejsca, węzłów, uszkodzony program lub plik | „Plan instalacji odrzucony, dysk bez zmian: …” |
| Uszkodzone tapety albo pliki rozruchowe | instalacja przerwana, „dysk bez zmian” |
| Inny dysk albo inna geometria niż potwierdzona | „Dysk docelowy nie jest już tym, który potwierdzono: …” |
| Galeria nie mieści się lub jest uszkodzona | komunikat z powodem, system instalowany bez niej |
| Błąd katalogu, zapisu, FLUSH, pełny dysk | instalacja zatrzymana z nazwą pliku, bez znacznika ukończenia |
| Niepełna lub uszkodzona zawartość | VERIFY zgłasza plik; liczba sum CRC musi równać się liczbie plików planu |
| Anulowanie lub zamknięcie procesu | dalsze zapisy zatrzymane, pamięć planu zwolniona |

Instalator **nie jest transakcyjny**: po rozpoczęciu zapisu błąd zostawia dysk nieukończony, bez wycofania zmian.

## 8. Testy

Testy w tym rozdziale to testy hosta; próbę w maszynie wirtualnej opisuje rozdział 13. Atrapa `qemu-system-*` w PATH pilnowała, żeby żaden nie uruchomił QEMU; nie została
wywołana ani razu.

**Pełne, z produkcyjnym kodem i sanitizerami (ASan, UBSan, wycieki):**

- `make test-instalator-pojemnosc`: 128 930 sprawdzeń, PASS. Odrzucone 0 i 641 plików; 1, 127, 128, 129, 256, 512
  i 640 zapisane i zgodne po ponownym montażu; manifest produkcyjny (128 plików, 19 597 280 B) także z 20 plikami
  dodatkowymi; błąd każdego przydziału pamięci, zapisu, katalogu i FLUSH.
- `make test-instalator-przebieg`: 7 części, PASS. Prawdziwa maszyna stanów `instalator.cpp`, filtr `blokowy.cpp`,
  `tapety.cpp` i `psf.cpp` na jednorazowym pliku. Atrapami są sprzęt, planista i suma SHA-256 Ustawień.
  - 20 scenariuszy błędnych źródeł, braku miejsca, liczby plików i braku pamięci: zero zapisów na dysk;
  - 8 rodzajów zmiany dysku w 3 momentach (24 przypadki): zero zapisów na dysk;
  - galeria: produkcyjna, 256 zdjęć, za duża, ponad limit węzłów, uszkodzone zdjęcie i uszkodzona tabela;
  - narzędzie próby: brakujący plik i zmieniony bajt wykryte, 7 niedozwolonych poleceń QEMU odrzuconych.
- Celowe usterki w kodzie: 14 z 14 wykrytych (limit 128, wycieki, pominięty plik, brak kontroli sumy, tożsamości dysku
  w każdym z trzech momentów, tapet, galerii i filtra zapisu). Usterka w CRC tapet początkowo przeszła niezauważona;
  test uzupełniono o uszkodzony środek zdjęcia, kod był poprawny.
- `test_dzwieku_repair.py`: PASS (176 s; wcześniej przekraczał limit czasu przy równoległym uruchamianiu).
- PASS na tych samych źródłach w poprzedniej sesji, bez powtarzania: postęp instalatora, PSF (rozruch, przenoszenie), PZB, `BlobZ`, pakiet galerii, VMM
  (zakres, synchronizacja), ochrona stosu, stos powłoki, BSF, zasoby BSF, dane twórców, tożsamość obrazu, źródła planu,
  log postępu, analiza stosu, manifest i rozmiar tapet, workflow BRB, granica 6-S.5a.
- Audyt ramek stosu na plikach `.su` z budowy ISO: PASS.

**Z tymczasowymi nagłówkami zastępczymi OpenSSL** (brak pakietu deweloperskiego; biblioteka systemowa jest prawdziwa,
nagłówki były poza repozytorium): `test-instalacja-host` PASS, `test-muzyka-pak-host` PASS. To nie jest pełny wynik.

**Niepowodzenia obecne już w bazie, nietknięte:** `test_tapety_nazwy.py` (2 ≠ 1), `test_tapety_regression.py`
(40 z 41, rozmiar `tapety.bin`).

**Bez wyniku:** `test-stos-wlasnosc-host` (brak nagłówków FreeType), `test_installed_png_verification.py` i pozostałe
testy uruchamiające QEMU (brak zgody).

Poprzednia sesja została przerwana, prawdopodobnie przez pamięć: testy uruchamiały do 7 kompilacji i 7 procesów
z sanitizerami naraz. Teraz działają po kolei, z tym samym zakresem i sanitizerami; największy proces zajmuje 638 MiB.

### Nieuprawnione uruchomienie QEMU (2026-12-25, 10:02)

`testy/test_installed_png_verification.py` sam uruchamia QEMU. Został włączony do zbierania wyników bazowych bez
sprawdzenia tego i bez zgody właściciela.

- **Przyczyna zatrzymania jądra: znana.** Konsola: `kod=29 typ_mapy=4 adres=0x800000`, „obraz jadra lezy na pamieci
  ACPI NVS”, potem `[KERNEL-PANIC] … (PMM)`. Firmware OVMF z włączonym S3 rezerwuje ten obszar, a GRUB ładuje tam
  jądro. Jądro celowo odmawia wtedy startu. To znany błąd `OBRAZ_NA_ACPI_NVS` (`faza-6-r-analiza-rozruchu-zainstalowanego.md`).
- **Jądro: niezmienione.** Obraz pochodził z `isodir` z 18 grudnia (SHA-256 `e6f00d15…91de1a`); pierwszy nowy plik tej
  zmiany powstał o 10:08.
- **Skutki:** instalacja się nie zaczęła, użyte były tylko nowe pliki w `/tmp`. Drugi przebieg (10:24) przerwał się
  przed startem QEMU.
- **Dowód:** surowy log przepadł wraz z katalogiem tymczasowym; jego treść zachował zapis sesji.

## 9. Ograniczenia

- Brak próby na sprzęcie fizycznym. Próba w maszynie wirtualnej objęła jeden układ: dysk VirtIO 4 GiB, 2048 MiB RAM,
  140 plików i start z dysku przy wyłączonym S3. Plany do 640 plików sprawdzono tylko testami hosta.
- Program rozruchowy i jądro nie mają sumy kontrolnej dostępnej dla instalatora. Ucięcie i uszkodzone nagłówki są
  wykrywane, pojedynczy zmieniony bajt w środku — nie.
- Dyski VirtIO nie podają numeru seryjnego. Dwa puste dyski o tym samym rozmiarze i modelu odróżnia tylko urządzenie,
  do którego są podłączone.
- Uszkodzone Ustawienia są zgłaszane tekstem „niezgodna zawartość (CRC-32)”, choć decyduje SHA-256.
- Instalator nie wycofuje zmian: błąd po pierwszym zapisie zostawia dysk nieukończony.
- Uszkodzone zdjęcie galerii wychodzi na jaw dopiero przy kopiowaniu; jest pomijane i nie zatrzymuje instalacji.
- BPR czyta `BRB.CFG` tylko do 4096 B, choć specyfikacja i parser dopuszczają 16 KiB, a komunikat mówi wtedy
  o jądrze i 64 MiB (rozdział 12). Kod BPR pozostał bez zmian; poprawka wymaga osobnej zgody.
  **Aktualizacja (2026-12-25):** usunięte w osobnym zadaniu, zob. `bpr-config-limit-unification.md`.
- Zainstalowany system nadal startuje przez GRUB. Na OVMF z włączonym S3 jądro odmawia startu
  (`OBRAZ_NA_ACPI_NVS`) — stan sprzed tej zmiany. Natywna instalacja BPR to osobne zadanie.

## 10. Zmienione pliki

- **Po nieudanej próbie:** `narzedzia/brb/proba_instalatora.py`, `narzedzia/brb/waliduj_iso_brb.py`,
  `narzedzia/brb/generuj_brb_cfg6.py`, nowe `narzedzia/brb/sprawdz_rozruch_brb.cpp` i `testy/test_rozruch_iso_proby.py`.
- **Nowe:** `jadro/gui/plan_instalacji.h`, `jadro/gui/cel_instalacji.h`, `narzedzia/brb/proba_instalatora.py`,
  `narzedzia/brb/odczyt_obrazu_bsp.cpp`, `testy/test_instalator_pojemnosc.{py,cpp}`,
  `testy/test_instalator_przebieg.{py,cpp}`, `testy/sha256_host.inc`, ten dokument.
- **Zmienione:** `jadro/rdzen/kernel.cpp`, `jadro/gui/instalacja_plikow.h`, `jadro/gui/instalator.{cpp,h}`,
  `jadro/gui/tapety.{cpp,h}`, `programy/instalator/instalator.cpp`, `bsf/bootstrap.inc`, `Makefile`,
  `testy/test_instalacja_host.cpp`, `testy/test_dzwieku_loader.cpp`, `testy/test_dzwieku_repair.py`,
  `docs/instalator-weryfikacja.md`.

## 11. Ręczna walidacja

| Plik | SHA-256 |
|---|---|
| `BursztynOS-BRB-Live-DEV.iso` (42 852 352 B, bez muzyki) | `9d45c3b4a70fe1096de14e3fdc877559c4cf2d853c1cea2298f6064ce4391f8c` |
| `proba-20261225-170740/BursztynOS-TEST-INSTALATORA.iso` (43 155 456 B) | `db5fd6c517afbbd0ee2fa79e1436042742043d2f08ec9023bce0fc24f628f7de` |
| Jądro w obu ISO | `7beae7c188cb249f0c5f84703c8bdeec5a8af3695096ae4d6b387ba394086f94` |

Próba leży w `.brb-build/instalator-pojemnosc/proba-20261225-170740/`. Plan odtworzony z zawartości tego ISO ma
140 plików systemowych: 128 produkcyjnych i 12 `PLAN_TEST_nn.TXT`. Próby `proba-20261225-102807`
i `proba-20261225-123501` są wadliwe i zostają wyłącznie jako dowód; narzędzie odmawia wypisania ich poleceń.

Cel to nowy, pusty plik 4 GiB. Zapisywalne są tylko ten plik i prywatne zmienne UEFI danego etapu; ISO i firmware są
tylko do odczytu, a w etapie Live dysku nie ma wcale. Narzędzie odmawia wypisania poleceń, gdy pojawi się inny plik,
urządzenie hosta lub dowiązanie, gdy suma ISO się nie zgadza albo gdy BPR nie odczytałby z niego jądra i modułów.

1. Wypisać dwa pierwsze polecenia (samo niczego nie uruchamia):
   `python3 narzedzia/brb/proba_instalatora.py polecenia proba-20261225-170740`
2. **Live:** uruchomić pierwsze polecenie, w menu BPR wybrać „Uruchom Bursztyn OS”, poczekać na pulpit, zamknąć okno.
   Jeśli zamiast menu pojawi się „ROZRUCH PRZERWANY”, przerwać próbę.
3. **Instalacja:** uruchomić drugie, w menu wybrać „Instalator Bursztyn OS”, wskazać jedyny dysk 4 GiB i potwierdzić.
   Poczekać na „Gotowe — instalacja zweryfikowana” i zamknąć okno.
4. **Start z dysku:** ponowić polecenie z punktu 1. Trzecie polecenie pojawi się tylko po ukończonej instalacji.
   Uruchomić je (bez ISO), poczekać na pulpit, zamknąć okno. S3 jest wyłączone tylko w tej konfiguracji testowej.
5. Sprawdzić wynik: `python3 narzedzia/brb/proba_instalatora.py sprawdz proba-20261225-170740`

Oczekiwane dziewięć razy TAK: start Live, co najmniej 140 plików, kontrola przed zapisem, zgodna liczba zweryfikowanych
plików, zakończona instalacja, obecność i treść wszystkich `PLAN_TEST`, start z dysku bez ISO, brak awarii jądra.

Komunikat „failed to load … UEFI Misc Device” przy instalacji jest normalny: firmware próbuje najpierw pustego dysku.
Host musi mieć co najmniej 3840 MiB wolnej pamięci. Nowa próba od zera: `… proba_instalatora.py przygotuj`.

## 12. Nieudana próba 20261225-123501

**Przyczyna:** `BRB.CFG` w ISO próbnym miał 4293 B, a BPR czyta ten plik tylko do 4096 B. 12 plików testowych
wpisano do obu pozycji menu (Live i instalator), co dodało 24 wiersze. Konfiguracja głównego ISO ma 2870 B.

Kolejne skutki, zgodne z logami trzech etapów:

1. `wczytaj_konfiguracje` (`rozruch/brb/uefi/program.cpp`) odrzuca plik za duży: BRB-E210. Opis błędu jest wspólny
   z odczytem jądra, stąd mylące „plik jadra przekracza limit 64 MiB”. Jądro ma 9 871 424 B i mieści się w limicie.
2. BPR przechodzi na konfigurację wbudowaną, która szuka jądra na małej partycji EFI. W tym układzie ISO jądro leży
   w ISO 9660, więc pojawia się BRB-E204 „brak pliku jadra” i nie ma menu.
3. Etapy Live i instalacja doszły tylko do BPR. Jądro i instalator nie wystartowały, a dysk testowy pozostał pusty
   (zero zajętych bloków).
4. „No bootable option or device was found” to następstwo: trzeci etap startował z pustego dysku. To nie osobna usterka.

El Torito, partycja EFI, katalogi, program EFI, jądro, moduły i 12 plików testowych były poprawne. Sumy obu ISO
zgadzały się z raportem.

**Dlaczego walidacja dała PASS:** sprawdzała budowę ISO, sumy i istnienie plików z `BRB.CFG`, ale nie rozmiar samego
`BRB.CFG`. Generator miał próg 16 KiB, zgodny ze specyfikacją, a nie z rzeczywistym odczytem BPR.

**Poprawki, wyłącznie w narzędziach:**

- pliki testowe są tylko we wpisie instalatora: `BRB.CFG` ma 3590 B, instalator 31 z 32 dozwolonych modułów;
- walidator i generator biorą limit wprost ze źródeł BPR; walidator sprawdza też liczbę i rozmiary modułów oraz jądro ELF;
- `sprawdz_rozruch_brb.cpp` czyta z ISO konfigurację, jądro i wszystkie moduły prawdziwym kodem BPR, bez QEMU;
- menu próby jest takie jak w głównym ISO (`interfejs = auto`), wcześniej było tekstowe;
- trzecie polecenie próby pojawia się dopiero po ukończonej instalacji.

`python3 testy/test_rozruch_iso_proby.py <katalog próby> <katalog wadliwej próby>` odrzuca rzeczywiste wadliwe ISO
i pięć innych uszkodzeń, a przyjmuje poprawione.

## 13. Wynik ręcznej walidacji: 9/9 PASS

Próba `proba-20261225-170740`, 2026-12-25, uruchamiana przez właściciela. ISO próbne `db5fd6c5…24f628f7de`, jądro
`7beae7c1…394086f94` (pełne sumy w rozdziale 11). Wynik polecenia `sprawdz`, odczytany ponownie przed commitem:

| Sprawdzenie | Wynik |
|---|---|
| BPR uruchomił system Live do pulpitu | TAK |
| Plan ma co najmniej 140 plików systemowych | TAK |
| Źródła i dysk docelowy sprawdzone przed pierwszym zapisem | TAK |
| Zweryfikowano dokładnie tyle plików, ile było w planie | TAK |
| Instalacja zakończona i zweryfikowana | TAK |
| Na dysku są wszystkie pliki `PLAN_TEST` | TAK (12 z 12) |
| Treść plików `PLAN_TEST` jest zgodna | TAK (12 z 12) |
| Start z dysku do pulpitu bez ISO | TAK |
| Brak awarii jądra i błędu krytycznego instalacji | TAK |

```
[INSTALL] PLAN OK: files=140/640 bytes=19933751 blocks=8093 inodes=250 heap=766524
[INSTALL] VERIFY files OK: files=140 bytes=19933751 segments=411 max_read_us=1673
```

Dwa wcześniejsze niepełne wyniki `sprawdz` tej samej próby wynikały z tego, że trzecie polecenie (start z dysku) nie było
jeszcze uruchomione. Nie była to awaria systemu. Wadliwe próby `proba-20261225-102807` i `proba-20261225-123501` oraz ich
logi pozostają zachowane lokalnie. Obrazy, dyski i logi nie należą do repozytorium.
