/*
 * BRB - produkcyjny obraz PE32+ (brb-x64.efi) wykonywany w procesie testu hosta.
 *
 * Testy hosta kompiluja zrodla BRB innymi flagami i lacza je do ELF, wiec nie widza bledow powstalych dopiero przy
 * budowie obrazu EFI. Tutaj plik .efi jest ladowany tak, jak robi to firmware (sekcje, relokacje DIR64, ochrona stron),
 * a test wywoluje jego wlasne funkcje. Adresy daje "nm -C" wariantu z symbolami, laczonego z tych samych obiektow.
 */
#ifndef BRB_OBRAZ_EFI_H
#define BRB_OBRAZ_EFI_H

#include <stdint.h>
#include <sys/mman.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

class ObrazEfi {
public:
    std::string blad;

    bool wczytaj(const std::string& plik, const std::string& symbole) {
        std::ifstream f(plik, std::ios::binary);
        const std::vector<uint8_t> d{std::istreambuf_iterator<char>(f), {}};
        if (d.size() < 512 || d[0] != 'M' || d[1] != 'Z') return odmow("to nie jest plik PE: " + plik);
        const uint32_t pe = u32(d, 0x3C), opc = pe + 24;
        const uint16_t sekcje = u16(d, pe + 6), rozm_opc = u16(d, pe + 20);
        if (u32(d, pe) != 0x4550 || u16(d, opc) != 0x20B) return odmow("to nie jest PE32+");
        const uint64_t baza = u64(d, opc + 24);
        rozmiar_ = u32(d, opc + 56);
        void* m = mmap(nullptr, rozmiar_, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (m == MAP_FAILED) return odmow("mmap");
        p_ = static_cast<uint8_t*>(m);
        std::memcpy(p_, d.data(), u32(d, opc + 60));
        for (uint32_t i = 0; i < sekcje; ++i) {
            const uint32_t s = opc + rozm_opc + 40 * i, wirt = u32(d, s + 8), rva = u32(d, s + 12), sur = u32(d, s + 16), poz = u32(d, s + 20);
            const uint32_t n = sur < wirt ? sur : wirt;
            if (uint64_t(rva) + wirt > rozmiar_ || uint64_t(poz) + n > d.size()) return odmow("sekcja poza obrazem");
            std::memcpy(p_ + rva, d.data() + poz, n);
        }
        const uint64_t roznica = reinterpret_cast<uintptr_t>(p_) - baza;
        const uint32_t rel = u32(d, opc + 112 + 5 * 8), rel_n = u32(d, opc + 112 + 5 * 8 + 4);
        for (uint32_t a = rel; a + 8 <= rel + rel_n;) {
            uint32_t strona, blok;
            std::memcpy(&strona, p_ + a, 4);
            std::memcpy(&blok, p_ + a + 4, 4);
            if (blok < 8) return odmow("blok relokacji");
            for (uint32_t i = a + 8; i + 2 <= a + blok; i += 2) {
                uint16_t w;
                std::memcpy(&w, p_ + i, 2);
                if (w >> 12 == 0) continue;
                if (w >> 12 != 10) return odmow("typ relokacji");
                uint64_t v;
                std::memcpy(&v, p_ + strona + (w & 0xFFF), 8);
                v += roznica;
                std::memcpy(p_ + strona + (w & 0xFFF), &v, 8);
            }
            a += blok;
        }
        for (uint32_t i = 0; i < sekcje; ++i) {
            const uint32_t s = opc + rozm_opc + 40 * i, wirt = u32(d, s + 8), rva = u32(d, s + 12), cechy = u32(d, s + 36);
            const int prot = PROT_READ | (cechy & 0x20000000 ? PROT_EXEC : 0) | (cechy & 0x80000000 ? PROT_WRITE : 0);
            if (wirt && mprotect(p_ + rva, (wirt + 4095u) & ~4095u, prot)) return odmow("mprotect");
        }
        std::ifstream sy(symbole);
        for (std::string l; std::getline(sy, l);) {
            if (l.size() < 20 || l[16] != ' ') continue;
            const uint64_t va = std::strtoull(l.c_str(), nullptr, 16);
            const std::string nazwa = l.substr(19);
            ++ile_[nazwa];
            rva_[nazwa] = va - baza;
        }
        return true;
    }
    // Funkcja obrazu o podanej, jednoznacznej nazwie (bez zgadywania przy braku lub powtorzeniu).
    template <typename F>
    bool funkcja(const char* nazwa, F* wynik) {
        const auto i = ile_.find(nazwa);
        if (i == ile_.end() || i->second != 1 || rva_[nazwa] >= rozmiar_) return odmow(std::string("brak symbolu: ") + nazwa);
        const uintptr_t a = reinterpret_cast<uintptr_t>(p_) + rva_[nazwa];
        static_assert(sizeof(F) == sizeof(a), "wskaznik na funkcje");
        std::memcpy(wynik, &a, sizeof a);
        return true;
    }

private:
    uint8_t* p_ = nullptr;
    uint64_t rozmiar_ = 0;
    std::map<std::string, int> ile_;
    std::map<std::string, uint64_t> rva_;

    bool odmow(const std::string& s) { blad = s; return false; }
    template <typename T>
    static T pole(const std::vector<uint8_t>& d, size_t i) { T v{}; if (i + sizeof v <= d.size()) std::memcpy(&v, d.data() + i, sizeof v); return v; }
    static uint16_t u16(const std::vector<uint8_t>& d, size_t i) { return pole<uint16_t>(d, i); }
    static uint32_t u32(const std::vector<uint8_t>& d, size_t i) { return pole<uint32_t>(d, i); }
    static uint64_t u64(const std::vector<uint8_t>& d, size_t i) { return pole<uint64_t>(d, i); }
};

#endif
