// Faza 6-S.5a-VIRTIO-R: kontrakt wlasnosci deskryptora DMA, propagacja wyniku zwolnienia w sterownikach VirtIO,
// wymog wyciszenia DMA przed zwolnieniem. Tryb mock = polityka sterownika (wynik PMM wymuszany per PA); tryb PMM =
// produkcyjne dma.cpp + pmm.cpp. Zaden przypadek nie dowodzi zachowania sprzetu (HOST PASS IS NOT NATIVE PASS).
using WZR = WynikZwolnieniaRamki;

static void vr_zwolnij_zaparkowane(VirtioPciDevice& dev) {
    // Sprzatanie wylacznie fikstury hosta (pamiec procesu testu); nie modeluje zadnej sciezki jadra.
    for (unsigned i = 0; i < dev.dma_zatrzymanych; ++i) host_dma_pamiec_zwolnij(dev.dma_zatrzymane[i].virtual_address);
}

void test_virtio_r_descriptor_states_mock() {
    g_host_dma_wymus.clear();
    DmaBuffer a{};
    TEST_ASSERT(dma_wolny(a) && a.stan == DmaStan::PUSTY, "Nowy deskryptor PUSTY");
    TEST_ASSERT(host_dma_alloc(4096, 4096, &a) && dma_zywy(a), "Przydzial -> ZYWY");
    const DmaBuffer kopia_przed = a;
    TEST_ASSERT(!host_dma_alloc(4096, 4096, &a), "Nadpisanie deskryptora ZYWY odrzucone");
    TEST_ASSERT(a.physical_address == kopia_przed.physical_address && dma_zywy(a), "Tozsamosc zachowana po odmowie");
    DmaBuffer kopia = a;   // bajtowa kopia: tozsamosc diagnostyczna, bez prawa zwolnienia
    TEST_ASSERT(!dma_zywy(kopia), "Kopia nie jest ZYWA (prawo zwiazane z adresem deskryptora)");
    TEST_ASSERT(host_dma_free(&kopia) == WZR::ADRES_NIEPOPRAWNY, "Kopia nie zwalnia");
    TEST_ASSERT(dma_zywy(a) && g_host_dma_allocs.size() == 1, "Oryginal nienaruszony");
    TEST_ASSERT(host_dma_free(&a) == WZR::ZWOLNIONA && a.stan == DmaStan::ZWOLNIONY && a.physical_address == 0, "Zwolnienie");
    TEST_ASSERT(host_dma_free(&a) == WZR::ADRES_NIEPOPRAWNY && g_host_dma_allocs.empty(), "Powtorzenie bez efektu");
    TEST_ASSERT(host_dma_alloc(4096, 4096, &a), "ZWOLNIONY jest ponownie przydzielalny");

    for (WZR w : {WZR::ZATRZYMANA_BEZ_SANITYZACJI, WZR::PMM_NIEGOTOWY, WZR::ODMOWA_STRAZNIKA, WZR::NIE_ZARZADZANA}) {
        DmaBuffer b{};
        TEST_ASSERT(host_dma_alloc(8192, 4096, &b), "Przydzial");
        const uint64_t pa = b.physical_address;
        g_host_dma_wymus[pa] = w;
        TEST_ASSERT(host_dma_free(&b) == w && dma_terminalny(b), "Wynik niepotwierdzony -> stan terminalny");
        TEST_ASSERT(b.physical_address == pa && b.wynik == uint32_t(w), "PA i wynik zachowane");
        g_host_dma_wymus.clear();   // "warunki PMM sie zmienily"
        TEST_ASSERT(host_dma_free(&b) == w, "Terminalny: zapisany wynik, bez ponownej proby");
        TEST_ASSERT(!host_dma_alloc(4096, 4096, &b), "Terminalny nie staje sie przydzielalny");
        if (w == WZR::NIE_ZARZADZANA) {
            TEST_ASSERT(b.stan == DmaStan::ANOMALIA && !b.virtual_address && b.page_count == 0, "Anomalia: VA/zakres wymazane");
        } else {
            TEST_ASSERT(b.virtual_address && b.page_count == 2, "Zatrzymany/nierozstrzygniety: VA i zakres zachowane");
            TEST_ASSERT(b.stan == (w == WZR::ZATRZYMANA_BEZ_SANITYZACJI ? DmaStan::ZATRZYMANY : DmaStan::NIEROZSTRZYGNIETY), "Klasa stanu");
            host_dma_pamiec_zwolnij(b.virtual_address);
        }
    }
    TEST_ASSERT(host_dma_free(&a) == WZR::ZWOLNIONA && g_host_dma_allocs.empty(), "Sprzatanie");
}

void test_virtio_r_quiescence_flag() {
    VirtioPciDevice dev{};
    TEST_ASSERT(setup_mock_blk_device(&dev, 2048, 512), "Probe");
    TEST_ASSERT(virtio_pci_dma_wyciszone(&dev), "Przed DRIVER_OK: brak konsumpcji buforow (VirtIO 1.x 3.1.1)");
    virtio_pci_set_status(&dev, VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER);
    TEST_ASSERT(virtio_pci_dma_wyciszone(&dev), "Bez DRIVER_OK nadal wyciszone");
    virtio_pci_set_status(&dev, VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER | VIRTIO_STATUS_FEATURES_OK | VIRTIO_STATUS_DRIVER_OK);
    TEST_ASSERT(!virtio_pci_dma_wyciszone(&dev), "Po DRIVER_OK: DMA moze byc aktywne");
    g_mock.ignore_reset = true;
    virtio_pci_set_status(&dev, 0);
    TEST_ASSERT(!virtio_pci_dma_wyciszone(&dev), "Zadanie resetu nie jest wyciszeniem");
    DmaBuffer b{};
    TEST_ASSERT(virtio_dma_przydziel(&dev, 4096, 4096, &b), "Przydzial");
    const uint64_t pa = b.physical_address;
    const uint64_t przed = dma_zatrzymane_bez_wyciszenia();
    TEST_ASSERT(!virtio_dma_zwolnij(&dev, &b), "Brak wyciszenia -> brak zwolnienia");
    TEST_ASSERT(dma_wolny(b) && dev.dma_terminalny && dev.dma_zatrzymanych == 1, "Deskryptor zaparkowany u wlasciciela");
    TEST_ASSERT(dev.dma_zatrzymane[0].physical_address == pa && dev.dma_zatrzymane[0].stan == DmaStan::ZATRZYMANY &&
                dev.dma_zatrzymane[0].wynik == DMA_WYNIK_BRAK_WYCISZENIA, "Dokladna tozsamosc i przyczyna");
    TEST_ASSERT(dma_zatrzymane_bez_wyciszenia() == przed + 1 && g_host_dma_allocs.size() == 1, "Pamiec nie wrocila do puli");
    g_mock.ignore_reset = false;
    virtio_pci_set_status(&dev, 0);
    TEST_ASSERT(virtio_pci_dma_wyciszone(&dev), "Potwierdzony reset (status 0) = wyciszenie");
    TEST_ASSERT(!virtio_dma_przydziel(&dev, 4096, 4096, &b) && dma_wolny(b), "Urzadzenie terminalne: brak nowych przydzialow");
    TEST_ASSERT(virtqueue_create(&dev, 0) == nullptr, "Urzadzenie terminalne: brak nowych kolejek");
    vr_zwolnij_zaparkowane(dev);
}

void test_virtio_r_blk_partial_cleanup_and_no_restart() {
    virtio_blk_reset_all();
    g_host_dma_wymus.clear();
    VirtioPciDevice dev{};
    TEST_ASSERT(setup_mock_blk_device(&dev, 2048, 512), "Probe");
    TEST_ASSERT(virtio_blk_init(&dev), "Init");
    VirtioBlkDriver* drv = virtio_blk_get_driver(0);
    const uint64_t ctrl_pa = drv->ctrl_paddr, data_pa = drv->data_paddr;
    g_host_dma_wymus[ctrl_pa] = WZR::ZATRZYMANA_BEZ_SANITYZACJI;
    TEST_ASSERT(!virtio_blk_reset(drv), "Potwierdzony reset + odmowa PMM dla ctrl -> wynik false");
    TEST_ASSERT(dev.dma_terminalny && dev.dma_zatrzymanych == 1 && dev.dma_zatrzymane[0].physical_address == ctrl_pa, "ctrl zaparkowany");
    TEST_ASSERT(g_host_dma_allocs.size() == 1 && g_host_dma_allocs[0].paddr == ctrl_pa, "Pozostale bufory (kolejka, data) zwolnione");
    TEST_ASSERT(data_pa != ctrl_pa && dma_wolny(drv->ctrl_dma) && dma_wolny(drv->data_dma), "Wlasciciel nie trzyma kopii");
    g_host_dma_wymus.clear();
    const uint32_t przed = virtio_blk_get_count();
    TEST_ASSERT(!virtio_blk_init(&dev), "Urzadzenie terminalne nie jest restartowane");
    TEST_ASSERT(virtio_blk_get_count() <= przed, "Brak nowej rejestracji");
    VirtioPciDevice kopia_pci = dev;
    TEST_ASSERT(!virtio_pci_probe(dev.bus, dev.slot, dev.func, &dev, 0), "Ponowny probe na urzadzeniu z zaparkowanym DMA odrzucony");
    TEST_ASSERT(dev.dma_zatrzymanych == kopia_pci.dma_zatrzymanych && dev.dma_terminalny, "Park nienaruszony");
    vr_zwolnij_zaparkowane(dev);
    virtio_blk_reset_all();
}

void test_virtio_r_pmm_backed_driver_lifecycle() {
    g_host_dma_wymus.clear();
    InitMultiboot mb; mb.ram(0x3000000, 0x40000); mb.finish();
    const uint64_t wolne = pmm_pobierz_wolne_ramki();
    const uint64_t prz = g_host_dma_przydzialy_pmm, zw = g_host_dma_zwolnienia_pmm, ok = g_host_dma_okna;
    g_use_pmm_dma = true;
    virtio_blk_reset_all();
    VirtioPciDevice dev{};
    TEST_ASSERT(setup_mock_blk_device(&dev, 2048, 512), "Probe");
    TEST_ASSERT(virtio_blk_init(&dev), "Init na produkcyjnym DMA/PMM");
    VirtioBlkDriver* drv = virtio_blk_get_driver(0);
    TEST_ASSERT(drv->ctrl_paddr >= 0x3000000 && drv->ctrl_paddr < 0x3040000 && !CzyRamkaWolna(drv->ctrl_paddr), "PA z PMM");
    TEST_ASSERT(pmm_pobierz_wolne_ramki() < wolne, "Ramki zajete");
    uint8_t buf[512]{};
    TEST_ASSERT(drv->bdev.read(0, 1, buf) == BlockError::Ok, "I/O na buforach PMM");
    TEST_ASSERT(virtio_blk_reset(drv), "Reset potwierdzony i zwolnienie potwierdzone");
    TEST_ASSERT(pmm_pobierz_wolne_ramki() == wolne, "Bilans zero na sciezce sukcesu");
    TEST_ASSERT(g_host_dma_przydzialy_pmm > prz && g_host_dma_zwolnienia_pmm > zw && g_host_dma_okna > ok, "Sciezka PMM wykonana");
    TEST_ASSERT(g_host_dma_allocs.empty() && dev.dma_zatrzymanych == 0 && !dev.dma_terminalny, "Brak parkowania");
    virtio_blk_reset_all();
    g_use_pmm_dma = false;
}

void test_virtio_r_pmm_stale_descriptor_other_owner() {
    InitMultiboot mb; mb.ram(0x3000000, 0x10000); mb.finish();
    g_use_pmm_dma = true;
    DmaBuffer a{};
    TEST_ASSERT(host_dma_alloc(4096, 4096, &a), "Wlasciciel A");
    DmaBuffer stara = a;   // np. pozostawiona kopia w strukturze sterownika
    const uint64_t pa = a.physical_address;
    TEST_ASSERT(host_dma_free(&a) == WZR::ZWOLNIONA && CzyRamkaWolna(pa), "A zwolnione");
    DmaBuffer b{};
    TEST_ASSERT(host_dma_alloc(4096, 4096, &b) && b.physical_address == pa, "Ta sama PA przydzielona wlascicielowi B");
    const uint64_t odm = dma_odmowy_bez_uprawnien(), wolne = pmm_pobierz_wolne_ramki();
    TEST_ASSERT(host_dma_free(&stara) == WZR::ADRES_NIEPOPRAWNY, "Nieaktualna kopia nie zwalnia ramki B");
    TEST_ASSERT(dma_odmowy_bez_uprawnien() == odm + 1 && !CzyRamkaWolna(pa) && pmm_pobierz_wolne_ramki() == wolne, "Bez wywolania PMM");
    stara.stan = DmaStan::ZYWY;   // sfalszowany stan bez prawa (adres deskryptora)
    TEST_ASSERT(host_dma_free(&stara) == WZR::ADRES_NIEPOPRAWNY && !CzyRamkaWolna(pa), "Stan bez wlasciciela nie daje prawa");
    TEST_ASSERT(dma_zywy(b) && host_dma_free(&b) == WZR::ZWOLNIONA && CzyRamkaWolna(pa), "B zwalnia swoja ramke");
    g_use_pmm_dma = false;
}

void test_virtio_r_pmm_terminal_and_anomaly() {
    InitMultiboot mb; mb.ram(0x3000000, 0x10000); mb.finish();
    g_use_pmm_dma = true;
    // Anomalia: deskryptor ZYWY (wlasciciel==this) z PA poza RAM zarzadzanym przez PMM - sfalszowany w tescie.
    DmaBuffer f{};
    f.physical_address = 0x5000000; f.size = 4096; f.page_count = 1; f.stan = DmaStan::ZYWY; f.wlasciciel = &f;
    const uint64_t an = dma_bufory_anomalne();
    const WZR w = host_dma_free(&f);
    TEST_ASSERT(WlasnoscRamek::skutek(w) == WlasnoscRamek::Skutek::ANOMALIA, "PMM: ramka nie-wlasna -> anomalia");
    TEST_ASSERT(f.stan == DmaStan::ANOMALIA && f.physical_address == 0x5000000 && f.page_count == 0, "Anomalia: PA zachowana diagnostycznie");
    TEST_ASSERT(dma_bufory_anomalne() == an + 1, "Licznik anomalii");
    const uint64_t term = dma_odmowy_terminalne();
    TEST_ASSERT(host_dma_free(&f) == w && dma_odmowy_terminalne() == term + 1, "Ponowne zwolnienie anomalii: zapisany wynik bez PMM");
    TEST_ASSERT(!host_dma_alloc(4096, 4096, &f), "Anomalia nie jest przydzielalna");
    // Zwolnienie podwojne przez deskryptor sfalszowany po zwolnieniu -> JUZ_WOLNA -> ANOMALIA (nie liczone jako zwolnienie).
    DmaBuffer g{};
    TEST_ASSERT(host_dma_alloc(4096, 4096, &g), "Przydzial");
    const uint64_t pg = g.physical_address;
    void* const vg = g.virtual_address;
    TEST_ASSERT(host_dma_free(&g) == WZR::ZWOLNIONA, "Zwolnienie");
    const uint64_t wolne = pmm_pobierz_wolne_ramki();
    DmaBuffer h{}; h.physical_address = pg; h.virtual_address = vg; h.size = 4096; h.page_count = 1; h.stan = DmaStan::ZYWY; h.wlasciciel = &h;
    TEST_ASSERT(dma_release_wynik(&h) == WZR::JUZ_WOLNA && h.stan == DmaStan::ANOMALIA && pmm_pobierz_wolne_ramki() == wolne, "Brak zmiany bilansu");
    g_use_pmm_dma = false;
}

void test_virtio_r_pmm_before_hhdm_rollback() {
    // Przydzial przed publikacja HHDM: PMM nie udostepnia wskaznika -> wycofanie przez PMM -> ZATRZYMANA (R-B1).
    InitMultiboot mb; mb.publikuj_hhdm = false; mb.ram(0x3000000, 0x10000); mb.finish();
    g_use_pmm_dma = true;
    const uint64_t wolne = pmm_pobierz_wolne_ramki(), zatrz = dma_bufory_zatrzymane();
    DmaBuffer a{};
    TEST_ASSERT(!host_dma_alloc(4096, 4096, &a), "Brak wskaznika przed publikacja HHDM");
    TEST_ASSERT(a.stan == DmaStan::ZATRZYMANY && a.physical_address && !CzyRamkaWolna(a.physical_address), "Wycofanie zachowane w deskryptorze");
    TEST_ASSERT(a.wynik == uint32_t(WZR::ZATRZYMANA_BEZ_SANITYZACJI) && dma_bufory_zatrzymane() == zatrz + 1, "Wynik i licznik");
    TEST_ASSERT(pmm_pobierz_wolne_ramki() == wolne - 1, "Ramka nie wrocila (zatrzymanie celowe, nie wyciek ani zwolnienie)");
    const uint64_t pa = a.physical_address;
    PmmUstawDirectMapAktywny();   // warunki PMM sie zmienily
    TEST_ASSERT(host_dma_free(&a) == WZR::ZATRZYMANA_BEZ_SANITYZACJI && !CzyRamkaWolna(pa), "Brak automatycznej ponownej proby");
    TEST_ASSERT(!host_dma_alloc(4096, 4096, &a) && a.physical_address == pa, "Deskryptor terminalny nie jest nadpisywany");
    // Driver-level: wycofanie w virtio_dma_przydziel parkuje deskryptor w urzadzeniu.
    InitMultiboot mb2; mb2.publikuj_hhdm = false; mb2.ram(0x3000000, 0x10000); mb2.finish();
    VirtioPciDevice dev{};
    DmaBuffer d{};
    TEST_ASSERT(!virtio_dma_przydziel(&dev, 4096, 4096, &d) && dma_wolny(d), "Odmowa");
    TEST_ASSERT(dev.dma_terminalny && dev.dma_zatrzymanych == 1 && dev.dma_zatrzymane[0].stan == DmaStan::ZATRZYMANY, "Zaparkowany w wlascicielu");
    g_use_pmm_dma = false;
}

// Odrzucenie DRIVER_OK: zapis DRIVER_OK mogl uaktywnic DMA, wiec sterownik resetuje urzadzenie PRZED zwolnieniem buforow.
// Model: urzadzenie potwierdza reset (status 0) -> bufory zwolnione, urzadzenie nie jest terminalne.
void test_virtio_r_driver_ok_rejected_reset_before_release() {
    g_host_dma_wymus.clear();
    virtio_blk_reset_all();
    {
        VirtioPciDevice dev{};
        TEST_ASSERT(setup_mock_blk_device(&dev, 2048, 512), "Probe blk");
        g_mock.allow_driver_ok = false;
        const size_t przed = g_host_dma_allocs.size();
        TEST_ASSERT(!virtio_blk_init(&dev), "blk: DRIVER_OK odrzucone");
        TEST_ASSERT(g_host_dma_allocs.size() == przed && !dev.dma_terminalny && dev.dma_zatrzymanych == 0,
                    "blk: reset potwierdzony przed zwolnieniem - bufory zwolnione, urzadzenie nie terminalne");
        TEST_ASSERT(virtio_pci_dma_wyciszone(&dev), "blk: wyciszenie potwierdzone odczytem statusu 0");
        g_mock.allow_driver_ok = true;
        virtio_blk_reset_all();
    }
    {
        VirtioPciDevice dev{};
        TEST_ASSERT(setup_mock_gpu_device(&dev), "Probe gpu");
        g_mock.allow_driver_ok = false;
        const size_t przed = g_host_dma_allocs.size();
        TEST_ASSERT(!virtio_gpu_init(&dev), "gpu: DRIVER_OK odrzucone");
        TEST_ASSERT(g_host_dma_allocs.size() == przed && !dev.dma_terminalny && dev.dma_zatrzymanych == 0,
                    "gpu: reset potwierdzony przed zwolnieniem - bufory zwolnione, urzadzenie nie terminalne");
        g_mock.allow_driver_ok = true;
        virtio_gpu_reset_all();
    }
}
