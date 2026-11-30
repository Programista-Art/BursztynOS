# Faza 4C-D — diagnostyka jądra: dowody 4C-S, Ring 3, cykl życia procesów, wada bochs, ramki stosu

Status: **PASS** (zastrzeżenia: PCIDE NIE URUCHOMIONO, wydajność CZĘŚCIOWO). Faza 5 i Faza 4C-S2 NIE są rozpoczęte.

## 0. Punkt kontrolny

Ostatnia aktualizacja: 2026-11-30, faza zakończona (§11).

**Stan wyjściowy:** HEAD `3cd1201` (Faza 4C-S zatwierdzona przez właściciela), drzewo czyste. Artefakty zgodne:
jądro 4C-S ELF 14502728 B `317a1363…`, okrojone 9358640 B `b5bdb6bb…`; EFI 4C 137728 B `11c626b0…`; jądro R1B
okrojone `72ddb782…`. Wolne miejsce 546 MB, i-węzły 28 %. Narzędzia: GCC/G++ 13.3.0 (Ubuntu 13.3.0-6ubuntu2~24.04.1;
`x86_64-linux-gnu-g++` 13.3.0 = `CXX` Makefile), binutils 2.42 (as, ld, readelf, objdump), QEMU 8.2.2, Python 3.12.3.
`docs/brb/brb.zip` — usunięty celowo (nie dotyczy).

**Następny krok:** decyzja właściciela (4C-S2 albo Faza 5). Brak commitów.

## 1. Wada „BUR FAIL magic=bad” (std VGA) — przyczyna źródłowa USTALONA

**Wniosek:** wada **nie dotyczy** Bochs VGA, W^X ani PSF. Menedżer Okien jest obrazem **BUR v2** (`BUR\x02`, PIE,
ASLR). Loader (`jadro/fs/loader.cpp`, gałąź v2) losuje układ ASLR przez `entropia_pobierz_bajty` →
`bursztyn_krypto_wypelnij_losowe` (`jadro/bws/bezpieczenstwo.cpp`), który działa **fail-closed**: wymaga RDRAND
(CPUID.1:ECX[30]) albo urządzenia VirtIO-RNG. Domyślny CPU QEMU (`qemu64`) nie ma RDRAND, a profil „std VGA”
nie dołączał `virtio-rng-pci` → brak entropii → odmowa `reason=bur-v2-secure-entropy-or-layout-unavailable` →
panika „Loader nie utworzył procesu Menedżera Okien”. Profil „produkcyjny” (virtio-vga) zawsze miał `-cpu max`
i `virtio-rng-pci`, dlatego wyglądało to na zależność od karty graficznej.

**Mylący rekord:** `bur_formatuj_blad` interpretował nagłówek v2 według układu v1 → `magic=bad` (bajt 3 = 0x02,
nie 0), `text_off=0x70000001f` (to bajty v2 0x08..0x0F: `architektura=0x3E`, `abi=1`, `flagi=0x1F`). Rzeczywisty
powód był w polu `reason=` na końcu rekordu.

**Dowody (jedna zmienna naraz, BRB `11c626b0`, jądro 4C-S `b5bdb6bb`, q35 1G, S3; `.brb-build/4c-d/eksp-bochs.txt`):**

| # | Konfiguracja | Wynik |
|---|---|---|
| 1 | std VGA, CPU `qemu64`, bez virtio-rng | KERNEL-PANIC, `reason=bur-v2-secure-entropy-or-layout-unavailable` |
| 2 | std VGA, `-cpu max` (RDRAND), bez virtio-rng | **Pulpit gotowy**, backend `bochs-runtime` |
| 3 | std VGA, `qemu64`, **+ virtio-rng** | **Pulpit gotowy**, backend `bochs-runtime` |
| 4 | virtio-vga, `qemu64`, bez virtio-rng | KERNEL-PANIC (ten sam powód) — karta graficzna bez znaczenia |

Wariant diagnostyczny `BURSZTYN_DIAG_BUR_NAGLOWEK=1` (jądro `ef0ccb24…`, tylko `.brb-build/4c-d/jadro-diag-bur/`)
potwierdził, że pierwsze 16 B pliku w PSF są poprawne (`42 55 52 02 02 00 A0 00 3E 00 01 00 1F 00 00 00`) po
instalacji, po tapetach, po `ekran_inicjalizuj` i tuż przed uruchomieniem — **nie ma uszkodzenia bufora**,
więc śledzenie GDB/watchpoint nie było potrzebne.

**Poprawka (minimalna, bez osłabiania kontroli):**
1. `bur_formatuj_blad` rozpoznaje `BUR\x02` i wypisuje `magic=ok version=v2`, pola v2 (`v2_wersja`, `v2_flagi`,
   `text_off`, `text_size`) i `reason`; ścieżka v1 bez zmian.
2. `kernel.cpp` przed pierwszym procesem Ring 3 sprawdza dostawcę entropii i przy braku zatrzymuje start
   **jawnym** komunikatem „Brak bezpiecznego zrodla entropii (RDRAND albo VirtIO-RNG)…”. Polityka fail-closed
   bez zmian, bez słabego źródła zastępczego, bez wymuszania VirtIO-GPU.

**Regresja:** `testy/test_dzwieku_loader.cpp` (scenariusz rekordu v2) — loader z HEAD: `FAIL 521:
strstr(rec, "magic=ok version=v2")`; po poprawce: 35 scenariuszy, 11879867 sprawdzeń PASS (ASan+UBSan).
Natywnie z poprawionym jądrem (`c2c0d73f…`, `.brb-build/4c-d/popr-bochs.txt`): wiersze 2 i 3 — pulpit
(`bochs-runtime`); wiersze 1 i 4 — jawna panika entropii.

**Wymaganie sprzętowe (udokumentowane):** CPU z RDRAND albo VirtIO-RNG. Testy std VGA używają `-cpu max`.

## 2. Ramki stosu > 6144 B — NAPRAWIONE (próg bez zmian)

| Funkcja (przed) | Przed | Przyczyna | Poprawka | Po |
|---|---|---|---|---|
| `MenedzerZadan::ModelUrzadzen::zastosuj` (Ring 3) | 11824 B | lokalne `Dysk nd[8]`, `Siec ns_[8]` z historiami | tablice robocze jako pola instancji (obiekt okna na stercie procesu), zerowane per element | nie występuje w top (< 3072 B) |
| `Zasobnik::Kontroler::pobierz_liste` (WM, Ring 3) | 9312 B | lokalna kopia `BwsPowiadomieniaListaV1` (~9 KiB) + tymczasowy obiekt | odczyt BWS bezpośrednio do `dane.lista`, zerowanie w miejscu przy błędzie (semantyka bez zmian) | < 3072 B |
| `virtio_blk_stress_test` (jądro, tylko tryb testowy) | 8816 B | wchłonięta walidacja dysku testowego z `Storage::Table` (6164 B!) | `noinline` walidacji + `Storage::Table` na stercie (po inicjalizacji sterty, nigdy IRQ; brak pamięci = pominięcie kroku, fail-closed) | 2144 B (+1120 B walidacja) |
| `psf_przenies_twor_wynik` (jądro, syscall) | 8672 B | dwie migawki `wezel_indeksowy` (2×4096 B) do wycofania | migawki w jednej alokacji `kmalloc` z RAII; brak pamięci = `PSF_MOVE_PREPARE_FAILED` bez zmian stanu | < 3072 B |
| `BSF::examine` (Ring 3, katalog czcionek) | 7600 B | dwie wykluczające się gałęzie + wchłonięte `with_large_face` (katalogi tabel 776 B, `Face`, plasterki) | gałęzie jako `examine_caly_plik` / `examine_duzy_plik` (`noinline`), `with_large_face` `noinline`; logika bez zmian | 3168 / 4144 / 3632 B |
| `_start` powłoki (Ring 3) | 6896 B | `char linia[2048]` w ramce | bufor na stercie procesu (jak `g_linie`) | < 3072 B |

Bez globalnych współdzielonych buforów, bez sterty w IRQ i wczesnym starcie. Wynik `analiza_stosu.py`: 0 funkcji
> 6144 B, największa ramka 5536 B (`MenedzerZadan::Model::zastosuj`, ostrzeżenie), 39 ostrzeżeń > 3072 B
(`mapuj_jadro_z_routingiem` 4272 B bez zmian), pokrycie `.su` 100 %.

**Nieniszczący przepływ:** `audit-stos-jadra`/`test-stos-jadra` nie wykonują już `rm -f *.su *.o`; zamiast tego
`--sprawdz-swiezosc` (`.su` starszy od `.o` = błąd). Analizator uzupełniony o `wejscie64.o` (asm, R1B — wcześniej
fałszywy brak pokrycia). `testy/test_analiza_stosu.py` (izolowany `.stos-test/`): poprawny zestaw przyjęty;
**kontrola negatywna** — ramka 7000 B i `dynamic,bounded` 6200 B odrzucone; brak `.su` odrzucony; nieświeży `.su`
odrzucony; granica 6144 B przyjęta. `make test-stos-jadra` — PASS (uruchomiony dopiero po usunięciu `rm`).

**Testy regresji modułów:** nowy `test-psf-przenoszenie-host` (62/0: sukces, walidacja, wycofanie etapów 1–3 bajt
w bajt, fail-closed bez pamięci, brak wycieku); telemetria urządzeń 325/0; zasobnik 1468/0; BSF 12238/0;
zasoby BSF 16758/0; powłoka PASS; VirtIO PCI 189/0.

## 3. Sondy sprzętowe 4C-S — pełna lista (10/10)

Wariant `BURSZTYN_TEST_WX=1` (q35 1G, BRB; PA = baza podkładu + (VA − 0x100000)). Wektor 14 (#PF) we wszystkich
sondach z błędem; kod błędu: bit0 P, bit1 W, bit4 I/D.

| # | Sonda | Wynik | Kod | CR2 (VA) |
|---|---|---|---|---|
| 0 | wykonanie `.text` (kontrola, bez wyjątku) | OK | — | — |
| 1 | zapis `.text` (`sonda_wx_ofiara`) | #PF | 0x3 | 0x153A40 |
| 2 | zapis przez HHDM do ramki `.text` | #PF | 0x3 | 0xFFFF80003CC79A40 |
| 3 | zapis `.rodata` (`sonda_ro`) | #PF | 0x3 | 0x284000 |
| 4 | wykonanie `.data` (`sonda_dane`) | #PF | 0x11 | 0x52B1C0 |
| 5 | wykonanie sterty | #PF | 0x11 | 0x500000030 |
| 6 | wykonanie stosu | #PF | 0x11 | 0xA418A0 |
| 7 | odczyt NULL | #PF | 0x0 | 0x0 |
| 8 | odczyt niezmapowanego VA | #PF | 0x0 | 0x700000000000 |
| 9 | wykonanie przez HHDM ramki danych | #PF | 0x11 | 0xFFFF80003D0561C0 |

Powtórzone w 4C-D z nowym wariantem (`811d71fc…`): `[SONDA-WX] KONIEC ok=10 bledy=0`.

## 4. Bezpośredni test Ring 3 → strony nadzorcy — PASS

Izolowana aplikacja `testy/ring3_sonda/sonda_r3.cpp` (BUR v2, PIE, ASLR) budowana regułą
`testy/ring3_sonda/sonda.mk` wyłącznie do `.brb-build/4c-d/ring3/` (podmieniony `test_blob.o` tylko w jądrze
diagnostycznym `BURSZTYN_TEST_RING3_SONDY=1`; produkcyjne `test_blob.o`/`system_operacyjny.bin` nietknięte).
Jądro diagnostyczne po „Pulpit gotowy” instaluje 8 kopii (`sondaK.bur`, polityka pojedynczej instancji) i uruchamia
je jako `PZB_UZYTKOWNIK` bez praw, z argumentem `K:tryb:adres` wyliczonym w czasie działania. Log `[USER FAULT]`
uzupełniony (tylko wariant) o `err` i `cr2`. BRB `11c626b0`, q35 1G, profil produkcyjny.

| K | Próba z Ring 3 | Wynik | err | CR2 |
|---|---|---|---|---|
| 0 | kontrola: zapis własnych danych | normalne zakończenie, `WYNIK=OK` | — | — |
| 1 | odczyt `.text` jądra | proces zakończony, #PF | 0x5 (P,U) | 0x1AEE20 |
| 2 | zapis `.data` jądra (`diag_r3_cel_danych`) | proces zakończony, #PF | 0x7 (P,W,U) | 0x5B4660 |
| 3 | wykonanie `.text` jądra (`call`) | proces zakończony, #PF | 0x15 (P,U,I/D) | 0x1AEE20 |
| 4 | odczyt przez HHDM ramki `.text` | proces zakończony, #PF | 0x5 | 0xFFFF80003CD74E20 |
| 5 | zapis przez HHDM ramki `.data` | proces zakończony, #PF | 0x7 | 0xFFFF80003D17A660 |
| 6 | zapis `.rodata` jądra | proces zakończony, #PF | 0x7 | 0x255490 |
| 7 | odczyt sterty jądra (0x500000000) | proces zakończony, #PF | 0x5 | 0x500000000 |

Bit P=1 we wszystkich: strony są obecne, a blokuje je U/S=0 (nie brak mapowania). Brak paniki; Menedżer Okien,
Diagnostyka (autostart) i menu Start działają po 7 zakończeniach (`.brb-build/qemu/4cd-ring3/ekran-start-menu.png`).
Jądro produkcyjne nie zawiera ciągów `R3-SONDA`, `SONDA-WX`, `DIAG-BUR`, `err=0x` (sprawdzone `strings`).

## 5. Cykl życia procesów — PASS (bez wycieków)

Jądro produkcyjne 4C-D, BRB, q35 1G, profil produkcyjny. Log tworzenia przestrzeni uzupełniony o
`wolne_ramki=N` (PMM). 20 cykli: Start → Kalkulator → zamknięcie (×) przez QMP.

- utworzone 23, zniszczone 21, żywe 2 (Menedżer Okien, Diagnostyka) — zgodne z oczekiwaniem;
- `wolne_ramki` przy kolejnych uruchomieniach Kalkulatora: 200688, potem **200687 we wszystkich 19 kolejnych**
  (różnica 1 ramki po pierwszym cyklu = rozgrzanie pamięci podręcznej) → brak wycieku ramek i tablic;
- ramka korzenia CR3 jest ponownie używana (`0xD339000` ×20);
- audyt po cyklach: baza i żywe CR3 — W+X nadzorcy 0 B, alias kodu jądra 0 B, WP/NXE/SMEP/SMAP = 1.

**Poprawka narzędzia:** wybór żywych CR3 w `uruchom_ovmf.py` liczył zbiór unikalnych zniszczonych CR3, więc
ponownie użyty i znów żywy CR3 zostałby pominięty. Teraz decyduje ostatnie zdarzenie danego CR3.

## 6. Semantyka audytora i natywne kontrole negatywne — PASS

**Znaczenie liczników (`narzedzia/brb/audyt_tablic.py`):**
- „W+X nadzorca/użytkownik” — bajty VA, których **efektywne** prawa (W = iloczyn R/W wszystkich poziomów,
  U = iloczyn U/S, X = brak NX na każdym poziomie przy EFER.NXE=1) to jednocześnie zapis i wykonanie;
- „ramki wykonywalne nadzorcy” — ramki fizyczne osiągalne jako X przez dowolne VA nadzorcy (w 4C-S po
  utwardzeniu ≈ `.text` 1 245 184 B + nagłówek; **nie** „kod jądra” w sensie gigabajtów: przed 4C-S wartości
  ~4,3 GB dotyczyły wykonywalnego mapowania tożsamościowego całej RAM < 4 GiB, a rzeczywisty `.text` ma
  1 236 992 B);
- „alias kodu jądra” — przecięcie ramek wykonywalnych nadzorcy z ramkami zapisywalnymi przez **dowolne** VA;
- „alias kodu użytkownika” — ramki wykonywalne użytkownika z zapisywalnym aliasem nadzorcy (raport osobny, §8).

**Kontrole (wariant `BURSZTYN_TEST_WX=1`, mutacje wyłącznie testowe, wycofywane; synchronizacja audytu przez NMI):**

| Kontrola | Oczekiwane | Wynik |
|---|---|---|
| TLB T1: `ZmapujStrone64Sprawdzona` RW→RO, potem zapis | #PF 0x3 (brak nieaktualnej translacji) | OK |
| TLB T2 (czułość): zmiana liścia **bez** invlpg, potem zapis | zapis przechodzi (nieaktualna translacja) | przeszedł — test czuły |
| TLB T2: po invlpg zapis | #PF 0x3 | OK |
| mut1: liść `.text` W=1, PDE W=0 (baza) | W+X 0 B (efektywnie RO) | 0 B |
| mut2: liść `.text` W=1 (baza) | W+X nadzorcy 4096 B, alias 4096 B | 4096 / 4096 B |
| mut3: nowy proces po mutacji — audyt **jego** CR3 | odziedziczony liść wykryty: 4096 B | 4096 B |
| wycofanie (baza + klony) | 0 B | 0 B |

**Zastrzeżenie metodyczne (wykryte w 4C-D):** pierwsze uruchomienie z czasowym oknem (10 s) dało wyniki
przesunięte o jeden etap (audyt widział stan następnego etapu). Synchronizacja przez NMI (`--audyt-nmi`)
usunęła problem. Audyty 4C-S wyzwalane znacznikiem bez czekania jądra oznaczają więc stan „w chwili znacznika
**lub później**” (wnioski W+X = 0 pozostają ważne, bo wszystkie późniejsze stany też miały 0).
Natywny PCIDE: NIE URUCHOMIONO (TCG nie udostępnia PCID). NX firmware nie był wyłączany.

## 7. Własność zasobów rozruchu (~300 KiB) — UDOKUMENTOWANE (odzyskiwanie NIE zaimplementowane)

Rzeczywiste zakresy z przebiegu q35 1G (BRB `11c626b0`, log `[BRB] R2: przydzielono …`, wszystkie < 4 GiB,
`AllocateMaxAddress`). PMM jądra (`InicjalizujPMMZKontraktem`) rezerwuje każdy zakres kontraktu po PA przed
pierwszym przydziałem ramek.

| Zasób | Strony | Rozmiar | Rodzaj w kontrakcie | Ostatni użytkownik | Warunek bezpiecznego odzyskania |
|---|---|---|---|---|---|
| tablice stron przejścia | 64 | 256 KiB | TABLICE_STRON_ROZRUCHU | CR3 do pierwszego `mov cr3` w VMM jądra | po przełączeniu na tablice jądra i potwierdzeniu, że żaden CR3 (także zapisany w TSS/IST) ich nie wskazuje |
| stos przejścia | 4 | 16 KiB | ODZYSKIWALNY_ROZRUCHU | `wejscie_jadra64` do przełączenia stosu | po przejściu na stos jądra (pierwsze instrukcje `start_jadra`) |
| kod przejścia + procedury wyjątków BRB | 1 | 4 KiB | ODZYSKIWALNY_ROZRUCHU | IDT BRB do `InicjalizujIDT` | po `lidt` jądra |
| kontrakt natywny | 1 | 4 KiB | ODZYSKIWALNY_ROZRUCHU | `PrzyjmijKontraktNatywny` (kopia do `.bss`) | po skopiowaniu i walidacji kontraktu |
| GDT/TSS BRB | 1 | 4 KiB | ODZYSKIWALNY_ROZRUCHU | TR (pamięć podręczna deskryptora) do `ltr` jądra | po `lgdt`+`ltr` jądra |
| IDT BRB | 1 | 4 KiB | ODZYSKIWALNY_ROZRUCHU | do `lidt` jądra | po `lidt` jądra |
| stosy IST (+strażnicy) | 6 | 24 KiB | ODZYSKIWALNY_ROZRUCHU | NMI/#DF/#MC przez TSS BRB | po `ltr` jądra (TSS jądra ma własne IST) |
| **razem do odzyskania** | 78 | **312 KiB** | | | |
| informacje rozruchu (MBI) | 16 | 64 KiB | INFORMACJE_ROZRUCHU | konsumenci tagów (tapety, grafika, ACPI, …) | **trwałe** (nie odzyskiwać przed migracją konsumentów na kopię) |
| bufor mapy firmware, obszar roboczy | 4+4 | 32 KiB | — (nie w kontrakcie) | BRB przed EBS | po EBS zwykły RAM (już dostępny dla PMM) |

Stan: rezerwacja stała, bezpieczna (nic aktywnego nie wraca do puli). Koszt: 312 KiB z ~1 GiB (0,03 %).
Odzyskiwanie wymaga jawnego punktu w jądrze po `ltr`/`lidt`/VMM i testu, że żadna z tych stron nie jest
mapowana w żadnym CR3 — poza zakresem 4C-D (propozycja na fazę późniejszą).

## 8. Regresje hosta i mutanty — PASS

Źródła zamrożone, jądro-kandydat `.brb-build/4c-d/jadro-v2` (ELF `25134453…`, okrojone 9367184 B `e237399a…`).
Wszystkie cele: kod wyjścia 0 (`.brb-build/4c-d/regresje/`).

| Cel | Wynik |
|---|---|
| test-4cs-wx-host (ELF 4C-D) | 124/0 |
| test-brb-host | OK |
| test-brb-r2 | 333/0 |
| test-brb-4b | 719/0 |
| test-r1a-pamiec-host | 507/0 |
| test-r1b-wejscie-host | 201/0 |
| test-brb-jadro (domyślne i jądro 4C-D) | OK / OK |
| test-bur-loader | PASS |
| test-bur-v2-aslr-host | PASS (10 000 prób układu) |
| test-punkt-zwrotu-syscalla-host | 34/0 |
| test-vmm-synchronizacja-host | 10752/0 |
| test-vmm-zakres-host | 113/0 |
| test-zakonczenie-procesu-host | 4063/0 |
| test-stos-jadra (nieniszczący) | PASS, 0 ramek > 6144 B, kontrola negatywna PASS |
| test-psf-przenoszenie-host (nowy) | 62/0 |
| test-dzwieku-repair (regresja rekordu BUR v2) | PASS (ASan+UBSan) |
| telemetria / zasobnik / BSF / zasoby BSF / powłoka / VirtIO PCI | 325/0, 1468/0, 12238/0, 16758/0, PASS, 189/0 |
| mutanty 4C-S S1–S12 | 12/12 wykrytych, kontrola przeżyła |

Mutanty 4B M1–M30 NIE powtórzone: `rozruch/brb` i `obraz_jadra.h` bez zmian w 4C-D (wynik 4C-S obowiązuje).

## 9. Wydajność R1B vs jądro utwardzone — CZĘŚCIOWO (informacyjnie)

Bez dedykowanego, kontrolowanego pomiaru (TCG na obciążonym hoście, VirtualBox). Telemetria z istniejących
przebiegów pc 2G: `kernel_ready` przed utwardzeniem 3,89–4,23 s, po 4C-S 3,73–3,86 s; `delta_us` do pulpitu
w tej samej konfiguracji waha się 0,6–3,0 s. Różnice mieszczą się w szumie — brak podstaw do wniosku o regresji
lub zysku.

## 10. Akceptacja natywna — PASS

Jądro `jadro-v2` (okrojone `e237399a…`), BRB EFI `11c626b0`, S3 włączone, jeden QEMU naraz
(`.brb-build/4c-d/akceptacja.sh`, wyniki `.brb-build/4c-d/akceptacja/wyniki.txt`). Audyty: przejście BRB, po VMM,
po planiście, pulpit (baza + do 8 żywych CR3 procesów).

| Konfiguracja | Pulpit | Start / Kalkulator / Notatnik + klawiatura, mysz | W+X nadzorcy | alias kodu jądra | NVS |
|---|---|---|---|---|---|
| BRB pc 2G, virtio-vga | tak | tak | 0 B wszędzie | 0 B wszędzie | 0 zmienionych bajtów (5 zakresów × 3 etapy) |
| BRB q35 1G, virtio-vga | tak | tak | 0 B | 0 B | 0 (5 × 3) |
| BRB q35 1G, **std Bochs VGA** (`-cpu max`) | tak, `bochs-runtime` | tak | 0 B | 0 B | 0 (3 zakresy, koniec) |
| BRB profil minimalny (bez tapet) | tak | tak | 0 B | 0 B | — |
| GRUB BIOS, **std Bochs VGA** (1920×1080) | tak, `bochs-runtime` | tak (przebieg 2, akcje niezależne od rozdzielczości) | 0 B | 0 B | — |
| GRUB BIOS, virtio-vga | tak | tak | 0 B | 0 B | — |

Uwagi:
- Profil z tapetami = przebiegi pc 2G / q35 1G (moduł `tapety.pak`, zwolniony do PMM — kamień PASS).
- Profil minimalny: kamień „moduł zwolniony do PMM” nie dotyczy (brak modułu; tak samo w akceptacji 4C).
- Dodatkowy przebieg „produkcyjny BRB bez `tapety.pak`”: BRB odmawia kontrolowanie (`BRB-E804`, moduł wymagany,
  powrót do firmware) — zachowanie zgodne z projektem (przypadek negatywny), nie wada jądra.
- GRUB BIOS std, przebieg 1: kliknięcia harnessu skalowane do 1280×720 trafiały w inne pozycje menu przy
  1920×1080 (otwarto „Kontrolki 2”); przebieg 2 z akcjami niezależnymi od rozdzielczości (Start + wyszukiwanie
  z klawiatury) — Kalkulator i Notatnik PASS.
- Alias kodu użytkownika (raport informacyjny, §8 propozycji 4C-S2): 188 416–385 024 B na proces, **zawsze**
  w równych częściach przez HHDM i przez mapowanie tożsamościowe < 4 GiB (np. `HHDM=385024 B,
  tozsamosc<4GiB=385024 B`), nigdy przez VA użytkownika ani inne VA nadzorcy.
- Natywny PCIDE: NIE URUCHOMIONO (TCG bez PCID).

## 11. Ocena końcowa fazy 4C-D

| Część | Status |
|---|---|
| 2–4 stan wyjściowy, miejsce, narzędzia | PASS (miejsce: 546 → ~330 MB, bez BLOCKED) |
| 5 sondy 10/10 + bezpośredni test Ring 3 | PASS |
| 6 cykl życia procesów (20 cykli, bilans ramek) | PASS |
| 7 semantyka audytora, kontrole negatywne (poziomy nadrzędne, klon, invlpg) | PASS; PCIDE NIE URUCHOMIONO |
| 8–10 wada „BUR FAIL magic=bad” | PASS — przyczyna: brak bezpiecznej entropii (RDRAND/VirtIO-RNG), nie Bochs; poprawka diagnostyki + jawny komunikat, regresja |
| 11–13 ramki stosu, nieniszczący test | PASS — 6/6 naprawionych, próg 6144 B bez zmian |
| 14 aliasy kodu użytkownika | PROPOSED (`propozycja-4c-s2-aliasy-kodu-uzytkownika.md`), bez implementacji |
| 15 zasoby rozruchu | UDOKUMENTOWANE (312 KiB, odzyskiwanie nie zaimplementowane) |
| 16 wydajność | CZĘŚCIOWO (informacyjnie, w granicach szumu TCG) |
| 17 regresje hosta + mutanty | PASS |
| 18 akceptacja natywna | PASS |

**Status fazy: PASS** (z zastrzeżeniami: PCIDE NIE URUCHOMIONO, wydajność CZĘŚCIOWO). System nie jest gotowy
do produkcji. Faza 4C-S2 i Faza 5 NIE są rozpoczęte — wymagają zgody właściciela.
