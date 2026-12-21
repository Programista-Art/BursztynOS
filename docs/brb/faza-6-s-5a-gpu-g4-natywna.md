# Faza 6-S.5a-GPU-G4-NATIVE-EXECUTION — sesja natywna kvm-gpu-f1

Data: 2026-12-21. Gałąź `feature/bootloader`. HEAD = origin = `7b3735a8f9c26a3ec8499da62339d1e831c75a49`.

**Werdykt wykonania: kod 2 (`BLAD-TRANSPORTU-LUB-BUDZETU`).**
**Werdykt akceptacji (oficjalny, zatwierdzona procedura i polityka `POLITYKA_GPU_G4_6S5A_NATYWNA_v1`): NIEKOMPLETNE, kod 2, natywna = false.**
**QEMU launches: 1** (KVM).
**Obserwacje: 0/3.**
**Autoryzacja kvm-gpu-f1: ZUŻYTA. Sesji nie wolno powtórzyć.**

Odmowa SET_SCANOUT, własność i zwolnienie backingu oraz spójność bitmapy PMM nie zostały zweryfikowane natywnie. Fazy 6-S.5a i ZT-12 pozostają otwarte. Sesje f2, f3 i f4 nie były wykonywane. 6-S.5b nie została rozpoczęta.

---

## 1. Weryfikacja przed wykonaniem

Wszystkie kontrole przeszły 2026-12-21, w godzinach 10:39–10:40.

| Kontrola | Wynik |
|---|---|
| Tożsamość repozytorium | gałąź `feature/bootloader`, HEAD = origin = `7b3735a8…`, czyste drzewo |
| Kontrakt końcowy | kanoniczny SHA-256 `894f7de8d6e693722429bda744c4cf5e3a4d8dd729b2fa9cca492c9fa73842f4` (plik `kontrakt.json` `3aa76b9e…`), ZATWIERDZONY, polityka `POLITYKA_GPU_G4_6S5A_NATYWNA_v1`, adapter `gpu-g4-adapter-1`, `narzedzia_commit` = HEAD |
| Inwentarz wykonania | `2c5696298d7a21a9f7f000498412f1f7547526a12709fe99444f78e14a25de51`, 2041 wpisów, wiąże ten kontrakt i sesję |
| Decyzja 1 właściciela | `ZATWIERDZENIE-KONTRAKTU.json` `5929e679…`: „ZATWIERDZAM KONTRAKT I INWENTARZ”, skróty kontraktu i inwentarza zgodne |
| Decyzja 2 właściciela | `ZGODA-WLASCICIELA.json` `25616b7d…`: „AUTORYZUJE JEDNA SESJE”, skróty zgodne |
| Brak wcześniejszego zużycia | przestrzeń `.brb-build/kvm-gpu-f1/` zawierała wyłącznie `procedura/` (brak `ZUZYTA.json`, `sesja`, `obciazenia`, `wyniki`) |
| Preflight właściciela `sprawdz` | kod 0: „Kontrakt i inwentarz zgodne.” Procedura sprawdziła ponownie wszystkie 2041 skróty, blob każdego narzędzia w commicie, host (pliki, mapowania, pakiety, interpreter, `.pth`), moduł GPU QEMU (`DMA.SHA_MODULU`), program QEMU `0d87c85c…`, projekt ADAPTER-R2 `a17c1e19…`, artefakty G4, profil argv i zasoby |
| Historia i referencje | `historia.py` z finalizacji przez uruchamiacz: wynik bajtowo identyczny z finalizacją (`a69972938da0cbf77e6375f546f60106427eb8649f9c89e587919a0c951b2f05`). Obejmuje inwentarze historyczne, GPU1-R ISO, odzyskane referencje EFI, kvm-gpu-2, PREP, ADAPTER i NATIVE-PREP |
| Zasoby | MemAvailable ≈ 5205 MiB (≥ 4096), brak aktywnego QEMU, `/dev/kvm` dostępne |
| Uruchamiacz i strażnik | próba `g4-f1-przed-2` z limitami sesji: rzeczywista scope `brb-obc-g4-f1-przed-2.scope`, `memory.high 2952790016`, `memory.max 3221225472`, `memory.swap.max 268435456`, `cpu.max 300000 100000`; strażnik OK, 0 alarmów, bez QEMU |

W `.brb-build/6s5a-gpu-g4-native-execution/` istniały już pliki wcześniejszej weryfikacji z 09:11: `przed.json` ZGODNY, `sprawdz.log`, `historia-przed.log` i próba `g4-f1-przed`. Pozostały nietknięte. Powyższe kontrole powtórzono pod nowymi nazwami: `sprawdz-2.log`, `g4-f1-historia-przed-2.*`, `g4-f1-przed-2.*` i `proba-nadzoru-2.log`.

## 2. Wykonanie

Jedno wywołanie zatwierdzonej procedury:

```
/usr/bin/python3 -I -B narzedzia/brb/procedura_gpu_g4_native_6s5a.py uruchom
```

- Start o 10:40:42. `ZUZYTA.json` (`f12578339bd59a1ae99131c15037260aeda772dc58a660389586e598ac6fcda0`) utworzono o 10:40:48, przed uruchamiaczem: nonce `cad75ba7d459ca7c54e14477da6602ce`, MemAvailable 5188 MiB, 0 ponowień. Wiąże skróty kontraktu, inwentarza i obu decyzji.
- Uruchamiacz z limitami 2816M / 3G / swap 256M / CPU 300% / 400 s, zewnętrzny `timeout 420`, `--qemu`.
- Brama sprawdziła żywy nadzór, rzeczywiste limity scope i ponownie cały kontrakt (`start.json`).
- QEMU uruchomiono raz, z profilem `-vga none -device virtio-vga,disable-legacy=on,id=gpu0`, `-accel kvm -m 2G -smp 1` i zatwierdzonym ISO G4 `9ccdb615…`.
- Koniec o 10:41:12. Kod procedury, uruchamiacza i adaptera: **2**.

### 2.1 Przebieg i przerwanie

Według `sesja/dowody.json`:
- `koniec.powod`: `BLAD-TRANSPORTU-LUB-BUDZETU`;
- `blad`: „Niezgodny rzeczywisty proces QEMU”;
- `qemu_kod`: −9;
- `czas_s`: 15,02;
- ISO po sesji bez zmian (`iso_po` == skrót kontraktu).

Komunikat pochodzi wyłącznie z `Host.proces` (`narzedzia/brb/procedura_gpu_g4_native_6s5a.py:225-230`). Metoda wykonuje się natychmiast po `subprocess.Popen` i sprawdza łącznie trzy warunki:
- `/proc/PID/exe` == `/usr/bin/qemu-system-x86_64`;
- `/proc/PID/cmdline` == dokładny argv;
- cgroup procesu == scope runnera.

Wyjątek padł przed zapisem `proces.json` i przed połączeniem QMP: plik `qmp.jsonl` jest pusty, `qemu.log` też. Blok `finally` odczekał 15 s na zakończenie procesu i zabił QEMU (SIGKILL). Brak ponowień.

Według COM1 (`com1.log` == `serial.raw`, 23000 B, 236 linii) gość w tym czasie:
- przeszedł BRB: GOP tryb 9 1280x720, FB `0x80000000`, ExitBootServices, `[BRB] 4C skok:`;
- wszedł do jądra: `[WEJSCIE64]`, `[ROZRUCH] Wejscie natywne 64-bit: kontrakt przyjety.`;
- zainicjował VirtIO-GPU (BDF 00:02.0, framebuffer 1280x720, `SETSCANOUT 1280x720 result=OK`);
- rozpoczął scenariusz `GPU-G4` i otworzył okno `PUNKT G4-przed OKNO ms=4000`.

Dalszych linii nie ma: host nie zatrzymał maszyny i nie zebrał obserwacji.

### 2.2 Przyczyna — ustalona częściowo

Zapis dossier nie wskazuje, który z trzech warunków `Host.proces` zawiódł. Procedura łączy je w jednym `wymagaj` i nie zapisuje odczytanych wartości. Ten warunek natywny nie był wcześniej wykonywany na rzeczywistym procesie: uprząż testowa podmienia `start_qemu`, `proces` i `proces_zgodny` (`testy/test_6s5a_gpu_g4_native*.py`).

Diagnoza offline (`diagnoza/diagnoza_proces.py`, przez uruchamiacz, bez QEMU) powtórzyła ten sam sposób startu na `/usr/bin/sleep`:
- Python 3.14.4 i `subprocess.Popen` zwracają sterowanie po `exec`;
- `cmdline` i cgroup potomka są zgodne od razu po starcie;
- `exe` różni się wyłącznie dlatego, że `/usr/bin/sleep` jest dowiązaniem do coreutils. `/usr/bin/qemu-system-x86_64` jest zwykłym plikiem.

Statyczne przeszukanie programu QEMU nie wykazało mechanizmu przepisywania argv. Import `prctl` istnieje, ale opcja `-name process=` nie była użyta.

**Rozstrzygnięcie wymagałoby uruchomienia QEMU, czego dyrektywa zabrania. Przyczyna pozostaje nieustalona.** To wada narzędzia w gałęzi natywnej procedury, a nie zachowanie urządzenia ani gościa. Każda przyszła sesja tą procedurą jest narażona na tę samą blokadę.

## 3. Akceptacja offline

Jedno wywołanie, po spełnieniu warunków przestrzeni (`procedura`, `ZUZYTA.json`, `sesja`, `obciazenia`):

```
/usr/bin/python3 -I -B narzedzia/brb/procedura_gpu_g4_native_6s5a.py akceptuj
```

Ocena odbyła się w chronionym uruchamiaczu `kvm-gpu-f1-akceptacja` (768M / 1G / swap 0 / 900 s); strażnik OK, 0 alarmów.

**Decyzja `wyniki/decyzja.json` (== `decyzja-surowa.json`): NIEKOMPLETNE, kod 2, natywna = false.**
- odrzucenia: 0;
- spełnione: 0;
- braki: 1 — „Niepełne dane wykonania: Brak zwykłego pliku …/kvm-gpu-f1/sesja/proces.json”.

Ocena zatrzymała się na pierwszym wymaganym pliku pochodzenia. Decyzji nie interpretowano ponownie, a dowodów nie uzupełniano.

| Wymaganie dyrektywy | Stan |
|---|---|
| Obserwacje G4-przed, G4-odmowa, G4-po | 0/3 (nie zebrano) |
| Jedna kontrolowana iniekcja żądania | nie wykonana (brak zatrzymania i QMP) |
| Rzeczywista, niezmieniona odpowiedź urządzenia, jawna odmowa SET_SCANOUT | brak dowodu |
| Własność zasobów A i B, potwierdzony DETACH, zwolnienie backingu | brak dowodu |
| Spójność bitmapy PMM | nie zweryfikowana |
| Weryfikacja kontekstu | nie wykonana (brak migawek) |
| Zwykły rollback WZ jako G4, niejednoznaczne zakończenie jako odmowa | nie zastosowano |
| Niezależna weryfikacja wizualna scanoutu | nie twierdzi się |

## 4. Zasoby

| Pomiar | Sesja | Akceptacja |
|---|---|---|
| Najmniejsze MemAvailable | 4999 MiB | 5094 MiB |
| Szczyt pamięci obciążenia | 237 MiB | 56 MiB |
| Swap obciążenia | 0 MiB | 0 MiB |
| Procesy obciążenia (max) | 3 | 3 |
| Agent | 724 MiB, swap 0 | 758 MiB |
| PSI | 0,0 | 0,0 |
| Alarmy strażnika | 0 | 0 |
| OOM / OOM-kill | 0 / 0 | 0 / 0 |
| Pliki znacznika / alarmu | brak | brak |
| Czas QEMU | 15,02 s | — |

## 5. Integralność po sesji

Kontrole wykonano przez uruchamiacz, tylko do odczytu (`integralnosc_po.py`, `g4-f1-historia-po`).

| Kontrola | Wynik |
|---|---|
| Inwentarz wykonania, 2041 wpisów | wszystkie zgodne, `2c569629…` bez zmian |
| Artefakty G4 (16 wpisów kontraktu, w tym ELF, stripped, ISO, układ, układ DMA, analizy QEMU, odzyskane EFI BRB i instalatora) | wszystkie zgodne |
| Historia, GPU1-R, odzyskane EFI | `historia.py` po sesji == przed sesją (`a6997293…`) |
| Decyzje właściciela | `ZATWIERDZENIE-KONTRAKTU.json` `5929e679…`, `ZGODA-WLASCICIELA.json` `25616b7d…`, bez zmian |
| Znacznik zużycia | `ZUZYTA.json` `f1257833…` zachowany; nonce `cad75ba7…`, 0 ponowień, wiąże obie decyzje |
| Surowe dossier | 8 plików; `obciazenia/inwentarz-dossier.json` == `wyniki/inwentarz-dowodow.json` == pliki na dysku |
| Pliki uruchamiacza i strażnika | `inwentarz-obciazenia.json` == pliki na dysku; zakończenie ZAKONCZONE, kod 2 |
| Inwentarz końcowy przestrzeni | `wyniki/inwentarz-koncowy.json` `30572423d1e09881a440ebc16608a211e5d6545821701bb05a8e29c30c2cab7d`, 41 wpisów, zgodny z dyskiem. Jedyny plik spoza inwentarza to on sam (nie zawiera własnego skrótu z założenia) |

Nie zmieniono źródeł produkcyjnych, narzędzi akceptacji ani artefaktów. Nie przebudowywano artefaktów.

## 6. Pozostałe ograniczenia i wady

1. **Wada procedury: `Host.proces` w gałęzi natywnej.**
   - Warunek blokuje sesję przed QMP.
   - Nie zapisuje, który z trzech warunków zawiódł.
   - Nigdy nie był wykonany w testach na prawdziwym procesie.
   - Korekta wymaga osobnego upoważnienia, commita narzędzi, nowego kontraktu i inwentarza oraz nowej nazwy sesji, ponieważ kvm-gpu-f1 jest zużyta.
   - Zalecane minimum: zapisywać odczytane `exe`, `cmdline` i cgroup przed porównaniem i rozdzielić warunki na osobne komunikaty.
2. **Przyczyna niezgodności nie jest rozstrzygnięta** bez ponownego uruchomienia QEMU.
3. **G4 nie ma żadnego dowodu natywnego.** Wcześniejsze dowody statyczne i syntetyczne pozostają w swoim zakresie.
4. Wynik zawiera jedną natywną informację poboczną: w tej sesji profil virtio-vga z BRB doprowadził gościa przez GOP do jądra, sterownika VirtIO-GPU i scenariusza G4. To nie jest akceptacja ani obserwacja G4.
5. Wynik dotyczy QEMU/KVM; nie potwierdza fizycznego sprzętu ani IOMMU.

## 7. Dowody

| Plik / katalog | Zawartość |
|---|---|
| `.brb-build/kvm-gpu-f1/` | `procedura/` (bez zmian), `ZUZYTA.json`, `sesja/`, `obciazenia/`, `wyniki/` |
| `.brb-build/6s5a-gpu-g4-native-execution/` | kontrole przed (`sprawdz-2.log`, `g4-f1-historia-przed-2.*`, `g4-f1-przed-2.*`, `proba-nadzoru-2.log`), logi `uruchom.log`, `uruchom-kod.txt`, `uruchom-czas-start.txt`, `akceptuj.log`, `akceptuj-kod.txt`, kontrole po (`g4-f1-historia-po.*`, `integralnosc_po.py`, `g4-f1-integralnosc-po.*`), `diagnoza/` |
| Inwentarz dowodów | `.brb-build/6s5a-gpu-g4-native-execution/inwentarz-dowodow-kvm-gpu-f1.sha256` (SHA-256 podany w przekazaniu; obejmuje oba katalogi i ten raport) |

## 8. Proponowany commit

Jeden plik: `docs/brb/faza-6-s-5a-gpu-g4-natywna.md` (ten raport). Żadne narzędzie, test ani źródło produkcyjne nie wymaga zmiany w ramach tego etapu.

## 9. Status

Wykonanie: kod 2. Akceptacja: **NIEKOMPLETNE** (kod 2). QEMU launches 1. Obserwacje 0/3. Autoryzacja kvm-gpu-f1 zużyta. Production changes NONE. Artifact rebuilds NONE. Fazy 6-S.5a i ZT-12 otwarte. f2–f4 niewykonane. 6-S.5b nierozpoczęta. Oczekiwanie na decyzję właściciela.
