/*
 * 6-S.5a-GPU-NATIVE-PREP (WYLACZNIE kopia diagnostyczna kernel.cpp): definicja rekordu dowodowego oraz sterownik
 * scenariusza GPU1 wykonywany RAZ po virtio_gpu_probe_and_init(), PRZED grafika_aktywuj_virtio_gpu (to samo miejsce, w
 * ktorym produkcyjny tryb testowy wykonuje virtio_gpu_test_teardown_reinit). Przed aktywacja pulpitu modul grafiki nie
 * pozycza jeszcze bufora ramki GPU jako backbuffera, wiec reset (G5) nie zostawia zadnego pisarza zwolnionych ramek.
 *
 * Sterownik wywoluje WYLACZNIE produkcyjne funkcje: virtio_gpu_render_test_pattern, virtio_gpu_cursor_set_shape,
 * virtio_gpu_cursor_move, virtio_gpu_setup_framebuffer, virtio_gpu_free_stale_resource, virtio_gpu_rollback_modeset,
 * virtio_gpu_reset, virtio_gpu_init. Zadnych potwierdzen, odpowiedzi ani decyzji wytworzonych przez scenariusz.
 *
 * Punkty obserwacji: "[6S5A-G] PUNKT <n> STAN ...", "[6S5A-G] PUNKT <n> OKNO ms=<d>", petla diag6s5a_okno_audytu z
 * IF = 0 (host zatrzymuje VM w oknie, czyta pamiec i wznawia), "[6S5A-G] PUNKT <n> KONIEC-OKNA pauza_ms=<d>".
 * Krok nieudany konczy scenariusz (bez dalszych krokow, bez ponowien): "[6S5A-G] SCENARIUSZ BLAD: <krok>". *
 * 6-S.5a-GPU-NATIVE-FINAL (GPU1-R): sterownik scenariusza BEZ ZMIAN (te same wywolania produkcyjne, ta sama kolejnosc
 * punktow); rekord w wersji 2 (diag6s5ag_wspolne.h). Scenariusz wykonuje sie przed grafika_aktywuj_virtio_gpu, wiec NIE
 * waliduje sciezki porazki pulpitu (GPU-DESKTOP-OWN-R) ani bez wstrzykniec - sciezek porazki modesetu (GPU-MODESET-R).
 */
#if BURSZTYN_DIAG_6S5A_G
#include "narzedzia/fixtures/diag6s5a_g/diag6s5ag_wspolne.h"
extern "C" {
__attribute__((used, aligned(64))) volatile Diag6s5aGDowod g_diag6s5ag_dowod = {
    DIAG6S5AG_MAGIA, DIAG6S5AG_WERSJA, BURSZTYN_DIAG_6S5A_G_SCENARIUSZ, DIAG6S5AG_SLOW, {}, 1, 0, 0, 0, 0, {}, {}};
}

namespace Diag6s5aG {
static constexpr uint64_t OKNO_MS = 4000;
static const char* const PUNKTY[DIAG6S5AG_PUNKTOW] = {
    "G0-init", "G1-kursor", "G2-modeset", "G3-potwierdzenie", "WZ-wycofanie", "G5-reset", "G5R-reinit"};
static char linia[192];
static size_t dl = 0;
static void start() { dl = 0; linia[0] = 0; }
static void s(const char* t) { while (t && *t && dl + 2 < sizeof(linia)) linia[dl++] = *t++; linia[dl] = 0; }
static void h(uint64_t v) {
    s("0x");
    char b[17];
    for (int i = 0; i < 16; ++i) b[i] = "0123456789abcdef"[(v >> (60 - 4 * i)) & 0xFU];
    b[16] = 0;
    s(b);
}
static void d(uint64_t v) {
    char b[21]; int i = 20; b[i] = 0;
    do { b[--i] = static_cast<char>('0' + v % 10); v /= 10; } while (v && i > 0);
    s(b + i);
}
static void wypisz() { s("\n"); serial_wypisz(linia); }
static uint64_t cr3() { uint64_t v; asm volatile("mov %%cr3, %0" : "=r"(v)); return v; }
static uint64_t zablokuj() { uint64_t fl; asm volatile("pushfq; pop %0; cli" : "=r"(fl) :: "memory"); return fl; }
static void odblokuj(uint64_t fl) { if (fl & (1ULL << 9)) asm volatile("sti" ::: "memory"); }

/* Ta sama nazwa i kontrakt co okno 6-S.5a / FAIL-PREP: host rozpoznaje RIP w tej funkcji, IF = 0. */
extern "C" __attribute__((noinline, used)) void diag6s5a_okno_audytu(uint64_t ns) {
    const uint64_t t0 = czas_monotoniczny_ns();
    while (czas_monotoniczny_ns() - t0 < ns) asm volatile("pause");
}

/* Zdarzenie granicy punktu (ten sam slad co haki virtio_gpu.cpp; jedyny vCPU, IF = 0 w trakcie zapisu). */
static void zdarzenie_punktu(unsigned idx, uint64_t wolne) {
    volatile Diag6s5aGDowod& D = g_diag6s5ag_dowod;
    if (!D.uzbrojony) return;
    const uint64_t i = D.liczba_zdarzen;
    if (i >= DIAG6S5AG_ZDARZEN) { D.przepelnienie_zdarzen = D.przepelnienie_zdarzen + 1; return; }
    volatile Diag6s5aGZdarzenie& z = D.z[i];
    z.seq = i + 1;
    z.rodzaj = ZD_PUNKT;
    z.polecenie = idx;
    z.a = wolne;
    z.b = 0;
    z.c = 0;
    z.d = 0;
    z.e = 0;
    z.f = 0;   // wersja 2: pola zakonczenia controlq nie dotycza granicy punktu
    z.g = 0;
    z.h = 0;
    z.i = 0;
    z.j = 0;
    D.liczba_zdarzen = i + 1;
}

static void punkt(unsigned idx) {
    volatile Diag6s5aGDowod& D = g_diag6s5ag_dowod;
    const uint64_t fl = zablokuj();
    const uint64_t wolne = pmm_pobierz_wolne_ramki();
    D.p[G_ETAP] = idx + 1;
    D.p[G_WOLNE0 + idx] = wolne;
    zdarzenie_punktu(idx, wolne);
    const char* nazwa = PUNKTY[idx];
    start(); s("[6S5A-G] PUNKT "); s(nazwa); s(" STAN scenariusz="); d(BURSZTYN_DIAG_6S5A_G_SCENARIUSZ);
    s(" etap="); d(idx + 1); s(" zdarzen="); d(D.liczba_zdarzen); s(" cr3="); h(cr3()); wypisz();
    start(); s("[6S5A-G] PUNKT "); s(nazwa); s(" OKNO ms="); d(OKNO_MS); wypisz();
    const uint64_t t0 = czas_monotoniczny_ns();
    diag6s5a_okno_audytu(OKNO_MS * 1000000ULL);
    const uint64_t t1 = czas_monotoniczny_ns();
    start(); s("[6S5A-G] PUNKT "); s(nazwa); s(" KONIEC-OKNA pauza_ms="); d((t1 - t0) / 1000000ULL); wypisz();
    odblokuj(fl);
}

static void koniec(const char* blad) {
    volatile Diag6s5aGDowod& D = g_diag6s5ag_dowod;
    D.uzbrojony = 0;   // haki rozbrojone: produkcyjna aktywacja pulpitu nie jest juz rejestrowana
    start();
    if (blad) { s("[6S5A-G] SCENARIUSZ BLAD: "); s(blad); }
    else { D.p[G_KONIEC] = 1; s("[6S5A-G] SCENARIUSZ ZAKONCZONY"); }
    wypisz();
}

static uint64_t w(bool b) { return b ? DIAG6S5AG_W_PRAWDA : DIAG6S5AG_W_FALSZ; }

static void sonda(uint32_t liczba) {
    start(); s("[6S5A-G] SONDA virtio_gpu="); d(liczba); wypisz();
    if (liczba == 0) koniec("brak urzadzenia VirtIO-GPU");
}

static uint32_t g_ksztalt[16 * 16];

static void przebieg(VirtioGpuDriver* drv, bool tryb_testowy) {
    volatile Diag6s5aGDowod& D = g_diag6s5ag_dowod;
    start(); s("[6S5A-G] SCENARIUSZ START GPU1"); wypisz();
    if (tryb_testowy) { D.p[G_TRYB_TESTOWY] = 1; koniec("tryb testowy produkcji (wlasna sekwencja GPU)"); return; }
    D.p[G_HPET] = hpet_dostepny() ? 1 : 2;
    if (!hpet_dostepny()) { koniec("brak HPET (okno audytu niemozliwe)"); return; }
    if (!drv || !drv->initialized || !drv->dev) { koniec("sterownik VirtIO-GPU niezainicjalizowany"); return; }
    VirtioPciDevice* dev = drv->dev;
    D.p[G_DRV] = reinterpret_cast<uint64_t>(drv);
    D.p[G_DEV] = reinterpret_cast<uint64_t>(dev);
    D.p[G_BDF] = (static_cast<uint64_t>(dev->bus) << 16) | (static_cast<uint64_t>(dev->slot) << 8) | dev->func;

    // Ten sam stan publikacji co produkcyjny tryb testowy przed wlasnymi wzorcami (kernel.cpp, galaz tryb_testowy).
    PrezentacjaStartu::wybierz_backend();
    PrezentacjaStartu::przygotowana();
    D.p[G_PREZENTACJA] = w(PrezentacjaStartu::dozwolona());
    if (!PrezentacjaStartu::dozwolona()) { koniec("publikacja niedozwolona"); return; }

    // G0: pierwsza pelna ramka -> TRANSFER, odroczony SET_SCANOUT zasobu poczatkowego, FLUSH.
    D.p[G_W_WZORZEC_G0] = w(virtio_gpu_render_test_pattern(drv));
    punkt(0);
    if (D.p[G_W_WZORZEC_G0] != DIAG6S5AG_W_PRAWDA) { koniec("G0 wzorzec / publikacja"); return; }

    // G1: ksztalt i ruch kursora przez cursorq (zasob kursora utworzony w produkcyjnym virtio_gpu_init).
    for (uint32_t i = 0; i < 16 * 16; ++i) g_ksztalt[i] = 0xFFFFBF00U;
    D.p[G_W_KURSOR_KSZTALT] = w(virtio_gpu_cursor_set_shape(drv, g_ksztalt, 16, 16, 0, 0));
    D.p[G_W_KURSOR_RUCH] = w(virtio_gpu_cursor_move(drv, 100, 100));
    punkt(1);
    if (D.p[G_W_KURSOR_KSZTALT] != DIAG6S5AG_W_PRAWDA || D.p[G_W_KURSOR_RUCH] != DIAG6S5AG_W_PRAWDA) {
        koniec("G1 kursor"); return;
    }

    // G2: zmiana rozdzielczosci; publikacja nowego zasobu (SET_SCANOUT po pierwszej pelnej ramce); stary w old_*.
    D.p[G_W_SETUP_G2] = w(virtio_gpu_setup_framebuffer(drv, 1024, 768));
    if (D.p[G_W_SETUP_G2] == DIAG6S5AG_W_PRAWDA) D.p[G_W_WZORZEC_G2] = w(virtio_gpu_render_test_pattern(drv));
    punkt(2);
    if (D.p[G_W_WZORZEC_G2] != DIAG6S5AG_W_PRAWDA) { koniec("G2 modeset"); return; }

    // G3: stary zasob - DETACH z fence, UNREF, zwolnienie wylacznie po potwierdzeniu (produkcyjna polityka).
    virtio_gpu_free_stale_resource(drv);
    punkt(3);

    // WZ: przygotowany (nieopublikowany) tryb wycofany produkcyjnym rollbackiem; scanout nie opuscil biezacego zasobu.
    D.p[G_W_SETUP_WZ] = w(virtio_gpu_setup_framebuffer(drv, 800, 600, true));
    if (D.p[G_W_SETUP_WZ] == DIAG6S5AG_W_PRAWDA) D.p[G_W_WYCOFANIE] = w(virtio_gpu_rollback_modeset(drv));
    punkt(4);
    if (D.p[G_W_WYCOFANIE] != DIAG6S5AG_W_PRAWDA) { koniec("WZ wycofanie"); return; }

    // G5: produkcyjny reset (status 0, potwierdzajacy odczyt 0), potem zwolnienie backingow.
    D.p[G_W_RESET] = w(virtio_gpu_reset(drv));
    punkt(5);
    if (D.p[G_W_RESET] != DIAG6S5AG_W_PRAWDA) { koniec("G5 reset"); return; }

    // G5R: produkcyjna ponowna inicjalizacja (dalszy rozruch jak po sondzie).
    D.p[G_W_REINIT] = w(virtio_gpu_init(dev));
    punkt(6);
    koniec(D.p[G_W_REINIT] == DIAG6S5AG_W_PRAWDA ? nullptr : "G5R ponowna inicjalizacja");
}
}  // namespace Diag6s5aG
#endif
