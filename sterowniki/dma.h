#pragma once
#include <stddef.h>
#include <stdint.h>

/*
 * VIRTIO-R: kontrakt stanu deskryptora DMA. STALE IDENTITY IS NOT RELEASE AUTHORITY.
 *   PUSTY             - deskryptor bez zasobu (wszystkie pola zerowe); moze przyjac alokacje.
 *   ZYWY              - wylacznie z dma_allocate: jedyny stan z prawem zwolnienia (PMM).
 *   ZWOLNIONY         - PMM potwierdzil zwolnienie; tozsamosc WYMAZANA (stara kopia nie ma czego zwolnic); moze przyjac
 *                       alokacje.
 *   ZATRZYMANY        - PMM nie przyjal zakresu (ZACHOWANA): VA/PA/rozmiar/strony ZACHOWANE, zasob terminalny.
 *   NIEROZSTRZYGNIETY - wynik bez dowodu wlasnosci (PMM_NIEGOTOWY, ODMOWA_STRAZNIKA, nieznany): tozsamosc zachowana,
 *                       zasob terminalny.
 *   ANOMALIA          - zakres nie byl zajetym zakresem zarzadzanym: VA i strony wymazane (brak dostepu), PA i rozmiar
 *                       zostaja WYLACZNIE diagnostycznie; zasob terminalny.
 * Stan terminalny nie przyjmuje alokacji i nie wywoluje PMM ponownie (zwraca zapamietany wynik) - zmiana warunkow PMM
 * nie czyni go ponownie uzywalnym. Tozsamosc diagnostyczna nie daje prawa dostepu, mapowania ani zwolnienia.
 * Deskryptor odtworzony z pol (stan != ZYWY) nie ma prawa zwolnienia. Prawo zwolnienia jest zwiazane z ADRESEM
 * deskryptora (pole wlasciciel == this, ustawiane przez dma_allocate): bajtowa kopia deskryptora ZYWY pod innym adresem
 * nie zwalnia niczego (stara kopia mogla wskazywac ramke juz przydzielona innemu wlascicielowi). Przeniesienie
 * deskryptora do innego miejsca wylacznie przez dma_przenies (zrodlo czyszczone).
 */
enum class DmaStan : uint8_t { PUSTY = 0, ZYWY = 1, ZWOLNIONY = 2, ZATRZYMANY = 3, NIEROZSTRZYGNIETY = 4, ANOMALIA = 5 };

struct DmaBuffer {
    void* virtual_address;
    uint64_t physical_address;
    size_t size;
    size_t page_count;
    DmaStan stan = DmaStan::PUSTY;
    uint32_t wynik = 0;   // ostatni WynikZwolnieniaRamki (diagnostyka; ZWOLNIONA = 0)
    const DmaBuffer* wlasciciel = nullptr;   // VIRTIO-R: adres jedynego uprawnionego deskryptora (== this)
};

bool dma_allocate(size_t size, size_t alignment, DmaBuffer* out);
/* BOOT-SAFE-R (R-A1): przy zakresie nieprzyjetym przez PMM deskryptor NIE jest zerowany (metadane wlasnosci);
 * pelny wynik: dma_release_wynik (WlasnoscRamek, jadro/mm/wlasnosc_ramek.h). */
void dma_release(DmaBuffer* buffer);
enum class WynikZwolnieniaRamki : uint32_t;
WynikZwolnieniaRamki dma_release_wynik(DmaBuffer* buffer);
/* VIRTIO-R: true wylacznie gdy deskryptor nie trzyma juz zasobu wlasciciela (zwolnienie potwierdzone przez PMM albo
 * deskryptor pusty/zwolniony). false = zasob terminalny (zatrzymany, nierozstrzygniety, anomalia): wlasciciel staje sie
 * terminalny, nie ponawia i nie nadpisuje deskryptora. */
bool dma_zwolnij_potwierdzone(DmaBuffer* buffer);
/* VIRTIO-R: DEVICE STOP REQUEST IS NOT DMA QUIESCENCE. Wlasciciel, ktory nie potwierdzil wyciszenia urzadzenia (np.
 * Disable Slot odrzucone), zatrzymuje zywy bufor terminalnie: ZYWY -> ZATRZYMANY z wynikiem DMA_WYNIK_BRAK_WYCISZENIA,
 * tozsamosc zostaje, PMM nie jest wywolywany, zwolnienie odtad odmawia. Inne stany bez zmian. */
constexpr uint32_t DMA_WYNIK_BRAK_WYCISZENIA = 0xD4A00001U;
void dma_zatrzymaj_bez_wyciszenia(DmaBuffer* buffer);
inline bool dma_zywy(const DmaBuffer& b) { return b.stan == DmaStan::ZYWY && b.wlasciciel == &b; }
inline bool dma_terminalny(const DmaBuffer& b) {
    return b.stan == DmaStan::ZATRZYMANY || b.stan == DmaStan::NIEROZSTRZYGNIETY || b.stan == DmaStan::ANOMALIA;
}
inline bool dma_wolny(const DmaBuffer& b) {
    return (b.stan == DmaStan::PUSTY || b.stan == DmaStan::ZWOLNIONY) && !b.virtual_address && !b.physical_address &&
           !b.size && !b.page_count;
}
/* VIRTIO-R: przeniesienie deskryptora (np. lokalny -> wlasciciel). Cel musi byc wolny; zrodlo zostaje wyczyszczone.
 * false (cel niewolny): nic nie zmieniono. */
bool dma_przenies(DmaBuffer* cel, DmaBuffer* zrodlo);
uint64_t dma_bufory_zatrzymane();
uint64_t dma_bufory_anomalne();
uint64_t dma_bufory_nierozstrzygniete();   // BOOT-SAFE-R2
uint64_t dma_odmowy_nadpisania();          // VIRTIO-R: alokacja do deskryptora niewolnego
uint64_t dma_odmowy_terminalne();          // VIRTIO-R: zwolnienie deskryptora terminalnego (bez PMM)
uint64_t dma_odmowy_bez_uprawnien();       // VIRTIO-R: zwolnienie deskryptora nieZYWEGO z tozsamoscia (bez PMM)
uint64_t dma_zatrzymane_bez_wyciszenia();  // VIRTIO-R: bufory zatrzymane przez wlasciciela bez potwierdzonego wyciszenia
