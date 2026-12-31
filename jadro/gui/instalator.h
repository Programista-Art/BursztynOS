#pragma once
#include "instalator_format.h"
#include "pzb.h"
void instalator_boot(uint64_t mbi);
bool instalator_tryb();
bool instalator_system_zainstalowany();
// GUID partycji BSP2 z parametru bursztyn.bsp (dodaje go tylko BPR); nullptr = brak parametru (start bez wskazanego dysku).
// Niepoprawna wartosc daje GUID zerowy, ktorego nie ma zadna partycja: start jest odmowiony, a nie domyslny.
const uint8_t* instalator_bsp_wymagany();
void instalator_autoryzuj(int pid);
void instalator_zamknij_proces(int pid);
bool instalator_obsluz(const proces_t&,const InstalatorZadanie&,InstalatorOdpowiedz*);
bool kernel_instaluj_system();
// Plan plikow systemowych: budowa, pelna kontrola i przydzial calej pamieci planu. Tylko odczyt - wywolywane przed
// potwierdzeniem, zanim cokolwiek trafi na dysk. false = kernel_diagnoza_instalacji().
bool kernel_przygotuj_plan_instalacji(uint64_t sektory_bsp);
bool kernel_plan_instalacji_gotowy();
void kernel_zwolnij_plan_instalacji();   // sukces, blad, zamkniecie instalatora i ponowny podglad; mozna powtarzac
// Pelna kontrola tresci zrodel planu przed pierwszym zapisem, porcjami do 64 KiB: rozpakowanie do jednego bufora,
// rozmiar, Adler-32 i CRC-32 programow, CRC-32 plikow surowych, SHA-256 Ustawien. Bez niej zapis sie nie rozpocznie.
bool kernel_sprawdz_zrodla_step(uint64_t* wykonane,uint64_t* razem,bool* gotowe);
// Opcjonalna galeria: decyzja po podgladzie, wynik po instalacji (do 2 wierszy); "" = brak galerii na nosniku.
const char* kernel_opis_galerii();
bool kernel_instaluj_system_start(uint64_t* razem);
bool kernel_instaluj_system_step(uint64_t* wykonane,uint32_t* pliki,uint32_t* wszystkie,bool* gotowe);
bool kernel_weryfikuj_system();
bool kernel_weryfikuj_system_start(uint64_t* razem);
bool kernel_weryfikuj_system_step(uint64_t* wykonane,bool* gotowe);
uint32_t kernel_liczba_plikow_instalacji();
namespace InstalacjaPlikow { struct Diagnoza; }
// Ostatni blad zapisu/weryfikacji plikow systemowych (jadro/gui/instalacja_plikow.h); nullptr = brak.
const InstalacjaPlikow::Diagnoza* kernel_diagnoza_instalacji();
