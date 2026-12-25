// Execute production PSF snapshot, boot package installer and complete loader.
// Only privileged CPU operations, PMM/VMM and kernel stacks are host substitutes.
#include "../jadro/fs/psf.cpp"
#include "psf_bootstrap.h"
#include "scheduler.h"
#include "stos_jadra.h"
#include "podpis_paczki.h"
#include "tozsamosc_runtime.h"
#include "tozsamosc_produktu.h"
#include "pzb_domeny.h"
#include "mbedtls/sha256.h"
#include "bur_v2.h"
#include "uklad_procesu.h"
#include "vmm_zakres.h"
#include "ramki_kodu.h"
#include "blob_skompresowany.h"
#include "sprzatanie_procesu.h"
#include "zakonczenie_procesu.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

static unsigned checks = 0, scenarios = 0;
#define CHECK(x) do { ++checks; if (!(x)) { std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); std::abort(); } } while (0)
static std::vector<std::string> logs;
static std::set<void*> allocations, frames;
static std::set<void*> psf_allocations;
static size_t allocation_calls = 0, largest_allocation = 0;
static bool fail_allocation = false;
static int frame_budget = -1;
static int map_budget = -1;
static void (*during_mapping)()=nullptr;
void* kmalloc(size_t n) {
    ++allocation_calls;
    if (fail_allocation) return nullptr;
    largest_allocation = std::max(largest_allocation, n);
    void* p = std::malloc(n); if (p) allocations.insert(p); return p;
}
void kfree(void* p) { CHECK(allocations.erase(p) == 1); std::free(p); }
void wypisz_log(const char* s) { logs.emplace_back(s); }
bool pobierz_czas_rtc_bezpiecznie(czas_rtc*) { return false; }
bool blokowy_zapis_instalatora() { return false; }
bool skopiuj_string_z_uzytkownika(char* dst, const char* src, size_t cap) {
    if (!dst || !src || std::strlen(src) >= cap) return false;
    std::memcpy(dst, src, std::strlen(src) + 1); return true;
}
proces_t tablica_procesow[MAKS_PROCESOW]{};
int aktualny_pid=0;
static uint64_t generations[MAKS_PROCESOW]{};
extern "C" uint64_t scheduler_generacja_procesu(int pid){return pid>0&&pid<MAKS_PROCESOW?generations[pid]:0;}
struct Page { uint8_t* bytes; uint64_t flags; };
static int original_root;
static void* current_root = &original_root;
static std::map<void*, std::map<uint64_t, Page>> spaces;
static std::map<int, void*> stacks;
void* ZaalokujRamke() {
    if (!frame_budget) return nullptr;
    if (frame_budget > 0) --frame_budget;
    void* p = std::aligned_alloc(4096, 4096);
    if (p) { std::memset(p, 0xa5, 4096); frames.insert(p); } return p;
}
static void straznik_pmm(void* p);
static std::set<void*>* freed_log = nullptr;   // LOADER-OWN-FIX: ramki zwrocone do "PMM" w obserwowanym oknie
void ZwolnijRamke(void* p) { straznik_pmm(p); CHECK(frames.erase(p) == 1); if (freed_log) freed_log->insert(p); std::free(p); }
/*
 * Faza 4C-S2: atrapa strefy kodu. Stan ramki kodu jest sledzony w tescie, a decyzje o mapowaniu podejmuje
 * PRODUKCYJNA polityka RamkiKodu::mapowanie_dozwolone (mapuj_strone_wewnetrznie ponizej). Sprawdza kolejnosc w
 * loaderze: alokacja ze strefy -> wypelnienie -> pieczec -> U+X; sciezki bledow nie zwalniaja zmapowanej ramki kodu.
 */
static std::map<void*, RamkiKodu::Stan> code_frames;
static std::map<void*, int> code_refs;
/* Model straznika PMM (pmm_ustaw_straznika_zwalniania): zwykle ZwolnijRamke ramki kodu jest bledem. */
static void straznik_pmm(void* p) { CHECK(!code_frames.count(p)); }
extern "C" void* VmmZaalokujRamkeKodu() {
    void* p = ZaalokujRamke();
    if (p) code_frames[p] = RamkiKodu::Stan::INICJALIZACJA;
    return p;
}
extern "C" bool VmmZapieczetujRamkeKodu(void* p) {
    auto it = code_frames.find(p);
    CHECK(it != code_frames.end() && it->second == RamkiKodu::Stan::INICJALIZACJA);
    if (it == code_frames.end() || it->second != RamkiKodu::Stan::INICJALIZACJA) return false;
    it->second = RamkiKodu::Stan::ZAPIECZETOWANA;
    return true;
}
extern "C" bool VmmZwolnijRamkeKodu(void* p) {
    auto it = code_frames.find(p);
    CHECK(it != code_frames.end());
    if (it == code_frames.end() || code_refs[p] != 0) return false;
    code_frames.erase(it);
    code_refs.erase(p);
    ZwolnijRamke(p);
    return true;
}
static RamkiKodu::Stan code_state(uint64_t pa) {
    auto it = code_frames.find(reinterpret_cast<void*>(pa));
    return it == code_frames.end() ? RamkiKodu::Stan::ZWYKLA : it->second;
}
void* FizycznyZakresDoWirtualnego(uint64_t p, size_t n) {
    CHECK(n <= 4096); CHECK(frames.count(reinterpret_cast<void*>(p)) == 1);
    return reinterpret_cast<void*>(p);
}
static bool vmm_zainicjalizowany = true;
static bool nx_aktywny = true, secure_entropy = true;
static constexpr uint64_t PTE_WRITE=2,PTE_PRESENT=1,PTE_USER=4,PTE_NX=1ULL<<63;
extern "C" bool entropia_pobierz_bajty(uint8_t* out,size_t n) {
    if(!secure_entropy)return false;
    static uint64_t seed=1;
    for(size_t i=0;i<n;++i) { seed^=seed<<13;seed^=seed>>7;seed^=seed<<17;out[i]=uint8_t(seed); }
    return true;
}
struct BlokadaVMM { ~BlokadaVMM() {} };
static uint64_t* pml4_z_cr3() { return static_cast<uint64_t*>(current_root); }
/* The loader resets per-process FPU state; the host has no hardware to reset. */
void fpu_reset_process(int) {}
/* LOADER-OWN-FIX: generacja procesu jak w scheduler.cpp (monotoniczna, nadawana przy kazdej rezerwacji slotu). */
static uint64_t (&generacja)[MAKS_PROCESOW] = generations; static uint64_t nastepna_generacja = 1;
extern "C" void scheduler_nowy_proces_w_slocie(int pid) {
    CHECK(pid > 0 && pid < MAKS_PROCESOW);
    generations[pid] = nastepna_generacja++;
}
extern "C" bool tozsamosc_systemowa_zweryfikuj(const char*, const uint8_t*, uint64_t) {
    return false;
}
extern "C" bool VmmZakresWolnyWBazie(uint64_t start, uint64_t end) {
    // The fixture models only the base identity map and per-process pages.
    return vmm_zainicjalizowany && end > start && start >= (1ULL << 32);
}
/*
 * Host stand-in for the kernel entropy-based ASLR offset.
 *
 * Returns a deterministic but non-zero offset so the test can assert that the
 * stack base is NOT the compile-time constant. Returning 0 everywhere would
 * silently disable ASLR coverage.
 */
extern "C" unsigned long stack_protector_losowy_offset_stron(
    unsigned long maks_stron, unsigned long sol) {
    if (maks_stron <= 1) return 0;
    return ((sol * 2654435761UL + 12345UL) % (maks_stron - 1)) + 1;
}
/*
 * Host stand-in for package signature verification.
 *
 * The loader regression focuses on BUR header validation, W^X mapping and
 * ASLR layout - not on RSA. Real RSA verification is covered by
 * test_podpis_paczki.py. The injectable result keeps this loader test hermetic
 * (no mbedTLS dependency) without weakening the production path.
 */
static PodpisPaczkiWynik signature_result = PodpisPaczkiWynik::Ok;
static unsigned signature_calls;
static bool check_signature_before_mapping;
extern "C" void loader_ustaw_podpis_wymagany(bool);
extern "C" PodpisPaczkiWynik podpis_paczki_weryfikuj(const char*, const uint8_t*, uint64_t) {
    ++signature_calls;
    if (check_signature_before_mapping) CHECK(frames.empty() && stacks.empty() && spaces.empty());
    return signature_result;
}
static bool fail_identity_hash=false;
static uint64_t hash_calls=0;
static const uint8_t* last_hash_buffer=nullptr;
extern "C" bool podpis_sha256(const uint8_t* data,uint64_t size,uint8_t out[32]) {
    ++hash_calls;last_hash_buffer=data;
    if(fail_identity_hash)return false;
    return data&&out&&size&&size<=BUR_MAKS_ROZMIAR_PLIKU&&mbedtls_sha256_ret(data,size,out,0)==0;
}
PodpisPaczkiWynik podpis_paczki_weryfikuj_kontekst(const char* path,WeryfikacjaObrazu& k){
    const auto r=podpis_paczki_weryfikuj(path,k.dane,k.rozmiar);
    k.podpis_sprawdzony=true;k.wynik_podpisu=r;
    if(r==PodpisPaczkiWynik::Ok){CHECK(k.skrot());k.podpis_ok=true;}return r;
}
bool tozsamosc_systemowa_weryfikuj_kontekst(const char* path,WeryfikacjaObrazu& k){
    return tozsamosc_systemowa_zweryfikuj(path,k.dane,k.rozmiar);
}
/* Zastepnik weryfikatora tozsamosci produktu (5B3), hermetyczny jak podpisy powyzej: zawsze odmowa (fail-closed),
 * wiec loader idzie sciezka "brak potwierdzonej tozsamosci produktu". Prawdziwa kryptografie i odczyt dokumentu
 * sprawdza testy/test_tozsamosc_5b3.py. */
namespace TozsamoscProduktu {
Stan waliduj(const Konfiguracja&, Zaufanie&) { return Stan::CryptoNiedostepne; }
Wynik rozstrzygnij(const Bufor*, size_t, const Zaufanie&, const Obraz&) { return {}; }
}
extern "C" const char* podpis_paczki_blad(PodpisPaczkiWynik) {
    return "ok";
}
struct WynikWalkera { bool obecna, user; };
static WynikWalkera sprawdz_mapowanie(uint64_t* root, uint64_t address) {
    const auto& pages = spaces.at(root);
    const auto it = pages.find(address);
    if (it != pages.end()) return {true, bool(it->second.flags & FLAGA_USER)};
    // The real base CR3 has supervisor identity mappings below 4 GiB.
    return {address < (1ULL << 32), false};
}
static bool mapuj_strone_wewnetrznie(uint64_t* root, uint64_t address, uint64_t pa, uint64_t flags) {
    /*
     * Loader mapuje w NIEAKTYWNEJ przestrzeni nowego procesu (celowo, aby
     * nie przelaczac CR3). Stub musi to dopuszczac, ale tylko dla PML4,
     * ktory powstal przez UtworzPrzestrzenAdresowaProcesu().
     */
    if(during_mapping){auto callback=during_mapping;during_mapping=nullptr;callback();}
    CHECK(spaces.count(root) == 1);
    CHECK(root != reinterpret_cast<uint64_t*>(&original_root));
    CHECK(!(address & 4095)); CHECK(frames.count(reinterpret_cast<void*>(pa)));
    if (!map_budget) return false;
    if (map_budget > 0) --map_budget;
    const bool user = (flags & FLAGA_USER) != 0;
    const bool exec = user && !(flags & PTE_NX);
    if (!RamkiKodu::mapowanie_dozwolone(code_state(pa), user, (flags & FLAGA_ZAPIS) != 0, exec)) return false;
    CHECK(spaces[root].emplace(address, Page{reinterpret_cast<uint8_t*>(pa), flags}).second);
    if (code_state(pa) == RamkiKodu::Stan::ZAPIECZETOWANA) ++code_refs[reinterpret_cast<void*>(pa)];
    return true;
}
#include "../.hda-test/repair/vmm_actual.inc"
void* UtworzPrzestrzenAdresowaProcesu() {
    void* p = std::malloc(1); spaces.emplace(p, std::map<uint64_t, Page>{}); return p;
}
void UstawPrzestrzenAdresowa(void* root) { current_root = root; }
extern "C" void* PobierzAktualnePML4() { return current_root; }
static bool fail_translation = false;   // LOADER-OWN-FIX: wymuszony blad translacji CR3 (loader.cpp, druga sciezka)
bool WirtualnyDoFizycznego(const void* root, uint64_t* out) {
    if (fail_translation) return false;
    *out = reinterpret_cast<uint64_t>(root); return true;
}
/*
 * LOADER-OWN-FIX: atrapa SPRAWDZONEGO interfejsu VMM (VmmZniszczPrzestrzenProcesuSprawdzona, vmm.cpp) z wymuszanym
 * wynikiem. Wynik 0 = rzeczywiste zniszczenie atrapy (ramki do "PMM"). Wynik 4 = jak VMM przy odmowie PMM: hierarchia
 * NIE jest niszczona, ramki pozostaja zajete, przestrzen pozostaje zarejestrowana (retained_spaces). Wyniki 1/2/3 i
 * inne: nic nie zniszczono. Wynik 4 nigdy nie zwalnia ramek (brak symulacji sukcesu przy raportowaniu 4).
 */
static int destroy_result = 0;
static unsigned destroy_calls = 0;
static std::set<void*> retained_spaces;
static void destroy_space_now(void* root) {
    for (auto& item : spaces.at(root)) {
        void* f = item.second.bytes;
        if (code_frames.count(f)) {   // 4C-S2: ostatnie odwolanie -> odpieczetowanie -> PMM
            CHECK(code_frames[f] == RamkiKodu::Stan::ZAPIECZETOWANA && code_refs[f] > 0);
            if (--code_refs[f] == 0) { code_frames.erase(f); code_refs.erase(f); ZwolnijRamke(f); }
            continue;
        }
        ZwolnijRamke(f);
    }
    CHECK(spaces.erase(root) == 1); std::free(root);
}
#ifndef TEST_BRAK_HOOKA_ZNISZCZENIA
extern "C" int VmmZniszczPrzestrzenProcesuSprawdzona(void* root) {
    ++destroy_calls;
    if (!root || !spaces.count(root) || retained_spaces.count(root)) return 2;   // niezarejestrowana / juz zatrzymana
    if (root == current_root) return 1;
    if (destroy_result == 0) { destroy_space_now(root); return 0; }
    if (destroy_result == 4) { retained_spaces.insert(root); return 4; }
    return destroy_result;
}
/* Ten sam sklad co produkcyjny wrapper vmm.cpp: (void)VmmZniszczPrzestrzenProcesuSprawdzona(pml4). */
extern "C" void ZniszczPrzestrzenAdresowaProcesu(void* root) {
    CHECK(root != current_root);
    (void)VmmZniszczPrzestrzenProcesuSprawdzona(root);
}
#else
extern "C" void ZniszczPrzestrzenAdresowaProcesu(void* root) { CHECK(root != current_root); destroy_space_now(root); }
#endif
/*
 * Atrapa stosu Ring 0 z kontraktem stos_jadra.cpp: zwolnienie sprawdzone (false = rekord terminalny slotu, pamiec
 * zachowana, bez ponowien), slot terminalny nigdy nie jest ponownie przydzielany, rekord terminalny nie jest kasowany.
 */
static std::map<int, void*> terminal_stacks;
static bool stack_release_fail = false;
static unsigned stack_release_calls = 0;
bool stos_jadra_przydziel(int pid, uint64_t* base, uint64_t* top) {
    if (terminal_stacks.count(pid)) return false;
    void* p = std::calloc(1, 65536); CHECK(stacks.emplace(pid, p).second);
    *base = reinterpret_cast<uint64_t>(p); *top = *base + 65536; return true;
}
bool stos_jadra_zwolnij_sprawdzone(int pid) {
    ++stack_release_calls;
    if (terminal_stacks.count(pid)) return false;
    if (!stacks.count(pid)) return true;
    if (stack_release_fail) { terminal_stacks[pid] = stacks.at(pid); stacks.erase(pid); return false; }
    std::free(stacks.at(pid)); stacks.erase(pid); return true;
}
void stos_jadra_zwolnij(int pid) { (void)stos_jadra_zwolnij_sprawdzone(pid); }
bool stos_jadra_slot_terminalny(int pid) { return terminal_stacks.count(pid) != 0; }

static BlobZ::Strumien blob_strumien;
void powitanie_punkt_startu() {}
#include "../.hda-test/repair/package_actual.inc"
static constexpr const char* path = "/programy/test_dzwieku.cebula/test_dzwieku.bur";
static constexpr const char* bad_path = "/programy/test_dzwieku.cebula/invalid.bur";
static constexpr uint64_t rights = PRAWO_GUI | PRAWO_PLIKI_CZYTAJ | PRAWO_PLIKI_ZAPISZ;
static std::vector<uint8_t> executable;
static NaglowekBur header;

// --- Package install / repair isolation (production instaluj_paczke, zapisz_plik_od_nowa, planuj_plik) ---
// Unrelated files the audio-test package must never touch: system configuration, both A/B slots, another
// application's resources and user media (music, photos). Contents include NUL bytes and are not text.
struct Sentinel { const char* path; std::vector<uint8_t> bytes; };
static std::vector<Sentinel> sentinels;
static std::vector<uint8_t> read_whole(const char* p) {
    const uint32_t n = rozmiar_pliku(p);
    std::vector<uint8_t> out(n); uint32_t got = 0;
    if (n) CHECK(czytaj_fragment_pliku(p, 0, reinterpret_cast<char*>(out.data()), n, &got) && got == n);
    return out;
}
static void plant_sentinels() {
    const char* paths[] = {"/system/konfig/motyw.cfg", "/sloty/a/system/konfig/slot.cfg",
                           "/sloty/b/system/konfig/slot.cfg", "/programy/notatnik.cebula/opis.aplikacji",
                           "/dane/muzyka/utwor.mp3", "/dane/zdjecia/zdjecie.png"};
    uint32_t seed = 0x13579bdfu;
    for (const char* p : paths) {
        Sentinel s{p, {}}; s.bytes.resize(4096 + 977 * (sentinels.size() + 1));
        for (auto& b : s.bytes) { seed = seed * 1664525u + 1013904223u; b = uint8_t(seed >> 24); }
        CHECK(zapisz_plik_od_nowa_impl(p, reinterpret_cast<const char*>(s.bytes.data()), s.bytes.size()));
        sentinels.push_back(std::move(s));
    }
}
static void check_sentinels() {
    for (const auto& s : sentinels) CHECK(read_whole(s.path) == s.bytes);
}
// Not ASan-instrumented: the local buffer must live on the real stack (ASan may move locals to a heap "fake
// stack"), exactly like a stack-local manifest in the kernel planning frame (installer error 7).
__attribute__((noinline, no_sanitize_address)) static bool plan_from_stack_frame() {
    volatile char local[64];
    for (auto& c : local) c = 'x';
    planowanie_instalacji = true; plan_granica_stosu = biezacy_rsp() + 4096;
    const bool ok = zapisz_plik_od_nowa("/programy/test_dzwieku.cebula/z_stosu",
                                        const_cast<const char*>(local), sizeof(local));
    plan_granica_stosu = 0; planowanie_instalacji = false;
    return ok;
}
static const char* const manifest_path = "/programy/test_dzwieku.cebula/opis.aplikacji";
static void install_repair_isolation() {
    const auto manifest_installed = read_whole(manifest_path);
    CHECK(manifest_installed.size() == sizeof(MANIFEST_TEST_DZWIEKU) - 1);
    CHECK(!std::memcmp(manifest_installed.data(), MANIFEST_TEST_DZWIEKU, manifest_installed.size()));
    check_sentinels();

    // Repair: damaged executable and truncated manifest are rewritten byte-exact; nothing else changes.
    ++scenarios;
    std::vector<uint8_t> damaged(executable.begin(), executable.begin() + executable.size() / 3);
    for (size_t i = 0; i < damaged.size(); i += 97) damaged[i] ^= 0x5a;
    CHECK(zapisz_plik_od_nowa_impl(path, reinterpret_cast<const char*>(damaged.data()), damaged.size()));
    CHECK(zapisz_plik_od_nowa_impl(manifest_path, "nazwa", 5));
    CHECK(boot_install(executable.data(), executable.data() + executable.size()));
    CHECK(read_whole(path) == executable); CHECK(read_whole(manifest_path) == manifest_installed);
    check_sentinels();

    // Strict installer mode (SYSTEMFILES): every written file gets a control record (path, size, CRC-32 of the
    // bytes written) from the shared InstalacjaPlikow module; exactly the two package files are recorded.
    ++scenarios;
    scisla_instalacja = true; pliki_instalacja_ok = true; liczba_plikow_kontrolnych = 0;
    CHECK(boot_install(executable.data(), executable.data() + executable.size()));
    CHECK(liczba_plikow_kontrolnych == 2);
    CHECK(!std::strcmp(pliki_kontrolne[0].sciezka, manifest_path));
    CHECK(pliki_kontrolne[0].rozmiar == manifest_installed.size());
    CHECK(pliki_kontrolne[0].crc == Storage::crc32(manifest_installed.data(), manifest_installed.size()));
    CHECK(!std::strcmp(pliki_kontrolne[1].sciezka, path));
    CHECK(pliki_kontrolne[1].rozmiar == executable.size());
    CHECK(pliki_kontrolne[1].crc == Storage::crc32(executable.data(), executable.size()));
    // A failed earlier file poisons strict mode: the package is NOT written over a good installation.
    CHECK(zapisz_plik_od_nowa_impl(path, reinterpret_cast<const char*>(damaged.data()), damaged.size()));
    pliki_instalacja_ok = false; liczba_plikow_kontrolnych = 0;
    CHECK(!boot_install(executable.data(), executable.data() + executable.size()));
    CHECK(liczba_plikow_kontrolnych == 0); CHECK(read_whole(path) == damaged);
    scisla_instalacja = false; pliki_instalacja_ok = true;
    check_sentinels();

    // Stepwise plan (installer planning phase): files are only planned, no PSF write happens; the plan points at
    // the caller's bytes and snapshots the CRC of small raw sources (manifest), not of the 64 KiB+ executable.
    ++scenarios;
    planowanie_instalacji = true; planowane_liczba = 0; planowane_bajty_razem = 0;
    CHECK(boot_install(executable.data(), executable.data() + executable.size()));
    planowanie_instalacji = false;
    CHECK(planowane_liczba == 2); CHECK(read_whole(path) == damaged);
    CHECK(!std::strcmp(planowane_pliki[0].path, manifest_path) && planowane_pliki[0].data == MANIFEST_TEST_DZWIEKU);
    CHECK(planowane_pliki[0].zrodlo.znane &&
          planowane_pliki[0].zrodlo.crc == Storage::crc32(MANIFEST_TEST_DZWIEKU, sizeof(MANIFEST_TEST_DZWIEKU) - 1));
    CHECK(!std::strcmp(planowane_pliki[1].path, path) && !planowane_pliki[1].skompresowany);
    CHECK(planowane_pliki[1].data == reinterpret_cast<const char*>(executable.data()));
    CHECK(planowane_pliki[1].size == executable.size() && !planowane_pliki[1].zrodlo.znane);
    CHECK(planowane_bajty_razem == manifest_installed.size() + executable.size());
    // Plan source on a dying stack frame is rejected with a diagnosis instead of being written later.
    {
        logs.clear();
        CHECK(!plan_from_stack_frame());
        CHECK(planowane_liczba == 2 && !pliki_instalacja_ok);
        CHECK(diagnoza_instalacji.przyczyna == InstalacjaPlikow::Przyczyna::ZrodloNietrwale);
        CHECK(logs.size() == 1); CHECK(rozmiar_pliku("/programy/test_dzwieku.cebula/z_stosu") == 0);
        pliki_instalacja_ok = true;
    }
    planowane_liczba = 0; planowane_bajty_razem = 0;

    // Rejected package while planning: the plan runs in the installer preview on the live system, so the existing
    // manifest must stay (outside planning a half-installed package still removes its manifest).
    ++scenarios;
    planowanie_instalacji = true; pliki_instalacja_ok = true; diagnoza_instalacji = {};
    CHECK(!boot_install(executable.data(), executable.data()));
    planowanie_instalacji = false;
    CHECK(!pliki_instalacja_ok && diagnoza_instalacji.przyczyna == InstalacjaPlikow::Przyczyna::BrakZrodla);
    CHECK(!std::strcmp(diagnoza_instalacji.sciezka, path));
    CHECK(read_whole(manifest_path) == manifest_installed); CHECK(read_whole(path) == damaged);
    logs.clear(); pliki_instalacja_ok = true; planowane_liczba = 0; planowane_bajty_razem = 0;
    planowane_pliki.zwolnij(); pliki_kontrolne.zwolnij(); segmenty_kontrolne.zwolnij();   // heap-backed plan: no leak in clean()

    // Restore the good installation for the loader scenarios below.
    CHECK(boot_install(executable.data(), executable.data() + executable.size()));
    CHECK(read_whole(path) == executable);
    check_sentinels();
    std::printf("install/repair isolation PASS (repair, strict CRC records, plan-only, stack source rejected)\n");
}

static void release_process(int pid) {
    auto& p = tablica_procesow[pid];
    ZniszczPrzestrzenAdresowaProcesu(reinterpret_cast<void*>(p.cr3));
    stos_jadra_zwolnij(pid); PzbDomeny::usun(pid);TozsamoscObrazu::tabela.usun(pid);p = {};
}
static void clean() {
    CHECK(current_root == &original_root); CHECK(allocations == psf_allocations);
    CHECK(spaces.empty()); CHECK(stacks.empty()); CHECK(frames.empty());
    for (int i = 1; i < MAKS_PROCESOW; ++i) {
        CHECK(tablica_procesow[i].stan == PROCES_PUSTY);
        TozsamoscObrazu::Obraz stale{};
        CHECK(!TozsamoscObrazu::tabela.pobierz(i,generations[i],stale));
    }
    CHECK(!psf_test_lock_held());
}
static void failure(const std::vector<uint8_t>& data, const char* reason) {
    ++scenarios;
    CHECK(zapisz_plik_od_nowa(bad_path, reinterpret_cast<const char*>(data.data()), data.size()));
    const size_t calls = allocation_calls; logs.clear();
    CHECK(!bws_uruchom_program_z_pliku(bad_path, 3, rights, false));
    CHECK(logs.size() == 1); CHECK(logs[0].size() < 640);
    CHECK(logs[0].find("[BUR FAIL] path='") == 0);
    CHECK(logs[0].find(std::string("reason=") + reason) != std::string::npos);
    for (const char* field : {"file=", "max=134217728", "magic=", "version=", "text_off=",
            "text_file=", "data_off=", "data_file=", "zero_fill=", "mapped="})
        CHECK(logs[0].find(field) != std::string::npos);
    CHECK(logs[0].find("LOADER-DBG") == std::string::npos);
    CHECK(allocation_calls == calls); clean();
    std::printf("negative PASS %s\n", reason);
}
static void mutate(void (*edit)(NaglowekBur&), const char* reason) {
    auto bytes = executable; auto n = header; edit(n);
    std::memcpy(bytes.data(), &n, sizeof(n)); failure(bytes, reason);
}
static void mapping() {
    ++scenarios; logs.clear(); largest_allocation = 0; const size_t before = allocation_calls;
    CHECK(bws_uruchom_program_z_pliku(path, 3, rights, false));
    // Dokladnie dwie alokacje: obraz .bur i (Etap 5B3) bufor odlaczonego dokumentu tozsamosci produktu.
    CHECK(allocation_calls == before + 2); CHECK(largest_allocation == executable.size());
    auto& p = tablica_procesow[1]; CHECK(p.stan == PROCES_GOTOWY);
    CHECK(p.uprawnienia == rights); CHECK(p.poziom_zaufania == 3);
    CHECK(p.cr3 != reinterpret_cast<uint64_t>(&original_root));
    auto* frame = reinterpret_cast<RejestryStanowe*>(p.kernel_rsp);
    CHECK(frame->adres_powrotu == header.punkt_wejscia);
    CHECK(frame->rejestr_cs == 0x23); CHECK(frame->stary_ss == 0x1b);
    /*
     * ASLR stosu: szczyt musi lezec w dozwolonym oknie i byc wyrownany,
     * a nie rowny stalej kompilacyjnej. Test NIE zaklada konkretnej
     * wartosci, bo zalezy ona od entropii.
     */
    CHECK(frame->stary_rsp > RING3_STACK_TOP - 4096UL * 4096UL);
    CHECK(frame->stary_rsp <= RING3_STACK_TOP + 4 * 4096 - 8);
    CHECK(((frame->stary_rsp + 8) & 0xFFF) == 0);
    CHECK((frame->rflags & 0x202) == 0x202);
    auto& pages = spaces.at(reinterpret_cast<void*>(p.cr3));
    /* Stack size is now 64 pages (256 KiB); see LICZBA_STRON_STOSU_USER. */
    CHECK(pages.size() == (header.tekst_rozmiar + header.dane_rozmiar) / 4096 + 64);
    auto verify = [&](uint64_t va, uint64_t memory, uint64_t off, uint64_t stored, bool writable) {
        for (uint64_t i = 0; i < memory; i += 4096) {
            const auto& page = pages.at(va + i);
            CHECK((page.flags & (FLAGA_USER | FLAGA_OBECNA)) == (FLAGA_USER | FLAGA_OBECNA));
            CHECK(bool(page.flags & FLAGA_ZAPIS) == writable);
            /*
             * W^X: dane nigdy nie sa wykonywalne, kod nigdy nie jest
             * zapisywalny. Regresja, ktora usunie NX ze stron danych,
             * musi zatrzymac ten test.
             */
            CHECK(bool(page.flags & VMM_FLAGA_NX) == writable);
            for (uint64_t j = 0; j < 4096; ++j) {
                const auto expected = i + j < stored ? executable.at(off + i + j) : 0;
                CHECK(page.bytes[j] == expected);
            }
        }
    };
    verify(header.tekst_wirtualny, header.tekst_rozmiar, header.tekst_przesuniecie, header.tekst_rozmiar, false);
    verify(header.dane_wirtualny, header.dane_rozmiar, header.dane_przesuniecie,
           std::min<uint64_t>(header.dane_rozmiar, executable.size() - header.dane_przesuniecie), true);
    for (uint64_t va : {RING3_BASE - 4096, RING3_HEAP_BASE, RING3_STACK_TOP - 4096,
                        RING3_STACK_TOP + 4 * 4096, uint64_t(0xffff800000000000ULL)}) CHECK(!pages.count(va));
#if BURSZTYNDIAGTESTDZWIEKU
    CHECK(logs.size() == 5);
    for (const char* stage : {"BUR file accepted", "process created", "Ring3 pages mapped",
                             "entry point validated", "process scheduled (ready)"}) {
        bool found = false; for (const auto& line : logs) if (line.find(stage) != std::string::npos) found = true;
        CHECK(found);
    }
#else
    CHECK(logs.empty());
#endif
    // The real loader has prepared iretq at the linked _start. Host tests do
    // not execute iretq or claim a real CPU transition into Ring 3.
    std::printf("loader PASS ready pid=1 RIP=0x%llx pages=%zu file=%zu zero_fill=%llu\n",
        (unsigned long long)frame->adres_powrotu, pages.size(), executable.size(),
        (unsigned long long)(header.dane_rozmiar - (executable.size() - header.dane_przesuniecie)));
    ++scenarios;
    CHECK(zapisz_plik_od_nowa(bad_path, reinterpret_cast<const char*>(executable.data()), executable.size()));
    CHECK(bws_uruchom_program_z_pliku(bad_path, 3, rights, false));
    auto& second = tablica_procesow[2]; CHECK(second.stan == PROCES_GOTOWY); CHECK(second.cr3 != p.cr3);
    const auto& second_pages = spaces.at(reinterpret_cast<void*>(second.cr3));
    CHECK(second_pages.at(header.tekst_wirtualny).bytes != pages.at(header.tekst_wirtualny).bytes);
    CHECK(!std::memcmp(second_pages.at(header.tekst_wirtualny).bytes, pages.at(header.tekst_wirtualny).bytes, 4096));
    release_process(2);
    release_process(1); clean();
}
/*
 * LOADER-OWN-FIX (D-1): wlasnosc przestrzeni zatrzymanej przez VMM (wynik != 0) na sciezce bledu loadera.
 * Rekord terminalny: kopia ukladu ZasobyDoZwolnienia (scheduler.cpp) wypelniana PRODUKCYJNYM
 * SprzatanieProcesu::RezerwacjaTerminalna::przejmij; atrapa schedulera publikuje PRODUKCYJNA stala STAN_TERMINALNY.
 */
namespace RT = SprzatanieProcesu::RezerwacjaTerminalna;
struct ZasobyDoZwolnieniaTestu {
    void* przestrzen_adresowa = nullptr;
    void* baza_stosu_jadra = nullptr;
    bool oczekuje = false;
    SprzatanieProcesu::Stan etap{};
    bool blad_terminalny = false;
    uint8_t klasa_loadera = 0;
    uint8_t etap_loadera = 0;
    int wynik_vmm = 0;
};
static ZasobyDoZwolnieniaTestu rekordy_terminalne[MAKS_PROCESOW];
static unsigned terminal_logs = 0, terminal_calls = 0;
extern "C" bool scheduler_rezerwacja_loadera_terminalna(int pid, void* przestrzen, void* baza_stosu, int wynik, uint8_t etap) {
    ++terminal_calls;
    CHECK(pid > 0 && pid < MAKS_PROCESOW);
    auto& proces = tablica_procesow[pid];
    auto& z = rekordy_terminalne[pid];
    const int stan = int(proces.stan);
    const bool ok = RT::przejmij(stan, z, przestrzen, baza_stosu, wynik, etap);
    if (!ok && stan == RT::STAN_REZERWACJI && wynik != RT::WYNIK_ZNISZCZONA) {   // jak scheduler.cpp: tozsamosc w slocie
        proces.przestrzen_adresowa = przestrzen; proces.baza_stosu_jadra = reinterpret_cast<uint64_t>(baza_stosu);
        proces.szczyt_stosu_jadra = 0; proces.cr3 = 0; proces.kernel_rsp = 0;
        proces.poziom_zaufania = PZB_PIASKOWNICA; proces.uprawnienia = PRAWA_BRAK;
    }
    if (ok) {   // jak scheduler.cpp: rekord -> pola wykonania -> publikacja
        proces.przestrzen_adresowa = nullptr; proces.cr3 = 0; proces.kernel_rsp = 0;
        proces.baza_stosu_jadra = 0; proces.szczyt_stosu_jadra = 0;
        proces.poziom_zaufania = PZB_PIASKOWNICA; proces.uprawnienia = PRAWA_BRAK;
        __atomic_store_n(&proces.stan, RT::STAN_TERMINALNY, __ATOMIC_RELEASE);
        ++terminal_logs;
    }
    return ok;
}
static int wlasciciel_przestrzeni(void* root) {
    for (int i = 1; i < MAKS_PROCESOW; ++i) {
        if (tablica_procesow[i].stan == PROCES_PUSTY) continue;
        if ((rekordy_terminalne[i].blad_terminalny && rekordy_terminalne[i].przestrzen_adresowa == root) ||
            tablica_procesow[i].przestrzen_adresowa == root) return i;
    }
    return -1;
}
/* Fizyczne zasoby zatrzymanej przestrzeni: kazda ramka wciaz zajeta (zadna nie wrocila do "PMM"). */
static bool ramki_zatrzymane(void* root) {
    for (const auto& item : spaces.at(root)) if (!frames.count(item.second.bytes)) return false;
    return !spaces.at(root).empty();
}
static bool zaden_gotowy() {
    for (int i = 1; i < MAKS_PROCESOW; ++i) if (tablica_procesow[i].stan == PROCES_GOTOWY) return false;
    return true;
}
struct WynikBledu { int pid = -1; void* root = nullptr; std::set<void*> zwolnione; unsigned zniszczen = 0, stosow = 0; };
/* Jeden nieudany start: miejsce 1 (mapowanie stosu Ring 3) albo 2 (translacja CR3), wymuszony wynik VMM. */
static WynikBledu blad_startu(int wynik, int miejsce, const char* sciezka = path) {
    ++scenarios; logs.clear();
    WynikBledu w; std::set<void*> przed_spaces; for (auto& e : spaces) przed_spaces.insert(e.first);
    const unsigned d0 = destroy_calls, s0 = stack_release_calls;
    const int image_pages = (header.tekst_rozmiar + header.dane_rozmiar) / 4096;
    destroy_result = wynik; freed_log = &w.zwolnione;
    if (miejsce == 1) map_budget = image_pages; else fail_translation = true;
    CHECK(!bws_uruchom_program_z_pliku(sciezka, 3, rights, false));
    map_budget = -1; fail_translation = false; destroy_result = 0; freed_log = nullptr;
    w.zniszczen = destroy_calls - d0; w.stosow = stack_release_calls - s0;
    for (auto& e : spaces) if (!przed_spaces.count(e.first)) w.root = e.first;
    if (w.root) w.pid = wlasciciel_przestrzeni(w.root);
    unsigned reports = 0; for (const auto& line : logs) if (line.find("[BUR FAIL]") == 0) ++reports;
    CHECK(reports == 1);                                  // semantyka bledu dla aplikacji bez zmian
    CHECK(zaden_gotowy());                                // brak publikacji czesciowego procesu
    return w;
}
/* Wylacznie porzadki fixture (nie produkcja): zwalnia zasoby zatrzymane w atrapach i zeruje sloty terminalne. */
static void sprzataj_retencje_testu() {
    for (int i = 1; i < MAKS_PROCESOW; ++i) {
        auto& z = rekordy_terminalne[i];
        if (!z.blad_terminalny) continue;
        void* root = z.przestrzen_adresowa;
        if (root && spaces.count(root)) { retained_spaces.erase(root); destroy_space_now(root); }
        if (stacks.count(i)) { std::free(stacks.at(i)); stacks.erase(i); }
        tablica_procesow[i] = {}; z = {};
    }
    for (auto& t : terminal_stacks) std::free(t.second);
    terminal_stacks.clear(); CHECK(retained_spaces.empty());
}
static void sprawdz_rekord_zatrzymany(const WynikBledu& w, uint8_t etap, bool stos_zwolniony) {
    CHECK(w.zniszczen == 1);                               // brak drugiej proby zniszczenia
    CHECK(w.root && retained_spaces.count(w.root) && ramki_zatrzymane(w.root));
    for (const auto& item : spaces.at(w.root)) CHECK(!w.zwolnione.count(item.second.bytes));   // zakazane zwolnienia
    CHECK(w.pid > 0);
    const auto& p = tablica_procesow[w.pid]; const auto& z = rekordy_terminalne[w.pid];
    CHECK(p.stan == PROCES_KONCZACY && p.pid == uint64_t(w.pid));
    CHECK(p.kernel_rsp == 0 && p.cr3 == 0 && p.przestrzen_adresowa == nullptr);   // nieuruchamialny
    CHECK(z.blad_terminalny && !z.oczekuje && z.przestrzen_adresowa == w.root);
    CHECK(z.klasa_loadera == uint8_t(RT::Klasa::Zatrzymana) && z.wynik_vmm == 4 && z.etap_loadera == etap);
    CHECK(z.etap.etap == SprzatanieProcesu::Etap::BladTerminalny);
    CHECK(w.stosow == 1);
    CHECK(stos_zwolniony ? (z.baza_stosu_jadra == nullptr && !stacks.count(w.pid))
                         : (z.baza_stosu_jadra != nullptr && stos_jadra_slot_terminalny(w.pid)));
    CHECK(generacja[w.pid] != 0);
}
static void d1_reprodukcja() {
    // Odtworzenie D-1 (wynik 4 w miejscu 1): po korekcie przestrzen ma wlasciciela i rekord terminalny.
    const unsigned logs0 = terminal_logs;
    auto w = blad_startu(4, 1);
    const int wl = w.pid;
    std::printf("D-1 stan po wyniku 4: stron=%zu wlasciciel=%d stan=%d\n",
        spaces.count(w.root) ? spaces.at(w.root).size() : 0, wl, wl > 0 ? int(tablica_procesow[wl].stan) : -1);
    if (wl < 0) {
        std::printf("D-1 ODTWORZONY: wynik 4 - przestrzen zatrzymana bez wlasciciela, slot procesu zwolniony (PUSTY)\n");
        std::fflush(stdout);
    }
    CHECK(wl > 0);
    sprawdz_rekord_zatrzymany(w, RT::ETAP_MAPOWANIE, true);
    CHECK(terminal_logs == logs0 + 1);
    const uint64_t gen = generacja[wl];
    // Slot terminalny nie jest wybierany ponownie (produkcyjny WyborSlotuProcesu w loaderze); PID/generacja stale.
    ++scenarios; CHECK(bws_uruchom_program_z_pliku(path, 3, rights, false));
    int nowy = -1; for (int i = 1; i < MAKS_PROCESOW; ++i) if (tablica_procesow[i].stan == PROCES_GOTOWY) nowy = i;
    CHECK(nowy > 0 && nowy != wl && generacja[nowy] > gen && generacja[wl] == gen);
    CHECK(tablica_procesow[wl].stan == PROCES_KONCZACY && rekordy_terminalne[wl].przestrzen_adresowa == w.root);
    release_process(nowy);
    // Nieuruchamialny i niebudzony: KONCZACY != GOTOWY i poza stanami budzenia (3/4/5); zadanie zakonczenia idempotentne.
    const int st = int(tablica_procesow[wl].stan);
    CHECK(st != PROCES_GOTOWY && st != PROCES_ZABLOKOWANY_MYSZ && st != PROCES_ZABLOKOWANY_ZDARZENIE &&
          st != PROCES_ZABLOKOWANY_KLAWIATURA && st != PROCES_PUSTY && st != PROCES_ZABLOKOWANY);
    CHECK(ZakonczenieProcesu::ocen_zadanie(wl, -1, st, MAKS_PROCESOW) == ZakonczenieProcesu::Decyzja::JuzWTrakcie);
    // Reaper: produkcyjna maszyna stanow dla rekordu BladTerminalny nie wykonuje zadnej operacji (brak 2. zniszczenia).
    struct OpsLicznik {
        unsigned n = 0;
        bool posprzataj_bws() { ++n; return true; } bool odmapuj_shm() { ++n; return true; }
        SprzatanieProcesu::WynikPrzestrzeni zniszcz_przestrzen() { ++n; return SprzatanieProcesu::WynikPrzestrzeni::Zniszczona; }
        bool zakoncz() { ++n; return true; } void blad_terminalny(SprzatanieProcesu::Etap) { ++n; }
    } ops;
    auto etap = rekordy_terminalne[wl].etap;
    CHECK(SprzatanieProcesu::wykonaj(ops, etap) == SprzatanieProcesu::Krok::Blad && ops.n == 0);
    // Rekord nie jest nadpisywany: ponowne przejecie tego samego slotu odrzucone, bez logu.
    const auto kopia = rekordy_terminalne[wl]; const unsigned l1 = terminal_logs;
    CHECK(!scheduler_rezerwacja_loadera_terminalna(wl, nullptr, nullptr, 2, RT::ETAP_CR3));
    CHECK(terminal_logs == l1 && rekordy_terminalne[wl].przestrzen_adresowa == kopia.przestrzen_adresowa &&
          rekordy_terminalne[wl].wynik_vmm == 4 && rekordy_terminalne[wl].etap_loadera == RT::ETAP_MAPOWANIE);
    std::printf("D-1 korekta: wynik 4 -> slot %d KONCZACY, rekord terminalny, przestrzen zatrzymana (%zu stron), gen=%llu\n",
        wl, spaces.at(w.root).size(), (unsigned long long)gen);
    sprzataj_retencje_testu(); clean();
}
static void own_fix_scenariusze() {
    // Wynik 0 w obu osiagalnych miejscach: dotychczasowe wycofanie i bilans zasobow.
    for (int miejsce : {1, 2}) {
        auto w = blad_startu(0, miejsce);
        CHECK(w.zniszczen == 1 && w.root == nullptr); clean();
    }
    std::printf("own-fix PASS wynik 0: wycofanie bez zmian (mapowanie, CR3)\n");
    // Wynik 4 w miejscu 2 (CR3).
    { auto w = blad_startu(4, 2); sprawdz_rekord_zatrzymany(w, RT::ETAP_CR3, true); sprzataj_retencje_testu(); clean(); }
    // Wynik 4 + nieudane zwolnienie stosu Ring 0: oba rekordy zachowane dokladnie.
    {
        stack_release_fail = true; auto w = blad_startu(4, 1); stack_release_fail = false;
        sprawdz_rekord_zatrzymany(w, RT::ETAP_MAPOWANIE, false);
        CHECK(terminal_stacks.count(w.pid) && rekordy_terminalne[w.pid].baza_stosu_jadra == terminal_stacks.at(w.pid));
        sprzataj_retencje_testu(); clean();
    }
    std::printf("own-fix PASS wynik 4: CR3, stos Ring 0 niezwolniony (rekord terminalny stosu)\n");
    // Powtarzane niezalezne bledy: kazdy we wlasnym slocie, wczesniejsze rekordy nienaruszone; wyczerpanie slotow fail-closed.
    {
        std::vector<WynikBledu> wyniki;
        for (int i = 1; i < MAKS_PROCESOW; ++i) {
            auto w = blad_startu(4, 1); sprawdz_rekord_zatrzymany(w, RT::ETAP_MAPOWANIE, true);
            for (const auto& v : wyniki) {
                CHECK(v.pid != w.pid && v.root != w.root);
                CHECK(rekordy_terminalne[v.pid].przestrzen_adresowa == v.root && tablica_procesow[v.pid].stan == PROCES_KONCZACY);
            }
            wyniki.push_back(w);
        }
        ++scenarios; logs.clear(); const size_t sp = spaces.size(); const unsigned d0 = destroy_calls;
        CHECK(!bws_uruchom_program_z_pliku(path, 3, rights, false));
        CHECK(spaces.size() == sp && destroy_calls == d0 && stacks.empty());
        CHECK(logs.size() == 1 && logs[0].find("no-process-slot") != std::string::npos);
        sprzataj_retencje_testu(); clean();
    }
    std::printf("own-fix PASS powtorzenia: %d rekordow terminalnych bez nadpisania; wyczerpanie slotow fail-closed\n",
        MAKS_PROCESOW - 1);
    // Wyniki inne niz 0/4: nic nie zniszczono, stos zostaje (stan nierozstrzygniety), klasyfikacja, brak 2. proby.
    const std::pair<int, RT::Klasa> inne[] = {{1, RT::Klasa::Aktywna}, {2, RT::Klasa::Niepoprawna},
        {3, RT::Klasa::VmmNiegotowy}, {5, RT::Klasa::Nieznany}, {-7, RT::Klasa::Nieznany}};
    for (const auto& [wynik, klasa] : inne) {
        auto w = blad_startu(wynik, 1);
        CHECK(w.zniszczen == 1 && w.stosow == 0 && w.root && !retained_spaces.count(w.root));
        for (const auto& item : spaces.at(w.root)) CHECK(frames.count(item.second.bytes) && !w.zwolnione.count(item.second.bytes));
        CHECK(w.pid > 0);
        const auto& z = rekordy_terminalne[w.pid];
        CHECK(tablica_procesow[w.pid].stan == PROCES_KONCZACY && z.klasa_loadera == uint8_t(klasa) && z.wynik_vmm == wynik);
        CHECK(z.baza_stosu_jadra != nullptr && stacks.count(w.pid) && z.baza_stosu_jadra == stacks.at(w.pid));
        CHECK(!RT::tozsamosc_potwierdzona(klasa));
        sprzataj_retencje_testu(); clean();
    }
    std::printf("own-fix PASS wyniki 1/2/3/nieznane: retencja nierozstrzygnieta, stos zachowany, bez sukcesu\n");
    // Istniejacy (obcy/nieaktualny) rekord terminalny slotu nie jest nadpisywany; fail-closed: slot zostaje ZABLOKOWANY.
    {
        static int wartownik; auto& z1 = rekordy_terminalne[1];
        z1.blad_terminalny = true; z1.przestrzen_adresowa = &wartownik; z1.wynik_vmm = 77;
        const unsigned l0 = terminal_logs;
        auto w = blad_startu(4, 1);
        CHECK(w.zniszczen == 1 && w.root && retained_spaces.count(w.root) && ramki_zatrzymane(w.root));
        CHECK(tablica_procesow[1].stan == PROCES_ZABLOKOWANY && terminal_logs == l0);
        // Tozsamosc NOWEJ przestrzeni trwale w slocie rezerwacji (PID, generacja); stos zwolniony nie jest w nim zywy.
        CHECK(w.pid == 1 && tablica_procesow[1].przestrzen_adresowa == w.root && tablica_procesow[1].baza_stosu_jadra == 0);
        CHECK(tablica_procesow[1].cr3 == 0 && tablica_procesow[1].kernel_rsp == 0 && !stacks.count(1));
        CHECK(z1.przestrzen_adresowa == &wartownik && z1.wynik_vmm == 77);
        bool zgloszone = false; for (const auto& line : logs) if (line.find("nieprzejeta terminalnie") != std::string::npos) zgloszone = true;
        CHECK(zgloszone);
        retained_spaces.erase(w.root); destroy_space_now(w.root);
        sprzataj_retencje_testu(); clean();
    }
    std::printf("own-fix PASS rekord istniejacy nienadpisany; brak przejecia -> slot ZABLOKOWANY (fail-closed)\n");
}
/*
 * Integracja Tarcza + BRB: retencja zatrzymuje PAMIEC, nie polityke. Proces zarejestrowany w domenie rodzica, ktorego
 * start konczy sie retencja terminalna, nie moze pozostac czlonkiem domeny ani odbiorca delegacji (slot nie wroci do
 * puli, wiec nikt pozniej by go nie wyrejestrowal), a rekord wlasnosci pamieci ma pozostac nienaruszony.
 */
[[maybe_unused]] static void retencja_zwalnia_domene() {
    static const PzbDomeny::Tozsamosc rodzic{MAKS_PROCESOW - 1, 1ULL << 40}, obcy{MAKS_PROCESOW - 2, 1ULL << 41};
    static bool dodany;
    static auto& domeny = PzbDomeny::tabela;
    const uint32_t wolne = domeny.wolne_domeny();
    for (int wynik : {4, 1}) {
        dodany = false;
        CHECK(domeny.dodaj(rodzic, {}, rights, true, true) && domeny.dodaj(obcy, {}, rights, true, true));
        const uint64_t id = domeny.proces(rodzic)->domena, id_obcy = domeny.proces(obcy)->domena;
        during_mapping = [] {   // rejestracja potomka jak w PzbDomeny::inicjalizuj (rodzic nie jest procesem hosta)
            for (int i = 1; i < MAKS_PROCESOW; ++i) if (tablica_procesow[i].stan == PROCES_ZABLOKOWANY) {
                const PzbDomeny::Tozsamosc t{uint32_t(i), generations[i]};
                domeny.usun(t);
                dodany = domeny.dodaj(t, rodzic, rights, false, true) &&
                         domeny.zarejestruj_delegacje(obcy, t, PzbDomeny::DOZWOLONE);
            }
        };
        const auto w = blad_startu(wynik, 1);
        CHECK(dodany && w.pid > 0 && tablica_procesow[w.pid].stan == PROCES_KONCZACY);
        CHECK(!domeny.proces({uint32_t(w.pid), generations[w.pid]}));
        CHECK(domeny.domena(id)->czlonkowie == 1);
        CHECK(rekordy_terminalne[w.pid].blad_terminalny && rekordy_terminalne[w.pid].przestrzen_adresowa == w.root);
        TozsamoscObrazu::Obraz o{}; CHECK(!TozsamoscObrazu::tabela.pobierz(uint32_t(w.pid), generations[w.pid], o));
        domeny.usun(rodzic);    // ostatni zywy czlonek: domena i delegacja znikaja mimo trwajacej retencji
        CHECK(!domeny.domena(id) && !domeny.ma_delegacje(id_obcy) && !domeny.liczba_rezerwacji());
        domeny.usun(obcy); CHECK(domeny.wolne_domeny() == wolne);
        sprzataj_retencje_testu(); clean();
    }
    std::printf("integracja PASS retencja terminalna: pamiec zachowana, domena PZB, delegacja i tozsamosc zwolnione\n");
}
#ifdef TEST_BRAK_HOOKA_ZNISZCZENIA
static_assert(true, "wariant: slaby VmmZniszczPrzestrzenProcesuSprawdzona nierozwiazany");
static void brak_hooka_scenariusz() {
    auto w = blad_startu(0, 1);
    CHECK(w.zniszczen == 0 && w.stosow == 0 && w.root && spaces.count(w.root));
    for (const auto& item : spaces.at(w.root)) CHECK(frames.count(item.second.bytes) && !w.zwolnione.count(item.second.bytes));
    CHECK(w.pid > 0);
    const auto& z = rekordy_terminalne[w.pid];
    CHECK(tablica_procesow[w.pid].stan == PROCES_KONCZACY && z.klasa_loadera == uint8_t(RT::Klasa::BrakHooka));
    CHECK(z.wynik_vmm == RT::WYNIK_BRAK_HOOKA && z.baza_stosu_jadra != nullptr && stacks.count(w.pid));
    sprzataj_retencje_testu(); clean();
    std::printf("own-fix PASS brak sprawdzonego hooka: nie traktowany jako zniszczenie (retencja, stos zachowany)\n");
}
#endif
// Production loader + production SHA primitive; no reread of executable path.
static void identity_scenarios(const std::vector<uint8_t>& bytes,uint32_t format) {
    using namespace TozsamoscObrazu;
    const char* copy_path="/programy/notatnik.cebula/identity-copy.bur";
    CHECK(zapisz_plik_od_nowa(path,reinterpret_cast<const char*>(bytes.data()),bytes.size()));
    CHECK(zapisz_plik_od_nowa(bad_path,reinterpret_cast<const char*>(bytes.data()),bytes.size()));
    CHECK(zapisz_plik_od_nowa(copy_path,reinterpret_cast<const char*>(bytes.data()),bytes.size()));
    psf_allocations=allocations;
    uint8_t expected[32];CHECK(mbedtls_sha256_ret(bytes.data(),bytes.size(),expected,0)==0);
    uint64_t before=hash_calls;
    // Replace the source while the loader is populating its first page.
    // Both mapped bytes and later identity must still refer to the private snapshot.
    during_mapping=[](){auto replacement=read_whole(path);replacement[0]^=1;
        CHECK(zapisz_plik_od_nowa(path,reinterpret_cast<const char*>(replacement.data()),replacement.size()));};
    CHECK(bws_uruchom_program_z_pliku(path,3,rights,false));
    CHECK(hash_calls==before+1 && last_hash_buffer!=bytes.data());
    const auto generation=scheduler_generacja_procesu(1);
    Obraz first{};CHECK(tabela.pobierz(1,generation,first));
    CHECK(first.stan==USTALONA&&first.algorytm==SHA256&&first.rozmiar==bytes.size()&&first.format_bur==format);
    CHECK(!memcmp(first.sha256,expected,32));CHECK(first.produkt==BRAK_UWIERZYTELNIONEGO_PRODUKTU);
    CHECK(first.rola==BRAK_ROLI&&first.podpis==NIE_SPRAWDZANO);
    CHECK(tablica_procesow[1].uprawnienia==rights&&tablica_procesow[1].poziom_zaufania==3);
    // Replacement and deletion after launch cannot change the recorded bytes.
    auto later=bytes;later[2049]^=0x6a;
    CHECK(zapisz_plik_od_nowa(path,reinterpret_cast<const char*>(later.data()),later.size()));
    Obraz after{};CHECK(tabela.pobierz(1,generation,after));CHECK(!memcmp(&first,&after,sizeof first));
    CHECK(usun_twor(path));CHECK(tabela.pobierz(1,generation,after));CHECK(!memcmp(&first,&after,sizeof first));
    CHECK(bws_uruchom_program_z_pliku(bad_path,3,rights,false));
    Obraz copy{};CHECK(tabela.pobierz(2,scheduler_generacja_procesu(2),copy));
    CHECK(copy.algorytm==first.algorytm&&copy.rozmiar==first.rozmiar&&!memcmp(copy.sha256,first.sha256,32));
    CHECK(bws_uruchom_program_z_pliku(copy_path,3,rights,false));
    Obraz moved{};CHECK(tabela.pobierz(3,scheduler_generacja_procesu(3),moved));
    CHECK(moved.algorytm==first.algorytm&&moved.rozmiar==first.rozmiar&&!memcmp(moved.sha256,first.sha256,32));
    release_process(3);
    release_process(2);release_process(1);CHECK(!tabela.pobierz(1,generation,after));clean();
    // Source header is valid; changing padding must produce a different digest.
    auto modified=bytes;modified[2048]^=0x5a;
    CHECK(zapisz_plik_od_nowa(path,reinterpret_cast<const char*>(modified.data()),modified.size()));psf_allocations=allocations;
    CHECK(bws_uruchom_program_z_pliku(path,3,rights,false));
    CHECK(!tabela.pobierz(1,generation,after));
    CHECK(tabela.pobierz(1,scheduler_generacja_procesu(1),after));CHECK(memcmp(first.sha256,after.sha256,32));
    release_process(1);clean();
    fail_identity_hash=true;
    CHECK(bws_uruchom_program_z_pliku(path,3,rights,false));
    CHECK(tabela.pobierz(1,scheduler_generacja_procesu(1),after));CHECK(after.stan==BLAD_SKROTU&&after.algorytm==BRAK_ALGORYTMU);
    for(auto byte:after.sha256)CHECK(byte==0);
    CHECK(tablica_procesow[1].uprawnienia==rights);fail_identity_hash=false;release_process(1);clean();
    CHECK(zapisz_plik_od_nowa(path,reinterpret_cast<const char*>(bytes.data()),bytes.size()));psf_allocations=allocations;
    std::printf("PASS: BUR v%u identity from private snapshot, file replacement during mapping, full digest, copy, padding, generation cleanup, optional hash failure without admission change\n",format);
}
int main(int argc, char** argv) {
    CHECK(argc == 2 || argc == 3); std::ifstream file(argv[1], std::ios::binary);
    executable.assign(std::istreambuf_iterator<char>(file), {}); CHECK(executable.size() >= sizeof(header));
    std::memcpy(&header, executable.data(), sizeof(header));
    CHECK(executable.size() < 512 * 1024); CHECK(!bur_blad_naglowka(header, executable.size()));
    std::vector<uint8_t> ram(16 * 1024 * 1024); inicjalizuj_psf(ram.data(), ram.size());
    CHECK(psf_czy_gotowy()); for (const char* dir : KATALOGI_SYSTEMOWE) CHECK(zapewnij_katalog_startowy(dir));
    plant_sentinels();
    psf_allocations = allocations; // persistent production PSF cache
    // Same final bytes and verbatim boot installation call; .cebula is a PSF
    // directory, not an archive with a second executable hidden in it.
    CHECK(boot_install(executable.data(), executable.data() + executable.size()));
    CHECK(rozmiar_pliku(path) == executable.size());
    std::vector<uint8_t> installed(executable.size()); uint32_t read = 0;
    CHECK(czytaj_fragment_pliku(path, 0, reinterpret_cast<char*>(installed.data()), installed.size(), &read));
    CHECK(read == installed.size()); CHECK(installed == executable);
    PakietManifest manifest{}; CHECK(pakiet_wczytaj_manifest(path, &manifest));
    CHECK(manifest.poziom_zaufania == 3); CHECK(manifest.uprawnienia == rights);
    CHECK(!std::strcmp(manifest.plik_startowy, "test_dzwieku.bur"));
    install_repair_isolation();
    ++scenarios;
    BurObrazPliku a{}, b{};
    CHECK(bsp_wczytaj_obraz_bur(path, &a, BUR_MAKS_ROZMIAR_PLIKU, bur_blad_naglowka));
    CHECK(bsp_wczytaj_obraz_bur(path, &b, BUR_MAKS_ROZMIAR_PLIKU, bur_blad_naglowka));
    CHECK(a.dane != b.dane); CHECK(a.rozmiar == executable.size());
    CHECK(!std::memcmp(a.dane, executable.data(), executable.size())); kfree(a.dane); kfree(b.dane);
    ++scenarios;
    check_signature_before_mapping = true;
    loader_ustaw_podpis_wymagany(true);
    for (auto rejected : {PodpisPaczkiWynik::BrakPliku, PodpisPaczkiWynik::Niezgodnosc,
                          PodpisPaczkiWynik::ZlyRozmiar, PodpisPaczkiWynik::BrakSrodowiska}) {
        signature_result = rejected;
        const auto before = signature_calls;
        CHECK(!bws_uruchom_program_z_pliku(path, 3, rights, false));
        CHECK(signature_calls == before + 1);
        clean();
    }
    signature_result = PodpisPaczkiWynik::Ok;
    check_signature_before_mapping = false;
    const auto verified_before = signature_calls;
    mapping();
    CHECK(signature_calls == verified_before + 2);
#ifdef TEST_BRAK_HOOKA_ZNISZCZENIA
    loader_ustaw_podpis_wymagany(false);
    brak_hooka_scenariusz();
    std::printf("Test loader (wariant brak hooka): %u scenarios, %u checks PASS; ASan+UBSan\n", scenarios, checks);
    return 0;
#endif
    d1_reprodukcja();
    own_fix_scenariusze();
    retencja_zwalnia_domene();
    loader_ustaw_podpis_wymagany(false);
    ++scenarios;
    void* root = UtworzPrzestrzenAdresowaProcesu(); UstawPrzestrzenAdresowa(root);
    const auto va = reinterpret_cast<void*>(RING3_DEFAULT_TEXT_VA);
    // Faza 4C-S2: U+X wylacznie dla zapieczetowanej ramki strefy kodu (zwykla ramka i ramka w INICJALIZACJA odrzucone).
    void* zwykla = ZaalokujRamke();
    CHECK(!VmmMapujNowaStroneProcesu(va, zwykla, false, true));
    ZwolnijRamke(zwykla);
    void* physical = VmmZaalokujRamkeKodu();
    CHECK(!VmmMapujNowaStroneProcesu(va, physical, false, true));
    CHECK(VmmZapieczetujRamkeKodu(physical));
    vmm_zainicjalizowany = false; CHECK(!VmmMapujNowaStroneProcesu(va, physical, false, true));
    vmm_zainicjalizowany = true;
    CHECK(!VmmMapujNowaStroneProcesu(va, nullptr, false, true));
    CHECK(!VmmMapujNowaStroneProcesu(reinterpret_cast<void*>(RING3_BASE - 4096), physical, false, true));
    CHECK(!VmmMapujNowaStroneProcesu(reinterpret_cast<void*>(RING3_BASE + 1), physical, false, true));
    CHECK(!VmmMapujNowaStroneProcesu(va, static_cast<uint8_t*>(physical) + 1, false, true));
    CHECK(!VmmMapujNowaStroneProcesu(reinterpret_cast<void*>(0xffff800000000000ULL), physical, false, true));
    CHECK(!VmmMapujNowaStroneProcesu(reinterpret_cast<void*>(0x0000800000000000ULL), physical, false, true));
    UstawPrzestrzenAdresowa(nullptr); CHECK(!VmmMapujNowaStroneProcesu(va, physical, false, true));
    UstawPrzestrzenAdresowa(root);
    CHECK(!VmmMapujNowaStroneProcesu(va, physical, true, true));
    CHECK(!VmmMapujStroneBurV2WPrzestrzeni(root, va, physical, PTE_WRITE));
    CHECK(!VmmMapujStroneBurV2WPrzestrzeni(root, va, physical, PTE_USER));
    nx_aktywny = false;
    CHECK(!VmmMapujNowaStroneProcesu(va, physical, true, false));
    CHECK(!VmmMapujStroneBurV2WPrzestrzeni(root, va, physical, PTE_NX));
    nx_aktywny = true;
    CHECK(VmmMapujNowaStroneProcesu(va, physical, false, true));
    CHECK(!VmmMapujNowaStroneProcesu(va, physical, true, true)); // preserve existing USER mapping
    CHECK(!(spaces.at(root).at(RING3_DEFAULT_TEXT_VA).flags & FLAGA_ZAPIS));
    UstawPrzestrzenAdresowa(&original_root); ZniszczPrzestrzenAdresowaProcesu(root); clean();
    // A valid larger image demonstrates removal of the obsolete 512 KiB
    // scratch buffer limit without changing the documented 128 MiB ABI.
    ++scenarios; auto large = executable; large.resize(659456, 0);
    auto large_header = header; large_header.dane_rozmiar = std::max<uint64_t>(header.dane_rozmiar, 0x90000);
    std::memcpy(large.data(), &large_header, sizeof(large_header));
    CHECK(zapisz_plik_od_nowa(bad_path, reinterpret_cast<const char*>(large.data()), large.size()));
    CHECK(bsp_wczytaj_obraz_bur(bad_path, &a, BUR_MAKS_ROZMIAR_PLIKU, bur_blad_naglowka));
    CHECK(a.rozmiar == large.size()); kfree(a.dane);
    CHECK(bws_uruchom_program_z_pliku(bad_path, 3, rights, false));
    CHECK(tablica_procesow[1].stan == PROCES_GOTOWY);
    release_process(1); clean();
    // Oversized inode: validate size before image allocation; retain prefix
    // for diagnostics. No 128 MiB host allocation is needed for this case.
    ++scenarios; auto* inode = pobierz_wezel(rozwiaz_sciezke(bad_path, nullptr, false));
    auto old_size = inode->rozmiar_w_bajtach; inode->rozmiar_w_bajtach = BUR_MAKS_ROZMIAR_PLIKU + 1;
    logs.clear(); const size_t calls = allocation_calls;
    CHECK(!bws_uruchom_program_z_pliku(bad_path, 3, rights, false));
    CHECK(allocation_calls == calls); CHECK(logs.size() == 1);
    CHECK(logs[0].find("file=134217729") != std::string::npos);
    CHECK(logs[0].find("file-size-exceeds-maximum") != std::string::npos);
    inode->rozmiar_w_bajtach = old_size; clean();
    failure(std::vector<uint8_t>(executable.begin(), executable.begin() + 59), "truncated-header");
    mutate([](auto& n) { n.magia[0] = 'X'; }, "invalid-magic");
    mutate([](auto& n) { n.tekst_przesuniecie = UINT64_MAX & ~4095ULL; }, "text-file-offset-out-of-range");
    mutate([](auto& n) { n.tekst_rozmiar = UINT64_MAX; }, "text-size-out-of-range");
    mutate([](auto& n) { n.tekst_wirtualny = UINT64_MAX & ~4095ULL; }, "text-address-overflow-or-outside-user-image");
    mutate([](auto& n) { n.dane_przesuniecie = UINT64_MAX & ~4095ULL; }, "data-file-offset-out-of-range");
    mutate([](auto& n) { n.dane_rozmiar = UINT64_MAX & ~4095ULL; }, "data-size-out-of-range");
    mutate([](auto& n) { n.dane_wirtualny = UINT64_MAX & ~4095ULL; }, "data-address-overflow-or-outside-user-image");
    mutate([](auto& n) { n.dane_wirtualny = n.tekst_wirtualny; }, "segments-overlap-in-memory");
    mutate([](auto& n) { n.dane_przesuniecie = n.tekst_przesuniecie; }, "segments-overlap-in-file");
    mutate([](auto& n) { n.punkt_wejscia = n.tekst_wirtualny + n.tekst_rozmiar; }, "entry-outside-text");
    mutate([](auto& n) { n.dane_rozmiar = BUR_MAKS_BSS_ROZMIAR + 4096; n.dane_przesuniecie = executable.size(); }, "data-size-out-of-range");
    mutate([](auto& n) { n.tekst_wirtualny = 0xffff800000000000ULL; }, "text-address-overflow-or-outside-user-image");
    mutate([](auto& n) { n.tekst_wirtualny = RING3_BASE - 4096; }, "text-address-overflow-or-outside-user-image");
    mutate([](auto& n) { n.dane_wirtualny = RING3_HEAP_BASE; }, "data-address-overflow-or-outside-user-image");
    mutate([](auto& n) { n.dane_wirtualny = RING3_STACK_TOP - 4096; }, "data-address-overflow-or-outside-user-image");
    auto truncated = executable; truncated.resize(header.tekst_przesuniecie + header.tekst_rozmiar - 1);
    failure(truncated, "text-file-end-overflow-or-truncated");
    // Allocation/mapping failure rolls back and emits one bounded record.
    ++scenarios; fail_allocation = true; logs.clear();
    CHECK(!bws_uruchom_program_z_pliku(path, 3, rights, false)); fail_allocation = false;
    CHECK(logs.size() == 1); CHECK(logs[0].find("image-allocation-failed") != std::string::npos); clean();
    ++scenarios; frame_budget = 2; logs.clear();
    CHECK(!bws_uruchom_program_z_pliku(path, 3, rights, false)); frame_budget = -1;
    unsigned failures = 0; for (const auto& line : logs) if (line.find("[BUR FAIL]") == 0) ++failures;
    CHECK(failures == 1); clean();
    // Page-table allocation failures propagate from the actual checked VMM
    // wrapper. Both the uninstalled frame and already mapped pages are freed.
    const int text_pages = header.tekst_rozmiar / 4096;
    const int image_pages = (header.tekst_rozmiar + header.dane_rozmiar) / 4096;
    for (int budget : {0, 2, text_pages, image_pages}) {
        ++scenarios; map_budget = budget; logs.clear();
        CHECK(!bws_uruchom_program_z_pliku(path, 3, rights, false)); map_budget = -1;
        unsigned reports = 0;
        for (const auto& line : logs) if (line.find("[BUR FAIL]") == 0) ++reports;
        CHECK(reports == 1);
        const char* reason = budget < text_pages ? "kod-failed" :
            budget < image_pages ? "dane-failed" : "stos_uzytkownika-failed";
        CHECK(logs.back().find(reason) != std::string::npos); clean();
    }
    // Diagnostic output remains bounded even with damaged 64-bit fields.
    ++scenarios; BurObrazPliku corrupt{}; corrupt.naglowek.tekst_rozmiar = UINT64_MAX;
    corrupt.naglowek.dane_rozmiar = UINT64_MAX; corrupt.blad = "bad-header";
    char small[32]; bur_formatuj_blad(small, sizeof(small), "x\n'y", corrupt); CHECK(small[31] == 0);
    char full[640]; bur_formatuj_blad(full, sizeof(full), "x\n'y", corrupt);
    CHECK(std::strstr(full, "mapped=overflow")); CHECK(!std::strchr(full, '\n')); clean();
    // Faza 4C-D: rekord bledu obrazu BUR v2 ("BUR\x02") nie moze klamac "magic=bad" ani pokazywac pol v1
    // (regresja dla mylacego rekordu z odmowy ASLR przy braku entropii: text_off=0x70000001f).
    {
        ++scenarios; BurObrazPliku v2img{};
        static_assert(sizeof(v2img.naglowek) >= 48, "naglowek v1 obejmuje pola v2 0x00..0x2F");
        uint8_t raw[sizeof(v2img.naglowek)]{};
        const uint8_t pocz[16] = {'B','U','R',2, 2,0, 0xA0,0, 0x3E,0, 1,0, 0x1F,0,0,0};
        std::memcpy(raw, pocz, sizeof(pocz));
        raw[0x20] = 0x00; raw[0x21] = 0x10;              // tekst_przesuniecie = 0x1000
        raw[0x28] = 0x00; raw[0x29] = 0x20;              // tekst_rozmiar = 0x2000
        std::memcpy(&v2img.naglowek, raw, sizeof(raw));
        v2img.bajty_naglowka = sizeof(v2img.naglowek); v2img.rozmiar = 604624;
        v2img.blad = "bur-v2-secure-entropy-or-layout-unavailable";
        char rec[640]; bur_formatuj_blad(rec, sizeof(rec), "/menedzer_okien.bur", v2img);
        CHECK(std::strstr(rec, "magic=ok version=v2")); CHECK(!std::strstr(rec, "magic=bad"));
        CHECK(std::strstr(rec, "v2_flagi=0x1f")); CHECK(std::strstr(rec, "text_off=0x1000"));
        CHECK(std::strstr(rec, "text_size=8192"));
        CHECK(std::strstr(rec, "reason=bur-v2-secure-entropy-or-layout-unavailable"));
        char maly[24]; bur_formatuj_blad(maly, sizeof(maly), "/menedzer_okien.bur", v2img); CHECK(maly[23] == 0);
    }
    identity_scenarios(executable,1);
    if(argc==3) {
        std::ifstream v2file(argv[2],std::ios::binary);
        std::vector<uint8_t> v2((std::istreambuf_iterator<char>(v2file)),{});
        CHECK(bur_v2_waliduj_plik(v2.data(),v2.size(),ASLR_PIE_WINDOW_BASE)==BUR_V2_OK);
        NaglowekBurV2 n{};std::memcpy(&n,v2.data(),sizeof(n));
        CHECK(zapisz_plik_od_nowa(bad_path,reinterpret_cast<const char*>(v2.data()),v2.size()));
        psf_allocations=allocations;
        for(unsigned i=0;i<4;++i) {
            CHECK(bws_uruchom_program_z_pliku(bad_path,3,rights,false));
            const auto layout=uklady_procesow[1];CHECK(layout.wersja==2);
            const auto& pages=spaces.at(tablica_procesow[1].przestrzen_adresowa);
            CHECK(!(pages.at(layout.baza_obrazu+n.tekst_rva).flags & (PTE_WRITE|PTE_NX)));
            CHECK((pages.at(layout.canary).flags & (PTE_WRITE|PTE_NX))==PTE_NX);
            CHECK((pages.at(layout.baza_obrazu+n.dane_rva).flags & (PTE_WRITE|PTE_NX))==(PTE_WRITE|PTE_NX));
            CHECK(!pages.count(layout.stos_dol-4096));
            release_process(1);clean();
        }
        { auto w=blad_startu(4,2,bad_path);   // LOADER-OWN-FIX: BUR v2, wynik 4
          sprawdz_rekord_zatrzymany(w,RT::ETAP_CR3,true);sprzataj_retencje_testu();clean();
          std::printf("own-fix PASS BUR v2: wynik 4 -> rekord terminalny\n"); }
        secure_entropy=false;CHECK(!bws_uruchom_program_z_pliku(bad_path,3,rights,false));secure_entropy=true;clean();
        nx_aktywny=false;CHECK(!bws_uruchom_program_z_pliku(bad_path,3,rights,false));nx_aktywny=true;clean();
        const unsigned count=(n.tekst_rozmiar+n.rodata_rozmiar+n.dane_rozmiar_pamieci)/4096+1+n.domyślne_strony_stosu;
        for(unsigned budget=0;budget<count;++budget) {
            frame_budget=budget;CHECK(!bws_uruchom_program_z_pliku(bad_path,3,rights,false));frame_budget=-1;clean();
            map_budget=budget;CHECK(!bws_uruchom_program_z_pliku(bad_path,3,rights,false));map_budget=-1;clean();
        }
        identity_scenarios(v2,2);
        std::printf("BUR v2 production loader rollback: %u frame and mapping failure stages PASS; NX/entropy denial PASS\n",count);
    }
    check_sentinels();   // loader scenarios (bad_path rewrites, mutations) never touched unrelated files
    std::printf("Test dzwieku loader/package: %u scenarios, %u checks PASS; ASan+UBSan\n", scenarios, checks);
}
