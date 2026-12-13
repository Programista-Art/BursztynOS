"""Uprzaz 6-S.5a-FAIL-PROC (SYNTETYCZNA): RZECZYWISTY adapter sesja_awaryjna_6s5a (main -> przebieg) bez QEMU.
Podmienione wylacznie: subprocess.Popen dla argv[0] 'qemu-system*' (atrapa procesu, ktory 'zakonczyl sie' kodem 0)
oraz uruchom_ovmf.Qmp (atrapa: query-kvm enabled). Katalog dossier i dowody.json tworzy kod adaptera."""
import json, os, pathlib, subprocess, sys
REPO = pathlib.Path('/home/programista-art/Pulpit/Bursztyn/BursztynOS')
sys.dont_write_bytecode = True
sys.path.insert(0, str(REPO / 'narzedzia/brb'))
import sesja_awaryjna_6s5a as SA  # noqa: E402
import uruchom_ovmf as U  # noqa: E402
KAT = os.environ['UPRZAZ_KAT']
_Popen = subprocess.Popen


class AtrapaProcesu:
    pid, returncode = -1, 0
    def poll(self): return 0
    def wait(self, timeout=None): return 0
    def kill(self): pass


def popen(args, *a, **k):
    if isinstance(args, (list, tuple)) and args and os.path.basename(str(args[0])).startswith('qemu-system'):
        with open(KAT + '/qemu-przechwycone.jsonl', 'a') as f:
            f.write(json.dumps({'przechwycono_przez_atrape': [str(x) for x in args]}) + '\n')
        return AtrapaProcesu()
    return _Popen(args, *a, **k)


class AtrapaQmp:
    def __init__(self, sock, limit=30): pass
    def polecenie(self, cmd, **kw):
        with open(KAT + '/qmp-atrapa.jsonl', 'a') as f:
            f.write(json.dumps({'cmd': cmd}) + '\n')
        return {'return': {'enabled': True, 'present': True}} if cmd == 'query-kvm' else {'return': {}}


subprocess.Popen = popen
U.Qmp = AtrapaQmp
sys.argv = [str(REPO / 'narzedzia/brb/sesja_awaryjna_6s5a.py')] + sys.argv[1:]
sys.exit(SA.main())
