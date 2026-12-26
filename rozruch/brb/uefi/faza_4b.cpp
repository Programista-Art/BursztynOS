#include "faza_4b.h"

#include "mapa_uefi.h"
#include "../wspolne/pamiec_podstawowa.h"
#include "../../../jadro/arch/metadane_jadra.h"
#include "../../../jadro/mm/plan_przejscia.h"

namespace brb {

namespace KP = KontraktPamieci;
static_assert(FINALIZACJA_MAKS_PROB >= EBS_MAKS_PROB, "kazda proba EBS wymaga przebudowy mapy");

namespace {

constexpr uint64_t STRONA = 0x1000;
const EFI_GUID GUID_GOP = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
const EFI_GUID GUID_SCIEZKA_URZADZENIA = EFI_DEVICE_PATH_PROTOCOL_GUID;

uint64_t strony_na_bajty(uint64_t strony) { return strony * STRONA; }
uint64_t bajty_na_strony(uint64_t b) { return (b + STRONA - 1) / STRONA; }

bool przecina(uint64_t a, uint64_t n, uint64_t b, uint64_t m) { return a < b + m && b < a + n; }

// ---------------------------------------------------------------------------------------------------------------
// Dostep fizyczny dla ACPI: wylacznie zakresy opisane w znormalizowanej mapie, bez MMIO i bez luk.
struct KontekstOdczytu {
    const DostepFizyczny* pamiec;
    const MapaNormalizowana* mapa;
#if defined(BRB_TEST_4B) && BRB_TEST_4B == 6
    uint8_t zepsuta[ACPI_RSDP_MAKS];
#endif
};

const uint8_t* czytaj_opisane(void* k, uint64_t pa, uint64_t n) {
    auto* c = static_cast<KontekstOdczytu*>(k);
    KlasaNormalizowana kl = KlasaNormalizowana::Nieznana;
    if (!klasa_zakresu(*c->mapa, pa, n, &kl) || kl == KlasaNormalizowana::Mmio) return nullptr;
    const uint8_t* p = c->pamiec->wskaznik(c->pamiec->kontekst, pa, n);
#if defined(BRB_TEST_4B) && BRB_TEST_4B == 6
    // TYLKO test: lokalna KOPIA z jednym zmienionym bajtem (pamiec firmware nietknieta) - suma RSDP musi zawiesc.
    if (p && n <= ACPI_RSDP_MAKS && n >= ACPI_RSDP_V1) {
        brb_memcpy(c->zepsuta, p, n);
        c->zepsuta[9] ^= 0x5A;
        return c->zepsuta;
    }
#endif
    return p;
}

const uint8_t* czytaj_kontrakt(void* k, uint64_t pa, uint64_t n) {
    auto* p = static_cast<const DostepFizyczny*>(k);
    return p->wskaznik(p->kontekst, pa, n);
}

struct Stan4b {
    const StanR2* r2;
    KontekstF4b* k;
    RaportF4b* r;
    LogSzeregowy* log;
    EFI_BOOT_SERVICES* bs;
    BladF4b blad;
    EFI_STATUS status;
    EFI_GRAPHICS_OUTPUT_PROTOCOL* gop;
    void porazka(BladF4b b, EFI_STATUS s) {
        if (blad != BladF4b::Brak) return;
        blad = b;
        status = s;
        log->tekst("[BRB] blad fazy 4B: BRB-E8");
        log->znak(char('0' + uint32_t(b) / 10));
        log->znak(char('0' + uint32_t(b) % 10));
        log->znak(' ');
        log->linia(opis_bledu_f4b(b));
    }
    bool ok() const { return blad == BladF4b::Brak; }
};

EFI_STATUS przydziel4b(Stan4b& s, EFI_MEMORY_TYPE typ, UINTN strony, RodzajZasobu rodzaj, uint64_t* adres, MapowanieZasobu m) {
    bool kol = false;
    const EFI_STATUS st = przydziel_zasob(s.bs, &s.r2->raport->rejestr, typ, strony, rodzaj, adres, *s.log, &kol);
    if (EFI_ERROR(st)) {
        s.r->adres_bledu = 0;
        s.porazka(kol ? BladF4b::Rejestr : BladF4b::Przydzial, kol ? EFI_LOAD_ERROR : st);
        return st;
    }
    uint8_t* p = s.r2->pamiec->wskaznik(s.r2->pamiec->kontekst, *adres, strony_na_bajty(strony));
    if (!p) { s.porazka(BladF4b::Przydzial, EFI_LOAD_ERROR); return EFI_LOAD_ERROR; }
    brb_memset(p, 0, strony_na_bajty(strony));
    rejestr_ustaw_mapowanie(&s.r2->raport->rejestr, *adres, m);
    return EFI_SUCCESS;
}

// ---------------------------------------------------------------------------------------------------------------
void zaladuj_moduly(Stan4b& s) {
    const OpisModulu* opisy = s.k->moduly ? s.k->moduly : MODULY_DOMYSLNE;
    const uint32_t n = s.k->moduly ? s.k->liczba_modulow : LICZBA_MODULOW_DOMYSLNYCH;
    s.r->blad_modulu = waliduj_opisy(opisy, n);
    if (s.r->blad_modulu != BladModulu::Brak) { s.porazka(BladF4b::Modul, EFI_INVALID_PARAMETER); return; }
    uint64_t suma = 0;
    for (uint32_t i = 0; i < n && s.ok(); ++i) {
        const OpisModulu& o = opisy[i];
        const CHAR16* sciezka = reinterpret_cast<const CHAR16*>(o.sciezka);
#if defined(BRB_TEST_4B) && BRB_TEST_4B == 1
        if (o.wymagany) sciezka = u"\\boot\\brak_modulu_testowego.pak";   // TYLKO test: brak wymaganego modulu
#endif
        UINT64 maks_adres = MODUL_LIMIT_ADRESU - 1;
#if defined(BRB_TEST_4B) && BRB_TEST_4B == 3
        if (o.wymagany) maks_adres = 0xFFF;   // TYLKO test: zadanie niemozliwe - prawdziwa odmowa AllocatePages
#endif
        BuforJadra b{0, 0, 0};
        // Faza 6: sciezka '/' = ISO 9660 nosnika nadrzednego (tylko gdy nosnik zidentyfikowany); '\' = SFS (Faza 5).
        WynikPliku w;
        if (o.sciezka_ascii && o.sciezka_ascii[0] == '/') {
            w = s.k->iso ? wczytaj_plik_iso(*s.k->iso, o.sciezka_ascii, MODUL_MAKS_ROZMIAR, &b, *s.log, maks_adres)
                         : WynikPliku{EFI_NOT_READY, BladPliku::NosnikIso, 0};
        } else {
            w = wczytaj_plik_jadra(s.bs, s.k->urzadzenie, sciezka, MODUL_MAKS_ROZMIAR, &b, *s.log, maks_adres,
                                   o.sciezka_ascii);
        }
        if (w.blad != BladPliku::Brak) {
            s.r->blad_pliku = w.blad;
            if (!o.wymagany && w.blad == BladPliku::BrakPliku) {
                ++s.r->moduly_pominiete;
                s.log->tekst("[BRB] 4B modul opcjonalny nieobecny: ");
                s.log->linia(o.sciezka_ascii);
                continue;
            }
            s.r->blad_modulu = w.blad == BladPliku::Alokacja ? BladModulu::Alokacja
                               : (w.blad == BladPliku::BrakPliku && o.wymagany) ? BladModulu::BrakWymaganego
                                                                                : BladModulu::Odczyt;
            s.log->tekst("[BRB] 4B modul ");
            s.log->tekst(o.sciezka_ascii);
            s.log->tekst(o.wymagany ? " (wymagany)" : " (opcjonalny)");
            s.log->tekst(": ");
            s.log->linia(opis_bledu_pliku(w.blad, RodzajPliku::Modul));
            if (o.wymagany || w.blad != BladPliku::BrakPliku) { s.porazka(BladF4b::Modul, EFI_ERROR(w.status) ? w.status : EFI_LOAD_ERROR); return; }
            continue;
        }
        int32_t kol = -1;
        if (rejestr_dodaj(&s.r2->raport->rejestr, b.adres, b.strony, RodzajZasobu::ModulRozruchu, false, &kol) != BladRejestru::Brak) {
            zwolnij_bufor_jadra(s.bs, &b);
            s.r->blad_modulu = BladModulu::Kolizja;
            s.porazka(BladF4b::Modul, EFI_LOAD_ERROR);
            return;
        }
        rejestr_ustaw_mapowanie(&s.r2->raport->rejestr, b.adres, MapowanieZasobu::TozsamoscR);
        const ObrazJadra::Uklad& u = *s.r2->uklad;
        s.r->blad_modulu = waliduj_zaladowany(b.adres, b.rozmiar, suma, u.va_poczatek, u.va_koniec - u.va_poczatek);
        if (s.r->blad_modulu == BladModulu::Brak) s.r->blad_modulu = waliduj_tresc(o.etykieta, b.dane(), b.rozmiar);
        if (s.r->blad_modulu != BladModulu::Brak) {
            s.log->tekst("[BRB] 4B modul ");
            s.log->tekst(o.sciezka_ascii);
            s.log->tekst(" odrzucony: ");
            s.log->linia(opis_bledu_modulu(s.r->blad_modulu));
            s.porazka(BladF4b::Modul, EFI_LOAD_ERROR);
            return;
        }
        suma += b.rozmiar;
        ZaladowanyModul& z = s.r->moduly[s.r->liczba_modulow++];
        z = ZaladowanyModul{b.adres, b.rozmiar, b.strony, o.etykieta, odcisk_fnv1a64(b.dane(), b.rozmiar)};
        s.log->tekst("[BRB] 4B modul ");
        s.log->tekst(o.etykieta);
        s.log->tekst(" PA=");
        s.log->hex(z.adres);
        s.log->tekst(" rozmiar=");
        s.log->dziesietnie(z.rozmiar);
        s.log->tekst(" fnv1a64=");
        s.log->hex(z.odcisk);
        s.log->linia(" (EfiLoaderData <4GiB, tozsamosc R)");
    }
}

// ---------------------------------------------------------------------------------------------------------------
struct WynikEnumeracji {
    TrybGop tryby[F4B_MAKS_TRYBOW];
    uint32_t liczba;
};

bool enumeruj(Stan4b& s, EFI_GRAPHICS_OUTPUT_PROTOCOL* g, WynikEnumeracji* w) {
    w->liczba = 0;
    if (!g || !g->QueryMode || !g->SetMode || !g->Mode) return false;
    const uint32_t maks = g->Mode->MaxMode < F4B_MAKS_TRYBOW ? g->Mode->MaxMode : F4B_MAKS_TRYBOW;
    for (uint32_t i = 0; i < maks; ++i) {
        UINTN rozmiar = 0;
        EFI_GRAPHICS_OUTPUT_MODE_INFORMATION* info = nullptr;
        const EFI_STATUS st = g->QueryMode(g, i, &rozmiar, &info);
        if (EFI_ERROR(st) || !info) continue;
        if (rozmiar >= sizeof(EFI_GRAPHICS_OUTPUT_MODE_INFORMATION)) {
            TrybGop& t = w->tryby[w->liczba++];
            t = TrybGop{i, info->HorizontalResolution, info->VerticalResolution, info->PixelFormat,
                        info->PixelInformation.RedMask, info->PixelInformation.GreenMask, info->PixelInformation.BlueMask,
                        info->PixelInformation.ReservedMask, info->PixelsPerScanLine};
#if defined(BRB_TEST_4B) && BRB_TEST_4B == 4
            t.format = GOP_FORMAT_RGBX;   // TYLKO test: wszystkie tryby XBGR8888 (nieobslugiwane przez jadro)
#endif
        }
        const EFI_STATUS sz = s.bs->FreePool(info);   // bufor QueryMode nalezy do wywolujacego (UEFI 12.9)
        if (EFI_ERROR(sz)) s.log->linia("[BRB] 4B GOP: FreePool informacji trybu nieudane");
    }
    return w->liczba > 0;
}

void grafika(Stan4b& s, WynikEnumeracji* en) {
    if (!s.bs->LocateHandleBuffer || !s.bs->HandleProtocol || !s.bs->FreePool) {
        s.r->blad_grafiki = BladGrafiki::BrakProtokolu;
        s.porazka(BladF4b::Grafika, EFI_UNSUPPORTED);
        return;
    }
    UINTN n = 0;
    EFI_HANDLE* uchwyty = nullptr;
    EFI_STATUS st = s.bs->LocateHandleBuffer(ByProtocol, &GUID_GOP, nullptr, &n, &uchwyty);
    if (EFI_ERROR(st) || !uchwyty || n == 0) {
        if (uchwyty) (void)s.bs->FreePool(uchwyty);
        s.r->blad_grafiki = BladGrafiki::BrakProtokolu;
        s.porazka(BladF4b::Grafika, EFI_ERROR(st) ? st : EFI_NOT_FOUND);
        return;
    }
    // Deterministycznie: najpierw uchwyty z EFI_DEVICE_PATH (konsola sprzetowa), potem pozostale; pierwszy zgodny.
    EFI_GRAPHICS_OUTPUT_PROTOCOL* wybrany = nullptr;
    int32_t idx = -1;
    BladGrafiki bw = BladGrafiki::ZadenTrybNiezgodny;
    for (int przebieg = 0; przebieg < 2 && !wybrany; ++przebieg) {
        for (UINTN i = 0; i < n && !wybrany; ++i) {
            VOID* sc = nullptr;
            const bool ma_sciezke = !EFI_ERROR(s.bs->HandleProtocol(uchwyty[i], &GUID_SCIEZKA_URZADZENIA, &sc)) && sc;
            if (ma_sciezke != (przebieg == 0)) continue;
            VOID* gp = nullptr;
            if (EFI_ERROR(s.bs->HandleProtocol(uchwyty[i], &GUID_GOP, &gp)) || !gp) continue;
            auto* g = static_cast<EFI_GRAPHICS_OUTPUT_PROTOCOL*>(gp);
            if (!enumeruj(s, g, en)) continue;
            BladGrafiki b = BladGrafiki::Brak;
            idx = wybierz_tryb(en->tryby, en->liczba, g->Mode->Mode, s.k->grafika, &b);
            if (idx >= 0) wybrany = g;
            else bw = b;
        }
    }
    const EFI_STATUS sz = s.bs->FreePool(uchwyty);
    if (EFI_ERROR(sz)) s.log->linia("[BRB] 4B GOP: FreePool bufora uchwytow nieudane");
    if (!wybrany) {
        s.r->blad_grafiki = bw;
        s.porazka(BladF4b::Grafika, EFI_UNSUPPORTED);
        return;
    }
    s.gop = wybrany;
    s.r->trybow = en->liczba;
    s.r->tryb_pierwotny = wybrany->Mode->Mode;
    const TrybGop& t = en->tryby[idx];
    if (t.numer != wybrany->Mode->Mode) {
        st = wybrany->SetMode(wybrany, t.numer);
        if (EFI_ERROR(st)) { s.r->blad_grafiki = BladGrafiki::BladFirmware; s.porazka(BladF4b::Grafika, st); return; }
        s.r->tryb_zmieniony = true;
    }
    // Geometria wg Mode PO wyborze (adres i rozmiar moga zalezec od trybu).
    const EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE* m = wybrany->Mode;
    if (!m->Info || m->SizeOfInfo < sizeof(EFI_GRAPHICS_OUTPUT_MODE_INFORMATION) || m->Mode != t.numer) {
        s.r->blad_grafiki = BladGrafiki::InfoNiepoprawne;
        s.porazka(BladF4b::Grafika, EFI_DEVICE_ERROR);
        return;
    }
    TrybGop akt{m->Mode, m->Info->HorizontalResolution, m->Info->VerticalResolution, m->Info->PixelFormat,
                m->Info->PixelInformation.RedMask, m->Info->PixelInformation.GreenMask, m->Info->PixelInformation.BlueMask,
                m->Info->PixelInformation.ReservedMask, m->Info->PixelsPerScanLine};
    uint64_t rozmiar_fb = m->FrameBufferSize;
#if defined(BRB_TEST_4B) && BRB_TEST_4B == 5
    rozmiar_fb = uint64_t(akt.piksele_na_linie) * 4 * akt.wysokosc - STRONA;   // TYLKO test: bufor za maly
#endif
    s.r->blad_grafiki = waliduj_framebuffer(akt, m->FrameBufferBase, rozmiar_fb, s.r2->cpu->bity_fizyczne, &s.r->framebuffer);
    if (s.r->blad_grafiki != BladGrafiki::Brak) { s.porazka(BladF4b::Grafika, EFI_UNSUPPORTED); return; }
    const OpisFramebuffera& f = s.r->framebuffer;
    // Framebuffer: zakres ZEWNETRZNY w rejestrze (chroniony, nigdy FreePages) - kontrola kolizji z wlasnymi zasobami.
    const uint64_t fb0 = f.adres & ~(STRONA - 1);
    const uint64_t fbs = bajty_na_strony(f.adres + f.rozmiar_widoczny - fb0);
    int32_t kol = -1;
    if (rejestr_dodaj(&s.r2->raport->rejestr, fb0, fbs, RodzajZasobu::Framebuffer, true, &kol) != BladRejestru::Brak) {
        s.porazka(BladF4b::Rejestr, EFI_LOAD_ERROR);
        return;
    }
    rejestr_ustaw_mapowanie(&s.r2->raport->rejestr, fb0, MapowanieZasobu::PoVmm);
    s.log->tekst("[BRB] 4B GOP: tryb ");
    s.log->dziesietnie(f.numer_trybu);
    s.log->znak(' ');
    s.log->dziesietnie(f.szerokosc);
    s.log->znak('x');
    s.log->dziesietnie(f.wysokosc);
    s.log->tekst(" pitch=");
    s.log->dziesietnie(f.pitch);
    s.log->tekst(f.format_gop == GOP_FORMAT_BGRX ? " format=BGRX(XRGB8888)" : " format=PixelBitMask(XRGB8888)");
    s.log->tekst(" FB=");
    s.log->hex(f.adres);
    s.log->tekst(" FrameBufferSize=");
    s.log->dziesietnie(f.rozmiar_firmware);
    s.log->tekst(" widoczne=");
    s.log->dziesietnie(f.rozmiar_widoczny);
    s.log->tekst(" trybow=");
    s.log->dziesietnie(en->liczba);
    s.log->linia(s.r->tryb_zmieniony ? " (SetMode; tryb pierwotny zostanie przywrocony)" : " (tryb biezacy, bez SetMode)");
}

void przywroc_tryb(Stan4b& s) {
    if (!s.gop || !s.r->tryb_zmieniony) return;
    const EFI_STATUS st = s.gop->SetMode(s.gop, s.r->tryb_pierwotny);
    s.r->tryb_przywrocony = !EFI_ERROR(st);
    s.log->tekst("[BRB] 4B GOP: przywrocenie trybu pierwotnego ");
    s.log->dziesietnie(s.r->tryb_pierwotny);
    s.log->linia(s.r->tryb_przywrocony ? " OK" : " NIEUDANE");
    if (!s.r->tryb_przywrocony) s.porazka(BladF4b::PrzywrocenieTrybu, st);
}

// ---------------------------------------------------------------------------------------------------------------
struct Pakiet {
    MapaNormalizowana mapa;
    UINTN rozmiar_mapy, klucz, krok;
    UINT32 wersja;
    PlanPojemnosci plan;
    ModulMb2 moduly[MODULY_MAKS];
    ModulOczekiwany oczekiwane[MODULY_MAKS];
    // Faza 6: pojemnosci liczone z MODULY_MAKS (wczesniej stale 24 - przy pelnym zestawie Live przepelnienie).
    ZakresWlasny przejmowane[F4B_MAKS_ZASOBOW + 2];
    uint32_t liczba_przejmowanych;
    ZasobKontraktu zasoby[F4B_MAKS_ZASOBOW];
    uint32_t liczba_zasobow;
    WynikEnumeracji* enumeracja;
};

void migawka_i_normalizacja(Stan4b& s, Pakiet& p, uint8_t* bufor_fw) {
    WidokMapy w{};
    const WynikMapy wm = pobierz_mape_do_bufora(s.bs, bufor_fw, UINTN(s.r->bufor_mapy_bajty), &p.rozmiar_mapy, &p.klucz,
                                                &p.krok, &p.wersja, &w);
    if (wm.blad != BladPobraniaMapy::Brak) {
        s.r->blad_mapy = wm.blad_walidacji;
        s.log->tekst("[BRB] 4B mapa: ");
        s.log->linia(opis_bledu_pobrania_mapy(wm.blad));
        s.porazka(BladF4b::Mapa, wm.status);
        return;
    }
    s.r->klucz_migawki = p.klucz;
    s.r->blad_normalizacji = normalizuj_mape(w, p.klucz, &p.mapa);
    if (s.r->blad_normalizacji != BladNormalizacji::Brak) { s.porazka(BladF4b::Normalizacja, EFI_LOAD_ERROR); return; }
    s.r->deskryptory = p.mapa.deskryptory;
    s.r->zakresy_znormalizowane = p.mapa.liczba;
    s.r->luki = p.mapa.luki;
    s.log->tekst("[BRB] 4B mapa (MIGAWKA, nie mapa ostateczna EBS): deskryptory=");
    s.log->dziesietnie(p.mapa.deskryptory);
    s.log->tekst(" krok=");
    s.log->dziesietnie(p.krok);
    s.log->tekst(" zakresy=");
    s.log->dziesietnie(p.mapa.liczba);
    s.log->tekst(" scalone=");
    s.log->dziesietnie(p.mapa.scalone);
    s.log->tekst(" luki=");
    s.log->dziesietnie(p.mapa.luki);
    s.log->tekst(" strony: dostepne=");
    s.log->dziesietnie(p.mapa.strony_klasy[uint8_t(KlasaNormalizowana::Dostepna)]);
    s.log->tekst(" BS=");
    s.log->dziesietnie(p.mapa.strony_klasy[uint8_t(KlasaNormalizowana::OdzyskiwalnaPoEbs)]);
    s.log->tekst(" ladowarka=");
    s.log->dziesietnie(p.mapa.strony_klasy[uint8_t(KlasaNormalizowana::Ladowarka)]);
    s.log->tekst(" runtime=");
    s.log->dziesietnie(p.mapa.strony_klasy[uint8_t(KlasaNormalizowana::UslugiRuntime)]);
    s.log->tekst(" nvs=");
    s.log->dziesietnie(p.mapa.strony_klasy[uint8_t(KlasaNormalizowana::AcpiNvs)]);
    s.log->znak('\n');
    // Wlasnosc: kazdy wlasny zasob na deskryptorze ladowarki, zaden na NVS.
    const RejestrZasobow& rej = s.r2->raport->rejestr;
    for (uint32_t i = 0; i < rej.liczba; ++i) {
        const WpisZasobu& z = rej.wpisy[i];
        if (!z.wlasny || z.chroniony) continue;
        KlasaNormalizowana k = KlasaNormalizowana::Nieznana;
        const uint64_t dl = strony_na_bajty(z.strony);
        if (przecina_klase(p.mapa, z.adres, dl, KlasaNormalizowana::AcpiNvs) || !klasa_zakresu(p.mapa, z.adres, dl, &k) ||
            k != KlasaNormalizowana::Ladowarka) {
            s.r->adres_bledu = z.adres;
            s.log->tekst("[BRB] 4B wlasnosc: zasob ");
            s.log->tekst(nazwa_zasobu(z.rodzaj));
            s.log->tekst(" ");
            s.log->hex(z.adres);
            s.log->linia(" nie lezy w calosci na pamieci ladowarki");
            s.porazka(BladF4b::Wlasnosc, EFI_ABORTED);
            return;
        }
    }
    s.log->linia("[BRB] 4B wlasnosc: wszystkie wlasne zasoby na deskryptorach EfiLoader*, zaden na ACPI NVS");
}

void acpi(Stan4b& s, Pakiet& p) {
    KontekstOdczytu ko{s.r2->pamiec, &p.mapa
#if defined(BRB_TEST_4B) && BRB_TEST_4B == 6
                       , {}
#endif
    };
    const DostepOdczytu d{czytaj_opisane, &ko};
    uint64_t liczba = s.k->st ? s.k->st->NumberOfTableEntries : 0;
#if defined(BRB_TEST_4B) && BRB_TEST_4B == 7
    liczba = 0;   // TYLKO test: brak wpisow ACPI w tablicy konfiguracji
#endif
    const uint64_t tablica = s.k->st ? reinterpret_cast<uintptr_t>(s.k->st->ConfigurationTable) : 0;
    s.r->blad_acpi = znajdz_rsdp(d, tablica, liczba, &s.r->acpi);
    if (s.r->blad_acpi != BladAcpi::Brak) {
        s.log->tekst("[BRB] 4B ACPI: ");
        s.log->linia(opis_bledu_acpi(s.r->blad_acpi));
        s.porazka(BladF4b::Acpi, EFI_NOT_FOUND);
        return;
    }
    const WynikAcpi& a = s.r->acpi;
    s.log->tekst("[BRB] 4B ACPI: RSDP PA=");
    s.log->hex(a.adres);
    s.log->tekst(a.z_guid_20 ? " (ACPI_20_TABLE_GUID)" : " (ACPI_TABLE_GUID)");
    s.log->tekst(" rewizja=");
    s.log->dziesietnie(a.rewizja);
    s.log->tekst(" dlugosc=");
    s.log->dziesietnie(a.dlugosc);
    s.log->tekst(" RSDT=");
    s.log->hex(a.rsdt);
    s.log->tekst(" XSDT=");
    s.log->hex(a.xsdt);
    s.log->linia(" sumy v1+rozszerzona OK; kopia w MBI, tabele w pamieci firmware");
    // Tablica systemowa EFI: tag 12 tylko gdy lezy w pamieci runtime (wazna po EBS).
    KlasaNormalizowana k = KlasaNormalizowana::Nieznana;
    const uint64_t st_pa = reinterpret_cast<uintptr_t>(s.k->st);
    if (st_pa && klasa_zakresu(p.mapa, st_pa, sizeof(EFI_SYSTEM_TABLE), &k) && k == KlasaNormalizowana::UslugiRuntime) {
        s.r->tablica_systemowa = st_pa;
        s.log->tekst("[BRB] 4B EFI: tablica systemowa ");
        s.log->hex(st_pa);
        s.log->linia(" w pamieci runtime - tag 12 (jadro uzywa wylacznie obecnosci tagu)");
    } else {
        s.log->linia("[BRB] 4B EFI: tablica systemowa poza pamiecia runtime - tag 12 NIE publikowany");
    }
}

}  // namespace

// ===============================================================================================================
EFI_STATUS faza_4b_kontynuacja(void* kontekst, const StanR2& r2) {
    auto* k = static_cast<KontekstF4b*>(kontekst);
    if (!k || !k->raport || !r2.bs || !r2.pamiec || !r2.uklad || !r2.raport || !r2.log) return EFI_INVALID_PARAMETER;
    RaportF4b* r = k->raport;
    brb_memset(r, 0, sizeof(*r));
    Stan4b s{&r2, k, r, r2.log, r2.bs, BladF4b::Brak, EFI_SUCCESS, nullptr};
    LogSzeregowy& log = *r2.log;
    const DostepFizyczny& pam = *r2.pamiec;
    RaportR2& rr = *r2.raport;
    const ObrazJadra::Uklad& uklad = *r2.uklad;
    log.linia("[BRB] etap 4B: informacje rozruchu, mapa, GOP, ACPI, moduly, kontrakt natywny (bez EBS, bez skoku)");

    // ---- 1. Zasoby ----
    r->etap = EtapF4b::Zasoby;
    UINTN rozmiar_teraz = 0, krok_teraz = 0;
    {
        const WynikMapy wz = zapytaj_o_rozmiar_mapy(s.bs, &rozmiar_teraz, &krok_teraz);
        if (wz.blad != BladPobraniaMapy::Brak) s.porazka(BladF4b::Mapa, wz.status);
    }
    Pakiet* pk = nullptr;
    PlanPojemnosci plan{};
    if (s.ok()) {
        plan = planuj_pojemnosc(uint32_t(rozmiar_teraz / krok_teraz), krok_teraz);
        r->bufor_mapy_bajty = bajty_na_strony(plan.bajty_firmware) * STRONA;
        r->pojemnosc_zakresow = plan.zakresy;
#if defined(BRB_TEST_4B) && BRB_TEST_4B == 8
        r->pojemnosc_zakresow = 4;   // TYLKO test: wyczerpanie pojemnosci mapy znormalizowanej
#endif
        // Obszar roboczy: Pakiet | zakresy mapy znormalizowanej | enumeracja trybow GOP (niezalezna od rozmiaru mapy).
        const uint64_t bajty_obszaru = sizeof(Pakiet) + uint64_t(plan.zakresy) * sizeof(ZakresNormalizowany) +
                                       sizeof(WynikEnumeracji);
        log.tekst("[BRB] 4B plan pojemnosci: deskryptory=");
        log.dziesietnie(rozmiar_teraz / krok_teraz);
        log.tekst(" krok=");
        log.dziesietnie(krok_teraz);
        log.tekst(" bufor_firmware=");
        log.dziesietnie(r->bufor_mapy_bajty);
        log.tekst(" B zakresy=");
        log.dziesietnie(plan.zakresy);
        log.tekst(" maks_tag6=");
        log.dziesietnie(plan.maks_tag_mapy);
        log.linia(" B (wstepnie, bez alokacji przy finalizacji)");
        struct { UINTN strony; EFI_MEMORY_TYPE typ; RodzajZasobu rodzaj; uint64_t* adres; MapowanieZasobu m; } z[6] = {
            {1, EfiLoaderData, RodzajZasobu::KontraktNatywny, &r->kontrakt_pa, MapowanieZasobu::TozsamoscR},
            {1, EfiLoaderData, RodzajZasobu::Deskryptory, &r->deskryptory_pa, MapowanieZasobu::TozsamoscRW},
            {1, EfiLoaderData, RodzajZasobu::TablicaIdt, &r->idt_pa, MapowanieZasobu::TozsamoscR},
            {F4B_STRONY_IST, EfiLoaderData, RodzajZasobu::StosyIst, &r->ist_pa, MapowanieZasobu::TozsamoscRW},
            {UINTN(bajty_na_strony(r->bufor_mapy_bajty)), EfiLoaderData, RodzajZasobu::BuforMapyFirmware, &r->bufor_mapy_pa,
             MapowanieZasobu::Niemapowany},
            {UINTN(bajty_na_strony(bajty_obszaru)), EfiLoaderData, RodzajZasobu::ObszarRoboczy, &r->obszar_pa,
             MapowanieZasobu::Niemapowany},
        };
        for (auto& x : z) {
#if defined(BRB_TEST_4B) && BRB_TEST_4B == 9
            if (x.rodzaj == RodzajZasobu::KontraktNatywny) {   // TYLKO test: odmowa przydzialu informacji/kontraktu
                log.linia("[BRB] 4B TEST: wstrzyknieta odmowa przydzialu strony kontraktu");
                s.porazka(BladF4b::Przydzial, EFI_OUT_OF_RESOURCES);
                break;
            }
#endif
            if (EFI_ERROR(przydziel4b(s, x.typ, x.strony, x.rodzaj, x.adres, x.m))) break;
        }
        if (s.ok()) {
            pk = reinterpret_cast<Pakiet*>(pam.wskaznik(pam.kontekst, r->obszar_pa, bajty_obszaru));
            if (!pk) s.porazka(BladF4b::Przydzial, EFI_LOAD_ERROR);
        }
        if (s.ok()) {
            pk->mapa.zakresy = reinterpret_cast<ZakresNormalizowany*>(reinterpret_cast<uint8_t*>(pk) + sizeof(Pakiet));
            pk->enumeracja = reinterpret_cast<WynikEnumeracji*>(reinterpret_cast<uint8_t*>(pk->mapa.zakresy) +
                                                                 uint64_t(plan.zakresy) * sizeof(ZakresNormalizowany));
            pk->mapa.pojemnosc = r->pojemnosc_zakresow;
            pk->plan = plan;
        }
        rejestr_ustaw_mapowanie(&rr.rejestr, rr.pula_pa, MapowanieZasobu::TozsamoscR);
        rejestr_ustaw_mapowanie(&rr.rejestr, rr.stos_pa, MapowanieZasobu::TozsamoscRW);
        rejestr_ustaw_mapowanie(&rr.rejestr, rr.kod_pa, MapowanieZasobu::TozsamoscRX);
        rejestr_ustaw_mapowanie(&rr.rejestr, rr.informacje_pa, MapowanieZasobu::TozsamoscR);
        rejestr_ustaw_mapowanie(&rr.rejestr, uklad.pa_poczatek, MapowanieZasobu::OknoJadra);
    }

    // ---- 2. Moduly ----
    if (s.ok()) { r->etap = EtapF4b::Moduly; zaladuj_moduly(s); }

    // ---- 3. GOP ----
    WynikEnumeracji* en = nullptr;
    if (s.ok()) {
        r->etap = EtapF4b::Grafika;
        // Enumeracja w obszarze roboczym (poza stosem BRB), z rozmiarem uwzglednionym w przydziale.
        en = pk->enumeracja;
        grafika(s, en);
    }

    // ---- 4. Migawka mapy + normalizacja + wlasnosc ----
    uint8_t* bufor_fw = s.ok() ? pam.wskaznik(pam.kontekst, r->bufor_mapy_pa, r->bufor_mapy_bajty) : nullptr;
    if (s.ok()) {
        r->etap = EtapF4b::Mapa;
        if (!bufor_fw) s.porazka(BladF4b::Mapa, EFI_LOAD_ERROR);
        else migawka_i_normalizacja(s, *pk, bufor_fw);
    }

    // ---- 5. ACPI ----
    if (s.ok()) { r->etap = EtapF4b::Acpi; acpi(s, *pk); }

    // ---- 6. MBI ----
    uint8_t* mbi = s.ok() ? pam.wskaznik(pam.kontekst, rr.informacje_pa, R2_STRONY_INFORMACJI * STRONA) : nullptr;
    const uint32_t pojemnosc_mbi = uint32_t(R2_STRONY_INFORMACJI * STRONA);
    if (s.ok()) {
        r->etap = EtapF4b::Informacje;
        r->informacje_pa = rr.informacje_pa;
        for (uint32_t i = 0; i < r->liczba_modulow; ++i) {
            pk->moduly[i] = ModulMb2{r->moduly[i].adres, r->moduly[i].adres + r->moduly[i].rozmiar, r->moduly[i].etykieta};
            pk->oczekiwane[i] = ModulOczekiwany{pk->moduly[i].poczatek, pk->moduly[i].koniec, pk->moduly[i].etykieta};
        }
        const DaneInformacji di{s.k->linia_polecen ? s.k->linia_polecen : LINIA_POLECEN_DOMYSLNA, NAZWA_PROGRAMU_ROZRUCHOWEGO, uklad.pa_poczatek, pk->moduly,
                                r->liczba_modulow, &r->framebuffer, &r->acpi, r->tablica_systemowa, &pk->mapa};
        if (!mbi) {
            s.porazka(BladF4b::Informacje, EFI_LOAD_ERROR);
        } else {
            BladNormalizacji bm = BladNormalizacji::Brak;
            r->blad_informacji = serializuj_informacje(di, mbi, pojemnosc_mbi, &r->informacje, &bm);
            if (r->blad_informacji != BladInformacji::Brak) {
                r->blad_normalizacji = bm;
                s.porazka(r->blad_informacji == BladInformacji::BrakPojemnosci ? BladF4b::Pojemnosc : BladF4b::Informacje,
                          EFI_LOAD_ERROR);
            } else if (uint64_t(r->informacje.przes_mapy) + plan.maks_tag_mapy + 8 + 8 > pojemnosc_mbi) {
                s.porazka(BladF4b::Pojemnosc, EFI_BUFFER_TOO_SMALL);   // brak zapasu na wzrost mapy w 4C
            } else {
                r->zakresy_ram_mb2 = r->informacje.zakresy_ram;
                log.tekst("[BRB] 4B MBI: PA=");
                log.hex(rr.informacje_pa);
                log.tekst(" rozmiar=");
                log.dziesietnie(r->informacje.rozmiar);
                log.tekst(" B tagi=");
                log.dziesietnie(r->informacje.liczba_tagow + 2);
                log.tekst(" (1,2,21,3x");
                log.dziesietnie(r->liczba_modulow);
                log.tekst(",8");
                log.tekst(r->tablica_systemowa ? ",12" : "");
                log.tekst(r->acpi.rewizja == 2 ? ",14,15" : ",14");
                log.tekst(",6,0) tag6=");
                log.dziesietnie(r->informacje.rozmiar_mapy);
                log.tekst(" B wpisy_RAM=");
                log.dziesietnie(r->informacje.zakresy_ram);
                log.linia(" (MIGAWKA)");
            }
        }
    }

    // ---- 7. Tablice przejscia z pelna lista tozsamosci ----
    PlanPrzejscia::ZakresTozsamosci t[16 + MODULY_MAKS];
    ZasobTozsamosciowy zt[16 + MODULY_MAKS];
    uint32_t nt = 0;
    if (s.ok()) {
        r->etap = EtapF4b::Tablice;
        auto dodaj_t = [&](uint64_t pa, uint64_t dl, uint32_t klasa, uint32_t klasa_w) {
            t[nt] = PlanPrzejscia::ZakresTozsamosci{pa, dl, klasa, 0};
            zt[nt] = ZasobTozsamosciowy{pa, dl, klasa_w};
            ++nt;
        };
        dodaj_t(rr.kod_pa, R2_STRONY_KODU * STRONA, PlanPrzejscia::KLASA_KOD_PRZEJSCIA, ZASOB_KOD_PRZEJSCIA);
        dodaj_t(rr.stos_pa, R2_STRONY_STOSU * STRONA, PlanPrzejscia::KLASA_STOS, ZASOB_STOS);
        dodaj_t(rr.informacje_pa, R2_STRONY_INFORMACJI * STRONA, PlanPrzejscia::KLASA_TYLKO_ODCZYT, ZASOB_TYLKO_ODCZYT);
        dodaj_t(r->kontrakt_pa, STRONA, PlanPrzejscia::KLASA_TYLKO_ODCZYT, ZASOB_TYLKO_ODCZYT);
        dodaj_t(r->deskryptory_pa, STRONA, PlanPrzejscia::KLASA_DANE, ZASOB_DANE);
        dodaj_t(r->idt_pa, STRONA, PlanPrzejscia::KLASA_TYLKO_ODCZYT, ZASOB_TYLKO_ODCZYT);
        for (uint32_t i = 0; i < 3; ++i)   // stosy IST na stronach 1, 3, 5; strony 0, 2, 4 = straznicy (niemapowane)
            dodaj_t(r->ist_pa + (2 * i + 1) * STRONA, STRONA, PlanPrzejscia::KLASA_STOS, ZASOB_STOS);
        for (uint32_t i = 0; i < r->liczba_modulow; ++i)
            dodaj_t(r->moduly[i].adres, strony_na_bajty(r->moduly[i].strony), PlanPrzejscia::KLASA_TYLKO_ODCZYT, ZASOB_TYLKO_ODCZYT);
#if defined(BRB_TEST_4B) && BRB_TEST_4B == 11
        dodaj_t(uklad.va_poczatek, STRONA, PlanPrzejscia::KLASA_TYLKO_ODCZYT, ZASOB_TYLKO_ODCZYT);   // TYLKO test: kolizja
#endif
        // Kolizja tozsamosci z oknem VA jadra (PA == VA zaslonilby VA obrazu).
        for (uint32_t i = 0; i < nt && s.ok(); ++i) {
            if (przecina(t[i].pa, t[i].dlugosc, uklad.va_poczatek, uklad.va_koniec - uklad.va_poczatek)) {
                r->adres_bledu = t[i].pa;
                log.tekst("[BRB] 4B tablice: zasob tozsamosciowy ");
                log.hex(t[i].pa);
                log.linia(" pod VA okna jadra - kolizja");
                s.porazka(BladF4b::Kolizja, EFI_ABORTED);
            }
        }
    }
    if (s.ok()) {
        uint8_t* pula = pam.wskaznik(pam.kontekst, rr.pula_pa, R2_RAMKI_PULI * STRONA);
        if (!pula) {
            s.porazka(BladF4b::Tablice, EFI_LOAD_ERROR);
        } else {
            brb_memset(pula, 0, R2_RAMKI_PULI * STRONA);   // przebudowa od zera w tej samej puli R2
            const PlanPrzejscia::Parametry par{&uklad, t, nt, r2.cpu->nx, r2.cpu->bity_fizyczne, rr.pula_pa,
                                               reinterpret_cast<uint64_t*>(pula), uint32_t(R2_RAMKI_PULI)};
            PlanPrzejscia::Wynik w{};
            const PlanPrzejscia::Blad bp = PlanPrzejscia::zbuduj(par, &w);
            if (bp != PlanPrzejscia::Blad::OK) {
                r->blad_planu = uint32_t(bp);
                log.tekst("[BRB] 4B tablice: PlanPrzejscia odrzucil: ");
                log.linia(PlanPrzejscia::opis(bp));
                s.porazka(BladF4b::Tablice, EFI_LOAD_ERROR);
            } else {
                r->cr3 = w.cr3;
                r->ramki_tablic = w.uzyte_ramki;
            }
        }
    }

    // ---- 8. Kontrakt ----
    KP::KontraktV1* kontrakt = s.ok() ? reinterpret_cast<KP::KontraktV1*>(pam.wskaznik(pam.kontekst, r->kontrakt_pa, STRONA)) : nullptr;
    if (s.ok()) {
        r->etap = EtapF4b::Kontrakt;
        uint32_t& n = pk->liczba_zasobow;
        n = 0;
        bool przepelnienie = false;
        auto zasob = [&](uint64_t pa, uint64_t dl, uint32_t rodz, uint32_t zycie, uint32_t fl) {
            if (n >= F4B_MAKS_ZASOBOW) { przepelnienie = true; return; }    // fail-closed (nigdy zapis poza tablica)
            pk->zasoby[n++] = ZasobKontraktu{pa, dl, rodz, zycie, fl};
        };
        zasob(rr.pula_pa, R2_RAMKI_PULI * STRONA, KP::RODZAJ_TABLICE_STRON_ROZRUCHU, KP::ZYCIE_DO_PRZELACZENIA_CR3, 0);
        zasob(rr.stos_pa, R2_STRONY_STOSU * STRONA, KP::RODZAJ_ODZYSKIWALNY_ROZRUCHU, KP::ZYCIE_DO_PRZELACZENIA_CR3, 0);
        zasob(rr.kod_pa, R2_STRONY_KODU * STRONA, KP::RODZAJ_ODZYSKIWALNY_ROZRUCHU, KP::ZYCIE_DO_PRZELACZENIA_CR3, 0);
        zasob(r->kontrakt_pa, STRONA, KP::RODZAJ_ODZYSKIWALNY_ROZRUCHU, KP::ZYCIE_DO_PRZELACZENIA_CR3, 0);
        zasob(r->deskryptory_pa, STRONA, KP::RODZAJ_ODZYSKIWALNY_ROZRUCHU, KP::ZYCIE_DO_PRZELACZENIA_CR3, 0);
        zasob(r->idt_pa, STRONA, KP::RODZAJ_ODZYSKIWALNY_ROZRUCHU, KP::ZYCIE_DO_PRZELACZENIA_CR3, 0);
        zasob(r->ist_pa, F4B_STRONY_IST * STRONA, KP::RODZAJ_ODZYSKIWALNY_ROZRUCHU, KP::ZYCIE_DO_PRZELACZENIA_CR3, 0);
        for (uint32_t i = 0; i < r->liczba_modulow; ++i)
            zasob(r->moduly[i].adres, r->moduly[i].rozmiar, KP::RODZAJ_MODUL, KP::ZYCIE_DO_ZWOLNIENIA_PRZEZ_KONSUMENTA,
                  KP::ZAKRES_DOSTEP_TOZSAMOSCIOWY);
        zasob(r->framebuffer.adres, r->framebuffer.rozmiar_widoczny, KP::RODZAJ_FRAMEBUFFER, KP::ZYCIE_TRWALE,
              KP::ZAKRES_BEZ_DIRECT_MAP);
        if (przepelnienie) {
            log.linia("[BRB] 4B kontrakt: za duzo zasobow (F4B_MAKS_ZASOBOW) - odmowa");
            s.porazka(BladF4b::Kontrakt, EFI_LOAD_ERROR);
        }
        const DaneKontraktu dk{&uklad, r->cr3, rr.informacje_pa, r->informacje.rozmiar,
                               rr.informacje_pa + r->informacje.przes_mapy, r->informacje.rozmiar_mapy, pk->zasoby, n};
        KP::KontraktV1 k_lok;
        r->blad_kontraktu = zbuduj_kontrakt(dk, &k_lok, &r->blad_kontraktu_jadra);
        if (!kontrakt || r->blad_kontraktu != BladKontraktu::Brak) {
            log.tekst("[BRB] 4B kontrakt: ");
            log.tekst(opis_bledu_kontraktu(r->blad_kontraktu));
            log.tekst(" (jadro: ");
            log.tekst(KP::opis_bledu(r->blad_kontraktu_jadra));
            log.linia(")");
            s.porazka(BladF4b::Kontrakt, EFI_LOAD_ERROR);
        } else {
            brb_memcpy(kontrakt, &k_lok, sizeof(k_lok));   // zapis przez mapowanie firmware (tablice 4B: R+NX)
#if defined(BRB_TEST_4B) && BRB_TEST_4B == 10
            kontrakt->jadro_baza_fizyczna += STRONA;   // TYLKO test: uszkodzony kontrakt po zapisie
#endif
#if defined(BRB_TEST_4B) && BRB_TEST_4B == 14
            // TYLKO test: zakres TABLICE zawezony do strony korzenia CR3 - PDPT/PD/PT bez wlasnosci w kontrakcie
            // (kontrola korzenia w jadrze przechodzi; odrzuca tlumacz BRB bez odczytu nieopisanych ramek).
            for (uint32_t i = 0; i < kontrakt->liczba_zakresow; ++i)
                if (kontrakt->zakresy[i].rodzaj == KP::RODZAJ_TABLICE_STRON_ROZRUCHU) {
                    kontrakt->zakresy[i].poczatek = r->cr3 & ~(STRONA - 1);
                    kontrakt->zakresy[i].dlugosc = STRONA;
                }
#endif
            r->zakresy_kontraktu = k_lok.liczba_zakresow;
            log.tekst("[BRB] 4B kontrakt: PA=");
            log.hex(r->kontrakt_pa);
            log.tekst(" wersja=1 rozmiar=");
            log.dziesietnie(sizeof(KP::KontraktV1));
            log.tekst(" zrodlo=NATYWNE_64 baza_fiz=");
            log.hex(uklad.pa_poczatek);
            log.tekst(" baza_wirt=");
            log.hex(uklad.va_poczatek);
            log.tekst(" CR3=");
            log.hex(r->cr3);
            log.tekst(" zakresy=");
            log.dziesietnie(k_lok.liczba_zakresow);
            log.linia("");
        }
    }

    // ---- 9. Weryfikacja: tablice, straznicy, kontrakt (kod jadra), MBI (niezaleznie), spojnosc ----
    // Dziennik weryfikatora przelaczalny: w krytycznym oknie EBS (4C) - wyciszony (zadnych operacji poza pamiecia
    // BRB miedzy GetMemoryMap a ExitBootServices).
    LogSzeregowy cichy;
    LogSzeregowy* lw = &log;
    auto weryfikuj_pakiet = [&](const char* etykieta) {
        if (!s.ok()) return;
        r->etap = EtapF4b::Weryfikacja;
        const OczekiwaniaTablic o{r2.plan_p, uklad.va_poczatek, uklad.pa_poczatek, ObrazJadra::rozmiar_obrazu(uklad),
                                  r2.meta->wejscie64, zt, nt, rr.pula_pa, R2_RAMKI_PULI, r->cr3, r->kontrakt_pa,
                                  sizeof(KP::KontraktV1), r2.cpu->bity_fizyczne, r2.cpu->nx};
        const DostepTablic dt{[](void* c, uint64_t pa) -> const uint64_t* {
            auto* p = static_cast<const DostepFizyczny*>(c);
            return reinterpret_cast<const uint64_t*>(p->wskaznik(p->kontekst, pa, STRONA));
        }, const_cast<DostepFizyczny*>(&pam)};
        r->blad_tablic = weryfikuj_tablice_przejscia(o, dt, &r->tablice);
        if (r->blad_tablic != BladTablic::Brak) {
            r->adres_bledu = r->tablice.adres_bledu;
            lw->tekst("[BRB] 4B tablice: weryfikator: ");
            lw->linia(opis_bledu_tablic(r->blad_tablic));
            s.porazka(BladF4b::WeryfikacjaTablic, EFI_ABORTED);
            return;
        }
        for (uint32_t i = 0; i < 3; ++i) {
            if (straznik_zmapowany(pam, r->cr3, rr.pula_pa, R2_RAMKI_PULI * STRONA, r->ist_pa + 2 * i * STRONA)) {
                r->adres_bledu = r->ist_pa + 2 * i * STRONA;
                s.porazka(BladF4b::Straznik, EFI_ABORTED);
                return;
            }
        }
        const DostepKontraktu dkon{czytaj_kontrakt, const_cast<DostepFizyczny*>(&pam)};
        KP::KontraktV1 kopia;
        const WynikKontraktu wk = weryfikuj_kontrakt_jadrem(r->kontrakt_pa, r->cr3, oczekiwany_z_ukladu(uklad), dkon, &kopia);
        r->blad_kontraktu = wk.blad;
        r->blad_kontraktu_jadra = wk.blad_jadra;
        if (wk.blad != BladKontraktu::Brak) {
            r->adres_bledu = wk.adres;
            lw->tekst("[BRB] 4B kontrakt: kod jadra odrzucil: ");
            lw->tekst(opis_bledu_kontraktu(wk.blad));
            lw->tekst(" / ");
            lw->linia(KP::opis_bledu(wk.blad_jadra));
            s.porazka(BladF4b::WeryfikacjaKontraktu, EFI_ABORTED);
            return;
        }
        // Zasoby przejmowane przez jadro (do kontroli typu 1 w MBI i finalizacji).
        uint32_t& np = pk->liczba_przejmowanych;
        np = 0;
        pk->przejmowane[np++] = ZakresWlasny{uklad.pa_poczatek, ObrazJadra::rozmiar_obrazu(uklad)};
        pk->przejmowane[np++] = ZakresWlasny{rr.informacje_pa, R2_STRONY_INFORMACJI * STRONA};
        static_assert(F4B_MAKS_ZASOBOW + 2 >= 2 + F4B_MAKS_ZASOBOW, "przejmowane: obraz + informacje + zasoby");
        for (uint32_t i = 0; i < pk->liczba_zasobow; ++i)   // liczba_zasobow <= F4B_MAKS_ZASOBOW: miesci sie zawsze
            if (pk->zasoby[i].rodzaj != KP::RODZAJ_FRAMEBUFFER)
                pk->przejmowane[np++] = ZakresWlasny{pk->zasoby[i].pa, pk->zasoby[i].dlugosc};
        const uint8_t* rsdp = pam.wskaznik(pam.kontekst, r->acpi.adres, r->acpi.dlugosc);   // ponowny odczyt oryginalu
        const EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE* gm = s.gop ? s.gop->Mode : nullptr;
        uint64_t fb_rozmiar = gm ? gm->FrameBufferSize : 0;
#if defined(BRB_TEST_4B) && BRB_TEST_4B == 5
        fb_rozmiar = r->framebuffer.rozmiar_firmware;
#endif
        const OczekiwaniaInformacji oi{bufor_fw, pk->rozmiar_mapy, pk->krok,
                                       s.k->linia_polecen ? s.k->linia_polecen : LINIA_POLECEN_DOMYSLNA, NAZWA_PROGRAMU_ROZRUCHOWEGO,
                                       uklad.pa_poczatek, pk->oczekiwane, r->liczba_modulow,
                                       gm ? gm->FrameBufferBase : 0, fb_rozmiar, gm && gm->Info ? gm->Info->PixelsPerScanLine : 0,
                                       gm && gm->Info ? gm->Info->HorizontalResolution : 0,
                                       gm && gm->Info ? gm->Info->VerticalResolution : 0, rsdp, r->acpi.dlugosc, r->acpi.rewizja,
                                       r->tablica_systemowa, pk->przejmowane, np};
        r->blad_weryfikacji_informacji = weryfikuj_informacje(mbi, pojemnosc_mbi, oi, &r->weryfikacja);
        if (r->blad_weryfikacji_informacji != BladWeryfikacjiInformacji::Brak) {
            r->adres_bledu = r->weryfikacja.adres_bledu;
            lw->tekst("[BRB] 4B MBI: niezalezny weryfikator: ");
            lw->linia(opis_bledu_weryfikacji_informacji(r->blad_weryfikacji_informacji));
            s.porazka(BladF4b::WeryfikacjaInformacji, EFI_ABORTED);
            return;
        }
        // Spojnosc kontrakt <-> MBI <-> rejestr.
        uint32_t moduly_k = 0, fb_k = 0;
        for (uint32_t i = 0; i < kopia.liczba_zakresow; ++i) {
            const KP::Zakres& z = kopia.zakresy[i];
            if (z.rodzaj == KP::RODZAJ_MODUL) {
                bool ok = false;
                for (uint32_t j = 0; j < r->liczba_modulow; ++j)
                    ok |= z.poczatek == r->moduly[j].adres && z.dlugosc == r->moduly[j].rozmiar &&
                          rejestr_posiada(rr.rejestr, z.poczatek, z.dlugosc, RodzajZasobu::ModulRozruchu);
                if (!ok) { s.porazka(BladF4b::SpojnoscPakietu, EFI_ABORTED); return; }
                ++moduly_k;
            } else if (z.rodzaj == KP::RODZAJ_FRAMEBUFFER) {
                if (z.poczatek != r->framebuffer.adres || z.dlugosc != r->framebuffer.rozmiar_widoczny) {
                    s.porazka(BladF4b::SpojnoscPakietu, EFI_ABORTED);
                    return;
                }
                ++fb_k;
            } else if (z.rodzaj != KP::RODZAJ_OBRAZ_JADRA) {
                // Kazdy inny zakres = strony posiadane przez BRB w rejestrze (dowolnego rodzaju wlasnego).
                bool posiadany = false;
                for (uint32_t j = 0; j < rr.rejestr.liczba; ++j) {
                    const WpisZasobu& w = rr.rejestr.wpisy[j];
                    if (w.wlasny && !w.chroniony && z.poczatek >= w.adres && z.poczatek + z.dlugosc <= w.adres + strony_na_bajty(w.strony))
                        posiadany = true;
                }
                if (!posiadany) { r->adres_bledu = z.poczatek; s.porazka(BladF4b::SpojnoscPakietu, EFI_ABORTED); return; }
            }
        }
        if (moduly_k != r->liczba_modulow || fb_k != 1 || kopia.informacje_adres != rr.informacje_pa ||
            kopia.informacje_rozmiar != r->informacje.rozmiar) {
            s.porazka(BladF4b::SpojnoscPakietu, EFI_ABORTED);
            return;
        }
        lw->tekst("[BRB] 4B weryfikacja (");
        lw->tekst(etykieta);
        lw->tekst("): tablice OK (liscie=");
        lw->dziesietnie(r->tablice.liscie);
        lw->tekst(" zasoby=");
        lw->dziesietnie(r->tablice.strony_zasobow);
        lw->tekst(" W+X=0 U=0, straznicy IST niemapowani), kontrakt przyjety kodem jadra (przyjmij_kontrakt_natywny,");
        lw->tekst(" klasyfikacja RAM, tozsamosc po VMM), MBI niezaleznie: tagi=");
        lw->dziesietnie(r->weryfikacja.tagi);
        lw->tekst(" deskryptory_fw=");
        lw->dziesietnie(r->weryfikacja.deskryptory_sprawdzone);
        lw->tekst(" bajty=");
        lw->dziesietnie(r->weryfikacja.bajty_porownane_z_firmware);
        lw->linia(", spojnosc kontrakt/MBI/rejestr OK");
    };
    weryfikuj_pakiet("migawka 1");

    // ---- 10. Finalizacja mapy bez alokacji (proba w trybie 4B = MIGAWKA), ponowna weryfikacja ----
    Finalizacja f{};
    if (s.ok()) {
        r->etap = EtapF4b::Finalizacja;
        f.bufor_firmware = bufor_fw;
        f.pojemnosc_firmware = r->bufor_mapy_bajty;
        f.mapa = pk->mapa;
        f.mbi = mbi;
        f.pojemnosc_mbi = pojemnosc_mbi;
        f.uklad = r->informacje;
        f.kontrakt = kontrakt;
        f.przejmowane = pk->przejmowane;
        f.liczba_przejmowanych = pk->liczba_przejmowanych;
        f.krok_planowany = pk->krok;
        UINTN rozmiar = 0, klucz = 0, krok = 0;
        UINT32 wersja = 0;
        WidokMapy w{};
        const WynikMapy wm = pobierz_mape_do_bufora(s.bs, bufor_fw, UINTN(r->bufor_mapy_bajty), &rozmiar, &klucz, &krok, &wersja, &w);
        if (wm.blad != BladPobraniaMapy::Brak) {
            s.porazka(BladF4b::Finalizacja, wm.status);
        } else {
            r->blad_finalizacji = finalizuj_mape(&f, rozmiar, krok, wersja, klucz, /*po_udanym_ebs=*/false);
            r->proby_finalizacji = f.proby;
            r->stan_mapy = f.stan;
            r->gotowy_do_przekazania = pakiet_gotowy_do_przekazania(f, klucz);
            if (r->blad_finalizacji != BladFinalizacji::Brak) {
                log.tekst("[BRB] 4B finalizacja: ");
                log.linia(opis_bledu_finalizacji(r->blad_finalizacji));
                s.porazka(BladF4b::Finalizacja, EFI_ABORTED);
            } else {
                pk->mapa = f.mapa;
                pk->rozmiar_mapy = rozmiar;
                pk->klucz = klucz;
                pk->krok = krok;
                r->informacje = f.uklad;
                r->zakresy_ram_mb2 = f.uklad.zakresy_ram;
                log.tekst("[BRB] 4B finalizacja: przebudowa bez alokacji OK, stan=");
                log.tekst(nazwa_stanu_mapy(f.stan));
                log.tekst(" MBI=");
                log.dziesietnie(f.uklad.rozmiar);
                log.tekst(" B gotowy_do_przekazania=");
                log.linia(r->gotowy_do_przekazania ? "TAK (BLAD LOGIKI)" : "nie (brak EBS w 4B)");
                if (r->gotowy_do_przekazania) s.porazka(BladF4b::Finalizacja, EFI_ABORTED);
                weryfikuj_pakiet("po finalizacji");
            }
        }
    }
#if defined(BRB_TEST_4B) && BRB_TEST_4B == 13
    if (s.ok()) {
        log.linia("[BRB] 4B TEST: wstrzykniety blad po pelnej weryfikacji - wycofanie wszystkiego");
        s.porazka(BladF4b::TestowyBladPozny, EFI_ABORTED);
    }
#endif

    // ==== 4C: PRZEKAZANIE STEROWANIA (tylko gdy KontekstF4b.przejscie != nullptr) ====
    // Etap A (przed oknem, uslugi firmware dostepne): stan CPU, blok przejscia, GDT/TSS/IDT, wejscie jadra,
    // dostepnosc zasobow pod OBYDWOMA CR3. Kazdy blad tutaj = powrot przez zwykle wycofanie 4B/R2.
    RaportF4c& c4 = r->f4c;
    const OperacjePrzejscia* op = k->przejscie;
    OczekiwaniaSrodowiska os{};
    if (s.ok() && op) {
        c4.wlaczone = true;
        r->etap = EtapF4b::Gotowe;
        log.linia("[BRB] etap 4C: przekazanie sterowania - ExitBootServices, przejscie procesora, wejscie jadra");
        // A1. Stan procesora.
        c4.stan_przed = op->stan(op->kontekst);
#if defined(BRB_TEST_4C) && BRB_TEST_4C == 11
        c4.stan_przed.cr4 |= 1ULL << 12;   // TYLKO test: udawane aktywne LA57 - odmowa przed EBS
#endif
        c4.blad_procesora = ocen_stan_przed_przejsciem(c4.stan_przed, r2.cpu->nx, &c4.plan);
        log.tekst("[BRB] 4C CPU: CR0=");
        log.hex(c4.stan_przed.cr0);
        log.tekst(" CR3(firmware)=");
        log.hex(c4.stan_przed.cr3);
        log.tekst(" CR4=");
        log.hex(c4.stan_przed.cr4);
        log.tekst(" EFER=");
        log.hex(c4.stan_przed.efer);
        log.tekst(" CS=");
        log.hex(c4.stan_przed.cs);
        log.tekst(" plan: NXE=");
        log.dziesietnie(c4.plan.ustaw_nxe);
        log.tekst(" PCIDE->0=");
        log.dziesietnie(c4.plan.wyczysc_pcide);
        log.tekst(" PGE-flush=");
        log.dziesietnie(c4.plan.przelacz_pge);
        log.tekst(" WP=");
        log.dziesietnie(c4.plan.ustaw_wp);
        log.tekst(" ocena=");
        log.linia(opis_bledu_procesora(c4.blad_procesora));
        if (c4.blad_procesora != BladProcesora::Brak) s.porazka(BladF4b::Procesor, EFI_UNSUPPORTED);
    }
    if (s.ok() && op) {
        // A2. Blok przejscia -> strona kod-przejscia; GDT/TSS i IDT -> strony 4B; niezalezny dekoder.
        uint8_t* kod = pam.wskaznik(pam.kontekst, rr.kod_pa, R2_STRONY_KODU * STRONA);
        uint8_t* desk = pam.wskaznik(pam.kontekst, r->deskryptory_pa, STRONA);
        uint8_t* idt = pam.wskaznik(pam.kontekst, r->idt_pa, STRONA);
        os.deskryptory_pa = r->deskryptory_pa;
        os.idt_pa = r->idt_pa;
        for (uint32_t i = 0; i < 3; ++i) os.ist_szczyty[i] = r->ist_pa + (2 * i + 2) * STRONA;   // szczyty stron 1, 3, 5
        uint64_t wejscie_bloku = 0;
        if (!kod || !desk || !idt || !op->kopiuj_blok(op->kontekst, kod, rr.kod_pa, R2_STRONY_KODU * STRONA, &os, &wejscie_bloku) ||
            !buduj_deskryptory(desk, os) || !buduj_idt(idt, os)) {
            c4.blad_srodowiska = BladSrodowiska::BrakDanych;
            s.porazka(BladF4b::Srodowisko, EFI_ABORTED);
        } else {
            c4.blok_pa = wejscie_bloku;
            c4.blad_srodowiska = weryfikuj_srodowisko(desk, idt, os, &c4.wektor_bledu);
            log.tekst("[BRB] 4C srodowisko: blok przejscia ");
            log.hex(rr.kod_pa);
            log.tekst(" wejscie_bloku=");
            log.hex(wejscie_bloku);
            log.tekst(" GDT/TSS ");
            log.hex(r->deskryptory_pa);
            log.tekst(" IDT ");
            log.hex(r->idt_pa);
            log.tekst(" IST1/2/3 szczyty ");
            log.hex(os.ist_szczyty[0]);
            log.znak('/');
            log.hex(os.ist_szczyty[1]);
            log.znak('/');
            log.hex(os.ist_szczyty[2]);
            log.tekst(" dekoder: ");
            log.linia(opis_bledu_srodowiska(c4.blad_srodowiska));
            if (c4.blad_srodowiska != BladSrodowiska::Brak) s.porazka(BladF4b::Srodowisko, EFI_ABORTED);
#if defined(BRB_TEST_4C) && BRB_TEST_4C == 9
            if (s.ok()) idt[16 * 13 + 5] &= 0x7F;   // TYLKO test #DF: bramka #GP nieobecna (po weryfikacji) -> #NP -> #DF
#endif
        }
    }
    // A3. Dostepnosc: pod CR3 firmware (tozsamosc) i pod CR3 tablic przejscia (ramki tylko z puli R2).
    struct CzytnikPuli { const DostepFizyczny* pam; uint64_t pula, bajty; };
    CzytnikPuli cp{&pam, rr.pula_pa, R2_RAMKI_PULI * STRONA};
    const DostepTablic dt_pula{[](void* c, uint64_t pa) -> const uint64_t* {
        auto* q = static_cast<CzytnikPuli*>(c);
        if (pa < q->pula || pa - q->pula >= q->bajty || (pa & (STRONA - 1))) return nullptr;   // ramka spoza puli: bez odczytu
        return reinterpret_cast<const uint64_t*>(q->pam->wskaznik(q->pam->kontekst, pa, STRONA));
    }, &cp};
    const DostepTablic dt_fw{[](void* c, uint64_t pa) -> const uint64_t* {
        auto* p = static_cast<const DostepFizyczny*>(c);
        return reinterpret_cast<const uint64_t*>(p->wskaznik(p->kontekst, pa & ~(STRONA - 1), STRONA));
    }, const_cast<DostepFizyczny*>(&pam)};
    struct Wymog { uint64_t pa, dl; bool zapis, wykonanie, zakaz_zapisu, zakaz_wykonania; };
    const Wymog wymogi[] = {
        {rr.kod_pa, R2_STRONY_KODU * STRONA, false, true, true, false},
        {r->deskryptory_pa, STRONA, true, false, false, true},
        {r->idt_pa, STRONA, false, false, true, true},
        {r->ist_pa + STRONA, STRONA, true, false, false, true},
        {r->ist_pa + 3 * STRONA, STRONA, true, false, false, true},
        {r->ist_pa + 5 * STRONA, STRONA, true, false, false, true},
        {rr.stos_pa, R2_STRONY_STOSU * STRONA, true, false, false, true},
        {r->kontrakt_pa, STRONA, false, false, true, true},
    };
    // Zwraca 0 albo pierwszy adres niespelniajacy wymogu. przejscia = tablice BRB (scisle W^X), inaczej firmware.
    auto sprawdz_dostepnosc = [&](bool przejscia) -> uint64_t {
        const bool nxe_fw = (c4.stan_przed.efer >> 11) & 1;
        for (const Wymog& w : wymogi) {
            for (uint64_t off = 0; off < w.dl; off += STRONA) {   // <= 4 strony na zasob
                const uint64_t a = w.pa + off;
                const WynikTlumaczenia wt = przejscia
                    ? tlumacz_va(dt_pula, r->cr3, a, r2.cpu->nx, r2.cpu->bity_fizyczne)
                    : tlumacz_va(dt_fw, c4.stan_przed.cr3, a, nxe_fw, r2.cpu->bity_fizyczne);
                if (!wt.obecna || wt.pa != a || (wt.uzytkownik && przejscia)) return a;
                if ((w.zapis && !wt.zapis) || (w.wykonanie && !wt.wykonanie)) return a;
                if (przejscia && ((w.zakaz_zapisu && wt.zapis) || (w.zakaz_wykonania && wt.wykonanie))) return a;
            }
        }
        return 0;
    };
    if (s.ok() && op) {
        c4.niedostepny_adres = sprawdz_dostepnosc(true);
        uint64_t fw = 0;
        if (!c4.niedostepny_adres) fw = c4.niedostepny_adres = sprawdz_dostepnosc(false);
        log.tekst("[BRB] 4C dostepnosc: kod/GDT/IDT/IST/stos/kontrakt pod CR3 przejscia (W^X) i pod CR3 firmware: ");
        if (c4.niedostepny_adres) {
            log.tekst(fw ? "BLAD pod CR3 firmware adres=" : "BLAD pod CR3 przejscia adres=");
            log.hex(c4.niedostepny_adres);
            log.linia("");
            s.porazka(BladF4b::DostepnoscPrzejscia, EFI_ABORTED);
        } else {
            log.linia("OK");
        }
    }
    if (s.ok() && op) {
        // A4. Wejscie jadra z metadanych BRBJADRO (bez stalego adresu): VA -> podklad, wykonywalne, bez zapisu.
        c4.wejscie_va = r2.meta->wejscie64;
        const WynikTlumaczenia we = tlumacz_va(dt_pula, r->cr3, c4.wejscie_va, r2.cpu->nx, r2.cpu->bity_fizyczne);
        const uint64_t ocz = uklad.pa_poczatek + (c4.wejscie_va - uklad.va_poczatek);
        c4.wejscie_pa = we.pa;
        log.tekst("[BRB] 4C wejscie_jadra64: VA=");
        log.hex(c4.wejscie_va);
        log.tekst(" -> PA=");
        log.hex(we.pa);
        log.tekst(" (oczekiwane ");
        log.hex(ocz);
        log.tekst(") X=");
        log.dziesietnie(we.wykonanie);
        log.tekst(" W=");
        log.dziesietnie(we.zapis);
        log.tekst(" U=");
        log.dziesietnie(we.uzytkownik);
        log.linia("");
        if (c4.wejscie_va < uklad.va_poczatek || c4.wejscie_va >= uklad.va_koniec || !we.obecna || we.pa != ocz ||
            !we.wykonanie || we.zapis || we.uzytkownik)
            s.porazka(BladF4b::WejscieJadra, EFI_ABORTED);
    }

    // Etap B: krytyczne okno. Miedzy GetMemoryMap a ExitBootServices wylacznie przebudowa i weryfikacja w pamieci
    // BRB (bez logowania, alokacji, plikow, protokolow, zmian trybu, zwalniania).
    if (s.ok() && op) {
        auto przebuduj_l = [&](uint64_t rozmiar, uint64_t krok, uint32_t wersja, uint64_t klucz, uint32_t* sz) -> bool {
            const BladFinalizacji b = finalizuj_mape(&f, rozmiar, krok, wersja, klucz, /*po_udanym_ebs=*/false);
            *sz = uint32_t(b);
            r->blad_finalizacji = b;
            r->proby_finalizacji = f.proby;
            if (b != BladFinalizacji::Brak) return false;
            pk->mapa = f.mapa;
            pk->rozmiar_mapy = rozmiar;
            pk->klucz = klucz;
            pk->krok = krok;
            r->informacje = f.uklad;
            r->zakresy_ram_mb2 = f.uklad.zakresy_ram;
            return true;
        };
        auto weryfikuj_l = [&](uint32_t* sz) -> bool {
            lw = &cichy;
            weryfikuj_pakiet("okno EBS");
            lw = &log;
            *sz = uint32_t(s.blad);
            return s.ok();
        };
        struct Okno {
            EFI_BOOT_SERVICES* bs;
            EFI_HANDLE obraz;
            uint8_t* bufor;
            uint64_t pojemnosc;
            decltype(przebuduj_l)* pb;
            decltype(weryfikuj_l)* wf;
            uint32_t pobrania;
        };
        Okno okno{s.bs, k->obraz, bufor_fw, r->bufor_mapy_bajty, &przebuduj_l, &weryfikuj_l, 0};
        // Limit finalizacji (FINALIZACJA_MAKS_PROB = EBS_MAKS_PROB) liczony od poczatku sekwencji przekazania -
        // proba migawki 4B (krok 10) nie moze zuzywac prob okna EBS (wykryte wariantem 4C nr 12).
        f.proby = 0;
        const UslugiWyjscia u{
            [](void* kx, uint64_t* rozmiar, uint64_t* klucz, uint64_t* krok, uint32_t* wersja) -> uint64_t {
                auto* o = static_cast<Okno*>(kx);
                UINTN rz = UINTN(o->pojemnosc), kl = 0, kr = 0;
                UINT32 w = 0;
                const EFI_STATUS st = o->bs->GetMemoryMap(&rz, reinterpret_cast<EFI_MEMORY_DESCRIPTOR*>(o->bufor), &kl, &kr, &w);
                ++o->pobrania;
#if defined(BRB_TEST_4C) && BRB_TEST_4C == 2
                if (st == EFI_SUCCESS && o->pobrania == 1) {
                    // TYLKO test: prawdziwe uniewaznienie klucza PRZED pierwszym EBS (zmiana mapy przez firmware).
                    EFI_PHYSICAL_ADDRESS a = 0;
                    if (!EFI_ERROR(o->bs->AllocatePages(AllocateAnyPages, EfiLoaderData, 1, &a))) o->bs->FreePages(a, 1);
                }
#endif
                *rozmiar = rz; *klucz = kl; *krok = kr; *wersja = w;
                return st;
            },
            [](void* kx, uint64_t klucz) -> uint64_t {
                auto* o = static_cast<Okno*>(kx);
#if defined(BRB_TEST_4C) && BRB_TEST_4C == 12
                klucz ^= 0x5A5AULL;   // TYLKO test: zawsze nieaktualny klucz - wyczerpanie limitu prob
#endif
                return o->bs->ExitBootServices(o->obraz, UINTN(klucz));
            },
            [](void* kx, uint64_t rz, uint64_t kr, uint32_t w, uint64_t kl, uint32_t* sz) -> bool {
                return (*static_cast<Okno*>(kx)->pb)(rz, kr, w, kl, sz);
            },
            [](void* kx, uint32_t* sz) -> bool { return (*static_cast<Okno*>(kx)->wf)(sz); },
            &okno};
        c4.ebs = zakoncz_uslugi_rozruchowe(u);
        // ---- Od tej chwili, jesli proby_ebs > 0: ZADNYCH uslug firmware (logowanie tylko przez port COM1) ----
        log.tekst("[BRB] 4C ExitBootServices: stan=");
        log.tekst(nazwa_stanu_wyjscia(c4.ebs.stan));
        log.tekst(" proby_ebs=");
        log.dziesietnie(c4.ebs.proby_ebs);
        log.tekst(" pobrania_mapy=");
        log.dziesietnie(c4.ebs.pobrania_mapy);
        log.tekst(" odrzucenia_klucza=");
        log.dziesietnie(c4.ebs.odrzucenia_klucza);
        log.tekst(" klucz=");
        log.hex(c4.ebs.klucz);
        log.tekst(" mapa=");
        log.dziesietnie(c4.ebs.rozmiar);
        log.tekst(" B krok=");
        log.dziesietnie(c4.ebs.krok);
        log.tekst(" blad=");
        log.tekst(opis_bledu_wyjscia(c4.ebs.blad));
        log.tekst(" status=");
        log.hex(c4.ebs.status);
        log.linia("");
        if (c4.ebs.stan == StanWyjscia::PrzedEbs) {
            if (s.ok()) s.porazka(BladF4b::ExitBootServices, EFI_ERROR(c4.ebs.status) ? c4.ebs.status : EFI_ABORTED);
        } else {
            // Po pierwszej probie EBS: brak powrotu do firmware niezaleznie od wyniku.
            bool ok = c4.ebs.stan == StanWyjscia::UslugiZakonczone;
            if (ok) {
                c4.mapa_ostateczna = oznacz_mape_po_ebs(&f, c4.ebs.klucz);
                r->stan_mapy = f.stan;
                r->gotowy_do_przekazania = pakiet_gotowy_do_przekazania(f, c4.ebs.klucz);
                // Ponowna weryfikacja pakietu, srodowiska i dostepnosci - wylacznie pamiec (bez uslug rozruchowych).
                weryfikuj_pakiet("po EBS - mapa ostateczna");
                c4.weryfikacja_po_ebs = s.ok();
                const uint8_t* desk = pam.wskaznik(pam.kontekst, r->deskryptory_pa, STRONA);
                const uint8_t* idt = pam.wskaznik(pam.kontekst, r->idt_pa, STRONA);
                uint32_t wb = 0;
                BladSrodowiska bs2 = weryfikuj_srodowisko(desk, idt, os, &wb);
#if defined(BRB_TEST_4C) && BRB_TEST_4C == 9
                if (bs2 == BladSrodowiska::BramkaNieobecna && wb == 13) bs2 = BladSrodowiska::Brak;   // celowo wylaczona
#endif
                const uint64_t nd = sprawdz_dostepnosc(true) | sprawdz_dostepnosc(false);
                log.tekst("[BRB] 4C po EBS: mapa=");
                log.tekst(nazwa_stanu_mapy(f.stan));
                log.tekst(" gotowy_do_przekazania=");
                log.tekst(r->gotowy_do_przekazania ? "TAK" : "NIE");
                log.tekst(" MBI=");
                log.dziesietnie(r->informacje.rozmiar);
                log.tekst(" B tag6=");
                log.dziesietnie(r->informacje.rozmiar_mapy);
                log.tekst(" B wpisy_RAM=");
                log.dziesietnie(r->informacje.zakresy_ram);
                log.tekst(" weryfikacja=");
                log.tekst(c4.weryfikacja_po_ebs ? "OK" : "BLAD");
                log.tekst(" srodowisko=");
                log.tekst(opis_bledu_srodowiska(bs2));
                log.tekst(" dostepnosc=");
                log.linia(nd ? "BLAD" : "OK");
                ok = c4.mapa_ostateczna && r->gotowy_do_przekazania && c4.weryfikacja_po_ebs &&
                     bs2 == BladSrodowiska::Brak && nd == 0;
            }
#if defined(BRB_TEST_4C) && (BRB_TEST_4C == 1 || BRB_TEST_4C == 2)
            if (ok) {
                log.linia("[BRB-4C] TEST: ExitBootServices udane, pakiet zweryfikowany po EBS - zatrzymanie (bez jadra)");
                c4.zatrzymano_terminalnie = true;
                op->zatrzymaj(op->kontekst);
                return EFI_ABORTED;   // nieosiagalne w UEFI
            }
#endif
            if (!ok) {
                log.linia("[BRB] 4C: BLAD TERMINALNY po probie ExitBootServices - zatrzymanie procesora (bez powrotu do firmware)");
                c4.zatrzymano_terminalnie = true;
                op->zatrzymaj(op->kontekst);
                return EFI_ABORTED;   // nieosiagalne w UEFI
            }
#if defined(BRB_TEST_4C) && BRB_TEST_4C == 13
            {   // TYLKO test: po EBS (bez firmware) stan wymagajacy pelnego planu rejestrow - CR4.PGE = 1, CR4.PCIDE = 1
                // (gdy CPUID.01H:ECX.PCID[17]; CR3[11:0] = 0, wiec dozwolone - SDM 4.10.1), CR0.WP = 0. Przejscie musi
                // wykonac PCIDE->0, PGE 1->0->1 i WP->1, inaczej jadro odrzuci stan (StanWejscia64::waliduj_stan).
                uint64_t cr0 = 0, cr4 = 0;
                uint32_t ea = 1, eb = 0, ec = 0, ed = 0;
                asm volatile("cpuid" : "+a"(ea), "=b"(eb), "=c"(ec), "=d"(ed) : "c"(0U));
                asm volatile("mov %%cr4, %0" : "=r"(cr4));
                cr4 |= 1ULL << 7;
                if ((ec >> 17) & 1) cr4 |= 1ULL << 17;
                asm volatile("mov %0, %%cr4" : : "r"(cr4) : "memory");
                asm volatile("mov %%cr0, %0" : "=r"(cr0));
                cr0 &= ~(1ULL << 16);
                asm volatile("mov %0, %%cr0" : : "r"(cr0) : "memory");
                c4.stan_przed = op->stan(op->kontekst);
                c4.blad_procesora = ocen_stan_przed_przejsciem(c4.stan_przed, r2.cpu->nx, &c4.plan);
                log.tekst("[BRB-4C] TEST 13: CR0=");
                log.hex(c4.stan_przed.cr0);
                log.tekst(" CR4=");
                log.hex(c4.stan_przed.cr4);
                log.tekst(" plan: NXE=");
                log.dziesietnie(c4.plan.ustaw_nxe);
                log.tekst(" PCIDE->0=");
                log.dziesietnie(c4.plan.wyczysc_pcide);
                log.tekst(" PGE-flush=");
                log.dziesietnie(c4.plan.przelacz_pge);
                log.tekst(" WP=");
                log.dziesietnie(c4.plan.ustaw_wp);
                log.linia("");
                if (c4.blad_procesora != BladProcesora::Brak) {
                    c4.zatrzymano_terminalnie = true;
                    op->zatrzymaj(op->kontekst);
                    return EFI_ABORTED;
                }
            }
#endif
            // Etap C: przejscie. GOP pozostaje w trybie wybranym dla jadra (bez przywracania).
            ParametryPrzejscia& p = c4.parametry;
            brb_memset(&p, 0, sizeof(p));
            p.gdtr[0] = uint8_t(GDT_LIMIT);
            p.gdtr[1] = uint8_t(GDT_LIMIT >> 8);
            p.idtr[0] = uint8_t(IDT_LIMIT);
            p.idtr[1] = uint8_t(IDT_LIMIT >> 8);
            for (int i = 0; i < 8; ++i) {
                p.gdtr[2 + i] = uint8_t(r->deskryptory_pa >> (8 * i));
                p.idtr[2 + i] = uint8_t(r->idt_pa >> (8 * i));
            }
            p.cr3 = r->cr3;
            p.rsp = rr.stos_pa + R2_STRONY_STOSU * STRONA;
            p.wejscie = c4.wejscie_va;
            p.kontrakt = r->kontrakt_pa;
            p.magic = MetadaneJadra::MAGIC_WEJSCIA_NATYWNEGO;
            p.flagi = (c4.plan.ustaw_nxe ? PRZEJSCIE_NXE : 0) | (c4.plan.wyczysc_pcide ? PRZEJSCIE_PCIDE : 0) |
                      (c4.plan.przelacz_pge ? PRZEJSCIE_PGE : 0) | (c4.plan.ustaw_wp ? PRZEJSCIE_WP : 0);
#if defined(BRB_TEST_4C)
            // TYLKO warianty diagnostyczne: akcja po przelaczeniu CR3 (zamiast skoku do jadra).
            if (BRB_TEST_4C == 3) p.test = 1;
            if (BRB_TEST_4C == 4) p.test = 2;
            if (BRB_TEST_4C == 5) { p.test = 3; p.test_adres = r->ist_pa; }               // straznik IST (niemapowany)
            if (BRB_TEST_4C == 6) p.test = 4;
            if (BRB_TEST_4C == 7) { p.test = 5; p.test_adres = r->idt_pa; }               // IDT: tylko do odczytu
            if (BRB_TEST_4C == 8) { p.test = 6; p.test_adres = rr.stos_pa; }              // stos: RW + NX
            if (BRB_TEST_4C == 9) p.test = 7;
            if (BRB_TEST_4C == 10) p.test = 8;
#endif
            log.tekst("[BRB] 4C skok: wejscie_jadra64 VA=");
            log.hex(p.wejscie);
            log.tekst(" RDI(magic)=");
            log.hex(p.magic);
            log.tekst(" RSI(kontrakt)=");
            log.hex(p.kontrakt);
            log.tekst(" RSP=");
            log.hex(p.rsp);
            log.tekst(" CR3=");
            log.hex(p.cr3);
            log.tekst(" flagi=");
            log.hex(p.flagi);
            log.tekst(" test=");
            log.dziesietnie(p.test);
            log.linia("");
            c4.przekazano = true;
            op->wykonaj(op->kontekst, c4.blok_pa, &p);
            op->zatrzymaj(op->kontekst);   // nieosiagalne
            return EFI_ABORTED;
        }
    }

    // ---- 11. Przywrocenie trybu GOP (4B diagnostycznie: zawsze; 4C: tylko przy wycofaniu przed EBS) ----
    przywroc_tryb(s);
    if (s.ok()) {
        r->etap = EtapF4b::Gotowe;
        log.linia("[BRB] 4B: pakiet przekazania przygotowany i zweryfikowany (mapa = MIGAWKA; jadro NIE uruchomione)");
    }
    r->blad = s.blad;
    r->status = s.status;
    return s.ok() ? EFI_SUCCESS : (EFI_ERROR(s.status) ? s.status : EFI_ABORTED);
}

// Czy VA jest zmapowany w tablicach (spacer 4-poziomowy przez pule R2) - kontrola stron straznika. Ramka tablicy
// spoza puli [pula_pa, +pula_bajty) NIE jest czytana: wynik "zmapowany" (fail-closed - straznik niepotwierdzony).
bool straznik_zmapowany(const DostepFizyczny& d, uint64_t cr3, uint64_t pula_pa, uint64_t pula_bajty, uint64_t va) {
    uint64_t t = cr3 & 0x000FFFFFFFFFF000ULL;
    for (int poziom = 4; poziom >= 1; --poziom) {
        if (t < pula_pa || t - pula_pa >= pula_bajty) return true;
        const uint8_t* tab = d.wskaznik(d.kontekst, t, STRONA);
        if (!tab) return false;
        uint64_t e = 0;
        brb_memcpy(&e, tab + 8 * ((va >> (12 + 9 * (poziom - 1))) & 511), 8);
        if (!(e & 1)) return false;
        if (poziom > 1 && (e & (1ULL << 7))) return true;
        t = e & 0x000FFFFFFFFFF000ULL;
    }
    return true;
}

const char* opis_bledu_f4b(BladF4b b) {
    switch (b) {
        case BladF4b::Brak: return "brak bledu";
        case BladF4b::BrakDanych: return "brak danych";
        case BladF4b::Przydzial: return "przydzial zasobu 4B nieudany";
        case BladF4b::Rejestr: return "zasob koliduje z zywym zasobem";
        case BladF4b::Modul: return "modul rozruchu";
        case BladF4b::Grafika: return "GOP / bufor ramki";
        case BladF4b::Mapa: return "pobranie migawki mapy";
        case BladF4b::Normalizacja: return "normalizacja mapy";
        case BladF4b::Wlasnosc: return "zasob poza pamiecia ladowarki albo na NVS";
        case BladF4b::Acpi: return "RSDP ACPI";
        case BladF4b::Informacje: return "serializacja MBI";
        case BladF4b::Pojemnosc: return "pojemnosc MBI/mapy";
        case BladF4b::Kolizja: return "zasob tozsamosciowy pod VA okna jadra";
        case BladF4b::Tablice: return "budowa tablic przejscia";
        case BladF4b::WeryfikacjaTablic: return "weryfikacja tablic przejscia";
        case BladF4b::Straznik: return "strona straznika IST zmapowana";
        case BladF4b::Kontrakt: return "budowa kontraktu natywnego";
        case BladF4b::WeryfikacjaKontraktu: return "kod jadra odrzucil kontrakt";
        case BladF4b::WeryfikacjaInformacji: return "niezalezna weryfikacja MBI";
        case BladF4b::SpojnoscPakietu: return "niespojnosc kontrakt/MBI/rejestr";
        case BladF4b::Finalizacja: return "finalizacja mapy";
        case BladF4b::PrzywrocenieTrybu: return "przywrocenie trybu GOP";
        case BladF4b::TestowyBladPozny: return "testowy blad pozny";
        case BladF4b::Procesor: return "stan procesora nieobslugiwany w przejsciu 4C";
        case BladF4b::Srodowisko: return "srodowisko GDT/TSS/IDT/blok przejscia";
        case BladF4b::DostepnoscPrzejscia: return "zasob przejscia niedostepny pod CR3 firmware albo przejscia";
        case BladF4b::WejscieJadra: return "wejscie_jadra64 nie tlumaczy sie na wykonywalny podklad";
        case BladF4b::ExitBootServices: return "ExitBootServices: blad przed pierwsza proba";
    }
    return "?";
}

}  // namespace brb
