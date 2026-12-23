BURSZTYN OS — PAKIET MIGRACYJNY BRB (Linux Mint/VirtualBox -> natywne Ubuntu)
==============================================================================
Archiwum: BursztynOS-BRB-migracja-Ubuntu.zip (suma: BursztynOS-BRB-migracja-Ubuntu.zip.sha256)
Utworzono: 2026-12-03. Zawartość: 3079 plików z zatwierdzonego manifestu migracji + katalog manifestu
(.brb-build/migracja-2026-12-02/) + docs/brb/migracja-ubuntu.md + narzedzia/brb/manifest_migracji.py +
SHA256SUMS-MIGRACJA-DODATKI.txt + ten plik. Bez katalogu .git, bez jednorazowych dysków testowych, bez plików
pośrednich kompilacji i bez prywatnych nagrań (dane/muzyka). Szczegóły: docs/brb/migracja-ubuntu.md.

1. WYMAGANE ŹRÓDŁA (GIT)
------------------------
Repozytorium: git@github.com:Programista-Art/BursztynOS.git
Gałąź:        feature/bootloader
Commit:       d2f59f7  (feat(brb,uefi,iso): czytnik ISO 9660, menu BRB.CFG, diagnostyka instalacji i BUR v1 (Fazy 6 i 6-R))
Uwaga: archiwum NIE zawiera kodu źródłowego z Gita (poza dwoma nowymi nieśledzonymi plikami). Najpierw klon,
potem rozpakowanie archiwum DO KATALOGU KLONU.
Uwaga: stash@{0} ("WIP on main: f4a2d2d") ze starego środowiska nie jest przenoszony przez git clone ani to archiwum.

2. ZALEŻNOŚCI UBUNTU (24.04 LTS — ten sam stos co źródło)
---------------------------------------------------------
sudo apt update
sudo apt install git build-essential g++-13 gcc-13 binutils g++-x86-64-linux-gnu binutils-x86-64-linux-gnu \
     xorriso mtools grub-common grub-efi-amd64-bin grub-pc-bin ovmf qemu-system-x86 qemu-utils \
     python3 python3-pil unzip zip libssl-dev
Wersje źródła: GCC/G++ 13.3.0 (13.3.0-6ubuntu2~24.04.1), GNU ld 2.42, QEMU 8.2.2 (1:8.2.2+ds-0ubuntu1.18),
OVMF 2024.02-2ubuntu0.10 (OVMF_CODE_4M.fd sha256 ad23261d…, ovmf/OVMF.fd 7104ea75…), xorriso 1.5.6,
mtools 4.0.43, GRUB 2.12-1ubuntu7.3, Python 3.12.3.
Sprawdzenie: g++ --version; x86_64-linux-gnu-g++ --version; ld --version; qemu-system-x86_64 --version

3. KATALOG DOCELOWY I ROZPAKOWANIE
----------------------------------
Katalog docelowy = katalog główny klonu repozytorium (np. ~/BursztynOS). System plików: ext4 (NIE FAT/exFAT —
utrata uprawnień tylko-do-odczytu kopii zaakceptowanych). Wymagane wolne miejsce: ok. 0,7 GB (rozpakowane
≈ 607 MB; pakiet nie zawiera plików rzadkich ani twardych dowiązań, więc rozpakowanie nie urośnie).

  cd ~
  git clone git@github.com:Programista-Art/BursztynOS.git BursztynOS
  cd ~/BursztynOS
  git checkout feature/bootloader
  git rev-parse --short HEAD                       # oczekiwane: d2f59f7
  # archiwum i plik .sha256 skopiować np. do ~/Pobrane
  (cd ~/Pobrane && sha256sum -c BursztynOS-BRB-migracja-Ubuntu.zip.sha256)
  unzip -t ~/Pobrane/BursztynOS-BRB-migracja-Ubuntu.zip | tail -1
  unzip -n ~/Pobrane/BursztynOS-BRB-migracja-Ubuntu.zip -d ~/BursztynOS
     # -n = nie nadpisuj istniejących plików (archiwum nie zawiera plików śledzonych przez Git, poza brakiem konfliktów)
  git status --short                                # oczekiwane tylko: ?? README-MIGRACJA.txt, ?? SHA256SUMS-MIGRACJA-DODATKI.txt,
                                                    # ?? docs/brb/migracja-ubuntu.md, ?? narzedzia/brb/manifest_migracji.py
                                                    # (.brb-build/, tapety.pak, .installer-build/ są ignorowane przez Git)

4. WERYFIKACJA SHA-256
----------------------
  cd ~/BursztynOS
  sha256sum -c --quiet .brb-build/migracja-2026-12-02/SHA256SUMS && echo "3079 plików: PASS"
  sha256sum -c SHA256SUMS-MIGRACJA-DODATKI.txt
  sha256sum .brb-build/6/BursztynOS-BRB-eksperymentalny.iso         # 0079343185b40c7eb6f963350df342f5916441f03faed20ac39eacc8f59c2270
  sha256sum .brb-build/uefi/brb-x64.efi                             # b91f40441b3316c164596b6356d676fc5263d3940e1b1e8178fccb5960aeb62c
  sha256sum .brb-build/4c-s2/jadro-v1/system_operacyjny.stripped    # 75668e080b40f4a435529800273ad4aeeb4a2548f60ef552c792a5f06681afb9
  ls -l .brb-build/5/pliki .brb-build/6/pliki                       # kopie zaakceptowane: tylko do odczytu

5. ODTWORZENIE POMINIĘTYCH DUPLIKATÓW
-------------------------------------
a) ISO Fazy 5 pod ścieżką Makefile (BRB5_ISO) — identyczne z kopią zaakceptowaną:
  cp --preserve=all .brb-build/5/pliki/BursztynOS-BRB-eksperymentalny-5f9c7201-5-zaakceptowany.iso \
     .brb-build/5/BursztynOS-BRB-eksperymentalny.iso
  chmod a-w .brb-build/5/BursztynOS-BRB-eksperymentalny.iso
  sha256sum .brb-build/5/BursztynOS-BRB-eksperymentalny.iso         # 5f9c72014edabcbc8c5d1697dbefaac3565572e545195a754458b34fe5d13021
b) Kopia r/o BRB Fazy 6 jest w .brb-build/6/pliki/ (nic do odtworzenia).
c) Pozostałe wykluczone pliki (woluminy, warianty ISO, obiekty, testy skompilowane) są odtwarzalne — lista z
   powodami i sumami: .brb-build/migracja-2026-12-02/manifest-wykluczone.tsv; przykłady:
  make test-brb-host test-brb-konfiguracja test-brb-iso9660 test-brb-blok-iso      # testy hosta (.brb-build/host)
  make brb-uefi-wolumin                                                             # .brb-build/wolumin-testowy
  python3 narzedzia/brb/burv1_6r.py                                                 # obraz diagnostyczny BUR v1 (wymaga obiektów jądra z make)

6. KONTROLA ODTWARZALNOŚCI (nic nie nadpisuje artefaktów)
---------------------------------------------------------
  # ISO Fazy 6 bajt w bajt (epoka bazowa 1796157241):
  python3 narzedzia/brb/zbuduj_iso_brb6.py --brb .brb-build/uefi/brb-x64.efi \
    --jadro .brb-build/4c-s2/jadro-v1/system_operacyjny.stripped --tapety tapety.pak \
    --instalator-efi .installer-build/BOOTX64.EFI --katalog /tmp/brb6-test --iso /tmp/brb6-test/ponowna.iso \
    --epoka 1796157241 --wideo 1280x720 --odswiezanie 60
  cmp /tmp/brb6-test/ponowna.iso .brb-build/6/BursztynOS-BRB-eksperymentalny.iso && echo "ISO6 IDENTYCZNE"
  # Jądro z HEAD = zaakceptowane 4C-S2 (oczekiwane 75668e08… po okrojeniu):
  make -j"$(nproc)" system_operacyjny.bin && objcopy --strip-all system_operacyjny.bin /tmp/j.stripped && sha256sum /tmp/j.stripped
  # Regresje hosta R1A–6 (bez QEMU):
  .brb-build/6/regresje6.sh
  Różnica sumy = różnica toolchainu (patrz pkt 2), nie artefaktów. Nie nadpisywać .brb-build/uefi/brb-x64.efi
  bez porównania z .brb-build/6/pliki/brb-x64-b91f4044-6.efi.

7. KONTYNUACJA FAZY 6-R (akceptacja instalacji) — Faza 6 = PARTIAL
------------------------------------------------------------------
Raport: docs/brb/faza-6-r-akceptacja-instalacji.md. Bloker poprzedniego środowiska: zamrożenia całej VM.
 1) Stabilność nowego hosta (warunek: cala_vm=0, maks < 1.0 s):
    python3 narzedzia/brb/monitor_hosta6r.py /tmp/puls.log 300 1.0 &
    for i in 1 2 3; do timeout 295 python3 -c "while True: pass" & done; wait
    grep "# koniec" /tmp/puls.log
 2) Instalacja z DOKŁADNEGO ISO Fazy 6 na nowy jednorazowy dysk (virtio-scsi CD, virtio-blk dysk, sentinel,
    jeden QEMU, monitor hosta w tle; nowa nazwa przebiegu = nowy dysk):
    python3 narzedzia/brb/instalacja_brb6r.py .brb-build/6/BursztynOS-BRB-eksperymentalny.iso --przebieg r2
    Wynik: .brb-build/6r/instalacja/r2/wynik.json — wymagane "[INSTALL] progress=100 stage=COMPLETE" i
    "COMPLETE verified"; następnie automatyczne rozruchy dysku: S3 włączone (oczekiwana odmowa OBRAZ_NA_ACPI_NVS —
    osobny bloker GRUB UEFI) oraz T-R1A-UEFI (S3 wyłączone, tylko konfiguracja testowa) x2; sentinel niezmieniony.
 3) Pozostałe wymagania 6-R po COMPLETE: weryfikacja GPT/ESP/zawartości, klawiatura/mysz/aplikacje BUR, trwały
    plik + drugi restart, decyzja właściciela o ścieżce T-R1A-UEFI.
 Zasady: jeden QEMU naraz, żadnych dysków fizycznych/produkcyjnych, limit VIRTIO-BLK 5000 ms bez zmian,
 bez automatycznych ponowień zapisów, statusy PASS/PARTIAL/FAIL/BLOCKED/NOT RUN/UNKNOWN.
 Uwaga: na natywnym sprzęcie runnery nadal używają TCG (bez KVM) — zachowanie testów jak dotąd.

8. FAZA 6-S
-----------
Faza 6-S nie ma jeszcze zatwierdzonego zakresu w repozytorium (brak dokumentu docs/brb/faza-6-s*). Kandydaci
z raportu 6-R czekające na decyzję właściciela (każda poprawka osobno, wąsko):
 - K15: pieczętowanie ma odrzucać liść użytkownika (PTE_U) tej samej ramki w pozycji tożsamości (zmiana jądra =
   nowy obraz zamiast 75668e08; aktualizacja testu K15 ta_sama=1 + nowy mutant);
 - VIRTIO-BLK: nie wliczać do limitu odcinków, w których gość nie był wykonywany (skok zegara), bez zmiany 5000 ms;
 - BRB: limit 64 MiB modułu vs package_muzyka.py 160 MiB; zbyt duży moduł OPCJONALNY przerywa rozruch (BRB-E804).
Narzędzia: make test-4cs2-ramki-kodu-host, python3 narzedzia/brb/mutanty_4b.py --zestaw 4cs2|5|6,
make test-brb-konfiguracja, narzedzia/brb/uruchom_ovmf.py (ISO tylko z .brb-build/5, 6, 6r).
Faza 7 (BRBI) — NIE rozpoczynać bez wyraźnej zgody właściciela.
