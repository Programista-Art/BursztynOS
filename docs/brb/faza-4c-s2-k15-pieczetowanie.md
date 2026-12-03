# Faza 4C-S2-K15 — utwardzenie pieczętowania ramek wykonywalnych (2026-12-03)

**Status: PASS** w zadeklarowanym zakresie, czyli fizyczne W^X ramek kodu aplikacji w aliasach HHDM i tożsamości
VA == PA. Model: jeden CPU, bez PCID i bez IOMMU. Nie składam deklaracji SMP, PCID ani IOMMU.

## 1. Własność bezpieczeństwa i klasyfikacja

**Własność:** ramka nie może stać się ZAPIECZĘTOWANA (a więc publikowalna jako U+X), jeśli w zadeklarowanym zakresie
istnieje jej nieautoryzowany zapisywalny alias.

**Luka przed K15** (`HEAD 8e526b7`, `jadro/mm/ramki_kodu.h`):
- `pieczetuj` i weryfikacja szukały w pozycji VA == PA wyłącznie liścia nadzorcy (`U=0`);
- liść **U=1** wskazujący tę samą ramkę był pomijany, więc ramka mogła zostać zapieczętowana mimo zapisywalnego
  aliasu użytkownika w zakresie tożsamości;
- historyczny test K15 (`test_k15_lisc_uzytkownika_pod_va_rowne_pa`) utrwalał „nietykanie” takiego liścia przy
  udanym pieczętowaniu. To oczekiwanie zostało świadomie zmienione (§3). Historyczne dowody 4C-S2 pozostają bez zmian.

**Klasyfikacja:** naruszony niezmiennik obronny. **Nie wykazano produkcyjnie osiągalnej podatności.** Przegląd ścieżek
mapowania ustalił:
- `mapuj_strone_wewnetrznie` stosuje politykę `mapowanie_dozwolone`, która odrzuca nowe mapowania ramki spoza stanu
  ZWYKŁA;
- pozostałe ścieżki to podziały stron, klony, kod inicjalizacji, `ustaw_lisc_surowy` (synchronizacja) i kod testowy;
- PMM nie wydaje ramki z żywym mapowaniem (niezmiennik własności).

## 2. Zmiana (minimalna, bez przeprojektowania PMM/VMM)

`jadro/mm/ramki_kodu.h` — jedyny plik produkcyjny:

| Element | Zachowanie |
|---|---|
| `Wynik::ALIAS_OBCY` (`"obcy-alias-uzytkownika-ramki"`) | nowy kod odmowy |
| `obcy_lisc_ramki(e, pa)` | `P && U && adres == pa`. Liść wskazujący **inną** ramkę nie jest dopasowaniem. |
| `jest_obcy_lisc(o, pa)` | tylko odczyt: pozycja VA == PA w każdej zarejestrowanej przestrzeni (O(liczba przestrzeni), bez globalnego skanu) |
| `pieczetuj`: kontrola wstępna | **przed** jakąkolwiek zmianą uprawnień: obcy liść → KWARANTANNA, `ALIAS_OBCY`, brak zmian w tablicach, brak unieważnień TLB |
| `pieczetuj`: weryfikacja | obcy liść, który pojawił się w trakcie transakcji, daje `ALIAS_OBCY`. Aliasy nadzorcy wracają do RW+NX, a ramka trafia do KWARANTANNY (nigdy z powrotem do INICJALIZACJI). |
| `odpieczetuj` | licznik 0, a obcy liść nadal istnieje (mapowanie nieliczone) → KWARANTANNA bez zmian w tablicach. Ramka nie wraca do PMM i nie dostaje W=1. |

**Bez zmian:**
- kolejność blokad, liczniki odwołań i obsługa TLB w ścieżce pozytywnej;
- `vmm.cpp` w części produkcyjnej. `VmmZwolnijRamkeKodu` już wcześniej odmawia ramek w KWARANTANNIE, a jedyny
  wywołujący `zwolnij_odwolanie_kodu` najpierw zeruje liść w niezarejestrowanej przestrzeni;
- linker, HHDM i PMM.

**Uprawnienia efektywne:**
- rodzic z U=1 — mapowanie użytkownika;
- rodzic bez U — efektywnie mapowanie nadzorcy, ale liść U=1 nie jest kanonicznym aliasem U=0, więc nie zdejmujemy mu
  W;
- obie postacie kończą się odmową i KWARANTANNĄ. Testuje to `test_k15_uprawnienia_efektywne`.

**Mapowanie VA == PA wskazujące inną ramkę:** jest niezwiązane i nie jest dotykane (testy host oraz wariant
`ta_sama=0`).

## 3. Testy hosta (ASan + UBSan, `make test-4cs2-ramki-kodu-host`)

Wynik na źródłach końcowych: **689 PASS / 0 FAIL**, atrapa audytu QMP **12 PASS / 0 FAIL**.

| Wymagany przypadek | Test |
|---|---|
| Prawidłowe pieczętowanie | `test_k15_scenariusze` (pozytywny) oraz istniejące testy 4C-S2 |
| Zapisywalny alias użytkownika tej samej ramki | `test_k15_lisc_uzytkownika_pod_va_rowne_pa`: 3 przestrzenie × 3 warianty. Przy `ta_sama=1` oczekiwane są `ALIAS_OBCY`, KWARANTANNA, nietknięty liść, wszystkie aliasy RW, 0 unieważnień i odmowa PMM. |
| Alias pod innym VA lub w innej przestrzeni | `test_k15_scenariusze`: polityka odmawia mapowania ramki spoza ZWYKŁEJ |
| VA == PA do innej ramki | wariant `ta_sama=0`: pieczętowanie OK, liść nietknięty |
| Efektywne uprawnienia rodziców | `test_k15_uprawnienia_efektywne` (warianty PDE) |
| Awaria w trakcie pieczętowania | `test_k15_scenariusze`: obcy liść wstrzyknięty przy unieważnieniu, w środku transakcji |
| Wycofanie i kwarantanna | jw.: aliasy nadzorcy RW+NX, stan KWARANTANNA, zwolnienie odrzucone |
| Zwolnienie i ponowne użycie | `test_k15_scenariusze`: cykl zwykły oraz nieliczony liść przy odpieczętowaniu |

**Zmienione oczekiwanie historycznego testu K15:** dawniej „pieczętowanie się udaje, liść U nietknięty”, teraz
„odmowa + KWARANTANNA, liść nietknięty”. Stara asercja odpowiadała luce, nie własności.

## 4. Mutacje (`narzedzia/brb/mutanty_4b.py`, limit 600 s)

Raport: `.brb-build/4c-s2-k15/mutanty-4cs2-k15.txt`.

**Wyniki ogólne:**
- kontrola: PRZEŻYŁ;
- K1–K9, K11, K12, K14 i K15: WYKRYTY_ASERCJA;
- K13: WYKRYTY_SANITIZER;
- L0: PRZEŻYŁ (kontrola); L1–L4: WYKRYTY_ASERCJA.

**Nowe mutanty K15a–K15g — wszystkie WYKRYTY_ASERCJA:**

| Mutant | Zmiana | Liczba FAIL |
|---|---|---|
| K15a | bez kontroli wstępnej | 9 |
| K15b | bez kwarantanny | 30 |
| K15c | weryfikacja bez obcego aliasu | 5 |
| K15d | wycofanie do INICJALIZACJI | 2 |
| K15e | odpieczętowanie bez kontroli | 3 |
| K15f | bez porównania adresu | 67 |
| K15g | tylko zapisywalny | 24 |

**K10:** w kampanii głównej INFRASTRUKTURA (wzorzec nieaktualny po zmianie warunku, więc **nie liczony jako zabity**).
Po aktualizacji wzorca ponowny przebieg (`mutanty-4cs2-k10-ponownie.txt`) daje WYKRYTY_ASERCJA (6 FAIL).

**Pozostałe uwagi:**
- błędy kompilacji ani przekroczenia czasu nie występowały i nie byłyby liczone jako wykrycia;
- kampania potwierdziła „jądro niezmienione, źródła niezmienione”;
- czas 3:05, RSS 633 MB;
- kampania poprzedza dodanie sondy N13 w `vmm.cpp`. Test hosta nie zależy od `vmm.cpp`, a końcowe uruchomienie (§3)
  odbyło się już po N13.

## 5. Natywna diagnostyka ograniczona (OVMF + BRB, TCG)

**Konfiguracja:**
- q35, 1 GiB, S3 włączone, `-cpu max`, profil produkcyjny virtio;
- scope `brb-qemu-6r-kvm` (MemoryHigh 2816M, MemoryMax 3G, MemorySwapMax 256M, CPUQuota 300%);
- strażnik `straznik_zasobow_6r.py`;
- jedno QEMU; przebieg `.brb-build/qemu/k15-diag`.

**Jądro diagnostyczne:**
- `BURSZTYN_TEST_WX=1 BURSZTYN_TEST_4CS2=1`, czysta przebudowa GCC 13;
- ELF `fed89ef3…`, okrojone `3056ef78103ddda4fbb696ec0d149a65c479e7f3ac2c34ebf661bf498171dcbf`;
- zaakceptowane BRB `b91f4044…` bez zmian.

**Nowa sonda N13** (`vmm_test_4cs2_sondy`, tylko jądro diagnostyczne):
- w żywej przestrzeni C wstrzyknięto, pod `BlokadaVMM`, liść U+W+NX tej samej ramki w pozycji VA == PA;
- oczekiwane: odmowa pieczętowania, KWARANTANNA, HHDM nadal RW+NX, liść nietknięty przez transakcję, zwolnienie
  odrzucone bez wzrostu `wolne_ramki` PMM, ramka nadal w kwarantannie po zniszczeniu C.

| Kryterium | Wynik |
|---|---|
| `[SONDA-WX] KONIEC` | ok=10, błędy=0 |
| `[SONDA-4CS2] KONIEC` | **ok=36, błędy=0** (N1–N12 jak w `4cs2-diag3`: 30, plus 6 nowych N13) |
| Znacznik końca `TESTY ZAKONCZONE` | osiągnięty, runner rc=0 |
| Licznik kwarantanny | `kwarantanna=1` od N13 do końca, czyli dokładnie ramka N13. Ramka celowo zatrzymana, bez innych przypadków. W `4cs2-diag3` licznik wynosił 0. |
| Audyt per-CR3 (7 punktów: pulpit, A1–A4, stres żywe/koniec) | W+X nadzorca 0 B, W+X użytkownik 0 B, alias kodu jądra 0 B; WP, NXE, SMEP i SMAP = True |
| Audyt globalny (2–5 przestrzeni) | stan czysty: 0 B aliasów i 0 ramek konfliktu |
| Kontrole negatywne A2/A3 | wykryte jak w `4cs2-diag3`: A2 HHDM 4096 B, A3 4096 B między przestrzeniami. A4 wycofane: 0 B. |

**Zasoby:**
- bez przerwania;
- MemAvailable min. 4536 MiB;
- QEMU HWM 448 MiB, szczyt scope testowej 893 MiB;
- 0 zdarzeń high, max i oom w scope testowej.

Log COM1 SHA-256: `fc51315decf92a5046af1840dd9366e63bdc40357817eb0ee2eb35ec62712c43`.

**KVM w diagnostyce nie był używany.** `uruchom_ovmf.py` ma zakodowane TCG, a zmiana runnera nie była potrzebna.

**Sondy Ring 3** (`BURSZTYN_TEST_RING3_SONDY`) w tym przebiegu nie były włączone, bo K15 nie dotyka tej ścieżki:
**NOT RUN**.

## 6. Audyt ramek stosu (świeże `.su` z czystej budowy diagnostycznej)

`narzedzia/analiza_stosu.py --fail-on-missing --sprawdz-swiezosc --max-frame 6144`: **PASS**.
- 186 plików `.su`, 0 brakujących;
- największa ramka 5536 B (`MenedzerZadan::Model::zastosuj`), bez zużycia dynamicznego;
- funkcje K15: `odpieczetuj` 112 B, `VmmZapieczetujRamkeKodu` 144 B, `VmmZwolnijRamkeKodu` 64 B,
  `vmm_test_4cs2_sondy` 240 B.

Raport: `.brb-build/4c-s2-k15/audyt-stosu-diag.txt`.

## 7. Jądro produkcyjne K15

Czysta przebudowa GCC 13 (3:05, RSS 347 MB, bez błędów):
- ELF `d693a91b8a1cb38c7cc451fc0fd126f4e0d5e67ce43e256c041ecf467120d1c1`;
- okrojone `2ff0889387b2d2be1207009970717f29de08354f6c5b6501dd9a87c12c0bbfe5`;
- katalog `.brb-build/4c-s2-k15/prod/`.

Weryfikacja zawartości:
- brak ciągów sond N13 i 4C-S2;
- `VmmZapieczetujRamkeKodu` ma 0x69d B wobec 0x585 B przy kompilacji źródeł HEAD tymi samymi flagami, więc zmiana jest
  wkompilowana.

**Natywny rozruch jądra produkcyjnego K15: NOT RUN.** Pokrycie natywne zapewnia jądro diagnostyczne z §5. Zaakceptowane
jądro `75668e08…` i jądro 6-R-P `dc80aeda…` pozostają bez zmian.

## 8. Założenia rezydualne (udokumentowane, nie BLOCKED)

- **Alias pod innym VA niż PA, istniejący już w chwili pieczętowania** (np. use-after-free własności PMM): nie jest
  wykrywany bez odwrotnego mapowania. Gwarancję zapewnia polityka mapowania razem z niezmiennikiem własności PMM. Zakres
  zadeklarowany (HHDM + tożsamość we wszystkich zarejestrowanych przestrzeniach) jest w pełni weryfikowany.
- Jeden CPU, bez PCID i bez IOMMU: unieważnianie TLB lokalne, DMA poza modelem.
- Ramka w KWARANTANNIE jest świadomym wyciekiem jednej ramki zamiast zwrotu niespójnej ramki do PMM.

## 9. Pliki

**Zmienione:**
- `jadro/mm/ramki_kodu.h`;
- `jadro/mm/vmm.cpp` (wyłącznie N13 w bloku diagnostycznym);
- `testy/test_4cs2_ramki_kodu_host.cpp`;
- `narzedzia/brb/mutanty_4b.py`.

**Dowody:** `.brb-build/4c-s2-k15/`, `.brb-build/qemu/k15-diag/`.

**Dysk `kvm1` i sentinel:** bez zmian (`d3dbbe8e…`, `88d4b8a9…`).
