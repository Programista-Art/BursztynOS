/*
 * 6-S.5a-FAIL-PREP, scenariusz F-DMA (WYLACZNIE kopia diagnostyczna virtio_pci.cpp; dolaczane przed
 * virtio_pci_get_status).
 *
 * Punkt wstrzykniecia: OBSERWACJA potwierdzenia resetu (virtio_pci_get_status) dla DOKLADNIE jednego uzbrojonego
 * urzadzenia. Zadanie resetu (zapis 0 do device_status) jest wykonywane NAPRAWDE przez sterownik produkcyjny; po nim
 * odczyt statusu == 0 jest zastepowany ostatnim niezerowym statusem sprzed zadania, a flaga dma_moze_byc_aktywne NIE
 * jest kasowana. Sterownik nie moze wiec zaobserwowac potwierdzenia (DEVICE STOP REQUEST IS NOT DMA QUIESCENCE).
 * Wstrzykniecie dziala w strone bezpieczna: niczego nie zwalnia i nie twierdzi wyciszenia; urzadzenie moze byc
 * faktycznie zresetowane (stan urzadzenia QEMU jest odczytywany niezaleznie przez hosta) - dostep urzadzenia jest
 * z punktu widzenia sterownika NIEWYKLUCZONY. Odczyty niezerowe i inne urzadzenia: bez zmian.
 * Obserwacja zapisow statusu uzbrojonego urzadzenia (liczba, ostatnia wartosc, zadania resetu) - bez wplywu.
 */
#include "diag6s5af_wspolne.h"   /* zakres globalny (poza przestrzenia anonimowa); jadro i host */
#if BURSZTYN_DIAG_6S5A_F && BURSZTYN_DIAG_6S5A_F_SCENARIUSZ == DIAG6S5AF_FDMA
namespace {
volatile uint8_t g_diag6s5af_status_sprzed_resetu = 0;
volatile bool g_diag6s5af_reset_zadany = false;

inline void diag6s5af_zapis_statusu(const VirtioPciDevice* dev, uint8_t status) {
    if (!dev || dev != g_diag6s5af_urzadzenie) return;
    volatile Diag6s5aFDowod& d = g_diag6s5af_dowod;
    d.p[FD_ZAPISY_STATUSU] = d.p[FD_ZAPISY_STATUSU] + 1;
    d.p[FD_STATUS_OSTATNI_ZAPIS] = status;
    if (status == 0) {
        if (!g_diag6s5af_reset_zadany) {
            const uint8_t s = virtio_read8(&dev->common_cfg->device_status);   // stan sprzed zadania (rzeczywisty)
            g_diag6s5af_status_sprzed_resetu = s ? s : 0xFF;
        }
        g_diag6s5af_reset_zadany = true;
        d.p[FD_ZADANIA_RESETU] = d.p[FD_ZADANIA_RESETU] + 1;
    }
}

/* true = odczyt zastapiony (*zastepczy); wywolywane z rzeczywista wartoscia `s` odczytana z urzadzenia. */
inline bool diag6s5af_status_maskowany(const VirtioPciDevice* dev, uint8_t s, uint8_t* zastepczy) {
    if (!dev || dev != g_diag6s5af_urzadzenie || !g_diag6s5af_reset_zadany || s != 0) return false;
    g_diag6s5af_dowod.p[FD_ODCZYTY_MASKOWANE] = g_diag6s5af_dowod.p[FD_ODCZYTY_MASKOWANE] + 1;
    *zastepczy = g_diag6s5af_status_sprzed_resetu;
    return true;
}
} // namespace
#endif
