#include "finalizacja_mapy.h"

namespace brb {

namespace KP = KontraktPamieci;

PlanPojemnosci planuj_pojemnosc(uint32_t deskryptory, uint64_t krok) {
    const uint32_t zapas = deskryptory > FINALIZACJA_MIN_ZAPAS ? deskryptory : FINALIZACJA_MIN_ZAPAS;
    PlanPojemnosci p{};
    p.zakresy = deskryptory + zapas;
    p.bajty_firmware = uint64_t(p.zakresy) * krok;
    p.maks_tag_mapy = maks_rozmiar_tagu_mapy(p.zakresy);
    return p;
}

BladFinalizacji finalizuj_mape(Finalizacja* f, uint64_t rozmiar, uint64_t krok, uint32_t wersja, uint64_t klucz,
                               bool po_udanym_ebs) {
    if (!f || !f->bufor_firmware || !f->mbi || !f->kontrakt || !f->mapa.zakresy) return BladFinalizacji::BrakDanych;
    // Kazda proba najpierw uniewaznia poprzedni wynik: nieaktualna mapa nigdy nie zostaje "koncowa".
    f->stan = StanMapy::Brak;
    f->blad_mapy = BladMapy::Brak;
    f->blad_normalizacji = BladNormalizacji::Brak;
    f->blad_kontraktu = KP::Blad::OK;
    if (++f->proby > FINALIZACJA_MAKS_PROB) return BladFinalizacji::ZaDuzoProb;
    if (krok != f->krok_planowany && (krok < MAPA_MIN_ROZMIAR_DESKRYPTORA || krok > MAPA_MAKS_ROZMIAR_DESKRYPTORA))
        return BladFinalizacji::KrokZmieniony;
    if (rozmiar > f->pojemnosc_firmware) return BladFinalizacji::PojemnoscFirmware;
    WidokMapy w{};
    f->blad_mapy = waliduj_mape(f->bufor_firmware, rozmiar, krok, wersja, &w, nullptr);
    if (f->blad_mapy != BladMapy::Brak) return BladFinalizacji::Walidacja;
    f->blad_normalizacji = normalizuj_mape(w, klucz, &f->mapa);
    if (f->blad_normalizacji != BladNormalizacji::Brak) return BladFinalizacji::Normalizacja;
    for (uint32_t i = 0; i < f->liczba_przejmowanych && f->przejmowane; ++i) {
        const ZakresWlasny& z = f->przejmowane[i];
        KlasaNormalizowana k = KlasaNormalizowana::Nieznana;
        if (przecina_klase(f->mapa, z.pa, z.dlugosc, KlasaNormalizowana::AcpiNvs)) return BladFinalizacji::NakladanieNaNvs;
        if (!klasa_zakresu(f->mapa, z.pa, z.dlugosc, &k) || k != KlasaNormalizowana::Ladowarka)
            return BladFinalizacji::NowyZakresChroniony;
    }
    // Transakcja: (1) plan bez zapisu, (2) kontrakt zaktualizowany i zwalidowany na KOPII, (3) dopiero teraz zapis
    // MBI i kontraktu. Kazdy blad przed (3) zostawia MBI i kontrakt bez zmian (brak stanu czesciowego).
    UkladInformacji u{};
    if (planuj_przebudowe_mapy(f->mapa, f->pojemnosc_mbi, f->uklad, &u, &f->blad_normalizacji) != BladInformacji::Brak)
        return BladFinalizacji::PojemnoscInformacji;
    KP::KontraktV1 k = *f->kontrakt;
    k.mapa_rozmiar = u.rozmiar_mapy;
    k.informacje_rozmiar = u.rozmiar;
    for (uint32_t i = 0; i < k.liczba_zakresow && i < KP::MAKS_ZAKRESOW; ++i)
        if (k.zakresy[i].rodzaj == KP::RODZAJ_INFORMACJE_ROZRUCHU && k.zakresy[i].poczatek == k.informacje_adres)
            k.zakresy[i].dlugosc = u.rozmiar;
    f->blad_kontraktu = KP::waliduj(&k, sizeof(k), nullptr, nullptr);
    if (f->blad_kontraktu != KP::Blad::OK) return BladFinalizacji::Kontrakt;
    UkladInformacji zapisany = f->uklad;
    if (przebuduj_mape(f->mapa, f->mbi, f->pojemnosc_mbi, &zapisany, &f->blad_normalizacji) != BladInformacji::Brak ||
        zapisany.rozmiar != u.rozmiar)
        return BladFinalizacji::PojemnoscInformacji;   // niemozliwe po udanym planie
    f->uklad = zapisany;
    *f->kontrakt = k;
    f->klucz = klucz;
    f->stan = po_udanym_ebs ? StanMapy::KoncowaPoEbs : StanMapy::Migawka;
    return BladFinalizacji::Brak;
}

bool oznacz_mape_po_ebs(Finalizacja* f, uint64_t klucz_ebs) {
    // Wylacznie migawka zbudowana z mapy o kluczu, ktorym EBS sie powiodlo, staje sie mapa ostateczna.
    if (!f || f->stan != StanMapy::Migawka || f->klucz != klucz_ebs) return false;
    f->stan = StanMapy::KoncowaPoEbs;
    return true;
}

bool pakiet_gotowy_do_przekazania(const Finalizacja& f, uint64_t klucz_ebs) {
    return f.stan == StanMapy::KoncowaPoEbs && f.klucz == klucz_ebs;
}

const char* opis_bledu_finalizacji(BladFinalizacji b) {
    switch (b) {
        case BladFinalizacji::Brak: return "brak bledu";
        case BladFinalizacji::BrakDanych: return "brak buforow finalizacji";
        case BladFinalizacji::ZaDuzoProb: return "przekroczony limit prob finalizacji";
        case BladFinalizacji::KrokZmieniony: return "nieobslugiwana zmiana kroku deskryptora";
        case BladFinalizacji::PojemnoscFirmware: return "mapa firmware wieksza niz wstepnie przydzielony bufor";
        case BladFinalizacji::Walidacja: return "migawka mapy niepoprawna";
        case BladFinalizacji::Normalizacja: return "normalizacja mapy nieudana";
        case BladFinalizacji::NowyZakresChroniony: return "zasob przejmowany przez jadro poza pamiecia ladowarki";
        case BladFinalizacji::NakladanieNaNvs: return "zasob przejmowany przez jadro nachodzi na ACPI NVS";
        case BladFinalizacji::PojemnoscInformacji: return "tag mapy nie miesci sie w MBI";
        case BladFinalizacji::Kontrakt: return "kontrakt po aktualizacji mapy odrzucony";
    }
    return "?";
}

const char* nazwa_stanu_mapy(StanMapy s) {
    switch (s) {
        case StanMapy::Brak: return "brak";
        case StanMapy::Migawka: return "MIGAWKA (nie mapa ostateczna EBS)";
        case StanMapy::KoncowaPoEbs: return "koncowa-po-EBS";
    }
    return "?";
}

}  // namespace brb
