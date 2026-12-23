# Poprawka roboczego uruchamiania BRB (BRB-DEV-WORKFLOW-FIX)

**Stan: POPRAWKA ZAAKCEPTOWANA PRZEZ WŁAŚCICIELA** (2026-12-23). Start do pulpitu potwierdzony w działaniu dla domyślnych 2048 MiB (sekcja 9).

Akceptacja dotyczy ścieżki roboczej w sprawdzonej konfiguracji. Nie jest certyfikacją wydania.

## 1. Repozytorium

| Element | Wartość |
|---|---|
| Gałąź | `integracja/ustawienia-tarcza-brb` |
| HEAD i origin | `6ecc68369e4ec39e413c54f1763a6ab27272ad9b` |
| Drzewo przed pracą | czyste |

## 2. Przyczyna

**`make runuefi-brb` nie podawał modelu CPU. Domyślny model QEMU nie udostępnia RDRAND, a w maszynie nie było też VirtIO-RNG. Jądro nie miało bezpiecznego źródła entropii i celowo zatrzymało start tuż przed utworzeniem Menedżera Okien.**

Ostatnie wiersze obu logów (`brb-dev-34c4c54b4459`, `brb-dev-a4a3d2a49793`):

```text
[DIAG] Boot report saved: /logi/BOOTLOG.TXT
[KERNEL-PANIC] Brak bezpiecznego zrodla entropii (RDRAND albo VirtIO-RNG). Aplikacje BUR v2 wymagaja losowego ukladu ASLR - start zatrzymany (fail-closed).
```

- **Etap:** OVMF, BRB, PMM, VMM, HHDM, sterowniki i system plików zakończyły się poprawnie. Zatrzymanie: `jadro/rdzen/kernel.cpp:3941-3952`, przed `/menedzer_okien.bur`.
- **Warunek:** `jadro/bws/bezpieczenstwo.cpp` wymaga bitu RDRAND w CPUID albo gotowego VirtIO-RNG.
- **Model CPU:** ostrzeżenie QEMU o `svm` i `MAXPHYADDR=40` w logu wskazują na model domyślny. Przyjęta sesja miała `-cpu max` i `MAXPHYADDR=39`. Procesor hosta ma RDRAND.
- **Próba porównawcza:** to samo jądro (`2d768da9…`) z `-cpu max` doszło do pulpitu w `int-walid-1`, również bez VirtIO-RNG.
- **Logo i napis:** `zatrzymaj_start` wyłącza przerwania i zatrzymuje CPU, więc animacja ekranu startowego nie ma kto odświeżać. To wniosek z kodu. Osobnej wady animacji nie stwierdzono.
- **Kod wyjścia 0** oznaczał tylko zamknięcie okna QEMU.

To nie jest wada jądra. Zabezpieczenie zadziałało zgodnie z projektem i pozostaje bez zmian.

## 3. Porównanie z przyjętą sesją

| Element | `int-walid-1` | Ścieżka robocza przed poprawką | Związek z awarią |
|---|---|---|---|
| CPU | `-cpu max` | brak, model domyślny | **przyczyna** |
| Maszyna, HPET | `pc,hpet=on` | domyślna; HPET wykryty i sprawny | brak |
| Zegar | LAPIC, 250 Hz | taki sam | brak |
| Grafika | std VGA, 1280x720 | taka sama | brak |
| Okno | `-display none` | SDL | brak |
| Wejście | PS/2 | PS/2 i VirtIO | brak; urządzenia zgłosiły gotowość |
| Sieć | e1000, odizolowana | brak | brak |
| Dźwięk | HDA bez wyjścia | brak | brak |
| OVMF | CODE i prywatna kopia VARS | te same pliki, prywatna kopia | brak |
| Parametry jądra, `BRB.CFG` | 17 modułów, 2 parametry | takie same | brak |
| Kompilator i flagi | GCC/G++ 13 | takie same | brak |

### Dlaczego skróty ISO są różne

Różni je tylko data. Pakowanie bierze ją z ostatniego commita: `1797213835` w przyjętym ISO, `1797999911` w roboczym.

- Skróty wszystkich źródeł budowy są równe.
- Po rozpakowaniu 41 z 42 plików jest identycznych. Różni się `efi.img`, ale pliki w nim są identyczne.
- Obrazy różnią się 1375 bajtami z 42 825 728.
- Pełna przebudowa w tym zadaniu ponownie dała `879b1cef…`.

Każdy nowy commit zmieni więc skrót ISO przy następnym pakowaniu, nawet bez zmian w systemie.

## 4. Wprowadzone poprawki

| Plik | Zmiana |
|---|---|
| `narzedzia/brb/dev_workflow.py` | `-machine pc,hpet=on -cpu max`; publikacja w katalogu głównym; RAM i limity; kontrola SHA-256 przed startem; ocena startu z konsoli szeregowej |
| `narzedzia/brb/dev_metadata.py` | dozwolona ścieżka publikacji: katalog główny zamiast `.brb-build`; reguły audytu bez zmian |
| `Makefile` | zmienna `RAM` i opis w pomocy |
| `testy/test_brb_dev_workflow.py` | nowe testy offline |

Po zamknięciu QEMU polecenie kończy się błędem, jeśli konsola nie potwierdziła pulpitu albo zawiera awarię jądra. Komunikat podaje przyczynę. Dotyczy to też okna zamkniętego przed końcem startu.

Kodu jądra, BRB i `uruchom_obciazenie.py` nie zmieniono. `.gitignore` obejmuje już ten plik regułą `*.iso`.

## 5. Publikacja ISO

1. `make iso-brb-live` buduje przyrostowo w `.brb-build/local-brb-dev/workflow/budowa`.
2. Kandydat przechodzi kontrole: SHA-256, jądro, EFI, struktura ISO, czcionki i Ustawienia, metadane.
3. Dopiero wtedy jest atomowo przenoszony do `BursztynOS-BRB-Live-DEV.iso` w katalogu głównym.
4. `make runuefi-brb` powtarza kontrole. Tuż przed startem porównuje SHA-256 pliku z wynikiem tej budowy.

- Po nieudanej budowie poprzednie ISO zostaje na dysku, ale nie jest uruchamiane, a komunikat mówi, że jest starsze.
- Uszkodzone ISO jest odrzucane. Trzeba je usunąć i ponowić `make iso-brb-live`.
- Poprzedni plik `.brb-build/local-brb-dev/workflow/BursztynOS-BRB-Live-DEV.iso` pozostał, ale nie jest już używany.
- `make clean` usuwa `*.iso` z katalogu głównego, więc także ten plik. Następna budowa go odtworzy.

## 6. Pamięć maszyny i ochrona hosta

| `RAM` | Wymagane `MemAvailable` | `memory.high` / `memory.max` | Start systemu |
|---|---|---|---|
| 1024 | 2816 MiB | 1792 / 2048 MiB | niepotwierdzony w działaniu |
| 2048 (domyślnie) | 3840 MiB | 2816 / 3072 MiB, bez zmian | potwierdzony w działaniu: `brb-dev-d631411b0287` |
| 4096 | 5888 MiB | 4864 / 5120 MiB | niepotwierdzony w działaniu |

- Wymaganie = RAM + 512 MiB na QEMU + 1280 MiB rezerwy hosta. Zmierzony szczyt całej sesji 2 GiB to 446 MiB w `int-walid-1` i 463 MiB w sesji potwierdzającej.
- Dla 2048 MiB próg spadł z 4096 do 3840 MiB.
- Pamięć jest sprawdzana przed budową, po niej, w uruchamiaczu i tuż przed QEMU.
- Strażnik, jego progi, osobna scope, wyłączność QEMU i limit CPU działają jak dotąd. Strażnik nadal kończy sesję, gdy host ma mniej niż 2048 MiB dłużej niż 3 s. Może więc przerwać maszynę, która zajmie prawie cały swój RAM.
- Ścieżka robocza nie używa już przełącznika `--qemu`, który w uruchamiaczu ustawia tylko stały próg 4096 MiB. Sesje formalne nadal go używają.
- Inne wartości, na przykład `2G`, `512` lub `3072`, są odrzucane.
- `RAM=4096`: jądro zarządza tylko pamięcią poniżej 4 GiB adresów fizycznych. Część RAM leży wyżej i nie będzie użyta. Host ma 7259 MiB, więc ten wariant wymaga zamknięcia większości programów.

## 7. Wyniki

| Próba | Wynik |
|---|---|
| `make iso-brb-live`, pełna budowa GCC/G++ 13 | PASS, 209 s, ISO w katalogu głównym |
| Budowa bez zmian | PASS, bez kompilacji i pakowania, plik nietknięty |
| Prawdziwe ISO z jednym zmienionym bajtem | odrzucone |
| `testy/test_brb_dev_workflow.py` | 19/19 |
| Mutacje usuwające zabezpieczenia | 11/11 wykrytych, próba kontrolna PASS |
| Ocena startu na prawdziwych logach | dwa zawieszone odrzucone, `int-walid-1` i `fpa-prod-1` przyjęte |
| `testy/test_brb_dev_metadata.py` | 24/24 |
| `narzedzia/test_release_metadata.py`, ścisły audyt wydania | 16/16 |
| `make runuefi-grub` | polecenie identyczne z `make runuefi` |

Testy przepływu używają atrap budowy i startu. Obejmują porażkę każdego etapu, polecenie QEMU dla każdego RAM, 16 błędnych wartości i brak pamięci hosta. Pierwszy pomiar mutacji był nieważny, bo kopia testowa nie miała commita. Zachowano go jako `mutacje.NIEWAZNY.txt`.

### Dowody historyczne

- Sześć inwentarzy zamrożonych dowodów, w tym `int-walid-1`, jest zgodnych.
- Główny weryfikator historii daje wynik identyczny jak przed zadaniem: kod 1 przez znaną zmianę `testy/test_virtio_pci.cpp` ze scalenia.
- Inwentarz `historia-dev-przed.sha256` ma 11 niezgodności na 96 wpisów. Wszystkie dotyczą bieżącego katalogu budowy, który zmienia każda budowa. Zapisany stan sprzed zadania pokazuje, że różnice powstały wcześniej, przy budowie z 05:48 po scaleniu.

## 8. Tożsamości

| Artefakt | SHA-256 |
|---|---|
| `BursztynOS-BRB-Live-DEV.iso` | `879b1cef81fa71de1871048265dde5d011d2fa265c7baa04275a17c0e3915ac8` |
| Przyjęte ISO `int-walid-1`, niezmienione | `62c67646d3e109800ae2ba66fbb63f67d2c7363aed91b2c14f92320c1eb81efe` |
| Jądro w obu ISO | `2d768da9f1be3008e581cfe50551cacd27e3df492e203024923e5693f070e5fd` |
| BRB EFI w obu ISO | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` |

## 9. Potwierdzenie w działaniu i decyzja właściciela

Właściciel wykonał `make runuefi-brb` z 2048 MiB (2026-12-23, 06:40:47) i potwierdził poprawny start systemu.

| Element | Wynik |
|---|---|
| Log | `.brb-build/local-brb-dev/workflow/uruchomienia/brb-dev-d631411b0287.obciazenie.log` |
| SHA-256 logu | `2ecac98bb54609e58ae7a48d37579645e0e60bc9b83b1f094ac02f766fbee224` |
| ISO | `879b1cef81fa71de1871048265dde5d011d2fa265c7baa04275a17c0e3915ac8` |
| Kod wyjścia, komunikat | 0, „Start do pulpitu potwierdzony w konsoli szeregowej” |
| Pulpit | `[SYSTEM] Pulpit gotowy.`, `[WM] Initial Desktop ready`; 4,1 s według telemetrii jądra |
| Awarie jądra i błędy aplikacji | brak w logu |
| Procesy | po pulpicie uruchamiane i zamykane, przestrzenie adresowe zwalniane, kwarantanna 0 |
| Wejście | mysz i tablet VirtIO zarejestrowane, ruch wskaźnika odebrany |
| Pamięć hosta | dostępne 4878 MiB przy wymaganych 3840; najmniej w trakcie 4574 MiB |
| Szczyt scope | 463 MiB z 3072, bez zdarzeń limitów i bez alarmów strażnika |

Log nie nazywa otwieranych aplikacji, więc nie dowodzi osobno działania Ustawień ani animacji ekranu startowego w tej konfiguracji.

**Decyzja:** właściciel formalnie akceptuje poprawkę BRB-DEV-WORKFLOW-FIX w sprawdzonej konfiguracji.

`RAM=1024` i `RAM=4096` pozostają niepotwierdzone w działaniu. Ich próby wymagają osobnej decyzji: po jednym uruchomieniu, a dla 4096 co najmniej 5888 MiB dostępnej pamięci hosta.

## 10. Ograniczenia

- Start potwierdza jedno uruchomienie trwające 87 s, tylko dla 2048 MiB.
- Komunikat o zatrzymaniu jądra trafia do konsoli szeregowej, a ekran nadal pokazuje logo. Pokazanie go na ekranie wymaga zmiany jądra i osobnej decyzji.
- Ścieżka robocza nie ma sieci ani dźwięku.
- Na hoście bez RDRAND system nadal się zatrzyma.
- To ISO nie jest wydaniem. Ścisły audyt wydania nadal je odrzuca z powodu dwóch znanych znalezisk GRUB.
- ZT-12 OPEN, Faza 6-S.5b NOT STARTED, pozostałe ograniczenia integracji bez zmian.

## 11. Codzienna praca

```sh
make iso-brb-live            # zbuduj i sprawdź ISO w katalogu głównym
make runuefi-brb             # zbuduj zmiany i uruchom, 2048 MiB
make runuefi-brb RAM=1024    # gdy brakuje pamięci hosta
make runuefi-brb-argv        # tylko pokaż polecenie QEMU
```

`make runuefi-brb` sam buduje zmiany. Zmiana `Makefile` wymusza pełną budowę, około 3,5 minuty.

## 12. Pliki w commicie

```text
Makefile
narzedzia/brb/dev_workflow.py
narzedzia/brb/dev_metadata.py
testy/test_brb_dev_workflow.py
docs/brb/brb-dev-workflow-fix.md
```

Uruchomienia: podczas przygotowania poprawki QEMU 0, KVM 0, TCG 0. Potwierdzenie: jedno uruchomienie QEMU/KVM wykonane przez właściciela.
