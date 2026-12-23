#!/usr/bin/env python3
"""Kampania mutacji polityki G4 na osobnych kopiach modułów, przez pełną integrację syntetyczną."""
import argparse
import hashlib
import importlib.util
import json
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
DIR = ROOT / 'narzedzia/brb'
DMA = 'gpu_g4_dma_6s5a.py'
AK = 'akceptacja_gpu_g4_6s5a.py'
F = 'gpu_g4_6s5a.py'
PR = 'procedura_gpu_g4_6s5a.py'
MUTANTY = [
    ('M1-bajty-zadania', DMA, [('req == oczek if req is not None else None', 'True if req is not None else None')], ['zmienione-flagi','zmieniony-x','obcy-zasob','szerokosc']),
    ('M2-naglowek-odpowiedzi', DMA, [("k.w(struct.unpack('<IIQII', resp) == (0x1205, 0, 0, 0, 0),", 'k.w(True,')], ['padding-odpowiedzi']),
    ('M3-dlugosc-z-used', DMA, [('k.w(used_len == 24,', 'k.w(True,'), ("k.w(raw['used_len'] == used_len,", 'k.w(True,')], ['used-len']),
    ('M4-deskryptor-zadania', DMA, [("(pa, n, flagi) == (d['cmd_paddr'], 48, 1)", "(pa, n) == (d['cmd_paddr'], 48)")], ['bad-desc']),
    ('M5-rejestry-po-dma', AK, [("k.w(s == o.get('rejestry_surowe') and st.get('running') is False", "k.w(st.get('running') is False")], ['kontekst-po-dma']),
    ('M6-licznik-polecen', AK, [("b[0]-a[0] == przyrost and (b[1]-a[1]) & 0xffff == przyrost and (b[2]-a[2]) & 0xffff == przyrost and", '')], ['licznik']),
    ('M7-licznik-iniekcji', F, [("[r['p'][WSTRZYKNIECIA] for r in (r0, r1, r2)] == [0, 1, 1] and", '')], ['bez-iniekcji','dwie-iniekcje']),
    ('M8-ramki-zwolnienia', F, [("k.w(zak_b == zak_zw if zak_b is not None and zak_zw is not None else None,", "k.w(True if zak_b is not None and zak_zw is not None else None,")], ['zle-zwolnienie']),
    ('M9-retencja', F, [(" and not d['rekordy'] and d['backing_zatrzymanych'] == 0", '')], ['wolne-przy-retencji']),
    ('M10-fence', F, [('    G.ocen_slad_globalny(k, s)', '    pass'),
                     ("k.w(wynik == 1 if wynik is not None else None, f'{opis}: potwierdzenie z poprawnym fence')", "k.w(True if wynik is not None else None, f'{opis}: potwierdzenie z poprawnym fence')")], ['fence']),
    ('M11-awaria-launchera', PR, [("elif kod != 0 or pod['wynik'] != 'OK' or pod['alarmy_agenta'] != 0:", 'elif False:')], ['launcher']),
    ('M12-wczesne-pci', AK, [('        F.ocen_wczesne(k, dw, d, zd)', '        pass')], ['wczesne-pci']),
    ('M17-ponowne-uzbrojenie', AK, [("k.w(all(o['rek']['p'][F.UZBROJENIE] == 0 for o in zd) and", 'k.w(')], ['ponowne-uzbrojenie']),
    ('M16-publikacja-A', AK, [('            ocen_publikacje(k, zd[0])', '            pass')], ['flush-odrzucony']),
    ('M14-wlasnosc-pmm', F, [("k.w(G.stan_zakresow(o['mapa'], o['dost'], zak, oczek), opis)", 'k.w(True, opis)')], ['wolny-A-spojne-map']),
    ('M15-kolejnosc-zwolnienia', F, [('    G.ocen_slad_globalny(k, s)', '    pass'), ('k.w(seq == sorted(seq),', 'k.w(True,'), ('k.w(rzeczywiste == wymagane if len(rzeczywiste) >= len(wymagane) else None,', 'k.w(True,')], ['kolejnosc-zwolnienia']),
    ('M13-promocja-natywna', AK, [("else 'AKCEPTACJA-TESTOWA')", "else 'AKCEPTACJA-NATYWNA')"),
                                 ("'AKCEPTACJA-TESTOWA': 0", "'AKCEPTACJA-NATYWNA': 0")], ['pozytywny']),
]


def sha(p):
    return hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest()


def przypadek(plik, nazwa, scenariusz, kat):
    sys.path[:0] = [str(ROOT/'testy'), str(DIR)]
    import test_6s5a_gpu_g4_adapter as T
    if plik:
        spec = importlib.util.spec_from_file_location('mutant_g4', plik)
        mod = importlib.util.module_from_spec(spec); spec.loader.exec_module(mod)
        if nazwa == DMA: T.AK.DMA = mod
        elif nazwa == AK: T.AK = T.PR.AK = mod
        elif nazwa == F: T.AK.F = mod
        elif nazwa == PR: T.PR = mod
    _, w = T.przebieg(kat, None if scenariusz == 'pozytywny' else scenariusz)
    print(json.dumps(w, ensure_ascii=False))


def main():
    a = argparse.ArgumentParser(description=__doc__)
    a.add_argument('--wyjscie', type=pathlib.Path, required=True)
    a.add_argument('--mutant-plik', type=pathlib.Path)
    a.add_argument('--nazwa')
    a.add_argument('--przypadek')
    o = a.parse_args()
    wy = o.wyjscie.resolve(); wy.mkdir(exist_ok=False)
    if o.przypadek:
        przypadek(o.mutant_plik, o.nazwa, o.przypadek, wy); return 0
    wyn = {'zrodla': {n: sha(DIR/n) for n in (DMA, AK, F, PR, 'sesja_gpu_g4_6s5a.py')},
           'test_sha256': sha(ROOT/'testy/test_6s5a_gpu_g4_adapter.py'), 'mutanty': []}
    baza=wy/'baza'; baza.mkdir(); wyn['baza']={}
    for scen in sorted({s for _,_,_,lista in MUTANTY for s in lista}):
        r=subprocess.run([sys.executable,'-B',__file__,'--wyjscie',str(baza/scen),'--przypadek',scen],
                         capture_output=True,text=True,timeout=90,cwd=ROOT)
        (baza/(scen+'.log')).write_text(r.stdout+r.stderr)
        if r.returncode: raise RuntimeError(f'Niepoprawny przebieg bazy {scen}')
        w=json.loads(r.stdout.splitlines()[-1]); oczek='AKCEPTACJA-TESTOWA' if scen=='pozytywny' else 'ODRZUCONE'
        if w['decyzja']!=oczek: raise RuntimeError(f'Sprzeczny wynik bazy {scen}: {w["decyzja"]}')
        wyn['baza'][scen]=w['decyzja']
    for ident, nazwa, zmiany, przypadki in MUTANTY:
        d=wy/ident; d.mkdir(); tekst=(DIR/nazwa).read_text()
        for stary, nowy in zmiany:
            if tekst.count(stary) != 1: raise ValueError(f'{ident}: niejednoznaczna kotwica {stary}')
            tekst=tekst.replace(stary,nowy,1)
        p=d/nazwa; p.write_text(tekst)
        wiersze=[]
        for scen in przypadki:
            r=subprocess.run([sys.executable,'-B',__file__,'--wyjscie',str(d/('test-'+scen)),
                              '--mutant-plik',str(p),'--nazwa',nazwa,'--przypadek',scen],capture_output=True,text=True,timeout=90,cwd=ROOT)
            (d/(scen+'.log')).write_text(r.stdout+r.stderr)
            if r.returncode: raise RuntimeError(f'{ident}/{scen}: niepoprawne wykonanie mutanta, kod {r.returncode}')
            w=json.loads(r.stdout.splitlines()[-1]); oczek='AKCEPTACJA-TESTOWA' if scen=='pozytywny' else 'ODRZUCONE'
            wykryty=w['decyzja']!=oczek
            wiersze.append(dict(przypadek=scen,baza=oczek,mutant=w['decyzja'],wykryty=wykryty))
        wynik={'id':ident,'sha256':sha(p),'wynik':'WYKRYTY' if all(x['wykryty'] for x in wiersze) else 'NIEWYKRYTY','przypadki':wiersze}
        wyn['mutanty'].append(wynik); print(json.dumps(wynik,ensure_ascii=False),flush=True)
    (wy/'wyniki.json').write_text(json.dumps(wyn,indent=2,ensure_ascii=False)+'\n')
    return 0 if all(x['wynik']=='WYKRYTY' for x in wyn['mutanty']) else 1


if __name__=='__main__':raise SystemExit(main())
