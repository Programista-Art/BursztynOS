// 6-S.5a-GPU-SAFE: niezalezna wyrocznia wlasnosci backingu VirtIO-GPU po stronie SYMULOWANEGO urzadzenia.
//
// Model urzadzenia (nie sterownika): ktore strony goscia sa przylaczone do ktorego zasobu, ktore komendy czekaja
// w kolejce niewykonane (moga przylaczyc strony pozniej) oraz ktore strony sterownik juz zwolnil. Wyrocznia rozroznia
// ZAKONCZENIE KOMENDY widziane przez sterownik (odpowiedz w used ring) od RZECZYWISTEJ zdolnosci urzadzenia do dostepu
// do pamieci: komenda moze zostac wykonana bez odpowiedzi, odrzucona po czesciowym wykonaniu albo wykonana pozniej.
// Naruszenie = zwolnienie strony, do ktorej urzadzenie ma (lub moze uzyskac) dostep; dostep urzadzenia do strony juz
// zwolnionej (opozniona komenda). Wyrocznia nie korzysta z pol sterownika.
//
// Semantyka modelu urzadzenia (QEMU hw/display/virtio-gpu.c, v8.2/master): ATTACH przylacza wszystkie wpisy albo nic;
// DETACH/UNREF odlaczaja backing zasobu; potwierdzony reset (status 0) usuwa wszystkie zasoby i przylaczenia; odpowiedz
// na komende z VIRTIO_GPU_FLAG_FENCE kopiuje flage FENCE, fence_id i ctx_id. Odstepstwa (np. ODRZUC_PO_WYKONANIU =
// czesciowe przylaczenie, ktorego specyfikacja nie wyklucza) sa jawnymi regulami testu.
#pragma once
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

enum class GpuAkcjaUrzadzenia : uint8_t {
    OK,                      // wykonaj, odpowiedz oczekiwanym typem (fence odbity, jesli zadany)
    ODRZUC,                  // NIE wykonuj, odpowiedz ERR_INVALID_PARAMETER (ostateczne odrzucenie)
    ODRZUC_PO_WYKONANIU,     // wykonaj (np. przylacz), mimo to odpowiedz ERR_UNSPEC (spec. nie wyklucza)
    WYKONAJ_BEZ_ODPOWIEDZI,  // wykonaj, nigdy nie publikuj wpisu used (timeout po stronie sterownika)
    WSTRZYMAJ,               // nie wykonuj i nie odpowiadaj; komenda zostaje w kolejce (moze wykonac sie pozniej)
    BEZ_FENCE,               // wykonaj, odpowiedz OK bez odbicia flagi FENCE / fence_id
    ZNIEKSZTALCONA,          // wykonaj albo nie (pole wykonaj), odpowiedz ze znieksztalcona dlugoscia
    NIEOCZEKIWANA,           // wykonaj albo nie, odpowiedz innym typem OK (OK_DISPLAY_INFO)
    OBCE_ID,                 // wykonaj albo nie, wpis used z cudzym identyfikatorem lancucha (nieaktualne zakonczenie)
    NIEAKTUALNY_FENCE,       // wykonaj albo nie, odpowiedz OK z FENCE, lecz fence_id wczesniejszego polecenia
};

struct GpuRegulaUrzadzenia {
    uint32_t typ = 0;           // typ komendy (VIRTIO_GPU_CMD_*)
    uint32_t zasob = 0;         // 0 = dowolny zasob
    GpuAkcjaUrzadzenia akcja = GpuAkcjaUrzadzenia::OK;
    bool wykonaj = false;       // dla ZNIEKSZTALCONA / NIEOCZEKIWANA / OBCE_ID
    uint32_t pozostalo = 1;     // ile dopasowan zuzywa regula
};

struct GpuWyroczniaBackingu {
    std::map<uint32_t, std::set<uint64_t>> przylaczone;   // zasob -> strony (PA) przylaczone w urzadzeniu
    std::set<uint64_t> zwolnione;                          // strony zwolnione przez sterownik (do PMM)
    std::vector<GpuRegulaUrzadzenia> reguly;
    std::vector<std::string> naruszenia;
    uint32_t zwolnien_backingu = 0, wykonanych_attach = 0, wykonanych_detach = 0, resetow = 0;
    bool aktywna = false;

    void wyczysc() { *this = GpuWyroczniaBackingu{}; }
    void dodaj(GpuRegulaUrzadzenia r) { reguly.push_back(r); }

    GpuAkcjaUrzadzenia akcja(uint32_t typ, uint32_t zasob, bool* wykonaj) {
        *wykonaj = true;
        for (auto it = reguly.begin(); it != reguly.end(); ++it) {
            if (it->typ != typ || (it->zasob && it->zasob != zasob)) continue;
            const GpuAkcjaUrzadzenia a = it->akcja;
            if (a == GpuAkcjaUrzadzenia::ODRZUC || a == GpuAkcjaUrzadzenia::WSTRZYMAJ) *wykonaj = false;
            else if (a == GpuAkcjaUrzadzenia::ZNIEKSZTALCONA || a == GpuAkcjaUrzadzenia::NIEOCZEKIWANA ||
                     a == GpuAkcjaUrzadzenia::OBCE_ID || a == GpuAkcjaUrzadzenia::NIEAKTUALNY_FENCE) *wykonaj = it->wykonaj;
            if (--it->pozostalo == 0) reguly.erase(it);
            return a;
        }
        return GpuAkcjaUrzadzenia::OK;
    }

    static uint32_t zasob_komendy(const void* req, uint32_t len) {
        if (len < 28) return 0;
        uint32_t z = 0;
        __builtin_memcpy(&z, static_cast<const uint8_t*>(req) + 24, 4);
        return z;
    }

    // Strony z wpisow ATTACH (addr, length) - strony 4 KiB.
    static std::set<uint64_t> strony_attach(const void* req, uint32_t len) {
        std::set<uint64_t> s;
        if (len < 32) return s;
        uint32_t n = 0;
        __builtin_memcpy(&n, static_cast<const uint8_t*>(req) + 28, 4);
        for (uint32_t i = 0; i < n && 32ULL + (i + 1ULL) * 16ULL <= len; ++i) {
            uint64_t a = 0; uint32_t l = 0;
            __builtin_memcpy(&a, static_cast<const uint8_t*>(req) + 32 + i * 16, 8);
            __builtin_memcpy(&l, static_cast<const uint8_t*>(req) + 40 + i * 16, 4);
            for (uint64_t p = a & ~0xFFFULL; p < a + l; p += 4096) s.insert(p);
        }
        return s;
    }

    // Wykonanie komendy w urzadzeniu (rzeczywisty skutek dla dostepu do pamieci).
    void wykonaj(uint32_t typ, const void* req, uint32_t len) {
        if (!aktywna) return;
        const uint32_t z = zasob_komendy(req, len);
        if (typ == 0x0106) {   // RESOURCE_ATTACH_BACKING (wszystkie wpisy albo nic)
            const auto s = strony_attach(req, len);
            for (uint64_t p : s)
                if (zwolnione.count(p)) naruszenia.push_back("urzadzenie przylacza strone juz zwolniona (opozniona komenda)");
            if (przylaczone[z].empty()) przylaczone[z] = s;
            ++wykonanych_attach;
        } else if (typ == 0x0107 || typ == 0x0102) {   // DETACH_BACKING / RESOURCE_UNREF
            przylaczone.erase(z);
            if (typ == 0x0107) ++wykonanych_detach;
        }
    }

    void reset_urzadzenia() { if (aktywna) { przylaczone.clear(); ++resetow; } }

    bool dostepna(uint64_t pa) const {
        for (const auto& kv : przylaczone) if (kv.second.count(pa)) return true;
        return false;
    }

    // Sprawdzenie w chwili fizycznego zwolnienia backingu: strony przylaczone albo objete komenda czekajaca w kolejce.
    void przy_zwolnieniu(const std::vector<uint64_t>& strony, const std::vector<std::set<uint64_t>>& oczekujace) {
        if (!aktywna) return;
        ++zwolnien_backingu;
        for (uint64_t p : strony) {
            if (dostepna(p)) {
                char b[128]; std::snprintf(b, sizeof b, "zwolnienie strony 0x%llx przylaczonej w urzadzeniu",
                                           static_cast<unsigned long long>(p));
                naruszenia.push_back(b);
            }
            for (const auto& s : oczekujace)
                if (s.count(p)) naruszenia.push_back("zwolnienie strony objetej niewykonana komenda ATTACH w kolejce");
            zwolnione.insert(p);
        }
    }

    void wypisz() const {
        for (size_t i = 0; i < naruszenia.size() && i < 4; ++i)
            std::printf("  [WYROCZNIA] NARUSZENIE: %s\n", naruszenia[i].c_str());
        if (!naruszenia.empty())
            std::printf("  [WYROCZNIA] NARUSZEN LACZNIE: %zu (zwolnien backingu=%u, wykonanych ATTACH=%u, DETACH=%u)\n",
                        naruszenia.size(), zwolnien_backingu, wykonanych_attach, wykonanych_detach);
    }
};
