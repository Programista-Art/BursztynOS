# Migracja środowiska BRB na natywne Ubuntu — minimalny pakiet

Data: 2026-12-02/03. Źródło: VM Linux Mint (VirtualBox), repozytorium `~/Pulpit/Burstzyn/BursztynOS`, gałąź
`feature/bootloader` @ `d2f59f7` (zsynchronizowana z `origin`, 0 niewypchniętych commitów). Niczego nie usunięto, nie
utworzono archiwum ani kopii `.brb-build`. Bez commitów. Faza 7 nierozpoczęta.

Pliki manifestu (generator `narzedzia/brb/manifest_migracji.py`, tylko odczyt źródeł):
`.brb-build/migracja-2026-12-02/` — `manifest-wlaczone.tsv`, `manifest-wykluczone.tsv`, `lista-rsync.txt`,
`SHA256SUMS`, `podsumowanie.txt` (1,2 MB). Kolumny TSV: ścieżka, rozmiar pozorny, rozmiar zajęty, liczba dowiązań,
i-węzeł, SHA-256, kategoria, powód.

## 1. Rzeczywisty rozmiar `.brb-build`

| Miara | Wartość |
|---|---|
| Rozmiar pozorny (`du --apparent-size`) | **35 GB** — to jest „37 GB” z raportu |
| Rozmiar zajęty na dysku (`du`, twarde dowiązania liczone raz) | **1,8 GB** |
| Zajęty, gdy każde dowiązanie liczone osobno (`du -l`, tak liczy kopia bez `-H`) | 3,0 GB |
| Pliki | 3702 |

Skąd różnica:
- **Pliki rzadkie:** 16 obrazów dysków (`target.img` 4 GiB, `sentinel.img` 64 MiB) ma łącznie 34,9 GB pozornie i
  tylko 106 MB zajęte. Kopia bez `-S` (np. zwykłe `cp` na nośnik FAT/exFAT) zapisałaby pełne 35 GB.
- **Twarde dowiązania:** jedno jądro R1B ma 50 dowiązań w woluminach 4B/4C, jądro 4C-S2 ma 6, BOOTX64.EFI R2 ma 12.

## 2. Wynik: pakiet migracyjny

| | Pliki | Zajęte |
|---|---|---|
| **WŁĄCZONE** | **3079** (3079 unikalnych i-węzłów; brak plików rzadkich) | **612 433 920 B ≈ 584 MiB** |
| + manifest migracji | 5 | 1,2 MB |
| WYKLUCZONE | 625 | 1,39 GB zajęte / 36,2 GB pozornie |

Włączone według kategorii (zajęte):

| Kategoria | Pliki | MB | Zawartość / powód |
|---|---|---|---|
| DOWOD-NVS | 372 | 200,1 | zrzuty ACPI NVS przed/po (`qemu/*/zrzut-*.bin`, R2–6), `qemu-diag/*/nvs-*.bin`, `mbi.bin`, `analiza.txt`; fikstura GRUB UEFI 4A-R `grub-fixture/fixture-grub.iso` (dowód nadpisania NVS przez GRUB; `diag_grub_ovmf.py --iso` domyślnie) |
| JADRO-WEJSCIOWE | 14 | 104,5 | jądra używane przez Makefile i runnery: `r1b/produkcyjne` (R1B/R2/R4B, `mutanty_4b.py`), `4c-s/jadro` (R4CS), `jadro/` (BRB_JADRO), `4c-d/jadro-v2` (wabik w `fikstury6.sh`), `4c-s2/diag` (jądro diag `0186b6c6`, stres + `--audyt-elf`) |
| ARTEFAKT-ZAAKCEPTOWANY | 10 | 75,2 | ISO Fazy 6 `0079343185b4…`, kopie zaakceptowane Fazy 5 (`5/pliki`: ISO `5f9c7201…`, BRB `a80c5632…`, jądro), BRB Fazy 6 `b91f4044…` (`uefi/` + kopia r/o `6/pliki/`), `brb-x64.debug.efi` |
| DOWOD-ZRZUT | 489 | 70,4 | zrzuty ekranu PNG przebiegów akceptacji |
| FIKSTURA | 8 | 61,1 | fikstura GRUB BIOS 4C-S2, korpus T-ISO (`6/fikstury/*.iso`), jądra-fikstury negatywne R2 (`r2/pliki-jadra`, brak śledzonego generatora) |
| JADRO-ZAAKCEPTOWANE | 3 | 38,6 | `4c-s2/jadro-v1/`: okrojone `75668e08…`, ELF `eebf7dc9…`, niezależny zamrożony ELF `system_operacyjny.zamrozony-138f2e83.bin` |
| DOWOD-RAPORT | 2048 | 29,7 | logi, wyniki, JSON/TSV, skrypty przebiegów (`akceptacja6.sh`, `regresje6.sh`, `fikstury6.sh`, …), raporty mutantów, audyty tablic |
| WEJSCIE-BUDOWY | 2 | 14,8 | spoza `.brb-build`, ignorowane przez Git, potrzebne do bajtowo identycznej przebudowy ISO Fazy 6: `tapety.pak` (`ffa30925…`), `.installer-build/BOOTX64.EFI` (`30d596b7…`, GRUB standalone) |
| MANIFEST-SPRZATANIA | 34 | 9,4 | `audyt-miejsca-2026-12-01/` (manifesty i dzienniki wcześniejszego sprzątania) |
| ARTEFAKT-BRB | 70 | 8,0 | warianty testowe/diagnostyczne BRB `.efi` z poprzednich faz (sumy w raportach) |
| INNE | 29 | 0,6 | drobne pliki przebiegów |

Sumy kluczowe (pełne w `SHA256SUMS`):

```
0079343185b40c7eb6f963350df342f5916441f03faed20ac39eacc8f59c2270  .brb-build/6/BursztynOS-BRB-eksperymentalny.iso
b91f40441b3316c164596b6356d676fc5263d3940e1b1e8178fccb5960aeb62c  .brb-build/uefi/brb-x64.efi (= 6/pliki/brb-x64-b91f4044-6.efi)
5f9c72014edabcbc8c5d1697dbefaac3565572e545195a754458b34fe5d13021  .brb-build/5/pliki/BursztynOS-BRB-eksperymentalny-5f9c7201-5-zaakceptowany.iso
a80c5632e9c28cc79848b8edee67c504a387e622023213da6152996891f1e3ce  .brb-build/5/pliki/brb-x64-a80c5632-5-zaakceptowany.efi
75668e080b40f4a435529800273ad4aeeb4a2548f60ef552c792a5f06681afb9  .brb-build/4c-s2/jadro-v1/system_operacyjny.stripped
eebf7dc9e1f2b28a0c44969332808361be9123707992c00f13397519b652c756  .brb-build/4c-s2/jadro-v1/system_operacyjny.bin
138f2e838710500d6accf0a1b1d985055fbe50ff6e95f719415267672a0e36f5  .brb-build/4c-s2/jadro-v1/system_operacyjny.zamrozony-138f2e83.bin
ffa3092541786c066b4121354ad0f81d84f6e3da26268546b0e1b3bd64e432e1  tapety.pak
30d596b7fe3eebab917da381edff280744b14854d573b226ef421721b8b2a06e  .installer-build/BOOTX64.EFI
```

## 3. Wykluczone (z powodem; sumy plików > 1 MiB, jąder, ISO i `.efi` są w `manifest-wykluczone.tsv`)

| Kategoria | Pliki | Zajęte MB (pozornie) | Dlaczego można pominąć / jak odtworzyć |
|---|---|---|---|
| ISO-ODTWARZALNE | 5 | 260,7 | warianty z muzyką (prywatne nagrania, `MUZYKA_W_ISO=1` + builder), `6r/burv1/iso/burv1-diag.iso` (`burv1_6r.py` + builder), `6/luki/stres/diag-stres.iso` (builder + włączone jądro diag) |
| WOLUMIN-ODTWARZALNY | 204 | 234,4 (846) | woluminy FAT testów 4B/4C/R2/5 — dowiązania do jąder; `przygotuj_woluminy.py`, `make brb-uefi-wolumin`, skrypty faz |
| ZRZUT-OBRAZU | 18 | 234,8 | `qemu-diag/*/jadro-{przed,wejscie}.bin` (13 MB obrazu jądra każdy); wnioski w `analiza.txt` (włączone), odtwarzalne `diag_grub_ovmf.py` |
| JADRO-HISTORYCZNE | 13 | 141,9 | warianty jąder faz R1A/4C/4C-D/R1B-test, nieużywane przez bieżący Makefile/runnery; sumy w manifeście i w raportach faz (odtworzenie: commit fazy + flagi z raportu) |
| DYSK-JEDNORAZOWY | 16 | 111,2 (34 897) | jednorazowe dyski instalacji (target/sentinel); sumy sentinela w `wynik.json`/logach |
| ZRZUT-DUPLIKAT | 34 | 94,2 | PPM z odpowiednikiem PNG |
| DUPLIKAT | 58 | 86,2 | kopie `tapety.pak` (ta sama suma co włączony), `6r/burv1/bazowe.stripped` (= `75668e08`) |
| POSREDNIE | 180 | 84,9 | `staging/`, `iso-src/`, `iso-root/`, `obj/`, `mutanty-praca/`, `6/inwentarz/` |
| ISO-DUPLIKAT | 2 | 65,1 | `5/BursztynOS-BRB-eksperymentalny.iso` (identyczne z kopią w `5/pliki/`; ścieżkę odtworzyć §5), `6r/odtwarzalnosc/ponowna.iso` (= ISO Fazy 6) |
| KOPIA-FIRMWARE | 53 | 57,9 | `OVMF_VARS*.kopia.fd` z pojedynczych przebiegów (runner tworzy nową z `/usr/share/OVMF`) |
| TEST-SKOMPILOWANY | 14 | 34,9 | `host/` i `test-*-host` (make test-…) |
| ODTWARZALNE | 8 | 24,1 | `6r/burv1/*.elf/.bin/.bz`, jądro `jadro-burv1` (`burv1_6r.py`) |
| OBIEKT, TYMCZASOWE | 20 | 0,2 | `*.o`, `*.d`, `__pycache__` |

## 4. Kod źródłowy (Git)

- Wszystkie źródła Faz 5, 6 i 6-R są zatwierdzone i wypchnięte (`d2f59f7` = `origin/feature/bootloader`). Nowe
  pliki tej pracy: `narzedzia/brb/manifest_migracji.py` i ten dokument (**nieśledzone**, przenoszone rsync §5).
- **Uwaga:** `git stash list` zawiera `stash@{0}: WIP on main: f4a2d2d …` — `git clone` go **nie** przenosi.
  Do decyzji właściciela: `git stash show -p stash@{0} > stash0.patch` (eksport) albo przeniesienie całego `.git`
  (989 MB).
- Pliki ignorowane poza `.brb-build` niezwiązane z BRB (`.fuzz-corpus/`, `.bsf-test/`, `.bws-test/`, `*.o` w katalogu
  głównym, `.release-private/`, `dane/muzyka/` — prywatne nagrania) nie są w tym pakiecie. Obiekty `*.o` i
  `system_operacyjny.bin` w katalogu głównym odtwarza `make` (budowa jądra powtarzalna).

## 5. Przeniesienie

Na Ubuntu (natywnie; ten sam stos narzędzi co źródło, patrz §6):

```bash
sudo apt install git build-essential g++-13 binutils xorriso mtools grub-common grub-efi-amd64-bin \
     grub-pc-bin ovmf qemu-system-x86 python3 rsync
git clone git@github.com:Programista-Art/BursztynOS.git ~/BursztynOS
cd ~/BursztynOS && git checkout feature/bootloader && git rev-parse HEAD   # oczekiwane d2f59f7…
```

Na maszynie źródłowej (z katalogu repozytorium; `UBUNTU` = `uzytkownik@host`, ścieżka docelowa `~/BursztynOS`):

```bash
cd ~/Pulpit/Burstzyn/BursztynOS
M=.brb-build/migracja-2026-12-02
# 1) artefakty z listy (bez rekursji; -R z --files-from odtwarza strukture katalogow)
rsync -aHS --numeric-ids --files-from=$M/lista-rsync.txt --info=progress2 ./ UBUNTU:~/BursztynOS/
# 2) sam manifest + nowe nieśledzone pliki tej pracy
rsync -aHS $M UBUNTU:~/BursztynOS/.brb-build/
rsync -aR narzedzia/brb/manifest_migracji.py docs/brb/migracja-ubuntu.md UBUNTU:~/BursztynOS/
```

- `-a` = uprawnienia, czasy, tryb tylko do odczytu kopii zaakceptowanych; `-H` = twarde dowiązania; `-S` = pliki
  rzadkie (w pakiecie ich nie ma — zabezpieczenie); `--files-from` nie rekurencjonuje katalogów.
- Przez nośnik USB: zamiast `UBUNTU:~/BursztynOS/` podać punkt montowania na **ext4** (nie FAT/exFAT — tracą
  uprawnienia i dowiązania), np. `/media/$USER/dysk/BursztynOS/`, a na Ubuntu powtórzyć to samo `rsync -aHS` z nośnika.
- Próba bez kopiowania: dodać `--dry-run --stats` (oczekiwane ok. 3079 plików + 5 pliki manifestu, ≈ 585 MiB).

## 6. Weryfikacja na Ubuntu

```bash
cd ~/BursztynOS
M=.brb-build/migracja-2026-12-02
sha256sum -c --quiet $M/SHA256SUMS && echo "SUMY: PASS (3079 plikow)"
ls -l .brb-build/5/pliki .brb-build/6/pliki          # kopie zaakceptowane nadal tylko do odczytu (r-x/r--)
# ścieżka kanoniczna ISO Fazy 5 (wykluczony duplikat; Makefile BRB5_ISO):
cp --preserve=all .brb-build/5/pliki/BursztynOS-BRB-eksperymentalny-5f9c7201-5-zaakceptowany.iso \
   .brb-build/5/BursztynOS-BRB-eksperymentalny.iso && chmod a-w .brb-build/5/BursztynOS-BRB-eksperymentalny.iso
sha256sum .brb-build/5/BursztynOS-BRB-eksperymentalny.iso   # 5f9c7201…
```

Odtwarzalność (dowód, że środowisko odtwarza wyniki; wszystko do katalogów nowych, nic nie nadpisuje):

```bash
# a) ISO Fazy 6 bajt w bajt (epoka bazowa 5253608 = 1796157241)
python3 narzedzia/brb/zbuduj_iso_brb6.py --brb .brb-build/uefi/brb-x64.efi \
  --jadro .brb-build/4c-s2/jadro-v1/system_operacyjny.stripped --tapety tapety.pak \
  --instalator-efi .installer-build/BOOTX64.EFI --katalog /tmp/brb6-test --iso /tmp/brb6-test/ponowna.iso \
  --epoka 1796157241 --wideo 1280x720 --odswiezanie 60
cmp /tmp/brb6-test/ponowna.iso .brb-build/6/BursztynOS-BRB-eksperymentalny.iso && echo "ISO6: IDENTYCZNE"
# b) BRB z HEAD (powtarzalna budowa): oczekiwane b91f4044…
make brb-uefi && sha256sum .brb-build/uefi/brb-x64.efi
# c) jądro z HEAD = zaakceptowane 4C-S2 (oczekiwane 75668e08 po okrojeniu)
make -j"$(nproc)" system_operacyjny.bin && objcopy --strip-all system_operacyjny.bin /tmp/j.stripped && sha256sum /tmp/j.stripped
# d) regresje hosta R1A–6 (bez QEMU) i stabilność środowiska
.brb-build/6/regresje6.sh
python3 narzedzia/brb/monitor_hosta6r.py /tmp/puls.log 300 1.0 & for i in 1 2 3; do timeout 295 python3 -c "while True: pass" & done; wait
grep "# koniec" /tmp/puls.log     # oczekiwane cala_vm=0 maks<1.0s
```

Uwaga na `make brb-uefi` (b): nadpisuje `.brb-build/uefi/brb-x64.efi` — przy różnicy sumy przywrócić z
`.brb-build/6/pliki/brb-x64-b91f4044-6.efi` i zgłosić różnicę toolchainu.

Stos narzędzi źródła (oczekiwana zgodność na Ubuntu 24.04): GCC/G++ 13.3.0 (13.3.0-6ubuntu2~24.04.1), GNU ld 2.42,
QEMU 8.2.2 (1:8.2.2+ds-0ubuntu1.18), OVMF 2024.02-2ubuntu0.10 (`OVMF_CODE_4M.fd` `ad23261d…`, `ovmf/OVMF.fd`
`7104ea75…`), xorriso 1.5.6, mtools 4.0.43, GRUB 2.12-1ubuntu7.3, Python 3.12.3. Inna wersja GRUB/xorriso/mtools może
zmienić bajty ISO (wejścia ISO są przeniesione, więc porównanie (a) wskaże różnicę narzędzi, a nie artefaktów). Na
natywnym sprzęcie z `/dev/kvm` runnery nadal używają TCG (zachowanie testów bez zmian); KVM to osobna decyzja.

## 7. Czego pakiet nie obejmuje (świadomie)

- Pełnych drzew historycznych dowodów binarnych (woluminy, zrzuty obrazu jądra, warianty jąder historycznych) — sumy
  w `manifest-wykluczone.tsv`; odtworzenie z commitów faz.
- Prywatnych nagrań `dane/muzyka/` i wariantów ISO z muzyką.
- `stash@{0}` (patrz §4).
- Na źródle nic nie zostało usunięte; po potwierdzeniu migracji sprzątanie źródła wymaga osobnej zgody.
