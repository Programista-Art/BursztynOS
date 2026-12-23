/*
 * Bursztyn OS - Implementacja Architektury i Ochrony Stosow Jadra Ring 0
 */

#include "stos_jadra.h"
#include "pamiec.h"
#include "pzb.h"
#include "obraz_jadra.h"
#include "stosy_awaryjne.h"

extern "C" uint64_t tss_ist_podstawa(uint32_t indeks);
extern "C" uint64_t tss_ist_szczyt(uint32_t indeks);
extern "C" bool tss_publikuj_ist(uint32_t indeks, uint64_t szczyt);

static_assert(StosyAwaryjne::KANAREK == KERNEL_STACK_CANARY &&
              StosyAwaryjne::ZNAK_WODNY == STACK_WATERMARK_BYTE, "wspolny kanarek/znak wodny");
static_assert(static_cast<uint64_t>(PZB_MAKS_PROCESOW) * ROZMIAR_SLOTU_PROCESU_BAJTY <=
              BAZA_STOSOW_AWARYJNYCH - BAZA_STOSOW_JADRA, "sloty PID nie zachodza na stosy awaryjne");
static_assert(((BAZA_STOSOW_AWARYJNYCH ^ (BAZA_STOSOW_AWARYJNYCH + StosyAwaryjne::ROZMIAR_REGIONU - 1)) >> 39) == 0,
              "stosy awaryjne w jednym slocie PML4 (wspolnym dla wszystkich CR3)");

/*
 * Symbole stosu startowego z boot.S (.bss, 64 KiB).
 * stack_bottom = dolna granica, stack_top = szczyt (adres za tablica).
 */
extern "C" uint8_t stack_bottom[];
extern "C" uint8_t stack_top[];

namespace {

constexpr uint16_t PORT_COM1 = 0x3F8;

#ifdef BURSZTYN_STOS_HOST_TEST
/* BOOT-SAFE-R2: test hosta wykonuje produkcyjny kod stosow (testy/test_6s5a_boot_safe_r2_host.cpp) - wyjscie COM1
 * przechwytuje atrapa. W jadrze makro nie jest zdefiniowane (budowa produkcyjna: ponizsza galaz asm). */
void stos_host_com1(uint16_t port, uint8_t wartosc);
static inline void serial_outb(uint16_t port, uint8_t wartosc) { stos_host_com1(port, wartosc); }
#else
static inline void serial_outb(uint16_t port, uint8_t wartosc) {
    asm volatile(
        "outb %0, %1"
        :
        : "a"(wartosc), "Nd"(port)
        : "memory"
    );
}
#endif

void serial_wypisz(const char* tekst) {
    if (!tekst) return;
    for (size_t i = 0; tekst[i] != '\0'; ++i) {
        serial_outb(PORT_COM1, static_cast<uint8_t>(tekst[i]));
    }
}

void uint_do_hex_str(uint64_t wartosc, char* bufor) {
    if (!bufor) return;
    static constexpr char CYFRY[] = "0123456789ABCDEF";
    for (int i = 15; i >= 0; --i) {
        bufor[i] = CYFRY[wartosc & 0xFULL];
        wartosc >>= 4;
    }
    bufor[16] = '\0';
}

void uint_do_dec_str(uint64_t wartosc, char* bufor, size_t pojemnosc) {
    if (!bufor || pojemnosc == 0) return;
    if (wartosc == 0) {
        if (pojemnosc > 1) { bufor[0] = '0'; bufor[1] = '\0'; }
        else { bufor[0] = '\0'; }
        return;
    }
    char tmp[24] = {};
    size_t n = 0;
    while (wartosc > 0 && n < sizeof(tmp)) {
        tmp[n++] = static_cast<char>('0' + (wartosc % 10ULL));
        wartosc /= 10ULL;
    }
    size_t out = 0;
    while (n > 0 && out + 1 < pojemnosc) {
        bufor[out++] = tmp[--n];
    }
    bufor[out] = '\0';
}

bool g_stosy_zainicjalizowane = false;
StosMetryki g_metryki[PZB_MAKS_PROCESOW]{};
/* BOOT-SAFE-R2: rekord terminalny slotu stosu Ring 0 (metadane lokalne wlasciciela: tozsamosc ramki nieprzyjetej przez
 * PMM). Slot terminalny nigdy nie jest ponownie przydzielany ani przetwarzany. */
WlasnoscRamek::RekordZasobu g_stosy_zatrzymane[PZB_MAKS_PROCESOW]{};

/* 6-S.5a-IST: stan chronionych stosow awaryjnych (ramki - wlasnosc na cale zycie jadra). */
StosyAwaryjne::Stan g_stosy_awaryjne{};

/* Operacje jadra dla stosy_awaryjne.h: PMM, VMM (istniejace prymitywy, wspolna gorna polowa), TSS. */
struct OpsStosowAwaryjnych {
    void* korzenie[16];
    size_t liczba = 0;
    bool przygotuj_korzenie() {
        void* baza = VmmDiagBazowePml4();
        liczba = VmmDiagKorzenie(korzenie, sizeof(korzenie) / sizeof(korzenie[0]));
        // Wymagamy aktywnego CR3 bazy (mapowanie jadra idzie przez aktywny korzen) i kompletnej listy klonow.
        if (!baza || liczba == 0 || korzenie[0] != baza || PobierzAktualnePML4() != baza ||
            VmmDiagLiczbaPrzestrzeni() + 1 != liczba) {
            liczba = 0;
            return false;
        }
        return true;
    }
    bool w_oknie_obrazu(uint64_t va, uint64_t n) {
        const ObrazJadra::Uklad* u = ObrazJadraAktywny();
        return !u || ObrazJadra::okno_przecina(*u, va, n);
    }
    uint32_t liczba_korzeni() { return static_cast<uint32_t>(liczba); }
    bool efektywne(uint32_t k, uint64_t va, StosyAwaryjne::Efektywne* out) {
        if (k >= liczba || !out) return false;
        VmmEfektywneMapowanie m{};
        if (!VmmDiagEfektywneMapowanie(korzenie[k], va, &m)) return false;
        *out = {m.obecna, m.user, m.zapis, m.nx, m.duza, m.pa};
        return true;
    }
    bool nx_wymagany() { return VmmNxGotowy(); }
    uint64_t alokuj_ramke() { return reinterpret_cast<uint64_t>(ZaalokujRamke()); }
    void zwolnij_ramke(uint64_t pa) { ZwolnijRamke(reinterpret_cast<void*>(pa)); }
    bool mapuj(uint64_t va, uint64_t pa) {
        return VmmMapujNowaStroneJadra(reinterpret_cast<void*>(va), reinterpret_cast<void*>(pa));
    }
    uint64_t odmapuj(uint64_t va) { return reinterpret_cast<uint64_t>(VmmOdmapujStroneJadra(reinterpret_cast<void*>(va))); }
    uint8_t* wskaznik(uint64_t va) { return reinterpret_cast<uint8_t*>(va); }
    uint64_t wolne_ramki() { return pmm_pobierz_wolne_ramki(); }
    bool publikuj_ist(uint32_t ist, uint64_t szczyt) { return tss_publikuj_ist(ist, szczyt); }
    uint64_t odczytaj_ist(uint32_t ist) { return tss_ist_szczyt(ist); }
};

void serial_hex(const char* etykieta, uint64_t w) {
    char b[17];
    uint_do_hex_str(w, b);
    serial_wypisz(etykieta);
    serial_wypisz(b);
}

/*
 * Instalacja chronionych stosow IST: przygotowanie (transakcyjne) -> publikacja. Dowod dla KVM-3 w logu COM1:
 * linia na stos (szczyt, straznicy, ramki, surowe wpisy wszystkich poziomow pierwszej strony) + narzut PMM.
 */
bool stosy_awaryjne_zainstaluj() {
    using namespace StosyAwaryjne;
    OpsStosowAwaryjnych o;
    if (!o.przygotuj_korzenie()) {
        serial_wypisz("[IST] BLAD: brak spojnego zestawu korzeni VMM (wymagany aktywny CR3 bazy)\n");
        return false;
    }
    const Wynik w = przygotuj(o, g_stosy_awaryjne, BAZA_STOSOW_AWARYJNYCH, BAZA_STOSOW_JADRA,
                              KONIEC_REGIONU_STOSOW_JADRA, BAZA_STOSOW_JADRA,
                              BAZA_STOSOW_JADRA + static_cast<uint64_t>(PZB_MAKS_PROCESOW) * ROZMIAR_SLOTU_PROCESU_BAJTY);
    if (w != Wynik::OK) {
        serial_wypisz("[IST] BLAD przygotowania: ");
        serial_wypisz(opis(w));
        serial_hex(" zatrzymane_ramki=0x", g_stosy_awaryjne.ramki_zatrzymane);
        serial_wypisz(" (stare stosy rozruchowe pozostaja w TSS)\n");
        return false;
    }
    const Wynik p = opublikuj(o, g_stosy_awaryjne);
    if (p != Wynik::OK) {
        // Po czesciowej publikacji nie ma bezpiecznego wycofania: ramki pozostaja zmapowane i zatrzymane.
        serial_wypisz("[IST] BLAD publikacji: ");
        serial_wypisz(opis(p));
        serial_wypisz("\n");
        return false;
    }
    for (uint32_t i = 0; i < LICZBA; ++i) {
        serial_hex("[IST] ist=0x", indeks_ist(i));
        serial_hex(" tss=0x", tss_ist_szczyt(indeks_ist(i)));
        serial_hex(" podstawa=0x", podstawa(g_stosy_awaryjne.region, i));
        serial_hex(" straznik_d=0x", straznik_dolny(g_stosy_awaryjne.region, i));
        serial_hex(" straznik_g=0x", straznik_gorny(g_stosy_awaryjne.region, i));
        serial_wypisz(" ramki=");
        for (uint64_t j = 0; j < STRONY_STOSU; ++j) {
            serial_hex(j ? ",0x" : "0x", g_stosy_awaryjne.ramki[i][j]);
        }
        VmmEfektywneMapowanie m{};
        (void)VmmDiagEfektywneMapowanie(o.korzenie[0], podstawa(g_stosy_awaryjne.region, i), &m);
        serial_wypisz(" pte=");
        for (uint32_t l = 0; l < m.poziomy; ++l) serial_hex(l ? ",0x" : "0x", m.wpisy[l]);
        (void)VmmDiagEfektywneMapowanie(o.korzenie[0], straznik_dolny(g_stosy_awaryjne.region, i), &m);
        serial_hex(" straznik_d_obecny=0x", m.obecna ? 1 : 0);
        (void)VmmDiagEfektywneMapowanie(o.korzenie[0], straznik_gorny(g_stosy_awaryjne.region, i), &m);
        serial_hex(" straznik_g_obecny=0x", m.obecna ? 1 : 0);
        serial_wypisz("\n");
    }
    serial_hex("[IST] wolne_ramki_przed=0x", g_stosy_awaryjne.wolne_przed);
    serial_hex(" po=0x", g_stosy_awaryjne.wolne_po);
    serial_wypisz(" opublikowane=1\n");
    return true;
}

} // namespace

bool stos_jadra_inicjalizuj() {
    if (g_stosy_zainicjalizowane) return true;

    // Utworzenie galezi PML4 dla stosow jadra przed pierwszym startem procesu Ring 3.
    // Mapujemy tymczasowa ramke pod adresem pierwszego slotu i natychmiast ja odmapowujemy.
    void* pa = ZaalokujRamke();
    if (!pa) {
        serial_wypisz("[STACK] BLAD: Brak ramki dla inicjalizacji galezi PML4 stosow!\n");
        return false;
    }

    const uint64_t test_va = BAZA_STOSOW_JADRA + ROZMIAR_GUARD_PAGE_BAJTY;
    if (!VmmMapujNowaStroneJadra(reinterpret_cast<void*>(test_va), pa)) {
        ZwolnijRamke(pa);
        serial_wypisz("[STACK] BLAD: Nie udalo sie zmapowac galezi PML4 stosow!\n");
        return false;
    }

    void* zwrocone_pa = VmmOdmapujStroneJadra(reinterpret_cast<void*>(test_va));
    if (zwrocone_pa != pa) {
        // 6-S.5a-IST: wynik nie jest juz ignorowany. Ramki nie zwalniamy - moze byc wciaz zmapowana.
        serial_wypisz("[STACK] BLAD: Nie udalo sie odmapowac strony testowej galezi stosow!\n");
        return false;
    }
    ZwolnijRamke(zwrocone_pa);

    // 6-S.5a-IST: chronione stosy IST1..3 (zastepuja nieskuteczna probe odmapowania strony .bss w oknie obrazu).
    if (!stosy_awaryjne_zainstaluj()) {
        return false;
    }

    g_stosy_zainicjalizowane = true;

    // Przydziel chroniony slot stosu dla PID 0 (jadro / watek idle). 6-S.5a-IST: blad nie jest juz ignorowany.
    if (!stos_jadra_przydziel(0, nullptr, nullptr)) {
        serial_wypisz("[STACK] BLAD: Nie udalo sie przydzielic slotu stosu PID 0!\n");
        return false;
    }

    serial_wypisz("[STACK] Podsystem chronionych stosow Ring 0 zainicjalizowany.\n");
    return true;
}

bool stos_jadra_przydziel(int pid, uint64_t* out_baza, uint64_t* out_szczyt) {
    if (pid < 0 || pid >= static_cast<int>(PZB_MAKS_PROCESOW)) return false;

    if (!g_stosy_zainicjalizowane) {
        if (!stos_jadra_inicjalizuj()) return false;
    }

    // BOOT-SAFE-R2: slot z niezwolnionymi ramkami (rekord terminalny) nigdy nie jest ponownie uzyty - takze wtedy,
    // gdy VA ramki nieprzyjetej jest juz odmapowany (mapowanie nad nia zgubiloby jej tozsamosc).
    if (g_stosy_zatrzymane[pid].terminalny) {
        serial_wypisz("[STACK] BLAD: slot stosu jadra terminalnie zatrzymany (ramki nieprzyjete przez PMM)\n");
        return false;
    }

    const uint64_t slot_va = BAZA_STOSOW_JADRA + static_cast<uint64_t>(pid) * ROZMIAR_SLOTU_PROCESU_BAJTY;
    const uint64_t stack_base = slot_va + ROZMIAR_GUARD_PAGE_BAJTY;
    const uint64_t stack_top = stack_base + ROZMIAR_STOSU_JADRA_BAJTY;

    // Alokujemy 16 ramek fizycznych
    void* ramki[ROZMIAR_STOSU_JADRA_STRONY] = {};
    for (size_t i = 0; i < ROZMIAR_STOSU_JADRA_STRONY; ++i) {
        ramki[i] = ZaalokujRamke();
        if (!ramki[i]) {
            for (size_t j = 0; j < i; ++j) ZwolnijRamke(ramki[j]);
            serial_wypisz("[STACK] BLAD: Brak ramek fizycznych dla stosu jadra!\n");
            return false;
        }
    }

    // Mapujemy 16 stron (64 KiB) jako supervisor RW
    for (size_t i = 0; i < ROZMIAR_STOSU_JADRA_STRONY; ++i) {
        void* va = reinterpret_cast<void*>(stack_base + i * ROZMIAR_STRONY_STOSU);
        if (!VmmMapujNowaStroneJadra(va, ramki[i])) {
            for (size_t j = 0; j < i; ++j) {
                void* old_va = reinterpret_cast<void*>(stack_base + j * ROZMIAR_STRONY_STOSU);
                void* old_pa = VmmOdmapujStroneJadra(old_va);
                if (old_pa) ZwolnijRamke(old_pa);
            }
            for (size_t j = i; j < ROZMIAR_STOSU_JADRA_STRONY; ++j) {
                ZwolnijRamke(ramki[j]);
            }
            serial_wypisz("[STACK] BLAD: Nie udalo sie zmapowac stosu jadra!\n");
            return false;
        }
    }

    // Guard page na slot_va [0x0000..0x0FFF] pozostaje unmapped (P=0)
    // Ustawiamy kanarek na dnie zmapowanego stosu
    *reinterpret_cast<uint64_t*>(stack_base) = KERNEL_STACK_CANARY;

    // Wypelniamy reszte stosu znakiem wodnym 0xCC (poza kanarkiem)
    uint8_t* ptr = reinterpret_cast<uint8_t*>(stack_base + sizeof(uint64_t));
    const size_t bajty_znaku = ROZMIAR_STOSU_JADRA_BAJTY - sizeof(uint64_t);
    for (size_t i = 0; i < bajty_znaku; ++i) {
        ptr[i] = STACK_WATERMARK_BYTE;
    }

    g_metryki[pid].stack_base = stack_base;
    g_metryki[pid].stack_top = stack_top;
    g_metryki[pid].current_rsp = stack_top;
    g_metryki[pid].min_rsp = stack_top;
    g_metryki[pid].max_used = 0;
    g_metryki[pid].remaining_margin = ROZMIAR_STOSU_JADRA_BAJTY;

    if (out_baza) *out_baza = stack_base;
    if (out_szczyt) *out_szczyt = stack_top;
    return true;
}

bool stos_jadra_zwolnij_sprawdzone(int pid) {
    if (pid < 0 || pid >= static_cast<int>(PZB_MAKS_PROCESOW)) return false;

    const uint64_t slot_va = BAZA_STOSOW_JADRA + static_cast<uint64_t>(pid) * ROZMIAR_SLOTU_PROCESU_BAJTY;
    const uint64_t stack_base = slot_va + ROZMIAR_GUARD_PAGE_BAJTY;

    if (g_metryki[pid].stack_base != 0) {
        if (!stos_weryfikuj_kanarka(pid)) {
            serial_wypisz("\n[STACK] Wykryto uszkodzenie kanarka stosu jadra podczas zwalniania!\n");
        }
    }

    /* BOOT-SAFE-R (R-A1) / R2: strona po stronie (WlasnoscRamek::zwolnij_strony_zmapowane). Ramka nieprzyjeta przez
     * PMM NIE jest mapowana ponownie: jej tozsamosc (VA, PA, wynik) trafia do rekordu terminalnego slotu, a strony za
     * nia nie sa dotykane. Slot terminalny: stos_jadra_przydziel odmawia, ponowne wywolanie nic nie robi. Wynik
     * propaguje do schedulera (zakoncz -> BladTerminalny: slot procesu KONCZACY, PID nie wraca do puli). */
    WlasnoscRamek::RekordZasobu& r = g_stosy_zatrzymane[pid];
    if (r.terminalny) return false;
    struct Ops {
        uint64_t odmapuj(uint64_t va) { return reinterpret_cast<uint64_t>(VmmOdmapujStroneJadra(reinterpret_cast<void*>(va))); }
        WynikZwolnieniaRamki zwolnij(uint64_t pa) { return PmmZwolnijRamke(pa); }
    } o;
    WlasnoscRamek::Bilans b{};
    const bool ok = WlasnoscRamek::zwolnij_strony_zmapowane(o, stack_base, ROZMIAR_STOSU_JADRA_STRONY,
                                                            ROZMIAR_STRONY_STOSU, b, r);
    g_metryki[pid] = {};
    if (!ok) {
        serial_hex("[STACK] BLAD: stos jadra niezwolniony - slot terminalny pid=0x", static_cast<uint64_t>(pid));
        serial_hex(" pa=0x", r.wlasnosc.pa);
        serial_hex(" wynik=0x", static_cast<uint64_t>(r.wlasnosc.wynik));
        serial_hex(" anomalia_pa=0x", r.anomalia.pa);
        serial_wypisz("\n");
        return false;
    }
    return true;
}

bool stos_jadra_rekord(int pid, WlasnoscRamek::RekordZasobu* out) {
    if (pid < 0 || pid >= static_cast<int>(PZB_MAKS_PROCESOW) || !out) return false;
    *out = g_stosy_zatrzymane[pid];
    return true;
}

bool stos_jadra_slot_terminalny(int pid) {
    if (pid < 0 || pid >= static_cast<int>(PZB_MAKS_PROCESOW)) return false;
    return g_stosy_zatrzymane[pid].terminalny;
}

void stos_jadra_zwolnij(int pid) { (void)stos_jadra_zwolnij_sprawdzone(pid); }

bool stos_czy_adres_w_guard_page(uint64_t va, int pid, uint64_t* out_base, uint64_t* out_top) {
    if (pid >= 0 && pid < static_cast<int>(PZB_MAKS_PROCESOW)) {
        const uint64_t slot_va = BAZA_STOSOW_JADRA + static_cast<uint64_t>(pid) * ROZMIAR_SLOTU_PROCESU_BAJTY;
        const uint64_t stack_base = slot_va + ROZMIAR_GUARD_PAGE_BAJTY;
        const uint64_t stack_top = stack_base + ROZMIAR_STOSU_JADRA_BAJTY;
        if (va >= slot_va && va < stack_base) {
            if (out_base) *out_base = stack_base;
            if (out_top) *out_top = stack_top;
            return true;
        }
    }
    for (int p = 0; p < static_cast<int>(PZB_MAKS_PROCESOW); ++p) {
        const uint64_t slot_va = BAZA_STOSOW_JADRA + static_cast<uint64_t>(p) * ROZMIAR_SLOTU_PROCESU_BAJTY;
        const uint64_t stack_base = slot_va + ROZMIAR_GUARD_PAGE_BAJTY;
        const uint64_t stack_top = stack_base + ROZMIAR_STOSU_JADRA_BAJTY;
        if (va >= slot_va && va < stack_base) {
            if (out_base) *out_base = stack_base;
            if (out_top) *out_top = stack_top;
            return true;
        }
    }
    return false;
}

bool stos_weryfikuj_kanarka(int pid) {
    if (pid < 0 || pid >= static_cast<int>(PZB_MAKS_PROCESOW)) return true;
    if (g_metryki[pid].stack_base == 0) return true;
    const uint64_t* ptr = reinterpret_cast<const uint64_t*>(g_metryki[pid].stack_base);
    return (*ptr == KERNEL_STACK_CANARY);
}

void stos_probkuj_rsp_kontekst(int pid, uint64_t rsp, const char* kontekst) {
    if (pid < 0 || pid >= static_cast<int>(PZB_MAKS_PROCESOW)) return;
    if (g_metryki[pid].stack_base == 0) return;
    /*
     * Probkujemy wylacznie adresy wewnatrz zmapowanego stosu procesu.
     * Adres IST, stosu startowego albo tresci stosu nie moze zaktualizowac
     * znaku wodnego procesu ani kanarka.
     */
    if (rsp < g_metryki[pid].stack_base ||
        rsp > g_metryki[pid].stack_top) {
        return;
    }
    g_metryki[pid].current_rsp = rsp;
    if (rsp < g_metryki[pid].min_rsp) {
        g_metryki[pid].min_rsp = rsp;
        g_metryki[pid].max_used = g_metryki[pid].stack_top - rsp;
        g_metryki[pid].remaining_margin = (rsp > g_metryki[pid].stack_base) ?
            (rsp - g_metryki[pid].stack_base) : 0;
        if (kontekst) {
            size_t k = 0;
            while (kontekst[k] && k + 1 < sizeof(g_metryki[pid].deepest_context)) {
                g_metryki[pid].deepest_context[k] = kontekst[k];
                ++k;
            }
            g_metryki[pid].deepest_context[k] = '\0';
        }
#if BURSZTYN_STACK_TRACE
        if (g_metryki[pid].max_used > g_metryki[pid].last_reported_max_used) {
            g_metryki[pid].last_reported_max_used = g_metryki[pid].max_used;
            stos_wymus_raport_metryk("NEW_PEAK", pid);
        }
#endif
    }
}

void stos_probkuj_rsp(int pid, uint64_t rsp) {
    stos_probkuj_rsp_kontekst(pid, rsp, "BWS");
}

StosMetryki stos_zmierz_zuzycie(int pid) {
    if (pid < 0 || pid >= static_cast<int>(PZB_MAKS_PROCESOW) || g_metryki[pid].stack_base == 0) {
        return {};
    }
    const uint64_t base = g_metryki[pid].stack_base;
    const uint64_t top = g_metryki[pid].stack_top;

    const uint8_t* ptr = reinterpret_cast<const uint8_t*>(base + sizeof(uint64_t));
    const size_t limit = ROZMIAR_STOSU_JADRA_BAJTY - sizeof(uint64_t);
    uint64_t lowest_written = top;

    for (size_t i = 0; i < limit; ++i) {
        if (ptr[i] != STACK_WATERMARK_BYTE) {
            lowest_written = reinterpret_cast<uint64_t>(&ptr[i]);
            break;
        }
    }

    if (lowest_written < g_metryki[pid].min_rsp) {
        g_metryki[pid].min_rsp = lowest_written;
        if (g_metryki[pid].deepest_context[0] == '\0') {
            const char* def_ctx = "WATERMARK";
            for (size_t c = 0; def_ctx[c] && c + 1 < sizeof(g_metryki[pid].deepest_context); ++c) {
                g_metryki[pid].deepest_context[c] = def_ctx[c];
                g_metryki[pid].deepest_context[c + 1] = '\0';
            }
        }
    }

    if (g_metryki[pid].min_rsp < top) {
        g_metryki[pid].max_used = top - g_metryki[pid].min_rsp;
    } else {
        g_metryki[pid].max_used = 0;
    }

    g_metryki[pid].remaining_margin = (top > base + g_metryki[pid].max_used) ?
        (top - base - g_metryki[pid].max_used) : 0;

    constexpr uint64_t PROG_OSTRZEZENIA = (ROZMIAR_STOSU_JADRA_BAJTY * 3ULL) / 4ULL;
    if (g_metryki[pid].max_used > PROG_OSTRZEZENIA) {
        serial_wypisz("\n[STACK WARNING] Zuzycie stosu jadra dla PID ");
        char buf[16] = {};
        uint_do_dec_str(static_cast<uint64_t>(pid), buf, sizeof(buf));
        serial_wypisz(buf);
        serial_wypisz(" przekroczylo 75%!\n");
    }

    return g_metryki[pid];
}

void stos_wymus_raport_metryk(const char* nazwa_sciezki, int pid) {
    if (!nazwa_sciezki || pid < 0 || pid >= static_cast<int>(PZB_MAKS_PROCESOW)) return;
    StosMetryki m = stos_zmierz_zuzycie(pid);
    if (m.stack_base == 0) return;

    char buf[32] = {};
    char hex[17] = {};

    serial_wypisz("[STACK METRICS] ");
    serial_wypisz(nazwa_sciezki);
    serial_wypisz(": pid=");
    uint_do_dec_str(static_cast<uint64_t>(pid), buf, sizeof(buf));
    serial_wypisz(buf);

    serial_wypisz(" base=0x");
    uint_do_hex_str(m.stack_base, hex);
    serial_wypisz(hex);

    serial_wypisz(" top=0x");
    uint_do_hex_str(m.stack_top, hex);
    serial_wypisz(hex);

    serial_wypisz(" min_rsp=0x");
    uint_do_hex_str(m.min_rsp, hex);
    serial_wypisz(hex);

    serial_wypisz(" used=");
    uint_do_dec_str(m.max_used, buf, sizeof(buf));
    serial_wypisz(buf);
    serial_wypisz(" B margin=");
    uint_do_dec_str(m.remaining_margin, buf, sizeof(buf));
    serial_wypisz(buf);
    serial_wypisz(" B ctx=");
    serial_wypisz(m.deepest_context[0] ? m.deepest_context : "NONE");
    serial_wypisz("\n");
}

void stos_raportuj_sciezke(const char* nazwa_sciezki, int pid) {
#if BURSZTYN_STACK_TRACE
    if (!nazwa_sciezki || pid < 0 || pid >= static_cast<int>(PZB_MAKS_PROCESOW)) return;
    StosMetryki m = stos_zmierz_zuzycie(pid);
    if (m.stack_base == 0) return;

    if (m.max_used > g_metryki[pid].last_reported_max_used) {
        g_metryki[pid].last_reported_max_used = m.max_used;
    }
    stos_wymus_raport_metryk(nazwa_sciezki, pid);
#else
    (void)nazwa_sciezki;
    (void)pid;
#endif
}

StosMetryki stos_pobierz_metryki(int pid) {
    if (pid >= 0 && pid < static_cast<int>(PZB_MAKS_PROCESOW)) {
        return g_metryki[pid];
    }
    return {};
}

const char* stos_nazwa_rodzaju(StosRodzaj rodzaj) {
    switch (rodzaj) {
        case STOS_PROCES_JADRA: return "PROCESSKERNELSTACK";
        case STOS_BOOT: return "BOOTSTACK";
        case STOS_IST_DF: return "IST1DOUBLEFAULT";
        case STOS_IST_NMI: return "IST2NMI";
        case STOS_IST_MC: return "IST3MC";
        case STOS_NIEZNANY:
        default: return "UNKNOWNSTACK";
    }
}

StosRodzaj stos_klasyfikuj_rsp(uint64_t rsp, int* out_pid,
                               uint64_t* out_base, uint64_t* out_top) {
    /*
     * Kolejnosc ma znaczenie tylko dla rozlacznych zakresow; sloty PID,
     * stos startowy i stosy IST nie zachodza na siebie.
     *
     * Dla slotow PID dopasowujemy rowniez dolna guard page
     * [slot_va, stack_base): RSP w guardzie oznacza rzeczywiste
     * przepelnienie w dol (straznik zadzialal przed korupcja).
     * Zwracamy wtedy PROCESSKERNELSTACK z normalna baza/szczytem, aby
     * diagnostyka mogla policzyc glebokosc (stop - rsp) i oflagowac
     *halb rspwguard. Sama baza/szczyt dotycza zmapowanego stosu.
     */
    for (int p = 0; p < static_cast<int>(PZB_MAKS_PROCESOW); ++p) {
        const uint64_t slot =
            BAZA_STOSOW_JADRA +
            static_cast<uint64_t>(p) * ROZMIAR_SLOTU_PROCESU_BAJTY;
        const uint64_t baza = g_metryki[p].stack_base;
        const uint64_t szczyt = g_metryki[p].stack_top;
        if (baza == 0) {
            continue;
        }
        if ((rsp >= baza && rsp <= szczyt) ||
            (rsp >= slot && rsp < baza)) {
            if (out_pid) *out_pid = p;
            if (out_base) *out_base = baza;
            if (out_top) *out_top = szczyt;
            return STOS_PROCES_JADRA;
        }
    }

    {
        const uint64_t baza =
            reinterpret_cast<uint64_t>(stack_bottom);
        const uint64_t szczyt =
            reinterpret_cast<uint64_t>(stack_top);
        if (szczyt > baza && rsp >= baza && rsp <= szczyt) {
            if (out_pid) *out_pid = -1;
            if (out_base) *out_base = baza;
            if (out_top) *out_top = szczyt;
            return STOS_BOOT;
        }
    }

    for (uint32_t i = 1; i <= 3; ++i) {
        const uint64_t baza = tss_ist_podstawa(i);
        const uint64_t szczyt = tss_ist_szczyt(i);
        // 6-S.5a-IST: RSP w stronie straznika chronionego stosu = przepelnienie IST (analogicznie do slotow PID).
        const bool w_strazniku =
            g_stosy_awaryjne.opublikowane &&
            baza == StosyAwaryjne::podstawa(g_stosy_awaryjne.region, i - 1) &&
            StosyAwaryjne::straznik_dla_adresu(g_stosy_awaryjne.region, rsp) == static_cast<int>(i - 1);
        if ((szczyt > baza && rsp >= baza && rsp <= szczyt) || w_strazniku) {
            if (out_pid) *out_pid = -1;
            if (out_base) *out_base = baza;
            if (out_top) *out_top = szczyt;
            return (i == 1) ? STOS_IST_DF :
                   (i == 2) ? STOS_IST_NMI : STOS_IST_MC;
        }
    }

    return STOS_NIEZNANY;
}

#if defined(BURSZTYN_SSP_RING0_OVERFLOW_TEST) && BURSZTYN_SSP_RING0_OVERFLOW_TEST
__attribute__((noinline))
static int wymus_przepelnienie_stosu_ring0(size_t ile_bajtow) {
    volatile uint8_t bufor_stosu[32];
    for (size_t i = 0; i < 32; ++i) {
        bufor_stosu[i] = 0x11;
    }
    volatile uint8_t* ptr = bufor_stosu;
    for (size_t i = 0; i < ile_bajtow; ++i) {
        ptr[i] = 0x55;
    }
    return static_cast<int>(bufor_stosu[0]);
}
#endif

[[noreturn]] void stos_wykonaj_test_przepelnienia(int pid) {
    serial_wypisz("[STACK TEST] Rozpoczynam kontrolowany test przekroczenia guard page...\n");
    if (pid < 0 || pid >= static_cast<int>(PZB_MAKS_PROCESOW) || g_metryki[pid].stack_base == 0) {
        serial_wypisz("[STACK TEST] Brak aktywnego stosu dla wskazanego PID!\n");
        while (true) asm volatile("cli; hlt");
    }

    /*
     * Dane dowodowe zbierane PRZED wywolaniem bledu (po zapisie handler
     * zatrzymuje system i nic wiecej nie wykona):
     *  - docelowy adres wewnatrz odmapowanego guard page,
     *  - oczekiwany zakres guard page slotu PID,
     *  - stan kanarka (musi byc nienaruszony: test nie pelza przez stos),
     *  - charakter testu: BEZPOSREDNI zapis kontrolny pod adres guard page,
     *    a nie rzeczywiste rekurencyjne przepelnienie w dol. Rozroznienie
     *    jest jawne, aby nie nazywac testu pelna reprodukcja overflow.
     */
    const uint64_t slot_va =
        BAZA_STOSOW_JADRA +
        static_cast<uint64_t>(pid) * ROZMIAR_SLOTU_PROCESU_BAJTY;
    const uint64_t guard_lo = slot_va;
    const uint64_t guard_hi = g_metryki[pid].stack_base;
    const uint64_t cel =
        g_metryki[pid].stack_base - 8;

    uint64_t biezacy_rsp = 0;
    asm volatile("mov %%rsp, %0" : "=r"(biezacy_rsp));

    char hex[17] = {};
    char dec[32] = {};

    serial_wypisz("[STACK TEST] pid=");
    uint_do_dec_str(static_cast<uint64_t>(pid), dec, sizeof(dec));
    serial_wypisz(dec);
    serial_wypisz("\n[STACK TEST] cel=0x");
    uint_do_hex_str(cel, hex);
    serial_wypisz(hex);
    serial_wypisz("\n[STACK TEST] guard_oczekiwany=0x");
    uint_do_hex_str(guard_lo, hex);
    serial_wypisz(hex);
    serial_wypisz("..0x");
    uint_do_hex_str(guard_hi, hex);
    serial_wypisz(hex);
    serial_wypisz("\n[STACK TEST] rsp_przed=0x");
    uint_do_hex_str(biezacy_rsp, hex);
    serial_wypisz(hex);

    {
        int wlasciciel = -2;
        uint64_t baza = 0, szczyt = 0;
        const StosRodzaj rodzaj =
            stos_klasyfikuj_rsp(biezacy_rsp, &wlasciciel, &baza, &szczyt);
        serial_wypisz("\n[STACK TEST] stos_aktywny=");
        serial_wypisz(stos_nazwa_rodzaju(rodzaj));
        if (rodzaj == STOS_PROCES_JADRA) {
            serial_wypisz(" pid=");
            uint_do_dec_str(static_cast<uint64_t>(wlasciciel), dec, sizeof(dec));
            serial_wypisz(dec);
        }
        serial_wypisz(" baza=0x");
        uint_do_hex_str(baza, hex);
        serial_wypisz(hex);
        serial_wypisz(" szczyt=0x");
        uint_do_hex_str(szczyt, hex);
        serial_wypisz(hex);
    }

    serial_wypisz("\n[STACK TEST] kanarek_przed=");
    serial_wypisz(stos_weryfikuj_kanarka(pid) ? "OK" : "USZKODZONY");
    serial_wypisz("\n[STACK TEST] present_oczekiwane=0 (strona odmapowana)");
    serial_wypisz("\n[STACK TEST] tryb=dostep_bezposredni (kontrolowany zapis, nie rekurencyjne pelzanie)\n");

#if defined(BURSZTYN_SSP_RING0_OVERFLOW_TEST) && BURSZTYN_SSP_RING0_OVERFLOW_TEST
    serial_wypisz("\n[SSP-RING0-TEST] Uruchamianie kontrolowanego przepelnienia bufora na stosie Ring 0...\n");
    (void)wymus_przepelnienie_stosu_ring0(48);
    serial_wypisz("\n[SSP-RING0-FAIL] BLAD: powrot z uszkodzonej ramki stosu!\n");
    while (true) asm volatile("cli; hlt");
#else
    // Dotykamy adresu wewnatrz unmapped guard page (stack_base - 8).
    // Sprzetowy #PF z CR2 == cel musi nastapic w nastepnej instrukcji.
    volatile uint64_t* guard_ptr = reinterpret_cast<volatile uint64_t*>(cel);
    *guard_ptr = 0xDEADBEEFCAFEULL;

    while (true) asm volatile("cli; hlt");
#endif
}
