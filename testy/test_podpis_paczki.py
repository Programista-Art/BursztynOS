#!/usr/bin/env python3
"""Hermetic test key; production trust configuration is never replaced."""
from pathlib import Path
import os
import shlex
import subprocess

root = Path(__file__).resolve().parents[1]
out = root / '.signature-test'
out.mkdir(exist_ok=True)

def run(args):
    subprocess.run([str(a) for a in args], cwd=root, check=True,
                   env=dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1',
                            UBSAN_OPTIONS='halt_on_error=1'))

run(['python3', 'narzedzia/aktualizacje/generuj_naglowek_klucza.py',
     '--tryb', 'test', '--wyjscie', out / 'aktualizacja_klucz.h'])
run(['openssl', 'dgst', '-sha256', '-sign',
     'narzedzia/aktualizacje/klucz-testowy-prywatny.pem',
     '-out', out / 'test.podpis', 'test_dzwieku.bin'])
database = subprocess.run(['make', '-qp'], cwd=root, text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.DEVNULL).stdout
includes = next(line.split(':=', 1)[1] for line in database.splitlines()
                if line.startswith('HOST_INCLUDES := '))
# Compile the same vendored Mbed TLS 2.x sources with host sanitizers.
# A system Mbed TLS 3.x shared library has a different ABI (including rsa_context).
config=out/'podpis_host_config.h'
config.write_text("#pragma once\n"+"\n".join("#define "+n for n in [
 'MBEDTLS_BIGNUM_C','MBEDTLS_RSA_C','MBEDTLS_PKCS1_V15','MBEDTLS_SHA256_C','MBEDTLS_MD_C','MBEDTLS_OID_C'])+"\n")
flags=['-std=c99','-O1','-g','-fsanitize=address,undefined','-fno-pie','-fno-omit-frame-pointer',
 '-include','limits.h','-ffunction-sections','-fdata-sections','-I.signature-test','-Ibiblioteki/mbedtls/include',
 '-DMBEDTLS_CONFIG_FILE="podpis_host_config.h"']
objects=[]
for name in ['rsa','rsa_internal','bignum','sha256','md','oid','platform_util','constant_time']:
 obj=out/(name+'-host.o');objects.append(obj)
 run([os.environ.get('HOST_CC','gcc-13'),*flags,'-c','biblioteki/mbedtls/library/'+name+'.c','-o',obj])
run([os.environ.get('HOST_CXX','g++-13'), '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
     '-fno-pie', '-no-pie', '-I.signature-test', *shlex.split(includes),
     '-DMBEDTLS_CONFIG_FILE="podpis_host_config.h"','-Ibiblioteki/mbedtls/include',
     'testy/test_podpis_paczki_host.cpp',*objects,'-Wl,--gc-sections','-o',out/'test-signature'])
run([out / 'test-signature', 'test_dzwieku.bin', out / 'test.podpis'])
