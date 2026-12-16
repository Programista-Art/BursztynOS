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
//
// 6-S.5a-GPU-MODESET-R: opcjonalny model ISTNIENIA zasobow (model_zasobow=true, wlaczany przed virtio_gpu_init).
// Semantyka wg QEMU hw/display/virtio-gpu.c (virtio_gpu_find_resource; ODWZOROWANIE ZRODLA, nie obserwacja natywna):
// CREATE_2D id=0 albo istniejacego -> ERR_INVALID_RESOURCE_ID bez skutku; ATTACH/DETACH/UNREF/SET_SCANOUT(id!=0)/
// TRANSFER/FLUSH nieistniejacego -> ERR_INVALID_RESOURCE_ID bez skutku; ATTACH do zasobu z backingiem -> ERR_UNSPEC;
// UNREF usuwa zasob i jego backing; potwierdzony reset usuwa wszystkie zasoby. Bez model_zasobow zachowanie
// wyroczni jest dokladnie takie jak w GPU-SAFE (istniejace przypadki niezmienione).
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

enum class GpuStanZasobu : uint8_t { UTWORZONY, USUNIETY };   // brak wpisu = nigdy nieutworzony

struct GpuWyroczniaBackingu {
    std::map<uint32_t, std::set<uint64_t>> przylaczone;   // zasob -> strony (PA) przylaczone w urzadzeniu
    std::set<uint64_t> zwolnione;                          // strony zwolnione przez sterownik (do PMM)
    std::vector<GpuRegulaUrzadzenia> reguly;
    std::vector<std::string> naruszenia;
    uint32_t zwolnien_backingu = 0, wykonanych_attach = 0, wykonanych_detach = 0, resetow = 0;
    bool aktywna = false;
    // GPU-MODESET-R: model istnienia zasobow (tylko gdy model_zasobow).
    bool model_zasobow = false;
    std::map<uint32_t, GpuStanZasobu> zasoby;              // stan po stronie urzadzenia
    std::set<uint32_t> bez_odpowiedzi;                     // zasoby, ktorych komenda wykonala sie bez odpowiedzi
    uint32_t scanout_zasob = 0;                            // zasob ostatniego udanego SET_SCANOUT
    uint32_t attach_nieistniejacy = 0, komend_nieistniejacy = 0, create_istniejacego = 0, utworzonych = 0, usunietych = 0;
    std::vector<std::string> slad;                         // typ(zasob)=wynik w kolejnosci wykonania

    const char* stan_zasobu(uint32_t z) const {
        auto it = zasoby.find(z);
        if (it == zasoby.end()) return "NIGDY-NIEUTWORZONY";
        if (it->second == GpuStanZasobu::USUNIETY) return "USUNIETY";
        if (bez_odpowiedzi.count(z)) return "NIEOKRESLONY-DLA-STEROWNIKA";
        auto p = przylaczone.find(z);
        return (p != przylaczone.end() && !p->second.empty()) ? "UTWORZONY-PRZYLACZONY" : "UTWORZONY";
    }
    bool istnieje(uint32_t z) const { auto it = zasoby.find(z); return it != zasoby.end() && it->second == GpuStanZasobu::UTWORZONY; }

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

    static uint32_t pole32(const void* req, uint32_t len, uint32_t off) {
        uint32_t v = 0;
        if (len >= off + 4) __builtin_memcpy(&v, static_cast<const uint8_t*>(req) + off, 4);
        return v;
    }
    // Zasob, ktorego dotyczy komenda (uklad struktur VirtIO: SET_SCANOUT +44, FLUSH +40, TRANSFER +48, reszta +24).
    static uint32_t zasob_docelowy(uint32_t typ, const void* req, uint32_t len) {
        if (typ == 0x0103) return pole32(req, len, 44);
        if (typ == 0x0104) return pole32(req, len, 40);
        if (typ == 0x0105) return pole32(req, len, 48);
        return zasob_komendy(req, len);
    }
    void zapisz_slad(uint32_t typ, uint32_t z, const char* w) {
        static const char* n[] = {"?", "CREATE", "UNREF", "SET_SCANOUT", "FLUSH", "TRANSFER", "ATTACH", "DETACH"};
        char b[64]; std::snprintf(b, sizeof b, "%s(%u)=%s", (typ >= 0x101 && typ <= 0x107) ? n[typ - 0x100] : "INNA", z, w);
        slad.push_back(b);
    }
    // GPU-MODESET-R: skutek istnienia zasobu; zwraca typ odpowiedzi bledu urzadzenia albo 0 (komenda wykonywalna).
    uint32_t sprawdz_zasob(uint32_t typ, const void* req, uint32_t len) {
        if (!aktywna || !model_zasobow || typ < 0x0101 || typ > 0x0107) return 0;
        const uint32_t z = zasob_docelowy(typ, req, len);
        if (typ == 0x0101) {
            if (z == 0 || istnieje(z)) { ++create_istniejacego; zapisz_slad(typ, z, "ERR_INVALID_RESOURCE_ID"); return 0x1203; }
            zasoby[z] = GpuStanZasobu::UTWORZONY; bez_odpowiedzi.erase(z); ++utworzonych; zapisz_slad(typ, z, "OK");
            return 0;
        }
        if (typ == 0x0103 && z == 0) { scanout_zasob = 0; zapisz_slad(typ, z, "OK"); return 0; }   // wylaczenie scanoutu
        if (!istnieje(z)) {
            if (typ == 0x0106) ++attach_nieistniejacy;
            ++komend_nieistniejacy;
            char b[96]; std::snprintf(b, sizeof b, "komenda 0x%x do nieistniejacego zasobu %u (%s)", typ, z, stan_zasobu(z));
            if (typ == 0x0106) naruszenia.push_back(b);   // ATTACH bez udanego CREATE tej tozsamosci
            zapisz_slad(typ, z, "ERR_INVALID_RESOURCE_ID");
            return 0x1203;
        }
        if (typ == 0x0106 && przylaczone.count(z) && !przylaczone[z].empty()) { zapisz_slad(typ, z, "ERR_UNSPEC"); return 0x1200; }
        if (typ == 0x0102) { zasoby[z] = GpuStanZasobu::USUNIETY; ++usunietych; }
        if (typ == 0x0103) scanout_zasob = z;
        zapisz_slad(typ, z, "OK");
        return 0;
    }
    void oznacz_bez_odpowiedzi(uint32_t typ, const void* req, uint32_t len) {
        if (aktywna && model_zasobow) bez_odpowiedzi.insert(zasob_docelowy(typ, req, len));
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

    void reset_urzadzenia() {
        if (aktywna) {
            przylaczone.clear(); ++resetow;
            for (auto& kv : zasoby) kv.second = GpuStanZasobu::USUNIETY;   // GPU-MODESET-R: reset usuwa wszystkie zasoby
            bez_odpowiedzi.clear();
            scanout_zasob = 0;
        }
    }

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
