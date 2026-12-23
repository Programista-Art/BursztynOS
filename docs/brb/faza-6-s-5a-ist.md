# Faza 6-S.5a-IST — ochrona stosów awaryjnych IST i korekta stron strażnika

Data: 2026-12-09. Gałąź `feature/bootloader`, HEAD `8c1a6dcf134ba2c959ed6a1f5ec65b620ec78bc3` (= origin), zmiany
**niezatwierdzone** w drzewie roboczym (bez commitów, bez gałęzi).

## 0. Status

| Pozycja | Status |
|---|---|
| Implementacja | **ZAKOŃCZONA** (drzewo robocze, niezatwierdzona) |
| Weryfikacja hostowa | **PASS** (test 918/0, mutacje 34 wykryte + 4 równoważne / 0 przeżyłych, regresje PASS, budowa, audyt stosu, W^X ELF, R1B) |
| Weryfikacja natywna | **NOT RUN** (QEMU/KVM/TCG nieuruchamiane — poza zakresem tego etapu) |
| Ustalenie IST z KVM-2 | **korekta oczekująca na potwierdzenie natywne** (KVM-3) |
| 6-S.5a / ZT-12 | **NIEZAMKNIĘTE** |
| Niezależny audyt mapowań fizycznych | **nierozwiązany** |
| 6-S.5a-AUD | **oczekuje** |
| Referencyjny TCG | **BLOCKED** |
| Faza 6-R | **PARTIAL** |
| Pełna Faza 8 | **NOT IMPLEMENTED** |
| Gotowość produkcyjna | **UNCONFIRMED** |

HOST PASS NIE JEST NATIVE PASS. Nic w tym raporcie nie potwierdza zachowania sprzętu.

## 1. Stan wyjściowy (zweryfikowany, nie z pamięci)

- `git rev-parse HEAD` = `8c1a6dcf…` = `origin/feature/bootloader`; drzewo czyste na starcie.
- `git diff b2033989..HEAD` obejmował wyłącznie dokumentację i narzędzia — produkcyjny ELF `20fdd5e7…`
  (`.brb-build/6s5a-nat/prod/prod-6s5a-nat.elf`) był więc źródłowo zgodny z HEAD.
- Migawka dowodów: `.brb-build/6s5a-ist/6s5a-nat-przed.sha256` — 12 460 plików `.brb-build/6s5a-nat/`
  (obciążenie `ist-dowody-przed-2`). Pierwsza próba (`…-przed-proba1-BLOCKED.sha256`, 11 926 linii) została
  przerwana przez strażnika — `sha256sum` zapełnił page cache. Zachowano ją bez zmian.
- Przeczytano raporty: `faza-6-s-5a-akceptacja-hostowa.md`, `faza-6-s-5a-akceptacja-natywna.md` i
  `faza-6-s-5a-akceptacja-natywna-kvm2.md`.

## 2. Rekonstrukcja defektu ze źródeł (FAKTY)

### 2.1 Gdzie były stosy awaryjne

`jadro/arch/tss.cpp` (stan HEAD) definiował w anonimowej przestrzeni nazw trzy statyczne tablice:

```cpp
alignas(WYROWNANIE_STOSU_IST) uint8_t stos_ist_double_fault[ROZMIAR_STOSU_IST];   // 32 KiB, wyr. 4 KiB
alignas(...) uint8_t stos_ist_nmi[...];
alignas(...) uint8_t stos_ist_machine_check[...];
```

Wszystkie trzy leżą w `.bss` obrazu jądra, czyli w dolnej połowie, w oknie obrazu. Podkład fizyczny to ramki
obrazu, wyznaczone przez kontrakt pamięci z BRB albo przez symbole MB2. Nie pochodzą z PMM jako osobne
przydziały.

Rzeczywisty układ w produkcyjnym ELF HEAD (`nm -S -C prod-6s5a-nat.elf`):

| Symbol | VA | Rozmiar |
|---|---|---|
| `globalny_tss` | 0xa47000 | 0x68 |
| `stos_ist_machine_check` | 0xa48000 | 0x8000 |
| `stos_ist_nmi` | 0xa50000 | 0x8000 |
| `stos_ist_double_fault` | 0xa58000 | 0x8000 |

Tablice przylegają do siebie bez żadnej przerwy. Przepełnienie #DF (IST1) wchodzi w szczyt stosu NMI.
Przepełnienie NMI wchodzi w szczyt stosu #MC. Przepełnienie #MC o więcej niż ~4 KiB schodzi do strony
0xa47000, w której leży **sam TSS**, a w nim RSP0 i wpisy IST.

### 2.2 Dlaczego „guard page” nie działała

`stos_jadra.cpp:98-104` (HEAD):

```cpp
uint8_t* ist_df_baza = tss_pobierz_ist_df_baza();
if (ist_df_baza) {
    (void)VmmOdmapujStroneJadra(ist_df_baza);
    *reinterpret_cast<uint64_t*>(ist_df_baza + ROZMIAR_GUARD_PAGE_BAJTY) = KERNEL_STACK_CANARY;
}
```

- `VmmOdmapujStroneJadra` (`vmm.cpp:3079`) zaczyna się od
  `if (!adres_strony_poprawny(va) || va_w_oknie_obrazu(va)) return nullptr;`. `va_w_oknie_obrazu` zwraca
  prawdę dla każdej strony okna obrazu: to celowa ochrona R1A/4C-S, która zakazuje zmiany mapowań obrazu.
  Odmowa jest więc **zgodna z projektem VMM**.
- Wynik rzutowano na `(void)` — odmowa przechodziła bez śladu.
- Kanarek był zapisywany pod `baza + 4 KiB`, czyli w stronę, którą uważano za nową dolną granicę stosu. Ta
  strona nadal była zwykłą, zapisywalną pamięcią.
- NMI i #MC nie miały **żadnej** próby utworzenia strażnika.
- Komentarz w `idt.cpp:788` („IST1 (awaryjny stos z wlasnym guard page)”) opisywał stan, który nie istniał.

### 2.3 Inne zignorowane wyniki ochrony stosu (FAKTY)

- `stos_jadra_inicjalizuj` ignorował wynik `stos_jadra_przydziel(0, …)` (slot PID 0).
- `stos_jadra_inicjalizuj` zwalniał ramkę próbnego odmapowania gałęzi PML4 tylko wtedy, gdy odmapowanie się
  udało. Przy porażce ramka zostawała zmapowana pod `BAZA+4K` (wyciek), a start szedł dalej.
- `stos_jadra_zwolnij` zwalnia ramkę tylko po udanym odmapowaniu i ignoruje porażkę odmapowania (wyciek zamiast
  użycia po zwolnieniu). Bez zmian — zachowanie bezpieczne.
- `stos_jadra_przydziel` sprawdza wszystkie wyniki i wycofuje się poprawnie. Bez zmian.

### 2.4 Rozróżnienie: stosy IST przejścia BRB a stosy IST jądra

- **BRB (Faza 4C.2):** `faza_4b.cpp:929`, `ist_szczyty[i] = ist_pa + (2i+2)·4K`. Sześć stron z puli zasobów
  `StosyIst`: strona parzysta to strażnik (niezmapowany, sprawdzany przez `straznik_zmapowany`, `:730`),
  nieparzysta to 4 KiB stosu. Tożsamość RW, czas życia `ZYCIE_DO_PRZELACZENIA_CR3`. Te stosy mają poprawnych
  strażników i działają tylko do `ltr` jądra. **Defekt ich nie dotyczy.**
- **Jądro:** stosy z §2.1, aktywne od `zaladuj_tss(0x28)` w `kernel.cpp:3487`, czyli przed `InicjalizujIDT` i
  `InicjalizujVMM`. **Defekt dotyczy wyłącznie ich.**

### 2.5 Granice dowodu KVM-2 (nie przeceniać)

KVM-2 pokazał **pośrednio**, że strona 0xa2b000 (wariant diagnostyczny v2) jest obecna. Dowodem była liczba
liści okna obrazu: 6640 = 2 × 3320 w obu korzeniach, przy K0 i K3. Sama ramka strażnika (0x7da35000) wynika z
układu; jej flagi to S i NX, zapis niepotwierdzony; jej alias HHDM jest obecny. **Nie przechwycono TR, TSS
IST ani surowych PTE** — błąd parsera adaptera. Rekonstrukcja z §2.2 jest dowodem **źródłowym** i nie zależy
od tych danych. Jest z nimi zgodna.

## 3. Audyt stosów awaryjnych (stan HEAD → stan po zmianie)

Wspólne dla wszystkich trzech wektorów:

- bramki są typu 0xE, DPL0, selektor 0x08 (`idt.cpp:787-799`);
- TSS jest jeden, pod selektorem 0x28, z limitem 103, IOPB 104 i bez mapy portów;
- TR ładuje `zaladuj_tss`, który sprawdza go przez `str`;
- stub wejścia `przerwania.S` buduje ramkę 0xB0 B, wyrównuje RSP do 16 (`andq $-16`) i woła
  `WspolnaObslugaPrzerwan`;
- dla wektorów 2/8/18 `wyjatek_izoluj_proces` zwraca **zawsze fałsz** (`wyjatek_uzytkownika.h:7`). Każde
  wejście kończy się więc w `panic_wyjatek` i zatrzymaniem. Na stosie IST nie ma ani przełączenia kontekstu,
  ani zakończenia procesu.

| | #DF (wektor 8) | NMI (wektor 2) | #MC (wektor 18) |
|---|---|---|---|
| Pole IST bramki | 1 | 2 | 3 |
| Wpis TSS (offset) | ist1 (0x24) | ist2 (0x2C) | ist3 (0x34) |
| **HEAD:** VA | 0xa58000–0xa60000 (.bss) | 0xa50000–0xa58000 | 0xa48000–0xa50000 |
| **HEAD:** strażnik | brak (próba odrzucona, wynik zignorowany) | brak | brak; poniżej strona TSS |
| **HEAD:** uprawnienia | RW NX S (segment danych obrazu) | jw. | jw. |
| **Nowy:** VA stosu | 0xFFFF940000201000–…209000 | 0xFFFF940000211000–…219000 | 0xFFFF940000221000–…229000 |
| **Nowy:** strażnik dolny / górny | …200000 / …209000 (P=0) | …210000 / …219000 | …220000 / …229000 |
| **Nowy:** wypełnienie slotu P=0 | …20A000–…210000 | …21A000–…220000 | …22A000–…230000 |
| Pojemność | 32 KiB (bez zmian) | 32 KiB | 32 KiB |
| Szczyt (TSS) | 0xFFFF940000209000 (wyr. 4K ⇒ 16) | …219000 | …229000 |
| Podkład | 8 ramek PMM (`ZaalokujRamke`) | 8 ramek PMM | 8 ramek PMM |
| Uprawnienia efektywne (wymagane i weryfikowane) | P=1, U=0, W=1, NX=1, liść 4K, PA = własna ramka | jw. | jw. |
| Widoczność | PML4[296] — wspólny wpis górnej połowy wszystkich CR3 | jw. | jw. |
| Kanarek | `KERNEL_STACK_CANARY` na dnie i znak wodny 0xCC | jw. | jw. |
| Życie / własność | od `stos_jadra_inicjalizuj` do końca życia jądra; ramki nigdy niezwalniane | jw. | jw. |

Kolejność inicjalizacji:

1. `inicjalizuj_tss` publikuje stosy `.bss` (rozruchowe).
2. `ltr`.
3. IDT.
4. VMM (CR3 bazy).
5. Sterta.
6. `stos_jadra_inicjalizuj`: gałąź PML4[296] → **przygotowanie i publikacja chronionych stosów** → slot PID 0.
7. ACPI/HPET, później pierwsze procesy.

Nieużywane wpisy IST4..IST7 = 0; żadna bramka ich nie wskazuje.

## 4. Architektura

| Opcja | Ocena |
|---|---|
| **A. Dedykowane mapowania w istniejącym regionie nadzorcy** (`stos_jadra`, 0xFFFF940000000000) | **WYBRANA.** Region jest zarezerwowany (`ZarezerwowaneVA::STOSY_JADRA_BAZA`, osobny slot PML4 górnej połowy, wspólny dla wszystkich CR3 — W4/W8). Mapowanie idzie istniejącym `VmmMapujNowaStroneJadra`, czyli centralną polityką W1 (nadzorca ⇒ NX, brak zapisu w ramkach obrazu, `RamkiKodu`). Nie ma wyjątku dla obrazu, linker się nie zmienia, nie powstaje nowy alokator stosów. Prawdziwi strażnicy P=0. |
| B. Ten sam podkład `.bss` z aliasami VA | Odrzucona. Alias zapisywalny ramek obrazu to dokładnie to, przed czym bronią R1A i 4C-S2 (`ramka_dopuszcza_zapis` dopuszcza zapis dla `.bss`, ale strażnik nadal byłby niemożliwy w oknie obrazu). Ramki stosu miałyby dwa zapisywalne mapowania (okno i alias), a przepełnienie przez alias i tak nie trafiałoby w strażnika okna. Nic nie zyskuje względem A. |
| C. Wąski wyjątek dla strażnika w obrazie | Odrzucona. Osłabia niezmiennik „okno obrazu niemodyfikowalne” (`va_w_oknie_obrazu`), zostawia sąsiedztwo stosów i TSS w `.bss`, a wymagałaby zmian linkera, żeby rozdzielić tablice stronami. |

Zmiana linkera: **niepotrzebna i niewykonana**.

## 5. Implementacja (dokładne zmiany)

| Plik | Zmiana |
|---|---|
| `jadro/mm/stosy_awaryjne.h` (**nowy**, czysty) | Układ slotu (64 KiB: strażnik 4K, stos 32K, strażnik 4K, wypełnienie P=0) i `uklad_poprawny`: wyrównanie, kanoniczność, górna połowa, przepełnienie arytmetyki, zakres dozwolony, rozłączność ze slotami PID, okno obrazu, szczyty wyr. 16. Dalej `przygotuj` (transakcyjne: kontrola zajętości całego regionu we wszystkich korzeniach → ramki → mapowania → weryfikacja efektywna w **każdym** korzeniu → kanarek i znak wodny), `wycofaj` (ramka wraca do PMM wyłącznie po odmapowaniu zwracającym dokładnie tę ramkę, w przeciwnym razie zostaje zatrzymana), `opublikuj` (tylko stan kompletny, kanarki, zapis i odczyt zwrotny każdego wpisu) oraz `straznik_dla_adresu`. |
| `jadro/arch/tss.cpp` | `tss_publikuj_ist(n, szczyt)`: walidacja (n ∈ 1..3, kanoniczny, wyr. 16), `cli` i jeden 64-bitowy `movq` w polu ISTn, odczyt zwrotny, przywrócenie IF. `tss_ist_szczyt` i `tss_ist_podstawa` czytają **bieżący** stan TSS zamiast tablic. Usunięto `tss_pobierz_ist_df_baza`. `static_assert`: rozmiar chronionego stosu = rozmiar stosu rozruchowego. Tablice `.bss` zostają jako stosy rozruchowe i nigdy nie są zwalniane. |
| `jadro/mm/stos_jadra.cpp` | `OpsStosowAwaryjnych` (PMM, VMM, TSS) i `stosy_awaryjne_zainstaluj()`. Wymaga aktywnego CR3 bazy i kompletnej listy korzeni. Na COM1 zapisuje dowód dla KVM-3. Usunięto nieskuteczną próbę odmapowania `.bss`. Wynik próbnego odmapowania gałęzi i `stos_jadra_przydziel(0)` jest teraz sprawdzany (fail-closed, bez zwalniania ramki, która mogła zostać zmapowana). `stos_klasyfikuj_rsp` rozpoznaje RSP w stronie strażnika opublikowanego stosu IST. `static_assert`: sloty PID nie zachodzą na region, a region leży w jednym slocie PML4. |
| `jadro/mm/stos_jadra.h` | `BAZA_STOSOW_AWARYJNYCH = BAZA_STOSOW_JADRA + 2 MiB` (drugi wpis PD), `KONIEC_REGIONU_STOSOW_JADRA`. |
| `jadro/mm/vmm.cpp`, `pamiec.h` | Wyłącznie **odczyt**: `VmmDiagEfektywneMapowanie` (surowe wpisy wszystkich poziomów; U i W jako AND, NX jako OR; strona duża) oraz `VmmDiagKorzenie` (baza i żywe klony z rejestru). Żadna polityka VMM nie została zmieniona. |
| `testy/test_6s5a_ist_host.cpp` (**nowy**) | Test hosta (§8). |
| `narzedzia/brb/mutanty_6s5a_ist.py`, `narzedzia/brb/lancuch_ist_6s5a.py` (**nowe**) | Kampania mutacyjna (§9) i analiza łańcucha IST (§11). |

Bez zmian: linker, `idt.cpp`, `przerwania.S`, bootloader i BRB, HHDM, audytor, PMM, scheduler, Tarcza, PZB,
instalator, aktualizacje.

Ślad różnicy: `git diff --stat` daje 5 plików, +276/−35, do tego 4 nowe pliki. SHA-256 źródeł drzewa
roboczego:

| SHA-256 | Plik |
|---|---|
| `67a42a58…a160d7` | `stosy_awaryjne.h` |
| `624252b8…ceb47e2f3` | `tss.cpp` |
| `d15260cc…bd9da2a` | `stos_jadra.cpp` |
| `49d30b64…0f71` | `stos_jadra.h` |
| `7165d9e5…aad` | `vmm.cpp` |
| `91f61dd8…774f` | `pamiec.h` |
| `1edc14df…bf88` | test |

Pełne wartości: `.brb-build/6s5a-ist/prod-nakladka.sha256`.

## 6. Przejście w czasie rozruchu i obsługa błędów

- Wpis ISTn zmienia się wyłącznie ze **starego, poprawnego** stosu (`.bss`) na **nowy, kompletny** stos:
  zmapowany, zweryfikowany we wszystkich korzeniach, z kanarkiem. Nie ma chwili, w której wpis wskazuje stos
  częściowy.
- Atomowość względem NMI i #MC, których `cli` nie maskuje: TSS jest wyrównany do 64 B (`alignas(64)`; ELF:
  `globalny_tss` = 0xa48000). IST1..3 zajmują 0x24..0x3B, więc każdy wpis leży w pierwszej linii cache.
  Kompilator emituje jeden zapis `mov %rsi,(%rax)` (`.brb-build/6s5a-ist/prod/tss_publikuj_ist.asm`).
  Niewyrównany 8-bajtowy dostęp mieszczący się w jednej linii cache jest atomowy (Intel SDM t. 3A §9.1.1).
  To fakt architektoniczny; zachowanie na konkretnym CPU potwierdzi dopiero KVM-3.
- Jeden CPU. NMI w trakcie publikacji używa starego albo nowego stosu i oba są poprawne. Stare stosy nigdy
  nie są zwalniane, więc nie ma użycia po zwolnieniu nawet wtedy, gdy handler działa na starym stosie.
- Błąd przygotowania: pełne wycofanie, TSS nietknięty, `stos_jadra_inicjalizuj` zwraca fałsz, a
  `kernel.cpp:3581` zatrzymuje start z komunikatem (fail-closed). Nie ma cichego powrotu do stosów `.bss` jako
  stanu „działającego”.
- Błąd publikacji, czyli odczyt zwrotny różny od szczytu: brak wycofania (sprzęt mógł już przyjąć wpis),
  ramki zostają zmapowane i zatrzymane, start zostaje zatrzymany.
- Wyciek zamiast zwolnienia: jeśli wycofanie nie odmapuje strony albo zwróci obcą ramkę, ramka **nie** wraca
  do PMM (`ramki_zatrzymane`).
- Okno ryzyka (FAKT, nie zmieniony): od `ltr` do `stos_jadra_inicjalizuj` jądro działa na stosach `.bss` bez
  strażników, tak jak dotąd. Przepełnienie IST w tym oknie pozostaje niewykrywane. Zamknięcie go wymagałoby
  stosów przed VMM, a więc zmian linkera albo kontraktu BRB — poza zakresem.

## 7. Własność, synchronizacja, narzut

- Ramki: 24 z `ZaalokujRamke` w momencie inicjalizacji, przed pierwszym procesem. Własność trwała, bez
  zwalniania i bez współdzielenia z mapowaniem użytkownika. Każda ramka PMM ma alias HHDM (S, RW, NX) — tak
  samo jak stosy PID. Ten alias nie jest dostępny dla Ring 3.
- Tablice: region stosów awaryjnych leży w drugim wpisie PD gałęzi PML4[296] (slot PID zajmuje wpis 0).
  Spodziewana jest **1 nowa PT**. Gałąź PML4/PDP/PD istnieje już przez `stos_jadra_inicjalizuj`.
  Przewidywany narzut runtime to 25 ramek = 100 KiB. Wartość mierzy linia COM1
  `[IST] wolne_ramki_przed/po` — **potwierdzenie natywne: NOT RUN**.
- Synchronizacja: górna połowa jest współdzielona przez wartość wpisu PML4 (W4), a
  `zapewnij_slot_jadra_vmm` gwarantuje wpis w bazie. Klony tworzone później dziedziczą wpis 296. Przygotowanie
  sprawdza wszystkie korzenie z rejestru; w chwili inicjalizacji jest to sama baza (0 klonów — warunek
  `VmmDiagLiczbaPrzestrzeni()+1 == liczba`).
- Statycznie: `.text` +5600 B, `.rodata` +960 B, `.bss` +256 B (`g_stosy_awaryjne` 224 B). Obraz urósł o
  **1 stronę**: `__kernel_end` 0xd98000 → 0xd99000. Tablice `.bss` (96 KiB) zostają jako stosy rozruchowe —
  zgodnie z zakazem odzyskiwania podkładu.

## 8. Testy hosta (ASan/UBSan, `g++-13`)

`testy/test_6s5a_ist_host.cpp` — wynik **918 OK / 0 błędów** (`.brb-build/6s5a-ist/host/ist-host-6.log`;
wcześniejsze przebiegi 1–5 zachowane).

Test uruchamia **produkcyjny** kod:

- `stosy_awaryjne.h`;
- politykę `ObrazJadra::zastosuj_polityke_mapowania` i `okno_przecina` (NX w modelu pochodzi z polityki, a nie
  z modelu);
- stałe `stos_jadra.h`.

Model zastępuje wyłącznie tablice stron, PMM i TSS. Wartości oczekiwane są literałami, niezależnymi od
nagłówka.

| Grupa | Pokrycie |
|---|---|
| A | stałe produkcyjne; adresy, szczyty, podstawy i strażnicy liczone niezależnie; IST 1/2/3; pojemność 8 stron; rozłączność; klasyfikacja strażników |
| B | sukces w bazie i 2 klonach współdzielących; P/!U/W/NX/4K i własna ramka w każdym korzeniu; strażnicy i wypełnienie P=0; 24 unikalne ramki i 1 PT; kanarek i znak wodny; brak zapisu poza stosem; TSS nietknięty przed publikacją; po publikacji DF/NMI/MC = szczyty; brak zwolnień; odrzucone powtórzenia; widoczność w klonie utworzonym później |
| C | odrzucenie układu **przed alokacją**: 0, niewyrównany, dolna połowa, niekanoniczny, przepełnienie (także zawinięcie w obrębie slotu), nakładanie na sloty PID, poza regionem, okno obrazu, brak układu obrazu, zakres odwrócony, granice, brak korzeni, stan niespójny |
| D | kolizja z istniejącym mapowaniem: strażnik, stos, wypełnienie, mapowanie tylko w klonie |
| E / E2 | brak ramki po 0..23 przydziałach i ramka niewyrównana: pełne zwolnienie, zero mapowań, TSS nietknięty, czysta ponowna próba |
| F | odmowa VMM po 0..23 mapowaniach: odmapowanie i zwolnienie wszystkich ramek, 0 zwolnień ramki zmapowanej |
| G | nieudane odmapowanie przy wycofaniu (odmowa lub obca ramka): ramki zatrzymane, 0 zwolnień ramki zmapowanej |
| H | odrzucenie liścia z U, braku NX, PDE tylko do odczytu, obcej ramki, strony dużej, zmapowanego strażnika górnego i dolnego (współbieżny maper), klona bez synchronizacji; dopuszczenie U w PDE przy liściu S (semantyka AND); CPU bez NX |
| I | publikacja: bez przygotowania, uszkodzony kanarek (stare stosy zostają), odmowa zapisu k-tego wpisu (wcześniejsze wskazują stosy kompletne, brak zwolnień), niezgodny odczyt zwrotny |

**Czego host nie weryfikuje:**

- rzeczywistych tablic stron i bitów sprzętowych;
- atomowości zapisu TSS względem NMI;
- tego, że CPU faktycznie przełącza się na nowe szczyty;
- tego, że przepełnienie trafia w strażnika (#PF → #DF);
- działania kodu łączącego `stos_jadra.cpp`/`tss.cpp` (sprawdzona tylko składnia i budowa);
- liczby nowych tablic stron;
- zachowania przy pierwszym NMI po publikacji.

Wszystko to należy do KVM-3.

## 9. Kampania mutacyjna (`narzedzia/brb/mutanty_6s5a_ist.py`)

Liczy się wyłącznie wykrycie wyroczni testu: kod 1 i co najmniej jedna linia `FAIL`. Przerwanie przez
sanitizer i błąd kompilacji nie są wykryciem.

- **Kampania 1** (`.brb-build/6s5a-ist/mutanty-1/`, zachowana, **nieudana**): 28 wykrytych, 4 niekompilujące
  się, 1 przez sanitizer (M13), 2 przeżyłe (M14d, M30).
  - Mutanty M11, M12, M15 i M27 zostawiały nieużyte parametry, co przy `-Werror` daje błąd kompilacji.
    Przepisano je na `&& false`.
  - M13 był wykryty tylko przez UBSan (indeks poza tablicą w teście), więc test poprawiono.
- **Kampania 2** (`mutanty-2/`, zachowana): M14d przeżył. Powód: kontrola mieszczenia strażników w slocie
  maskuje przepełnienie, poza zawinięciem w pierwszych 40 KiB slotu. Dodano przypadek 0xFFFFFFFFFFFEB000.
- **Kampania 3** (`mutanty-3/`, **końcowa**): oryginał PASS; **34 wykryte**, **4 równoważne**, 0 przeżyłych,
  0 nieważnych.

| Wymagany mutant | Id | Wynik |
|---|---|---|
| mapowanie strażnika | M01 | wykryty |
| usunięcie NX | M02 | wykryty |
| dostęp użytkownika | M03 | wykryty |
| zły szczyt | M04, M04b | wykryty |
| zły indeks IST | M05, M05b | wykryty |
| off-by-one strona | M06 | wykryty |
| ignorowany błąd mapowania | M07 | wykryty |
| publikacja niekompletnego stosu | M08, M08b | wykryty |
| zwolnienie zmapowanej ramki | M09 | wykryty |
| brak synchronizacji | M10, M10b | wykryty |
| dopuszczenie nakładania | M11 | wykryty |
| brak kontroli obrazu | M12 | wykryty |
| mniejsza pojemność | M13 | wykryty |
| adres niewyrównany / niepoprawny | M14, M14b–e | wykryty |
| brak kontroli własności ramki | M15 | wykryty |
| dodatkowe (nowe ścieżki błędów): zajętość, odczyt zwrotny, wyciek, brak wycofania alokacji, strażnik dolny i górny, strona duża, tylko do odczytu, ramka niewyrównana, brak kanarka, klasyfikacja strażnika | M16–M21, M23–M27 | wykryte |

Mutanty równoważne, z uzasadnieniem indywidualnym (pełny tekst w `mutanty-3/wyniki.json`):

- **M22** (usunięcie kontroli wyrównania szczytu do 16) — szczyt = region + i·64K + 36K, a region jest
  wcześniej wymuszony jako wyrównany do 4 KiB. Warunek nie może być prawdziwy.
- **M28** (zignorowanie wyniku `publikuj_ist`) — odczyt zwrotny wykonuje się zawsze, a `tss_publikuj_ist`
  zwraca fałsz tylko bez zapisu. Wynik jest taki sam, BLAD_PUBLIKACJI. M17 dowodzi, że odczyt jest
  sprawdzany.
- **M29** (`wycofaj` nie zeruje flagi) — `wycofaj` działa tylko przed ustawieniem `przygotowane`.
- **M30** (przygotowanie bez kontroli flag) — stan z ustawioną flagą ma zawsze 24 niezerowe ramki, a następna
  pętla zwraca ten sam ZLY_STAN.

Mutanty kodu łączącego jądra (np. zignorowanie wyniku `stosy_awaryjne_zainstaluj`, pominięcie `cli` w
`tss_publikuj_ist`) nie mają wyroczni hosta. Weryfikacja: przegląd i KVM-3.

## 10. Regresje (`.brb-build/6s5a-ist/regresje/`, `regresje-1` — PASS, 0 zdarzeń pamięci)

| Test | Wynik |
|---|---|
| SHM 6-S.4 i fail-stop W11 | 1844/0, naruszenia zwolnień 0 |
| zakończenie procesu | 4063/0 |
| punkt zwrotu syscalla | 34/0 |
| synchronizacja VMM | 10752/0 |
| zakres VMM | 113/0 |
| K15 / 4C-S2 ramki kodu | 689/0 + audyt tablic 12/0 |
| W^X 4C-S (host) | 114/0 |
| runner 6-S.5a-H | 14/0 |
| składnia `bws_nowoczesne.cpp` | PASS, 0 ostrzeżeń |
| IST | 918/0 |

Składnia z flagami jądra: `tss`, `stos_jadra`, `vmm`, `idt`, `kernel`, `scheduler` mają 0 ostrzeżeń.
`loader.cpp` ma 1 ostrzeżenie `-Wextra` w linii 1111. Plik **niezmieniony**; ostrzeżenie istniało wcześniej.

Stosy Ring 0 (PID), tworzenie i niszczenie przestrzeni oraz R1B są objęte powyższym i §11. Audytor HHDM
**niezmieniony** — korekta należy do 6-S.5a-AUD.

## 11. Świeża budowa produkcyjna

- Drzewo `.brb-build/6s5a-ist/prod-src`: `git archive HEAD` bez `docs/` plus nakładka 8 plików z drzewa
  roboczego. Lista: `prod-nakladka.txt`. Skróty są zgodne z drzewem roboczym po budowie.
- Kompilatory: `CC=x86_64-linux-gnu-gcc-13`, `CXX=x86_64-linux-gnu-g++-13`, `NAPISY_POWITANIA_HOSTCXX=g++-13`.
- Budowa: `make -j1`, obciążenie `ist-prod-1`, MemoryHigh 768M / Max 1G / Swap 0. Czas 3:04, szczyt RSS
  347 MiB, kod 0.

| Artefakt | SHA-256 | Rozmiar |
|---|---|---|
| `prod-6s5a-ist.elf` | `dff9e44fc6f252ed5df2259e5fffb9c35f7e3957dbc9adabceca2b795897af95` | 14 655 800 |
| `prod-6s5a-ist.stripped` | `26c7641026312ed17accb45877ae7e813e18abe57758ab4f5463f04078a8d59c` | 9 390 000 |
| (odniesienie) `prod-6s5a-nat.elf` | `20fdd5e7…c1fa517` (bez zmian) | 14 610 408 |

Układ: LOAD RX 0x101000 (+0x15E0), R 0x234000, RW 0x2b4000 (memsz 0xae4e10). `__kernel_end` 0xd99000.
Uprawnienia segmentów i skrypt linkera bez zmian.

- **Audyt stosu** (`audit-stos-jadra`, 6144/3072): PASS. Największa ramka 5536 B (aplikacja). Nowe funkcje:

  | Funkcja | Ramka |
  |---|---|
  | `stosy_awaryjne_zainstaluj` | 336 B |
  | `VmmDiagEfektywneMapowanie` | 128 B |
  | `VmmDiagKorzenie` | 2144 B (tablica 257 wskaźników, jak `OpsVmm`; poniżej progu ostrzeżenia) |
  | `tss_publikuj_ist` | 8 B |

- **W^X z ELF (4C-S):** 124/0.
- **R1B:** kontrakt wejścia PASS=201/FAIL=0, skan instrukcji uprzywilejowanych rc=0
  (`wejscie_jadra64`=0x11960a, `_start`=0x1193e2).
- **Łańcuch obsługi #DF/NMI/#MC** (`lancuch_ist_6s5a.py`, osobno od limitu ramki).
  - Zawężenie po nazwach było niemożliwe: `panic_wyjatek` jest wkompilowany w `WspolnaObslugaPrzerwan`.
    Przyjęto więc **nadzbiór konserwatywny**: wszyscy następnicy korzenia, łącznie ze ścieżkami IRQ, które dla
    wektorów 2/8/18 są nieosiągalne.
  - Wynik: 11 912 B od korzenia, do tego ramka stubu 176 B, wyrównanie ≤ 8 B i adres powrotu. Razem
    **≈ 12,1 KiB < 32 KiB**. Najgłębsza ścieżka to IRQ klawiatury, nieosiągalna z wektorów 2/8/18. Wynik jest
    identyczny dla ELF HEAD.
  - **To nie jest dowód**:
    - 100 nierozwiązanych wywołań pośrednich w zbiorze osiągalnym;
    - 1 cykl rekurencji (`zniszcz_hierarchie_procesu`, w praktyce ograniczony do 4 poziomów — HIPOTEZA,
      nieosiągalny z 2/8/18).
  - Pojemność nie zmieniła się względem HEAD, więc regresji nie ma.
  - Pierwszy przebieg narzędzia (`krok4b-proba1-BLAD-NARZEDZIA.*`) dał bzdurny wynik: `sub $0xffff…,%rsp`
    został potraktowany jako ramka. Zachowano go i poprawiono narzędzie.

## 12. Wymagania KVM-3 (przygotowane, **NIEURUCHOMIONE**)

Jedna sesja na artefakcie `dff9e44f…` / `26c76410…` (ISO budowane osobno, z rejestrem skrótów). Bez celowego
wywoływania #DF, #MC ani triple fault. Format: JSON oraz surowe zrzuty pamięci, sprawdzalne offline.

1. **COM1:** linie `[IST] ist=…` (szczyt TSS, podstawa, strażnicy, 8 ramek, surowe PTE poziomów 4..1 pierwszej
   strony, obecność strażników) oraz `[IST] wolne_ramki_przed/po … opublikowane=1`. Ich brak albo `[IST] BLAD`
   oznacza FAIL.
2. **QMP/monitor, punkt K0 (po starcie):**
   - TR (`info registers`: TR selektor 0x28, baza = `globalny_tss` 0xa48000, limit 0x67);
   - deskryptor TSS z GDT;
   - 104 bajty TSS (IST1..3 = 0xFFFF940000209000 / …219000 / …229000, IST4..7 = 0);
   - 3 bramki IDT 2/8/18 (pole IST = 2/1/3);
   - pozostałe bramki z IST = 0.
3. **Surowe tablice stron:** dla każdego z 48 VA regionu w CR3 bazy i w każdym CR3 procesu przy K3 — wpisy
   PML4[296], PDP, PD, PT. Wymagane:
   - 24 strony stosu: P=1, U=0 na liściu, W=1 na wszystkich poziomach, NX=1, PA = ramki z COM1;
   - 6 stron strażników i 18 stron wypełnienia: P=0;
   - wpis PML4[296] identyczny we wszystkich korzeniach.
4. **PMM:** każda z 24 ramek oznaczona jako zajęta. Brak aliasu użytkownika (audyt U-liści wszystkich
   korzeni). Alias HHDM S/RW/NX dopuszczalny — rozbieżność z regułą audytora należy do 6-S.5a-AUD.
5. **Stosy `.bss`** (0xa49000/0xa51000/0xa59000) nadal zmapowane i nieużywane przez TSS.
6. **Liczba nowych tablic** (oczekiwane 1 PT, 25 ramek łącznie).
7. **Tożsamości:** SHA-256 ELF, stripped i ISO, wersja QEMU, CPU hosta, logi strażnika zasobów.

## 13. Fakty i hipotezy

**FAKTY** (źródło, binarium, host):

- defekt opisany w §2;
- wybór i realizacja wariantu A;
- testy, mutacje, regresje, budowa i audyty z §8–§11;
- pojedynczy zapis TSS w binarium;
- niezmienione dowody 6s5a-nat (§14).

**HIPOTEZY** (do KVM-3):

- CPU używa nowych szczytów;
- przepełnienie IST daje #PF na strażniku, a następnie #DF na IST1;
- narzut wynosi 25 ramek;
- brak regresji startu i NMI w okresie publikacji;
- rekurencja `zniszcz_hierarchie_procesu` jest ograniczona;
- 32 KiB wystarcza na rzeczywistą ścieżkę paniki.

Znane pozostałe ryzyko:

- okno rozruchowe bez strażników (§6);
- przepełnienie w samym handlerze #DF przepełnienia IST1 daje #PF, potem #DF z IST1 od szczytu. To może
  prowadzić do pętli zamiast zatrzymania — HIPOTEZA, nie analizowano (handler kończy się `panic` i `hlt`).

## 14. Zachowanie dowodów i zasobów

- `.brb-build/6s5a-nat/`: 12 460 plików, ponowne skróty (`6s5a-nat-po.sha256`, obciążenie `ist-dowody-po-1`)
  **identyczne** z migawką „przed”. Zaakceptowane ELF, ISO, adaptery i dowody KVM pozostały nietknięte.
- Wszystkie kompilacje, testy, mutacje i budowy działały pod `uruchom_obciazenie.py` (768M/1G/0, sekwencyjnie,
  `-j1`). Rekordy są w `.brb-build/6s5a-ist/obciazenia/`. Limitów nie zmieniano. Nie wyłączano oomd ani
  swapu i nie czyszczono page cache.
- QEMU, KVM i TCG: nie uruchomione (`pgrep qemu` = 0). Jedyny `brb-*` to `brb-claude.scope` (sesja agenta).
- Git: bez commitów, gałęzi, stash, resetu i push. `git status`: 5 zmodyfikowanych plików i 4 nowe (§5)
  oraz ten raport.

## 15. Prośba o akceptację

Proszę właściciela o akceptację etapu **6-S.5a-IST na poziomie hostowym**. Po akceptacji zmiany wymagają
zatwierdzenia przez właściciela; etap ten nie wykonuje commitu. Nie przechodzę automatycznie ani do
6-S.5a-AUD, ani do KVM-3. Każde z nich wymaga osobnej decyzji.

CLAIM IS NOT PROOF. HOST PASS IS NOT NATIVE PASS. MEMORY IS NOT CURRENT STATE. UNKNOWN IS VALID.
INCOMPLETE IS NOT PASS. PRESERVE EVIDENCE. LOGIC BEFORE TECHNOLOGY.
