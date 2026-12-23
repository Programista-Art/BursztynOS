/* ===============================================================================================================
 * Faza 4C - e2e na symulowanym UEFI (dolaczane w przestrzeni e2e, po test_e2e 4B): produkcyjne R2 + 4B + 4C,
 * rejestrator KAZDEGO wywolania uslug rozruchowych, ExitBootServices z prawdziwa kontrola klucza mapy, operacje
 * procesora zastapione rejestratorem (setjmp/longjmp zamiast skoku do jadra / zatrzymania). Po "skoku": kontrakt
 * przyjety kodem jadra (PrzyjmijKontraktNatywny + InicjalizujPMMZKontraktem - produkcyjny pmm.cpp), stan po
 * przejsciu zgodny z kontraktem R1B (StanWejscia64::waliduj_stan), GDT/TSS/IDT zdekodowane niezaleznie.
 * ============================================================================================================= */
// <csetjmp> dolaczony w test_brb_4b.cpp (poziom pliku).

struct ProcesorTestowy {
    StanProcesora stan = t4c::stan_ovmf();
    bool przekazano = false, zatrzymano = false;
    ParametryPrzejscia p{};
    uint64_t wejscie_bloku = 0;
    size_t start = 0;            // indeks rejestratora w chwili wejscia do 4C (odczyt stanu CPU)
    int mapy_przed = 0;          // liczba GetMemoryMap przed oknem 4C
    bool w_4c = false;
    bool fw_nx = false;          // tablice firmware z NX na calej pamieci (scenariusz negatywny)
    std::jmp_buf powrot;
};

// Tablice stron "firmware" w symulowanej pamieci BootServicesData: tozsamosc 0..1 GiB stronami 2 MiB (RW, X),
// jak OVMF w czasie uslug rozruchowych. Zwraca CR3. Ramki przywracane do wzorca przez zwolnij_tablice_firmware.
constexpr uint64_t TABLICE_FW = BS_PA + 0x100000;
uint64_t tablice_firmware(bool nx) {
    uint64_t* pml4 = reinterpret_cast<uint64_t*>(wsk(TABLICE_FW, 4096));
    uint64_t* pdpt = reinterpret_cast<uint64_t*>(wsk(TABLICE_FW + 0x1000, 4096));
    uint64_t* pd = reinterpret_cast<uint64_t*>(wsk(TABLICE_FW + 0x2000, 4096));
    std::memset(pml4, 0, 4096); std::memset(pdpt, 0, 4096); std::memset(pd, 0, 4096);
    pml4[0] = (TABLICE_FW + 0x1000) | 3;
    pdpt[0] = (TABLICE_FW + 0x2000) | 3;
    for (uint64_t i = 0; i < 512; ++i) pd[i] = (i << 21) | 0x83 | (nx ? (1ULL << 63) : 0);
    return TABLICE_FW;
}
void zwolnij_tablice_firmware() { std::memset(wsk(TABLICE_FW, 0x3000), WZOR, 0x3000); }
ProcesorTestowy* PT = nullptr;

StanProcesora pt_stan(void*) {
    PT->start = F->wywolania.size();
    PT->mapy_przed = F->mapy;
    PT->w_4c = true;
    return PT->stan;
}
bool pt_kopiuj(void*, uint8_t* cel, uint64_t pa, uint64_t poj, OczekiwaniaSrodowiska* o, uint64_t* wej) {
    if (!cel || !o || !wej || poj < 4096) return false;
    std::memset(cel, 0xCC, poj);
    std::memset(cel, 0x90, 0x600);
    for (uint32_t w = 0; w < 32; ++w) o->adresy_wyjatkow[w] = pa + 0x200 + 16 * w;
    o->adres_innych = pa + 0x400;
    o->kod_pa = pa;
    o->kod_dlugosc = poj;
    *wej = pa;
    return true;
}
[[noreturn]] void pt_wykonaj(void*, uint64_t wej, const ParametryPrzejscia* p) {
    PT->przekazano = true;
    PT->p = *p;
    PT->wejscie_bloku = wej;
    std::longjmp(PT->powrot, 1);
}
[[noreturn]] void pt_zatrzymaj(void*) {
    PT->zatrzymano = true;
    std::longjmp(PT->powrot, 2);
}
// Numer GetMemoryMap liczony od wejscia do 4C (1 = pierwsza mapa okna EBS); 0 = przed 4C.
int nr_okna(int nr) { return PT && PT->w_4c ? nr - PT->mapy_przed : 0; }

struct Wynik4c {
    Wynik w;
    uint64_t wejscie64 = 0;
    int skok = 0;    // 0 = powrot z R2 (wycofanie), 1 = przekazanie, 2 = zatrzymanie terminalne
};

Wynik4c g_w4c;
Uart g_uart4c;
LogSzeregowy g_log4c;
KontekstF4b g_k4b4c{};
OperacjePrzejscia g_op4c{};

Wynik4c uruchom_4c(Firmware& fw, ProcesorTestowy& pt, const OpisModulu* moduly = nullptr, uint32_t n = 0) {
    g_w4c = Wynik4c{};
    Jadro j(g_jadro);
    SPRAWDZ(j.ok);
    const UINTN strony = (j.d.size() + 4095) / 4096;
    void* buf = std::aligned_alloc(4096, strony * 4096);
    std::memset(buf, 0, strony * 4096);
    std::memcpy(buf, j.d.data(), j.d.size());
    const BuforJadra bufor{reinterpret_cast<uintptr_t>(buf), strony, j.d.size()};
    g_uart4c = Uart{};
    g_log4c = LogSzeregowy{};
    g_log4c.inicjalizuj(PortyWeWy{Uart::czytaj, Uart::zapisz, &g_uart4c});
    g_k4b4c = KontekstF4b{fw.st, fw.obraz.DeviceHandle, moduly, n, &g_w4c.w.r4};
    g_op4c = OperacjePrzejscia{pt_stan, pt_kopiuj, pt_wykonaj, pt_zatrzymaj, nullptr};
    g_k4b4c.obraz = &fw.obraz;
    g_k4b4c.przejscie = &g_op4c;
    PT = &pt;
    pt.stan.cr3 = tablice_firmware(pt.fw_nx);
    g_w4c.wejscie64 = j.meta.wejscie64;
    const CechyProcesora cpu{39, true, true, false};
    const int sk = setjmp(pt.powrot);
    if (sk == 0)
        g_w4c.w.s = faza_r2_zaladuj_natywnie(&fw.bs, &fw.obraz, bufor, j.plan, j.meta, cpu, DOSTEP, g_log4c, &g_w4c.w.r2,
                                             faza_4b_kontynuacja, &g_k4b4c);
    g_w4c.skok = sk;
    g_w4c.w.log = g_uart4c.tekst;
    std::free(buf);
    PT = nullptr;
    return g_w4c;
}

// Okno: od wejscia do 4C wylacznie GetMemoryMap/ExitBootServices, zaczynajac od GetMemoryMap; po udanym EBS nic.
struct AnalizaOkna { bool tylko_dozwolone; int gmm, ebs; bool zaczyna_od_gmm; std::string obce; };
AnalizaOkna analizuj_okno(const Firmware& fw, const ProcesorTestowy& pt) {
    AnalizaOkna a{true, 0, 0, false, ""};
    for (size_t i = pt.start; i < fw.wywolania.size(); ++i) {
        const std::string& n = fw.wywolania[i];
        if (i == pt.start) a.zaczyna_od_gmm = n == "GetMemoryMap";
        if (n == "GetMemoryMap") ++a.gmm;
        else if (n == "ExitBootServices") ++a.ebs;
        else { a.tylko_dozwolone = false; a.obce += n + " "; }
    }
    return a;
}

bool zawiera(const std::string& t, const char* x) { return t.find(x) != std::string::npos; }

void kontrole_po_skoku(const Firmware& fw, const ProcesorTestowy& pt, const Wynik4c& wy) {
    const RaportF4b& r = wy.w.r4;
    const ParametryPrzejscia& p = pt.p;
    SPRAWDZ(p.magic == MetadaneJadra::MAGIC_WEJSCIA_NATYWNEGO);
    SPRAWDZ(p.kontrakt == r.kontrakt_pa && (p.kontrakt & 7) == 0 && p.kontrakt < 0x100000000ULL);
    SPRAWDZ(p.cr3 == r.cr3 && (p.cr3 & 0xFFF) == 0);
    SPRAWDZ(p.wejscie == wy.wejscie64 && p.wejscie == r.f4c.wejscie_va);   // z metadanych BRBJADRO, nie e_entry
    SPRAWDZ(p.rsp == wy.w.r2.stos_pa + R2_STRONY_STOSU * 4096 && (p.rsp & 15) == 0);
    SPRAWDZ(pt.wejscie_bloku == wy.w.r2.kod_pa && p.flagi == 0 && p.test == 0);
    uint16_t lim = 0;
    uint64_t baza = 0;
    std::memcpy(&lim, p.gdtr, 2); std::memcpy(&baza, p.gdtr + 2, 8);
    SPRAWDZ(lim == GDT_LIMIT && baza == r.deskryptory_pa);
    std::memcpy(&lim, p.idtr, 2); std::memcpy(&baza, p.idtr + 2, 8);
    SPRAWDZ(lim == IDT_LIMIT && baza == r.idt_pa);
    // Stan po przejsciu zgodny z kontraktem R1B (kod jadra).
    const StanProcesora po = stan_po_przejsciu(pt.stan, r.f4c.plan, p.cr3);
    StanWejscia64::Stan k{};
    k.magic = p.magic; k.kontrakt = p.kontrakt; k.rsp_wejscia = p.rsp; k.rflags_wejscia = 0x2;
    k.cr0 = po.cr0; k.cr3 = po.cr3; k.cr4 = po.cr4; k.efer = po.efer; k.cs = po.cs;
    k.cpuid_max_rozszerzony = po.cpuid_max_rozszerzony; k.cpuid_1_edx = po.cpuid_1_edx;
    k.cpuid_80000001_edx = po.cpuid_80000001_edx; k.cpuid_80000008_eax = po.cpuid_80000008_eax;
    SPRAWDZ(StanWejscia64::waliduj_stan(k, MetadaneJadra::MAGIC_WEJSCIA_NATYWNEGO) == StanWejscia64::Blad::OK);
    // GDT/TSS/IDT zdekodowane niezaleznie z zywych stron.
    OczekiwaniaSrodowiska o{};
    o.deskryptory_pa = r.deskryptory_pa; o.idt_pa = r.idt_pa; o.kod_pa = wy.w.r2.kod_pa; o.kod_dlugosc = 4096;
    for (uint32_t i = 0; i < 3; ++i) o.ist_szczyty[i] = r.ist_pa + (2 * i + 2) * 4096;
    for (uint32_t w = 0; w < 32; ++w) o.adresy_wyjatkow[w] = o.kod_pa + 0x200 + 16 * w;
    o.adres_innych = o.kod_pa + 0x400;
    uint32_t wb = 0;
    SPRAWDZ(weryfikuj_srodowisko(wsk(r.deskryptory_pa, 4096), wsk(r.idt_pa, 4096), o, &wb) == BladSrodowiska::Brak);
    // Mapa ostateczna = mapa udanego EBS; pakiet gotowy dopiero teraz.
    SPRAWDZ(r.f4c.mapa_ostateczna && r.stan_mapy == StanMapy::KoncowaPoEbs && r.gotowy_do_przekazania && r.f4c.weryfikacja_po_ebs);
    SPRAWDZ(fw.ebs_klucz_ostatni == r.f4c.ebs.klucz && r.f4c.ebs.klucz == fw.klucz);
    // GOP: tryb jadra zachowany (bez przywracania).
    SPRAWDZ(fw.set_mode == (std::vector<uint32_t>{2}) && fw.mode.Mode == 2);
    // Wlasnosc przekazana: zadne FreePages po wejsciu do 4C; zasoby nadal przydzielone.
    SPRAWDZ(!fw.przydzialy.empty() && fw.naruszenia_po_ebs == 0);
    // Produkcyjny PMM jadra: przyjecie kontraktu z RSI/CR3 i rezerwacja zywych zasobow przejscia.
    g_cr3 = p.cr3;
    PmmHost::symbole = g_symbole;
    PmmHost::dostep = dostep_pmm;
    PmmHost::tlumacz = tlumacz_tablicami;
    const KP::KontraktV1* kp = PrzyjmijKontraktNatywny(p.kontrakt, p.cr3);
    if (!kp) std::printf("  PMM po 4C: %s\n", PmmStatusRozruchu().opis);
    SPRAWDZ(kp && InicjalizujPMMZKontraktem(kp, sizeof(*kp)));
    if (kp) {
        auto zajete = [](uint64_t a, uint64_t n) { for (uint64_t x = a; x < a + n; x += 4096) if (CzyRamkaWolna(x)) return false; return true; };
        SPRAWDZ(zajete(wy.w.r2.kod_pa, 4096) && zajete(r.deskryptory_pa, 4096) && zajete(r.idt_pa, 4096) && zajete(r.ist_pa, 6 * 4096));
        SPRAWDZ(zajete(wy.w.r2.stos_pa, R2_STRONY_STOSU * 4096) && zajete(wy.w.r2.pula_pa, R2_RAMKI_PULI * 4096) && zajete(r.kontrakt_pa, 4096));
        SPRAWDZ(zajete(wy.w.r2.informacje_pa, r.informacje.rozmiar) && zajete(NVS_PA, 0x10000));   // MBI (zakres INFORMACJE)
    }
    PmmHost::dostep = nullptr;
    PmmHost::tlumacz = nullptr;
    zwolnij_tablice_firmware();
    SPRAWDZ(tylko_wlasne_zapisy(fw));
}

void test_e2e_4c() {
    std::printf("[4C] E: R2 + 4B + 4C na symulowanym UEFI (rejestrator uslug, EBS z kontrola klucza)\n");
    auto bez_bledu_terminalnego = [](const Wynik4c& w) { return !zawiera(w.w.log, "BLAD TERMINALNY"); };
    {   // S1: sukces przy pierwszej probie.
        Firmware fw; przygotuj(fw); ProcesorTestowy pt;
        const Wynik4c w = uruchom_4c(fw, pt);
        if (w.skok != 1) std::printf("%s\n", w.w.log.substr(w.w.log.size() > 2500 ? w.w.log.size() - 2500 : 0).c_str());
        SPRAWDZ(w.skok == 1 && pt.przekazano && !pt.zatrzymano && bez_bledu_terminalnego(w));
        const AnalizaOkna a = analizuj_okno(fw, pt);
        if (!a.tylko_dozwolone) std::printf("  S1: obce wywolania w oknie: %s\n", a.obce.c_str());
        SPRAWDZ(a.tylko_dozwolone && a.zaczyna_od_gmm && a.gmm == 1 && a.ebs == 1 && fw.wywolania.back() == "ExitBootServices");
        SPRAWDZ(w.w.r4.f4c.ebs.proby_ebs == 1 && w.w.r4.f4c.ebs.stan == StanWyjscia::UslugiZakonczone);
        kontrole_po_skoku(fw, pt, w);
    }
    {   // S2: klucz uniewazniony raz (zdarzenie firmware miedzy GetMemoryMap a EBS) - ponowienie z nowa mapa.
        Firmware fw; przygotuj(fw); ProcesorTestowy pt;
        fw.po_mapie = [](Firmware& f, int nr) { if (nr_okna(nr) == 1) ++f.klucz; };
        const Wynik4c w = uruchom_4c(fw, pt);
        const AnalizaOkna a = analizuj_okno(fw, pt);
        SPRAWDZ(w.skok == 1 && a.tylko_dozwolone && a.gmm == 2 && a.ebs == 2 && w.w.r4.f4c.ebs.odrzucenia_klucza == 1);
        SPRAWDZ(w.w.r4.proby_finalizacji == 2);
        kontrole_po_skoku(fw, pt, w);
    }
    {   // S3: trzy nieaktualne klucze, sukces przy czwartej probie (regresja: licznik finalizacji z migawki 4B).
        Firmware fw; przygotuj(fw); ProcesorTestowy pt;
        fw.po_mapie = [](Firmware& f, int nr) { const int o = nr_okna(nr); if (o >= 1 && o <= 3) ++f.klucz; };
        const Wynik4c w = uruchom_4c(fw, pt);
        const AnalizaOkna a = analizuj_okno(fw, pt);
        if (w.skok != 1) std::printf("  S3: skok=%d blad=%s finalizacja=%u\n", w.skok, opis_bledu_wyjscia(w.w.r4.f4c.ebs.blad), unsigned(w.w.r4.blad_finalizacji));
        SPRAWDZ(w.skok == 1 && a.tylko_dozwolone && a.gmm == 4 && a.ebs == 4 && w.w.r4.f4c.ebs.odrzucenia_klucza == 3);
        kontrole_po_skoku(fw, pt, w);
    }
    {   // S4: klucz zawsze nieaktualny - limit 4 prob, zatrzymanie terminalne, bez sprzatania przez firmware.
        Firmware fw; przygotuj(fw); ProcesorTestowy pt;
        fw.po_mapie = [](Firmware& f, int nr) { if (nr_okna(nr) >= 1) ++f.klucz; };
        const Wynik4c w = uruchom_4c(fw, pt);
        const AnalizaOkna a = analizuj_okno(fw, pt);
        SPRAWDZ(w.skok == 2 && pt.zatrzymano && !pt.przekazano && a.tylko_dozwolone && a.ebs == 4 && a.gmm == 4);
        SPRAWDZ(w.w.r4.f4c.ebs.stan == StanWyjscia::Terminalny && w.w.r4.f4c.ebs.blad == BladWyjscia::LimitProb);
        SPRAWDZ(!fw.przydzialy.empty() && zawiera(w.w.log, "BLAD TERMINALNY"));
    }
    {   // S5: po nieudanej probie firmware dodaje deskryptory (mapa rosnie w granicach pojemnosci) - przebudowa i sukces.
        Firmware fw; przygotuj(fw); ProcesorTestowy pt;
        fw.po_mapie = [](Firmware& f, int nr) { if (nr_okna(nr) == 1) ++f.klucz; };
        fw.przed_mapa = [](Firmware& f, int nr) {
            if (nr_okna(nr) != 2) return;
            for (int i = 0; i < 8; ++i) f.przydzialy.push_back({SYM + 0x10000 + uint64_t(i) * 0x2000, 1, 4});   // BS data
        };
        const Wynik4c w = uruchom_4c(fw, pt);
        SPRAWDZ(w.skok == 1 && w.w.r4.f4c.ebs.proby_ebs == 2 && w.w.r4.f4c.weryfikacja_po_ebs);
        SPRAWDZ(w.w.r4.f4c.ebs.krok != 0 && w.w.r4.f4c.ebs.rozmiar % w.w.r4.f4c.ebs.krok == 0);
        kontrole_po_skoku(fw, pt, w);
    }
    {   // S6: zmiana kroku deskryptora (48 -> 56, w dopuszczalnym zakresie) po pierwszej probie: mapa parsowana od
        // nowa z krokiem zwroconym przez firmware (UEFI 7.2: DescriptorSize zawsze z GetMemoryMap), przebudowa i sukces.
        Firmware fw; przygotuj(fw); ProcesorTestowy pt;
        fw.po_mapie = [](Firmware& f, int nr) { if (nr_okna(nr) == 1) ++f.klucz; };
        fw.przed_mapa = [](Firmware& f, int nr) { if (nr_okna(nr) == 2) f.krok = 56; };
        const Wynik4c w = uruchom_4c(fw, pt);
        const AnalizaOkna a = analizuj_okno(fw, pt);
        SPRAWDZ(w.skok == 1 && a.tylko_dozwolone && a.ebs == 2 && w.w.r4.f4c.ebs.krok == 56 && w.w.r4.f4c.weryfikacja_po_ebs);
        kontrole_po_skoku(fw, pt, w);
    }
    {   // S7: pojemnosc bufora przekroczona po pierwszej probie - GetMemoryMap BUFFER_TOO_SMALL, zatrzymanie.
        Firmware fw; przygotuj(fw); ProcesorTestowy pt;
        fw.po_mapie = [](Firmware& f, int nr) { if (nr_okna(nr) == 1) ++f.klucz; };
        fw.przed_mapa = [](Firmware& f, int nr) {
            if (nr_okna(nr) != 2) return;
            for (int i = 0; i < 400; ++i) f.przydzialy.push_back({SYM + 0x10000 + uint64_t(i) * 0x2000, 1, 4});
        };
        const Wynik4c w = uruchom_4c(fw, pt);
        const AnalizaOkna a = analizuj_okno(fw, pt);
        SPRAWDZ(w.skok == 2 && a.tylko_dozwolone && a.ebs == 1 && w.w.r4.f4c.ebs.blad == BladWyjscia::PobranieMapy);
    }
    auto przed_ebs_wycofane = [](Firmware& fw, const ProcesorTestowy& pt, const Wynik4c& w, BladF4b ocz) {
        const AnalizaOkna a = analizuj_okno(fw, pt);
        // Usuniecie wstrzyknietych przydzialow firmware (typ 4) przed kontrola czystosci.
        fw.przydzialy.erase(std::remove_if(fw.przydzialy.begin(), fw.przydzialy.end(), [](const Przydzial& z) { return z.typ == 4; }),
                            fw.przydzialy.end());
        if (w.w.r4.blad != ocz) std::printf("  wycofanie: blad 4B=%s (%u)\n", opis_bledu_f4b(w.w.r4.blad), unsigned(w.w.r4.blad));
        SPRAWDZ(w.skok == 0 && !pt.przekazano && !pt.zatrzymano && w.w.r4.blad == ocz && EFI_ERROR(w.w.s));
        SPRAWDZ(a.ebs == 0 && fw.ebs_wywolania == 0);
        SPRAWDZ(czysto(fw) && w.w.r2.wlasne_po_sprzataniu == 0 && w.w.r2.bledy_sprzatania == 0);
        SPRAWDZ(fw.set_mode == (std::vector<uint32_t>{2, 0}) && fw.mode.Mode == 0);   // tryb GOP przywrocony
    };
    {   // S8: pojemnosc przekroczona PRZED pierwsza proba - stan PrzedEbs, pelne wycofanie, powrot do firmware.
        Firmware fw; przygotuj(fw); ProcesorTestowy pt;
        fw.przed_mapa = [](Firmware& f, int nr) {
            if (nr_okna(nr) != 1) return;
            for (int i = 0; i < 400; ++i) f.przydzialy.push_back({SYM + 0x10000 + uint64_t(i) * 0x2000, 1, 4});
        };
        const Wynik4c w = uruchom_4c(fw, pt);
        SPRAWDZ(w.w.r4.f4c.ebs.stan == StanWyjscia::PrzedEbs && w.w.r4.f4c.ebs.blad == BladWyjscia::PobranieMapy);
        przed_ebs_wycofane(fw, pt, w, BladF4b::ExitBootServices);
    }
    {   // S9: zly krok deskryptora w pierwszej mapie okna (mapa niepoprawna) - PrzedEbs, wycofanie.
        Firmware fw; przygotuj(fw); ProcesorTestowy pt;
        fw.przed_mapa = [](Firmware& f, int nr) { if (nr_okna(nr) == 1) f.krok = 44; };
        const Wynik4c w = uruchom_4c(fw, pt);
        SPRAWDZ(w.w.r4.f4c.ebs.blad == BladWyjscia::Przebudowa);
        przed_ebs_wycofane(fw, pt, w, BladF4b::ExitBootServices);
    }
    // S10/S11: nowy zakres chroniony / zla wlasnosc - najwiekszy przydzial BRB (podklad jadra) w mapie okna jako NVS
    // albo BootServicesData. Przebudowa odrzucona (NakladanieNaNvs / NowyZakresChroniony), PrzedEbs, wycofanie.
    for (uint32_t typ : {10u, 4u}) {
        Firmware fw; przygotuj(fw); ProcesorTestowy pt;
        static uint32_t typ_testu = 0;
        static uint64_t pa_zmienione = 0;
        typ_testu = typ;
        pa_zmienione = 0;
        fw.przed_mapa = [](Firmware& f, int nr) {
            if (nr_okna(nr) != 1) return;
            Przydzial* max = nullptr;
            for (auto& z : f.przydzialy) if (!max || z.strony > max->strony) max = &z;
            if (max) { pa_zmienione = max->pa; max->typ = typ_testu; }
        };
        fw.po_mapie = [](Firmware& f, int nr) {
            if (nr_okna(nr) != 1) return;
            for (auto& z : f.przydzialy) if (z.pa == pa_zmienione) z.typ = EfiLoaderData;   // przywrocenie dla wycofania
        };
        const Wynik4c w = uruchom_4c(fw, pt);
        SPRAWDZ(w.w.r4.f4c.ebs.blad == BladWyjscia::Przebudowa && pa_zmienione != 0);
        SPRAWDZ(w.w.r4.blad_finalizacji == (typ == 10 ? BladFinalizacji::NakladanieNaNvs : BladFinalizacji::NowyZakresChroniony));
        przed_ebs_wycofane(fw, pt, w, BladF4b::ExitBootServices);
    }
    {   // S12: EBS zwraca blad inny niz INVALID_PARAMETER - zatrzymanie terminalne bez ponawiania.
        Firmware fw; przygotuj(fw); ProcesorTestowy pt;
        fw.ebs_wynik = [](Firmware&, int nr) -> EFI_STATUS { return nr == 1 ? EFI_DEVICE_ERROR : EFI_SUCCESS; };
        const Wynik4c w = uruchom_4c(fw, pt);
        const AnalizaOkna a = analizuj_okno(fw, pt);
        SPRAWDZ(w.skok == 2 && a.tylko_dozwolone && a.ebs == 1 && w.w.r4.f4c.ebs.blad == BladWyjscia::EbsOdrzucone);
    }
    {   // S13: GetMemoryMap zawodzi w pierwszej mapie okna - PrzedEbs, wycofanie.
        Firmware fw; przygotuj(fw); ProcesorTestowy pt;
        fw.przed_mapa = [](Firmware& f, int nr) { if (nr_okna(nr) == 1) f.blad_mapy_nr = nr; };   // EFI_DEVICE_ERROR
        const Wynik4c w = uruchom_4c(fw, pt);
        SPRAWDZ(w.w.r4.f4c.ebs.stan == StanWyjscia::PrzedEbs);
        przed_ebs_wycofane(fw, pt, w, BladF4b::ExitBootServices);
    }
    // S14/S15: stan procesora nieobslugiwany (LA57, CET) - odmowa przed oknem, bez GetMemoryMap okna.
    for (uint64_t bit : {1ULL << 12, 1ULL << 23}) {
        Firmware fw; przygotuj(fw); ProcesorTestowy pt;
        pt.stan.cr4 |= bit;
        const Wynik4c w = uruchom_4c(fw, pt);
        const AnalizaOkna a = analizuj_okno(fw, pt);
        SPRAWDZ(a.gmm == 0 && w.w.r4.f4c.blad_procesora == (bit == (1ULL << 12) ? BladProcesora::La57Aktywne : BladProcesora::CetAktywne));
        przed_ebs_wycofane(fw, pt, w, BladF4b::Procesor);
    }
    {   // S17: firmware mapuje strone kod-przejscia jako NX - blok nie bylby wykonywalny przed CR3: odmowa przed EBS.
        Firmware fw; przygotuj(fw); ProcesorTestowy pt;
        pt.fw_nx = true;
        const Wynik4c w = uruchom_4c(fw, pt);
        SPRAWDZ(w.w.r4.f4c.niedostepny_adres == w.w.r2.kod_pa);
        przed_ebs_wycofane(fw, pt, w, BladF4b::DostepnoscPrzejscia);
    }
    {   // S16: procesor bez NX przy tablicach z NX - odmowa (NxNiezgodne).
        Firmware fw; przygotuj(fw); ProcesorTestowy pt;
        pt.stan.cpuid_80000001_edx &= ~(1u << 20);
        const Wynik4c w = uruchom_4c(fw, pt);
        SPRAWDZ(w.w.r4.f4c.blad_procesora == BladProcesora::NxNiezgodne);
        przed_ebs_wycofane(fw, pt, w, BladF4b::Procesor);
    }
}
