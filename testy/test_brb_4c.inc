/* ===============================================================================================================
 * Faza 4C - testy jednostkowe (dolaczane do test_brb_4b.cpp): maszyna stanow EBS z rejestratorem wywolan,
 * srodowisko GDT/TSS/IDT (budowa + niezalezny dekoder + mutacje bitowe), ocena stanu procesora i zgodnosc stanu
 * po przejsciu z kontraktem R1B (StanWejscia64::waliduj_stan - kod jadra), tlumaczenie VA przez tablice z dużymi
 * stronami. Oczekiwania liczone niezaleznie (tabele w tescie), nie przez funkcje testowane.
 * ============================================================================================================= */
#include "jadro/arch/stan_wejscia64.h"
#include "jadro/arch/metadane_jadra.h"

namespace t4c {

using namespace brb;

// ---- Maszyna stanow EBS ----
struct MockUslug {
    std::vector<std::string> sek;            // rejestr: M=GetMemoryMap P=przebudowa W=weryfikacja E=EBS
    std::vector<uint64_t> klucze_ebs, klucze_przebudowy;
    uint64_t klucz = 100;
    std::vector<uint64_t> wyniki_ebs;        // kolejne wyniki EBS (brak = sukces, jesli klucz aktualny)
    int blad_mapy_nr = 0, blad_przebudowy_nr = 0, blad_weryfikacji_nr = 0;
    int mapy = 0, przebudowy = 0, weryfikacje = 0, ebs = 0;
};

uint64_t mu_mapa(void* k, uint64_t* rozmiar, uint64_t* klucz, uint64_t* krok, uint32_t* wersja) {
    auto* m = static_cast<MockUslug*>(k);
    m->sek.push_back("M");
    ++m->mapy;
    if (m->mapy == m->blad_mapy_nr) return 0x8000000000000005ULL;   // EFI_BUFFER_TOO_SMALL
    ++m->klucz;                                                     // kazda migawka ma nowy klucz
    *rozmiar = 4800; *klucz = m->klucz; *krok = 48; *wersja = 1;
    return 0;
}
uint64_t mu_ebs(void* k, uint64_t klucz) {
    auto* m = static_cast<MockUslug*>(k);
    m->sek.push_back("E");
    m->klucze_ebs.push_back(klucz);
    const size_t i = size_t(m->ebs++);
    if (i < m->wyniki_ebs.size() && m->wyniki_ebs[i] != 0) return m->wyniki_ebs[i];
    return klucz == m->klucz ? 0 : EBS_STATUS_ZLY_PARAMETR;
}
bool mu_przebuduj(void* k, uint64_t, uint64_t, uint32_t, uint64_t klucz, uint32_t* sz) {
    auto* m = static_cast<MockUslug*>(k);
    m->sek.push_back("P");
    m->klucze_przebudowy.push_back(klucz);
    *sz = 0;
    return ++m->przebudowy != m->blad_przebudowy_nr;
}
bool mu_weryfikuj(void* k, uint32_t* sz) {
    auto* m = static_cast<MockUslug*>(k);
    m->sek.push_back("W");
    *sz = 0;
    return ++m->weryfikacje != m->blad_weryfikacji_nr;
}
std::string sekwencja(const MockUslug& m) { std::string s; for (auto& x : m.sek) s += x; return s; }

void test_maszyna_ebs() {
    std::printf("[4C] A: maszyna stanow ExitBootServices (rejestrator wywolan)\n");
    auto uslugi = [](MockUslug& m) { return UslugiWyjscia{mu_mapa, mu_ebs, mu_przebuduj, mu_weryfikuj, &m}; };
    {   // Sukces przy pierwszej probie.
        MockUslug m;
        const WynikWyjscia w = zakoncz_uslugi_rozruchowe(uslugi(m));
        SPRAWDZ(w.stan == StanWyjscia::UslugiZakonczone && w.blad == BladWyjscia::Brak && w.proby_ebs == 1);
        SPRAWDZ(sekwencja(m) == "MPWE" && m.klucze_ebs == std::vector<uint64_t>{101} && w.klucz == 101);
    }
    {   // Nieaktualny klucz raz (firmware zmienil mape) - nowa mapa, przebudowa WSZYSTKIEGO, EBS z NOWYM kluczem.
        MockUslug m;
        m.wyniki_ebs = {EBS_STATUS_ZLY_PARAMETR};
        const WynikWyjscia w = zakoncz_uslugi_rozruchowe(uslugi(m));
        SPRAWDZ(w.stan == StanWyjscia::UslugiZakonczone && w.proby_ebs == 2 && w.odrzucenia_klucza == 1);
        SPRAWDZ(sekwencja(m) == "MPWEMPWE");
        SPRAWDZ((m.klucze_ebs == std::vector<uint64_t>{101, 102}) && (m.klucze_przebudowy == std::vector<uint64_t>{101, 102}));
        SPRAWDZ(w.klucz == 102);
    }
    {   // Trzy nieaktualne klucze, sukces przy czwartej (ostatniej dozwolonej) probie.
        MockUslug m;
        m.wyniki_ebs = {EBS_STATUS_ZLY_PARAMETR, EBS_STATUS_ZLY_PARAMETR, EBS_STATUS_ZLY_PARAMETR};
        const WynikWyjscia w = zakoncz_uslugi_rozruchowe(uslugi(m));
        SPRAWDZ(w.stan == StanWyjscia::UslugiZakonczone && w.proby_ebs == 4 && w.odrzucenia_klucza == 3);
        SPRAWDZ(sekwencja(m) == "MPWEMPWEMPWEMPWE");
    }
    {   // Wyczerpanie limitu: 4 proby, stan terminalny, brak piatego EBS.
        MockUslug m;
        m.wyniki_ebs = std::vector<uint64_t>(10, EBS_STATUS_ZLY_PARAMETR);
        const WynikWyjscia w = zakoncz_uslugi_rozruchowe(uslugi(m));
        SPRAWDZ(w.stan == StanWyjscia::Terminalny && w.blad == BladWyjscia::LimitProb && w.proby_ebs == 4 && m.ebs == 4);
    }
    {   // Limit scislejszy (2).
        MockUslug m;
        m.wyniki_ebs = std::vector<uint64_t>(10, EBS_STATUS_ZLY_PARAMETR);
        const WynikWyjscia w = zakoncz_uslugi_rozruchowe(uslugi(m), 2);
        SPRAWDZ(w.stan == StanWyjscia::Terminalny && m.ebs == 2);
    }
    {   // GetMemoryMap zawodzi przed pierwszym EBS -> PrzedEbs (dozwolone sprzatanie); po nim -> Terminalny.
        MockUslug m;
        m.blad_mapy_nr = 1;
        WynikWyjscia w = zakoncz_uslugi_rozruchowe(uslugi(m));
        SPRAWDZ(w.stan == StanWyjscia::PrzedEbs && w.blad == BladWyjscia::PobranieMapy && m.ebs == 0 && sekwencja(m) == "M");
        MockUslug m2;
        m2.blad_mapy_nr = 2;
        m2.wyniki_ebs = {EBS_STATUS_ZLY_PARAMETR};
        w = zakoncz_uslugi_rozruchowe(uslugi(m2));
        SPRAWDZ(w.stan == StanWyjscia::Terminalny && w.blad == BladWyjscia::PobranieMapy && sekwencja(m2) == "MPWEM");
    }
    {   // Przebudowa / weryfikacja zawodzi: przed EBS -> PrzedEbs; po pierwszej probie -> Terminalny; brak EBS po bledzie.
        MockUslug m;
        m.blad_przebudowy_nr = 1;
        WynikWyjscia w = zakoncz_uslugi_rozruchowe(uslugi(m));
        SPRAWDZ(w.stan == StanWyjscia::PrzedEbs && w.blad == BladWyjscia::Przebudowa && sekwencja(m) == "MP");
        MockUslug m2;
        m2.blad_weryfikacji_nr = 1;
        w = zakoncz_uslugi_rozruchowe(uslugi(m2));
        SPRAWDZ(w.stan == StanWyjscia::PrzedEbs && w.blad == BladWyjscia::Weryfikacja && sekwencja(m2) == "MPW");
        MockUslug m3;
        m3.blad_przebudowy_nr = 2;
        m3.wyniki_ebs = {EBS_STATUS_ZLY_PARAMETR};
        w = zakoncz_uslugi_rozruchowe(uslugi(m3));
        SPRAWDZ(w.stan == StanWyjscia::Terminalny && w.blad == BladWyjscia::Przebudowa && sekwencja(m3) == "MPWEMP");
    }
    {   // EBS: blad inny niz EFI_INVALID_PARAMETER -> Terminalny bez ponawiania.
        MockUslug m;
        m.wyniki_ebs = {0x8000000000000007ULL};
        const WynikWyjscia w = zakoncz_uslugi_rozruchowe(uslugi(m));
        SPRAWDZ(w.stan == StanWyjscia::Terminalny && w.blad == BladWyjscia::EbsOdrzucone && m.ebs == 1 && w.status == 0x8000000000000007ULL);
    }
    {   // Brak danych.
        MockUslug m;
        UslugiWyjscia u = uslugi(m);
        u.zakoncz_uslugi = nullptr;
        SPRAWDZ(zakoncz_uslugi_rozruchowe(u).blad == BladWyjscia::BrakDanych && m.sek.empty());
        SPRAWDZ(zakoncz_uslugi_rozruchowe(uslugi(m), 0).blad == BladWyjscia::BrakDanych);
        SPRAWDZ(zakoncz_uslugi_rozruchowe(uslugi(m), EBS_MAKS_PROB + 1).blad == BladWyjscia::BrakDanych && m.sek.empty());
    }
}

// ---- Srodowisko GDT/TSS/IDT ----
OczekiwaniaSrodowiska oczekiwania_testowe() {
    OczekiwaniaSrodowiska o{};
    o.deskryptory_pa = 0x3CA40000;
    o.idt_pa = 0x3CA3F000;
    o.kod_pa = 0x3CA52000;
    o.kod_dlugosc = 4096;
    o.ist_szczyty[0] = 0x3CA3B000; o.ist_szczyty[1] = 0x3CA3D000; o.ist_szczyty[2] = 0x3CA3F000;
    for (uint32_t w = 0; w < 32; ++w) o.adresy_wyjatkow[w] = o.kod_pa + 0x200 + 16 * w;
    o.adres_innych = o.kod_pa + 0x400;
    return o;
}

uint64_t le64(const uint8_t* p) { uint64_t v; std::memcpy(&v, p, 8); return v; }

void test_srodowisko() {
    std::printf("[4C] B: GDT/TSS/IDT - budowa, niezalezny dekoder, mutacje\n");
    const OczekiwaniaSrodowiska o = oczekiwania_testowe();
    std::vector<uint8_t> g(4096, 0xEE), idt(4096, 0xEE);
    SPRAWDZ(buduj_deskryptory(g.data(), o) && buduj_idt(idt.data(), o));
    uint32_t wb = 0;
    SPRAWDZ(weryfikuj_srodowisko(g.data(), idt.data(), o, &wb) == BladSrodowiska::Brak);
    // Oczekiwane wartosci policzone recznie (SDM 3.4.5, 7.2.3, 6.14.1).
    SPRAWDZ(le64(&g[0x08]) == 0x00209B0000000000ULL && le64(&g[0x10]) == 0x0000930000000000ULL);
    SPRAWDZ(le64(&g[0x18]) == 0x3C0089A400800067ULL && le64(&g[0x20]) == 0);   // baza 0x3CA40080, limit 0x67, typ 9, P
    SPRAWDZ(le64(&g[0x80 + 36]) == 0x3CA3B000 && le64(&g[0x80 + 44]) == 0x3CA3D000 && le64(&g[0x80 + 52]) == 0x3CA3F000);
    SPRAWDZ(g[0x80 + 102] == 104 && g[0x80 + 103] == 0);
    // Bramka #PF (14): adres kod+0x200+0xE0 = 0x3CA522E0, selektor 0x08, IST 3, typ 0x8E.
    SPRAWDZ(le64(&idt[16 * 14]) == 0x3CA58E03000822E0ULL && le64(&idt[16 * 14 + 8]) == 0);
    SPRAWDZ(le64(&idt[16 * 8]) == ((0x3CA5ULL << 48) | (0x8EULL << 40) | (1ULL << 32) | (0x08ULL << 16) | 0x2280));
    SPRAWDZ(((le64(&idt[16 * 2]) >> 32) & 7) == 2 && ((le64(&idt[16 * 255]) >> 32) & 7) == 3);
    // Kazda pojedyncza zmiana bitu w IDT (32768 mutacji) musi zostac odrzucona.
    uint32_t przepuszczone = 0;
    for (uint32_t bit = 0; bit < 4096 * 8; ++bit) {
        idt[bit / 8] ^= uint8_t(1u << (bit % 8));
        if (weryfikuj_srodowisko(g.data(), idt.data(), o, &wb) == BladSrodowiska::Brak) ++przepuszczone;
        idt[bit / 8] ^= uint8_t(1u << (bit % 8));
    }
    std::printf("  mutacje bitowe IDT: 32768, przepuszczone: %u\n", przepuszczone);
    SPRAWDZ(przepuszczone == 0);
    // Mutacje GDT/TSS istotne semantycznie.
    struct Mut { uint32_t off; uint8_t xr; const char* opis; };
    const Mut muty[] = {
        {0x08 + 6, 0x20, "kod L=0"}, {0x08 + 6, 0x40, "kod D=1"}, {0x08 + 5, 0x60, "kod DPL=3"}, {0x08 + 5, 0x80, "kod P=0"},
        {0x08 + 5, 0x08, "kod niewykonywalny"}, {0x10 + 5, 0x80, "dane P=0"}, {0x10 + 5, 0x02, "dane bez zapisu"},
        {0x10 + 5, 0x08, "dane wykonywalne"}, {0x18 + 5, 0x02, "TSS busy (typ B)"}, {0x18 + 2, 0x01, "TSS baza"},
        {0x18 + 0, 0x01, "TSS limit"}, {0x18 + 5, 0x80, "TSS P=0"}, {0x20 + 4, 0x01, "TSS gorne zarezerwowane"},
        {0x80 + 36, 0x08, "IST1 niewyrownany"}, {0x80 + 44 + 1, 0x10, "IST2 inny"}, {0x80 + 52 + 2, 0x01, "IST3 inny"},
        {0x80 + 60, 0x01, "IST4 niezerowy"}, {0x80 + 102, 0x01, "mapa I/O"}, {0x00, 0x01, "null niezerowy"},
    };
    uint32_t odrzucone = 0;
    for (const Mut& m : muty) {
        std::vector<uint8_t> g2 = g;
        g2[m.off] ^= m.xr;
        const BladSrodowiska b = weryfikuj_srodowisko(g2.data(), idt.data(), o, &wb);
        if (b == BladSrodowiska::Brak) std::printf("  mutacja GDT/TSS '%s' przepuszczona\n", m.opis); else ++odrzucone;
    }
    SPRAWDZ(odrzucone == sizeof(muty) / sizeof(muty[0]));
    OczekiwaniaSrodowiska o2 = o;
    o2.adres_innych = o.kod_pa + 4096;   // poza strona kodu
    std::vector<uint8_t> idt2(4096);
    SPRAWDZ(buduj_idt(idt2.data(), o2) && weryfikuj_srodowisko(g.data(), idt2.data(), o2, &wb) == BladSrodowiska::BramkaAdres && wb == 32);
    SPRAWDZ(weryfikuj_srodowisko(nullptr, idt.data(), o, &wb) == BladSrodowiska::BrakDanych);
    // Tabela wektorow z kodem bledu (SDM 6.15) i IST.
    for (uint32_t w = 0; w < 32; ++w) {
        const bool kod = w == 8 || w == 10 || w == 11 || w == 12 || w == 13 || w == 14 || w == 17 || w == 21 || w == 29 || w == 30;
        SPRAWDZ(wektor_ma_kod_bledu(w) == kod);
    }
    SPRAWDZ(ist_dla_wektora(8) == 1 && ist_dla_wektora(2) == 2 && ist_dla_wektora(14) == 3 && ist_dla_wektora(18) == 3);
}

// ---- Stan procesora ----
StanProcesora stan_ovmf() {
    StanProcesora s{};
    s.cr0 = 0x80010033; s.cr3 = 0x3F801000; s.cr4 = 0x668; s.efer = 0xD00; s.cs = 0x38;
    s.cpuid_1_edx = 1u << 6; s.cpuid_max_rozszerzony = 0x80000008;
    s.cpuid_80000001_edx = (1u << 29) | (1u << 20); s.cpuid_80000008_eax = 39;
    return s;
}

void test_procesor() {
    std::printf("[4C] C: ocena stanu procesora i zgodnosc z kontraktem R1B (kod jadra)\n");
    PlanRejestrow p{};
    SPRAWDZ(ocen_stan_przed_przejsciem(stan_ovmf(), true, &p) == BladProcesora::Brak);
    SPRAWDZ(!p.ustaw_nxe && !p.wyczysc_pcide && !p.przelacz_pge && !p.ustaw_wp && p.bity_fizyczne == 39);
    auto z = [](auto f) { StanProcesora s = stan_ovmf(); f(s); return s; };
    SPRAWDZ(ocen_stan_przed_przejsciem(z([](StanProcesora& s) { s.cr4 |= 1 << 12; }), true, &p) == BladProcesora::La57Aktywne);
    SPRAWDZ(ocen_stan_przed_przejsciem(z([](StanProcesora& s) { s.cr4 |= 1 << 23; }), true, &p) == BladProcesora::CetAktywne);
    SPRAWDZ(ocen_stan_przed_przejsciem(z([](StanProcesora& s) { s.cs = 0x3B; }), true, &p) == BladProcesora::CplNieZero);
    SPRAWDZ(ocen_stan_przed_przejsciem(z([](StanProcesora& s) { s.efer &= ~(1ULL << 10); }), true, &p) == BladProcesora::NieIa32e);
    SPRAWDZ(ocen_stan_przed_przejsciem(z([](StanProcesora& s) { s.cpuid_80000001_edx &= ~(1u << 20); }), true, &p) == BladProcesora::NxNiezgodne);
    SPRAWDZ(ocen_stan_przed_przejsciem(z([](StanProcesora& s) { s.cpuid_80000001_edx &= ~(1u << 29); }), true, &p) == BladProcesora::BrakLongMode);
    SPRAWDZ(ocen_stan_przed_przejsciem(z([](StanProcesora& s) { s.cpuid_80000008_eax = 33; }), true, &p) == BladProcesora::SzerokoscFizyczna);
    // Stan wymagajacy zmian: PCIDE, PGE, WP=0, NXE=0 -> plan, po przejsciu zgodny z kontraktem R1B (waliduj_stan jadra).
    StanProcesora s = z([](StanProcesora& x) { x.cr4 |= (1 << 17) | (1 << 7); x.cr0 &= ~(1ULL << 16); x.efer &= ~(1ULL << 11); x.cr3 |= 0x5; });
    SPRAWDZ(ocen_stan_przed_przejsciem(s, true, &p) == BladProcesora::Brak && p.ustaw_nxe && p.wyczysc_pcide && p.przelacz_pge && p.ustaw_wp);
    const StanProcesora po = stan_po_przejsciu(s, p, 0x3CA57000);
    StanWejscia64::Stan k{};
    k.magic = MetadaneJadra::MAGIC_WEJSCIA_NATYWNEGO; k.kontrakt = 0x3CA41000; k.rsp_wejscia = 0x3CA57000; k.rflags_wejscia = 0x2;
    k.cr0 = po.cr0; k.cr3 = po.cr3; k.cr4 = po.cr4; k.efer = po.efer; k.cs = po.cs;
    k.cpuid_max_rozszerzony = po.cpuid_max_rozszerzony; k.cpuid_1_edx = po.cpuid_1_edx;
    k.cpuid_80000001_edx = po.cpuid_80000001_edx; k.cpuid_80000008_eax = po.cpuid_80000008_eax;
    SPRAWDZ(StanWejscia64::waliduj_stan(k, MetadaneJadra::MAGIC_WEJSCIA_NATYWNEGO) == StanWejscia64::Blad::OK);
    // Bez planu (stan surowy) jadro odrzuciloby wejscie - kontrola negatywna.
    StanWejscia64::Stan k2 = k;
    k2.cr4 = s.cr4; k2.cr0 = s.cr0; k2.efer = s.efer;
    SPRAWDZ(StanWejscia64::waliduj_stan(k2, MetadaneJadra::MAGIC_WEJSCIA_NATYWNEGO) != StanWejscia64::Blad::OK);
}

// ---- Tlumaczenie VA (tablice z duzymi stronami, jak firmware) ----
struct PamiecTablic { std::map<uint64_t, std::vector<uint64_t>> ramki; };
const uint64_t* pt_tablica(void* k, uint64_t pa) {
    auto* p = static_cast<PamiecTablic*>(k);
    auto it = p->ramki.find(pa);
    return it == p->ramki.end() ? nullptr : it->second.data();
}

void test_tlumaczenie() {
    std::printf("[4C] D: tlumaczenie VA (4 KiB / 2 MiB / 1 GiB, NX, U, niekanoniczny, brak ramki)\n");
    PamiecTablic m;
    for (uint64_t a : {0x1000ULL, 0x2000ULL, 0x3000ULL, 0x4000ULL}) m.ramki[a] = std::vector<uint64_t>(512, 0);
    // PML4[0] -> PDPT 0x2000. PDPT[0] -> PD 0x3000; PDPT[1] = 1 GiB (0x40000000, RW, X). PD[0] -> PT 0x4000;
    // PD[1] = 2 MiB (0x200000, R, NX). PT[5] = 4 KiB 0x123000 RW U.
    m.ramki[0x1000][0] = 0x2000 | 3;
    m.ramki[0x2000][0] = 0x3000 | 3;
    m.ramki[0x2000][1] = 0x40000000 | 0x83;
    m.ramki[0x3000][0] = 0x4000 | 7;
    m.ramki[0x3000][1] = 0x200000 | 0x81 | (1ULL << 63);
    m.ramki[0x4000][5] = 0x123000 | 7;
    const DostepTablic d{pt_tablica, &m};
    WynikTlumaczenia w = tlumacz_va(d, 0x1000, 0x5ABC, true, 39);
    SPRAWDZ(w.obecna && w.pa == 0x123ABC && w.zapis && w.wykonanie && !w.uzytkownik && w.rozmiar_strony == 4096);   // U na PML4E=0
    w = tlumacz_va(d, 0x1000, 0x212345, true, 39);
    SPRAWDZ(w.obecna && w.pa == 0x212345 && !w.zapis && !w.wykonanie && w.rozmiar_strony == 0x200000);
    w = tlumacz_va(d, 0x1000, 0x212345, false, 39);
    SPRAWDZ(w.obecna && w.wykonanie);   // EFER.NXE=0: bit 63 nie dziala jako NX
    w = tlumacz_va(d, 0x1000, 0x4ABCDEF0, true, 39);
    SPRAWDZ(w.obecna && w.pa == 0x4ABCDEF0 && w.zapis && w.wykonanie && w.rozmiar_strony == 0x40000000);
    SPRAWDZ(!tlumacz_va(d, 0x1000, 0x8000000000000000ULL, true, 39).obecna);   // niekanoniczny
    SPRAWDZ(!tlumacz_va(d, 0x1000, 0x7000, true, 39).obecna);                  // PTE nieobecny
    SPRAWDZ(!tlumacz_va(d, 0x9000, 0x5000, true, 39).obecna);                  // ramka korzenia niedostepna
    m.ramki[0x1000][1] = 0x80000000 | 0x83;                                     // PS w PML4E
    SPRAWDZ(!tlumacz_va(d, 0x1000, 0x8000000000ULL, true, 39).obecna);
}

void test_4c_jednostkowe() {
    test_maszyna_ebs();
    test_srodowisko();
    test_procesor();
    test_tlumaczenie();
}

}  // namespace t4c
