#include "jadro/gui/bezczynnosc.h"
extern "C" unsigned char _binary_pcm440_bin_bz_start[], _binary_pcm440_bin_bz_end[], _binary_pcm660_bin_bz_start[], _binary_pcm660_bin_bz_end[];
#include "powiadomienia_jadra.h"
#include "kontrakt_pamieci.h"
#include "galeria_pak.h"
#include "galeria_kopiowanie.h"
#include "jadro/gui/instalacja_plikow.h"
#include "jadro/gui/plan_instalacji.h"
extern "C" bool podpis_sha256(const uint8_t* dane, uint64_t rozmiar, uint8_t wynik[32]);
extern "C" bool tozsamosc_systemowa_zweryfikuj(const char* sciezka, const uint8_t* dane, uint64_t rozmiar);
#include "jadro/gui/display_mode_policy.h"
#include "jadro/mm/zarezerwowane_va.h"
#include "system_identity.h"
#include "diagnostyka_systemu.h"
#include "diagnostyka_systemu_format.h"
#include "ekran_powitalny_api.h"
#include "boot_phase_timing.h"
#include "opcje_startowe.h"
#include "tapety.h"
#include "ekran.h"
extern "C" uint8_t _binary_ekran_bin_bz_start[], _binary_ekran_bin_bz_end[];
extern "C" uint8_t _binary_tapety_bin_bz_start[], _binary_tapety_bin_bz_end[];
extern "C" void zablokuj_ekran();
extern "C" void odblokuj_ekran();
/*
 * Bursztyn OS - glowny punkt wejscia jadra x86_64.
 *
 * Kolejnosc startu:
 *  1. PMM / GDT / TSS / IDT / VMM
 *  2. BWS i grafika
 *  3. sterta jadra i scheduler
 *  4. APIC / PS2 / PCI / sterowniki
 *  5. PSF i instalacja wbudowanych aplikacji
 *  6. utworzenie procesu Menedzera Okien
 *  7. wlaczenie wielozadaniowosci i przerwan
 *
 * Przerwania pozostaja wylaczone przez cala faze inicjalizacji.
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include "pamiec.h"
#include "psf.h"
#include "psf_bootstrap.h"
#include "katalogi_uzytkownika.h"
#include "grafika.h"
#include "loader.h"
#ifndef BURSZTYN_DIAG_SHM_6S4
#define BURSZTYN_DIAG_SHM_6S4 0
#endif
#if BURSZTYN_DIAG_SHM_6S4
static volatile bool g_diag6s4_oczekuje = false;   // Faza 6-S.4, wylacznie wariant diagnostyczny
#endif
#if defined(BURSZTYN_TEST_WX) && BURSZTYN_TEST_WX
extern "C" void vmm_test_tlb_4cd();          // Faza 4C-D, wylacznie wariant testowy (vmm.cpp)
extern "C" void vmm_test_mutacja_4cd(int);
#endif
#if defined(BURSZTYN_TEST_WX) && BURSZTYN_TEST_WX && defined(BURSZTYN_TEST_4CS2) && BURSZTYN_TEST_4CS2
/* Faza 4C-S2, WYLACZNIE wariant testowy: sondy ramek kodu, kontrole audytu globalnego, stres cyklu zycia (vmm.cpp). */
#include "hpet.h"
#include "pzb.h"
#include "scheduler.h"
extern "C" void vmm_test_4cs2_sondy();
extern "C" void vmm_test_4cs2_audyt(int etap);
extern "C" void vmm_test_4cs2_stat(const char* tekst);
extern "C" void vmm_test_4cs2_audyt_kamien(const char* tekst);
extern "C" int loader_ostatni_pid_uruchomiony(void);
/* Stres wymaga dzialajacego planisty: "Pulpit gotowy" jest wypisywane w syscallu Menedzera Okien (Ring 0 bez
 * wywlaszczania), wiec stres wykonuje petla PID 0 (bezczynny PID 0 = przelaczanie kontekstu i sprzatanie). */
static volatile bool g_diag4cs2_stres_oczekuje = false;
static void diag4cs2_spij_ms(uint64_t ms) {
    const uint64_t t0 = czas_monotoniczny_ns();
    while (czas_monotoniczny_ns() - t0 < ms * 1000000ULL) asm volatile("pause");
}
/* 20 cykli: trzy reprezentatywne aplikacje BUR v2 zywe jednoczesnie, potem WYMUSZONE zakonczenie (BWS 97 - sciezka
 * scheduler_zazadaj_zakonczenia) i oczekiwanie na zniszczenie przestrzeni w kontekscie timera. Po kazdym cyklu bilans:
 * ramki PMM, tablice stron, ramki zapieczetowane, regiony strefy, kwarantanna. */
static void diag4cs2_stres() {
    static const char* const aplikacje[3] = {"/programy/kalkulator.cebula/kalkulator.bur",
                                             "/programy/notatnik.cebula/notatnik.bur",
                                             "/programy/kalendarz.cebula/kalendarz.bur"};
    const uint64_t przestrzenie0 = VmmDiagLiczbaPrzestrzeni();
    for (int cykl = 1; cykl <= 20; ++cykl) {
        int pid[3] = {0, 0, 0};
        int uruchomione = 0;
        for (int i = 0; i < 3; ++i) {
            if (bws_uruchom_program_z_pliku(aplikacje[i], PZB_UZYTKOWNIK, PRAWO_GUI, false)) {
                pid[i] = loader_ostatni_pid_uruchomiony();
                ++uruchomione;
            }
        }
        diag4cs2_spij_ms(1500);
        if (cykl == 3) vmm_test_4cs2_audyt_kamien("4CS2-STRES-ZYWE trzy aplikacje");
        for (int i = 0; i < 3; ++i) if (pid[i] > 0) (void)scheduler_zazadaj_zakonczenia(pid[i]);
        const uint64_t t0 = czas_monotoniczny_ns();
        while (VmmDiagLiczbaPrzestrzeni() > przestrzenie0 && czas_monotoniczny_ns() - t0 < 15000000000ULL)
            diag4cs2_spij_ms(50);
        char tekst[64] = "STRES cykl=";
        size_t n = 11;
        if (cykl >= 10) tekst[n++] = char('0' + cykl / 10);
        tekst[n++] = char('0' + cykl % 10);
        const char* r = " uruchomione=";
        while (*r) tekst[n++] = *r++;
        tekst[n++] = char('0' + uruchomione);
        const char* z = VmmDiagLiczbaPrzestrzeni() > przestrzenie0 ? " ZYWE-PO-LIMICIE" : " zniszczone";
        while (*z) tekst[n++] = *z++;
        tekst[n] = 0;
        vmm_test_4cs2_stat(tekst);
    }
    vmm_test_4cs2_audyt_kamien("4CS2-STRES-KONIEC wszystkie zakonczone");
}
#endif
#include "ahci.h"
#include "instalator.h"
#include "virtio_input_activation_diag.h"
#include "blokowy.h"
#include "e1000.h"
#include "virtio_net.h"
#include "network_device.h"
#include "siec.h"
#include "heap.h"
#include "blob_skompresowany.h"
#include "scheduler.h"
#include "skladacz_obrazu.h"
#include "gui_runtime_diag.h"
#include "vmm_inicjalizacja.h"
#include "acpi.h"
#include "sterowniki/czas/hpet.h"
#include "sterowniki/dzwiek/hda.h"
#include "sterowniki/dzwiek/hda_praca_odroczona.h"
#include "sterowniki/dzwiek/ac97.h"
#include "jadro/dzwiek/wyjscie_audio.h"
#include "sterowniki/dzwiek/hda_qemu_regression.h"
#include "sterowniki/dzwiek/hda_pcm_regression.h"
#include "sterowniki/dzwiek/hda_ring3_regression.h"
#include "sterowniki/usb/usb.h"
#include "aktualizacja.h"
#include "wersja_systemu.h"
#include "stos_jadra.h"
#include "motyw.h"
#include "virtio_pci.h"
#include "virtqueue.h"
#include "virtio_rng.h"
#include "virtio_blk.h"
#include "virtio_gpu.h"
#include "prezentacja_startu.h"
#include "input_device.h"
#include "virtio_input.h"

#ifndef BURSZTYN_DEBUG_NET_SELFTEST
#define BURSZTYN_DEBUG_NET_SELFTEST 0
#endif

#ifndef BURSZTYN_DEBUG_PSF_SELFTEST
#define BURSZTYN_DEBUG_PSF_SELFTEST 0
#endif

#ifndef BURSZTYN_TESTY_PSF
#define BURSZTYN_TESTY_PSF 0
#endif

#if BURSZTYN_DEBUG_NET_SELFTEST
static void wykonaj_selftest_sieci() {
    const uint32_t gateway = bws_siec_ping(10, 0, 2, 2);
    wypisz_log(gateway ? "[NET-TEST] ping 10.0.2.2 send: OK" :
                         "[NET-TEST] ping 10.0.2.2 send: BLAD");
    const uint32_t dns = bws_siec_ping(10, 0, 2, 3);
    wypisz_log(dns ? "[NET-TEST] ping 10.0.2.3 send: OK" :
                     "[NET-TEST] ping 10.0.2.3 send: BLAD");
    if (gateway && dns) {
        uint8_t ip[4] = {};
        const bool dns_ok = kernel_siec_dns("example.com", ip);
        wypisz_log(dns_ok ? "[NET-TEST] DNS example.com: OK" :
                           "[NET-TEST] DNS example.com: BLAD");
        if (dns_ok) {
            static char odpowiedz[32U * 1024U];
            const bool http_ok = kernel_siec_pobierz_http(
                ip, "example.com", "/", odpowiedz, sizeof(odpowiedz));
            wypisz_log(http_ok ? "[NET-TEST] HTTP/80 example.com: OK" :
                                "[NET-TEST] HTTP/80 example.com: BLAD");
        }
    }
}
#endif

/* =========================================================================
 * POLACZENIA Z INNYMI MODULAMI
 * ========================================================================= */

extern "C" void InicjalizujGDT();
extern "C" void InicjalizujIDT();
extern "C" void inicjalizuj_apic();
/* Tryb scisly podpisu paczek (patrz jadro/fs/podpis_paczki.cpp). */
extern "C" void loader_ustaw_podpis_wymagany(bool stan);
extern "C" bool InicjalizujMyszPS2();
extern "C" bool ps2_inicjalizuj_klawiature();
extern "C" InputDevice* ps2_klawiatura_pobierz_urzadzenie();

extern "C" void inicjalizuj_tss(void* stos_jadra);
extern "C" void zaladuj_tss(uint16_t selektor_tss);
extern "C" void inicjalizuj_syscalls();
extern "C" void inicjalizuj_mbedtls();

/*
 * stack_top jest symbolem linkera z boot.S, a nie zmienna przechowujaca
 * adres. Deklaracja jako tablica pozwala uzyc samego adresu symbolu.
 */
extern "C" uint8_t stack_top[];

extern uint64_t najwyzsza_znaleziona_ramka;
extern "C" uint64_t pmm_diagnostic_ram_bytes();

extern "C" void skanuj_magistrale_pci();

extern "C" bool usun_twor(const char* sciezka);
extern "C" bool utworz_plik(const char* sciezka);
extern "C" bool zapisz_do_pliku(const char* sciezka,
                                const char* dane,
                                uint32_t dlugosc);
extern "C" bool czytaj_z_pliku(const char* sciezka,
                                char* dane,
                                uint32_t dlugosc);
extern "C" bool utworz_katalog(const char* sciezka);

extern "C" void inicjalizuj_psf(void* adres_ram_dysku,
                                uint32_t rozmiar_w_bajtach);

extern "C" void uruchom_klienta_dhcp();

/* =========================================================================
 * WBUDOWANE PLIKI .BUR
 * ========================================================================= */

extern "C" uint8_t _binary_shell_bin_bz_start[];
extern "C" uint8_t _binary_shell_bin_bz_end[];
extern "C" uint8_t _binary_cytaty_txt_start[];
extern "C" uint8_t _binary_cytaty_txt_end[];
extern "C" uint8_t _binary_ikonki_przyciskzasilania_png_start[], _binary_ikonki_przyciskzasilania_png_end[];
extern "C" uint8_t _binary_ikonki_przyciskuruchomponownie_png_start[], _binary_ikonki_przyciskuruchomponownie_png_end[];
extern "C" uint8_t _binary_ikonki_przyciskzamknij_png_start[], _binary_ikonki_przyciskzamknij_png_end[];
extern "C" uint8_t _binary_ikonki_przyciskuspij_png_start[], _binary_ikonki_przyciskuspij_png_end[];
extern "C" uint8_t _binary_ikonki_przyciskzablokuj_png_start[], _binary_ikonki_przyciskzablokuj_png_end[];
extern "C" uint8_t _binary_ikonki_nav_wstecz_png_start[], _binary_ikonki_nav_wstecz_png_end[];
extern "C" uint8_t _binary_ikonki_nav_dalej_png_start[], _binary_ikonki_nav_dalej_png_end[];
extern "C" uint8_t _binary_ikonki_nav_wgore_png_start[], _binary_ikonki_nav_wgore_png_end[];
extern "C" uint8_t _binary_ikonki_folder_png_start[], _binary_ikonki_folder_png_end[];
extern "C" uint8_t _binary_ikonki_plik_png_start[], _binary_ikonki_plik_png_end[];
extern "C" uint8_t _binary_ikonki_app_notatnik_png_start[], _binary_ikonki_app_notatnik_png_end[];
extern "C" uint8_t _binary_ikonki_app_kalkulator_png_start[], _binary_ikonki_app_kalkulator_png_end[];
extern "C" uint8_t _binary_ikonki_app_husarz_png_start[], _binary_ikonki_app_husarz_png_end[];
extern "C" uint8_t _binary_ikonki_app_testy_png_start[], _binary_ikonki_app_testy_png_end[];
extern "C" uint8_t _binary_ikonki_app_snake_png_start[], _binary_ikonki_app_snake_png_end[];
extern "C" uint8_t _binary_ikonki_app_eksplorator_png_start[], _binary_ikonki_app_eksplorator_png_end[];
extern "C" uint8_t _binary_ikonki_app_obrazy_png_start[], _binary_ikonki_app_obrazy_png_end[];
extern "C" uint8_t _binary_ikonki_app_demo_ui_png_start[], _binary_ikonki_app_demo_ui_png_end[];
extern "C" uint8_t _binary_ikonki_app_kontrolki2_png_start[], _binary_ikonki_app_kontrolki2_png_end[];
extern "C" uint8_t _binary_ikonki_app_kontrolki3_png_start[], _binary_ikonki_app_kontrolki3_png_end[];
extern "C" uint8_t _binary_ikonki_app_kontrolki4_png_start[], _binary_ikonki_app_kontrolki4_png_end[];
extern "C" uint8_t _binary_ikonki_app_aktualizacje_png_start[], _binary_ikonki_app_aktualizacje_png_end[];
extern "C" uint8_t _binary_ikonki_app_ustawienia_png_start[], _binary_ikonki_app_ustawienia_png_end[];
extern "C" uint8_t _binary_ikonki_app_test_dzwieku_png_start[], _binary_ikonki_app_test_dzwieku_png_end[];
extern "C" uint8_t _binary_ikonki_app_diagnostyka_png_start[], _binary_ikonki_app_diagnostyka_png_end[];
extern "C" uint8_t _binary_ikonki_app_menedzer_zadan_png_start[], _binary_ikonki_app_menedzer_zadan_png_end[];
extern "C" uint8_t _binary_ikonki_app_kalendarz_png_start[], _binary_ikonki_app_kalendarz_png_end[];
extern "C" uint8_t _binary_ikonki_app_grajek_png_start[], _binary_ikonki_app_grajek_png_end[];
// Grajek: ikony przyciskow (grafiki uzytkownika, 128x128 przy budowaniu) i plyta winylowa (oryginalny JPEG)
#define GRAJEK_ZASOB(a) extern "C" uint8_t _binary_grajek_zasoby_grajek_##a##_png_start[], _binary_grajek_zasoby_grajek_##a##_png_end[];
GRAJEK_ZASOB(poprzedni)
GRAJEK_ZASOB(odtworz)
GRAJEK_ZASOB(pauza)
GRAJEK_ZASOB(stop)
GRAJEK_ZASOB(nastepny)
GRAJEK_ZASOB(wycisz)
GRAJEK_ZASOB(odswiez)
GRAJEK_ZASOB(dodaj)
GRAJEK_ZASOB(w_gore)
GRAJEK_ZASOB(w_dol)
GRAJEK_ZASOB(usun)
GRAJEK_ZASOB(wyczysc)
GRAJEK_ZASOB(zapisz)
GRAJEK_ZASOB(wczytaj)
GRAJEK_ZASOB(losowo)
GRAJEK_ZASOB(powtarzanie)
GRAJEK_ZASOB(powtarzanie_jeden)
GRAJEK_ZASOB(w_tle)
GRAJEK_ZASOB(wizualizacja)
#undef GRAJEK_ZASOB
extern "C" uint8_t _binary_ikonki_plyta_winylowa_jpg_start[], _binary_ikonki_plyta_winylowa_jpg_end[];
extern "C" uint8_t _binary_ikonki_app_shell_png_start[], _binary_ikonki_app_shell_png_end[];
extern "C" uint8_t _binary_ikonki_app_tapety_png_start[], _binary_ikonki_app_tapety_png_end[];
extern "C" uint8_t _binary_ikonki_app_ustawienia_ekranu_png_start[], _binary_ikonki_app_ustawienia_ekranu_png_end[];
extern "C" uint8_t _binary_dane_programisci_programisci_txt_start[], _binary_dane_programisci_programisci_txt_end[];
extern "C" uint8_t _binary_dane_testerzy_testerzy_txt_start[], _binary_dane_testerzy_testerzy_txt_end[];
extern "C" uint8_t _binary_dane_sponsorze_mecenasi_txt_start[];
extern "C" uint8_t _binary_dane_sponsorze_mecenasi_txt_end[];
extern "C" uint8_t _binary_dane_sponsorze_sponsorzy_txt_start[];
extern "C" uint8_t _binary_dane_sponsorze_sponsorzy_txt_end[];
extern "C" uint8_t _binary_dane_sponsorze_wkladtworczy_txt_start[];
extern "C" uint8_t _binary_dane_sponsorze_wkladtworczy_txt_end[];
extern "C" uint8_t _binary_dane_sponsorze_sponsorzy_start[];
extern "C" uint8_t _binary_dane_sponsorze_sponsorzy_end[];

extern "C" uint8_t _binary_notatnik_bin_bz_start[];
extern "C" uint8_t _binary_notatnik_bin_bz_end[];

#if defined(BURSZTYN_DIAG_TLS_COST) && BURSZTYN_DIAG_TLS_COST
extern "C" void tls_diag_koszt_krypto();
#endif
extern "C" uint8_t _binary_eksplorator_bin_bz_start[];
extern "C" uint8_t _binary_eksplorator_bin_bz_end[];

extern "C" uint8_t _binary_kalkulator_bin_bz_start[];
extern "C" uint8_t _binary_kalkulator_bin_bz_end[];

extern "C" uint8_t _binary_menedzer_okien_bin_bz_start[];
extern "C" uint8_t _binary_menedzer_okien_bin_bz_end[];

extern "C" uint8_t _binary_przegladarka_bin_bz_start[];
extern "C" uint8_t _binary_przegladarka_bin_bz_end[];
extern "C" uint8_t _binary_husarz_worker_bin_bz_start[];
extern "C" uint8_t _binary_husarz_worker_bin_bz_end[];
extern "C" uint8_t _binary_fpu_probe_bin_bz_start[],_binary_fpu_probe_bin_bz_end[];

extern "C" uint8_t _binary_test_bin_bz_start[];
extern "C" uint8_t _binary_test_bin_bz_end[];

extern "C" uint8_t _binary_snake_bin_bz_start[];
extern "C" uint8_t _binary_snake_bin_bz_end[];
extern "C" uint8_t _binary_okno_informacyjne_bin_bz_start[];
extern "C" uint8_t _binary_okno_informacyjne_bin_bz_end[];

extern "C" uint8_t _binary_demo_ui_bin_bz_start[];
extern "C" uint8_t _binary_demo_ui_bin_bz_end[];

extern "C" uint8_t _binary_kontrolki2_bin_bz_start[];
extern "C" uint8_t _binary_kontrolki2_bin_bz_end[];

extern "C" uint8_t _binary_kontrolki3_bin_bz_start[];
extern "C" uint8_t _binary_kontrolki3_bin_bz_end[];

extern "C" uint8_t _binary_kontrolki4_bin_bz_start[];
extern "C" uint8_t _binary_kontrolki4_bin_bz_end[];

extern "C" uint8_t _binary_aktualizacje_bin_bz_start[];
extern "C" uint8_t _binary_aktualizacje_bin_bz_end[];

extern "C" uint8_t _binary_diagnostyka_bin_bz_start[],_binary_diagnostyka_bin_bz_end[];
extern "C" uint8_t _binary_tarcza_bin_bz_start[],_binary_tarcza_bin_bz_end[];
extern "C" uint8_t _binary_ikonki_app_tarcza_png_start[],_binary_ikonki_app_tarcza_png_end[];
extern "C" uint8_t _binary_menedzer_zadan_bin_bz_start[],_binary_menedzer_zadan_bin_bz_end[];
extern "C" uint8_t _binary_kalendarz_bin_bz_start[],_binary_kalendarz_bin_bz_end[];
extern "C" uint8_t _binary_grajek_bin_bz_start[],_binary_grajek_bin_bz_end[];
extern "C" uint8_t _binary_test_dzwieku_bin_bz_start[];
extern "C" uint8_t _binary_test_dzwieku_bin_bz_end[];

extern "C" uint8_t _binary_przegladarka_obrazow_bin_bz_start[];
extern "C" uint8_t _binary_przegladarka_obrazow_bin_bz_end[];

/* TEMP-REPRO: usunac po diagnozie BWS2/BWS46. */
extern "C" uint8_t _binary_repro_bin_bz_start[];
extern "C" uint8_t _binary_repro_bin_bz_end[];


extern "C" uint8_t _binary_obrazy_logo_png_start[];
extern "C" uint8_t _binary_obrazy_logo_png_end[];

/* =========================================================================
 * STALE STARTOWE
 * ========================================================================= */

uint64_t g_multiboot_info_ptr = 0;

namespace {

constexpr uint64_t MULTIBOOT2_BOOTLOADER_MAGIC = 0x36D76289ULL;

constexpr uint64_t ROZMIAR_STRONY = 4096ULL;
constexpr uint64_t FLAGI_STRONY_JADRA = 0b00000011ULL;

constexpr uint64_t ADRES_STERTY_JADRA = 0x500000000ULL;
constexpr uint64_t ROZMIAR_STERTY_JADRA =
    16ULL * 1024ULL * 1024ULL;

/*
 * Poprawiony grafika.cpp rezerwuje:
 *  0x100000000 - backbuffer
 *  0x110000000 - tapeta
 *  0x120000000 - surowy BMP
 *  0x130000000 - wirtualne mapowanie framebufferu
 *
 * Dlatego PSF nie moze juz uzywac 0x130000000.
 */
constexpr uint64_t ADRES_RAM_DYSKU_PSF = 0x200000000ULL;
constexpr uint32_t ROZMIAR_RAM_DYSKU_PSF =
    128U * 1024U * 1024U;

static_assert(ADRES_RAM_DYSKU_PSF == ZarezerwowaneVA::RAM_DYSK_PSF_START && ROZMIAR_RAM_DYSKU_PSF == ZarezerwowaneVA::RAM_DYSK_PSF_ROZMIAR,
              "okno VA RAM-dysku PSF musi zgadzac sie z zarezerwowane_va.h");
static_assert(ADRES_STERTY_JADRA == ZarezerwowaneVA::STERTA_JADRA_START && ROZMIAR_STERTY_JADRA == ZarezerwowaneVA::STERTA_JADRA_ROZMIAR,
              "okno VA sterty jadra musi zgadzac sie z zarezerwowane_va.h");

constexpr uint16_t PORT_COM1 = 0x3F8;

constexpr uint64_t PRAWA_MENEDZERA_OKIEN =
    PRAWO_GUI | PRAWO_URUCHOM_PROGRAM | PRAWO_SYSTEM_CONFIG |
    PRAWO_PLIKI_CZYTAJ | PRAWO_PLIKI_ZAPISZ | PRAWO_SIEC;

bool grafika_gotowa = false;

/* =========================================================================
 * NISKIE FUNKCJE STARTOWE
 * ========================================================================= */

static inline void serial_outb(uint16_t port,
                               uint8_t wartosc) {
    asm volatile(
        "outb %0, %1"
        :
        : "a"(wartosc), "Nd"(port)
        : "memory");
}

void serial_inicjalizuj() {
    serial_outb(PORT_COM1 + 1, 0x00);
    serial_outb(PORT_COM1 + 3, 0x80);
    serial_outb(PORT_COM1 + 0, 0x03);
    serial_outb(PORT_COM1 + 1, 0x00);
    serial_outb(PORT_COM1 + 3, 0x03);
    serial_outb(PORT_COM1 + 2, 0xC7);
    serial_outb(PORT_COM1 + 4, 0x0B);
}

void serial_wypisz(const char* tekst) {
    if (!tekst) return;

    for (size_t i = 0; tekst[i] != '\0'; ++i) {
        const uint8_t c = static_cast<uint8_t>(tekst[i]);
        serial_outb(PORT_COM1, c);
        serial_outb(0xE9, c);
    }
}

[[noreturn]]
void zatrzymaj_start(const char* powod) {
    asm volatile("cli" ::: "memory");
    diag_log(DIAG_SYSTEM,DIAG_CRITICAL,0,powod?powod:"Nieznany błąd startu");

    serial_wypisz("\n[KERNEL-PANIC] ");
    serial_wypisz(
        powod ? powod : "Nieznany blad startu.");
    serial_wypisz("\n");

    if (grafika_gotowa) {
        wypisz_log("[KERNEL-PANIC] Start systemu zatrzymany.");
        if (powod)
            wypisz_log(powod);
    }

    while (true)
        asm volatile("hlt");
}

/*
 * Faza 6-S.5a-BOOT-SAFE (H1): zatrzymanie po porazce obowiazkowej inicjalizacji pamieci. Minimalny mechanizm:
 * cli, ograniczone komunikaty WYLACZNIE przez port szeregowy (serial_wypisz: tylko outb, stale teksty z .rodata,
 * bufor na stosie), petla hlt. Bez grafiki, sterty, diag_log, HHDM i dynamicznego magazynu diagnostycznego -
 * kazdy z nich zalezy od podsystemu, ktory wlasnie zawiodl.
 */
[[noreturn]]
static void zatrzymaj_start_pamieci(const VmmInicjalizacja::Wynik& w) {
    asm volatile("cli" ::: "memory");
    char liczba[19] = {'0', 'x'};
    auto hex = [&](uint64_t v) {
        for (int i = 0; i < 16; ++i) liczba[2 + i] = "0123456789ABCDEF"[(v >> (60 - 4 * i)) & 0xFU];
        liczba[18] = 0;
        return static_cast<const char*>(liczba);
    };
    serial_wypisz("\n[VMM] KRYTYCZNY BLAD INICJALIZACJI PAMIECI: etap=");
    serial_wypisz(hex(static_cast<uint64_t>(w.etap)));
    serial_wypisz(" kod=");
    serial_wypisz(hex(w.kod));
    serial_wypisz(" szczegol=");
    serial_wypisz(hex(w.szczegol));
    serial_wypisz("\n[VMM] ");
    serial_wypisz(VmmInicjalizacja::opis_etapu(w.etap));
    serial_wypisz("\n[KERNEL-PANIC] Start zatrzymany: VMM nie opublikowal gotowosci, podsystemy zalezne nie startuja.\n");
    while (true)
        asm volatile("cli; hlt" ::: "memory");
}

void przeladuj_cr3() {
    uint64_t cr3 = 0;

    asm volatile(
        "mov %%cr3, %0"
        : "=r"(cr3)
        :
        : "memory"
    );

    cr3 &= 0x000FFFFFFFFFF000ULL;

    if (cr3 == 0) {
        zatrzymaj_start(
            "Brak aktywnego PML4 podczas odswiezania mapowania."
        );
    }

    asm volatile(
        "mov %0, %%cr3"
        :
        : "r"(cr3)
        : "memory");
}

/* =========================================================================
 * BEZPIECZNE MAPOWANIE OBSZAROW JADRA
 * ========================================================================= */

bool zakres_stron_poprawny(uint64_t adres,
                           uint64_t rozmiar) {
    if (rozmiar == 0)
        return false;

    if ((adres & (ROZMIAR_STRONY - 1ULL)) != 0)
        return false;

    if ((rozmiar & (ROZMIAR_STRONY - 1ULL)) != 0)
        return false;

    if (adres > UINT64_MAX - rozmiar)
        return false;

    return true;
}

void mapuj_nowy_obszar_albo_zatrzymaj(
    uint64_t adres_wirtualny,
    uint64_t rozmiar,
    const char* komunikat_bledu) {

    if (!zakres_stron_poprawny(
            adres_wirtualny,
            rozmiar)) {
        zatrzymaj_start(
            "Niepoprawny zakres mapowania pamieci jadra.");
    }

    for (uint64_t offset = 0;
         offset < rozmiar;
         offset += ROZMIAR_STRONY) {

        void* ramka =
            ZaalokujRamke();

        /*
         * Nie wolno inicjalizowac sterty lub PSF na czesciowo
         * zmapowanym zakresie. Poprzednia wersja pomijala brakujace
         * ramki, a potem udostepniala caly obszar.
         */
        if (!ramka) {
            zatrzymaj_start(
                komunikat_bledu ?
                komunikat_bledu :
                "Brak fizycznej ramki pamieci.");
        }

        ZmapujStrone(
            reinterpret_cast<void*>(
                adres_wirtualny + offset),
            ramka,
            FLAGI_STRONY_JADRA);
    }

    przeladuj_cr3();
}

void wyzeruj_obszar(void* adres,
                    uint64_t rozmiar) {
    if (!adres || rozmiar == 0)
        return;

    volatile uint8_t* p =
        reinterpret_cast<volatile uint8_t*>(adres);

    for (uint64_t i = 0; i < rozmiar; ++i)
        p[i] = 0;
}

/* =========================================================================
 * PROSTE FUNKCJE TEKSTOWE
 * ========================================================================= */

bool uint_do_str(uint64_t wartosc,
                 char* bufor,
                 size_t pojemnosc) {
    if (!bufor || pojemnosc < 2)
        return false;

    char odwrotnie[32] = {};
    size_t n = 0;

    if (wartosc == 0) {
        bufor[0] = '0';
        bufor[1] = '\0';
        return true;
    }

    while (wartosc > 0) {
        if (n >= sizeof(odwrotnie))
            return false;

        odwrotnie[n++] =
            static_cast<char>(
                '0' + (wartosc % 10ULL));

        wartosc /= 10ULL;
    }

    if (n + 1 > pojemnosc)
        return false;

    size_t j = 0;

    while (n > 0)
        bufor[j++] = odwrotnie[--n];

    bufor[j] = '\0';
    return true;
}

bool dolacz_tekst(char* cel,
                  size_t pojemnosc,
                  const char* tekst) {
    if (!cel || !tekst || pojemnosc == 0)
        return false;

    size_t dst = 0;

    while (dst < pojemnosc &&
           cel[dst] != '\0') {
        ++dst;
    }

    if (dst >= pojemnosc)
        return false;

    size_t src = 0;

    while (tekst[src] != '\0') {
        if (dst + 1 >= pojemnosc)
            return false;

        cel[dst++] = tekst[src++];
    }

    cel[dst] = '\0';
    return true;
}

bool dlugosc_tekstu_u32(const char* tekst,
                        uint32_t* wynik) {
    if (!tekst || !wynik)
        return false;

    uint64_t dlugosc = 0;

    while (tekst[dlugosc] != '\0') {
        ++dlugosc;

        if (dlugosc > UINT32_MAX)
            return false;
    }

    *wynik =
        static_cast<uint32_t>(dlugosc);

    return true;
}

bool tekst_rowny(const char* a, const char* b) {
    if (!a || !b) return false;
    size_t i = 0;
    while (a[i] != '\0' && b[i] != '\0') {
        if (a[i] != b[i]) return false;
        ++i;
    }
    return a[i] == b[i];
}

bool tekst_zawiera(const char* caly, const char* fragment) {
    if (!caly || !fragment) return false;
    if (fragment[0] == '\0') return true;
    for (size_t i = 0; caly[i] != '\0'; ++i) {
        size_t j = 0;
        while (caly[i + j] != '\0' && fragment[j] != '\0' && caly[i + j] == fragment[j]) {
            ++j;
        }
        if (fragment[j] == '\0') return true;
    }
    return false;
}

/* =========================================================================
 * BEZPIECZNA INSTALACJA PLIKOW WBUDOWANYCH
 * ========================================================================= */

bool pobierz_rozmiar_bloba(
    const uint8_t* poczatek,
    const uint8_t* koniec,
    uint32_t* wynik) {

    if (!poczatek || !koniec || !wynik)
        return false;

    const uintptr_t start =
        reinterpret_cast<uintptr_t>(
            poczatek);

    const uintptr_t end =
        reinterpret_cast<uintptr_t>(
            koniec);

    if (end < start)
        return false;

    const uint64_t rozmiar =
        static_cast<uint64_t>(
            end - start);

    if (rozmiar == 0 ||
        rozmiar > UINT32_MAX) {
        return false;
    }

    *wynik =
        static_cast<uint32_t>(
            rozmiar);

    return true;
}

bool scisla_instalacja=false,pliki_instalacja_ok=true;
bool ekran_aplikacja_instalacja_ok=false;
bool tapety_aplikacja_instalacja_ok=false;
// Kontrola plikow systemowych i diagnostyka bledow instalacji: wspolny modul jadra i testu hosta.
using PlikKontrolny = InstalacjaPlikow::Kontrolny;
// Plan i dane kontrolne leza na stercie jadra i rosna z liczba plikow (plan_instalacji.h). Dla instalacji krokowej
// cala pamiec jest przydzielana przed pierwszym zapisem na dysk (kernel_przygotuj_plan_instalacji).
InstalacjaPlikow::Kolekcja<uint32_t> segmenty_kontrolne{};   // CRC-32 segmentow 64 KiB
uint32_t liczba_segmentow_kontrolnych=0;
InstalacjaPlikow::Diagnoza diagnoza_instalacji{};
InstalacjaPlikow::Rejestr rejestr_pliku_instalacji{};
InstalacjaPlikow::Kolekcja<PlikKontrolny> pliki_kontrolne{};
unsigned liczba_plikow_kontrolnych=0;
// Kompresja blobow (2.2): data/koniec wskazuja skompresowany blob, a size
// to rozmiar surowy; dane sa rozpakowywane dopiero przy zapisie pliku.
struct PlanowanyPlik{char path[128];const char*data;uint32_t size;const uint8_t*koniec;bool skompresowany;
                     InstalacjaPlikow::Zrodlo zrodlo;};   // zrodlo: CRC bajtow w chwili planowania (male pliki surowe)
InstalacjaPlikow::Kolekcja<PlanowanyPlik> planowane_pliki{};
unsigned planowane_liczba=0,planowane_indeks=0;
size_t planowane_katalog_indeks=0;
uint32_t planowane_offset=0;
uint64_t planowane_bajty=0,planowane_bajty_razem=0;
bool planowanie_instalacji=false,instalacja_krokowa=false;
bool plan_sprawdzony=false;                // plan przeszedl pelna kontrole i ma przydzielona pamiec
// Jeden bufor na najwiekszy rozpakowany plik, przydzielony w podgladzie: sluzy kolejno kontroli zrodel i SYSTEMFILES,
// wiec po sformatowaniu dysku plan nie prosi juz o pamiec.
InstalacjaPlikow::Kolekcja<uint8_t> bufor_rozpakowania{};
uint8_t* planowane_surowe=nullptr;         // = bufor_rozpakowania.dane, gdy strumien biezacego pliku jest otwarty
BlobZ::Strumien planowany_strumien;
unsigned zrodla_indeks=0;                  // kontrola tresci zrodel przed pierwszym zapisem
uint32_t zrodla_offset=0,zrodla_crc=~0U;
uint64_t zrodla_bajty=0;
bool zrodla_sprawdzone=false;
unsigned planowane_surowe_indeks=0;
void zamknij_surowe(){planowane_surowe=nullptr;}
// Gorna granica ramek planowania (ramka kernel_instaluj_system_start): kazdy adres stosu ponizej niej, a powyzej
// biezacego RSP, nalezy do ramki, ktora nie przetrwa do krokow zapisu. 0 = poza planowaniem.
uintptr_t plan_granica_stosu=0;
__attribute__((noinline)) uintptr_t biezacy_rsp(){uintptr_t sp;asm volatile("mov %%rsp,%0":"=r"(sp));return sp;}

bool sciezka_ma_poczatek(const char* sciezka,const char* poczatek){
    if(!sciezka||!poczatek)return false;
    size_t i=0;
    while(poczatek[i]&&sciezka[i]==poczatek[i])++i;
    return poczatek[i]=='\0';
}

void log_blad_pliku_instalacji(const char* sciezka,const char* operacja,
                               uint32_t offset=0,uint32_t rozmiar=0){
    const char* skladnik=nullptr;
    if(sciezka_ma_poczatek(sciezka,"/programy/ekran.cebula"))skladnik="[EKRAN]";
    else if(sciezka_ma_poczatek(sciezka,"/programy/tapety.cebula"))skladnik="[TAPETA]";
    if(!skladnik)return;

    char komunikat[256]={};
    char liczba[32]={};
    if(!dolacz_tekst(komunikat,sizeof(komunikat),skladnik)||
       !dolacz_tekst(komunikat,sizeof(komunikat)," install failed ")||
       !dolacz_tekst(komunikat,sizeof(komunikat),operacja)||
       !dolacz_tekst(komunikat,sizeof(komunikat)," ")||
       !dolacz_tekst(komunikat,sizeof(komunikat),sciezka))return;
    if(rozmiar!=0){
        if(!uint_do_str(offset,liczba,sizeof(liczba))||
           !dolacz_tekst(komunikat,sizeof(komunikat)," offset=")||
           !dolacz_tekst(komunikat,sizeof(komunikat),liczba)||
           !uint_do_str(rozmiar,liczba,sizeof(liczba))||
           !dolacz_tekst(komunikat,sizeof(komunikat)," size=")||
           !dolacz_tekst(komunikat,sizeof(komunikat),liczba))return;
    }
    wypisz_log(komunikat);
}
// Kazdy blad zapisu/weryfikacji plikow systemowych: Diagnoza dla GUI + jedna ograniczona linia logu
// szeregowego (dla KAZDEGO pliku, nie tylko Ekranu/Tapet).
void zglos_blad_instalacji(InstalacjaPlikow::Etap etap,InstalacjaPlikow::Przyczyna przyczyna,const char* sciezka,
                           uint64_t offset=0,uint64_t dlugosc=0,uint64_t oczekiwano=0,uint64_t odczytano=0){
    InstalacjaPlikow::ustaw(&diagnoza_instalacji,etap,przyczyna,sciezka,oczekiwano,odczytano,offset,dlugosc);
    diagnoza_instalacji.zapis_trwaly=psf_zapis_trwaly_aktywny();
    diagnoza_instalacji.flush_ok=psf_ostatni_flush_ok();diagnoza_instalacji.flush_znany=true;
    if(etap!=InstalacjaPlikow::Etap::Plan){   // w trakcie planowania numer pliku nie jest jeszcze ustalony
        diagnoza_instalacji.indeks_pliku=planowane_indeks;diagnoza_instalacji.liczba_plikow=planowane_liczba;}
    char linia[384];
    InstalacjaPlikow::linia_logu(diagnoza_instalacji,linia,sizeof(linia));
    wypisz_log(linia);
}
// Blad planu: pierwsza przyczyna zostaje w diagnozie, reszta planu nie jest juz przyjmowana.
bool odrzuc_plan(InstalacjaPlikow::Przyczyna przyczyna,const char* sciezka,uint64_t oczekiwano=0,uint64_t odczytano=0){
    if(pliki_instalacja_ok)zglos_blad_instalacji(InstalacjaPlikow::Etap::Plan,przyczyna,sciezka,0,0,oczekiwano,odczytano);
    pliki_instalacja_ok=false;return false;
}
// Wymaganego pliku nie da sie wziac do planu: instalator odrzuca caly plan zamiast pominac plik. Zwykly start: bez skutku.
void blad_zrodla_planu(const char* sciezka){
    if(planowanie_instalacji)(void)odrzuc_plan(InstalacjaPlikow::Przyczyna::BrakZrodla,sciezka);
    else if(scisla_instalacja)pliki_instalacja_ok=false;
}
bool zapisz_plik_od_nowa_impl(const char* sciezka,
                         const char* dane,
                         uint32_t rozmiar) {
    if (!sciezka)
        return false;

    if (rozmiar != 0 && !dane)
        return false;

    /*
     * usun_twor() moze zwrocic false, gdy plik jeszcze nie istnieje.
     * To nie jest blad instalacji.
     */
    (void)usun_twor(sciezka);

    if (!utworz_plik(sciezka)) {
        wypisz_log("[BSP-BLAD] utworz_plik nieudane (katalog nadrzedny/limit PSF):");
        wypisz_log(sciezka);
        return false;
    }

    if (rozmiar == 0)
        return true;

    if (!zapisz_do_pliku(
            sciezka,
            dane,
            rozmiar)) {

        /*
         * Nie zostawiamy polowicznie zainstalowanego pliku.
         */
        (void)usun_twor(sciezka);
        return false;
    }

    return true;
}

// Wpis planu krokowego: zapamietywany jest tylko wskaznik `data`, wiec zrodlo musi zyc do konca SYSTEMFILES.
// koniec != nullptr: skompresowany blob [data, koniec) z obrazu jadra, `size` = rozmiar po rozpakowaniu.
bool planuj_plik(const char*path,const char*data,uint32_t size,const uint8_t*koniec){
    using P=InstalacjaPlikow::Przyczyna;
    if(!pliki_instalacja_ok)return false;
    if(!path||(size&&!data)||planowane_bajty_razem>UINT64_MAX-size)return odrzuc_plan(P::Nieobslugiwany,path);
    if(InstalacjaPlikow::dlugosc_do(path,InstalacjaPlikow::MAKS_SCIEZKA)>=InstalacjaPlikow::MAKS_SCIEZKA)
        return odrzuc_plan(P::Sciezka,path);
    if(planowane_liczba>=InstalacjaPlikow::MAKS_PLIKOW_PLANU)
        return odrzuc_plan(P::Limit,path,InstalacjaPlikow::MAKS_PLIKOW_PLANU,uint64_t(planowane_liczba)+1);
    if(!planowane_pliki.zapewnij(planowane_liczba+1,InstalacjaPlikow::MAKS_PLIKOW_PLANU,InstalacjaPlikow::PRZYROST_PLANU))
        return odrzuc_plan(P::Pamiec,path);
    const uint64_t bajty_zrodla=koniec?uint64_t(reinterpret_cast<uintptr_t>(koniec)-reinterpret_cast<uintptr_t>(data)):size;
    if(plan_granica_stosu&&InstalacjaPlikow::zakres_nachodzi(data,bajty_zrodla,biezacy_rsp(),plan_granica_stosu)){
        zglos_blad_instalacji(InstalacjaPlikow::Etap::Plan,InstalacjaPlikow::Przyczyna::ZrodloNietrwale,path,0,size);
        pliki_instalacja_ok=false;return false;
    }
    auto&e=planowane_pliki[planowane_liczba];
    InstalacjaPlikow::kopiuj(e.path,sizeof(e.path),path);
    ++planowane_liczba;
    e.data=data;e.size=size;e.koniec=koniec;e.skompresowany=koniec!=nullptr;planowane_bajty_razem+=size;
    e.zrodlo=koniec?InstalacjaPlikow::Zrodlo{0,false}:InstalacjaPlikow::migawka_zrodla(data,size);
    return true;
}
bool zapisz_plik_od_nowa(const char*path,const char*data,uint32_t size){
    if(planowanie_instalacji)return planuj_plik(path,data,size,nullptr);
    if(scisla_instalacja&&!pliki_instalacja_ok)return false;
    // Miejsce na dane kontrolne przed zapisem: bez nich zapisanego pliku nie dalo by sie zweryfikowac.
    if(scisla_instalacja&&!pliki_kontrolne.zapewnij(liczba_plikow_kontrolnych+1,InstalacjaPlikow::MAKS_PLIKOW_PLANU,
                                                    InstalacjaPlikow::PRZYROST_PLANU)){pliki_instalacja_ok=false;return false;}
    bool ok=zapisz_plik_od_nowa_impl(path,data,size);
    if(scisla_instalacja){
        if(!ok){pliki_instalacja_ok=false;return false;}
        auto&e=pliki_kontrolne[liczba_plikow_kontrolnych++];e={};unsigned i=0;
        for(;i+1<sizeof(e.sciezka)&&path[i];++i){
            e.sciezka[i]=path[i];
        }
        e.sciezka[i]=0;
        if(path[i]){pliki_instalacja_ok=false;return false;}
        e.rozmiar=size;e.crc=Storage::crc32(data,size);
    }
    return ok;
}

// Stan dekodera blobow (tablice Huffmana ~3,4 KiB, poza stosem jadra).
// Instalacja aplikacji wbudowanych i krok SYSTEMFILES sa jednowatkowe i nie
// przeplataja sie: plan instalatora korzysta z wlasnego strumienia ponizej.
static BlobZ::Strumien blob_strumien;
// Rozpakowuje skompresowany blob aplikacji do nowego bufora sterty jadra.
uint8_t* rozpakuj_blob(const uint8_t* poczatek,const uint8_t* koniec,uint32_t* rozmiar){
    uint32_t n=0;
    if(!BlobZ::rozmiar_surowy(poczatek,koniec,&n)||n<sizeof(NaglowekBur))return nullptr;
    auto* bufor=static_cast<uint8_t*>(kmalloc(n));
    if(!bufor)return nullptr;
    if(!BlobZ::rozpakuj(blob_strumien,poczatek,koniec,bufor,n)){
        kfree(bufor);
        wypisz_log("[BSP-BLAD] Uszkodzony skompresowany blob aplikacji (CRC/Adler/rozmiar).");
        return nullptr;
    }
    *rozmiar=n;
    return bufor;
}
bool zapisz_blob_bur(
    const char* sciezka,
    const uint8_t* poczatek,
    const uint8_t* koniec) {

    // Aplikacje wbudowane sa przechowywane w obrazie jadra skompresowane.
    if(BlobZ::czy_skompresowany(poczatek,koniec)){
        uint32_t n=0;
        if(!BlobZ::rozmiar_surowy(poczatek,koniec,&n)||n<sizeof(NaglowekBur)){blad_zrodla_planu(sciezka);return false;}
        if(planowanie_instalacji){
            // Plan zapamietuje tylko zrodlo; rozpakowanie nastapi przy zapisie.
            return planuj_plik(sciezka,reinterpret_cast<const char*>(poczatek),n,koniec);
        }
        uint8_t* surowe=rozpakuj_blob(poczatek,koniec,&n);
        if(!surowe)return false;
        bool ok=zapisz_plik_od_nowa(sciezka,reinterpret_cast<const char*>(surowe),n);
        kfree(surowe);
        return ok;
    }

    uint32_t rozmiar = 0;

    if (!pobierz_rozmiar_bloba(
            poczatek,
            koniec,
            &rozmiar)) {
        blad_zrodla_planu(sciezka);
        return false;
    }

    /*
     * Minimalna kontrola chroni przed zapisaniem pustego/uszkodzonego
     * symbolu jako programu .bur.
     */
    if (rozmiar < sizeof(NaglowekBur)) {
        blad_zrodla_planu(sciezka);
        return false;
    }

    return zapisz_plik_od_nowa(
        sciezka,
        reinterpret_cast<const char*>(poczatek),
        rozmiar);
}

bool zapisz_manifest(const char* sciezka,
                     const char* manifest) {
    uint32_t dlugosc = 0;

    if (!dlugosc_tekstu_u32(
            manifest,
            &dlugosc)) {
        return false;
    }

    return zapisz_plik_od_nowa(
        sciezka,
        manifest,
        dlugosc);
}

bool instaluj_paczke(
    const char* sciezka_manifestu,
    const char* manifest,
    const char* sciezka_programu,
    const uint8_t* blob_start,
    const uint8_t* blob_end) {
    powitanie_punkt_startu();

    if (!zapisz_manifest(
            sciezka_manifestu,
            manifest)) {
        wypisz_log("[BSP-BLAD] instaluj_paczke: zapis manifestu nieudany");
        wypisz_log(sciezka_manifestu);
        return false;
    }

    if (!zapisz_blob_bur(
            sciezka_programu,
            blob_start,
            blob_end)) {
        // Planowanie niczego nie zapisalo; usuniecie skasowaloby manifest dzialajacego systemu live.
        if (!planowanie_instalacji) (void)usun_twor(
            sciezka_manifestu);
        wypisz_log("[BSP-BLAD] instaluj_paczke: zapis programu nieudany");
        wypisz_log(sciezka_programu);

        return false;
    }

    return true;
}

/* =========================================================================
 * SYSTEM PLIKOW
 * ========================================================================= */


// Obszar na ustawienia aplikacji uzytkownika (np. rekord Snake, ustawienia_zapisz()).
// Katalogi systemowe pod /uzytkownicy maja poziom jadra, a model PZB zabrania aplikacji na poziomie
// PZB_UZYTKOWNIK tworzenia w nich podkatalogow. System przygotowuje wiec WLASNOSC UZYTKOWNIKA
// (poziom PZB_UZYTKOWNIK) dla /uzytkownicy/domyslny/Ustawienia; aplikacja tworzy tylko swoj podkatalog
// i nie dostaje zadnych podwyzszonych uprawnien. Istniejace katalogi (z dysku) nie sa zmieniane.
void zapewnij_katalogi_ustawien_uzytkownika() {
    // Dokumenty: domyslne miejsce dokumentow (skrot "Dokumenty" w dialogach plikow).
    static const char* const sciezki[] = {KatalogiUzytkownika::Domowy, "/uzytkownicy/domyslny/Ustawienia",
                                          KatalogiUzytkownika::Dokumenty};
    for (const char* s : sciezki)
        if (!katalog_istnieje(s)) (void)utworz_katalog_z_pzb(s, PZB_UZYTKOWNIK);
}

void utworz_drabine_katalogow() {

    for (size_t i = 0;
         i < sizeof(KATALOGI_SYSTEMOWE) / sizeof(KATALOGI_SYSTEMOWE[0]);
         ++i) {

        PsfStanStartu stan{};
        const bool ok=zapewnij_katalog_startowy(KATALOGI_SYSTEMOWE[i],&stan);
        psf_start_log(i,KATALOGI_SYSTEMOWE[i],!instalator_system_zainstalowany(),stan);
        if (!ok) {
            if(scisla_instalacja){pliki_instalacja_ok=false;return;}
            /*
             * Dopuszczamy katalogi odziedziczone z trwalego BSP2, ale nadal
             * zatrzymujemy start, jezeli wymaganej sciezki nie mozna ani
             * odczytac jako katalogu, ani poprawnie utworzyc.
             */
            char komunikat[192]{};
            psf_start_panic(komunikat,sizeof(komunikat),KATALOGI_SYSTEMOWE[i],stan);
            zatrzymaj_start(komunikat);
        }
    }
}

/* =========================================================================
 * IMPORT MODULOW MULTIBOOT2 (test8k.bmp)
 * ========================================================================= */

bool znajdz_modul_mb2(uint64_t mbi, const char* nazwa_szukana, ModulMB2* wynik) {
    if (!wynik || mbi == 0 || !nazwa_szukana) return false;
    wynik->poprawny = false;

    const volatile uint32_t* info = reinterpret_cast<const volatile uint32_t*>(mbi);
    const uint32_t calosc = info[0];
    if (calosc < 16 || mbi > UINT64_MAX - calosc) return false;

    uint64_t off = 8;
    while (off + sizeof(WpisTaguMB2) <= calosc) {
        const WpisTaguMB2* tag = reinterpret_cast<const WpisTaguMB2*>(mbi + off);
        if (tag->rozmiar < sizeof(WpisTaguMB2) || off + tag->rozmiar > calosc) return false;

        if (tag->typ == 3 /* MULTIBOOT_TAG_TYPE_MODULE */ && tag->rozmiar >= 16) {
            const uint32_t mod_start = *reinterpret_cast<const uint32_t*>(mbi + off + 8);
            const uint32_t mod_end   = *reinterpret_cast<const uint32_t*>(mbi + off + 12);
            const char* cmdline = reinterpret_cast<const char*>(mbi + off + 16);
            const uint32_t max_cmdline_len = tag->rozmiar - 16;

            bool ma_nul = false;
            for (uint32_t i = 0; i < max_cmdline_len; ++i) {
                if (cmdline[i] == '\0') {
                    ma_nul = true;
                    break;
                }
            }

            if (ma_nul && mod_end > mod_start) {
                if (tekst_rowny(cmdline, nazwa_szukana) || tekst_zawiera(cmdline, nazwa_szukana)) {
                    wynik->start = static_cast<uint64_t>(mod_start);
                    wynik->koniec = static_cast<uint64_t>(mod_end);
                    wynik->rozmiar = static_cast<uint64_t>(mod_end - mod_start);
                    wynik->cmdline = cmdline;
                    wynik->poprawny = true;
                    return true;
                }
            }
        }

        if (tag->typ == MULTIBOOT_TAG_TYPE_END) break;
        off = (off + tag->rozmiar + 7ULL) & ~7ULL;
    }

    return false;
}

bool zadano_automatyczne_testy(uint64_t mbi, const char* token = "bursztyn.test=automated") {
    if (mbi == 0) return false;

    const volatile uint32_t* info =
        reinterpret_cast<const volatile uint32_t*>(mbi);
    const uint32_t calosc = info[0];
    if (calosc < 16 || mbi > UINT64_MAX - calosc) return false;

    uint64_t off = 8;
    while (off + sizeof(WpisTaguMB2) <= calosc) {
        const WpisTaguMB2* tag =
            reinterpret_cast<const WpisTaguMB2*>(mbi + off);
        if (tag->rozmiar < sizeof(WpisTaguMB2) ||
            off + tag->rozmiar > calosc) {
            return false;
        }

        if (tag->typ == 1 /* MULTIBOOT_TAG_TYPE_CMDLINE */ &&
            tag->rozmiar > sizeof(WpisTaguMB2)) {
            const char* cmdline = reinterpret_cast<const char*>(mbi + off + 8);
            const uint32_t pojemnosc = tag->rozmiar - 8;
            for (uint32_t i = 0; i < pojemnosc; ++i) {
                if (cmdline[i] == '\0') {
                    return opcja_startowa_obecna(cmdline, token);
                }
            }
            return false;
        }

        if (tag->typ == MULTIBOOT_TAG_TYPE_END) break;
        off = (off + tag->rozmiar + 7ULL) & ~7ULL;
    }
    return false;
}

uint32_t odczytaj_odswiezanie_klatek(uint64_t mbi) {
    constexpr uint32_t profile_hz[] = {60, 120, 144, 165, 240};
    for (const uint32_t hz : profile_hz) {
        char token[32]{};
        unsigned pos = 0;
        const char prefix[] = "bursztyn.refresh=";
        while (prefix[pos] && pos + 1U < sizeof(token)) {
            token[pos] = prefix[pos];
            ++pos;
        }
        uint32_t value = hz;
        char digits[12]{};
        unsigned digit_count = 0;
        do {
            digits[digit_count++] = static_cast<char>('0' + value % 10U);
            value /= 10U;
        } while (value && digit_count < sizeof(digits));
        while (digit_count && pos + 1U < sizeof(token))
            token[pos++] = digits[--digit_count];
        token[pos] = '\0';
        if (zadano_automatyczne_testy(mbi, token)) return hz;
    }
    return 60;
}

bool zadano_test_stack_guard(uint64_t mbi) {
    if (mbi == 0) return false;

    const volatile uint32_t* info =
        reinterpret_cast<const volatile uint32_t*>(mbi);
    const uint32_t calosc = info[0];
    if (calosc < 16 || mbi > UINT64_MAX - calosc) return false;

    uint64_t off = 8;
    while (off + sizeof(WpisTaguMB2) <= calosc) {
        const WpisTaguMB2* tag =
            reinterpret_cast<const WpisTaguMB2*>(mbi + off);
        if (tag->rozmiar < sizeof(WpisTaguMB2) ||
            off + tag->rozmiar > calosc) {
            return false;
        }

        if (tag->typ == 1 /* MULTIBOOT_TAG_TYPE_CMDLINE */ &&
            tag->rozmiar > sizeof(WpisTaguMB2)) {
            const char* cmdline = reinterpret_cast<const char*>(mbi + off + 8);
            const uint32_t pojemnosc = tag->rozmiar - 8;
            for (uint32_t i = 0; i < pojemnosc; ++i) {
                if (cmdline[i] == '\0') {
                    return tekst_zawiera(
                        cmdline, "bursztyn.test=stack_guard");
                }
            }
            return false;
        }

        if (tag->typ == MULTIBOOT_TAG_TYPE_END) break;
        off = (off + tag->rozmiar + 7ULL) & ~7ULL;
    }
    return false;
}

bool zadano_destrukcyjne_testy_dysku(uint64_t mbi) {
    if (mbi == 0) return false;

    const volatile uint32_t* info =
        reinterpret_cast<const volatile uint32_t*>(mbi);
    const uint32_t calosc = info[0];
    if (calosc < 16 || mbi > UINT64_MAX - calosc) return false;

    uint64_t off = 8;
    while (off + sizeof(WpisTaguMB2) <= calosc) {
        const WpisTaguMB2* tag =
            reinterpret_cast<const WpisTaguMB2*>(mbi + off);
        if (tag->rozmiar < sizeof(WpisTaguMB2) ||
            off + tag->rozmiar > calosc) {
            return false;
        }

        if (tag->typ == 1 /* MULTIBOOT_TAG_TYPE_CMDLINE */ &&
            tag->rozmiar > sizeof(WpisTaguMB2)) {
            const char* cmdline = reinterpret_cast<const char*>(mbi + off + 8);
            const uint32_t pojemnosc = tag->rozmiar - 8;
            for (uint32_t i = 0; i < pojemnosc; ++i) {
                if (cmdline[i] == '\0') {
                    return tekst_zawiera(
                        cmdline, "bursztyn.test.diskdestructive=1");
                }
            }
            return false;
        }

        if (tag->typ == MULTIBOOT_TAG_TYPE_END) break;
        off = (off + tag->rozmiar + 7ULL) & ~7ULL;
    }
    return false;
}

void importuj_modul_test8k(uint64_t mbi) {
    if (mbi == 0) return;

    ModulMB2 mod{};
    if (!znajdz_modul_mb2(mbi, "test8k.bmp", &mod) || !mod.poprawny) {
        return;
    }

    const uint64_t start = mod.start;
    const uint64_t rozmiar = mod.rozmiar;
    const char* sciezka_docelowa = "/uzytkownicy/Pulpit/test8k.bmp";

    wypisz_log("[BSP] Znaleziono modul Multiboot2: test8k.bmp");

    if (start == 0 || start >= 0x100000000ULL || mod.koniec > 0x100000000ULL ||
        rozmiar == 0 || rozmiar > (256ULL * 1024ULL * 1024ULL)) {
        wypisz_log("[BSP-BLAD] Nieprawidlowy zakres lub rozmiar modulu test8k.bmp.");
        OdblokujZakres(start, rozmiar);
        return;
    }

    const uint8_t* module_data = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(start));

    if (module_data[0] != 0x42 || module_data[1] != 0x4D) {
        wypisz_log("[BSP-BLAD] Modul test8k.bmp nie posiada sygnatury BMP (0x42, 0x4D).");
        OdblokujZakres(start, rozmiar);
        return;
    }

    const uint32_t istniejacy_rozmiar = rozmiar_pliku(sciezka_docelowa);
    if (istniejacy_rozmiar == static_cast<uint32_t>(rozmiar)) {
        char hdr[2] = {0, 0};
        uint32_t odczytano = 0;
        if (czytaj_fragment_pliku(sciezka_docelowa, 0, hdr, 2, &odczytano) &&
            odczytano == 2 &&
            static_cast<uint8_t>(hdr[0]) == 0x42 &&
            static_cast<uint8_t>(hdr[1]) == 0x4D) {
            wypisz_log("[BSP] test8k.bmp juz istnieje - pomijam import.");
            OdblokujZakres(start, rozmiar);
            return;
        }
    }

    (void)usun_twor(sciezka_docelowa);
    if (!utworz_plik(sciezka_docelowa)) {
        wypisz_log("[BSP-BLAD] Nie mozna utworzyc pliku /uzytkownicy/Pulpit/test8k.bmp w PSF.");
        OdblokujZakres(start, rozmiar);
        return;
    }

    wypisz_log("[BSP] Rozpoczynam strumieniowy import test8k.bmp do PSF...");

    constexpr uint64_t CHUNK_SIZE = 256ULL * 1024ULL; // 256 KiB
    uint64_t offset = 0;
    bool zapis_sukces = true;

    while (offset < rozmiar) {
        const uint64_t pozostalo = rozmiar - offset;
        const uint32_t chunk = (pozostalo > CHUNK_SIZE) ? static_cast<uint32_t>(CHUNK_SIZE) : static_cast<uint32_t>(pozostalo);
        const char* chunk_ptr = reinterpret_cast<const char*>(module_data + offset);

        if (!zapisz_fragment_pliku(sciezka_docelowa, offset, chunk_ptr, chunk)) {
            zapis_sukces = false;
            break;
        }
        offset += chunk;
    }

    if (!zapis_sukces) {
        wypisz_log("[BSP-BLAD] Blad podczas strumieniowego zapisu test8k.bmp.");
        (void)usun_twor(sciezka_docelowa);
        OdblokujZakres(start, rozmiar);
        return;
    }

    (void)psf_flush_cache();

    const uint32_t psf_sz = rozmiar_pliku(sciezka_docelowa);
    if (psf_sz != static_cast<uint32_t>(rozmiar)) {
        wypisz_log("[BSP-BLAD] Mismatch rozmiaru test8k.bmp w PSF po zapisie.");
        (void)usun_twor(sciezka_docelowa);
        OdblokujZakres(start, rozmiar);
        return;
    }

    char hdr_weryfikacja[2] = {0, 0};
    uint32_t odczytano_weryfikacja = 0;
    if (!czytaj_fragment_pliku(sciezka_docelowa, 0, hdr_weryfikacja, 2, &odczytano_weryfikacja) ||
        odczytano_weryfikacja != 2 ||
        static_cast<uint8_t>(hdr_weryfikacja[0]) != 0x42 ||
        static_cast<uint8_t>(hdr_weryfikacja[1]) != 0x4D) {
        wypisz_log("[BSP-BLAD] Blad weryfikacji naglowka BM w PSF dla test8k.bmp.");
        (void)usun_twor(sciezka_docelowa);
        OdblokujZakres(start, rozmiar);
        return;
    }

    wypisz_log("[BSP] test8k.bmp zaimportowany pomyslnie do PSF.");

    OdblokujZakres(start, rozmiar);
    wypisz_log("[PMM] Pamiec fizyczna modulu test8k.bmp zwolniona do puli PMM.");
}

/* =========================================================================
 * GALERIA ZDJEC (modul Multiboot2 "zdjecia.pak", kontener BZP3: jadro/fs/galeria_pak.h)
 *
 * ISO niesie zdjecia z dane/zdjecia/ jako jeden modul (nie sa wlinkowane do jadra, wiec nie
 * zwiekszaja obrazu 15 MiB). Przy rozruchu zywego systemu trafiaja do /dane/zdjecia/; instalator
 * kopiuje je opcjonalnie na dysk docelowy (galeria_instaluj_*), a zainstalowany system dostaje je z dysku.
 * Istniejace pliki uzytkownika NIGDY nie sa nadpisywane (import pomija wpis o tej nazwie), sciezka
 * docelowa to zawsze /dane/zdjecia/<nazwa> (nazwa bez '/', '\\' i ".."), CRC-32 kazdego wpisu jest
 * sprawdzane PRZED utworzeniem pliku, a niepelny plik jest usuwany. Jadro nie dekoduje obrazow.
 * ========================================================================= */
void galeria_log_liczba(const char* prefiks, uint32_t v) {
    char b[96] = {};
    size_t p = 0;
    while (prefiks[p] && p < 70) { b[p] = prefiks[p]; ++p; }
    char t[12]; int n = 0;
    do { t[n++] = static_cast<char>('0' + v % 10U); v /= 10U; } while (v && n < 11);
    while (n && p < 94) b[p++] = t[--n];
    b[p] = '\0';
    wypisz_log(b);
}

// Wspolny odczyt modulu: waliduje kontener i zwraca wpisy. false => modul niepoprawny lub brak.
struct GaleriaModul {
    const uint8_t* dane{nullptr};
    uint64_t start{0}, rozmiar{0};
    GaleriaPak::Wpis wpisy[GaleriaPak::MAKS_WPISOW];
    uint32_t liczba{0};
};
GaleriaModul g_galeria_modul;

bool galeria_otworz_modul(uint64_t mbi, GaleriaModul* g) {
    ModulMB2 mod{};
    if (!znajdz_modul_mb2(mbi, "zdjecia.pak", &mod) || !mod.poprawny || !tekst_rowny(mod.cmdline, "zdjecia.pak")) return false;
    g->start = mod.start; g->rozmiar = mod.rozmiar; g->dane = nullptr; g->liczba = 0;
    if (mod.start == 0 || mod.start >= 0x100000000ULL || mod.koniec > 0x100000000ULL) {
        wypisz_log("[GALERIA] Nieprawidlowy modul zdjecia.pak.");
        return false;
    }
    const uint8_t* d = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(mod.start));
    const GaleriaPak::Blad b = GaleriaPak::parsuj(d, mod.rozmiar, g->wpisy, &g->liczba, &podpis_sha256);
    if (b != GaleriaPak::Blad::OK) {
        wypisz_log("[GALERIA] zdjecia.pak odrzucony:");
        wypisz_log(GaleriaPak::opis(b));
        return false;
    }
    g->dane = d;
    return true;
}

bool galeria_sciezka(const GaleriaPak::Wpis& w, char* sciezka, size_t cap) {
    static const char PREFIKS[] = "/dane/zdjecia/";
    if (cap < sizeof(PREFIKS) + w.dl) return false;
    size_t p = 0;
    for (; PREFIKS[p]; ++p) sciezka[p] = PREFIKS[p];
    for (uint32_t k = 0; k < w.dl; ++k) sciezka[p++] = w.nazwa[k];
    sciezka[p] = '\0';
    return true;
}

GaleriaPak::Io galeria_io() {
    GaleriaPak::Io io;
    io.rozmiar = [](const char* p) -> uint32_t { return rozmiar_pliku(p); };
    io.utworz = [](const char* p) { return utworz_plik(p); };
    io.usun = [](const char* p) { return usun_twor(p); };
    io.zapisz = [](const char* p, uint32_t off, const uint8_t* d, uint32_t n) {
        return zapisz_fragment_pliku(p, off, reinterpret_cast<const char*>(d), n); };
    io.zmien_nazwe = [](const char* p, const char* nowa) { return zmien_nazwe_tworu(p, nowa); };
    io.flush = []() { return psf_flush_cache(); };
    return io;
}

void importuj_galerie_z_modulu(uint64_t mbi) {
    if (mbi == 0 || instalator_tryb()) return;
    GaleriaModul* g = &g_galeria_modul;
    if (!galeria_otworz_modul(mbi, g)) {
        if (g->start) OdblokujZakres(g->start, g->rozmiar);
        return;
    }
    PsfStanStartu stan{};
    (void)zapewnij_katalog_startowy("/dane", &stan);
    if (!zapewnij_katalog_startowy("/dane/zdjecia", &stan)) {
        wypisz_log("[GALERIA] Brak katalogu /dane/zdjecia.");
        OdblokujZakres(g->start, g->rozmiar);
        return;
    }
    uint32_t nowe = 0, pominiete = 0, bledne = 0;
    constexpr uint32_t PORCJA = 192U * 1024U;
    // RAM-dysk zywego systemu ma 128 MiB wspoldzielone z systemem: importujemy od NAJMNIEJSZYCH, zeby jak
    // najwiecej zdjec sie zmiescilo; wpis, ktory sie nie miesci, jest usuwany w calosci (z logiem nazwy i powodu).
    uint32_t kolejnosc[GaleriaPak::MAKS_WPISOW];
    for (uint32_t i = 0; i < g->liczba; ++i) kolejnosc[i] = i;
    for (uint32_t i = 1; i < g->liczba; ++i) {
        const uint32_t v = kolejnosc[i];
        uint32_t j = i;
        while (j > 0 && g->wpisy[kolejnosc[j - 1]].rozmiar > g->wpisy[v].rozmiar) { kolejnosc[j] = kolejnosc[j - 1]; --j; }
        kolejnosc[j] = v;
    }
    GaleriaPak::Kopiarka kop;
    kop.start(g->dane, g->wpisy, g->liczba, galeria_io(), kolejnosc);
    while (kop.krok(PORCJA) == GaleriaPak::Krok::Dalej) powitanie_punkt_startu(); // nieblokujacy punkt kontrolny
    nowe = kop.zainstalowane; pominiete = kop.pominiete; bledne = kop.bledne;
    if (bledne) wypisz_log("[GALERIA] czesc wpisow nie zostala zapisana (brak miejsca w RAM-dysku, CRC albo nazwa).");
    (void)psf_flush_cache();
    galeria_log_liczba("[GALERIA] zdjecia zaimportowane: ", nowe);
    galeria_log_liczba("[GALERIA] zdjecia pominiete (istnieja): ", pominiete);
    if (bledne) galeria_log_liczba("[GALERIA] BLEDNE wpisy: ", bledne);
    OdblokujZakres(g->start, g->rozmiar);
}

/* =========================================================================
 * MUZYKA (modul Multiboot2 "muzyka.pak", ten sam kontener BZP3 co galeria) - dla Grajka.
 *
 * ISO niesie pliki z dane/muzyka/ (WAV, MP3) jako modul; przy rozruchu ZYWEGO systemu trafiaja do /dane/muzyka/.
 * Zasady jak w galerii: istniejace pliki nie sa nadpisywane, nazwa bez '/', '\\' i "..", CRC-32 przed zapisem,
 * niepelny plik usuwany, jadro nie dekoduje dzwieku. Dodatkowo: RAM-dysk 128 MiB jest wspoldzielony z systemem,
 * wiec wpis, po ktorym zostaloby mniej niz REZERWA_RAM_DYSKU_MUZYKA wolnego miejsca (psf_wolne_bajty), jest
 * pomijany w calosci (log); import od najmniejszych plikow. Instalator NIE kopiuje muzyki na dysk.
 * ========================================================================= */
constexpr uint64_t REZERWA_RAM_DYSKU_MUZYKA = 24ULL * 1024ULL * 1024ULL;
GaleriaModul g_muzyka_modul;

bool muzyka_otworz_modul(uint64_t mbi, GaleriaModul* g) {
    ModulMB2 mod{};
    if (!znajdz_modul_mb2(mbi, "muzyka.pak", &mod) || !mod.poprawny || !tekst_rowny(mod.cmdline, "muzyka.pak")) return false;
    g->start = mod.start; g->rozmiar = mod.rozmiar; g->dane = nullptr; g->liczba = 0;
    if (mod.start == 0 || mod.start >= 0x100000000ULL || mod.koniec > 0x100000000ULL) {
        wypisz_log("[MUZYKA] Nieprawidlowy modul muzyka.pak.");
        return false;
    }
    const uint8_t* d = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(mod.start));
    const GaleriaPak::Blad b = GaleriaPak::parsuj(d, mod.rozmiar, g->wpisy, &g->liczba, &podpis_sha256, GaleriaPak::rozszerzenie_audio);
    if (b != GaleriaPak::Blad::OK) {
        wypisz_log("[MUZYKA] muzyka.pak odrzucony:");
        wypisz_log(GaleriaPak::opis(b));
        return false;
    }
    g->dane = d;
    return true;
}

void importuj_muzyke_z_modulu(uint64_t mbi) {
    if (mbi == 0 || instalator_tryb()) return;
    GaleriaModul* g = &g_muzyka_modul;
    if (!muzyka_otworz_modul(mbi, g)) {
        if (g->start) OdblokujZakres(g->start, g->rozmiar);
        return;
    }
    PsfStanStartu stan{};
    (void)zapewnij_katalog_startowy("/dane", &stan);
    if (!zapewnij_katalog_startowy("/dane/muzyka", &stan)) {
        wypisz_log("[MUZYKA] Brak katalogu /dane/muzyka.");
        OdblokujZakres(g->start, g->rozmiar);
        return;
    }
    uint32_t kolejnosc[GaleriaPak::MAKS_WPISOW];
    for (uint32_t i = 0; i < g->liczba; ++i) kolejnosc[i] = i;
    for (uint32_t i = 1; i < g->liczba; ++i) {
        const uint32_t v = kolejnosc[i];
        uint32_t j = i;
        while (j > 0 && g->wpisy[kolejnosc[j - 1]].rozmiar > g->wpisy[v].rozmiar) { kolejnosc[j] = kolejnosc[j - 1]; --j; }
        kolejnosc[j] = v;
    }
    GaleriaPak::Io io = galeria_io();
    io.wolne = []() -> uint64_t { return psf_wolne_bajty(); };
    io.rezerwa = REZERWA_RAM_DYSKU_MUZYKA;
    // Pominiecie nie jest ciche: nazwa, rozmiar i wolne miejsce w logu (np. 49 MB WAV na 128 MiB RAM-dysku).
    io.pominieto_bez_miejsca = [](const char* nazwa, uint32_t dl, uint32_t rozmiar, uint64_t wolne) {
        char b[160] = {};
        size_t p = 0;
        auto dodaj = [&](const char* t) { while (*t && p + 1 < sizeof(b)) b[p++] = *t++; };
        auto liczba = [&](uint64_t v) { char t[21]; int n = 0; do { t[n++] = char('0' + v % 10U); v /= 10U; } while (v && n < 20); while (n && p + 1 < sizeof(b)) b[p++] = t[--n]; };
        dodaj("[MUZYKA] pominieto (brak miejsca na RAM-dysku): ");
        for (uint32_t i = 0; i < dl && p + 1 < sizeof(b) - 48; ++i) b[p++] = nazwa[i];
        dodaj(" ("); liczba(rozmiar / (1024U * 1024U)); dodaj(" MiB, wolne "); liczba(wolne / (1024ULL * 1024ULL));
        dodaj(" MiB, rezerwa 24 MiB)");
        b[p] = '\0';
        wypisz_log(b);
    };
    GaleriaPak::Kopiarka kop;
    kop.start(g->dane, g->wpisy, g->liczba, io, kolejnosc, GaleriaPak::KATALOG_MUZYKI, GaleriaPak::NAZWA_TMP_MUZYKI);
    constexpr uint32_t PORCJA = 192U * 1024U;
    while (kop.krok(PORCJA) == GaleriaPak::Krok::Dalej) powitanie_punkt_startu(); // nieblokujacy punkt kontrolny
    (void)psf_flush_cache();
    galeria_log_liczba("[MUZYKA] utwory zaimportowane: ", kop.zainstalowane);
    galeria_log_liczba("[MUZYKA] utwory pominiete (istnieja): ", kop.pominiete);
    if (kop.bez_miejsca) galeria_log_liczba("[MUZYKA] pominiete (brak miejsca, rezerwa 24 MiB): ", kop.bez_miejsca);
    if (kop.bledne) galeria_log_liczba("[MUZYKA] BLEDNE wpisy (CRC/nazwa>55B/zapis): ", kop.bledne);
    OdblokujZakres(g->start, g->rozmiar);
}

/*
 * Instalator: opcjonalna kopia przykladowych zdjec na dysk docelowy (best effort). Wywolywana krokami z
 * maszyny stanow instalatora (po tapetach). Nie nadpisuje istniejacych plikow, usuwa niepelny plik przy bledzie,
 * a KAZDY blad konczy etap galerii BEZ przerywania instalacji systemu (instalacja jest wazniejsza niz zdjecia).
 */
GaleriaPak::Kopiarka g_galeria_kop;
bool g_galeria_kop_aktywna = false;
bool g_galeria_zaplanowana = false;      // galeria jest na nosniku i miesci sie obok systemu
char opis_galerii[256]{};                // komunikat dla instalatora, do 2 wierszy

// Podglad instalacji: galeria miesci sie w calosci (bloki i wezly BSP2) albo jest pomijana z komunikatem.
void galeria_zaplanuj(uint64_t mbi, const InstalacjaPlikow::Zasoby& potrzebne, uint64_t sektory) {
    using P = InstalacjaPlikow::Przyczyna;
    g_galeria_zaplanowana = false; opis_galerii[0] = '\0';
    ModulMB2 mod{};
    if (!znajdz_modul_mb2(mbi, "zdjecia.pak", &mod)) return;
    InstalacjaPlikow::Pisarz w(opis_galerii, sizeof(opis_galerii));
    InstalacjaPlikow::Zasoby partycja{};
    if (!galeria_otworz_modul(mbi, &g_galeria_modul) || !InstalacjaPlikow::zasoby_partycji(sektory, &partycja)) {
        w.t("Galeria zdjęć nie zostanie zainstalowana: pakiet zdjęć jest uszkodzony.\nSystem zostanie zainstalowany bez niej.");
        return;
    }
    const uint32_t n = g_galeria_modul.liczba;
    const uint64_t mib = 1024u * 1024u;
    uint64_t ile = 0, jest = 0, suma = 0;
    const P p = InstalacjaPlikow::miejsce_na_galerie(potrzebne, InstalacjaPlikow::zasoby_galerii(g_galeria_modul.wpisy, n),
                                                     partycja, &ile, &jest);
    if (p == P::Brak) {
        for (uint32_t i = 0; i < n; ++i) suma += g_galeria_modul.wpisy[i].rozmiar;
        w.t("Galeria zdjęć zostanie zainstalowana. Liczba zdjęć: "); w.u(n);
        w.t(", "); w.u((suma + mib - 1) / mib); w.t(" MiB.");
        g_galeria_zaplanowana = true;
    } else {
        w.t("Galeria zdjęć nie zostanie zainstalowana: ");
        if (p == P::BrakMiejsca) {
            w.t("za mało miejsca (potrzeba "); w.u((ile + mib - 1) / mib); w.t(" MiB, wolne "); w.u(jest / mib); w.t(" MiB).");
        } else {
            w.t("za dużo plików dla dysku (potrzeba "); w.u(ile); w.t(", limit "); w.u(jest); w.t(").");
        }
        w.t("\nSystem zostanie zainstalowany bez niej.");
    }
    wypisz_log(g_galeria_zaplanowana ? "[INSTALL] galeria: zaplanowana" : "[INSTALL] galeria: pominieta przed zapisem");
}
void galeria_opisz_wynik(bool blad_zapisu) {
    InstalacjaPlikow::Pisarz w(opis_galerii, sizeof(opis_galerii));
    const auto& k = g_galeria_kop;
    const uint32_t gotowe = k.zainstalowane + k.pominiete;
    w.t("Zainstalowane zdjęcia galerii: "); w.u(gotowe); w.t(" z "); w.u(k.liczba); w.t(".");
    if (blad_zapisu) w.t("\nKopiowanie galerii przerwał błąd zapisu. System jest zainstalowany.");
    else if (gotowe != k.liczba) {
        w.t("\nPominięto: uszkodzone lub błędne "); w.u(k.bledne); w.t(", bez miejsca "); w.u(k.bez_miejsca); w.t(".");
    }
}

bool galeria_inst_start(uint64_t mbi, uint64_t* razem) {
    g_galeria_kop_aktywna = false;
    if (razem) *razem = 0;
    if (!g_galeria_zaplanowana) return false;                 // brak galerii albo brak miejsca: komunikat z podgladu
    GaleriaModul* g = &g_galeria_modul;
    if (!galeria_otworz_modul(mbi, g)) return false;
    PsfStanStartu stan{};
    (void)zapewnij_katalog_startowy("/dane", &stan);
    if (!zapewnij_katalog_startowy("/dane/zdjecia", &stan)) return false;
    uint64_t suma = 0;
    for (uint32_t i = 0; i < g->liczba; ++i) suma += g->wpisy[i].rozmiar;
    if (razem) *razem = suma;
    // Druga granica przy zapisie: zdjecie, po ktorym zabrakloby rezerwy na pliki stanu, jest pomijane.
    GaleriaPak::Io io = galeria_io();
    io.wolne = []() -> uint64_t { return psf_wolne_bajty(); };
    io.rezerwa = uint64_t(InstalacjaPlikow::BLOKI_REZERWY) * InstalacjaPlikow::BLOK;
    g_galeria_kop.start(g->dane, g->wpisy, g->liczba, io);
    g_galeria_kop_aktywna = true;
    return true;
}

// Jedna porcja (<= 64 KiB). *gotowe = true po ostatnim wpisie lub po bledzie (etap konczy sie bez przerywania instalacji).
void galeria_inst_step(uint64_t* wykonane, bool* gotowe) {
    if (gotowe) *gotowe = false;
    if (!g_galeria_kop_aktywna) { if (wykonane) *wykonane = g_galeria_kop.bajty; if (gotowe) *gotowe = true; return; }
    const GaleriaPak::Krok k = g_galeria_kop.krok(64U * 1024U);
    if (wykonane) *wykonane = g_galeria_kop.bajty;
    if (k == GaleriaPak::Krok::Dalej) return;
    if (k == GaleriaPak::Krok::KoniecBlad) wypisz_log("[INSTALL] galeria: blad zapisu - etap galerii przerwany, instalacja systemu trwa.");
    galeria_log_liczba("[INSTALL] galeria: zainstalowane=", g_galeria_kop.zainstalowane);
    galeria_log_liczba("[INSTALL] galeria: pominiete=", g_galeria_kop.pominiete);
    if (g_galeria_kop.bledne) galeria_log_liczba("[INSTALL] galeria: bledne=", g_galeria_kop.bledne);
    galeria_opisz_wynik(k == GaleriaPak::Krok::KoniecBlad);
    g_galeria_kop_aktywna = false;
    if (gotowe) *gotowe = true;
}

// Zwolnienie modulu po zakonczeniu instalacji (instalator trzymal go przy zyciu).
void galeria_inst_zakoncz() {
    if (g_galeria_modul.start) OdblokujZakres(g_galeria_modul.start, g_galeria_modul.rozmiar);
    g_galeria_modul.start = 0;
}

#include "bsf/bootstrap.inc"

void instaluj_wbudowane_programy() {
    bsf_import_fonts();
    static const char SETTINGS_MANIFEST[] =
        "nazwa = \"Ustawienia\"\n"
        "autor = \"Bursztyn OS\"\n"
        "wersja = \"1.0\"\n"
        "poziom_zaufania = 3\n"
        "plik_startowy = \"ustawienia.bur\"\n"
        "uprawnienia = [\"okna\", \"pliki_czytaj\", \"pliki_zapisz\", \"system_config\"]\n";
    ModulMB2 settings_payload{};
    if(znajdz_modul_mb2(g_multiboot_info_ptr,"bsf-settings",&settings_payload)&&tekst_rowny(settings_payload.cmdline,"bsf-settings")&&settings_payload.rozmiar<=512*1024){

        (void)instaluj_paczke("/programy/ustawienia.cebula/opis.aplikacji",SETTINGS_MANIFEST,"/programy/ustawienia.cebula/ustawienia.bur",reinterpret_cast<const uint8_t*>(uintptr_t(settings_payload.start)),reinterpret_cast<const uint8_t*>(uintptr_t(settings_payload.koniec)));
    }else{wypisz_log("[BSF] Settings payload unavailable; desktop bitmap fallback remains available.");blad_zrodla_planu("/programy/ustawienia.cebula/ustawienia.bur");}
    static const char MANIFEST_PRZEGLADARKI[] =
        "nazwa = \"Husarz\"\n"
        "autor = \"Programista Art\"\n"
        "wersja = \"0.1\"\n"
        "poziom_zaufania = 4\n"
        "plik_startowy = \"przegladarka.bur\"\n"
        "uprawnienia = [\n"
        "    \"okna\",\n"
        "    \"siec\",\n"
        "    \"pliki_czytaj\",\n"
        "    \"uruchom_program\"\n"
        "]\n";

    static const char MANIFEST_NOTATNIKA[] =
        "nazwa = \"Notatnik\"\n"
        "autor = \"Programista Art\"\n"
        "wersja = \"0.1\"\n"
        "poziom_zaufania = 4\n"
        "plik_startowy = \"notatnik.bur\"\n"
        "uprawnienia = [\n"
        "    \"okna\",\n"
        "    \"pliki_czytaj\",\n"
        "    \"pliki_zapisz\",\n"
        "    \"okno_podrzedne\"\n"
        "]\n";

    // ustawienia_aplikacji: prawa dziecka (BWS 10) = prawa rodzica & manifest dziecka - bez tego Grajek otwarty
    // dwuklikiem MP3/WAV nie moglby zapisac WLASNYCH ustawien i kolejki (prawo ogranicza zapis do katalogu
    // ustawien danej aplikacji; Eksplorator i tak ma pliki_zapisz).
    static const char MANIFEST_EKSPLORATORA[] =
        "nazwa = \"Eksplorator Plików\"\n"
        "autor = \"Programista Art\"\n"
        "wersja = \"1.0\"\n"
        "poziom_zaufania = 4\n"
        "plik_startowy = \"eksplorator-plikow.bur\"\n"
        "uprawnienia = [\n"
        "    \"okna\",\n"
        "    \"pliki_czytaj\",\n"
        "    \"pliki_zapisz\",\n"
        "    \"uruchom_program\",\n"
        "    \"ustawienia_aplikacji\"\n"
        "]\n";

    static const char MANIFEST_KALKULATORA[] =
        "nazwa = \"Kalkulator\"\n"
        "autor = \"Programista Art\"\n"
        "wersja = \"1.0\"\n"
        "poziom_zaufania = 4\n"
        "plik_startowy = \"kalkulator.bur\"\n"
        "uprawnienia = [\n"
        "    \"okna\"\n"
        "]\n";

    static const char MANIFEST_TEST[] =
        "nazwa = \"Testy systemu\"\n"
        "autor = \"Programista Art\"\n"
        "wersja = \"1.0\"\n"
        "poziom_zaufania = 4\n"
        "plik_startowy = \"test.bur\"\n"
        "uprawnienia = [\n"
        "    \"okna\",\n"
        "    \"uruchom_program\",\n"
        "    \"pliki_czytaj\"\n"
        "]\n";

    static const char MANIFEST_SNAKE[] =
        "nazwa = \"Snake\"\n"
        "autor = \"Programista Art\"\n"
        "wersja = \"1.0\"\n"
        "poziom_zaufania = 4\n"
        "plik_startowy = \"snake.bur\"\n"
        "uprawnienia = [\n"
        "    \"okna\",\n"
        "    \"pliki_czytaj\",\n"
        "    \"ustawienia_aplikacji\",\n"
        "    \"okno_podrzedne\"\n"
        "]\n";   // zapis tylko w /uzytkownicy/<u>/Ustawienia/snake (PRAWO_USTAWIENIA_APLIKACJI); brak ogolnego pliki_zapisz

    // Okno informacyjne: tylko GUI (bez plikow/sieci/uruchamiania); uruchamiane wylacznie przez BWS 101.
    static const char MANIFEST_OKNO_INFORMACYJNE[] =
        "nazwa = \"Okno informacyjne\"\n"
        "autor = \"Programista Art\"\n"
        "wersja = \"1.0\"\n"
        "poziom_zaufania = 4\n"
        "plik_startowy = \"okno-informacyjne.bur\"\n"
        "uprawnienia = [\n"
        "    \"okna\"\n"
        "]\n";

    static const char MANIFEST_PRZEGLADARKA_OBRAZOW[] =
        "nazwa = \"Przeglądarka Obrazów\"\n"
        "autor = \"Programista Art\"\n"
        "wersja = \"0.1\"\n"
        "poziom_zaufania = 4\n"
        "plik_startowy = \"przegladarka-obrazow.bur\"\n"
        "uprawnienia = [\n"
        "    \"okna\",\n"
        "    \"pliki_czytaj\",\n"
        "    \"okno_podrzedne\"\n"
        "]\n";

    static const char MANIFEST_DEMO_UI[] =
        "nazwa = \"BursztynUI Demo\"\n"
        "autor = \"Programista Art\"\n"
        "wersja = \"0.1\"\n"
        "poziom_zaufania = 4\n"
        "plik_startowy = \"demo_ui.bur\"\n"
        "uprawnienia = [\n"
        "    \"okna\"\n"
        "]\n";

    static const char MANIFEST_KONTROLKI2[] =
        "nazwa = \"Kontrolki 2\"\n"
        "autor = \"Programista Art\"\n"
        "wersja = \"0.1\"\n"
        "poziom_zaufania = 4\n"
        "plik_startowy = \"kontrolki2.bur\"\n"
        "uprawnienia = [\n"
        "    \"okna\"\n"
        "]\n";

    static const char MANIFEST_EKRAN[] =
        "nazwa = \"Ustawienia ekranu\"\n"
        "autor = \"Bursztyn OS\"\n"
        "wersja = \"1.0\"\n"
        "poziom_zaufania = 3\n"
        "plik_startowy = \"ekran.bur\"\n"
        "uprawnienia = [\"okna\", \"system_config\"]\n";

    static const char MANIFEST_TAPETY[] =
        "nazwa = \"Tapety\"\n"
        "autor = \"Bursztyn OS\"\n"
        "wersja = \"1.0\"\n"
        "poziom_zaufania = 4\n"
        "plik_startowy = \"tapety.bur\"\n"
        "uprawnienia = [\n    \"okna\",\n    \"pliki_czytaj\"\n]\n";

    static const char MANIFEST_KONTROLKI3[] =
        "nazwa = \"Kontrolki 3\"\n"
        "autor = \"Programista Art\"\n"
        "wersja = \"0.1\"\n"
        "poziom_zaufania = 4\n"
        "plik_startowy = \"kontrolki3.bur\"\n"
        "uprawnienia = [\n"
        "    \"okna\"\n"
        "]\n";

    static const char MANIFEST_KONTROLKI4[] =
        "nazwa = \"Kontrolki 4\"\n"
        "autor = \"Programista Art\"\n"
        "wersja = \"0.1\"\n"
        "poziom_zaufania = 4\n"
        "plik_startowy = \"kontrolki4.bur\"\n"
        "uprawnienia = [\n"
        "    \"okna\",\n"
        "    \"pliki_czytaj\",\n"
        "    \"pliki_zapisz\"\n"
        "]\n";

    static const char MANIFEST_AKTUALIZACJE[] =
        "nazwa = \"Aktualizacje Systemu\"\n"
        "autor = \"Programista Art\"\n"
        "wersja = \"0.1\"\n"
        "poziom_zaufania = 2\n"
        "plik_startowy = \"aktualizacje.bur\"\n"
        "uprawnienia = [\n"
        "    \"okna\",\n"
        "    \"pliki_czytaj\",\n"
        "    \"pliki_zapisz\",\n"
        "    \"system_config\",\n"
        "    \"siec\"\n"
        "]\n";

    static const char MANIFEST_DIAGNOSTYKA[] =
        "nazwa = \"Diagnostyka systemu\"\n"
        "autor = \"Programista Art\"\n"
        "wersja = \"1.0\"\n"
        "poziom_zaufania = 3\n"
        "plik_startowy = \"diagnostyka.bur\"\n"
        "uprawnienia = [\"okna\", \"pliki_czytaj\", \"pliki_zapisz\"]\n";

    /* Prawa NIE pochodza z manifestu: jadro nadaje je z tabeli aplikacji systemowych (uruchamianie_polityka.h)
     * po weryfikacji wbudowanej sumy SHA-256; manifest opisuje tylko paczke. */
    static const char MANIFEST_TARCZA[] =
        "nazwa = \"Bursztynowa Tarcza\"\n"
        "autor = \"Bursztyn OS\"\n"
        "wersja = \"1.0\"\n"
        "poziom_zaufania = 3\n"
        "plik_startowy = \"tarcza.bur\"\n"
        "uprawnienia = [\"okna\", \"pliki_czytaj\"]\n";
    static const char MANIFEST_MENEDZER_ZADAN[] =
        "nazwa = \"Menedżer zadań\"\n"
        "autor = \"Bursztyn OS\"\n"
        "wersja = \"1.0\"\n"
        "poziom_zaufania = 3\n"
        "plik_startowy = \"menedzer_zadan.bur\"\n"
        "uprawnienia = [\"okna\", \"pliki_czytaj\"]\n";

    /* Kalendarz: zwykla aplikacja uzytkownika (PZB 4), tylko GUI. Date czyta BWS 9 - bez dodatkowych praw. */
    static const char MANIFEST_KALENDARZ[] =
        "nazwa = \"Kalendarz\"\n"
        "autor = \"Bursztyn OS\"\n"
        "wersja = \"1.0\"\n"
        "poziom_zaufania = 4\n"
        "plik_startowy = \"kalendarz.bur\"\n"
        "uprawnienia = [\"okna\"]\n";

    /* Grajek: zwykla aplikacja uzytkownika (PZB 4). Czyta muzyke z /dane/muzyka (pliki_czytaj, bez zapisu plikow
     * uzytkownika), konfiguracje i liste M3U8 trzyma we wlasnym katalogu ustawien (ustawienia_aplikacji).
     * Strumien PCM BWS 110 nie wymaga dodatkowego prawa. */
    static const char MANIFEST_GRAJEK[] =
        "nazwa = \"Grajek\"\n"
        "autor = \"Bursztyn OS\"\n"
        "wersja = \"1.0\"\n"
        "poziom_zaufania = 4\n"
        "plik_startowy = \"grajek.bur\"\n"
        "uprawnienia = [\"okna\", \"pliki_czytaj\", \"ustawienia_aplikacji\"]\n";

    static const char MANIFEST_TEST_DZWIEKU[] =
        "nazwa = \"Test dźwięku\"\n"
        "autor = \"Programista Art\"\n"
        "wersja = \"1.0\"\n"
        "poziom_zaufania = 3\n"
        "plik_startowy = \"test_dzwieku.bur\"\n"
        "uprawnienia = [\n"
        "    \"okna\",\n"
        "    \"pliki_czytaj\",\n"
        "    \"pliki_zapisz\"\n"
        "]\n";

    /*
     * WAZNE:
     * zapisujemy DOKLADNY rozmiar kazdego bloba z objcopy.
     *
     * Poprzedni kod wymuszal minimum 24576 bajtow dla kilku aplikacji.
     * Gdy blob byl mniejszy, zapisz_do_pliku() czytal wtedy pamiec ZA
     * symbolem _binary_*_end. To moglo kopiowac przypadkowe dane jadra.
     */
    if (!zapisz_blob_bur(
            "/shell.bur",
            _binary_shell_bin_bz_start,
            _binary_shell_bin_bz_end)) {
        if(scisla_instalacja){pliki_instalacja_ok=false;return;}
        zatrzymaj_start(
            "Nie mozna zainstalowac /shell.bur.");
    }

    wypisz_log(
        "[BSP] Wbudowana Powloka zainstalowana.");

    uint32_t cytaty_rozmiar = 0;
    if (!pobierz_rozmiar_bloba(_binary_cytaty_txt_start,
                               _binary_cytaty_txt_end, &cytaty_rozmiar) ||
        !zapisz_plik_od_nowa("/cytaty.txt",
            reinterpret_cast<const char*>(_binary_cytaty_txt_start),
            cytaty_rozmiar)) {
        wypisz_log("[BSP-BLAD] Nie mozna zainstalowac /cytaty.txt.");
        blad_zrodla_planu("/cytaty.txt");
    } else {
        wypisz_log("[BSP] /cytaty.txt zainstalowany.");
    }

    uint32_t sponsorzy_rozmiar=0;
    if(!pobierz_rozmiar_bloba(_binary_dane_sponsorze_sponsorzy_start,
        _binary_dane_sponsorze_sponsorzy_end,&sponsorzy_rozmiar) ||
       !zapisz_plik_od_nowa("/dane/sponsorze/sponsorzy",
        reinterpret_cast<const char*>(_binary_dane_sponsorze_sponsorzy_start),sponsorzy_rozmiar)) {
        wypisz_log("[BSP-BLAD] Nie mozna zainstalowac listy sponsorow.");
        blad_zrodla_planu("/dane/sponsorze/sponsorzy");
    }

    // The same embedded byte streams populate live PSF and the installed PSF.
    struct PowerAsset {const char* path;const uint8_t* start;const uint8_t* end;};
    const PowerAsset power_assets[]={
        {"/ikonki/przyciskzasilania.png",_binary_ikonki_przyciskzasilania_png_start,_binary_ikonki_przyciskzasilania_png_end},
        {"/ikonki/przyciskuruchomponownie.png",_binary_ikonki_przyciskuruchomponownie_png_start,_binary_ikonki_przyciskuruchomponownie_png_end},
        {"/ikonki/przyciskzamknij.png",_binary_ikonki_przyciskzamknij_png_start,_binary_ikonki_przyciskzamknij_png_end},
        {"/ikonki/przyciskuspij.png",_binary_ikonki_przyciskuspij_png_start,_binary_ikonki_przyciskuspij_png_end},
        {"/ikonki/przyciskzablokuj.png",_binary_ikonki_przyciskzablokuj_png_start,_binary_ikonki_przyciskzablokuj_png_end},
        {"/ikonki/nav_wstecz.png",_binary_ikonki_nav_wstecz_png_start,_binary_ikonki_nav_wstecz_png_end},
        {"/ikonki/nav_dalej.png",_binary_ikonki_nav_dalej_png_start,_binary_ikonki_nav_dalej_png_end},
        {"/ikonki/nav_wgore.png",_binary_ikonki_nav_wgore_png_start,_binary_ikonki_nav_wgore_png_end},
        {"/ikonki/folder.png",_binary_ikonki_folder_png_start,_binary_ikonki_folder_png_end},
        {"/ikonki/plik.png",_binary_ikonki_plik_png_start,_binary_ikonki_plik_png_end},
        {"/ikonki/app_notatnik.png",_binary_ikonki_app_notatnik_png_start,_binary_ikonki_app_notatnik_png_end},
        {"/ikonki/app_kalkulator.png",_binary_ikonki_app_kalkulator_png_start,_binary_ikonki_app_kalkulator_png_end},
        {"/ikonki/app_husarz.png",_binary_ikonki_app_husarz_png_start,_binary_ikonki_app_husarz_png_end},
        {"/ikonki/app_testy.png",_binary_ikonki_app_testy_png_start,_binary_ikonki_app_testy_png_end},
        {"/ikonki/app_snake.png",_binary_ikonki_app_snake_png_start,_binary_ikonki_app_snake_png_end},
        {"/ikonki/app_eksplorator.png",_binary_ikonki_app_eksplorator_png_start,_binary_ikonki_app_eksplorator_png_end},
        {"/ikonki/app_obrazy.png",_binary_ikonki_app_obrazy_png_start,_binary_ikonki_app_obrazy_png_end},
        {"/ikonki/app_demo_ui.png",_binary_ikonki_app_demo_ui_png_start,_binary_ikonki_app_demo_ui_png_end},
        {"/ikonki/app_kontrolki2.png",_binary_ikonki_app_kontrolki2_png_start,_binary_ikonki_app_kontrolki2_png_end},
        {"/ikonki/app_kontrolki3.png",_binary_ikonki_app_kontrolki3_png_start,_binary_ikonki_app_kontrolki3_png_end},
        {"/ikonki/app_kontrolki4.png",_binary_ikonki_app_kontrolki4_png_start,_binary_ikonki_app_kontrolki4_png_end},
        {"/ikonki/app_aktualizacje.png",_binary_ikonki_app_aktualizacje_png_start,_binary_ikonki_app_aktualizacje_png_end},
        {"/ikonki/app_ustawienia.png",_binary_ikonki_app_ustawienia_png_start,_binary_ikonki_app_ustawienia_png_end},
        {"/ikonki/app_test_dzwieku.png",_binary_ikonki_app_test_dzwieku_png_start,_binary_ikonki_app_test_dzwieku_png_end},
        {"/ikonki/app_diagnostyka.png",_binary_ikonki_app_diagnostyka_png_start,_binary_ikonki_app_diagnostyka_png_end},
        {"/ikonki/app_shell.png",_binary_ikonki_app_shell_png_start,_binary_ikonki_app_shell_png_end},
        {"/ikonki/app_tapety.png",_binary_ikonki_app_tapety_png_start,_binary_ikonki_app_tapety_png_end},
        {"/ikonki/app_ustawienia_ekranu.png",_binary_ikonki_app_ustawienia_ekranu_png_start,_binary_ikonki_app_ustawienia_ekranu_png_end},
        {"/ikonki/app_tarcza.png",_binary_ikonki_app_tarcza_png_start,_binary_ikonki_app_tarcza_png_end},
        {"/ikonki/app_menedzer_zadan.png",_binary_ikonki_app_menedzer_zadan_png_start,_binary_ikonki_app_menedzer_zadan_png_end},
        {"/ikonki/app_kalendarz.png",_binary_ikonki_app_kalendarz_png_start,_binary_ikonki_app_kalendarz_png_end},
        {"/ikonki/app_grajek.png",_binary_ikonki_app_grajek_png_start,_binary_ikonki_app_grajek_png_end},
        {"/ikonki/grajek_poprzedni.png",_binary_grajek_zasoby_grajek_poprzedni_png_start,_binary_grajek_zasoby_grajek_poprzedni_png_end},
        {"/ikonki/grajek_odtworz.png",_binary_grajek_zasoby_grajek_odtworz_png_start,_binary_grajek_zasoby_grajek_odtworz_png_end},
        {"/ikonki/grajek_pauza.png",_binary_grajek_zasoby_grajek_pauza_png_start,_binary_grajek_zasoby_grajek_pauza_png_end},
        {"/ikonki/grajek_stop.png",_binary_grajek_zasoby_grajek_stop_png_start,_binary_grajek_zasoby_grajek_stop_png_end},
        {"/ikonki/grajek_nastepny.png",_binary_grajek_zasoby_grajek_nastepny_png_start,_binary_grajek_zasoby_grajek_nastepny_png_end},
        {"/ikonki/grajek_wycisz.png",_binary_grajek_zasoby_grajek_wycisz_png_start,_binary_grajek_zasoby_grajek_wycisz_png_end},
        {"/ikonki/grajek_odswiez.png",_binary_grajek_zasoby_grajek_odswiez_png_start,_binary_grajek_zasoby_grajek_odswiez_png_end},
        {"/ikonki/grajek_dodaj.png",_binary_grajek_zasoby_grajek_dodaj_png_start,_binary_grajek_zasoby_grajek_dodaj_png_end},
        {"/ikonki/grajek_w_gore.png",_binary_grajek_zasoby_grajek_w_gore_png_start,_binary_grajek_zasoby_grajek_w_gore_png_end},
        {"/ikonki/grajek_w_dol.png",_binary_grajek_zasoby_grajek_w_dol_png_start,_binary_grajek_zasoby_grajek_w_dol_png_end},
        {"/ikonki/grajek_usun.png",_binary_grajek_zasoby_grajek_usun_png_start,_binary_grajek_zasoby_grajek_usun_png_end},
        {"/ikonki/grajek_wyczysc.png",_binary_grajek_zasoby_grajek_wyczysc_png_start,_binary_grajek_zasoby_grajek_wyczysc_png_end},
        {"/ikonki/grajek_zapisz.png",_binary_grajek_zasoby_grajek_zapisz_png_start,_binary_grajek_zasoby_grajek_zapisz_png_end},
        {"/ikonki/grajek_wczytaj.png",_binary_grajek_zasoby_grajek_wczytaj_png_start,_binary_grajek_zasoby_grajek_wczytaj_png_end},
        {"/ikonki/grajek_losowo.png",_binary_grajek_zasoby_grajek_losowo_png_start,_binary_grajek_zasoby_grajek_losowo_png_end},
        {"/ikonki/grajek_powtarzanie.png",_binary_grajek_zasoby_grajek_powtarzanie_png_start,_binary_grajek_zasoby_grajek_powtarzanie_png_end},
        {"/ikonki/grajek_powtarzanie_jeden.png",_binary_grajek_zasoby_grajek_powtarzanie_jeden_png_start,_binary_grajek_zasoby_grajek_powtarzanie_jeden_png_end},
        {"/ikonki/grajek_w_tle.png",_binary_grajek_zasoby_grajek_w_tle_png_start,_binary_grajek_zasoby_grajek_w_tle_png_end},
        {"/ikonki/grajek_wizualizacja.png",_binary_grajek_zasoby_grajek_wizualizacja_png_start,_binary_grajek_zasoby_grajek_wizualizacja_png_end},
        {"/ikonki/grajek_plyta_winylowa.jpg",_binary_ikonki_plyta_winylowa_jpg_start,_binary_ikonki_plyta_winylowa_jpg_end},
    };
    for(const auto& asset:power_assets){
        uint32_t bytes=0;
        if(!pobierz_rozmiar_bloba(asset.start,asset.end,&bytes)||bytes>256U*1024U||
           !zapisz_plik_od_nowa(asset.path,reinterpret_cast<const char*>(asset.start),bytes)){
            wypisz_log("[IKONKI] Nie zapisano ikony UI.");
            blad_zrodla_planu(asset.path);
        }
    }

    // Plain support data follows the same live/installed PSF file plan.
    struct SupportAsset {const char* path;const uint8_t* start;const uint8_t* end;};
    const SupportAsset support_assets[]={
        {"/dane/programisci/programisci.txt",_binary_dane_programisci_programisci_txt_start,_binary_dane_programisci_programisci_txt_end},
        {"/dane/sponsorze/mecenasi.txt",_binary_dane_sponsorze_mecenasi_txt_start,_binary_dane_sponsorze_mecenasi_txt_end},
        {"/dane/sponsorze/sponsorzy.txt",_binary_dane_sponsorze_sponsorzy_txt_start,_binary_dane_sponsorze_sponsorzy_txt_end},
        {"/dane/sponsorze/wkladtworczy.txt",_binary_dane_sponsorze_wkladtworczy_txt_start,_binary_dane_sponsorze_wkladtworczy_txt_end},
    };
    for(const auto& asset:support_assets){
        uint64_t size=uint64_t(asset.end)-uint64_t(asset.start);
        if(size>UINT32_MAX || !zapisz_plik_od_nowa(asset.path,reinterpret_cast<const char*>(asset.start),uint32_t(size)))
            wypisz_log("[WSPARCIE] Nie zapisano opcjonalnego pliku danych.");
    }

    // Installed systems retain locally maintained tester data on normal boot.
    if (!instalator_system_zainstalowany() || scisla_instalacja || planowanie_instalacji) {
        const uint64_t n=uint64_t(_binary_dane_testerzy_testerzy_txt_end)-uint64_t(_binary_dane_testerzy_testerzy_txt_start);
        if(n>UINT32_MAX || !zapisz_plik_od_nowa("/dane/testerzy/testerzy.txt",reinterpret_cast<const char*>(_binary_dane_testerzy_testerzy_txt_start),uint32_t(n)))
            wypisz_log("[WSPARCIE] Nie zapisano listy testerow.");
    }

    const uint64_t logo_png_rozmiar =
        static_cast<uint64_t>(
            _binary_obrazy_logo_png_end -
            _binary_obrazy_logo_png_start);
    if (logo_png_rozmiar > 0 && logo_png_rozmiar <= UINT32_MAX) {
        if (zapisz_plik_od_nowa("/obrazy/logo.png",
                reinterpret_cast<const char*>(_binary_obrazy_logo_png_start),
                static_cast<uint32_t>(logo_png_rozmiar))) {
            wypisz_log("[BSP] /obrazy/logo.png dodany do planu instalacji.");
        }
    } else {
        blad_zrodla_planu("/obrazy/logo.png");
    }

#if BURSZTYN_TESTY_PSF
    auto generuj_bmp_strumieniowo = [](const char* sciezka, uint32_t w, uint32_t h, uint16_t bpp) -> bool {
        const uint32_t stride = ((w * bpp + 31U) / 32U) * 4U;
        const uint64_t image_data_size = static_cast<uint64_t>(stride) * static_cast<uint64_t>(h);
        const uint64_t total_size = 54ULL + image_data_size;

        const uint32_t rsz = rozmiar_pliku(sciezka);
        if (static_cast<uint64_t>(rsz) == total_size) {
            char logbuf[96] = "[BMP-GEN] Istnieje: ";
            size_t p = 0; while (logbuf[p]) ++p;
            size_t s = 0; while (sciezka[s] && p + 1 < sizeof(logbuf)) logbuf[p++] = sciezka[s++];
            logbuf[p] = '\0';
            wypisz_log(logbuf);
            return true;
        }

        (void)usun_twor(sciezka);
        if (!utworz_plik(sciezka)) {
            wypisz_log("[BMP-GEN] Nie mozna utworzyc pliku BMP.");
            return false;
        }

        const uint32_t CHUNK = 256 * 1024;
        uint8_t* bufor = static_cast<uint8_t*>(kmalloc(CHUNK));
        if (!bufor) {
            wypisz_log("[BMP-GEN] Brak pamieci na bufor.");
            return false;
        }

        uint8_t hdr[54] = {
            'B', 'M',
            static_cast<uint8_t>(total_size & 0xFF),
            static_cast<uint8_t>((total_size >> 8) & 0xFF),
            static_cast<uint8_t>((total_size >> 16) & 0xFF),
            static_cast<uint8_t>((total_size >> 24) & 0xFF),
            0, 0, 0, 0,
            54, 0, 0, 0,
            40, 0, 0, 0,
            static_cast<uint8_t>(w & 0xFF),
            static_cast<uint8_t>((w >> 8) & 0xFF),
            static_cast<uint8_t>((w >> 16) & 0xFF),
            static_cast<uint8_t>((w >> 24) & 0xFF),
            static_cast<uint8_t>(h & 0xFF),
            static_cast<uint8_t>((h >> 8) & 0xFF),
            static_cast<uint8_t>((h >> 16) & 0xFF),
            static_cast<uint8_t>((h >> 24) & 0xFF),
            1, 0,
            static_cast<uint8_t>(bpp & 0xFF),
            static_cast<uint8_t>((bpp >> 8) & 0xFF),
            0, 0, 0, 0,
            static_cast<uint8_t>(image_data_size & 0xFF),
            static_cast<uint8_t>((image_data_size >> 8) & 0xFF),
            static_cast<uint8_t>((image_data_size >> 16) & 0xFF),
            static_cast<uint8_t>((image_data_size >> 24) & 0xFF),
            0x13, 0x0B, 0, 0,
            0x13, 0x0B, 0, 0,
            0, 0, 0, 0,
            0, 0, 0, 0
        };

        // Umiesc naglowek 54B na poczatku pierwszego bufora, aby zapisy byly wyrownane
        for (size_t i = 0; i < 54; ++i) bufor[i] = hdr[i];
        uint32_t buf_pos = 54;
        uint64_t file_offset = 0;
        const uint32_t row_bytes = (bpp == 24) ? (w * 3) : (w * 4);
        const uint32_t pad = stride - row_bytes;

        for (uint32_t y = 0; y < h; ++y) {
            const uint8_t g = static_cast<uint8_t>(y & 0xFF);
            for (uint32_t x = 0; x < w; ++x) {
                const uint8_t r = static_cast<uint8_t>(x & 0xFF);
                const uint8_t b = static_cast<uint8_t>((x ^ y) & 0xFF);

                if (bpp == 24) {
                    bufor[buf_pos++] = b;
                    bufor[buf_pos++] = g;
                    bufor[buf_pos++] = r;
                } else {
                    *reinterpret_cast<uint32_t*>(bufor + buf_pos) =
                        0xFF000000U | (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
                    buf_pos += 4;
                }

                if (buf_pos + 4 >= CHUNK) {
                    if (!zapisz_fragment_pliku(sciezka, file_offset, reinterpret_cast<const char*>(bufor), buf_pos)) {
                        wypisz_log("[BMP-GEN] Blad zapisu pikseli.");
                        kfree(bufor);
                        return false;
                    }
                    file_offset += buf_pos;
                    buf_pos = 0;
                }
            }

            for (uint32_t p = 0; p < pad; ++p) {
                bufor[buf_pos++] = 0;
                if (buf_pos >= CHUNK) {
                    if (!zapisz_fragment_pliku(sciezka, file_offset, reinterpret_cast<const char*>(bufor), buf_pos)) {
                        wypisz_log("[BMP-GEN] Blad zapisu paddingu.");
                        kfree(bufor);
                        return false;
                    }
                    file_offset += buf_pos;
                    buf_pos = 0;
                }
            }
        }

        if (buf_pos > 0) {
            if (!zapisz_fragment_pliku(sciezka, file_offset, reinterpret_cast<const char*>(bufor), buf_pos)) {
                wypisz_log("[BMP-GEN] Blad zapisu koncowki pikseli.");
                kfree(bufor);
                return false;
            }
            file_offset += buf_pos;
        }

        kfree(bufor);
        (void)psf_flush_cache();

        char logok[96] = "[BMP-GEN] Utworzono: ";
        size_t p = 0; while (logok[p]) ++p;
        size_t s = 0; while (sciezka[s] && p + 1 < sizeof(logok)) logok[p++] = sciezka[s++];
        logok[p] = '\0';
        wypisz_log(logok);
        return true;
    };

    generuj_bmp_strumieniowo("/uzytkownicy/Pulpit/obraz_4k_24b.bmp", 3840, 2160, 24);
    generuj_bmp_strumieniowo("/uzytkownicy/Pulpit/obraz_8k_24b.bmp", 7680, 4320, 24);
    generuj_bmp_strumieniowo("/uzytkownicy/Pulpit/obraz_8k_32b.bmp", 7680, 4320, 32);
#endif


    static const char FPU_A_MANIFEST[]="nazwa = \"FPU isolation probe\"\npoziom_zaufania = 4\nplik_startowy = \"fpu-a.bur\"\nuprawnienia = [\"okna\",\"uruchom_program\"]\n";
    static const char FPU_B_MANIFEST[]="nazwa = \"FPU probe partner\"\npoziom_zaufania = 4\nplik_startowy = \"fpu-b.bur\"\nuprawnienia = [\"okna\"]\n";
    instaluj_paczke("/programy/fpu-a.cebula/opis.aplikacji",FPU_A_MANIFEST,"/programy/fpu-a.cebula/fpu-a.bur",_binary_fpu_probe_bin_bz_start,_binary_fpu_probe_bin_bz_end);
    instaluj_paczke("/programy/fpu-b.cebula/opis.aplikacji",FPU_B_MANIFEST,"/programy/fpu-b.cebula/fpu-b.bur",_binary_fpu_probe_bin_bz_start,_binary_fpu_probe_bin_bz_end);

    static const char MANIFEST_HUSARZ_WORKER[] =
        "nazwa = \"Husarz resources\"\n"
        "autor = \"Programista Art\"\n"
        "wersja = \"0.1\"\n"
        "poziom_zaufania = 4\n"
        "plik_startowy = \"husarz-worker.bur\"\n"
        "uprawnienia = [\"okna\", \"siec\", \"pliki_czytaj\", \"pliki_zapisz\"]\n";
    if (!instaluj_paczke("/programy/husarz-worker.cebula/opis.aplikacji",MANIFEST_HUSARZ_WORKER,
            "/programy/husarz-worker.cebula/husarz-worker.bur",_binary_husarz_worker_bin_bz_start,_binary_husarz_worker_bin_bz_end))
        wypisz_log("[BSP-BLAD] Husarz resource worker install failed.");

    if (!instaluj_paczke(
            "/programy/przegladarka.cebula/opis.aplikacji",
            MANIFEST_PRZEGLADARKI,
            "/programy/przegladarka.cebula/przegladarka.bur",
            _binary_przegladarka_bin_bz_start,
            _binary_przegladarka_bin_bz_end)) {

        wypisz_log(
            "[BSP-BLAD] Nie mozna zainstalowac przegladarki Husarz.");
    } else {
        wypisz_log(
            "[BSP] Przegladarka Husarz zainstalowana jako .cebula.");
    }

    if (!instaluj_paczke(
            "/programy/notatnik.cebula/opis.aplikacji",
            MANIFEST_NOTATNIKA,
            "/programy/notatnik.cebula/notatnik.bur",
            _binary_notatnik_bin_bz_start,
            _binary_notatnik_bin_bz_end)) {

        wypisz_log(
            "[BSP-BLAD] Nie mozna zainstalowac Notatnika.");
    } else {
        wypisz_log(
            "[BSP] Notatnik zainstalowany jako .cebula.");
    }

    if (!instaluj_paczke(
            "/programy/eksplorator.cebula/opis.aplikacji",
            MANIFEST_EKSPLORATORA,
            "/programy/eksplorator.cebula/eksplorator-plikow.bur",
            _binary_eksplorator_bin_bz_start,
            _binary_eksplorator_bin_bz_end)) {

        wypisz_log(
            "[BSP-BLAD] Nie mozna zainstalowac Eksploratora Plikow.");
    } else {
        wypisz_log(
            "[BSP] Eksplorator Plikow zainstalowany jako .cebula.");
    }

    //Program testowy
    if (!instaluj_paczke(
            "/programy/test.cebula/opis.aplikacji",
             MANIFEST_TEST,
            "/programy/test.cebula/test.bur",
            _binary_test_bin_bz_start,
            _binary_test_bin_bz_end)) {

        wypisz_log(
            "[BSP-BLAD] Nie mozna zainstalowac Aplikacji Testowej.");
    } else {
        wypisz_log(
            "[BSP] Aplikacja Testowa zainstalowana jako .cebula.");
    }
    //Gra snake
        if (!instaluj_paczke(
            "/gry/snake.cebula/opis.aplikacji",
             MANIFEST_SNAKE,
            "/gry/snake.cebula/snake.bur",
            _binary_snake_bin_bz_start,
            _binary_snake_bin_bz_end)) {

        wypisz_log(
            "[BSP-BLAD] Nie mozna zainstalowac gry Snake.");
    } else {
        wypisz_log(
            "[BSP] Gra snake zainstalowana jako .cebula.");
    }

    if (!instaluj_paczke(
            "/programy/okno-informacyjne.cebula/opis.aplikacji",
            MANIFEST_OKNO_INFORMACYJNE,
            "/programy/okno-informacyjne.cebula/okno-informacyjne.bur",
            _binary_okno_informacyjne_bin_bz_start,
            _binary_okno_informacyjne_bin_bz_end)) {
        wypisz_log(
            "[BSP-BLAD] Nie mozna zainstalowac okna informacyjnego.");
    }

    if (!instaluj_paczke(
            "/programy/przegladarka-obrazow.cebula/opis.aplikacji",
            MANIFEST_PRZEGLADARKA_OBRAZOW,
            "/programy/przegladarka-obrazow.cebula/przegladarka-obrazow.bur",
            _binary_przegladarka_obrazow_bin_bz_start,
            _binary_przegladarka_obrazow_bin_bz_end)) {
        wypisz_log(
            "[BSP-BLAD] Nie mozna zainstalowac Przegladarki Obrazow.");
    } else {
        wypisz_log(
            "[BSP] Przegladarka Obrazow zainstalowana jako .cebula.");
    }

    if (!instaluj_paczke(
            "/programy/demo_ui.cebula/opis.aplikacji",
            MANIFEST_DEMO_UI,
            "/programy/demo_ui.cebula/demo_ui.bur",
            _binary_demo_ui_bin_bz_start,
            _binary_demo_ui_bin_bz_end)) {
        wypisz_log(
            "[BSP-BLAD] Nie mozna zainstalowac BursztynUI Demo.");
    } else {
        wypisz_log(
            "[BSP] BursztynUI Demo zainstalowane jako .cebula.");
    }

    if (!instaluj_paczke(
            "/programy/kontrolki2.cebula/opis.aplikacji",
            MANIFEST_KONTROLKI2,
            "/programy/kontrolki2.cebula/kontrolki2.bur",
            _binary_kontrolki2_bin_bz_start,
            _binary_kontrolki2_bin_bz_end)) {
        wypisz_log(
            "[BSP-BLAD] Nie mozna zainstalowac Kontrolek 2.");
    } else {
        wypisz_log(
            "[BSP] Kontrolki 2 zainstalowane jako .cebula.");
    }

    ekran_aplikacja_instalacja_ok=instaluj_paczke(
        "/programy/ekran.cebula/opis.aplikacji",MANIFEST_EKRAN,
        EKRAN_PROGRAM,_binary_ekran_bin_bz_start,_binary_ekran_bin_bz_end);
    if(!ekran_aplikacja_instalacja_ok){
        log_blad_pliku_instalacji(EKRAN_PROGRAM,"plan/package");
        if(scisla_instalacja)pliki_instalacja_ok=false;
    }else{
        wypisz_log(planowanie_instalacji
            ? "[EKRAN] Aplikacja dodana do planu instalacji."
            : "[EKRAN] Aplikacja zainstalowana.");
    }

    tapety_aplikacja_instalacja_ok=instaluj_paczke(
        "/programy/tapety.cebula/opis.aplikacji",MANIFEST_TAPETY,
        TAPETY_PROGRAM,_binary_tapety_bin_bz_start,_binary_tapety_bin_bz_end);
    if(!tapety_aplikacja_instalacja_ok){
        log_blad_pliku_instalacji(TAPETY_PROGRAM,"plan/package");
        if(scisla_instalacja)pliki_instalacja_ok=false;
    }else{
        wypisz_log(planowanie_instalacji
            ? "[TAPETA] Aplikacja Tapety dodana do planu instalacji."
            : "[TAPETA] Aplikacja Tapety zainstalowana.");
    }

    if (!instaluj_paczke(
            "/programy/kontrolki3.cebula/opis.aplikacji",
            MANIFEST_KONTROLKI3,
            "/programy/kontrolki3.cebula/kontrolki3.bur",
            _binary_kontrolki3_bin_bz_start,
            _binary_kontrolki3_bin_bz_end)) {
        wypisz_log(
            "[BSP-BLAD] Nie mozna zainstalowac Kontrolek 3.");
    } else {
        wypisz_log(
            "[BSP] Kontrolki 3 zainstalowane jako .cebula.");
    }

    if (!instaluj_paczke(
            "/programy/kontrolki4.cebula/opis.aplikacji",
            MANIFEST_KONTROLKI4,
            "/programy/kontrolki4.cebula/kontrolki4.bur",
            _binary_kontrolki4_bin_bz_start,
            _binary_kontrolki4_bin_bz_end)) {
        wypisz_log(
            "[BSP-BLAD] Nie mozna zainstalowac Kontrolek 4.");
    } else {
        wypisz_log(
            "[BSP] Kontrolki 4 zainstalowane jako .cebula.");
    }

    if (!instaluj_paczke(
            "/programy/aktualizacje.cebula/opis.aplikacji",
            MANIFEST_AKTUALIZACJE,
            "/programy/aktualizacje.cebula/aktualizacje.bur",
            _binary_aktualizacje_bin_bz_start,
            _binary_aktualizacje_bin_bz_end)) {
        wypisz_log(
            "[BSP-BLAD] Nie mozna zainstalowac Aktualizacji Systemu.");
    } else {
        wypisz_log(
            "[BSP] Aktualizacje Systemu zainstalowane jako .cebula.");
    }

    // Remove only the retired system package's known payload and manifest.
    // Existing theme definitions and motyw.cfg remain untouched on upgrades.
    if (!planowanie_instalacji) {
    (void)usun_twor("/programy/motywy.cebula/motywy.bur");
    (void)usun_twor("/programy/motywy.cebula/opis.aplikacji");
    (void)usun_twor("/programy/motywy.cebula");
    }

    if (!instaluj_paczke("/programy/diagnostyka.cebula/opis.aplikacji",MANIFEST_DIAGNOSTYKA,
            DIAG_APP_PATH,_binary_diagnostyka_bin_bz_start,_binary_diagnostyka_bin_bz_end))
        wypisz_log("[DIAG] Nie udało się zainstalować Diagnostyki systemu");

    if (!instaluj_paczke("/programy/tarcza.cebula/opis.aplikacji",MANIFEST_TARCZA,
            AppIdentity::Shield,_binary_tarcza_bin_bz_start,_binary_tarcza_bin_bz_end)) {
        wypisz_log("[TARCZA] Nie udało się zainstalować Bursztynowej Tarczy.");
        if (scisla_instalacja) pliki_instalacja_ok = false;
    }

    if (!instaluj_paczke("/programy/menedzer_zadan.cebula/opis.aplikacji",MANIFEST_MENEDZER_ZADAN,
            AppIdentity::TaskManager,_binary_menedzer_zadan_bin_bz_start,_binary_menedzer_zadan_bin_bz_end)) {
        wypisz_log("[MENEDZER-ZADAN] Nie udalo sie zainstalowac Menedzera zadan.");
        if (scisla_instalacja) pliki_instalacja_ok = false;
    }

    // static: plan krokowy instalatora przechowuje tylko wskaznik (zob. planuj_plik) - lokalna tablica na
    // stosie byla po powrocie nadpisywana, a na dysk trafialy przypadkowe bajty (natywny blad 7, plik 108/120).
    static const char manifest440[] = "nazwa = \"PCM 440 Hz\"\nautor = \"Bursztyn OS\"\nwersja = \"1.0\"\npoziom_zaufania = 4\nplik_startowy = \"pcm440.bur\"\nuprawnienia = [\"okna\"]\n";
    static const char manifest660[] = "nazwa = \"PCM 660 Hz\"\nautor = \"Bursztyn OS\"\nwersja = \"1.0\"\npoziom_zaufania = 4\nplik_startowy = \"pcm660.bur\"\nuprawnienia = [\"okna\"]\n";
    if (!instaluj_paczke("/programy/pcm440.cebula/opis.aplikacji", manifest440,
        "/programy/pcm440.cebula/pcm440.bur", _binary_pcm440_bin_bz_start, _binary_pcm440_bin_bz_end)) pliki_instalacja_ok = false;
    if (!instaluj_paczke("/programy/pcm660.cebula/opis.aplikacji", manifest660,
        "/programy/pcm660.cebula/pcm660.bur", _binary_pcm660_bin_bz_start, _binary_pcm660_bin_bz_end)) pliki_instalacja_ok = false;
    if (!instaluj_paczke("/programy/kalendarz.cebula/opis.aplikacji",MANIFEST_KALENDARZ,
            AppIdentity::Calendar,_binary_kalendarz_bin_bz_start,_binary_kalendarz_bin_bz_end)) {
        wypisz_log("[KALENDARZ] Nie udalo sie zainstalowac Kalendarza.");
        if (scisla_instalacja) pliki_instalacja_ok = false;
    }

    if (!instaluj_paczke("/programy/grajek.cebula/opis.aplikacji",MANIFEST_GRAJEK,
            AppIdentity::MusicPlayer,_binary_grajek_bin_bz_start,_binary_grajek_bin_bz_end)) {
        wypisz_log("[GRAJEK] Nie udalo sie zainstalowac Grajka.");
        if (scisla_instalacja) pliki_instalacja_ok = false;
    }

    if (!instaluj_paczke(
            "/programy/test_dzwieku.cebula/opis.aplikacji",
            MANIFEST_TEST_DZWIEKU,
            "/programy/test_dzwieku.cebula/test_dzwieku.bur",
            _binary_test_dzwieku_bin_bz_start,
            _binary_test_dzwieku_bin_bz_end)) {
        wypisz_log(
            "[BSP-BLAD] Nie mozna zainstalowac Testu dzwieku.");
    } else {
        wypisz_log(
            "[BSP] Test dzwieku zainstalowany jako .cebula.");
    }


/* TEMP-REPRO instalacja wylaczona na czas testu GUI */

    if (!instaluj_paczke(
            "/programy/kalkulator.cebula/opis.aplikacji",
            MANIFEST_KALKULATORA,
            "/programy/kalkulator.cebula/kalkulator.bur",
            _binary_kalkulator_bin_bz_start,
            _binary_kalkulator_bin_bz_end)) {

        wypisz_log(
            "[BSP-BLAD] Nie mozna zainstalowac Kalkulatora.");
    } else {
        wypisz_log(
            "[BSP] Kalkulator zainstalowany jako .cebula.");
    }

    if (!zapisz_blob_bur(
            "/menedzer_okien.bur",
            _binary_menedzer_okien_bin_bz_start,
            _binary_menedzer_okien_bin_bz_end)) {
        if(scisla_instalacja){pliki_instalacja_ok=false;return;}
        zatrzymaj_start(
            "Nie mozna zainstalowac Menedzera Okien.");
    }

    wypisz_log(
        "[BSP] Menedzer Okien zainstalowany.");
#if BURSZTYN_TESTY_PSF
    // Test granic indirect oraz duzych plikow PSF – strumieniowo
    {
        auto fn_wzorzec64 = [](uint64_t off) -> uint64_t {
            return (off * 6364136223846793005ULL) ^ 0xA5A5A5A5A5A5A5A5ULL;
        };

        auto test_plik_strumieniowy = [&](uint64_t sz, const char* name, const char* prefix_log) {
            char sciezka[64] = {0};
            const char* pref = "/logi/";
            size_t i = 0; while (pref[i] && i < 30) { sciezka[i] = pref[i]; i++; }
            size_t j = 0; while (name[j] && i < 60) { sciezka[i++] = name[j++]; }
            sciezka[i] = '\0';

            const uint32_t CHUNK = 256 * 1024; // 256 KiB bufor testowy
            uint8_t* bufor = static_cast<uint8_t*>(kmalloc(CHUNK));
            if (!bufor) {
                wypisz_log("[PSF-TEST] kmalloc fail");
                return;
            }

            uint32_t istniejacy_rsz = rozmiar_pliku(sciezka);
            bool juz_istnieje = (istniejacy_rsz == sz);

            if (!juz_istnieje) {
                (void)usun_twor(sciezka);
                if (!utworz_plik(sciezka)) {
                    wypisz_log("[PSF-TEST] utworz FAIL");
                    kfree(bufor);
                    return;
                }

                // Zapis strumieniowy deterministycznym wzorcem
                for (uint64_t off = 0; off < sz; off += CHUNK) {
                    uint32_t por = (sz - off > CHUNK) ? CHUNK : static_cast<uint32_t>(sz - off);
                    uint64_t* b64 = reinterpret_cast<uint64_t*>(bufor);
                    uint32_t words = por / sizeof(uint64_t);
                    for (uint32_t w = 0; w < words; ++w) {
                        b64[w] = fn_wzorzec64(off + w * sizeof(uint64_t));
                    }
                    uint32_t tail_start = words * sizeof(uint64_t);
                    if (tail_start < por) {
                        uint64_t tail_val = fn_wzorzec64(off + tail_start);
                        for (uint32_t k = tail_start; k < por; ++k) {
                            bufor[k] = reinterpret_cast<uint8_t*>(&tail_val)[k - tail_start];
                        }
                    }
                    if (!zapisz_fragment_pliku(sciezka, off, reinterpret_cast<const char*>(bufor), por)) {
                        wypisz_log("[PSF-TEST] zapisz_fragment FAIL");
                        kfree(bufor);
                        return;
                    }
                }

                // Flush cache do AHCI
                if (!psf_flush_cache()) {
                    wypisz_log("[PSF-TEST] flush FAIL");
                }
            }

            // Odczyt strumieniowy i weryfikacja byte-for-byte
            bool ok = true;
            for (uint64_t off = 0; off < sz; off += CHUNK) {
                uint32_t por = (sz - off > CHUNK) ? CHUNK : static_cast<uint32_t>(sz - off);
                uint32_t got = 0;
                if (!czytaj_fragment_pliku(sciezka, off, reinterpret_cast<char*>(bufor), por, &got) || got != por) {
                    ok = false;
                    break;
                }
                uint64_t* b64 = reinterpret_cast<uint64_t*>(bufor);
                uint32_t words = por / sizeof(uint64_t);
                for (uint32_t w = 0; w < words; ++w) {
                    if (b64[w] != fn_wzorzec64(off + w * sizeof(uint64_t))) {
                        ok = false;
                        break;
                    }
                }
                if (!ok) break;
                uint32_t tail_start = words * sizeof(uint64_t);
                if (tail_start < por) {
                    uint64_t tail_val = fn_wzorzec64(off + tail_start);
                    for (uint32_t k = tail_start; k < por; ++k) {
                        if (bufor[k] != reinterpret_cast<uint8_t*>(&tail_val)[k - tail_start]) {
                            ok = false;
                            break;
                        }
                    }
                }
                if (!ok) break;
            }

            kfree(bufor);

            if (!ok) {
                wypisz_log("[PSF-TEST] MISMATCH FAIL");
                return;
            }

            char logb[96] = {};
            size_t pi = 0;
            while (prefix_log[pi] && pi < 40) { logb[pi] = prefix_log[pi]; pi++; }
            size_t ni = 0;
            while (name[ni] && pi < 70) { logb[pi++] = name[ni++]; }
            const char* suf = juz_istnieje ? " REBOOT PASS" : " WRITE+READ PASS";
            size_t si = 0;
            while (suf[si] && pi < 95) { logb[pi++] = suf[si++]; }
            logb[pi] = '\0';
            wypisz_log(logb);
        };

        // 1. Direct -> Single indirect boundary: 490*4096 = 2007040
        test_plik_strumieniowy(490ULL * 4096ULL - 1ULL, "d_minus", "[PSF-TEST-BOUNDARY-1] ");
        test_plik_strumieniowy(490ULL * 4096ULL,        "d_exact", "[PSF-TEST-BOUNDARY-1] ");
        test_plik_strumieniowy(490ULL * 4096ULL + 1ULL, "d_plus",  "[PSF-TEST-BOUNDARY-1] ");

        // 2. Single indirect -> Double indirect boundary: (490+512)*4096 = 4104192
        test_plik_strumieniowy((490ULL + 512ULL) * 4096ULL - 1ULL, "s_minus", "[PSF-TEST-BOUNDARY-2] ");
        test_plik_strumieniowy((490ULL + 512ULL) * 4096ULL,        "s_exact", "[PSF-TEST-BOUNDARY-2] ");
        test_plik_strumieniowy((490ULL + 512ULL) * 4096ULL + 1ULL, "s_plus",  "[PSF-TEST-BOUNDARY-2] ");

        // 3. Real Large File Streaming Tests
        test_plik_strumieniowy(4ULL * 1024ULL * 1024ULL,   "4M",   "[PSF-TEST-BIG] ");
        test_plik_strumieniowy(32ULL * 1024ULL * 1024ULL,  "32M",  "[PSF-TEST-BIG] ");
        test_plik_strumieniowy(100ULL * 1024ULL * 1024ULL, "100M", "[PSF-TEST-BIG] ");
        test_plik_strumieniowy(126ULL * 1024ULL * 1024ULL, "126M", "[PSF-TEST-BIG] ");
    }
#endif

    if(planowanie_instalacji)return;   // ponizej sa tylko importy z zapisem; plan niczego nie zapisuje
    importuj_modul_test8k(g_multiboot_info_ptr);
    importuj_galerie_z_modulu(g_multiboot_info_ptr);
    powitanie_punkt_startu();
    importuj_muzyke_z_modulu(g_multiboot_info_ptr);
}

/* =========================================================================
 * LOG RAM
 * ========================================================================= */

void wypisz_ilosc_ram() {
    /*
     * Oryginalny kod liczyl:
     * highest_frame * 4096 / 1 MiB.
     *
     * Dzielenie numeru ramki przez 256 daje ten sam wynik bez ryzyka
     * przepelnienia przy mnozeniu.
     */
    const uint64_t ram_mb =
        najwyzsza_znaleziona_ramka / 256ULL;

    char ram_str[32] = {};

    if (!uint_do_str(
            ram_mb,
            ram_str,
            sizeof(ram_str))) {
        wypisz_log(
            "[PMM] Nie mozna sformatowac rozmiaru RAM.");
        return;
    }

    char komunikat[96] = {};

    if (!dolacz_tekst(
            komunikat,
            sizeof(komunikat),
            "[PMM] Skan pamieci fizycznej. Wykryto: ") ||
        !dolacz_tekst(
            komunikat,
            sizeof(komunikat),
            ram_str) ||
        !dolacz_tekst(
            komunikat,
            sizeof(komunikat),
            " MB RAM")) {

        wypisz_log(
            "[PMM] Pamiec fizyczna wykryta.");
        return;
    }

    wypisz_log(komunikat);
}

} // namespace

// Punkt kontrolny synchronicznego startu: ekran powitalny moze pokazac kolejny
// etap, zanim petla PID 0 przejmie kompozytor. Nieblokujace (powitanie_obsluz_start
// konczy sie natychmiast bez zmiany obrazu); po wlaczeniu wielozadaniowosci
// i po zakonczeniu ekranu powitalnego nie robi nic i nie bierze blokady.
void powitanie_punkt_startu() {
    if (wielozadaniowosc_aktywna || !powitanie_aktywne())
        return;
    zablokuj_ekran();
    (void)powitanie_obsluz_start();
    odblokuj_ekran();
}

// Interfejs dla instalatora (jadro/gui/instalator.cpp): kroki opcjonalnej kopii zdjec na dysk docelowy.
extern "C" bool galeria_instaluj_start(uint64_t mbi, uint64_t* razem) { return galeria_inst_start(mbi, razem); }
extern "C" void galeria_instaluj_step(uint64_t* wykonane, bool* gotowe) { galeria_inst_step(wykonane, gotowe); }
extern "C" void galeria_instaluj_zakoncz() { galeria_inst_zakoncz(); }
// Diagnostyka ostatniego bledu zapisu/weryfikacji plikow systemowych (nullptr = brak bledu).
const InstalacjaPlikow::Diagnoza* kernel_diagnoza_instalacji(){
    return diagnoza_instalacji.etap==InstalacjaPlikow::Etap::Brak?nullptr:&diagnoza_instalacji;
}


    bool kernel_instaluj_system(){
    scisla_instalacja=true;pliki_instalacja_ok=true;liczba_plikow_kontrolnych=0;
    ekran_aplikacja_instalacja_ok=tapety_aplikacja_instalacja_ok=false;
    utworz_drabine_katalogow();
    aktualizacja_przygotuj_system_plikow();
    if(pliki_instalacja_ok)instaluj_wbudowane_programy();
    scisla_instalacja=false;
    return pliki_instalacja_ok&&ekran_aplikacja_instalacja_ok&&
           tapety_aplikacja_instalacja_ok&&liczba_plikow_kontrolnych!=0&&psf_flush_cache();
}
void kernel_zwolnij_plan_instalacji(){
    zamknij_surowe();bufor_rozpakowania.zwolnij();
    zrodla_indeks=0;zrodla_offset=0;zrodla_crc=~0U;zrodla_bajty=0;zrodla_sprawdzone=false;
    planowane_pliki.zwolnij();pliki_kontrolne.zwolnij();segmenty_kontrolne.zwolnij();
    planowane_liczba=planowane_indeks=0;planowane_katalog_indeks=0;planowane_offset=0;
    planowane_bajty=planowane_bajty_razem=0;liczba_plikow_kontrolnych=0;liczba_segmentow_kontrolnych=0;
    plan_sprawdzony=false;instalacja_krokowa=false;
    planowanie_instalacji=scisla_instalacja=false;plan_granica_stosu=0;   // takze po procesie zamknietym w trakcie planowania
}
bool kernel_plan_instalacji_gotowy(){return plan_sprawdzony&&pliki_instalacja_ok&&planowane_liczba!=0;}
// Budowa i kontrola planu bez zapisow. Po sukcesie kontrola zrodel, zapis i weryfikacja nie przydzielaja juz pamieci.
bool kernel_przygotuj_plan_instalacji(uint64_t sektory_bsp){
    using P=InstalacjaPlikow::Przyczyna;
    kernel_zwolnij_plan_instalacji();
    diagnoza_instalacji={};pliki_instalacja_ok=true;
    ekran_aplikacja_instalacja_ok=tapety_aplikacja_instalacja_ok=false;
    scisla_instalacja=true;planowanie_instalacji=true;
    plan_granica_stosu=reinterpret_cast<uintptr_t>(__builtin_frame_address(0));
    instaluj_wbudowane_programy();
    plan_granica_stosu=0;
    planowanie_instalacji=false;scisla_instalacja=false;
    if(!ekran_aplikacja_instalacja_ok)(void)odrzuc_plan(P::BrakZrodla,EKRAN_PROGRAM);
    if(!tapety_aplikacja_instalacja_ok)(void)odrzuc_plan(P::BrakZrodla,"/programy/tapety.cebula");
    InstalacjaPlikow::Zasoby tapety{},potrzebne{};
    uint64_t tapety_bajty=0;uint32_t tapety_pliki=0;
    if(pliki_instalacja_ok&&!tapety_wymagania_instalacji(g_multiboot_info_ptr,&tapety_bajty,&tapety_pliki))
        (void)odrzuc_plan(P::BrakZrodla,"tapety.pak");
    if(pliki_instalacja_ok){
        tapety=InstalacjaPlikow::zasoby_pakietu(tapety_bajty,tapety_pliki);
        ModulMB2 test8k{};   // opcjonalny obraz deweloperski zapisywany przed plikami systemowymi
        if(znajdz_modul_mb2(g_multiboot_info_ptr,"test8k.bmp",&test8k)&&test8k.poprawny){
            tapety.bloki+=InstalacjaPlikow::bloki_pliku(test8k.rozmiar);++tapety.wezly;
        }
        InstalacjaPlikow::Diagnoza d{};
        if(!InstalacjaPlikow::sprawdz_plan(planowane_pliki.dane,planowane_liczba,KATALOGI_SYSTEMOWE,LICZBA_KATALOGOW_SYSTEMOWYCH,
                                           tapety,sektory_bsp,&potrzebne,&d))
            (void)odrzuc_plan(d.przyczyna,d.sciezka,d.oczekiwano,d.odczytano);
    }
    if(pliki_instalacja_ok){
        uint64_t segmenty=0;uint32_t najwiekszy=0;
        for(unsigned i=0;i<planowane_liczba;++i){
            const auto&e=planowane_pliki[i];
            segmenty+=e.size/InstalacjaPlikow::SEGMENT+(e.size%InstalacjaPlikow::SEGMENT!=0);
            if(e.skompresowany&&e.size>najwiekszy)najwiekszy=e.size;
        }
        // Ponad MAKS_SEGMENTOW pliki sa weryfikowane tylko CRC calosci (jak dotad).
        if(segmenty>InstalacjaPlikow::MAKS_SEGMENTOW)segmenty=InstalacjaPlikow::MAKS_SEGMENTOW;
        bool ok=pliki_kontrolne.zapewnij(planowane_liczba,InstalacjaPlikow::MAKS_PLIKOW_PLANU,1)&&
                (!segmenty||segmenty_kontrolne.zapewnij(uint32_t(segmenty),InstalacjaPlikow::MAKS_SEGMENTOW,1));
        if(ok&&najwiekszy)ok=bufor_rozpakowania.zapewnij(najwiekszy,BlobZ::MAKS_ROZMIAR,1);
        if(!ok)(void)odrzuc_plan(P::Pamiec,"(plan)");
    }
    if(!pliki_instalacja_ok){
        if(diagnoza_instalacji.etap==InstalacjaPlikow::Etap::Brak)   // odrzucenie zawsze ma podana przyczyne
            zglos_blad_instalacji(InstalacjaPlikow::Etap::Plan,P::BrakZrodla,"(plan)");
        kernel_zwolnij_plan_instalacji();return false;
    }
    plan_sprawdzony=true;
    galeria_zaplanuj(g_multiboot_info_ptr,potrzebne,sektory_bsp);
    char linia[224]{};
    InstalacjaPlikow::Pisarz w(linia,sizeof(linia));
    w.t("[INSTALL] PLAN OK: files=");w.u(planowane_liczba);w.t("/");w.u(InstalacjaPlikow::MAKS_PLIKOW_PLANU);
    w.t(" bytes=");w.u(planowane_bajty_razem);w.t(" blocks=");w.u(potrzebne.bloki);w.t(" inodes=");w.u(potrzebne.wezly);
    w.t(" heap=");w.u(planowane_pliki.bajty()+pliki_kontrolne.bajty()+segmenty_kontrolne.bajty()+bufor_rozpakowania.bajty());
    wypisz_log(linia);
    return true;
}
bool kernel_sprawdz_zrodla_step(uint64_t* wykonane,uint64_t* razem,bool* gotowe){
    using P=InstalacjaPlikow::Przyczyna;
    if(gotowe)*gotowe=false;
    if(razem)*razem=planowane_bajty_razem;
    if(wykonane)*wykonane=zrodla_bajty;
    if(!kernel_plan_instalacji_gotowy())return false;
    if(zrodla_sprawdzone){if(gotowe)*gotowe=true;return true;}
    constexpr uint32_t PORCJA=64*1024;
    auto&e=planowane_pliki[zrodla_indeks];
    const uint32_t n=e.size-zrodla_offset<PORCJA?e.size-zrodla_offset:PORCJA;
    const bool ostatnia=zrodla_offset+n==e.size;
    if(e.skompresowany){
        const auto* zrodlo=reinterpret_cast<const uint8_t*>(e.data);
        if(zrodla_offset==0){
            uint32_t surowy=0;
            if(!BlobZ::rozmiar_surowy(zrodlo,e.koniec,&surowy)||surowy!=e.size)return odrzuc_plan(P::Rozpakowanie,e.path);
            if(bufor_rozpakowania.pojemnosc<e.size)return odrzuc_plan(P::Pamiec,e.path);
            if(!BlobZ::otworz(planowany_strumien,zrodlo,e.koniec,bufor_rozpakowania.dane,e.size))
                return odrzuc_plan(P::Rozpakowanie,e.path);
        }
        // Ostatnia porcja: koniec strumienia, dokladny rozmiar, Adler-32 i CRC-32 calego programu.
        if(!(ostatnia?BlobZ::zakoncz(planowany_strumien):BlobZ::dalej(planowany_strumien,zrodla_offset+n)))
            return odrzuc_plan(P::Rozpakowanie,e.path);
        if(ostatnia)e.zrodlo=InstalacjaPlikow::Zrodlo{BlobZ::le32(zrodlo+8),true};
    }else{
        zrodla_crc=InstalacjaPlikow::crc32_dalej(zrodla_crc,reinterpret_cast<const uint8_t*>(e.data)+zrodla_offset,n);
        if(ostatnia){
            if(e.zrodlo.znane&&e.zrodlo.crc!=~zrodla_crc)return odrzuc_plan(P::ZrodloZmienione,e.path,e.zrodlo.crc,~zrodla_crc);
            // Ustawienia sa modulem rozruchowym bez wlasnej sumy; jadro zna ich SHA-256 (ta sama kontrola co przy starcie).
            if(InstalacjaPlikow::rowne_sciezki(e.path,"/programy/ustawienia.cebula/ustawienia.bur")&&
               !tozsamosc_systemowa_zweryfikuj(e.path,reinterpret_cast<const uint8_t*>(e.data),e.size))
                return odrzuc_plan(P::Crc,e.path);
            e.zrodlo=InstalacjaPlikow::Zrodlo{~zrodla_crc,true};   // zapis musi odtworzyc dokladnie te bajty
        }
    }
    zrodla_offset+=n;zrodla_bajty+=n;
    if(ostatnia){
        zrodla_offset=0;zrodla_crc=~0U;
        if(++zrodla_indeks==planowane_liczba)zrodla_sprawdzone=true;
    }
    if(wykonane)*wykonane=zrodla_bajty;
    if(gotowe)*gotowe=zrodla_sprawdzone;
    return true;
}
const char* kernel_opis_galerii(){return opis_galerii;}
bool kernel_instaluj_system_start(uint64_t* razem){
    if(razem)*razem=0;
    if(!kernel_plan_instalacji_gotowy()||!zrodla_sprawdzone)return false;
    planowane_indeks=0;planowane_katalog_indeks=0;planowane_offset=0;planowane_bajty=0;
    liczba_plikow_kontrolnych=0;liczba_segmentow_kontrolnych=0;diagnoza_instalacji={};
    importuj_modul_test8k(g_multiboot_info_ptr);   // opcjonalny obraz deweloperski, poza planem
    instalacja_krokowa=true;
    if(razem)*razem=planowane_bajty_razem;
    return true;
}
bool kernel_instaluj_system_step(uint64_t* wykonane,uint32_t* pliki,uint32_t* wszystkie,bool* gotowe){
    if(wykonane)*wykonane=planowane_bajty;
    if(pliki)*pliki=planowane_indeks;
    if(wszystkie)*wszystkie=planowane_liczba;
    if(gotowe)*gotowe=false;
    if(!instalacja_krokowa||!pliki_instalacja_ok)return false;
    if(planowane_indeks==0&&planowane_offset==0&&planowane_bajty==0&&planowane_katalog_indeks<sizeof(KATALOGI_SYSTEMOWE)/sizeof(KATALOGI_SYSTEMOWE[0])){
        const char* katalog=KATALOGI_SYSTEMOWE[planowane_katalog_indeks];
        if(!zapewnij_katalog_startowy(katalog)){
            log_blad_pliku_instalacji(katalog,"mkdir error=psf-create-or-verify");
            zglos_blad_instalacji(InstalacjaPlikow::Etap::Katalogi,InstalacjaPlikow::Przyczyna::Katalog,katalog);
            planowane_katalog_indeks=0;pliki_instalacja_ok=false;return false;
        }
        if(!psf_flush_cache()){
            log_blad_pliku_instalacji(katalog,"mkdir-flush error=psf-flush");
            zglos_blad_instalacji(InstalacjaPlikow::Etap::Katalogi,InstalacjaPlikow::Przyczyna::Flush,katalog);
            planowane_katalog_indeks=0;pliki_instalacja_ok=false;return false;
        }
        ++planowane_katalog_indeks;
        return true;
    }
    if(planowane_indeks==planowane_liczba){
        const bool ok=psf_flush_cache();instalacja_krokowa=false;bufor_rozpakowania.zwolnij();
        if(gotowe)*gotowe=ok;
        return ok;
    }
    auto&e=planowane_pliki[planowane_indeks];
    // Skompresowany blob: bufor na caly plik (wymagany przez odwolania wstecz
    // DEFLATE), ale kazdy krok rozpakowuje tylko porcje, ktora zaraz zapisze,
    // wiec krok nie blokuje CPU na czas dekompresji calego pliku.
    // Bufor nalezy do jednego pliku; nowy plik (albo ponowiony plan) zawsze
    // otwiera strumien od poczatku.
    if(planowane_surowe&&(planowane_offset==0||planowane_surowe_indeks!=planowane_indeks))zamknij_surowe();
    if(e.skompresowany&&!planowane_surowe){
        uint32_t n=0;
        const auto* zrodlo=reinterpret_cast<const uint8_t*>(e.data);
        if(!BlobZ::rozmiar_surowy(zrodlo,e.koniec,&n)||n!=e.size||planowane_offset!=0){log_blad_pliku_instalacji(e.path,"unpack");
            zglos_blad_instalacji(InstalacjaPlikow::Etap::Zapis,InstalacjaPlikow::Przyczyna::Rozpakowanie,e.path,planowane_offset);
            pliki_instalacja_ok=false;return false;}
        planowane_surowe=n<=bufor_rozpakowania.pojemnosc?bufor_rozpakowania.dane:nullptr;
        if(!planowane_surowe){
            zglos_blad_instalacji(InstalacjaPlikow::Etap::Zapis,InstalacjaPlikow::Przyczyna::Pamiec,e.path,0,0,n);
            pliki_instalacja_ok=false;return false;
        }
        if(!BlobZ::otworz(planowany_strumien,zrodlo,e.koniec,planowane_surowe,n)){
            zamknij_surowe();log_blad_pliku_instalacji(e.path,"unpack");
            zglos_blad_instalacji(InstalacjaPlikow::Etap::Zapis,InstalacjaPlikow::Przyczyna::Rozpakowanie,e.path);
            pliki_instalacja_ok=false;return false;
        }
        planowane_surowe_indeks=planowane_indeks;
    }
    const char* dane=e.skompresowany?reinterpret_cast<const char*>(planowane_surowe):e.data;
    if(planowane_offset==0){
        (void)usun_twor(e.path);
        if(!utworz_plik(e.path)){
            log_blad_pliku_instalacji(e.path,"create");
            zglos_blad_instalacji(InstalacjaPlikow::Etap::Zapis,InstalacjaPlikow::Przyczyna::Utworzenie,e.path);
            zamknij_surowe();pliki_instalacja_ok=false;return false;
        }
    }
    constexpr uint32_t PORCJA=4*1024;
    static_assert(PORCJA<=4096,"SYSTEMFILES STEP nie moze przekroczyc jednego bloku BSP2");
    uint32_t n=e.size-planowane_offset;if(n>PORCJA)n=PORCJA;
    if(e.skompresowany){
        // Ostatnia porcja konczy strumien: Adler-32 + CRC-32 calego pliku
        // musza sie zgadzac, zanim plik zostanie uznany za zapisany.
        bool ostatnia=planowane_offset+n==e.size;
        bool ok=ostatnia?BlobZ::zakoncz(planowany_strumien):BlobZ::dalej(planowany_strumien,planowane_offset+n);
        if(!ok||planowany_strumien.s.dl<planowane_offset+n){
            wypisz_log("[BSP-BLAD] Uszkodzony skompresowany blob aplikacji (CRC/Adler/rozmiar).");
            log_blad_pliku_instalacji(e.path,"unpack",planowane_offset,n);
            zglos_blad_instalacji(InstalacjaPlikow::Etap::Zapis,InstalacjaPlikow::Przyczyna::Rozpakowanie,e.path,planowane_offset,n);
            zamknij_surowe();(void)usun_twor(e.path);pliki_instalacja_ok=false;return false;
        }
    }
    if(n&&!zapisz_fragment_pliku(e.path,planowane_offset,dane+planowane_offset,n)){
        log_blad_pliku_instalacji(e.path,"write",planowane_offset,n);
        zglos_blad_instalacji(InstalacjaPlikow::Etap::Zapis,InstalacjaPlikow::Przyczyna::Zapis,e.path,planowane_offset,n);
        zamknij_surowe();(void)usun_twor(e.path);pliki_instalacja_ok=false;return false;
    }
    if(!psf_flush_cache()){
        log_blad_pliku_instalacji(e.path,"flush",planowane_offset,n);
        zglos_blad_instalacji(InstalacjaPlikow::Etap::Zapis,InstalacjaPlikow::Przyczyna::Flush,e.path,planowane_offset,n);
        zamknij_surowe();(void)usun_twor(e.path);pliki_instalacja_ok=false;return false;
    }
    // CRC calego pliku i segmentow 64 KiB z dokladnie tych bajtow, ktore zostaly zapisane.
    if(planowane_offset==0)InstalacjaPlikow::rejestr_start(rejestr_pliku_instalacji,liczba_segmentow_kontrolnych);
    InstalacjaPlikow::rejestr_dodaj(rejestr_pliku_instalacji,reinterpret_cast<const uint8_t*>(dane+planowane_offset),n,
                                    segmenty_kontrolne.dane,&liczba_segmentow_kontrolnych,segmenty_kontrolne.pojemnosc);
    planowane_offset+=n;planowane_bajty+=n;
    if(planowane_offset==e.size){
        if(liczba_plikow_kontrolnych>=pliki_kontrolne.pojemnosc){
            zglos_blad_instalacji(InstalacjaPlikow::Etap::Zapis,InstalacjaPlikow::Przyczyna::Limit,e.path);
            pliki_instalacja_ok=false;return false;}
        auto&k=pliki_kontrolne[liczba_plikow_kontrolnych++];
        InstalacjaPlikow::rejestr_zakoncz(rejestr_pliku_instalacji,k,e.path,e.size,
                                          segmenty_kontrolne.dane,&liczba_segmentow_kontrolnych,segmenty_kontrolne.pojemnosc);
        zamknij_surowe();
        // Zapisane bajty musza byc bajtami zrodla z chwili planowania; inaczej oczekiwane CRC weryfikacji
        // pochodziloby z pamieci zmienionej w trakcie zapisu (zrodlo != dysk != CRC).
        if(!InstalacjaPlikow::zrodlo_zgodne(e.zrodlo,k)){
            log_blad_pliku_instalacji(e.path,"source-changed");
            zglos_blad_instalacji(InstalacjaPlikow::Etap::Zapis,InstalacjaPlikow::Przyczyna::ZrodloZmienione,e.path,
                                  0,e.size,e.zrodlo.crc,k.crc);
            --liczba_plikow_kontrolnych;(void)usun_twor(e.path);pliki_instalacja_ok=false;return false;
        }
        ++planowane_indeks;planowane_offset=0;
    }
    if(wykonane)*wykonane=planowane_bajty;
    if(pliki)*pliki=planowane_indeks;
    return true;
}
uint32_t kernel_liczba_plikow_instalacji(){return liczba_plikow_kontrolnych;}
bool kernel_weryfikuj_system(){
    char buf[4096];
    if(!pliki_instalacja_ok||!ekran_aplikacja_instalacja_ok||
       !tapety_aplikacja_instalacja_ok||liczba_plikow_kontrolnych==0)return false;
    for(unsigned i=0;i<liczba_plikow_kontrolnych;++i){const auto&e=pliki_kontrolne[i];
        if(rozmiar_pliku(e.sciezka)!=e.rozmiar)return false;
        uint32_t c=~0U;
        for(uint32_t off=0;off<e.rozmiar;){uint32_t n=e.rozmiar-off>sizeof(buf)?sizeof(buf):e.rozmiar-off,got=0;
            if(!czytaj_fragment_pliku(e.sciezka,off,buf,n,&got)||got!=n)return false;
            for(uint32_t j=0;j<n;++j){c^=uint8_t(buf[j]);for(unsigned k=0;k<8;++k)c=(c>>1)^(0xEDB88320U&(0U-(c&1)));}off+=n;}
        if(~c!=e.crc)return false;
    }
    return true;
}
InstalacjaPlikow::Weryfikacja weryfikacja_stan{};
uint8_t weryfikacja_buf[InstalacjaPlikow::PORCJA];
const InstalacjaPlikow::Odczyt odczyt_weryfikacji{
    [](const char* p,uint64_t* r){psf_metadane m{};if(!pobierz_metadane_tworu(p,&m)||m.typ!=TYP_PLIK)return false;*r=m.rozmiar;return true;},
    [](const char* p,uint64_t off,void* b,uint32_t n,uint32_t* got){return czytaj_fragment_pliku(p,off,static_cast<char*>(b),n,got);},
    [](const char* p,uint64_t blok,uint64_t* lba){return psf_lba_bloku_pliku(p,blok,lba);},
    [](){return psf_zapis_trwaly_aktywny();},
    [](){return psf_porzuc_czyste_bloki_cache();},
    []()->uint64_t{return hpet_dostepny()?czas_monotoniczny_us():0;},
    [](){return psf_ostatni_flush_ok();},
};
bool kernel_weryfikuj_system_start(uint64_t* razem){
    if(!pliki_instalacja_ok||!ekran_aplikacja_instalacja_ok||
       !tapety_aplikacja_instalacja_ok||liczba_plikow_kontrolnych==0)return false;
    if(plan_sprawdzony&&liczba_plikow_kontrolnych!=planowane_liczba)return false;   // kazdy plik planu ma dane kontrolne
    uint64_t total=0;for(unsigned i=0;i<liczba_plikow_kontrolnych;++i){
        if(total>UINT64_MAX-pliki_kontrolne[i].rozmiar)return false;
        total+=pliki_kontrolne[i].rozmiar;
    }
    // Odczyt z NOSNIKA: faza metadanych (psf_weryfikuj_dysk_step, wykonywana przed ta faza) porownuje wszystkie
    // bloki metadanych z dyskiem i konczy sie wyczysc_cache_blokow(), wiec pliki systemowe sa czytane z dysku.
    weryfikacja_stan={};if(razem)*razem=total;return true;
}
// Jedna porcja 4 KiB: rozmiar, odczyt i CRC-32 (segmentu 64 KiB i calego pliku) wzgledem zapisanych bajtow.
// Pierwsza niezgodnosc -> diagnoza_instalacji (plik, oczekiwano/odczytano, blok, LBA) + linia [INSTALL DIAG].
bool kernel_weryfikuj_system_step(uint64_t* wykonane,bool* gotowe){
    const bool ok=InstalacjaPlikow::weryfikuj_krok(weryfikacja_stan,pliki_kontrolne.dane,liczba_plikow_kontrolnych,
        segmenty_kontrolne.dane,odczyt_weryfikacji,weryfikacja_buf,gotowe,&diagnoza_instalacji);
    if(wykonane)*wykonane=weryfikacja_stan.bajty;
    if(ok&&gotowe&&*gotowe){
        char linia[160]="[INSTALL] VERIFY files OK: files=";size_t p=sizeof("[INSTALL] VERIFY files OK: files=")-1;
        auto u=[&](uint64_t v){char d[21];int n=0;do{d[n++]=char('0'+v%10);v/=10;}while(v&&n<20);while(n&&p+1<sizeof(linia))linia[p++]=d[--n];};
        auto t=[&](const char*x){while(*x&&p+1<sizeof(linia))linia[p++]=*x++;};
        u(liczba_plikow_kontrolnych);t(" bytes=");u(weryfikacja_stan.bajty);t(" segments=");u(liczba_segmentow_kontrolnych);
        t(" max_read_us=");u(weryfikacja_stan.maks_czas_us);linia[p]=0;
        wypisz_log(linia);
    }
    if(!ok){
        using P=InstalacjaPlikow::Przyczyna;
        const P p=diagnoza_instalacji.przyczyna;
        log_blad_pliku_instalacji(diagnoza_instalacji.sciezka,                 // znaczniki [EKRAN]/[TAPETA] jak dotad
            p==P::Crc?"verify-crc error=mismatch":p==P::Odczyt?"verify-read":"verify-size error=mismatch",
            uint32_t(diagnoza_instalacji.offset),uint32_t(diagnoza_instalacji.dlugosc));
        char linia[384];
        InstalacjaPlikow::linia_logu(diagnoza_instalacji,linia,sizeof(linia));
        wypisz_log(linia);
    }
    return ok;
}

static uint64_t t_kernel_ready_us = 0;
static bool system_pulpit_gotowy = false;

extern "C" bool system_potwierdz_gotowosc_pulpitu(int pid) {
    if (pid <= 0 || pid >= static_cast<int>(MAKS_PROCESOW)) {
        return false;
    }

    // Walidacja aktywnej, widocznej warstwy bazowej pulpitu nalezacej do procesu
    warstwa_obrazu* w = pobierz_warstwe(pid);
    if (!w) return false;
    if (w->pid != pid) return false;
    if (!w->aktywna) return false;
    if (w->z_order != 0) return false;
    if (w->x != 0 || w->y != 0) return false;
    if (w->bufor_pikseli == nullptr) return false;
    if (!skladacz_obrazu_czy_widoczna(pid)) return false;

    const int screen_w = grafika_pobierz_szerokosc();
    const int screen_h = grafika_pobierz_wysokosc();
    if (screen_w <= 0 || screen_h <= 0) return false;
    if (w->szerokosc < screen_w || w->wysokosc < screen_h) return false;

    // Idempotentny rygiel: CAS zapewnia, ze przejscie w stan gotowosci nastapi dokladnie raz
    bool oczekiwana = false;
    if (!__atomic_compare_exchange_n(&system_pulpit_gotowy, &oczekiwana, true,
                                      false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        // Pulpit zostal juz potwierdzony; powtorne wywolanie przez uprawniony proces to idempotentny no-op.
        return true;
    }

    powitanie_pulpit_gotowy(grafika_czy_tapeta(),pid);
    virtio_input_set_desktop_ready(true);

    // The splash may have hidden both cursor backends. Queue a same-position
    // cursor transaction so the first stationary pointer is painted
    // immediately after the desktop becomes interactive.
    int cursor_x = 0;
    int cursor_y = 0;
    grafika_pobierz_pozycje_kursora(&cursor_x, &cursor_y);
    skladacz_obrazu_oznacz_ruch_kursora(cursor_x, cursor_y, cursor_x, cursor_y);

    // Dokoncz pierwsze pelne zlozenie i flush pulpitu na scanout
    zablokuj_ekran();
    skladacz_obrazu_obsluz_dirty();
    odblokuj_ekran();

    const uint64_t t_desktop_ready_us = hpet_dostepny() ? czas_monotoniczny_us() : 0;
    const uint64_t delta_us = (t_desktop_ready_us >= t_kernel_ready_us && t_kernel_ready_us > 0)
                                  ? (t_desktop_ready_us - t_kernel_ready_us)
                                  : 0;

    char tel[128] = "[BOOT-TELEMETRY] kernel_ready_time_us=";
    char num[32] = {};
    uint_do_str(t_kernel_ready_us, num, sizeof(num));
    dolacz_tekst(tel, sizeof(tel), num);
    dolacz_tekst(tel, sizeof(tel), " desktop_ready_time_us=");
    uint_do_str(t_desktop_ready_us, num, sizeof(num));
    dolacz_tekst(tel, sizeof(tel), num);
    dolacz_tekst(tel, sizeof(tel), " delta_us=");
    uint_do_str(delta_us, num, sizeof(num));
    dolacz_tekst(tel, sizeof(tel), num);
    wypisz_log(tel);

    wypisz_log("[SYSTEM] Pulpit gotowy.");
    wypisz_log("System operacyjny gotowy!");
#if BURSZTYN_DIAG_SHM_6S4
    g_diag6s4_oczekuje = true;   // Faza 6-S.4, wylacznie wariant diagnostyczny: test w petli PID 0
#endif
#if defined(BURSZTYN_TEST_WX) && BURSZTYN_TEST_WX && defined(BURSZTYN_TEST_4CS2) && BURSZTYN_TEST_4CS2
    {   // Faza 4C-S2, wylacznie wariant testowy (vmm.cpp): sondy, kontrole audytu globalnego, stres cyklu zycia.
        vmm_test_4cs2_audyt_kamien("4CS2-AUDYT-PULPIT pulpit gotowy");
        vmm_test_4cs2_sondy();
        static const int etapy_audytu[5] = {1, 2, 3, 4, 0};
        for (int etap : etapy_audytu) vmm_test_4cs2_audyt(etap);
        g_diag4cs2_stres_oczekuje = true;   // stres i znacznik konca: petla PID 0 (start_jadra)
    }
#elif defined(BURSZTYN_TEST_WX) && BURSZTYN_TEST_WX
    {   // Faza 4C-D, wylacznie wariant testowy: TLB i natywne kontrole negatywne audytora (vmm.cpp).
        vmm_test_tlb_4cd();
        vmm_test_mutacja_4cd(1);
        vmm_test_mutacja_4cd(2);
        const bool nowy = bws_uruchom_program_z_pliku("/programy/kalkulator.cebula/kalkulator.bur", PZB_UZYTKOWNIK, 0, false);
        wypisz_log(nowy ? "[SONDA-WX] MUTACJA-3: nowy proces utworzony po mutacji" : "[SONDA-WX] MUTACJA-3: BLAD uruchomienia");
        vmm_test_mutacja_4cd(3);
        vmm_test_mutacja_4cd(0);
        wypisz_log("[SONDA-WX] MUTACJE ZAKONCZONE");
    }
#endif
#if defined(BURSZTYN_TEST_RING3_SONDY) && BURSZTYN_TEST_RING3_SONDY
    extern void diag_ring3_sondy_uruchom_zewn();
    diag_ring3_sondy_uruchom_zewn();
#endif
    aktualizacja_potwierdz_rozruch();
    diag_desktop_ready();

    return true;
}

/* =========================================================================
 * KERNEL MAIN
 * ========================================================================= */

#ifndef BURSZTYN_DIAG_SHM_6S4
#define BURSZTYN_DIAG_SHM_6S4 0
#endif
#if BURSZTYN_DIAG_SHM_6S4
/*
 * Faza 6-S.4 - WYLACZNIE wariant diagnostyczny (nie produkcja): natywny test cyklu zycia SHM i sprzatania procesu.
 * Petla PID 0 (planista dziala, sprzatanie odroczone w kontekscie timera). Produkcyjne sciezki: BWS 64..67 z Ring 3
 * (fikstura narzedzia/fixtures/shm_6s4_program.cpp jako test.bur), scheduler_zazadaj_zakonczenia (BWS 97),
 * zakonczenie po wyjatku, BWS 32. Instrumentacja: przyznanie dostepu (zamiast IPC), odczyty diagnostyczne i hak
 * przed zwolnieniem ramki SHM (VmmDiagMapowaniaRamki - niezalezny przeglad tablic stron).
 */
extern "C" int loader_ostatni_pid_uruchomiony(void);
extern "C" bool bws_diag6s4_obiekt_tworcy(int pid, uint64_t* handle, uint32_t* stron, uint64_t* pa, uint32_t pa_max);
extern "C" bool bws_diag6s4_stan(uint64_t handle, uint32_t* mapowania);
extern "C" bool bws_diag6s4_przyznaj_dostep(uint64_t handle, int pid);
extern "C" uint32_t bws_diag6s4_rekordy_procesu(int pid);
extern "C" void bws_diag6s4_liczniki(uint64_t* zwolnione, uint64_t* naruszenia, uint64_t* naruszenie_va, uint64_t* zajete);
extern "C" uint32_t VmmDiagMapowaniaRamki(uint64_t pa, uint64_t* pierwszy_va);
extern "C" bool VmmDiagPrzestrzenZarejestrowana(void* pml4);
extern "C" uint64_t pmm_odmowy_straznika_zwalniania();
bool CzyRamkaWolna(uint64_t adres_fizyczny);
#include "diag6s4_wyrocznia.h"
/*
 * Faza 6-S.4-R (poprawki diagnostyki po kvm-1):
 *  - konwencja: KAZDE oczekiwanie wykonywane najpierw, potem wartosci zapisywane do zmiennych lokalnych, potem
 *    asercja - wypisywane a=/b= opisuja dokladnie stan oceniany przez asercje (kvm-1: nieokreslona kolejnosc
 *    argumentow wypisywala wartosci sprzed oczekiwania),
 *  - cykl przestrzeni: N przed uruchomieniem, N + 1 podczas zycia, N po sprzataniu + rejestracja TEJ przestrzeni
 *    (diag6s4_wyrocznia.h); kvm-1 oczekiwalo blednie N - 1,
 *  - pliki fikstury i trwale alokacje diagnostyczne przed migawka bazowa; migawki ramek na etapach; druga (rozgrzana)
 *    powtorka scenariuszy do bilansu ramek,
 *  - bezpieczne natywne odmowy VMM (null, baza, niezarejestrowany wskaznik) bez zmian stanu produkcyjnego.
 */
namespace Diag6s4 {
static uint32_t sprawdzen = 0, bledow = 0;
static char linia[240];
static size_t n = 0;
static void s(const char* x) { while (*x && n + 1 < sizeof linia) linia[n++] = *x++; linia[n] = 0; }
static void h(uint64_t v) { s("0x"); for (int i = 15; i >= 0; --i) if (n + 1 < sizeof linia) linia[n++] = "0123456789abcdef"[(v >> (4 * i)) & 15]; linia[n] = 0; }
static void d(uint64_t v) { char t[24]; int k = 0; do { t[k++] = char('0' + v % 10); v /= 10; } while (v); while (k) { char c[2] = {t[--k], 0}; s(c); } }
static void start() { n = 0; linia[0] = 0; s("[6S4-KVM] "); }
static void wypisz() { wypisz_log(linia); }
static void spij_ms(uint64_t ms) { const uint64_t t0 = czas_monotoniczny_ns(); while (czas_monotoniczny_ns() - t0 < ms * 1000000ULL) asm volatile("pause"); }
// a i b MUSZA byc wartosciami juz zapisanymi przez wywolujacego (zmienne lokalne), nie wyrazeniami z efektami.
static void sprawdz(bool ok, const char* nazwa, uint64_t a = 0, uint64_t b = 0) {
    ++sprawdzen; if (!ok) ++bledow;
    start(); s(ok ? "OK " : "BLAD "); s(nazwa); s(" a="); h(a); s(" b="); h(b); wypisz();
}
template <class F> static bool czekaj(F warunek, uint64_t ms) {
    const uint64_t t0 = czas_monotoniczny_ns();
    while (!warunek()) { if (czas_monotoniczny_ns() - t0 > ms * 1000000ULL) return false; spij_ms(10); }
    return true;
}
static int stan(int pid) { return tablica_procesow[pid].stan; }
static bool zywy(int pid) { return pid > 0 && stan(pid) != PROCES_PUSTY && stan(pid) != PROCES_KONCZACY; }
static char obraz[512 * 1024];
static uint32_t rozmiar = 0;
static const char* const SCIEZKI[4] = {"/programy/test.cebula/s6s4a.bur", "/programy/test.cebula/s6s4b.bur",
                                       "/programy/test.cebula/s6s4c.bur", "/programy/test.cebula/s6s4d.bur"};
static int uruchom(const char* sciezka, const char* arg) {
    if (!bws_uruchom_program_z_pliku_z_argumentem(sciezka, PZB_UZYTKOWNIK, PRAWO_GUI, false, arg)) return -1;
    return loader_ostatni_pid_uruchomiony();
}
static uint64_t licznik(uint64_t pa, unsigned slowo) {
    const volatile uint64_t* m = static_cast<const volatile uint64_t*>(FizycznyZakresDoWirtualnego(pa, 4096));
    return m ? m[slowo] : 0;
}
static void liczniki(uint64_t* zw, uint64_t* na) { uint64_t va = 0, zaj = 0; bws_diag6s4_liczniki(zw, na, &va, &zaj); }
static uint32_t mapowania_ramki(uint64_t pa) { return VmmDiagMapowaniaRamki(pa, nullptr); }
static bool zarejestrowana(void* p) { return p && VmmDiagPrzestrzenZarejestrowana(p); }

// Migawka zasobow fizycznych (bilans ramek): caly sledzony zakres PMM (4 GiB) i zakres alokowalny (< 1 GiB).
struct Migawka { uint64_t wolne, dostepne, wolne_1g, heap, przestrzenie, regiony, zapieczetowane, tablice_netto, kwarantanna, zw_shm, shm_zajete; };
static uint64_t wolne_ponizej_1g() {
    uint64_t w = 0;
    for (uint64_t pa = 0x100000ULL; pa < 0x40000000ULL; pa += 4096) w += CzyRamkaWolna(pa) ? 1U : 0U;
    return w;
}
static Migawka migawka(const char* etykieta) {
    Migawka m{};
    uint64_t st[10] = {};
    VmmDiagStatystykiRamekKodu(st);
    uint64_t zw = 0, na = 0, va = 0, zaj = 0;
    bws_diag6s4_liczniki(&zw, &na, &va, &zaj);
    m.wolne = pmm_pobierz_wolne_ramki(); m.dostepne = pmm_pobierz_dostepne_ramki(); m.wolne_1g = wolne_ponizej_1g();
    m.heap = heap_zajete_bajty(); m.przestrzenie = VmmDiagLiczbaPrzestrzeni();
    m.regiony = st[0]; m.zapieczetowane = st[1]; m.kwarantanna = st[5]; m.tablice_netto = st[8] - st[9];
    m.zw_shm = zw; m.shm_zajete = zaj;
    start(); s("MIGAWKA "); s(etykieta); s(" wolne="); d(m.wolne); s(" wolne_1g="); d(m.wolne_1g); s(" dostepne="); d(m.dostepne);
    s(" tablice_netto="); d(m.tablice_netto); s(" regiony="); d(m.regiony); s(" zapieczetowane="); d(m.zapieczetowane);
    s(" kwarantanna="); d(m.kwarantanna); s(" heap="); d(m.heap); s(" przestrzenie="); d(m.przestrzenie);
    s(" zwolnione_shm="); d(m.zw_shm); s(" shm_zajete="); d(m.shm_zajete); wypisz();
    return m;
}
static void roznica(const char* etykieta, const Migawka& a, const Migawka& b) {
    auto sd = [](int64_t v) { if (v < 0) { s("-"); d(uint64_t(-v)); } else { s("+"); d(uint64_t(v)); } };
    start(); s("BILANS "); s(etykieta); s(" d_wolne="); sd(int64_t(b.wolne - a.wolne)); s(" d_wolne_1g="); sd(int64_t(b.wolne_1g - a.wolne_1g));
    s(" d_tablice_netto="); sd(int64_t(b.tablice_netto - a.tablice_netto)); s(" d_regiony="); sd(int64_t(b.regiony - a.regiony));
    s(" d_zapieczetowane="); sd(int64_t(b.zapieczetowane - a.zapieczetowane)); s(" d_heap="); sd(int64_t(b.heap - a.heap));
    s(" d_przestrzenie="); sd(int64_t(b.przestrzenie - a.przestrzenie)); s(" d_kwarantanna="); sd(int64_t(b.kwarantanna - a.kwarantanna)); wypisz();
}

// Zakonczenie procesu bedacego jedynym/ostatnim uczestnikiem obiektu (C: wyjatek, D: zwykle bez unmap).
static void scenariusz_jedyny(const char* nazwa, const char* sciezka, char rola, uint32_t oczekiwane_strony) {
    uint64_t zw0 = 0, na0 = 0; liczniki(&zw0, &na0);
    const uint64_t przestrzenie_przed = VmmDiagLiczbaPrzestrzeni();
    char arg[2] = {rola, 0};
    const int pid = uruchom(sciezka, arg);
    sprawdz(pid > 0, nazwa, uint64_t(pid));
    if (pid <= 0) return;
    uint64_t hnd = 0, pa[4] = {}; uint32_t stron = 0;
    const bool jest = czekaj([&] { return bws_diag6s4_obiekt_tworcy(pid, &hnd, &stron, pa, 4) && bws_diag6s4_rekordy_procesu(pid) >= 1; }, 10000);
    sprawdz(jest && stron == oczekiwane_strony, "obiekt-utworzony", stron, hnd);
    void* const przestrzen = tablica_procesow[pid].przestrzen_adresowa;
    const uint64_t przestrzenie_zywy = VmmDiagLiczbaPrzestrzeni();
    const bool zar_zywy = zarejestrowana(przestrzen);
    const uint32_t mp = mapowania_ramki(pa[0]);
    sprawdz(mp >= 1, "mapowanie-zywe-przed-zakonczeniem", mp);
    const bool koniec = czekaj([&] { return stan(pid) == PROCES_PUSTY; }, 15000);
    const int st = stan(pid);
    sprawdz(koniec, "slot-zwolniony", uint64_t(st));
    uint64_t zw1 = 0, na1 = 0; liczniki(&zw1, &na1);
    const bool ob = bws_diag6s4_stan(hnd, nullptr);
    sprawdz(!ob, "obiekt-zwolniony", hnd);
    sprawdz(zw1 - zw0 == oczekiwane_strony, "ramki-zwolnione-przez-shm", zw1 - zw0, oczekiwane_strony);
    sprawdz(na1 == na0, "brak-zwolnienia-zmapowanej-ramki", na1 - na0);
    const uint64_t przestrzenie_po = VmmDiagLiczbaPrzestrzeni();
    const bool zar_po = zarejestrowana(przestrzen);
    const Diag6s4Wyrocznia::CyklPrzestrzeni c{przestrzenie_przed, przestrzenie_zywy, przestrzenie_po, zar_zywy, zar_po, przestrzen != nullptr};
    const uint32_t m = Diag6s4Wyrocznia::ocen(c);
    sprawdz(!(m & Diag6s4Wyrocznia::BLAD_ZAREJESTROWANA_PO), "brak-zarejestrowanej-przestrzeni", reinterpret_cast<uint64_t>(przestrzen), zar_po);
    // Poprawiona semantyka kvm-1 "licznik-przestrzeni": po sprzataniu N (zmierzone przed uruchomieniem), nie N - 1.
    sprawdz(!(m & Diag6s4Wyrocznia::BLAD_LICZNIK_PO), "licznik-przestrzeni", przestrzenie_po, przestrzenie_przed);
    sprawdz(!(m & Diag6s4Wyrocznia::BLAD_LICZNIK_ZYWY), "licznik-przestrzeni-zywy", przestrzenie_zywy, przestrzenie_przed);
    sprawdz(!(m & (Diag6s4Wyrocznia::BLAD_ZAREJESTROWANA_ZYWY | Diag6s4Wyrocznia::BLAD_WSKAZNIK)), "przestrzen-zarejestrowana-zywa",
            reinterpret_cast<uint64_t>(przestrzen), zar_zywy);
    for (uint32_t p = 0; p < stron && p < 4; ++p) { const uint32_t ml = mapowania_ramki(pa[p]); sprawdz(ml == 0, "brak-lisci-ramki", pa[p], ml); }
}

// Wielu uczestnikow: tworca A (dwa mapowania), uczestnik B; wymuszone zakonczenie A, potem B (ostatni).
static void scenariusz_wielu(uint64_t na0) {
    const uint64_t n0 = VmmDiagLiczbaPrzestrzeni();
    const int a = uruchom(SCIEZKI[0], "A");
    sprawdz(a > 0, "uruchom-A", uint64_t(a));
    uint64_t hnd = 0, pa[2] = {}; uint32_t stron = 0;
    const bool a_ok = czekaj([&] { return bws_diag6s4_obiekt_tworcy(a, &hnd, &stron, pa, 2) && bws_diag6s4_rekordy_procesu(a) == 2; }, 10000);
    sprawdz(a_ok && stron == 2, "A-obiekt-i-dwa-mapowania", stron, hnd);
    void* const przestrzen_a = tablica_procesow[a].przestrzen_adresowa;
    const uint64_t n_a = VmmDiagLiczbaPrzestrzeni();
    const bool zar_a = zarejestrowana(przestrzen_a);
    sprawdz(n_a == n0 + 1, "A-licznik-przestrzeni-zywy", n_a, n0);
    sprawdz(zar_a, "A-przestrzen-zarejestrowana-zywa", reinterpret_cast<uint64_t>(przestrzen_a));
    uint32_t m0 = mapowania_ramki(pa[0]), m1 = mapowania_ramki(pa[1]);
    sprawdz(m0 == 2 && m1 == 2, "A-dwa-liscie-na-ramke", m0, m1);
    char arg_b[24] = "B:";
    for (int i = 15, k = 2; i >= 0; --i) arg_b[k++] = "0123456789abcdef"[(hnd >> (4 * i)) & 15];
    const int b = uruchom(SCIEZKI[1], arg_b);
    const bool dostep_b = b > 0 && bws_diag6s4_przyznaj_dostep(hnd, b);
    sprawdz(dostep_b, "uruchom-B-i-dostep", uint64_t(b));
    uint32_t mapowania = 0;
    const bool b_ok = czekaj([&] { return bws_diag6s4_rekordy_procesu(b) == 1 && bws_diag6s4_stan(hnd, &mapowania) && mapowania == 3; }, 10000);
    sprawdz(b_ok, "B-zmapowane-mapowania-3", mapowania);
    void* const przestrzen_b = tablica_procesow[b].przestrzen_adresowa;
    const uint64_t n_b = VmmDiagLiczbaPrzestrzeni();
    const bool zar_b = zarejestrowana(przestrzen_b);
    sprawdz(n_b == n0 + 2, "B-licznik-przestrzeni-zywy", n_b, n0);
    sprawdz(zar_b && przestrzen_b != przestrzen_a, "B-przestrzen-zarejestrowana-zywa", reinterpret_cast<uint64_t>(przestrzen_b));
    const bool pracuje = czekaj([&] { return licznik(pa[0], 2) > 20; }, 10000);
    const uint64_t cb = licznik(pa[0], 2);
    sprawdz(pracuje, "B-pracuje", cb);
    m0 = mapowania_ramki(pa[0]);
    sprawdz(m0 == 3, "trzy-liscie-ramki-0", m0);
    uint64_t zw1 = 0, na1 = 0; liczniki(&zw1, &na1);
    start(); s("WYMUSZONE zakonczenie tworcy A pid="); d(uint64_t(a)); s(" (BWS 97 / scheduler_zazadaj_zakonczenia)"); wypisz();
    const int za = scheduler_zazadaj_zakonczenia(a);
    sprawdz(za >= 0, "zadanie-zakonczenia-A", uint64_t(int64_t(za)));
    const bool a_pusty = czekaj([&] { return stan(a) == PROCES_PUSTY; }, 15000);
    const int st_a = stan(a);
    sprawdz(a_pusty, "A-slot-zwolniony", uint64_t(st_a));
    uint64_t zw2 = 0, na2 = 0; liczniki(&zw2, &na2);
    const bool ob = bws_diag6s4_stan(hnd, &mapowania);
    sprawdz(ob && mapowania == 1, "obiekt-zywy-po-A-mapowania-1", mapowania);
    sprawdz(zw2 == zw1, "ramki-wspoldzielone-nie-zwolnione", zw2 - zw1);
    const bool w0 = CzyRamkaWolna(pa[0]), w1 = CzyRamkaWolna(pa[1]);
    sprawdz(!w0 && !w1, "ramki-zajete-w-PMM", pa[0], pa[1]);
    m0 = mapowania_ramki(pa[0]); m1 = mapowania_ramki(pa[1]);
    sprawdz(m0 == 1 && m1 == 1, "liscie-A-usuniete-B-zachowane", m0, m1);
    const bool zar_a_po = zarejestrowana(przestrzen_a);
    sprawdz(!zar_a_po, "A-brak-zarejestrowanej-przestrzeni", reinterpret_cast<uint64_t>(przestrzen_a));
    const uint32_t rek_a = bws_diag6s4_rekordy_procesu(a);
    sprawdz(rek_a == 0, "A-brak-rekordow-mapowan", rek_a);
    const uint64_t n_po_a = VmmDiagLiczbaPrzestrzeni();
    const bool zar_b_po_a = zarejestrowana(przestrzen_b);
    sprawdz(n_po_a == n0 + 1, "licznik-przestrzeni-po-A", n_po_a, n0);
    sprawdz(zar_b_po_a, "B-przestrzen-zachowana-po-A", reinterpret_cast<uint64_t>(przestrzen_b));
    const uint64_t c0 = licznik(pa[0], 2);
    spij_ms(1500);
    const uint64_t c1 = licznik(pa[0], 2);
    const bool b_zywy = zywy(b);
    sprawdz(b_zywy && c1 > c0 + 10, "B-dziala-po-zakonczeniu-tworcy", c0, c1);
    const uint64_t wz0 = licznik(pa[0], 0), wz1 = licznik(pa[1], 0);
    sprawdz(wz0 == 0x6534A11CE0000001ULL && wz1 == 0x6534B0B000000002ULL, "wzorzec-nienaruszony", wz0, wz1);
    start(); s("WYMUSZONE zakonczenie ostatniego uczestnika B pid="); d(uint64_t(b)); wypisz();
    const int zb = scheduler_zazadaj_zakonczenia(b);
    sprawdz(zb >= 0, "zadanie-zakonczenia-B", uint64_t(int64_t(zb)));
    const bool b_pusty = czekaj([&] { return stan(b) == PROCES_PUSTY; }, 15000);
    const int st_b = stan(b);
    sprawdz(b_pusty, "B-slot-zwolniony", uint64_t(st_b));
    uint64_t zw3 = 0, na3 = 0; liczniki(&zw3, &na3);
    const bool ob2 = bws_diag6s4_stan(hnd, nullptr);
    sprawdz(!ob2, "obiekt-zwolniony-po-ostatnim", hnd);
    sprawdz(zw3 - zw2 == 2, "dwie-ramki-zwolnione", zw3 - zw2);
    sprawdz(na3 == na0, "brak-zwolnienia-zmapowanej-ramki", na3 - na0);
    m0 = mapowania_ramki(pa[0]); m1 = mapowania_ramki(pa[1]);
    sprawdz(m0 == 0 && m1 == 0, "brak-lisci-po-ostatnim", m0, m1);
    const bool zar_b_po = zarejestrowana(przestrzen_b);
    sprawdz(!zar_b_po, "B-brak-zarejestrowanej-przestrzeni", reinterpret_cast<uint64_t>(przestrzen_b));
    const uint64_t n_po_b = VmmDiagLiczbaPrzestrzeni();
    sprawdz(n_po_b == n0, "licznik-przestrzeni-po-B", n_po_b, n0);
}

// Powtorka (rozgrzana) do bilansu ramek: te same sciezki, tylko kontrola zakonczenia i rozliczenia.
static bool powtorka() {
    const int a = uruchom(SCIEZKI[0], "A");
    uint64_t hnd = 0, pa[2] = {}; uint32_t stron = 0;
    if (a <= 0 || !czekaj([&] { return bws_diag6s4_obiekt_tworcy(a, &hnd, &stron, pa, 2) && bws_diag6s4_rekordy_procesu(a) == 2; }, 10000)) return false;
    char arg_b[24] = "B:";
    for (int i = 15, k = 2; i >= 0; --i) arg_b[k++] = "0123456789abcdef"[(hnd >> (4 * i)) & 15];
    const int b = uruchom(SCIEZKI[1], arg_b);
    if (b <= 0 || !bws_diag6s4_przyznaj_dostep(hnd, b)) return false;
    uint32_t mp = 0;
    if (!czekaj([&] { return bws_diag6s4_rekordy_procesu(b) == 1 && bws_diag6s4_stan(hnd, &mp) && mp == 3; }, 10000)) return false;
    (void)scheduler_zazadaj_zakonczenia(a);
    if (!czekaj([&] { return stan(a) == PROCES_PUSTY; }, 15000)) return false;
    (void)scheduler_zazadaj_zakonczenia(b);
    if (!czekaj([&] { return stan(b) == PROCES_PUSTY; }, 15000)) return false;
    const int c = uruchom(SCIEZKI[2], "C");
    if (c <= 0 || !czekaj([&] { return stan(c) == PROCES_PUSTY; }, 15000)) return false;
    const int dd = uruchom(SCIEZKI[3], "D");
    if (dd <= 0 || !czekaj([&] { return stan(dd) == PROCES_PUSTY; }, 15000)) return false;
    return !bws_diag6s4_stan(hnd, nullptr);
}

static void przebieg() {
    start(); s("START test natywny cyklu zycia SHM (wariant diagnostyczny 6-S.4-R)"); wypisz();
    const uint32_t r = rozmiar_pliku("/programy/test.cebula/test.bur");
    uint32_t got = 0;
    if (r && r <= sizeof obraz && czytaj_fragment_pliku("/programy/test.cebula/test.bur", 0, obraz, r, &got) && got == r) rozmiar = r;
    sprawdz(rozmiar != 0, "obraz-fikstury", r);
    // Przygotowanie PRZED migawka bazowa: kopie obrazu (polityka pojedynczej instancji) - zapisy PSF nie wchodza do bilansu.
    uint32_t zapisane = 0;
    for (const char* p : SCIEZKI) zapisane += (rozmiar && zapisz_plik_od_nowa(p, obraz, rozmiar)) ? 1U : 0U;
    sprawdz(zapisane == 4, "przygotowanie-plikow-fikstury", zapisane);
    // Bezpieczne natywne odmowy VMM (brak skutkow ubocznych): kontrola nastepuje przed jakakolwiek modyfikacja.
    const int z_null = VmmZniszczPrzestrzenProcesuSprawdzona(nullptr);
    const int z_baza = VmmZniszczPrzestrzenProcesuSprawdzona(VmmDiagBazowePml4());
    const int z_obca = VmmZniszczPrzestrzenProcesuSprawdzona(obraz);
    sprawdz(z_null == 2 && z_baza == 2 && z_obca == 2, "vmm-odmowy-zniszczenia-null-baza-niezarejestrowana",
            uint64_t(int64_t(z_null)) << 32 | uint32_t(z_baza), uint64_t(int64_t(z_obca)));
    void* const va_shm = reinterpret_cast<void*>(0x0000004000000000ULL);
    const int o_null = VmmOdmapujStroneWspoldzielonaWPrzestrzeni(nullptr, va_shm, 0x1000);   // PID 0: biezace CR3 = baza
    const int o_obca = VmmOdmapujStroneWspoldzielonaWPrzestrzeni(obraz, va_shm, 0x1000);
    sprawdz(o_null == -1 && o_obca == -1, "vmm-odmowy-odmapowania-null-niezarejestrowana", uint64_t(int64_t(o_null)), uint64_t(int64_t(o_obca)));
    // Negatyw wyroczni: wyciek przestrzeni (licznik N + 1 i przestrzen nadal zarejestrowana) MUSI byc wykryty.
    const uint32_t neg = Diag6s4Wyrocznia::ocen({7, 8, 8, true, true, true});
    sprawdz((neg & Diag6s4Wyrocznia::BLAD_LICZNIK_PO) && (neg & Diag6s4Wyrocznia::BLAD_ZAREJESTROWANA_PO), "wyrocznia-wykrywa-wyciek-przestrzeni", neg);

    uint64_t zw0, na0, va0, zaj0; bws_diag6s4_liczniki(&zw0, &na0, &va0, &zaj0);
    const uint64_t przestrzenie0 = VmmDiagLiczbaPrzestrzeni(), odmowy0 = pmm_odmowy_straznika_zwalniania();
    const Migawka m0 = migawka("baza");

    scenariusz_wielu(na0);
    const Migawka m_ab = migawka("po-A-B");
    scenariusz_jedyny("uruchom-C-wyjatek", SCIEZKI[2], 'C', 1);
    scenariusz_jedyny("uruchom-D-zwykle", SCIEZKI[3], 'D', 3);
    const Migawka m1 = migawka("po-przebiegu-1");

    uint64_t zw4, na4, va4, zaj4; bws_diag6s4_liczniki(&zw4, &na4, &va4, &zaj4);
    sprawdz(na4 == na0, "brak-naruszen-lacznie", na4 - na0, va4);
    sprawdz(zaj4 == zaj0, "shm-zajete-bez-wycieku", zaj4, zaj0);
    const uint64_t przestrzenie1 = VmmDiagLiczbaPrzestrzeni();
    sprawdz(przestrzenie1 == przestrzenie0, "przestrzenie-bez-wycieku", przestrzenie1, przestrzenie0);
    const uint64_t odmowy1 = pmm_odmowy_straznika_zwalniania();
    sprawdz(odmowy1 == odmowy0, "brak-odmow-straznika-PMM", odmowy1 - odmowy0);

    // Rozgrzana powtorka: bilans ramek bez efektow pierwszego uzycia (regiony strefy kodu, pamiec podreczna).
    const bool pw = powtorka();
    const Migawka m2 = migawka("po-przebiegu-2");
    uint64_t zw5, na5, va5, zaj5; bws_diag6s4_liczniki(&zw5, &na5, &va5, &zaj5);
    sprawdz(pw, "powtorka-wszystkie-sprzatniete", pw);
    sprawdz(na5 == na0 && zaj5 == zaj0 && m2.przestrzenie == przestrzenie0, "powtorka-bez-naruszen-i-wyciekow", na5 - na0, zaj5);
    roznica("przebieg-1 (baza -> po-A-B)", m0, m_ab);
    roznica("przebieg-1 (baza -> koniec)", m0, m1);
    roznica("przebieg-2 (rozgrzany)", m1, m2);
    start(); s("WYNIK "); s(bledow ? "FAIL" : "PASS"); s(" sprawdzen="); d(sprawdzen); s(" bledow="); d(bledow); wypisz();
}
}  // namespace Diag6s4
#endif

/*
 * Faza R1B: dwa wejscia, jeden potok inicjalizacji.
 *  - kernel_main(magic, mbi)        - wejscie Multiboot2 z boot.S (32-bit -> Long Mode, PA == VA),
 *  - kernel_main_natywny(kontrakt)  - wejscie natywne 64-bit (jadro/arch/wejscie64.S -> start_natywny.cpp),
 * oba koncza w start_jadra(): ten sam PMM (z kontraktu), VMM, sterowniki, planista i aplikacje.
 * Natywne wejscie nadal korzysta z informacji w formacie MBI (kontrakt.informacje_adres) - docelowy BRBI to Faza 7.
 */
namespace {
const KontraktPamieci::KontraktV1* g_kontrakt_natywny = nullptr;
}

[[noreturn]] static void start_jadra(uint64_t multiboot_info_ptr);
extern "C" bool bursztyn_krypto_wypelnij_losowe(uint8_t*, size_t);   // jadro/bws/bezpieczenstwo.cpp
#if defined(BURSZTYN_TEST_RING3_SONDY) && BURSZTYN_TEST_RING3_SONDY
#include "obraz_jadra.h"
/* Faza 4C-D, WYLACZNIE wariant diagnostyczny: cele sond Ring 3 (testy/ring3_sonda/sonda_r3.cpp). Wszystkie adresy
 * sa wyliczane w czasie dzialania i przekazywane procesom PZB_UZYTKOWNIK jako argument startowy. */
volatile uint64_t diag_r3_cel_danych = 0x5A5A5A5A5A5A5A5AULL;          // .data jadra (RW+NX, U/S=0)
static const char diag_r3_cel_ro[] = "R3-SONDA-RODATA";                // .rodata jadra
static void diag_ring3_sondy_uruchom() {
    const uint64_t tekst = reinterpret_cast<uint64_t>(&diag_ring3_sondy_uruchom);
    const uint64_t dane = reinterpret_cast<uint64_t>(&diag_r3_cel_danych);
    const ObrazJadra::Uklad* uk = ObrazJadraAktywny();
    auto hhdm = [&](uint64_t va) -> uint64_t {
        return uk && va >= uk->va_poczatek && va < uk->va_koniec ? BAZA_MAPOWANIA_FIZYCZNEGO + uk->pa_poczatek + (va - uk->va_poczatek) : 0;
    };
    struct { char tryb; uint64_t cel; } sondy[] = {
        {'c', 0}, {'r', tekst}, {'w', dane}, {'x', tekst}, {'r', hhdm(tekst)}, {'w', hhdm(dane)},
        {'w', reinterpret_cast<uint64_t>(diag_r3_cel_ro)}, {'r', 0x500000000ULL /* sterta jadra */},
        {'t', 0},   /* Faza 4C-S2: zapis do wlasnego .text (cel liczony w procesie) */
    };
    char log[200];
    size_t p = 0;
    auto s = [&](const char* x) { while (*x && p + 1 < sizeof log) log[p++] = *x++; log[p] = 0; };
    auto h = [&](uint64_t v) { for (int i = 15; i >= 0; --i) if (p + 1 < sizeof log) log[p++] = "0123456789abcdef"[(v >> (4 * i)) & 15]; log[p] = 0; };
    s("[R3-SONDA-JADRO] cel danych VA=0x"); h(dane); s(" wartosc=0x"); h(diag_r3_cel_danych);
    s(" HHDM=0x"); h(hhdm(dane)); s(" tekst=0x"); h(tekst);
    wypisz_log(log);
    // Polityka pojedynczej instancji (reason=already-running): kazda sonda ma wlasna kopie obrazu w PSF.
    static char obraz[64 * 1024];
    const uint32_t rozmiar = rozmiar_pliku("/programy/test.cebula/test.bur");
    uint32_t got = 0;
    const bool obraz_ok = rozmiar && rozmiar <= sizeof obraz &&
        czytaj_fragment_pliku("/programy/test.cebula/test.bur", 0, obraz, rozmiar, &got) && got == rozmiar;
    for (unsigned i = 0; i < sizeof sondy / sizeof sondy[0]; ++i) {
        char sciezka[48] = "/programy/test.cebula/sonda0.bur";
        sciezka[27] = char('0' + i);
        if (!obraz_ok || !zapisz_plik_od_nowa(sciezka, obraz, rozmiar)) {
            p = 0; s("[R3-SONDA-JADRO] kopia obrazu BLAD "); s(sciezka); wypisz_log(log); continue;
        }
        char arg[40];
        size_t q = 0;
        arg[q++] = char('0' + i); arg[q++] = ':'; arg[q++] = sondy[i].tryb; arg[q++] = ':';
        for (int k = 15; k >= 0; --k) arg[q++] = "0123456789abcdef"[(sondy[i].cel >> (4 * k)) & 15];
        arg[q] = 0;
        const bool ok = bws_uruchom_program_z_pliku_z_argumentem(sciezka, PZB_UZYTKOWNIK, 0, false, arg);   // sciezka jadra
        p = 0; s("[R3-SONDA-JADRO] uruchomienie "); s(arg); s(ok ? " OK" : " BLAD");
        wypisz_log(log);
    }
}
void diag_ring3_sondy_uruchom_zewn() { diag_ring3_sondy_uruchom(); }
#endif
#if defined(BURSZTYN_DIAG_BUR_NAGLOWEK) && BURSZTYN_DIAG_BUR_NAGLOWEK
/* Faza 4C-D, WYLACZNIE wariant diagnostyczny: stan naglowka /menedzer_okien.bur w PSF na kolejnych etapach startu
 * (pierwsze 16 B, blok 0 pliku, VA/PA bloku w RAM-dysku) - lokalizacja chwili i miejsca uszkodzenia. */
static void diag_bur_naglowek(const char* etap) {
    uint8_t b[16] = {};
    uint32_t got = 0;
    const bool ok = czytaj_fragment_pliku("/menedzer_okien.bur", 0, reinterpret_cast<char*>(b), 16, &got);
    uint64_t lba = ~0ULL, pa = 0;
    const bool l = psf_lba_bloku_pliku("/menedzer_okien.bur", 0, &lba);
    const uint64_t va = 0x200000000ULL + (l ? lba * 4096ULL : 0);
    const bool p = l && WirtualnyDoFizycznego(reinterpret_cast<void*>(va), &pa);
    char t[220];
    size_t n = 0;
    auto s = [&](const char* x) { while (*x && n + 1 < sizeof t) t[n++] = *x++; };
    auto h = [&](uint64_t v, int cyfr) { for (int i = cyfr - 1; i >= 0 && n + 1 < sizeof t; --i) t[n++] = "0123456789ABCDEF"[(v >> (4 * i)) & 15]; };
    s("[DIAG-BUR] "); s(etap); s(ok ? " odczyt=OK" : " odczyt=BLAD"); s(" got="); h(got, 4);
    s(" blok0="); h(lba, 8); s(" VA=0x"); h(va, 16); s(p ? " PA=0x" : " PA=?"); if (p) h(pa, 16);
    s(" bajty=");
    for (int i = 0; i < 16; ++i) { h(b[i], 2); if (i != 15) s(" "); }
    t[n] = 0;
    wypisz_log(t);
}
#endif
#if defined(BURSZTYN_TEST_WX) && BURSZTYN_TEST_WX
extern "C" void vmm_test_sondy_wx();
#endif

#if defined(BURSZTYN_TEST_WEJSCIE64) && BURSZTYN_TEST_WEJSCIE64
extern "C" void r1b_uprzaz_testowa(uint64_t multiboot_magic, uint64_t multiboot_info_ptr);
#endif

extern "C" void kernel_main(uint64_t multiboot_magic,
                            uint64_t multiboot_info_ptr) {
#if defined(BURSZTYN_TEST_WEJSCIE64) && BURSZTYN_TEST_WEJSCIE64
    /* TYLKO wariant testowy R1B: przeniesienie fizyczne i wejscie natywne; wraca, gdy warunki nie sa spelnione. */
    r1b_uprzaz_testowa(multiboot_magic, multiboot_info_ptr);
#endif
    /*
     * Cala faza inicjalizacji wykonuje sie atomowo wzgledem IRQ.
     * Szczegolnie wazne jest, aby timer APIC nie uruchomil schedulera
     * zanim zostanie zainstalowany i utworzony pierwszy proces Ring 3.
     */
    BootTiming::entry();
    asm volatile("cli" ::: "memory");
    serial_inicjalizuj();
#if defined(BURSZTYN_DIAG_VIRTIO_BOOT) && BURSZTYN_DIAG_VIRTIO_BOOT
    klog_serial("[VIRTIO RESET TRACE] kernel entry");
#endif

    if (multiboot_magic !=
        MULTIBOOT2_BOOTLOADER_MAGIC) {

        zatrzymaj_start(
            "Nieprawidlowy magic Multiboot2.");
    }

    if (multiboot_info_ptr == 0) {
        zatrzymaj_start(
            "Brak wskaznika informacji Multiboot2.");
    }

    start_jadra(multiboot_info_ptr);
}

/* Wywolywane przez wejscie_jadra64_c po walidacji stanu CPU i przyjeciu kontraktu (kopia w .bss jadra). */
extern "C" [[noreturn]] void kernel_main_natywny(const KontraktPamieci::KontraktV1* kontrakt) {
    BootTiming::entry();
    asm volatile("cli" ::: "memory");
    if (!kontrakt) {
        zatrzymaj_start("Wejscie natywne bez kontraktu pamieci rozruchu.");
    }
    g_kontrakt_natywny = kontrakt;
    serial_wypisz("[ROZRUCH] Wejscie natywne 64-bit: kontrakt przyjety.\n");
    start_jadra(kontrakt->informacje_adres);
}

[[noreturn]] static void start_jadra(uint64_t multiboot_info_ptr) {
    g_multiboot_info_ptr = multiboot_info_ptr;
    display_mode_policy.follow_host=zadano_automatyczne_testy(g_multiboot_info_ptr,"bursztyn.display=host");
    display_mode_policy.observe_host=zadano_automatyczne_testy(g_multiboot_info_ptr,"bursztyn.display=observe");
    // Explicit guest mode, independent of OVMF's fallback GOP and host DPI.
    static constexpr uint32_t startup_modes[][2]={{800,600},{1024,768},{1280,720},{1280,800},{1366,768},{1600,900},{1920,1080},{2560,1440},{3440,1440},{3840,2160}};
    for(const auto& mode:startup_modes){
        char option[48]="bursztyn.video=";unsigned n=sizeof("bursztyn.video=")-1;
        for(unsigned dim=0;dim<2;++dim){
            char digits[12];unsigned len=0,value=mode[dim];
            do{digits[len++]=char('0'+value%10);value/=10;}while(value);
            while(len)option[n++]=digits[--len];
            if(!dim)option[n++]='x';
        }
        if(zadano_automatyczne_testy(g_multiboot_info_ptr,option)){
            display_mode_policy.initial_width=mode[0];display_mode_policy.initial_height=mode[1];break;
        }
    }
    skladacz_obrazu_ustaw_odswiezanie(
        odczytaj_odswiezanie_klatek(g_multiboot_info_ptr));
#if defined(BURSZTYN_DIAG_PCI_TRACE) && BURSZTYN_DIAG_PCI_TRACE
    {
        const volatile uint32_t* info =
            reinterpret_cast<const volatile uint32_t*>(multiboot_info_ptr);
        const uint32_t total = info[0];
        uint64_t off = 8;
        bool logged = false;
        while (off + sizeof(WpisTaguMB2) <= total) {
            const WpisTaguMB2* tag =
                reinterpret_cast<const WpisTaguMB2*>(multiboot_info_ptr + off);
            if (tag->rozmiar < sizeof(WpisTaguMB2) || off + tag->rozmiar > total)
                break;
            if (tag->typ == 1 && tag->rozmiar > 8) {
                klog_serial("[BOOT TRACE] Multiboot2 command line:");
                klog_serial(reinterpret_cast<const char*>(multiboot_info_ptr + off + 8));
                logged = true;
                break;
            }
            if (tag->typ == MULTIBOOT_TAG_TYPE_END) break;
            off = (off + tag->rozmiar + 7ULL) & ~7ULL;
        }
        if (!logged) klog_serial("[BOOT TRACE] Multiboot2 command line: <none>");
    }
#endif
    instalator_boot(multiboot_info_ptr);

    /* ---------------------------------------------------------------------
     * Fundament CPU i pamieci
     * ------------------------------------------------------------------ */

    if (g_kontrakt_natywny) {
        (void)InicjalizujPMMZKontraktem(g_kontrakt_natywny, sizeof(*g_kontrakt_natywny));
    } else {
        InicjalizujPMM(
            multiboot_info_ptr);
    }

    /*
     * Faza R1A: PMM odrzuca kontrakt pamieci rozruchu fail-closed (np. obraz jadra zaladowany na ACPI NVS).
     * Kontynuacja bez PMM konczyla sie dawniej nieokreslonym bledem pozniej; teraz zatrzymujemy start jawnie,
     * z przyczyna na COM1. Grafika nie jest jeszcze gotowa - komunikat trafia wylacznie do portu szeregowego.
     */
    {
        const StatusPamieciRozruchu st = PmmStatusRozruchu();
        if (st.kod != 0) {
            char hex[19] = {'0', 'x'};
            const char* cyfry = "0123456789ABCDEF";
            for (int i = 0; i < 16; ++i) hex[2 + i] = cyfry[(st.adres >> (60 - 4 * i)) & 0xFU];
            hex[18] = 0;
            char kod[4] = {char('0' + (st.kod / 10) % 10), char('0' + st.kod % 10), 0, 0};
            char typ[2] = {char('0' + (st.typ_mapy % 10)), 0};
            serial_wypisz("\n[PAMIEC] KRYTYCZNY BLAD WLASNOSCI PAMIECI ROZRUCHU: kod=");
            serial_wypisz(kod);
            serial_wypisz(" typ_mapy=");
            serial_wypisz(typ);
            serial_wypisz(" adres=");
            serial_wypisz(hex);
            serial_wypisz("\n[PAMIEC] ");
            serial_wypisz(st.opis ? st.opis : "brak opisu");
            serial_wypisz("\n[PAMIEC] Jadro nie moze cofnac nadpisania pamieci firmware dokonanego przed wejsciem;"
                          " start zatrzymany zamiast traktowac te pamiec jako dostepna.\n");
            zatrzymaj_start(
                "Krytyczny blad wlasnosci pamieci rozruchu (PMM).");
        }
    }

    InicjalizujGDT();

    inicjalizuj_tss(
        static_cast<void*>(stack_top));

    zaladuj_tss(
        0x28);

    InicjalizujIDT();

    {
        /* BOOT-SAFE (H1): porazka obowiazkowej inicjalizacji VMM zatrzymuje start (bez fail-open). */
        const VmmInicjalizacja::Wynik wynik_vmm = InicjalizujVMM();
        if (wynik_vmm.etap != VmmInicjalizacja::Etap::OK) {
            zatrzymaj_start_pamieci(wynik_vmm);
        }
        /* H4: ramki zwalniane przed publikacja HHDM nie mogly zostac wyzerowane - pozostaly zajete (jawny raport). */
        PmmStatystykiZwalniania st{};
        PmmPobierzStatystykiZwalniania(&st);
        if (st.zatrzymane_ramki != 0) {
            char b[96] = "[PAMIEC] ramki zatrzymane bez sanityzacji przed publikacja HHDM: 0x";
            const size_t n = sizeof("[PAMIEC] ramki zatrzymane bez sanityzacji przed publikacja HHDM: 0x") - 1;
            for (int i = 0; i < 16; ++i) b[n + i] = "0123456789ABCDEF"[(st.zatrzymane_ramki >> (60 - 4 * i)) & 0xFU];
            b[n + 16] = '\n';
            b[n + 17] = 0;
            serial_wypisz(b);
        }
    }

    if (!PobierzAktualnePML4()) {
        zatrzymaj_start(
            "VMM nie udostepnil aktywnego PML4.");
    }

    /*
     * R1B: MBI i moduly sa czytane dalej przez PA-jako-wskaznik. Wolno to tylko, gdy w planie bazowej przestrzeni
     * ich strony sa tozsamosciowe (nie w oknie obrazu nie-tozsamosciowego ani w dziurze aliasu).
     */
    {
        uint64_t adres_bledu = 0;
        if (!PmmZasobyRozruchuTozsamosciowe(&adres_bledu)) {
            serial_wypisz("[PAMIEC] MBI albo modul rozruchu nie jest dostepny tozsamosciowo po VMM.\n");
            zatrzymaj_start("Zasob rozruchu poza bezpiecznym mapowaniem tozsamosciowym.");
        }
    }

    inicjalizuj_syscalls();

    InicjalizujGrafike(
        multiboot_info_ptr);
    BootTiming::framebuffer_ready();

    grafika_gotowa = true;

    wypisz_log(
        "==================================================");
    wypisz_log(" " BURSZTYN_NAZWA_WERSJI " (x86-64)");
    wypisz_log(" Polski System Operacyjny");
    wypisz_log(" Github: Programista-Art/BursztynOS ");
    wypisz_log(" Autor: " BURSZTYN_SYSTEM_AUTHOR " ");
    wypisz_log("==================================================");

    wypisz_ilosc_ram();
    {
        char brand[49]{};uint32_t a,b,c,d;
        asm volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(0x80000000U),"c"(0));
        const uint32_t max=a;
        if(max>=0x80000004U)for(uint32_t i=0;i<3;++i){
            asm volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(0x80000002U+i),"c"(0));
            const uint32_t words[]={a,b,c,d};for(unsigned j=0;j<16;++j)brand[i*16+j]=char(words[j/4]>>(8*(j%4)));
        }
        diag_simple(DIAG_CPU,brand[0]?brand:"Procesor x86-64","cpu",DIAG_OK,true,"Procesor x86-64 uruchomiony");
        auto memory=diag_device(DIAG_MEMORY,"Pamięć RAM","pmm",DIAG_OK,true,"Dostępna pamięć RAM według mapy firmware (bajty)");
        memory.value=pmm_diagnostic_ram_bytes();memory.transport=DIAG_TRANSPORT_MEMORY;diag_publish(0,memory);
        auto graphics=diag_device(DIAG_GRAPHICS,"Grafika systemowa","framebuffer",grafika_pobierz_szerokosc()>0&&grafika_pobierz_wysokosc()>0?DIAG_OK:DIAG_INIT_FAILED,
            grafika_pobierz_szerokosc()>0&&grafika_pobierz_wysokosc()>0,"Framebuffer systemowy; szczegóły akceleracji w logu");
        graphics.flags|=DIAG_FLAG_SYSTEM_REQUIRED;diag_publish(0,graphics);
    }

    wypisz_log(
        "[VMM] Paging 4-poziomowy aktywowany.");

    /* ---------------------------------------------------------------------
     * Sterta jadra
     * ------------------------------------------------------------------ */

    mapuj_nowy_obszar_albo_zatrzymaj(
        ADRES_STERTY_JADRA,
        ROZMIAR_STERTY_JADRA,
        "Brak pamieci fizycznej dla sterty jadra.");

    inicjalizuj_sterte_jadra(
        reinterpret_cast<void*>(
            ADRES_STERTY_JADRA),
        ROZMIAR_STERTY_JADRA);

    /*
     * Prosty test po inicjalizacji. Wykrywa m.in. brak mapowania albo
     * odrzucenie obszaru przez walidacje poprawionego heap.cpp.
     */
    void* test_sterty =
        kmalloc(16);

    if (!test_sterty) {
        zatrzymaj_start(
            "Sterta jadra nie przeszla testu kmalloc.");
    }

    kfree(test_sterty);

    wypisz_log(
        "[HEAP] Sterta jadra 16 MiB gotowa.");
#if defined(BURSZTYN_TEST_WX) && BURSZTYN_TEST_WX
    vmm_test_sondy_wx();   // Faza 4C-S, wylacznie wariant testowy: sondy sprzetowego W^X (vmm.cpp)
#endif

    if (!stos_jadra_inicjalizuj()) {
        zatrzymaj_start(
            "Nie udalo sie zainicjalizowac podsystemu stosow jadra.");
    }

    const bool diag_acpi=acpi_inicjalizuj(multiboot_info_ptr);
    diag_simple(DIAG_ACPI,"Tabele ACPI","acpi",diag_acpi?DIAG_OK:DIAG_WARNING,diag_acpi,
        diag_acpi?"Tabele ACPI i HPET zweryfikowane":"Brak poprawnej tabeli HPET w RSDT/XSDT; brak pełnej enumeracji ACPI");
    if (!diag_acpi)
        wypisz_log("[ACPI] Brak poprawnej tabeli HPET w RSDT/XSDT.");
    else
        wypisz_log(acpi_uzyto_xsdt() ? "[ACPI] Uzywam XSDT." : "[ACPI] Uzywam RSDT.");
    if (hpet_inicjalizuj())
        wypisz_log(hpet_test_wrap_diagnostyczny()
            ? "[HPET-TEST] 32-bit wrap monotonic: OK"
            : "[HPET-TEST] 32-bit wrap monotonic: BLAD");

    diag_simple(DIAG_HPET,"Zegar HPET","hpet",hpet_dostepny()?DIAG_OK:DIAG_INIT_FAILED,hpet_dostepny(),
        hpet_dostepny()?"Zegar monotoniczny gotowy":"HPET niedostępny; timeouty sterowników ograniczone");
    BootTiming::clock_ready();
    BootTiming::mark("HPET ready");
    powitanie_inicjalizuj(
        !zadano_automatyczne_testy(g_multiboot_info_ptr) &&
        !zadano_automatyczne_testy(g_multiboot_info_ptr, "bursztyn.splash=0") &&
        !zadano_automatyczne_testy(g_multiboot_info_ptr, "bursztyn.install=1"));

    /* ---------------------------------------------------------------------
     * Scheduler i kryptografia
     * ------------------------------------------------------------------ */

    void* aktualne_pml4 =
        PobierzAktualnePML4();
    uint64_t aktualne_pml4_fiz = 0;

    if (!WirtualnyDoFizycznego(
            aktualne_pml4,
            &aktualne_pml4_fiz)) {
        zatrzymaj_start(
            "Nie mozna wyznaczyc fizycznego CR3 jadra."
        );
    }

    BootTiming::mark("scheduler initialization begin");
    InicjalizujPlaniste(
        reinterpret_cast<uint64_t>(
            stack_top),
        aktualne_pml4_fiz);

    wypisz_log(
        "[SCHED] PID 0 (idle) przygotowany.");

    BootTiming::mark("scheduler ready");
    inicjalizuj_mbedtls();
    BootTiming::mark("crypto ready");

    wypisz_log(
        "[KRYPTO] Pula mbedTLS gotowa.");

    /* ---------------------------------------------------------------------
     * PCI i kontrolery przerwan
     * ------------------------------------------------------------------ */

    {BootTiming::Scope timing(BootTiming::PciScan);skanuj_magistrale_pci();}

    BootTiming::mark("APIC initialization begin");
    inicjalizuj_apic();
    BootTiming::mark("APIC ready");

    wypisz_log(
        "[APIC] LAPIC/IOAPIC uruchomiony.");

    input_set_pointer_ready(false);
    // Complete USB firmware handoff/controller setup before negotiating the
    // i8042 streaming protocol, as in the known-working hardware sequence.
    // USB registration stays ineligible until a real valid runtime report.
    {BootTiming::Scope timing(BootTiming::UsbBeforeSplash);usb_inicjalizuj();}
    {BootTiming::Scope timing(BootTiming::Ps2Init);(void)ps2_inicjalizuj_klawiature();(void)InicjalizujMyszPS2();}


    wypisz_log(
        "[BWS] API Wywolan Systemowych gotowe.");

    /* ---------------------------------------------------------------------
     * Podsystem blokowy i dyski pamieci masowej (AHCI)
     * ------------------------------------------------------------------ */

    blokowy_inicjalizuj();
    inicjalizuj_kontroler_ahci();
    virtio_pci_inicjalizuj();

    const bool tryb_testowy = zadano_automatyczne_testy(g_multiboot_info_ptr);
    const bool tryb_destrukcyjny_dysk = tryb_testowy && zadano_destrukcyjne_testy_dysku(g_multiboot_info_ptr);
    if (!tryb_testowy) {
        wypisz_log("[NORMAL BOOT] VirtIO self-tests skipped.");
    }

    /*
     * Tryb scisly podpisu paczek. Domyslnie paczki systemowe z /programy
     * i /gry sa zaufane przez pochodzenie obrazu; ta opcja wymaga
     * poprawnego podpisu od KAZDEJ aplikacji, takze systemowej.
     */
    if (zadano_automatyczne_testy(
            g_multiboot_info_ptr, "bursztyn.podpis=wymagaj")) {
        loader_ustaw_podpis_wymagany(true);
        wypisz_log("[PODPIS] Tryb scisly: kazda aplikacja wymaga podpisu.");
    }

    virtio_pci_diag_trace_type(VIRTIO_ID_RNG, "driver probe begin");
    if (virtio_rng_probe_and_init()) {
        VirtioRngDriver* rng_drv = virtio_rng_get_driver();
        if (rng_drv && rng_drv->dev) {
            if (tryb_testowy) {
                virtio_rng_stress_test(rng_drv->dev);
            } else {
                uint8_t entropy_check[16]{};
                size_t n = virtio_rng_read(entropy_check, sizeof(entropy_check));
                if (n == sizeof(entropy_check)) {
                    wypisz_log("[VIRTIO-RNG] Sanity check: OK (16B entropy read).");
                }
            }
        }
    }
    virtio_pci_diag_trace_type(VIRTIO_ID_RNG, "driver probe end");
    virtio_pci_diag_trace_type(VIRTIO_ID_BLOCK, "driver probe begin");
    BootTiming::mark("block probe begin");
    const uint32_t virtio_blk_count = virtio_blk_probe_and_init();
    BootTiming::mark("block probe end");
    if (virtio_blk_count > 0) {
        VirtioBlkDriver* blk_drv = virtio_blk_get_driver(0);
        if (blk_drv && blk_drv->initialized) {
            if (tryb_testowy) {
                virtio_blk_stress_test(blk_drv, tryb_destrukcyjny_dysk);
            } else {
                uint8_t sec0[512]{};
                BlockError err = blk_drv->bdev.read(0, 1, sec0);
                if (err == BlockError::Ok) {
                    wypisz_log("[VIRTIO-BLK] Sanity check: OK (read LBA 0).");
                }
            }
        }
    }
    virtio_pci_diag_trace_type(VIRTIO_ID_BLOCK, "driver probe end");

    virtio_pci_diag_trace_type(VIRTIO_ID_GPU, "driver probe begin");
    BootTiming::mark("graphics probe begin");
    const uint32_t virtio_gpu_count = virtio_gpu_probe_and_init();
    BootTiming::mark("graphics probe end");
    if (virtio_gpu_count > 0) {
        VirtioGpuDriver* gpu_drv = virtio_gpu_get_driver(0);
        if (gpu_drv && gpu_drv->initialized) {
            if (tryb_testowy) {
                // Explicit diagnostic patterns own their complete test frame.
                PrezentacjaStartu::wybierz_backend();PrezentacjaStartu::przygotowana();
                virtio_gpu_test_teardown_reinit(gpu_drv);
                gpu_drv = virtio_gpu_get_driver(0);
                if (gpu_drv && gpu_drv->initialized) {
                    virtio_gpu_stress_dirty_rectangles(gpu_drv);
                    virtio_gpu_render_test_pattern(gpu_drv);
                    wypisz_log("[VIRTIO-GPU-FINAL] Finalny wzorzec testowy gotowy do weryfikacji pikseli.");
                    hpet_czekaj_ns_boot(300000000ULL);
                    virtio_gpu_test_runtime_modeset(gpu_drv);
                    grafika_aktywuj_virtio_gpu(gpu_drv);
                    grafika_test_kursor_suite(gpu_drv);
                }
            } else {
                grafika_aktywuj_virtio_gpu(gpu_drv);
            }
        }
    }
    grafika_zakoncz_wybor_backendu();
    BootTiming::dump();
    virtio_pci_diag_trace_type(VIRTIO_ID_GPU, "driver probe end");

    /* BMP pozostaje fallbackiem po inicjalizacji BSP2. */

    /* ---------------------------------------------------------------------
     * Siec
     * ------------------------------------------------------------------ */

    inicjalizuj_e1000();
    virtio_pci_diag_trace_type(VIRTIO_ID_NET, "driver probe begin");
    const uint32_t virtio_net_count = virtio_net_probe_and_init();
    if (virtio_net_count > 0) {
        VirtioNetDriver* net_drv = virtio_net_get_driver(0);
        if (net_drv && net_drv->initialized) {
            if (tryb_testowy) {
                virtio_net_stress_test(net_drv);
            }
        }
    }
    virtio_pci_diag_trace_type(VIRTIO_ID_NET, "driver probe end");

    virtio_pci_diag_trace_type(VIRTIO_ID_INPUT, "driver probe begin");
#if BURSZTYNDIAGVIRTIOINPUTINIT
    input_activation_log("boot installer mode", instalator_tryb());
    input_activation_log("boot Multiboot address", g_multiboot_info_ptr);
    input_activation_log("boot scheduler PID", aktualny_pid);
#endif
    const uint32_t virtio_input_prepared = virtio_input_probe_and_prepare();
    if (virtio_input_prepared) wypisz_log("[VIRTIO-INPUT] Devices PREPARED; activation deferred until kernel bootstrap completes.");
    virtio_pci_diag_trace_type(VIRTIO_ID_INPUT, "driver probe end");

    NetworkDevice* net_dev = net_get_primary_device();
    if (net_dev) {
        uruchom_klienta_dhcp();
        if (brama_ip[0] != 0 || brama_ip[1] != 0 || brama_ip[2] != 0 || brama_ip[3] != 0) {
            uint8_t brama_mac[6] = {};
            if (rozwiaz_adres_mac(brama_ip, brama_mac)) {
                wypisz_log("[SIEC] Brama domyslna (ARP) rozwiazana pomyslnie.");
            }
        }
#if BURSZTYN_DEBUG_NET_SELFTEST
        wykonaj_selftest_sieci();
#endif
    } else {
        wypisz_log("[SIEC] Brak zarejestrowanej karty sieciowej.");
    }

    wypisz_log(
        "[SIEC] Inicjalizacja stosu sieciowego zakonczona.");
    powitanie_punkt_startu();

    /* ---------------------------------------------------------------------
     * Dzwiek
     * ------------------------------------------------------------------ */

    const bool diag_hda_ready=inicjalizuj_hda();
    diag_hda_boot_result(diag_hda_ready);
    if (diag_hda_ready) {
        wypisz_log(
            "[HDA] Karta HDA gotowa.");
        powiadomienie_systemowe(BWS_POW_INFO, "Wykryto urządzenie dźwiękowe",
                                "Kontroler HDA i wyjście audio są gotowe.");

        // Startup audio remains disabled until physical hardware retesting
        // confirms deadline maintenance and DMA stop/readback on Acer.
    } else {
        wypisz_log(
            "[HDA] Brak dostepnego urzadzenia HDA.");
    }
    {
        // Jedno wyjscie audio dla BWS 110 (jadro/dzwiek/wyjscie_audio_polityka.h): HDA ma pierwszenstwo;
        // AC97 jest inicjalizowane tylko, gdy HDA nie dziala. Wybor jest staly do restartu systemu.
        WyjscieAudio::Dostepnosc dostepnosc{};
        dostepnosc.hda_wykryte = hda_transport_liczba() != 0;
        dostepnosc.hda_gotowe = diag_hda_ready;
        dostepnosc.ac97_wykryte = ac97_wykryj();
        if (WyjscieAudio::inicjalizowac_ac97(diag_hda_ready, dostepnosc.ac97_wykryte))
            dostepnosc.ac97_gotowe = inicjalizuj_ac97();
        (void)wyjscie_audio_ustal(dostepnosc);
        const WyjscieAudio::Urzadzenie wyjscie = wyjscie_audio_aktywne();
        if (wyjscie == WyjscieAudio::Urzadzenie::Ac97) {
            wypisz_log("[AUDIO] Wyjscie PCM: Intel ICH AC97.");
            powiadomienie_systemowe(BWS_POW_INFO, "Wykryto urządzenie dźwiękowe",
                                    "Kontroler Intel ICH AC97 i wyjście audio są gotowe.");
        } else if (wyjscie == WyjscieAudio::Urzadzenie::Hda) {
            wypisz_log(dostepnosc.ac97_wykryte ? "[AUDIO] Wyjscie PCM: Intel HDA (AC97 wykryte, nieuzywane)."
                                               : "[AUDIO] Wyjscie PCM: Intel HDA.");
        } else {
            wypisz_log("[AUDIO] Brak wyjscia PCM:");
            wypisz_log(WyjscieAudio::opis_braku(dostepnosc));
        }
    }
    powitanie_punkt_startu();

    /* ---------------------------------------------------------------------
     * PSF - osobny, niekolidujacy obszar wirtualny
     * ------------------------------------------------------------------ */

    mapuj_nowy_obszar_albo_zatrzymaj(
        ADRES_RAM_DYSKU_PSF,
        ROZMIAR_RAM_DYSKU_PSF,
        "Brak pamieci fizycznej dla ramdysku PSF.");

    /*
     * PSF nie moze dziedziczyc przypadkowej zawartosci starych ramek PMM.
     */
    wyzeruj_obszar(
        reinterpret_cast<void*>(
            ADRES_RAM_DYSKU_PSF),
        ROZMIAR_RAM_DYSKU_PSF);

    Storage::Partition boot_partition{};
    if(instalator_system_zainstalowany()){
        bool found=false;
        if(const uint8_t* guid=instalator_bsp_wymagany()){
            // BPR wskazal partycje z dysku startowego: bez niej, z jej klonem albo bez ukonczenia system nie startuje.
            uint32_t liczba=0;
            if(blokowy_znajdz_bsp_guid(guid,&boot_partition,&liczba)){
                psf_ustaw_partycje(&boot_partition);
                inicjalizuj_psf(reinterpret_cast<void*>(ADRES_RAM_DYSKU_PSF),ROZMIAR_RAM_DYSKU_PSF);
                found=psf_weryfikuj_dysk();
            }
            if(liczba>1)zatrzymaj_start("Wiecej niz jeden dysk ma partycje systemowa wskazana przez BPR. Odlacz kopie dysku.");
        }else for(uint32_t i=0;blokowy_znajdz_bsp(i,&boot_partition);++i){
            psf_ustaw_partycje(&boot_partition);
            inicjalizuj_psf(reinterpret_cast<void*>(ADRES_RAM_DYSKU_PSF),ROZMIAR_RAM_DYSKU_PSF);
            if(psf_weryfikuj_dysk()){found=true;break;}
        }
        if(!found)zatrzymaj_start("Brak kompletnej, poprawnej instalacji BSP2 GPT. Bez automatycznego formatowania.");
    }else inicjalizuj_psf(
        reinterpret_cast<void*>(
            ADRES_RAM_DYSKU_PSF),
        ROZMIAR_RAM_DYSKU_PSF);

    aktualizacja_sprawdz_rozruch(g_multiboot_info_ptr);
    utworz_drabine_katalogow();
    zapewnij_katalogi_ustawien_uzytkownika();
    /*
     * Rozszerzenia drzewa katalogow z pliku konfiguracyjnego.
     *
     * Baza jest kompilowana (bootstrap dziala przed montazem PSF), ale po
     * pierwszym montazu mozna dodac katalogi bez rekompilacji jadra.
     * Format: jedna sciezka na linie, '#' komentarz. Wpisy niepoprawne
     * (wzgledne, z "..", za dlugie) sa pomijane bez blokowania bootu.
     */
    {
        static constexpr const char* KATALOGI_CFG =
            "/system/konfig/katalogi.cfg";
        const uint32_t rozmiar_cfg = rozmiar_pliku(KATALOGI_CFG);
        if (rozmiar_cfg > 0 && rozmiar_cfg <= 4096) {
            static char bufor_cfg[4096];
            for (uint32_t i = 0; i < 4096; ++i) bufor_cfg[i] = '\0';
            if (czytaj_z_pliku(KATALOGI_CFG, bufor_cfg, rozmiar_cfg)) {
                uint32_t przetworzonych = 0;
                const char* linia = bufor_cfg;
                while (*linia && przetworzonych < 128) {
                    (void)psf_utworz_katalog_z_linii(linia);
                    ++przetworzonych;
                    while (*linia && *linia != '\n') ++linia;
                    if (*linia == '\n') ++linia;
                }
            }
        }
    }
    aktualizacja_przygotuj_system_plikow();

#if BURSZTYN_TESTY_PSF
    wypisz_log("[PSF-BOOT-TEST] create start");
    bool c_ok = utworz_plik("/logi/test.txt");
    wypisz_log(c_ok ? "[PSF-BOOT-TEST] create OK" : "[PSF-BOOT-TEST] create FAIL");
    wypisz_log("[PSF-BOOT-TEST] write start");
    bool w_ok = zapisz_do_pliku("/logi/test.txt", "ABC", 3);
    wypisz_log(w_ok ? "[PSF-BOOT-TEST] write OK" : "[PSF-BOOT-TEST] write FAIL");
    wypisz_log("[PSF-BOOT-TEST] read start");
    char buf_test[8] = {};
    bool r_ok = czytaj_z_pliku("/logi/test.txt", buf_test, 3) && buf_test[0]=='A' && buf_test[1]=='B' && buf_test[2]=='C';
    wypisz_log(r_ok ? "[PSF-BOOT-TEST] read OK" : "[PSF-BOOT-TEST] read FAIL");
#endif

    /* Pierwszy skan wykrywa urzadzenia przed istnieniem PSF. Ten przebieg
       zapisuje raport dopiero po utworzeniu /logi. */
    skanuj_magistrale_pci();
    powitanie_punkt_startu();

    wypisz_log(
        "[BSP] Drzewiasty system plikow PSF gotowy.");

    /* ---------------------------------------------------------------------
     * Instalacja wbudowanych programow
     * ------------------------------------------------------------------ */

    instaluj_wbudowane_programy();
#if defined(BURSZTYN_DIAG_BUR_NAGLOWEK) && BURSZTYN_DIAG_BUR_NAGLOWEK
    diag_bur_naglowek("po-instalacji");
#endif
    if(instalator_tryb()){
        extern uint8_t _binary_instalator_bin_bz_start[],_binary_instalator_bin_bz_end[];
        if(!::zapewnij_katalog("/programy/instalator.cebula")||
           !zapisz_blob_bur(INSTALATOR_PROGRAM,_binary_instalator_bin_bz_start,_binary_instalator_bin_bz_end))
            zatrzymaj_start("Nie mozna przygotowac aplikacji instalatora w RAM.");
    }
    // Restoring the display mode can compose immediately, before WM exists.
    // Resolve the current palette before that first composition.
    powitanie_punkt_startu();
    motyw_inicjalizuj();
    tapety_inicjalizuj(g_multiboot_info_ptr);
#if defined(BURSZTYN_DIAG_BUR_NAGLOWEK) && BURSZTYN_DIAG_BUR_NAGLOWEK
    diag_bur_naglowek("po-tapetach");
#endif
    powitanie_punkt_startu();
    ekran_inicjalizuj();
#if defined(BURSZTYN_DIAG_BUR_NAGLOWEK) && BURSZTYN_DIAG_BUR_NAGLOWEK
    diag_bur_naglowek("po-ekranie");
#endif
    powitanie_punkt_startu();
    PrezentacjaStartu::zakoncz_inicjalizacje();
    input_set_pointer_ready(true);
    input_pointer_boot_diagnostic();

    if (tryb_testowy) {
        ekran_test_virtio_gpu_modeset(zadano_automatyczne_testy(
            g_multiboot_info_ptr, "bursztyn.test.gpu-capture=1"));
    }

    // Common late activation barrier: memory/IDT/APIC, initialized scheduler,
    // PSF/services, application resources and display bootstrap are complete.
    // No Ring3 GUI process exists yet. Both normal and Installer use this point;
    // IF/dispatch policy stays unchanged until the existing final STI below.
#if BURSZTYNDIAGVIRTIOINPUTINIT
    input_activation_log("kernel phase: bootstrap complete / before Ring3", 1);
    input_activation_log("late activation installer mode", instalator_tryb());
    input_activation_log("late activation scheduler PID", aktualny_pid);
    input_activation_log("late activation scheduler PID0 state", tablica_procesow[0].stan);
    input_activation_log("late activation scheduler dispatch enabled", wielozadaniowosc_aktywna);
#endif
    const uint32_t virtio_input_active = virtio_input_activate_prepared();
    if (virtio_input_active) {
        if (tryb_testowy) virtio_input_stress_test_all();
        else wypisz_log("[VIRTIO-INPUT] Sanity check: OK (devices initialized and registered).");
    }

    diag_boot_services_ready();
#if defined(BURSZTYN_DIAG_TLS_COST) && BURSZTYN_DIAG_TLS_COST
    tls_diag_koszt_krypto();
#endif
#if defined(BURSZTYN_DIAG_FIXTURE_FILES) && BURSZTYN_DIAG_FIXTURE_FILES > 0
    // DIAG ONLY: duzy katalog dla testow przewijania/wyszukiwania Eksploratora
    // (/uzytkownicy/Pulpit/duzy z N plikami plik0000.txt ...). Nie istnieje w produkcji.
    if (::zapewnij_katalog("/uzytkownicy/Pulpit/duzy")) {
        unsigned utworzone = 0;
        for (unsigned i = 0; i < BURSZTYN_DIAG_FIXTURE_FILES; ++i) {
            char nazwa[64] = "/uzytkownicy/Pulpit/duzy/plik0000.txt";
            nazwa[29] = char('0' + (i / 1000) % 10); nazwa[30] = char('0' + (i / 100) % 10);
            nazwa[31] = char('0' + (i / 10) % 10);   nazwa[32] = char('0' + i % 10);
            if (utworz_plik(nazwa)) ++utworzone;
        }
        wypisz_log(utworzone == BURSZTYN_DIAG_FIXTURE_FILES ? "[DIAG FIXTURE] pliki utworzone" : "[DIAG FIXTURE] BLAD tworzenia plikow");
    }
#endif

    /* ---------------------------------------------------------------------
     * Pierwszy proces Ring 3
     * ------------------------------------------------------------------ */

#if defined(BURSZTYN_DIAG_BUR_NAGLOWEK) && BURSZTYN_DIAG_BUR_NAGLOWEK
    diag_bur_naglowek("przed-uruchomieniem");
#endif
    {   /* Faza 4C-D: aplikacje BUR v2 (w tym Menedzer Okien) wymagaja bezpiecznej entropii dla ASLR. Dostawca
         * (bezpieczenstwo.cpp) dziala fail-closed: RDRAND albo VirtIO-RNG. Brak obu = jawny komunikat zamiast
         * ogolnego bledu loadera (polityka bez zmian - zadnego slabego zrodla zastepczego). */
        uint8_t proba_entropii[16];
        const bool entropia = bursztyn_krypto_wypelnij_losowe(proba_entropii, sizeof(proba_entropii));
        for (auto& b : proba_entropii) static_cast<volatile uint8_t&>(b) = 0;
        if (!entropia) {
            zatrzymaj_start(
                "Brak bezpiecznego zrodla entropii (RDRAND albo VirtIO-RNG). Aplikacje BUR v2 wymagaja losowego "
                "ukladu ASLR - start zatrzymany (fail-closed).");
        }
    }
    if (!bws_uruchom_program_z_pliku(
            "/menedzer_okien.bur",
            PZB_USLUGI,
            PRAWA_MENEDZERA_OKIEN,
            false)) {

        zatrzymaj_start(
            "Loader nie utworzyl procesu Menedzera Okien.");
    }

    // Persisted JPEG is decoded by the Ring 3 Tapety process after boot.
    if (tapety_czy_jpeg_do_przywrocenia()) {
        (void)bws_uruchom_program_z_pliku_z_argumentem(
            TAPETY_PROGRAM, PZB_UZYTKOWNIK,
            PRAWO_GUI | PRAWO_PLIKI_CZYTAJ, false, "--restore");
    }

    if (zadano_test_stack_guard(g_multiboot_info_ptr)) {
        wypisz_log("\n[TEST] Wywolanie kontrolowanego testu naruszenia guard page stosu jadra...\n");
        stos_wykonaj_test_przepelnienia(0);
    }

    /* Zwykly start systemu uruchamia tylko Menedzera Okien. Test jest
       aplikacja developerska uruchamiana recznie. Osobny obraz regresyjny
       zadaje jawny tryb automatyczny w wierszu polecen Multiboot2. */
    if (zadano_automatyczne_testy(g_multiboot_info_ptr)) {
        aktualizacja_samotest_automatyczny();
        (void)bws_uruchom_program_z_pliku_z_argumentem(
            "/programy/test.cebula/test.bur",
            PZB_UZYTKOWNIK,
            PRAWO_GUI | PRAWO_URUCHOM_PROGRAM | PRAWO_PLIKI_CZYTAJ,
            false,
            "--automated");
    }

    if(instalator_tryb()){
        // Scheduler jeszcze nieaktywny: pierwszy wolny PID jest przydzielany tylko temu startowi.
        int pid=1;while(pid<MAKS_PROCESOW&&tablica_procesow[pid].stan!=PROCES_PUSTY)++pid;
        if(pid==MAKS_PROCESOW||!bws_uruchom_program_z_pliku(INSTALATOR_PROGRAM,PZB_ZAUFANE,PRAWO_GUI|PRAWO_SYSTEM_CONFIG,false))
            zatrzymaj_start("Loader instalatora nie powiodl sie.");
        instalator_autoryzuj(pid);
        klog_serial("[INSTALL] Installer mode ready; disk sector writes before GUI = 0 (enforced live RAM filesystem).");
    }

    /*
     * Flaga musi zostac ustawiona PRZED STI.
     * Pierwsze przerwanie timera moze od razu wykonac PrzelaczKontekst().
     */
    const bool hda_qemu_regression_requested = zadano_automatyczne_testy(
        g_multiboot_info_ptr, "bursztyn.test=hda-tone");
    const bool hda_ring3_requested = zadano_automatyczne_testy(g_multiboot_info_ptr, "bursztyn.test=hda-ring3");
    const bool hda_pcm_regression_requested = zadano_automatyczne_testy(
        g_multiboot_info_ptr, "bursztyn.test=hda-pcm");
    t_kernel_ready_us = hpet_dostepny() ? czas_monotoniczny_us() : 0;

    wielozadaniowosc_aktywna = true;

    wypisz_log(
        "[SCHED] Wielozadaniowosc Round-Robin aktywna.");

    wypisz_log(
        "--------------------------------------------------");
    wypisz_log(
        "[KERNEL] Jadro i scheduler gotowe.");

    /*
     * Dopiero teraz dopuszczamy IRQ:
     * - IDT jest gotowe,
     * - APIC jest gotowy,
     * - scheduler jest gotowy,
     * - Menedzer Okien istnieje jako proces Ring 3.
     */
    asm volatile("sti" ::: "memory");

    while (true) {
        hda_ring3_regression(hda_ring3_requested && __atomic_load_n(&system_pulpit_gotowy, __ATOMIC_ACQUIRE));
        hda_qemu_regression_krok(hda_qemu_regression_requested &&
            __atomic_load_n(&system_pulpit_gotowy, __ATOMIC_ACQUIRE) &&
            !powitanie_aktywne());
        const bool pcm_test = hda_pcm_regression_requested &&
            __atomic_load_n(&system_pulpit_gotowy, __ATOMIC_ACQUIRE) &&
            !powitanie_aktywne();
        hda_pcm_regression_krok(pcm_test);
        hda_wykonaj_prace_odroczona();
        usb_obsluz();
        diag_service();
        hda_pcm_regression_krok(pcm_test);
        hda_wykonaj_zaplanowana_prace_odroczona();
        input_service_all();
        virtio_input_obsluz();
        ekran_obsluz_timeout();
        zablokuj_ekran();
        if (__atomic_load_n(&system_pulpit_gotowy, __ATOMIC_ACQUIRE))
            grafika_obsluz_bezczynnosc();
        skladacz_obrazu_obsluz_dirty();
        odblokuj_ekran();
        /*
         * Odroczona zmiana geometrii. Musi byc POZA blokada ekranu, bo
         * transakcja zmiany trybu sama ja bierze (spinlock bez reentrancji).
         * Petla kompozytora tylko zglasza zadanie; my je tu realizujemy.
         */
        (void)skladacz_obrazu_wykonaj_zmiane_geometrii();
        hda_pcm_regression_krok(pcm_test);
        hda_wykonaj_zaplanowana_prace_odroczona();
        /*
         * STI przed HLT chroni idle przed przypadkowym pozostawieniem IF=0
         * przez kod, ktory w przyszlosci moze wejsc do tej petli.
         */
        /*
         * Keep HLT time out of PID 0's runnable CPU bucket. The diagnostic
         * bracket is inert in normal builds and does not alter scheduling.
         * CLI makes the begin/sti-hlt transition atomic with respect to IRQs.
         */
#if defined(BURSZTYN_TEST_WX) && BURSZTYN_TEST_WX && defined(BURSZTYN_TEST_4CS2) && BURSZTYN_TEST_4CS2
        if (g_diag4cs2_stres_oczekuje) {   // Faza 4C-S2, wylacznie wariant testowy
            g_diag4cs2_stres_oczekuje = false;
            diag4cs2_spij_ms(30000);       // sondy Ring 3 (uruchomione przy pulpicie) koncza sie i sa sprzatane
            diag4cs2_stres();
            wypisz_log("[SONDA-4CS2] TESTY ZAKONCZONE");
        }
#endif
#if BURSZTYN_DIAG_SHM_6S4
        if (g_diag6s4_oczekuje) {   // Faza 6-S.4, wylacznie wariant diagnostyczny
            g_diag6s4_oczekuje = false;
            Diag6s4::spij_ms(20000);
            Diag6s4::przebieg();
            wypisz_log("[6S4-KVM] TESTY ZAKONCZONE");
        }
#endif
        asm volatile("cli" ::: "memory");
        gui_perf_idle_begin();
        scheduler_bezczynnosc_poczatek();   // Menedzer zadan: HLT to bezczynnosc, nie praca PID 0
        asm volatile(
            "sti; hlt"
            :
            :
            : "memory");
        scheduler_bezczynnosc_koniec();
        gui_perf_idle_end();
        hda_wykonaj_zaplanowana_prace_odroczona();
    }
}
