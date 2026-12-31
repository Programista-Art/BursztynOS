#!/usr/bin/env python3
"""Ocena startów w narzędziu próby A/B: awaria kontrolowana 1.0.3 i zdanie instalatora o BPR są dozwolone, prawdziwa awaria,
GRUB, cichy reset i start z pominięciem BPR - nie. Bez QEMU; działa na krótkich logach złożonych z prawdziwych wierszy konsoli."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'narzedzia/brb'))
import proba_ab as A

FW = '\x1b[2J\x1b[001;001HBdsDxe: loading Boot0002 "UEFI Misc Device" from PciRoot(0x0)/Pci(0x6,0x0)\r\nBdsDxe: starting Boot0002 "UEFI Misc Device" from PciRoot(0x0)/Pci(0x6,0x0)\r\n'
BPR = FW + '[BRB] etap 1: wejscie UEFI\r\n'
PROBA = '[BRB] zainstalowany: proba uruchomienia slotu A odnotowana na dysku\r\n'
WEJSCIE = '[BRB] 4C skok: wejscie_jadra64 VA=0x1\r\n[WEJSCIE64] stan CPU i kontrakt poprawne\n[ROZRUCH] Wejscie natywne 64-bit: kontrakt przyjety.\n[VMM] start\n'
PULPIT = '[SYSTEM] Pulpit gotowy.\nSystem operacyjny gotowy!\n[DIAG[WM] Initial Desktop ready\n'
RESTART, KONIEC = '[POWER] Restart przez fallback 8042.\n', '[POWER] Shutdown ACPI S5.\n'


def jadro(v, koniec, przed=''):
    return BPR + przed + WEJSCIE + (f'[TEST] Jadro proby A/B: {v}\n' if v else '') + koniec


DOBRY = jadro('1.0.2', PULPIT + KONIEC)
ZLY = jadro('1.0.3', A.AWARIA + '\n', PROBA)
POWROT = jadro('1.0.2', PULPIT + RESTART) + ZLY + DOBRY
LADUNEK = '[INSTALL] BOOT PAYLOAD: BPR (natywny), SHA-256 BPR i jadra zgodne z manifestem.'
INSTALACJA = jadro('', PULPIT + LADUNEK + '\n')
MENU = BPR + '[BRB] akcja: ponowne uruchomienie (ResetSystem Cold)\r\n'

dobre = {
    'zwykły start': DOBRY,
    'instalacja ze zdaniem o BPR': INSTALACJA,
    'aktualizacja nieudana i powrót': POWROT,
    'ponowne uruchomienie wybrane w menu BPR': jadro('1.0.2', PULPIT + RESTART) + ZLY + MENU + DOBRY,
    'zamknięte okno na końcu logu': jadro('1.0.2', PULPIT),
}
zle = {
    'pusty log': '',
    'nagłówek GRUB': DOBRY.replace('[BRB] etap 1', 'GNU GRUB  version 2.12\r\n[BRB] etap 1'),
    'GRUB zamiast BPR': FW + 'Welcome to GRUB!\r\n' + WEJSCIE + PULPIT,
    'zdanie instalatora z dopiskiem': INSTALACJA.replace(LADUNEK, LADUNEK + ' GRUB uruchomiony'),
    'jądro bez BPR': FW + WEJSCIE.split('\r\n')[1] + PULPIT,
    'jądro bez skoku z BPR': BPR + WEJSCIE.split('\r\n')[1] + PULPIT,
    'jądro spoza ścieżki natywnej': BPR + '[BRB] 4C skok: wejscie_jadra64 VA=0x1\r\n[VMM] start\n' + PULPIT,
    'BPR dwa razy w jednym starcie': DOBRY.replace('[BRB] etap 1: wejscie UEFI\r\n', '[BRB] etap 1: wejscie UEFI\r\n' * 2),
    'BPR bez jądra i bez wyboru w menu': BPR + DOBRY,
    'cichy reset przed pulpitem': jadro('1.0.2', '') + DOBRY,
    'cichy reset po pulpicie': jadro('1.0.2', PULPIT) + DOBRY,
    'jądro bez pulpitu na końcu logu': jadro('1.0.2', ''),
    '1.0.3 bez komunikatu awarii kontrolowanej': jadro('1.0.2', PULPIT + RESTART) + jadro('1.0.3', '', PROBA) + DOBRY,
    'awaria kontrolowana w wersji 1.0.2': jadro('1.0.2', A.AWARIA + '\n', PROBA) + DOBRY,
    'awaria kontrolowana bez zapisu próby przez BPR': jadro('1.0.3', A.AWARIA + '\n') + DOBRY,
    'jądro działa dalej po awarii kontrolowanej': jadro('1.0.3', A.AWARIA + '\n' + PULPIT + RESTART, PROBA) + DOBRY,
    'brak powrotu po awarii kontrolowanej': ZLY,
    **{f'{z} w zwykłym starcie': jadro('1.0.2', PULPIT + z + ' x\n' + KONIEC) for z in A.W.AWARIE},
    **{f'{z} przed awarią kontrolowaną': jadro('1.0.3', z + ' x\n' + A.AWARIA + '\n', PROBA) + DOBRY for z in A.W.AWARIE},
    **{f'{z} po awarii kontrolowanej': jadro('1.0.3', A.AWARIA + '\n' + z + ' x\n', PROBA) + DOBRY for z in A.W.AWARIE},
}
bledy = 0
for oczekiwane, zbior in ((True, dobre), (False, zle)):
    for n, t in zbior.items():
        wady = A.ocen_starty(t)[1]
        ok = (not wady) == oczekiwane
        bledy += not ok
        print(('PASS ' if ok else 'FAIL ') + n + (f': {wady}' if not ok else ''))
print(f'PODSUMOWANIE: przypadki={len(dobre) + len(zle)}, zle={bledy}')
sys.exit(bool(bledy))
