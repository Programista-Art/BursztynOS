#pragma once
/*
 * VIRTIO-R: wybor slotu (PID) dla nowego procesu. Slot kwalifikuje sie, gdy jest PUSTY w tablicy procesow ORAZ jego slot
 * stosu Ring 0 nie jest terminalny (BOOT-SAFE-R2: ramka nieprzyjeta przez PMM, rekord terminalny - slot nigdy nie
 * wraca do puli). Niekwalifikujacy sie nizszy slot nie blokuje utworzenia procesu, jesli istnieje inny kwalifikujacy
 * sie slot. Brak kwalifikujacego sie slotu -> -1 (ograniczona porazka: jedno przejscie, bez petli ponowien).
 * PID 0 (jadro) nie jest wybierany. Czysta logika: loader i test hosta uzywaja tej samej funkcji.
 */
namespace WyborSlotuProcesu {
template <class CzyPusty, class CzyStosTerminalny>
inline int wybierz(int maks_procesow, CzyPusty&& czy_pusty, CzyStosTerminalny&& czy_stos_terminalny) {
    for (int i = 1; i < maks_procesow; ++i) {
        if (!czy_pusty(i)) continue;
        if (czy_stos_terminalny(i)) continue;   // slot stosu terminalny: nie wybieramy, rekordu nie kasujemy
        return i;
    }
    return -1;
}
}
