#!/usr/bin/env python3
"""OTA-S1 host test builder + targeted security mutation suite (GCC 13 ASan/UBSan/LSan)."""
from pathlib import Path
import argparse, json, os, resource, subprocess, tempfile

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / '.tarcza-test/ota-s1'
EVID = ROOT / 'docs/bursztynowa-tarcza/dowody/ota-s1'
OUT.mkdir(parents=True, exist_ok=True)
EVID.mkdir(parents=True, exist_ok=True)

ENV = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1')

INCS = [
    '-I.', '-Ijadro/aktualizacja', '-Ijadro/fs', '-Ijadro/bws', '-Ijadro/rdzen',
    '-Ijadro/mm', '-Ijadro/arch', '-Ijadro/gui', '-Ijadro/siec',
    '-Isterowniki/magazyn', '-Isterowniki/platforma', '-Isterowniki/grafika', '-Isterowniki',
    '-Ibiblioteki/mbedtls/include', '-Itesty/tozsamosc_produktu',
    '-DMBEDTLS_CONFIG_FILE="host_config.h"',
]
FLAGS = ['-O1', '-g', '-fno-pie', '-fno-omit-frame-pointer',
         '-fsanitize=address,undefined', '-ffunction-sections', '-fdata-sections']
WRAPS = ['mbedtls_sha256_starts_ret', 'mbedtls_sha256_update_ret', 'mbedtls_sha256_finish_ret']


def build_mbedtls():
    objs = []
    for name in ['rsa', 'rsa_internal', 'bignum', 'sha256', 'md', 'oid', 'platform_util', 'constant_time']:
        obj = OUT / (name + '.o')
        subprocess.run(
            ['gcc-13', '-std=c99', *FLAGS, *INCS, '-include', 'limits.h',
             '-c', f'biblioteki/mbedtls/library/{name}.c', '-o', str(obj)],
            cwd=ROOT, check=True, env=ENV,
        )
        objs.append(str(obj))
    # Provide identity_test_calloc/free for host_config.h using standard calloc/free
    shim = OUT / 'mbedtls_alloc_shim.c'
    shim.write_text('#include <stdlib.h>\nvoid* identity_test_calloc(size_t n, size_t s){return calloc(n,s);}\nvoid identity_test_free(void* p){free(p);}\n')
    shim_o = OUT / 'mbedtls_alloc_shim.o'
    subprocess.run(['gcc-13', '-std=c99', *FLAGS, '-c', str(shim), '-o', str(shim_o)], cwd=ROOT, check=True, env=ENV)
    objs.append(str(shim_o))
    return objs


def compile_host(objs, src_dir, out_bin):
    cmd = [
        'g++-13', '-std=c++17', *FLAGS,
        '-I' + str(src_dir), *INCS, '-no-pie',
        'testy/test_ota_s1_host.cpp',
        str(src_dir / 'aktualizacja.cpp'),
        *objs,
        *['-Wl,--wrap=' + w for w in WRAPS],
        '-Wl,--gc-sections',
        '-o', str(out_bin),
    ]
    return subprocess.run(cmd, cwd=ROOT, capture_output=True, env=ENV, timeout=120)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--host-only', action='store_true')
    args = ap.parse_args()
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    objs = build_mbedtls()

    # Control build and run on real sources
    ctl_bin = OUT / 'test_ota_s1_host'
    c = compile_host(objs, ROOT / 'jadro/aktualizacja', ctl_bin)
    if c.returncode != 0:
        raise RuntimeError('Control compilation failed:\n' + c.stderr.decode())
    r = subprocess.run([str(ctl_bin)], cwd=ROOT, capture_output=True, env=ENV, timeout=60)
    if r.returncode != 0:
        raise RuntimeError('Control run failed:\n' + r.stdout.decode() + r.stderr.decode())
    out_txt = r.stdout.decode()
    print(out_txt, end='', flush=True)
    (EVID / 'host-ota-s1.txt').write_text(out_txt)
    if args.host_only:
        return

    mutations = [
        ('esp sha return unchecked', 'aktualizacja.cpp',
         'if (!hok) {\n                for (int i = 0; i < 32; ++i) { h_esp[i] = 0; sha_jadra[i] = 0; }\n                sha_jadra_ok = false;\n                akt_log("[AKTUALIZACJA] BLAD obliczania SHA-256 jadra na ESP.");\n                return false;\n            }',
         'if (false) { return false; }'),
        ('esp digest mismatch ignored', 'aktualizacja.cpp',
         'if (diff != 0 || any == 0) {',
         'if (false) {'),
        ('legacy disk layout accepted', 'aktualizacja.cpp',
         'if (!Storage::esp_natywny(esp))\n        return akt_odmowa(',
         'if (false)\n        return akt_odmowa('),
        ('native disk without A/B areas accepted', 'aktualizacja.cpp',
         'if (!Storage::esp_natywny_ab(*esp, aktywny))',
         'if (false)'),
        ('active slot kernel not compared with the boot record', 'aktualizacja.cpp',
         'akt_skrot_jadra_esp(esp, aktywny, &n, sha) == SkrotJadra::Ok && WykazSlotu::rowne(sha, wzor, 32) &&',
         'akt_skrot_jadra_esp(esp, aktywny, &n, sha) == SkrotJadra::Ok &&'),
        ('package digest not compared with the signed manifest', 'aktualizacja.cpp',
         '}, &p) || !akt_rowne_skroty(h, wykaz->sumasha256))',
         '}, &p))'),
        ('package changed after verification accepted', 'aktualizacja.cpp',
         'return akt_przejdz_plik(p.sciezka, w.off, w.roz, p.porcja, h, odbior, ctx) && akt_rowne_skroty(h, w.sha);',
         'return akt_przejdz_plik(p.sciezka, w.off, w.roz, p.porcja, h, odbior, ctx);'),
        ('start without BPR disk identity confirms the slot', 'aktualizacja.cpp',
         'return instalator_bsp_wymagany() && natywny_potwierdz(psf_pobierz_aktywny_slot());',
         'return !instalator_bsp_wymagany() || natywny_potwierdz(psf_pobierz_aktywny_slot());'),
        ('rozruch zero/invalid record accepted', 'aktualizacja_rozruch.h',
         'if (non_zero == 0) return false;',
         'if (false) return false;'),
        ('rozruch post-validation skipped', 'aktualizacja_rozruch.h',
         'if (!rozruch_waliduj_rekord(&nowy)) return false;',
         'if (false) return false;'),
        ('rozruch null digest accepted', 'aktualizacja_rozruch.h',
         'if (!s || !sha_jadra || !rozruch_waliduj_rekord(s)) return false;',
         'if (!s || !rozruch_waliduj_rekord(s)) return false; if (!sha_jadra) { static const uint8_t d[32]={1}; sha_jadra=d; }'),
        ('selftest sha unchecked', 'aktualizacja.cpp',
         'raport("pakiet-sha256", hok, true);\n        if (hok) {',
         'raport("pakiet-sha256", true, true);\n        if (true) {'),
    ]

    results = []
    for name, fname, old, new in mutations:
        with tempfile.TemporaryDirectory(prefix='ota-s1-mut-') as td:
            d = Path(td)
            for src in ['aktualizacja.cpp', 'aktualizacja.h', 'aktualizacja_format.h',
                        'aktualizacja_klucz.h', 'aktualizacja_rozruch.h', 'wykaz_slotu.h']:
                txt = (ROOT / 'jadro/aktualizacja' / src).read_text()
                if src == fname:
                    assert txt.count(old) == 1, (name, txt.count(old))
                    txt = txt.replace(old, new)
                    if name == 'package changed after verification accepted':   # bez kontroli zapisanego pliku i jadra na ESP
                        for a, b in (('akt_przejdz_plik(cel, 0, w.roz, p.porcja, h) && akt_rowne_skroty(h, w.sha);', 'akt_przejdz_plik(cel, 0, w.roz, p.porcja, h);'),
                                     ('if (diff != 0 || any == 0) {', 'if (any == 0) {')):
                            assert txt.count(a) == 1, (name, a)
                            txt = txt.replace(a, b)
                    if name == 'active slot kernel not compared with the boot record':   # bez drugiego porownania, po kopii
                        a = 'SkrotJadra::Ok && m == n &&\n                    WykazSlotu::rowne(sha, wzor, 32);'
                        assert txt.count(a) == 1, name
                        txt = txt.replace(a, 'SkrotJadra::Ok && m == n;')
                    if name == 'rozruch zero/invalid record accepted':
                        txt = txt.replace('if (!rozruch_waliduj_rekord(&nowy)) return false;', 'if (false) return false;')
                (d / src).write_text(txt)
            mbin = d / 'host'
            mc = compile_host(objs, d, mbin)
            if mc.returncode != 0:
                raise RuntimeError(f'INFRA compilation {name}:\n' + mc.stderr.decode()[-1500:])
            mr = subprocess.run([str(mbin)], cwd=ROOT, capture_output=True, env=ENV, timeout=60)
            killed = mr.returncode != 0 and b'Assertion' in mr.stderr
            results.append(dict(name=name, compiled=True, killed_by_assertion=killed,
                                returncode=mr.returncode, stderr=mr.stderr.decode()[:500]))
            (EVID / 'mutacje-ota-s1.json').write_text(json.dumps(results, indent=2) + '\n')
            assert killed, (name, mr.returncode, mr.stdout, mr.stderr)
            print('PASS assertion killed:', name, flush=True)

    (EVID / 'mutacje-ota-s1.txt').write_text(
        '\n'.join(f"PASS assertion killed: {x['name']}" for x in results) + '\n'
    )
    print(f'PASS OTA-S1 mutations: {len(results)}/{len(results)} killed by assertion')


if __name__ == '__main__':
    main()
