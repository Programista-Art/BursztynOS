# Decyzje właściciela i zakres etapu 5A

2 grudnia 2026. Właściciel zatwierdził ogólny kierunek [projektu architektury](polityki-trwale-projekt.md) i **wyłącznie implementację etapu 5A: wspólna tożsamość dokładnego obrazu BUR i inspekcja tylko do odczytu**. Akceptacja kierunku nie jest akceptacją wyniku implementacji, PKI wydawców ani trwałych polityk. Określenie „Bursztynowy System Tożsamości Aplikacji (BSTA)” pozostaje terminem roboczym; nie zmienia nazw modułów.

Historyczny [pakiet decyzji](decyzja-etap5/README.md), jego ZIP i [raport etapu 4](raport-etap4.md) zachowano bez edycji. Ich sformułowanie „oczekuje na zatwierdzenie” opisuje stan historyczny; aktualne decyzje są tutaj. Etap 4 pozostaje PARTIAL w zakresie dostępności przy rezerwacjach legacy.

| Decyzja | Zatwierdzony kierunek | Granica etapu 5A |
|---|---|---|
| D01 | Rozwój istniejących podpisów, tożsamości systemowej, loadera i PZB; BUR v1/v2 | Wspólny ImageId i inspekcja; bez drugiego weryfikatora. |
| D02 | Wersjonowane kanoniczne podpisane metadane Cebula, co do zasady | Serializacja, algorytmy, profile kluczy i kontrakt wymagają etapu 5B. |
| D03 | Stabilny wydawca różny od bieżącego klucza | Bez PKI, rotacji, odwołania i transferu produktu. |
| D04 | Przyszły tryb standardowy i jawnie wybierany zarządzany | Nie implementować ani nie aktywować nowych profili. Standard nie daje pełnej ciągłości przy nowym nieznanym hashu. |
| D05 | Zachowanie zakazów między uwierzytelnionymi aktualizacjami; brak automatycznego zwiększenia praw/roli | Bez implementacji aktualizacji lub trwałych zakazów. |
| D06 | Konserwatywna odmowa przy wymaganym autorytatywnym rozwiązaniu niejednoznacznego produktu | Bez nowych odmów startu na podstawie przyszłych reguł produktu. |
| D07 | Warunkowa analiza stałych chronionych slotów na BSP2 | Bez magazynu i zmiany formatu; wymagana osobna akceptacja kontraktu crash consistency w 5C. |
| D08 | Antyrollback offline i starsze jądra jako odrębne zadania | Bez TPM, kotwicy sprzętowej i twierdzenia o odporności offline. |
| D09 | Fail-closed recovery dla przyszłego trybu zarządzanego | Bez wdrażania recovery lub aktywacji managed. |
| D10 | Oddzielne wyniki trwałego zapisu, następnych startów i żywych domen | Bez trwałych mutacji, z zachowaniem legacy PARTIAL. |
| D11 | 256 rekordów jako profil przyszłego pilotażu pomiarowego | Bez alokacji rejestru/polityk; zmierzyć rzeczywisty sidecar i odpowiedź 5A. |
| D12 | Migracja na podstawie zweryfikowanej tożsamości | Bez migracji danych/identyfikatorów katalogów i własności. |
| D13 | Osobna akceptacja każdego etapu | Etapy 5B–5F wymagają osobnej zgody. |

Reguły obowiązujące w 5A: brak zmian nadawanych praw, pułapów PZB, ograniczeń runtime, wymogów podpisu i admission. Dodatkowy błąd SHA na ścieżce dotąd dopuszczanej jest jawnym stanem niedostępności inspekcji, a nie nową odmową uruchomienia. Zastane obowiązkowe sprawdzenia podpisu nadal odrzucają własne błędy. Identyfikacja dokładnych bajtów nie tworzy ProductId ani PublisherId; zwykły release podpis nie nadaje dodatkowej roli. Nie zmieniono istniejącej aktywacji single-instance; jej przyszła zgodność z produktem/wydaniem pozostaje zadaniem późniejszych etapów.

Wymagania chronionych podsystemów, GCC/G++ 13, pipeline Gemini, deweloperskiego ISO i zakazu integracji BRB nadal obowiązują. Nie zatwierdzono podniesienia limitów linkera ani domniemanej pojemności wspólnego obrazu BRB/Tarcza.
