/* Stage 5B.3 native Bursztynowa Tarcza UI verification (v2 authenticated, v2 failed/unknown, v1 fallback). */
#include "bursztyn_ui_host_fixture.h"
#include "bws_api.h"
#include "../programy/tarcza/okno.h"
#include <cassert>
#include <cstring>
#include <iostream>

int main() {
    using namespace TarczaUI;
    using namespace TozsamoscObrazu;
    MenedzerZadan::Model m;
    BwsProcesyNaglowek pn{};
    pn.wersja = 2; pn.rozmiar_naglowka = sizeof(pn);
    pn.rozmiar_wpisu = sizeof(BwsProcesInfoV2);
    pn.liczba_wpisow = pn.liczba_procesow = 1;
    BwsProcesInfoV2 pw{};
    pw.pid = 7; pw.generacja = 77; pw.stan = 1; pw.poziom_pzb = 4; pw.uprawnienia = PRAWO_SIEC;
    std::strcpy(pw.sciezka, "/app/gui.bur");
    assert(m.zastosuj(pn, &pw));
    m.wybierz_indeks(0);

    InspekcjaV2 q2{};
    q2.wersja = WERSJA_V2; q2.rozmiar = sizeof(q2); q2.pid = 7; q2.generacja = 77;
    q2.obraz.stan = USTALONA; q2.obraz.algorytm = SHA256; q2.obraz.rozmiar = 4097;
    q2.obraz.format_bur = 2; q2.obraz.sha256[0] = 0xab; q2.obraz.sha256[31] = 0xef;
    q2.obraz.rola = BRAK_ROLI;
    q2.produkt.identity_status = ID_UWIERZYTELNIONA;
    q2.produkt.signature_status = SIG_POPRAWNY;
    q2.produkt.authority_status = AUTH_UPOWAZNIONY;
    q2.produkt.role_hint = 1;
    q2.produkt.epoch = 2; q2.produkt.sequence = 9; q2.produkt.channel = 1;
    q2.produkt.trust_build_revision = 37;
    q2.produkt.discovery_status = DISC_DETACHED;
    q2.produkt.document_bytes = 768;
    for (int i = 0; i < 32; ++i) {
        q2.produkt.publisher_id[i] = static_cast<uint8_t>(0x10 + i);
        q2.produkt.product_local_id[i] = static_cast<uint8_t>(0x40 + i);
        q2.produkt.release_id[i] = static_cast<uint8_t>(0x70 + i);
        q2.produkt.signing_key_id[i] = static_cast<uint8_t>(0xA0 + i);
    }
    for (int i = 0; i < 16; ++i) q2.produkt.component_id[i] = static_cast<uint8_t>(0xD0 + i);

    Dane det(m, 2);
    char cbuf[128]{};
    det.tozsamosc2 = &q2;
    assert(det.liczba_wierszy() == 26);
    assert(std::strcmp(det.pobierz_komorke(10, 0, cbuf, sizeof(cbuf)), "Tożsamość obrazu") == 0);
    assert(std::strcmp(det.pobierz_komorke(17, 0, cbuf, sizeof(cbuf)), "Zweryfikowana rola systemowa") == 0);
    assert(std::strcmp(det.pobierz_komorke(18, 0, cbuf, sizeof(cbuf)), "Tożsamość produktu") == 0);
    assert(std::strcmp(det.pobierz_komorke(19, 0, cbuf, sizeof(cbuf)), "Tożsamość wydawcy") == 0);
    assert(std::strcmp(det.pobierz_komorke(20, 0, cbuf, sizeof(cbuf)), "Identyfikator komponentu") == 0);
    assert(std::strcmp(det.pobierz_komorke(21, 0, cbuf, sizeof(cbuf)), "Uwierzytelnione wydanie") == 0);
    assert(std::strcmp(det.pobierz_komorke(23, 0, cbuf, sizeof(cbuf)), "Klucz podpisujący") == 0);
    assert(std::strcmp(det.pobierz_komorke(24, 0, cbuf, sizeof(cbuf)), "Stan weryfikacji") == 0);
    assert(std::strlen(det.pobierz_komorke(18, 1, cbuf, sizeof(cbuf))) == 64);
    assert(std::strlen(det.pobierz_komorke(19, 1, cbuf, sizeof(cbuf))) == 64);
    assert(std::strlen(det.pobierz_komorke(20, 1, cbuf, sizeof(cbuf))) == 32);
    assert(std::strstr(det.pobierz_komorke(21, 1, cbuf, sizeof(cbuf)), "epoka 2, sekwencja 9, kanał testowy") != nullptr);
    assert(std::strlen(det.pobierz_komorke(22, 1, cbuf, sizeof(cbuf))) == 64);
    assert(std::strlen(det.pobierz_komorke(23, 1, cbuf, sizeof(cbuf))) == 64);
    assert(std::strstr(det.pobierz_komorke(24, 1, cbuf, sizeof(cbuf)), "Uwierzytelniona (rewizja zaufania 37)") != nullptr);
    assert(std::strstr(det.pobierz_komorke(25, 1, cbuf, sizeof(cbuf)), "nie nadaje uprawnień ani bitu 12") != nullptr);
    assert(std::strstr(det.pobierz_komorke(17, 1, cbuf, sizeof(cbuf)), "Brak odrębnie") != nullptr);

    /* Non-authenticated statuses must hide all hex IDs and show distinct Polish states */
    struct Case { uint32_t st; const char* needle; };
    for (const auto& c : {
             Case{ID_BRAK_DOKUMENTU, "brak dokumentu"},
             Case{ID_NIEZNANY_KLUCZ, "Nieznany wydawca"},
             Case{ID_BRAK_UPOWAZNIENIA, "brak upoważnienia"},
             Case{ID_NIEZGODNOSC_PODPISU, "Niezgodność podpisu"},
             Case{ID_ZLY_FORMAT, "Niepoprawne metadane"},
             Case{ID_NIEOBSLUGIWANE, "Nieobsługiwane metadane"},
             Case{ID_NIEZGODNY_OBRAZ, "Niezgodność obrazu"},
             Case{ID_NIEJEDNOZNACZNA, "niejednoznaczna"},
             Case{ID_BLAD_CRYPTO, "Weryfikacja niedostępna"},
             Case{ID_LIMIT_OOM_IO, "Weryfikacja niedostępna"},
             Case{ID_NIEDOSTEPNY_IMAGE_ID, "brak ImageId"},
         }) {
        q2.produkt.identity_status = c.st;
        wyzeruj_autorytatywne(q2.produkt);
        assert(std::strcmp(det.pobierz_komorke(18, 1, cbuf, sizeof(cbuf)), "Brak uwierzytelnionego ProductId") == 0);
        assert(std::strcmp(det.pobierz_komorke(19, 1, cbuf, sizeof(cbuf)), "Brak uwierzytelnionego PublisherId") == 0);
        assert(std::strcmp(det.pobierz_komorke(20, 1, cbuf, sizeof(cbuf)), "Brak uwierzytelnionego komponentu") == 0);
        assert(std::strcmp(det.pobierz_komorke(23, 1, cbuf, sizeof(cbuf)), "Brak uwierzytelnionego klucza") == 0);
        assert(std::strstr(det.pobierz_komorke(24, 1, cbuf, sizeof(cbuf)), c.needle) != nullptr);
    }

    /* V1 fallback */
    Inspekcja q1{1, sizeof(q1), 7, 0, 77, q2.obraz};
    det.tozsamosc2 = nullptr;
    det.tozsamosc = &q1;
    assert(det.liczba_wierszy() == 20);
    assert(std::strcmp(det.pobierz_komorke(18, 1, cbuf, sizeof(cbuf)), "Brak uwierzytelnionego ProductId") == 0);
    assert(std::strcmp(det.pobierz_komorke(19, 1, cbuf, sizeof(cbuf)), "Brak uwierzytelnionego PublisherId") == 0);

    std::cout << "PASS Stage 5B.3 native Tarcza UI (v2 authenticated, all 11 error/unknown states, v1 fallback)\n";
    return 0;
}
