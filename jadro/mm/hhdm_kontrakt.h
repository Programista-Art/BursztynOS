#pragma once
/*
 * Bursztyn OS - Faza 6-S.5a-BOOT-SAFE (H1/H4): kontrakt Direct-Map (HHDM) i sanityzacji zwalnianych ramek.
 *
 * Czysta logika (bez asemblera, bez stanu globalnego, bez blokad) - wspolna dla pmm.cpp, vmm.cpp i testow hosta.
 *
 * REJESTR HHDM: zakresy RAM (zakresy) minus wylaczenia, zapisywane WYLACZNIE podczas inicjalizacji PMM i potem
 * niezmienne. Strona `pa` nalezy do rejestru, gdy lezy w calosci w jednym zakresie i nie przecina zadnego wylaczenia.
 * Przepelnienie rejestru = rejestr pusty (fail-closed).
 *
 * NIEZMIENNIK PUBLIKACJI (H1, sprawdzany przez VmmInicjalizacja::waliduj_hhdm PRZED publikacja gotowosci VMM):
 *   dla kazdej strony pa < ROZMIAR_HHDM: lisc HHDM pod BAZA_HHDM + pa w bazowym PML4 jest obecny  <=>  pa w rejestrze;
 *   obecny lisc tlumaczy na pa, nie ma U, ma NX (gdy EFER.NXE), a W == zapis_dozwolony(pa)
 *   (zapis_dozwolony = ObrazJadra::ramka_dopuszcza_zapis: ramki kodu i danych R/O podkladu obrazu sa tylko do odczytu).
 * NIEZMIENNIK UTRZYMANIA (po publikacji): liscie HHDM ramek z rejestru zmienia wylacznie
 *   - rozbicie 1 GiB / 2 MiB (te same PA i uprawnienia, tablica wypelniona przed przelaczeniem wpisu),
 *   - strefa kodu aplikacji (ramki_kodu.h): W=0 dla ramki w stanie != ZWYKLA; W=1 przywracane PRZED powrotem do ZWYKLA,
 *     a straznik PMM odmawia zwolnienia ramki w stanie != ZWYKLA.
 *   Ogolne API mapowania/odmapowania jadra odrzuca VA w oknie HHDM (vmm.cpp: va_w_oknie_hhdm).
 * KONTRAKT SANITYZACJI (H4): PMM pisze przez HHDM tylko wtedy, gdy ocen_sanityzacje() == ZWOLNIJ, tzn. HHDM zostal
 *   opublikowany przez VMM ORAZ KAZDA strona zakresu jest w rejestrze i ma zapisywalny alias - z obu niezmiennikow
 *   wynika, ze aktywny CR3 (gorna polowa wspolna wszystkim przestrzeniom) mapuje caly zakres RW na wlasciwe ramki.
 *   W przeciwnym razie ramki POZOSTAJA zajete (nie wracaja do puli bez wyzerowania) i wynik jest porazka.
 */

#include <stdint.h>
#include <stddef.h>

namespace HhdmKontrakt {

inline constexpr uint64_t STRONA = 0x1000ULL;
inline constexpr uint64_t ROZMIAR_HHDM = 0x100000000ULL;   // HHDM obejmuje dolne 4 GiB (pamiec.h, vmm.cpp)

struct Zakres {
    uint64_t poczatek;   // wlacznie
    uint64_t koniec;     // wylacznie
};

struct Rejestr {
    const Zakres* zakresy;
    size_t liczba_zakresow;
    const Zakres* wylaczenia;
    size_t liczba_wylaczen;
    bool przepelniony;
};

/* Strona 4 KiB `pa` (wyrownana) w rejestrze. */
inline bool strona_w_rejestrze(const Rejestr& r, uint64_t pa) {
    if (r.przepelniony || (pa & (STRONA - 1ULL)) != 0 || pa >= ROZMIAR_HHDM) return false;
    const uint64_t k = pa + STRONA;
    bool w = false;
    for (size_t i = 0; i < r.liczba_zakresow && r.zakresy; ++i) {
        if (pa >= r.zakresy[i].poczatek && k <= r.zakresy[i].koniec) { w = true; break; }
    }
    if (!w) return false;
    for (size_t i = 0; i < r.liczba_wylaczen && r.wylaczenia; ++i) {
        if (pa < r.wylaczenia[i].koniec && k > r.wylaczenia[i].poczatek) return false;
    }
    return true;
}

/* Czy JAKAKOLWIEK strona z [pa, pa + n) (n > 0, wyrownane) nalezy do rejestru. Szybka sciezka: brak przeciecia z
 * zadnym zakresem = falsz bez petli po stronach. */
inline bool przecina_rejestr(const Rejestr& r, uint64_t pa, uint64_t n) {
    if (r.przepelniony || n == 0 || pa >= ROZMIAR_HHDM) return false;
    const uint64_t k = (n > ROZMIAR_HHDM - pa) ? ROZMIAR_HHDM : pa + n;
    bool przeciecie = false;
    for (size_t i = 0; i < r.liczba_zakresow && r.zakresy; ++i) {
        if (pa < r.zakresy[i].koniec && k > r.zakresy[i].poczatek) { przeciecie = true; break; }
    }
    if (!przeciecie) return false;
    for (uint64_t s = pa & ~(STRONA - 1ULL); s < k; s += STRONA) {
        if (strona_w_rejestrze(r, s)) return true;
    }
    return false;
}

enum class Decyzja : uint32_t {
    ZWOLNIJ = 0,                 // HHDM opublikowany, caly zakres w rejestrze, wszystkie aliasy zapisywalne
    ZAKRES_NIEPOPRAWNY = 1,      // n == 0, niewyrownany, przepelnienie, poza oknem HHDM
    HHDM_NIEOPUBLIKOWANY = 2,    // przed publikacja VMM (wczesny rozruch / porazka inicjalizacji)
    REJESTR_PRZEPELNIONY = 3,
    POZA_REJESTREM = 4,          // co najmniej jedna strona bez aliasu HHDM (dziura, wylaczenie)
    ALIAS_TYLKO_DO_ODCZYTU = 5,  // co najmniej jedna strona z aliasem bez W (podklad obrazu R/O)
};

/*
 * Decyzja dla zakresu [pa, pa + liczba_ramek * 4 KiB). `zapis_dozwolony(pa)` - te sama regula, ktora VMM nadaje W
 * liscia HHDM (ObrazJadra::ramka_dopuszcza_zapis). `bledna` (opcjonalnie) - pierwsza strona, ktora zablokowala zgode.
 * Calosc albo nic: ZWOLNIJ wylacznie wtedy, gdy KAZDA strona spelnia warunki.
 */
template <class ZapisDozwolony>
inline Decyzja ocen_sanityzacje(bool hhdm_opublikowany, const Rejestr& r, uint64_t pa, uint64_t liczba_ramek,
                                ZapisDozwolony zapis_dozwolony, uint64_t* bledna = nullptr) {
    if (bledna) *bledna = pa;
    if (liczba_ramek == 0 || (pa & (STRONA - 1ULL)) != 0 || pa >= ROZMIAR_HHDM ||
        liczba_ramek > (ROZMIAR_HHDM - pa) / STRONA) {
        return Decyzja::ZAKRES_NIEPOPRAWNY;
    }
    if (!hhdm_opublikowany) return Decyzja::HHDM_NIEOPUBLIKOWANY;
    if (r.przepelniony) return Decyzja::REJESTR_PRZEPELNIONY;
    for (uint64_t i = 0; i < liczba_ramek; ++i) {
        const uint64_t s = pa + i * STRONA;
        if (!strona_w_rejestrze(r, s)) { if (bledna) *bledna = s; return Decyzja::POZA_REJESTREM; }
        if (!zapis_dozwolony(s)) { if (bledna) *bledna = s; return Decyzja::ALIAS_TYLKO_DO_ODCZYTU; }
    }
    return Decyzja::ZWOLNIJ;
}

inline const char* opis_decyzji(Decyzja d) {
    switch (d) {
    case Decyzja::ZWOLNIJ: return "ZWOLNIJ";
    case Decyzja::ZAKRES_NIEPOPRAWNY: return "ZAKRES_NIEPOPRAWNY";
    case Decyzja::HHDM_NIEOPUBLIKOWANY: return "HHDM_NIEOPUBLIKOWANY";
    case Decyzja::REJESTR_PRZEPELNIONY: return "REJESTR_PRZEPELNIONY";
    case Decyzja::POZA_REJESTREM: return "POZA_REJESTREM";
    case Decyzja::ALIAS_TYLKO_DO_ODCZYTU: return "ALIAS_TYLKO_DO_ODCZYTU";
    }
    return "?";
}

} // namespace HhdmKontrakt
