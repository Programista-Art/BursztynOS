/*
 * 6-S.5a-GPU-NATIVE-PREP (WYLACZNIE kopia diagnostyczna virtio_gpu.cpp, galaz jadra): haki OBSERWACJI sladu GPU-SAFE.
 * Kazdy hak wylacznie zapisuje do g_diag6s5ag_dowod (definicja: diag6s5ag_kernel.inc). Zaden hak nie zmienia polecenia,
 * odpowiedzi, wyniku (GpuWynikKomendy), decyzji polityki backingu, wywolania PMM ani statusu urzadzenia; nie wstrzymuje
 * wykonania. Zapis tylko przy uzbrojeniu (od rozruchu do konca scenariusza GPU1); po rozbrojeniu haki sa puste.
 * Przepelnienie = licznik utraconych zdarzen/zakresow (host: dowod niekompletny), nigdy nadpisanie.
 *
 * 6-S.5a-GPU-NATIVE-FINAL (rekord wersja 2, GPU1-R): diag6s5ag_zakonczenie zapisuje RZECZYWISTE dane zakonczenia
 * controlq w chwili wejscia do virtio_gpu_finish_completion_locked (used_len, dlugosc deskryptora, kontrakt dlugosci,
 * zlecony typ / resource_id z bufora DMA polecenia, surowy naglowek odpowiedzi z bufora DMA); hak zdarzenia polecenia
 * przypisuje je swojemu zdarzeniu i kasuje (jedno zakonczenie = jedno zdarzenie). Kasowanie takze na poczatku
 * virtio_gpu_execute_locked: brak zakonczenia (timeout, uszkodzona kolejka, niewyslane) = brak danych, nigdy dane
 * poprzedniego polecenia. diag6s5ag_reset_odczyt otrzymuje wartosc JEDYNEGO odczytu statusu petli potwierdzenia.
 */
#include "narzedzia/fixtures/diag6s5a_g/diag6s5ag_wspolne.h"

namespace {
volatile Diag6s5aGZdarzenie* g_diag6s5ag_kursor_z = nullptr;

volatile Diag6s5aGZdarzenie* diag6s5ag_nowe(uint32_t rodzaj, uint32_t polecenie) {
    volatile Diag6s5aGDowod& D = g_diag6s5ag_dowod;
    if (!D.uzbrojony) return nullptr;
    const uint64_t i = D.liczba_zdarzen;
    if (i >= DIAG6S5AG_ZDARZEN) {
        D.przepelnienie_zdarzen = D.przepelnienie_zdarzen + 1;
        return nullptr;
    }
    volatile Diag6s5aGZdarzenie& z = D.z[i];
    z.seq = i + 1;
    z.rodzaj = rodzaj;
    z.polecenie = polecenie;
    z.a = 0;
    z.b = 0;
    z.c = 0;
    z.d = 0;
    z.e = 0;
    z.f = 0;
    z.g = 0;
    z.h = 0;
    z.i = 0;
    z.j = 0;
    D.liczba_zdarzen = i + 1;
    return &z;
}

/* Koalescencja tablicy frames (PA kolejnych stron) w zakresy; zwraca liczbe stron objetych zapisanymi zakresami. */
uint64_t diag6s5ag_zakresy(void* const* frames, size_t n, volatile Diag6s5aGZdarzenie* z) {
    volatile Diag6s5aGDowod& D = g_diag6s5ag_dowod;
    const uint64_t pierwszy = D.liczba_zakresow;
    uint64_t liczba = 0, strony = 0;
    for (size_t i = 0; frames && i < n; ++i) {
        const uint64_t pa = reinterpret_cast<uint64_t>(frames[i]);
        if (liczba) {
            volatile Diag6s5aGZakres& o = D.zk[pierwszy + liczba - 1];
            if (o.pa + o.strony * 4096ULL == pa) {
                o.strony = o.strony + 1;
                ++strony;
                continue;
            }
        }
        if (pierwszy + liczba >= DIAG6S5AG_ZAKRESOW) {
            D.przepelnienie_zakresow = D.przepelnienie_zakresow + 1;
            break;
        }
        D.zk[pierwszy + liczba].pa = pa;
        D.zk[pierwszy + liczba].strony = 1;
        ++liczba;
        ++strony;
    }
    D.liczba_zakresow = pierwszy + liczba;
    z->c = pierwszy;
    z->d = liczba;
    return strony;
}

void diag6s5ag_alokacja(void* va, void* const* frames, size_t strony) {
    volatile Diag6s5aGZdarzenie* z = diag6s5ag_nowe(ZD_ALOKACJA, 0);
    if (!z) return;
    z->a = reinterpret_cast<uint64_t>(va);
    z->b = strony;
    z->e = diag6s5ag_zakresy(frames, strony, z);
}

volatile Diag6s5aGZdarzenie* diag6s5ag_zwolnienie_przed(void* va, void* const* frames, size_t strony) {
    volatile Diag6s5aGZdarzenie* z = diag6s5ag_nowe(ZD_ZWOLNIENIE, 0);
    if (!z) return nullptr;
    z->a = reinterpret_cast<uint64_t>(va);
    z->b = strony;
    z->e = 2;   // w toku (zapis przed wywolaniem zwolnienia)
    (void)diag6s5ag_zakresy(frames, strony, z);
    return z;
}

void diag6s5ag_zwolnienie_wynik(volatile Diag6s5aGZdarzenie* z, bool w) {
    if (z) z->e = w ? 1 : 0;
}

void diag6s5ag_rozstrzygniecie(uint32_t resource_id, const void* vaddr, bool dostep_zakonczony, size_t strony, uint32_t miejsce) {
    volatile Diag6s5aGZdarzenie* z = diag6s5ag_nowe(ZD_ROZSTRZYGNIECIE, 0);
    if (!z) return;
    z->a = resource_id;
    z->b = reinterpret_cast<uint64_t>(vaddr);
    z->c = dostep_zakonczony ? 1 : 0;
    z->d = strony;
    z->e = miejsce;
}

uint32_t diag6s5ag_zasob_polecenia(const void* req, size_t len, uint64_t* prostokat) {
    const uint32_t t = static_cast<const VirtioGpuCtrlHdr*>(req)->type;
    *prostokat = 0;
    switch (t) {
        case VIRTIO_GPU_CMD_RESOURCE_CREATE_2D:
            return len >= sizeof(VirtioGpuResourceCreate2d) ? static_cast<const VirtioGpuResourceCreate2d*>(req)->resource_id : 0;
        case VIRTIO_GPU_CMD_SET_SCANOUT:
            if (len < sizeof(VirtioGpuSetScanout)) return 0;
            *prostokat = (static_cast<uint64_t>(static_cast<const VirtioGpuSetScanout*>(req)->r.width) << 32) |
                         static_cast<const VirtioGpuSetScanout*>(req)->r.height;
            return static_cast<const VirtioGpuSetScanout*>(req)->resource_id;
        case VIRTIO_GPU_CMD_TRANSFER_TO_HOST_2D:
            return len >= sizeof(VirtioGpuTransferToHost2d) ? static_cast<const VirtioGpuTransferToHost2d*>(req)->resource_id : 0;
        case VIRTIO_GPU_CMD_RESOURCE_FLUSH:
            return len >= sizeof(VirtioGpuResourceFlush) ? static_cast<const VirtioGpuResourceFlush*>(req)->resource_id : 0;
        case VIRTIO_GPU_CMD_RESOURCE_DETACH_BACKING:
            return len >= sizeof(VirtioGpuResourceDetachBacking) ?
                static_cast<const VirtioGpuResourceDetachBacking*>(req)->resource_id : 0;
        case VIRTIO_GPU_CMD_RESOURCE_UNREF:
            return len >= sizeof(VirtioGpuResourceUnref) ? static_cast<const VirtioGpuResourceUnref*>(req)->resource_id : 0;
        case VIRTIO_GPU_CMD_RESOURCE_ATTACH_BACKING:
            return len >= sizeof(VirtioGpuResourceAttachBacking) ?
                static_cast<const VirtioGpuResourceAttachBacking*>(req)->resource_id : 0;
        default:
            return 0;
    }
}

/* Poczatek virtio_gpu_execute_locked: zakonczenie poprzedniego lancucha (takze zebrane pozniej w reap) nie moze zostac
   przypisane biezacemu poleceniu. */
void diag6s5ag_zakonczenie_kasuj() {
    volatile Diag6s5aGDowod& D = g_diag6s5ag_dowod;
    if (!D.uzbrojony) return;
    D.p[G_ZAK_WAZNE] = 0;
}

/* Wejscie virtio_gpu_finish_completion_locked (przed walidacja dlugosci, przed kopia odpowiedzi): wartosci, na
   ktorych opiera sie decyzja produkcyjna. req / resp_dma = bufory DMA polecenia i odpowiedzi tego lancucha (naglowek
   24 B zawsze lezy w obszarze odpowiedzi; to, czy urzadzenie go zapisalo, wynika wylacznie z used_len). */
void diag6s5ag_zakonczenie(const void* req, size_t req_maks, const void* resp_dma, size_t resp_maks, uint32_t used_len,
                           size_t resp_len, bool dokladna, uint32_t oczekiwany_typ) {
    volatile Diag6s5aGDowod& D = g_diag6s5ag_dowod;
    if (!D.uzbrojony) return;
    uint64_t prostokat = 0;
    const uint32_t typ = req ? static_cast<const VirtioGpuCtrlHdr*>(req)->type : 0;
    const uint32_t rid = req ? diag6s5ag_zasob_polecenia(req, req_maks, &prostokat) : 0;
    const VirtioGpuCtrlHdr* o = static_cast<const VirtioGpuCtrlHdr*>(resp_dma);
    D.p[G_ZAK_DLUGOSC] = static_cast<uint64_t>(used_len) | (static_cast<uint64_t>(resp_len) << 32);
    D.p[G_ZAK_OCZEKIWANE] = static_cast<uint64_t>(oczekiwany_typ) | (dokladna ? DIAG6S5AG_ZAK_DOKLADNA : 0ULL) |
                            DIAG6S5AG_ZAK_OBSERWOWANE;
    D.p[G_ZAK_ZLECONE] = static_cast<uint64_t>(typ) | (static_cast<uint64_t>(rid) << 32);
    D.p[G_ZAK_ODP] = o ? (static_cast<uint64_t>(o->flags) | (static_cast<uint64_t>(o->type) << 32)) : 0ULL;
    D.p[G_ZAK_FENCE] = o ? o->fence_id : 0ULL;
    D.p[G_ODP_BUFOR] = resp_maks;
    D.p[G_ZAKONCZEN] = D.p[G_ZAKONCZEN] + 1;
    D.p[G_ZAK_WAZNE] = 1;
}

/* Przypisanie zakonczenia biezacego polecenia zdarzeniu z (z == nullptr: zdarzenie utracone - zakonczenie i tak
   kasowane). Brak zakonczenia: f..j = 0 (bez DIAG6S5AG_ZAK_OBSERWOWANE). */
void diag6s5ag_odpowiedz(volatile Diag6s5aGZdarzenie* z) {
    volatile Diag6s5aGDowod& D = g_diag6s5ag_dowod;
    if (!D.uzbrojony) return;
    if (z && D.p[G_ZAK_WAZNE] == 1) {
        z->f = D.p[G_ZAK_DLUGOSC];
        z->g = D.p[G_ZAK_OCZEKIWANE];
        z->h = D.p[G_ZAK_ZLECONE];
        z->i = D.p[G_ZAK_ODP];
        z->j = D.p[G_ZAK_FENCE];
    }
    D.p[G_ZAK_WAZNE] = 0;
}

/* controlq bez fence: b = 1 ok / 0 porazka; e = GpuWynikKomendy (0 NIE_WYSLANA .. 3 NIEROZSTRZYGNIETA). */
void diag6s5ag_komenda(const void* req, size_t req_len, bool ok, const void* resp, uint8_t wynik) {
    if (!req || req_len < sizeof(VirtioGpuCtrlHdr)) return;
    volatile Diag6s5aGZdarzenie* z = diag6s5ag_nowe(ZD_KOMENDA, static_cast<const VirtioGpuCtrlHdr*>(req)->type);
    diag6s5ag_odpowiedz(z);
    if (!z) return;
    uint64_t prostokat = 0;
    z->a = diag6s5ag_zasob_polecenia(req, req_len, &prostokat);
    z->b = ok ? 1 : 0;
    z->c = resp ? static_cast<const VirtioGpuCtrlHdr*>(resp)->type : 0;
    z->d = prostokat;
    z->e = wynik;
}

/* controlq ZAJETA przed wyslaniem (send_command_locked): polecenie nie trafilo do avail ring. */
void diag6s5ag_komenda_niewyslana(const void* req, size_t req_len) {
    if (!req || req_len < sizeof(VirtioGpuCtrlHdr)) return;
    volatile Diag6s5aGZdarzenie* z = diag6s5ag_nowe(ZD_KOMENDA, static_cast<const VirtioGpuCtrlHdr*>(req)->type);
    diag6s5ag_odpowiedz(nullptr);   // lancuch nie wyslany: zakonczenie (np. zebrane w reap) nie nalezy do tego polecenia
    if (!z) return;
    uint64_t prostokat = 0;
    z->a = diag6s5ag_zasob_polecenia(req, req_len, &prostokat);
    z->b = 0;
    z->d = prostokat;
    z->e = 0;   // NIE_WYSLANA
}

void diag6s5ag_backing(uint32_t typ, uint32_t resource_id, uint64_t fence, const VirtioGpuCtrlHdr& resp,
                       uint8_t przed, uint8_t po) {
    volatile Diag6s5aGZdarzenie* z = diag6s5ag_nowe(ZD_BACKING, typ);
    diag6s5ag_odpowiedz(z);
    if (!z) return;
    z->a = resource_id;
    z->b = fence;
    z->c = static_cast<uint64_t>(resp.flags) | (static_cast<uint64_t>(resp.type) << 32);
    z->d = resp.fence_id;
    z->e = static_cast<uint64_t>(przed) | (static_cast<uint64_t>(po) << 8);
}

void diag6s5ag_kursor_zlecone(const void* command, uint32_t size) {
    g_diag6s5ag_kursor_z = nullptr;
    if (!command || size < sizeof(VirtioGpuCtrlHdr)) return;
    const uint32_t t = static_cast<const VirtioGpuCtrlHdr*>(command)->type;
    volatile Diag6s5aGZdarzenie* z = diag6s5ag_nowe(ZD_KURSOR, t);
    if (!z) return;
    if (t == VIRTIO_GPU_CMD_UPDATE_CURSOR && size >= sizeof(VirtioGpuUpdateCursor))
        z->a = static_cast<const VirtioGpuUpdateCursor*>(command)->resource_id;
    z->b = 2;   // w avail ring, zwrot deskryptora nieobserwowany
    g_diag6s5ag_kursor_z = z;
}

void diag6s5ag_kursor_wynik(bool zwrocony) {
    if (g_diag6s5ag_kursor_z) g_diag6s5ag_kursor_z->b = zwrocony ? 1 : 0;
    g_diag6s5ag_kursor_z = nullptr;
}

/* virtio_gpu_reset: zadanie resetu (zapis statusu) - liczniki odczytow petli potwierdzenia od zera. */
void diag6s5ag_reset_zadanie(uint64_t dev, uint64_t status) {
    volatile Diag6s5aGDowod& D = g_diag6s5ag_dowod;
    if (!D.uzbrojony) return;
    D.p[G_RESET_ODCZYTY] = 0;
    D.p[G_RESET_OSTATNI] = 0;
    volatile Diag6s5aGZdarzenie* z = diag6s5ag_nowe(ZD_RESET_ZADANIE, 0);
    if (!z) return;
    z->a = dev;
    z->b = status;
}

/* Kazdy odczyt statusu petli potwierdzenia: wartosc TEGO odczytu (jedynego, ktory steruje decyzja). */
void diag6s5ag_reset_odczyt(uint64_t status) {
    volatile Diag6s5aGDowod& D = g_diag6s5ag_dowod;
    if (!D.uzbrojony) return;
    D.p[G_RESET_ODCZYTY] = D.p[G_RESET_ODCZYTY] + 1;
    D.p[G_RESET_OSTATNI] = status;
}

/* Galaz potwierdzenia: status = wartosc odczytu, ktory te galaz wybral. */
void diag6s5ag_reset_potwierdzony(uint64_t status, uint64_t pozostalo) {
    volatile Diag6s5aGDowod& D = g_diag6s5ag_dowod;
    volatile Diag6s5aGZdarzenie* z = diag6s5ag_nowe(ZD_RESET_POTWIERDZONY, 0);
    if (!z) return;
    z->a = status;
    z->b = pozostalo;
    z->c = D.p[G_RESET_ODCZYTY];
    z->e = 1;
}

void diag6s5ag_reset_niepotwierdzony() {
    volatile Diag6s5aGDowod& D = g_diag6s5ag_dowod;
    volatile Diag6s5aGZdarzenie* z = diag6s5ag_nowe(ZD_RESET_NIEPOTWIERDZONY, 0);
    if (!z) return;
    z->a = D.p[G_RESET_OSTATNI];
    z->c = D.p[G_RESET_ODCZYTY];
    z->e = D.p[G_RESET_ODCZYTY] ? 1 : 0;
}
}  // namespace
