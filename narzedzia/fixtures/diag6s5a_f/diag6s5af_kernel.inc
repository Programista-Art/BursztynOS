/*
 * 6-S.5a-FAIL-PREP (WYLACZNIE kopia diagnostyczna kernel.cpp): definicja rekordu dowodowego i uzbrojenia (wszystkie
 * scenariusze) oraz sterownik scenariusza F-H4 / F-DMA wykonywany raz w petli PID 0 po "System operacyjny gotowy!".
 * F-H1 nie ma sterownika: wstrzykniecie dziala w InicjalizujVMM, start konczy produkcyjne zatrzymaj_start_pamieci.
 *
 * Punkty obserwacji (F-H4, F-DMA): linia "[6S5A-F] PUNKT <n> STAN cr3=..." oraz "[6S5A-F] PUNKT <n> OKNO ms=<d>",
 * potem petla diag6s5a_okno_audytu z IF = 0 (host zatrzymuje VM w oknie, czyta pamiec i wznawia). Wyniki sa
 * twierdzeniami jadra w rekordzie g_diag6s5af_dowod - akceptacja porownuje je z niezaleznym odczytem hosta.
 */
#if BURSZTYN_DIAG_6S5A_F
#include "narzedzia/fixtures/diag6s5a_f/diag6s5af_wspolne.h"
extern "C" {
__attribute__((used, aligned(64))) volatile Diag6s5aFDowod g_diag6s5af_dowod = {
    DIAG6S5AF_MAGIA, DIAG6S5AF_WERSJA, BURSZTYN_DIAG_6S5A_F_SCENARIUSZ, DIAG6S5AF_SLOW, {}};
__attribute__((used)) volatile uint64_t g_diag6s5af_pa = 0;
__attribute__((used)) volatile uint64_t g_diag6s5af_zakres_pa[2] = {0, 0};
__attribute__((used)) volatile uint64_t g_diag6s5af_zakres_n[2] = {0, 0};
__attribute__((used)) const void* volatile g_diag6s5af_urzadzenie = nullptr;
}

#if BURSZTYN_DIAG_6S5A_F_SCENARIUSZ != DIAG6S5AF_FH1
#include "wlasnosc_ramek.h"
bool CzyRamkaWolna(uint64_t adres_fizyczny);   // pmm.cpp (bez deklaracji w naglowku; tylko odczyt bitmapy)
#ifdef BURSZTYN_DIAG_6S5AF_HOST
uint64_t diag6s5af_host_cr3();
void diag6s5af_host_okno(const char* punkt);
volatile uint64_t* diag6s5af_host_ramka(uint64_t pa);
void diag6s5af_host_czekaj(uint64_t ms);
#endif
namespace Diag6s5aF {
static constexpr uint64_t OKNO_MS = 4000;
volatile bool g_oczekuje = false;   // zewnetrzne wiazanie: deklaracja K_DEKL w kernel.cpp przed uzyciem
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
#ifdef BURSZTYN_DIAG_6S5AF_HOST
/* Test hosta (testy/test_6s5a_fail_prep_host.cpp): te same funkcje scenariusza, bez instrukcji uprzywilejowanych;
 * okno punktu obserwacji = wywolanie obserwatora testu (odpowiednik zatrzymania VM i odczytu pamieci przez hosta). */
static uint64_t cr3() { return diag6s5af_host_cr3(); }
static uint64_t zablokuj() { return 0; }
static void odblokuj(uint64_t) {}
static void okno(const char* nazwa) { diag6s5af_host_okno(nazwa); }
[[maybe_unused]] static volatile uint64_t* ramka(uint64_t pa) { return diag6s5af_host_ramka(pa); }
#else
static uint64_t cr3() { uint64_t v; asm volatile("mov %%cr3, %0" : "=r"(v)); return v; }
static uint64_t zablokuj() { uint64_t fl; asm volatile("pushfq; pop %0; cli" : "=r"(fl) :: "memory"); return fl; }
static void odblokuj(uint64_t fl) { if (fl & (1ULL << 9)) asm volatile("sti" ::: "memory"); }
[[maybe_unused]] static volatile uint64_t* ramka(uint64_t pa) {
    return static_cast<volatile uint64_t*>(FizycznyDoWirtualnego(pa));
}

/* Ta sama nazwa i kontrakt co okno 6-S.5a: host rozpoznaje RIP w tej funkcji, IF = 0. */
extern "C" __attribute__((noinline, used)) void diag6s5a_okno_audytu(uint64_t ns) {
    const uint64_t t0 = czas_monotoniczny_ns();
    while (czas_monotoniczny_ns() - t0 < ns) asm volatile("pause");
}
static void okno(const char*) { diag6s5a_okno_audytu(OKNO_MS * 1000000ULL); }
#endif

static void punkt(const char* nazwa) {
    const uint64_t fl = zablokuj();
    start(); s("[6S5A-F] PUNKT "); s(nazwa); s(" STAN scenariusz="); d(BURSZTYN_DIAG_6S5A_F_SCENARIUSZ);
    s(" etap="); d(g_diag6s5af_dowod.p[0]); s(" cr3="); h(cr3()); wypisz();
    start(); s("[6S5A-F] PUNKT "); s(nazwa); s(" OKNO ms="); d(OKNO_MS); wypisz();
    const uint64_t t0 = czas_monotoniczny_ns();
    okno(nazwa);
    const uint64_t t1 = czas_monotoniczny_ns();
    start(); s("[6S5A-F] PUNKT "); s(nazwa); s(" KONIEC-OKNA pauza_ms="); d((t1 - t0) / 1000000ULL); wypisz();
    odblokuj(fl);
}

/* Oczekiwanie z wlaczonymi przerwaniami (zegar, IRQ): przedzial, w ktorym automatyczne ponowienie mogloby wystapic. */
#ifdef BURSZTYN_DIAG_6S5AF_HOST
static void czekaj_ms(uint64_t ms) { diag6s5af_host_czekaj(ms); }
#else
static void czekaj_ms(uint64_t ms) {
    const uint64_t t0 = czas_monotoniczny_ns();
    while (czas_monotoniczny_ns() - t0 < ms * 1000000ULL) asm volatile("pause");
}
#endif

static void blad(const char* co) { start(); s("[6S5A-F] SCENARIUSZ BLAD: "); s(co); wypisz(); }

#if BURSZTYN_DIAG_6S5A_F_SCENARIUSZ == DIAG6S5AF_FH4
static constexpr uint64_t SLOW_RAMKI = 4096 / 8;
static uint64_t wzor(uint64_t ziarno, uint64_t pa, uint64_t i) { return (ziarno ^ (pa + 8 * i)) * 0x9E3779B97F4A7C15ULL; }

/* Wlasciciel dedykowanej ramki: kontrakt BOOT-SAFE-R2 (WlasnoscRamek::skutek; tozsamosc zachowana dla ZACHOWANA /
 * NIEROZSTRZYGNIETA, zasob terminalny, bez ponowien). */
struct Wlasciciel { uint64_t pa = 0; bool terminalny = false; uint32_t wynik = 0; uint64_t proby = 0; };
static Wlasciciel g_wl;

static void przebieg() {
    volatile Diag6s5aFDowod& D = g_diag6s5af_dowod;
    D.p[FH4_ETAP] = 1;
    const uint64_t pa = reinterpret_cast<uint64_t>(ZaalokujRamke());
    if (pa == 0) { blad("FH4 brak ramki"); return; }
    volatile uint64_t* w = ramka(pa);
    if (!w) { blad("FH4 brak HHDM dla ramki"); return; }   // ramka zostaje zajeta (bez zwolnienia)
    g_wl.pa = pa;
    D.p[FH4_PA] = pa;
    const uint64_t ziarno = 0x46344832ULL ^ czas_monotoniczny_ns();
    D.p[FH4_ZIARNO] = ziarno;
    D.p[FH4_ETAP] = 2;
    for (uint64_t i = 0; i < SLOW_RAMKI; ++i) w[i] = wzor(ziarno, pa, i);
    start(); s("[6S5A-F] FH4 RAMKA pa="); h(pa); s(" ziarno="); h(ziarno); wypisz();
    punkt("FH4-K0-przed");

    PmmStatystykiZwalniania st0{}, st1{};
    PmmPobierzStatystykiZwalniania(&st0);
    D.p[FH4_WOLNE_PRZED] = pmm_pobierz_wolne_ramki();
    D.p[FH4_ODMOWY_PRZED] = st0.odmowy_sanityzacji;
    D.p[FH4_ZATRZYMANE_PRZED] = st0.zatrzymane_ramki;
    D.p[FH4_ETAP] = 3;
    g_diag6s5af_pa = pa;                                   // uzbrojenie: dokladnie ta ramka
    ++g_wl.proby;
    D.p[FH4_PROBY_WLASCICIELA] = g_wl.proby;
    const WynikZwolnieniaRamki wy = PmmZwolnijRamke(pa);   // RZECZYWISTE zwolnienie fizyczne (produkcja)
    const WlasnoscRamek::Skutek sk = WlasnoscRamek::skutek(wy);
    WlasnoscRamek::Bilans bil{};
    bil.dolicz(sk);
    g_wl.wynik = static_cast<uint32_t>(wy);
    if (WlasnoscRamek::tozsamosc_zachowana(sk)) g_wl.terminalny = true;   // metadane zostaja, brak ponowien
    else g_wl.pa = 0;
    PmmPobierzStatystykiZwalniania(&st1);
    D.p[FH4_WYNIK] = static_cast<uint64_t>(wy);
    D.p[FH4_SKUTEK] = static_cast<uint64_t>(sk);
    D.p[FH4_BILANS_ZWOLNIONE] = bil.zwolnione;
    D.p[FH4_BILANS_ZACHOWANE] = bil.zachowane;
    D.p[FH4_TERMINALNY] = g_wl.terminalny ? 1 : 0;
    D.p[FH4_WOLNE_PO] = pmm_pobierz_wolne_ramki();
    D.p[FH4_ODMOWY_PO] = st1.odmowy_sanityzacji;
    D.p[FH4_ZATRZYMANE_PO] = st1.zatrzymane_ramki;
    D.p[FH4_DECYZJA_PO] = st1.ostatnia_decyzja;
    D.p[FH4_BLEDNA_PO] = st1.ostatnia_bledna_pa;
    D.p[FH4_RAMKA_WOLNA_PO] = CzyRamkaWolna(pa) ? 1 : 0;
    bool wz = true;
    for (uint64_t i = 0; i < SLOW_RAMKI; ++i) wz = wz && w[i] == wzor(ziarno, pa, i);
    D.p[FH4_WZORZEC_OK] = wz ? 1 : 0;
    start(); s("[6S5A-F] FH4 ZWOLNIENIE pa="); h(pa); s(" wynik="); d(static_cast<uint64_t>(wy)); s(" skutek=");
    d(static_cast<uint64_t>(sk)); s(" terminalny="); d(g_wl.terminalny); wypisz();
    punkt("FH4-K1-po-odmowie");

    /* Kontrola ograniczenia: przydzialy nie zwracaja zatrzymanej ramki; inne ramki zwalniaja sie normalnie. */
    D.p[FH4_ETAP] = 4;
    uint64_t kontrolne[DIAG6S5AF_FH4_KONTROLNE] = {};
    uint64_t kol = 0, zw = 0, n = 0;
    for (uint64_t i = 0; i < DIAG6S5AF_FH4_KONTROLNE; ++i) {
        kontrolne[i] = reinterpret_cast<uint64_t>(ZaalokujRamke());
        if (!kontrolne[i]) break;
        ++n;
        if (kontrolne[i] == pa) ++kol;
    }
    for (uint64_t i = 0; i < n; ++i) {
        if (kontrolne[i] == pa) continue;                  // (nieosiagalne) nigdy nie zwalniamy zatrzymanej ramki
        if (PmmZwolnijRamke(kontrolne[i]) == WynikZwolnieniaRamki::ZWOLNIONA) ++zw;
    }
    D.p[FH4_KONTROLNE] = n;
    D.p[FH4_KOLIZJE] = kol;
    D.p[FH4_KONTROLNE_ZWOLNIONE] = zw;
    D.p[FH4_WOLNE_PO_KONTROLI] = pmm_pobierz_wolne_ramki();
    czekaj_ms(3000);
    D.p[FH4_ETAP] = 5;
    start(); s("[6S5A-F] FH4 KONTROLA przydzialy="); d(n); s(" kolizje="); d(kol); s(" zwolnione="); d(zw); wypisz();
    punkt("FH4-K2-koniec");
}
#else   // F-DMA
static uint64_t bdf(const VirtioPciDevice* v) { return uint64_t(v->bus) << 16 | uint64_t(v->slot) << 8 | v->func; }

static void przebieg() {
    volatile Diag6s5aFDowod& D = g_diag6s5af_dowod;
    D.p[FD_ETAP] = 1;
    VirtioRngDriver* drv = virtio_rng_get_driver();
    if (!drv || !drv->initialized || !drv->dev || !drv->vq || !dma_zywy(drv->dma) || !dma_zywy(drv->vq->dma)) {
        blad("FDMA brak aktywnego virtio-rng z zywymi buforami DMA");
        return;
    }
    VirtioPciDevice* dev = drv->dev;
    D.p[FD_DEV] = reinterpret_cast<uint64_t>(dev);
    D.p[FD_VQ] = reinterpret_cast<uint64_t>(drv->vq);
    D.p[FD_BDF] = bdf(dev);
    D.p[FD_STATUS_PRZED] = virtio_pci_get_status(dev);
    D.p[FD_RNG_PA] = drv->dma.physical_address;
    D.p[FD_RNG_STRONY] = drv->dma.page_count;
    D.p[FD_RNG_STAN_PRZED] = static_cast<uint64_t>(drv->dma.stan);
    D.p[FD_VQ_PA] = drv->vq->dma.physical_address;
    D.p[FD_VQ_STRONY] = drv->vq->dma.page_count;
    D.p[FD_VQ_STAN_PRZED] = static_cast<uint64_t>(drv->vq->dma.stan);
    D.p[FD_BEZ_WYCISZENIA_PRZED] = dma_zatrzymane_bez_wyciszenia();
    D.p[FD_WOLNE_PRZED] = pmm_pobierz_wolne_ramki();
    start(); s("[6S5A-F] FDMA URZADZENIE bdf="); h(D.p[FD_BDF]); s(" status="); h(D.p[FD_STATUS_PRZED]);
    s(" rng_pa="); h(D.p[FD_RNG_PA]); s(" vq_pa="); h(D.p[FD_VQ_PA]); wypisz();
    punkt("FDMA-K0-przed");

    D.p[FD_ETAP] = 2;
    g_diag6s5af_zakres_pa[0] = drv->dma.physical_address;   g_diag6s5af_zakres_n[0] = drv->dma.page_count;
    g_diag6s5af_zakres_pa[1] = drv->vq->dma.physical_address; g_diag6s5af_zakres_n[1] = drv->vq->dma.page_count;
    g_diag6s5af_urzadzenie = dev;                            // uzbrojenie: dokladnie to urzadzenie
    const bool r = virtio_rng_reset();                       // produkcyjny teardown: zadanie resetu + oczekiwanie
    D.p[FD_WYNIK_RESETU] = r ? 1 : 0;
    D.p[FD_HAS_ERROR_PO] = drv->has_error ? 1 : 0;
    D.p[FD_INITIALIZED_PO] = drv->initialized ? 1 : 0;
    D.p[FD_ETAP] = 3;
    /* Proba zwolnienia przez produkcyjna polityke VirtIO (jak sciezka odrzucenia DRIVER_OK w virtio-blk). Oczekiwane:
     * brak wyciszenia -> dma_zatrzymaj_bez_wyciszenia + parkowanie, urzadzenie terminalne, ZERO wywolan PMM. */
    const bool z = (r || drv->dev != dev) ? true : virtio_dma_zwolnij(dev, &drv->dma);
    D.p[FD_WYNIK_ZWOLNIJ] = z ? 1 : 0;
    D.p[FD_TERMINALNY_PO] = dev->dma_terminalny ? 1 : 0;
    D.p[FD_ZATRZYMANYCH_PO] = dev->dma_zatrzymanych;
    if (dev->dma_zatrzymanych > 0) {
        D.p[FD_PARK0_PA] = dev->dma_zatrzymane[0].physical_address;
        D.p[FD_PARK0_STAN] = static_cast<uint64_t>(dev->dma_zatrzymane[0].stan);
        D.p[FD_PARK0_WYNIK] = dev->dma_zatrzymane[0].wynik;
    }
    D.p[FD_BEZ_WYCISZENIA_PO] = dma_zatrzymane_bez_wyciszenia();
    D.p[FD_DMA_AKTYWNE_PO] = dev->dma_moze_byc_aktywne ? 1 : 0;
    D.p[FD_RNG_STAN_PO] = static_cast<uint64_t>(drv->dma.stan);
    D.p[FD_RNG_PA_PO] = drv->dma.physical_address;
    D.p[FD_VQ_STAN_PO] = drv->vq ? static_cast<uint64_t>(drv->vq->dma.stan) : 0xFF;
    /* Brak restartu z nierozstrzygnieta wlasnoscia: przydzial na urzadzeniu terminalnym musi byc odrzucony. */
    DmaBuffer t{};
    const bool p = virtio_dma_przydziel(dev, 4096, 4096, &t);
    D.p[FD_PRZYDZIAL_PO_TERMINALNYM] = p ? 1 : 0;           // (gdyby przyjety: deskryptor zostaje, bez zwolnienia)
    D.p[FD_WOLNE_PO] = pmm_pobierz_wolne_ramki();
    start(); s("[6S5A-F] FDMA RESET wynik="); d(r); s(" zadania="); d(D.p[FD_ZADANIA_RESETU]); s(" maskowane=");
    d(D.p[FD_ODCZYTY_MASKOWANE]); s(" zwolnij="); d(z); s(" terminalny="); d(D.p[FD_TERMINALNY_PO]); s(" zaparkowane=");
    d(D.p[FD_ZATRZYMANYCH_PO]); s(" pmm_wejscia="); d(D.p[FD_WEJSCIA_ZAKRESOW]); wypisz();
    punkt("FDMA-K1-po-resecie");
    D.p[FD_ETAP] = 4;
    czekaj_ms(3000);
    D.p[FD_ETAP] = 5;
    punkt("FDMA-K2-koniec");
}
#endif
} // namespace Diag6s5aF
#endif
#endif
