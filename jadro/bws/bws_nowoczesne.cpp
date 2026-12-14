#include "tozsamosc_runtime.h"
#include "pzb_domeny.h"
#include "pzb_delegacja.h"
#include "bursztyn_ui/usluga_ui_protokol.h"
#include "uklad_procesu.h"
#include "diagnostyka_systemu.h"
#include "ekran.h"
#include "instalator.h"
/*
 * Addytywne fundamenty BWS 61+: geometria/monitory, natywne SHM, bounded
 * IPC, obserwatory plikow, schowek MIME, kursory i uchwyt TCP/IPv4.
 * Wszystkie wskazniki Ring 3 sa kopiowane przed uzyciem przez podsystemy.
 */

#include "bws_api.h"
#include "siec.h"
#include "bws_nowoczesne.h"
#include "bws_zdarzenia.h"
#include "pzb.h"
#include "scheduler.h"
#include "skladacz_obrazu.h"
#include "grafika.h"
#include "pamiec.h"
#include "heap.h"
#include "psf.h"
#include "tapety.h"
#include "sterowniki/czas/hpet.h"
#include "sterowniki/siec/sockets.h"
#include "aktualizacja.h"
#include "motyw.h"
#include "bws_hda_diag.h"
#include "bws_procesy.h"
#include "procesy_migawka.h"
#include "tarcza.h"
#include "urzadzenia_migawka.h"
#include "rozliczanie_io.h"
#include "blokowy.h"
#include "sterowniki/siec/network_device.h"
#include "sterowniki/virtio/virtio_gpu.h"
#include "graphics_perf.h"
#include "popup_autoryzacja.h"
#include "zasobnik_jadro.h"
#include "powiadomienia_jadra.h"
#include "pamiec_procesu.h"
#include "stos_jadra.h"
#include "okna_podrzedne.h"
#include "zakonczenie_procesu.h"
#include "loader.h"
#include "sterowniki/dzwiek/hda.h"
#include "sterowniki/dzwiek/hda_praca_odroczona.h"
#include "sterowniki/dzwiek/hda_diag.h"
#include "jadro/dzwiek/wyjscie_audio.h"
#include "sterowniki/dzwiek/hda_transport.h"
#include "sterowniki/dzwiek/hda_wewnetrzny.h"

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

extern bool skopiuj_z_przestrzeni_uzytkownika(void*, const void*, size_t);
extern bool skopiuj_do_przestrzeni_uzytkownika(void*, const void*, size_t);
extern bool skopiuj_string_z_uzytkownika(char*, const char*, size_t);
extern bool czy_bezpieczny_zakres_uzytkownika_do_odczytu(const void*, size_t);
extern bool czy_bezpieczny_zakres_uzytkownika_do_zapisu(void*, size_t);
extern "C" bool bws_vmm_sprawdz_zakres_uzytkownika(const void* adres, size_t rozmiar, bool zapis);
extern volatile bool ekran_zajety;
extern void klog_serial(const char*);
#include "bsf/config_kernel.inc"


extern "C" bool bws_gui_ustaw_kursor_ksztalt(int pid, uint32_t typ);
extern "C" bool bws_gui_ustaw_kursor_custom(
    int pid, const GuiCustomCursorInfo* info, const uint32_t* piksele);

static bool czy_sciezka_menedzera_okien(const char* sciezka);   // definicja nizej

namespace {

class GuardEkranu {
public:
    GuardEkranu() {
        while (__atomic_test_and_set(&ekran_zajety, __ATOMIC_ACQUIRE))
            asm volatile("pause" ::: "memory");
    }
    ~GuardEkranu() { __atomic_clear(&ekran_zajety, __ATOMIC_RELEASE); }
    GuardEkranu(const GuardEkranu&) = delete;
    GuardEkranu& operator=(const GuardEkranu&) = delete;
};

constexpr uint64_t STRONA = 4096ULL;
constexpr uint32_t SHM_OBIEKTOW_MAX = 16;
constexpr uint32_t SHM_MAPOWAN_NA_PROCES = 8;
constexpr uint32_t SHM_STRON_MAX = 512;
constexpr uint64_t SHM_ROZMIAR_MAX = SHM_STRON_MAX * STRONA;
constexpr uint64_t SHM_BAZA = RING3_SHM_BASE;
constexpr uint64_t SHM_SLOT_STRIDE = SHM_ROZMIAR_MAX;
constexpr uint64_t SHM_GLOBAL_MAX = 8ULL * 1024ULL * 1024ULL;

constexpr uint32_t IPC_ENDPOINTOW_MAX = 32;
constexpr uint32_t IPC_KOLEJKA_MAX = 16;
constexpr uint32_t WATCH_MAX = 64;
constexpr size_t SCIEZKA_MAX = 512;
constexpr uint64_t CLIPBOARD_GLOBAL_MAX = 2ULL * 1024ULL * 1024ULL;
constexpr uint32_t SOCKET_IO_MAX = 64U * 1024U;

bool ma_prawo(const proces_t& p, uint64_t prawo) {
    return (PzbDelegacja::ogranicz_prawa(p,p.uprawnienia & static_cast<uint64_t>(PRAWA_ZNANE)) & prawo) == prawo;
}

uint64_t utworz_handle(uint32_t indeks, uint32_t generacja) {
    return (static_cast<uint64_t>(generacja) << 32U) |
           static_cast<uint64_t>(indeks + 1U);
}

bool dekoduj_handle(uint64_t handle, uint32_t max,
                    uint32_t* indeks, uint32_t* generacja) {
    const uint32_t low = static_cast<uint32_t>(handle);
    const uint32_t gen = static_cast<uint32_t>(handle >> 32U);
    if (!indeks || !generacja || low == 0 || low > max || gen == 0)
        return false;
    *indeks = low - 1U;
    *generacja = gen;
    return true;
}

void wyzeruj(void* ptr, size_t n) {
    uint8_t* p = static_cast<uint8_t*>(ptr);
    for (size_t i = 0; p && i < n; ++i) p[i] = 0;
}

bool kopiuj_string_user(uint64_t adres, char* out, size_t cap) {
    return adres != 0 && out && cap > 1 &&
           skopiuj_string_z_uzytkownika(
               out, reinterpret_cast<const char*>(adres), cap);
}

size_t dlugosc(const char* s, size_t cap) {
    if (!s) return cap;
    for (size_t i = 0; i < cap; ++i) if (s[i] == '\0') return i;
    return cap;
}

uint64_t timestamp() {
    return hpet_dostepny() ? czas_monotoniczny_ns() : scheduler_pobierz_tick();
}

/* --------------------------------------------------------------------- */
/* Monitor / work area                                                   */
/* --------------------------------------------------------------------- */

int32_t work_x = 0;
int32_t work_y = 0;
int32_t work_w = 0;
int32_t work_h = 0;
uint32_t monitor_scale = 1000;
uint32_t desktop_geometry_generation=0;

uint64_t monitor_info(proces_t& proces, uint64_t indeks, uint64_t out_user,uint64_t size=0) {
    if (!ma_prawo(proces, PRAWO_GUI)) return 0;
    if (out_user == 0) return indeks == 0 ? 1ULL : 0ULL;
    if(size && size!=sizeof(DisplayGeometry))return 0;
    if(size==sizeof(DisplayGeometry)) {
        if(indeks!=0 || !czy_bezpieczny_zakres_uzytkownika_do_zapisu(reinterpret_cast<void*>(out_user),size))return 0;
        GuardEkranu guard;
        auto g=grafika_geometria_ekranu();g.desktop_generation=desktop_geometry_generation;
        return skopiuj_do_przestrzeni_uzytkownika(reinterpret_cast<void*>(out_user),&g,sizeof(g))?1:0;
    }
    if (indeks != 0 || !czy_bezpieczny_zakres_uzytkownika_do_zapisu(
            reinterpret_cast<void*>(out_user), sizeof(GuiMonitorInfo))) return 0;
    GuardEkranu guard;
    const int szer = grafika_pobierz_szerokosc();
    const int wys = grafika_pobierz_wysokosc();
    if (szer <= 0 || wys <= 0) return 0;
    GuiMonitorInfo info{};
    info.wersja = BWS_NOWOCZESNE_ABI_WERSJA;
    info.monitor_id = 0;
    info.szer = szer;
    info.wys = wys;
    info.work_x = work_w > 0 && work_h > 0 ? work_x : 0;
    info.work_y = work_w > 0 && work_h > 0 ? work_y : 0;
    info.work_szer = work_w > 0 && work_h > 0 ? work_w : szer;
    info.work_wys = work_w > 0 && work_h > 0 ? work_h : wys;
    info.scale_x1000 = monitor_scale;
    return skopiuj_do_przestrzeni_uzytkownika(
        reinterpret_cast<void*>(out_user), &info, sizeof(info)) ? 1ULL : 0ULL;
}

uint64_t ustaw_work_area(proces_t& proces, int32_t x, int32_t y,
                         int32_t w, int32_t h,uint32_t generation=0) {
    if (!pzb_ma_prawa(&proces, PRAWO_GUI | PRAWO_SYSTEM_CONFIG) ||
        !pzb_ma_co_najmniej_poziom(&proces, PZB_ZAUFANE) || w <= 0 || h <= 0) return 0;
    GuardEkranu guard;
    const auto current=grafika_geometria_ekranu();
    if(generation) {
        // WM acknowledges its published desktop; stale generations cannot
        // rewrite a newer work area, even when the old rectangle still fits.
        if(generation!=current.generation || x!=current.work_x || y!=current.work_y ||
           w!=current.work_width || h!=current.work_height)return 0;
        desktop_geometry_generation=generation;
        return 1;
    }
    const int sw = grafika_pobierz_szerokosc();
    const int sh = grafika_pobierz_wysokosc();
    const int64_t x1 = static_cast<int64_t>(x) + w;
    const int64_t y1 = static_cast<int64_t>(y) + h;
    if (x < 0 || y < 0 || x1 > sw || y1 > sh) return 0;
    work_x = x; work_y = y; work_w = w; work_h = h;
    grafika_ustaw_pasek_zadan_gotowy(true);
    return 1;
}

/* --------------------------------------------------------------------- */
/* Shared memory                                                         */
/* --------------------------------------------------------------------- */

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
};

struct ShmMapowanie {
    bool aktywne;
    uint64_t handle;
    uint64_t adres;
    uint64_t rozmiar;
    uint32_t obiekt;
};

ShmObiekt shm[SHM_OBIEKTOW_MAX] = {};
ShmMapowanie* shm_mapowania[PZB_MAKS_PROCESOW] = {};
uint32_t shm_generacje[SHM_OBIEKTOW_MAX] = {};
uint64_t shm_zajete = 0;

ShmObiekt* shm_z_handle(uint64_t handle, uint32_t* indeks_out = nullptr) {
    uint32_t i = 0, gen = 0;
    if (!dekoduj_handle(handle, SHM_OBIEKTOW_MAX, &i, &gen)) return nullptr;
    if (!shm[i].aktywny || shm[i].generacja != gen) return nullptr;
    if (indeks_out) *indeks_out = i;
    return &shm[i];
}

bool shm_ma_dostep(const ShmObiekt& o, int pid) {
    return pid > 0 && pid < static_cast<int>(PZB_MAKS_PROCESOW) && o.dostep[pid];
}

void shm_sprobuj_zwolnic(uint32_t i) {
    if (i >= SHM_OBIEKTOW_MAX) return;
    ShmObiekt& o = shm[i];
    if (!o.aktywny || o.mapowania != 0 || o.wiadomosci != 0) return;
    for (uint32_t pid = 1; pid < PZB_MAKS_PROCESOW; ++pid)
        if (o.dostep[pid]) return;
    for (uint32_t p = 0; p < o.stron; ++p)
        if (o.fizyczne[p]) ZwolnijRamke(reinterpret_cast<void*>(o.fizyczne[p]));
    if (o.fizyczne) kfree(o.fizyczne);
    if (shm_zajete >= o.stron * STRONA) shm_zajete -= o.stron * STRONA;
    const uint32_t gen = o.generacja;
    o = {};
    o.generacja = gen;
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
            for (uint32_t j = 0; j < p; ++j)
                ZwolnijRamke(reinterpret_cast<void*>(nowy.fizyczne[j]));
            kfree(nowy.fizyczne);
            return 0;
        }
        const uint64_t pa = reinterpret_cast<uint64_t>(frame);
        void* kva = FizycznyZakresDoWirtualnego(pa, STRONA);
        if (!kva) {
            ZwolnijRamke(frame);
            for (uint32_t j = 0; j < p; ++j)
                ZwolnijRamke(reinterpret_cast<void*>(nowy.fizyczne[j]));
            kfree(nowy.fizyczne);
            return 0;
        }
        wyzeruj(kva, STRONA);
        nowy.fizyczne[p] = pa;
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
        while (mapped != 0) {
            --mapped;
            (void)VmmOdmapujStroneWspoldzielona(reinterpret_cast<void*>(
                adres + static_cast<uint64_t>(mapped) * STRONA));
        }
        return 0;
    }
    mapy[slot] =
        {true, handle, adres, o->rozmiar, obj_index};
    ++o->mapowania;
    return adres;
}

uint64_t shm_unmap(uint64_t adres) {
    if ((adres & (STRONA - 1ULL)) != 0) return 0;
    ShmMapowanie* mapy = shm_mapowania[aktualny_pid];
    if (!mapy) return 0;
    for (uint32_t i = 0; i < SHM_MAPOWAN_NA_PROCES; ++i) {
        ShmMapowanie& m = mapy[i];
        if (!m.aktywne || m.adres != adres) continue;
        ShmObiekt* o = shm_z_handle(m.handle);
        if (!o) return 0;
        uint32_t done = 0;
        for (; done < o->stron; ++done)
            if (!VmmOdmapujStroneWspoldzielona(reinterpret_cast<void*>(
                    adres + static_cast<uint64_t>(done) * STRONA))) break;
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

/* --------------------------------------------------------------------- */
/* IPC                                                                   */
/* --------------------------------------------------------------------- */

struct IpcWiadomosc {
    uint64_t nadawca;
    uint64_t generacja_nadawcy;
    uint64_t domena_nadawcy;
    uint64_t epoka_nadawcy;
    uint64_t zagniezdzona;
    uint64_t shm_handle;
    uint32_t flagi;
    uint32_t rozmiar;
    uint8_t* dane;
};

struct IpcEndpoint {
    bool aktywny;
    uint32_t generacja;
    int owner_pid;
    uint32_t head;
    uint32_t tail;
    uint32_t count;
    IpcWiadomosc* kolejka;
};

constexpr uint64_t SYSTEM_IPC = 0x53595354454D0001ULL;

IpcEndpoint endpoints[IPC_ENDPOINTOW_MAX] = {};
uint32_t endpoint_generacje[IPC_ENDPOINTOW_MAX] = {};

IpcEndpoint* endpoint_z_handle(uint64_t handle, uint32_t* index = nullptr) {
    uint32_t i = 0, gen = 0;
    if (!dekoduj_handle(handle, IPC_ENDPOINTOW_MAX, &i, &gen)) return nullptr;
    if (!endpoints[i].aktywny || endpoints[i].generacja != gen) return nullptr;
    if (index) *index = i;
    return &endpoints[i];
}

void ipc_zwolnij_ref_wiadomosci(const IpcWiadomosc& m) {
    if (m.dane) kfree(m.dane);
    if ((m.flagi & BWS_IPC_ZAWIERA_SHM) == 0) return;
    uint32_t oi = 0;
    ShmObiekt* o = shm_z_handle(m.shm_handle, &oi);
    if (o && o->wiadomosci) {
        --o->wiadomosci;
        shm_sprobuj_zwolnic(oi);
    }
}

uint64_t ipc_create() {
    for (uint32_t i = 0; i < IPC_ENDPOINTOW_MAX; ++i) {
        if (endpoints[i].aktywny) continue;
        IpcWiadomosc* kolejka = static_cast<IpcWiadomosc*>(
            kmalloc(sizeof(IpcWiadomosc) * IPC_KOLEJKA_MAX));
        if (!kolejka) return 0;
        wyzeruj(kolejka, sizeof(IpcWiadomosc) * IPC_KOLEJKA_MAX);
        uint32_t gen = ++endpoint_generacje[i];
        if (gen == 0) gen = ++endpoint_generacje[i];
        // Stale identyfikatory uslug nie moga byc wydane jako uchwyty kolejek.
        uint64_t handle = utworz_handle(i, gen);
        while (handle == BursztynUI::UslugaUi::ENDPOINT || handle == SYSTEM_IPC ||
               handle == INSTALATOR_IPC || handle == EKRAN_IPC || handle == TAPETY_IPC) {
            gen = ++endpoint_generacje[i];
            if (gen == 0) gen = ++endpoint_generacje[i];
            handle = utworz_handle(i, gen);
        }
        endpoints[i] = {};
        endpoints[i].aktywny = true;
        endpoints[i].generacja = gen;
        endpoints[i].owner_pid = aktualny_pid;
        endpoints[i].kolejka = kolejka;
        return handle;
    }
    return 0;
}

// Staly endpoint jadra korzysta z BWS 69; odpowiedz tylko do wlasciciela.
uint64_t ipc_tapety(const proces_t& proces, uint64_t desc_user) {
    if(!PzbDelegacja::wazny(proces)){Tarcza::rejestruj(proces,Tarcza::DELEGACJA);return 0;}
    BwsIpcWyslij desc{};
    TapetyZadanie req{};
    if (!skopiuj_z_przestrzeni_uzytkownika(&desc, reinterpret_cast<const void*>(desc_user), sizeof(desc)) ||
        desc.wersja != BWS_NOWOCZESNE_ABI_WERSJA || desc.zarezerwowane || desc.flagi || desc.shm_handle ||
        (desc.rozmiar != sizeof(req) && desc.rozmiar != sizeof(TapetyObrazZadanie)) || !desc.dane ||
        !skopiuj_z_przestrzeni_uzytkownika(&req, reinterpret_cast<const void*>(desc.dane), sizeof(req))) return 0;
    IpcEndpoint* cel = endpoint_z_handle(req.odpowiedz);
    if (!cel || cel->owner_pid != aktualny_pid || !cel->kolejka || cel->count >= IPC_KOLEJKA_MAX) return 0;
    const uint64_t ograniczenia=PzbDomeny::tabela.ograniczenia(
        {static_cast<uint32_t>(aktualny_pid),scheduler_generacja_procesu(aktualny_pid)});
    const bool zapis=req.operacja==TAPETY_ZASTOSUJ || req.operacja==TAPETY_ZASTOSUJ_OBRAZ;
    if((ograniczenia&PRAWO_PLIKI_CZYTAJ) || (zapis && (ograniczenia&(PRAWO_PLIKI_ZAPISZ|PRAWO_USTAWIENIA_APLIKACJI)))){
        Tarcza::rejestruj(proces,Tarcza::DELEGACJA);return 0;
    }
    auto* odpowiedz = static_cast<TapetyOdpowiedz*>(kmalloc(sizeof(TapetyOdpowiedz)));
    if (!odpowiedz) return 0;
    bool ok;
    if (desc.rozmiar == sizeof(TapetyObrazZadanie)) {
        TapetyObrazZadanie image{};
        if (!skopiuj_z_przestrzeni_uzytkownika(&image,
                reinterpret_cast<const void*>(desc.dane), sizeof(image))) {
            kfree(odpowiedz); return 0;
        }
        GuardEkranu guard;
        ok = tapety_obsluz_obraz(proces, image, odpowiedz);
    } else {
        GuardEkranu guard;
        ok = tapety_obsluz(proces, req, odpowiedz);
    }
    if (!ok) { kfree(odpowiedz); return 0; }
    IpcWiadomosc msg{};
    msg.rozmiar = sizeof(*odpowiedz);
    msg.dane = reinterpret_cast<uint8_t*>(odpowiedz);
    cel->kolejka[cel->head] = msg;
    cel->head = (cel->head + 1U) % IPC_KOLEJKA_MAX;
    ++cel->count;
    bws_zdarzenie zd{};
    zd.typ = BWS_ZDARZENIE_IPC_READY;
    zd.x = static_cast<int32_t>(req.odpowiedz);
    zd.y = static_cast<int32_t>(req.odpowiedz >> 32U);
    zd.timestamp = timestamp();
    (void)scheduler_dodaj_zdarzenie(aktualny_pid, &zd);
    return 1;
}

static uint64_t jawne_ograniczenia(const proces_t& p){
    return p.pid?PzbDomeny::tabela.ograniczenia({uint32_t(p.pid),scheduler_generacja_procesu(int(p.pid))}):0;
}
static bool zapis_uslugi_odrzucony(const proces_t& p){
    if(PzbDelegacja::wazny(p)&&!(jawne_ograniczenia(p)&PRAWO_PLIKI_ZAPISZ))return false;
    Tarcza::rejestruj(p,Tarcza::DELEGACJA);return true;
}
uint64_t ipc_ekran(const proces_t& proces, uint64_t desc_user) {
    if(!PzbDelegacja::wazny(proces)){Tarcza::rejestruj(proces,Tarcza::DELEGACJA);return 0;}
    BwsIpcWyslij desc{};
    EkranZadanie req{};
    if (!skopiuj_z_przestrzeni_uzytkownika(&desc, reinterpret_cast<const void*>(desc_user), sizeof(desc)) ||
        desc.wersja != BWS_NOWOCZESNE_ABI_WERSJA || desc.zarezerwowane || desc.flagi || desc.shm_handle ||
        desc.rozmiar != sizeof(req) || !desc.dane ||
        !skopiuj_z_przestrzeni_uzytkownika(&req, reinterpret_cast<const void*>(desc.dane), sizeof(req))) return 0;
    IpcEndpoint* cel = endpoint_z_handle(req.odpowiedz);
    if (!cel || cel->owner_pid != aktualny_pid || !cel->kolejka || cel->count >= IPC_KOLEJKA_MAX) return 0;
    if(req.operacja==EKRAN_TEST && (jawne_ograniczenia(proces)&(PRAWO_PLIKI_CZYTAJ|PRAWO_PLIKI_ZAPISZ|PRAWO_USTAWIENIA_APLIKACJI))){
        Tarcza::rejestruj(proces,Tarcza::DELEGACJA);return 0;
    }
    if((req.operacja==EKRAN_ZASTOSUJ||req.operacja==EKRAN_ZACHOWAJ)&&zapis_uslugi_odrzucony(proces))return 0;
    auto* odpowiedz = static_cast<EkranOdpowiedz*>(kmalloc(sizeof(EkranOdpowiedz)));
    if (!odpowiedz) return 0;
    bool ok = ekran_obsluz(proces, req, odpowiedz);
    if (!ok) { kfree(odpowiedz); return 0; }
    IpcWiadomosc msg{};
    msg.rozmiar = sizeof(*odpowiedz);
    msg.dane = reinterpret_cast<uint8_t*>(odpowiedz);
    cel->kolejka[cel->head] = msg;
    cel->head = (cel->head + 1U) % IPC_KOLEJKA_MAX;
    ++cel->count;
    bws_zdarzenie zd{};
    zd.typ = BWS_ZDARZENIE_IPC_READY;
    zd.x = static_cast<int32_t>(req.odpowiedz);
    zd.y = static_cast<int32_t>(req.odpowiedz >> 32U);
    zd.timestamp = timestamp();
    (void)scheduler_dodaj_zdarzenie(aktualny_pid, &zd);
    return 1;
}

uint64_t ipc_instalator(const proces_t& proces,uint64_t user){
    if(!PzbDelegacja::wazny(proces)){Tarcza::rejestruj(proces,Tarcza::DELEGACJA);return 0;}
    BwsIpcWyslij d{};InstalatorZadanie r{};
    if(!skopiuj_z_przestrzeni_uzytkownika(&d,(const void*)user,sizeof(d))||d.wersja!=1||d.zarezerwowane||d.flagi||d.shm_handle||
       d.rozmiar!=sizeof(r)||!d.dane||!skopiuj_z_przestrzeni_uzytkownika(&r,(const void*)d.dane,sizeof(r)))return 0;
    auto*e=endpoint_z_handle(r.odpowiedz);
    if(!e||e->owner_pid!=aktualny_pid||!e->kolejka||e->count>=IPC_KOLEJKA_MAX)return 0;
    auto*out=(InstalatorOdpowiedz*)kmalloc(sizeof(InstalatorOdpowiedz));if(!out)return 0;
    if(!instalator_obsluz(proces,r,out)){kfree(out);return 0;}
    IpcWiadomosc m{};m.rozmiar=sizeof(*out);m.dane=(uint8_t*)out;e->kolejka[e->head]=m;
    e->head=(e->head+1)%IPC_KOLEJKA_MAX;++e->count;
    bws_zdarzenie zd{};zd.typ=BWS_ZDARZENIE_IPC_READY;zd.x=uint32_t(r.odpowiedz);zd.y=r.odpowiedz>>32;zd.timestamp=timestamp();
    scheduler_dodaj_zdarzenie(aktualny_pid,&zd);return 1;
}

uint64_t ipc_send(uint64_t endpoint_handle, uint64_t desc_user) {
    IpcEndpoint* e = endpoint_z_handle(endpoint_handle);
    if (!e || !scheduler_pid_uzytkownika(e->owner_pid) || desc_user == 0 ||
        e->count >= IPC_KOLEJKA_MAX) return 0;
    BwsIpcWyslij desc{};
    if (!skopiuj_z_przestrzeni_uzytkownika(
            &desc, reinterpret_cast<const void*>(desc_user), sizeof(desc)) ||
        desc.wersja != BWS_NOWOCZESNE_ABI_WERSJA ||
        desc.rozmiar > BWS_IPC_MAX_DANYCH ||
        (desc.flagi & ~BWS_IPC_ZAWIERA_SHM) != 0 ||
        (desc.rozmiar != 0 && desc.dane == 0)) return 0;

    ShmObiekt* przekazywany = nullptr;
    if ((desc.flagi & BWS_IPC_ZAWIERA_SHM) != 0) {
        przekazywany = shm_z_handle(desc.shm_handle);
        if (!przekazywany || !shm_ma_dostep(*przekazywany, aktualny_pid))
            return 0;
    } else if (desc.shm_handle != 0) return 0;

    IpcWiadomosc msg{};
    msg.nadawca = static_cast<uint64_t>(aktualny_pid);
    msg.generacja_nadawcy = scheduler_generacja_procesu(aktualny_pid);
    const auto* polityka = PzbDomeny::tabela.proces({static_cast<uint32_t>(aktualny_pid),msg.generacja_nadawcy});
    msg.domena_nadawcy = polityka?polityka->domena:0;
    const auto* domena=PzbDomeny::tabela.domena(msg.domena_nadawcy);
    msg.epoka_nadawcy=domena?domena->epoka:0;
    msg.zagniezdzona=PzbDelegacja::aktywny(tablica_procesow[aktualny_pid]);
    msg.shm_handle = desc.shm_handle;
    msg.flagi = desc.flagi;
    msg.rozmiar = desc.rozmiar;
    if (desc.rozmiar != 0) {
        msg.dane = static_cast<uint8_t*>(kmalloc(desc.rozmiar));
        if (!msg.dane || !skopiuj_z_przestrzeni_uzytkownika(
                msg.dane, reinterpret_cast<const void*>(desc.dane),
                desc.rozmiar)) {
            if (msg.dane) kfree(msg.dane);
            return 0;
        }
    }
    e->kolejka[e->head] = msg;
    e->head = (e->head + 1U) % IPC_KOLEJKA_MAX;
    ++e->count;
    if (przekazywany) ++przekazywany->wiadomosci;
    bws_zdarzenie gotowe{};
    gotowe.typ = BWS_ZDARZENIE_IPC_READY;
    gotowe.x = static_cast<int32_t>(endpoint_handle);
    gotowe.y = static_cast<int32_t>(endpoint_handle >> 32U);
    gotowe.timestamp = timestamp();
    (void)scheduler_dodaj_zdarzenie(e->owner_pid, &gotowe);
    return 1;
}

uint64_t ipc_receive(uint64_t endpoint_handle, uint64_t out_user, uint32_t wersja=0) {
    const size_t bytes=wersja==2?sizeof(BwsIpcOdbierzZlecenie):wersja==1?sizeof(BwsIpcOdbierzTozsamosc):sizeof(BwsIpcOdbierz);
    const PzbDomeny::Tozsamosc odbiorca{uint32_t(aktualny_pid),scheduler_generacja_procesu(aktualny_pid)};
    if(wersja==2&&(PzbDelegacja::konteksty.pobierz(odbiorca)||PzbDomeny::tabela.blokada(odbiorca)))return 0;
    IpcEndpoint* e = endpoint_z_handle(endpoint_handle);
    if (!e || e->owner_pid != aktualny_pid || e->count == 0 || out_user == 0 ||
        !czy_bezpieczny_zakres_uzytkownika_do_zapisu(
            reinterpret_cast<void*>(out_user), bytes)) return 0;
    const IpcWiadomosc& msg = e->kolejka[e->tail];
    if(msg.rozmiar>BWS_IPC_MAX_DANYCH || (msg.rozmiar && !msg.dane))return 0;
    BwsIpcOdbierzZlecenie zlecenie{};
    auto& odpowiedz=zlecenie.tozsamosc;
    BwsIpcOdbierz& out=odpowiedz.wiadomosc;
    out.wersja = BWS_NOWOCZESNE_ABI_WERSJA;
    out.flagi = msg.flagi;
    out.nadawca_pid = msg.nadawca;
    out.shm_handle = msg.shm_handle;
    out.rozmiar = msg.rozmiar;
    for (uint32_t i = 0; i < msg.rozmiar; ++i) out.dane[i] = msg.dane[i];
    odpowiedz.generacja_nadawcy=msg.generacja_nadawcy;
    odpowiedz.domena_nadawcy=msg.domena_nadawcy;
    const PzbDomeny::Tozsamosc nadawca{static_cast<uint32_t>(msg.nadawca),msg.generacja_nadawcy};
    const bool zywy=msg.nadawca>0 && msg.nadawca<PZB_MAKS_PROCESOW &&
        __atomic_load_n(&tablica_procesow[msg.nadawca].stan,__ATOMIC_ACQUIRE)!=PROCES_PUSTY &&
        __atomic_load_n(&tablica_procesow[msg.nadawca].stan,__ATOMIC_ACQUIRE)!=PROCES_KONCZACY &&
        scheduler_generacja_procesu(static_cast<int>(msg.nadawca))==msg.generacja_nadawcy;
    odpowiedz.kontekst_aktualny=PzbDomeny::tabela.aktualny_kontekst(nadawca,msg.domena_nadawcy,zywy);
    if(odpowiedz.kontekst_aktualny)odpowiedz.prawa_biezace=PzbDomeny::tabela.efektywne(nadawca);
    if(wersja==2){
        const auto* rp=PzbDomeny::tabela.proces(odbiorca);
        const auto* d=PzbDomeny::tabela.domena(msg.domena_nadawcy);
        zlecenie.epoka_nadania=msg.epoka_nadawcy;zlecenie.epoka_biezaca=d?d->epoka:0;
        zlecenie.domena_odbiorcy=rp?rp->domena:0;
        using namespace PzbDelegacja;
        uint32_t status=DOZWOLONA;
        if(!zywy||!odpowiedz.kontekst_aktualny)status=MARTWY_NADAWCA;
        else if(nadawca.pid==odbiorca.pid&&nadawca.generacja==odbiorca.generacja)status=NIEOBSLUGIWANY;
        else if(!rp||rp->domena!=msg.domena_nadawcy)status=INNA_DOMENA;
        else if(!d||!msg.epoka_nadawcy||d->epoka!=msg.epoka_nadawcy)status=STARA_EPOKA;
        else if(msg.zagniezdzona)status=ZAGNIEZDZONA;
        else if(tablica_procesow[aktualny_pid].poziom_zaufania<PZB_UZYTKOWNIK||
                tablica_procesow[msg.nadawca].poziom_zaufania<PZB_UZYTKOWNIK||
                (PzbDomeny::tabela.ograniczenia(nadawca)&~PzbDomeny::tabela.ograniczenia(odbiorca)))status=NIEOBSLUGIWANY;
        zlecenie.status=status;
        zlecenie.zlecenie=konteksty.otworz(odbiorca,nadawca,msg.domena_nadawcy,msg.epoka_nadawcy,endpoint_handle,scheduler_pobierz_tick(),status);
        if(!zlecenie.zlecenie)return 0;
        if(status!=DOZWOLONA)Tarcza::rejestruj(tablica_procesow[aktualny_pid],Tarcza::DELEGACJA);
    }
    if (!skopiuj_do_przestrzeni_uzytkownika(
            reinterpret_cast<void*>(out_user), &zlecenie, bytes)) {
        if(wersja==2)PzbDelegacja::konteksty.zakoncz(odbiorca,zlecenie.zlecenie);
        return 0;
    }

    if ((msg.flagi & BWS_IPC_ZAWIERA_SHM) != 0) {
        uint32_t oi = 0;
        ShmObiekt* o = shm_z_handle(msg.shm_handle, &oi);
        if (o) {
            o->dostep[aktualny_pid] = true;
            if (o->wiadomosci) --o->wiadomosci;
            shm_sprobuj_zwolnic(oi);
        }
    }
    if (msg.dane) kfree(msg.dane);
    e->kolejka[e->tail] = {};
    e->tail = (e->tail + 1U) % IPC_KOLEJKA_MAX;
    --e->count;
    return 1;
}

uint64_t ipc_finish(uint64_t token,uint64_t wersja,uint64_t rezerwa1,uint64_t rezerwa2){
    if(wersja!=1||rezerwa1||rezerwa2)return 0;
    return PzbDelegacja::konteksty.zakoncz({uint32_t(aktualny_pid),scheduler_generacja_procesu(aktualny_pid)},token)?1:0;
}

uint64_t ipc_close(uint64_t handle) {
    uint32_t index = 0;
    IpcEndpoint* e = endpoint_z_handle(handle, &index);
    if (!e || e->owner_pid != aktualny_pid) return 0;
    while (e->count != 0) {
        ipc_zwolnij_ref_wiadomosci(e->kolejka[e->tail]);
        e->tail = (e->tail + 1U) % IPC_KOLEJKA_MAX;
        --e->count;
    }
    const uint32_t gen = e->generacja;
    IpcWiadomosc* kolejka = e->kolejka;
    *e = {};
    e->generacja = gen;
    kfree(kolejka);
    (void)index;
    return 1;
}

/* --------------------------------------------------------------------- */
/* File watching                                                         */
/* --------------------------------------------------------------------- */

struct Watcher {
    bool aktywny;
    uint32_t generacja;
    int owner_pid;
    uint32_t maska;
    char* sciezka;
};

Watcher watchers[WATCH_MAX] = {};
uint32_t watcher_generacje[WATCH_MAX] = {};

bool sciezka_pasuje(const char* baza, const char* zmiana) {
    if (!baza || !zmiana) return false;
    size_t i = 0;
    while (baza[i] && baza[i] == zmiana[i]) ++i;
    if (baza[i] != '\0') return false;
    return zmiana[i] == '\0' || zmiana[i] == '/' ||
           (i == 1 && baza[0] == '/');
}

uint64_t watch_dispatch(proces_t& proces, uint64_t op, uint64_t arg,
                        uint64_t mask64) {
    if (!ma_prawo(proces, PRAWO_PLIKI_CZYTAJ)) {Tarcza::rejestruj(proces,PzbDelegacja::wazny(proces)?Tarcza::PLIKI:Tarcza::DELEGACJA);return 0;}
    if (op == BWS_FILE_WATCH_DODAJ) {
        const uint32_t mask = static_cast<uint32_t>(mask64);
        if (static_cast<uint64_t>(mask) != mask64 || mask == 0 ||
            (mask & ~BWS_FILE_WATCH_WSZYSTKO) != 0) return 0;
        char path[SCIEZKA_MAX] = {};
        if (!kopiuj_string_user(arg, path, sizeof(path)) || path[0] != '/' ||
            (path[0] == '/' && path[1] == '\0'))
            return 0;
        psf_metadane meta{};
        if (!pobierz_metadane_tworu(path, &meta) ||
            (meta.pzb_dostepny && proces.poziom_zaufania > meta.poziom_pzb))
            return 0;
        for (uint32_t i = 0; i < WATCH_MAX; ++i) {
            if (watchers[i].aktywny) continue;
            uint32_t gen = ++watcher_generacje[i];
            if (gen == 0) gen = ++watcher_generacje[i];
            watchers[i] = {};
            watchers[i].aktywny = true;
            watchers[i].generacja = gen;
            watchers[i].owner_pid = aktualny_pid;
            watchers[i].maska = mask;
            const size_t n = dlugosc(path, sizeof(path));
            watchers[i].sciezka = static_cast<char*>(kmalloc(n + 1U));
            if (!watchers[i].sciezka) {
                watchers[i] = {};
                return 0;
            }
            for (size_t j = 0; j <= n; ++j) watchers[i].sciezka[j] = path[j];
            return utworz_handle(i, gen);
        }
        return 0;
    }
    if (op == BWS_FILE_WATCH_USUN) {
        uint32_t i = 0, gen = 0;
        if (!dekoduj_handle(arg, WATCH_MAX, &i, &gen) ||
            !watchers[i].aktywny || watchers[i].generacja != gen ||
            watchers[i].owner_pid != aktualny_pid) return 0;
        const uint32_t old_gen = watchers[i].generacja;
        char* stara_sciezka = watchers[i].sciezka;
        watchers[i] = {};
        watchers[i].generacja = old_gen;
        kfree(stara_sciezka);
        return 1;
    }
    return 0;
}

/* --------------------------------------------------------------------- */
/* Clipboard MIME                                                        */
/* --------------------------------------------------------------------- */

struct ClipboardFormat {
    bool aktywny;
    char mime[BWS_CLIPBOARD_MIME_MAX];
    uint8_t* dane;
    uint32_t rozmiar;
};

ClipboardFormat clipboard[BWS_CLIPBOARD_FORMATOW_MAX] = {};
uint64_t clipboard_bytes = 0;

bool mime_poprawny(const char* mime) {
    const size_t n = dlugosc(mime, BWS_CLIPBOARD_MIME_MAX);
    if (n < 3 || n >= BWS_CLIPBOARD_MIME_MAX) return false;
    bool slash = false;
    for (size_t i = 0; i < n; ++i) {
        const char c = mime[i];
        if (c == '/') slash = true;
        else if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                   c == '-' || c == '.' || c == '+')) return false;
    }
    return slash;
}

int clipboard_find(const char* mime) {
    for (uint32_t i = 0; i < BWS_CLIPBOARD_FORMATOW_MAX; ++i) {
        if (!clipboard[i].aktywny) continue;
        size_t j = 0;
        while (j < BWS_CLIPBOARD_MIME_MAX &&
               clipboard[i].mime[j] == mime[j] && mime[j]) ++j;
        if (j < BWS_CLIPBOARD_MIME_MAX && clipboard[i].mime[j] == mime[j])
            return static_cast<int>(i);
    }
    return -1;
}

bool clipboard_mime_user(uint64_t ptr, char out[BWS_CLIPBOARD_MIME_MAX]) {
    return kopiuj_string_user(ptr, out, BWS_CLIPBOARD_MIME_MAX) &&
           mime_poprawny(out);
}

uint64_t clipboard_enum(proces_t& p, uint64_t index64, uint64_t out_user,
                        uint64_t cap64) {
    if (!ma_prawo(p, PRAWO_GUI) || !pzb_ma_co_najmniej_poziom(&p, PZB_UZYTKOWNIK) ||
        index64 >= BWS_CLIPBOARD_FORMATOW_MAX ||
        cap64 == 0 || cap64 > BWS_CLIPBOARD_MIME_MAX || out_user == 0) return 0;
    uint32_t seen = 0;
    ClipboardFormat* found = nullptr;
    for (uint32_t i = 0; i < BWS_CLIPBOARD_FORMATOW_MAX; ++i)
        if (clipboard[i].aktywny && seen++ == index64) { found = &clipboard[i]; break; }
    if (!found) return 0;
    const size_t n = dlugosc(found->mime, sizeof(found->mime));
    if (n + 1U > cap64 || !czy_bezpieczny_zakres_uzytkownika_do_zapisu(
            reinterpret_cast<void*>(out_user), static_cast<size_t>(cap64))) return 0;
    return skopiuj_do_przestrzeni_uzytkownika(
        reinterpret_cast<void*>(out_user), found->mime, n + 1U) ? 1ULL : 0ULL;
}

uint64_t clipboard_size(proces_t& p, uint64_t mime_user, uint64_t out_user) {
    if (!ma_prawo(p, PRAWO_GUI) || !pzb_ma_co_najmniej_poziom(&p, PZB_UZYTKOWNIK) ||
        out_user == 0) return 0;
    char mime[BWS_CLIPBOARD_MIME_MAX] = {};
    if (!clipboard_mime_user(mime_user, mime)) return 0;
    const int i = clipboard_find(mime);
    if (i < 0) return 0;
    const uint64_t size = clipboard[i].rozmiar;
    return skopiuj_do_przestrzeni_uzytkownika(
        reinterpret_cast<void*>(out_user), &size, sizeof(size)) ? 1ULL : 0ULL;
}

uint64_t clipboard_read(proces_t& p, uint64_t mime_user, uint64_t out_user,
                        uint64_t cap64, uint64_t bytes_user) {
    if (!ma_prawo(p, PRAWO_GUI) || !pzb_ma_co_najmniej_poziom(&p, PZB_UZYTKOWNIK) ||
        cap64 > BWS_CLIPBOARD_FORMAT_MAX ||
        bytes_user == 0 || !czy_bezpieczny_zakres_uzytkownika_do_zapisu(
            reinterpret_cast<void*>(bytes_user), sizeof(uint64_t))) return 0;
    char mime[BWS_CLIPBOARD_MIME_MAX] = {};
    if (!clipboard_mime_user(mime_user, mime)) return 0;
    const int i = clipboard_find(mime);
    if (i < 0 || cap64 < clipboard[i].rozmiar ||
        (clipboard[i].rozmiar != 0 && out_user == 0)) return 0;
    if (clipboard[i].rozmiar != 0 &&
        !czy_bezpieczny_zakres_uzytkownika_do_zapisu(
            reinterpret_cast<void*>(out_user), clipboard[i].rozmiar)) return 0;
    if (clipboard[i].rozmiar != 0 && !skopiuj_do_przestrzeni_uzytkownika(
            reinterpret_cast<void*>(out_user), clipboard[i].dane,
            clipboard[i].rozmiar)) return 0;
    const uint64_t n = clipboard[i].rozmiar;
    return skopiuj_do_przestrzeni_uzytkownika(
        reinterpret_cast<void*>(bytes_user), &n, sizeof(n)) ? 1ULL : 0ULL;
}

uint64_t clipboard_set(proces_t& p, uint64_t mime_user, uint64_t data_user,
                       uint64_t size64) {
    if (!ma_prawo(p, PRAWO_GUI) || !pzb_ma_co_najmniej_poziom(&p, PZB_UZYTKOWNIK) ||
        size64 > BWS_CLIPBOARD_FORMAT_MAX ||
        (size64 != 0 && data_user == 0)) return 0;
    char mime[BWS_CLIPBOARD_MIME_MAX] = {};
    if (!clipboard_mime_user(mime_user, mime)) return 0;
    int index = clipboard_find(mime);
    if (index < 0) for (uint32_t i = 0; i < BWS_CLIPBOARD_FORMATOW_MAX; ++i)
        if (!clipboard[i].aktywny) { index = static_cast<int>(i); break; }
    if (index < 0) return 0;
    const uint64_t old = clipboard[index].aktywny ? clipboard[index].rozmiar : 0;
    if (clipboard_bytes - old > CLIPBOARD_GLOBAL_MAX - size64) return 0;
    uint8_t* nowe = nullptr;
    if (size64 != 0) {
        nowe = static_cast<uint8_t*>(kmalloc(size64));
        if (!nowe || !skopiuj_z_przestrzeni_uzytkownika(
                nowe, reinterpret_cast<const void*>(data_user), size64)) {
            if (nowe) kfree(nowe);
            return 0;
        }
    }
    ClipboardFormat& f = clipboard[index];
    uint8_t* stare = f.dane;
    f = {};
    f.aktywny = true;
    f.dane = nowe;
    f.rozmiar = static_cast<uint32_t>(size64);
    const size_t n = dlugosc(mime, sizeof(mime));
    for (size_t j = 0; j <= n; ++j) f.mime[j] = mime[j];
    clipboard_bytes = clipboard_bytes - old + size64;
    if (stare) kfree(stare);
    return 1;
}

/* --------------------------------------------------------------------- */
/* Socket TCP/IPv4 (obecny stos ma jedna sesje globalna)                 */
/* --------------------------------------------------------------------- */

struct SocketStan {
    bool aktywny;
    bool polaczony;
    uint32_t generacja;
    int owner_pid;
    uint64_t owner_generacja;
};

SocketStan socket_stan{};
uint32_t socket_generacja = 0;

bool socket_handle_ok(uint64_t handle) {
    uint32_t i = 0, gen = 0;
    if(siec_operacja_trwa()||!dekoduj_handle(handle,1,&i,&gen)||i!=0||!socket_stan.aktywny||socket_stan.generacja!=gen)return false;
    const bool wlasciciel=socket_stan.owner_pid==aktualny_pid &&
        socket_stan.owner_generacja == scheduler_generacja_procesu(aktualny_pid);
    if(!wlasciciel&&aktualny_pid>0&&aktualny_pid<int(MAKS_PROCESOW))Tarcza::rejestruj(tablica_procesow[aktualny_pid],Tarcza::WLASNOSC);
    return wlasciciel;
}

uint64_t socket_create(proces_t& p, uint64_t typ) {
    if (!ma_prawo(p, PRAWO_SIEC) || typ != BWS_SOCKET_TCP_IPV4 ||
        socket_stan.aktywny || siec_operacja_trwa() || tcp_gniazdo_otwarte()) return 0;
    if(socket_generacja==UINT32_MAX)return 0; // uchwyt nie odzyskuje waznosci po zawinieciu
    uint32_t gen = ++socket_generacja;
    socket_stan = {true, false, gen, aktualny_pid, scheduler_generacja_procesu(aktualny_pid)};
    return utworz_handle(0, gen);
}

uint64_t socket_connect(proces_t& p, uint64_t handle, uint64_t ip_user,
                        uint64_t port64) {
    if (!ma_prawo(p, PRAWO_SIEC) || !socket_handle_ok(handle) ||
        socket_stan.polaczony || port64 == 0 || port64 > 65535 || ip_user == 0)
        return 0;
    uint8_t ip[4] = {};
    if (!skopiuj_z_przestrzeni_uzytkownika(
            ip, reinterpret_cast<const void*>(ip_user), sizeof(ip))) return 0;
    if (!tcp_gniazdo_polacz(ip, static_cast<uint16_t>(port64))) return 0;
    socket_stan.polaczony = true;
    return 1;
}

uint64_t socket_io_result(uint64_t out_user, uint32_t status, uint32_t bytes) {
    if (out_user == 0) return 0;
    BwsIoResult out{BWS_NOWOCZESNE_ABI_WERSJA, status, bytes, 0};
    return skopiuj_do_przestrzeni_uzytkownika(
        reinterpret_cast<void*>(out_user), &out, sizeof(out)) ? 1ULL : 0ULL;
}

uint64_t socket_send(proces_t& p, uint64_t handle, uint64_t data_user,
                     uint64_t len64, uint64_t result_user) {
    if (!ma_prawo(p, PRAWO_SIEC) || !socket_handle_ok(handle) ||
        !socket_stan.polaczony || len64 > SOCKET_IO_MAX ||
        (len64 != 0 && data_user == 0) || result_user == 0 ||
        !czy_bezpieczny_zakres_uzytkownika_do_zapisu(
            reinterpret_cast<void*>(result_user), sizeof(BwsIoResult))) return 0;
    if (len64 == 0) return socket_io_result(result_user, BWS_IO_OK, 0);
    uint8_t* buf = static_cast<uint8_t*>(kmalloc(len64));
    if (!buf) return 0;
    if (!skopiuj_z_przestrzeni_uzytkownika(
            buf, reinterpret_cast<const void*>(data_user), len64)) {
        kfree(buf); return 0;
    }
    const int sent = tcp_gniazdo_wyslij(buf, static_cast<uint32_t>(len64));
    kfree(buf);
    return sent < 0 ? socket_io_result(result_user, BWS_IO_BLAD, 0) :
        socket_io_result(result_user, BWS_IO_OK, static_cast<uint32_t>(sent));
}

uint64_t socket_recv(proces_t& p, uint64_t handle, uint64_t data_user,
                     uint64_t cap64, uint64_t result_user) {
    if (!ma_prawo(p, PRAWO_SIEC) || !socket_handle_ok(handle) ||
        !socket_stan.polaczony || cap64 == 0 || cap64 > SOCKET_IO_MAX ||
        data_user == 0 || result_user == 0 ||
        !czy_bezpieczny_zakres_uzytkownika_do_zapisu(
            reinterpret_cast<void*>(result_user), sizeof(BwsIoResult)) ||
        !czy_bezpieczny_zakres_uzytkownika_do_zapisu(
            reinterpret_cast<void*>(data_user), static_cast<size_t>(cap64)))
        return 0;
    uint8_t* buf = static_cast<uint8_t*>(kmalloc(cap64));
    if (!buf) return 0;
    const int got = tcp_gniazdo_odbierz(buf, static_cast<uint32_t>(cap64));
    if (got > 0 && !skopiuj_do_przestrzeni_uzytkownika(
            reinterpret_cast<void*>(data_user), buf, static_cast<size_t>(got))) {
        kfree(buf); return 0;
    }
    kfree(buf);
    if (got > 0) return socket_io_result(
        result_user, BWS_IO_OK, static_cast<uint32_t>(got));
    if (got == 0) return socket_io_result(result_user, BWS_IO_EOF, 0);
    if (got == SOCKETS_TCP_BRAK_DANYCH)
        return socket_io_result(result_user, BWS_IO_WOULD_BLOCK, 0);
    return socket_io_result(result_user, BWS_IO_BLAD, 0);
}

uint64_t socket_close(proces_t& p, uint64_t handle) {
    (void)p;
    if (!socket_handle_ok(handle)) return 0;
    if (socket_stan.polaczony) tcp_gniazdo_zamknij();
    socket_stan = {};
    return 1;
}

} // namespace

/* =========================================================================
 * 22. ZARZADZANIE PROCESAMI (BWS 96/97)
 * ========================================================================= */

namespace {

/* Uprawnienie do wgladu w liste procesow i do ich konczenia. */
bool ma_prawo_zarzadzania_procesami(const proces_t& p) {
    return p.poziom_zaufania <= PZB_USLUGI &&
           ma_prawo(p, PRAWO_SYSTEM_CONFIG);
}

/*
 * Wyodrebniona nazwa pliku ze sciezki procesu.
 * Zwraca "?" gdy proces nie ma sciezki (np. slot pusty lub PID 0).
 */
void nazwa_z_sciezki(const char* sciezka, char* out, size_t pojemnosc) {
    if (!out || pojemnosc == 0) return;
    out[0] = '\0';
    if (!sciezka || sciezka[0] == '\0') {
        if (pojemnosc > 2) { out[0] = '?'; out[1] = '\0'; }
        return;
    }

    size_t dlugosc = 0;
    while (sciezka[dlugosc] != '\0' && dlugosc < 512) ++dlugosc;

    size_t start = dlugosc;
    while (start > 0 && sciezka[start - 1] != '/') --start;

    size_t out_len = 0;
    while (start < dlugosc && out_len + 1 < pojemnosc) {
        out[out_len++] = sciezka[start++];
    }
    out[out_len] = '\0';
}

uint64_t procesy_lista(proces_t& p, uint64_t out_user, uint64_t max64) {
    if (!ma_prawo_zarzadzania_procesami(p)) return 0;
    if (out_user == 0 || max64 == 0) return 0;

    if (max64 > BWS_PROCESY_MAKS) max64 = BWS_PROCESY_MAKS;

    const uint64_t bajtow = max64 * sizeof(BwsProcesInfo);

    if (!czy_bezpieczny_zakres_uzytkownika_do_zapisu(
            reinterpret_cast<void*>(out_user), static_cast<size_t>(bajtow))) {
        return 0;
    }

    /* Ograniczony bufor BSS: brak duzej ramki stosu w syscallu. */
    static BwsProcesInfo wpisy[BWS_PROCESY_MAKS];
    uint64_t liczba = 0;

    for (int pid = 0;
         pid < static_cast<int>(PZB_MAKS_PROCESOW) &&
         liczba < max64;
         ++pid) {
        const proces_t& q = tablica_procesow[pid];

        /*
         * Pomijamy wylacznie calkowicie puste sloty. Proces konczacy sie
         * jest nadal raportowany - to diagnostycznie uzyteczne, a stan
         * mowi wprost, ze jest w trakcie sprzatania.
         */
        if (q.stan == PROCES_PUSTY && pid != 0) continue;

        BwsProcesInfo& w = wpisy[liczba];
        w = {};
        w.wersja = BWS_PROCESOW_ABI;
        w.pid = static_cast<uint32_t>(pid);
        w.stan = static_cast<uint32_t>(q.stan);
        w.poziom_pzb = q.poziom_zaufania;
        w.uprawnienia = PzbDelegacja::ogranicz_prawa(q,q.uprawnienia);

        const uint64_t heap_base = uklady_procesow[pid].wersja == 2
            ? uklady_procesow[pid].sterta_baza : RING3_HEAP_BASE;
        const uint64_t sterta = q.granica_sterty > heap_base
            ? q.granica_sterty - heap_base : 0;
        w.sterta_bajtow = sterta;
        w.pamiec_bajtow = sterta;

        nazwa_z_sciezki(q.sciezka_pliku, w.nazwa, sizeof(w.nazwa));
        if (pid == 0 && w.nazwa[0] == '?') {
            const char* jadro = "jadro";
            size_t i = 0;
            while (jadro[i] != '\0' && i + 1 < sizeof(w.nazwa)) {
                w.nazwa[i] = jadro[i];
                ++i;
            }
            w.nazwa[i] = '\0';
        }

        ++liczba;
    }

    if (liczba == 0) return 0;

    if (!skopiuj_do_przestrzeni_uzytkownika(
            reinterpret_cast<void*>(out_user),
            wpisy,
            static_cast<size_t>(liczba * sizeof(BwsProcesInfo)))) {
        return 0;
    }

    return liczba;
}

uint64_t proces_zabij(proces_t& p, uint64_t pid64) {
    if (!ma_prawo_zarzadzania_procesami(p)) return 0;
    if (pid64 == 0 || pid64 >= PZB_MAKS_PROCESOW) return 0;

    const int pid = static_cast<int>(pid64);

    /* Nie mozna ubic samego siebie tym syscallem - od tego jest BWS 32. */
    if (pid == aktualny_pid) return 0;

    proces_t& cel = tablica_procesow[pid];
    if (__atomic_load_n(&cel.stan, __ATOMIC_ACQUIRE) == PROCES_PUSTY) return 0;

    /*
     * Cel nie moze byc bardziej zaufany od wywolujacego, soba ani menedzerem okien (zakonczenie pulpitu zostawiloby
     * system bez GUI). Regula: zakonczenie_procesu.h (testy hosta).
     */
    if (!ZakonczenieProcesu::czy_wolno_zabic(static_cast<int>(p.pid), static_cast<int>(p.poziom_zaufania), pid,
                                             static_cast<int>(cel.poziom_zaufania),
                                             czy_sciezka_menedzera_okien(cel.sciezka_pliku))) return 0;

    /*
     * Zakonczenie realizuje scheduler (scheduler_zazadaj_zakonczenia): zapisuje zasoby do odroczonego zwolnienia,
     * odbiera prawa i ustawia KONCZACY; PML4, strony Ring 3, stos jadra, warstwe okna i zasoby BWS zwalnia pozniej
     * posprzataj_zakonczone_procesy() w kontekscie timera - nigdy w tym syscallu. Powtorne zadanie jest idempotentne.
     */
    return scheduler_zazadaj_zakonczenia(pid) != 0 ? BWS_ZABIJ_OK : BWS_ZABIJ_NIE_WOLNO;
}

/* =========================================================================
 * MENEDZER ZADAN (BWS 103/104) - procesy_migawka.h, docs/menedzer-zadan.md
 * ========================================================================= */
}  // namespace
extern "C" bool VmmPoliczPamiecProcesu(void* pml4, PamiecProcesu::Wynik* wynik);
extern "C" uint64_t pmm_diagnostic_ram_bytes();
namespace {

bool wolno_zarzadzac_procesami_v2(const proces_t& p) {
    return ProcesyMigawka::wywolujacy_uprawniony(p.uprawnienia & static_cast<uint64_t>(PRAWA_ZNANE),
                                                PRAWO_ZARZADZANIE_PROCESAMI, p.poziom_zaufania, PZB_ZAUFANE);
}

/* Obie lokalizacje Menedzera Okien (te same, co dla BWS 40/56). */
bool sciezka_menedzera_okien_v2(const char* sciezka, size_t pojemnosc) {
    for (const char* wzor : PopupAutoryzacja::SCIEZKI_MENEDZERA_OKIEN)
        if (PopupAutoryzacja::rowna_sciezka(sciezka, pojemnosc, wzor)) return true;
    return false;
}

class BezPrzerwan {
public:
    BezPrzerwan() { asm volatile("pushfq\n\tpopq %0\n\tcli" : "=r"(flagi_) : : "memory", "cc"); }
    ~BezPrzerwan() { if (flagi_ & (1ULL << 9)) asm volatile("sti" ::: "memory"); }
    BezPrzerwan(const BezPrzerwan&) = delete;
    BezPrzerwan& operator=(const BezPrzerwan&) = delete;
private:
    uint64_t flagi_{};
};

/*
 * Pamiec procesu z tablic stron, o ile slot nadal opisuje TEN SAM proces
 * (stan, generacja i przestrzen jak w migawce). Sprzatanie procesow dziala
 * tylko w kontekscie timera, wiec pod BezPrzerwan przestrzen nie moze zniknac;
 * VmmPoliczPamiecProcesu dodatkowo wymaga przestrzeni z rejestru zywych klonow.
 */
bool zmierz_pamiec(int pid, const SchedulerSlotMigawki& slot, PamiecProcesu::Wynik* w) {
    if (pid <= 0 || pid >= static_cast<int>(PZB_MAKS_PROCESOW) || !slot.przestrzen) return false;
    BezPrzerwan bez_przerwan;
    const proces_t& q = tablica_procesow[pid];
    if (__atomic_load_n(&q.stan, __ATOMIC_ACQUIRE) == PROCES_PUSTY ||
        scheduler_generacja_procesu(pid) != slot.generacja || q.przestrzen_adresowa != slot.przestrzen)
        return false;
    return VmmPoliczPamiecProcesu(q.przestrzen_adresowa, w);
}

uint64_t procesy_migawka(proces_t& p, uint64_t bufor, uint64_t rozmiar, uint64_t wersja,uint64_t opcje=0) {
    if(opcje&~BWS_PROCESY_BEZ_POMIARU_PAMIECI)return BWS_MIGAWKA_ZLY_BUFOR;
    if (!wolno_zarzadzac_procesami_v2(p) && !Tarcza::uprawniony(p.uprawnienia, p.poziom_zaufania))
        return BWS_MIGAWKA_BRAK_UPRAWNIEN;
    if (wersja != BWS_PROCESY_V2_ABI) return BWS_MIGAWKA_ZLA_WERSJA;
    uint32_t pojemnosc = 0;
    if (bufor == 0 || !ProcesyMigawka::pojemnosc_bufora(rozmiar, &pojemnosc)) return BWS_MIGAWKA_ZLY_BUFOR;
    if (!czy_bezpieczny_zakres_uzytkownika_do_zapisu(reinterpret_cast<void*>(bufor),
            static_cast<size_t>(ProcesyMigawka::bajtow_odpowiedzi(pojemnosc)))) return BWS_MIGAWKA_ZLY_BUFOR;

    /* Ograniczone bufory BSS (syscall nie jest wywlaszczany w Ring 0): brak duzej ramki stosu. */
    static SchedulerMigawka m;
    static struct { BwsProcesyNaglowek n; BwsProcesInfoV2 w[BWS_PROCESY_V2_MAKS]; } odp;
    static_assert(sizeof(odp) == sizeof(BwsProcesyNaglowek) + BWS_PROCESY_V2_MAKS * sizeof(BwsProcesInfoV2),
                  "BWS 103: uklad odpowiedzi bez dopelnienia");
    scheduler_migawka_procesow(&m);                        // krotka sekcja bez przerwan, bez kopii do Ring 3
    odp = {};
    BwsProcesyNaglowek& n = odp.n;
    n.wersja = BWS_PROCESY_V2_ABI;
    n.rozmiar_naglowka = sizeof(BwsProcesyNaglowek);
    n.rozmiar_wpisu = sizeof(BwsProcesInfoV2);
    n.czas_ns = m.teraz_ns;
    n.czas_rozliczony_ns = m.rozliczony_ns;
    n.czas_bezczynnosci_ns = m.bezczynnosc_ns;
    n.okres_ticku_ns = m.okres_ticku_ns;
    if (m.zrodlo == 1U) n.flagi |= BWS_MIGAWKA_CPU_HPET;
    else if (m.zrodlo == 2U) n.flagi |= BWS_MIGAWKA_CPU_TICKI;
    const uint64_t dostepne = pmm_pobierz_dostepne_ramki(), wolne = pmm_pobierz_wolne_ramki();
    if (dostepne) {
        n.flagi |= BWS_MIGAWKA_RAM;
        n.ram_zarzadzana_bajtow = dostepne * ROZMIAR_RAMKI;
        n.ram_wolna_bajtow = (wolne < dostepne ? wolne : dostepne) * ROZMIAR_RAMKI;
    }
    n.ram_firmware_bajtow = pmm_diagnostic_ram_bytes();
    const int wywolujacy = static_cast<int>(p.pid);
    n.pid_wywolujacego = static_cast<uint32_t>(wywolujacy);
    n.generacja_wywolujacego = scheduler_generacja_procesu(wywolujacy);

    for (int pid = 0; pid < static_cast<int>(PZB_MAKS_PROCESOW); ++pid) {
        const SchedulerSlotMigawki& s = m.sloty[pid];
        if (pid != 0 && s.stan == PROCES_PUSTY) continue;
        ++n.liczba_procesow;
        if (n.liczba_wpisow >= pojemnosc) { n.flagi |= BWS_MIGAWKA_OBCIETA; continue; }
        BwsProcesInfoV2& w = odp.w[n.liczba_wpisow++];
        w.pid = static_cast<uint32_t>(pid);
        w.stan = static_cast<uint32_t>(s.stan);
        w.generacja = s.generacja;
        w.poziom_pzb = s.poziom;
        w.uprawnienia = PzbDelegacja::ogranicz_prawa(tablica_procesow[pid],s.uprawnienia);
        w.czas_cpu_ns = s.cpu_ns;
        w.czas_startu_ns = s.czas_startu_ns;
        for (size_t i = 0; i + 1 < sizeof(w.sciezka) && s.sciezka[i]; ++i) w.sciezka[i] = s.sciezka[i];
        const bool wm = sciezka_menedzera_okien_v2(s.sciezka, sizeof(s.sciezka));
        if (pid == wywolujacy) w.flagi |= BWS_PROC_WYWOLUJACY;
        if (pid == 0) w.flagi |= BWS_PROC_JADRO;
        if (wm) w.flagi |= BWS_PROC_MENEDZER_OKIEN;
        const ProcesyMigawka::Cel cel{pid, s.stan, s.poziom, wm};
        w.ochrona = ProcesyMigawka::ochrona(wywolujacy, p.poziom_zaufania, cel, PZB_ZAUFANE);
        if (wolno_zarzadzac_procesami_v2(p) && w.ochrona == BWS_OCHRONA_BRAK) w.flagi |= BWS_PROC_MOZNA_ZAKONCZYC;
        if (pid == 0) continue;                            // pamiec jadra nie jest przypisywana PID 0
        PamiecProcesu::Wynik pam{};
        if (!(opcje&BWS_PROCESY_BEZ_POMIARU_PAMIECI) && s.stan != PROCES_ZABLOKOWANY && zmierz_pamiec(pid, s, &pam)) {
            w.flagi |= BWS_PROC_PAMIEC_ZMIERZONA;
            if (pam.duze_strony || pam.pominiete_tablice) w.flagi |= BWS_PROC_PAMIEC_NIEPELNA;
            w.pamiec_prywatna_bajtow = pam.prywatna_bajtow;
            w.pamiec_tablic_stron_bajtow = pam.tablice_bajtow;
            w.pamiec_wspoldzielona_bajtow = pam.wspoldzielona_bajtow;
            w.stos_jadra_bajtow = ROZMIAR_STOSU_JADRA;
        }
        hda_wykonaj_zaplanowana_prace_odroczona();
        w.bufor_okna_bajtow = skladacz_obrazu_bajty_warstwy(pid);
        const uint64_t heap_base = uklady_procesow[pid].wersja == 2 ? uklady_procesow[pid].sterta_baza : RING3_HEAP_BASE;
        w.sterta_wirtualna_bajtow = s.granica_sterty > heap_base ? s.granica_sterty - heap_base : 0;
    }

    if (!skopiuj_do_przestrzeni_uzytkownika(reinterpret_cast<void*>(bufor), &odp,
            static_cast<size_t>(ProcesyMigawka::bajtow_odpowiedzi(n.liczba_wpisow)))) return BWS_MIGAWKA_ZLY_BUFOR;
    return BWS_MIGAWKA_OK;
}

/*
 * BWS 105: telemetria urzadzen (dyski, karty sieciowe, grafika) - urzadzenia_telemetria.h,
 * docs/menedzer-zadan-monitorowanie.md. Tylko odczyt licznikow juz utrzymywanych przez jadro; zadnego I/O,
 * zadnych sond sprzetu poza odczytem stanu lacza, ktory sterownik i tak udostepnia. Sekcja bez przerwan
 * obejmuje wylacznie kopiowanie licznikow do bufora BSS (kopia do Ring 3 po niej).
 */
uint64_t urzadzenia_telemetria(proces_t& p, uint64_t bufor, uint64_t rozmiar, uint64_t wersja,uint64_t opcje=0) {
    if(opcje&~BWS_PROCESY_BEZ_POMIARU_PAMIECI)return BWS_MIGAWKA_ZLY_BUFOR;
    if (!wolno_zarzadzac_procesami_v2(p)) return BWS_TELEMETRIA_BRAK_UPRAWNIEN;
    if (wersja != BWS_URZADZENIA_V1_ABI) return BWS_TELEMETRIA_ZLA_WERSJA;
    if (!UrzadzeniaTelemetria::bufor_poprawny(bufor, rozmiar, sizeof(BwsUrzadzeniaOdpowiedz)) ||
        !czy_bezpieczny_zakres_uzytkownika_do_zapisu(reinterpret_cast<void*>(bufor), sizeof(BwsUrzadzeniaOdpowiedz)))
        return BWS_TELEMETRIA_ZLY_BUFOR;
    static BwsUrzadzeniaOdpowiedz odp;
    odp = {};
    BwsUrzadzeniaNaglowek& n = odp.naglowek;
    n.wersja = BWS_URZADZENIA_V1_ABI;
    n.rozmiar_naglowka = sizeof(BwsUrzadzeniaNaglowek);
    n.rozmiar_dysku = sizeof(BwsDyskInfoV1);
    n.rozmiar_sieci = sizeof(BwsSiecInfoV1);
    n.rozmiar_grafiki = sizeof(BwsGrafikaInfoV1);
    n.psf_dysk = BWS_URZ_BRAK;
    const bool zegar = hpet_dostepny();
    const Storage::Device* psf = psf_urzadzenie_trwale();
    n.flagi |= psf ? BWS_URZ_PSF_NA_DYSKU : BWS_URZ_PSF_W_RAM;
    UrzadzeniaMigawka::ZrodloGrafiki g{};
    {
        BezPrzerwan bez_przerwan;
        if (zegar) { n.flagi |= BWS_URZ_ZEGAR; n.czas_ns = czas_monotoniczny_ns(); }
        const uint32_t dyski = blokowy_liczba_dyskow();
        n.wszystkich_dyskow = dyski;
        for (uint32_t i = 0; i < dyski; ++i) {
            const Storage::Device* f = blokowy_dysk(i);
            if (!f) continue;
            if (f == psf) n.psf_dysk = i;
            if (n.liczba_dyskow >= BWS_URZ_MAKS_DYSKOW) { n.flagi |= BWS_URZ_DYSKI_OBCIETE; continue; }
            UrzadzeniaMigawka::dysk(odp.dyski[n.liczba_dyskow++], i, *f, blokowy_dysk_sprzetowy(i), f == psf);
        }
        const uint32_t sieci = net_get_device_count();
        n.wszystkich_sieci = sieci;
        const NetworkDevice* glowna = net_get_primary_device();
        for (uint32_t i = 0; i < sieci; ++i) {
            const NetworkDevice* d = net_get_device_by_index(i);
            if (!d) continue;
            if (n.liczba_sieci >= BWS_URZ_MAKS_SIECI) { n.flagi |= BWS_URZ_SIECI_OBCIETE; continue; }
            UrzadzeniaMigawka::siec(odp.sieci[n.liczba_sieci++], *d, d == glowna, d->get_link_state());
        }
        const auto& c = GraphicsPerf::graphics_perf.counters;
        auto lc = [&](GraphicsPerf::Counter k) { return __atomic_load_n(&c[k], __ATOMIC_RELAXED); };
        const TrybEkranu tryb = grafika_tryb_ekranu();
        g.backend = grafika_mozliwosci_ekranu().backend;
        g.szerokosc = tryb.szerokosc; g.wysokosc = tryb.wysokosc; g.bpp = tryb.bpp; g.pitch = tryb.pitch;
        g.kursor_sprzetowy = grafika_czy_kursor_sprzetowy();
        g.zegar = zegar;
        g.klatki = lc(GraphicsPerf::Frames); g.pelne_klatki = lc(GraphicsPerf::FullFrames);
        g.czas_skladania_ns = lc(GraphicsPerf::ComposeNs); g.czas_prezentacji_ns = lc(GraphicsPerf::PresentNs);
        g.piksele = lc(GraphicsPerf::Pixels);
        g.kopie_bajty = lc(GraphicsPerf::CopyBytes); g.czas_kopii_ns = lc(GraphicsPerf::CopyNs);
        g.polecenia_gpu = lc(GraphicsPerf::GpuCommands); g.czas_oczekiwania_gpu_ns = lc(GraphicsPerf::GpuWaitNs);
        g.transfery = lc(GraphicsPerf::Transfers); g.piksele_transferu = lc(GraphicsPerf::TransferPixels);
        g.flush = lc(GraphicsPerf::Flushes); g.piksele_flush = lc(GraphicsPerf::FlushPixels);
        g.kursor = lc(GraphicsPerf::CursorPresents);
        g.warstwy_bajtow = skladacz_obrazu_bajty_warstw_razem();
        g.bufory_bajtow = GraphicsPerf::graphics_resources.live_bytes;
        if (const VirtioGpuDriver* drv = virtio_gpu_get_driver(0); drv && drv->initialized) {
            g.virtio = true;
            g.blad_trwaly = drv->permanent_failure_reason != nullptr;
            g.format_virtio = drv->fb_format;
            g.bledy_gpu = drv->error_count;
            g.spoznione_gpu = drv->recovery.late_completions;
            if (drv->dev) { g.pci_vendor = drv->dev->pci_vendor_id; g.pci_device = drv->dev->pci_device_id; }
        }
    }
    UrzadzeniaMigawka::grafika(odp.grafika[0], g);
    n.liczba_grafiki = 1;
    if (!skopiuj_do_przestrzeni_uzytkownika(reinterpret_cast<void*>(bufor), &odp, sizeof(odp)))
        return BWS_TELEMETRIA_ZLY_BUFOR;
    return BWS_TELEMETRIA_OK;
}

/*
 * BWS 106: skumulowane liczniki I/O kazdej zywej generacji procesu (rozliczanie_io.h). Migawka tabeli i generacji
 * slotow w jednej sekcji bez przerwan, wiec wpis zawsze opisuje generacje, ktora w tej chwili zajmuje slot.
 */
uint64_t procesy_io(proces_t& p, uint64_t bufor, uint64_t rozmiar, uint64_t wersja,uint64_t opcje=0) {
    if(opcje&~BWS_PROCESY_BEZ_POMIARU_PAMIECI)return BWS_MIGAWKA_ZLY_BUFOR;
    if (!wolno_zarzadzac_procesami_v2(p)) return BWS_TELEMETRIA_BRAK_UPRAWNIEN;
    if (wersja != BWS_PROCESY_IO_V1_ABI) return BWS_TELEMETRIA_ZLA_WERSJA;
    if (!UrzadzeniaTelemetria::bufor_poprawny(bufor, rozmiar, sizeof(BwsProcesyIoOdpowiedz)) ||
        !czy_bezpieczny_zakres_uzytkownika_do_zapisu(reinterpret_cast<void*>(bufor), sizeof(BwsProcesyIoOdpowiedz)))
        return BWS_TELEMETRIA_ZLY_BUFOR;
    static_assert(BWS_IO_MAKS_PROCESOW == PZB_MAKS_PROCESOW, "BWS 106: wpis na kazdy slot procesu");
    static BwsProcesyIoOdpowiedz odp;
    {
        BezPrzerwan bez_przerwan;
        uint64_t generacje[BWS_IO_MAKS_PROCESOW] = {};
        for (int pid = 1; pid < static_cast<int>(PZB_MAKS_PROCESOW); ++pid)
            if (__atomic_load_n(&tablica_procesow[pid].stan, __ATOMIC_ACQUIRE) != PROCES_PUSTY)
                generacje[pid] = scheduler_generacja_procesu(pid);
        const bool zegar = hpet_dostepny();
        RozliczanieIo::migawka(RozliczanieIo::g_tabela, generacje, zegar ? czas_monotoniczny_ns() : 0, zegar, odp);
    }
    if (!skopiuj_do_przestrzeni_uzytkownika(reinterpret_cast<void*>(bufor), &odp, sizeof(odp)))
        return BWS_TELEMETRIA_ZLY_BUFOR;
    return BWS_TELEMETRIA_OK;
}

void log_zakonczenia_v2(int wywolujacy, uint64_t pid, uint64_t generacja, uint64_t wynik) {
    char buf[128]; size_t k = 0;
    auto txt = [&](const char* t) { while (*t && k + 1 < sizeof(buf)) buf[k++] = *t++; };
    auto num = [&](uint64_t v) { char t[24]; int j = 0; do { t[j++] = char('0' + v % 10); v /= 10; } while (v);
        while (j && k + 1 < sizeof(buf)) buf[k++] = t[--j]; };
    txt("[MENEDZER-ZADAN] BWS104 wywolujacy="); num(static_cast<uint64_t>(wywolujacy)); txt(" pid="); num(pid);
    txt(" generacja="); num(generacja); txt(" wynik="); num(wynik);
    buf[k] = 0; klog_serial(buf);
}

uint64_t proces_zakoncz_v2(proces_t& p, uint64_t pid64, uint64_t generacja) {
    const bool uprawniony = wolno_zarzadzac_procesami_v2(p);
    uint64_t wynik = BWS_ZAKONCZ_BLAD;
    {
        /* Decyzja, sprawdzenie generacji i zadanie w JEDNEJ sekcji bez przerwan: slot nie moze zmienic wlasciciela. */
        BezPrzerwan bez_przerwan;
        ProcesyMigawka::Cel cel{static_cast<int>(pid64 < PZB_MAKS_PROCESOW ? pid64 : 0), PROCES_PUSTY, PZB_PIASKOWNICA, false};
        uint64_t generacja_slotu = 0;
        if (pid64 < PZB_MAKS_PROCESOW) {
            const proces_t& q = tablica_procesow[pid64];
            cel.stan = __atomic_load_n(&q.stan, __ATOMIC_ACQUIRE);
            cel.poziom = q.poziom_zaufania;
            cel.menedzer_okien = sciezka_menedzera_okien_v2(q.sciezka_pliku, sizeof(q.sciezka_pliku));
            generacja_slotu = scheduler_generacja_procesu(static_cast<int>(pid64));
        }
        wynik = ProcesyMigawka::decyzja_zakonczenia(uprawniony, static_cast<int>(p.pid), p.poziom_zaufania, pid64,
                                                   generacja, static_cast<int>(PZB_MAKS_PROCESOW), cel,
                                                   generacja_slotu, PZB_ZAUFANE);
        if (wynik == BWS_ZAKONCZ_ZAAKCEPTOWANO) {
            /* Jedyny mechanizm zakonczenia: scheduler (odroczone sprzatanie w kontekscie timera, zob. BWS 97). */
            const int r = scheduler_zazadaj_zakonczenia(static_cast<int>(pid64));
            wynik = r == 1 ? BWS_ZAKONCZ_ZAAKCEPTOWANO : r == 2 ? BWS_ZAKONCZ_JUZ_KONCZONY : BWS_ZAKONCZ_BRAK_PROCESU;
        }
    }
    /* Odmowy dla nieuprawnionych: najwyzej kilka linii na proces (PID+generacja), aby zwykla aplikacja nie mogla
     * zalewac logu szeregowego. Wywolania uprawnione (Menedzer zadan) sa logowane zawsze. */
    if (wynik == BWS_ZAKONCZ_BRAK_UPRAWNIEN && p.pid < PZB_MAKS_PROCESOW) {
        constexpr uint32_t MAKS_LOGOW_ODMOWY = 4;
        static uint64_t generacja_odmow[PZB_MAKS_PROCESOW];
        static uint32_t licznik_odmow[PZB_MAKS_PROCESOW];
        const int pid_w = static_cast<int>(p.pid);
        const uint64_t gen_w = scheduler_generacja_procesu(pid_w);
        if (generacja_odmow[pid_w] != gen_w) { generacja_odmow[pid_w] = gen_w; licznik_odmow[pid_w] = 0; }
        const uint32_t n = licznik_odmow[pid_w] < 0xFFFFFFFFU ? ++licznik_odmow[pid_w] : licznik_odmow[pid_w];
        if (n <= MAKS_LOGOW_ODMOWY) log_zakonczenia_v2(pid_w, pid64, generacja, wynik);
        if (n == MAKS_LOGOW_ODMOWY)
            klog_serial("[MENEDZER-ZADAN] BWS104: dalsze odmowy dla tego procesu nie sa logowane");
        return wynik;
    }
    log_zakonczenia_v2(static_cast<int>(p.pid), pid64, generacja, wynik);
    return wynik;
}

/* =========================================================================
 * OKNA PODRZEDNE (BWS 101/102): wlasnosc, limity, czas zycia - zob. okna_podrzedne.h
 * ========================================================================= */
constexpr const char* SCIEZKA_OKNA_INFORMACYJNEGO = "/programy/okno-informacyjne.cebula/okno-informacyjne.bur";
OknaPodrzedne::Rejestr g_okna_podrzedne;

/* Rejestr jest dotykany takze z kontekstu sprzatania procesow (timer): krotkie sekcje z wylaczonymi przerwaniami. */
class BlokadaIrqOkien {
public:
    BlokadaIrqOkien() { asm volatile("pushfq\n\tpopq %0\n\tcli" : "=r"(flagi_) : : "memory", "cc"); }
    ~BlokadaIrqOkien() { if (flagi_ & (1ULL << 9)) asm volatile("sti" ::: "memory"); }
    BlokadaIrqOkien(const BlokadaIrqOkien&) = delete;
    BlokadaIrqOkien& operator=(const BlokadaIrqOkien&) = delete;
private:
    uint64_t flagi_{};
};

/* Czas dla terminow zamykania okien (HPET; bez HPET - przyblizenie z ticku schedulera). */
uint64_t czas_okien_ns() {
    return hpet_dostepny() ? czas_monotoniczny_ns() : scheduler_pobierz_tick() * 10000000ULL;
}
/* Osierocone dziecko ma tyle czasu na samodzielne zamkniecie (ZAMKNIJ); potem jest zakonczone przez scheduler. */
constexpr uint64_t TERMIN_ZAMKNIECIA_DZIECKA_NS = 1500ULL * 1000ULL * 1000ULL;

/* Linia diagnostyczna na porcie szeregowym: "[OKNA-PODRZEDNE] <zdarzenie> a=.. b=.. c=.." (do testow natywnych). */
void log_okna_podrzedne(const char* zdarzenie, long a, long b, long c) {
    char buf[112]; size_t n = 0;
    auto txt = [&](const char* t) { while (*t && n + 1 < sizeof(buf)) buf[n++] = *t++; };
    auto num = [&](long v) { char t[24]; int k = 0; unsigned long u = v < 0 ? 0UL : static_cast<unsigned long>(v);
        do { t[k++] = char('0' + u % 10); u /= 10; } while (u); while (k && n + 1 < sizeof(buf)) buf[n++] = t[--k]; };
    txt("[OKNA-PODRZEDNE] "); txt(zdarzenie); txt(" a="); num(a); txt(" b="); num(b); txt(" c="); num(c);
    txt(" wolne_ramki="); num(static_cast<long>(pmm_pobierz_wolne_ramki()));
    buf[n] = 0; klog_serial(buf);
}

bool proces_zyje(int pid) {
    if (pid <= 0 || pid >= static_cast<int>(PZB_MAKS_PROCESOW)) return false;
    const uint32_t st = __atomic_load_n(&tablica_procesow[pid].stan, __ATOMIC_ACQUIRE);
    return st != PROCES_PUSTY && st != PROCES_KONCZACY;
}

/* a1 = rodzaj, a2 = tresc (UTF-8), a3 = dlugosc, a4 = tytul (NUL, <= 63 B). 1 = utworzono, 2 = aktywowano, 0 = odmowa. */
uint64_t okno_podrzedne_otworz(proces_t& p, uint64_t rodzaj, uint64_t tresc_user, uint64_t dl, uint64_t tytul_user) {
    if (!ma_prawo(p, PRAWO_OKNO_PODRZEDNE)) return 0;
    const int wlasciciel = static_cast<int>(p.pid);
    if (rodzaj == 0 || rodzaj > OknaPodrzedne::RODZAJ_MAKS || dl == 0 || dl > OknaPodrzedne::MAKS_TRESC ||
        tresc_user == 0 || tytul_user == 0) return 0;
    char tytul[OknaPodrzedne::MAKS_TYTUL] = {};
    static char tresc[OknaPodrzedne::MAKS_TRESC + 1];            // wspolny bufor: dostep tylko pod GuardEkranu
    int idx = -1;
    {
        GuardEkranu guard;                                        // zwalniany PRZED uruchomieniem procesu (loader jest wolny)
        if (!czy_bezpieczny_zakres_uzytkownika_do_odczytu(reinterpret_cast<const void*>(tresc_user), static_cast<size_t>(dl)) ||
            !skopiuj_z_przestrzeni_uzytkownika(tresc, reinterpret_cast<const void*>(tresc_user), static_cast<size_t>(dl)) ||
            !skopiuj_string_z_uzytkownika(tytul, reinterpret_cast<const char*>(tytul_user), sizeof(tytul))) return 0;
        size_t dl_tytulu = 0;
        while (dl_tytulu < sizeof(tytul) && tytul[dl_tytulu]) ++dl_tytulu;

        // Istniejaca instancja (ten sam wlasciciel i rodzaj): aktywujemy zamiast tworzyc duplikat.
        int istniejacy = 0;
        {
            BlokadaIrqOkien irq;
            const int i = g_okna_podrzedne.indeks(wlasciciel, static_cast<uint32_t>(rodzaj));
            if (i >= 0 && g_okna_podrzedne.w[i].uruchomiony) istniejacy = g_okna_podrzedne.w[i].pid_dziecka;
        }
        if (istniejacy > 0 && proces_zyje(istniejacy)) {
            // Aktywacja istniejacego okna + odswiezenie jego tresci (np. dane innego obrazu): dziecko dostaje zdarzenie
            // OTWORZ_PLIK i ponownie pobiera tresc przez BWS 102.
            bool odswiez = false;
            {
                BlokadaIrqOkien irq;
                const int i = g_okna_podrzedne.indeks(wlasciciel, static_cast<uint32_t>(rodzaj));
                odswiez = i >= 0 && g_okna_podrzedne.zaktualizuj_tresc(i, tresc, static_cast<size_t>(dl)) == OknaPodrzedne::Wynik::OK;
            }
            if (odswiez) {
                bws_zdarzenie ev{};
                ev.typ = BWS_ZDARZENIE_OTWORZ_PLIK;
                ev.timestamp = scheduler_pobierz_tick();
                (void)scheduler_dodaj_zdarzenie(istniejacy, &ev);
            }
            (void)bws_gui_aktywuj_okno(skladacz_obrazu_id_okna(istniejacy));   // przywroc (gdy zminimalizowane), podnies i daj fokus
            log_okna_podrzedne("aktywowano", wlasciciel, static_cast<long>(rodzaj), istniejacy);
            return 2;
        }
        BlokadaIrqOkien irq;
        if (istniejacy > 0) (void)g_okna_podrzedne.usun_dziecko(istniejacy);     // martwy wpis (dziecko sie konczy)
        if (g_okna_podrzedne.zarezerwuj(wlasciciel, static_cast<uint32_t>(rodzaj), tytul, dl_tytulu, tresc,
                                        static_cast<size_t>(dl), &idx) != OknaPodrzedne::Wynik::OK) return 0;
    }
    // Wlasciciel dostaje tylko to jedno, stale okno: bez ogolnego prawa do uruchamiania programow.
    if (!bws_uruchom_program_wbudowany(SCIEZKA_OKNA_INFORMACYJNEGO, PZB_UZYTKOWNIK, PRAWO_GUI, false, nullptr)) {
        BlokadaIrqOkien irq;
        g_okna_podrzedne.anuluj(idx);
        return 0;
    }
    const int pid_dziecka = loader_ostatni_pid_uruchomiony();
    {
        BlokadaIrqOkien irq;
        if (pid_dziecka <= 0 || pid_dziecka >= static_cast<int>(PZB_MAKS_PROCESOW) ||
            !g_okna_podrzedne.ustaw_pid(idx, pid_dziecka)) {
            g_okna_podrzedne.anuluj(idx);
            // Niespojny stan (pid juz zarejestrowany): konczymy swiezo uruchomiony proces zamiast zostawiac sierote.
            if (pid_dziecka > 0 && pid_dziecka < static_cast<int>(PZB_MAKS_PROCESOW)) (void)scheduler_zazadaj_zakonczenia(pid_dziecka);
            return 0;
        }
    }
    log_okna_podrzedne("utworzono", wlasciciel, static_cast<long>(rodzaj), pid_dziecka);
    return 1;
}

/* Tylko proces zarejestrowany jako dziecko: pobiera "tytul\n\ntresc" (UTF-8, NUL). Zwraca liczbe bajtow albo 0. */
uint64_t okno_podrzedne_tresc(proces_t& p, uint64_t bufor_user, uint64_t pojemnosc) {
    if (bufor_user == 0 || pojemnosc < 8 || pojemnosc > OknaPodrzedne::MAKS_TRESC + OknaPodrzedne::MAKS_TYTUL + 8) return 0;
    char wynik[OknaPodrzedne::MAKS_TRESC + OknaPodrzedne::MAKS_TYTUL + 8];
    size_t n = 0;
    {
        BlokadaIrqOkien irq;
        n = g_okna_podrzedne.kopiuj_dla_dziecka(static_cast<int>(p.pid), wynik, sizeof(wynik));
    }
    if (n == 0 || n + 1 > pojemnosc) return 0;
    if (!czy_bezpieczny_zakres_uzytkownika_do_zapisu(reinterpret_cast<void*>(bufor_user), n + 1) ||
        !skopiuj_do_przestrzeni_uzytkownika(reinterpret_cast<void*>(bufor_user), wynik, n + 1)) return 0;
    return n;
}

} // namespace

void bws_ipc_inicjalizuj_tapety() {
    // Wywolanie jednorazowe przed uruchomieniem pierwszego procesu Ring 3.
    endpoints[0] = {};
    endpoints[0].aktywny = true;
    endpoints[0].generacja = endpoint_generacje[0] = 1;
    endpoints[0].owner_pid = 0;
}


/* Stary HTTP i nowe gniazdo korzystaja obecnie z tej samej pojedynczej
 * sesji stosu TCP. Dispatcher uzywa tego predykatu, aby nigdy nie pozwolic
 * im nadpisac sobie stanu protokolu. */
// Detach przed protokolowym close: cleanup zakonczonego wlasciciela nie zamknie
// ponownie sesji. Globalny lease chroni ja podczas jawnego oczekiwania sieci.
extern "C" bool bws_socket_cofnij(uint32_t pid,uint64_t generacja) {
    if (!socket_stan.aktywny || socket_stan.owner_pid!=int(pid) || socket_stan.owner_generacja!=generacja) return true;
    if (!siec_operacja_rozpocznij()) return false;
    socket_stan={};
    tcp_gniazdo_zamknij();
    siec_operacja_zakoncz();
    return true;
}

extern "C" bool bws_socket_rezerwuje_stos_tcp() {
    return socket_stan.aktywny;
}

extern "C" void bws_powiadom_zmiane_pliku(const char* sciezka,
                                            uint32_t akcja) {
    if (!sciezka || (akcja & BWS_FILE_WATCH_WSZYSTKO) == 0) return;
    const bool subtree=(akcja & BWS_POWIADOM_PODDRZEWO)!=0;
    akcja &= BWS_FILE_WATCH_WSZYSTKO;
    for (uint32_t i = 0; i < WATCH_MAX; ++i) {
        const Watcher& w = watchers[i];
        if (!w.aktywny || (w.maska & akcja) == 0 ||
            !scheduler_pid_uzytkownika(w.owner_pid) ||
            !(sciezka_pasuje(w.sciezka, sciezka) ||
              (subtree && sciezka_pasuje(sciezka,w.sciezka)))) continue;
        const proces_t& odbiorca = tablica_procesow[w.owner_pid];
        if (odbiorca.pid != static_cast<uint64_t>(w.owner_pid) ||
            !ma_prawo(odbiorca, PRAWO_PLIKI_CZYTAJ)) continue;
        psf_metadane meta{};
        if (pobierz_metadane_tworu(sciezka, &meta) && meta.pzb_dostepny &&
            odbiorca.poziom_zaufania > meta.poziom_pzb) continue;
        bws_zdarzenie e{};
        e.typ = BWS_ZDARZENIE_FILE_WATCH;
        const uint64_t handle = utworz_handle(i, w.generacja);
        e.x = static_cast<int32_t>(handle);
        e.y = static_cast<int32_t>(handle >> 32U);
        e.kod = akcja;
        e.timestamp = timestamp();
        (void)scheduler_dodaj_zdarzenie(w.owner_pid, &e);
    }
}

/* Wolane z procesu sprzatania (kontekst timera, PRZED usunieciem stanu GUI i warstwy zakonczonego procesu):
 *  - zakonczony wlasciciel: jego okna podrzedne sa konczone (jak BWS 97);
 *  - zakonczone dziecko: wpis zwolniony, a wlasciciel (z jego pozostalymi oknami) wraca na wierzch,
 *    wiec jadro przekazuje mu fokus (bws_gui_usun_stan_procesu wybiera najwyzsza warstwe). */
extern "C" void okna_podrzedne_przed_sprzataniem(int pid) {
    if (pid <= 0 || pid >= static_cast<int>(PZB_MAKS_PROCESOW)) return;
    int dzieci[OknaPodrzedne::MAKS_NA_WLASCICIELA] = {};
    size_t n = 0;
    int wlasciciel = 0;
    {
        BlokadaIrqOkien irq;
        n = g_okna_podrzedne.osieroc(pid, dzieci, OknaPodrzedne::MAKS_NA_WLASCICIELA, czas_okien_ns() + TERMIN_ZAMKNIECIA_DZIECKA_NS);
        wlasciciel = g_okna_podrzedne.usun_dziecko(pid);
    }
    // Zakonczony wlasciciel: dzieci dostaja prosbe o zamkniecie i koncza sie same (poprawne zwolnienie zasobow);
    // wpisy sa juz osierocone, wiec nowy proces o tym samym PID ich nie odziedziczy.
    for (size_t i = 0; i < n; ++i) {
        if (!proces_zyje(dzieci[i])) continue;
        bws_zdarzenie ev{};
        ev.typ = BWS_ZDARZENIE_ZAMKNIJ;
        ev.timestamp = scheduler_pobierz_tick();
        (void)scheduler_dodaj_zdarzenie(dzieci[i], &ev);
    }
    if (wlasciciel > 0 && proces_zyje(wlasciciel)) skladacz_obrazu_podnies_warstwe(wlasciciel);
    if (wlasciciel > 0) log_okna_podrzedne("zamknieto-dziecko", pid, wlasciciel, 0);
    if (n) log_okna_podrzedne("zamykanie-dzieci-wlasciciela", pid, static_cast<long>(n), 0);
}

/* Wolane co tick schedulera (kontekst timera): wymusza zakonczenie osieroconych okien, ktore nie zamknely sie w terminie
 * (np. zawieszone). Zasoby zwalnia standardowa sciezka odroczonego sprzatania. */
/* Czy istnieje osierocone dziecko z terminem zamkniecia (potrzebny tick, by go wyegzekwowac)? */
extern "C" bool okna_podrzedne_oczekuja() {
    BlokadaIrqOkien irq;
    for (size_t i = 0; i < OknaPodrzedne::MAKS_OKIEN; ++i)
        if (g_okna_podrzedne.w[i].aktywny && g_okna_podrzedne.w[i].termin_ns) return true;
    return false;
}

extern "C" void okna_podrzedne_tick() {
    int pids[OknaPodrzedne::MAKS_OKIEN] = {};
    size_t n = 0;
    {
        BlokadaIrqOkien irq;
        bool ktos = false;
        for (size_t i = 0; i < OknaPodrzedne::MAKS_OKIEN; ++i) if (g_okna_podrzedne.w[i].aktywny && g_okna_podrzedne.w[i].termin_ns) ktos = true;
        if (!ktos) return;                                    // szybka sciezka: zadnych osieroconych okien
        n = g_okna_podrzedne.przeterminowane(czas_okien_ns(), pids, OknaPodrzedne::MAKS_OKIEN);
    }
    for (size_t i = 0; i < n; ++i) {
        const int r = scheduler_zazadaj_zakonczenia_z_timera(pids[i]);
        log_okna_podrzedne("wymuszone-zakonczenie-dziecka", pids[i], r, 0);
        if (r == 0 && proces_zyje(pids[i])) {                  // odmowa przy zywym procesie: ponow za 50 ms
            BlokadaIrqOkien irq;
            g_okna_podrzedne.ponow_termin(pids[i], czas_okien_ns() + 50ULL * 1000ULL * 1000ULL);
        }
    }
}

/* Dla kompozytora: dzieci wlasciciela (pid-y), zeby dzieci pozostaly NAD wlascicielem po jego podniesieniu
 * oraz minimalizowaly/przywracaly sie razem z nim. */
extern "C" size_t okna_podrzedne_dzieci(int wlasciciel, int* out, size_t cap) {
    if (!out || cap == 0) return 0;
    BlokadaIrqOkien irq;
    return g_okna_podrzedne.dzieci(wlasciciel, out, cap);
}

/* Dla BWS 42 (pasek zadan): wlasciciel okna podrzednego (0 = brak, -1 = osierocone). */
extern "C" int okna_podrzedne_wlasciciel(int pid) {
    if (pid <= 0) return 0;
    BlokadaIrqOkien irq;
    return g_okna_podrzedne.wlasciciel_dziecka(pid);
}

extern "C" void bws_nowoczesne_posprzataj_proces(int pid, bool aktywny_cr3) {
    if (pid <= 0 || pid >= static_cast<int>(PZB_MAKS_PROCESOW)) return;

    PzbDelegacja::konteksty.usun({uint32_t(pid),scheduler_generacja_procesu(pid)});
    PzbDomeny::usun(pid);
    TozsamoscObrazu::tabela.usun(uint32_t(pid));
    siec_operacja_posprzataj(pid);
    ekran_posprzataj_proces(pid);
    instalator_zamknij_proces(pid);
    motyw_posprzataj_proces(pid);
    powiadomienia_posprzataj_proces(pid);

    for (uint32_t i = 0; i < IPC_ENDPOINTOW_MAX; ++i) {
        IpcEndpoint& e = endpoints[i];
        if (!e.aktywny || e.owner_pid != pid) continue;
        while (e.count) {
            ipc_zwolnij_ref_wiadomosci(e.kolejka[e.tail]);
            e.tail = (e.tail + 1U) % IPC_KOLEJKA_MAX;
            --e.count;
        }
        const uint32_t gen = e.generacja;
        IpcWiadomosc* kolejka = e.kolejka;
        e = {}; e.generacja = gen;
        kfree(kolejka);
    }
    for (uint32_t i = 0; i < WATCH_MAX; ++i)
        if (watchers[i].aktywny && watchers[i].owner_pid == pid) {
            const uint32_t gen = watchers[i].generacja;
            char* sciezka = watchers[i].sciezka;
            watchers[i] = {}; watchers[i].generacja = gen;
            kfree(sciezka);
        }

    ShmMapowanie* mapy = shm_mapowania[pid];
    for (uint32_t i = 0; mapy && i < SHM_MAPOWAN_NA_PROCES; ++i) {
        ShmMapowanie& m = mapy[i];
        if (!m.aktywne) continue;
        ShmObiekt* o = shm_z_handle(m.handle);
        if (aktywny_cr3 && o) for (uint32_t p = 0; p < o->stron; ++p)
            (void)VmmOdmapujStroneWspoldzielona(reinterpret_cast<void*>(
                m.adres + static_cast<uint64_t>(p) * STRONA));
        const uint32_t oi = m.obiekt;
        m = {};
        if (o && o->mapowania) --o->mapowania;
        shm_sprobuj_zwolnic(oi);
    }
    if (mapy) {
        kfree(mapy);
        shm_mapowania[pid] = nullptr;
    }
    for (uint32_t i = 0; i < SHM_OBIEKTOW_MAX; ++i) {
        if (!shm[i].aktywny) continue;
        shm[i].dostep[pid] = false;
        shm_sprobuj_zwolnic(i);
    }

    if (socket_stan.aktywny && socket_stan.owner_pid == pid) {
        if (socket_stan.polaczony) tcp_gniazdo_zamknij();
        socket_stan = {};
    }
}



extern "C" bool system_potwierdz_gotowosc_pulpitu(int pid);

static bool czy_sciezka_menedzera_okien(const char* sciezka) {
    if (!sciezka) return false;
    constexpr const char DOCELOWA[] = "/menedzer_okien.bur";
    size_t i = 0;
    while (DOCELOWA[i] != '\0' && i < PZB_DLUGOSC_SCIEZKI_PROCESU) {
        if (sciezka[i] != DOCELOWA[i]) return false;
        ++i;
    }
    return DOCELOWA[i] == '\0' && (i >= PZB_DLUGOSC_SCIEZKI_PROCESU || sciezka[i] == '\0');
}

/*
 * Diagnostyka HDA (BWS 89 / 90).
 *
 * Bezpieczenstwo:
 *  - wylacznie odczyt diagnostyczny + kontrolowany test tonu,
 *  - brak surowych verbów HDA z Ring 3,
 *  - walidacja kazdego wskaznika i dlugosci przez BWS safety layer,
 *  - brak adresów fizycznych w odpowiedziach (BDL zamaskowany),
 *  - wymagane PRAWO_GUI (jak istniejace BWS 27).
 */
namespace {

bool hda_diag_ma_prawo(const proces_t& p) {
    return ma_prawo(p, PRAWO_GUI);
}

uint64_t bws_hda_diag(const proces_t& proces, uint64_t a1, uint64_t a2,
                      uint64_t a3, uint64_t a4) {
    if (!hda_diag_ma_prawo(proces)) return 0;
    const uint64_t polecenie = a1;
    uint32_t kontroler = HDA_DIAG_WSZYSTKIE_KONTROLERY;
    if ((polecenie == BWS_HDA_DIAG_SKAN_START || polecenie == BWS_HDA_DIAG_SKAN_KROK ||
         polecenie == BWS_HDA_DIAG_SKAN_ANULUJ) && a2) {
        BwsHdaSkanZadanie z{};
        if (!skopiuj_z_przestrzeni_uzytkownika(&z,reinterpret_cast<const void*>(a2),sizeof(z)) ||
            z.wersja != HDA_DIAG_WERSJA_ABI || z.rozmiar != sizeof(z) || z.rezerwa ||
            (z.kontroler_idx != HDA_DIAG_WSZYSTKIE_KONTROLERY && z.kontroler_idx >= hda_transport_liczba())) return 0;
        kontroler = z.kontroler_idx;
    }

    switch (polecenie) {
        case BWS_HDA_DIAG_STAN: {
            if (a2 == 0 || a3 != sizeof(HdaDiagSkan) || a4 != HDA_DIAG_WERSJA_ABI) return 0;
            HdaDiagSkan stan{};
            hda_diag_pobierz_stan(&stan);
            if (!skopiuj_do_przestrzeni_uzytkownika(
                    reinterpret_cast<void*>(a2), &stan, sizeof(stan))) {
                return 0;
            }
            return 1;
        }
        case BWS_HDA_DIAG_SKAN_START: {
            return hda_diag_startuj_skan(kontroler) ? 1ULL : 0ULL;
        }
        case BWS_HDA_DIAG_SKAN_KROK: {
            const bool koniec = hda_diag_krok_skanu(kontroler);
            (void)a3;
            (void)a4;
            return koniec ? 1ULL : 0ULL;
        }
        case BWS_HDA_DIAG_SKAN_ANULUJ: {
            hda_diag_anuluj_skan(kontroler);
            return 1ULL;
        }
        case BWS_HDA_DIAG_METRYKI: {
            if (!a2 || a3 != sizeof(BwsHdaMetryki) || a4 != HDA_DIAG_WERSJA_ABI) return 0;
            BwsHdaMetryki m{HDA_DIAG_WERSJA_ABI,sizeof(BwsHdaMetryki),hda_diag_maks_krok_ns()};
            return skopiuj_do_przestrzeni_uzytkownika(reinterpret_cast<void*>(a2),&m,sizeof(m)) ? 1 : 0;
        }
        case BWS_HDA_DIAG_SNAPSHOT: {
            if (a2 == 0) return 0;
            BwsHdaSnapshotZadanie zad{};
            if (!skopiuj_z_przestrzeni_uzytkownika(
                    &zad, reinterpret_cast<const void*>(a2), sizeof(zad))) {
                return 0;
            }
            if (zad.wersja != HDA_DIAG_WERSJA_ABI ||
                zad.rozmiar != sizeof(BwsHdaSnapshotZadanie)) {
                return 0;
            }
            if (zad.bufor == 0 || zad.bufor > UINT64_MAX - zad.bufor_maks) return 0;
            if (zad.bufor_maks < sizeof(HdaDiagSnapshot)) return 0;
            /*
             * Twardy limit bufora uzytkownika: nie wiecej niz
             * sizeof(HdaDiagSnapshot). Zapobiega nadmiarowym kopiom.
             */
            if (zad.bufor_maks > sizeof(HdaDiagSnapshot) + 4096U) {
                return 0;
            }
            if (!czy_bezpieczny_zakres_uzytkownika_do_zapisu(
                    reinterpret_cast<void*>(zad.bufor), zad.bufor_maks)) {
                return 0;
            }
            // Use the single validated copy: a second user read could change
            // the output address/length after the range check (TOCTOU).
            if (!czy_bezpieczny_zakres_uzytkownika_do_zapisu(
                    reinterpret_cast<void*>(a2), sizeof(zad))) {
                return 0;
            }
            /*
             * Kernel-owned snapshot. Do kopiowania uzywamy wewnetrznego
             * bufora, nigdy mapowan MMIO.
             */
            struct MigawkaHda {
                HdaDiagSnapshot* p = static_cast<HdaDiagSnapshot*>(kmalloc(sizeof(HdaDiagSnapshot)));
                ~MigawkaHda() { if (p) kfree(p); }
            } roboczy;
            if (!roboczy.p) return 0;
            uint32_t zapisano = 0;
            uint32_t generacja = 0;
            if (!hda_diag_pobierz_snapshot(roboczy.p,
                                           static_cast<uint32_t>(sizeof(HdaDiagSnapshot)),
                                           &zapisano, &generacja)) {
                return 0;
            }
            if (zapisano > zad.bufor_maks) return 0;
            if (!skopiuj_do_przestrzeni_uzytkownika(
                    reinterpret_cast<void*>(zad.bufor), roboczy.p, zapisano)) {
                return 0;
            }
            zad.generacja = generacja;
            zad.zapisano = zapisano;
            if (!skopiuj_do_przestrzeni_uzytkownika(
                    reinterpret_cast<void*>(a2), &zad, sizeof(zad))) {
                return 0;
            }
            return 1;
        }
        case BWS_HDA_DIAG_STRUMIEN: {
            if (!a2 || a3!=sizeof(HdaDiagStrumien) || a4!=HDA_DIAG_WERSJA_ABI) return 0;
            HdaDiagStrumien s{};
            if (!hda_diag_pobierz_strumien(&s)) return 0;
            if (!skopiuj_do_przestrzeni_uzytkownika(
                    reinterpret_cast<void*>(a2), &s, sizeof(s))) {
                return 0;
            }
            return 1;
        }
        case BWS_HDA_DIAG_TEST_STAN: {
            if (!a2 || a3!=sizeof(HdaDiagStanTestu) || a4!=HDA_DIAG_WERSJA_ABI) return 0;
            HdaDiagStanTestu t{};
            if (!hda_diag_pobierz_test(&t)) return 0;
            if (!skopiuj_do_przestrzeni_uzytkownika(
                    reinterpret_cast<void*>(a2), &t, sizeof(t))) {
                return 0;
            }
            return 1;
        }
        default:
            return 0;
    }
}

uint64_t bws_hda_test(const proces_t& proces, uint64_t a1, uint64_t a2,
                      uint64_t a3, uint64_t a4) {
    if (!hda_diag_ma_prawo(proces)) return 0;
    const uint64_t polecenie = a1;

    if (polecenie == BWS_HDA_TEST_STOP) {
        hda_diag_test_stop();
        return 1;
    }

    if (polecenie == BWS_HDA_TEST_START) {
        if (a2 == 0) return 0;
        BwsHdaTestStart t{};
        if (!skopiuj_z_przestrzeni_uzytkownika(
                &t, reinterpret_cast<const void*>(a2), sizeof(t))) {
            return 0;
        }
        if (t.wersja != HDA_DIAG_WERSJA_ABI ||
            t.rozmiar != sizeof(BwsHdaTestStart)) {
            return 0;
        }
        /*
         * Walidacja parametrow po stronie jadra (podwojna).
         * Bez zmiennoprzecinkowych, bez vendor verbs.
         */
        if (t.czas_ms == 0 || t.czas_ms > HDA_API_MAX_CZAS_MS) return 0;
        if (t.tryb == HDA_TEST_TON || t.tryb == HDA_TEST_LEWY ||
            t.tryb == HDA_TEST_PRAWY || t.tryb == HDA_TEST_OBA) {
            if (!hda_api_czestotliwosc_poprawna(t.czestotliwosc_hz)) return 0;
        }
        if (t.tryb == HDA_TEST_SWEEP) {
            /* Sweep: staly, bezpieczny zakres 200..4000 Hz. */
        } else if (t.tryb != HDA_TEST_TON && t.tryb != HDA_TEST_LEWY &&
                   t.tryb != HDA_TEST_PRAWY && t.tryb != HDA_TEST_OBA) {
            return 0;
        }
        if (t.kanaly == 0 || t.kanaly > 3) return 0;
        if (a3 >= hda_transport_liczba() || a4 != HDA_DIAG_WERSJA_ABI ||
            a3 != hda_wew_kontroler_odtwarzania()) return 0;
        return hda_diag_test_start(t.tryb, t.czestotliwosc_hz, t.czas_ms,
                                   t.kanaly)
                   ? 1ULL
                   : 0ULL;
    }

    return 0;
}

} // namespace

uint64_t bws_potwierdz_pulpit_gotowy(const proces_t& proces) {
    if (proces.pid <= 0 || proces.pid >= MAKS_PROCESOW) return 0;
    if (proces.poziom_zaufania > PZB_USLUGI) return 0;
    if (!ma_prawo(proces, PRAWO_GUI | PRAWO_SYSTEM_CONFIG)) return 0;
    if (!czy_sciezka_menedzera_okien(proces.sciezka_pliku)) return 0;
#if BURSZTYN_DIAG_VMM_SELFTEST
    VmmSamotestSynchronizacji();   // diag: procesy juz dzialaja, CR3 = przestrzen menedzera okien
    VmmSamotestSynchronizacji();   // drugi przebieg: bilans ramek musi byc dokladny
#endif
    return system_potwierdz_gotowosc_pulpitu(static_cast<int>(proces.pid)) ? 1ULL : 0ULL;
}

/*
 * Bursztynowy Zasobnik (BWS 107-109) - zasobnik_api.h, docs/bursztynowy-zasobnik.md.
 * Stan buduje sie w buforze BSS jadra (wyzerowanym), z krotka sekcja bez przerwan tylko na czas kopiowania licznikow;
 * zakres i mapowanie calego bufora Ring 3 sa sprawdzane przed jedna kopia (bez czesciowego zapisu na granicy stron).
 */
namespace {

static_assert(Powiadomienia::MAKS_PID == PZB_MAKS_PROCESOW, "limity powiadomien na PID");
Powiadomienia::Kolejka g_powiadomienia;

uint64_t zasobnik_czas_ms() { return hpet_dostepny() ? czas_monotoniczny_ms() : scheduler_pobierz_tick() * 10ULL; }

PopupAutoryzacja::Wywolujacy zasobnik_wywolujacy(const proces_t& p) {
    return PopupAutoryzacja::Wywolujacy{PzbDelegacja::ogranicz_prawa(p, p.uprawnienia & static_cast<uint64_t>(PRAWA_ZNANE)), p.poziom_zaufania,
                                        p.sciezka_pliku, sizeof(p.sciezka_pliku), false};
}

bool zasobnik_bufor_do_zapisu(uint64_t adres, uint64_t rozmiar, uint64_t wymagany) {
    return ZasobnikJadro::bufor_poprawny(adres, rozmiar, wymagany) &&
           czy_bezpieczny_zakres_uzytkownika_do_zapisu(reinterpret_cast<void*>(adres), wymagany) &&
           bws_vmm_sprawdz_zakres_uzytkownika(reinterpret_cast<void*>(adres), wymagany, true);
}

uint64_t zasobnik_stan(const proces_t& p, uint64_t bufor, uint64_t rozmiar, uint64_t wersja) {
    if (!ZasobnikJadro::menedzer_okien(zasobnik_wywolujacy(p))) return BWS_ZAS_BRAK_UPRAWNIEN;
    if (wersja != BWS_ZASOBNIK_V1) return BWS_ZAS_ZLA_WERSJA;
    if (!zasobnik_bufor_do_zapisu(bufor, rozmiar, sizeof(BwsZasobnikStanV1))) return BWS_ZAS_ZLY_BUFOR;
    static BwsZasobnikStanV1 odp;
    odp = {};
    odp.wersja = static_cast<uint32_t>(BWS_ZASOBNIK_V1);
    odp.rozmiar = sizeof(odp);
    HdaGlosnoscInfo h{};
    wyjscie_audio_glosnosc_info(&h);
    ZasobnikJadro::dzwiek(odp.dzwiek, h);
    uint8_t ip[4], maska[4], brama[4], dns[4];
    const bool ipv4 = siec_pobierz_konfiguracje_ipv4(ip, maska, brama, dns);
    ZasobnikJadro::ipv4(odp.siec, ipv4, ip, maska, brama, dns);
    {
        BezPrzerwan bez_przerwan;
        if (hpet_dostepny()) odp.siec.czas_ns = czas_monotoniczny_ns();
        const uint32_t sieci = net_get_device_count();
        odp.siec.liczba_interfejsow = sieci;
        const NetworkDevice* glowna = net_get_primary_device();
        const NetworkDevice* d = glowna ? glowna : (sieci ? net_get_device_by_index(0) : nullptr);
        if (d) {
            UrzadzeniaMigawka::siec(odp.siec.interfejs, *d, d == glowna, d->get_link_state());
            odp.siec.flagi |= BWS_ZSIEC_INTERFEJS;
        }
        const Storage::Device* psf = psf_urzadzenie_trwale();
        const uint32_t dyski = blokowy_liczba_dyskow();
        for (uint32_t i = 0; i < dyski; ++i) {
            const Storage::Device* f = blokowy_dysk(i);
            if (!f) continue;
            BwsDyskInfoV1 opis{};
            UrzadzeniaMigawka::dysk(opis, i, *f, blokowy_dysk_sprzetowy(i), f == psf);
            if (!(opis.flagi & BWS_DYSK_WYMIENNY)) continue;
            if (odp.liczba_nosnikow >= BWS_ZAS_MAKS_NOSNIKOW) { odp.flagi |= BWS_ZAS_NOSNIKI_OBCIETE; continue; }
            if (ZasobnikJadro::nosnik(odp.nosniki[odp.liczba_nosnikow], opis)) ++odp.liczba_nosnikow;
        }
        odp.powiadomienia_liczba = g_powiadomienia.liczba();
        odp.powiadomienia_nieprzeczytane = g_powiadomienia.nieprzeczytane();
        odp.powiadomienia_generacja = g_powiadomienia.generacja();
    }
    if (!skopiuj_do_przestrzeni_uzytkownika(reinterpret_cast<void*>(bufor), &odp, sizeof(odp))) return BWS_ZAS_ZLY_BUFOR;
    return BWS_ZAS_OK;
}

uint64_t zasobnik_polecenie(const proces_t& p, uint64_t pol, uint64_t arg) {
    if (!ZasobnikJadro::menedzer_okien(zasobnik_wywolujacy(p))) return BWS_ZAS_BRAK_UPRAWNIEN;
    if (pol == BWS_ZAS_POL_GLOSNOSC) {
        if (arg > 100) return BWS_ZAS_ZLE_ARGUMENTY;
        return ZasobnikJadro::wynik_glosnosci(wyjscie_audio_glosnosc_ustaw(static_cast<uint32_t>(arg)));
    }
    if (pol == BWS_ZAS_POL_WYCISZENIE) {
        if (arg > 1) return BWS_ZAS_ZLE_ARGUMENTY;
        return ZasobnikJadro::wynik_glosnosci(wyjscie_audio_wyciszenie_ustaw(arg == 1));
    }
    BezPrzerwan bez_przerwan;
    return ZasobnikJadro::polecenie_powiadomien(g_powiadomienia, pol, arg);
}

// Stały endpoint usług UI: korzysta z istniejącej autoryzacji i kolejki zasobnika.
uint64_t ipc_powiadomienie(const proces_t& p, uint64_t user) {
    if (!ZasobnikJadro::moze_zglaszac(zasobnik_wywolujacy(p))) return 0;
    BwsIpcWyslij d{};
    BursztynUI::UslugaUi::PowiadomienieZadanie z{};
    if (!skopiuj_z_przestrzeni_uzytkownika(&d, reinterpret_cast<const void*>(user), sizeof(d)) ||
        !BursztynUI::UslugaUi::koperta_poprawna(d.wersja,d.flagi,d.zarezerwowane,d.shm_handle,d.rozmiar) ||
        !d.dane || !skopiuj_z_przestrzeni_uzytkownika(&z, reinterpret_cast<const void*>(d.dane), sizeof(z)) ||
        !BursztynUI::UslugaUi::powiadomienie_poprawne(z)) return 0;
    char nazwa[BWS_POW_NADAWCA]{};
    Powiadomienia::nazwa_programu(nazwa, sizeof(nazwa), p.sciezka_pliku, sizeof(p.sciezka_pliku));
    bool dostepny=false;
    for(int pid=1;pid<int(PZB_MAKS_PROCESOW);++pid)
        dostepny |= scheduler_pid_uzytkownika(pid) && ZasobnikJadro::menedzer_okien(zasobnik_wywolujacy(tablica_procesow[pid]));
    if(!dostepny)return 0;
    const uint64_t teraz = zasobnik_czas_ms();
    BezPrzerwan guard;
    // Błąd aplikacji pozostaje ostrzeżeniem, nigdy alarmem systemowym.
    const bool ok = g_powiadomienia.dodaj_aplikacji(aktualny_pid, nazwa, z.typ > 2 ? 2 : z.typ,
        z.tytul, sizeof(z.tytul), z.tresc, sizeof(z.tresc), teraz, nullptr, z.timeout_ms, scheduler_generacja_procesu(aktualny_pid)) == BWS_ZAS_OK;
    if (ok) {
        bws_zdarzenie e{};e.typ=BWS_ZDARZENIE_IPC_READY;e.timestamp=timestamp();
        for (int pid=1;pid<int(PZB_MAKS_PROCESOW);++pid)
            if (scheduler_pid_uzytkownika(pid) && ZasobnikJadro::menedzer_okien(zasobnik_wywolujacy(tablica_procesow[pid])))
                (void)scheduler_dodaj_zdarzenie(pid,&e);
    }
    return ok;
}

uint64_t powiadomienia_bws(const proces_t& p, int pid, uint64_t pol, uint64_t bufor, uint64_t rozmiar) {
    const PopupAutoryzacja::Wywolujacy w = zasobnik_wywolujacy(p);
    if (pol == BWS_POW_POL_POBIERZ) {
        if (!ZasobnikJadro::menedzer_okien(w)) return BWS_ZAS_BRAK_UPRAWNIEN;
        if (!zasobnik_bufor_do_zapisu(bufor, rozmiar, sizeof(BwsPowiadomieniaListaV1))) return BWS_ZAS_ZLY_BUFOR;
        static BwsPowiadomieniaListaV1 lista;
        { BezPrzerwan bez_przerwan; g_powiadomienia.migawka(lista); }
        if (!skopiuj_do_przestrzeni_uzytkownika(reinterpret_cast<void*>(bufor), &lista, sizeof(lista))) return BWS_ZAS_ZLY_BUFOR;
        return BWS_ZAS_OK;
    }
    if (pol == BWS_POW_POL_ZGLOS) {
        if (!ZasobnikJadro::moze_zglaszac(w)) return BWS_ZAS_BRAK_UPRAWNIEN;
        if (!ZasobnikJadro::bufor_poprawny(bufor, rozmiar, sizeof(BwsPowiadomienieZgloszenieV1)) ||
            !czy_bezpieczny_zakres_uzytkownika_do_odczytu(reinterpret_cast<const void*>(bufor), sizeof(BwsPowiadomienieZgloszenieV1)))
            return BWS_ZAS_ZLY_BUFOR;
        BwsPowiadomienieZgloszenieV1 z{};
        if (!skopiuj_z_przestrzeni_uzytkownika(&z, reinterpret_cast<const void*>(bufor), sizeof(z))) return BWS_ZAS_ZLY_BUFOR;
        if (z.wersja != static_cast<uint32_t>(BWS_ZASOBNIK_V1) || z.rozmiar != sizeof(z)) return BWS_ZAS_ZLA_WERSJA;
        char nazwa[BWS_POW_NADAWCA];
        Powiadomienia::nazwa_programu(nazwa, sizeof(nazwa), p.sciezka_pliku, sizeof(p.sciezka_pliku));
        const uint64_t teraz = zasobnik_czas_ms();
        BezPrzerwan bez_przerwan;
        return g_powiadomienia.dodaj_aplikacji(pid, nazwa, z.poziom, z.tytul, sizeof(z.tytul), z.tresc, sizeof(z.tresc), teraz, nullptr, 4000, scheduler_generacja_procesu(pid));
    }
    return BWS_ZAS_ZLE_ARGUMENTY;
}

}  // namespace

void powiadomienie_systemowe(uint32_t poziom, const char* tytul, const char* tresc) {
    const uint64_t teraz = zasobnik_czas_ms();
    BezPrzerwan bez_przerwan;
    (void)g_powiadomienia.dodaj_systemowe(poziom, tytul, tresc, teraz);
}

void powiadomienia_posprzataj_proces(int pid) {
    BezPrzerwan bez_przerwan;
    g_powiadomienia.posprzataj_proces(pid);
}

extern "C" uint64_t bws_nowoczesne_obsluz(
    uint64_t nr, proces_t* proces, uint64_t a1, uint64_t a2,
    uint64_t a3, uint64_t a4
) {
    if (!proces) return 0;
    switch (nr) {
        case BWS_GUI_GEOMETRIA: {
            if (!ma_prawo(*proces, PRAWO_GUI)) return 0;
            const int x = static_cast<int32_t>(a1 >> 32U);
            const int y = static_cast<int32_t>(a1);
            const int w = static_cast<int32_t>(a2 >> 32U);
            const int h = static_cast<int32_t>(a2);
            GuardEkranu guard;
            bool ok=zmien_geometrie_warstwy(aktualny_pid,x,y,w,h);
            if(ok&&(a3==1||a3==2))skladacz_stan_max(aktualny_pid,a3==2);
            return ok?1:0;
        }
        case BWS_GUI_MONITOR_INFO:
            return monitor_info(*proces, a1, a2,a3);
        case BWS_GUI_USTAW_WORK_AREA:
            return ustaw_work_area(*proces, static_cast<int32_t>(a1 >> 32U),
                static_cast<int32_t>(a1), static_cast<int32_t>(a2 >> 32U),
                static_cast<int32_t>(a2),static_cast<uint32_t>(a3));
        case BWS_SHM_CREATE: return shm_create(*proces, a1, a2);
        case BWS_SHM_MAP: return shm_map(*proces, a1, a2);
        case BWS_SHM_UNMAP: return shm_unmap(a1);
        case BWS_SHM_CLOSE: return shm_close(a1);
        case BWS_IPC_CREATE: return ipc_create();
        case BWS_IPC_SEND:
            return a1 == BursztynUI::UslugaUi::ENDPOINT ? ipc_powiadomienie(*proces, a2)
                 : a1 == SYSTEM_IPC ? bws_potwierdz_pulpit_gotowy(*proces)
                 : (a1 == INSTALATOR_IPC ? ipc_instalator(*proces, a2)
                 : (a1 == EKRAN_IPC ? ipc_ekran(*proces, a2)
                 : (a1 == TAPETY_IPC ? ipc_tapety(*proces, a2)
                 : ipc_send(a1, a2))));
        case BWS_IPC_RECEIVE: return ipc_receive(a1, a2);
        case BWS_IPC_ODBIERZ_TOZSAMOSC:
            if((a4!=1&&a4!=2)||a3<(a4==2?sizeof(BwsIpcOdbierzZlecenie):sizeof(BwsIpcOdbierzTozsamosc)))return 0;
            return ipc_receive(a1,a2,uint32_t(a4));
        case BWS_PZB_ZLECENIE_ZAKONCZ: return ipc_finish(a1,a2,a3,a4);
        case BWS_IPC_CLOSE: return ipc_close(a1);
        case BWS_FILE_WATCH: return watch_dispatch(*proces, a1, a2, a3);
        case BWS_CLIPBOARD_ENUM: return clipboard_enum(*proces, a1, a2, a3);
        case BWS_CLIPBOARD_SIZE: return clipboard_size(*proces, a1, a2);
        case BWS_CLIPBOARD_READ:
            return clipboard_read(*proces, a1, a2, a3, a4);
        case BWS_CLIPBOARD_SET:
            return clipboard_set(*proces, a1, a2, a3);
        case BWS_GUI_CURSOR_SHAPE: {
            if (!ma_prawo(*proces, PRAWO_GUI)) return 0;
            GuardEkranu guard;
            return bws_gui_ustaw_kursor_ksztalt(
                aktualny_pid, static_cast<uint32_t>(a1)) ? 1ULL : 0ULL;
        }
        case BWS_GUI_CURSOR_CUSTOM: {
            if (!ma_prawo(*proces, PRAWO_GUI) || a1 == 0) return 0;
            GuiCustomCursorInfo info{};
            if (!skopiuj_z_przestrzeni_uzytkownika(
                    &info, reinterpret_cast<const void*>(a1), sizeof(info)) ||
                info.wersja != BWS_NOWOCZESNE_ABI_WERSJA || info.szer == 0 ||
                info.wys == 0 || info.szer > GUI_CURSOR_CUSTOM_MAX_W ||
                info.wys > GUI_CURSOR_CUSTOM_MAX_H || info.hotspot_x >= info.szer ||
                info.hotspot_y >= info.wys || info.piksele == 0 ||
                (info.format != GUI_CURSOR_BGRA8888 &&
                 info.format != GUI_CURSOR_RGBA8888)) return 0;
            uint64_t pixels = 0, bytes = 0;
            if (__builtin_mul_overflow(static_cast<uint64_t>(info.szer),
                    static_cast<uint64_t>(info.wys), &pixels) ||
                __builtin_mul_overflow(pixels, 4ULL, &bytes) || bytes > 16384ULL)
                return 0;
            uint32_t* copy = static_cast<uint32_t*>(kmalloc(bytes));
            if (!copy) return 0;
            bool ok = skopiuj_z_przestrzeni_uzytkownika(
                copy, reinterpret_cast<const void*>(info.piksele), bytes);
            if (ok) {
                GuardEkranu guard;
                ok = bws_gui_ustaw_kursor_custom(aktualny_pid, &info, copy);
            }
            kfree(copy);
            return ok ? 1ULL : 0ULL;
        }
        case BWS_SOCKET_CREATE: return socket_create(*proces, a1);
        case BWS_SOCKET_CONNECT: return socket_connect(*proces, a1, a2, a3);
        case BWS_SOCKET_SEND: return socket_send(*proces, a1, a2, a3, a4);
        case BWS_SOCKET_RECV: return socket_recv(*proces, a1, a2, a3, a4);
        case BWS_SOCKET_CLOSE: return socket_close(*proces, a1);
        case BWS_PROCESY_LISTA: return procesy_lista(*proces, a1, a2);
        case BWS_PROCES_ZABIJ: return proces_zabij(*proces, a1);
        case BWS_PROCESY_MIGAWKA: return procesy_migawka(*proces, a1, a2, a3,a4);
        case BWS_PROCES_ZAKONCZ: return proces_zakoncz_v2(*proces, a1, a2);
        case BWS_URZADZENIA_TELEMETRIA: return urzadzenia_telemetria(*proces, a1, a2, a3);
        case BWS_ZASOBNIK_STAN: return zasobnik_stan(*proces, a1, a2, a3);
        case BWS_ZASOBNIK_POLECENIE: return zasobnik_polecenie(*proces, a1, a2);
        case BWS_POWIADOMIENIA: return powiadomienia_bws(*proces, aktualny_pid, a1, a2, a3);
        case BWS_PROCESY_IO: return procesy_io(*proces, a1, a2, a3);
        case BWS_OKNO_PODRZEDNE_OTWORZ: return okno_podrzedne_otworz(*proces, a1, a2, a3, a4);
        case BWS_OKNO_PODRZEDNE_TRESC: return okno_podrzedne_tresc(*proces, a1, a2);
        case BWS_OTA_STATUS:
            return aktualizacja_bws_status(proces, a1);
        case BWS_OTA_POLECENIE:
            if((a1==BWS_OTA_CMD_SPRAWDZ||a1==BWS_OTA_CMD_POBIERZ||a1==BWS_OTA_CMD_INSTALUJ||a1==BWS_OTA_CMD_POTWIERDZ_ROZRUCH)&&zapis_uslugi_odrzucony(*proces))return BWS_OTA_BLAD_BRAK_UPRAWNIEN;
            return aktualizacja_bws_polecenie(proces, static_cast<uint32_t>(a1), a2);
        case BWS_BSF_CONFIG:
            if(a1==1&&zapis_uslugi_odrzucony(*proces))return 0;
            return bsf_config_request(proces,a1,a2,a3);
        case BWS_MOTYW_POBIERZ:
            return motyw_bws_pobierz(proces, a1);
        case BWS_MOTYW_POLECENIE:
            if((a1==MOTYW_CMD_USTAW||a1==MOTYW_CMD_ZATWIERDZ)&&zapis_uslugi_odrzucony(*proces))return 0;
            return motyw_bws_polecenie(proces, static_cast<uint32_t>(a1), a2, a3);
        case BWS_PULPIT_GOTOWY:
            return bws_potwierdz_pulpit_gotowy(*proces);
        case BWS_DIAGNOSTYKA_SYSTEMU:
            return diag_read_request(uint32_t(a1), a2, a3, a4, a1 >> 32);
        case BWS_HDA_DIAG:
            return bws_hda_diag(*proces, a1, a2, a3, a4);
        case BWS_HDA_TEST:
            return bws_hda_test(*proces, a1, a2, a3, a4);
        default: return UINT64_MAX;
    }
}

void bws_aktualizuj_ekran(uint32_t skala){
    work_x=work_y=0;work_w=grafika_pobierz_szerokosc();
    work_h=grafika_pobierz_wysokosc()-ui_skaluj(40,skala);if(work_h<1)work_h=1;
    monitor_scale=skala*10;
}
