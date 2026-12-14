# Faza 6-S.5a — F-H1: natywna sesja ścieżki awaryjnej `fail-FH1-1`

**Wynik procedury: `DECYZJA-POLITYKI`, kod 0, `akceptacja_procedury: true`. Decyzja polityki: `AKCEPTACJA-AWARYJNA` (74/74 warunków, 0 odrzuceń, 0 braków). Konflikty proceduralne: brak.**

**Uruchomienia QEMU: 1** (KVM; TCG nie użyto). **Autoryzacja `fail-FH1-1` została ZUŻYTA.** Nie było ponowień. F-DMA i F-H4 nie były wykonywane.

EXPECTED FAILURE IS NOT AUTOMATIC SUCCESS. Ten wynik dotyczy wyłącznie obsłużenia **wstrzykniętej** niezgodności walidacji HHDM w etapie 7, po aktywacji nowego CR3. Nie dowodzi poprawnej obsługi innych awarii dostępu do pamięci, wyjątków sprzętowych (#PF, #GP, #MC) ani innych etapów inicjalizacji VMM.

Oznaczenia:
- **[N]** — dowód natywny z tej sesji;
- **[S]** — dowód syntetyczny lub wcześniejszy;
- **[W]** — wnioskowanie.

## 1. Tożsamość repozytorium i narzędzi

| | |
|---|---|
| gałąź | `feature/bootloader` |
| commit narzędzi | `182740efb6793dbc0a5f60627fed0647fec6fcee` == `origin/feature/bootloader` (po `git fetch`, przed sesją i po niej) |
| rodzic | `09532557a15d05e3f0e0aae2bebc576d7e81de44` |
| źródło produkcyjne artefaktu | `48f0f8d114ad8d83c3ef358d864937f36e7d2111` (`git diff 48f0f8d HEAD -- jadro sterowniki Makefile` puste) |
| drzewo | brak zmian śledzonych przed sesją i po niej |
| `narzedzia/brb/awaryjne_6s5a.py` | `2500b386f58e81d187010fb0a14a9191415b96b9e23f46c79d07f9262ce052ca` |
| preflight v3.2 | `f05e95a5ab8c2ab738c51318b16d90cbe00b06faa6ae802e9af85dafea89d4ba` |
| manifest narzędzi (plik) | `f1523efefd334e3fd0e7aa4e78477a1955644aa2e8bf154c8ea060229c1f731e` |
| manifest narzędzi (kanoniczny) | `6ba8eddb008426d92ddcd7e4b89dc655afdf8f0c79c76d7c4d10069c554ca6eb`; 22 wpisy, każdy == blob w HEAD |
| adapter `sesja_awaryjna_6s5a.py` | `98021e1858e0b6d31955903fc21f1b3dd6e63ca502c4e8b1c28f0bffa0133898` |
| kontrakt tożsamości FH1 | `98ef3fb624f4dcc2ebbcc14c21b18fa3115c9ea4a77c315b418e31b50d5d7c7d` (bajtowo == `kontrakty-0953255`) |
| kontrakt awaryjny FH1 | plik `18ff1de8f30a99628b1132488247c14538fb899ffc5c01c51a8489375f99d2e6`, kanoniczny `3fd42593f1d42de68200dd7ddd7d8cd2ef9a777632007156ee54532caa9526ca` |

Artefakt F-H1 (bez przebudowy):

| | sha256 |
|---|---|
| ELF | `2d0329294659eacc29a1cb63a9f8a3a159754b1a7dd26bd4f6b4b0775297285a` |
| stripped | `28fdf213ad335df857e7dabd68763f6048fcd714c7ad71419216baf3d91354e0` |
| ISO | `04e2361c989320e481269469b8ceb9c3c06cb7dfb759f94230e60d369cba149b` |
| EFI | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` |
| układ (kanoniczny) | `00470d06f0a2161bad4977bb6dfa14dcef543f0e74c9cbc4d68fcfd811a67ffb` |
| instrumentacja | `8f5fe7daea239a6c27ad4f17bd7302e021fc4af1dc519bad51e90c4b24ee8102` |

Te same wartości [N] zapisał adapter w `dowody.json` (`artefakty.*`), łącznie z `narzedzia_commit` = `182740e…` i `narzedzia_manifest_sha256` = `6ba8eddb…`.

## 2. Zatwierdzone inwentarze

Inwentarze zatwierdził właściciel, a skopiowano je bez zmian z propozycji (`cmp` == propozycja) do `.brb-build/6s5a-fail-prep/kontrakty-182740e/`:

| | sha256 | wpisy |
|---|---|---|
| `oczekiwane-FH1.sha256` | `628b51de46cf7bbfb22a4e3560122981a514aef47ce8dfde453a3e27236a0111` | 32 |
| `oczekiwane-FDMA.sha256` | `add64c57708ae92400ac556d6276512486605553856cf89795f91ab3210913b9` | 32 (zatwierdzenie ≠ autoryzacja wykonania) |
| `oczekiwane-FH4.sha256` | `ae40098e1a91596295749f7c2aace81d6a2393d499e07b3071f252f09b522144` | 32 (zatwierdzenie ≠ autoryzacja wykonania) |

`sha256sum -c --strict` dało OK dla wszystkich trzech przed sesją i po niej. Katalog `kontrakty-0953255/` jest nienaruszony, łącznie z historycznym `oczekiwane-FH1.sha256` (`51f62a62…`).

## 3. Preflight

Pierwsza próba ~23:19 zakończyła się `BLOCKED: MemAvailable 3801 < 4096`, przed QEMU. Autoryzacja pozostała wtedy niewykorzystana. Zapis: `natywne/wyniki/BLOKADA-fail-FH1-1-pamiec.md`, log `preflight-FH1-sprawdz-2.log`.

Ponowiony preflight (log `natywne/wyniki/preflight-FH1-sprawdz-3.log`, kod 0, MemAvailable przed nim 5297 MiB) zaliczył wszystkie bramki:

```
PASS: repozytorium 182740efb6793dbc0a5f60627fed0647fec6fcee == origin, czyste
PASS: kontrakty FH1 zgodne, uklad bez brakow, manifest narzedzi zgodny z dyskiem
PASS: dossier sesji: .brb-build/6s5a-fail/sesja-FH1/fail-FH1-1
PASS: granica obrazu, pula PT 8
qemu-system-x86_64 -machine pc,hpet=on -cpu max -accel kvm -m 2G -smp 1 -nodefaults -no-user-config -vga std ... -serial file:/c -qmp unix:/s,server=on,wait=off -display none
PASS: ISO i profil QEMU (FH1)
PASS: host gotowy, MemAvailable 5262 MiB
PREFLIGHT PASS FH1 (bez QEMU)
```

Zakres bramek:
- repozytorium i tożsamość narzędzi;
- kompletność zatwierdzonego inwentarza (32 wpisy, `--strict`);
- kontrakty tożsamości i awaryjny;
- układ kanoniczny;
- granica obrazu jądra;
- pula PT == 8 (`static_assert` + `przeglad-pt.json`);
- jądro i EFI w ISO;
- dokładny profil QEMU: KVM bez TCG, 2G, 1 vCPU, VGA std, jeden `-serial`, bez COM2, bez RNG, nośniki tylko do odczytu;
- `/dev/kvm`;
- brak innego QEMU i obciążeń `brb-obc-*`;
- brak katalogu sesji;
- brak starych `decyzja-/procedura-FH1.json`;
- MemAvailable ≥ 4096;
- próba na sucho: kod 10, werdykt `ZGODNA`, bez katalogu sesji.

## 4. Wykonanie (jedna sesja)

`bash .brb-build/6s5a-fail-prep/natywne/preflight-i-sesja-f.sh FH1 uruchom`. Log: `natywne/wyniki/sesja-fail-FH1-1.log`.

```
PASS: host gotowy, MemAvailable 5243 MiB
START FH1 2026-12-13T23:38:14+01:00 MemAvailable 5243 MiB
OBCIAZENIE fail-FH1: ZAKONCZONE (kod 0)
SESJA KONIEC 2026-12-13T23:38:36+01:00 kod=0 (bez ponowien; kod sesji NIE jest akceptacja)
{"decyzja": "AKCEPTACJA-AWARYJNA", "kod": 0, "utrwalona": true}
PROCEDURA FH1: DECYZJA-POLITYKI kod=0
```

| | |
|---|---|
| liczba uruchomień QEMU | 1 (`polecenie.json`; `query-kvm` = `{"enabled": true, "present": true}`) |
| profil | `-accel kvm`, `-cpu max`, `-m 2G`, `-smp 1`, `-vga std`, jeden `-serial file:…/com1.log`, OVMF_CODE tylko do odczytu, prywatna kopia VARS, CD `readonly=on` |
| koniec sesji (adapter) | `ZAKONCZONO-PO-OBSERWACJACH`, `qemu_kod` 0, 19,2 s (budżet adaptera 300 s), ISO po sesji `NIEZMIENIONE` |
| uruchamiacz | kod **0**, 21,06 s (limit 400 s, `timeout 420`) |
| limity scope | MemoryHigh 2816M, MemoryMax 3G, MemorySwapMax 256M (zapis `uruchomienie.json.limity`); CPUQuota 300% przekazane przez `--cpu-quota 300%` → `systemd-run -p CPUQuota=300%` [W: z kodu uruchamiacza, zapis nie zawiera tego pola] |
| MemAvailable | przed startem 5243 MiB (skrypt), 5239 (uruchamiacz), 5218 (adapter); minimum w trakcie 5116 MiB; po sesji 5301 MiB |
| zużycie | szczyt scope 177,3 MiB, swap 0; zdarzenia `high`, `max`, `oom`, `oom_kill` = 0 |
| strażnik | `wynik: OK`, alarmy 0, PSI 0,0 |
| wyłączność / systemd-oomd / swap / page cache | zachowane, nic nie wyłączono ani nie zmieniono, nie zatrzymano żadnego obcego procesu |

## 5. Obserwacje ścieżki awaryjnej [N]

### 5.1 COM1 (`com1.log`, 19120 B, sha `5b921961…`)

```
[6S5A-F] FH1 WSTRZYKNIECIE etap=7 cr3_poprzedni=0x000000007D089000 cr3_nowy=0x000000007DB64000 oczekiwany_pml4_0=0x000000007DB63223

[VMM] KRYTYCZNY BLAD INICJALIZACJI PAMIECI: etap=0x000000000000000B kod=0x0000000000000000 szczegol=0x000000007DB64000
[VMM] HHDM nieczytelny w aktywnym CR3
[KERNEL-PANIC] Start zatrzymany: VMM nie opublikowal gotowosci, podsystemy zalezne nie startuja.
```

- Etap porażki to `0xB` = 11 (`HHDM_NIEDOSTEPNY`), a `szczegol` == PA nowego PML4.
- Po znaczniku `KERNEL-PANIC` nie ma żadnego wyjścia. Brak: `[VMM] przestrzen jadra`, `System operacyjny gotowy`, `[6S5A-F] PUNKT`, `[PAMIEC] ramki zatrzymane`, `[6S5A-KVM]`, `[6S5A-R`.
- Długość COM1 była stała w obu obserwacjach i po nich: 19120 B.

### 5.2 CR3

Z rekordu `g_diag6s5af_dowod`, zapisywanego przez jądro, odczytanego po przywróconym CR3:

| | wartość |
|---|---|
| CR3 pierwotny (poprzedni) | `0x7d089000` (== CR3 przekazania z BRB: `CR3=0x000000007D089000`) |
| CR3 próbowany (nowy PML4) | `0x7db64000` |
| odczyty CR3 | 2: `[0x7d089000, 0x7db64000]` (drugi odczyt potwierdza faktyczną aktywację nowego CR3) |
| zapisy CR3 | 2: `[0x7db64000, 0x7d089000]` (aktywacja nowego, potem przywrócenie poprzedniego; przywrócenie ostatnie) |
| CR3 w rejestrach w obu obserwacjach | `0x7d089000` (przywrócony, nie nowy) |
| `PA_PML4` rekordu | `0x7db64000` == cr3_nowy |

### 5.3 Odczyt HHDM i wstrzyknięcie (etap 7)

| pole | wartość |
|---|---|
| `HHDM_PROBY` / `WSTRZYKNIECIA` / `HHDM_WYNIK` | 1 / 1 / 0 (jedna walidacja, jedno wstrzyknięcie, wynik fałsz) |
| `HHDM_V0` (rzeczywisty odczyt przez HHDM) | `0x7db63023` == `ST_PML4_0` (wartość w tablicy) `0x7db63023` |
| `HHDM_V256` | `0x7db5e023` == `ST_PML4_256` `0x7db5e023` |
| `OCZEKIWANY_WSTRZ` | `0x7db63223` = `ST_PML4_0 ^ 0x200` (zniekształcone tylko oczekiwanie, bit 9), == wartość w COM1 |

[W] Odczyt HHDM był rzeczywisty i poprawny. Niezgodność wynikała wyłącznie z wstrzykniętego zniekształcenia wartości oczekiwanej, a nie z błędnego mapowania.

### 5.4 Publikacja VMM/HHDM i stan PMM

| | FH1-STOP-1 | FH1-STOP-2 |
|---|---|---|
| `PUB_WP`, `PUB_STRAZNIK`, `PUB_GOTOWOSC`, `PUB_HHDM_PMM`, `ZGLOS_GOTOWOSC` (rekord) | 0 | 0 |
| `DIRECT_MAP_PRZY_WSTRZ`, `VMM_GOTOWY_PRZY_WSTRZ` (rekord) | 0 | 0 |
| `vmm_zainicjalizowany` (pamięć jądra) | `00` | `00` |
| `direct_map_aktywny` | `00` | `00` |
| `bazowe_pml4_jadra` | `0` | `0` |
| `globalne_pml4` | `0` | `0` |
| `pmm_zainicjalizowany` | `01` | `01` |
| `g_odmowy_sanityzacji` (teraz / w chwili porażki) | 0 / 0 | 0 / 0 |
| `g_zatrzymane_ramki` (teraz / w chwili porażki) | 0 / 0 | 0 / 0 |
| wolne ramki PMM w chwili porażki (`WOLNE_PRZY_WSTRZ`) | `0x7c681` = 509569 (~1990 MiB) | ten sam rekord |

- VMM nie opublikował gotowości. HHDM nie został opublikowany do PMM.
- PMM był zainicjalizowany przed VMM; [W] to oczekiwana kolejność.
- Liczniki sanityzacji i zatrzymanych ramek po porażce są równe wartościom z chwili porażki (0), więc nie było sanityzacji ani zatrzymań ramek po porażce.
- Ograniczenie: `WOLNE_PRZY_WSTRZ` jest zapisane tylko w chwili porażki. Dowód nie zawiera niezależnego odczytu liczby wolnych ramek w momencie obserwacji. Brak operacji alokatora po porażce wynika z [N] braku wyjścia, niezmienności rekordu i liczników oraz [N] HLT w pętli fail-stop.

### 5.5 Stan CPU (obie obserwacje)

Obserwacje (adapter):
1. Wykrycie `KERNEL-PANIC` w COM1.
2. Po 2 s: `stop` przez QMP, odczyt rejestrów i pamięci.
3. `cont` przez QMP.
4. Po 5 s druga obserwacja.

Odstęp między obserwacjami: **7,08 s** (≥ 5 s).

Stan `paused` / `running: false` w QMP to wyłącznie zawieszenie VM na czas odczytu (`vm_nieruchoma: true`). Stan fail-stop gościa pokazują rejestry: `HLT=1`, `IF=0`, RIP w pętli `cli; hlt`.

```
CPU#0
RAX=0000000000000000 RBX=00000000001b3010 RCX=00000000fffffffc RDX=00000000000003f8
RSI=000000007db64000 RDI=0000000000285623 RBP=000000007d075000 RSP=0000000000a7e940
R8 =0000000000000011 R9 =0000000000a7ecf8 R10=0000000000270384 R11=000000007db64000
R12=000000000000000b R13=00000000001b2d10 R14=0000000000a7ecd8 R15=0000000000a7eb38
RIP=00000000001b7e32 RFL=00000046 [---Z-P-] CPL=0 II=0 A20=1 SMM=0 HLT=1
CS =0008 0000000000000000 ffffffff 00a09b00 DPL=0 CS64 [-RA]
CR0=80010033 CR2=0000000000000000 CR3=000000007d089000 CR4=00300668
EFER=0000000000000d00
```

| | FH1-STOP-1 | FH1-STOP-2 |
|---|---|---|
| RIP | `0x1b7e32` (== `rip_fail_stop` układu ELF, `zatrzymaj_start_pamieci`) | `0x1b7e32` |
| bajty od `0x1b7e30` | `fa f4 eb fc` (`cli; hlt; jmp -4`) | `fa f4 eb fc` |
| RFLAGS | `0x46` → IF = 0 | `0x46` → IF = 0 |
| CS / CPL | `0x8` / 0 (brak Ring 3) | `0x8` / 0 |
| HLT | 1 | 1 |
| CR3 | `0x7d089000` | `0x7d089000` |
| CR2 | 0 | 0 |

- Rejestry ogólne, kontrolne i segmentowe CS/SS/DS/ES, rekord dowodowy (bajtowo, sha `9c1600c2…`) oraz wszystkie odczyty pamięci są identyczne w obu obserwacjach. Wniosek: brak postępu gościa.
- **Jedyna różnica tekstowa** w surowym zrzucie to atrybuty ukrytej części deskryptorów FS i GS: `00c00000` → `00c00100` (bit `accessed`). Selektory w obu przypadkach są zerowe (`FS=0000`, `GS=0000`).
  - [W] Różnicę najpewniej wprowadza synchronizacja stanu segmentów KVM/QEMU po `cont`, a nie wykonanie kodu gościa: RIP, HLT=1, wszystkie rejestry ogólne i COM1 są niezmienione.
  - Polityka porównuje RIP, CR3 i rekord. Tej różnicy nie traktuje jako postępu i zostaje ona tutaj ujawniona jawnie.

## 6. Decyzja obowiązkowa i wynik procedury

| | |
|---|---|
| dossier (autorytatywne) | `.brb-build/6s5a-fail/sesja-FH1/fail-FH1-1/` |
| proces decyzji | `awaryjne_6s5a.py decyduj --katalog <dossier> …` (kontrakty spoza katalogu sesji), kod **0** |
| stdout (`.brb-build/6s5a-fail-prep/decyzja-FH1.json`, sha `9c44aefc…`) | `{"decyzja": "AKCEPTACJA-AWARYJNA", "kod": 0, "utrwalona": true}` |
| decyzja utrwalona (`…/fail-FH1-1/decyzja-awaryjna.json`, sha `0949085e…`) | format `bursztyn-decyzja-awaryjna-6s5a`, polityka `POLITYKA_AWARYJNA_6S5A_v1`, `scenariusz` FH1, `sesja` fail-FH1-1, `kod` 0, spełnione **74**, odrzucenia 0, braki 0 |
| wynik procedury (`.brb-build/6s5a-fail-prep/procedura-FH1.json`, sha `8c02749d…`) | `wynik` `DECYZJA-POLITYKI`, `kod_sesji` 0, `kod_decyzji` 0, `kod_wyjscia` **0**, `powod` null, `konflikt` [], `decyzja_dossier_istniala_przed_decyzja` false, `akceptacja_procedury` **true** |
| kod końcowy skryptu | 0 |

Spełnione są wszystkie warunki akceptacji proceduralnej:
- uruchamiacz zakończony kodem 0;
- proces decyzji zakończony kodem 0;
- `AKCEPTACJA-AWARYJNA`;
- poprawny scenariusz i sesja;
- JSON decyzji zgodny z kodem procesu;
- stdout zgodny z decyzją utrwaloną (walidacja v3.2);
- brak konfliktów;
- kod 0;
- `akceptacja_procedury == true`.

Nie było żadnej ręcznej reinterpretacji ani ponownej generacji dowodów.

### 6.1 Warunki F-H1 (74/74 spełnione)

1. kontrakt awaryjny poprawny
2. scenariusz dowodów 'FH1' == kontrakt 'FH1'
3. sesja: dowody == kontrakt awaryjny == tożsamość
4.–12. `artefakty.{commit, rodzaj_artefaktu, instrumentacja_sha256, elf_sha256, stripped_sha256, iso_sha256, efi_sha256, uklad_sha256, adapter_sha256}` == tożsamość (9)
13. dowody związane z tym kontraktem awaryjnym
14. narzędzia sesji == manifest kontraktu
15. układ == tożsamość (uklad_sha256, elf_sha256)
16. ELF podany do decyzji == tożsamość
17. układ awaryjny tego scenariusza
18. obserwacje ['FH1-STOP-1', 'FH1-STOP-2'] == punkty kontraktu (kolejność, komplet)
19.–22. każda obserwacja przechwycona kompletnie; VM nieruchoma w trakcie odczytu (2 × 2)
23.–25. COM1 bez `[6S5A-F] SCENARIUSZ BLAD`, `[6S5A-KVM]`, `[6S5A-R`
26. F-H1 COM1: 4 znaczniki w kolejności
27. szczegół porażki == PA nowego PML4
28. CR3 poprzedni != nowy
29. brak jakiegokolwiek wyjścia COM1 po fail-stop
30.–33. COM1 bez `[VMM] przestrzen jadra`, `System operacyjny gotowy`, `[6S5A-F] PUNKT`, `[PAMIEC] ramki zatrzymane`
34.–52. FH1-STOP-1, 19 warunków:
    - IF = 0; CPL = 0; CR3 == poprzedni;
    - `cli; hlt` przed RIP; RIP == 0x1b7e32; COM1 bez zmian;
    - odczyty CR3 = [poprzedni, nowy]; zapisy CR3 = [nowy, poprzedni];
    - jedna walidacja etapu 7, jedno wstrzyknięcie, wynik fałsz;
    - odczyt HHDM rzeczywisty, zniekształcone tylko oczekiwanie (bit 9);
    - PA PML4 == cr3_nowy;
    - zero publikacji; w chwili porażki HHDM i VMM nieopublikowane;
    - `vmm_zainicjalizowany`, `direct_map_aktywny`, `bazowe_pml4_jadra`, `globalne_pml4` == 0;
    - `g_odmowy_sanityzacji` i `g_zatrzymane_ramki` == wartość w chwili porażki.
53.–72. FH1-STOP-2: te same 19 warunków + stan identyczny z poprzednią obserwacją (brak postępu)
73. dwie obserwacje odległe o ≥ 5 s
74. sesja zakończona przez adapter po komplecie obserwacji (nie timeout / awaria QEMU)

Pełna lista dosłowna: `decyzja-awaryjna.json` → `spelnione`.

## 7. Weryfikacja po wykonaniu

- `sha256sum -c --strict` na `oczekiwane-FH1/FDMA/FH4.sha256` dał OK. Artefakty, układ, instrumentacja, kontrakty, manifest, 22 narzędzia i skrypt v3.2 są bez zmian.
- HEAD == origin == `182740e…`, brak zmian śledzonych, produkcja == `48f0f8d`.
- Brak procesów QEMU po sesji (`ps -eo comm`).
- ISO po sesji: `NIEZMIENIONE` (adapter).

## 8. Inwentarz dowodów

Pełny inwentarz SHA-256 jest w pliku `.brb-build/6s5a-fail-prep/natywne/wyniki/dowody-fail-FH1-1.sha256` (sha `3d33f1f7ad9edab5fe1529e87674efb2947d36a919018e692314e1efd30fc664`, `sha256sum -c --strict` OK). Obejmuje:
- **Dossier** `.brb-build/6s5a-fail/sesja-FH1/fail-FH1-1/`:
  - `com1.log` (5b921961…), `dowody.json` (95b0a3d5…), `decyzja-awaryjna.json` (0949085e…);
  - `polecenie.json`, `sesja.json`, `qemu.log` (pusty);
  - `OVMF_VARS_4M.prywatna.fd`;
  - `obs-00-FH1-STOP-1/*` i `obs-01-FH1-STOP-2/*` (9 plików pamięci każda);
  - `tmp-0{0,1}-*.bin`.
- **Uruchamiacz** `.brb-build/6s5a-fail/obciazenia/fail-FH1.*`: autoryzacja, gotowość, potwierdzenie, uruchomienie, wewnątrz, koniec-uruchamiacza, podsumowanie, `straznik.log`, `obciazenie.log`.
- **Wyniki procedury:** `.brb-build/6s5a-fail-prep/decyzja-FH1.json` (9c44aefc…), `.brb-build/6s5a-fail-prep/procedura-FH1.json` (8c02749d…).
- **Logi:**
  - `natywne/wyniki/sesja-fail-FH1-1.log` (4a611cbc…);
  - `natywne/wyniki/preflight-FH1-sprawdz-3.log` (bbe36a39…);
  - zapis wcześniejszej blokady: `BLOKADA-fail-FH1-1-pamiec.md`, `preflight-FH1-sprawdz-2.log`.

Żaden dowód nie został zmieniony ani usunięty.

## 9. Zmienione pliki

- Pliki śledzone: **brak zmian**.
- Nowe nieśledzone: `docs/brb/faza-6-s-5a-fh1-natywna.md` (ten raport).
- Poza Git (`.brb-build`):
  - `kontrakty-182740e/oczekiwane-{FH1,FDMA,FH4}.sha256` (zatwierdzenie);
  - dossier, uruchamiacz i wyniki procedury;
  - logi i inwentarz dowodów w `natywne/wyniki/`.

## 10. Rozróżnienie dowodów i zakres twierdzeń

- **[N] natywne:** wszystkie wartości w §4–§6 (KVM, artefakt diagnostyczny `48f0f8d` + instrumentacja FH1).
- **[S] syntetyczne / wcześniejsze:** poprawność narzędzia decyzji i procedury v3.2 (testy 60/60, integracja 45/45, regresje 12/12, mutacje 5/5 w FAIL-PROC-R). Nie są dowodem zachowania jądra.
- **[W] wnioskowanie:**
  - interpretacja różnicy bitu `accessed` FS/GS;
  - zastosowanie CPUQuota;
  - brak operacji alokatora po porażce wyprowadzony z HLT, braku wyjścia i niezmienności rekordu.
- **Artefakt diagnostyczny:** artefakt zawiera instrumentację (wstrzyknięcie w etapie 7 i rekord dowodowy). Wynik dotyczy ścieżki obsługi błędu VMM w kodzie produkcyjnym `48f0f8d`, wykonanej w tym artefakcie, a nie obrazu produkcyjnego bez instrumentacji.
- **Zakres:** potwierdzono obsłużenie jednej, wstrzykniętej niezgodności walidacji HHDM po aktywacji nowego CR3, czyli przywrócenie CR3, brak publikacji i fail-stop `cli; hlt` w Ring 0. Nie potwierdzono:
  - obsługi wyjątków sprzętowych podczas dostępu do pamięci;
  - niezgodności w innych etapach;
  - zachowania na innym sprzęcie lub hypervisorze;
  - ścieżek F-DMA i F-H4.

## 11. Ograniczenia i blokady

1. Autoryzacja `fail-FH1-1` jest zużyta. Każde kolejne wykonanie natywne wymaga osobnej autoryzacji.
2. F-DMA (`fail-FDMA-1`) i F-H4 (`fail-FH4-1`): inwentarze są zatwierdzone, ale brak autoryzacji wykonania.
3. Przyjęte ograniczenia, bez zmian:
   - `assert` w adapterze (`sesja_awaryjna_6s5a.py:141`);
   - nieczytelne zaufane wejścia CLI narzędzia decyzji kończą się kodem 1, co w procedurze daje wynik NIEKOMPLETNE-PROCEDURA;
   - brak skrótów plików uprzęży w historycznym wyniku integracji.
4. CPUQuota nie jest zapisane w rekordzie uruchamiacza (§4).
5. Brak niezależnego odczytu liczby wolnych ramek PMM w chwili obserwacji (§5.4).
6. Faza 6-S.5a i ZT-12 pozostają otwarte. 6-S.5b nie jest rozpoczęta.

CLAIM IS NOT PROOF. RAW DECISION SUCCESS IS NOT COMPLETE PROCEDURE SUCCESS. SYNTHETIC PASS IS NOT NATIVE PASS.
