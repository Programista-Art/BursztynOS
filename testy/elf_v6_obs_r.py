"""V6-OBS-R: SYNTETYCZNY ELF testowy (GNU as + ld, stale adresy fikstury kvm3) z .symtab i .debug_frame.

Wylacznie dla testow; nie jest artefaktem diagnostycznym. Uklad wzorowany na rzeczywistym V6 (diag6s5a_okno_audytu ->
call *%r12 -> czas_monotoniczny_ns -> movabs/call *%rax -> hpet_odczytaj_tick), przeniesiony na adresy fikstury
(OKNO = 0x12d400..0x12d440, stos jadra wokol RSP 0xD80000). Dodatkowo:
  obcy_wolajacy    - funkcja spoza okna wolajaca zegar przez call *%r12 (wywolanie zegara niezwiazane z oknem);
  okno: 'pulapka'  - movabs z osadzonym wzorcem e8 rel32 -> czas_monotoniczny_ns (adres 'powrotu' wewnatrz instrukcji);
  bez_cfi          - funkcja bez wpisu FDE (CFI nieobslugiwane);
  przed_oknem      - konczy sie 'call *%r12' tuz przed oknem: adres powrotu == poczatek okna, wywolujacym jest
                     przed_oknem (ra-1), a nie okno (ra) - semantyka adresu powrotu.
SYMBOLE: adresy z .symtab (nm) + ZNACZNIKI (adresy powrotu z tablicy .rodata.znaczniki pod 0x12d600 - etykiety lokalne .L,
aby nie przerywac liniowej deasemblacji funkcji symbolami wewnetrznymi)."""
import pathlib
import struct
import subprocess

ZNACZNIKI = ('hpet_ret', 'ns_ra', 'okno_ra1', 'okno_ra2', 'okno_pulapka', 'obcy_ra')

ASM = r'''
    .cfi_sections .debug_frame
    .section .text.zegar, "ax"
    .globl hpet_odczytaj_tick
    .type hpet_odczytaj_tick, @function
hpet_odczytaj_tick:
    .cfi_startproc
    movl $0x1234, %eax
.Lhpet_ret:
    ret
    .cfi_endproc
    .size hpet_odczytaj_tick, . - hpet_odczytaj_tick

    .p2align 4
    .globl czas_monotoniczny_ns
    .type czas_monotoniczny_ns, @function
czas_monotoniczny_ns:
    .cfi_startproc
    movabs $hpet_odczytaj_tick, %rax
    call *%rax
.Lns_ra:
    ret
    .cfi_endproc
    .size czas_monotoniczny_ns, . - czas_monotoniczny_ns

    .section .text.przed, "ax"
    .globl przed_oknem
    .type przed_oknem, @function
przed_oknem:
    .cfi_startproc
    nop
    pushq %r12
    .cfi_adjust_cfa_offset 8
    .cfi_offset %r12, -16
    movabs $czas_monotoniczny_ns, %r12
    call *%r12
    .cfi_endproc
    .size przed_oknem, . - przed_oknem

    .section .text.okno, "ax"
    .globl diag6s5a_okno_audytu
    .type diag6s5a_okno_audytu, @function
diag6s5a_okno_audytu:
    .cfi_startproc
    pushq %r12
    .cfi_adjust_cfa_offset 8
    .cfi_offset %r12, -16
    movabs $czas_monotoniczny_ns, %r12
    pushq %rbp
    .cfi_adjust_cfa_offset 8
    .cfi_offset %rbp, -24
    pushq %rbx
    .cfi_adjust_cfa_offset 8
    .cfi_offset %rbx, -32
    call *%r12
.Lokno_ra1:
    pause
    call *%r12
.Lokno_ra2:
    .byte 0x48, 0xb8, 0x90, 0xe8
    .long czas_monotoniczny_ns - (. + 4)
.Lokno_pulapka:
    .byte 0x90, 0x90
    popq %rbx
    .cfi_adjust_cfa_offset -8
    popq %rbp
    .cfi_adjust_cfa_offset -8
    popq %r12
    .cfi_adjust_cfa_offset -8
    ret
    .fill 0x40 - (. - diag6s5a_okno_audytu), 1, 0x90
    .cfi_endproc
    .size diag6s5a_okno_audytu, . - diag6s5a_okno_audytu

    .section .text.obcy, "ax"
    .globl obcy_wolajacy
    .type obcy_wolajacy, @function
obcy_wolajacy:
    .cfi_startproc
    pushq %r12
    .cfi_adjust_cfa_offset 8
    .cfi_offset %r12, -16
    movabs $czas_monotoniczny_ns, %r12
    pushq %rbp
    .cfi_adjust_cfa_offset 8
    .cfi_offset %rbp, -24
    pushq %rbx
    .cfi_adjust_cfa_offset 8
    .cfi_offset %rbx, -32
    call *%r12
.Lobcy_ra:
    popq %rbx
    .cfi_adjust_cfa_offset -8
    popq %rbp
    .cfi_adjust_cfa_offset -8
    popq %r12
    .cfi_adjust_cfa_offset -8
    ret
    .cfi_endproc
    .size obcy_wolajacy, . - obcy_wolajacy

    .globl bez_cfi
    .type bez_cfi, @function
bez_cfi:
    nop
    ret
    .size bez_cfi, . - bez_cfi

    .globl stack_bottom
    .set stack_bottom, 0xD70000
    .globl stack_top
    .set stack_top, 0xD81000

    .section .rodata.znaczniki, "a"
    .quad .Lhpet_ret, .Lns_ra, .Lokno_ra1, .Lokno_ra2, .Lokno_pulapka, .Lobcy_ra
'''

LD = '''SECTIONS {
  . = 0x11b9d0; .text.zegar : { *(.text.zegar) }
  . = 0x12d3f0; .text.przed : { *(.text.przed) }
  . = 0x12d400; .text.okno : { *(.text.okno) }
  . = 0x12d500; .text.obcy : { *(.text.obcy) }
  . = 0x12d600; .rodata.znaczniki : { *(.rodata.znaczniki) }
}
'''


def zbuduj(kat):
    """Buduje ELF w kat (nowy plik). -> (sciezka, slownik symboli z nm)."""
    kat = pathlib.Path(kat)
    kat.mkdir(parents=True, exist_ok=True)
    (kat / 'v6obsr.S').write_text(ASM)
    (kat / 'v6obsr.ld').write_text(LD)
    subprocess.run(['x86_64-linux-gnu-as', '--64', '-o', str(kat / 'v6obsr.o'), str(kat / 'v6obsr.S')], check=True)
    elf = kat / 'v6obsr.elf'
    subprocess.run(['x86_64-linux-gnu-ld', '-static', '-nostdlib', '--build-id=none', '-z', 'noexecstack', '-e',
                    'diag6s5a_okno_audytu', '-T', str(kat / 'v6obsr.ld'), '-o', str(elf), str(kat / 'v6obsr.o')], check=True)
    sym = {}
    for l in subprocess.run(['x86_64-linux-gnu-nm', str(elf)], capture_output=True, text=True, check=True).stdout.splitlines():
        a, _, n = l.split()
        sym[n] = int(a, 16)
    import awaryjne_6s5a as AW
    tab = AW.Elf(elf.read_bytes()).bajty(0x12d600, 8 * len(ZNACZNIKI))
    sym.update(zip(ZNACZNIKI, struct.unpack(f'<{len(ZNACZNIKI)}Q', tab)))
    return elf, sym
