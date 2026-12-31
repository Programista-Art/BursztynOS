# BPR: natywna instalacja UEFI na dysku

Data: 2026-12-26. Gałąź `integracja/ustawienia-tarcza-brb`, baza `f84aa4918c8e22eeec46751ca833bee053a4684f`.
Status: **ACCEPTED**. Ręczna walidacja właściciela w maszynie wirtualnej: **19/19 PASS** (rozdział 9). Wyniki z rozdziału 8
pochodzą z testów na hoście. Fizyczny komputer nie był sprawdzany.

## 1. Co się zmienia

| | Do tej pory | Teraz (ISO Live z BPR) |
|---|---|---|
| Program na dysku | GRUB standalone (`installer.efi`) | ten sam BPR, z którego startuje ISO (`installer.brb`) |
| Wybór systemu | skrypt GRUB i `GRUBENV` | `BRB.CFG` na dysku i stan rozruchu w LBA 2046/2047 |
| Jądro na ESP | `JADRO_A.BIN`, `JADRO_B.BIN` i alias `system_operacyjny.bin` | jedno: `JADRO_A.BIN` |
| Kontrola jądra przed startem | brak | SHA-256 zapisany w `BRB.CFG`, liczony przez BPR przy każdym starcie |
| Wybór partycji systemowej | pierwsza kompletna BSP2 | wyłącznie partycja z dysku, z którego wystartował BPR |

Nie powstał drugi program rozruchowy. Obsługa wpisu `rodzaj = zainstalowany`, która istniała w próbnym wariancie Fazy 8-R0,
jest teraz częścią produkcyjnego `brb-x64.efi`.

## 2. Układ dysku

Układ GPT nie zmienił się: sektory 512 B, stan rozruchu w LBA 2046 i 2047, ESP FAT32 512 MiB od LBA 2048, potem BSP2.

| Plik na ESP | Zawartość | Dlaczego tutaj |
|---|---|---|
| `\EFI\BOOT\BOOTX64.EFI` | BPR | standardowa ścieżka zapasowa x86-64, nie wymaga wpisu w NVRAM |
| `\EFI\BURSZTYN\BRB.CFG` | konfiguracja tego dysku | ta sama ścieżka co na ISO |
| `\BOOT\JADRO_A.BIN` | jądro | firmware czyta tylko FAT, a BPR nie ma i nie potrzebuje czytnika BSP2 |

Pojemność ESP jest liczona z rozmiarów plików, zanim instalator cokolwiek zapisze. ESP ma 130 812 klastrów po 4 KiB, czyli
około 511 MiB. Jądro o największym dopuszczalnym rozmiarze (64 MiB) mieści się bez zmiany partycji. Żaden limit nie wzrósł.

## 3. Ładunek w ISO

| Moduł wpisu instalatora | Plik w ISO |
|---|---|
| `installer.brb` | `/BOOT/INSTALLER/BPRX64.EFI`, identyczny z BPR startującym ISO |
| `installer.manifest` | `/BOOT/INSTALLER/MANIFEST.TXT`: rozmiary i SHA-256 BPR oraz jądra |
| `installer.kernel` | `/BOOT/SYSTEM_OPERACYJNY.BIN` |

Manifest powstaje przy pakowaniu ISO, więc jądro nie zależy od skrótu samego siebie. Parser BPR i instalator przyjmują
dokładnie jeden komplet natywny. Komplet niepełny jest odrzucany, a obcy ładunek (`installer.efi`) nie jest używany.

Manifest wykrywa uszkodzenie nośnika i pomyłkę przy budowie. Nie jest podpisem: kto może zmienić ISO, może zmienić też manifest.

## 4. `BRB.CFG` zainstalowanego systemu

Plik zapisuje instalator. Zawiera trzy pozycje, które działają bez ISO: „Uruchom Bursztyn OS”, „Uruchom ponownie”
i „Wyłącz komputer”. Nie ma w nim modułów, instalatora ani systemu Live. Interfejs to `auto`: menu graficzne, a gdy nie jest
dostępne – tekstowe. Plik ma około 700 B przy limicie 16 384 B.

## 5. Skąd wiadomo, który dysk jest właściwy

1. `BRB.CFG` wskazuje GUID dysku, ESP i BSP2. GUID-y nie zależą od kolejności dysków.
2. BPR wymaga, żeby dysk o tym GUID był **dokładnie jeden**, żeby był to dysk, z którego wystartował, i żeby ESP była
   partycją startową. Potem sprawdza GPT, stan rozruchu i SHA-256 jądra.
3. BPR dopisuje do linii poleceń jądra `bursztyn.bsp=<GUID>`. W `BRB.CFG` ten parametr jest niedozwolony.
4. Jądro montuje tylko tę partycję i tylko wtedy, gdy jest jedna i ukończona. Klon, brak partycji albo błędna wartość
   zatrzymuje start z komunikatem.

Skutek uboczny: po podłączeniu wiernej kopii dysku system nie wystartuje, dopóki kopia nie zostanie odłączona.

## 6. Przebieg instalacji

1. Przed potwierdzeniem: komplet modułów, manifest, nagłówki PE i ELF, plan plików, limit 640 plików, pojemność BSP2 i ESP.
2. Po potwierdzeniu, przed pierwszym zapisem: wszystkie źródła, SHA-256 BPR i jądra, tożsamość dysku.
3. Zapis: GPT, BSP2, ESP.
4. Weryfikacja z dysku: BSP2 jak dotąd, a na ESP katalogi, obie kopie FAT, łańcuchy klastrów, każdy bajt trzech plików
   i zgodność GUID-ów w `BRB.CFG` z tablicą partycji. SHA-256 jest liczone ponownie.
5. Dopiero potem znacznik ukończenia BSP2, stan rozruchu i komunikat o sukcesie.

**Przerwana instalacja.** Instalator nie jest transakcyjny i nie przywraca poprzedniej zawartości dysku. Przerwanie po
pierwszym zapisie zostawia dysk nieukończony. Na czystym dysku BPR odmawia wtedy startu, bo nie ma stanu rozruchu. Przy
ponownej instalacji na dysku ze starym, poprawnym stanem BPR może uruchomić jądro, ale jądro odmówi z powodu
nieukończonej BSP2. W obu przypadkach trzeba powtórzyć instalację.

## 7. Ograniczenia

> Dwa punkty niżej opisują stan z dnia tego etapu. Aktualizacje A/B na dysku natywnym dodał `bpr-native-ab-updates.md`, a GRUB z budowy
> i nośnika usunął `bpr-grub-decommission.md`. Obsługi instalacji z GRUB też już nie ma: wymagają instalacji od nowa.

- **Aktualizacje A/B nie działają na dysku natywnym.** BPR odrzuca slot oczekujący i jądro o innym skrócie niż w `BRB.CFG`,
  więc taka aktualizacja zablokowałaby start. System odmawia jej przed pierwszym zapisem. Nową wersję trzeba na razie
  zainstalować od nowa. Dotychczasowe instalacje z GRUB aktualizują się bez zmian.
- **Nie ma Secure Boot.** Skrót jądra leży na tej samej ESP co jądro, więc chroni przed uszkodzeniem, a nie przed kimś, kto może
  zapisywać ESP.
- **Projekt nadal zawiera GRUB:** `make iso`, `iso-brb6`, narzędzia i testy starszych ścieżek działają jak wcześniej. W ISO Live
  jest też plik licencyjny `GRUB-copyright.txt`. Instalacje wykonane wcześniej nie są przenoszone na BPR.
- **S3 i ACPI NVS:** konflikt ACPI NVS przy starcie jest rozwiązany dla sprawdzonej konfiguracji: natywny BPR na OVMF
  z włączonym S3 (rozdział 9). Usypianie i wybudzanie nie były sprawdzane. Starsza ścieżka GRUB zachowuje się jak dotąd.
- Instalacja na fizycznym komputerze nie była sprawdzana.

W^X, NX, SMEP, SMAP, ASLR, wymagania entropii i limity obrazu jądra pozostały bez zmian.

## 8. Wyniki na hoście

ISO: `make -j1 iso-brb-live MUZYKA_W_ISO=0`, 38 709 248 B, bez muzyki.

| Plik | SHA-256 |
|---|---|
| `BursztynOS-BRB-Live-DEV.iso` | `cacee087301f8e25fb59d654332c9f0fdcf4c9b95b58cd65cc718c8550419185` |
| BPR (303 104 B): startowy ISO, `BPRX64.EFI` i na dysku | `7b15f087af2b4b6ed49dee5fa6563dbc2fe764413b98069fe859feb79b6eee17` |
| jądro (9 879 616 B) | `9a11b832975adc66b93447e88e11df1563808af002c4a1615fe117fb9ac9928b` |

| Kontrola | Wynik |
|---|---|
| Walidator ISO, audyt metadanych | PASS; 0 znalezisk (wcześniej dwa wyjątki dla GRUB) |
| Pełny przebieg instalatora na obrazie dysku (`test_instalator_przebieg.py`) | 9 z 9 części, w tym starszy ładunek GRUB |
| Usterki ESP po pierwszym zapisie | 32 przypadki: zawsze błąd, bez znacznika ukończenia i bez stanu rozruchu |
| Gotowy dysk: `fsck.fat`, mtools i produkcyjny kod BPR (`sprawdz_dysk_bpr.cpp`) | PASS |
| Manifest, `BRB.CFG`, zapis i odczyt ESP (`test_bpr_natywny.cpp`) | 4528 sprawdzeń, PASS |
| Wybór dysku przez BPR: program produkcyjny / wariant 8-R0 | 101 701 / 101 648 PASS, 0 FAIL |
| Osłabienia zabezpieczeń wprowadzone celowo | 8 z 8 wykrytych |
| Pozostałe regresje: format dysku, pojemność, aktualizacje, menu, grafika, ISO 9660, konfiguracja, ścieżka robocza | PASS |
| Granica obrazu jądra | PASS, zapas 335 872 B (przed zmianą 352 256 B) |
| Największa ramka stosu | 5536 B przy limicie 6144 B; w kodzie instalacji najwyżej 2240 B |

Pełny przebieg i osłabienia używały plików ISO z poprzedniej budowy i obecnego BPR. Obecne ISO sprawdziły walidatory.
Testy z tej tabeli nie uruchamiały QEMU.

## 9. Ręczna walidacja: 19/19 PASS

Właściciel przeprowadził próbę `proba-20261226-065618` dnia 2026-12-26 (QEMU/KVM, OVMF, 2048 MiB RAM, nowy dysk VirtIO 4 GiB).
`sprawdz` dał `TAK` w każdym z 19 wierszy.

| Etap | Wiersze | Wynik |
|---|---|---|
| `live` | BPR i start do pulpitu bez dysku | 1/1 |
| `instalacja` | źródła sprawdzone przed zapisem; ESP zweryfikowana odczytem; instalacja ukończona | 3/3 |
| zawartość dysku | dokładnie trzy pliki na ESP, identyczne z ISO | 1/1 |
| `dysk` (bez ISO, S3 wyłączone) | BPR z dysku; dysk, ESP i BSP2 jednoznaczne; SHA-256 jądra; montaż BSP2; pulpit; bez GRUB; bez awarii | 7/7 |
| `dysk-s3` (bez ISO, S3 włączone) | te same warunki | 7/7 |

Log etapu `dysk` obejmuje dwa pełne starty do pulpitu; każdy z osobna spełnia 7/7. Pomiędzy nimi system został uruchomiony
ponownie, a w menu BPR wybrano „Wyłącz komputer”, więc działanie tej pozycji też jest potwierdzone.

**ACPI NVS przy włączonym S3.** W mapie firmware było 509 stron ACPI NVS (przy wyłączonym S3: 128). Trzy zakresy leżą tam,
gdzie jądro byłoby załadowane pod adresami z pliku ELF (`0x100000–0xDAE000`):

| Zakres ACPI NVS | Strony |
|---|---|
| `0x00800000–0x00808000` | 8 |
| `0x0080B000–0x0080C000` | 1 |
| `0x00814000–0x00900000` | 236 |
| `0x7FB7F000–0x7FBFF000` | 128 |
| `0x7FF78000–0x80000000` | 136 |

BPR umieścił jądro pod `0x7CD5F000–0x7DA0D000`. Log potwierdza: `zaden wlasny przydzial nie nachodzi na ACPI NVS`,
`ExitBootServices: stan=uslugi-zakonczone`, a potem gotowy pulpit. W ścieżce GRUB ten sam układ kończył się odmową
`OBRAZ_NA_ACPI_NVS` (`r1a-rozdzielenie-adresow.md`, rozdział 12). Wynik dotyczy startu w tej konfiguracji, a nie usypiania,
wybudzania ani dowolnego sprzętu.

**Zgodność artefaktów ze źródłami.** ISO, BPR i jądro próby mają sumy z rozdziału 8. Spośród 2118 plików źródłowych zapisanych
przy budowie ISO 2117 jest identycznych z zatwierdzanym kodem. Różni się tylko test hosta `testy/test_instalator_przebieg.cpp`,
poprawiony po budowie; nie wchodzi on do ISO.

### Jak powtórzyć

Skrypt nie uruchamia QEMU. Tworzy osobny katalog z kopią ISO, nowym pustym dyskiem i prywatnymi zmiennymi UEFI, wypisuje
polecenia i odmawia, gdyby polecenie używało innego pliku. Wymagane jest co najmniej 3840 MiB wolnej pamięci hosta; maszyny należy uruchamiać
po jednej.

```sh
cd ~/Pulpit/Bursztyn/BursztynOS
python3 narzedzia/brb/proba_natywna.py polecenia proba-20261226-065618
python3 narzedzia/brb/proba_natywna.py sprawdz proba-20261226-065618
```

| Krok | Co zrobić |
|---|---|
| `live` | Poczekaj na pulpit i wyłącz maszynę. |
| `instalacja` | W menu BPR wybierz „Instalator Bursztyn OS”, zainstaluj na jedynym dysku, poczekaj na potwierdzenie i wyłącz maszynę. |
| `dysk` | Uruchom ponownie `polecenia`. ISO nie jest podłączone. Sprawdź menu, poczekaj na pulpit i wyłącz maszynę. |
| `dysk-s3` | Uruchom ponownie `polecenia`. To start kopii dysku z domyślnym S3 w OVMF. |

Nową próbę, z osobnym dyskiem, tworzy `proba_natywna.py przygotuj`.

`sprawdz` porównuje pliki na dysku z ISO i szuka w logach dowodów każdego etapu. Wynik jest pozytywny, gdy każdy wiersz ma `TAK`.
Niepowodzenie samego `dysk-s3` oznacza, że konflikt S3 dotyczy też BPR; nie podważa etapu `dysk`.

## 10. Zmienione pliki

Nowe:

- `docs/brb/bpr-native-uefi-installation.md`
- `jadro/gui/rozruch_natywny.h`
- `narzedzia/brb/proba_natywna.py`
- `narzedzia/brb/sprawdz_dysk_bpr.cpp`
- `testy/test_bpr_natywny.cpp`

Zmienione:

- `Makefile`
- `docs/brb/faza-6-pelne-srodowisko-live.md`
- `docs/brb/integracja-instalatora.md`
- `jadro/aktualizacja/aktualizacja.cpp`
- `jadro/fs/storage_format.cpp`
- `jadro/fs/storage_format.h`
- `jadro/gui/instalator.cpp`
- `jadro/gui/instalator.h`
- `jadro/rdzen/kernel.cpp`
- `narzedzia/brb/dev_metadata.py`
- `narzedzia/brb/dev_workflow.py`
- `narzedzia/brb/proba_instalatora.py`
- `narzedzia/brb/proba_konfiguracji.py`
- `narzedzia/brb/waliduj_iso_brb.py`
- `narzedzia/brb/zbuduj_iso_brb6.py`
- `rozruch/brb/uefi/cel_zainstalowany.cpp`
- `rozruch/brb/uefi/cel_zainstalowany.h`
- `rozruch/brb/uefi/program.cpp`
- `rozruch/brb/wspolne/konfiguracja.cpp`
- `rozruch/brb/wspolne/konfiguracja.h`
- `rozruch/brb/wspolne/sha256.h`
- `rozruch/brb/wspolne/zainstalowany.cpp`
- `rozruch/brb/wspolne/zainstalowany.h`
- `sterowniki/magazyn/blokowy.cpp`
- `sterowniki/magazyn/blokowy.h`
- `testy/test_brb_8r0_host.cpp`
- `testy/test_brb_dev_metadata.py`
- `testy/test_brb_dev_workflow.py`
- `testy/test_brb_konfiguracja.cpp`
- `testy/test_instalator_przebieg.cpp`
- `testy/test_instalator_przebieg.py`
- `testy/test_ota_s1_host.cpp`

## 11. Komunikat commita

```
feat(instalator) natywna instalacja BPR na dysku UEFI bez GRUB
```
