#pragma once
/*
 * Bursztyn OS - Faza 4C-S2: cykl zycia ramek fizycznych kodu aplikacji (fizyczne W^X ramek wykonywalnych BUR).
 *
 * Problem (docs/brb/faza-4c-s2-aliasy-kodu-uzytkownika.md): strona .text procesu jest W^X w przestrzeni procesu, ale ta
 * sama ramka fizyczna ma aliasy NADZORCY z prawem zapisu: HHDM (0xFFFF8000_0000_0000 + PA, wspolna gorna polowa) oraz
 * mapowanie tozsamosciowe < 4 GiB (dolna polowa - prywatna kopia w KAZDYM klonie CR3). Blad zapisu w jadrze moglby
 * wiec zmienic kod wykonywany przez proces.
 *
 * Rozwiazanie (czysta logika, bez asemblera i stanu globalnego - testowalna na hoscie; operacje na prawdziwych
 * tablicach dostarcza `Ops` z vmm.cpp):
 *   - STREFA KODU: ramki kodu pochodza wylacznie z ograniczonego zbioru regionow 2 MiB (MAKS_REGIONOW). Region jest
 *     "aktywowany" raz: lisc 2 MiB HHDM i tozsamosci (w bazie i wszystkich zywych klonach) zostaje rozbity na 512
 *     lisci 4 KiB o IDENTYCZNYCH uprawnieniach (zmiana rozmiaru strony oddzielona od zmiany uprawnien). Nowe klony
 *     kopiuja juz rozbita tablice z bazy. Koszt tablic stron jest ograniczony liczba regionow, a nie rozmiarem RAM;
 *     nie ma scalania z powrotem (brak spekulatywnego koalescingu),
 *   - METADANE: jeden bajt na ramke WYLACZNIE dla ramek regionow strefy (MAKS_REGIONOW * 512 B) - stan (3 bity) i
 *     licznik odwolan wykonywalnych (5 bitow). Ramka spoza strefy jest zawsze ZWYKLA i nie moze zostac zapieczetowana,
 *   - PIECZETOWANIE (transakcja): INICJALIZACJA -> PIECZETOWANIE -> (W=0 w HHDM i w tozsamosci kazdej przestrzeni,
 *     invlpg, weryfikacja) -> ZAPIECZETOWANA. Dopiero wtedy polityka mapowan dopuszcza mapowanie U+X. Porazka na
 *     dowolnym etapie przywraca zapisane wpisy i stan INICJALIZACJA (ramka nadal nigdzie niewykonywalna),
 *   - ODPIECZETOWANIE: wymaga licznika odwolan = 0 (zadne mapowanie wykonywalne nie istnieje); przywraca W=1 aliasom
 *     i stan ZWYKLA. Niespojnosc (np. brak liscia HHDM) => KWARANTANNA: ramka nigdy nie wraca do PMM,
 *   - POLITYKA MAPOWAN (mapuj_strone_wewnetrznie - kazde mapowanie po inicjalizacji): mapowanie U+X tylko dla ramki
 *     ZAPIECZETOWANEJ (bez W); ramka w jakimkolwiek stanie innym niz ZWYKLA nie dostaje zadnego innego mapowania,
 *   - STRAZNIK PMM: ZwolnijRamke odmawia ramki w stanie innym niz ZWYKLA (PMM zeruje ramke przez HHDM - nie wolno
 *     tez zwrocic ramki z wciaz aktywnymi mapowaniami wykonywalnymi).
 *
 * Synchronizacja: wszystkie przejscia wykonuje vmm.cpp pod BlokadaVMM (IRQ wylaczone, jedyny CPU - BSP). Straznik PMM
 * czyta bajt stanu bez blokady VMM (kolejnosc blokad VMM -> PMM; odczyt bajtu przy IRQ wylaczonych w PMM jest spojny
 * na jednym CPU). SMP wymagaloby IPI/shootdown TLB - poza zakresem.
 */

#include <stddef.h>
#include <stdint.h>

namespace RamkiKodu {

inline constexpr uint64_t STRONA = 0x1000ULL;
inline constexpr uint64_t REGION = 0x200000ULL;
inline constexpr uint64_t LIMIT_PA = 0x100000000ULL;            // PMM i HHDM obejmuja dzis 4 GiB
inline constexpr size_t RAMEK_W_REGIONIE = REGION / STRONA;     // 512
inline constexpr size_t LICZBA_REGIONOW_PA = LIMIT_PA / REGION;  // 2048
inline constexpr size_t MAKS_REGIONOW = 64;                      // 128 MiB adresow strefy, <= 64 PT na przestrzen
inline constexpr uint8_t MAKS_ODWOLAN = 31;

inline constexpr uint64_t PTE_P = 1ULL << 0;
inline constexpr uint64_t PTE_W = 1ULL << 1;
inline constexpr uint64_t PTE_U = 1ULL << 2;
inline constexpr uint64_t PTE_PS = 1ULL << 7;
inline constexpr uint64_t PTE_NX = 1ULL << 63;
inline constexpr uint64_t MASKA_ADRESU = 0x000FFFFFFFFFF000ULL;

enum class Stan : uint8_t {
    ZWYKLA = 0,             // zwykla ramka (dane albo wolna) - zadnych ograniczen strefy
    INICJALIZACJA = 1,      // ramka kodu wypelniana przez loader: zapis tylko przez aliasy nadzorcy RW+NX
    PIECZETOWANIE = 2,      // stan przejsciowy transakcji (pod BlokadaVMM)
    ZAPIECZETOWANA = 3,     // brak zapisywalnych aliasow; jedyne dozwolone mapowanie: U+X bez W (liczone)
    ODPIECZETOWYWANIE = 4,  // stan przejsciowy odpieczetowania (pod BlokadaVMM)
    KWARANTANNA = 5,        // niespojnosc - ramka zatrzymana na zawsze (nigdy do PMM)
};

enum class Wynik : uint8_t {
    OK = 0,
    ARGUMENT,          // PA niewyrownany / poza limitem
    POZA_STREFA,       // ramka spoza aktywnego regionu strefy
    STAN,              // niedozwolone przejscie stanu
    ODWOLANIA,         // licznik odwolan niezerowy (odpieczetowanie) albo przepelniony
    STREFA_PELNA,      // brak wolnego slotu regionu
    ALOKACJA,          // brak pamieci na tablice stron (rozbicie)
    HHDM,              // brak / niespojny lisc HHDM ramki
    DUZA_STRONA,       // lisc 2 MiB tam, gdzie musi byc 4 KiB (strefa nieaktywowana w ktorejs przestrzeni)
    WERYFIKACJA,       // po zmianie wciaz istnieje zapisywalny alias
    PRZESTRZENIE,      // za duzo przestrzeni na bufor wycofania
    ALIAS_OBCY,        // K15: lisc U wskazujacy te ramke pod VA == PA (niespojna wlasnosc) - KWARANTANNA
};

inline const char* opis(Wynik w) {
    switch (w) {
    case Wynik::OK: return "ok";
    case Wynik::ARGUMENT: return "argument";
    case Wynik::POZA_STREFA: return "ramka-poza-strefa-kodu";
    case Wynik::STAN: return "niedozwolone-przejscie-stanu";
    case Wynik::ODWOLANIA: return "aktywne-odwolania-wykonywalne";
    case Wynik::STREFA_PELNA: return "strefa-kodu-pelna";
    case Wynik::ALOKACJA: return "brak-pamieci-tablic-stron";
    case Wynik::HHDM: return "niespojny-lisc-hhdm";
    case Wynik::DUZA_STRONA: return "lisc-2mib-w-strefie";
    case Wynik::WERYFIKACJA: return "zapisywalny-alias-po-pieczetowaniu";
    case Wynik::PRZESTRZENIE: return "za-duzo-przestrzeni";
    case Wynik::ALIAS_OBCY: return "obcy-alias-uzytkownika-ramki";
    }
    return "?";
}

struct Statystyki {
    uint64_t aktywacje_regionow;
    uint64_t pieczecie;
    uint64_t odpieczetowania;
    uint64_t porazki_pieczetowania;
    uint64_t kwarantanna;
    uint64_t odmowy_mapowan;
    uint64_t odmowy_zwolnien_pmm;
    uint64_t zapieczetowane_teraz;
};

struct Metadane {
    uint8_t indeks_regionu[LICZBA_REGIONOW_PA];   // 0 = region nieaktywny, k = slot k-1
    uint64_t pa_regionu[MAKS_REGIONOW];
    uint8_t ramki[MAKS_REGIONOW][RAMEK_W_REGIONIE];
    uint32_t liczba_regionow;
    uint32_t podpowiedz;                          // ostatni slot, z ktorego udalo sie alokowac
    Statystyki st;
};
static_assert(MAKS_REGIONOW < 255, "indeks_regionu przechowuje slot+1 w uint8_t");

inline constexpr Stan stan_z_bajtu(uint8_t b) { return static_cast<Stan>(b & 7U); }
inline constexpr uint8_t odwolania_z_bajtu(uint8_t b) { return static_cast<uint8_t>(b >> 3); }
inline constexpr uint8_t bajt(Stan s, uint8_t odw) { return static_cast<uint8_t>((odw << 3) | static_cast<uint8_t>(s)); }

inline bool pa_poprawny(uint64_t pa) { return (pa & (STRONA - 1ULL)) == 0 && pa < LIMIT_PA; }

/* Bajt metadanych ramki albo nullptr (ramka spoza aktywnej strefy). */
inline uint8_t* wpis(Metadane& m, uint64_t pa) {
    if (!pa_poprawny(pa)) return nullptr;
    const uint8_t k = m.indeks_regionu[pa / REGION];
    if (k == 0 || k > m.liczba_regionow || k > MAKS_REGIONOW) return nullptr;
    return &m.ramki[k - 1][(pa % REGION) / STRONA];
}
inline const uint8_t* wpis(const Metadane& m, uint64_t pa) { return wpis(const_cast<Metadane&>(m), pa); }

inline Stan stan(const Metadane& m, uint64_t pa) {
    const uint8_t* b = wpis(m, pa);
    return b ? stan_z_bajtu(*b) : Stan::ZWYKLA;
}
inline uint8_t odwolania(const Metadane& m, uint64_t pa) {
    const uint8_t* b = wpis(m, pa);
    return b ? odwolania_z_bajtu(*b) : 0;
}
inline bool region_aktywny(const Metadane& m, uint64_t pa) {
    return pa < LIMIT_PA && m.indeks_regionu[pa / REGION] != 0;
}

/*
 * Polityka mapowan (wywolywana przez KAZDE mapowanie: mapuj_strone_wewnetrznie). `wykonanie` = lisc U=1 bez NX
 * (dla nadzorcy vmm.cpp i tak wymusza NX). ZWYKLA: wszystko poza U+X (kod uzytkownika tylko z ramki zapieczetowanej).
 * ZAPIECZETOWANA: wylacznie U+X bez W (to mapowanie jest liczone). Pozostale stany: zadnych nowych mapowan.
 */
inline bool mapowanie_dozwolone(Stan s, bool user, bool zapis, bool wykonanie) {
    switch (s) {
    case Stan::ZWYKLA: return !(user && wykonanie);
    case Stan::ZAPIECZETOWANA: return user && wykonanie && !zapis;
    default: return false;
    }
}

/* Straznik PMM: ramka moze wrocic do puli tylko w stanie ZWYKLA. */
inline bool zwolnienie_do_pmm_dozwolone(const Metadane& m, uint64_t pa) { return stan(m, pa) == Stan::ZWYKLA; }

/*
 * BOOT-SAFE-R2: PMM nie przyjal odpieczetowanej ramki strefy (ZACHOWANA albo NIEROZSTRZYGNIETA). ZWYKLA -> KWARANTANNA
 * (istniejacy mechanizm: polityka mapowan odmawia kazdego nowego mapowania, straznik PMM odmawia zwrotu, pieczetuj
 * wymaga INICJALIZACJA - ramka nigdy nie wraca do alokatora ani nie dostaje mapowania U+X). Stan juz KWARANTANNA - bez
 * zmian. Inny stan - bez zmian (ramka pod inna transakcja strefy). true = ramka jest w KWARANTANNA (tozsamosc w bajcie).
 */
inline bool kwarantanna_po_odmowie_pmm(Metadane& m, uint64_t pa) {
    uint8_t* b = wpis(m, pa);
    if (!b) return false;
    if (stan_z_bajtu(*b) == Stan::ZWYKLA) {
        *b = bajt(Stan::KWARANTANNA, 0);
        ++m.st.kwarantanna;
    }
    return stan_z_bajtu(*b) == Stan::KWARANTANNA;
}

/* ZWYKLA -> INICJALIZACJA (ramka swiezo zaalokowana przez alokator strefy). */
inline Wynik rozpocznij_inicjalizacje(Metadane& m, uint64_t pa) {
    uint8_t* b = wpis(m, pa);
    if (!b) return pa_poprawny(pa) ? Wynik::POZA_STREFA : Wynik::ARGUMENT;
    if (*b != bajt(Stan::ZWYKLA, 0)) return Wynik::STAN;
    *b = bajt(Stan::INICJALIZACJA, 0);
    return Wynik::OK;
}

/* INICJALIZACJA -> ZWYKLA (porzucenie przed pieczetowaniem; aliasy nigdy nie byly zmieniane). */
inline Wynik porzuc_inicjalizacje(Metadane& m, uint64_t pa) {
    uint8_t* b = wpis(m, pa);
    if (!b) return pa_poprawny(pa) ? Wynik::POZA_STREFA : Wynik::ARGUMENT;
    if (*b != bajt(Stan::INICJALIZACJA, 0)) return Wynik::STAN;
    *b = bajt(Stan::ZWYKLA, 0);
    return Wynik::OK;
}

inline Wynik dodaj_odwolanie(Metadane& m, uint64_t pa) {
    uint8_t* b = wpis(m, pa);
    if (!b) return Wynik::POZA_STREFA;
    if (stan_z_bajtu(*b) != Stan::ZAPIECZETOWANA) return Wynik::STAN;
    const uint8_t n = odwolania_z_bajtu(*b);
    if (n >= MAKS_ODWOLAN) return Wynik::ODWOLANIA;
    *b = bajt(Stan::ZAPIECZETOWANA, static_cast<uint8_t>(n + 1));
    return Wynik::OK;
}

/* Zwraca OK i licznik po zmniejszeniu w *pozostalo. */
inline Wynik usun_odwolanie(Metadane& m, uint64_t pa, uint8_t* pozostalo) {
    uint8_t* b = wpis(m, pa);
    if (!b) return Wynik::POZA_STREFA;
    if (stan_z_bajtu(*b) != Stan::ZAPIECZETOWANA) return Wynik::STAN;
    const uint8_t n = odwolania_z_bajtu(*b);
    if (n == 0) return Wynik::ODWOLANIA;
    *b = bajt(Stan::ZAPIECZETOWANA, static_cast<uint8_t>(n - 1));
    if (pozostalo) *pozostalo = static_cast<uint8_t>(n - 1);
    return Wynik::OK;
}

/*
 * Kontrakt Ops (vmm.cpp albo atrapa testu; cel 0 = przestrzen bazowa jadra, kolejne = zywe klony):
 *   size_t    liczba_przestrzeni();
 *   bool      rozbij_hhdm(uint64_t pa_2m);              // lisc 2 MiB HHDM -> PT 4 KiB (te same uprawnienia); true gdy juz 4K
 *   bool      rozbij_tozsamosc(size_t i, uint64_t va_2m);// jw. w przestrzeni i; brak wpisu / PT = true (nic do zrobienia)
 *   uint64_t* lisc_hhdm(uint64_t pa);                   // wskaznik liscia 4 KiB HHDM ramki pa (nullptr: brak/2 MiB)
 *   uint64_t* lisc_tozsamosci(size_t i, uint64_t va, bool* duza); // lisc 4 KiB pod va w przestrzeni i; *duza przy 2 MiB
 *   void      uniewaznij(uint64_t va);                  // invlpg w aktywnej przestrzeni (pozostale: przeladowanie CR3, bez PCID)
 *   uint64_t  va_hhdm(uint64_t pa);
 */

/* Aktywacja regionu strefy zawierajacego `pa` (idempotentna). Rozbicia sa semantycznie neutralne (te same PA i
 * uprawnienia), wiec porazka w polowie nie wymaga wycofania - region po prostu nie zostaje zarejestrowany. */
template <class Ops>
inline Wynik aktywuj_region(Ops& o, Metadane& m, uint64_t pa) {
    if (!pa_poprawny(pa)) return Wynik::ARGUMENT;
    const size_t r = static_cast<size_t>(pa / REGION);
    if (m.indeks_regionu[r] != 0) return Wynik::OK;
    if (m.liczba_regionow >= MAKS_REGIONOW) return Wynik::STREFA_PELNA;
    const uint64_t baza = static_cast<uint64_t>(r) * REGION;
    if (!o.rozbij_hhdm(baza)) return Wynik::ALOKACJA;
    const size_t n = o.liczba_przestrzeni();
    for (size_t i = 0; i < n; ++i)
        if (!o.rozbij_tozsamosc(i, baza)) return Wynik::ALOKACJA;
    o.uniewaznij(o.va_hhdm(baza));
    o.uniewaznij(baza);
    const uint32_t slot = m.liczba_regionow;
    for (size_t j = 0; j < RAMEK_W_REGIONIE; ++j) m.ramki[slot][j] = 0;
    m.pa_regionu[slot] = baza;
    m.liczba_regionow = slot + 1;
    m.indeks_regionu[r] = static_cast<uint8_t>(slot + 1);
    ++m.st.aktywacje_regionow;
    return Wynik::OK;
}

/* Czy lisc tozsamosci jest aliasem nadzorcy ramki pa (a nie strona uzytkownika / okno obrazu jadra pod tym VA). */
inline bool alias_tozsamosci(uint64_t e, uint64_t pa) {
    return (e & PTE_P) && !(e & PTE_U) && (e & MASKA_ADRESU) == pa;
}

/*
 * K15 (Faza 4C-S2-K15): lisc w pozycji tozsamosci VA == PA wskazujacy TE SAMA ramke z U=1 w lisciu. Ramka w stanie
 * INICJALIZACJA / ZAPIECZETOWANA z licznikiem 0 nie moze miec zadnego takiego mapowania: polityka odrzuca kazde nowe
 * mapowanie poza ZWYKLA, a wolna ramka PMM nie ma zywych mapowan. Taki lisc jest wiec niespojnoscia wlasnosci, a nie
 * aliasem, za ktory odpowiada transakcja. Uprawnienia efektywne nie zmieniaja klasyfikacji: przy rodzicu z U=1 to
 * mapowanie uzytkownika (W z liscia i rodzicow), przy rodzicu bez U - efektywnie mapowanie NADZORCY, ktorego W nie
 * zdejmujemy (lisc nie jest kanonicznym aliasem U=0). Obie postacie: odmowa i KWARANTANNA - nigdy publikacja X ani
 * zwrot do PMM. Lisc pod VA == PA wskazujacy INNA ramke jest niezwiazany i nie jest dotykany.
 */
inline bool obcy_lisc_ramki(uint64_t e, uint64_t pa) {
    return (e & PTE_P) && (e & PTE_U) && (e & MASKA_ADRESU) == pa;
}

/* Czy w ktorejkolwiek przestrzeni pod VA == PA istnieje obcy lisc ramki pa (tylko odczyt). */
template <class Ops>
inline bool jest_obcy_lisc(Ops& o, uint64_t pa) {
    const size_t n = o.liczba_przestrzeni();
    for (size_t i = 0; i < n; ++i) {
        bool duza = false;
        const uint64_t* t = o.lisc_tozsamosci(i, pa, &duza);
        if (t && !duza && obcy_lisc_ramki(*t, pa)) return true;
    }
    return false;
}

/* Przywrocenie W=1 wszystkim aliasom nadzorcy ramki pa (HHDM + tozsamosc w kazdej przestrzeni). Poprawne, bo alias
 * ramki RAM wydanej przez PMM jest bazowo RW+NX (ramki obrazu jadra nigdy nie trafiaja do strefy). Bez bufora wycofania
 * (stos jadra: limit ramki 6144 B). Zwraca false, gdy brak spojnego liscia HHDM. */
template <class Ops>
inline bool przywroc_aliasy_rw(Ops& o, uint64_t pa) {
    const size_t n = o.liczba_przestrzeni();
    for (size_t i = 0; i < n; ++i) {
        bool duza = false;
        uint64_t* t = o.lisc_tozsamosci(i, pa, &duza);
        if (t && !duza && alias_tozsamosci(*t, pa)) *t |= PTE_W;
    }
    uint64_t* h = o.lisc_hhdm(pa);
    const bool ok = h && (*h & PTE_P) && !(*h & PTE_U) && (*h & MASKA_ADRESU) == pa;
    if (ok) *h |= PTE_W;
    o.uniewaznij(o.va_hhdm(pa));
    o.uniewaznij(pa);
    return ok;
}

/*
 * Transakcja pieczetowania ramki kodu (wypelnionej i zrelokowanej - loader nie pisze do niej po tym wywolaniu).
 * Kolejnosc: stan PIECZETOWANIE (polityka odrzuca od teraz kazde nowe mapowanie) -> W=0 w lisciu HHDM -> W=0 w lisciu
 * tozsamosci kazdej przestrzeni (tylko alias nadzorcy VA == PA) -> invlpg -> weryfikacja ponownym spacerem ->
 * ZAPIECZETOWANA. Porazka: W=1 wszystkim aliasom, invlpg, INICJALIZACJA (ramka nadal nigdzie niewykonywalna).
 */
template <class Ops>
inline Wynik pieczetuj(Ops& o, Metadane& m, uint64_t pa) {
    uint8_t* b = wpis(m, pa);
    if (!b) return pa_poprawny(pa) ? Wynik::POZA_STREFA : Wynik::ARGUMENT;
    if (*b != bajt(Stan::INICJALIZACJA, 0)) return Wynik::STAN;
    const size_t n = o.liczba_przestrzeni();
    *b = bajt(Stan::PIECZETOWANIE, 0);

    // K15: kontrola wlasnosci PRZED jakakolwiek zmiana uprawnien - obcy lisc ramki = odmowa i kwarantanna.
    if (jest_obcy_lisc(o, pa)) {
        *b = bajt(Stan::KWARANTANNA, 0);
        ++m.st.kwarantanna;
        ++m.st.porazki_pieczetowania;
        return Wynik::ALIAS_OBCY;
    }

    Wynik wynik = Wynik::OK;
    uint64_t* h = o.lisc_hhdm(pa);
    if (!h || !(*h & PTE_P) || (*h & PTE_U) || (*h & MASKA_ADRESU) != pa) {
        wynik = Wynik::HHDM;
    } else {
        *h &= ~PTE_W;
    }
    for (size_t i = 0; wynik == Wynik::OK && i < n; ++i) {
        bool duza = false;
        uint64_t* t = o.lisc_tozsamosci(i, pa, &duza);
        if (duza) { wynik = Wynik::DUZA_STRONA; break; }
        if (t && alias_tozsamosci(*t, pa)) *t &= ~PTE_W;
    }
    o.uniewaznij(o.va_hhdm(pa));
    o.uniewaznij(pa);
    // Weryfikacja niezalezna od powyzszej petli: ponowny spacer po wszystkich aliasach.
    if (wynik == Wynik::OK) {
        h = o.lisc_hhdm(pa);
        if (!h || (*h & PTE_W)) wynik = Wynik::WERYFIKACJA;
        for (size_t i = 0; wynik == Wynik::OK && i < n; ++i) {
            bool duza = false;
            const uint64_t* t = o.lisc_tozsamosci(i, pa, &duza);
            if (duza || (t && alias_tozsamosci(*t, pa) && (*t & PTE_W))) wynik = Wynik::WERYFIKACJA;
            else if (t && obcy_lisc_ramki(*t, pa)) wynik = Wynik::ALIAS_OBCY;   // K15: pojawil sie w trakcie
        }
    }
    if (wynik != Wynik::OK) {
        if ((!przywroc_aliasy_rw(o, pa) && wynik != Wynik::HHDM) || wynik == Wynik::ALIAS_OBCY) {
            *b = bajt(Stan::KWARANTANNA, 0);
            ++m.st.kwarantanna;
            ++m.st.porazki_pieczetowania;
            return wynik;
        }
        *b = bajt(Stan::INICJALIZACJA, 0);
        ++m.st.porazki_pieczetowania;
        return wynik;
    }
    *b = bajt(Stan::ZAPIECZETOWANA, 0);
    ++m.st.pieczecie;
    ++m.st.zapieczetowane_teraz;
    return Wynik::OK;
}

/*
 * Odpieczetowanie (ostatnie mapowanie wykonywalne usuniete): ZAPIECZETOWANA z licznikiem 0 -> ODPIECZETOWYWANIE ->
 * W=1 w HHDM i w aliasach tozsamosci (RAM PMM ma bazowo RW+NX) -> invlpg -> ZWYKLA. Licznik > 0 = odmowa bez zmian.
 * Brak/niespojny lisc HHDM = KWARANTANNA (ramka nie moze wrocic do PMM: PMM zeruje przez HHDM).
 */
template <class Ops>
inline Wynik odpieczetuj(Ops& o, Metadane& m, uint64_t pa) {
    uint8_t* b = wpis(m, pa);
    if (!b) return pa_poprawny(pa) ? Wynik::POZA_STREFA : Wynik::ARGUMENT;
    if (stan_z_bajtu(*b) != Stan::ZAPIECZETOWANA) return Wynik::STAN;
    if (odwolania_z_bajtu(*b) != 0) return Wynik::ODWOLANIA;
    *b = bajt(Stan::ODPIECZETOWYWANIE, 0);
    // K15: licznik 0, a lisc U tej ramki pod VA == PA nadal istnieje (mapowanie nieliczone) - ramka nie moze wrocic
    // do PMM ani dostac W=1 aliasow nadzorcy. Kwarantanna bez zmian w tablicach.
    if (jest_obcy_lisc(o, pa)) {
        *b = bajt(Stan::KWARANTANNA, 0);
        ++m.st.kwarantanna;
        if (m.st.zapieczetowane_teraz) --m.st.zapieczetowane_teraz;
        return Wynik::ALIAS_OBCY;
    }
    uint64_t* h = o.lisc_hhdm(pa);
    if (!h || !(*h & PTE_P) || (*h & PTE_U) || (*h & MASKA_ADRESU) != pa) {
        *b = bajt(Stan::KWARANTANNA, 0);
        ++m.st.kwarantanna;
        if (m.st.zapieczetowane_teraz) --m.st.zapieczetowane_teraz;
        return Wynik::HHDM;
    }
    (void)przywroc_aliasy_rw(o, pa);
    *b = bajt(Stan::ZWYKLA, 0);
    ++m.st.odpieczetowania;
    if (m.st.zapieczetowane_teraz) --m.st.zapieczetowane_teraz;
    return Wynik::OK;
}

} // namespace RamkiKodu
