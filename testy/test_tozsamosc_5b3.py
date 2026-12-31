#!/usr/bin/env python3
"""Stage 5B.3 integrated host test runner, packaging guard verifier, and benchmarks."""
from pathlib import Path
import argparse, hashlib, json, os, struct, subprocess, sys, tempfile
from cryptography.hazmat.primitives import serialization

ROOT = Path(__file__).resolve().parents[1]
OUT5B2 = ROOT / '.tarcza-test/etap5b2'
OUT = ROOT / '.tarcza-test/etap5b3'
EVID = ROOT / 'docs/bursztynowa-tarcza/dowody/etap5b3'
OUT.mkdir(parents=True, exist_ok=True)
EVID.mkdir(parents=True, exist_ok=True)
ENV = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1')


def run(cmd, **kw):
    return subprocess.run([str(x) for x in cmd], cwd=ROOT, check=True, env=ENV, **kw)


def test_packaging_guard():
    guard = ROOT / 'narzedzia/sprawdz_zaufanie_tozsamosci.py'
    # 1. Positive: real ordinary kernel + dev ISO MUST pass
    r = run([sys.executable, guard, '--kernel', ROOT / 'system_operacyjny.bin',
             '--iso', ROOT / 'BursztynOS-BRB-Live-DEV.iso'], capture_output=True, text=True)
    assert '[TRUST GUARD PASS]' in r.stdout, r.stdout
    # 2. Negative: synthetic kernel containing historical test RSA modulus N MUST fail
    pub = serialization.load_pem_public_key((ROOT / 'narzedzia/aktualizacje/klucz-testowy-publiczny.pem').read_bytes())
    mod_n = pub.public_numbers().n.to_bytes(256, 'big')
    kid = hashlib.sha256(b'BURSZTYN:APP-KEY:1'.ljust(32, b'\0') + struct.pack('<HH', 1, 1) + mod_n + b'\x01\x00\x01').digest()
    with tempfile.TemporaryDirectory(prefix='trust-guard-') as td:
        d = Path(td)
        bad_n = d / 'kernel_with_test_n.bin'
        bad_n.write_bytes(b'\x00' * 128 + mod_n + b'\x00' * 128)
        rn = subprocess.run([sys.executable, str(guard), '--kernel', str(bad_n)], cwd=ROOT, capture_output=True, text=True)
        assert rn.returncode != 0 and 'modulus N' in (rn.stdout + rn.stderr), (rn.returncode, rn.stdout, rn.stderr)

        bad_k = d / 'kernel_with_test_kid.bin'
        bad_k.write_bytes(b'\x00' * 128 + kid + b'\x00' * 128)
        rk = subprocess.run([sys.executable, str(guard), '--kernel', str(bad_k)], cwd=ROOT, capture_output=True, text=True)
        assert rk.returncode != 0 and 'KeyId' in (rk.stdout + rk.stderr), (rk.returncode, rk.stdout, rk.stderr)

        bad_h = d / 'bad_header.h'
        bad_h.write_text('inline constexpr Konfiguracja KONFIGURACJA_PUSTA = {&test_key, 1, nullptr, 0, 1};\n')
        rh = subprocess.run([sys.executable, str(guard), '--kernel', str(ROOT / 'system_operacyjny.bin'),
                             '--header', str(bad_h)], cwd=ROOT, capture_output=True, text=True)
        assert rh.returncode != 0, (rh.returncode, rh.stdout, rh.stderr)
    print('PASS: build/packaging trust guard verified (positive kernel/ISO + 3 negative rejections)')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--build-only', action='store_true')
    args = ap.parse_args()

    # Ensure Stage 5B.2 fixture artifacts & Mbed TLS objects exist
    run([sys.executable, ROOT / 'testy/test_tozsamosc_produktu.py', '--build-only'])
    build = json.loads((OUT5B2 / 'build.json').read_text())
    incs = [
        '-I.', '-Ijadro/fs', '-Ijadro/bws', '-Ijadro/rdzen', '-Ijadro/mm', '-Ijadro/arch',
        '-Ijadro/gui', '-Ijadro/siec', '-Ijadro/diag', '-Ijadro/aktualizacja',
        '-Isterowniki/pci', '-Isterowniki/virtio', '-Isterowniki/magazyn', '-Isterowniki/siec',
        '-Isterowniki/wejscie', '-Isterowniki/czas', '-Isterowniki/platforma', '-Isterowniki/grafika',
        '-Isterowniki', '-Ibursztyn_ui',
        '-I' + str(OUT5B2), '-Itesty/tozsamosc_produktu', '-Itesty',
        '-Ibiblioteki/mbedtls/include', '-DMBEDTLS_CONFIG_FILE="host_config.h"',
    ]
    flags_san = ['-O1', '-g', '-fno-pie', '-fno-omit-frame-pointer',
                 '-fsanitize=address,undefined', '-ffunction-sections', '-fdata-sections']
    cpp_san = ['g++-13', '-std=c++17', *flags_san, *incs, '-no-pie']
    cmd_san = [*cpp_san, 'testy/test_tozsamosc_5b3.cpp', 'testy/tozsamosc_produktu/hooks.cpp',
               'jadro/fs/tozsamosc_produktu.cpp', *build['link'], '-o', OUT / 'host-5b3']
    run(cmd_san)
    (OUT / 'build.json').write_text(json.dumps(dict(cpp=cpp_san, link=build['link']), indent=2) + '\n')

    if args.build_only:
        return

    r1 = run([OUT / 'host-5b3', OUT5B2], capture_output=True, text=True)
    print(r1.stdout, end='')
    (EVID / 'benchmark-5b3-sanitized.json').write_bytes((OUT5B2 / 'benchmark-5b3.json').read_bytes())

    # Native Tarcza UI v2 + v1 fallback host test under ASan/UBSan/LSan
    run(['g++-13', '-std=c++17', *flags_san, *incs, '-no-pie',
         'testy/test_tozsamosc_5b3_ui.cpp', '-Wl,--gc-sections', '-o', OUT / 'host-5b3-ui'])
    r_ui = run([OUT / 'host-5b3-ui'], capture_output=True, text=True)
    print(r_ui.stdout, end='')

    # Optimized -O2 non-sanitized host benchmark
    o2_flags = ['-O2', '-g', '-fno-pie', '-ffunction-sections', '-fdata-sections']
    o2_objs = []
    for name in ['rsa', 'rsa_internal', 'bignum', 'sha256', 'md', 'oid', 'platform_util', 'constant_time']:
        obj = OUT / (name + '-o2.o')
        run(['gcc-13', '-std=c99', *o2_flags, *incs, '-include', 'limits.h',
             '-c', f'biblioteki/mbedtls/library/{name}.c', '-o', obj])
        o2_objs.append(obj)
    wrap = ['mbedtls_sha256_starts_ret', 'mbedtls_sha256_update_ret', 'mbedtls_sha256_finish_ret',
            'mbedtls_rsa_import_raw', 'mbedtls_rsa_complete', 'mbedtls_rsa_check_pubkey',
            'mbedtls_rsa_rsassa_pkcs1_v15_verify']
    o2_link = [*o2_objs, *['-Wl,--wrap=' + w for w in wrap], '-Wl,--gc-sections']
    run(['g++-13', '-std=c++17', *o2_flags, *incs, '-no-pie',
         '-DBENCH_ENV_LABEL="host GCC13 -O2 (non-sanitized), not guest or hardware"',
         '-DBENCH_OUT_NAME="benchmark-5b3-o2.json"',
         'testy/test_tozsamosc_5b3.cpp', 'testy/tozsamosc_produktu/hooks.cpp',
         'jadro/fs/tozsamosc_produktu.cpp', *o2_link, '-o', OUT / 'host-5b3-o2'])
    r2 = run([OUT / 'host-5b3-o2', OUT5B2], capture_output=True, text=True)
    print(r2.stdout, end='')
    (EVID / 'benchmark-5b3-o2.json').write_bytes((OUT5B2 / 'benchmark-5b3-o2.json').read_bytes())
    (EVID / 'host-5b3.txt').write_text(r1.stdout + r_ui.stdout + r2.stdout)

    test_packaging_guard()


if __name__ == '__main__':
    main()
