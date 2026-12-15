#pragma once
/*
 * Faza 6-S.4 (F6): maszyna stanow odroczonego sprzatania zakonczonego procesu (posprzataj_zakonczone_procesy w
 * scheduler.cpp, kontekst timera, IF = 0, jeden CPU). Czysty szablon bez zaleznosci od jadra - test hosta
 * testy/test_6s4_cykl_shm_host.cpp wykonuje ten sam kod.
 *
 * Etapy (kazdy wykonany co najwyzej raz z sukcesem; ponowienie zaczyna od etapu, na ktorym poprzednio stanieto):
 *   Bws        - sprzatanie warstw GUI, PCM i zasobow BWS (IPC, obserwatory, dostep SHM, gniazda). Ponawiane bez limitu
 *                (PCM moze legalnie czekac na zatrzymanie strumienia - zachowanie sprzed 6-S.4), ale nigdy nie
 *                przechodzi dalej, dopoki nie zakonczy sie sukcesem.
 *   Shm        - usuniecie lisci SHM z przestrzeni procesu i dopiero potem zwolnienie referencji (moga zwolnic ramki).
 *   Przestrzen - zniszczenie przestrzeni adresowej z jawnym wynikiem VMM.
 *   Gotowe     - stos jadra i slot procesu (PID wraca do puli dopiero tutaj). BOOT-SAFE-R2: stos Ring 0 niezwolniony
 *                (zakoncz() == false) => BladTerminalny z etap_bledu = Gotowe - slot nie wraca do puli, a stos czesciowo
 *                zniszczony nie moze stac sie ponownie uzywalny tylko dlatego, ze wrocil wrapper void.
 *   BladTerminalny - jawny stan bezpieczny: zasoby NIE sa zwalniane (wyciek zamiast zwolnienia mapowanych ramek),
 *                slot NIGDY nie wraca do puli (PID i generacja nie sa ponownie uzywane), jeden log.
 * Ponowienia etapow Shm/Przestrzen sa ograniczone (MAKS_PROB, po jednej probie na wejscie reapera) - brak nieograniczonej
 * petli w ISR.
 *
 * Ops:
 *   bool posprzataj_bws();              // false = ponow w nastepnym ticku (np. PCM)
 *   bool odmapuj_shm();                 // true = brak rekordow mapowan SHM procesu
 *   WynikPrzestrzeni zniszcz_przestrzen();
 *   bool zakoncz();                     // stos jadra (wynik stos_jadra_zwolnij_sprawdzone) + zwolnienie slotu
 *   void blad_terminalny(Etap etap);    // log + oznaczenie slotu
 */
#include <stdint.h>

namespace SprzatanieProcesu {

enum class Etap : uint8_t { Bws = 0, Shm = 1, Przestrzen = 2, Gotowe = 3, BladTerminalny = 4 };
enum class WynikPrzestrzeni : uint8_t { Zniszczona = 0, Aktywna = 1, Niepoprawna = 2 };
enum class Krok : uint8_t { Ponow = 0, Zakonczono = 1, Blad = 2 };

/* Limit LICZBY prob etapow Shm/Przestrzen, nie gwarantowany termin. Reaper wykonuje jedna probe przy kazdym wejsciu
 * schedulera (tyk zegara 250 Hz albo dobrowolne oddanie CPU), wiec czas do bledu terminalnego zalezy od obciazenia;
 * gdy kazde wejscie jest tykiem - co najwyzej ok. 256 ms. */
inline constexpr uint8_t MAKS_PROB = 64;

struct Stan {
    Etap etap = Etap::Bws;
    uint8_t proby = 0;
    Etap etap_bledu = Etap::Bws;
};

template <class Ops>
inline Krok ponow_ograniczone(Ops& o, Stan& s) {
    if (++s.proby < MAKS_PROB) return Krok::Ponow;
    s.etap_bledu = s.etap;
    s.etap = Etap::BladTerminalny;
    o.blad_terminalny(s.etap_bledu);
    return Krok::Blad;
}

/*
 * Klasyfikacja etapu Przestrzen (wspolna dla schedulera i testu hosta). OpsP:
 *   void* przestrzen();                      // nullptr = proces bez przestrzeni (nic do zniszczenia)
 *   bool cr3_przestrzeni(uint64_t* cr3);     // translacja korzenia (WirtualnyDoFizycznego)
 *   uint64_t biezacy_cr3();
 *   bool vmm_dostepny();                     // slaby symbol VMM rozwiazany
 *   int zniszcz();                           // VmmZniszczPrzestrzenProcesuSprawdzona: 0/1/2/3/4 (4 = zatrzymana -> Niepoprawna)
 *   void wyczysc_przestrzen();               // zasoby.przestrzen_adresowa = nullptr (tylko po 0)
 * Niepoprawna metadana (brak translacji, CR3 = 0, brak VMM, odmowa VMM 2/3) => Niepoprawna (stan terminalny), nigdy
 * "zniszczona". Korzen rowny biezacemu CR3 => Aktywna (ponowienie, VMM i tak odmawia niszczenia aktywnych tablic).
 */
template <class OpsP>
WynikPrzestrzeni zniszcz_przestrzen_procesu(OpsP& p) {
    if (!p.przestrzen()) return WynikPrzestrzeni::Zniszczona;
    uint64_t cr3 = 0;
    if (!p.cr3_przestrzeni(&cr3) || cr3 == 0 || !p.vmm_dostepny()) return WynikPrzestrzeni::Niepoprawna;
    if (cr3 == p.biezacy_cr3()) return WynikPrzestrzeni::Aktywna;
    const int w = p.zniszcz();
    if (w == 0) { p.wyczysc_przestrzen(); return WynikPrzestrzeni::Zniszczona; }
    if (w == 1) return WynikPrzestrzeni::Aktywna;
    return WynikPrzestrzeni::Niepoprawna;
}

template <class Ops>
Krok wykonaj(Ops& o, Stan& s) {
    if (s.etap == Etap::BladTerminalny) return Krok::Blad;
    if (s.etap == Etap::Gotowe) return Krok::Zakonczono;
    if (s.etap == Etap::Bws) {
        if (!o.posprzataj_bws()) return Krok::Ponow;
        s.etap = Etap::Shm;
    }
    if (s.etap == Etap::Shm) {
        if (!o.odmapuj_shm()) return ponow_ograniczone(o, s);
        s.etap = Etap::Przestrzen;
    }
    if (s.etap == Etap::Przestrzen) {
        const WynikPrzestrzeni w = o.zniszcz_przestrzen();
        if (w == WynikPrzestrzeni::Aktywna) return ponow_ograniczone(o, s);
        if (w == WynikPrzestrzeni::Niepoprawna) {
            s.etap_bledu = s.etap;
            s.etap = Etap::BladTerminalny;
            o.blad_terminalny(s.etap_bledu);
            return Krok::Blad;
        }
        s.etap = Etap::Gotowe;
    }
    if (!o.zakoncz()) {
        s.etap_bledu = Etap::Gotowe;
        s.etap = Etap::BladTerminalny;
        o.blad_terminalny(s.etap_bledu);
        return Krok::Blad;
    }
    return Krok::Zakonczono;
}

/*
 * Faza 6-S.5a-LOADER-OWN-FIX (D-1): rezerwacja loadera (slot PROCES_ZABLOKOWANY, proces NIEOPUBLIKOWANY) po nieudanym
 * albo nierozstrzygnietym zniszczeniu przestrzeni na sciezce bledu loadera przechodzi w ISTNIEJACY stan terminalny
 * sprzatania: rekord ZasobyDoZwolnienia (scheduler.cpp) z blad_terminalny = true i etapem BladTerminalny, slot
 * KONCZACY. Wlasnosci wynikajace z istniejacego kodu schedulera:
 *   - KONCZACY nie jest uruchamialny (proces_moze_byc_uruchomiony wymaga GOTOWY) ani budzony (budzenie dotyczy tylko
 *     stanow ZABLOKOWANY_MYSZ/ZDARZENIE/KLAWIATURA),
 *   - slot nie jest PUSTY, wiec WyborSlotuProcesu go nie wybierze; generacja (scheduler_nowy_proces_w_slocie) nie jest
 *     nadawana ponownie,
 *   - reaper pomija rekord (oczekuje = false), a wykonaj() dla etapu BladTerminalny nie wywoluje zadnej operacji,
 *   - zadanie zakonczenia (BWS 97/104) dla KONCZACY z blad_terminalny = true nie dopisuje zasobow ponownie.
 * PROCES_ZABLOKOWANY sam w sobie NIE jest stanem terminalnym (rezerwacja w budowie; blokuje sciezke programu).
 *
 * Klasyfikacja wyniku VmmZniszczPrzestrzenProcesuSprawdzona dla rekordu: tylko 4 (Zatrzymana) potwierdza tozsamosc
 * przestrzeni (zarejestrowana w VMM, ramki z tozsamoscia we wpisach tablic). Dla pozostalych wynikow wskaznik jest
 * WYLACZNIE diagnostyczny (nie wolno go dereferencjonowac ani niszczyc). NIEZNANE NIE JEST SUKCESEM.
 */
namespace RezerwacjaTerminalna {

inline constexpr int WYNIK_ZNISZCZONA = 0;
inline constexpr int WYNIK_ZATRZYMANA = 4;
inline constexpr int WYNIK_BRAK_HOOKA = -1;          // slaby symbol VmmZniszczPrzestrzenProcesuSprawdzona nierozwiazany
inline constexpr int WYNIK_BRAK_PRZESTRZENI = -2;    // wywolanie bez przestrzeni (niewystepujace w loaderze)
inline constexpr int STAN_REZERWACJI = 2;            // PROCES_ZABLOKOWANY (scheduler.h)
inline constexpr int STAN_TERMINALNY = 6;            // PROCES_KONCZACY (scheduler.h)

/* Etap bledu loadera (diagnostyka rekordu). */
inline constexpr uint8_t ETAP_MAPOWANIE = 1;         // obraz albo stos Ring 3
inline constexpr uint8_t ETAP_CR3 = 2;               // translacja korzenia
inline constexpr uint8_t ETAP_ARGUMENT = 3;          // kopiowanie argumentu startowego

enum class Klasa : uint8_t {
    Brak = 0,              // brak rekordu terminalnego loadera
    Zatrzymana = 1,        // wynik 4: tozsamosc potwierdzona (rejestr VMM)
    Aktywna = 2,           // wynik 1: przestrzen w CR3 - stan nierozstrzygniety
    Niepoprawna = 3,       // wynik 2: tozsamosc niepoprawna/niezarejestrowana - wskaznik tylko diagnostyczny
    VmmNiegotowy = 4,      // wynik 3
    BrakHooka = 5,         // WYNIK_BRAK_HOOKA
    Nieznany = 6           // wynik spoza kontraktu
};

constexpr Klasa klasyfikuj(int wynik) {
    return wynik == WYNIK_ZATRZYMANA ? Klasa::Zatrzymana
         : wynik == 1 ? Klasa::Aktywna
         : wynik == 2 ? Klasa::Niepoprawna
         : wynik == 3 ? Klasa::VmmNiegotowy
         : wynik == WYNIK_BRAK_HOOKA ? Klasa::BrakHooka
         : Klasa::Nieznany;
}

constexpr bool tozsamosc_potwierdzona(Klasa k) { return k == Klasa::Zatrzymana; }

/* Stos Ring 0 (osobny zasob, wlasny rekord terminalny w stos_jadra.cpp) wolno zwolnic tylko przy potwierdzonym stanie
 * przestrzeni: zniszczona (0) albo zatrzymana, zarejestrowana i nieaktywna (4). Stan nierozstrzygniety -> stos zostaje. */
constexpr bool stos_mozna_zwolnic(int wynik) { return wynik == WYNIK_ZNISZCZONA || wynik == WYNIK_ZATRZYMANA; }

/*
 * Inicjalizacja rekordu terminalnego Z (pola ZasobyDoZwolnienia + klasa_loadera, etap_loadera) PRZED publikacja stanu
 * terminalnego przez wywolujacego. Odmowa (false): slot nie jest rezerwacja loadera, wynik oznacza sukces, albo rekord
 * jest juz zajety (oczekuje / blad_terminalny) - istniejacy rekord nigdy nie jest nadpisywany.
 */
template <class Z>
bool przejmij(int stan_slotu, Z& z, void* przestrzen, void* baza_stosu_jadra, int wynik, uint8_t etap_loadera) {
    if (stan_slotu != STAN_REZERWACJI || wynik == WYNIK_ZNISZCZONA) return false;
    if (z.oczekuje || z.blad_terminalny) return false;
    z.przestrzen_adresowa = przestrzen;
    z.baza_stosu_jadra = baza_stosu_jadra;
    z.oczekuje = false;
    z.etap = Stan{};
    z.etap.etap = Etap::BladTerminalny;
    z.etap.etap_bledu = Etap::Przestrzen;
    z.klasa_loadera = static_cast<uint8_t>(klasyfikuj(wynik));
    z.etap_loadera = etap_loadera;
    z.wynik_vmm = wynik;
    z.blad_terminalny = true;
    return true;
}

}  // namespace RezerwacjaTerminalna

}  // namespace SprzatanieProcesu
