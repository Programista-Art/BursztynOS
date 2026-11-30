/*
 * BRB - punkt wejscia aplikacji UEFI (PE32+, IMAGE_SUBSYSTEM_EFI_APPLICATION).
 *
 * efi_main jest wolane przez firmware w konwencji Microsoft x64 (UEFI 2.10, 2.3.4): RCX = ImageHandle,
 * RDX = SystemTable, stos wyrownany do 16 B przed CALL, 32 B shadow space zapewnione przez wywolujacego.
 * Atrybut EFIAPI (ms_abi) sprawia, ze GCC zachowuje rejestry nieulotne ms_abi (RBX, RBP, RDI, RSI, R12-R15)
 * przed wywolaniem kodu System V. Pliki z instrukcjami in/out i uprzywilejowanymi: ten oraz przejscie_4c.cpp
 * (Faza 4C) - zaden nie jest kompilowany w testach hosta.
 */
#include "program.h"
#include "przejscie_4c.h"

namespace {

uint8_t port_czytaj(void*, uint16_t port) {
    uint8_t wartosc;
    asm volatile("inb %1, %0" : "=a"(wartosc) : "Nd"(port));
    return wartosc;
}

void port_zapisz(void*, uint16_t port, uint8_t wartosc) {
    asm volatile("outb %0, %1" : : "a"(wartosc), "Nd"(port));
}

// Tlumacz adresow fizycznych Fazy 4A: w czasie uslug rozruchowych UEFI pamiec jest mapowana identycznosciowo
// (UEFI 2.10, 2.3.4: "paging enabled ... identity mapped"). Tlumacz NIE decyduje o wlasnosci - modul ladowania
// wola go wylacznie dla zakresow przydzielonych BRB przez AllocatePages. Odrzuca jedynie zakresy z przepelnieniem.
uint8_t* fizyczny_na_wskaznik(void*, uint64_t adres, uint64_t dlugosc) {
    if (adres == 0 || dlugosc > ~uint64_t(0) - adres) return nullptr;
    return reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(adres));
}

// Faza 4C: operacje procesora (przejscie_4c.cpp). wykonaj/zatrzymaj nie wracaja.
brb::StanProcesora op_stan(void*) { return brb::odczytaj_stan_procesora(); }
bool op_kopiuj(void*, uint8_t* cel, uint64_t pa, uint64_t poj, brb::OczekiwaniaSrodowiska* o, uint64_t* wej) {
    return brb::kopiuj_blok_przejscia(cel, pa, poj, o, wej);
}
void op_wykonaj(void*, uint64_t wejscie_pa, const brb::ParametryPrzejscia* p) { brb::wykonaj_przejscie(wejscie_pa, p); }
void op_zatrzymaj(void*) { brb::zatrzymaj_terminalnie(); }

}  // namespace

extern "C" EFI_STATUS EFIAPI efi_main(EFI_HANDLE obraz, EFI_SYSTEM_TABLE* tablica) {
    brb::LogSzeregowy log;
    log.inicjalizuj(brb::PortyWeWy{port_czytaj, port_zapisz, nullptr});
    const brb::DostepFizyczny pamiec{fizyczny_na_wskaznik, nullptr};
    const brb::OperacjePrzejscia przejscie{op_stan, op_kopiuj, op_wykonaj, op_zatrzymaj, nullptr};
    brb::Ustawienia u = brb::USTAWIENIA_DOMYSLNE;
    u.przejscie = &przejscie;
    return brb::uruchom(obraz, tablica, log, u, pamiec);
}
