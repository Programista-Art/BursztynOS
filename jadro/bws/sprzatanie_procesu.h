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

}  // namespace SprzatanieProcesu
