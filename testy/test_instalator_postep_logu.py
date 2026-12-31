#!/usr/bin/env python3
"""Faza 6-R-P: wiersze '[INSTALL] progress=N stage=S' w logu szeregowym instalatora musza byc niemalejace.

Stan postepu publikuje set_progress -> log_progress (monotonicznosc: instalator_postep_nowy). Stale wiersze
klog_serial("[INSTALL] progress=N stage=S") sa dozwolone WYLACZNIE jako znacznik wejscia w etap:
  - pierwsza instrukcja jednorazowego bloku wejscia (pierwszy 'if(...){' galezi 'stage==INST_X'),
  - N i S rowne wartosci i nazwie etapu z przejscia 'set_progress(N,POSTEP_Y...);stage=INST_X;' (dla INST_GPT: 0),
  - wiersz COMPLETE tylko bezposrednio po set_progress(100,POSTEP_COMPLETE,0,0,true) po wszystkich kontrolach.
Integracja z Ustawieniami/Tarcza: instalator nie ma juz stalych wierszy postepu - wejscie w etap loguje samo
set_progress (changed_stage), a galeria jest osobnym etapem POSTEP_GALERIA (90..92, miedzy WALLPAPERS i VERIFY).
Reguly stalych wierszy pozostaja w mocy (gdyby wrocily), a test dodatkowo pilnuje pelnosci i kolejnosci etapow.
Dawny wiersz 'progress=75 stage=GALLERY' (po opublikowanych 80/90) lamal te reguly - test go wykrywa.
Harness (narzedzia/instalator/qemu_install.py) NIE jest zmieniany ani lagodzony.
"""
import pathlib
import re
import sys
import unittest

KORZEN = pathlib.Path(__file__).resolve().parents[1]
ZRODLO = KORZEN / "jadro/gui/instalator.cpp"
NAZWY = ["PREPARE", "GPT", "ESP", "BSP2FORMAT", "SYSTEMFILES", "WALLPAPERS", "GALLERY", "VERIFY", "COMPLETE"]
POSTEP = {"POSTEP_PRZYGOTOWANIE": 0, "POSTEP_GPT": 1, "POSTEP_ESP": 2, "POSTEP_BSP2": 3, "POSTEP_SYSTEM": 4,
          "POSTEP_TAPETY": 5, "POSTEP_GALERIA": 6, "POSTEP_WERYFIKACJA": 7, "POSTEP_COMPLETE": 8}
LITERAL = re.compile(r'klog_serial\("\[INSTALL\] progress=(\d+) stage=(\w+)"\);')


def naruszenia(tekst):
    """Zwraca liste naruszen regul stalych wierszy postepu (pusta = OK)."""
    bledy = []
    przejscia = {}
    for m in re.finditer(r'set_progress\((\d+),(POSTEP_\w+)[^;]*\);\s*stage=(INST_\w+);', tekst):
        przejscia[m.group(3)] = (int(m.group(1)), NAZWY[POSTEP[m.group(2)]])
    for m in re.finditer(r'stage=(INST_GPT);', tekst):
        przejscia.setdefault(m.group(1), (0, "GPT"))
    for m in LITERAL.finditer(tekst):
        n, s = int(m.group(1)), m.group(2)
        if s not in NAZWY:
            bledy.append(f"{s}: nie jest etapem postepu (progress_name)")
            continue
        if s == "COMPLETE":
            przed = tekst[:m.start()].rstrip()
            if n != 100 or not przed.endswith("set_progress(100,POSTEP_COMPLETE,0,0,true);stage=INST_KONIEC;"):
                bledy.append("COMPLETE: nie bezposrednio po set_progress(100,...,true)")
            continue
        galaz = list(re.finditer(r'stage==(INST_\w+)\)\{', tekst[:m.start()]))
        if not galaz:
            bledy.append(f"{s}: poza galezia etapu")
            continue
        g = galaz[-1]
        miedzy = tekst[g.end():m.start()]
        if not re.fullmatch(r'\s*if\([^{};]*\)\{\s*', miedzy):
            bledy.append(f"{s}={n}: nie jest pierwsza instrukcja jednorazowego bloku wejscia w {g.group(1)}")
            continue
        if przejscia.get(g.group(1)) != (n, s):
            bledy.append(f"{s}={n}: niezgodne z przejsciem do {g.group(1)} {przejscia.get(g.group(1))}")
    return bledy


def niemalejace(log):
    """Ta sama asercja co qemu_install.install (bez zmian): wartosci niemalejace i <= 100."""
    v = [int(x) for x in re.findall(r'\[INSTALL\] progress=(\d+) stage=', log)]
    return all(a <= b <= 100 for a, b in zip(v, v[1:]))


class PostepLogu(unittest.TestCase):
    def tekst(self):
        return ZRODLO.read_text(encoding="utf-8")

    def test_brak_naruszen_w_zrodle(self):
        self.assertEqual(naruszenia(self.tekst()), [])

    def test_brak_wiersza_gallery(self):
        self.assertNotIn("stage=GALLERY", self.tekst())

    def test_wszystkie_etapy_maja_znacznik_wejscia(self):
        # Kazdy etap jest publikowany przez set_progress, w kolejnosci, ze stala wartoscia wejscia niemalejaca.
        t = self.tekst()
        self.assertEqual(LITERAL.findall(t), [])
        cialo = t[t.index("void set_progress("):t.index("void snapshot(")]
        for wymagane in ("if(!instalator_etap_postepu_poprawny(progress_stage,progressStage))return;",
                         "progress=instalator_postep_nowy(progress,percent,complete)",
                         "const bool changed_stage=progress_stage!=old_stage;",
                         "if(changed_stage||crossed_ten||progress==100)log_progress(progress,progress_stage);"):
            self.assertIn(wymagane, cialo)
        self.assertEqual(len(re.findall(r'\blog_progress\(', t)), 2)   # definicja i jedyne wywolanie (set_progress)
        nazwy = re.search(r'progress_name\(uint32_t value\)\{\s*static const char\* names\[\]=\{([^}]*)\}', t).group(1)
        self.assertEqual(re.findall(r'"(\w+)"', nazwy), NAZWY)
        wejscia = {}
        for m in re.finditer(r'set_progress\((\d+),(POSTEP_\w+)', t):
            wejscia.setdefault(NAZWY[POSTEP[m.group(2)]], int(m.group(1)))
        self.assertEqual(wejscia, {"GPT": 0, "ESP": 12, "BSP2FORMAT": 30, "SYSTEMFILES": 45, "WALLPAPERS": 75,
                                   "GALLERY": 90, "VERIFY": 92, "COMPLETE": 100})

    def test_wykrywa_dawny_blad(self):
        # Dawna postac (HEAD 8e526b7): staly wiersz w bloku galerii po opublikowanych 80/90.
        t = self.tekst().replace('klog_serial("[INSTALL] galeria: start");',
                                 'klog_serial("[INSTALL] progress=75 stage=GALLERY");')
        self.assertTrue(any("GALLERY" in b for b in naruszenia(t)))

    def test_wykrywa_wiersz_wewnatrz_etapu(self):
        # Prawidlowa nazwa etapu, ale wiersz poza blokiem wejscia (np. po petli kopiowania) - takze odrzucony.
        t = self.tekst().replace('klog_serial("[INSTALL] galeria: start");',
                                 'klog_serial("[INSTALL] progress=75 stage=WALLPAPERS");')
        self.assertTrue(any("WALLPAPERS" in b for b in naruszenia(t)))

    def test_wykrywa_zly_complete(self):
        koniec = "set_progress(100,POSTEP_COMPLETE,0,0,true);stage=INST_KONIEC;"
        wiersz = 'klog_serial("[INSTALL] progress=100 stage=COMPLETE");'
        self.assertEqual(self.tekst().count(koniec), 1)
        self.assertEqual(naruszenia(self.tekst().replace(koniec, koniec + wiersz)), [])
        for zle in (koniec + "x();" + wiersz, wiersz + koniec):
            self.assertTrue(any("COMPLETE" in b for b in naruszenia(self.tekst().replace(koniec, zle))))

    def test_complete_po_kontrolach(self):
        t = self.tekst()
        i = t.index("set_progress(100,POSTEP_COMPLETE,0,0,true)")
        for kontrola in ("Storage::rozruch_odczytaj_sektory", "esp_zweryfikowana=true", "if (!esp_zweryfikowana)",
                         "psf_znacznik_instalacji(disk_uuid,true)", "Storage::complete(layout.bsp,disk_uuid)"):
            self.assertLess(t.index(kontrola), i, kontrola)
        self.assertEqual(t.count(",true);stage=INST_KONIEC"), 1)
        self.assertEqual(len(re.findall(r'set_progress\([^;]*,\s*true\)', t)), 1)

    def test_dowod_kvm1(self):
        # Ciag z .brb-build/6r/instalacja/kvm1/wynik.json (przebieg KVM 2026-12-03, jadro sprzed poprawki).
        stary = [0, 0, 10, 12, 12, 20, 30, 30, 30, 40, 45, 45, 50, 60, 70, 75, 75, 80, 90, 75, 92, 92, 100, 100]
        etapy = ["GPT"] * 3 + ["ESP"] * 3 + ["BSP2FORMAT"] * 4 + ["SYSTEMFILES"] * 5 + ["WALLPAPERS"] * 4 + \
                ["GALLERY"] + ["VERIFY"] * 2 + ["COMPLETE"] * 2
        log = "\n".join(f"[INSTALL] progress={v} stage={s}" for v, s in zip(stary, etapy))
        self.assertFalse(niemalejace(log))
        bez = "\n".join(l for l in log.splitlines() if "stage=GALLERY" not in l)
        self.assertTrue(niemalejace(bez))   # jedynym naruszeniem byl wiersz GALLERY


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False, verbosity=1).result.wasSuccessful() else 1)
