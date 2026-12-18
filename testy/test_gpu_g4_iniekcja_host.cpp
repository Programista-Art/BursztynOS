// Test dokładnych bajtów pojedynczej iniekcji G4, z nagłówkiem izolowanego artefaktu.
#include <cassert>
#include <cstdio>
#include <cstring>
#include "sterowniki/virtio/virtio_gpu.h"
#include "narzedzia/fixtures/diag6s5a_g/diag6s5ag_wspolne.h"
#include "narzedzia/fixtures/diag6s5a_g4/g4_wstrzykniecie.inc"

extern "C" { volatile Diag6s5aGDowod g_diag6s5ag_dowod{}; }

int main() {
    VirtioGpuSetScanout r{};
    r.hdr.type = VIRTIO_GPU_CMD_SET_SCANOUT;
    r.r.width = 1024;
    r.r.height = 768;
    r.resource_id = 2;
    const auto oryginal = r;
    auto& d = g_diag6s5ag_dowod;
    d.p[34] = 1;
    d.p[38] = 2;
    auto obcy = r;
    obcy.resource_id = 1;
    const auto obcy_przed = obcy;
    diag6s5ag_g4_wstrzyknij(&obcy, sizeof obcy);
    assert(std::memcmp(&obcy, &obcy_przed, sizeof obcy) == 0 && d.p[35] == 0);
    diag6s5ag_g4_wstrzyknij(&r, sizeof r - 1);
    assert(std::memcmp(&r, &oryginal, sizeof r) == 0 && d.p[35] == 0);
    diag6s5ag_g4_wstrzyknij(&r, sizeof r);
    auto oczekiwany = oryginal;
    oczekiwany.r.width = 1025;
    assert(std::memcmp(&r, &oczekiwany, sizeof r) == 0 && d.p[34] == 0 && d.p[35] == 1 && d.p[40] == 1024);
    diag6s5ag_g4_zaobserwuj(&r);
    assert(d.p[41] == 1025 && d.p[43] == 0 && d.p[44] == 0 && d.p[45] == 768);
    auto kolejny = oryginal;
    diag6s5ag_g4_wstrzyknij(&kolejny, sizeof kolejny);
    assert(std::memcmp(&kolejny, &oryginal, sizeof kolejny) == 0 && d.p[35] == 1);
    std::puts("G4: zmieniono jeden parametr prawidłowej komendy, bez ponowienia; kontrola bajtów PASS");
}
