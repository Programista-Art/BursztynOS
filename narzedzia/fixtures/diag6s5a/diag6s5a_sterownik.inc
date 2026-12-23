/*
 * Faza 6-S.5a (akceptacja natywna) - WYLACZNIE wariant diagnostyczny (BURSZTYN_DIAG_6S5A, wymaga BURSZTYN_DIAG_SHM_6S4).
 * Dolaczany w izolowanej kopii jadro/rdzen/kernel.cpp bezposrednio po namespace Diag6s4 (latka
 * narzedzia/fixtures/diag6s5a/zastosuj_latke.py). Petla PID 0, po Diag6s4::przebieg().
 *
 * Zakres:
 *  - metadane CPU goscia (CPUID, CR0/CR4/EFER/CR3) - do skrzyzowania z QMP/QOM po stronie hosta;
 *  - punkty kontrolne audytu (IF = 0, twierdzenia jadra na COM1, stale okno czasu wirtualnego na zatrzymanie VM);
 *  - SHM Ring 3: jawny cykl E; A+B zywe (K1), wymuszone zakonczenie tworcy (K2); fail-stop F1 (sprzatanie odroczone
 *    konczy sie sukcesem) i F2 (trwaly Blad -> stan terminalny, K4) z wyrocznia negatywna (obiekt znacznika M);
 *  - przyrost ramek tablic przy aktywacji regionu strefy kodu z 0/1/2 zywymi klonami;
 *  - pomiary wydajnosci (rdtsc, kalibracja HPET) i najdluzsze sekcje IF = 0 (DiagOpoznieniaIrq).
 * Nie zmienia sciezek produkcyjnych: wstrzykniecia bledow SHM tylko w diag6s5a_shm.inc (preprocesor, ta kopia).
 */
#if BURSZTYN_DIAG_6S5A
#include "narzedzia/fixtures/diag6s5a/diag6s5a_wspolne.h"
#include "diag_opoznienia_irq.h"
#include "sprzatanie_procesu.h"
extern "C" bool bws_diag6s5a_obiekt(uint64_t handle, uint32_t* stron, uint64_t* pa, uint32_t pa_max, uint32_t* mapowania);
extern "C" bool bws_diag6s5a_rekord_wycofania(int pid, uint32_t* stron, uint64_t* adres, uint32_t* mapowania);
extern "C" void bws_diag6s5a_uzbroj(int pid, uint64_t pa_mapowania, uint64_t pa_wycofania, uint32_t bledy);
extern "C" void bws_diag6s5a_rozbroj();
extern "C" const Diag6s5aFailStop* bws_diag6s5a_failstop();
extern "C" void bws_diag6s5a_liczniki_wstrzykniec(uint32_t* map, uint32_t* odm);
extern "C" uint32_t bws_diag6s5a_obiekty_wlasciciela(int pid, uint64_t* h, uint32_t* stron, uint32_t maks);
extern "C" uint32_t bws_diag6s5a_rekordy(int* pid, uint64_t* va, uint64_t* pa, uint8_t* wyc, uint32_t maks);
extern "C" uint64_t scheduler_generacja_procesu(int pid);
extern void klog_serial(const char*);

namespace Diag6s5a {
static uint32_t sprawdzen = 0, bledow = 0;
static char linia[320];
static size_t n = 0;
static void s(const char* x) { while (*x && n + 2 < sizeof linia) linia[n++] = *x++; linia[n] = 0; }
static void h(uint64_t v) { s("0x"); for (int i = 15; i >= 0; --i) if (n + 2 < sizeof linia) linia[n++] = "0123456789abcdef"[(v >> (4 * i)) & 15]; linia[n] = 0; }
static void d(uint64_t v) { char t[24]; int k = 0; do { t[k++] = char('0' + v % 10); v /= 10; } while (v); while (k) { char c[2] = {t[--k], 0}; s(c); } }
static void start() { n = 0; linia[0] = 0; s("[6S5A-KVM] "); }
static void wypisz() { wypisz_log(linia); }
static void wypisz_serial() { klog_serial(linia); }   // tylko port szeregowy (wypisz_log), bez blokad - jak w kontekscie timera
static void sd(int64_t v) { if (v < 0) { s("-"); d(uint64_t(-v)); } else { s("+"); d(uint64_t(v)); } }
static void sprawdz(bool ok, const char* nazwa, uint64_t a = 0, uint64_t b = 0) {
    ++sprawdzen; if (!ok) ++bledow;
    start(); s(ok ? "OK " : "BLAD "); s(nazwa); s(" a="); h(a); s(" b="); h(b); wypisz();
}
using Diag6s4::czekaj;
using Diag6s4::spij_ms;
using Diag6s4::stan;
using Diag6s4::licznik;
using Diag6s4::liczniki;
using Diag6s4::mapowania_ramki;
using Diag6s4::zarejestrowana;
static int uruchom(const char* sciezka, const char* arg) { return Diag6s4::uruchom(sciezka, arg); }
static const char* const P_E = "/programy/test.cebula/s5a_e.bur";
static const char* const P_F = "/programy/test.cebula/s5a_f.bur";
static const char* const P_O = "/programy/test.cebula/s5a_o.bur";
static const char* const P_X = "/programy/test.cebula/s5a_x.bur";
static const char* const P_P = "/programy/test.cebula/s5a_p.bur";
static inline uint64_t rdtsc() { uint32_t lo, hi; asm volatile("lfence; rdtsc" : "=a"(lo), "=d"(hi) :: "memory"); return (uint64_t(hi) << 32) | lo; }
static uint64_t cr(int i) {
    uint64_t v = 0;
    if (i == 0) asm volatile("mov %%cr0, %0" : "=r"(v));
    if (i == 3) asm volatile("mov %%cr3, %0" : "=r"(v));
    if (i == 4) asm volatile("mov %%cr4, %0" : "=r"(v));
    return v;
}
static uint64_t rdmsr(uint32_t m) { uint32_t lo, hi; asm volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(m)); return (uint64_t(hi) << 32) | lo; }
static void cpuid(uint32_t l, uint32_t* a, uint32_t* b, uint32_t* c, uint32_t* dd) {
    asm volatile("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*dd) : "a"(l), "c"(0));
}
static void hex_arg(char* arg, char rola, uint64_t hnd) {
    arg[0] = rola; arg[1] = ':';
    for (int i = 15, k = 2; i >= 0; --i) arg[k++] = "0123456789abcdef"[(hnd >> (4 * i)) & 15];
    arg[18] = 0;
}
static uint64_t pa_przestrzeni(void* p) { uint64_t pa = 0; return p && WirtualnyDoFizycznego(p, &pa) ? pa : 0; }

/* ---------------------------------------------------------------- metadane CPU */
static void metadane_cpu() {
    uint32_t a, b, c, dd, max_ext;
    cpuid(0x80000000U, &max_ext, &b, &c, &dd);
    uint32_t maxphy = 0, page1gb = 0, lm = 0, nx = 0;
    if (max_ext >= 0x80000008U) { cpuid(0x80000008U, &a, &b, &c, &dd); maxphy = a & 0xFF; }
    if (max_ext >= 0x80000001U) { cpuid(0x80000001U, &a, &b, &c, &dd); page1gb = dd >> 26 & 1; lm = dd >> 29 & 1; nx = dd >> 20 & 1; }
    cpuid(7, &a, &b, &c, &dd);
    const uint32_t smep = b >> 7 & 1, smap = b >> 20 & 1, la57_cpuid = c >> 16 & 1;
    const uint64_t c0 = cr(0), c3 = cr(3), c4 = cr(4), efer = rdmsr(0xC0000080U);
    start(); s("CPU cpuid_maxphyaddr="); d(maxphy); s(" cpuid_page1gb="); d(page1gb); s(" cpuid_lm="); d(lm); s(" cpuid_nx="); d(nx);
    s(" cpuid_smep="); d(smep); s(" cpuid_smap="); d(smap); s(" cpuid_la57="); d(la57_cpuid);
    s(" cr0="); h(c0); s(" cr3="); h(c3); s(" cr4="); h(c4); s(" efer="); h(efer); wypisz();
    start(); s("CPU tryb ia32e(efer.lma)="); d(efer >> 10 & 1); s(" pae="); d(c4 >> 5 & 1); s(" la57="); d(c4 >> 12 & 1);
    s(" poziomy="); d((c4 >> 12 & 1) ? 5 : 4); s(" nxe="); d(efer >> 11 & 1); s(" wp="); d(c0 >> 16 & 1); s(" smep="); d(c4 >> 20 & 1);
    s(" smap="); d(c4 >> 21 & 1); s(" pcide="); d(c4 >> 17 & 1); s(" pg="); d(c0 >> 31 & 1); s(" baza_pml4="); h(pa_przestrzeni(VmmDiagBazowePml4()));
    wypisz();
}

/* ---------------------------------------------------------------- punkty kontrolne audytu */
/* Okno audytu (wariant v2, bez COM2 - sesja kvm-1: drugi port szeregowy w profilu QEMU, rozruch zatrzymany przez BRB
 * na bledzie konsoli UEFI). Jadro (IF = 0) odczekuje staly czas WIRTUALNY (HPET, QEMU_CLOCK_VIRTUAL - stoi podczas
 * zatrzymania VM); host zatrzymuje VM w oknie, audytuje i wznawia. Dowod zatrzymania w oknie: brak "KONIEC-OKNA" w COM1
 * w chwili zatrzymania, RIP w tej funkcji, IF = 0; pauza_ms ~ OKNO_MS potwierdza zamrozenie zegara goscia. */
static constexpr uint64_t OKNO_MS = 4000;
extern "C" __attribute__((noinline, used)) void diag6s5a_okno_audytu(uint64_t ns) {
    const uint64_t t0 = czas_monotoniczny_ns();
    while (czas_monotoniczny_ns() - t0 < ns) asm volatile("pause");
}
static uint32_t punkty_okna = 0;
static const char* const NAZWY_STANOW[7] = {"PUSTY", "GOTOWY", "ZABLOKOWANY", "ZABLOKOWANY_MYSZ", "ZABLOKOWANY_ZDARZENIE",
                                            "ZABLOKOWANY_KLAWIATURA", "KONCZACY"};
static int r_pid[96]; static uint64_t r_va[96], r_pa[96]; static uint8_t r_wyc[96];
static void punkt(const char* nazwa) {
    const bool lat = DiagOpoznieniaIrq::active();
    if (lat) DiagOpoznieniaIrq::disable();
    uint64_t fl; asm volatile("pushfq; pop %0; cli" : "=r"(fl) :: "memory");
    // Twierdzenia jadra (IF = 0, migawka spojna z pamiecia czytana przez hosta w trakcie oczekiwania)
    for (int p = 0; p < static_cast<int>(PZB_MAKS_PROCESOW); ++p) {
        const proces_t& pr = tablica_procesow[p];
        if (p && pr.stan == PROCES_PUSTY) continue;
        start(); s("PUNKT "); s(nazwa); s(" PROC pid="); d(uint64_t(p)); s(" stan=");
        s(pr.stan >= 0 && pr.stan < 7 ? NAZWY_STANOW[pr.stan] : "?"); s(" gen="); d(scheduler_generacja_procesu(p));
        s(" przestrzen_pa="); h(pa_przestrzeni(pr.przestrzen_adresowa)); s(" pole_cr3="); h(pr.cr3);
        s(" zarejestrowana="); d(zarejestrowana(pr.przestrzen_adresowa)); wypisz_serial();
    }
    const uint32_t nr = bws_diag6s5a_rekordy(r_pid, r_va, r_pa, r_wyc, 96);
    for (uint32_t i = 0; nr != 0xFFFFFFFFU && i < nr; ++i) {
        start(); s("PUNKT "); s(nazwa); s(" SHM pid="); d(uint64_t(r_pid[i])); s(" va="); h(r_va[i]); s(" pa="); h(r_pa[i]);
        s(" wyc="); d(r_wyc[i]); s(" przestrzen_pa="); h(pa_przestrzeni(tablica_procesow[r_pid[i]].przestrzen_adresowa)); wypisz_serial();
    }
    start(); s("PUNKT "); s(nazwa); s(" SHM-REKORDOW="); d(nr == 0xFFFFFFFFU ? 999999 : nr); s(" przestrzenie="); d(VmmDiagLiczbaPrzestrzeni());
    s(" baza_pa="); h(pa_przestrzeni(VmmDiagBazowePml4())); s(" cr3="); h(cr(3)); wypisz_serial();
    start(); s("PUNKT "); s(nazwa); s(" OKNO ms="); d(OKNO_MS); wypisz_serial();
    const uint64_t t0 = czas_monotoniczny_ns();
    diag6s5a_okno_audytu(OKNO_MS * 1000000ULL);
    const uint64_t t1 = czas_monotoniczny_ns();
    ++punkty_okna;
    start(); s("PUNKT "); s(nazwa); s(" KONIEC-OKNA pauza_ms="); d((t1 - t0) / 1000000ULL); wypisz_serial();
    if (fl & (1ULL << 9)) asm volatile("sti" ::: "memory");
    if (lat) { DiagOpoznieniaIrq::last = 0; DiagOpoznieniaIrq::enable(); }
}

/* ---------------------------------------------------------------- generacje i ponowne uzycie slotow */
static uint64_t ostatnia_gen[PZB_MAKS_PROCESOW] = {};
static uint32_t ponowne_uzycia = 0, bledy_generacji = 0;
static void zanotuj(int pid) {
    if (pid <= 0 || pid >= static_cast<int>(PZB_MAKS_PROCESOW)) return;
    const uint64_t g = scheduler_generacja_procesu(pid);
    if (ostatnia_gen[pid]) { ++ponowne_uzycia; if (g <= ostatnia_gen[pid]) ++bledy_generacji; }
    ostatnia_gen[pid] = g;
}
static int uruchom_z(const char* sciezka, const char* arg) { const int p = uruchom(sciezka, arg); zanotuj(p); return p; }

/* ---------------------------------------------------------------- E: jawny cykl */
static void scenariusz_e() {
    uint64_t zw0 = 0, na0 = 0; liczniki(&zw0, &na0);
    const int e = uruchom_z(P_E, "E");
    sprawdz(e > 0, "E-uruchom", uint64_t(e));
    if (e <= 0) return;
    uint64_t hh[4] = {}; uint32_t st[4] = {};
    const bool jest = czekaj([&] { return bws_diag6s5a_obiekty_wlasciciela(e, hh, st, 4) == 1 && bws_diag6s4_rekordy_procesu(e) == 1; }, 10000);
    uint64_t pa[2] = {}; uint32_t stron = 0, mp = 0;
    const bool ob = jest && bws_diag6s5a_obiekt(hh[0], &stron, pa, 2, &mp);
    sprawdz(ob && stron == 2 && mp == 1, "E-create-map-mapowania-1", stron, mp);
    const uint32_t l0 = mapowania_ramki(pa[0]), l1 = mapowania_ramki(pa[1]);
    sprawdz(l0 == 1 && l1 == 1, "E-jeden-lisc-na-ramke", l0, l1);
    const uint64_t w0 = licznik(pa[0], 0), w1 = licznik(pa[1], 0);
    sprawdz(w0 == 0x6534A11CE0000001ULL && w1 == 0x6534B0B000000002ULL, "E-wzorzec-widoczny-przez-HHDM", w0, w1);
    const bool po_unmap = czekaj([&] { return bws_diag6s4_rekordy_procesu(e) == 0; }, 5000);
    uint32_t mp2 = 0; const bool ob2 = bws_diag6s5a_obiekt(hh[0], nullptr, nullptr, 0, &mp2);
    const uint32_t l0u = mapowania_ramki(pa[0]), l1u = mapowania_ramki(pa[1]);
    const bool wolne0 = CzyRamkaWolna(pa[0]), wolne1 = CzyRamkaWolna(pa[1]);
    sprawdz(po_unmap && ob2 && mp2 == 0 && l0u == 0 && l1u == 0, "E-shm_unmap-usuwa-liscie-obiekt-zywy", mp2, uint64_t(l0u) << 32 | l1u);
    sprawdz(!wolne0 && !wolne1, "E-po-unmap-ramki-nadal-zajete-(uchwyt)", wolne0, wolne1);
    const bool po_close = czekaj([&] { return !bws_diag6s5a_obiekt(hh[0], nullptr, nullptr, 0, nullptr); }, 5000);
    const bool zyje = Diag6s4::zywy(e);
    uint64_t zw1 = 0, na1 = 0; liczniki(&zw1, &na1);
    sprawdz(po_close && zyje && zw1 - zw0 == 2, "E-shm_close-zwalnia-2-ramki-przed-wyjsciem", zw1 - zw0, zyje);
    const bool koniec = czekaj([&] { return stan(e) == PROCES_PUSTY; }, 10000);
    uint64_t zw2 = 0, na2 = 0; liczniki(&zw2, &na2);
    sprawdz(koniec && zw2 == zw1 && na2 == na0, "E-zwykle-zakonczenie-bez-dodatkowych-zwolnien-i-naruszen", zw2 - zw1, na2 - na0);
}

/* ---------------------------------------------------------------- A + B zywe (K1), po A (K2) */
static void scenariusz_ab() {
    const int a = uruchom_z(Diag6s4::SCIEZKI[0], "A");
    uint64_t hnd = 0, pa[2] = {}; uint32_t stron = 0;
    const bool a_ok = a > 0 && czekaj([&] { return bws_diag6s4_obiekt_tworcy(a, &hnd, &stron, pa, 2) && bws_diag6s4_rekordy_procesu(a) == 2; }, 10000);
    char arg[24] = {}; hex_arg(arg, 'B', hnd);
    const int b = a_ok ? uruchom_z(Diag6s4::SCIEZKI[1], arg) : -1;
    const bool dost = b > 0 && bws_diag6s4_przyznaj_dostep(hnd, b);
    uint32_t mp = 0;
    const bool b_ok = dost && czekaj([&] { return bws_diag6s4_rekordy_procesu(b) == 1 && bws_diag6s4_stan(hnd, &mp) && mp == 3; }, 10000);
    sprawdz(a_ok && b_ok, "AB-zywe-mapowania-3", mp, uint64_t(a) << 32 | uint32_t(b));
    start(); s("AB pa0="); h(pa[0]); s(" pa1="); h(pa[1]); s(" pid_a="); d(uint64_t(a)); s(" pid_b="); d(uint64_t(b)); wypisz();
    punkt("K1-A-B-zywe");
    if (a > 0) (void)scheduler_zazadaj_zakonczenia(a);
    const bool a_p = a > 0 && czekaj([&] { return stan(a) == PROCES_PUSTY; }, 15000);
    const uint32_t m0 = mapowania_ramki(pa[0]);
    sprawdz(a_p && m0 == 1, "AB-po-wymuszonym-A-lisc-B-zachowany", m0);
    punkt("K2-po-zakonczeniu-A");
    if (b > 0) (void)scheduler_zazadaj_zakonczenia(b);
    const bool b_p = b > 0 && czekaj([&] { return stan(b) == PROCES_PUSTY; }, 15000);
    const bool ob = bws_diag6s4_stan(hnd, nullptr);
    sprawdz(b_p && !ob, "AB-po-B-obiekt-zwolniony", ob);
}

/* ---------------------------------------------------------------- F: fail-stop */
static void scenariusz_f(const char* nazwa, uint32_t bledy, bool terminal) {
    start(); s("FAILSTOP "); s(nazwa); s(" start bledy_wycofania="); d(bledy); wypisz();
    uint64_t zw0 = 0, na0 = 0; liczniki(&zw0, &na0);
    const int f = uruchom_z(P_F, "F");
    uint64_t hh[4] = {}; uint32_t st[4] = {};
    const bool f_ok = f > 0 && czekaj([&] { return bws_diag6s5a_obiekty_wlasciciela(f, hh, st, 4) == 2 && bws_diag6s4_rekordy_procesu(f) == 1; }, 10000);
    uint64_t h_m = 0, h_t = 0;
    for (int i = 0; i < 2; ++i) { if (st[i] == 1) h_m = hh[i]; if (st[i] == 3) h_t = hh[i]; }
    uint64_t pa_m[1] = {}, pa_t[3] = {}; uint32_t sm = 0, stt = 0;
    const bool ob = h_m && h_t && bws_diag6s5a_obiekt(h_m, &sm, pa_m, 1, nullptr) && bws_diag6s5a_obiekt(h_t, &stt, pa_t, 3, nullptr);
    const bool gotowy = ob && czekaj([&] { return licznik(pa_m[0], 0) == 1; }, 5000);
    sprawdz(f_ok && gotowy && sm == 1 && stt == 3, "F-M-i-T-utworzone", uint64_t(f), uint64_t(sm) << 32 | stt);
    if (!gotowy) return;
    char arg[24] = {}; hex_arg(arg, 'O', h_m);
    const int o = uruchom_z(P_O, arg);
    const bool o_dost = o > 0 && bws_diag6s4_przyznaj_dostep(h_m, o);
    uint32_t mpm = 0;
    const bool o_ok = o_dost && czekaj([&] { return bws_diag6s4_stan(h_m, &mpm) && mpm == 2 && licznik(pa_m[0], 4) > 5; }, 10000);
    sprawdz(o_ok, "F-obserwator-O-mapuje-M-i-dziala", mpm, uint64_t(o));
    start(); s("FAILSTOP "); s(nazwa); s(" pid_f="); d(uint64_t(f)); s(" gen_f="); d(scheduler_generacja_procesu(f)); s(" pid_o="); d(uint64_t(o));
    s(" pa_m="); h(pa_m[0]); s(" pa_t0="); h(pa_t[0]); s(" pa_t1="); h(pa_t[1]); s(" pa_t2="); h(pa_t[2]); wypisz();
    uint32_t im0 = 0, io0 = 0; bws_diag6s5a_liczniki_wstrzykniec(&im0, &io0);
    const uint32_t fs0 = bws_diag6s5a_failstop()->liczba;
    bws_diag6s5a_uzbroj(f, pa_t[2], pa_t[1], bledy);
    volatile uint64_t* m = static_cast<volatile uint64_t*>(FizycznyZakresDoWirtualnego(pa_m[0], 4096));
    m[1] = 0x474FULL;   // "GO"
    const bool fs = czekaj([&] { return bws_diag6s5a_failstop()->liczba == fs0 + 1; }, 10000);
    const Diag6s5aFailStop z = *bws_diag6s5a_failstop();
    sprawdz(fs && z.pid == f, "F-fail-stop-wykonany-w-procesie-F", uint64_t(z.pid), z.liczba);
    sprawdz(z.cr3_zgodny && z.zarejestrowana, "F-w-chwili-fail-stop-CR3=przestrzen-F-zarejestrowana", z.cr3, z.przestrzen_pa);
    sprawdz(z.rsp_w_stosie_procesu, "F-RSP-w-stosie-jadra-F-(stos-nie-zniszczony)", z.rsp, z.baza_stosu);
    sprawdz(z.rekord_jest && z.rekord_wycofywane && z.rekord_stron == 2, "F-rekord-wycofania-opublikowany-przed-zakonczeniem", z.rekord_stron, z.rekord_adres);
    sprawdz(z.mapowania_obiektu == 1, "F-referencja-obiektu-T-utrzymana", z.mapowania_obiektu);
    sprawdz(!(z.lisc_strony0 & 1) && (z.lisc_strony1 & 1) && (z.lisc_strony1 & 0x000FFFFFFFFFF000ULL) == pa_t[1],
            "F-lisc-strony0-usuniety-lisc-strony1-trwa", z.lisc_strony0, z.lisc_strony1);
    start(); s("FAILSTOP "); s(nazwa); s(" migawka cr3="); h(z.cr3); s(" rsp="); h(z.rsp); s(" stos=["); h(z.baza_stosu); s(","); h(z.szczyt_stosu);
    s(") stan="); d(uint64_t(z.stan)); s(" gen="); d(z.generacja); s(" rekord_adres="); h(z.rekord_adres); wypisz();
    // Wyrocznia negatywna: zadne wykonanie Ring 3 F po fail-stop (M[0] == 1, M[2] == 0); O dziala (M[4] rosnie); stan F
    // nigdy nie wraca do wykonywalnego.
    bool stan_ok = true;
    const uint64_t c0 = licznik(pa_m[0], 4);
    if (!terminal) {
        const bool pusty = czekaj([&] { const int x = stan(f); if (x != PROCES_KONCZACY && x != PROCES_PUSTY) stan_ok = false; return x == PROCES_PUSTY; }, 15000);
        uint32_t im1 = 0, io1 = 0; bws_diag6s5a_liczniki_wstrzykniec(&im1, &io1);
        sprawdz(pusty, "F1-sprzatanie-odroczone-zakonczone-slot-PUSTY", uint64_t(stan(f)));
        sprawdz(im1 - im0 == 1 && io1 - io0 == bledy, "F1-wstrzykniecia-1-mapowanie-2-wycofania", im1 - im0, io1 - io0);
        const uint32_t l0 = mapowania_ramki(pa_t[0]), l1 = mapowania_ramki(pa_t[1]), l2 = mapowania_ramki(pa_t[2]);
        sprawdz(l0 == 0 && l1 == 0 && l2 == 0, "F1-brak-lisci-T-po-sprzataniu", l1, uint64_t(l0) << 32 | l2);
        const bool t_jest = bws_diag6s5a_obiekt(h_t, nullptr, nullptr, 0, nullptr);
        uint64_t zw1 = 0, na1 = 0; liczniki(&zw1, &na1);
        sprawdz(!t_jest && zw1 - zw0 == 3 && na1 == na0, "F1-T-zwolniony-3-ramki-bez-naruszen", zw1 - zw0, na1 - na0);
        uint32_t rs = 0;
        sprawdz(!bws_diag6s5a_rekord_wycofania(f, &rs, nullptr, nullptr), "F1-rekord-wycofania-usuniety", rs);
    } else {
        uint32_t im1 = 0, io1 = 0, poprz = 0xFFFFFFFFU;
        const bool stabilny = czekaj([&] {
            const int x = stan(f); if (x != PROCES_KONCZACY && x != PROCES_PUSTY) stan_ok = false;
            bws_diag6s5a_liczniki_wstrzykniec(&im1, &io1);
            const bool st_ = io1 == poprz && io1 - io0 >= SprzatanieProcesu::MAKS_PROB; poprz = io1;
            if (!st_) spij_ms(400);
            return st_;
        }, 15000);
        sprawdz(stabilny && stan(f) == PROCES_KONCZACY, "F2-stan-terminalny-KONCZACY-proby-wyczerpane", io1 - io0, uint64_t(stan(f)));
        const uint32_t l1 = mapowania_ramki(pa_t[1]), l0 = mapowania_ramki(pa_t[0]), l2 = mapowania_ramki(pa_t[2]);
        sprawdz(l1 == 1 && l0 == 0 && l2 == 0, "F2-lisc-strony1-zachowany-pozostale-brak", l1, uint64_t(l0) << 32 | l2);
        const bool w0 = CzyRamkaWolna(pa_t[0]), w1 = CzyRamkaWolna(pa_t[1]), w2 = CzyRamkaWolna(pa_t[2]);
        uint32_t mpt = 0; const bool t_jest = bws_diag6s5a_obiekt(h_t, nullptr, nullptr, 0, &mpt);
        sprawdz(!w0 && !w1 && !w2 && t_jest && mpt == 1, "F2-ramki-T-niezwolnione-obiekt-z-referencja", mpt, uint64_t(w0) | uint64_t(w1) << 1 | uint64_t(w2) << 2);
        void* const pf = tablica_procesow[f].przestrzen_adresowa;
        sprawdz(zarejestrowana(pf), "F2-przestrzen-zachowana-zarejestrowana", pa_przestrzeni(pf));
        uint32_t rs = 0; uint64_t ra = 0;
        sprawdz(bws_diag6s5a_rekord_wycofania(f, &rs, &ra, nullptr) && rs == 2, "F2-rekord-wycofania-zachowany", rs, ra);
        uint64_t zw1 = 0, na1 = 0; liczniki(&zw1, &na1);
        sprawdz(zw1 == zw0 && na1 == na0, "F2-brak-zwolnien-i-naruszen", zw1 - zw0, na1 - na0);
    }
    const uint64_t m0a = licznik(pa_m[0], 0), m2a = licznik(pa_m[0], 2);
    spij_ms(1500);
    const uint64_t c1 = licznik(pa_m[0], 4), m0b = licznik(pa_m[0], 0), m2b = licznik(pa_m[0], 2);
    sprawdz(m0a == 1 && m0b == 1 && m2a == 0 && m2b == 0, "F-wyrocznia-negatywna-brak-wykonania-Ring3-F", m0b, m2b);
    sprawdz(c1 > c0 + 50, "F-obserwator-O-wykonuje-sie-(planista-aktywny)", c0, c1);
    sprawdz(stan_ok, "F-stan-nigdy-wykonywalny-po-fail-stop", uint64_t(stan(f)));
    if (terminal) punkt("K4-F2-stan-terminalny");
    bws_diag6s5a_rozbroj();
    if (o > 0) (void)scheduler_zazadaj_zakonczenia(o);
    const bool o_p = o > 0 && czekaj([&] { return stan(o) == PROCES_PUSTY; }, 15000);
    const bool m_jest = bws_diag6s5a_obiekt(h_m, nullptr, nullptr, 0, nullptr);
    sprawdz(o_p && !m_jest, "F-po-O-obiekt-M-zwolniony", m_jest);
    if (!terminal) punkt("K3-po-F1");
}

/* ---------------------------------------------------------------- percentyle */
static void sortuj(uint64_t* t, uint32_t k) {
    for (uint32_t i = 1; i < k; ++i) { const uint64_t v = t[i]; uint32_t j = i; while (j && t[j - 1] > v) { t[j] = t[j - 1]; --j; } t[j] = v; }
}
static void raport(const char* nazwa, uint64_t* t, uint32_t k, uint32_t rozgrzewka) {
    if (!k) { start(); s("PERF "); s(nazwa); s(" n=0"); wypisz(); return; }
    sortuj(t, k);
    start(); s("PERF "); s(nazwa); s(" n="); d(k); s(" rozgrzewka="); d(rozgrzewka); s(" cykle min="); d(t[0]); s(" p50="); d(t[(k - 1) / 2]);
    s(" p95="); d(t[(uint64_t(k) * 95 - 1) / 100]); s(" p99="); d(t[(uint64_t(k) * 99 - 1) / 100]); s(" max="); d(t[k - 1]); wypisz();
}
static uint64_t ta[1000], tb[1000];

/* ---------------------------------------------------------------- przyrost ramek tablic: aktywacja regionu z k klonami */
static void* ramki_kodu[4096];
static uint32_t ile_ramek_kodu = 0;
static void aktywacja_regionu(uint32_t k) {
    void* kl[2] = {};
    uint64_t st[10] = {};
    for (uint32_t i = 0; i < k; ++i) kl[i] = UtworzPrzestrzenAdresowaProcesu();
    VmmDiagStatystykiRamekKodu(st);
    const uint64_t reg0 = st[0];
    uint64_t delta = 0, pa_reg = 0; bool aktywowano = false; uint32_t proby = 0;
    while (ile_ramek_kodu < 4096 && proby < 2200) {
        ++proby;
        VmmDiagStatystykiRamekKodu(st);
        const uint64_t p0 = st[8], z0 = st[9];
        void* r = VmmZaalokujRamkeKodu();
        if (!r) break;
        ramki_kodu[ile_ramek_kodu++] = r;
        VmmDiagStatystykiRamekKodu(st);
        if (st[0] != reg0) { delta = (st[8] - p0) - (st[9] - z0); pa_reg = reinterpret_cast<uint64_t>(r) & ~0x1FFFFFULL; aktywowano = true; break; }
    }
    void* const baza = VmmDiagBazowePml4();
    start(); s("TABLICE aktywacja klony="); d(k); s(" aktywowano="); d(aktywowano); s(" przydzielone_netto="); d(delta);
    s(" alokacji="); d(proby); s(" region_pa="); h(pa_reg);
    s(" baza_tozs="); h(VmmDiagWpisLiscia(baza, pa_reg)); s(" baza_hhdm="); h(VmmDiagWpisLiscia(baza, pa_reg + 0xFFFF800000000000ULL));
    for (uint32_t i = 0; i < k; ++i) { s(" klon"); d(i); s("_tozs="); h(kl[i] ? VmmDiagWpisLiscia(kl[i], pa_reg) : 0); }
    wypisz();
    sprawdz(aktywowano, "TABLICE-aktywacja-regionu-wykonana", delta, k);   // przyrost = pomiar (bez progu)
    for (uint32_t i = 0; i < k; ++i) {
        VmmDiagStatystykiRamekKodu(st); const uint64_t z0 = st[9];
        const int r = kl[i] ? VmmZniszczPrzestrzenProcesuSprawdzona(kl[i]) : -1;
        VmmDiagStatystykiRamekKodu(st);
        start(); s("TABLICE zniszczenie klonu z podzialem tozsamosci wynik="); d(uint64_t(int64_t(r))); s(" zwolnione_tablice="); d(st[9] - z0); wypisz();
    }
}
static void ramki_tablic() {
    uint64_t st[10] = {};
    VmmDiagStatystykiRamekKodu(st);
    const uint64_t netto0 = st[8] - st[9], wolne0 = pmm_pobierz_wolne_ramki();
    start(); s("TABLICE start regiony="); d(st[0]); s(" netto="); d(netto0); wypisz();
    // Klon bez aktywacji: bilans zwolnien przy zniszczeniu (odniesienie)
    for (int i = 0; i < 3; ++i) {
        VmmDiagStatystykiRamekKodu(st); const uint64_t p0 = st[8], z0 = st[9];
        void* kl = UtworzPrzestrzenAdresowaProcesu();
        VmmDiagStatystykiRamekKodu(st); const uint64_t p1 = st[8];
        const int r = kl ? VmmZniszczPrzestrzenProcesuSprawdzona(kl) : -1;
        VmmDiagStatystykiRamekKodu(st);
        start(); s("TABLICE klon-odniesienie przydzielone="); d(p1 - p0); s(" zwolnione="); d(st[9] - z0); s(" wynik="); d(uint64_t(int64_t(r))); wypisz();
    }
    for (uint32_t k = 0; k < 3; ++k) aktywacja_regionu(k);
    for (uint32_t i = 0; i < ile_ramek_kodu; ++i) (void)VmmZwolnijRamkeKodu(ramki_kodu[i]);
    VmmDiagStatystykiRamekKodu(st);
    start(); s("TABLICE koniec regiony="); d(st[0]); s(" netto="); d(st[8] - st[9]); s(" d_netto="); sd(int64_t(st[8] - st[9] - netto0));
    s(" d_wolne="); sd(int64_t(pmm_pobierz_wolne_ramki() - wolne0)); wypisz();
}

/* ---------------------------------------------------------------- wydajnosc */
static void wydajnosc() {
    const uint64_t n0 = czas_monotoniczny_ns(), t0 = rdtsc();
    spij_ms(200);
    const uint64_t n1 = czas_monotoniczny_ns(), t1 = rdtsc();
    start(); s("PERF kalibracja tsc_cykli="); d(t1 - t0); s(" hpet_ns="); d(n1 - n0); wypisz();
    uint64_t st[10] = {};
    // 1. klon + zniszczenie (bez instrumentacji DiagOpoznieniaIrq)
    VmmDiagStatystykiRamekKodu(st); const uint64_t net0 = st[8] - st[9], w0 = pmm_pobierz_wolne_ramki();
    uint32_t bl = 0;
    for (int i = 0; i < 1032; ++i) {
        const uint64_t a = rdtsc(); void* p = UtworzPrzestrzenAdresowaProcesu(); const uint64_t b = rdtsc();
        const int r = p ? VmmZniszczPrzestrzenProcesuSprawdzona(p) : -1; const uint64_t c = rdtsc();
        if (!p || r != 0) ++bl;
        if (i >= 32) { ta[i - 32] = b - a; tb[i - 32] = c - b; }
    }
    VmmDiagStatystykiRamekKodu(st);
    start(); s("PERF klon-cykl bledy="); d(bl); s(" d_tablice_netto="); sd(int64_t(st[8] - st[9] - net0)); s(" d_wolne="); sd(int64_t(pmm_pobierz_wolne_ramki() - w0)); wypisz();
    raport("klon(UtworzPrzestrzenAdresowaProcesu)", ta, 1000, 32);
    raport("zniszczenie(VmmZniszczPrzestrzenProcesuSprawdzona)", tb, 1000, 32);
    // 2. mapowanie / odmapowanie strony jadra (gorna polowa, slot samotestu VMM)
    void* fr = ZaalokujRamke(); bl = 0;
    void* const va = reinterpret_cast<void*>(ZarezerwowaneVA::VMM_SAMOTEST_WYSOKIE);
    for (int i = 0; fr && i < 1032; ++i) {
        const uint64_t a = rdtsc(); const bool ok = VmmMapujNowaStroneJadra(va, fr); const uint64_t b = rdtsc();
        void* r = ok ? VmmOdmapujStroneJadra(va) : nullptr; const uint64_t c = rdtsc();
        if (!ok || r != fr) ++bl;
        if (i >= 32) { ta[i - 32] = b - a; tb[i - 32] = c - b; }
    }
    if (fr) ZwolnijRamke(fr);
    start(); s("PERF mapowanie-jadra bledy="); d(bl); wypisz();
    raport("map(VmmMapujNowaStroneJadra)", ta, 1000, 32);
    raport("unmap(VmmOdmapujStroneJadra)", tb, 1000, 32);
    // 3. pieczetowanie / odpieczetowanie+zwolnienie ramki kodu
    bl = 0;
    for (int i = 0; i < 1032; ++i) {
        void* r = VmmZaalokujRamkeKodu(); if (!r) { ++bl; continue; }
        const uint64_t a = rdtsc(); const bool ok = VmmZapieczetujRamkeKodu(r); const uint64_t b = rdtsc();
        const bool z = VmmZwolnijRamkeKodu(r); const uint64_t c = rdtsc();
        if (!ok || !z) ++bl;
        if (i >= 32) { ta[i - 32] = b - a; tb[i - 32] = c - b; }
    }
    start(); s("PERF pieczetowanie bledy="); d(bl); wypisz();
    raport("seal(VmmZapieczetujRamkeKodu)", ta, 1000, 32);
    raport("unseal+free(VmmZwolnijRamkeKodu)", tb, 1000, 32);
    // 4. uruchomienie procesu (syscall-free sciezka loadera z pliku) i czas do PUSTY (zakonczenie + sprzatanie odroczone)
    uint32_t k = 0; bl = 0;
    const uint64_t koniec = czas_monotoniczny_ns() + 40000000000ULL;
    for (int i = 0; i < 1016 && czas_monotoniczny_ns() < koniec; ++i) {
        const uint64_t a = rdtsc(); const int p = uruchom_z(P_X, "X"); const uint64_t b = rdtsc();
        if (p <= 0) { ++bl; spij_ms(20); continue; }
        if (!czekaj([&] { return stan(p) == PROCES_PUSTY; }, 5000)) { ++bl; continue; }
        const uint64_t c = rdtsc();
        if (i >= 16 && k < 1000) { ta[k] = b - a; tb[k] = c - b; ++k; }
    }
    start(); s("PERF proces bledy="); d(bl); s(" (okno 40 s, oczekiwanie odpytuje co 10 ms - kwantyzacja)"); wypisz();
    raport("uruchomienie(bws_uruchom_program_z_pliku)", ta, k, 16);
    raport("zakonczenie+sprzatanie-do-PUSTY", tb, k, 16);
    // 5. SHM map/unmap w Ring 3 (fikstura P - wyniki na COM1 [6S5A-R3] PERF)
    const int p = uruchom_z(P_P, "P");
    const bool p_ok = p > 0 && czekaj([&] { return stan(p) == PROCES_PUSTY; }, 30000);
    sprawdz(p_ok, "PERF-shm-Ring3-zakonczone", uint64_t(p));
}

static void irq_raport(const char* etykieta) {
    static const char* const NAZWY[DiagOpoznieniaIrq::SITE_COUNT] = {"Timer", "OtherIrq", "Yield", "Vmm", "VmmClone", "VmmCount", "Psf", "Heap", "Pmm"};
    start(); s("IRQ-OFF "); s(etykieta);
    for (uint32_t i = 0; i < DiagOpoznieniaIrq::SITE_COUNT; ++i) {
        s(" "); s(NAZWY[i]); s("_ns="); d(DiagOpoznieniaIrq::longest[i].end - DiagOpoznieniaIrq::longest[i].begin);
    }
    s(" max_przerwa_timera_ns="); d(DiagOpoznieniaIrq::longest_gap.delivered - DiagOpoznieniaIrq::longest_gap.previous);
    s(" pid="); d(DiagOpoznieniaIrq::longest_gap.pid); s(" ring0="); d(DiagOpoznieniaIrq::longest_gap.ring0);
    s(" interwaly="); d(DiagOpoznieniaIrq::intervals); s(" spozn>=12ms="); d(DiagOpoznieniaIrq::late_gaps); wypisz();
}
static void irq_reset() {
    for (auto& x : DiagOpoznieniaIrq::longest) x = {};
    DiagOpoznieniaIrq::longest_gap = {}; DiagOpoznieniaIrq::last = 0; DiagOpoznieniaIrq::intervals = 0;
    DiagOpoznieniaIrq::late_gaps = 0; DiagOpoznieniaIrq::span_count = 0; DiagOpoznieniaIrq::gap_count = 0;
}

static void przebieg() {
    start(); s("START akceptacja natywna 6-S.5a (wariant diagnostyczny)"); wypisz();
    metadane_cpu();
    uint32_t zap = 0;
    const char* const pliki[5] = {P_E, P_F, P_O, P_X, P_P};
    for (const char* p : pliki) zap += (Diag6s4::rozmiar && zapisz_plik_od_nowa(p, Diag6s4::obraz, Diag6s4::rozmiar)) ? 1U : 0U;
    sprawdz(zap == 5, "przygotowanie-plikow-fikstury", zap);
    uint64_t zw0 = 0, na0 = 0; liczniki(&zw0, &na0);
    const uint64_t odm0 = pmm_odmowy_straznika_zwalniania();
    punkt("K0-baza");
    irq_reset(); DiagOpoznieniaIrq::enable();
    scenariusz_e();
    scenariusz_ab();
    scenariusz_f("F1", 2, false);
    scenariusz_f("F2", 0xFFFFFFFFU, true);
    DiagOpoznieniaIrq::disable();
    irq_raport("scenariusze-SHM");
    sprawdz(bledy_generacji == 0 && ponowne_uzycia > 0, "sloty-ponownie-uzyte-generacja-rosnie", ponowne_uzycia, bledy_generacji);
    ramki_tablic();
    punkt("K5-po-aktywacjach-regionow");
    wydajnosc();
    irq_reset(); DiagOpoznieniaIrq::enable();
    for (int i = 0; i < 64; ++i) { void* p = UtworzPrzestrzenAdresowaProcesu(); if (p) (void)VmmZniszczPrzestrzenProcesuSprawdzona(p); }
    const int px = uruchom_z(P_X, "X"); if (px > 0) (void)czekaj([&] { return stan(px) == PROCES_PUSTY; }, 5000);
    spij_ms(2000);
    DiagOpoznieniaIrq::disable();
    irq_raport("instrumentowane-klon-proces-bezczynnosc");
    uint64_t zw9 = 0, na9 = 0; liczniki(&zw9, &na9);
    sprawdz(na9 == na0, "brak-naruszen-(zwolnienie-zmapowanej-ramki)-lacznie", na9 - na0);
    const uint64_t odm9 = pmm_odmowy_straznika_zwalniania();
    sprawdz(odm9 == odm0, "brak-odmow-straznika-PMM", odm9 - odm0);
    punkt("K6-koniec");
    start(); s("PUNKTY okna="); d(punkty_okna); wypisz();
    start(); s("WYNIK "); s(bledow ? "FAIL" : "PASS"); s(" sprawdzen="); d(sprawdzen); s(" bledow="); d(bledow); wypisz();
}
}  // namespace Diag6s5a
#endif
