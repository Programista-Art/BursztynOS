"""Położenie inwentarza modułów w katalogu przygotowania ISO.

Plik ma wpisy `menuentry "nazwa" { multiboot2 JĄDRO PARAMETRY / module2 PLIK ETYKIETA / boot }`. Uzupełniają go skrypty
package_*.py, a generuj_brb_cfg6.py robi z niego BRB.CFG. To dane budowy: plik nie trafia do ISO i nie czyta go żaden
program rozruchowy.
"""
INWENTARZ = 'boot/moduly.cfg'
