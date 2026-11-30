# Propozycja 4C-S2 — zapisywalne aliasy nadzorcy ramek kodu użytkownika

Status: **PROPOSED** (propozycja). Nic z tego dokumentu nie jest zaimplementowane. Implementacja wymaga
osobnej, jawnej zgody właściciela projektu.

## 1. Obserwacja (Faza 4C-D)

Audytor tablic (`narzedzia/brb/audyt_tablic.py`) raportuje dla każdego żywego procesu Ring 3 ramki fizyczne,
które są **wykonywalne dla użytkownika** (strony `.text` obrazu BUR, U=1, NX=0, W=0) i jednocześnie
**zapisywalne przez jakiekolwiek VA** w tej samej przestrzeni. W 4C-D: 188 416 B (46 stron, Kalkulator)
do 385 024 B (94 strony, Diagnostyka systemu) na proces — dokładnie rozmiar `.text` danego obrazu.

Od 4C-D raport rozbija źródło aliasu według VA (wiersz `alias W kodu uzytkownika wg VA`). Wynik przebiegów
akceptacyjnych zebrano w `docs/brb/faza-4c-d-diagnostyka-jadra.md` (§ akceptacja natywna).

Sama strona użytkownika jest poprawnie W^X (W+X użytkownika = 0 B we wszystkich audytach). Problem dotyczy
wyłącznie **aliasu nadzorcy**: jądro (Ring 0) może przez HHDM (`0xFFFF8000_0000_0000 + PA`, RW+NX dla całej RAM)
oraz — dla ramek < 4 GiB — przez mapowanie tożsamościowe (RW+NX) zapisać bajty, które proces wykona.

## 2. Ocena ryzyka

- To nie jest ścieżka eskalacji z Ring 3: aliasy są U/S=0 (SMEP/SMAP=1), proces nie może ich użyć
  (potwierdzone bezpośrednim testem Ring 3, §4 dokumentu 4C-D: dostęp do HHDM kończy proces #PF 0x5/0x7).
- To jest **wzmocnienie obrony w głąb**: błąd zapisu w jądrze (np. przepełnienie z dowolnym PA, użycie po
  zwolnieniu ramki) może zmodyfikować kod innego procesu, w tym procesów uprzywilejowanych (Menedżer Okien,
  aplikacje z prawami systemowymi). Utwardzenie 4C-S usunęło taką ścieżkę dla kodu **jądra**; 4C-S2 zrobiłoby
  to samo dla kodu **użytkownika**.
- Loader potrzebuje zapisu do ramek kodu tylko w chwili ładowania (kopiowanie, relokacje BUR v2) i przy
  zwalnianiu (zerowanie przed zwrotem do PMM).

## 3. Warianty rozwiązania

| Wariant | Opis | Zalety | Wady / koszt |
|---|---|---|---|
| A. RO w HHDM po załadowaniu | po relokacjach loader zmienia wpisy HHDM (i tożsamości < 4 GiB) ramek `.text` na R+NX (podział 2 MiB → 4 KiB jak dla obrazu jądra w 4C-S); przy zwalnianiu przywraca RW przed zerowaniem | ten sam mechanizm co 4C-S (`flagi_hhdm_ramki`), górna połowa wspólna — jedna zmiana widoczna we wszystkich CR3 | tablice PT dla podzielonych 2 MiB (do ~94 stron/proces → 1 PT na 2 MiB), invlpg przy każdej zmianie, synchronizacja z rejestrem przestrzeni dla dolnej połowy (tożsamość) |
| B. Pula ramek kodu użytkownika | dedykowany zakres PA dla `.text` procesów, mapowany w HHDM jako R+NX na stałe; zapis tylko przez tymczasowe okno (jedna strona VA, RW+NX, mapowana/odmapowywana przy ładowaniu) | brak dzielenia HHDM w czasie pracy; prosta inwariancja audytowalna | stała rezerwacja PA (fragmentacja), limit liczby/rozmiaru procesów, zmiany w PMM |
| C. Okno zapisu przy ładowaniu + HHDM bez ramek procesów | ramki procesów w ogóle niemapowane w HHDM (tylko w CR3 procesu); loader zapisuje przez tymczasowe okno | najsilniejsza izolacja | wiele ścieżek jądra używa HHDM do ramek procesów (kopiowanie z/do użytkownika, SHM, zrzuty) — duży zakres zmian i ryzyko |

**Rekomendacja:** wariant A jako 4C-S2 (najmniejszy zakres, ponowne użycie zweryfikowanej polityki 4C-S),
z wariantem B rozważanym dopiero, gdy koszt podziału HHDM okaże się istotny.

## 4. Plan wariantu A (do zatwierdzenia)

1. `obraz_jadra.h`/`vmm.cpp`: funkcja `VmmZablokujAliasyRamki(pa)` / `VmmOdblokujAliasyRamki(pa)` — wpis HHDM
   (i tożsamości, gdy PA < 4 GiB) → R+NX / RW+NX, z invlpg; dla dolnej połowy przez `OpsVmm` (wszystkie CR3).
2. Loader (`jadro/fs/loader.cpp`): po relokacjach i weryfikacji sumy BUR v2, przed pierwszym uruchomieniem —
   zablokowanie każdej ramki `.text`; ścieżki błędu (rollback 1196 etapów) muszą odblokować przed zwolnieniem.
3. Zwalnianie przestrzeni (`zniszcz` w vmm.cpp): odblokowanie przed zerowaniem i `ZwolnijRamke`.
4. `zastosuj_polityke_mapowania`: odmowa ponownego mapowania RW aliasu ramki oznaczonej jako kod użytkownika.
5. Audytor: wymaganie `alias kodu uzytkownika = 0 B` w każdym żywym CR3 (dziś raport informacyjny).

**Testy wymagane przed akceptacją:** host — rollback loadera z zablokowanymi ramkami (ASan), mutanty
(pominięte odblokowanie, pominięty invlpg, blokada tylko HHDM bez tożsamości); natywnie — macierz 4C-D,
cykl życia 20× (bilans ramek), sondy jądra: zapis przez HHDM do ramki `.text` procesu → #PF 0x3.

## 5. Poza zakresem

KASLR, higher-half, zmiany formatu BUR, SMP (shootdown TLB między CPU — przy SMP wariant A wymaga IPI),
odzyskiwanie zasobów rozruchu.
