// Host: czy BPR doczyta z tego ISO wszystko, co potrzebne do uruchomienia jadra? Bez QEMU, produkcyjnym kodem BPR:
// czytnik pliku BRB.CFG (na modelu systemu plikow UEFI), parser, czytnik ISO 9660, polityka modulow i kontrola ELF.
// Obraz jest otwierany tylko do odczytu.
//   sprawdz_rozruch_brb <obraz.iso> <BRB.CFG wyjety z efi.img> [<BOOTX64.EFI z ISO> <wynik nm -C wariantu z symbolami>]
// Z plikiem EFI czytnik i parser BRB.CFG sa wykonywane drugi raz: z gotowego obrazu EFI, a wyniki musza byc zgodne.
// Nie obejmuje firmware, przydzialu pamieci ani samego jadra.
#include "rozruch/brb/uefi/plik_jadra.h"
#include "rozruch/brb/wspolne/elf64.h"
#include "rozruch/brb/wspolne/iso9660.h"
#include "rozruch/brb/wspolne/konfiguracja.h"
#include "rozruch/brb/wspolne/moduly_rozruchu.h"
#include "testy/brb_obraz_efi.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>
using namespace brb;

static BladIso czytaj(void* k, uint64_t lba, uint32_t sektory, uint8_t* b) {
    auto& f = *static_cast<std::ifstream*>(k);
    f.clear();
    f.seekg(std::streamoff(lba * ISO_SEKTOR));
    return f.read(reinterpret_cast<char*>(b), std::streamsize(sektory) * ISO_SEKTOR) ? BladIso::Brak : BladIso::Odczyt;
}
static int blad(const char* gdzie, const char* co) { std::printf("BLAD %s: %s\n", gdzie, co); return 1; }

// Wolumin z jednym plikiem \EFI\BURSZTYN\BRB.CFG: tyle UEFI, ile uzywa czytnik BPR.
static struct Wolumin {
    std::vector<char> plik;
    size_t pozycja = 0;
    int otwarte = 0, strony = 0;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL sfs{};
    EFI_FILE_PROTOCOL korzen{}, f{};
    EFI_BOOT_SERVICES bs{};
} W;
static EFI_STATUS EFIAPI u_protokol(EFI_HANDLE, const EFI_GUID*, VOID** w) { *w = &W.sfs; return EFI_SUCCESS; }
static EFI_STATUS EFIAPI u_wolumin(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL*, EFI_FILE_PROTOCOL** k) { ++W.otwarte; *k = &W.korzen; return EFI_SUCCESS; }
static EFI_STATUS EFIAPI u_otworz(EFI_FILE_PROTOCOL*, EFI_FILE_PROTOCOL** p, const CHAR16* n, UINT64 tryb, UINT64) {
    if (std::u16string(reinterpret_cast<const char16_t*>(n)) != SCIEZKA_KONFIGURACJI || tryb != EFI_FILE_MODE_READ) return EFI_NOT_FOUND;
    ++W.otwarte; W.pozycja = 0; *p = &W.f;
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI u_zamknij(EFI_FILE_PROTOCOL*) { --W.otwarte; return EFI_SUCCESS; }
static EFI_STATUS EFIAPI u_czytaj(EFI_FILE_PROTOCOL*, UINTN* n, VOID* b) {
    *n = std::min<UINTN>({*n, W.plik.size() - W.pozycja, 512});   // porcje po sektorze, jak bywa w firmware
    std::copy_n(W.plik.data() + W.pozycja, *n, static_cast<char*>(b));
    W.pozycja += *n;
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI u_info(EFI_FILE_PROTOCOL*, const EFI_GUID*, UINTN* n, VOID* b) {
    const UINT64 r = EFI_FILE_INFO_STALA_CZESC + 16, rozmiar = W.plik.size();
    if (*n < r) return EFI_BUFFER_TOO_SMALL;
    std::memset(b, 0, r);
    std::memcpy(static_cast<char*>(b) + offsetof(EFI_FILE_INFO, Size), &r, 8);
    std::memcpy(static_cast<char*>(b) + offsetof(EFI_FILE_INFO, FileSize), &rozmiar, 8);
    *n = r;
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI u_strony(EFI_ALLOCATE_TYPE, EFI_MEMORY_TYPE, UINTN n, EFI_PHYSICAL_ADDRESS* a) {
    void* p = std::aligned_alloc(4096, n * 4096);
    if (!p) return EFI_OUT_OF_RESOURCES;
    W.strony += int(n);
    *a = reinterpret_cast<uintptr_t>(p);
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI u_zwolnij(EFI_PHYSICAL_ADDRESS a, UINTN n) { W.strony -= int(n); std::free(reinterpret_cast<void*>(uintptr_t(a))); return EFI_SUCCESS; }

using Czytnik = WynikPliku (*)(EFI_BOOT_SERVICES*, EFI_HANDLE, BuforJadra*, LogSzeregowy&);
using Parser = WynikKonfiguracji (*)(const uint8_t*, uint64_t, KonfiguracjaBrb*);

// BRB.CFG tak, jak robi to BPR: odczyt z limitem, potem parser. false = BPR uzylby konfiguracji wbudowanej.
static bool konfiguracja(const char* czyj, Czytnik czytaj_plik, Parser parsuj, KonfiguracjaBrb* k) {
    LogSzeregowy log;
    BuforJadra b{0, 0, 0};
    int uchwyt = 0;
    const WynikPliku w = czytaj_plik(&W.bs, &uchwyt, &b, log);
    if (w.blad != BladPliku::Brak) {
        std::printf("BLAD BRB.CFG (%s): BRB-E2%02d %s, rozmiar %zu B, limit %u B; BPR uzylby konfiguracji wbudowanej\n", czyj, int(w.blad),
                    opis_bledu_pliku(w.blad, RodzajPliku::Konfiguracja), W.plik.size(), CFG_MAKS_ROZMIAR_PLIKU);
        return false;
    }
    const bool zgodny = b.rozmiar == W.plik.size() && std::equal(W.plik.begin(), W.plik.end(), reinterpret_cast<const char*>(b.dane()));
    const WynikKonfiguracji wk = parsuj(b.dane(), b.rozmiar, k);
    zwolnij_bufor_jadra(&W.bs, &b);
    if (!zgodny || W.otwarte || W.strony) { std::printf("BLAD BRB.CFG (%s): niepelny odczyt albo niezwolnione zasoby\n", czyj); return false; }
    if (wk.blad != BladKonfiguracji::Brak || k->wbudowana) {
        std::printf("BLAD BRB.CFG (%s): BRB-E9%02d wiersz %u: %s\n", czyj, int(wk.blad), wk.wiersz, opis_bledu_konfiguracji(wk.blad));
        return false;
    }
    return true;
}

int main(int c, char** v) {
    if (c != 3 && c != 5) return blad("uzycie", "<obraz.iso> <BRB.CFG> [<BOOTX64.EFI> <symbole>]");
    std::ifstream cf(v[2], std::ios::binary);
    W.plik.assign((std::istreambuf_iterator<char>(cf)), {});
    W.sfs = {EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_REVISION, u_wolumin};
    for (EFI_FILE_PROTOCOL* p : {&W.korzen, &W.f}) {
        p->Revision = EFI_FILE_PROTOCOL_REVISION;
        p->Open = u_otworz; p->Close = u_zamknij; p->Read = u_czytaj; p->GetInfo = u_info;
    }
    W.bs.HandleProtocol = u_protokol; W.bs.AllocatePages = u_strony; W.bs.FreePages = u_zwolnij;
    static KonfiguracjaBrb k;
    const bool zrodla = konfiguracja("zrodla", wczytaj_plik_konfiguracji, parsuj_konfiguracje, &k);
    if (c == 5) {   // takze po odrzuceniu: obraz EFI musi podjac te sama decyzje
        static KonfiguracjaBrb z_efi;
        ObrazEfi o;
        Czytnik czytnik; Parser parser;
        if (!o.wczytaj(v[3], v[4]) ||
            !o.funkcja("brb::wczytaj_plik_konfiguracji(EFI_BOOT_SERVICES*, void*, brb::BuforJadra*, brb::LogSzeregowy&)", &czytnik) ||
            !o.funkcja("brb::parsuj_konfiguracje(unsigned char const*, unsigned long, brb::KonfiguracjaBrb*)", &parser))
            return blad(v[3], o.blad.c_str());
        const bool obraz = konfiguracja("obraz EFI", czytnik, parser, &z_efi);
        bool zgodne = obraz == zrodla && z_efi.liczba_wpisow == k.liczba_wpisow && z_efi.domyslny == k.domyslny && z_efi.interfejs == k.interfejs;
        for (uint32_t i = 0; zgodne && i < k.liczba_wpisow; ++i) zgodne = std::memcmp(&k.wpisy[i], &z_efi.wpisy[i], sizeof k.wpisy[i]) == 0;
        if (!zgodne) return blad("BRB.CFG", "obraz EFI i zrodla dzialaja roznie");
        if (obraz) std::printf("OK obraz EFI: jego czytnik i parser daly te sama konfiguracje co zrodla\n");
    }
    if (!zrodla) return 1;
    std::ifstream iso(v[1], std::ios::binary | std::ios::ate);
    if (!iso) return blad(v[1], "nie mozna otworzyc");
    uint8_t s[ISO_SEKTOR];
    WoluminIso w{};
    BladIso bi = iso_otworz(UrzadzenieIso{&iso, czytaj, uint64_t(iso.tellg()) / ISO_SEKTOR}, s, &w);
    if (bi != BladIso::Brak) return blad(v[1], opis_bledu_iso(bi));
    std::vector<uint8_t> dane;
    auto wczytaj = [&](const char* sciezka, uint64_t maks, PlikIso* p) {
        bi = iso_znajdz(w, sciezka, s, p);
        if (bi == BladIso::Brak && (p->rozmiar == 0 || p->rozmiar > maks)) bi = BladIso::BuforZaMaly;   // pusty albo ponad limit BPR
        if (bi == BladIso::Brak) { dane.resize((size_t(p->rozmiar) + ISO_SEKTOR - 1) / ISO_SEKTOR * ISO_SEKTOR); bi = iso_czytaj(w, *p, dane.data(), dane.size()); }
        return bi == BladIso::Brak;
    };
    uint32_t uruchamiane = 0;
    for (uint32_t i = 0; i < k.liczba_wpisow; ++i) {
        if (!wpis_uruchamia_jadro(k.wpisy[i].rodzaj)) continue;
        if (!wybierz_wpis(&k, i) || !k.zrodlo_iso) return blad(k.wpisy[i].nazwa, "wpis nie wskazuje plikow ISO");
        PlikIso p{};
        if (!wczytaj(k.jadro, ELF_MAKS_ROZMIAR_PLIKU, &p)) return blad(k.jadro, opis_bledu_iso(bi));
        static PlanLadowania plan;
        const WynikElf we = zbuduj_plan_ladowania(dane.data(), p.rozmiar, POLITYKA_JADRA_BURSZTYN, &plan);
        if (we.blad != BladElf::Brak) return blad(k.jadro, opis_bledu_elf(we.blad));
        BladModulu bm = waliduj_opisy(k.opisy, k.liczba_modulow);
        if (bm != BladModulu::Brak) return blad(k.tytul, opis_bledu_modulu(bm));
        const uint32_t jadro = p.rozmiar;
        uint64_t suma = 0;
        for (uint32_t m = 0; m < k.liczba_modulow; ++m) {
            const ModulKonfiguracji& o = k.moduly[m];
            if (!wczytaj(o.sciezka, MODUL_MAKS_ROZMIAR, &p)) {
                if (!o.wymagany && bi == BladIso::NieZnaleziono) continue;
                return blad(o.sciezka, opis_bledu_iso(bi));
            }
            bm = waliduj_zaladowany(0x40000000, p.rozmiar, suma, 0, 0);   // adres umowny: liczy sie rozmiar i suma
            if (bm == BladModulu::Brak) bm = waliduj_tresc(o.etykieta, dane.data(), p.rozmiar);
            if (bm != BladModulu::Brak) return blad(o.sciezka, opis_bledu_modulu(bm));
            suma += p.rozmiar;
        }
        std::printf("OK wpis \"%s\": jadro %u B, moduly %u z %u, razem %llu B\n", k.tytul, jadro, k.liczba_modulow, MODULY_MAKS,
                    static_cast<unsigned long long>(suma));
        ++uruchamiane;
    }
    if (!uruchamiane) return blad("BRB.CFG", "zaden wpis nie uruchamia jadra");
    std::printf("OK BRB.CFG: %zu z %llu B, wpisy uruchamiajace jadro: %u\n", W.plik.size(), static_cast<unsigned long long>(CFG_MAKS_ROZMIAR_PLIKU), uruchamiane);
    return 0;
}
