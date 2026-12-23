# BRB — Faza 4B: informacje rozruchowe, mapa pamięci, GOP, ACPI, moduły i kontrakt natywny

Stan: **W TRAKCIE (2026-11-28)**. Gałąź `feature/bootloader`, baza `66b7eef` (R2 zaakceptowana).
Faza 4B jest **diagnostyczna**: BRB przygotowuje i niezależnie weryfikuje kompletny pakiet przekazania
(informacje w formacie zgodnym z MB2, kontrakt `KontraktV1`, tablice przejścia), po czym zwalnia wszystkie zasoby
i wraca do firmware. Nie ma `ExitBootServices`, skoku do `wejscie_jadra64`, aktywacji tablic, GDT/IDT/TSS ani
zmian CR0/CR3/CR4/EFER. **Bursztyn OS nie jest uruchamiany przez BRB w 4B.** Mapa pamięci jest zawsze
**migawką** — mapa ostateczna powstaje dopiero w 4C.

Powiązane: `r2-elastyczne-ladowanie.md`, `r1b-wejscie-64bit.md`, `r1a-rozdzielenie-adresow.md`,
`architektura-uefi.md` §7 (GOP).

---

## 1. Stan wyjściowy (część 2)

| Element | Wartość |
|---|---|
| Commit | `66b7eef` (R2), drzewo czyste przed 4B |
| BRB R2 (`.brb-build/uefi/brb-x64.efi`) | SHA-256 `f8c8728b4fc5f1f79f50dd0811898faae000be27c4a33e192411adae57001650`, 70144 B |
| Jądro okrojone R1B | SHA-256 `72ddb7821ecdda7961be2059b1b24701e0e8b4f188f10f30ca525aff3cb1f837`, 9358640 B |
| Metadane wejścia | `BRBJADRO` @ plik 0x1050, `wejscie64` 0x11960A, baza VA 0x100000, wyrównanie 4 KiB |
| Wolne miejsce | 810 MB (szacowany szczyt 4B: < 150 MB) |

## 2. Audyt rzeczywistych konsumentów informacji rozruchu (część 5)

Ścieżka natywna: `wejscie_jadra64` → `PrzyjmijKontraktNatywny` (pmm.cpp) → `start_jadra(kontrakt->informacje_adres)`
(kernel.cpp:2926). Od tego miejsca **wszyscy konsumenci czytają MBI** (adres z kontraktu) przez PA-jako-wskaźnik.

| Konsument | Plik | Tag / pole | Interpretacja adresu | Reguły walidacji konsumenta | Własność / życie | Pierwszy rozruch natywny |
|---|---|---|---|---|---|---|
| PMM (natywny) | `jadro/mm/pmm.cpp` `InicjalizujPMMZKontraktem` | kontrakt: `mapa_*` → tag 6 w MBI | PA, tożsamość < 4 GiB przed VMM | `waliduj` (kontrakt_pamieci.h); tag 6: `entry_size` ≥ 24, payload podzielny; wyłącznie typ 1 = RAM; ≤ 128 zakresów typu 1 (`MAKS_ZAKRESOW_HHDM`); OBRAZ/TABLICE/ODZYSKIWALNY w całości na typie 1 (`klasyfikuj_wobec_mapy_mb2`) | MBI: trwale | **wymagany** |
| PMM — rezerwacje | pmm.cpp etap 5 | zakresy kontraktu | PA | MODUL → `zarezerwuj_zakres_modulu`; FRAMEBUFFER → stała + bez HHDM; inne → stała | wg `czas_zycia` | **wymagany** |
| Kontrakt natywny | `kontrakt_pamieci.h` `przyjmij_kontrakt_natywny` | RSI | PA ≠ 0, %8, +2408 ≤ 4 GiB | kontrakt w zakresie INFORMACJE/ODZYSKIWALNY; `cr3_rozruchu` = aktywny CR3; podkład zmierzony przez aktywne tablice (ramki tylko z zakresów kontraktu); zasoby tożsamościowe nie w cieniu okna VA | ODZYSKIWALNY do przełączenia CR3 | **wymagany** |
| Tożsamość po VMM | pmm.cpp `PmmZasobyRozruchuTozsamosciowe` | MBI, MODUL | PA < 4 GiB | `tozsamosc_bezpieczna` (plan bazowy) | — | **wymagany** |
| Grafika | `sterowniki/grafika/grafika.cpp:3545` | tag 8 (≥ 38 B, typ 1 RGB, pola 16/8, 8/8, 0/8), tagi 11/12 | `adres_fizyczny` u64 | brak LFB → zatrzymanie (`BLAD KRYTYCZNY: Brak LFB`); BPP musi = 32; obecność 11/12 → sterownik GOP (inaczej VBE) | FB: trwale, bez HHDM | **wymagany** |
| Instalator / tryb | `jadro/gui/instalator.cpp:336` | tag 12 lub 20 → `uefi`; tag 1: `bursztyn.install=1`, `bursztyn.installed=1`; tag 3: `installer.efi`, `installer.kernel` | u32 moduły | rozmiar MBI ≤ 1 MiB | — | tag 12 zalecany (tryb Live); moduły instalatora — **późniejsza faza** |
| ACPI | `sterowniki/platforma/acpi.cpp:253` | tag 15 (preferowany), 14 | kopia w tagu; RSDT/XSDT = PA firmware | podpis, rewizja ≥ 2, `dlugosc` ≤ 4096, **suma po `dlugosc` bajtów kopii w tagu**, XSDT ≠ 0 | tablice ACPI: firmware | **wymagany** (HPET) |
| Linia poleceń | `kernel.cpp:995–1120`, `aktualizacja.cpp:490`, `instalator.cpp` | tag 1 | — | NUL w obrębie tagu | — | wymagany (domyślny: `bursztyn.refresh=60 bursztyn.video=1280x720`) |
| Tapety | `jadro/gui/tapety.cpp:90` | tag 3, nagłówek `BTPK1`, ≥ 32 B, koniec ≤ 4 GiB | u32 PA-jako-wskaźnik | brak → komunikat, tło jednolite | MODUL: `OdblokujZakres` po imporcie | opcjonalny dla jądra; **wymagany przez politykę BRB** (wpis domyślny) |
| test8k / bsf-settings | `kernel.cpp:1125`, `kernel.cpp:1475` | tag 3 | u32 | etykieta `tekst_rowny`/`tekst_zawiera` | MODUL | opcjonalne |
| Czcionki systemowe | BSF z systemu plików nośnika (`package_bsf.py`) | — (nie moduły) | — | — | — | poza MBI (nośnik Live — 4C) |
| Źródło rozruchu | `virtio_blk.cpp` (ISO9660) | — | — | — | — | poza MBI — dotyczy 4C/5 |
| Baza ładowania | `kontrakt_pamieci.h:678` (adapter MB2) | tag 21 (u32) | PA | musi = zmierzony PA obrazu | — | informacyjny (adapter MB2 nie działa na ścieżce natywnej) |

Wnioski:
1. Jądro **nie dereferencjonuje** wskaźnika tablicy systemowej EFI — używa wyłącznie obecności tagu 12. BRB
   publikuje tag 12 z prawdziwym PA tablicy systemowej tylko wtedy, gdy leży ona w pamięci runtime (po EBS
   tablica systemowa pozostaje ważna, pola usług rozruchowych są zerowane — UEFI 2.10 §7.4.6). Tag 20 („usługi
   rozruchowe niezakończone”) **nie jest** publikowany — przekazanie jest planowane po EBS.
2. Mapa pamięci dla jądra musi być tagiem 6 wewnątrz MBI (format EFI w kontrakcie = `MAPA_NIEOBSLUGIWANA`).
3. Wszystkie zasoby czytane tożsamościowo (MBI, moduły) muszą leżeć < 4 GiB i **poza** fizycznym zakresem
   `[0x100000, 0x100000 + rozmiar obrazu)` (cień okna VA).
4. Żaden moduł nie jest wymagany przez jądro; BRB odwzorowuje domyślny wpis produkcyjny (`tapety.pak`).
5. Tag 4 (basic meminfo) i tag 17 (mapa EFI) nie mają konsumentów — pominięte.

## 3. Normalizacja mapy pamięci (część 6) — `wspolne/mapa_normalizowana.*`

Deskryptory firmware (surowe bajty, oryginalny krok i wersja) **nie są modyfikowane**. Walidacja wejścia:
istniejące `waliduj_mape` (wersja = 1, krok 40–512 i %8, rozmiar podzielny przez krok, wyrównanie 4 KiB, zero
stron, przepełnienie, nakładanie). Normalizacja (deterministyczna, ograniczona pojemnością bufora):

1. deskryptor → zakres z klasą (`klasyfikuj_typ` + **atrybut `EFI_MEMORY_RUNTIME`**: RAM z tym atrybutem = runtime),
   koniec ≤ 2^52 (adresy > 4 GiB bez obcinania),
2. sortowanie przez wstawianie po adresie, kontrola nakładania (obrona w głąb),
3. scalanie **tylko** sąsiadów o tej samej klasie, typie EFI i atrybutach; luki liczone i nigdy nie publikowane.

| Klasa (typ EFI) | Przed EBS | Po udanym EBS (tag 6) | Uwagi |
|---|---|---|---|
| Dostępna (7 Conventional) | wolna | 1 RAM | |
| OdzyskiwalnaPoEbs (3, 4 BootServices*) | **zajęta przez firmware** | 1 RAM | odzyskiwana dopiero po udanym EBS (4C) |
| Ładowarka (1, 2 Loader*) | BRB/inne aplikacje | 1 RAM | **własność** zasobów przejmowanych przez jądro opisuje kontrakt (PMM je rezerwuje) |
| UsługiRuntime (5, 6, 13; RAM z `EFI_MEMORY_RUNTIME`) | firmware | 2 | nigdy nie odzyskiwana |
| AcpiOdzyskiwalna (9) | firmware | 3 | tabele ACPI — nieprzenoszone |
| AcpiNvs (10) | firmware | 4 | **nigdy** nie odzyskiwana ani zapisywana |
| Zarezerwowana (0), MMIO (11, 12), Trwała (14), Niezaakceptowana (15), nieznana | — | 2 | nieznany typ ≠ RAM |
| Uszkodzona (8) | — | 5 | |

Tag 6 scala sąsiednie wpisy o tym samym typie MB2 (np. BS + Conventional + Loader → jeden wpis typu 1) —
wyłącznie przy rzeczywistej przyległości; własność nie jest kodowana typem, więc scalanie jej nie gubi.

**Limit PMM (zweryfikowany w `pmm.cpp`):** tablica `zakresy_hhdm` ma `MAKS_ZAKRESOW_HHDM = 128` miejsc. Każdy wpis
typu 1 zaczynający się poniżej 4 GiB (`MAKS_ADRES_FIZYCZNY_PMM`) zajmuje jedno miejsce (`dodaj_dostepny_zakres`),
wpisy ≥ 4 GiB są przez PMM pomijane, a **jedno miejsce zawsze zajmuje podkład obrazu** (`dodaj_zakres_direct_map`).
Wyłączenia HHDM (framebuffer, LAPIC, IOAPIC) mają osobną tablicę i nie dzielą zakresów. Efektywny limit:
**127 wpisów typu 1 < 4 GiB**. BRB liczy dokładnie te wpisy i przy przekroczeniu zwraca `ZaDuzoZakresowRam`
(BRB-E807/E811) — mapa nie jest obcinana ani łączona niezgodnie. Test hosta z produkcyjnym PMM: 127 → PMM OK;
128 (wymuszone z pominięciem kontroli BRB) → PMM odmawia (`ZAKRES_NIEPOPRAWNY` przy rejestracji obrazu).
Limit jądra nie został zmieniony.
**W Fazie 4B każda mapa jest MIGAWKĄ** (log: „MIGAWKA, nie mapa ostateczna EBS”).

## 4. Własność i rezerwacje (część 7)

Rejestr R2 (`wspolne/rejestr_zasobow.*`, 32 wpisy) z osobnym polem **dostępu wirtualnego** (`MapowanieZasobu`):

| Zasób | Typ EFI / pochodzenie | Własność | Dostęp w tablicach przejścia | W kontrakcie (rodzaj, życie) |
|---|---|---|---|---|
| podkład jądra | LoaderData (R2) | BRB → jądro | okno VA (W^X z segmentów) | OBRAZ_JADRA, trwale |
| pula tablic (64 ramki) | LoaderData (R2) | BRB → jądro | tożsamość R+NX | TABLICE_STRON_ROZRUCHU, do przełączenia CR3 |
| stos przejścia (4 str.) | LoaderData (R2) | BRB → jądro | tożsamość RW+NX | ODZYSKIWALNY, do CR3 |
| kod przejścia (1 str.) | **LoaderCode** (R2) | BRB → jądro | tożsamość R+X | ODZYSKIWALNY, do CR3 |
| MBI (16 str. = 64 KiB) | LoaderData (R2) | BRB → jądro | tożsamość R+NX (cała pojemność) | INFORMACJE_ROZRUCHU, trwale, tożsamość |
| kontrakt (1 str.) | LoaderData | BRB → jądro | tożsamość R+NX | ODZYSKIWALNY, do CR3 |
| GDT + TSS (1 str.) | LoaderData | BRB → jądro (4C) | tożsamość RW+NX | ODZYSKIWALNY, do CR3 |
| IDT (1 str.) | LoaderData | BRB → jądro (4C) | tożsamość R+NX | ODZYSKIWALNY, do CR3 |
| stosy IST (6 str.) | LoaderData | BRB → jądro (4C) | strony 1, 3, 5 RW+NX; **0, 2, 4 niemapowane (strażnicy)** | ODZYSKIWALNY, do CR3 |
| moduły | LoaderData < 4 GiB | BRB → jądro | tożsamość R+NX | MODUL, do zwolnienia przez konsumenta |
| bufor mapy firmware | LoaderData | tylko BRB | niemapowany | — (po EBS wolny RAM) |
| obszar roboczy (mapa znormalizowana, enumeracja GOP) | LoaderData | tylko BRB | niemapowany | — |
| framebuffer | **zewnętrzny** (GOP) | firmware/urządzenie | po VMM | FRAMEBUFFER, trwale, bez HHDM |
| tabele ACPI | **zewnętrzne** | firmware | po VMM | — (adresy w kopii RSDP) |

**Pojemność rejestru (32 wpisy):** chronione obraz BRB i bufor źródła (2) + podkład, pula tablic (jeden zakres
64 ramek — ramki nie są rejestrowane osobno), stos, kod, MBI (5) + kontrakt, GDT/TSS (wspólna strona), IDT, blok IST,
bufor mapy firmware, obszar roboczy (6) + moduły (≤ 8, `MODULY_MAKS`) + framebuffer (1) + strażnik wariantu testowego
R2 (1) = **maksymalnie 23**. Bufory migawek R2 (`pobierz_migawke_mapy`) są przydzielane i zwalniane lokalnie, bez
rejestru. Zapas 9 wpisów; bez zmiany pojemności. Pełny rejestr → przydział natychmiast zwalniany (`FreePages`),
błąd `Rejestr`, brak śladu (test hosta: 32 wpisy + `przydziel_zasob` → `EFI_ABORTED`, 0 przydziałów żywych).

Framebuffer i tabele ACPI nie są nigdy zwalniane `FreePages` (wpisy chronione). Każdy własny zasób musi w migawce
leżeć **w całości na deskryptorze EfiLoader\*** i nie dotykać NVS — inaczej `BRB-E808`. PMM jądra (test hosta,
produkcyjny `pmm.cpp`): podkład, tablice, stos, kod, kontrakt, GDT/IDT/IST, MBI i moduły — zajęte; NVS, runtime,
ACPI, cień okna VA — zajęte; bufory BRB nieprzekazane i BootServicesData — **wolne** (stan po EBS).

## 5. Format informacji zgodny z MB2 (część 9) — `wspolne/informacje_mb2.*`

Oryginalny serializator, kolejność tagów: **1** linia poleceń (`bursztyn.refresh=60 bursztyn.video=1280x720`),
**2** „Bursztynowy Program Rozruchowy”, **21** baza ładowania = **rzeczywisty PA podkładu** (u32), **3** moduły
(u32 start/koniec, etykieta), **8** framebuffer RGB 32 bpp (adres u64, pola 16/8, 8/8, 0/8, rozmiar 38 B),
**12** tablica systemowa EFI x64 (tylko gdy w pamięci runtime), **14** RSDP v1 (20 B), **15** RSDP v2 (pełne
`Length`), **6** mapa (wpisy 24 B, wersja 0) — **ostatni przed 0**, **0** koniec. Pominięte: 4, 17 (brak
konsumentów), 19, **20** (przekazanie po EBS — tag byłby fałszywy). Gwarancje: kontrola pojemności przed zapisem,
zerowe dopełnienie, ASCII 0x20–0x7E + NUL, brak obcinania adresów (> 4 GiB w polu u32 → błąd), `total_size`.
Specyfikacja: Multiboot2 1.0, rozdz. 3.6 (format danych; bez kodu GRUB).

Rozmiar zmierzony w OVMF: **744 B** (pc 2 GiB, tag 6 = 448 B, 7 wpisów RAM) i **768 B** (q35 1 GiB, tag 6 = 472 B).

## 6. Moduły (część 12) — `wspolne/moduly_rozruchu.*`

Zestaw domyślny = wpis produkcyjny „Bursztyn OS”: `\boot\tapety.pak` (**wymagany przez politykę BRB**; jądro
toleruje brak) i `\boot\test8k.bmp` (opcjonalny). Tylko wolumin BRB (`LoadedImage->DeviceHandle`), odczyt
`wczytaj_plik_jadra` (tylko odczyt, metadane, odczyty częściowe, sonda końca pliku) z `AllocateMaxAddress < 4 GiB`.
Limity: ≤ 8 modułów, ≤ 64 MiB każdy, ≤ 128 MiB łącznie; etykiety ASCII bez spacji, bez duplikatów; adres
reprezentowalny w u32; zakaz cienia okna VA; treść `tapety.pak` musi mieć nagłówek `BTPK1` (jak konsument).
**Profil minimalny** (`make brb-uefi-profil-minimalny`, `-DBRB_PROFIL_MINIMALNY`, tylko diagnostyka): oba moduły
opcjonalne — jądro startuje bez `tapety.pak` (tło jednolite). Normalny EFI używa profilu produkcyjnego.
FNV-1a 64 służy **wyłącznie** do identyfikacji diagnostycznej w logu; nie zastępuje weryfikacji bajtowej, SHA-256,
podpisu ani uwierzytelnienia (przyszły podpisany manifest — `bezpieczenstwo.md` §5.1). Odcisk zgodny z plikiem: `tapety.pak` 10977056 B, SHA-256
`ffa3092541786c066b4121354ad0f81d84f6e3da26268546b0e1b3bd64e432e1`, FNV-1a `0x9731049E90712605`.

## 7. GOP (część 10) — `wspolne/grafika_tryb.*`, `uefi/faza_4b.cpp`

UEFI 2.10 §12.9: `LocateHandleBuffer(ByProtocol)`, najpierw uchwyty z `EFI_DEVICE_PATH`, `QueryMode` dla każdego
trybu (bufor zwalniany `FreePool`), polityka `architektura-uefi.md` §7 (1280×720 → największy ≤ 1920×1080 →
bieżący). Zgodne: `PixelBlueGreenRedReserved8BitPerColor` albo `PixelBitMask` z maskami XRGB8888; **XBGR8888 →
jawny błąd** (jądro go nie obsługuje), `PixelBltOnly` → błąd. Walidacja: wymiary ≥ 64, `PixelsPerScanLine ≥
szerokość`, pitch = PPSL × 4, `pitch × wysokość ≤ FrameBufferSize`, adres + rozmiar < 2^MAXPHYADDR (> 4 GiB
dozwolone). Zakres kontraktu = pitch × wysokość (nigdy więcej niż zgłosił firmware). `SetMode` tylko przy zmianie;
**tryb pierwotny przywracany przed powrotem** (także po błędzie). BRB nie pisze do bufora ramki.
OVMF: 1280×720, pitch 5120, BGRX, FB `0x80000000`, `FrameBufferSize` 3686400 (pc: tryb 9 z 23; q35: tryb 10 z 30).

## 8. ACPI (część 11) — `wspolne/acpi_rsdp.*`

Tablica konfiguracji (≤ 1024 wpisy, kontrola granic) → `ACPI_20_TABLE_GUID`, zapasowo `ACPI_TABLE_GUID`.
Odczyt 20 B (podpis, suma v1, rewizja ∈ {0, 2}) → 36 B (`Length`) → **dokładnie `Length` B** (suma rozszerzona po
pełnej strukturze w pamięci firmware; 36 ≤ Length ≤ 256). Każdy odczyt tylko w zakresie opisanym mapą (bez luk
i MMIO). Kopia → tagi 14/15; RSDT/XSDT pozostają w pamięci firmware (nieprzenoszone, niezapisywane).
`PamiecFizycznaDoOdczytu` (R1B) nie widzi tabel ACPI przed VMM (zgodnie z R1B), po VMM — tożsamość < 4 GiB;
znane ograniczenie wspólnego okna ACPI powyżej 4 GiB (`acpi.cpp`) pozostaje bez zmian.
OVMF: RSDP rewizja 2, 36 B, z GUID 2.0 (pc: `0x7FB7E014`, q35: `0x3F77E014`).

## 9. Kontrakt natywny (część 13) — `wspolne/kontrakt_natywny.*`

`KontraktV1` z `jadro/mm/kontrakt_pamieci.h` — **wersja 1, 2408 B, bez zmiany układu**. Źródło `NATYWNE_64`,
flaga `TOZSAMOSC_ZASOBOW`, rzeczywisty PA podkładu, VA 0x100000, rozmiar, 4 segmenty z uprawnieniami, CR3 tablic,
mapa = tag 6 wewnątrz MBI, MBI, 11 zakresów (obraz, MBI, tablice, stos, kod, kontrakt, GDT, IDT, IST, moduł,
framebuffer). Walidacja przy budowie: `KontraktPamieci::waliduj` (kod jądra).

## 10. Bezpieczny pierwszy odczyt kontraktu (część 14)

Kod jądra **`przyjmij_kontrakt_natywny`** jest wykonywany przez BRB na prawdziwym kontrakcie, z tłumaczeniem VA
przez **zbudowane tablice przejścia** (ramki czytane wyłącznie w zakresach TABLICE kontraktu, jak `pmm.cpp`), oraz
`klasyfikuj_wobec_mapy_mb2` (obraz/tablice/odzyskiwalne na typie 1), `tozsamosc_bezpieczna` (MBI/moduły po VMM),
`zasob_tozsamosciowy`. Niezależny weryfikator tablic sprawdza **cały zakres** 2408 B kontraktu: tożsamość, R+NX,
U=0, brak W+X (test hosta: kontrakt przecinający niezmapowaną stronę, na stosie RW i na stronie strażnika — odrzucony).
Gwarancje BRB: wyrównanie 4 KiB, < 4 GiB, własność (EfiLoaderData w rejestrze), pełne mapowanie, nadzorca,
brak nakładania na okno. Jądro nie polega na polach kontraktu przy pierwszym odczycie (RSI sprawdzany
arytmetycznie). **Bramka 4C:** ponowna weryfikacja tablic i kontraktu po ostatnim zapisie i po EBS, przed `mov cr3`.

## 11. Tablice przejścia (część 15)

Przebudowa w puli R2 (`PlanPrzejscia::zbuduj`) z pełną listą tożsamości (§4). Bez blanketowej tożsamości 0–4 GiB.
Kolizja zasobu tożsamościowego z VA okna jądra → `BRB-E812` (przed budową). MBI i kontrakt zapisywane przez
mapowanie firmware, w tablicach przejścia R+NX. OVMF: 5967 liści, 2707 stron zasobów, W+X = 0, U = 0, strażnicy
IST niemapowani. **Tablice nieaktywne; W^X nie jest egzekwowane w czasie wykonania.**

## 12. Wczesne wyjątki (część 16) — przygotowanie zasobów

Zarezerwowane i zmapowane bez kolizji: GDT + TSS (RW+NX), IDT (R+NX), 3 stosy IST (#DF, NMI, #MC) ze stronami
strażnika, procedury w stronie kodu przejścia (R+X). **Nie aktywowano** GDT/IDT/TSS. Wymagane w 4C: treść GDT/IDT/TSS,
procedury #PF/#GP/#UD/#DF/NMI/#MC z wyjściem na COM1, `lgdt`/`lidt`/`ltr` przed `mov cr3`, test wyjątku
bezpośrednio po przełączeniu CR3. CLI nie chroni przed NMI, #MC i wyjątkami synchronicznymi.

## 13. Przygotowanie mapy ostatecznej (część 8) — `wspolne/finalizacja_mapy.*`

Pojemności planowane **przed** pierwszą próbą EBS (`planuj_pojemnosc`): zapas max(64, n) deskryptorów; OVMF:
139 deskryptorów → bufor 16384 B, 278 zakresów, tag 6 ≤ 6688 B. `finalizuj_mape` bez alokacji: walidacja,
normalizacja, kontrola własności i NVS, przebudowa tagu 6 w miejscu, aktualizacja `mapa_rozmiar`,
`informacje_rozmiar` i zakresu INFORMACJE, walidacja kontraktu. Stan `MIGAWKA` albo `KONCOWA_PO_EBS` (tylko gdy
4C potwierdzi udane EBS z tym samym kluczem). Każda próba unieważnia poprzedni stan; ≤ 4 próby. W 4B BRB wykonuje
próbę z nową migawką i ponowną pełną weryfikacją — `gotowy_do_przekazania = nie`.

## 14. Sprzątanie i wycofanie (część 18)

4B działa jako kontynuacja transakcji R2: wszystkie przydziały w jednym rejestrze, zwalniane przez R2 w odwrotnej
kolejności po sukcesie i po każdym błędzie (12 zasobów w OVMF, `wlasne_po=0`). Pliki zamykane w `plik_jadra`,
bufory `LocateHandleBuffer`/`QueryMode` → `FreePool` (błędy logowane), tryb GOP przywracany. Test hosta: odmowa
każdego z 14 kolejnych przydziałów → pełne wycofanie, zero zapisów poza przydziałami, NVS nietknięty.

## 15. Kody błędów BRB-E8nn

| Kod | Znaczenie | Kod | Znaczenie |
|---|---|---|---|
| E801 | brak danych | E812 | zasób tożsamościowy pod VA okna |
| E802 | przydział zasobu 4B | E813 | budowa tablic przejścia |
| E803 | kolizja w rejestrze | E814 | weryfikacja tablic |
| E804 | moduł rozruchu | E815 | strażnik IST zmapowany |
| E805 | GOP / bufor ramki | E816 | budowa kontraktu |
| E806 | pobranie migawki mapy | E817 | kod jądra odrzucił kontrakt |
| E807 | normalizacja mapy | E818 | niezależna weryfikacja MBI |
| E808 | zasób poza ładowarką / na NVS | E819 | niespójność kontrakt/MBI/rejestr |
| E809 | RSDP ACPI | E820 | finalizacja mapy |
| E810 | serializacja MBI | E821 | przywrócenie trybu GOP |
| E811 | pojemność MBI/mapy | E822 | wyłącznie wariant testowy (błąd późny) |

R2 zgłasza wtedy `BRB-E617` (kontynuacja 4B zakończona błędem, zasoby wycofane).

## 16. Ograniczenia i bramki Fazy 4C

- Mapa ostateczna, `ExitBootServices` z ponowieniami, przełączenie CR3, aktywne GDT/IDT/TSS i skok do
  `wejscie_jadra64` — **nie zaimplementowane**.
- Pierwszy rozruch pulpitu przez BRB wymaga też dostępu jądra do danych nośnika Live (czcionki, zasoby z
  systemu plików ISO — `virtio_blk.cpp`); woluminy testowe 4B zawierają tylko EFI, jądro i moduły.
- Tag 12 opiera się na wyłącznym użyciu obecności tagu przez jądro (audyt §2); każda przyszła dereferencja
  wymaga mapowania pamięci runtime.
- Blokady produkcyjne (bez zmian): egzekwowanie W^X w czasie wykonania, usunięcie aliasów W+X/HHDM w VMM jądra,
  bezpieczna obsługa wczesnych wyjątków, testy na sprzęcie fizycznym; ścieżka GRUB UEFI z NVS pod obrazem pozostaje
  niebezpieczna i nie jest opcją odzyskiwania.

## 17. Punkt kontrolny postępu Fazy 4B (odtwarzanie po przerwaniu sesji)

Aktualizowany w trakcie pracy. Ostatnia aktualizacja: 2026-11-30.

**Etap 1 (zakończony 2026-11-30):** audyt terminacji pętli (§18), poprawka M3 (`typ_pod` zawsze postępuje, jawne
kontrole postępu, odrzucanie pustych i przepełnionych zasobów własnych), pełna własność tablic (§19: test PDPT/PD/PT
poza TABLICE z rejestratorem odczytów, PS w PML4E odrzucany, `zmapowany` czyta wyłącznie ramki puli),
`make test-brb-4b`: 452 sprawdzenia, 0 błędów (ASan/UBSan), trwały skrypt mutantów `narzedzia/brb/mutanty_4b.py`.

**Etap 2 (zakończony 2026-11-30):** mutanty (kontrola PASS, M1–M13, M15, M16 wykryte asercjami; M14 równoważny —
§20), regresje hosta (wszystkie exit 0, `.brb-build/4b/regresje-2026-11-30/`), EFI `eebce907…` 121856 B
odtwarzalny, warianty 14 (TABLICE tylko korzeń) i 15 (FreePages w sprzątaniu) dodane.

**Etap 3 (zakończony 2026-11-30):** OVMF v3 — 4 scenariusze pozytywne i 17 scenariuszy błędów PASS, NVS 0 zmian
na 10 zakresach (§21); dokumentacja §18–§22.

**Stan:** wszystkie kroki 4B wykonane; czeka na przegląd i akceptację właściciela. Faza 4C NIE rozpoczęta.

**Następny krok przy wznowieniu:** brak zadań 4B — oczekiwanie na decyzję właściciela (akceptacja 4B / zgoda na 4C).

## 18. Gwarancje terminacji pętli (audyt 2026-11-30)

**Wada M3 (wykryta mutantem, poprawiona).** `typ_pod` (`wspolne/weryfikacja_informacji.cpp`) dla adresu w luce mapy
zwracał 0, nie ustawiając `*koniec`. Pętla porównania z deskryptorami firmware przyjmowała wtedy `a = kon = 0` i
nigdy nie kończyła działania — na poprawnym kodzie ukrywała to wcześniejsza kontrola `ty != ocz` (luka = typ 0 ≠
każdy typ oczekiwany), ale terminacja zależała wyłącznie od niej. Mutant M3 (wyłączenie tej kontroli) wisiał 4,5 h.
Poprawka: `typ_pod` ZAWSZE ustawia `*koniec > a` (koniec wpisu albo początek najbliższego wpisu za luką; `~0`, gdy
brak), a obie pętle mają jawną kontrolę `kon <= a` → `MapaNiepoprawna` (deterministyczny błąd zamiast zawieszenia).

**Nowa wada (audyt, poprawiona).** Pętla zasobów własnych liczyła `k = z.pa + z.dlugosc` bez kontroli przepełnienia:
zakres zawijający się przez 2^64 albo o długości 0 dawał zero iteracji, czyli był „sprawdzony” bez sprawdzenia.
Teraz jawnie `ZasobPozaRam`. Testy: długość 0, adres maksymalny (koniec = 2^64), przepełnienie, luka między wpisami,
luka za ostatnim wpisem, granica RAM→runtime (adres błędu = dokładnie granica), zakres kończący się dokładnie na
granicy wpisu (akceptowany).

| Pętla | Niezmiennik postępu / ograniczenie |
|---|---|
| tagi MBI (`weryfikuj_informacje`) | `rozm >= 8`, `krok >= 8` i `krok <= calosc - off` → `off` rośnie o ≥ 8; ≤ calosc/8 iteracji |
| wpisy mapy, deskryptory firmware | `for` ograniczony `mapa_n` (z rozmiaru tagu) / `rozmiar_mapy / krok` |
| porównanie z firmware (`while (a < k)`) | błąd albo `a := min(kon, k) > a`; jawna kontrola `kon <= a`; ≤ mapa_n + 1 na deskryptor |
| zasoby własne (`while (a < k)`) | zakres niepusty i bez przepełnienia (jawnie); błąd albo `a := kon > a`; jawna kontrola |
| `typ_pod`, `klasa_zakresu`, `przecina_klase` | `for` po wpisach (≤ MN_MAKS_ZAKRESOW); `klasa_zakresu`: kontrola `p > ~0 - n` |
| sortowanie przez wstawianie (`normalizuj_mape`) | `j` maleje do 0 |
| `dlugosc_ascii`, `etykieta_poprawna` | jawny limit długości (`maks`, 63) |
| ACPI (`znajdz_rsdp`) | `liczba <= ACPI_MAKS_WPISOW_KONFIGURACJI`, 2 przebiegi |
| GOP (`enumeruj`, wybór) | `min(MaxMode, F4B_MAKS_TRYBOW)`; uchwyty: `n` z LocateHandleBuffer, 2 przebiegi |
| tablice (`przejdz`, `tlumacz`, `zmapowany`, tłumacz kontraktu) | głębokość 4 poziomy; ≤ 512 wpisów na tablicę |
| rejestr, finalizacja, kontrakt | `for` ograniczony pojemnością (32 wpisy rejestru, 64 zakresy kontraktu) |

Kontrola regresyjna: mutant M14 usuwa ustawienie `*koniec` w luce — musi zostać wykryty, a nie zawiesić testu.

## 19. Własność wszystkich struktur stronicowania (M4, audyt 2026-11-30)

**Luka testowa M4 (poprawiona).** Kontrola jądra (`przyjmij_kontrakt_natywny`) sprawdza tylko, czy KORZEŃ CR3 leży
w zakresie `TABLICE_STRON_ROZRUCHU`. Ramki PDPT/PD/PT sprawdza dopiero tłumacz BRB (`ramka()` w
`kontrakt_natywny.cpp`, reguła jak w `pmm.cpp`). Istniejąca mutacja „tablice nieopisane” przesuwała cały zakres, więc
odrzucało ją już jądro (CR3_NIEOPISANY) i wyłączenie kontroli BRB przechodziło niezauważone.

**Weryfikatory i ich kontrole przed dereferencją ramki nie-liściowej:**
- `weryfikuj_tablice_przejscia` (R2): ramka wyrównana do 4 KiB i w całości w puli R2 (64 ramki) — przed odczytem;
  bit U, bity adresu ≥ MAXPHYADDR i PS na poziomach 2–4 odrzucane (BRB buduje wyłącznie strony 4 KiB); efektywne
  W/NX liczone wzdłuż ścieżki; kompletność, granice, strażnicy i mapowanie kontraktu sprawdzane osobno.
- tłumacz kontraktu: cała strona ramki w zakresie TABLICE kontraktu — przed odczytem; PS w PML4E (bit
  zarezerwowany) odrzucany (nowe); PS na PDPT/PD = liść 1 GiB / 2 MiB (rozróżnienie od wskaźnika tablicy).
- `zmapowany` (kontrola stron strażnika IST, `faza_4b.cpp`): ramka spoza puli NIE jest czytana — wynik „zmapowany”
  (fail-closed, błąd `Straznik`) (nowe).

**Testy (e2e, `test_brb_4b_e2e.inc`):** korzeń w TABLICE, PDPT/PD/PT poza (zakres = tylko strona korzenia); osobno
dla każdego poziomu: zakres TABLICE rozcięty tak, że wyłącza dokładnie jedną ramkę PDPT, PD albo PT ścieżki bazy VA
jądra — odrzucenie, a rejestrator dostępu potwierdza, że wyłączona ramka NIE została odczytana; kontrola pozytywna:
wyłączenie nieużywanej ostatniej ramki puli — kontrakt przyjęty; PS w PML4E — odrzucenie. Mutanty M4 i M13.

## 20. Wyniki weryfikacji hosta (2026-11-30)

**Mutanty (`narzedzia/brb/mutanty_4b.py`).** Kopia drzewa w katalogu roboczym, jedna lub kilka podmian, kompilacja
z flagami Makefile (ASan/UBSan, `-Werror` → `-w`), limit 600 s z zabiciem całej grupy procesów. Klasy: WYKRYTY_ASERCJA,
WYKRYTY_SANITIZER, PRZEZYL, TIMEOUT, KOMPILACJA, INFRASTRUKTURA (dwie ostatnie nie są wykryciem). Kontrola (mutant
pusty) musi przejść, inaczej kampania jest przerywana. SHA-256 jądra i źródeł drzewa roboczego porównywane przed/po
(niezmienione). Raporty: `.brb-build/4b/mutanty-wyniki.txt` (przebieg 1, oryginalny), `mutanty-wyniki-poprawione.txt`,
`mutanty-20261130-105741.txt`, `mutanty-20261130-111013.txt`.

| Mutant | Wynik |
|---|---|
| kontrola | PRZEZYL (452/0) — wymagane |
| M1 runtime jako RAM | wykryty (6 FAIL) |
| M2 kolejność kanałów FB | wykryty (23) |
| M3 weryfikator bez porównania z firmware | wykryty (2); wcześniej zawieszenie 4,5 h — §18 |
| M4 tłumacz bez własności tablic | wykryty (7); wcześniej PRZEZYL — §19 |
| M5 strażnik IST zmapowany | wykryty (12) |
| M6 finalizacja bez unieważnienia | wykryty (2) |
| M7 ACPI bez sumy rozszerzonej | wykryty (2) |
| M8 XBGR akceptowany | wykryty (6) |
| M9 limit PMM 128 | wykryty (2) |
| M10 zapis przed walidacją | wykryty (2) |
| M11 tag 12 bez kontroli runtime | wykryty (1) |
| M12 zasób własny bez kontroli przepełnienia | wykryty (6) |
| M13 PS w PML4E akceptowany | wykryty (1) |
| M14 `typ_pod` bez postępu w luce | PRZEZYL — **równoważny**: luka zawsze kończy się wcześniej błędem typu |
| M15 M3 + M14 (zostaje tylko jawna kontrola postępu) | wykryty (2), bez zawieszenia |
| M16 M3 bez jawnych kontroli (zostaje tylko `typ_pod`) | wykryty (2), bez zawieszenia |

M1, M2, M6–M10 nie były powtarzane po 2026-11-30 — ich kod nie zmienił się od przebiegu 1 (pliki testów zmieniły się
wyłącznie przez dodanie przypadków).

**Regresje hosta (wszystkie z ASan/UBSan i `-Werror`, logi: `.brb-build/4b/regresje-2026-11-30/`):**

| Polecenie | Wynik | Kod wyjścia |
|---|---|---|
| `make test-brb-4b` | 452 sprawdzenia, 0 błędów; 704 mutacje bajtowe MBI, 0 przepuszczonych | 0 |
| `make test-brb-host` | 10998/0; ELF 48665/0; 4A 248/0; fuzzer ELF 200000 iteracji, 0 naruszeń; fuzzer ładowania 20000, 0; walidator PE OK; mutacje PE 32, 0 przepuszczonych; kontrola obiektów: 120 symboli, 0 nierozwiązanych | 0 |
| `make test-brb-r2` | 333/0 | 0 |
| `make test-r1a-pamiec-host` | PASS=501 FAIL=0 (200000 mutacji losowych, 0 naruszeń); skan instrukcji uprzywilejowanych 0 | 0 |
| `make test-r1b-wejscie-host` | PASS=187 FAIL=0; skan 0 | 0 |
| `make test-brb-jadro` (kopia testowa) | 23898/0, zgodność pełna z readelf/objdump | 0 |
| `make test-brb-jadro BRB_JADRO=…/r1b/produkcyjne/system_operacyjny.stripped` | zgodność pełna | 0 |

**EFI:** `brb-x64.efi` 121856 B, SHA-256 `eebce9074d1dcde83fbc4249270c91e83aa3d5fb3234aa5dc18ddb4db692ce18`;
odtwarzalny (niezależna budowa w `.brb-build/odtwarzalnosc-4b-v3` — identyczny SHA-256); sekcje `.text`, `.rdata`,
`.reloc` — żadna W+X; brak katalogu importów; brak `.init_array`/`.ctors`; brak znaczników `[BRB-TEST]` (w obrazie
są tylko nazwy wartości wyliczeniowych w tablicach opisów: „testowy-straznik”, „testowy blad pozny”); 0 ostrzeżeń.
Poprzedni EFI `26f4957e…` zachowany: `.brb-build/4b/pliki/`.

## 21. Wyniki natywne QEMU/OVMF (2026-11-30, EFI `eebce907…`)

Środowisko: QEMU, OVMF 2024.02 (`OVMF_CODE_4M.fd`, osobna kopia zmiennych na przebieg), S3 włączone, jeden QEMU
naraz, limit 400 s, woluminy `fat:` tylko do odczytu, EFI kopiowane do woluminów. Skrypt: `.brb-build/4b/ovmf-v3.sh`,
wyniki: `.brb-build/4b/ovmf-v3/wyniki.txt`, logi COM1: `.brb-build/qemu/4b-v3-*/` (wcześniejsze dowody
`.brb-build/qemu/4b-*` nienaruszone).

**Scenariusze pozytywne (status EFI_SUCCESS, 0 wyjątków, `wlasne_po=0 bledy_sprzatania=0`):**

| Scenariusz | Wynik |
|---|---|
| pc 2G, `--profil produkcja` (VirtIO), tapety.pak | PASS — baza fiz. 0x7CD40000, MBI 744 B (tagi 1,2,21,3,8,12,14,15,6,0), kontrakt 0x7CCEB000 (11 zakresów), CR3 0x7CD00000, GOP 1280x720 pitch 5120 FB 0x80000000 3686400 B, RSDP rew. 2 (36 B), tryb GOP przywrócony |
| q35 1G, tapety.pak | PASS — baza 0x3CA97000 |
| profil minimalny bez tapety.pak (q35 1G) | PASS — moduł opcjonalny nieobecny, 10 zakresów kontraktu, 9 tagów |
| profil minimalny z tapety.pak (q35 1G) | PASS |

Sekwencja w logu (pc 2G): walidacja ELF → metadane BRBJADRO → przydział podkładu (AllocateMaxAddress < 4 GiB) →
kopiowanie 4 segmentów i weryfikacja bajt po bajcie (BSS = 0) → moduł → GOP → ACPI → mapa (MIGAWKA) → MBI → kontrakt →
tablice przejścia (13/64 ramek, nieaktywne) → weryfikacja niezależna dwukrotnie (migawka i po finalizacji: tablice
5967 liści, W+X=0, U=0, strażnicy IST niemapowani, kontrakt przyjęty kodem jądra, MBI porównany z 132 deskryptorami
firmware, spójność kontrakt/MBI/rejestr) → przywrócenie GOP → zwolnienie 12 zasobów → powrót do firmware.

**ACPI NVS (zrzuty `pmemsave` przed etapem R2 — potwierdzone logiem — i po zwolnieniu zasobów):**

| Maszyna | Zakres (cały zakres ACPI NVS z mapy) | Rozmiar | Zmienione bajty |
|---|---|---|---|
| pc 2G | 0x800000–0x808000 | 32768 | 0 |
| pc 2G | 0x80B000–0x80C000 | 4096 | 0 |
| pc 2G | 0x810000–0x900000 | 983040 | 0 |
| pc 2G | 0x7FB7F000–0x7FBFF000 | 524288 | 0 |
| pc 2G | 0x7FF78000–0x80000000 | 557056 | 0 |
| q35 1G | 0x800000–0x808000, 0x80B000–0x80C000, 0x810000–0x900000 | 32768 / 4096 / 983040 | 0 / 0 / 0 |
| q35 1G | 0x3F77F000–0x3F7FF000, 0x3FF78000–0x40000000 | 524288 / 557056 | 0 / 0 |

Pamięć runtime firmware nie była porównywana bajtowo (firmware legalnie ją zmienia, np. zmienne) — ochrona wynika z
własności: każdy zapis BRB trafia wyłącznie do własnych stron EfiLoader* z rejestru (log: „zaden wlasny przydzial nie
nachodzi na ACPI NVS”, „wszystkie wlasne zasoby na deskryptorach EfiLoader*”). Wynik dotyczy OVMF — nie stanowi
dowodu zgodności z dowolnym sprzętem.

**Scenariusze błędów (q35 1G; wszystkie: deterministyczny kod, powrót do firmware, 0 wyjątków, brak zawieszeń):**

| Wariant | Kod | Status | Sprzątanie |
|---|---|---|---|
| 1 brak wymaganego modułu | E804 | NOT_FOUND | 0 / 0 |
| 3 odmowa przydziału modułu | E804 | OUT_OF_RESOURCES | 0 / 0 |
| 4 GOP tylko XBGR | E805 | UNSUPPORTED | 0 / 0 |
| 5 bufor ramki za mały | E805 | UNSUPPORTED | 0 / 0 |
| 6 RSDP zła suma | E809 | NOT_FOUND | 0 / 0 |
| 7 brak wpisów ACPI | E809 | NOT_FOUND | 0 / 0 |
| 8 wyczerpanie pojemności mapy | E807 | LOAD_ERROR | 0 / 0 |
| 9 odmowa strony kontraktu | E802 | OUT_OF_RESOURCES | 0 / 0 |
| 10 kontrakt uszkodzony po zapisie | E817 | ABORTED | 0 / 0 |
| 11 kolizja tożsamości z oknem VA | E812 | ABORTED | 0 / 0 |
| 13 błąd późny po pełnej weryfikacji | E822 | ABORTED | 0 / 0 |
| 14 TABLICE = tylko korzeń CR3 (nowy) | E817 („nie mozna przetlumaczyc obrazu przez aktywne tablice stron”) | ABORTED | 0 / 0 |
| 15 FreePages w sprzątaniu zawodzi (nowy) | E616 | DEVICE_ERROR | zwolniono 11, porzucono 1, `bledy_sprzatania=1` — brak deklaracji pełnego sprzątania |
| R2 test 3 odmowa puli tablic | E611 | OUT_OF_RESOURCES | 0 / 0 |
| brak tapety.pak (profil produkcyjny) | E804 | NOT_FOUND | 0 / 0 |
| tapety.pak zły nagłówek | E804 | LOAD_ERROR | 0 / 0 |
| tapety.pak pusty | E804 | LOAD_ERROR | 0 / 0 |

(„0 / 0” = `wlasne_po=0 bledy_sprzatania=0`.) W wariancie 15 `wlasne_po=0` oznacza, że wpis porzucony został usunięty
z rejestru bez ponownego zwalniania (brak podwójnego zwolnienia); strony pozostają u firmware jako wyciek, co log
raportuje jawnie.

## 22. Pozostałe ograniczenia bezpieczeństwa i warunki wstępne Fazy 4C (stan końcowy 4B)

Ograniczenia (uzupełnienie §16):
- **Blokady produkcyjne bez zmian (NIEROZWIĄZANE):** pełne W^X jądra w czasie wykonania; zapisywalne aliasy HHDM
  obejmujące obraz jądra; bezpieczne wczesne wyjątki — zasoby GDT/IDT/TSS/IST są tylko przygotowane, nieaktywne.
- Mapa w 4B to MIGAWKA; mapa ostateczna i klucz mapy istnieją dopiero po `ExitBootServices` (4C).
- Integralność modułów: FNV-1a 64 wyłącznie diagnostycznie; brak podpisu/manifestu (bezpieczeństwo.md §5.1).
- Weryfikacja na OVMF (pc, q35) — brak testów na sprzęcie fizycznym i innych implementacjach UEFI.
- `zmapowany` i tłumacz kontraktu odrzucają ramki spoza zakresu własności (fail-closed); kontrola `zmapowany` nie ma
  osobnego testu negatywnego na żywym przebiegu (nie da się jej wywołać bez uszkodzenia tablic po weryfikatorze R2,
  który odrzuca to wcześniej — ścieżka obronna).
- Wariant 15 pokazał, że przy awarii FreePages strony pozostają u firmware (wyciek raportowany, nie ukrywany).

Warunki wstępne Fazy 4C (do akceptacji właściciela):
1. `ExitBootServices` z pętlą: GetMemoryMap do prealokowanego bufora → finalizacja (§13, KONCOWA_PO_EBS) →
   EBS; przy `EFI_INVALID_PARAMETER` ponowienie bez alokacji; limit prób; po EBS brak usług rozruchu i logowania
   przez ConOut.
2. Ponowna niezależna weryfikacja pakietu po finalizacji ostatecznej (te same weryfikatory co w 4B), bez alokacji.
3. Kod przejścia w zasobie `kod-przejscia` (tożsamość RX): załadowanie GDT/TSS, IDT wczesnych wyjątków (IST ze
   strażnikami), CR3 tablic przejścia, skok do `wejscie_jadra64` z kontraktem (RSI) — zgodnie z kontraktem stanu CPU
   R1B.
4. Testy: OVMF pc/q35 z S3 + NVS, celowe wyjątki przed VMM jądra (obsługa IST), odrzucenie pakietu po EBS → bezpieczny
   stop (bez powrotu do firmware), regresje 4B/R2/R1A/R1B.
5. Zachowanie granic: bez BRBI, bez zmian instalatora/ISO/GRUB, W^X i HHDM nadal blokadami produkcyjnymi.
