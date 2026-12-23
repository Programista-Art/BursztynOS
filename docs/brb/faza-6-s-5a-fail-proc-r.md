# Faza 6-S.5a-FAIL-PROC-R — korekta procedury ścieżek awaryjnych i kontraktu decyzji

Status: **korekta ograniczona wykonana i zweryfikowana offline; czeka na zatwierdzenie i commit właściciela.**

- Uruchomienia QEMU / KVM / TCG: **0**.
- Autoryzacja `fail-FH1-1`: **niewykorzystana**.
- Faza 6-S.5a i ZT-12: **otwarte**. F-H1, F-DMA i F-H4: **niewykonane**.

> FAIL-CLOSED IS NECESSARY BUT DOES NOT EXCUSE AN INCORRECT DECISION CONTRACT.
> RAW DECISION SUCCESS IS NOT COMPLETE PROCEDURE SUCCESS. SYNTHETIC PASS IS NOT NATIVE PASS.

## 1. Baza

| element | wartość |
|---|---|
| gałąź | `feature/bootloader`; HEAD = origin = `09532557a15d05e3f0e0aae2bebc576d7e81de44` |
| źródło produkcyjne | `48f0f8d114ad8d83c3ef358d864937f36e7d2111` (niezmienione) |
| zmiany śledzone (niezacommitowane) | `narzedzia/brb/awaryjne_6s5a.py`, `testy/test_awaryjne_6s5a.py` |
| nowe pliki do commita | uprząż `testy/integracja_6s5a_fail_proc*` oraz ten raport (§11) |

W dyrektywie plik nazywa się `awaryjne6s5a.py`. Rzeczywista nazwa w repozytorium i w manifeście to `narzedzia/brb/awaryjne_6s5a.py`.

## 2. Wada W-1 i dokładna korekta

### 2.1 Zachowanie przed korektą (`0953255`, linia 682)

Gdy brakowało pliku `dowody.json` albo był nieczytelny lub zniekształcony, `decyduj` zwracał niepełny słownik:
`{'decyzja','odrzucenia','braki','spelnione'}`. Brakowało w nim pól `kod`, `format`, `polityka`, `sesja` i `scenariusz`.

Skutki w CLI:
- `main` utrwalał tę niepełną decyzję;
- drukował `{"decyzja": "NIEKOMPLETNE", "kod": null}`;
- przy `return w['kod']` kończył się `KeyError: 'kod'`, czyli **kodem procesu 1** (kod ODRZUCONE) przy decyzji NIEKOMPLETNE.

Tę samą klasę wad wykryto w tym samym narzędziu:
- **(a)** brak katalogu dossier kończył się `FileNotFoundError`, czyli kodem 1;
- **(b)** istniejący wcześniej `decyzja-awaryjna.json` kończył się `FileExistsError`, czyli kodem 1;
- **(c)** ścieżka odrzucenia tożsamości zwracała wynik bez pól schematu;
- **(d)** dowody w poprawnym formacie, ale o złej strukturze (np. obserwacja niebędąca słownikiem, `koniec` jako tekst), kończyły się `AttributeError`, czyli kodem 1.

Wszystkie te przypadki naruszały niezmiennik decyzja ↔ kod procesu. Korekta obejmuje je, bo wymaganie brzmi: „Missing or unreadable evidence must produce a valid NIEKOMPLETNE result, not a KeyError or an accidental exit code 1”. Wszystkie zmiany są w jednym pliku.

### 2.2 Korekta w `narzedzia/brb/awaryjne_6s5a.py`

SHA-256 pliku: `81f66b8a…` przed korektą, `2500b386f58e81d187010fb0a14a9191415b96b9e23f46c79d07f9262ce052ca` po korekcie.

1. Nowa stała `FORMAT_DECYZJI = 'bursztyn-decyzja-awaryjna-6s5a'`. Ma tę samą wartość co dotychczasowy literał.
2. Nowa funkcja `wynik_decyzji(decyzja, ka, toz, odrzucenia, braki, spelnione)` jest **jedynym konstruktorem wyniku**.
   - Zwraca zawsze pełny schemat: `format, polityka, scenariusz, sesja, decyzja, kod, odrzucenia, braki, spelnione, uwaga`.
   - Zawsze `kod == KODY_DECYZJI[decyzja]`.
   - Tożsamość (`scenariusz`, `sesja`) pochodzi **wyłącznie z kontraktu awaryjnego**. Kontrakt musi być poprawny według `bledy_kontraktu_awaryjnego` i zgodny co do sesji z kontraktem tożsamości. W przeciwnym razie pola mają wartość `None`. Tożsamość **nigdy** nie pochodzi z dowodów.
3. Zmiany w `decyduj`:
   - wczesna ścieżka (dowody brakujące, nieczytelne lub o złym formacie) zwraca `wynik_decyzji('NIEKOMPLETNE', …)`, czyli kod 2;
   - ocena jest objęta obsługą błędów struktury `BLEDY_STRUKTURY` (`KeyError, TypeError, AttributeError, ValueError, IndexError, struct.error`). Taki błąd dopisuje brak i przerywa ocenę. Niepusta lista braków wyklucza AKCEPTACJĘ, więc żaden sukces nie zostaje sfabrykowany. Sprzeczności zebrane przed błędem zostają w `odrzucenia`.
4. Zmiany w `main` (`decyduj`):
   - odrzucenie tożsamości używa `wynik_decyzji('ODRZUCONE', …)`;
   - decyzja jest utrwalana tylko w istniejącym katalogu, w trybie `'x'`. Istniejąca decyzja nigdy nie jest nadpisywana, a katalog sesji nigdy nie jest tworzony;
   - decyzja nieutrwalona: ODRZUCONE pozostaje ODRZUCONE, każda inna staje się NIEKOMPLETNE z brakiem w `braki`;
   - `kod` jest zawsze przeliczany z decyzji, a proces zwraca `KODY_DECYZJI[decyzja]`;
   - stdout zawiera dodatkowe pole `utrwalona`.
5. **Bez zmian:**
   - `Ocena`, `wspolne` i `ocen_fh1` / `ocen_fh4` / `ocen_fdma`, a więc wszystkie warunki akceptacji;
   - polityka V6 (`akceptacja_kvm3v6`) nadal nie jest importowana.

### 2.3 Zachowanie po korekcie

| sytuacja | przed (`0953255`) | po korekcie |
|---|---|---|
| brak `dowody.json` | `KeyError`, proces 1, JSON bez `kod` | NIEKOMPLETNE, kod 2, pełny schemat utrwalony |
| `dowody.json` pusty, nie-JSON, binarny, lista, null, zły format lub wersja, katalog | jak wyżej | NIEKOMPLETNE, kod 2, pełny schemat |
| poprawny format, zła struktura | `AttributeError` itp., proces 1 | NIEKOMPLETNE, kod 2, brak „struktura nieprawidlowa” |
| brak katalogu dossier | `FileNotFoundError`, proces 1 | NIEKOMPLETNE, kod 2, `utrwalona=false`, katalog nie tworzony |
| decyzja już istnieje | `FileExistsError`, proces 1 | NIEKOMPLETNE, kod 2, stary plik nietknięty |
| niezgodna tożsamość | ODRZUCONE, kod 1, bez pól schematu | ODRZUCONE, kod 1, pełny schemat (sesja i scenariusz `None`) |
| dowody kompletne | AKCEPTACJA, kod 0 | bez zmian (74 / 60 / 68 warunków) |

## 3. Skrypt wykonania: v3.1 zweryfikowany, zainstalowany v3.2

Tożsamość kandydata v3.1 potwierdzona: `4f99d1c91fbefd406d0ca7f9cb0177f8b96d26dda58663179ef8fdadeda7454b`.

v3.1 nie spełniał trzech nowych wymagań:
- jego kontrole były instrukcjami `assert` (wymaganie: „active regardless of Python optimization settings”);
- nie zachowywał surowej decyzji (wymaganie: „preserve the original raw decision … record conflicting outcomes”);
- nie chronił przed nieaktualnym `procedura-SCEN.json`.

Dlatego powstała **v3.2** z v3.1. Kroki 3–6 są logicznie bez zmian, żadna bramka nie jest osłabiona. Zmiany względem v3.1:

| # | zmiana | uzasadnienie |
|---|---|---|
| D-1 | Wszystkie `assert` (krok 2, przegląd PT, profil QEMU, walidacja kroku 7) zastąpione jawnym `wym(warunek, opis)` → `SystemExit('KONTROLA NIESPELNIONA: …')`. Skrypt nie zawiera już żadnego `assert`. | Kontrole aktywne niezależnie od `-O` / `PYTHONOPTIMIZE`. Wcześniej chroniło je tylko `-I`. |
| D-2 | `K=$F/kontrakty-${HEAD:0:7}` zamiast stałego `kontrakty-0953255`. HEAD musi mieć 40 znaków hex. | Po commicie narzędzi właściciela kontrakty znajdą się w nowym katalogu bez edycji skryptu. Krok 1 nadal wymaga HEAD = origin = `narzedzia_commit`. Brak katalogu albo zatwierdzonego inwentarza blokuje. |
| D-3 | Krok 5: istniejące `decyzja-$SCEN.json` lub `procedura-$SCEN.json` blokują **przed QEMU**. | Zapis `'x'` procedury po sesji nie może zawieść. Brak nieaktualnych wyników. |
| D-4 | Walidacja decyzji w kroku 7 sprawdza:<br>• stdout: decyzja ∈ KODY i `kod == KODY[decyzja] == kod procesu`;<br>• stdout == plik w dossier (decyzja i kod);<br>• `format` i `polityka`;<br>• `sesja` i `scenariusz` == kontrakt.<br>Konkretna niespełniona kontrola trafia do `POWOD`. | Powód jest weryfikowalny maszynowo, a nie tylko „kod ≠ 0”. |
| D-5 | `procedura-SCEN.json` (format `bursztyn-procedura-awaryjna-6s5a`) zapisuje:<br>• `decyzja_surowa_stdout` (obiekt lub `NIECZYTELNA`) z SHA-256;<br>• `decyzja_surowa_dossier` z SHA-256;<br>• `decyzja_dossier_istniala_przed_decyzja`;<br>• `kod_sesji`, `kod_decyzji` i `kod_wyjscia`;<br>• jawną listę `konflikt` oraz `akceptacja_procedury`.<br>Pliki surowe nie są modyfikowane. | Surowy werdykt AKCEPTACJA przy błędzie uruchamiacza zostaje zachowany i oznaczony konfliktem, a procedura kończy się NIEKOMPLETNE-PROCEDURA, kod 2. |

Wymagania utrzymane z v3.1:
- dossier `$SES/<sesja>`, gdzie sesja pochodzi wyłącznie ze zwalidowanego kontraktu (`fail-SCEN-N`, zgodna z tożsamością) i jest walidowana przed QEMU;
- brak wyszukiwania innych katalogów;
- odrzucanie dowiązań symbolicznych i katalogów, które nie istnieją;
- argumenty w cudzysłowach;
- niezerowy kod uruchamiacza nigdy nie daje kodu 0.

**Zainstalowana wersja końcowa:** `.brb-build/6s5a-fail-prep/natywne/preflight-i-sesja-f.sh` = v3.2,
SHA-256 **`f05e95a5ab8c2ab738c51318b16d90cbe00b06faa6ae802e9af85dafea89d4ba`**.

Zachowane bez zmian:

| plik | SHA-256 |
|---|---|
| `.v1` | `91f1d617…` |
| `.v2` (kopia zainstalowanego v2, tylko do odczytu) | `ef680a3c…` |
| `.v3.PROPOZYCJA` | `f31e356a…` |
| `.v3.1.PROPOZYCJA` | `4f99d1c9…` |
| `.v3.2.PROPOZYCJA` | `f05e95a5…` |

Zatwierdzony inwentarz `kontrakty-0953255/oczekiwane-FH1.sha256` (`51f62a62…`, wskazuje v2) jest nienaruszony. Wobec nowego skryptu preflight blokuje, czyli działa fail-closed.

Uwaga, bez zmiany: adapter `sesja_awaryjna_6s5a.py:141` ma jedną kontrolę `assert` profilu QEMU. Adapter jest uruchamiany wyłącznie przez `python3 -I` (bez `-O`, `-I` ignoruje `PYTHONOPTIMIZE`), a profil jest dodatkowo sprawdzany jawnie w kroku 4 v3.2. Zmiana adaptera nie była autoryzowana. Do decyzji właściciela przy następnej zmianie narzędzi.

## 4. Testy jednostkowe polityki (śledzone): `testy/test_awaryjne_6s5a.py`

Nowa klasa `TestKontraktDecyzji` z 9 testami. Łącznie 60 testów, wcześniej 51. Wynik **60/60 OK** (`korekta-r-testy-4`).

- `test_brak_dowodow_pelny_schemat`: 3 scenariusze, pełny schemat, kod 2, tożsamość z kontraktu.
- `test_dowody_nieczytelne_lub_znieksztalcone`: 8 rodzajów uszkodzenia × 3 scenariusze.
- `test_struktura_dowodow_bez_wyjatku_nigdy_akceptacja`: 4 rodzaje uszkodzenia × 3 scenariusze.
- `test_tozsamosc_wyniku_nie_z_dowodow`: sesja i scenariusz w dowodach zmienione, kontrakt niepoprawny, sesja ≠ tożsamość.
- `test_niezmiennik_kodu_wszystkie_wyniki`: AKCEPTACJA, ODRZUCONE i NIEKOMPLETNE.
- CLI (`main`, rzeczywisty zapis i kod procesu):
  - `test_cli_kod_wyjscia_zgodny_z_decyzja`: 0, 2, 2 i 1;
  - `test_cli_utrwalenie_zgloszone`;
  - `test_cli_brak_katalogu_dossier_niekompletne_bez_tworzenia`;
  - `test_cli_istniejaca_decyzja_nie_nadpisana_nie_akceptowana`.

### Regresja i mutacje

Mechanizm: istniejący `AW_MODUL_KAT` (`.brb-build/6s5a-fail-prep/korekta-r/kampania-regresji.sh`, przebieg 3). Wszystkie 51 dotychczasowych testów przechodzi na każdej wersji. Padają wyłącznie testy nowej klasy.

| moduł | wynik | wykryte przez |
|---|---|---|
| oryginał `0953255` (W-1) | **45 porażek**, w tym `KeyError: 'kod'` ×3 | schemat, CLI, struktura, tożsamość |
| M1: wczesny wynik bez `kod` | 33 porażki | schemat, CLI, uszkodzone dowody |
| M2: bez obsługi błędów struktury | 9 porażek | struktura |
| M3: nieutrwalona akceptacja | 1 porażka | istniejąca decyzja |
| M4: tożsamość z dowodów | 4 porażki | tożsamość, niezmiennik |
| M5: kod ≠ JSON | 5 porażek | trzy testy CLI |

Przebiegi z błędami uprzęży zachowano i oznaczono:
- `korekta-r-testy-1.NIEWAZNY.txt`: błędny przypadek testowy `artefakty-lista` (polityka traktuje pustą listę jako brak artefaktów, więc odrzuca);
- `regresja.przebieg-1.NIEWAZNY.txt` i `przebieg-2.UWAGA.txt`: porażki oryginału zasłonięte przez nowe nazwy w testach.

## 5. Integracja (SYNTETYCZNA): rzeczywisty skrypt → adapter → CLI decyzji

Uprząż `testy/integracja_6s5a_fail_proc.py` przenosi i rozszerza uprząż bwrap z kampanii 1. Kopia historyczna w `.brb-build/…/natywne/integracja/` jest nietknięta.

Kampania **integracja-2** (wynik `9d5ddbc7…`) dała **PASS**:
- zestaw podstawowy **45/45 PASS**;
- regresje **12/12 WYKRYTO**;
- `host_ok = true`.

Kampania integracja-1 jest NIEWAZNA z dwóch powodów: błędne oczekiwanie `kod_sesji` w trybie `brak-dowodow` oraz mój zapis pliku w katalogu przygotowania w trakcie przebiegu. Zachowano ją z opisem.

Kontrakty w uprzęży są SYNTETYCZNE:
- generowane z dysku dla HEAD `0953255` z poprawionym manifestem;
- kontrakty tożsamości są kopiami bajtowymi;
- inwentarz ma 32 wpisy;
- istnieją wyłącznie w tmpfs bwrap.

Odfiltrowane w atrapie `git status` są tylko dwie zadeklarowane zmiany śledzone. Każda inna zmiana nadal blokuje.

### 5.1 Dziewięć przypadków historycznych × 3 scenariusze (27/27 PASS)

Każdy przypadek sprawdza kod, `wynik`, `powod`, kody sesji i decyzji, surową decyzję, katalog dossier oraz schemat decyzji.

| przypadek | kod | wynik procedury | decyzja (surowa) | sprawdzony powód lub szczegół |
|---|---|---|---|---|
| pelne | 0 | DECYZJA-POLITYKI | AKCEPTACJA, w dossier adaptera | 74 / 68 / 60 warunków, brak konfliktu |
| niekompletne | 2 | DECYZJA-POLITYKI | NIEKOMPLETNE | kod sesji 2 |
| brak-dowodow | 2 | DECYZJA-POLITYKI | NIEKOMPLETNE, pełny schemat | `braki` zawierają `dowody.json` (W-1 poprawione) |
| inna-sesja | 1 | DECYZJA-POLITYKI | ODRZUCONE | `sesja: dowody == kontrakt…` |
| zly-scenariusz | 1 | DECYZJA-POLITYKI | ODRZUCONE | `scenariusz dowodow…` |
| brak-katalogu | 2 | NIEKOMPLETNE-PROCEDURA | brak | `brak katalogu dossier …/fail-SCEN-1` |
| launcher-blad-pelne | 2 | NIEKOMPLETNE-PROCEDURA | **AKCEPTACJA zachowana** | `uruchamiacz/sesja zakonczone kodem 1…`; konflikt: surowa akceptacja przy kodzie uruchamiacza ≠ 0 oraz kod procedury 2 ≠ 0 |
| decyzja-istnieje | 2 | NIEKOMPLETNE-PROCEDURA | narzędzie nie wywołane | `istniala przed decyzja`; podróbka nietknięta; oznaczona flagą |
| zla-sesja-kontraktu | 1 | BLOCKED przed krokiem 6 | brak | `kontrakt tozsamosci / awaryjny`; brak plików procedury |

### 5.2 Luki zamknięte (18/18 PASS)

| przypadek | mechanizm | wynik |
|---|---|---|
| dowody-znieksztalcone ×3 | ucięty `dowody.json` | NIEKOMPLETNE kod 2, pełny schemat, braki `dowody.json` |
| T-brak-stdout ×3 | mutant narzędzia: brak decyzji maszynowej na stdout | NIEKOMPLETNE-PROCEDURA 2; powód `IndexError`; stdout `NIECZYTELNA`; dossier AKCEPTACJA zachowane |
| T-stdout-znieksztalcony ×3 | zniekształcony JSON na stdout | NIEKOMPLETNE-PROCEDURA 2; powód `JSONDecodeError` |
| T-plik-znieksztalcony ×3 | zniekształcony JSON utrwalonej decyzji | NIEKOMPLETNE-PROCEDURA 2; powód `JSONDecodeError`; dossier `NIECZYTELNA` |
| T-kod-niezgodny ×3 | JSON NIEKOMPLETNE/2, kod procesu 0 | NIEKOMPLETNE-PROCEDURA 2; `KONTROLA NIESPELNIONA: stdout: decyzja == kod == kod procesu` |
| T-stdout-niezgodny-z-plikiem ×3 | stdout AKCEPTACJA/0 i kod procesu 0; plik NIEKOMPLETNE | NIEKOMPLETNE-PROCEDURA 2; `KONTROLA NIESPELNIONA: stdout == decyzja utrwalona w dossier` |

### 5.3 Regresje, które muszą zostać wykryte (12/12 WYKRYTO)

Kryterium wykrycia: oczekiwanie standardowego przypadku zawodzi.

| mechanizm | obserwacja |
|---|---|
| R-W1-oryginal (narzędzie `0953255`) × brak-dowodow | Kod decyzji 1 przy JSON NIEKOMPLETNE/null, Traceback. Procedura i tak kończy się bezpiecznie kodem 2, ale kontrakt decyzji jest niepoprawny. Wykryto. |
| R-dossier-v2 (mutant v3.2: `DOS="$SES"`) × pelne | Decyzja z niewłaściwego katalogu: NIEKOMPLETNE zamiast AKCEPTACJA. Katalog decyzji ≠ dossier adaptera. Wykryto. |
| R-akceptacja-po-bledzie-uruchamiacza (mutant v3.2 bez kontroli RS) × launcher-blad-pelne | Kod 0 przy kodzie uruchamiacza 1. Wykryto. |
| R-v2-historyczny (rzeczywisty v2 `ef680a3c…`) × pelne | Decyzja w `$SES`, kod 2 zamiast 0. Pierwotna wada ścieżki v2 wykryta. |

### 5.4 Kampania historyczna (zachowana, `wyniki-SYNTETYCZNE-kampania-1.json` = `655186ee…`)

- v2: 0/27
- v3: 12/27
- v3.1 przed korektą W-1: 24/27

## 6. Zachowanie warunków akceptacji

- Integracja, przypadek `pelne` (rzeczywisty układ artefaktów): FH1 **74**, FH4 **60**, FDMA **68** spełnionych warunków. To te same wartości co przed korektą.
- Funkcje oceny są bez zmian (diff dotyczy wyłącznie `wynik_decyzji`, `decyduj` i `main`).
- Wszystkie 51 dotychczasowych testów polityki przechodzi.
- `test_polityka_v6_nienaruszona` przechodzi.

## 7. Rozdział dowodów syntetycznych i natywnych

Na hoście `.brb-build/6s5a-fail` nie istniał ani przed, ani po kampanii. Katalogi sesji powstawały wyłącznie w tmpfs bwrap.

Oznaczenia `SYNTETYCZNE.txt` mają:
- każdy przebieg;
- każde dossier, co sprawdza `ocen`;
- każdy zestaw kontraktów syntetycznych;
- katalog kampanii.

Pozostałe gwarancje:
- migawka plików przygotowania przed i po: `6599cf23…` = `6599cf23…`;
- `git status` przed = po;
- procesy `qemu-system`: przed `[]`, po `[]`;
- znaczniki `QEMU-WYWOLANE`: 0.

Izolacja:
- `/` tylko do odczytu;
- `/dev/kvm` → `/dev/null`;
- **każdy** `/usr/bin/qemu-system-*` → strażnik zwracający kod 99;
- `--unshare-pid --unshare-net`;
- adapter uruchamiany z atrapą procesu QEMU i QMP.

`/proc/meminfo` w bwrap jest syntetyczny (MemAvailable 8 GiB). Bramka pamięci nie była przedmiotem testu.

## 8. Tożsamości: projekt po korekcie (`korekta-r/projekt/projekt.json` = `e1a18861…`, PASS)

**Manifest narzędzi PROJEKT** (`manifest-narzedzi.PROJEKT.json`, plik `f1523efe…`):
- 22 wpisy, sha256_json `6ba8eddb008426d92ddcd7e4b89dc655afdf8f0c79c76d7c4d10069c554ca6eb`;
- jedyna różnica względem zatwierdzonego (`c1de3f18…`): `awaryjne_6s5a.py` `81f66b8a…` → `2500b386f58e81d187010fb0a14a9191415b96b9e23f46c79d07f9262ce052ca`.

**Kontrakty tożsamości** odtworzone generatorem są **bajtowo identyczne** z zatwierdzonymi:

| scenariusz | SHA-256 |
|---|---|
| FH1 | `98ef3fb6…` |
| FDMA | `13aa32f4…` |
| FH4 | `f6f02a35…` |

Nie zależą od zmienionego narzędzia.

**Artefakty diagnostyczne** (pełne SHA-256 = `finalizacja-3.json`, bez przebudowy):

| | FH1 | FDMA | FH4 |
|---|---|---|---|
| ELF | `2d0329294659eacc29a1cb63a9f8a3a159754b1a7dd26bd4f6b4b0775297285a` | `780ebd4a9be7be22123840c8ec4115f04c0d9e6e573d8c20706578ebe2b94c02` | `ca300024e1de47db0ae60f2d88eb7cda9169b66042d54703ce58f8af0fc3f65d` |
| stripped | `28fdf213ad335df857e7dabd68763f6048fcd714c7ad71419216baf3d91354e0` | `2748138c39981b4addb87700a8b4c53a2f2c404cde1056a24b4f20f5982dd04a` | `bc86ca2a78bbd8eb403b79324f33464339bb01e516f6f5d1653f1b8f22650ba5` |
| ISO | `04e2361c989320e481269469b8ceb9c3c06cb7dfb759f94230e60d369cba149b` | `57cfa9c2d636be830dd2a626f1bac6341cd0f9ba1e0204a2829b8e8be6e9781c` | `b4d904196d5c6d658b0d16c5c13453a3638d9d0049518042f0d61efe07e98358` |
| układ | `49ce8670da53c0cc9d88360e85b1e12bbcd0178217f57b474aaeedd01fbc2c12` | `38543cf4d6f40ab55ffb2c6a1338a084b01baa71193405d094d2a8b508a914a2` | `6e05bbc4121334c26895eeee467c86a4c0561099734a81843e97fda0049d9e98` |
| instrumentacja | `8f5fe7daea239a6c27ad4f17bd7302e021fc4af1dc519bad51e90c4b24ee8102` | `a2fd39fc3552ab0871149f85d923a2dc9752abd27800e4dee6721f22b59128f9` | `3b8833e7f2c9fa46b30a8d2d51aa6b781b5edb18fbdeb8537f2b31cbc7119b68` |
| EFI | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` | (to samo) | (to samo) |

Kontrakty awaryjne i inwentarze oczekiwane **nie zostały wygenerowane**, bo wymagają commita narzędzi właściciela. Powstaną w osobnym kroku, w `kontrakty-<nowy HEAD[:7]>/`. Zmienią się w nich wpisy:
- `awaryjne_6s5a.py`;
- manifestu;
- kontraktu awaryjnego (inny `narzedzia_commit` i manifest);
- skryptu (`f05e95a5…`).

Ścieżki kontraktów zmienią się zgodnie z nowym katalogiem.

## 9. Zasoby

Wszystkie obciążenia szły przez `uruchom_obciazenie.py` z limitami MemoryHigh 768M, MemoryMax 1G i MemorySwapMax 0, sekwencyjnie.

| obciążenie | wynik | szczegóły |
|---|---|---|
| integracja-2 | OK | szczyt obciążenia 211 MiB, agent 416 MiB, swap 0, OOM 0, 119 s, min. MemAvailable hosta 4787 MiB |
| integracja-1 (NIEWAZNY) | OK | szczyt 351 MiB |

Testy, regresje i projekt zakończyły się kodem 0. Strażnik, systemd-oomd, swap i pamięć podręczna stron pozostały nietknięte.

MemAvailable hosta w trakcie prac: około 4788–5075 MiB. Natywny próg ≥ 4096 MiB pozostaje bez zmian. W poprzednim etapie MemAvailable spadało do około 4013 MiB, więc przed sesją natywną trzeba je ponownie zmierzyć.

## 10. Pozostałe blokady

1. **Commit narzędzi właściciela** (§11), potem osobny krok finalizacji:
   - świeże kontrakty awaryjne FH1, FDMA i FH4 przeciw nowemu HEAD;
   - manifest;
   - 3 inwentarze po 32 wpisy;
   - próby na sucho;
   - zatwierdzenie inwentarzy przez właściciela.
2. Preflight `sprawdz` F-H1 na kontraktach końcowych, potem jednorazowe `uruchom` (autoryzacja `fail-FH1-1` niewykorzystana).
3. MemAvailable ≥ 4096 MiB w chwili startu.
4. Wciąż otwarte:
   - F-DMA i F-H4 (osobne autoryzacje);
   - GPU G3/G5;
   - Multiboot2;
   - F-RA1;
   - W11 PARTIAL;
   - akceptacja produkcyjna;
   - ZT-12.
5. Znane ograniczenia, bez zmian:
   - nieczytelne zaufane wejścia CLI (kontrakt, układ, ELF) kończą się wyjątkiem i kodem 1. Preflight weryfikuje je przed QEMU, a v3.2 klasyfikuje taki przypadek jako NIEKOMPLETNE-PROCEDURA;
   - `assert` w adapterze (§3).

## 11. Pliki do commita (dokładny inwentarz)

Zmodyfikowane:

| plik | SHA-256 przed (`0953255`) | SHA-256 po |
|---|---|---|
| `narzedzia/brb/awaryjne_6s5a.py` | `81f66b8a7db4fc3d8bf93db2a5afb970b0ba2a3fda174c59b62ac322ada610d0` | `2500b386f58e81d187010fb0a14a9191415b96b9e23f46c79d07f9262ce052ca` |
| `testy/test_awaryjne_6s5a.py` | `c68e05362198ab6fd676b6be44211dea64e3d514f866cd03c5380bcf8c5025c9` | `e32172d9f445880f14c7a59dc90ab226e6dee4f9d52d63907075acd73cf6858e` |

Nowe:

| plik | SHA-256 |
|---|---|
| `testy/integracja_6s5a_fail_proc.py` | `fb1b248c6abcd6ede2627d75ab7443ae88607c66a9d391a9ae33b510ca656b19` |
| `testy/integracja_6s5a_fail_proc/adapter_bez_qemu.py` | `42d52e3b86895ff6b342094a36670fa704431bccf0a3c0f0a54d024d8a16b471` |
| `testy/integracja_6s5a_fail_proc/syntetyczne_dossier.py` | `4e17e70f3797749c459d52387ef94941c803528fa672a89e77327ab8a209cb7c` |
| `testy/integracja_6s5a_fail_proc/wewnatrz.sh` | `9eb7fb2611acaf20ef618a0231c55438208c3c0a0f33aba385fcc7d9b75ca8d4` |
| `testy/integracja_6s5a_fail_proc/stuby/git` | `41a22ea9926e583226a460fdd0405225c93668e8075bfcf877661c12876429fc` |
| `testy/integracja_6s5a_fail_proc/stuby/systemctl` | `b62b504e9d2bfe80a21654c84516ca71e4ab53d7e078fade235909e5407a123d` |
| `testy/integracja_6s5a_fail_proc/stuby/timeout` | `0a14d64b82f5839a4d70743ebf4f08aac483152fa96a6c57f7c263357ef5d2d3` |
| `testy/integracja_6s5a_fail_proc/stuby/straznik-qemu` | `489b46a041552093a4810ebeb58abd6c8280b71859aca1de17880c5cb6de24e4` |
| `testy/integracja_6s5a_fail_proc/stuby/qemu-system-x86_64` | `489b46a041552093a4810ebeb58abd6c8280b71859aca1de17880c5cb6de24e4` |
| `docs/brb/faza-6-s-5a-fail-proc-r.md` | ten raport |

Do manifestu narzędzi należy wyłącznie `awaryjne_6s5a.py` (22 wpisy, §8). Pozostałe pliki to testy i dokumentacja.

Poza Git (`.brb-build`):
- skrypt wykonania i jego wersje;
- kampanie syntetyczne;
- mutanty;
- projekt manifestu;
- dzienniki obciążeń.

Odtworzenie bez QEMU:

```
python3 -I testy/test_awaryjne_6s5a.py
python3 -I narzedzia/brb/uruchom_obciazenie.py --id ID --katalog .brb-build/6s5a-fail-proc-r/obciazenia \
  --memory-high 768M --memory-max 1G --swap-max 0 --limit 900 -- python3 -I testy/integracja_6s5a_fail_proc.py \
  .brb-build/6s5a-fail-prep/korekta-r/integracja-N --skrypt .brb-build/6s5a-fail-prep/natywne/preflight-i-sesja-f.sh \
  [--v2 .brb-build/6s5a-fail-prep/natywne/preflight-i-sesja-f.sh.v2] [--zmiany-dozwolone a:b]
```

Po commicie `--zmiany-dozwolone` jest zbędne, bo drzewo jest czyste. Uprząż wymaga lokalnych artefaktów diagnostycznych z `.brb-build` i `bwrap`.
