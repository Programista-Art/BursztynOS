#include "srodowisko_przejscia.h"

namespace brb {

namespace {

void z64(uint8_t* p, uint64_t v) { for (int i = 0; i < 8; ++i) p[i] = uint8_t(v >> (8 * i)); }
void z16(uint8_t* p, uint16_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); }
uint64_t r64(const uint8_t* p) { uint64_t v = 0; for (int i = 7; i >= 0; --i) v = (v << 8) | p[i]; return v; }
uint16_t r16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }

constexpr uint64_t DESKRYPTOR_KOD = 0x00209B0000000000ULL;    // P, DPL0, S, typ 1011 (wykon./odczyt/accessed), L=1
constexpr uint64_t DESKRYPTOR_DANE = 0x0000930000000000ULL;   // P, DPL0, S, typ 0011 (odczyt/zapis/accessed)
constexpr uint8_t TYP_TSS_DOSTEPNY = 0x9;
constexpr uint8_t ATRYBUT_BRAMKI = 0x8E;                       // P, DPL0, typ 0xE (bramka przerwania 64-bit)

bool w_kodzie(const OczekiwaniaSrodowiska& o, uint64_t a) {
    return a >= o.kod_pa && a - o.kod_pa < o.kod_dlugosc;
}

}  // namespace

uint32_t ist_dla_wektora(uint32_t wektor) {
    if (wektor == 8) return IST_DF;
    if (wektor == 2) return IST_NMI;
    return IST_INNE;
}

bool wektor_ma_kod_bledu(uint32_t w) {
    return w == 8 || (w >= 10 && w <= 14) || w == 17 || w == 21 || w == 29 || w == 30;
}

bool buduj_deskryptory(uint8_t* s, const OczekiwaniaSrodowiska& o) {
    if (!s) return false;
    for (uint32_t i = 0; i < 4096; ++i) s[i] = 0;
    z64(s + 0x08, DESKRYPTOR_KOD);
    z64(s + 0x10, DESKRYPTOR_DANE);
    const uint64_t baza = o.deskryptory_pa + TSS_PRZESUNIECIE;
    const uint64_t limit = TSS_ROZMIAR - 1;
    const uint64_t niski = (limit & 0xFFFF) | ((baza & 0xFFFFFF) << 16) | (uint64_t(TYP_TSS_DOSTEPNY) << 40) |
                           (1ULL << 47) | (((limit >> 16) & 0xF) << 48) | (((baza >> 24) & 0xFF) << 56);
    z64(s + 0x18, niski);
    z64(s + 0x20, baza >> 32);
    uint8_t* t = s + TSS_PRZESUNIECIE;
    z64(t + 4, o.ist_szczyty[IST_INNE - 1]);          // RSP0 (zmiana poziomu nie wystepuje; wartosc bezpieczna)
    for (uint32_t i = 0; i < 3; ++i) z64(t + 36 + 8 * i, o.ist_szczyty[i]);
    z16(t + 102, uint16_t(TSS_ROZMIAR));               // brak mapy I/O
    return true;
}

bool buduj_idt(uint8_t* s, const OczekiwaniaSrodowiska& o) {
    if (!s) return false;
    for (uint32_t w = 0; w < 256; ++w) {
        const uint64_t a = w < 32 ? o.adresy_wyjatkow[w] : o.adres_innych;
        const uint64_t niski = (a & 0xFFFF) | (uint64_t(SEL_KOD) << 16) | (uint64_t(ist_dla_wektora(w)) << 32) |
                               (uint64_t(ATRYBUT_BRAMKI) << 40) | (((a >> 16) & 0xFFFF) << 48);
        z64(s + 16 * w, niski);
        z64(s + 16 * w + 8, a >> 32);
    }
    return true;
}

BladSrodowiska weryfikuj_srodowisko(const uint8_t* g, const uint8_t* idt, const OczekiwaniaSrodowiska& o, uint32_t* wb) {
    if (wb) *wb = 0;
    if (!g || !idt || o.kod_dlugosc == 0) return BladSrodowiska::BrakDanych;
    if (r64(g) != 0) return BladSrodowiska::GdtNull;
    // Kod: P=1, S=1, wykonywalny, L=1, D=0, DPL=0.
    const uint64_t k = r64(g + 0x08);
    if (!((k >> 47) & 1) || !((k >> 44) & 1) || !((k >> 43) & 1) || !((k >> 53) & 1) || ((k >> 54) & 1) || ((k >> 45) & 3))
        return BladSrodowiska::GdtKod;
    const uint64_t d = r64(g + 0x10);
    if (!((d >> 47) & 1) || !((d >> 44) & 1) || ((d >> 43) & 1) || !((d >> 41) & 1) || ((d >> 45) & 3))
        return BladSrodowiska::GdtDane;
    // TSS: typ 9 (dostepny - przed ltr), S=0, P=1, baza = strona + 0x80, limit = 103.
    const uint64_t tn = r64(g + 0x18), tw = r64(g + 0x20);
    const uint64_t baza = (tn >> 16 & 0xFFFFFF) | ((tn >> 56 & 0xFF) << 24) | ((tw & 0xFFFFFFFF) << 32);
    const uint64_t limit = (tn & 0xFFFF) | ((tn >> 48 & 0xF) << 16);
    if (((tn >> 40) & 0xF) != TYP_TSS_DOSTEPNY || ((tn >> 44) & 1) || !((tn >> 47) & 1) ||
        baza != o.deskryptory_pa + TSS_PRZESUNIECIE || limit != TSS_ROZMIAR - 1 || (tw >> 32) != 0)
        return BladSrodowiska::GdtTss;
    const uint8_t* t = g + TSS_PRZESUNIECIE;
    for (uint32_t i = 0; i < 3; ++i) {
        const uint64_t ist = r64(t + 36 + 8 * i);
        if (ist != o.ist_szczyty[i]) return BladSrodowiska::Tss;
        if (ist & 0xF) return BladSrodowiska::IstNiewyrownany;
    }
    for (uint32_t i = 3; i < 7; ++i) if (r64(t + 36 + 8 * i) != 0) return BladSrodowiska::Tss;
    if (r16(t + 102) != TSS_ROZMIAR) return BladSrodowiska::Tss;
    // IDT: 256 bramek.
    for (uint32_t w = 0; w < 256; ++w) {
        if (wb) *wb = w;
        const uint64_t n = r64(idt + 16 * w), h = r64(idt + 16 * w + 8);
        if (!((n >> 47) & 1)) return BladSrodowiska::BramkaNieobecna;
        if (((n >> 40) & 0x1F) != 0x0E || ((n >> 45) & 3) != 0) return BladSrodowiska::BramkaTyp;
        if (((n >> 16) & 0xFFFF) != SEL_KOD) return BladSrodowiska::BramkaSelektor;
        const uint64_t a = (n & 0xFFFF) | ((n >> 48 & 0xFFFF) << 16) | ((h & 0xFFFFFFFF) << 32);
        const uint64_t ocz = w < 32 ? o.adresy_wyjatkow[w] : o.adres_innych;
        if (a != ocz || !w_kodzie(o, a) || (h >> 32) != 0) return BladSrodowiska::BramkaAdres;
        if (((n >> 32) & 7) != ist_dla_wektora(w) || ((n >> 35) & 0x1F) != 0) return BladSrodowiska::BramkaIst;
    }
    if (wb) *wb = 0;
    return BladSrodowiska::Brak;
}

const char* opis_bledu_srodowiska(BladSrodowiska b) {
    switch (b) {
        case BladSrodowiska::Brak: return "brak bledu";
        case BladSrodowiska::BrakDanych: return "brak danych srodowiska";
        case BladSrodowiska::GdtNull: return "GDT: deskryptor zerowy niezerowy";
        case BladSrodowiska::GdtKod: return "GDT: niepoprawny deskryptor kodu 64-bit";
        case BladSrodowiska::GdtDane: return "GDT: niepoprawny deskryptor danych";
        case BladSrodowiska::GdtTss: return "GDT: niepoprawny deskryptor TSS";
        case BladSrodowiska::Tss: return "TSS: niepoprawne pola IST/RSP/mapa I/O";
        case BladSrodowiska::IstNiewyrownany: return "TSS: szczyt stosu IST niewyrownany do 16";
        case BladSrodowiska::BramkaNieobecna: return "IDT: bramka nieobecna";
        case BladSrodowiska::BramkaTyp: return "IDT: typ/DPL bramki";
        case BladSrodowiska::BramkaSelektor: return "IDT: selektor bramki";
        case BladSrodowiska::BramkaAdres: return "IDT: adres procedury poza strona kod-przejscia";
        case BladSrodowiska::BramkaIst: return "IDT: indeks IST bramki";
    }
    return "?";
}

// ---- Stan procesora ----
namespace {
constexpr uint64_t CR0_PE = 1ULL << 0, CR0_WP = 1ULL << 16, CR0_PG = 1ULL << 31;
constexpr uint64_t CR4_PAE = 1ULL << 5, CR4_PGE = 1ULL << 7, CR4_LA57 = 1ULL << 12, CR4_PCIDE = 1ULL << 17;
constexpr uint64_t CR4_CET = 1ULL << 23;
constexpr uint64_t EFER_LME = 1ULL << 8, EFER_LMA = 1ULL << 10, EFER_NXE = 1ULL << 11;
}  // namespace

BladProcesora ocen_stan_przed_przejsciem(const StanProcesora& s, bool tablice_z_nx, PlanRejestrow* plan) {
    PlanRejestrow p{};
    if ((s.cr0 & (CR0_PE | CR0_PG)) != (CR0_PE | CR0_PG) || !(s.cr4 & CR4_PAE) ||
        (s.efer & (EFER_LME | EFER_LMA)) != (EFER_LME | EFER_LMA))
        return BladProcesora::NieIa32e;
    if (s.cs & 3) return BladProcesora::CplNieZero;
    if (s.cpuid_max_rozszerzony < 0x80000001U || !((s.cpuid_80000001_edx >> 29) & 1)) return BladProcesora::BrakLongMode;
    if (!((s.cpuid_1_edx >> 6) & 1)) return BladProcesora::BrakPae;
    if (s.cr4 & CR4_LA57) return BladProcesora::La57Aktywne;
    if (s.cr4 & CR4_CET) return BladProcesora::CetAktywne;
    const bool nx = s.cpuid_max_rozszerzony >= 0x80000001U && ((s.cpuid_80000001_edx >> 20) & 1);
    if (tablice_z_nx != nx) return BladProcesora::NxNiezgodne;   // kontrakt R1B: NXE == obsluga NX
    unsigned bity = 36;
    if (s.cpuid_max_rozszerzony >= 0x80000008U && (s.cpuid_80000008_eax & 0xFF)) bity = s.cpuid_80000008_eax & 0xFF;
    if (bity < 36 || bity > 52) return BladProcesora::SzerokoscFizyczna;
    p.ustaw_nxe = nx && !(s.efer & EFER_NXE);
    p.wyczysc_pcide = (s.cr4 & CR4_PCIDE) != 0;
    p.przelacz_pge = (s.cr4 & CR4_PGE) != 0;
    p.ustaw_wp = !(s.cr0 & CR0_WP);
    p.bity_fizyczne = bity;
    if (plan) *plan = p;
    return BladProcesora::Brak;
}

StanProcesora stan_po_przejsciu(const StanProcesora& przed, const PlanRejestrow& p, uint64_t cr3_nowy) {
    StanProcesora s = przed;
    s.cr3 = cr3_nowy;
    if (p.wyczysc_pcide) s.cr4 &= ~CR4_PCIDE;
    if (p.ustaw_nxe) s.efer |= EFER_NXE;
    if (p.ustaw_wp) s.cr0 |= CR0_WP;
    s.cs = SEL_KOD;
    return s;
}

const char* opis_bledu_procesora(BladProcesora b) {
    switch (b) {
        case BladProcesora::Brak: return "brak bledu";
        case BladProcesora::NieIa32e: return "procesor nie jest w trybie IA-32e";
        case BladProcesora::CplNieZero: return "CPL != 0";
        case BladProcesora::BrakLongMode: return "CPUID nie zglasza Long Mode";
        case BladProcesora::BrakPae: return "CPUID nie zglasza PAE";
        case BladProcesora::La57Aktywne: return "aktywne stronicowanie 5-poziomowe (CR4.LA57) - przejscie nieobslugiwane";
        case BladProcesora::CetAktywne: return "aktywne CR4.CET - przejscie nieobslugiwane";
        case BladProcesora::NxNiezgodne: return "obsluga NX niezgodna z tablicami przejscia";
        case BladProcesora::SzerokoscFizyczna: return "nieobslugiwana szerokosc adresu fizycznego";
    }
    return "?";
}

WynikTlumaczenia tlumacz_va(const DostepTablic& d, uint64_t cr3, uint64_t va, bool nxe, unsigned bity) {
    WynikTlumaczenia w{};
    if (!d.tablica || bity < 36 || bity > 52) return w;
    const uint64_t gorne = va >> 47;
    if (gorne != 0 && gorne != 0x1FFFF) return w;                         // VA niekanoniczny
    const uint64_t maska_adresu = ((1ULL << bity) - 1) & ~0xFFFULL;
    uint64_t t = cr3 & maska_adresu;
    bool zapis = true, wyk = true, uzyt = true;
    for (int poziom = 4; poziom >= 1; --poziom) {
        const uint64_t* tab = d.tablica(d.kontekst, t);
        if (!tab) return w;
        const uint64_t e = tab[(va >> (12 + 9 * (poziom - 1))) & 511];
        if (!(e & 1)) return w;
        zapis = zapis && (e & 2);
        uzyt = uzyt && (e & 4);
        if (nxe && (e >> 63)) wyk = false;
        const bool duza = poziom > 1 && poziom < 4 && (e & 0x80);
        if (poziom == 4 && (e & 0x80)) return w;                         // PS w PML4E zarezerwowany
        if (poziom == 1 || duza) {
            const uint64_t rozmiar = 1ULL << (12 + 9 * (poziom - 1));
            w.obecna = true;
            w.zapis = zapis;
            w.wykonanie = wyk;
            w.uzytkownik = uzyt;
            w.rozmiar_strony = rozmiar;
            w.pa = (e & maska_adresu & ~(rozmiar - 1)) | (va & (rozmiar - 1));
            return w;
        }
        t = e & maska_adresu;
    }
    return w;
}

}  // namespace brb
