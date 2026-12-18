
/* Wyłącznie kopia G4. Przygotowana komenda trafia do prawdziwego urządzenia z
 * jednym zmienionym parametrem. Odpowiedź urządzenia i jej walidacja pozostają
 * nietknięte. Nie zmieniamy resource_id, nie przełączamy scanoutu w diagnostyce. */
extern "C" void diag6s5ag_g4_odmowa(uint32_t rid, const void* va, size_t strony);

static void diag6s5ag_g4_wstrzyknij(void* req, size_t len) {
    volatile Diag6s5aGDowod& D = g_diag6s5ag_dowod;
    if (D.p[34] != 1 || D.p[35] != 0 || len != sizeof(VirtioGpuSetScanout)) return;
    auto* r = static_cast<VirtioGpuSetScanout*>(req);
    if (r->hdr.type != VIRTIO_GPU_CMD_SET_SCANOUT || r->resource_id != D.p[38] ||
        r->r.x != 0 || r->r.y != 0 || r->r.width != 1024 || r->r.height != 768) return;
    D.p[40] = r->r.width;
    r->r.width = 1025;  // urządzenie odrzuca prostokąt wychodzący poza zasób 1024×768
    D.p[34] = 0;
    D.p[35] = 1;
}

static void diag6s5ag_g4_zaobserwuj(const void* req) {
    const auto* r = static_cast<const VirtioGpuSetScanout*>(req);
    volatile Diag6s5aGDowod& D = g_diag6s5ag_dowod;
    if (D.p[35] == 1 && r->hdr.type == VIRTIO_GPU_CMD_SET_SCANOUT && r->resource_id == D.p[38]) {
        D.p[41] = r->r.width;
        D.p[43] = r->scanout_id;
        D.p[44] = (static_cast<uint64_t>(r->r.x) << 32) | r->r.y;
        D.p[45] = r->r.height;
    }
}
