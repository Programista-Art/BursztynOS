#!/usr/bin/env python3
# Run one command, save its exact argv, elapsed time, exit code and full output.
from pathlib import Path
import sys,subprocess,time,json
p=Path(__file__).resolve().parent
name=sys.argv[1];cmd=sys.argv[2:];t=time.monotonic()
with (p/(name+'.txt')).open('w') as f:r=subprocess.run(cmd,stdout=f,stderr=subprocess.STDOUT)
(p/(name+'.json')).write_text(json.dumps({'cmd':cmd,'kod':r.returncode,'czas_s':time.monotonic()-t},ensure_ascii=False,indent=2)+'\n')
print(name,r.returncode,flush=True)
raise SystemExit(r.returncode)
