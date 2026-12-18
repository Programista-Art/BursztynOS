// G4: produkcyjna sciezka natychmiastowego modesetu, z niezalezna wyrocznia urzadzenia.
namespace {
void gpu_g4_odmowa(bool nierozstrzygnieta) {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gm_start(&dev);
    TEST_ASSERT(drv, "G4: urzadzenie i poprzedni scanout gotowe");
    const uint32_t a = drv->resource_id, b = a == 1 ? 2 : 1;
    void* const va = drv->fb_vaddr;
    const auto ramki_a = g_gpu_wyrocznia.przylaczone.at(a);
    const size_t kom = g_mock.gpu_commands_seen.size();
    const size_t alok = g_host_fb_allocs.size();
    const auto zwolnione = g_gpu_wyrocznia.zwolnione;
    gs_regula(VIRTIO_GPU_CMD_SET_SCANOUT, 0, nierozstrzygnieta ?
        GpuAkcjaUrzadzenia::WYKONAJ_BEZ_ODPOWIEDZI : GpuAkcjaUrzadzenia::ODRZUC);
    if (nierozstrzygnieta) gs_czas_atrapy();
    const bool wynik = virtio_gpu_setup_framebuffer(drv, 1024, 768, false);
    g_host_use_mock_time = false;
    TEST_ASSERT(!wynik && g_gpu_wyrocznia.reguly.empty(), "G4: pojedyncza odmowa rozpoznana");
    TEST_ASSERT(drv->resource_id == a && drv->fb_vaddr == va && drv->old_resource_id == 0,
                "G4: poprzednia tozsamosc sterownika zachowana");
    TEST_ASSERT(g_gpu_wyrocznia.przylaczone.at(a) == ramki_a && gs_fb_zyje(va), "G4: wszystkie ramki A zachowane");
    TEST_ASSERT(gm_ile(VIRTIO_GPU_CMD_SET_SCANOUT, kom) == 1 && gs_brak_naruszen(), "G4: jedna proba scanoutu, brak naruszen");
    if (!nierozstrzygnieta) {
        const std::vector<uint32_t> oczekiwane = {VIRTIO_GPU_CMD_RESOURCE_CREATE_2D,
            VIRTIO_GPU_CMD_RESOURCE_ATTACH_BACKING, VIRTIO_GPU_CMD_SET_SCANOUT,
            VIRTIO_GPU_CMD_RESOURCE_DETACH_BACKING, VIRTIO_GPU_CMD_RESOURCE_UNREF};
        const std::vector<uint32_t> rzeczywiste(g_mock.gpu_commands_seen.begin() + kom, g_mock.gpu_commands_seen.end());
        TEST_ASSERT(rzeczywiste == oczekiwane, "G4: CREATE, ATTACH, odmowa SET_SCANOUT, DETACH, UNREF");
        TEST_ASSERT(g_gpu_wyrocznia.scanout_zasob == a && !g_gpu_wyrocznia.istnieje(b), "G4: scanout urzadzenia nadal A; B usuniety");
        TEST_ASSERT(g_host_fb_allocs.size() == alok && g_host_fb_zwolnienia.size() == 1 && drv->backing_zatrzymanych == 0,
                    "G4: po potwierdzonym DETACH zwolniono tylko B");
        TEST_ASSERT(g_gpu_wyrocznia.zwolnione.size() - zwolnione.size() == 768, "G4: wszystkie 768 ramek B zwolnione");
    } else {
        TEST_ASSERT(g_gpu_wyrocznia.scanout_zasob == b, "G4: atrapa wykonala SET_SCANOUT bez odpowiedzi");
        TEST_ASSERT(drv->backing_zatrzymanych == 1 && drv->backing_zatrzymane[0].resource_id == b &&
                    drv->backing_zatrzymane[0].stan == GpuBackingStan::DOSTEP_MOZLIWY,
                    "G4: B zatrzymany przy nierozstrzygnietym zakonczeniu");
        const auto ramki_b = g_gpu_wyrocznia.przylaczone.at(b);
        TEST_ASSERT(ramki_b.size() == 768 && g_host_fb_allocs.size() == alok + 1 && g_gpu_wyrocznia.zwolnione == zwolnione,
                    "G4: wszystkie strony A i B zachowane");
        const size_t przed = g_mock.gpu_commands_seen.size();
        TEST_ASSERT(!virtio_gpu_setup_framebuffer(drv, 800, 600, false), "G4: kolejna zmiana zablokowana przy retencji");
        TEST_ASSERT(g_mock.gpu_commands_seen.size() == przed && g_gpu_wyrocznia.przylaczone.at(b) == ramki_b && gs_brak_naruszen(),
                    "G4: brak ponowienia, ponownego uzycia lub zwolnienia B");
    }
}
}

void test_gpu_g4_odmowa_scanout() { gpu_g4_odmowa(false); }
void test_gpu_g4_scanout_bez_odpowiedzi() { gpu_g4_odmowa(true); }
void test_gpu_g4_wz_bez_odmowy() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gm_start(&dev);
    TEST_ASSERT(drv, "WZ: urzadzenie gotowe");
    GmAB stan;
    const size_t kom = g_mock.gpu_commands_seen.size();
    TEST_ASSERT(gm_ab(drv, &stan) && virtio_gpu_rollback_modeset(drv), "WZ: zwykle wycofanie");
    TEST_ASSERT(gm_ile(VIRTIO_GPU_CMD_SET_SCANOUT, kom) == 0 && g_gpu_wyrocznia.scanout_zasob == stan.a_id && gs_brak_naruszen(),
                "WZ: brak proby SET_SCANOUT, odmienna sciezka od G4");
}

// Host wariant dodatkowy: jawna odmowa SET_SCANOUT oraz odmowa DETACH.
// Oba bledy sa osobna fikstura retencji; scenariusz natywny G4 wstrzykuje tylko jeden blad.
void test_gpu_g4_retencja_blokuje_id() {
    VirtioPciDevice dev{}; GsScope g;
    VirtioGpuDriver* drv = gm_start(&dev);
    TEST_ASSERT(drv, "G4: urzadzenie gotowe");
    const uint32_t a = drv->resource_id, b = 3 - a;
    gs_regula(VIRTIO_GPU_CMD_SET_SCANOUT, 0, GpuAkcjaUrzadzenia::ODRZUC);
    gs_regula(VIRTIO_GPU_CMD_RESOURCE_DETACH_BACKING, b, GpuAkcjaUrzadzenia::ODRZUC);
    TEST_ASSERT(!virtio_gpu_setup_framebuffer(drv, 1024, 768, false) && !drv->has_error,
                "G4: odmowy jawne, kolejka pozostaje spojna");
    TEST_ASSERT(drv->backing_zatrzymanych == 1 && drv->backing_zatrzymane[0].resource_id == b &&
                g_gpu_wyrocznia.scanout_zasob == a && gs_brak_naruszen(), "G4: A zachowany, B w retencji");
    const auto kom = g_mock.gpu_commands_seen.size();
    const auto alok = g_host_fb_allocs.size();
    TEST_ASSERT(!virtio_gpu_setup_framebuffer(drv, 800, 600, false), "G4: retencja samodzielnie blokuje nowa zmiane");
    TEST_ASSERT(g_mock.gpu_commands_seen.size() == kom && g_host_fb_allocs.size() == alok && gs_brak_naruszen(),
                "G4: brak CREATE lub ponownego ATTACH zatrzymanego B");
}
