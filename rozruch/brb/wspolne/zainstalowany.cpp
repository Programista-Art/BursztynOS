#include "zainstalowany.h"

#include "arytmetyka.h"
#include "pamiec_podstawowa.h"
#include "../../../jadro/aktualizacja/aktualizacja_rozruch.h"

namespace brb {

const Guid GUID_TYP_ESP = {{0x28, 0x73, 0x2a, 0xc1, 0x1f, 0xf8, 0xd2, 0x11, 0xba, 0x4b, 0x00, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b}};
const Guid GUID_TYP_BSP = {{0x3c, 0xe7, 0x1f, 0xb2, 0x14, 0x04, 0x85, 0x45, 0xbd, 0x07, 0x8a, 0xb4, 0x98, 0x0f, 0x9c, 0x88}};

namespace {

int hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;   // wielkie litery celowo odrzucane (jedna postac kanoniczna)
}

// Kolejnosc bajtow tekstu -> postac dyskowa: pola 1-3 little-endian, pola 4-5 big-endian.
constexpr uint8_t KOLEJNOSC[GUID_B] = {3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15};

bool zakresy_nakladaja(uint64_t a0, uint64_t a1, uint64_t b0, uint64_t b1) { return a0 <= b1 && b0 <= a1; }

}  // namespace

bool guid_rowne(const Guid& a, const Guid& b) {
    uint8_t r = 0;
    for (uint32_t i = 0; i < GUID_B; ++i) r = uint8_t(r | (a.b[i] ^ b.b[i]));
    return r == 0;
}

bool guid_zerowy(const Guid& g) {
    uint8_t r = 0;
    for (uint32_t i = 0; i < GUID_B; ++i) r = uint8_t(r | g.b[i]);
    return r == 0;
}

bool guid_z_tekstu(const char* s, uint32_t n, Guid* wy) {
    if (!s || !wy || n != GUID_TEKST) return false;
    uint8_t surowe[GUID_B];
    uint32_t k = 0;
    for (uint32_t i = 0; i < GUID_TEKST;) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (s[i] != '-') return false;
            ++i;
            continue;
        }
        const int h = hex(s[i]), l = hex(s[i + 1]);
        if (h < 0 || l < 0) return false;
        surowe[k++] = uint8_t(h * 16 + l);
        i += 2;
    }
    if (k != GUID_B) return false;
    Guid g;
    for (uint32_t i = 0; i < GUID_B; ++i) g.b[i] = surowe[KOLEJNOSC[i]];
    if (guid_zerowy(g)) return false;
    *wy = g;
    return true;
}

void guid_na_tekst(const Guid& g, char wy[GUID_TEKST + 1]) {
    static const char H[] = "0123456789abcdef";
    uint8_t surowe[GUID_B];
    for (uint32_t i = 0; i < GUID_B; ++i) surowe[KOLEJNOSC[i]] = g.b[i];
    uint32_t o = 0;
    for (uint32_t i = 0; i < GUID_B; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) wy[o++] = '-';
        wy[o++] = H[surowe[i] >> 4];
        wy[o++] = H[surowe[i] & 15];
    }
    wy[o] = 0;
}

bool skrot_z_tekstu(const char* s, uint32_t n, uint8_t wy[SKROT_B]) {
    if (!s || !wy || n != SKROT_TEKST) return false;
    uint8_t t[SKROT_B];
    uint8_t lub = 0;
    for (uint32_t i = 0; i < SKROT_B; ++i) {
        const int h = hex(s[2 * i]), l = hex(s[2 * i + 1]);
        if (h < 0 || l < 0) return false;
        t[i] = uint8_t(h * 16 + l);
        lub = uint8_t(lub | t[i]);
    }
    if (lub == 0) return false;
    for (uint32_t i = 0; i < SKROT_B; ++i) wy[i] = t[i];
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
BladGpt waliduj_naglowek_gpt(const uint8_t* s, uint32_t rozmiar_bloku, uint64_t ostatni_blok, NaglowekGpt* wy) {
    if (!s || !wy) return BladGpt::Sygnatura;
    if (rozmiar_bloku != GPT_BLOK) return BladGpt::RozmiarBloku;
    if (ostatni_blok < 4096 || ostatni_blok == ~0ull) return BladGpt::ZaMalyDysk;   // >= 2 MiB, stan + GPT
    static const char SYG[8] = {'E', 'F', 'I', ' ', 'P', 'A', 'R', 'T'};
    for (uint32_t i = 0; i < 8; ++i)
        if (s[i] != uint8_t(SYG[i])) return BladGpt::Sygnatura;
    if (le32(s + 8) != 0x00010000u) return BladGpt::Rewizja;
    const uint32_t rozmiar = le32(s + 12);
    if (rozmiar < 92 || rozmiar > GPT_BLOK) return BladGpt::RozmiarNaglowka;
    if (le32(s + 20) != 0) return BladGpt::Zarezerwowane;
    uint8_t kopia[GPT_BLOK];
    brb_memcpy(kopia, s, rozmiar);
    kopia[16] = kopia[17] = kopia[18] = kopia[19] = 0;
    if (rozruch_oblicz_crc32(kopia, rozmiar) != le32(s + 16)) return BladGpt::CrcNaglowka;
    if (le64(s + 24) != 1) return BladGpt::MyLba;
    if (le64(s + 32) != ostatni_blok) return BladGpt::AlternateLba;
    const uint64_t pierwszy = le64(s + 40), ostatni = le64(s + 48);
    const uint64_t lba_wpisow = le64(s + 72);
    const uint32_t liczba = le32(s + 80), rozmiar_wpisu = le32(s + 84);
    if (rozmiar_wpisu != GPT_WPIS) return BladGpt::RozmiarWpisu;
    if (liczba == 0 || liczba > GPT_MAKS_WPISOW) return BladGpt::LiczbaWpisow;
    const uint32_t bajty = liczba * GPT_WPIS;
    const uint32_t bloki = (bajty + GPT_BLOK - 1) / GPT_BLOK;
    // Tablica: za naglowkiem (LBA >= 2), przed pierwszym blokiem uzytkowym.
    uint64_t koniec_tablicy;
    if (lba_wpisow < 2 || !dodaj_u64(lba_wpisow, bloki, &koniec_tablicy)) return BladGpt::TablicaWpisow;
    if (pierwszy > ostatni || koniec_tablicy > pierwszy) return BladGpt::ZakresUzytkowy;
    // Zakres uzytkowy przed kopia zapasowa (tablica kopii + naglowek kopii na koncu dysku).
    if (ostatni >= ostatni_blok - bloki) return BladGpt::ZakresUzytkowy;
    for (uint32_t i = 0; i < GUID_B; ++i) wy->dysk.b[i] = s[56 + i];
    if (guid_zerowy(wy->dysk)) return BladGpt::WpisNiepoprawny;
    wy->pierwszy_uzytkowy = pierwszy;
    wy->ostatni_uzytkowy = ostatni;
    wy->lba_wpisow = lba_wpisow;
    wy->liczba_wpisow = liczba;
    wy->crc_wpisow = le32(s + 88);
    wy->bajty_tablicy = bajty;
    wy->bloki_tablicy = bloki;
    return BladGpt::Brak;
}

BladGpt znajdz_partycje_celu(const uint8_t* w, uint64_t dl, const NaglowekGpt& n, const Guid& esp, const Guid& bsp,
                             PartycjaGpt* we, PartycjaGpt* wb) {
    if (!w || !we || !wb || n.liczba_wpisow == 0 || n.liczba_wpisow > GPT_MAKS_WPISOW || dl < n.bajty_tablicy)
        return BladGpt::TablicaWpisow;
    if (guid_rowne(esp, bsp)) return BladGpt::GuidyCeluRowne;
    if (rozruch_oblicz_crc32(w, n.bajty_tablicy) != n.crc_wpisow) return BladGpt::CrcWpisow;
    uint32_t esp_ile = 0, bsp_ile = 0;
    for (uint32_t i = 0; i < n.liczba_wpisow; ++i) {
        const uint8_t* e = w + uint64_t(i) * GPT_WPIS;
        Guid typ, uni;
        for (uint32_t q = 0; q < GUID_B; ++q) { typ.b[q] = e[q]; uni.b[q] = e[16 + q]; }
        if (guid_zerowy(typ)) continue;   // wpis nieuzywany
        const uint64_t a = le64(e + 32), b = le64(e + 40);
        if (a > b || a < n.pierwszy_uzytkowy || b > n.ostatni_uzytkowy || guid_zerowy(uni)) return BladGpt::WpisNiepoprawny;
        if (zakresy_nakladaja(a, b, LBA_STANU_0, LBA_STANU_1)) return BladGpt::KolizjaStanu;
        for (uint32_t j = 0; j < i; ++j) {
            const uint8_t* f = w + uint64_t(j) * GPT_WPIS;
            Guid typ2, uni2;
            for (uint32_t q = 0; q < GUID_B; ++q) { typ2.b[q] = f[q]; uni2.b[q] = f[16 + q]; }
            if (guid_zerowy(typ2)) continue;
            if (guid_rowne(uni, uni2)) return BladGpt::GuidPowtorzony;
            if (zakresy_nakladaja(a, b, le64(f + 32), le64(f + 40))) return BladGpt::Nakladanie;
        }
        PartycjaGpt p{i, a, b, typ, uni};
        if (guid_rowne(uni, esp)) {
            if (!guid_rowne(typ, GUID_TYP_ESP)) return BladGpt::TypEsp;
            *we = p;
            ++esp_ile;
        } else if (guid_rowne(uni, bsp)) {
            if (!guid_rowne(typ, GUID_TYP_BSP)) return BladGpt::TypBsp;
            *wb = p;
            ++bsp_ile;
        }
    }
    if (esp_ile != 1) return BladGpt::BrakEsp;     // > 1 wykluczone wyzej (GuidPowtorzony)
    if (bsp_ile != 1) return BladGpt::BrakBsp;
    return BladGpt::Brak;
}

const char* opis_bledu_gpt(BladGpt b) {
    switch (b) {
        case BladGpt::Brak: return "brak bledu";
        case BladGpt::RozmiarBloku: return "rozmiar bloku inny niz 512 B";
        case BladGpt::ZaMalyDysk: return "dysk za maly";
        case BladGpt::Sygnatura: return "brak sygnatury EFI PART";
        case BladGpt::Rewizja: return "nieobslugiwana rewizja GPT";
        case BladGpt::RozmiarNaglowka: return "niepoprawny rozmiar naglowka";
        case BladGpt::Zarezerwowane: return "niezerowe pole zarezerwowane";
        case BladGpt::CrcNaglowka: return "CRC32 naglowka niezgodne";
        case BladGpt::MyLba: return "MyLBA != 1";
        case BladGpt::AlternateLba: return "AlternateLBA != ostatni blok";
        case BladGpt::ZakresUzytkowy: return "niepoprawny zakres uzytkowy";
        case BladGpt::TablicaWpisow: return "niepoprawne polozenie tablicy wpisow";
        case BladGpt::RozmiarWpisu: return "rozmiar wpisu inny niz 128 B";
        case BladGpt::LiczbaWpisow: return "niepoprawna liczba wpisow";
        case BladGpt::CrcWpisow: return "CRC32 tablicy wpisow niezgodne";
        case BladGpt::WpisNiepoprawny: return "niepoprawny wpis partycji";
        case BladGpt::GuidPowtorzony: return "powtorzony unikalny GUID partycji";
        case BladGpt::Nakladanie: return "partycje nakladaja sie";
        case BladGpt::KolizjaStanu: return "partycja obejmuje sektory stanu LBA 2046/2047";
        case BladGpt::BrakEsp: return "brak partycji ESP o GUID z konfiguracji";
        case BladGpt::BrakBsp: return "brak partycji BSP2 o GUID z konfiguracji";
        case BladGpt::TypEsp: return "partycja esp_guid nie ma typu ESP";
        case BladGpt::TypBsp: return "partycja bsp_guid nie ma typu Bursztyn OS";
        case BladGpt::GuidyCeluRowne: return "esp_guid == bsp_guid";
    }
    return "?";
}

// ---------------------------------------------------------------------------------------------------------------
WynikStanu rozstrzygnij_stan(const uint8_t k0b[512], const uint8_t k1b[512]) {
    WynikStanu w{BladStanu::ObieKopieUszkodzone, 0xFF, 0, 0};
    bursztyn_rozruch_stan k0, k1, wybrana;
    brb_memcpy(&k0, k0b, sizeof(k0));
    brb_memcpy(&k1, k1b, sizeof(k1));
    const bool p0 = rozruch_waliduj_rekord(&k0), p1 = rozruch_waliduj_rekord(&k1);
    w.kopie_poprawne = uint8_t((p0 ? 1 : 0) | (p1 ? 2 : 0));
    if (!p0 && !p1) return w;
    // Rowna generacja i rozna tresc: semantyka jadra rozstrzyga "na korzysc stanu bezpiecznego" (w tym A) - 8-R0
    // tego NIE robi (brak domyslnego A przy niejednoznacznosci).
    if (p0 && p1 && k0.generacja == k1.generacja && brb_memcmp(&k0, &k1, sizeof(k0)) != 0) {
        w.blad = BladStanu::Niejednoznaczny;
        return w;
    }
    if (!rozruch_wybierz_poprawna_kopie(&k0, &k1, &wybrana)) return w;   // nieosiagalne (p0 || p1)
    w.generacja = wybrana.generacja;
    if (wybrana.slot_oczekujacy != BURSZTYN_SLOT_NIEZNANY) {
        w.blad = BladStanu::SlotOczekujacy;
        return w;
    }
    w.slot = wybrana.slot_potwierdzony;   // A albo B (rozruch_waliduj_rekord)
    w.blad = BladStanu::Brak;
    return w;
}

StanAb rozstrzygnij_ab(const uint8_t k0b[512], const uint8_t k1b[512]) {
    StanAb w;
    brb_memset(&w, 0, sizeof(w));
    w.kandydat = BURSZTYN_SLOT_NIEZNANY;
    const WynikStanu s = rozstrzygnij_stan(k0b, k1b);
    w.kopie_poprawne = s.kopie_poprawne;
    w.blad = s.blad == BladStanu::SlotOczekujacy ? BladStanu::Brak : s.blad;
    if (w.blad != BladStanu::Brak) return w;
    bursztyn_rozruch_stan k0, k1;
    brb_memcpy(&k0, k0b, sizeof(k0));
    brb_memcpy(&k1, k1b, sizeof(k1));
    (void)rozruch_wybierz_poprawna_kopie(&k0, &k1, &w.stan);
    w.pierwsza_kopia = s.kopie_poprawne == 1 || (s.kopie_poprawne == 3 && int64_t(k0.generacja - k1.generacja) > 0) ? 1 : 0;
    if (w.stan.stan_oczekujacego == BURSZTYN_STAN_OCZEKUJACY) {
        if (w.stan.licznik_prob < w.stan.maks_prob) w.kandydat = w.stan.slot_oczekujacy;
        else w.wyczerpany = true;
    }
    return w;
}

const char* opis_bledu_stanu(BladStanu b) {
    switch (b) {
        case BladStanu::Brak: return "brak bledu";
        case BladStanu::ObieKopieUszkodzone: return "obie kopie stanu LBA 2046/2047 niepoprawne";
        case BladStanu::Niejednoznaczny: return "kopie stanu o rownej generacji roznia sie (niejednoznacznosc)";
        case BladStanu::SlotOczekujacy: return "slot oczekujacy (aktywacja/licznik/rollback) nieobslugiwany";
    }
    return "?";
}

// ---------------------------------------------------------------------------------------------------------------
bool sciezka_przejdz(const uint8_t* dp, uint32_t maks, SciezkaUrzadzenia* wy) {
    if (!dp || !wy) return false;
    if (maks > DP_MAKS_DLUGOSC) maks = DP_MAKS_DLUGOSC;
    uint32_t o = 0, poprzedni = ~0u, wezly = 0;
    for (;;) {
        if (o + 4 > maks || ++wezly > DP_MAKS_WEZLOW + 1) return false;
        const uint32_t d = uint32_t(dp[o + 2]) | (uint32_t(dp[o + 3]) << 8);
        if (d < 4 || o + d > maks) return false;
        if (dp[o] == 0x7F && dp[o + 1] == 0xFF) {
            if (d != 4) return false;
            break;
        }
        if (dp[o] == 0x7F) return false;   // koniec instancji (0x7F/0x01) - sciezki wieloinstancyjne odrzucane
        poprzedni = o;
        o += d;
    }
    wy->dlugosc_bez_konca = o;
    wy->ostatni = poprzedni;
    wy->wezly = wezly - 1;
    return true;
}

bool sciezka_prefiks(const uint8_t* a, uint32_t na, const uint8_t* b, uint32_t nb) {
    if (!a || !b || na > nb) return false;
    if (brb_memcmp(a, b, na) != 0) return false;
    if (na == nb) return true;
    // Granica wezla: a konczy sie dokladnie na poczatku wezla b (spacer po b od poczatku).
    uint32_t o = 0;
    while (o < na) {
        if (o + 4 > nb) return false;
        const uint32_t d = uint32_t(b[o + 2]) | (uint32_t(b[o + 3]) << 8);
        if (d < 4) return false;
        o += d;
    }
    return o == na;
}

DopasowanieHd dopasuj_hd(const uint8_t* dp, uint32_t maks, const uint8_t* dysk, uint32_t dl_dysku, const Guid& g,
                         uint64_t pierwszy, uint64_t ostatni) {
    SciezkaUrzadzenia s;
    if (!sciezka_przejdz(dp, maks, &s) || s.ostatni == ~0u) return DopasowanieHd::Niepoprawna;
    const uint8_t* h = dp + s.ostatni;
    const uint32_t d = uint32_t(h[2]) | (uint32_t(h[3]) << 8);
    if (h[0] != 0x04 || h[1] != 0x01 || d != DP_HD_DLUGOSC || h[40] != 0x02 || h[41] != 0x02) return DopasowanieHd::NieHd;
    Guid podpis;
    for (uint32_t i = 0; i < GUID_B; ++i) podpis.b[i] = h[24 + i];
    if (!guid_rowne(podpis, g)) return DopasowanieHd::InnyGuid;
    // Wezly przed HD musza byc IDENTYCZNE ze sciezka dysku celu (ani krotsze, ani dluzsze).
    if (s.ostatni != dl_dysku || !dysk || brb_memcmp(dp, dysk, dl_dysku) != 0) return DopasowanieHd::TenGuidInnyDysk;
    if (le64(h + 8) != pierwszy || ostatni < pierwszy || le64(h + 16) != ostatni - pierwszy + 1)
        return DopasowanieHd::TenGuidInnyZakres;
    return DopasowanieHd::Pasuje;
}

}  // namespace brb
