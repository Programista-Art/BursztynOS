#pragma once
/*
 * Bursztyn OS - Faza 6-S.5a-BOOT-SAFE: kontrakt inicjalizacji zarzadzania pamiecia (H1) i pojemnosci puli PT (H3).
 *
 * Czysta logika (bez asemblera i stanu globalnego) - uzywana przez vmm.cpp i testy hosta.
 *
 * KONTRAKT InicjalizujVMM (kolejnosc etapow = kolejnosc wykonania; pierwszy niespelniony konczy inicjalizacje,
 * gotowosc VMM NIE jest publikowana, wywolujacy zatrzymuje start - kernel.cpp: zatrzymaj_start_pamieci):
 *   1. PMM_NIEGOTOWY      - PMM zainicjalizowany, status rozruchu OK, rejestr HHDM nieprzepelniony, uklad obrazu aktywny,
 *   2. GRANICA_OBRAZU     - okno VA obrazu konczy sie <= KERNEL_MAX_END_ALLOWED (ten sam kontrakt co linker i bramka),
 *   3. POJEMNOSC_PT_OKNA  - plan dolnych 4 GiB potrzebuje <= MAKS_PT_OKNA_OBRAZU tablic PT (sprawdzane PRZED budowa),
 *   4. BUDOWA_*           - przygotowanie tablic jadra (dolne 4 GiB, HHDM) w statycznych tablicach .bss obrazu,
 *   5. WALIDACJA_*        - niezalezny przeglad zbudowanych tablic: HHDM wobec rejestru PMM (hhdm_kontrakt.h) i okno
 *                           obrazu wobec planu ObrazJadra - PRZED przelaczeniem CR3,
 *   6. AKTYWACJA_CR3      - zapis CR3 i odczyt zwrotny == PA bazowego PML4,
 *   7. HHDM_NIEDOSTEPNY   - odczyt bazowego PML4 przez alias HHDM w nowym CR3 zgodny z odczytem przez okno obrazu,
 *   8. publikacja         - CR0.WP, straznik zwalniania PMM, vmm_zainicjalizowany, PmmUstawDirectMapAktywny (ostatnie).
 * Sciezka porazki nie uzywa grafiki, sterty, HHDM ani dynamicznej pamieci diagnostycznej.
 */

#include "obraz_jadra.h"
#include "hhdm_kontrakt.h"

#include <stdint.h>
#include <stddef.h>

namespace VmmInicjalizacja {

enum class Etap : uint32_t {
    OK = 0,
    PMM_NIEGOTOWY = 1,
    GRANICA_OBRAZU = 2,
    POJEMNOSC_PT_OKNA = 3,
    BUDOWA_DOLNYCH_4GIB = 4,
    POJEMNOSC_PT_HHDM = 5,
    BRAK_RAM_HHDM = 6,
    PA_TABELI_STATYCZNEJ = 7,
    WALIDACJA_HHDM = 8,
    WALIDACJA_OKNA_OBRAZU = 9,
    AKTYWACJA_CR3 = 10,
    HHDM_NIEDOSTEPNY = 11,
};

struct Wynik {
    Etap etap;
    uint32_t kod;        // szczegolowy kod etapu (np. BladTablic)
    uint64_t szczegol;   // adres / liczba zwiazana z porazka
};

inline const char* opis_etapu(Etap e) {
    switch (e) {
    case Etap::OK: return "OK";
    case Etap::PMM_NIEGOTOWY: return "PMM niegotowy (status, rejestr HHDM albo uklad obrazu)";
    case Etap::GRANICA_OBRAZU: return "okno obrazu przekracza KERNEL_MAX_END_ALLOWED";
    case Etap::POJEMNOSC_PT_OKNA: return "pula PT okna obrazu za mala dla planu";
    case Etap::BUDOWA_DOLNYCH_4GIB: return "budowa tablic dolnych 4 GiB nieudana";
    case Etap::POJEMNOSC_PT_HHDM: return "pula czesciowych PT HHDM wyczerpana";
    case Etap::BRAK_RAM_HHDM: return "brak RAM do odwzorowania w HHDM";
    case Etap::PA_TABELI_STATYCZNEJ: return "brak PA statycznej tablicy stron";
    case Etap::WALIDACJA_HHDM: return "tablice HHDM niezgodne z rejestrem PMM";
    case Etap::WALIDACJA_OKNA_OBRAZU: return "tablice okna obrazu niezgodne z planem";
    case Etap::AKTYWACJA_CR3: return "CR3 po zapisie rozny od bazowego PML4";
    case Etap::HHDM_NIEDOSTEPNY: return "HHDM nieczytelny w aktywnym CR3";
    }
    return "nieznany etap";
}

/* ------------------------------------------------------------------------------------------------------------
 * H3: pojemnosc puli PT okna obrazu.
 * Plan (obraz_jadra.h: zaplanuj_region_2m) potrzebuje tablicy PT dla regionu 2 MiB r != 0 wtedy i tylko wtedy, gdy:
 *   (a) r przecina okno VA [va_poczatek, va_koniec) - zawsze TABLICA_4K; przy va_poczatek >= 1 MiB i
 *       va_koniec <= G takich regionow r != 0 jest co najwyzej ceil(G / 2 MiB) - 1,
 *   (b) obraz nie-tozsamosciowy i r przecina podklad PA, ale nie jest calkowicie dziura aliasu: podklad jest ciagly,
 *       wiec takie regiony sa najwyzej 2 (brzeg poczatkowy i koncowy; regiony wewnetrzne sa PUSTE),
 *   region 0 ma wlasna tablice (st_pt_pierwsze_2m). Razem <= ceil(G / 2 MiB) - 1 + 2.
 * Dla G = KERNEL_MAX_END_ALLOWED = 14 MiB: 7 - 1 + 2 = 8. Ograniczenie jest twarde wylacznie dlatego, ze kazdy obraz
 * (linker, bramka po linkowaniu, etap GRANICA_OBRAZU) konczy sie <= G.
 * ---------------------------------------------------------------------------------------------------------- */
inline constexpr uint64_t REGION_2M = 0x200000ULL;
inline constexpr uint64_t PT_BRZEGI_PODKLADU = 2;

inline constexpr size_t maks_pt_okna_dla_granicy(uint64_t granica) {
    return granica <= REGION_2M ? static_cast<size_t>(PT_BRZEGI_PODKLADU)
                                : static_cast<size_t>((granica + REGION_2M - 1ULL) / REGION_2M - 1ULL + PT_BRZEGI_PODKLADU);
}

/* Etapy 2 i 3 (przed budowa): zgodnosc ukladu z granica i z pojemnoscia puli. */
inline Wynik sprawdz_plan_obrazu(const ObrazJadra::Uklad* u, uint64_t granica, size_t pojemnosc_puli) {
    if (!u || !u->poprawny) return {Etap::PMM_NIEGOTOWY, 0, 0};
    if (u->va_koniec > granica || u->va_poczatek < ObrazJadra::MINIMALNY_ADRES_OBRAZU) {
        return {Etap::GRANICA_OBRAZU, 0, u->va_koniec};
    }
    const size_t potrzebne = ObrazJadra::potrzebne_tablice_pt(*u);
    if (potrzebne > pojemnosc_puli) return {Etap::POJEMNOSC_PT_OKNA, static_cast<uint32_t>(potrzebne), potrzebne};
    return {Etap::OK, 0, potrzebne};
}

/* ------------------------------------------------------------------------------------------------------------
 * Walidacja zbudowanych tablic (etap 5). `tabela(pa)` zwraca wskaznik do tablicy o danym PA albo nullptr (vmm.cpp:
 * wylacznie statyczne tablice .bss obrazu - zadnego dostepu przez HHDM przed jego aktywacja).
 * ---------------------------------------------------------------------------------------------------------- */
inline constexpr uint64_t P = 1ULL << 0;
inline constexpr uint64_t W = 1ULL << 1;
inline constexpr uint64_t U = 1ULL << 2;
inline constexpr uint64_t PS = 1ULL << 7;
inline constexpr uint64_t NX = 1ULL << 63;
inline constexpr uint64_t MASKA_4K = 0x000FFFFFFFFFF000ULL;
inline constexpr uint64_t MASKA_2M = 0x000FFFFFFFE00000ULL;
inline constexpr uint64_t BAZA_HHDM = 0xFFFF800000000000ULL;
inline constexpr unsigned INDEKS_PML4_HHDM = 256;

enum class BladTablic : uint32_t {
    OK = 0,
    KORZEN = 1,               // brak PML4
    WPIS_POSREDNI_BRAK = 2,   // wymagany wpis posredni nieobecny
    WPIS_POSREDNI_FLAGI = 3,  // wpis posredni bez W, z U albo z PS
    TABELA_NIEZNANA = 4,      // wpis wskazuje PA spoza znanych tablic
    POZA_OKNEM_HHDM = 5,      // wpis PDP HHDM >= 4 GiB
    NADMIAROWE_MAPOWANIE = 6, // obecny wpis bez strony w rejestrze / w planie
    BRAK_MAPOWANIA = 7,       // strona rejestru / planu bez liscia
    TLUMACZENIE = 8,          // lisc wskazuje inna ramke
    UPRAWNIENIA = 9,          // W / U / NX / PS niezgodne z kontraktem
};

struct WynikWalidacji {
    BladTablic blad;
    uint64_t adres;   // VA albo PA, ktorej dotyczy blad
};

template <class TabelaZPa>
inline const uint64_t* tabela_z_wpisu(const uint64_t wpis, TabelaZPa& tabela) {
    if (!(wpis & P) || (wpis & PS)) return nullptr;
    return tabela(wpis & MASKA_4K);
}

inline bool wpis_posredni_poprawny(uint64_t e) { return (e & P) && (e & W) && !(e & U) && !(e & PS); }

/*
 * HHDM w bazowym PML4: dla kazdej strony pa < 4 GiB lisc obecny <=> strona_w_rejestrze(pa); obecny lisc: PA == pa,
 * bez U, NX gdy flaga_nx, W == zapis_dozwolony(pa). Liscie 2 MiB tylko dla regionu w calosci w rejestrze i w calosci
 * zapisywalnego. PDP[4..511] HHDM puste.
 */
template <class TabelaZPa, class ZapisDozwolony>
inline WynikWalidacji waliduj_hhdm(const uint64_t* pml4, TabelaZPa tabela, const HhdmKontrakt::Rejestr& r,
                                   ZapisDozwolony zapis_dozwolony, uint64_t flaga_nx) {
    if (!pml4) return {BladTablic::KORZEN, 0};
    const uint64_t e4 = pml4[INDEKS_PML4_HHDM];
    if (!(e4 & P)) return {BladTablic::WPIS_POSREDNI_BRAK, BAZA_HHDM};
    if (!wpis_posredni_poprawny(e4)) return {BladTablic::WPIS_POSREDNI_FLAGI, BAZA_HHDM};
    const uint64_t* pdp = tabela_z_wpisu(e4, tabela);
    if (!pdp) return {BladTablic::TABELA_NIEZNANA, e4 & MASKA_4K};
    for (uint64_t g = 4; g < 512; ++g) {
        if (pdp[g] != 0) return {BladTablic::POZA_OKNEM_HHDM, BAZA_HHDM + g * 0x40000000ULL};
    }
    for (uint64_t g = 0; g < 4; ++g) {
        const uint64_t baza_g = g * 0x40000000ULL;
        const uint64_t e3 = pdp[g];
        if (!(e3 & P)) {
            if (e3 != 0) return {BladTablic::UPRAWNIENIA, BAZA_HHDM + baza_g};
            if (HhdmKontrakt::przecina_rejestr(r, baza_g, 0x40000000ULL)) return {BladTablic::BRAK_MAPOWANIA, baza_g};
            continue;
        }
        if (!wpis_posredni_poprawny(e3)) return {BladTablic::WPIS_POSREDNI_FLAGI, BAZA_HHDM + baza_g};
        const uint64_t* pd = tabela_z_wpisu(e3, tabela);
        if (!pd) return {BladTablic::TABELA_NIEZNANA, e3 & MASKA_4K};
        for (uint64_t i = 0; i < 512; ++i) {
            const uint64_t reg = baza_g + i * REGION_2M;
            const uint64_t e2 = pd[i];
            if (!(e2 & P)) {
                if (e2 != 0) return {BladTablic::UPRAWNIENIA, BAZA_HHDM + reg};
                if (HhdmKontrakt::przecina_rejestr(r, reg, REGION_2M)) return {BladTablic::BRAK_MAPOWANIA, reg};
                continue;
            }
            if (e2 & PS) {
                if ((e2 & MASKA_2M) != reg) return {BladTablic::TLUMACZENIE, BAZA_HHDM + reg};
                if (!(e2 & W) || (e2 & U) || (flaga_nx && !(e2 & NX)) || (!flaga_nx && (e2 & NX)))
                    return {BladTablic::UPRAWNIENIA, BAZA_HHDM + reg};
                for (uint64_t j = 0; j < 512; ++j) {
                    const uint64_t s = reg + j * HhdmKontrakt::STRONA;
                    if (!HhdmKontrakt::strona_w_rejestrze(r, s)) return {BladTablic::NADMIAROWE_MAPOWANIE, s};
                    if (!zapis_dozwolony(s)) return {BladTablic::UPRAWNIENIA, s};
                }
                continue;
            }
            if (!wpis_posredni_poprawny(e2)) return {BladTablic::WPIS_POSREDNI_FLAGI, BAZA_HHDM + reg};
            const uint64_t* pt = tabela_z_wpisu(e2, tabela);
            if (!pt) return {BladTablic::TABELA_NIEZNANA, e2 & MASKA_4K};
            for (uint64_t j = 0; j < 512; ++j) {
                const uint64_t s = reg + j * HhdmKontrakt::STRONA;
                const uint64_t e1 = pt[j];
                const bool w_rej = HhdmKontrakt::strona_w_rejestrze(r, s);
                if (!(e1 & P)) {
                    if (w_rej) return {BladTablic::BRAK_MAPOWANIA, s};
                    if (e1 != 0) return {BladTablic::UPRAWNIENIA, s};
                    continue;
                }
                if (!w_rej) return {BladTablic::NADMIAROWE_MAPOWANIE, s};
                if ((e1 & MASKA_4K) != s) return {BladTablic::TLUMACZENIE, s};
                const bool w = (e1 & W) != 0;
                if (w != zapis_dozwolony(s) || (e1 & U) || (flaga_nx && !(e1 & NX)) || (!flaga_nx && (e1 & NX)))
                    return {BladTablic::UPRAWNIENIA, s};
            }
        }
    }
    return {BladTablic::OK, 0};
}

/*
 * Okno obrazu (kod wykonywany zaraz po przelaczeniu CR3) i strona NULL w bazowym PML4: kazda strona okna ma lisc 4 KiB
 * z PA i flagami DOKLADNIE wg planu ObrazJadra (zaplanuj_strone_bazowa / flagi_strony_bazowej); strona 0 nieobecna;
 * wpisy posrednie dolnej polowy bez U.
 */
template <class TabelaZPa>
inline WynikWalidacji waliduj_okno_obrazu(const uint64_t* pml4, TabelaZPa tabela, const ObrazJadra::Uklad& u,
                                          uint64_t flaga_nx) {
    if (!pml4) return {BladTablic::KORZEN, 0};
    if (!u.poprawny) return {BladTablic::BRAK_MAPOWANIA, 0};
    auto lisc = [&](uint64_t va, uint64_t* wpis) -> BladTablic {
        const uint64_t e4 = pml4[(va >> 39) & 511];
        if (!(e4 & P)) return BladTablic::WPIS_POSREDNI_BRAK;
        if (!wpis_posredni_poprawny(e4)) return BladTablic::WPIS_POSREDNI_FLAGI;
        const uint64_t* pdp = tabela_z_wpisu(e4, tabela);
        if (!pdp) return BladTablic::TABELA_NIEZNANA;
        const uint64_t e3 = pdp[(va >> 30) & 511];
        if (!(e3 & P)) return BladTablic::WPIS_POSREDNI_BRAK;
        if (!wpis_posredni_poprawny(e3)) return BladTablic::WPIS_POSREDNI_FLAGI;
        const uint64_t* pd = tabela_z_wpisu(e3, tabela);
        if (!pd) return BladTablic::TABELA_NIEZNANA;
        const uint64_t e2 = pd[(va >> 21) & 511];
        if (!(e2 & P)) return BladTablic::WPIS_POSREDNI_BRAK;
        if (!wpis_posredni_poprawny(e2)) return BladTablic::WPIS_POSREDNI_FLAGI;   // okno zawsze w tablicach 4 KiB
        const uint64_t* pt = tabela_z_wpisu(e2, tabela);
        if (!pt) return BladTablic::TABELA_NIEZNANA;
        *wpis = pt[(va >> 12) & 511];
        return BladTablic::OK;
    };
    uint64_t e = 0;
    BladTablic b = lisc(0, &e);
    if (b != BladTablic::OK) return {b, 0};
    if (e & P) return {BladTablic::NADMIAROWE_MAPOWANIE, 0};
    for (uint64_t va = u.va_poczatek; va < u.va_koniec; va += ObrazJadra::ROZMIAR_STRONY_4K) {
        b = lisc(va, &e);
        if (b != BladTablic::OK) return {b, va};
        const ObrazJadra::PlanStrony p = ObrazJadra::zaplanuj_strone_bazowa(u, va);
        if (!ObrazJadra::strona_obecna(p)) return {BladTablic::BRAK_MAPOWANIA, va};
        if (!(e & P)) return {BladTablic::BRAK_MAPOWANIA, va};
        if ((e & MASKA_4K) != (p.pa & MASKA_4K)) return {BladTablic::TLUMACZENIE, va};
        if ((e & ~MASKA_4K) != ObrazJadra::flagi_strony_bazowej(u, p, va, flaga_nx)) return {BladTablic::UPRAWNIENIA, va};
    }
    return {BladTablic::OK, 0};
}

} // namespace VmmInicjalizacja

namespace VmmInicjalizacja {

inline constexpr uint64_t MASKA_CR3 = 0x000FFFFFFFFFF000ULL;

/*
 * Sekwencja kontraktu InicjalizujVMM (etapy 1-8, naglowek pliku). `Ops` dostarcza operacje sprzetowe i stan (vmm.cpp:
 * OpsInicjalizacjiVmm; testy hosta: model z rejestrem wywolan):
 *   bool juz_gotowy(); bool pmm_gotowy(); const ObrazJadra::Uklad* uklad(); void wlacz_ochrony();
 *   Wynik przygotuj(); uint64_t pa_pml4(); WynikWalidacji waliduj_hhdm(); WynikWalidacji waliduj_okno();
 *   uint64_t czytaj_cr3(); void zapisz_cr3(uint64_t); bool hhdm_czytelny(uint64_t pa_pml4);
 *   void publikuj_wp(); void publikuj_straznika(); void publikuj_gotowosc(uint64_t pa_pml4); void publikuj_hhdm_pmm();
 *   void zglos_gotowosc(uint64_t pa_pml4);
 * Gwarancje: zadna operacja publikuj_* przed spelnieniem etapow 1-7; po zapisie CR3 kazda porazka przywraca poprzedni
 * CR3; publikuj_hhdm_pmm jest ostatnia operacja zmieniajaca stan (PMM zaczyna zerowac przez HHDM po wszystkim innym).
 */
template <class Ops>
inline Wynik inicjalizuj(Ops& o, uint64_t granica, size_t pojemnosc_puli) {
    if (o.juz_gotowy()) return {Etap::OK, 0, 0};
    if (!o.pmm_gotowy()) return {Etap::PMM_NIEGOTOWY, 0, 0};
    {
        const Wynik w = sprawdz_plan_obrazu(o.uklad(), granica, pojemnosc_puli);
        if (w.etap != Etap::OK) return w;
    }
    o.wlacz_ochrony();
    {
        const Wynik w = o.przygotuj();
        if (w.etap != Etap::OK) return w;
    }
    const uint64_t pa = o.pa_pml4();
    if (pa == 0 || (pa & ~MASKA_CR3) != 0) return {Etap::PA_TABELI_STATYCZNEJ, 5, pa};
    {
        const WynikWalidacji wh = o.waliduj_hhdm();
        if (wh.blad != BladTablic::OK) return {Etap::WALIDACJA_HHDM, static_cast<uint32_t>(wh.blad), wh.adres};
        const WynikWalidacji wo = o.waliduj_okno();
        if (wo.blad != BladTablic::OK) return {Etap::WALIDACJA_OKNA_OBRAZU, static_cast<uint32_t>(wo.blad), wo.adres};
    }
    const uint64_t cr3_poprzedni = o.czytaj_cr3();
    o.zapisz_cr3(pa);
    const uint64_t cr3_po = o.czytaj_cr3();
    if ((cr3_po & MASKA_CR3) != pa) {
        o.zapisz_cr3(cr3_poprzedni);
        return {Etap::AKTYWACJA_CR3, 0, cr3_po};
    }
    if (!o.hhdm_czytelny(pa)) {
        o.zapisz_cr3(cr3_poprzedni);
        return {Etap::HHDM_NIEDOSTEPNY, 0, pa};
    }
    o.publikuj_wp();
    o.publikuj_straznika();
    o.publikuj_gotowosc(pa);
    o.publikuj_hhdm_pmm();
    o.zglos_gotowosc(pa);
    return {Etap::OK, 0, 0};
}

} // namespace VmmInicjalizacja
