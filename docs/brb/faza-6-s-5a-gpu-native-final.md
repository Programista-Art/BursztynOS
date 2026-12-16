# Faza 6-S.5a-GPU-NATIVE-FINAL — końcowy artefakt diagnostyczny VirtIO-GPU (GPU1-R) i integracja akceptacji

Status: **READY FOR COMMIT AND FINAL CONTRACT BINDING** (wymaga akceptacji właściciela).

- QEMU launches 0
- Native acceptance NOT PERFORMED
- Future native execution authorization NOT GRANTED

Etap obejmuje wyłącznie pracę na hoście: narzędzia, nakładkę diagnostyczną, testy, jedną budowę artefaktu diagnostycznego i projekt kontraktu. Nie uruchomiono QEMU, KVM ani TCG. Nie wykonano `kvm-gpu-1` ani żadnej innej sesji natywnej. Nie utworzono pliku autoryzacji. Nie dotknięto znaczników `ZUZYTA`. Kod produkcyjny pozostał bez zmian.

## 1. Punkt wyjścia

- HEAD = origin = `a2423e4214c5eaebc78a21d4fd5f57825a001838` (GPU-MODESET-R). Rodzic: `db91942`. Drzewo czyste na starcie.
- Commit `a2423e4` zawiera dokładnie 6 plików (tryb 100644). Każdy blob ma ten sam skrót co plik w drzewie roboczym:

| Plik | SHA-256 |
|---|---|
| `virtio_gpu.cpp` | `bb2ea972…` |
| `gpu_wyrocznia_backingu.h` | `42e5a7a6…` |
| `test_gpu_safe.inc` | `a56b1372…` |
| `test_virtio_pci.cpp` | `8c152589…` |
| `mutanty_gpu_modeset.py` | `247f812d…` |
| `faza-6-s-5a-gpu-modeset-r.md` | `cd60477b…` |

- Raportu MODESET-R nie ma w inwentarzu MODESET-R jako wpisu REPO, bo napisano go po inwentarzu. Pozostałe 5 plików zgadza się z wpisami REPO.
- Przyjęty wynik GPU-MODESET-R (bez zmian): 14/14, vpci 237/237, pulpit 16/16, mutanty 6/7 (MR3b zaakceptowany), prod 13/13, margines 172032. Liczba GDO 13/13 (poprawka z 15/15) przyjęta.

## 2. Dowody historyczne (tylko odczyt)

Weryfikator: `.brb-build/6s5a-gpu-native-final/historia/weryfikuj_historie_final.py`. Wykonuje w całości zachowany skrypt MODESET-R (bez zmian), a następnie sprawdza inwentarz MODESET-R, produkcję GMR i układ GPU1. Przebieg `gnf-historia-1` przez uruchamiacz zakończył się wynikiem **WYNIK OK**.

| Inwentarz | SHA-256 | Wpisy | Błędy | REPO zgodne z commitem |
|---|---|---|---|---|
| GPU-MODESET-R | `6fa8a566…bad67cc` | 3418 | 0 | 1 (`zastosuj_latke_g.py` → blob `a2423e4`) |
| GPU-DESKTOP-OWN-R | `c9cfabd6…a87ac` | 9307 | 0 | 3 (→ `db91942`) |
| GPU-NATIVE-ADAPTER | `bf8abc8f…50113` | 794 | 0 | 4 (→ `1f552ad`) |
| GPU-NATIVE-PREP | `74a61356…c982` | 192 | 0 | 6 (→ `0679088`) |

Oprócz tego zgodne są wcześniejsze inwentarze (LOADER-OWN-R / FIX / FINAL / REAPER, V6-OBS-R, F-H1, F-DMA-1/2, F-H4, historyczne V6: 19957 wpisów) oraz artefakty BOOT-SAFE*, VIRTIO-R, GPU-SAFE, lof3 i GDO.

Wpisy REPO plików zmienionych w tym etapie sprawdzono wobec blobu commitu, który utrwalił dany stan. Raportowane są osobno jako ZGODNY-Z-COMMITEM i nie są uznawane za zgodne z drzewem.

## 3. Artefakty zachowane (bez przebudowy, bez nadpisania)

- **Produkcja GMR:**
  - ELF `9ce5a26a16e9312ce151c8bb1483f4e51654fe795289ee6a05c9b2b861cb8550`
  - stripped `e6f00d158a0d658afc5c57cd5ecad79643ab53d58098328731cd3001c891de1a`
  - zgodne (§2); nie przebudowywane
  - parametry referencyjne: koniec 0xdd6000, margines 172032, maks. ramka 5536, pula PT 8, 29 ostrzeżeń
- **Historyczny GPU1:**
  - ELF `55c7a903…48e3`, stripped `445875ae…c53a`, ISO `350e8a0b…6607`
  - układ: kanoniczny `uklad_sha256` `afe64cd3…a239` (sprawdzony przez przeliczenie; skrót pliku `681d143e…`)
  - projekty kontraktu PREP (`38752ff4…`) i ADAPTER v2 (`97fa7632…`) zgodne, nietknięte
  - rekord GPU1 (wersja 1) nie jest reinterpretowany: polityka v3 go odrzuca (§5, §10)
- **Nowy artefakt:** tożsamość GPU1-R w nowej przestrzeni `.brb-build/6s5a-gpu-native-final/`. Przyszła sesja nadal nazywa się `kvm-gpu-1`.

## 4. Dowód zakończenia controlq (rekord diagnostyczny w wersji 2)

### 4.1 Nakładka `narzedzia/fixtures/diag6s5a_g/`

- **Rekord:** `DIAG6S5AG_WERSJA 2`.
  - Zdarzenie ma 96 B (dotąd 56): dochodzą pola `f..j`. Rekord ma 19016 B.
  - Magia bez zmian. Wersja jest częścią naglówka.
- **Zapis przed jakąkolwiek walidacją:** hak `diag6s5ag_zakonczenie` stoi na wejściu `virtio_gpu_finish_completion_locked`, przed `len_ok` i przed `gpu_memcpy` (sprawdza to `TestNakladka`). Hak zapisuje:
  - `f`: rzeczywisty `used_len` z `try_pop` oraz długość deskryptora odpowiedzi (`resp_len` wołającego);
  - `g`: oczekiwany typ, tryb dokładny lub zakresowy i bit OBSERWOWANE;
  - `h`: zlecony typ polecenia i `resource_id`, odczytane z bufora DMA polecenia (`diag6s5ag_zasob_polecenia`, z przypadkiem ATTACH);
  - `i` i `j`: surowe flagi, typ i `fence_id` nagłówka odpowiedzi z DMA. Kopiowane są wyłącznie przy pojemności obszaru ≥ 24; interpretacja należy do polityki.
- **Wpisy pomocnicze rekordu:** przydzielony obszar odpowiedzi (`G_ODP_BUFOR` = `VIRTIO_GPU_CMD_RESP_MAX_SIZE` 16384) i licznik zakończeń.
- **Kasowanie stanu:** `diag6s5ag_zakonczenie_kasuj()` na początku `execute` wyklucza przypisanie zakończenia z poprzedniego polecenia.
- **Bez zapisu do sterownika:** haki piszą wyłącznie do rekordu (test PREP). Produkcyjne kontrole zakończenia nie są osłabione, a `used_len` nie jest wytwarzany.

### 4.2 Polityka `POLITYKA_GPU_NATYWNA_6S5A_v3` (`narzedzia/brb/gpu_natywne_6s5a.py`)

Polityka niezależnie od jądra (`wady_zakonczenia`, `ocen_odpowiedzi`):

1. pola nagłówka interpretuje wyłącznie przy `used_len ≥ 24`; obcięta odpowiedź daje ODRZUCONE;
2. wymaga `used_len ≤ deskryptor ≤ przydzielony obszar`;
3. sprawdza kontrakt produkcyjny: dokładny `used == deskryptor` (ATTACH) albo zakres `24 ≤ used ≤ deskryptor`;
4. sprawdza autorytatywną długość typu: OK_NODATA 24, OK_DISPLAY_INFO 408 (24 + 16 × 24), błąd 0x12xx = sam nagłówek, typ nieznany = wada;
5. wymaga, by deskryptor, oczekiwany typ i tryb zgadzały się z tabelą poleceń sterownika (`POLECENIA_CONTROLQ`);
6. wymaga, by zlecona tożsamość była zgodna ze zdarzeniem;
7. wymaga, by kopia odpowiedzi jądra była zgodna z surowym nagłówkiem DMA;
8. wylicza wynik (`ok` / POTWIERDZONA / ODRZUCONA) z surowego nagłówka i wymaga, by był zgodny z twierdzeniem jądra.

Dalsze zasady:
- Brak zakończenia przy twierdzeniu jądra daje NIEKOMPLETNE, nigdy sukces. Rozstrzygnięcie zasobu bez ustalonego uzasadnienia (brak `used_len` dla DETACH lub brak statusu resetu) też daje NIEKOMPLETNE, a nie odrzucenie i nie sukces.
- **Zgodny `fence_id` nie zamienia odpowiedzi błędnej ani obciętej w potwierdzenie** (test `zly_typ_z_pasujacym_fence_*`).
- **Wersja rekordu:** magia i wersja są sprawdzane przed długością (`wersja_rekordu`, `RekordNiezgodny`). Wersja ≠ 2 daje ODRZUCONE. Dotyczy to też historycznego GPU1 o innym rozmiarze i rekordu w wersji 1 o tym samym rozmiarze.

## 5. Rzeczywisty status resetu

- **Kotwica `G_RP`:** zamiast `if (virtio_pci_get_status(drv->dev) == VIRTIO_STATUS_RESET)` jest `const auto diag_status = virtio_pci_get_status(drv->dev); diag6s5ag_reset_odczyt(diag_status); if (diag_status == VIRTIO_STATUS_RESET) {…}`. To **ten sam, jedyny** odczyt sterujący decyzją. Liczba wywołań `virtio_pci_get_status` się nie zmieniła (bramka F1 i `TestNakladka`), więc drugiego odczytu nie ma.
- **Zapisywana kolejność:**
  - `RESET_ZADANIE` (b = zapisany status 0, liczniki wyzerowane);
  - każdy odczyt: licznik `G_RESET_ODCZYTY` i ostatnia wartość `G_RESET_OSTATNI`;
  - `RESET_POTWIERDZONY`: a = **rzeczywista wartość** odczytu, b = pozostałe spiny, c = numer odczytu, e = 1;
  - albo `RESET_NIEPOTWIERDZONY`;
  - następnie próby zwolnienia i ich wyniki; na końcu status QMP w G5.
- **Polityka:** potwierdzenie autoryzuje zwolnienie DMA wyłącznie przy e = 1, a = 0 oraz c = ostatni odczyt pętli (`c == ODCZYTY`, `OSTATNI == a`) i zapisanym żądaniu 0.
  - Brak wartości daje NIEKOMPLETNE.
  - Wartość niezerowa daje ODRZUCONE (zwolnienie staje się przedwczesne).
  - Wartość sprzeczna daje ODRZUCONE.
  - Zwolnienie po żądaniu, a przed potwierdzeniem, daje ODRZUCONE.
- **Ograniczenia:** status QMP w G5 opisuje stan urządzenia w chwili obserwacji, **nie** kolejność zdarzeń. Potwierdzony reset **nie dowodzi** izolacji IOMMU ani braku DMA.

## 6. Kolejność akceptacji (bez zmian)

Kolejność: G0-init, G1-kursor, G2-modeset, G3-potwierdzenie, WZ-wycofanie, G5-reset, G5R-reinit. G3 i G5 są obowiązkowe. WZ nie jest G4.

Scenariusz GPU1 działa przed pulpitem (pre-desktop). **Nie** waliduje ścieżek awaryjnych pulpitu (GDO) ani MODESET. Nie wstrzykuje błędów pulpitu.

## 7. Testy (host, `python3 -I`, przez `uruchom_obciazenie.py`, 768M / 1G / swap 0)

| Zestaw | Przebieg | Wynik |
|---|---|---|
| PREP (`testy/test_6s5a_gpu_native_prep.py`) | `gnf-prep-test-2` | **40/40 OK** |
| ADAPTER (`testy/test_6s5a_gpu_native_adapter.py`) | `gnf-adapter-test-2` | **49/49 OK** |
| FINAL, nowe (`testy/test_6s5a_gpu_native_final.py`) | `gnf-final-test-2` | **24/24 OK** |

**Adaptacje istniejących zestawów (minimalne):**
- PREP: model zapisuje zakończenia w wersji 2 i rzeczywisty status resetu, koder rekordu ma zdarzenie 96 B, a lista udokumentowanych zastąpień zawiera kotwicę pętli resetu.
- ADAPTER: dwa testy jednostkowe — `test_tabela` (zdarzenie z pełnym zakończeniem; oczekiwania bez zmian plus brak zakończenia = None) i `test_kody` (nazwa polityki v3).

**FINAL, przypadki:**
- Zakończenie:
  - brak `used_len`: NIEKOMPLETNE, bez fałszywego odrzucenia retencji;
  - obcięta odpowiedź (16 B);
  - `used_len` 200 przy GET_DISPLAY_INFO (mieści się w kontrakcie zakresu produkcji, ale ≠ 408);
  - `used_len` > deskryptor;
  - zły typ 0x1101 przy pasującym fence, zarówno gdy jądro odrzuca, jak i gdy potwierdza;
  - pola poza zwróconą długością (8 B oraz DISPLAY_INFO 24 B);
  - zła tożsamość (inny zasób, inne polecenie).
- Reset: brak statusu, status niezerowy, potwierdzenie sprzeczne (dwa warianty), zwolnienie po żądaniu, a przed potwierdzeniem.
- Rekord: inna wersja przy tym samym rozmiarze; historyczny rekord GPU1.
- Nakładka: nagłówek wersji 2; jedyny odczyt statusu; zapis zakończenia przed walidacją; kasowanie przed `submit`.
- Ścieżka B i M11 (§8, §9).

Regresje narzędzi wspólnych: zmieniono wyłącznie narzędzia GPU (polityka, fikstura GPU). `kontekst_v6_6s5a`, `awaryjne_6s5a`, `sesja_gpu_6s5a` i `fikstura_kvm3` nie zmieniły się, więc dodatkowe regresje nie były potrzebne. Nie naprawiano niezwiązanych błędów testów pointer-graphics ani `storageformat.h`.

## 8. Syntetyczna ścieżka B — pełna sesja 7 punktów

Fikstura (`testy/fikstura_gpu_6s5a.py`, `sciezka_b`):
- RIP = `hpet_ret` (`hpet_odczytaj_tick`), R12 = `czas_monotoniczny_ns`;
- stos `[ns_ra, ra okna (okno_ra1 / okno_ra2 naprzemiennie), rbx, rbp, r12]` zapisany w **pamięci świata** pod PA przetłumaczonym z tablic świata;
- ten sam syntetyczny ELF / CFI co V6-OBS-R.

Przebieg używa rzeczywistego adaptera: zrzut stosu `kontekst_v6_6s5a.zrzut_stosu`, walker PT `audyt_tablic`, ocena `kontekst_v6_6s5a.ocen_punkt` (K1–K5) i pełna polityka v3.

**Wynik: AKCEPTACJA-TESTOWA (kod 10).** G3 = G5 = True. Dla każdego punktu: „kontekst obserwacji B … K1 ra-1 == ra, K2 granice wywołań zweryfikowane; K4/K5: 1 stron stosu przetłumaczonych”. Żadne pole wyniku nie jest wstawiane ręcznie, a dossier nie zawiera pól `kontekst_ok` ani podobnych.

Przypadki negatywne:
- obcy wołający (`obcy_ra`) w G3;
- adres powrotu wewnątrz instrukcji (`okno_pulapka`) w G2: NIEKOMPLETNE, kontekst niespełniony;
- zła translacja strony stosu (WZ): ODRZUCONE (K5);
- stos innej obserwacji (G2): ODRZUCONE.

**SYNTHETIC PASS IS NOT NATIVE PASS:** sukces syntetyczny nie jest AKCEPTACJĄ-NATYWNĄ i nie był do niej promowany.

## 9. M11 — dynamiczny drugi odczyt rejestrów

- **Fikstura:** `QmpSesji(drugie_rejestry={i: f})`. Drugie i każde kolejne `info registers` w obserwacji i zwraca **poprawnie sformatowany** tekst ze zmienioną wartością (RAX 0 → 1). Dziennik atrapy zapisuje każde polecenie.
- **Wynik:** adapter zachowuje oba różne odczyty (`rejestry_surowe` ≠ `rejestry_surowe_po`). Polityka odrzuca („G2-modeset: VM wstrzymana i nieruchoma” niespełnione), decyzja ODRZUCONE.
- **Sekwencja wywołań** (sprawdzana także w przebiegu bez zmian): w każdej obserwacji `stop`, `query-status`, `info registers` … `pmemsave` … `info registers`, `query-status`, `cont`, z dokładnie dwoma odczytami rejestrów.
- **Kampania mutacyjna FINAL** (`narzedzia/brb/mutanty_gpu_final_6s5a.py`, przebieg `gnf-mutanty-1`, wyrocznie A/P/F, baza przechodzi): **12/12 WYKRYTY**.
  - M11 (adapter: rejestry „po” z kopii): **WYKRYTY** przez F (`test_drugi_odczyt_zmieniony`, `test_drugi_odczyt_niezmieniony`).
  - M11P (polityka porównuje jeden odczyt): WYKRYTY.
  - N1–N10 (obcięcie, długość autorytatywna, deskryptor, tożsamość, brak `used_len` jako sukces, kopia zamiast surowego nagłówka, status niezerowy, brak statusu, sprzeczne potwierdzenie, wersja rekordu): wszystkie WYKRYTE.
- **Wynik historyczny** kampanii ADAPTER (`kampania-3`: 10/11, M11 PRZEŻYŁ w atrapie nieruchomej) **pozostaje bez zmian**. Nowy wynik raportowany jest osobno.

## 10. Budowa GPU1-R (jedna kompilacja)

- **Wejścia i parametry:**
  - commit `a2423e4`, izolowane `git archive` w `.brb-build/6s5a-gpu-native-final/artefakt/GPU1-R/zrodlo` (page cache kopii zwolniony przez fadvise);
  - nakładka GPU1 (łatka `128f839d…`), GCC/G++ 13 (`x86_64-linux-gnu-g++-13`), `-j1`, istniejąca konfiguracja freestanding.
- **Skrypty:** `przygotuj_gr.sh` (kopia `kopia-1`), `buduj_gr.sh` (`budowa-2`), `dokoncz_gr.sh` (`dokonczenie-4`), `iso_gr.sh` (`iso-1`). Wzorcem były zweryfikowane skrypty PREP.

**Bramki:**

| Bramka | Wynik |
|---|---|
| 0: źródło = baza + dokładnie pliki nakładki (3476 blobów) | OK: zmienione `kernel.cpp`, `virtio_gpu.cpp` i pliki nakładki; dodane `.diag6s5ag.json`, `diag6s5ag_scenariusz.h` |
| F1: instrumentacja źródła | OK: liczba wywołań `virtio_pci_get_status` bez zmian; usunięte linie produkcji wyłącznie z udokumentowanej listy (8, `virtio_gpu.cpp`; 0, `kernel.cpp`); haki GPU1-R dokładnie raz; linie dodane w `zrodlo-dodane.json` |
| kompilacja / linkowanie | rc 0, 3:02, RSS 347 MB; tożsamość GCC 13 w poleceniach kompilacji |
| F2: ostrzeżenia | 29 = produkcja GMR 29, różnica 0 |
| 1: granica obrazu | PASS, `__kernel_end` 0xddb000, limit 0xe00000, **margines 151552 B** (produkcja 172032; instrumentacja +20480 B) |
| 2: pula PT okna obrazu | 8 (`static_assert` + pełny przegląd) |
| 3: izolacja scenariusza / układ rekordu | słowa rekordu w ELF `[MAGIA, 2, 1, 64]`, `sizeof(g_diag6s5ag_dowod)` = 19016, brak obcych nakładek |
| 4: W^X (4C-S) / R1B | 124 sprawdzenia / 0 błędów; PASS 201 / FAIL 0 |
| 5: audyt stosu | brak przekroczeń; **maks. ramka 5536 B** = produkcja |
| symbole słabe | 162 = 162, różnica nazw 0 |
| F3b: symbole vs produkcja GMR | OK: brak usuniętych symboli poza `CSWTCH.*`; 49/49 tablic `CSWTCH` o identycznej treści; jedyny dodany niediagnostyczny symbol to `virtio_gpu_send_command_locked` |

Szczegóły F3b:
- Tablice `CSWTCH` porównano po rozwiązaniu wskaźników do (symbol, przesunięcie), a gdy symbolu brak — do napisu. Tablice wartości porównano dosłownie.
- `virtio_gpu_send_command_locked` jest poza linią, bo nakładka opakowuje tę funkcję (udokumentowane zastąpienie). To samo wystąpiło w zaakceptowanym GPU1 PREP.

**Artefakty GPU1-R:**
- ELF `58519fb8b733ea507128383351d69065a99455cd0fefe14bf1eac6d590d8ff0b` (15055248 B)
- stripped `460cc88a06d49db2d79f340fe4a55efad118699593f285a2e59a77920a1dc7a2` (9646160 B)
- ISO `9adf37931b816dfea7703a76942f1894674e4b7c5a00a9f6b34f918e1b6be69e`
- BRB EFI `6aaf8dd2…`, `tapety.pak` `ffa30925…`, `BOOTX64.EFI` `30d596b7…` (sprawdzone przed ISO)
- układ: kanoniczny `uklad_sha256` `d699040e7660b666be3b082eede095618d111c41323ce1a62b05aec66d698051` (plik `7d167a15…`), bez braków
- manifest instrumentacji: `pliki-instrumentacji.sha256`
- tożsamość instrumentacji `4cae4e6e…2079`

### Przebiegi nieważne (zachowane, oznaczone, z wyjaśnieniem `.txt`)

Wszystkie wynikały z błędnej specyfikacji **nowych bramek tego etapu**, a nie z wady artefaktu. Kompilacja wykonana jest jedna (`budowa-2`).

- **`budowa-1.NIEWAZNY`:** F1 zatrzymała przebieg **przed** kompilacją. Zakładała jedno zastąpienie, a nakładka od PREP ma 8 udokumentowanych. Skrypt zachowany jako `buduj_gr.sh.NIEWAZNY-1`.
- **`dokonczenie-1/2/3.NIEWAZNY`:** kolejne poprawki porównania F3b, każdorazowo bez zmiany ELF i stripped (sprawdzone `sha256sum -c` oraz `cmp` strip(ELF)):
  - porównanie surowych bajtów;
  - wskaźniki rozwiązywane tylko do napisów;
  - pominięte tablice bajtów.

  Zachowane skrypty i wyniki `f3b.NIEWAZNY-*.json`. Zmiana nie osłabia bramki: wymóg przeszedł od nazw symboli do treści tablic.
- **`analiza-1.ZASTAPIONY`:** narzędzie analizy kontekstu nie modelowało R12 z `movabs` (§11).
- **`gnf-adapter-test-1`, `gnf-final-test-1`, `gnf-diag-1/2`:** ZASTĄPIONE (adaptacje testów i przebiegi diagnostyczne).

## 11. Analiza kontekstu specyficzna dla artefaktu (ELF GPU1-R)

Narzędzie `.brb-build/6s5a-gpu-native-final/analiza/analiza_kontekstu.py` (przebieg `analiza-2`) korzysta bez zmian z funkcji `kontekst_v6_6s5a` i `awaryjne_6s5a`. Wynik `kontekst-GPU1-R.json`: **OK**.

- **Okno** `diag6s5a_okno_audytu`: 0x1ba640–0x1ba672 (50 B). Liniowa deasemblacja ciągła, 18 instrukcji.
- **Wywołania zegara w oknie:**
  - `movabs $0x11bd40,%r12` (jedyny zapis R12 w oknie poza push/pop), potem `call *%r12` ×2;
  - cel `czas_monotoniczny_ns` (0x11bd40), RA **0x1ba654** i **0x1ba665**;
  - K1 (funkcja i wiersz CFI pod ra−1 == ra) i K2 (instrukcja kończy się dokładnie na RA) spełnione;
  - CFI w RA: CFA = RSP+32, RA = CFA−8, rbx/rbp/r12 zapisane.

  Cel jest rozpoznawalny wyłącznie przez wartość R12, rejestru zachowywanego: natywna ścieżka B wymaga R12 = 0x11bd40 w surowych rejestrach.
- **`czas_monotoniczny_ns` → `hpet_odczytaj_tick`:** `call *%rax` (bezpośrednio poprzedzające `movabs`), RA **0x11bd4c**; K1 i K2 spełnione; CFA RSP+8.
- **`hpet_odczytaj_tick`:** 0x11bca0–0x11bd32, 36 instrukcji, każda z CFI względem RSP. Maks. CFA−RSP = 8, brak wywołań.
- **Rozmiar przechwycenia stosu:** od RSP do slotu RA okna potrzeba maks. 16 B. Przechwycenie ma 512 B (wystarcza). Maks. głębokość AW = 3 krawędzie.
- **Translacja:** stos jądra `stack_bottom` 0xa76000 – `stack_top` 0xa86000 (16 stron). Przechwycenie 512 B obejmuje maks. 2 strony. K5: każda strona [RSP, RSP+512) przetłumaczona niezależnie z tablic migawki tej obserwacji (CR3); liść zapisywalny, nadzorcy; PA == walker == adapter.
- **Wywołania pośrednie w oknie:** wyłącznie dwa `call *%r12`.

Analiza nie jest dowodem natywnym. Opisuje, co obserwacja natywna musi spełnić dla tego artefaktu.

## 12. Projekt kontraktu `kvm-gpu-1` v3 (NIEWYKONYWALNY)

Katalog: `.brb-build/6s5a-gpu-native-final/kontrakt/projekt-1/` (generator `projekt_v3.py`, przebieg `gnf-kontrakt-1`).

- `tozsamosc-kvm-gpu-1.GPU1-R.json` (`927c5d41…`): baza commit, ELF, stripped, ISO, układ, BRB EFI, `tapety`, instalator, łatka, różnice źródła, manifest instrumentacji, wersja i rozmiar rekordu, produkcja GMR, historyczny GPU1, profil maszyny, limity.
- `kontrakt-kvm-gpu-1.v3.PROJEKT.json` (`0ad4f0be…`):
  - status **PROJEKT**, `narzedzia_commit` = null, polityka v3, artefakt GPU1-R, wersja rekordu 2 / 19016;
  - ELF `58519fb8…`, układ `d699040e…`, ISO `9adf3793…`, stripped, BRB EFI, instrumentacja `4cae4e6e…`;
  - adapter `sesja_gpu_6s5a.py` (`gpu-adapter-1`), kolejność 7 punktów, profil QEMU, przechodni manifest narzędzi (25 modułów).
- `manifest-narzedzi-gpu.v3.PROJEKT.json` (`ecd9674f…`), `polityka-gpu-natywna-v3.json` (`97f3c686…`).
- `inwentarz-wykonania.v3.PROPOZYCJA.json` (`bb5c9a57…`, 34 pliki, w tym OVMF CODE/VARS). Tożsamości programów hosta wykryto lokalnie: realpath, SHA-256, rzeczywiste wyjście `--version`, pakiet i wersja z `dpkg-query`, bez zgadywania.

| Program | realpath | Wersja (z `--version`) | Pakiet |
|---|---|---|---|
| python3 | `/usr/bin/python3.14` | Python 3.14.4 | python3.14-minimal 3.14.4-1ubuntu0.2 |
| qemu-system-x86_64 | `/usr/bin/qemu-system-x86_64` | QEMU 10.2.1 (Debian 1:10.2.1+ds-1ubuntu3.3) | qemu-system-x86 |
| objdump | `/usr/bin/x86_64-linux-gnu-objdump` | GNU Binutils 2.46 | binutils-x86-64-linux-gnu 2.46-3ubuntu2.2 |
| x86_64-linux-gnu-nm / readelf | `/usr/bin/x86_64-linux-gnu-{nm,readelf}` | GNU Binutils 2.46 | jw. |
| systemctl | `/usr/bin/systemctl` | systemd 259 (259.9-0ubuntu0.1) | systemd |

Uwaga: `gdb` służy wyłącznie budowie układu (gate i `uklad`), a nie decyzji ani sesji, więc nie ma go w inwentarzu wykonania. Procedura wykonania dla GPU1-R nie była przygotowywana w tym etapie. Propozycje ADAPTER (związane z GPU1) pozostają historyczne.

**Starsze projekty zachowane:** PREP v1 i ADAPTER v2, zgodne (§2).

Kontrakt nie może być finalizowany wobec niezatwierdzonych narzędzi. Finalizacja wymaga kolejno: commitu narzędzi, regeneracji (status ZATWIERDZONY, `narzedzia_commit`, manifest z commitu), nowego inwentarza wykonania i osobnej autoryzacji właściciela.

## 13. Próba na sucho (rzeczywisty adapter, `python3 -I`, artefakty GPU1-R)

- `decyduj --tryb natywny` na PROJEKT: **ZABLOKOWANE, kod 3**. Akceptacja natywna pozostaje zablokowana.
- `sesja_gpu_6s5a.py` bez `--wykonaj-kvm`: **`{"tozsamosc": "ZGODNA", "polecenie": "ZGODNE", "qemu": "NIE URUCHOMIONO", "kod_wyjscia": 10}`**.
- Strażnik QEMU (atrapa `qemu-system-x86_64` w PATH, wzorzec V6-OBS-R) nie zostawił znacznika.
- Nie powstał katalog sesji, znacznik `ZUZYTA` ani plik autoryzacji.

## 14. Przyszły profil natywny (bez zmian)

- KVM wyłącznie, 1 vCPU, 2048 MiB.
- OVMF (prywatna kopia VARS) → BRB, ISO tylko do odczytu.
- `-vga none -device virtio-gpu-pci`, tylko 2D, bez VirGL i blob.
- Jeden port szeregowy, wyłącznie QMP (bez gdbstub), bez TCG.
- Limity obciążenia: MemoryHigh 2816M, MemoryMax 3G, swap 256M, CPUQuota 300%, MemAvailable ≥ 4096 MiB.
- Jedno uruchomienie, bez ponowień.

## 15. Zasoby

Wszystkie ciężkie przebiegi szły sekwencyjnie przez `uruchom_obciazenie.py` (768M / 1G / swap 0). Wszystkie zakończyły się wynikiem OK, bez zdarzeń OOM.

| Przebieg | Szczyt obciążenia | Min. MemAvailable |
|---|---|---|
| budowa | 563 MiB | 4526 MiB |
| testy ADAPTER | 645 MiB | — |
| mutanty | 684 MiB | 4398 MiB |

Nie wyłączano systemd-oomd, nie zmieniano swapu, nie czyszczono globalnego page cache, nie kończono obcych procesów.

## 16. Czego ten etap NIE stwierdza

- Brak akceptacji natywnej i brak walidacji ścieżek awaryjnych pulpitu (GDO) i MODESET. Przebieg GPU1-R działa przed pulpitem.
- Status QMP nie ustala kolejności zdarzeń. Reset nie dowodzi izolacji IOMMU ani braku DMA.
- W11 nie jest ukończone. G4 nie jest oznaczone jako wykonane. Faza 6-S.5a i ZT-12 nie są zamknięte. Nie przygotowano artefaktów f1–f4 sesji awaryjnych GPU. Brak walidacji Multiboot2, brak 6-S.5b, brak W-2 i IOMMU.
- Nie otwierano ponownie GPU-MODESET-R ani GPU-DESKTOP-OWN-R i nie zmieniano zachowania produkcji. Ochrona fail-closed pulpitu jest nienaruszona.

## 17. Inwentarz proponowanego commitu (11 plików)

Zmienione:
1. `narzedzia/brb/gpu_natywne_6s5a.py` — `34c3915d793995fa831081b23cf50dbad7418f647aef2b8d1dde62f7ab230489`
2. `narzedzia/fixtures/diag6s5a_g/diag6s5ag_wspolne.h` — `41608149527bbc82bda8700d240860c69fec4491b52d2338c5c6d955acef7442`
3. `narzedzia/fixtures/diag6s5a_g/diag6s5ag_virtio_gpu.inc` — `cbb2f1760d705cd5dcf83d1b83b4349111b847ced59c3425d91fedd07922d847`
4. `narzedzia/fixtures/diag6s5a_g/diag6s5ag_kernel.inc` — `04de747693920be739153c8ea9b00d282ea51ad305326c3b64c624ab1bed9774`
5. `narzedzia/fixtures/diag6s5a_g/zastosuj_latke_g.py` — `128f839d6e9c403283b7b8c22a10fda334a63c85072e97b03b6f87e3af6797cd`
6. `testy/fikstura_gpu_6s5a.py` — `1c5d09822b0e965f94a11fcafad98f572690c9320166466c478b87e2b870ed3c`
7. `testy/test_6s5a_gpu_native_prep.py` — `5c158a690a4048bf23d514b4a3f5b53f6b8ceb861f8ccd5724eb260b59907936`
8. `testy/test_6s5a_gpu_native_adapter.py` — `3e6211475e876f2054ee4688cef793c851eb7dc16b31ee385e391c70eadc890c`

Nowe:

9. `testy/test_6s5a_gpu_native_final.py` — `1f71156353a80a3664882c91d5c15f71a26a97affb2367ce655a62eda7dae6e0`
10. `narzedzia/brb/mutanty_gpu_final_6s5a.py` — `f0c989a6a7e5637c6e0415b758cfaea3d29bb0f42299eaa230a92d9e18c734ce`
11. `docs/brb/faza-6-s-5a-gpu-native-final.md` — ten raport; skrót w inwentarzu końcowym jako REPO.

Skróty 1–10 są identyczne z plikami testowanymi (zapis `zrodla` kampanii mutacyjnej) i z budową (`pliki-instrumentacji.sha256`). Przestrzeń dowodów `.brb-build/6s5a-gpu-native-final/` ma inwentarz końcowy `inwentarz-gpu-native-final.sha256`. Pliki `.brb-build` nie są częścią commitu, zgodnie z praktyką poprzednich etapów.

Po commicie należy kolejno: zregenerować kontrakt jako ZATWIERDZONY wobec commitu narzędzi, wygenerować nowy inwentarz wykonania i uzyskać osobną autoryzację właściciela na jedną sesję `kvm-gpu-1`. Żaden z tych kroków nie został wykonany.
