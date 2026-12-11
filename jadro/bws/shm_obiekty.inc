/*
 * Natywne obiekty SHM (BWS 61+) - jedyny model wlasnosci SHM. Faza 6-S.4: sekcja przeniesiona BEZ ZMIAN SEMANTYKI z
 * bws_nowoczesne.cpp (dolaczana w jego anonimowej przestrzeni nazw), aby test hosta wykonywal ten sam kod
 * (testy/test_6s4_cykl_shm_host.cpp). Nowe: shm_odmapuj_procesu / shm_odbierz_dostep_procesu (F6).
 *
 * Wymagane przez dolaczajacego: STRONA, SHM_*, PZB_MAKS_PROCESOW, aktualny_pid, uklady_procesow, proces_t,
 * utworz_handle/dekoduj_handle, wyzeruj, kmalloc/kfree, ZaalokujRamke, PmmZwolnijRamke + jadro/mm/wlasnosc_ramek.h
 * (WynikZwolnieniaRamki, WlasnoscRamek), FizycznyZakresDoWirtualnego,
 * VmmMapujStroneWspoldzielona, VmmOdmapujStroneWspoldzielona, VmmOdmapujStroneWspoldzielonaWPrzestrzeni,
 * shm_zakoncz_po_nierozstrzygnietym_wycofaniu() - [[noreturn]] zakonczenie BIEZACEGO procesu istniejaca sciezka
 * normalnego wyjscia (6-S.5a akceptacja: fail-stop; jadro: syscalls_zakoncz_proces_po_wyjatku).
 * Opcjonalnie: SHM_HAK_PRZED_ZWOLNIENIEM_RAMKI(pa) - wylacznie wariant diagnostyczny (domyslnie pusty).
 */
#ifndef SHM_HAK_PRZED_ZWOLNIENIEM_RAMKI
#define SHM_HAK_PRZED_ZWOLNIENIEM_RAMKI(pa) ((void)0)
#endif

struct ShmObiekt {
    bool aktywny;
    uint32_t generacja;
    int owner_pid;
    uint32_t flagi;
    uint32_t stron;
    uint64_t rozmiar;
    uint64_t* fizyczne;
    bool dostep[PZB_MAKS_PROCESOW];
    uint32_t mapowania;
    uint32_t wiadomosci;
    /* BOOT-SAFE-R (R-A1): obiekt TERMINALNIE ZATRZYMANY - co najmniej jedna ramka nie zostala przyjeta przez PMM.
     * ramki_zatrzymane: PA nadal w fizyczne[] (jedyne metadane; ramka zajeta, bez mapowan, bez dostepu procesow);
     * ramki_anomalne: PMM nie uznal ramki za zajeta (JUZ_WOLNA/NIE_ZARZADZANA/ADRES_NIEPOPRAWNY) - PA wyzerowany,
     * bez ponownego zwalniania. Obiekt zatrzymany zostaje aktywny (slot nigdy nie jest ponownie uzyty), jest
     * niewidoczny dla uchwytow (shm_z_handle) i nie jest ponawiany automatycznie. shm_zajete obejmuje jego strony
     * niezwolnione (rozliczenie fizyczne nie jest zmniejszane przy porazce).
     * BOOT-SAFE-R2 ramki_nierozstrzygniete: odmowa PMM bez potwierdzenia wlasnosci (PMM_NIEGOTOWY, ODMOWA_STRAZNIKA,
     * wynik nieznany) - PA ZOSTAJE w fizyczne[] (NIEZNANE NIE JEST ZWOLNIONE), wylacznie jako tozsamosc diagnostyczna:
     * obiekt terminalny, bez mapowan, bez dostepu, bez ponowien. */
    uint32_t ramki_zatrzymane;
    uint32_t ramki_anomalne;
    uint32_t ramki_nierozstrzygniete;
};

struct ShmMapowanie {
    bool aktywne;
    uint64_t handle;
    uint64_t adres;
    uint64_t rozmiar;
    uint32_t obiekt;
    /* Faza 6-S.5a-SHM: rekord nieudanej transakcji shm_map, ktorej wycofanie nie potwierdzilo usuniecia wszystkich
     * utworzonych lisci (VMM Blad). NIE jest mapowaniem uzytkownika: adres nie zostal zwrocony, shm_unmap go pomija.
     * Utrzymuje referencje obiektu (mapowania) do potwierdzonego usuniecia lisci w sprzataniu procesu. */
    bool wycofywane;
    uint32_t stron;   // strony [0, stron) objete rekordem: o->stron (mapowanie pelne) albo utworzone przez transakcje
};

ShmObiekt shm[SHM_OBIEKTOW_MAX] = {};
ShmMapowanie* shm_mapowania[PZB_MAKS_PROCESOW] = {};
uint32_t shm_generacje[SHM_OBIEKTOW_MAX] = {};
uint64_t shm_zajete = 0;
/* BOOT-SAFE-R (R-A1): liczniki globalne (diagnostyka i testy): ramki SHM przyjete przez PMM, zatrzymane, anomalne. */
uint64_t shm_ramki_zwolnione = 0;
uint64_t shm_ramki_zatrzymane = 0;
uint64_t shm_ramki_anomalne = 0;
uint64_t shm_ramki_nierozstrzygniete = 0;   // BOOT-SAFE-R2

bool shm_zatrzymany(const ShmObiekt& o) {
    return o.ramki_zatrzymane != 0 || o.ramki_anomalne != 0 || o.ramki_nierozstrzygniete != 0;
}

ShmObiekt* shm_z_handle(uint64_t handle, uint32_t* indeks_out = nullptr) {
    uint32_t i = 0, gen = 0;
    if (!dekoduj_handle(handle, SHM_OBIEKTOW_MAX, &i, &gen)) return nullptr;
    if (!shm[i].aktywny || shm[i].generacja != gen || shm_zatrzymany(shm[i])) return nullptr;
    if (indeks_out) *indeks_out = i;
    return &shm[i];
}

/* Faza 6-S.5a akceptacja: dlugosc i obiekt rekordu zgodne z jego rodzajem. Rekord pelny obejmuje dokladnie o.stron
 * stron; rekord wycofania - strony utworzone przed porazka, czyli 1 <= stron < o.stron (warunek B wymaga Blad co
 * najmniej jednej utworzonej strony, a porazka dotyczy strony `stron`). Inny stan to niespojne metadane: rekord i
 * referencja zostaja (bez zwolnienia ramek), zamiast cichego obciecia zakresu. Nie jest to ochrona przed dowolnym
 * uszkodzeniem pamieci jadra - wylacznie wykrycie niespojnosci tych pol. */
bool shm_rekord_spojny(const ShmMapowanie& m, uint32_t indeks_obiektu, const ShmObiekt& o) {
    if (m.obiekt != indeks_obiektu) return false;
    return m.wycofywane ? (m.stron != 0 && m.stron < o.stron) : (m.stron == o.stron);
}

bool shm_ma_dostep(const ShmObiekt& o, int pid) {
    return pid > 0 && pid < static_cast<int>(PZB_MAKS_PROCESOW) && o.dostep[pid];
}

/*
 * BOOT-SAFE-R (R-A1): zwolnienie ramek fizyczne[0, liczba) z rozliczeniem kazdej ramki osobno. ZWOLNIONA: PA zerowany
 * (zadnego ponownego zwolnienia), `rozliczone` -> shm_zajete zmniejszane o strone. ZACHOWANA i (R2) NIEROZSTRZYGNIETA:
 * PA zostaje (tozsamosc). ANOMALIA: PA zerowany, bez rozliczenia zwolnienia. Zwraca bilans; obiekt mozna zakonczyc tylko przy calkowite().
 */
WlasnoscRamek::Bilans shm_zwolnij_ramki(ShmObiekt& o, uint32_t liczba, bool rozliczone) {
    WlasnoscRamek::Bilans b{};
    for (uint32_t p = 0; p < liczba && o.fizyczne; ++p) {
        const uint64_t pa = o.fizyczne[p];
        if (!pa) continue;
        SHM_HAK_PRZED_ZWOLNIENIEM_RAMKI(pa);   // diagnostyka 6-S.4 (w produkcji pusty)
        const WlasnoscRamek::Skutek sk = WlasnoscRamek::skutek(PmmZwolnijRamke(pa));
        b.dolicz(sk);
        if (sk == WlasnoscRamek::Skutek::ZACHOWANA) { ++shm_ramki_zatrzymane; continue; }
        if (sk == WlasnoscRamek::Skutek::NIEROZSTRZYGNIETA) { ++shm_ramki_nierozstrzygniete; continue; }
        o.fizyczne[p] = 0;
        if (sk == WlasnoscRamek::Skutek::ANOMALIA) { ++shm_ramki_anomalne; continue; }
        ++shm_ramki_zwolnione;
        if (rozliczone && shm_zajete >= STRONA) shm_zajete -= STRONA;
    }
    return b;
}

void shm_sprobuj_zwolnic(uint32_t i) {
    if (i >= SHM_OBIEKTOW_MAX) return;
    ShmObiekt& o = shm[i];
    /* Obiekt zatrzymany: stan terminalny, bez automatycznego ponowienia (shm_odbierz_dostep_procesu iteruje wszystkie
     * aktywne obiekty przy kazdym zakonczeniu procesu). */
    if (!o.aktywny || shm_zatrzymany(o) || o.mapowania != 0 || o.wiadomosci != 0) return;
    for (uint32_t pid = 1; pid < PZB_MAKS_PROCESOW; ++pid)
        if (o.dostep[pid]) return;
    const WlasnoscRamek::Bilans b = shm_zwolnij_ramki(o, o.stron, true);
    if (!b.calkowite()) {
        /* Logiczne zniszczenie bez fizycznego zwolnienia: metadane zachowane (fizyczne[], stron, rozmiar). */
        o.ramki_zatrzymane = static_cast<uint32_t>(b.zachowane);
        o.ramki_anomalne = static_cast<uint32_t>(b.anomalie);
        o.ramki_nierozstrzygniete = static_cast<uint32_t>(b.nierozstrzygniete);
        return;
    }
    if (o.fizyczne) kfree(o.fizyczne);
    const uint32_t gen = o.generacja;
    o = {};
    o.generacja = gen;
}

/* BOOT-SAFE-R (R-A1): wycofanie shm_create po porazce. Ramki [0, liczba) sa swieze, bez mapowan i bez dostepu innych
 * procesow; nie byly rozliczone w shm_zajete. Calkowite zwolnienie: metadane usuwane jak dotad. Inaczej obiekt
 * zostaje opublikowany w slocie jako TERMINALNIE ZATRZYMANY (bez dostepu, niewidoczny dla uchwytow), a shm_zajete
 * obejmuje jego zatrzymane strony - jedyne metadane ramek (fizyczne[]) nie sa porzucane. */
void shm_wycofaj_tworzenie(uint32_t slot, ShmObiekt& nowy, uint32_t liczba) {
    const WlasnoscRamek::Bilans b = shm_zwolnij_ramki(nowy, liczba, false);
    if (b.calkowite()) {
        kfree(nowy.fizyczne);
        return;
    }
    for (uint32_t pid = 0; pid < PZB_MAKS_PROCESOW; ++pid) nowy.dostep[pid] = false;
    nowy.ramki_zatrzymane = static_cast<uint32_t>(b.zachowane);
    nowy.ramki_anomalne = static_cast<uint32_t>(b.anomalie);
    nowy.ramki_nierozstrzygniete = static_cast<uint32_t>(b.nierozstrzygniete);
    shm_zajete += b.utrzymane() * STRONA;
    shm[slot] = nowy;
}

uint64_t shm_create(proces_t& proces, uint64_t size, uint64_t flags64) {
    if (size == 0 || size > SHM_ROZMIAR_MAX ||
        size > UINT64_MAX - (STRONA - 1ULL)) return 0;
    const uint32_t flags = static_cast<uint32_t>(flags64);
    if (static_cast<uint64_t>(flags) != flags64 ||
        (flags & ~(BWS_SHM_READ | BWS_SHM_WRITE)) != 0 ||
        (flags & BWS_SHM_READ) == 0) return 0;
    const uint64_t rounded = (size + STRONA - 1ULL) & ~(STRONA - 1ULL);
    if (rounded > SHM_GLOBAL_MAX || shm_zajete > SHM_GLOBAL_MAX - rounded)
        return 0;
    uint32_t slot = SHM_OBIEKTOW_MAX;
    for (uint32_t i = 0; i < SHM_OBIEKTOW_MAX; ++i)
        if (!shm[i].aktywny) { slot = i; break; }
    if (slot == SHM_OBIEKTOW_MAX) return 0;

    ShmObiekt nowy{};
    nowy.aktywny = true;
    nowy.owner_pid = aktualny_pid;
    nowy.flagi = flags;
    nowy.rozmiar = size;
    nowy.stron = static_cast<uint32_t>(rounded / STRONA);
    nowy.fizyczne = static_cast<uint64_t*>(
        kmalloc(static_cast<uint64_t>(nowy.stron) * sizeof(uint64_t)));
    if (!nowy.fizyczne) return 0;
    wyzeruj(nowy.fizyczne,
            static_cast<size_t>(nowy.stron) * sizeof(uint64_t));
    nowy.dostep[aktualny_pid] = true;
    uint32_t gen = ++shm_generacje[slot];
    if (gen == 0) gen = ++shm_generacje[slot];
    nowy.generacja = gen;

    for (uint32_t p = 0; p < nowy.stron; ++p) {
        void* frame = ZaalokujRamke();
        if (!frame) {
            shm_wycofaj_tworzenie(slot, nowy, p);
            return 0;
        }
        const uint64_t pa = reinterpret_cast<uint64_t>(frame);
        nowy.fizyczne[p] = pa;   // R-A1: ramka rozliczana od chwili przydzialu (takze w wycofaniu)
        void* kva = FizycznyZakresDoWirtualnego(pa, STRONA);
        if (!kva) {
            shm_wycofaj_tworzenie(slot, nowy, p + 1);
            return 0;
        }
        wyzeruj(kva, STRONA);
    }
    shm[slot] = nowy;
    shm_zajete += rounded;
    (void)proces;
    return utworz_handle(slot, gen);
}

uint64_t shm_map(proces_t&, uint64_t handle, uint64_t flags64) {
    uint32_t obj_index = 0;
    ShmObiekt* o = shm_z_handle(handle, &obj_index);
    const uint32_t flags = static_cast<uint32_t>(flags64);
    if (!o || !shm_ma_dostep(*o, aktualny_pid) ||
        static_cast<uint64_t>(flags) != flags64 ||
        (flags & ~(BWS_SHM_READ | BWS_SHM_WRITE)) != 0 ||
        (flags & BWS_SHM_READ) == 0 || (flags & ~o->flagi) != 0) return 0;
    ShmMapowanie*& mapy = shm_mapowania[aktualny_pid];
    if (!mapy) {
        mapy = static_cast<ShmMapowanie*>(kmalloc(
            sizeof(ShmMapowanie) * SHM_MAPOWAN_NA_PROCES));
        if (!mapy) return 0;
        wyzeruj(mapy, sizeof(ShmMapowanie) * SHM_MAPOWAN_NA_PROCES);
    }
    uint32_t slot = SHM_MAPOWAN_NA_PROCES;
    for (uint32_t i = 0; i < SHM_MAPOWAN_NA_PROCES; ++i)
        if (!mapy[i].aktywne) { slot = i; break; }
    if (slot == SHM_MAPOWAN_NA_PROCES) return 0;
    const auto& layout = uklady_procesow[aktualny_pid];
    const uint64_t adres = (layout.wersja == 2 ? layout.shm_baza : SHM_BAZA) + static_cast<uint64_t>(slot) * SHM_SLOT_STRIDE;
    uint32_t mapped = 0;
    for (; mapped < o->stron; ++mapped) {
        const uint64_t va = adres + static_cast<uint64_t>(mapped) * STRONA;
        if (!VmmMapujStroneWspoldzielona(
                reinterpret_cast<void*>(va),
                reinterpret_cast<void*>(o->fizyczne[mapped]),
                (flags & BWS_SHM_WRITE) != 0)) break;
    }
    if (mapped != o->stron) {
        /* Faza 6-S.5a-SHM: wycofanie transakcyjne. Liscie [0, utworzone) utworzyla ta transakcja (VMM odmawia mapowania
         * na obecny lisc, a lisc jest zapisywany jako ostatni krok prymitywu); strona `utworzone` (porazka) NIE jest
         * dotykana - pod jej VA moze byc obcy lisc. Prymityw trojwartosciowy w biezacej przestrzeni: Usuniety/Brak =
         * lisc nie istnieje, Blad = lisc moze istniec. Kazda strona jest probowana raz (petla ograniczona przez stron). */
        const uint32_t utworzone = mapped;
        bool wycofane = true;
        while (mapped != 0) {
            --mapped;
            if (VmmOdmapujStroneWspoldzielonaWPrzestrzeni(nullptr, reinterpret_cast<void*>(
                    adres + static_cast<uint64_t>(mapped) * STRONA), o->fizyczne[mapped]) < 0) wycofane = false;
        }
        if (!wycofane) {
            /* Warunek B: lisc utworzony przez te transakcje moze istniec - rekord wlasnosci (tylko strony utworzone) i
             * referencja obiektu zostaja do potwierdzonego usuniecia w sprzataniu procesu; slot nie wraca do puli.
             * Faza 6-S.5a akceptacja: FAIL-STOP. Pozostaly lisc (obecny, U) nadal dawalby procesowi dostep sprzetowy
             * do ramki obiektu mimo zwrotu 0 - takze po shm_close (odebraniu dostepu) - a shm_unmap go nie usuwa.
             * Proces NIE wraca do Ring 3: rekord jest opublikowany PRZED zakonczeniem, ktore uzywa istniejacej
             * sciezki normalnego wyjscia (posprzataj(pid, true) w CR3 procesu, potem odroczone sprzatanie schedulera;
             * stos jadra i przestrzen niszczone dopiero w kontekscie timera). */
            mapy[slot] = {true, handle, adres, o->rozmiar, obj_index, true, utworzone};
            ++o->mapowania;
            shm_zakoncz_po_nierozstrzygnietym_wycofaniu();
        }
        return 0;
    }
    mapy[slot] =
        {true, handle, adres, o->rozmiar, obj_index, false, o->stron};
    ++o->mapowania;
    return adres;
}

uint64_t shm_unmap(uint64_t adres) {
    if ((adres & (STRONA - 1ULL)) != 0) return 0;
    ShmMapowanie* mapy = shm_mapowania[aktualny_pid];
    if (!mapy) return 0;
    for (uint32_t i = 0; i < SHM_MAPOWAN_NA_PROCES; ++i) {
        ShmMapowanie& m = mapy[i];
        if (!m.aktywne || m.wycofywane || m.adres != adres) continue;   // 6-S.5a-SHM: rekord wycofania nie jest mapowaniem
        uint32_t oi_h = 0;
        ShmObiekt* o = shm_z_handle(m.handle, &oi_h);
        if (!o || !shm_rekord_spojny(m, oi_h, *o)) return 0;            // 6-S.5a akceptacja: niespojny rekord - odmowa
        uint32_t done = 0;
        for (; done < o->stron; ++done)
            if (!VmmOdmapujStroneWspoldzielona(reinterpret_cast<void*>(
                    adres + static_cast<uint64_t>(done) * STRONA), o->fizyczne[done])) break;
        if (done != o->stron) return 0;
        const uint32_t oi = m.obiekt;
        m = {};
        if (o->mapowania) --o->mapowania;
        shm_sprobuj_zwolnic(oi);
        return 1;
    }
    return 0;
}

uint64_t shm_close(uint64_t handle) {
    uint32_t index = 0;
    ShmObiekt* o = shm_z_handle(handle, &index);
    if (!o || !shm_ma_dostep(*o, aktualny_pid)) return 0;
    o->dostep[aktualny_pid] = false;
    shm_sprobuj_zwolnic(index);
    return 1;
}

/*
 * Faza 6-S.4 (F6). Usuniecie WSZYSTKICH mapowan SHM procesu `pid` z jego przestrzeni `przestrzen` (nullptr = biezace
 * CR3, czyli samozakonczenie), takze gdy przestrzen jest nieaktywna (sprzatanie odroczone po BWS 97 / eskalacji).
 *
 * Niezmienniki:
 *  - licznik `mapowania` obiektu jest zmniejszany, a rekord mapowania kasowany, DOPIERO gdy kazda strona tego mapowania
 *    ma potwierdzony brak liscia w przestrzeni procesu (VMM: 1 = usuniety, 0 = brak). Blad (-1) pozostawia rekord i licznik
 *    nietkniete - ramka nie moze wrocic do PMM, dopoki lisc moze istniec; Faza 6-S.5a: lisc wskazujacy inna ramke niz
 *    o->fizyczne[p] to takze Blad (nie jest usuwany);
 *  - wywolanie jest idempotentne i bezpieczne przy ponowieniu: strony juz usuniete daja 0 (brak), rekordy usuniete nie
 *    sa liczone drugi raz;
 *  - ramki trafiaja do PMM wylacznie przez shm_sprobuj_zwolnic (mapowania == 0, brak wiadomosci, brak dostepu);
 *  - Faza 6-S.5a-SHM: rekord wycofywany (nieudane shm_map z Blad wycofania) jest dokanczany tak samo, ale tylko dla
 *    stron utworzonych przez tamta transakcje (m.stron) - strona porazki moze zawierac obcy lisc i nie jest dotykana.
 * Zwraca true, gdy proces nie ma juz zadnego rekordu mapowania SHM.
 */
bool shm_odmapuj_procesu(int pid, void* przestrzen) {
    if (pid <= 0 || pid >= static_cast<int>(PZB_MAKS_PROCESOW)) return true;
    ShmMapowanie* mapy = shm_mapowania[pid];
    if (!mapy) return true;
    bool komplet = true;
    for (uint32_t i = 0; i < SHM_MAPOWAN_NA_PROCES; ++i) {
        ShmMapowanie& m = mapy[i];
        if (!m.aktywne) continue;
        uint32_t oi_h = 0;
        ShmObiekt* o = shm_z_handle(m.handle, &oi_h);
        if (!o) { komplet = false; continue; }   // obiekt nie moze zniknac przy mapowania > 0: niespojnosc, nie zwalniac
        /* 6-S.5a akceptacja: zamiast min(m.stron, o->stron) - rekord o niespojnej dlugosci albo obiekcie zostaje
         * (bez odmapowania i bez zwolnienia referencji); proces konczy sie w stanie terminalnym sprzatania. */
        if (!shm_rekord_spojny(m, oi_h, *o)) { komplet = false; continue; }
        bool strony_usuniete = true;
        const uint32_t n = m.stron;   // 6-S.5a-SHM: tylko strony objete rekordem (spojnosc sprawdzona wyzej)
        for (uint32_t p = 0; p < n; ++p) {
            if (VmmOdmapujStroneWspoldzielonaWPrzestrzeni(przestrzen, reinterpret_cast<void*>(
                    m.adres + static_cast<uint64_t>(p) * STRONA), o->fizyczne[p]) < 0) { strony_usuniete = false; break; }
        }
        if (!strony_usuniete) { komplet = false; continue; }
        const uint32_t oi = m.obiekt;
        m = {};
        if (o->mapowania) --o->mapowania;
        shm_sprobuj_zwolnic(oi);
    }
    if (komplet) {
        kfree(mapy);
        shm_mapowania[pid] = nullptr;
    }
    return komplet;
}

/* Odebranie procesowi dostepu do wszystkich obiektow (idempotentne). Obiekt z zywymi mapowaniami nie jest zwalniany. */
void shm_odbierz_dostep_procesu(int pid) {
    if (pid <= 0 || pid >= static_cast<int>(PZB_MAKS_PROCESOW)) return;
    for (uint32_t i = 0; i < SHM_OBIEKTOW_MAX; ++i) {
        if (!shm[i].aktywny) continue;
        shm[i].dostep[pid] = false;
        shm_sprobuj_zwolnic(i);
    }
}

/* Zakonczenie procesu (bws_nowoczesne_posprzataj_proces). aktywny_cr3: CR3 = przestrzen procesu (samozakonczenie,
 * zakonczenie po wyjatku) - liscie usuwane tutaj (z invlpg). Inaczej rekordy mapowan zostaja dla etapu Shm schedulera. */
void shm_posprzataj_przy_zakonczeniu(int pid, bool aktywny_cr3) {
    if (aktywny_cr3) (void)shm_odmapuj_procesu(pid, nullptr);   // niekompletne: rekordy zostaja dla schedulera
    shm_odbierz_dostep_procesu(pid);
}

/* Etap Shm sprzatania odroczonego (scheduler). true = brak rekordow mapowan SHM procesu. Bezpieczne przy ponowieniu. */
bool shm_krok_sprzatania_odroczonego(int pid, void* przestrzen) {
    if (pid <= 0 || pid >= static_cast<int>(PZB_MAKS_PROCESOW)) return true;
    if (!przestrzen) return shm_mapowania[pid] == nullptr;   // brak przestrzeni: rekordow nie da sie zweryfikowac
    const bool komplet = shm_odmapuj_procesu(pid, przestrzen);
    shm_odbierz_dostep_procesu(pid);
    return komplet;
}
