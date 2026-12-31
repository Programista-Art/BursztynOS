#pragma once
// Tozsamosc dysku docelowego i budowa plikow rozruchowych instalatora: kontrole tylko do odczytu, wspolne dla jadra
// (jadro/gui/instalator.cpp) i testow hosta. Opis: docs/brb/bursztyn-installer-capacity.md.
#include "jadro/fs/storage_format.h"

namespace InstalacjaCel {

// Stan dysku pokazany w podgladzie. Potwierdzenie i ostatnia kontrola przed pierwszym zapisem porownuja cala strukture.
struct Tozsamosc {
    const Storage::Device* urzadzenie;
    uint32_t id, sektor, sektor_fizyczny, odcisk;
    uint64_t sektory;
    BlockDeviceType typ;
    bool zapis;
    char model[41], serial[21];
    uint64_t esp_start, esp_sektory, bsp_start, bsp_sektory;
    bool znana;
};

// CRC-32 pierwszych i ostatnich 34 sektorow (MBR, obie kopie GPT): odroznia dyski o tym samym modelu i rozmiarze.
inline bool odcisk_dysku(Storage::Device* d, uint32_t* out) {
    if (!d || d->sectors < 68 || !out) return false;
    Storage::Partition all{d, 0, d->sectors};
    uint8_t b[512];
    uint32_t c = 0;
    for (unsigned i = 0; i < 68; ++i) {
        const uint64_t lba = i < 34 ? i : d->sectors - 68 + i;
        if (!Storage::read(all, lba, 1, b)) return false;
        c = (c << 1) | (c >> 31);
        c ^= Storage::crc32(b, 512);
    }
    *out = c;
    return true;
}

// Swiezy odczyt tozsamosci; wolajacy wykonuje wczesniej revalidate(). Uklad partycji liczony jest od nowa.
inline bool odczytaj(Storage::Device* d, uint32_t id, Tozsamosc* t) {
    if (!d || !t) return false;
    *t = Tozsamosc{};
    Storage::Layout l{};
    if (!Storage::plan(d, &l) || !odcisk_dysku(d, &t->odcisk)) return false;
    t->urzadzenie = d; t->id = id;
    t->sektory = d->total_sectors; t->sektor = d->logical_sector_size; t->sektor_fizyczny = d->physical_sector_size;
    t->typ = d->device_type; t->zapis = d->can_write();
    for (unsigned i = 0; i + 1 < sizeof(t->model); ++i) t->model[i] = d->model[i];
    for (unsigned i = 0; i + 1 < sizeof(t->serial); ++i) t->serial[i] = d->serial[i];
    t->esp_start = l.esp.start; t->esp_sektory = l.esp.count; t->bsp_start = l.bsp.start; t->bsp_sektory = l.bsp.count;
    t->znana = true;
    return true;
}

// nullptr = ten sam dysk i ta sama geometria; inaczej polski opis pierwszej roznicy.
inline const char* roznica(const Tozsamosc& a, const Tozsamosc& b) {
    if (!a.znana || !b.znana) return "nie można odczytać tożsamości dysku";
    if (a.urzadzenie != b.urzadzenie || a.id != b.id || a.typ != b.typ) return "pod wybraną pozycją jest inne urządzenie";
    for (unsigned i = 0; i < sizeof(a.model); ++i) if (a.model[i] != b.model[i]) return "zmienił się model dysku";
    for (unsigned i = 0; i < sizeof(a.serial); ++i) if (a.serial[i] != b.serial[i]) return "zmienił się numer seryjny dysku";
    if (a.sektory != b.sektory) return "zmienił się rozmiar dysku";
    if (a.sektor != b.sektor || a.sektor_fizyczny != b.sektor_fizyczny) return "zmienił się rozmiar sektora dysku";
    if (a.zapis != b.zapis) return "zmieniła się możliwość zapisu na dysku";
    if (a.esp_start != b.esp_start || a.esp_sektory != b.esp_sektory || a.bsp_start != b.bsp_start ||
        a.bsp_sektory != b.bsp_sektory) return "zmienił się planowany układ partycji";
    if (a.odcisk != b.odcisk) return "zmieniła się tablica partycji dysku";
    return nullptr;
}

// --- pliki rozruchowe (moduly installer.brb i installer.kernel) ---
// Nie maja wlasnej sumy kontrolnej: sprawdzana jest cala budowa, wiec wykrywane jest uciecie i uszkodzenie naglowkow.
inline uint64_t le(const uint8_t* p, unsigned n) {
    uint64_t v = 0;
    for (unsigned i = 0; i < n; ++i) v |= uint64_t(p[i]) << (8 * i);
    return v;
}
// `w_pamieci`: ile poczatkowych bajtow pliku jest pod f.data; tablica segmentow musi sie w nich miescic.
inline bool elf_poprawny(const Storage::BootFile& f, uint64_t w_pamieci = UINT64_MAX) {
    const uint8_t* p = f.data;
    if (!p || f.size <= 64 || w_pamieci < 64 || !Storage::equal(p, "\177ELF", 4) || p[5] != 1 || (p[4] != 1 && p[4] != 2)) return false;
    const bool e64 = p[4] == 2;
    const uint64_t phoff = e64 ? le(p + 32, 8) : le(p + 28, 4);
    const uint64_t wpis = le(p + (e64 ? 54 : 42), 2), liczba = le(p + (e64 ? 56 : 44), 2);
    if (wpis != (e64 ? 56u : 32u) || !liczba || phoff > f.size || liczba * wpis > f.size - phoff || phoff + liczba * wpis > w_pamieci) return false;
    bool ladowany = false;
    for (uint64_t i = 0; i < liczba; ++i) {
        const uint8_t* h = p + phoff + i * wpis;
        const uint64_t off = e64 ? le(h + 8, 8) : le(h + 4, 4), dl = e64 ? le(h + 32, 8) : le(h + 16, 4);
        if (off > f.size || dl > f.size - off) return false;
        ladowany |= le(h, 4) == 1 && dl;
    }
    return ladowany;
}
inline bool efi_poprawny(const Storage::BootFile& f) {
    const uint8_t* p = f.data;
    if (!p || f.size <= 512 || p[0] != 'M' || p[1] != 'Z') return false;
    const uint64_t pe = le(p + 60, 4);
    if (pe < 64 || pe > f.size - 24 || !Storage::equal(p + pe, "PE\0\0", 4) || le(p + pe + 4, 2) != 0x8664) return false;
    const uint64_t liczba = le(p + pe + 6, 2), tab = pe + 24 + le(p + pe + 20, 2);
    if (!liczba || tab > f.size || liczba * 40 > f.size - tab) return false;
    for (uint64_t i = 0; i < liczba; ++i) {
        const uint8_t* s = p + tab + i * 40;
        const uint64_t dl = le(s + 16, 4), off = le(s + 20, 4);
        if (dl && (off > f.size || dl > f.size - off)) return false;
    }
    return true;
}

}  // namespace InstalacjaCel
