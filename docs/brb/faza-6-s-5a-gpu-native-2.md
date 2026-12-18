# 6-S.5a-GPU-NATIVE-EXECUTION — kvm-gpu-2

Data 18.12.2026. **AKCEPTACJA-NATYWNA (kod 0)** według zatwierdzonej polityki `POLITYKA_GPU_NATYWNA_6S5A_v5`. Sesja wykonana raz, przez procedurę finalizacji R4, bez ponowień.

## 1. Autoryzacja, baza i przebieg

| Kontrola | Wynik |
|---|---|
| Gałąź | `feature/bootloader` |
| HEAD i `origin/feature/bootloader` | `563b4a60f028800d5161687884080e20d7cb2e85` |
| Drzewo robocze przed sesją i po kontroli integralności | czyste |
| Inwentarz wykonania | 1636/1636 zgodnych wpisów |
| Autoryzacja właściciela | zgodna z pełnym SHA-256 inwentarza i identyfikatorem `kvm-gpu-2` |
| `sprawdz` | kod 0, MemAvailable 5087 MiB |
| `uruchom` | kod 0, zakończono po komplecie obserwacji |
| `akceptuj` | kod 0, AKCEPTACJA-NATYWNA |
| Znacznik zużycia | utworzony 2026-12-18T12:18:07.231904+01:00, zachowany |
| Uruchomienia QEMU / sesje KVM / sesje TCG | 1 / 1 / 0 |
| Ponowienia | 0 |

Właściciel utworzył plik autoryzacji przed wykonaniem. Jego SHA-256 `80c01c578acf685c18dfb587118673024c77f2ca7d4e6a15637057bd54e19fce` jest zgodny przed i po sesji. Zatwierdzony inwentarz `920cfde1c85c761cffda1d790297e3bead2ff69ccb7fa6d49554cf158fe30872` sprawdzono przed uruchomieniem, w trybie `akceptuj` i po zakończeniu. Kanoniczny kontrakt `c3c6e932f2291c4231460eaa6c3e01335c6459806d9cdfcadaa597c68f7a7a00`, polityka v5 `1eccd5f20870c22cb6d6ef69db28a8c6caadb1373a63bd912beb82e1c428cc04`, `gpu-adapter-3` SHA-256 źródła `2f2d51402a3a9eb1abb5467c5260fd38f2e5edebc7cd3edc8f17512fc87fc84d`. Manifest 26 narzędzi związanych z zatwierdzonymi blobami Git pozostaje zgodny. Procedury, autoryzacji i zatwierdzonego kontraktu nie modyfikowano.

Wykonano kolejno dokładnie zatwierdzone tryby `sprawdz`, `uruchom`, `akceptuj` pliku `.brb-build/6s5a-gpu-native-2/procedura/preflight-i-sesja.sh`. Wywołania strażnika i uruchamiacza potwierdzają właściwe cgroup. Adapter zwrócił `qemu_kod: 0`, `powod: ZAKONCZONO-PO-OBSERWACJACH`, `iso_po: NIEZMIENIONE`. Oficjalna decyzja ma `natywna: true`, `tryb: natywny`, 332 spełnione kontrole, puste `blokady`, `odrzucenia`, `braki` oraz `obowiazkowe: {"G3": true, "G5": true}`. Treść JSON decyzji surowej i opublikowanej jest równoważna; kod procesu zgodny z decyzją. Raport przedstawia wynik wydany przez zatwierdzoną procedurę, bez powtórnego wydawania werdyktu.

## 2. Rozruch rzeczywisty i profil urządzenia

QEMU z pakietu `1:10.2.1+ds-1ubuntu3.4`, z OVMF `2025.11-3ubuntu7.4`. Rzeczywisty wektor w `sesja/kvm-gpu-2/polecenie.json` zawiera `-machine pc,hpet=on -cpu max -accel kvm -m 2G -smp 1 -nodefaults -no-user-config -vga none -device virtio-vga,disable-legacy=on,id=gpu0`. Zachowano pozostałe urządzenia kontraktu (audio none, intel-hda/hda-output, sieć e1000 restrict=on), `-display none`, jedno COM1 i QMP. OVMF CODE jest tylko do odczytu, VARS w prywatnej kopii sesji, GPU1-R jako CD-ROM tylko do odczytu. Brak `-S`, gdbstub, TCG, dodatkowych kontrolerów grafiki, zapisywalnego dysku gościa.

**Łańcuch OVMF → BRB → GPU1-R potwierdzony.** Z COM1:

```text
BdsDxe: starting Boot0002 "UEFI QEMU DVD-ROM QM00003 " from PciRoot(0x0)/Pci(0x1,0x1)/Ata(Secondary,Master,0x0)
[BRB] etap 1: wejscie UEFI
[BRB] etap 3: ELF64 poprawny (ET_EXEC, x86-64), PT_LOAD=4 wejscie=0x0000000000119622
[WEJSCIE64] stan CPU i kontrakt poprawne; baza fizyczna obrazu=0x000000007D0BF000 baza wirtualna=0x0000000000100000
[ROZRUCH] Wejscie natywne 64-bit: kontrakt przyjety.
[VIRTIO-GPU] Wykryto urzadzenie VirtIO-GPU na magistrali PCI (BDF 0:2.0)
[VIRTIO-GPU] Karta graficzna gotowa do pracy w trybie 2D.
[6S5A-G] SCENARIUSZ START GPU1
[6S5A-G] SCENARIUSZ ZAKONCZONY
```

BRB odczytał 9646160 B jądra ISO i wykonał weryfikację segmentów bajt po bajcie. Mapa wskazywała ACPI NVS m.in. `0x800000–0x808000`; podkład obrazu został przydzielony w `0x7d0bf000–0x7dd9a000`. GOP tryb 9, 1280×720, pitch 5120, framebuffer `0x80000000`, rozmiar 3686400 B. `ExitBootServices` zakończone po jednej próbie, status 0, ostateczna mapa i przekazanie poprawne. COM1 odnotował W+X=0 w tablicach przejścia, poprawne przyjęcie kontraktu przez jądro i uruchomienie PMM/VMM. Potwierdzeniem wykonania sterownika są niezależne surowe QMP, stan sterownika, kolejki i odpowiedzi controlq, odczyt rekordów oraz siedem obserwacji, poza samym uzyskaniem GOP.

| Pole | Rzeczywista wartość, potwierdzona wczesnym QMP i siedmioma obserwacjami |
|---|---|
| PCI BDF | `00:02.0` (bus 0, slot 2, funkcja 0), zgodny z BDF sterownika |
| Vendor / device | `1af4:1050` |
| Klasa PCI | `0x0300` |
| qdev_id | `gpu0` |
| Kontrolery wyświetlania | dokładnie jeden |
| Backend VirtIO | `/machine/peripheral/gpu0/virtio-backend`, `virtio-gpu`, device-id 16 |
| Wczesny status | `statuses: []`, `broken: false`, brak DRIVER_OK dopuszczalny w v5 |
| Status G0, G1, G2, G3, WZ i G5R | ACKNOWLEDGE, DRIVER, FEATURES_OK, DRIVER_OK; `broken: false` |
| Status G5 | `statuses: []` po resecie, `broken: false` |
| Cechy | profil 2D bez VIRGL i RESOURCE_BLOB |

Wczesny zbiór PCI/VirtIO został niezależnie związany z tym samym kontrolerem i wszystkimi punktami. Kontekst COM1 przed/po zbiorze miał 0 bajtów i brak znaczników; według v5 ma charakter diagnostyczny, bez ustalania stanu jądra przed wejściem. Surowe pliki QMP zachowano w `wczesne/` i `obs-*/`.

## 3. Siedem obserwacji i cele akceptacji

Każda obserwacja ma `status: PRZECHWYCONY`, poprawny numer, rekord wersji 2 o długości 19016 B (zdarzenie 96 B), spójny ślad dopisywany i nieruchomą VM (surowy status paused, zgodne rejestry przed i po). Polityka potwierdziła kontekst B dla wszystkich siedmiu punktów, w tym zweryfikowaną ścieżkę powrotu do okna (2 krawędzie), granice wywołań i niezależną translację stosu z tablic danej obserwacji, IF=0 i CPL=0. G3 i G5 obowiązkowe, spełnione.

| Punkt | Zdarzenia narastająco | Dowód zaakceptowany przez v5 |
|---|---:|---|
| G0-init | 11 | Publikacja zasobu 1, 1280×720, 900 stron. ATTACH z fence 2, TRANSFER, SET_SCANOUT, FLUSH; kursor 3, 4 strony, rozłączne zakresy PMM. |
| G1-kursor | 14 | UPDATE_CURSOR(3) i MOVE_CURSOR zakończone przez cursorq; bez zmiany liczników backingu i fence. |
| G2-modeset | 21 | Publikacja zasobu 2 w 1024×768, 768 stron. Zachowany poprzedni zasób 1 (900 stron), rozłączne zajęte ramki; brak wcześniejszego DETACH/zwolnienia. |
| G3-potwierdzenie | 26 | DETACH(1) potwierdzony fence 4, UNREF i dokładnie jedno zwolnienie 900 stron po rozstrzygnięciu; zasób 2 nadal aktywny. |
| WZ-wycofanie | 34 | Przygotowanie 800×600, ATTACH(1) fence 5 i DETACH(1) fence 6, wycofanie nieopublikowanej alokacji 469 stron. Zasób 2 nadal opublikowany, brak SET_SCANOUT zmieniającego aktywny scanout. |
| G5-reset | 44 | Żądanie resetu, potwierdzający odczyt statusu 0, następnie zwolnienie kursora 3 i bufora 2. Slot bez backingów i rekordów. |
| G5R-reinit | 52 | Ponowna inicjalizacja urządzenia, ATTACH kursora 3 fence 1 i zasobu 1 fence 2, nowe zajęte backingi, DRIVER_OK. |

### Wszystkie dwanaście celów z polityki v5

Tabela opisuje zakres potwierdzony przez oficjalną decyzję dla pozytywnego scenariusza oraz granice obserwacji. G4 jest warunkiem historycznym w definicji, poza siedmioma punktami kontraktu wykonawczego.

| Cel | Zakres potwierdzony i ograniczenie |
|---|---|
| A — inicjalizacja | G0/G5R, aktywny sterownik, kolejki, opublikowany zasób i ponowne zainicjalizowanie po resecie. |
| B — własność scanoutu i kursora | G0/G1/G2, właściwe zasoby 1, 2 i 3, różne żywe zakresy, prawidłowe stany PMM. |
| C — backing zachowany, gdy dostępny | G2/G3, stary backing zachowany przez publikację nowego, do rozstrzygnięcia po DETACH. |
| D — udana wymiana zwalnia tylko niedostępne | G3, 900 stron starego zasobu zwolnionych po potwierdzeniu, nowy zasób 2 pozostaje zajęty. |
| E — zmiana rozdzielczości | G2, 1280×720 → 1024×768 z właściwą kolejnością komend. |
| F — wycofanie i poprzedni scanout | WZ, poprzedni scanout zachowany, przygotowany tryb 800×600 wycofany. Nie wykonano G4 — odmowy SET_SCANOUT przez urządzenie. |
| G — porażki bez przedwczesnego zwalniania | G3 i ślad globalny wykazują brak zwolnienia przed potwierdzeniem; pozytywna sesja nie wywołała odmowy G4 ani niepotwierdzonego resetu. Natywne ścieżki tych porażek pozostają niezaobserwowane. |
| H — brak ponownego użycia id z nierozwiązanym backingiem | Ślad globalny sprawdzony przez v5; id 1 użyty ponownie po rozstrzygnięciu starego zasobu, a następnie po resecie i wycofaniu. |
| I — potwierdzenie resetu przed zwolnieniem | G5, kolejność i rzeczywista wartość odczytu statusu sterującego decyzją potwierdzone. |
| J — retencja terminalna identyfikowalna | G5, stan rekordów i slotu sprawdzony, brak rekordów zatrzymanych i odmów po udanym resecie. Retencja terminalna przy niepotwierdzonym resecie nie wystąpiła w tej sesji. |
| K — spójność niezwiązanego PMM | Pełne bitmapy i liczniki wszystkich siedmiu obserwacji, niezmienione `g_odmowy_sanityzacji` i `g_zatrzymane_ramki`, zakresy backingu przypisane dokładnie. |
| L — brak sukcesu wnioskowanego z braku paniki | Decyzja opiera się na 332 spełnionych kontrolach, kompletnym dossier, surowych odpowiedziach urządzenia, rekordach i zobowiązaniach wykonania. |

## 4. G3 — fence i zwolnienie backingu

Zatwierdzony dekoder rekordu v2 odczytuje ze źródła `obs-03-G3-potwierdzenie/g_diag6s5ag_dowod.bin` następującą kolejność, zgodną z decyzją v5.

| seq | Zdarzenie | Dowód |
|---:|---|---|
| 22 | BACKING DETACH(1), polecenie `0x0107` | `used_len=24`, `deskryptor=24`, `zlecony_zasob=1`, `typ=0x1100` (`OK_NODATA`), `flagi=1` (`FLAG_FENCE`), `fence_id=4` zgodny z żądaniem i `backing_fence_id`. |
| 23 | KOMENDA UNREF(1), `0x0102` | `used_len=24`, `typ=0x1100`, sukces, po DETACH. |
| 24 | ROZSTRZYGNIECIE | rid 1, `vaddr=0xffff900010000000`, niedostępny, 900 stron. |
| 25 | ZWOLNIENIE | 900 stron, wynik 1, zakresy fizyczne identyczne z alokacją. |
| 26 | PUNKT G3 | licznik wolnych ramek 502772, brak odmów. |

Zwolnione przedziały (adres fizyczny początku, liczba stron): `0x2556000 × 1`, `0x2558000 × 512`, `0x2759000 × 387` — łącznie 900. Wszystkie ramki WOLNE w bitmapach G3, żadne nie należą do żywego backingu. Zasób 2, `vaddr=0xffff900014000000`, 768 stron, pozostaje aktywny i ZAJĘTY. Polityka sprawdziła jedno rozstrzygnięcie i jedno udane zwolnienie, równość fizycznych zakresów alokacji i zwolnienia oraz chronologię fence → rozstrzygnięcie → zwolnienie. Niezależnie zweryfikowano 27 zakończeń controlq w całym śladzie z rzeczywistymi długościami i typami odpowiedzi, powiązaniem deskryptora i polecenia. Przydzielony obszar odpowiedzi 16384 B jest zgodny z produkcyjnym kontraktem. Fence dotyczy odpowiedzi controlq tej kolejki w granicach polityki.

## 5. G5 — reset i zwolnienie

Źródło `obs-05-G5-reset/g_diag6s5ag_dowod.bin` oraz odpowiadające mu QMP i bitmapy. Po wcześniejszych poleceniach (seq 35–37) potwierdzenie resetu jest podstawą zwolnienia backingów.

| seq | Zdarzenie | Dowód |
|---:|---|---|
| 38 | RESET_ZADANIE | zapis statusu 0 do urządzenia G_DEV |
| 39 | RESET_POTWIERDZONY | odczytana wartość statusu 0, `c=1` (pierwszy i ostatni odczyt), `e=1` (rzeczywisty odczyt sterujący decyzją) |
| 40 | ROZSTRZYGNIECIE | zasób kursora 3, `vaddr=0xffff90000c000000`, 4 strony |
| 41 | ZWOLNIENIE | kursor 3, 4 strony, wynik 1 |
| 42 | ROZSTRZYGNIECIE | zasób bufora 2, `vaddr=0xffff900014000000`, 768 stron |
| 43 | ZWOLNIENIE | bufor 2, 768 stron, wynik 1 |
| 44 | PUNKT G5 | licznik wolnych ramek 503583, brak odmów |

Zakresy kursora: `0x2551000 × 1`, `0x2553000 × 3`. Zakresy bufora: `0x28dc000 × 1`, `0x28de000 × 512`, `0x2adf000 × 255`. Razem 772 strony GPU, równe zakresom pierwotnych alokacji, stan WOLNA. Dwa zwolnienia po potwierdzającym odczycie, brak `RESET_NIEPOTWIERDZONY`, `virtio_gpu_reset` zwrócił true, slot został zwolniony. QMP status pusty jest obserwacją stanu urządzenia po tej operacji; chronologię ustala zapis surowego rekordu. Następnie G5R potwierdził reinicjalizację tego samego urządzenia i nowe backingi.

## 6. PMM i własność pamięci

Z `spelnione` oficjalnego werdyktu, odczyt obu pełnych bitmap dla każdego punktu. Bit 1 bitmapy dostępności oznacza ramkę zarządzaną, zaś bit 1 mapy alokacji oznacza wolną. Wolne są podzbiorem zarządzanych, `pmm_pobierz_wolne_ramki()` jest zgodny z popcount mapy wolnych. Stan żywych i zwolnionych backingów został ustalony z zakresów fizycznych i obu map.

| Punkt | Zarządzane | Wolne | Zajęte |
|---|---:|---:|---:|
| G0 | 516124 | 502642 | 13482 |
| G1 | 516124 | 502642 | 13482 |
| G2 | 516124 | 501872 | 14252 |
| G3 | 516124 | 502772 | 13352 |
| WZ | 516124 | 502772 | 13352 |
| G5 | 516124 | 503583 | 12541 |
| G5R | 516124 | 502640 | 13484 |

Wzrost wolnych ramek G2→G3 wynosi dokładnie 900. W G5 liczba zwolnionych ramek GPU (772) wynika z zakresów zdarzeń; całkowita zmiana licznika PMM wynosi 811. Własność 772 ramek GPU potwierdzono indywidualnie, a pozostałe 39 ramek nie zostało przypisane tym zdarzeniom backingów. `g_odmowy_sanityzacji` i `g_zatrzymane_ramki` bez zmian. Polityka potwierdziła spójność PMM i każdy wymagany stan backingu, w tym rozłączność i tożsamość fizycznych zakresów. Historyczne granice obrazu, W^X, R1B i stos pozostają dowodami statycznymi związanymi z niezmienionym artefaktem.

## 7. Zasoby i zakończenie

MemAvailable przed zużyciem autoryzacji 5095 MiB. Sesję ograniczono przez MemoryHigh 2816M, MemoryMax 3G, MemorySwapMax 256M, CPUQuota 300%, budżet adaptera 300 s, uruchamiacza 400 s i zewnętrzny timeout 420 s. Akceptacja offline limit 768M/1G/swap 0, budżet 900 s. Wyniki obu strażników OK, brak interwencji, OOM oraz oom_kill.

| Miara | Sesja natywna | Akceptacja offline |
|---|---:|---:|
| Czas uruchamiacza | 44,56 s | 1,55 s |
| Czas adaptera/QEMU | 42,7 s | — |
| Minimalne MemAvailable | 4960 MiB | 5105 MiB |
| Szczyt pamięci scope (`memory_peak_scope_mib`) | 299,3 MiB | 52,3 MiB |
| Maksymalna próbka pamięci obciążenia strażnika | 206 MiB | 8 MiB |
| Szczyt swap scope | 0 MiB | 0 MiB |
| Szczyt pamięci agenta | 1016 MiB | 1002 MiB |
| PSI max some10 / parent full10 | 0,0 / 0,0 | 0,0 / 0,0 |
| OOM / OOM kill / alarmy | 0 / 0 / 0 | 0 / 0 / 0 |

`-m 2G` określa pamięć gościa; użycie pamięci fizycznej hosta wynika z pomiaru cgroup. Oba uruchamiacze i bramki wewnętrzne zakończyły się kodem 0. `ZUZYTA.json` wiąże nonce sesji z kontraktem, inwentarzem i zgodą właściciela; pozostał na miejscu. Autoryzacja definitywnie zużyta, 0 ponowień.

## 8. Integralność po sesji i dowody

Ponowiono kontrolę historycznych inwentarzy GPU-NATIVE-PREP (192 wpisy), GPU-NATIVE-ADAPTER (794), GPU-DESKTOP-OWN-R (9307), GPU-MODESET-R (3418), GPU-NATIVE-FINAL (4724), GPU-PROFILE-R (212), GPU-PROFILE-AUD-R (163), zablokowanej finalizacji (27), finalizacji kvm-gpu-1 (382), jego dossier (6), dowodów końcowych (33) i etapu wykonania (65). Wszystkie historyczne inwentarze i odpowiadające im dane weryfikowano zgodnie z finalizacją R4 (wpisy historycznych źródeł względem właściwych blobów). Historyczny inwentarz wykonania kvm-gpu-1 104 wpisy pozostaje identyczny z R4, z udokumentowanym dryfem trzech plików hosta oraz dwiema rozbieżnościami wspólnych ścieżek EFI, odzyskanymi w R4 w odrębnych ścieżkach. Dwie odzyskane referencje zachowały pełne SHA-256 i tryb tylko do odczytu. Wspólne ścieżki nadal mają udokumentowane zmienione tożsamości. Historyczny `kvm-gpu-1` zachowuje ODRZUCONE, kod 1, 0/7 obserwacji, G3/G5 niezweryfikowane i zużytą autoryzację. Raporty BLOCKED oraz lokalne dowody BRB-DEV-WORKFLOW-R zachowano.

| GPU1-R i referencje | Pełny SHA-256 — zgodny przed i po |
|---|---|
| ISO GPU1-R | `9adf37931b816dfea7703a76942f1894674e4b7c5a00a9f6b34f918e1b6be69e` |
| ELF | `58519fb8b733ea507128383351d69065a99455cd0fefe14bf1eac6d590d8ff0b` |
| Stripped ELF | `460cc88a06d49db2d79f340fe4a55efad118699593f285a2e59a77920a1dc7a2` |
| Układ kanoniczny | `d699040e7660b666be3b082eede095618d111c41323ce1a62b05aec66d698051` |
| Odzyskany BRB EFI | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` |
| Odzyskany installer EFI | `30d596b7fe3eebab917da381edff280744b14854d573b226ef421721b8b2a06e` |

Pełna kontrola po sesji objęła 1636/1636 wpisów inwentarza wykonania, właściwe mapowania hosta, pakiety, politykę, narzędzia i zgodność odzyskanych referencji z rzeczywistymi bajtami El Torito oraz ISO. Ponownie zweryfikowano wszystkie 268 wpisów 7A i 301 wpisów 7C oraz kompletność ich zbiorów ścieżek. Wszystkie zgodne, bez braków i nadmiaru. Nie modyfikowano surowego dossier ani plików decyzji. Po tych kontrolach dodano jedynie niniejszy raport w śledzonym drzewie.

W przestrzeni `.brb-build/6s5a-gpu-native-2/`:

| Plik | SHA-256 |
|---|---|
| `procedura/inwentarz-wykonania.json` (1636 wpisów) | `920cfde1c85c761cffda1d790297e3bead2ff69ccb7fa6d49554cf158fe30872` |
| `ZUZYTA.json` | `455df848469d08b0a793531db85a8d1b5aa937087bcef9ca0d04649fbea1df65` |
| `sesja/kvm-gpu-2/polecenie.json` | `45f8862ba7d94eaad2fdfd241ac4a70882d5d2494bfd734d5dd1775bf5d67ebe` |
| `sesja/kvm-gpu-2/com1.log` | `e04be397d3382f0ddd76b558816dfd0d635c22bac4149d0b4b63fbde89ba2ed5` |
| `sesja/kvm-gpu-2/dowody.json` | `d1c025ab87cce32bd97d31fa8f6665cb286bc1cd1ee266af25b83b9f4b8eb3b8` |
| `wyniki/decyzja-surowa-kvm-gpu-2.json` | `c5de3d7854bd67522c73d594d730e277887d20cf6cdd9ee244ae58cb41fbe0b5` |
| `wyniki/decyzja-kvm-gpu-2.json` | `f02c5452fb7464387d4e2205e8b9f566b06422e5d9faeea356ae1703a51d1713` |
| `wyniki/dowody-kvm-gpu-2.sha256` (268 wpisów) | `3c911529b3fd7c1618070f0823554b1bb30e4b6f9e959299add9a82d5dcc09d1` |
| **`wyniki/dowody-koncowe-kvm-gpu-2.sha256` (301 wpisów)** | **`ac15e95314fe58fe8a60112ace4be120c7134482f961b65b3c0b50b45ad70e4e`** |

Dodatkowe zapisy kontroli przed i po, bez nadpisywania historycznych materiałów, w `.brb-build/6s5a-gpu-native-2-wykonanie/`: `preflight.log`, `uruchom.log`, `akceptuj.log`, `historia-przed.log`, `historia-po.log`, `integralnosc-po.log` oraz JSON zestawień historii. Inwentarz 7C obejmuje kompletną przestrzeń sesji i pomija własny wpis zgodnie z procedurą.

## 9. Ograniczenia i decyzja właściciela

Weryfikacja dotyczy zatwierdzonego scenariusza GPU1-R na QEMU/KVM z `virtio-vga` 2D. Nie obejmuje sprzętu fizycznego ani IOMMU. Fence nie jest globalną barierą DMA, a status resetu 0 nie stanowi samodzielnego dowodu jawnego zatrzymania DMA. Zasady przydziału/zwalniania oceniono z całego śladu i map PMM. G4 nie został wykonany. WZ jest odrębnym, zwykłym wycofaniem. W każdym dossier pola `migawka_zrodla_niekompletne` zawierają `cpu` i `segmenty-obrazu` (ogólne źródła migawki); zachowano te wpisy w oryginale. Polityka GPU v5 używa wymaganych surowych rejestrów, ELF, tablic stron i stosu; oficjalna decyzja nie raportuje braków według swoich kryteriów. Wyniku nie rozszerza się na pełną walidację pozostałych audytów migawki. Hipoteza zgodności GOP virtio-vga z konkretnym GPU1-R została rozstrzygnięta pozytywnie dla tej sesji.

Proponowany plik do commitu: wyłącznie `docs/brb/faza-6-s-5a-gpu-native-2.md`. Wszystkie dowody wykonawcze i raporty finalizacji pozostają w istniejących lokalnych przestrzeniach `.brb-build/`. Bez commitu, pushowania, zmiany źródeł produkcyjnych, narzędzi akceptacji i przebudowy artefaktu. Fazy 6-S.5a i ZT-12 pozostają otwarte. 6-S.5b nie rozpoczęto.

**AKCEPTACJA-NATYWNA — kvm-gpu-2, 7/7 obserwacji, G3 i G5 potwierdzone, autoryzacja zużyta.**
