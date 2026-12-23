# Faza 4C — przekazanie sterowania: ExitBootServices, przejście procesora, natywne wejście jądra

Status: **PASS — eksperymentalny natywny rozruch do pulpitu w QEMU/OVMF** (nie jest zgodą na wdrożenie produkcyjne
BRB; W^X jądra w czasie wykonania pozostaje blokadą produkcyjną).
Etapy wewnętrzne: 4C.1 (EBS i mapa ostateczna), 4C.2 (przejście procesora, wczesne wyjątki, CR3), 4C.3 (jądro do
pulpitu). Faza 5 NIE jest rozpoczęta.

## 0. Punkt kontrolny (odtwarzanie po przerwaniu sesji)

Ostatnia aktualizacja: 2026-11-30, start fazy.

**Stan wyjściowy (zweryfikowany):**
- gałąź `feature/bootloader`, HEAD `cb86fcf` (Faza 4B zatwierdzona przez właściciela), drzewo robocze czyste
  (`git status --short` pusty);
- `brb-x64.efi` (4B): 121856 B, SHA-256 `eebce9074d1dcde83fbc4249270c91e83aa3d5fb3234aa5dc18ddb4db692ce18`;
- jądro produkcyjne R1B (okrojone): 9358640 B, SHA-256
  `72ddb7821ecdda7961be2059b1b24701e0e8b4f188f10f30ca525aff3cb1f837` (29 dowiązań twardych — tylko odczyt);
  ELF z symbolami `system_operacyjny.bin` SHA-256 `0d0a143cbf90e818e9f8d75212c32989aa2c588d5e2a2c847d74ee4a8eef787f`;
- wolne miejsce: 776 MB (99 % zajęte) — ryzyko krytyczne, wszystkie przebiegi z ograniczonymi zrzutami.

**`docs/brb/brb.zip` (badanie tylko do odczytu):** plik (79448 B, blob `d784fb8c…`) istniał w `e24b971` i `66b7eef`;
jego usunięcie zostało zatwierdzone w commicie właściciela `cb86fcf` („Faza 4B”, autor Programista-Art,
2026-11-30 16:10). Nie ma go w HEAD, w indeksie ani w drzewie roboczym; `git status` nie pokazuje już zmiany.
Odtworzenie możliwe z `66b7eef` — bez zgody właściciela nic nie jest wykonywane.

**Następny krok:** część 5 (analiza M14, test negatywny `zmapowany`), potem 4C.1.

**Postęp (2026-11-30, w trakcie):**
- Część 5: test negatywny `straznik_zmapowany` (rejestrator dostępu) — `make test-brb-4b` 461/0.
- 4C.1/4C.2 zaimplementowane: `wspolne/wyjscie_uslug.*`, `wspolne/srodowisko_przejscia.*`, `uefi/przejscie_4c.*`,
  integracja w `uefi/faza_4b.cpp`, `efi_main.cpp`, `program.*`, Makefile (`brb-uefi-diag-4b`, `brb-uefi-test-4c`),
  `uruchom_ovmf.py` (tryb znacznika końca, NMI, monitor HMP).
- OVMF q35 1G: EBS udane (wariant 1), nieaktualny klucz → ponowienie udane (2), znacznik po CR3 (3), wyjątki
  #UD/#PF strażnik/#GP/#PF zapis RO/#PF NX/#DF/NMI obsłużone przez procedury BRB (4–10), LA57 → odmowa przed EBS (11).
- Wariant 12 wykrył błąd: licznik prób finalizacji współdzielony z migawką 4B (tylko 3 przebudowy w oknie) —
  poprawione (`f.proby = 0` na starcie okna); wymaga ponownego przebiegu wariantu 12.
- Normalny EFI `11c626b0…` (137728 B): **pulpit osiągnięty** na pc 2G (profil produkcyjny, baza 0x7CD42000) i q35 1G
  (profil produkcyjny, baza 0x3CC38000), bez GRUB.
- q35 1G ze std VGA: KERNEL-PANIC „Loader nie utworzył procesu Menedżera Okien” (`BUR FAIL magic=bad`) — **wada
  jądra istniejąca wcześniej**: identyczna przez GRUB BIOS + std VGA (`.brb-build/4c/kontrola-grub-bios-stdvga/`).

**Stan końcowy (2026-11-30):** 4C.1 PASS, 4C.2 PASS, 4C.3 PASS (pulpit bez GRUB: pc 2G, q35 1G, profil minimalny).
Normalny EFI `11c626b0c879b407b72467715c97ff3464422e2a3f0ab8874ed9b98bcb3358c6` (137728 B, odtwarzalny), jądro
`72ddb782…` (bez zmian). Wyniki: §11–§16. **Następny krok:** brak zadań 4C — oczekiwanie na decyzję właściciela
(Faza 5 NIE rozpoczęta).

## 1. Analiza M14 (część 5) — mutant równoważny

M14 usuwa w `typ_pod` (`wspolne/weryfikacja_informacji.cpp`) przypisanie `*koniec = nastepny` dla adresu w luce
mapy. `typ_pod` ma dokładnie dwóch wywołujących (obie pętle w `weryfikuj_informacje`):
1. pętla porównania z deskryptorami firmware: `ty = typ_pod(...)`; zaraz potem `if (ty != ocz) return blad(...)`.
   W luce `ty == 0`, a `oczekiwany_typ()` zwraca wyłącznie wartości 1..5 (switch: 1/2/3/4/5, `default: 2`) —
   więc `ty != ocz` jest prawdziwe dla KAŻDEGO wejścia i funkcja kończy się, zanim `kon` zostanie odczytany;
2. pętla zasobów własnych: `if (typ_pod(...) != 1) return blad(...)` — w luce zwraca 0 ≠ 1, wyjście przed użyciem `kon`.
Wartość `*koniec` w gałęzi luki nie jest więc nigdy obserwowana przy niezmienionym pozostałym kodzie — mutant jest
równoważny w całej dziedzinie wejść. Przypisanie pozostaje jako warstwa obronna; każda warstwa terminacji jest
sprawdzana osobno mutantami M15 (tylko jawna kontrola `kon <= a`) i M16 (tylko postęp `typ_pod`) — oba wykryte bez
zawieszenia.

## 2. Test negatywny `zmapowany` (część 5)

`zmapowany` udostępniony jako `brb::straznik_zmapowany` (bez zmiany logiki). Test e2e (`test_brb_4b_e2e.inc`) na
żywych tablicach z udanego przebiegu i z rejestratorem dostępu fizycznego: strażnik niemapowany (≤ 4 odczyty),
stos IST zmapowany; pula zadeklarowana jako sam korzeń → wynik „zmapowany” (fail-closed) i rejestrator potwierdza,
że ramka PDPT NIE została odczytana (dokładnie 1 odczyt — korzeń); CR3 poza pulą → 0 odczytów; pula pusta → 0
odczytów. Niezależny od weryfikatora R2 (wołany bezpośrednio). Mutant M17 (usunięcie kontroli puli) — §7.

## 3. 4C.1 — maszyna stanów ExitBootServices (`wspolne/wyjscie_uslug.*`)

Odniesienie: UEFI 2.10, 7.4.6 (`EFI_BOOT_SERVICES.ExitBootServices`), 7.2 (`GetMemoryMap`).
- Przed oknem (usługi firmware dostępne, logowanie dozwolone): wszystkie przydziały, pliki, moduły, GOP (tryb dla
  jądra), ACPI, MBI, kontrakt, tablice przejścia, GDT/TSS/IDT, kopia bloku przejścia, weryfikacje (4B + §5–§6).
  Diagnostyczne sprzątanie 4B NIE jest wykonywane na ścieżce sukcesu — własność przechodzi na jądro.
- Okno (każda iteracja, ≤ `EBS_MAKS_PROB` = 4): `GetMemoryMap` do bufora przydzielonego wcześniej (pojemność
  `planuj_pojemnosc`: n + max(64, n) deskryptorów) → walidacja (krok, wersja, rozmiar, zakresy, atrybuty) i
  normalizacja w buforach wstępnych → przebudowa tagu 6 MBI i pól kontraktu (`finalizuj_mape`) → niezależna
  weryfikacja całego pakietu (tablice, strażnicy, kontrakt kodem jądra, MBI vs mapa firmware bajt po bajcie,
  spójność kontrakt/MBI/rejestr) z wyciszonym dziennikiem → `ExitBootServices(ImageHandle, klucz TEJ mapy)`.
- Maszyna stanów dostaje wyłącznie dwa wskaźniki usług firmware — strukturalnie nie może wywołać innej usługi.
- Wynik: `EFI_SUCCESS` → `UslugiZakonczone`, mapa tej iteracji = mapa ostateczna (`oznacz_mape_po_ebs` wymaga
  zgodności klucza); `EFI_INVALID_PARAMETER` → nowa mapa i przebudowa WSZYSTKICH pól zależnych; inny błąd albo
  limit → `Terminalny`; błąd przed pierwszą próbą → `PrzedEbs` (zwykłe wycofanie i powrót do firmware).
- Po pierwszej próbie (także nieudanej) dozwolone wyłącznie `GetMemoryMap` i `ExitBootServices`; stan terminalny =
  `cli; hlt` bez sprzątania przez firmware. Po udanym EBS — żadnych usług rozruchowych; dziennik wyłącznie przez
  port COM1 (we/wy, bez firmware). Licznik prób finalizacji zerowany na starcie okna (błąd wykryty wariantem 12).

## 4. Mapa ostateczna i własność (część 7)

Mapa ostateczna = mapa z iteracji udanego EBS (bez ponownego `GetMemoryMap`). Normalizacja zachowuje klasy:
ACPI NVS (4), ACPI reclaim (3 — nieodzyskiwana przez BRB), runtime/zarezerwowane/MMIO/nieznane (2), niezdatne (5);
RAM typu 1 tylko z pamięci konwencjonalnej, BootServices* i Loader*. Każdy zasób przejmowany przez jądro (podkład,
MBI, kontrakt, tablice, kod/stos przejścia, GDT/TSS, IDT, IST, moduły) musi leżeć w całości na deskryptorach
ładowarki i nie dotykać NVS — inaczej przebudowa odrzucona (`NowyZakresChroniony` / `NakladanieNaNvs`). Limit PMM
127 zakresów typu 1 < 4 GiB bez obcinania (`MN_MAKS_RAM_JADRA`). Po EBS ponowna weryfikacja pakietu, środowiska i
dostępności — tylko pamięć. Segmenty jądra NIE są kopiowane po EBS (kopiowanie i weryfikacja bajt po bajcie w R2).

## 5. 4C.2 — kontrakt stanu procesora i ocena przed przejściem (`wspolne/srodowisko_przejscia.*`)

Źródła: Intel SDM t. 3A 2.5, 4.1, 4.10.1, 4.10.4, 6.14, 6.15, 7.2.3, 7.7; AMD APM t. 2 3.1.7, 5.3. Ocena (przed
oknem, odmowa = powrót do firmware): IA-32e (CR0.PE/PG, CR4.PAE, EFER.LME/LMA), CPL 0, CPUID LM i PAE, **CR4.LA57
aktywne → odmowa** (zmiana LA57 wymaga wyłączenia stronicowania — poza trybem 64-bit przejścia), **CR4.CET → odmowa**,
NX zgodne z tablicami (kontrakt R1B: NXE == obsługa NX), MAXPHYADDR 36..52. Plan rejestrów: EFER.NXE := 1 (gdy NX,
przed CR3 z bitem 63), CR4.PCIDE 1→0 po CR3 (CR3[11:0] = 0, unieważnia cały TLB), CR4.PGE 1→0→1 (usuwa globalne
wpisy TLB firmware — `mov cr3` ich nie usuwa), CR0.WP := 1. SMEP/SMAP/UMIP nie są zmieniane (tablice przejścia nie
mają stron użytkownika). Bity zarezerwowane CR0/CR4/EFER nie są modyfikowane (tylko RMW pojedynczych bitów).
`stan_po_przejsciu` + `StanWejscia64::waliduj_stan` (kod jądra) — test hosta dla stanu wymagającego wszystkich zmian.
OVMF (QEMU TCG): CR0=0x80010033 (WP=1), CR4=0x668 (PCIDE=0, PGE=0, LA57=0), EFER=0xD00 (NXE=1), CS=0x38 — plan pusty.

## 6. Dokładna sekwencja przejścia (`uefi/przejscie_4c.cpp`, blok kopiowany do strony kod-przejscia)

| # | Instrukcje | Uzasadnienie kolejności |
|---|---|---|
| 1 | `cli; cld` | przerwania maskowalne wyłączone (NMI/#MC/wyjątki nadal możliwe — dlatego IDT przed CR3) |
| 2 | `lgdt [GDT BRB]`; `lretq` → CS=0x08; DS/ES/SS=0x10; FS/GS=0 | selektory zgodne z GDT wejścia jądra |
| 3 | `ltr 0x18` | bit busy w GDT (strona deskryptorów RW pod obydwoma CR3) |
| 4 | `lidt [IDT BRB]` | od tej chwili każdy wyjątek → procedura BRB dostępna pod OBYDWOMA CR3; IST ze strażnikami |
| 5 | parametry → rejestry; `RSP := szczyt stosu przejścia` | struktura parametrów na stosie firmware nie jest czytana po zmianie RSP/CR3 |
| 6 | `rdmsr/wrmsr` EFER.NXE (gdy plan) | przed CR3 z bitem 63 (inaczej bit zarezerwowany → #PF) |
| 7 | `mov cr3, tablice przejścia` | kod (strona kod-przejscia, RX) i stos (RW, NX) zmapowane tożsamościowo w obu |
| 8 | CR4.PCIDE→0, CR4.PGE→0→1, CR0.WP→1 (wg planu) | po CR3 (PCIDE wymaga CR3[11:0]=0) |
| 9 | `RDI = magic; RSI = PA kontraktu; RBP = 0; jmp *VA wejscie_jadra64` | `jmp`, nie `call`: RSP ≡ 0 (mod 16), System V |

Żadna instrukcja po kroku 7 nie pochodzi z obrazu BRB (po EBS pamięć typu 1 jądra), żaden dostęp do stosu nie
zależy od mapowania firmware. Przed oknem (§3) i po EBS: kontrola dostępności (`tlumacz_va` z obsługą stron 1 GiB/
2 MiB) kodu (X, bez W), GDT/TSS (W, NX), IDT (R, bez W/X), stron IST (W, NX), stosu (W, NX), kontraktu (R) pod CR3
firmware (tożsamość) i pod CR3 przejścia (ramki wyłącznie z puli R2 — bez odczytu ramek spoza puli; ściśle W^X,
U=0). Wejście jądra: VA z metadanych BRBJADRO (bez stałego adresu), tłumaczone przez tablice przejścia na podkład
(X, bez W, U=0, PA = baza + (VA − VA okna)).

## 7. Wczesne wyjątki (część 11)

GDT BRB: null, kod 64-bit DPL0 (0x08), dane (0x10), TSS 64-bit (0x18, typ 9, baza = strona + 0x80, limit 103).
TSS: IST1 = #DF, IST2 = NMI, IST3 = pozostałe (w tym #PF — przepełnienie stosu w stronę strażnika nie może użyć
tego samego stosu); I/O map base = 104. IDT: 256 bramek przerwania (typ 0xE, DPL0, selektor 0x08), wektory 0..31 →
osobne procedury (kod błędu 0 dla wektorów bez kodu — SDM 6.15), 32..255 → wspólna procedura. Procedura wspólna:
COM1 (polling LSR, ≤ 100000 prób na znak) — wektor, kod błędu, RIP, CS, RFLAGS, RSP, CR2, CR3 — potem `cli; hlt`
w pętli (bez `iretq`, więc NMI pozostają zablokowane). Bez firmware, sterty, planisty. Niezależny dekoder
(`weryfikuj_srodowisko`) przed i po EBS; 32768 mutacji bitowych IDT — 0 przepuszczonych. Po wejściu do jądra IDT
BRB obowiązuje do `InicjalizujIDT` jądra, TR (cache) do `ltr` jądra; zasoby zarezerwowane przez PMM jądra na stałe
(ODZYSKIWALNY_ROZRUCHU — brak odzyskiwania), więc nie mogą zostać nadpisane, dopóki są aktywne.

## 8. 4C.3 — natywne wejście jądra (ABI R1B)

`jmp` do VA `wejscie_jadra64` z metadanych BRBJADRO (`r2.meta->wejscie64`; nigdy `e_entry` ani stały adres).
Rejestry: RDI = `MetadaneJadra::MAGIC_WEJSCIA_NATYWNEGO` („BRB1JRAK”), RSI = PA kontraktu (strona własna BRB,
wyrównana do 4 KiB, < 4 GiB, w całości zmapowana R w tablicach przejścia i przyjęta wcześniej kodem jądra), RSP =
szczyt stosu przejścia (≡ 0 mod 16, RW+NX), RBP = 0, IF = 0, DF = 0, CS = 0x08 (CPL 0). Konwencja jądra: System V
AMD64 (Microsoft x64 wyłącznie dla wywołań usług UEFI w BRB). Powrót do BRB niemożliwy (`jmp`; blok kończy się
`cli; hlt`). Jądro: `wejscie_jadra64` → własny stos i GDT → `wejscie_jadra64_c` (walidacja stanu
`StanWejscia64::waliduj_stan` + `PrzyjmijKontraktNatywny`) → `kernel_main_natywny` → wspólny `start_jadra`
(ten sam potok co ścieżka MB2 — brak duplikacji inicjalizacji).

## 9. Własność i czas życia zasobów po przekazaniu (część 14)

| Zasób | Rodzaj w kontrakcie | Mapowanie przejścia | Czas życia / odzyskanie |
|---|---|---|---|
| podkład obrazu jądra | OBRAZ_JADRA | okno VA (W^X wg segmentów) | trwały; PA ≠ VA |
| MBI (informacje rozruchu) | INFORMACJE_ROZRUCHU | tożsamość R | trwały (konsumenci tagów) |
| moduły (tapety.pak) | MODUL | tożsamość R | do zwolnienia przez konsumenta (`OdblokujZakres` po imporcie) |
| framebuffer | FRAMEBUFFER (bez HHDM) | — | trwały |
| tablice przejścia (pula 64 ramek) | TABLICE_STRON_ROZRUCHU | — (CR3) | rezerwacja stała (do czasu zdefiniowania odzyskiwania) |
| kod przejścia + procedury wyjątków | ODZYSKIWALNY_ROZRUCHU | tożsamość RX | rezerwacja stała — aktywne do `InicjalizujIDT` jądra |
| stos przejścia | ODZYSKIWALNY_ROZRUCHU | tożsamość RW+NX | rezerwacja stała (jądro przełącza stos na wejściu) |
| kontrakt | ODZYSKIWALNY_ROZRUCHU | tożsamość R | rezerwacja stała (jądro kopiuje do .bss) |
| GDT/TSS, IDT, stosy IST (+strażnicy) | ODZYSKIWALNY_ROZRUCHU | tożsamość RW / R / RW (strażnicy niemapowani) | rezerwacja stała — TR/IDT BRB aktywne do GDT/IDT jądra |
| bufor mapy firmware, obszar roboczy, bufor pliku jądra, obraz BRB | — (nie w kontrakcie) | — | po EBS zwykły RAM typu 1 (LoaderData/Code) — nieużywany po skoku |

PMM jądra (`InicjalizujPMMZKontraktem`, `pmm.cpp` etap 5) rezerwuje KAŻDY zakres kontraktu przed włączeniem
zwykłego przydziału ramek, po adresach FIZYCZNYCH (`zakresy[i].poczatek`), osobno od rezerwacji cienia okna VA.
Odzyskiwanie zasobów ODZYSKIWALNY_ROZRUCHU nie jest zaimplementowane (bezpieczne: nic aktywnego nie wraca do puli;
koszt ok. 300 KiB). Po EBS BRB nie zwalnia niczego przez firmware.

## 10. GOP, moduły, linia poleceń (część 15)

Ścieżka przekazania NIE przywraca trybu GOP (jądro dostaje tryb opisany tagiem 8: 1280x720, pitch 5120, BGRX);
przywracanie pozostaje wyłącznie w ścieżkach powrotu do firmware (wycofanie przed EBS, `brb-uefi-diag-4b`).
RSDP: kopia w tagu 14/15; moduły: profil produkcyjny (tapety.pak wymagany przez politykę BRB) i minimalny
(`BRB_PROFIL_MINIMALNY` — tapety.pak opcjonalny; jądro startuje bez niego). Linia poleceń:
`bursztyn.refresh=60 bursztyn.video=1280x720` (bez zmian). Bez BRB.CFG i zasobów sesji Live.

## 11. Testy hosta i mutacyjne 4C

`make test-brb-4b` (wspólny plik binarny 4B + 4C; ASan/UBSan, `-Werror`): **719 sprawdzeń, 0 błędów**.
- jednostkowe 4C (`testy/test_brb_4c.inc`): maszyna stanów EBS z rejestratorem (sukces, 1 i 3 nieaktualne klucze,
  limit 4, limit 2, błąd mapy przed/po próbie, błąd przebudowy/weryfikacji przed/po próbie, błąd EBS, brak danych),
  GDT/TSS/IDT (wartości liczone ręcznie wg SDM, 32768 mutacji bitowych IDT — 0 przepuszczonych, 19 mutacji GDT/TSS
  — wszystkie odrzucone), ocena stanu CPU (LA57, CET, CPL, IA-32e, NX, LM, MAXPHYADDR) i zgodność stanu po przejściu
  z `StanWejscia64::waliduj_stan` (kod jądra), tłumaczenie VA (4 KiB / 2 MiB / 1 GiB, NX z/bez EFER.NXE, U,
  niekanoniczny, brak ramki, PS w PML4E);
- e2e 4C (`testy/test_brb_4c_e2e.inc`, 17 scenariuszy na symulowanym UEFI z rejestratorem KAŻDEGO wywołania usług,
  EBS z prawdziwą kontrolą klucza, tablice „firmware” stronami 2 MiB): S1 sukces; S2/S3 1 i 3 nieaktualne klucze;
  S4 wyczerpanie limitu (terminalny, bez FreePages); S5 więcej deskryptorów; S6 zmiana kroku 48→56 (przebudowa,
  sukces); S7 pojemność przekroczona po próbie (terminalny); S8 pojemność przed próbą (wycofanie); S9 zła mapa;
  S10/S11 podkład na NVS / na BootServicesData (`NakladanieNaNvs` / `NowyZakresChroniony`); S12 EBS
  `EFI_DEVICE_ERROR`; S13 błąd GetMemoryMap; S14/S15 LA57/CET; S16 brak NX; S17 firmware mapuje kod przejścia NX.
  Po każdym „skoku”: okno zawiera wyłącznie GetMemoryMap/ExitBootServices, 0 wywołań po udanym EBS, parametry
  (RDI/RSI/RSP/CR3/GDTR/IDTR/wejście z metadanych), stan CPU zgodny z R1B, GDT/TSS/IDT zdekodowane z żywych stron,
  mapa `KoncowaPoEbs` z kluczem EBS, GOP bez przywracania, `PrzyjmijKontraktNatywny` + `InicjalizujPMMZKontraktem`
  (produkcyjny `pmm.cpp`) rezerwują kod/stos/GDT/IDT/IST/pulę/kontrakt/MBI, zapisy wyłącznie we własnych zakresach.

Kampania mutacyjna (`narzedzia/brb/mutanty_4b.py`, limit 600 s, zabijanie grupy procesów; zamrożone źródła; raporty
`.brb-build/4b/mutanty-20261130-165607.txt` i `-171431.txt`): kontrola PRZEZYL (719/0); M1–M13, M15–M30 wykryte
asercjami (M2, M5, M26, M29 w pierwszym przebiegu sklasyfikowane jako SANITIZER — przyczyna: dzielenie przez zero
w samym teście S5 przy `krok == 0`; test poprawiony, ponowny przebieg: wykryte asercjami 100–147 FAIL); M14
równoważny (§1). Mutanty 4C: M17 strażnik bez kontroli puli, M18 EBS ze starym kluczem, M19 brak przebudowy przy
ponowieniu, M20 FreePages po pierwszej próbie, M21 usługa po udanym EBS, M22 brak rezerwacji kodu przejścia,
M23 zły adres wejścia, M24 zły wskaźnik kontraktu, M25 CR3 firmware zamiast przejścia, M26 IDT zapisywalna,
M27 zwolnienie IST przed oknem (czas życia), M28 licznik finalizacji bez zerowania, M29 bramka IDT DPL3,
M30 zły indeks IST dla #DF — wszystkie wykryte. SHA-256 jądra i źródeł niezmienione po kampanii.

## 12. Wyniki natywne QEMU/OVMF (EFI `11c626b0…`, 137728 B)

Środowisko: QEMU (TCG), OVMF 2024.02 `OVMF_CODE_4M.fd`, osobna kopia zmiennych na przebieg, S3 włączone, jeden QEMU
naraz, limity czasu, woluminy `fat:` tylko do odczytu, bez dysków zapisywalnych i bez GRUB w łańcuchu rozruchu.
Skrypty: `.brb-build/4c/warianty.sh`, `.brb-build/4c/akceptacja.sh`; wyniki: `.brb-build/4c/wyniki-wariantow.txt`,
`.brb-build/4c/akceptacja/wyniki.txt`; logi COM1: `.brb-build/qemu/4c-*/`.

**Warianty diagnostyczne 4C.1/4C.2 (q35 1G):**

| Wariant | Wynik (COM1) |
|---|---|
| 1 zatrzymanie po EBS | EBS przy 1. próbie, mapa `koncowa-po-EBS`, pakiet zweryfikowany po EBS — PASS |
| 2 prawdziwie nieaktualny MapKey | `proby_ebs=2 pobrania_mapy=2 odrzucenia_klucza=1`, sukces — PASS |
| 3 znacznik po CR3 | po CR3 0x3CA57000: stos (push/pop), kontrakt[0]=0x14B504D42 („BMPK”), CR0/CR4/EFER — PASS |
| 4 #UD | wektor 6, RIP w stronie kod-przejscia, CS=0x08 — PASS |
| 5 #PF strażnik IST | wektor 0xE, kod 0, CR2 = strona strażnika (0x3CA39000) — PASS |
| 6 #GP | wektor 0xD (adres niekanoniczny) — PASS |
| 7 zapis do strony RO (IDT) | wektor 0xE, kod 0x3 (P=1, W=1), CR2 = IDT — sprzętowe egzekwowanie WP/R — PASS |
| 8 pobranie z NX (stos) | wektor 0xE, kod 0x11 (P=1, I/D=1), RIP = CR2 = stos — sprzętowe NX — PASS |
| 9 #DF | wektor 8 (#GP przy nieobecnej bramce #GP → #NP → #DF, IST1) — PASS |
| 10 NMI | `inject-nmi` QMP → wektor 2 (IST2) — PASS |
| 11 udawane LA57 | odmowa przed EBS, BRB-E823, wycofanie, powrót EFI_UNSUPPORTED — PASS |
| 12 zawsze zły klucz | po poprawce licznika: `stan=terminalny proby_ebs=4` → zatrzymanie — PASS |

Żaden przebieg nie zakończył się resetem, potrójnym błędem ani niewyjaśnionym zawieszeniem; 0 wyjątków firmware.

**Macierz akceptacyjna (normalny EFI; profil produkcyjny: `-cpu max`, virtio-vga 1280x720, virtio-net/rng/input):**

| Konfiguracja | Wynik | Baza fizyczna obrazu | Kamienie milowe |
|---|---|---|---|
| pc 2G, tapety.pak (produkcyjny odpowiednik) | **pulpit** | 0x7CD40000 | wszystkie PASS |
| q35 1G, tapety.pak | **pulpit** | 0x3CC38000 | wszystkie PASS |
| q35 1G, profil minimalny (bez tapety.pak) | **pulpit** | 0x3CC3F000 | PASS (poza „moduł zwolniony” — brak modułu, zgodnie z profilem) |
| jądro bez metadanych BRBJADRO | BRB-E702, powrót (EFI_LOAD_ERROR) | — | PASS |
| odmowa przydziału puli tablic (R2-3) | BRB-E611, wycofanie 0/0 | — | PASS |
| kontrakt uszkodzony (4B-10) | BRB-E817, wycofanie 0/0 | — | PASS |
| kolizja tożsamości z oknem VA (4B-11) | BRB-E812, wycofanie 0/0 | — | PASS |
| tablice niższych poziomów poza TABLICE (4B-14) | BRB-E817, wycofanie 0/0 | — | PASS |
| limit prób EBS (4C-12) | terminalny po 4 próbach | — | PASS |

Interakcja: kliknięcie tabletu (QMP `input-send-event`) w przycisk Start otwiera menu Start
(`.brb-build/qemu/4c-akc-pc-2g-interakcja/ekran-interakcja.png`); pulpit z aplikacją Ring 3 „Diagnostyka systemu”
(stan: Sprawny, Błędy 0) — `ekran-koniec.png`. Klawisz `meta_l` nie otwiera menu (zachowanie jądra, nie BRB).

**Std VGA (bochs-runtime):** q35 1G z `-vga std` → KERNEL-PANIC „Loader nie utworzył procesu Menedżera Okien”
(`BUR FAIL magic=bad`). Identyczny wynik przez GRUB BIOS + std VGA z tym samym jądrem
(`.brb-build/4c/kontrola-grub-bios-stdvga/`) — wada jądra istniejąca wcześniej, poza zakresem 4C (niezwiązana z BRB).

## 13. Dowód relokacji fizycznej (część 17)

Monitor QEMU przy działającym pulpicie (`gva2gpa`, `info registers`):

| Konfiguracja | VA 0x100000 → | VA wejscie 0x11960A → | VA 0x2AE000 (.data) → | CR3 przejścia (BRB) | CR3 jądra po VMM |
|---|---|---|---|---|---|
| pc 2G | 0x7CD40000 | 0x7CD5960A | 0x7CEEE000 | 0x7CD00000 | 0x7D786000 |
| q35 1G | 0x3CC38000 | 0x3CC5160A | 0x3CDE6000 | 0x3CBF8000 | 0x3D67E000 |
| q35 1G minimalny | 0x3CC3F000 | 0x3CC5860A | 0x3CDED000 | 0x3CBFF000 | 0x3D685000 |

Trzy różne bazy fizyczne, ta sama baza wirtualna (0x100000), bez przetwarzania relokacji ELF i bez stałego
adresu. CR3 jądra leży w podkładzie obrazu (tablice VMM w .bss). Stan rejestrów przy pulpicie: CR0=0x80010033
(PG, WP), CR4=0x300668 (SMEP i SMAP włączone przez jądro), EFER=0xD01 (LME, LMA, NXE, SCE).

## 14. ACPI NVS (część 18)

Zrzuty `pmemsave` (maszyna zatrzymana): przed etapem R2 (potwierdzone logiem), po przygotowaniu (znacznik
„etap 4C” — przed EBS), po przejściu (znacznik `[WEJSCIE64]` — jądro po wejściu natywnym), przy pulpicie.
Zakresy = całe regiony ACPI NVS z mapy firmware.

| Maszyna | Zakresy (rozmiar) | Zmienione bajty: po przygotowaniu / po przejściu / pulpit |
|---|---|---|
| pc 2G | 0x800000 (32 KiB), 0x80B000 (4 KiB), 0x810000 (960 KiB), 0x7FB7F000 (512 KiB), 0x7FF78000 (544 KiB) | 0 / 0 / 0 dla każdego |
| q35 1G | 0x800000, 0x80B000, 0x810000, 0x3F77F000, 0x3FF78000 (jw.) | 0 / 0 / 0 dla każdego |

Zero zmian — także zmian legalnych po stronie firmware w tych etapach. Pamięć runtime firmware nie była
porównywana bajtowo (firmware może ją legalnie zmieniać); ochrona wynika z własności (żaden zasób BRB ani jądra
na NVS/runtime — finalizacja i PMM). Dowody 4A-R/R2/4B nienaruszone. Wynik dotyczy OVMF, nie sprzętu fizycznego.

## 15. W^X — przejście vs jądro po VMM (część 19)

**Przejście (tablice BRB, aktywne od CR3 do VMM jądra):** weryfikator R2 — W+X = 0, U = 0, aliasy = 0; egzekwowanie
sprzętowe potwierdzone w OVMF: zapis do strony tylko do odczytu → #PF kod 3 (CR0.WP = 1), pobranie instrukcji ze
strony NX → #PF kod 0x11 (EFER.NXE = 1), strona strażnika → #PF kod 0.

**Jądro po inicjalizacji VMM (pomiar `info tlb` przy pulpicie, pc 2G, `narzedzia/brb/analiza_wx.py`; flagi LIŚCI,
duże strony rozwinięte do 4 KiB):** 1 619 388 stron 4 KiB; **1 095 438 stron nadzorcy W+X**; 519 748 ramek
wykonywalnych z zapisywalnym aliasem w HHDM (0xFFFF800000000000 + PA); `.text` (302 strony), `.rodata` (127) i
`.data+.bss` (2766) — wszystkie RWX nadzorcy; 1254 strony użytkownika, żadna W+X. CR0.WP = 1, EFER.NXE = 1,
SMEP/SMAP włączone przez jądro. **Wniosek: pełne W^X jądra w czasie wykonania NIE jest egzekwowane** — VMM jądra
przywraca uprawnienia RWX i zapisywalne aliasy HHDM (blokada produkcyjna bez zmian; zalecany osobny kamień
milowy utwardzenia VMM). Faza 4C nie rozszerza się na utwardzanie VMM.

## 16. Izolacja Ring 3 i regresje hosta (części 20, 22)

Natywnie przez BRB (PA ≠ VA): aplikacje Ring 3 uruchomione („launched in Ring 3”), Menedżer Okien, pulpit, menu
Start; CR4.SMEP i CR4.SMAP włączone przez jądro; strony użytkownika bez W+X (§15). Testy hosta (ASan/UBSan):

| Polecenie | Wynik |
|---|---|
| `make test-brb-host` | 10998/0; ELF 48665/0; 4A 248/0; fuzzer ELF 200000 it. 0 naruszeń; fuzzer ładowania 20000 it. 0; walidator PE OK; mutacje PE 32, 0 przepuszczonych; obiekty: 0 nierozwiązanych |
| `make test-brb-4b` (4B + 4C) | 719/0 |
| `make test-brb-r2` | 333/0 |
| `make test-r1a-pamiec-host` | PASS=501 FAIL=0 |
| `make test-r1b-wejscie-host` | PASS=187 FAIL=0 |
| `make test-brb-jadro` (+ jądro R1B) | 23898/0 i 23906/0, zgodność pełna z readelf/objdump |
| `make test-bur-loader` | 17 zdanych, 0 oblanych |
| `make test-bur-v2-aslr-host` | PASS (zgodność BUR v1, walidator v2, relokator W^X, 10000 prób ASLR) |
| `make test-punkt-zwrotu-syscalla-host` | 34/0 |
| `make test-vmm-synchronizacja-host` | 10752/0 |
| `make test-vmm-zakres-host` | 113/0 |
| `make test-zakonczenie-procesu-host` | 4063/0 |
| `make test-stos-jadra` | **FAIL (istniejące wcześniej)**: 6 funkcji jądra/aplikacji > 6144 B ramki (menedżer zadań, zasobnik, virtio_blk, PSF, BSF, powłoka) — pliki nietknięte w 4C |

NOT RUN: `test-bws-abuse-qemu`, `test-bur-v2-qemu` (budują własne jądro testowe i ISO z GRUB — nie testują ścieżki
BRB; ryzyko miejsca na dysku). Uboczny skutek `test-stos-jadra`: zbudowano jądro w katalogu głównym
(`system_operacyjny.bin`, pliki ignorowane przez git) — SHA-256 identyczny z ELF R1B `0d0a143c…` (odtwarzalność);
pliki pozostawione (bez zgody nic nie jest usuwane).

## 17. Zachowanie przy błędach

- Przed pierwszą próbą EBS (stan CPU, środowisko, dostępność, wejście, błąd mapy/przebudowy/weryfikacji w pierwszej
  iteracji): kody BRB-E823..E827 (albo wcześniejsze E8nn/E6nn), pełne wycofanie (wszystkie zasoby zwolnione,
  tryb GOP przywrócony), powrót do firmware z deterministycznym statusem.
- Po pierwszej próbie EBS: wyłącznie GetMemoryMap/ExitBootServices; błąd = komunikat COM1 „BLAD TERMINALNY” i
  `cli; hlt` (bez sprzątania przez firmware, bez powrotu).
- Po przejściu: wyjątek przed IDT jądra → procedura BRB (COM1: wektor, kod, RIP, CS, RFLAGS, RSP, CR2, CR3) i `hlt`;
  błąd stanu/kontraktu w jądrze → `[WEJSCIE64] KRYTYCZNY BLAD` i `hlt` (kod jądra R1B).

## 18. Ograniczenia, blokady produkcyjne, zalecenia

- **Blokady produkcyjne (bez zmian):** pełne W^X jądra w czasie wykonania i zapisywalne aliasy HHDM (§15);
  sprzęt fizyczny i inne implementacje UEFI nietestowane; Secure Boot, podpis jądra/modułów (FNV-1a wyłącznie
  diagnostycznie), BRB.CFG, A/B, instalowany system — poza zakresem.
- Wada jądra std VGA/bochs (§12) — niezależna od BRB, do osobnej analizy.
- Odzyskiwanie zasobów ODZYSKIWALNY_ROZRUCHU (~300 KiB) nie jest zaimplementowane (rezerwacja stała — bezpieczne).
- Usługi runtime UEFI po przejściu nie są dostępne (poza zakresem).
- Zalecenia: (1) kamień milowy utwardzenia VMM (W^X jądra, usunięcie aliasów W HHDM obrazu, mapowanie sekcji wg
  uprawnień), (2) analiza wady bochs-runtime, (3) testy na sprzęcie fizycznym, (4) odzyskiwanie zasobów rozruchu
  po przełączeniu jądra na własne GDT/IDT/TSS, (5) dopiero potem Faza 5 (eksperymentalny obraz bez GRUB) — za zgodą.

## 19. Pliki Fazy 4C

Nowe: `rozruch/brb/wspolne/wyjscie_uslug.{h,cpp}`, `rozruch/brb/wspolne/srodowisko_przejscia.{h,cpp}`,
`rozruch/brb/uefi/przejscie_4c.{h,cpp}`, `testy/test_brb_4c.inc`, `testy/test_brb_4c_e2e.inc`,
`narzedzia/brb/analiza_wx.py`, `docs/brb/faza-4c-przekazanie-sterowania.md`.
Zmienione: `rozruch/brb/uefi/faza_4b.{h,cpp}` (ścieżka 4C, `straznik_zmapowany`), `rozruch/brb/uefi/efi_main.cpp`,
`rozruch/brb/uefi/program.{h,cpp}`, `rozruch/brb/uefi/uefi_typy.h` (ExitBootServices),
`rozruch/brb/wspolne/finalizacja_mapy.{h,cpp}` (`oznacz_mape_po_ebs`), `testy/test_brb_4b.cpp`,
`testy/test_brb_4b_e2e.inc` (rejestrator usług, EBS, test `zmapowany`), `Makefile` (źródła, `brb-uefi-diag-4b`,
`brb-uefi-test-4c`, `BRB_4B_TEST` 14/15 w opisie, zależności testu), `narzedzia/brb/uruchom_ovmf.py`,
`narzedzia/brb/mutanty_4b.py`, dokumenty BRB (§ niżej). Jądro, instalator, ISO, GRUB, `docs/brb/brb.zip` — bez zmian.
