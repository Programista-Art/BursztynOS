# Faza 8-R0-K15: drugi rozruch zainstalowanego systemu i weryfikacja trwałości (2026-12-03)

Jedyna dodatkowa, autoryzowana sesja KVM (`k15-poz-2`) według procedury z
`docs/brb/faza-8-r0-h-zasoby-weryfikacji.md` §9. Bez reinstalacji, bez `przygotuj --dysk ok`, bez kompilacji, bez
zmian kodu produkcyjnego, bez commitów.

**Status sesji: PASS.** Trwałość pliku jest potwierdzona na trzy niezależne sposoby:
- odczyt z hosta przed rozruchem 2;
- odczyt w gościu przez natywny interfejs graficzny;
- odczyt z hosta po rozruchu 2.

Integracja infrastruktury 8-R0-H w rzeczywistym przebiegu KVM: **PASS** (§8).

Bez zmian pozostają:

| Obszar | Status |
|---|---|
| Faza 6-R | PARTIAL |
| ZT-12 | otwarte |
| Referencyjny TCG | BLOCKED |
| Pełna Faza 8 | niezaimplementowana |
| Gotowość produkcyjna | niepotwierdzona |

## 1. Linia bazowa

| Element | Wartość |
|---|---|
| Gałąź / HEAD | `feature/bootloader` / `1878abc0887233deea2e0a6bf0ce583a32bcd0b1` (bez zmian od raportu 8-R0-H) |
| Drzewo robocze | wyłącznie zmiany 8-R0-H: `M` raport 8-R0-K15, `rozruch_8r0.py`, `straznik_zasobow_6r.py`; `??` raport 8-R0-H i 4 narzędzia 8-R0-H. Pliki zgodne ze skrótami zarejestrowanymi w 8-R0-H (`skrot_zasobooszczedny.py` `bfad6937…`, `rozruch_8r0.py` `ffe446f2…`, `straznik_zasobow_6r.py` `8c01be02…`). |
| Zasoby na starcie | `MemAvailable` 4983 MiB (≥ 4096 przed każdym krokiem; min. w całym przebiegu 4404 MiB); brak QEMU i budowy; 403 GB wolnego miejsca |

## 2. Artefakty (pełne SHA-256 helperem, przed i po sesji — identyczne)

| Artefakt | SHA-256 |
|---|---|
| Jądro K15 ELF (symbole audytu) `.brb-build/4c-s2-k15/prod/system_operacyjny.bin` | `d693a91b8a1cb38c7cc451fc0fd126f4e0d5e67ce43e256c041ecf467120d1c1` |
| Jądro K15 okrojone (= `\boot\jadro_a.bin` na ESP, pochodzenie: 8-R0-K15 §2.2) | `2ff0889387b2d2be1207009970717f29de08354f6c5b6501dd9a87c12c0bbfe5` |
| BRB 8-R0 `.brb-build/8r0/uefi/brb-x64-8r0.efi` (= `BOOTX64.EFI` nośnika, sprawdzone przez harness) | `958374399ddace6c75a4a72b0e2a176454679efebc63c3fb93a153b6b4e39ac1` |
| Nośnik `.brb-build/8r0-k15/nosnik/nosnik-8r0-k15.img` (0444) | `16051365251bc4e1fbae47f21bf3b1f7b09e025ab44f60a869303f6308116133` |
| `BRB.CFG` (źródło nośnika) | `116ed4690a125060d89445690962cbe34d4bafc0e4f596b1362cf735cd24df48` |
| Obraz bazowy `k15-kvm2/target.img` (0444) | `14be433ece5ca7e85c17b4749d93da97c5b51127b68e67b23551a16a4f69a271` |
| Sentinel `k15-kvm2/sentinel.img` (0444) | `88d4b8a9509984d2347ce7a5bfb94dcebe0f256243e1bb876c23cca6754dbc7e` |
| Nakładka `dyski/ok/target.qcow2` **przed** rozruchem 2 | `6dbe010828cabcd2b63a6c4788e84f19fc6d5268bd3757321e77a92cc16fc677` |
| Nakładka `dyski/ok/target.qcow2` **po** rozruchu 2 | `1335c4778ab1438323dbc95958e3ad98907b3653ce05c27d778a70f404fc2852` |
| Nakładka sentinela `dyski/ok/sentinel.qcow2` (przed = po) | `083a91eb6b82dc8334c8affb649b7a77b9cce09e7de6f6a8f5e6bb44651d3a6d` |
| Kopia `dyski-kopie/target-po-rozruchu-1.qcow2` (0444, przed = po) | `6dbe0108…c677` |
| Kopia `dyski-kopie/sentinel-po-rozruchu-1.qcow2` (0444, przed = po) | `083a91eb…3a6d` |

Historyczne, niezmienione:

| Artefakt | SHA-256 |
|---|---|
| `kvm1/target.img` | `d3dbbe8e…328f` |
| `kvm1/sentinel.img` | `88d4b8a9…c7e` |
| `6rp-kvm1/target.img` | `b65a1b06…3b82` |
| BRB produkcyjny | `b91f4044…aeb62c` |
| nośnik 8-R0 | `a3057ec0…1289` |
| ISO K15 | `b7d837e1…c4fc76` |
| ISO 6-R-P | `984e6de0…a09af` |
| ISO Fazy 6 | `00793431…c2270` |
| archiwum dowodów 8-R0-K15 | `895a3240…f6c` |
| pakiet akceptacji | `cda87b70…d9e` |

Pliki: `.brb-build/8r0-k15/nadzor-log/01-integralnosc-przed.out`, `.brb-build/8r0-k15/integralnosc-po-2.txt`.

## 3. Kopia nakładki i łańcuch backing

```bash
mkdir .brb-build/8r0-k15/dyski-kopie
cp --sparse=always .brb-build/8r0-k15/dyski/ok/target.qcow2 .brb-build/8r0-k15/dyski-kopie/target-po-rozruchu-1.qcow2
cp --sparse=always .brb-build/8r0-k15/dyski/ok/sentinel.qcow2 .brb-build/8r0-k15/dyski-kopie/sentinel-po-rozruchu-1.qcow2
chmod 0444 .brb-build/8r0-k15/dyski-kopie/*.qcow2
```

| Kontrola | Wynik |
|---|---|
| SHA-256 kopia = oryginał (target, sentinel) | **PASS** |
| Nagłówek qcow2 v3: ścieżka backing | **absolutna** `/home/programista-art/Pulpit/Bursztyn/BursztynOS/.brb-build/6r/instalacja/k15-kvm2/target.img` (i `…/sentinel.img`). Kopia w innym katalogu rozwiązuje ją do **tego samego** obrazu bazowego, ścieżka względna nie występuje. Kopia zależy więc od położenia repozytorium (przeniesienie katalogu repozytorium zerwie łańcuch obu plików). |
| `qemu-img info --backing-chain` (oryginał i kopia) | qcow2 → raw, `virtual-size` 4 294 967 296 / 67 108 864, `dirty-flag` false, format backingu `raw` |
| `qemu-img check` kopii (tylko odczyt) | brak błędów; 199/65536 klastrów; koniec obrazu 13 369 344 |
| `qemu-img compare` oryginał ↔ kopia (logicznie, przez łańcuch) | `Images are identical.` (target i sentinel) |
| Mapy alokacji (`qemu-img map`, bez przesunięć pliku) | identyczne, 44 wpisy |
| `qemu-img compare` kopia ↔ obraz bazowy | pierwsza różnica przy bajcie 537 924 608 = LBA 1 050 633 (BSP2), zgodnie z zapisami rozruchu 1 |
| Oryginał nakładki po kontrolach | SHA bez zmian `6dbe0108…` |

## 4. Trwałość przed rozruchem 2 (host)

```bash
BRB_8R0_PROFIL=.brb-build/8r0-k15/profil.json python3 narzedzia/brb/rozruch_8r0.py czytaj --dysk ok \
  --sciezka /uzytkownicy/domyslny/Dokumenty/brb8r0k15-c4e1.txt
```

Wynik: `ROZMIAR_ODCZYTANY 40 ZAPISY_PROBOWANE 0`, treść `BRB8R0K15 trwalosc 20261203 k15kvm2-c4e1` (40 B, bajtowo
równa oczekiwanej). Nakładka po odczycie: `6dbe0108…` (bez zmian). Plik: `.brb-build/8r0-k15/odczyt-hosta-przed-2.txt`.
**PASS.**

## 5. Sesja `k15-poz-2` (KVM, S3 włączone)

Polecenie: `.brb-build/8r0-k15/sesja.sh k15-poz-2 ok 2400` — scope `brb-qemu-8r0k15-k15-poz-2` (MemoryHigh 2816M,
MemoryMax 3G, MemorySwapMax 256M, CPUQuota 300%) + `straznik_zasobow_6r.py`.

Linia QEMU (`polecenie.json`):
- `-accel kvm` (jedyny);
- nośnik `bootindex=1 readonly=on`, dysk `bootindex=2`, sentinel `bootindex=3`;
- `-boot strict=on`;
- brak `disable_s3`.

Przebieg: start 18:50:50, QEMU od 18:51:00 do 18:53:17, koniec scope 18:53:26.

| Weryfikacja | Dowód | Wynik |
|---|---|---|
| `query-kvm` | `{"enabled": true, "present": true}` | PASS |
| Dysk / ESP / BSP2 | `[BRB] 8R0: cel dysk=fe7d197d-… esp=fe7d197c-… bsp=fe7d197f-…`; `nosniki 512 B=3 z GPT=1 zgodne z dysk_guid=1`; `GPT poprawny ESP LBA 2048-1050623 BSP2 LBA 1050624-5244927`; `cel zidentyfikowany jednoznacznie` | PASS |
| Potwierdzony slot | `stan kopie_poprawne=3 generacja=1 slot_potwierdzony=A`; linia jądra z `bursztyn.slot=A` | PASS |
| Przypięty skrót jądra | `SHA-256 jadra (caly plik) = 2ff0889387b2…bbfe5`; `skrot jadra zgodny z przypietym` | PASS |
| Brak kolizji z ACPI NVS | baza fizyczna `0x7C8BF000`; `zaden wlasny przydzial nie nachodzi na ACPI NVS`; brak `OBRAZ_NA_ACPI_NVS` | PASS |
| Natywne przekazanie 64-bit | `[WEJSCIE64] stan CPU i kontrakt poprawne`; `[ROZRUCH] Wejscie natywne 64-bit: kontrakt przyjety.` | PASS |
| Wykonanie jądra K15 | `pmemsave` segmentów R / R+X / R pod `0x7C8BF000` = ELF `d693a91b…` (0 różnych bajtów; R+X `2215df2d…c948`) | PASS |
| Pulpit | `[SYSTEM] Pulpit gotowy.`; `rozruch=SUKCES`; tryb instalatora: nie; timeouty VIRTIO-BLK: 0 | PASS |
| CPU | CR0 `0x80010033`, CR4 `0x300668`, EFER `0xd01` — WP, SMEP, SMAP, NXE; PCIDE=0, UMIP=0 (na pulpicie, przy aplikacjach i po ich zamknięciu) | PASS |
| BSP2 jądra | `[BSP] Wybrano kompletny wolumin GPT`, `Trwaly BSP2 pomyslnie zaladowany` | PASS |
| Błędy jądra | `[PF]` / `USER FAULT` / `KERNEL-PANIC`: 0 | PASS |

### 5.1 Zapisy (`query-blockstats`) — BRB oddzielnie od jądra

| Moment | Dysk celu | Sentinel | Nośnik |
|---|---|---|---|
| Start | 0 | 0 | 0 |
| **Przekazanie** (maszyna zatrzymana przy `[BRB] etap 4C:`) — zapisy BRB | **0** (odczyty 44, flush 5) | **0** | **0** (flush 11) |
| Pulpit — zapisy jądra | 6611 op. / 27 078 656 B | 0 | 0 |
| Otwarcie i zamknięcie pliku w GUI | bez przyrostu (6611) | 0 | 0 |
| Koniec | 6611 op. / 27 078 656 B, flush 339 | 0 | 0 |

**Analiza nakładki po sesji:**
- `target_nakladka_zakresy_zapisane`: 30 zakresów, LBA 1 050 624–1 134 847, poza BSP2: brak;
- nakładka sentinela pusta;
- `qemu-img check`: brak błędów;
- koniec obrazu bez zmian (13 369 344), czyli rozruch 2 nie zaalokował nowych klastrów.

**Różnica klaster po klastrze** — kopia po rozruchu 1 względem nakładki po rozruchu 2
(`.brb-build/8r0-k15/roznica_nakladek.py`, tylko odczyt, `roznica-nakladek-rozruch-2.json`):
- te same 30 zakresów alokacji;
- **9 klastrów (576 KiB) o zmienionej treści**: LBA 1 051 392–1 052 415 i 1 134 720–1 134 847, wszystkie w BSP2;
- **poza BSP2: brak**, w tym GPT (LBA 0–33, kopia końcowa), stan LBA 2046/2047 i ESP (LBA 2048–1 050 623) — sektory
  te nie są nawet zaalokowane w nakładce, więc pozostają bajtami obrazu bazowego `14be433e…`.

**Obserwacja (ZT-01/ZT-02, bez poprawki):** jądro zapisało ~27,1 MB na rozruch, ale zmieniło treść tylko 576 KiB.
Pozostałe zapisy nadpisały bajty identyczne z poprzednimi. [WNIOSEK] Zgodne z hipotezą bezwarunkowej ponownej
instalacji (`Wbudowana Powloka zainstalowana`, `/cytaty.txt zainstalowany` — obecne w COM1).

## 6. Audyt W^X i aliasów fizycznych (jądro uruchomione `2ff08893…`, symbole `d693a91b…`, baza `0x7C8BF000`)

| Punkt | Przestrzenie (CR3) | W+X nadzorca/użytk. | Zapisywalne aliasy kodu jądra / kodu użytk. / RO jądra | Ramki w konfliktach | Między przestrzeniami | Kod użytk. |
|---|---|---|---|---|---|---|
| Pulpit (automatycznie w harnessie) | 3 | 0/0 | 0/0/0 | 0 | 0 | 647 168 B |
| Eksplorator + Notatnik z plikiem | 4 (`0x7d320000`, `0xc9bd000`, `0x219f000`, `0xdf15000`) | 0/0 | 0/0/0 | 0 | 0 | 1 015 808 B |
| Po zamknięciu obu | 2 (`0x7d320000`, `0xc9bd000`) | 0/0 | 0/0/0 | 0 | 0 | 385 024 B |

**Cykl pieczętowania (COM1):**
- przy działających aplikacjach `zapieczetowane=173` (Notatnik `0xDF15000`);
- po zniszczeniu Notatnika 173;
- po zniszczeniu Eksploratora `0x219F000` powrót do **94**;
- `kwarantanna=0` w całej sesji.

**Zakres gwarancji:**
- migawki w 3 punktach, 2–4 przestrzenie adresowe, 1 vCPU, PCIDE=0;
- nie jest to dowód bezpieczeństwa wszystkich przejść mapowań;
- aliasy pod VA ≠ PA istniejące przed pieczętowaniem nie są wykrywane przez K15 — **ZT-12 pozostaje otwarte**;
- brak gwarancji SMP, PCID i IOMMU.

## 7. Trwałość w gościu (natywny interfejs graficzny)

| Krok | Dowód | Wynik |
|---|---|---|
| Okno Diagnostyki: Sprawny, 0 błędów, 0 ostrzeżeń; zamknięte X | `01-pulpit.png` | PASS |
| Eksplorator (dwuklik ikony) → „Dokumenty” → `/uzytkownicy/domyslny/Dokumenty` zawiera `brb8r0k15-c4e1.txt` | `02-eksplorator.png`, `03-dokumenty.png` | PASS |
| Zaznaczenie: podgląd „Rozmiar 40 B”, „Data utworzenia 2026-12-03 16:33” (rozruch 1) | `04-zaznaczony.png` | PASS |
| Dwuklik → „Plik przekazano do skojarzonej aplikacji.” → Notatnik `brb8r0k15-c4e1.txt`: `BRB8R0K15 trwalosc 20261203 k15kvm2-c4e1`, „Linii: 1”, „Otwarto: brb8r0k15-c4e1.txt” | `05-otwarty.png`; COM1: nowa przestrzeń `CR3=0xDF15000` | PASS |
| Zamknięcie Notatnika X — bez okna zapisu, zapisy dysku bez przyrostu (6611 → 6611) | `06-notatnik-zamkniety.png`, `bloki` przed/po | PASS |
| Zamknięcie Eksploratora | `07-zamkniete.png`, COM1 `przestrzen procesu zniszczona` | PASS |

Pliku nie edytowano, nie tworzono ponownie ani nie zapisywano. Inne aplikacje nie były uruchamiane.

**Semantyka zatrzymania.** `rozruch_8r0.py qmp --sesja k15-poz-2 zakoncz` zapisuje `bloki-koniec.json` i wysyła
QMP `quit`. QEMU kończy się natychmiast (`zakonczenie: QEMU zakonczony`, `qemu.log` pusty). **Gość nie wykonuje
żadnej procedury wyłączenia** (brak ACPI shutdown, brak synchronizacji systemu plików na żądanie) — odpowiednik
odcięcia zasilania po ostatnim zakończonym żądaniu zapisu. Trwałość przy tej semantyce wynika z tego, że zapis pliku
z rozruchu 1 był zakończony przed `quit` (zweryfikowane trzema odczytami). Zachowanie przy przerwaniu w trakcie zapisu
pozostaje UNKNOWN (ZT-09).

## 8. Trwałość po rozruchu 2 (host) i porównanie

| Odczyt | `ROZMIAR_ODCZYTANY` | `ZAPISY_PROBOWANE` | Treść = oczekiwana |
|---|---|---|---|
| po rozruchu 1 (8-R0-K15, `odczyt-hosta-po-1.txt`) | 40 | 0 | tak |
| przed rozruchem 2 (`odczyt-hosta-przed-2.txt`) | 40 | 0 | tak |
| po rozruchu 2 (`odczyt-hosta-po-2.txt`) | 40 | 0 | tak |

Wszystkie trzy treści są bajtowo identyczne (porównanie programowe). **PASS.**

## 9. Zasoby całego przepływu (integracja 8-R0-H)

Każda operacja hosta na dużych plikach działała w osobnej scope o limitach sesji, nadzorowanej istniejącym
strażnikiem bez zmian progów (opakowanie `.brb-build/8r0-k15/nadzor.sh`, logi `.brb-build/8r0-k15/nadzor-log/`).
Wszystkie skróty dużych plików liczył `skrot_zasobooszczedny.py`.

| Etap | Czas | `memory.peak` scope | Maks. `memory.current` (próbki 1 s) | Min. MemAvailable | PSI hosta some/full | Przyrost `memory.events` scope (high/max/oom) | Przerwanie |
|---|---|---|---|---|---|---|---|
| 01 integralność przed (20 plików, w tym 3×4 GiB i 3 ISO) | 18:49:26–18:49:58 | 28 MiB | 28 MiB | 4967 MiB | 0,00/0,00 | 0/0/0 | nie |
| 02 kopia + `qemu-img check/compare/map` | 18:50:19–18:50:32 | 78 MiB | 57 MiB | 4963 MiB | 0,00/0,00 | 0/0/0 | nie |
| 03 odczyt hosta przed (`qemu-img convert` do surowego 4 GiB + czytnik PSF) | 18:50:39–18:50:44 | **181 MiB** | 54 MiB | 4975 MiB | 0,00/0,00 | 0/0/0 | nie |
| **Sesja — przed QEMU** (harness: SHA obrazu bazowego, sentinela, nośnika, EFI) | 9 próbek | — | 28 MiB | 4984 MiB | 0,00 | 0/0/0 | nie |
| **Sesja — QEMU** | 137 próbek | — | 484 MiB (QEMU RSS HWM 334 MiB) | 4404 MiB | 0,00/0,00 | 0/0/0 | nie |
| **Sesja — po QEMU** (SHA oryginałów i nośnika, `qemu-img map/check`) | 9 próbek | — | 177 MiB | 4849 MiB | 0,00 | 0/0/0 | **nie — faza po-qemu zakończona poprawnie** (`scope testowa zniknela`) |
| Sesja — cała scope | 18:50:50–18:53:26 | 489 MiB | — | 4404 MiB | 0,00/0,00 | 0/0/0 | nie |
| 04 po rozruchu: różnica klastrów, `check`, `compare`, odczyt hosta | 18:53:50–18:53:55 | 167 MiB | 54 MiB | 4918 MiB | 0,00/0,00 | 0/0/0 | nie |
| 05 integralność po (20 plików) | 18:54:07–18:54:39 | 28 MiB | 28 MiB | 4960 MiB | 0,00/0,00 | 0/0/0 | nie |

**Scope agenta:**
- `memory.events high` = 43 544 na początku i na końcu, czyli **przyrost 0** w całym przepływie;
- `memory.peak` 2561 MiB to wartość historyczna, narastająca od utworzenia scope.

**Interpretacja:**
- Faza po QEMU, która w `k15-poz-1` zakończyła się przerwaniem strażnika (dławienie `memory.high`), tym razem
  przeszła bez żadnego zdarzenia.
- Szczytu całej sesji (489 MiB) nie należy porównywać bezpośrednio z izolowanymi pomiarami skrótu z 8-R0-H (28 MiB) ani
  ze szczytem `k15-poz-1` (2818 MiB) jako tym samym obciążeniem. Szczyt sesji zawiera pamięć QEMU (RSS ~334 MiB) i
  pamięć podręczną obrazów czytanych przez QEMU.
- Porównywalne są fazy przed i po QEMU tego samego harnessu:
  - `k15-poz-1`: scope na `memory.high` (2815 MiB), 1006 i 3215 zdarzeń high, przerwanie po QEMU;
  - `k15-poz-2`: 28 MiB i 177 MiB, 0 zdarzeń.
- Ścieżki zapisu nieoptymalizowane w 8-R0-H, czyli `qemu-img convert` w `czytaj` (`memory.peak` 181 i 167 MiB),
  zmierzono tu po raz pierwszy. Mieszczą się w limitach z dużym zapasem. Nowego wąskiego gardła nie wykryto, więc nie
  zakładano nowego zadania.

## 10. Statusy

| Obszar | Status |
|---|---|
| Linia bazowa i artefakty (pełne SHA-256 przed i po) | **PASS** |
| Kopia nakładki tylko do odczytu + łańcuch backing + równość logiczna | **PASS** (zależność od absolutnej ścieżki repozytorium odnotowana) |
| Trwałość przed rozruchem 2 (host) | **PASS** |
| Drugi natywny rozruch BRB 8-R0, KVM, S3 on | **PASS** |
| Identyfikacja dysku/ESP/BSP2, slot A, przypięty skrót, brak NVS, przekazanie 64-bit | **PASS** |
| Wykonanie dokładnie K15 (skrót + RAM = ELF) | **PASS** |
| Zapisy BRB = 0; sentinel i nośnik 0 zapisów | **PASS** |
| Zapisy jądra wyłącznie w BSP2 (w tym zmiany treści z rozruchu 2) | **PASS** |
| Audyt W^X / aliasów w 3 punktach | **PASS** (migawki; ZT-12 otwarte) |
| Trwałość w gościu (GUI) | **PASS** |
| Trwałość po rozruchu 2 (host), równość bajtowa trzech odczytów | **PASS** |
| Zatrzymanie kontrolowane (QMP `quit`, bez wyłączenia gościa) | **PASS** (semantyka opisana; zachowanie przy przerwanym zapisie UNKNOWN) |
| Strażnik: faza po QEMU zakończona bez przerwania | **PASS** |
| Integracja 8-R0-H w realnym przepływie KVM | **PASS** |
| Integralność oryginałów, kopii, nośnika, artefaktów i archiwów historycznych | **PASS** |
| Faza 6-R / referencyjny TCG / ZT-12 / pełna Faza 8 / gotowość produkcyjna | PARTIAL / BLOCKED / otwarte / niezaimplementowana / niepotwierdzona |

## 11. Ograniczenia

1. Jeden dodatkowy rozruch. Środowisko QEMU/OVMF, KVM, 1 vCPU, 2 GiB, jeden zainstalowany dysk (ZT-10 niezbadane).
2. Zatrzymanie to `quit`, a nie wyłączenie przez system gościa. Brak testu przerwania podczas zapisu.
3. Kopia nakładki odwołuje się do obrazu bazowego ścieżką absolutną. Jest użyteczna tylko przy niezmienionym położeniu
   repozytorium i obrazu bazowego.
4. Audyt jest migawkowy. Nie objął Eksploratora jako osobnego punktu bez Notatnika.
5. ZT-01 i ZT-02 potwierdzone ponownie (27,1 MB zapisów, 576 KiB faktycznych zmian). Bez poprawki.
6. Nowe narzędzia dowodowe (nieśledzone, `.brb-build/8r0-k15/`) nie są poprawkami infrastruktury:
   - `nadzor.sh` (opakowanie: istniejący strażnik + scope o limitach sesji);
   - `roznica_nakladek.py` (porównanie klastrów, tylko odczyt).

## 12. Polecenia (kolejność rzeczywista)

```bash
cd ~/Pulpit/Bursztyn/BursztynOS; export BRB_8R0_PROFIL=.brb-build/8r0-k15/profil.json
H="python3 -I narzedzia/brb/skrot_zasobooszczedny.py"; N=.brb-build/8r0-k15/nadzor.sh; K=.brb-build/8r0-k15
$N 01-integralnosc-przed $H <20 plikow, §2>
mkdir $K/dyski-kopie; cp --sparse=always … (§3); chmod 0444 $K/dyski-kopie/*.qcow2
$N 02-kopia-weryfikacja bash -c "$H …; qemu-img check …; qemu-img compare …; qemu-img map …"
$N 03-odczyt-hosta-przed bash -c "python3 narzedzia/brb/rozruch_8r0.py czytaj --dysk ok --sciezka /uzytkownicy/domyslny/Dokumenty/brb8r0k15-c4e1.txt; $H $K/dyski/ok/target.qcow2"
$K/sesja.sh k15-poz-2 ok 2400 &          # 'SESJA GOTOWA'
python3 -I $K/porownaj_pamiec.py k15-poz-2 .brb-build/4c-s2-k15/prod/system_operacyjny.bin 7C8BF000
P="python3 narzedzia/brb/rozruch_8r0.py qmp --sesja k15-poz-2"
$P ekran 01-pulpit.ppm; $P klik 1123 43; $P dwuklik 199 30; $P ekran 02-eksplorator.ppm
$P klik 141 322; $P ekran 03-dokumenty.ppm; $P klik 345 269; $P ekran 04-zaznaczony.ppm
$P dwuklik 345 269; $P ekran 05-otwarty.ppm
python3 -I $K/audyt_punkt.py k15-poz-2 aplikacje
$P bloki; $P klik 763 113; $P ekran 06-notatnik-zamkniety.ppm; $P bloki
$P klik 953 62; $P ekran 07-zamkniete.ppm
python3 -I $K/audyt_punkt.py k15-poz-2 po-zamknieciu
$P zakoncz
$N 04-po-rozruchu-2 bash -c "python3 -I $K/roznica_nakladek.py $K/dyski-kopie/target-po-rozruchu-1.qcow2 $K/dyski/ok/target.qcow2 1050624 4194304; qemu-img check …; qemu-img compare …; python3 narzedzia/brb/rozruch_8r0.py czytaj --dysk ok --sciezka …"
$N 05-integralnosc-po $H <20 plikow>
```

## 13. Dowody

**Sesja** `.brb-build/8r0-k15/sesje/k15-poz-2/` (24 MiB):

| Plik | SHA-256 |
|---|---|
| `com1.log` | `4254a680…c465` |
| `sesja.json` | `8dd07bd4…40bc` |
| `polecenie.json` | — |
| `porownanie-pamieci-elf.json` | `9654b740…dbab` |
| `audyt-global-pulpit.txt` | `29ccef02…f16f` |
| `audyt-global-aplikacje.txt` | `a3122dba…9504` |
| `audyt-global-po-zamknieciu.txt` | `3a3fa85b…c2de` |
| `audyt-*.json` | — |
| `bloki-koniec.json` | — |
| `pulpit.png` | `f14f248a…0d51` |
| `01-pulpit.png` | `d12cfdd2…f330` |
| `02-eksplorator.png` | `03c1d6fb…4bf7` |
| `03-dokumenty.png` | `2ff81e23…b49b1f` |
| `04-zaznaczony.png` | `ef2aebe9…adfd` |
| `05-otwarty.png` | `68271130…82b7` |
| `06-notatnik-zamkniety.png` | `c51482f7…2e96` |
| `07-zamkniete.png` | `d98be34a…e8e0` |

**Pozostałe:**
- log strażnika sesji: `.brb-build/8r0-k15/sesje-log/k15-poz-2-straznik.log`;
- `.brb-build/8r0-k15/k15-poz-2.out`;
- `nadzor-log/` (5 etapów, logi strażnika i wyjścia);
- `odczyt-hosta-przed-2.txt`, `odczyt-hosta-po-2.txt`;
- `roznica-nakladek-rozruch-2.json`, `integralnosc-po-2.txt`;
- kopie `dyski-kopie/`.

Archiwa historyczne nie były modyfikowane.

Bez commitów. Sesja autoryzowana zakończona; dalsze sesje i rozwój wymagają nowej zgody właściciela.
