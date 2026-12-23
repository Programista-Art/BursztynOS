# Faza 4C-S2 — fizyczne W^X ramek kodu aplikacji (aliasy nadzorcy)

Status: **PASS** w zademonstrowanym zakresie (szczegóły i ograniczenia: § 14–16). Nie jest to system gotowy do produkcji.

## Punkty kontrolne

| # | Etap | Status |
|---|---|---|
| 1 | Bramka miejsca, stan wyjściowy, analiza ścieżek pamięci wykonywalnej | ZAKOŃCZONY |
| 2 | Moduł `ramki_kodu.h`, PMM (alokacja z zakresu, strażnik zwalniania), VMM (polityka, Ops, niszczenie, API), loader v1/v2 | ZAKOŃCZONY (kompilacja bez nowych ostrzeżeń) |
| 3 | Test hosta `test-4cs2-ramki-kodu-host` (360 PASS), test audytora na atrapie QMP (12 PASS), regresja `test-dzwieku-repair` | ZAKOŃCZONY |
| 4 | Audytor globalny (`audytuj_globalnie`), runner `--audyt-globalny`, sondy natywne `BURSZTYN_TEST_4CS2`, zestaw mutantów `4cs2` | ZAKOŃCZONY (kod) |
| 5 | Jądro-kandydat `.brb-build/4c-s2/jadro-v1` (okrojone `75668e08…`), rozruch próbny BRB pc 2G | ZAKOŃCZONY |
| 6 | Jądro diagnostyczne, sondy natywne, kontrole audytu, stres cyklu życia (3 przebiegi, 1. nieważny — harness) | ZAKOŃCZONY |
| 7 | Macierz akceptacji UEFI/BIOS, entropia | ZAKOŃCZONY |
| 8 | Regresje hosta (24 cele), mutanty 4C-S2 i 4C-S, test stosu (przerwane zamknięciem sesji — wznowione) | ZAKOŃCZONY |

## 1. Stan wyjściowy i bramka miejsca

- Commit bazowy: `5f89cfc` (Faza 4C-D), drzewo robocze czyste na starcie; gałąź `feature/bootloader`.
- Jądro poprzedniego kandydata 4C-D (`.brb-build/4c-d/jadro-v2/`): ELF 14523912 B
  `25134453ff409c701ac1c611ec23ea02c0fdf4579a054f21f3ec4d4b488d4cae`, okrojone 9367184 B
  `e237399a4346041a111014328dc4fcbd8f4734418dbe6d1b811acc1a7ea11bd4`.
- BRB (zaakceptowany, bez zmian): 137728 B, `11c626b0c879b407b72467715c97ff3464422e2a3f0ab8874ed9b98bcb3358c6`.
- `docs/brb/brb.zip` — celowo usunięty przez właściciela, nie odtwarzany.
- Wolne miejsce na starcie: 298 MB (i-węzły: 72% wolnych). Próg bezpieczeństwa przyjęty w tej fazie: 150 MB —
  poniżej niego operacje budowania/testów byłyby zgłoszone jako BLOCKED. Szczytowe zapotrzebowanie oszacowane na
  ok. 100–150 MB (jądro-kandydat ELF+okrojone 23 MB, jedno jądro diagnostyczne ~9 MB okrojone, nowe ISO fixture
  GRUB ~33 MB, logi/zrzuty NVS QEMU ~6 MB na przebieg). Woluminy testowe budowane twardymi dowiązaniami.

## 2. Audyt ścieżek pamięci wykonywalnej użytkownika (stan przed zmianami)

| Ścieżka | Plik | Wnioski |
|---|---|---|
| BUR v1: kod | `jadro/fs/loader.cpp` `mapuj_segment_z_pliku` | ramka `ZaalokujRamke`, wypełnienie przez HHDM, mapowanie U+X; segment bez `FLAGA_ZAPIS` = wykonywalny |
| BUR v2: tekst | `mapuj_segment_v2` (flags bez NX) | jw.; relokacje wyłącznie w segmencie danych (tekst nie jest modyfikowany po skopiowaniu) |
| BUR v2: rodata/dane/strażnik stosu | `mapuj_segment_v2` (`VMM_FLAGA_NX`) | zawsze NX — nie dotyczy |
| stos/sterta/SHM procesu | `mapuj_stos_uzytkownika`, BWS sterta (`syscalls.cpp`), `VmmMapujStroneWspoldzielona` | zawsze NX — nie dotyczy |
| zmiana uprawnień stron użytkownika | brak API (mprotect nie istnieje) | brak ścieżki |
| przestrzeń procesu | `sklonuj_hierarchie` | dolna połowa (w tym tożsamość < 4 GiB) kopiowana głęboko do KAŻDEGO klonu; górna (HHDM) współdzielona |
| zakończenie procesu | `ZniszczPrzestrzenAdresowaProcesu` → `zniszcz_hierarchie_procesu` | ramki liści U zwracane do PMM; PMM zeruje ramkę przez HHDM |
| błędy ładowania | `posprzataj_przestrzen_po_bledzie` | niszczenie całej przestrzeni; ramka niezmapowana zwalniana bezpośrednio |
| kopiowanie do użytkownika | `bws_vmm_sprawdz_zakres_uzytkownika(…, zapis=true)` | wymaga W w PTE użytkownika — jądro nie pisze na żądanie procesu do jego `.text` |
| mapowania dynamiczne jądra | `mapuj_strone_wewnetrznie` (każde `ZmapujStrone*`, sterowniki MMIO VA==PA, okna) | centralna polityka 4C-S; brak kontroli ramek kodu użytkownika |
| bezpośrednie zapisy PTE | `rozbij_strone_1g/2m`, budowa HHDM/tożsamości (tylko inicjalizacja), `OpsVmm::ustaw_lisc_surowy` (wycofanie), diagnostyka | rozbicia zachowują uprawnienia; liści 2 MiB po inicjalizacji nikt nie tworzy |

**Aliasy zapisywalne ramek kodu użytkownika (przed 4C-S2):** HHDM RW+NX (współdzielony, jeden wpis), tożsamość
< 4 GiB RW+NX (osobna kopia w bazie i w KAŻDYM klonie) — oba pozostawały po nadaniu U+X przez cały czas życia
procesu (4C-D: 188–385 KiB na proces). Aliasy wymagane przy inicjalizacji: wyłącznie alias nadzorcy używany przez
loader do kopiowania (HHDM). Aliasy w innych procesach: przez głęboko skopiowaną tożsamość. Brak współdzielenia
ramek kodu między procesami w obecnym loaderze (każdy proces ma własne ramki).

**DMA:** ochrona dotyczy WYŁĄCZNIE translacji CPU. Urządzenia z DMA (VirtIO, AHCI, e1000, xHCI, HDA) adresują PA
bez IOMMU — ramka kodu może zostać nadpisana przez urządzenie zaprogramowane błędnym adresem. 4C-S2 nie zapewnia
izolacji DMA (IOMMU poza zakresem).

## 3. Cykl życia ramki kodu (zaakceptowany model)

```
ZWYKLA ──(VmmZaalokujRamkeKodu: strefa kodu)──▶ INICJALIZACJA ──(VmmZapieczetujRamkeKodu)──▶ PIECZETOWANIE
   ▲                                              │  (porzucenie: VmmZwolnijRamkeKodu)            │ sukces          │ porażka
   │◀─────────────────────────────────────────────┘                                              ▼                 ▼
   │                                                                                     ZAPIECZETOWANA      INICJALIZACJA
   │                                                 (U+X: odwołania += 1; niszczenie przestrzeni: −= 1)
   │◀──(odwołania = 0: ODPIECZETOWYWANIE → aliasy RW+NX → ZWYKLA)── ZAPIECZETOWANA
   │                                                    (niespójność) ─▶ KWARANTANNA (nigdy do PMM)
   └──▶ PMM (ZwolnijRamke: strażnik odrzuca każdy stan ≠ ZWYKLA)
```

Odwzorowanie stanów koncepcyjnych z polecenia: „zwykła ramka danych” = ZWYKLA; „inicjalizacja obrazu” =
INICJALIZACJA; „pieczętowanie w toku” = PIECZETOWANIE; „zapieczętowana” = ZAPIECZETOWANA; „usuwanie mapowań
wykonywalnych” = zmniejszanie licznika odwołań przy niszczeniu przestrzeni; „ramka odzyskiwalna bez X” =
ODPIECZETOWYWANIE → ZWYKLA; „zwrócona” = wolna w PMM (bajt metadanych = 0).

**Niezmienniki (egzekwowane w kodzie):**
1. INICJALIZACJA: jedyne aliasy to aliasy nadzorcy RW+NX (HHDM, tożsamość); polityka odrzuca każde nowe mapowanie.
2. U+X tylko dla ZAPIECZETOWANA — `mapowanie_dozwolone` w `mapuj_strone_wewnetrznie` (każda przestrzeń, każdy
   wywołujący, w tym `VmmMapujNowaStroneWPrzestrzeniProcesu` i `VmmMapujStroneBurV2WPrzestrzeni`).
3. Ramka ≠ ZWYKLA nie dostaje żadnego innego mapowania (okno tymczasowe, mapowanie nadzorcy RO, alias RW
   użytkownika, mapowanie użytkownika bez X); istniejącego mapowania użytkownika ramki kodu nie wolno nadpisać.
4. Odpieczętowanie (W=1 aliasom) tylko przy liczniku odwołań = 0.
5. PMM odrzuca zwrot ramki w stanie ≠ ZWYKLA (strażnik przed zerowaniem przez HHDM).
6. Ponowne użycie: odpieczętowanie zeruje cały bajt (stan + licznik); alokator strefy wymaga bajtu = 0, w
   przeciwnym razie ramka jest zatrzymywana (wykrycie nieaktualnych metadanych).

## 4. Metadane własności i uprawnień

- `RamkiKodu::Metadane` (jadro/mm/ramki_kodu.h), statycznie w `.bss` jądra: 64 regiony × 512 B (bajt na ramkę:
  stan 3 bity + licznik odwołań 5 bitów, maks. 31) + indeks regionów 2048 B + PA regionów 512 B ≈ 35,4 KiB
  (symbol `g_ramki_kodu` 0x8A48 B). Nie skaluje się z RAM: metadane istnieją wyłącznie dla ramek strefy kodu.
- Brak liczników generacji: każda ramka wraca do PMM wyłącznie przez stan ZWYKLA z bajtem 0, a licznik odwołań
  jest zmieniany tylko przez mapowanie U+X (+1) i niszczenie przestrzeni (−1) pod `BlokadaVMM`; nadpisanie
  istniejącego mapowania ramki kodu jest zabronione — liczba liści U+X ramki jest więc zawsze równa licznikowi.
- Strefa kodu: maks. 64 regiony 2 MiB (128 MiB adresów PA). Alokacja najpierw z aktywnych regionów
  (`ZaalokujRamkeWZakresie`), potem dowolna ramka PMM i aktywacja jej regionu. Wyczerpanie = odmowa uruchomienia
  (fail-closed, log `[RAMKI-KODU] aktywacja regionu odrzucona`).

## 5. Integracja z loaderem BUR

Dla każdej strony kodu (v1: segment bez `FLAGA_ZAPIS`; v2: segment bez `VMM_FLAGA_NX`):
`VmmZaalokujRamkeKodu` → zerowanie i kopia przez alias HHDM (RW+NX) → `VmmZapieczetujRamkeKodu` →
`VmmMapujNowaStroneWPrzestrzeniProcesu` / `VmmMapujStroneBurV2WPrzestrzeni` (U+X). Proces staje się GOTOWY dopiero po
zmapowaniu całego obrazu i stosu (bez zmian). Ścieżki błędów: `VmmZwolnijRamkeKodu` (odmawia ramce z aktywnym
mapowaniem; ta jest zwalniana przy niszczeniu przestrzeni). Dodatkowo naprawiona ścieżka błędu kopiowania argumentu
startowego po zmapowaniu obrazu (wcześniej `return false` bez sprzątania przestrzeni). Format BUR, walidacja
nagłówka, relokacje, ASLR, kanarek, punkt wejścia i PZB — bez zmian.

## 6. Ochrona aliasów HHDM i tożsamości

Transakcja `pieczetuj` (pod `BlokadaVMM`): stan PIECZETOWANIE (od tej chwili polityka odrzuca każde nowe mapowanie
ramki) → W=0 w liściu HHDM (wspólny dla wszystkich CR3) → W=0 w liściu tożsamości VA==PA w bazie i w każdym
zarejestrowanym klonie (tylko alias nadzorcy tej ramki; strona użytkownika albo okno obrazu pod tym VA nie są
dotykane) → invlpg obu VA → niezależna weryfikacja ponownym spacerem → ZAPIECZETOWANA. Porażka: W=1 wszystkim aliasom
(alias RAM PMM jest bazowo RW+NX), invlpg, INICJALIZACJA. Nowe klony kopiują tablice bazy (już R+NX). Aliasy
tymczasowe/dynamiczne: odrzucane przez politykę (niezmiennik 3). HHDM i tożsamość jako mechanizmy pozostają
(sterowniki MMIO VA==PA, ACPI, PamiecFizycznaDoOdczytu).

## 7. Rozbijanie dużych stron

HHDM i tożsamość < 4 GiB używają liści 2 MiB (poza regionami obrazu jądra i brzegami RAM). Aktywacja regionu
strefy rozbija liść 2 MiB na tablicę 512 liści 4 KiB przez istniejące `rozbij_strone_2m` — logika wypełnienia
wydzielona do `VmmZakres::wypelnij_pt_z_liscia_2m` (test hosta): ta sama translacja, P/W/U/PWT/PCD/A/D/G/NX, PAT
2 MiB (bit 12) → PAT 4 KiB (bit 7). Tablica jest kompletna, zanim wpis PD zostanie na nią przełączony; rozbicie nie
zmienia uprawnień (zmiana uprawnień następuje dopiero w transakcji pieczętowania, osobno). Porażka alokacji w
połowie aktywacji jest neutralna (region niezarejestrowany, rozbite tablice mają identyczne uprawnienia). Brak
scalania z powrotem. Koszt: ≤ 64 PT HHDM (współdzielone) + ≤ 64 PT tożsamości w bazie + ≤ 64 PT w każdym klonie
(kopie tablic bazy) — górne ograniczenie 256 KiB na przestrzeń; faktyczne wartości w § pomiarów.

## 8. TLB i synchronizacja

- Intel SDM tom 3A §4.10.4 (INVLPG unieważnia wpisy TLB i pamięci struktur stronicowania dla strony zawierającej
  adres, niezależnie od rozmiaru strony; MOV CR3 przy CR4.PCIDE=0 unieważnia wszystkie wpisy nieglobalne), AMD APM
  t. 2 §5.5. Jądro wymusza CR4.PCIDE=0 (`stan_wejscia64.h` odrzuca PCIDE=1); liście HHDM i tożsamości nie mają bitu
  G. Zatem: invlpg w aktywnej przestrzeni + przeładowanie CR3 przy przełączeniu kontekstu wystarcza na jednym CPU.
- Przestrzenie nieaktywne: wpisy zmienione bez invlpg, ale TLB tych przestrzeni jest czyszczony przy MOV CR3.
  Niszczona przestrzeń jest wyrejestrowana i nieaktywna (`ZniszczPrzestrzenAdresowaProcesu` odmawia aktywnego CR3).
- Ponowne użycie ramki/CR3: odpieczętowanie unieważnia oba VA; ramka korzenia CR3 użyta ponownie dostaje świeży
  klon bazy (stan R+NX aliasów zapieczętowanych ramek).
- Granica synchronizacji: każda zmiana stanu i każde mapowanie pod `BlokadaVMM` (spinlock + IRQ wyłączone) —
  przerwanie/planista nie może utworzyć konfliktującego mapowania w trakcie transakcji. Strażnik PMM czyta bajt
  stanu bez blokady VMM (kolejność blokad VMM → PMM; brak zakleszczenia).
- SMP: wymagałoby IPI i zdalnego unieważnienia TLB (shootdown) dla HHDM i każdej przestrzeni aktywnej na innym
  CPU przed uznaniem pieczętowania za zakończone. Poza zakresem; warunek wstępny przed włączeniem SMP.
- PCIDE natywnie: NIE URUCHOMIONO (jądro go nie włącza).

## 9. Natywne testy egzekwowania (jądro diagnostyczne, q35 1 GiB, BRB `11c626b0`, S3, `-cpu max` + virtio-rng)

Jądro diagnostyczne: `BURSZTYN_TEST_WX=1 BURSZTYN_TEST_4CS2=1 BURSZTYN_TEST_RING3_SONDY=1` (+ izolowany blob sond Ring 3),
WYŁĄCZNIE w `.brb-build/4c-s2/diag/`. Jądro produkcyjne nie zawiera żadnego z tych łańcuchów (sprawdzone `strings`).

**Przebieg 1 (`4cs2-diag`)** — sondy N0–N12: **30 OK / 0 błędów**; kontrole negatywne audytu globalnego (§10) zgodne.
Stres w tym przebiegu był **NIEWAŻNY (błąd harnessu)**: znacznik „Pulpit gotowy” jest wypisywany w syscallu Menedżera
Okien (Ring 0, bez wywłaszczania), więc pętla oczekiwania testu blokowała planistę — procesy po żądaniu zakończenia
nie mogły zostać sprzątnięte (brak przełączeń kontekstu), a po wyczerpaniu slotów odczyt plików zwracał 0 B
(`BUR FAIL file=0`). Nie jest to błąd mechanizmu 4C-S2 (liczniki: kwarantanna 0, porażki pieczętowania 0). Poprawka
harnessu: stres wykonywany w pętli PID 0 (bezczynny PID 0 jest wywłaszczany). Sondy Ring 3 w tym przebiegu nie
uruchomiły się (te same wyczerpane sloty) — powtórzone w przebiegu 2.

**Przebieg 2 (`4cs2-diag2`) i końcowy przebieg 3 (`4cs2-diag3`, źródła zamrożone, jądro diag `0186b6c6…`)** —
wyniki identyczne; poniżej przebieg 3:

| Sonda | Oczekiwane | Wynik |
|---|---|---|
| N1 U+X zwykłej ramki; pieczętowanie ramki spoza INICJALIZACJA | odmowa | OK |
| N2 ramka strefy w INICJALIZACJA; zapis przez HHDM; wykonanie przez HHDM i tożsamość | zapis OK; #PF 0x11 | OK |
| N3 U+X przed pieczętowaniem | odmowa | OK |
| N4 pieczętowanie; ponowne pieczętowanie; liść HHDM | ZAPIECZETOWANA; odmowa; R+NX | OK |
| N5 zapis nadzorcy przez HHDM ramki zapieczętowanej | #PF 0x3, CR2 = HHDM+PA | OK |
| N6 zapis nadzorcy przez tożsamość | #PF 0x3, CR2 = PA | OK |
| N7 okno tymczasowe RW i RO; mapowanie użytkownika RW i RO-NX | odmowa, brak liścia | OK |
| N8 U+X po pieczętowaniu | sukces, odwołania = 1 | OK |
| N9 przywrócenie zapisu przy aktywnym mapowaniu; `ZwolnijRamke` zapieczętowanej | odmowa; PMM odmawia, ramka nadal chroniona (#PF 0x3) | OK |
| N10 współdzielenie: U+X w drugiej przestrzeni | odwołania = 2 | OK |
| N11 po przełączeniu CR3 na drugą przestrzeń: zapis przez HHDM i tożsamość; zniszczenie jej | #PF 0x3; odwołania = 1, nadal chroniona | OK |
| N12 zniszczenie ostatniej przestrzeni; ponowne przydzielenie tej samej ramki; zapis HHDM/tożsamość; wykonanie | ZWYKLA, HHDM RW+NX; zapis OK; #PF 0x11 | OK |

Razem **30 OK / 0 błędów** (statystyki strefy w logu: porażki pieczętowania 0, kwarantanna 0, odmowy mapowań 6 =
odmowy oczekiwane w sondach, odmowy PMM 1 = sonda N9).

**Sondy Ring 3 (PZB_UZYTKOWNIK, izolowany obraz testowy BUR v2):** kontrola (wykonanie zapieczętowanego kodu, dostęp
do własnych danych) OK; odczyt `.text` jądra `err=0x5`; zapis `.data` jądra `0x7`; wykonanie `.text` jądra `0x15`;
odczyt/zapis HHDM `0x5`/`0x7`; zapis `.rodata` jądra `0x7`; odczyt sterty jądra `0x5`; **zapis do WŁASNEJ
zapieczętowanej strony kodu `0x7` (CR2 = cel)** — każdy proces zakończony, system działa dalej.

**Stres cyklu życia (pętla PID 0, 20 cykli × Kalkulator + Notatnik + Kalendarz żywe jednocześnie, wymuszone
zakończenie BWS 97):** wszystkie 60 uruchomień udane. Od cyklu 2: wolne ramki PMM stałe 203866, zapieczętowane 94
(= Menedżer Okien), regiony strefy 5, żywe tablice stron stałe (przydzielone − zwolnione = 310), kwarantanna 0. Cykl 1
przekroczył 15-sekundowy limit oczekiwania harnessu na zniszczenie (pierwsze uruchomienia, TCG); zasoby zostały
odzyskane przed cyklem 2 (przebieg 2: limit nieprzekroczony w żadnym cyklu, wolne ramki 203865 stałe od cyklu 1).
Zakończenia z powodu błędu aplikacji: 8 sond Ring 3 (#PF) — ramki kodu odpieczętowane (licznik zapieczętowanych
wraca do 94).

## 10. Audyt fizycznych aliasów (niezależny, globalny przez wszystkie CR3)

Kontrole negatywne natywne (ramka ofiarna U+X w przestrzeni ofiarnej, synchronizacja NMI — dokładne kamienie):

| Etap | Oczekiwane | Wynik globalny |
|---|---|---|
| A1 stan czysty | 0 B | 0 B |
| A2 W=1 w liściu HHDM | 4096 B, rodzaj HHDM | 4096 B, 1 ramka, HHDM (12288 B = ten sam alias widziany przez 3 CR3) |
| A3 W=1 w liściu tożsamości tylko w bazie | 4096 B wyłącznie globalnie | 4096 B, „między przestrzeniami” 4096 B, tożsamość |
| A4 wycofanie | 0 B | 0 B |

Kontrole na atrapie QMP (testy/test_audyt_tablic_4cs2.py, 12 PASS): HHDM, tożsamość w innej przestrzeni (audyt
per-CR3 0 B, globalny 4096 B), iloczyn W przez poziomy (PDE W=0 → 0 B), alias danych RO jądra, alias tekstu jądra,
W+X nadzorcy, zapisywalny alias użytkownika w drugim procesie.

**Pomiar przed / po (zapisywalne aliasy ramek kodu użytkownika):**

| | Faza 4C-D (przed) | Faza 4C-S2 (po) |
|---|---|---|
| per proces (audyt per-CR3) | 188 416 – 385 024 B (HHDM + tożsamość) | 0 B we wszystkich audytowanych CR3 |
| globalnie (wszystkie żywe CR3) | nie mierzono | 0 B (pulpit: 5 przestrzeni, 1 142 784 B kodu U+X; stres: do 5 przestrzeni) |

## 11. Natywna akceptacja (jądro-kandydat `75668e08…`, BRB `11c626b0`, S3, jeden QEMU naraz)

Skrypt `.brb-build/4c-s2/akceptacja.sh`, wyniki `.brb-build/4c-s2/akceptacja/wyniki.txt`. W każdej konfiguracji:
audyty przejścia BRB, po VMM, po planiście, na pulpicie (per-CR3 dla 8 próbek i do 8 żywych procesów) oraz audyt
globalny; akcje: menu Start, Kalkulator, Notatnik (klawiatura: „bursztyn”), zrzuty ekranu.

| Konfiguracja | CPU / entropia | Wynik | W+X nadz./użytk. | alias kodu jądra / użytk. / RO (globalnie) | NVS |
|---|---|---|---|---|---|
| BRB UEFI pc 2G, virtio-vga, produkcja (tapety) | `-cpu max` + virtio-rng | PASS, kamienie PASS | 0 / 0 | 0 / 0 / 0 (5 CR3) | 0 zmienionych B (5 zakresów × 3 etapy) |
| BRB UEFI q35 1G, virtio-vga, produkcja | jw. | PASS, kamienie PASS | 0 / 0 | 0 / 0 / 0 (5 CR3) | 0 zmienionych B |
| BRB UEFI q35 1G, std Bochs VGA | jw. | PASS, kamienie PASS (`bochs-runtime`) | 0 / 0 | 0 / 0 / 0 (5 CR3) | 0 zmienionych B |
| BRB profil minimalny (jawnie wybrany), q35 1G | jw. | PASS pulpitu i aplikacji; kamienie FAIL wyłącznie „moduł zwolniony do PMM” (profil bez modułu — oczekiwane, jak 4C-D) | 0 / 0 | 0 / 0 / 0 | — |
| BRB produkcyjny bez `tapety.pak` | jw. | odmowa BRB-E804/E617 (zgodnie z projektem, jak 4C-D) | — | — | — |
| GRUB BIOS (fixture tylko do odczytu), std VGA 1920×1080 | jw. | PASS | 0 / 0 | 0 / 0 / 0 (5 CR3) | — |
| GRUB BIOS, virtio-vga | jw. | PASS | 0 / 0 | 0 / 0 / 0 (5 CR3) | — |

WP, NXE, SMEP, SMAP = 1 we wszystkich audytach; HHDM nad obrazem jądra: R- 1 777 664 B, W- 11 419 648 B (bez zmian
względem 4C-S/4C-D). Aplikacje we wszystkich ważnych konfiguracjach: pulpit, Start, Kalkulator, Notatnik z tekstem.
Fixture BIOS: `.brb-build/4c-s2/fixture-bios/fixture-grub.iso` 32 804 864 B
`5555c125325474c32217521c3e8447e95cf31a12a63eb1da6b5fd160cc3a6161` (jądro jako twarde dowiązanie kandydata).

## 12. Entropia (weryfikacja, bez zmian w podsystemie)

`.brb-build/4c-s2/entropia.txt` (q35 1G, profil „goly” + jawne urządzenia, jądro-kandydat):

| # | Konfiguracja | Wynik |
|---|---|---|
| 1 | `qemu64` (bez RDRAND), bez virtio-rng | kontrolowana odmowa: `KERNEL-PANIC Brak bezpiecznego zrodla entropii (RDRAND albo VirtIO-RNG). Aplikacje BUR v2 wymagaja losowego ukladu ASLR - start zatrzymany (fail-closed).` |
| 2 | `qemu64`, + `virtio-rng-pci` (rng-builtin) | PASS (pulpit), sterownik RNG: inicjalizacja + test poprawności |
| 3 | `-cpu max` (RDRAND), bez virtio-rng, std VGA | PASS (pulpit) |

Wszystkie przebiegi akceptacji: `-cpu max` + `rng-builtin` + `virtio-rng-pci,disable-legacy=on`. Porażka
generowania entropii przy ładowaniu: test hosta loadera (`secure_entropy=false` → odmowa uruchomienia BUR v2).
Wynik nie oznacza zgodności z każdym CPU: wymagane jest RDRAND albo urządzenie VirtIO-RNG.

## 13. Narzut pamięci i wydajność

- `.bss`: +0x8A48 B metadanych (`__kernel_end` 0xD8A000 → 0xD96000, limit 0xE00000, zapas 424 KiB).
- Tablice stron (pc 2G, ten sam scenariusz co 4C-D): po 4 żywych procesach wolne ramki PMM 462 183 vs 462 231 w 4C-D
  = **48 ramek (192 KiB)** łącznie (rozbicia HHDM/tożsamości 5 regionów w bazie, kopie w klonach, `.bss`).
- Licznik żywych tablic stron (nowy, osobno od ramek aplikacji): pulpit pc 2G 680 ramek; stres: stały po
  rozgrzaniu — brak trwałego wzrostu tablic przy powtarzanym ładowaniu (5 regionów po 60 uruchomieniach).
- Wydajność: pieczętowanie = 2 + N_przestrzeni wpisów i 2 invlpg na stronę kodu; pomiar czasu ładowania
  NIE URUCHOMIONO jako osobny benchmark (różnice w TCG poniżej szumu w obserwowanych przebiegach) — CZĘŚCIOWO.

## 14. Testy hosta i regresje

Źródła zamrożone (`.brb-build/4c-s2/zamrozenie-1.txt`); po zamrożeniu zmieniono wyłącznie `narzedzia/brb/mutanty_4b.py`
(kopiowanie nagłówków z korzenia repozytorium do katalogu mutanta + kontrola L0) i ten dokument.

- `test-4cs2-ramki-kodu-host` (ASan, UBSan, `-Werror -Wshadow`): **360 PASS / 0 FAIL** — wszystkie poprawne przejścia,
  odrzucenie niedozwolonych, inicjalizacja zapisywalna bez X, pieczętowanie, odrzucenie aliasów HHDM / tożsamości /
  tymczasowych / użytkownika RW, konflikty między procesami, współdzielenie i licznik odwołań (z przepełnieniem),
  przedwczesne X, przedwczesne przywrócenie zapisu, rozbicie 2 MiB (PAT, NX, A/D, G, translacja), porażki alokacji
  (neutralność rozbić), wycofanie transakcji (liść 2 MiB, brak HHDM), kwarantanna, porażka ładowania / anulowanie
  procesu z ramkami w różnych stanach, nieaktualne metadane, podwójne zwolnienie, 1000 cykli ponownego użycia,
  argumenty graniczne i przepełnienia, wyczerpanie metadanych (64 regiony), model TLB z kontrolą czułości, polityka
  W^X jądra 4C-S bez zmian.
- `testy/test_audyt_tablic_4cs2.py`: 12 PASS (kontrole negatywne audytora na atrapie QMP).
- `test-dzwieku-repair` (prawdziwy `loader.cpp`, atrapa strefy kodu decydująca produkcyjną `RamkiKodu::mapowanie_dozwolone`,
  model strażnika PMM): PASS dla BUR v1 (legacy fixture) i BUR v2; U+X zwykłej ramki i ramki w INICJALIZACJA odrzucone.
- Regresje (`.brb-build/4c-s2/regresje/podsumowanie.txt`), wszystkie kod 0: test-4cs2-ramki-kodu-host, test-4cs-wx-host,
  test-brb-host, test-brb-r2, test-brb-4b, test-r1a-pamiec-host, test-r1b-wejscie-host, test-brb-jadro (+ na
  kandydacie), test-bur-loader, test-bur-v2-aslr-host, test-punkt-zwrotu-syscalla-host, test-vmm-synchronizacja-host,
  test-vmm-zakres-host, test-zakonczenie-procesu-host, test-stos-jadra, test-psf-przenoszenie-host, test-dzwieku-repair,
  test-telemetria-urzadzen-host, test-zasobnik-host, test-bsf-host, test-bsf-resources-host, test-shell-host,
  test-virtio-pci.
- Stos: `test-stos-jadra` PASS; limit 6144 B bez zmian; największa ramka nadal 5536 B; nowe funkcje 4C-S2 ≤ 480 B
  (`UtworzPrzestrzenAdresowaProcesu`), `ZniszczPrzestrzenAdresowaProcesu` 368 B, API ramek kodu 128–144 B; kontrola
  negatywna analizatora PASS.

## 15. Mutanty

Runner `narzedzia/brb/mutanty_4b.py` (kopia w katalogu tymczasowym, grupy procesów, limit 600 s; kompilacja,
infrastruktura i timeout NIE są wykryciem; SHA jądra i źródeł porównywane przed/po — niezmienione).

Zestaw `4cs2` (`.brb-build/4c-s2/regresje/mutanty-4cs2.txt`, `mutanty-4cs2-loader.txt`):

| Mutant | Klasa |
|---|---|
| kontrola | PRZEZYL (wymagane) |
| K1 brak ochrony HHDM | WYKRYTY_ASERCJA |
| K2 brak ochrony tożsamości | WYKRYTY_ASERCJA |
| K3 brak ochrony mapowań dynamicznych | WYKRYTY_ASERCJA |
| K4 wczesna publikacja X (polityka) | WYKRYTY_ASERCJA |
| K5 wczesne przywrócenie zapisu | WYKRYTY_ASERCJA |
| K6 brak unieważnienia TLB | WYKRYTY_ASERCJA |
| K7 złe liczenie odwołań współdzielonych | WYKRYTY_ASERCJA |
| K8 sprzątanie bez przywrócenia tożsamości | WYKRYTY_ASERCJA |
| K9 nieaktualny stan po ponownym użyciu | WYKRYTY_ASERCJA |
| K10 niepełne wycofanie | WYKRYTY_ASERCJA |
| K11 rozbicie bez PAT | WYKRYTY_ASERCJA |
| K12 rozbicie bez NX | WYKRYTY_ASERCJA |
| K13 aktywacja bez rozbicia tożsamości | WYKRYTY_SANITIZER (wykrycie, ale nie asercja semantyczna) |
| K14 bez weryfikacji ponownym spacerem | PRZEZYL — **równoważny** (weryfikacja to obrona w głąb; przy poprawnej modyfikacji nie zmienia wyniku) |
| K15 pieczęć/odpieczętowanie dotyka liścia U pod VA==PA | PRZEZYL — **równoważny przy niezmiennikach**: liść użytkownika mapujący tę ramkę jest albo mapowaniem U+X bez W (zmiana W bez skutku), albo zakazanym mapowaniem W (niedopuszczanym przez politykę); odpieczętowanie zachodzi tylko przy liczniku 0, gdy liść U tej ramki nie istnieje |
| L0 kontrola loadera | PRZEZYL (wymagane) |
| L1 loader: mapowanie przed pieczęcią (v2) | WYKRYTY_ASERCJA (ładowanie odrzucone) |
| L2 loader: kod ze zwykłej ramki | WYKRYTY_ASERCJA |
| L3 loader: błąd zwalnia ramkę kodu do PMM | WYKRYTY_ASERCJA (model strażnika PMM) |
| L4 loader v1 bez pieczęci | WYKRYTY_ASERCJA |

Pierwszy przebieg L1–L4 zakończył się klasą KOMPILACJA (brak `entropia.h`, `uklad_procesu.h` z korzenia w kopii
mutanta) — nie liczony; po poprawce runnera powtórzony z kontrolą L0.

Zestaw `4cs` (polityka W^X jądra): kontrola PRZEZYL, S1–S12 WYKRYTY_ASERCJA (12/12).

**Pokrycie tylko natywne (bez mutanta hosta):** wywołanie polityki w `mapuj_strone_wewnetrznie`, ścieżka niszczenia
`zniszcz_hierarchie_procesu`/`zwolnij_odwolanie_kodu` oraz strażnik PMM — sondy N7, N9, N11, N12 i stres cyklu życia.

## 16. Ograniczenia i pozostałe blokery produkcyjne

- DMA: brak izolacji (IOMMU poza zakresem) — urządzenie może nadpisać ramkę kodu.
- Okres rozruchowy (BRB/MB2 → VMM) nie jest objęty W^X ramek kodu użytkownika (brak procesów; tablice przejścia BRB
  audytowane osobno). Nie deklaruje się W^X przez cały czas życia systemu dla permisywnego interwału bootstrap.
- SMP: wymaga zdalnego unieważniania TLB przed uznaniem pieczętowania; PCIDE natywnie NIE URUCHOMIONO (wyłączone).
- BUR v1 natywnie: NIE URUCHOMIONO (obraz zawiera wyłącznie aplikacje BUR v2) — ścieżka v1 pokryta testem hosta
  prawdziwego loadera i mutantem L4.
- Strefa kodu ograniczona do 64 regionów 2 MiB; wyczerpanie = odmowa uruchomienia (nie zaobserwowano: maks. 6
  regionów). Brak scalania rozbitych stron (świadomie).
- `KWARANTANNA` nie była obserwowana; ramki w niej są trwale utracone (brak ścieżki odzysku).
- Wydajność ładowania: tylko obserwacja w TCG (CZĘŚCIOWO).
- Nie zmieniono: formatu BUR, RING3BASE, ABI, BRB, GRUB, instalatora, obrazów ISO/dysków produkcyjnych, entropii.

## 17. Artefakty

| Artefakt | Rozmiar | SHA-256 |
|---|---|---|
| jądro-kandydat okrojone `.brb-build/4c-s2/jadro-v1/system_operacyjny.stripped` | 9 379 472 | `75668e080b40f4a435529800273ad4aeeb4a2548f60ef552c792a5f06681afb9` |
| jądro-kandydat ELF `.brb-build/4c-s2/jadro-v1/system_operacyjny.bin` (przed edycją wyłącznie bloków testowych) | 14 588 976 | `eebf7dc9e1f2b28a0c44969332808361be9123707992c00f13397519b652c756` |
| ELF z zamrożonych źródeł (drzewo, `system_operacyjny.bin`; okrojony identyczny z kandydatem) | 14 588 984 | `138f2e838710500d6accf0a1b1d985055fbe50ff6e95f719415267672a0e36f5` |
| jądro diagnostyczne okrojone `.brb-build/4c-s2/diag/` | 9 076 656 | `0186b6c654b8de01253da3cbe85451899f9323f433e7a65ad31ddc717ecde326` |
| jądro diagnostyczne ELF | — | `c828d7c6cf51001b1d6c0b7863c7d47fc6d9075aae2696161097ea89c838764c` |
| BRB (bez zmian) | 137 728 | `11c626b0c879b407b72467715c97ff3464422e2a3f0ab8874ed9b98bcb3358c6` |
| fixture GRUB BIOS | 32 804 864 | `5555c125325474c32217521c3e8447e95cf31a12a63eb1da6b5fd160cc3a6161` |

Miejsce: start 298 MB, minimum obserwowane 135 MB (chwilowo, przy przebiegu QEMU i budowie ISO), koniec ok. 194 MB;
artefakty fazy ok. 120 MB (ISO + `iso-src` 51 MB, diag 23 MB, kandydat 14 MB, logi/zrzuty QEMU ~25 MB).
