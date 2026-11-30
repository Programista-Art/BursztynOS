/*
 * BRB - Faza 4C.2: blok przejscia (asembler x86-64, AT&T) + opakowanie C++. Opis kolejnosci: przejscie_4c.h.
 * Plik zawiera instrukcje uprzywilejowane i in/out - nie jest kompilowany w testach hosta (jak efi_main.cpp).
 *
 * Procedury wyjatkow: 32 krotkie procedury (wyrownane do 16 B: adres = brb_stuby + 16 * wektor) odkladaja kod
 * bledu 0 (gdy procesor go nie odklada - SDM 6.15) i numer wektora, po czym skacza do wspolnej procedury, ktora
 * wypisuje na COM1 (polling LSR z ograniczeniem prob, bez firmware, bez sterty) wektor, kod bledu, RIP, CS,
 * RFLAGS, RSP, CR2 i CR3, a potem zatrzymuje procesor (cli; hlt) bez powrotu. NMI pozostaja zablokowane, bo
 * procedura nie wykonuje iretq.
 */
#include "przejscie_4c.h"

#include <stddef.h>

static_assert(offsetof(brb::ParametryPrzejscia, idtr) == 16, "ParametryPrzejscia.idtr");
static_assert(offsetof(brb::ParametryPrzejscia, cr3) == 32, "ParametryPrzejscia.cr3");
static_assert(offsetof(brb::ParametryPrzejscia, flagi) == 72, "ParametryPrzejscia.flagi");
static_assert(offsetof(brb::ParametryPrzejscia, test_adres) == 88, "ParametryPrzejscia.test_adres");

#define BRB_STUB_BEZ_KODU(w) ".balign 16\n pushq $0\n pushq $" #w "\n jmp brb_wyjatek_wspolny\n"
#define BRB_STUB_Z_KODEM(w) ".balign 16\n pushq $" #w "\n jmp brb_wyjatek_wspolny\n"

asm(
    ".section .text.brb_przejscie,\"ax\",@progbits\n"
    ".balign 16\n"
    ".global brb_blok_poczatek\n .hidden brb_blok_poczatek\n"
    "brb_blok_poczatek:\n"
    ".global brb_przejscie_wejscie\n .hidden brb_przejscie_wejscie\n"
    "brb_przejscie_wejscie:\n"
    "    cli\n"
    "    cld\n"
    "    movq %rdi, %rbx\n"
    "    lgdt 0(%rbx)\n"
    "    leaq 1f(%rip), %rax\n"
    "    pushq $0x08\n"
    "    pushq %rax\n"
    "    lretq\n"
    "1:  movw $0x10, %ax\n"
    "    movw %ax, %ds\n"
    "    movw %ax, %es\n"
    "    movw %ax, %ss\n"
    "    xorl %eax, %eax\n"
    "    movw %ax, %fs\n"
    "    movw %ax, %gs\n"
    "    movw $0x18, %ax\n"
    "    ltr %ax\n"
    "    lidt 16(%rbx)\n"
    "    movq 32(%rbx), %r8\n"      // CR3 tablic przejscia
    "    movq 40(%rbx), %r9\n"      // szczyt stosu przejscia
    "    movq 48(%rbx), %r10\n"     // VA wejscie_jadra64
    "    movq 56(%rbx), %r11\n"     // PA kontraktu
    "    movq 64(%rbx), %r12\n"     // magic
    "    movq 72(%rbx), %r13\n"     // flagi
    "    movq 80(%rbx), %r14\n"     // akcja testowa
    "    movq 88(%rbx), %r15\n"     // adres testowy
    "    movq %r9, %rsp\n"
    "    testq $1, %r13\n"
    "    jz 2f\n"
    "    movl $0xC0000080, %ecx\n"
    "    rdmsr\n"
    "    orl $0x800, %eax\n"
    "    wrmsr\n"
    "2:  movq %r8, %cr3\n"
    "    testq $2, %r13\n"
    "    jz 3f\n"
    "    movq %cr4, %rax\n"
    "    andq $-131073, %rax\n"     // ~(1 << 17) PCIDE
    "    movq %rax, %cr4\n"
    "3:  testq $4, %r13\n"
    "    jz 4f\n"
    "    movq %cr4, %rax\n"
    "    movq %rax, %rdx\n"
    "    andq $-129, %rax\n"        // ~(1 << 7) PGE
    "    movq %rax, %cr4\n"
    "    movq %rdx, %cr4\n"
    "4:  testq $8, %r13\n"
    "    jz 5f\n"
    "    movq %cr0, %rax\n"
    "    orq $0x10000, %rax\n"      // WP
    "    movq %rax, %cr0\n"
    "5:\n"
#if defined(BRB_TEST_4C)
    "    testq %r14, %r14\n"
    "    jnz brb_test_akcja\n"
#endif
    "    movq %r12, %rdi\n"
    "    movq %r11, %rsi\n"
    "    xorl %ebp, %ebp\n"
    "    jmp *%r10\n"

    // ---- procedury wyjatkow ----
    ".balign 16\n"
    ".global brb_stuby\n .hidden brb_stuby\n"
    "brb_stuby:\n"
    BRB_STUB_BEZ_KODU(0) BRB_STUB_BEZ_KODU(1) BRB_STUB_BEZ_KODU(2) BRB_STUB_BEZ_KODU(3)
    BRB_STUB_BEZ_KODU(4) BRB_STUB_BEZ_KODU(5) BRB_STUB_BEZ_KODU(6) BRB_STUB_BEZ_KODU(7)
    BRB_STUB_Z_KODEM(8) BRB_STUB_BEZ_KODU(9) BRB_STUB_Z_KODEM(10) BRB_STUB_Z_KODEM(11)
    BRB_STUB_Z_KODEM(12) BRB_STUB_Z_KODEM(13) BRB_STUB_Z_KODEM(14) BRB_STUB_BEZ_KODU(15)
    BRB_STUB_BEZ_KODU(16) BRB_STUB_Z_KODEM(17) BRB_STUB_BEZ_KODU(18) BRB_STUB_BEZ_KODU(19)
    BRB_STUB_BEZ_KODU(20) BRB_STUB_Z_KODEM(21) BRB_STUB_BEZ_KODU(22) BRB_STUB_BEZ_KODU(23)
    BRB_STUB_BEZ_KODU(24) BRB_STUB_BEZ_KODU(25) BRB_STUB_BEZ_KODU(26) BRB_STUB_BEZ_KODU(27)
    BRB_STUB_BEZ_KODU(28) BRB_STUB_Z_KODEM(29) BRB_STUB_Z_KODEM(30) BRB_STUB_BEZ_KODU(31)
    ".balign 16\n"
    ".global brb_stub_inne\n .hidden brb_stub_inne\n"
    "brb_stub_inne:\n"
    "    pushq $0\n"
    "    pushq $0xFF\n"             // wektor >= 32 (nieoczekiwane przerwanie; IF = 0, wiec tylko INT n)
    "    jmp brb_wyjatek_wspolny\n"

    "brb_wyjatek_wspolny:\n"
    "    cli\n"
    "    movq %rsp, %rbx\n"         // [rbx]=wektor, +8 kod, +16 RIP, +24 CS, +32 RFLAGS, +40 RSP, +48 SS
    "    leaq brb_n_wyjatek(%rip), %rsi\n"  "    call brb_pisz\n"
    "    movq 0(%rbx), %rax\n"              "    call brb_hex\n"
    "    leaq brb_n_kod(%rip), %rsi\n"      "    call brb_pisz\n"
    "    movq 8(%rbx), %rax\n"              "    call brb_hex\n"
    "    leaq brb_n_rip(%rip), %rsi\n"      "    call brb_pisz\n"
    "    movq 16(%rbx), %rax\n"             "    call brb_hex\n"
    "    leaq brb_n_cs(%rip), %rsi\n"       "    call brb_pisz\n"
    "    movq 24(%rbx), %rax\n"             "    call brb_hex\n"
    "    leaq brb_n_rflagi(%rip), %rsi\n"   "    call brb_pisz\n"
    "    movq 32(%rbx), %rax\n"             "    call brb_hex\n"
    "    leaq brb_n_rsp(%rip), %rsi\n"      "    call brb_pisz\n"
    "    movq 40(%rbx), %rax\n"             "    call brb_hex\n"
    "    leaq brb_n_cr2(%rip), %rsi\n"      "    call brb_pisz\n"
    "    movq %cr2, %rax\n"                 "    call brb_hex\n"
    "    leaq brb_n_cr3(%rip), %rsi\n"      "    call brb_pisz\n"
    "    movq %cr3, %rax\n"                 "    call brb_hex\n"
    "    leaq brb_n_stop(%rip), %rsi\n"     "    call brb_pisz\n"
    "brb_stop:\n"
    "    cli\n"
    "    hlt\n"
    "    jmp brb_stop\n"

    // brb_pisz: RSI = lancuch zakonczony zerem.
    "brb_pisz:\n"
    "    movb (%rsi), %al\n"
    "    testb %al, %al\n"
    "    jz 9f\n"
    "    call brb_znak\n"
    "    incq %rsi\n"
    "    jmp brb_pisz\n"
    "9:  ret\n"
    // brb_hex: RAX = wartosc -> "0x" + 16 cyfr.
    "brb_hex:\n"
    "    movq %rax, %r8\n"
    "    movb $0x30, %al\n"   "    call brb_znak\n"
    "    movb $0x78, %al\n"   "    call brb_znak\n"
    "    movl $16, %r9d\n"
    "8:  rolq $4, %r8\n"
    "    movl %r8d, %eax\n"
    "    andl $15, %eax\n"
    "    leaq brb_cyfry(%rip), %rdx\n"
    "    movb (%rdx,%rax), %al\n"
    "    call brb_znak\n"
    "    decl %r9d\n"
    "    jnz 8b\n"
    "    ret\n"
    // brb_znak: AL -> COM1 (0x3F8), czekanie na THRE ograniczone (100000 prob).
    "brb_znak:\n"
    "    movb %al, %r10b\n"
    "    movl $100000, %ecx\n"
    "7:  movw $0x3FD, %dx\n"
    "    inb %dx, %al\n"
    "    testb $0x20, %al\n"
    "    jnz 6f\n"
    "    decl %ecx\n"
    "    jnz 7b\n"
    "6:  movw $0x3F8, %dx\n"
    "    movb %r10b, %al\n"
    "    outb %al, %dx\n"
    "    ret\n"

#if defined(BRB_TEST_4C)
    // ---- WYLACZNIE warianty diagnostyczne BRB_TEST_4C: akcje po przelaczeniu CR3 ----
    "brb_test_akcja:\n"
    "    leaq brb_n_test(%rip), %rsi\n"   "    call brb_pisz\n"
    "    movq %r14, %rax\n"               "    call brb_hex\n"
    "    leaq brb_n_nl(%rip), %rsi\n"     "    call brb_pisz\n"
    "    cmpq $1, %r14\n"   "    je 11f\n"
    "    cmpq $2, %r14\n"   "    je 12f\n"
    "    cmpq $3, %r14\n"   "    je 13f\n"
    "    cmpq $4, %r14\n"   "    je 14f\n"
    "    cmpq $5, %r14\n"   "    je 15f\n"
    "    cmpq $6, %r14\n"   "    je 16f\n"
    "    cmpq $7, %r14\n"   "    je 14f\n"     // #DF: bramka #GP nieobecna (ustawione przed przejsciem) -> #NP -> #DF
    "    cmpq $8, %r14\n"   "    je 18f\n"
    "    jmp brb_stop\n"
    // 1: znacznik po CR3 - stos (push/pop), odczyt kontraktu (tozsamosc), CR0/CR3/CR4/EFER.
    "11: movq $0x1122334455667788, %rax\n"
    "    pushq %rax\n"
    "    popq %rdx\n"
    "    cmpq %rax, %rdx\n"
    "    jne brb_stop\n"
    "    leaq brb_n_kontrakt(%rip), %rsi\n"  "    call brb_pisz\n"
    "    movq (%r11), %rax\n"                "    call brb_hex\n"
    "    leaq brb_n_cr0(%rip), %rsi\n"       "    call brb_pisz\n"
    "    movq %cr0, %rax\n"                  "    call brb_hex\n"
    "    leaq brb_n_cr3(%rip), %rsi\n"       "    call brb_pisz\n"
    "    movq %cr3, %rax\n"                  "    call brb_hex\n"
    "    leaq brb_n_cr4(%rip), %rsi\n"       "    call brb_pisz\n"
    "    movq %cr4, %rax\n"                  "    call brb_hex\n"
    "    leaq brb_n_efer(%rip), %rsi\n"      "    call brb_pisz\n"
    "    movl $0xC0000080, %ecx\n"
    "    rdmsr\n"
    "    shlq $32, %rdx\n"
    "    orq %rdx, %rax\n"                   "    call brb_hex\n"
    "    leaq brb_n_rspt(%rip), %rsi\n"      "    call brb_pisz\n"
    "    movq %rsp, %rax\n"                  "    call brb_hex\n"
    "    leaq brb_n_znacznik(%rip), %rsi\n"  "    call brb_pisz\n"
    "    jmp brb_stop\n"
    "12: ud2\n"
    "13: movq (%r15), %rax\n"            // odczyt strony straznika (niemapowanej)
    "    jmp brb_stop\n"
    "14: movabsq $0x8000000000000000, %rax\n"
    "    movq (%rax), %rax\n"            // adres niekanoniczny -> #GP
    "    jmp brb_stop\n"
    "15: movq $0x5A5A, (%r15)\n"         // zapis do strony tylko do odczytu (CR0.WP = 1)
    "    jmp brb_stop\n"
    "16: jmp *%r15\n"                    // pobranie instrukcji ze strony NX
    "18: leaq brb_n_nmi(%rip), %rsi\n"   "    call brb_pisz\n"
    "19: hlt\n"                          // IF = 0: tylko NMI budzi procesor
    "    jmp 19b\n"
    "brb_n_test: .asciz \"\\r\\n[BRB-4C] TEST: akcja po przelaczeniu CR3 = \"\n"
    "brb_n_nl: .asciz \"\\r\\n\"\n"
    "brb_n_kontrakt: .asciz \"[BRB-4C] TEST: kontrakt[0]=\"\n"
    "brb_n_cr0: .asciz \" CR0=\"\n"
    "brb_n_cr4: .asciz \" CR4=\"\n"
    "brb_n_efer: .asciz \" EFER=\"\n"
    "brb_n_rspt: .asciz \" RSP=\"\n"
    "brb_n_znacznik: .asciz \"\\r\\n[BRB-4C] TEST: znacznik przejscia OK (stos, kontrakt, rejestry) - zatrzymanie\\r\\n\"\n"
    "brb_n_nmi: .asciz \"[BRB-4C] TEST: oczekiwanie na NMI (hlt, IF=0)\\r\\n\"\n"
#endif
    "brb_n_wyjatek: .asciz \"\\r\\n[BRB-WYJATEK] wektor=\"\n"
    "brb_n_kod: .asciz \" kod=\"\n"
    "brb_n_rip: .asciz \" RIP=\"\n"
    "brb_n_cs: .asciz \" CS=\"\n"
    "brb_n_rflagi: .asciz \" RFLAGS=\"\n"
    "brb_n_rsp: .asciz \" RSP=\"\n"
    "brb_n_cr2: .asciz \" CR2=\"\n"
    "brb_n_cr3: .asciz \" CR3=\"\n"
    "brb_n_stop: .asciz \"\\r\\n[BRB-WYJATEK] zatrzymanie procesora (bez powrotu)\\r\\n\"\n"
    "brb_cyfry: .ascii \"0123456789ABCDEF\"\n"
    ".global brb_blok_koniec\n .hidden brb_blok_koniec\n"
    "brb_blok_koniec:\n"
    ".text\n");

extern "C" {
__attribute__((visibility("hidden"))) extern const uint8_t brb_blok_poczatek[];
__attribute__((visibility("hidden"))) extern const uint8_t brb_blok_koniec[];
__attribute__((visibility("hidden"))) extern const uint8_t brb_przejscie_wejscie[];
__attribute__((visibility("hidden"))) extern const uint8_t brb_stuby[];
__attribute__((visibility("hidden"))) extern const uint8_t brb_stub_inne[];
}

namespace brb {

uint64_t rozmiar_bloku_przejscia() {
    return uint64_t(reinterpret_cast<uintptr_t>(brb_blok_koniec) - reinterpret_cast<uintptr_t>(brb_blok_poczatek));
}

bool kopiuj_blok_przejscia(uint8_t* cel, uint64_t pa_kodu, uint64_t pojemnosc, OczekiwaniaSrodowiska* o,
                           uint64_t* wejscie_pa) {
    const uint64_t n = rozmiar_bloku_przejscia();
    if (!cel || !o || !wejscie_pa || n == 0 || n > pojemnosc) return false;
    const uintptr_t b = reinterpret_cast<uintptr_t>(brb_blok_poczatek);
    for (uint64_t i = 0; i < pojemnosc; ++i) cel[i] = i < n ? brb_blok_poczatek[i] : uint8_t(0xCC);   // reszta: int3
    const uint64_t stuby = reinterpret_cast<uintptr_t>(brb_stuby) - b;
    for (uint32_t w = 0; w < 32; ++w) o->adresy_wyjatkow[w] = pa_kodu + stuby + 16 * w;
    o->adres_innych = pa_kodu + (reinterpret_cast<uintptr_t>(brb_stub_inne) - b);
    o->kod_pa = pa_kodu;
    o->kod_dlugosc = pojemnosc;
    *wejscie_pa = pa_kodu + (reinterpret_cast<uintptr_t>(brb_przejscie_wejscie) - b);
    // Kopia identyczna z oryginalem (kontrola po zapisie).
    for (uint64_t i = 0; i < n; ++i) if (cel[i] != brb_blok_poczatek[i]) return false;
    return true;
}

StanProcesora odczytaj_stan_procesora() {
    StanProcesora s{};
    asm volatile("mov %%cr0, %0" : "=r"(s.cr0));
    asm volatile("mov %%cr3, %0" : "=r"(s.cr3));
    asm volatile("mov %%cr4, %0" : "=r"(s.cr4));
    uint32_t lo = 0, hi = 0;
    asm volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(0xC0000080U));
    s.efer = (uint64_t(hi) << 32) | lo;
    uint16_t cs = 0;
    asm volatile("mov %%cs, %0" : "=r"(cs));
    s.cs = cs;
    uint32_t a, b, c, d;
    auto cpuid = [&](uint32_t l, uint32_t sub) { asm volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(l), "c"(sub)); };
    cpuid(0, 0);
    const uint32_t maks = a;
    cpuid(1, 0);
    s.cpuid_1_edx = d;
    if (maks >= 7) { cpuid(7, 0); s.cpuid_7_ecx = c; }
    cpuid(0x80000000U, 0);
    s.cpuid_max_rozszerzony = a;
    if (a >= 0x80000001U) { cpuid(0x80000001U, 0); s.cpuid_80000001_edx = d; }
    if (s.cpuid_max_rozszerzony >= 0x80000008U) { cpuid(0x80000008U, 0); s.cpuid_80000008_eax = a; }
    return s;
}

void wykonaj_przejscie(uint64_t wejscie_pa, const ParametryPrzejscia* p) {
    using Wejscie = void (*)(const ParametryPrzejscia*);
    reinterpret_cast<Wejscie>(static_cast<uintptr_t>(wejscie_pa))(p);
    zatrzymaj_terminalnie();   // blok nie wraca; zabezpieczenie
}

void zatrzymaj_terminalnie() {
    for (;;) asm volatile("cli; hlt" ::: "memory");
}

}  // namespace brb
