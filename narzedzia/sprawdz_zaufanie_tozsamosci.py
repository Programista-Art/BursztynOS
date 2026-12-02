#!/usr/bin/env python3
"""Build & packaging guard against accidental test trust material in kernel or ISO (Part V)."""
from pathlib import Path
import argparse, hashlib, struct, sys
from cryptography.hazmat.primitives import serialization

ROOT = Path(__file__).resolve().parents[1]
D_KEY = b'BURSZTYN:APP-KEY:1'.ljust(32, b'\0')


def historical_test_key_material():
    pub_pem = (ROOT / 'narzedzia/aktualizacje/klucz-testowy-publiczny.pem').read_bytes()
    pub = serialization.load_pem_public_key(pub_pem)
    nums = pub.public_numbers()
    mod_n = nums.n.to_bytes(256, 'big')
    key_id = hashlib.sha256(D_KEY + struct.pack('<HH', 1, 1) + mod_n + b'\x01\x00\x01').digest()
    return mod_n, key_id


def check_header(header_path: Path):
    txt = header_path.read_text(encoding='utf-8')
    if 'KONFIGURACJA_PUSTA = {' not in txt or 'nullptr, 0, nullptr, 0' not in txt:
        raise SystemExit(f'[TRUST GUARD FAIL] {header_path} does not define empty default trust config')
    if 'klucz-testowy' in txt or 'tozsamosc_zaufanie_test_fixture.h"' in txt and '#ifdef BURSZTYN_TEST_TRUST_FIXTURE' not in txt:
        raise SystemExit(f'[TRUST GUARD FAIL] {header_path} unconditionally references test trust material')


def check_binary(path: Path, mod_n: bytes, key_id: bytes):
    data = path.read_bytes()
    if mod_n in data:
        raise SystemExit(f'[TRUST GUARD FAIL] Historical test RSA modulus N detected in {path}')
    if key_id in data:
        raise SystemExit(f'[TRUST GUARD FAIL] Historical test BSTA KeyId detected in {path}')


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--kernel', type=Path, required=True)
    ap.add_argument('--iso', type=Path, default=None)
    ap.add_argument('--header', type=Path, default=ROOT / 'jadro/fs/tozsamosc_zaufanie.h')
    args = ap.parse_args()

    mod_n, key_id = historical_test_key_material()
    check_header(args.header)
    check_binary(args.kernel, mod_n, key_id)
    if args.iso is not None:
        check_binary(args.iso, mod_n, key_id)
    print(f'[TRUST GUARD PASS] Empty default trust config verified; zero test key material in {args.kernel.name}'
          + (f' and {args.iso.name}' if args.iso else ''))


if __name__ == '__main__':
    main()
