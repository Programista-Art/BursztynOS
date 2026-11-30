#!/usr/bin/env python3
"""Run the unmodified production release metadata audit against a development ISO.

Only the explicit development ISO target (`make iso-dev`) calls this wrapper.
Production (`make iso`) invokes `narzedzia/verifyreleasemetadata.py` directly
without this wrapper.

This script does NOT modify audit rules, does NOT add GRUB exceptions or
fingerprint allowlists, and preserves the complete JSON audit report.
Any audit execution failure, missing audit tool, corrupted ISO, malformed
report, or structural/extraction finding remains strictly fatal.
"""
import argparse
import hashlib
import json
import pathlib
import subprocess
import sys


FATAL_AUDIT_FINDING_KINDS = frozenset({
    'empty-artifact',
    'efi-extraction-failed',
    'empty-efi-filesystem',
    'malformed-executable',
    'unsupported-elf',
})


def sha256_file(path: pathlib.Path) -> str:
    h = hashlib.sha256()
    with path.open('rb') as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b''):
            h.update(chunk)
    return h.hexdigest()


def validate_report(report_path: pathlib.Path, expected_iso_sha256: str) -> dict:
    if not report_path.is_file():
        raise RuntimeError(
            f"[AUDYT DEV BLAD] Narzedzie audytu nie utworzylo raportu JSON: {report_path}"
        )
    raw = report_path.read_text(encoding='utf-8')
    if not raw.strip():
        raise RuntimeError(f"[AUDYT DEV BLAD] Raport audytu jest pusty: {report_path}")
    try:
        data = json.loads(raw)
    except json.JSONDecodeError as exc:
        raise RuntimeError(f"[AUDYT DEV BLAD] Uszkodzony raport JSON ({report_path}): {exc}") from exc

    if not isinstance(data, dict):
        raise RuntimeError(f"[AUDYT DEV BLAD] Nieprawidlowa struktura raportu JSON (oczekiwano obiektu).")

    for required_key in ('inventory', 'findings', 'string_baseline', 'artifact_sha256'):
        if required_key not in data:
            raise RuntimeError(
                f"[AUDYT DEV BLAD] Brak wymaganego pola '{required_key}' w raporcie {report_path}."
            )

    inventory = data['inventory']
    findings = data['findings']
    baseline = data['string_baseline']
    artifact_sha = data['artifact_sha256']

    if not isinstance(inventory, list) or len(inventory) == 0:
        raise RuntimeError(
            f"[AUDYT DEV BLAD] Pusta lub nieprawidlowa lista 'inventory' w raporcie {report_path}."
        )
    for idx, entry in enumerate(inventory):
        if not isinstance(entry, dict) or not isinstance(entry.get('path'), str) or not isinstance(entry.get('sha256'), str):
            raise RuntimeError(
                f"[AUDYT DEV BLAD] Nieprawidlowy wpis inventory[{idx}] w raporcie {report_path}."
            )

    if not isinstance(findings, list):
        raise RuntimeError(f"[AUDYT DEV BLAD] Pole 'findings' musi byc lista w raporcie {report_path}.")
    for idx, item in enumerate(findings):
        if (
            not isinstance(item, dict)
            or not isinstance(item.get('path'), str)
            or not item['path']
            or not isinstance(item.get('kind'), str)
            or not item['kind']
        ):
            raise RuntimeError(
                f"[AUDYT DEV BLAD] Nieprawidlowy wpis findings[{idx}] w raporcie {report_path}."
            )

    if not isinstance(baseline, list) or len(baseline) != len(inventory):
        raise RuntimeError(
            f"[AUDYT DEV BLAD] Niezgodna lista 'string_baseline' (len={len(baseline) if isinstance(baseline, list) else 'N/A'} "
            f"vs inventory={len(inventory)}) w raporcie {report_path}."
        )

    if not isinstance(artifact_sha, str) or artifact_sha != expected_iso_sha256:
        raise RuntimeError(
            f"[AUDYT DEV BLAD] Niezgodna suma SHA-256 artefaktu w raporcie "
            f"(raport={artifact_sha!r}, ISO={expected_iso_sha256!r})."
        )

    return data


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--iso', type=pathlib.Path, required=True, help='Path to development ISO')
    ap.add_argument('--report', type=pathlib.Path, required=True, help='Output path for development audit report JSON')
    ap.add_argument(
        '--audit-script',
        type=pathlib.Path,
        default=pathlib.Path('narzedzia/verifyreleasemetadata.py'),
        help='Path to the unmodified release metadata audit script',
    )
    args = ap.parse_args()

    if not args.audit_script.is_file():
        print(
            f"[AUDYT DEV BLAD KRYTYCZNY] Brak narzedzia audytu metadanych: {args.audit_script}",
            file=sys.stderr,
        )
        return 2

    if not args.iso.is_file() or args.iso.stat().st_size == 0:
        print(
            f"[AUDYT DEV BLAD KRYTYCZNY] Brak lub pusty plik obrazu ISO: {args.iso}",
            file=sys.stderr,
        )
        return 2

    expected_sha = sha256_file(args.iso)

    # Remove any stale report before executing the audit so a crashed audit
    # can never appear to succeed using an older JSON file.
    if args.report.exists():
        args.report.unlink()

    try:
        proc = subprocess.run(
            [sys.executable, str(args.audit_script), str(args.iso), '--output', str(args.report)],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            check=False,
        )
    except OSError as exc:
        print(
            f"[AUDYT DEV BLAD KRYTYCZNY] Nie udalo sie uruchomic narzedzia audytu ({args.audit_script}): {exc}",
            file=sys.stderr,
        )
        return 2

    if proc.stdout:
        sys.stdout.write(proc.stdout)
        sys.stdout.flush()
    if proc.stderr:
        sys.stderr.write(proc.stderr)
        sys.stderr.flush()

    # Only exit codes 0 (0 findings) and 1 (findings reported) can represent a completed audit.
    if proc.returncode not in (0, 1):
        print(
            f"[AUDYT DEV BLAD KRYTYCZNY] Narzedzie audytu zakonczylo sie nieoczekiwanym kodem {proc.returncode}.",
            file=sys.stderr,
        )
        return 2

    # verifyreleasemetadata.py does not emit stderr during normal finding reporting;
    # non-empty stderr on a failing exit indicates an unhandled error/traceback.
    if proc.returncode != 0 and proc.stderr.strip():
        print(
            "[AUDYT DEV BLAD KRYTYCZNY] Narzedzie audytu zglosilo blad wykonania na stderr "
            "(nie jest to prawidlowo zakonczony raport znalezisk).",
            file=sys.stderr,
        )
        return 2

    try:
        report = validate_report(args.report, expected_sha)
    except RuntimeError as exc:
        print(str(exc), file=sys.stderr)
        return 2

    findings = report['findings']
    if proc.returncode == 0 and len(findings) != 0:
        print(
            "[AUDYT DEV BLAD KRYTYCZNY] Niespojnosc audytu: kod wyjscia 0 mimo obecnych znalezisk.",
            file=sys.stderr,
        )
        return 2
    if proc.returncode == 1 and len(findings) == 0:
        print(
            "[AUDYT DEV BLAD KRYTYCZNY] Niespojnosc audytu: kod wyjscia 1 bez znalezisk w raporcie.",
            file=sys.stderr,
        )
        return 2

    fatal_findings = [f for f in findings if f['kind'] in FATAL_AUDIT_FINDING_KINDS]
    if fatal_findings:
        print(
            "[AUDYT DEV BLAD KRYTYCZNY] Audyt wykryl krytyczny blad strukturalny lub blad ekstrakcji ISO:",
            file=sys.stderr,
        )
        for item in fatal_findings:
            print(f"  - {item['path']} [{item['kind']}]", file=sys.stderr)
        return 2

    if findings:
        print(f"[AUDYT DEV] Zachowano pelny raport audytu ({len(findings)} znalezisk): {args.report}")
        for item in findings:
            details = []
            if 'offset' in item:
                details.append(f"offset {item['offset']}")
            if 'fingerprint' in item:
                details.append(f"fingerprint {item['fingerprint']}")
            suffix = f" ({', '.join(details)})" if details else ''
            print(f"  - {item['path']} [{item['kind']}]{suffix}")
        print(
            "==============================================================================\n"
            "[OSTRZEZENIE - OBRAZ DEWELOPERSKI]\n"
            f"Obraz {args.iso} jest obrazem DEWELOPERSKIM i NIE przeszedl akceptacji\n"
            f"wydania produkcyjnego (audyt metadanych wykazal {len(findings)} znalezisk).\n"
            "Obrazu tego NIE WOLNO publicznie rozpowszechniac ani traktowac jako wydania\n"
            "produkcyjnego Bursztyn OS.\n"
            f"Pelny raport audytu: {args.report}\n"
            "Do budowania wydania produkcyjnego uzywaj scislego celu: make iso (BursztynOS.iso).\n"
            "=============================================================================="
        )
    else:
        print(
            "==============================================================================\n"
            "[OSTRZEZENIE - OBRAZ DEWELOPERSKI]\n"
            f"Obraz {args.iso} zostal zbudowany przez cel deweloperski (make iso-dev).\n"
            "Nie jest to oficjalny artefakt akceptacji wydania produkcyjnego i nie powinien\n"
            "byc publicznie dystrybuowany jako wydanie produkcyjne Bursztyn OS.\n"
            f"Pelny raport audytu: {args.report}\n"
            "Do budowania wydania produkcyjnego uzywaj scislego celu: make iso (BursztynOS.iso).\n"
            "=============================================================================="
        )

    return 0


if __name__ == '__main__':
    raise SystemExit(main())
