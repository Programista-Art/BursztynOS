# Integracja Ustawień i Bursztynowej Tarczy — etap 2

## Zakres i stan scalenia

Kontynuacja [etapu 1](raport-ustawienia-tarcza-etap1.md); jego raport i dowody zachowano. Gałąź `integracja/ustawienia-tarcza`, HEAD Tarczy `e684a57b72cff96eee6379000ca87ca0f7d12479`, MERGE_HEAD Ustawień `3b73fef71773db7edfcf86fdd446ac296d2de0ff`. Scalanie pozostaje otwarte, bez commitu. Nie wykonywano ponownej kampanii instalacyjnej. Wyniki QEMU odnoszą się do uruchomienia Live w maszynie wirtualnej, a nie do sprzętu fizycznego ani systemu zainstalowanego.

## Zmiany i testy hosta

**PASS** — poprawiono błędne nazwy operacji w dzienniku Tarczy (`jadro/bws/tarcza.h`): mapowanie korzysta z nazw numerów publicznego BWS, m.in. dla odczytu, tworzenia, zmiany nazwy, ping i zapisu fragmentu. Błąd dotyczył opisu zdarzeń, nie decyzji uprawnień. `testy/test_tarcza_dziennik_v2.cpp` sprawdza poprawione mapowanie. Rozszerzono `testy/test_pzb_zarzadzanie_host.cpp` o router wejścia, filtr wybudzania oraz rzeczywistą ścieżkę zmiany uprawnień; testy obu celów hosta przeszły (`.stage2b-build/integracja-etap2-logs/host-operator-labels.log`).

**PASS w zakresie testów hosta** — przegląd `jadro/bws/bws_nowoczesne.cpp`: alokator generacyjnych uchwytów pomija zarezerwowane identyfikatory usług; nadawca i jego generacja pochodzą z bieżącego procesu i schedulera. Efektywne maski delegacji, własność i generacje sprawdzono istniejącymi testami etapu 1 (`.integration-test/etap1/host-integration.log`), w tym próbami starych generacji i identyfikatorów usług. Testy mutacyjne etapu 1: Tarcza 4/4, PZB 8/8, Ustawienia 15/15. Nie dowodzi to wyczerpania wszystkich możliwych sekwencji IPC.

## Natywne PZB i IPC

**PASS w opisanym zakresie** — osobny obraz diagnostyczny uruchamia zwykły proces PZB4, bez obejścia kontroli jądra. Połączenie TCP działało przed ograniczeniem, po cofnięciu uprawnienia rzeczywiste wysłanie było odrzucone; nowe połączenie znów działało po przywróceniu, a stary socket nie odzyskał ważności. Dziecko nie dziedziczyło niedozwolonego dostępu sieciowego. Odczyt i zapis prywatnych ustawień działały przed ograniczeniem, były blokowane po nim i wracały po przywróceniu. Ograniczenie pozostawało skuteczne po zamknięciu Tarczy. Bezpośrednie nieuprawnione wywołanie BWS 115 zostało odrzucone; sprawdzono także BWS 117 oraz ograniczenia/stare żądanie BWS 114 i zakończenie zakresu BWS 116. Dowody: `.stage2b-build/integracja-etap2-logs/qemu-pzb.log`, `.stage2b-build/integracja-etap2-pzb/qemu/`.

**PASS** — Tarcza wyświetliła odmowę TCP; w kolejnym przebiegu porównano migawki BWS 112/113 z obserwatorem procesu: PID 3, generacja 5, domena 5, operacja BWS 81, kategoria 5, decyzja odmowy 1. Przykładowy zrzut dziennika: `.stage2b-build/integracja-etap2-pzb/qemu/17-dziennik-v2.png`. Są to tożsamości konkretnego przebiegu, nie stałe systemowe. Wyniki nie stanowią dowodu formalnego pełnej izolacji lub odporności wszystkich wywołań BWS.

**PASS w zakresie próby powiadomień** — z działającą Tarczą zwykły proces PZB4 bez praw systemowych wysłał prawidłowe komunikaty; odrzucono błędne wersje, rozmiary, flagi, pola zastrzeżone, UTF-8 i typy, nieuprawniony odczyt kolejki, zamknięcie punktu końcowego i nadawanie przez proces bez GUI. Odrzucono 5000 nadmiarowych żądań. Próba podszycia się tytułem pod System została pokazana jako `Aplikacja: Probe`; zbadano też zamknięcie toastu i zachowanie fokusu. Tarcza działała po teście. To test fałszywego tytułu, nie dowód natywnego odtworzenia każdej kombinacji PID i generacji. Dowód: `.stage2b-build/integracja-etap2-logs/qemu-notifications.log`, zrzuty w `.stage2b-build/integracja-etap2-notifications/qemu/`.

**PARTIAL** — natywny test z działającą Tarczą potwierdził dostarczenie powiadomienia i dialog zastępczy po ograniczeniu częstotliwości (`.stage2b-build/integracja-etap2-pzb/qemu-wake-authorization-retry/results.json`). Osobny scenariusz utraty brokera wykazał dialog zastępczy i powrót działania po utracie menedżera okien (`.stage2b-build/integracja-etap2-logs/qemu-gpu-broker-retry.log`); nie wykazano utraty brokera przy jednocześnie działającej Tarczy. Próby fałszywych tożsamości i ponownego użycia generacji mają zakres wynikający z opisanych testów, nie pełną macierz natywną.

## Wybudzanie i autoryzacja operatora

**PASS w zakresie testów** — router PZB otrzymuje fizyczne make/break przed filtrem bezczynności, lecz filtrowany gest wybudzający nie trafia do kolejki GUI, na której opiera się potwierdzenie Tarczy. Hostowy test sprawdza kompletność make/break, mysz oraz to, że nadal oczekujące potwierdzenie nie zostaje udzielone gestem wybudzenia. Odrzucane są również zdarzenia IPC/tekst i powtórzenia w zakresie istniejących testów. W QEMU sprawdzono osobno wybudzenie klawiaturą i myszą, brak niezamierzonego potwierdzenia, późniejsze prawidłowe fizyczne potwierdzenie i anulowanie żądania (`qemu-wake-authorization-retry/results.json`). W pierwszej próbie token oczekiwania wygasł przy rzeczywistym 60-sekundowym bezruchu; nie wydłużano czasu życia, a następną próbę wykonano z nowym żądaniem. Dlatego natywny wynik nie dowodzi, że ten sam nadal ważny token przetrwał pełny okres wygaszenia; tę własność dla aktywnego żądania sprawdza test hosta. Wejście QEMU emuluje urządzenie fizyczne; nie jest to test sprzętu ani uwierzytelnienia administratora.

## VirtIO-GPU i interfejs

**PARTIAL** — izolowany obraz diagnostyczny z zachowaniem kontroli podpisów sprawdził wygaszenie po zamknięciu Ustawień i zmiany trybu w trakcie wygaszenia. Ślad VirtIO zawiera `res_create_2d`, `res_back_attach` i `set_scanout`, wymiary obejmują 1024×768 i 1280×720. Próbkowane obrazy przed zmianami i po nich były czarne; klawiatura przywróciła pulpit, a Tarcza działała po wybudzeniu. Sprawdzono geometrię aktywnego toastu podczas zmian 125%, 150% i 100%. Próbkowane klatki nie dowodzą ciągłej czerni każdej klatki; wybudzenie myszą po samej zmianie trybu GPU pozostaje **NOT RUN** (mysz sprawdzono w osobnym scenariuszu). Ślad i obrazy: `.stage2b-build/integracja-etap2-gpu-final/qemu-broker-retry/`, log `qemu-gpu-broker-retry.log`.

**PARTIAL** — natywnie przy 100%, 125%, 150%, 175% i 200% osiągnięto wszystkie siedem kategorii i uruchomiono Tarczę z Ustawień oraz menu Start; przy 175% i 200% sprawdzono przewijanie, a minimalizację i przywracanie w osobnych przebiegach. Wyniki `.stage2b-build/integracja-etap2-dpi/qemu/results.json` i `qemu-resume/results.json`. Zmiany motywu, małe okno i niezależność list były przedmiotem wcześniejszych testów etapu 1; nie wykonano pełnego iloczynu tych scenariuszy, dialogów zastępczych i wszystkich pięciu skal. Wcześniejszy pełny scenariusz GPU z aktywnym toastem po zmianie motywu zakończył się niespełnionym asercją oczekiwaniem obecności toastu: **FAIL tego scenariusza**, nie należy go uznawać za zaliczony (`qemu-gpu-final.log`). Późniejszy przebieg bez tego scenariusza nie unieważnia tej obserwacji.

## Artefakty i ograniczenia

**PASS** — produkcyjne ISO zbudowano `gcc-13`/`g++-13` i `make -j1`, w izolowanym katalogu `.stage2b-build/integracja-etap2-production/`. `BursztynOS.iso`: 50 843 648 bajtów, SHA-256 `e447ad3e0d6ed076f603ec23c87b99e2e6b7dfdeb4d4a042586bd743b592abab`. Weryfikator metadanych: 625 plików, zero usterek. Sprawdzono brak obu wycofanych BMP oraz znaczników danych diagnostycznych w obrazie i jądrze; fixture dekodera pozostają w testach. Diagnostyczne ISO i procesy próbne są oddzielne od produkcyjnego ISO. Builder diagnostyczny poprawiono, aby oba moduły weryfikujące tożsamość korzystały z tych samych aktualnych skrótów; kontroli nie wyłączano. Nieskuteczne wcześniejsze przebiegi z niezgodnymi skrótami podpisów oraz próbę zamknięcia zasłoniętego okna zachowano w `.stage2b-build/integracja-etap2-logs/`.

**PASS** — pliki użytkownika zachowały bajty: `dane/programisci/programisci.txt` SHA-256 `461b150f4d0e4331724bebaa9ea323f8182ca63430e83840ffaa9456f49caee9`, `dane/testerzy/testerzy.txt` SHA-256 `7d55aea90f405077e5edf8ed926d60ced5e3fd293807e6463218e0743feb7741`. Przed ciężkimi operacjami sprawdzano zasoby; końcowo dostępne było około 1,3 GiB dysku i 15 GiB RAM. Nie usuwano historycznych dowodów.

**NOT RUN** — świeża instalacja i trwałość systemu zainstalowanego; poprzednio udokumentowane timeouty AHCI/VirtIO-BLK pozostają nierozwiązane. **NOT RUN** — pełne zabezpieczenia OTA-S1, trwała polityka Tarczy i uwierzytelnianie administratora jako gotowe funkcje; te obszary nie zostały wdrożone ani przeprojektowane w tym etapie. Nie zmieniano BRB, DPMS ani ACPI suspend.

## Wnioski

- **Checkpoint integracyjny: PARTIAL.** Scalanie jest technicznie przygotowane, ale nie rekomenduje się nazywania go w pełni zweryfikowanym checkpointem: pełny scenariusz toast/motyw ma zachowany FAIL, a kilka wymaganych kombinacji natywnych pozostaje nieprzetestowanych. Właściciel może świadomie zapisać stan roboczy po zapoznaniu się z ograniczeniami, ale nie jako dowód pełnego odbioru.
- **Natywne bezpieczeństwo: PARTIAL całościowo, PASS w podanym zakresie odmów PZB.** Wykazano rzeczywistą odmowę jądra i cofanie dla testowanych operacji; pokrycie nie obejmuje wszystkich kombinacji IPC, sprzętu i tokenu podczas pełnego wygaszenia.
- **Wydanie produkcyjne: NOT READY.** Brak weryfikacji instalacji i sprzętu, nieukończone obszary opisane powyżej oraz pozostałe luki testowe wykluczają taką rekomendację.

## Końcowy stan Git

Status po dodaniu raportu do indeksu (scalanie pozostaje otwarte):

```text
## integracja/ustawienia-tarcza
M  .gitignore
M  Makefile
M  bursztyn_ui/popup.h
M  bursztyn_ui/powiadomienie.h
M  bursztyn_ui/usluga_ui_protokol.h
A  dane/programisci/programisci.txt
A  dane/testerzy/testerzy.txt
A  docs/integracja/raport-ustawienia-tarcza-etap1.md
A  docs/integracja/raport-ustawienia-tarcza-etap2.md
A  docs/ustawienia/raport-etap2-ustawienia-implementacja-2026-12-10.md
A  docs/ustawienia/raport-etap2-ustawienia.md
A  docs/ustawienia/raport-etap2b-ustawienia.md
A  docs/ustawienia/raport-testerzy-i-usuniecie-bmp.md
M  jadro/bws/bws_nowoczesne.cpp
M  jadro/bws/powiadomienia.h
M  jadro/bws/syscalls.cpp
M  jadro/bws/tarcza.h
M  jadro/bws/zasobnik_api.h
M  jadro/fs/psf_bootstrap.h
A  jadro/gui/bezczynnosc.h
M  jadro/gui/instalator.cpp
M  jadro/gui/instalator_format.h
M  jadro/gui/skladacz_obrazu.cpp
A  jadro/gui/zasobnik_toast.h
M  jadro/rdzen/kernel.cpp
M  narzedzia/bsf_installer_observer.cpp
M  narzedzia/bsf_process_observer.py
A  narzedzia/build_settings_stage2b_diagnostic.py
A  narzedzia/build_settings_stage2b_integration.py
A  narzedzia/build_tarcza_etap2_fixture.py
M  narzedzia/desktop_qemu_lib.py
M  narzedzia/instalator/qemu_install.py
M  narzedzia/instalator/test_storage.cpp
M  narzedzia/install_private_image.py
A  narzedzia/integracja_tarcza_layout.cpp
M  narzedzia/package_bsf.py
M  narzedzia/package_desktop_images.py
M  narzedzia/package_support.py
M  narzedzia/prepare_desktop_grid_fixture.py
A  narzedzia/prepare_settings_stage2b_persistence.py
A  narzedzia/ustawienia_stage2_layout.cpp
M  narzedzia/verify_bsf_iso.py
A  narzedzia/verify_settings_stage2b_installation.py
M  programy/instalator/instalator.cpp
M  programy/menedzer_okien/menedzer_okien.cpp
M  programy/ustawienia/content_metrics.h
A  programy/ustawienia/developers_ui.h
M  programy/ustawienia/layout.h
A  programy/ustawienia/notifications.h
M  programy/ustawienia/power_ui.h
M  programy/ustawienia/support_data.h
M  programy/ustawienia/support_ui.h
M  programy/ustawienia/system_ui.h
M  programy/ustawienia/themes_ui.h
M  programy/ustawienia/ustawienia.cpp
M  sterowniki/grafika/grafika.cpp
M  sterowniki/virtio/virtio_blk.cpp
M  sterowniki/virtio/virtio_gpu.cpp
M  testy/bursztyn_ui_host_fixture.h
R  obrazy/test.bmp -> testy/fixtures/desktop_bmp/test.bmp
R  obrazy/test1.bmp -> testy/fixtures/desktop_bmp/test1.bmp
A  testy/native_ekran_stage2b.cpp
A  testy/native_powiadomienia.cpp
A  testy/native_powiadomienia_no_gui.cpp
M  testy/pointing_host_stubs.h
M  testy/test_bsf2_kernel_abi.cpp
M  testy/test_compositor_cursor.cpp
M  testy/test_desktop_ttf.cpp
A  testy/test_developers_data.cpp
A  testy/test_developers_stage2b_qemu.py
M  testy/test_input_diagnostic_parity.py
A  testy/test_integracja_autoryzacja_wake_qemu.py
A  testy/test_integracja_dpi_etap2_qemu.py
A  testy/test_integracja_gpu_etap2_qemu.py
A  testy/test_integracja_powiadomienia_etap2_qemu.py
A  testy/test_integracja_pzb_etap2_qemu.py
A  testy/test_integracja_ustawienia_tarcza_qemu.py
A  testy/test_notifications_stage2b_lifecycle_qemu.py
A  testy/test_notifications_stage2b_qemu.py
M  testy/test_pzb_socket_host.cpp
M  testy/test_pzb_zarzadzanie_host.cpp
A  testy/test_settings_stage2.cpp
A  testy/test_settings_stage2_qemu.py
A  testy/test_settings_stage2b_activity_qemu.py
A  testy/test_settings_stage2b_core.cpp
A  testy/test_settings_stage2b_dpi_qemu.py
A  testy/test_settings_stage2b_integration_qemu.py
A  testy/test_settings_stage2b_mutations.py
A  testy/test_settings_stage2b_network_qemu.py
M  testy/test_settings_themes_power.cpp
M  testy/test_tarcza_dziennik_v2.cpp
A  testy/test_testerzy_dpi_qemu.py
A  testy/test_testerzy_fixtures_qemu.py
A  testy/test_testerzy_live_bmp_qemu.py
A  testy/test_testerzy_qemu.py
A  testy/test_testerzy_runtime_qemu.py
M  testy/test_virtio_pci.cpp
M  testy/test_zasobnik_host.cpp
```
