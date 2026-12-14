# Integracja Ustawień i Bursztynowej Tarczy — etap 1

**Status: PARTIAL. Zalecenie: nie tworzyć jeszcze checkpointu jako zweryfikowanego scalenia bezpieczeństwa.** Wyniki hostowe, budowa i ograniczone Live są pozytywne, ale nie wykonano wszystkich wymienionych niżej prób natywnych. W szczególności nie wykazano jeszcze natywnej odmowy bezpieczeństwa ani zmiany trybu GPU w trakcie wygaszenia na obrazie integracyjnym.

## Źródła i stan

- Gałąź: `integracja/ustawienia-tarcza`. HEAD/Tarcza: `e684a57b72cff96eee6379000ca87ca0f7d12479`; MERGE_HEAD/Ustawienia: `3b73fef71773db7edfcf86fdd446ac296d2de0ff`; wspólna baza: `ba62305cb9f65027736c1264fcd281fd59cd98a2`. Oba refy zdalne odpowiadały tym identyfikatorom.
- Wszystkie osiem konfliktów rozwiązano i umieszczono w indeksie. Nie wykonano commitu ani kolejnego merge. BLOB-y obu list w indeksie są identyczne z rodzicem Ustawienia: programiści `9eec906fa824c8517aa7dce005ea88a39b98335a`, testerzy `35326951a5000956cc904794254f89031507a7d0`.
- Przed budową dostępne były ok. 1,9 GiB dysku i 16 GiB RAM. GCC/G++ 13, `make -j1`, jeden kosztowny proces naraz. Nie usuwano historycznych dowodów.

## Rozwiązane konflikty

| Plik | Decyzja | Stan |
|---|---|---|
| `Makefile` | Zachowano reguły, obiekty i testy Tarczy oraz pakowanie i testy obu list Ustawień; bez produkcyjnego pakowania fixture BMP. | PASS: budowa i wskazane testy |
| `jadro/bws/bws_nowoczesne.cpp` | Zachowano tożsamość, domeny i delegację oraz endpoint powiadomień. Autoryzacja zasobnika używa efektywnej maski delegacji. Generator uchwytów IPC pomija wszystkie stałe endpointy, w tym istniejący Tapety i nowy UI; osobny test wymusza kolizje generacji. | PASS: host IPC/PZB; pełny audyt bezpieczeństwa PARTIAL |
| `jadro/bws/syscalls.cpp` | Zachowano nagłówki i bramki PZB/identyfikacji oraz publikację polityki wygaszania po udanym utrwaleniu. | PASS: budowa, BWS i Live w podanym zakresie |
| `narzedzia/desktop_qemu_lib.py` | Zachowano rozszerzenia obu stron i obsługę symbolu `U` z Tarczy. | PASS: użyte w Live |
| `programy/ustawienia/layout.h` | Siedem kategorii Ustawień i przewijane widoki; Tarczę zachowano jako przycisk strony System, zgodnie z żądaną kolejnością. | PASS: Live i host |
| `programy/ustawienia/system_ui.h` | Połączono przycisk Tarczy z bezramkowym, przewijanym panelem System. | PASS: Live, rzeczywiste odświeżenie BWS Tarczy |
| `programy/ustawienia/ustawienia.cpp` | Zachowano indeksy siedmiu kategorii, niezależne modele list, akcent i dialogi zastępcze; usunięto konkurencyjny callback indeksu 6 z poprzedniego układu Tarczy. | PASS: Live w podanym zakresie |
| `sterowniki/grafika/grafika.cpp` | Router sprzętowy PZB otrzymuje make/break przed filtrem gestu wybudzenia, który nie dostarcza wybudzającego zdarzenia do GUI; zachowano pozostałe zmiany wygaszania. | PASS: host sekwencji i Live wybudzenia; tryb GPU przy wygaszeniu NOT RUN |

## Audyt siedmiu automatycznie scalonych plików

- `.gitignore`: zachowane wpisy obu stron; usunięto powtórzony wpis katalogu testów Ustawień. PASS.
- `jadro/fs/psf_bootstrap.h`: zachowane systemowe katalogi Tarczy oraz `/dane/programisci` i `/dane/testerzy`; test bootstrapu RAM PSF przeszedł. PASS host; instalacja NOT RUN.
- `jadro/rdzen/kernel.cpp`: zachowano pakiet i ikonę Tarczy z `AppIdentity::Shield` oraz osadzanie list; usunięte dwa dawne moduły BMP nie wróciły. Testerzy nie są nadpisywani przy zwykłym starcie zainstalowanego systemu według warunku w kodzie; restart instalacji NOT RUN. PARTIAL.
- `narzedzia/instalator/test_storage.cpp`: testy postępu i sentinelów zostały połączone; 10 722 kontroli storage oraz 142 przenoszenia PASS host. Nie jest to dowód świeżej instalacji. PARTIAL.
- `programy/menedzer_okien/menedzer_okien.cpp`: zachowano identyfikator i Start Tarczy oraz broker toastów, obsługę geometrii i motywu. Start Tarczy i toast sprawdzono w Live; pełny lifecycle brokera nie był osobno testowany. PARTIAL.
- `sterowniki/virtio/virtio_blk.cpp`: zachowano bounded diagnostykę timeoutu z Ustawień i kontrolę GPT w scratch z Tarczy. 189 testów VirtIO host PASS; nie zmieniano timeoutów ani nie prowadzono kampanii instalacyjnej. PARTIAL.
- `testy/test_zasobnik_host.cpp`: zachowano testy własności odpowiedzi, numerów BWS i polityki kolejki/rate limitu PID. PASS host.

## Bezpieczeństwo i ABI

BWS 107–109 pozostają zasobnikiem/powiadomieniami, 110 PCM, 111 magazynem, 112–117 funkcjami Tarczy, polityk, tożsamości i kontekstu IPC; dispatcher zachowuje osobną obsługę Tarczy oraz walidacje wersji, rozmiarów, pól zarezerwowanych i kopiowania pamięci użytkownika. Nie znaleziono kolizji numerów w sprawdzonych definicjach; stałe uchwyty usług były natomiast osiągalne jako wartości generatora IPC i są teraz pomijane. Test rzeczywistego BWS sprawdza przypadki Tapety, UI i systemowego endpointu oraz ograniczoną maskę w kontekście delegacji.

Mechanizmy PZB, domeny, generacje, własność i ograniczenia plików/sieci pozostają po stronie jądra. BWS 114/116 nie jest ogólną delegacją cross-domain; rezerwacje legacy pozostają ograniczeniem. Tarcza używa interakcji lokalnego operatora, co nie stanowi uwierzytelnienia administratora. Źródło i `docs/bursztynowa-tarcza/instrukcja.md` opisują politykę Tarczy jako **runtime, bez trwałości po restarcie**; nie przedstawiamy projektów trwałych polityk jako działającej implementacji. Tożsamość obrazu/loader i BWS 117 są zachowane; ich kompletna ocena oraz wszystkie warianty tożsamości produktu nie zostały ponownie zweryfikowane. Nie deklaruje się gotowości produkcyjnej ani braku podatności.

Nie zmieniano polityki Ring 3, NX, SMEP/SMAP ani flag stack protection. Hostowy test BUR v1/v2 sprawdził walidację, relokator W^X i 10 000 układów ASLR; test stack protector PASS. To nie jest pełna natywna macierz sprzętowa zabezpieczeń. Raport OTA-S1 opisuje PASS w wąskim zakresie hostowym, lecz test pełnego przebiegu instalacja/OTA jest BLOCKED; niniejsza integracja nie weryfikuje go ponownie.

## Budowa i testy

Produkcyjne ISO `.stage2b-build/integracja-etap1/BursztynOS.iso`: **50 843 648 B**, SHA-256 `f739cc229a7d90e0346b041a5991730b804a8aa70bb3bd9e57b2a6d459b9f798`. Publiczne jądro: 9 564 352 B, SHA-256 `7d5bdf490ec087dcc0b8be64bf71cb3f4e61820343c0a78192fd4c6170e761d6`. PASS `make -j1 iso`, Multiboot2, BSF i metadane wydania (625 plików, 0 ustaleń). Osobny nowy staging; budowa korzysta z istniejącego mechanizmu obiektów Makefile. Lista w ISO jest bajtowo zgodna z listą użytkownika. Faktyczna lista plików ISO, komenda linkera, tablica symboli oraz wyszukiwanie pełnych bajtów obu BMP nie wykazały tych plików/obiektów/symboli; sprawdzone znaczniki fixture powiadomień i syntetycznych nazw są nieobecne. Nie twierdzimy, że analiza wszystkich możliwych znaczników diagnostycznych jest wyczerpująca.

Host ASan/UBSan według istniejących receptur: parser/listy, Settings Stage 2 (22 628), Stage 2B, Tarcza GUI/kernel, domeny i runtime, delegacja i operator, rzeczywisty BWS sieciowy/plikowy, BWS 115/117, zasobnik, układ/motywy (2 734), bootstrap (25 mln kontroli w każdym wariancie), VirtIO (189), instalator i BSP2, dekoder BMP/ABI (41 018) oraz Desktop TTF (188 912): PASS. Konfiguracje sanitizerów nie były zmieniane. Pierwsza kompilacja Desktop TTF nie miała hostowej atrapy startu Tarczy; po jej dodaniu ponowny test PASS, oba logi zachowano. Mutacje Tarczy 4/4 i domen PZB 8/8 wykryte. Mutacje Settings 15/15 zakończyły się asercją, kontrola bazowa PASS. Pierwsze wywołanie bez wymaganego `--out` zakończyło się błędem argumentów, przed uruchomieniem mutacji; log zachowano.

QEMU Live produkcyjnego ISO: siedem kategorii, Tarcza z System i Start z rzeczywistym odświeżeniem BWS; toast i współistnienie z popupem, dialog przy odrzuceniu brokera, zmiana motywu, małe okno 800×480 i minimalizacja/przywrócenie PASS. Wygaszenie bez procesu Ustawień, całkowicie czarny obraz, wybudzenie klawiaturą i myszą, pochłonięcie kliknięcia Start i przywrócenie ustawienia „Nigdy” PASS. Wcześniejszy automat oczekiwał zamknięcia przed narysowaniem okna Tarczy i zakończył się timeoutem; późniejszy przebieg czekał na odświeżenie BWS i klatkę i przeszedł. Wyniki i zrzuty znajdują się w `.stage2b-build/integracja-etap1/qemu-live-verified/` oraz `qemu-settings/`, logi w `.integration-test/etap1/`.

Pozostaje NOT RUN: natywna odmowa PZB z raportem jądra w tej kompilacji, komplet DPI 125–200%, tryb VirtIO-GPU podczas wygaszenia, instalacja, restart zainstalowanego systemu i fizyczny sprzęt. Wcześniejsze timeouty AHCI/VirtIO-BLK ograniczają instalację; nie zmieniano limitów ani nie wykonywano kolejnych kampanii.

## Kontrola końcowa

`git ls-files -u`: brak wpisów. `git diff --check` i `git diff --cached --check`: PASS przed dodaniem niniejszego raportu. HEAD i MERGE_HEAD pozostają jak wyżej. Zmiany pochodzą ze scalenia, ośmiu rozstrzygnięć, ograniczonej poprawki IPC/PZB oraz testów i raportu; binarne obrazy BMP pozostają wyłącznie w `testy/fixtures/desktop_bmp/`. Ostateczny status i ewentualne kolejne wyniki znajdują się w uzupełnieniu poniżej.

Końcowy status Git (wszystkie wymienione zmiany w indeksie):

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
A  docs/ustawienia/raport-etap2-ustawienia-implementacja-2026-12-10.md
A  docs/ustawienia/raport-etap2-ustawienia.md
A  docs/ustawienia/raport-etap2b-ustawienia.md
A  docs/ustawienia/raport-testerzy-i-usuniecie-bmp.md
M  jadro/bws/bws_nowoczesne.cpp
M  jadro/bws/powiadomienia.h
M  jadro/bws/syscalls.cpp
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
M  narzedzia/desktop_qemu_lib.py
M  narzedzia/instalator/qemu_install.py
M  narzedzia/instalator/test_storage.cpp
M  narzedzia/install_private_image.py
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
A  testy/test_integracja_ustawienia_tarcza_qemu.py
A  testy/test_notifications_stage2b_lifecycle_qemu.py
A  testy/test_notifications_stage2b_qemu.py
M  testy/test_pzb_socket_host.cpp
A  testy/test_settings_stage2.cpp
A  testy/test_settings_stage2_qemu.py
A  testy/test_settings_stage2b_activity_qemu.py
A  testy/test_settings_stage2b_core.cpp
A  testy/test_settings_stage2b_dpi_qemu.py
A  testy/test_settings_stage2b_integration_qemu.py
A  testy/test_settings_stage2b_mutations.py
A  testy/test_settings_stage2b_network_qemu.py
M  testy/test_settings_themes_power.cpp
A  testy/test_testerzy_dpi_qemu.py
A  testy/test_testerzy_fixtures_qemu.py
A  testy/test_testerzy_live_bmp_qemu.py
A  testy/test_testerzy_qemu.py
A  testy/test_testerzy_runtime_qemu.py
M  testy/test_virtio_pci.cpp
M  testy/test_zasobnik_host.cpp
```
