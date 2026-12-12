# Kontenery aplikacyjne (UAK) — architektura i stan fazy F1 (2026-12-12)

Gałąź `UNITRONIX`. Dotyczy pomysłu: każda aplikacja może mieszkać we własnym kontenerze
ze wszystkim, czego potrzebuje do działania; system ją uruchamia jak zainstalowaną, ale
jej środowisko startuje razem z nią i pozostaje kontrolowane przez system, a okno aplikacji
jest niezależne od reszty systemu.

## 1. Status

| Faza | Zakres | Stan |
|---|---|---|
| **F1** | specyfikacja, parser `kontener.cfg` + testy hosta, layout bundli, `narzedzia/kontener_pak.py` (BZP3 + separator `~`) | **ZROBIONE i zweryfikowane na hoście Windows** (raport w §7) |
| F2 | widok ścieżek kontenera w PSF, rejestr `/system/konfig/kontenery.cfg`, prywatny `/dane` | nie rozpoczęte |
| F3 | tier natywny (microBursztyn), PZB 5, skrót z rejestru, telemetria `kontener_id`, BWS 112/113 | nie rozpoczęte |
| F4 | tier S (strumień klatek), BWS 114/115, ostrość N3, plakietka NIEAKTUALNE | nie rozpoczęte |
| F5 | instalacja/odinstalowanie z rejestru, ekran zgody, grupowanie w Menedżerze Zadań | nie rozpoczęte |
| F6 | `PZB_MAKS_PROCESOW` 16 → 32 (osobna zgoda) | nie rozpoczęte |
| F7 | spike VT-x pod hotloader Alpine (wynik `BLOCKED` dopuszczalny) | nie rozpoczęte |

Kolejność prac prowadząca do działających podwalin (P0–P6, z kryteriami i rollbackiem):
[kontenery-plan-poprawek.md](kontenery-plan-poprawek.md).

F1 **nie zmienia działania systemu**: dorzucone pliki to `jadro/kontener/kontener_manifest.h`,
`testy/test_kontener_manifest_host.cpp`, `testy/test_kontener_archiwum_host.cpp`,
`testy/kontener_walidator_host.cpp`, `narzedzia/kontener_pak.py`, przykładowe bundle
`kontenery/mikro-edytor.uak/` (tier N) i `kontenery/alpine-gosci.uak/` (tier V), oraz ten dokument.
Modyfikacje: `Makefile` (+44 linii, tylko nowe
cele), `.gitignore` (+3) i dwie tabele w `docs/00_mapa_repozytorium.md` (wpisy `kontenery/`
oraz `jadro/kontener/`). Jądro, ISO, BWS i formaty istniejących pakietów są nietknięte.
Ścieżka rollbacku = `git clean` tych ścieżek i `git checkout Makefile .gitignore docs/00_mapa_repozytorium.md`;
nic nie zostało nadpisane ani przenumerowane.

## 2. Model

Trzy tier'y, różniące się tym, **kto rysuje okno**:

| Tier | Hotloader | Okno | Status |
|---|---|---|---|
| **N** | microBursztyn — minimalny nalot BursztynOS przygotowany pod jedną aplikację | aplikacja sama tworzy okno (BWS 33/57) | projekt F3 |
| **S** | dowolne jądro/gosc strumieniujące ramki | warstwę posiada host, karmiona klatkami gościa przez SHM | projekt F4 |
| **V** | mikro-VM na VT-x (Alpine) | jak S | spike F7: w źródłach **nie ma** niczego hipernadzorczego (`VMX`/`VMCS`/`EPTP`/`IA32_FEATURE_CONTROL` — zero trafień w `.cpp/.h/.S/.asm`) |

Niezbywalne invarianty:

- **N1** — jeden kontener = jeden slot procesu (dwa dla tier S: host + gość).
  `PZB_MAKS_PROCESOW = 16U` ([jadro/bws/pzb.h:144](file:///F:/GitHub/BursztynOS/jadro/bws/pzb.h#L144)),
  kompozytor: jedna warstwa na pid, indeks tablicy == pid
  ([skladacz_obrazu.cpp:12](file:///F:/GitHub/BursztynOS/jadro/gui/skladacz_obrazu.cpp#L12)),
  a `static_assert(SKLADACZ_MAKS_WARSTW == 16)` zamyka tę liczbę
  ([skladacz_obrazu.h:42,48](file:///F:/GitHub/BursztynOS/jadro/gui/skladacz_obrazu.h#L42)).
- **N2** — cała polityka (ścieżki, limity, uprawnienia, tier) jest ustalana przez jądro
  w momencie startu, z podpisanego rejestru. Aplikacja nie może jej rozszerzyć z wnętrza.
- **N3** — ostrość jest **walidowana, nigdy naprawiana**. Klatka o złej skali albo z błędnym
  rozmiarem jest odrzucana; brak cichego skalowania „na oko". Skala systemowa: integer-only
  procenty ([jadro/gui/ui_skala.h](file:///F:/GitHub/BursztynOS/jadro/gui/ui_skala.h),
  `ui_skaluj`/`ui_odskaluj`), autorytatywna w `jadro/gui/ekran.cpp`, rozgłaszana jako
  `BWS_ZDARZENIE_EKRAN = 29` ([jadro/bws/bws_zdarzenia.h:38](file:///F:/GitHub/BursztynOS/jadro/bws/bws_zdarzenia.h#L38)).

## 3. Bundla: layout i format

Bundla katalogowa (źródło w gicie):

```
kontenery/<id>.uak/
    kontener.cfg      # specyfikacja kontenera - parser jądrowy, nieznany klucz = BLAD
    opis.aplikacji    # polityka startu (.cebula) - ≤ 2047 B, plik_startowy wymagany
    ikona.png
    jd/aplikacja.bur  # uruchom
    mikro/            # microBursztyn (tier N)
    profile/          # warstwa profilu
    zasoby/           # tylko do odczytu
```

Postać dystrybucyjna `<id>.uak` to **kontener BZP3 bez zmian w formacie**
([jadro/fs/galeria_pak.h](file:///F:/GitHub/BursztynOS/jadro/fs/galeria_pak.h)): nagłówek 48 B
(`"BZP3"`, u32 wersja, u32 liczba wpisów, u32 rozmiar tabeli, 32 B SHA-256 tabeli),
wpis `u8 dl_nazwy | nazwa | u32 rozmiar | u32 przesunięcie | u32 CRC-32`, dane ciągłe
bez luk i bez ogona. Katalog → archiwum przez `~` jako separator segmentów
(`jd/edytor.bur` → `jd~edytor.bur`), bo `nazwa_poprawna` odrzuca `/` i `\`
([galeria_pak.h:67](file:///F:/GitHub/BursztynOS/jadro/fs/galeria_pak.h#L67)).

Ograniczenia, których nie wynaleźliśmy, tylko odziedziczyliśmy:

| Limit | Wartość | Źródło |
|---|---|---|
| wpisy w bundli | 1..256 | `galeria_pak.h:29,119` |
| nazwa wpisu | ≤ 63 znaki | `galeria_pak.h:30,135` |
| rozmiar wpisu | 1..64 MiB (zero odrzucane) | `galeria_pak.h:32,148` |
| cała bundla | ≤ 200 MiB | `galeria_pak.h:31,115` |
| duplikaty nazw | odrzucane bez rozróżniania wielkości liter | `galeria_pak.h:147` |
| ścieżka startowa | `< 64` znaki | `loader.cpp:163` (`MAKS_DLUGOSC_SCIEZKI`) |
| `opis.aplikacji` | ≤ **2047 B** | `loader.cpp:2005` (`char bufor[2048]`, odczyt `sizeof-1`) |

Bundla **nie niesie bibliotek hosta**: dozwolone rozszerzenia to
`bur, cfg, aplikacji, png, btp, bmp, md, txt, ttf, otf, pak`. `libc~so.6` jest odrzucany
przez predykat, nie przez pech.

**Dowód zgodności bajtowej**: archiwum z `narzedzia/kontener_pak.py` przyjmuje
`GaleriaPak::parsuj` (raport §7, wiersz „prawdziwa bundla").

## 4. `kontener.cfg`

Gramatyka identyczna z `opis.aplikacji` (`klucz = "wartość"`, `klucz = [ "a", "b" ]`,
komentarze `#`/`;` poza cudzysłowem, tolerancja CRLF i tabulacji) — jeden nawyk narzędziowy.
Świadomie inaczej: **nieznany klucz jest błędem z numerem linii**, a nie cicho pomijanym
kluczem (neutralizacja ryzyka „manifest mówił, jądro zignorowało"; por.
[loader.cpp:1950](file:///F:/GitHub/BursztynOS/jadro/fs/loader.cpp#L1950), które pomija).

| Klucz | Typ | Wymagany | Uwagi |
|---|---|---|---|
| `kontener` | `1` | tak | znacznik, że plik w ogóle wolno czytać |
| `id` | napis | tak | ≤ 39 znaków, zbiór jak segment nazwy (`MAKS_ID = 40`, spójnie z `ustawienia_aplikacji.h:21`) |
| `tier` | `N`/`S`/`V` | tak | polityka tier'a z §2 |
| `uruchom` | ścieżka wew. | tak | bez leading `/`, segmenty po `/`, `< 64` łącznie |
| `host` | ścieżka wew. | tier S/V | zabroniony w tier N |
| `skala_logiczna` | `SZERxWYS` | tier S/V | 64..4096 na krawędź, N3 |
| `warstwy` | lista | tak | musi zawierać `app`; `app/mikro/zasoby/profil` |
| `mapowania` | lista | tak | `"/sciezka=uzytkownik\|readonly"`, 1..16, bez duplikatów źródła |
| `limity` | napis | nie | `pamiec=…,klatki=…,obrot=…,zaleganie=…`; domyślnie 32768 KiB / 2 / 8000 ms / 15000 ms |
| `zaleznosci` | lista | nie | `nazwa>=wersja`, ≤ 8, ≤ 40/24 znaki |

Limity sufitowe: `pamiec ≤ 131072 KiB` (budżet liczony od wolnych ramek, nie od tej wartości),
`klatki ≤ 4` (2 MiB/kafelek × 16 obiektów SHM na proces), `100 ms ≤ obrot ≤ 60 s`,
`obrot ≤ zaleganie ≤ 600 s`. Jednostki `KiB/MiB/ms/s` rozpoznawalne, kolejność kluczy dowolna,
wszystkie cztery obowiązkowe gdy `limity` obecne.

14 klas błędu: `Pusty, ZaDuzy, Skladnia, NieznanyKlucz, DuplikatKlucza, Id, Tier, Sciezka,
Skala, Warstwa, Mapowanie, Limity, Zaleznosc, Polityka`. Każda ścieżka błędu zeruje strukturę
(`*out = Dane{}`) — fail-closed, brak „częściowo poprawnego" kontenera.
`linia == 0` znaczy „błąd międzypolowy" (np. spójność tier↔host, łączna ścieżka startowa),
nie „pierwsza linia pliku".

**Wiążący warunek uruchamialności** (nie „ścieżka wewnętrzna ≤ 63"):

```
11 + len(id) + 5 + len(uruchom) < 64      # /kontenery/<id>.uak/<uruchom>
```

sprawdzany centralnie w `parsuj` ([kontener_manifest.h:663](file:///F:/GitHub/BursztynOS/jadro/kontener/kontener_manifest.h#L663)),
więc pakiet, który przejdzie parser, przejdzie też loader. Limit 112 znaków prefiksu z
`manifest_sciezka[128]` ([loader.cpp:1993](file:///F:/GitHub/BursztynOS/jadro/fs/loader.cpp#L1993)) jest luźniejszy i pokryty.

## 5. Narzędzia

`narzedzia/kontener_pak.py` — tryby `spakuj | rozpakuj | obieg | sprawdz`, walidacja przy
pakowaniu i przy rozpakowaniu, `obieg` = pack → unpack → porównanie drzew bajt w bajt.
Semantykę `kontener.cfg` oddaje do sprawdzenia narzędziu C++ na **tym samym nagłówku co jądro**:

`testy/kontener_walidator_host.cpp` → `kontener-walidator [--print] <katalog-bundli>`,
exit 0/2, komunikaty z klasą błędu i linią. Paker bez walidatora drukuje `UWAGA:` i
pakuje dalej — celowe, żeby testy formatu dało się uruchomić osobno; cele `make` budują
walidator jako zależność i znajdują go pod `.bsf-test/kontener-walidator`, więc tam ten
komunikat nie zachodzi.

```
make kontener-walidator            # build .bsf-test/kontener-walidator
make test-kontener-manifest-host   # parser kontener.cfg
make test-kontener-archiwum-host   # bundla tier N -> GaleriaPak::parsuj
make test-kontener-obieg-host      # spakuj/rozpakuj/diff
make test-kontener-tier-v-host     # bundla alpine-gosci (tier V): sprawdz/walidator/pak/obieg
make test-ochrona-sciezek-host       # decyzja sciezki + kontenery (P0.3)
make test-kontenery-host           # wszystko zochrona wyzej
```

## 5a. Bundla tier V: `kontenery/alpine-gosci.uak`

Druga bundla wzorcowa dowodzi, że ten sam parser i ten sam format archiwum obsłużą tier V.
Zawartość (6 wpisów, archiwum 11923 B):

| Plik | Rola | Czyta jądro dziś? |
|---|---|---|
| `kontener.cfg` | `tier = "V"`, `host = "mikro/vmm.bur"`, `uruchom = "mikro/gosc.cfg"`, `skala_logiczna = 1024x640` | **tak** — `kontener_manifest.h`, walidator zwraca `warstwy=0x7 mapowan=2 limity=131072KiB/2k/4000ms/10000ms` |
| `opis.aplikacji` | polityka startu (`poziom_zaufania = 5`) | **tak** — loader, z zastrzeżeniami R7 |
| `ikona.png` | znak Alpine, 128×128 RGBA | **nie** — `ikona` nie jest kluczem loadera, a ikony bierze z `app_icons.h` |
| `mikro/gosc.cfg` | deskryptor gościa: obraz, SHA-256, rozmiar, start z CD, RAM, ramka | **nie** — dochodzi z F7 |
| `mikro/vmm.bur` | placeholder shimu VMM (212 B, **bez** magii `"BUR\0"`) | **nie** — celowo: loader musi odrzucić, nie uruchomić |
| `zasoby/opis-warstwy.txt` | notatka warstwy tylko-do-odczytu | **nie** |

Trzy fakty, które ta bundla zamienia z przypuszczenia w dowód, są wypisane wprost w jej komentarzach:

1. **Obraz gościa nie może leżeć w archiwum.** `MAKS_PLIK = 64 MiB`
   ([jadro/fs/galeria_pak.h:32](file:///F:/GitHub/BursztynOS/jadro/fs/galeria_pak.h#L32))
   a `alpine-virt-3.25.0-x86_64.iso` ma 71 303 168 B; do tego rozszerzenie `iso` nie należy
   do zbioru `rozszerzenie_dozwolone`. Dlatego `gosc.cfg` opisuje obraz **poza** bundlą
   (`/kontenery/alpine-gosci.d/…`) i wiąże go skrótem SHA-256.
2. **Sufit 128 MiB mieści gościa — pomiar obalił założenie.** Wcześniejsza nota (i ryzyko R16
   w pierwszej wersji) powtarzała za dokumentacją Alpine „~192 MiB do powłoki”. Start obrazu
   na QEMU tego nie potwierdza: przy `-m 128` gość loguje się jako root w 15 s, a `free -m`
   wewnątrz daje `total=88 used=32 shared=15 buff/cache=52 available=36` (§10). Sufit
   `MAKS_PAMIEC_KIB = 131072` nie odcina więc startu; odcina ewentualną aplikację w środku,
   a budżet i tak musi iść od wolnych ramek PMM, nie od limitu.
3. **Uruchomienie tier V jest niemożliwe dziś.** Zero trafień `VMX`/`VMCS`/`EPTP`/
   `IA32_FEATURE_CONTROL` w źródłach, brak ELF-loadera i libc, BWS 114/115 niezarezerwowane.

### Ikona Alpine a stan dzisiejszy

Ikony aplikacji **nie pochodzą z bundli**. Rejestr jest tabelą `constexpr`:
`AppIcons::Dodatkowe` ([jadro/gui/app_icons.h:19](file:///F:/GitHub/BursztynOS/jadro/gui/app_icons.h#L19))
plus skróty pulpitu ([jadro/gui/desktop_entries.h](file:///F:/GitHub/BursztynOS/jadro/gui/desktop_entries.h)),
a pliki trafiają do obrazu jako osadzone bloby (`ikona_app_grajek_blob.o`,
[Makefile:2667](file:///F:/GitHub/BursztynOS/Makefile#L2667)) i są podawane jako `/ikonki/app_*.png`.
Klucz `ikona` w `opis.aplikacji` jest przez loader pomijany
([loader.cpp:1950](file:///F:/GitHub/BursztynOS/jadro/fs/loader.cpp#L1950)).

`kontenery/alpine-gosci.uak/ikona.png` spełnia już wymogi rysika: 128×128 RGBA, nieprzeplatany,
8 bitów, color type 6 — ten sam zestaw parametrów co `ikonki/app_shell.png`; dekoder akceptuje
(`obrazy/dekoder_obrazu.cpp:295-325`). Żeby ikona **była widoczna**, musi dojść wpis
`AppIcons` + blob w Makefile'u + skrót z rejestru kontenerów, czyli F3. Świadomie
zostawiono to poza zakresem: F1 nie dotyka jądra. `kontenery/mikro-edytor.uak/ikona.png` (P0.4)
dopełnia layout tieru N — bez tego wpisu kanon §3 obiecywał plik, którego żadna z bundle nie miała.

## 6. Co F1 dowodzi, a czego nie

Dowodzi: (a) format archiwum **nie wymaga zmiany** — wystarczy wstrzyknąć
`PredykatRozszerzenia` ([galeria_pak.h:98,110](file:///F:/GitHub/BursztynOS/jadro/fs/galeria_pak.h#L98))
z zestawem rozszerzeń i nazw kontenera; (b) ta sama głowa może czytać `kontener.cfg`
w jądrze i w narzędziach; (c) bundla jest odwracalna bajtowo.

Nie dowodzi: izolacji ścieżek, przydzielania PZB, rysowania okna, telemetrii — to F2/F3.
Jeden wniosek jest **wymogiem dla F2**: `nazwa_poprawna` jądra odrzuca `".."` tylko jako
*całą* nazwę, a **nie** segment w `"zasoby~..~opis.txt"`. Cała ochrona przed ucieczką z bundli
siedzi w wstrzykiwanym predykacie `nazwa_wpisu_poprawna`. Jeśli F2/F3 wywoła `parsuj`
z domyślnym predykatem (`rozszerzenie_obrazu`) albo bez niego, kontrola znika. To musi być
asercja w teście jądra, nie przypuszczenie.

## 7. Raport akceptacji F1

Weryfikacja: Windows 10, MinGW-w64 g++ 16.1.0, Python 3.12.10 — tam `make`, `libasan` i
`grub-mkrescue` nie istnieją. To samo repozytorium przez WSL Ubuntu-22.04 (root): `make`,
g++ 11.4, `libasan`/`libubsan`, `grub-mkrescue`, `xorriso`, QEMU 6.2 + `/dev/kvm`.
QEMU 11.1.0 stoi też na Windows w `C:\Program Files\QEMU` (poza PATH).

| Kryterium | Werdykt | Dowód |
|---|---|---|
| Parser odrzuca znane błędy (plan: ≥6 klas) | **PASS** | `kontener_manifest: 137 PASS, 0 FAIL` — 14 klas, każda z asercją wyzerowanej struktury |
| Bundla `<id>.uak` z aplikacją testową przechodzi | **PASS** | `spakowano 5 plikow, 6032 B` — tier N ma `ikona.png` od P0.4, więc obie bundle są zgodne z layoutem §3 |
| Bundla wraca do bajtowo identycznego katalogu | **PASS** | `OBIEG OK: 5 plikow bajt w bajt, archiwum 6032 B, sha256 29e4e8436edc6797`; osobno `diff -r` → `DRZEWO IDENTYCZNE` |
| Archiwum akceptowane przez `GaleriaPak::parsuj` | **PASS** | `kontener_archiwum: 47 PASS, 0 FAIL`; `prawdziwa bundla: 6032 B, 5 plikow - ACCEPTED` |
| Kompilacja bez ostrzeżeń | **PASS** | `-Wall -Wextra -Wpedantic`, zero wypisów |
| Negatyw: przepełnienie nazwy wpisu | **PASS** | nazwa 75 B → paker: `nazwa wpisu poza dozwolona (75 znakow)`, walidator: exit 2; w archiwum: odrzucone przez jądro (`Blad::Tabela`) |
| Negatyw: `../` w nazwie archiwum | **PASS** | `..~opis.txt` i `zasoby~..~opis.txt` → odrzucone przez `czytaj_blob` (`Blad::Rozszerzenie` w parserze jądra), `rozpakuj` nie zapisuje na dysk |
| Luka R12 opisana **różnicą**, nie przypuszczeniem (P0.2) | **PASS** | cztery wpisy (`zasoby~..~ikona.png`, `..~ikona.png`, `zasoby~..~..~ikona.png`, `a~..~b~c.png`): `nazwa_poprawna` = true **i** `rozszerzenie_obrazu` = true, więc całe archiwum z domyślnym predykatem daje `Blad::OK` i 2 wpisy; z jawnym predykatem bundli → `Blad::Rozszerzenie`. Wypis testu: `R12: bez predykatu .uak ucieczka z '.png' wchodzi, z '.txt' pada na rozszerzeniu` — czyli dotychczasowa obrona padła przez białą listę rozszerzeń, nie przez `..` |
| Te same nazwy na warstwie decyzji ścieżki jądra (P0.3) | **PASS** | `test-ochrona-sciezek-host` → `PASS test_ochrona_sciezek_host: 51 checks, 0 failed`: `sciezka_kanoniczna("/kontenery/mikro-edytor.uak/<wpis>")` = **true** dla każdej ucieczki (broną jest predykat bundli, nie translacja), a sześć aliasów `/kontenery/.../..`, `//kontenery`, `/kontenery/./` odrzuconych przez `zapis()` |
| Czy `/kontenery` jest już chronione? | **ZMIERZONE — OTWARTE** | test wypisuje stan, nie zgaduje: `R12/P1.3 OTWARTE: /kontenery poza lista chroniona - bundle zapisywalne dla procesu PZB 4`. Wiersz sam zmienia treść na `KONTENERY CHRONIONE` gdy P1.3 dopisze prefiks do `ochrona_sciezek.h:45-49` — bez edycji testu |
| Negatyw: ścieżka startowa > 63 znaków | **PASS** | id 39 + `jd/edytor.bur` = 65 znaków → `BLAD: kontener.cfg: sciezka startowa poza dozwolona`, paker exit 2, **plik wyjściowy nie powstał** |
| Negatywy dodatkowe (archiwum) | **PASS** | w `kontener_archiwum`: 15 z 47 asercji to odrzucenia z podanym kodem — zła suma SHA-256 tabeli, luka między tabelą a danymi, ogon bajtów, wpis zerowy, duplikat inną wielkością liter, `libc~so.6`, pusty segment `zasoby~~`, `/` w nazwie, nazwa 68 znaków, `..~`, `~..~`, znak spoza zbioru |
| Negatywy dodatkowe (narzędzia) | **PASS** | osobny skrypt: pięć wrogich nazw wpisów (`..~uak.bur`, `zasoby~..~uak.bur`, 74-znakowa, `zly~znak!.bur`, `libc~so.6`) odrzucone i przez `czytaj_blob`, i przez `rozpakuj`; kontrola dodatnia przechodzi |
| Bundla tier V (`alpine-gosci`) przechodzi walidator | **PASS** | `OK: id=alpine-gosci tier=V start=/kontenery/alpine-gosci.uak/mikro/gosc.cfg warstwy=0x7 mapowan=2 limity=131072KiB/2k/4000ms/10000ms`, `skala_logiczna = 1024x640 (2621440 B/klatke)`, exit 0 |
| Archiwum tier V akceptowane przez `GaleriaPak::parsuj` | **PASS** | `spakowano 6 plikow, 11923 B` → `prawdziwa bundla: 11923 B, 6 plikow - ACCEPTED przez GaleriaPak::parsuj`; `kontener_archiwum: 20 PASS, 0 FAIL` |
| Obieg bundli tier V | **PASS** | `OBIEG OK: 6 plikow bajt w bajt, archiwum 11923 B, sha256 0049e13e6ba36e01` (temp-dir, drzewo w `kontenery/` nietknięte — `git status` bez zmian) |
| Ikona Alpine dekodowalna przez rysik jądra | **PASS** | `ikona.png` 128×128 depth=8 ctype=6 interlace=0, 6334 B, chunki `IDAT`,`IEND`, CRC zgodne; te same parametry co `ikonki/app_shell.png`; reguły `obrazy/dekoder_obrazu.cpp:295-325` + `OBRAZ_MAX_*` (`dekoder_obrazu.h:18-20`) |
| Obraz gościa pobrany i sprawdzony | **PASS** | `alpine-virt-3.25.0-x86_64.iso` = 71 303 168 B, `sha256sum` = `185c413a…3360` — identyczny z oficjalnym `.iso.sha256` z `dl-cdn.alpinelinux.org` |
| Ikona tier N dekodowalna przez rysik jądra (P0.4) | **PASS** | `kontenery/mikro-edytor.uak/ikona.png` = 742 B, 128×128 depth=8 ctype=6 interlace=0, chunki `IHDR`,`IDAT`,`IEND`, CRC przeliczone i zgodne |
| Ikona widoczna w systemie | **NIE DOTYCZY F1** | rejestr ikon to tabela `constexpr` + bloby Makefile'a (§5a); widoczność wymaga F3 |
| Obraz systemu uruchomiony na QEMU (Windows) | **PASS — baza bez kontenerów** | QEMU 11.1.0, `-machine pc,hpet=on -accel tcg -cpu max -smp 2 -m 2048 -vga std -cdrom BursztynOS.iso -boot order=d`, zero dysków; boot do pulpitu w **6,57 s** (`desktop_ready_time_us=6572325`), Diagnostyka systemu: „Stan systemu: Sprawny, Błędy: 0, Ostrzeżenia: 0"; w logu **ani jednej linii `kontener`** — F1 nie zmienia obrazu (§10) |
| Obraz gościa uruchomiony na QEMU (bez integracji) | **PASS — „nagi” gość** | `-m 128`: `login:` w 15 s, `root` bez hasła, `free -m` → `total=88 used=32 shared=15 buff/cache=52 available=36`; ramka gościa 1280×800, nie 1024×640 (§10, R20) |
| ASan/UBSan w testach hosta | **PASS (WSL)** | `make test-kontenery-host` = pięć celów → `kontener_manifest: 137 PASS, 0 FAIL`, `kontener_archiwum: 47 PASS, 0 FAIL` (ten sam binarny test dla obu bundle), dwa `OBIEG OK`, `test_ochrona_sciezek_host: 51 checks, 0 failed`, KOD=0; kompilacja `-Wall -Wextra -Wpedantic -fsanitize=address,undefined` bez ostrzeżeń i bez raportów sanitizerów. MinGW ich nie ma (`cannot find -lasan`) — stąd pierwotne NOT RUN |
| Budowa jądra, ISO, test QEMU | **PASS (start) / NIE BUDOWANE** | start `BursztynOS.iso` na QEMU 11.1.0 (Windows, TCG) — pulpit w 6,57 s, §10; `make -n iso` w WSL = KOD 0, więc build jest wykonalny, ale F1 go nie wymaga: `kontener_manifest.h` nie jest `#include`-owany w jadrze |
| Rejestr, widok ścieżek, BWS | **poza zakresem F1** | F2/F3 |

Komendy odtworzeniowe dla hosta linuksowego:

```
make test-kontenery-host
PYTHON=python3 make test-kontener-archiwum-host
```

Zasada bezpieczeństwa projektu zachowana: żadnego QEMU, żadnej prawdziwej dyski,
żadnego montowania ISO w F1.

Co negatywy realnie naprawiły: pierwszy przebieg `rozpakuj` z nazwą 74-znakową **zapisał plik
na dysk**, bo `rozpisz` sprawdzał tylko ucieczkę `..`, a nie długość i rozszerzenie. Teraz
używa tej samej pary predykatów co `spakuj` (`nazwa_wpisu_poprawna` + `rozszerzenie_dozwolone`),
więc rozpakowanie nie potrafi utworzyć wpisu, którego parser jądra i tak by nie przyjął.
Druga odkryta i naprawiona rzecz: limit `opis.aplikacji` w narzędziach był 4096 B zamiast
rzeczywistych 2047 B (§8.2).

## 8. Korekty planu ustalone w trakcie F1

1. `jadro/fs/podsig_paczki.h` → naprawdę **`jadro/fs/podpis_paczki.h`**
   (`podpis_sha256`, [podpis_paczki.h:52](file:///F:/GitHub/BursztynOS/jadro/fs/podpis_paczki.h#L52)).
   Testy hosta BZP3 mają własną implementację referencyjną SHA-256 — tak samo jak
   `test_galeria_pak_host.cpp` i `test_instalacja_host.cpp`; jądro używa swojej.
2. Limit `opis.aplikacji`: plan mówił 4096 B, jądro czyta **2047 B**
   ([loader.cpp:2005](file:///F:/GitHub/BursztynOS/jadro/fs/loader.cpp#L2005)). Narzędzia
   zawężone do 2047; plik 2048–4096 B zostałby przyjęty przez paker i ucięty przez loader.
3. Wolne numery BWS potwierdzone: `BWS_PIERWSZY_WOLNY = 112`
   ([jadro/bws/bws_api.h:165](file:///F:/GitHub/BursztynOS/jadro/bws/bws_api.h#L165)) —
   rezerwacja 112–117 i przesunięcie na 118 bez kolizji.
4. Slot tłumaczenia ścieżek jest jeden i jest dokładnie tam, gdzie plan zakładał:
   `psf_przetlumacz_sciezke_slotu` ([psf.cpp:2194](file:///F:/GitHub/BursztynOS/jadro/fs/psf.cpp#L2194)),
   wywołania `psf.cpp:2241`, `:4667`, `:4914` — F2 dopisuje tam widok kontenera, kolejność:
   `bezpieczna_sciezka` → widok kontenera (PZB ≥ 4) → inaczej slot A/B.
5. Plan (i pierwsza wersja bundli Alpine) zakładał, że gość potrzebuje ~192 MiB, czyli ponad
   sufit `MAKS_PAMIEC_KIB`. Pomiar na QEMU przeczy: przy `-m 128` jest `login:` w 15 s,
   a `free -m` daje `used=32`, `available=36` (§10). F7 nie musi podnosić sufitu, żeby
   zobaczyć powłokę — musi policzyć budżet od wolnych ramek i zmieścić **aplikację** w środku.
6. Plan milczał o trybie wideo gościa. Zmierzone: Alpine live wychodzi w **1280×800**, a nie
   w deklarowanym `skala_logiczna = 1024x640`. Przy N3 (ostrość walidowana, nie naprawiana)
   to kontrakt do wymuszenia po stronie gościa, nie do poluzowania w rysiku (R20).

## 9. Ryzyka dodane/aktualizowane

| # | Ryzyko | Łagodzenie |
|---|---|---|
| R12 | F2 wywoła `GaleriaPak::parsuj` bez predykatu UAK i straci ochronę przed ucieczką z bundli | asercja w teście jądra: `..~` w nazwie wpisu musi być odrzucane; predykat podawany jawnie, nie domyślny |
| R13 | `opis.aplikacji` dłuższy niż 2047 B przejdzie pakowanie, a jądro utnie manifest po cichu | limit w pakerze i walidatorze; raport F1 §8.2 |
| R14 | Błąd `linia 0` myli przy diagnozie kontenera | udokumentowana semantyka (§4); walidator wypisuje konkretne pole |
| R15 | Bundla `~` wygląda jak nazwa pliku dla narzędzi zewnętrznych | `rozpakuj` zapisuje drzewo katalogów; konwersja `~`↔`/` tylko w dwóch miejscach pakera |
| R16 | Budżet RAM kontenera liczony od sufitu (`MAKS_PAMIEC_KIB = 131072`), nie od wolnych ramek — przy 128 MiB gość startuje (pomiar: `used=32`, `available=36`), ale aplikacja w środku dokłada strony i wyczerpie pulę | F7 przelicza limit od `wolne_ramki` PMM w momencie startu; sufit pozostaje wartością polityki, nie rezerwacją |
| R17 | Obraz gościa nie wejdzie do bundli: `MAKS_PLIK = 64 MiB` i rozszerzenie `iso` poza `rozszerzenie_dozwolone` | obraz mieszka poza archiwum (`/kontenery/<id>.d/`), a bundla niesie tylko deskryptor z SHA-256 i rozmiarem; F5 musi pobierać/instalować obraz osobno i weryfikować skrót |
| R18 | `ikona.png` w bundli sugeruje, że system ją pokaże — loader nie zna klucza `ikona`, rejestr jest w `app_icons.h` | udokumentowane w §5a; dopóki F3 nie podłączy rejestru kontenerów, ikona służy tylko narzędziom i przyszłej instalacji |
| R19 | Zespół może pomylić „bundla przechodzi walidator” z „kontener działa” | §6 i nagłówek `kontener.cfg` bundli Alpine mówią wprost: tier V jest nieuruchamialny, dowód dotyczy formatu i polityki |
| R20 | Kontrakt `skala_logiczna = 1024x640` nie zgadza się z tym, co Alpine realnie wypuszcza: live CD startuje w **1280×800** (§10, klatka 15 s) | N3 odrzuca klatkę o złej ramce, więc F4/F7 MUSI albo ustawić tryb gościa (`video=1024x640` w linii komend, albo X z wymuszoną rozdzielczością), albo bundla musi deklarować 1280×800. Zmiana po stronie manifestu, nie „naprawa skalowania w rysiku” |

## 10. Start obrazu na QEMU (host Windows, 2026-12-12)

Cel: pokazać, co system **dziś** potrafi, i utwierdzić się, że F1 niczego nie ruszył w obrazie.
Sterownik: `.uak-test/qemu_obraz.py` (artefakt lokalny, ignorowany przez gita) — jeden QEMU
naraz, **zero napedzcow dyskowych**, `-net none`, `-no-reboot`, monitor tylko do `screendump`.
Zgoda z README-MIGRACJA.txt: brak dyskow produkcyjnych, brak automatycznego sprzatania.

```
"C:\Program Files\QEMU\qemu-system-x86_64.exe" \
  -machine pc,hpet=on -accel tcg -cpu max -smp 2 -m 2048 \
  -display none -no-reboot -net none -vga std \
  -cdrom BursztynOS.iso -boot order=d,menu=on \
  -serial file:.uak-test/qemu-desktop/serial.log \
  -monitor telnet:127.0.0.1:<wolny-port>,server,nowait
```

QEMU 11.1.0 (instalacja w `C:\Program Files\QEMU`, **poza PATH** — stąd `make run` na tym hoście
nie przechodzi bez `QEMU=`). Binaria obsluguja `tcg` i `whpx` (`-accel help`); start poszedl na
`tcg`, `whpx` pozostawiony do pomiaru przy budgetowaniu klatek w F4.

Wynik (`BursztynOS.iso`, 52 054 016 B, stan z 2026-12-12 22:42):

| Co | Zmierzone |
|---|---|
| Boot do pulpitu | `kernel_ready_time_us=2224090`, `desktop_ready_time_us=6572325`, `delta_us=4348235` |
| Pamiec | `[PMM] Wykryto: 2047 MB RAM`; po starcie pulpitu `wolne_ramki=463812` |
| Grafika | `[BOCHS VBE] VRAM: 16777216 B`, `boot=1920x1080x32`, `backend=bochs-runtime` |
| Wejście | PS/2 klawiatura + mysz (brak xHCI, brak virtio-tablet w tym profilu) |
| Nośniki | `[AHCI] Nie znaleziono`, `[BSP] Brak zamontowanej partycji. System plikow tylko w RAM; zero zapisow dysku.` |
| Stan widoczny na zrzucie 130 s | „Diagnostyka systemu”: **Stan systemu: Sprawny, Błędy: 0, Ostrzeżenia: 0**; wiersz „Dyski — Nie znaleziono — Brak dysku blokowego; PSF może działać w RAM” |
| Kontenery | **zero linii** `kontener` w logu; na pulpicie brak ikony Alpine |

Ostatni wiersz jest punktem programu: `jadro/kontener/kontener_manifest.h` nie jest
`#include`-owany nigdzie w jadrze (jedyne trafienie to komentarz w samym pliku), więc obraz
z 22:42 i obraz zbudowany po F1 są równoważne. Dowód formatu i polityki nie jest dowodem
uruchomienia — i start ISO to pokazuje.

### Start obrazu gościa (Alpine virt 3.25.0)

Ten sam sterownik, ten sam profil sprzętowy, tylko `-cdrom` na obraz przypięty skrótem
w `mikro/gosc.cfg`. Cel: sprawdzić, czy gość w ogóle istnieje poza deklaracją, i zmierzyć
jego realne wymagania zamiast przepisywać je z dokumentacji.

| Co | Zmierzone |
|---|---|
| Ładownik | `ISOLINUX 6.04` z CD (BIOS, `-boot order=d`), potem OpenRC 0.64.3 |
| jądro gościa | `7.3.7-1-virt on x86_64`, konsola `/dev/tty1` i `/dev/ttyS0` |
| Do znaku zachety | **15 s** przy `-m 128`; login `root` bez hasła działa |
| RAM wewnątrz gościa | `free -m`: `total=88 used=32 shared=15 buff/cache=52 available=36` |
| Ramka, którą gość realnie wypuszcza | **1280×800** (`screendump` od 15 s; wcześniej 720×400 w tekście ISOLINUX) |

Wnioski dla F4/F7, wszystkie wyprowadzone z pomiaru:

1. Obraz jest sprawny i mieści się w suficie 128 MiB do powłoki — R16 przestaje być
   „gość się nie zmieści”, staje się „budżet ma iść od wolnych ramek, nie od limitu”.
2. Ramka 1280×800 ≠ `skala_logiczna = 1024x640`. Zgodnie z N3 rysik odrzuci taką klatkę,
   więc F7 musi wymusić tryb po stronie gościa (linia komend) albo manifest musi deklarować
   1280×800. Świadomie zostawiono kontrakt 1024×640 i zapisano wymaganie (R20).
3. Nadal **nie ma** drogi z tego framebufferu do warstwy BursztynOS: nie ma hipernadzorcy,
   nie ma powierzchni SHM, BWS 114/115 jest wolne. To, co widać, to gość „nago” pod QEMU.

Uwaga pomiarowa: `sendkey` z monitora QEMU trafia do klawiatury PS/2, czyli do `/dev/tty1`,
a nie do getty na szeregowym. Dlatego `free -m` widać na zrzucie ekranu, a nie w `serial.log`.


