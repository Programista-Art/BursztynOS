# Faza 6-S.5a — natywna sesja KVM-3 V6 po korekcie AUD-R (`kvm-3-v6`)

Data: 2026-12-11. Gałąź `feature/bootloader`. Dowody:
- `.brb-build/6s5a-kvm3-v6-native-r/` (preflight, analizy);
- `.brb-build/6s5a-kvm3/sesja-v6/kvm-3-v6/` (sesja i akceptacja);
- `.brb-build/6s5a-kvm3/obciazenia/kvm-3-v6*`.

> ONE AUTHORIZED SESSION IS NOT AUTHORIZATION TO RETRY · DECODED IS NOT VALIDATED · CAPTURE COMPLETE IS NOT AUDIT PASS ·
> SYNTHETIC PASS IS NOT NATIVE PASS

**Wynik: obowiązkowe narzędzie `akceptacja_kvm3v6.py` wydało werdykt `AKCEPTACJA-NATYWNA` (kod 0) w zakresie tej
sesji.**
- Pozostałe kontrolowane wymagania V6 (SHM F1/F2, IST, W10, 4 + k, zajętość magazynu, klasy wyników zwolnień, IRQ-OFF,
  wydajność) są spełnione albo udokumentowane w §8–§11.
- Wykonano dokładnie jedną sesję QEMU; autoryzacja jest zużyta (znacznik `ZUZYTA`).
- Raport BLOCKED (`faza-6-s-5a-akceptacja-natywna-kvm3-v6.md`) jest zachowany bez zmian.
- Fazy 6-S.5a i ZT-12 nie zostały zamknięte. Wymagana jest akceptacja właściciela.

## 1. Baza repozytorium i tożsamości

| Kontrola | Wynik |
|---|---|
| HEAD = origin/feature/bootloader | `8b3a87548644007306d536fbcdaf586c6e4db537` (commit narzędzi AUD-R), drzewo czyste |
| Źródło produkcyjne (osobno) | `48f0f8d114ad8d83c3ef358d864937f36e7d2111` |
| Zmiany `fbae5c0..8b3a875` | wyłącznie `narzedzia/brb/`, `testy/`, `docs/brb/` (13 plików AUD-R, w tym raport BLOCKED) |
| ELF diag `8a52bae5…`, stripped `cce162cc…`, ISO `6f75548c…`, EFI `6aaf8dd2…`, układ `8de00e68…`, manifest instrumentacji `d4b29a7a…`, ELF produkcyjny `ceb878b3…` | **7/7 OK** przed sesją, po sesji i po audytach |
| Kanoniczna tożsamość układu | `59b9bae9…21ad` OK |
| Manifest narzędzi z HEAD | **20 plików**, w tym `akceptacja_kvm3v6.py`; plik `07cd1599…2062` == manifest zweryfikowany w AUD-R (drzewo robocze) |
| Narzędzia i testy == stan kampanii `mutanty-2` | SHA-256 zgodne (wyniki AUD-R odnoszą się do zacommitowanego kodu) |

Historyczny manifest 19 plików (`ed350678…`) i `kontrakt-1` (`972ca2a4…`) są zachowane bez zmian.

Wyniki weryfikacji D1–D3 z AUD-R, potwierdzone tożsamością plików:
- integracja syntetyczna 31/31;
- testy ukierunkowane 126/126;
- 9 historycznych zestawów regresji PASS;
- mutacje: 56 wykrytych behawioralnie, 2 udokumentowane jako równoważne (D3-2, D3-11).

Kampanii historycznych nie powtarzano.

## 2. Kontrakt wykonania `kontrakt-2`

Skrypt `po-commicie-kontrakt-2.sh` przejrzano przed wykonaniem:
- `set -euo pipefail` oraz jawna bramka `nie()` po każdej kontroli;
- odmowa, jeśli katalog `kontrakt-2` istnieje;
- kontrole wstępne: HEAD == origin, gałąź, czyste drzewo, `fbae5c0` jako przodek, zakres zmian, niezmieniona nakładka R6,
  artefakty, kanoniczny układ, manifest;
- kontrole końcowe: kontrakt == polityka natywna, manifest kontraktu == narzędzia HEAD, rozdzielone commity, próba na
  sucho.

Każde niepowodzenie przerywa skrypt przed zapisem tożsamości. Skrypt wykonano pod uruchamiaczem (768M/1G/swap 0, kod 0).

| Pozycja | Wartość |
|---|---|
| `kontrakt-kvm-3-v6.json` | `6059624e7b711f5040d25f50a4c0a3b1105655493091eff0be70027012223a0b` |
| `manifest-narzedzi.json` | `07cd159940e34ed52abdb7f9ca7d381939bc0a91f795002152ed1a4479fd2062` (20 plików) |
| `proba-na-sucho-v6.json` | `a48f0318…` — **kod 10**, tożsamość `ZGODNA`, narzędzia `ZGODNE z manifestem kontraktu`, QEMU nieuruchomione |
| `commit` / `narzedzia_commit` | `48f0f8d…` / `8b3a875…` (rozdzielone) |
| Punkty / plan | 12, PEŁNY ×11 + TYLKO_STAN (== `POLITYKA_NATYWNA_V6`) |

Inwentarz: `.brb-build/6s5a-kvm3-v6-aud-r/tozsamosci-kontrakt-2.txt`.

## 3. Preflight wykonawczy (fail-closed)

`preflight-i-sesja.sh` (SHA-256 `01e30343…`) ma tryby `sprawdz` i `uruchom`. Każda bramka kończy skrypt przed QEMU.
Przebieg `sprawdz` jest zapisany w `preflight-1.txt`; tryb `uruchom` powtórzył bramki bezpośrednio przed startem.

| Bramka | Wynik |
|---|---|
| repozytorium `8b3a875` == origin, czyste | PASS |
| 7 artefaktów + kanoniczny układ | PASS |
| kontrakt-2 (SHA), manifest (SHA), `weryfikuj` procedury, polityka natywna, próba 10/ZGODNA/ZGODNE | PASS |
| granica obrazu (`granica_obrazu_kvm3v4.py`: werdykt PASS, brak problemów, kod 0) | PASS |
| pula PT: `static_assert(MAKS_PT_OKNA_OBRAZU == 8)`, przegląd PT: maks 8, `kernel_end` 0xDB7000 | PASS |
| symbole R6 obecne (`diag6s5ar6_uzbroj`, `…_obraz_inicjuj`, deskryptor, obraz, okno audytu); brak R4/R5 | PASS |
| ISO: jądro (z ISO) == stripped, `BOOTX64.EFI` z `efi.img` == `brb-x64.efi`; CD i OVMF_CODE tylko do odczytu | PASS |
| profil QEMU: `-accel kvm` (jedyny), brak TCG, `-m 2G`, `-smp 1`, `-vga std`, jeden `-serial` (bez COM2) | PASS |
| strażnik + blokada wyłączności, `/dev/kvm` RW, VMX, brak innego QEMU, brak aktywnych `brb-obc-*`, load1 0,16 | PASS |
| `.brb-build/6s5a-kvm3/sesja-v6` nie istniał | PASS |
| MemAvailable tuż przed startem | **4811 MiB** (≥ 4096) |

## 4. Wykonanie, zasoby, strażnik

Uruchamiacz: `--qemu`, MemoryHigh 2816M, MemoryMax 3G, MemorySwapMax 256M, CPUQuota 300%, limit 400 s. Budżet sesji
adaptera: 300 s. Polecenie identyczne z §14 V6-R, z `kontrakt-2` AUD-R.

| Pozycja | Wartość |
|---|---|
| Start QEMU (zużycie autoryzacji) | 2026-12-11 21:52:37; koniec 21:54:53; **134,1 s**; kod **0** (przechwycenie kompletne) |
| Ponowienia | **brak** |
| `query-kvm` | enabled = true, present = true; CPU: MAXPHYADDR 39, 1 GiB strony, zweryfikowane |
| Scope `brb-obc-kvm-3-v6.scope` | szczyt 408 MiB, swap 0, maks. 3 procesy |
| Host | min. MemAvailable 4489 MiB, PSI some10 maks. 0,54, rodzic full10 maks. 0,32 |
| Strażnik `brb-straznik-kvm-3-v6.service` | 140 linii, `wynik: OK`, scope zniknęła po 135,1 s |

Dowody:
- `com1.log` (`3df03b20…a998`, 7053 linie), `qemu.log`;
- `polecenie.json` (`7bc9bcbd…`), `sesja-33488147.json` (`b219f018…`), `audyty-odroczone.json` (`d9ad9096…`);
- `kopia-narzedzi/`, pliki `kvm-3-v6.*` uruchamiacza i strażnika.

Pliki `tmp-NN-*.bin` (120 B) to bufory czytnika QMP adaptera. Ten sam wzorzec występuje w V5; pliki zachowano.

## 5. Rozruch i inicjalizacja diagnostyczna

| Dowód (`com1.log`) | Wynik |
|---|---|
| BRB 4B/4C (tablice, kontrakt, MBI, EBS, W+X = 0) | OK |
| `[VMM] przestrzen jadra baza-cr3=0x7DB81000` | obecne |
| `[6S5A-R6] obraz fikstury: GOTOWY (128 stron, HHDM)` | obecne |
| `[6S5A-R4] magazyn zdarzen: GOTOWY` | obecne |
| `[6S5A-R6] magazyn zdarzen format 5: GOTOWY` | obecne |
| `ZATRZYMANIE DIAGNOSTYCZNE` | **nieobecne** |
| Testy | `[6S5A-KVM] TESTY ZAKONCZONE`, `[6S4-KVM] TESTY ZAKONCZONE` |
| Linie OK / FAIL | 136 OK; 0 linii FAIL. 14 trafień „FAIL” to `FAILSTOP` / `fail-stop` scenariuszy F1/F2 (§8) |

Dwa wpisy `[USER FAULT] … s6s4c.bur` to zamierzony wyjątek roli C z 6-S.4, jak w KVM-2 i V5.

Natywnie wykonała się ścieżka sukcesu inicjalizacji. Ścieżki awaryjne (F-H1, F-H4, F-RA1, F-RB1, F-DMA) **nie były
uruchamiane** (NOT RUN, poza zakresem).

## 6. Punkty kontrolne i migawki

Wszystkie 12 punktów ma status **PRZECHWYCONY**, `nieobsluzone` jest puste, a katalogów `NIEKOMPLETNA-*` / `NIEUDANA-*`
nie ma.

| # | Punkt | SHA-256 `manifest.json` | korzenie | tablice |
|---|---|---|---|---|
| 00 | K0-baza | `ac3b331d80248bb0b10a887019ed5aba82c93143889f69f6cbae4d08639253f7` | 2 | 441 |
| 01 | K1-A-B-zywe | `de1bcfddffc3b42d819c956a53da57a5d3285e7d68ad92b065107d7cfa934d12` | 4 | 809 |
| 02 | K2-po-zakonczeniu-A | `48abaee8e61ac8a63ad5ba59e79ed61d6fb3c6d1f5568136d61e05ad5c0bfd5a` | 3 | 624 |
| 03 | K2b-po-zakonczeniu-B | `31fa462e09ab6736f0061395ff5ad820524be03851e68fa6e037a33b1118bc47` | 2 | 441 |
| 04 | K3-po-F1 | `506fd85b9a174001c87aeebf0d0e817fa59db7e9bde24708ed099875028f2a57` | 2 | 441 |
| 05 | K4-F2-stan-terminalny | `51f532730046899ea964f7b1556a8c46e3a4e16e3c8a6a3b715532209f03643f` | 4 | 807 |
| 06 | T1-po-klonach-odniesienia | `3e93afebe7b6ad597c9bb1bfbffe27ed9f16d51f3b69ccc4476ad55af7308547` | 3 | 625 |
| 07 | T2-po-aktywacji-k0 | `07daf9b63e6c9df3b4ac71f44c8f0afa609ed7fa0c885851bea5985310161797` | 3 | 629 |
| 08 | T3-po-aktywacji-k1 | `c9c752e9d4facfd2d72d6ccbd92b4958a0f91ca6a23d4e139c9a00af08523b6c` | 3 | 633 |
| 09 | T4-po-aktywacji-k2 | `4a5fa8391aedbfde4c59cd6f4c0b5f5f9b8269760bbfc5ede178a592e96aee43` | 3 | 637 |
| 10 | K5-po-aktywacjach-regionow | `9d86989fa0c7775265b037c4966c88e73dc609dab60a65cef5bf8578b45f54be` | 3 | 637 |
| 11 | K6-koniec | `69ac2b9285c369f0f0ef56ffd861a8e9203958b82a8094dd2240b451abe0d2f6` | 3 | 640 |

## 7. Obowiązkowy łańcuch akceptacji (`akceptacja_kvm3v6.py`)

Polecenie dokładnie jak w §12 raportu AUD-R, pod uruchamiaczem 768M/1G/swap 0 (limit 7200 s):
- czas 36,6 s;
- szczyt scope 97 MiB, swap 0;
- min. MemAvailable 4841 MiB;
- audyty z `--budzet-mib 640`, sekwencyjnie.

Kontrole wstępne `wykonaj` przeszły: kontrakt == polityka, narzędzia == manifest kontraktu, artefakty == kontrakt, nowy
katalog `akceptacja/`.

| Pozycja | Wynik |
|---|---|
| Inwentarz | **35/35** poleceń w kolejności z kontraktu, wszystkie `WYKONANE`. Rzeczywiste kody procesu: 0 ×34 i 4 ×1 (WYJAŚNIONE-STANOWO), zgodne z werdyktami JSON |
| `rejestr.json` | `1fda099e…bdd1e`: sesja `kvm-3-v6`, kontrakt `6059624e…`, polityka `kvm3-v6-pozytywna-natywna`, nonce, SHA-256 wszystkich 35 wyników |
| `decyzja.json` | `13831eb8…494c`: **`AKCEPTACJA-NATYWNA`**, `przechwycenie: KOMPLETNE`, braki [], naruszenia [] |
| Liczniki (uzyskane / wymagane) | audyt PASS 12/12 · IST PASS 12/12 · stan ZWALIDOWANE 12/12 · atrybucje 11/11 · śledzone 10/10 · stanowe 1/1 |
| Niezależne `decyduj` (tylko odczyt, ponownie) | kod 0, `AKCEPTACJA-NATYWNA` (`decyduj-ponownie.json`) |

Akceptacji nie zastąpiono decyzją ręczną. Zestawienia w §7.1–§11 (`zestawienie.py` → `zestawienie.json`) tylko
odczytują wyniki tego łańcucha.

### 7.1 Audyt migawek (12/12 PASS, natywny)

W każdym punkcie:
- `werdykt_akceptacji` PASS, tożsamość zgodna z `kontrakt-2`, `braki == []`, **0 naruszeń**;
- maks. licznik ramki == liczba korzeni, 0 tablic wielu korzeni, 0 rozbieżnych wpisów jądra;
- czas 1,5–2,5 s na punkt.

Zakres kontroli audytora jest bez zmian względem V5 (§7.1 raportu V5): HHDM, uprawnienia efektywne, W^X, własność PMM,
aliasy, zapieczętowane ramki kodu, cykl życia SHM.

### 7.2 IST (12/12 PASS, 14/14 kontroli w każdym punkcie)

- Konfiguracja sprzętowa jak w V5: TR 0x28, TSS 64-bit, IST1..3 w regionie 0xFFFF940000200000, IDT 8/2/18 → IST1/2/3,
  24 strony stosu NX bez stron strażnika.
- COM1: `[IST] … opublikowane=1`, `straznik_*_obecny=0`.
- Zweryfikowano **konfigurację, nie wejście wyjątku**: #DF, NMI ani #MC nie były wyzwalane (NOT RUN).

### 7.3 Walidacja stanu V6 i rozłączność 208 ramek (12/12 ZWALIDOWANE)

Profil `pozytywny-v6` w każdym punkcie:
- `pmm_zainicjalizowany = 1` i `direct_map_aktywny = 1`; dodatkowo `g_stosy_zainicjalizowane = 1`;
- tożsamość migawki zgodna z `kontrakt-2`;
- `walidacja.braki = []`, `naruszenia = []`.

Rozłączność `ZWERYFIKOWANA` w **każdym** z 12 punktów, ze stałymi adresami fizycznymi:
- obraz `[0xCC6E000, 0xCCEE000)`, 128 stron;
- magazyn `[0xCCEE000, 0xCD3E000)`, 80 stron;
- przedziały przylegające i rozłączne;
- **208 różnych ramek** z translacji tablic migawki: VA = HHDM + pa, nadzorca, RW, NX, ramki przydzielone w PMM.

Defekt D1 (nakładanie obrazu i magazynu) nie występuje natywnie, a jego brak jest teraz dowiedziony w każdym punkcie.

### 7.4 Atrybucja 11 par i zajętość magazynu (format 5, pojemność 8192)

| Para | Werdykt | Historia | Epoka | Numery | Zapisane | Odrzucone | Wykorzystanie | Nowe tablice / usunięte |
|---|---|---|---|---|---|---|---|---|
| K0→K1 | WYJASNIONE | KOMPLETNA | 1 | 1–2094 | 2094 | 0 | 25,6 % | 368 / 0 |
| K1→K2 | WYJASNIONE | KOMPLETNA | 2 | 2095–2825 | 731 | 0 | 8,9 % | 0 / 185 |
| K2→K2b | WYJASNIONE | KOMPLETNA | 3 | 2826–3554 | 729 | 0 | 8,9 % | 0 / 183 |
| K2b→K3 | WYJASNIONE | KOMPLETNA | 4 | 3555–5924 | 2370 | 0 | 28,9 % | 0 / 0 |
| K3→K4 | WYJASNIONE | KOMPLETNA | 5 | 5925–6836 | 912 | 0 | 11,1 % | 366 / 0 |
| K4→T1 | WYJASNIONE | KOMPLETNA | 6 | 6837–10200 | 3364 | 0 | **41,1 %** (maks.) | 0 / 182 |
| T1→T2 | WYJASNIONE | KOMPLETNA | 7 | 10201–10706 | 506 | 0 | 6,2 % | 4 / 0 |
| T2→T3 | WYJASNIONE | KOMPLETNA | 8 | 10707–11716 | 1010 | 0 | 12,3 % | 4 / 0 |
| T3→T4 | WYJASNIONE | KOMPLETNA | 9 | 11717–13849 | 2133 | 0 | 26,0 % | 4 / 0 |
| T4→K5 | WYJASNIONE | KOMPLETNA | 10 | 13850–15705 | 1856 | 0 | 22,7 % | 0 / 0 |
| K5→K6 | **WYJASNIONE-STANOWO** | CELOWO_NIEZBIERANA | 11 | — | 0 | 0 | 0 % (nieobserwowane: 2 188 865) | 3 / 0 (stanowo) |

Obserwacje:
- Sekwencja globalna jest ciągła (1…15 705), epoki 1…11 kolejne, `odrzucone_lacznie` = 0, braki 0.
- Magazyn zweryfikowano w obu migawkach każdej pary.
- Przedział K5→K6 zawiera wyłącznie własności stanowe z migawek, bez twierdzeń o pochodzeniu zdarzeń; jego dowód stanu
  jest kompletny.
- Zajętość V6 jest mierzona, a nie dopasowywana do V5. Jest podobna (maks. 41,1 % wobec 41,3 % w V5, łącznie 15 705
  wobec 15 331); różnice wynikają z innego jądra diagnostycznego.

## 8. SHM F1 / F2 (fail-stop)

**F1** (1 mapowanie, 2 błędy wycofania):
- `[SHM] nierozstrzygniete wycofanie shm_map: zakonczenie procesu (fail-stop, bez powrotu do Ring 3)`;
- fail-stop w procesie F (CR3 = zarejestrowana przestrzeń F 0xCD4E000);
- sprzątanie odroczone zakończone (slot PUSTY), brak liści T;
- T zwolniony (3 ramki) bez naruszeń, rekord wycofania usunięty, stan nigdy wykonywalny.

**F2** (błędy wycofania 0xFFFFFFFF):
- fail-stop w procesie F;
- stan terminalny `KONCZACY` z wyczerpanymi próbami;
- liść strony 1 zachowany, ramki T niezwolnione (obiekt z referencją);
- przestrzeń zachowana i zarejestrowana, rekordy `wyc=1` utrzymane (K4: 2 rekordy pid 2);
- brak zwolnień i naruszeń.

Wszystkie kontrole `OK`, audyty K3–K6 PASS.

## 9. W10 i model 4 + k

**W10** (`w10_offline.py`: kopia skryptu V5, zmienione tylko ścieżki):
- 78 ramek puli rozruchu w każdym z 12 punktów;
- wolne w PMM 0/78, dostępne 0/78, aktywne tablice 0/78;
- CR3 rozruchu 0x7D0CF000 nie jest aktywną tablicą.

**4 + k:**
- Sonda jądra mierzy `przydzielone_netto` = **4 / 5 / 6** dla k = 0 / 1 / 2.
- `analiza_4k.py` (kopia V5) rozkłada przydziały z surowych rekordów, przy historii KOMPLETNA:

| Para (k) | przydziały tablic | żądania zwolnienia tablic | trwałe | przejściowe |
|---|---|---|---|---|
| T1→T2 (0) | 4 | 0 | **4** `rozbij_strone_2m` (0xD001000–0xD004000) | 0 |
| T2→T3 (1) | 182 | 178 | **4** `rozbij_strone_2m` (0xD201000–0xD204000) | 178 = 177 `sklonuj_hierarchie` + **1** `rozbij_strone_2m` |
| T3→T4 (2) | 362 | 358 | **4** `rozbij_strone_2m` (0xD401000–0xD404000) | 358 = 356 `sklonuj_hierarchie` + **2** `rozbij_strone_2m` |

Wyjaśnienie V5 potwierdza się natywnie w V6:
- 4 trwałe tablice to 1 podział HHDM + 3 podziały tożsamości, po jednym na każdą przestrzeń zarejestrowaną w rejestrze
  VMM;
- składnik +k to dokładnie k przejściowych podziałów w klonach odniesienia, zwolnionych w tym samym przedziale;
- „4” zależy od liczby zarejestrowanych przestrzeni (tu 3), więc nie jest stałą architektury;
- klony mają 1 tablicę mniej niż w V5 (177 / 356 wobec 178 / 358). Jest to pomiar V6, nie wymuszony do V5;
- `pmm-przydzial-nieudany`: 5 / 6 / 6, źródło `VmmZaalokujRamkeKodu` (obsłużone próby sondy).

**Ograniczenie kopii skryptu V5:** pole `pmm_wyniki_zwolnienia` liczy kod rodzaju 8, a w formacie 5 wynik zwolnienia
ma rodzaj 10 (`RODZAJE_V5`). Wartość 0 w `analiza-4k.json` jest więc artefaktem skryptu. Wiążące potwierdzenia
pochodzą z atrybucji (§10): 178/178 i 358/358.

## 10. Klasy wyników zwolnień (format 5)

| Para | Żądania (pojedyncze) | Potwierdzone | ZWOLNIONA | zachowane / anomalie / nierozstrzygnięte | ciągłe | tablice VMM bez pary PMM |
|---|---|---|---|---|---|---|
| K0→K1 | 272 | 272 | 272 | 0 / 0 / 0 | 0 | 0 |
| K1→K2 | 273 | 273 | 273 | 0 / 0 / 0 | 0 | 0 |
| K2→K2b | 273 | 273 | 273 | 0 / 0 / 0 | 0 | 0 |
| K2b→K3 | 546 | 546 | 546 | 0 / 0 / 0 | 0 | 0 |
| K3→K4 | 0 | 0 | — | 0 / 0 / 0 | 0 | 0 |
| K4→T1 | 799 | 799 | 799 | 0 / 0 / 0 | 0 | 0 |
| T1→T2 | 0 | 0 | — | 0 / 0 / 0 | 0 | 0 |
| T2→T3 | 178 | 178 | 178 | 0 / 0 / 0 | 0 | 0 |
| T3→T4 | 358 | 358 | 358 | 0 / 0 / 0 | 0 | 0 |
| T4→K5 | 928 | 928 | 928 | 0 / 0 / 0 | 0 | 0 |
| K5→K6 | — (TYLKO_STAN) | — | — | — | — | — |

Łącznie 3627 żądań, wszystkie potwierdzone wynikiem ZWOLNIONA. Brak klas zachowane, anomalia i nierozstrzygnięte.
Żądanie zwolnienia jest odróżniane od potwierdzonego wyniku.

## 11. Wydajność i IRQ-OFF (diagnostyczne, nie produkcyjne)

Kalibracja: 480 053 920 cykli / 200,022 ms ⇒ **2,400 GHz**. Jądro diagnostyczne V6 (format 5, obraz fikstury), 1 vCPU
KVM; żaden pomiar nie obejmuje punktu kontrolnego. Kolumna V5 jest orientacyjna (inne jądro diagnostyczne).

| Operacja (n / rozgrzewka) | min | P50 | P95 | P99 | max | P50 V5 |
|---|---|---|---|---|---|---|
| klon przestrzeni (1000/32) | 2,526 ms | 2,575 ms | 2,593 ms | 2,700 ms | 5,074 ms | 2,584 ms |
| zniszczenie (1000/32) | 2,807 ms | 2,859 ms | 2,875 ms | 3,025 ms | 6,065 ms | 2,828 ms |
| `VmmMapujNowaStroneJadra` | 0,440 µs | 0,451 µs | 0,456 µs | 0,457 µs | 0,542 µs | 0,567 µs |
| `VmmOdmapujStroneJadra` | 0,189 µs | 0,192 µs | 0,193 µs | 0,194 µs | 5,004 µs | 0,192 µs |
| `VmmZapieczetujRamkeKodu` | 1,847 µs | 1,862 µs | 1,868 µs | 1,913 µs | 42,53 µs | 1,705 µs |
| `VmmZwolnijRamkeKodu` | 1,387 µs | 1,403 µs | 1,468 µs | 1,472 µs | 4,151 µs | 1,347 µs |
| uruchomienie procesu (1000/16) | 2,881 ms | 2,996 ms | 5,489 ms | 9,070 ms | 11,17 ms | 3,006 ms |
| zakończenie + sprzątanie (kwantyzacja 10 ms) | 12,56 ms | 20,05 ms | 23,81 ms | 23,93 ms | 24,07 ms | 20,05 ms |
| `shm_map` Ring 3 | — | 0,379 µs | 0,386 µs | 0,394 µs | 0,410 µs | 0,389 µs |
| `shm_unmap` Ring 3 | — | 0,274 µs | 0,277 µs | 0,282 µs | 0,289 µs | 0,276 µs |

Stres klon/zniszczenie 1000×:
- błędy 0, `d_tablice_netto` +0, `d_wolne` +0 (brak wycieku na cykl);
- mapowanie, pieczętowanie, proces, SHM: 0 błędów.

IRQ-OFF:

| Scenariusz | Timer | VmmClone | maks. przerwa timera | interwały ≥ 12 ms | inne IRQ |
|---|---|---|---|---|---|
| scenariusze SHM | 4,77 ms | 2,61 ms | 5,77 ms | **0/1312** | 0 |
| klon + proces + bezczynność | 3,04 ms | 2,72 ms | 5,51 ms | **0/594** | 0 |

Różnice względem V5 mieszczą się w kilku procentach, z wyjątkiem:
- `VmmMapujNowaStroneJadra` P50 −20 %;
- pieczętowanie P50 +9 % oraz pojedyncze maksimum 42,5 µs.

Pomiary dotyczą jądra diagnostycznego. Narzut rejestracji zdarzeń nie jest wyodrębniony (brak przebiegu bez magazynu,
UNKNOWN).

## 12. Zestawienie ustaleń

| Pozycja | Klasyfikacja |
|---|---|
| Werdykt obowiązkowego łańcucha | **AKCEPTACJA-NATYWNA** (35/35, liczniki kompletne, kod == JSON, ponowne `decyduj` zgodne) |
| D1: rozłączność obraz/magazyn | natywnie **ZWERYFIKOWANA** w 12/12 punktach, 208 ramek |
| D2: PMM i HHDM w punktach pozytywnych | natywnie **1/1** w 12/12 punktach |
| D3: łańcuch obowiązkowy | wykonany przez adapter i narzędzie; bez decyzji ręcznej |
| IST | konfiguracja PASS 12/12; wejście wyjątku NOT RUN |
| SHM F1/F2 | PASS (fail-stop i stan terminalny zgodnie z projektem) |
| W10 | PASS 12/12 |
| 4 + k | potwierdzony z surowych rekordów; „4” = 1 + liczba zarejestrowanych przestrzeni |
| Wyniki zwolnień | 3627/3627 ZWOLNIONA; 0 anomalii / nierozstrzygniętych |
| Zajętość magazynu | maks. 41,1 %, 0 odrzuconych |
| Ścieżki awaryjne, GPU, Multiboot2, instalator, sesje produkcyjne | **NOT RUN** (poza zakresem) |
| DMA po zwolnieniu, GPU modeset / reset (VGA std) | niewalidowane natywnie |

## 13. Inwentarz zmian

Nie zmieniano repozytorium: drzewo jest czyste na `8b3a875`. Nie modyfikowano źródeł produkcyjnych, artefaktów,
nakładki, limitów ani narzędzi. Nie było commitów, pushu ani gałęzi.

Nowe pliki (poza kontrolą wersji):
- `docs/brb/faza-6-s-5a-akceptacja-natywna-kvm3-v6-r.md` (ten raport, niecommitowany);
- `.brb-build/6s5a-kvm3-v6-aud-r/kontrakt-2/` i `tozsamosci-kontrakt-2.txt`;
- `.brb-build/6s5a-kvm3-v6-native-r/`:
  - `baza.txt`, `kontrakt-2.wynik.txt`, `preflight-i-sesja.sh`, `preflight-1.txt`, `sesja.txt`;
  - `akceptacja.txt`, `decyduj-ponownie.json`, `zestawienie.py` / `.json`;
  - `analiza_4k.py` / `analiza-4k.json` / `.log`, `w10_offline.py` / `w10-offline.json` / `.log`;
  - `obciazenia/`, `ZUZYTA`;
- `.brb-build/6s5a-kvm3/sesja-v6/kvm-3-v6/`: COM1, QMP i migawki 12×, `akceptacja/` (35 wyników + rejestr + decyzja),
  kopia narzędzi;
- `.brb-build/6s5a-kvm3/obciazenia/kvm-3-v6*` i `kvm-3-v6-akceptacja*`.

Dowody V1–V6, NATIVE (BLOCKED), V6-R i AUD-R są zachowane bez zmian.

**Prośba do właściciela:** akceptacja wyniku natywnego w zakresie tej sesji. Jedyna autoryzowana sesja została zużyta.
Kolejna wymagałaby osobnej autoryzacji. Zamknięcie 6-S.5a i ZT-12 pozostaje decyzją właściciela.

---

## 14. Finalizacja offline po akceptacji właściciela (2026-12-11, bez QEMU)

> NATIVE V6 ACCEPTANCE IS PRESERVED · RECORDED RELEASE SUCCESS IS NOT INDEPENDENT PROOF OF EVERY BITMAP TRANSITION ·
> STATE-ONLY EVIDENCE IS NOT EVENT PROVENANCE

Właściciel zaakceptował sesję i werdykt `AKCEPTACJA-NATYWNA` w udokumentowanym zakresie. Ta sekcja **dopisuje** analizy
offline.
- §1–§13 pozostają bez zmian, a werdykt §7 jest zachowany.
- QEMU, KVM ani TCG nie były uruchamiane.
- Nie modyfikowano narzędzi obowiązkowych, wyników akceptacji, migawek, logów, kontraktów, artefaktów, źródeł ani
  nakładki.
- `rejestr.json` (`1fda099e…`) i `decyzja.json` (`13831eb8…`) mają te same SHA-256 co w §7.
- Nowe dowody leżą w osobnym podkatalogu `.brb-build/6s5a-kvm3-v6-native-r/finalizacja/`. Skrypty uruchomiono
  sekwencyjnie pod uruchamiaczem 768M/1G/swap 0 (szczyt 8 MiB, MemAvailable ≥ 4931 MiB).

### 14.1 Poprawiona analiza 4 + k i wyników zwolnień (format 5)

Oryginalny skrypt `analiza_4k.py` (`0d3a73d2…`) i jego wynik `analiza-4k.json` (`d09be101…`) **zachowano bez zmian**.
Błąd opisany w §9: liczył rodzaj 8 jako wynik zwolnienia.

Poprawiona kopia `finalizacja/analiza_4k_f5.py` (`1eadcb0d…`) daje wynik `finalizacja/analiza-4k-f5.json` (`913d62e9…`).
- **Format 5:** rodzaj **10** to wynik pojedynczy, rodzaj **11** to wynik ciągły; `poziom` = kod `WynikZwolnieniaRamki`
  (0 = ZWOLNIONA).
- **Formaty 3 i 4:** rodzaje 8 i 9, `poziom` 1 = zwolniona.
- Rodzaje pochodzą z `RODZAJE_V5` / `RODZAJE_V3` narzędzia atrybucji. Format 1 nie ma jawnych wyników i jest jawnie
  odrzucany.
- Analiza obejmuje wszystkie 10 przedziałów śledzonych oraz, osobno, przedział stanowy.

**Zgodność z atrybucją (wiążącą):** w każdym z 10 przedziałów liczba żądań, liczba potwierdzonych zwolnień i rozkład
kodów są **identyczne** z `atrybucja-*.json`.
- Łącznie **3627 żądań = 3627 wyników ZWOLNIONA**.
- Brak innych kodów i brak wyników ciągłych (0 żądań ciągłych).

**Model 4 + k (potwierdzony poprawioną analizą):**

| Para (k) | tablice | trwałe (`rozbij_strone_2m`) | trwałe wolne w PO | przejściowe | przejściowe z wynikiem ZWOLNIONA | przejściowe wolne w PO |
|---|---|---|---|---|---|---|
| T1→T2 (0) | 4 | 4 (0xD001000–0xD004000) | 0 | 0 | — | — |
| T2→T3 (1) | 182 | 4 (0xD201000–0xD204000) | 0 | 178 (177 `sklonuj_hierarchie` + 1 `rozbij_strone_2m`) | **178/178** | 178/178 |
| T3→T4 (2) | 362 | 4 (0xD401000–0xD404000) | 0 | 358 (356 `sklonuj_hierarchie` + 2 `rozbij_strone_2m`) | **358/358** | 358/358 |

Każdy przydział tablicy (rodzaj 3) jest poprzedzony przydziałem PMM (rodzaj 1) tej samej ramki: 4/4, 182/182, 362/362.
- **Tablice trwałe:** 4 na aktywację, zajęte w migawce PO; nie mają żądania zwolnienia.
- **Tablice przejściowe:** należą do klonów odniesienia. Każda ma żądanie i potwierdzony wynik ZWOLNIONA, a w migawce PO
  jest wolna.

### 14.2 Weryfikacja bitmapy PMM: trzy klasy dowodu

| Klasa | Co dowodzi | Zakres w tej sesji |
|---|---|---|
| (1) **zapisane wyniki zwolnień** | kod zwrócony przez PMM i zapisany w magazynie (rekord 10, para 2+10 zweryfikowana przez atrybucję) | **3627**, wyłącznie w 10 przedziałach śledzonych |
| (2) **niezależnie zweryfikowane stany bitmapy** | bity `pmm-wolne` / `pmm-dostepne` odczytane z pamięci gościa **tylko w 12 punktach kontrolnych** | 12 migawek; brak stanów pośrednich |
| (3) **niezależnie przypisywalne przejścia bitmapy** | przejście netto zajęta (PRZED) → wolna (PO), którego **ostatnim** zdarzeniem na ramce w przedziale jest potwierdzony wynik zwolnienia | **1745** ramek / wyników |

Rozkład 3627 zapisanych wyników:

| Kategoria | Wyniki | Status dowodu |
|---|---|---|
| ostatnie zwolnienie ramki zajętej w PRZED i wolnej w PO (K1→K2 273, K2→K2b 273, K4→T1 271, T4→K5 928) | **1745** | przejście netto niezależnie potwierdzone bitmapą |
| ramka przydzielona i zwolniona w tym samym przedziale (K2b→K3 546, T2→T3 178, T3→T4 358) | 1082 | zgodny tylko stan końcowy (wolna w PO); przejścia pośrednie **tylko zapisane** |
| zwolnienia pośrednie ramek zwalnianych wielokrotnie (K4→T1: 799 wyników na 271 ramkach) | 528 | **tylko zapisane** |
| ramka zwolniona i ponownie przydzielona w przedziale (K0→K1) | 272 | przejście zwolnienia **niewidoczne** w bitmapie (zajęta w PRZED i w PO); tylko zapisane |

Spójność:
- Symulacja stanu dotkniętych ramek od bitmapy PRZED dla przydziałów PMM (1, 5) i potwierdzonych zwolnień (10, 11) daje
  stan końcowy **zgodny z bitmapą PO dla każdej dotkniętej ramki** (0 niezgodności).
- **0 anomalii**: brak przydziału ramki już zajętej i brak zwolnienia ramki już wolnej.
- **0 przejść netto zajęta → wolna bez wyniku zwolnienia.**

**Wniosek:**
- Wszystkie 3627 wyników to **zapisane** sukcesy, spójne ze stanami bitmapy w punktach kontrolnych.
- Niezależnie przypisane zostało **1745** przejść netto.
- Pozostałe **1882** przejścia pośrednie **nie** są niezależnie zweryfikowane: bitmapa jest odczytywana tylko w punktach
  kontrolnych.
- Wcześniejsze sformułowanie z §10 („3627/3627 ZWOLNIONA”) oznacza wyniki zapisane, a nie 3627 niezależnie
  zweryfikowanych przejść bitmapy.

### 14.3 Przedział stanowy K5→K6

- Wszystkie 3627 wyników należą do **10 przedziałów w pełni śledzonych** (K0…K5).
- K5→K6 pozostaje **TYLKO_STAN** (CELOWO_NIEZBIERANA): brak zdarzeń, wyników zwolnień i pochodzenia.
- Jedyny dowód to różnica bitmap netto między migawkami: 3 ramki wolna → zajęta, 0 zajęta → wolna.
- Werdykt WYJAŚNIONE-STANOWO dotyczy wyłącznie zgodności stanu (tablice, magazyn, rozłączność, walidacja stanu K5/K6).
- **2 188 865 nieobserwowanych zdarzeń nie jest przypisanych**, ani w pełni, ani częściowo.

### 14.4 W11: uzupełnienie luki dokumentacyjnej

**Źródło wymagań.** W11 nie występuje w kontrakcie wykonania (kontrakt definiuje punkty i plan śledzenia, nie
scenariusze). Pochodzi z host-owej fikstury SHM w `faza-6-s-5a-shm-transakcyjne-wycofanie-mapowan.md`:
- §9: „W11 [NIESPÓJNA] — liść z nieoczekiwaną ramką; błąd terminalny; PID i generacja nieużyte ponownie; zmierzona
  retencja”;
- §7, niezmiennik 7: trwały Blad → `BladTerminalny`, slot procesu nigdy nie wraca do puli, rekord, obiekt i generacja
  zostają, ramki nie wracają do PMM;
- §14: „W11 mierzy to na hoście; zachowanie natywne nieznane”.

Fikstura: `testy/test_6s4_cykl_shm_host.cpp` (W11 + W20 + W21). BOOT-SAFE (§9.4) i BOOT-SAFE-R (§9) wymagały
zachowania „cyklu SHM i retencji W11” w regresjach diagnostycznych. Raport §1–§13 tego punktu nie rozliczał.

Dowody: `finalizacja/w11_retencja.py` (`45a25823…`) → `finalizacja/w11-retencja.json` (`f588b972…`), na podstawie
migawek K3…K6 i linii PUNKT w COM1.

| Wymaganie W11 | Dowód natywny V6 | Status |
|---|---|---|
| liść z **nieoczekiwaną (niezgodną) ramką** jako przyczyna | brak wstrzyknięcia niezgodnej ramki; natywny F2 wywołuje stan terminalny trwałym Blad wycofania (0xFFFFFFFF), nie niezgodnością | **NOT RUN** (wyłącznie host) |
| błąd terminalny (`BladTerminalny` / KONCZACY, próby wyczerpane) | F2: `OK F2-stan-terminalny-KONCZACY-proby-wyczerpane`; pid 2 `KONCZACY` gen 16 w K4, T1…T4, K5, K6 | **PASS** (dla przyczyny F2) |
| slot PID nieużyty ponownie | slot 2 pozostaje `KONCZACY`, gen 16, we wszystkich 7 punktach po F2, mimo ~1000 kolejnych uruchomień procesów (§11) | **PASS na poziomie punktów kontrolnych** (stany pośrednie niezaobserwowane) |
| generacja nieużyta ponownie | żaden inny proces w liniach PUNKT nie ma gen 16; nowy proces pid 3 dostał gen 17; `OK sloty-ponownie-uzyte-generacja-rosnie` | **PASS na poziomie punktów** (pełna historia generacji niezapisana) |
| rekord i obiekt zachowane, ramki nie wracają do PMM | 2 rekordy `wyc=1` (0xCE51000, 0xCE52000) w K4…K6; ramki T 0xCE51000–0xCE53000 **zajęte w PMM** w K4…K6; przestrzeń F 0xCD4E000 nadal tablicą (zarejestrowana) | **PASS** |
| zmierzona retencja (host: 9 ramek, 1 rekord, 3 bloki `kmalloc`) | natywnie: 3 ramki T + przestrzeń F zachowane, 2 rekordy wycofania; bilans ramek prywatnych i `kmalloc` nie jest mierzony natywnie | **PARTIAL** |

**W11 łącznie: PARTIAL.**
- Natywnie potwierdzono retencję terminalną dla przyczyny F2.
- Wariant z niezgodną ramką jest NOT RUN natywnie. Host PASS; stan jest nieosiągalny przy A1–A4.
- Ramka `pa_m` (0xCE4E000) należy do obiektu procesu O (pid 3), nie do F, i jest zwalniana po zakończeniu O. Nie jest
  częścią retencji.

### 14.5 Przegląd planów (bez implementacji i wykonania)

Przejrzane plany: `.brb-build/6s5a-kvm3-v6-resume/plany/plan-sciezek-awaryjnych.md` (5 sesji) i
`plan-scenariusza-virtio-gpu.md` (G0–G5 + wstrzykiwanie błędów).

**Granice bezpieczeństwa niepokryte natywnie po V6** (V6 natywnie wykonał wyłącznie ścieżki sukcesu oraz F1/F2):

| Priorytet | Sesja | Niepokryta granica | Dlaczego obowiązkowa / opcjonalna |
|---|---|---|---|
| 1 | **F-H1** | porażka `InicjalizujVMM` po zapisie CR3: przywrócenie CR3, brak publikacji HHDM, brak #PF | **obowiązkowa**: jedyna granica, której nie da się wiernie odtworzyć na hoście (realny przełącznik CR3, TLB, kolejność publikacji) |
| 2 | **F-DMA** | odmowa zwolnienia i nieudane wyciszenie urządzenia: ramki zaparkowane, brak zwolnienia do PMM | **obowiązkowa**: DMA po zwolnieniu nie jest wykrywalne audytem pamięci (§12 V6: „DMA po zwolnieniu niewalidowane natywnie”); realne urządzenie QEMU |
| 3 | **F-H4** | odmowa sanityzacji: kod 6 `ZATRZYMANA_BEZ_SANITYZACJI`, klasa `zachowane` | **obowiązkowa**: V6 natywnie zaobserwował wyłącznie kod 0. Pierwszy natywny dowód, że klasa „zachowane” nie jest liczona jako zwolnienie (format 5, para 2+10) |
| 4 | F-RA1 | terminalne zatrzymanie przestrzeni procesu przy zniszczeniu | zalecana: logika jak SHM-terminalny (F2 natywnie PASS), mocne pokrycie hosta (1971 OK) |
| 5 | F-RB1 | HHDM niedostępny przed publikacją | opcjonalna: V6 potwierdza publikację w każdym punkcie, host R-B1 773 PASS; ścieżka nieosiągalna w produkcji bez błędu kolejności |
| — | W11 niezgodna ramka | wariant terminalny z niezgodnością | opcjonalna: host PASS; stan nieosiągalny przy A1–A4; przyczyna terminalna natywnie pokryta przez F2 |
| — | GPU G3 + G5 | zwolnienie backingu dopiero po fence w controlq; zwolnienie po potwierdzonym resecie | **obowiązkowa, jeśli VirtIO-GPU jest obsługiwanym sterownikiem wydania** (granica własności DMA); inaczej opcjonalna |
| — | GPU G0–G2, G4 i wstrzykiwanie błędów GPU | init, kursor, modeset, rollback; timeout fence, odmowa PMM | **opcjonalne testy zgodności sprzętowej**; wstrzykiwanie błędów GPU wymaga osobnej decyzji |

**Minimalny zestaw zalecany do zamknięcia 6-S.5a** (każda sesja wymaga osobnej autoryzacji, osobnego artefaktu z jednym
punktem wstrzyknięcia, kontraktu, preflightu i łańcucha akceptacji z polityką właściwą dla sesji awaryjnej):
1. **F-H1, F-DMA, F-H4** (natywnie).
2. **Polityka akceptacji ścieżek awaryjnych**: osobna polityka, bo obecna `POLITYKA_NATYWNA_V6` jest pozytywna i według
   AUD-R §14 odrzuca kontrakty innego kształtu. To praca hostowa, bez nowego jądra V7, bo artefakty z wstrzyknięciem
   są osobne.
3. Decyzja właściciela o statusie VirtIO-GPU. Jeśli GPU jest wspierane: G3 + G5.

F-RA1, F-RB1, W11 (niezgodna ramka) i pozostałe kroki GPU można świadomie zaliczyć jako ryzyko pokryte hostem.

**ZT-12:** pozostałe pozycje z `faza-6-s-4-cykl-zycia-shm.md` §14 to **decyzje projektowe, nie braki dowodów**:
- PMM nie zna właściciela ani liczby mapowań (opcja D, licznik mapowań, 6-S.5b);
- K15 sprawdza tylko aliasy HHDM i VA = PA;
- loader ignoruje wynik zniszczenia;
- stan terminalny celowo wycieka zasoby.

Żadna dodatkowa sesja natywna ich nie zamknie. Zamknięcie ZT-12 wymaga decyzji właściciela: przeniesienie pozostałych
pozycji do 6-S.5b z jawnym ryzykiem albo ich implementacja. Niczego nie zamykam automatycznie.

### 14.6 Ograniczenia finalizacji

- Przejścia bitmapy pośrednie (1882) są tylko zapisane. Niezależna weryfikacja wymagałaby odczytów bitmapy przy każdym
  zdarzeniu, czyli zmiany instrumentacji (V7), której nie wykonano.
- Brak PID i generacji poza punktami kontrolnymi. Retencja `kmalloc` nie jest mierzona natywnie.
- Wszystkie wnioski dotyczą jądra **diagnostycznego** V6 (1 vCPU, KVM, VGA std). Brak SMP i IOMMU.

### 14.7 Inwentarz zmian finalizacji

| Plik | Stan |
|---|---|
| `docs/brb/faza-6-s-5a-akceptacja-natywna-kvm3-v6-r.md` | dopisana §14; §1–§13 bez zmian (plik nadal niecommitowany) |
| `.brb-build/6s5a-kvm3-v6-native-r/finalizacja/analiza_4k_f5.py`, `analiza-4k-f5.json`, `analiza-4k-f5.wynik.txt` | nowe |
| `.brb-build/6s5a-kvm3-v6-native-r/finalizacja/w11_retencja.py`, `w11-retencja.json`, `w11-retencja.wynik.txt` | nowe |
| `.brb-build/6s5a-kvm3-v6-native-r/finalizacja/tozsamosci-finalizacji.sha256`, `obciazenia/` | nowe |

Bez zmian: repozytorium (`8b3a875`, drzewo śledzone czyste), narzędzia obowiązkowe, wyniki akceptacji, migawki, COM1,
kontrakty, oryginalne `analiza_4k.py` / `analiza-4k.json`, artefakty, nakładka R6, plany. Brak commitów i pushu.
Fazy 6-S.5a i ZT-12 pozostają otwarte.
