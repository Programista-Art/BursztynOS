#include "mapa_normalizowana.h"

#include "pamiec_podstawowa.h"

namespace brb {

namespace {

void zapisz32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = uint8_t(v >> (8 * i)); }
void zapisz64(uint8_t* p, uint64_t v) { for (int i = 0; i < 8; ++i) p[i] = uint8_t(v >> (8 * i)); }

bool ram(KlasaNormalizowana k) {
    return k == KlasaNormalizowana::Dostepna || k == KlasaNormalizowana::OdzyskiwalnaPoEbs ||
           k == KlasaNormalizowana::Ladowarka;
}

}  // namespace

KlasaNormalizowana klasa_normalizowana(uint32_t typ_efi, uint64_t atrybuty) {
    KlasaNormalizowana k = KlasaNormalizowana::Nieznana;
    switch (klasyfikuj_typ(typ_efi)) {
        case KlasaPamieci::Wolna: k = KlasaNormalizowana::Dostepna; break;
        case KlasaPamieci::UslugiRozruchowe: k = KlasaNormalizowana::OdzyskiwalnaPoEbs; break;
        case KlasaPamieci::Ladowarka: k = KlasaNormalizowana::Ladowarka; break;
        case KlasaPamieci::UslugiCzasuWykonania: k = KlasaNormalizowana::UslugiRuntime; break;
        case KlasaPamieci::AcpiOdzyskiwalna: k = KlasaNormalizowana::AcpiOdzyskiwalna; break;
        case KlasaPamieci::AcpiNvs: k = KlasaNormalizowana::AcpiNvs; break;
        case KlasaPamieci::Mmio: k = KlasaNormalizowana::Mmio; break;
        case KlasaPamieci::Zarezerwowana: k = KlasaNormalizowana::Zarezerwowana; break;
        case KlasaPamieci::Uszkodzona: k = KlasaNormalizowana::Uszkodzona; break;
        case KlasaPamieci::Trwala: k = KlasaNormalizowana::Trwala; break;
        case KlasaPamieci::Nieprzyjeta: k = KlasaNormalizowana::Niezaakceptowana; break;
        case KlasaPamieci::Nieznana: k = KlasaNormalizowana::Nieznana; break;
    }
    // UEFI 2.10, 7.2: EFI_MEMORY_RUNTIME = pamiec potrzebna uslugom runtime po EBS - nigdy RAM systemu.
    if ((atrybuty & MN_ATRYBUT_RUNTIME) && ram(k)) k = KlasaNormalizowana::UslugiRuntime;
    return k;
}

uint32_t typ_mb2(KlasaNormalizowana k) {
    switch (k) {
        case KlasaNormalizowana::Dostepna:
        case KlasaNormalizowana::OdzyskiwalnaPoEbs:
        case KlasaNormalizowana::Ladowarka: return 1;
        case KlasaNormalizowana::AcpiOdzyskiwalna: return 3;
        case KlasaNormalizowana::AcpiNvs: return 4;
        case KlasaNormalizowana::Uszkodzona: return 5;
        default: return 2;
    }
}

const char* nazwa_klasy_normalizowanej(KlasaNormalizowana k) {
    switch (k) {
        case KlasaNormalizowana::Dostepna: return "dostepna";
        case KlasaNormalizowana::OdzyskiwalnaPoEbs: return "odzyskiwalna-po-EBS";
        case KlasaNormalizowana::Ladowarka: return "ladowarka";
        case KlasaNormalizowana::UslugiRuntime: return "runtime";
        case KlasaNormalizowana::AcpiOdzyskiwalna: return "acpi-odzyskiwalna";
        case KlasaNormalizowana::AcpiNvs: return "acpi-nvs";
        case KlasaNormalizowana::Zarezerwowana: return "zarezerwowana";
        case KlasaNormalizowana::Mmio: return "mmio";
        case KlasaNormalizowana::Uszkodzona: return "uszkodzona";
        case KlasaNormalizowana::Trwala: return "trwala";
        case KlasaNormalizowana::Niezaakceptowana: return "niezaakceptowana";
        case KlasaNormalizowana::Nieznana: return "nieznana";
    }
    return "?";
}

const char* opis_bledu_normalizacji(BladNormalizacji b) {
    switch (b) {
        case BladNormalizacji::Brak: return "brak bledu";
        case BladNormalizacji::BrakDanych: return "brak danych mapy";
        case BladNormalizacji::ZaMaloMiejsca: return "za malo miejsca na mape znormalizowana";
        case BladNormalizacji::PozaZakresem: return "zakres powyzej 2^52";
        case BladNormalizacji::Nakladanie: return "nakladajace sie deskryptory";
        case BladNormalizacji::ZaDuzoZakresowRam: return "za duzo zakresow RAM dla PMM jadra (>128)";
        case BladNormalizacji::BuforMb2ZaMaly: return "bufor tagu mapy MB2 za maly";
    }
    return "?";
}

BladNormalizacji normalizuj_mape(const WidokMapy& w, uint64_t klucz, MapaNormalizowana* m) {
    if (!m || !m->zakresy || (!w.dane && w.liczba)) return BladNormalizacji::BrakDanych;
    m->liczba = 0;
    m->deskryptory = w.liczba;
    m->scalone = 0;
    m->luki = 0;
    m->bajty_luk = 0;
    m->klucz = klucz;
    for (auto& s : m->strony_klasy) s = 0;
    if (w.liczba > m->pojemnosc) return BladNormalizacji::ZaMaloMiejsca;
    // (1) przeksztalcenie + (2) wstawianie w kolejnosci adresow.
    for (uint32_t i = 0; i < w.liczba; ++i) {
        const WpisMapy e = wpis(w, i);
        if (e.koniec > MN_LIMIT_ADRESU || e.koniec <= e.poczatek) return BladNormalizacji::PozaZakresem;
        ZakresNormalizowany z{e.poczatek, e.koniec, e.atrybuty, e.typ, klasa_normalizowana(e.typ, e.atrybuty), {0, 0, 0}};
        uint32_t j = m->liczba;
        while (j > 0 && m->zakresy[j - 1].poczatek > z.poczatek) {
            m->zakresy[j] = m->zakresy[j - 1];
            --j;
        }
        m->zakresy[j] = z;
        ++m->liczba;
    }
    // (3) nakladanie + (4) scalanie + (5) luki.
    uint32_t n = 0;
    for (uint32_t i = 0; i < m->liczba; ++i) {
        const ZakresNormalizowany z = m->zakresy[i];
        if (n > 0) {
            ZakresNormalizowany& p = m->zakresy[n - 1];
            if (z.poczatek < p.koniec) return BladNormalizacji::Nakladanie;
            if (z.poczatek > p.koniec) {
                ++m->luki;
                m->bajty_luk += z.poczatek - p.koniec;
            } else if (z.klasa == p.klasa && z.typ_efi == p.typ_efi && z.atrybuty == p.atrybuty) {
                p.koniec = z.koniec;
                ++m->scalone;
                continue;
            }
        }
        m->zakresy[n++] = z;
    }
    m->liczba = n;
    for (uint32_t i = 0; i < n; ++i)
        m->strony_klasy[uint8_t(m->zakresy[i].klasa)] += (m->zakresy[i].koniec - m->zakresy[i].poczatek) / MAPA_STRONA;
    return BladNormalizacji::Brak;
}

bool klasa_zakresu(const MapaNormalizowana& m, uint64_t p, uint64_t n, KlasaNormalizowana* klasa) {
    uint64_t k = 0;
    if (n == 0 || p > ~0ULL - n) return false;
    k = p + n;
    uint64_t kursor = p;
    bool znaleziono = false;
    KlasaNormalizowana kl = KlasaNormalizowana::Nieznana;
    for (uint32_t i = 0; i < m.liczba && kursor < k; ++i) {
        const ZakresNormalizowany& z = m.zakresy[i];
        if (z.koniec <= kursor) continue;
        if (z.poczatek > kursor) return false;   // luka
        if (znaleziono && z.klasa != kl) return false;
        kl = z.klasa;
        znaleziono = true;
        kursor = z.koniec;
    }
    if (kursor < k || !znaleziono) return false;
    if (klasa) *klasa = kl;
    return true;
}

bool przecina_klase(const MapaNormalizowana& m, uint64_t p, uint64_t n, KlasaNormalizowana klasa) {
    if (n == 0 || p > ~0ULL - n) return true;
    for (uint32_t i = 0; i < m.liczba; ++i) {
        const ZakresNormalizowany& z = m.zakresy[i];
        if (z.klasa == klasa && z.poczatek < p + n && p < z.koniec) return true;
    }
    return false;
}

uint32_t maks_rozmiar_tagu_mapy(uint32_t zakresy) { return MN_NAGLOWEK_MB2 + zakresy * MN_ROZMIAR_WPISU_MB2; }

BladNormalizacji zapisz_tag_mapy_mb2(const MapaNormalizowana& m, uint8_t* cel, uint32_t pojemnosc, uint32_t* rozmiar,
                                     uint32_t* zakresy_ram) {
    if (!rozmiar) return BladNormalizacji::BrakDanych;
    *rozmiar = 0;
    if (zakresy_ram) *zakresy_ram = 0;
    if (pojemnosc < MN_NAGLOWEK_MB2) return BladNormalizacji::BuforMb2ZaMaly;
    uint32_t off = MN_NAGLOWEK_MB2;
    uint32_t ram_n = 0;
    uint64_t ost_p = 0, ost_k = 0;
    uint32_t ost_t = 0;
    bool otwarty = false;
    auto wypchnij = [&]() -> bool {
        if (!otwarty) return true;
        if (pojemnosc - off < MN_ROZMIAR_WPISU_MB2) return false;
        if (cel) {
            zapisz64(cel + off, ost_p);
            zapisz64(cel + off + 8, ost_k - ost_p);
            zapisz32(cel + off + 16, ost_t);
            zapisz32(cel + off + 20, 0);
        }
        off += MN_ROZMIAR_WPISU_MB2;
        if (ost_t == 1 && ost_p < MN_LIMIT_PMM) ++ram_n;
        return true;
    };
    for (uint32_t i = 0; i < m.liczba; ++i) {
        const ZakresNormalizowany& z = m.zakresy[i];
        const uint32_t t = typ_mb2(z.klasa);
        if (otwarty && t == ost_t && z.poczatek == ost_k) {
            ost_k = z.koniec;
            continue;
        }
        if (!wypchnij()) return BladNormalizacji::BuforMb2ZaMaly;
        ost_p = z.poczatek;
        ost_k = z.koniec;
        ost_t = t;
        otwarty = true;
    }
    if (!wypchnij()) return BladNormalizacji::BuforMb2ZaMaly;
    if (cel) {
        zapisz32(cel, 6);
        zapisz32(cel + 4, off);
        zapisz32(cel + 8, MN_ROZMIAR_WPISU_MB2);
        zapisz32(cel + 12, 0);   // entry_version = 0
    }
    *rozmiar = off;
    if (zakresy_ram) *zakresy_ram = ram_n;
    if (ram_n > MN_MAKS_RAM_JADRA) return BladNormalizacji::ZaDuzoZakresowRam;
    return BladNormalizacji::Brak;
}

}  // namespace brb
