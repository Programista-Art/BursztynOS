# Faza 6-S.5a-KVM3-V6-NATIVE — jedna autoryzowana sesja diagnostyczna: **BLOCKED przed uruchomieniem QEMU**

Data: 2026-12-11. Gałąź `feature/bootloader`. Dowody: `.brb-build/6s5a-kvm3-v6-native/`.

> ONE AUTHORIZED SESSION IS NOT AUTHORIZATION TO RETRY · SYNTHETIC PASS IS NOT NATIVE PASS · CAPTURE COMPLETE IS NOT
> AUDIT PASS · MISSING EVIDENCE IS NOT ZERO

**Wynik: BLOCKED.** Ograniczony preflight integracji formatu 5 wykrył istotną lukę w zacommitowanym łańcuchu akceptacji:
nakładające się przydziały obu buforów diagnostycznych **nie są odrzucane** (§4, D1). Zgodnie z dyrektywą zatrzymałem się
przed QEMU. Narzędzi nie poprawiałem, tożsamości artefaktów nie generowałem ponownie.

- **Liczba sesji natywnych: 0.** QEMU nie zostało uruchomione.
- **Autoryzacja jednej sesji `kvm-3-v6` nie została zużyta**: odrzucenie w preflighcie, przed startem QEMU.

## 1. Kontrole bazowe

| Kontrola | Wynik |
|---|---|
| HEAD = origin/feature/bootloader | `fbae5c07f6d39c49ce98ca881327d24dafc37cee`; drzewo czyste |
| Commit źródła produkcyjnego | `48f0f8d114ad8d83c3ef358d864937f36e7d2111` (rodzic HEAD) |
| **Commit narzędzi V6** | **`fbae5c07f6d39c49ce98ca881327d24dafc37cee`** („przygotowanie diagnostyki KVM-3 v6 i jawne wyniki PMM”); oba commity są rozróżniane |
| ELF produkcyjny `ceb878b3…`, ELF diag `8a52bae5…`, stripped `cce162cc…`, ISO `6f75548c…`, EFI `6aaf8dd2…`, plik układu `8de00e68…`, manifest instrumentacji `d4b29a7a…` | wszystkie **OK** (`oczekiwane.sha256`) |
| Kanoniczna tożsamość układu (`uklad_sha256`) | `59b9bae9558019fc76a91e9f909c161d0724dd3bf8f110b31c07e73ebe0e21ad` — zgodna |
| Manifest narzędzi (19 wpisów) z zacommitowanych plików | `ed350678fc04e9e9233981278f4f77768f74a6b8b3d33329f04581fb52629994` — zgodny z oczekiwanym i z kontraktem-1; każdy wpis zgodny z `git show HEAD:` (0 niezgodności) |

Artefaktu diagnostycznego nie przebudowywano ani nie modyfikowano. Dowody historyczne, w tym `kontrakt-1`, pozostają
nienaruszone.

## 2. Rozbieżność liczby urządzeń VirtIO — rozstrzygnięcie

- `g_virtio_devices` = 11 904 B, `sizeof(VirtioPciDevice)` = 744 B. Tablica ma więc **16 wpisów**.
- Zdanie w §9 raportu V6-R („`g_virtio_devices` (4 × 744 B)”) to **wyłącznie błąd dokumentacji**.
- Dekoder `stan_v6_6s5a.virtio` wyprowadza pojemność z rozmiaru symbolu (`len // vd_rozmiar`). Nie ma stałej 4.
  Odrzuca licznik większy od pojemności.
- Test I3h potwierdza dekodowanie 6 urządzeń z wpisem o indeksie **5** (zaparkowane deskryptory, stan terminalny).
- Test „licznik 17 > 16” daje odrzucenie, a „rozmiar nie jest wielokrotnością 744” również odrzucenie.
- `g_gpu_drivers` jest interpretowane osobno jako 4 × 816 B (I2, I3i).

Raport V6-R jest zacommitowany i nie był przeze mnie zmieniany. Korekta jest zapisana tutaj.

## 3. Test integracyjny formatu 5 (SYNTETYCZNY — nie jest dowodem natywnym)

Skrypt `preflight/integracja_f5.py` (lokalny dla dowodów, tylko do odczytu wobec narzędzi) używa:
- wyłącznie **zacommitowanych** narzędzi `narzedzia/brb` (nie kopii w `diag-src`);
- **rzeczywistego układu V6**: sekcja diag formatu 5 z deskryptorem obrazu oraz `stan_v6` z rozmiarami symboli ELF i
  polami DWARF. Adresy symboli `stan_v6` i obrazu przeniesiono na wolne adresy fikstury, bo kolidowały z blokami świata
  fikstury. Rozmiary i przesunięcia pól są bez zmian.

Ścieżka testu:
1. świat fikstury z magazynem 80 stron i obrazem 128 stron przydzielonymi w PMM;
2. **adapter sesji** (`Przechwytywanie`, atrapa QMP) dla K0 i K1 z kontraktem v2;
3. prawdziwy zapis i odczyt migawki;
4. **CLI** `audyt_offline_6s5a.py` (natywny, z kontraktem), `atrybucja_tablic_6s5a.py` i `stan_v6_6s5a.py`.

Fikstura nie modeluje GDT, TSS ani IDT, więc inspekcja IST daje FAIL w każdej fiksturze. Ten komponent nie zmienił się od
V5 i ma własne testy. Decyzja syntetyczna wymaga więc audytu ramek i migawki PASS, zgodnej tożsamości i braku braków; IST
jest wyłączone jawnie. Natywnie wymagany byłby pełny werdykt akceptacji razem z IST.

Wynik końcowy (`preflight/rob-4/wyniki.json`, obciążenie `v6n-integracja-4`, szczyt 160 MiB): **29 OK / 2 FAIL**.

| Przypadek | Wynik | Kto odrzuca |
|---|---|---|
| Ścieżka pozytywna: 2 punkty przechwycone (KOMPLETNE), 4 obszary formatu 5 kompletne i wymagane, audyt PASS, atrybucja WYJAŚNIONE (pary 2+10 / 6+11, `zwolnienia_v5`), stan ZDEKODOWANE, obraz 128 stron zweryfikowany, 208 różnych ramek | **AKCEPTACJA-SYNTETYCZNA** | — |
| Brak `stan-v6` (odczyt nieudany) | odrzucone (NIEKOMPLETNE) | adapter / migawka |
| Brak `diag-obraz` (odczyt nieudany) | odrzucone | adapter / migawka |
| Obcięte dane stanu / zły rozmiar tablicy VirtIO | odrzucone | `stan_v6` |
| Licznik urządzeń VirtIO 17 > 16 | odrzucone | `stan_v6` |
| Strona obrazu wolna w PMM | odrzucone | `stan_v6` |
| Strona magazynu wolna w PMM | odrzucone | atrybucja |
| Strona obrazu dostępna z Ring 3 / bez NX | odrzucone | audytor ramek |
| Strona obrazu tylko do odczytu / na innej ramce | odrzucone | audytor i `stan_v6` |
| Niepoprawna para wyniku (2→11; ZWOLNIONA dla adresu 0) | odrzucone | atrybucja |
| Przepełniona epoka (8200 > 8192, odrzucone 8) | odrzucone | atrybucja |
| Brak obowiązkowego dowodu (audyt punktu, atrybucja, dekoder punktu) | odrzucone | funkcja decyzji preflightu |
| **Nakładające się przydziały diagnostyczne** (obraz zaczyna się w 40. stronie magazynu) | **ZAAKCEPTOWANE — FAIL** | **żaden etap** |
| **Wyzerowany `stan-v6`** (`pmm_zainicjalizowany = 0`, `direct_map_aktywny = 0`, liczniki 0) | **ZAAKCEPTOWANE — FAIL** | **żaden etap** |

Unieważnione i częściowe przebiegi są zachowane:
- `rob-1.NIEWAZNY.txt`: decyzja wymagała kodu 0 przy braku modelu IST;
- `rob-2.CZESCIOWY.txt`: zła konstrukcja przypadku „brak `stan-v6`”, bo atrapa zwraca zera; funkcja decyzji nie wymagała
  kompletu wyników;
- `rob-3.CZESCIOWY.txt`: przypadek przepełnienia odrzucony z niewłaściwego powodu.

Wynik nakładania był identyczny we wszystkich miarodajnych przebiegach (rob-2, rob-3, rob-4).

## 4. Wady narzędzi (powód BLOCKED)

**D1 (istotna) — brak kontroli rozłączności buforów diagnostycznych.**
- Dyrektywa wymaga 208 różnych ramek bez nakładania i odrzucenia nakładających się przydziałów.
- Zacommitowane narzędzia sprawdzają każdy bufor **osobno**:
  - magazyn: atrybucja (translacja, uprawnienia, PMM);
  - obraz: `stan_v6.kontrola_obrazu`.

  Nigdzie nie porównują zakresów obu buforów. Audytor ramek nie przypisuje własności ramkom widocznym wyłącznie przez
  HHDM.
- Przydział obrazu wewnątrz magazynu przechodzi więc przez adapter, audyt, atrybucję i dekoder bez odrzucenia.
- Natywnie taka sytuacja oznaczałaby podwójny przydział PMM. Mogłaby zostać wykryta pośrednio (nadpisane rekordy
  zdarzeń), ale nie jest to gwarantowane.

**D2 — dekoder stanu nie ma kryteriów akceptacji semantycznej.**
- `stan_v6_6s5a.py` zwraca ZDEKODOWANE dla stanu z `pmm_zainicjalizowany = 0` i `direct_map_aktywny = 0`. Taki stan jest
  sprzeczny z migawką, której audyt opiera się na opublikowanym HHDM.
- Dekoder sprawdza strukturę, czyli długości, bool, pojemności, spójność liczników rekordów i obraz. Nie sprawdza
  wymaganych niezmienników punktu kontrolnego.
- Dyrektywa wymaga, żeby kontrole stanu V6 były częścią decyzji akceptacji, a nie informacyjnym JSON-em.

**D3 (proceduralna) — dekoder stanu poza listą audytów adaptera.**
- `Przechwytywanie.audyty_odroczone` generuje tylko polecenia `audyt_offline_6s5a.py` i `atrybucja_tablic_6s5a.py`.
- `stan_v6_6s5a.py` pojawia się wyłącznie w §14 raportu V6-R, jako krok ręczny.
- Końcowa decyzja akceptacji nie jest skodyfikowana w zacommitowanych narzędziach.

## 5. Proponowana naprawa (wymaga osobnej autoryzacji właściciela; NIE wykonano)

1. W zacommitowanym narzędziu, na przykład `stan_v6_6s5a.py`, dodać **rozłączność**: zakres obrazu (z `diag-obraz`)
   kontra zakres magazynu (z deskryptora `diag-zdarzenia`). Nakładanie albo suma różnych ramek ≠ 208 ma oznaczać
   NIEKOMPLETNE / FAIL.
2. Dodać kryteria punktu kontrolnego: `pmm_zainicjalizowany == 1` i `direct_map_aktywny == 1`. Odstępstwo ma oznaczać
   FAIL, nie informację.
3. Skodyfikować decyzję: `audyty_odroczone` adaptera ma też generować `stan_v6_6s5a.py` dla każdej migawki. Dodać
   narzędzie albo funkcję decyzji końcowej, która wymaga kompletu: audyt (kod 0), atrybucja 0 (albo CELOWO_NIEZBIERANA dla
   K5→K6), stan 0, dla wszystkich 12 punktów i 11 przedziałów.
4. Dodać testy hosta dla D1–D3 oraz mutanty. Powtórzyć ten preflight z oczekiwaniem 31/31.
5. Właściciel commituje narzędzia. Potem nowy `kontrakt-2` (manifest się zmieni), preflight wykonawczy i dopiero wtedy
   jedna sesja `kvm-3-v6`.

Artefakt diagnostyczny (ELF, ISO, układ) **nie wymaga** zmiany: wady dotyczą wyłącznie narzędzi hosta.

## 6. Kroki niewykonane z powodu BLOCKED

- świeży `kontrakt-2` i próba na sucho;
- preflight wykonawczy fail-closed: KVM, QEMU, MemAvailable, strażnik, katalog sesji;
- sesja natywna, 12 punktów, audyty offline, 11 atrybucji;
- pomiar wolumenu zdarzeń, model 4 + k, SHM F1/F2, IST, IRQ-OFF i wydajność.

`.brb-build/6s5a-kvm3/sesja-v6` nie istnieje. Pięć sesji ścieżek awaryjnych i scenariusz GPU G0–G5 nie są wykonywane.
Uwaga do przyszłego planu GPU: należy rozróżnić zwykłe udane wycofanie od wstrzykniętego odrzucenia SET_SCANOUT.

## 7. Zasoby

Wszystko przez uruchamiacz (768M/1G/swap 0), sekwencyjnie. Przebiegi integracji `v6n-integracja-1…4`: szczyt
≤ 160 MiB, min MemAvailable ≈ 4560 MiB, swap 0.

## 8. Inwentarz zmian

Źródła produkcyjne i zacommitowane narzędzia: **bez zmian**. Bez commitu.

| Plik | Stan |
|---|---|
| `docs/brb/faza-6-s-5a-akceptacja-natywna-kvm3-v6.md` | nowy (ten raport) |
| `.brb-build/6s5a-kvm3-v6-native/` (`baza.txt`, `oczekiwane.sha256`, `preflight/integracja_f5.py`, `preflight/rob-1…4`, `preflight/manifest-narzedzi-head.json`, `obciazenia/`) | nowe dowody (nieśledzone) |

## 9. Ograniczenia

- Test integracyjny jest syntetyczny. Nie modeluje IST, a adresy symboli `stan_v6` są przeniesione.
- Żaden wynik tej fazy nie jest dowodem natywnym.
- Fazy 6-S.5a i ZT-12 nie są zamykane.

**Prośba do właściciela:** decyzja w sprawie D1–D3 oraz ewentualna autoryzacja ograniczonej poprawki narzędzi hosta (§5).
Autoryzacja jednej sesji `kvm-3-v6` pozostaje niezużyta. Po poprawce, commicie i ponownym preflighcie ta sama autoryzacja
może zostać użyta, jeśli właściciel to potwierdzi.
