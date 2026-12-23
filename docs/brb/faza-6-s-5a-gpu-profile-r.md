# Faza 6-S.5a-GPU-PROFILE-R — ograniczona korekta zgodności rozruchu: profil virtio-vga

Data: 2026-12-17. Gałąź `feature/bootloader`. Etap wyłącznie offline.

**QEMU launches 0** (QEMU, KVM i TCG nie były uruchamiane).
**Native validation NOT PERFORMED.**
**Firmware compatibility SOURCE-VERIFIED, NOT NATIVE-VERIFIED.**
**Future session kvm-gpu-2.**
**Future execution authorization NOT GRANTED.**

---

## 1. Decyzja właściciela i zakres

Właściciel przyjął historyczny wynik sesji kvm-gpu-1 bez zmian:
- decyzja ODRZUCONE (kod 1), QEMU zakończone kodem 1;
- jądro nie zostało uruchomione (BRB-E805, status `0x8000000000000003`);
- 0/7 obserwacji, G3 i G5 niezweryfikowane, autoryzacja zużyta.

Wybrany kierunek to jeden kontroler **virtio-vga**. Bez podwójnego kontrolera i bez obsługi PixelBltOnly w BRB. Etap nie zmienia źródeł produkcyjnych ani zachowania BRB. Nie przebudowuje GPU1-R i nie wykonuje kvm-gpu-2.

## 2. Stan bazowy repozytorium

| Element | Wartość |
|---|---|
| HEAD = origin/feature/bootloader | `531d8ff8900d442d7fd41e68473527338b335630` (docs: raport kvm-gpu-1; jeden plik `docs/brb/faza-6-s-5a-gpu-native.md`) |
| rodzic | `1194f58ba0dd881dc42a66b2725fb75343bbf535` |
| produkcja | `a2423e4214c5eaebc78a21d4fd5f57825a001838` (bez różnic produkcyjnych) |
| drzewo na początku etapu | czyste |

Zmiana stanu hosta poza repozytorium: aktualizacja pakietów 2026-12-17 10:41 (dpkg.log).

| Pakiet | Wersja | Skutek |
|---|---|---|
| qemu-system-x86 | 1:10.2.1+ds-1ubuntu3.3 → 3.4 | binarium `0d87c85c…` |
| ovmf-generic | 2025.11-3ubuntu7.3 → 7.4 | `OVMF_CODE_4M.fd` `0d362a7d…`, VARS bez zmian `5d2ac383…` |
| dpkg | 1.23.7ubuntu1.1 | `dpkg-query` `f373fe81…` |

Changelogi nie zawierają poprawek grafiki: QEMU 3.4 to poprawka `vm.max_map_count`, OVMF 7.4 to zmiana nazw deskryptorów firmware. Bazą źródłową pozostają upstream QEMU v10.2.1 i edk2-stable202511.

## 3. Zachowane dowody kvm-gpu-1 (bez zmian)

Weryfikacje: `.brb-build/6s5a-gpu-profile-r/weryfikacja/zachowane-1` (przed zmianami) i `zachowane-2` (po zmianach). Każda: 23 kontrole, 1 błąd, opisany w pliku `*.WYJASNIENIE.txt`.

| Dowód | Wynik |
|---|---|
| Przestrzeń `.brb-build/6s5a-gpu-native-1/` | nietknięta |
| ZUZYTA | `6000c79a…` |
| Zatwierdzenie właściciela | `4f2a01d0…` (nie modyfikowane, nie użyte ponownie) |
| Decyzja | `9caedce3…`: ODRZUCONE / 1 / natywna False |
| Inwentarz wykonania | `c7ccad40…` (104) |
| 7A | `bcf05261…` (6/6) |
| 7C | `3bd5fcd9…` (33/33) |
| Inwentarz etapu | `60645e5e…` (65/65) |
| Inwentarz finalizacji | `2d56ef5d…` (382/382) |
| Łańcuch historii | 0 błędów (GNF `08890ed2`, 4724/4724) |
| Kontrakt kvm-gpu-1 | `4d483d94…` |
| Tożsamość kvm-gpu-1 | `4bd839d3…` |
| Polityka v3 (kanoniczna) | `b829f597…` |

Historyczny kontrakt i decyzja **nie zostały wygenerowane ponownie**.

Jedyny błąd w obu weryfikacjach to porównanie 104 wpisów inwentarza wykonania z żywymi ścieżkami. Niezgodne są:
- `dpkg-query`, `qemu-system-x86_64` i `OVMF_CODE_4M.fd`: aktualizacja hosta;
- w `zachowane-2` dodatkowo `gpu_natywne_6s5a.py` i `sesja_gpu_6s5a.py`: zamierzone, niezatwierdzone zmiany tego etapu.

Wpisy inwentarza zgadzają się z blobami HEAD dla wszystkich 29 plików śledzonych przez git (0 niezgodności). To nie jest uszkodzenie dowodów.

## 4. Weryfikacja źródeł firmware (SOURCE-VERIFIED, NIE dowód rozruchu)

**QEMU v10.2.1**
- `hw/display/virtio-vga.c`:
  - klasa `PCI_CLASS_DISPLAY_VGA` (0x0300), ROM `vgabios-virtio.bin`;
  - VRAM 8 MiB w BAR0 (prefetch, liniowy bufor ramki); BAR2 = modern MMIO („compatible with stdvga”); BAR4 = MSI-X; BAR5 = modern IO;
  - wywołuje `virtio_pci_force_virtio_1()`, które ustawia `disable_modern=false` i `disable_legacy=ON`;
  - reset: najpierw reset virtio-gpu, potem `vga_common_reset`; wyświetlanie przełącza `g->enable` (scanout VirtIO albo VGA).
- `virtio-gpu-pci.c`: klasa `PCI_CLASS_DISPLAY_OTHER` (0x0380).
- Identyfikacja: wendor `0x1af4`, urządzenie `0x1040 + VIRTIO_ID_GPU (16)` = `0x1050`.
- Domyślne właściwości: `blob=false`, `max_outputs=1`, `edid=true`, `xres/yres` 1280×800 (tylko podpowiedź). VirGL występuje wyłącznie w wariantach `-gl`.

**EDK II edk2-stable202511**
- `QemuVideoDxe/Driver.c`:
  - wpis `{PCI_CLASS_DISPLAY_VGA, 0x1af4, 0x1050, QEMU_VIDEO_BOCHS_MMIO, "QEMU VirtIO VGA"}`;
  - `Supported()` wymaga `IS_PCI_DISPLAY` i zgodności klasy, wendora i urządzenia;
  - `Start()` wymaga atrybutu VGA IO.
- QemuVideoDxe `Gop.c` / `Initialize.c`: 32 bpp → `PixelBlueGreenRedReserved8BitPerColor`; `FrameBufferBase` = BAR bufora ramki; tryby ograniczone do 8 MiB VRAM (1280×720×4 mieści się).
- `Virtio10Dxe`: `if ((DeviceId != 0x1050) || !IS_PCI_VGA(&Pci)) Status = EFI_SUCCESS;`. Komentarz źródła mówi, że virtio-vga zostaje pozostawione QemuVideoDxe ze względu na zgodność z systemami, które przejmują liniowy bufor ramki.
- `VirtioGpuDxe` (ścieżka virtio-gpu-pci): GOP `PixelBltOnly`, `FrameBufferBase = 0` („No direct framebuffer access is supported, only Blt() is.”).

**Zainstalowane OVMF 7.4** (dekompresja LZMA offline, `firmware/ovmf-1/wynik.json`)
- Obecne moduły: QemuVideoDxe, VirtioGpuDxe, Virtio10, VirtioPciDeviceDxe, PciBusDxe, GraphicsConsoleDxe.
- Napis „QEMU VirtIO VGA” występuje 1 raz.

**Zainstalowane QEMU** (analiza statyczna, bez uruchamiania)
- `hw-display-virtio-vga.so` zawiera `virtio-vga`, `vgabios-virtio.bin` i `big-endian-framebuffer`.
- Binarium zawiera `disable-legacy`.
- Plik `/usr/share/seabios/vgabios-virtio.bin` jest obecny.

**BRB** (`rozruch/brb/uefi/faza_4b.cpp`, `rozruch/brb/wspolne/grafika_tryb.cpp`)
- `EFI_UNSUPPORTED` oznacza, że GOP istnieje, ale nie ma zgodnego trybu (`format_zgodny` odrzuca m.in. `PixelBltOnly`) albo `waliduj_framebuffer` zwrócił błąd.
- Format BGRX jest akceptowany. Wzorzec z V6 (`-vga std`): tryb 1280×720 BGRX, FB `0x80000000`.

**Wniosek źródłowy.** Z virtio-vga BRB powinien otrzymać od QemuVideoDxe liniowy GOP w formacie BGRX. Z virtio-gpu-pci dostaje od VirtioGpuDxe GOP `PixelBltOnly`, co jest zgodne z historycznym statusem `EFI_UNSUPPORTED`. To jest **oczekiwanie źródłowe, nie dowód rozruchu**. Podpowód BRB-E805 w kvm-gpu-1 **pozostaje nieznany**, bo BRB nie loguje `blad_grafiki`.

## 5. Profil

```
-vga none -device virtio-vga,disable-legacy=on,id=gpu0
```

- Dokładnie jeden kontroler grafiki: VirtIO-GPU 2D, tylko KVM, bez VirGL, bez blob, bez std VGA, QXL i innych kontrolerów.
- Ta sama ścieżka OVMF → BRB i te same limity.
- `disable-legacy=on` równa się wartości wymuszanej przez QEMU dla virtio-vga. Dotyczy transportu virtio 0.9, nie portów VGA.
- `id=gpu0` jest jedynym dodatkiem względem preferowanego profilu. Potrzebny do korelacji: QEMU raportuje `qdev_id: "gpu0"` w `query-pci` i ścieżkę `/machine/peripheral/gpu0/virtio-backend` w `x-query-virtio`. Bez `id` urządzenie jest anonimowe.
- Właściwości potwierdzono ze źródeł i napisów modułu, bez uruchamiania VM.
- Precedens projektu: `Makefile` `QEMU_VIRTIO_COMMON_ARGS` (`-vga none -device virtio-vga,disable-legacy=on,...`).
- Profil jest obsługiwany. **Brak blokera.**

## 6. Zgodność sterownika (bez zmian produkcyjnych)

| Obszar | Wynik |
|---|---|
| Wykrywanie PCI (`sterowniki/virtio/virtio_pci.cpp`) | Wendor 0x1AF4, urządzenia 0x1000..0x107F, **bez filtra klasy**. `virtio_id = 0x1050 − 0x1040 = 16`. Mapowanie BAR 32/64-bit dowolnego indeksu, lista capabilities wymagana. Klasa 0x0300 nie wyklucza urządzenia. |
| Bochs VBE (`bochs_vbe.cpp`) | Wymaga 1234:1111, więc virtio-vga nie zostanie przejęty. Backend ekranu przed aktywacją VirtIO-GPU = `EKRAN_GOP` (bufor ramki firmware, bez zmiany trybu w czasie pracy) zamiast `bochs-runtime` z V6. |
| Przejście FB firmware → natywny | `virtio_gpu.cpp:1903-1913`: sterownik pomija drugi reset po sondzie, bo reset „niszczy widoczną powierzchnię firmware w QEMU”. Kod produkcyjny zakłada więc to samo urządzenie jako źródło FB firmware. |
| Reset G5 / reinit G5R | `virtio_gpu_reset` działa wyłącznie przez rejestr statusu VirtIO (common cfg) i odczyt potwierdzenia, niezależnie od klasy PCI. Po resecie QEMU wraca do wyświetlania VGA (`g->enable = 0`). Polityka nie zakłada, że FB VGA jest ważny ani widoczny w czasie resetu. |
| Scenariusz GPU1 | Nakładka wykonuje się **przed** `grafika_aktywuj_virtio_gpu`. Nie odwołuje się do Bochs, VGA ani `ekran_caps` (grep pusty), więc nie zależy od backendu ekranu. |

Zastrzeżenie bez wpływu na bezpieczeństwo: pomiar rozmiaru BAR chwilowo czyści bit Memory Space całego urządzenia. Na virtio-vga wyłącza to też dekodowanie BAR0 (FB firmware), więc zapisy w tym oknie przepadają (utracone piksele).

**Nie znaleziono istotnej niezgodności produkcyjnej.**

## 7. Korekta polityki akceptacji (minimalna, wersjonowana)

`narzedzia/brb/gpu_natywne_6s5a.py`:
- **`POLITYKA_GPU_NATYWNA_6S5A_v4`** to odrębna, wersjonowana polityka. Profil grafiki jest jawnym polem kontraktu `profil_grafiki`.
- **v3 bez zmian.**
  - `polityka()` zwraca dokładnie historyczną tabelę; skrót kanoniczny nadal `b829f597…`.
  - Kontrakt v3 (bez pola albo `virtio-gpu-pci`) zachowuje semantykę v3.
  - Historyczny kontrakt kvm-gpu-1 nadal przechodzi `bledy_kontraktu` bez błędów i nie jest reinterpretowany.
  - Kontrakt v3 z `profil_grafiki = virtio-vga` jest odrzucany.
- **v4** (skrót kanoniczny `b15e4380…`) zastępuje szeroki zakaz klasy VGA rzeczywistym niezmiennikiem:
  - w surowym `query-pci`, wczesnym (przed jądrem) i w każdej obserwacji, jedynym kontrolerem klasy 0x03xx jest 1af4:1050 klasy **0x0300** z `qdev_id` **gpu0**, pod BDF urządzenia sterownika gościa (`g_virtio_devices[dev]` == rekord `G_BDF`);
  - brak std VGA, QXL i innych kontrolerów; dowolne urządzenie 0x0300 nie jest akceptowane;
  - `x-query-virtio` pokazuje dokładnie jedno virtio-gpu pod `/machine/peripheral/gpu0/virtio-backend`, czyli to samo urządzenie PCI;
  - status VirtIO jak w v3: device-id 16, DRIVER_OK, bez VIRGL / BLOB, bez FAILED / NEEDS_RESET;
  - dossier z `gpu-adapter-2`; kontrakt v4 wymaga `adapter_wersja = gpu-adapter-2`.
- **Zgodność VGA firmware jest dozwolona, ale nie jest dowodem.** Warunek G0 v4: „sam bufor ramki firmware (zgodność VGA) bez aktywacji sterownika VirtIO-GPU nigdy nie spełnia warunku”.
- Akceptacja nadal wymaga, dla tego samego urządzenia:
  - zatwierdzonych argumentów, surowego PCI i surowego VirtIO;
  - aktywacji sterownika gościa;
  - śladu controlq / cursorq i rekordu diagnostycznego;
  - fence G3, resetu G5 i reinicjalizacji G5R;
  - PMM, kontekstu i wykonania.
- Wszystkie wymagania bezpieczeństwa v3 bez zmian. `_warunki_v4()` zmienia wyłącznie tekst G0 i nazwę sesji; test sprawdza, że warunki G1–G5R są identyczne z v3.
- Odmowa rozruchu BRB przed jądrem w v4 oznacza brak dowodów (NIEKOMPLETNE), a nie porażkę sterownika GPU.

## 8. Korekta adaptera (minimalna, bez nowego frameworka)

`narzedzia/brb/sesja_gpu_6s5a.py`, wersja **`gpu-adapter-2`**:
- **Profil z kontraktu.** `polecenie(..., profil)` i `sprawdz_polecenie(..., profil)`:
  - v3: `virtio-gpu-pci`, bez zmian;
  - v4: dokładnie `virtio-vga,disable-legacy=on,id=gpu0`, raz;
  - każdy inny kontroler grafiki lub wyświetlania jest odrzucany (w tym `VGA`, `qxl-vga`, `secondary-vga`, `bochs-display`, `ramfb`, `virtio-gpu-pci` w v4, `virtio-vga-gl`), podobnie jak dodatkowe właściwości (`blob`, `virgl`, `max_outputs`, `xres`) oraz `-vga std` i `-global VGA.*`.
- **Wczesna tożsamość.** `petla_obserwacji(..., wczesne=True)` zbiera surowe `query-pci`, `x-query-virtio` i `x-query-virtio-status` **przed** oczekiwaniem na znaczniki jądra (`wczesne/qmp-*.json`, `koniec.wczesne_qmp`). Ścieżka v3 w testach syntetycznych pozostaje bez wczesnego QMP.
- **Rozróżnienie odmowy rozruchu.** COM1 z `Jadro nie zostalo uruchomione` przed pierwszym oknem daje `koniec.powod = ODMOWA-ROZRUCHU-BRB` z listą kodów `BRB-E…` i kod wyjścia 5, bez ponowienia. Ogólny brak okien bez komunikatu BRB pozostaje `BUDZET-LUB-NIEKOMPLETNE`.
- Próba na sucho wypisuje profil, wersję adaptera i pełny argv.

## 9. GPU1-R (ponowne użycie bez przebudowy)

ELF `58519fb8…`, stripped `460cc88a…`, ISO `9adf3793…`, układ `d699040e…`, rekord v2 / 19016 B / zdarzenie 96 B. Wszystkie skróty zgodne.

Dowód tożsamości urządzenia nie wymaga nowej instrumentacji:
- tożsamość po stronie hosta pochodzi z surowego QMP adaptera (także przed jądrem);
- tożsamość po stronie gościa pochodzi z istniejącego rekordu (`G_BDF`, `g_virtio_devices[dev]`).

Ograniczenie: jeśli BRB odrzuci GOP także z virtio-vga, podpowód pozostanie nieznany. BRB nie loguje szczegółu, a adapter zapisze wtedy wyłącznie COM1 i wczesne QMP.

## 10. Testy (offline, launcher 768M / 1G / swap 0, sekwencyjnie)

Nowy plik `testy/test_6s5a_gpu_profile_r.py` rozszerza zestawy PREP / ADAPTER / FINAL. Korzysta z tej samej fikstury syntetycznej (`testy/fikstura_gpu_6s5a.py`, parametr profilu, wartości domyślne v3 bez zmian).

**42 testy obejmują:**
- poprawny profil virtio-vga;
- poprawną tożsamość VirtIO PCI zgodną z VGA;
- nieoczekiwany std VGA (dodatkowy i zamiast virtio);
- dodatkowy kontroler (QXL, drugie virtio-gpu, warianty polecenia);
- zły wendor / urządzenie;
- złą klasę (0x0380, także we wczesnym QMP);
- niezgodny qdev i niezgodny BDF;
- brak dowodu VirtIO;
- FB firmware bez aktywacji sterownika (brak SONDA, status bez DRIVER_OK): nigdy akceptacja;
- niezgodne tożsamości PCI / VirtIO (ścieżka innego urządzenia);
- brak wczesnego QMP, adapter v1 dla kontraktu v4;
- odmowę rozruchu BRB (z kodem i bez), timeout ≠ odmowa;
- niezmienność v3 i historycznego kontraktu, kontrakt v4 i niezgodności profilu z polityką;
- **pełną pozytywną sesję syntetyczną → AKCEPTACJA-TESTOWA** (G3 i G5 spełnione, wczesne QMP przed pierwszym `stop`);
- PROJEKT w trybie natywnym → ZABLOKOWANE.

| Przebieg (wynik etapu, źródła ostateczne) | Wynik |
|---|---|
| `gpr-profil-1` test_6s5a_gpu_profile_r | **42/42 OK** |
| `gpr-reg-prep-2` | **40/40 OK** |
| `gpr-reg-adapter-2` | **49/49 OK** |
| `gpr-reg-final-2` | **24/24 OK** |

Przebiegi wcześniejsze zostały oznaczone (`testy/ZASTAPIONE-przebiegi-1.txt`):
- `gpr-profil-proba-1` miał 2 błędy autorskie testu (`gpr-profil-proba-1.WYJASNIENIE.txt`);
- `gpr-profil-proba-2`, `gpr-reg-*-1` i mutanty `kampania-1` są ZASTĄPIONE, bo zostały wykonane przed ujednoliceniem pola `adapter_wersja`.

**Mutacje** (`narzedzia/brb/mutanty_gpu_profile_6s5a.py`, wyrocznia R, kampania ADAPTER/FINAL niepowtarzana): `mutanty/kampania-2`, **12/12 WYKRYTY**, 0 przeżyło, 0 nieważnych. Mutanty obejmują:
- w polityce: ignorowanie klasy, qdev, dodatkowego kontrolera, liczby urządzeń, BDF i ścieżki VirtIO; opcjonalne wczesne QMP; ocenę v4 regułami v3;
- w adapterze: dowolne właściwości, inny kontroler, odmowę BRB liczoną jako budżet;
- w kontrakcie: dowolny profil.

## 11. Projekt kontraktu kvm-gpu-2 (NIEWYKONYWALNY)

Katalog `.brb-build/6s5a-gpu-profile-r/kontrakt/projekt-1/` (`gpr-projekt-1`, wynik OK, 0 błędów).

| Plik | SHA-256 |
|---|---|
| `kontrakt-kvm-gpu-2.v4.PROJEKT.json` | `56b00f27…` (kanoniczny `a4572a7f…`) |
| `tozsamosc-kvm-gpu-2.GPU1-R.PROJEKT.json` | `32541bf1…` |
| `manifest-narzedzi-gpu.v4.PROJEKT.json` | `4f222a63…` (25 wpisów, pełne domknięcie przechodnie z 10 punktów wejścia) |
| `polityka-gpu-natywna-v4.json` | `7e8e8f9e…` (kanoniczna `b15e4380…`) |

- **Wiązania:** status **PROJEKT**, `narzedzia_commit = null`, `narzedzia_rodzic = 531d8ff`, sesja `kvm-gpu-2`, przestrzeń `.brb-build/6s5a-gpu-native-2/` (**nie utworzona**), polityka v4, `profil_grafiki = virtio-vga`, `adapter_wersja = gpu-adapter-2`.
- **Punkty:** 7 punktów G0-init, G1-kursor, G2-modeset, G3-potwierdzenie, WZ-wycofanie, G5-reset, G5R-reinit. Obowiązkowe G3 i G5. WZ nie jest G4.
- **Artefakty i limity:** artefakty GPU1-R, rozruch, rekord i kontekst bez zmian. Limity przyszłego wykonania: 2816M / 3G / 256M / CPUQuota 300% / MemAvailable ≥ 4096, 1 uruchomienie, 0 ponowień.
- **Różnice względem kvm-gpu-1** (`porownanie-z-kvm-gpu-1.json`):
  - manifest: 25 → 25, zmienione wyłącznie skróty `gpu_natywne_6s5a.py` i `sesja_gpu_6s5a.py`, wejścia zgodne;
  - tożsamość: zmienione tylko `sesja`, `status`, `narzedzia_commit`, `profil_maszyny`, `autoryzacja_wykonania` i `uwaga`; artefakt bez zmian;
  - kontrakt: dodane `profil_grafiki` i `wymagania_polityki_v4`, zastąpione `wymagania_polityki_v3`.
- `programy-hosta.json` zapisuje tożsamości QEMU 3.4, OVMF 7.4 i modułów virtio-vga oraz dryf względem kvm-gpu-1 (bez uruchamiania).
- Rzeczywiste ładowanie modułów: 0 spoza manifestu, 0 importów dynamicznych.
- Kontrakt **nie jest sfinalizowany** względem niezatwierdzonych narzędzi. Nie utworzono pliku autoryzacji.

## 12. Próba na sucho z rzeczywistymi artefaktami (konfiguracja, NIE weryfikacja rozruchu)

Wszystkie podprocesy działały ze strażnikiem w PATH (atrapa `qemu-system-x86_64`).

| Próba | Wynik |
|---|---|
| `python3 -I sesja_gpu_6s5a.py` (bez `--wykonaj-kvm`) | kod **10**, tożsamość ZGODNA, polecenie ZGODNE, profil `virtio-vga`, adapter `gpu-adapter-2`, QEMU NIE URUCHOMIONO; argv zawiera `-vga none -device virtio-vga,disable-legacy=on,id=gpu0` |
| `--wykonaj-kvm` z PROJEKTEM | **ODMOWA, kod 4** („kontrakt nie jest ZATWIERDZONY”), przed jakimkolwiek QEMU |
| `decyduj --tryb natywny` z PROJEKTEM | **ZABLOKOWANE** (kod 3), natywna = brak |

Znacznik strażnika QEMU nie powstał. Nie powstało też żadne wyjście sesji ani ZUZYTA. Przestrzeń kvm-gpu-2 nie istnieje, a ZUZYTA kvm-gpu-1 jest bez zmian (`6000c79a`).

## 13. Zasoby

- Wszystkie przebiegi przez `uruchom_obciazenie.py` z limitami 768M / 1G / swap 0, sekwencyjnie.
- Szczyt pamięci obciążenia 642 MiB (ADAPTER), swap 0, minimum MemAvailable 4318 MiB, PSI 0.
- Globalne ustawienia zarządzania zasobami nie były zmieniane.

## 14. Proponowany inwentarz commitu (do akceptacji właściciela)

| Plik | Zmiana | SHA-256 |
|---|---|---|
| `narzedzia/brb/gpu_natywne_6s5a.py` | polityka v4 / profil (v3 bez zmian) | `0e34c6f1d85129c80694d5f7b3b54b1cbb4fd529d88d8c350e62eb07e7a5a3f7` |
| `narzedzia/brb/sesja_gpu_6s5a.py` | gpu-adapter-2 | `e086773b4fad127374f753b3b285f840a602bc912da23edc0c753acfd67e985d` |
| `testy/fikstura_gpu_6s5a.py` | parametr profilu (domyślnie v3) | `428121d3895911dc97d9d17a34d4911edfc819b459f81b30c4a9e8236af839a6` |
| `testy/test_6s5a_gpu_profile_r.py` | nowy (42 testy) | `5aeebd4fcb41c30adcd3b58aa22d3085b8b2a7c806137836a3a87be69a92ea9e` |
| `narzedzia/brb/mutanty_gpu_profile_6s5a.py` | nowy (12 mutantów) | `bf5749cbf0a4d6005b6b4dcb2c4a22eecfda73403c940227f0cec90f0cbee757` |
| `docs/brb/faza-6-s-5a-gpu-profile-r.md` | ten raport | (w inwentarzu etapu) |

- Brak zmian produkcyjnych, w BRB i w nakładce GPU1.
- Katalog `.brb-build/6s5a-gpu-profile-r/` (dowody etapu) pozostaje poza repozytorium, z inwentarzem `inwentarz-gpu-profile-r.sha256`.
- Po commicie wiązanie końcowe kvm-gpu-2 wymaga:
  - zbudowania manifestu z blobów nowego commitu;
  - kontraktu ZATWIERDZONEGO;
  - inwentarza wykonania z aktualnymi wersjami hosta;
  - osobnej autoryzacji jednej sesji.

## 15. Ograniczenia

1. Zgodność firmware zweryfikowano wyłącznie ze źródeł i statycznie (OVMF 7.4, QEMU 3.4), bez uruchamiania. Linia bazowa upstream to v10.2.1 / edk2-stable202511, a łatki Ubuntu ocenione są tylko po changelogach.
2. Podpowód BRB-E805 w kvm-gpu-1 pozostaje nieznany.
3. Backend ekranu przed aktywacją VirtIO-GPU zmienia się z bochs-runtime (V6) na EKRAN_GOP.
4. Pomiar BAR chwilowo wyłącza dekodowanie FB firmware (utracone piksele, bez wpływu na bezpieczeństwo).
5. Reset VirtIO przełącza wyświetlanie QEMU z powrotem na VGA. Zawartość VRAM BAR0 po resecie wynika z wnioskowania ze źródeł.
6. Dryf hosta względem inwentarza kvm-gpu-1 jest udokumentowany, nie ukryty.
7. Testy są syntetyczne: AKCEPTACJA-TESTOWA nie jest akceptacją natywną.

FIRMWARE VGA COMPATIBILITY IS NOT A VGA FALLBACK PASS. A LINEAR FRAMEBUFFER DOES NOT PROVE NATIVE VIRTIO-GPU OPERATION. DRY RUN IS NOT BOOT VERIFICATION.

## 16. Stan

Faza 6-S.5a i ZT-12 **nie są zamknięte**. W11 nie jest kompletne. Nie wykonano: kvm-gpu-2, sesji f1-f4, 6-S.5b, W-2, Multiboot2, przebudowy GPU1-R.

**READY FOR COMMIT AND NEW CONTRACT BINDING**

**Prośba do właściciela:** o akceptację proponowanego inwentarza commitu z sekcji 14: pięć plików narzędzi i testów oraz ten raport, bez zmian produkcyjnych. Commit, push i wiązanie kontraktu kvm-gpu-2 wymagają osobnej decyzji właściciela.
