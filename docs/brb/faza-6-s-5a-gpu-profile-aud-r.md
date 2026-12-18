# Faza 6-S.5a-GPU-PROFILE-AUD-R — korekta walidacji wczesnej tożsamości QMP (polityka v5)

Data: 2026-12-17. Gałąź `feature/bootloader`. Etap wyłącznie offline.

**QEMU launches 0.** **Native acceptance NOT PERFORMED.** **Future native execution authorization NOT GRANTED.** **Production changes NONE.** **Artifact rebuilds NONE.**

Fazy 6-S.5a i ZT-12 pozostają otwarte. 6-S.5b nie została rozpoczęta.

---

## 1. Decyzja właściciela i zakres

Właściciel przyjął wynik BLOCKED finalizacji kvm-gpu-2 (`.brb-build/6s5a-gpu-profile-r/finalizacja/RAPORT-finalizacji-kvm-gpu-2.md`). Upoważnił ściśle ograniczoną korektę offline wad B-1 i B-2.

Etap nie obejmuje:
- wykonania natywnego;
- zmian produkcji, BRB, GPU1-R ani firmware;
- przebudowy artefaktów;
- finalizacji kontraktu i przestrzeni kvm-gpu-2;
- commitów.

Profil grafiki `-vga none -device virtio-vga,disable-legacy=on,id=gpu0` jest bez zmian.

## 2. Stan bazowy (zweryfikowany przed zmianami)

| Element | Wartość |
|---|---|
| HEAD = origin/feature/bootloader | `74e419a2e0a506090dee8d7e6548b06e5474e44d` |
| drzewo | czyste |
| produkcja | bez zmian względem `a2423e4214c5eaebc78a21d4fd5f57825a001838` |
| inwentarz finalizacji (raport BLOCKED) | `5ffdb3604728d1ea8f1395c71c37ec6bda804f11e6eeaf1f4c9d01c36ff57601`, 27 wpisów, 0 niezgodnych (przed i po) |
| historia i GPU1-R | 22/22 OK przed i po; wyniki identyczne (`historia-przed/wynik.json` == `historia-po/wynik.json`, `6339086b…`) |

Weryfikacja historii objęła:
- ZUŻYTA `6000c79a`;
- zatwierdzenie `4f2a01d0`;
- decyzję kvm-gpu-1 `9caedce3` (ODRZUCONE, 0/7, G3 i G5 niezweryfikowane);
- inwentarze 7A `bcf05261`, 7C `3bd5fcd9`, `60645e5e`, `2d56ef5d`, `05662da2`, `c7ccad40`;
- kontrakt `4d483d94`;
- artefakty GPU1-R: ELF `58519fb8`, stripped `460cc88a`, ISO `9adf3793`, EFI `6aaf8dd2`, układ `d699040e`.

Raport BLOCKED i jego dowody nie zostały zmienione.

## 3. Reprodukcja przed korektą (polityka v4, zatwierdzone narzędzia)

Reprodukcja przebiegła dwukrotnie:
- **`reprodukcja/`**: na czystym drzewie przy HEAD `74e419a`. Skróty źródeł są w `zrodla.sha256`. Wynik `sondy-v4.json` (`25215dc7…`) jest bajtowo identyczny z `sondy-1.json` finalizacji.
- **`reprodukcja-2/`**: na eksporcie `git archive 74e419a` (drzewa git `narzedzia/brb` `80e7e0ae…`, `testy` `e47ba2da…`), z pułapką QEMU w PATH. Wynik `sondy-v4-commit.json` (`bdc2a168…`). Pułapka nie zarejestrowała żadnego wywołania.

Sondy użyte w reprodukcji:
- oryginał: `.brb-build/6s5a-gpu-profile-r/finalizacja/przeglad-semantyki/sondy_wczesnego_qmp.py`, nietknięty;
- kopia parametryzowana: `narzedzia-dowodowe/sondy_wczesnego_qmp_aud_r.py`.

Każda sonda przechodzi przez rzeczywisty adapter (`petla_obserwacji`) i rzeczywistą decyzję (`decyduj`, tryb syntetyczny). Fikstury nie zostały zmienione, by ukryć wady.

| Sonda | Wymaganie | v4 (przed) |
|---|---|---|
| S0 kontrola pozytywna | AKCEPTACJA-TESTOWA | AKCEPTACJA-TESTOWA |
| S1 wczesny status bez DRIVER_OK | AKCEPTACJA-TESTOWA | AKCEPTACJA-TESTOWA |
| S2 wczesne gpu0 pod innym BDF | ODRZUCONE | **AKCEPTACJA-TESTOWA (fałszywa)** |
| S3 wczesny backend innego urządzenia | ODRZUCONE | **AKCEPTACJA-TESTOWA (fałszywa)** |
| S4 wczesne x-query-virtio bez virtio-gpu | NIEKOMPLETNE | **AKCEPTACJA-TESTOWA (fałszywa)** |
| S5 wczesne x-query-virtio: błąd QMP | NIEKOMPLETNE | **AKCEPTACJA-TESTOWA (fałszywa)** |
| S6 wczesne query-pci: błąd QMP | NIEKOMPLETNE | NIEKOMPLETNE |
| S7 dodatkowy std VGA | ODRZUCONE | ODRZUCONE |

**B-1 potwierdzone.** `ocen_profil_v4` oceniała wyłącznie wczesne `query-pci` przez `tozsamosc_vga(..., dev=None)`, czyli bez BDF. Wczesne `x-query-virtio` było zbierane, ale nie oceniane.

**B-2 potwierdzone.** Twierdzenie „przed jądrem” występuje w czterech miejscach:
- w opisie dowodów G0 polityki v4 (część kanonicznej tożsamości `b15e4380`);
- w pięciu tekstach decyzji v4 (`teksty_decyzji_z_przed_jadrem`);
- w docstringach;
- w raporcie PROFILE-R.

Narzędzia nie dają podstaw do tego twierdzenia:
- maszyna startuje bez `-S`;
- adapter v2 nie zapisywał stanu COM1 w chwili zbioru (`kontekst_com1` = None we wszystkich sondach);
- w fiksturze okno G0 jest w COM1 już przed wczesnym zbiorem.

W rzeczywistym logu sesji natywnej (kvm-3-v6-obs-r) granicę przekazania wyznacza linia `[BRB] 4C skok:`, a pierwszy znacznik jądra to `[WEJSCIE64]` / `[ROZRUCH] Wejscie natywne`. Wczesny zbiór QMP nie jest z tymi liniami w żaden sposób synchronizowany.

## 4. Zmiany źródeł

| Plik | Zmiana |
|---|---|
| `narzedzia/brb/gpu_natywne_6s5a.py` | Polityka v5. Funkcje `ocen_profil_v5`, `_wczesny_plik`, `tozsamosc_pci_gpu0`, `wersja_polityki`, `adapter_kontraktu`. Kontrakt v5 przez jawny `kontrakt_projekt(..., wersja=POLITYKA_V5)` lub CLI `kontrakt-projekt --polityka`. `bledy_kontraktu`: wymagany adapter zależny od wersji, kontrakt v4 ZATWIERDZONY odrzucany. CLI `polityka --wersja v5`. |
| `narzedzia/brb/sesja_gpu_6s5a.py` | Adapter `gpu-adapter-3`, tylko dla kontraktu v5 (`wersja_adaptera(kg)`). `stan_com1` i `koniec.wczesne_qmp_kontekst`. Kontrakty v3 i v4 dostają dossier `gpu-adapter-2` z niezmienionym schematem. |
| `testy/fikstura_gpu_6s5a.py` | Dwie minimalne zmiany: parametr `wersja` w `kontrakt()` (domyślnie bez zmian) oraz przekazanie `wersja=SG.wersja_adaptera(kg)` do rzeczywistego adaptera. Bez zmian w danych QMP. |
| `testy/test_6s5a_gpu_profile_aud_r.py` (nowy) | 42 testy. |
| `narzedzia/brb/mutanty_gpu_profile_aud_r_6s5a.py` (nowy) | 12 mutantów A1–A12, wyrocznia A. |
| `docs/brb/faza-6-s-5a-gpu-profile-r.ERRATA-1.md` (nowy) | Errata do raportu PROFILE-R. Raport pierwotny bez zmian. |
| `docs/brb/faza-6-s-5a-gpu-profile-aud-r.md` (nowy) | Ten raport. |

### 4.1 Tożsamości

| Element | Wartość |
|---|---|
| `POLITYKA_GPU_NATYWNA_6S5A_v3` | `b829f597730caaec791e5730af151d961068358c41e6430a82e1e34fc6e20538` (bez zmian) |
| `POLITYKA_GPU_NATYWNA_6S5A_v4` | `b15e4380a497fec3d9cb645250449865f9a8154850bc1db1d12b6036dcffada4` (bez zmian, jawnie wybieralna) |
| `POLITYKA_GPU_NATYWNA_6S5A_v5` | `1eccd5f20870c22cb6d6ef69db28a8c6caadb1373a63bd912beb82e1c428cc04` |
| adapter v5 | `gpu-adapter-3` (v3 i v4: `gpu-adapter-2`) |
| profil v5 | `virtio-vga`: `-vga none -device virtio-vga,disable-legacy=on,id=gpu0`, bez `-S` |

Polityka v5 rozszerza v4. Zmienia wyłącznie opis dowodów G0 i warunek odrzucenia G0, a dodaje sekcję `wczesne_qmp` z opisem, wymaganymi poleceniami i semantyką. Pozostałe warunki są identyczne z v3, w tym G1–G5, obowiązkowe G3 i G5 oraz punkty (test `test_obowiazkowe_g3_g5_bez_zmian`). Polityka v5 nie zawiera tekstu „przed jadrem”.

Historyczny kontrakt kvm-gpu-1 (v3) jest nadal poprawny i wybiera `gpu-adapter-2`. Brak cichego przekierowania: wersja polityki wynika wyłącznie z pola `polityka` kontraktu. Projekt kontraktu v4 (`.brb-build/6s5a-gpu-profile-r/kontrakt/projekt-1/`) pozostaje ważnym PROJEKTEM v4, ale nie może zostać zatwierdzony. Przyszły kontrakt wykonawczy kvm-gpu-2 musi być kontraktem v5 i nie został teraz wygenerowany.

### 4.2 B-1: semantyka wczesnej tożsamości (v5)

**Wymagane surowe odpowiedzi:** wczesne `query-pci` i `x-query-virtio`.

| Warunek | Decyzja |
|---|---|
| brak pliku, plik nieczytelny lub niezgodny ze skrótem, błąd QMP | NIEKOMPLETNE |
| zapis innego polecenia lub błędny wrapper, odpowiedź niezgodna ze schematem PciInfo / VirtioInfo | ODRZUCONE (fail closed) |
| inny kontroler klasy 0x03xx | ODRZUCONE |
| więcej niż jedno urządzenie 1af4:1050 lub qdev gpu0 | ODRZUCONE |
| klasa ≠ 0x0300 albo qdev ≠ gpu0 | ODRZUCONE |
| `x-query-virtio` bez virtio-gpu | NIEKOMPLETNE |
| więcej niż jeden backend virtio-gpu | ODRZUCONE |
| backend spoza `/machine/peripheral/gpu0/virtio-backend` | ODRZUCONE |

**Wiązanie tożsamości.** Znormalizowana tożsamość wczesna to (bus, slot, funkcja, wendor, urządzenie, klasa, qdev_id). Musi być równa:
- urządzeniu sterownika gościa `g_virtio_devices[dev]` z G0 (bus, slot, funkcja, wendor, urządzenie);
- tożsamości z `query-pci` każdej z 7 obserwacji.

Wczesny backend musi być równy backendowi `x-query-virtio` każdej z 7 obserwacji. Dopasowanie nigdy nie odbywa się po samym wendorze i urządzeniu.

Domena PCI nie występuje w schemacie QMP `PciDeviceInfo` ani w rekordzie gościa, więc tożsamość jej nie obejmuje. Bez zdekodowanego urządzenia sterownika albo kompletu obserwacji wynik to NIEKOMPLETNE.

**Wczesny status VirtIO** jest diagnostyczny. DRIVER_OK nie jest wymagany. Jeśli status jest czytelny, sprawdzane są `device-id == 16` i `broken == false`; `broken == true` daje ODRZUCONE. Wszystkie dotychczasowe kontrole statusu w obserwacjach są bez zmian.

### 4.3 B-2: semantyka czasu (v5, gpu-adapter-3)

Opis we wszystkich tekstach v5 brzmi dokładnie:

> Wczesny zbiór QMP wykonany przed rozpoczęciem oczekiwania adaptera na pierwszy znacznik jądra. Nie stanowi dowodu, że jądro nie rozpoczęło jeszcze wykonywania.

Adapter `gpu-adapter-3` zapisuje `koniec.wczesne_qmp_kontekst`:
- stan COM1 **przed** i **po** wczesnym zbiorze: bajty, `[BRB] 4C skok:`, znacznik jądra `[WEJSCIE64]` / `[ROZRUCH] Wejscie natywne`, liczba linii `[6S5A-G]` i okien, komunikat odmowy BRB, czas monotoniczny;
- kolejność;
- uwagę, że kontekst jest diagnostyczny.

Kontekst nie wpływa na tożsamość:
- obecny znacznik jądra nie unieważnia poprawnej tożsamości (test `test_znacznik_jadra_obecny_nie_uniewaznia`, mutant A10);
- brak znacznika nie jest przedstawiany jako dowód.

Brak samego kontekstu w dossier v5 daje NIEKOMPLETNE, bo jest to niezgodność ze schematem adaptera.

Etap nie dodał `-S`, mechanizmów synchronizacji, punktów kontrolnych jądra ani instrumentacji produkcyjnej.

## 5. S0–S7 po korekcie (v5, `po-korekcie/sondy-v5.json`)

| Sonda | Wymaganie | v5 | Powód |
|---|---|---|---|
| S0 | AKCEPTACJA-TESTOWA | **AKCEPTACJA-TESTOWA** | — |
| S1 | AKCEPTACJA-TESTOWA | **AKCEPTACJA-TESTOWA** | DRIVER_OK nie jest wymagany |
| S2 | ODRZUCONE | **ODRZUCONE** | tożsamość wczesna (0,9,0) ≠ sterownik (0,3,0) i ≠ 7 obserwacji |
| S3 | ODRZUCONE | **ODRZUCONE** | backend `/machine/peripheral-anon/device[0]/…` ≠ gpu0 |
| S4 | NIEKOMPLETNE | **NIEKOMPLETNE** | brak wymaganego backendu virtio-gpu |
| S5 | NIEKOMPLETNE | **NIEKOMPLETNE** | błąd QMP `x-query-virtio` |
| S6 | NIEKOMPLETNE | **NIEKOMPLETNE** | błąd QMP `query-pci` |
| S7 | ODRZUCONE | **ODRZUCONE** | dodatkowy kontroler 1234:1111 |

We wszystkich sondach v5 nie ma tekstu „przed jadrem”, a polityka v5 go nie zawiera.

**Syntetyczna ścieżka pozytywna v5** (`po-korekcie/sciezka-pozytywna-v5.json`):
- 7 obserwacji G0-init…G5R-reinit;
- decyzja AKCEPTACJA-TESTOWA, `natywna` false, G3 i G5 spełnione, 24 spełnione kontrole WCZESNE;
- ten sam przebieg z kontraktem ZATWIERDZONYM w trybie natywnym daje ODRZUCONE: dowody syntetyczne nie są sesją natywną.

## 6. Testy i regresje

Wszystkie przebiegi szły przez uruchamiacz (768M / 1G / swap 0), sekwencyjnie, z pułapką QEMU (`pulapka-qemu/bin`: `qemu-system-x86_64`, `qemu-system-i386`, `qemu-kvm`, `kvm` na początku PATH). Plik `pulapka-qemu/WYWOLANIA` nie powstał.

| Przebieg | Wynik |
|---|---|
| `gpa-aud-r-1` — nowe testy AUD-R | **42/42 OK** |
| `gpa-reg-profile-r-1` — PROFILE-R | **42/42 OK** |
| `gpa-reg-prep-1` — PREP | **40/40 OK** |
| `gpa-reg-adapter-1` — ADAPTER | **49/49 OK** |
| `gpa-reg-final-1` — FINAL | **24/24 OK** |
| `gpa-proba-1` | 42/42 OK, przebieg próbny, oznaczony ZASTĄPIONY (`gpa-proba-1.ZASTAPIONY.txt`) |

Nowe testy obejmują:
- S0–S7;
- duplikat backendu (ta sama i różne ścieżki);
- drugie urządzenie 1af4:1050;
- sprzeczne qdev i gpu0 przypisane innemu urządzeniu;
- poprawne PCI ze sprzecznym VirtIO;
- poprawną tożsamość wczesną ze sprzeczną późniejszą (`query-pci` w G3-potwierdzenie, `x-query-virtio` w G5-reset);
- status broken;
- niepoprawne struktury: `return` nie-lista, wpis bez `path`, plik nieczytelny, zapis innego polecenia, niezgodny skrót;
- brak wczesnego `x-query-virtio` i całego zbioru;
- obecny znacznik jądra i brak znacznika bez twierdzenia o jądrze;
- kolejność i czas;
- brak kontekstu;
- odmowę BRB z v5;
- skróty v3 i v4 oraz historyczny kontrakt v3;
- v4 nadal ocenianą semantyką v4, odrzucenie v4 ZATWIERDZONEJ i jawny kontrakt v5;
- adapter v2 dla kontraktu v5;
- G3 i G5 bez zmian (przedwczesne zwolnienie, brak rzeczywistego statusu resetu);
- odrzucenie dowodów syntetycznych w akceptacji natywnej;
- PROJEKT natywny zablokowany;
- profil polecenia bez zmian i bez `-S`.

### 6.1 Kampania mutacyjna (`mutanty/kampania-1/wynik.json`)

Przebieg bazowy: PRZESZŁA. Wynik: **12/12 WYKRYTY**, 0 przeżyło, 0 nieważnych.

| Mutant | Własność |
|---|---|
| A1 | ignorowanie wczesnego BDF |
| A2 | ignorowanie wczesnej tożsamości VirtIO |
| A3 | akceptacja brakującego lub błędnego VirtIO |
| A4 | akceptacja sprzecznego backendu |
| A5 | akceptacja duplikatów GPU |
| A6 | błędne wymaganie wczesnego DRIVER_OK |
| A7 | dowody niepoprawne strukturalnie traktowane jak brak |
| A8 | ocena v5 semantyką v4 |
| A9 | opcjonalny kontekst COM1 |
| A10 | znacznik jądra unieważnia tożsamość |
| A11 | dopuszczenie v4 ZATWIERDZONEJ |
| A12 | adapter bez kontekstu |

Kampanie historyczne ADAPTER, FINAL i PROFILE-R oraz ich wyniki nie zostały zmienione ani powtórzone. `mutanty_gpu_profile_6s5a.py` ma skrót `bf5749cb…`, a inwentarz `05662da2` jest zgodny.

## 7. Pozostałe wady i ograniczenia

1. **Brak dowodu natywnego.** Wszystko jest syntetyczne (AKCEPTACJA-TESTOWA). Zgodność virtio-vga z GOP BRB nadal nie jest zweryfikowana natywnie. Jeśli BRB odrzuci GOP, decyzja v5 to NIEKOMPLETNE (odmowa rozruchu BRB), a nie porażka GPU.
2. **Domena PCI** nie jest dostępna w QMP ani w rekordzie gościa. Tożsamość jest kompletna w granicach dostępnego schematu.
3. **Czas wczesnego zbioru** pozostaje nieokreślony względem wykonania jądra. Kontekst COM1 jest wyłącznie diagnostyczny i z założenia niczego nie dowodzi.
4. **Wczesny status `broken == true` daje ODRZUCONE.** To nowe, zachowawcze wymaganie v5 do oceny właściciela. Brak DRIVER_OK nie blokuje akceptacji.
5. **Kontrakt wykonawczy kvm-gpu-2 nie istnieje.** Wymaga commita tego etapu i osobnej finalizacji z v5 i `gpu-adapter-3`.
6. **Pierwsza reprodukcja** (`reprodukcja/`) przebiegła bez pułapki QEMU. Druga (`reprodukcja-2/`, eksport commita) przebiegła z pułapką i dała ten sam wynik decyzji.

## 8. Dowody

Katalog `.brb-build/6s5a-gpu-profile-aud-r/` zawiera:
- `historia-przed/`, `historia-po/`;
- `reprodukcja/`, `reprodukcja-2/`;
- `narzedzia-dowodowe/`;
- `pulapka-qemu/`;
- `po-korekcie/`;
- `testy/`;
- `mutanty/`;
- inwentarz `inwentarz-gpu-profile-aud-r.sha256` (pełny SHA-256 podany w przekazaniu).

## 9. Status

**READY FOR COMMIT GPU-PROFILE-AUD-R.**

QEMU launches 0. Native acceptance NOT PERFORMED. Future native execution authorization NOT GRANTED. Production changes NONE. Artifact rebuilds NONE. Fazy 6-S.5a i ZT-12 otwarte. 6-S.5b nierozpoczęta.
