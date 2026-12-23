#include "wyjscie_uslug.h"

namespace brb {

WynikWyjscia zakoncz_uslugi_rozruchowe(const UslugiWyjscia& u, uint32_t maks_prob) {
    WynikWyjscia w{};
    w.stan = StanWyjscia::PrzedEbs;
    if (!u.pobierz_mape || !u.zakoncz_uslugi || !u.przebuduj || !u.weryfikuj || maks_prob == 0 ||
        maks_prob > EBS_MAKS_PROB) {
        w.blad = BladWyjscia::BrakDanych;
        return w;
    }
    // Blad: przed pierwsza proba EBS stan pozostaje PrzedEbs; po niej - Terminalny (firmware mogl czesciowo
    // zakonczyc uslugi, sprzatanie przez uslugi rozruchowe jest niedozwolone).
    auto blad = [&](BladWyjscia b, uint64_t st) {
        w.blad = b;
        w.status = st;
        w.stan = w.proby_ebs ? StanWyjscia::Terminalny : StanWyjscia::PrzedEbs;
        return w;
    };
    // Ograniczenie: kazda iteracja konczy sie powrotem albo jednym wywolaniem EBS; <= maks_prob iteracji.
    for (uint32_t i = 0; i < maks_prob; ++i) {
        uint64_t rozmiar = 0, klucz = 0, krok = 0;
        uint32_t wersja = 0;
        ++w.pobrania_mapy;
        const uint64_t sm = u.pobierz_mape(u.kontekst, &rozmiar, &klucz, &krok, &wersja);
        if (sm != EBS_STATUS_SUKCES) return blad(BladWyjscia::PobranieMapy, sm);
        w.klucz = klucz;
        w.rozmiar = rozmiar;
        w.krok = krok;
        w.wersja = wersja;
        // Wszystkie pola zalezne od mapy przebudowywane od nowa w KAZDEJ iteracji (bez reuzycia poprzedniej).
        if (!u.przebuduj(u.kontekst, rozmiar, krok, wersja, klucz, &w.szczegol)) return blad(BladWyjscia::Przebudowa, 0);
        if (!u.weryfikuj(u.kontekst, &w.szczegol)) return blad(BladWyjscia::Weryfikacja, 0);
        ++w.proby_ebs;
        const uint64_t se = u.zakoncz_uslugi(u.kontekst, klucz);
        if (se == EBS_STATUS_SUKCES) {
            w.stan = StanWyjscia::UslugiZakonczone;
            w.blad = BladWyjscia::Brak;
            w.status = se;
            return w;
        }
        if (se != EBS_STATUS_ZLY_PARAMETR) return blad(BladWyjscia::EbsOdrzucone, se);
        ++w.odrzucenia_klucza;
    }
    return blad(BladWyjscia::LimitProb, EBS_STATUS_ZLY_PARAMETR);
}

const char* opis_bledu_wyjscia(BladWyjscia b) {
    switch (b) {
        case BladWyjscia::Brak: return "brak bledu";
        case BladWyjscia::BrakDanych: return "brak danych maszyny stanow";
        case BladWyjscia::PobranieMapy: return "GetMemoryMap nieudane";
        case BladWyjscia::Przebudowa: return "przebudowa pakietu z mapy odrzucona";
        case BladWyjscia::Weryfikacja: return "weryfikacja pakietu po przebudowie odrzucona";
        case BladWyjscia::EbsOdrzucone: return "ExitBootServices zwrocilo blad";
        case BladWyjscia::LimitProb: return "limit prob ExitBootServices wyczerpany";
    }
    return "?";
}

const char* nazwa_stanu_wyjscia(StanWyjscia s) {
    switch (s) {
        case StanWyjscia::PrzedEbs: return "przed-EBS";
        case StanWyjscia::Terminalny: return "terminalny";
        case StanWyjscia::UslugiZakonczone: return "uslugi-zakonczone";
    }
    return "?";
}

}  // namespace brb
