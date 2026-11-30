#include "kontrakt_natywny.h"

#include "pamiec_podstawowa.h"

namespace brb {

namespace KP = KontraktPamieci;

namespace {

constexpr uint64_t MASKA = 0x000FFFFFFFFFF000ULL;

bool dodaj(KP::KontraktV1* k, uint64_t p, uint64_t n, uint32_t r, uint32_t z, uint32_t f) {
    if (k->liczba_zakresow >= KP::MAKS_ZAKRESOW) return false;
    k->zakresy[k->liczba_zakresow++] = KP::Zakres{p, n, r, z, f, 0};
    return true;
}

struct KontekstTlumacza {
    const DostepKontraktu* d;
};

// Ramka tablicy czytelna wylacznie, gdy lezy w zakresie TABLICE_STRON_ROZRUCHU kontraktu (regula pmm.cpp).
const uint64_t* ramka(const KP::KontraktV1& k, const DostepKontraktu& d, uint64_t pa) {
    bool opisana = false;
    for (uint32_t i = 0; i < k.liczba_zakresow && i < KP::MAKS_ZAKRESOW; ++i) {
        const KP::Zakres& z = k.zakresy[i];
        if (z.rodzaj == KP::RODZAJ_TABLICE_STRON_ROZRUCHU && Adresy::zakres_zawiera(z.poczatek, z.dlugosc, pa, 4096))
            opisana = true;
    }
    if (!opisana) return nullptr;
    return reinterpret_cast<const uint64_t*>(d.czytaj(d.kontekst, pa, 4096));
}

bool tlumacz(const KP::KontraktV1& k, const DostepKontraktu& d, uint64_t va, uint64_t* pa) {
    uint64_t t = k.cr3_rozruchu & MASKA;
    for (int poziom = 4; poziom >= 1; --poziom) {
        const uint64_t* tab = ramka(k, d, t);
        if (!tab) return false;
        uint64_t e = 0;
        brb_memcpy(&e, tab + ((va >> (12 + 9 * (poziom - 1))) & 511), 8);
        if (!(e & 1)) return false;
        if (poziom == 4 && (e & (1ULL << 7))) return false;   // PS w PML4E: bit zarezerwowany, nie wskaznik tablicy
        if (poziom > 1 && poziom < 4 && (e & (1ULL << 7))) {   // strona 1 GiB / 2 MiB
            const uint64_t rozmiar = 1ULL << (12 + 9 * (poziom - 1));
            *pa = (e & MASKA & ~(rozmiar - 1)) | (va & (rozmiar - 1));
            return true;
        }
        t = e & MASKA;
    }
    *pa = t | (va & 0xFFF);
    return true;
}

}  // namespace

BladKontraktu zbuduj_kontrakt(const DaneKontraktu& d, KP::KontraktV1* k, KP::Blad* blad_jadra) {
    if (blad_jadra) *blad_jadra = KP::Blad::OK;
    if (!k || !d.uklad || !d.uklad->poprawny || d.mbi_pa == 0 || (d.liczba_zasobow && !d.zasoby)) return BladKontraktu::BrakDanych;
    brb_memset(k, 0, sizeof(*k));
    const ObrazJadra::Uklad& u = *d.uklad;
    k->sygnatura = KP::SYGNATURA;
    k->wersja = KP::WERSJA;
    k->rozmiar = sizeof(KP::KontraktV1);
    k->zrodlo = KP::ZRODLO_NATYWNE_64;
    k->flagi = KP::FLAGA_TOZSAMOSC_ZASOBOW;
    k->model_podkladu = KP::PODKLAD_CIAGLY;
    k->jadro_baza_wirtualna = u.va_poczatek;
    k->jadro_baza_fizyczna = u.pa_poczatek;
    k->jadro_rozmiar = ObrazJadra::rozmiar_obrazu(u);
    k->cr3_rozruchu = d.cr3 & ObrazJadra::MASKA_ADRESU_4K;
    k->mapa_adres = d.mapa_pa;
    k->mapa_rozmiar = d.mapa_rozmiar;
    k->mapa_format = KP::MAPA_MB2_TAG6;
    k->mapa_rozmiar_wpisu = 24;
    k->informacje_adres = d.mbi_pa;
    k->informacje_rozmiar = d.mbi_rozmiar;
    k->liczba_segmentow = u.liczba_segmentow;
    for (uint32_t i = 0; i < u.liczba_segmentow && i < KP::MAKS_SEGMENTOW; ++i) k->segmenty[i] = u.segmenty[i];
    if (!dodaj(k, u.pa_poczatek, k->jadro_rozmiar, KP::RODZAJ_OBRAZ_JADRA, KP::ZYCIE_TRWALE, 0) ||
        !dodaj(k, d.mbi_pa, d.mbi_rozmiar, KP::RODZAJ_INFORMACJE_ROZRUCHU, KP::ZYCIE_TRWALE, KP::ZAKRES_DOSTEP_TOZSAMOSCIOWY))
        return BladKontraktu::ZaDuzoZakresow;
    for (uint32_t i = 0; i < d.liczba_zasobow; ++i) {
        const ZasobKontraktu& z = d.zasoby[i];
        if (!dodaj(k, z.pa, z.dlugosc, z.rodzaj, z.zycie, z.flagi)) return BladKontraktu::ZaDuzoZakresow;
    }
    const KP::Blad b = KP::waliduj(k, sizeof(*k), nullptr, nullptr);
    if (blad_jadra) *blad_jadra = b;
    return b == KP::Blad::OK ? BladKontraktu::Brak : BladKontraktu::Walidacja;
}

KP::OczekiwanyObraz oczekiwany_z_ukladu(const ObrazJadra::Uklad& u) {
    KP::OczekiwanyObraz o{};
    o.va_poczatek = u.va_poczatek;
    o.rozmiar = ObrazJadra::rozmiar_obrazu(u);
    o.liczba_segmentow = u.liczba_segmentow;
    for (uint32_t i = 0; i < u.liczba_segmentow && i < KP::MAKS_SEGMENTOW; ++i) o.segmenty[i] = u.segmenty[i];
    return o;
}

WynikKontraktu weryfikuj_kontrakt_jadrem(uint64_t pa_kontraktu, uint64_t cr3, const KP::OczekiwanyObraz& ocz,
                                         const DostepKontraktu& d, KP::KontraktV1* kopia) {
    WynikKontraktu w{BladKontraktu::Brak, KP::Blad::OK, 0};
    if (!d.czytaj || !kopia) return {BladKontraktu::BrakDanych, KP::Blad::OK, 0};
    ObrazJadra::Uklad u{};
    const DostepKontraktu* pd = &d;
    w.blad_jadra = KP::przyjmij_kontrakt_natywny(
        pa_kontraktu, cr3, ocz, [pd](uint64_t pa, uint64_t n) { return pd->czytaj(pd->kontekst, pa, n); },
        [pd](const KP::KontraktV1& k, uint64_t va, uint64_t* pa) { return tlumacz(k, *pd, va, pa); }, kopia, &u);
    if (w.blad_jadra != KP::Blad::OK) return {BladKontraktu::Przyjecie, w.blad_jadra, pa_kontraktu};
    const KP::KontraktV1& k = *kopia;
    if (!KP::zasob_tozsamosciowy(k, k.mapa_adres, k.mapa_rozmiar) ||
        !KP::zasob_tozsamosciowy(k, k.informacje_adres, k.informacje_rozmiar))
        return {BladKontraktu::NieczytelnyPrzedVmm, KP::Blad::OK, k.mapa_adres};
    const uint8_t* mapa = d.czytaj(d.kontekst, k.mapa_adres, k.mapa_rozmiar);
    if (!mapa) return {BladKontraktu::NieczytelnyPrzedVmm, KP::Blad::MAPA_NIEPOPRAWNA, k.mapa_adres};
    for (uint32_t i = 0; i < k.liczba_zakresow; ++i) {
        const KP::Zakres& z = k.zakresy[i];
        const bool ram = z.rodzaj == KP::RODZAJ_OBRAZ_JADRA || z.rodzaj == KP::RODZAJ_TABLICE_STRON_ROZRUCHU ||
                         z.rodzaj == KP::RODZAJ_ODZYSKIWALNY_ROZRUCHU;   // pmm.cpp wymaga_pokrycia_ram
        if (ram) {
            const KP::WynikKlasyfikacji c = KP::klasyfikuj_wobec_mapy_mb2(mapa, k.mapa_rozmiar, z.poczatek, z.dlugosc);
            if (c.blad != KP::Blad::OK) return {BladKontraktu::PokrycieRam, c.blad, c.adres};
        }
        if ((z.rodzaj == KP::RODZAJ_MODUL || z.rodzaj == KP::RODZAJ_INFORMACJE_ROZRUCHU) &&
            !ObrazJadra::tozsamosc_bezpieczna(u, z.poczatek, z.dlugosc))
            return {BladKontraktu::TozsamoscPoVmm, KP::Blad::OK, z.poczatek};
    }
    if (!ObrazJadra::tozsamosc_bezpieczna(u, k.informacje_adres, k.informacje_rozmiar))
        return {BladKontraktu::TozsamoscPoVmm, KP::Blad::OK, k.informacje_adres};
    return w;
}

const char* opis_bledu_kontraktu(BladKontraktu b) {
    switch (b) {
        case BladKontraktu::Brak: return "brak bledu";
        case BladKontraktu::BrakDanych: return "brak danych kontraktu";
        case BladKontraktu::ZaDuzoZakresow: return "za duzo zakresow kontraktu";
        case BladKontraktu::Walidacja: return "kontrakt odrzucony przez walidator jadra";
        case BladKontraktu::Przyjecie: return "przyjmij_kontrakt_natywny (kod jadra) odrzucil kontrakt";
        case BladKontraktu::PokrycieRam: return "zasob wymagajacy RAM nie lezy w calosci na typie 1";
        case BladKontraktu::TozsamoscPoVmm: return "MBI/modul poza tozsamoscia planu bazowego jadra";
        case BladKontraktu::NieczytelnyPrzedVmm: return "mapa/MBI nieczytelne przed VMM";
    }
    return "?";
}

}  // namespace brb
