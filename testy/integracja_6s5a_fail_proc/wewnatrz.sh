#!/bin/bash
# Uprzaz 6-S.5a-FAIL-PROC (SYNTETYCZNA), wnetrze bwrap: RZECZYWISTY skrypt wykonania w trybie 'uruchom', potem kopia stanu tmpfs.
# FAIL-AUD-R: UPRZAZ_HISTORIA != '' -> przed skryptem stan historyczny / kolizje przestrzeni nazw (historia.py), po - skroty.
S=$1; KAT=$2
cd /home/programista-art/Pulpit/Bursztyn/BursztynOS
INTEG=testy/integracja_6s5a_fail_proc
if [ -n "${UPRZAZ_HISTORIA:-}" ]; then
  python3 -I -B $INTEG/historia.py przygotuj "$S" "$UPRZAZ_HISTORIA" "$KAT/historia-przed.json" > "$KAT/historia.log" 2>&1 \
    || { echo 98 > "$KAT/kod.txt"; exit 0; }
fi
bash .brb-build/6s5a-fail-prep/natywne/preflight-i-sesja-f.sh "$S" uruchom > "$KAT/wyjscie.log" 2>&1
echo $? > "$KAT/kod.txt"
mkdir -p "$KAT/po"
[ -e .brb-build/6s5a-fail ] && cp -a .brb-build/6s5a-fail "$KAT/po/6s5a-fail"
for f in decyzja-$S.json procedura-$S.json; do [ -e .brb-build/6s5a-fail-prep/$f ] && cp -a .brb-build/6s5a-fail-prep/$f "$KAT/po/"; done
[ -e .brb-build/6s5a-fail-prep/wyniki-sesji ] && cp -a .brb-build/6s5a-fail-prep/wyniki-sesji "$KAT/po/wyniki-sesji"
if [ -n "${UPRZAZ_HISTORIA:-}" ]; then
  python3 -I -B $INTEG/historia.py skroty "$S" "$KAT/historia-przed.json" "$KAT/historia-po.json" >> "$KAT/historia.log" 2>&1
fi
exit 0
