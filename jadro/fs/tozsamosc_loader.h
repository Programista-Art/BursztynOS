#pragma once
// Odkrywanie i weryfikacja odlaczonego dokumentu <bur>.tozsamosc (B07, Etap 5B.3).
// Wspoldzielony kod jadra i testow hostowych: brak ponownego czytania BUR,
// brak blokad PSF przez RSA/yield, prywatny ograniczony bufor 2561 B na stercie.
#include <stddef.h>
#include <stdint.h>
#include "tozsamosc_obrazu.h"
#include "tozsamosc_produktu.h"

namespace TozsamoscLoader {

inline constexpr size_t MAKS_SCIEZKA_SIDECARA = 80;
inline constexpr size_t ROZMIAR_BUFORA_ODCZYTU = TozsamoscProduktu::MAKS_DOKUMENT + 1; // 2561 B

enum class OdczytWynik : uint32_t {
    Ok = 0,
    BrakPliku = 1,
    BladIO = 2,
    CzesciowyOdczyt = 3,
    ZaDuzy = 4,
    NiePlik = 5
};

// Buduje dokladna sciezke `<bur>.tozsamosc` w buforze 80 B bez poszerzania limitu BUR.
inline bool zbuduj_sciezke(const char* sciezka_bur, char out[MAKS_SCIEZKA_SIDECARA]) {
    if (!out) return false;
    out[0] = '\0';
    if (!sciezka_bur || sciezka_bur[0] == '\0') return false;
    size_t len = 0;
    while (sciezka_bur[len] != '\0') {
        if (len >= MAKS_SCIEZKA_SIDECARA) return false;
        ++len;
    }
    static constexpr char SUFIKS[] = ".tozsamosc";
    constexpr size_t SUFIKS_LEN = sizeof(SUFIKS) - 1; // 10 B
    if (len > MAKS_SCIEZKA_SIDECARA - 1 - SUFIKS_LEN) return false;
    for (size_t i = 0; i < len; ++i) out[i] = sciezka_bur[i];
    for (size_t i = 0; i <= SUFIKS_LEN; ++i) out[len + i] = SUFIKS[i];
    return true;
}

inline uint32_t mapuj_stan(TozsamoscProduktu::Stan s) {
    using S = TozsamoscProduktu::Stan;
    using namespace TozsamoscObrazu;
    switch (s) {
        case S::BrakDokumentu: return ID_BRAK_DOKUMENTU;
        case S::Uwierzytelniona: return ID_UWIERZYTELNIONA;
        case S::ZlyFormat: return ID_ZLY_FORMAT;
        case S::NiezgodnyObraz: return ID_NIEZGODNY_OBRAZ;
        case S::NieznanyKlucz: return ID_NIEZNANY_KLUCZ;
        case S::BrakZakresu: return ID_BRAK_UPOWAZNIENIA;
        case S::NiezgodnyPodpis: return ID_NIEZGODNOSC_PODPISU;
        case S::CryptoBlad:
        case S::CryptoNiedostepne:
        case S::ZlaKonfiguracja: return ID_BLAD_CRYPTO;
        case S::Niejednoznaczna: return ID_NIEJEDNOZNACZNA;
        case S::BrakPamieci:
        case S::Limit: return ID_LIMIT_OOM_IO;
        case S::BrakObrazu: return ID_NIEDOSTEPNY_IMAGE_ID;
        case S::Nieobslugiwane: return ID_NIEOBSLUGIWANE;
        default: return ID_BLAD_CRYPTO;
    }
}

inline TozsamoscObrazu::ProduktV2 mapuj_wynik(
    const TozsamoscProduktu::Wynik& w,
    uint32_t discovery_status,
    uint32_t document_bytes
) {
    using namespace TozsamoscObrazu;
    ProduktV2 out{};
    out.identity_status = mapuj_stan(w.stan);
    out.signature_status = static_cast<uint32_t>(w.stan_podpisu);
    out.authority_status = static_cast<uint32_t>(w.stan_autoryzacji);
    out.discovery_status = discovery_status;
    if (w.stan == TozsamoscProduktu::Stan::Uwierzytelniona) {
        out.role_hint = w.tozsamosc.rola_deklarowana;
        for (size_t i = 0; i < 32; ++i) {
            out.publisher_id[i] = w.tozsamosc.wydawca[i];
            out.product_local_id[i] = w.tozsamosc.produkt[i];
            out.release_id[i] = w.tozsamosc.wydanie[i];
            out.signing_key_id[i] = w.tozsamosc.klucz[i];
        }
        for (size_t i = 0; i < 16; ++i) {
            out.component_id[i] = w.tozsamosc.komponent[i];
        }
        out.epoch = w.tozsamosc.epoka;
        out.sequence = w.tozsamosc.sekwencja;
        out.channel = w.tozsamosc.kanal;
        out.trust_build_revision = w.tozsamosc.rewizja_zaufania;
        out.document_bytes = document_bytes;
    } else {
        wyzeruj_autorytatywne(out);
        out.document_bytes = 0;
    }
    return out;
}

struct ZrodloOdlaczone {
    void* (*alokuj)(size_t) = nullptr;
    void (*zwolnij)(void*) = nullptr;
    OdczytWynik (*wczytaj)(const char* sciezka, uint8_t* bufor, size_t pojemnosc, size_t* odczytano) = nullptr;
};

// Wywolujacy dostarcza juz zwalidowane ident (z prywatnego bufora BUR), rzeczywista
// architekture i ABI oraz niezmienna konfiguracje zaufania. Funkcja nigdy nie trzyma
// blokad PSF podczas weryfikacji RSA i zawsze sprzata prywatny bufor 2561 B.
inline TozsamoscObrazu::ProduktV2 zweryfikuj_odlaczony(
    const char* sciezka_bur,
    const TozsamoscObrazu::Obraz& ident,
    uint16_t actual_arch,
    uint16_t actual_abi,
    const TozsamoscProduktu::Konfiguracja& trust_cfg,
    const ZrodloOdlaczone& io
) {
    using namespace TozsamoscObrazu;
    ProduktV2 out{};
    // Preflight: bez ustalonego ImageId nie probujemy autoryzacji dokumentu.
    if (ident.stan != USTALONA || ident.algorytm != SHA256) {
        out.identity_status = ID_NIEDOSTEPNY_IMAGE_ID;
        out.signature_status = SIG_NIE_SPRAWDZONO;
        out.authority_status = AUTH_BRAK;
        out.discovery_status = DISC_BRAK;
        return out;
    }
    char sciezka_doc[MAKS_SCIEZKA_SIDECARA]{};
    if (!zbuduj_sciezke(sciezka_bur, sciezka_doc)) {
        out.identity_status = ID_LIMIT_OOM_IO;
        out.signature_status = SIG_NIE_SPRAWDZONO;
        out.authority_status = AUTH_BRAK;
        out.discovery_status = DISC_BRAK;
        return out;
    }
    if (!io.alokuj || !io.zwolnij || !io.wczytaj) {
        out.identity_status = ID_BLAD_CRYPTO;
        out.signature_status = SIG_NIE_SPRAWDZONO;
        out.authority_status = AUTH_BRAK;
        out.discovery_status = DISC_BRAK;
        return out;
    }
    auto* bufor = static_cast<uint8_t*>(io.alokuj(ROZMIAR_BUFORA_ODCZYTU));
    if (!bufor) {
        out.identity_status = ID_LIMIT_OOM_IO;
        out.signature_status = SIG_NIE_SPRAWDZONO;
        out.authority_status = AUTH_BRAK;
        out.discovery_status = DISC_BRAK;
        return out;
    }
    for (size_t i = 0; i < ROZMIAR_BUFORA_ODCZYTU; ++i) bufor[i] = 0;
    size_t odczytano = 0;
    const OdczytWynik r = io.wczytaj(sciezka_doc, bufor, ROZMIAR_BUFORA_ODCZYTU, &odczytano);
    // PSF skonczyl prace przed jakakolwiek operacja crypto/RSA/yield.
    if (r == OdczytWynik::BrakPliku) {
        for (size_t i = 0; i < ROZMIAR_BUFORA_ODCZYTU; ++i) bufor[i] = 0;
        io.zwolnij(bufor);
        out.identity_status = ID_BRAK_DOKUMENTU;
        out.signature_status = SIG_NIE_SPRAWDZONO;
        out.authority_status = AUTH_BRAK;
        out.discovery_status = DISC_BRAK;
        return out;
    }
    if (r == OdczytWynik::BladIO || r == OdczytWynik::CzesciowyOdczyt) {
        for (size_t i = 0; i < ROZMIAR_BUFORA_ODCZYTU; ++i) bufor[i] = 0;
        io.zwolnij(bufor);
        out.identity_status = ID_LIMIT_OOM_IO;
        out.signature_status = SIG_NIE_SPRAWDZONO;
        out.authority_status = AUTH_BRAK;
        out.discovery_status = DISC_DETACHED;
        return out;
    }
    if (r == OdczytWynik::ZaDuzy || r == OdczytWynik::NiePlik || odczytano > TozsamoscProduktu::MAKS_DOKUMENT) {
        for (size_t i = 0; i < ROZMIAR_BUFORA_ODCZYTU; ++i) bufor[i] = 0;
        io.zwolnij(bufor);
        out.identity_status = ID_ZLY_FORMAT;
        out.signature_status = SIG_NIE_SPRAWDZONO;
        out.authority_status = AUTH_BRAK;
        out.discovery_status = DISC_DETACHED;
        return out;
    }

    TozsamoscProduktu::Zaufanie trust{};
    const auto ts = TozsamoscProduktu::waliduj(trust_cfg, trust);
    if (ts != TozsamoscProduktu::Stan::Ok) {
        for (size_t i = 0; i < ROZMIAR_BUFORA_ODCZYTU; ++i) bufor[i] = 0;
        io.zwolnij(bufor);
        out.identity_status = (ts == TozsamoscProduktu::Stan::BrakPamieci) ? ID_LIMIT_OOM_IO : ID_BLAD_CRYPTO;
        out.signature_status = SIG_NIE_SPRAWDZONO;
        out.authority_status = AUTH_BRAK;
        out.discovery_status = DISC_DETACHED;
        return out;
    }

    const TozsamoscProduktu::Bufor kandydat{bufor, odczytano};
    const TozsamoscProduktu::Obraz obraz_rzeczywisty{&ident, actual_arch, actual_abi};
    const auto wynik = TozsamoscProduktu::rozstrzygnij(&kandydat, 1, trust, obraz_rzeczywisty);
    for (size_t i = 0; i < ROZMIAR_BUFORA_ODCZYTU; ++i) bufor[i] = 0;
    io.zwolnij(bufor);
    return mapuj_wynik(wynik, DISC_DETACHED, static_cast<uint32_t>(odczytano));
}

inline bool slot_nadal_wlascicielem(uint64_t gen_przed, uint64_t gen_po, int stan_slotu, int oczekiwany_stan) {
    return gen_po != 0 && gen_po == gen_przed && stan_slotu == oczekiwany_stan;
}

inline bool wymaga_legacy_podpisu_ok(bool wymagany_podpis, bool podpis_ok) {
    return !wymagany_podpis || podpis_ok;
}

} // namespace TozsamoscLoader
