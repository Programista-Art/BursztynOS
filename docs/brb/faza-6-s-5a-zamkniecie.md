# Faza 6-S.5a: zamknięcie

**Status: Faza 6-S.5a jest formalnie ZAMKNIĘTA w zatwierdzonym zakresie.**

Decyzję podjął właściciel projektu w zadaniu BURSZTYN-BRB-INTEGRATION (2026-12-22). Ten dokument tylko ją zapisuje. Nie zmienia żadnego wcześniejszego raportu ani dowodu.

## 1. Podstawa: końcowa akceptacja produkcyjna

| Pozycja | Wartość |
|---|---|
| Sesja | `fpa-prod-1` (jedna, wykonana raz, bez ponowień) |
| Profil | `AKCEPTACJA-PRODUKCYJNA` |
| Wynik | 57/57 kontroli |
| Kryteria | P1–P8: PASS |
| Raport | [faza-6-s-5a-final-production-acceptance.md](faza-6-s-5a-final-production-acceptance.md), commit `6466d41` |
| Decyzja właściciela | przyjęta |

Pełne skróty artefaktów i dowodów są w raporcie akceptacji. Pozostałe warunki zamknięcia opisuje [przegląd zamknięcia](faza-6-s-5a-closure-review.md). Jego jedyną blokadą była B-1, czyli brak tej akceptacji.

## 2. Przyjęty zakres

Zakres to praca BRB na gałęzi `feature/bootloader` do commita `6466d41`, zbadana natywnie w QEMU/KVM z OVMF:

- natywny rozruch UEFI przez BRB i obraz BRB Live;
- niezmienniki własności PMM/VMM, HHDM, W^X i granica obrazu jądra;
- własność zasobów loadera i retencja terminalna w planiście;
- bezpieczeństwo VirtIO-GPU i tożsamość zasobu przy zmianie trybu;
- kontrole bezpiecznego startu.

Akceptacja dotyczy jądra z tamtego commita. **Nie przechodzi na jądro scalone** z Tarczą i Ustawieniami, które wymaga osobnej walidacji natywnej. Zob. [integracja-ustawienia-tarcza-brb.md](integracja-ustawienia-tarcza-brb.md).

## 3. Zachowane ograniczenia

Zamknięcie fazy nie zmienia żadnego z tych wyników na PASS.

| Pozycja | Status |
|---|---|
| W11 | PARTIAL |
| Pośrednie wywołania w przerwaniach wpływające na SHM | PARTIAL |
| W-2 (zwalnianie niezmapowanych ramek przez `void ZwolnijRamke`) | OTWARTE |
| Ograniczenia X6 | bez zmian |
| Walidacja zgodności Multiboot2 | odłożona |
| Scenariusze GPU f2–f4 | opcjonalne, odłożone |
| Sprzęt fizyczny i IOMMU | poza zakresem |

## 4. Status faz i zagrożeń

- Faza 6-S.5a: **ZAMKNIĘTA**
- ZT-12: **OTWARTE**
- Faza 6-S.5b: **NIEROZPOCZĘTA**

ZT-12 wymaga licznika mapowań i testów z Fazy 6-S.5b, więc zamknięcie 6-S.5a go nie zamyka.
