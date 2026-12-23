# Faza 6-S.5a-CLOSURE-REVIEW: przegląd gotowości do zamknięcia 6-S.5a i ZT-12

Data: 2026-12-22. Gałąź `feature/bootloader`, HEAD = origin = `f63fac1165c4a59dc06bce08955c0baf7814d6a0`. Przegląd wyłącznie offline.

**Wynik: BLOCKED 6-S.5a CLOSURE.**

- **6-S.5a blokuje jeden warunek:** końcowa akceptacja produkcyjna. Właściciel uznał ją za obowiązkową, a dla obecnego kodu nie została wykonana.
- **ZT-12 nie da się zamknąć przed 6-S.5b.** Jego własne kryterium wymaga licznika mapowań, który należy do 6-S.5b. Nie blokuje to samej 6-S.5a.
- Sesje f2, f3 i f4 są opcjonalne. Żadna z dwóch obserwacji po G4 nie blokuje zamknięcia.

Ten raport niczego nie zamyka.

## 1. Stan bazowy

| Kontrola | Wynik |
|---|---|
| gałąź, HEAD = origin (`git ls-remote`), czyste drzewo | zgodne |
| commit `f63fac1` | zawiera tylko raport G4 |
| raport G4 `fd0556ad3eaabee5edfcfe4ecf6b4e546f7caa7591a256f6c08a2848eba2bd33` | zgodny |
| inwentarz dowodów `023c83cebda511864f262dd4f4f049de108b0b44d37e679492046893e4badc9c` | zgodny, 207/207 wpisów |
| dowody historyczne | wynik identyczny z kontrolą po sesji kvm-gpu-f1-r2 |
| fikstury audytora, uruchomione ponownie | 285 poprawnych, 0 błędów |

## 2. Skąd pochodzą wymagania

| Skrót | Źródło |
|---|---|
| [PD] | `faza-6-s-1-pakiet-decyzyjny.md`: §3.1 własność ZT-12, §5 testy T12, §13 kryteria, §15.1 decyzje D-01…D-09, §16 kamienie |
| [W-04] | dyrektywa właściciela z 2026-12-04, otwierająca 6-S.5a |
| [W-09] | dyrektywy właściciela z 2026-12-09, natywna akceptacja 6-S.5a |
| [W-12] | dyrektywa właściciela z 2026-12-12, „REMAINING SCOPE DECISIONS” |
| [W-15] | dyrektywy właściciela z 2026-12-15, loader i GPU |
| [V6-R] | `faza-6-s-5a-akceptacja-natywna-kvm3-v6-r.md` §14.4–14.5 |
| [FP] | `faza-6-s-5a-fail-prep.md` §11–12 |

Definicja kamienia w [PD] §16: „audytor i skaner diag, testy T12 jako **oczekiwane wykrycia** bez zmiany produkcji”, linia bazowa „wszystkie legalne ścieżki 0 konfliktów”, 1 × KVM.

Rozstrzygnięcia [W-12], dosłownie:

> F-DMA-B will remain host-covered for the current phase […]. F-RB1 may remain host-covered under an explicit documented scope exception. W11 remains PARTIAL. […] G3 and G5 remain mandatory for its native safety acceptance. […] Multiboot2 remains a pending compatibility validation. **Final production acceptance remains mandatory.**

> Distinguish diagnostic detection requirements belonging to 6-S.5a from active prevention requirements belonging to 6-S.5b. […] The general physical mapping counter and arbitrary-VA alias prevention remain intended 6-S.5b work.

**Zastrzeżenia do źródeł:**
- Dyrektywy odczytano z lokalnych zapisów sesji. Decyzji [W-12] nie ma dosłownie w `docs/brb`, więc warto ją tam utrwalić.
- Brakuje zapisów dyrektyw z 18–20 grudnia (kvm-gpu-2, przygotowanie G4). Ich treść znam tylko z raportów etapów. Jeżeli właściciel zmienił wtedy [W-12], ten przegląd tego nie uwzględnia.

## 3. Macierz zamknięcia

Kolumna „Znaczenie”: **OBOWIĄZKOWE** oznacza warunek zamknięcia, **DECYZJA** wymaga jawnego rozstrzygnięcia właściciela, **NIE BLOKUJE** nie wstrzymuje zamknięcia.

### 3.1 Faza 6-S.5a

| ID | Wymaganie pierwotne | Status | Dowody | Pozostałe ograniczenia | Znaczenie | Zalecana decyzja |
|---|---|---|---|---|---|---|
| A-01 | Sprawdzanie ramki fizycznej przed usunięciem mapowania SHM [W-04] | PASS | host 1134/0, mutanty 21/21; SHM natywnie w V6 | nieosiągalność stanu niespójnego nie jest dowiedziona formalnie | OBOWIĄZKOWE, spełnione | potwierdzić |
| A-02 | Niezależny audytor tablic i ramek PMM [PD §16, W-04] | PASS | fikstury 285/0; mutanty AUD 75/75, AUD-R 65/65 | nie jest odporny na dowolne uszkodzenie pamięci jądra | OBOWIĄZKOWE, spełnione | potwierdzić |
| A-03 | Testy T12 jako oczekiwane wykrycia [PD §16] | PASS | §4 | oznaczone F-xx, nie T12-xx | OBOWIĄZKOWE, spełnione | potwierdzić odwzorowanie |
| A-04 | Skaner diagnostyczny w jądrze, „if needed”, porównany z audytorem [W-04] | PARTIAL | `VmmDiagMapowaniaRamki`, użyty natywnie w 6-S.4 | nie znalazłem raportu z bezpośrednim porównaniem ze skanem audytora | NIE BLOKUJE, wymaganie warunkowe | przyjąć ograniczenie |
| A-05 | Legalne ścieżki: 0 konfliktów w sesji KVM [PD §16] | PASS | V6 i V6-OBS-R: 12/12 punktów, AKCEPTACJA-NATYWNA | jądro diagnostyczne, 1 vCPU | OBOWIĄZKOWE, spełnione | potwierdzić |
| A-06 | Inwentarz ścieżek mapowań W1–W10 [W-04] | PASS | akceptacja hostowa §8; W10 natywnie 12/12 | W3 i W7 to obserwacje bez osiągalnej ścieżki | OBOWIĄZKOWE, spełnione | potwierdzić |
| A-07 | Przerwania nie naruszają transakcji SHM [W-09] | PARTIAL | graf wywołań na ELF; raport przyjęty przez właściciela | 155–158 wywołań pośrednich UNKNOWN | DECYZJA | przyjąć ograniczenie |
| A-08 | Wyjaśnienie dodatkowych tablic na region kodu [W-04, W-09] | PASS | V5 i V6: model 4 + k z surowych zdarzeń | „4” zależy od liczby przestrzeni | OBOWIĄZKOWE, spełnione | potwierdzić |
| A-09 | Linia bazowa wydajności [W-04, W-09, D-08] | PARTIAL | V6: n = 1000, P50/P95/P99 | tylko jądro diagnostyczne; narzut instrumentacji UNKNOWN | NIE BLOKUJE; potrzebne przed 6-S.5b | uzupełnić przy B-1 albo w 6-S.5b |
| A-10 | Kontrakt rozliczania dla 6-S.5b, bez implementacji [W-09] | PARTIAL | propozycja w raportach kvm-1 i kvm-2 | właściciel nie zatwierdził jej jako kontraktu | NIE BLOKUJE; warunek 6-S.5b | zatwierdzić przed 6-S.5b |
| A-11 | Ochrona stosów awaryjnych IST (blokada z kvm-2) | PASS | korekta `63c3f30`, host 918/0, konfiguracja natywnie 12/12 | wejście w wyjątek NOT RUN | OBOWIĄZKOWE, spełnione | potwierdzić |
| A-12 | H1–H4, R-A1, R-B1: inicjalizacja pamięci i zwalnianie ramek | PASS | BOOT-SAFE, R, R2; V6; F-H1; F-H4 | porażki tylko przez wstrzyknięcie | OBOWIĄZKOWE, spełnione | potwierdzić |
| A-13 | F-H1 natywnie [V6-R, FP] | PASS | `fail-FH1-1`: 74/74 | jądro diagnostyczne | OBOWIĄZKOWE, spełnione | potwierdzić |
| A-14 | F-DMA natywnie [V6-R, FP] | PASS | `fail-FDMA-2`: 73/73 | nie dowodzi zachowania urządzenia, które ignoruje reset | OBOWIĄZKOWE, spełnione | potwierdzić |
| A-15 | F-H4 natywnie [V6-R, FP] | PASS | `fail-FH4-1`: 65/65 | dowodzi obsługi odmowy, nie wykrycia aliasu | OBOWIĄZKOWE, spełnione | potwierdzić |
| A-16 | F-RA1: własność przestrzeni po błędzie loadera | PASS (host i budowa) | LOADER-OWN-FIX: 327 kontroli, mutanty 18/18, budowa 15/15 | natywnie niewykonane, przyjęte [W-15] | OBOWIĄZKOWE, spełnione | potwierdzić |
| A-17 | F-RB1: HHDM przed publikacją | PASS (host) | host 773; natywnie OPTIONAL | wyjątek zakresu przyjęty [W-12, W-15] | NIE BLOKUJE | utrwalić wyjątek |
| A-18 | F-DMA-B: odmowa PMM po potwierdzonym resecie | PASS (host) | VIRTIO-R, FAIL-PREP | wyjątek [W-12] | NIE BLOKUJE | utrwalić wyjątek |
| A-19 | GPU G3 i G5 natywnie [W-12, W-15] | PASS | kvm-gpu-2: 7/7, 332 kontrole | QEMU/KVM, 2D | OBOWIĄZKOWE, spełnione | potwierdzić |
| A-20 | Własność buforów pulpitu i tożsamość zasobu po wycofaniu | PASS (host i budowa) | DESKTOP-OWN-R 16/16; MODESET-R 14/14; regresja 237/237 | mutanty M7 i MR3b przeżyły, przyjęte; błąd przy aktywnym pulpicie nie był wykonany natywnie | OBOWIĄZKOWE, spełnione | potwierdzić |
| **A-21** | **Końcowa akceptacja produkcyjna [W-12]** | **PARTIAL** | jeden przyjęty rozruch produkcyjny, ale starszego kodu (§5) | **obecny kod nie był uruchomiony jako jądro produkcyjne** | **OBOWIĄZKOWE, NIESPEŁNIONE** | osobny etap albo jawne odstąpienie |
| A-22 | W11: retencja przy niezgodnej ramce SHM | PARTIAL | host PASS; natywnie przyczyna F2 | niezgodna ramka i bilans `kmalloc` NOT RUN natywnie | DECYZJA | przyjąć PARTIAL jako ograniczenie |
| A-23 | Multiboot2 [W-12: „pending compatibility validation”] | UNKNOWN | testy hosta | natywnie NOT RUN | DECYZJA | odłożyć jako test zgodności |

### 3.2 Pozycje opcjonalne i poza zakresem

| ID | Pozycja | Status | Uzasadnienie | Zalecana decyzja |
|---|---|---|---|---|
| O-01 | GPU G4 | PASS, OPTIONAL | [V6-R] zalicza G4 do testów opcjonalnych; wykonano w kvm-gpu-f1-r2, 3/3 | potwierdzić |
| O-02 | GPU f2, f3, f4 | OPTIONAL | §6 | nie wymagać do zamknięcia |
| O-03 | X6 | OPTIONAL | mutant testowy, który przeżył (21/22), bo warunek jest nadmiarowy. Nie jest wadą jądra; przyjęty 2026-12-15 | bez działań |
| O-04 | W-2: zwalnianie niezmapowanych ramek przez `void ZwolnijRamke` | OUT OF SCOPE, otwarte | znaleziony w LOADER-OWN-R; właściciel zostawił go otwartym poza korektą. Skutek: możliwy wyciek ramki po odmowie PMM, bez przedwczesnego użycia. Nadal obecny w `loader.cpp:956, 1045, 1061, 1180` i `stos_jadra.cpp` | osobne zadanie |
| O-05 | Sprzęt fizyczny, IOMMU, SMP | OUT OF SCOPE | [PD] §3.1: „Poza zakresem: SMP, DMA, IOMMU” | utrwalić ograniczenie |
| O-06 | Referencyjny TCG | OUT OF SCOPE | D-07: BLOCKED | bez zmian |
| O-07 | Dwie ramki PMM po G4 | wyjaśnione, OUT OF SCOPE | §7.1 | bez działań |
| O-08 | Błędny zapis kodów GPU w logu | FAIL (drobna wada), OUT OF SCOPE | §7.2 | poprawić przy okazji |

### 3.3 ZT-12

| ID | Wymaganie pierwotne | Status | Dowody | Pozostałe ograniczenia | Znaczenie dla ZT-12 | Zalecana decyzja |
|---|---|---|---|---|---|---|
| Z-01 | Żadna ramka nie staje się wykonywalna przy zachowanym nieautoryzowanym mapowaniu z prawem zapisu, pod dowolnym VA [PD §3.1] | PARTIAL | nie znaleziono osiągalnego naruszenia; 0 konfliktów w V6 | jądro tego nie wymusza, polega na dyscyplinie wywołujących | OBOWIĄZKOWE, niespełnione | 6-S.5b |
| Z-02 | Kryterium: T12-01…20 PASS i mutanty E1–E8 wykryte [PD §13] | PARTIAL | §4 | wymaga licznika E1–E7 | OBOWIĄZKOWE, niespełnione | 6-S.5b |
| Z-03 | 0 wolnych ramek z licznikiem różnym od 0 [PD §13] | UNKNOWN | audytor: 0 zmapowanych wolnych ramek | licznik nie istnieje | OBOWIĄZKOWE, niespełnione | 6-S.5b |
| Z-04 | F6: kolejność sprzątania SHM | PASS | 6-S.4, V6 F1/F2 | – | spełnione | potwierdzić |
| Z-05 | T12-20: brak stron użytkownika w bazie jądra | PASS | F19 i audyt natywny | – | spełnione | potwierdzić |
| Z-06 | K15 sprawdza tylko HHDM i VA == PA | PARTIAL | D-02: pełny skan tylko diagnostycznie | dowolny VA nie jest chroniony | OBOWIĄZKOWE, niespełnione | 6-S.5b |
| Z-07 | PMM nie zna właściciela ani liczby mapowań | PARTIAL | opcja D przyjęta warunkowo (D-01) | brak implementacji | OBOWIĄZKOWE, niespełnione | 6-S.5b |
| Z-08 | Loader ignorował wynik zniszczenia przestrzeni | PASS (host i budowa) | A-16 | – | spełnione | potwierdzić |
| Z-09 | Stan terminalny trwale zajmuje zasoby i slot | PARTIAL | celowe zachowanie, F2 natywnie | brak odzyskiwania | DECYZJA | przyjąć jako decyzję projektową |

## 4. Testy T12 w 6-S.5a

Wariant wymagany w 6-S.5a to wykrycie przez niezależnego audytora. Potwierdzają go fikstury `testy/test_audyt_ramek_6s5a.py`:

| T12 | Przypadek | Fikstura | 6-S.5a |
|---|---|---|---|
| 01, 08 | stan legalny; różne ramki pod tym samym VA | F0, F1, F5, F8 | PASS |
| 02 | alias VA == PA | F2 | PASS |
| 03, 09 | alias pod dowolnym VA, surowy zapis | F3 | PASS |
| 04 | alias między procesami | F4 | PASS |
| 05 | wspólne mapowania jądra, wolna ramka z mapowaniem | F1, F9, F18 | PASS |
| 06 | uprawnienia z poziomów nadrzędnych | F6, F33 | PASS |
| 07 | alias przez dużą stronę | F7, F24 | PASS |
| 14 | mapowania po zakończeniu procesu | F10; F6 usunięte w 6-S.4 | PASS |
| 20 | strona użytkownika w bazie | F19 | PASS |

Do 6-S.5b należą: aktywna odmowa w T12-01…09, 13 i 15, mutanty licznika (T12-17), wydajność (T12-18) i statyczny test zapisów PTE (T12-19, którego nie ma w repozytorium). T12-10, 11, 12 i 16 mają dowody dla obecnego K15, ale nie dla wersji z licznikiem. Zgodnie z [W-12] F-H4 i F-DMA nie są dowodem T12-10 ani T12-11.

## 5. Blokada B-1: końcowa akceptacja produkcyjna

**Dlaczego jest obowiązkowa.** [W-12] mówi wprost: „Final production acceptance remains mandatory”. Właściciel napisał to dzień po przyjęciu rozruchu BOOT-SAFE-NATIVE, więc tamta sesja nie spełniała tego warunku. 2026-12-13 ponownie wskazał ją jako przyszły krok. W dostępnych źródłach nie ma późniejszego wykonania ani odstąpienia.

**Co istnieje.** Jedna przyjęta sesja produkcyjna z 2026-12-11, dla ELF `34a712af…` z commita `46e8fc8`: rozruch do pulpitu i audyt bez naruszeń. Przyjęto ją „for the exact tested artifact”.

**Czego brakuje:**
- Od tamtej pory kod produkcyjny zmienił się w 41 plikach (+1828/−667): PMM, VMM, loader, scheduler, DMA, wszystkie sterowniki VirtIO i pulpit.
- Jądro w HEAD ma te same źródła co baza artefaktów GPU1-R i G4 (różni się tylko `Makefile`). Uruchamiano je więc natywnie, ale z instrumentacją i ze scenariuszem wykonywanym przed pulpitem.
- Niezinstrumentowane jądro z obecnego kodu nie było uruchomione w żadnej z przejrzanych sesji.

**Jak to rozwiązać:**
1. **Zalecane:** osobny etap przygotowania, a potem jedna oddzielnie autoryzowana sesja KVM z jądrem produkcyjnym z HEAD. Wzorem może być BOOT-SAFE-NATIVE: rozruch przez BRB do pulpitu i audyt offline.
2. Jawna decyzja właściciela, że dotychczasowe dowody wystarczają, z zapisanym ryzykiem.

## 6. Klasyfikacja f2, f3 i f4

| Sesja | Scenariusz | Dowód hosta |
|---|---|---|
| f2 | brak rozstrzygnięcia polecenia (timeout) | GPU-SAFE, MODESET-R |
| f3 | niepotwierdzony reset GPU | GPU-SAFE; mechanizm DMA natywnie w F-DMA (na VirtIO RNG) |
| f4 | odmowa PMM i trwała retencja DMA | GPU-SAFE, VIRTIO-R; klasa odmowy natywnie w F-H4 |

**Są opcjonalne:**
- [PD] i [W-04] ich nie zawierają.
- [V6-R] §14.5 zalicza wstrzykiwanie błędów GPU do testów opcjonalnych, które wymagają osobnej decyzji.
- [W-12] i [W-15] wskazują jako obowiązkowe tylko G3 i G5.
- GPU-NATIVE-PREP opisuje f1–f4 jako „PROPOZYCJA — NIE przygotowana”.
- W dostępnych dyrektywach właściciel nigdy ich nie wymagał, a każda wzmianka zakazuje ich wykonania.

Ryzyko: te trzy ścieżki GPU nie mają bezpośredniego dowodu natywnego.

## 7. Obserwacje po G4

### 7.1 Dwie dodatkowe zajęte ramki: puste tablice stron

Raport G4 podawał to tylko jako przypuszczenie. Surowe migawki sesji pozwalają je rozstrzygnąć:

| Dowód | Ramka `0x28dd000` | Ramka `0x2ade000` |
|---|---|---|
| przed testem | wolna | wolna |
| wskazuje na nią katalog `0xddd000` | wpis 160 | wpis 161 |
| niezerowe wpisy w oknie odmowy | 512 | 256 |
| niezerowe wpisy po zwolnieniu bufora | 0 | 0 |

- 512 + 256 = 768, czyli dokładnie tyle, ile stron miał bufor B. Jego adres `0xffff900014000000` wypada właśnie na wpisie 160.
- To jedyna różnica: poza tymi dwiema ramkami mapa PMM po teście jest identyczna jak przed nim.
- Kod opisuje to zachowanie w `VmmOdmapujBuforGrafiki`: „Puste PT pozostaja wspolne; ich liczba jest ograniczona rozmiarem puli”.
- Pula ma 48 miejsc po 64 MiB, więc takich tablic może być najwyżej 1536 (6 MiB). Kolejny bufor w tym samym miejscu użyje ich ponownie.

**Klasyfikacja:** zachowane tablice stron, nie wyciek bufora B. **Nie blokuje.** Ponownego użycia ta sesja nie sprawdzała; wynika ono z kodu.

### 7.2 Błędny zapis kodów odpowiedzi GPU

`sterowniki/virtio/virtio_gpu.cpp:422-425` dopisuje przedrostek `0x`, a potem liczbę dziesiętną (`log_append_u64_dec`). Log `type=0x4613 (oczekiwano=0x4352)` oznacza więc `0x1205` i `0x1100`. Sterownik porównuje wartości liczbowe, a akceptacja czyta surowe bajty, więc błąd dotyczy tylko tekstu. **Nie blokuje**, ale może mylić przy diagnozie.

## 8. Dowody według rodzaju

| Obszar | Natywnie | Host | Budowa produkcyjna | Analiza statyczna |
|---|---|---|---|---|
| F-H1, F-DMA, F-H4 | tak, jądro diagnostyczne | tak | – | tak |
| V6, V6-OBS-R | tak, jądro diagnostyczne | tak | – | tak |
| LOADER-OWN-R | nie | tak | – | tak |
| LOADER-OWN-FIX | nie | tak | 15/15 | tak |
| GPU-DESKTOP-OWN-R | nie | tak | tak | tak |
| GPU-MODESET-R | ścieżka błędu nie | tak | 13/13 | tak |
| kvm-gpu-2, kvm-gpu-f1-r2 | tak, jądro diagnostyczne | tak | – | tak |
| jądro produkcyjne `46e8fc8` | tak, jeden rozruch | tak | tak | tak |
| jądro produkcyjne z HEAD | **nie** | tak | tak, przepływ deweloperski | tak |

Decyzje historyczne pozostają bez zmian:

| Sesja | Decyzja | SHA-256 decyzji |
|---|---|---|
| fail-FH1-1 | AKCEPTACJA-AWARYJNA | `0949085e…` |
| fail-FDMA-1 | **ODRZUCONE** (62/68) | `7820e080…` |
| fail-FDMA-2 | AKCEPTACJA-AWARYJNA | `9d815c09…` |
| fail-FH4-1 | AKCEPTACJA-AWARYJNA | `14e82fab…` |
| kvm-3-v6 | AKCEPTACJA-NATYWNA | `13831eb8…` |
| kvm-3-v6-obs-r-1 | AKCEPTACJA-NATYWNA | `f5f29966…` |
| kvm-gpu-1 | **ODRZUCONE** | `9caedce3…` |
| kvm-gpu-2 | AKCEPTACJA-NATYWNA | `f02c5452…` |
| kvm-gpu-f1 | **NIEKOMPLETNE** | `dd9debf3…` |
| kvm-gpu-f1-r2 | AKCEPTACJA-NATYWNA | `a994b19b…` |

## 9. Pozostała praca

**Obowiązkowe przed zamknięciem 6-S.5a:**
1. B-1: końcowa akceptacja produkcyjna albo jawne odstąpienie.

**Decyzje właściciela, bez nowych testów:**
1. W11: przyjąć PARTIAL jako ograniczenie.
2. Multiboot2: odłożyć albo zlecić osobno.
3. A-07: przyjąć nierozstrzygnięte wywołania pośrednie jako ograniczenie.

**Obowiązkowe przed zamknięciem ZT-12:** 6-S.5b (licznik mapowań i T12-01…20) albo jawna zmiana kryterium ZT-12. Kolejność D-09 stawia 6-S.5b po 6-S.5a, więc 6-S.5a można zamknąć przy otwartym ZT-12.

**Opcjonalne ulepszenia:** f2–f4, W-2, format kodów GPU w logu, porównanie skanera z audytorem.

## 10. Ograniczenia przeglądu

- To przegląd istniejących dowodów. Ponownie uruchomiono tylko kontrolę historii, fikstury audytora i odczyt migawek G4. Pozostałe liczby pochodzą z przyjętych raportów.
- Obejmuje źródła wymienione w §2, z luką z 18–20 grudnia.
- Dowody kontroli: `.brb-build/6s5a-closure-review/`.

## 11. Status

**BLOCKED 6-S.5a CLOSURE**

Istotne blokady:
1. **B-1 (6-S.5a):** brak końcowej akceptacji produkcyjnej obecnego kodu.
2. **ZT-12:** kryteria wymagają niewykonanej 6-S.5b.

QEMU launches 0
New native sessions 0
Production changes NONE
Future native execution authorization NOT GRANTED

Fazy 6-S.5a i ZT-12 pozostają otwarte. 6-S.5b nierozpoczęta. Oczekiwanie na decyzję właściciela.
