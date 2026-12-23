# Faza 6-S.5a — końcowa akceptacja natywna i linia bazowa mapowań fizycznych

Data: 2026-12-09. Zakres autoryzacji: świeża budowa produkcyjna GCC 13, weryfikacja jej artefaktów, **jedna**
kontrolowana sesja KVM. Bez 6-S.5b, bez licznika mapowań, bez commitów, bez zmian gałęzi.

**Werdykt skrócony:** budowa produkcyjna, audyt stosu i weryfikacja ELF (W^X, kontrakt wejścia) — **PASS**.
Jedyna autoryzowana sesja KVM (`kvm-1`) — **BLOCKED**: jądro diagnostyczne nie zostało uruchomione, bo program rozruchowy
BRB zakończył się kontrolowanym błędem konsoli UEFI (`EFI_DEVICE_ERROR`). Najbardziej prawdopodobna przyczyna to
**drugi port szeregowy (COM2), który dodałem do profilu QEMU** na potrzeby synchronizacji punktów kontrolnych.
Wszystkie natywne cele tej fazy mają status **NOT RUN**. **Faza 6-S.5a pozostaje NIEUKOŃCZONA, ZT-12 pozostaje
OTWARTE.** Przygotowano poprawiony wariant v2 (bez COM2, zweryfikowany na hoście). Druga sesja KVM wymaga
odrębnej autoryzacji właściciela (§15).

## 1. Zweryfikowana linia bazowa

| Element | Stan |
|---|---|
| gałąź | `feature/bootloader` |
| HEAD | `b20339894a0a9544c7ea467b57d7b9353cdfb069` = `origin/feature/bootloader` (`git ls-remote`) |
| drzewo przed pracą | czyste (`git status --porcelain` puste) |
| 11 plików akceptacji hostowej | skróty SHA-256 zgodne z raportem hostowym (prefiksy: `bws_nowoczesne.cpp` cbdae7a8, `shm_obiekty.inc` 0e0201a5, `uruchom_obciazenie.py` 6219dc7a, `straznik_zasobow_6r.py` 3a0a7284, `test_straznik_ogolny.py` fdcdf8fe, `audyt_tablic.py` fd80c5fc, `mutanty_audytora_6s5a.py` 8425db1b, `mutanty_shm_6s5a.py` 21388131, `pomiar_zasobow_audytora_6s5a.py` d171d579, `test_6s4_cykl_shm_host.cpp` 731a158f, `test_audyt_ramek_6s5a.py` cbee5f07) |
| raport hostowy | `f9aa36d0…` (wersja zatwierdzona przez właściciela; różni się od mojej `3ea9c66d…` edycją właściciela) |
| kampanie hostowe | **niepowtarzane** — tożsamość źródeł bez zmian, brak luki weryfikacyjnej |
| dowody historyczne | `.brb-build/6s4r/`, `.brb-build/6s4/sesje/`, `.brb-build/6s5a*/` — nienaruszone |

## 2. Ochrona zasobów

Każda operacja hosta przeszła przez `uruchom_obciazenie.py` (bramka startu i strażnik): MemoryHigh 768 MiB,
MemoryMax 1 GiB, MemorySwapMax 0, sekwencyjnie, `-j1`. Limitów nie zmieniano. Nie wyłączano systemd-oomd ani swapu
i nie czyszczono pamięci podręcznej. Zakres agenta `brb-claude.scope` jest oczekiwany i nie był traktowany jako
konkurencyjne obciążenie.

| Obciążenie | Stan | Czas [s] | Szczyt [MiB] | memory.events |
|---|---|---|---|---|
| `prod-budowa-1` | **BLOCKED (kod 5)** — §3.1 | 6,05 | ~767 | high 665 |
| `prod-wypakuj-2` | ZAKONCZONE (0) | 2,05 | 235,2 | 0 |
| `prod-budowa-2` | ZAKONCZONE (0) | 186,09 | 417,6 | 0 |
| `elf-weryfikacja-1` | ZAKONCZONE (0) | 13,55 | 663,1 | 0 |
| `graf-irq-1` … `-3` | ZAKONCZONE (0) | 2,05 ×3 | ≤ 62,6 | 0 |
| `diag-wypakuj-1` | ZAKONCZONE (0) | 2,05 | 235,7 | 0 |
| `diag-probne-1` | ZAKONCZONE (2) — błąd kompilacji sterownika diag. (brak `#include`), poprawiony | 2,55 | 69,6 | 0 |
| `diag-probne-2` | ZAKONCZONE (0) | 10,55 | 149,6 | 0 |
| `diag-budowa-1` | ZAKONCZONE (0) | 165,59 | 338,6 | 0 |
| `diag-weryfikacja-1` | ZAKONCZONE (0); układ struktur: pierwsza próba niepełna (§6.3) | 15,55 | 672,5 | 0 |
| `diag-uklad-2` | ZAKONCZONE (0) | 1,55 | 32,7 | 0 |
| `mock-adapter-1` | ZAKONCZONE (0) | 1,05 | 18,7 | 0 |
| `diag-v2-wypakuj-1` | ZAKONCZONE (0) | 2,05 | 236,0 | 0 |
| `diag-v2-budowa-1` | ZAKONCZONE (0) | 175,59 | 340,1 | 0 |
| `diag-v2-weryfikacja-1` | ZAKONCZONE (0) | 15,05 | 654,2 | 0 |
| `mock-adapter-v2-1` | ZAKONCZONE (0) | 1,05 | 19,4 | 0 |
| sesja `kvm-1` (scope QEMU, nie obciążenie hosta) | BLOCKED — §7 | 300,0 | 101 | 0 |

## 3. Świeża budowa produkcyjna

### 3.1 Próba 1 — BLOCKED (zachowana)

`git archive HEAD | tar` całego repozytorium (śledzone `docs/` = 579,7 MiB) naliczyło pamięć podręczną stron na scope
obciążenia przed startem kompilacji. Strażnik (reguła W6: ≥ 90% memory.max albo przyrost memory.high) przerwał
obciążenie po 6 s (767 MiB, 665 zdarzeń high). Limitów nie podnoszono. Dowody: `.brb-build/6s5a-nat/prod-src-przerwana-1/`,
`przerwana-1-*`, `obciazenia/prod-budowa-1.*`. Naprawa: rozdzielenie na dwa obciążenia — wypakowanie **bez `docs/`**
(Makefile odwołuje się do `docs/` wyłącznie w komentarzach) i osobna budowa.

### 3.2 Próba 2 — PASS

| Pozycja | Wartość |
|---|---|
| źródło | `git archive b2033989 -- . ':(exclude)docs'` → `.brb-build/6s5a-nat/prod-src` (2057 plików, 0 `.o`, 0 `.su` przed budową) |
| polecenie | `make -j1 CC=x86_64-linux-gnu-gcc-13 CXX=x86_64-linux-gnu-g++-13 NAPISY_POWITANIA_HOSTCXX=g++-13 system_operacyjny.bin` |
| kompilatory | `x86_64-linux-gnu-gcc-13` / `g++-13` 13.4.0-10ubuntu1 (gość), `g++-13` 13.4.0 (host); GNU ld 2.46 |
| wywołania | 122 × `x86_64-linux-gnu-g++-13`, 111 × `x86_64-linux-gnu-gcc-13`, **0** wywołań domyślnego `gcc`/`g++`/`cc`; generator napisów nie był przebudowywany (nagłówek `napisy_powitania_dane.h` bajtowo równy repozytorium) |
| świeżość | 302 obiekty `.o`, **0** starszych od znacznika startu |
| flagi jądra | `-mgeneral-regs-only -std=gnu++17 -O2 -g -ffreestanding -fno-asynchronous-unwind-tables -fno-unwind-tables -mcmodel=large -mno-red-zone -mno-mmx -mno-sse -mno-sse2 -fstack-protector-strong -mstack-protector-guard=global -fcf-protection=none -fno-pic -fno-pie -Wall -Wextra -Wpedantic -fno-exceptions -fno-rtti -fstack-usage -DBURSZTYN_DEFAULT_DISPLAY_720P=1` |
| linkowanie | `-T jadro/arch/linker.ld -nostdlib -no-pie -static -Wl,-z,noexecstack -Wl,-z,max-page-size=0x1000 -Wl,--build-id=none` (skrypt linkera niezmieniony) |
| ELF | `.brb-build/6s5a-nat/prod/prod-6s5a-nat.elf` 14 610 408 B, SHA-256 `20fdd5e746c4a2461046293aeac1caedcc4cf47b0da8eaa0e8bd2caa7c1fa517` |
| okrojony | `prod-6s5a-nat.stripped` 9 385 904 B, SHA-256 `3312cffbfbe4f29eda77b30b1c7578e676520fae9260b2c21fdd24285e521a11` |
| ostrzeżenia | 27 unikalnych (14 `-Wmisleading-indentation` w `bsf/runtime.cpp`, 11 `-Wunused-function`, 2 `-Wunused-variable`, 2 `-Wextra`) — wszystkie istniejące wcześniej, poza ścieżkami 6-S.5a; pełna lista: `prod-budowa.log` |

Wcześniej zaakceptowane artefakty (`.brb-build/6s5a/zaakceptowane/prod-b26a61f.*`, `.brb-build/6s5a/prod/prod-6s5a.*`)
pozostały nienadpisane. Różnice skrótów są oczekiwane: tamte artefakty pochodzą ze starszych źródeł.

### 3.3 Audyt stosu (progi bez zmian)

`make audit-stos-jadra` (`analiza_stosu.py --max-frame 6144 --warn-frame 3072 --fail-on-missing --sprawdz-swiezosc`):
186 plików `.su`, 167/167 jednostek C/C++ pokrytych, 0 brakujących, 8509 funkcji (8128 statycznych, 381
dynamicznych ograniczonych, 0 w pełni dynamicznych). **SUKCES.** Największa ramka: 5536 B
(`MenedzerZadan::Model::zastosuj`). 39 funkcji przekracza próg ostrzegawczy 3072 B (lista w `prod-audyt-stosu.log`),
żadna nie przekracza 6144 B.

### 3.4 Weryfikacja ELF (wcześniej pominięta) — PASS

| Test | Wynik |
|---|---|
| 4C-S W^X zależny od ELF (`testy/test_4cs_wx_host.cpp`, ASan/UBSan, `g++-13`) na świeżym ELF | **sprawdzenia=124, błędy=0** |
| R1B kontrakt wejścia (`testy/test_r1b_wejscie_host.cpp` + skan instrukcji uprzywilejowanych) | **PASS=201, FAIL=0**, skan rc=0 |
| punkt wejścia | `0x1193e2` = `_start`; `wejscie_jadra64` = `0x11960a` |
| segmenty PT_LOAD | R `0x100000` (0x90); R+E `0x101000` (0x131450); R `0x233000` (0x7f190); RW `0x2b3000` (file 0x73f5c0, mem 0xae4d10) — rozłączne, brak W+X, wyrównanie 0x1000 |

## 4. Założenia dotyczące przerwań i wywołań systemowych (dowód źródłowo-binarny)

**Narzędzie:** `narzedzia/brb/graf_wywolan_irq_6s5a.py`, uruchomione na świeżym ELF produkcyjnym. Statyczny graf
wywołań obejmuje bezpośrednie `call`/`jmp` oraz każde `movabs $imm` równe adresowi funkcji. W modelu
`-mcmodel=large` wywołania mają postać `movabs; call *%reg`, a ta reguła jest nadmierną aproksymacją, bezpieczną
dla dowodu nieosiągalności. Korzenie grafu: `WspolnaObslugaPrzerwan` i 8 dynamicznych procedur IRQ (xhci, virtio).
Wynik: 236 funkcji osiągalnych, 155 funkcji z niezredukowanymi wywołaniami pośrednimi (lista w
`.brb-build/6s5a-nat/irq/graf-prod.json`).

| Pytanie | Odpowiedź | Dowód |
|---|---|---|
| Czy IRQ może przerwać transakcję SHM? | **TAK** — ciało wywołania systemowego wykonuje się z IF=1 | `syscall.S:240` `sti` przed `obsluga_wywolan_systemowych`; `shm_map` nie wyłącza przerwań. Każdy prymityw VMM/PMM jest atomowy (`BlokadaVMM`/`BlokadaPMM`: zapis RFLAGS, `cli`, spinlock, przywrócenie IF), ale między prymitywami IF=1. |
| Czy ścieżka IRQ może zmienić liście dolnej połowy bieżącego CR3? | **NIE** (statycznie) | Osiągalne z IRQ zapisy VMM: `VmmMapujNowaStroneJadra`, `VmmOdmapujBuforGrafiki`, `rozbij_strone_1g/2m`, `mapuj_strone_wewnetrznie`. Wszystkie są osiągalne wyłącznie przez `klawiatura → input_dispatch → publish_report → mysz → ustaw_focus_gui → skladacz_obrazu_ustaw_popup_aplikacji → bufor_grafiki_alokuj/zwolnij` z VA `BUFORY_GRAFIKI_BAZA` = `0xFFFF900000000000` (górna połowa, wspólne poddrzewo; `VmmOdmapujBuforGrafiki` sprawdza zakres). |
| Czy może zmienić metadane SHM? | **NIE** | Żadna funkcja `shm_*` ani `bws_nowoczesne_*shm*` nie jest osiągalna z IRQ poza `PrzelaczKontekst`. |
| Czy może zniszczyć / podmienić przestrzeń lub zwolnić ramkę SHM? | **NIE** podczas wywołania systemowego | `VmmZniszczPrzestrzenProcesuSprawdzona`, `UstawPrzestrzenAdresowa`, `posprzataj_zakonczone_procesy` i `kfree` są osiągalne tylko przez `PrzelaczKontekst`, który IDT wywołuje wyłącznie gdy: `cs&3==3`, PID 0 bezczynny, stan PUSTY/KONCZACY, ZABLOKOWANY_ZDARZENIE albo jawne czekanie sieci (`idt.cpp:1022–1031`). Proces w ciele `shm_map` ma CS Ring 0, PID > 0 i stan wykonywalny. Zapisy stanu osiągalne z IRQ to tylko przejścia ZABLOKOWANY_* → GOTOWY (`WybudzProcesyOczekujaceNaMysz`, `scheduler_wybudz_klawiature`, `scheduler_dodaj_zdarzenie`), nigdy → KONCZACY. `syscalls_zakoncz_proces_po_wyjatku` z IDT wymaga `wyjatek_izoluj_proces` (`cs&3==3`). |
| Czy ścieżka IRQ może przydzielić/zwolnić ramki PMM w trakcie transakcji? | **TAK** — ramki buforów grafiki | Ramki rozłączne z ramkami obiektów SHM (te są własnością obiektu z licznikiem `mapowania`). |
| Kolejność blokad | VMM i PMM: każda blokada z IF=0, IRQ nie może jej przejąć na tym samym CPU, brak zakleszczenia. W ścieżce IRQ: `BlokadaVMM` → wewnętrznie PMM (alokacja tablicy) — ta sama kolejność co w kontekście wywołania. | kod `vmm.cpp:300–360`, `pmm.cpp:266–293` |
| Wywołania pośrednie (155) | **UNKNOWN** (niezredukowane) | m.in. `pcm_*`, `zloz_*`, `Ac97::*`, procedury virtio; nie wskazano żadnej ścieżki do zapisów dolnej połowy, ale graf nie zamyka tych celów statycznie. |

**Wniosek:** zgodnie z założeniem fail-stop ścieżki przerwań nie mogą zmienić liści dolnej połowy, metadanych SHM
ani przestrzeni procesu w trakcie transakcji `shm_map`. Dowód jest **źródłowo-binarny, z zastrzeżeniem 155
niezredukowanych wywołań pośrednich (UNKNOWN)**. Natywny rozruch nie był tu dowodem i nie został wykonany.
Obserwacja: założenie „IF=0 w ciele wywołania systemowego" byłoby **fałszywe**. Poprawność wynika z izolacji
górnej i dolnej połowy oraz z warunków `PrzelaczKontekst`, a nie z wyłączonych przerwań.

## 5. W3, W7, W10

| Pozycja | Status | Uzasadnienie |
|---|---|---|
| **W3** (utrata ramki tablicy przy `fizyczny_adres_tabeli == 0`) | **niemożliwa przy zweryfikowanych niezmiennikach** (jeden CPU, tablice HHDM niezmienne po inicjalizacji PMM) | `fizyczny_adres_tabeli` → `WirtualnyDoFizycznego` = arytmetyka (va − HHDM) + `CzyZakresWMapowaniuFizycznym`, ten sam predykat, który `alokuj_tabele_stron` już sprawdziło (`tabela_fizyczna_bezposrednio_dostepna`). Tablice `zakresy_hhdm`/`wylaczenia_hhdm` zapisują wyłącznie `dodaj_dostepny_zakres`, `dodaj_zakres_direct_map`, `usun_zakres_z_hhdm` i `wyzeruj_stan_pmm`, wywoływane tylko z inicjalizacji PMM (`pmm.cpp:1027–1820`). Nie jest to blokada materialna. |
| **W7** (`VmmOdmapujStroneJadra` bez ograniczenia do górnej połowy) | **luka kontraktu, nie blokada materialna** | Kontrakt (`pamiec.h:776`) nie ogranicza VA. Funkcja odrzuca okno obrazu i liście U. Wywołujący: `stos_jadra.cpp` — sloty stosów `0xFFFF940000000000` (górna połowa), adres testowy (górna połowa) oraz `ist_df_baza` = `stos_ist_double_fault` (statyczna tablica w `.bss` obrazu, **dolna połowa, okno obrazu**) — to wywołanie jest odrzucane (`va_w_oknie_obrazu`) i zwraca nullptr, a wynik jest rzutowany na `void`. `VmmOdmapujBuforGrafiki` sprawdza zakres. **Bieżący graf wywołań nie może utworzyć niespójnych liści dolnej połowy klonów.** |
| **W7 — obserwacja: strona ochronna stosu IST #DF** | **UNKNOWN (natywnie NOT RUN)** | Ze źródła wynika, że strona ochronna stosu IST podwójnego błędu najprawdopodobniej **nie powstaje** (odmapowanie w oknie obrazu jest odrzucane). Kod istniał już wcześniej i wymaga potwierdzenia natywnego. Nie wprowadzono żadnej zmiany (zakaz zmian produkcyjnych i osłabiania ochrony stosu). |
| **W10** (pula tablic programu rozruchowego) | **zarezerwowana na stałe, odzyskiwanie nie istnieje; natywnie NOT RUN** | `pmm.cpp:1714–1738`: każdy zakres kontraktu inny niż obraz/moduł/framebuffer (w tym `RODZAJ_TABLICE_STRON_ROZRUCHU` = 2 i `RODZAJ_ODZYSKIWALNY_ROZRUCHU` = 6) przechodzi przez `zarezerwuj_zakres_na_stale` — ramki nigdy nie wracają do alokatora („stale do czasu zdefiniowania odzyskiwania (R1B)"). Odzyskanie byłoby bezpieczne dopiero po: (1) załadowaniu CR3 bazy z tablic `.bss` (`przygotuj_mapowania_jadra`), (2) przełączeniu GDT i stosu z obszarów BRB, (3) potwierdzeniu, że żaden korzeń (baza, klony, trampoliny AP — dziś brak AP) nie odwołuje się do ramek puli, (4) pełnym TLB flush. Natywne potwierdzenie (ramki puli nie są wolne w PMM i nie są aktywnymi tablicami żadnego korzenia) było częścią audytu punktów kontrolnych (`Punkt.w10`) — **NOT RUN**. |

## 6. Artefakty natywne

### 6.1 Rozróżnienie jądra produkcyjnego i diagnostycznego

Natywnie miało być uruchamiane wyłącznie jądro **diagnostyczne**. Nie dowodziłoby ono niczego o binarce
produkcyjnej (inny ELF, dodatkowy kod). **Natywne wykonanie jądra produkcyjnego `20fdd5e7…`: NOT RUN.**

Jądro diagnostyczne powstaje z izolowanej kopii HEAD (`git archive`, bez `docs/`) z łatką
`narzedzia/fixtures/diag6s5a/zastosuj_latke.py`. Każda wstawka musi dopasować się do dokładnie jednej kotwicy, a
łatka obejmuje wyłącznie dołączenia plików `diag6s5a_*` pod `BURSZTYN_DIAG_6S5A` oraz podmianę `programy/test/test.cpp`
na fiksturę. Budowa: `-DBURSZTYN_DIAG_SHM_6S4=1 -DBURSZTYN_DIAG_6S5A=1`, GCC 13, `-j1`. Pełny diff:
`.brb-build/6s5a-nat/diag-latka.diff`.

### 6.2 Tożsamości (sesja kvm-1, wariant v1)

| Artefakt | SHA-256 |
|---|---|
| jądro diag. ELF (`diag-src/system_operacyjny.bin`) | `4ad4451182c6a0fd59ed9e0a4e420cab5bb992a0bf6340a7bb6a767d144b2240` |
| jądro diag. okrojone | `8453a7b714e1f6548b438e5b04db770f74c6bc89964fe7b5c280c54934febb43` |
| ISO jednorazowe (`iso/BursztynOS-BRB-6s5a-diag.iso`, 41 498 624 B) | `8fce9de214f993c8e06646b35a867ce1137dd9985ee3eacf93e99184ad0f1911` |
| BRB `.brb-build/uefi/brb-x64.efi` | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` (zgodny z 8-R0 §4; różnica wobec `b91f4044` z 6-S.4-R wynika tylko z toolchainu 13.3 → 13.4) |
| `tapety.pak` | `ffa3092541786c066b4121354ad0f81d84f6e3da26268546b0e1b3bd64e432e1` |
| instalator `BOOTX64.EFI` | `30d596b7fe3eebab917da381edff280744b14854d573b226ef421721b8b2a06e` |
| OVMF CODE / VARS (pakiet `ovmf 2025.11-3ubuntu7.3`, od 2026-11-08) | `874f15a7…58aa7` / `5d2ac383…be5d1e` |
| QEMU | 10.2.1 (Debian 1:10.2.1+ds-1ubuntu3.3, od 2026-11-08) |
| instrumentacja | `.brb-build/6s5a-nat/diag-pliki-instrumentacji.sha256` |

Diagnostyczne W^X (124/0), R1B (201/0) i audyt stosu (największa ramka 5536 B, SUKCES) — **PASS**.

### 6.3 Instrumentacja (pliki narzędziowe, poza źródłami produkcyjnymi)

| Plik | Rola |
|---|---|
| `narzedzia/fixtures/diag6s5a/shm_6s5a_program.cpp` | fikstura Ring 3: role A–D bez zmian względem 6-S.4; nowe: E (jawny cykl create/map/unmap/close/exit), F (cel fail-stop z obiektem znacznika M — wyrocznia negatywna), O (obserwator M), X (natychmiastowe wyjście), P (pomiar `shm_map`/`shm_unmap` w Ring 3) |
| `diag6s5a_wspolne.h`, `diag6s5a_shm.inc`, `diag6s5a_shm_po.inc`, `diag6s5a_bws_api.inc` | wąskie, deterministyczne wstrzykiwanie błędów (porażka mapowania jednej ramki; `Blad` wycofania bez usunięcia liścia — ograniczona liczba razy albo trwale), migawka w chwili decyzji fail-stop (CR3, RSP, rejestracja przestrzeni, rekord, liście), odczyty diagnostyczne |
| `diag6s5a_sterownik.inc` | sterownik w pętli PID 0: metadane CPU, punkty kontrolne K0–K6, scenariusze E / A+B / F1 / F2, przyrost tablic przy aktywacji regionu z 0/1/2 klonami, pomiary (rdtsc kalibrowany HPET, ≥ 1000 próbek, rozgrzewka), `DiagOpoznieniaIrq` (najdłuższe sekcje IF=0) |
| `zastosuj_latke.py` | łatka kopii diagnostycznej (kotwice jednoznaczne) |
| `narzedzia/brb/sesja_6s5a.py` | adapter sesji: twardy budżet 300 s (timer `kill` niezależny od pętli), punkty kontrolne, odczyt pamięci gościa (rejestr VMM, tablica procesów, mapy PMM, kopia kontraktu), `audytuj_ramki` |
| `narzedzia/brb/uklad_jadra_6s5a.py` | układ struktur z DWARF/`nm -S` (pierwsza próba: gdb nie przyjął rzutowań na nazwy kwalifikowane, a mapy PMM są w anonimowej przestrzeni nazw → wynik niepełny, zachowany jako `uklad-jadra-diag-proba1.*`; druga próba kompletna, offsety zgodne ze `static_assert` w źródle) |
| `narzedzia/brb/graf_wywolan_irq_6s5a.py` | graf wywołań IRQ (§4) |

Adapter przetestowano offline (fałszywe QMP z syntetyczną pamięcią gościa: rejestry, tablice stron, tablica
procesów, rejestr, mapy PMM, kontrakt). Odczyty, parsowanie, spójność migawki, W10 i audyt (FAIL dla celowo
zniekształconej pamięci) działają. Wykryto i poprawiono parsowanie `CS =` w formacie QEMU.

## 7. Sesja KVM `kvm-1` — BLOCKED

### 7.1 Kontrola wstępna i limity efektywne

| Warunek | Wartość |
|---|---|
| MemAvailable | 5260 MiB (≥ 4096) |
| KVM | `/dev/kvm` rw; `query-kvm` enabled=true, present=true; `-accel kvm` jedynym akceleratorem (bez TCG) |
| inne QEMU / jednostki | brak QEMU; jedyna jednostka `brb-*`: `brb-claude.scope` (agent) |
| scope QEMU (odczyt `systemctl show` wewnątrz) | MemoryHigh=2952790016 (2816 MiB), MemoryMax=3221225472 (3 GiB), MemorySwapMax=268435456 (256 MiB), CPUQuota 300% — limit 1 GiB obciążeń hosta **nie** dotyczył tego scope |
| strażnik | `straznik_zasobow_6r.py` tryb QEMU: 299 próbek, high/max/oom = 0, szczyt scope 101 MiB, RSS QEMU HWM 99 MiB, min. MemAvailable 5133 MiB, PSI 0/0, przerwania brak |

Polecenie QEMU (`sesje/kvm-1/polecenie.json`):

```
qemu-system-x86_64 -machine pc,hpet=on -cpu max -accel kvm -m 2G -smp 1 -nodefaults -no-user-config -vga std
 -global VGA.vgamem_mb=64 -audiodev none,id=snd -device intel-hda -device hda-output,audiodev=snd
 -netdev user,id=n1,restrict=on -device e1000,netdev=n1
 -drive if=pflash,format=raw,unit=0,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd
 -drive if=pflash,format=raw,unit=1,file=<sesja>/OVMF_VARS_4M.prywatna.fd
 -drive if=none,id=cd0,media=cdrom,readonly=on,format=raw,file=<ISO diag.>
 -device ide-cd,drive=cd0,bootindex=1 -boot strict=on
 -serial file:<sesja>/com1.log -serial unix:<sesja>/com2.sock,server=on,wait=off
 -qmp unix:<sesja>/qmp.sock,server=on,wait=off -display none
```

### 7.2 Przebieg

Jedno wywołanie QEMU działało 300,0 s. Po upływie budżetu timer zabił proces (`qemu_kod -9`, `budzet_przekroczony`),
a ISO pozostało niezmienione. COM1 (`sesje/kvm-1/com1.log`, 2075 B), dwie identyczne próby rozruchu:

```
[BRB] etap 1: wejscie UEFI ... obraz: baza=0x10000000 rozmiar=471040 relokacja=OK
[BRB] konsola: ClearScreen nieudane (kontynuuje) status=0x8000000000000007 (EFI_DEVICE_ERROR)
[BRB] konsola: SetAttribute nieudane (kontynuuje) status=0x8000000000000007 (EFI_DEVICE_ERROR)
[BRB] blad kontrolowany: konsola: OutputString status=0x8000000000000007 (EFI_DEVICE_ERROR)
[BRB] zakonczenie: powrot do firmware ...
BdsDxe: No bootable option or device was found.
```

**Jądro diagnostyczne nie zostało załadowane.** Nie powstał żaden punkt kontrolny ani żaden dowód natywny.

### 7.3 Przyczyna (wnioskowanie, niepotwierdzone eksperymentalnie)

Różnice względem udanej sesji 6-S.4-R `kvm-2` (2026-12-04): (a) **dodany drugi port szeregowy** (moja zmiana
profilu), (b) obraz BRB `6aaf8dd2` zamiast `b91f4044` (to samo źródło, inny toolchain), (c) inne jądro i ISO,
które BRB jeszcze wtedy nie ładował. OVMF, QEMU i `zbuduj_iso_brb6.py` są bez zmian. W 6-S.4-R BRB wypisał
„konsola: gotowa". Pierwszym błędem w kvm-1 jest `ClearScreen(This)`, czyli wywołanie **bez argumentów danych**.
`EFI_DEVICE_ERROR` musi więc pochodzić z urządzenia konsoli (ConSplitter zwraca błąd dziecka), a nie z kodu BRB.
Jedynym nowym urządzeniem konsoli jest terminal szeregowy COM2. **Wniosek: z dużym prawdopodobieństwem przyczyną
jest COM2 (moja zmiana profilu, nie defekt produkcyjny).** Pewności nie ma bez drugiej sesji (§15).

**Obserwacja o BRB (istniejąca wcześniej, bez zmian kodu):** BRB traktuje błąd `ConOut->OutputString` jako
krytyczny i wraca do firmware, więc wadliwe dodatkowe urządzenie konsoli uniemożliwia rozruch. Na sprzęcie z
uszkodzonym przekierowaniem konsoli szeregowej skutek byłby taki sam. Do oceny przez właściciela (zakaz zmian
architektury BRB).

## 8. Metadane CPU gościa — NOT RUN

Mechanizm był gotowy: CPUID gościa (MAXPHYADDR, Page1GB, LM, NX, SMEP/SMAP, LA57), CR0/CR3/CR4/EFER z jądra,
skrzyżowane z QOM (`phys-bits`, `pdpe1gb`) i z CPU hosta (`address sizes`, `pdpe1gb`). `zweryfikowane=True` tylko
przy ≥ 2 zgodnych niezależnych porównaniach. Nie zebrano żadnych metadanych. **Status: NIEKOMPLETNE / NOT RUN.**

## 9. Wyliczenie korzeni i audyt fizyczny — NOT RUN

Plan per punkt K0–K6: IF=0, ring 0, CR3 = baza, RIP w oknie oczekiwania. Rejestr VMM (`g_rejestr_przestrzeni`,
256 wpisów + licznik) i tablica procesów (`proces_t` 144 B: `przestrzen_adresowa`@24, `cr3`@56, `stan`@136) są
czytane z pamięci gościa i porównywane z twierdzeniami jądra. Do tego mapy PMM (2 × 131 072 B), rekordy SHM
(twierdzenia), segmenty obrazu i `audytuj_ramki` (licznik 6-S.5b nie jest wejściem). Rozróżnienie liści
fizycznych i logicznych oraz uprawnień efektywnych zapewnia audytor. Domena rozliczenia jest < 1 GiB, a zakresy
powyżej 1 GiB **nie** są z góry klasyfikowane jako MMIO (audytor ocenia je kontraktem/aliasem). **Status: NOT RUN.**

## 10. SHM w Ring 3 i fail-stop — NOT RUN

Pokrycie zaplanowane: create, własność uchwytu, map, wspólna widoczność (A+B), jawny `shm_unmap`, `shm_close`
(zwolnienie ramek przed wyjściem), zwykłe zakończenie, wymuszone i odroczone zakończenie, ponowne użycie slotów
z rosnącą generacją, brak zwolnienia ramki PMM przy żywych mapowaniach (hak 6-S.4).

Fail-stop F1 i F2, kolejność weryfikowana:
- migawka w `shm_zakoncz_po_nierozstrzygnietym_wycofaniu`: CR3 = przestrzeń F, przestrzeń zarejestrowana,
  RSP w stosie jądra F, rekord `wycofywane` (2 strony) opublikowany, referencja T utrzymana, liść strony 0
  usunięty, a strony 1 trwa;
- wyrocznia negatywna: `M[0]` pozostaje 1 i `M[2]` pozostaje 0, obserwator O wykonuje się (`M[4]` rośnie),
  a stan F nigdy nie wraca do wykonywalnego;
- F1: odroczone sprzątanie usuwa liść (wstrzyknięte 2 błędy: wycofanie + ścieżka wyjścia), T zwolniony (3 ramki),
  brak naruszeń;
- F2: stan terminalny KONCZACY, liść, ramki, referencja i rejestracja zachowane, punkt K4 z rekordem
  `wycofywane`.

**Status: NOT RUN.** Nie wyciągano wniosków ze stubu hosta.

## 11. Trzecia ramka tablic — UNKNOWN (NOT RUN)

Hipoteza ze źródła: `aktywuj_region` dzieli HHDM 2M→PT w bazie (wspólna górna połowa, +1) oraz tożsamość w bazie
(+1) i w każdym **żywym** klonie (+1 na klon). Przyrost wynosiłby więc 2 + k. Klony utworzone później kopiują
podział per klon i zwalniają go przy zniszczeniu. Wzrost trwały to HHDM + tożsamość bazy na region, a wzrost
cykliczny powinien wynosić 0. Pomiar (0/1/2 klony, klon odniesienia, 1000 cykli klon/zniszczenie z bilansem
tablic i ramek) był przygotowany. **Status: UNKNOWN (hipoteza niezweryfikowana).**

## 12. Linia bazowa wydajności — NIEKOMPLETNA (NOT RUN)

Zero próbek. Metodologia przygotowana: rdtsc z `lfence`, kalibracja HPET 200 ms, 1000 próbek po rozgrzewce 32,
min/P50/P95/P99/max. Operacje: klon/zniszczenie, map/unmap jądra, pieczęć/odpieczętowanie+zwolnienie,
uruchomienie procesu i czas do PUSTY (okno 40 s), `shm_map`/`shm_unmap` z Ring 3. Najdłuższe sekcje IF=0 z
`DiagOpoznieniaIrq`, mierzone osobno: pomiary czasu bez instrumentacji, IF=0 z instrumentacją. Tymczasowe progi
6-S.5b zostają **bez zmian**.

## 13. Kontrakt rozliczenia 6-S.5b (definicja, **bez implementacji**)

1. **Jednostka.** Fizycznie unikalny wpis-liść `(tablica_pa, indeks)` **nieobjęty wyjątkiem**, liczony raz na każdą
   pokrytą ramkę 4 KiB z domeny alokowalnej PMM (< 1 GiB), niezależnie od liczby korzeni, które go widzą. Liść
   2 MiB pokrywa 512 ramek, liść 1 GiB — 262 144. Licznik jest per ramka: `L(f)` = liczba takich liści pokrywających `f`.
2. **Duże liście niebezpośrednie — decyzja jawna: ZABRONIONE w 6-S.5b.** Według inwentarza W1–W10 duże liście
   powstają wyłącznie w mapowaniach bezpośrednich (W10, HHDM/tożsamość). Każdy inny duży liść jest naruszeniem
   (audytor już go liczy i ocenia). Dopuszczenie ich wymagałoby osobnego etapu (koszt 512/262 144 aktualizacji,
   atomowość podziału W3).
3. **Autoryzacja aliasów bezpośrednich (wyjątek).** Wyjątkiem są tylko: HHDM (nadzorca, NX, VA = HHDM + PA,
   poddrzewo górnej połowy bazy, ramka w mapie dostępności PMM), tożsamość (nadzorca, NX, VA == PA < 4 GiB, poza
   oknem obrazu) oraz okno obrazu (PA z układu segmentów, uprawnienia z flag segmentu). Liść z równością liczbową
   VA/PA, ale z U, X, poza oknem albo w niewłaściwym poddrzewie, **nie** jest wyjątkiem: jest liczony i oceniany.
4. **Kod zapieczętowany.** Wszystkie aliasy bezpośrednie ramki zapieczętowanej są R/O. Liczone są liście
   użytkownika (U, R+X). Istniejący licznik `RamkiKodu` służy do kontroli krzyżowej:
   `odwołania(f) == liczba fizycznych liści U+X ramki f` (nie jest to nowy licznik).
5. **Relacje.**
   - Logiczna widoczność ≥ `L(f)` (różnica to współdzielenie górnej połowy). Licznik nie zależy od liczby korzeni.
   - PMM: `wolna(f) ⇒ L(f) == 0`. Ramka trafia do PMM tylko przy `L(f) == 0`.
   - Ramki tablic stron: `L(tablica) == 0` (zakaz aliasu niebezpośredniego); własność tablic jest osobna.
   - SHM: `L(f)` dla ramki obiektu = liczba istniejących liści U|SHARED tej ramki ≤ Σ stron rekordów (pełnych +
     `wycofywane`); `o->mapowania` ≥ liczba rekordów obiektu; zwolnienie obiektu tylko przy `mapowania == 0` i
     `L(f) == 0` dla każdej ramki.
   - Kod: jak w pkt 4.
6. **Ścieżki aktualizacji.**

   | Ścieżka | Aktualizacja |
   |---|---|
   | W1 | +1 po zapisie liścia nieobjętego wyjątkiem; mapowanie na obecny liść jest odmawiane, więc nie ma niejawnego −1 |
   | W2 | brak (wpisy pośrednie) |
   | W3 | podział dużego liścia bezpośredniego: 0; niebezpośredni jest zabroniony (pkt 2) |
   | W4 | klon: +1 dla każdego skopiowanego liścia prywatnego dolnej połowy nieobjętego wyjątkiem; górna połowa współdzielona: 0 |
   | W5 | −1 po wyzerowaniu liścia i **przed** `ZwolnijRamke` |
   | W6 | −1 tylko gdy liść usunięty (wynik Usunięty); dla `Blad` brak zmiany, a rekord `wycofywane` zachowuje referencję |
   | W7 | −1 dla liścia nieobjętego wyjątkiem (bufory grafiki, stosy górnej połowy) |
   | W8 | ±1 raz na fizyczny liść, nie per korzeń (liście globalne dolnej połowy są kopiami per przestrzeń, więc +1 per kopia fizyczna) |
   | W9 | zmiana W na aliasach bezpośrednich: 0 |
   | W10 | bootstrap: inicjalizacja licznika jednym pełnym skanem po zbudowaniu bazy, przed rejestrem przestrzeni |
   | wycofanie / zamiana | wycofanie przywraca poprzednią wartość liścia i licznika; zamiana = −1 stara ramka, +1 nowa |
   | porażka klonu | przyrost W4 wycofany przed zwolnieniem klonu |
   | zniszczenie | jak W5/W6 dla każdego liścia; licznik musi wrócić do stanu sprzed klonu |
   | synchronizacja globalna | W8 |

7. **Kolejność.** Dodanie: zapis PTE, a potem +1. Usunięcie: wyzerowanie PTE, invlpg/flush TLB, −1, a dopiero
   potem zwolnienie ramki (PMM / obiekt SHM / ramka kodu). Na jednym CPU wszystkie kroki wykonują się pod
   `BlokadaVMM` (IF=0).
8. **Błędy.** Przepełnienie (`L(f)` > maks.) i niedopełnienie (−1 przy 0): stan terminalny — wycofanie operacji,
   bez zwalniania ramki, log. Metadane niespójne z audytorem: NIEKOMPLETNE/FAIL, nigdy PASS. Alokacja ciągła
   (`ZaalokujCiagleRamki`) liczy każdą ramkę osobno. Porażka aktualizacji licznika unieważnia całą operację VMM.
9. **Weryfikacja.** Licznik jest porównywany z audytorem (`audytuj_ramki`), który nie ufa licznikowi. Wynik
   NIEKOMPLETNE nigdy nie oznacza PASS.

## 14. Założenia i ryzyka

- Jeden CPU, brak AP. Tablice HHDM są niezmienne po inicjalizacji PMM (W3).
- Dowód przerwań (§4) jest statyczny. 155 niezredukowanych wywołań pośrednich ma status UNKNOWN.
- Natywnie nic nie zweryfikowano. Wszystkie wnioski natywne mają status NOT RUN.
- Przyczyna BLOCKED w kvm-1 jest wywnioskowana, a nie potwierdzona (§7.3).

## 15. Plan drugiej sesji (wymaga autoryzacji właściciela) — wariant v2

### 15.1 Zmiana

COM2 usunięty, a profil QEMU jest **identyczny z 6-S.4-R** (jeden port szeregowy). Punkt kontrolny działa tak:
jądro (IF=0) wypisuje `PUNKT <n> OKNO` i czeka stałe 4000 ms czasu **wirtualnego** (HPET = QEMU_CLOCK_VIRTUAL,
zatrzymany podczas `stop`). Host zatrzymuje VM w oknie. Dowodem zatrzymania w oknie jest brak „KONIEC-OKNA" w COM1
w chwili `stop`, RIP w `diag6s5a_okno_audytu` i IF=0. Wartość `pauza_ms` ≈ 4000 potwierdza zamrożenie zegara
gościa podczas audytu. Pozostałe elementy (scenariusze, audyt, limity, budżet 300 s) są bez zmian. Gdyby BRB
zawiódł ponownie z jednym portem szeregowym, wskazywałoby to na problem BRB/toolchainu, a nie na COM2.

### 15.2 Artefakty v2 (zbudowane, **nieuruchomione**)

| Artefakt | SHA-256 |
|---|---|
| jądro diag. v2 ELF (`v2/diag-src/system_operacyjny.bin`) | `e5ee51dabb0ac85407ecd435a627624e8a3b39091073af56d7ecbffec0085624` |
| jądro diag. v2 okrojone | `149dd2c11c58943ae929886d33255ab4636e7526c6c234e0890d31760c8b15f7` |
| ISO v2 (`v2/iso/BursztynOS-BRB-6s5a-diag.iso`) | `eb6e30af99f7ca8f5410084f340982e7c288413324e8d70648d39b2a10ffa3ca` |
| BRB, tapety, instalator, OVMF, QEMU | jak w §6.2 |

Weryfikacja v2 na hoście: W^X 124/0, R1B 201/0, audyt stosu SUKCES (5536 B), układ struktur kompletny (offsety
identyczne z v1), symbol `diag6s5a_okno_audytu` obecny (`0x1b9cc0`), test offline adaptera v2 (spójność migawki
z „stop w oknie") — **PASS**. Uruchomienie: `bash .brb-build/6s5a-nat/v2/sesja-v2.sh kvm-2` (kontrola wstępna,
scope QEMU 2816M/3G/256M, strażnik w trybie QEMU, katalog sesji `sesje-v2/`, odmowa gdy istnieje już jakakolwiek
sesja v2). **Nieuruchomione — wymaga autoryzacji.**

## 16. Inwentarz zmienionych plików (nieśledzone, bez commitów)

| Plik | Stan |
|---|---|
| `docs/brb/faza-6-s-5a-akceptacja-natywna.md` | nowy (ten raport) |
| `narzedzia/brb/graf_wywolan_irq_6s5a.py` | nowy |
| `narzedzia/brb/sesja_6s5a.py` | nowy (wariant v2; wersja v1 użyta w kvm-1 odtworzona w `.brb-build/6s5a-nat/sesja_6s5a-v1-uzyty-w-kvm-1.py`, polecenie QEMU kvm-1 w `sesje/kvm-1/polecenie.json`) |
| `narzedzia/brb/uklad_jadra_6s5a.py` | nowy |
| `narzedzia/fixtures/diag6s5a/*` (8 plików) | nowe (sterownik v2; v1 zachowany w `.brb-build/6s5a-nat/diag-src/narzedzia/fixtures/diag6s5a/`) |

Źródła produkcyjne, linker, BRB, instalator, Tarcza, PZB, mechanizm aktualizacji i Makefile: **bez zmian**. Nie
przemianowano BRB na BPR.

## 17. Werdykt

| Pozycja | Status |
|---|---|
| Linia bazowa (HEAD, synchronizacja, 11 skrótów) | **PASS** |
| Świeża budowa produkcyjna GCC 13 `-j1` | **PASS** (próba 1 BLOCKED przez strażnika, zachowana) |
| Audyt stosu (6144 / 3072) | **PASS** (5536 B; 39 ostrzeżeń) |
| W^X zależny od ELF, kontrakt wejścia R1B, segmenty | **PASS** |
| Założenia przerwań / wywołań systemowych | **PASS z zastrzeżeniem** (statycznie; 155 wywołań pośrednich UNKNOWN) |
| W3 | niemożliwe przy niezmiennikach — **brak blokady** |
| W7 | luka kontraktu, **brak blokady**; strona ochronna IST #DF: **UNKNOWN** |
| W10 | rezerwacja stała (źródło); natywnie **NOT RUN** |
| Sesja KVM kvm-1 | **BLOCKED** (BRB: `EFI_DEVICE_ERROR` konsoli; przyczyna prawdopodobnie COM2) |
| Natywne wykonanie jądra produkcyjnego | **NOT RUN** |
| Metadane CPU gościa | **NIEKOMPLETNE / NOT RUN** |
| Wyliczenie korzeni, audyt fizyczny/PMM | **NOT RUN** |
| Cykl życia SHM w Ring 3 | **NOT RUN** |
| Fail-stop (F1/F2, wyrocznia negatywna) | **NOT RUN** |
| Trzecia ramka tablic | **UNKNOWN** |
| Linia bazowa wydajności | **NIEKOMPLETNA (0 próbek)** |
| Kontrakt rozliczenia 6-S.5b | **zdefiniowany** (bez implementacji) |
| Faza 6-S.5a | **NIEUKOŃCZONA**; ZT-12 **OTWARTE** |
| Referencyjny TCG | **BLOCKED** |
| Faza 6-R | **PARTIAL** |
| Pełna Faza 8 | **NIEZAIMPLEMENTOWANA** |
| Gotowość produkcyjna | **NIEPOTWIERDZONA** |

**Rekomendacja:** nie zamykać 6-S.5a. Do decyzji właściciela: autoryzacja **jednej** sesji KVM wariantu v2 (§15)
oraz ocena obserwacji BRB (§7.3) i strony ochronnej IST #DF (§5). Bez przejścia do 6-S.5b.

## 18. Uzupełnienie (2026-12-09): sesja `kvm-2`

Właściciel zaakceptował ten raport w udokumentowanym zakresie (kvm-1 BLOCKED) i autoryzował jedną dodatkową sesję
wariantu v2. Wyniki są w osobnym raporcie `faza-6-s-5a-akceptacja-natywna-kvm2.md`; treść powyżej (kvm-1) pozostaje
bez zmian.

Skrót:
- **rozruch PASS**: hipoteza COM2 jest wsparta, ale niedowiedziona;
- testy jądra diagnostycznego PASS (68/0, 54/0), fail-stop F1/F2 PASS, wyliczenie korzeni PASS, W10 PASS;
- niezależny audyt fizyczny **NIEKOMPLETNE**: błąd modelu HHDM audytora oraz limit budżetu;
- **6-S.5a-IST CONFIRMED**: strona ochronna stosu #DF pozostaje zmapowana, co blokuje zamknięcie;
- hipoteza „2 + k” **odrzucona** (zmierzono 4 + k).

Korekty do tego raportu:
- **§4:** narzędzie grafu v1 miało błąd rozwiązywania adresów funkcji o powtarzających się nazwach. Po poprawce
  ujścia są bez zmian, a 239 funkcji jest osiągalnych. Liczba „155 wywołań pośrednich” obejmowała zwykłe wywołania
  modelu dużego; klasyfikacja per miejsce jest w raporcie kvm-2 §14.
- **§13 pkt 3:** autoryzacja HHDM powinna odnosić się do zakresów HHDM jądra, a nie do mapy dostępności PMM (kvm-2 §15).
