#include "cel_zainstalowany.h"

#include "../wspolne/pamiec_podstawowa.h"

namespace brb {

namespace {

#if defined(BRB_ZAINSTALOWANY_8R0)
constexpr bool CEL_NA_DYSKU_STARTOWYM = false;
#else
constexpr bool CEL_NA_DYSKU_STARTOWYM = true;
#endif

constexpr EFI_GUID GUID_DP = EFI_DEVICE_PATH_PROTOCOL_GUID;
constexpr EFI_GUID GUID_BIO = EFI_BLOCK_IO_PROTOCOL_GUID;
constexpr EFI_GUID GUID_SFS = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;

alignas(4096) UINT8 g_blok[GPT_BLOK];
alignas(4096) UINT8 g_tablica[GPT_MAKS_TABLICA];
alignas(4096) UINT8 g_stan[2][GPT_BLOK];
alignas(8) UINT8 g_sciezka_brb[DP_MAKS_DLUGOSC];
alignas(8) UINT8 g_sciezka_dysku[DP_MAKS_DLUGOSC];

struct Uchwyty {
    EFI_BOOT_SERVICES* bs = nullptr;
    EFI_HANDLE* h = nullptr;
    UINTN n = 0;
    ~Uchwyty() {
        if (h && bs && bs->FreePool) (void)bs->FreePool(h);
    }
};

bool pobierz(EFI_BOOT_SERVICES* bs, const EFI_GUID* g, Uchwyty* u) {
    u->bs = bs;
    const EFI_STATUS s = bs->LocateHandleBuffer(ByProtocol, g, nullptr, &u->n, &u->h);
    if (EFI_ERROR(s) || !u->h) { u->n = 0; return s == EFI_NOT_FOUND; }
    return true;
}

// Sciezka uchwytu skopiowana do bufora (kopia: firmware nie gwarantuje trwalosci po kolejnych wywolaniach).
bool sciezka(EFI_BOOT_SERVICES* bs, EFI_HANDLE h, UINT8* bufor, SciezkaUrzadzenia* s) {
    VOID* dp = nullptr;
    if (EFI_ERROR(bs->HandleProtocol(h, &GUID_DP, &dp)) || !dp) return false;
    if (!sciezka_przejdz(static_cast<const uint8_t*>(dp), DP_MAKS_DLUGOSC, s)) return false;
    brb_memcpy(bufor, dp, s->dlugosc_bez_konca + 4);
    return true;
}

bool czytaj(EFI_BLOCK_IO_PROTOCOL* bio, UINT32 media, UINT64 lba, UINT32 bloki, UINT8* bufor) {
    const EFI_BLOCK_IO_MEDIA* m = bio->Media;
    if (!m || !m->MediaPresent || m->MediaId != media || m->BlockSize != GPT_BLOK || bloki == 0) return false;
    if (lba > m->LastBlock || UINT64(bloki) - 1 > m->LastBlock - lba) return false;
    return !EFI_ERROR(bio->ReadBlocks(bio, media, lba, UINTN(bloki) * GPT_BLOK, bufor));
}

void log_guid(LogSzeregowy& log, const Guid& g) {
    char t[GUID_TEKST + 1];
    guid_na_tekst(g, t);
    log.tekst(t);
}

BladCelu porazka(LogSzeregowy& log, BladCelu b, const char* szczegol = nullptr) {
    log.tekst(ZAINST_LOG "ODMOWA celu - ");
    log.tekst(opis_bledu_celu(b));
    if (szczegol) {
        log.tekst(" (");
        log.tekst(szczegol);
        log.tekst(")");
    }
    log.znak('\n');
    return b;
}

}  // namespace

BladCelu znajdz_cel_zainstalowany(EFI_BOOT_SERVICES* bs, EFI_HANDLE urz_brb, const Guid& g_dysk, const Guid& g_esp,
                                  const Guid& g_bsp, LogSzeregowy& log, CelZainstalowany* wy, bool ab) {
    brb_memset(wy, 0, sizeof(*wy));
    if (!bs || !bs->HandleProtocol || !bs->LocateHandleBuffer || !bs->FreePool || !urz_brb)
        return porazka(log, BladCelu::Firmware);
    log.tekst(ZAINST_LOG "cel dysk=");
    log_guid(log, g_dysk);
    log.tekst(" esp=");
    log_guid(log, g_esp);
    log.tekst(" bsp=");
    log_guid(log, g_bsp);
    log.linia(ab ? " (A/B: stan rozruchu LBA 2046/2047)" : " (tylko odczyt)");
    SciezkaUrzadzenia sb;
    if (!sciezka(bs, urz_brb, g_sciezka_brb, &sb)) return porazka(log, BladCelu::SciezkaBrb);

    // ---- 2. dysk celu ----
    Uchwyty bio_u;
    if (!pobierz(bs, &GUID_BIO, &bio_u)) return porazka(log, BladCelu::Firmware, "LocateHandleBuffer(BlockIo)");
    EFI_BLOCK_IO_PROTOCOL* bio_celu = nullptr;
    UINT32 media = 0;
    uint32_t pasujace = 0;
    bool na_startowym = false;
    SciezkaUrzadzenia sd{};
    for (UINTN i = 0; i < bio_u.n; ++i) {
        VOID* p = nullptr;
        if (EFI_ERROR(bs->HandleProtocol(bio_u.h[i], &GUID_BIO, &p)) || !p) continue;
        auto* bio = static_cast<EFI_BLOCK_IO_PROTOCOL*>(p);
        const EFI_BLOCK_IO_MEDIA* m = bio->Media;
        if (!m || !bio->ReadBlocks || !m->MediaPresent || m->LogicalPartition) continue;
        if (m->BlockSize != GPT_BLOK) continue;
        if (m->IoAlign > 1 && ((m->IoAlign & (m->IoAlign - 1)) || m->IoAlign > 4096)) continue;
        ++wy->dyski_zbadane;
        const UINT32 mid = m->MediaId;
        if (!czytaj(bio, mid, 1, 1, g_blok)) continue;
        NaglowekGpt n;
        if (waliduj_naglowek_gpt(g_blok, m->BlockSize, m->LastBlock, &n) != BladGpt::Brak) continue;
        ++wy->dyski_gpt;
        if (!guid_rowne(n.dysk, g_dysk)) continue;
        UINT8 sciezka_kand[DP_MAKS_DLUGOSC];
        SciezkaUrzadzenia sk;
        if (!sciezka(bs, bio_u.h[i], sciezka_kand, &sk)) return porazka(log, BladCelu::SciezkaBrb, "dysk celu bez sciezki");
        const bool startowy = sciezka_prefiks(sciezka_kand, sk.dlugosc_bez_konca, g_sciezka_brb, sb.dlugosc_bez_konca);
        if (!CEL_NA_DYSKU_STARTOWYM && startowy) return porazka(log, BladCelu::DyskJestNosnikiemBrb);
        ++pasujace;
        if (pasujace > 1) return porazka(log, BladCelu::WieleDyskow);
        na_startowym = startowy;
        wy->dysk = bio_u.h[i];
        wy->gpt = n;
        bio_celu = bio;
        media = mid;
        sd = sk;
        brb_memcpy(g_sciezka_dysku, sciezka_kand, sk.dlugosc_bez_konca + 4);
    }
    log.tekst(ZAINST_LOG "nosniki 512 B=");
    log.dziesietnie(wy->dyski_zbadane);
    log.tekst(" z GPT=");
    log.dziesietnie(wy->dyski_gpt);
    log.tekst(" zgodne z dysk_guid=");
    log.dziesietnie(pasujace);
    log.znak('\n');
    if (pasujace == 0) return porazka(log, BladCelu::BrakDysku);
    if (CEL_NA_DYSKU_STARTOWYM && !na_startowym) return porazka(log, BladCelu::DyskNieStartowy);

    // ---- 3. tablica wpisow ----
    if (!czytaj(bio_celu, media, wy->gpt.lba_wpisow, wy->gpt.bloki_tablicy, g_tablica))
        return porazka(log, BladCelu::Odczyt, "tablica wpisow GPT");
    wy->blad_gpt = znajdz_partycje_celu(g_tablica, sizeof(g_tablica), wy->gpt, g_esp, g_bsp, &wy->esp, &wy->bsp_partycja);
    if (wy->blad_gpt != BladGpt::Brak) return porazka(log, BladCelu::Gpt, opis_bledu_gpt(wy->blad_gpt));
    log.tekst(ZAINST_LOG "GPT poprawny ESP LBA ");
    log.dziesietnie(wy->esp.pierwszy);
    log.tekst("-");
    log.dziesietnie(wy->esp.ostatni);
    log.tekst(" BSP2 LBA ");
    log.dziesietnie(wy->bsp_partycja.pierwszy);
    log.tekst("-");
    log.dziesietnie(wy->bsp_partycja.ostatni);
    log.znak('\n');

    // ---- 4. stan rozruchu ----
    if (!czytaj(bio_celu, media, LBA_STANU_0, 1, g_stan[0]) || !czytaj(bio_celu, media, LBA_STANU_1, 1, g_stan[1]))
        return porazka(log, BladCelu::Odczyt, "sektory stanu LBA 2046/2047");
    wy->stan = rozstrzygnij_stan(g_stan[0], g_stan[1]);
    wy->bio = bio_celu;
    wy->media = media;
    if (ab) {
        wy->ab = rozstrzygnij_ab(g_stan[0], g_stan[1]);
        wy->stan.blad = wy->ab.blad;
        if (wy->ab.blad == BladStanu::Brak) wy->stan.slot = wy->ab.stan.slot_potwierdzony;
    }
    log.tekst(ZAINST_LOG "stan kopie_poprawne=");
    log.dziesietnie(wy->stan.kopie_poprawne);
    log.tekst(" generacja=");
    log.dziesietnie(wy->stan.generacja);
    if (wy->stan.blad == BladStanu::Brak) {
        log.tekst(" slot_potwierdzony=");
        log.znak(wy->stan.slot ? 'B' : 'A');
    }
    log.znak('\n');
    if (wy->stan.blad != BladStanu::Brak) return porazka(log, BladCelu::Stan, opis_bledu_stanu(wy->stan.blad));

    // ---- 5. ESP (Simple File System) ----
    {
        Uchwyty sfs_u;
        if (!pobierz(bs, &GUID_SFS, &sfs_u)) return porazka(log, BladCelu::Firmware, "LocateHandleBuffer(SFS)");
        uint32_t ile = 0;
        for (UINTN i = 0; i < sfs_u.n; ++i) {
            VOID* dp = nullptr;
            if (EFI_ERROR(bs->HandleProtocol(sfs_u.h[i], &GUID_DP, &dp)) || !dp) continue;
            const DopasowanieHd d = dopasuj_hd(static_cast<const uint8_t*>(dp), DP_MAKS_DLUGOSC, g_sciezka_dysku,
                                               sd.dlugosc_bez_konca, g_esp, wy->esp.pierwszy, wy->esp.ostatni);
            if (d == DopasowanieHd::TenGuidInnyDysk || d == DopasowanieHd::TenGuidInnyZakres)
                return porazka(log, BladCelu::EspNiejednoznaczna);
            if (d != DopasowanieHd::Pasuje) continue;
            if (++ile > 1) return porazka(log, BladCelu::WieleEsp);
            wy->esp_sfs = sfs_u.h[i];
        }
        if (ile == 0) return porazka(log, BladCelu::BrakEsp);
        // BPR i jego BRB.CFG musza pochodzic z tej samej ESP, z ktorej czytane bedzie jadro.
        if (CEL_NA_DYSKU_STARTOWYM && wy->esp_sfs != urz_brb) return porazka(log, BladCelu::EspNieStartowa);
    }
    // ---- 6. BSP2 (partycja Block I/O tego samego dysku) ----
    uint32_t ile_bsp = 0;
    for (UINTN i = 0; i < bio_u.n; ++i) {
        VOID* dp = nullptr;
        if (EFI_ERROR(bs->HandleProtocol(bio_u.h[i], &GUID_DP, &dp)) || !dp) continue;
        const DopasowanieHd d = dopasuj_hd(static_cast<const uint8_t*>(dp), DP_MAKS_DLUGOSC, g_sciezka_dysku,
                                           sd.dlugosc_bez_konca, g_bsp, wy->bsp_partycja.pierwszy, wy->bsp_partycja.ostatni);
        if (d == DopasowanieHd::TenGuidInnyDysk || d == DopasowanieHd::TenGuidInnyZakres)
            return porazka(log, BladCelu::BspNiejednoznaczna);
        if (d != DopasowanieHd::Pasuje) continue;
        if (++ile_bsp > 1) return porazka(log, BladCelu::WieleBsp);
        wy->bsp = bio_u.h[i];
    }
    if (ile_bsp == 0) return porazka(log, BladCelu::BrakBsp);
    log.linia(ZAINST_LOG "cel zidentyfikowany jednoznacznie (dysk, ESP przez SFS, BSP2 na tym samym dysku)");
    return BladCelu::Brak;
}

#if !defined(BRB_ZAINSTALOWANY_8R0)
bool zapisz_stan(CelZainstalowany* cel, const bursztyn_rozruch_stan& nowy, LogSzeregowy& log) {
    auto porazka_zapisu = [&](const char* co) {
        log.tekst(ZAINST_LOG "stan rozruchu NIE zapisany - ");
        log.linia(co);
        return false;
    };
    EFI_BLOCK_IO_PROTOCOL* bio = cel->bio;
    const auto pisz = reinterpret_cast<EFI_BLOCK_WRITE>(bio->WriteBlocks);
    const auto oproznij = reinterpret_cast<EFI_BLOCK_FLUSH>(bio->FlushBlocks);
    if (!pisz || !oproznij || bio->Media->ReadOnly) return porazka_zapisu("nosnik tylko do odczytu");
    // Partycje nie obejmuja LBA 2046/2047 (znajdz_partycje_celu); tablica GPT tez musi konczyc sie przed nimi.
    if (cel->gpt.lba_wpisow + cel->gpt.bloki_tablicy > LBA_STANU_0) return porazka_zapisu("tablica GPT na sektorach stanu");
    if (!rozruch_waliduj_rekord(&nowy)) return porazka_zapisu("niepoprawny rekord");
    for (uint32_t i = 0; i < 2; ++i) {
        const UINT64 lba = LBA_STANU_0 + ((cel->ab.pierwsza_kopia + i) & 1);
        // Te same warunki nosnika co przy odczycie; g_blok to bufor wyrownany do strony.
        if (!czytaj(bio, cel->media, lba, 1, g_blok)) return porazka_zapisu("nosnik niedostepny");
        brb_memcpy(g_blok, &nowy, GPT_BLOK);
        if (EFI_ERROR(pisz(bio, cel->media, lba, GPT_BLOK, g_blok))) return porazka_zapisu("WriteBlocks");
        if (EFI_ERROR(oproznij(bio))) return porazka_zapisu("FlushBlocks");
        brb_memset(g_blok, 0, GPT_BLOK);
        if (!czytaj(bio, cel->media, lba, 1, g_blok) || brb_memcmp(g_blok, &nowy, GPT_BLOK) != 0)
            return porazka_zapisu("odczyt kontrolny");
    }
    cel->ab.stan = nowy;
    log.tekst(ZAINST_LOG "stan rozruchu zapisany, generacja=");
    log.dziesietnie(nowy.generacja);
    log.znak('\n');
    return true;
}

WyborSlotu wybierz_slot_ab(CelZainstalowany* cel, KontrolaSlotu kontrola, void* ctx, LogSzeregowy& log) {
    WyborSlotu w{cel->ab.stan.slot_potwierdzony, false, nullptr};
    const uint8_t kandydat = cel->ab.kandydat;
    if (kandydat > 1 && !cel->ab.wyczerpany) return w;
    bursztyn_rozruch_stan nowy = cel->ab.stan;
    w.odrzucony = cel->ab.wyczerpany ? "poprzednia proba nie zostala potwierdzona"
                                     : kontrola(ctx, kandydat, rozruch_skrot_slotu(&nowy, kandydat));
    if (!w.odrzucony) {
        if (rozruch_zuzyj_probe(&nowy) && zapisz_stan(cel, nowy, log)) {
            w.slot = kandydat;
            w.proba = true;
            log.tekst(ZAINST_LOG "proba uruchomienia slotu ");
            log.znak(kandydat ? 'B' : 'A');
            log.linia(" odnotowana na dysku");
            return w;
        }
        w.odrzucony = "nie zapisano proby na dysku";
    } else if (rozruch_wykonaj_rollback(&nowy)) {
        (void)zapisz_stan(cel, nowy, log);   // nieudany zapis nie blokuje slotu potwierdzonego
    }
    log.tekst(ZAINST_LOG "slot oczekujacy odrzucony - ");
    log.tekst(w.odrzucony);
    log.linia("; start slotu potwierdzonego");
    return w;
}
#endif

const char* opis_bledu_celu(BladCelu b) {
    switch (b) {
        case BladCelu::Brak: return "brak bledu";
        case BladCelu::Firmware: return "brak uslug albo protokolow firmware";
        case BladCelu::SciezkaBrb: return "sciezka urzadzenia niedostepna albo uszkodzona";
        case BladCelu::BrakDysku: return "brak dysku z GPT o dysk_guid";
        case BladCelu::WieleDyskow: return "wiecej niz jeden dysk o dysk_guid";
        case BladCelu::DyskJestNosnikiemBrb: return "dysk o dysk_guid jest nosnikiem BRB";
        case BladCelu::DyskNieStartowy: return "dysk o dysk_guid nie jest dyskiem, z ktorego wystartowal BPR";
        case BladCelu::EspNieStartowa: return "BPR nie wystartowal z partycji esp_guid";
        case BladCelu::Gpt: return "GPT dysku celu";
        case BladCelu::Odczyt: return "odczyt Block I/O nieudany";
        case BladCelu::Stan: return "stan rozruchu";
        case BladCelu::BrakEsp: return "brak systemu plikow ESP na dysku celu";
        case BladCelu::WieleEsp: return "wiele systemow plikow ESP o esp_guid";
        case BladCelu::EspNiejednoznaczna: return "esp_guid na innym dysku albo z innym zakresem";
        case BladCelu::BrakBsp: return "brak partycji BSP2 na dysku celu";
        case BladCelu::WieleBsp: return "wiele partycji BSP2 o bsp_guid";
        case BladCelu::BspNiejednoznaczna: return "bsp_guid na innym dysku albo z innym zakresem";
    }
    return "?";
}

}  // namespace brb
