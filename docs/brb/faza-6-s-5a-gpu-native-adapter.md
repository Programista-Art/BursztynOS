# Faza 6-S.5a-GPU-NATIVE-ADAPTER — ograniczona integracja obserwacji i akceptacji natywnej VirtIO-GPU

**Status:** INTEGRACJA ZAKOŃCZONA, WERYFIKACJA HOSTA ZAKOŃCZONA — czeka na akceptację właściciela.

| Pozycja | Wartość |
|---|---|
| QEMU launches | **0** (QEMU, KVM i TCG nie były uruchamiane) |
| Native acceptance | **NOT PERFORMED** |
| Future native execution authorization | **NOT GRANTED** |
| Sesja `kvm-gpu-1` | nie przygotowano do uruchomienia, nie uruchomiono; projekt jest nieuruchamialny |
| Sesje `kvm-gpu-f1`–`f4` | nie przygotowano |
| G4 | nie oznaczono jako ukończone |
| Zmiany produkcyjne (GPU, PMM, VMM, HHDM, scheduler, loader) | brak |
| Przebudowa artefaktów | brak (GPU1 i produkcja bez zmian) |
| Commit, push, gałąź | brak |

Przestrzeń dowodów: `.brb-build/6s5a-gpu-native-adapter/` (inwentarz końcowy: `inwentarz-gpu-native-adapter.sha256`).

---

## 1. Linia bazowa repozytorium

- HEAD = `origin/feature/bootloader` = `067908818b714d817710bec2e87e7e5887fd92ef` (rodzic `15c1329`). Na początku etapu drzewo śledzone było czyste.
- Commit PREP zawiera dokładnie 7 plików, wszystkie w trybie 100644. Skrót na dysku = skrót w commicie = skrót testowany:
  - raport `808fdebb`;
  - `gpu_natywne_6s5a.py` `25c850c9`;
  - `diag6s5ag_kernel.inc` `8663ecde`;
  - `diag6s5ag_virtio_gpu.inc` `06ae17f0`;
  - `diag6s5ag_wspolne.h` `982166b3`;
  - `zastosuj_latke_g.py` `ebe0422b`;
  - test `358da565`.
- Różnica `15c1329..HEAD` w `jadro`, `sterowniki`, `programy`, `biblioteki` i `Makefile` jest pusta. Brak zmian trybów plików.
- Artefakty użyte bez przebudowy:
  - GPU1: ELF `55c7a903…`, stripped `445875ae…`, ISO `350e8a0b…`, nakładka `ebe0422b…`, układ kanoniczny `afe64cd3…`;
  - produkcja: ELF `f93a02ea…`, stripped `b988d35f…`.
- Układ GPU1 odtworzony z ELF polityką v2 (`gpuad-uklad-1`) jest bajtowo identyczny z układem PREP (`afe64cd34aee…`). Zmiany v2 nie dotknęły `SYMBOLE`, `wyrazenia_ukladu` ani `zbuduj_uklad`.

## 2. Dowody historyczne

Skrypt `historia/weryfikuj_historie_adapter.py` wykonuje deklaratywną część zachowanego skryptu PREP (`ae5eb94c…`) i dodaje wpisy GPU. Przebieg `gpuad-historia-1` zakończył się kodem 0, wynik OK:
- wszystkie inwentarze historyczne zgodne;
- LOADER-OWN-FIX: 202 wpisy (200 sprawdzonych, 2 niestabilne wykluczone tak jak w oryginale);
- **GPU-NATIVE-PREP:** 192/192, pełny SHA `74a6135627a7064463e06b3b58a930914f9f90096093abbbaba0c7bd2910c982`;
- 12 tożsamości historycznych i 6 tożsamości GPU (ELF, stripped, ISO, nakładka, projekt kontraktu PREP `38752ff4…`, tożsamość PREP `cc65fb32…`) ZGODNE; układ ZGODNY.

Nie regenerowano żadnego historycznego inwentarza ani decyzji. Dokument PREP pozostał nietknięty. Poprawki trafiły do `docs/brb/faza-6-s-5a-gpu-native-prep.ERRATA-1.md` (§9 niżej).

## 3. Adapter GPU (`narzedzia/brb/sesja_gpu_6s5a.py`, `gpu-adapter-1`)

To izolowana warstwa. Adapter nie powiela wspólnej infrastruktury i używa jej bez zmian:

| Funkcja | Źródło (niezmienione) |
|---|---|
| profil 6-S.5a, `polecenie_qemu`, ścisły parser rejestrów, `wstrzymana`, zapis atomowy, kody wyjścia, `mem_available_mib` | `sesja_kvm3_6s5a` |
| zapis pliku dowodu ze skrótem (`x`, fsync) | `sesja_awaryjna_6s5a.zapisz_plik` |
| zrzut stosu 512 B (aktywny CR3, bajty spod PA) | `kontekst_v6_6s5a.zrzut_stosu` → `sesja_awaryjna_6s5a.zrzut_stosu` |
| `ZrodloQMP` (nowy czytnik na obserwację), `zbierz_migawke` / `zapisz_migawke` / `wczytaj_migawke` | `migawka_6s5a` |
| walker PT, `czytaj_zmienna` | `audyt_tablic` (przez `ZrodloQMP`) |
| transport QMP, OVMF, wyłączność QEMU | `uruchom_ovmf`, `blokada_qemu` |

Obserwacja w oknie `[6S5A-G] PUNKT <n> OKNO ms=4000` przebiega tak:
1. `stop`, surowy `query-status`;
2. surowy `info registers`, sparsowany ściśle;
3. bajty symboli GPU z układu (rekord, sterownik, urządzenia VirtIO, obie bitmapy PMM, liczniki sanityzacji), odczytane przez CR3 tej obserwacji;
4. stos 512 B;
5. migawka (staging → weryfikacja → publikacja; manifest zapisany w obserwacji);
6. surowe `query-pci`, `x-query-virtio` oraz `x-query-virtio-status` dla ścieżki z `x-query-virtio` tej obserwacji (pełne odpowiedzi, także błędy; brak jednoznacznej ścieżki oznacza brak statusu, bez zgadywania);
7. drugi surowy `info registers` i `query-status`;
8. `cont`.

Inne elementy adaptera:
- 7 punktów musi przyjść w dokładnej kolejności kontraktu. Okno pominięte, zdublowane lub poza kolejnością kończy sesję (`POZA-KOLEJNOSCIA-LUB-POMINIETY`).
- Adapter **nie zapisuje żadnych pól logicznych kontekstu**: brak `vm_nieruchoma`, `kontekst_ok` i `rip_powrot_do_okna`.
- Trwałość jest związana z sesją: `katalog_sesji` przyjmuje wyłącznie `kvm-gpu-<n>`, odrzuca dowiązania w ścieżce i katalog istniejący. Dossier v2 (`dowody.json`, zapis atomowy) zawiera `tryb` (`natywny` / `syntetyczny`) oraz `wykonanie.nonce` procedury.
- Pętla `petla_obserwacji` i zapis `zapisz_dossier` są wspólne dla sesji natywnej i integracji syntetycznej; test syntetyczny wykonuje dokładnie ten kod.
- `przebieg` (QEMU) działa wyłącznie z `--wykonaj-kvm` i kontraktem ZATWIERDZONY z `narzedzia_commit` i nonce. Bez tej flagi wykonuje tylko kontrolę tożsamości i polecenia, kończy kodem 10 i nie uruchamia QEMU.
- Kontrola startowa:
  - kontrakt (formalnie);
  - tożsamość związana skrótem z kontraktem;
  - ELF, stripped i ISO zgodne z tożsamością; ELF zgodny z kontraktem;
  - układ GPU1;
  - manifest narzędzi z kontraktu: pliki na dysku i **załadowane** moduły.

Wspólne moduły nie zmieniły się, więc nie ma konsekwencji dla manifestów historycznych. Manifest GPU (§12) to domknięcie przechodnie od punktów wejścia GPU.

## 4. Profil maszyny (walidacja syntetyczna, bez uruchamiania)

`profil_gpu()` to zatwierdzony `S.PROFIL_QEMU` z jedną zmianą: `-vga std -global VGA.vgamem_mb=64` → `-vga none -device virtio-gpu-pci`. Efektywne polecenie:

```
qemu-system-x86_64 -machine pc,hpet=on -cpu max -accel kvm -m 2G -smp 1 -nodefaults -no-user-config -vga none
  -device virtio-gpu-pci -audiodev none,id=snd -device intel-hda -device hda-output,audiodev=snd
  -netdev user,id=n1,restrict=on -device e1000,netdev=n1
  -drive if=pflash,format=raw,unit=0,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd
  -drive if=pflash,format=raw,unit=1,file=<sesja>/OVMF_VARS_4M.prywatna.fd
  -drive if=none,id=cd0,media=cdrom,readonly=on,format=raw,file=<ISO GPU1> -device ide-cd,drive=cd0,bootindex=1
  -boot strict=on -serial file:<sesja>/com1.log -qmp unix:<sesja>/qmp.sock,server=on,wait=off -display none
```

`sprawdz_polecenie` (testy `TestProfil`) wymaga:
- KVM, `pc,hpet=on`, 1 vCPU, 2G;
- `-nodefaults`, `-vga none`, `-display none`;
- dokładnie jednego `-device virtio-gpu-pci` bez właściwości (2D: brak `blob`, brak wariantu GL);
- dokładnie jednego portu szeregowego (plik) i jednego QMP (unix);
- OVMF CODE tylko do odczytu, prywatnej kopii VARS (nie systemowej) i ISO tylko do odczytu.

Odrzuca: `-vga std`, `VGA`, `virtio-vga`, `virtio-gpu-gl-pci`, `blob=true`, `bochs-display`, `ramfb`, drugie GPU, TCG, drugi port, `-vnc`, `-s`/`-gdb`, `-smp 2`, wspólne VARS, ISO zapisywalne.

Bufor ramki firmware nie jest dowodem. Tożsamość urządzenia wynika wyłącznie z surowych `query-pci` i `x-query-virtio*` każdej obserwacji (§5).

Różnica względem tożsamości PREP: `profil_maszyny.monitor` wymienia tam „gdbstub”. Adapter, jak sesje V6, używa wyłącznie QMP i odrzuca gdbstub (ERRATA-1 E4).

Wersja QEMU: pakiet `1:10.2.1+ds-1ubuntu3.3`, sprawdzony przez `dpkg-query` bez uruchamiania. Schematy `PciInfo`, `VirtioInfo` i `VirtioStatus` sprawdzono w lokalnej dokumentacji `qemu-qmp-ref`. `x-query-virtio*` są niestabilne (`x-`): błąd albo zmiana schematu daje NIEKOMPLETNE i nigdy sukces.

## 5. Weryfikacja surowych odpowiedzi (polityka `POLITYKA_GPU_NATYWNA_6S5A_v2`)

**BACKING** (`wynik_wyliczony`, `klasa_odpowiedzi`):

| Surowy typ odpowiedzi | Klasa |
|---|---|
| `OK_NODATA` (0x1100) | 1 |
| 0x1200–0x12FF (błąd urządzenia) | 2 |
| inny, w tym 0 (odpowiedź niezapisana) i `OK_*` z danymi | brak dowodu → 3 (NIEROZSTRZYGNIETA) |

Reguły:
- Klasa jądra (`przed`) różna od klasy surowej daje **SPRZECZNA (9)**, a następnie ODRZUCONE.
- Echo `FLAG_FENCE` i `fence_id == wysłany` to warunek **konieczny**, nie wystarczający: odpowiedź błędu z pasującym fence pozostaje **ODRZUCONA**.
- Brak echa albo inny `fence_id` daje NIEROZSTRZYGNIETA.
- NIEROZSTRZYGNIETA i ODRZUCONA nigdy nie uzasadniają zwolnienia (ślad globalny: rozstrzygnięcie „niedostępny” tylko po potwierdzonym DETACH z fence po ATTACH albo po potwierdzonym resecie).
- Stany NIEWYSLANA / POTWIERDZONA / ODRZUCONA / NIEROZSTRZYGNIETA są zachowane.
- Związek z poleceniem: `polecenie` i `resource_id` zdarzenia, wysłany `fence_id` (`b`) oraz typ i fence odpowiedzi (`c`, `d`) pochodzą z tego samego zdarzenia `virtio_gpu_execute_locked`.

**Ograniczenie instrumentacji (nakładka bez zmian, raport zgodnie z dyrektywą):**
- `used_len` nie jest zapisywany w rekordzie. Poprawność długości wynika wyłącznie z klasyfikacji produkcyjnej `finish_completion` (zła długość nigdy nie daje POTWIERDZONA). Brakująca dana do bezpośredniej weryfikacji: `used_len` i `resp_len` każdej odpowiedzi BACKING.
- `RESET_POTWIERDZONY.a` to stała `VIRTIO_STATUS_RESET`, a nie odczytana wartość. Hak leży wyłącznie w gałęzi `virtio_pci_get_status(dev) == VIRTIO_STATUS_RESET`. Niezależne potwierdzenie po stronie urządzenia daje surowy `x-query-virtio-status` w G5 (`statuses == []`).

Żadne z tych ograniczeń nie blokuje G3 ani G5, więc nakładki nie zmieniano. Zmiana wymagałaby przebudowy GPU1, a to wymaga osobnej decyzji właściciela.

**Urządzenie (`ocen_qmp`, każda obserwacja):**
- `query-pci` (z urządzeniami za mostkami): dokładnie jedno 1af4:1050 klasy 0x0380 pod BDF z `g_virtio_devices` i rekordu; **żaden inny kontroler klasy 0x03xx**;
- `x-query-virtio`: dokładnie jedno `virtio-gpu`;
- `x-query-virtio-status`: ścieżka z `x-query-virtio`, `device-id` 16, `broken` false, brak `VIRTIO_GPU_F_VIRGL` i `VIRTIO_GPU_F_RESOURCE_BLOB`, brak FAILED / NEEDS_RESET i nieznanych statusów;
- `DRIVER_OK` w G0–WZ i G5R;
- `statuses == []` w G5 (stan urządzenia, nie kolejność zwolnień).

Błąd QMP albo niezgodny schemat daje NIEKOMPLETNE.

## 6. PMM

`liczniki_pmm`:
- zarządzane = `popcount(mapa_dostepnosci)`;
- wolne = `popcount(mapa_bitowa AND mapa_dostepnosci)`;
- zajęte = zarządzane − wolne.

Wymagania w każdym punkcie:
- obie mapy pełne (pokrycie 4 GiB);
- wolne ⊆ zarządzane (`popcount(mapa_bitowa) == wolne`);
- licznik jądra `pmm_pobierz_wolne_ramki() == popcount(mapa_bitowa)` (definicja `pmm.cpp`).

Zakresy ramek (`stan_zakresow`, bez zmian):
- wyrównanie, domena i dokładne zakresy alokacji;
- ramka zwolniona: WOLNA i zarządzana;
- ramka żywego backingu: ZAJĘTA, czyli zarządzana i niewolna; ramka niezarządzana nie jest „zajęta”.

Sformułowanie PREP §9 było błędne, a implementacja poprawna. Poprawka: ERRATA-1 E1. Reguła akceptacji się nie zmieniła; liczniki dodano jawnie.

## 7. Własność w czasie (G3, G5)

**G3:** stary zasób 1 → jego zakresy PA (ze zdarzenia ALOKACJA) → `DETACH(1)` z fence → zakończenie → fence zweryfikowany z surowej odpowiedzi → `ROZSTRZYGNIECIE` „niedostępny” → `ZWOLNIENIE` (wynik 1, zakresy == zakresy alokacji) → późniejszy stan PMM (ramki WOLNE, backing zasobu 2 ZAJĘTY). Kolejność wynika ze śladu (`seq`), a nie z mapy końcowej.

**G5:** `RESET_ZADANIE(dev)` → `RESET_POTWIERDZONY` (hak tylko w gałęzi odczytu statusu 0) → status urządzenia `[]` w surowym `x-query-virtio-status` → zwolnienia kursora 3 i bufora 2 (zakresy == alokacje) → wyniki → końcowy stan PMM i sterownika.

Zasady G5:
- żadne zwolnienie ani rozstrzygnięcie nie może poprzedzać potwierdzenia;
- `RESET_NIEPOTWIERDZONY` daje odrzucenie;
- zwolnienie bez potwierdzenia daje „przedwczesne zwolnienie”.

Rozmieszczenie haków sprawdzono w skopiowanym `virtio_gpu.cpp` GPU1:
- 87 `alokacja`; 94/96 wokół `gpu_fb_free`;
- 708/714 `komenda`; 839 ATTACH; 1058 DETACH (z fence);
- 1086/1120 `rozstrzygniecie`;
- 2386 `RESET_ZADANIE` przed `set_status(0)`; 2397 `RESET_POTWIERDZONY` tylko w gałęzi `== RESET`; 2409 `RESET_NIEPOTWIERDZONY` z powrotem bez zwolnień.

Ograniczenie: **nie twierdzimy, że obserwujemy całe DMA**. Fence nie jest globalną barierą DMA, a status 0 urządzenia nie dowodzi wyciszenia DMA spoza modelu VirtIO (brak IOMMU, które jest poza zakresem).

## 8. Rozdzielenie werdyktów: syntetyczny i natywny

| Wywołanie | Najlepszy możliwy wynik | Kod |
|---|---|---|
| `decyduj_predykat` (predykat GPU bez kontekstu i wykonania; testy PREP) | `PREDYKAT-SPELNIONY` | 11 |
| `decyduj --tryb syntetyczny` (dossier `tryb: syntetyczny`) | `AKCEPTACJA-TESTOWA` | 10 |
| `decyduj --tryb natywny` | `AKCEPTACJA-NATYWNA` | 0 |

Wymagania trybu natywnego:
- kontrakt ZATWIERDZONY z `narzedzia_commit` (PROJEKT daje ZABLOKOWANE);
- dossier `tryb: natywny` (dossier syntetyczne daje ODRZUCONE);
- predykat i kontekst jak w trybie syntetycznym;
- **wiązanie wykonania** (`ocen_wykonanie`, przestrzeń nazw procedury):
  - `ZUZYTA.json` = sesja, nonce dossier, `sha256_json(kontrakt)` i skrót pliku inwentarza wykonania;
  - inwentarz wykonania wiąże kontrakt i sesję;
  - `ZATWIERDZENIE-WLASCICIELA.txt` (3 wiersze) dotyczy dokładnie tego inwentarza i tej sesji;
  - uruchamiacz tej sesji z limitami 2816M / 3G / swap 256M, kod adaptera 0, wynik strażnika OK, 0 OOM, brak `znacznik.json`;
  - kompletny inwentarz dowodów sesji: każdy plik ze zgodnym skrótem, bez nadmiaru i braków.

Model zaufania: lokalna przestrzeń nazw właściciela, a jedynym zapisującym jest procedura. Podpisu kryptograficznego nie ma i nie powstał nowy globalny framework zaufania. Bramkę i format zatwierdzenia wzięto z V6-OBS-R.

`wynik_decyzji` zawiera `tryb` i `natywna` (true wyłącznie dla `AKCEPTACJA-NATYWNA`).

Defekt PREP, czyli AKCEPTACJA-NATYWNA z syntetycznego dossier, jest usunięty (ERRATA-1 E2).

## 9. Kontekst obserwacji (V6-OBS-R / FAIL-AUD-R)

`ocen_kontekst` działa dla **każdej** z 7 obserwacji:
- stan zatrzymania liczony z surowych `query-status` (`paused`, `running` false) przed i po oraz z identyczności obu surowych zrzutów rejestrów;
- IF=0 i CPL=0 ze ścisłego parsera;
- numer obserwacji równy pozycji w kontrakcie;
- stos wymagany zawsze, także dla ścieżki A (K5);
- migawka tej obserwacji: prosta nazwa katalogu i manifest równy skrótowi z chwili przechwycenia (podmiana daje ODRZUCONE);
- `kontekst_v6_6s5a.ocen_punkt`: ścieżka A (RIP w oknie z ELF) albo B (CFI, miejsca wywołań), K1–K5.

K4 sprawdza, że rejestry punktu są równe `rejestry_tekst` migawki oraz zgodność sesji, punktu i numeru. K5 tłumaczy strony stosu niezależnie z tablic **tej samej** migawki: PA walkera == PA ścieżki == PA adaptera, strona supervisor i zapisywalna.

Pola logiczne adaptera nie są dowodem: nie ma białej listy zegara i nie używa się shimu `AW.w_oknie`.

## 10. Integracja syntetyczna bez QEMU (`testy/test_6s5a_gpu_native_adapter.py`, `testy/fikstura_gpu_6s5a.py`)

Nie powstał drugi framework. Fikstura składa się z istniejących elementów:
- `fikstura_kvm3.Natywna` / `QmpNatywny`: świat stron zakodowany do surowej pamięci fizycznej, atrapa QMP;
- `elf_v6_obs_r.zbuduj`: syntetyczny ELF z oknem audytu, CFI i stosem;
- `test_6s5a_gpu_native_prep.Model`: przebieg GPU1 zgodny z produkcyjnym sterownikiem.

Bajty GPU i obie mapy PMM każdego punktu leżą pod PA przetłumaczonym z tablic świata, a adapter czyta je rzeczywistą ścieżką (`ZrodloQMP` → walker → `pmemsave`). Surowe odpowiedzi QMP mają schemat QEMU 10.2. Atrapa sesji przełącza świat przy `cont` i publikuje linie COM1 jak gość.

Pozytywnie: 7/7 PRZECHWYCONY, `AKCEPTACJA-TESTOWA` (kod 10, `natywna` false), G3 i G5 true, ponad 260 spełnionych warunków, w tym kontekst A z K4/K5 we wszystkich punktach. Nie wstawiono ręcznie żadnego wyniku pozytywnego.

Przypadki negatywne (wszystkie przechodzą):

| Przypadek | Wynik |
|---|---|
| brakująca obserwacja: okno pominięte przez gościa / obserwacja usunięta | NIEKOMPLETNE |
| zła kolejność obserwacji | ODRZUCONE |
| inna sesja dossier / obserwacji | ODRZUCONE |
| zły PCI id (1af4:1052) / zła klasa | ODRZUCONE |
| dodatkowe VGA (0x0300) / drugi kontroler 0x0380 | ODRZUCONE |
| błąd `query-pci` | NIEKOMPLETNE |
| brak dowodu virtio (`x-query-virtio` błąd → brak statusu) | NIEKOMPLETNE |
| VIRGL w cechach / status ≠ 0 w G5 / NEEDS_RESET | ODRZUCONE |
| zły `fence_id` przy twierdzeniu sukcesu | ODRZUCONE (sprzeczność) |
| błąd z pasującym fence: jądro „sukces” / zwolnienie / retencja | ODRZUCONE |
| NIEROZSTRZYGNIETA, a zwolnienie | ODRZUCONE |
| przedwczesne zwolnienie | ODRZUCONE |
| zła atrybucja zakresów zwolnienia | ODRZUCONE |
| ramka niezarządzana przedstawiona jako zajęta | ODRZUCONE / NIEKOMPLETNE („ZAJETE”) |
| wolna poza zarządzanymi / licznik jądra = zarządzane | ODRZUCONE |
| reset niepotwierdzony / zwolnienie przed potwierdzeniem resetu | ODRZUCONE |
| brak stosu (RSP niezmapowany) / stos usunięty | NIEKOMPLETNE |
| zła translacja stosu / migawka innej obserwacji | ODRZUCONE |
| mylący boolean adaptera przy ruchu VM / poza oknem | ODRZUCONE / nieakceptowane |
| IF=1 | ODRZUCONE |
| VM niewstrzymana | NIEKOMPLETNE |
| syntetyczne jako natywne (kontrakt ZATWIERDZONY) | ODRZUCONE |
| dossier przepisane na `natywny` bez wykonania / z fałszywym wykonaniem | NIEKOMPLETNE / nie natywne |
| kontrakt PROJEKT w trybie natywnym | ZABLOKOWANE |

`TestWykonanie` sprawdza wyłącznie `ocen_wykonanie` i nigdy nie tworzy decyzji natywnej. Pełny łańcuch daje 9 spełnionych warunków i 0 braków. Usunięcie lub podmiana każdego ogniwa daje brak albo odrzucenie: nonce, kontrakt, przestrzeń, ZUZYTA, zatwierdzenie, inwentarz, limity, kod, strażnik, plik dowodu, pusty inwentarz, plik nadmiarowy, znacznik interwencji.

Testy jednostkowe: tabela klasyfikacji odpowiedzi, liczniki PMM, PCI za mostkiem, kody i wersje, profil (§4), `katalog_sesji`, `nastepny`, tryb dossier.

## 11. Przegląd czasu życia backbuffera (bez zmian produkcji)

Wywołujący `virtio_gpu_reset`:
- `virtio_gpu_reset_all`: w kodzie produkcyjnym nie ma wywołań, wołają go wyłącznie testy hosta;
- `virtio_gpu_test_teardown_reinit` (`kernel.cpp:3780`, tylko `tryb_testowy`);
- scenariusz GPU1 (nakładka diagnostyczna).

Pożyczenie `backbuffer = drv->fb_vaddr` (`grafika.cpp:1379–1386`) następuje tylko po splashu, przy `backend == EKRAN_VIRTIO_GPU` i bez transakcji trybu.

| Ścieżka | Ocena |
|---|---|
| diagnostyka pre-desktop (GPU1) | bezpieczna: scenariusz działa po `virtio_gpu_probe_and_init`, przed `grafika_aktywuj_virtio_gpu`; backend nie jest jeszcze VirtIO, więc nie ma pożyczki |
| sprzątanie po błędzie init | bezpieczne względem pożyczki: `grafika_aktywuj_virtio_gpu` wymaga `drv->initialized` i `fb_vaddr`, więc po nieudanym init backend nie jest VirtIO i nie ma pożyczki (poprawności samego sprzątania init nie przeglądano ponownie; zakres GPU-SAFE) |
| modeset (sukces, `ekran.cpp:131,144`) | bezpieczny: `grafika_wymien_stan(tx.nowy)` przepina pożyczkę na nowe `fb_vaddr` pod `zablokuj_ekran`, zanim `free_stale` zwolni stary backing |
| wycofanie potwierdzane (`cofnij`, `ekran.cpp:66–93`) | bezpieczne: `grafika_wymien_stan(tx.stary)` ponownie czyta `drv->fb_vaddr`; nieaktualny wskaźnik w `tx.stary` nie jest używany |
| runtime recovery (`virtio_gpu_service_recovery`, `skladacz_obrazu.cpp:2178`) | bezpieczne: tylko zbiera zaległe zakończenia, bez zwolnień |
| desktop teardown | brak produkcyjnej ścieżki; `reset_all` nieużywany (zagrożenie latentne: dodanie wywołania zwolniłoby pożyczony `fb_vaddr` bez przepięcia grafiki) |
| **wycofanie modesetu po błędzie (`ekran.cpp:119–127`)** | **kandydat na defekt (opis niżej)** |

**Kandydat na defekt: pożyczony backbuffer wskazujący zwolniony backing.**

Lokalizacja:
- `jadro/gui/ekran.cpp:119–127` (gałąź błędu w `zastosuj`);
- `sterowniki/virtio/virtio_gpu.cpp:1530–1532` (krok 0 `virtio_gpu_setup_framebuffer`);
- `virtio_gpu.cpp:1417–1471` (`virtio_gpu_rollback_modeset_locked`).

Mechanizm:
1. Udany modeset A→B pozostawia `initial_scanout_pending` dla B. Dzieje się tak, gdy pierwsza prezentacja się nie powiodła, np. gdy `virtio_gpu_frame_gate` odrzuca ramkę przy `TIMED_OUT_PENDING`, nie powiódł się transfer albo `PrezentacjaStartu::dozwolona()` zwraca false. Wtedy `free_stale` zachowuje A jako `old_*`, a grafika pożycza B.
2. Kolejne `zastosuj` (C) wywołuje w kroku 0 `virtio_gpu_rollback_modeset`. Funkcja **zwalnia backing B** po potwierdzonym DETACH i przywraca A jako aktywny.
3. Jeśli dalsza część `setup_framebuffer(C)` się nie powiedzie, gałąź błędu woła `virtio_gpu_rollback_modeset` (no-op, bo `old_resource_id == 0`) oraz `grafika_zmien_sprzet(tx.stary.tryb)`. Ta druga funkcja może utworzyć nowy zasób D z wymiarami B.
4. Ta gałąź **nie wywołuje `grafika_wymien_stan`**. Po `odblokuj_ekran` `backbuffer` nadal wskazuje zwolnione ramki B (`backbuffer_pozyczony` = true), a kompozytor pisze do pamięci PMM, która może być już ponownie przydzielona.

Klasyfikacja:
- runtime desktop modeset, poza zakresem GPU1 (pre-desktop);
- nie unieważnia G0–G5;
- wymaga dwóch kolejnych nieudanych warunków (niezakończony pierwszy scanout i błąd przydziału lub polecenia przy następnym modesecie);
- **nie zweryfikowano natywnie**.

Kod produkcyjny zgodnie z dyrektywą pozostał bez zmian. Proponowany kierunek, do osobnej decyzji: przed zwolnieniem w kroku 0 przepiąć pożyczkę na bufor własny, analogicznie do `przygotuj_wlasnosc_sceny`, albo w gałęzi błędu wykonać `grafika_wymien_stan` zgodnie z rzeczywistym `drv->fb_vaddr`.

## 12. Punkty wejścia, kontrakt v2 PROJEKT i projekt wykonania

Punkty wejścia (`python3 -I`):
- `gpu_natywne_6s5a.py --help` i `decyduj --help` (`--tryb`, `--przestrzen`, `--wyjscie`);
- `sesja_gpu_6s5a.py --help`;
- `mutanty_gpu_adapter_6s5a.py --help` (kod 64, bez tworzenia katalogu).

Import każdego modułu w świeżym interpreterze przechodzi bez cykli. `gpu_natywne_6s5a` importuje `sesja_kvm3_6s5a` leniwie.

`kontrakt/projekt_v2.py`, przebieg `gpuad-kontrakt-1`, katalog `kontrakt/projekt-1/` (bez QEMU):

| Plik | SHA-256 |
|---|---|
| `kontrakt-kvm-gpu-1.v2.PROJEKT.json` (status PROJEKT, `narzedzia_commit` null, polityka v2, tożsamość PREP `cc65fb32…`, układ `afe64cd3…`, ELF `55c7a903…`, profil, manifest) | `97fa7632734ed94dea5fc1a7531c90311abd211fb42a2f3ef865df845c534fb1` |
| `manifest-narzedzi-gpu.PROJEKT.json` (domknięcie przechodnie od `sesja_gpu_6s5a.py`, `gpu_natywne_6s5a.py`, `uruchom_obciazenie.py`, `manifest_narzedzi_kvm3p.py`: 25 plików) | `e6d51b14369a575289ed50aa26707f3adcde376e4174990dc07ee020def48114` |
| `polityka-gpu-natywna-v2.json` | `3950f830dfaf2f81c42b001e295972857fd1a0723a5f92cbf4c548f82f8eeba4` |
| `inwentarz-wykonania.PROPOZYCJA.json` (36 wpisów: ELF, stripped, ISO, EFI, układ, tożsamość, kontrakt, procedura, bramka, 25 narzędzi, OVMF CODE/VARS; `kontrakt_sha256`) | `b550d72afd5dc2fa29d7d5e56b04ed9eff474442a53513eddad0abf65e733dbb` |
| `demonstracje.json`: `decyduj --tryb natywny` na PROJEKT → **ZABLOKOWANE (3)**; adapter na sucho na rzeczywistych artefaktach GPU1 → **kod 10, tożsamość ZGODNA, polecenie ZGODNE, QEMU NIE URUCHOMIONO** | `d066e6003942c6b59d8031671f6877d159fc1f47ad9b3e7cb4aabfe672b040b0` |

Projekt PREP (`kontrakt-kvm-gpu-1.PROJEKT.json`) pozostał bez zmian.

`procedura-projekt/`: pliki w trybie 0444, z `exit 99` na początku skryptu:

| Plik | SHA-256 |
|---|---|
| `preflight-i-sesja-gpu.sh.PROPOZYCJA` | `031230e5c40db1c12c4f00cc30ba636252cad47ceebce208756dd950d6103fe1` |
| `brama_zatwierdzenia_gpu.py.PROPOZYCJA` (bramka V6-OBS-R; różnice wyłącznie w `SESJA` i `FORMAT`) | `764ebb06ce61efd4821d912e305f9329b71e1a471dcca745bfefa26503c9e047` |

Proponowana, unikalna przestrzeń nazw `.brb-build/6s5a-gpu-native-1/`:

```
procedura/  preflight-i-sesja-gpu.sh, brama_zatwierdzenia_gpu.py, inwentarz-wykonania.json,
            kontrakt-kvm-gpu-1.ZATWIERDZONY.json, ZATWIERDZENIE-WLASCICIELA.txt (WYŁĄCZNIE właściciel)
ZUZYTA.json (noclobber, tuż przed startem: sesja, nonce, kontrakt_sha256, inwentarz_wykonania_sha256)
obciazenia/ kvm-gpu-1.{uruchomienie,podsumowanie,koniec-uruchamiacza,...}.json, obciazenie.log
sesja/kvm-gpu-1/  dowody.json, sesja.json, polecenie.json, com1.log, qemu.log, OVMF_VARS_4M.prywatna.fd,
                  obs-NN-<punkt>/{7 symboli GPU .bin, stos.bin, qmp-*.json}, migawka-NN-<punkt>/
wyniki/     dowody-kvm-gpu-1.sha256 (po zakończeniu QEMU), decyzja-kvm-gpu-1.json, kvm-gpu-1-akceptacja.*
```

Dokładne polecenie natywne (proponowane; wymaga finalizacji i autoryzacji):

```
timeout 420 python3 -I narzedzia/brb/uruchom_obciazenie.py --id kvm-gpu-1 --katalog .brb-build/6s5a-gpu-native-1/obciazenia \
  --qemu --memory-high 2816M --memory-max 3G --swap-max 256M --cpu-quota 300% --limit 400 -- \
  python3 -I narzedzia/brb/sesja_gpu_6s5a.py --kontrakt <NS>/procedura/kontrakt-kvm-gpu-1.ZATWIERDZONY.json \
    --tozsamosc .brb-build/6s5a-gpu-native-prep/kontrakt/tozsamosc-kvm-gpu-1.json \
    --iso .brb-build/6s5a-gpu-native-prep/artefakt/GPU1/iso/BursztynOS-BRB-gpu-GPU1.iso \
    --elf .brb-build/6s5a-gpu-native-prep/artefakt/GPU1/zrodlo/system_operacyjny.bin \
    --stripped .brb-build/6s5a-gpu-native-prep/artefakt/GPU1/iso/jadro-gpu-GPU1.stripped \
    --uklad .brb-build/6s5a-gpu-native-prep/uklad/uklad-gpu-GPU1.json \
    --katalog <NS>/sesja --nonce <NONCE z ZUZYTA.json> --wykonaj-kvm
```

Dokładne polecenie akceptacji offline (po inwentarzu dowodów sesji):

```
python3 -I narzedzia/brb/uruchom_obciazenie.py --id kvm-gpu-1-akceptacja --katalog <NS>/wyniki \
  --memory-high 768M --memory-max 1G --swap-max 0 --limit 900 -- \
  python3 -I narzedzia/brb/gpu_natywne_6s5a.py decyduj --tryb natywny --przestrzen <NS> --katalog <NS>/sesja/kvm-gpu-1 \
    --kontrakt <NS>/procedura/kontrakt-kvm-gpu-1.ZATWIERDZONY.json \
    --uklad .brb-build/6s5a-gpu-native-prep/uklad/uklad-gpu-GPU1.json \
    --elf .brb-build/6s5a-gpu-native-prep/artefakt/GPU1/zrodlo/system_operacyjny.bin \
    --wyjscie <NS>/wyniki/decyzja-kvm-gpu-1.json
```

Limity czasu: adapter 300 s (zabicie QEMU), QMP 30 s na polecenie, uruchamiacz 400 s, zewnętrzny `timeout` 420 s. Jedno uruchomienie, bez ponowień. Odrzucenie przed QEMU nie zużywa autoryzacji.

Zasoby przyszłego przebiegu:
- 2816M / 3G / swap 256M / CPUQuota 300%;
- MemAvailable ≥ 4096 MiB sprawdzane tuż przed startem;
- dysk ≥ 4096 MiB (dziś wolne 365 GiB).

Proponowany mechanizm autoryzacji właściciela (bez zmian względem V6-OBS-R): 3-wierszowy `ZATWIERDZENIE-WLASCICIELA.txt` (`ZATWIERDZAM INWENTARZ <sha>` / `SESJA kvm-gpu-1` / `AUTORYZUJE JEDNA SESJE NATYWNA KVM`). Plik tworzy wyłącznie właściciel. Bramka sprawdza go przed jakąkolwiek inną kontrolą, a polityka v2 sprawdza go ponownie przy decyzji natywnej.

Kolejność finalizacji:
1. akceptacja i commit narzędzi;
2. regeneracja kontraktu (ZATWIERDZONY, `narzedzia_commit`, manifest z commitu);
3. nowy inwentarz wykonania;
4. osobna autoryzacja.

Projekt **nie** jest sfinalizowany względem niezatwierdzonych narzędzi.

## 13. Testy i regresje (wszystkie pod uruchamiaczem 768M / 1G / swap 0, sekwencyjnie)

| Przebieg | Wynik |
|---|---|
| `gpuad-adapter-test-4`: `test_6s5a_gpu_native_adapter.py` | **49/49 OK** (≈50 s; szczyt obciążenia 643 MiB, swap 0, MemAvailable min 4837 MiB) |
| `gpuad-prep-test-3`: `test_6s5a_gpu_native_prep.py` | **40/40 OK** |
| `gpuad-reg-awaryjne_6s5a`: `test_awaryjne_6s5a.py` | 88/88 OK |
| `gpuad-reg-kontekst-2`: `test_kontekst_v6_6s5a.py` | ok=53 fail=0 |

Minimalna adaptacja testu PREP (nadal 40 testów, opis w docstringu):
- dossier v2 z surowymi plikami QMP w każdej obserwacji;
- numeracja obserwacji od 0, jak w adapterze, migawce i KX;
- predykat przez `decyduj_predykat` (`PREDYKAT-SPELNIONY` zamiast `AKCEPTACJA-NATYWNA`);
- testy kontraktu w trybie natywnym (ZABLOKOWANE);
- testy pól logicznych w trybie syntetycznym (NIEKOMPLETNE: brak surowych rejestrów, `query-status` i stosu);
- testy VGA i `query-pci` na surowych odpowiedziach.

Wspólne moduły nie zmieniły się. Zmienionego modułu `gpu_natywne_6s5a` nie importuje nic poza adapterem GPU i testami GPU.

## 14. Kampania mutacyjna (`narzedzia/brb/mutanty_gpu_adapter_6s5a.py`)

Przebieg `gpuad-mutanty-3`: uruchamiacz 768M / 1G / swap 0, kod 0, strażnik OK; wynik `mutanty/kampania-3/wynik.json` (`e0500ef5…`).

Mechanizm:
- lustro: `narzedzia/brb`, `narzedzia/fixtures/diag6s5a_g`, `testy` oraz produkcyjny `virtio_gpu.h` tylko do odczytu; repozytorium nietknięte;
- jeden defekt na mutanta; po każdym mutancie plik jest przywracany i porównywany ze skrótem z chwili utworzenia lustra;
- wyrocznie: A = test adaptera (49), P = test PREP (40);
- skróty źródeł zapisane w wyniku są równe bieżącemu drzewu.

Przebieg bazowy: A i P PRZESZŁY.

| Mutant | Wymagana własność | Wynik | Wykryły (przykłady) |
|---|---|---|---|
| M1 tożsamość grafiki ignorowana | graphics identity | **WYKRYTY** | `test_dodatkowe_vga`, `test_inny_kontroler_wyswietlania`, PREP `test_fallback_vga` |
| M2 typ odpowiedzi ignorowany | fence type | **WYKRYTY** | `test_blad_z_pasujacym_fence_jadro_potwierdza`, `test_tabela` |
| M3 `fence_id` ignorowany | fence id | **WYKRYTY** | `test_zly_fence_id`, `test_tabela` |
| M4 przedwczesne zwolnienie | premature release | **WYKRYTY** | 4 testy A + 4 testy P |
| M5 obejście potwierdzenia resetu | reset-confirmation bypass | **WYKRYTY** | `test_reset_niepotwierdzony` (A i P) |
| M6 błędny odczyt bitmapy PMM | PMM bitmap misread | **WYKRYTY** | `test_wolne_poza_zarzadzanymi`, `test_liczniki_pmm` |
| M7 obejście kontekstu | context bypass | **WYKRYTY** | 7 testów A (stos, translacja, migawka, IF, booleany) + 2 P |
| M8 promocja syntetycznej do natywnej | synthetic→native promotion | **WYKRYTY** | `test_pelna_sesja_syntetyczna` |
| M9 dossier syntetyczne jako natywne | synthetic→native promotion | **WYKRYTY** | `test_decyzja_natywna_na_dossier_syntetycznym` |
| M10 adapter bez `stop` | stan zatrzymania z surowych danych | **WYKRYTY** | 29 testów A |
| M11 rejestry „po” kopiowane z „przed” | kontrola granicy wyroczni | PRZEŻYŁ (oczekiwane) | atrapa QMP jest nieruchoma, więc mutant jest w niej równoważny; ruch VM wykrywa polityka (`test_boolean_adaptera_przy_ruchu_vm`) tylko wtedy, gdy adapter odczyta rejestry ponownie, co wymaga natywnego QEMU |

Wynik: **10/10 mutantów wymaganych i dodatkowych WYKRYTYCH**, 1 kontrolny PRZEŻYŁ zgodnie z oczekiwaniem, 0 NIEWAŻNYCH. Wszystkie 8 wymaganych właściwości jest pokryte (M1–M9).

## 15. Zasoby i przebiegi

- Wszystkie prace hosta szły przez `uruchom_obciazenie.py` (768M / 1G / swap 0), sekwencyjnie, bez interwencji strażnika.
- systemd-oomd i konfiguracja swap bez zmian. Globalny page cache nie był czyszczony. Duże pliki hashowano z `posix_fadvise(DONTNEED)`.
- Przebiegi oznaczone:
  - `gpuad-test-1`, `gpuad-prep-test-1`, `gpuad-adapter-test-3`: **ZASTĄPIONY** (błędy fikstury lub harnessu w trakcie rozwoju);
  - `gpuad-reg-kontekst_v6_6s5a`: **NIEWAŻNY** (brak argumentu katalogu roboczego);
  - kampania `gpuad-mutanty-1`: **NIEWAŻNA** (lustro bez produkcyjnego `virtio_gpu.h`, żaden mutant nie wykonany);
  - kampania `gpuad-mutanty-2`: **ZASTĄPIONA** (przerwana przez kontrolę integralności po zmianie źródła w trakcie przebiegu).
  
  Każdy oznaczony przebieg ma plik `.txt` z wyjaśnieniem.
- Próby `gpuad-smoke-1/2` to sondy integracji z wynikiem `AKCEPTACJA-TESTOWA`.
- Nie uruchamiano QEMU, KVM ani TCG. Nie tworzono `ZUZYTA` ani pliku zatwierdzenia. Nie dotykano istniejących plików `ZUZYTA` ani autoryzacji.

## 16. Ograniczenia

- Żadna sesja natywna nie odbyła się: G0–G5 **nie są dowiedzione natywnie**, a wynik syntetyczny nie jest wynikiem natywnym.
- `used_len` nie jest rejestrowany, a `RESET_POTWIERDZONY.a` jest stałą (§5). Uzupełnienie wymagałoby przebudowy GPU1.
- `x-query-virtio*` to niestabilne API QEMU (`x-`), związane z wersją pakietu `1:10.2.1+ds-1ubuntu3.3`, którą sprawdza procedura.
- Nie obserwujemy całego DMA; brak IOMMU.
- Model zaufania wykonania opiera się na lokalnej przestrzeni nazw, bez podpisu.
- Integracja syntetyczna obejmuje tylko ścieżkę A kontekstu. Ścieżka B jest pokryta regresją `test_kontekst_v6_6s5a` (ok=53).
- Kandydat na defekt backbuffera (§11) nie jest zweryfikowany natywnie ani poprawiony.
- G4 (`kvm-gpu-f1`–`f4`) poza zakresem. Faza 6-S.5a i ZT-12 nie są zamknięte. W11 nie jest ukończone.

## 17. Proponowany inwentarz commitu (8 plików, tryb 100644)

| Plik | Rodzaj |
|---|---|
| `narzedzia/brb/gpu_natywne_6s5a.py` | zmieniony (polityka v2) |
| `narzedzia/brb/sesja_gpu_6s5a.py` | nowy (adapter) |
| `narzedzia/brb/mutanty_gpu_adapter_6s5a.py` | nowy (kampania mutacyjna) |
| `testy/fikstura_gpu_6s5a.py` | nowy (fikstura integracji syntetycznej) |
| `testy/test_6s5a_gpu_native_adapter.py` | nowy (49 testów) |
| `testy/test_6s5a_gpu_native_prep.py` | zmieniony (minimalna adaptacja, 40 testów) |
| `docs/brb/faza-6-s-5a-gpu-native-adapter.md` | nowy (ten raport) |
| `docs/brb/faza-6-s-5a-gpu-native-prep.ERRATA-1.md` | nowy (errata PREP) |

Skróty tych plików (oraz niezmienionych zależności współdzielonych) są zapisane jako wpisy `REPO:` w `inwentarz-gpu-native-adapter.sha256`.

**QEMU launches 0. Native acceptance NOT PERFORMED. Future native execution authorization NOT GRANTED.**
