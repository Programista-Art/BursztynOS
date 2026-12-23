# Faza 6-S.5a — F-H4: sesja natywna `fail-FH4-1` (polityka v2)

Scenariusz: wstrzyknięta odmowa sanityzacji ramki w produkcyjnej ścieżce zwalniania PMM.

## 0. Wynik

| pozycja | wartość |
|---|---|
| decyzja polityki | **AKCEPTACJA-AWARYJNA** (`POLITYKA_AWARYJNA_6S5A_v2`, wersja dowodów 2, adapter `fail-aud-r-1`) |
| warunki obowiązkowe | **65/65** spełnione, 0 odrzuceń, 0 braków dowodów |
| procedura | `DECYZJA-POLITYKI`, `kod_wyjscia` 0, `akceptacja_procedury` true, `konflikt` [] |
| uruchomienia QEMU | **1** |
| autoryzacja `fail-FH4-1` | **zużyta** (start QEMU 2026-12-14T23:02:23+01:00, koniec 23:03:03) |
| ponowienia | brak |
| wyniki historyczne | bez zmian: `fail-FH1-1` AKCEPTACJA-AWARYJNA 74/74 (v1); `fail-FDMA-1` **ODRZUCONE 62/68 (v1)**; `fail-FDMA-2` AKCEPTACJA-AWARYJNA 73/73 (v2) |

Dowody pokazują, że produkcyjny PMM poprawnie obsłużył tę konkretną, wstrzykniętą odmowę sanityzacji:
- ramka `0xd7ca000` nie wróciła do puli i nie została wyzerowana;
- jej zawartość pozostała równa wzorcowi diagnostycznemu we wszystkich trzech punktach;
- 64 przydziały kontrolne nie trafiły w zachowaną ramkę.

## 1. Tożsamości

### Repozytorium
- gałąź `feature/bootloader`;
- HEAD = `origin/feature/bootloader` = `bc5cd2b10ed8b6c26977404070d5d60467fd47ad`;
- 0 zmian w śledzonych plikach (przed i po sesji);
- produkcyjna baza źródeł `48f0f8d114ad8d83c3ef358d864937f36e7d2111`: `git diff` dla `jadro/`, `sterowniki/` i `Makefile` jest pusty;
- jedyny nieśledzony plik przed sesją to raport `docs/brb/faza-6-s-5a-fdma-2-natywna.md`; pozostał nietknięty, bez commitu.

### Narzędzia

| element | SHA-256 |
|---|---|
| polityka `awaryjne_6s5a.py` | `6fb20c43776b07ef346bdbd3d59dc6bf11dcedd3cd1c8cb828e88efbd5577ec1` |
| adapter `sesja_awaryjna_6s5a.py` | `b5a56e856f69f6ef70d1562abff3a1ef9ef15cf261d9dbd561aca7a7d92fc4fd` |
| preflight v3.3 | `f66219b362ad9007e872201b84f41a3cb82a1c428f9cac75095ecdcef00c9ddd` |
| manifest narzędzi (plik / kanoniczny) | `924289fe6b82f6881d199c5e6df1acaea581d7f27fbbcb618aa76dbc62d61669` / `8220d639635a9dd5ecf852834ab483bc9c7ef203c51666b52c0459a4eff660c4` |

Manifest:
- 22 wpisy; `manifest_narzedzi_kvm3p.sprawdz` = [];
- każdy z 22 plików jest bajtowo równy blobowi w HEAD;
- `kontrakt.narzedzia` == manifest.

Polityka zwraca `POLITYKA_AWARYJNA_6S5A_v2`, `WERSJA_DOWODOW` 2.

### Artefakty i kontrakty F-H4 (zweryfikowane na rzeczywistych plikach)

| element | SHA-256 |
|---|---|
| ELF diagnostyczny | `ca300024e1de47db0ae60f2d88eb7cda9169b66042d54703ce58f8af0fc3f65d` |
| jądro stripped | `bc86ca2a78bbd8eb403b79324f33464339bb01e516f6f5d1653f1b8f22650ba5` |
| ISO | `b4d904196d5c6d658b0d16c5c13453a3638d9d0049518042f0d61efe07e98358` |
| EFI BRB | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` |
| instrumentacja | `3b8833e7f2c9fa46b30a8d2d51aa6b781b5edb18fbdeb8537f2b31cbc7119b68` |
| układ (plik / kanoniczny `uklad_jadra_kvm3.kanoniczny`) | `a277c14e141367f9aaa0fd68f23f66a67638854d86928060cff7579df1eb0e3f` / `116e1158eb8b8fbd5d5b3bfc3acee3e8cc5ecdd91e1727d9a072647f5ea58d0f` |
| kontrakt tożsamości | `64caccbf36f7ef685dfdc5c9e99e2605ae25d8481b6b1e6977bc74466685179a` |
| kontrakt awaryjny (plik / kanoniczny) | `f07ffe8ca926ae7921971d0c940df50753c6ba224bf3c41c1426e3d74364bd0f` / `3eb57b4aecdf6f6f08046d7e5b750a86d4a6ab8c70601bff10025277a03cffbe` |
| zatwierdzony inwentarz wykonania | `cc8f92ed0db1cbf1e37c28cbe3ad32aba9365c3fc8f38a0bda196d0c84228a02` (`kontrakty-bc5cd2b/oczekiwane-FH4.sha256`, 32 wpisy) |

Inwentarz: `sha256sum -c --strict` OK przed sesją i po niej.

Scenariusz `FH4` ma `kod_scenariusza` 4. Zgadza się to z `#define BURSZTYN_DIAG_6S5A_F_SCENARIUSZ 4` w źródle artefaktu i z `scenariusz=4` w COM1.
- sesja: `fail-FH4-1`;
- punkty: `FH4-K0-przed`, `FH4-K1-po-odmowie`, `FH4-K2-koniec`;
- liczba warunków: 65 według fikstury finalizacji, a decyzja sesji wymieniła dokładnie 65.

Inwentarz F-DMA (`8dea1502…`, 32 wpisy) również przechodzi `-c --strict` OK po sesji.

## 2. Ograniczona weryfikacja W-3 przed QEMU (ELF F-H4)

Katalog: `.brb-build/6s5a-fail-prep/fh4-1-przed-qemu/`.

Każdy przebieg uruchomiony przez `uruchom_obciazenie.py` (768M / 1G / swap 0):

| przebieg | narzędzie (SHA-256) | wynik (SHA-256) | werdykt |
|---|---|---|---|
| `fh4-1-w3-r12-1` | `weryfikacja_r12_fh4.py` `57dab224…` | `weryfikacja-r12-FH4.json` `16b66790afd09b94cf347842e303f2ff0d2e995643db59051f4b800ada821912` | PASS |
| `fh4-1-w3-wywolania-1` | `weryfikacja_wywolan_fh4.py` `d05358c5…` | `weryfikacja-wywolan-FH4.json` `9b04caa585a3243408ae6ce55f96e3de7f10b1503a7e1dcadba8be139baa5c87` | **BLOCKED** (reguła mojego narzędzia, zachowany bez zmian) |
| `fh4-1-w3-uzup-1` | `weryfikacja_uzup_fh4.py` `0294936a…` | `weryfikacja-uzup-FH4.json` `8d4a294d01c80cbfb8fc01fac5487106ec6b811b2f2eec2663f35108eb77f522` | PASS |

Narzędzia to kopie narzędzi z F-DMA-2 z parametrami F-H4 (ELF, okno, adresy powrotu). Weryfikacji z F-DMA nie przenosiłem: każdy fakt ustaliłem ponownie na ELF F-H4.

### Przyczyna BLOCKED (`weryfikacja-wywolan-FH4.UWAGA.txt`)

Narzędzie porównywało cel ustalony z objdump i przepływu danych (`0x11bdd0`) z wynikiem `AW.cele_wywolania(elf, ra, {})` wywołanym z **pustym** zbiorem rejestrów.
- Gdy przed `call *%r12` nie stoi bezpośrednio `movabs`, polityka ustala cel wyłącznie z wartości r12 rozwiniętej z rejestrów i CFI. Przy braku rejestrów zwraca `None`, czyli cel nieznany, którego nigdy nie akceptuje.
- To nie jest rozbieżność w ELF ani w polityce.
- W F-DMA-2 ten sam warunek przeszedł przypadkowo (`None == None`).

Uzupełnienie potwierdziło trzy rzeczy:
1. jedynymi błędami przebiegu były te dwa porównania;
2. z r12 = `0x11bdd0`, czyli wartością wynikającą z przepływu danych, polityka zwraca dokładnie `[('call *r12', 0x11bdd0)]`;
3. przy innej wartości r12 nie zwraca `0x11bdd0`, więc cel zależy od rejestru, a nie od nazwy funkcji.

### Wynik (deasemblacja `objdump -d -w` od rzeczywistego początku funkcji; ciągłość liniowa sprawdzona)

| RA | instrukcja (adres) | funkcja (ra-1) = funkcja (ra) | cel | źródło celu | CFI(ra) == CFI(ra-1) |
|---|---|---|---|---|---|
| `0x11bddc` | `call *%rax` (`0x11bdda`) | `czas_monotoniczny_ns` [`0x11bdd0`, `0x11beca`) | `0x11bd30` `hpet_odczytaj_tick` | `movabs $0x11bd30,%rax` bezpośrednio przed | tak: CFA=RSP+8, RA=CFA-8 |
| `0x11bedc` | `call *%rax` (`0x11beda`) | `czas_monotoniczny_us` [`0x11bed0`, `0x11bef5`) | `0x11bdd0` | `movabs $0x11bdd0,%rax` bezpośrednio przed | tak: CFA=RSP+8 |
| `0x1b9954` | `call *%r12` (`0x1b9951`) | `diag6s5a_okno_audytu` [`0x1b9940`, `0x1b9972`) | `0x11bdd0` | przepływ danych `%r12` | tak: CFA=RSP+32; r12 CFA-16, rbp CFA-24, rbx CFA-32 |
| `0x1b9965` | `call *%r12` (`0x1b9962`) | `diag6s5a_okno_audytu` | `0x11bdd0` | przepływ danych `%r12` | tak (jw.) |

Szczegóły przepływu danych `%r12`:
- jedyne źródło wartości r12 na każdej krawędzi grafu okna (następnik liniowy, `jmp`, `jb`) to `movabs $0x11bdd0,%r12` pod `0x1b9942`;
- przy obu wywołaniach r12 ma jedną wartość, `0x11bdd0`;
- funkcje wołane przechodnio (`0x11bdd0` → `0x11bd30`) nie zapisują `%r12`;
- CFI okna zapisuje wejściowe r12 pod CFA-16.

Okno zawiera **dokładnie 2** wywołania i oba są objęte kontraktem (`ra_okna_poza_kontraktem` = []).

**Rozbieżności istotnej: brak.** Weryfikacja opiera się na granicach instrukcji, przepływie danych i CFI, a nie na samych wzorcach bajtów.

## 3. Preflight

`MemAvailable` przed `sprawdz` wynosił 5095 MiB (5217580 kB, 23:02:06). Wynik `bash .brb-build/6s5a-fail-prep/natywne/preflight-i-sesja-f.sh FH4 sprawdz` (`natywne/wyniki/preflight-FH4-1-sprawdz-1.log`, rc 0):

```
PASS: repozytorium bc5cd2b10ed8b6c26977404070d5d60467fd47ad == origin, czyste
PASS: kontrakty FH4 zgodne, uklad bez brakow, manifest narzedzi zgodny z dyskiem
PASS: dossier sesji: .brb-build/6s5a-fail/sesja-FH4/fail-FH4-1, wyniki procedury: .brb-build/6s5a-fail-prep/wyniki-sesji/fail-FH4-1
PASS: granica obrazu, pula PT 8
qemu-system-x86_64 -machine pc,hpet=on -cpu max -accel kvm -m 2G -smp 1 -nodefaults -no-user-config -vga std -global VGA.vgamem_mb=64 -audiodev none,id=snd -device intel-hda -device hda-output,audiodev=snd -netdev user,id=n1,restrict=on -device e1000,netdev=n1 -drive if=pflash,format=raw,unit=0,readonly=on,file=/k -drive if=pflash,format=raw,unit=1,file=/z -drive if=none,id=cd0,media=cdrom,readonly=on,format=raw,file=/i.iso -device ide-cd,drive=cd0,bootindex=1 -boot strict=on -serial file:/c -qmp unix:/s,server=on,wait=off -display none
PASS: ISO i profil QEMU (FH4)
PASS: host gotowy, MemAvailable 5063 MiB
PREFLIGHT PASS FH4 (bez QEMU)
```

Profil maszyny:
- KVM, 2G RAM, jeden vCPU, VGA std, jeden port szeregowy (`-serial file`), bez COM2;
- **bez** `virtio-rng`, bez zapisywalnych dysków testowych; CD-ROM `readonly=on`;
- jedyny zapisywalny pflash to prywatna kopia zmiennych OVMF w dossier.

Próba na sucho (bramka w skrypcie): kod 10, werdykt `{"tozsamosc":"ZGODNA","scenariusz":"FH4","qemu":"NIE URUCHOMIONO","kod_wyjscia":10}`, bez utworzenia katalogu sesji.

Przed sesją nie istniały ścieżki `sesja-FH4/fail-FH4-1`, `wyniki-sesji/fail-FH4-1` ani `obciazenia/fail-FH4-1.*`.

## 4. Sesja

Polecenie `bash .brb-build/6s5a-fail-prep/natywne/preflight-i-sesja-f.sh FH4 uruchom` wykonałem **jednokrotnie** (`natywne/wyniki/sesja-fail-FH4-1.log`, rc 0).
- `MemAvailable` tuż przed startem: 5102 MiB według pomiaru (23:02:20); 5054 MiB według bramki skryptu; 5052 MiB przy kontroli uruchamiacza.
- Limity: `timeout 420` → `uruchom_obciazenie.py --qemu --memory-high 2816M --memory-max 3G --swap-max 256M --cpu-quota 300% --limit 400`.
- Rekord uruchomienia: MemoryHigh 2816M, MemoryMax 3G, MemorySwapMax 256M. `query-kvm`: enabled, present. Budżet adaptera 300 s.
- Uruchamiacz: `ZAKONCZONE`, kod 0. Adapter: `ZAKONCZONO-PO-OBSERWACJACH`, `qemu_kod` 0, czas 36,8 s, ISO po sesji `NIEZMIENIONE`.
- Strażnik (`brb-straznik-fail-FH4-1.service`): wynik **OK**.
  - szczyt obciążenia 372 MiB, swap 0, 3 procesy, min `MemAvailable` 4768 MiB;
  - PSI 0; 0 zdarzeń low/high/max/oom/oom_kill.
- Nie zmieniałem ustawień systemd-oomd, pamięci podręcznej ani swapu. Po sesji nie działa żaden proces QEMU.

COM1 (fragment, rzeczywiste wyjście):
```
[6S5A-F] FH4 RAMKA pa=0x000000000d7ca000 ziarno=0x000000020d3939f8
[6S5A-F] PUNKT FH4-K0-przed STAN scenariusz=4 etap=2 cr3=0x000000007db62000
[6S5A-F] FH4 ZWOLNIENIE pa=0x000000000d7ca000 wynik=6 skutek=1 terminalny=1
[6S5A-F] PUNKT FH4-K1-po-odmowie STAN scenariusz=4 etap=3 cr3=0x000000007db62000
[6S5A-F] FH4 KONTROLA przydzialy=64 kolizje=0 zwolnione=64
[6S5A-F] PUNKT FH4-K2-koniec STAN scenariusz=4 etap=5 cr3=0x000000007db62000
[6S5A-F] SCENARIUSZ ZAKONCZONY
```
Wszystkie 7 znaczników jest w wymaganej kolejności. COM1 zawiera dokładnie jedną linię `ZWOLNIENIE` i nie zawiera `PANIC`, `KERNEL-PANIC`, `KRYTYCZNY BLAD` ani `SCENARIUSZ BLAD`.

## 5. Ramka diagnostyczna, wstrzyknięcie i wynik PMM

### Ramka
- PA `0xd7ca000`, numer ramki `0xd7ca`;
- wyrównana do 4 KiB, w domenie alokatora F-H4 `[0x1000, 0x40000000)`;
- ziarno `0x20d3939f8`;
- PA i ziarno są zgodne w COM1 i w rekordzie diagnostycznym we wszystkich trzech punktach.

### Wstrzyknięcie (instrumentacja diagnostyczna)
`diag6s5af_pmm.inc` (`9341ff59…`), funkcja `diag6s5af_fh4_zapis`:
- dla dokładnie jednej uzbrojonej ramki (`g_diag6s5af_pa`) zwraca `false` zamiast wyniku produkcyjnej reguły zapisu (`ObrazJadra::ramka_dopuszcza_zapis`);
- predykat jest używany w `decyzja_sanityzacji` → `HhdmKontrakt::ocen_sanityzacje`;
- nie psuje żadnej dereferencji HHDM, nie generuje sztucznego #PF i nie zmienia mapowań stron;
- uzbrojenie nastąpiło po K0: w K0 `g_diag6s5af_pa` = 0, w K1 i K2 = `0xd7ca000`.

### Produkcyjna odpowiedź (`jadro/mm/pmm.cpp`, `PmmZwolnijRamke`, źródło z bazy `48f0f8d`)
1. `decyzja_sanityzacji(adres, 1) != ZWOLNIJ`;
2. `return ZATRZYMANA_BEZ_SANITYZACJI` (6) **przed** `zeruj_przez_hhdm` i `ustaw_ramke_wolna`.

| pomiar | K0 | K1 | K2 | rodzaj dowodu |
|---|---|---|---|---|
| rekord: `WYNIK` / `SKUTEK` / `TERMINALNY` | 0/0/0 | **6 / 1 (ZACHOWANA) / 1** | 6/1/1 | twierdzenie jądra (rekord) |
| rekord: `DECYZJA_PO` / `BLEDNA_PO` | 0 / 0 | **5 (ALIAS_TYLKO_DO_ODCZYTU) / `0xd7ca000`** | 5 / `0xd7ca000` | rekord |
| `g_ostatnia_decyzja` / `g_ostatnia_bledna_pa` (produkcyjne zmienne PMM) | 0 / 0 | 5 / `0xd7ca000` | 5 / `0xd7ca000` | odczyt niezależny |
| `g_odmowy_sanityzacji` / `g_zatrzymane_ramki` | 0 / 0 | **1 / 1** | 1 / 1 | odczyt niezależny |
| rekord `ODMOWY_PO` / `ZATRZYMANE_PO` | — | 1 / 1 (== odczyt niezależny) | 1 / 1 | rekord |
| `PROBY_WLASCICIELA` / `TRAFIENIA` predykatu / `WEJSCIA_PA` | 0/0/0 | 1/1/1 | 1/1/1 (brak ponowienia) | instrumentacja |
| `SANITYZACJE_PA` (zapisy `zeruj_przez_hhdm` w ramce) | 0 | **0** | **0** | instrumentacja |
| bilans właściciela: zwolnione / zachowane | 0/0 | **0 / 1** | 0 / 1 | rekord |
| `RAMKA_WOLNA_PO` / `WZORZEC_OK` | — | 0 / 1 | 0 / 1 | twierdzenie jądra |

### Zawartość ramki

Bajty ramki przechwycił **adapter po adresie fizycznym przez QMP** (`z.fiz(pa, 4096)`), bez translacji tablic stron gościa.

| punkt | plik | SHA-256 | == wzorzec |
|---|---|---|---|
| K0 | `obs-00-FH4-K0-przed/ramka.bin` | `6c4665640e1f422b2d242709d8741d83ef75fd984579751f215cbd0db28804b6` | tak |
| K1 | `obs-01-FH4-K1-po-odmowie/ramka.bin` | `6c4665640e1f422b2d242709d8741d83ef75fd984579751f215cbd0db28804b6` | tak |
| K2 | `obs-02-FH4-K2-koniec/ramka.bin` | `6c4665640e1f422b2d242709d8741d83ef75fd984579751f215cbd0db28804b6` | tak |

Wzorzec oczekiwany:
- słowo *j* = `((ziarno ^ (pa + 8j)) * 0x9E3779B97F4A7C15) mod 2^64`, 512 słów;
- policzony offline z PA i ziarna z COM1: SHA-256 `6c4665640e1f422b…`;
- pierwsze słowo `0x3b12100445f9c158`, ostatnie `0x4ee6f7d3165d4e00`.

Zawartość jest identyczna przed nieudaną sanityzacją, po niej i na końcu. Nie ma zerowania ani śladu ponownego użycia ramki.

## 6. Liczniki PMM i przydziały kontrolne

| licznik | wartość |
|---|---|
| `WOLNE_PRZED` (po oknie K0, przed zwolnieniem) | `0x70c7e` = 461950 |
| `WOLNE_PO` (przed oknem K1) | `0x70c7e` = 461950 (bez zmian) |
| `WOLNE_PO_KONTROLI` (przed 3 s oczekiwania w K2; **nie** jest pomiarem chwili K2) | `0x70c7e` |
| `KONTROLNE` / `KOLIZJE` / `KONTROLNE_ZWOLNIONE` | 64 / 0 / 64 (COM1: `przydzialy=64 kolizje=0 zwolnione=64`) |
| `ETAP` K0 / K1 / K2 | 2 / 3 / 5 |

Przydziały kontrolne:
- 64 przydziały i ich zwolnienia wykonało jądro; liczba, brak kolizji z `0xd7ca000` i zwolnienia pochodzą z rekordu instrumentacji i z COM1;
- niezależnie: identyczne mapy K1 i K2 oraz stały licznik pokazują brak trwałej zmiany puli, a zachowana ramka pozostaje zajęta w K2;
- same mapy nie dowodzą, że przydziały kontrolne się odbyły, i nie zastępują tożsamości ramki.

## 7. W-2: mapy PMM

| punkt | `mapa_bitowa.bin` (131072 B) | `mapa_dostepnosci.bin` (131072 B) | wolne (popcount) | zarządzane (popcount) | wolne ⊆ zarządzane | stan ramki `0xd7ca000` |
|---|---|---|---|---|---|---|
| K0 | `482b92e36db2909a2e3dd632f315ec7ff04c2eb8984ba9d0b9be8f3107cff9ba` | `8fdce44d7f0cfbdb69d6471fe5c0567b706b2f24fa40046ee73ae7cd68d29052` | 461950 | 516134 | tak | ZAJETA (zarządzana, bit wolny 0) |
| K1 | `482b92e3…` (identyczna) | `8fdce44d…` (identyczna) | 461950 | 516134 | tak | ZAJETA |
| K2 | `482b92e3…` (identyczna) | `8fdce44d…` (identyczna) | 461950 | 516134 | tak | ZAJETA |

- Interpretacja: `mapa_bitowa` bit 1 = wolna, `mapa_dostepnosci` bit 1 = zarządzana; LSB-first; pokrycie 4 GiB. Obie mapy są pełne (`mapy_pmm`) i spójne (`mapy_spojne`).
- K0: popcount 461950 == `WOLNE_PRZED`. K1: popcount 461950 == `WOLNE_PO`. W K2 nie ma pomiaru licznika i żadnego nie przyjmowałem.
- Stan „zajęta i zarządzana w domenie” jest warunkiem **koniecznym** retencji, a nie dowodem własności. Własność wynika z PA i ziarna w rekordzie, ze zgodności bajtów ramki ze wzorcem oraz z produkcyjnych liczników odmów i zatrzymań. **Bit zero nie jest własnością zasobu.**
- Pełne surowe mapy są zachowane w `obs-0*/mapa_*.bin`; ich skróty teraz są równe skrótom z dowodów.

## 8. W-3: ścieżka do okna audytu `[0x1b9940, 0x1b9972)`

| punkt | RIP | RSP | RBP | CR3 | ścieżka | krawędzie |
|---|---|---|---|---|---|---|
| FH4-K0-przed | `0x11bd69` (`hpet_odczytaj_tick`) | `0xa807b0` | `0xee6b2800` | `0x7db62000` | **B** | 2, zweryfikowane |
| FH4-K1-po-odmowie | `0x11bd69` | `0xa807b0` | `0xee6b2800` | `0x7db62000` | **B** | 2, zweryfikowane |
| FH4-K2-koniec | `0x11bd69` | `0xa807b0` | `0xee6b2800` | `0x7db62000` | **B** | 2, zweryfikowane |

Ten sam łańcuch we wszystkich trzech punktach (`AW.ocen_stos` → `True`, „zweryfikowana sciezka powrotu do okna (2 krawedzi)”):
1. pc `0x11bd69` w `hpet_odczytaj_tick` [`0x11bd30`, `0x11bdc2`), CFI: CFA=RSP+8 → CFA `0xa807b8`, RA = `0x11bddc` (`call *r0`/`%rax` w `czas_monotoniczny_ns`);
2. pc `0x11bddc` w `czas_monotoniczny_ns`, CFI: CFA=RSP+8 → CFA `0xa807c0`, RA = `0x1b9965` (`call *r12` w `diag6s5a_okno_audytu`).

Ostatni adres powrotu leży w oknie. Oba adresy powrotu z sesji występują w weryfikacji sprzed QEMU z tą samą instrukcją, celem i CFI. **Rozbieżności brak.** RA `0x1b9954` i `0x11bedc` są zweryfikowane, ale nie wystąpiły w tej sesji.

Stos i powiązanie z obserwacją:

| punkt | `stos.bin` (512 B) SHA-256 | numer | `rejestry_sha256` |
|---|---|---|---|
| K0 | `8b461c1bc41dfe47391d4f26a02c5692b3429e4646272cf177c69cd02db9197b` | 0 | `d25b2e8986df26e2caa7e90f8636598d65566267b5dde869905ac8d45e0e1679` |
| K1 | `ed3e7a8000fd2d2ed038b05a7d0ca798f84f092321bca7ff6ac601e7fa982053` | 1 | `6f256a266187fffc11b2c93c020021efa15ef7deebbcfcd9b0a66316bef48690` |
| K2 | `59ca2394b7816ef9768faf1a95022da32225cf41693747d4c2055a483b1740bf` | 2 | `5757d2c37133c169ad6db74eb72a24a5704dd789d2443d1d8cea6c97fc59d91c` |

- Każdy stos jest powiązany z punktem, sesją `fail-FH4-1`, CR3 `0x7db62000` i VA `0xa807b0`.
- Metadane translacji adaptera: strona VA `0xa80000` → PA `0x7da45000`.
- Rejestry surowe, stos i krawędzie (z wierszami CFI) zachowano w `dowody.json` i `fh4-1-analiza/analiza-fh4.json`.

**Rozróżnienie:**
- Offline i niezależnie zweryfikowałem: granice instrukcji, cele wywołań, przepływ danych r12, CFI oraz odczyt adresów powrotu z przechwyconych bajtów stosu.
- Na zaufanym adapterze (w bieżącym modelu zaufania diagnostycznego) opiera się translacja VA→PA stosu przez aktywne CR3. **Niezależnej weryfikacji translacji offline nie twierdzę.**

## 9. 65 warunków polityki v2 (wszystkie spełnione; `decyzja-awaryjna.json`, lista `spelnione`)

1–17:
- poprawny kontrakt awaryjny;
- zgodność scenariusza, sesji, commitu, rodzaju artefaktu, instrumentacji, ELF, stripped, ISO, EFI, układu i adaptera z tożsamością;
- powiązanie dowodów z kontraktem;
- narzędzia == manifest;
- układ == tożsamość;
- ELF podany do decyzji == tożsamość;
- układ awaryjny scenariusza.

18–24: komplet obserwacji w kolejności kontraktu; każda przechwycona kompletnie, przy nieruchomej VM.

25–33:
- COM1 bez znaczników innego artefaktu i bez paniki;
- 7 znaczników F-H4 w kolejności;
- zwolnienie dotyczy tej samej ramki;
- dokładnie jedno zwolnienie właściciela.

34–51 (dla K0, K1 i K2):
- IF=0, CPL=0;
- ścieżka W-3;
- rekord PA/ziarno == COM1;
- mapy pełne i spójne;
- ramka zarządzana i zajęta w domenie;
- zawartość == wzorzec.

52–53: popcount == licznik PMM w K0 i K1.

54: w K0 zero trafień i wejść.

55: wynik 6 → ZACHOWANA, rekord terminalny.

56: bilans 0/1.

57: ALIAS_TYLKO_DO_ODCZYTU dla tej ramki.

58: jedna próba, jedno trafienie, jedno wejście, zero sanityzacji.

59: licznik wolnych bez zmian, ramka nie jest wolna, wzorzec (twierdzenie jądra).

60: K0→K1 odmowy +1 i zatrzymane +1 (niezależnie).

61: rekord == liczniki niezależne.

62: K1→K2 liczniki bez zmian.

63: brak automatycznego ponowienia.

64: 64 przydziały kontrolne bez kolizji, zwolnione, scenariusz zakończony.

65: sesja zakończona przez adapter po komplecie obserwacji.

## 10. Decyzja i procedura

- `.brb-build/6s5a-fail/sesja-FH4/fail-FH4-1/decyzja-awaryjna.json` `14e82fab53e98a6621664a5b5dea7a37139c91c5993fd266eb09cf54e53dd347`:
  - `decyzja` AKCEPTACJA-AWARYJNA, `kod` 0, `polityka` v2, `scenariusz` FH4, `sesja` fail-FH4-1;
  - `odrzucenia` [], `braki` [], `spelnione` 65.
- `.brb-build/6s5a-fail-prep/wyniki-sesji/fail-FH4-1/decyzja.json` `9c44aefc78d96d2d0e8d482285ab70997702807175ec95ad0c27ceb5ab0fe5c1`:
  - `{"decyzja": "AKCEPTACJA-AWARYJNA", "kod": 0, "utrwalona": true}`;
  - ta sama treść stdout co w F-DMA-2, stąd ten sam skrót.
- `.brb-build/6s5a-fail-prep/wyniki-sesji/fail-FH4-1/procedura.json` `888fd70a3d9f49341c484a7ec357d8dea7dfc9abf136999ebaa2a5095458f971`:
  - `wynik` DECYZJA-POLITYKI, `kod_sesji` 0, `kod_decyzji` 0, `kod_wyjscia` 0;
  - `akceptacja_procedury` true, `konflikt` [], `powod` null;
  - `decyzja_dossier_istniala_przed_decyzja` false;
  - skrót decyzji dossier == plik.
- Zapisy obciążenia `.brb-build/6s5a-fail/obciazenia/fail-FH4-1.*` (9 plików); `koniec-uruchamiacza`: ZAKONCZONE, kod 0.

## 11. Inwentarz dowodów

`.brb-build/6s5a-fail-prep/natywne/wyniki/dowody-fail-FH4-1.sha256` (0444):
- SHA-256 **`aa7c5dd550c4ad083f81fab18c4ded9662cfe58e14cc9a5154753ead63deb092`**, 110 wpisów, `sha256sum -c --strict` OK.

Zawartość:
- dossier: 10 plików oraz 3 × 11 plików obserwacji;
- `wyniki-sesji/fail-FH4-1` (2 pliki);
- `obciazenia/fail-FH4-1.*` (9 plików);
- `fh4-1-przed-qemu/` (12 plików i 27 zapisów obciążeń);
- `fh4-1-analiza/` (2 pliki i 9 zapisów obciążeń);
- logi preflightu i sesji w `natywne/wyniki`;
- oba zatwierdzone inwentarze wykonania.

Wybrane skróty:
- `dowody.json` `f50450fb…`, `com1.log` `de2c8291…`, `sesja.json` `9208d0e5…`, `polecenie.json` `c162bcaa…`;
- rekordy K0/K1/K2 `54dc6152…` / `0a6d91c3…` / `1c79ba00…`;
- analiza offline `analiza-fh4.json` `8071051aec2d64a61b851064bef9413fceb1f662334d3f47ec1e1b8fc16b82ff` (`analiza_fh4.py` `0ac1e6c3…`, przebieg `fh4-1-analiza-1`, kod 0). Analiza nie jest decyzją.

## 12. Dowody historyczne i inwentarze po sesji

- `dowody-fail-FH1-1.sha256` `3d33f1f7ad9edab5fe1529e87674efb2947d36a919018e692314e1efd30fc664` (40 wpisów): `-c --strict` OK.
- `dowody-fail-FDMA-1.sha256` `80e9f2d1a1653ae069d4797a82509842a68c4a20e79bcc2a1430316e3b569fec` (53 wpisy): OK.
- `dowody-fail-FDMA-2.sha256` `5fc3ab016cf2f5774f0315cf478ffe44f6ac3787bdf8ef962466f666019630b7` (103 wpisy): OK.
- Migawka historyczna `fh4-1-przed-qemu/migawka-historyczna-przed.sha256` `b1687780…`:
  - 234 pliki: dossier FH1-1, FDMA-1 i FDMA-2, zapisy obciążeń, wyniki procedur, kontrakty 182740e i bc5cd2b, `natywne/wyniki`, katalogi F-DMA-2, decyzje i procedury historyczne, raport F-DMA-2;
  - po sesji `-c --strict`: 0 błędów.
- Inwentarze wykonania `oczekiwane-FH4.sha256` (`cc8f92ed…`) i `oczekiwane-FDMA.sha256` (`8dea1502…`): po sesji OK.
- Nie oceniałem ponownie żadnej decyzji historycznej. **Historyczne odrzucenie `fail-FDMA-1` pozostaje odrzuceniem.**

## 13. Zmienione pliki

Brak zmian w śledzonych plikach; HEAD `bc5cd2b`. Nie zmieniałem narzędzi, kontraktów, polityk, nakładek ani źródeł produkcyjnych. Nie przebudowywałem artefaktów. Nowe, nieśledzone pliki:
- `docs/brb/faza-6-s-5a-fh4-natywna.md` (ten raport);
- `.brb-build/6s5a-fail-prep/fh4-1-przed-qemu/` (weryfikacja W-3, migawka historyczna, logi preflightu i uruchomienia, pomiary `MemAvailable`, zapisy obciążeń);
- `.brb-build/6s5a-fail-prep/fh4-1-analiza/` (analiza offline);
- `.brb-build/6s5a-fail/sesja-FH4/fail-FH4-1/`, `.brb-build/6s5a-fail-prep/wyniki-sesji/fail-FH4-1/`, `.brb-build/6s5a-fail/obciazenia/fail-FH4-1.*` (utworzone przez procedurę v3.3);
- `.brb-build/6s5a-fail-prep/natywne/wyniki/{dowody-fail-FH4-1.sha256, preflight-FH4-1-sprawdz-1.log, sesja-fail-FH4-1.log}`.

Raport `docs/brb/faza-6-s-5a-fdma-2-natywna.md` pozostał nietknięty i bez commitu.

## 14. Rodzaje dowodów

- **Natywne, niezależne od jądra:**
  - COM1;
  - rejestry i stos z QMP;
  - bajty ramki odczytane fizycznie z QMP;
  - mapy PMM i produkcyjne zmienne PMM (`g_odmowy_sanityzacji`, `g_zatrzymane_ramki`, `g_ostatnia_decyzja`, `g_ostatnia_bledna_pa`) odczytane z pamięci gościa.
- **Instrumentacja diagnostyczna:**
  - wstrzyknięcie predykatu zapisu;
  - liczniki `TRAFIENIA`, `WEJSCIA_PA` i `SANITYZACJE_PA`;
  - rekord `g_diag6s5af_dowod` (twierdzenia jądra, np. `WZORZEC_OK`, `KOLIZJE`).
- **Weryfikacja offline:**
  - deasemblacja, CFI, przepływ danych r12;
  - wzorzec ramki policzony z COM1;
  - popcount, decyzja polityki, analiza.
- **Zaufane:** translacja VA→PA stosu przez adapter `fail-aud-r-1`.
- **Wnioskowanie:** brak trwałej zmiany puli w K2 (z identyczności map, nie z pomiaru licznika).
- **Syntetyczne:** w tej sesji brak. Wcześniejsze wyniki syntetyczne nie są natywnym PASS.

## 15. Ograniczenia

- Odmowę wywołało diagnostyczne wstrzyknięcie wyniku predykatu zapisu dla jednej ramki. **Nie** wywołał jej rzeczywisty błąd strony sprzętowej ani rzeczywiste mapowanie tylko do odczytu.
- Wynik dotyczy tej konkretnej ścieżki (`PmmZwolnijRamke`, jedna ramka, decyzja ALIAS_TYLKO_DO_ODCZYTU). Nie dowodzi poprawności wszystkich ścieżek awarii PMM ani `PmmZwolnijCiagleRamki`.
- Retencję obserwowano w trzech punktach w ograniczonym czasie sesji (ok. 37 s). Wynik nie dowodzi retencji bezterminowej.
- Nie twierdzę ochrony przed zapisami DMA sprzętu ani działania IOMMU. Te nie były testowane.
- Translacja VA→PA stosu opiera się na zaufanym adapterze. Ograniczenie „ra zamiast ra-1” jest przyjęte tylko dla zweryfikowanych ścieżek ELF F-H4 (`0x11bddc`, `0x11bedc`, `0x1b9954`, `0x1b9965`).
- Wynik przydziałów kontrolnych (64 / 0 kolizji / 64 zwolnione) pochodzi z twierdzenia jądra i COM1; mapy potwierdzają tylko brak trwałej zmiany i zajętość zachowanej ramki.
- Pierwszy przebieg mojego narzędzia W-3 dał BLOCKED (reguła porównania, §2). Zachowałem go z uwagą; uzupełnienie jest wąskie i nie stanowi kampanii korekcyjnej.
- Otwarte poza tym etapem:
  - V6 ma nadal ocenę PARTIAL;
  - propozycja V6-OBS-R jest nierozstrzygnięta;
  - walidacja VirtIO-GPU i Multiboot2 nie została wykonana;
  - nie zamknąłem Fazy 6-S.5a ani ZT-12.

## 16. STOP

Wykonałem dokładnie jedną sesję `fail-FH4-1` i jej obowiązkową decyzję offline. Autoryzacja jest zużyta. Nie było ponowień, powtórzeń F-H1 ani F-DMA, V6, implementacji V6-OBS-R, walidacji VirtIO-GPU ani Multiboot2. Nie przebudowywałem artefaktów, nie modyfikowałem narzędzi, kontraktów, polityk, źródeł ani dowodów historycznych. Nie robiłem commitu, pusha ani merge, nie implementowałem 6-S.5b.

Czekam na akceptację wyniku przez właściciela.
