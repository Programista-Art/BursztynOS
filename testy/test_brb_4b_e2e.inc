/*
 * BRB - Faza 4B: czesci F-H testu hosta (wlaczane do test_brb_4b.cpp).
 *   F. pelna transakcja R2 + 4B na symulowanym UEFI (prawdziwe jadro R1B), z kontrola zapisow i pelnym wycofaniem
 *      przy odmowie KAZDEGO kolejnego przydzialu, bledach GOP/plikow/ACPI/FreePages/FreePool,
 *   G. kontrakt KODEM JADRA (przyjmij_kontrakt_natywny, adapter MB2 zbuduj_z_multiboot2) i produkcyjny PMM
 *      (PrzyjmijKontraktNatywny + InicjalizujPMMZKontraktem): RAM pod obrazem/tablicami/MBI/modulami zajety,
 *      NVS/runtime nigdy wolne, pamiec BRB nieprzekazana - wolna po EBS; mutacje kontraktu i mapowania,
 *   H. finalizacja mapy: zmiana klucza, dodatkowe deskryptory, zmiana kroku, brak pojemnosci, zmiana wlasnosci,
 *      nowy zakres chroniony (NVS), wielokrotne proby, publikacja tylko po EBS z tym samym kluczem.
 */

namespace e2e {

constexpr uint64_t SYM = 0x3C000000, SYM_ROZMIAR = 0x4000000, SYM_KONIEC = SYM + SYM_ROZMIAR;
constexpr uint64_t KONW_KONIEC = 0x3F000000;     // [SYM, KONW_KONIEC) - EfiConventionalMemory (przydzialy)
constexpr uint64_t ACPI_PA = 0x3F000000, NVS_PA = 0x3F010000, RT_PA = 0x3F020000, BS_PA = 0x3F030000;
constexpr uint64_t ST_PA = RT_PA + 0x18, KONF_PA = ACPI_PA + 0x100, RSDP_PA = ACPI_PA + 0x14, FB_PA = 0x80000000;
constexpr uint8_t WZOR = 0xCC, WZOR_NVS = 0x5A;

uint8_t* g_sym = nullptr;
KP::SymboleObrazu g_symbole{};
bool g_symbole_ok = false;
std::vector<uint8_t> g_jadro;

uint8_t* wsk(uint64_t pa, uint64_t n) {
    if (n == 0 || pa < SYM || pa >= SYM_KONIEC || n > SYM_KONIEC - pa) return nullptr;
    return reinterpret_cast<uint8_t*>(pa);   // PA == adres hosta (mmap MAP_FIXED)
}
uint8_t* dostep_sym(void*, uint64_t pa, uint64_t n) { return wsk(pa, n); }
const DostepFizyczny DOSTEP{dostep_sym, nullptr};

/* ---------------------------------------------------------------------------------------------------------------
 * Model firmware.
 * ------------------------------------------------------------------------------------------------------------- */
struct Przydzial { uint64_t pa, strony; uint32_t typ; };
struct PlikModelu {
    EFI_FILE_PROTOCOL p{};
    const std::vector<uint8_t>* dane = nullptr;
    std::u16string nazwa;
    uint64_t pozycja = 0;
    bool korzen = false;
};

struct Firmware {
    std::vector<Przydzial> przydzialy, historia;
    int przydzialy_max = 0, blad_przydzialu = -1, zwolnienia = 0, blad_zwolnienia = -1;
    uint64_t klucz = 1;
    uint64_t krok = 48;
    std::set<void*> pule;
    int blad_free_pool = 0;
    bool zly_free_pool = false;
    // GOP
    std::vector<EFI_GRAPHICS_OUTPUT_MODE_INFORMATION> tryby;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION info_biezace{};
    EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE mode{};
    EFI_GRAPHICS_OUTPUT_PROTOCOL gop{};
    std::vector<uint32_t> set_mode;
    bool bez_gop = false, query_blad = false;
    bool st_poza_runtime = false;   // region tablicy systemowej opisany jako BootServicesData
    int set_mode_blad_od = -1;
    // Pliki
    std::map<std::u16string, std::vector<uint8_t>> pliki;
    std::vector<PlikModelu*> otwarte;
    int otwarcia = 0, zamkniecia = 0;
    uint64_t porcja = 1 << 20;
    bool blad_odczytu = false;
    uint64_t dopisz_bajty = 0;   // plik dluzszy niz zgloszony
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL sfs{};
    // Tablice
    EFI_BOOT_SERVICES bs{};
    EFI_LOADED_IMAGE_PROTOCOL obraz{};
    EFI_SYSTEM_TABLE* st = nullptr;
    // Faza 4C: rejestrator wywolan uslug, ExitBootServices z prawdziwa kontrola klucza, haki scenariuszy.
    std::vector<std::string> wywolania;
    bool ebs_udane = false;
    int naruszenia_po_ebs = 0;
    int mapy = 0;
    std::function<void(Firmware&, int)> przed_mapa;   // przed wygenerowaniem mapy nr N (1..)
    std::function<void(Firmware&, int)> po_mapie;     // po wygenerowaniu mapy nr N (np. uniewaznienie klucza)
    std::function<EFI_STATUS(Firmware&, int)> ebs_wynik;   // wymuszony wynik EBS nr N (0 = kontrola klucza)
    int ebs_wywolania = 0;
    int blad_mapy_nr = 0;   // GetMemoryMap nr N zwraca EFI_DEVICE_ERROR
    uint64_t ebs_klucz_ostatni = 0;
};
Firmware* F = nullptr;
void rej(const char* n) {
    F->wywolania.push_back(n);
    if (F->ebs_udane) ++F->naruszenia_po_ebs;
}

bool wolne(uint64_t a, uint64_t k) {
    for (auto& z : F->przydzialy) if (a < z.pa + z.strony * 4096 && z.pa < k) return false;
    return a >= SYM && k <= KONW_KONIEC;
}

EFI_STATUS EFIAPI f_alloc(EFI_ALLOCATE_TYPE typ, EFI_MEMORY_TYPE t, UINTN strony, EFI_PHYSICAL_ADDRESS* adres) {
    rej("AllocatePages");
    if (!adres || strony == 0 || (t != EfiLoaderData && t != EfiLoaderCode)) return EFI_INVALID_PARAMETER;
    if (typ != AllocateMaxAddress && typ != AllocateAnyPages) return EFI_INVALID_PARAMETER;
    const int n = F->przydzialy_max++;
    if (n == F->blad_przydzialu) return EFI_OUT_OF_RESOURCES;
    const uint64_t max = typ == AllocateMaxAddress ? *adres : ~0ULL;
    if (strony > SYM_ROZMIAR / 4096) return EFI_OUT_OF_RESOURCES;
    const uint64_t gora = max >= KONW_KONIEC - 1 ? KONW_KONIEC : ((max + 1) & ~0xFFFULL);
    for (uint64_t k = gora; k >= SYM + strony * 4096; k -= 4096) {
        const uint64_t a = k - strony * 4096;
        if (wolne(a, k)) {
            F->przydzialy.push_back({a, strony, uint32_t(t)});
            F->historia.push_back({a, strony, uint32_t(t)});
            ++F->klucz;
            *adres = a;
            return EFI_SUCCESS;
        }
    }
    return EFI_OUT_OF_RESOURCES;
}

EFI_STATUS EFIAPI f_free(EFI_PHYSICAL_ADDRESS a, UINTN strony) {
    rej("FreePages");
    const int n = F->zwolnienia++;
    for (size_t i = 0; i < F->przydzialy.size(); ++i) {
        if (F->przydzialy[i].pa != a) continue;
        if (F->przydzialy[i].strony != strony) return EFI_INVALID_PARAMETER;
        if (n == F->blad_zwolnienia) return EFI_DEVICE_ERROR;
        F->przydzialy.erase(F->przydzialy.begin() + long(i));
        ++F->klucz;
        return EFI_SUCCESS;
    }
    return EFI_NOT_FOUND;
}

std::vector<Desk> deskryptory() {
    std::vector<Desk> d = {{7, 0x100000, 0x700, 0}, {10, 0x800000, 0x100, 0}, {7, 0x900000, (SYM - 0x900000) / 4096, 0}};
    std::vector<Przydzial> p = F->przydzialy;
    std::sort(p.begin(), p.end(), [](auto& a, auto& b) { return a.pa < b.pa; });
    uint64_t kursor = SYM;
    for (auto& z : p) {
        if (z.pa > kursor) d.push_back({7, kursor, (z.pa - kursor) / 4096, 0});
        d.push_back({z.typ, z.pa, z.strony, 0});
        kursor = z.pa + z.strony * 4096;
    }
    if (kursor < KONW_KONIEC) d.push_back({7, kursor, (KONW_KONIEC - kursor) / 4096, 0});
    d.push_back({9, ACPI_PA, 0x10, 0});
    d.push_back({10, NVS_PA, 0x10, 0});
    if (F->st_poza_runtime) d.push_back({4, RT_PA, 0x10, 0});
    else d.push_back({6, RT_PA, 0x10, 0x8000000000000000ULL});
    d.push_back({4, BS_PA, (SYM_KONIEC - BS_PA) / 4096, 0});
    d.push_back({11, 0xFFC00000, 0x400, 0x8000000000000000ULL});
    d.push_back({7, 0x100000000ULL, 0x40000, 0});
    return d;
}

EFI_STATUS EFIAPI f_mapa(UINTN* rozmiar, EFI_MEMORY_DESCRIPTOR* mapa, UINTN* klucz, UINTN* krok, UINT32* wersja) {
    rej("GetMemoryMap");
    if (!rozmiar || !klucz || !krok || !wersja) return EFI_INVALID_PARAMETER;
    const int nr = ++F->mapy;
    if (F->przed_mapa) F->przed_mapa(*F, nr);
    if (F->blad_mapy_nr && nr == F->blad_mapy_nr) return EFI_DEVICE_ERROR;
    const std::vector<uint8_t> b = mapa_bajty(deskryptory(), F->krok);
    *krok = F->krok;
    *wersja = 1;
    if (*rozmiar < b.size() || !mapa) { *rozmiar = b.size(); return EFI_BUFFER_TOO_SMALL; }
    std::memcpy(mapa, b.data(), b.size());
    *rozmiar = b.size();
    *klucz = F->klucz;
    if (F->po_mapie) F->po_mapie(*F, nr);
    return EFI_SUCCESS;
}

// ExitBootServices: klucz musi byc RowNY biezacemu kluczowi mapy (kazda alokacja/zwolnienie go zmienia).
EFI_STATUS EFIAPI f_ebs(EFI_HANDLE, UINTN klucz) {
    rej("ExitBootServices");
    const int nr = ++F->ebs_wywolania;
    F->ebs_klucz_ostatni = klucz;
    if (F->ebs_wynik) {
        const EFI_STATUS w = F->ebs_wynik(*F, nr);
        if (w != EFI_SUCCESS) return w;
    }
    if (klucz != F->klucz) return EFI_INVALID_PARAMETER;
    F->ebs_udane = true;
    return EFI_SUCCESS;
}

EFI_STATUS EFIAPI f_free_pool(VOID* p) {
    rej("FreePool");
    if (!F->pule.erase(p)) { F->zly_free_pool = true; return EFI_INVALID_PARAMETER; }
    std::free(p);
    if (F->blad_free_pool) { --F->blad_free_pool; return EFI_DEVICE_ERROR; }   // zwolnione, ale zgloszony blad
    return EFI_SUCCESS;
}

const EFI_GUID G_GOP = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID, G_SFS = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID,
               G_DP = EFI_DEVICE_PATH_PROTOCOL_GUID;
bool guid_rowny(const EFI_GUID* a, const EFI_GUID& b) { return a && std::memcmp(a, &b, sizeof(b)) == 0; }
int UCHWYT_GOP = 1, UCHWYT_DYSKU = 2, SCIEZKA = 3;

EFI_STATUS EFIAPI f_locate(EFI_LOCATE_SEARCH_TYPE t, const EFI_GUID* g, VOID*, UINTN* n, EFI_HANDLE** buf) {
    rej("LocateHandleBuffer");
    if (t != ByProtocol || !guid_rowny(g, G_GOP) || !n || !buf) return EFI_INVALID_PARAMETER;
    if (F->bez_gop) return EFI_NOT_FOUND;
    auto* b = static_cast<EFI_HANDLE*>(std::malloc(sizeof(EFI_HANDLE)));
    b[0] = &UCHWYT_GOP;
    F->pule.insert(b);
    *n = 1;
    *buf = b;
    return EFI_SUCCESS;
}

EFI_STATUS EFIAPI f_handle(EFI_HANDLE h, const EFI_GUID* g, VOID** wy);

EFI_STATUS EFIAPI g_query(EFI_GRAPHICS_OUTPUT_PROTOCOL* g, UINT32 nr, UINTN* rozmiar, EFI_GRAPHICS_OUTPUT_MODE_INFORMATION** info) {
    rej("GOP.QueryMode");
    if (g != &F->gop || nr >= F->tryby.size() || !rozmiar || !info) return EFI_INVALID_PARAMETER;
    if (F->query_blad) return EFI_DEVICE_ERROR;
    auto* i = static_cast<EFI_GRAPHICS_OUTPUT_MODE_INFORMATION*>(std::malloc(sizeof(EFI_GRAPHICS_OUTPUT_MODE_INFORMATION)));
    *i = F->tryby[nr];
    F->pule.insert(i);
    *rozmiar = sizeof(*i);
    *info = i;
    return EFI_SUCCESS;
}

void ustaw_tryb_modelu(uint32_t nr) {
    F->info_biezace = F->tryby[nr];
    F->mode.Mode = nr;
    F->mode.Info = &F->info_biezace;
    F->mode.SizeOfInfo = sizeof(F->info_biezace);
    F->mode.FrameBufferBase = FB_PA;
    F->mode.FrameBufferSize = uint64_t(F->tryby[nr].PixelsPerScanLine) * 4 * F->tryby[nr].VerticalResolution;
}

EFI_STATUS EFIAPI g_set(EFI_GRAPHICS_OUTPUT_PROTOCOL* g, UINT32 nr) {
    rej("GOP.SetMode");
    if (g != &F->gop || nr >= F->tryby.size()) return EFI_INVALID_PARAMETER;
    F->set_mode.push_back(nr);
    if (F->set_mode_blad_od >= 0 && int(F->set_mode.size()) > F->set_mode_blad_od) return EFI_DEVICE_ERROR;
    ustaw_tryb_modelu(nr);
    return EFI_SUCCESS;
}

// ---- Pliki ----
EFI_STATUS EFIAPI p_open(EFI_FILE_PROTOCOL* t, EFI_FILE_PROTOCOL** nowy, const CHAR16* nazwa, UINT64 tryb, UINT64);
EFI_STATUS EFIAPI p_close(EFI_FILE_PROTOCOL* t) {
    rej("File.Close");
    auto* m = reinterpret_cast<PlikModelu*>(t);
    auto it = std::find(F->otwarte.begin(), F->otwarte.end(), m);
    if (it == F->otwarte.end()) return EFI_INVALID_PARAMETER;
    F->otwarte.erase(it);
    delete m;
    ++F->zamkniecia;
    return EFI_SUCCESS;
}
EFI_STATUS EFIAPI p_read(EFI_FILE_PROTOCOL* t, UINTN* n, VOID* bufor) {
    rej("File.Read");
    auto* m = reinterpret_cast<PlikModelu*>(t);
    if (!m->dane || !n) return EFI_INVALID_PARAMETER;
    if (F->blad_odczytu) return EFI_DEVICE_ERROR;
    const uint64_t calosc = m->dane->size() + F->dopisz_bajty;
    const uint64_t k = std::min<uint64_t>({*n, F->porcja, calosc - std::min(m->pozycja, calosc)});
    for (uint64_t i = 0; i < k; ++i) {
        const uint64_t o = m->pozycja + i;
        static_cast<uint8_t*>(bufor)[i] = o < m->dane->size() ? (*m->dane)[o] : 0;
    }
    m->pozycja += k;
    *n = k;
    return EFI_SUCCESS;
}
EFI_STATUS EFIAPI p_info(EFI_FILE_PROTOCOL* t, const EFI_GUID*, UINTN* rozmiar, VOID* bufor) {
    rej("File.GetInfo");
    auto* m = reinterpret_cast<PlikModelu*>(t);
    const uint64_t potrzeba = EFI_FILE_INFO_STALA_CZESC + (m->nazwa.size() + 1) * 2;
    if (*rozmiar < potrzeba) { *rozmiar = potrzeba; return EFI_BUFFER_TOO_SMALL; }
    std::memset(bufor, 0, potrzeba);
    auto* fi = static_cast<EFI_FILE_INFO*>(bufor);
    fi->Size = potrzeba;
    fi->FileSize = m->dane->size();
    fi->PhysicalSize = m->dane->size();
    std::memcpy(fi->FileName, m->nazwa.data(), m->nazwa.size() * 2);
    *rozmiar = potrzeba;
    return EFI_SUCCESS;
}
PlikModelu* nowy_plik() {
    auto* m = new PlikModelu();
    m->p.Revision = EFI_FILE_PROTOCOL_REVISION;
    m->p.Open = p_open;
    m->p.Close = p_close;
    m->p.Read = p_read;
    m->p.GetInfo = p_info;
    F->otwarte.push_back(m);
    ++F->otwarcia;
    return m;
}
EFI_STATUS EFIAPI p_open(EFI_FILE_PROTOCOL*, EFI_FILE_PROTOCOL** nowy, const CHAR16* nazwa, UINT64 tryb, UINT64) {
    rej("File.Open");
    if (tryb != EFI_FILE_MODE_READ || !nazwa || !nowy) return EFI_INVALID_PARAMETER;
    const std::u16string n(nazwa);
    auto it = F->pliki.find(n);
    if (it == F->pliki.end()) return EFI_NOT_FOUND;
    PlikModelu* m = nowy_plik();
    m->dane = &it->second;
    m->nazwa = n.substr(n.rfind(u'\\') + 1);
    *nowy = &m->p;
    return EFI_SUCCESS;
}
EFI_STATUS EFIAPI s_open_volume(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL*, EFI_FILE_PROTOCOL** korzen) {
    rej("SFS.OpenVolume");
    PlikModelu* m = nowy_plik();
    m->korzen = true;
    *korzen = &m->p;
    return EFI_SUCCESS;
}

EFI_STATUS EFIAPI f_handle(EFI_HANDLE h, const EFI_GUID* g, VOID** wy) {
    rej("HandleProtocol");
    if (!wy) return EFI_INVALID_PARAMETER;
    if (h == &UCHWYT_GOP && guid_rowny(g, G_GOP)) { *wy = &F->gop; return EFI_SUCCESS; }
    if (h == &UCHWYT_GOP && guid_rowny(g, G_DP)) { *wy = &SCIEZKA; return EFI_SUCCESS; }
    if (h == &UCHWYT_DYSKU && guid_rowny(g, G_SFS)) { *wy = &F->sfs; return EFI_SUCCESS; }
    return EFI_UNSUPPORTED;
}

std::vector<uint8_t> tapety_testowe() {
    std::vector<uint8_t> t(0x23456);
    for (size_t i = 0; i < t.size(); ++i) t[i] = uint8_t(i * 7 + 3);
    std::memcpy(t.data(), "BTPK1", 5);
    return t;
}

void przygotuj(Firmware& fw) {
    F = &fw;
    std::memset(g_sym, WZOR, SYM_ROZMIAR);
    std::memset(g_sym + (NVS_PA - SYM), WZOR_NVS, 0x10000);
    // ACPI: RSDP v2 + tablica konfiguracji (ACPI 2.0) w pamieci ACPI reclaim.
    const std::vector<uint8_t> r = rsdp(2, 36, 0x3F000800, 0x3F000900);
    std::memcpy(wsk(RSDP_PA, 36), r.data(), 36);
    const std::vector<uint8_t> k = tablica_konf({{GUID_ACPI_20, RSDP_PA}});
    std::memcpy(wsk(KONF_PA, k.size()), k.data(), k.size());
    // Tablica systemowa w pamieci runtime (jak w OVMF).
    fw.st = reinterpret_cast<EFI_SYSTEM_TABLE*>(wsk(ST_PA, sizeof(EFI_SYSTEM_TABLE)));
    std::memset(fw.st, 0, sizeof(EFI_SYSTEM_TABLE));
    fw.st->BootServices = &fw.bs;
    fw.st->NumberOfTableEntries = 1;
    fw.st->ConfigurationTable = reinterpret_cast<VOID*>(KONF_PA);
    fw.bs.AllocatePages = f_alloc;
    fw.bs.FreePages = f_free;
    fw.bs.GetMemoryMap = f_mapa;
    fw.bs.ExitBootServices = f_ebs;
    fw.bs.FreePool = f_free_pool;
    fw.bs.LocateHandleBuffer = f_locate;
    fw.bs.HandleProtocol = f_handle;
    fw.sfs.Revision = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_REVISION;
    fw.sfs.OpenVolume = s_open_volume;
    fw.obraz.ImageBase = __executable_start;
    fw.obraz.ImageSize = UINT64(_end - __executable_start);
    fw.obraz.DeviceHandle = &UCHWYT_DYSKU;
    auto tryb = [](uint32_t w, uint32_t h, uint32_t f, uint32_t ppsl) {
        EFI_GRAPHICS_OUTPUT_MODE_INFORMATION i{};
        i.HorizontalResolution = w; i.VerticalResolution = h; i.PixelFormat = f; i.PixelsPerScanLine = ppsl;
        return i;
    };
    fw.tryby = {tryb(800, 600, 1, 800), tryb(1024, 768, 1, 1024), tryb(1280, 720, 1, 1280), tryb(1920, 1080, 0, 1920)};
    fw.mode.MaxMode = uint32_t(fw.tryby.size());
    fw.gop.QueryMode = g_query;
    fw.gop.SetMode = g_set;
    fw.gop.Mode = &fw.mode;
    ustaw_tryb_modelu(0);
    fw.pliki[u"\\boot\\tapety.pak"] = tapety_testowe();
}

struct Uart {
    uint8_t r[8] = {};
    std::string tekst;
    static uint8_t czytaj(void* k, uint16_t port) { return port == 0x3F8 + 5 ? 0x60 : static_cast<Uart*>(k)->r[(port - 0x3F8) & 7]; }
    static void zapisz(void* k, uint16_t port, uint8_t v) {
        auto* u = static_cast<Uart*>(k);
        const unsigned i = (port - 0x3F8) & 7;
        if (i == 0 && !(u->r[3] & 0x80)) u->tekst += char(v);
        u->r[i] = v;
    }
};

struct Wynik {
    EFI_STATUS s;
    RaportR2 r2;
    RaportF4b r4;
    std::string log;
    bool sprawdzono_w_trakcie = false;
};

// Kontynuacja-opakowanie: produkcyjna 4B, a potem (na ZYWYCH zasobach) kontrole kodem jadra i PMM.
struct KontekstOpakowania {
    KontekstF4b* k4b;
    std::function<void(const StanR2&, const RaportF4b&)> kontrola;
};
EFI_STATUS opakowanie(void* k, const StanR2& s) {
    auto* o = static_cast<KontekstOpakowania*>(k);
    const EFI_STATUS st = faza_4b_kontynuacja(o->k4b, s);
    if (!EFI_ERROR(st) && o->kontrola) o->kontrola(s, *o->k4b->raport);
    return st;
}

Wynik uruchom(Firmware& fw, std::function<void(const StanR2&, const RaportF4b&)> kontrola = nullptr,
              const OpisModulu* moduly = nullptr, uint32_t liczba_modulow = 0) {
    Wynik w{};
    Jadro j(g_jadro);
    SPRAWDZ(j.ok);
    const UINTN strony = (j.d.size() + 4095) / 4096;
    void* buf = std::aligned_alloc(4096, strony * 4096);
    std::memset(buf, 0, strony * 4096);
    std::memcpy(buf, j.d.data(), j.d.size());
    const BuforJadra bufor{reinterpret_cast<uintptr_t>(buf), strony, j.d.size()};
    Uart uart;
    LogSzeregowy l;
    l.inicjalizuj(PortyWeWy{Uart::czytaj, Uart::zapisz, &uart});
    KontekstF4b k4b{fw.st, fw.obraz.DeviceHandle, moduly, liczba_modulow, &w.r4};
    KontekstOpakowania ko{&k4b, kontrola};
    const CechyProcesora cpu{39, true, true, false};
    w.s = faza_r2_zaladuj_natywnie(&fw.bs, &fw.obraz, bufor, j.plan, j.meta, cpu, DOSTEP, l, &w.r2, opakowanie, &ko);
    w.log = uart.tekst;
    std::free(buf);
    return w;
}

// Zapisy wylacznie w przydzielonych zakresach (historia) - nic poza nimi w calej symulacji; NVS nietkniety.
bool tylko_wlasne_zapisy(const Firmware& fw) {
    for (uint64_t a = SYM; a < SYM_KONIEC; a += 1) {
        const uint8_t v = *reinterpret_cast<uint8_t*>(a);
        if (a >= ACPI_PA && a < NVS_PA) continue;              // ACPI (przygotowane przez test)
        if (a >= RT_PA && a < BS_PA) continue;                 // tablica systemowa
        if (a >= NVS_PA && a < RT_PA) { if (v != WZOR_NVS) return false; continue; }
        if (v == WZOR) continue;
        bool w = false;
        for (auto& p : fw.historia) if (a >= p.pa && a < p.pa + p.strony * 4096) { w = true; break; }
        if (!w) return false;
    }
    return true;
}

bool czysto(const Firmware& fw) {
    return fw.przydzialy.empty() && fw.pule.empty() && fw.otwarte.empty() && !fw.zly_free_pool && fw.otwarcia == fw.zamkniecia;
}

/* ---------------------------------------------------------------------------------------------------------------
 * Tlumaczenie VA przez zbudowane tablice (dla PMM hosta i adaptera MB2).
 * ------------------------------------------------------------------------------------------------------------- */
uint64_t g_cr3 = 0;
bool tlumacz_tablicami(uint64_t va, uint64_t* pa) {
    uint64_t t = g_cr3;
    for (int poziom = 4; poziom >= 1; --poziom) {
        const uint8_t* tab = wsk(t, 4096);
        if (!tab) return false;
        uint64_t e;
        std::memcpy(&e, tab + 8 * ((va >> (12 + 9 * (poziom - 1))) & 511), 8);
        if (!(e & 1)) return false;
        t = e & 0x000FFFFFFFFFF000ULL;
    }
    *pa = t | (va & 0xFFF);
    return true;
}
const uint8_t* dostep_pmm(uint64_t pa, uint64_t n) { return wsk(pa, n); }

/* ===============================================================================================================
 * F + G: transakcja zakonczona sukcesem; kontrole kodem jadra i PMM na zywych zasobach.
 * ============================================================================================================= */
void kontrole_jadra(const StanR2& s, const RaportF4b& r) {
    std::printf("[4B] G: kontrakt kodem jadra, adapter MB2 jadra, produkcyjny PMM\n");
    const ObrazJadra::Uklad& u = *s.uklad;
    // Oczekiwany obraz z SYMBOLI LINKERA jadra (nm) - niezaleznie od planu ELF BRB.
    SPRAWDZ(g_symbole_ok);
    const KP::OczekiwanyObraz ocz = KP::oczekiwany_z_symboli(g_symbole);
    KP::KontraktV1 kopia{};
    const DostepKontraktu dk{[](void*, uint64_t pa, uint64_t n) -> const uint8_t* { return wsk(pa, n); }, nullptr};
    const WynikKontraktu wk = weryfikuj_kontrakt_jadrem(r.kontrakt_pa, r.cr3, ocz, dk, &kopia);
    if (wk.blad != BladKontraktu::Brak) std::printf("  kontrakt: %s / %s\n", opis_bledu_kontraktu(wk.blad), KP::opis_bledu(wk.blad_jadra));
    SPRAWDZ(wk.blad == BladKontraktu::Brak);
    SPRAWDZ(kopia.jadro_baza_fizyczna == u.pa_poczatek && kopia.jadro_baza_fizyczna != kopia.jadro_baza_wirtualna);
    SPRAWDZ(kopia.jadro_baza_wirtualna == g_symbole.kernel_start && kopia.jadro_rozmiar == g_symbole.kernel_end - g_symbole.kernel_start);
    SPRAWDZ(kopia.wersja == 1 && kopia.rozmiar == 2408 && kopia.zrodlo == KP::ZRODLO_NATYWNE_64 && kopia.cr3_rozruchu == r.cr3);
    SPRAWDZ(kopia.informacje_adres == r.informacje_pa && kopia.mapa_adres == r.informacje_pa + r.informacje.przes_mapy);

    // Adapter MB2 jadra jako NIEZALEZNY parser naszego MBI (tagi 3, 6, 8, 21 i koniec), tlumaczenie przez tablice.
    g_cr3 = r.cr3;
    KP::KontraktV1 m{};
    const KP::Blad ba = KP::zbuduj_z_multiboot2(r.informacje_pa, g_symbole, r.cr3, dostep_pmm, tlumacz_tablicami, &m);
    if (ba != KP::Blad::OK) std::printf("  adapter MB2: %s\n", KP::opis_bledu(ba));
    SPRAWDZ(ba == KP::Blad::OK && m.jadro_baza_fizyczna == u.pa_poczatek && m.mapa_rozmiar == r.informacje.rozmiar_mapy);
    uint32_t mod_a = 0, fb_a = 0;
    for (uint32_t i = 0; i < m.liczba_zakresow; ++i) {
        const KP::Zakres& z = m.zakresy[i];
        if (z.rodzaj == KP::RODZAJ_MODUL) {
            ++mod_a;
            SPRAWDZ(z.poczatek == r.moduly[0].adres && z.dlugosc == r.moduly[0].rozmiar);
        }
        if (z.rodzaj == KP::RODZAJ_FRAMEBUFFER) {
            ++fb_a;
            SPRAWDZ(z.poczatek == FB_PA && z.dlugosc == 1280ULL * 4 * 720);
        }
    }
    SPRAWDZ(mod_a == r.liczba_modulow && fb_a == 1);
    {   // Tag 21 z baza inna niz rzeczywisty PA podkladu - adapter jadra odrzuca (MB2_TAG21_NIEZGODNY).
        uint8_t* mbi = wsk(r.informacje_pa, r.informacje.rozmiar);
        uint32_t off = 8;
        while (off < r.informacje.rozmiar && r32(mbi + off) != 21) off += (r32(mbi + off + 4) + 7) & ~7u;
        SPRAWDZ(off < r.informacje.rozmiar && r32(mbi + off + 8) == u.pa_poczatek);
        const uint32_t dobra = r32(mbi + off + 8), zla = dobra + 0x1000;
        std::memcpy(mbi + off + 8, &zla, 4);
        KP::KontraktV1 m2{};
        SPRAWDZ(KP::zbuduj_z_multiboot2(r.informacje_pa, g_symbole, r.cr3, dostep_pmm, tlumacz_tablicami, &m2) == KP::Blad::MB2_TAG21_NIEZGODNY);
        std::memcpy(mbi + off + 8, &dobra, 4);
    }
    // Zawartosc modulu w pamieci = plik.
    const std::vector<uint8_t> t = tapety_testowe();
    SPRAWDZ(r.liczba_modulow >= 1 && std::memcmp(wsk(r.moduly[0].adres, t.size()), t.data(), t.size()) == 0 &&
            r.moduly[0].odcisk == odcisk_fnv1a64(t.data(), t.size()));

    // Produkcyjny PMM jadra: przyjecie kontraktu natywnego z RSI + inicjalizacja.
    PmmHost::symbole = g_symbole;
    PmmHost::dostep = dostep_pmm;
    PmmHost::tlumacz = tlumacz_tablicami;
    const KP::KontraktV1* kp = PrzyjmijKontraktNatywny(r.kontrakt_pa, r.cr3);
    if (!kp) std::printf("  PMM: %s\n", PmmStatusRozruchu().opis);
    SPRAWDZ(kp != nullptr);
    SPRAWDZ(PrzyjmijKontraktNatywny(r.kontrakt_pa, r.cr3 + 0x1000) == nullptr &&
            PmmStatusRozruchu().kod == uint32_t(KP::Blad::CR3_NIEZGODNY));
    kp = PrzyjmijKontraktNatywny(r.kontrakt_pa, r.cr3);
    SPRAWDZ(kp && InicjalizujPMMZKontraktem(kp, sizeof(*kp)));
    if (kp) {
        const RaportR2& rr = *s.raport;
        auto zajete = [](uint64_t a, uint64_t n) { for (uint64_t x = a & ~0xFFFULL; x < a + n; x += 4096) if (CzyRamkaWolna(x)) return false; return true; };
        SPRAWDZ(zajete(u.pa_poczatek, ObrazJadra::rozmiar_obrazu(u)));          // obraz (RAM typu 1, rezerwacja kontraktem)
        SPRAWDZ(zajete(rr.pula_pa, 64 * 4096) && zajete(rr.stos_pa, 4 * 4096) && zajete(rr.kod_pa, 4096));
        SPRAWDZ(zajete(r.kontrakt_pa, 4096) && zajete(r.deskryptory_pa, 4096) && zajete(r.idt_pa, 4096) && zajete(r.ist_pa, 6 * 4096));
        SPRAWDZ(zajete(r.informacje_pa, r.informacje.rozmiar) && zajete(r.moduly[0].adres, r.moduly[0].rozmiar));
        SPRAWDZ(zajete(NVS_PA, 0x10000) && zajete(0x800000, 0x100000) && zajete(RT_PA, 0x10000) && zajete(ACPI_PA, 0x10000));
        SPRAWDZ(zajete(0x200000, 0x1000));                                       // cien okna VA (R1A)
        SPRAWDZ(CzyRamkaWolna(0x2000000));                                       // zwykly RAM
        SPRAWDZ(CzyRamkaWolna(BS_PA + 0x10000));                                  // BootServicesData: wolne PO EBS
        SPRAWDZ(CzyRamkaWolna(r.bufor_mapy_pa) && CzyRamkaWolna(r.obszar_pa));    // bufory BRB nieprzekazane: wolne po EBS
        uint64_t blad = 0;
        SPRAWDZ(PmmZasobyRozruchuTozsamosciowe(&blad));
    }
    PmmHost::dostep = nullptr;
    PmmHost::tlumacz = nullptr;

    // ---- Mutacje kontraktu w stronie kontraktu (przywracane) - kod jadra musi odrzucic ----
    auto* k = reinterpret_cast<KP::KontraktV1*>(wsk(r.kontrakt_pa, sizeof(KP::KontraktV1)));
    const KP::KontraktV1 dobry = *k;
    auto mut = [&](std::function<void(KP::KontraktV1&)> f, const char* opis) {
        *k = dobry;
        f(*k);
        KP::KontraktV1 c{};
        const WynikKontraktu w = weryfikuj_kontrakt_jadrem(r.kontrakt_pa, r.cr3, ocz, dk, &c);
        if (w.blad == BladKontraktu::Brak) std::printf("  mutacja kontraktu '%s' przepuszczona\n", opis);
        SPRAWDZ(w.blad != BladKontraktu::Brak);
    };
    mut([](KP::KontraktV1& c) { c.jadro_baza_fizyczna += 0x1000; }, "baza fizyczna +4K");
    mut([](KP::KontraktV1& c) { c.cr3_rozruchu += 0x1000; }, "CR3");
    mut([](KP::KontraktV1& c) { c.wersja = 2; }, "wersja");
    mut([](KP::KontraktV1& c) { c.rozmiar = 2400; }, "rozmiar");
    mut([](KP::KontraktV1& c) { c.zrodlo = KP::ZRODLO_MB2_ZGODNOSC; c.flagi |= KP::FLAGA_TOZSAMOSC_4GIB_PRZED_VMM; }, "zrodlo MB2");
    mut([](KP::KontraktV1& c) { c.segmenty[1].uprawnienia |= ObrazJadra::ZAPIS; }, "W na .text");
    mut([&](KP::KontraktV1& c) { for (uint32_t i = 0; i < c.liczba_zakresow; ++i) if (c.zakresy[i].poczatek == r.kontrakt_pa) c.zakresy[i].rodzaj = KP::RODZAJ_MODUL, c.zakresy[i].czas_zycia = KP::ZYCIE_DO_ZWOLNIENIA_PRZEZ_KONSUMENTA; }, "kontrakt poza INFORMACJE/ODZYSKIWALNY");
    mut([&](KP::KontraktV1& c) { for (uint32_t i = 0; i < c.liczba_zakresow; ++i) if (c.zakresy[i].rodzaj == KP::RODZAJ_TABLICE_STRON_ROZRUCHU) c.zakresy[i].poczatek += 0x1000 * 63, c.zakresy[i].dlugosc = 0x1000; }, "tablice nieopisane");
    // Korzen CR3 opisany (kontrola jadra CR3_NIEOPISANY przechodzi), ale PDPT/PD/PT poza zakresem TABLICE: odrzuca
    // dopiero tlumacz (regula pmm.cpp: ramka tablicy czytelna tylko w zakresie TABLICE_STRON_ROZRUCHU).
    mut([&](KP::KontraktV1& c) { for (uint32_t i = 0; i < c.liczba_zakresow; ++i) if (c.zakresy[i].rodzaj == KP::RODZAJ_TABLICE_STRON_ROZRUCHU) c.zakresy[i].poczatek = c.cr3_rozruchu & ~0xFFFULL, c.zakresy[i].dlugosc = 0x1000; }, "tylko korzen CR3 w TABLICE");
    mut([&](KP::KontraktV1& c) { c.zakresy[c.liczba_zakresow] = c.zakresy[2]; ++c.liczba_zakresow; }, "duplikat wlasnosci");
    mut([&](KP::KontraktV1& c) { c.zakresy[c.liczba_zakresow++] = KP::Zakres{0x200000, 0x1000, KP::RODZAJ_MODUL, KP::ZYCIE_DO_ZWOLNIENIA_PRZEZ_KONSUMENTA, KP::ZAKRES_DOSTEP_TOZSAMOSCIOWY, 0}; }, "modul w cieniu okna VA");
    mut([&](KP::KontraktV1& c) { c.zakresy[c.liczba_zakresow++] = KP::Zakres{NVS_PA, 0x1000, KP::RODZAJ_ODZYSKIWALNY_ROZRUCHU, KP::ZYCIE_DO_PRZELACZENIA_CR3, 0, 0}; }, "odzyskiwalny na NVS");
    mut([&](KP::KontraktV1& c) { c.mapa_rozmiar += 24; }, "rozmiar mapy");
    *k = dobry;

    // ---- Wlasnosc KAZDEGO poziomu tablic (PDPT, PD, PT): zakres TABLICE rozciety tak, ze wylacza dokladnie jedna
    // ramke uzywana przy tlumaczeniu bazy VA jadra. Weryfikator musi odrzucic BEZ odczytu tej ramki. Kontrola
    // pozytywna: wylaczenie nieuzywanej ostatniej ramki puli - kontrakt przyjety (rozciecie samo w sobie poprawne).
    {
        struct Rejestrator { uint64_t zakazana; bool czytano; };
        static Rejestrator rej{};
        const DostepKontraktu dk_rej{[](void* kx, uint64_t pa, uint64_t n) -> const uint8_t* {
            auto* q = static_cast<Rejestrator*>(kx);
            if (q->zakazana && pa < q->zakazana + 4096 && q->zakazana < pa + n) q->czytano = true;
            return wsk(pa, n);
        }, &rej};
        const uint64_t pula = s.raport->pula_pa, pula_k = pula + R2_RAMKI_PULI * 4096;
        uint64_t ramki[4] = {};   // [0]=PML4 (korzen) ... [3]=PT
        uint64_t ramka_t = r.cr3 & 0x000FFFFFFFFFF000ULL;
        for (int poziom = 4; poziom >= 1; --poziom) {
            ramki[4 - poziom] = ramka_t;
            uint64_t e = 0;
            std::memcpy(&e, wsk(ramka_t + 8 * ((g_symbole.kernel_start >> (12 + 9 * (poziom - 1))) & 511), 8), 8);
            SPRAWDZ((e & 1) && !(poziom > 1 && (e & 0x80)));   // BRB buduje wylacznie strony 4 KiB
            ramka_t = e & 0x000FFFFFFFFFF000ULL;
        }
        auto rozetnij = [&](uint64_t wyl) {
            *k = dobry;
            for (uint32_t i = 0; i < k->liczba_zakresow; ++i) {
                KP::Zakres& z = k->zakresy[i];
                if (z.rodzaj != KP::RODZAJ_TABLICE_STRON_ROZRUCHU) continue;
                const KP::Zakres wzor = z;
                z.poczatek = pula;
                z.dlugosc = wyl - pula;
                if (wyl + 4096 < pula_k) {
                    KP::Zakres d2 = wzor;
                    d2.poczatek = wyl + 4096;
                    d2.dlugosc = pula_k - (wyl + 4096);
                    k->zakresy[k->liczba_zakresow++] = d2;
                }
                break;
            }
            rej = Rejestrator{wyl, false};
            KP::KontraktV1 c{};
            const WynikKontraktu w = weryfikuj_kontrakt_jadrem(r.kontrakt_pa, r.cr3, ocz, dk_rej, &c);
            rej.zakazana = 0;
            return w;
        };
        const char* nazwy[4] = {"PML4", "PDPT", "PD", "PT"};
        std::printf("  ramki tablic VA jadra: PML4 0x%llx PDPT 0x%llx PD 0x%llx PT 0x%llx (pula 0x%llx)\n",
                    (unsigned long long)ramki[0], (unsigned long long)ramki[1], (unsigned long long)ramki[2],
                    (unsigned long long)ramki[3], (unsigned long long)pula);
        for (int poz = 1; poz < 4; ++poz) {
            // Kazdy nizszy poziom w puli, rozny od korzenia i nie na jej poczatku (inaczej rozciecie niemozliwe).
            SPRAWDZ(ramki[poz] > pula && ramki[poz] < pula_k && ramki[poz] != ramki[0]);
            if (ramki[poz] <= pula) continue;
            const WynikKontraktu w = rozetnij(ramki[poz]);
            if (w.blad == BladKontraktu::Brak || rej.czytano)
                std::printf("  %s poza TABLICE: blad=%s czytano=%d\n", nazwy[poz], opis_bledu_kontraktu(w.blad), int(rej.czytano));
            SPRAWDZ(w.blad != BladKontraktu::Brak);
            SPRAWDZ(!rej.czytano);
        }
        const uint64_t nieuzywana = pula_k - 4096;
        SPRAWDZ(nieuzywana != ramki[0] && nieuzywana != ramki[1] && nieuzywana != ramki[2] && nieuzywana != ramki[3]);
        const WynikKontraktu wk2 = rozetnij(nieuzywana);
        if (wk2.blad != BladKontraktu::Brak) std::printf("  kontrola rozciecia: %s / %s\n", opis_bledu_kontraktu(wk2.blad), KP::opis_bledu(wk2.blad_jadra));
        SPRAWDZ(wk2.blad == BladKontraktu::Brak);
        // PS w PML4E (bit zarezerwowany): tlumacz nie traktuje wpisu jako wskaznika tablicy.
        *k = dobry;
        uint64_t* pml4e = reinterpret_cast<uint64_t*>(wsk(ramki[0] + 8 * ((g_symbole.kernel_start >> 39) & 511), 8));
        const uint64_t stary = *pml4e;
        *pml4e = stary | 0x80;
        KP::KontraktV1 c{};
        SPRAWDZ(weryfikuj_kontrakt_jadrem(r.kontrakt_pa, r.cr3, ocz, dk, &c).blad != BladKontraktu::Brak);
        *pml4e = stary;

        // ---- straznik_zmapowany (kontrola stron straznika IST) NIEZALEZNIE od weryfikatora R2: rejestrator
        // dostepu fizycznego dowodzi, ze ramka spoza deklarowanej puli nie jest czytana (wynik fail-closed). ----
        struct RejFiz { uint64_t zakazana; bool czytano; uint32_t odczyty; };
        static RejFiz rf{};
        const DostepFizyczny df{[](void* kx, uint64_t pa, uint64_t n) -> uint8_t* {
            auto* q = static_cast<RejFiz*>(kx);
            ++q->odczyty;
            if (q->zakazana && pa < q->zakazana + 4096 && q->zakazana < pa + n) q->czytano = true;
            return wsk(pa, n);
        }, &rf};
        const uint64_t straznik = r.ist_pa;                    // strona 0 obszaru IST = straznik (niemapowany)
        const uint64_t stos_ist = r.ist_pa + 0x1000;           // strona 1 = stos IST (zmapowany RW)
        rf = RejFiz{0, false, 0};
        SPRAWDZ(!straznik_zmapowany(df, r.cr3, pula, pula_k - pula, straznik));           // poprawna pula: niemapowany
        SPRAWDZ(rf.odczyty >= 1 && rf.odczyty <= 4);
        rf = RejFiz{0, false, 0};
        SPRAWDZ(straznik_zmapowany(df, r.cr3, pula, pula_k - pula, stos_ist));            // kontrola pozytywna
        // Pula zadeklarowana jako sam korzen: PDPT poza pula -> "zmapowany" bez odczytu PDPT.
        uint64_t pdpt_ist = 0;
        {
            uint64_t e = 0;
            std::memcpy(&e, wsk(ramki[0] + 8 * ((straznik >> 39) & 511), 8), 8);
            pdpt_ist = e & 0x000FFFFFFFFFF000ULL;
        }
        SPRAWDZ(pdpt_ist != 0 && pdpt_ist != ramki[0]);
        rf = RejFiz{pdpt_ist, false, 0};
        SPRAWDZ(straznik_zmapowany(df, r.cr3, ramki[0], 4096, straznik));
        SPRAWDZ(!rf.czytano && rf.odczyty == 1);                                         // tylko korzen
        // CR3 poza pula: zero odczytow.
        rf = RejFiz{ramki[0], false, 0};
        SPRAWDZ(straznik_zmapowany(df, r.cr3, pula + 4096, pula_k - pula - 4096, straznik));
        SPRAWDZ(!rf.czytano && rf.odczyty == 0);
        // Pula pusta: zero odczytow (granica: t - pula_pa >= 0 nigdy nie przechodzi).
        rf = RejFiz{0, false, 0};
        SPRAWDZ(straznik_zmapowany(df, r.cr3, pula, 0, straznik) && rf.odczyty == 0);
    }
    *k = dobry;

    // ---- Mapowanie kontraktu (niezalezny weryfikator tablic) ----
    const OczekiwaniaTablic baza_o{s.plan_p, u.va_poczatek, u.pa_poczatek, ObrazJadra::rozmiar_obrazu(u), s.meta->wejscie64,
                                   nullptr, 0, s.raport->pula_pa, 64, r.cr3, r.kontrakt_pa, sizeof(KP::KontraktV1), 39, true};
    (void)baza_o;
    const DostepTablic dt{[](void*, uint64_t pa) -> const uint64_t* { return reinterpret_cast<const uint64_t*>(wsk(pa, 4096)); }, nullptr};
    // Odtworzenie listy zasobow tozsamosciowych 4B (jak faza_4b.cpp, niezaleznie wyliczone z raportu).
    std::vector<ZasobTozsamosciowy> zt = {
        {s.raport->kod_pa, 4096, ZASOB_KOD_PRZEJSCIA}, {s.raport->stos_pa, 4 * 4096, ZASOB_STOS},
        {r.informacje_pa, 16 * 4096, ZASOB_TYLKO_ODCZYT}, {r.kontrakt_pa, 4096, ZASOB_TYLKO_ODCZYT},
        {r.deskryptory_pa, 4096, ZASOB_DANE}, {r.idt_pa, 4096, ZASOB_TYLKO_ODCZYT},
        {r.ist_pa + 0x1000, 4096, ZASOB_STOS}, {r.ist_pa + 0x3000, 4096, ZASOB_STOS}, {r.ist_pa + 0x5000, 4096, ZASOB_STOS}};
    for (uint32_t i = 0; i < r.liczba_modulow; ++i) zt.push_back({r.moduly[i].adres, r.moduly[i].strony * 4096, ZASOB_TYLKO_ODCZYT});
    OczekiwaniaTablic o = baza_o;
    o.zasoby = zt.data();
    o.liczba_zasobow = uint32_t(zt.size());
    RaportTablic rt{};
    SPRAWDZ(weryfikuj_tablice_przejscia(o, dt, &rt) == BladTablic::Brak);
    o.kontrakt_pa = r.informacje_pa + 15 * 4096 + 0xC00;   // kontrakt przecina strone niezmapowana za MBI
    SPRAWDZ(weryfikuj_tablice_przejscia(o, dt, &rt) == BladTablic::KontraktNiedostepny);
    o.kontrakt_pa = s.raport->stos_pa;                      // RW - nie R+NX
    SPRAWDZ(weryfikuj_tablice_przejscia(o, dt, &rt) == BladTablic::KontraktNiedostepny);
    o.kontrakt_pa = r.ist_pa;                               // strona straznika
    SPRAWDZ(weryfikuj_tablice_przejscia(o, dt, &rt) == BladTablic::KontraktNiedostepny);
    o = baza_o; o.zasoby = zt.data(); o.liczba_zasobow = uint32_t(zt.size()) - 1;   // modul pominiety w oczekiwaniach
    SPRAWDZ(weryfikuj_tablice_przejscia(o, dt, &rt) == BladTablic::MapowanieNieoczekiwane);
    {   // Strona straznika IST zmapowana -> wykryte jako nieoczekiwane mapowanie.
        uint64_t* pt = nullptr;
        uint64_t tt = r.cr3;
        for (int poziom = 4; poziom >= 2; --poziom) {
            uint64_t e; std::memcpy(&e, wsk(tt, 4096) + 8 * ((r.ist_pa >> (12 + 9 * (poziom - 1))) & 511), 8);
            tt = e & 0x000FFFFFFFFFF000ULL;
        }
        pt = reinterpret_cast<uint64_t*>(wsk(tt, 4096)) + ((r.ist_pa >> 12) & 511);
        const uint64_t stary = *pt;
        *pt = r.ist_pa | 1 | (1ULL << 63);
        o = baza_o; o.zasoby = zt.data(); o.liczba_zasobow = uint32_t(zt.size());
        SPRAWDZ(weryfikuj_tablice_przejscia(o, dt, &rt) == BladTablic::MapowanieNieoczekiwane);
        *pt = stary;
    }

    // ---- H. Finalizacja na kopiach (MBI, kontrakt) z wariantami mapy firmware ----
    std::printf("[4B] H: finalizacja mapy (bez alokacji, bez EBS)\n");
    std::vector<uint8_t> mbi(16 * 4096);
    std::memcpy(mbi.data(), wsk(r.informacje_pa, mbi.size()), mbi.size());
    KP::KontraktV1 kk = dobry;
    std::vector<ZakresNormalizowany> robocze(512);
    std::vector<uint8_t> fwbuf(64 * 1024);
    std::vector<ZakresWlasny> przej = {{u.pa_poczatek, ObrazJadra::rozmiar_obrazu(u)}, {r.informacje_pa, 16 * 4096},
                                       {r.kontrakt_pa, 4096}, {s.raport->pula_pa, 64 * 4096}};
    auto nowa = [&](uint64_t poj_fw = 64 * 1024, uint32_t poj_mbi = 16 * 4096) {
        Finalizacja f{};
        f.bufor_firmware = fwbuf.data();
        f.pojemnosc_firmware = poj_fw;
        f.mapa.zakresy = robocze.data();
        f.mapa.pojemnosc = 512;
        f.mbi = mbi.data();
        f.pojemnosc_mbi = poj_mbi;
        f.uklad = r.informacje;
        f.kontrakt = &kk;
        f.przejmowane = przej.data();
        f.liczba_przejmowanych = uint32_t(przej.size());
        f.krok_planowany = 48;
        return f;
    };
    auto wpisz = [&](const std::vector<Desk>& d, uint64_t krok = 48) {
        const std::vector<uint8_t> b = mapa_bajty(d, krok);
        std::memcpy(fwbuf.data(), b.data(), std::min(b.size(), fwbuf.size()));
        return uint64_t(b.size());
    };
    const std::vector<Desk> teraz = deskryptory();
    {
        Finalizacja f = nowa();
        const uint64_t n = wpisz(teraz);
        SPRAWDZ(finalizuj_mape(&f, n, 48, 1, 100, false) == BladFinalizacji::Brak && f.stan == StanMapy::Migawka);
        SPRAWDZ(!pakiet_gotowy_do_przekazania(f, 100));
        SPRAWDZ(KP::waliduj(&kk, sizeof(kk), &ocz, nullptr) == KP::Blad::OK);
        SPRAWDZ(finalizuj_mape(&f, n, 48, 1, 101, true) == BladFinalizacji::Brak && f.stan == StanMapy::KoncowaPoEbs);
        SPRAWDZ(pakiet_gotowy_do_przekazania(f, 101) && !pakiet_gotowy_do_przekazania(f, 100));   // klucz musi pasowac
        // Nowa proba z bledem uniewaznia stan koncowy.
        SPRAWDZ(finalizuj_mape(&f, n, 48, 2, 102, true) == BladFinalizacji::Walidacja && f.stan == StanMapy::Brak &&
                !pakiet_gotowy_do_przekazania(f, 102) && !pakiet_gotowy_do_przekazania(f, 101));
        SPRAWDZ(finalizuj_mape(&f, n, 48, 1, 103, false) == BladFinalizacji::Brak);   // proba 4
        SPRAWDZ(finalizuj_mape(&f, n, 48, 1, 104, false) == BladFinalizacji::ZaDuzoProb && f.stan == StanMapy::Brak);
    }
    {   // Dodatkowe deskryptory (firmware podzielil zakres) i inny krok: przebudowa, rozmiary zaktualizowane spojnie.
        std::vector<Desk> d = teraz;
        d.push_back({4, 0x200000000ULL, 0x10, 0});
        d.push_back({10, 0x200010000ULL, 0x10, 0});
        Finalizacja f = nowa();
        f.krok_planowany = 48;
        const uint64_t n = wpisz(d, 56);
        SPRAWDZ(finalizuj_mape(&f, n, 56, 1, 7, false) == BladFinalizacji::Brak);
        SPRAWDZ(kk.mapa_rozmiar == f.uklad.rozmiar_mapy && kk.informacje_rozmiar == f.uklad.rozmiar && f.uklad.rozmiar > r.informacje.rozmiar);
        SPRAWDZ(r32(mbi.data()) == f.uklad.rozmiar && KP::waliduj(&kk, sizeof(kk), &ocz, nullptr) == KP::Blad::OK);
        SPRAWDZ(finalizuj_mape(&f, n, 32, 1, 8, false) == BladFinalizacji::KrokZmieniony);
    }
    {   // Zmiana wlasnosci: deskryptor obrazu zamieniony na BootServicesData; NVS nachodzacy na MBI.
        std::vector<Desk> d = teraz;
        for (auto& x : d) if (x.pa <= u.pa_poczatek && u.pa_poczatek < x.pa + x.strony * 4096) x.typ = 4;
        Finalizacja f = nowa();
        SPRAWDZ(finalizuj_mape(&f, wpisz(d), 48, 1, 9, false) == BladFinalizacji::NowyZakresChroniony);
        d = teraz;
        for (auto& x : d) if (x.pa <= r.informacje_pa && r.informacje_pa < x.pa + x.strony * 4096) x.typ = 10;
        Finalizacja f2 = nowa();
        SPRAWDZ(finalizuj_mape(&f2, wpisz(d), 48, 1, 10, false) == BladFinalizacji::NakladanieNaNvs);
    }
    {   // Pojemnosci: bufor firmware i MBI. Blad = MBI i kontrakt BEZ ZMIAN (brak stanu czesciowego).
        Finalizacja f = nowa(1024);
        SPRAWDZ(finalizuj_mape(&f, wpisz(teraz), 48, 1, 11, false) == BladFinalizacji::PojemnoscFirmware);
        const std::vector<uint8_t> mbi_przed = mbi;
        const KP::KontraktV1 k_przed = kk;
        Finalizacja f2 = nowa(64 * 1024, r.informacje.przes_mapy + 64);
        SPRAWDZ(finalizuj_mape(&f2, wpisz(teraz), 48, 1, 12, false) == BladFinalizacji::PojemnoscInformacji);
        SPRAWDZ(mbi == mbi_przed && std::memcmp(&kk, &k_przed, sizeof(kk)) == 0 && f2.stan == StanMapy::Brak);
        // Mapa z 128 zakresami RAM < 4 GiB (limit PMM): odmowa przed zapisem, bez stanu czesciowego.
        std::vector<Desk> d = teraz;
        for (int i = 0; i < 130; ++i) { d.push_back({7, 0x50000000ULL + i * 0x20000ULL, 0x10, 0});
                                        d.push_back({0, 0x50010000ULL + i * 0x20000ULL, 0x10, 0}); }
        Finalizacja f3 = nowa();
        const BladFinalizacji b3 = finalizuj_mape(&f3, wpisz(d), 48, 1, 13, false);
        SPRAWDZ(b3 == BladFinalizacji::PojemnoscInformacji || b3 == BladFinalizacji::Walidacja);
        SPRAWDZ(mbi == mbi_przed && std::memcmp(&kk, &k_przed, sizeof(kk)) == 0 && f3.stan == StanMapy::Brak);
        // Kontrakt odrzucany przez walidator jadra: finalizacja odmawia, MBI i kontrakt bez zmian.
        kk.flagi |= 0x80;   // nieznana flaga
        const KP::KontraktV1 k_zly = kk;
        Finalizacja f4 = nowa();
        SPRAWDZ(finalizuj_mape(&f4, wpisz(teraz), 48, 1, 14, false) == BladFinalizacji::Kontrakt && f4.stan == StanMapy::Brak);
        SPRAWDZ(mbi == mbi_przed && std::memcmp(&kk, &k_zly, sizeof(kk)) == 0);
        kk = k_przed;
    }
    {   // Plan pojemnosci.
        const PlanPojemnosci p1 = planuj_pojemnosc(10, 48), p2 = planuj_pojemnosc(200, 48);
        SPRAWDZ(p1.zakresy == 74 && p1.bajty_firmware == 74 * 48 && p2.zakresy == 400 && p2.maks_tag_mapy == 16 + 400 * 24);
    }
}

void test_e2e() {
    std::printf("[4B] F: transakcja R2 + 4B na symulowanym UEFI (jadro R1B)\n");
    {   // Sukces + kontrole kodem jadra/PMM/finalizacja (na zywych zasobach).
        Firmware fw;
        przygotuj(fw);
        bool kontrole = false;
        const Wynik w = uruchom(fw, [&](const StanR2& s, const RaportF4b& r) { kontrole = true; kontrole_jadra(s, r); });
        if (w.r2.blad != BladR2::Brak) std::printf("%s\n", w.log.substr(w.log.size() > 3000 ? w.log.size() - 3000 : 0).c_str());
        if (w.r2.blad != BladR2::Brak) std::printf("  blad R2=%s 4B=%s (%u) adres=%llx\n", opis_bledu_r2(w.r2.blad), opis_bledu_f4b(w.r4.blad),
                                                  unsigned(w.r4.blad), (unsigned long long)w.r4.adres_bledu);
        SPRAWDZ(w.s == EFI_SUCCESS && w.r2.blad == BladR2::Brak && w.r4.blad == BladF4b::Brak && w.r4.etap == EtapF4b::Gotowe && kontrole);
        SPRAWDZ(w.r4.stan_mapy == StanMapy::Migawka && !w.r4.gotowy_do_przekazania && w.r4.proby_finalizacji == 1);
        SPRAWDZ(w.r4.tryb_zmieniony && w.r4.tryb_przywrocony && fw.set_mode == (std::vector<uint32_t>{2, 0}) && fw.mode.Mode == 0);
        SPRAWDZ(w.r4.framebuffer.szerokosc == 1280 && w.r4.framebuffer.pitch == 5120 && w.r4.framebuffer.adres == FB_PA);
        SPRAWDZ(w.r4.acpi.adres == RSDP_PA && w.r4.acpi.rewizja == 2 && w.r4.tablica_systemowa == ST_PA);
        SPRAWDZ(w.r4.liczba_modulow == 1 && w.r4.moduly_pominiete == 1);
        SPRAWDZ(czysto(fw) && w.r2.wlasne_po_sprzataniu == 0 && w.r2.bledy_sprzatania == 0);
        SPRAWDZ(tylko_wlasne_zapisy(fw));
        SPRAWDZ(w.log.find("[BRB] 4B: pakiet przekazania przygotowany i zweryfikowany") != std::string::npos);
        SPRAWDZ(w.log.find("MIGAWKA") != std::string::npos);
        // Pelne wycofanie przy odmowie KAZDEGO kolejnego przydzialu (R2 i 4B, wlacznie z modulami).
        const int przydzialy = fw.przydzialy_max;
        int sprawdzone = 0;
        for (int i = 0; i < przydzialy; ++i) {
            Firmware f2;
            przygotuj(f2);
            f2.blad_przydzialu = i;
            const Wynik w2 = uruchom(f2);
            SPRAWDZ(w2.r2.blad != BladR2::Brak && EFI_ERROR(w2.s));
            SPRAWDZ(czysto(f2) && w2.r2.wlasne_po_sprzataniu == 0 && f2.set_mode.size() % 2 == 0 && f2.mode.Mode == 0);
            SPRAWDZ(tylko_wlasne_zapisy(f2));
            ++sprawdzone;
        }
        std::printf("  odmowa przydzialu nr 0..%d: %d przebiegow, kazdy wycofany\n", przydzialy - 1, sprawdzone);
        SPRAWDZ(przydzialy >= 12);
    }
    auto scenariusz = [](const char* opis, std::function<void(Firmware&)> ust, BladF4b ocz, std::function<bool(const Wynik&)> dod = nullptr) {
        Firmware fw;
        przygotuj(fw);
        ust(fw);
        const uint32_t tryb_poczatkowy = fw.mode.Mode;
        const Wynik w = uruchom(fw);
        const bool ok = w.r4.blad == ocz && (ocz == BladF4b::Brak ? w.r2.blad == BladR2::Brak : w.r2.blad == BladR2::Kontynuacja);
        if (!ok) std::printf("  scenariusz '%s': R2=%s 4B=%s\n", opis, opis_bledu_r2(w.r2.blad), opis_bledu_f4b(w.r4.blad));
        SPRAWDZ(ok);
        SPRAWDZ(czysto(fw) && (fw.mode.Mode == tryb_poczatkowy || ocz == BladF4b::PrzywrocenieTrybu));
        SPRAWDZ(tylko_wlasne_zapisy(fw));
        if (dod) SPRAWDZ(dod(w));
    };
    scenariusz("brak GOP", [](Firmware& f) { f.bez_gop = true; }, BladF4b::Grafika);
    scenariusz("QueryMode blad", [](Firmware& f) { f.query_blad = true; }, BladF4b::Grafika);
    scenariusz("tylko XBGR", [](Firmware& f) { for (auto& t : f.tryby) t.PixelFormat = 0; ustaw_tryb_modelu(0); }, BladF4b::Grafika,
               [](const Wynik& w) { return w.r4.blad_grafiki == BladGrafiki::FormatXbgr; });
    scenariusz("PixelBltOnly", [](Firmware& f) { for (auto& t : f.tryby) t.PixelFormat = 3; ustaw_tryb_modelu(0); }, BladF4b::Grafika);
    scenariusz("SetMode blad", [](Firmware& f) { f.set_mode_blad_od = 0; }, BladF4b::Grafika);
    scenariusz("przywrocenie trybu nieudane", [](Firmware& f) { f.set_mode_blad_od = 1; }, BladF4b::PrzywrocenieTrybu,
               [](const Wynik& w) { return !w.r4.tryb_przywrocony; });
    scenariusz("tryb biezacy 1280x720 - bez SetMode", [](Firmware&) { ustaw_tryb_modelu(2); }, BladF4b::Brak,
               [](const Wynik& w) { return !w.r4.tryb_zmieniony; });
    scenariusz("brak wymaganego modulu", [](Firmware& f) { f.pliki.clear(); }, BladF4b::Modul,
               [](const Wynik& w) { return w.r4.blad_modulu == BladModulu::BrakWymaganego; });
    scenariusz("modul opcjonalny obecny", [](Firmware& f) { f.pliki[u"\\boot\\test8k.bmp"] = std::vector<uint8_t>(8192, 0x42); }, BladF4b::Brak,
               [](const Wynik& w) { return w.r4.liczba_modulow == 2 && w.r4.moduly_pominiete == 0; });
    scenariusz("zly naglowek tapety.pak", [](Firmware& f) { f.pliki[u"\\boot\\tapety.pak"][4] = '9'; }, BladF4b::Modul,
               [](const Wynik& w) { return w.r4.blad_modulu == BladModulu::MagicNiepoprawny; });
    scenariusz("pusty modul", [](Firmware& f) { f.pliki[u"\\boot\\tapety.pak"].clear(); }, BladF4b::Modul);
    scenariusz("odczyty czesciowe 4 KiB", [](Firmware& f) { f.porcja = 4096; }, BladF4b::Brak);
    scenariusz("blad odczytu", [](Firmware& f) { f.blad_odczytu = true; }, BladF4b::Modul);
    scenariusz("plik dluzszy niz metadane", [](Firmware& f) { f.dopisz_bajty = 16; }, BladF4b::Modul);
    scenariusz("brak tablicy ACPI", [](Firmware& f) { f.st->NumberOfTableEntries = 0; }, BladF4b::Acpi);
    scenariusz("RSDP zla suma", [](Firmware&) { *wsk(RSDP_PA + 9, 1) ^= 1; }, BladF4b::Acpi);
    scenariusz("krok deskryptora 64", [](Firmware& f) { f.krok = 64; }, BladF4b::Brak);
    scenariusz("FreePool zglasza blad", [](Firmware& f) { f.blad_free_pool = 100; }, BladF4b::Brak);
    scenariusz("tablica systemowa poza pamiecia runtime - bez tagu 12", [](Firmware& f) { f.st_poza_runtime = true; }, BladF4b::Brak,
               [](const Wynik& w) { return w.r4.tablica_systemowa == 0 && w.log.find("tag 12 NIE publikowany") != std::string::npos; });
    scenariusz("tablica konfiguracji 5000 wpisow", [](Firmware& f) { f.st->NumberOfTableEntries = 5000; }, BladF4b::Acpi,
               [](const Wynik& w) { return w.r4.blad_acpi == BladAcpi::ZaDuzoWpisow; });
    scenariusz("wskaznik tablicy konfiguracji poza opisana pamiecia", [](Firmware& f) { f.st->ConfigurationTable = reinterpret_cast<VOID*>(0xA0000); }, BladF4b::Acpi);
    {   // Profil minimalny: brak tapety.pak nie jest bledem.
        Firmware fw;
        przygotuj(fw);
        fw.pliki.clear();
        const Wynik w = uruchom(fw, nullptr, MODULY_MINIMALNE, LICZBA_MODULOW_MINIMALNYCH);
        SPRAWDZ(w.r2.blad == BladR2::Brak && w.r4.blad == BladF4b::Brak && w.r4.liczba_modulow == 0 && w.r4.moduly_pominiete == 2);
        SPRAWDZ(czysto(fw) && tylko_wlasne_zapisy(fw));
    }
    {   // Pelny rejestr: przydzial nie moze zostac zarejestrowany -> natychmiastowe FreePages, brak sladu.
        Firmware fw;
        przygotuj(fw);
        RejestrZasobow rej;
        rejestr_inicjalizuj(&rej);
        for (uint32_t i = 0; i < REJESTR_MAKS; ++i)
            SPRAWDZ(rejestr_dodaj(&rej, 0x10000000ULL + i * 0x1000ULL, 1, RodzajZasobu::ObrazBrb, true, nullptr) == BladRejestru::Brak);
        Uart uart;
        LogSzeregowy l;
        l.inicjalizuj(PortyWeWy{Uart::czytaj, Uart::zapisz, &uart});
        uint64_t a = 0;
        bool kol = false;
        const EFI_STATUS s = przydziel_zasob(&fw.bs, &rej, EfiLoaderData, 4, RodzajZasobu::KontraktNatywny, &a, l, &kol);
        SPRAWDZ(s == EFI_ABORTED && kol && a == 0 && fw.przydzialy.empty() && fw.historia.size() == 1 && rej.liczba == REJESTR_MAKS);
        SPRAWDZ(rejestr_wlasne(rej) == 0);
        // Maksymalne zapotrzebowanie 4B: 7 (R2) + 6 (4B) + 8 modulow + framebuffer = 22 <= 32 (bez przepelnienia).
        SPRAWDZ(7 + 6 + MODULY_MAKS + 1 <= REJESTR_MAKS);
    }
    {   // FreePages blad w sprzataniu po sukcesie 4B: raport, porzucenie, brak podwojnego zwolnienia.
        Firmware fw;
        przygotuj(fw);
        fw.blad_zwolnienia = 2;
        const Wynik w = uruchom(fw);
        SPRAWDZ(w.r2.blad == BladR2::SprzatanieNieudane && w.r2.bledy_sprzatania == 1 && fw.przydzialy.size() == 1);
        SPRAWDZ(w.r2.wlasne_po_sprzataniu == 0 && fw.pule.empty() && fw.otwarte.empty());
    }
}

// Faza 4C (e2e): R2 + 4B + 4C z rejestratorem uslug.
#include "test_brb_4c_e2e.inc"

void uruchom_czesci(int argc, char** argv) {
    if (argc < 11) {
        std::printf("[4B] F-H: NIE URUCHOMIONO (brak jadra R1B i symboli)\n");
        return;
    }
    g_jadro = wczytaj(argv[1]);
    uint64_t* pola[9] = {&g_symbole.kernel_start, &g_symbole.boot_koniec, &g_symbole.text_start, &g_symbole.text_koniec,
                         &g_symbole.rodata_start, &g_symbole.rodata_koniec, &g_symbole.data_start, &g_symbole.data_koniec,
                         &g_symbole.kernel_end};
    for (int i = 0; i < 9; ++i) *pola[i] = std::strtoull(argv[2 + i], nullptr, 16);
    g_symbole_ok = g_symbole.kernel_start == 0x100000 && g_symbole.kernel_end > g_symbole.kernel_start;
    void* p = mmap(reinterpret_cast<void*>(SYM), SYM_ROZMIAR, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p != reinterpret_cast<void*>(SYM)) {
        std::printf("[4B] F-H: BLAD - mmap symulowanej pamieci pod 0x%llx nieudany\n", (unsigned long long)SYM);
        ++g_bledy;
        return;
    }
    g_sym = static_cast<uint8_t*>(p);
    test_e2e();
    test_e2e_4c();
    munmap(p, SYM_ROZMIAR);
}

}  // namespace e2e

void uruchom_czesci_e2e(int argc, char** argv) { e2e::uruchom_czesci(argc, argv); }
