# Faza 4C-S — bezpieczeństwo VMM jądra: W^X w czasie wykonania i ochrona aliasów fizycznych

Status: **PASS** (W^X jądra w czasie wykonania i ochrona aliasów fizycznych CPU — QEMU/OVMF i GRUB BIOS).
Faza 5 NIE jest rozpoczęta.

## 0. Punkt kontrolny

Ostatnia aktualizacja: 2026-11-30.

**Stan wyjściowy:** HEAD `cb86fcf` + niezatwierdzona praca 4C (zachowana). EFI 4C `11c626b0…` (137728 B, kopia:
`.brb-build/4c/pliki/brb-x64-11c626b0-4c-zaakceptowany.efi`), jądro R1B `72ddb782…` (nietknięte,
`.brb-build/r1b/produkcyjne/`). Wolne miejsce: 750 MB. `docs/brb/brb.zip` — usunięty celowo przez właściciela
(nie dotyczy).

**Zrobione:**
- pomiar bazowy uprawnień EFEKTYWNYCH (nowy audytor `narzedzia/brb/audyt_tablic.py` przez `uruchom_ovmf.py`),
- polityka w `jadro/mm/obraz_jadra.h` (uprawnienia segmentów w oknie, tożsamość/HHDM z NX, brak zapisywalnych
  aliasów ramek kodu i `.rodata`, centralna `zastosuj_polityke_mapowania`), `jadro/mm/vmm.cpp` (planista z NX,
  HHDM 4 KiB nad podkładem obrazu, budżet PT HHDM 24, polityka w `mapuj_strone_wewnetrznie`, dziennik CR3 przestrzeni),
- testy: R1A 507/0, R1B 201/0, nowy `make test-4cs-wx-host` 124/0,
- jądro utwardzone v1 (`.brb-build/4c-s/jadro-v1`, ELF `99ec56d8…`): pulpit przez BRB (pc 2G), audyt: W+X nadzorcy
  0 B, alias kodu jądra 0 B (jądro, pulpit, 2 procesy).

**Stan końcowy (2026-11-30):** jądro 4C-S `.brb-build/4c-s/jadro/` — ELF `317a1363…`, okrojone `b5bdb6bb…`
(okrojone 9358640 B — `.bss` nie zajmuje miejsca w pliku; ELF 14502728 B); wariant testowy sond `.brb-build/4c-s/jadro-test-wx/` `641b738f…`; EFI BRB bez
zmian `11c626b0…`; wariant BRB 4C nr 13 (rejestry). Wyniki §6–§12. **Następny krok:** brak — oczekiwanie na decyzję
właściciela (Faza 5 NIE rozpoczęta).

## 1. Pomiar bazowy i znaczenie dawnych liczników (część 5)

Raport 4C (`analiza_wx.py`, `info tlb` QEMU) liczył **flagi liści** rozwinięte do stron 4 KiB: „1 095 438 stron W+X”
= liczba stron 4 KiB (VA) z liściem W i bez NX — nie unikalne ramki i bez uprawnień wyższych poziomów; „519 748
aliasów” = ramki 4 KiB wykonywalne przez jeden VA i zapisywalne przez inny VA (też według flag liści). Nowy audytor
`narzedzia/brb/audyt_tablic.py` przechodzi tablice gościa od CR3 (`xp` QEMU) i liczy uprawnienia **efektywne**
(W i U = iloczyn poziomów przy CR0.WP=1, wykonanie = brak NX na każdym poziomie przy EFER.NXE=1), raportuje
**bajty i zakresy** (nie strony), przecięcia zbiorów ramek fizycznych, segmenty obrazu, HHDM nad podkładem.

Bazowo (jądro R1B `72ddb782…`, BRB 4C, pc 2G, `.brb-build/qemu/4cs-baza-pc-2g/`):

| Kamień milowy | CR3 | W+X nadzorcy | zapisywalny alias ramek kodu nadzorcy | HHDM nad obrazem |
|---|---|---|---|---|
| tablice przejścia BRB | 0x7CD00000 | 0 B | 0 B | brak |
| po VMM jądra | 0x7D786000 | 4 313 595 904 B (tożsamość 0–4 GiB + okno) | 4 281 987 072 B | 13 090 816 B RW+NX |
| po planiście / pulpit | 0x7D786000 | 4 485 185 536 / 4 487 741 440 B (+ okna dynamiczne: 0x120000000, 0x130000000, 0x200000000 PSF, 0x500000000 sterta, 0xC000000000, 0xFFFF900000000000) | 4 281 987 072 B | jw. |

Segmenty obrazu bazowo: `.boot`, `.text`, `.rodata`, `.data+.bss` — wszystkie RWX nadzorcy.

## 2. Polityka uprawnień jądra (część 6)

| Obszar | Uprawnienia efektywne (po VMM) | Gdzie egzekwowane |
|---|---|---|
| `.text` (kod, w tym procedury wyjątków, wejścia syscall/IRQ — jeden segment RX) | R+X, nadzorca, bez W | okno obrazu: `flagi_strony_bazowej` (segment) |
| `.boot`, `.rodata` | R, NX, nadzorca | okno obrazu |
| `.data`, `.bss` (w tym statyczne tablice stron, stos startowy, GDT/IDT/TSS jądra) | RW, NX, nadzorca | okno obrazu |
| sterta jądra, stosy jądra, okna dynamiczne (PSF, MMIO, bufory) | RW/R, NX, nadzorca | `zastosuj_polityke_mapowania` (każde mapowanie dynamiczne) |
| tożsamość < 4 GiB (RAM, ACPI, MMIO; APIC z PWT\|PCD) | RW, NX, nadzorca (bez W dla ramek obrazu RO) | `zbuduj_dolne_4gib` (liście 2 MiB / 4 KiB) |
| HHDM (Direct-Map) | RW, NX; ramki `.text`/`.boot`/`.rodata` podkładu: R, NX | `flagi_hhdm_ramki` (podkład obrazu stronami 4 KiB) |
| strona 0 (NULL) | niezmapowana | plan dolnych 4 GiB |
| strony użytkownika | W ⇒ NX; X tylko na prośbę loadera; nigdy ramki obrazu | `zastosuj_polityke_mapowania` + `mapowanie_uzytkownika_dozwolone` |

GDT/IDT/TSS jądra leżą w `.data`/`.bss` (zapisywalne: CPU ustawia bity accessed/busy). Niezmiennik przejściowy:
procedury wyjątków BRB (strona kod-przejscia) po VMM jądra są w tożsamości RW+NX — dopuszczalne, bo jądro ładuje
własne GDT/TSS (`kernel.cpp` `InicjalizujGDT`) i IDT (`InicjalizujIDT`) PRZED `InicjalizujVMM`.
Wyjątki od polityki: brak (żadne mapowanie nadzorcy nie jest W+X; żadna ramka wykonywalna nadzorcy nie ma
zapisywalnego aliasu). Ramki kodu UŻYTKOWNIKA mają zapisywalny alias nadzorcy (tożsamość/HHDM) — loader zapisuje kod
aplikacji; raportowane osobno (§7), W^X fizyczne systemu NIE jest deklarowane.

## 3. Segmenty ELF i granice stron (część 7)

| Segment PT_LOAD | VA | Rozmiar w pamięci | Flagi ELF | Sekcje |
|---|---|---|---|---|
| 0 | 0x100000 | 0x90 | R | `.boot` (nagłówek MB2, metadane BRBJADRO) |
| 1 | 0x101000 | 0x12D870 (R1B) / 0x12DCC0 (4C-S) | R E | `.text` (kod 32/64-bit boot.S, wejscie64, przerwania, syscall, ring3) |
| 2 | 0x22F000 | 0x7EE50 | R | `.rodata` |
| 3 | 0x2AE000 | 0xACDD10 / 0xAD9D10 | RW | `.data` (+init/fini_array), `.bss` (stos startowy, tablice VMM) |

Skrypt linkera (`jadro/arch/linker.ld`) już wyrównuje każdą sekcję do 4 KiB (`ALIGN(BOOT_PAGE_SIZE_4K)`) — żadne dwie
sekcje o różnych uprawnieniach nie dzielą strony; zmiana linkera NIE była potrzebna. Uprawnienia segmentów trafiają
do zwalidowanego `ObrazJadra::Uklad` (kontrakt natywny albo symbole linkera dla MB2; `zbuduj_uklad` odrzuca segment
W+X i segmenty niewyrównane). Zapisy do `.rodata` w czasie działania: nie wykryto (rozruch do pulpitu i sondy).
`.bss` urósł o 48 KiB (12 dodatkowych tablic PT HHDM).

## 4. Implementacja (części 8–11)

- **Dolne 4 GiB (`zbuduj_dolne_4gib`):** region 2 MiB przecinający okno obrazu jest ZAWSZE tablicą 4 KiB (także
  ścieżka MB2, gdzie wcześniej powstawały liście 2 MiB RWX); liście okna dostają uprawnienia segmentu; tożsamość
  (liście 2 MiB i 4 KiB) — RW+NX z zachowaniem PWT|PCD dla APIC; strona NULL niezmapowana; dziura aliasu podkładu
  (R1A) bez zmian. Wyczerpanie puli PT = fail-closed (start zatrzymany).
- **HHDM:** region 2 MiB przecinający podkład obrazu — tablica 4 KiB z `flagi_hhdm_ramki` (ramki `.boot/.text/.rodata`
  R+NX, `.data/.bss` RW+NX), pozostałe regiony bez zmian (2 MiB RW+NX, wyłącznie RAM potwierdzony przez PMM).
- **Mapowania dynamiczne:** jedna reguła w `mapuj_strone_wewnetrznie` (przez nią przechodzą `ZmapujStrone*`,
  sterowniki MMIO, sterta, okna PSF, loader BUR, pamięć współdzielona): nadzorca ⇒ NX; użytkownik + W ⇒ NX; zapis do
  ramki obrazu bez ZAPIS ⇒ odmowa; brak układu przy zapisie ⇒ odmowa. Loader BUR nadal mapuje kod aplikacji R+X
  (użytkownik) i dane RW+NX (bez zmian semantyki).
- **Dzielenie dużych stron w czasie działania (`rozbij_strone_2m/1g`):** zachowuje flagi (w tym NX, PCD/PWT, PAT
  bit 12 → bit 7), nowa tablica jest podpinana dopiero po pełnym wypełnieniu (brak stanu częściowego), translacja
  identyczna (stare wpisy TLB pozostają poprawne). Przy błędzie tłumaczenia adresu nowej tablicy wpis nie jest
  zmieniany (tablica nie jest zwalniana — znany drobny wyciek, bez wpływu na bezpieczeństwo).
- **Przestrzenie procesów:** `sklonuj_hierarchie` kopiuje liście i duże strony z flagami z przestrzeni BAZOWEJ
  (utwardzonej przed pierwszym procesem) — dziedziczenie polityki; audyt natywny żywych przestrzeni (§6).
- **DMA:** ochrona stron CPU NIE chroni przed zapisem DMA urządzeń (brak IOMMU/VT-d w tej fazie) — W^X nie dotyczy DMA.

## 5. TLB (część 13)

Tablice VMM są budowane przed załadowaniem CR3 (brak nieaktualnych wpisów z tych tablic). Jądro nie używa PCID
(CR4.PCIDE=0) ani stron globalnych (CR4.PGE=0 przy pulpicie: CR4=0x300668), więc `mov cr3` przy przełączaniu
przestrzeni unieważnia cały TLB. Zmiana pojedynczego liścia: `invlpg` (`uniewaznij_tlb`). Przejście BRB: PGE
1→0→1 usuwa globalne wpisy firmware (SDM 4.10.4.1), PCIDE 1→0 unieważnia wszystko. Przyszłe SMP: wymagane
shootdowny IPI przy każdej redukcji uprawnień / zmianie PA (poza zakresem).

## 6. Pomiary po utwardzeniu — natywnie przez BRB (jądro 4C-S `b5bdb6bb…`, EFI 4C `11c626b0…`)

Skrypt: `.brb-build/4c-s/akceptacja.sh`; wyniki: `.brb-build/4c-s/akceptacja/wyniki.txt`, audyty:
`.brb-build/qemu/4cs-akc-*/audyt-*.txt`. Wszystkie konfiguracje: S3 włączone, profil produkcyjny (virtio-gpu).

| Konfiguracja | Pulpit | Przejście BRB | Po VMM | Po planiście | Pulpit (CR3 jądra) | Żywe przestrzenie procesów |
|---|---|---|---|---|---|---|
| pc 2G + tapety, Start → Kalkulator, Notatnik (klawiatura) | PASS | W+X 0, alias 0 | 0 / 0 | 0 / 0 | 0 / 0 | 4 przestrzenie: W+X 0, alias kodu jądra 0 |
| q35 1G + tapety, Start → Kalkulator | PASS | 0 / 0 | 0 / 0 | 0 / 0 | 0 / 0 | 3: 0 / 0 |
| q35 1G profil minimalny | PASS | 0 / 0 | 0 / 0 | 0 / 0 | 0 / 0 | 2: 0 / 0 |

(„W+X / alias” = bajty W+X nadzorcy / bajty zapisywalnego aliasu ramek kodu nadzorcy; W+X użytkownika = 0 B wszędzie.)
Segmenty w każdej przestrzeni: `.boot` R-S, `.text` RXS (1 236 992 B — jedyne ramki wykonywalne nadzorcy), `.rodata`
R-S, `.data+.bss` W-S; HHDM nad podkładem: 1 761 280 B R+NX, 11 378 688 B RW+NX; inne aliasy podkładu: 0 B; strona
NULL niezmapowana. CR0.WP=1, EFER.NXE=1, CR4.SMEP=1, CR4.SMAP=1 we wszystkich kamieniach. Ramki kodu użytkownika
mają zapisywalny alias nadzorcy (188–385 KiB na proces — tożsamość/HHDM, wymagane przez loader) — osobna pozycja.
Przemieszczenie: bazy fizyczne obrazu (monitor `gva2gpa 0x100000`) — pc 2G 0x7CD34000, q35 1G 0x3CC3C000, q35
profil minimalny 0x3CC2C000 — przy stałym VA 0x100000. Kamienie milowe: wszystkie PASS (profil minimalny: „moduł zwolniony” nieobecny — brak
modułu, zgodnie z profilem). NVS: 0 zmienionych bajtów na 10 zakresach × 3 etapy (po przygotowaniu, po przejściu,
pulpit).

## 7. Sprzętowe egzekwowanie (część 16) — wariant `BURSZTYN_TEST_WX=1` (`641b738f…`, tylko test)

Sondy po inicjalizacji VMM i sterty (jądro przez BRB, q35 1G); hak w `idt.cpp` rejestruje wyjątek i wznawia od
etykiety; cele zapisu są obiektami ofiarnymi (funkcja w `.text`, strona w `.rodata.sonda_wx`); cele skoku zawierają
`jmp *%rax` (brak wyjątku ⇒ FAIL, nie zawieszenie).

| Sonda | Wektor | Kod błędu | CR2 | Wynik |
|---|---|---|---|---|
| wykonanie `.text` | — | — | — | OK (brak wyjątku) |
| zapis do `.text` | 14 | 0x3 (P, W) | adres ofiary | OK |
| zapis przez HHDM do ramki `.text` | 14 | 0x3 | 0xFFFF8000_3CC79A40 | OK |
| zapis do `.rodata` | 14 | 0x3 | adres strony ofiarnej | OK |
| wykonanie z `.data` | 14 | 0x11 (P, I/D) | adres | OK |
| wykonanie ze sterty jądra | 14 | 0x11 | 0x500000030 | OK |
| wykonanie ze stosu jądra | 14 | 0x11 | adres stosu | OK |
| odczyt strony NULL | 14 | 0x0 | 0x0 | OK |
| odczyt niezmapowanego VA | 14 | 0x0 | 0x700000000000 | OK |
| wykonanie przez HHDM ramki danych | 14 | 0x11 | 0xFFFF8000_3D0561C0 | OK |

Wynik: 10/10. Dostęp Ring 3 do ramek jądra: NOT RUN natywnie (dedykowany test QEMU buduje osobne jądro i ISO z GRUB);
pokrycie: audyt U efektywnego (0 stron jądra dostępnych z Ring 3), SMEP/SMAP, testy hosta (§9). Jądro normalne nie
zawiera sond (0 wystąpień `SONDA-WX`, budowa normalna odtwarza `b5bdb6bb…` bit w bit).

## 8. Ścieżka legacy (GRUB BIOS) i ścieżka przejścia rejestrów

GRUB BIOS (fixture ISO `.brb-build/4c-s/fixture-bios`, tylko odczyt, pc 2G, virtio-vga): pulpit, kamienie PASS, audyt
przy pulpicie: W+X nadzorcy 0 B, alias kodu jądra 0 B, 2 przestrzenie procesów 0/0, HHDM nad obrazem R+NX/RW+NX.
Okres przejściowy legacy: od `_start` (boot.S, tablice startowe — tożsamość 0–4 GiB RWX) do `InicjalizujVMM` uprawnienia
NIE są W^X (ścieżka natywna BRB: W^X od przejścia). Niebezpieczna ścieżka GRUB UEFI (NVS pod obrazem) — nadal
nieakceptowalna, nie testowana jako rozwiązanie.
Przejście BRB z pełnym planem rejestrów (wariant 4C nr 13: po EBS CR4.PGE=1, CR0.WP=0): plan PGE-flush=1, WP=1, jądro
przyjęło stan i doszło do pulpitu (CR0=0x80010033 po wejściu). CR4.PCIDE→0: NOT RUN natywnie (CPUID QEMU TCG bez
PCID w tym profilu) — tylko test hosta; EFER.NXE→1 przed CR3: tylko test hosta (natywne wyłączenie NXE przy tablicach
firmware z NX byłoby niebezpieczne). Pobranie instrukcji ze strony NX w przejściu: wariant 4C nr 8 (Faza 4C) —
wektor 14, kod 0x11, CR2 = RIP = strona stosu, procedura BRB, kontrolowane zatrzymanie.

## 9. Testy hosta (część 15) i regresje (część 22)

Wszystkie z ASan/UBSan i `-Werror`; logi `.brb-build/4c-s/regresje/`; 0 raportów sanitizerów.

| Polecenie | Wynik |
|---|---|
| `make test-4cs-wx-host` (nowy) | 124/0 — segmenty i kombinacje (W+X, wspólna strona, PA niewyrównany odrzucone), ramki obrazu przy 4 bazach (0x100000 MB2, 0x2005000, 0x3CA97000, 0x7CD34000): HHDM/zapis/tożsamość, granice i przepełnienie, podział regionów 2 MiB, PWT\|PCD+NX, strona NULL, wyczerpanie puli, polityka dynamiczna (9 przypadków + wyczerpująco każda ramka × nadzorca/użytkownik × R/W), analiza efektywna `PP::analizuj` (W+X 0, aliasy 0; kontrole negatywne: stary HHDM i dane wykonywalne wykryte), PT_LOAD ELF jądra 4C-S |
| `make test-r1a-pamiec-host` | 507/0 (zaktualizowane oczekiwania: okno zawsze PT 4 KiB z uprawnieniami segmentów, NX tożsamości) |
| `make test-r1b-wejscie-host` | 201/0 (test D: przestrzeń jądra W+X 0 / aliasy 0 dla 3 baz + kontrole negatywne) |
| `make test-brb-4b` (4B + 4C) | 719/0 |
| `make test-brb-host` | 10998/0; ELF 48665/0; 4A 248/0; fuzzer ELF 200000 it. 0 naruszeń; fuzzer ładowania 20000 it. 0; PE OK; mutacje PE 32 / 0 przepuszczonych; obiekty 0 nierozwiązanych |
| `make test-brb-r2` | 333/0 |
| `make test-brb-jadro` (R1B i jądro 4C-S) | 23898/0 i 23906/0, zgodność pełna |
| `make test-bur-loader` / `test-bur-v2-aslr-host` | 17 zdanych / PASS (W^X relokatora, 10000 prób ASLR) |
| `make test-punkt-zwrotu-syscalla-host`, `test-vmm-synchronizacja-host`, `test-vmm-zakres-host`, `test-zakonczenie-procesu-host` | 34/0, 10752/0, 113/0, 4063/0 |
| `make test-stos-jadra` | **NOT RUN** — przepis `audit-stos-jadra` wykonuje `rm -f *.o *.su` w katalogu głównym (usunięcie plików bez zgody). Zamiast tego analizator uruchomiony tylko do odczytu na bieżących `.su`: **FAIL istniejące wcześniej**, te same 6 funkcji (§11) |
| `test-bws-abuse-qemu`, `test-bur-v2-qemu` | NOT RUN — budują osobne jądro testowe i ISO z GRUB (miejsce na dysku, nie testują ścieżki BRB) |

## 10. Mutacje (część 17)

Zestaw 4C-S (`mutanty_4b.py --zestaw 4cs`, testy 4C-S + R1A + R1B, limit 600 s, grupy procesów, kopie w katalogu
tymczasowym; raport `.brb-build/4c-s/mutanty-4cs.txt`): kontrola PRZEZYL (124/0, 507/0, 201/0); wykryte asercjami:
S1 dane jądra bez NX (16 FAIL), S2 kod zapisywalny (17), S3 HHDM zapisywalny nad kodem (11), S4 zapisywalny alias
`.rodata` (10), S5 brak strony strażnika NULL (11), S6 wspólny liść 2 MiB nad oknem — zły podział (35), S7 zła
translacja fizyczna okna (9), S8 mapowanie dynamiczne nadzorcy wykonywalne (8), S9 brak kontroli ramek przy
mapowaniu (5), S10 tożsamość wykonywalna (15), S11 liść 2 MiB bez NX (17), S12 brak planu PGE w przejściu BRB
(test-brb-4b, 1). SHA-256 jądra i źródeł niezmienione. Nie mutowalne na hoście (kod `vmm.cpp` nie kompiluje się poza
jądrem): brak uprawnienia nadzorcy na wyższym poziomie, brak dziedziczenia w `sklonuj_hierarchie`, `invlpg` — pokryte
audytem natywnym (U efektywne = 0 dla stron jądra, polityka identyczna w każdej przestrzeni procesu). Zestaw 4B:
kontrola po zmianach skryptu — PRZEZYL 719/0; mutanty 4B nie powtarzane (kod BRB zmieniony wyłącznie w gałęzi
testowej `BRB_TEST_4C == 13`; normalny EFI bit w bit niezmieniony).

## 11. Koszt, stos, bochs, zasoby rozruchu (części 20, 21)

- **Pamięć tablic:** `.bss` +48 KiB (12 dodatkowych statycznych PT HHDM); ścieżka MB2: +6 PT (24 KiB) dla okna
  (wcześniej liście 2 MiB); ścieżka natywna: liczba PT okna bez zmian (8); HHDM nad podkładem: ~7 PT 4 KiB zamiast
  liści 2 MiB. Wydajność: więcej wpisów TLB 4 KiB dla obrazu (~13 MiB) i podkładu w HHDM — brak zauważalnego wpływu
  na rozruch i pulpit w QEMU (pomiaru wydajności nie wykonywano: NOT RUN).
- **Stos (istniejące wcześniej, bez zmian):** 6 funkcji > 6144 B: `MenedzerZadan::ModelUrzadzen::zastosuj` 11824 B,
  `Zasobnik::Kontroler::pobierz_liste` 9312 B, `virtio_blk_stress_test` 8816 B, `psf_przenies_twor_wynik` 8672 B,
  `BSF::examine` 7600 B, powłoka `_start` 6896 B. `mapuj_jadro_z_routingiem` 4272 B — identycznie jak przed 4C-S.
- **Bochs (istniejące wcześniej, bez zmian):** jądro 4C-S przez BRB, q35 1G, std VGA → ten sam `BUR FAIL magic=bad`
  i KERNEL-PANIC; brak #PF — W^X nie zmienia ani nie ujawnia tej wady (`.brb-build/qemu/4cs-bochs-q35/`).
- **Zasoby rozruchu (~300 KiB):** wszystkie zakresy kontraktu ODZYSKIWALNY_ROZRUCHU/TABLICE są rezerwowane przez PMM
  na stałe przed zwykłym przydziałem (test e2e 4C: `zajete()` dla kodu/stosu/GDT/IDT/IST/puli/kontraktu); nie mogą
  zostać przydzielone, gdy aktywne. Po VMM jądra przestają być używane (GDT/IDT/TSS jądra ładowane wcześniej).
  Odzyskiwanie — odroczone (brak niespójności własności).

## 12. Pozostałe ryzyka i blokady

- DMA: brak IOMMU — urządzenia mogą zapisywać dowolną pamięć (W^X dotyczy wyłącznie dostępu CPU).
- Ramki kodu użytkownika mają zapisywalny alias nadzorcy (tożsamość/HHDM) — W^X fizyczne całego systemu NIE jest
  deklarowane; ochrona Ring 3 opiera się na U/S, SMEP/SMAP i W^X stron użytkownika.
- Okres startowy legacy (boot.S → VMM) bez W^X; natywny BRB — W^X od przejścia.
- Dynamiczne mapowania nadzorcy zawsze NX — jeśli w przyszłości potrzebny będzie kod wykonywalny poza `.text`
  (np. JIT), wymagany osobny, jawnie zaprojektowany mechanizm.
- SMP/shootdowny, testy na sprzęcie fizycznym, Secure Boot / podpisy, Ring 3 test natywny przez BRB — poza zakresem.
- Brak testu wydajności; nie twierdzimy, że system jest bezpieczny wyłącznie dzięki W^X.
