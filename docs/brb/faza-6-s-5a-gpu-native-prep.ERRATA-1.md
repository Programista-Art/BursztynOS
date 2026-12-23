# Faza 6-S.5a-GPU-NATIVE-PREP — ERRATA 1

Dotyczy dokumentu `docs/brb/faza-6-s-5a-gpu-native-prep.md` z commitu `067908818b714d817710bec2e87e7e5887fd92ef`.

Dokument PREP pozostaje bez zmian, ponieważ inwentarz GPU-NATIVE-PREP (192 wpisy, `74a61356…`) zawiera jego skrót REPO. Poprawki zapisano w tym osobnym pliku. Etap: 6-S.5a-GPU-NATIVE-ADAPTER (raport `docs/brb/faza-6-s-5a-gpu-native-adapter.md`).

## E1. §9, punkt 3: licznik wolnych ramek PMM — błędne sformułowanie

**Było:** „`pmm_pobierz_wolne_ramki()` w punkcie musi być równe popcount bitmapy zarządzanej”.

**Powinno być:** `pmm_pobierz_wolne_ramki()` musi być równe `popcount(mapa_bitowa)`, czyli liczbie bitów „wolna” w bitmapie **alokacji**. Licznik nie odpowiada bitmapie dostępności (zarządzanej).

Uzasadnienie (`jadro/mm/pmm.cpp`, `pmm_pobierz_wolne_ramki`): funkcja zlicza bity `mapa_bitowa`. Implementacja polityki v1 porównywała z `popcount(mapa_bitowa)` (`AW.wolne_w_mapie(o['mapa'])`), więc była poprawna. Błędne było wyłącznie sformułowanie w dokumencie.

Semantyka (bez zmian względem FAIL-AUD-R):

| Wielkość | Definicja |
|---|---|
| bit `mapa_bitowa` = 1 | ramka wolna |
| bit `mapa_dostepnosci` = 1 | ramka zarządzana |
| zarządzane | `popcount(mapa_dostepnosci)` |
| wolne | `popcount(mapa_bitowa AND mapa_dostepnosci)` |
| zajęte | zarządzane − wolne |
| wymóg | wolne ⊆ zarządzane, czyli `popcount(mapa_bitowa) == popcount(mapa_bitowa AND mapa_dostepnosci)` |

Zero w bicie alokacji samo w sobie nie dowodzi własności ramki.

Polityka v2 (ADAPTER) wylicza te liczniki jawnie (`liczniki_pmm`) i odrzuca bit „wolna” poza ramkami zarządzanymi. Reguła akceptacji się nie zmienia: w zgodnych bitmapach `popcount(mapa_bitowa)` równa się liczbie wolnych ramek zarządzanych.

## E2. §11, `test_sukces`: syntetyczne dossier dawało AKCEPTACJA-NATYWNA

W PREP test pozytywny na syntetycznym dossier oczekiwał decyzji `AKCEPTACJA-NATYWNA`. Według dyrektywy ADAPTER jest to błąd rozdzielenia werdyktów (SYNTHETIC PASS IS NOT NATIVE PASS).

W polityce v2:
- predykat GPU na dossier syntetycznym daje `PREDYKAT-SPELNIONY` (kod 11);
- pełna integracja syntetyczna daje `AKCEPTACJA-TESTOWA` (kod 10);
- `AKCEPTACJA-NATYWNA` wymaga trybu natywnego, kontraktu ZATWIERDZONY i dowodów rzeczywistej procedury wykonania.

Test PREP dostosowano minimalnie i nadal liczy 40 testów.

## E3. §9: `vm_nieruchoma` i pola logiczne adaptera

W PREP §9 wymieniono `vm_nieruchoma` jako element kontekstu. W polityce v2 żadne pole logiczne adaptera nie jest dowodem. Stan zatrzymania polityka liczy z surowych odpowiedzi `query-status` (przed i po) oraz z dwóch niezależnych odczytów `info registers` w tej samej obserwacji.

## E4. §6: profil maszyny — „gdbstub”

Tożsamość PREP (`profil_maszyny.monitor`) wymienia „gdbstub (obserwacje w oknie audytu)”. Adapter ADAPTER, podobnie jak sesje V6, obserwuje wyłącznie przez QMP (`stop` / `cont` / `info registers` / `pmemsave`) i odrzuca `-s` / `-gdb` w walidacji polecenia. Dowody `query-pci`, `x-query-virtio` i `x-query-virtio-status` są obowiązkowe dla każdej obserwacji, a nie „informacyjne”.

Plik tożsamości PREP pozostaje bez zmian, ponieważ jego skrót jest zapisany w inwentarzu PREP. Kontrakt v2 zapisuje faktyczny profil (`profil_qemu`).
