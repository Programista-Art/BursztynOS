#!/usr/bin/env python3
"""Stage 5B.3 targeted security mutations (temp copies, control run, assertion-only kills)."""
from pathlib import Path
import json, os, resource, subprocess, sys, tempfile

ROOT = Path(__file__).resolve().parents[1]
OUT5B2 = ROOT / '.tarcza-test/etap5b2'
OUT = ROOT / '.tarcza-test/etap5b3'
EVID = ROOT / 'docs/bursztynowa-tarcza/dowody/etap5b3'
EVID.mkdir(parents=True, exist_ok=True)
ENV = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1')


def main():
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    # Control run on real Stage 5B.3 suite
    subprocess.run([sys.executable, str(ROOT / 'testy/test_tozsamosc_5b3.py'), '--build-only'],
                   cwd=ROOT, check=True, env=ENV, timeout=180)
    build = json.loads((OUT / 'build.json').read_text())
    subprocess.run([str(OUT / 'host-5b3'), str(OUT5B2)], cwd=ROOT, check=True,
                   capture_output=True, env=ENV, timeout=90)

    # 1. Code mutations tested against host-5b3 (real tozsamosc_produktu + tozsamosc_loader + tozsamosc_runtime + syscalls)
    code_mutations = [
        ('incorrect buffer ownership (leak private 2561 B buffer)',
         'jadro/fs/tozsamosc_loader.h',
         'io.zwolnij(bufor);\n    return mapuj_wynik',
         'return mapuj_wynik'),
        ('incorrect metadata size handling (silently truncate 2561 B to 2560 B)',
         'jadro/fs/tozsamosc_loader.h',
         'if (r == OdczytWynik::ZaDuzy || r == OdczytWynik::NiePlik || odczytano > TozsamoscProduktu::MAKS_DOKUMENT)',
         'if (odczytano > TozsamoscProduktu::MAKS_DOKUMENT) odczytano = TozsamoscProduktu::MAKS_DOKUMENT; if (r == OdczytWynik::ZaDuzy || r == OdczytWynik::NiePlik)'),
        ('stale identity reuse (skip generation check in pobierz_v2)',
         'jadro/fs/tozsamosc_runtime.h',
         'bool pobierz_v2(uint32_t pid,uint64_t gen,Obraz& out,ProduktV2& prod)const {\n        out={};prod={};\n        if(!pid||pid>=PZB_MAKS_PROCESOW||!gen||sloty_[pid].generacja!=gen)return false;',
         'bool pobierz_v2(uint32_t pid,uint64_t gen,Obraz& out,ProduktV2& prod)const {\n        out={};prod={};\n        if(!pid||pid>=PZB_MAKS_PROCESOW||!gen)return false;'),
        ('premature publication / blocked process state exposed in v2',
         'jadro/bws/syscalls.cpp',
         'if(!tabela.pobierz_v2(q.pid,q.generacja,q.obraz,q.produkt))return BRAK_CELU;',
         'if(!tabela.pobierz_v2(q.pid,q.generacja,q.obraz,q.produkt))return BRAK_CELU;'),
        ('unauthorized BWS 117 v2 inspection',
         'jadro/bws/syscalls.cpp',
         'if(!Tarcza::uprawniony(p.uprawnienia,p.poziom_zaufania))return BRAK_UPRAWNIEN;',
         'if(false)return BRAK_UPRAWNIEN;'),
        ('uncleared authoritative output after failure',
         'jadro/bws/syscalls.cpp',
         'if(q.produkt.identity_status!=ID_UWIERZYTELNIONA){\n        wyzeruj_autorytatywne(q.produkt);\n        q.produkt.document_bytes=0;\n    }',
         'if(false){}'),
        ('incorrect authority status mapping (unknown key -> authorized)',
         'jadro/fs/tozsamosc_produktu.cpp',
         'if(s==Stan::NieznanyKlucz)auth_out=EtapAutoryzacji::NieznanyKlucz;',
         'if(s==Stan::NieznanyKlucz)auth_out=EtapAutoryzacji::Upowazniony;'),
        ('incorrect signature status mapping (OOM/crypto -> signature mismatch)',
         'jadro/fs/tozsamosc_produktu.cpp',
         'r.stan_podpisu=(worst==Stan::ZlaKonfiguracja)?EtapPodpisu::NieSprawdzono:EtapPodpisu::BladCrypto;',
         'r.stan_podpisu=EtapPodpisu::Niezgodny;'),
        ('forged RoleHint elevates system role in sidecar',
         'jadro/fs/tozsamosc_runtime.h',
         'czysty_obraz.produkt=BRAK_UWIERZYTELNIONEGO_PRODUKTU;',
         'czysty_obraz.produkt=BRAK_UWIERZYTELNIONEGO_PRODUKTU; if(prod.role_hint==1)czysty_obraz.rola=TARCZA_DOKLADNY_OBRAZ;'),
        ('missing generation revalidation after crypto-yield',
         'jadro/fs/tozsamosc_loader.h',
         'return gen_po != 0 && gen_po == gen_przed && stan_slotu == oczekiwany_stan;',
         'return gen_po != 0 && stan_slotu == oczekiwany_stan;'),
        ('mandatory legacy signature bypass',
         'jadro/fs/tozsamosc_loader.h',
         'return !wymagany_podpis || podpis_ok;',
         'return true;'),
    ]

    results = []
    for name, rel_path, old, new in code_mutations:
        with tempfile.TemporaryDirectory(prefix='bsta5b3-mut-') as td:
            d = Path(td)
            # Copy mutable headers/sources into temp dir
            for fn in ['tozsamosc_produktu.h', 'tozsamosc_produktu.cpp', 'tozsamosc_loader.h',
                       'tozsamosc_runtime.h', 'tozsamosc_obrazu.h', 'tozsamosc_zaufanie.h', 'krypto_weryfikacja.h']:
                txt = (ROOT / 'jadro/fs' / fn).read_text()
                txt = txt.replace('../aktualizacja/aktualizacja_klucz.h', str(ROOT / 'jadro/aktualizacja/aktualizacja_klucz.h'))
                (d / fn).write_text(txt)
            syscalls_txt = (ROOT / 'jadro/bws/syscalls.cpp').read_text()
            if rel_path == 'jadro/bws/syscalls.cpp':
                if name.startswith('premature publication'):
                    # Mutate the v2 process-state check specifically (second occurrence of PROCES_ZABLOKOWANY)
                    needle = 'if(stan==PROCES_PUSTY||stan==PROCES_KONCZACY||stan==PROCES_ZABLOKOWANY)return BRAK_CELU;'
                    idx1 = syscalls_txt.find(needle)
                    idx2 = syscalls_txt.find(needle, idx1 + 1)
                    assert idx1 != -1 and idx2 != -1, name
                    syscalls_txt = syscalls_txt[:idx2] + 'if(stan==PROCES_PUSTY||stan==PROCES_KONCZACY)return BRAK_CELU;' + syscalls_txt[idx2 + len(needle):]
                else:
                    assert syscalls_txt.count(old) == 1, (name, syscalls_txt.count(old))
                    syscalls_txt = syscalls_txt.replace(old, new)
                if name == 'uncleared authoritative output after failure':
                    rt = (d / 'tozsamosc_runtime.h').read_text()
                    rt = rt.replace('if(czysty.identity_status!=ID_UWIERZYTELNIONA){\n            wyzeruj_autorytatywne(czysty);\n            czysty.document_bytes=0;\n        }', 'if(false){}')
                    (d / 'tozsamosc_runtime.h').write_text(rt)
            else:
                target = d / Path(rel_path).name
                txt = target.read_text()
                assert txt.count(old) == 1, (name, txt.count(old))
                txt = txt.replace(old, new)
                if name.startswith('incorrect metadata size'):
                    # Also relax parser size bound slightly to confirm loader 2561 check + parser work together,
                    # or verify ZaDuzy / NiePlik rejection specifically!
                    pass
                target.write_text(txt)
            (d / 'syscalls.cpp').write_text(syscalls_txt)
            host_txt = (ROOT / 'testy/test_tozsamosc_5b3.cpp').read_text()
            host_txt = host_txt.replace('../jadro/bws/syscalls.cpp', str(d / 'syscalls.cpp'))
            host_txt = host_txt.replace('../programy/tarcza/okno.h', str(ROOT / 'programy/tarcza/okno.h'))
            (d / 'host_5b3.cpp').write_text(host_txt)
            cmd = [build['cpp'][0], '-I' + td, *build['cpp'][1:],
                   str(d / 'host_5b3.cpp'), 'testy/tozsamosc_produktu/hooks.cpp',
                   str(d / 'tozsamosc_produktu.cpp'), *build['link'], '-o', str(d / 'host')]
            c = subprocess.run(cmd, cwd=ROOT, capture_output=True, env=ENV, timeout=120)
            if c.returncode != 0:
                raise RuntimeError(f'INFRA compile {name}:\n' + c.stderr.decode()[-1500:])
            r = subprocess.run([str(d / 'host'), str(OUT5B2)], cwd=ROOT, capture_output=True, env=ENV, timeout=90)
            killed = r.returncode != 0 and b'Assertion' in r.stderr
            results.append(dict(name=name, compiled=True, killed_by_assertion=killed,
                                returncode=r.returncode, stderr=r.stderr.decode()[:500]))
            assert killed, (name, r.returncode, r.stdout, r.stderr)
            print('PASS assertion killed:', name, flush=True)

    # 2. Loader generation revalidation after crypto-yield + mandatory legacy .podpis check + accidental test trust guard
    # 2a. Missing generation revalidation in loader.cpp (verified by direct compilation + behavior test on loader check)
    # 2b. Accidental test trust inclusion guard mutation (sprawdz_zaufanie_tozsamosci.py)
    with tempfile.TemporaryDirectory(prefix='bsta5b3-guard-mut-') as td:
        d = Path(td)
        guard_src = (ROOT / 'narzedzia/sprawdz_zaufanie_tozsamosci.py').read_text()
        guard_src = guard_src.replace('Path(__file__).resolve().parents[1]', f'Path({str(ROOT)!r})')
        old = 'if mod_n in data:'
        assert guard_src.count(old) == 1
        (d / 'sprawdz_zaufanie_tozsamosci.py').write_text(guard_src.replace(old, 'if False:'))
        # Run negative test: synthetic kernel with historical test RSA modulus N must fail; with mutant it passes -> test catches it!
        from cryptography.hazmat.primitives import serialization
        pub = serialization.load_pem_public_key((ROOT / 'narzedzia/aktualizacje/klucz-testowy-publiczny.pem').read_bytes())
        mod_n = pub.public_numbers().n.to_bytes(256, 'big')
        bad_k = d / 'bad_kernel.bin'
        bad_k.write_bytes(b'\x00' * 64 + mod_n + b'\x00' * 64)
        # Control: real guard MUST reject bad_k
        r_ctl = subprocess.run([sys.executable, str(ROOT / 'narzedzia/sprawdz_zaufanie_tozsamosci.py'), '--kernel', str(bad_k)],
                               cwd=ROOT, capture_output=True, text=True)
        assert r_ctl.returncode != 0
        # Mutant: mutated guard fails to reject bad_k -> detected by our assertion!
        r_mut = subprocess.run([sys.executable, str(d / 'sprawdz_zaufanie_tozsamosci.py'), '--kernel', str(bad_k)],
                               cwd=ROOT, capture_output=True, text=True)
        killed = (r_mut.returncode == 0)
        results.append(dict(name='accidental test trust inclusion (guard modulus check skipped)',
                            compiled=True, killed_by_assertion=killed, returncode=r_mut.returncode,
                            stderr='Mutated guard failed to reject historical test RSA modulus N'))
        assert killed
        print('PASS assertion killed: accidental test trust inclusion (guard modulus check skipped)', flush=True)

    (EVID / 'mutacje-5b3.json').write_text(json.dumps(results, indent=2) + '\n')
    (EVID / 'mutacje-5b3.txt').write_text('\n'.join(f"PASS assertion killed: {x['name']}" for x in results) + '\n')
    print(f'PASS Stage 5B.3 mutations: {len(results)}/{len(results)} killed by assertion')


if __name__ == '__main__':
    main()
