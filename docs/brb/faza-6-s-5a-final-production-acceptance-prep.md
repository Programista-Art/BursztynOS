# Faza 6-S.5a: przygotowanie końcowej akceptacji produkcyjnej

Data: 2026-12-22. Gałąź `feature/bootloader`, HEAD = origin = `4963507380bf1ec6b3b7dfd5cae534bebefb52fd`.

**Wynik: gotowe do decyzji właściciela o jednej sesji KVM `fpa-prod-1`.** Jądro produkcyjne z bieżącego kodu zbudowano i sprawdzono offline. Nie zostało uruchomione, więc akceptacja produkcyjna **nie jest wykonana**.

## 1. Stan bazowy

| Kontrola | Wynik |
|---|---|
| gałąź, HEAD = origin (`git ls-remote`), czyste drzewo | zgodne |
| commit `4963507` | zawiera tylko raport z przeglądu zamknięcia |
| raport `748436390fa090dfa0fc728b4772819d5ade30b957dd1c0ff4a02edb3da93dcc` | zgodny |
| dowody historyczne | weryfikator zgodny, wynik identyczny z przeglądem zamknięcia; 207/207 wpisów dowodów G4 |
| wcześniejsze lokalne ISO deweloperskie | niezmienione |

## 2. Artefakt produkcyjny

Zbudowano go niezmienionym poleceniem `make iso-brb-live` w osobnym klonie commita `4963507`, z GCC 13.4.0, `-j1` i limitami 768 MiB / 1 GiB / swap 0. Dzięki klonowi historyczne artefakty nie zostały nadpisane.

| Artefakt w `.brb-build/6s5a-final-prod/artefakty/` | SHA-256 | Rozmiar |
|---|---|---|
| `jadro-prod-fpa.elf` | `4083ef3f18b189c05ba78be7d5357886532af9e760db9f5b85731f6ad72c9ac5` | 15 004 112 B |
| `jadro-prod-fpa.stripped` (jądro w ISO) | `e6f00d158a0d658afc5c57cd5ecad79643ab53d58098328731cd3001c891de1a` | 9 623 024 B |
| `brb-x64.efi` | `6aaf8dd214a3a6dce34638898ea0b9ddfcd974affbd951287f9a9a6fe9c2a736` | 171 008 B |
| `BursztynOS-BRB-Live-DEV.iso` | `3ca1e94111a230a76144d1fef3087fb8059562fb9ea1a862b0466834aad2c9fb` | 42 567 680 B |

**To nie jest certyfikacja wydania.** Jądro jest produkcyjne, ale ISO pochodzi z lokalnego przepływu deweloperskiego. Rygorystyczny audyt wydania nadal je odrzuca z powodu dwóch znanych znalezisk w ładunku GRUB instalatora. Kontroli wydania nie zmieniano ani nie osłabiano.

**Powtarzalność budowy.** Jądro ma inny skrót niż budowa z 18 grudnia (`41ed6514…`), choć kod wszystkich plików obiektowych jest identyczny. Różni się tylko kolejność plików mbedTLS przy łączeniu, bo `Makefile` używa nieposortowanego `$(wildcard …)`. Nie blokuje to akceptacji, ponieważ sesja jest związana ze skrótem. Ponowna budowa może jednak dać inny skrót.

## 3. Wyniki weryfikacji offline

| Kontrola | Wynik |
|---|---|
| wejścia budowy = pliki commita | 1969/1969 |
| jądro wypakowane z ISO = `stripped`; segmenty zgodne z ELF | PASS |
| walidator ISO BRB, tożsamość BRB EFI | PASS |
| instrumentacja, wstrzykiwanie błędów, haki testowe | 0 symboli, 0 napisów, brak makr testowych |
| słabe haki | 0 błędów |
| granica obrazu | PASS, koniec `0xdd6000`, margines 172 032 B |
| pula tablic stron | 8/8 na 10 496 bazach |
| W^X | 124/0 |
| kontrakt wejścia R1B | 201/0 |
| stos jądra | największa ramka 5536 B przy limicie 6144 B |
| regresje narzędzi sesji i audytora | 24/24, 57/0, 45/0, 99/0, 285/0 |
| testy metadanych wydania i ISO deweloperskiego | 16/16, 24/24 |

## 4. Proponowane kryteria akceptacji

Podstawą są [W-12], plan z `faza-6-s-5a-akceptacja-hostowa.md` §12 oraz przyjęta metoda BOOT-SAFE-NATIVE. Wszystkie kryteria muszą być spełnione.

| ID | Kryterium | Dowód |
|---|---|---|
| P1 | dokładnie ten artefakt, bez instrumentacji, aktywne KVM, ISO niezmienione po sesji | kontrakt, `sesja.json` |
| P2 | OVMF → BRB → jądro: 7 kamieni, każdy raz i we właściwej kolejności | COM1 |
| P3 | inicjalizacja PMM i VMM, publikacja HHDM | COM1 |
| P4 | `Pulpit gotowy` i `System operacyjny gotowy!` | COM1 |
| P5 | brak paniki, wyjątków, błędów krytycznych i awarii procesów, także przez 5 s po migawce; QEMU kończy się kodem 0 | COM1, `sesja.json` |
| P6 | WP, NXE, SMEP i SMAP włączone; liczniki zatrzymanych ramek i kwarantanna = 0; brak komunikatów retencji | rejestry, pamięć gościa, COM1 |
| P7 | kompletna migawka i niezależny audyt: PASS, 0 naruszeń, 0 braków, HHDM zgodne z niezależnym modelem, IST 14/14 | audyt offline |
| P8 | strażnik bez interwencji, bez OOM | uruchamiacz |

Wobec BOOT-SAFE-NATIVE jawnymi warunkami stały się awarie procesów, bity ochrony CPU i komunikaty retencji dodane w jądrze po tamtej sesji. Sesja z 11 grudnia spełnia wszystkie te kryteria.

**Czego sesja nie wykaże:**
- Profil ma standardowe VGA i kartę e1000, tak jak BOOT-SAFE-NATIVE. **Sterowniki VirtIO nie będą więc sprawdzone w jądrze produkcyjnym.** Ich dowodem pozostają testy hosta, F-DMA i sesje GPU.
- Migawka obejmuje jeden punkt po rozruchu. Punkty cyklu życia sprawdzono w V6 na jądrze diagnostycznym.
- CPUID gościa i wydajność jądra produkcyjnego nie są mierzone, choć plan z §12 je wymieniał. Dla jądra diagnostycznego zmierzono je w V6. Przegląd zamknięcia uznał wydajność za nieblokującą (A-09).
- Warunek spokoju migawki jest heurystyką, a nie dowodem transakcyjnym.

## 5. Propozycja kontraktu wykonania

Kontrakt: `.brb-build/6s5a-final-prod/kontrakt/KONTRAKT-WYKONANIA.json`
SHA-256: `fb72d6428d572aff126b094b1c3f25b1fe054800f629b2ab3de03de78fec12a5`

| Pole | Wartość |
|---|---|
| sesja | `fpa-prod-1`, 1 uruchomienie, 0 ponowień |
| repozytorium | źródła `4963507`; późniejszy HEAD może dodać tylko ten raport |
| host | jądro `7.0.0-48-generic`, Python 3.14.4, QEMU `1:10.2.1+ds-1ubuntu3.4` (`0d87c85c…`), OVMF `2025.11-3ubuntu7.4` (`0d362a7d…`) |
| gość | KVM, 2 GiB, 1 vCPU, bez sieci zewnętrznej, ISO tylko do odczytu |
| limity | 2816 MiB / 3 GiB / swap 256 MiB, CPU 300%, budżet QEMU 300 s, zewnętrznie 420 s |
| warunki startu | ≥ 4096 MiB wolnej pamięci, brak innego QEMU, zakres wywołującego < 60% `memory.high` |

QEMU i OVMF zaktualizowano 17 grudnia. To te same wersje, których użyto w przyjętych sesjach GPU.

| Plik | SHA-256 |
|---|---|
| `procedura/sesja.sh` | `b25c2153777253dbfa18178152c03ace1bbe916dfb923e3c361a74fb771a1018` |
| `procedura/akceptacja.py` | `7b4428e2603157d1373a48d30bd6ee955f5f3b38aa672c00764b6dcebf395778` |
| `kontrakt/kontrakt-fpa-prod-1.json` | `44a327cf1ff3bad6e4fd1dc55b807b4788456cf4766378e2ac0238c6ae0c2ee8` |
| `kontrakt/manifest-narzedzi.json` (24 narzędzia) | `51aadf2fb7befb17aee15d262994a78dc784151ce4424b98e859b4cef007f4b1` |
| `kontrakt/uklad-prod-fpa.json` | `38474765aaba0ab9a7357330070ec0e96bbf05fd2df6015cf6ffd8d082aea08a` |
| `inwentarz.sha256` (2821 wpisów) | `d5295d21fbf46d138064caa1e82ff37dc9ed306696e956102a0dcc35b11b22a8` |

**Nowe narzędzia ograniczono do minimum.** Adapter sesji, uruchamiacz, strażnik i audytor są bez zmian. Nowe są tylko skrypt procedury i skrypt decyzji w katalogu dowodów. W repozytorium nie zmieniono żadnego narzędzia.

**Kontrole offline:**
- Decyzja: 81/81. Pozytywny wzorzec z 11 grudnia przechodzi, a każda pojedyncza zmiana dowodu daje odmowę.
- Procedura na atrapie, bez QEMU: 22/22. Odmawia bez zgody, przy złej zgodzie, zmienionym pliku, innym hoście i drugim uruchomieniu.
- Rzeczywisty tryb `sprawdz`: PASS. Tryb `uruchom` bez zgody: odmowa.

Zgoda zużywa się tuż przed startem uruchamiacza, więc każda późniejsza porażka też ją zużywa. Wynik niekompletny nie jest akceptacją, a ponowienie wymaga nowej decyzji.

## 6. Wymagania autoryzacji

1. Właściciel commituje i pushuje ten raport. `HEAD` musi być równy `origin`, a drzewo czyste.
2. Właściciel autoryzuje sesję `fpa-prod-1` i samodzielnie tworzy zgodę:

```sh
printf '{"dokument":"ZGODA-WLASCICIELA","sesja":"fpa-prod-1","kontrakt_wykonania_sha256":"fb72d6428d572aff126b094b1c3f25b1fe054800f629b2ab3de03de78fec12a5","liczba_uruchomien":1,"ponowienia":0}\n' > .brb-build/6s5a-final-prod/ZGODA-WLASCICIELA.json
```

3. Następnie po jednym razie:

```sh
bash .brb-build/6s5a-final-prod/procedura/sesja.sh sprawdz
bash .brb-build/6s5a-final-prod/procedura/sesja.sh uruchom
bash .brb-build/6s5a-final-prod/procedura/sesja.sh akceptuj
```

Aktualizacja jądra hosta, QEMU, OVMF lub Pythona przed sesją unieważni kontrakt. Procedura odmówi wtedy startu, nie zużywając zgody.

## 7. Gotowość do integracji z `integracja/ustawienia-tarcza`

Porównano `4963507` z `1713c5b`; wspólny przodek to `ba62305` z 26 listopada. Gałęzie mają odpowiednio 63 i 14 własnych commitów. Obie zmieniły 17 tych samych plików, a próbne scalenie bez zmiany gałęzi wykazało **konflikty w 12 plikach (23 miejsca)**.

| Obszar | Pliki z konfliktem | Ocena |
|---|---|---|
| budowa | `Makefile` (7 miejsc), `.gitignore` | największy konflikt; druga gałąź nie ma bramki granicy obrazu |
| sterowniki | `virtio_gpu.cpp`, `virtio_blk.cpp` | GPU: obie strony poprawiły to samo pominięcie CREATE. Zachować wersję MODESET-R z kontrolą tożsamości |
| jądro | `psf.cpp`, `bws_nowoczesne.cpp`, `instalator.cpp`, `zasobnik_panele.h` | PSF: dwie równoważne poprawki stosu, wybrać jedną |
| programy, testy, narzędzia | `shell.cpp`, `urzadzenia.h`, `test_dzwieku_loader.cpp`, `verify_bsf_iso.py` | mały zakres |

**Główne ryzyka:**
1. **Granica obrazu jądra.** Zostało 172 032 B, a druga gałąź dodaje do jądra aplikację Tarcza i nowe moduły. Rozmiar po scaleniu jest nieznany. Przekroczenie granicy zatrzyma budowę.
2. **Loader scala się bez konfliktu, ale zmienia te same ścieżki.** Tarcza dodaje tożsamość i domeny procesu, a ta gałąź zmieniła zasady własności po błędach. Trzeba sprawdzić czyszczenie domen przy trwałej retencji. To samo dotyczy `kernel.cpp` i `grafika.cpp`.
3. **Stos jądra.** Zapas do limitu wynosi 608 B, więc audyt trzeba powtórzyć.
4. **Dowody nie przechodzą na scalony kod.** Będzie to nowe jądro i będzie wymagało własnej weryfikacji.

Numery wywołań systemowych nie kolidują: ta gałąź nie dodała nowych, a Tarcza używa 112–117.

## 8. Przebiegi nieważne i ograniczenia

- `fpa-budowa-1`: strażnik przerwał ją po 4 s z powodu pamięci podręcznej po klonowaniu. Dlatego procedura sprawdza ten zapas przed zużyciem zgody.
- `fpa-budowa-2`: kompilacja kompletna, ale pakowanie nie znalazło `mkfs.fat` w ścieżce. Ten sam przepływ dokończył je bez kompilacji.
- `fpa-regresje-1` (3 z 8 zestawów), `fpa-regresje-2` i `fpa-historia-1`: błędy moich wywołań, przed wykonaniem kontroli. Powtórzono je poprawnie. Pierwszy przebieg testu procedury zatrzymała nowa bramka pamięci.
- Błędne wywołanie historii zostawiło dwa nowe pliki uruchamiacza w `6s5a-gpu-g4-session-r2-execution/`. Przeniesiono je do katalogu tego etapu. Istniejące dowody są nienaruszone.
- Próbne scalenie zapisało w lokalnym `.git` obiekty bez odwołań. Gałęzie, indeks i drzewo są bez zmian.

## 9. Decyzje właściciela przyjęte w tym etapie

- W11 oraz pośrednie wywołania w przerwaniach pozostają PARTIAL.
- Multiboot2, f2–f4 i format kodów GPU w logu są odłożone.
- W-2 pozostaje otwarte jako osobne zadanie, a X6 bez zmian.
- Dwie tablice stron po G4 nie blokują zamknięcia.
- ZT-12 pozostaje otwarte do ukończenia 6-S.5b.

Żadna z tych decyzji nie zmienia PARTIAL ani UNKNOWN w PASS.

## 10. Status

Istotne blokady przygotowania: **brak**.

**READY FOR OWNER AUTHORIZATION FINAL PRODUCTION ACCEPTANCE 6-S.5a**

QEMU launches 0
KVM sessions 0
TCG sessions 0
Production acceptance NOT PERFORMED
Future native execution authorization NOT GRANTED

Fazy 6-S.5a i ZT-12 pozostają otwarte. Oczekiwanie na decyzję właściciela.
