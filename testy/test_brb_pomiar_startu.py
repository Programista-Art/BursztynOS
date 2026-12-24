"""Pomiar startu: rozpoznawanie etapow w logu szeregowym (bez QEMU)."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'narzedzia/brb'))
import pomiar_startu as ps


class Test(unittest.TestCase):
    def test_starty(self):
        p, t = ps.Pomiar(), 100.0
        for uklad, etykieta in (('graficzny', 'grafika'), ('pelny', 'tekst')):
            p.podaj(f'[BRB] menu: konsola=160x42 uklad={uklad}', t)
            p.podaj('[BOOT-TELEMETRY] przed wyborem', t + 30)                  # namysl w menu nie jest mierzony
            p.podaj('[BRB] wpis wybrany: 1 "Uruchom" rodzaj=system (Enter)', t + 50)
            for i, (_, poczatek) in enumerate(ps.ETAPY):
                p.podaj(poczatek + ' x', t + 50 + (i + 1) / 4)
                p.podaj(poczatek + ' powtorzony', t + 90)
            self.assertEqual(p.gotowe[-1]['uklad'], etykieta)
            self.assertEqual(p.gotowe[-1]['rodzaj'], 'system')
            self.assertEqual(list(p.gotowe[-1]['etapy'].values()), [(i + 1) / 4 for i in range(len(ps.ETAPY))])
            t += 1000
        self.assertEqual(len(p.gotowe), 2)
        wiersze = []
        ps.porownaj(p.gotowe, wiersze.append)
        self.assertIn('tekst 1, grafika 1', wiersze[0])

    def test_przerwany_start(self):
        p = ps.Pomiar()
        p.podaj('[BRB] wpis wybrany: 3 "Uruchom ponownie" rodzaj=uruchom_ponownie (klawisz)', 1)
        p.podaj('[BRB] menu: konsola=160x42 uklad=pelny', 9)
        p.podaj('[BOOT-TELEMETRY] bez wyboru', 10)
        self.assertEqual(p.gotowe, [])


if __name__ == '__main__':
    unittest.main()
