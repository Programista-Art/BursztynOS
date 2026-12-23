# Faza 6-S.5a: końcowa akceptacja produkcyjna

Data: 2026-12-22. Sesja `fpa-prod-1`, 21:52:08–21:52:41.

**Wynik: AKCEPTACJA-PRODUKCYJNA.** Obecne, nieinstrumentowane jądro uruchomiło się w KVM do gotowego pulpitu. Spełniło wszystkie kryteria P1–P8 (57 z 57 kontroli). Wykonano jedną sesję, bez ponowień.

Wynik dotyczy jądra o skrócie z §1 i opisanego profilu maszyny. Nie jest certyfikacją ISO do wydania ani formalnym zamknięciem fazy.

## 1. Tożsamość repozytorium i artefaktów

| Element | Wartość |
|---|---|
| gałąź, HEAD = origin = zdalna gałąź | `feature/bootloader`, `6214b2a8e44359ae6256a4cba577cbc298222227` |
| commit źródeł jądra | `4963507380bf1ec6b3b7dfd5cae534bebefb52fd`; HEAD dodaje tylko raport z przygotowania |
| drzewo przed sesją | czyste |
| kontrakt wykonania | `fb72d6428d572aff126b094b1c3f25b1fe054800f629b2ab3de03de78fec12a5` |
| zgoda właściciela | `f736a970d157b299ab39887c678da8e4e4b61db34119fd935a4efb73299d8fc1`, zgodna |

| Artefakt | SHA-256 |
|---|---|
| `jadro-prod-fpa.elf` | `4083ef3f18b189c05ba78be7d5357886532af9e760db9f5b85731f6ad72c9ac5` |
| `jadro-prod-fpa.stripped` (jądro w ISO) | `e6f00d158a0d658afc5c57cd5ecad79643ab53d58098328731cd3001c891de1a` |
| `brb-x64.efi` | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` |
| `BursztynOS-BRB-Live-DEV.iso` | `3ca1e94111a230a76144d1fef3087fb8059562fb9ea1a862b0466834aad2c9fb` |

Artefaktów nie przebudowano. Po sesji pliki związane kontraktem nadal mają te same skróty, w tym artefakty, procedura, QEMU i OVMF.

## 2. Przebieg

1. **Pierwsza próba kontroli wstępnej, 21:20:** etap zatrzymano jako BLOCKED, bo brakowało pliku zgody. QEMU nie uruchomiono i niczego nie zużyto.
2. Właściciel utworzył zgodę o 21:50:46.
3. Zwolniono pamięć podręczną plików, a ponowiona kontrola wstępna przeszła. Limitów nie zmieniono.
4. Wykonano jedną sesję KVM, a zgoda została zużyta.
5. Niezależny audyt offline i decyzja: kod 0.

System zgłosił gotowość po 16,2 s, licząc od startu QEMU. Migawkę wykonano za pierwszym razem, przy bezczynnym procesorze i wolnych blokadach. QEMU zakończyło się kodem 0 po 30,3 s.

## 3. Macierz akceptacji P1–P8

| ID | Kryterium | Kontrole | Wynik | Najważniejszy dowód |
|---|---|---|---|---|
| P1 | właściwy artefakt, bez instrumentacji, aktywne KVM | 8/8 | **PASS** | `query-kvm` włączone, ISO niezmienione, 0 linii diagnostycznych |
| P2 | OVMF → BRB → jądro | 8/8 | **PASS** | 7 kamieni, każdy raz i we właściwej kolejności |
| P3 | PMM, VMM, HHDM | 3/3 | **PASS** | linie COM1 166, 178, 179 |
| P4 | gotowy pulpit i system | 3/3 | **PASS** | linie COM1 292, 293 |
| P5 | brak paniki, wyjątków i awarii procesów | 16/16 | **PASS** | 0 trafień, także po migawce; QEMU kod 0 |
| P6 | ochrona pamięci i własność ramek | 12/12 | **PASS** | WP, NXE, SMEP, SMAP włączone; liczniki i kwarantanna = 0 |
| P7 | migawka i niezależny audyt | 6/6 | **PASS** | 0 naruszeń, 0 braków, HHDM zgodne, IST 14/14 |
| P8 | limity i strażnik | 1/1 | **PASS** | 0 alarmów, 0 OOM |

Audyt objął 633 tablice stron, 3 przestrzenie adresowe i 300 459 mapowań. Ponowne wykonanie decyzji z tych samych dowodów dało identyczny plik.

## 4. Zużycie zasobów

| Pomiar | Wynik | Limit |
|---|---|---|
| szczyt pamięci sesji | 375,2 MiB | 2816 MiB / 3 GiB |
| swap sesji | 0 | 256 MiB |
| czas QEMU | 30,3 s | 300 s |
| czas całego obciążenia | 31,9 s | 420 s |
| najniższa dostępna pamięć hosta | 4822 MiB | start od 4096 MiB |
| szczyt pamięci audytu | 63,2 MiB | 768 MiB / 1 GiB |

W zakresie sesji nie było zdarzeń `high`, `max` ani OOM.

## 5. Dowody

Katalog `.brb-build/6s5a-final-prod/` jest poza Git.

| Plik | SHA-256 |
|---|---|
| `inwentarz-dowodow-fpa-prod-1.sha256` (97 wpisów) | `6c1b0e7cb1d5f74662de97896aed2be5fab4f68f0199ae66597323ee8302fbcf` |
| `offline/DECYZJA.json` | `e39775244ee810681971dd86921e3764e7a22e00900022a2044f3461a33e474c` |
| `offline/audyt.json` | `98f7e69d16a1f3606ba7eb6f5527a14c39fd42f77448a0cbad21bdd1b64df2d9` |
| `sesja/fpa-prod-1/sesja.json` | `69ddeb5af57126d3e9efa52f77c2faf21fb618ebac72d222ce00ff70992c3a60` |
| `sesja/fpa-prod-1/com1.log` | `b7d3a2721296afe542ead9367f610cd4dc76c9242c56db9d5312c8c9ca9dc3c1` |
| manifest migawki | `9204fbb691b6ea109a51abeabd11e49dc6971a6888da2e919a4080100b35b6ff` |
| `obciazenia/fpa-prod-1.podsumowanie.json` | `66f5a31470299ba9490424b23eff60caecc0c8d518e73e56f874094c6d8cedc7` |
| `obciazenia/fpa-prod-1.wewnatrz.json` | `01afe752cd1df7c3b3f051459f1da799d9080438e96cc336f837b1d09c08a609` |
| `ZUZYTA.json` | `7a8ea54ba86187123bebab2eb7323aa0b5e5a6164cdc25bc9b24735dbf6c627d` |

Wszystkie 25 plików migawki zgadza się z jej manifestem, a 24 kopie narzędzi z manifestem narzędzi.

## 6. Integralność dowodów historycznych

| Kontrola po sesji | Wynik |
|---|---|
| weryfikator historii, 15 inwentarzy, 81 889 wpisów | 0 niezgodności, wynik identyczny jak przed sesją |
| dowody sesji G4 `kvm-gpu-f1-r2` | 207/207 |
| przegląd zamknięcia | 16/16 |
| wcześniejsze artefakty deweloperskie | 96/96 |
| przygotowanie tej sesji | 2821/2821 |

## 7. Pozostałe ograniczenia

**Zakres sesji:**
- Profil miał zwykłe VGA i kartę e1000. **Sterowników VirtIO nie sprawdzono w jądrze produkcyjnym.** Ich dowodem pozostają testy hosta, F-DMA i sesje GPU.
- Migawka obejmuje jeden punkt po rozruchu, a jej warunek spokoju jest heurystyką. Cykl życia procesów i pamięci sprawdzono wcześniej na jądrze diagnostycznym.
- CPUID gościa i wydajności jądra produkcyjnego nie zmierzono.
- ISO pochodzi z przepływu deweloperskiego. Rygorystyczny audyt wydania nadal je odrzuca z powodu dwóch znanych znalezisk w GRUB instalatora.
- Ponowna budowa może dać inny skrót jądra przez kolejność łączenia mbedTLS. Taki plik nie jest objęty tą akceptacją.

**Decyzje właściciela, bez zmian:**
- W11 i pośrednie wywołania w przerwaniach wpływające na SHM pozostają PARTIAL.
- Multiboot2, f2–f4 i format kodów GPU w logu są odłożone.
- W-2 pozostaje otwarte, a ograniczenia X6 bez zmian.

## 8. Gotowość do zamknięcia fazy 6-S.5a

**6-S.5a jest gotowa do formalnej decyzji właściciela o zamknięciu.** Przegląd zamknięcia wskazał dla niej jeden niespełniony warunek obowiązkowy: B-1, czyli tę akceptację. Jest teraz spełniony. Trzy wymagane decyzje (W11, Multiboot2, wywołania pośrednie) właściciel podjął wcześniej.

**ZT-12 pozostaje OTWARTE.** Wymaga licznika mapowań i testów z 6-S.5b. Kolejność D-09 pozwala zamknąć 6-S.5a przy otwartym ZT-12.

Integracja z `integracja/ustawienia-tarcza` utworzy nowe jądro, które będzie wymagało własnej weryfikacji.

## 9. Status

QEMU launches 1
KVM sessions 1
TCG sessions 0
Retries 0
Production acceptance PASSED
Phase 6-S.5a OPEN, READY FOR CLOSURE DECISION
ZT-12 OPEN
Future native execution authorization NOT GRANTED

Źródeł produkcyjnych ani narzędzi akceptacji nie zmieniono. 6-S.5b nierozpoczęta. Oczekiwanie na decyzję właściciela.
