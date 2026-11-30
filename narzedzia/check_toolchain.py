#!/usr/bin/env python3
"""Verify Bursztyn OS C/C++ compiler versions and guard against stale object files.

No silent fallback is ever performed: if the selected compiler is missing,
not GNU GCC/G++, or does not match the required major version, this script
exits non-zero with an explicit diagnostic.
"""
import argparse
import os
import pathlib
import re
import shutil
import struct
import subprocess
import sys


GCC_COMMENT_RE = re.compile(rb'GCC:\s*\([^)]*\)\s*(\d+)\.(\d+)(?:\.(\d+))?')


def resolve_compiler(cmd: str) -> str:
    if os.path.sep in cmd:
        p = pathlib.Path(cmd)
        if p.is_file() and os.access(p, os.X_OK):
            return str(p)
        return ''
    return shutil.which(cmd) or ''


def probe_compiler(label: str, cmd: str, lang: str, expected_major: int, require_x86_64: bool) -> dict:
    resolved = resolve_compiler(cmd)
    if not resolved:
        raise RuntimeError(
            f"[TOOLCHAIN BLAD] Nie znaleziono kompilatora {label}='{cmd}'.\n"
            f"  Wymagany jest wspierany kompilator GCC {expected_major}.x (brak cichego fallbacku).\n"
            f"  Zainstaluj pakiety: gcc-{expected_major} g++-{expected_major} "
            f"gcc-{expected_major}-x86-64-linux-gnu g++-{expected_major}-x86-64-linux-gnu\n"
            f"  albo jawnie wskaz obslugiwany kompilator GCC {expected_major}.x."
        )

    try:
        macros_proc = subprocess.run(
            [resolved, '-dM', '-E', '-x', lang, os.devnull],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            timeout=15,
            check=False,
        )
    except OSError as exc:
        raise RuntimeError(f"[TOOLCHAIN BLAD] Nie mozna uruchomic {label}='{cmd}' ({resolved}): {exc}") from exc

    if macros_proc.returncode != 0:
        err = (macros_proc.stderr or macros_proc.stdout).strip()
        raise RuntimeError(
            f"[TOOLCHAIN BLAD] Kompilator {label}='{cmd}' ({resolved}) nie powiodl proby preprocesora "
            f"(kod {macros_proc.returncode}): {err}"
        )

    macros = {}
    for line in macros_proc.stdout.splitlines():
        if line.startswith('#define '):
            parts = line.split(None, 2)
            if len(parts) >= 2:
                macros[parts[1]] = parts[2] if len(parts) == 3 else ''

    ver_proc = subprocess.run(
        [resolved, '-dumpfullversion', '-dumpversion'],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        timeout=15,
        check=False,
    )
    full_version = ver_proc.stdout.strip() if ver_proc.returncode == 0 else ''

    banner_proc = subprocess.run(
        [resolved, '--version'],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        timeout=15,
        check=False,
    )
    banner = banner_proc.stdout.splitlines()[0].strip() if banner_proc.stdout.splitlines() else ''

    machine_proc = subprocess.run(
        [resolved, '-dumpmachine'],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        timeout=15,
        check=False,
    )
    machine = machine_proc.stdout.strip() if machine_proc.returncode == 0 else ''

    if '__clang__' in macros or '__GNUC__' not in macros:
        raise RuntimeError(
            f"[TOOLCHAIN BLAD] Niewspierany kompilator {label}='{cmd}' ({resolved}).\n"
            f"  Wykryto: {banner or 'nie-GCC'}\n"
            f"  Wymagany jest GNU GCC {expected_major}.x (brak cichego fallbacku)."
        )

    try:
        gnuc_major = int(macros['__GNUC__'])
    except ValueError as exc:
        raise RuntimeError(
            f"[TOOLCHAIN BLAD] Nieprawidlowa wartosc __GNUC__ dla {label}='{cmd}': {macros['__GNUC__']!r}"
        ) from exc

    if gnuc_major != expected_major:
        raise RuntimeError(
            f"[TOOLCHAIN BLAD] Niewspierana wersja kompilatora {label}='{cmd}' ({resolved}).\n"
            f"  Wykryto: GCC {full_version or gnuc_major} ({banner})\n"
            f"  Wspierana linia Bursztyn OS: GCC {expected_major}.x (np. x86_64-linux-gnu-gcc-{expected_major} / "
            f"x86_64-linux-gnu-g++-{expected_major}).\n"
            f"  Przerwano kompilacje bez cichego przelaczania na inny kompilator."
        )

    if require_x86_64 and not machine.startswith('x86_64-'):
        raise RuntimeError(
            f"[TOOLCHAIN BLAD] Kompilator docelowy {label}='{cmd}' ({resolved}) celuje w '{machine}', "
            f"oczekiwano architektury x86_64-*."
        )

    return {
        'label': label,
        'cmd': cmd,
        'resolved': os.path.realpath(resolved),
        'full_version': full_version,
        'major': gnuc_major,
        'machine': machine,
        'banner': banner,
    }


def read_elf_gcc_majors(path: pathlib.Path) -> set[int]:
    """Return GCC major versions found in an ELF object's .comment section."""
    try:
        data = path.read_bytes()
    except OSError:
        return set()
    if len(data) < 64 or not data.startswith(b'\x7fELF') or data[4] != 2 or data[5] != 1:
        return set()
    try:
        shoff, _, _, _, shentsize, shnum, shstrndx = struct.unpack_from('<QIIHHHH', data, 40)
    except struct.error:
        return set()
    if shoff == 0 or shnum == 0 or shentsize < 64 or shstrndx >= shnum:
        return set()
    if shoff + shnum * shentsize > len(data):
        return set()

    str_hdr_off = shoff + shstrndx * shentsize
    str_off, str_size = struct.unpack_from('<QQ', data, str_hdr_off + 24)
    if str_off + str_size > len(data):
        return set()
    shstrtab = data[str_off:str_off + str_size]

    majors: set[int] = set()
    for i in range(shnum):
        ent = shoff + i * shentsize
        sh_name = struct.unpack_from('<I', data, ent)[0]
        if sh_name >= len(shstrtab):
            continue
        name = shstrtab[sh_name:].split(b'\0', 1)[0]
        if name != b'.comment':
            continue
        sec_off, sec_size = struct.unpack_from('<QQ', data, ent + 24)
        if sec_off + sec_size > len(data):
            continue
        comment = data[sec_off:sec_off + sec_size]
        for match in GCC_COMMENT_RE.finditer(comment):
            majors.add(int(match.group(1)))
    return majors


def find_mismatched_objects(root: pathlib.Path, expected_major: int) -> list[tuple[pathlib.Path, list[int]]]:
    candidates: list[pathlib.Path] = []
    candidates.extend(sorted(root.glob('*.o')))
    mbed_dir = root / 'biblioteki' / 'mbedtls' / 'library'
    if mbed_dir.is_dir():
        candidates.extend(sorted(mbed_dir.glob('*.o')))
    brotli_dir = root / '.ring3-brotli'
    if brotli_dir.is_dir():
        candidates.extend(sorted(brotli_dir.rglob('*.o')))

    mismatched: list[tuple[pathlib.Path, list[int]]] = []
    for obj in candidates:
        if not obj.is_file() or obj.is_symlink():
            continue
        majors = read_elf_gcc_majors(obj)
        bad = sorted(m for m in majors if m != expected_major)
        if bad:
            mismatched.append((obj, bad))
    return mismatched


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--cc', required=True, help='Target C compiler command')
    ap.add_argument('--cxx', required=True, help='Target C++ compiler command')
    ap.add_argument('--expected-major', type=int, default=13, help='Supported GCC major version (default: 13)')
    ap.add_argument('--host-cc', help='Optional host C compiler command to verify')
    ap.add_argument('--host-cxx', help='Optional host C++ compiler command to verify')
    ap.add_argument('--stamp', type=pathlib.Path, help='Toolchain stamp file to create/update on mismatch')
    ap.add_argument('--check-objects', action='store_true', help='Detect existing target .o files from another GCC major')
    ap.add_argument('--root', type=pathlib.Path, default=pathlib.Path('.'), help='Workspace root for object scan')
    ap.add_argument('--verbose', action='store_true', help='Print verified compiler versions')
    args = ap.parse_args()

    try:
        cc_info = probe_compiler('CC', args.cc, 'c', args.expected_major, require_x86_64=True)
        cxx_info = probe_compiler('CXX', args.cxx, 'c++', args.expected_major, require_x86_64=True)
        if cc_info['full_version'] != cxx_info['full_version']:
            raise RuntimeError(
                f"[TOOLCHAIN BLAD] Niezgodne wersje kompilatorow docelowych: "
                f"CC={cc_info['cmd']} ({cc_info['full_version']}) vs "
                f"CXX={cxx_info['cmd']} ({cxx_info['full_version']})."
            )
        host_infos = []
        if args.host_cc:
            host_infos.append(probe_compiler('HOST_CC', args.host_cc, 'c', args.expected_major, require_x86_64=False))
        if args.host_cxx:
            host_infos.append(probe_compiler('HOST_CXX', args.host_cxx, 'c++', args.expected_major, require_x86_64=False))
    except RuntimeError as exc:
        print(str(exc), file=sys.stderr)
        return 1

    if args.verbose:
        print(f"[TOOLCHAIN OK] CC={cc_info['cmd']} ({cc_info['banner']})")
        print(f"[TOOLCHAIN OK] CXX={cxx_info['cmd']} ({cxx_info['banner']})")
        for info in host_infos:
            print(f"[TOOLCHAIN OK] {info['label']}={info['cmd']} ({info['banner']})")

    if args.stamp is not None:
        stamp_body = (
            f"expected_major={args.expected_major}\n"
            f"cc_cmd={cc_info['cmd']}\n"
            f"cc_real={cc_info['resolved']}\n"
            f"cc_ver={cc_info['full_version']}\n"
            f"cc_machine={cc_info['machine']}\n"
            f"cc_banner={cc_info['banner']}\n"
            f"cxx_cmd={cxx_info['cmd']}\n"
            f"cxx_real={cxx_info['resolved']}\n"
            f"cxx_ver={cxx_info['full_version']}\n"
            f"cxx_machine={cxx_info['machine']}\n"
            f"cxx_banner={cxx_info['banner']}\n"
        )
        mismatched = find_mismatched_objects(args.root, args.expected_major) if args.check_objects else []
        existing = args.stamp.read_text(encoding='utf-8') if args.stamp.is_file() else None
        needs_write = existing != stamp_body or bool(mismatched)
        if mismatched:
            sample = ', '.join(f"{p.name}(GCC {','.join(map(str, m))})" for p, m in mismatched[:6])
            extra = f" (+{len(mismatched) - 6} wiecej)" if len(mismatched) > 6 else ''
            print(
                f"[TOOLCHAIN] Wykryto {len(mismatched)} plik(ow) obiektowych z innej wersji GCC: "
                f"{sample}{extra}. Wymuszam przebudowe za pomoca GCC {cc_info['full_version']}.",
                file=sys.stderr,
            )
        if needs_write:
            args.stamp.parent.mkdir(parents=True, exist_ok=True)
            args.stamp.write_text(stamp_body, encoding='utf-8')
            stamp_mtime = args.stamp.stat().st_mtime_ns
            # Guard against coarse/future timestamps on stale wrong-GCC objects so Make
            # can never silently reuse them.
            for obj, _ in mismatched:
                try:
                    if obj.stat().st_mtime_ns >= stamp_mtime:
                        obj.unlink()
                except OSError:
                    pass

    return 0


if __name__ == '__main__':
    raise SystemExit(main())
