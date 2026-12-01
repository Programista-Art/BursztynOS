> Aktualizacja: [etap 4 — utwardzenie i audyt v2](raport-etap4.md). Poniższy raport etapu 3 zachowano historycznie.

# Bursztynowa Tarcza — etap 3, zarządzanie runtime — 1 grudnia 2026

**Zarządzanie czterema obsługiwanymi kategoriami ograniczeń runtime: PASS w opisanych scenariuszach hostowych i rzeczywistym GUI QEMU. Pełna gotowość Tarczy 1.0: PARTIAL. Wydanie produkcyjne: BLOCKED przez niezmieniony audyt metadanych GRUB.** Nie wdrożono trwałej polityki, uwierzytelnienia człowieka ani pełnej izolacji przepływu danych między niezależnymi aplikacjami. Poniższe wyniki zastępują wcześniejszy status blokady modelu lokalnego operatora; wcześniejsze raporty pozostają zapisem historycznym.

## Stan repozytorium i kontynuacja

Praca odbywała się wyłącznie na `feature/tarcza`, początkowy commit `6879a9c7f4f27813b13fb2e44dfc71383387672d`. Przed etapem 3 zastano zmieniony raport oraz nieśledzone dowody weryfikacji pipeline’u. Nie odrzucano tych zmian. [Stan początkowy](dowody/etap3/stan-poczatkowy.json) wskazuje również pełny lokalny inwentarz sum źródeł. Wznowienie sesji `01a22dca-708c-7582-9d0f-18812942b2cb` zastało niezacommitowaną implementację etapu 3 po przerwaniu limitem użycia. Kontynuowano regresje i dokumentację, zachowując istniejący kod.

W chwili wznowienia pozostało około 417 GiB miejsca. Nie tworzono repozytorium, gałęzi ani worktree, nie przełączano gałęzi, nie wykonywano merge, cherry-pick, commit, push, stash, reset lub clean. Początkowy wykaz etapu 3 nie zawiera usuniętego `biblioteki/mbedtls/library/Makefile`; pliku nie odtwarzano. Historyczne usunięcie ze starszych etapów nie zostało przypisane bieżącej implementacji. Pełny końcowy inwentarz, obejmujący także pliki nieśledzone, znajduje się w [inwentarzu](dowody/etap3/inwentarz.json), a wynik kontroli whitespace w [git diff --check](dowody/etap3/git-diff-check.txt).

## Zaimplementowane zachowanie i niezmienniki

- Bit 11 pozostaje inspekcją. Nowy bit 12 `PRAWO_ZARZADZANIE_POLITYKA` wymaga kernelowo zweryfikowanego obrazu Tarczy, właściwej generacji procesu, PZB 3 i chronionej domeny. Sama nazwa, manifest, bit inspekcji lub PZB 3 nie upoważniają do mutacji. Sidecar loadera dotyczy skrótu tego samego bufora obrazu, który został wczytany.
- Zatwierdzony model lokalnego operatora korzysta ze sprzętowego routera wejścia i fokusu. Tożsamość obrazu nie jest uwierzytelnieniem człowieka. Przygotowanie i zatwierdzenie wymagają dwóch świeżych interakcji. Token wiąże operatora, cel PID/generacja/domena, rewizję i dokładną maskę, jest jednorazowy i ma TTL. Stare zdarzenie wyjęte później z kolejki nie jest nowym potwierdzeniem.
- BWS 115 v1 przygotowuje, potwierdza i anuluje mutację/przywrócenie. BWS 113 v2 pokazuje dodatkowe dane domen, zachowując v1. BWS 114 v2 odbiera wiadomość z ograniczającym kontekstem zlecenia, zachowując formaty 70 i 114 v1. BWS 116 kończy tylko własny zakres zlecenia. Pierwszy wolny numer to 117. Szczegółowe rozmiary, statusy i warunki walidacji zawiera [architektura](architektura.md).
- Istniejące domeny PZB pozostają autorytatywne. Maska efektywna to baza AND NOT (własna OR odziedziczona OR domenowa). Potomkowie dziedziczą ograniczenia mimo praw z manifestu, a domena żyje po zakończeniu rodzica. Publiczna mutacja nie zmienia PZB ani bazowego pułapu i nie obejmuje chronionej infrastruktury.
- Cofnięcie sieci zamyka objęte TCP i zwalnia globalny zasób przed publikacją maski. Zajęta operacja lub nieudany cleanup nie daje pozornego sukcesu. Przywrócenie pozwala otworzyć nowe połączenie; stary uchwyt pozostaje nieważny.
- Kontrolki obejmują sieć, ogólny odczyt, ogólny zapis oraz osobną ścieżkę własnych ustawień. Ogólny zapis może nadal pozwalać na zapis prywatnego katalogu; osobne ustawienia mogą nadal pozwalać na niego po cofnięciu ogólnego zapisu. Odebranie obu ścieżek wymaga obu ograniczeń. Zachowano wyjątki czcionek GUI i ochronę obiektów PZB. Nie dodano ACL, osobnych praw tworzenia/usuwania ani zmian BSP2.
- Przekazania argumentów i typowanego schowka plikowego bez protokołu zakończenia tworzą ograniczone rezerwacje. Zmiana maski źródła zwraca ZAJETY do zakończenia całej domeny odbiorcy. Dalsze przekazania przenoszą zależność; śmierć samego odbiorcy przy żyjących potomkach nie wystarcza. Nie zakazuje się globalnie IPC lub SHM.
- Pracownik Husarza odbiera ograniczający kontekst 114 v2 w tej samej domenie. Jądro ponownie sprawdza nadawcę, generację, domenę, epokę, TTL i ograniczenia przy operacji zasobowej. Cofnięcie i późniejsze przywrócenie trwale unieważniają stare zlecenie. Zagnieżdżanie takiego zakresu jest jawnie odrzucane. RAII pracownika kończy zakres także na ścieżkach błędu.
- GUI pokazuje cel, domenę i członków, wymaga potwierdzenia, nie publikuje optymistycznego wyniku i ponownie odczytuje stan jądra. Zamknięcie Tarczy nie usuwa ograniczeń. Przywrócenie usuwa tylko obsługiwaną maskę domenową; nie nadaje brakujących praw bazowych i nie usuwa ochrony obowiązkowej.

Inwentarz usług i punktów egzekwowania, ABI, reguły rezerwacji i ograniczenia gwarancji zapisano w istniejącej [architekturze](architektura.md). Zaktualizowano [instrukcję po polsku](instrukcja.md).

## Macierz weryfikacji etapu 3

| Zachowanie | Status | Dowód i granice |
|---|---|---|
| Autoryzacja zarządzania, odrębna od inspekcji | PASS | Rzeczywisty handler 115 hosta, loader, maski startowe, mutacje autoryzacji; QEMU odrzuca zwykłą aplikację. |
| Walidacja błędnych wskaźników autoryzowanego procesu | PASS | Kontrolowany obraz Tarczy przechodzi zwykłą weryfikację obrazu, następnie wykonuje błędne wskaźniki/wersje 112/113/115. Brak testowego wyjątku w autoryzacji jądra. |
| Domeny, generacje, pułap, potomkowie, wyczerpanie | PASS | Model i rzeczywisty adapter ASan/UBSan, testy rezerwacji/cykli, PID reuse i błędów; QEMU potwierdza odmowę potomka z manifestem. |
| Potwierdzenie, anulowanie, brak optymistycznego GUI | PASS | Testy bramki i GUI hosta, 20 cykli modalnych; rzeczywiste anulowanie i potwierdzanie w QEMU. Próby IPC nie są uznawane za wejście operatora. |
| Zachowana integracja i geometria zwykłej Tarczy | PASS | [Końcowy zwykły obraz](dowody/etap3/gui-zwykly-obraz.txt): pulpit po 19,5 s, start z menu Start i Bezpieczeństwa w Ustawieniach, karty, szerokość 1000 → 855 px, zamknięcie i ponowne otwarcie. |
| Sieć przez rzeczywistą Tarczę | PASS | Aktywne TCP → anulowanie bez zmiany → cofnięcie → odmowa → odzyskanie przez inną domenę → zamknięcie/otwarcie Tarczy → przywrócenie → nowe TCP. Stary uchwyt nieważny. |
| Trzy kontrolki plikowe przez GUI | PASS | Dla każdej: działa → potwierdzone ograniczenie → odmowa rzeczywistego BWS → przywrócenie → dozwolona operacja. Host: 2051 asercji rzeczywistych handlerów. |
| Starsze przekazania do obcej domeny | PASS | QEMU: ZAJETY bez fałszywego cofnięcia; po zakończeniu domeny odbiorcy mutacja skuteczna. Host: potomkowie odbiorcy, dalsze przekazania, cykle i pojemność. |
| Zakolejkowane i odebrane zlecenia 114 v2 | PASS | Rzeczywista kolejka IPC hosta i QEMU: stary zakres nie odzyskuje prawa po przywróceniu domeny; po 116 i nowym zleceniu operacja działa. Host sprawdza także TTL, martwego nadawcę, obcy token i zagnieżdżenie. |
| Zgodność zwykłego Husarza i jego pracownika | PASS | LocalStorage: przeładowanie, współdzielenie między kartami, izolacja origin i trzy ponowne uruchomienia procesu. SessionStorage: oddzielne karty i wygaśnięcie z procesem. [Wynik](dowody/etap3/husarz/result.json) zawiera sumy faktycznie testowanego zwykłego obrazu; brak błędu gościa. |
| Dziennik 112 | PARTIAL | Stałe 64 wpisy, milion odmów hosta, sekwencje i nadpisania; dodano faktyczne gałęzie odmów/zmian. Brak pełnego pokrycia wszystkich historycznych odmów OS, celu mutacji i agregacji w ABI v1. |
| ASan/UBSan i wykrywanie wycieków | PASS w wykonanym zakresie | Brak zgłoszeń w końcowych regresjach. Leak detection włączone dla domen, operatora, adaptera 115, IPC/TCP i GUI; istniejące fixture dziennika/PSF/file-watch pozostawiają je wyłączone. |
| Mutacje | PASS | 12 operator/autoryzacja/zlecenie + 8 domeny/TCP + 4 starsze Tarcza. Każdy mutant kompiluje się i powoduje porażkę testu; błąd kompilacji nie jest wykryciem. |
| Pipeline Gemini | PASS | `make check-tools`, build deweloperski GCC 13, 13 testów systemu budowania; zachowane skanery i izolacja profili. |
| Produkcyjne wydanie | BLOCKED | Sześć znalezisk GRUB w aktualnym obrazie; cztery historyczne rozszerzyły się o dwa moduły BIOS. Nie zmieniono audytu, GRUB ani kryteriów; nie ma akceptacji produkcyjnej. |
| Trwała polityka i uwierzytelnione sesje | NOT RUN | Poza zatwierdzonym zakresem; mechanizmów nie zaimplementowano. |
| Pełna gotowość Tarczy 1.0 i bezpieczeństwo całego OS | PARTIAL | Sukces dotyczy obsługiwanego zarządzania runtime, nie kompletnego produktu lub dowodu braku podatności. |

## QEMU, regresje i odtwarzanie

Kontrolowany przebieg używa QEMU 10.2.1, TCG, jednego CPU, 2048 MiB RAM i OVMF. Podłączane jest tylko deweloperskie ISO readonly; brak dysku produkcyjnego, dokumentów użytkownika lub współdzielonego zapisywalnego VARS. Serwer hosta na localhost otrzymuje wyłącznie syntetyczne dane. Obrazy testowe zawierają zwykłe kontrolowane aplikacje PZB 4. Wariant autoryzowanej Tarczy dodaje wyłącznie próby BWS przed oryginalnym wejściem; cały obraz jest normalnie haszowany przez istniejący build. Nie ma obejścia autoryzacji w jądrze.

`test_tarcza_etap3.py` buduje kontrolowane aplikacje, wykonuje rzeczywiste GUI i w `finally` wymusza regenerację zwykłych blobów oraz `iso-dev`. Nie pozostawia prób w normalnych artefaktach: [porównanie SHA-256](dowody/etap3/zwykle-obrazy-przywrocone.json) potwierdziło bajtową zgodność pięciu zwykłych obrazów aplikacji przed i po kontrolowanym przebiegu. Końcowy wrapper zakończył się kodem 0; wszystkie scenariusze sieci, plików i delegacji przeszły ponownie na bieżącym kodzie. Logi i zrzuty zapisano w [dowodach etapu 3](dowody/etap3/). Przebieg graficzny: [log](dowody/etap3/qemu-etap3.txt), [serial](dowody/etap3/qemu/serial.log), [potwierdzenie przywrócenia](dowody/etap3/qemu/08-przywrocenie-potwierdzenie.png), [ograniczona sieć](dowody/etap3/qemu/06-siec-ograniczona.png), [odczyt](dowody/etap3/qemu/10-odczyt-odmowa.png), [zapis](dowody/etap3/qemu/11-zapis-odmowa.png), [ustawienia](dowody/etap3/qemu/12-ustawienia-odmowa.png), [stare zlecenie](dowody/etap3/qemu/15-stare-zlecenie-nie-odzyskuje-praw.png).

Końcowe regresje obejmują ponadto: politykę startu 74 kontrole, ochronę binariów 140 asercji, ochronę ścieżek 35, ustawienia pulpitu 254, przenoszenie BWS 438, natywne przenoszenie 138, BSP2/storage 10512, usuwanie rekurencyjne 9193, obserwację plików 28 i dzierżawę sieci 7693. Diagnostyka HDA: 241 i 187 kontroli; rzeczywiste BWS 89/90 z modelem HDA: 8 scenariuszy, 2156 kontroli. Testy HDA nie są testami fizycznego sprzętu. Logi zawierają dokładne polecenia i ustawienia sanitizerów.

Podczas wznowienia usunięto dwie przyczyny fałszywych niepowodzeń infrastruktury: test przenoszenia nie dostarczał zastępnika istniejącego walidatora wskaźników po rozszerzeniu schowka; test Husarza otwierał Aktualizacje przez dawne współrzędne pulpitu, a następnie próbował rozpoznać czerwony przycisk na białym pikselu znaku X. Użyto natywnego wyszukiwania Husarza w menu Start i kontroli czerwonego tła przycisku. Nie usunięto sprawdzenia ramki ani kryteriów scenariusza danych przeglądarki. Poprzednie nieudane przebiegi zachowano lokalnie i nie policzono ich jako PASS. Starsze błędy testu file-watch rozwiązano przez dołączenie produkcyjnego walidatora PZB do testów komponentów.

Odtwarzanie z katalogu repozytorium:

```sh
make check-tools
python3 narzedzia/test_build_system.py -v
make -j4 all
make -j4 iso-dev
make test-tarcza-host test-tarcza-ui-host test-pzb-domeny-host test-pzb-fs-host test-pzb-socket-host
make test-pzb-operator-host test-pzb-zarzadzanie-host test-pzb-delegacja-host test-tarcza-zarzadzanie-ui-host
python3 testy/test_pzb_operator_mutacje.py
python3 testy/test_pzb_domeny_mutacje.py
python3 testy/test_tarcza_mutacje.py
python3 testy/test_tarcza_etap3.py
python3 testy/test_tarcza_gui_qemu.py BursztynOS-dev.iso .tarcza-test/etap3/gui-final
python3 testy/test_husarz_qemu.py --iso BursztynOS-dev.iso --javascript-storage-only --output .tarcza-test/etap3/qemu-husarz-acceptance --timeout 720
make test-launch-policy-host test-system-binary-protection-host test-ochrona-sciezek-host
make test-desktop-settings-host test-filesystem-move-host test-recursive-delete-host test-file-watch-host test-network-lease-host test-hda-diag
git diff --check
```

Docelowe CC/CXX i domyślne hostowe GCC/G++: **13.4.0-10ubuntu1, wersja 13.4.0**. Nie przełączano systemowych alternatives ani nie używano innego kompilatora do obrazu OS. Starszy test mutacji Tarczy uruchamia domyślny hostowy `g++`; jego tymczasowe programy nie są obiektami OS. Nie wykonywano pełnego zestawu wszystkich testów repozytorium ani testu fizycznego sprzętu. Nie uruchamiano ponownie produkcyjnego `make iso`; aktualny pełny raport audytu pochodzi z niezmienionej bramki `iso-dev`.

## Koszty i granice gwarancji

Pomiar kontrolowanego obrazu Tarczy w QEMU TCG obejmuje 32 wywołania rzeczywistego BWS 103: suma 271233750 ns, minimum 7947530 ns, maksimum 19916990 ns, średnia około 8,476 ms. Surowe pola znajdują się w [pomiarze](dowody/etap3/qemu/pomiar-103.json). To pojedynczy przebieg bez próbki bazowej, czas obserwowany w gościu obejmujący istniejący pomiar pamięci procesu, nie koszt samej nowej bramki PZB ani wydajność fizycznego sprzętu. Obserwacja odmowy TCP po zatwierdzeniu trwała około 2,074 s (jedna próbka); obejmuje pętlę aplikacji testowej, wejście i odrysowanie, więc nie jest czystą latencją mutacji. Hostowy benchmark miliona wpisów dziennika również nie mierzy syscalla.

W zwykłym obrazie zaobserwowano jedno odświeżenie BWS i modelu GUI: 72177120 ns, około 72,18 ms. Nie obejmuje to pełnego renderowania i nie jest reprezentatywnym rozkładem latencji interfejsu. Pomiar pochodzi z QEMU TCG, nie ze sprzętu fizycznego.

Stałe struktury: domeny/rezerwacje 3728 B, zakresy zleceń 1160 B, bramka operatora 2056 B, dziennik 2072 B. Metadane IPC rosną o 16 B na wiadomość, maksymalnie 8192 B. Brak alokacji, formatowania, zapisu na dysk i sieci w loggerze. Krótkie operacje tabel zachowują kontrakt jednego CPU. Operacje sieci mogą oddawać CPU, więc wymagają dzierżawy i ponownej walidacji po cleanup. SMP wymaga przyszłej synchronizacji tabel, epok, publikacji masek i kolejek; nie wdrażano SMP.

Rezerwacje bez protokołu zakończenia są celowo zachowawcze: wcześniejszy odbiór przez pulpit może uniemożliwiać mutację do zakończenia sesji. Zlecenia 114 v2 dotyczą wspólnej domeny procesów PZB >=4; nie są uniwersalnym upoważnieniem dowolnej usługi uprzywilejowanej. Nie blokuje się danych już odczytanych, wcześniejszej transmisji, wyjątków czcionek ani dobrowolnej współpracy niezależnych aplikacji. Dziennik jest częściowy, może utracić historię przy nadpisywaniu i nie zawiera celu mutacji w ABI v1. Polityka nie przeżywa całej domeny ani restartu.

## Pliki, podsystemy zastrzeżone i integracja

Źródła jądra zmieniono w istniejących `jadro/bws/{bws_api.h,bws_nowoczesne.cpp,bws_nowoczesne.h,pzb.h,pzb_domeny.cpp,pzb_domeny.h,pzb_polityka_api.h,syscalls.cpp,tarcza.h,uruchamianie_polityka.h}` i minimalnie w `jadro/fs/loader.cpp`. Dodano `pzb_operator.h` i `pzb_delegacja.h/.cpp`. Loader rozszerzono tylko o sidecar autoryzacji i kontrolę delegowanych argumentów; nie zmienia to alokacji pamięci, mapowań ani mechanizmu uruchamiania CPU.

GUI: `programy/tarcza/okno.h`, `programy/ustawienia/layout.h`, `programy/husarz/worker.inc`. Makefile rozszerzono o obiekt i testy PZB oraz zależności testów używających produkcyjnych handlerów. Skrypty Gemini, fingerprint toolchainu, reguły kompilatora, rozdział ISO/dysków/VARS i produkcyjny audyt zachowano. Nowe źródła testowe oraz wszystkie modyfikacje i dowody są wymienione indywidualnie w inwentarzu, nie tylko przez diff stat.

[Porównanie sum](dowody/etap3/chronione-i-pipeline.json) z początkiem etapu 3 obejmuje 59 plików chronionych/pipeline’u i nie wykazuje różnic. Kontrola Git nie wskazuje zmian PMM, VMM, HHDM, CR3, tablic stron, mapowań, skryptów linkera, bootloadera, wejścia jądra/przerwań, schedulera, ASLR, NX, W^X, SMEP, SMAP, stack canary ani bazowej izolacji Ring 3. Istniejące user-copy i walidatory są wywoływane, ich implementacji nie edytowano. Układ `proces_t` pozostał bez zmian.

Potencjalne konflikty tekstowe integracji: Makefile, dispatchery BWS, `pzb.h` i loader. Nie deklaruje się braku konfliktów z BRB bez rzeczywistej przyszłej integracji; nie porównywano ani nie scalano tej gałęzi. Artefakty deweloperskie i testowe pozostają oddzielne od produkcyjnego ISO i dysków.

Końcowy commit pozostał `6879a9c7f4f27813b13fb2e44dfc71383387672d`, gałąź `feature/tarcza`. Kod i dokumentacja pozostają niezacommitowane. Nie ma nowych usuniętych plików śledzonych. Pełny [status Git](dowody/etap3/git-status.txt) rozróżnia modyfikacje i nowe pliki, [inwentarz](dowody/etap3/inwentarz.json) podaje ich nazwy i sumy, a [artefakty](dowody/etap3/artefakty.json) zawierają wykaz wygenerowanych obiektów/obrazów. `git diff --check`: PASS, kod 0.

---

# Weryfikacja nowego pipeline’u przed etapem 3 — 1 grudnia 2026

**Pipeline i zachowana inspekcja: PASS w poniższym zakresie. Implementacja etapu 3: BLOCKED — brak treści jego wymagań w dostępnej rozmowie i dokumentacji.** Wysłano prośbę o treść lub ścieżkę; nie utożsamiono polecenia kontynuacji z zatwierdzeniem wcześniejszych otwartych decyzji architektonicznych. Publiczne mutacje polityki pozostają wyłączone. Poniższe wyniki nie oznaczają ukończenia Tarczy 1.0.

Stan początkowy: gałąź `feature/tarcza`, commit `6879a9c7f4f27813b13fb2e44dfc71383387672d`, czyste drzewo, około 417 GiB wolnego miejsca. Zmiany Tarczy są już w commicie `e4c03d1`; pipeline Gemini w bieżącym HEAD. [Stan i sumy plików pipeline’u](dowody/pipeline-2026-12-01/stan-poczatkowy.json). Nie modyfikowano Makefile, skryptów Gemini, README ani dokumentacji budowania. Sumy wszystkich sześciu plików commita Gemini i skanera produkcyjnego pozostały zgodne. Nie zmieniano gałęzi, nie tworzono worktree, nie wykonano commitów ani operacji odrzucających zmiany.

| Kontrola wykonana w tej sesji | Status | Dowód i granice |
|---|---|---|
| `make check-tools` | PASS | Domyślne CC/CXX oraz hostowe GCC/G++ 13.4.0; narzędzia dostępne. |
| `python3 narzedzia/test_build_system.py -v` | PASS | 13/13, w tym odrzucenie niewspieranego kompilatora, starego raportu i błędów ekstrakcji. |
| `make -j4 all` | PASS | Przyrostowy build z domyślnym toolchainem, bez override i bez clean; nie deklaruje pełnej wymuszonej przebudowy w tej sesji. |
| Obiekty docelowe niezgodne z GCC 13 | PASS | Skaner nie znalazł niezgodnych wersji w swoim obsługiwanym zakresie. Nie jest to dowód pochodzenia obiektów bez sekcji `.comment`. |
| `make -j4 iso-dev` | PASS | `BursztynOS-dev.iso`, 662 pliki i pełny raport sześciu znalezisk; to sukces celu deweloperskiego, nie akceptacja wydania. |
| Ścisły audyt tego samego ISO | FAIL — oczekiwane | Oryginalny skaner zwraca 1, sześć znalezisk GRUB. `make iso` nie był uruchamiany ponownie. |
| Regresje hostowe Tarczy i domen | PASS | Pięć celów Make, sześć programów testowych, ASan/UBSan; zakres i leak detection poniżej. |
| Tarcza na nowym ISO w QEMU | PASS | Pulpit, Start, karty, otwarcie z Bezpieczeństwa w Ustawieniach, zmiana rozmiaru, zamknięcie i ponowne otwarcie. Nie jest to nowy test cofnięcia praw w QEMU. |
| Izolacja profili deweloperskich | PASS w kontroli receptur | Dry-run obu celów wskazuje dev ISO i `wirtualny_dysk_dev.img`; osobny `.bursztyn_ovmf_vars_dev.fd` dla pflash. Samych interaktywnych celów run nie uruchamiano. |
| Nowe wymagania etapu 3 i autoryzacja zarządzania | BLOCKED | Nie otrzymano tekstu etapu ani rozstrzygnięcia wcześniejszego pytania o operatora. |

Aktualne znaleziska dotyczą `boot/grub/i386-pc/{gcry_hwfeatures,pubkey}.mod`, `boot/grub/x86_64-efi/{gcry_hwfeatures,pubkey}.mod` oraz dwóch ciągów w `boot/installer/BOOTX64.EFI`. W porównaniu ze starszym raportem czterech znalezisk obecny obraz zawiera dodatkowe dwa wskazania w modułach BIOS. Nie wyłączono skanera, nie zmieniono kryteriów i nie ukryto znalezisk. [Raport dev](dowody/pipeline-2026-12-01/audyt-dev.json), [bezpośredni audyt ścisły](dowody/pipeline-2026-12-01/audyt-scisly.json).

QEMU 10.2.1, TCG, jeden CPU, 2048 MiB RAM, OVMF monolityczne `/usr/share/ovmf/OVMF.fd`. Istniejący harness GUI podłącza wyłącznie `BursztynOS-dev.iso` jako nośnik readonly; nie podłącza dysku produkcyjnego ani deweloperskiego i nie używa zapisywalnego współdzielonego magazynu VARS. Nie zmieniono izolacji Gemini. Dla interaktywnych uruchomień obowiązują nowe cele `make runuefi-dev` i `make run-dev`. [Kontrola](dowody/pipeline-2026-12-01/weryfikacja.json).

Regresje hostowe: dziennik/autoryzacja (milion wpisów), GUI, model domen, rzeczywisty adapter, rzeczywiste handlery plikowe (2035 asercji) oraz TCP/Tapety. ASan/UBSan bez zgłoszeń. Leak detection włączone dla GUI, modelu, adaptera i TCP; wyłączone w istniejącym fixture dziennika i PSF. Test pipeline’u tworzy celowo obiekt GCC 15 w tymczasowym katalogu jako negatywny fixture wykrywania niezgodności; nie włącza go do artefaktów OS i nie stosuje GCC 15 jako fallbacku. [Log hostowy](dowody/pipeline-2026-12-01/regresje-host.txt), [13 testów pipeline’u](dowody/pipeline-2026-12-01/test-build-system.txt).

GUI: pulpit po 17,3 s; pojedyncza obserwacja odświeżenia BWS i modelu 63 676 160 ns, bez renderowania. Nie jest to pełna latencja pojedynczego syscalla ani wynik reprezentatywnego benchmarku. [Log GUI](dowody/pipeline-2026-12-01/gui.txt), [serial](dowody/pipeline-2026-12-01/gui-serial.txt), [aplikacje](dowody/pipeline-2026-12-01/gui-03-aplikacje.png), [maski](dowody/pipeline-2026-12-01/gui-04-uprawnienia.png), [Ustawienia](dowody/pipeline-2026-12-01/gui-08b-bezpieczenstwo.png).

Polecenia odtworzenia:

```sh
make check-tools
python3 narzedzia/test_build_system.py -v
make -j4 all
make -j4 iso-dev
make test-tarcza-host test-tarcza-ui-host test-pzb-domeny-host test-pzb-fs-host test-pzb-socket-host
python3 testy/test_tarcza_gui_qemu.py BursztynOS-dev.iso .tarcza-test/pipeline-2026-12-01/gui
python3 narzedzia/verifyreleasemetadata.py BursztynOS-dev.iso --output .tarcza-test/pipeline-2026-12-01/audyt-scisly.json
```

Ostatnia komenda powinna obecnie zakończyć się kodem 1. Wszystkie nowe budowy/booty tej sesji korzystały z pipeline’u deweloperskiego i nowego obrazu; nie tworzono ręcznie ISO przez grub-mkrescue. PMM, VMM, HHDM, CR3, tablice stron, linker, bootloader i mechanizmy izolacji pozostały bez zmian. Zmieniono wyłącznie niniejszy raport i dodano dowody; wcześniejsze raporty, kod oraz testy zachowano. `git diff --check`: kod 0. Nie wykonano nowych mutacji ani testów egzekwowania w QEMU, ponieważ nie zmieniano kodu polityki.

Poniżej pozostawiono raport poprzedniego etapu. Jego polecenia diagnostycznego ręcznego budowania ISO i stan Git mają znaczenie historyczne; przy dalszych pracach obowiązuje pipeline deweloperski opisany powyżej.

---

# Bursztynowa Tarcza — etap drugi rozwoju

**Wynik: PARTIAL. Domeny Ograniczeń PZB działają w jądrze, lecz publiczne zarządzanie polityką pozostaje BLOCKED.** Nie zatwierdzono modelu autoryzacji człowieka i nie zamknięto wszystkich dróg delegowania przez pulpit/usługi. Nie dodano bitu zarządzania ani pozornych przełączników. Inspekcja i wcześniejsze integracje pozostały działające. Pełny cel wersji 1.0 nie został osiągnięty.

## Zweryfikowany stan początkowy i Git

Gałąź `feature/tarcza`, commit `ba62305cb9f65027736c1264fcd281fd59cd98a2`, około 420 GiB wolnego miejsca. Zastano cały niezacommitowany etap pierwszy: 17 zmienionych plików śledzonych oraz usunięty `biblioteki/mbedtls/library/Makefile`, a także nieśledzone źródła, dokumentację, ikonę i testy. Poprzedni raport przeczytano; zachowano go niżej jako zapis historyczny. Początkowa statystyka: 18 plików, 147 dodanych i 320 usuniętych linii, bez plików nieśledzonych.

Przed implementacją zapisano [inwentarz początkowy z SHA-256](dowody/etap2/stan-poczatkowy.json). Obejmuje pliki śledzone oraz nieignorowane pliki nieśledzone, również początkowe dokumenty i obrazy. Ignorowane artefakty budowania są oddzielnie zinwentaryzowane końcowo; ich początkowych sum wszystkich nie utrwalono. Nie traktuje się ich jako zweryfikowanej kopii początkowej.

Nie zmieniano gałęzi, nie tworzono repozytorium lub worktree, nie wykonywano merge, cherry-pick, commitów, push, stash ani reset. Zastane usunięcie mbedTLS zachowano. `make clean` nie był używany. Testy izolowane zapisują dane w `.tarcza-test/etap2`, nie w zastanym `.bws-test` i nie na dyskach użytkownika.

## Odtworzone zachowania i model zagrożeń

1. **Fakt QEMU:** rodzic bez PRAWO_SIEC uruchamia dziecko z siecią z manifestu; wnuk z osobnego manifestu może tworzyć plik. Test przechodzi przez prawdziwe BWS 10 i loader, a nie sam OR w pomocniku. Końcowe AND i kontrola metadanych BUR nie usuwają praw nadanych do maski przez manifest. To istniejąca semantyka praw bazowych, nie dowód obejścia cofnięcia, którego wcześniej nie było. [Pierwszy przebieg](dowody/etap2/baseline-dziedziczenie.txt).
2. **Fakt QEMU po rozszerzeniu:** przy jawnej masce domeny dziecko i wnuk otrzymują odmowę sieci i wskazanych operacji plikowych mimo tych samych manifestów. Brak masek zachowuje bazowe nadawanie praw. [Domeny i IPC](dowody/etap2/domeny-qemu-ipc.txt), [zgodność bez ograniczeń](dowody/etap2/zgodnosc-qemu.txt).
3. **Fakt QEMU:** otwarte TCP zostaje odłączone przy zastosowaniu maski w kontrolowanym fixture; wysyłka i odczyt pliku po cofnięciu są odrzucane. Niezależny proces odzyskuje gniazdo globalne. Serwer localhost odbiera tylko syntetyczny tekst „przed”. [Test runtime](dowody/etap2/runtime-final.txt), [serial](dowody/etap2/runtime-serial.txt).
4. **Fakt źródłowy i test:** dawny SocketStan miał PID i generację uchwytu, nie generację procesu. Dodano generację procesu; testy rzeczywistego BWS odrzucają stary uchwyt i cofnięcie skierowane do innej generacji.
5. **Fakt QEMU:** kolejka IPC zachowuje pierwotną generację nadawcy; po jego zakończeniu odbiorca BWS 114 widzi nieaktualny kontekst i prawa 0. Ponowne użycie PID/domeny i stan „nieżywy” sprawdzają testy modelu. Nie przedstawia się tego jako pełnego testu wyścigów PID reuse w QEMU.

Ograniczenia bezpośrednie dotyczą przyszłych operacji zasobowych BWS i członków domeny. Nie usuwają danych już odczytanych do pamięci. Świadoma współpraca niezależnych aplikacji przez IPC/SHM/schowek pozostaje możliwa. Uwierzytelniony nadawca nie zapobiega dobrowolnemu proxy. Confused deputy wymaga zaufanego serwisu przyjmującego żądanie, które wykonuje z cudzym autorytetem; nie uznano samej możliwości wysłania bajtów za dowód takiej podatności.

Mediację implementują wspólny loader, bramka przekazania argumentu istniejącej instancji oraz wskazane operacje kernelowego endpointu Tapet. Pełna mediacja dowolnych serwerów, zagnieżdżone delegowanie i przenoszenie oryginalnego kontekstu przez popupy/pulpit nie są zamkniętą gwarancją. Kod Husarza sprawdza nonce; nie twierdzi się bez testu, że dowolny obcy proces może go praktycznie ominąć. Nie wprowadzono globalnej blokady IPC ani SHM.

## Decyzje i wykonana implementacja

- Zachowano wszystkie poziomy PZB i układ `proces_t`. Dodano tabelę 16 slotów polityki i 16 domen, 1032 B, bez dynamicznych alokacji. ID domen nie jest ponownie używane; wyczerpanie licznika powoduje odmowę. Generacje procesu pochodzą z istniejącego schedulera.
- Każdy proces zachowuje bazę z istniejącego BWS/loadera. Efektywne = baza AND NOT (własne OR odziedziczone OR domenowe). Efektywna maska jest publikowana w dotychczasowym polu procesu; istniejące kontrole pozostają autorytatywne. Maska nie podnosi PZB i nie omija reguł obiektowych.
- Zwykłe uruchomienia, także systemowych dzieci, dziedziczą domenę. Menedżer okien tworzy niezależne domeny startowanych aplikacji; nie umieszczono wszystkich w jednej. Przekazywanie argumentu między różnymi domenami jest odrzucane, gdy inicjator ma jawne ograniczenia.
- Polityka powstaje przed runnable; istniejące wyjście/cleanup i zwolnienie rezerwacji usuwają członkostwo. Żyjący potomkowie utrzymują domenę po usunięciu rodzica. Stan schedulera i jego mechanizmy przełączania nie zostały zmienione.
- Prywatny adapter domeny obsługuje maski sieci, odczytu, ogólnego zapisu i własnych ustawień. Maski własne procesu istnieją w modelu testowym, ale nie mają publicznego adaptera mutacji. Modelowe przywrócenie domeny usuwa jej maskę, zachowując bazowy pułap i odziedziczone ograniczenia.
- Sieć może oddawać CPU. Zajęta operacja powoduje odmowę zmiany, nie sukces oczekujący w tle. Dla gniazda sprawdza się PID/generację, odłącza uchwyt pod dzierżawą transportu, wykonuje protokołowy close, ponownie sprawdza cel i dopiero publikuje maski. Nie można cofnąć wcześniejszej transmisji.
- BWS 83 pozwala właścicielowi zamknąć zasób bez prawa sieci. Cleanup jądra nie wymaga tego prawa. Dzierżawa i procesowe generacje zapobiegają zamknięciu cudzej lub nowej sesji.
- Ogólny zapis i prywatne ustawienia pozostają odrębnymi prawami. Test pokazuje, że odebranie pierwszego nie wyłącza drugiego. Wyjątki czcionek GUI pozostawiono; nie oferuje się blokady „wszystkich odczytów”. Brak publicznych trwałych deskryptorów plików w analizowanym ABI; operacje są ścieżkowe.
- Kernelowy endpoint Tapet zachowuje dotychczasowe zachowanie bez jawnych masek, ale blokuje wskazane operacje trwałej zmiany przy jawnej masce zapisu oraz dostęp przy masce odczytu. Pozostałe usługi wymagają dalszej weryfikacji.
- Zachowano BWS 112, 64 wpisy, wersję 1 i format 2064 B. Dodano kategorie faktycznie instrumentowanych decyzji plikowych, ochrony zasobów, jawnego ograniczenia, delegowania i wewnętrznej zmiany polityki. Nie wywodzi się odmowy z dowolnego niepowodzenia syscalla. Nie ma agregacji; nadpisania są widoczne. Pełne pokrycie pozostaje częściowe.
- BWS 113 to inspekcja domen: stały bufor 1040 B, wersja 1, bit 11 i PZB <=3. BWS 114 to wersjonowany odbiór IPC z metadanymi nadawcy: 576 B. Stary BWS 70 nadal zwraca 544 B. Nowe metadane nie są tokenem delegacji. Pierwszy wolny numer: 115.
- W GUI dodano bazowe/efektywne maski, maski domeny i procesów, nazwę/PID/generację/domenę wyboru, czytelne jednostki czasu CPU, nowe opisy zdarzeń i filtry. Dodano osobną sekcję Bezpieczeństwo w Ustawieniach, zachowując wcześniejszy przycisk System.

Szczegóły ABI, punktu skuteczności, życia domen, threat modelu i propozycji mediacji: [architektura](architektura.md). Nie dodano trwałej polityki ani zmian BSP2.

## Autoryzacja zarządzania i decyzja właściciela

**BLOCKED.** W analizowanym systemie brak autorytatywnej, uwierzytelnionej sesji administratora. Istniejący SHA-256 ustala tożsamość wykonywalnego obrazu. Nie uwierzytelnia człowieka. Bit inspekcji 11 nie daje mutacji; nie dodano bitu zarządzania i nie rozszerzono masek innych aplikacji. BWS 113 informuje o braku dostępnego zarządzania.

Do zatwierdzenia jest konkretny wariant: lokalny operator zaufanej sesji GUI, zweryfikowana Tarcza, osobne kernelowe prawo zarządzania i potwierdzanie rozszerzenia dostępu. Każda osoba mogąca obsługiwać taką sesję byłaby operatorem — nie należy nazywać tego uwierzytelnieniem administratora. Alternatywy: pozostawić inspekcję do projektu sesji lub zaprojektować ograniczone upoważnienia po potwierdzeniu przez zaufany pulpit. Pytanie skierowano do właściciela; brak odpowiedzi nie jest autoryzacją. Nie wdrożono bazy haseł ani nowego systemu kont.

Ponadto przed publicznymi kontrolkami należy zamknąć pochodzenie delegowanych akcji pulpitu i pozostałe wskazane serwisy. Propozycja ograniczonych endpointów/kontekstów z ponowną walidacją jest w architekturze; nie zaimplementowano ukrytej blokady wszystkich wiadomości.

## Macierz weryfikacji etapu drugiego

| Gwarancja | Status | Zakres dowodu |
|---|---|---|
| Zachowana inspekcja i GUI | PASS | Host, leak detection, QEMU Start/System/Bezpieczeństwo, karty, rozmiar i ponowne otwarcie. |
| Domeny w jądrze | PARTIAL | Model/lifecycle/egzekwowanie prywatnego adaptera działają; brak publicznej autoryzowanej mutacji i pełnej mediacji. |
| Rozdzielenie bazowych i efektywnych masek | PASS | Rzeczywisty loader, host, inspekcja BWS 113. Deklaracja manifestu nie jest eksportowana jako pełny osobny rekord. |
| Trzy generacje procesów i manifest | PASS | QEMU: kontrolowany rodzic, dziecko i wnuk; maska domeny nie znika przy ponownym nadaniu bazy z manifestu. |
| Istniejący członkowie domeny po zmianie | PASS | Host i kontrolowany runtime QEMU: TCP oraz odczyt przed/po. |
| Śmierć rodzica i ponowne użycie PID | PARTIAL | Host sprawdza usunięcie rodzica i nowy PID/generację bez uwolnienia potomków. QEMU potwierdza martwy kontekst IPC; nie jest to pełny deterministyczny test wszystkich kolejności schedulera. |
| Życie domen i brak ponownego użycia ID | PASS | Bounded model, 10 000 cykli recyklingu, mutacje. |
| Publiczna autoryzacja operatora i osobny bit zarządzania | BLOCKED | Wymagana decyzja właściciela; nie dodano mutacji ani bitu. |
| Publiczne przywracanie domyślnych praw | BLOCKED | Modelowe przywrócenie testowane hostowo, publiczne API niedostępne. |
| Bezpośrednie operacje plikowe | PARTIAL | Host: 2035 asercji rzeczywistych handlerów i RAM PSF; QEMU: odczyt i tworzenie. Nie wszystkie interfejsy przeszły pozytywny i negatywny scenariusz QEMU. |
| Prywatne ustawienia a ogólny zapis | PASS | Host potwierdza różnicę oraz maskę obu praw. |
| Cofnięcie aktywnego TCP | PASS | Kontrolowany QEMU, localhost: dane przed, odmowa po, inny proces odzyskuje zasób. To adapter jądra, nie publiczna kontrolka. |
| Cleanup a PID/generacja i brak prawa sieci | PASS | Rzeczywisty kod BWS w host fixture oraz mutacje. |
| Zmiana podczas zajętej operacji sieciowej | PARTIAL | Busy odmówione w adapterze i testach; brak QEMU wszystkich faz DNS/HTTP/HTTPS/timeout. |
| Nowe metadane IPC i zmarły nadawca | PASS | Rzeczywista kolejka QEMU i testy modelu. Metadane nie nadają autorytetu. |
| Pełna mediacja/nested delegation/usługi pulpitu | BLOCKED | Wymagany kontrakt inicjatora i migracja konkretnych serwisów; nie ogłoszono pełnej izolacji informacji. |
| Przekazywanie argumentu obcej instancji | PARTIAL | Bramka jądra i test modelu; brak pełnego QEMU wszystkich GUI wyzwalaczy. |
| Kernelowy endpoint Tapet | PARTIAL | Rzeczywista bramka IPC testowana z mockiem wykonawcy; brak QEMU wszystkich operacji endpointu. |
| Autoryzowane błędne wskaźniki BWS 112 | PASS | QEMU: poprawny bufor, NULL, kernel, niezmapowany, readonly TEXT, zbyt krótki, granica, przekroczenie mapowania heap, zła wersja. |
| Unauthorized BWS 112/113 | PASS | Istniejący QEMU abuse, rzeczywiste ścieżki odmowy. |
| Nowy log i odporność na zalew | PARTIAL | Bounded 64, host 2000 odmów plikowych oraz milion wpisów; wcześniejsze 10 000 odmów BWS zachowane. Brak agregacji i pełnego pokrycia usług. |
| Trwała polityka | NOT RUN | Nie istnieje i nie jest deklarowana. |
| GCC 13 build jądra | PASS | Bezpieczna wymuszona przebudowa CC/CXX 13.4.0 i późniejsze przebudowy zmienionych zależności. |
| Produkcyjne ISO | FAIL | Niezmieniony audit metadanych: cztery wskazania GRUB. |
| Pochodzenie problemu GRUB | PASS | Pakiety systemowe i minimalny standalone bez Tarczy dają te same cztery wskazania. |
| Podsystemy zastrzeżone | PASS | Brak zmian źródeł pamięci/architektury/schedulera/skryptów i brak BRB. Loader zmienia wyłącznie warstwę polityki. |
| Pełny następny kamień milowy | FAIL | Publiczne zarządzanie i wymagane gwarancje delegowania pozostają zablokowane. |

## Testy, sanitizery i niepowodzenia

Nowy model i rzeczywisty adapter: ASan/UBSan, leak detection włączone. Hostowy BWS TCP i endpoint Tapet: ASan/UBSan, leak detection włączone. GUI hostowe: leak detection włączone, test ukończony. Handler FS: 2035 asercji, ASan/UBSan; leak detection wyłączone w fixture PSF. Istniejące testy: Menedżer zadań 1805 sprawdzeń, binaria systemowe 140 asercji, polityka startu 68 kontroli, ścieżki 35 kontroli, transport sieciowy 7693 kontroli, file-watch 28/28. Regresje HDA: diagnostyka 241 i izolacja BWS 185 testów; Zasobnik: 1468 sprawdzeń z leak detection. [HDA](dowody/etap2/hda-regresja.txt), [Zasobnik](dowody/etap2/zasobnik-regresja.txt). Nie uruchomiono wszystkich testów projektu ani wszystkich scenariuszy QEMU. Asercje pierwszego wolnego numeru w testach ABI rozszerzono o 112, 113, 114 i 115, zachowując istniejące numery HDA i Zasobnika; nie usuwano kontroli.

Osiem nowych mutacji wykrytych asercjami: pominięcie maski domeny, generacji procesu, ponowne użycie ID domeny, rozszerzenie ponad bazę, przyjęcie starego kontekstu, pominięcie generacji właściciela przy TCP cleanup, przyjęcie uchwytu innej generacji oraz zmiana podczas busy. Kompilacja mutanta musi się udać; nie traktuje się błędu kompilacji jako sukcesu testu. [Log mutacji](dowody/etap2/mutacje-koncowe.txt).

Niepowodzenia podczas pracy: nowy test FS początkowo wykonał kernelowe CLI w procesie hosta, ponieważ używał PID >0. Poprawiono fixture przez istniejący tryb hostowy rozliczania I/O, bez zmiany kodu ochrony i bez usunięcia asercji. Pierwsza kompilacja rozszerzonego nagłówka miała błędne położenie deklaracji; poprawiono je. Powtórzenie harnessu QEMU ujawniło odczyt starego serial logu przed startem nowej VM; test serwera wykrył brak nowych danych. Harness teraz zeruje log przed każdym uruchomieniem; odnowiony przebieg przeszedł na świeżym logu. Te błędy testowego wdrożenia nie zostały ukryte jako PASS.

Ostatnia poprawka metadanych IPC jawnie odrzuca stan KONCZACY/Pusty i niezgodną generację schedulera, nawet zanim cleanup usunie slot domeny. Model testuje flagę nieżywego procesu. Nie utożsamia się testów hosta z dowodem wszystkich wyścigów systemu.

## Narzędzia i build

Host Ubuntu 26.04.1 LTS. Wszystkie cztery wymagane kompilatory: Ubuntu GCC/G++ 13.4.0-10ubuntu1. Prefix `x86_64-linux-gnu-` zachowany. Binutils 2.46, QEMU 10.2.1, OVMF z pakietu 2025.11-3ubuntu7.3, Python 3.14.3, Pillow 12.1.1. [Pełne wersje](dowody/etap2/narzedzia.json).

Wymuszono `make -B -j4 all CC=x86_64-linux-gnu-gcc-13 CXX=x86_64-linux-gnu-g++-13`, a dalsze targety używają tych samych override. Hostowe receptury otrzymały HOST_CC=gcc-13 i HOST_CXX=g++-13 zamiast bezpośrednich ogólnych nazw. Istniejący harness QEMU BWS kompiluje teraz jawnie G++ 13. Obserwator GUI nadal używa hostowego `g++`, który zweryfikowano jako 13.4.0; nie jest targetem OS. Nie używano GCC 15/14/Clanga jako fallback w tym etapie, nie zmieniano alternatives ani symlinków.

Ostrzeżenia kompilacji zachowano w pełnych logach. Obejmują m.in. istniejące misleading-indentation w BursztynUI i warunkowe mieszanie enum/int. Nie zmieniano flag bezpieczeństwa, stack protectora, kontroli linkera lub audytu metadanych. Bezpośrednia kompilacja plików C mbedTLS przez główny Makefile działa mimo zastanego usunięcia jego podrzędnego Makefile. Nie przywrócono pliku.

Brak systemowo zainstalowanego xorriso nie wymagał instalacji: wykorzystano istniejące lokalne narzędzie z poprzedniego etapu, porównane z metadanymi SHA-256 pakietów apt. Nie wykonywano instalacji uprzywilejowanych, dodawania repozytoriów ani zmian globalnej konfiguracji.

## Produkcyjne ISO i baseline

Receptura produkcyjna dla osobnego celu `.tarcza-test/etap2/production.iso` kończy się kodem Make 2. verifyreleasemetadata.py zgłasza `Release audit: 352 files, 4 findings`; Make usuwa niepoprawny cel. Kryteriów nie zmieniono.

Reguła PATH w narzedzia/verifyreleasemetadata.py dopasowuje między innymi `/(home|workspace|build|src|tmp|mnt)/...`. Systemowe `/usr/lib/grub/x86_64-efi/gcry_hwfeatures.mod` i `pubkey.mod` zawierają odpowiednio `/src/hwfeatures.c` i `/src/sexp.c`. Te ciągi są także w obrazie BOOTX64.EFI z grub-mkstandalone. Minimalny baseline zawierający dwa moduły i ten obraz, bez jądra i Tarczy, daje **3 pliki / 4 findings**. Pakiet przeszedł `dpkg -V grub-efi-amd64-bin`.

To reprodukcja przyczyny niezależna od Tarczy i bieżących zmian; nie jest pełną przebudową całego commita bazowego. Nie tworzono innego repozytorium/checkout/worktree. Naprawa wymaga działania po stronie dostarczanego GRUB albo oddzielnej decyzji o polityce wydania; nie modyfikowano bootloadera ani nie osłabiono reguły. Diagnostyczne ISO służy wyłącznie testom i nie jest udanym wydaniem produkcyjnym. [Baseline audytu](dowody/etap2/grub-baseline-audit.json), [pochodzenie modułów](dowody/etap2/grub-pochodzenie.json).

## Pomiary

BWS 103: 16 autoryzowanych rzeczywistych wywołań w QEMU; przykładowy przebieg 47 335 840 ns łącznie, około 2,96 ms/wywołanie ([serial](dowody/etap2/runtime-serial.txt)), z narzutem dwóch odczytów zegara. Pomiar wykonano podczas rozruchu kontrolowanej konfiguracji, nie na sprzęcie fizycznym i bez pełnej analizy rozkładu.

Tarcza: czas BWS + aktualizacji modelu, bez renderowania, mierzony między dwoma BWS 60. Ostatni przebieg: 47 691 890 ns przy jednej próbce ([log GUI](dowody/etap2/gui-final.txt)); wcześniejsze przebiegi dały 8 137 240 ns i 2 597 760 ns. Różnice pokazują wpływ rozruchu i obciążenia hosta. Nie jest to procent CPU, czyste opóźnienie syscalla ani gwarancja najgorszego czasu UI. Pętla odświeża około raz na sekundę; osobno QEMU sprawdził interakcje i zmianę rozmiaru. Hostowy benchmark dziennika z etapu pierwszego nie został przedstawiony jako pomiar pełnego BWS.

Pamięć: tabela domen 1032 B; bufor inspekcji 1040 B w jądrze; wiadomość IPC zwiększona wewnętrznie o 16 B, co daje najwyżej 8192 B dodatkowo przy wszystkich 32 kolejkach po 16 wpisów. Limity kolejek pozostają istniejące. Gorące kontrole praw nadal odczytują maskę procesu O(1); publikacja domeny i inspekcja mają ściśle ograniczone pętle.

## Reprodukcja

```sh
git branch --show-current
git status --short
gcc-13 --version
g++-13 --version
x86_64-linux-gnu-gcc-13 --version
x86_64-linux-gnu-g++-13 --version
make -B -j4 all CC=x86_64-linux-gnu-gcc-13 CXX=x86_64-linux-gnu-g++-13
make test-pzb-domeny-host test-pzb-fs-host test-pzb-socket-host
make test-tarcza-host test-tarcza-ui-host test-system-binary-protection-host test-launch-policy-host
make test-menedzer-zadan-host test-ochrona-sciezek-host test-network-lease-host test-file-watch-host
make test-hda-diag test-zasobnik-host
python3 testy/test_pzb_domeny_mutacje.py
export PATH="$PWD/.tarcza-test/tools/root/usr/bin:$PATH"
export LD_LIBRARY_PATH="$PWD/.tarcza-test/tools/root/usr/lib/x86_64-linux-gnu"
make -j4 iso ISO=.tarcza-test/etap2/production.iso CC=x86_64-linux-gnu-gcc-13 CXX=x86_64-linux-gnu-g++-13
```

Ostatnia komenda odtwarza FAIL audytu. Po niej wyłącznie do testów:

```sh
grub-mkrescue -o .tarcza-test/etap2/gui-diagnostic.iso isodir --xorriso=xorriso
python3 testy/test_pzb_dziedziczenie_qemu.py
python3 testy/test_pzb_dziedziczenie_qemu.py --restricted
python3 testy/test_pzb_dziedziczenie_qemu.py --runtime
python3 testy/test_tarcza_gui_qemu.py .tarcza-test/etap2/gui-diagnostic.iso .tarcza-test/etap2/gui-final
python3 -c 'import sys; sys.path.insert(0,"testy"); import test_bws_abuse_qemu as t; t.BWS_DIR=t.ROOT/".tarcza-test/etap2/bws-regresja"; t.main()'
git diff --check
git diff --stat
```

Dokładna minimalna reprodukcja audytu GRUB (oczekiwany kod 1):

```sh
mkdir -p .tarcza-test/etap2/baseline-grub/boot/grub/x86_64-efi .tarcza-test/etap2/baseline-grub/boot/installer
cp /usr/lib/grub/x86_64-efi/gcry_hwfeatures.mod /usr/lib/grub/x86_64-efi/pubkey.mod .tarcza-test/etap2/baseline-grub/boot/grub/x86_64-efi/
grub-mkstandalone -O x86_64-efi --locales="" --fonts="" --modules="part_gpt fat loadenv test normal multiboot2 configfile search search_fs_file all_video gfxterm" -o .tarcza-test/etap2/baseline-grub/boot/installer/BOOTX64.EFI "boot/grub/grub.cfg=narzedzia/instalator/grub-embedded.cfg"
python3 narzedzia/verifyreleasemetadata.py .tarcza-test/etap2/baseline-grub --output .tarcza-test/etap2/baseline-powtorzenie.json
dpkg -V grub-efi-amd64-bin
```

Baseline GRUB używa niezmienionej receptury `grub-mkstandalone -O x86_64-efi --locales="" --fonts="" --modules="part_gpt fat loadenv test normal multiboot2 configfile search search_fs_file all_video gfxterm" ... "boot/grub/grub.cfg=narzedzia/instalator/grub-embedded.cfg"`, dwóch modułów skopiowanych z `/usr/lib/grub/x86_64-efi/` i niezmienionego skanera. Fixture domeny jest linkowany przez `--wrap` tylko do testowych kerneli; nie jest częścią produkcyjnego OBJS. Testy nie podłączają istniejących dysków użytkownika.

## Pliki i granice BRB

Pełna lista plików zmodyfikowanych, usuniętych i nieśledzonych, wraz z SHA-256, jest w [inwentarzu końcowym](dowody/etap2/inwentarz-koncowy.json). Lista ignorowanych artefaktów jest [osobnym skompresowanym wykazem metadanych](dowody/etap2/ignorowane.jsonl.gz) (bez sum wielkich obrazów); `git diff --stat` nie jest pełnym inwentarzem.

Nowy kod jądra: pzb_domeny.h/.cpp i pzb_polityka_api.h. Rozszerzenia loader.cpp i bws_nowoczesne.cpp dotyczą polityki/lifecycle/IPC/gniazda. Scheduler.cpp, PMM, VMM, HHDM, CR3, konstrukcja tablic stron, mapowania, kod bootloadera, wszystkie skrypty linkera, ASLR, NX, W^X, SMEP, SMAP, stack canary i implementacje user-copy pozostały bez zmian źródłowych. Nie modyfikowano Husarza ani IDT dla zgodności z kompilatorem.

Potencjalne konflikty tekstowe BRB: Makefile, loader.cpp, syscalls.cpp, bws_nowoczesne.cpp oraz pliki integracji kernel.cpp. Nie porównywano ani nie łączono gałęzi BRB. Nowe dane są poza proces_t, a ograniczenia nie zmieniają mechanizmów mapowania. [Kontrola podsystemów zastrzeżonych](dowody/etap2/podsystemy-zastrzezone.txt).

Końcowy commit pozostaje `ba62305cb9f65027736c1264fcd281fd59cd98a2`, gałąź `feature/tarcza`. Drzewo zawiera niezacommitowane zmiany i nowe pliki oraz zachowane usunięcie mbedTLS. [Pełny status](dowody/etap2/git-status.txt). `git diff --stat`: **25 plików, 473 dodane i 552 usunięte linie**, w tym 302 usunięcia zastanego pliku mbedTLS; nie obejmuje plików nieśledzonych. [Surowy wynik](dowody/etap2/git-diff-stat.txt). `git diff --check`: **kod 0, brak zgłoszeń**. [Wynik](dowody/etap2/git-diff-check.txt).

Przykładowe końcowe zrzuty: [aplikacje](dowody/etap2/gui-03-aplikacje.png), [maski uprawnień](dowody/etap2/gui-04-uprawnienia.png), [Bezpieczeństwo w Ustawieniach](dowody/etap2/gui-08b-bezpieczenstwo.png), [zmiana rozmiaru](dowody/etap2/gui-10-zmiana-rozmiaru.png). Są dowodem zachowania GUI; dowody egzekwowania pochodzą z oddzielnych testów BWS i kontrolowanego TCP.

Poniżej zachowano wcześniejszy raport jako zapis historyczny; jego statusów nie należy odczytywać jako bieżących wyników etapu drugiego.

---

## Archiwalny raport etapu pierwszego

# Bursztynowa Tarcza — raport implementacji częściowej

Bursztynowa Tarcza działa jako natywna aplikacja inspekcji w Ring 3, zintegrowana z PZB, BWS, BursztynUI i rejestracją aplikacji. **Nie osiągnięto kryteriów akceptacji Bursztynowej Tarczy 1.0.** Zarządzanie ograniczeniami sieci i plików, bezpieczna propagacja ograniczeń, przywracanie domyślnych praw oraz trwała polityka pozostają niewdrożone. Nie deklaruję gotowości produkcyjnej.

## Repozytorium i zakres

- Początkowy i końcowy commit: `ba62305cb9f65027736c1264fcd281fd59cd98a2`.
- Gałąź: `feature/tarcza`. Bez przełączania gałęzi, nowych worktree, merge, cherry-pick, commitów i push.
- Początkowy status: ` D biblioteki/mbedtls/library/Makefile`. Zastane usunięcie zachowane; nie jest częścią implementacji Tarczy.
- Początkowo około 421 GiB wolnego miejsca, na końcu nadal około 421 GiB.
- Końcowy status zawiera niezacommitowane zmiany implementacji, nowe pliki i powyższe zastane usunięcie. Pełny wykaz: [git status](dowody/git-status.txt).
- Testy fuzzing i BWS nadpisują własne wersjonowane artefakty. Przywrócono wyłącznie ich pliki, które były czyste na początku; nie zmieniano zastanego usunięcia użytkownika. Logi wykonanej serii zachowano osobno.

## Audyt i rozstrzygnięcia

[Audyt źródeł](audyt.md) obejmuje poziomy PZB, maski praw, loader i SHA-256, generacje procesów, oba dispatchery, pliki, sieć, IPC/SHM, konfigurację, GUI, build i testy. Istotna rozbieżność: komentarz bezpieczenstwo.cpp mówi o opcjonalnym walidatorze VMM, ale kod wymaga jego sukcesu. Nie zmieniano tego modułu.

Najważniejsza luka projektowa dla zarządzania ograniczeniami: manifest dziecka może ponownie nadać odjęte prawa, a IPC nie przenosi kontekstu ograniczeń inicjatora. Samo odjęcie bitu w procesie nie spełnia wymagań zadania. Projekt domeny ograniczeń i zasad delegowania wymaga rozstrzygnięcia właściciela. Bez tego nie dodano mutacji polityki. Dla zwykłych aplikacji brak również eksportowanej, uwierzytelnionej trwałej tożsamości i zachowanego pułapu/domyslnej maski procesu. Ścieżki służą wyłącznie prezentacji.

| Decyzja | Uzasadnienie |
|---|---|
| Inspekcja jako bezpieczny zakres częściowy | Nie udawać skutecznego cofnięcia praw bez propagacji do dzieci i delegowania. |
| Nowe prawo inspekcji, bit 11 | Ponowne użycie maski PZB, bez nadawania Tarczy kończenia procesów lub SYSTEM_CONFIG. |
| Nadanie prawa z tabeli aplikacji systemowych | Istniejący loader weryfikuje SHA-256 obrazu; manifest nie rozpoznaje tego prawa. |
| Wąska delegacja Ustawienia → Tarcza w BWS 10 | Brak ogólnego prawa startu w Ustawieniach; sprawdzane PZB, SYSTEM_CONFIG, oba obrazy i brak argumentu. Cel nadal weryfikowany SHA-256. |
| Ponowne użycie BWS 103 i modelu Menedżera zadań | Zachowanie ABI, generacji i jednej implementacji telemetrii. |
| BWS 112 wyłącznie odczytowy | Stała struktura, kontrola uprawnień przed kopiowaniem, istniejące user-copy. |
| Dziennik 64 wpisów w RAM | Stały koszt, brak alokacji i zapisu na dysk; nadpisanie nie zmienia odmowy. |
| Rejestrowanie tylko dwóch kategorii odmów | Zakres wynika z faktycznie podłączonych ścieżek, nie z etykiet GUI. |
| Brak zasobów/ścieżek w zdarzeniach | Ograniczenie ujawniania prywatnych danych i brak bezpiecznej potrzeby ich eksportu. |
| Brak trwałej polityki i przywracania | Nie opierać decyzji uprzywilejowanych na nazwie lub preferencjach aplikacji. |
| Istniejący kontrakt jednego CPU dla stanu BWS | Bez nowych blokad w istniejącym niewywłaszczanym dispatcherze; SMP wymaga przyszłej synchronizacji. |
| GCC 13 przez parametr Make | Obsługa istniejącego kodu bez zmian w Husarzu i IDT. |
| Osobne ISO diagnostyczne | Pozwala zweryfikować GUI mimo niespełnionej bramki wydania; nie zmienia jej wyniku. |

[Opis techniczny](architektura.md) zawiera ABI, model zaufania, niezmienniki, semantykę praw i ograniczenia. [Instrukcja użytkownika](instrukcja.md) opisuje dostępny zakres po polsku.

## Macierz funkcji

PASS oznacza wyłącznie wskazane, wykonane i zweryfikowane zachowanie. PARTIAL nie jest akceptacją całej fazy.

| Funkcja / wymaganie | Status | Dowód lub brak |
|---|---|---|
| Audyt i projekt | PARTIAL | Mapa źródeł i decyzje; pełna weryfikacja wszystkich pośrednich usług/delegowania pozostaje otwarta. |
| Natywna aplikacja Ring 3 | PASS | BUR v2, SHA-256, uruchomione okno w QEMU. |
| Procesy, PID/generacja, stan, rzeczywiste PZB | PASS | BWS 103, testy modelu, zrzut karty Aplikacje. |
| Maski praw i objaśnienia | PASS | Autorytatywna maska BWS 103, testy dostawcy tabeli i zrzut Uprawnienia. |
| Pełne prawa efektywne do każdego zasobu | PARTIAL | Pokazana maska i opis obowiązkowych ograniczeń; brak pełnego zapytania obiektowego i skonfigurowanej polityki. |
| Rodzic, trwała tożsamość zwykłej aplikacji, pułap/domyslne prawa | BLOCKED | Brak odpowiednich danych w publicznym ABI; GUI informuje o niedostępności. |
| Kernelowe zarządzanie ograniczeniami sieci | BLOCKED | Brak rozstrzygniętej propagacji do dzieci i IPC; nie dodano przełącznika. |
| Kernelowe zarządzanie ograniczeniami plików | BLOCKED | Ten sam problem propagacji; brak osobnych praw tworzenia/usuwania i ACL obiektów. |
| Natychmiastowe cofnięcie istniejących zasobów | BLOCKED | Nie wdrożono mutacji; nie deklaruje się zamykania istniejących połączeń/uchwytów. |
| Autoryzacja nowej inspekcji | PARTIAL | Testy pozytywne/negatywne hosta, odczyt przez prawdziwą Tarczę, odmowa zwykłej aplikacji w QEMU. Nie wykonano autoryzowanych prób wszystkich błędnych wskaźników w QEMU. |
| Bufor odmów i filtrowanie | PASS | 64 wpisy, nadpisania, sekwencje, kategorie, PID/generacja; milion wpisów host, 10 000 odmów BWS w QEMU. |
| Pełny dziennik wszystkich odmów PZB | PARTIAL | Podłączone braki prawa sieci i inspekcji; brak odmów plikowych, własności gniazd i części usług. |
| Przywrócenie domyślnych praw | BLOCKED | Brak bezpiecznej mutacji i zachowanej autorytatywnej maski początkowej. |
| Trwała konfiguracja polityki i restart | BLOCKED | Nie zaimplementowano trwałych przypisań; nie ma pliku polityki. |
| Ochrona przez zamknięciem GUI | PARTIAL | Odmowy i bufor w jądrze działają w teście bez Tarczy; nowych ograniczeń administracyjnych nie wdrożono. |
| Ochrona procesów istotnych | PARTIAL | Nowe prawo nie daje BWS 104/97, istniejące testy ochrony zachowane; brak mutacji polityki. |
| Testy ASan/UBSan i mutacje nowego zakresu | PASS | Testy hostowe i cztery wykryte mutacje. Nie stanowi to dowodu bezpieczeństwa OS. |
| Cofanie praw, persistent corruption, połączenia po cofnięciu | NOT RUN | Mechanizmy nie zostały wdrożone. |
| Pełna przebudowa jądra GCC 13 | PASS | `make -B iso CXX=...-13` przebudował źródła i zlinkował jądro; końcowe poprawki GUI przebudowane przyrostowo. |
| Domyślna przebudowa GCC 15 | FAIL | Istniejący ABI korutyn Husarza; mieszana próba również ujawniła symbol IDT. |
| Produkcyjne ISO | FAIL | Audyt metadanych wykrywa cztery ścieżki źródłowe w GRUB/obrazie instalatora. |
| Start z menu Start i z Ustawień | PASS | Finalny scenariusz QEMU; wąska delegacja bez nadania ogólnego prawa startu. |
| Karty GUI, zmiana rozmiaru, ponowne otwarcie | PASS | QEMU: 1000 → 855 px, zamknięcie i ponowny start z Ustawień; test cyklu życia ASan/UBSan. |
| Rozruch diagnostyczny do pulpitu | PASS | QEMU TCG, UEFI, 2 GiB RAM, 1 CPU, bez dysków użytkownika. |
| Pomiary całego GUI i narzutu BWS 103 | NOT RUN | Zmierzono bufor hosta i czas do pulpitu, nie opóźnienie syscalla ani pełną responsywność. |
| Podsystemy zastrzeżone i BRB | PASS | Różnica źródeł w wymaganych podsystemach jest pusta; żadnego merge z BRB. |
| Pełna akceptacja Bursztynowej Tarczy 1.0 | FAIL | Wymagane zarządzanie ograniczeniami nie istnieje; bramka wydania ISO nie przechodzi. |

Końcowy scenariusz graficzny ukończył się bez wyjątku: pulpit po 15,8 s, Tarcza z menu Start (PID 3), zamknięcie, start przez Ustawienia, zmiana szerokości 1000 → 855 px, zamknięcie i ponowne otwarcie. [Log GUI](dowody/gui-qemu.txt), [serial GUI](dowody/gui-serial.txt). Opóźnienia do zrzutów uwzględniają asynchroniczne pierwsze odrysowanie. Nie uruchomiono pełnego test-normal-boot ani wszystkich istniejących scenariuszy QEMU.

Zrzuty: [aplikacje](dowody/03-aplikacje.png), [uprawnienia](dowody/04-uprawnienia.png), [szczegóły](dowody/05-szczegoly.png), [zdarzenia](dowody/06-zdarzenia.png), [Ustawienia](dowody/08-ustawienia.png), [Tarcza uruchomiona przez Ustawienia](dowody/09-tarcza-z-ustawien.png), [zmiana rozmiaru](dowody/10-zmiana-rozmiaru.png), [ponowne otwarcie](dowody/11-ponowne-otwarcie.png). Zrzut pustego dziennika dowodzi wyłącznie renderowania; test faktycznych odmów pochodzi z osobnego przebiegu BWS.

![Bursztynowa Tarcza uruchomiona z Ustawień](dowody/09-tarcza-z-ustawien.png)

## Testy i ograniczenia dowodu

- Nowe testy hostowe: autoryzacja dla poziomów 0–255, brak prawa, minimalne prawa Tarczy, klasyfikacja numerów BWS, brak nieznanych kategorii, 1 000 000 wpisów i nadpisania, zachowanie generacji. ASan/UBSan bez zgłoszeń.
- Test GUI hosta: semantyka masek, filtr kategorii, filtr PID/generacji, ponowne wykorzystanie PID, tworzenie/odświeżanie/niszczenie okien. ASan/UBSan bez zgłoszeń; wykrywanie wycieków wyłączone w tym fixture, nie ogłaszam pełnego testu wycieków.
- Menedżer zadań: regresja modelu i GUI, ukończona z ASan/UBSan i wykrywaniem wycieków. Asercje stałych ABI/liczby aplikacji rozszerzono o 112, nowy pierwszy wolny numer 113 oraz osiemnasty skrót, zachowując kontrole wszystkich wcześniejszych pozycji.
- Polityka startu: 68 kontroli, 0 błędów; nowy bit dozwolony wyłącznie dla Tarczy, zachowana kontrola zarządzania procesami wyłącznie dla Menedżera zadań.
- Ochrona binariów: 140 asercji rzeczywistego BWS i RAM PSF; ochrona ścieżek: 35 kontroli, 0 błędów.
- Ustawienia pulpitu: 254/254 PASS; stack protector: 2007 asercji PASS; BUR v2 ASLR: 10 000 prób PASS.
- Istniejący fuzz smoke: raport 45 096 wykonań, 0 crashy. Pole „regressions” zawiera również istniejące przypadki korpusu; nie jest tu utożsamiane z nowymi regresjami kodu.
- QEMU BWS: sześć dotychczasowych kategorii nadużyć oraz odmowa 103/112 dla zwykłej aplikacji, również ze wskaźnikiem jądra i rozmiarem UINT64_MAX; 10 000 kolejnych odmów po wypełnieniu bufora. To nie jest komplet testów cofania praw.
- Mutacje w tymczasowej kopii nagłówka: usunięcie kontroli prawa, dopuszczenie PZB 4 usunięcie generacji zdarzenia i dopuszczenie dowolnego celu delegacji Ustawień — wszystkie cztery spowodowały wykrywalną porażkę testu. Źródeł jądra nie mutowano.

Istotne niepowodzenia podczas pracy: QEMU wykrył brak prawa ogólnego uruchamiania w Ustawieniach; przycisk początkowo nie działał. Dodano wąską delegację BWS 10 bez rozszerzenia maski Ustawień. początkowe asercje liczby aplikacji i pierwszego wolnego numeru nie uwzględniały rozszerzenia; dodano konkretne kontrole nowej aplikacji. Pierwsze oględziny GUI wykryły brak geometrii tekstu i limit długości Etykiety; oba problemy poprawiono. Pierwsza próba scenariusza GUI miała błędne porównanie None z liczbą, a próba przeciągania doprowadziła do aktywacji okna Diagnostyki i nie potwierdziła zmiany rozmiaru Tarczy. Dodatkowy eksperyment testowy zakładający prawo inspekcji u Menedżera okien nie otrzymał potwierdzenia — ten proces nie ma nowego prawa. Nie nadawano mu go w celu wymuszenia sukcesu; autoryzowane testy błędnych wskaźników pozostają NOT RUN. Zachowano właściwy test odmowy zwykłej aplikacji.

## Build i istniejące problemy środowiska

GCC 15 wymaga innego kontraktu from_address w istniejącym programy/husarz/work.h. Niezmieniony idt.cpp skompilowany tym kompilatorem odwołuje się również do symbolu g_ostatni_bws w przestrzeni anonimowej. Pełna przebudowa GCC 13 rozwiązuje te problemy bez edycji Husarza lub IDT. To problemy zgodności zastanego kodu z kompilatorem, nie zmiany w ochronie pamięci.

Brakowało xorriso. Pobrano standardowe pakiety narzędzia i bibliotek, rozpakowano je lokalnie w ignorowanym .tarcza-test/tools; nie instalowano systemowo i nie dodano zależności wykonawczej do OS.

`make iso` tworzy obraz, następnie verifyreleasemetadata.py odrzuca go i Make usuwa wadliwy cel. Cztery wskazania: boot/grub/x86_64-efi/gcry_hwfeatures.mod, boot/grub/x86_64-efi/pubkey.mod oraz dwie ścieżki w boot/installer/BOOTX64.EFI. Nie zmieniano GRUB, instalatora ani kryteriów walidatora. Nie przeprowadzono pełnej przebudowy bazowego commita w osobnym checkout; pochodzenie wskazań określono na podstawie zewnętrznych, niezmienionych artefaktów i konkretnych ścieżek, a nie deklarowanego bazowego PASS.

Diagnostyczne `.tarcza-test/tarcza-diagnostic.iso` pochodzi z tego samego isodir, istniejącego GRUB i jądra, z pominięciem wyłącznie publikacji jako cel produkcyjny. **Nie jest poprawnym wydaniem** i nie usuwa wyniku FAIL bramki.

## Wydajność

Host: Intel Core i5-9300H 2,40 GHz, x86-64, GCC hosta, -O1, ASan/UBSan. Przykładowy przebieg miliona wpisów: 48 156 264 ns, około 48,2 ns/wpis. Jest to pomiar hostowy pętli wpisów, nie czas syscalla na docelowym sprzęcie. Brak próbki bazowej i rozkładu opóźnień.

Bufor jądra ma 2072 B, statyczna odpowiedź 2064 B, łącznie 4136 B przed ewentualnym wyrównaniem sekcji. Bufor jest stały przy milionie odmów. Zapis O(1), odczyt O(64), bez alokacji i I/O. GUI pobiera dwa BWS na około sekundę. Nie zmierzono narzutu istniejącego pomiaru pamięci w BWS 103 ani opóźnienia odświeżania na sprzęcie fizycznym. Czasy rozruchu QEMU są zapisane w logu scenariusza, nie są pomiarem czasu startu Tarczy.

## Reprodukcja

Z katalogu repozytorium na feature/tarcza:

```sh
git branch --show-current
git status --short
git rev-parse HEAD
df -h .
make -B all -j4 CXX=x86_64-linux-gnu-g++-13
make test-tarcza-host test-tarcza-ui-host test-launch-policy-host
python3 testy/test_tarcza_mutacje.py
make test-menedzer-zadan-host test-system-binary-protection-host test-ochrona-sciezek-host
make test-desktop-settings-host test-security-host
make iso -j4 CXX=x86_64-linux-gnu-g++-13
```

Ostatnia komenda wymaga xorriso i obecnie kończy się opisanym FAIL audytu metadanych. Dla lokalnego narzędzia użytego w tej sesji:

```sh
mkdir -p .tarcza-test/tools
(cd .tarcza-test/tools && apt download xorriso libisoburn1t64 libisofs6t64 libburn4t64)
for pakiet in .tarcza-test/tools/*.deb; do dpkg-deb -x "$pakiet" .tarcza-test/tools/root; done
export PATH="$PWD/.tarcza-test/tools/root/usr/bin:$PATH"
export LD_LIBRARY_PATH="$PWD/.tarcza-test/tools/root/usr/lib/x86_64-linux-gnu"
make iso -j4 CXX=x86_64-linux-gnu-g++-13
```

Wyłącznie obraz diagnostyczny i izolowane testy bez dysków użytkownika:

```sh
grub-mkrescue -o .tarcza-test/tarcza-diagnostic.iso isodir --xorriso=xorriso
python3 testy/test_tarcza_gui_qemu.py .tarcza-test/tarcza-diagnostic.iso .tarcza-test/gui
python3 testy/test_bws_abuse_qemu.py
git diff --check
git diff --stat
```

Nie używano `make clean`, ponieważ usuwa również zastane artefakty użytkownika. `-B` wymusza rekompilację bez ich kasowania. Użyto obecnej konfiguracji rozruchowej z main, bez BRB.

## Pliki i podsystemy zastrzeżone

Zmodyfikowano .gitignore, Makefile; jadro/bws/{bws_api.h,bws_nowoczesne.cpp,pzb.h,syscalls.cpp,uruchamianie_polityka.h}; jadro/fs/psf_bootstrap.h; jadro/gui/{app_identity.h,desktop_entries.h,start_menu_model.h}; jadro/rdzen/kernel.cpp; programy/menedzer_okien/menedzer_okien.cpp; programy/ustawienia/system_ui.h; testy/{test_bws_abuse_qemu.py,test_menedzer_zadan_host.cpp,test_uruchamianie_polityka.cpp}.

Dodano jadro/bws/tarcza.h; programy/tarcza/{tarcza.cpp,okno.h}; ikonki/app_tarcza.png i narzedzia/generuj_ikone_tarczy.py; testy/{test_tarcza_host.cpp,test_tarcza_ui_host.cpp,test_tarcza_mutacje.py,test_tarcza_gui_qemu.py}; dokumentację i dowody w docs/bursztynowa-tarcza. Nowa ikona jest natywną figurą geometryczną, bez generowania obrazu AI i bez nowego frameworka.

Sprawdzono pustą różnicę dla jadro/mm, jadro/arch, loader.cpp, scheduler.cpp, bezpieczenstwo.cpp i skryptów linkera. PMM, VMM, HHDM, CR3, konstrukcja tablic stron, mapowania jądra, kod bootloadera, wejście do jądra i przerwań, ASLR, NX, W^X, SMEP, SMAP, stack canary i izolacja Ring 3 pozostały bez zmian źródłowych. Kernel.cpp zmienia wyłącznie deklaracje zasobów, manifest i instalację aplikacji/ikony; nie zmienia procedury wejścia. Rozmiar obrazu oczywiście rośnie o nowe zasoby.

Potencjalne konflikty tekstowe z BRB: Makefile, pzb.h, syscalls.cpp, bws_nowoczesne.cpp i kernel.cpp. Nie można deklarować braku konfliktów bez porównania gałęzi BRB; nie wykonywano jej merge ani cherry-pick. Przy integracji zachować wersję podsystemów pamięci pochodzącą z właściwej pracy BRB.

Surowy [git diff --stat](dowody/git-diff-stat.txt) zawiera również 302 linie zastanego usunięcia mbedTLS i nie obejmuje plików nieśledzonych. [git diff --check](dowody/git-diff-check.txt) jest końcowym wynikiem walidacji whitespace. Pełny wykaz nowych plików jest w git status i niniejszym rozdziale.


Końcowe `git diff --stat`: **18 plików, 147 dodanych i 320 usuniętych linii**; 302 usunięcia pochodzą z zastanego pliku mbedTLS. Statystyka nie obejmuje nowych, nieśledzonych plików. `git diff --check`: **kod 0, brak zgłoszeń**. [Sumy obrazów i programu](dowody/sha256.txt) identyfikują wykorzystane artefakty; binaria i lokalne narzędzia pozostają w ignorowanym katalogu testowym.
