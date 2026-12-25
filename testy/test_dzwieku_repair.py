#!/usr/bin/env python3
"""Deterministic native-code regression suite; never starts a VM."""
import os
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / ".hda-test" / "repair"


def function(source, name):
    match = re.search(r'^(?:extern "C" |static )?(?:__attribute__\(\(noinline\)\) )?(?:bool|size_t|uint64_t|uint8_t|uint8_t\*|void\*|void) ' + name + r"\s*\(", source, re.M)
    if not match:
        raise RuntimeError(f"missing production function: {name}")
    start = source.index("{", match.start())
    depth = 1
    pos = start + 1
    # These particular functions contain no braces inside string literals.
    while depth:
        depth += (source[pos] == "{") - (source[pos] == "}")
        pos += 1
    return source[match.start():pos]


def extract_boot_install():
    """Compile the real boot installer unchanged against the real PSF."""
    kernel = (ROOT / "jadro/rdzen/kernel.cpp").read_text()
    globals_ = kernel[kernel.index("bool scisla_instalacja="):
                      kernel.index("bool sciezka_ma_poczatek(")]
    # Since 08c03ba the installer globals use the shared file-control module (jadro/gui/instalacja_plikow.h),
    # and zapisz_plik_od_nowa/zapisz_blob_bur delegate to planuj_plik (stepwise SYSTEMFILES plan), which reports
    # through zglos_blad_instalacji. All of them are extracted verbatim, in kernel.cpp order.
    names = ["dlugosc_tekstu_u32", "pobierz_rozmiar_bloba", "zglos_blad_instalacji", "odrzuc_plan", "blad_zrodla_planu",
             "zapisz_plik_od_nowa_impl",
             "planuj_plik", "zapisz_plik_od_nowa", "rozpakuj_blob", "zapisz_blob_bur", "zapisz_manifest",
             "instaluj_paczke"]
    include = re.search(r'^#include "jadro/gui/plan_instalacji\.h"$', kernel, re.M)
    if not include:
        raise RuntimeError("kernel.cpp no longer includes jadro/gui/plan_instalacji.h")
    manifest = re.search(r"static const char MANIFEST_TEST_DZWIEKU\[\] =.*?;", kernel, re.S)[0]
    call = re.search(r'instaluj_paczke\(\s*"/programy/test_dzwieku\.cebula/opis\.aplikacji".*?\)',
                     kernel, re.S)[0]
    call = re.sub(r"_binary_test_dzwieku_bin(?:_bz)?_(start|end)", r"\1", call)
    (OUT / "package_actual.inc").write_text(include[0] + "\n" + globals_ + "\n" + "\n".join(
        function(kernel, name) for name in names) + "\n" + manifest +
        "\nstatic bool boot_install(const uint8_t* start, const uint8_t* end) { return " + call + "; }\n")


def extract_filesystem_bws():
    source = (ROOT / "jadro/bws/syscalls.cpp").read_text()
    helpers = ["znane_prawa", "proces_ma_prawo", "dlugosc_stringa_limit", "pobierz_string_user",
               "pobierz_sciezke_pliku", "segment_prefiksu", "sciezka_chroniona", "sciezka_kanoniczna",
               "proces_moze_modyfikowac_sciezke", "poziom_pliku_pozwala_modyfikowac",
               "pobierz_rodzica_sciezki", "efektywny_pzb_dla_nowego", "proces_moze_utworzyc_w_sciezce",
               "proces_moze_modyfikowac_obiekt", "wyzeruj", "alokuj_bufor"]
    buffer_class = source[source.index("class BuforKernelowy {"):source.index("\n};", source.index("class BuforKernelowy {")) + 3]
    handlers = ["bws_utworz_plik", "bws_zapisz_plik", "bws_pobierz_metadane", "bws_utworz_katalog"]
    (OUT / "filesystem_actual.inc").write_text(
        "constexpr size_t MAX_SCIEZKA_PLIKU_BWS = 512;\n" +
        "\n".join(function(source, name) for name in helpers) + "\n" + buffer_class + "\n" +
        "\n".join(function(source, name) for name in handlers))


def extract_checked_vmm():
    source = (ROOT / "jadro/mm/vmm.cpp").read_text()
    # Host stand-in for the real NX capability probe. The host never runs the
    # kernel's EFER setup, so the test pins NX to a known state. It must be
    # declared before the extracted mapping function that consumes it.
    prologue = (
        "// Host stand-in for the real NX capability probe.\n"
        "extern \"C\" bool vmm_nx_aktywny() { return nx_aktywny; }\n")
    (OUT / "vmm_actual.inc").write_text(prologue + "\n".join(
        function(source, name) for name in
        ("adres_kanoniczny", "adres_user_kanoniczny",
         "vmm_mapuj_nowa_strone_procesu_wewnetrznie", "VmmMapujNowaStroneProcesu",
         "VmmMapujNowaStroneWPrzestrzeniProcesu", "VmmNxGotowy", "VmmMapujStroneBurV2WPrzestrzeni", "VmmMapujStroneBurV2")))


def run(cmd, env=None):
    print("+", " ".join(str(x) for x in cmd), flush=True)
    subprocess.run(cmd, cwd=ROOT, check=True, env=env)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    extract_boot_install()
    extract_filesystem_bws()
    extract_checked_vmm()
    run(["python3", "testy/test_dzwieku_size.py", "test_dzwieku.bin"])
    from test_dzwieku_size import APP_MAXIMUM, verify
    negative = OUT / "one-byte-over-budget.bur"
    negative.write_bytes((ROOT / "test_dzwieku.bin").read_bytes().ljust(APP_MAXIMUM + 1, b"\0"))
    try:
        verify(negative)
    except ValueError:
        print("size gate: one byte above app budget rejected PASS")
    else:
        raise AssertionError("size regression gate accepted an oversized executable")
    finally:
        negative.unlink()
    run(["python3", "testy/test_dzwieku_packaging.py"])
    flags = [os.environ.get("HOST_CXX","g++-13"), "-std=c++17", "-O1", "-g", "-Wall", "-Wextra", "-Wpedantic",
             "-fno-omit-frame-pointer", "-fno-pie", "-no-pie", "-ffunction-sections", "-fdata-sections",
             "-fsanitize=address,undefined", "-Wl,--gc-sections",
             "-I.", "-Ijadro/arch", "-Ijadro/mm", "-Ijadro/fs", "-Ijadro/bws", "-Ijadro/gui",
             "-Ijadro/siec", "-Ijadro/aktualizacja", "-Ijadro/diag", "-Ijadro/rdzen",
             "-Isterowniki/pci", "-Isterowniki/virtio", "-Isterowniki/czas", "-Isterowniki/platforma",
             "-Isterowniki/magazyn", "-Isterowniki/grafika", "-Isterowniki/siec", "-Isterowniki/wejscie",
             "-Isterowniki"]
    env = dict(os.environ, ASAN_OPTIONS="detect_leaks=1:halt_on_error=1",
               UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1")
    # Real complete-image SHA from the existing vendored primitive, not a hash mock.
    sha_config=OUT/"sha-config.h"
    sha_config.write_text("#define MBEDTLS_SHA256_C\n")
    sha_flags=['-O1','-g','-fno-pie','-fsanitize=address,undefined',
               '-Ibiblioteki/mbedtls/include', '-I'+str(OUT),
               '-DMBEDTLS_CONFIG_FILE="sha-config.h"']
    sha_objects=[]
    for module in ['sha256','platform_util']:
        obj=OUT/(module+'-identity.o');sha_objects.append(obj)
        run([os.environ.get('HOST_CC','gcc-13'),*sha_flags,'-c',
             'biblioteki/mbedtls/library/'+module+'.c','-o',obj])
    flags += ['-Ibiblioteki/mbedtls/include','-I'+str(OUT),'-DMBEDTLS_CONFIG_FILE="sha-config.h"']
    for trace in (0, 1):
        binary = OUT / f"loader-{trace}"
        run(flags + ["-DBURSZTYN_LOADER_RUNTIME_HOST_TEST", "-DBURSZTYN_PSF_HOST_TEST",
                     f"-DBURSZTYNDIAGTESTDZWIEKU={trace}", "jadro/fs/loader.cpp", "jadro/fs/storage_format.cpp",
                     "testy/test_dzwieku_loader.cpp", "jadro/bws/pzb_domeny.cpp", *sha_objects, "-o", binary])
        current_bin = ROOT / "test_dzwieku.bin"
        if current_bin.read_bytes()[:4] == b"BUR\x02":
            run([binary, ROOT / "narzedzia/fixtures/bur_v1_legacy/aktualizacje.bin", current_bin], env)
        else:
            run([binary, current_bin], env)
    run(flags + ["-DBURSZTYNDIAGTESTDZWIEKU=1", "testy/test_dzwieku_gui.cpp", "jadro/fs/storage_format.cpp", "jadro/bws/pzb_delegacja.cpp", "-o", OUT / "gui"])
    run([OUT / "gui", ROOT / "test_dzwieku.bin"], env)
    run(flags + ["-DBURSZTYN_HDA_HOST_TEST", "testy/test_dzwieku_hda_bws.cpp", "sterowniki/dzwiek/hda_transport.cpp", "sterowniki/dzwiek/hda_diag.cpp", "jadro/bws/pzb_delegacja.cpp", "-o", OUT / "hda-bws"])
    run([OUT / "hda-bws"], env)
    print("TEST DŹWIĘKU: ASan + UBSan PASS (production and bounded startup trace)")


if __name__ == "__main__":
    main()
