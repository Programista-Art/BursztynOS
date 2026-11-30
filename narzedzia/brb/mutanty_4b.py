#!/usr/bin/env python3
"""BRB Faza 4B - kontrole negatywne (mutanty) testu hosta test-brb-4b.

Kazdy mutant: kopia rozruch/brb + jadro/mm + jadro/arch + plikow testu do katalogu tymczasowego (drzewo robocze
NIE jest modyfikowane), jedna podmiana tekstu (dokladnie jedno wystapienie), kompilacja z flagami Makefile
(ASan + UBSan; -Werror zastapione -w, bo mutant moze legalnie wygenerowac ostrzezenie), uruchomienie z limitem czasu.

Klasy wyniku (rozlaczne):
  WYKRYTY_ASERCJA   - test zakonczony kodem != 0 i co najmniej jedna linia "FAIL" (oczekiwana asercja semantyczna)
  WYKRYTY_SANITIZER - raport ASan/UBSan (blad pamieci/UB wywolany mutacja) - wykrycie, ale nie asercja semantyczna
  PRZEZYL           - test przeszedl (kod 0) - luka w testach albo mutant rownowazny
  TIMEOUT           - przekroczony limit czasu; cala grupa procesow zabita (SIGKILL)
  KOMPILACJA        - mutant sie nie skompilowal (NIE liczy sie jako wykrycie)
  INFRASTRUKTURA    - wzorzec nieznaleziony/niejednoznaczny, brak wejsc, awaria bez FAIL i bez sanitizera itp.
                      (NIE liczy sie jako wykrycie)

Kontrola (mutant pusty) musi dac PRZEZYL - inaczej kampania jest przerywana jako INFRASTRUKTURA.
Wejscie jadra (moze byc twardym dowiazaniem artefaktu produkcyjnego) jest tylko czytane; SHA-256 jadra i plikow
zrodlowych drzewa roboczego jest porownywane przed i po kampanii. Raport zapisywany do NOWEGO pliku (bez nadpisania).

Uzycie: python3 narzedzia/brb/mutanty_4b.py [--tylko M3,M4] [--limit 600] [--raport sciezka]
"""
import argparse
import datetime
import hashlib
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile

R = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
JADRO = os.path.join(R, ".brb-build/r1b/produkcyjne/system_operacyjny.stripped")
JADRO_ELF = os.path.join(R, ".brb-build/r1b/produkcyjne/system_operacyjny.bin")
SYMBOLE = ["__kernel_start", "__boot_end", "__text_start", "__text_end", "__rodata_start", "__rodata_end",
           "__data_start", "__kernel_dynamic_end", "__kernel_end"]

MUTANTY = [
    ("kontrola", "rozruch/brb/wspolne/acpi_rsdp.cpp", "namespace brb {", "namespace brb {"),
    ("M1-runtime-jako-RAM", "rozruch/brb/wspolne/mapa_normalizowana.cpp",
     "if ((atrybuty & MN_ATRYBUT_RUNTIME) && ram(k))", "if (false && (atrybuty & MN_ATRYBUT_RUNTIME) && ram(k))"),
    ("M2-fb-kolejnosc-kanalow", "rozruch/brb/wspolne/grafika_tryb.cpp",
     "w->poz_r = 16; w->rozm_r = 8;", "w->poz_r = 0; w->rozm_r = 8;"),
    ("M3-weryfikator-bez-firmware", "rozruch/brb/wspolne/weryfikacja_informacji.cpp",
     "if (ty != ocz) return blad(B::MapaNiezgodnaZFirmware, 0, a);",
     "if (false && ty != ocz) return blad(B::MapaNiezgodnaZFirmware, 0, a);"),
    ("M4-tlumacz-bez-wlasnosci-tablic", "rozruch/brb/wspolne/kontrakt_natywny.cpp",
     "if (!opisana) return nullptr;", "(void)opisana;"),
    ("M5-straznik-IST-mapowany", "rozruch/brb/uefi/faza_4b.cpp",
     "dodaj_t(r->ist_pa + (2 * i + 1) * STRONA, STRONA, PlanPrzejscia::KLASA_STOS, ZASOB_STOS);",
     "dodaj_t(r->ist_pa + (2 * i) * STRONA, 2 * STRONA, PlanPrzejscia::KLASA_STOS, ZASOB_STOS);"),
    ("M6-finalizacja-bez-uniewaznienia", "rozruch/brb/wspolne/finalizacja_mapy.cpp",
     "    f->stan = StanMapy::Brak;\n    f->blad_mapy", "    f->blad_mapy"),
    ("M7-acpi-bez-sumy-rozszerzonej", "rozruch/brb/wspolne/acpi_rsdp.cpp",
     "if (suma_bajtow(pelny, dl) != 0) return BladAcpi::ZlaSumaRozszerzona;", ""),
    ("M8-xbgr-akceptowany", "rozruch/brb/wspolne/grafika_tryb.cpp",
     "case GOP_FORMAT_RGBX: return BladGrafiki::FormatXbgr;", "case GOP_FORMAT_RGBX: return BladGrafiki::Brak;"),
    ("M9-limit-PMM-128", "rozruch/brb/wspolne/mapa_normalizowana.h",
     "constexpr uint32_t MN_MAKS_RAM_JADRA = MN_SLOTY_HHDM_JADRA - MN_SLOTY_ZAJETE_PRZEZ_OBRAZ;",
     "constexpr uint32_t MN_MAKS_RAM_JADRA = MN_SLOTY_HHDM_JADRA;"),
    ("M10-finalizacja-zapis-przed-walidacja", "rozruch/brb/wspolne/finalizacja_mapy.cpp",
     "    f->blad_kontraktu = KP::waliduj(&k, sizeof(k), nullptr, nullptr);\n"
     "    if (f->blad_kontraktu != KP::Blad::OK) return BladFinalizacji::Kontrakt;\n    UkladInformacji zapisany",
     "    UkladInformacji zapisany"),
    ("M11-tag12-bez-kontroli-runtime", "rozruch/brb/uefi/faza_4b.cpp",
     "klasa_zakresu(p.mapa, st_pa, sizeof(EFI_SYSTEM_TABLE), &k) && k == KlasaNormalizowana::UslugiRuntime", "true"),
    # Nowe po audycie terminacji / wlasnosci tablic (2026-11-30).
    ("M12-zasob-wlasny-bez-kontroli-przepelnienia", "rozruch/brb/wspolne/weryfikacja_informacji.cpp",
     "if (z.dlugosc == 0 || z.pa > ~0ULL - z.dlugosc) return blad(B::ZasobPozaRam, 0, z.pa);", ""),
    ("M13-PS-w-PML4E-akceptowany", "rozruch/brb/wspolne/kontrakt_natywny.cpp",
     "if (poziom == 4 && (e & (1ULL << 7))) return false;", ""),
    # M14 jest ROWNOWAZNY na obserwowalnym zachowaniu (luka zawsze konczy sie wczesniej bledem typu) - pozostawiony
    # jako dowod warstwowosci; M15/M16 sprawdzaja kazda warstwe terminacji osobno (oczekiwane: wykrycie, NIE timeout).
    ("M14-typ_pod-bez-postepu-w-luce", "rozruch/brb/wspolne/weryfikacja_informacji.cpp",
     "    *koniec = nastepny;\n    return 0;", "    return 0;"),
    ("M15-M3+M14-tylko-jawna-kontrola-postepu", [
        ("rozruch/brb/wspolne/weryfikacja_informacji.cpp", "if (ty != ocz) return blad(B::MapaNiezgodnaZFirmware, 0, a);",
         "if (false && ty != ocz) return blad(B::MapaNiezgodnaZFirmware, 0, a);"),
        ("rozruch/brb/wspolne/weryfikacja_informacji.cpp", "    *koniec = nastepny;\n    return 0;", "    return 0;")]),
    ("M16-M3-bez-jawnych-kontroli-tylko-typ_pod", [
        ("rozruch/brb/wspolne/weryfikacja_informacji.cpp", "if (ty != ocz) return blad(B::MapaNiezgodnaZFirmware, 0, a);",
         "if (false && ty != ocz) return blad(B::MapaNiezgodnaZFirmware, 0, a);"),
        ("rozruch/brb/wspolne/weryfikacja_informacji.cpp",
         "            if (kon <= a) return blad(B::MapaNiepoprawna, 0, a);   // brak postepu: nie powinno wystapic\n", ""),
        ("rozruch/brb/wspolne/weryfikacja_informacji.cpp", "            if (kon <= a) return blad(B::MapaNiepoprawna, 0, a);\n", "")]),
]

SAN = re.compile(r"ERROR: AddressSanitizer|runtime error:|ERROR: LeakSanitizer|UndefinedBehaviorSanitizer")


def sha(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def drzewo_sha():
    wynik = {}
    for kat in ("rozruch/brb", "jadro/mm", "jadro/arch", "testy"):
        for d, _, pliki in os.walk(os.path.join(R, kat)):
            for p in pliki:
                if p.endswith((".cpp", ".h", ".inc", ".S", ".asm")):
                    q = os.path.join(d, p)
                    wynik[os.path.relpath(q, R)] = sha(q)
    return wynik


def polecenie_kompilacji():
    out = subprocess.run(["make", "-n", "-B", ".brb-build/host/test-brb-4b"], cwd=R, capture_output=True, text=True)
    linie = out.stdout.replace("\\\n", " ").splitlines()
    cmd = next((l for l in linie if l.startswith("g++") and "test_brb_4b.cpp" in l), None)
    if not cmd:
        raise RuntimeError("nie znaleziono polecenia kompilacji test-brb-4b w make -n")
    cmd = cmd.replace("-Werror", "-w").replace("-o .brb-build/host/test-brb-4b", "-o test-mutant")
    # Sciezki -I wzgledne -> bezwzgledne do drzewa (poza "-I." = kopia mutanta, przeszukiwana pierwsza).
    cmd = re.sub(r" -I(?!\.(\s|$))(\S+)", lambda m: " -I" + os.path.join(R, m.group(2)), cmd)
    return cmd


def argumenty_testu():
    args = [JADRO]
    for s in SYMBOLE:
        out = subprocess.run(["x86_64-linux-gnu-nm", JADRO_ELF], capture_output=True, text=True).stdout
        v = next((l.split()[0] for l in out.splitlines() if l.split()[-1:] == [s]), None)
        if v is None:
            raise RuntimeError("brak symbolu " + s)
        args.append(v)
    return args


def uruchom_mutant(nazwa, podmiany, cmd, args, limit, praca):
    d = tempfile.mkdtemp(prefix=nazwa + "-", dir=praca)
    try:
        for kat in ("rozruch/brb", "jadro/mm", "jadro/arch"):
            shutil.copytree(os.path.join(R, kat), os.path.join(d, kat))
        os.makedirs(os.path.join(d, "testy"))
        for p in ("test_brb_4b.cpp", "test_brb_4b_e2e.inc", "brb_elf_fixture.h"):
            shutil.copy2(os.path.join(R, "testy", p), os.path.join(d, "testy", p))
        for plik, stary, nowy in podmiany:
            cel = os.path.join(d, plik)
            tekst = open(cel).read()
            if tekst.count(stary) != 1:
                return "INFRASTRUKTURA", "wzorzec w %s wystepuje %d razy" % (plik, tekst.count(stary))
            open(cel, "w").write(tekst.replace(stary, nowy))
        k = subprocess.run(cmd, shell=True, cwd=d, capture_output=True, text=True)
        if k.returncode != 0:
            bl = [l for l in k.stderr.splitlines() if "error" in l][:2]
            return "KOMPILACJA", "; ".join(bl)
        env = dict(os.environ, ASAN_OPTIONS="detect_leaks=1", UBSAN_OPTIONS="halt_on_error=1")
        p = subprocess.Popen(["./test-mutant"] + args, cwd=d, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                             env=env, start_new_session=True)
        try:
            wyj, _ = p.communicate(timeout=limit)
        except subprocess.TimeoutExpired:
            os.killpg(p.pid, signal.SIGKILL)   # cala grupa: brak osieroconych procesow
            wyj, _ = p.communicate()
            t = wyj.decode(errors="replace")
            return "TIMEOUT", "po %d s; FAIL przed: %d; ostatnia: %s" % (
                limit, t.count("\nFAIL"), (t.strip().splitlines() or [""])[-1])
        t = wyj.decode(errors="replace")
        open(os.path.join(praca, nazwa + ".log"), "w").write(t)
        fail = sum(1 for l in t.splitlines() if l.startswith("FAIL"))
        podsum = next((l for l in reversed(t.splitlines()) if l.startswith("BRB 4B:")), "")
        if p.returncode == 0:
            return "PRZEZYL", podsum
        if SAN.search(t):
            return "WYKRYTY_SANITIZER", "kod %d; FAIL %d; %s" % (p.returncode, fail, podsum)
        if fail > 0:
            return "WYKRYTY_ASERCJA", "%d FAIL; %s" % (fail, podsum)
        return "INFRASTRUKTURA", "kod %d bez FAIL i bez raportu sanitizera" % p.returncode
    finally:
        shutil.rmtree(d, ignore_errors=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tylko", default="")
    ap.add_argument("--limit", type=int, default=600)
    ap.add_argument("--raport", default="")
    a = ap.parse_args()
    wybrane = [m for m in MUTANTY if m[0] == "kontrola" or not a.tylko or m[0].split("-")[0] in a.tylko.split(",")]
    znacznik = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    raport = a.raport or os.path.join(R, ".brb-build/4b/mutanty-%s.txt" % znacznik)
    if os.path.exists(raport):
        sys.exit("raport juz istnieje (nie nadpisuje): " + raport)
    praca = os.path.join(R, ".brb-build/4b/mutanty-praca")
    os.makedirs(praca, exist_ok=True)
    sha_jadra = sha(JADRO)
    drzewo = drzewo_sha()
    cmd = polecenie_kompilacji()
    args = argumenty_testu()
    linie = ["# BRB 4B mutanty %s; limit %d s; jadro %s (dowiazania: %d)" % (
        znacznik, a.limit, sha_jadra, os.stat(JADRO).st_nlink)]
    print(linie[0], flush=True)
    for m in wybrane:
        nazwa = m[0]
        podmiany = m[1] if isinstance(m[1], list) else [(m[1], m[2], m[3])]
        klasa, opis = uruchom_mutant(nazwa, podmiany, cmd, args, a.limit, praca)
        linie.append("%s: %s %s" % (nazwa, klasa, opis))
        print(linie[-1], flush=True)
        if nazwa == "kontrola" and klasa != "PRZEZYL":
            linie.append("PRZERWANO: kontrola nie przeszla - wyniki mutantow bylyby niewiarygodne")
            break
    ok_j = sha(JADRO) == sha_jadra
    ok_d = drzewo_sha() == drzewo
    linie.append("jadro niezmienione: %s; zrodla drzewa roboczego niezmienione: %s" % (ok_j, ok_d))
    print(linie[-1])
    with open(raport, "x") as f:
        f.write("\n".join(linie) + "\n")
    print("raport:", raport, "; logi mutantow:", praca)
    return 0 if ok_j and ok_d else 1


if __name__ == "__main__":
    sys.exit(main())
