# Errata 1 do raportu Fazy 6-S.5a-GPU-PROFILE-R

Data: 2026-12-17. Dotyczy: `docs/brb/faza-6-s-5a-gpu-profile-r.md` (commit `74e419a`). Raport pierwotny pozostaje bez zmian. Ta errata go nie zastępuje: wskazuje, które jego stwierdzenia są błędne lub nieudowodnione.

Źródło: przegląd semantyki w etapie 6-S.5a-GPU-PROFILE-R-FINALIZATION. Wynik BLOCKED, raport `.brb-build/6s5a-gpu-profile-r/finalizacja/RAPORT-finalizacji-kvm-gpu-2.md`. Korekta: etap 6-S.5a-GPU-PROFILE-AUD-R (`docs/brb/faza-6-s-5a-gpu-profile-aud-r.md`).

## E-1 (wada B-1): wczesna tożsamość nie była w pełni oceniana

Raport (§5, wiersz 143) twierdzi, że w surowym `query-pci`, wczesnym i w każdej obserwacji, jedyny kontroler 0x03xx leży pod BDF urządzenia sterownika gościa. Polityka v4 nie spełniała tego twierdzenia dla zbioru wczesnego:

- wczesne `query-pci` było sprawdzane bez porównania BDF (`tozsamosc_vga(..., dev=None)`);
- wczesne `x-query-virtio` nie było oceniane wcale;
- błąd QMP wczesnego `x-query-virtio` ani brak w nim backendu virtio-gpu nie blokowały akceptacji.

Reprodukcja na zatwierdzonych narzędziach (`74e419a`, fikstura syntetyczna, bez QEMU) dała fałszywą AKCEPTACJĘ-TESTOWĄ w sondach S2, S3, S4 i S5. Dowody: `.brb-build/6s5a-gpu-profile-aud-r/reprodukcja/` i `reprodukcja-2/`.

Stwierdzenie z §6 o wczesnej tożsamości (wiersz 165) i podsumowanie z §7 (wiersz 174) należy czytać z tym zastrzeżeniem. Kampania mutacyjna PROFILE-R (R1–R12) nie zawierała mutantów wczesnego BDF ani wczesnego VirtIO. Jej wynik 12/12 nie dowodzi tych właściwości.

## E-2 (wada B-2): nieudowodnione twierdzenie „przed jądrem”

Raport (wiersze 143 i 174), polityka v4 (opis dowodów G0) oraz komunikaty decyzji v4 nazywają wczesny zbiór QMP zbiorem „przed jądrem”. Narzędzia tego nie dowodzą:

- maszyna wirtualna startuje bez `-S`;
- adapter zbiera wczesne QMP po połączeniu z QMP, w nieokreślonym momencie względem wykonania firmware, BRB i jądra;
- adapter nie zapisywał stanu COM1 w chwili zbioru;
- w fiksturze syntetycznej okno G0 jest już w COM1 przed wczesnym zbiorem.

Poprawne sformułowanie, stosowane w polityce v5:

> Wczesny zbiór QMP wykonany przed rozpoczęciem oczekiwania adaptera na pierwszy znacznik jądra. Nie stanowi dowodu, że jądro nie rozpoczęło jeszcze wykonywania.

Zdanie z wiersza 156 („odmowa rozruchu BRB przed jądrem”) nie jest objęte erratą. Dotyczy komunikatu samego BRB („Jadro nie zostalo uruchomione”), a nie czasu zbioru QMP.

## Skutek dla polityk

- `POLITYKA_GPU_NATYWNA_6S5A_v4` (kanoniczny SHA-256 `b15e4380a497fec3d9cb645250449865f9a8154850bc1db1d12b6036dcffada4`) pozostaje bajtowo niezmieniona i nadal jawnie wybieralna. Kontrakt v4 o statusie ZATWIERDZONY jest odrzucany: v4 została zastąpiona przed jakimkolwiek wykonaniem.
- `POLITYKA_GPU_NATYWNA_6S5A_v3` (`b829f597730caaec791e5730af151d961068358c41e6430a82e1e34fc6e20538`) i historyczny kontrakt kvm-gpu-1 są bez zmian.
- Przyszły kontrakt wykonawczy kvm-gpu-2 musi wymagać `POLITYKA_GPU_NATYWNA_6S5A_v5` z adapterem `gpu-adapter-3`. Wymaga to osobnego commita i osobnej finalizacji.

Oficjalny wynik kvm-gpu-1 pozostaje bez zmian: ODRZUCONE, 0/7, G3 i G5 niezweryfikowane, autoryzacja zużyta.
