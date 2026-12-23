// 6-S.5a-GPU-DESKTOP-OWN-R: czas zycia backbuffera pulpitu wzgledem backingu VirtIO-GPU.
//
// Produkcyjny przeplyw sterowania: jadro/gui/ekran.cpp (zastosuj/cofnij, wlaczone tekstowo jak w
// test_display_geometry_host.cpp), sterowniki/grafika/grafika.cpp, jadro/gui/skladacz_obrazu.cpp i
// sterowniki/virtio/virtio_gpu.cpp (osobne obiekty). Symulowane sa wylacznie: urzadzenie (atrapa PCI/virtqueue
// z test_virtio_pci.cpp, wyrocznia dostepu urzadzenia gpu_wyrocznia_backingu.h) oraz pamiec fizyczna backingu
// (host_fb_alloc/host_fb_free_wynik: zwolnienie = std::free, wiec dostep po zwolnieniu wykrywa ASan).
// Bledy wstrzykiwane sa wylacznie na istniejacych granicach atrapy: jednorazowe reguly wyroczni
// (GpuRegulaUrzadzenia) i trwale g_mock.gpu_fail_cmd_type; awaria alokacji bufora wlasnego - granica
// bufor_grafiki_alokuj (stub hosta z test_splash_production_path.cpp, opakowany ponizej).
//
// Kazdy przypadek wykonuje sie w osobnym procesie potomnym (fork) od wspolnego stanu startowego (tryb A
// aktywny, backbuffer pozyczony). Wyrocznia dwuetapowa:
//   1. strukturalna - klasyfikacja wskaznikow grafiki (backbuffer, cel kopii SterownikEkranu) wzgledem
//      zywych / zwolnionych / zatrzymanych backingow i aktywnego zasobu sterownika;
//   2. wykonawcza - rzeczywista operacja kompozytora (pelna klatka) i kopia sterownika ekranu; dostep do
//      zwolnionej pamieci konczy potomka raportem ASan (heap-use-after-free).
#include <sys/wait.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <string>
#define ekran_skala fixture_ekran_skala
#define BURSZTYN_POINTER_GRAPHICS_FIXTURE 1
#define bufor_grafiki_alokuj fixture_bufor_grafiki_alokuj_bazowy
#include "test_splash_production_path.cpp"
#undef bufor_grafiki_alokuj
#undef ekran_skala
#include "../jadro/gui/ekran.cpp"
#include "../sterowniki/wejscie/mysz_input.h"

// Granica alokacji bufora wlasnego grafiki: -1 = bez awarii, n >= 0 = n-ta kolejna alokacja zwraca nullptr.
static long g_awaria_alokacji_za = -1;
static unsigned g_odmowione_alokacje = 0;
void* bufor_grafiki_alokuj(size_t n) {
    if (g_awaria_alokacji_za == 0) { g_awaria_alokacji_za = -1; ++g_odmowione_alokacje; return nullptr; }
    if (g_awaria_alokacji_za > 0) --g_awaria_alokacji_za;
    return fixture_bufor_grafiki_alokuj_bazowy(n);
}

extern "C" void WybudzProcesyOczekujaceNaMysz(){}
volatile bool ekran_zajety=false;
extern "C" void zablokuj_ekran(){assert(!ekran_zajety);ekran_zajety=true;}
extern "C" void odblokuj_ekran(){assert(ekran_zajety);ekran_zajety=false;}
void bws_aktualizuj_ekran(uint32_t s){assert(ui_skala_poprawna(s));}
bool psf_czy_gotowy(){return false;}
bool zapewnij_katalog(const char*){return false;}
bool pobierz_metadane_tworu(const char*,psf_metadane*){return false;}
bool utworz_plik(const char*){return false;}
bool zapisz_do_pliku(const char*,const char*,uint32_t){return false;}
bool psf_flush_cache(){return false;}
void kfree(void* p){free(p);}
uint32_t rozmiar_pliku(const char*){return 0;}
bool czytaj_fragment_pliku(const char*,uint64_t,char*,uint32_t,uint32_t*){return false;}
bool tapety_przygotuj_ekran(uint32_t* dst,uint32_t w,uint32_t h,size_t cap){if(cap<size_t(w)*h*4)return false;std::fill(dst,dst+size_t(w)*h,0xff203040U);return true;}

namespace own {
VirtioGpuDriver* gpu = nullptr;
std::vector<uint32_t>* natywny = nullptr;
std::vector<uint32_t> kopia_zrodlo;   // zrodlo kopii SterownikEkranu (wyrocznia wykonawcza E2)
unsigned bledy = 0;

TrybEkranu tryb(uint32_t w, uint32_t h) { return TrybEkranu{w, h, 32, w * 4, 0, 0}; }
const TrybEkranu A_TRYB = tryb(1280, 720), B_TRYB = tryb(1920, 1080), C_TRYB = tryb(1024, 768);

bool zywy(const void* p) {
    for (const auto& e : g_host_fb_allocs) {
        const auto* b = static_cast<const uint8_t*>(e.vaddr);
        if (p >= b && p < b + e.page_count * 4096) return true;
    }
    return false;
}
bool zwolniony(const void* p) { return p && !zywy(p) && g_host_fb_zwolnienia.count(const_cast<void*>(p)); }
bool wlasny(const void* p) { return std::find(graphical_allocs.begin(), graphical_allocs.end(), p) != graphical_allocs.end(); }
bool zatrzymany(const void* p) {
    for (uint32_t i = 0; i < VIRTIO_GPU_BACKING_ZATRZYMANE_MAKS; ++i)
        if (gpu->backing_zatrzymane[i].vaddr == p && p) return true;
    return false;
}
const char* klasa(const void* p) {
    if (!p) return "BRAK";
    if (wlasny(p)) return "WLASNY";
    if (zwolniony(p)) return "ZWOLNIONY";
    if (p == gpu->fb_vaddr && zywy(p)) return "POZYCZONY-AKTYWNY";
    if (p == gpu->old_fb_vaddr && zywy(p)) return "STARY-ZACHOWANY";
    if (zatrzymany(p)) return "ZATRZYMANY-TERMINALNY";
    if (zywy(p)) return "ZYWY-NIEPRZYPISANY";
    return "NIEZNANY";
}

// Wyrocznia strukturalna: wynik true = brak nieaktualnego odwolania. Wypisuje dowod etapu.
bool niezmienniki(const char* etap) {
    StanBuforowEkranu s{}; grafika_pobierz_stan(&s);
    const void* bb = grafika_pobierz_wiersz_backbuffer(0);
    bool ok = true;
    std::string pow;
    auto zle = [&](const char* m) { ok = false; pow += m; pow += ';'; };
    if (bb && zwolniony(bb)) zle("I-A backbuffer wskazuje zwolniony backing");
    if (s.backbuffer_pozyczony) {
        if (bb != gpu->fb_vaddr) zle("I-B/D pozyczony backbuffer != aktywny backing sterownika");
        if (gpu->fb_width != s.tryb.szerokosc || gpu->fb_height != s.tryb.wysokosc) zle("I-D wymiary trybu grafiki != backing sterownika");
    } else if (bb && !wlasny(bb)) zle("I-H/E bufor niepozyczony nie jest wlasnoscia grafiki");
    if (bb && zatrzymany(bb)) zle("I-H backbuffer wskazuje backing zatrzymany (terminalny)");
    if (bb && zywy(bb) && bb != gpu->fb_vaddr) zle("I-F backbuffer wskazuje backing inny niz aktywny");
    if (ekran_zajety) zle("I-I ekran zablokowany po zakonczeniu operacji");
    std::printf("[DOWOD] etap=%s bb=%p klasa=%s pozyczony=%d tryb=%ux%u | drv.res=%u fb=%p %ux%u pending=%d old.res=%u old.fb=%p "
                "zatrzymanych=%u | fb_zywe=%zu zwolnien=%zu wlasne=%zu | %s%s\n",
                etap, bb, klasa(bb), int(s.backbuffer_pozyczony), s.tryb.szerokosc, s.tryb.wysokosc,
                gpu->resource_id, gpu->fb_vaddr, gpu->fb_width, gpu->fb_height, int(gpu->initial_scanout_pending),
                gpu->old_resource_id, gpu->old_fb_vaddr, gpu->backing_zatrzymanych, g_host_fb_allocs.size(),
                g_host_fb_zwolnienia.size(), graphical_allocs.size(), ok ? "NIEZMIENNIKI-OK" : "NARUSZENIE: ", pow.c_str());
    if (!ok) ++bledy;
    return ok;
}

// Wyrocznia wykonawcza: rzeczywista pelna klatka kompozytora (zapis do backbuffera + prezentacja) oraz
// kopia SterownikEkranu (zapis do jego celu fizycznego). ASan konczy proces przy dostepie do zwolnionej pamieci.
void dostep(const char* etap) {
    std::printf("[DOSTEP] etap=%s E1 kompozytor: start\n", etap); std::fflush(stdout);
    zablokuj_ekran(); skladacz_obrazu_oznacz_dirty(); skladacz_obrazu_zloz_klatke(); odblokuj_ekran();
    std::printf("[DOSTEP] etap=%s E1 kompozytor: OK\n", etap); std::fflush(stdout);
    kopia_zrodlo.assign(size_t(4096) * 2160, 0xff00ff00U);
    grafika_host_bezposrednia_kopia(reinterpret_cast<uint8_t*>(kopia_zrodlo.data()));
    std::printf("[DOSTEP] etap=%s E2 kopia SterownikEkranu: OK\n", etap); std::fflush(stdout);
}

// Slad: ostatnie polecenia widziane przez urzadzenie i komunikaty sterownika/grafiki (dowod przebiegu).
void slad(const char* etap, size_t od_polecenia, size_t od_logu) {
    std::printf("[SLAD] etap=%s polecenia:", etap);
    for (size_t i = od_polecenia; i < g_mock.gpu_commands_seen.size(); ++i) std::printf(" 0x%x", g_mock.gpu_commands_seen[i]);
    std::printf("\n");
    for (size_t i = od_logu; i < g_klog_lines.size(); ++i) std::printf("[SLAD] log: %s\n", g_klog_lines[i].c_str());
}

void regula(uint32_t typ, GpuAkcjaUrzadzenia a, uint32_t ile = 1) {
    GpuRegulaUrzadzenia r{}; r.typ = typ; r.akcja = a; r.pozostalo = ile; g_gpu_wyrocznia.dodaj(r);
}

// B zatwierdzony (EKRAN_OK), lecz pierwsza prezentacja odrzucona przez urzadzenie: B pozyczony, A zachowany.
void b_bez_pierwszej_prezentacji() {
    regula(VIRTIO_GPU_CMD_TRANSFER_TO_HOST_2D, GpuAkcjaUrzadzenia::ODRZUC, 1000);
    assert(zastosuj(B_TRYB, 100, 0, false, false) == EKRAN_OK);
    g_gpu_wyrocznia.reguly.clear();
    assert(gpu->initial_scanout_pending && gpu->old_resource_id != 0 && !gpu->old_scanout_pending);
}
} // namespace own
using namespace own;

// ---------------------------------------------------------------------------------------------------------
// Przypadki (kazdy w procesie potomnym). Zwracaja przez bledy / assert; dostep() moze zakonczyc ASan.
// ---------------------------------------------------------------------------------------------------------
static void p_reprodukcja() {
    // A. tryb A aktywny i pozyczony (stan startowy)
    assert(niezmienniki("A-start"));
    const void* a_fb = gpu->fb_vaddr;
    // B-E. zmiana na B; pozyczenie B; pierwsza prezentacja B niekompletna; A zachowany
    b_bez_pierwszej_prezentacji();
    const void* b_fb = gpu->fb_vaddr;
    std::printf("[TOZSAMOSC] A.fb=%p B.fb=%p B.res=%u A.res(old)=%u\n", a_fb, b_fb, gpu->resource_id, gpu->old_resource_id);
    assert(grafika_pobierz_wiersz_backbuffer(0) == b_fb);
    niezmienniki("E-B-pozyczony-pending");
    // F-I. zmiana na C: krok 0 wycofuje B (DETACH potwierdzony, B zwolniony), CREATE C odrzucony
    g_mock.gpu_fail_cmd_type = VIRTIO_GPU_CMD_RESOURCE_CREATE_2D;
    const size_t p0 = g_mock.gpu_commands_seen.size(), l0 = g_klog_lines.size();
    const uint32_t r = zastosuj(C_TRYB, 100, 0, false, false);
    slad("zastosuj(C)", p0, l0);
    g_mock.gpu_fail_cmd_type = 0;
    std::printf("[WYNIK] zastosuj(C)=%u (EKRAN_SPRZET=%u) B.zwolniony=%d A.aktywny=%d\n", r, EKRAN_SPRZET,
                int(zwolniony(b_fb)), int(gpu->fb_vaddr == a_fb));
    assert(r == EKRAN_SPRZET);
    // J-K. sciezka bledu zakonczona, ekran odblokowany
    niezmienniki("K-po-nieudanym-C");
    // L. kolejna operacja graficzna
    dostep("L-po-nieudanym-C");
}

static void p_kolejna_nieudana_jednorazowa() {
    // Ten sam przebieg; odrzucony tylko pierwszy CREATE (C). Bez poprawki przywrocenie trybu B tworzy nowy
    // backing D o wymiarach B i innej tozsamosci, a grafika zostaje na zwolnionym B (niezmienniki A i F).
    b_bez_pierwszej_prezentacji();
    const void* b_fb = gpu->fb_vaddr;
    regula(VIRTIO_GPU_CMD_RESOURCE_CREATE_2D, GpuAkcjaUrzadzenia::ODRZUC, 1);
    const uint32_t r = zastosuj(C_TRYB, 100, 0, false, false);
    std::printf("[WYNIK] zastosuj(C)=%u B.fb=%p D.fb=%p D.res=%u %ux%u B.zwolniony=%d\n", r, b_fb, gpu->fb_vaddr,
                gpu->resource_id, gpu->fb_width, gpu->fb_height, int(zwolniony(b_fb)));
    assert(r == EKRAN_SPRZET);
    niezmienniki("po-nieudanym-C-jednorazowo");
    dostep("po-nieudanym-C-jednorazowo");
}

static void p_sukces_a_b() {
    const void* a_fb = gpu->fb_vaddr;
    assert(zastosuj(B_TRYB, 100, 0, false, false) == EKRAN_OK);
    assert(!gpu->initial_scanout_pending && gpu->old_resource_id == 0);
    assert(zwolniony(a_fb));
    assert(grafika_pobierz_wiersz_backbuffer(0) == gpu->fb_vaddr);
    niezmienniki("A->B-sukces");
    dostep("A->B-sukces");
}

static void p_niepelna_prezentacja_b() {
    const void* a_fb = gpu->fb_vaddr;
    b_bez_pierwszej_prezentacji();
    assert(zywy(a_fb) && gpu->old_fb_vaddr == a_fb);  // A zachowany (widoczny scanout)
    niezmienniki("B-pending");
    dostep("B-pending");
    // Pozniejsza udana klatka potwierdza B; kolejna zmiana zwalnia A zwyklym potokiem.
    assert(!gpu->initial_scanout_pending);
    assert(zastosuj(C_TRYB, 100, 0, false, false) == EKRAN_OK);
    assert(zwolniony(a_fb));
    niezmienniki("B-potwierdzony->C");
    dostep("B-potwierdzony->C");
}

static void p_kolejna_udana() {
    const void* a_fb = gpu->fb_vaddr;
    b_bez_pierwszej_prezentacji();
    const void* b_fb = gpu->fb_vaddr;
    assert(zastosuj(C_TRYB, 100, 0, false, false) == EKRAN_OK);
    std::printf("[WYNIK] A.zwolniony=%d B.zwolniony=%d C.fb=%p\n", int(zwolniony(a_fb)), int(zwolniony(b_fb)), gpu->fb_vaddr);
    assert(zwolniony(b_fb));
    assert(grafika_pobierz_wiersz_backbuffer(0) == gpu->fb_vaddr);
    niezmienniki("B-pending->C-sukces");
    dostep("B-pending->C-sukces");
}

static void p_normalny_rollback() {
    const void* a_fb = gpu->fb_vaddr;
    assert(zastosuj(B_TRYB, 100, 0, false, true) == EKRAN_OCZEKUJE);
    niezmienniki("B-oczekuje-potwierdzenia");
    dostep("B-oczekuje-potwierdzenia");
    assert(cofnij());
    assert(grafika_tryb_ekranu().szerokosc == A_TRYB.szerokosc && gpu->fb_width == A_TRYB.szerokosc);
    assert(gpu->fb_vaddr != a_fb && zwolniony(a_fb));   // przywrocenie = nowy backing, nie stary wskaznik
    niezmienniki("cofnij->A");
    dostep("cofnij->A");
}

static void p_nierozstrzygniety_detach() {
    b_bez_pierwszej_prezentacji();
    // Kazdy DETACH bez odbicia fence -> NIEROZSTRZYGNIETA: backing zatrzymany (GPU-SAFE), nigdy nie zwolniony.
    regula(VIRTIO_GPU_CMD_RESOURCE_DETACH_BACKING, GpuAkcjaUrzadzenia::BEZ_FENCE, 1000);
    const uint32_t r = zastosuj(C_TRYB, 100, 0, false, false);
    std::printf("[WYNIK] zastosuj(C)=%u zatrzymanych=%u\n", r, gpu->backing_zatrzymanych);
    assert(r == EKRAN_SPRZET);
    assert(gpu->backing_zatrzymanych >= 1);
    std::vector<const void*> zatrzymane;
    for (uint32_t i = 0; i < VIRTIO_GPU_BACKING_ZATRZYMANE_MAKS; ++i)
        if (gpu->backing_zatrzymane[i].vaddr) zatrzymane.push_back(gpu->backing_zatrzymane[i].vaddr);
    for (auto z : zatrzymane) {
        std::printf("[TOZSAMOSC] zatrzymany=%p klasa=%s\n", z, klasa(z));
        assert(zywy(z) && !g_host_fb_zwolnienia.count(const_cast<void*>(z)));
    }
    niezmienniki("po-nierozstrzygnietym-DETACH");
    dostep("po-nierozstrzygnietym-DETACH");
    // GPU-SAFE: bez potwierdzonego resetu kolejny backing nie powstaje; grafika pozostaje spojna.
    assert(zastosuj(A_TRYB, 100, 0, false, false) == EKRAN_SPRZET);
    niezmienniki("po-kolejnej-probie-z-zatrzymanym");
    dostep("po-kolejnej-probie-z-zatrzymanym");
    for (auto z : zatrzymane) assert(zywy(z) && !g_host_fb_zwolnienia.count(const_cast<void*>(z)));   // terminalny: nigdy do puli
}

static void p_odmowa_nieopublikowanego() {
    // Urzadzenie trwale odrzuca prezentacje B: B nie moze byc opublikowany, wiec zmiana na C musi zostac
    // odrzucona bez wycofania B (zadnego DETACH/zwolnienia pozyczonego backingu).
    b_bez_pierwszej_prezentacji();
    const void* b_fb = gpu->fb_vaddr; const uint32_t b_res = gpu->resource_id;
    regula(VIRTIO_GPU_CMD_RESOURCE_DETACH_BACKING, GpuAkcjaUrzadzenia::BEZ_FENCE, 1000);
    g_mock.gpu_fail_cmd_type = VIRTIO_GPU_CMD_TRANSFER_TO_HOST_2D;
    const uint32_t r = zastosuj(C_TRYB, 100, 0, false, false);
    std::printf("[WYNIK] zastosuj(C)=%u B.res=%u B.przylaczony=%d B.zywy=%d B.zwolniony=%d zatrzymanych=%u\n", r, b_res,
                int(g_gpu_wyrocznia.przylaczone.count(b_res)), int(zywy(b_fb)), int(zwolniony(b_fb)), gpu->backing_zatrzymanych);
    niezmienniki("odmowa-nieopublikowanego");
    assert(r == EKRAN_SPRZET);
    assert(zywy(b_fb) && gpu->fb_vaddr == b_fb && g_gpu_wyrocznia.przylaczone.count(b_res));
    dostep("odmowa-nieopublikowanego");
    g_mock.gpu_fail_cmd_type = 0;
    g_gpu_wyrocznia.reguly.clear();
    // Urzadzenie znow prezentuje: kolejna zmiana dziala zwyklym potokiem.
    assert(zastosuj(C_TRYB, 100, 0, false, false) == EKRAN_OK);
    niezmienniki("po-odzyskaniu-prezentacji");
    dostep("po-odzyskaniu-prezentacji");
}

// Po wycofaniu w kroku 0 aktywny jest A; zadanie o wymiarach A pomija CREATE (virtio_gpu_cmd_resource_create_2d
// zwraca true dla wymiarow aktywnego zasobu), a ATTACH trafia do identyfikatora zasobu zwolnionego wlasnie przez UNREF.
// Atrapa nie modeluje istnienia zasobu; QEMU (virtio_gpu_resource_attach_backing) odpowiada wtedy
// ERR_INVALID_RESOURCE_ID - modelowane jednorazowa regula ODRZUC dla ATTACH.
static void attach_do_nieistniejacego_odrzucony() { regula(VIRTIO_GPU_CMD_RESOURCE_ATTACH_BACKING, GpuAkcjaUrzadzenia::ODRZUC, 1); }

static void p_cofnij_nieudane() {
    // Druga instancja tej samej klasy: cofnij() (takze po 15 s bez potwierdzenia) przy B z nieopublikowanym scanoutem.
    regula(VIRTIO_GPU_CMD_TRANSFER_TO_HOST_2D, GpuAkcjaUrzadzenia::ODRZUC, 1000);
    assert(zastosuj(B_TRYB, 100, 0, false, true) == EKRAN_OCZEKUJE);
    g_gpu_wyrocznia.reguly.clear();
    const void* b_fb = gpu->fb_vaddr;
    assert(gpu->initial_scanout_pending && gpu->old_resource_id);
    attach_do_nieistniejacego_odrzucony();
    const size_t p0 = g_mock.gpu_commands_seen.size(), l0 = g_klog_lines.size();
    const bool ok = cofnij();
    slad("cofnij", p0, l0);
    g_gpu_wyrocznia.reguly.clear();
    std::printf("[WYNIK] cofnij()=%d B.fb=%p B.zwolniony=%d drv.fb=%p %ux%u\n", int(ok), b_fb, int(zwolniony(b_fb)), gpu->fb_vaddr,
                gpu->fb_width, gpu->fb_height);
    niezmienniki("cofnij-nieudane");
    dostep("cofnij-nieudane");
}

static void p_powrot_do_wymiarow_a() {
    // A -> B (pierwsza prezentacja B odrzucona) -> z powrotem do wymiarow A: jedna awaria urzadzenia wystarcza.
    const void* a_fb = gpu->fb_vaddr;
    b_bez_pierwszej_prezentacji();
    const void* b_fb = gpu->fb_vaddr;
    attach_do_nieistniejacego_odrzucony();
    const size_t p0 = g_mock.gpu_commands_seen.size(), l0 = g_klog_lines.size();
    const uint32_t r = zastosuj(A_TRYB, 100, 0, false, false);
    slad("zastosuj(A)", p0, l0);
    g_gpu_wyrocznia.reguly.clear();
    std::printf("[WYNIK] zastosuj(A)=%u A.fb=%p B.fb=%p B.zwolniony=%d drv.fb=%p %ux%u zatrzymanych=%u\n", r, a_fb, b_fb,
                int(zwolniony(b_fb)), gpu->fb_vaddr, gpu->fb_width, gpu->fb_height, gpu->backing_zatrzymanych);
    niezmienniki("powrot-do-A");
    dostep("powrot-do-A");
}

static void p_awaria_alokacji() {
    // Awaria alokacji bufora wlasnego (tapeta/backbuffer trybu C) przy B pozyczonym i nieopublikowanym:
    // transakcja konczy sie przed zablokowaniem ekranu, sterownik i pozyczony B nietkniete (fail closed).
    b_bez_pierwszej_prezentacji();
    const void* b_fb = gpu->fb_vaddr; const uint32_t b_res = gpu->resource_id;
    g_awaria_alokacji_za = 0;
    const uint32_t r = zastosuj(C_TRYB, 100, 0, false, false);
    std::printf("[WYNIK] zastosuj(C)=%u odmowione_alokacje=%u B.zywy=%d\n", r, g_odmowione_alokacje, int(zywy(b_fb)));
    assert(r == EKRAN_PAMIEC && g_odmowione_alokacje == 1);
    assert(gpu->fb_vaddr == b_fb && gpu->resource_id == b_res && zywy(b_fb));
    niezmienniki("awaria-alokacji");
    dostep("awaria-alokacji");
}

static void p_te_same_wymiary_inna_tozsamosc() {
    // Powrot do trybu o tych samych wymiarach tworzy NOWY backing (inna tozsamosc); grafika musi wskazywac
    // nowy, a nie zwolniony backing o identycznych wymiarach.
    const void* a_fb = gpu->fb_vaddr; const uint32_t a_res = gpu->resource_id;
    assert(zastosuj(B_TRYB, 100, 0, false, false) == EKRAN_OK);
    assert(zastosuj(A_TRYB, 100, 0, false, false) == EKRAN_OK);
    std::printf("[TOZSAMOSC] A.fb=%p A.res=%u A2.fb=%p A2.res=%u A.zwolniony=%d\n", a_fb, a_res, gpu->fb_vaddr, gpu->resource_id,
                int(zwolniony(a_fb)));
    assert(gpu->fb_width == A_TRYB.szerokosc && gpu->fb_vaddr != a_fb && zwolniony(a_fb));
    assert(grafika_pobierz_wiersz_backbuffer(0) == gpu->fb_vaddr);
    niezmienniki("A2-te-same-wymiary");
    dostep("A2-te-same-wymiary");
}

static std::string plik(const char* sciezka) {
    FILE* f = std::fopen(sciezka, "rb"); assert(f);
    std::string s; char b[65536]; size_t n;
    while ((n = std::fread(b, 1, sizeof b, f)) > 0) s.append(b, n);
    std::fclose(f); return s;
}

static void p_predykat_zgodny_z_krokiem_0() {
    // Warunek ochrony w grafice musi byc dokladnie warunkiem kroku 0 sterownika (jedno zrodlo semantyki).
    const std::string w = "old_resource_id&&drv->initial_scanout_pending&&!drv->old_scanout_pending";
    const std::string gpu_src = plik("sterowniki/virtio/virtio_gpu.cpp"), graf = plik("sterowniki/grafika/grafika.cpp");
    const bool krok0 = gpu_src.find("if(drv->" + w + ") {\n        if(!virtio_gpu_rollback_modeset(drv))return false;") != std::string::npos;
    const bool ochrona = graf.find("if(drv->" + w + "){\n            PrzeniesNaEkran();") != std::string::npos;
    std::printf("[WYNIK] krok0=%d ochrona=%d\n", int(krok0), int(ochrona));
    assert(krok0 && ochrona);
}

static void p_powtarzane_niepowodzenia() {
    std::set<const void*> widziane;
    for (int i = 0; i < 4; ++i) {
        b_bez_pierwszej_prezentacji();
        widziane.insert(gpu->fb_vaddr);
        regula(VIRTIO_GPU_CMD_RESOURCE_CREATE_2D, GpuAkcjaUrzadzenia::ODRZUC, 1);
        (void)zastosuj(i % 2 ? A_TRYB : C_TRYB, 100, 0, false, false);
        char e[48]; std::snprintf(e, sizeof e, "cykl-%d", i);
        niezmienniki(e);
        dostep(e);
        // powrot do stanu z potwierdzonym scanoutem przed kolejnym cyklem
        zablokuj_ekran(); skladacz_obrazu_oznacz_dirty(); skladacz_obrazu_zloz_klatke(); odblokuj_ekran();
        if (gpu->fb_width != A_TRYB.szerokosc) assert(zastosuj(A_TRYB, 100, 0, false, false) == EKRAN_OK);
    }
    assert(g_host_fb_allocs.size() <= 2);   // brak narastania backingow
}

static void p_odzyskanie() {
    b_bez_pierwszej_prezentacji();
    g_mock.gpu_fail_cmd_type = VIRTIO_GPU_CMD_RESOURCE_CREATE_2D;
    (void)zastosuj(C_TRYB, 100, 0, false, false);
    g_mock.gpu_fail_cmd_type = 0;
    niezmienniki("po-awarii");
    dostep("po-awarii");
    // kolejna, poprawna zmiana trybu po awarii
    const uint32_t r = zastosuj(C_TRYB, 100, 0, false, false);
    std::printf("[WYNIK] zastosuj(C) po awarii=%u\n", r);
    assert(r == EKRAN_OK);
    assert(grafika_pobierz_wiersz_backbuffer(0) == gpu->fb_vaddr && !gpu->initial_scanout_pending);
    niezmienniki("odzyskanie-C");
    dostep("odzyskanie-C");
}

static void p_kursor_i_scanout() {
    b_bez_pierwszej_prezentacji();
    regula(VIRTIO_GPU_CMD_RESOURCE_CREATE_2D, GpuAkcjaUrzadzenia::ODRZUC, 1);
    (void)zastosuj(C_TRYB, 100, 0, false, false);
    niezmienniki("kursor-po-awarii");
    dostep("kursor-po-awarii");
    // Ruch kursora po awarii (plaszczyzna kursora VirtIO jest osobnym zasobem; nie dotyka backingu ramki).
    zaktualizuj_mysze_pozycja_zrodlo(10, 10, 0, "own-r");
    zaktualizuj_mysze_pozycja_zrodlo(200, 150, 0, "own-r");
    assert(g_gpu_wyrocznia.naruszenia.empty());
    niezmienniki("kursor-po-ruchu");
}

struct Przypadek { const char* nazwa; void (*f)(); };
static const Przypadek PRZYPADKI[] = {
    {"reprodukcja-A-L", p_reprodukcja},
    {"kolejna-nieudana-jednorazowa", p_kolejna_nieudana_jednorazowa},
    {"sukces-A-B", p_sukces_a_b},
    {"niepelna-prezentacja-B", p_niepelna_prezentacja_b},
    {"kolejna-udana", p_kolejna_udana},
    {"normalny-rollback", p_normalny_rollback},
    {"nierozstrzygniety-DETACH", p_nierozstrzygniety_detach},
    {"odmowa-nieopublikowanego", p_odmowa_nieopublikowanego},
    {"cofnij-nieudane", p_cofnij_nieudane},
    {"powrot-do-wymiarow-A", p_powrot_do_wymiarow_a},
    {"awaria-alokacji", p_awaria_alokacji},
    {"te-same-wymiary-inna-tozsamosc", p_te_same_wymiary_inna_tozsamosc},
    {"predykat-zgodny-z-krokiem-0", p_predykat_zgodny_z_krokiem_0},
    {"powtarzane-niepowodzenia", p_powtarzane_niepowodzenia},
    {"odzyskanie", p_odzyskanie},
    {"kursor-i-scanout", p_kursor_i_scanout},
};

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::vector<uint32_t> native(1280 * 720, 0); natywny = &native; init(native, true);
    powitanie_inicjalizuj(false);
    input_reset_all(); input_set_pointer_ready(true);
    VirtioPciDevice device{}; assert(setup_mock_gpu_device(&device)); gpu_scanout_model.reset(); assert(virtio_gpu_init(&device));
    gpu = virtio_gpu_get_driver(0); assert(gpu && gpu->initialized);
    assert(grafika_aktywuj_virtio_gpu(gpu));
    ekran_inicjalizuj();
    PrezentacjaStartu::zakoncz_inicjalizacje();   // kolejnosc produkcyjna: kernel.cpp ekran_inicjalizuj -> zakoncz_inicjalizacje
    assert(!PrezentacjaStartu::stan().inicjalizacja);
    assert(utworz_warstwe(1, 0, 0, 1280, 720, 0) >= 0);
    assert(skladacz_obrazu_publikuj_klatke(1));
    g_gpu_wyrocznia.aktywna = true;
    zablokuj_ekran(); skladacz_obrazu_oznacz_dirty(); skladacz_obrazu_zloz_klatke(); odblokuj_ekran();
    assert(grafika_pobierz_wiersz_backbuffer(0) == gpu->fb_vaddr);   // tryb A pozyczony
    assert(gpu->fb_width == A_TRYB.szerokosc && gpu->fb_height == A_TRYB.wysokosc && !gpu->initial_scanout_pending);
    const char* tylko = argc > 1 ? argv[1] : nullptr;
    unsigned zdane = 0, niezdane = 0;
    for (const auto& p : PRZYPADKI) {
        if (tylko && std::string(tylko) != p.nazwa) continue;
        std::printf("=== PRZYPADEK %s ===\n", p.nazwa);
        const pid_t pid = fork();
        if (pid == 0) {
            bledy = 0; checks = 0;
            p.f();
            if (!g_gpu_wyrocznia.naruszenia.empty()) { g_gpu_wyrocznia.wypisz(); ++bledy; }
            std::printf("[KONIEC] %s asercje=%u naruszenia_niezmiennikow=%u\n", p.nazwa, checks, bledy);
            std::fflush(stdout);
            _exit(bledy ? 3 : 0);
        }
        int st = 0; waitpid(pid, &st, 0);
        const bool ok = WIFEXITED(st) && WEXITSTATUS(st) == 0;
        std::printf("=== WYNIK %s: %s (%s %d) ===\n", p.nazwa, ok ? "PASS" : "FAIL",
                    WIFEXITED(st) ? "kod" : "sygnal", WIFEXITED(st) ? WEXITSTATUS(st) : WTERMSIG(st));
        (ok ? zdane : niezdane)++;
    }
    std::printf("PODSUMOWANIE desktop-own: PASS=%u FAIL=%u\n", zdane, niezdane);
    return niezdane ? 1 : 0;
}
