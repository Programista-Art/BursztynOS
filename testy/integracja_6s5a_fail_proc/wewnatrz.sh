#!/bin/bash
# Uprzaz 6-S.5a-FAIL-PROC (SYNTETYCZNA), wnetrze bwrap: RZECZYWISTY skrypt wykonania w trybie 'uruchom', potem kopia stanu tmpfs.
S=$1; KAT=$2
cd /home/programista-art/Pulpit/Bursztyn/BursztynOS
bash .brb-build/6s5a-fail-prep/natywne/preflight-i-sesja-f.sh "$S" uruchom > "$KAT/wyjscie.log" 2>&1
echo $? > "$KAT/kod.txt"
mkdir -p "$KAT/po"
[ -e .brb-build/6s5a-fail ] && cp -a .brb-build/6s5a-fail "$KAT/po/6s5a-fail"
for f in decyzja-$S.json procedura-$S.json; do [ -e .brb-build/6s5a-fail-prep/$f ] && cp -a .brb-build/6s5a-fail-prep/$f "$KAT/po/"; done
exit 0
