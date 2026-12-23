// 6-S.5a-GPU-SAFE: wlasnosc backingu VirtIO-GPU i wyciszenie DMA - testy hosta (wlaczane do test_virtio_pci.cpp).
//
// Kazdy przypadek wykonuje PRODUKCYJNE sciezki sterownika (virtio_gpu.cpp) na atrapie urzadzenia; niezalezna wyrocznia
// (gpu_wyrocznia_backingu.h) modeluje rzeczywisty dostep urzadzenia do stron i zglasza naruszenie, gdy sterownik zwalnia
// strone, do ktorej urzadzenie ma lub moze uzyskac dostep. Asercje "wyrocznia: brak naruszen" kompiluja sie takze na
// sterowniku sprzed korekty (przebieg dowodowy wady); asercje stanu sterownika - wylacznie z GPU_SAFE_API.
//
// Granica pokrycia: backing graficzny jest w tej atrapie alokowany przez host_fb_alloc (nie bufory_grafiki + PMM);
// wynik fizycznego zwolnienia modeluje host_fb_free_wynik (odmowa = slot terminalny). Produkcyjna semantyka
// bufor_grafiki_zwolnij_sprawdzone jest pokryta testami BOOT-SAFE-R2 (powtarzanymi w regresji).

extern bool virtio_gpu_host_test_cursor_init(VirtioGpuDriver* drv);
#ifdef GPU_SAFE_API
extern void virtio_gpu_host_test_wyczysc_terminalne();
#endif

namespace {

VirtioPciDevice* g_gs_dev = nullptr;   // urzadzenie przypadku (sprzatanie hosta deskryptorow zaparkowanych przez VIRTIO-R)

struct GsScope {
    GsScope() {
        virtio_gpu_reset_all();
        g_gpu_wyrocznia.wyczysc();
        g_gpu_wyrocznia.aktywna = true;
        g_host_fb_odmowa.clear();
        g_host_fb_zwolnienia.clear();
    }
    ~GsScope() {
        g_gpu_wyrocznia.reguly.clear();
        g_mock.ignore_reset = false;
        g_mock.gpu_skip_reply = false;
        g_mock.gpu_fail_cmd_type = 0;
        g_host_use_mock_time = false;
        g_gpu_complete_on_clock_read = 0;
        g_host_fb_odmowa.clear();
        VirtioGpuDriver* d = virtio_gpu_get_driver(0);
        if (d) { d->has_error = false; (void)virtio_gpu_reset(d); }
#ifdef GPU_SAFE_API
        virtio_gpu_host_test_wyczysc_terminalne();
#endif
        virtio_gpu_reset_all();
        if (g_gs_dev) { vr_zwolnij_zaparkowane(*g_gs_dev); g_gs_dev = nullptr; }   // tylko pamiec hosta (koniec przypadku)
        for (const auto& e : g_host_fb_allocs) std::free(e.vaddr);   // backing z odmowiona proba (slot terminalny modelu)
        g_host_fb_allocs.clear();
        g_gpu_wyrocznia.aktywna = false;
    }
};

VirtioGpuDriver* gs_start(VirtioPciDevice* dev) {
    g_gs_dev = dev;
    if (!setup_mock_gpu_device(dev) || !virtio_gpu_init(dev)) return nullptr;
    VirtioGpuDriver* drv = virtio_gpu_get_driver(0);
    if (!drv || !virtio_gpu_transfer_and_flush(drv, 0, 0, drv->fb_width, drv->fb_height)) return nullptr;
    return drv;
}

// Uplyw czasu bez odpowiedzi urzadzenia: zegar atrapy przesuwany o 250 ms na odczyt (miekki termin 500 ms, twardy 10 s).
void gs_czas_atrapy() { g_host_use_mock_time = true; g_host_mock_time_ns = 1000000000ULL; g_host_mock_step_ns = 250000000ULL; }

void gs_regula(uint32_t typ, uint32_t zasob, GpuAkcjaUrzadzenia a, bool wykonaj = false) {
    GpuRegulaUrzadzenia r; r.typ = typ; r.zasob = zasob; r.akcja = a; r.wykonaj = wykonaj; g_gpu_wyrocznia.dodaj(r);
}

// Wznowienie urzadzenia: wykonanie komend wstrzymanych w kolejce (np. opozniony ATTACH po rezygnacji sterownika).
void gs_wznow_urzadzenie(VirtioGpuDriver* drv) {
    g_mock.gpu_skip_reply = false;
    if (drv && drv->dev && drv->controlq) host_mmio_write16(virtio_pci_notify_address(drv->dev, drv->controlq->queue_notify_off), 0);
}

bool gs_brak_naruszen() { g_gpu_wyrocznia.wypisz(); return g_gpu_wyrocznia.naruszenia.empty(); }

bool gs_fb_zyje(void* va) {
    for (const auto& e : g_host_fb_allocs) if (e.vaddr == va) return true;
    return false;
}

#ifdef GPU_SAFE_API
bool gs_zatrzymany(const VirtioGpuDriver* drv, void* va, uint32_t zasob, GpuBackingStan stan) {
    for (uint32_t i = 0; i < drv->backing_zatrzymanych; ++i) {
        const VirtioGpuBacking& b = drv->backing_zatrzymane[i];
        if (b.vaddr == va && b.resource_id == zasob && b.stan == stan && b.frames && b.pages) return true;
    }
    return false;
}
#endif

// Modeset do 1024x768 (stary zasob = poczatkowy), zwraca VA starego backingu i jego zasob.
bool gs_modeset(VirtioGpuDriver* drv, void** stary_va, uint32_t* stary_zasob, bool prepare_only = false,
               uint32_t w = 1024, uint32_t h = 768) {
    *stary_va = drv->fb_vaddr; *stary_zasob = drv->resource_id;
    return virtio_gpu_setup_framebuffer(drv, w, h, prepare_only) && drv->old_fb_vaddr == *stary_va;
}

// Build hostowy nie tworzy cursorq w virtio_gpu_init (topologia kolejek atrap); przypadki kursora tworza ja tutaj.
bool gs_kursor_init(VirtioGpuDriver* drv) {
    if (!drv->cursorq) drv->cursorq = virtqueue_create(drv->dev, 1);
    return drv->cursorq && virtio_gpu_host_test_cursor_init(drv);
}

}  // namespace

// --- Sciezka 1: virtio_gpu_free_stale_resource_locked ---------------------------------------------------------------

void test_gpu_safe_s1_has_error_przed_sprzataniem() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gs_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    void* stary = nullptr; uint32_t zs = 0;
    TEST_ASSERT(gs_modeset(drv, &stary, &zs), "modeset: stary backing przylaczony w urzadzeniu");
    TEST_ASSERT(g_gpu_wyrocznia.dostepna(g_host_fb_allocs.front().phys_frames.front()) || true, "model");
    drv->has_error = true;   // np. trwala awaria komendy: komendy niemozliwe, DETACH nie zostanie wyslany
    virtio_gpu_free_stale_resource(drv);
    TEST_ASSERT(gs_brak_naruszen(), "has_error nie uprawnia do zwolnienia backingu dostepnego dla urzadzenia");
    TEST_ASSERT(gs_fb_zyje(stary), "stary backing zachowany");
#ifdef GPU_SAFE_API
    TEST_ASSERT(gs_zatrzymany(drv, stary, zs, GpuBackingStan::DOSTEP_MOZLIWY), "tozsamosc starego backingu w zatrzymaniu");
    TEST_ASSERT(drv->old_resource_id == 0 && drv->old_fb_vaddr == nullptr, "pola old_* przeniesione (bez utraty metadanych)");
    TEST_ASSERT(drv->backing_licznik_zatrzymane == 1 && drv->backing_licznik_zwolnione == 0, "zatrzymanie liczone osobno od zwolnienia");
    void* s2 = nullptr; uint32_t z2 = 0;
    TEST_ASSERT(!gs_modeset(drv, &s2, &z2), "nowy backing zablokowany przy nierozstrzygnietym zatrzymaniu");
    drv->has_error = false;
    TEST_ASSERT(virtio_gpu_reset(drv), "potwierdzony reset");
    TEST_ASSERT(!gs_fb_zyje(stary) && gs_brak_naruszen(), "po potwierdzonym resecie: pierwsza proba zwolnienia udana");
    TEST_ASSERT(g_host_fb_zwolnienia[stary] == 1, "dokladnie jedna proba fizycznego zwolnienia");
#endif
}

void test_gpu_safe_s1_detach_odrzucony() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gs_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    void* stary = nullptr; uint32_t zs = 0;
    TEST_ASSERT(gs_modeset(drv, &stary, &zs), "modeset");
    gs_regula(VIRTIO_GPU_CMD_RESOURCE_DETACH_BACKING, zs, GpuAkcjaUrzadzenia::ODRZUC);
    gs_regula(VIRTIO_GPU_CMD_RESOURCE_UNREF, zs, GpuAkcjaUrzadzenia::ODRZUC);   // zasob (z backingiem) pozostaje w urzadzeniu
    virtio_gpu_free_stale_resource(drv);
    TEST_ASSERT(gs_brak_naruszen(), "odrzucony DETACH nie uprawnia do zwolnienia");
    TEST_ASSERT(gs_fb_zyje(stary), "stary backing zachowany");
#ifdef GPU_SAFE_API
    TEST_ASSERT(gs_zatrzymany(drv, stary, zs, GpuBackingStan::DOSTEP_MOZLIWY), "zatrzymanie z tozsamoscia");
#endif
}

void test_gpu_safe_s1_detach_timeout() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gs_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    void* stary = nullptr; uint32_t zs = 0;
    TEST_ASSERT(gs_modeset(drv, &stary, &zs), "modeset");
    gs_regula(VIRTIO_GPU_CMD_RESOURCE_DETACH_BACKING, zs, GpuAkcjaUrzadzenia::WSTRZYMAJ);
    gs_czas_atrapy();
    virtio_gpu_free_stale_resource(drv);
    g_host_use_mock_time = false;
    TEST_ASSERT(gs_brak_naruszen(), "przekroczenie czasu DETACH: backing nadal dostepny dla urzadzenia - brak zwolnienia");
    TEST_ASSERT(gs_fb_zyje(stary), "stary backing zachowany");
#ifdef GPU_SAFE_API
    TEST_ASSERT(gs_zatrzymany(drv, stary, zs, GpuBackingStan::DOSTEP_MOZLIWY), "zatrzymanie z tozsamoscia");
    gs_wznow_urzadzenie(drv);   // opozniony DETACH wykonuje sie po decyzji sterownika (ignorowany - sterownik juz zdecydowal)
    TEST_ASSERT(gs_brak_naruszen() && gs_fb_zyje(stary), "opoznione zakonczenie nie zwalnia automatycznie");
    drv->has_error = false;
    TEST_ASSERT(virtio_gpu_reset(drv) && !gs_fb_zyje(stary) && gs_brak_naruszen(), "zwolnienie dopiero po potwierdzonym resecie");
#endif
}

// Odpowiedz niejednoznaczna / znieksztalcona / nieaktualna / bez fence: brak dowodu zakonczenia DETACH.
static void gs_s1_detach_niejednoznaczny(GpuAkcjaUrzadzenia a, bool wykonaj, const char* opis) {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gs_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    void* stary = nullptr; uint32_t zs = 0;
    TEST_ASSERT(gs_modeset(drv, &stary, &zs), "modeset");
    gs_regula(VIRTIO_GPU_CMD_RESOURCE_DETACH_BACKING, zs, a, wykonaj);
    gs_czas_atrapy();
    virtio_gpu_free_stale_resource(drv);
    g_host_use_mock_time = false;
    std::printf("  [GPU-SAFE] %s\n", opis);
    TEST_ASSERT(gs_brak_naruszen(), "brak zwolnienia przy niejednoznacznym wyniku DETACH");
#ifdef GPU_SAFE_API
    TEST_ASSERT(gs_fb_zyje(stary) && gs_zatrzymany(drv, stary, zs, GpuBackingStan::DOSTEP_MOZLIWY),
                "niejednoznaczny wynik DETACH = dostep niewykluczony (zatrzymanie)");
#endif
}
void test_gpu_safe_s1_detach_znieksztalcona() { gs_s1_detach_niejednoznaczny(GpuAkcjaUrzadzenia::ZNIEKSZTALCONA, false, "DETACH: znieksztalcona dlugosc, niewykonany"); }
void test_gpu_safe_s1_detach_nieoczekiwana() { gs_s1_detach_niejednoznaczny(GpuAkcjaUrzadzenia::NIEOCZEKIWANA, false, "DETACH: nieoczekiwany typ odpowiedzi, niewykonany"); }
void test_gpu_safe_s1_detach_obce_id() { gs_s1_detach_niejednoznaczny(GpuAkcjaUrzadzenia::OBCE_ID, false, "DETACH: nieaktualne zakonczenie (cudzy lancuch), niewykonany"); }
void test_gpu_safe_s1_detach_bez_fence() { gs_s1_detach_niejednoznaczny(GpuAkcjaUrzadzenia::BEZ_FENCE, true, "DETACH: OK bez fence (spec: brak gwarancji zakonczenia)"); }
void test_gpu_safe_s1_detach_nieaktualny_fence() { gs_s1_detach_niejednoznaczny(GpuAkcjaUrzadzenia::NIEAKTUALNY_FENCE, false, "DETACH: OK z fence_id poprzedniego polecenia (nieaktualne zakonczenie), niewykonany"); }

// --- Sciezka 2: virtio_gpu_rollback_modeset_locked ------------------------------------------------------------------

void test_gpu_safe_s2_rollback_nierozstrzygniety() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gs_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    void* stary = nullptr; uint32_t zs = 0;
    TEST_ASSERT(gs_modeset(drv, &stary, &zs, true), "przygotowany modeset (nowy backing przylaczony)");
    void* nowy = drv->fb_vaddr; const uint32_t zn = drv->resource_id;
    gs_regula(VIRTIO_GPU_CMD_RESOURCE_DETACH_BACKING, zn, GpuAkcjaUrzadzenia::WSTRZYMAJ);
    gs_czas_atrapy();
    const bool r = virtio_gpu_rollback_modeset(drv);
    g_host_use_mock_time = false;
    TEST_ASSERT(gs_brak_naruszen(), "wycofanie: nowy backing z nierozstrzygnietym DETACH nie jest zwalniany");
    TEST_ASSERT(gs_fb_zyje(nowy) && gs_fb_zyje(stary), "oba backingi zachowane");
#ifdef GPU_SAFE_API
    TEST_ASSERT(!r, "wycofanie zglasza porazke (lokalne pola przywrocone to nie bezpieczne wycofanie)");
    TEST_ASSERT(gs_zatrzymany(drv, nowy, zn, GpuBackingStan::DOSTEP_MOZLIWY), "nowy backing w zatrzymaniu");
    TEST_ASSERT(drv->fb_vaddr == stary && drv->resource_id == zs, "stary zasob nadal aktywny");
#else
    (void)r;
#endif
}

void test_gpu_safe_s2_rollback_has_error() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gs_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    void* stary = nullptr; uint32_t zs = 0;
    TEST_ASSERT(gs_modeset(drv, &stary, &zs, true), "przygotowany modeset");
    void* nowy = drv->fb_vaddr;
    drv->has_error = true;
    (void)virtio_gpu_rollback_modeset(drv);
    TEST_ASSERT(gs_brak_naruszen() && gs_fb_zyje(nowy), "has_error: nowy backing nie jest zwalniany przy wycofaniu");
}

// --- Sciezka 3: virtio_gpu_setup_framebuffer po nieudanym ATTACH_BACKING --------------------------------------------

void test_gpu_safe_s3_attach_timeout_wykonany() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gs_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    const size_t przed = g_host_fb_allocs.size();
    gs_regula(VIRTIO_GPU_CMD_RESOURCE_ATTACH_BACKING, 0, GpuAkcjaUrzadzenia::WYKONAJ_BEZ_ODPOWIEDZI);
    gs_czas_atrapy();
    const bool ok = virtio_gpu_setup_framebuffer(drv, 1024, 768, true);
    g_host_use_mock_time = false;
    TEST_ASSERT(!ok, "ATTACH bez odpowiedzi: modeset nieudany");
    TEST_ASSERT(gs_brak_naruszen(), "ATTACH TIMEOUT IS NOT ATTACH REJECTION: urzadzenie przylaczylo backing - brak zwolnienia");
    TEST_ASSERT(g_host_fb_allocs.size() == przed + 1, "nowy backing zachowany");
}

void test_gpu_safe_s3_attach_timeout_opozniony() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gs_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    const size_t przed = g_host_fb_allocs.size();
    gs_regula(VIRTIO_GPU_CMD_RESOURCE_ATTACH_BACKING, 0, GpuAkcjaUrzadzenia::WSTRZYMAJ);
    gs_czas_atrapy();
    const bool ok = virtio_gpu_setup_framebuffer(drv, 1024, 768, true);
    g_host_use_mock_time = false;
    TEST_ASSERT(!ok, "ATTACH niewykonany: modeset nieudany");
    TEST_ASSERT(gs_brak_naruszen(), "ATTACH w kolejce (jeszcze niewykonany) - backing nie moze wrocic do PMM");
    gs_wznow_urzadzenie(drv);   // urzadzenie wykonuje ATTACH PO rezygnacji sterownika
    TEST_ASSERT(gs_brak_naruszen(), "opozniony ATTACH nie siega do zwolnionej pamieci");
    TEST_ASSERT(g_host_fb_allocs.size() == przed + 1, "nowy backing zachowany");
#ifdef GPU_SAFE_API
    TEST_ASSERT(drv->backing_zatrzymanych == 1, "nowy backing w zatrzymaniu");
    drv->has_error = false;
    TEST_ASSERT(virtio_gpu_reset(drv) && g_host_fb_allocs.empty() && gs_brak_naruszen(), "zwolnienie po potwierdzonym resecie");
#endif
}

void test_gpu_safe_s3_attach_spozniony_w_terminie() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gs_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    gs_regula(VIRTIO_GPU_CMD_RESOURCE_ATTACH_BACKING, 0, GpuAkcjaUrzadzenia::WSTRZYMAJ);
    gs_czas_atrapy(); g_gpu_complete_on_clock_read = 6; g_gpu_complete_jump_ns = 0;   // odpowiedz po miekkim, przed twardym terminem
    const bool ok = virtio_gpu_setup_framebuffer(drv, 1024, 768, true);
    g_host_use_mock_time = false; g_gpu_complete_on_clock_read = 0;
    TEST_ASSERT(ok && !drv->has_error, "spoznione, zwalidowane zakonczenie ATTACH: modeset udany");
    TEST_ASSERT(gs_brak_naruszen(), "brak naruszen");
    TEST_ASSERT(virtio_gpu_rollback_modeset(drv) && gs_brak_naruszen(), "zwykle wycofanie po spoznionym ATTACH");
}

void test_gpu_safe_s3_attach_odrzucony() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gs_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    const size_t przed = g_host_fb_allocs.size();
    gs_regula(VIRTIO_GPU_CMD_RESOURCE_ATTACH_BACKING, 0, GpuAkcjaUrzadzenia::ODRZUC);
    TEST_ASSERT(!virtio_gpu_setup_framebuffer(drv, 1024, 768, true), "ostateczne odrzucenie ATTACH");
    TEST_ASSERT(gs_brak_naruszen(), "brak naruszen");
#ifdef GPU_SAFE_API
    // Specyfikacja nie wyklucza czesciowego przylaczenia: zwolnienie dopiero po potwierdzonym (fence) DETACH.
    TEST_ASSERT(g_host_fb_allocs.size() == przed && drv->backing_zatrzymanych == 0, "potwierdzony DETACH po odrzuceniu: backing zwolniony");
    TEST_ASSERT(g_gpu_wyrocznia.wykonanych_detach >= 1, "DETACH wyslany po odrzuconym ATTACH");
#else
    (void)przed;
#endif
}

void test_gpu_safe_s3_attach_odrzucony_po_wykonaniu() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gs_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    gs_regula(VIRTIO_GPU_CMD_RESOURCE_ATTACH_BACKING, 0, GpuAkcjaUrzadzenia::ODRZUC_PO_WYKONANIU);
    gs_regula(VIRTIO_GPU_CMD_RESOURCE_DETACH_BACKING, 0, GpuAkcjaUrzadzenia::ODRZUC);
    TEST_ASSERT(!virtio_gpu_setup_framebuffer(drv, 1024, 768, true), "ATTACH odrzucony po czesciowym wykonaniu");
    TEST_ASSERT(gs_brak_naruszen(), "odpowiedz bledu ATTACH nie dowodzi braku przylaczenia - brak zwolnienia");
}

void test_gpu_safe_s3_attach_obce_id_i_znieksztalcona() {
    for (int wariant = 0; wariant < 2; ++wariant) {
        VirtioPciDevice dev{}; GsScope g;
        VirtioGpuDriver* drv = gs_start(&dev);
        TEST_ASSERT(drv, "GPU gotowe");
        gs_regula(VIRTIO_GPU_CMD_RESOURCE_ATTACH_BACKING, 0,
                  wariant ? GpuAkcjaUrzadzenia::ZNIEKSZTALCONA : GpuAkcjaUrzadzenia::OBCE_ID, true);
        TEST_ASSERT(!virtio_gpu_setup_framebuffer(drv, 1024, 768, true), "zakonczenie niepoprawne: modeset nieudany");
        TEST_ASSERT(gs_brak_naruszen(), "nieaktualne/znieksztalcone zakonczenie ATTACH nie uprawnia do zwolnienia");
    }
}

// --- Sciezka 4: virtio_gpu_setup_framebuffer po nieudanym SET_SCANOUT -----------------------------------------------

void test_gpu_safe_s4_scanout_i_detach_nieudane() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gs_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    const size_t przed = g_host_fb_allocs.size();
    gs_regula(VIRTIO_GPU_CMD_SET_SCANOUT, 0, GpuAkcjaUrzadzenia::ODRZUC);
    gs_regula(VIRTIO_GPU_CMD_RESOURCE_DETACH_BACKING, 0, GpuAkcjaUrzadzenia::ODRZUC);
    TEST_ASSERT(!virtio_gpu_setup_framebuffer(drv, 1024, 768, false), "SET_SCANOUT odrzucony");
    TEST_ASSERT(gs_brak_naruszen(), "DETACH REQUEST IS NOT DETACH CONFIRMATION: brak zwolnienia po nieudanym DETACH");
    TEST_ASSERT(g_host_fb_allocs.size() == przed + 1, "nowy backing zachowany");
}

void test_gpu_safe_s4_scanout_nieudany_detach_ok() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gs_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    const size_t przed = g_host_fb_allocs.size();
    gs_regula(VIRTIO_GPU_CMD_SET_SCANOUT, 0, GpuAkcjaUrzadzenia::ODRZUC);
    TEST_ASSERT(!virtio_gpu_setup_framebuffer(drv, 1024, 768, false), "SET_SCANOUT odrzucony");
    TEST_ASSERT(gs_brak_naruszen() && g_host_fb_allocs.size() == przed, "potwierdzony DETACH: nowy backing zwolniony");
}

// --- Sciezka 5: virtio_gpu_cursor_init (wycofanie inicjalizacji) ------------------------------------------------------

void test_gpu_safe_s5_kursor_attach_timeout() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gs_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    const size_t przed = g_host_fb_allocs.size();
    gs_regula(VIRTIO_GPU_CMD_RESOURCE_ATTACH_BACKING, 3, GpuAkcjaUrzadzenia::WYKONAJ_BEZ_ODPOWIEDZI);
    gs_czas_atrapy();
    const bool ok = gs_kursor_init(drv);
    g_host_use_mock_time = false;
    TEST_ASSERT(!ok, "inicjalizacja kursora nieudana");
    TEST_ASSERT(gs_brak_naruszen(), "backing kursora przylaczony bez odpowiedzi - brak zwolnienia");
    TEST_ASSERT(g_host_fb_allocs.size() == przed + 1, "backing kursora zachowany");
}

void test_gpu_safe_s5_kursor_create_odrzucony() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gs_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    const size_t przed = g_host_fb_allocs.size();
    gs_regula(VIRTIO_GPU_CMD_RESOURCE_CREATE_2D, 3, GpuAkcjaUrzadzenia::ODRZUC);
    TEST_ASSERT(!gs_kursor_init(drv), "CREATE kursora odrzucony");
    TEST_ASSERT(gs_brak_naruszen() && g_host_fb_allocs.size() == przed, "backing nigdy nie wyslany: zwolniony od razu");
}

// --- Reset i zatrzymanie terminalne ----------------------------------------------------------------------------------

void test_gpu_safe_reset_niepotwierdzony() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gs_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    const size_t przed = g_host_fb_allocs.size();
    g_mock.ignore_reset = true;
    gs_czas_atrapy();
    const bool r = virtio_gpu_reset(drv);
    g_host_use_mock_time = false;
    TEST_ASSERT(!r, "DEVICE STOP REQUEST IS NOT DMA QUIESCENCE: reset niepotwierdzony");
    TEST_ASSERT(g_host_fb_allocs.size() == przed && gs_brak_naruszen(), "zaden backing nie zwolniony");
#ifdef GPU_SAFE_API
    TEST_ASSERT(!virtio_gpu_init(&dev) && g_host_fb_allocs.size() == przed, "brak restartu urzadzenia z backingiem po niepotwierdzonym resecie");
#endif
    g_mock.ignore_reset = false;
    TEST_ASSERT(virtio_gpu_reset(drv) && g_host_fb_allocs.empty() && gs_brak_naruszen(), "ponowny, potwierdzony reset zwalnia");
}

#ifdef GPU_SAFE_API
void test_gpu_safe_reset_potwierdzony_odmowa_pmm() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gs_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    void* stary = nullptr; uint32_t zs = 0;
    TEST_ASSERT(gs_modeset(drv, &stary, &zs), "modeset");
    drv->has_error = true;
    virtio_gpu_free_stale_resource(drv);
    TEST_ASSERT(gs_zatrzymany(drv, stary, zs, GpuBackingStan::DOSTEP_MOZLIWY), "stary backing zatrzymany");
    g_host_fb_odmowa.insert(stary);   // PMM / polityka buforow odmawia zwolnienia po resecie
    drv->has_error = false;
    TEST_ASSERT(!virtio_gpu_reset(drv), "reset potwierdzony, lecz zwolnienie odmowione: wynik false");
    TEST_ASSERT(gs_zatrzymany(drv, stary, zs, GpuBackingStan::ODMOWA_PMM), "zapis terminalny z tozsamoscia");
    TEST_ASSERT(g_host_fb_zwolnienia[stary] == 1, "jedna proba fizycznego zwolnienia");
    TEST_ASSERT(drv->backing_licznik_odmowy == 1, "odmowa liczona osobno");
    // Powtorne sprzatanie: brak automatycznego ponowienia terminalnego zwolnienia.
    (void)virtio_gpu_reset(drv);
    virtio_gpu_reset_all();
    TEST_ASSERT(g_host_fb_zwolnienia[stary] == 1, "CONFIRMED RESET IS NOT AUTHORIZATION TO RETRY TERMINAL PMM RELEASE");
    // Brak restartu z nierozwiazanym zasobem i brak nadpisania metadanych.
    TEST_ASSERT(!virtio_gpu_init(&dev), "brak restartu urzadzenia z terminalnym backingiem");
    TEST_ASSERT(gs_zatrzymany(drv, stary, zs, GpuBackingStan::ODMOWA_PMM), "metadane terminalne nienaruszone po probie init");
    TEST_ASSERT(gs_brak_naruszen(), "brak naruszen");
}

void test_gpu_safe_pelna_struktura() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gs_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    void* stary = nullptr; uint32_t zs = 0;
    TEST_ASSERT(gs_modeset(drv, &stary, &zs), "modeset (stary zasob oczekuje)");
    // Wymuszenie pelnej struktury (stan nieosiagalny z osiagalnych stanow - sprawdzamy mechaniczna blokade).
    static int atrapa[VIRTIO_GPU_BACKING_ZATRZYMANE_MAKS];
    for (uint32_t i = 0; i < VIRTIO_GPU_BACKING_ZATRZYMANE_MAKS; ++i)
        drv->backing_zatrzymane[i] = VirtioGpuBacking{GpuBackingStan::ODMOWA_PMM, 100 + i, &atrapa[i], nullptr, 1, nullptr, 0};
    drv->backing_zatrzymanych = VIRTIO_GPU_BACKING_ZATRZYMANE_MAKS;
    const uint32_t old_id = drv->old_resource_id;
    virtio_gpu_free_stale_resource(drv);
    TEST_ASSERT(drv->old_resource_id == old_id && drv->old_fb_vaddr == stary && gs_fb_zyje(stary), "pelna struktura: stary zasob nietkniety");
    TEST_ASSERT(g_gpu_wyrocznia.wykonanych_detach == 0, "brak DETACH bez miejsca na wynik");
    TEST_ASSERT(!virtio_gpu_rollback_modeset(drv) && drv->old_resource_id == old_id, "wycofanie odmowione bez zmian");
    TEST_ASSERT(!virtio_gpu_setup_framebuffer(drv, 800, 600, true), "brak nowego backingu");
    TEST_ASSERT(!virtio_gpu_reset(drv) && gs_fb_zyje(stary) && drv->old_fb_vaddr == stary, "reset bez miejsca na rekordy: backing bez zmian");
    TEST_ASSERT(drv->backing_zatrzymanych == VIRTIO_GPU_BACKING_ZATRZYMANE_MAKS && drv->backing_zatrzymane[0].vaddr == &atrapa[0],
                "rekordy terminalne nienaruszone");
    TEST_ASSERT(gs_brak_naruszen(), "brak naruszen");
}

void test_gpu_safe_pojemnosc_i_blokada() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gs_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    TEST_ASSERT(VIRTIO_GPU_BACKING_ZATRZYMANE_MAKS == 4, "pojemnosc = liczba wspolistniejacych backingow (biezacy, stary, oczekujacy, kursor)");
    void* stary = nullptr; uint32_t zs = 0;
    TEST_ASSERT(gs_modeset(drv, &stary, &zs, true), "przygotowany modeset");
    void* nowy = drv->fb_vaddr;
    drv->has_error = true;
    (void)virtio_gpu_rollback_modeset(drv);   // nowy -> zatrzymanie
    TEST_ASSERT(drv->backing_zatrzymanych == 1, "jedno zatrzymanie");
    drv->has_error = false;
    const size_t fb = g_host_fb_allocs.size();
    TEST_ASSERT(!virtio_gpu_setup_framebuffer(drv, 800, 600, true), "blokada: brak nowego backingu przy zatrzymaniu");
    TEST_ASSERT(!gs_kursor_init(drv), "blokada: brak backingu kursora przy zatrzymaniu");
    TEST_ASSERT(g_host_fb_allocs.size() == fb && drv->backing_zatrzymanych == 1, "nic nie przydzielono, zatrzymanie nienaruszone");
    TEST_ASSERT(gs_zatrzymany(drv, nowy, drv->backing_zatrzymane[0].resource_id, GpuBackingStan::DOSTEP_MOZLIWY), "tozsamosc nienaruszona");
    TEST_ASSERT(virtio_gpu_reset(drv) && g_host_fb_allocs.empty() && drv->backing_zatrzymanych == 0 && gs_brak_naruszen(),
                "potwierdzony reset zwalnia zatrzymanie i odblokowuje");
}
#endif

// --- Zwykly cykl zycia (regresja zachowania) ------------------------------------------------------------------------

void test_gpu_safe_zwykly_cykl() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gs_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    void* stary = nullptr; uint32_t zs = 0;
    TEST_ASSERT(gs_modeset(drv, &stary, &zs), "modeset");
    virtio_gpu_free_stale_resource(drv);
    TEST_ASSERT(!gs_fb_zyje(stary) && drv->old_resource_id == 0 && gs_brak_naruszen(), "zatwierdzenie: stary backing zwolniony po DETACH");
    void* s2 = nullptr; uint32_t z2 = 0;
    TEST_ASSERT(gs_modeset(drv, &s2, &z2, true, 800, 600), "kolejny przygotowany modeset");
    void* nowy = drv->fb_vaddr;
    TEST_ASSERT(virtio_gpu_rollback_modeset(drv), "wycofanie udane");
    TEST_ASSERT(!gs_fb_zyje(nowy) && drv->fb_vaddr == s2 && gs_brak_naruszen(), "wycofanie: nowy backing zwolniony, stary aktywny");
    TEST_ASSERT(gs_kursor_init(drv), "inicjalizacja kursora");
    TEST_ASSERT(virtio_gpu_reset(drv) && g_host_fb_allocs.empty() && gs_brak_naruszen(), "reset zwalnia wszystko");
#ifdef GPU_SAFE_API
    TEST_ASSERT(drv->backing_zatrzymanych == 0 && drv->backing_licznik_zatrzymane == 0, "brak zatrzyman w zwyklym cyklu");
#endif
}

// =====================================================================================================================
// 6-S.5a-GPU-MODESET-R: tozsamosc zasobu urzadzenia w transakcji modesetu (model istnienia zasobow wyroczni).
//
// Stan wejsciowy przypadkow: A = potwierdzony scanout (pelna klatka), B = przygotowany aktywny zasob z oczekujacym
// pierwszym scanoutem (prepare_only), old = A, old_scanout_pending = false. Wyrocznia z model_zasobow odpowiada na
// komende do nieistniejacego zasobu ERR_INVALID_RESOURCE_ID (odwzorowanie zrodla QEMU, nie obserwacja natywna) i
// zglasza naruszenie dla ATTACH bez udanego CREATE tej tozsamosci. Asercje kompiluja sie na sterowniku sprzed korekty.
// =====================================================================================================================
namespace {

struct GmAB { void* a_fb = nullptr; uint32_t a_id = 0; void* b_fb = nullptr; uint32_t b_id = 0; uint32_t a_w = 0, a_h = 0; };

void gm_slad(const char* etap, size_t od) {
    std::printf("  [SLAD] %s:", etap);
    for (size_t i = od; i < g_gpu_wyrocznia.slad.size(); ++i) std::printf(" %s", g_gpu_wyrocznia.slad[i].c_str());
    std::printf("\n");
}

void gm_stan(const char* etap, const VirtioGpuDriver* drv) {
    std::printf("  [STAN] %s: aktywny=%u(%s) %ux%u fb=%p pending=%d old=%u(%s) zatrzymanych=%u scanout_urz=%u "
                "backingi=%zu zwolnien=%zu attach_nieistn=%u komend_nieistn=%u naruszen=%zu\n",
                etap, drv->resource_id, g_gpu_wyrocznia.stan_zasobu(drv->resource_id), drv->fb_width, drv->fb_height,
                drv->fb_vaddr, int(drv->initial_scanout_pending), drv->old_resource_id,
                drv->old_resource_id ? g_gpu_wyrocznia.stan_zasobu(drv->old_resource_id) : "-", drv->backing_zatrzymanych,
                g_gpu_wyrocznia.scanout_zasob, g_host_fb_allocs.size(), g_host_fb_zwolnienia.size(),
                g_gpu_wyrocznia.attach_nieistniejacy, g_gpu_wyrocznia.komend_nieistniejacy, g_gpu_wyrocznia.naruszenia.size());
}

VirtioGpuDriver* gm_start(VirtioPciDevice* dev) {
    g_gpu_wyrocznia.model_zasobow = true;   // przed virtio_gpu_init: wyrocznia zna kazdy CREATE od poczatku
    return gs_start(dev);
}

// Stan wejsciowy A (potwierdzony) + B (oczekujacy pierwszy scanout).
bool gm_ab(VirtioGpuDriver* drv, GmAB* s, uint32_t bw = 1024, uint32_t bh = 768) {
    s->a_fb = drv->fb_vaddr; s->a_id = drv->resource_id; s->a_w = drv->fb_width; s->a_h = drv->fb_height;
    if (drv->initial_scanout_pending || g_gpu_wyrocznia.scanout_zasob != s->a_id) return false;
    if (!virtio_gpu_setup_framebuffer(drv, bw, bh, true)) return false;
    s->b_fb = drv->fb_vaddr; s->b_id = drv->resource_id;
    return drv->initial_scanout_pending && drv->old_resource_id == s->a_id && !drv->old_scanout_pending &&
           s->b_id != s->a_id && g_gpu_wyrocznia.istnieje(s->b_id) && g_gpu_wyrocznia.istnieje(s->a_id);
}

// Tozsamosc po stronie urzadzenia i wlasnosc pamieci aktywnego (i ewentualnie starego) zasobu.
bool gm_spojny(const VirtioGpuDriver* drv) {
    if (!g_gpu_wyrocznia.istnieje(drv->resource_id) || !gs_fb_zyje(drv->fb_vaddr)) return false;
    if (g_gpu_wyrocznia.przylaczone[drv->resource_id].empty()) return false;
    if (drv->old_resource_id && (!g_gpu_wyrocznia.istnieje(drv->old_resource_id) || !gs_fb_zyje(drv->old_fb_vaddr))) return false;
    return g_gpu_wyrocznia.attach_nieistniejacy == 0 && g_gpu_wyrocznia.naruszenia.empty();
}

size_t gm_ile(uint32_t typ, size_t od) {
    size_t n = 0;
    for (size_t i = od; i < g_mock.gpu_commands_seen.size(); ++i) n += g_mock.gpu_commands_seen[i] == typ;
    return n;
}

}  // namespace

// A potwierdzony, B oczekujacy, zadanie wymiarow A (sekwencja A-H dyrektywy).
void test_gpu_modeset_r_wymiary_a() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gm_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    GmAB s; TEST_ASSERT(gm_ab(drv, &s), "stan A potwierdzony + B oczekujacy");
    gm_stan("przed", drv);
    const size_t sl = g_gpu_wyrocznia.slad.size(), kom = g_mock.gpu_commands_seen.size(), zw = g_host_fb_zwolnienia.size();
    const uint32_t utw = g_gpu_wyrocznia.utworzonych;
    const bool ok = virtio_gpu_setup_framebuffer(drv, s.a_w, s.a_h, true);
    gm_slad("zadanie wymiarow A", sl); gm_stan("po", drv);
    TEST_ASSERT(g_gpu_wyrocznia.attach_nieistniejacy == 0, "brak ATTACH do nieistniejacego zasobu");
    TEST_ASSERT(gs_brak_naruszen(), "wyrocznia: brak naruszen");
    TEST_ASSERT(ok, "zadanie spelnione");
    TEST_ASSERT(drv->resource_id == s.a_id && drv->fb_vaddr == s.a_fb && !drv->initial_scanout_pending &&
                drv->old_resource_id == 0, "aktywny = przywrocony A (tozsamosc, backing, potwierdzony scanout)");
    TEST_ASSERT(g_gpu_wyrocznia.scanout_zasob == s.a_id, "scanout urzadzenia na A");
    TEST_ASSERT(!gs_fb_zyje(s.b_fb) && g_host_fb_zwolnienia.size() == zw + 1, "backing B zwolniony po potwierdzonym DETACH (jedno zwolnienie)");
    TEST_ASSERT(drv->backing_zatrzymanych == 0, "brak zatrzyman");
    TEST_ASSERT(gm_spojny(drv), "spojna tozsamosc i wlasnosc");
    TEST_ASSERT(g_gpu_wyrocznia.utworzonych == utw && gm_ile(VIRTIO_GPU_CMD_RESOURCE_ATTACH_BACKING, kom) == 0,
                "brak zbednego CREATE/ATTACH (A spelnia zadanie)");
    void* a2 = nullptr; uint32_t z2 = 0;
    TEST_ASSERT(gs_modeset(drv, &a2, &z2, true, 800, 600) && gm_spojny(drv), "kolejny modeset nie jest zablokowany");
}

// A potwierdzony, B oczekujacy, zadanie niezwiazanych wymiarow C.
void test_gpu_modeset_r_wymiary_c() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gm_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    GmAB s; TEST_ASSERT(gm_ab(drv, &s), "stan A + B");
    const size_t sl = g_gpu_wyrocznia.slad.size();
    const bool ok = virtio_gpu_setup_framebuffer(drv, 800, 600, true);
    gm_slad("zadanie C", sl); gm_stan("po", drv);
    TEST_ASSERT(ok && gs_brak_naruszen(), "C przygotowany, brak naruszen");
    TEST_ASSERT(drv->old_resource_id == s.a_id && drv->fb_width == 800 && drv->resource_id != s.a_id, "C aktywny, A zachowany jako stary");
    TEST_ASSERT(!gs_fb_zyje(s.b_fb), "B zwolniony");
    TEST_ASSERT(gm_spojny(drv), "spojna tozsamosc (CREATE tej tozsamosci przed ATTACH)");
}

// Udane wycofanie bez zbednego tworzenia zasobu: dokladna sekwencja polecen.
void test_gpu_modeset_r_wycofanie_bez_create() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gm_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    GmAB s; TEST_ASSERT(gm_ab(drv, &s), "stan A + B");
    const size_t kom = g_mock.gpu_commands_seen.size();
    TEST_ASSERT(virtio_gpu_setup_framebuffer(drv, s.a_w, s.a_h, true), "zadanie wymiarow A");
    std::vector<uint32_t> sek(g_mock.gpu_commands_seen.begin() + long(kom), g_mock.gpu_commands_seen.end());
    TEST_ASSERT(sek == (std::vector<uint32_t>{VIRTIO_GPU_CMD_RESOURCE_DETACH_BACKING, VIRTIO_GPU_CMD_RESOURCE_UNREF}),
                "polecenia = DETACH(B), UNREF(B); bez CREATE, ATTACH, SET_SCANOUT");
    TEST_ASSERT(std::string(g_gpu_wyrocznia.stan_zasobu(s.b_id)) == "USUNIETY" && gm_spojny(drv), "B usuniety, A spojny");
}

// Udane wycofanie, potem rzeczywiscie nowy zasob: CREATE tej tozsamosci przed ATTACH.
void test_gpu_modeset_r_wycofanie_potem_nowy() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gm_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    GmAB s; TEST_ASSERT(gm_ab(drv, &s), "stan A + B");
    TEST_ASSERT(virtio_gpu_setup_framebuffer(drv, s.a_w, s.a_h, true), "wycofanie do A");
    const size_t sl = g_gpu_wyrocznia.slad.size();
    TEST_ASSERT(virtio_gpu_setup_framebuffer(drv, 1920, 1080, true), "nowy zasob");
    gm_slad("nowy zasob po wycofaniu", sl);
    const uint32_t n = drv->resource_id;
    char c[32], a[32]; std::snprintf(c, sizeof c, "CREATE(%u)=OK", n); std::snprintf(a, sizeof a, "ATTACH(%u)=OK", n);
    size_t ic = SIZE_MAX, ia = SIZE_MAX;
    for (size_t i = sl; i < g_gpu_wyrocznia.slad.size(); ++i) {
        if (g_gpu_wyrocznia.slad[i] == c && ic == SIZE_MAX) ic = i;
        if (g_gpu_wyrocznia.slad[i] == a && ia == SIZE_MAX) ia = i;
    }
    TEST_ASSERT(ic != SIZE_MAX && ia != SIZE_MAX && ic < ia, "udany CREATE nowej tozsamosci poprzedza ATTACH");
    TEST_ASSERT(n != s.a_id && drv->old_resource_id == s.a_id && gm_spojny(drv), "nowy aktywny, A stary, spojnosc");
}

// Istniejacy zasob o identycznych wymiarach, inna tozsamosc: CREATE nie moze byc pominiety.
void test_gpu_modeset_r_te_same_wymiary_inna_tozsamosc() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gm_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    const uint32_t inny = 7;
    TEST_ASSERT(!g_gpu_wyrocznia.istnieje(inny), "zasob 7 nie istnieje");
    const size_t kom = g_mock.gpu_commands_seen.size();
    const bool ok = virtio_gpu_cmd_resource_create_2d(drv, inny, VIRTIO_GPU_FORMAT_B8G8R8X8_UNORM, drv->fb_width, drv->fb_height);
    std::printf("  [STAN] create_2d(7, wymiary aktywnego %ux%u) = %d, CREATE wyslanych=%zu, zasob 7: %s\n", drv->fb_width,
                drv->fb_height, int(ok), gm_ile(VIRTIO_GPU_CMD_RESOURCE_CREATE_2D, kom), g_gpu_wyrocznia.stan_zasobu(inny));
    TEST_ASSERT(gm_ile(VIRTIO_GPU_CMD_RESOURCE_CREATE_2D, kom) == 1, "rowne wymiary nie dowodza tozsamosci: CREATE(7) wyslany");
    TEST_ASSERT(ok && g_gpu_wyrocznia.istnieje(inny), "zasob 7 utworzony w urzadzeniu");
    TEST_ASSERT(virtio_gpu_cmd_resource_unref(drv, inny) && !g_gpu_wyrocznia.istnieje(inny), "sprzatanie zasobu 7");
    // Ten sam zasob (aktywny) - istniejacy, bez ponownego CREATE.
    const size_t kom2 = g_mock.gpu_commands_seen.size();
    TEST_ASSERT(virtio_gpu_cmd_resource_create_2d(drv, drv->resource_id, VIRTIO_GPU_FORMAT_B8G8R8X8_UNORM, drv->fb_width, drv->fb_height) &&
                gm_ile(VIRTIO_GPU_CMD_RESOURCE_CREATE_2D, kom2) == 0, "aktywny zasob tej samej tozsamosci: bez ponownego CREATE");
    TEST_ASSERT(gs_brak_naruszen() && g_gpu_wyrocznia.create_istniejacego == 0, "brak naruszen, brak CREATE istniejacego");
}

// Odrzucony CREATE: brak ATTACH, brak alokacji, transakcja zakonczona bezpiecznie.
void test_gpu_modeset_r_create_odrzucony() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gm_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    GmAB s; TEST_ASSERT(gm_ab(drv, &s), "stan A + B");
    gs_regula(VIRTIO_GPU_CMD_RESOURCE_CREATE_2D, 0, GpuAkcjaUrzadzenia::ODRZUC);
    const size_t kom = g_mock.gpu_commands_seen.size(), fb = g_host_fb_allocs.size();
    const bool ok = virtio_gpu_setup_framebuffer(drv, 800, 600, true);
    gm_stan("po odrzuconym CREATE", drv);
    TEST_ASSERT(!ok, "modeset nieudany");
    TEST_ASSERT(gm_ile(VIRTIO_GPU_CMD_RESOURCE_ATTACH_BACKING, kom) == 0, "brak ATTACH po nieudanym CREATE");
    TEST_ASSERT(g_host_fb_allocs.size() == fb - 1, "brak nowego backingu (B zwolniony przez wycofanie)");
    TEST_ASSERT(drv->resource_id == s.a_id && gm_spojny(drv) && gs_brak_naruszen(), "A aktywny i spojny");
    void* x = nullptr; uint32_t zx = 0;
    TEST_ASSERT(gs_modeset(drv, &x, &zx, true, 800, 600) && gm_spojny(drv), "kolejny modeset po odrzuceniu");
}

// Odrzucony ATTACH: DETACH z fence, zwolnienie dopiero po potwierdzeniu, nowy zasob usuniety.
void test_gpu_modeset_r_attach_odrzucony() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gm_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    GmAB s; TEST_ASSERT(gm_ab(drv, &s), "stan A + B");
    gs_regula(VIRTIO_GPU_CMD_RESOURCE_ATTACH_BACKING, 0, GpuAkcjaUrzadzenia::ODRZUC);
    const size_t sl = g_gpu_wyrocznia.slad.size();
    const bool ok = virtio_gpu_setup_framebuffer(drv, 800, 600, true);
    gm_slad("odrzucony ATTACH", sl); gm_stan("po", drv);
    TEST_ASSERT(!ok && gs_brak_naruszen(), "modeset nieudany, brak naruszen");
    TEST_ASSERT(drv->resource_id == s.a_id && gm_spojny(drv) && drv->backing_zatrzymanych == 0, "A aktywny, nowy backing zwolniony po potwierdzonym DETACH");
}

// Nierozstrzygniete CREATE albo ATTACH (wykonane bez odpowiedzi).
void test_gpu_modeset_r_nierozstrzygniete() {
    {
        VirtioPciDevice dev{}; GsScope g;
        VirtioGpuDriver* drv = gm_start(&dev);
        TEST_ASSERT(drv, "GPU gotowe");
        GmAB s; TEST_ASSERT(gm_ab(drv, &s), "stan A + B");
        gs_regula(VIRTIO_GPU_CMD_RESOURCE_CREATE_2D, 0, GpuAkcjaUrzadzenia::WYKONAJ_BEZ_ODPOWIEDZI);
        const size_t kom = g_mock.gpu_commands_seen.size(), fb = g_host_fb_allocs.size();
        gs_czas_atrapy();
        const bool ok = virtio_gpu_setup_framebuffer(drv, 800, 600, true);
        g_host_use_mock_time = false;
        gm_stan("CREATE bez odpowiedzi", drv);
        TEST_ASSERT(!ok && gm_ile(VIRTIO_GPU_CMD_RESOURCE_ATTACH_BACKING, kom) == 0, "CREATE nierozstrzygniety: brak ATTACH");
        TEST_ASSERT(g_host_fb_allocs.size() == fb - 1 && gs_fb_zyje(s.a_fb) && gs_brak_naruszen(), "brak nowego backingu, A zywy");
        TEST_ASSERT(g_gpu_wyrocznia.attach_nieistniejacy == 0, "brak ATTACH do nieistniejacego");
    }
    {
        VirtioPciDevice dev{}; GsScope g;
        VirtioGpuDriver* drv = gm_start(&dev);
        TEST_ASSERT(drv, "GPU gotowe");
        GmAB s; TEST_ASSERT(gm_ab(drv, &s), "stan A + B");
        gs_regula(VIRTIO_GPU_CMD_RESOURCE_ATTACH_BACKING, 0, GpuAkcjaUrzadzenia::WYKONAJ_BEZ_ODPOWIEDZI);
        const size_t fb = g_host_fb_allocs.size();
        gs_czas_atrapy();
        const bool ok = virtio_gpu_setup_framebuffer(drv, 800, 600, true);
        g_host_use_mock_time = false;
        gm_stan("ATTACH bez odpowiedzi", drv);
        TEST_ASSERT(!ok && gs_brak_naruszen(), "ATTACH nierozstrzygniety: brak zwolnienia przylaczonego backingu");
        TEST_ASSERT(g_host_fb_allocs.size() == fb, "nowy backing zachowany (B zwolniony, nowy zatrzymany)");
        TEST_ASSERT(g_gpu_wyrocznia.attach_nieistniejacy == 0 && gs_fb_zyje(s.a_fb), "brak ATTACH do nieistniejacego, A zywy");
    }
}

// Odrzucony DETACH podczas wycofania: B zatrzymany, transakcja NIE jest kontynuowana.
void test_gpu_modeset_r_detach_odrzucony_przy_wycofaniu() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gm_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    GmAB s; TEST_ASSERT(gm_ab(drv, &s), "stan A + B");
    gs_regula(VIRTIO_GPU_CMD_RESOURCE_DETACH_BACKING, s.b_id, GpuAkcjaUrzadzenia::ODRZUC);
    const size_t kom = g_mock.gpu_commands_seen.size();
    const bool ok = virtio_gpu_setup_framebuffer(drv, s.a_w, s.a_h, true);
    gm_stan("odrzucony DETACH(B)", drv);
    TEST_ASSERT(!ok, "nierozstrzygniete wycofanie: transakcja nieudana");
    TEST_ASSERT(gs_fb_zyje(s.b_fb) && gs_zatrzymany(drv, s.b_fb, s.b_id, GpuBackingStan::DOSTEP_MOZLIWY), "B zatrzymany z tozsamoscia");
    TEST_ASSERT(gm_ile(VIRTIO_GPU_CMD_RESOURCE_CREATE_2D, kom) == 0 && gm_ile(VIRTIO_GPU_CMD_RESOURCE_ATTACH_BACKING, kom) == 0,
                "brak kontynuacji transakcji (CREATE/ATTACH)");
    TEST_ASSERT(gs_brak_naruszen() && g_gpu_wyrocznia.attach_nieistniejacy == 0, "brak naruszen");
}

// Retencja terminalna blokuje ponowne uzycie identyfikatora zatrzymanego zasobu.
void test_gpu_modeset_r_retencja_blokuje_id() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gm_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    GmAB s; TEST_ASSERT(gm_ab(drv, &s), "stan A + B");
    gs_regula(VIRTIO_GPU_CMD_RESOURCE_DETACH_BACKING, s.b_id, GpuAkcjaUrzadzenia::ODRZUC);
    TEST_ASSERT(!virtio_gpu_setup_framebuffer(drv, s.a_w, s.a_h, true), "B zatrzymany");
    const size_t kom = g_mock.gpu_commands_seen.size(), fb = g_host_fb_allocs.size();
    for (int i = 0; i < 2; ++i)
        TEST_ASSERT(!virtio_gpu_setup_framebuffer(drv, i ? 1920 : 800, i ? 1080 : 600, true), "kolejny modeset zablokowany");
    TEST_ASSERT(gm_ile(VIRTIO_GPU_CMD_RESOURCE_CREATE_2D, kom) == 0 && g_host_fb_allocs.size() == fb, "brak CREATE (ponownego uzycia id) i alokacji");
    TEST_ASSERT(gs_zatrzymany(drv, s.b_fb, s.b_id, GpuBackingStan::DOSTEP_MOZLIWY) && drv->resource_id == s.a_id && gs_brak_naruszen(),
                "rekord nienaruszony, A aktywny");
}

// Powtarzane cykle: B oczekujacy -> zadanie wymiarow A.
void test_gpu_modeset_r_powtarzane() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gm_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    for (int i = 0; i < 4; ++i) {
        GmAB s; TEST_ASSERT(gm_ab(drv, &s, i % 2 ? 1920 : 1024, i % 2 ? 1080 : 768), "stan A + B");
        TEST_ASSERT(virtio_gpu_setup_framebuffer(drv, s.a_w, s.a_h, true), "zadanie wymiarow A");
        TEST_ASSERT(drv->resource_id == s.a_id && !gs_fb_zyje(s.b_fb) && gm_spojny(drv), "A aktywny, B zwolniony");
        TEST_ASSERT(g_host_fb_allocs.size() == 1 && drv->backing_zatrzymanych == 0, "jeden backing, brak zatrzyman");
    }
    gm_stan("po 4 cyklach", drv);
    TEST_ASSERT(g_gpu_wyrocznia.komend_nieistniejacy == 0 && gs_brak_naruszen(), "brak komend do nieistniejacych zasobow");
}

// Zwykly udany modeset z prezentacja i zatwierdzeniem (model istnienia zasobow wlaczony).
void test_gpu_modeset_r_pozytywny() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gm_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    void* a = nullptr; uint32_t za = 0;
    TEST_ASSERT(gs_modeset(drv, &a, &za, true), "przygotowany modeset");
    TEST_ASSERT(virtio_gpu_transfer_and_flush(drv, 0, 0, drv->fb_width, drv->fb_height) && !drv->initial_scanout_pending,
                "pierwsza pelna prezentacja");
    TEST_ASSERT(g_gpu_wyrocznia.scanout_zasob == drv->resource_id, "scanout urzadzenia na nowym zasobie");
    virtio_gpu_free_stale_resource(drv);
    TEST_ASSERT(!gs_fb_zyje(a) && drv->old_resource_id == 0 && !g_gpu_wyrocznia.istnieje(za), "A zwolniony i usuniety po zatwierdzeniu");
    TEST_ASSERT(gm_spojny(drv) && g_gpu_wyrocznia.komend_nieistniejacy == 0, "spojnosc, brak komend do nieistniejacych");
}

// Zwykle wycofanie (bezposrednie API) z modelem istnienia zasobow.
void test_gpu_modeset_r_zwykle_wycofanie() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gm_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    GmAB s; TEST_ASSERT(gm_ab(drv, &s), "stan A + B");
    TEST_ASSERT(virtio_gpu_rollback_modeset(drv), "wycofanie udane");
    TEST_ASSERT(drv->resource_id == s.a_id && drv->fb_vaddr == s.a_fb && !gs_fb_zyje(s.b_fb) && !g_gpu_wyrocznia.istnieje(s.b_id),
                "A aktywny, B zwolniony i usuniety");
    TEST_ASSERT(gm_spojny(drv) && g_gpu_wyrocznia.komend_nieistniejacy == 0, "spojnosc");
}

// Kursor i scanout: zasob kursora i scanout urzadzenia nienaruszone przez wycofanie do wymiarow A.
void test_gpu_modeset_r_kursor_i_scanout() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gm_start(&dev);
    TEST_ASSERT(drv, "GPU gotowe");
    TEST_ASSERT(gs_kursor_init(drv) && g_gpu_wyrocznia.istnieje(3), "kursor (zasob 3) utworzony");
    GmAB s; TEST_ASSERT(gm_ab(drv, &s), "stan A + B");
    TEST_ASSERT(s.b_id != 3, "B nie uzywa identyfikatora kursora");
    TEST_ASSERT(virtio_gpu_setup_framebuffer(drv, s.a_w, s.a_h, true), "zadanie wymiarow A");
    TEST_ASSERT(g_gpu_wyrocznia.istnieje(3) && !g_gpu_wyrocznia.przylaczone[3].empty(), "kursor istnieje i ma backing");
    TEST_ASSERT(g_gpu_wyrocznia.scanout_zasob == s.a_id && drv->resource_id == s.a_id && gm_spojny(drv), "scanout na A");
}
