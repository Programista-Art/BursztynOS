#include "diagnostyka_startu.h"
#include "diagnostyka_klatek_startu.h"
#include "ekran_powitalny_api.h"
#include "move_trace.h"
/*
 * Bursztyn OS - Skladacz Obrazu
 *
 * Prosty kompozytor warstw Ring 3.
 *
 * Kontrakt:
 *
 *   - tablica_warstw[pid] przechowuje najwyzej jedna warstwe procesu,
 *   - bufor warstwy ma format 32-bit 0x00RRGGBB,
 *   - tylko root desktop (z_order==0) miesza tagi 0x20/0x70 z tapeta,
 *   - wartosc DOKLADNIE 0x00000000 oznacza przezroczystosc,
 *   - grafika.cpp moze uzyc gornego bajtu jako technicznego znacznika,
 *     aby narysowac wizualnie czarny piksel; kompozytor usuwa ten znacznik
 *     przed zapisem do backbufferu,
 *   - nizszy z_order jest skladany wczesniej,
 *   - przy jednakowym z_order stabilnym tie-breakerem jest PID,
 *   - zegar kernela jest rysowany nad warstwami, a kursor przez
 *     grafika_zakoncz_skladanie() nad gotowa klatka.
 *
 * Bezpieczenstwo:
 *
 *   - rozmiary powierzchni sa sprawdzane przed mnozeniem/alokacja,
 *   - pojedyncza warstwa i laczna pamiec warstw maja limity,
 *   - rozmiar bufora jest sledzony osobno od metadanych warstwy,
 *     co pozwala wykryc uszkodzone szerokosc/wysokosc przed odczytem,
 *   - tworzenie nowej warstwy nie niszczy starej, jezeli kmalloc() zawiedzie,
 *   - clipping uzywa int64_t, wiec x + szerokosc / y + wysokosc nie powoduje
 *     signed-overflow dla skrajnych wspolrzednych int,
 *   - aktywna warstwa jest publikowana dopiero po pelnej inicjalizacji,
 *   - kompozytor ma lekki guard przeciw reentrantnemu skladaniu.
 *
 * Synchronizacja:
 *
 * Aktualne BWS serializuje operacje GUI zewnetrzna blokada ekranu.
 * pobierz_warstwe() zwraca surowy wskaznik, wiec pelne SMP-safe lifetime
 * wymagaloby zmiany API (refcount/snapshot/lock trzymany przez czytelnika).
 * Ten plik wzmacnia publikacje acquire/release, ale nie udaje, ze samo to
 * rozwiazuje przyszly wielordzeniowy lifetime powierzchni.
 */

#include "skladacz_obrazu.h"
#include "rozszerzenie_powierzchni.h"
#include <stddef.h>
/* Okna podrzedne (jadro/bws/okna_podrzedne.h): dzieci wlasciciela pozostaja nad nim i minimalizuja/przywracaja sie razem z nim. */
extern "C" size_t okna_podrzedne_dzieci(int wlasciciel, int* out, size_t cap) __attribute__((weak));
static constexpr size_t MAKS_DZIECI_OKNA = 4;
#ifndef BURSZTYN_DIAG_RESIZE_LATENCY
#define BURSZTYN_DIAG_RESIZE_LATENCY 0
#endif
#include "desktop_modeset.h"
#include "graphics_perf.h"
#include "graphics_copy.h"
#include "display_mode_policy.h"
#include "grafika.h"
#include "gui_runtime_diag.h"
#include "ekran.h"
#include "wm_dekoracje.h"
#include "kursor_prezentacja.h"
#include "kursor_diag.h"
#include "zegar_ui.h"
#include "bufory_grafiki.h"
#include "ekran_format.h"
#include "sterowniki/czas/hpet.h"
#include "sterowniki/dzwiek/hda_praca_odroczona.h"
#include "virtio_gpu.h"
#include "scheduler.h"

extern void wypisz_log(const char* tekst);
extern int grafika_pobierz_szerokosc();
extern int grafika_pobierz_wysokosc();
extern uint32_t* grafika_pobierz_wiersz_backbuffer(int y);
#include "heap.h"
#include "pamiec.h"

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

/* =========================================================================
 * 1. STALE I GLOBALNY STAN
 * ========================================================================= */

namespace {

constexpr int MAKS_WARSTW =
    16;

/*
 * Obecny heap kernela ma 16 MiB. Nie pozwalamy powierzchniom GUI zjesc
 * calej sterty, bo scheduler, loader, siec i system plikow rowniez
 * potrzebuja kmalloc().
 *
 * 12 MiB pozwala np. na kilka warstw 1024x768, pozostawiajac zapas
 * dla reszty jadra.
 *
 * Po przejsciu na dedykowany allocator powierzchni / wiekszy heap limit
 * powinien zostac przeniesiony do konfiguracji pamieci.
 */
constexpr uint64_t MAKS_PAMIEC_WARSTW =
    256ULL * 1024ULL * 1024ULL;

/*
 * Maksymalnie 8 MiB na pojedyncza powierzchnie.
 * 1920x1080x4 = 8 294 400 B, czyli nadal miesci sie w tym limicie.
 */
constexpr uint64_t MAKS_PAMIEC_JEDNEJ_WARSTWY =
    64ULL * 1024ULL * 1024ULL;

/*
 * Absolutny bezpiecznik metadanych. Faktyczny rozmiar warstwy jest dodatkowo
 * ograniczony do aktualnego rozmiaru ekranu.
 */
constexpr int MAKS_WYMIAR_WARSTWY =
    8192;

/*
 * Warstwy z absurdalnym z_order sa odrzucane.
 * To nie jest jeszcze pelny model focus/raise-to-front - ten powinien byc
 * zarzadzany przez menedzer okien/kernel, nie dowolna aplikacje.
 */
constexpr int MIN_Z_ORDER =
    -32768;

constexpr int MAX_Z_ORDER =
    32767;

/*
 * Dokladna liczba bajtow zaalokowana dla danego PID.
 *
 * Nie wyliczamy jej przy zwalnianiu z warstwa.szerokosc/wysokosc, bo
 * uszkodzone metadane moglyby doprowadzic do blednego accounting albo OOB.
 */
uint64_t rozmiar_alokacji_warstwy[
    MAKS_WARSTW
] = {};

bool widocznosc_warstwy[MAKS_WARSTW] = {};
// Registration permits drawing; only an explicit completed frame permits composition.
bool klatka_gotowa[MAKS_WARSTW] = {};
#if BURSZTYN_DIAG_RESIZE_LATENCY
static uint64_t g_rl_geom_us[MAKS_WARSTW];   // chwila zastosowania nowej geometrii w jadrze (BWS 61)
static uint64_t g_rl_pub_us;                 // chwila publikacji nowej klatki przez aplikacje (0 = brak oczekujacej)
static int g_rl_pub_pid=-1;
#endif
// Po zmianie rozmiaru zywego okna: warstwa niesie skopiowana, ostatnio opublikowana
// tresc, wiec jest skladana, zanim aplikacja opublikuje klatke w nowym rozmiarze.
bool tresc_zachowana[MAKS_WARSTW] = {};
bool g_zachowaj_tresc_przy_zmianie = false;
uint32_t generacja_okna[MAKS_WARSTW] = {};
uint32_t stan_okna[MAKS_WARSTW] = {};
char tytul_okna[MAKS_WARSTW][48] = {};
struct TitleCoverage {uint16_t width{},height{};uint32_t capacity{};uint8_t* alpha{};};
// GUI coverage textures, never font data/parser objects. At most 64 KiB/layer.
static TitleCoverage title_coverage[MAKS_WARSTW];

/*
 * Steady-state budzet powierzchni.
 * Atomiki przygotowuja accounting pod przyszle wielordzeniowe wywolania.
 */
uint64_t zajete_bajty_warstw =
    0;

struct SystemOverlayState {
    bool otwarty;
    int pid;
    GuiDirtyRect rect;
};
SystemOverlayState system_overlay = {false, -1, {0, 0, 0, 0}};
// Pasek zadan: osobna powierzchnia (warstwa WM, prostokat paska) + okna "nad paskiem".
SystemOverlayState taskbar_overlay = {false, -1, {0, 0, 0, 0}};
bool nad_paskiem_flaga[MAKS_WARSTW] = {};
struct ApplicationPopupState {
    bool otwarty;
    int pid;
    uint32_t generacja;
    GuiDirtyRect rect;
    uint32_t* tlo;
    uint64_t piksele;
    bool bez_wejscia;
};
ApplicationPopupState application_popup = {
    false, -1, 0, {0, 0, 0, 0}, nullptr, 0, false};
// Osobna powierzchnia wizualna z tego samego mechanizmu popupów; bez przejmowania wejścia.
ApplicationPopupState visual_popup = {false, -1, 0, {0,0,0,0}, nullptr, 0, true};


struct DragOverlayState { bool aktywny; int pid; int x; int y; };
struct PendingDragOverlay {
    bool pending;
    bool aktywny;
    int pid;
    int x;
    int y;
};
DragOverlayState drag_overlay = {false, -1, 0, 0};
PendingDragOverlay pending_drag_overlay = {};
constexpr int DRAG_OVERLAY_W = 34;
constexpr int DRAG_OVERLAY_H = 22;
constexpr int DRAG_OVERLAY_DX = 12;
constexpr int DRAG_OVERLAY_DY = 12;

/*
 * Guard chroni przed zagniezdzonym / rownoleglym rozpoczeciem skladania
 * tej samej klatki. Nie jest zamiennikiem lifetime-locka dla warstw.
 */
bool skladanie_w_toku =
    false;
GuiDirtyRect dirty_rects[SKLADACZ_MAKS_DIRTY_RECT] = {};
uint32_t dirty_count = 0;
KursorLatest cursor_latest;
bool& cursor_pending=cursor_latest.pending;
int& cursor_new_x=cursor_latest.x;
int& cursor_new_y=cursor_latest.y;
struct PendingGeometry { bool pending; int x,y,old_x,old_y,width,height; };
PendingGeometry pending_geometry[MAKS_WARSTW]{};
uint64_t drag_moves_received=0,drag_moves_coalesced=0,drag_frames_presented=0;
uint64_t dirty_area_drag=0,cursor_fast_present_count=0;
uint64_t mouse_reports=0,mouse_moves=0;
bool drag_frame_waiting=false;
uint64_t dirty_generation = 1;
uint64_t scene_committed_generation = 0;
uint64_t nastepna_klatka_ns = 0;
constexpr uint32_t MIN_ODSWIEZANIE_HZ = 60;
constexpr uint32_t MAX_ODSWIEZANIE_HZ = 240;
constexpr uint64_t DOMYSLNY_ODSTEP_KLATKI_NS = 16666667ULL;
uint64_t odstep_klatki_ns = DOMYSLNY_ODSTEP_KLATKI_NS;
uint64_t licznik_dirty=0,licznik_klatek=0,licznik_full=0,licznik_region=0;
uint64_t suma_compose_us=0,maks_compose_us=0,suma_present_us=0,maks_present_us=0;
uint64_t suma_dirty_px=0,suma_rect=0,maks_dirty_px=0;
[[maybe_unused]] uint64_t perf_deadline_ns=0,gui_perf_deadline_ns=0,perf_stare_irq=0,perf_stare_ctx=0,perf_stare_klatki=0,perf_stare_dirty=0;
[[maybe_unused]] uint64_t perf_stare_full=0,perf_stare_region=0,perf_stare_px=0,perf_stare_rect=0;

struct LayerRenderInfo { uint32_t* buffer; int x,y,width,height,z,pid; uint64_t pixels; };
struct DeferredBuffer { uint32_t* buffer; uint64_t bytes; };
DeferredBuffer deferred[SKLADACZ_MAKS_DIRTY_RECT] = {};
uint32_t deferred_count=0;
uint32_t render_readers=0;

#ifdef BURSZTYN_COMPOSITOR_HOST_TEST
uint64_t irq_off(){return 0;}
void irq_restore(uint64_t){}
#else
uint64_t irq_off(){uint64_t f;asm volatile("pushfq; popq %0; cli":"=r"(f)::"memory","cc");return f;}
void irq_restore(uint64_t f){if(f&(1ULL<<9))asm volatile("sti":::"memory");}
#endif

void apply_pending_geometry(int only_pid){
    for(int pid=1;pid<MAKS_WARSTW;++pid){if(only_pid>0&&pid!=only_pid)continue;
        PendingGeometry p{};uint64_t f=irq_off();if(pending_geometry[pid].pending){p=pending_geometry[pid];pending_geometry[pid].pending=false;}irq_restore(f);if(!p.pending)continue;
        warstwa_obrazu* w=pobierz_warstwe(pid);if(!w)continue;w->x=p.x;w->y=p.y;
        skladacz_obrazu_oznacz_dirty_rect(p.old_x,p.old_y,p.width,p.height);skladacz_obrazu_oznacz_dirty_rect(p.x,p.y,p.width,p.height);
        drag_frame_waiting=true;
        dirty_area_drag+=static_cast<uint64_t>(p.width)*static_cast<uint64_t>(p.height)*2U;
    }
}

bool ma_pending_geometry(){
    uint64_t f=irq_off();bool wynik=false;
    for(int pid=1;pid<MAKS_WARSTW;++pid)if(pending_geometry[pid].pending){wynik=true;break;}
    irq_restore(f);return wynik;
}

bool ma_pending_drag_overlay() {
    uint64_t f = irq_off();
    const bool wynik = pending_drag_overlay.pending;
    irq_restore(f);
    return wynik;
}

GuiDirtyRect drag_rect(const DragOverlayState& stan) {
    return {stan.x + DRAG_OVERLAY_DX, stan.y + DRAG_OVERLAY_DY,
            DRAG_OVERLAY_W, DRAG_OVERLAY_H};
}

void apply_pending_drag_overlay() {
    PendingDragOverlay pending{};
    uint64_t f = irq_off();
    if (pending_drag_overlay.pending) {
        pending = pending_drag_overlay;
        pending_drag_overlay.pending = false;
    }
    irq_restore(f);
    if (!pending.pending) return;
    const DragOverlayState stary = drag_overlay;
    drag_overlay = {pending.aktywny, pending.pid, pending.x, pending.y};
    if (stary.aktywny) {
        const GuiDirtyRect r = drag_rect(stary);
        skladacz_obrazu_oznacz_dirty_rect(r.x, r.y, r.width, r.height);
    }
    if (drag_overlay.aktywny) {
        const GuiDirtyRect r = drag_rect(drag_overlay);
        skladacz_obrazu_oznacz_dirty_rect(r.x, r.y, r.width, r.height);
    }
    drag_frame_waiting = true;
}

bool rect_clip(GuiDirtyRect* r,int sw,int sh){
    if(!r||r->width<=0||r->height<=0||sw<=0||sh<=0)return false;
    int64_t x0=r->x,y0=r->y,x1=x0+r->width,y1=y0+r->height;
    if(x0<0)x0=0;
    if(y0<0)y0=0;
    if(x1>sw)x1=sw;
    if(y1>sh)y1=sh;
    if(x0>=x1||y0>=y1)return false;
    r->x=(int)x0;r->y=(int)y0;r->width=(int)(x1-x0);r->height=(int)(y1-y0);return true;
}
uint64_t rect_area(const GuiDirtyRect&r){return(uint64_t)(uint32_t)r.width*(uint32_t)r.height;}
bool rect_przecina(const GuiDirtyRect&a,const GuiDirtyRect&b){
    return a.width>0&&a.height>0&&b.width>0&&b.height>0&&
        a.x<b.x+b.width&&b.x<a.x+a.width&&
        a.y<b.y+b.height&&b.y<a.y+a.height;
}
GuiDirtyRect rect_union(const GuiDirtyRect&a,const GuiDirtyRect&b){
    int x0=a.x<b.x?a.x:b.x,y0=a.y<b.y?a.y:b.y;
    int x1=a.x+a.width>b.x+b.width?a.x+a.width:b.x+b.width;
    int y1=a.y+a.height>b.y+b.height?a.y+a.height:b.y+b.height;
    return{x0,y0,x1-x0,y1-y0};
}
bool rect_merge_ok(const GuiDirtyRect&a,const GuiDirtyRect&b){
    GuiDirtyRect u=rect_union(a,b);uint64_t ua=rect_area(u),sum=rect_area(a)+rect_area(b);
    bool touch_or_overlap=(a.x<b.x+b.width&&b.x<a.x+a.width&&a.y<=b.y+b.height&&b.y<=a.y+a.height)||
                          (a.y<b.y+b.height&&b.y<a.y+a.height&&a.x<=b.x+b.width&&b.x<=a.x+a.width);
    return touch_or_overlap||ua<=sum+sum/2;
}
uint32_t coalesce_present_rects(GuiDirtyRect* rects,uint32_t count){
    if(!rects||count<2)return count;
    /*
     * BWS57 keeps exact dirty regions while the scene is composed. The GPU
     * present path has a different cost model: a small gap between two
     * already-correct backbuffer regions is cheaper to transfer once than to
     * submit as two VirtIO requests. Never change the compose list itself,
     * because its regions are also used for wallpaper/layer reconstruction.
     */
    bool merged=false;
    do {
        merged=false;
        for(uint32_t i=0;i<count&&!merged;++i) {
            for(uint32_t j=i+1;j<count;++j) {
                if(!rect_merge_ok(rects[i],rects[j]))continue;
                rects[i]=rect_union(rects[i],rects[j]);
                rects[j]=rects[--count];
                merged=true;
                break;
            }
        }
    } while(merged);
    return count;
}

#ifndef BURSZTYN_DEBUG_PERF
#define BURSZTYN_DEBUG_PERF 0
#endif
#ifndef BURSZTYN_DEBUG_GUI_LAYERS
#define BURSZTYN_DEBUG_GUI_LAYERS 0
#endif
#ifndef BURSZTYN_DEBUG_GUI_PERF
#define BURSZTYN_DEBUG_GUI_PERF 0
#endif
#if defined(BURSZTYNDIAGGEOMTRACE) && !defined(BURSZTYN_DIAG_GEOM_TRACE)
#define BURSZTYN_DIAG_GEOM_TRACE BURSZTYNDIAGGEOMTRACE
#endif
#ifndef BURSZTYN_DIAG_GEOM_TRACE
#define BURSZTYN_DIAG_GEOM_TRACE 0
#endif

#if BURSZTYN_DEBUG_GUI_PERF
uint64_t cursor_reoverlay_after_dirty=0;
#endif

[[maybe_unused]] static void perf_num(char* b,size_t cap,size_t* n,uint64_t v){char t[24];size_t m=0;do{t[m++]=static_cast<char>('0'+v%10);v/=10;}while(v&&m<sizeof(t));while(m&&*n+1<cap)b[(*n)++]=t[--m];b[*n]='\0';}
static void perf_txt(char*b,size_t cap,size_t*n,const char*s){while(s&&*s&&*n+1<cap)b[(*n)++]=*s++;b[*n]='\0';}
[[maybe_unused]] static void perf_hex(char* b, size_t cap, size_t* n, uint64_t v) {
    perf_txt(b, cap, n, "0x");
    static constexpr char HEX[] = "0123456789ABCDEF";
    bool leading = true;
    for (int i = 15; i >= 0; --i) {
        uint8_t d = (v >> (i * 4)) & 0xFU;
        if (d != 0 || !leading || i == 0) {
            leading = false;
            char s[2] = {HEX[d], '\0'};
            perf_txt(b, cap, n, s);
        }
    }
}
void perf_log(uint64_t teraz){
#if BURSZTYN_DEBUG_PERF
    if(perf_deadline_ns==0){perf_deadline_ns=teraz+5000000000ULL;return;}
    if(teraz<perf_deadline_ns) return;
    perf_deadline_ns=teraz+5000000000ULL;
    uint64_t irq=scheduler_liczba_irq_timera(),ctx=scheduler_liczba_przelaczen();
    uint64_t fr=licznik_klatek,dr=licznik_dirty,delta_fr=fr-perf_stare_klatki;
    uint64_t dp=suma_dirty_px,rc=suma_rect,screen=(uint64_t)grafika_pobierz_szerokosc()*grafika_pobierz_wysokosc();
    char b[384]={};size_t n=0;perf_txt(b,sizeof(b),&n,"[PERF] sched=");perf_num(b,sizeof(b),&n,(irq-perf_stare_irq)/5);perf_txt(b,sizeof(b),&n,"/s ctx=");perf_num(b,sizeof(b),&n,(ctx-perf_stare_ctx)/5);perf_txt(b,sizeof(b),&n,"/s frames=");perf_num(b,sizeof(b),&n,delta_fr/5);perf_txt(b,sizeof(b),&n,"/s dirty_req=");perf_num(b,sizeof(b),&n,(dr-perf_stare_dirty)/5);perf_txt(b,sizeof(b),&n,"/s avg_rects=");perf_num(b,sizeof(b),&n,delta_fr?rc/delta_fr:0);perf_txt(b,sizeof(b),&n," avg_dirty_px=");perf_num(b,sizeof(b),&n,delta_fr?dp/delta_fr:0);perf_txt(b,sizeof(b),&n," avg_dirty_pct=");perf_num(b,sizeof(b),&n,screen&&delta_fr?(dp*100)/(screen*delta_fr):0);perf_txt(b,sizeof(b),&n," max_dirty_pct=");perf_num(b,sizeof(b),&n,screen?(maks_dirty_px*100)/screen:0);perf_txt(b,sizeof(b),&n," compose_avg_us=");perf_num(b,sizeof(b),&n,delta_fr?suma_compose_us/delta_fr:0);perf_txt(b,sizeof(b),&n," compose_max_us=");perf_num(b,sizeof(b),&n,maks_compose_us);perf_txt(b,sizeof(b),&n," present_avg_us=");perf_num(b,sizeof(b),&n,delta_fr?suma_present_us/delta_fr:0);perf_txt(b,sizeof(b),&n," present_max_us=");perf_num(b,sizeof(b),&n,maks_present_us);perf_txt(b,sizeof(b),&n," full=");perf_num(b,sizeof(b),&n,(licznik_full-perf_stare_full)/5);perf_txt(b,sizeof(b),&n,"/s regions=");perf_num(b,sizeof(b),&n,(licznik_region-perf_stare_region)/5);perf_txt(b,sizeof(b),&n,"/s");wypisz_log(b);
    perf_stare_irq=irq;perf_stare_ctx=ctx;perf_stare_klatki=fr;perf_stare_dirty=dr;perf_stare_full=licznik_full;perf_stare_region=licznik_region;perf_stare_px=dp;perf_stare_rect=rc;suma_compose_us=0;maks_compose_us=0;suma_present_us=0;maks_present_us=0;suma_dirty_px=0;suma_rect=0;maks_dirty_px=0;
#else
    (void)teraz;
#endif
#if BURSZTYN_DEBUG_GUI_PERF
    if(gui_perf_deadline_ns==0){gui_perf_deadline_ns=teraz+5000000000ULL;return;}
    if(teraz<gui_perf_deadline_ns)return;
    gui_perf_deadline_ns=teraz+5000000000ULL;
    char g[512]={};size_t gn=0;
    perf_txt(g,sizeof(g),&gn,"[GUI-PERF] mouse_reports=");perf_num(g,sizeof(g),&gn,mouse_reports);
    perf_txt(g,sizeof(g),&gn," mouse_moves=");perf_num(g,sizeof(g),&gn,mouse_moves);
    perf_txt(g,sizeof(g),&gn," drag_moves_received=");perf_num(g,sizeof(g),&gn,drag_moves_received);
    perf_txt(g,sizeof(g),&gn," drag_moves_coalesced=");perf_num(g,sizeof(g),&gn,drag_moves_coalesced);
    perf_txt(g,sizeof(g),&gn," drag_frames_presented=");perf_num(g,sizeof(g),&gn,drag_frames_presented);
    perf_txt(g,sizeof(g),&gn," dirty_area_drag=");perf_num(g,sizeof(g),&gn,dirty_area_drag);
    perf_txt(g,sizeof(g),&gn," full_compose_count=");perf_num(g,sizeof(g),&gn,licznik_full);
    perf_txt(g,sizeof(g),&gn," partial_compose_count=");perf_num(g,sizeof(g),&gn,licznik_region);
    perf_txt(g,sizeof(g),&gn," cursor_fast_present_count=");perf_num(g,sizeof(g),&gn,cursor_fast_present_count);
    perf_txt(g,sizeof(g),&gn," cursor_reoverlay_after_dirty=");perf_num(g,sizeof(g),&gn,cursor_reoverlay_after_dirty);
    wypisz_log(g);
#endif
}

bool pid_poprawny(
    int pid
) {
    return
        pid >= 0 &&
        pid < MAKS_WARSTW;
}

bool z_order_poprawny(
    int z_order
) {
    return
        z_order >= MIN_Z_ORDER &&
        z_order <= MAX_Z_ORDER;
}

bool oblicz_rozmiar_powierzchni(
    int szer,
    int wys,
    uint64_t* liczba_pikseli,
    uint64_t* liczba_bajtow
) {
    if (!liczba_pikseli ||
        !liczba_bajtow) {

        return false;
    }

    if (szer <= 0 ||
        wys <= 0 ||
        szer > MAKS_WYMIAR_WARSTWY ||
        wys > MAKS_WYMIAR_WARSTWY) {

        return false;
    }

    const uint64_t w =
        static_cast<uint64_t>(
            static_cast<uint32_t>(
                szer
            )
        );

    const uint64_t h =
        static_cast<uint64_t>(
            static_cast<uint32_t>(
                wys
            )
        );

    if (w >
        UINT64_MAX / h) {

        return false;
    }

    const uint64_t piksele =
        w * h;

    if (piksele >
        UINT64_MAX /
            sizeof(uint32_t)) {

        return false;
    }

    const uint64_t bajty =
        piksele *
        sizeof(uint32_t);

    if (bajty >
            static_cast<uint64_t>(
                SIZE_MAX) ||
        bajty >
            MAKS_PAMIEC_JEDNEJ_WARSTWY) {

        return false;
    }

    *liczba_pikseli =
        piksele;

    *liczba_bajtow =
        bajty;

    return true;
}

bool wymiary_mieszcza_sie_na_ekranie(
    int szer,
    int wys
);

/* =========================================================================
 * 2. ACCOUNTING PAMIECI WARSTW
 * ========================================================================= */

bool zarezerwuj_dodatkowe_bajty(
    uint64_t delta
) {
    if (delta == 0) {
        return true;
    }

    uint64_t stare =
        __atomic_load_n(
            &zajete_bajty_warstw,
            __ATOMIC_RELAXED
        );

    for (;;) {
        if (stare >
            MAKS_PAMIEC_WARSTW) {

            return false;
        }

        if (delta >
            MAKS_PAMIEC_WARSTW -
                stare) {

            return false;
        }

        const uint64_t nowe =
            stare + delta;

        if (__atomic_compare_exchange_n(
                &zajete_bajty_warstw,
                &stare,
                nowe,
                false,
                __ATOMIC_ACQ_REL,
                __ATOMIC_RELAXED)) {

            return true;
        }

        /*
         * Przy nieudanym CAS "stare" zostaje uzupelnione aktualna wartoscia.
         */
    }
}

void oddaj_bajty(
    uint64_t bajty
) {
    if (bajty == 0) {
        return;
    }

    const uint64_t stare =
        __atomic_fetch_sub(
            &zajete_bajty_warstw,
            bajty,
            __ATOMIC_ACQ_REL
        );

    /*
     * Fail-safe accounting. Przy logicznym underflow nie zostawiamy
     * ogromnej wartosci UINT64_MAX, ktora zablokowalaby wszystkie
     * przyszle warstwy.
     *
     * Nie zwalnia to ani nie naprawia pamieci; jedynie ogranicza skutki
     * uszkodzenia licznika.
     */
    if (stare < bajty) {
        __atomic_store_n(
            &zajete_bajty_warstw,
            0ULL,
            __ATOMIC_RELEASE
        );
    }
}

void zwolnij_lub_odrocz(uint32_t* buffer,uint64_t bytes){
    if(!buffer)return;
    uint64_t f=irq_off();
    if(render_readers&&deferred_count<SKLADACZ_MAKS_DIRTY_RECT)deferred[deferred_count++]={buffer,bytes};
    else { irq_restore(f);bufor_grafiki_zwolnij(buffer);oddaj_bajty(bytes);return; }
    irq_restore(f);
}

void oproznij_odroczone(){
    DeferredBuffer local[SKLADACZ_MAKS_DIRTY_RECT];uint32_t n=0;uint64_t f=irq_off();
    if(!render_readers){n=deferred_count;for(uint32_t i=0;i<n;++i)local[i]=deferred[i];deferred_count=0;}
    irq_restore(f);for(uint32_t i=0;i<n;++i){bufor_grafiki_zwolnij(local[i].buffer);oddaj_bajty(local[i].bytes);}
}

/* =========================================================================
 * 3. WALIDACJA METADANYCH WARSTWY
 * ========================================================================= */

bool warstwa_bufor_spojny(
    int indeks
) {
    if (!pid_poprawny(
            indeks)) {

        return false;
    }

    const warstwa_obrazu& w =
        tablica_warstw[indeks];

    if (!__atomic_load_n(
            &w.aktywna,
            __ATOMIC_ACQUIRE)) {

        return false;
    }

    if (!w.bufor_pikseli ||
        w.szerokosc <= 0 ||
        w.wysokosc <= 0) {

        return false;
    }

    uint64_t piksele = 0;
    uint64_t bajty = 0;

    if (!oblicz_rozmiar_powierzchni(
            w.szerokosc,
            w.wysokosc,
            &piksele,
            &bajty)) {

        return false;
    }

    (void)piksele;

    /*
     * Najwazniejsza kontrola OOB: metadane musza opisywac DOKLADNIE
     * rozmiar rzeczywistej alokacji tego slotu.
     */
    return
        bajty ==
        __atomic_load_n(
            &rozmiar_alokacji_warstwy[indeks],
            __ATOMIC_ACQUIRE
        );
}

bool warstwa_ma_spojny_bufor(int indeks) {
    return pid_poprawny(indeks) && widocznosc_warstwy[indeks] &&
           (klatka_gotowa[indeks] || tresc_zachowana[indeks]) && warstwa_bufor_spojny(indeks);
}

/* =========================================================================
 * 4. GUARD SKLADANIA
 * ========================================================================= */

static bool skladacz_wyciszony=false;
bool rozpocznij_guard_skladania() {
    return
        !__atomic_test_and_set(
            &skladanie_w_toku,
            __ATOMIC_ACQUIRE
        );
}

void zakoncz_guard_skladania() {
    __atomic_clear(
        &skladanie_w_toku,
        __ATOMIC_RELEASE
    );
}

class GuardSkladania {
public:
    GuardSkladania()
        : aktywny_(
              rozpocznij_guard_skladania()
          ) {
    }

    ~GuardSkladania() {
        if (aktywny_) {
            zakoncz_guard_skladania();
        }
    }

    bool aktywny() const {
        return aktywny_;
    }

    GuardSkladania(
        const GuardSkladania&
    ) = delete;

    GuardSkladania& operator=(
        const GuardSkladania&
    ) = delete;

private:
    bool aktywny_;
};

/* =========================================================================
 * 5. CLIPPING
 * ========================================================================= */

int64_t max_i64(
    int64_t a,
    int64_t b
) {
    return
        a > b
            ? a
            : b;
}

int64_t min_i64(
    int64_t a,
    int64_t b
) {
    return
        a < b
            ? a
            : b;
}

struct ProstokatWidoczny {
    int src_x;
    int src_y;

    int dst_x;
    int dst_y;

    int szer;
    int wys;
};

bool wyznacz_widoczny_fragment(
    const warstwa_obrazu& w,
    int ekran_szer,
    int ekran_wys,
    ProstokatWidoczny* wynik
) {
    if (!wynik ||
        ekran_szer <= 0 ||
        ekran_wys <= 0 ||
        w.szerokosc <= 0 ||
        w.wysokosc <= 0) {

        return false;
    }

    /*
     * int64_t eliminuje UB typu:
     *
     *   INT_MAX + szerokosc
     */
    const int64_t lewo =
        static_cast<int64_t>(
            w.x
        );

    const int64_t gora =
        static_cast<int64_t>(
            w.y
        );

    const int64_t prawo =
        lewo +
        static_cast<int64_t>(
            w.szerokosc
        );

    const int64_t dol =
        gora +
        static_cast<int64_t>(
            w.wysokosc
        );

    const int64_t clip_lewo =
        max_i64(
            lewo,
            0
        );

    const int64_t clip_gora =
        max_i64(
            gora,
            0
        );

    const int64_t clip_prawo =
        min_i64(
            prawo,
            static_cast<int64_t>(
                ekran_szer
            )
        );

    const int64_t clip_dol =
        min_i64(
            dol,
            static_cast<int64_t>(
                ekran_wys
            )
        );

    if (clip_lewo >=
            clip_prawo ||
        clip_gora >=
            clip_dol) {

        return false;
    }

    const int64_t src_x =
        clip_lewo -
        lewo;

    const int64_t src_y =
        clip_gora -
        gora;

    const int64_t szer =
        clip_prawo -
        clip_lewo;

    const int64_t wys =
        clip_dol -
        clip_gora;

    /*
     * Wszystkie wartosci sa ograniczone rozmiarem ekranu/warstwy, wiec
     * po poprzedniej walidacji bezpiecznie mieszcza sie w int.
     */
    wynik->src_x =
        static_cast<int>(
            src_x
        );

    wynik->src_y =
        static_cast<int>(
            src_y
        );

    wynik->dst_x =
        static_cast<int>(
            clip_lewo
        );

    wynik->dst_y =
        static_cast<int>(
            clip_gora
        );

    wynik->szer =
        static_cast<int>(
            szer
        );

    wynik->wys =
        static_cast<int>(
            wys
        );

    return
        wynik->szer > 0 &&
        wynik->wys > 0;
}

/* =========================================================================
 * 6. KOLEJNOSC Z
 * ========================================================================= */

bool warstwa_przed(
    int a,
    int b
) {
    if (!pid_poprawny(a)) {
        return false;
    }

    if (!pid_poprawny(b)) {
        return true;
    }

    const warstwa_obrazu& wa =
        tablica_warstw[a];

    const warstwa_obrazu& wb =
        tablica_warstw[b];

    if (wa.z_order <
        wb.z_order) {

        return true;
    }

    if (wa.z_order >
        wb.z_order) {

        return false;
    }

    /*
     * Stabilny tie-breaker.
     */
    return
        a < b;
}

} // namespace

/* =========================================================================
 * 7. GLOBALNA TABLICA WARSTW
 * ========================================================================= */

warstwa_obrazu tablica_warstw[
    16
] = {};

/* =========================================================================
 * 8. SUROWE API GRAFIKI
 * ========================================================================= */

/*
 * Operacje te omijaja przekierowanie PostawPiksel() do aktywnej warstwy.
 */
extern void grafika_rozpocznij_skladanie();
extern void grafika_odtworz_tlo_skladania();
extern void grafika_odtworz_tlo_regionu(int,int,int,int);
extern void grafika_zapisz_surowy_piksel(
    int x,
    int y,
    uint32_t kolor
);
extern void grafika_zakoncz_skladanie();
extern void grafika_zakoncz_skladanie_regionu(int,int,int,int);
extern void grafika_prezentuj_region(int,int,int,int);
extern void grafika_prezentuj_kursor();
extern void grafika_prezentuj_kursor_w(int,int);
extern bool grafika_czy_kursor_sprzetowy();
extern void grafika_prezentuj_scene_z_kursorem(const GuiDirtyRect*,uint32_t,int,int);
extern void grafika_pobierz_pozycje_kursora(int*,int*);
extern void grafika_pobierz_overlay_kursora(int*,int*,int*,int*,bool*);
extern void grafika_pobierz_region_kursora(int,int,int*,int*,int*,int*);
extern void grafika_zakoncz_scene();
extern "C" void grafika_naloz_okno_terminala_region(int x, int y,
                                                       int szer, int wys);

extern int grafika_pobierz_szerokosc();
extern int grafika_pobierz_wysokosc();

namespace {

bool wymiary_mieszcza_sie_na_ekranie(
    int szer,
    int wys
) {
    const int ekran_szer =
        grafika_pobierz_szerokosc();

    const int ekran_wys =
        grafika_pobierz_wysokosc();

    if (ekran_szer <= 0 ||
        ekran_wys <= 0) {

        return false;
    }

    /*
     * Okno moze byc wieksze od ekranu (uzytkownik rozciaga je poza krawedz, a
     * kompozytor przycina do framebuffera), ale nie dowolnie: do 2x wymiaru
     * ekranu na osi. Bufory warstw pochodza z dedykowanego allocatora grafiki
     * (64 MiB na slot), wiec 2x2 dla 2560x1440 (59 MiB) miesci sie w slocie;
     * calkowita pamiec warstw nadal ogranicza MAKS_PAMIEC_WARSTW.
     */
    return
        szer <= 2 * ekran_szer &&
        wys <= 2 * ekran_wys;
}

void wyczysc_bufor_pikseli(
    uint32_t* bufor,
    uint64_t liczba_pikseli
) {
    if (!bufor) {
        return;
    }

    for (uint64_t i = 0;
         i < liczba_pikseli;
         ++i) {

        bufor[i] =
            0x00000000U;
    }
}

} // namespace

/* =========================================================================
 * 9. DOSTEP DO WARSTWY
 * ========================================================================= */

warstwa_obrazu* pobierz_warstwe(
    int pid
) {
    if (!pid_poprawny(
            pid)) {

        return nullptr;
    }

    warstwa_obrazu& warstwa =
        tablica_warstw[pid];

    /*
     * Acquire paruje sie z release przy publikacji aktywnej warstwy.
     */
    if (!__atomic_load_n(
            &warstwa.aktywna,
            __ATOMIC_ACQUIRE)) {

        return nullptr;
    }

    /*
     * Nie zwracamy uszkodzonej powierzchni do grafika.cpp.
     */
    if (!widocznosc_warstwy[pid] || !warstwa_bufor_spojny(pid)) {

        return nullptr;
    }

    return &warstwa;
}

/* =========================================================================
 * 10. TWORZENIE WARSTWY
 * ========================================================================= */

static void zmieniono_tresc_warstw();

int utworz_warstwe(
    int pid,
    int x,
    int y,
    int szer,
    int wys,
    int z_order
) {
    if (!pid_poprawny(
            pid) ||
        !z_order_poprawny(
            z_order)) {

        return -1;
    }

    if (!wymiary_mieszcza_sie_na_ekranie(
            szer,
            wys)) {

        return -1;
    }

    uint64_t liczba_pikseli = 0;
    uint64_t nowe_bajty = 0;

    if (!oblicz_rozmiar_powierzchni(
            szer,
            wys,
            &liczba_pikseli,
            &nowe_bajty)) {

        return -1;
    }

    warstwa_obrazu& warstwa =
        tablica_warstw[pid];
    PendingGeometry p_geom{};
    {
        const uint64_t f=irq_off();
        if(pending_geometry[pid].pending){
            p_geom=pending_geometry[pid];
            pending_geometry[pid]={};
        }
        irq_restore(f);
    }
    if(p_geom.pending){
        skladacz_obrazu_oznacz_dirty_rect(p_geom.old_x,p_geom.old_y,p_geom.width,p_geom.height);
        skladacz_obrazu_oznacz_dirty_rect(p_geom.x,p_geom.y,p_geom.width,p_geom.height);
    }
    zmieniono_tresc_warstw();   // reuse/realokacja zmienia piksele poza transakcja rysowania (cien warstwy)
    const bool nowe_okno = !warstwa_bufor_spojny(pid);
    // Zmiana rozmiaru zywego okna (zmien_geometrie_warstwy): zachowujemy
    // ostatnia opublikowana tresc (lewy gorny rog) i widocznosc, wiec okno nie
    // znika na czas ponownego rysowania (brak migniecia przy rozciaganiu).
    const bool zachowaj_tresc = g_zachowaj_tresc_przy_zmianie && !nowe_okno && (klatka_gotowa[pid] || tresc_zachowana[pid]);

    const uint64_t stare_bajty =
        __atomic_load_n(
            &rozmiar_alokacji_warstwy[pid],
            __ATOMIC_ACQUIRE
        );

    uint32_t* stary_bufor =
        warstwa.bufor_pikseli;
    const int stary_x=warstwa.x,stary_y=warstwa.y;
    const int stary_szer=warstwa.szerokosc,stary_wys=warstwa.wysokosc;

    /*
     * Najczestszy przypadek przy ponownym tworzeniu tej samej powierzchni:
     * wykorzystujemy istniejaca alokacje zamiast wymagac chwilowo dwoch
     * duzych buforow z malego heapu.
     */
    if (stary_bufor &&
        stare_bajty ==
            nowe_bajty &&
        warstwa.szerokosc ==
            szer &&
        warstwa.wysokosc ==
            wys) {

        __atomic_store_n(
            &warstwa.aktywna,
            false,
            __ATOMIC_RELEASE
        );

        wyczysc_bufor_pikseli(
            stary_bufor,
            liczba_pikseli
        );

        warstwa.pid =
            pid;

        warstwa.z_order =
            z_order;

        warstwa.x =
            x;

        warstwa.y =
            y;

        warstwa.szerokosc =
            szer;

        warstwa.wysokosc =
            wys;

        warstwa.bufor_pikseli =
            stary_bufor;

        __atomic_store_n(
            &warstwa.aktywna,
            true,
            __ATOMIC_RELEASE
        );

        klatka_gotowa[pid] = false;
        tresc_zachowana[pid] = false;
        widocznosc_warstwy[pid] = true;
        if (nowe_okno) {
            if (++generacja_okna[pid] == 0) ++generacja_okna[pid];
            stan_okna[pid] = GUI_OKNO_NORMALNE;
        }

        if(stary_bufor&&stary_szer>0&&stary_wys>0)
            skladacz_obrazu_oznacz_dirty_rect(stary_x,stary_y,stary_szer,stary_wys);
        skladacz_obrazu_oznacz_dirty_rect(x,y,szer,wys);
        skladacz_obrazu_debug_warstwy("create/reuse");
        return pid;
    }

    /*
     * Accounting dotyczy stanu po udanej wymianie.
     *
     * Przy powiekszaniu rezerwujemy tylko roznice. kmalloc() nadal moze
     * odmowic z powodu chwilowej potrzeby posiadania starego i nowego
     * bufora jednoczesnie - wtedy stara warstwa pozostaje nietknieta.
     */
    uint64_t zarezerwowane_delta =
        0;

    if (nowe_bajty >
        stare_bajty) {

        zarezerwowane_delta =
            nowe_bajty -
            stare_bajty;

        if (!zarezerwuj_dodatkowe_bajty(
                zarezerwowane_delta)) {

            return -1;
        }
    }

    uint32_t* nowy_bufor =
        static_cast<uint32_t*>(
            bufor_grafiki_alokuj(
                nowe_bajty
            )
        );

    if (!nowy_bufor) {
        if (zarezerwowane_delta != 0) {
            oddaj_bajty(
                zarezerwowane_delta
            );
        }

        return -1;
    }

    wyczysc_bufor_pikseli(
        nowy_bufor,
        liczba_pikseli
    );
    if (zachowaj_tresc && stary_bufor && stary_szer > 0 && stary_wys > 0) {
        // Tresc + kryjace rozszerzenie w kolorze tla okna (motyw) (brak przezroczystej luki do czasu nowej klatki aplikacji).
        RozszerzeniePowierzchni::kopiuj_i_rozszerz(stary_bufor, stary_szer, stary_wys, nowy_bufor, szer, wys,
                                                   motyw_pobierz_aktywny()->oknotlo);
    }

    /*
     * Dopiero teraz odpublikowujemy stara warstwe.
     */
    __atomic_store_n(
        &warstwa.aktywna,
        false,
        __ATOMIC_RELEASE
    );

    /*
     * Publikujemy wszystkie metadane przed aktywna=true.
     */
    warstwa.pid =
        pid;

    warstwa.z_order =
        z_order;

    warstwa.x =
        x;

    warstwa.y =
        y;

    warstwa.szerokosc =
        szer;

    warstwa.wysokosc =
        wys;

    warstwa.bufor_pikseli =
        nowy_bufor;

    __atomic_store_n(
        &rozmiar_alokacji_warstwy[pid],
        nowe_bajty,
        __ATOMIC_RELEASE
    );

    __atomic_store_n(
        &warstwa.aktywna,
        true,
        __ATOMIC_RELEASE
    );

    klatka_gotowa[pid] = false;
    tresc_zachowana[pid] = zachowaj_tresc;
    widocznosc_warstwy[pid] = true;
    if (nowe_okno) {
        if (++generacja_okna[pid] == 0) ++generacja_okna[pid];
        stan_okna[pid] = GUI_OKNO_NORMALNE;
    }

    /*
     * Stary bufor nie jest juz osiagalny przez nowa publikacje.
     */
    if (stary_bufor &&
        stary_bufor !=
            nowy_bufor) {

        zwolnij_lub_odrocz(stary_bufor, 0);
    }

    if (stare_bajty >
        nowe_bajty) {

        oddaj_bajty(
            stare_bajty -
            nowe_bajty
        );
    }

    if(stary_bufor&&stary_szer>0&&stary_wys>0)
        skladacz_obrazu_oznacz_dirty_rect(stary_x,stary_y,stary_szer,stary_wys);
    skladacz_obrazu_oznacz_dirty_rect(x,y,szer,wys);

#if BURSZTYN_DIAG_BOOT
    if (z_order == 0) {
        char tmsg[128]{}; size_t tp = 0;
        perf_txt(tmsg, sizeof(tmsg), &tp, "[BOOT-TELEMETRY] bws_root_surface=0x");
        perf_hex(tmsg, sizeof(tmsg), &tp, reinterpret_cast<uint64_t>(nowy_bufor));
        perf_txt(tmsg, sizeof(tmsg), &tp, " ");
        perf_num(tmsg, sizeof(tmsg), &tp, static_cast<uint32_t>(szer));
        perf_txt(tmsg, sizeof(tmsg), &tp, "x");
        perf_num(tmsg, sizeof(tmsg), &tp, static_cast<uint32_t>(wys));
        wypisz_log(tmsg);

        tp = 0; tmsg[0] = '\0';
        perf_txt(tmsg, sizeof(tmsg), &tp, "[BOOT-TELEMETRY] taskbar_surface=0x");
        perf_hex(tmsg, sizeof(tmsg), &tp, reinterpret_cast<uint64_t>(nowy_bufor ? (nowy_bufor + (wys > 40 ? size_t(wys - 40) * szer : 0)) : 0));
        perf_txt(tmsg, sizeof(tmsg), &tp, " ");
        perf_num(tmsg, sizeof(tmsg), &tp, static_cast<uint32_t>(szer));
        perf_txt(tmsg, sizeof(tmsg), &tp, "x40");
        wypisz_log(tmsg);

        tp = 0; tmsg[0] = '\0';
        perf_txt(tmsg, sizeof(tmsg), &tp, "[BOOT-TELEMETRY] root_layer_creation_time_us=");
        perf_num(tmsg, sizeof(tmsg), &tp, static_cast<uint32_t>(hpet_dostepny() ? czas_monotoniczny_us() : 0));
        perf_txt(tmsg, sizeof(tmsg), &tp, " geometry_generation=");
        perf_num(tmsg, sizeof(tmsg), &tp, generacja_okna[pid]);
        wypisz_log(tmsg);
    }
#endif

    skladacz_obrazu_debug_warstwy("create");
    return pid;
}

/* =========================================================================
 * 11. PRZESUWANIE WARSTWY
 * ========================================================================= */

void zaktualizuj_pozycje_warstwy(
    int pid,
    int nowy_x,
    int nowy_y
) {
    warstwa_obrazu* warstwa =
        pobierz_warstwe(
            pid
        );

    if (!warstwa) {
        return;
    }

    /*
     * Nie wykonujemy x+szer tutaj, wiec same skrajne wartosci int sa
     * bezpieczne. Kompozytor uzyje int64_t podczas clippingu.
     */
    ++drag_moves_received;
    uint64_t f=irq_off();PendingGeometry& p=pending_geometry[pid];
    if(p.pending)++drag_moves_coalesced;
    else{p.old_x=warstwa->x;p.old_y=warstwa->y;p.width=warstwa->szerokosc;p.height=warstwa->wysokosc;p.pending=true;}
    p.x=nowy_x;p.y=nowy_y;
    warstwa->x=nowy_x;warstwa->y=nowy_y;
    irq_restore(f);
}

bool zmien_geometrie_warstwy(
    int pid,
    int x,
    int y,
    int szer,
    int wys
) {
    warstwa_obrazu* warstwa = pobierz_warstwe(pid);
    if (!warstwa || !wymiary_mieszcza_sie_na_ekranie(szer, wys))
        return false;

#if BURSZTYN_DIAG_GEOM_TRACE
    char b[128]={}; size_t n=0;
    perf_txt(b,sizeof(b),&n,"[BWS61-KERNEL] pid="); perf_num(b,sizeof(b),&n,pid);
    perf_txt(b,sizeof(b),&n," old=("); perf_num(b,sizeof(b),&n,(uint32_t)warstwa->x);
    perf_txt(b,sizeof(b),&n,","); perf_num(b,sizeof(b),&n,(uint32_t)warstwa->y);
    perf_txt(b,sizeof(b),&n,","); perf_num(b,sizeof(b),&n,warstwa->szerokosc);
    perf_txt(b,sizeof(b),&n,","); perf_num(b,sizeof(b),&n,warstwa->wysokosc);
    perf_txt(b,sizeof(b),&n,") req=("); perf_num(b,sizeof(b),&n,(uint32_t)x);
    perf_txt(b,sizeof(b),&n,","); perf_num(b,sizeof(b),&n,(uint32_t)y);
    perf_txt(b,sizeof(b),&n,","); perf_num(b,sizeof(b),&n,(uint32_t)szer);
    perf_txt(b,sizeof(b),&n,","); perf_num(b,sizeof(b),&n,(uint32_t)wys);
    perf_txt(b,sizeof(b),&n,")\n");
    wypisz_log(b);
#endif

    if (warstwa->szerokosc == szer && warstwa->wysokosc == wys) {
        zaktualizuj_pozycje_warstwy(pid, x, y);
        skladacz_obrazu_zastosuj_pending_geometrii(pid);
        return true;
    }

#if BURSZTYN_DIAG_RESIZE_LATENCY
    if(pid_poprawny(pid)){g_rl_geom_us[pid]=czas_monotoniczny_us();char b[128]={};size_t k=0;
        perf_txt(b,sizeof(b),&k,"[RESIZE-LAT] resize pid=");perf_num(b,sizeof(b),&k,pid);
        perf_txt(b,sizeof(b),&k," ready=");perf_num(b,sizeof(b),&k,klatka_gotowa[pid]?1:0);
        perf_txt(b,sizeof(b),&k," kept=");perf_num(b,sizeof(b),&k,tresc_zachowana[pid]?1:0);
        perf_txt(b,sizeof(b),&k," new=");perf_num(b,sizeof(b),&k,szer);perf_txt(b,sizeof(b),&k,"x");perf_num(b,sizeof(b),&k,wys);
        wypisz_log(b);}
#endif
    const int z_order = warstwa->z_order;
    const bool widoczna = widocznosc_warstwy[pid];
    const uint32_t stan = stan_okna[pid];

    /* utworz_warstwe najpierw alokuje i zeruje nowy bufor, a dopiero potem
     * atomowo odpublikowuje stary. Jego sciezka bledu nie zmienia warstwy. */
    g_zachowaj_tresc_przy_zmianie = true;
    const int wynik_zmiany = utworz_warstwe(pid, x, y, szer, wys, z_order);
    g_zachowaj_tresc_przy_zmianie = false;
    if (wynik_zmiany < 0)
        return false;

    widocznosc_warstwy[pid] = widoczna;
    stan_okna[pid] = stan;
    return true;
}

void skladacz_obrazu_zastosuj_pending_geometrii(int pid){apply_pending_geometry(pid);}

void skladacz_obrazu_zarejestruj_raport_myszy(bool ruch){
    __atomic_fetch_add(&mouse_reports,1ULL,__ATOMIC_RELAXED);
    if(ruch)__atomic_fetch_add(&mouse_moves,1ULL,__ATOMIC_RELAXED);
}

/* =========================================================================
 * 12. CZYSZCZENIE WARSTWY
 * ========================================================================= */

void wyczysc_warstwe(
    int pid
) {
    warstwa_obrazu* warstwa =
        pobierz_warstwe(
            pid
        );

    if (!warstwa ||
        !warstwa->bufor_pikseli) {

        return;
    }

    const uint64_t bajty =
        __atomic_load_n(
            &rozmiar_alokacji_warstwy[pid],
            __ATOMIC_ACQUIRE
        );

    if (bajty == 0 ||
        (bajty %
         sizeof(uint32_t)) != 0) {

        return;
    }

    const uint64_t liczba_pikseli =
        bajty /
        sizeof(uint32_t);

    wyczysc_bufor_pikseli(
        warstwa->bufor_pikseli,
        liczba_pikseli
    );
    zmieniono_tresc_warstw();
    skladacz_obrazu_oznacz_dirty_warstwy(pid);
}

/* =========================================================================
 * 13. USUWANIE WARSTWY
 * ========================================================================= */

void usun_warstwe(
    int pid
) {
    zmieniono_tresc_warstw();
    if(pid_poprawny(pid)){kfree(title_coverage[pid].alpha);title_coverage[pid]=TitleCoverage{};}
    if (visual_popup.pid == pid)
        skladacz_obrazu_ustaw_popup_aplikacji(pid, false, 0, 0, 0, 0, true);
    if (application_popup.pid == pid)
        skladacz_obrazu_ustaw_popup_aplikacji(pid, false, 0, 0, 0, 0);
    if (drag_overlay.pid == pid ||
        (pending_drag_overlay.pending && pending_drag_overlay.pid == pid))
        skladacz_obrazu_ustaw_drag_overlay(pid, false, 0, 0);
    if (system_overlay.pid == pid)
        skladacz_obrazu_ustaw_overlay(pid, false, 0, 0, 0, 0);
    if (taskbar_overlay.otwarty && taskbar_overlay.pid == pid)
        (void)skladacz_obrazu_ustaw_pasek(pid, false, 0, 0, 0, 0);
    if (pid_poprawny(pid)) nad_paskiem_flaga[pid] = false;     // zezwolenie nie przechodzi na nowe okno tego pid
    if (!pid_poprawny(
            pid)) {

        return;
    }

    warstwa_obrazu& warstwa =
        tablica_warstw[pid];
    PendingGeometry p_geom{};
    {
        const uint64_t f=irq_off();
        if(pending_geometry[pid].pending){
            p_geom=pending_geometry[pid];
            pending_geometry[pid]={};
        }
        irq_restore(f);
    }
    if (system_overlay.otwarty && system_overlay.pid == pid)
        system_overlay = {false, -1, {0, 0, 0, 0}};
    const int stare_x=warstwa.x, stare_y=warstwa.y;
    const int stare_szer=warstwa.szerokosc, stare_wys=warstwa.wysokosc;

    /*
     * Najpierw przestajemy publikowac powierzchnie nowym czytelnikom.
     */
    __atomic_store_n(
        &warstwa.aktywna,
        false,
        __ATOMIC_RELEASE
    );
    widocznosc_warstwy[pid] = false;
    klatka_gotowa[pid] = false;
    tresc_zachowana[pid] = false;
    stan_okna[pid] = GUI_OKNO_NORMALNE;
    tytul_okna[pid][0] = '\0';

    uint32_t* bufor =
        warstwa.bufor_pikseli;

    const uint64_t bajty =
        __atomic_exchange_n(
            &rozmiar_alokacji_warstwy[pid],
            0ULL,
            __ATOMIC_ACQ_REL
        );

    /*
     * Zerujemy metadane przed kfree(), aby nowy pobierz_warstwe() nie mogl
     * znalezc wskaznika do zwalnianej pamieci.
     */
    warstwa = {};
    warstwa.pid =
        pid;

    if (bufor) zwolnij_lub_odrocz(bufor, bajty);
    if(p_geom.pending){
        skladacz_obrazu_oznacz_dirty_rect(p_geom.old_x,p_geom.old_y,p_geom.width,p_geom.height);
        skladacz_obrazu_oznacz_dirty_rect(p_geom.x,p_geom.y,p_geom.width,p_geom.height);
    }
    if(stare_szer>0&&stare_wys>0)
        skladacz_obrazu_oznacz_dirty_rect(stare_x, stare_y, stare_szer, stare_wys);
    skladacz_obrazu_debug_warstwy("remove");
}

/* =========================================================================
 * 14. SKLADANIE POJEDYNCZEJ WARSTWY
 * ========================================================================= */

namespace {

bool ma_dekoracje(int pid) {
    return pid_poprawny(pid) && tablica_warstw[pid].z_order>0 && tytul_okna[pid][0];
}
void zloz_dekoracje(int pid,const GuiDirtyRect& clip) {
    if(!ma_dekoracje(pid)) return;
    const auto& w=tablica_warstw[pid];
    const int bar=ui_skaluj(28,ekran_skala()),edge=ui_skaluj(1,ekran_skala());
    const WindowShape decor_shape(w.szerokosc,w.wysokosc,stan_okna[pid]==GUI_OKNO_ZMAKSYMALIZOWANE,ekran_skala(),*motyw_pobierz_aktywny());
    int safe=decor_shape.radius+edge;
    if(clip.x>=w.x+safe && clip.y>=w.y+bar &&
       clip.x+clip.width<=w.x+int(w.szerokosc)-safe &&
       clip.y+clip.height<=w.y+int(w.wysokosc)-safe) return;
    const BursztynMotyw* theme=motyw_pobierz_aktywny();
    kursor_diag_decor();
    wm_rysuj_dekoracje(w.szerokosc,w.wysokosc,title_coverage[pid].width?"":tytul_okna[pid],
        stan_okna[pid]==GUI_OKNO_ZMAKSYMALIZOWANE,ekran_skala(),*theme,
        [&](int x,int y,uint32_t color) {
            x+=w.x;y+=w.y;
            if(x>=clip.x && y>=clip.y && x<clip.x+clip.width && y<clip.y+clip.height)
                grafika_zapisz_surowy_piksel(x,y,color);
        });
    const WindowShape shape(w.szerokosc,w.wysokosc,stan_okna[pid]==GUI_OKNO_ZMAKSYMALIZOWANE,ekran_skala(),*theme);
    const auto& mask=title_coverage[pid];
    int origin_x=w.x+ui_skaluj(8,ekran_skala()),origin_y=w.y+(bar-int(mask.height))/2;
    int right=w.x+int(w.szerokosc)-ui_skaluj(80,ekran_skala());
    for(unsigned yy=0;yy<mask.height;++yy){int y=origin_y+int(yy);if(y<0||y>=grafika_pobierz_wysokosc()||y<w.y||y>=w.y+bar||y<clip.y||y>=int64_t(clip.y)+clip.height)continue;
        for(unsigned xx=0;xx<mask.width;++xx){int x=origin_x+int(xx);if(x<0||x>=grafika_pobierz_szerokosc()||x>=right||x<clip.x||x>=int64_t(clip.x)+clip.width)continue;unsigned alpha=mask.alpha[yy*mask.width+xx];if(!alpha||!shape.contains(x-w.x,y-w.y))continue;
            uint32_t old=grafika_pobierz_wiersz_backbuffer(y)[x],color=0;for(unsigned shift=0;shift<24;shift+=8)color|=((((theme->tekst>>shift)&255)*alpha+((old>>shift)&255)*(255-alpha)+127)/255)<<shift;grafika_zapisz_surowy_piksel(x,y,color);}
    }

}

/*
 * Nie-pulpitowe warstwy: motyw_pulpit_skladaj == (c & 0xffffff).
 * Opaque groups are read once and stored as masked pairs. Exact zero remains
 * transparent; all legacy high-byte markers are stripped without blending.
 */
void zloz_wiersz_nieprzezroczysty(uint32_t* dst, const uint32_t* src, int count) {
    int i=0;
    for(;i+4<=count;i+=4){
        uint64_t a,b;__builtin_memcpy(&a,src+i,8);__builtin_memcpy(&b,src+i+2,8);
        if(uint32_t(a)&&uint32_t(a>>32)&&uint32_t(b)&&uint32_t(b>>32)){
            a&=0x00ffffff00ffffffULL;b&=0x00ffffff00ffffffULL;
            __builtin_memcpy(dst+i,&a,8);__builtin_memcpy(dst+i+2,&b,8);
        }else{
            for(int k=0;k<4;++k)if(src[i+k])dst[i+k]=src[i+k]&0xffffffU;
        }
    }
    for(;i<count;++i)if(src[i])dst[i]=src[i]&0xffffffU;
}

void zloz_warstwe(
    int indeks,
    int ekran_szer,
    int ekran_wys
) {
    if (!warstwa_ma_spojny_bufor(
            indeks)) {

        return;
    }

    const warstwa_obrazu& w =
        tablica_warstw[indeks];

    ProstokatWidoczny clip{};

    if (!wyznacz_widoczny_fragment(
            w,
            ekran_szer,
            ekran_wys,
            &clip)) {

        return;
    }

    const bool decorated=ma_dekoracje(indeks);
    const bool desktop=w.z_order==0;
    const BursztynMotyw* desktop_theme=desktop?motyw_pobierz_aktywny():nullptr;
    const WindowShape shape(w.szerokosc,w.wysokosc,stan_okna[indeks]==GUI_OKNO_ZMAKSYMALIZOWANE,ekran_skala(),*motyw_pobierz_aktywny());
    const uint64_t szerokosc_warstwy =
        static_cast<uint64_t>(
            static_cast<uint32_t>(
                w.szerokosc
            )
        );

    const uint64_t zaalokowane_piksele =
        __atomic_load_n(
            &rozmiar_alokacji_warstwy[indeks],
            __ATOMIC_ACQUIRE
        ) /
        sizeof(uint32_t);

    for (int y = 0;
         y < clip.wys;
         ++y) {

        const uint64_t src_y =
            static_cast<uint64_t>(
                static_cast<uint32_t>(
                    clip.src_y + y
                )
            );

        const uint64_t pierwszy =
            src_y *
                szerokosc_warstwy +
            static_cast<uint64_t>(
                static_cast<uint32_t>(
                    clip.src_x
                )
            );

        const uint64_t dlugosc =
            static_cast<uint64_t>(
                static_cast<uint32_t>(
                    clip.szer
                )
            );

        /*
         * Metadane byly juz sprawdzone, ale ten check jest celowo tuz przed
         * dereferencja - chroni przed ewentualnym uszkodzeniem indeksu.
         */
        if (pierwszy >
                zaalokowane_piksele ||
            dlugosc >
                zaalokowane_piksele -
                    pierwszy) {

            return;
        }

        const uint32_t* zrodlo =
            w.bufor_pikseli +
            pierwszy;

        const int dst_y =
            clip.dst_y +
            y;

        uint32_t* dst_row = grafika_pobierz_wiersz_backbuffer(dst_y);
        if (!dst_row) continue;
        dst_row += clip.dst_x;

        if (!desktop && !decorated) {
            zloz_wiersz_nieprzezroczysty(dst_row, zrodlo, clip.szer);
            continue;
        }

        if (!desktop && decorated) {
            const int ly = dst_y - w.y;
            if (ly >= shape.bar && ly < w.wysokosc - shape.edge) {
                const int inset = shape.inset(ly);
                const int cx0 = w.x + inset + shape.edge;
                const int cx1 = w.x + w.szerokosc - inset - shape.edge;
                const int fx0 = clip.dst_x > cx0 ? clip.dst_x : cx0;
                const int fx1 = clip.dst_x + clip.szer < cx1 ? clip.dst_x + clip.szer : cx1;
                if (fx0 < fx1) {
                    const int off = fx0 - clip.dst_x;
                    zloz_wiersz_nieprzezroczysty(dst_row + off, zrodlo + off, fx1 - fx0);
                }
                continue;
            }
        }

        for (int x = 0;
             x < clip.szer;
             ++x) {

            if(decorated && !shape.client(clip.dst_x+x-w.x,dst_y-w.y))continue;
            uint32_t kolor =
                zrodlo[x];

            /*
             * DOKLADNE zero jest przezroczyste.
             */
            if (kolor ==
                0x00000000U) {

                continue;
            }

            /*
             * Gorny bajt jest technicznym markerem uzywanym m.in. przez
             * grafika.cpp do rozroznienia:
             *
             *   0x00000000 = przezroczysty
             *   0x01000000 = widoczna czern
             *
             * Root desktop supports the two selection alpha tags; all other
             * surfaces retain RGB marker semantics.
             */
            dst_row[x] = motyw_pulpit_skladaj(dst_row[x], kolor, desktop, desktop_theme);
        }
    }
    zloz_dekoracje(indeks,{0,0,ekran_szer,ekran_wys});
}

void zloz_snapshot_region(const LayerRenderInfo& w,const GuiDirtyRect& r) {
    int x0=w.x>r.x?w.x:r.x, y0=w.y>r.y?w.y:r.y;
    int x1=w.x+w.width<r.x+r.width?w.x+w.width:r.x+r.width;
    int y1=w.y+w.height<r.y+r.height?w.y+w.height:r.y+r.height;
    if(x0>=x1||y0>=y1||!w.buffer)return;
    const bool zywa_warstwa=w.pid>0 && w.pid<MAKS_WARSTW && w.buffer==tablica_warstw[w.pid].bufor_pikseli;
    // Wlasciciel jest w trakcie rysowania: skladamy ostatnia opublikowana klatke.
    const uint32_t* const cien=(zywa_warstwa&&w.z!=0&&bws_gui_cien_warstwy)?bws_gui_cien_warstwy(w.pid,size_t(w.width)*size_t(w.height)*sizeof(uint32_t)):nullptr;
    if(w.z!=0&&zywa_warstwa&&bws_gui_warstwa_w_trakcie_rysowania&&bws_gui_warstwa_w_trakcie_rysowania(w.pid))gui_perf_add(0,cien?GP_SHADOW_COMPOSE:GP_TORN_COMPOSE);
    const uint32_t* const bufor=cien?cien:w.buffer;
    const bool decorated=ma_dekoracje(w.pid) && zywa_warstwa;
    const bool desktop=w.z==0;
    const BursztynMotyw* desktop_theme=desktop?motyw_pobierz_aktywny():nullptr;
    const WindowShape shape(w.width,w.height,decorated && stan_okna[w.pid]==GUI_OKNO_ZMAKSYMALIZOWANE,ekran_skala(),*motyw_pobierz_aktywny());
    const int row_w=x1-x0;
    for(int py=y0;py<y1;++py){
        uint64_t first=(uint64_t)(py-w.y)*(uint32_t)w.width+(uint32_t)(x0-w.x);
        uint64_t len=(uint32_t)row_w;if(first>w.pixels||len>w.pixels-first)return;
        const uint32_t* src=bufor+first;uint32_t* dst=grafika_pobierz_wiersz_backbuffer(py)+x0;
        // The root surface is usually empty above the wallpaper. Skip whole
        // transparent groups while retaining straight alpha for actual ink.
        if(desktop){
            int i=0;
            for(;i+4<=row_w;i+=4){
                if(!(src[i]|src[i+1]|src[i+2]|src[i+3]))continue;
                for(int k=0;k<4;++k)if(src[i+k])dst[i+k]=motyw_pulpit_skladaj(dst[i+k],src[i+k],true,desktop_theme);
            }
            for(;i<row_w;++i)if(src[i])dst[i]=motyw_pulpit_skladaj(dst[i],src[i],true,desktop_theme);
            continue;
        }
        if(!desktop && !decorated){
            zloz_wiersz_nieprzezroczysty(dst,src,row_w);
            continue;
        }
        /* Dekorowane okno: prostokątny pas klienta bez shape.client na piksel. */
        if(!desktop && decorated){
            const int ly=py-w.y;
            if(ly>=shape.bar && ly<w.height-shape.edge){
                const int inset=shape.inset(ly);
                const int cx0=w.x+inset+shape.edge;
                const int cx1=w.x+w.width-inset-shape.edge;
                const int fx0=x0>cx0?x0:cx0;
                const int fx1=x1<cx1?x1:cx1;
                if(fx0<fx1)
                    zloz_wiersz_nieprzezroczysty(dst+(fx0-x0),src+(fx0-x0),fx1-fx0);
                continue;
            }
        }
        for(int px=x0;px<x1;++px){uint32_t c=*src++;if(c && (!decorated||shape.client(px-w.x,py-w.y)))*dst=motyw_pulpit_skladaj(*dst,c,desktop,desktop_theme);++dst;}
    }
    if(decorated) zloz_dekoracje(w.pid,r);
}

void rysuj_drag_overlay_region(const GuiDirtyRect& region) {
    if (!drag_overlay.aktywny) return;
    GuiDirtyRect d = drag_rect(drag_overlay);
    const int x0 = d.x > region.x ? d.x : region.x;
    const int y0 = d.y > region.y ? d.y : region.y;
    const int x1 = d.x + d.width < region.x + region.width
        ? d.x + d.width : region.x + region.width;
    const int y1 = d.y + d.height < region.y + region.height
        ? d.y + d.height : region.y + region.height;
    if (x0 >= x1 || y0 >= y1) return;
    for (int y = y0; y < y1; ++y) {
        uint32_t* row = grafika_pobierz_wiersz_backbuffer(y);
        if (!row) continue;
        for (int x = x0; x < x1; ++x) {
            const int lx = x - d.x;
            const int ly = y - d.y;
            const bool border = lx < 2 || ly < 2 ||
                                lx >= d.width - 2 || ly >= d.height - 2;
            const bool glyph = (lx >= 8 && lx < 26 && ly >= 7 && ly < 15);
            if (border) row[x] = 0x00E58A00U;
            else if (glyph) row[x] = 0x00FFBF00U;
            else if (((lx + ly) & 1) == 0) row[x] = 0x00502A08U;
        }
    }
}

bool popup_aplikacji_spojny(const ApplicationPopupState& application_popup = ::application_popup) {
    if (!application_popup.otwarty ||
        application_popup.pid <= 0 ||
        application_popup.pid >= MAKS_WARSTW ||
        generacja_okna[application_popup.pid] != application_popup.generacja)
        return false;
    return warstwa_ma_spojny_bufor(application_popup.pid) &&
           application_popup.tlo && application_popup.piksele != 0;
}

void zloz_jeden_popup(LayerRenderInfo* layers, int count,
                          const GuiDirtyRect& region, const ApplicationPopupState& application_popup) {
    if (!popup_aplikacji_spojny(application_popup)) return;
    const GuiDirtyRect& p = application_popup.rect;
    const int x0 = p.x > region.x ? p.x : region.x;
    const int y0 = p.y > region.y ? p.y : region.y;
    const int x1 = p.x + p.width < region.x + region.width
        ? p.x + p.width : region.x + region.width;
    const int y1 = p.y + p.height < region.y + region.height
        ? p.y + p.height : region.y + region.height;
    if (x0 >= x1 || y0 >= y1) return;
    const GuiDirtyRect clip{x0, y0, x1 - x0, y1 - y0};
    (void)layers; (void)count;
    LayerRenderInfo popup{application_popup.tlo, p.x, p.y, p.width, p.height,
                          0x7FFFFFFF, application_popup.pid,
                          application_popup.piksele};
    zloz_snapshot_region(popup, clip);
}

void zloz_popup_aplikacji(LayerRenderInfo* layers, int count, const GuiDirtyRect& region) {
    zloz_jeden_popup(layers, count, region, application_popup);
    zloz_jeden_popup(layers, count, region, visual_popup);
}

// Kolejnosc: zwykle okna -> PASEK ZADAN -> okna z zezwoleniem "nad paskiem" -> popup -> overlay.
// Pasek jest skladany tylko w czesci wspolnej z regionem; okna "nad paskiem" w tym samym klipie
// (poza paskiem zostaly juz zlozone w normalnej kolejnosci z).
void zloz_pasek_zadan(LayerRenderInfo* layers, int count, const GuiDirtyRect& region) {
    if (!taskbar_overlay.otwarty) return;
    const GuiDirtyRect& p = taskbar_overlay.rect;
    const int x0 = p.x > region.x ? p.x : region.x;
    const int y0 = p.y > region.y ? p.y : region.y;
    const int x1 = p.x + p.width < region.x + region.width ? p.x + p.width : region.x + region.width;
    const int y1 = p.y + p.height < region.y + region.height ? p.y + p.height : region.y + region.height;
    if (x0 >= x1 || y0 >= y1) return;
    const GuiDirtyRect clip{x0, y0, x1 - x0, y1 - y0};
    for (int li = 0; li < count; ++li)
        if (layers[li].pid == taskbar_overlay.pid) { zloz_snapshot_region(layers[li], clip); break; }
    for (int li = 0; li < count; ++li) {
        const int pid = layers[li].pid;
        if (pid > 0 && pid < MAKS_WARSTW && pid != taskbar_overlay.pid && nad_paskiem_flaga[pid])
            zloz_snapshot_region(layers[li], clip);
    }
}

int snapshot_warstw(LayerRenderInfo* out) {
    uint64_t f=irq_off();++render_readers;int n=0;
    for(int i=0;i<MAKS_WARSTW;++i)if(warstwa_ma_spojny_bufor(i)){
        const warstwa_obrazu&w=tablica_warstw[i];
        out[n++]={w.bufor_pikseli,w.x,w.y,w.szerokosc,w.wysokosc,w.z_order,w.pid,
            __atomic_load_n(&rozmiar_alokacji_warstwy[i],__ATOMIC_RELAXED)/sizeof(uint32_t)};
    }
    irq_restore(f);
    for(int i=1;i<n;++i){LayerRenderInfo v=out[i];int j=i-1;while(j>=0&&(out[j].z>v.z||(out[j].z==v.z&&out[j].pid>v.pid))){out[j+1]=out[j];--j;}out[j+1]=v;}
    return n;
}

void zakoncz_snapshot(){uint64_t f=irq_off();if(render_readers)--render_readers;irq_restore(f);oproznij_odroczone();}

} // namespace

/* =========================================================================
 * 15. KOMPOZYCJA CALEJ KLATKI
 * ========================================================================= */

static void diag_splash_compositor_ready() {
#if BURSZTYNDIAGSPLASHFIRSTFRAME
    static uint64_t logged_generation=UINT64_MAX;
    if(logged_generation!=SplashFirstDiag::id().generation) {
        logged_generation=SplashFirstDiag::id().generation;
        SplashFirstDiag::event("compositor_ready",czas_monotoniczny_us());
    }
#endif
}

void skladacz_obrazu_zloz_klatke() {
    KlatkiStartuDiag::Sciezka diagnostic_path("compositor/full");
    if(skladacz_wyciszony)return;
    diag_splash_compositor_ready();
    GuardSkladania guard;

    if (!guard.aktywny()) {
        /*
         * Klatka jest juz skladana. Pomijamy zagniezdzone zadanie zamiast
         * modyfikowac backbuffer rownolegle.
         */
        return;
    }

    const int ekran_szer =
        grafika_pobierz_szerokosc();

    const int ekran_wys =
        grafika_pobierz_wysokosc();

    if (ekran_szer <= 0 ||
        ekran_wys <= 0) {

        return;
    }

    /*
     * Najpierw przechodzimy w surowy tryb backbufferu. Od tego momentu
     * PostawPiksel() nie moze przypadkowo zapisac do warstwy aktualnego PID.
     */
    grafika_rozpocznij_skladanie();

    /*
     * Kazda pelna klatka zaczyna sie od tapety/koloru pulpitu. Usuwa to
     * slady po przesunietych lub zamknietych oknach.
     */
    grafika_odtworz_tlo_skladania();

    /*
     * Maksymalnie 16 wpisow, wiec prosty selection-sort jest szybszy
     * organizacyjnie i nie potrzebuje dynamicznej pamieci.
     */
    bool uzyta[
        MAKS_WARSTW
    ] = {};

    int zlozone_warstwy = 0;
    for (int numer = 0;
         numer < MAKS_WARSTW;
         ++numer) {

        int wybrana =
            -1;

        for (int i = 0;
             i < MAKS_WARSTW;
             ++i) {

            if (uzyta[i] ||
                !warstwa_ma_spojny_bufor(
                    i)) {

                continue;
            }

            if (wybrana < 0 ||
                warstwa_przed(
                    i,
                    wybrana)) {

                wybrana =
                    i;
            }
        }

        if (wybrana < 0) {
            break;
        }

        uzyta[wybrana] =
            true;

        zloz_warstwe(
            wybrana,
            ekran_szer,
            ekran_wys
        );
        ++zlozone_warstwy;
    }

    if (taskbar_overlay.otwarty) {
        LayerRenderInfo pelne[MAKS_WARSTW];
        const int n = snapshot_warstw(pelne);
        zloz_pasek_zadan(pelne, n, GuiDirtyRect{0, 0, ekran_szer, ekran_wys});
        zakoncz_snapshot();
    }
    const GuiDirtyRect caly_ekran{0, 0, ekran_szer, ekran_wys};
    rysuj_drag_overlay_region(caly_ekran);
    zloz_popup_aplikacji(nullptr, 0, caly_ekran);

    if (system_overlay.otwarty &&
        warstwa_ma_spojny_bufor(system_overlay.pid)) {
        const warstwa_obrazu& ow = tablica_warstw[system_overlay.pid];
        LayerRenderInfo oi{ow.bufor_pikseli, ow.x, ow.y, ow.szerokosc,
                           ow.wysokosc, ow.z_order, ow.pid,
            __atomic_load_n(&rozmiar_alokacji_warstwy[system_overlay.pid],
                            __ATOMIC_RELAXED) / sizeof(uint32_t)};
        zloz_snapshot_region(oi, system_overlay.rect);
    }

    grafika_naloz_okno_terminala_region(0, 0, ekran_szer, ekran_wys);

    /*
     * grafika_zakoncz_skladanie():
     *   - rysuje kursor,
     *   - przenosi backbuffer do framebufferu,
     *   - opuszcza surowy tryb skladania.
     */
    grafika_zakoncz_skladanie();
#if BURSZTYNDIAGSPLASHTIMING || BURSZTYNDIAGSPLASHFIRSTFRAME
    powitanie_diag_prezentacja();
#endif
}

void skladacz_obrazu_wycisz() {
    skladacz_wyciszony=true;
    dirty_count=0;cursor_pending=false;nastepna_klatka_ns=0;
    for(auto& p:pending_geometry)p={};
    pending_drag_overlay={};drag_frame_waiting=false;
    diag_start_reboot("[STARTUP] compositor quiesce");
}
void skladacz_obrazu_wznow() {skladacz_wyciszony=false;}
void skladacz_obrazu_ustaw_odswiezanie(uint32_t hz) {
    if(hz<MIN_ODSWIEZANIE_HZ)hz=MIN_ODSWIEZANIE_HZ;
    if(hz>MAX_ODSWIEZANIE_HZ)hz=MAX_ODSWIEZANIE_HZ;
    odstep_klatki_ns=1000000000ULL/hz;
    nastepna_klatka_ns=0;
}
uint64_t skladacz_obrazu_generacja_sceny() {
    uint64_t f=irq_off();
    const uint64_t generation=scene_committed_generation;
    irq_restore(f);
    return generation;
}
void skladacz_obrazu_oznacz_dirty() {
    skladacz_obrazu_oznacz_dirty_rect(0,0,grafika_pobierz_szerokosc(),grafika_pobierz_wysokosc());
}

static void oznacz_dirty_rect(int x,int y,int width,int height,bool exact){
    if(skladacz_wyciszony)return;
    GuiDirtyRect r{x,y,width,height};const int sw=grafika_pobierz_szerokosc(),sh=grafika_pobierz_wysokosc();
    if(!rect_clip(&r,sw,sh))return;
#if BURSZTYNDIAGMOVE
    MoveTrace::invalidate(pid_poprawny(aktualny_pid) && tablica_warstw[aktualny_pid].z_order==0,
        pid_poprawny(aktualny_pid) && tytul_okna[aktualny_pid][0]=='E' &&
        tytul_okna[aktualny_pid][1]=='k');
#endif
    gui_perf_add(aktualny_pid,GP_DIRTY);
    uint64_t f=irq_off();++licznik_dirty;++dirty_generation;
    /* Scalaj przechodnio tylko regiony, dla ktorych bounding box jest
       rzeczywiscie oplacalny. Usuniecie przez swap nie pomija wpisu. */
    uint32_t i=0;
    while(i<dirty_count){
        const auto& previous=dirty_rects[i];
        const int ix0=previous.x>r.x?previous.x:r.x,iy0=previous.y>r.y?previous.y:r.y;
        const int ix1=previous.x+previous.width<r.x+r.width?previous.x+previous.width:r.x+r.width;
        const int iy1=previous.y+previous.height<r.y+r.height?previous.y+previous.height:r.y+r.height;
        uint64_t overlap=ix1>ix0 && iy1>iy0?uint64_t(ix1-ix0)*(iy1-iy0):0;
        const bool merge=exact?rect_area(rect_union(previous,r))==rect_area(previous)+rect_area(r)-overlap:rect_merge_ok(previous,r);
        if(merge){
            r=rect_union(dirty_rects[i],r);
            dirty_rects[i]=dirty_rects[--dirty_count];
            i=0;
        } else ++i;
    }
    if(dirty_count<SKLADACZ_MAKS_DIRTY_RECT)dirty_rects[dirty_count++]=r;
    else {GuiDirtyRect all=r;for(uint32_t k=0;k<dirty_count;++k)all=rect_union(all,dirty_rects[k]);dirty_rects[0]=all;dirty_count=1;}
    irq_restore(f);
}
void skladacz_obrazu_oznacz_dirty_rect(int x,int y,int w,int h){oznacz_dirty_rect(x,y,w,h,false);}
void skladacz_obrazu_oznacz_dirty_rect_dokladny(int x,int y,int w,int h){oznacz_dirty_rect(x,y,w,h,true);}

void skladacz_obrazu_oznacz_dirty_warstwy(int pid){warstwa_obrazu*w=pobierz_warstwe(pid);if(w)skladacz_obrazu_oznacz_dirty_rect(w->x,w->y,w->szerokosc,w->wysokosc);}

void skladacz_obrazu_oznacz_ruch_kursora(int old_x,int old_y,int new_x,int new_y){
    if(skladacz_wyciszony)return;
    const int sw=grafika_pobierz_szerokosc(),sh=grafika_pobierz_wysokosc();
    if(sw<=0||sh<=0){kursor_diag_drop();return;}
    if(new_x<-64||new_y<-64||new_x>=sw+64||new_y>=sh+64){kursor_diag_drop();return;}
    (void)old_x; (void)old_y;
    uint64_t f=irq_off();
    kursor_diag_queue(cursor_pending);
    cursor_latest.queue(new_x,new_y);
    irq_restore(f);
}

// Host geometry following is explicitly opt-in. Poll outside the render lock;
// stability is evaluated even without a new event, after the debounce interval.
static volatile uint32_t g_geometria_oczekuje=0;
static uint32_t g_oczekujaca_geometria_w=0,g_oczekujaca_geometria_h=0;
static bool sprawdz_zmiane_geometrii_medium() {
    if(!display_mode_policy.follow_host&&!display_mode_policy.observe_host)return false;
    auto* drv=virtio_gpu_get_driver(0);
    if(!drv||!drv->initialized||drv->has_error)return false;
    static uint64_t next_poll=0;
    const auto now=GraphicsPerf::now();
    if(!now||now<next_poll)return false;
    next_poll=now+500000000ULL;
    uint32_t w=0,h=0;
    GraphicsPerf::add(GraphicsPerf::HostPolls);
    if(!virtio_gpu_pobierz_geometrie_hosta(drv,&w,&h))return false;
    static uint32_t hint_w=0,hint_h=0;
    if(w!=hint_w||h!=hint_h){
        GraphicsPerf::add(GraphicsPerf::HostHintChanges);GraphicsPerf::hint(w,h);hint_w=w;hint_h=h;
    }
    if(!display_mode_policy.observe(w,h,grafika_pobierz_szerokosc(),grafika_pobierz_wysokosc(),now))return false;
    g_oczekujaca_geometria_w=w;g_oczekujaca_geometria_h=h;
    __atomic_store_n(&g_geometria_oczekuje,1U,__ATOMIC_RELEASE);
    return true;
}

/*
 * Wykonuje odroczona zmiane geometrii. Wolane z petli idle (poza blokada
 * ekranu), wiec moze bezpiecznie uzyc pelnej transakcji zmiany trybu.
 *
 * Zwraca true, gdy tryb zostal zmieniony.
 */
bool skladacz_obrazu_wykonaj_zmiane_geometrii() {
    // Idle loop, outside the screen lock: reap a late VirtIO-GPU completion
    // (non-blocking) so recovery does not wait for the next damaged frame.
    // One state comparison when the GPU is healthy.
    if(auto* gpu=virtio_gpu_get_driver(0);gpu&&gpu->cmd_state==VIRTIO_GPU_CMD_TIMED_OUT_PENDING){
        if(virtio_gpu_service_recovery(gpu))skladacz_obrazu_oznacz_dirty_rect(0,0,grafika_pobierz_szerokosc(),grafika_pobierz_wysokosc());
    }
    (void)sprawdz_zmiane_geometrii_medium();
    if (__atomic_load_n(&g_geometria_oczekuje, __ATOMIC_ACQUIRE) == 0) {
        return false;
    }

    /* Jeden konsument: zdejmujemy flage przed praca, zeby nie petlic. */
    if (__atomic_exchange_n(&g_geometria_oczekuje, 0U, __ATOMIC_ACQ_REL) == 0) {
        return false;
    }

    const uint32_t w = g_oczekujaca_geometria_w;
    const uint32_t h = g_oczekujaca_geometria_h;
    if (w < 640 || h < 480) return false;

    /*
     * Skala UI zostaje bez zmian - zmienia sie tylko rozmiar powierzchni.
     * Uzytkownik moze miec ustawione 150%, a my dostosowujemy sie do okna.
     */
    if(!display_mode_policy.follow_host)return false;
    const uint32_t old_w=grafika_pobierz_szerokosc(),old_h=grafika_pobierz_wysokosc();
    if(w==old_w&&h==old_h)return false;
    const TrybEkranu nowy{w, h, 32u, w * 4u, 0u, 0u};
    const uint32_t wynik = ekran_zastosuj_tryb(nowy, ekran_skala(), 0, false, false);

    if (wynik != 0) {
        wypisz_log("[GEOMETRIA] Nie udalo sie przelaczyc trybu - zostaje poprzedni.");
        return false;
    }

    display_mode_policy.committed(old_w,old_h,GraphicsPerf::now());
    wypisz_log("[GEOMETRIA] source=host-stable mode committed.");
    return true;
}

void skladacz_obrazu_obsluz_dirty() {
    KlatkiStartuDiag::Sciezka diagnostic_path("compositor/dirty");
    if(skladacz_wyciszony)return;
    diag_splash_compositor_ready();
    powitanie_tick();
    MoveTrace::report();
    gui_perf_report();
#if BURSZTYNDIAGGUIRUNTIME
    extern void grafika_runtime_diag_snapshot();
    grafika_runtime_diag_snapshot();
#endif
    /*
     * CursorMotion is deliberately not SceneDamage. The mailbox below is
     * consumed by the cursor plane, while dirty_count remains reserved for
     * changes to the cursor-free scene. This keeps input bounded and avoids
     * turning every pointer report into a layer compose.
     */
    uint64_t f=irq_off();bool ma_dirty=dirty_count!=0,ma_cursor=cursor_pending;irq_restore(f);
    const bool ma_geometrie=ma_pending_geometry();
    const bool ma_drag=ma_pending_drag_overlay();

    if(!ma_dirty&&!ma_cursor&&!ma_geometrie&&!ma_drag)return;

    uint64_t now=hpet_dostepny()?czas_monotoniczny_ns():0;
    const bool klatka_potrzebna=ma_dirty||ma_geometrie||ma_drag;
    if(klatka_potrzebna&&hpet_dostepny()&&nastepna_klatka_ns&&now<nastepna_klatka_ns){
        /*
         * Software cursor presentation is safe only when the scene backbuffer
         * is current. A real hardware cursor plane is independent from the
         * scanout resource, so it may move while the scene waits for pacing.
         */
        if(!grafika_czy_kursor_sprzetowy())return;
        int cx=0,cy=0;bool ruch=false;
        f=irq_off();if(cursor_pending){ruch=cursor_latest.take(cx,cy);kursor_diag_consume(dirty_rects,dirty_count);}irq_restore(f);
        if(ruch){auto stamp=GraphicsPerf::take_input();grafika_prezentuj_kursor_w(cx,cy);GraphicsPerf::latency(stamp,GraphicsPerf::now());GraphicsPerf::add(GraphicsPerf::CursorPresents);++cursor_fast_present_count;}
        if(hpet_dostepny())perf_log(now);
        return;
    }
    if(!klatka_potrzebna){
        int cx=0,cy=0;bool ruch=false;
        f=irq_off();if(cursor_pending){ruch=cursor_latest.take(cx,cy);kursor_diag_consume(dirty_rects,dirty_count);}irq_restore(f);
        if(ruch){auto stamp=GraphicsPerf::take_input();grafika_prezentuj_kursor_w(cx,cy);GraphicsPerf::latency(stamp,GraphicsPerf::now());GraphicsPerf::add(GraphicsPerf::CursorPresents);++cursor_fast_present_count;}
        if(hpet_dostepny())perf_log(now);
        return;
    }

    // Own the reusable damage snapshot before consuming pending state. This
    // keeps 256 sparse regions in BSS rather than on the 16 KiB kernel stack;
    // a nested compositor call leaves all pending work for its owner.
    GuardSkladania guard;if(!guard.aktywny())return;
    if(hpet_dostepny())nastepna_klatka_ns=now>UINT64_MAX-odstep_klatki_ns?UINT64_MAX:now+odstep_klatki_ns;
    /* Geometria jest konsumowana dopiero przez klatke, dzieki czemu wiele
       MOVE pomiedzy dwiema klatkami zastepuje poprzednia pozycje. */
    apply_pending_geometry(-1);
    apply_pending_drag_overlay();
    bool drag_frame_work=false;
    f=irq_off();drag_frame_work=drag_frame_waiting;drag_frame_waiting=false;irq_restore(f);
    static GuiDirtyRect work[SKLADACZ_MAKS_DIRTY_RECT];uint32_t count=0;uint64_t generation_start;bool cursor_work=false;int cur_x=0,cur_y=0;
    f=irq_off();count=dirty_count;for(uint32_t i=0;i<count;++i)work[i]=dirty_rects[i];dirty_count=0;cursor_work=cursor_pending;cur_x=cursor_new_x;cur_y=cursor_new_y;cursor_pending=false;kursor_diag_consume(work,count);generation_start=dirty_generation;irq_restore(f);

    const uint64_t input_stamp=GraphicsPerf::take_input();
    const uint64_t start=hpet_dostepny()?czas_monotoniczny_us():0;LayerRenderInfo layers[MAKS_WARSTW];int layer_count=0;
    if(count)layer_count=snapshot_warstw(layers);
    int overlay_x=0,overlay_y=0,overlay_w=16,overlay_h=16;
    bool overlay_widoczny=false;
    grafika_pobierz_overlay_kursora(&overlay_x,&overlay_y,&overlay_w,
                                    &overlay_h,&overlay_widoczny);
    const GuiDirtyRect overlay_rect{overlay_x,overlay_y,overlay_w,overlay_h};
    kursor_diag_compose();
    grafika_rozpocznij_skladanie();uint64_t pixels=0;
    /* Faza A: wszystkie regiony trafiaja w calosci do scene backbufferu.
       Framebuffer nie jest dotykany podczas kosztownego compositingu. */
    const int sw=grafika_pobierz_szerokosc(),sh=grafika_pobierz_wysokosc();
    // One full first commit, rather than one GPU flush per initial dirty element.
    if(count&&PrezentacjaStartu::wymaga_pelnej()) {
        work[0]={0,0,sw,sh};count=1;
    }
    for(uint32_t ri=0;ri<count;++ri){
        const GuiDirtyRect&r=work[ri];
        pixels+=rect_area(r);
        grafika_odtworz_tlo_regionu(r.x,r.y,r.width,r.height);
        for(int li=0;li<layer_count;++li) {
            zloz_snapshot_region(layers[li],r);
            // Audio never takes compositor, screen, or GPU locks.
            hda_wykonaj_zaplanowana_prace_odroczona();
        }
        zloz_pasek_zadan(layers,layer_count,r);
        rysuj_drag_overlay_region(r);
        zloz_popup_aplikacji(layers,layer_count,r);
        if(system_overlay.otwarty){
            for(int li=0;li<layer_count;++li)
                if(layers[li].pid==system_overlay.pid){
                    GuiDirtyRect o=system_overlay.rect;
                    int x0=o.x>r.x?o.x:r.x,y0=o.y>r.y?o.y:r.y,x1=o.x+o.width<r.x+r.width?o.x+o.width:r.x+r.width,y1=o.y+o.height<r.y+r.height?o.y+o.height:r.y+r.height;
                    if(x0<x1&&y0<y1){GuiDirtyRect clip{x0,y0,x1-x0,y1-y0};zloz_snapshot_region(layers[li],clip);}
                    break;
                }
        }
        grafika_naloz_okno_terminala_region(r.x,r.y,r.width,r.height);
    }
    /*
     * Keep exact regions for composition but reduce VirtIO transfer count.
     * The backbuffer already contains the correct pixels in any small gap
     * introduced by this present-only merge.
     */
    static GuiDirtyRect present_work[SKLADACZ_MAKS_DIRTY_RECT];
    for(uint32_t ri=0;ri<count;++ri)present_work[ri]=work[ri];
    const uint32_t present_count=coalesce_present_rects(present_work,count);
    bool dirty_przecina_kursor=false;
    if(overlay_widoczny)for(uint32_t ri=0;ri<present_count;++ri){
        if(rect_przecina(present_work[ri],overlay_rect)){dirty_przecina_kursor=true;break;}
    }
    const uint64_t compose_end=hpet_dostepny()?czas_monotoniczny_us():0;
    gui_perf_add(0,GP_COMPOSE_NS,(compose_end>=start?compose_end-start:0)*1000);
    /* Faza B: prezentujemy dopiero gotowe wiersze, a kursor nakladamy raz,
       jako ostatni overlay. Scene backbuffer pozostaje bez kursora. */
    int cursor_x=0,cursor_y=0;
    if(cursor_work){cursor_x=cur_x;cursor_y=cur_y;}
    else{grafika_pobierz_pozycje_kursora(&cursor_x,&cursor_y);}
    /* Scene nigdy nie zawiera kursora. Bez ruchu myszy overlay pozostaje
       nietkniety, dopoki dirty faktycznie nie przecina jego 16x16. */
    if(cursor_work||dirty_przecina_kursor||!overlay_widoczny){
        grafika_prezentuj_scene_z_kursorem(present_work,present_count,cursor_x,cursor_y);++cursor_fast_present_count;
#if BURSZTYN_DEBUG_GUI_PERF
        if(dirty_przecina_kursor)++cursor_reoverlay_after_dirty;
#endif
    }
    else for(uint32_t ri=0;ri<present_count;++ri){const auto& r=present_work[ri];grafika_prezentuj_region(r.x,r.y,r.width,r.height);hda_wykonaj_zaplanowana_prace_odroczona();}
    grafika_zakoncz_scene();
    hda_wykonaj_zaplanowana_prace_odroczona();
    /*
     * A scene generation advances only after the cursor-free scene has been
     * composed and submitted. CursorMotion alone never changes this value.
     */
    if(count) {
        uint64_t committed = scene_committed_generation + 1;
        if(committed == 0) committed = 1;
        scene_committed_generation = committed;
    }
    if(drag_frame_work)++drag_frames_presented;
    MoveTrace::compose();
    const uint64_t present_end=hpet_dostepny()?czas_monotoniczny_us():0;
#if BURSZTYN_DIAG_RESIZE_LATENCY
    if(count&&g_rl_pub_us){char b[128]={};size_t k=0;
        perf_txt(b,sizeof(b),&k,"[RESIZE-LAT] pid=");perf_num(b,sizeof(b),&k,g_rl_pub_pid);
        perf_txt(b,sizeof(b),&k," publish_to_presented_us=");perf_num(b,sizeof(b),&k,static_cast<uint32_t>(present_end-g_rl_pub_us));
        perf_txt(b,sizeof(b),&k," compose_us=");perf_num(b,sizeof(b),&k,static_cast<uint32_t>(compose_end-start));
        perf_txt(b,sizeof(b),&k," present_us=");perf_num(b,sizeof(b),&k,static_cast<uint32_t>(present_end-compose_end));
        wypisz_log(b);g_rl_pub_us=0;}
#endif
#if BURSZTYN_DIAG_BOOT
    static bool logged_first_compose = false;
    if (!logged_first_compose && count > 0) {
        logged_first_compose = true;
        char cmsg[128]{}; size_t cp = 0;
        perf_txt(cmsg, sizeof(cmsg), &cp, "[BOOT-TELEMETRY] first_full_compose_time_us=");
        perf_num(cmsg, sizeof(cmsg), &cp, static_cast<uint32_t>(compose_end));
        perf_txt(cmsg, sizeof(cmsg), &cp, " first_full_flush_time_us=");
        perf_num(cmsg, sizeof(cmsg), &cp, static_cast<uint32_t>(present_end));
        perf_txt(cmsg, sizeof(cmsg), &cp, " framebuffer_generation=");
        perf_num(cmsg, sizeof(cmsg), &cp, dirty_generation);
        wypisz_log(cmsg);
    }
#endif
    if(count) zakoncz_snapshot();
    ++licznik_klatek;
    gui_perf_frame_presented();
#if BURSZTYNDIAGSPLASHTIMING || BURSZTYNDIAGSPLASHFIRSTFRAME
    powitanie_diag_prezentacja();
#endif
    suma_dirty_px+=pixels;
    suma_rect+=count+(cursor_work?2U:0U);
    if(pixels>maks_dirty_px)maks_dirty_px=pixels;
    const bool pelny_compose=count==1U&&work[0].x==0&&work[0].y==0&&
        work[0].width>=sw&&work[0].height>=sh;
    GraphicsPerf::frame(present_end*1000,(compose_end-start)*1000,(present_end-compose_end)*1000,pixels,count,input_stamp);
    if(pelny_compose)GraphicsPerf::add(GraphicsPerf::FullFrames);
    if(pelny_compose)++licznik_full;else if(count!=0U)++licznik_region;
    /* Nowe dirty powstale podczas klatki pozostaly w kolejce. Generation
       sluzy jako jawna kontrola, ze nie wolno ich skasowac na koncu. */
    f=irq_off();bool newer=dirty_generation!=generation_start;irq_restore(f);(void)newer;
    if(hpet_dostepny()){uint64_t compose=compose_end>=start?compose_end-start:0;uint64_t present=present_end>=compose_end?present_end-compose_end:0;suma_compose_us+=compose;suma_present_us+=present;if(compose>maks_compose_us)maks_compose_us=compose;if(present>maks_present_us)maks_present_us=present;perf_log(present_end*1000ULL);}
}

static void podnies_jedna_warstwe(int pid) {
    warstwa_obrazu* cel = pobierz_warstwe(pid);
    if (!cel || cel->z_order <= 0) return; /* pulpit pozostaje na dole */
    int maks = cel->z_order;
    for (int i=1;i<MAKS_WARSTW;++i) {
        warstwa_obrazu* w=pobierz_warstwe(i);
        if (w && w->z_order>0 && w->z_order>maks) maks=w->z_order;
    }
    if (maks < 30000) cel->z_order=maks+1;
    else {
        int kolejny=100;
        bool uzyte[MAKS_WARSTW]={};
        for (int n=0;n<MAKS_WARSTW;++n) {
            int best=-1;
            for(int i=1;i<MAKS_WARSTW;++i) {
                warstwa_obrazu* w=pobierz_warstwe(i);
                if(!uzyte[i]&&w&&w->z_order>0&&
                   (best<0||w->z_order<tablica_warstw[best].z_order))
                    best=i;
            }
            if(best<0) break;
            uzyte[best]=true;
            tablica_warstw[best].z_order=kolejny++;
        }
        cel->z_order=kolejny;
    }
    skladacz_obrazu_oznacz_dirty_rect(cel->x,cel->y,cel->szerokosc,cel->wysokosc);
}

void skladacz_obrazu_podnies_warstwe(int pid) {
    podnies_jedna_warstwe(pid);
    // Okna podrzedne zostaja NAD wlascicielem (kazde podniesienie wlasciciela podnosi tez jego dzieci).
    int dzieci[MAKS_DZIECI_OKNA] = {};
    const size_t n = okna_podrzedne_dzieci ? okna_podrzedne_dzieci(pid, dzieci, MAKS_DZIECI_OKNA) : 0;
    for (size_t i = 0; i < n; ++i) if (dzieci[i] != pid) podnies_jedna_warstwe(dzieci[i]);
}

bool skladacz_obrazu_ustaw_tytul(int pid, const char* tytul) {
    if (!pid_poprawny(pid) || !tytul || !warstwa_bufor_spojny(pid)) return false;
    bool zmieniony = false;
    uint32_t i = 0;
    for (; i + 1U < sizeof(tytul_okna[pid]) && tytul[i] != '\0'; ++i) {
        if (tytul_okna[pid][i] != tytul[i]) zmieniony = true;
        tytul_okna[pid][i] = tytul[i];
    }
    if (tytul_okna[pid][i] != '\0') zmieniony = true;
    tytul_okna[pid][i] = '\0';
    if(zmieniony){title_coverage[pid].width=title_coverage[pid].height=0;skladacz_obrazu_odswiez_dekoracje();}
    return zmieniony;
}

/* Menedzer zadan: bajty bufora warstwy okna procesu (pamiec jadra zwalniana razem z procesem). */
uint64_t skladacz_obrazu_bajty_warstw_razem() {
    return __atomic_load_n(&zajete_bajty_warstw, __ATOMIC_ACQUIRE);
}

uint64_t skladacz_obrazu_bajty_warstwy(int pid) {
    if (pid < 0 || pid >= static_cast<int>(MAKS_WARSTW)) return 0;
    return __atomic_load_n(&rozmiar_alokacji_warstwy[pid], __ATOMIC_ACQUIRE);
}

uint64_t skladacz_obrazu_id_okna(int pid) {
    if (!pid_poprawny(pid) || !warstwa_bufor_spojny(pid)) return 0;
    return (static_cast<uint64_t>(generacja_okna[pid]) << 32U) |
           static_cast<uint32_t>(pid);
}

static uint64_t epoka_tresci_warstw=1;
static void zmieniono_tresc_warstw(){__atomic_add_fetch(&epoka_tresci_warstw,1ULL,__ATOMIC_RELEASE);}
uint64_t skladacz_obrazu_epoka_tresci(){return __atomic_load_n(&epoka_tresci_warstw,__ATOMIC_ACQUIRE);}

bool skladacz_obrazu_tresc_zachowana_po_zmianie_rozmiaru(int pid){
    return pid_poprawny(pid) && tresc_zachowana[pid] && !klatka_gotowa[pid];
}
// Weak: testy hosta linkuja kompozytor bez loadera/grafiki.
extern "C" __attribute__((weak)) void loader_perf_pierwsza_klatka(int pid);
bool skladacz_obrazu_publikuj_klatke(int pid) {
    if (!pid_poprawny(pid) || !warstwa_bufor_spojny(pid)) return false;
    if (klatka_gotowa[pid]) return false;
    klatka_gotowa[pid] = true;
    tresc_zachowana[pid] = false;
#if BURSZTYN_DIAG_RESIZE_LATENCY
    if(g_rl_geom_us[pid]){const uint64_t n=czas_monotoniczny_us();char b[96]={};size_t k=0;
        perf_txt(b,sizeof(b),&k,"[RESIZE-LAT] pid=");perf_num(b,sizeof(b),&k,pid);
        perf_txt(b,sizeof(b),&k," app_redraw_us=");perf_num(b,sizeof(b),&k,static_cast<uint32_t>(n-g_rl_geom_us[pid]));
        wypisz_log(b);g_rl_pub_us=n;g_rl_pub_pid=pid;g_rl_geom_us[pid]=0;}
#endif
    if (loader_perf_pierwsza_klatka) loader_perf_pierwsza_klatka(pid);
    if (widocznosc_warstwy[pid]) {
        const auto& w = tablica_warstw[pid];
        skladacz_obrazu_oznacz_dirty_rect(w.x, w.y, w.szerokosc, w.wysokosc);
    }
    return true;
}

bool skladacz_obrazu_czy_widoczna(int pid) {
    return warstwa_ma_spojny_bufor(pid);
}

static bool minimalizuj_jedna_warstwe(int pid) {
    if (!pid_poprawny(pid) || !warstwa_bufor_spojny(pid) ||
        !widocznosc_warstwy[pid]) return false;
    warstwa_obrazu& w = tablica_warstw[pid];
    PendingGeometry p_geom{};
    {
        const uint64_t f=irq_off();
        if(pending_geometry[pid].pending){
            p_geom=pending_geometry[pid];
            pending_geometry[pid]={};
        }
        irq_restore(f);
    }
    widocznosc_warstwy[pid] = false;
    if (visual_popup.pid == pid)
        skladacz_obrazu_ustaw_popup_aplikacji(pid, false, 0, 0, 0, 0, true);
    if (application_popup.pid == pid)
        skladacz_obrazu_ustaw_popup_aplikacji(pid, false, 0, 0, 0, 0);
    if (drag_overlay.pid == pid ||
        (pending_drag_overlay.pending && pending_drag_overlay.pid == pid))
        skladacz_obrazu_ustaw_drag_overlay(pid, false, 0, 0);
    stan_okna[pid] = GUI_OKNO_ZMINIMALIZOWANE;
    if (p_geom.pending) {
        w.x = p_geom.x; w.y = p_geom.y;
        skladacz_obrazu_oznacz_dirty_rect(p_geom.old_x, p_geom.old_y, p_geom.width, p_geom.height);
        skladacz_obrazu_oznacz_dirty_rect(p_geom.x, p_geom.y, p_geom.width, p_geom.height);
    } else {
        skladacz_obrazu_oznacz_dirty_rect(w.x, w.y, w.szerokosc, w.wysokosc);
    }
    return true;
}

bool skladacz_obrazu_minimalizuj(int pid) {
    const bool ok = minimalizuj_jedna_warstwe(pid);
    if (!ok) return false;
    int dzieci[MAKS_DZIECI_OKNA] = {};
    const size_t n = okna_podrzedne_dzieci ? okna_podrzedne_dzieci(pid, dzieci, MAKS_DZIECI_OKNA) : 0;
    for (size_t i = 0; i < n; ++i) if (dzieci[i] != pid) (void)minimalizuj_jedna_warstwe(dzieci[i]);
    return true;
}

static void przywroc_jedna_warstwe(int pid) {
    widocznosc_warstwy[pid] = true;
    if (stan_okna[pid] == GUI_OKNO_ZMINIMALIZOWANE)
        stan_okna[pid] = GUI_OKNO_NORMALNE;
    const warstwa_obrazu& w = tablica_warstw[pid];
    skladacz_obrazu_oznacz_dirty_rect(w.x, w.y, w.szerokosc, w.wysokosc);
}

bool skladacz_obrazu_przywroc(uint64_t window_id) {
    const int pid = static_cast<int>(static_cast<uint32_t>(window_id));
    const uint32_t generation = static_cast<uint32_t>(window_id >> 32U);
    if (!pid_poprawny(pid) || generation == 0 ||
        generacja_okna[pid] != generation || !warstwa_bufor_spojny(pid))
        return false;
    przywroc_jedna_warstwe(pid);
    int dzieci[MAKS_DZIECI_OKNA] = {};
    const size_t n = okna_podrzedne_dzieci ? okna_podrzedne_dzieci(pid, dzieci, MAKS_DZIECI_OKNA) : 0;
    for (size_t i = 0; i < n; ++i)
        if (dzieci[i] != pid && pid_poprawny(dzieci[i]) && warstwa_bufor_spojny(dzieci[i])) przywroc_jedna_warstwe(dzieci[i]);
    return true;
}

uint32_t skladacz_obrazu_snapshot_okien(GuiOknoInfo* out, uint32_t max,
                                        int aktywny_pid) {
    if (!out || max == 0) return 0;
    uint32_t count = 0;
    for (int pid = 1; pid < MAKS_WARSTW && count < max; ++pid) {
        if (!warstwa_bufor_spojny(pid)) continue;
        const warstwa_obrazu& w = tablica_warstw[pid];
        GuiOknoInfo& o = out[count++];
        o = {};
        o.window_id = skladacz_obrazu_id_okna(pid);
        o.pid = pid;
        o.generation = generacja_okna[pid];
        o.stan = stan_okna[pid];
        o.widoczne = warstwa_ma_spojny_bufor(pid) ? 1U : 0U;
        o.aktywne = pid == aktywny_pid ? 1U : 0U;
        o.x = w.x; o.y = w.y; o.szerokosc = w.szerokosc; o.wysokosc = w.wysokosc;
        o.nad_paskiem = nad_paskiem_flaga[pid] ? 1U : 0U;
        for (uint32_t i = 0; i < sizeof(o.tytul); ++i) o.tytul[i] = tytul_okna[pid][i];
    }
    return count;
}

void skladacz_obrazu_ustaw_overlay(int pid, bool otwarty,
                                   int x, int y, int szer, int wys) {
    const GuiDirtyRect stary = system_overlay.rect;
    const bool byl = system_overlay.otwarty;
    if (!otwarty) {
        system_overlay = {false, -1, {0, 0, 0, 0}};
    } else if (pid_poprawny(pid) && warstwa_ma_spojny_bufor(pid) &&
               szer > 0 && wys > 0) {
        system_overlay = {true, pid, {x, y, szer, wys}};
    } else {
        return;
    }
    if (byl) skladacz_obrazu_oznacz_dirty_rect(stary.x, stary.y,
                                                stary.width, stary.height);
    if (system_overlay.otwarty)
        skladacz_obrazu_oznacz_dirty_rect(x, y, szer, wys);
}

int skladacz_obrazu_overlay_pod_punktem(int x, int y) {
    (void)x;
    (void)y;
    /* Otwarty popup jest modalny dla pierwszego MOUSE_DOWN. Dzieki temu
       klik poza nim zamyka popup i nie jest dostarczany drugi raz aplikacji. */
    if (system_overlay.otwarty) return system_overlay.pid;
    if (popup_aplikacji_spojny() && !application_popup.bez_wejscia) return application_popup.pid;
    return -1;
}

const char* skladacz_obrazu_pasek_opis(int wynik) {
    switch (wynik) {
        case SKLADACZ_PASEK_OK: return "ok";
        case SKLADACZ_PASEK_ZLY_PID: return "nieprawidlowy pid warstwy";
        case SKLADACZ_PASEK_BRAK_KLATKI: return "warstwa bez opublikowanej klatki";
        case SKLADACZ_PASEK_ZLY_ROZMIAR: return "nieprawidlowy rozmiar";
        case SKLADACZ_PASEK_ZLA_POZYCJA: return "nieprawidlowa pozycja";
        case SKLADACZ_PASEK_INNY_WLASCICIEL: return "pasek nalezy do innego procesu";
        default: return "nieznany";
    }
}

int skladacz_obrazu_ustaw_pasek(int pid, bool otwarty, int x, int y, int szer, int wys) {
    const GuiDirtyRect stary = taskbar_overlay.rect;
    const bool byl = taskbar_overlay.otwarty;
    if (!otwarty) {
        if (taskbar_overlay.otwarty && taskbar_overlay.pid != pid)
            return SKLADACZ_PASEK_INNY_WLASCICIEL;                              // tylko wlasciciel zamyka
        taskbar_overlay = {false, -1, {0, 0, 0, 0}};
    } else {
        if (!pid_poprawny(pid)) return SKLADACZ_PASEK_ZLY_PID;
        if (taskbar_overlay.otwarty && taskbar_overlay.pid != pid) return SKLADACZ_PASEK_INNY_WLASCICIEL;
        if (szer <= 0 || wys <= 0 || szer > 16384 || wys > 4096) return SKLADACZ_PASEK_ZLY_ROZMIAR;
        if (x <= -16384 || y <= -16384 || x >= 16384 || y >= 16384) return SKLADACZ_PASEK_ZLA_POZYCJA;
        if (!warstwa_ma_spojny_bufor(pid)) return SKLADACZ_PASEK_BRAK_KLATKI;
        taskbar_overlay = {true, pid, {x, y, szer, wys}};
    }
    if (byl) skladacz_obrazu_oznacz_dirty_rect(stary.x, stary.y, stary.width, stary.height);
    if (taskbar_overlay.otwarty) skladacz_obrazu_oznacz_dirty_rect(x, y, szer, wys);
    return SKLADACZ_PASEK_OK;
}

bool skladacz_obrazu_pasek_info(int* pid, int* x, int* y, int* szer, int* wys) {
    if (!taskbar_overlay.otwarty) return false;
    if (pid) *pid = taskbar_overlay.pid;
    if (x) *x = taskbar_overlay.rect.x;
    if (y) *y = taskbar_overlay.rect.y;
    if (szer) *szer = taskbar_overlay.rect.width;
    if (wys) *wys = taskbar_overlay.rect.height;
    return true;
}

bool skladacz_obrazu_nad_paskiem(int pid) {
    return pid_poprawny(pid) && nad_paskiem_flaga[pid];
}

uint32_t skladacz_obrazu_wylacz_wszystkie_nad_paskiem() {
    uint32_t cofniete = 0;
    for (int pid = 1; pid < MAKS_WARSTW; ++pid) {
        if (!nad_paskiem_flaga[pid]) continue;
        nad_paskiem_flaga[pid] = false;
        ++cofniete;
        if (pid_poprawny(pid) && warstwa_ma_spojny_bufor(pid)) {
            const warstwa_obrazu& w = tablica_warstw[pid];
            skladacz_obrazu_oznacz_dirty_rect(w.x, w.y, w.szerokosc, w.wysokosc);
        }
    }
    if (cofniete && taskbar_overlay.otwarty)
        skladacz_obrazu_oznacz_dirty_rect(taskbar_overlay.rect.x, taskbar_overlay.rect.y,
                                          taskbar_overlay.rect.width, taskbar_overlay.rect.height);
    return cofniete;
}

bool skladacz_obrazu_ustaw_nad_paskiem(uint64_t window_id, bool wlaczone) {
    const int pid = static_cast<int>(static_cast<uint32_t>(window_id));
    // window_id zawiera generacje: nieaktualny identyfikator nie zmienia stanu cudzego okna.
    if (!pid_poprawny(pid) || !warstwa_ma_spojny_bufor(pid) || skladacz_obrazu_id_okna(pid) != window_id) return false;
    if (taskbar_overlay.otwarty && taskbar_overlay.pid == pid) return false;         // sam pasek nie jest oknem
    if (nad_paskiem_flaga[pid] == wlaczone) return true;
    nad_paskiem_flaga[pid] = wlaczone;
    const warstwa_obrazu& w = tablica_warstw[pid];
    skladacz_obrazu_oznacz_dirty_rect(w.x, w.y, w.szerokosc, w.wysokosc);
    if (taskbar_overlay.otwarty)
        skladacz_obrazu_oznacz_dirty_rect(taskbar_overlay.rect.x, taskbar_overlay.rect.y,
                                          taskbar_overlay.rect.width, taskbar_overlay.rect.height);
    return true;
}

bool skladacz_obrazu_ustaw_popup_aplikacji(int pid, bool otwarty,
                                           int x, int y, int szer, int wys,
                                           bool bez_wejscia) {
    auto& application_popup = bez_wejscia ? visual_popup : ::application_popup;
    if (!pid_poprawny(pid)) return false;
    if (!otwarty) {
        if (application_popup.otwarty) {
            if (application_popup.pid != pid) return false;
            const ApplicationPopupState stary = application_popup;
            if (stary.tlo) bufor_grafiki_zwolnij(stary.tlo);
            application_popup = {
                false, -1, 0, {0, 0, 0, 0}, nullptr, 0, false};
            skladacz_obrazu_oznacz_dirty_rect(stary.rect.x, stary.rect.y,
                                              stary.rect.width, stary.rect.height);
            skladacz_obrazu_obsluz_dirty();
        }
        return true;
    }

    if (!warstwa_ma_spojny_bufor(pid) || szer <= 0 || wys <= 0) return false;
    if (szer > 2048 || wys > 2048) return false;
    const uint64_t piksele = static_cast<uint64_t>(static_cast<uint32_t>(szer)) *
                              static_cast<uint32_t>(wys);
    if (piksele == 0 || piksele > 4ULL * 1024ULL * 1024ULL) return false;

    // Zezwalaj na czesciowe wykraczanie poza ekran podczas przesuwania dialogu
    if (x < -2048 || y < -2048 || x > 4096 || y > 4096) return false;

    // Interaktywny popup innego procesu zastepuje czysto wizualny dymek - ale
    // dopiero po walidacji i udanej alokacji, zeby odrzucone zadanie nie
    // zmienialo widocznego stanu. Kazdy inny cudzy popup: odmowa bez zmian.
    const bool wypiera_dymek = !bez_wejscia && application_popup.otwarty &&
                               application_popup.pid != pid && application_popup.bez_wejscia;
    if (application_popup.otwarty && !wypiera_dymek) {
        if (application_popup.pid != pid) return false;

        // Atomowe przemieszczenie: jesli rozmiar sie nie zmienil, zachowujemy bufor pikseli!
        if (application_popup.rect.width == szer &&
            application_popup.rect.height == wys &&
            application_popup.tlo != nullptr) {

            application_popup.bez_wejscia = bez_wejscia;
            if (application_popup.rect.x == x && application_popup.rect.y == y) {
                return true;
            }

            const GuiDirtyRect stary_rect = application_popup.rect;
            application_popup.rect.x = x;
            application_popup.rect.y = y;
            application_popup.generacja = generacja_okna[pid];

            skladacz_obrazu_oznacz_dirty_rect(stary_rect.x, stary_rect.y,
                                              stary_rect.width, stary_rect.height);
            skladacz_obrazu_oznacz_dirty_rect(x, y, szer, wys);
            skladacz_obrazu_obsluz_dirty();
            return true;
        }

        // Inny rozmiar: zwalniamy poprzedni bufor
        const ApplicationPopupState stary = application_popup;
        if (stary.tlo) bufor_grafiki_zwolnij(stary.tlo);
        application_popup = {
            false, -1, 0, {0, 0, 0, 0}, nullptr, 0, false};
        skladacz_obrazu_oznacz_dirty_rect(stary.rect.x, stary.rect.y,
                                          stary.rect.width, stary.rect.height);
    }

    uint32_t* tlo = static_cast<uint32_t*>(bufor_grafiki_alokuj(piksele * sizeof(uint32_t)));
    if (!tlo) return false;
    for (uint64_t i = 0; i < piksele; ++i) tlo[i] = SKLADACZ_PIKSEL_PRZEZROCZYSTY;
    if (wypiera_dymek) {
        const ApplicationPopupState stary = application_popup;
        if (stary.tlo) bufor_grafiki_zwolnij(stary.tlo);
        skladacz_obrazu_oznacz_dirty_rect(stary.rect.x, stary.rect.y,
                                          stary.rect.width, stary.rect.height);
    }
    application_popup = {true, pid, generacja_okna[pid],
                         {x, y, szer, wys}, tlo, piksele, bez_wejscia};
    skladacz_obrazu_oznacz_dirty_rect(x, y, szer, wys);
    skladacz_obrazu_obsluz_dirty();
    return true;
}

bool skladacz_obrazu_blit_popup(int pid, int x, int y, int szer, int wys,
                                const uint32_t* src) {
    // Popupy UI publikują cały zarejestrowany prostokąt. Rozdzielamy bufor
    // wizualny i interaktywny bez nowego ABI i bez dostępu do cudzego PID.
    auto& application_popup = visual_popup.otwarty && visual_popup.pid == pid &&
        x == visual_popup.rect.x && y == visual_popup.rect.y &&
        szer == visual_popup.rect.width && wys == visual_popup.rect.height
        ? visual_popup : ::application_popup;
    if (!src || !application_popup.otwarty || application_popup.pid != pid ||
        !application_popup.tlo) return false;
    const GuiDirtyRect& p = application_popup.rect;
    int x0 = x > p.x ? x : p.x, y0 = y > p.y ? y : p.y;
    int x1 = x + szer < p.x + p.width ? x + szer : p.x + p.width;
    int y1 = y + wys < p.y + p.height ? y + wys : p.y + p.height;
    if (x0 >= x1 || y0 >= y1) return false;
    {
#ifndef BURSZTYN_COMPOSITOR_HOST_TEST
        OknoUzytkownika access(src,size_t(szer)*size_t(wys)*sizeof(uint32_t));
#endif
    for (int py = y0; py < y1; ++py) for (int px = x0; px < x1; ++px) {
        uint32_t v = src[static_cast<uint64_t>(py-y)*szer + (px-x)];
        application_popup.tlo[static_cast<uint64_t>(py-p.y)*p.width + (px-p.x)] = v;
    }
    }
    skladacz_obrazu_oznacz_dirty_rect(x0, y0, x1 - x0, y1 - y0);
    skladacz_obrazu_obsluz_dirty();
    return true;
}

void skladacz_obrazu_ustaw_drag_overlay(int pid, bool aktywny, int x, int y) {
    if (!pid_poprawny(pid)) return;
    uint64_t f = irq_off();
    const int wlasciciel = pending_drag_overlay.pending
        ? pending_drag_overlay.pid : drag_overlay.pid;
    if (!aktywny && wlasciciel != pid) {
        irq_restore(f);
        return;
    }
    if (pending_drag_overlay.pending) ++drag_moves_coalesced;
    pending_drag_overlay = {true, aktywny, aktywny ? pid : -1, x, y};
    ++drag_moves_received;
    irq_restore(f);
}

void skladacz_obrazu_debug_warstwy(const char* powod) {
#if BURSZTYN_DEBUG_GUI_LAYERS
    int total = 0, visible = 0;
    for (int i = 0; i < MAKS_WARSTW; ++i) {
        if (warstwa_ma_spojny_bufor(i)) {
            ++total;
            if (widocznosc_warstwy[i]) ++visible;
        }
    }
    char lb[64]{}; size_t ln = 0;
    perf_txt(lb, sizeof(lb), &ln, "[BWS] layers total=");
    perf_num(lb, sizeof(lb), &ln, static_cast<uint32_t>(total));
    perf_txt(lb, sizeof(lb), &ln, " visible=");
    perf_num(lb, sizeof(lb), &ln, static_cast<uint32_t>(visible));
    wypisz_log(lb);

    char b[192];size_t n=0;perf_txt(b,sizeof(b),&n,"[GUI-LAYERS] ");perf_txt(b,sizeof(b),&n,powod?powod:"");wypisz_log(b);
    for(int i=0;i<MAKS_WARSTW;++i){warstwa_obrazu*w=pobierz_warstwe(i);if(!w)continue;n=0;b[0]='\0';
        perf_txt(b,sizeof(b),&n,"pid=");perf_num(b,sizeof(b),&n,w->pid);perf_txt(b,sizeof(b),&n," x=");perf_num(b,sizeof(b),&n,(uint32_t)w->x);perf_txt(b,sizeof(b),&n," y=");perf_num(b,sizeof(b),&n,(uint32_t)w->y);perf_txt(b,sizeof(b),&n," w=");perf_num(b,sizeof(b),&n,w->szerokosc);perf_txt(b,sizeof(b),&n," h=");perf_num(b,sizeof(b),&n,w->wysokosc);perf_txt(b,sizeof(b),&n," z=");perf_num(b,sizeof(b),&n,(uint32_t)w->z_order);perf_txt(b,sizeof(b),&n," visible=1");wypisz_log(b);}
#else
    (void)powod;
#endif
}

void skladacz_stan_max(int pid,bool max){
    if(pid_poprawny(pid)&&stan_okna[pid]!=GUI_OKNO_ZMINIMALIZOWANE)
        stan_okna[pid]=max?GUI_OKNO_ZMAKSYMALIZOWANE:GUI_OKNO_NORMALNE;
}
bool skladacz_przygotuj_ekran(const DisplayGeometry& next,ZmianaWarstwEkranu* z){
    const int sw=next.width,sh=next.height,work_h=next.work_height;
    const auto previous=grafika_geometria_ekranu();
    if(!z||sw<=0||sh<=0||work_h<=0)return false;
    *z={};
    apply_pending_geometry(-1);
    uint64_t suma=0;
    for(int pid=1;pid<MAKS_WARSTW;++pid){
        auto* w=pobierz_warstwe(pid);if(!w)continue;
        auto& p=z->warstwy[pid];p.generacja=generacja_okna[pid];p.stara=*w;p.nowa=*w;
        p.stare_bajty=rozmiar_alokacji_warstwy[pid];
        const bool pulpit=w->z_order==0;
        int wmax=sw,hmax=pulpit?sh:work_h;
        GeometriaEkranu g=ekran_dopasuj({w->x,w->y,w->szerokosc,w->wysokosc},wmax,hmax,
            pulpit||stan_okna[pid]==GUI_OKNO_ZMAKSYMALIZOWANE);
        p.nowa.x=g.x;p.nowa.y=g.y;p.nowa.szerokosc=g.szer;p.nowa.wysokosc=g.wys;
        p.nowe_bajty=uint64_t(p.nowa.szerokosc)*p.nowa.wysokosc*4;
        suma+=p.nowe_bajty;
        if(suma>MAKS_PAMIEC_WARSTW) {skladacz_zakoncz_zmiane_ekranu(z,false);return false;}
        p.zmiana_bufora=true; // Pin old surface through confirmation, including same-sized windows.
        if(!p.zmiana_bufora)continue;
        p.nowa.bufor_pikseli=static_cast<uint32_t*>(bufor_grafiki_alokuj(p.nowe_bajty));
        if(!p.nowa.bufor_pikseli){skladacz_zakoncz_zmiane_ekranu(z,false);return false;}
        for(int y=0;y<p.nowa.wysokosc;++y)for(int x=0;x<p.nowa.szerokosc;++x)
            p.nowa.bufor_pikseli[size_t(y)*p.nowa.szerokosc+x]=pulpit?
                desktop_modeset_pixel(w->bufor_pikseli,w->szerokosc,w->wysokosc,previous,next,x,y):
                (x<w->szerokosc&&y<w->wysokosc?w->bufor_pikseli[size_t(y)*w->szerokosc+x]:0);
    }
    return true;
}
void skladacz_reset_ekranu(){
    powitanie_reset_ekranu();
    if(visual_popup.otwarty)skladacz_obrazu_ustaw_popup_aplikacji(visual_popup.pid,false,0,0,0,0,true);
    if(application_popup.otwarty)skladacz_obrazu_ustaw_popup_aplikacji(application_popup.pid,false,0,0,0,0);
    system_overlay={false,-1,{0,0,0,0}};drag_overlay={false,-1,0,0};pending_drag_overlay={};
    uint64_t f=irq_off();dirty_count=0;cursor_pending=false;
    scene_committed_generation=0;nastepna_klatka_ns=0;
    for(auto& p:pending_geometry)p={};
    irq_restore(f);skladacz_obrazu_oznacz_dirty();
}
void skladacz_zastosuj_ekran(ZmianaWarstwEkranu*z){
    zmieniono_tresc_warstw();
    for(int pid=1;pid<MAKS_WARSTW;++pid){auto&p=z->warstwy[pid];if(!p.generacja)continue;
        tablica_warstw[pid]=p.nowa;rozmiar_alokacji_warstwy[pid]=p.nowe_bajty;
        zajete_bajty_warstw=zajete_bajty_warstw-p.stare_bajty+p.nowe_bajty;
    }
    skladacz_reset_ekranu();
}
void skladacz_cofnij_ekran(ZmianaWarstwEkranu*z){
    zmieniono_tresc_warstw();
    for(int pid=1;pid<MAKS_WARSTW;++pid){auto&p=z->warstwy[pid];if(!p.generacja)continue;
        auto*w=pobierz_warstwe(pid);
        if(!w||generacja_okna[pid]!=p.generacja){if(p.zmiana_bufora)bufor_grafiki_zwolnij(p.stara.bufor_pikseli);p={};continue;}
        // A window may have resized while confirmation was pending.
        if(w->bufor_pikseli!=p.stara.bufor_pikseli)bufor_grafiki_zwolnij(w->bufor_pikseli);
        else if(p.zmiana_bufora)bufor_grafiki_zwolnij(p.nowa.bufor_pikseli);
        const int zorder=w->z_order;
        zajete_bajty_warstw=zajete_bajty_warstw-rozmiar_alokacji_warstwy[pid]+p.stare_bajty;
        *w=p.stara;w->z_order=zorder;rozmiar_alokacji_warstwy[pid]=p.stare_bajty;p={};
    }
    skladacz_reset_ekranu();
}
void skladacz_zakoncz_zmiane_ekranu(ZmianaWarstwEkranu* z, bool zastosowana) {
    if (!z) return;
    for (auto& p : z->warstwy) {
        if (p.generacja && p.zmiana_bufora) {
            bufor_grafiki_zwolnij(zastosowana ? p.stara.bufor_pikseli : p.nowa.bufor_pikseli);
        }
        p = {};
    }
}

bool skladacz_test_reset_ekranu(){
    skladacz_obrazu_oznacz_dirty_rect(8000,8000,500,500);
    skladacz_reset_ekranu();
    return dirty_count==1 && dirty_rects[0].x==0 && dirty_rects[0].y==0 &&
        dirty_rects[0].width==grafika_pobierz_szerokosc() && dirty_rects[0].height==grafika_pobierz_wysokosc() && !cursor_pending;
}

bool skladacz_obrazu_ksztalt_w_punkcie(int pid,int x,int y) {
    if(!ma_dekoracje(pid))return true;
    const auto& w=tablica_warstw[pid];
    return WindowShape(w.szerokosc,w.wysokosc,stan_okna[pid]==GUI_OKNO_ZMAKSYMALIZOWANE,
                       ekran_skala(),*motyw_pobierz_aktywny()).contains(x,y);
}
// Theme changes repaint complete corner bands, including a previous larger radius.
bool skladacz_obrazu_dekoracja_w_punkcie(int pid, int lx, int ly) {
    if (!ma_dekoracje(pid)) return false;
    const auto& w=tablica_warstw[pid];
    return WindowShape(w.szerokosc,w.wysokosc,stan_okna[pid]==GUI_OKNO_ZMAKSYMALIZOWANE,
                       ekran_skala(),*motyw_pobierz_aktywny()).frame(lx,ly);
}

void skladacz_obrazu_odswiez_dekoracje() {
    const int bar=ui_skaluj(28,ekran_skala()),edge=ui_skaluj(1,ekran_skala());
    for(int pid=1;pid<MAKS_WARSTW;++pid) {
        if(!warstwa_ma_spojny_bufor(pid) || !ma_dekoracje(pid)) continue;
        const auto& w=tablica_warstw[pid];
        skladacz_obrazu_oznacz_dirty_rect(w.x,w.y,w.szerokosc,bar);
        skladacz_obrazu_oznacz_dirty_rect(w.x,w.y+bar,edge,w.wysokosc-bar);
        skladacz_obrazu_oznacz_dirty_rect(w.x+w.szerokosc-edge,w.y+bar,edge,w.wysokosc-bar);
        skladacz_obrazu_oznacz_dirty_rect(w.x,w.y+w.wysokosc-bar,w.szerokosc,bar);
    }
}

bool skladacz_obrazu_ustaw_maske_tytulu(int pid,int w,int h,const uint8_t* alpha){
    if(!pid_poprawny(pid)||!warstwa_bufor_spojny(pid)||w<0||h<0||w>512||h>128)return false;
    auto& mask=title_coverage[pid];if(!w||!h){mask.width=mask.height=0;skladacz_obrazu_odswiez_dekoracje();return true;}if(!alpha)return false;
    uint32_t bytes=uint32_t(w*h);if(bytes>mask.capacity){auto* buffer=static_cast<uint8_t*>(kmalloc(bytes));if(!buffer)return false;kfree(mask.alpha);mask.alpha=buffer;mask.capacity=bytes;}
    /* SMAP: alpha[] nalezy do Ring 3 - odczyt wymaga okna AC. */
    OknoUzytkownika okno(alpha, bytes);
    for(uint32_t i=0;i<bytes;++i)mask.alpha[i]=alpha[i];mask.height=uint16_t(h);mask.width=uint16_t(w);skladacz_obrazu_odswiez_dekoracje();return true;
}
