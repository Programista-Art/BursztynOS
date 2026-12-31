// Faza 6 (T-ISO, tozsamosc nosnika): testy hosta adaptera Block I/O (rozruch/brb/uefi/blok_iso.cpp) z atrapa
// firmware: dwa nosniki z kolidujacymi nazwami jadra, identyfikacja rodzica po sciezce urzadzenia, El Torito,
// MediaId, 512/2048 B, IoAlign, partycja logiczna, alokacja, zakaz zapisu. ASan/UBSan.
// Uzycie: test-brb-blok-iso KATALOG_FIKSTUR
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include "rozruch/brb/uefi/blok_iso.h"

using namespace brb;

static int g_spr = 0, g_bledy = 0;
#define SPRAWDZ(w)                                                                   \
    do {                                                                             \
        ++g_spr;                                                                     \
        if (!(w)) { ++g_bledy; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #w); } \
    } while (0)

struct Nosnik {
    std::vector<uint8_t> d;
    EFI_BLOCK_IO_MEDIA media{};
    EFI_BLOCK_IO_PROTOCOL bio{};
    std::vector<uint8_t> sciezka;     // sciezka urzadzenia (rodzic) z wezlem konca
    int odczyty = 0;
    int zmiana_od = -1;               // od tego odczytu: MediaId zmienia sie (wymiana nosnika)
    bool poza_zakresem = false;
    bool ignoruj_media = false;       // firmware NIE weryfikuje MediaId (adapter musi to zrobic sam)
};

static Nosnik g_nos[2];
static std::vector<uint8_t> g_sciezka_obrazu;     // dziecko (partycja El Torito) nosnika 1
static bool g_zapis = false;
static int g_przydzialy = 0, g_zwolnienia = 0, g_odmowa_przydzialu = 0;
static int g_tryb_locate = 0;                      // 0 = poprawny, 1 = zwroc krotszy prefiks, 2 = blad
static std::set<void*> g_strony;
static const int H_OBRAZ = 100, H_N0 = 200, H_N1 = 201, H_KORZEN = 300;
static EFI_HANDLE uch(int v) { return reinterpret_cast<EFI_HANDLE>(static_cast<uintptr_t>(v)); }

static bool guid_rowne(const EFI_GUID* a, const EFI_GUID& b) { return std::memcmp(a, &b, sizeof(EFI_GUID)) == 0; }
static const EFI_GUID G_DP = EFI_DEVICE_PATH_PROTOCOL_GUID, G_BIO = EFI_BLOCK_IO_PROTOCOL_GUID;

extern "C" EFI_STATUS EFIAPI f_odczyt(EFI_BLOCK_IO_PROTOCOL* t, UINT32 media, EFI_LBA lba, UINTN rozmiar, VOID* buf) {
    Nosnik* n = t == &g_nos[0].bio ? &g_nos[0] : &g_nos[1];
    if (n->zmiana_od >= 0 && n->odczyty >= n->zmiana_od) { n->media.MediaId = 0xBAD; }
    ++n->odczyty;
    if (!n->ignoruj_media && media != n->media.MediaId) return EFI_MEDIA_CHANGED;
    const uint64_t bs = n->media.BlockSize;
    if (rozmiar % bs || lba + rozmiar / bs - 1 > n->media.LastBlock || (lba + 1) * bs > n->d.size()) {
        n->poza_zakresem = true;
        return EFI_INVALID_PARAMETER;
    }
    std::memcpy(buf, n->d.data() + lba * bs, rozmiar);
    return EFI_SUCCESS;
}
extern "C" void EFIAPI f_zapis() { g_zapis = true; }

extern "C" EFI_STATUS EFIAPI f_handle(EFI_HANDLE h, const EFI_GUID* g, VOID** wy) {
    const uintptr_t v = reinterpret_cast<uintptr_t>(h);
    if (guid_rowne(g, G_DP)) {
        if (v == H_OBRAZ) { *wy = g_sciezka_obrazu.data(); return EFI_SUCCESS; }
        if (v == H_N0 || v == H_N1) { *wy = g_nos[v - H_N0].sciezka.data(); return EFI_SUCCESS; }
        if (v == H_KORZEN) { *wy = g_nos[1].sciezka.data(); return EFI_SUCCESS; }
    }
    if (guid_rowne(g, G_BIO) && (v == H_N0 || v == H_N1)) { *wy = &g_nos[v - H_N0].bio; return EFI_SUCCESS; }
    return EFI_UNSUPPORTED;
}

static size_t dl_sciezki(const uint8_t* p) {     // bajty do wezla konca (bez niego)
    size_t o = 0;
    while (!(p[o] == 0x7F && p[o + 1] == 0xFF)) o += size_t(p[o + 2] | (p[o + 3] << 8));
    return o;
}

extern "C" EFI_STATUS EFIAPI f_locate(const EFI_GUID* g, EFI_DEVICE_PATH_PROTOCOL** dp, EFI_HANDLE* h) {
    if (!guid_rowne(g, G_BIO) || g_tryb_locate == 2) return EFI_NOT_FOUND;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(*dp);
    // Najdluzszy prefiks wsrod nosnikow; tryb 1 = "firmware" zwraca krotszy uchwyt (pierwszy wezel) - niedokladny.
    for (int i = 1; i >= 0; --i) {
        const size_t n = dl_sciezki(g_nos[i].sciezka.data());
        if (std::memcmp(p, g_nos[i].sciezka.data(), n) == 0) {
            const size_t ile = g_tryb_locate == 1 ? 6 : n;
            *dp = reinterpret_cast<EFI_DEVICE_PATH_PROTOCOL*>(const_cast<uint8_t*>(p + ile));
            *h = uch(H_N0 + i);
            return EFI_SUCCESS;
        }
    }
    return EFI_NOT_FOUND;
}

extern "C" EFI_STATUS EFIAPI f_alokuj(EFI_ALLOCATE_TYPE, EFI_MEMORY_TYPE, UINTN strony, EFI_PHYSICAL_ADDRESS* a) {
    if (g_odmowa_przydzialu) return EFI_OUT_OF_RESOURCES;
    void* p = std::aligned_alloc(4096, strony * 4096);
    std::memset(p, 0xCC, strony * 4096);
    *a = reinterpret_cast<uintptr_t>(p);
    g_strony.insert(p);
    ++g_przydzialy;
    return EFI_SUCCESS;
}
extern "C" EFI_STATUS EFIAPI f_zwolnij(EFI_PHYSICAL_ADDRESS a, UINTN) {
    void* p = reinterpret_cast<void*>(static_cast<uintptr_t>(a));
    if (!g_strony.erase(p)) { std::printf("FAIL zwolnienie nieznanych stron\n"); ++g_bledy; }
    std::free(p);
    ++g_zwolnienia;
    return EFI_SUCCESS;
}

static EFI_BOOT_SERVICES g_bs;

static void wezel(std::vector<uint8_t>& v, uint8_t t, uint8_t st, const std::vector<uint8_t>& dane) {
    const size_t dl = 4 + dane.size();
    v.push_back(t); v.push_back(st); v.push_back(uint8_t(dl)); v.push_back(uint8_t(dl >> 8));
    v.insert(v.end(), dane.begin(), dane.end());
}
static void koniec(std::vector<uint8_t>& v) { wezel(v, 0x7F, 0xFF, {}); }

static uint32_t rba_el_torito(const std::vector<uint8_t>& d) {
    const uint8_t* br = &d[17 * 2048];
    const uint32_t kat = br[0x47] | (br[0x48] << 8) | (br[0x49] << 16) | (br[0x4A] << 24);
    const uint8_t* e = &d[kat * 2048 + 32];
    return e[8] | (e[9] << 8) | (e[10] << 16) | (e[11] << 24);
}

static std::vector<uint8_t> wczytaj(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

static std::vector<uint8_t> g_iso0, g_iso1;

// partycja: false = wezel CD-ROM, true = wezel HardDrive (MBR na pendrive).
static void przygotuj(uint32_t bs1 = 2048, uint64_t rba = ~0ULL, bool partycja = false) {
    std::memset(&g_bs, 0, sizeof(g_bs));
    g_bs.HandleProtocol = f_handle;
    g_bs.LocateDevicePath = f_locate;
    g_bs.AllocatePages = f_alokuj;
    g_bs.FreePages = f_zwolnij;
    g_tryb_locate = 0;
    g_odmowa_przydzialu = 0;
    g_zapis = false;
    for (int i = 0; i < 2; ++i) {
        Nosnik& n = g_nos[i];
        n.d = i ? g_iso1 : g_iso0;
        n.media = EFI_BLOCK_IO_MEDIA{};
        n.media.MediaId = 7 + i;
        n.media.MediaPresent = 1;
        n.media.RemovableMedia = 1;
        n.media.ReadOnly = 1;
        n.media.BlockSize = i ? bs1 : 2048;
        n.media.IoAlign = 4;
        n.media.LastBlock = n.d.size() / n.media.BlockSize - 1;
        n.bio = EFI_BLOCK_IO_PROTOCOL{};
        n.bio.Revision = 0x00010000;
        n.bio.Media = &n.media;
        n.bio.ReadBlocks = f_odczyt;
        n.bio.WriteBlocks = reinterpret_cast<decltype(n.bio.WriteBlocks)>(reinterpret_cast<void*>(f_zapis));
        n.odczyty = 0;
        n.zmiana_od = -1;
        n.poza_zakresem = false;
        n.ignoruj_media = false;
        n.sciezka.clear();
        wezel(n.sciezka, 0x02, 0x01, {0x41, 0xD0, 0x0A, 0x03, 0, 0, 0, 0});      // ACPI PNP0A03
        wezel(n.sciezka, 0x01, 0x01, {2, uint8_t(0x1F - i)});                     // PCI
        wezel(n.sciezka, 0x03, 0x12, {uint8_t(i), 0, 0xFF, 0xFF, 0, 0});          // SATA
        koniec(n.sciezka);
    }
    // Obraz BRB: dziecko nosnika 1 (CD-ROM, wpis 1, RBA z katalogu El Torito).
    g_sciezka_obrazu.assign(g_nos[1].sciezka.begin(), g_nos[1].sciezka.end() - 4);
    const uint64_t r = rba == ~0ULL ? rba_el_torito(g_iso1) : rba;
    std::vector<uint8_t> cd(partycja ? 38 : 20, 0);
    cd[0] = 1;
    if (partycja) cd[36] = cd[37] = 1;                                    // MBR, podpis MBR
    for (int k = 0; k < 8; ++k) cd[4 + k] = uint8_t(r >> (8 * k));
    cd[12] = 0x40;
    wezel(g_sciezka_obrazu, 0x04, partycja ? 0x01 : 0x02, cd);
    koniec(g_sciezka_obrazu);
}

static bool wzor(const BuforJadra& b, uint32_t rozmiar, uint32_t ziarno) {
    if (b.rozmiar != rozmiar) return false;
    for (uint32_t k = 0; k < rozmiar; ++k)
        if (b.dane()[k] != uint8_t((k * 31 + ziarno) & 0xFF)) return false;
    return true;
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);   // wydruk FAIL nie moze zginac, gdy sanitizer konczy proces przez _exit
    if (argc < 2) return 2;
    const std::string kat = argv[1];
    g_iso1 = wczytaj(kat + "/el-torito.iso");
    g_iso0 = wczytaj(kat + "/el-torito.iso");
    // Nosnik 0 (obcy) ma TA SAMA nazwe jadra, ale inna tresc (odwrocone bajty pliku) - wczytanie z niego = blad testu.
    LogSzeregowy log;
    {
        przygotuj();
        UrzadzenieIso u{&g_nos[0], [](void* k, uint64_t lba, uint32_t s, uint8_t* bf) {
            Nosnik* nz = static_cast<Nosnik*>(k);
            std::memcpy(bf, nz->d.data() + lba * 2048, s * 2048u);
            return BladIso::Brak; }, g_iso0.size() / 2048};
        static uint8_t sek[2048];
        WoluminIso w;
        PlikIso p;
        SPRAWDZ(iso_otworz(u, sek, &w) == BladIso::Brak && iso_znajdz(w, "/BOOT/SYSTEM_OPERACYJNY.BIN", sek, &p) == BladIso::Brak);
        for (uint32_t k = 0; k < p.rozmiar; ++k) g_iso0[size_t(p.lba) * 2048 + k] ^= 0xFF;
    }

    std::printf("[test] poprawna identyfikacja rodzica; jadro z WLASCIWEGO nosnika mimo kolizji nazw\n");
    przygotuj();
    NosnikIso n;
    SPRAWDZ(otworz_nosnik_rodzica(&g_bs, uch(H_OBRAZ), log, &n) == BladNosnika::Brak && n.otwarty && n.rodzic == uch(H_N1));
    BuforJadra b{0, 0, 0};
    SPRAWDZ(wczytaj_plik_iso(n, "/BOOT/SYSTEM_OPERACYJNY.BIN", 64u << 20, &b, log).blad == BladPliku::Brak);
    SPRAWDZ(wzor(b, 3 * 2048 + 17, 1));
    SPRAWDZ(g_nos[0].odczyty == 0);                         // obcy nosnik nigdy nie czytany
    SPRAWDZ(b.adres % 4096 == 0 && b.strony == 2);
    for (UINT64 k = b.rozmiar; k < b.strony * 4096; ++k) if (b.dane()[k]) { SPRAWDZ(false); break; }
    f_zwolnij(b.adres, b.strony);
    SPRAWDZ(wczytaj_plik_iso(n, "/BOOT/TAPETY.PAK", 64u << 20, &b, log).blad == BladPliku::Brak && wzor(b, 1024 * 1024 + 1, 2));
    f_zwolnij(b.adres, b.strony);
    SPRAWDZ(wczytaj_plik_iso(n, "/BOOT/TAPETY.PAK", 1024 * 1024, &b, log).blad == BladPliku::ZaDuzyPlik && b.adres == 0);
    SPRAWDZ(wczytaj_plik_iso(n, "/BRAK.BIN", 64u << 20, &b, log).blad == BladPliku::BrakPliku);
    SPRAWDZ(wczytaj_plik_iso(n, "/PUSTY.TXT", 64u << 20, &b, log).blad == BladPliku::PustyPlik);
    SPRAWDZ(wczytaj_plik_iso(n, "/BOOT", 64u << 20, &b, log).blad == BladPliku::Katalog);
    SPRAWDZ(!g_zapis && !g_nos[1].poza_zakresem);

    std::printf("[test] nosnik 512 B (mapowanie LBA ISO -> bloki urzadzenia)\n");
    przygotuj(512);
    SPRAWDZ(otworz_nosnik_rodzica(&g_bs, uch(H_OBRAZ), log, &n) == BladNosnika::Brak);
    SPRAWDZ(wczytaj_plik_iso(n, "/GLEBOKI/A/B/C/D/E/F/PLIK.BIN", 64u << 20, &b, log).blad == BladPliku::Brak && wzor(b, 4096, 4));
    f_zwolnij(b.adres, b.strony);
    SPRAWDZ(!g_nos[1].poza_zakresem);

    std::printf("[test] pendrive: poczatek partycji w blokach 512 B, wezel CD-ROM i wezel HardDrive, nosnik wiekszy od obrazu\n");
    for (int partycja = 0; partycja < 2; ++partycja)
        for (size_t zapas : {size_t(0), size_t(512), size_t(5u << 20)}) {
            przygotuj(512, uint64_t(rba_el_torito(g_iso1)) * 4, partycja);
            g_nos[1].d.resize(g_nos[1].d.size() + zapas, 0xA5);          // dalsza czesc pendrive: stare dane
            g_nos[1].media.LastBlock = g_nos[1].d.size() / 512 - 1;
            g_nos[1].media.ReadOnly = 0;
            SPRAWDZ(otworz_nosnik_rodzica(&g_bs, uch(H_OBRAZ), log, &n) == BladNosnika::Brak && n.otwarty && n.rodzic == uch(H_N1));
            SPRAWDZ(wczytaj_plik_iso(n, "/BOOT/SYSTEM_OPERACYJNY.BIN", 64u << 20, &b, log).blad == BladPliku::Brak && wzor(b, 3 * 2048 + 17, 1));
            if (b.adres) f_zwolnij(b.adres, b.strony);
            SPRAWDZ(!g_nos[1].poza_zakresem && !g_zapis && g_nos[0].odczyty == 0);
        }

    std::printf("[test] odmowy identyfikacji i Block I/O\n");
    struct Odmowa { const char* opis; BladNosnika ocz; void (*f)(); };
    const Odmowa od[] = {
        {"brak wezla CD-ROM", BladNosnika::NieCdrom, [] { g_sciezka_obrazu = g_nos[1].sciezka; }},
        {"LocateDevicePath: prefiks (krotszy uchwyt)", BladNosnika::RodzicNiedokladny, [] { g_tryb_locate = 1; }},
        {"LocateDevicePath: brak", BladNosnika::BrakRodzica, [] { g_tryb_locate = 2; }},
        {"brak nosnika", BladNosnika::BrakNosnika, [] { g_nos[1].media.MediaPresent = 0; }},
        {"partycja logiczna", BladNosnika::PartycjaLogiczna, [] { g_nos[1].media.LogicalPartition = 1; }},
        {"blok 4096", BladNosnika::RozmiarBloku, [] { g_nos[1].media.BlockSize = 4096; }},
        {"IoAlign 3", BladNosnika::Wyrownanie, [] { g_nos[1].media.IoAlign = 3; }},
        {"IoAlign 8192", BladNosnika::Wyrownanie, [] { g_nos[1].media.IoAlign = 8192; }},
        {"nosnik za maly", BladNosnika::ZaMalyNosnik, [] { g_nos[1].media.LastBlock = 10; }},
        {"El Torito: RBA niezgodne z wezlem CD-ROM", BladNosnika::ElTorito, [] { przygotuj(2048, 12345); }},
        {"pendrive: partycja o blok dalej", BladNosnika::ElTorito, [] { przygotuj(512, uint64_t(rba_el_torito(g_iso1)) * 4 + 1, true); }},
        {"pendrive: partycja w innej jednostce (RBA)", BladNosnika::ElTorito, [] { przygotuj(512, ~0ULL, true); }},
        {"pendrive: partycja 0", BladNosnika::ElTorito, [] { przygotuj(512, 0, true); }},
        {"pendrive: poczatek z przepelnieniem 64-bit", BladNosnika::ElTorito, [] { przygotuj(512, (1ULL << 62) + rba_el_torito(g_iso1), true); }},
        {"pendrive: pliki skopiowane na partycje, bez obrazu ISO", BladNosnika::Iso, [] {
            przygotuj(512, uint64_t(rba_el_torito(g_iso1)) * 4, true); std::memset(&g_nos[1].d[16 * 2048], 0, 2048); }},
        {"pendrive uciety w polowie obrazu", BladNosnika::Iso, [] {
            przygotuj(512, uint64_t(rba_el_torito(g_iso1)) * 4, true); g_nos[1].media.LastBlock /= 2; }},
        {"partycja MBR na nosniku 2048 B", BladNosnika::RozmiarBloku, [] { przygotuj(2048, ~0ULL, true); }},
        {"wezel HardDrive o zlej dlugosci", BladNosnika::NieCdrom, [] { g_sciezka_obrazu[g_sciezka_obrazu.size() - 4 - 23] = 0x01; }},
        {"ISO uszkodzone (PVD)", BladNosnika::Iso, [] { g_nos[1].d[16 * 2048 + 1] = 'X'; }},
        {"dlugosc wezla 0", BladNosnika::SciezkaNiepoprawna, [] { g_sciezka_obrazu[2] = 0; g_sciezka_obrazu[3] = 0; }},
        {"brak sciezki obrazu", BladNosnika::BrakSciezkiUrzadzenia, [] { g_bs.HandleProtocol = nullptr; }},
    };
    for (const Odmowa& o : od) {
        przygotuj();
        o.f();
        const BladNosnika w = otworz_nosnik_rodzica(&g_bs, uch(H_OBRAZ), log, &n);
        ++g_spr;
        if (w != o.ocz || n.otwarty) { ++g_bledy; std::printf("FAIL odmowa '%s': jest %s\n", o.opis, opis_bledu_nosnika(w)); }
        SPRAWDZ(g_nos[0].odczyty == 0 && !g_zapis);
    }

    std::printf("[test] MediaId zmieniony, firmware go nie sprawdza: adapter odmawia bez ReadBlocks\n");
    przygotuj();
    SPRAWDZ(otworz_nosnik_rodzica(&g_bs, uch(H_OBRAZ), log, &n) == BladNosnika::Brak);
    {
        g_nos[1].ignoruj_media = true;
        g_nos[1].media.MediaId = 0x1234;
        const int odczyty = g_nos[1].odczyty;
        const int przed_mc = g_przydzialy - g_zwolnienia;
        SPRAWDZ(wczytaj_plik_iso(n, "/BOOT/SYSTEM_OPERACYJNY.BIN", 64u << 20, &b, log).blad != BladPliku::Brak && b.adres == 0);
        if (b.adres) { f_zwolnij(b.adres, b.strony); b.adres = 0; }   // nieoczekiwany sukces: asercja, nie wyciek
        SPRAWDZ(g_nos[1].odczyty == odczyty && n.zmiany_nosnika >= 1 && g_przydzialy - g_zwolnienia == przed_mc);
    }

    std::printf("[test] odczyt poza LastBlock odrzucany w adapterze (firmware nie wywolany)\n");
    przygotuj();
    SPRAWDZ(otworz_nosnik_rodzica(&g_bs, uch(H_OBRAZ), log, &n) == BladNosnika::Brak);
    {
        static uint8_t sek4[4 * 2048];
        const int odczyty = g_nos[1].odczyty;
        const uint64_t ost_iso = (n.ostatni_blok + 1) * n.rozmiar_bloku / 2048;   // pierwszy sektor ISO za nosnikiem
        SPRAWDZ(n.wolumin.u.czytaj(n.wolumin.u.kontekst, ost_iso, 1, sek4) == BladIso::ZakresPozaWoluminem);
        SPRAWDZ(n.wolumin.u.czytaj(n.wolumin.u.kontekst, ost_iso - 1, 2, sek4) == BladIso::ZakresPozaWoluminem);
        SPRAWDZ(n.wolumin.u.czytaj(n.wolumin.u.kontekst, ost_iso - 1, 1, sek4) == BladIso::Brak);
        SPRAWDZ(g_nos[1].odczyty == odczyty + 1 && !g_nos[1].poza_zakresem);
    }

    std::printf("[test] wymiana nosnika w trakcie, blad przydzialu, sprzatanie\n");
    przygotuj();
    SPRAWDZ(otworz_nosnik_rodzica(&g_bs, uch(H_OBRAZ), log, &n) == BladNosnika::Brak);
    g_nos[1].zmiana_od = g_nos[1].odczyty + 2;
    const int przed = g_przydzialy - g_zwolnienia;
    SPRAWDZ(wczytaj_plik_iso(n, "/BOOT/TAPETY.PAK", 64u << 20, &b, log).blad != BladPliku::Brak && b.adres == 0);
    SPRAWDZ(n.zmiany_nosnika >= 1 && g_przydzialy - g_zwolnienia == przed);   // strony zwolnione
    przygotuj();
    SPRAWDZ(otworz_nosnik_rodzica(&g_bs, uch(H_OBRAZ), log, &n) == BladNosnika::Brak);
    g_odmowa_przydzialu = 1;
    SPRAWDZ(wczytaj_plik_iso(n, "/BOOT/TAPETY.PAK", 64u << 20, &b, log).blad == BladPliku::Alokacja && b.adres == 0);
    NosnikIso zamkniety{};
    SPRAWDZ(wczytaj_plik_iso(zamkniety, "/BOOT/TAPETY.PAK", 64u << 20, &b, log).blad == BladPliku::NosnikIso);
    SPRAWDZ(g_strony.empty() && !g_zapis);
    std::printf("BRB testy Block I/O/tozsamosci nosnika: sprawdzenia=%d bledy=%d\n", g_spr, g_bledy);
    return g_bledy ? 1 : 0;
}
