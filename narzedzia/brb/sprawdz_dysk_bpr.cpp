// Host: czy BPR z ESP tego dysku uruchomi zainstalowany system? Bez QEMU, produkcyjnym kodem BPR: parser BRB.CFG,
// identyfikacja dysku startowego (cel_zainstalowany.cpp na modelu Block I/O), SHA-256 jadra i kontrola ELF.
// Obraz dysku jest otwierany tylko do odczytu. BRB.CFG i jadro wyjmuje z ESP wolajacy niezaleznym czytnikiem FAT (mtools).
//   sprawdz_dysk_bpr <obraz.img> <BRB.CFG z ESP> <JADRO_A.BIN z ESP> [JADRO_B.BIN z ESP]
// Dyski z aktualizacjami A/B (skroty = stan): slot i skrot z rekordu stanu; wypisuje tez slot oczekujacy i jego kontrole.
// Nie obejmuje firmware, przydzialu pamieci ani samego jadra.
#include "rozruch/brb/uefi/cel_zainstalowany.h"
#include "rozruch/brb/wspolne/elf64.h"
#include "rozruch/brb/wspolne/konfiguracja.h"
#include "rozruch/brb/wspolne/sha256.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
using namespace brb;
using Bajty = std::vector<uint8_t>;

static std::ifstream g_dysk;
static EFI_BLOCK_IO_MEDIA g_media{}, g_media_part{};
static EFI_BLOCK_IO_PROTOCOL g_bio{}, g_bio_part{};
struct Uchwyt { Bajty sciezka; EFI_BLOCK_IO_PROTOCOL* bio; bool sfs; };
static std::vector<Uchwyt> g_uchwyty;   // uchwyt = indeks + 1
static EFI_HANDLE uchwyt(size_t i) { return reinterpret_cast<EFI_HANDLE>(uintptr_t(i + 1)); }

static EFI_STATUS EFIAPI czytaj(EFI_BLOCK_IO_PROTOCOL*, UINT32, EFI_LBA lba, UINTN n, VOID* b) {
    g_dysk.clear();
    g_dysk.seekg(std::streamoff(lba * 512));
    return g_dysk.read(static_cast<char*>(b), std::streamsize(n)) ? EFI_SUCCESS : EFI_DEVICE_ERROR;
}
static EFI_STATUS EFIAPI protokol(EFI_HANDLE h, const EFI_GUID* g, VOID** w) {
    static const EFI_GUID dp = EFI_DEVICE_PATH_PROTOCOL_GUID, bio = EFI_BLOCK_IO_PROTOCOL_GUID;
    Uchwyt& u = g_uchwyty.at(reinterpret_cast<uintptr_t>(h) - 1);
    if (!std::memcmp(g, &dp, sizeof dp)) *w = u.sciezka.data();
    else if (!std::memcmp(g, &bio, sizeof bio)) *w = u.bio;
    else return EFI_UNSUPPORTED;
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI znajdz(EFI_LOCATE_SEARCH_TYPE, const EFI_GUID* g, VOID*, UINTN* n, EFI_HANDLE** b) {
    static const EFI_GUID sfs = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
    *b = static_cast<EFI_HANDLE*>(std::malloc(g_uchwyty.size() * sizeof(EFI_HANDLE)));
    *n = 0;
    for (size_t i = 0; i < g_uchwyty.size(); ++i)
        if (std::memcmp(g, &sfs, sizeof sfs) || g_uchwyty[i].sfs) (*b)[(*n)++] = uchwyt(i);
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI zwolnij(VOID* p) { std::free(p); return EFI_SUCCESS; }

static void wezel(Bajty& v, uint8_t typ, uint8_t podtyp, const Bajty& d) {
    v.insert(v.end(), {typ, podtyp, uint8_t(4 + d.size()), 0});
    v.insert(v.end(), d.begin(), d.end());
}
static int blad(const std::string& co) { std::printf("BLAD %s\n", co.c_str()); return 1; }
static Bajty plik(const char* s) { std::ifstream f(s, std::ios::binary); return Bajty((std::istreambuf_iterator<char>(f)), {}); }

int main(int c, char** v) {
    if (c != 4 && c != 5) return blad("uzycie: <obraz.img> <BRB.CFG> <JADRO_A.BIN> [JADRO_B.BIN]");
    const Bajty cfg = plik(v[2]), sloty[2] = {plik(v[3]), c == 5 ? plik(v[4]) : Bajty()};
    static KonfiguracjaBrb k;
    if (cfg.size() > CFG_MAKS_ROZMIAR_PLIKU) return blad("BRB.CFG ponad limit");
    const WynikKonfiguracji w = parsuj_konfiguracje(cfg.data(), cfg.size(), &k);
    if (w.blad != BladKonfiguracji::Brak || k.wbudowana) return blad(std::string("BRB.CFG: ") + opis_bledu_konfiguracji(w.blad));
    if (k.rodzaj != RodzajWpisu::Zainstalowany || k.interfejs != InterfejsMenu::Auto) return blad("BRB.CFG: wpis domyslny nie jest systemem zainstalowanym");
    for (uint32_t i = 0; i < k.liczba_wpisow; ++i)
        if (k.wpisy[i].rodzaj == RodzajWpisu::System || k.wpisy[i].rodzaj == RodzajWpisu::Instalator || k.wpisy[i].liczba_modulow)
            return blad("BRB.CFG: wpis wymaga plikow z ISO Live");

    g_dysk.open(v[1], std::ios::binary | std::ios::ate);
    if (!g_dysk) return blad("nie mozna otworzyc obrazu");
    g_media.MediaId = 1; g_media.MediaPresent = 1; g_media.BlockSize = 512;
    g_media.LastBlock = uint64_t(g_dysk.tellg()) / 512 - 1;
    g_media_part = g_media; g_media_part.LogicalPartition = 1;
    g_bio.Media = &g_media; g_bio.ReadBlocks = czytaj;
    g_bio_part = g_bio; g_bio_part.Media = &g_media_part;
    // Uchwyty jak w firmware: dysk i jego partycje wedlug tablicy na dysku.
    Bajty dysk, wpisy(16384);
    wezel(dysk, 2, 1, {0xD0, 0x41, 3, 10, 0, 0, 0, 0});
    wezel(dysk, 1, 1, {0, 4});
    const Bajty koniec = {0x7F, 0xFF, 4, 0};
    Bajty s = dysk;
    s.insert(s.end(), koniec.begin(), koniec.end());
    g_uchwyty.push_back({s, &g_bio, false});
    if (EFI_ERROR(czytaj(&g_bio, 1, 2, wpisy.size(), wpisy.data()))) return blad("odczyt GPT");
    size_t startowa = 0;
    for (uint32_t i = 0; i < 128; ++i) {
        const uint8_t* e = &wpisy[i * 128];
        Guid typ;
        std::memcpy(typ.b, e, 16);
        if (guid_zerowy(typ)) continue;
        uint64_t a, b;
        std::memcpy(&a, e + 32, 8);
        std::memcpy(&b, e + 40, 8);
        const uint64_t n = b - a + 1;
        const uint32_t nr = i + 1;
        Bajty d(38);
        std::memcpy(&d[0], &nr, 4); std::memcpy(&d[4], &a, 8); std::memcpy(&d[12], &n, 8); std::memcpy(&d[20], e + 16, 16);
        d[36] = d[37] = 2;
        s = dysk;
        wezel(s, 4, 1, d);
        s.insert(s.end(), koniec.begin(), koniec.end());
        const bool esp = guid_rowne(typ, GUID_TYP_ESP);
        if (esp) startowa = g_uchwyty.size();
        g_uchwyty.push_back({s, &g_bio_part, esp});
    }
    if (!startowa) return blad("dysk bez partycji ESP");
    static EFI_BOOT_SERVICES bs{};
    bs.HandleProtocol = protokol; bs.LocateHandleBuffer = znajdz; bs.FreePool = zwolnij;
    const WpisKonfiguracji& e = k.wpisy[k.wybrany];
    Guid gd, ge, gb;
    std::memcpy(gd.b, e.cel_dysk, 16); std::memcpy(ge.b, e.cel_esp, 16); std::memcpy(gb.b, e.cel_bsp, 16);
    LogSzeregowy log;
    CelZainstalowany cel{};
    const BladCelu bc = znajdz_cel_zainstalowany(&bs, uchwyt(startowa), gd, ge, gb, log, &cel, e.skroty_ze_stanu);
    if (bc != BladCelu::Brak) return blad(std::string("identyfikacja dysku: ") + opis_bledu_celu(bc));
    const uint8_t slot = cel.stan.slot;
    if (slot > 1) return blad("nieznany slot startowy");
    auto zgodne = [&](uint8_t s) {
        const uint8_t* wzor = e.skroty_ze_stanu ? rozruch_skrot_slotu(&cel.ab.stan, s) : e.sha256_jest[s] ? e.sha256_slotu[s] : nullptr;
        uint8_t h[32];
        sha256(sloty[s].data(), sloty[s].size(), h);
        return wzor && !sloty[s].empty() && sha256_rowne(h, wzor);
    };
    if (!zgodne(slot)) return blad(e.skroty_ze_stanu ? "SHA-256 jadra na ESP inny niz w stanie rozruchu" : "SHA-256 jadra na ESP inny niz w BRB.CFG");
    const Bajty& jadro = sloty[slot];
    static PlanLadowania plan;
    const WynikElf we = zbuduj_plan_ladowania(jadro.data(), jadro.size(), POLITYKA_JADRA_BURSZTYN, &plan);
    if (we.blad != BladElf::Brak) return blad(std::string("jadro: ") + opis_bledu_elf(we.blad));
    char t[GUID_TEKST + 1];
    guid_na_tekst(cel.bsp_partycja.unikalny, t);
    std::printf("OK dysk startowy, ESP i BSP2 wskazane jednoznacznie; bsp=%s\nOK jadro %zu B: SHA-256 zgodny z %s, ELF poprawny\n"
                "OK BRB.CFG %zu B: wpisy %u, zaden nie wymaga plikow z ISO\n", t, jadro.size(), e.skroty_ze_stanu ? "rekordem stanu" : "BRB.CFG", cfg.size(), k.liczba_wpisow);
    if (e.skroty_ze_stanu) {
        const bursztyn_rozruch_stan& s = cel.ab.stan;
        static const char* stany[] = {"brak", "aktywny", "oczekujacy", "potwierdzony", "nieudany"};
        std::printf("STAN potwierdzony=%c wersja=%u.%u.%u oczekujacy=%s stan=%s proby=%u/%u generacja=%llu", 'A' + slot, unsigned(s.potwierdzona_major),
                    unsigned(s.potwierdzona_minor), unsigned(s.potwierdzona_patch), s.slot_oczekujacy == 0 ? "A" : s.slot_oczekujacy == 1 ? "B" : "-",
                    s.stan_oczekujacego < 5 ? stany[s.stan_oczekujacego] : "?", unsigned(s.licznik_prob), unsigned(s.maks_prob), (unsigned long long)s.generacja);
        std::printf(" jadro_oczekujace=%s\n", s.slot_oczekujacy > 1 ? "-" : zgodne(s.slot_oczekujacy) ? "zgodne" : "NIEZGODNE");
    }
    return 0;
}
