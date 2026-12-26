#pragma once
#include "storage_format.h"
void blokowy_inicjalizuj();
uint32_t blokowy_liczba_dyskow();
bool blokowy_zarejestruj_dysk(Storage::Device* dev);
Storage::Device* blokowy_dysk(uint32_t id);
/* Urzadzenie sterownika pod filtrem (liczniki BlockIoStats); tylko do odczytu telemetrii. */
const Storage::Device* blokowy_dysk_sprzetowy(uint32_t id);
bool blokowy_sprawdz_tozsamosc(uint32_t id);
uint64_t blokowy_licznik_zapisow(uint32_t id = UINT32_MAX);
bool blokowy_znajdz_bsp(uint32_t ordinal, Storage::Partition* out);
// Partycja BSP2 o podanym GUID (parametr bursztyn.bsp z BPR). true tylko, gdy jest dokladnie jedna i ukonczona;
// *liczba = ile partycji ma ten GUID (klon dysku: wiecej niz jedna, odmowa).
bool blokowy_znajdz_bsp_guid(const uint8_t guid[16], Storage::Partition* out, uint32_t* liczba);
bool blokowy_znajdz_esp(uint32_t ordinal, Storage::Partition* out);
bool blokowy_esp_systemowy(Storage::Partition* out);
Storage::Device* blokowy_dysk_systemowy();
void blokowy_zezwol_instalatorowi(uint32_t id,bool enabled);
bool blokowy_zapis_instalatora();
