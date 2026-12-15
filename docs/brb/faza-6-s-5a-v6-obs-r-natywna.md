# Faza 6-S.5a-V6-OBS-R — jedna autoryzowana sesja natywna `kvm-3-v6-obs-r-1` i obowiązkowa akceptacja offline

Data: 2026-12-15. Gałąź `feature/bootloader`.

**Decyzja końcowa akceptacji natywnej: AKCEPTACJA-NATYWNA** (polityka `kvm3-v6-pozytywna-natywna-obs-r`).
Ostateczną akceptację wyniku podejmuje właściciel.

| element | wartość |
|---|---|
| uruchomienia QEMU | **1** (KVM, bez ponowień; TCG 0) |
| znacznik `ZUZYTA` | utworzony **raz**, przed startem; niezmieniany |
| kod sesji | 0, `PRZECHWYCENIE-KOMPLETNE` |
| kod akceptacji offline | 0 |
| kontekst obserwacji | **12/12** niezależnie zweryfikowanych, wszystkie **ścieżką B** |

**Rodzaje dowodów (rozróżnienie)**

| rodzaj | zakres |
|---|---|
| **Pomiar natywny bieżący** | sesja `kvm-3-v6-obs-r-1` (2026-12-15) |
| **Pomiar historyczny** | sesja `kvm-3-v6` (2026-12-11). Pozostaje bez zmian: werdykt historyczny AKCEPTACJA-NATYWNA, polityka `kvm3-v6-pozytywna-natywna`. **Brak dowodów stosu w 12 historycznych punktach pozostaje brakiem.** Nowa sesja nie naprawia go wstecz. |
| **Dowód syntetyczny** | testy i integracja V6-OBS-R (53/53, 143/143, 31/31, mutanty 21/22) |
| **Wnioskowanie** | oznaczone w tekście jako „wniosek” |

**INDEPENDENT TRANSLATION IS NOT A SECOND MEMORY MEASUREMENT.** Bajty stosu zmierzono raz, przez adapter (QMP), w chwili zatrzymania. Akceptacja niezależnie weryfikuje translację strony stosu, uprawnienia, wiązanie z obserwacją oraz łańcuch adresów powrotu. Nie wykonuje drugiego pomiaru pamięci.

---

## 1. Tożsamości

### Repozytorium

| element | wartość |
|---|---|
| HEAD == `origin/feature/bootloader` (po `git fetch`) | `2bb78f21c7bc5ebbfb6959f08a31a177baa36824` |
| rodzic | `59db9eaa27eb225cb0e5ced95073b68974587edf` |
| źródło produkcyjne | `48f0f8d114ad8d83c3ef358d864937f36e7d2111` |
| drzewo robocze | czyste przed i po sesji |
| `git diff 48f0f8d HEAD -- jadro sterowniki Makefile` | pusty |

### Wykonanie

| element | SHA-256 |
|---|---|
| inwentarz wykonania (59 wpisów, 59/59 zgodnych przed, w trakcie i po) | `4a8b47ebf624cdc3dbbe83ed547e586aa266fc064f99244d24fc147813415278` |
| `preflight-i-sesja.sh` | `e1242e392e2f74e4d8b3e91659178aae1e8a0b1676a32f529371c392eae6101e` |
| `brama_zatwierdzenia.py` | `3a4ac073ce07e8d6903b8509a2c298c97961441faa75d5dd5dc74c474c1cda38` |
| kontrakt sesji | `32090705b127f57d08ae8988f19624d95a058d591d542893883fdcc366a1d271` |
| kontrakt próby | `0dde87e64d70b194c6657e5a0cfb0b1adde6d58d02b3044115fd1053a263e8a8` |
| manifest narzędzi: plik / kanoniczny (23 wpisy) | `e3d7e9fb326f5b5caf8aedf2cf6e4bc5f59e65b5271d7bb58d80cc78a38734d6` / `5f3dc4d6d854ff6c7c0f0db53776eaa6dd69650470eb9ce24d097a87564c3e68` |
| inwentarz testowanego stanu (70 wpisów, 0 błędów) | `1ec29235ec2ef2e36d65bb9e516af88f466689da68b8ec96b6a0667550d903d5` |

**Narzędzia i polityka:**
- adapter `kvm3-4`, `sesja_kvm3_6s5a.py` `9deb1908…`;
- weryfikator `v6-obs-r-1`, `kontekst_v6_6s5a.py` `48b0aa18…`;
- łańcuch `kvm3v6-obs-r-1`, `akceptacja_kvm3v6.py` `2577d726…`;
- polityka `kvm3-v6-pozytywna-natywna-obs-r`.

Inwentarz obejmuje także binaria hosta i OVMF (python3.14, objdump/nm 2.46, qemu-system-x86_64 10.2.1, OVMF CODE/VARS, xorriso, mtools). Wszystkie były zgodne.

### Niezmienne artefakty diagnostyczne (bez przebudowy; zgodne)

| artefakt | SHA-256 |
|---|---|
| ELF | `8a52bae566167b674ad9f032563c7d914b808e1930359bae8f15cafb4dfe1e15` |
| jądro stripped | `cce162ccb6728a9b38dce390221adba04456fd37bb5f7c95c883d160c1e611e6` |
| ISO (`iso_po`: NIEZMIENIONE) | `6f75548c308a71e0aa26b6f3f442571f489aadfd33cb9662498f969b6bd46e52` |
| BRB EFI | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` |
| plik układu / układ kanoniczny | `8de00e68b7312bba052775809ed07ec9e1bdcdd9fddb5b5f999db0d0c7d92233` / `59b9bae9558019fc76a91e9f909c161d0724dd3bf8f110b31c07e73ebe0e21ad` |
| instrumentacja (10/10) | `d4b29a7a32c12d7c7e2950953e417589aa6c27a203aece229e420703348f0004` |

## 2. Autoryzacja właściciela

Plik `.brb-build/6s5a-kvm3-v6-obs-r/procedura/ZATWIERDZENIE-WLASCICIELA.txt`:
- utworzył go właściciel 2026-12-15 o 02:31:15;
- ma 145 B i SHA-256 `c875a435232006f6b770823565b0789775c8cb9c80b8e123e4946433c8b427fb`;
- zawiera dokładnie trzy wiersze:

```
ZATWIERDZAM INWENTARZ 4a8b47ebf624cdc3dbbe83ed547e586aa266fc064f99244d24fc147813415278
SESJA kvm-3-v6-obs-r-1
AUTORYZUJE JEDNA SESJE NATYWNA KVM
```

Weryfikacja:
- `brama_zatwierdzenia.py` w trybie pełnym zwróciła kod 0 i `ZATWIERDZONE`: przed sesją, jako pierwszą bramkę `uruchom` i `akceptuj`, oraz po sesji.
- Plik nie był tworzony, zmieniany ani zastępowany przez narzędzia lub agenta.

## 3. Preflight (`preflight-i-sesja.sh sprawdz`, kod 0)

```
PASS: inwentarz wykonania zgodny (59 wpisów, zatwierdzenie ZATWIERDZONE)
PASS: repozytorium 2bb78f2 == origin, czyste, zrodla == 48f0f8d
PASS: przestrzen nazw .brb-build/6s5a-kvm3-v6-obs-r (brak sesja/, obciazenia/, ZUZYTA, dowiazan)
PASS: kontrakt 32090705, polityka obs-r (12 pkt, 10+1 przedzialow, 35 polecen), narzedzia 23 == manifest, proba 10/ZGODNA
PASS: 7 artefaktow, instrumentacja, uklad, granica obrazu PASS, pula PT 8
PASS: symbole R6, okno 0x1c0700, ISO: jadro == stripped, EFI == brb-x64.efi,
      profil KVM: -machine pc,hpet=on -cpu max -accel kvm -m 2G -smp 1 -nodefaults -no-user-config -vga std …
PASS: strażnik + blokada, KVM, brak QEMU i obciazen (load1 0.38), dysk 376845 MiB, MemAvailable 4909 MiB
PREFLIGHT PASS
```

Przed sesją wykonano też osobną weryfikację strumieniową (`v6obsr-nat-hist-przed`): inwentarz testowanego stanu, historyczne V6, 4 inwentarze F, artefakty i instrumentacja — wszystkie z 0 błędów.

## 4. Sesja natywna (`preflight-i-sesja.sh uruchom`, jedno wywołanie)

- Bramki 0–7 przeszły ponownie (MemAvailable 4882 MiB).
- **Tuż przed startem:** MemAvailable 4882 MiB ≥ 4096. Atomowo utworzono `ZUZYTA` (`4240793f…`, treść: start 2026-12-15T02:33:38+01:00, kontrakt 32090705, inwentarz 4a8b47eb…, „bez ponowien”).
- **Jedno** wywołanie `uruchom_obciazenie.py --qemu`, w którym adapter uruchomił jeden proces QEMU (`polecenie.json` `92ff0fbc…`).
- Profil: KVM jako jedyny akcelerator, 2 GiB, 1 vCPU, `-vga std`, jeden port szeregowy, OVMF CODE i ISO tylko do odczytu, prywatna kopia VARS.
- Limity: MemoryHigh 2816M, MemoryMax 3G, MemorySwapMax 256M, CPUQuota 300%, limit 400 s, zewnętrzny `timeout 420`.

**Wynik:**
- `OBCIAZENIE kvm-3-v6-obs-r-1: ZAKONCZONE (kod 0)`; koniec 02:35:53, kod 0.
- QEMU: czas 133,2 s, VmHWM 355 208 KiB.
- Status sesji `PRZECHWYCENIE-KOMPLETNE`; przechwycenie `KOMPLETNE`. Status przechwycenia nie jest akceptacją.
- COM1 kończy się linią `[DIAG APP] First frame submitted` (`com1.log` `bd1854dd…`).
- `qemu.log` jest pusty (`e3b0c442…`).

**Liczba uruchomień QEMU: 1.** Utworzenia znacznika `ZUZYTA`: 1. Ponowień: 0. Po sesji nie działa żaden proces QEMU.

## 5. Dwanaście punktów obserwacji: kontekst natywny

Kolejność jest dokładnie kontraktowa, a wszystkie rekordy mają status `PRZECHWYCONY`.

**Spójność:** IF=0, CPL=0, CR3 = baza.

**Rejestry wspólne wszystkich punktów** (z surowego `info registers` każdego punktu):
- RIP = 0x11bd69, CR3 = 0x7db81000;
- RBP = 0xee6b2800;
- R12 = R14 = 0x11bdd0 (adres `czas_monotoniczny_ns`);
- RAX rośnie monotonicznie między punktami (0xa8de4d69 … 0x28c8f5e63).

**Niezależna ocena akceptacji (`kontekst_v6_6s5a.ocen_punkt` w `decyduj`).** Nie jest to wartość z adaptera. Wynik: **ścieżka B we wszystkich 12 punktach** (`wynik: true`).

**Łańcuch:**
- `pc` 0x11bd69 leży w `hpet_odczytaj_tick` [0x11bd30, 0x11bdc2);
- RA **0x11bddc**: `call *%rax` @0x11bdda w `czas_monotoniczny_ns` [0x11bdd0, 0x11beca); CFA 0xa55658;
- RA **0x1c0725**: `call *%r12` @0x1c0722 w `diag6s5a_okno_audytu` [0x1c0700, 0x1c0732); CFA 0xa55660;
- 2 krawędzie.

**Kontrole na każdej krawędzi:**
- K1: funkcja i CFI w `ra-1` są takie same jak w `ra` (`zgodne_z_ra: true`);
- K2: granica instrukcji wywołania kończy się dokładnie na RA; forma wywołania jest zgodna z dekodowaniem AW.

**Adresy powrotu:** w tej sesji zaobserwowano tylko RA okna 0x1c0725 (drugie wywołanie). RA 0x1c0714 i 0x11bedc nie wystąpiły. To dowód faktyczny, a nie wymaganie.

**Strona stosu we wszystkich punktach:**
- VA 0xa55000 → PA **0x7da64000**: walker z tablic migawki tego samego punktu, równy wartości adaptera;
- P=1, **W=1, U=0 (tylko nadzorca)**, NX=1;
- PTE L1 `0x800000007da64063`;
- łańcuch PML4 `0x7db80023` → PDPT `0x7db7c023` → PD `0x7db5a023` → PT.

| nr | punkt | RSP | ścieżka | stos 512 B: SHA-256 (plik == rekord == decyzja) |
|---|---|---|---|---|
| 00 | K0-baza | 0xa55650 | B | `02c2452ad7bb185fc87de67dacbc5295b579b956f48f6b4cb5c70daf0682dbe2` |
| 01 | K1-A-B-zywe | 0xa55650 | B | `5959c8678fc388693bed7e486e8a84f175b9023e899f4643965a3dd39937021d` |
| 02 | K2-po-zakonczeniu-A | 0xa55650 | B | `e8c3f8f3875cd6d1584e9f5e551a87e308bdefa2a81baf7c4b73e7b865c54952` |
| 03 | K2b-po-zakonczeniu-B | 0xa55650 | B | `5dae029056c5932f88148893fb9e1b44e5ee40aabcf58ea849d3c8d4e3eabcb2` |
| 04 | K3-po-F1 | 0xa55480 | B | `f409203eabdb9f56d756ba074e3370c9844bf1e601c4e52b87b3b40b1ba57035` |
| 05 | K4-F2-stan-terminalny | 0xa55480 | B | `96584cf84a85450b671a9e0af268fda7e68496d12b1e58eba6165e14e809a6d8` |
| 06 | T1-po-klonach-odniesienia | 0xa55650 | B | `4ab86c5549cfeb2a45449efa90e0f8b6703aeefe228234c90d3e3b4a744a2484` |
| 07 | T2-po-aktywacji-k0 | 0xa55650 | B | `e880f0b5f4f3322573a9998963ce024c3b527dd8b4582c6876b4cc4606bfde08` |
| 08 | T3-po-aktywacji-k1 | 0xa55650 | B | `ebe987b3fa9e3248eac8dea701d5e9f79d92a52c2da1902a4113f958696abce8` |
| 09 | T4-po-aktywacji-k2 | 0xa55650 | B | `4a80d963ed89b219153cb632903d697df99af40d3758af206fbac173184bf6ab` |
| 10 | K5-po-aktywacjach-regionow | 0xa55650 | B | `6cde1f05a1d528ea724399a2b46403326d4c7d4f0340574895e17bb66a1947e8` |
| 11 | K6-koniec | 0xa55650 | B | `e496863e454a061520151e9f9a4e554d8c101f1c56e447073171519f32097d0e` |

Każdy rekord stosu wiąże sesję `kvm-3-v6-obs-r-1`, punkt, numer, skrót rejestrów i CR3. Każdy plik ma dokładnie 512 B. Migawka punktu to `migawka-NN-<punkt>` tej samej obserwacji.

**Wnioski (interpretacja, nie dodatkowy pomiar):**
- Wszystkie zatrzymania trafiły w odczyt licznika HPET wywołany z okna audytu przez `czas_monotoniczny_ns`, w pętli oczekiwania okna. Jest to zgodne z hipotezą historyczną, ale tę hipotezę potwierdza dopiero ta sesja, nie dane historyczne.
- W K3 i K4 RSP jest niższy (0xa55480): zatrzymanie nastąpiło głębiej na tym samym stosie, a ścieżka jest identyczna.

## 6. Akceptacja offline (`preflight-i-sesja.sh akceptuj`, kod 0)

Bramki przeszły (zatwierdzenie, repozytorium, przestrzeń nazw w trybie `akceptuj`, artefakty, profil, MemAvailable 5171 MiB).

Polecenie, wykonane jako obciążenie `kvm-3-v6-obs-r-1-akceptacja` (768M / 1G / swap 0):
```
akceptacja_kvm3v6.py wykonaj --katalog .brb-build/6s5a-kvm3-v6-obs-r/sesja/kvm-3-v6-obs-r-1 --kontrakt …/kontrakt-kvm-3-v6-obs-r-1.json …
```
Czas rejestru: 36,4 s.

**Rejestr** `akceptacja/rejestr.json` (`8f6c64fcd42daa97ae3ec9c5b243996e02adc45b53a999ac99264b1d3c449538`):
- polityka obs-r, kontrakt 32090705, manifest 5f3dc4d6;
- błędy artefaktów: brak;
- **35/35 poleceń WYKONANE**.

| polecenia | kody wyjścia |
|---|---|
| `audyt-00` … `audyt-11` (12 audytów tablic stron, tryb natywny) | 0 × 12 |
| `stan-00` … `stan-11` (12 walidacji stanu, profil `pozytywny-v6`) | 0 × 12 |
| `atrybucja-00-01` … `atrybucja-09-10` (10 przedziałów śledzonych) | 0 × 10 |
| `atrybucja-10-11` (przedział stanowy K5→K6) | 4 |

Kod 4 to kontraktowy kod narzędzia atrybucji dla przedziału stanowego. Ten sam kod dała sesja historyczna. Wynik `WYJASNIONE-STANOWO`, historia `CELOWO_NIEZBIERANA` (tryb `TYLKO_STAN`), dowód stanu obecny (magazyn PA 0xd031000, 80 stron), `braki: []`. Klasyfikacji nie podniesiono.

**Decyzja** `akceptacja/decyzja.json` (`f5f29966b643b82ea1c7edcb87b8dad832fcb484f3e49f9ebede50437f2f45e4`):

| licznik | wynik | wymagane |
|---|---|---|
| `audyt_pass` | 12 | 12 |
| `ist_pass` | 12 | 12 |
| `stan_zwalidowany` | 12 | 12 |
| `atrybucje` | 11 | 11 |
| `przedzialy_sledzone` | 10 | 10 |
| `przedzialy_stanowe` | 1 | 1 |
| `kontekst_obserwacji` | **12** | **12** |

`przechwycenie: KOMPLETNE`, `braki: []`, `naruszenia: []`.

**`werdykt: AKCEPTACJA-NATYWNA`.**

Zawartość merytoryczna audytów (tablice stron, PMM, HHDM, W^X, IST, własność, retencja, rejestrator, epoki, atrybucja) jest oceniana wyłącznie przez niezmienione warunki polityki. Komplet wyników wymaganych przez politykę jest obecny i zgodny.

## 7. Zasoby i strażnik

| obciążenie | wynik | szczyt obciążenia | min. MemAvailable | swap | alarmy / OOM |
|---|---|---|---|---|---|
| `kvm-3-v6-obs-r-1` (QEMU) | OK, 135,1 s | 444 MiB | 4573 MiB | 0 | 0 / 0 |
| `kvm-3-v6-obs-r-1-akceptacja` | OK | 80 MiB | 5044 MiB | 0 | 0 / 0 |
| `v6obsr-nat-hist-przed`, `v6obsr-nat-po-sesji` (weryfikacje) | OK | ≤ 52 MiB | ≥ 4900 MiB | 0 | 0 / 0 |

- PSI hosta i rodzica: 0,0.
- Strażnik zakończył obie sesje wynikiem `OK`, bez interwencji. Blokada wyłączności QEMU była aktywna.
- Nie wyłączano systemd-oomd, nie zmieniano swap, nie czyszczono page cache i nie kończono cudzych procesów.

## 8. Inwentarz dowodów i integralność

**Inwentarz dowodów sesji** `.brb-build/6s5a-v6-obs-r/natywna/dowody-kvm-3-v6-obs-r-1.sha256`:
- SHA-256 `fabaa0500bf1578a22fee44f7535582980439a065d55733a88fe18042d51d40f`;
- **507 wpisów**, zweryfikowanych strumieniowo, 0 błędów;
- obejmuje całą przestrzeń nazw `.brb-build/6s5a-kvm3-v6-obs-r/`:
  - sesję: 12 rekordów punktów, 12 plików stosu, 12 migawek, `com1.log`, `polecenie.json`, `sesja-26524285.json` (`40b7d2a1…`), `kopia-narzedzi/` (23 pliki), `akceptacja/` (rejestr, decyzja, 35 wyników);
  - rekordy obciążeń i strażnika (sesja i akceptacja);
  - zatwierdzenie właściciela, `ZUZYTA`, procedurę i inwentarz.

**Logi procedury** (`.brb-build/6s5a-v6-obs-r/natywna/`):

| plik | SHA-256 |
|---|---|
| `preflight-sprawdz.txt` | `ce37d64e…` |
| `uruchom.txt` | `6ab44a6b…` |
| `akceptuj.txt` | `04c89278…` |
| `punkty-tabela.txt` | `4c87f1cb…` |

**Integralność po sesji** (`v6obsr-nat-po-sesji`, strumieniowo):

| inwentarz | SHA-256 | wpisy | błędy |
|---|---|---|---|
| historyczne V6 | `91c78e9a2e15cfb9525794821b4a3f2aa0978c5ba73f9838a409544738c77588` | 19957 | 0 |
| FH1 | `3d33f1f7ad9edab5fe1529e87674efb2947d36a919018e692314e1efd30fc664` | 40 | 0 |
| FDMA-1 | `80e9f2d1a1653ae069d4797a82509842a68c4a20e79bcc2a1430316e3b569fec` | 53 | 0 |
| FDMA-2 | `5fc3ab016cf2f5774f0315cf478ffe44f6ac3787bdf8ef962466f666019630b7` | 103 | 0 |
| FH4 | `aa7c5dd550c4ad083f81fab18c4ded9662cfe58e14cc9a5154753ead63deb092` | 110 | 0 |
| testowany stan | `1ec29235…` | 70 | 0 |
| artefakty / instrumentacja | `52da9f93…` / `d4b29a7a…` | 7 / 10 | 0 |
| inwentarz wykonania (bramka, z zatwierdzeniem) | `4a8b47eb…` | 59 | 0 |

**Sesja historyczna V6:**
- rejestr `1fda099e9671631a340c3a8276e3d2c90d42a1a37a28e4efbc661323c67bdd1e` i decyzja `13831eb83a63fdbcbcb0d39decfa4baa0ba31d051c1ccb2c52eb5fdf981c494c` są bez zmian;
- liczba plików historycznych V6: 19957.

Decyzji historycznych nie nadpisano, nie przeniesiono ani nie oceniono ponownie.

## 9. Zmienione pliki

| plik | zmiana |
|---|---|
| `docs/brb/faza-6-s-5a-v6-obs-r-natywna.md` | **nowy** (ten raport; nieśledzony, bez commitu) |

Poza repozytorium powstały wyłącznie nowe dowody w nieśledzonym `.brb-build`:
- `6s5a-kvm3-v6-obs-r/{ZUZYTA, sesja/, obciazenia/}`;
- `6s5a-v6-obs-r/natywna/`;
- rekordy `6s5a-v6-obs-r/obciazenia/v6obsr-nat-*`.

Narzędzia, źródła, nakładki, artefakty, inwentarz wykonania, zatwierdzenie i dowody historyczne pozostały bez zmian.

## 10. Ograniczenia i blokady

1. **Dowody historyczne pozostają historyczne.**
   - 12 punktów `kvm-3-v6` nadal nie ma dowodu stosu.
   - Ich kontekst pozostaje NIEWERYFIKOWALNY.
   - Werdykt historyczny jest bez zmian.
   - Nowa sesja jest odrębnym pomiarem; nie uzupełnia historii.
2. **Jeden pomiar bajtów stosu.** Translacja, uprawnienia i wiązanie są weryfikowane niezależnie, ale drugiego pomiaru pamięci nie ma.
3. **Ścieżka A nie wystąpiła.** Wszystkie punkty przeszły ścieżką B, więc ścieżka A jest pokryta wyłącznie syntetycznie.
4. **Pokrycie adresów powrotu.** Zaobserwowano tylko RA 0x1c0725 (drugie wywołanie w oknie). RA 0x1c0714 i ścieżka `czas_monotoniczny_us` (0x11bedc) nie wystąpiły natywnie.
5. **K2/K3 zależą od deasemblacji liniowej `objdump` 2.46** (binarium przypięte skrótem w inwentarzu).
6. **Zaakceptowane ograniczenia pozostają:**
   - X6 (21/22);
   - podwójne załadowanie modułu `sesja_kvm3_6s5a` przy zrzucie stosu;
   - niezgodność narzędzi awaryjnych z kontraktami `bc5cd2b`;
   - limit 12 pozycji wydruku CLI;
   - procedura i bramka spoza repozytorium (związane inwentarzem);
   - format kontraktu v2 bez pola polityki.
7. **W11 — bez zmian względem `faza-6-s-5a-akceptacja-natywna-kvm3-v6-r.md` §14.4: PARTIAL.**
   - Niezgodna ramka jako przyczyna: NOT RUN (tylko host).
   - Bilans ramek prywatnych i `kmalloc`: niemierzony natywnie.
   - Ta sesja nie dotyczy W11 i go nie zmienia.
8. **Kontekst a reszta oceny.** Przy pozytywnym wyniku tej sesji przestaje dotyczyć jej ograniczenie „kontekst obserwacji niezweryfikowany”. Pozostałe ograniczenia oceny V6 (pkt 3–7 i ograniczenia z raportów V6-R / V6-NATIVE-R) pozostają.
9. **Blokady:** brak.

## 11. Stan

**Czego nie robiono w tym etapie:**
- nie wykonano commitu, pushu ani scalenia;
- nie ponawiano QEMU;
- F-H1 / F-DMA / F-H4 nie były powtarzane;
- artefakty nie były przebudowywane;
- nie walidowano VirtIO-GPU ani Multiboot2 i nie implementowano 6-S.5b.

Zatwierdzenie właściciela i `ZUZYTA` pozostały nietknięte. Fazy 6-S.5a i ZT-12 **nie** są zamknięte.

Wymagana jest akceptacja końcowego wyniku przez właściciela.
