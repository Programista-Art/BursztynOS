# Faza 6-S.5a-GPU-G4-SESSION-R2-VALIDATION: sesja natywna kvm-gpu-f1-r2

Data: 2026-12-22. Gałąź `feature/bootloader`, HEAD = origin = `2cf2a51f56f18776361db44886fecfbb10f64a2b`.

**Wykonanie: kod 0, 3/3 obserwacje.**
**Niezależna akceptacja offline: AKCEPTACJA-NATYWNA, kod 0, bez braków i odrzuceń.**
**Uruchomienia QEMU: 1 (KVM). Zgoda kvm-gpu-f1-r2: ZUŻYTA, sesji nie wolno powtórzyć.**

Wynik dotyczy wyłącznie scenariusza jawnej odmowy SET_SCANOUT (GPU-G4). Fazy 6-S.5a i ZT-12 pozostają otwarte.

## 1. Tożsamości

| Element | SHA-256 |
|---|---|
| kontrakt, postać kanoniczna | `b26ad4a8f2001aad9193c0551ae5d37496defd6379537dd9fd2fb62631373819` |
| inwentarz wykonania, 2041 wpisów | `d9387dfee77dbdc99ef2de14f70c5b114784c56701eccce1f0d440aebb15b53b` |
| manifest hosta | `ecf6ab4a573f99610cefcd52353aa6ea977f837279cec00af011f8aa0d46b4ea` |
| projekt kontraktu | `96be3580ed019cdfe223700adfea3e33056c162cfa1b38a72a0c57fb414b01d0` |
| ELF G4 | `f1f8d2c1aadd73ca7c2c396bca05722967d1c3ec5c9c32f313ab015852606283` |
| ISO G4 (przed sesją i po niej) | `9ccdb61562d4b4c68e1819a7c94d73e4b713883453e609b6311ed7176c79488b` |
| polityka G4 | `3f6946bd866be5a3aaac69ec417144b15a8196c1a9469fd2875b4017a6e0b7bd` |

Drzewo było czyste przed sesją i po akceptacji. `sprawdz` zwrócił kod 0. Procedura sprawdziła ponownie wszystkie wpisy inwentarza, bloby narzędzi, hosta, artefakty i zasoby.

## 2. Autoryzacja

| Dokument | SHA-256 | Stan |
|---|---|---|
| `ZATWIERDZENIE-KONTRAKTU.json` | `019d1d6fbe40a84090ae5922198655f3fd10950a431fcfa87d4562e0fcd70633` | utworzony przez właściciela o 18:09:04, treść dokładna |
| `ZGODA-WLASCICIELA.json` | `97138e5b2b14ed4ef83f287646494a6bb66f96795836146ce1f207c3bc7ac0d9` | utworzony przez właściciela o 18:09:37, treść dokładna |
| `ZUZYTA.json` | `33b1bda9e1619e1f9444dd35cf38cbd6335059405930f162a73d653433f43a5e` | utworzony przez procedurę o 18:12:01, 0 ponowień |

## 3. Wykonanie

- Każdy tryb (`sprawdz`, `uruchom`, `akceptuj`) wywołano jeden raz. `uruchom` trwał od 18:11:54 do 18:12:34.
- Procedura, uruchamiacz i adapter zakończyły się kodem 0. QEMU zakończył się kodem 0 po 24,16 s, powód: `ZAKONCZONO-PO-OBSERWACJACH`.
- Profil: virtio-vga, KVM, 2 GiB, 1 vCPU.
- Gość uruchomił jądro, wykrył VirtIO-GPU w trybie 1280×720 i zakończył scenariusz. W COM1 nie ma błędu scenariusza ani paniki.

## 4. Weryfikacja procesu

| Warunek | Wynik |
|---|---|
| exe | ZGODNY, ten sam plik co oczekiwany |
| cmdline | ZGODNY, 972 bajty |
| cgroup | ZGODNY, scope `brb-obc-kvm-gpu-f1-r2` |
| rodzic | ZGODNY, PID runnera |
| start | ZGODNY, ten sam przed odczytami i po nich |

Pierwszy odczyt wiersza poleceń żywego procesu QEMU był **pusty**. Drugi, po 1,4 ms, był kompletny (`oczekiwanie_exec`: GOTOWY, 2 próby). Mechanizm wykryty w SESSION-R2-PREP wystąpił więc na rzeczywistym QEMU, a ograniczone oczekiwanie było potrzebne. Potem wykonano jedną pełną ocenę pięciu warunków.

To wzmacnia wyjaśnienie odrzucenia kvm-gpu-f1, ale go nie dowodzi. Tamta sesja nie zapisała odczytów, dlatego jej przyczyna pozostaje **NIEZNANA**, a wynik NIEKOMPLETNE bez zmian.

## 5. Obserwacje G4

Oznaczenia: A to aktywny bufor 1280×720 (zasób 1), B to nowy bufor 1024×768 (zasób 2, 768 stron).

| Obserwacja | Stan | Wynik |
|---|---|---|
| G4-przed | PRZECHWYCONY | A wyświetlany, brak wstrzyknięcia, strony późniejszego B wolne |
| G4-odmowa | PRZECHWYCONY | urządzenie odrzuciło SET_SCANOUT dla B; A nadal aktywny; strony B nadal zajęte |
| G4-po | PRZECHWYCONY | DETACH i UNREF dla B potwierdzone, strony B zwolnione; A nadal aktywny |

Surowe dane, odczytane także poza procedurą akceptacji (`przeglad.py`):
- **Wstrzyknięcie:** dokładnie jedno; szerokość 1024 zmieniona na 1025 w żądaniu DMA.
- **Odpowiedź urządzenia:** bajty `05 12 00 00`, czyli `0x1205` (ERR_INVALID_PARAMETER), długość 24 bajty.
- **Kolejność zdarzeń:** CREATE, alokacja, ATTACH, odmowa, DETACH, UNREF, rozstrzygnięcie, zwolnienie.
- **Backing:** licznik zwolnionych 0 → 1; zatrzymanych i odmów 0.
- **Wolne ramki:** 502642 → 501872 → 502640. Wszystkie 768 stron B wróciło. Różnica dwóch ramek względem początku nie należy do B; prawdopodobnie to tablice stron pozostawione po mapowaniu, czego ta sesja osobno nie sprawdza.
- **Sterownik:** `has_error=0`, scanout, bufor i kursor A bez zmian we wszystkich oknach.

## 6. Niezależna akceptacja

- Osobny proces offline z zatwierdzoną polityką `POLITYKA_GPU_G4_6S5A_NATYWNA_v1`: **AKCEPTACJA-NATYWNA**, kod 0, natywna = true.
- 2745 spełnionych kontroli (244 różne opisy), 0 braków, 0 odrzuceń.
- `decyzja.json`: `a994b19b2f09fc2ad20553ae46eeaee218cbb4b2a76b5b36e0e3427368c01350`, identyczna z decyzją surową.
- Końcowy inwentarz przestrzeni sesji sprawdzono ponownie: zgodny.

## 7. Zasoby

| Pomiar | Sesja | Limit |
|---|---|---|
| pamięć, szczyt scope | 246,7 MiB | 2816M / 3G |
| swap, szczyt | 0 | 256M |
| MemAvailable przy zużyciu zgody | 4774 MiB | co najmniej 4096 MiB |
| MemAvailable, minimum w trakcie | 4581 MiB | – |
| czas QEMU | 24,16 s | 300 s |
| czas obciążenia | 31,5 s | 400 s |

Strażnik: OK, 0 alarmów, 0 zdarzeń OOM. Akceptacja: 7,9 s, szczyt 75 MiB. Szczyt scope nie musi obejmować całej pamięci gościa (2 GiB przydzielane na żądanie), więc nie jest miarą pełnego obciążenia.

## 8. Dowody historyczne

Kontrola przed sesją i po niej dała identyczne wyniki. Zgodne są inwentarze SESSION-R2-PREP (25874), PROCESS-R (16644), kvm-gpu-f1 (112 i 2041), finalizacji kvm-gpu-f1 (1538), G4-PREP (400), G4-ADAPTER (14593), G4-NATIVE-PREP (20386), kvm-gpu-2 (301) oraz finalizacji r2 (5585). Starsze wersje narzędzi porównano z blobami Git.

Decyzje kvm-gpu-1 (ODRZUCONE), kvm-gpu-2 (AKCEPTACJA-NATYWNA) i kvm-gpu-f1 (NIEKOMPLETNE) oraz ich znaczniki zużycia są bez zmian.

## 9. Ograniczenia

- Potwierdzono jedną sesję i jedną kontrolowaną odmowę (szerokość 1025 zamiast 1024). Nie obejmuje to f2, f3, f4, innych kodów błędu, braku odpowiedzi ani współbieżności.
- Środowisko to QEMU 10.2.1 z virtio-vga i KVM. Wynik nie dotyczy fizycznego sprzętu ani IOMMU.
- Obserwacje opisują trzy okna zatrzymania, a nie stan pomiędzy nimi.
- Drobna wada logu, poza zakresem etapu: jądro wypisuje `type=0x4613 (oczekiwano=0x4352)`, choć są to wartości dziesiętne z przedrostkiem `0x` (poprawnie `0x1205` i `0x1100`). Nie wpływa na wynik; źródeł nie zmieniano.

## 10. Proponowany commit

Jeden plik: `docs/brb/faza-6-s-5a-gpu-g4-session-r2-natywna.md` (ten raport). Jego SHA-256 jest podany w przekazaniu.

Dowody lokalne: `.brb-build/kvm-gpu-f1-r2/` i `.brb-build/6s5a-gpu-g4-session-r2-execution/`. Inwentarz `.brb-build/6s5a-gpu-g4-session-r2-execution/inwentarz-dowodow-kvm-gpu-f1-r2.sha256`: 207 wpisów, SHA-256 `023c83cebda511864f262dd4f4f049de108b0b44d37e679492046893e4badc9c`.

## 11. Status

QEMU launches 1
KVM sessions 1
TCG sessions 0
Native acceptance AKCEPTACJA-NATYWNA (kvm-gpu-f1-r2, scenariusz GPU-G4)
Future native execution authorization NOT GRANTED

Źródła produkcyjne, artefakty, polityki, kontrole procesu i wymagania autoryzacji bez zmian. Fazy 6-S.5a i ZT-12 otwarte. f2, f3 i f4 niewykonane. 6-S.5b nierozpoczęta. Oczekiwanie na decyzję właściciela.
