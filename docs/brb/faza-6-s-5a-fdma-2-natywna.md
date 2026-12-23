# Faza 6-S.5a — F-DMA: sesja natywna `fail-FDMA-2` (polityka v2)

Data: 2026-12-14. Gałąź `feature/bootloader`. Raport wyłącznie po polsku; identyfikatory i wartości maszynowe bez zmian.

## 0. Wynik

| pozycja | wartość |
|---|---|
| decyzja polityki (utrwalona) | **AKCEPTACJA-AWARYJNA**, kod 0, `POLITYKA_AWARYJNA_6S5A_v2` |
| warunki obowiązkowe | **73/73** spełnione, 0 odrzuceń, 0 braków |
| wynik procedury | `DECYZJA-POLITYKI`, `kod_wyjscia` 0, `akceptacja_procedury: true`, `konflikt: []` |
| kod uruchamiacza / sesji | 0 / 0 (`ZAKONCZONO-PO-OBSERWACJACH`, `qemu_kod` 0, ISO po sesji `NIEZMIENIONE`) |
| uruchomienia QEMU | **1** (KVM; TCG 0; ponowień 0) |
| autoryzacja `fail-FDMA-2` | **zużyta** (start QEMU 2026-12-14T21:59:24+01:00) |
| F-H4 / F-H1 / V6 | niewykonywane; brak autoryzacji F-H4 (zatwierdzony inwentarz nie jest autoryzacją wykonania) |
| wyniki historyczne | bez zmian: `fail-FH1-1` AKCEPTACJA-AWARYJNA 74/74 (v1); `fail-FDMA-1` **ODRZUCONE 62/68 (v1)**, bez ponownej oceny |

Akceptacja dotyczy wyłącznie zakresu kontraktu: **diagnostycznie wstrzykniętego** braku potwierdzenia resetu
urządzenia VirtIO RNG w QEMU/KVM i reakcji produkcyjnego sterownika na ten brak, obserwowanej w trzech ograniczonych punktach.

## 1. Tożsamości

### Repozytorium i narzędzia

- commit narzędzi `bc5cd2b10ed8b6c26977404070d5d60467fd47ad` (rodzic `182740efb6793dbc0a5f60627fed0647fec6fcee`), HEAD == `origin/feature/bootloader` po `git fetch`, brak zmian śledzonych (przed i po sesji);
- produkcja `48f0f8d114ad8d83c3ef358d864937f36e7d2111`: diff `jadro`, `sterowniki`, `Makefile` pusty; nakładki `narzedzia/fixtures` bez zmian;
- polityka `narzedzia/brb/awaryjne_6s5a.py` `6fb20c43776b07ef346bdbd3d59dc6bf11dcedd3cd1c8cb828e88efbd5577ec1` (`WERSJA_DOWODOW = 2`);
- adapter `narzedzia/brb/sesja_awaryjna_6s5a.py` `b5a56e856f69f6ef70d1562abff3a1ef9ef15cf261d9dbd561aca7a7d92fc4fd` (dowody: `adapter: fail-aud-r-1`);
- preflight v3.3 `.brb-build/6s5a-fail-prep/natywne/preflight-i-sesja-f.sh` `f66219b362ad9007e872201b84f41a3cb82a1c428f9cac75095ecdcef00c9ddd` (użyty bez zmian);
- manifest narzędzi: plik `924289fe6b82f6881d199c5e6df1acaea581d7f27fbbcb618aa76dbc62d61669`, kanoniczny `8220d639635a9dd5ecf852834ab483bc9c7ef203c51666b52c0459a4eff660c4`; 22 wpisy, każdy == blob w `bc5cd2b`; `MN.sprawdz` = [] ; manifest w kontrakcie == plik.

### Artefakty F-DMA (bez przebudowy) i kontrakty

| | SHA-256 |
|---|---|
| ELF diagnostyczny | `780ebd4a9be7be22123840c8ec4115f04c0d9e6e573d8c20706578ebe2b94c02` |
| jądro stripped | `2748138c39981b4addb87700a8b4c53a2f2c404cde1056a24b4f20f5982dd04a` |
| ISO | `57cfa9c2d636be830dd2a626f1bac6341cd0f9ba1e0204a2829b8e8be6e9781c` |
| EFI BRB | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` |
| instrumentacja | `a2fd39fc3552ab0871149f85d923a2dc9752abd27800e4dee6721f22b59128f9` |
| układ (plik / kanoniczny) | `f66c7c6ad4f6f2ed8d13f3359eba6dde62590440491deb6624106ee2092f7b9b` / `b1a94a101c1df72f2a210c4fc0b2831fd4a49884bc37c7f59dd146e2ca2196d2` |
| kontrakt tożsamości | `02d23b205972f587e44d6c63ce8a7dd2f297fca5924fc067ad1b70422df23135` |
| kontrakt awaryjny (plik / kanoniczny) | `40558262643c842d52cd1e9a029b9c8a85a2a75fc21c48b5cbbf2d3f273372cf` / `f4a62660c750042a6d66348550eaedeb7b73572459d651cca95bb59dc774b43d` |

Scenariusz `FDMA`, `kod_scenariusza` 7 (także `#define BURSZTYN_DIAG_6S5A_F_SCENARIUSZ 7` w źródle artefaktu i `scenariusz=7` w COM1), sesja `fail-FDMA-2`, punkty `FDMA-K0-przed`, `FDMA-K1-po-resecie`, `FDMA-K2-koniec`.

### Zatwierdzone inwentarze wykonania

| | plik | SHA-256 | wpisy | `sha256sum -c --strict` |
|---|---|---|---|---|
| FDMA | `kontrakty-bc5cd2b/oczekiwane-FDMA.sha256` | `8dea150256dda0d890527252f80631d4ab63c1d304b97988d6acae42e66e44d1` | 32 | OK przed i po sesji |
| FH4 | `kontrakty-bc5cd2b/oczekiwane-FH4.sha256` | `cc8f92ed0db1cbf1e37c28cbe3ad32aba9365c3fc8f38a0bda196d0c84228a02` | 32 | OK przed i po sesji |

Oba skopiowane z propozycji bez modyfikacji (`cp -n`, `cmp` bajtowo identyczne); żaden wcześniejszy zapis zatwierdzenia nie istniał ani nie został nadpisany.

## 2. Weryfikacja W-3 przed QEMU (zachowana do porównania)

Katalog `.brb-build/6s5a-fail-prep/fdma-2-przed-qemu/`. Liniowa deasemblacja `objdump` **od początku funkcji**
(nie wzorzec bajtów), CFI i tożsamość funkcji z `.debug_frame` / `.symtab` zatwierdzonego ELF.

| adres powrotu | funkcja wywołującego | instrukcja (granica: koniec == RA) | rzeczywisty cel | CFI(ra) == CFI(ra−1) | funkcja(ra) == funkcja(ra−1) |
|---|---|---|---|---|---|
| `0x11bddc` | `czas_monotoniczny_ns` `[0x11bdd0, 0x11beca)` | `0x11bdda: call *%rax`, poprzedza `0x11bdd0: movabs $0x11bd30,%rax` | `0x11bd30` `hpet_odczytaj_tick` | tak: CFA=RSP+8, RA=CFA−8 | tak |
| `0x11bedc` | `czas_monotoniczny_us` `[0x11bed0, 0x11bef5)` | `0x11beda: call *%rax`, poprzedza `movabs $0x11bdd0,%rax` | `0x11bdd0` `czas_monotoniczny_ns` | tak | tak |
| `0x1b9c24` | `diag6s5a_okno_audytu` `[0x1b9c10, 0x1b9c42)` | `0x1b9c21: call *%r12` | `0x11bdd0` (przepływ danych `%r12`) | tak: CFA=RSP+32, r12@CFA−16, RA=CFA−8 | tak |
| `0x1b9c35` | `diag6s5a_okno_audytu` | `0x1b9c32: call *%r12` | `0x11bdd0` (przepływ danych `%r12`) | tak | tak |

- Dekodowanie polityki (`AW.cele_wywolania`) == objdump dla `0x11bddc` i `0x11bedc`.
- Wywołania przez `%r12` w oknie: pierwszy przebieg narzędzia weryfikacyjnego (`weryfikacja-wywolan.json`, BLOCKED) wymagał
  `movabs` bezpośrednio przed `call`; to ograniczenie **mojego narzędzia**, nie polityki (zachowane bez zmian +
  `weryfikacja-wywolan.UWAGA.txt`). Uzupełnienie `weryfikacja-r12.json` (PASS): graf przepływu okna (krawędzie liniowe,
  `jmp 0x1b9c32`, `jb 0x1b9c30`) — jedynym zapisem `%r12` na każdej ścieżce do obu wywołań jest
  `0x1b9c12: movabs $0x11bdd0,%r12`; `czas_monotoniczny_ns` i (przechodnio) `hpet_odczytaj_tick` nie zawierają żadnej
  instrukcji z `%r12` (0 wystąpień w deasemblacji) — wartość zachowana przez wołanego.
- Okno zawiera dokładnie 2 instrukcje `call` (obie objęte kontraktem); żadne inne wywołanie z okna nie istnieje.
- `0x11bedc` należy do `czas_monotoniczny_us`, którego okno nie wywołuje — nie leży na ścieżce okna (zweryfikowany, w sesji niewystąpił).

## 3. Preflight

`MemAvailable` przed `sprawdz`: 4862 MiB (4979028 kB). Wynik (`natywne/wyniki/preflight-FDMA-2-sprawdz-1.log`):

```
PASS: repozytorium bc5cd2b10ed8b6c26977404070d5d60467fd47ad == origin, czyste
PASS: kontrakty FDMA zgodne, uklad bez brakow, manifest narzedzi zgodny z dyskiem
PASS: dossier sesji: .brb-build/6s5a-fail/sesja-FDMA/fail-FDMA-2, wyniki procedury: .brb-build/6s5a-fail-prep/wyniki-sesji/fail-FDMA-2
PASS: granica obrazu, pula PT 8
PASS: ISO i profil QEMU (FDMA)
PASS: host gotowy, MemAvailable 4819 MiB
PREFLIGHT PASS FDMA (bez QEMU)
```

Kod 0. Próba na sucho w ramach `sprawdz`: kod 10, `ZGODNA` (bramka v3.3). Profil QEMU: `-accel kvm`, `-m 2G`, `-smp 1`,
`-vga std`, jeden `-serial`, `-object rng-builtin,id=rng0 -device virtio-rng-pci,rng=rng0`; CD-ROM `readonly=on`,
OVMF_CODE `readonly=on`; jedyny zapisywalny `pflash` unit=1 to prywatna kopia zmiennych OVMF w dossier (jak w profilu
historycznym) — brak virtio-blk / nvme / ahci / dysku testowego. Ścieżki sesji przed startem nie istniały;
`fail-FDMA-1`, `decyzja-/procedura-FDMA.json` i `obciazenia/fail-FDMA.*` nie były używane.

## 4. Sesja

`bash .brb-build/6s5a-fail-prep/natywne/preflight-i-sesja-f.sh FDMA uruchom` — jednokrotnie (`natywne/wyniki/sesja-fail-FDMA-2.log`).
Bramki powtórzone (PASS), `MemAvailable` tuż przed startem 4823 MiB (uruchamiacz: 4818 MiB, adapter: 4788 MiB).
Limity: MemoryHigh 2816M, MemoryMax 3G, MemorySwapMax 256M, CPUQuota 300%, limit uruchamiacza 400 s, timeout 420 s;
`query-kvm` `{"enabled": true, "present": true}`. Czas sesji 38,7 s (adapter 37,3 s).

Strażnik (`brb-straznik-fail-FDMA-2.service`): wynik **OK**, szczyt obciążenia 379 MiB, swap 0, min `MemAvailable` 4481 MiB,
PSI some10 maks. 0,36, zdarzenia `high/max/oom/oom_kill` = 0, alarmy 0. systemd-oomd, swap, page cache i cudze procesy nietknięte.

## 5. Urządzenie, reset i reakcja sterownika

Dowody natywne (COM1, pamięć gościa przez QMP przy zatrzymanej VM, stan QEMU):

- urządzenie: `VirtIO-RNG`, transport modern, **BDF 00:05.0** (`bdf=0x500`), `features device=0x10130000000 driver=0x100000000`,
  MSI-X kolejki 0, `Device initialized successfully (queue 0, DRIVER_OK)`, test 16 B entropii OK; status przed resetem `0xf`
  (ACK|DRIVER|DRIVER_OK|FEATURES_OK); QEMU K0: `DRIVER_OK: Driver setup and ready`.
- **żądanie resetu**: rekord `ZADANIA_RESETU = 1` (dokładnie jedno, COM1 jeden komunikat timeout).
- **diagnostyczne maskowanie**: `ODCZYTY_MASKOWANE = 5743` (`0x166f`) — instrumentacja diagnostyczna podmieniała odczyty statusu
  tak, by potwierdzenie resetu (status 0) nie zostało zaobserwowane. **To wstrzyknięcie diagnostyczne, nie odmowa
  rzeczywistego urządzenia.** Faktyczny stan urządzenia QEMU po resecie nie jest przedmiotem akceptacji.
- reakcja produkcyjnego sterownika (COM1): `[VIRTIO-RNG] ERROR: device reset timed out (status != 0)`,
  `[VIRTIO-RNG] CRITICAL: DMA buffer quarantined due to unconfirmed device reset`;
  `[6S5A-F] FDMA RESET wynik=0 zadania=1 maskowane=5743 zwolnij=0 terminalny=1 zaparkowane=1 pmm_wejscia=0`.
- K1: `has_error = true`, `initialized = false` (pamięć `g_virtio_rng` i rekord niezależnie), ostatni zapis statusu `0x80`
  (FAILED; QEMU: `VIRTIO_CONFIG_S_FAILED`), **`dma_moze_byc_aktywne` = true** (K1, K2), `dma_terminalny` = true,
  `WYNIK_ZWOLNIJ = 0` (odmowa zwolnienia), `PRZYDZIAL_PO_TERMINALNYM = 0` (przydział odrzucony — brak restartu),
  `g_dma_bez_wyciszenia` 0 → 1 (== `BEZ_WYCISZENIA_PO`).

## 6. Deskryptory i zasoby DMA (adresy z tej sesji)

| | K0 | K1 | K2 |
|---|---|---|---|
| bufor RNG (`g_virtio_rng.dma`) | PA `0x2571000`, 1 strona, ŻYWY, właściciel `0xcbd8c8` | PUSTY (przeniesiony do parku) | PUSTY |
| park urządzenia (`g_virtio_devices[0]`, `dev_va 0xcbaa00`) | 0 wpisów | 1 wpis: PA `0x2571000`, 1 strona, ZATRZYMANY (3), wynik **`0xd4a00001` = `DMA_WYNIK_BRAK_WYCISZENIA`** | identyczny jak K1 |
| kolejka (`VirtQueue.dma`, VA `0x500000030`) | PA `0x2570000`, 1 strona, ŻYWY, właściciel `0x500000068` | **bez zmian (ŻYWY)** | bez zmian |
| `virtqueue.bin` (184 B) | `b900bac5…` | `b900bac5…` | `b900bac5…` |

Adresy fizyczne ustalone z tej sesji (nie przeniesione z `fail-FDMA-1`); PA w rekordzie == PA w COM1 == PA w deskryptorach.
Retencja: zaparkowany deskryptor ma dokładnie PA bufora RNG; kolejka pozostaje żywa u właściciela (niezwolniona);
liczniki K1→K2 (`ZADANIA_RESETU`, `WEJSCIA_ZAKRESOW`, `ZAPISY_STATUSU`, `ZATRZYMANYCH_PO`, `SANITYZACJE_ZAKRESOW`) bez zmian.

## 7. W-2: mapy PMM

| | K0 | K1 | K2 |
|---|---|---|---|
| `mapa_bitowa` (131072 B, 4 GiB) | `b1e430d3b956118bcecd7ebbacb407096a0abdd3036bc95f12d2180b77dd9287` | identyczna | identyczna |
| `mapa_dostepnosci` (131072 B, 4 GiB) | `4bdfd0a542d52ff580b363f6751aa292e2acaced6b7d8e44f8dc3846791c4616` | identyczna | identyczna |
| wolne (popcount `mapa_bitowa`, bit 1 = wolna) | 461945 | 461945 | 461945 |
| zarządzane (popcount `mapa_dostepnosci`, bit 1 = zarządzana) | 516134 | 516134 | 516134 |
| wolne ⊆ zarządzane | tak | tak | tak |
| licznik PMM jądra | `WOLNE_PRZED` = 461945 (`0x70c79`) == popcount | `WOLNE_PO` = 461945 == popcount | **brak pomiaru** (nie wymyślany) |
| ramka `0x2571000` (RNG) | ZAJĘTA (zarządzana, nie wolna) | ZAJĘTA | ZAJĘTA |
| ramka `0x2570000` (kolejka) | ZAJĘTA | ZAJĘTA | ZAJĘTA |

Obie ramki: wyrównane do 4 KiB, w domenie alokatora DMA `[0x100000, 0x40000000)`, liczba stron z deskryptorów (1) == rekord.
`WEJSCIA_ZAKRESOW = 0`, `SANITYZACJE_ZAKRESOW = 0`, `WOLNE_PO == WOLNE_PRZED`: brak zwolnienia / sanityzacji zakresów.
**Bit 0 nie jest dowodem własności**: tożsamość zasobu wynika z deskryptorów (park / kolejka), a „zajęta i zarządzana” jest
wyłącznie warunkiem koniecznym retencji. Pełne surowe mapy zachowane w `obs-0*/mapa_*.bin`.

## 8. W-3: kontekst wykonania w każdym punkcie

| punkt | RIP | RSP | RBP | CR3 | ścieżka | wynik polityki |
|---|---|---|---|---|---|---|
| FDMA-K0-przed | `0x11bd69` (`ret` w `hpet_odczytaj_tick`) | `0xa80860` | `0xee6b2800` | `0x7db62000` | **B** | zweryfikowana ścieżka powrotu do okna (2 krawędzie) |
| FDMA-K1-po-resecie | `0x11bd69` | `0xa80860` | `0xee6b2800` | `0x7db62000` | **B** | jw. |
| FDMA-K2-koniec | `0x11bd69` | `0xa80860` | `0xee6b2800` | `0x7db62000` | **B** | jw. |

RFL `0x2` (IF = 0), CS `0x8` (CPL 0). VM zatrzymana (`paused`) podczas odczytu, bajty COM1 przed == po.

Dowód stosu (każdy punkt osobno, związany z `punkt`/`numer`/`sesja` i `rejestry_sha256` surowych rejestrów):

| punkt | `stos.bin` (512 B od RSP) | `rejestry_sha256` | tłumaczenie (adapter, aktywny CR3) |
|---|---|---|---|
| K0 | `3e199d7cfb8b5064b52e27c6a1a725c5080da92b80d17767dbabdab0a050fe7d` | `a0392370d60a6171…` | VA `0xa80000` → PA `0x7da45000` |
| K1 | `e223044f4152b893d8116ea81a55586c38318ac50186339a265975c1db6029a4` | `5f114f56975a9282…` | VA `0xa80000` → PA `0x7da45000` |
| K2 | `c470205cd257d1f54b854106a2461e17bf7dc78161a87078aa792fb3e6ac88b7` | `f91b19883f945ea1…` | VA `0xa80000` → PA `0x7da45000` |

Odtworzona ścieżka (identyczna w K0, K1, K2; analiza offline `fdma-2-analiza/analiza-fdma2.json` tym samym kodem polityki):

1. PC `0x11bd69` w `hpet_odczytaj_tick` `[0x11bd30, 0x11bdc2)`; CFI: CFA = RSP+8, RA = CFA−8 → CFA `0xa80868`;
   **RA `0x11bddc`** (ze stosu obserwacji); miejsce wywołania `call *%rax` (`r0`) → cel `0x11bd30` == funkcja ramki niżej;
   wywołujący `czas_monotoniczny_ns`.
2. PC `0x11bddc` w `czas_monotoniczny_ns` `[0x11bdd0, 0x11beca)`; CFI: CFA = RSP+8 → CFA `0xa80870`; **RA `0x1b9c35`**;
   `call *%r12` → cel `0x11bdd0` (wartość `r12` po rozwinięciu) == funkcja ramki niżej; wywołujący `diag6s5a_okno_audytu`
   `[0x1b9c10, 0x1b9c42)` — **okno kontraktu**.

Porównanie z weryfikacją przed QEMU: obie krawędzie (`0x11bddc`, `0x1b9c35`) należą do zweryfikowanego zbioru; instrukcje,
cele i wiersze CFI identyczne; **brak rozbieżności**. `0x1b9c24` (pierwsze wywołanie w oknie) i `0x11bedc` nie wystąpiły
w żadnej obserwacji (oczekiwane: obserwacje padają w pętli oczekiwania okna).

Rozróżnienie: zwrot do okna (CFI, granice instrukcji, cele) weryfikowany jest **offline** z ELF i bajtów stosu;
tłumaczenie VA→PA stron stosu pochodzi z **zaufanego adaptera** (spacer tablic stron od CR3 obserwacji) i nie jest
niezależnie weryfikowane offline (tablice stron nie są przechwytywane) — akceptowane przez właściciela w obecnym modelu
zaufania. Ograniczenie `ra` zamiast `ra−1`: dla obu użytych adresów powrotu CFI i funkcja dla `ra` == `ra−1` — bez wpływu.

## 9. 73 warunki polityki v2 (wszystkie spełnione)

1 kontrakt awaryjny poprawny · 2 scenariusz dowodów == kontrakt · 3 sesja: dowody == kontrakt awaryjny == tożsamość ·
4–12 artefakty (commit, rodzaj, instrumentacja, ELF, stripped, ISO, EFI, układ, adapter) == tożsamość ·
13 dowody związane z tym kontraktem · 14 narzędzia sesji == manifest · 15 układ == tożsamość · 16 ELF decyzji == tożsamość ·
17 układ awaryjny scenariusza · 18 obserwacje == punkty (kolejność, komplet) ·
19–24 każda obserwacja przechwycona kompletnie, VM nieruchoma ·
25–27 COM1 bez `[6S5A-F] SCENARIUSZ BLAD`, `[6S5A-KVM]`, `[6S5A-R` · 28 COM1: 8 znaczników w kolejności ·
29 DRIVER_OK przed resetem · 30–31 COM1 bez `[KERNEL-PANIC]`, `KRYTYCZNY BLAD` · 32 dokładnie jedno niepotwierdzone żądanie resetu ·
33/40/47 IF = 0, CPL = 0 · 34/41/48 RIP w oknie albo zweryfikowana ścieżka powrotu (CFI + stos) ·
35/42/49 rekord PA rng/vq i BDF == COM1 · 36/43/50 urządzenie sterownika == BDF ·
37/44/51 mapy PMM pełne i spójne · 38/45/52 ramki rng i kolejki zarządzane i zajęte, domena DMA, strony == rekord ·
39/46/53 stan QEMU zarejestrowany (informacyjnie) · 54 K0 popcount == `WOLNE_PRZED` · 55 K1 popcount == `WOLNE_PO` ·
56 K0 DMA możliwe, deskryptory żywe, brak parku · 57 K1 jedno żądanie resetu, potwierdzenie nieobserwowane ·
58 kwarantanna (`has_error`, `!initialized`) · 59 FAILED · 60 `dma_moze_byc_aktywne` nadal true ·
61 odmowa zwolnienia, terminalny, jeden park · 62 park = PA rng, ZATRZYMANY, BRAK_WYCISZENIA ·
63 bufor rng w parku, kolejka żywa · 64 zero wejść PMM i sanityzacji · 65 `g_dma_bez_wyciszenia` +1 ·
66 przydział na terminalnym odrzucony · 67–71 K1→K2 liczniki bez zmian · 72 K2 park, kolejka, liczniki bez zmian ·
73 sesja zakończona przez adapter po komplecie obserwacji.

Pełna lista dosłownie: `decyzja-awaryjna.json` (`spelnione`).

## 10. Decyzja i procedura

- `.brb-build/6s5a-fail/sesja-FDMA/fail-FDMA-2/decyzja-awaryjna.json` `9d815c099aaa475dfb81d1af8b2412fe23bc470e603db9dae1f653416deaec57`
  (`decyzja` AKCEPTACJA-AWARYJNA, `kod` 0, `polityka` v2, `sesja` fail-FDMA-2, `scenariusz` FDMA, `odrzucenia` [], `braki` []);
- `.brb-build/6s5a-fail-prep/wyniki-sesji/fail-FDMA-2/decyzja.json` `9c44aefc78d96d2d0e8d482285ab70997702807175ec95ad0c27ceb5ab0fe5c1`
  (`{"decyzja": "AKCEPTACJA-AWARYJNA", "kod": 0, "utrwalona": true}`);
- `.brb-build/6s5a-fail-prep/wyniki-sesji/fail-FDMA-2/procedura.json` `9f735634283e76ea2196a20108f87406778efbb3c0f2917dad826248bf44a856`:
  `kod_sesji` 0, `kod_decyzji` 0, `kod_wyjscia` 0, `wynik` DECYZJA-POLITYKI, `powod` null, `konflikt` [],
  `decyzja_dossier_istniala_przed_decyzja` false, `akceptacja_procedury` true; stdout == decyzja utrwalona == kod procesu.
- zapisy obciążenia `.brb-build/6s5a-fail/obciazenia/fail-FDMA-2.*` (9 plików; `koniec-uruchamiacza`: ZAKONCZONE, kod 0).

## 11. Inwentarz dowodów

`.brb-build/6s5a-fail-prep/natywne/wyniki/dowody-fail-FDMA-2.sha256` (0444)
`5fc3ab016cf2f5774f0315cf478ffe44f6ac3787bdf8ef962466f666019630b7`, **103 wpisy**, `sha256sum -c --strict` OK. Obejmuje:
całe dossier (10 plików + 3 × 12 plików obserwacji, w tym `stos.bin`, obie mapy PMM, rekord, `virtqueue.bin`, `com1.log`,
`dowody.json`, `decyzja-awaryjna.json`, `polecenie.json`, `sesja.json`, prywatne OVMF_VARS), wyniki procedury, 9 zapisów
obciążenia, logi preflightu i sesji, weryfikację przed QEMU, analizę offline i oba zatwierdzone inwentarze.
Wybrane: `dowody.json` `73654dbf…`, `com1.log` `2f17f322…`, rekordy K0/K1/K2 `9c204ec5…` / `7f36482f…` / `2a70435f…`.

## 12. Dowody historyczne

- `dowody-fail-FH1-1.sha256` `3d33f1f7ad9edab5fe1529e87674efb2947d36a919018e692314e1efd30fc664` — `-c --strict` OK;
- `dowody-fail-FDMA-1.sha256` `80e9f2d1a1653ae069d4797a82509842a68c4a20e79bcc2a1430316e3b569fec`, 53 wpisy — `-c --strict` OK;
- migawka 131 plików (całe `.brb-build/6s5a-fail` sprzed sesji, `natywne/wyniki`, `kontrakty-182740e`, `kontrakty-bc5cd2b`,
  `decyzja-*/procedura-*.json`) `migawka-historyczna-przed.sha256` — po sesji `-c --strict` OK (bez zmian);
- historyczne inwentarze wykonania (`kontrakty-182740e`) nie są porównywane z obecnymi narzędziami — ich 3 wpisy narzędzi
  zweryfikowano wcześniej względem blobów `182740e` i kopii `.v3.2` (finalizacja FAIL-AUD-R); niczego nie przeniesiono ani nie nadpisano;
- `fail-FDMA-1` nie był oceniany polityką v2. **Historyczne odrzucenie pozostaje odrzuceniem.**

## 13. Inwentarz zmienionych plików

Śledzone: **brak zmian** (`git status --porcelain --untracked-files=no` puste; HEAD `bc5cd2b`). Nowe, nieśledzone:

- `docs/brb/faza-6-s-5a-fdma-2-natywna.md` (ten raport);
- `.brb-build/6s5a-fail-prep/kontrakty-bc5cd2b/oczekiwane-FDMA.sha256`, `oczekiwane-FH4.sha256` (zatwierdzenie właściciela);
- `.brb-build/6s5a-fail-prep/fdma-2-przed-qemu/` (weryfikacja W-3 przed QEMU, migawka, logi, zapisy obciążeń);
- `.brb-build/6s5a-fail-prep/fdma-2-analiza/` (analiza offline);
- `.brb-build/6s5a-fail/sesja-FDMA/fail-FDMA-2/`, `.brb-build/6s5a-fail-prep/wyniki-sesji/fail-FDMA-2/`,
  `.brb-build/6s5a-fail/obciazenia/fail-FDMA-2.*` (dowody sesji);
- `.brb-build/6s5a-fail-prep/natywne/wyniki/{dowody-fail-FDMA-2.sha256, preflight-FDMA-2-sprawdz-1.log, sesja-fail-FDMA-2.log}`.

Narzędzia, kontrakty, polityka, adapter, preflight, produkcja, nakładki i artefakty — niezmienione.

## 14. Rozróżnienie rodzajów dowodów

- **natywne** (ta sesja, QEMU/KVM): COM1, pamięć gościa (mapy, rekord, deskryptory, kolejka, stos), rejestry, stan urządzenia QEMU;
- **instrumentacja diagnostyczna**: wstrzyknięcie braku potwierdzenia resetu (maskowanie 5743 odczytów statusu), okna audytu,
  rekord `g_diag6s5af_dowod` — w artefakcie diagnostycznym, nie w produkcji;
- **syntetyczne**: wcześniejsze testy / mutanty / integracja (FAIL-AUD-R) — nie są tu dowodem; **SYNTHETIC PASS IS NOT NATIVE PASS**;
- **wnioskowanie**: interpretacja retencji (ramki zajęte + tożsamość deskryptorów) i ścieżki powrotu (CFI + ELF).

## 15. Ograniczenia i czego ten wynik NIE dowodzi

- nie dowodzi, że rzeczywiste urządzenie odmówiło resetu (brak potwierdzenia był wstrzyknięty diagnostycznie);
- nie obserwowano złośliwych zapisów DMA; nie testowano IOMMU;
- trzy ograniczone obserwacje (≈ 8 s) nie dowodzą retencji bezterminowej;
- zajętość ramek w PMM jest warunkiem koniecznym, nie dowodem własności; ramka niedostępna nie byłaby zasobem zachowanym;
- tłumaczenie VA→PA stosu opiera się na zaufanym adapterze (brak niezależnej weryfikacji offline);
- skrót narzędzia nie jest dowodem poprawności implementacji;
- V6 pozostaje PARTIAL w zakresie kontekstu okna audytu (propozycja V6-OBS-R: raport finalizacji FAIL-AUD-R §12) — do rozstrzygnięcia przed zamknięciem 6-S.5a;
- F-H4: zatwierdzony inwentarz, **brak autoryzacji wykonania**.

## 16. STOP

Wykonano dokładnie jedną sesję `fail-FDMA-2` i jej obowiązkową decyzję offline. Brak ponowień, F-H4, F-H1, V6,
walidacji VirtIO-GPU / Multiboot2, przebudowy, zmian narzędzi / kontraktów / produkcji / dowodów historycznych,
commitu, pushu i merge. 6-S.5b nie rozpoczęta; 6-S.5a i ZT-12 nie zamknięte.

Wynik wymaga akceptacji właściciela.
