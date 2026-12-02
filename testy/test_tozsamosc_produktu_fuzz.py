#!/usr/bin/env python3
from pathlib import Path
import subprocess,json,os
ROOT=Path(__file__).resolve().parents[1];OUT=ROOT/'.tarcza-test/etap5b2'
build=json.loads((OUT/'build.json').read_text());cpp=build['cpp'];link=build['link']
def run(cmd):subprocess.run([str(x) for x in cmd],cwd=ROOT,check=True,env=dict(os.environ,ASAN_OPTIONS='detect_leaks=1:halt_on_error=1',UBSAN_OPTIONS='halt_on_error=1'))
run([*cpp,'-fsanitize-coverage=trace-pc','-c','jadro/fs/tozsamosc_produktu.cpp','-o',OUT/'core-coverage.o'])
run([*cpp,'testy/tozsamosc_produktu/fuzz.cpp','testy/tozsamosc_produktu/coverage.cpp','testy/tozsamosc_produktu/hooks.cpp',OUT/'core-coverage.o',*link,'-o',OUT/'fuzz'])
(OUT/'corpus').mkdir(exist_ok=True)
run([OUT/'fuzz',OUT])
