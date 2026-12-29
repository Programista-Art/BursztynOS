HOST_CC ?= gcc-13
HOST_CXX ?= g++-13
# ============================================================================
# Bursztyn OS - Makefile
# x86_64, BIOS/GRUB Multiboot2 + UEFI/OVMF/GRUB Multiboot2
#
# Najwazniejsze cele:
#
#   make / make all     - buduje kernel (domyslnie GCC/G++ 13)
#   make iso            - buduje produkcyjne hybrydowe ISO GRUB (BursztynOS.iso, scisly audyt)
#   make iso-dev        - buduje deweloperskie hybrydowe ISO GRUB (BursztynOS-dev.iso)
#   make bios           - alias do budowania ISO dla uruchomienia BIOS
#   make uefi           - alias do budowania ISO dla uruchomienia UEFI
#   make run            - QEMU BIOS + VirtIO Full (domyslnie, ISO produkcyjne)
#   make run-dev        - QEMU BIOS + VirtIO Full (ISO deweloperskie + osobny dysk dev)
#   make runuefi        - QEMU UEFI/OVMF + VirtIO Full (domyslnie, ISO produkcyjne)
#   make runuefi-dev    - QEMU UEFI/OVMF + VirtIO Full (ISO deweloperskie + osobny dysk dev)
#   make run-legacy     - QEMU BIOS bez VirtIO (AHCI/E1000/STD VGA/PS2)
#   make runuefi-legacy - QEMU UEFI bez VirtIO (AHCI/E1000/GOP-STD VGA/PS2)
#   make test / test-smoke / test-security / test-regression / test-nightly
#                       - lokalna weryfikacja (bez GitHuba; docs/12_lokalna_weryfikacja.md)
#   make test-local-suite MODE=smoke|security|regression|nightly
#
# Ten sam kernel Multiboot2 jest ladowany przez GRUB zarowno po starcie
# legacy BIOS, jak i po starcie GRUB-a z firmware UEFI.
# ============================================================================

.DELETE_ON_ERROR:

# ============================================================================
# 1. NARZEDZIA
# ============================================================================

CROSS ?= x86_64-linux-gnu-
SUPPORTED_GCC_MAJOR := 13

# GNU Make predefiniuje wbudowane zmienne CC (cc) i CXX (g++) o pochodzeniu 'default',
# dlatego operator '?=' nie nadpisalby ich domyslnym kompilatorem docelowym.
# Zwykle przypisanie ':=' ustawia x86_64-linux-gnu-gcc-13 / x86_64-linux-gnu-g++-13
# niezaleznie od zmiennych srodowiskowych CC/CXX, przy jednoczesnym zachowaniu jawnych
# nadpisan z linii polecen (np. make CC=... CXX=...).
CC      := $(CROSS)gcc-$(SUPPORTED_GCC_MAJOR)
CXX     := $(CROSS)g++-$(SUPPORTED_GCC_MAJOR)
LD      := $(CROSS)ld
OBJCOPY := $(CROSS)objcopy
NM      := $(CROSS)nm
READELF := $(CROSS)readelf
AS      := $(CROSS)as
PYTHON  ?= python3
TOOLCHAIN_CONFIG := .build-config/toolchain

QEMU     ?= qemu-system-x86_64
QEMU_IMG ?= qemu-img

GRUB_MKRESCUE ?= grub-mkrescue
GRUB_FILE     ?= grub-file
XORRISO       ?= xorriso

# ============================================================================
# 2. PLIKI / OBRAZY
# ============================================================================

KERNEL := system_operacyjny.bin
ISO    := BursztynOS.iso
ISO_DEV := BursztynOS-dev.iso
ISO8K  := BursztynOS_8k.iso
RELEASE_AUDIT_REPORT := .release-private/release-inventory.json
DEV_AUDIT_REPORT     := .release-private/release-inventory-dev.json
TAPETY_PAK := tapety.pak
TAPETY_DIR ?= obrazy/tapety
BURSZTYN_TAPETA_DOMYSLNA ?=
TAPETY_SOURCES_MANIFEST := .tapety-sources.manifest
TAPETY_ISO_CHECK := .tapety-iso-check.pak
GRUB_ISO_CHECK := .grub-iso-check.cfg

ISO_DIR     := isodir
ISO8K_DIR   := isodir_8k
GRUB_CFG    := $(ISO_DIR)/boot/grub/grub.cfg
GRUB8K_CFG  := $(ISO8K_DIR)/boot/grub/grub.cfg
VIRTUAL_DISK ?= $(if $(VIRTUALDISK),$(if $(wildcard $(VIRTUALDISK)),$(VIRTUALDISK),$(if $(wildcard $(subst wirtualnydysk,wirtualny_dysk,$(VIRTUALDISK))),$(subst wirtualnydysk,wirtualny_dysk,$(VIRTUALDISK)),$(VIRTUALDISK))),wirtualny_dysk.img)
ifneq ($(filter command line environment override,$(origin VIRTUAL_DISK)),)
DEV_VIRTUAL_DISK ?= $(VIRTUAL_DISK)
else ifneq ($(strip $(VIRTUALDISK)),)
DEV_VIRTUAL_DISK ?= $(VIRTUAL_DISK)
else
DEV_VIRTUAL_DISK ?= wirtualny_dysk_dev.img
endif

CI_TEST_DIR := .isodir_ci_test
CI_TEST_ISO := .bursztyn_ci_test.iso
CI_BLK_DIR  := .isodir_ci_blk_destructive
CI_BLK_DESTRUCTIVE_ISO := .bursztyn_ci_blk_destructive.iso
CI_DEST_ONLY_DIR := .isodir_ci_dest_only
CI_DESTRUCTIVE_ONLY_ISO := .bursztyn_ci_destructive_only.iso

LARGE_TEST_BMP ?= $(firstword $(wildcard obrazy/test8k.bmp) $(wildcard obrazy/2test.bmp) obrazy/test8k.bmp)

# ============================================================================
# 3. OVMF / UEFI
# ============================================================================
#
# Obslugujemy dwa popularne uklady pakietow:
#
#   1. monolityczne OVMF.fd -> QEMU -bios
#   2. OVMF_CODE.fd + OVMF_VARS.fd -> dwa urzadzenia pflash
#
# Sciezki mozna zawsze nadpisac:
#
#   make runuefi OVMF_MONO=/moja/sciezka/OVMF.fd
#
# albo:
#
#   make runuefi OVMF_CODE=/.../OVMF_CODE.fd OVMF_VARS=/.../OVMF_VARS.fd
#

OVMF_MONO ?= $(firstword \
	$(wildcard /usr/share/ovmf/OVMF.fd) \
	$(wildcard /usr/share/OVMF/OVMF.fd) \
	$(wildcard /usr/share/qemu/OVMF.fd))

OVMF_CODE ?= $(firstword \
	$(wildcard /usr/share/OVMF/OVMF_CODE.fd) \
	$(wildcard /usr/share/OVMF/OVMF_CODE_4M.fd) \
	$(wildcard /usr/share/edk2/x64/OVMF_CODE.fd) \
	$(wildcard /usr/share/edk2/ovmf/OVMF_CODE.fd))

OVMF_VARS ?= $(firstword \
	$(wildcard /usr/share/OVMF/OVMF_VARS.fd) \
	$(wildcard /usr/share/OVMF/OVMF_VARS_4M.fd) \
	$(wildcard /usr/share/edk2/x64/OVMF_VARS.fd) \
	$(wildcard /usr/share/edk2/ovmf/OVMF_VARS.fd))

OVMF_VARS_RUNTIME := .bursztyn_ovmf_vars.fd
OVMF_VARS_RUNTIME_DEV := .bursztyn_ovmf_vars_dev.fd

# ============================================================================
# 4. FLAGI KOMPILACJI
# ============================================================================

CPU_FLAGS := \
	-mcmodel=large \
	-mno-red-zone \
	-mno-mmx \
	-mno-sse \
	-mno-sse2

HARDEN_FLAGS := \
	-fstack-protector-strong \
	-mstack-protector-guard=global \
	-fcf-protection=none \
	-fno-pic \
	-fno-pie

FREESTANDING_FLAGS := \
	-ffreestanding \
	-fno-asynchronous-unwind-tables \
	-fno-unwind-tables

WARN_CXX := \
	-Wall \
	-Wextra \
	-Wpedantic

WARN_C := \
	-Wall \
	-Wextra

MBEDTLS_INCLUDES := \
	-Ibiblioteki/mbedtls/include \
	-Ibiblioteki/mbedtls

# Nagłówki sterowników po przenosinach z korzenia (sterowniki/pci/pci.h, virtio_*.h, …).
STEROWNIKI_INCLUDES := \
	-Isterowniki/pci \
	-Isterowniki/virtio \
	-Isterowniki/magazyn \
	-Isterowniki/siec \
	-Isterowniki/wejscie \
	-Isterowniki/czas \
	-Isterowniki/platforma \
	-Isterowniki/grafika \
	-Isterowniki

# Nagłówki jądra po przenosinach do jadro/ (wariant B).
JADRO_INCLUDES := \
	-Ijadro/arch \
	-Ijadro/mm \
	-Ijadro/fs \
	-Ijadro/bws \
	-Ijadro/gui \
	-Ijadro/siec \
	-Ijadro/aktualizacja \
	-Ijadro/diag \
	-Ijadro/rdzen

# Wspólne -I dla harnessów host (g++ lokalny).
HOST_INCLUDES := -I. $(STEROWNIKI_INCLUDES) $(JADRO_INCLUDES)

MBEDTLS_CONFIG := \
	-DMBEDTLS_USER_CONFIG_FILE=\"bursztyn_mbedtls_config.h\"

KERNEL_CXXFLAGS := \
	-mgeneral-regs-only \
	-std=gnu++17 \
	-O2 -g \
	-I. \
	$(FREESTANDING_FLAGS) \
	$(CPU_FLAGS) \
	$(HARDEN_FLAGS) \
	$(WARN_CXX) \
	-fno-exceptions \
	-fno-rtti \
	-fstack-usage \
	$(MBEDTLS_CONFIG) \
	$(MBEDTLS_INCLUDES) \
	$(STEROWNIKI_INCLUDES) \
	$(JADRO_INCLUDES) \
	-DBURSZTYN_DEFAULT_DISPLAY_720P=1

MBEDTLS_CFLAGS := \
	-std=gnu11 \
	-O2 \
	$(FREESTANDING_FLAGS) \
	$(CPU_FLAGS) \
	$(HARDEN_FLAGS) \
	$(WARN_C) \
	-fstack-usage \
	$(MBEDTLS_CONFIG) \
	$(MBEDTLS_INCLUDES)

RING3_FLAGS := \
	-std=gnu++17 \
	-O2 \
	-I. \
	$(FREESTANDING_FLAGS) \
	$(CPU_FLAGS) \
	$(HARDEN_FLAGS) \
	$(WARN_CXX) \
	-ffunction-sections \
	-fdata-sections \
	-fno-exceptions \
	-fno-rtti \
	-fno-threadsafe-statics -DBSF_NATIVE=1 -fcheck-new \
	$(STEROWNIKI_INCLUDES) \
	$(JADRO_INCLUDES)

# Explicit rollout switch: v2 (relocatable PIE + Ring 3 ASLR) is the release default; BUR_FORMAT=1 remains supported.
BUR_FORMAT ?= 2
ifeq ($(filter $(BUR_FORMAT),1 2),)
$(error BUR_FORMAT must be 1 or 2)
endif
ifeq ($(BUR_FORMAT),2)
RING3_FLAGS := $(filter-out -mcmodel=large -fno-pic -fno-pie,$(RING3_FLAGS)) -mcmodel=small -fPIE -fvisibility=hidden
BUR_CONVERT = $(PYTHON) narzedzia/elftoburv2.py
bur_linker = bur_v2_linker.ld
BUR_ORPHANS =
else
BUR_CONVERT = $(OBJCOPY) -O binary
bur_linker = $(1)
BUR_ORPHANS = --orphan-handling=error
endif

BURSZTYN_DIAG_FORCE_TAPETY_PIE_BASE ?=
ifneq ($(strip $(BURSZTYN_DIAG_FORCE_TAPETY_PIE_BASE)),)
KERNEL_CXXFLAGS += -DBURSZTYN_DIAG_FORCE_TAPETY_PIE_BASE=$(BURSZTYN_DIAG_FORCE_TAPETY_PIE_BASE)ULL
endif
# Faza 4C-S: WYLACZNIE wariant testowy - sondy sprzetowego egzekwowania W^X (vmm.cpp, hak w idt.cpp). Domyslnie 0.
BURSZTYN_TEST_WX ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_TEST_WX)),)
KERNEL_CXXFLAGS += -DBURSZTYN_TEST_WX=1
endif
# Faza 4C-D: WYLACZNIE diagnostyka - sondy Ring 3 dostepu do stron nadzorcy (testy/ring3_sonda/). Domyslnie 0.
BURSZTYN_TEST_RING3_SONDY ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_TEST_RING3_SONDY)),)
KERNEL_CXXFLAGS += -DBURSZTYN_TEST_RING3_SONDY=1
endif
# Faza 4C-S2: WYLACZNIE wariant testowy (wymaga BURSZTYN_TEST_WX=1) - natywne sondy ramek kodu aplikacji na ramkach
# ofiarnych, kontrole negatywne audytu globalnego i stres cyklu zycia procesow (vmm.cpp, kernel.cpp). Domyslnie 0.
BURSZTYN_TEST_4CS2 ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_TEST_4CS2)),)
KERNEL_CXXFLAGS += -DBURSZTYN_TEST_4CS2=1
endif
# Faza 4C-D: WYLACZNIE diagnostyka - stan naglowka /menedzer_okien.bur w PSF na etapach startu. Domyslnie 0.
BURSZTYN_DIAG_BUR_NAGLOWEK ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_DIAG_BUR_NAGLOWEK)),)
KERNEL_CXXFLAGS += -DBURSZTYN_DIAG_BUR_NAGLOWEK=1
endif
BURSZTYN_DIAG_LATE_KMAP ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_DIAG_LATE_KMAP)),)
KERNEL_CXXFLAGS += -DBURSZTYN_DIAG_LATE_KMAP=1
endif
BURSZTYN_DIAG_VMM_SELFTEST ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_DIAG_VMM_SELFTEST)),)
KERNEL_CXXFLAGS += -DBURSZTYN_DIAG_VMM_SELFTEST=1
endif
BURSZTYN_DIAG_VMM_NO_SYNC ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_DIAG_VMM_NO_SYNC)),)
KERNEL_CXXFLAGS += -DBURSZTYN_DIAG_VMM_NO_SYNC=1
endif
BURSZTYN_DIAG_RESIZE_LATENCY ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_DIAG_RESIZE_LATENCY)),)
KERNEL_CXXFLAGS += -DBURSZTYN_DIAG_RESIZE_LATENCY=1
endif
# Log cyklu zycia procesow (wolne ramki PMM przy zwolnieniu slotu) - pomiar wyciekow w testach natywnych. Domyslnie wylaczone.
BURSZTYN_DIAG_PROC_LIFECYCLE ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_DIAG_PROC_LIFECYCLE)),)
KERNEL_CXXFLAGS += -DBURSZTYN_DIAG_PROC_LIFECYCLE=1
endif
BURSZTYN_DIAG_GEOM_TRACE ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_DIAG_GEOM_TRACE) $(GEOM_TRACE)),)
RING3_FLAGS += -DBURSZTYN_DIAG_GEOM_TRACE=1
KERNEL_CXXFLAGS += -DBURSZTYN_DIAG_GEOM_TRACE=1
endif

# Telemetria startu / WM-BOOT / BOOT-TELEMETRY. Domyslnie wylaczona.
BURSZTYN_DIAG_BOOT ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_DIAG_BOOT)),)
RING3_FLAGS += -DBURSZTYN_DIAG_BOOT=1
KERNEL_CXXFLAGS += -DBURSZTYN_DIAG_BOOT=1
endif

# Szczegolowe logi warstw kompozytora BWS. Domyslnie wylaczone.
BURSZTYN_DEBUG_GUI_LAYERS ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_DEBUG_GUI_LAYERS)),)
KERNEL_CXXFLAGS += -DBURSZTYN_DEBUG_GUI_LAYERS=1
endif

# Metryki kosztu skladania/prezentacji sceny. Wylaczone w obrazie produkcyjnym.
BURSZTYN_DEBUG_PERF ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_DEBUG_PERF)),)
	KERNEL_CXXFLAGS += -DBURSZTYN_DEBUG_PERF=1
endif

# Metryki ruchu kursora, drag i coalescingu dirty. Wylaczone domyslnie.
BURSZTYN_DEBUG_GUI_PERF ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_DEBUG_GUI_PERF)),)
	KERNEL_CXXFLAGS += -DBURSZTYN_DEBUG_GUI_PERF=1
endif

# Pomiar etapow BWS10/BUR bez zmiany semantyki loadera.
BURSZTYN_DEBUG_LOADER_PERF ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_DEBUG_LOADER_PERF)),)
	KERNEL_CXXFLAGS += -DBURSZTYN_DEBUG_LOADER_PERF=1
endif

# DIAG: N pustych plikow w /uzytkownicy/Pulpit/duzy (test duzych katalogow Eksploratora).
BURSZTYN_DIAG_FIXTURE_FILES ?= 0
ifneq ($(BURSZTYN_DIAG_FIXTURE_FILES),0)
KERNEL_CXXFLAGS += -DBURSZTYN_DIAG_FIXTURE_FILES=$(BURSZTYN_DIAG_FIXTURE_FILES)
endif

# A/B: stare aktywne oczekiwanie (pause) na zakonczenie komendy VirtIO-GPU.
BURSZTYN_GPU_POLL_WAIT ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_GPU_POLL_WAIT)),)
KERNEL_CXXFLAGS += -DBURSZTYN_GPU_POLL_WAIT=1
endif
virtio_gpu.o kernel.o: .build-config/gui-perf

# Lokalny serwer HTTPS z testowym root CA (tylko diagnostyka; patrz tls.cpp):
#   make iso BURSZTYN_DIAG_TEST_CA=1  (generuje jadro/siec/tls_test_ca.generated.h z .tls-fixture/ca.pem)
BURSZTYN_DIAG_TEST_CA ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_DIAG_TEST_CA)),)
KERNEL_CXXFLAGS += -DBURSZTYN_DIAG_TEST_CA=1
tls.o: jadro/siec/tls_test_ca.generated.h
jadro/siec/tls_test_ca.generated.h:
	testy/husarz_load/make_tls_fixture.sh
	$(PYTHON) narzedzia/generuj_test_ca.py .tls-fixture/ca.pem $@
endif

# Pomiar kosztu kryptografii handshake'u w gosciu ([TLS COST] w logu szeregowym).
BURSZTYN_DIAG_TLS_COST ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_DIAG_TLS_COST)),)
KERNEL_CXXFLAGS += -DBURSZTYN_DIAG_TLS_COST=1
endif

# A/B pomiarow: wylacza kooperacyjne oddawanie CPU w obliczeniach TLS.
BURSZTYN_DIAG_NO_YIELD ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_DIAG_NO_YIELD)),)
KERNEL_CXXFLAGS += -DBURSZTYN_DIAG_NO_YIELD=1
endif

# A/B pomiarow: wylacza cien warstwy (tear-free prezentacje).
BURSZTYN_DIAG_NO_SHADOW ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_DIAG_NO_SHADOW)),)
KERNEL_CXXFLAGS += -DBURSZTYN_DIAG_NO_SHADOW=1
endif

# Diagnostyczny 16 KiB stos jadra (reprodukcja historycznego overflow).
# Wylacznie do kontrolowanych testow: make iso BURSZTYN_DIAG_STOS16K=1
BURSZTYN_DIAG_STOS16K ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_DIAG_STOS16K)),)
KERNEL_CXXFLAGS += -DBURSZTYN_DIAG_STOS16K=1
endif

# Opcjonalne verbose logi OTA trace i stack metrics (domyslnie wylaczone w wydaniu)
BURSZTYN_OTA_TRACE ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_OTA_TRACE)),)
KERNEL_CXXFLAGS += -DBURSZTYN_OTA_TRACE=1
RING3_FLAGS += -DBURSZTYN_OTA_TRACE=1
endif

BURSZTYN_STACK_TRACE ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_STACK_TRACE)),)
KERNEL_CXXFLAGS += -DBURSZTYN_STACK_TRACE=1
endif

# Bounded early PCI/VirtIO probe tracing. Disabled in production builds.
BURSZTYN_DIAG_PCI_TRACE ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_DIAG_PCI_TRACE)),)
KERNEL_CXXFLAGS += -DBURSZTYN_DIAG_PCI_TRACE=1
endif

# Dokladne znaczniki diagnostyczne wczesnego bootu VirtIO/PCI.  Tryb jest
# wylaczony w obrazie produkcyjnym i sluzy wylacznie do odtworzenia zawieszen.
BURSZTYN_DIAG_VIRTIO_BOOT ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_DIAG_VIRTIO_BOOT)),)
KERNEL_CXXFLAGS += -DBURSZTYN_DIAG_VIRTIO_BOOT=1
endif

BURSZTYN_DIAG_TAPETY ?= 0
BURSZTYNDIAGTAPETY ?= $(BURSZTYN_DIAG_TAPETY)
ifneq ($(filter 1 yes true,$(BURSZTYNDIAGTAPETY) $(BURSZTYN_DIAG_TAPETY)),)
RING3_FLAGS += -DBURSZTYNDIAGTAPETY=1 -DBURSZTYN_DIAG_TAPETY=1
KERNEL_CXXFLAGS += -DBURSZTYNDIAGTAPETY=1 -DBURSZTYN_DIAG_TAPETY=1
endif
BURSZTYN_DIAG_RESIZE_ROUTING ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYN_DIAG_RESIZE_ROUTING)),)
KERNEL_CXXFLAGS += -DBURSZTYN_DIAG_RESIZE_ROUTING=1
endif

BURSZTYNDIAGTAPETYPERF ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYNDIAGTAPETYPERF)),)
RING3_FLAGS += -DBURSZTYNDIAGTAPETYPERF=1
KERNEL_CXXFLAGS += -DBURSZTYNDIAGTAPETYPERF=1
endif

BURSZTYNDIAGREBOOT ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYNDIAGREBOOT) $(BURSZTYN_DIAG_REBOOT)),)
RING3_FLAGS += -DBURSZTYNDIAGREBOOT=1
KERNEL_CXXFLAGS += -DBURSZTYNDIAGREBOOT=1
endif

# Szczegolowe logi kazdego zdarzenia wskaznika. Domyslnie wylaczone;
# jednorazowe logi rejestracji urzadzenia i zmiany wlasciciela pozostaja aktywne.
BURSZTYNDIAGINPUTPOINTER ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYNDIAGINPUTPOINTER)),)
KERNEL_CXXFLAGS += -DBURSZTYNDIAGINPUTPOINTER=1
endif

#
# Pliki .S kompilujemy przez GCC, nie bezposrednio przez `as`.
# Dzieki temu zachowujemy prawidlowa obsluge assembler-with-cpp dla .S.
#
ASM_FLAGS := \
	-ffreestanding \
	-mno-red-zone \
	-fno-pic \
	-fno-pie

# Faza 6-S.5a-BOOT-SAFE (H2): kontrakt granicy obrazu dla linkera generowany z jadro/mm/pamiec.h (jedyne zrodlo).
GRANICA_DIR := .granica-obrazu
GRANICA_LD := $(GRANICA_DIR)/granica_obrazu.ld
GRANICA_JSON := $(GRANICA_DIR)/granica-obrazu.json

KERNEL_LDFLAGS := \
	-T jadro/arch/linker.ld \
	-Wl,-L,$(GRANICA_DIR) \
	-nostdlib \
	-no-pie \
	-static \
	-Wl,-z,noexecstack \
	-Wl,-z,max-page-size=0x1000 \
	-Wl,--build-id=none

RING3_LDFLAGS := \
	-nostdlib \
	-no-pie \
	--gc-sections \
	--undefined=__stack_chk_guard \
	--undefined=__stack_chk_fail

ifeq ($(BUR_FORMAT),2)
RING3_LDFLAGS := $(filter-out -no-pie,$(RING3_LDFLAGS)) -shared -Bsymbolic --no-undefined -z text
endif

# ============================================================================
# 5. LINKERY APLIKACJI .bur
# ============================================================================

#
# Shell, Kalkulator i Menedzer Okien maja obecnie identyczny kontrakt BUR:
#
#   TEXT off 0x1000, size 0x8000, VA 0x1001000
#   DATA off 0x9000, size 0x20000, VA 0x1009000
#
# Dlatego korzystaja ze wspolnego, zweryfikowanego shell_linker.ld.
#
RING3_STD_LINKER := programy/shell/shell_linker.ld

NOTATNIK_LINKER := programy/notatnik/notatnik_linker.ld

KALKULATOR_LINKER := programy/kalkulator/kalkulator_linker.ld

EKSPLORATOR_LINKER := programy/eksplorator/eksplorator_linker.ld

PRZEGLADARKA_LINKER := programy/przegladarka/przegladarka_linker.ld

AKTUALIZACJE_LINKER := programy/aktualizacje/aktualizacje_linker.ld

USTAWIENIA_LINKER := programy/ustawienia/ustawienia_linker.ld

MENEDZER_OKIEN_LINKER := programy/menedzer_okien/menedzer_okien_linker.ld

# ============================================================================
# 6. MBEDTLS
# ============================================================================

MBEDTLS_SRCS := $(wildcard biblioteki/mbedtls/library/*.c)
MBEDTLS_OBJS := pzb_domeny.o pzb_delegacja.o $(MBEDTLS_SRCS:.c=.o)

# ============================================================================
# 7. OBIEKTY JADRA
# ============================================================================

OBJS := entropia.o instalator.o instalator_blob.o storage_format.o blokowy.o ekran_blob.o ekran.o ekran_format.o bufory_grafiki.o bochs_vbe.o tapety_blob.o tapety.o btp.o \
	boot.o \
	wejscie64.o \
	start_natywny.o \
	gdt.o \
	tss.o \
	acpi.o \
	hpet.o \
	dma.o \
	usb.o \
	xhci.o \
	xhci_ring.o \
	usb_hid.o \
	hid_pointer.o \
	ohci.o \
	apic.o \
	idt.o \
	przerwania.o \
	network_device.o \
	e1000.o \
	siec.o \
	hda.o \
	hda_diag.o \
	hda_transport.o \
	ac97.o \
	wyjscie_audio.o \
	klawiatura.o \
	przegladarka_blob.o \
	husarz_worker_blob.o \
	fpu_probe_blob.o \
	mysz.o \
	zegar-rtc.o \
	pmm.o \
	vmm.o \
	psf.o \
	grafika.o \
	ekran_powitalny.o \
	syscall.o \
	syscalls.o \
	bws_nowoczesne.o \
	pci.o \
	virtio_pci.o \
	virtqueue.o \
	virtio_rng.o \
	virtio_blk.o \
	virtio_net.o \
	virtio_gpu.o \
	virtio_input.o \
	input_device.o \
	ahci.o \
	ring3.o \
	stos_jadra.o \
	stack_protector.o \
	notatnik_blob.o \
	eksplorator_blob.o \
	kalkulator_blob.o \
	loader.o \
	podpis_paczki.o \
	tozsamosc_produktu.o \
	czcionka_systemowa.o \
	kernel.o \
	shell_blob.o \
	menedzer_okien_blob.o \
	uefi_gop.o \
	dzwiek_blob.o \
	cytaty_blob.o \
	sponsorzy_blob.o \
	programisci_blob.o \
	testerzy_blob.o \
	wsparcie_mecenasi_blob.o \
	wsparcie_sponsorzy_blob.o \
	wsparcie_wkladtworczy_blob.o \
	ikona_zasilania_blob.o \
	ikona_uruchomponownie_blob.o \
	ikona_zamknij_blob.o \
	ikona_uspij_blob.o \
	ikona_zablokuj_blob.o \
	ikona_nav_wstecz_blob.o \
	ikona_nav_dalej_blob.o \
	ikona_nav_wgore_blob.o \
	ikona_folder_blob.o \
	ikona_plik_blob.o \
	ikona_app_notatnik_blob.o \
	ikona_app_kalkulator_blob.o \
	ikona_app_husarz_blob.o \
	ikona_app_testy_blob.o \
	ikona_app_snake_blob.o \
	ikona_app_eksplorator_blob.o \
	ikona_app_obrazy_blob.o \
	ikona_app_demo_ui_blob.o \
	ikona_app_kontrolki2_blob.o \
	ikona_app_kontrolki3_blob.o \
	ikona_app_kontrolki4_blob.o \
	ikona_app_aktualizacje_blob.o \
	ikona_app_ustawienia_blob.o \
	ikona_app_test_dzwieku_blob.o \
	ikona_app_diagnostyka_blob.o \
	ikona_app_shell_blob.o \
	ikona_app_tapety_blob.o \
	ikona_app_ustawienia_ekranu_blob.o \
	ikona_app_menedzer_zadan_blob.o \
	ikona_app_tarcza_blob.o \
	ikona_app_kalendarz_blob.o \
	ikona_app_grajek_blob.o \
	grajek_zasoby_blob.o \
	heap.o \
	scheduler.o \
	fpu.o \
	skladacz_obrazu.o \
 mbedtls_port.o \
 tls.o \
 bezpieczenstwo.o \
 aktualizacja.o \
	test_blob.o \
	demo_ui_blob.o \
	kontrolki2_blob.o \
	kontrolki3blob.o \
	kontrolki4blob.o \
	repro_blob.o \
	snake_blob.o \
	okno_informacyjne_blob.o \
	przegladarka_obrazow_blob.o \
	aktualizacje_blob.o \
	motyw.o \
	test_dzwieku_blob.o \
	diagnostyka_systemu.o diagnostyka_systemu_bws.o diagnostyka_systemu_boot.o diagnostyka_blob.o \
	menedzer_zadan_blob.o \
	tarcza_blob.o \
	kalendarz_blob.o \
	grajek_blob.o \
	pcm440_blob.o pcm660_blob.o \
	logo_png_blob.o \
	$(MBEDTLS_OBJS)

# ============================================================================
# 8. CELE GLOWNE
# ============================================================================

.PHONY: \
	all kernel iso iso-dev iso8k bios uefi \
	run run-dev runuefi runuefi-dev run-legacy runuefi-legacy run-installed run-installed-legacy \
	run8k run-test run-geom-trace runusb runusbkbd runusbmouse runusbhid \
	check-kernel check-test8k check-tools check-toolchain check-ovmf \
	toolchain-config-force prepare-disk prepare-disk-dev clean clear distclean cdysk rm help \
	test test-smoke test-security test-security-host test-regression test-nightly \
	test-local-suite

toolchain-config-force:

check-toolchain:
	@$(PYTHON) narzedzia/check_toolchain.py \
		--cc "$(CC)" --cxx "$(CXX)" \
		--host-cc "$(HOST_CC)" --host-cxx "$(HOST_CXX)" \
		--expected-major "$(SUPPORTED_GCC_MAJOR)" \
		--verbose

$(TOOLCHAIN_CONFIG): toolchain-config-force
	@mkdir -p .build-config
	@$(PYTHON) narzedzia/check_toolchain.py \
		--cc "$(CC)" --cxx "$(CXX)" \
		--expected-major "$(SUPPORTED_GCC_MAJOR)" \
		--stamp "$@" \
		--check-objects

all: $(KERNEL) $(TAPETY_PAK)

kernel: $(KERNEL)

#
# `bios` i `uefi` buduja to samo hybrydowe ISO GRUB.
# Roznica jest w firmware QEMU podczas uruchamiania.
#
bios: iso

uefi: iso

# Compiler-generated header dependencies cover PSF, kernel and embedded Ring3.
BURSZTYNDIAGVIRTIOINPUTINIT ?= 0
ifneq ($(filter 1 yes true,$(BURSZTYNDIAGVIRTIOINPUTINIT)),)
KERNEL_CXXFLAGS += -DBURSZTYNDIAGVIRTIOINPUTINIT=1
endif

KERNEL_CXXFLAGS += -MMD -MP
RING3_FLAGS += -MMD -MP
MBEDTLS_CFLAGS += -MMD -MP

# Targeted base-tree diagnostics only; no normal filesystem-operation logging.
BURSZTYNDIAGPSFBOOTSTRAP ?= 0
ifeq ($(BURSZTYNDIAGPSFBOOTSTRAP),1)
KERNEL_CXXFLAGS += -DBURSZTYNDIAGPSFBOOTSTRAP=1
endif

# Faza R1B: WYLACZNIE wariant testowy - uprzaz przenoszaca obraz fizycznie i wchodzaca przez wejscie_jadra64
# (jadro/rdzen/start_natywny.cpp). Nigdy w produkcji; obiekty kernel.o, start_natywny.o, wejscie64.o trzeba
# przebudowac (make -B) przy zmianie wariantu, bo make nie sledzi flag.
BURSZTYN_TEST_WEJSCIE64 ?= 0
ifeq ($(BURSZTYN_TEST_WEJSCIE64),1)
KERNEL_CXXFLAGS += -DBURSZTYN_TEST_WEJSCIE64=1
ASM_FLAGS += -DBURSZTYN_TEST_WEJSCIE64=1
endif

# ============================================================================
# 9. REGULY OGOLNE
# ============================================================================

%.o: %.cpp $(TOOLCHAIN_CONFIG)
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

%.o: %.S $(TOOLCHAIN_CONFIG)
	$(CC) $(ASM_FLAGS) -c $< -o $@

biblioteki/mbedtls/library/%.o: biblioteki/mbedtls/library/%.c $(TOOLCHAIN_CONFIG)
	$(CC) $(MBEDTLS_CFLAGS) -c $< -o $@

# ============================================================================
# 10. OBIEKTY ZE SPECJALNYMI SCIEZKAMI
# ============================================================================


# --- jadro/* explicit object rules (wariant B) ---
backend.o: jadro/gui/backend.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
bezpieczenstwo.o: jadro/bws/bezpieczenstwo.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
boot.o: jadro/arch/boot.S
	$(CC) $(ASM_FLAGS) -c $< -o $@
# Faza R1B: natywne wejscie 64-bit (metadane w .boot, wejscie_jadra64) i jego czesc C++.
wejscie64.o: jadro/arch/wejscie64.S jadro/arch/metadane_jadra_asm.h
	$(CC) $(ASM_FLAGS) -c $< -o $@
start_natywny.o: jadro/rdzen/start_natywny.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
bufory_grafiki.o: jadro/gui/bufory_grafiki.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
czcionka_systemowa.o: jadro/gui/czcionka_systemowa.cpp bsf/unicode_layout_data.inc bsf/unicode_layout_index.h
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
diagnostyka_systemu.o: jadro/diag/diagnostyka_systemu.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
diagnostyka_systemu_boot.o: jadro/diag/diagnostyka_systemu_boot.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
diagnostyka_systemu_bws.o: jadro/diag/diagnostyka_systemu_bws.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
ekran.o: jadro/gui/ekran.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
ekran_format.o: jadro/gui/ekran_format.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
ekran_powitalny.o: jadro/gui/ekran_powitalny.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
fpu.o: jadro/arch/fpu.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
frontend.o: jadro/gui/frontend.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
gdt.o: jadro/arch/gdt.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
gui_image.o: jadro/gui/gui_image.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
heap.o: jadro/mm/heap.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
idt.o: jadro/arch/idt.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
instalator.o: jadro/gui/instalator.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
kernel.o: jadro/rdzen/kernel.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
loader.o: jadro/fs/loader.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
podpis_paczki.o: jadro/fs/podpis_paczki.cpp jadro/fs/podpis_paczki.h jadro/aktualizacja/aktualizacja_klucz.h
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
missing_backend.o: jadro/gui/missing_backend.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
motyw.o: jadro/gui/motyw.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
pmm.o: jadro/mm/pmm.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
przerwania.o: jadro/arch/przerwania.S
	$(CC) $(ASM_FLAGS) -c $< -o $@
psf.o: jadro/fs/psf.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
ring3.o: jadro/arch/ring3.S
	$(CC) $(ASM_FLAGS) -c $< -o $@
scheduler.o: jadro/bws/scheduler.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
siec.o: jadro/siec/siec.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
skladacz_obrazu.o: jadro/gui/skladacz_obrazu.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
storage_format.o: jadro/fs/storage_format.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
stos_jadra.o: jadro/mm/stos_jadra.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
syscall.o: jadro/arch/syscall.S
	$(CC) $(ASM_FLAGS) -c $< -o $@
tapety.o: jadro/gui/tapety.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
test.o: jadro/rdzen/test.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
tls.o: jadro/siec/tls.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
tss.o: jadro/arch/tss.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
vmm.o: jadro/mm/vmm.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

# ============================================================================
# KONFIGURACJA KLUCZA AKTUALIZACJI
# ============================================================================
# Domyslnie kompilujemy z kluczem wydania (release).
# Opcje: release, test, dev (z BURSZTYN_AKT_KLUCZ_PUBLICZNY=<plik.pem>)
BURSZTYN_AKT_TRUST_ROOT ?= release

.PHONY: .aktualizacja_klucz_check
.aktualizacja_klucz_check:
	@$(PYTHON) narzedzia/aktualizacje/generuj_naglowek_klucza.py --tryb $(BURSZTYN_AKT_TRUST_ROOT) $(if $(BURSZTYN_AKT_KLUCZ_PUBLICZNY),--publiczny $(BURSZTYN_AKT_KLUCZ_PUBLICZNY),) --wyjscie jadro/aktualizacja/aktualizacja_klucz.h

jadro/aktualizacja/aktualizacja_klucz.h: .aktualizacja_klucz_check

aktualizacja.o: jadro/aktualizacja/aktualizacja.cpp jadro/aktualizacja/aktualizacja.h jadro/aktualizacja/aktualizacja_format.h jadro/aktualizacja/aktualizacja_klucz.h .aktualizacja_klucz_check
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

mbedtls_port.o: biblioteki/mbedtls/mbedtls_port.cpp biblioteki/mbedtls/bursztyn_mbedtls_config.h
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

# Bounded resource tables in the modern BWS layer are intentionally dynamic;
# optimize its dispatcher for size so the fixed pre-Ring3 kernel VA contract
# (kernel <= 14 MiB with >= 2 MiB guard below RING3_BASE at 16 MiB) remains intact.
bws_nowoczesne.o: jadro/bws/bws_nowoczesne.cpp jadro/bws/bws_nowoczesne.h jadro/bws/bws_api.h jadro/bws/bws_hda_diag.h sterowniki/dzwiek/hda.h sterowniki/dzwiek/hda_diag.h sterowniki/dzwiek/hda_diag_format.h
	$(CXX) $(KERNEL_CXXFLAGS) -Os -c $< -o $@

syscalls.o: jadro/bws/syscalls.cpp jadro/bws/bws_api.h
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

hda.o: sterowniki/dzwiek/hda.cpp sterowniki/dzwiek/hda_pcm_aplikacji.h sterowniki/dzwiek/hda_pcm_ring.h jadro/dzwiek/pcm_jadro.h jadro/dzwiek/mikser_pcm.h sterowniki/dzwiek/hda_transport.h sterowniki/dzwiek/hda.h sterowniki/dzwiek/hda_wewnetrzny.h sterowniki/dzwiek/hda_diag_format.h jadro/mm/pamiec.h sterowniki/pci/pci.h
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

hda_transport.o: sterowniki/dzwiek/hda_transport.cpp sterowniki/dzwiek/hda_transport.h sterowniki/dzwiek/hda_diag_format.h jadro/mm/pamiec.h sterowniki/pci/pci.h sterowniki/dma.h sterowniki/czas/hpet.h
	$(CXX) $(KERNEL_CXXFLAGS) -c sterowniki/dzwiek/hda_transport.cpp -o $@

ac97.o: sterowniki/dzwiek/ac97.cpp sterowniki/dzwiek/ac97.h sterowniki/dzwiek/ac97_rdzen.h sterowniki/dzwiek/ac97_pcm.h sterowniki/dzwiek/ac97_rejestry.h jadro/dzwiek/mikser_pcm.h sterowniki/pci/pci.h sterowniki/dma.h sterowniki/czas/hpet.h
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

wyjscie_audio.o: jadro/dzwiek/wyjscie_audio.cpp jadro/dzwiek/wyjscie_audio.h jadro/dzwiek/wyjscie_audio_polityka.h jadro/dzwiek/pcm_aplikacji.h sterowniki/dzwiek/hda_pcm_aplikacji.h sterowniki/dzwiek/ac97.h
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

hda_diag.o: sterowniki/dzwiek/hda_diag.cpp sterowniki/dzwiek/hda_transport.h sterowniki/dzwiek/hda_diag.h sterowniki/dzwiek/hda_diag_format.h sterowniki/dzwiek/hda_wewnetrzny.h sterowniki/dzwiek/hda.h
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

uefi_gop.o: sterowniki/grafika/uefi_gop.cpp sterowniki/grafika/uefi_gop.h
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

hpet.o: sterowniki/czas/hpet.cpp sterowniki/czas/hpet.h sterowniki/platforma/acpi.h jadro/mm/pamiec.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

dma.o: sterowniki/dma.cpp sterowniki/dma.h jadro/mm/pamiec.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

usb.o: sterowniki/usb/usb.cpp sterowniki/usb/usb.h sterowniki/usb/xhci.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

xhci.o: sterowniki/usb/xhci.cpp sterowniki/usb/xhci.h sterowniki/usb/xhci_ring.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

xhci_ring.o: sterowniki/usb/xhci_ring.cpp sterowniki/usb/xhci_ring.h sterowniki/usb/xhci_trb.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

usb_hid.o: sterowniki/usb/usb_hid.cpp sterowniki/usb/usb_hid.h sterowniki/wejscie/input_device.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

pci.o: sterowniki/pci/pci.cpp sterowniki/pci/pci.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

virtqueue.o: sterowniki/virtio/virtqueue.cpp sterowniki/virtio/virtqueue.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

virtio_pci.o: sterowniki/virtio/virtio_pci.cpp sterowniki/virtio/virtio_pci.h sterowniki/virtio/virtqueue.h sterowniki/pci/pci.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

virtio_gpu.o: sterowniki/virtio/virtio_gpu.cpp sterowniki/virtio/virtio_gpu.h sterowniki/virtio/virtio_pci.h sterowniki/virtio/virtqueue.h sterowniki/pci/pci.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

virtio_rng.o: sterowniki/virtio/virtio_rng.cpp sterowniki/virtio/virtio_rng.h sterowniki/virtio/virtio_pci.h sterowniki/virtio/virtqueue.h sterowniki/pci/pci.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

virtio_blk.o: sterowniki/virtio/virtio_blk.cpp sterowniki/virtio/virtio_blk.h sterowniki/virtio/virtio_pci.h sterowniki/virtio/virtqueue.h sterowniki/pci/pci.h sterowniki/magazyn/blokowy.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

virtio_net.o: sterowniki/virtio/virtio_net.cpp sterowniki/virtio/virtio_net.h sterowniki/virtio/virtio_pci.h sterowniki/virtio/virtqueue.h sterowniki/pci/pci.h sterowniki/siec/network_device.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

virtio_input.o: sterowniki/virtio/virtio_input.cpp sterowniki/virtio/virtio_input.h sterowniki/virtio/virtio_pci.h sterowniki/virtio/virtqueue.h sterowniki/pci/pci.h sterowniki/wejscie/input_device.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

ahci.o: sterowniki/magazyn/ahci.cpp sterowniki/magazyn/ahci.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

blokowy.o: sterowniki/magazyn/blokowy.cpp sterowniki/magazyn/blokowy.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

e1000.o: sterowniki/siec/e1000.cpp sterowniki/siec/e1000.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

network_device.o: sterowniki/siec/network_device.cpp sterowniki/siec/network_device.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

klawiatura.o: sterowniki/wejscie/klawiatura.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

mysz.o: sterowniki/wejscie/mysz.cpp
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

input_device.o: sterowniki/wejscie/input_device.cpp sterowniki/wejscie/input_device.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

acpi.o: sterowniki/platforma/acpi.cpp sterowniki/platforma/acpi.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

apic.o: sterowniki/platforma/apic.cpp sterowniki/platforma/apic.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

grafika.o: sterowniki/grafika/grafika.cpp sterowniki/grafika/grafika.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

zegar-rtc.o: sterowniki/czas/zegar-rtc.cpp sterowniki/czas/zegar-rtc.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

# ============================================================================
# 11. BIBLIOTEKA GUI RING 3
# ============================================================================

stack_protector.o: jadro/mm/stack_protector.cpp jadro/mm/stack_protector.h jadro/mm/stos_jadra.h jadro/bws/scheduler.h
	$(CXX) $(KERNEL_CXXFLAGS) -fno-stack-protector -c $< -o $@

ring3_ssp.o: jadro/mm/ring3_ssp.cpp jadro/mm/stack_protector.h jadro/bws/bws_api.h
	$(CXX) $(RING3_FLAGS) -fno-stack-protector -Os -ffunction-sections -fdata-sections -c $< -o $@

# BSF 2.0 text layout (UAX #9, OpenType GSUB/GPOS, shared layout). Ring 3
# only; no libc mem* symbols exist there, so loop->memcpy idioms are disabled.
# Host builds link the static Unicode blob; Ring 3 fetches it via BWS 51/2.
BSF2_CORE := bsf/unicode_props.cpp bsf/bidi.cpp bsf/otl.cpp bsf/shape.cpp bsf/layout.cpp
BSF2_SOURCES := $(BSF2_CORE) bsf/unicode_layout_static.cpp
BSF2_HEADERS := bsf/text.h bsf/otl.h bsf/shape.h bsf/layout.h bsf/bsf.h bsf/unicode_layout.h bsf/unicode_layout_index.h
BSF2_OBJECTS := bsf2_props.o bsf2_bidi.o bsf2_otl.o bsf2_shape.o bsf2_layout.o bsf2_unicode_bws.o
BSF2_FLAGS = $(RING3_FLAGS) -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fno-tree-loop-distribute-patterns -Os -fstack-usage
bsf2_unicode_bws.o: bsf/unicode_layout_bws.cpp $(BSF2_HEADERS) jadro/gui/bursztyn_gui.h
	$(CXX) $(BSF2_FLAGS) -c $< -o $@
bsf2_props.o: bsf/unicode_props.cpp $(BSF2_HEADERS)
	$(CXX) $(BSF2_FLAGS) -c $< -o $@
bsf2_bidi.o: bsf/bidi.cpp $(BSF2_HEADERS)
	$(CXX) $(BSF2_FLAGS) -c $< -o $@
# BSF 2.2: GPOS VariationIndex deltas use the float ItemVariationStore code
# (same SSE policy as bsf_core.o).
bsf2_otl.o: bsf/otl.cpp $(BSF2_HEADERS)
	$(CXX) $(BSF2_FLAGS) -msse2 -mfpmath=sse -mno-avx -c $< -o $@
bsf2_shape.o: bsf/shape.cpp $(BSF2_HEADERS)
	$(CXX) $(BSF2_FLAGS) -c $< -o $@
bsf2_layout.o: bsf/layout.cpp $(BSF2_HEADERS)
	$(CXX) $(BSF2_FLAGS) -c $< -o $@
-include bsf2_props.d bsf2_bidi.d bsf2_otl.d bsf2_shape.d bsf2_layout.d

bursztyn_gui.o: bursztyn_gui_base.o bsf_core.o bsf_runtime.o bsf_bitmap.o $(BSF2_OBJECTS) ring3_ssp.o
	$(LD) -r bursztyn_gui_base.o bsf_core.o bsf_runtime.o bsf_bitmap.o $(BSF2_OBJECTS) ring3_ssp.o -o $@

# Legacy LTR-only GUI library (BSF_COMPLEX_TEXT=0), kept as an explicit
# per-app opt-out. Every app is embedded in the kernel image, which must end
# below 15 MiB (RING3_BASE - 1 MiB guard). Since the desktop sample BMPs moved
# to Multiboot2 modules (2026-11-11) there is room for the BSF 2.0 engine in
# every GUI app, so the list is empty: to opt an app out, add its *_tmp.o
# here AND link it with $(BSF_APP_GUI) instead of $(BSF_APP_GUI).
BSF_LTR_APPS_TMP :=
BSF_APP_GUI := bursztyn_gui.o
$(BSF_LTR_APPS_TMP): RING3_FLAGS += -DBSF_COMPLEX_TEXT=0
bursztyn_gui_base_ltr.o: jadro/gui/bursztyn_gui.cpp jadro/gui/bursztyn_gui.h bsf/runtime.h
	$(CXX) $(RING3_FLAGS) -DBSF_COMPLEX_TEXT=0 -Os -ffunction-sections -fdata-sections -c $< -o $@
bsf_runtime_ltr.o: bsf/runtime.cpp bsf/runtime.h bsf/config.h $(BSF2_HEADERS)
	$(CXX) $(RING3_FLAGS) -DBSF_COMPLEX_TEXT=0 -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -Os -fstack-usage -c $< -o $@
bursztyn_gui_ltr.o: bursztyn_gui_base_ltr.o bsf_core.o bsf_runtime_ltr.o bsf_bitmap.o ring3_ssp.o
	$(LD) -r bursztyn_gui_base_ltr.o bsf_core.o bsf_runtime_ltr.o bsf_bitmap.o ring3_ssp.o -o $@

bursztyn_gui_base.o: jadro/gui/bursztyn_gui.cpp jadro/gui/bursztyn_gui.h bsf/runtime.h
	$(CXX) $(RING3_FLAGS) -Os -ffunction-sections -fdata-sections -c $< -o $@

# Background resource workers/FPU probes have no font renderer.
bursztyn_gui_minimal_base.o: jadro/gui/bursztyn_gui.cpp jadro/gui/bursztyn_gui.h
	$(CXX) $(RING3_FLAGS) -UBSF_NATIVE -Os -ffunction-sections -fdata-sections -c $< -o $@

bursztyn_gui_minimal.o: bursztyn_gui_minimal_base.o ring3_ssp.o
	$(LD) -r bursztyn_gui_minimal_base.o ring3_ssp.o -o $@

BSF_CORE_INCLUDES := bsf/cff.inc bsf/variations.inc bsf/inflate.inc bsf/png.inc bsf/color.inc
bsf_core.o: bsf/bsf.cpp bsf/bsf.h bsf/vendor/stb_truetype.h $(BSF_CORE_INCLUDES)
	$(CXX) $(RING3_FLAGS) -msse2 -mfpmath=sse -mno-avx -Os -fstack-usage -c $< -o $@

bsf_runtime.o: bsf/runtime.cpp bsf/runtime.h bsf/config.h $(BSF2_HEADERS)
	$(CXX) $(RING3_FLAGS) -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -Os -fstack-usage -c $< -o $@

bsf_bitmap.o: bsf/bitmap.cpp bsf/runtime.h
	$(CXX) $(RING3_FLAGS) -Os -c $< -o $@

-include bursztyn_gui_base.d bsf_core.d bsf_runtime.d bsf_bitmap.d bursztyn_gui_minimal.d

# ============================================================================
# 12. SHELL .bur
# ============================================================================

shell_tmp.o: programy/shell/shell.cpp programy/shell/shell_terminal.h programy/shell/shell_context.h programy/shell/shell_sponsors.h jadro/rdzen/wersja_systemu.h jadro/gui/bursztyn_gui.h bursztyn_ui/czcionka.h bursztyn_ui/rysowanie.h bursztyn_ui/pasek_przewijania.h bursztyn_ui/menu_kontekstowe.h
	$(CXX) $(RING3_FLAGS) -I. -Os -fstack-usage -c $< -o $@

.PHONY: shellblob.o
shellblob.o: shell_blob.o

shell_blob.o: shell_tmp.o bsf_terminal.o bursztyn_gui.o programy/shell/shell_bsf_linker.ld
	$(LD) -T $(call bur_linker,programy/shell/shell_bsf_linker.ld) $(RING3_LDFLAGS) \
		shell_tmp.o bsf_terminal.o bursztyn_gui.o -o shell.elf
	$(BUR_CONVERT) shell.elf shell.bin
	$(PYTHON) narzedzia/kompresuj_blob.py shell.bin shell.bin.bz
	$(LD) -r -b binary shell.bin.bz -o shell_blob.o

# ============================================================================
# 13. PRZEGLADARKA HUSSAR .bur
# ============================================================================

HUSARZ_DEBUG ?= 0
HUSARZ_RESOURCE_DEBUG ?= $(HUSARZ_DEBUG)
HUSARZ_PERF ?= 0
BSF_PROFILE ?= 0
.PHONY: bsf-profile-config-force
.bsf-test/profile-build-config: bsf-profile-config-force
	@mkdir -p .bsf-test
	@$(PYTHON) -c "from pathlib import Path; p=Path('$@'); v='profile=$(BSF_PROFILE)'; p.write_text(v) if not p.exists() or p.read_text()!=v else None"
menedzer_okien_tmp.o: .bsf-test/profile-build-config
.PHONY: husarz-build-config-force
.husarz-test/build-config: husarz-build-config-force
	@mkdir -p .husarz-test
	@$(PYTHON) -c "from pathlib import Path; p=Path('$@'); v='debug=$(HUSARZ_RESOURCE_DEBUG) perf=$(HUSARZ_PERF)'; p.write_text(v) if not p.exists() or p.read_text()!=v else None"
przegladarka_tmp.o husarz_worker_tmp.o: .husarz-test/build-config jadro/siec/http_target.h
tls.o: jadro/siec/http_target.h
przegladarka_tmp.o: programy/przegladarka/przegladarka.cpp Makefile programy/http_kody.h jadro/gui/bursztyn_gui.h $(wildcard bursztyn_ui/*.h) $(wildcard programy/husarz/*.h) $(wildcard programy/husarz/*.inc)
	$(CXX) $(RING3_FLAGS) -msse2 -mfpmath=sse -mno-avx -fcoroutines -fcheck-new -DHUSARZ_DEBUG_RESOURCES=$(HUSARZ_RESOURCE_DEBUG) -DHUSARZ_PERF=$(HUSARZ_PERF) -I. -Os -fstack-usage -ffunction-sections -fdata-sections -c $< -o $@

przegladarka_blob.o: przegladarka_tmp.o bursztyn_gui.o image_ring3.o btp_ring3.o $(PRZEGLADARKA_LINKER)
	$(LD) --gc-sections -T $(call bur_linker,$(PRZEGLADARKA_LINKER)) $(RING3_LDFLAGS) \
		przegladarka_tmp.o bursztyn_gui.o image_ring3.o btp_ring3.o -o przegladarka.elf
	$(BUR_CONVERT) przegladarka.elf przegladarka.bin
	$(PYTHON) narzedzia/kompresuj_blob.py przegladarka.bin przegladarka.bin.bz
	$(LD) -r -b binary przegladarka.bin.bz -o przegladarka_blob.o

husarz_worker_tmp.o: programy/przegladarka/przegladarka.cpp Makefile $(wildcard programy/husarz/*.h) $(wildcard programy/husarz/*.inc)
	$(CXX) $(RING3_FLAGS) -msse2 -mfpmath=sse -mno-avx -fcoroutines -fcheck-new -DHUSARZ_DEBUG_RESOURCES=$(HUSARZ_RESOURCE_DEBUG) -DHUSARZ_PERF=$(HUSARZ_PERF) -DHUSARZ_WORKER_ONLY=1 -Wno-unused-function -I. -Os -fstack-usage -ffunction-sections -fdata-sections -c $< -o $@

# BSF 2.2: the resource worker decodes WOFF/WOFF2 (web fonts are parsed in
# this separate low-privilege process; Brotli is linked nowhere else).
# Vendored Brotli decoder (bsf/vendor/brotli, v1.1.0, MIT) — WOFF2 only.
BROTLI_DEC_SOURCES := $(wildcard bsf/vendor/brotli/dec/*.c) $(addprefix bsf/vendor/brotli/common/,constants.c context.c dictionary.c platform.c shared_dictionary.c transform.c)
RING3_CFLAGS = $(filter-out -std=gnu++17 -fno-rtti -fno-threadsafe-statics -fcheck-new $(WARN_CXX),$(RING3_FLAGS)) -std=gnu11 -w
BROTLI_RING3_OBJECTS := $(patsubst bsf/vendor/brotli/%.c,.ring3-brotli/%.o,$(BROTLI_DEC_SOURCES))
.ring3-brotli/%.o: bsf/vendor/brotli/%.c $(TOOLCHAIN_CONFIG)
	@mkdir -p $(dir $@)
	$(CC) $(RING3_CFLAGS) -Ibsf/vendor/brotli/include -Os -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -c $< -o $@
webfont_ring3.o: bsf/webfont.cpp bsf/webfont.h bsf/bsf.h
	$(CXX) $(RING3_FLAGS) -Ibsf/vendor/brotli/include -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -Os -c $< -o $@
HUSARZ_WORKER_FONT_OBJECTS := bsf_core.o webfont_ring3.o $(BROTLI_RING3_OBJECTS)
husarz_worker_blob.o: husarz_worker_tmp.o bursztyn_gui_minimal.o image_ring3.o btp_ring3.o $(HUSARZ_WORKER_FONT_OBJECTS) $(PRZEGLADARKA_LINKER)
	$(LD) --defsym=HUSARZ_WORKER_BUILD=1 --gc-sections -T $(call bur_linker,$(PRZEGLADARKA_LINKER)) $(RING3_LDFLAGS) husarz_worker_tmp.o bursztyn_gui_minimal.o image_ring3.o btp_ring3.o $(HUSARZ_WORKER_FONT_OBJECTS) -o husarz_worker.elf
	$(BUR_CONVERT) husarz_worker.elf husarz_worker.bin
	$(PYTHON) narzedzia/kompresuj_blob.py husarz_worker.bin husarz_worker.bin.bz
	$(LD) -r -b binary husarz_worker.bin.bz -o husarz_worker_blob.o

# ============================================================================
# 14. NOTATNIK .bur
# ============================================================================

notatnik_tmp.o: programy/notatnik/notatnik.cpp jadro/gui/bursztyn_gui.h $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -I. -Os -ffunction-sections -fdata-sections -c $< -o $@

notatnik_blob.o: notatnik_tmp.o bursztyn_gui.o $(NOTATNIK_LINKER)
	$(LD) --gc-sections -T $(call bur_linker,$(NOTATNIK_LINKER)) $(RING3_LDFLAGS) \
		notatnik_tmp.o bursztyn_gui.o -o notatnik.elf
	$(BUR_CONVERT) notatnik.elf notatnik.bin
	$(PYTHON) narzedzia/kompresuj_blob.py notatnik.bin notatnik.bin.bz
	$(LD) -r -b binary notatnik.bin.bz -o notatnik_blob.o

# ============================================================================
# 15. EKSPLORATOR PLIKOW .bur
# ============================================================================

eksplorator_tmp.o: programy/eksplorator/eksplorator-plikow.cpp jadro/gui/desktop_entries.h jadro/gui/bursztyn_gui.h jadro/gui/plik_popup_ui.h jadro/gui/plik_operacje_ui.h $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -Os -ffunction-sections -fdata-sections -fstack-usage -c $< -o $@

eksplorator_blob.o: eksplorator_tmp.o bursztyn_gui.o $(EKSPLORATOR_LINKER)
	$(LD) -T $(call bur_linker,$(EKSPLORATOR_LINKER)) $(RING3_LDFLAGS) \
		eksplorator_tmp.o bursztyn_gui.o -o eksplorator.elf
	$(BUR_CONVERT) eksplorator.elf eksplorator.bin
	$(PYTHON) narzedzia/kompresuj_blob.py eksplorator.bin eksplorator.bin.bz
	$(LD) -r -b binary eksplorator.bin.bz -o eksplorator_blob.o

# ============================================================================
# 16. KALKULATOR .bur
# ============================================================================

kalkulator_tmp.o: programy/kalkulator/kalkulator.cpp jadro/gui/bursztyn_gui.h $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -I. -Os -ffunction-sections -fdata-sections -c $< -o $@

kalkulator_blob.o: kalkulator_tmp.o $(BSF_APP_GUI) $(KALKULATOR_LINKER)
	$(LD) --gc-sections -T $(call bur_linker,$(KALKULATOR_LINKER)) $(RING3_LDFLAGS) \
		kalkulator_tmp.o $(BSF_APP_GUI) -o kalkulator.elf
	$(BUR_CONVERT) kalkulator.elf kalkulator.bin
	$(PYTHON) narzedzia/kompresuj_blob.py kalkulator.bin kalkulator.bin.bz
	$(LD) -r -b binary kalkulator.bin.bz -o kalkulator_blob.o

# Test
test_tmp.o: programy/test/test.cpp jadro/gui/bursztyn_gui.h $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -I. -Os -ffunction-sections -fdata-sections -c $< -o $@

test_blob.o: test_tmp.o ekran_format_ring3.o btp_ring3.o $(BSF_APP_GUI) programy/test/test_linker.ld
	$(LD) --gc-sections -T $(call bur_linker,programy/test/test_linker.ld) $(RING3_LDFLAGS) \
		test_tmp.o ekran_format_ring3.o btp_ring3.o $(BSF_APP_GUI) -o test.elf
	$(BUR_CONVERT) test.elf test.bin
	$(PYTHON) narzedzia/kompresuj_blob.py test.bin test.bin.bz
	$(LD) -r -b binary test.bin.bz -o test_blob.o

# BursztynUI Demo
demo_ui_tmp.o: programy/demo_ui/demo_ui.cpp jadro/gui/bursztyn_gui.h $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -Os -ffunction-sections -fdata-sections -c $< -o $@

demo_ui_blob.o: demo_ui_tmp.o $(BSF_APP_GUI) programy/demo_ui/demo_ui_linker.ld
	$(LD) --gc-sections -T $(call bur_linker,programy/demo_ui/demo_ui_linker.ld) $(RING3_LDFLAGS) \
		demo_ui_tmp.o $(BSF_APP_GUI) -o demo_ui.elf
	$(BUR_CONVERT) demo_ui.elf demo_ui.bin
	$(PYTHON) narzedzia/kompresuj_blob.py demo_ui.bin demo_ui.bin.bz
	$(LD) -r -b binary demo_ui.bin.bz -o demo_ui_blob.o

# BursztynUI Kontrolki 2
kontrolki2_tmp.o: programy/kontrolki2/kontrolki2.cpp jadro/gui/bursztyn_gui.h $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -Os -ffunction-sections -fdata-sections -c $< -o $@

kontrolki2_blob.o: kontrolki2_tmp.o $(BSF_APP_GUI) programy/demo_ui/demo_ui_linker.ld
	$(LD) --gc-sections -T $(call bur_linker,programy/demo_ui/demo_ui_linker.ld) $(RING3_LDFLAGS) \
		kontrolki2_tmp.o $(BSF_APP_GUI) -o kontrolki2.elf
	$(BUR_CONVERT) kontrolki2.elf kontrolki2.bin
	$(PYTHON) narzedzia/kompresuj_blob.py kontrolki2.bin kontrolki2.bin.bz
	$(LD) -r -b binary kontrolki2.bin.bz -o kontrolki2_blob.o

# BursztynUI Kontrolki 3. Zaleznosc wildcard wymusza przebudowe aplikacji
# po zmianie dowolnej publicznej kontrolki; analogiczna zaleznosc test_tmp.o
# znajduje sie powyzej.
kontrolki3tmp.o: programy/kontrolki3/kontrolki3.cpp jadro/gui/bursztyn_gui.h $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -I. -Os -ffunction-sections -fdata-sections -c $< -o $@

kontrolki3blob.o: kontrolki3tmp.o $(BSF_APP_GUI) programy/kontrolki3/kontrolki3_linker.ld
	$(LD) --gc-sections -T $(call bur_linker,programy/kontrolki3/kontrolki3_linker.ld) $(RING3_LDFLAGS) \
		kontrolki3tmp.o $(BSF_APP_GUI) -o kontrolki3.elf
	$(BUR_CONVERT) kontrolki3.elf kontrolki3.bin
	$(PYTHON) narzedzia/kompresuj_blob.py kontrolki3.bin kontrolki3.bin.bz
	$(LD) -r -b binary kontrolki3.bin.bz -o kontrolki3blob.o

# BursztynUI Kontrolki 4 - Showroom nowych komponentow retained-mode.
kontrolki4tmp.o: programy/kontrolki4/kontrolki4.cpp jadro/gui/bursztyn_gui.h $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -I. -Os -ffunction-sections -fdata-sections -c $< -o $@

kontrolki4blob.o: kontrolki4tmp.o $(BSF_APP_GUI) programy/kontrolki4/kontrolki4_linker.ld
	$(LD) --gc-sections -T $(call bur_linker,programy/kontrolki4/kontrolki4_linker.ld) $(RING3_LDFLAGS) \
		kontrolki4tmp.o $(BSF_APP_GUI) -o kontrolki4.elf
	$(BUR_CONVERT) kontrolki4.elf kontrolki4.bin
	$(PYTHON) narzedzia/kompresuj_blob.py kontrolki4.bin kontrolki4.bin.bz
	$(LD) -r -b binary kontrolki4.bin.bz -o kontrolki4blob.o


# Logo systemu logo.png
logo_png_blob.o: obrazy/logo.png
	$(LD) -r -b binary obrazy/logo.png -o logo_png_blob.o

# Maska pokrycia logotypu dla ekranu powitalnego. Jadro nie dekoduje PNG na
# sciezce startu: naglowek jest generowany z obrazy/logo.png i wersjonowany.
LOGO_MASKA_H := jadro/gui/logo_maska_dane.h
$(LOGO_MASKA_H): obrazy/logo.png narzedzia/generuj_maske_logo.py
	$(PYTHON) narzedzia/generuj_maske_logo.py --zrodlo obrazy/logo.png --wyjscie $@

# Maski napisow ekranu powitalnego. Jadro nie parsuje TTF/OTF w Ring 0, a ekran
# startuje przed systemem plikow: kontury Noto Sans sa rasteryzowane podczas
# budowania rasteryzatorem BSF (stb_truetype); naglowek jest wersjonowany.
NAPISY_POWITANIA_H := jadro/gui/napisy_powitania_dane.h
NAPISY_POWITANIA_CZCIONKA := czcionki/otf/NotoSans-Regular.otf
# Kompilator hosta generatora (Faza 6-S.4-R): domyslnie HOST_CXX; np. make NAPISY_POWITANIA_HOSTCXX=g++-13.
NAPISY_POWITANIA_HOSTCXX ?= $(HOST_CXX)
$(NAPISY_POWITANIA_H): $(NAPISY_POWITANIA_CZCIONKA) narzedzia/generuj_napisy_powitania.cpp bsf/vendor/stb_truetype.h
	@mkdir -p .wm-test
	$(NAPISY_POWITANIA_HOSTCXX) -std=c++17 -O2 -I. -Wno-unused-function narzedzia/generuj_napisy_powitania.cpp -o .wm-test/generuj-napisy-powitania
	.wm-test/generuj-napisy-powitania --czcionka $(NAPISY_POWITANIA_CZCIONKA) --wyjscie $@




# Okno informacyjne (okna podrzedne BursztynUI; uruchamiane wylacznie przez BWS 101)
OKNO_INFORMACYJNE_LINKER := programy/okno_informacyjne/okno_informacyjne_linker.ld
okno_informacyjne_tmp.o: programy/okno_informacyjne/okno_informacyjne.cpp bursztyn_ui/okno_podrzedne.h bursztyn_ui/tresc_uklad.h jadro/gui/bursztyn_gui.h $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -I. -Os -ffunction-sections -fdata-sections -c $< -o $@

okno_informacyjne_blob.o: okno_informacyjne_tmp.o $(BSF_APP_GUI) $(OKNO_INFORMACYJNE_LINKER)
	$(LD) --gc-sections -T $(call bur_linker,$(OKNO_INFORMACYJNE_LINKER)) $(RING3_LDFLAGS) \
		okno_informacyjne_tmp.o $(BSF_APP_GUI) -o okno_informacyjne.elf
	$(BUR_CONVERT) okno_informacyjne.elf okno_informacyjne.bin
	$(PYTHON) narzedzia/kompresuj_blob.py okno_informacyjne.bin okno_informacyjne.bin.bz
	$(LD) -r -b binary okno_informacyjne.bin.bz -o okno_informacyjne_blob.o

# Snake (BursztynUI)
SNAKE_LINKER := gry/snake/snake_linker.ld
snake_tmp.o: gry/snake/snake.cpp gry/snake/snake_logika.h jadro/gui/bursztyn_gui.h $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -I. -Os -ffunction-sections -fdata-sections -c $< -o $@

snake_blob.o: snake_tmp.o $(BSF_APP_GUI) $(SNAKE_LINKER)
	$(LD) --gc-sections -T $(call bur_linker,$(SNAKE_LINKER)) $(RING3_LDFLAGS) \
		snake_tmp.o $(BSF_APP_GUI) -o snake.elf
	$(BUR_CONVERT) snake.elf snake.bin
	$(PYTHON) narzedzia/kompresuj_blob.py snake.bin snake.bin.bz
	$(LD) -r -b binary snake.bin.bz -o snake_blob.o

# Przegladarka Obrazow (BursztynUI + silnik BMP w silnik_obrazu.h)
PRZEGLADARKA_OBRAZOW_LINKER := programy/przegladarka-obrazow/przegladarka_obrazow_linker.ld
podglad_jpeg_ring3.o: obrazy/podglad_jpeg.cpp obrazy/podglad_jpeg.h obrazy/dekoder_obrazu.h
	$(CXX) $(RING3_FLAGS) -O2 -ffunction-sections -fdata-sections -Wno-unused-function -Wno-unused-parameter -c $< -o $@

przegladarka_obrazow_tmp.o: programy/przegladarka-obrazow/przegladarka-obrazow.cpp programy/przegladarka-obrazow/silnik_obrazu.h programy/przegladarka-obrazow/galeria.h programy/przegladarka-obrazow/powiekszenie.h obrazy/dekoder_obrazu.h obrazy/podglad_jpeg.h jadro/gui/bursztyn_gui.h $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -I. -Iprogramy/przegladarka-obrazow -Os -ffunction-sections -fdata-sections -c $< -o $@

przegladarka_obrazow_blob.o: przegladarka_obrazow_tmp.o btp_ring3.o image_ring3.o podglad_jpeg_ring3.o $(BSF_APP_GUI) $(PRZEGLADARKA_OBRAZOW_LINKER)
	$(LD) --gc-sections -T $(call bur_linker,$(PRZEGLADARKA_OBRAZOW_LINKER)) $(RING3_LDFLAGS) \
		przegladarka_obrazow_tmp.o btp_ring3.o image_ring3.o podglad_jpeg_ring3.o $(BSF_APP_GUI) -o przegladarka_obrazow.elf
	$(BUR_CONVERT) przegladarka_obrazow.elf przegladarka_obrazow.bin
	$(PYTHON) narzedzia/kompresuj_blob.py przegladarka_obrazow.bin przegladarka_obrazow.bin.bz
	$(LD) -r -b binary przegladarka_obrazow.bin.bz -o przegladarka_obrazow_blob.o

# Aktualizacje Systemu
aktualizacje_tmp.o: programy/aktualizacje/aktualizacje.cpp programy/aktualizacje/okno.h jadro/gui/bursztyn_gui.h jadro/bws/bws_ota.h $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -Os -c $< -o $@

aktualizacje_blob.o: aktualizacje_tmp.o bursztyn_gui.o $(AKTUALIZACJE_LINKER)
	$(LD) -T $(call bur_linker,$(AKTUALIZACJE_LINKER)) $(RING3_LDFLAGS) \
		aktualizacje_tmp.o bursztyn_gui.o -o aktualizacje.elf
	$(BUR_CONVERT) aktualizacje.elf aktualizacje.bin
	$(PYTHON) narzedzia/kompresuj_blob.py aktualizacje.bin aktualizacje.bin.bz
	$(LD) -r -b binary aktualizacje.bin.bz -o aktualizacje_blob.o


# Test dźwięku — diagnostyka HDA
BURSZTYNDIAGTESTDZWIEKU ?= 0
ifeq ($(BURSZTYNDIAGTESTDZWIEKU),1)
KERNEL_CXXFLAGS += -DBURSZTYNDIAGTESTDZWIEKU=1
RING3_FLAGS += -DBURSZTYNDIAGTESTDZWIEKU=1
endif

test_dzwieku_tmp.o: programy/test_dzwieku/test_dzwieku.cpp jadro/gui/bursztyn_gui.h jadro/bws/bws_hda_diag.h jadro/bws/bws_czcionka.h jadro/gui/test_dzwieku_trace.h \
		sterowniki/dzwiek/hda_diag_format.h jadro/rdzen/wersja_systemu.h $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -Os -fstack-usage -c $< -o $@

test_dzwieku_blob.o: test_dzwieku_tmp.o $(BSF_APP_GUI) programy/test_dzwieku/test_dzwieku_linker.ld testy/test_dzwieku_size.py
	$(LD) $(BUR_ORPHANS) -T $(call bur_linker,programy/test_dzwieku/test_dzwieku_linker.ld) $(RING3_LDFLAGS) \
		test_dzwieku_tmp.o $(BSF_APP_GUI) -o test_dzwieku.elf
	$(BUR_CONVERT) test_dzwieku.elf test_dzwieku.bin
	$(PYTHON) testy/test_dzwieku_size.py test_dzwieku.bin
	$(PYTHON) narzedzia/kompresuj_blob.py test_dzwieku.bin test_dzwieku.bin.bz
	$(LD) -r -b binary test_dzwieku.bin.bz -o test_dzwieku_blob.o

ustawienia_tmp.o: programy/ustawienia/ustawienia.cpp $(wildcard programy/ustawienia/*.h) $(wildcard bursztyn_ui/*.h) bsf/runtime.h
	$(CXX) $(RING3_FLAGS) -Os -fstack-usage -c $< -o $@

ustawienia_blob.o: ustawienia_tmp.o bursztyn_gui.o $(USTAWIENIA_LINKER)
	$(LD) --gc-sections -T $(call bur_linker,$(USTAWIENIA_LINKER)) $(RING3_LDFLAGS) ustawienia_tmp.o bursztyn_gui.o -o ustawienia.elf
	$(BUR_CONVERT) ustawienia.elf ustawienia.bin
	$(LD) -r -b binary ustawienia.bin -o $@

# REPRO (tylko diagnostyka BWS2/BWS46)
repro_tmp.o: programy/repro/repro.cpp jadro/gui/bursztyn_gui.h
	$(CXX) $(RING3_FLAGS) -c $< -o $@

repro_blob.o: repro_tmp.o $(BSF_APP_GUI) programy/repro/repro_linker.ld
	$(LD) -T $(call bur_linker,programy/repro/repro_linker.ld) $(RING3_LDFLAGS) \
		repro_tmp.o $(BSF_APP_GUI) -o repro.elf
	$(BUR_CONVERT) repro.elf repro.bin
	$(PYTHON) narzedzia/kompresuj_blob.py repro.bin repro.bin.bz
	$(LD) -r -b binary repro.bin.bz -o repro_blob.o

# ============================================================================
# 16. MENEDZER OKIEN .bur
# ============================================================================

menedzer_okien_tmp.o: programy/menedzer_okien/menedzer_okien.cpp jadro/gui/desktop_entries.h jadro/gui/desktop_layout_settings.h jadro/gui/desktop_layout.h jadro/gui/bursztyn_gui.h jadro/gui/ui_skala.h jadro/gui/pulpit_geometria.h obrazy/png_dekoder.h jadro/gui/plik_popup_ui.h jadro/gui/plik_operacje_ui.h jadro/gui/zasobnik.h jadro/gui/zasobnik_panele.h jadro/bws/zasobnik_api.h $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -I. -DBSF_PROFILE=$(BSF_PROFILE) -Os -fstack-usage -c $< -o $@

menedzer_okien_blob.o: menedzer_okien_tmp.o bursztyn_gui.o ikona_png_ring3.o image_png_ring3.o btp_ring3.o $(MENEDZER_OKIEN_LINKER)
	$(LD) -T $(call bur_linker,$(MENEDZER_OKIEN_LINKER)) $(RING3_LDFLAGS) \
		menedzer_okien_tmp.o bursztyn_gui.o ikona_png_ring3.o image_png_ring3.o btp_ring3.o -o menedzer_okien.elf
	$(BUR_CONVERT) menedzer_okien.elf menedzer_okien.bin
	$(PYTHON) narzedzia/kompresuj_blob.py menedzer_okien.bin menedzer_okien.bin.bz
	$(LD) -r -b binary menedzer_okien.bin.bz -o menedzer_okien_blob.o

# ============================================================================
# 17. DZWIEK WAV OSADZONY W JADRZE
# ============================================================================

dzwiek.wav:
	@echo "UWAGA: brak dzwiek.wav - tworze pusty plik zastepczy."
	@touch $@

dzwiek_blob.o: dzwiek.wav
	$(LD) -r -b binary $< -o $@

cytaty_blob.o: cytaty.txt
	$(LD) -r -b binary $< -o $@

sponsorzy_blob.o: dane/sponsorze/sponsorzy
	$(LD) -r -b binary $< -o $@

kernel.o aktualizacja.o: jadro/rdzen/wersja_systemu.h

# ============================================================================
# 18. LINKOWANIE JADRA
# ============================================================================

$(GRANICA_LD): jadro/mm/pamiec.h narzedzia/granica_obrazu_ld.py narzedzia/brb/granica_obrazu_kvm3v4.py
	$(PYTHON) narzedzia/granica_obrazu_ld.py jadro/mm/pamiec.h $@

# BOOT-SAFE (H2): obraz po linkowaniu przechodzi bramke granicy (PT_LOAD z BSS, zaokraglenie do strony, symbole
# __kernel_start/__kernel_end, limit z pamiec.h) ZANIM stanie sie celem $(KERNEL) - zaden konsument (ISO, CI,
# instalator) nie dostanie obrazu przekraczajacego kontrakt. Porazka usuwa obraz tymczasowy.
$(KERNEL): $(OBJS) jadro/arch/linker.ld $(GRANICA_LD) jadro/mm/pamiec.h narzedzia/brb/granica_obrazu_kvm3v4.py $(TOOLCHAIN_CONFIG)
	$(CXX) $(KERNEL_LDFLAGS) -o $@.tmp $(OBJS) -lgcc
	@$(PYTHON) narzedzia/brb/granica_obrazu_kvm3v4.py $@.tmp --pamiec-h jadro/mm/pamiec.h --wyjscie $(GRANICA_JSON) >/dev/null \
		|| { echo "[GRANICA] BLAD: obraz jadra narusza kontrakt granicy (szczegoly: $(GRANICA_JSON))"; rm -f $@.tmp; exit 1; }
	@mv -f $@.tmp $@
	@echo "[GRANICA] PASS: $(KERNEL) miesci sie w KERNEL_MAX_END_ALLOWED ($(GRANICA_JSON))"

# ============================================================================
# 19. KONTROLA MULTIBOOT2
# ============================================================================

check-kernel: $(KERNEL)
	@if command -v $(GRUB_FILE) >/dev/null 2>&1; then \
		if $(GRUB_FILE) --is-x86-multiboot2 $(KERNEL); then \
			echo "[OK] $(KERNEL) jest poprawnym obrazem Multiboot2."; \
		else \
			echo "[BLAD] GRUB nie rozpoznaje $(KERNEL) jako Multiboot2."; \
			exit 1; \
		fi; \
	else \
		echo "[UWAGA] Brak grub-file - pomijam dodatkowa walidacje Multiboot2."; \
	fi

# ============================================================================
# 20. ISO GRUB - STANDARD (BEZ MODULU 8K) + DEVELOPERSKIE ISO8K
# ============================================================================

#
# Standardowe i jedyne kanoniczne ISO (BursztynOS.iso)
# Zawiera dwa wpisy GRUB:
# 1. Bursztyn OS (domyslny, czysty start bez autostartu testow)
# 2. Bursztyn OS - testy automatyczne (multiboot2 bursztyn.test=automated)
#
# Zdjecia galerii (dane/zdjecia, nazwy moga zawierac spacje): odcisk listy plikow zamiast wildcard.
GALERIA_STAMP := .galeria.stamp
.PHONY: FORCE
$(GALERIA_STAMP): FORCE narzedzia/package_galeria.py
	@$(PYTHON) narzedzia/package_galeria.py --stamp $@

# Muzyka demonstracyjna dla Grajka (dane/muzyka -> modul muzyka.pak, tylko sesja Live) - WYLACZNIE NA ZADANIE.
# Domyslne ISO nie czyta prywatnej muzyki z dane/muzyka. Wlaczenie (test/demonstracja): make MUZYKA_W_ISO=1 iso.
# Zainstalowany system czyta muzyke z /dane/muzyka na dysku (Eksplorator, Bursztynowy Importer Plikow).
MUZYKA_W_ISO ?= 0
export MUZYKA_W_ISO
MUZYKA_STAMP := .muzyka.stamp
$(MUZYKA_STAMP): FORCE narzedzia/package_muzyka.py narzedzia/package_galeria.py
	@$(PYTHON) narzedzia/package_muzyka.py --stamp $@

$(GRUB_CFG): narzedzia/package_release_kernel.py narzedzia/package_release_notices.py $(KERNEL) ustawienia_blob.o $(TAPETY_PAK) .installer-build/BOOTX64.EFI Makefile narzedzia/package_bsf.py narzedzia/package_support.py narzedzia/package_power_icons.py narzedzia/package_galeria.py $(GALERIA_STAMP) narzedzia/package_muzyka.py $(MUZYKA_STAMP) $(wildcard ikonki/przycisk*.png) $(wildcard dane/sponsorze/*.txt) dane/programisci/programisci.txt dane/testerzy/testerzy.txt czcionki/ttf czcionki/otf $(shell $(PYTHON) -c 'from pathlib import Path; from narzedzia.bsf_release_assets import assets; print(" ".join(str(p) for p in assets(Path("."))))')
	@rm -rf $(ISO_DIR)
	@mkdir -p $(ISO_DIR)/boot/grub
	$(PYTHON) narzedzia/package_release_kernel.py $(KERNEL) $(ISO_DIR)/boot/system_operacyjny.bin $(OBJCOPY)
	$(PYTHON) narzedzia/package_release_notices.py $(ISO_DIR)
	@echo "[ISO] Kopiuje $(TAPETY_PAK) jako /boot/tapety.pak (modul Multiboot2)."
	@cp $(TAPETY_PAK) $(ISO_DIR)/boot/tapety.pak
	@mkdir -p $(ISO_DIR)/boot/installer
	@cp .installer-build/BOOTX64.EFI $(ISO_DIR)/boot/installer/BOOTX64.EFI
	@printf '%s\n' \
		'set timeout=3' \
		'set default=0' \
		'' \
		'menuentry "Bursztyn OS" {' \
		'    insmod all_video' \
		'    set gfxmode=1280x720x32' \
		'    set gfxpayload=keep' \
		'    multiboot2 /boot/system_operacyjny.bin bursztyn.refresh=$(BURSZTYN_REFRESH_HZ) bursztyn.video=$(BURSZTYN_VIDEO_MODE)' \
		'    module2 /boot/tapety.pak tapety.pak' \
		'    boot' \
		'}' \
		'' \
		'menuentry "Bursztyn OS - testy automatyczne" {' \
		'    insmod all_video' \
		'    set gfxmode=1280x720x32' \
		'    set gfxpayload=keep' \
		'    multiboot2 /boot/system_operacyjny.bin bursztyn.test=automated bursztyn.refresh=$(BURSZTYN_REFRESH_HZ) bursztyn.video=$(BURSZTYN_VIDEO_MODE)' \
		'    module2 /boot/tapety.pak tapety.pak' \
		'    boot' \
		'}' \
		'menuentry "Bursztyn OS - testy automatyczne (niszczacy test dysku)" {' \
		'    insmod all_video' \
		'    set gfxmode=1280x720x32' \
		'    set gfxpayload=keep' \
		'    multiboot2 /boot/system_operacyjny.bin bursztyn.test=automated bursztyn.test.diskdestructive=1 bursztyn.refresh=$(BURSZTYN_REFRESH_HZ) bursztyn.video=$(BURSZTYN_VIDEO_MODE)' \
		'    module2 /boot/tapety.pak tapety.pak' \
		'    boot' \
		'}' \
		'menuentry "Bursztyn OS Instalator" {' \
		'    insmod all_video' \
		'    set gfxmode=1280x720x32' \
		'    set gfxpayload=keep' \
		'    echo "Ladowanie jadra..."' \
		'    multiboot2 /boot/system_operacyjny.bin bursztyn.install=1 bursztyn.refresh=$(BURSZTYN_REFRESH_HZ) bursztyn.video=$(BURSZTYN_VIDEO_MODE)' \
		'    echo "Ladowanie zasobow instalatora..."' \
		'    module2 /boot/tapety.pak tapety.pak' \
		'    module2 /boot/installer/BOOTX64.EFI installer.efi' \
		'    module2 /boot/system_operacyjny.bin installer.kernel' \
		'    echo "Uruchamianie instalatora..."' \
		'    boot' \
		'}' \
		> $(GRUB_CFG)
	$(PYTHON) narzedzia/package_bsf.py $(ISO_DIR)
	$(PYTHON) narzedzia/package_support.py $(ISO_DIR)
	$(PYTHON) narzedzia/package_power_icons.py $(ISO_DIR)
	$(PYTHON) narzedzia/package_galeria.py $(ISO_DIR)
	$(PYTHON) narzedzia/package_muzyka.py $(ISO_DIR)

.installer-build/BOOTX64.EFI: narzedzia/instalator/grub-embedded.cfg Makefile
	@mkdir -p .installer-build
	grub-mkstandalone -O x86_64-efi --locales="" --fonts="" --modules="part_gpt fat loadenv test normal multiboot2 configfile search search_fs_file all_video gfxterm" -o $@ "boot/grub/grub.cfg=$<"

.PHONY: test-network-device test-e1000-qemu test-virtio-pci test-virtio-qemu test-virtio-blk-qemu test-virtio-net-qemu test-virtio-gpu-qemu test-virtio-input-qemu test-normal-boot test-diff-boot installer-unit-test installer-test run-installer test-aktualizacje test-rozruch test-aktualizacje-gui test-bur-loader test-aktualizacja-qemu test-rozruch-qemu test-ota audit-stos-jadra test-stos-jadra test-wspolbieznosc test-guard-page test-16k-bws84 test-motywy test-motywy-unit test-motywy-gui test-motywy-qemu test-notatnik-gui test-kalkulator-gui test-przegladarka-gui test-bursztyn-ui-polecenia test-kontrolki4 test-kontrolki4-qemu

test-network-device:
	@mkdir -p .nettest
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -Wpedantic $(HOST_INCLUDES) -DBURSZTYN_NET_HOST_TEST -fsanitize=address,undefined sterowniki/siec/network_device.cpp testy/test_network_device.cpp -o .nettest/test-network-device
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .nettest/test-network-device

test-e1000-qemu: iso
	$(PYTHON) testy/test_e1000_qemu.py

.PHONY: test-virtio-input-events
test-virtio-input-events:
	@mkdir -p .virtiotest
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -Wpedantic $(HOST_INCLUDES) -DBURSZTYN_VIRTIO_HOST_TEST -DBURSZTYN_PMM_HOST_TEST \
		-fsanitize=address,undefined -pthread \
		sterowniki/wejscie/input_device.cpp testy/test_virtio_input_events.cpp -o .virtiotest/test-virtio-input-events
	ASAN_OPTIONS=$(STARTUP_ASAN_OPTIONS) UBSAN_OPTIONS=halt_on_error=1 .virtiotest/test-virtio-input-events

test-virtio-pci:
	$(PYTHON) testy/test_input_boot_order.py
	@mkdir -p .virtiotest
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -Wpedantic $(HOST_INCLUDES) -DBURSZTYN_VIRTIO_HOST_TEST -DBURSZTYN_PMM_HOST_TEST -DBURSZTYN_DMA_HOST_TEST $(if $(filter 1 yes true,$(BURSZTYNDIAGVIRTIOINPUTINIT)),-DBURSZTYNDIAGVIRTIOINPUTINIT=1) $(if $(filter 1,$(BURSZTYNDIAGVIRTIOINPUTQEMU)),-DBURSZTYNDIAGVIRTIOINPUTQEMU=1) -fsanitize=address,undefined -pthread sterowniki/pci/pci.cpp jadro/mm/pmm.cpp sterowniki/dma.cpp sterowniki/virtio/virtio_pci.cpp sterowniki/virtio/virtqueue.cpp sterowniki/virtio/virtio_rng.cpp sterowniki/virtio/virtio_blk.cpp sterowniki/siec/network_device.cpp sterowniki/virtio/virtio_net.cpp sterowniki/virtio/virtio_gpu.cpp sterowniki/wejscie/input_device.cpp sterowniki/virtio/virtio_input.cpp sterowniki/usb/usb_hid.cpp sterowniki/wejscie/klawiatura.cpp testy/test_virtio_pci.cpp -o .virtiotest/test-virtio-pci
	$(PYTHON) narzedzia/skan_instrukcji_uprzywilejowanych.py .virtiotest/test-virtio-pci
	ASAN_OPTIONS=$(STARTUP_ASAN_OPTIONS) UBSAN_OPTIONS=halt_on_error=1 .virtiotest/test-virtio-pci

.PHONY: test-input-init-locks
test-input-init-locks:
	@mkdir -p .virtiotest
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -Wpedantic $(HOST_INCLUDES) -DBURSZTYN_LOCK_HOST_TEST -DBURSZTYN_PMM_HOST_TEST -DBURSZTYNDIAGVIRTIOINPUTINIT=1 -ffunction-sections -fdata-sections -fsanitize=address,undefined -pthread jadro/mm/heap.cpp jadro/mm/pmm.cpp sterowniki/pci/pci.cpp testy/test_input_init_locks.cpp -Wl,--gc-sections -o .virtiotest/test-input-init-locks
	ASAN_OPTIONS=$(STARTUP_ASAN_OPTIONS) UBSAN_OPTIONS=halt_on_error=1 .virtiotest/test-input-init-locks

test-virtio-qemu: $(CI_TEST_ISO)
	$(PYTHON) testy/test_virtio_qemu.py

test-virtio-blk-qemu: $(CI_TEST_ISO)
	$(PYTHON) testy/test_virtio_blk_qemu.py

test-virtio-net-qemu: $(CI_TEST_ISO)
	$(PYTHON) testy/test_virtio_net_qemu.py

test-virtio-gpu-qemu: $(CI_TEST_ISO)
	$(PYTHON) testy/test_virtio_gpu_qemu.py

test-virtio-input-qemu: $(CI_TEST_ISO)
	$(PYTHON) testy/test_virtio_input_qemu.py

test-normal-boot: iso
	$(PYTHON) testy/test_normal_boot_qemu.py

test-diff-boot: iso
	$(PYTHON) testy/test_diff_boot.py

test-kontrolki4:
	@mkdir -p .kontrolki4-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -Wall -Wextra -Wpedantic -fsanitize=address,undefined testy/test_kontrolki4.cpp -o .kontrolki4-test/test-k4
	ASAN_OPTIONS=detect_leaks=0 .kontrolki4-test/test-k4

test-kontrolki4-qemu: iso
	$(PYTHON) testy/test_kontrolki4_qemu.py

test-bursztyn-ui-polecenia:
	@mkdir -p .bursztyn-ui-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -Wall -Wextra -Wpedantic -fsanitize=address,undefined testy/test_bursztyn_ui_polecenia.cpp -o .bursztyn-ui-test/test-polecenia
	ASAN_OPTIONS=detect_leaks=0 .bursztyn-ui-test/test-polecenia

test-motywy-unit:
	@mkdir -p .motywytest
	$(HOST_CXX) -std=c++17 -O2 -Wall -Wextra $(HOST_INCLUDES) testy/test_motyw_host.cpp -o .motywytest/test_motyw_host
	.motywytest/test_motyw_host

test-motywy-gui:
	$(PYTHON) testy/test_motywy_gui.py

test-notatnik-gui: notatnik_blob.o
	$(PYTHON) testy/test_notatnik_gui.py

test-kalkulator-gui: kalkulator_blob.o
	$(PYTHON) testy/test_kalkulator_gui.py

test-przegladarka-gui: przegladarka_blob.o husarz_worker_blob.o
	$(PYTHON) testy/test_przegladarka_gui.py

test-motywy: test-motywy-unit test-motywy-gui test-notatnik-gui test-kalkulator-gui

test-motywy-qemu: $(CI_TEST_ISO) prepare-disk
	$(PYTHON) testy/test_motywy_qemu.py

test-16k-bws84:
	$(PYTHON) narzedzia/aktualizacje/test_16k_bws84_irq.py
test-bur-loader:
	$(PYTHON) testy/test_bur_loader.py
test-aktualizacje:
	$(PYTHON) narzedzia/aktualizacje/test_aktualizacje.py
test-rozruch:
	$(PYTHON) narzedzia/aktualizacje/test_rozruch.py
test-aktualizacje-gui:
	$(PYTHON) narzedzia/aktualizacje/test_gui_aktualizacje.py
test-aktualizacja-qemu: iso
	$(PYTHON) narzedzia/aktualizacje/qemu_aktualizacja_test.py $(QEMU_TEST_ARGS)
test-rozruch-qemu: test-aktualizacja-qemu
test-ota: test-bur-loader test-aktualizacje test-rozruch test-aktualizacje-gui test-aktualizacja-qemu
test-guard-page: iso
	$(PYTHON) testy/test_guard_page.py
# Audyt ramek stosu jadra: celowo NIE jest czescia normalnego `make`, poniewaz
# wymaga czystej diagnostycznej przebudowy wszystkich obiektow jadra.
# Sprawdza pelne pokrycie .su (w tym biblioteki/mbedtls), najwieksze ramki
# oraz funkcje o dynamicznym/nieznanym zuzyciu (nigdy liczone jako zero).
# Faza 4C-D: audyt ramek stosu BEZ niszczacego "rm -f *.o *.su" w korzeniu repozytorium. Swiezosc gwarantuje
# --sprawdz-swiezosc (.su nie moze byc starszy od swojego .o); brakujacy lub nieaktualny .su = blad z nazwa
# obiektu do przebudowania. Kontrola negatywna analizatora dziala wylacznie w izolowanym .stos-test/.
audit-stos-jadra:
	$(MAKE) $(KERNEL)
	$(PYTHON) narzedzia/analiza_stosu.py --dir . --makefile Makefile --fail-on-missing --sprawdz-swiezosc --max-frame 6144 --warn-frame 3072
test-stos-jadra: audit-stos-jadra
	$(PYTHON) testy/test_analiza_stosu.py .stos-test
test-wspolbieznosc:
	$(PYTHON) testy/test_wspolbieznosc.py
installer-unit-test:
	@mkdir -p .installertest
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra $(HOST_INCLUDES) -DBURSZTYN_PSF_HOST_TEST -fsanitize=address,undefined narzedzia/instalator/test_storage.cpp jadro/fs/storage_format.cpp jadro/fs/psf.cpp -o .installertest/test-storage
	ASAN_OPTIONS=detect_leaks=0 .installertest/test-storage
installer-test: iso installer-unit-test
	$(PYTHON) narzedzia/instalator/qemu_install.py test
run-installer: iso
	$(PYTHON) narzedzia/instalator/qemu_install.py run

instalator_tmp.o: programy/instalator/instalator.cpp jadro/gui/instalator_format.h $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -c $< -o $@
instalator_blob.o: instalator_tmp.o bursztyn_gui.o programy/instalator/instalator_linker.ld
	$(LD) --gc-sections -T $(call bur_linker,programy/instalator/instalator_linker.ld) $(RING3_LDFLAGS) instalator_tmp.o bursztyn_gui.o -o instalator.elf
	$(BUR_CONVERT) instalator.elf instalator.bin
	$(PYTHON) narzedzia/kompresuj_blob.py instalator.bin instalator.bin.bz
	$(LD) -r -b binary instalator.bin.bz -o $@

define BUILD_AND_VERIFY_ISO_COMMON
	$(GRUB_MKRESCUE) -o $@ $(ISO_DIR) --xorriso=$(XORRISO)
	$(PYTHON) narzedzia/verify_bsf_iso.py $@
	$(PYTHON) narzedzia/sprawdz_zaufanie_tozsamosci.py --kernel $(KERNEL) --iso $@
	@cmp -s $(TAPETY_PAK) $(ISO_DIR)/boot/tapety.pak || { echo "[TAPETY BUILD] BLAD: staging ISO nie jest identyczny z $(TAPETY_PAK)"; exit 1; }
	@rm -f $(TAPETY_ISO_CHECK)
	@$(XORRISO) -osirrox on -indev $@ -extract /boot/tapety.pak $(TAPETY_ISO_CHECK) >/dev/null 2>&1
	@cmp -s $(TAPETY_PAK) $(TAPETY_ISO_CHECK) || { echo "[TAPETY BUILD] BLAD: pakiet w ISO nie jest identyczny z $(TAPETY_PAK)"; exit 1; }
	@rm -f $(GRUB_ISO_CHECK)
	@$(XORRISO) -osirrox on -indev $@ -extract /boot/grub/grub.cfg $(GRUB_ISO_CHECK) >/dev/null 2>&1
	@cmp -s $(GRUB_CFG) $(GRUB_ISO_CHECK) || { echo "[TAPETY BUILD] BLAD: grub.cfg w ISO nie jest identyczny ze stagingiem"; exit 1; }
	@echo "[TAPETY BUILD] SHA256 host/staged/ISO:"
	@sha256sum $(TAPETY_PAK) $(ISO_DIR)/boot/tapety.pak $(TAPETY_ISO_CHECK)
	@echo "[TAPETY BUILD] Wpisy GRUB Multiboot2:"
	@grep -E 'multiboot2|module2.*tapety\.pak' $(GRUB_ISO_CHECK)
	@rm -f $(TAPETY_ISO_CHECK) $(GRUB_ISO_CHECK)
endef

$(ISO): check-kernel $(KERNEL) $(TAPETY_PAK) $(GRUB_CFG) narzedzia/verifyreleasemetadata.py
	$(BUILD_AND_VERIFY_ISO_COMMON)
	$(PYTHON) narzedzia/verifyreleasemetadata.py $@ --output $(RELEASE_AUDIT_REPORT)

iso: $(ISO)

$(ISO_DEV): check-kernel $(KERNEL) $(TAPETY_PAK) $(GRUB_CFG) narzedzia/verifyreleasemetadata.py narzedzia/verify_dev_iso_audit.py
	$(BUILD_AND_VERIFY_ISO_COMMON)
	$(PYTHON) narzedzia/verify_dev_iso_audit.py --iso $@ --report $(DEV_AUDIT_REPORT) --audit-script narzedzia/verifyreleasemetadata.py

iso-dev: $(ISO_DEV)

# Tymczasowy artefakt developerski/CI sluzacy wylacznie do bezobslugowego
# uruchomienia drugiego wpisu (bursztyn.test=automated) w QEMU bez oczekiwania na menu.
# Wykorzystuje dokladnie ten sam plik jadra $(KERNEL) co kanoniczny $(ISO).
$(CI_TEST_ISO): $(KERNEL) check-kernel $(GRUB_CFG) $(TAPETY_PAK)
	@mkdir -p $(CI_TEST_DIR)/boot/grub
	@cp $(KERNEL) $(CI_TEST_DIR)/boot/
	@cp $(TAPETY_PAK) $(CI_TEST_DIR)/boot/tapety.pak
	@printf '%s\n' \
		'set timeout=0' \
		'set default=0' \
		'' \
		'menuentry "Bursztyn OS - testy automatyczne" {' \
		'    insmod all_video' \
		'    set gfxmode=1280x720x32' \
		'    set gfxpayload=keep' \
		'    multiboot2 /boot/system_operacyjny.bin bursztyn.test=automated bursztyn.refresh=$(BURSZTYN_REFRESH_HZ) bursztyn.video=$(BURSZTYN_VIDEO_MODE)' \
		'    module2 /boot/tapety.pak tapety.pak' \
		'    boot' \
		'}' \
		> $(CI_TEST_DIR)/boot/grub/grub.cfg
	@$(GRUB_MKRESCUE) -o $@ $(CI_TEST_DIR) --xorriso=$(XORRISO) >/dev/null 2>&1
	@rm -rf $(CI_TEST_DIR)

$(CI_BLK_DESTRUCTIVE_ISO): $(KERNEL) check-kernel $(GRUB_CFG) $(TAPETY_PAK)
	@mkdir -p $(CI_BLK_DIR)/boot/grub
	@cp $(KERNEL) $(CI_BLK_DIR)/boot/
	@cp $(TAPETY_PAK) $(CI_BLK_DIR)/boot/tapety.pak
	@printf '%s\n' \
		'set timeout=0' \
		'set default=0' \
		'' \
		'menuentry "Bursztyn OS - testy automatyczne (niszczacy test dysku)" {' \
		'    insmod all_video' \
		'    set gfxmode=1280x720x32' \
		'    set gfxpayload=keep' \
		'    multiboot2 /boot/system_operacyjny.bin bursztyn.test=automated bursztyn.test.diskdestructive=1 bursztyn.refresh=$(BURSZTYN_REFRESH_HZ) bursztyn.video=$(BURSZTYN_VIDEO_MODE)' \
		'    module2 /boot/tapety.pak tapety.pak' \
		'    boot' \
		'}' \
		> $(CI_BLK_DIR)/boot/grub/grub.cfg
	@$(GRUB_MKRESCUE) -o $@ $(CI_BLK_DIR) --xorriso=$(XORRISO) >/dev/null 2>&1
	@rm -rf $(CI_BLK_DIR)

$(CI_DESTRUCTIVE_ONLY_ISO): $(KERNEL) check-kernel $(GRUB_CFG) $(TAPETY_PAK)
	@mkdir -p $(CI_DEST_ONLY_DIR)/boot/grub
	@cp $(KERNEL) $(CI_DEST_ONLY_DIR)/boot/
	@cp $(TAPETY_PAK) $(CI_DEST_ONLY_DIR)/boot/tapety.pak
	@printf '%s\n' \
		'set timeout=0' \
		'set default=0' \
		'' \
		'menuentry "Bursztyn OS - flaga niszczaca bez trybu automatycznego" {' \
		'    insmod all_video' \
		'    set gfxmode=1280x720x32' \
		'    set gfxpayload=keep' \
		'    multiboot2 /boot/system_operacyjny.bin bursztyn.test.diskdestructive=1 bursztyn.refresh=$(BURSZTYN_REFRESH_HZ) bursztyn.video=$(BURSZTYN_VIDEO_MODE)' \
		'    module2 /boot/tapety.pak tapety.pak' \
		'    boot' \
		'}' \
		> $(CI_DEST_ONLY_DIR)/boot/grub/grub.cfg
	@$(GRUB_MKRESCUE) -o $@ $(CI_DEST_ONLY_DIR) --xorriso=$(XORRISO) >/dev/null 2>&1
	@rm -rf $(CI_DEST_ONLY_DIR)

#
# Developerskie ISO 8K (BursztynOS_8k.iso) - dolacza modul Multiboot2 test8k.bmp oraz tapety.pak
#
check-test8k:
	@if [ ! -f "$(LARGE_TEST_BMP)" ]; then \
		echo "[BLAD] Brak pliku duzego obrazu testowego: $(LARGE_TEST_BMP)"; \
		echo "Umiesc obraz BMP pod sciezka obrazy/test8k.bmp (lub obrazy/2test.bmp) albo podaj LARGE_TEST_BMP=..."; \
		exit 1; \
	fi

$(GRUB8K_CFG): $(KERNEL) check-test8k $(TAPETY_PAK)
	@mkdir -p $(ISO8K_DIR)/boot/grub
	@cp $(KERNEL) $(ISO8K_DIR)/boot/
	@echo "[ISO-8K] Kopiuje $(LARGE_TEST_BMP) jako /boot/test8k.bmp (modul Multiboot2)."
	@cp "$(LARGE_TEST_BMP)" $(ISO8K_DIR)/boot/test8k.bmp
	@echo "[ISO-8K] Kopiuje $(TAPETY_PAK) jako /boot/tapety.pak (modul Multiboot2)."
	@cp $(TAPETY_PAK) $(ISO8K_DIR)/boot/tapety.pak
	@printf '%s\n' \
		'set timeout=0' \
		'set default=0' \
		'' \
		'menuentry "Bursztyn OS (8K Test)" {' \
		'    insmod all_video' \
		'    set gfxmode=1280x720x32' \
		'    set gfxpayload=keep' \
		'    multiboot2 /boot/system_operacyjny.bin bursztyn.refresh=$(BURSZTYN_REFRESH_HZ) bursztyn.video=$(BURSZTYN_VIDEO_MODE)' \
		'    module2 /boot/tapety.pak tapety.pak' \
		'    module2 /boot/test8k.bmp test8k.bmp' \
		'    boot' \
		'}' \
		> $(GRUB8K_CFG)

$(ISO8K): check-kernel check-test8k $(GRUB8K_CFG)
	$(GRUB_MKRESCUE) -o $@ $(ISO8K_DIR) --xorriso=$(XORRISO)

iso8k: $(ISO8K)

# ============================================================================
# 21. DYSK TESTOWY
# ============================================================================

$(VIRTUAL_DISK):
	$(QEMU_IMG) create -f raw $@ 4G

prepare-disk: $(VIRTUAL_DISK)
	@echo "[QEMU] Dysk przygotowany; bez zapisu zasobow pod surowe LBA."

ifneq ($(DEV_VIRTUAL_DISK),$(VIRTUAL_DISK))
$(DEV_VIRTUAL_DISK):
	$(QEMU_IMG) create -f raw $@ 4G
endif

prepare-disk-dev: $(DEV_VIRTUAL_DISK)
	@echo "[QEMU] Dysk deweloperski ($(DEV_VIRTUAL_DISK)) przygotowany; bez modyfikacji dysku uzytkownika ($(VIRTUAL_DISK))."

# ============================================================================
# 22. QEMU - PROFILE URUCHOMIENIOWE
# ============================================================================
#
# Domyslne cele `make run` i `make runuefi` uruchamiaja pelny, aktualny stos
# VirtIO Bursztyn OS:
#   - VirtIO-BLK
#   - VirtIO-NET
#   - VirtIO-RNG
#   - VirtIO-GPU 2D / virtio-vga
#   - VirtIO-INPUT (klawiatura + mysz)
#
# Cele *-legacy uruchamiaja system bez VirtIO:
#   - SATA AHCI
#   - Intel E1000
#   - STD VGA / Bochs VBE (oraz GOP podczas startu UEFI)
#   - domyslne PS/2 QEMU
#
# QEMU_DISPLAY_ARGS pozostaje puste domyslnie, aby Makefile nie wymagal GTK.
# Przydatny wariant developerski:
#   make runuefi QEMU_DISPLAY_ARGS="-display gtk,zoom-to-fit=off"
#

BURSZTYN_VIDEO_MODE ?= 1280x720
ifneq ($(filter 800x600 1024x768 1280x720 1280x800 1366x768 1600x900 1920x1080 2560x1440 3440x1440 3840x2160,$(BURSZTYN_VIDEO_MODE)),$(BURSZTYN_VIDEO_MODE))
$(error Unsupported BURSZTYN_VIDEO_MODE)
endif
BURSZTYN_REFRESH_HZ ?= 60
ifneq ($(filter 60 120 144 165 240,$(BURSZTYN_REFRESH_HZ)),$(BURSZTYN_REFRESH_HZ))
$(error BURSZTYN_REFRESH_HZ musi byc jedna z wartosci: 60, 120, 144, 165, 240)
endif

QEMUACCEL ?= tcg,thread=single
QEMU_ACCEL ?= $(QEMUACCEL)
QEMU_RAM ?= 2G
QEMU_SMP ?= 1
QEMUDISPLAYARGS ?= $(if $(strip $(QEMU_DISPLAY_ARGS)),$(QEMU_DISPLAY_ARGS),-display sdl)
# SDL2 (-display sdl) przy aktywnym IBus (XMODIFIERS=@im=ibus) oddaje klawisze tekstowe metodzie wprowadzania:
# dla AltGr+litera IBus zatwierdza gotowy znak (SDL_TEXTINPUT), a SDL NIE wysyla SDL_KEYDOWN litery. QEMU
# przekazuje gosciowi wylacznie KEYDOWN/KEYUP, wiec system dostawal sam AltGr bez litery (brak ą ć ę ł ń ó ś ź ż).
# Odciecie IBus tylko dla procesow uruchamianych przez make (nieistniejacy adres) przywraca surowe klawisze;
# pulpit hosta nadal uzywa IBus. Diagnoza: narzedzia/sdl_ime_probe.py. Wylaczenie: make QEMU_SDL_BEZ_IME=0 ...
QEMU_SDL_BEZ_IME ?= 1
ifeq ($(QEMU_SDL_BEZ_IME),1)
export IBUS_ADDRESS := unix:path=/nonexistent/bursztyn-qemu-bez-ibus
endif
QEMU_VIRTIO_XRES ?= 1280
QEMU_VIRTIO_YRES ?= 720

# Kontroler dzwieku GOSCIA: hda (domyslnie, wszystkie profile) albo ac97 - wylacznie do rozwoju sterownika AC97
# (np. make QEMU_GUEST_AUDIO=ac97 run-installed). AC97 zajmuje slot HDA; nigdy oba naraz.
QEMU_GUEST_AUDIO ?= hda
ifeq ($(QEMU_GUEST_AUDIO),ac97)
QEMU_GUEST_AUDIO_ARGS := -device AC97,audiodev=snd
else ifeq ($(QEMU_GUEST_AUDIO),hda)
QEMU_GUEST_AUDIO_ARGS := -device intel-hda -device hda-output,audiodev=snd
else
$(error QEMU_GUEST_AUDIO musi byc hda albo ac97)
endif

QEMUBASEARGS ?= \
	-machine pc,hpet=on \
	-cpu max \
	-accel $(QEMUACCEL) \
	-smp $(QEMU_SMP) \
	-m $(QEMU_RAM) \
	-audiodev alsa,id=snd \
	$(QEMU_GUEST_AUDIO_ARGS) \
	-serial stdio \
	$(QEMUDISPLAYARGS)

QEMU_BASE_ARGS := $(QEMUBASEARGS)

# Podsystem pamieci masowej QEMU
QEMU_DISK_DRIVE_FOR = -drive id=disk,file=$(1),format=raw,if=none
QEMU_DISK_DRIVE := $(call QEMU_DISK_DRIVE_FOR,$(VIRTUAL_DISK))
QEMU_VIRTIO_BLK := -device virtio-blk-pci,drive=disk,disable-legacy=on
QEMU_VIRTIO_BLK_BOOT := -device virtio-blk-pci,drive=disk,disable-legacy=on,bootindex=1

QEMU_AHCI_DISK := -device ich9-ahci,id=ahci -device ide-hd,drive=disk,bus=ahci.0,unit=0
QEMU_AHCI_DISK_BOOT := -device ich9-ahci,id=ahci -device ide-hd,drive=disk,bus=ahci.0,unit=0,bootindex=1

# Wspolne urzadzenia VirtIO (poza dyskiem)
QEMU_VIRTIO_COMMON_ARGS := \
	-netdev user,id=n1 \
	-device virtio-net-pci,netdev=n1,disable-legacy=on \
	-object rng-builtin,id=rng0 \
	-device virtio-rng-pci,rng=rng0,disable-legacy=on \
	-vga none \
	-device virtio-vga,disable-legacy=on,xres=$(QEMU_VIRTIO_XRES),yres=$(QEMU_VIRTIO_YRES) \
	-device virtio-keyboard-pci \
	-device virtio-mouse-pci \
	-device virtio-tablet-pci

# Wskaznik (docs/virtio-gpu-mouse-reliability-2026-11-11.md): podstawowym
# urzadzeniem jest bezwzgledny virtio-tablet-pci (dodany NA KONCU, BDF
# pozostalych 7 urzadzen bez zmian). Linuksowy frontend SDL 2.30 w trybie
# wzglednym przelicza ruch z bezwzglednego wskaznika hosta (VirtualBox/VMware,
# tablety, ekrany dotykowe) jako prev-cur w jednostkach urzadzenia, co daje
# odwrocony i przeskalowany ruch kursora. Z tabletem QEMU nie wchodzi w tryb
# wzgledny. Fallback: virtio-mouse-pci (wzgledna), potem PS/2 z i8042.

# Produkcyjny profil VirtIO 1.x Modern PCI (Live / CD / instalator).
# xres/yres sa jedynie poczatkowa wskazowka scanoutu QEMU; sterownik
# VirtIO-GPU Bursztyna zachowuje kontrole nad runtime modesettingiem.
QEMU_VIRTIO_ARGS_FOR = $(call QEMU_DISK_DRIVE_FOR,$(1)) $(QEMU_VIRTIO_BLK) $(QEMU_VIRTIO_COMMON_ARGS)
QEMU_VIRTIO_ARGS := $(call QEMU_VIRTIO_ARGS_FOR,$(VIRTUAL_DISK))

# Profil VirtIO dla zainstalowanego systemu (rozruch z dysku z bootindex=1 dla firmware UEFI).
QEMU_VIRTIO_INSTALLED_ARGS := \
	$(QEMU_DISK_DRIVE) \
	$(QEMU_VIRTIO_BLK_BOOT) \
	$(QEMU_VIRTIO_COMMON_ARGS)

# Wspolne urzadzenia legacy (poza dyskiem)
QEMU_LEGACY_COMMON_ARGS := \
	-netdev user,id=n1 \
	-device e1000,netdev=n1 \
	-vga std \
	-global VGA.vgamem_mb=64

# Profil bez VirtIO (Live / CD). Celowo nie dodajemy xHCI/USB HID do zwyklego fallbacku,
# aby nie dublowac wejscia z domyslnym PS/2 QEMU. Osobne cele runusb* ponizej
# sluza do testowania sterownika xHCI/USB HID.
QEMU_LEGACY_ARGS := \
	$(QEMU_DISK_DRIVE) \
	$(QEMU_AHCI_DISK) \
	$(QEMU_LEGACY_COMMON_ARGS)

# Profil bez VirtIO dla zainstalowanego systemu (rozruch z dysku z bootindex=1 dla firmware UEFI).
QEMU_LEGACY_INSTALLED_ARGS := \
	$(QEMU_DISK_DRIVE) \
	$(QEMU_AHCI_DISK_BOOT) \
	$(QEMU_LEGACY_COMMON_ARGS)

QEMU_USB_HID_ARGS := \
	-device qemu-xhci,id=xhci \
	-device usb-kbd,id=usbkbd,bus=xhci.0 \
	-device usb-mouse,id=usbmouse,bus=xhci.0

# ============================================================================
# 23. RUN - BIOS
# ============================================================================

# Domyslny start BIOS: pelny aktualny profil VirtIO.
run: iso prepare-disk
	@echo "[QEMU] Start BIOS / VirtIO Full: GPU+BLK+NET+RNG+INPUT."
	$(QEMU) \
		$(QEMU_BASE_ARGS) \
		$(QEMU_VIRTIO_ARGS) \
		-boot order=d,menu=on \
		-cdrom $(ISO)

# Start BIOS (obraz deweloperski + osobny dysk deweloperski; nie zalezy od produkcyjnego iso).
run-dev: iso-dev prepare-disk-dev
	@echo "[QEMU] Start BIOS / VirtIO Full (obraz deweloperski: $(ISO_DEV), dysk: $(DEV_VIRTUAL_DISK))."
	$(QEMU) \
		$(QEMU_BASE_ARGS) \
		$(call QEMU_VIRTIO_ARGS_FOR,$(DEV_VIRTUAL_DISK)) \
		-boot order=d,menu=on \
		-cdrom $(ISO_DEV)

# Start BIOS bez VirtIO: AHCI + E1000 + STD VGA/Bochs + PS/2.
run-legacy: iso prepare-disk
	@echo "[QEMU] Start BIOS bez VirtIO: AHCI + E1000 + STD VGA + PS/2."
	$(QEMU) \
		$(QEMU_BASE_ARGS) \
		$(QEMU_LEGACY_ARGS) \
		-boot order=d,menu=on \
		-cdrom $(ISO)

run8k: iso8k prepare-disk
	$(QEMU) \
		$(QEMU_BASE_ARGS) \
		$(QEMU_VIRTIO_ARGS) \
		-boot order=d,menu=on \
		-cdrom $(ISO8K)

run-test: $(CI_TEST_ISO) prepare-disk
	$(QEMU) \
		$(QEMU_BASE_ARGS) \
		$(QEMU_VIRTIO_ARGS) \
		-boot order=d,menu=on \
		-cdrom $(CI_TEST_ISO)

run-geom-trace: prepare-disk
	@echo "[QEMU] UWAGA: zmiana flag kompilacji wymaga przebudowy obiektow."
	$(MAKE) clean
	$(MAKE) BURSZTYN_DIAG_GEOM_TRACE=1 run

# Testy fallbacku USB korzystaja z profilu bez VirtIO-INPUT.
runusb: iso prepare-disk
	$(QEMU) \
		$(QEMU_BASE_ARGS) \
		$(QEMU_LEGACY_ARGS) \
		-device qemu-xhci,id=xhci \
		-boot order=d,menu=on \
		-cdrom $(ISO)

runusbkbd: iso prepare-disk
	$(QEMU) \
		$(QEMU_BASE_ARGS) \
		$(QEMU_LEGACY_ARGS) \
		-device qemu-xhci,id=xhci \
		-device usb-kbd,id=usbkbd,bus=xhci.0 \
		-boot order=d,menu=on \
		-cdrom $(ISO)

runusbmouse: iso prepare-disk
	$(QEMU) \
		$(QEMU_BASE_ARGS) \
		$(QEMU_LEGACY_ARGS) \
		-device qemu-xhci,id=xhci \
		-device usb-mouse,id=usbmouse,bus=xhci.0 \
		-boot order=d,menu=on \
		-cdrom $(ISO)

runusbhid: iso prepare-disk
	$(QEMU) \
		$(QEMU_BASE_ARGS) \
		$(QEMU_LEGACY_ARGS) \
		$(QEMU_USB_HID_ARGS) \
		-boot order=d,menu=on \
		-cdrom $(ISO)

# ============================================================================
# 24. RUNUEFI - UEFI / OVMF
# ============================================================================

check-ovmf:
	@if [ -n "$(OVMF_MONO)" ]; then \
		echo "[OK] OVMF monolityczne: $(OVMF_MONO)"; \
	elif [ -n "$(OVMF_CODE)" ] && [ -n "$(OVMF_VARS)" ]; then \
		echo "[OK] OVMF CODE: $(OVMF_CODE)"; \
		echo "[OK] OVMF VARS: $(OVMF_VARS)"; \
	else \
		echo "[BLAD] Nie znaleziono kompletnego firmware OVMF."; \
		echo "Zainstaluj pakiet ovmf albo podaj OVMF_MONO=..."; \
		echo "ewentualnie OVMF_CODE=... OVMF_VARS=..."; \
		exit 1; \
	fi

# Domyslny start UEFI: pelny aktualny profil VirtIO.
QEMU_UEFI_FIRMWARE_ARGS_FOR = $(if $(strip $(OVMF_MONO)),-bios "$(OVMF_MONO)",-drive if=pflash,format=raw,readonly=on,file="$(OVMF_CODE)" -drive if=pflash,format=raw,file="$(1)")
QEMU_UEFI_FIRMWARE_ARGS = $(call QEMU_UEFI_FIRMWARE_ARGS_FOR,$(OVMF_VARS_RUNTIME))
RUNUEFI_ISO ?= $(ISO)
RUNUEFI_DEV_ISO ?= $(ISO_DEV)
QEMU_RUNUEFI_ARGS = $(QEMU_UEFI_FIRMWARE_ARGS) $(QEMU_BASE_ARGS) $(QEMU_VIRTIO_ARGS) -boot order=d,menu=on -cdrom $(RUNUEFI_ISO)
QEMU_RUNUEFI_DEV_ARGS = $(call QEMU_UEFI_FIRMWARE_ARGS_FOR,$(OVMF_VARS_RUNTIME_DEV)) $(QEMU_BASE_ARGS) $(call QEMU_VIRTIO_ARGS_FOR,$(DEV_VIRTUAL_DISK)) -boot order=d,menu=on -cdrom $(RUNUEFI_DEV_ISO)
runuefi: uefi prepare-disk check-ovmf
	@if [ -z "$(OVMF_MONO)" ]; then cp "$(OVMF_VARS)" "$(OVMF_VARS_RUNTIME)"; fi
	@$(PYTHON) narzedzia/qemu_launcher_audit.py -- $(QEMU) $(QEMU_RUNUEFI_ARGS)
	$(QEMU) $(QEMU_RUNUEFI_ARGS)

# Start UEFI/OVMF (obraz deweloperski + osobny dysk deweloperski; nie zalezy od produkcyjnego iso).
runuefi-dev: iso-dev prepare-disk-dev check-ovmf
	@if [ -z "$(OVMF_MONO)" ]; then cp "$(OVMF_VARS)" "$(OVMF_VARS_RUNTIME_DEV)"; fi
	@echo "[QEMU] Start UEFI/OVMF / VirtIO Full (obraz deweloperski: $(RUNUEFI_DEV_ISO), dysk: $(DEV_VIRTUAL_DISK))."
	@$(PYTHON) narzedzia/qemu_launcher_audit.py -- $(QEMU) $(QEMU_RUNUEFI_DEV_ARGS)
	$(QEMU) $(QEMU_RUNUEFI_DEV_ARGS)

# These targets have no build/disk/firmware-copy prerequisites and never boot a VM.
.PHONY: runuefi-argv runuefi-audit
runuefi-argv:
	@$(PYTHON) narzedzia/qemu_launcher_audit.py -- $(QEMU) $(QEMU_RUNUEFI_ARGS)
runuefi-audit:
	@$(PYTHON) narzedzia/qemu_launcher_audit.py --probe -- $(QEMU) $(QEMU_RUNUEFI_ARGS)

# UEFI bez VirtIO: AHCI + E1000 + GOP/STD VGA + PS/2.
runuefi-legacy: uefi prepare-disk check-ovmf
	@if [ -n "$(OVMF_MONO)" ]; then \
		echo "[QEMU] Start UEFI/OVMF bez VirtIO (-bios)."; \
		exec $(QEMU) \
			-bios "$(OVMF_MONO)" \
			$(QEMU_BASE_ARGS) \
			$(QEMU_LEGACY_ARGS) \
			-boot order=d \
			-cdrom $(ISO); \
	else \
		echo "[QEMU] Start UEFI/OVMF bez VirtIO (pflash CODE+VARS)."; \
		cp "$(OVMF_VARS)" "$(OVMF_VARS_RUNTIME)"; \
		exec $(QEMU) \
			-drive if=pflash,format=raw,readonly=on,file="$(OVMF_CODE)" \
			-drive if=pflash,format=raw,file="$(OVMF_VARS_RUNTIME)" \
			$(QEMU_BASE_ARGS) \
			$(QEMU_LEGACY_ARGS) \
			-boot order=d \
			-cdrom $(ISO); \
	fi

# Zainstalowany system z dysku, domyslnie przez VirtIO Full.
run-installed: prepare-disk check-ovmf
	@if [ -n "$(OVMF_MONO)" ]; then \
		echo "[QEMU] Start zainstalowanego Bursztyn OS / UEFI / VirtIO Full."; \
		exec $(QEMU) \
			-bios "$(OVMF_MONO)" \
			$(QEMU_BASE_ARGS) \
			$(QEMU_VIRTIO_INSTALLED_ARGS) \
			-boot order=c; \
	else \
		echo "[QEMU] Start zainstalowanego Bursztyn OS / UEFI / VirtIO Full (pflash)."; \
		cp "$(OVMF_VARS)" "$(OVMF_VARS_RUNTIME)"; \
		exec $(QEMU) \
			-drive if=pflash,format=raw,readonly=on,file="$(OVMF_CODE)" \
			-drive if=pflash,format=raw,file="$(OVMF_VARS_RUNTIME)" \
			$(QEMU_BASE_ARGS) \
			$(QEMU_VIRTIO_INSTALLED_ARGS) \
			-boot order=c; \
	fi

# Zainstalowany system z dysku przez stary profil AHCI/E1000/STD VGA.
run-installed-legacy: prepare-disk check-ovmf
	@if [ -n "$(OVMF_MONO)" ]; then \
		echo "[QEMU] Start zainstalowanego Bursztyn OS / UEFI bez VirtIO."; \
		exec $(QEMU) \
			-bios "$(OVMF_MONO)" \
			$(QEMU_BASE_ARGS) \
			$(QEMU_LEGACY_INSTALLED_ARGS) \
			-boot order=c; \
	else \
		echo "[QEMU] Start zainstalowanego Bursztyn OS / UEFI bez VirtIO (pflash)."; \
		cp "$(OVMF_VARS)" "$(OVMF_VARS_RUNTIME)"; \
		exec $(QEMU) \
			-drive if=pflash,format=raw,readonly=on,file="$(OVMF_CODE)" \
			-drive if=pflash,format=raw,file="$(OVMF_VARS_RUNTIME)" \
			$(QEMU_BASE_ARGS) \
			$(QEMU_LEGACY_INSTALLED_ARGS) \
			-boot order=c; \
	fi

# ============================================================================
# 25. KONTROLA NARZEDZI
# ============================================================================

check-tools: check-toolchain
	@set -e; \
	for narzedzie in \
		$(CC) $(CXX) $(HOST_CC) $(HOST_CXX) $(LD) $(OBJCOPY) \
		$(QEMU) $(QEMU_IMG) $(GRUB_MKRESCUE) $(XORRISO); \
	do \
		if ! command -v $$narzedzie >/dev/null 2>&1; then \
			echo "[BRAK] $$narzedzie"; \
			exit 1; \
		fi; \
	done; \
	echo "[OK] Podstawowe narzedzia sa dostepne."

# ============================================================================
# 26. CZYSZCZENIE
# ============================================================================

clean:
	rm -f *.o *.bin *.elf *.iso .*.iso *.su
	rm -f tapety.pak tapety.pak.d $(TAPETY_SOURCES_MANIFEST) $(TAPETY_ISO_CHECK) $(GRUB_ISO_CHECK) tapety_manifest.h tapetyzasoby.S tapetyzasoby.d tapety_zasoby.rsp tapety_zasoby.d tapety_zasoby.S tapety_zasoby.o
	rm -f biblioteki/mbedtls/library/*.o biblioteki/mbedtls/library/*.su
	rm -f $(OVMF_VARS_RUNTIME) $(OVMF_VARS_RUNTIME_DEV)
	rm -rf $(ISO_DIR) $(ISO8K_DIR) $(CI_TEST_DIR) $(CI_BLK_DIR) $(CI_DEST_ONLY_DIR) .build-config isodir_test

#
# Zachowanie starej nazwy `clear`.
#
clear: clean

cdysk:
	rm -f $(VIRTUAL_DISK)

distclean: clean cdysk

#
# Zachowanie starego `make rm`, ale teraz jako alias pelnego czyszczenia.
#
rm: distclean

# ============================================================================
# 27. POMOC
# ============================================================================

help:
	@echo "Bursztyn OS - cele Makefile (domyslny toolchain: GCC/G++ 13):"
	@echo "  make all       - zbuduj kernel"
	@echo "  make iso       - zbuduj produkcyjne hybrydowe ISO GRUB (BursztynOS.iso, scisly audyt)"
	@echo "  make iso-dev   - zbuduj deweloperskie hybrydowe ISO GRUB (BursztynOS-dev.iso)"
	@echo "  make iso-brb-live [INTERFEJS=auto|grafika|tekst] - lokalne ISO Live BRB: BursztynOS-BRB-Live-DEV.iso w katalogu głównym"
	@echo "  make runuefi-brb [RAM=1024|2048|4096] [SIEC=1|0] [DZWIEK=auto|1|0] [INTERFEJS=auto|grafika|tekst] - lokalny start BRB"
	@echo "                   (KVM, OVMF, standard VGA; domyślnie 2048 MiB, sieć włączona, dźwięk gdy host go obsługuje)"
	@echo "  make runuefi-grub - dotychczasowy start UEFI przez GRUB"
	@echo "  make runuefi-brb-argv - pokaż polecenie QEMU bez uruchamiania"
	@echo "  make iso8k     - zbuduj developerskie ISO z modulem 8K BMP (~97 MiB)"
	@echo "  make bios      - zbuduj ISO do startu BIOS"
	@echo "  make uefi      - zbuduj ISO do startu UEFI"
	@echo "  make run       - BIOS + VirtIO Full (ISO produkcyjne)"
	@echo "  make run-dev   - BIOS + VirtIO Full (ISO deweloperskie + osobny dysk dev)"
	@echo "  make runuefi   - UEFI/OVMF + VirtIO Full (ISO produkcyjne)"
	@echo "  make runuefi-dev - UEFI/OVMF + VirtIO Full (ISO deweloperskie + osobny dysk dev)"
	@echo "  make run-legacy - BIOS bez VirtIO (AHCI/E1000/STD VGA/PS2)"
	@echo "  make runuefi-legacy - UEFI bez VirtIO (AHCI/E1000/GOP-STD VGA/PS2)"
	@echo "  make run-installed - zainstalowany system UEFI z dysku przez VirtIO Full"
	@echo "  make run-installed-legacy - zainstalowany system UEFI z dysku bez VirtIO"
	@echo "  make run8k     - BIOS + VirtIO Full z ISO zawierajacym modul 8K"
	@echo "  make run-test  - BIOS + VirtIO Full z automatyczna regresja (bursztyn.test=automated)"
	@echo "  make run-geom-trace - czysta przebudowa + BIOS VirtIO z BURSZTYN_DIAG_GEOM_TRACE=1"
	@echo "  make iso BURSZTYN_DIAG_BOOT=1 - build z telemetria BOOT/WM"
	@echo "  make iso BURSZTYN_DEBUG_GUI_LAYERS=1 - build z diagnostyka warstw BWS"
	@echo "  make check-toolchain - zweryfikuj wersje GCC/G++ 13"
	@echo "  make check-tools - sprawdz wymagane narzedzia i wersje kompilatorow"
	@echo "  make clean     - usun artefakty kompilacji"
	@echo "  make cdysk     - usun wirtualny dysk"
	@echo "  make distclean - clean + cdysk"
	@echo ""
	@echo "Lokalna weryfikacja (bez GitHuba; szczegoly: docs/12_lokalna_weryfikacja.md):"
	@echo "  make test / test-smoke - szybki gate przed commitem"
	@echo "  make test-security     - SSP, fuzz smoke, QEMU abuse, guard-page"
	@echo "  make test-security STACK_AUDIT=1 - j.w. + audit-stos-jadra"
	@echo "  make test-regression   - VirtIO/OTA/instalator/Husarz/HDA/input"
	@echo "  make test-nightly      - security + regression + fuzz-extended"
	@echo "  make test-local-suite MODE=smoke|security|regression|nightly"
	@echo "                         - orkiestrator JSON (.local-ci/)"

# Manifest zmienia timestamp tylko wtedy, gdy zmieni sie posortowany zestaw nazw.
# Zaleznosc od katalogu wykrywa dodanie, usuniecie i zmiane nazwy pliku.
$(TAPETY_SOURCES_MANIFEST): $(TAPETY_DIR) narzedzia/tapety-btp/generujpakiet.py
	$(PYTHON) narzedzia/tapety-btp/generujpakiet.py --katalog $(TAPETY_DIR) $(if $(BURSZTYN_TAPETA_DOMYSLNA),--domyslna "$(BURSZTYN_TAPETA_DOMYSLNA)") --manifest-only $@

# Automatyczne pakowanie tapet BTP w zewnetrznym module Multiboot2 (tapety.pak).
$(TAPETY_PAK): $(TAPETY_SOURCES_MANIFEST) narzedzia/tapety-btp/generujpakiet.py narzedzia/tapety-btp/btpcodec.py
	$(PYTHON) narzedzia/tapety-btp/generujpakiet.py --katalog $(TAPETY_DIR) $(if $(BURSZTYN_TAPETA_DOMYSLNA),--domyslna "$(BURSZTYN_TAPETA_DOMYSLNA)") --wyjscie $(TAPETY_PAK) --dep tapety.pak.d

-include tapety.pak.d

btp.o: narzedzia/tapety-btp/tapetybtp.cpp narzedzia/tapety-btp/tapetybtp.h
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
jadro/gui/tapety_format.h: jadro/gui/tapety_nazwy.h
tapety.o: jadro/gui/tapety.cpp jadro/gui/tapety.h jadro/gui/tapety_format.h jadro/gui/tapety_nazwy.h jadro/mm/pamiec.h jadro/gui/bufory_grafiki.h obrazy/skalowanie.h narzedzia/tapety-btp/tapetybtp.h
kernel.o bws_nowoczesne.o: jadro/gui/tapety.h jadro/gui/tapety_format.h jadro/gui/tapety_nazwy.h obrazy/skalowanie.h
syscalls.o: jadro/gui/tapety_format.h jadro/gui/tapety_nazwy.h
instalator.o ekran.o: jadro/gui/tapety.h jadro/gui/tapety_format.h jadro/gui/tapety_nazwy.h

kernel.o: sterowniki/virtio/virtio_pci.h sterowniki/virtio/virtio_blk.h sterowniki/virtio/virtio_net.h sterowniki/virtio/virtio_gpu.h sterowniki/virtio/virtio_rng.h sterowniki/virtio/virtio_input.h

btp_ring3.o: narzedzia/tapety-btp/tapetybtp.cpp narzedzia/tapety-btp/tapetybtp.h
	$(CXX) $(RING3_FLAGS) -Os -ffunction-sections -fdata-sections -c $< -o $@
image_ring3.o: obrazy/dekoder_obrazu.cpp obrazy/dekoder_obrazu.h obrazy/vendor/stb_image.h narzedzia/tapety-btp/tapetybtp.h
	$(CXX) $(RING3_FLAGS) -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -Os -ffunction-sections -fdata-sections -Wno-unused-function -Wno-unused-parameter -c $< -o $@

.PHONY: test-image
test-image:
	$(PYTHON) obrazy/testy/test_jpeg.py
	$(PYTHON) obrazy/testy/test_png.py
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -I. -Ijadro/gui obrazy/test_tapety_jpeg.cpp -o /tmp/bursztyn-test-tapety-jpeg
	ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 /tmp/bursztyn-test-tapety-jpeg
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -I. -Ijadro/gui obrazy/test_tapety_manifest.cpp -o /tmp/bursztyn-test-tapety-manifest
	ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 /tmp/bursztyn-test-tapety-manifest
tapety_tmp.o: programy/tapety/tapety.cpp programy/tapety/klient.h programy/tapety/miniatury.h jadro/gui/tapety_format.h obrazy/skalowanie.h obrazy/dekoder_obrazu.h narzedzia/tapety-btp/tapetybtp.h $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -I. -Os -ffunction-sections -fdata-sections -c $< -o $@
	@test -s $@ || { rm -f $@; echo "[BLAD] tapety_tmp.o jest pusty"; exit 1; }
tapety_blob.o: tapety_tmp.o btp_ring3.o image_ring3.o $(BSF_APP_GUI) programy/tapety/tapety_linker.ld testy/test_tapety_size.py
	@if [ ! -s tapety_tmp.o ]; then \
		echo "[TAPETY BUILD] tapety_tmp.o jest pusty lub uszkodzony - ponowna kompilacja..."; \
		$(CXX) $(RING3_FLAGS) -I. -Os -ffunction-sections -fdata-sections -c programy/tapety/tapety.cpp -o tapety_tmp.o; \
	fi
	$(LD) --gc-sections -T $(call bur_linker,programy/tapety/tapety_linker.ld) $(RING3_LDFLAGS) tapety_tmp.o btp_ring3.o image_ring3.o $(BSF_APP_GUI) -o tapety.elf
	$(BUR_CONVERT) tapety.elf tapety.bin
	$(PYTHON) testy/test_tapety_size.py tapety.bin
	$(PYTHON) narzedzia/kompresuj_blob.py tapety.bin tapety.bin.bz
	$(LD) -r -b binary tapety.bin.bz -o $@

$(filter %tmp.o %_tmp.o,$(wildcard *.o)): obrazy/skalowanie.h

test_tmp.o: programy/test/tapety_testy.h programy/tapety/klient.h programy/tapety/miniatury.h jadro/gui/tapety_format.h narzedzia/tapety-btp/tapetybtp.h

test_tmp.o: programy/test/kontrolki3_stabilizacja.h

bochs_vbe.o: sterowniki/grafika/bochs_vbe.cpp sterowniki/grafika/bochs_vbe.h jadro/gui/ekran_format.h
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

ekran_tmp.o: programy/ekran/ekran.cpp programy/ekran/klient.h programy/ekran/ekran_okno.h jadro/gui/ekran_format.h jadro/gui/ui_skala.h $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -c $< -o $@
ekran_blob.o: ekran_tmp.o $(BSF_APP_GUI) programy/ekran/ekran_linker.ld
	$(LD) --gc-sections -T $(call bur_linker,programy/ekran/ekran_linker.ld) $(RING3_LDFLAGS) ekran_tmp.o $(BSF_APP_GUI) -o ekran.elf
	$(BUR_CONVERT) ekran.elf ekran.bin
	$(PYTHON) narzedzia/kompresuj_blob.py ekran.bin ekran.bin.bz
	$(LD) -r -b binary ekran.bin.bz -o $@
$(filter %_tmp.o,$(OBJS)) bursztyn_gui.o: jadro/gui/ui_skala.h

ekran_format_ring3.o: jadro/gui/ekran_format.cpp jadro/gui/ekran_format.h
	$(CXX) $(RING3_FLAGS) -c $< -o $@
bws_nowoczesne.o ekran.o grafika.o kernel.o: jadro/gui/ekran.h jadro/gui/ekran_format.h jadro/gui/bufory_grafiki.h
test_tmp.o: programy/test/ekran_testy.h programy/ekran/klient.h programy/ekran/ekran_okno.h jadro/gui/ekran_format.h jadro/gui/pulpit_geometria.h

# Central WM chrome and shared popup layout dependencies.
skladacz_obrazu.o: jadro/gui/wm_dekoracje.h jadro/gui/motyw.h bursztyn_ui/czcionka.h jadro/gui/ui_skala.h
motyw.o: jadro/gui/skladacz_obrazu.h
shell_tmp.o: bursztyn_ui/widok_menu_popup.h
grafika.o: jadro/gui/wm_input.h
bursztyn_gui.o: jadro/gui/wm_belka_hit.h

.PHONY: test-wm-click-routing test-wm-dekoracje test-shell-host
test-wm-click-routing:
	@mkdir -p .wm-test
	$(HOST_CXX) -std=c++17 -O1 -g $(HOST_INCLUDES) -ffunction-sections -fdata-sections -fsanitize=address,undefined testy/test_wm_click_routing.cpp bursztyn_ui/ikona_png.cpp obrazy/dekoder_obrazu.cpp narzedzia/tapety-btp/tapetybtp.cpp -Wl,--gc-sections -o .wm-test/click-routing
	ASAN_OPTIONS=detect_leaks=0 .wm-test/click-routing

test-wm-dekoracje:
	@mkdir -p .wm-test
	$(HOST_CXX) -std=c++17 -O1 -g $(HOST_INCLUDES) -fsanitize=address,undefined testy/test_wm_dekoracje.cpp -o .wm-test/dekoracje
	ASAN_OPTIONS=detect_leaks=0 .wm-test/dekoracje

test-shell-host:
	@mkdir -p .wm-test
	$(HOST_CXX) -std=c++17 -O1 -g $(HOST_INCLUDES) -ffunction-sections -fdata-sections -fsanitize=address,undefined testy/test_shell_terminal.cpp bsf/bsf.cpp bsf/terminal.cpp -Wl,--gc-sections -o .wm-test/shell
	ASAN_OPTIONS=detect_leaks=0 .wm-test/shell

BURSZTYNDIAGCURSORPERF ?= 0
ifeq ($(BURSZTYNDIAGCURSORPERF),1)
KERNEL_CXXFLAGS += -DBURSZTYNDIAGCURSORPERF=1
endif

.PHONY: test-cursor-host
test-cursor-host:
	mkdir -p .wm-test
	$(HOST_CXX) -std=c++17 -O1 -g $(HOST_INCLUDES) -Wall -Wextra -fsanitize=address,undefined testy/test_cursor_host.cpp -o .wm-test/cursor
	ASAN_OPTIONS=detect_leaks=0 .wm-test/cursor

grafika.o skladacz_obrazu.o: jadro/gui/kursor_prezentacja.h jadro/gui/kursor_diag.h
virtio_input.o: jadro/gui/kursor_diag.h

.PHONY: test-cursor-hover
test-cursor-hover:
	mkdir -p .wm-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O0 -g -ffunction-sections -fdata-sections -fsanitize=address,undefined testy/test_cursor_hover.cpp -Wl,--gc-sections -o .wm-test/cursor-hover
	ASAN_OPTIONS=detect_leaks=0 .wm-test/cursor-hover

BURSZTYNDIAGGUIRUNTIME ?= 0
ifeq ($(BURSZTYNDIAGGUIRUNTIME),1)
KERNEL_CXXFLAGS += -DBURSZTYNDIAGGUIRUNTIME=1
RING3_FLAGS += -DBURSZTYNDIAGGUIRUNTIME=1
endif

GUI_PERF_BUILD_CONFIG := .build-config/gui-perf
.PHONY: gui-perf-build-config-force
gui-perf-build-config-force:
$(GUI_PERF_BUILD_CONFIG): gui-perf-build-config-force
	@mkdir -p .build-config
	@$(PYTHON) -c "from pathlib import Path; p=Path('$@'); v='runtime=$(BURSZTYNDIAGGUIRUNTIME) perf=$(BURSZTYN_DEBUG_PERF) gui_perf=$(BURSZTYN_DEBUG_GUI_PERF) loader=$(BURSZTYN_DEBUG_LOADER_PERF) tlscost=$(BURSZTYN_DIAG_TLS_COST) noyield=$(BURSZTYN_DIAG_NO_YIELD) noshadow=$(BURSZTYN_DIAG_NO_SHADOW) testca=$(BURSZTYN_DIAG_TEST_CA) gpupoll=$(BURSZTYN_GPU_POLL_WAIT) fixture=$(BURSZTYN_DIAG_FIXTURE_FILES)'; p.write_text(v) if not p.exists() or p.read_text()!=v else None"

scheduler.o syscalls.o grafika.o skladacz_obrazu.o loader.o kernel.o virtio_input.o idt.o tls.o siec.o: jadro/gui/gui_runtime_diag.h $(GUI_PERF_BUILD_CONFIG)
shell_tmp.o: programy/shell/shell_runtime_diag.h

virtio_input.o: jadro/gui/gui_runtime_diag.h

.PHONY: test-gui-runtime-diag
test-gui-runtime-diag:
	mkdir -p .wm-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -I. -Ijadro/gui -Ijadro/bws -Isterowniki/czas -fsanitize=address,undefined testy/test_gui_runtime_diag.cpp -o .wm-test/gui-runtime-diag
	ASAN_OPTIONS=detect_leaks=0 .wm-test/gui-runtime-diag

.PHONY: test-compositor-cursor
test-compositor-cursor:
	mkdir -p .wm-test
	$(HOST_CXX) -std=c++17 -O1 -g $(HOST_INCLUDES) -ffunction-sections -fdata-sections -fsanitize=address,undefined testy/test_compositor_cursor.cpp -Wl,--gc-sections -o .wm-test/compositor-cursor
	ASAN_OPTIONS=$(STARTUP_ASAN_OPTIONS) .wm-test/compositor-cursor

BURSZTYNDIAGABSMAP ?= 0
ifeq ($(BURSZTYNDIAGABSMAP),1)
KERNEL_CXXFLAGS += -DBURSZTYNDIAGABSMAP=1
RING3_FLAGS += -DBURSZTYNDIAGABSMAP=1
endif
input_device.o: jadro/gui/abs_map_diag.h

.PHONY: test-abs-map-diag
test-abs-map-diag:
	@mkdir -p .wm-test
	$(HOST_CXX) -std=c++17 -O1 -g $(HOST_INCLUDES) -Wall -Wextra -ffunction-sections -fdata-sections -DBURSZTYN_VIRTIO_HOST_TEST -DBURSZTYNDIAGABSMAP=1 -fsanitize=address,undefined sterowniki/wejscie/input_device.cpp testy/test_abs_map_diag.cpp -Wl,--gc-sections -o .wm-test/abs-map-diag
	ASAN_OPTIONS=detect_leaks=1 .wm-test/abs-map-diag

.PHONY: test-explorer-host
test-explorer-host:
	@mkdir -p .bursztyn-ui-test
	$(PYTHON) testy/test_skojarzenia_uprawnienia.py
	$(HOST_CXX) -std=c++17 -O1 -g $(HOST_INCLUDES) -ffunction-sections -fdata-sections -Wl,--gc-sections -fsanitize=address,undefined testy/test_explorer_host.cpp -o .bursztyn-ui-test/test-explorer
	ASAN_OPTIONS=detect_leaks=0 .bursztyn-ui-test/test-explorer

.PHONY: test-tapety-bur
test-tapety-bur: tapety_blob.o
	$(PYTHON) testy/test_tapety_regression.py

.PHONY: test-hda-physical test-hda-tone test-hda-regression-qemu test-hda-diag test-dzwieku-packaging test-dzwieku-repair
.PHONY: test-mikser-pcm-host
test-mikser-pcm-host:
	@mkdir -p .hda-test
	$(HOST_CXX) -I. -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_mikser_pcm.cpp -o .hda-test/test-mikser-pcm
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 .hda-test/test-mikser-pcm

test-hda-physical:
	$(PYTHON) testy/test_hda_physical.py
test-hda-tone:
	$(PYTHON) testy/test_hda_tone.py
test-hda-regression-qemu: all
	$(PYTHON) testy/test_hda_regression_qemu.py
test-dzwieku-repair: test_dzwieku_blob.o
	$(PYTHON) testy/test_dzwieku_repair.py

test-dzwieku-packaging: test_dzwieku_blob.o
	$(PYTHON) testy/test_dzwieku_packaging.py

test-hda-diag:
	@mkdir -p .hda-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined testy/test_hda_diag.cpp -o .hda-test/test-hda-diag
	ASAN_OPTIONS=detect_leaks=0 .hda-test/test-hda-diag
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined testy/test_hda_bws_isolation.cpp -o .hda-test/test-hda-bws
	ASAN_OPTIONS=detect_leaks=0 .hda-test/test-hda-bws

.PHONY: test-desktop-files-host
test-desktop-files-host:
	@mkdir -p .bursztyn-ui-test
	$(HOST_CXX) -std=c++17 -O1 -g $(HOST_INCLUDES) -ffunction-sections -fdata-sections -Wl,--gc-sections -fsanitize=address,undefined testy/test_desktop_files_host.cpp bursztyn_ui/ikona_png.cpp obrazy/dekoder_obrazu.cpp narzedzia/tapety-btp/tapetybtp.cpp -o .bursztyn-ui-test/test-desktop-files
	ASAN_OPTIONS=detect_leaks=0 .bursztyn-ui-test/test-desktop-files

.PHONY: test-usluga-ui-protokol-host
test-usluga-ui-protokol-host:
	@mkdir -p .bursztyn-ui-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -Wall -Wextra -I. -fsanitize=address,undefined testy/test_usluga_ui_protokol_host.cpp -o .bursztyn-ui-test/test-usluga-ui-protokol
	ASAN_OPTIONS=detect_leaks=0 .bursztyn-ui-test/test-usluga-ui-protokol

.PHONY: test-desktop-capacity-host
test-desktop-capacity-host:
	@mkdir -p .bursztyn-ui-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined testy/test_desktop_capacity_host.cpp -o .bursztyn-ui-test/test-desktop-capacity
	ASAN_OPTIONS=detect_leaks=0 .bursztyn-ui-test/test-desktop-capacity

# Opt-in aggregate move diagnostics; no normal-build logging or GPU behavior changes.
BURSZTYNDIAGMOVE ?= 0
ifeq ($(BURSZTYNDIAGMOVE),1)
KERNEL_CXXFLAGS += -DBURSZTYNDIAGMOVE=1
endif
syscalls.o grafika.o skladacz_obrazu.o: jadro/gui/move_trace.h

.PHONY: test-filesystem-move-host
test-filesystem-move-host: installer-unit-test
	@mkdir -p .installertest
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O0 -g -ffunction-sections -fdata-sections -Wl,--gc-sections -DBURSZTYN_PSF_HOST_TEST -fsanitize=address,undefined testy/test_move_authorization.cpp jadro/fs/storage_format.cpp jadro/fs/psf.cpp jadro/bws/pzb_domeny.cpp jadro/bws/pzb_delegacja.cpp testy/pzb_kontekst_fixture.cpp -o .installertest/test-move-authorization
	ASAN_OPTIONS=detect_leaks=0 .installertest/test-move-authorization

bursztyn_gui.o syscalls.o: jadro/bws/bws_pliki.h jadro/gui/motyw.h

.PHONY: test-desktop-selection-theme
test-desktop-selection-theme:
	@mkdir -p .motywytest
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined testy/test_desktop_selection_theme.cpp -o .motywytest/test-desktop-selection
	ASAN_OPTIONS=detect_leaks=0 .motywytest/test-desktop-selection

.PHONY: test-file-popup-host
test-file-popup-host:
	@mkdir -p .bursztyn-ui-test
	$(HOST_CXX) -std=c++17 -O1 -g $(HOST_INCLUDES) -ffunction-sections -fdata-sections -Wl,--gc-sections -fsanitize=address,undefined testy/test_file_popup_host.cpp -o .bursztyn-ui-test/test-file-popup
	ASAN_OPTIONS=detect_leaks=0 .bursztyn-ui-test/test-file-popup

.PHONY: test-desktop-settings-host
test-desktop-settings-host:
	@mkdir -p .installertest
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O0 -g -ffunction-sections -fdata-sections -Wl,--gc-sections -DBURSZTYN_PSF_HOST_TEST -fsanitize=address,undefined testy/test_desktop_settings_authorization.cpp jadro/fs/storage_format.cpp jadro/fs/psf.cpp jadro/bws/pzb_domeny.cpp jadro/bws/pzb_delegacja.cpp testy/pzb_kontekst_fixture.cpp -o .installertest/test-desktop-settings
	ASAN_OPTIONS=detect_leaks=0 .installertest/test-desktop-settings

.PHONY: test-startup-visibility
grafika.o skladacz_obrazu.o kernel.o: jadro/gui/skladacz_obrazu.h
# Host-only: production compositor lifecycle + kernel graphics + boot policy.
test-startup-visibility:
	@mkdir -p .wm-test
	$(HOST_CXX) -std=c++17 -O0 -g0 $(HOST_INCLUDES) -ffunction-sections -fdata-sections -fsanitize=address,undefined testy/test_startup_visibility.cpp -Wl,--gc-sections -o .wm-test/startup-visibility
	ASAN_OPTIONS=detect_leaks=0 .wm-test/startup-visibility
	$(HOST_CXX) -std=c++17 -O0 -g0 $(HOST_INCLUDES) -ffunction-sections -fdata-sections -fsanitize=address,undefined testy/test_boot_graphics.cpp -Wl,--gc-sections -o .wm-test/boot-graphics
	ASAN_OPTIONS=detect_leaks=0 .wm-test/boot-graphics
	$(PYTHON) testy/test_startup_policy.py

# Welcome layer dependencies and deterministic host regression suite.
ekran_powitalny.o: jadro/gui/ekran_powitalny.h jadro/gui/ekran_powitalny_api.h jadro/gui/ui_skala.h $(LOGO_MASKA_H) $(NAPISY_POWITANIA_H)
grafika.o skladacz_obrazu.o kernel.o: jadro/gui/ekran_powitalny_api.h
kernel.o: jadro/rdzen/opcje_startowe.h

.PHONY: test-logo-maska
test-logo-maska:
	$(PYTHON) testy/test_logo_maska.py

.PHONY: test-powitanie
test-powitanie:
	@mkdir -p .wm-test
	$(HOST_CXX) -std=c++17 -O1 -g $(HOST_INCLUDES) -fsanitize=address,undefined testy/test_powitanie.cpp -o .wm-test/powitanie
	ASAN_OPTIONS=detect_leaks=0 .wm-test/powitanie
	$(PYTHON) testy/test_logo_maska.py
	$(PYTHON) testy/test_napisy_powitania.py
	$(PYTHON) testy/test_powitanie_policy.py
	$(MAKE) --no-print-directory test-splash-sekwencja

# Sekwencjonowanie etapow zalezne od prezentacji (przestoje, odrzucone klatki,
# zawiniecie zegara). SPLASH_KLATKI=katalog zapisuje klatki PPM scenariusza z przestojem.
.PHONY: test-splash-sekwencja
test-splash-sekwencja:
	@mkdir -p .wm-test
	$(HOST_CXX) -std=c++17 -O1 -g $(HOST_INCLUDES) -fsanitize=address,undefined testy/test_splash_sekwencja.cpp -o .wm-test/splash-sekwencja
	ASAN_OPTIONS=detect_leaks=0 .wm-test/splash-sekwencja $(SPLASH_KLATKI)

BURSZTYNDIAGSTARTUPREBOOT ?= 0
ifeq ($(BURSZTYNDIAGSTARTUPREBOOT),1)
KERNEL_CXXFLAGS += -DBURSZTYNDIAGSTARTUPREBOOT=1
endif
grafika.o skladacz_obrazu.o syscalls.o ekran_powitalny.o: jadro/diag/diagnostyka_startu.h
syscalls.o: jadro/gui/ekran_powitalny_api.h jadro/gui/skladacz_obrazu.h

syscalls.o: jadro/gui/cykl_wylaczania_grafiki.h

.PHONY: test-powitanie-reboot
test-powitanie-reboot:
	@mkdir -p .wm-test
	$(HOST_CXX) -std=c++17 -O1 -g $(HOST_INCLUDES) -pthread -fsanitize=address,undefined testy/test_powitanie_reboot.cpp -o .wm-test/powitanie-reboot
	ASAN_OPTIONS=$(STARTUP_ASAN_OPTIONS) .wm-test/powitanie-reboot

.PHONY: test-gpu-quiesce-host
test-gpu-quiesce-host:
	@mkdir -p .wm-test
	$(HOST_CXX) -std=c++17 -O1 -g $(HOST_INCLUDES) -ffunction-sections -fdata-sections -fsanitize=address,undefined testy/test_gpu_quiesce_host.cpp -Wl,--gc-sections -o .wm-test/gpu-quiesce
	ASAN_OPTIONS=$(STARTUP_ASAN_OPTIONS) .wm-test/gpu-quiesce

# Opt-in sparse splash timing diagnostics; production default has no frame logs.
BURSZTYNDIAGSPLASHTIMING ?= 0
ifeq ($(BURSZTYNDIAGSPLASHTIMING),1)
KERNEL_CXXFLAGS += -DBURSZTYNDIAGSPLASHTIMING=1
endif

.PHONY: test-splash-timing test-windows-launcher
test-splash-timing:
	@mkdir -p .wm-test
	$(HOST_CXX) -std=c++17 -O1 -g $(HOST_INCLUDES) -DBURSZTYNDIAGSPLASHTIMING=1 -fsanitize=address,undefined testy/test_splash_timing.cpp -o .wm-test/splash-timing
	ASAN_OPTIONS=$(STARTUP_ASAN_OPTIONS) .wm-test/splash-timing

test-windows-launcher:
	$(PYTHON) testy/test_windows_launcher_config.py

BURSZTYNDIAGSPLASHFIRSTFRAME ?= 0
ifeq ($(BURSZTYNDIAGSPLASHFIRSTFRAME),1)
KERNEL_CXXFLAGS += -DBURSZTYNDIAGSPLASHFIRSTFRAME=1
endif
virtio_gpu.o: jadro/diag/diagnostyka_startu.h
grafika.o: sterowniki/virtio/virtio_gpu.h
.PHONY: test-splash-first-frame
test-splash-first-frame:
	@mkdir -p .wm-test
	$(HOST_CXX) -std=c++17 -O1 -g $(HOST_INCLUDES) -DBURSZTYNDIAGSPLASHFIRSTFRAME=1 -fsanitize=address,undefined testy/test_splash_first_frame.cpp -o .wm-test/splash-first-frame
	ASAN_OPTIONS=$(STARTUP_ASAN_OPTIONS) .wm-test/splash-first-frame

BURSZTYNDIAGSPLASHRUNTIMEFRAMES ?= 0
ifeq ($(BURSZTYNDIAGSPLASHRUNTIMEFRAMES),1)
KERNEL_CXXFLAGS += -DBURSZTYNDIAGSPLASHRUNTIMEFRAMES=1
endif
grafika.o ekran_powitalny.o skladacz_obrazu.o virtio_gpu.o virtio_pci.o uefi_gop.o kernel.o: jadro/gui/prezentacja_startu.h jadro/diag/diagnostyka_klatek_startu.h

.PHONY: test-splash-snapshots
test-splash-snapshots:
	@mkdir -p .wm-test
	$(HOST_CXX) -std=c++17 -O1 -g $(HOST_INCLUDES) -fsanitize=address,undefined testy/test_splash_snapshots.cpp -o .wm-test/splash-snapshots
	ASAN_OPTIONS=$(STARTUP_ASAN_OPTIONS) .wm-test/splash-snapshots

# Restricted ptrace environments may override only leak checking; ASan/UBSan
# remain compiled into all of these startup verification binaries.
STARTUP_ASAN_OPTIONS ?= detect_leaks=1

.PHONY: test-splash-production-path
STARTUP_HOST_FLAGS := -std=c++17 -O1 -g $(HOST_INCLUDES) -ffunction-sections -fdata-sections -DBURSZTYN_VIRTIO_HOST_TEST -DBURSZTYN_DMA_HOST_TEST -DBURSZTYN_GRAPHICS_HOST_TEST -DBURSZTYN_COMPOSITOR_HOST_TEST -DBURSZTYNDIAGSPLASHRUNTIMEFRAMES=1 -fsanitize=address,undefined -pthread
STARTUP_HOST_SOURCES := testy/test_splash_production_path.cpp sterowniki/grafika/grafika.cpp jadro/gui/ekran_powitalny.cpp jadro/gui/skladacz_obrazu.cpp sterowniki/grafika/uefi_gop.cpp sterowniki/pci/pci.cpp sterowniki/dma.cpp sterowniki/virtio/virtio_pci.cpp sterowniki/virtio/virtqueue.cpp sterowniki/virtio/virtio_rng.cpp sterowniki/virtio/virtio_blk.cpp sterowniki/siec/network_device.cpp sterowniki/virtio/virtio_net.cpp sterowniki/virtio/virtio_gpu.cpp sterowniki/wejscie/input_device.cpp sterowniki/virtio/virtio_input.cpp sterowniki/usb/usb_hid.cpp sterowniki/wejscie/klawiatura.cpp
.wm-test/runtime-host/testy/test_splash_production_path.o .wm-test/runtime-host/pmm.o: STARTUP_HOST_FLAGS += -DBURSZTYN_PMM_HOST_TEST
STARTUP_HOST_OBJECTS := $(addprefix .wm-test/runtime-host/,$(STARTUP_HOST_SOURCES:.cpp=.o))
.wm-test/runtime-host/%.o: %.cpp
	@mkdir -p $(@D)
	$(HOST_CXX) $(HOST_INCLUDES) $(STARTUP_HOST_FLAGS) -MMD -MP -c $< -o $@
-include $(STARTUP_HOST_OBJECTS:.o=.d)
test-splash-production-path: $(STARTUP_HOST_OBJECTS) .wm-test/runtime-host/pmm.o
	@mkdir -p .wm-test
	$(HOST_CXX) $(HOST_INCLUDES) $(STARTUP_HOST_FLAGS) -Wl,--gc-sections $(STARTUP_HOST_OBJECTS) .wm-test/runtime-host/pmm.o -o .wm-test/splash-production-path
	ASAN_OPTIONS=$(STARTUP_ASAN_OPTIONS) .wm-test/splash-production-path

# Bootstrap status is shared with kernel early startup; explicit first-build
# edges complement generated dependencies when upgrading an existing worktree.
psf.o kernel.o: jadro/fs/psf.h jadro/fs/psf_bootstrap_status.h
psf.o: jadro/fs/psf_usuwanie.inc jadro/fs/plik_status.h
bursztyn_gui.o syscalls.o: jadro/fs/plik_status.h
kernel.o: jadro/fs/psf_bootstrap.h
-include $(wildcard *.d jadro/*/*.d biblioteki/mbedtls/library/*.d)

PSF_BOOTSTRAP_HOST_FLAGS := -std=c++17 -O1 -g -Wall -Wextra $(HOST_INCLUDES) -Ibiblioteki/mbedtls/include -DBURSZTYN_PSF_HOST_TEST -ffunction-sections -fdata-sections -Wl,--gc-sections -fsanitize=address,undefined
# aktualizacja.cpp liczy SHA-256 plikow slotu.
PSF_BOOTSTRAP_SHA := $(patsubst %,.brb-build/host/ab/%.c.o,sha256 platform_util)
.PHONY: test-gui-text-input-host test-recursive-delete-host test-file-watch-host
test-file-watch-host:
	@mkdir -p .installertest
	$(HOST_CXX) $(HOST_INCLUDES) $(PSF_BOOTSTRAP_HOST_FLAGS) testy/test_file_watch_host.cpp jadro/bws/pzb_domeny.cpp jadro/bws/pzb_delegacja.cpp testy/pzb_kontekst_fixture.cpp -o .installertest/test-file-watch
	ASAN_OPTIONS=detect_leaks=0 .installertest/test-file-watch
test-gui-text-input-host:
	@mkdir -p .bursztyn-ui-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -ffunction-sections -fdata-sections -Wl,--gc-sections -fsanitize=address,undefined testy/test_gui_text_input.cpp sterowniki/wejscie/klawiatura.cpp -o .bursztyn-ui-test/test-gui-text-input
	ASAN_OPTIONS=detect_leaks=0 .bursztyn-ui-test/test-gui-text-input
test-recursive-delete-host:
	@mkdir -p .installertest
	$(HOST_CXX) $(HOST_INCLUDES) $(PSF_BOOTSTRAP_HOST_FLAGS) testy/test_recursive_delete_host.cpp jadro/fs/storage_format.cpp jadro/bws/pzb_domeny.cpp jadro/bws/pzb_delegacja.cpp testy/pzb_kontekst_fixture.cpp -o .installertest/test-recursive-delete
	ASAN_OPTIONS=detect_leaks=0 .installertest/test-recursive-delete
.PHONY: test-psf-bootstrap-host
# Faza 4C-D: przenoszenie tworow PSF (migawki wezlow na stercie, wycofanie, fail-closed bez pamieci).
.PHONY: test-psf-przenoszenie-host
test-psf-przenoszenie-host:
	@mkdir -p .installertest
	g++ $(PSF_BOOTSTRAP_HOST_FLAGS) testy/test_psf_przenoszenie_host.cpp jadro/fs/storage_format.cpp -o .installertest/test-psf-przenoszenie
	ASAN_OPTIONS=detect_leaks=1 .installertest/test-psf-przenoszenie
test-psf-bootstrap-host: $(PSF_BOOTSTRAP_SHA)
	@mkdir -p .installertest
	$(HOST_CXX) $(HOST_INCLUDES) $(PSF_BOOTSTRAP_HOST_FLAGS) -DBURSZTYNDIAGPSFBOOTSTRAP=0 testy/test_psf_bootstrap_host.cpp jadro/aktualizacja/aktualizacja.cpp jadro/fs/storage_format.cpp $(PSF_BOOTSTRAP_SHA) -o .installertest/test-psf-bootstrap-normal
	ASAN_OPTIONS=detect_leaks=0 .installertest/test-psf-bootstrap-normal
	$(HOST_CXX) $(HOST_INCLUDES) $(PSF_BOOTSTRAP_HOST_FLAGS) -DBURSZTYNDIAGPSFBOOTSTRAP=1 testy/test_psf_bootstrap_host.cpp jadro/aktualizacja/aktualizacja.cpp jadro/fs/storage_format.cpp $(PSF_BOOTSTRAP_SHA) -o .installertest/test-psf-bootstrap
	ASAN_OPTIONS=detect_leaks=0 .installertest/test-psf-bootstrap


hid_pointer.o: sterowniki/usb/hid_pointer.cpp sterowniki/usb/hid_pointer.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

ohci.o: sterowniki/usb/ohci.cpp sterowniki/usb/ohci.h sterowniki/usb/hid_pointer.h
	$(CXX) $(KERNEL_CXXFLAGS) -I. -c $< -o $@

BURSZTYNDIAGPS2 ?= 0
BURSZTYNDIAGUSBHID ?= 0
ifeq ($(BURSZTYNDIAGPS2),1)
KERNEL_CXXFLAGS += -DBURSZTYNDIAGPS2=1
endif
ifeq ($(BURSZTYNDIAGUSBHID),1)
KERNEL_CXXFLAGS += -DBURSZTYNDIAGUSBHID=1
endif

POINTING_HOST_FLAGS := $(if $(filter 1,$(BURSZTYNDIAGXHCIPOINTING)),-DBURSZTYNDIAGXHCIPOINTING=1) $(if $(filter 1,$(BURSZTYNDIAGPS2)),-DBURSZTYNDIAGPS2=1) $(if $(filter 1,$(BURSZTYNDIAGUSBHID)),-DBURSZTYNDIAGUSBHID=1) -std=c++17 -O1 -g -Wall -Wextra -Wpedantic $(HOST_INCLUDES) -DBURSZTYN_VIRTIO_HOST_TEST -fsanitize=address,undefined -fno-omit-frame-pointer
.PHONY: test-pointing-host
test-pointing-host:
	@mkdir -p .pointingtest
	$(HOST_CXX) $(HOST_INCLUDES) $(POINTING_HOST_FLAGS) testy/test_pointing.cpp sterowniki/usb/hid_pointer.cpp sterowniki/wejscie/input_device.cpp -o .pointingtest/pointing
	.pointingtest/pointing
	$(HOST_CXX) $(HOST_INCLUDES) $(POINTING_HOST_FLAGS) -pthread -DBURSZTYN_PS2_HOST_TEST -DREAL_KEYBOARD=1 testy/test_ps2_controller.cpp sterowniki/wejscie/input_device.cpp sterowniki/wejscie/klawiatura.cpp sterowniki/usb/usb_hid.cpp -o .pointingtest/ps2-controller
	.pointingtest/ps2-controller
	$(HOST_CXX) $(HOST_INCLUDES) $(POINTING_HOST_FLAGS) testy/test_ohci.cpp sterowniki/usb/hid_pointer.cpp sterowniki/wejscie/input_device.cpp -o .pointingtest/ohci
	.pointingtest/ohci
	$(HOST_CXX) $(HOST_INCLUDES) $(POINTING_HOST_FLAGS) -ffunction-sections -fdata-sections -DBURSZTYN_IDT_HOST_TEST testy/test_xhci_pointer.cpp jadro/arch/idt.cpp sterowniki/pci/pci.cpp sterowniki/usb/hid_pointer.cpp sterowniki/usb/xhci_ring.cpp sterowniki/wejscie/input_device.cpp -Wl,--gc-sections -o .pointingtest/xhci-pointer
	.pointingtest/xhci-pointer

mysz.o: jadro/gui/ps2_mouse_parser.h jadro/gui/pointing_diag.h
hid_pointer.o: jadro/gui/pointing_diag.h sterowniki/wejscie/input_device.h
xhci.o usb.o: sterowniki/usb/ohci.h sterowniki/usb/hid_pointer.h

# One bounded shared diagnostic stream; production default is silent.
BURSZTYNDIAGXHCIPOINTING ?= 0
ifeq ($(BURSZTYNDIAGXHCIPOINTING),1)
KERNEL_CXXFLAGS += -DBURSZTYNDIAGXHCIPOINTING=1
endif
input_device.o mysz.o grafika.o hid_pointer.o xhci.o ohci.o idt.o: jadro/gui/xhci_pointing_diag.h

.PHONY: test-irq-allocation-host
test-irq-allocation-host:
	@mkdir -p .pointingtest
	$(HOST_CXX) $(HOST_INCLUDES) $(POINTING_HOST_FLAGS) -DBURSZTYN_IDT_HOST_TEST -ffunction-sections -fdata-sections jadro/arch/idt.cpp testy/test_irq_allocation.cpp -Wl,--gc-sections -o .pointingtest/irq-allocation
	.pointingtest/irq-allocation

.PHONY: test-pointer-regression-host
test-pointer-regression-host:
	@mkdir -p .pointingtest
	$(HOST_CXX) $(HOST_INCLUDES) $(POINTING_HOST_FLAGS) testy/test_pointer_regression.cpp sterowniki/usb/hid_pointer.cpp sterowniki/wejscie/input_device.cpp -o .pointingtest/pointer-regression
	.pointingtest/pointer-regression
	$(PYTHON) testy/test_pointer_boot_order.py
input_device.o grafika.o hid_pointer.o: jadro/gui/pointer_coordinates.h

.PHONY: test-pointer-graphics-host
test-pointer-graphics-host: $(filter-out .wm-test/runtime-host/testy/test_splash_production_path.o,$(STARTUP_HOST_OBJECTS))
	$(HOST_CXX) $(HOST_INCLUDES) $(STARTUP_HOST_FLAGS) -DBURSZTYN_PMM_HOST_TEST -Wl,--gc-sections testy/test_pointer_graphics.cpp sterowniki/usb/hid_pointer.cpp $^ -o .wm-test/pointer-graphics
	ASAN_OPTIONS=$(STARTUP_ASAN_OPTIONS) .wm-test/pointer-graphics

# Host frontend model -> QEMU event -> production InputDevice -> production
# cursor/hit-test, at every supported resolution (docs/virtio-gpu-mouse-reliability-2026-11-11.md).
.PHONY: test-mouse-pipeline-host
test-mouse-pipeline-host: $(filter-out .wm-test/runtime-host/testy/test_splash_production_path.o,$(STARTUP_HOST_OBJECTS))
	$(HOST_CXX) $(HOST_INCLUDES) $(STARTUP_HOST_FLAGS) -DBURSZTYN_PMM_HOST_TEST -Wl,--gc-sections testy/test_mouse_pipeline_host.cpp sterowniki/usb/hid_pointer.cpp $^ -o .wm-test/mouse-pipeline
	@for r in 800x600 1024x768 1280x720 1920x1080 2560x1440; do \
		ASAN_OPTIONS=$(STARTUP_ASAN_OPTIONS) UBSAN_OPTIONS=halt_on_error=1 .wm-test/mouse-pipeline $${r%x*} $${r#*x} || exit 1; \
	done

# Physical hardware diagnostics: bounded, deferred, no polling or timing changes.
BURSZTYNDIAGXHCIPHYSICALMOUSE ?= 0
ifeq ($(BURSZTYNDIAGXHCIPHYSICALMOUSE),1)
KERNEL_CXXFLAGS += -DBURSZTYNDIAGXHCIPHYSICALMOUSE=1
endif
xhci.o: sterowniki/usb/xhci_hw.h
xhci.o hid_pointer.o input_device.o: sterowniki/usb/xhci_physical_diag.h

.PHONY: test-xhci-physical-mouse-host
test-xhci-physical-mouse-host:
	@mkdir -p .pointingtest
	$(HOST_CXX) $(HOST_INCLUDES) $(POINTING_HOST_FLAGS) -DBURSZTYN_XHCI_HOST_TEST -DBURSZTYN_IDT_HOST_TEST -DBURSZTYNDIAGXHCIPHYSICALMOUSE=0 -ffunction-sections -fdata-sections testy/test_xhci_physical_mouse.cpp jadro/arch/idt.cpp sterowniki/pci/pci.cpp sterowniki/usb/hid_pointer.cpp sterowniki/usb/xhci_ring.cpp sterowniki/wejscie/input_device.cpp -Wl,--gc-sections -o .pointingtest/xhci-physical-mouse-production
	ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 .pointingtest/xhci-physical-mouse-production
	$(HOST_CXX) $(HOST_INCLUDES) $(POINTING_HOST_FLAGS) -DBURSZTYN_XHCI_HOST_TEST -DBURSZTYN_IDT_HOST_TEST -DBURSZTYNDIAGXHCIPHYSICALMOUSE=1 -ffunction-sections -fdata-sections testy/test_xhci_physical_mouse.cpp jadro/arch/idt.cpp sterowniki/pci/pci.cpp sterowniki/usb/hid_pointer.cpp sterowniki/usb/xhci_ring.cpp sterowniki/wejscie/input_device.cpp -Wl,--gc-sections -o .pointingtest/xhci-physical-mouse
	ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 .pointingtest/xhci-physical-mouse

BURSZTYNDIAGINPUTCOEXISTENCE ?= 0
ifeq ($(BURSZTYNDIAGINPUTCOEXISTENCE),1)
KERNEL_CXXFLAGS += -DBURSZTYNDIAGINPUTCOEXISTENCE=1
endif

.PHONY: test-input-coexistence-host
test-input-coexistence-host:
	python3 testy/test_input_diagnostic_parity.py

BURSZTYNDIAGBOOTXHCITIMING ?= 0
BURSZTYNDIAGVIRTIOINPUTQEMU ?= 0
BURSZTYNDIAGVIRTIOINPUTFORENSIC ?= 0
ifeq ($(BURSZTYNDIAGVIRTIOINPUTFORENSIC),1)
KERNEL_CXXFLAGS += -DBURSZTYNDIAGVIRTIOINPUTFORENSIC=1
endif
ifeq ($(BURSZTYNDIAGBOOTXHCITIMING),1)
KERNEL_CXXFLAGS += -DBURSZTYNDIAGBOOTXHCITIMING=1
endif
ifeq ($(BURSZTYNDIAGVIRTIOINPUTQEMU),1)
KERNEL_CXXFLAGS += -DBURSZTYNDIAGVIRTIOINPUTQEMU=1
endif

.PHONY: test-launcher-parity
test-launcher-parity:
	$(PYTHON) testy/test_launcher_parity.py

.PHONY: test-unix-launcher
test-unix-launcher:
	$(PYTHON) testy/test_unix_launcher.py

# Wybor dzwieku w launcherach (Linux: atrapa QEMU/pactl/pw-cli; Windows: statycznie lub pwsh -PrintArgv).
.PHONY: test-launcher-audio
test-launcher-audio:
	$(PYTHON) testy/test_launcher_audio.py

.PHONY: test-virtio-input-qemu-parity-host
test-virtio-input-qemu-parity-host:
	$(PYTHON) testy/test_virtio_input_qemu_parity.py

.PHONY: test-virtio-input-forensic-host
test-virtio-input-forensic-host:
	@mkdir -p .virtiotest/forensic-validation
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -Wpedantic $(HOST_INCLUDES) -DBURSZTYN_VIRTIO_HOST_TEST -DBURSZTYN_PMM_HOST_TEST -DBURSZTYN_DMA_HOST_TEST -DBURSZTYNDIAGVIRTIOINPUTFORENSIC=$(BURSZTYNDIAGVIRTIOINPUTFORENSIC) -fsanitize=address,undefined -pthread sterowniki/pci/pci.cpp jadro/mm/pmm.cpp sterowniki/dma.cpp sterowniki/virtio/virtio_pci.cpp sterowniki/virtio/virtqueue.cpp sterowniki/virtio/virtio_rng.cpp sterowniki/virtio/virtio_blk.cpp sterowniki/siec/network_device.cpp sterowniki/virtio/virtio_net.cpp sterowniki/virtio/virtio_gpu.cpp sterowniki/wejscie/input_device.cpp sterowniki/virtio/virtio_input.cpp sterowniki/usb/usb_hid.cpp sterowniki/wejscie/klawiatura.cpp testy/test_virtio_input_forensic.cpp -o .virtiotest/forensic-validation/queue-$(BURSZTYNDIAGVIRTIOINPUTFORENSIC)
	ASAN_OPTIONS=$(STARTUP_ASAN_OPTIONS) UBSAN_OPTIONS=halt_on_error=1 .virtiotest/forensic-validation/queue-$(BURSZTYNDIAGVIRTIOINPUTFORENSIC)

.PHONY: test-usb-composite-host
test-usb-composite-host:
	@mkdir -p .pointingtest
	$(HOST_CXX) $(HOST_INCLUDES) $(POINTING_HOST_FLAGS) -no-pie testy/test_usb_composite.cpp sterowniki/usb/hid_pointer.cpp sterowniki/wejscie/input_device.cpp -o .pointingtest/usb-composite
	.pointingtest/usb-composite

.PHONY: test-xhci-multi-host
test-xhci-multi-host:
	@mkdir -p .pointingtest
	$(HOST_CXX) $(HOST_INCLUDES) $(POINTING_HOST_FLAGS) -no-pie -DBURSZTYN_BOOT_TIMING_HOST_TEST -DBURSZTYN_XHCI_HOST_TEST -DBURSZTYN_IDT_HOST_TEST -ffunction-sections -fdata-sections testy/test_xhci_multi.cpp jadro/arch/idt.cpp sterowniki/pci/pci.cpp sterowniki/usb/hid_pointer.cpp sterowniki/usb/xhci_ring.cpp sterowniki/wejscie/input_device.cpp -Wl,--gc-sections -o .pointingtest/xhci-multi
	.pointingtest/xhci-multi

.PHONY: test-xhci-multi-qemu
test-xhci-multi-qemu: all
	$(PYTHON) testy/test_xhci_multi_qemu.py
	$(PYTHON) testy/test_xhci_multi_qemu.py --virtio-input

# Native read-only system diagnostics utility (.cebula / BUR v1).
diagnostyka_tmp.o: programy/diagnostyka/diagnostyka.cpp programy/diagnostyka/model.h jadro/diag/diagnostyka_systemu_abi.h jadro/diag/diagnostyka_systemu_format.h $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -Os -fstack-usage -c $< -o $@

diagnostyka_blob.o: diagnostyka_tmp.o bursztyn_gui.o programy/diagnostyka/diagnostyka_linker.ld
	$(LD) $(BUR_ORPHANS) -T $(call bur_linker,programy/diagnostyka/diagnostyka_linker.ld) $(RING3_LDFLAGS) diagnostyka_tmp.o bursztyn_gui.o -o diagnostyka.elf
	$(BUR_CONVERT) diagnostyka.elf diagnostyka.bin
	$(PYTHON) narzedzia/kompresuj_blob.py diagnostyka.bin diagnostyka.bin.bz
	$(LD) -r -b binary diagnostyka.bin.bz -o diagnostyka_blob.o

# Menedzer zadan (.cebula / BUR): telemetria procesow BWS 103, zakonczenie BWS 104 (docs/menedzer-zadan.md).
MENEDZER_ZADAN_ZRODLA := programy/menedzer_zadan/menedzer_zadan.cpp programy/menedzer_zadan/okno.h programy/menedzer_zadan/model.h programy/menedzer_zadan/urzadzenia.h jadro/bws/procesy_migawka.h jadro/bws/urzadzenia_telemetria.h jadro/bws/bws_api.h jadro/gui/desktop_entries.h
menedzer_zadan_tmp.o: $(MENEDZER_ZADAN_ZRODLA) $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -Os -fstack-usage -c $< -o $@

menedzer_zadan_blob.o: menedzer_zadan_tmp.o bursztyn_gui.o programy/menedzer_zadan/menedzer_zadan_linker.ld
	$(LD) $(BUR_ORPHANS) -T $(call bur_linker,programy/menedzer_zadan/menedzer_zadan_linker.ld) $(RING3_LDFLAGS) menedzer_zadan_tmp.o bursztyn_gui.o -o menedzer_zadan.elf
	$(BUR_CONVERT) menedzer_zadan.elf menedzer_zadan.bin
	$(PYTHON) narzedzia/kompresuj_blob.py menedzer_zadan.bin menedzer_zadan.bin.bz
	$(LD) -r -b binary menedzer_zadan.bin.bz -o menedzer_zadan_blob.o

# Kalendarz (.cebula / BUR): siatka BursztynUI::Kalendarz, data z BWS 9 (czas lokalny V1), tylko prawo "okna".
KALENDARZ_ZRODLA := programy/kalendarz/kalendarz.cpp programy/kalendarz/okno.h programy/kalendarz/model.h bursztyn_ui/data_systemowa.h jadro/bws/czas_lokalny.h
kalendarz_tmp.o: $(KALENDARZ_ZRODLA) $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -Os -c $< -o $@

kalendarz_blob.o: kalendarz_tmp.o bursztyn_gui.o programy/kalendarz/kalendarz_linker.ld
	$(LD) $(BUR_ORPHANS) -T $(call bur_linker,programy/kalendarz/kalendarz_linker.ld) $(RING3_LDFLAGS) kalendarz_tmp.o bursztyn_gui.o -o kalendarz.elf
	$(BUR_CONVERT) kalendarz.elf kalendarz.bin
	$(PYTHON) narzedzia/kompresuj_blob.py kalendarz.bin kalendarz.bin.bz
	$(LD) -r -b binary kalendarz.bin.bz -o kalendarz_blob.o

# Grajek 1.0 (.cebula / BUR): odtwarzacz muzyki BursztynUI, WAV + MP3 (dr_mp3, public domain / MIT-0), PCM przez
# BWS 110. Tylko dekoder MP3 jest kompilowany z SSE2 (minimp3 liczy w float; tak jak BSF i Husarz). Okladki: wspolny
# dekoder obrazow Ring 3 (image_ring3.o + btp_ring3.o). Prawa: okna, pliki_czytaj, ustawienia_aplikacji.
GRAJEK_NAGLOWKI := $(wildcard programy/grajek/*.h) programy/grajek/zewnetrzne/dr_mp3.h jadro/bws/pcm_api.h obrazy/dekoder_obrazu.h
grajek_tmp.o: programy/grajek/grajek.cpp $(GRAJEK_NAGLOWKI) $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -DGRAJEK_RING3=1 -Os -c $< -o $@

grajek_mp3_tmp.o: programy/grajek/dekoder_mp3.cpp $(GRAJEK_NAGLOWKI)
	$(CXX) $(RING3_FLAGS) -DGRAJEK_RING3=1 -msse2 -mfpmath=sse -mno-avx -Os -c $< -o $@

grajek_blob.o: grajek_tmp.o grajek_mp3_tmp.o image_ring3.o btp_ring3.o bursztyn_gui.o programy/kalendarz/kalendarz_linker.ld
	$(LD) $(BUR_ORPHANS) -T $(call bur_linker,programy/kalendarz/kalendarz_linker.ld) $(RING3_LDFLAGS) grajek_tmp.o grajek_mp3_tmp.o image_ring3.o btp_ring3.o bursztyn_gui.o -o grajek.elf
	$(BUR_CONVERT) grajek.elf grajek.bin
	$(PYTHON) narzedzia/kompresuj_blob.py grajek.bin grajek.bin.bz
	$(LD) -r -b binary grajek.bin.bz -o grajek_blob.o

ikona_app_grajek_blob.o: ikonki/app_grajek.png
	$(LD) -r -b binary $< -o $@

# Grafiki uzytkownika dla Grajka (docs/grajek.md, "Grafiki"): ikony przyciskow z ikonki/grajek/ (nazwy ze spacjami,
# dlatego zaleznosc od katalogu i narzedzia, nie od wildcard) przeskalowane przy budowaniu do 128x128 RGBA
# (narzedzia/przygotuj_zasoby_grajka.py, oryginaly tylko czytane) oraz plyta winylowa ikonki/plyta_winylowa.jpg
# osadzona BEZ zmian. Pliki trafiaja do /ikonki/grajek_*.png i /ikonki/grajek_plyta_winylowa.jpg (live i instalacja).
GRAJEK_ZASOBY_DIR := grajek_zasoby
GRAJEK_IKONY := poprzedni odtworz pauza stop nastepny wycisz odswiez dodaj w_gore w_dol usun wyczysc zapisz wczytaj losowo powtarzanie powtarzanie_jeden w_tle wizualizacja
GRAJEK_IKONY_PNG := $(foreach a,$(GRAJEK_IKONY),$(GRAJEK_ZASOBY_DIR)/grajek_$(a).png)
$(GRAJEK_ZASOBY_DIR)/.gotowe: narzedzia/przygotuj_zasoby_grajka.py ikonki/grajek ikonki/plyta_winylowa.jpg
	$(PYTHON) narzedzia/przygotuj_zasoby_grajka.py $(GRAJEK_ZASOBY_DIR)
	@touch $@
grajek_zasoby_blob.o: $(GRAJEK_ZASOBY_DIR)/.gotowe ikonki/plyta_winylowa.jpg
	$(LD) -r -b binary $(GRAJEK_IKONY_PNG) ikonki/plyta_winylowa.jpg -o $@

# Testy hosta Grajka (ASan/UBSan): logika (WAV, ID3, MP3 z syntetycznych ramek, konwersje, korektor, analiza, silnik na
# mikserze jadra z symulacja BWS 110, biblioteka, kolejka/M3U8, konfiguracja, okladka) oraz okno BursztynUI.
GRAJEK_TEST_ZRODLA := programy/grajek/dekoder_mp3.cpp obrazy/dekoder_obrazu.cpp narzedzia/tapety-btp/tapetybtp.cpp
.PHONY: test-grajek-host test-grajek-ui-host test-grajek-ui-ttf-host test-grajek test-grajek-ciaglosc-host
# Ciaglosc odtwarzania: gleboka kolejka jadra i PCM_PAUSE (prawdziwy mikser), przestoje producenta, pauza, przewijanie
# bez starych probek, scalanie zadan przewijania, przewijanie MP3 (indeks przyrostowy, TOC Xing, uszkodzone pliki).
test-grajek-ciaglosc-host: $(GRAJEK_ZASOBY_DIR)/.gotowe
	@mkdir -p .bsf-test
	g++ -std=c++17 -O1 -g -Wall -Wextra -I. -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_grajek_ciaglosc_host.cpp $(GRAJEK_TEST_ZRODLA) -lz -o .bsf-test/grajek-ciaglosc
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 .bsf-test/grajek-ciaglosc

test-grajek-host: $(GRAJEK_ZASOBY_DIR)/.gotowe
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -I. -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_grajek_host.cpp $(GRAJEK_TEST_ZRODLA) -lz -o .bsf-test/grajek
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 .bsf-test/grajek

test-grajek-ui-host: $(GRAJEK_ZASOBY_DIR)/.gotowe
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra $(HOST_INCLUDES) -Ibursztyn_ui -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_grajek_ui_host.cpp $(GRAJEK_TEST_ZRODLA) -lz -o .bsf-test/grajek-ui
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 .bsf-test/grajek-ui

# Bursztynowy Importer Plikow (narzedzie hosta, Python + Tkinter): testy na jednorazowych obrazach.
# Narzedzie psf_obraz_host jest budowane z produkcyjnego kodu PSF jadra i sluzy jako niezalezny czytnik.
IMPORTER_TEST_DIR := .importer-test
$(IMPORTER_TEST_DIR)/psf_obraz_host: narzedzia/bursztynowy_importer/psf_obraz_host.cpp jadro/fs/psf.cpp jadro/fs/psf.h jadro/fs/storage_format.cpp jadro/fs/storage_format.h jadro/fs/psf_bootstrap.h
	@mkdir -p $(IMPORTER_TEST_DIR)
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra $(HOST_INCLUDES) -DBURSZTYN_PSF_HOST_TEST -fsanitize=address,undefined $< jadro/fs/storage_format.cpp jadro/fs/psf.cpp -lcrypto -o $@

$(IMPORTER_TEST_DIR)/grajek_e2e: testy/test_importer_grajek_host.cpp jadro/fs/psf.cpp jadro/fs/storage_format.cpp programy/grajek/dekoder_mp3.cpp $(wildcard programy/grajek/*.h) testy/grajek_fixtures.h
	@mkdir -p $(IMPORTER_TEST_DIR)
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra $(HOST_INCLUDES) -DBURSZTYN_PSF_HOST_TEST -fsanitize=address,undefined $< jadro/fs/storage_format.cpp jadro/fs/psf.cpp programy/grajek/dekoder_mp3.cpp -o $@

# Sterownik Intel ICH AC97 (rdzen + silnik PCM) na emulatorze kontrolera/kodeka; polityka wyboru wyjscia audio.
.PHONY: test-ac97-host
test-ac97-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -I. -fsanitize=address,undefined -fno-sanitize-recover=undefined testy/test_ac97_host.cpp -o .bsf-test/ac97
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/ac97

.PHONY: test-magazyn-host
test-magazyn-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra $(HOST_INCLUDES) -DBURSZTYN_PSF_HOST_TEST -fsanitize=address,undefined testy/test_magazyn_host.cpp jadro/fs/storage_format.cpp jadro/fs/psf.cpp -o .bsf-test/magazyn
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/magazyn
	$(PYTHON) testy/test_muzyka_opcjonalna.py

.PHONY: test-importer
test-importer: $(IMPORTER_TEST_DIR)/psf_obraz_host $(IMPORTER_TEST_DIR)/grajek_e2e
	BURSZTYN_PSF_HOST=$(abspath $(IMPORTER_TEST_DIR)/psf_obraz_host) BURSZTYN_GRAJEK_E2E=$(abspath $(IMPORTER_TEST_DIR)/grajek_e2e) $(PYTHON) testy/test_bursztynowy_importer.py

# Instalator: rzeczywisty manifest instalacji (z kernel.cpp + modulow wpisu instalatora w $(ISO_DIR)) na jednorazowych
# obrazach w .installertest/ - produkcyjny PSF/GPT i modul kontroli plikow (jadro/gui/instalacja_plikow.h).
# Wymaga zbudowanego katalogu ISO (make -j1 iso); nigdy nie dotyka wirtualny_dysk.img.
.PHONY: test-instalacja-host
test-instalacja-host:
	@test -f $(ISO_DIR)/boot/grub/grub.cfg && test -f $(ISO_DIR)/boot/zdjecia.pak || { echo "Brak $(ISO_DIR): uruchom najpierw make -j1 iso"; exit 1; }
	@mkdir -p .installertest
	rm -rf .installertest/manifest
	$(PYTHON) testy/test_instalator_zrodla_planu.py
	$(PYTHON) narzedzia/instalator/manifest_instalacji.py $(ISO_DIR) .installertest/manifest
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra $(HOST_INCLUDES) -DBURSZTYN_PSF_HOST_TEST -fsanitize=address,undefined -fno-sanitize-recover=undefined testy/test_instalacja_host.cpp jadro/fs/storage_format.cpp jadro/fs/psf.cpp -lcrypto -o .installertest/test-instalacja
	ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 .installertest/test-instalacja .installertest/manifest/manifest.tsv $(ISO_DIR)/boot/zdjecia.pak .installertest
	rm -rf .installertest/manifest

# Pojemnosc planu instalatora: produkcyjne fragmenty kernel.cpp na jednorazowych obrazach, 0-641 plikow, bledy pamieci
# i dysku (ASan/UBSan). Czesc z manifestem produkcyjnym wymaga zbudowanego $(ISO_DIR); bez niego jest pomijana jawnie.
.PHONY: test-instalator-pojemnosc
test-instalator-pojemnosc:
	@mkdir -p .installertest
	@if test -f $(ISO_DIR)/boot/grub/grub.cfg; then rm -rf .installertest/manifest-pojemnosc; \
		$(PYTHON) narzedzia/instalator/manifest_instalacji.py $(ISO_DIR) .installertest/manifest-pojemnosc && \
		HOST_CXX="$(HOST_CXX)" $(PYTHON) testy/test_instalator_pojemnosc.py .installertest/manifest-pojemnosc/manifest.tsv; \
	else HOST_CXX="$(HOST_CXX)" $(PYTHON) testy/test_instalator_pojemnosc.py; fi

# Pelny przebieg instalatora na hoscie: kontrola zrodel i tozsamosci dysku przed pierwszym zapisem, galeria, 640 plikow.
# Wymaga zbudowanego $(ISO_DIR); nie uruchamia QEMU, obrazy dyskow sa jednorazowe.
.PHONY: test-instalator-przebieg
test-instalator-przebieg:
	@test -f $(ISO_DIR)/boot/grub/grub.cfg || { echo "Brak $(ISO_DIR); najpierw zbuduj ISO"; exit 1; }
	@mkdir -p .installertest && rm -rf .installertest/manifest-przebieg
	$(PYTHON) narzedzia/instalator/manifest_instalacji.py $(ISO_DIR) .installertest/manifest-przebieg
	HOST_CXX="$(HOST_CXX)" $(PYTHON) testy/test_instalator_przebieg.py .installertest/manifest-przebieg/manifest.tsv $(ISO_DIR) $(BRB_BUILD)/uefi/brb-x64.efi

# Faza 6-R-P: wiersze '[INSTALL] progress=' instalatora niemalejace (zrodlo + pomocniki postepu; bez ISO i QEMU).
.PHONY: test-instalator-postep-host
test-instalator-postep-host:
	@mkdir -p .installertest
	$(PYTHON) testy/test_instalator_postep_logu.py
	g++ -std=c++17 -O1 -g -Wall -Wextra -I. -fsanitize=address,undefined -fno-sanitize-recover=undefined testy/test_instalator_postep_host.cpp -o .installertest/test-instalator-postep
	UBSAN_OPTIONS=halt_on_error=1 .installertest/test-instalator-postep

.PHONY: test-ikony-alfa-host
# Ikony PNG z alfa (ASan/UBSan): wspolne skalowanie IkonaPNG/ObrazIkony bez obwodek z koloru spod A=0, kompozycja
# na ciemnym/jasnym/kolorowym tle; syntetyczne i prawdziwe ikony (grajek_zasoby = oryginaly uzytkownika, ikonki).
test-ikony-alfa-host: $(GRAJEK_ZASOBY_DIR)/.gotowe
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra $(HOST_INCLUDES) -I. -fsanitize=address,undefined -fno-sanitize-recover=undefined testy/test_ikony_alfa_host.cpp obrazy/dekoder_obrazu.cpp narzedzia/tapety-btp/tapetybtp.cpp -o .bsf-test/ikony-alfa
	UBSAN_OPTIONS=halt_on_error=1 .bsf-test/ikony-alfa $(GRAJEK_ZASOBY_DIR) ikonki

.PHONY: test-muzyka-pak-host
test-muzyka-pak-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined testy/test_muzyka_pak_host.cpp -lcrypto -o .bsf-test/muzyka-pak
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/muzyka-pak

# Okno Aktualizacji z prawdziwymi czcionkami TTF: stany, uklad, przyciski, klawiatura. Podglady: AKTUALIZACJE_PODGLADY=katalog.
# Ocena startow w logach proby A/B: kontrolowana awaria 1.0.3 jest dozwolona, GRUB, inne awarie i ciche restarty nie.
.PHONY: test-proba-ab-starty
test-proba-ab-starty:
	$(PYTHON) testy/test_proba_ab_starty.py

# Czesci sa niezalezne i krotkie; test nie uruchamia maszyny wirtualnej.
AKTUALIZACJE_UI_CZESCI ?= uklad-ciemny uklad-jasny przebieg stabilnosc-ciemny stabilnosc-jasny motyw
.PHONY: test-aktualizacje-ui-ttf-host
test-aktualizacje-ui-ttf-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra $(HOST_INCLUDES) -Ibursztyn_ui -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie -ffunction-sections -fdata-sections testy/test_aktualizacje_ui_ttf_host.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp -lz -Wl,--gc-sections -o .bsf-test/aktualizacje-ui-ttf
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 sh -e -c 'for c in $(AKTUALIZACJE_UI_CZESCI); do .bsf-test/aktualizacje-ui-ttf $$c $(AKTUALIZACJE_PODGLADY); done'

# Uklad okna Grajka z prawdziwymi czcionkami TTF (BSF, DejaVu z czcionki/ttf) - metryki natywnego BursztynUI.
test-grajek-ui-ttf-host: $(GRAJEK_ZASOBY_DIR)/.gotowe
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra $(HOST_INCLUDES) -Ibursztyn_ui -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie -ffunction-sections -fdata-sections testy/test_grajek_ui_ttf_host.cpp $(GRAJEK_TEST_ZRODLA) bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp -lz -Wl,--gc-sections -o .bsf-test/grajek-ui-ttf
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 .bsf-test/grajek-ui-ttf

.PHONY: test-zasoby-grajka
test-zasoby-grajka:
	$(PYTHON) testy/test_zasoby_grajka.py

# Punkty kontrolne pracy audio w dlugich petlach jadra (sterta, VirtIO-BLK, AHCI): przerwy w muzyce przy innych
# aplikacjach (jadro/dzwiek/punkt_kontrolny_audio.h).
.PHONY: test-punkt-audio-host
test-punkt-audio-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -I. -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_punkt_kontrolny_audio_host.cpp -o .bsf-test/punkt-audio
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 .bsf-test/punkt-audio
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra $(HOST_INCLUDES) -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_punkt_audio_ahci_host.cpp -o .bsf-test/punkt-audio-ahci
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 .bsf-test/punkt-audio-ahci
	$(PYTHON) testy/test_punkt_kontrolny_audio.py

test-grajek: test-grajek-host test-grajek-ciaglosc-host test-grajek-ui-host test-grajek-ui-ttf-host test-muzyka-pak-host test-zasoby-grajka test-magazyn-host test-punkt-audio-host

# Kalendarz: komponent BursztynUI::Kalendarz (wzgledem niezaleznej referencji dat), ABI BWS 9 (czas lokalny V1),
# aplikacja Kalendarz i polozenie panelu paska zadan (ASan/UBSan).
.PHONY: test-kalendarz-host test-zasobnik-host
# Bursztynowy Zasobnik (docs/bursztynowy-zasobnik.md): rejestr/uklad/glify/panele WM, kolejka powiadomien, glosnosc
# HDA i budowa odpowiedzi BWS 107-109 wobec atrapy jadra.
test-zasobnik-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra $(HOST_INCLUDES) -Ibursztyn_ui -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_zasobnik_host.cpp -o .bsf-test/zasobnik
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 .bsf-test/zasobnik

test-kalendarz-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra $(HOST_INCLUDES) -Ibursztyn_ui -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_kalendarz_host.cpp -o .bsf-test/kalendarz
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 .bsf-test/kalendarz

# Testy hosta Menedzera zadan: czysta logika jadra (rozliczanie CPU, pamiec z tablic stron, polityka zakonczenia,
# ABI BWS 103/104), model aplikacji, rejestracja (pulpit/Start/ikony) i okno BursztynUI z ASan/UBSan.
.PHONY: test-menedzer-zadan-host
test-menedzer-zadan-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra $(HOST_INCLUDES) -Ibursztyn_ui -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_menedzer_zadan_host.cpp -o .bsf-test/menedzer-zadan
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 .bsf-test/menedzer-zadan

# Telemetria urzadzen (BWS 105, docs/menedzer-zadan-monitorowanie.md): liczniki BlockDevice, rejestr NetworkDevice,
# budowa odpowiedzi jadra i model urzadzen Menedzera zadan (ASan/UBSan).
.PHONY: test-telemetria-urzadzen-host
test-telemetria-urzadzen-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra $(HOST_INCLUDES) -DBURSZTYN_NET_HOST_TEST -fsanitize=address,undefined -fno-omit-frame-pointer sterowniki/siec/network_device.cpp testy/test_telemetria_urzadzen_host.cpp -o .bsf-test/telemetria-urzadzen
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 .bsf-test/telemetria-urzadzen

# Kazda slaba referencja w obiektach jadra musi trafic w definicje w obrazie (regresja zlego linkage hooka
# usun_warstwe, ktory zostawial okna-duchy po BWS 97/104).
.PHONY: test-slabe-hooki-jadra
test-slabe-hooki-jadra: $(KERNEL)
	$(PYTHON) testy/test_slabe_hooki_jadra.py $(KERNEL) $(filter %.o,$(OBJS))

.PHONY: test-diagnostyka-systemu-host
test-diagnostyka-systemu-host:
	@mkdir -p .input-test/diagnostyka
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -Werror -pthread $(HOST_INCLUDES) -DDIAG_HOST_TEST -DBURSZTYN_VIRTIO_HOST_TEST -fsanitize=address,undefined jadro/diag/diagnostyka_systemu.cpp jadro/diag/diagnostyka_systemu_bws.cpp sterowniki/wejscie/input_device.cpp testy/test_diagnostyka_systemu.cpp -o .input-test/diagnostyka/host
	ASAN_OPTIONS=detect_leaks=1 .input-test/diagnostyka/host

.PHONY: test-diagnostyka-qemu
test-diagnostyka-qemu: all
	$(PYTHON) testy/test_diagnostyka_qemu.py

.PHONY: test-diagnostyka-xhci-host
test-diagnostyka-xhci-host:
	@mkdir -p .input-test/diagnostyka
	$(HOST_CXX) $(HOST_INCLUDES) $(POINTING_HOST_FLAGS) -no-pie -DDIAG_HOST_TEST -DBURSZTYN_BOOT_TIMING_HOST_TEST -DBURSZTYN_XHCI_HOST_TEST -DBURSZTYN_IDT_HOST_TEST -ffunction-sections -fdata-sections testy/test_diagnostyka_xhci.cpp jadro/diag/diagnostyka_systemu.cpp jadro/arch/idt.cpp sterowniki/pci/pci.cpp sterowniki/usb/hid_pointer.cpp sterowniki/usb/xhci_ring.cpp sterowniki/wejscie/input_device.cpp -Wl,--gc-sections -o .input-test/diagnostyka/xhci
	.input-test/diagnostyka/xhci

.PHONY: test-diagnostyka-packaging
test-diagnostyka-packaging: diagnostyka_blob.o
	$(PYTHON) testy/test_diagnostyka_packaging.py

.PHONY: test-husarz-engine-host test-husarz-runtime-host

test-husarz-engine-host:
	@mkdir -p .husarz-test
	$(HOST_CXX) -std=c++17 -fcoroutines -O1 -g -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined -fno-omit-frame-pointer $(HOST_INCLUDES) testy/test_husarz_engine.cpp -o .husarz-test/engine
	ASAN_OPTIONS=detect_leaks=1 .husarz-test/engine

test-husarz-runtime-host:
	@mkdir -p .husarz-test
	$(HOST_CXX) -std=c++17 -fcoroutines -O1 -fno-inline -g -Wall -Wextra -Wpedantic -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie -ffunction-sections -fdata-sections $(HOST_INCLUDES) testy/test_husarz_runtime.cpp obrazy/dekoder_obrazu.cpp narzedzia/tapety-btp/tapetybtp.cpp -Wl,--gc-sections -o .husarz-test/runtime
	ASAN_OPTIONS=detect_leaks=1 .husarz-test/runtime

.PHONY: test-husarz-qemu
test-husarz-qemu: iso
	$(PYTHON) testy/test_husarz_qemu.py

.PHONY: test-user-fault-policy test-user-fault-qemu-build

test-user-fault-policy:
	@mkdir -p .husarz-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined testy/test_user_fault_policy.cpp -o .husarz-test/user-fault-policy
	.husarz-test/user-fault-policy

# Substitute only the browser payload in a separate linked test kernel. The
# production kernel, browser BUR and ordinary ISO are never overwritten.
test-user-fault-qemu-build: all
	@mkdir -p .husarz-test/user-fault
	$(CC) $(ASM_FLAGS) -c narzedzia/fixtures/husarz/user_fault.S -o .husarz-test/user-fault/probe.o
	$(LD) --gc-sections -T $(call bur_linker,$(PRZEGLADARKA_LINKER)) $(RING3_LDFLAGS) .husarz-test/user-fault/probe.o ring3_ssp.o -o .husarz-test/user-fault/probe.elf
	$(BUR_CONVERT) .husarz-test/user-fault/probe.elf .husarz-test/user-fault/przegladarka.bin
	cd .husarz-test/user-fault && $(LD) -r -b binary przegladarka.bin -o probe-blob.o
	$(CXX) $(KERNEL_LDFLAGS) -o .husarz-test/user-fault/kernel.bin $(filter-out przegladarka_blob.o,$(OBJS)) .husarz-test/user-fault/probe-blob.o -lgcc

.PHONY: test-user-page-fault-qemu-build
test-user-page-fault-qemu-build: all
	@mkdir -p .husarz-test/user-page-fault
	$(CC) $(ASM_FLAGS) -DHUSARZ_FAULT_PAGE=1 -c narzedzia/fixtures/husarz/user_fault.S -o .husarz-test/user-page-fault/probe.o
	$(LD) --gc-sections -T $(call bur_linker,$(PRZEGLADARKA_LINKER)) $(RING3_LDFLAGS) .husarz-test/user-page-fault/probe.o ring3_ssp.o -o .husarz-test/user-page-fault/probe.elf
	$(BUR_CONVERT) .husarz-test/user-page-fault/probe.elf .husarz-test/user-page-fault/przegladarka.bin
	cd .husarz-test/user-page-fault && $(LD) -r -b binary przegladarka.bin -o probe-blob.o
	$(CXX) $(KERNEL_LDFLAGS) -o .husarz-test/user-page-fault/kernel.bin $(filter-out przegladarka_blob.o,$(OBJS)) .husarz-test/user-page-fault/probe-blob.o -lgcc

.PHONY: test-husarz-stack
test-husarz-stack: przegladarka_tmp.o
	$(PYTHON) testy/test_husarz_stack.py

.PHONY: test-husarz-fidelity-host
test-husarz-fidelity-host:
	@mkdir -p .husarz-test
	$(HOST_CXX) -std=c++17 -fcoroutines -O1 -g -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie $(HOST_INCLUDES) testy/test_husarz_fidelity.cpp -o .husarz-test/fidelity
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .husarz-test/fidelity

.PHONY: test-husarz-layout-host
test-husarz-layout-host:
	@mkdir -p .husarz-test
	$(HOST_CXX) -std=c++17 -fcoroutines -O1 -g -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie $(HOST_INCLUDES) testy/test_husarz_layout.cpp -o .husarz-test/layout
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .husarz-test/layout

.PHONY: test-husarz-performance-host
test-husarz-performance-host:
	@mkdir -p .husarz-test
	$(HOST_CXX) -std=c++17 -fcoroutines -O1 -g -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie $(HOST_INCLUDES) testy/test_husarz_performance.cpp -o .husarz-test/performance
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .husarz-test/performance

.PHONY: test-husarz-selection-host
test-husarz-selection-host:
	@mkdir -p .husarz-test
	$(HOST_CXX) -std=c++17 -fcoroutines -O1 -g -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie $(HOST_INCLUDES) testy/test_husarz_selection.cpp -o .husarz-test/selection
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .husarz-test/selection

.PHONY: test-husarz-gif-host
test-husarz-gif-host:
	@mkdir -p .husarz-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -Wno-unused-function -Wno-unused-parameter -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie $(HOST_INCLUDES) testy/test_husarz_gif.cpp obrazy/dekoder_obrazu.cpp narzedzia/tapety-btp/tapetybtp.cpp -o .husarz-test/gif
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .husarz-test/gif

.PHONY: test-husarz-javascript-host
test-husarz-javascript-host:
	@mkdir -p .husarz-test
	$(HOST_CXX) -std=c++17 -fcoroutines -O1 -g -Wall -Wextra -Wno-misleading-indentation -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie $(HOST_INCLUDES) testy/test_husarz_javascript.cpp -o .husarz-test/javascript
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .husarz-test/javascript

.PHONY: test-fpu-host
test-fpu-host:
	@mkdir -p .husarz-test
	$(HOST_CXX) -std=c++17 -O2 -mno-sse -mno-sse2 -mno-mmx $(HOST_INCLUDES) testy/test_fpu_host.cpp -o .husarz-test/fpu
	.husarz-test/fpu

fpu_probe_tmp.o: programy/fpu_probe.cpp jadro/arch/fpu.h jadro/gui/bursztyn_gui.h
	$(CXX) $(RING3_FLAGS) -mgeneral-regs-only -I. -Os -c $< -o $@
fpu_probe_blob.o: fpu_probe_tmp.o bursztyn_gui_minimal.o $(PRZEGLADARKA_LINKER)
	$(LD) --defsym=HUSARZ_WORKER_BUILD=1 --gc-sections -T $(call bur_linker,$(PRZEGLADARKA_LINKER)) $(RING3_LDFLAGS) fpu_probe_tmp.o bursztyn_gui_minimal.o -o fpu_probe.elf
	$(BUR_CONVERT) fpu_probe.elf fpu_probe.bin
	$(PYTHON) narzedzia/kompresuj_blob.py fpu_probe.bin fpu_probe.bin.bz
	$(LD) -r -b binary fpu_probe.bin.bz -o $@

.PHONY: test-kernel-simd
test-kernel-simd: $(KERNEL)
	$(PYTHON) testy/test_kernel_simd.py $(KERNEL)

.PHONY: test-network-lease-host
test-network-lease-host:
	@mkdir -p .husarz-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-pie -no-pie $(HOST_INCLUDES) testy/test_network_lease.cpp -o .husarz-test/network-lease
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .husarz-test/network-lease

.PHONY: test-husarz-css-host
test-husarz-css-host:
	@mkdir -p .husarz-test
	$(HOST_CXX) -std=c++17 -fcoroutines -O0 -g -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie $(HOST_INCLUDES) testy/test_husarz_css_compat.cpp -o .husarz-test/css-compat
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .husarz-test/css-compat

.PHONY: test-husarz-bidi-host
test-husarz-bidi-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -fcoroutines -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie -ffunction-sections -fdata-sections $(HOST_INCLUDES) testy/test_husarz_bidi.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp -Wl,--gc-sections -o .bsf-test/husarz-bidi
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/husarz-bidi

.PHONY: bench-husarz-bidi
bench-husarz-bidi:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -fcoroutines -O2 -fno-pie -no-pie -ffunction-sections -fdata-sections $(HOST_INCLUDES) testy/bench_husarz_bidi.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp -Wl,--gc-sections -o .bsf-test/bench-husarz-bidi
	.bsf-test/bench-husarz-bidi

.PHONY: test-bsf-host
test-bsf-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie -ffunction-sections -fdata-sections testy/test_bsf.cpp bsf/bsf.cpp -Wl,--gc-sections -o .bsf-test/bsf-host
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/bsf-host

.PHONY: test-bsf-ui-host
test-bsf-ui-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -fcoroutines -O0 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie -ffunction-sections -fdata-sections $(HOST_INCLUDES) testy/test_bsf_ui.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp -Wl,--gc-sections -o .bsf-test/ui-host
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/ui-host

.PHONY: profile-bsf-host
profile-bsf-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O2 -ffunction-sections -fdata-sections narzedzia/profile_bsf.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp -Wl,--gc-sections -o .bsf-test/profile
	.bsf-test/profile

.PHONY: test-desktop-ttf-host
test-desktop-ttf-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -fcoroutines -O0 -g0 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie -ffunction-sections -fdata-sections $(HOST_INCLUDES) testy/test_desktop_ttf.cpp bursztyn_ui/ikona_png.cpp obrazy/dekoder_obrazu.cpp narzedzia/tapety-btp/tapetybtp.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp -Wl,--gc-sections -o .bsf-test/desktop-ttf-host
	ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/desktop-ttf-host

.PHONY: test-slider-pixels-host
test-slider-pixels-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-pie -no-pie -ffunction-sections -fdata-sections testy/test_slider_pixels.cpp -Wl,--gc-sections -o .bsf-test/slider-pixels
	ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/slider-pixels

.PHONY: test-desktop-rubber-host
test-desktop-rubber-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -fcoroutines -O0 -g0 -DBURSZTYN_RUBBER_ONLY -fsanitize=address,undefined -fno-pie -no-pie -ffunction-sections -fdata-sections $(HOST_INCLUDES) testy/test_desktop_ttf.cpp bursztyn_ui/ikona_png.cpp obrazy/dekoder_obrazu.cpp narzedzia/tapety-btp/tapetybtp.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp -Wl,--gc-sections -o .bsf-test/rubber-interleave-final
	ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/rubber-interleave-final

wsparcie_mecenasi_blob.o: dane/sponsorze/mecenasi.txt
	$(LD) -r -b binary $< -o $@

wsparcie_sponsorzy_blob.o: dane/sponsorze/sponsorzy.txt
	$(LD) -r -b binary $< -o $@

wsparcie_wkladtworczy_blob.o: dane/sponsorze/wkladtworczy.txt
	$(LD) -r -b binary $< -o $@

.PHONY: test-display-geometry-host test-display-snapshot-host
test-display-geometry-host: $(filter-out .wm-test/runtime-host/testy/test_splash_production_path.o,$(STARTUP_HOST_OBJECTS)) .wm-test/runtime-host/pmm.o
	$(HOST_CXX) $(HOST_INCLUDES) $(STARTUP_HOST_FLAGS) -DBURSZTYN_PMM_HOST_TEST -Wl,--gc-sections testy/test_display_geometry_host.cpp jadro/gui/ekran_format.cpp $^ -o .wm-test/display-geometry
	ASAN_OPTIONS=$(STARTUP_ASAN_OPTIONS) UBSAN_OPTIONS=halt_on_error=1 .wm-test/display-geometry

test-display-snapshot-host:
	@mkdir -p .wm-test
	$(HOST_CXX) -std=c++17 -O1 -g $(HOST_INCLUDES) -ffunction-sections -fdata-sections -fsanitize=address,undefined testy/test_display_snapshot.cpp -Wl,--gc-sections jadro/bws/pzb_domeny.cpp jadro/bws/pzb_delegacja.cpp testy/pzb_kontekst_fixture.cpp -o .wm-test/display-snapshot
	ASAN_OPTIONS=$(STARTUP_ASAN_OPTIONS) UBSAN_OPTIONS=halt_on_error=1 .wm-test/display-snapshot

# Keep new retained-paint dependencies explicit for checkouts carrying older .d files.
grafika.o syscalls.o bursztyn_gui_base.o bursztyn_gui_minimal.o menedzer_okien_tmp.o: jadro/bws/bws_gui_batch.h
skladacz_obrazu.o: jadro/gui/desktop_modeset.h jadro/gui/display_geometry.h
menedzer_okien_tmp.o: jadro/gui/desktop_selection_paint.h

.PHONY: test-settings-themes-power-host
test-settings-themes-power-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O0 -g -fsanitize=address,undefined -fno-pie -no-pie -ffunction-sections -fdata-sections testy/test_settings_themes_power.cpp bursztyn_ui/ikona_png.cpp obrazy/dekoder_obrazu.cpp narzedzia/tapety-btp/tapetybtp.cpp -Wl,--gc-sections -o .bsf-test/settings-themes-power
	ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/settings-themes-power

menedzer_okien_tmp.o: jadro/gui/start_menu_ui.h obrazy/dekoder_obrazu.h
# Kalendarz paska zadan (klik zegara) i data z BWS 9.
menedzer_okien_tmp.o: jadro/gui/kalendarz_paska.h jadro/gui/taskbar_clock.h jadro/gui/start_menu_model.h jadro/gui/app_icons.h jadro/gui/app_identity.h jadro/bws/czas_lokalny.h

ikona_zasilania_blob.o: ikonki/przyciskzasilania.png
	$(LD) -r -b binary $< -o $@

ikona_uruchomponownie_blob.o: ikonki/przyciskuruchomponownie.png
	$(LD) -r -b binary $< -o $@

ikona_zamknij_blob.o: ikonki/przyciskzamknij.png
	$(LD) -r -b binary $< -o $@

ikona_uspij_blob.o: ikonki/przyciskuspij.png
	$(LD) -r -b binary $< -o $@

ikona_zablokuj_blob.o: ikonki/przyciskzablokuj.png
	$(LD) -r -b binary $< -o $@

ikona_nav_wstecz_blob.o: ikonki/nav_wstecz.png
	$(LD) -r -b binary $< -o $@

ikona_nav_dalej_blob.o: ikonki/nav_dalej.png
	$(LD) -r -b binary $< -o $@

ikona_nav_wgore_blob.o: ikonki/nav_wgore.png
	$(LD) -r -b binary $< -o $@

ikona_folder_blob.o: ikonki/folder.png
	$(LD) -r -b binary $< -o $@

ikona_plik_blob.o: ikonki/plik.png
	$(LD) -r -b binary $< -o $@

ikona_app_notatnik_blob.o: ikonki/app_notatnik.png
	$(LD) -r -b binary $< -o $@

ikona_app_kalkulator_blob.o: ikonki/app_kalkulator.png
	$(LD) -r -b binary $< -o $@

ikona_app_husarz_blob.o: ikonki/app_husarz.png
	$(LD) -r -b binary $< -o $@

ikona_app_testy_blob.o: ikonki/app_testy.png
	$(LD) -r -b binary $< -o $@

ikona_app_snake_blob.o: ikonki/app_snake.png
	$(LD) -r -b binary $< -o $@

ikona_app_eksplorator_blob.o: ikonki/app_eksplorator.png
	$(LD) -r -b binary $< -o $@

ikona_app_obrazy_blob.o: ikonki/app_obrazy.png
	$(LD) -r -b binary $< -o $@

ikona_app_demo_ui_blob.o: ikonki/app_demo_ui.png
	$(LD) -r -b binary $< -o $@

ikona_app_kontrolki2_blob.o: ikonki/app_kontrolki2.png
	$(LD) -r -b binary $< -o $@

ikona_app_kontrolki3_blob.o: ikonki/app_kontrolki3.png
	$(LD) -r -b binary $< -o $@

ikona_app_kontrolki4_blob.o: ikonki/app_kontrolki4.png
	$(LD) -r -b binary $< -o $@

ikona_app_aktualizacje_blob.o: ikonki/app_aktualizacje.png
	$(LD) -r -b binary $< -o $@

ikona_app_ustawienia_blob.o: ikonki/app_ustawienia.png
	$(LD) -r -b binary $< -o $@

ikona_app_test_dzwieku_blob.o: ikonki/app_test_dzwieku.png
	$(LD) -r -b binary $< -o $@

ikona_app_diagnostyka_blob.o: ikonki/app_diagnostyka.png
	$(LD) -r -b binary $< -o $@

ikona_app_shell_blob.o: ikonki/app_shell.png
	$(LD) -r -b binary $< -o $@

ikona_app_ustawienia_ekranu_blob.o: ikonki/app_ustawienia_ekranu.png
	$(LD) -r -b binary $< -o $@

ikona_app_menedzer_zadan_blob.o: ikonki/app_menedzer_zadan.png
	$(LD) -r -b binary $< -o $@

ikona_app_kalendarz_blob.o: ikonki/app_kalendarz.png
	$(LD) -r -b binary $< -o $@

ikona_app_tapety_blob.o: ikonki/app_tapety.png
	$(LD) -r -b binary $< -o $@

ikona_png_ring3.o: bursztyn_ui/ikona_png.cpp bursztyn_ui/ikona_png.h
	$(CXX) $(RING3_FLAGS) -Os -fstack-usage -c $< -o $@

.PHONY: test-power-png-host
test-power-png-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-pie -no-pie -fno-omit-frame-pointer obrazy/test_ikona_png.cpp obrazy/dekoder_obrazu.cpp narzedzia/tapety-btp/tapetybtp.cpp -o .bsf-test/power-png-decoder
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/power-png-decoder

image_png_ring3.o: obrazy/dekoder_obrazu.cpp obrazy/dekoder_obrazu.h obrazy/vendor/stb_image.h
	$(CXX) $(RING3_FLAGS) -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -Os -DBURSZTYN_PNG_ONLY=1 -fstack-usage -c $< -o $@

.PHONY: test-stack-protector-host test-stack-protector-qemu test-stack-protector test-bws-abuse-qemu test-fuzz-smoke fuzz-extended test-bur-v2-aslr-host test-security-hardening
test-stack-protector-host:
	@mkdir -p .ssp-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -Wpedantic $(HOST_INCLUDES) -fsanitize=address,undefined testy/test_stack_protector_host.cpp -o .ssp-test/test_ssp_asan
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .ssp-test/test_ssp_asan
	$(HOST_CXX) -std=c++17 -O2 -g -Wall -Wextra -Wpedantic $(HOST_INCLUDES) -fstack-protector-strong -DBURSZTYN_SSP_DEATH_TEST=1 testy/test_stack_protector_host.cpp -o .ssp-test/test_ssp_death
	.ssp-test/test_ssp_death

test-stack-protector-qemu: iso
	$(PYTHON) testy/test_stack_protector_qemu.py

test-stack-protector: test-stack-protector-host test-stack-protector-qemu

test-bws-abuse-qemu: iso
	$(PYTHON) testy/test_bws_abuse_qemu.py

test-fuzz-smoke:
	$(PYTHON) narzedzia/run_fuzz_suite.py --mode=smoke

fuzz-extended:
	$(PYTHON) narzedzia/run_fuzz_suite.py --mode=extended

test-bur-v2-aslr-host:
	@mkdir -p .aslr-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -Wpedantic $(HOST_INCLUDES) -DBURSZTYN_LOADER_HOST_TEST -fsanitize=address,undefined jadro/fs/loader.cpp testy/test_bur_v2_aslr_host.cpp -o .aslr-test/test_bur_v2_aslr_host
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .aslr-test/test_bur_v2_aslr_host

# Host-only security slice (szybki fragment gate'u security).
test-security-host: test-stack-protector-host test-bur-v2-aslr-host test-fuzz-smoke

# Pelny gate bezpieczenstwa: host + QEMU SSP/abuse + guard-page.
# Opcjonalnie: make test-security STACK_AUDIT=1
test-security: test-security-host test-stack-protector-qemu test-bws-abuse-qemu test-guard-page
	@if [ "$(STACK_AUDIT)" = "1" ]; then $(MAKE) audit-stos-jadra; fi

# Alias wstecznie kompatybilny — teraz obejmuje tez QEMU abuse i guard-page.
test-security-hardening: test-security

# Szybki lokalny gate przed commitem (bez fuzz-extended).
test-smoke: test-stack-protector-host test-bur-v2-aslr-host test-fuzz-smoke \
	test-virtio-pci test-motywy-unit test-wm-click-routing test-normal-boot \
	test-startup-visibility test-compositor-cursor test-powitanie

test: test-smoke

# Regresja produktowa (dluzsza matryca QEMU/host).
test-regression: test-virtio-qemu test-virtio-blk-qemu test-virtio-net-qemu \
	test-virtio-gpu-qemu test-virtio-input-qemu \
	test-ota installer-test \
	test-husarz-engine-host test-input-coexistence-host \
	test-hda-regression-qemu

# Nocny przebieg: security + regression + pelny fuzz.
test-nightly: test-security test-regression fuzz-extended

# Orkiestrator z timeoutami i raportem JSON w .local-ci/
MODE ?= smoke
test-local-suite:
	$(PYTHON) narzedzia/run_local_suite.py --mode=$(MODE)


.PHONY: bur-format-force bur-v1 bur-v2 test-bur-v2-qemu test-bur-v2-converter
.bur-format-config: bur-format-force
	@printf '%s\n' '$(BUR_FORMAT)' > $@.tmp
	@cmp -s $@.tmp $@ || mv $@.tmp $@
	@rm -f $@.tmp
aktualizacje_tmp.o bsf_bitmap.o bsf_core.o bsf_runtime.o bsf_terminal.o btp_ring3.o bursztyn_gui_base.o bursztyn_gui_minimal_base.o demo_ui_tmp.o diagnostyka_tmp.o ekran_format_ring3.o ekran_tmp.o eksplorator_tmp.o fpu_probe_tmp.o husarz_worker_tmp.o ikona_png_ring3.o image_png_ring3.o image_ring3.o instalator_tmp.o kalkulator_tmp.o kontrolki2_tmp.o kontrolki3tmp.o kontrolki4tmp.o menedzer_okien_tmp.o menedzer_zadan_tmp.o tarcza_tmp.o kalendarz_tmp.o grajek_tmp.o grajek_mp3_tmp.o notatnik_tmp.o przegladarka_obrazow_tmp.o przegladarka_tmp.o repro_tmp.o ring3_ssp.o shell_tmp.o snake_tmp.o okno_informacyjne_tmp.o tapety_tmp.o test_dzwieku_tmp.o test_tmp.o ustawienia_tmp.o: .bur-format-config
bur-v1:
	$(MAKE) BUR_FORMAT=1 all ustawienia_blob.o
bur-v2:
	$(MAKE) BUR_FORMAT=2 all ustawienia_blob.o

test-bur-v2-qemu: all
	$(PYTHON) narzedzia/test_bur_v2_qemu.py

.PHONY: test-bsf-graphemes-host
test-bsf-graphemes-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-pie -no-pie narzedzia/test_bsf_graphemes.cpp bsf/bsf.cpp -o .bsf-test/graphemes
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/graphemes

$(GRUB_CFG): czcionki/release-fonts.txt narzedzia/bsf_release_assets.py
bsf_core.o: bsf/unicode.inc bsf/unicode_data.inc

.PHONY: test-notepad-unicode-host
test-notepad-unicode-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -fcoroutines -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie -ffunction-sections -fdata-sections -I. narzedzia/test_notepad_unicode.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp -Wl,--gc-sections -o .bsf-test/notepad-unicode
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/notepad-unicode

.PHONY: test-notatnik-polski-host
test-notatnik-polski-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -fcoroutines -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie -ffunction-sections -fdata-sections -I. testy/test_notatnik_polski_host.cpp sterowniki/wejscie/klawiatura.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp -Wl,--gc-sections -o .bsf-test/notatnik-polski
	ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/notatnik-polski

.PHONY: test-notepad-bidi-host
test-notepad-bidi-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -fcoroutines -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie -ffunction-sections -fdata-sections -I. testy/test_notepad_bidi.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp -Wl,--gc-sections -o .bsf-test/notepad-bidi
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/notepad-bidi

.PHONY: test-bursztynui-bidi-host
test-bursztynui-bidi-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -fcoroutines -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie -ffunction-sections -fdata-sections -I. testy/test_bursztynui_bidi.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp -Wl,--gc-sections -o .bsf-test/bursztynui-bidi
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/bursztynui-bidi

.PHONY: bench-notepad-bidi
bench-notepad-bidi:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -fcoroutines -O2 -fno-pie -no-pie -ffunction-sections -fdata-sections -I. testy/bench_notepad_bidi.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp -Wl,--gc-sections -o .bsf-test/bench-notepad-bidi
	.bsf-test/bench-notepad-bidi

.PHONY: fuzz-bsf-coverage-host
fuzz-bsf-coverage-host:
	@mkdir -p .bsf-test/fuzz-corpus
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -fsanitize=address,undefined -fsanitize-coverage=trace-pc -fno-omit-frame-pointer -fno-pie -ffunction-sections -fdata-sections -c bsf/bsf.cpp -o .bsf-test/bsf-coverage.o
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie -ffunction-sections -fdata-sections narzedzia/fuzz_bsf_coverage.cpp .bsf-test/bsf-coverage.o -Wl,--gc-sections -o .bsf-test/fuzz-bsf-coverage
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/fuzz-bsf-coverage czcionki/ttf/DejaVuSans.ttf .bsf-test/fuzz-corpus 10000

.PHONY: bsf-editor-observer
bsf-editor-observer: .bsf-test/editor-observer.json
.bsf-test/editor-observer.json: narzedzia/bsf_editor_observer.cpp programy/notatnik/notatnik.cpp $(wildcard bursztyn_ui/*.h) bsf/edit.h
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -fcoroutines -O0 -ffunction-sections -fdata-sections -Wno-invalid-offsetof $< -Wl,--gc-sections -o .bsf-test/editor-observer
	.bsf-test/editor-observer > $@

.PHONY: test-usb-keyboard-repeat-host
test-usb-keyboard-repeat-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-pie -no-pie -I. narzedzia/test_usb_keyboard_repeat.cpp -o .bsf-test/usb-keyboard-repeat
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/usb-keyboard-repeat

.PHONY: test-bsf-resources-host
test-bsf-resources-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -fcheck-new -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie -ffunction-sections -fdata-sections -I. narzedzia/test_bsf_resources.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp -Wl,--gc-sections -o .bsf-test/resources
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/resources

bsf_terminal.o: bsf/terminal.cpp bsf/terminal.h bsf/terminal_width.inc
	$(CXX) $(RING3_FLAGS) -Os -c $< -o $@

.PHONY: test-shell-ttf-host
test-shell-ttf-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -DBSF_NATIVE=1 -ffunction-sections -fdata-sections -fsanitize=address,undefined -fno-pie -no-pie testy/test_shell_terminal.cpp bsf/bsf.cpp bsf/terminal.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp -Wl,--gc-sections -o .bsf-test/shell-ttf
	ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/shell-ttf

.PHONY: bsf-display-layout
bsf-display-layout:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -I. -ffunction-sections -fdata-sections narzedzia/bsf_display_layout.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp -Wl,--gc-sections -o .bsf-test/display-layout-generator
	.bsf-test/display-layout-generator

.PHONY: bsf-installer-observer
bsf-installer-observer:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -fcoroutines -O0 -ffunction-sections -fdata-sections -I. narzedzia/bsf_installer_observer.cpp -Wl,--gc-sections -o .bsf-test/installer-observer
	.bsf-test/installer-observer > .bsf-test/installer-observer.json

.PHONY: test-package-signature-host
test-package-signature-host: test_dzwieku_blob.o
	$(PYTHON) testy/test_podpis_paczki.py

# Bounded graphics telemetry is shared by production and host fixtures.
grafika.o skladacz_obrazu.o virtio_gpu.o ekran.o: jadro/gui/graphics_perf.h

grafika.o skladacz_obrazu.o ekran.o kernel.o: jadro/gui/display_mode_policy.h

grafika.o skladacz_obrazu.o: jadro/gui/graphics_copy.h

bufory_grafiki.o: jadro/gui/graphics_perf.h
.PHONY: test-display-mode-policy
test-display-mode-policy:
	@mkdir -p .wm-test
	$(HOST_CXX) -std=c++17 -O2 -I. -fsanitize=address,undefined testy/test_display_mode_policy.cpp -o .wm-test/display-mode-policy
	.wm-test/display-mode-policy

# The source moved to jadro/mm; retain the shared host fixture object path.
.wm-test/runtime-host/pmm.o: jadro/mm/pmm.cpp
	@mkdir -p $(@D)
	$(HOST_CXX) $(HOST_INCLUDES) $(STARTUP_HOST_FLAGS) -MMD -MP -c $< -o $@

virtio_gpu.o: jadro/gui/display_mode_policy.h

# ---------------------------------------------------------------- BSF 2.0
.PHONY: test-bsf2-kernel-abi-host test-bsf-bidi-host test-bsf-shaping-host test-bsf-layout-host test-bsf2-host bsf-shaping-oracle
test-bsf-bidi-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie testy/test_bsf_bidi.cpp $(BSF2_SOURCES) bsf/bsf.cpp -o .bsf-test/bidi
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/bidi
test-bsf-shaping-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie testy/test_bsf_shaping.cpp $(BSF2_SOURCES) bsf/bsf.cpp -o .bsf-test/shaping
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/shaping
test-bsf-layout-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie testy/test_bsf_layout.cpp $(BSF2_SOURCES) bsf/bsf.cpp -o .bsf-test/layout
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/layout
# Regenerate expectations with the host HarfBuzz (development oracle only).
bsf-shaping-oracle:
	$(PYTHON) narzedzia/generate_bsf_shaping_oracle.py
test-bsf2-host: test-bsf-bidi-host test-bsf-shaping-host test-bsf-layout-host test-bsf2-kernel-abi-host
.PHONY: test-bsf21-layout-host
test-bsf21-layout-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie testy/test_bsf21_layout.cpp $(BSF2_SOURCES) bsf/bsf.cpp -o .bsf-test/bsf21-layout
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/bsf21-layout

# ---- BSF 2.2 font formats (host; FreeType/HarfBuzz are test-only oracles) --
BSF22_SAN := -std=c++17 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie
BSF22_ENV := ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1
FREETYPE_CFLAGS = $(shell pkg-config --cflags freetype2)
FREETYPE_LIBS = $(shell pkg-config --libs freetype2)
.PHONY: test-bsf22-cff-host test-bsf22-shaping-host test-bsf22-host test-bsf22-collections-host
test-bsf22-cff-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) $(BSF22_SAN) $(FREETYPE_CFLAGS) testy/test_bsf22_cff.cpp bsf/bsf.cpp $(FREETYPE_LIBS) -o .bsf-test/bsf22-cff
	$(BSF22_ENV) .bsf-test/bsf22-cff
# Same production shaper as test-bsf-shaping-host, BSF 2.2 format corpora.
test-bsf22-shaping-host: test-bsf-shaping-host
	$(BSF22_ENV) .bsf-test/shaping testy/fixtures/bsf22/shaping_cff.tsv --subset
	$(BSF22_ENV) .bsf-test/shaping testy/fixtures/bsf22/shaping_variations.tsv --subset
	$(BSF22_ENV) .bsf-test/shaping testy/fixtures/bsf22/shaping_emoji.tsv --subset
test-bsf22-collections-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) $(BSF22_SAN) -fcheck-new $(FREETYPE_CFLAGS) testy/test_bsf22_collections.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp $(FREETYPE_LIBS) -o .bsf-test/bsf22-collections
	$(BSF22_ENV) .bsf-test/bsf22-collections
.PHONY: test-bsf22-font-catalog-host
test-bsf22-font-catalog-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) $(BSF22_SAN) -fcheck-new $(FREETYPE_CFLAGS) testy/test_bsf22_font_catalog.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp bsf/terminal.cpp $(FREETYPE_LIBS) -o .bsf-test/bsf22-font-catalog
	$(BSF22_ENV) .bsf-test/bsf22-font-catalog
# Vendored Brotli decoder (bsf/vendor/brotli, v1.1.0, MIT) — WOFF2 only.
BROTLI_INCLUDES := -Ibsf/vendor/brotli/include
BROTLI_HOST_OBJECTS := $(patsubst bsf/vendor/brotli/%.c,.bsf-test/brotli-host/%.o,$(BROTLI_DEC_SOURCES))
.bsf-test/brotli-host/%.o: bsf/vendor/brotli/%.c
	@mkdir -p $(dir $@)
	$(HOST_CC) -std=c99 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer $(BROTLI_INCLUDES) -c $< -o $@
.PHONY: test-bsf22-woff-host
test-bsf22-woff-host: $(BROTLI_HOST_OBJECTS)
	$(HOST_CXX) $(HOST_INCLUDES) $(BSF22_SAN) $(BROTLI_INCLUDES) $(FREETYPE_CFLAGS) testy/test_bsf22_woff.cpp bsf/webfont.cpp bsf/bsf.cpp $(BROTLI_HOST_OBJECTS) $(FREETYPE_LIBS) -o .bsf-test/bsf22-woff
	$(BSF22_ENV) .bsf-test/bsf22-woff
test-bsf22-host: test-bsf22-cff-host test-bsf22-shaping-host test-bsf22-collections-host test-bsf22-font-catalog-host test-bsf22-woff-host test-bsf22-husarz-webfonts-host test-bsf22-variations-host test-bsf22-color-host test-bsf22-emoji-host

# BWS 51 (incl. command 2) boundary/negative tests on the production handler
# source with a simulated Ring 3 address space, Ring 3 blob validation and the
# desktop BMP Multiboot2 module validator.
test-bsf2-kernel-abi-host: testy/test_bsf2_kernel_abi.cpp jadro/gui/czcionka_systemowa.cpp jadro/rdzen/obrazy_startowe.h bsf/unicode_layout.h bsf/unicode_layout_index.h bsf/unicode_layout_data.inc
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -I. -Ijadro/bws -Ijadro/gui -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_bsf2_kernel_abi.cpp -o .bsf-test/kernel-abi
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/kernel-abi

# BSF 2.0 coverage-guided fuzzing (ASan + UBSan + trace-pc) on testy/fuzz/fuzz_engine.h.
# Iterations: BSF2_FUZZ_ITERS (default per target below). Corpora: .fuzz-corpus/bsf2.
BSF2_FUZZ_FLAGS := -std=c++17 -O1 -g -I. -fsanitize=address,undefined -fsanitize-coverage=trace-pc -fno-omit-frame-pointer
BSF2_FUZZ_ENV := ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1
.PHONY: fuzz-bsf2-smoke
fuzz-bsf2-smoke:
	@mkdir -p .fuzz-build/bsf2 .fuzz-corpus/bsf2
	$(HOST_CXX) $(BSF2_FUZZ_FLAGS) testy/fuzz/fuzz_bsf_bidi.cpp $(BSF2_SOURCES) bsf/bsf.cpp -o .fuzz-build/bsf2/fuzz_bsf_bidi
	$(HOST_CXX) $(BSF2_FUZZ_FLAGS) testy/fuzz/fuzz_bsf_layout.cpp $(BSF2_SOURCES) bsf/bsf.cpp -o .fuzz-build/bsf2/fuzz_bsf_layout
	$(HOST_CXX) $(BSF2_FUZZ_FLAGS) testy/fuzz/fuzz_bsf_otl.cpp $(BSF2_SOURCES) bsf/bsf.cpp -o .fuzz-build/bsf2/fuzz_bsf_otl
	$(BSF2_FUZZ_ENV) .fuzz-build/bsf2/fuzz_bsf_bidi --iterations=$(or $(BSF2_FUZZ_ITERS),20000) --corpus-out=.fuzz-corpus/bsf2/bidi --metrics-out=.fuzz-build/bsf2/bidi.json
	$(BSF2_FUZZ_ENV) .fuzz-build/bsf2/fuzz_bsf_layout --iterations=$(or $(BSF2_FUZZ_ITERS),5000) --corpus-out=.fuzz-corpus/bsf2/layout --metrics-out=.fuzz-build/bsf2/layout.json
	$(BSF2_FUZZ_ENV) .fuzz-build/bsf2/fuzz_bsf_otl --iterations=$(or $(BSF2_FUZZ_ITERS),3000) --corpus-out=.fuzz-corpus/bsf2/otl --metrics-out=.fuzz-build/bsf2/otl.json

# BSF 2.1 editing and Husarz bidi fuzzers (ASan + UBSan + trace-pc).
.PHONY: fuzz-bsf21-smoke
fuzz-bsf21-smoke:
	@mkdir -p .fuzz-build/bsf21 .fuzz-corpus/bsf21
	$(HOST_CXX) $(BSF2_FUZZ_FLAGS) testy/fuzz/fuzz_bsf21_editing.cpp $(BSF2_SOURCES) bsf/bsf.cpp -o .fuzz-build/bsf21/fuzz_bsf21_editing
	$(HOST_CXX) $(BSF2_FUZZ_FLAGS) -fcoroutines -fno-pie -no-pie -ffunction-sections -fdata-sections $(HOST_INCLUDES) -Itesty testy/fuzz/fuzz_husarz_bidi.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp -Wl,--gc-sections -o .fuzz-build/bsf21/fuzz_husarz_bidi
	$(BSF2_FUZZ_ENV) .fuzz-build/bsf21/fuzz_bsf21_editing --iterations=$(or $(BSF21_FUZZ_ITERS),4000) --corpus-out=.fuzz-corpus/bsf21/editing --metrics-out=.fuzz-build/bsf21/editing.json
	$(BSF2_FUZZ_ENV) .fuzz-build/bsf21/fuzz_husarz_bidi --iterations=$(or $(BSF21_HUSARZ_FUZZ_ITERS),1500) --corpus-out=.fuzz-corpus/bsf21/husarz --metrics-out=.fuzz-build/bsf21/husarz.json

.PHONY: test-bsf22-husarz-webfonts-host
test-bsf22-husarz-webfonts-host: $(BROTLI_HOST_OBJECTS)
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -fcoroutines -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie -ffunction-sections -fdata-sections $(HOST_INCLUDES) $(BROTLI_INCLUDES) testy/test_bsf22_husarz_webfonts.cpp bsf/webfont.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp $(BROTLI_HOST_OBJECTS) -Wl,--gc-sections -o .bsf-test/bsf22-husarz-webfonts
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/bsf22-husarz-webfonts

.PHONY: test-bsf22-variations-host
test-bsf22-variations-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) $(BSF22_SAN) $(FREETYPE_CFLAGS) testy/test_bsf22_variations.cpp bsf/bsf.cpp $(FREETYPE_LIBS) -o .bsf-test/bsf22-variations
	$(BSF22_ENV) .bsf-test/bsf22-variations

.PHONY: test-bsf22-color-host
test-bsf22-color-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) $(BSF22_SAN) $(FREETYPE_CFLAGS) testy/test_bsf22_color.cpp bsf/bsf.cpp $(FREETYPE_LIBS) -o .bsf-test/bsf22-color
	$(BSF22_ENV) .bsf-test/bsf22-color

.PHONY: test-bsf22-emoji-host
test-bsf22-emoji-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) $(BSF22_SAN) -fcheck-new $(FREETYPE_CFLAGS) testy/test_bsf22_emoji.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp $(FREETYPE_LIBS) -o .bsf-test/bsf22-emoji
	$(BSF22_ENV) .bsf-test/bsf22-emoji

# BSF 2.2 coverage-guided fuzzing: fonts (sfnt/collections/CFF/CFF2/gvar/
# colour), WOFF/WOFF2 and PNG strikes. Iterations: BSF22_FUZZ_ITERS.
.PHONY: fuzz-bsf22
fuzz-bsf22: $(BROTLI_HOST_OBJECTS)
	@mkdir -p .fuzz-build/bsf22 .fuzz-corpus/bsf22
	$(HOST_CXX) $(BSF2_FUZZ_FLAGS) -DBSF22_TARGET=1 testy/fuzz/fuzz_bsf22.cpp bsf/bsf.cpp -o .fuzz-build/bsf22/fuzz_bsf22_font
	$(HOST_CXX) $(BSF2_FUZZ_FLAGS) $(BROTLI_INCLUDES) -DBSF22_TARGET=2 testy/fuzz/fuzz_bsf22.cpp bsf/webfont.cpp bsf/bsf.cpp $(BROTLI_HOST_OBJECTS) -o .fuzz-build/bsf22/fuzz_bsf22_webfont
	$(HOST_CXX) $(BSF2_FUZZ_FLAGS) -DBSF22_TARGET=3 testy/fuzz/fuzz_bsf22.cpp bsf/bsf.cpp -o .fuzz-build/bsf22/fuzz_bsf22_png
	$(BSF2_FUZZ_ENV) .fuzz-build/bsf22/fuzz_bsf22_font --iterations=$(or $(BSF22_FUZZ_ITERS),20000) --corpus-out=.fuzz-corpus/bsf22/font --metrics-out=.fuzz-build/bsf22/font.json
	$(BSF2_FUZZ_ENV) .fuzz-build/bsf22/fuzz_bsf22_webfont --iterations=$(or $(BSF22_FUZZ_ITERS),20000) --corpus-out=.fuzz-corpus/bsf22/webfont --metrics-out=.fuzz-build/bsf22/webfont.json
	$(BSF2_FUZZ_ENV) .fuzz-build/bsf22/fuzz_bsf22_png --iterations=$(or $(BSF22_FUZZ_ITERS),50000) --corpus-out=.fuzz-corpus/bsf22/png --metrics-out=.fuzz-build/bsf22/png.json

.PHONY: bench-bsf22
BROTLI_BENCH_OBJECTS := $(patsubst bsf/vendor/brotli/%.c,.bsf-test/brotli-o2/%.o,$(BROTLI_DEC_SOURCES))
.bsf-test/brotli-o2/%.o: bsf/vendor/brotli/%.c
	@mkdir -p $(dir $@)
	$(HOST_CC) -std=c99 -O2 $(BROTLI_INCLUDES) -c $< -o $@
bench-bsf22: $(BROTLI_BENCH_OBJECTS)
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) $(BROTLI_INCLUDES) -std=c++17 -O2 testy/bench_bsf22.cpp bsf/webfont.cpp bsf/bsf.cpp $(BSF2_SOURCES) $(BROTLI_BENCH_OBJECTS) -o .bsf-test/bench-bsf22
	.bsf-test/bench-bsf22

# Kernel compressed application blobs (jadro/rdzen/blob_skompresowany.h):
# decoder vs zlib on every built application binary + corruption tests.
.PHONY: test-window-geometry-host
test-window-geometry-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_okno_geometria.cpp -o .bsf-test/oknogeo
	UBSAN_OPTIONS=halt_on_error=1 .bsf-test/oknogeo

# Tozsamosc aplikacji systemowych: SHA-256 plikow .bur zbudowanych razem z jadrem.
SKROTY_SYSTEMOWE_H := jadro/fs/skroty_systemowe.generated.h
SKROTY_SYSTEMOWE_APPS := tarcza_blob.o ustawienia_blob.o diagnostyka_blob.o test_dzwieku_blob.o aktualizacje_blob.o ekran_blob.o przegladarka_obrazow_blob.o okno_informacyjne_blob.o menedzer_zadan_blob.o
$(SKROTY_SYSTEMOWE_H): $(SKROTY_SYSTEMOWE_APPS) narzedzia/generuj_skroty_systemowe.py
	$(PYTHON) narzedzia/generuj_skroty_systemowe.py $@ \
		/programy/ustawienia.cebula/ustawienia.bur=ustawienia.bin \
		/programy/diagnostyka.cebula/diagnostyka.bur=diagnostyka.bin \
		/programy/test_dzwieku.cebula/test_dzwieku.bur=test_dzwieku.bin \
		/programy/aktualizacje.cebula/aktualizacje.bur=aktualizacje.bin \
		/programy/ekran.cebula/ekran.bur=ekran.bin \
		/programy/przegladarka-obrazow.cebula/przegladarka-obrazow.bur=przegladarka_obrazow.bin \
		/programy/okno-informacyjne.cebula/okno-informacyjne.bur=okno_informacyjne.bin \
		/programy/menedzer_zadan.cebula/menedzer_zadan.bur=menedzer_zadan.bin \
		/programy/tarcza.cebula/tarcza.bur=tarcza.bin
# Kursor zmiany rozmiaru: opcjonalne ikonki/kursor_rozciagania.png (brak pliku nie psuje budowania).
KURSOR_ROZCIAGANIA_H := jadro/gui/kursor_rozciagania.generated.h
KURSOR_ROZCIAGANIA_PNG := ikonki/kursor.png ikonki/kursor_rozciagania.png ikonki/kursorrozciagania.png
.PHONY: FORCE
FORCE:
$(KURSOR_ROZCIAGANIA_H): narzedzia/generuj_kursor_rozciagania.py FORCE
	$(PYTHON) narzedzia/generuj_kursor_rozciagania.py $@ $(KURSOR_ROZCIAGANIA_PNG)
grafika.o: $(KURSOR_ROZCIAGANIA_H) jadro/gui/kursor_rozciagania.h

loader.o: $(SKROTY_SYSTEMOWE_H) jadro/fs/tozsamosc_systemowa.h jadro/fs/tozsamosc_typy.h

.PHONY: test-system-binary-protection-host
test-system-binary-protection-host:
	@mkdir -p .installertest
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O0 -g -ffunction-sections -fdata-sections -Wl,--gc-sections -DBURSZTYN_PSF_HOST_TEST -fsanitize=address,undefined testy/test_system_binary_protection.cpp jadro/fs/storage_format.cpp jadro/fs/psf.cpp jadro/bws/pzb_domeny.cpp jadro/bws/pzb_delegacja.cpp -o .installertest/test-system-binary-protection
	ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 .installertest/test-system-binary-protection

.PHONY: test-launch-policy-host
test-launch-policy-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -Ijadro/bws testy/test_uruchamianie_polityka.cpp -o .bsf-test/launchpolicy
	UBSAN_OPTIONS=halt_on_error=1 .bsf-test/launchpolicy

.PHONY: test-kernel-blobz-host
test-kernel-blobz-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_blob_skompresowany.cpp -lz -o .bsf-test/blobz
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/blobz

# Centralny kursor zmiany rozmiaru: generator (Python) + wybor/zasob (C++, ASan/UBSan).
.PHONY: test-okna-podrzedne-host
test-okna-podrzedne-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined testy/test_okna_podrzedne_host.cpp -o .bsf-test/okna_podrzedne_host
	UBSAN_OPTIONS=halt_on_error=1 .bsf-test/okna_podrzedne_host

.PHONY: test-zakonczenie-procesu-host
test-zakonczenie-procesu-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined testy/test_zakonczenie_procesu_host.cpp -o .bsf-test/zakonczenie_procesu_host
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/zakonczenie_procesu_host

.PHONY: test-punkt-zwrotu-syscalla-host
test-punkt-zwrotu-syscalla-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined testy/test_punkt_zwrotu_syscalla_host.cpp -o .bsf-test/punkt_zwrotu_syscalla_host
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/punkt_zwrotu_syscalla_host

.PHONY: test-zakonczenie-harness-host
test-zakonczenie-harness-host:
	$(PYTHON) testy/test_zakonczenie_klasyfikacja.py

.PHONY: test-tresc-uklad-host
test-tresc-uklad-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined testy/test_tresc_uklad_host.cpp -o .bsf-test/tresc_uklad_host
	UBSAN_OPTIONS=halt_on_error=1 .bsf-test/tresc_uklad_host

.PHONY: test-vmm-synchronizacja-host
test-vmm-synchronizacja-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined testy/test_vmm_synchronizacja_host.cpp -o .bsf-test/vmm_synchronizacja_host
	UBSAN_OPTIONS=halt_on_error=1 .bsf-test/vmm_synchronizacja_host

.PHONY: test-vmm-zakres-host
test-vmm-zakres-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined testy/test_vmm_zakres_host.cpp -o .bsf-test/vmm_zakres_host
	UBSAN_OPTIONS=halt_on_error=1 .bsf-test/vmm_zakres_host

# Faza R1A: rozdzielenie PA/VA jadra - typy adresow, uklad obrazu, plan dolnych 4 GiB, kontrakt pamieci rozruchu,
# adapter MB2 i produkcyjny PMM (BURSZTYN_PMM_HOST_TEST) na symulowanej pamieci fizycznej. Opcjonalnie rzeczywiste
# MBI z GRUB 2.12/OVMF zarejestrowane w Fazie 4A-R (tylko odczyt; brak plikow = NIE URUCHOMIONO).
R1A_DIAG := .brb-build/qemu-diag
R1A_MBI_ARGS := $(foreach s,grub-q35-256 grub-pc-2g grub-pc-2g-prod grub-q35-256-tapety,$(if $(wildcard $(R1A_DIAG)/$(s)/mbi.bin),--mbi $(R1A_DIAG)/$(s)/mbi.bin:2000:NVS)) \
	$(if $(wildcard $(R1A_DIAG)/grub-q35-256-bez-s3/mbi.bin),--mbi $(R1A_DIAG)/grub-q35-256-bez-s3/mbi.bin:2000:OK) \
	$(if $(wildcard $(R1A_DIAG)/r1a-mod-bios-pc-2g-prod/mbi.bin),--mbi $(R1A_DIAG)/r1a-mod-bios-pc-2g-prod/mbi.bin:100080:OK)
.PHONY: test-r1a-pamiec-host
test-r1a-pamiec-host:
	@mkdir -p .brb-build/r1a
	g++ -std=c++17 -O1 -g -Wall -Wextra -Wpedantic -Werror -Wshadow $(HOST_INCLUDES) -DBURSZTYN_PMM_HOST_TEST \
		-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
		testy/test_r1a_pamiec_host.cpp jadro/mm/pmm.cpp -o .brb-build/r1a/test-r1a-pamiec-host
	$(PYTHON) narzedzia/skan_instrukcji_uprzywilejowanych.py .brb-build/r1a/test-r1a-pamiec-host
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .brb-build/r1a/test-r1a-pamiec-host $(R1A_MBI_ARGS)

# Faza 6-S.5a-BOOT-SAFE: kontrakt inicjalizacji pamieci (H1), granica obrazu (H2), pula PT (H3), sanityzacja
# zwalnianych ramek (H4) - naglowki produkcyjne (ASan/UBSan), GNU ld + linker.ld + bramka, niezmienniki integracji.
# Produkcyjny PMM (sekcja J) w test-r1a-pamiec-host. Bez QEMU.
.PHONY: test-6s5a-boot-safe-host
test-6s5a-boot-safe-host:
	@mkdir -p .brb-build/6s5a-boot-safe/host
	g++ $(BRB_HOST_CXXFLAGS) -I. -Ijadro/mm testy/test_6s5a_boot_safe_host.cpp -o .brb-build/6s5a-boot-safe/host/test-bs
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .brb-build/6s5a-boot-safe/host/test-bs
	$(PYTHON) -I testy/test_6s5a_boot_safe_granica.py .brb-build/6s5a-boot-safe/host/granica
	$(PYTHON) -I testy/test_6s5a_boot_safe_struktura.py

# Faza R1B: natywne wejscie 64-bit - kontrakt stanu CPU, metadane wejscia (na planie ELF BRB, plik okrojony i nie),
# tablice przejscia z W^X, analiza aliasow, przyjecie kontraktu natywnego, PMM (BURSZTYN_PMM_HOST_TEST).
R1B_JADRO ?= .brb-build/r1b/produkcyjne/system_operacyjny.bin
R1B_JADRO_OKROJONE ?= .brb-build/r1b/produkcyjne/system_operacyjny.stripped
# Faza 4C-S: polityka uprawnien stron jadra (W^X, aliasy HHDM/tozsamosci, mapowania dynamiczne) na kodzie
# produkcyjnym obraz_jadra.h + niezalezny analizator PP::analizuj. Opcjonalnie ELF jadra (4C-S: utwardzony).
R4CS_JADRO_ELF ?= .brb-build/4c-s/jadro/system_operacyjny.bin
.PHONY: test-4cs-wx-host
test-4cs-wx-host:
	@mkdir -p .brb-build/4c-s
	g++ $(BRB_HOST_CXXFLAGS) $(HOST_INCLUDES) testy/test_4cs_wx_host.cpp -o .brb-build/4c-s/test-4cs-wx-host
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .brb-build/4c-s/test-4cs-wx-host $(wildcard $(R4CS_JADRO_ELF))

# Faza 4C-S2: cykl zycia ramek kodu aplikacji (ramki_kodu.h), rozbicie 2 MiB (vmm_zakres.h), polityka 4C-S bez zmian.
.PHONY: test-4cs2-ramki-kodu-host
test-4cs2-ramki-kodu-host:
	@mkdir -p .brb-build/4c-s2
	g++ $(BRB_HOST_CXXFLAGS) $(HOST_INCLUDES) testy/test_4cs2_ramki_kodu_host.cpp -o .brb-build/4c-s2/test-4cs2-ramki-kodu-host
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .brb-build/4c-s2/test-4cs2-ramki-kodu-host
	$(PYTHON) testy/test_audyt_tablic_4cs2.py

.PHONY: test-r1b-wejscie-host
test-r1b-wejscie-host:
	@mkdir -p .brb-build/r1b
	g++ $(BRB_HOST_CXXFLAGS) $(HOST_INCLUDES) -DBURSZTYN_PMM_HOST_TEST -DBRB_TEST_HOSTA \
		testy/test_r1b_wejscie_host.cpp jadro/mm/pmm.cpp rozruch/brb/wspolne/metadane_jadra.cpp \
		$(BRB_TESTY_ELF_ZRODLA) -o .brb-build/r1b/test-r1b-wejscie-host
	$(PYTHON) narzedzia/skan_instrukcji_uprzywilejowanych.py .brb-build/r1b/test-r1b-wejscie-host
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .brb-build/r1b/test-r1b-wejscie-host \
		$(if $(wildcard $(R1B_JADRO)),$(R1B_JADRO) $(R1B_JADRO_OKROJONE) \
		$$($(NM) $(R1B_JADRO) | awk '$$3=="wejscie_jadra64"{print $$1}') \
		$$($(NM) $(R1B_JADRO) | awk '$$3=="_start"{print $$1}'))

.PHONY: test-rozszerzenie-powierzchni-host
test-rozszerzenie-powierzchni-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined testy/test_rozszerzenie_powierzchni_host.cpp -o .bsf-test/rozszerzenie_powierzchni_host
	UBSAN_OPTIONS=halt_on_error=1 .bsf-test/rozszerzenie_powierzchni_host

.PHONY: test-ikony-aplikacji
test-ikony-aplikacji:
	$(PYTHON) testy/test_ikony_aplikacji.py

.PHONY: test-resize-cursor-host
test-resize-cursor-host: $(KURSOR_ROZCIAGANIA_H)
	$(PYTHON) testy/test_kursor_rozciagania_generator.py
	mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -I. -Ijadro/gui testy/test_kursor_rozciagania_host.cpp -o .bsf-test/kursor_rozciagania_host
	UBSAN_OPTIONS=halt_on_error=1 .bsf-test/kursor_rozciagania_host

.PHONY: test-snake-host
test-snake-host:
	@mkdir -p .bursztyn-ui-test
	$(HOST_CXX) -std=c++17 -O1 -g $(HOST_INCLUDES) -ffunction-sections -fdata-sections -Wl,--gc-sections -fsanitize=address,undefined -fno-sanitize-recover=undefined testy/test_snake_host.cpp -o .bursztyn-ui-test/test-snake
	ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 .bursztyn-ui-test/test-snake

.PHONY: test-przegladarka-obrazow-host
test-przegladarka-obrazow-host:
	@mkdir -p .bursztyn-ui-test
	$(PYTHON) testy/generuj_obrazy_testowe.py .bsf-test/img-fixtures
	$(HOST_CXX) -std=c++17 -O1 -g $(HOST_INCLUDES) -Iprogramy/przegladarka-obrazow -ffunction-sections -fdata-sections -Wl,--gc-sections -fsanitize=address,undefined -fno-sanitize-recover=undefined testy/test_przegladarka_obrazow_host.cpp obrazy/dekoder_obrazu.cpp obrazy/podglad_jpeg.cpp narzedzia/tapety-btp/tapetybtp.cpp -o .bursztyn-ui-test/test-przegladarka-obrazow
	ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 .bursztyn-ui-test/test-przegladarka-obrazow .bsf-test/img-fixtures

.PHONY: test-taskbar-stacking-host
test-taskbar-stacking-host:
	@mkdir -p .bursztyn-ui-test
	$(HOST_CXX) -std=c++17 -O1 -g $(HOST_INCLUDES) -fsanitize=address,undefined -fno-sanitize-recover=undefined testy/test_taskbar_stacking_host.cpp -o .bursztyn-ui-test/test-taskbar-stacking
	ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 .bursztyn-ui-test/test-taskbar-stacking

.PHONY: test-ustawienia-aplikacji-host
test-ustawienia-aplikacji-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined testy/test_ustawienia_aplikacji_host.cpp -o .bsf-test/ustawienia-aplikacji
	ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/ustawienia-aplikacji

.PHONY: test-galeria-pak-host
test-galeria-pak-host:
	@mkdir -p .bsf-test
	$(PYTHON) -c "import sys; sys.path.insert(0,'narzedzia'); import package_galeria as g, pathlib; pathlib.Path('.bsf-test/zdjecia-test.pak').write_bytes(g.zbuduj(g.zbierz()))"
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined testy/test_galeria_pak_host.cpp -o .bsf-test/galeria-pak
	ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/galeria-pak .bsf-test/zdjecia-test.pak
	$(PYTHON) narzedzia/test_release_metadata.py

.PHONY: test-galeria-kopiowanie-host
test-galeria-kopiowanie-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined testy/test_galeria_kopiowanie_host.cpp -o .bsf-test/galeria-kopiowanie
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/galeria-kopiowanie

.PHONY: test-polityka-alokacji-host
test-polityka-alokacji-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined testy/test_polityka_alokacji_host.cpp -o .bsf-test/polityka-alokacji
	UBSAN_OPTIONS=halt_on_error=1 .bsf-test/polityka-alokacji

.PHONY: test-ochrona-sciezek-host
test-ochrona-sciezek-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined testy/test_ochrona_sciezek_host.cpp -o .bsf-test/ochrona-sciezek
	UBSAN_OPTIONS=halt_on_error=1 .bsf-test/ochrona-sciezek


pcm440_tmp.o: programy/pcm_demo/pcm_demo.cpp programy/pcm_demo/refill_policy.h jadro/bws/pcm_api.h bursztyn_ui/aplikacja.h
	$(CXX) $(RING3_FLAGS) -Os -DPCM_HZ=440 -c $< -o $@
pcm660_tmp.o: programy/pcm_demo/pcm_demo.cpp programy/pcm_demo/refill_policy.h jadro/bws/pcm_api.h bursztyn_ui/aplikacja.h
	$(CXX) $(RING3_FLAGS) -Os -DPCM_HZ=660 -c $< -o $@
pcm%_blob.o: pcm%_tmp.o bursztyn_gui.o programy/kalendarz/kalendarz_linker.ld
	$(LD) $(BUR_ORPHANS) -T $(call bur_linker,programy/kalendarz/kalendarz_linker.ld) $(RING3_LDFLAGS) $< bursztyn_gui.o -o pcm$*.elf
	$(BUR_CONVERT) pcm$*.elf pcm$*.bin
	$(PYTHON) narzedzia/kompresuj_blob.py pcm$*.bin pcm$*.bin.bz
	$(LD) -r -b binary pcm$*.bin.bz -o $@
pcm440_tmp.o pcm660_tmp.o: .bur-format-config

# Tarcza uzywa istniejacego skryptu aplikacji; bez zmian ukladu pamieci.
tarcza_tmp.o: programy/tarcza/tarcza.cpp programy/tarcza/okno.h programy/menedzer_zadan/model.h jadro/bws/tarcza.h $(wildcard bursztyn_ui/*.h)
	$(CXX) $(RING3_FLAGS) -Os -fstack-usage -c $< -o $@
tarcza_blob.o: tarcza_tmp.o bursztyn_gui.o programy/menedzer_zadan/menedzer_zadan_linker.ld
	$(LD) $(BUR_ORPHANS) -T $(call bur_linker,programy/menedzer_zadan/menedzer_zadan_linker.ld) $(RING3_LDFLAGS) tarcza_tmp.o bursztyn_gui.o -o tarcza.elf
	$(BUR_CONVERT) tarcza.elf tarcza.bin
	$(PYTHON) narzedzia/kompresuj_blob.py tarcza.bin tarcza.bin.bz
	$(LD) -r -b binary tarcza.bin.bz -o $@
ikona_app_tarcza_blob.o: ikonki/app_tarcza.png
	$(LD) -r -b binary $< -o $@
.PHONY: test-tarcza-host
test-tarcza-host:
	@mkdir -p .tarcza-test
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -Ijadro/bws -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_tarcza_host.cpp -o .tarcza-test/host
	ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 .tarcza-test/host
.PHONY: test-tarcza-ui-host
test-tarcza-ui-host:
	@mkdir -p .tarcza-test
	$(HOST_CXX) $(HOST_INCLUDES) -Ibursztyn_ui -std=c++17 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_tarcza_ui_host.cpp -o .tarcza-test/ui
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .tarcza-test/ui

# Dane polityki PZB, bez modyfikacji deskryptora i mechanizmow pamieci.
pzb_domeny.o: jadro/bws/pzb_domeny.cpp jadro/bws/pzb_domeny.h
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
.PHONY: test-pzb-domeny-host
test-pzb-domeny-host:
	@mkdir -p .tarcza-test/etap2
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -Ijadro/bws -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_pzb_domeny_host.cpp -o .tarcza-test/etap2/domeny-host
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .tarcza-test/etap2/domeny-host
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_pzb_domeny_runtime.cpp jadro/bws/pzb_domeny.cpp -o .tarcza-test/etap2/domeny-runtime
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .tarcza-test/etap2/domeny-runtime
.PHONY: test-pzb-socket-host
test-pzb-socket-host:
	@mkdir -p .tarcza-test/etap2
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -ffunction-sections -fdata-sections -Wl,--gc-sections -fsanitize=address,undefined testy/test_pzb_socket_host.cpp jadro/bws/pzb_domeny.cpp jadro/bws/pzb_delegacja.cpp -o .tarcza-test/etap2/socket-host
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .tarcza-test/etap2/socket-host
.PHONY: test-pzb-fs-host
test-pzb-fs-host:
	@mkdir -p .tarcza-test/etap2
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O0 -g -ffunction-sections -fdata-sections -Wl,--gc-sections -DBURSZTYN_PSF_HOST_TEST -fsanitize=address,undefined testy/test_pzb_fs_host.cpp jadro/fs/storage_format.cpp jadro/fs/psf.cpp jadro/bws/pzb_domeny.cpp jadro/bws/pzb_delegacja.cpp -o .tarcza-test/etap2/fs-host
	ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 .tarcza-test/etap2/fs-host

# Wszystkie obiekty docelowe (jadro + Ring 3 + mbedTLS + Brotli) zaleza od
# zweryfikowanego znacznika kompilatora ($(TOOLCHAIN_CONFIG)), dzieki czemu
# zmiana kompilatora albo wykrycie obiektow z innej wersji GCC wymusza przebudowe.
TOOLCHAIN_TRACKED_OBJS := \
	$(filter-out %_blob.o %blob.o,$(OBJS)) \
	$(BSF2_OBJECTS) \
	$(HUSARZ_WORKER_FONT_OBJECTS) \
	aktualizacje_tmp.o bsf_bitmap.o bsf_core.o bsf_runtime.o bsf_runtime_ltr.o bsf_terminal.o \
	btp_ring3.o bursztyn_gui_base.o bursztyn_gui_base_ltr.o bursztyn_gui_minimal_base.o \
	demo_ui_tmp.o diagnostyka_tmp.o ekran_format_ring3.o ekran_tmp.o eksplorator_tmp.o \
	fpu_probe_tmp.o grajek_mp3_tmp.o grajek_tmp.o husarz_worker_tmp.o \
	ikona_png_ring3.o image_png_ring3.o image_ring3.o instalator_tmp.o \
	kalendarz_tmp.o kalkulator_tmp.o kontrolki2_tmp.o kontrolki3tmp.o kontrolki4tmp.o \
	menedzer_okien_tmp.o menedzer_zadan_tmp.o notatnik_tmp.o okno_informacyjne_tmp.o \
	pcm440_tmp.o pcm660_tmp.o podglad_jpeg_ring3.o przegladarka_obrazow_tmp.o przegladarka_tmp.o \
	repro_tmp.o ring3_ssp.o shell_tmp.o snake_tmp.o tapety_tmp.o tarcza_tmp.o \
	test_dzwieku_tmp.o test_tmp.o ustawienia_tmp.o webfont_ring3.o
$(TOOLCHAIN_TRACKED_OBJS): $(TOOLCHAIN_CONFIG)

.PHONY: test-pzb-operator-host
test-pzb-operator-host:
	@mkdir -p .tarcza-test/etap3
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -Ijadro/bws -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_pzb_operator_host.cpp -o .tarcza-test/etap3/operator-host
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .tarcza-test/etap3/operator-host

.PHONY: test-pzb-zarzadzanie-host
test-pzb-zarzadzanie-host:
	@mkdir -p .tarcza-test/etap3
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -ffunction-sections -fdata-sections -Wl,--gc-sections -fsanitize=address,undefined testy/test_pzb_zarzadzanie_host.cpp jadro/bws/pzb_domeny.cpp jadro/bws/pzb_delegacja.cpp -o .tarcza-test/etap3/zarzadzanie-host
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .tarcza-test/etap3/zarzadzanie-host

.PHONY: test-tarcza-zarzadzanie-ui-host
test-tarcza-zarzadzanie-ui-host:
	@mkdir -p .tarcza-test/etap3
	$(HOST_CXX) $(HOST_INCLUDES) -Ibursztyn_ui -std=c++17 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_tarcza_zarzadzanie_ui.cpp -o .tarcza-test/etap3/zarzadzanie-ui
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .tarcza-test/etap3/zarzadzanie-ui

# Konteksty zlecen PZB, bez zmiany ABI procesu ani profili ISO.
pzb_delegacja.o: jadro/bws/pzb_delegacja.cpp jadro/bws/pzb_delegacja.h
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@

.PHONY: test-pzb-delegacja-host
test-pzb-delegacja-host:
	@mkdir -p .tarcza-test/etap3
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -Ijadro/bws -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_pzb_delegacja_host.cpp -o .tarcza-test/etap3/delegacja-host
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .tarcza-test/etap3/delegacja-host

.PHONY: test-tarcza-dziennik-v2-host
test-tarcza-dziennik-v2-host:
	@mkdir -p .tarcza-test/etap4
	$(HOST_CXX) -std=c++17 -O1 -g -Wall -Wextra -Ijadro/bws -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_tarcza_dziennik_v2.cpp -o .tarcza-test/etap4/dziennik-v2
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .tarcza-test/etap4/dziennik-v2

.PHONY: bench-tarcza-etap4-host
bench-tarcza-etap4-host:
	@mkdir -p .tarcza-test/etap4
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O2 -g -ffunction-sections -fdata-sections -Wl,--gc-sections testy/bench_tarcza_etap4.cpp jadro/bws/pzb_domeny.cpp jadro/bws/pzb_delegacja.cpp -o .tarcza-test/etap4/benchmark
	.tarcza-test/etap4/benchmark > .tarcza-test/etap4/benchmark-host.json

# Etap 5A: wspolna inspekcja obrazu, bez magazynu i mutacji polityk.
.PHONY: test-tozsamosc-obrazu-host
test-tozsamosc-obrazu-host:
	@mkdir -p .tarcza-test/etap5a
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O1 -g -ffunction-sections -fdata-sections -Wl,--gc-sections -fsanitize=address,undefined -fno-omit-frame-pointer testy/test_tozsamosc_inspekcja.cpp -o .tarcza-test/etap5a/inspekcja
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .tarcza-test/etap5a/inspekcja

.PHONY: bench-tozsamosc-host
bench-tozsamosc-host:
	@mkdir -p .tarcza-test/etap5a
	@printf '#define MBEDTLS_SHA256_C\n' > .tarcza-test/etap5a/sha-config.h
	$(HOST_CC) -std=c99 -O2 -g -fstack-usage -ffunction-sections -fdata-sections -Ibiblioteki/mbedtls/include -I.tarcza-test/etap5a -DMBEDTLS_CONFIG_FILE='"sha-config.h"' -c biblioteki/mbedtls/library/sha256.c -o .tarcza-test/etap5a/sha.o
	$(HOST_CC) -std=c99 -O2 -g -ffunction-sections -fdata-sections -Ibiblioteki/mbedtls/include -I.tarcza-test/etap5a -DMBEDTLS_CONFIG_FILE='"sha-config.h"' -c biblioteki/mbedtls/library/platform_util.c -o .tarcza-test/etap5a/platform.o
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O2 -g -ffunction-sections -fdata-sections -Ibiblioteki/mbedtls/include -I.tarcza-test/etap5a -DMBEDTLS_CONFIG_FILE='"sha-config.h"' testy/bench_tozsamosc_sha.cpp jadro/fs/podpis_paczki.cpp .tarcza-test/etap5a/sha.o .tarcza-test/etap5a/platform.o -Wl,--gc-sections -o .tarcza-test/etap5a/sha-bench
	.tarcza-test/etap5a/sha-bench tarcza.bin przegladarka.bin husarz_worker.bin > .tarcza-test/etap5a/hash-host.json
	$(HOST_CXX) $(HOST_INCLUDES) -std=c++17 -O2 -g -ffunction-sections -fdata-sections -DBURSZTYN_BENCH_TOZSAMOSC testy/test_tozsamosc_inspekcja.cpp -Wl,--gc-sections -o .tarcza-test/etap5a/inspection-bench
	.tarcza-test/etap5a/inspection-bench > .tarcza-test/etap5a/inspection-host.json

# Etap 5A-S: lokalne granice wlasnosci scratch, bez zmian globalnego audytu.
.PHONY: test-stos-wlasnosc-host
test-stos-wlasnosc-host:
	@mkdir -p .tarcza-test/etap5a-s
	$(HOST_CXX) $(HOST_INCLUDES) $(BSF22_SAN) -ffunction-sections -fdata-sections testy/test_stos_virtio_gpt.cpp -Wl,--gc-sections -o .tarcza-test/etap5a-s/virtio-gpt
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .tarcza-test/etap5a-s/virtio-gpt
	$(HOST_CXX) $(HOST_INCLUDES) $(BSF22_SAN) -DBURSZTYN_BSF_STACK_TEST -fcheck-new $(FREETYPE_CFLAGS) testy/test_bsf22_font_catalog.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp bsf/terminal.cpp $(FREETYPE_LIBS) -Wl,--wrap=_Znam,--wrap=_ZdaPv -o .tarcza-test/etap5a-s/bsf-workspace
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .tarcza-test/etap5a-s/bsf-workspace

.PHONY: test-stos-shell-host
test-stos-shell-host:
	@mkdir -p .tarcza-test/etap5a-s
	$(HOST_CXX) $(HOST_INCLUDES) $(BSF22_SAN) -DBURSZTYN_SHELL_STACK_TEST -fcheck-new -ffunction-sections -fdata-sections testy/test_shell_terminal.cpp bsf/bsf.cpp bsf/terminal.cpp -Wl,--gc-sections,--wrap=_Znam -o .tarcza-test/etap5a-s/shell
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .tarcza-test/etap5a-s/shell

# Etap 5B.2/5B.3: kontrakt tozsamosci produktu, loader, sidecar i BWS 117 v2.
tozsamosc_produktu.o: jadro/fs/tozsamosc_produktu.cpp jadro/fs/tozsamosc_produktu.h jadro/fs/krypto_weryfikacja.h jadro/aktualizacja/aktualizacja_klucz.h
	$(CXX) $(KERNEL_CXXFLAGS) -c $< -o $@
loader.o: jadro/fs/tozsamosc_loader.h jadro/fs/tozsamosc_zaufanie.h jadro/fs/tozsamosc_runtime.h jadro/fs/tozsamosc_obrazu.h jadro/fs/tozsamosc_produktu.h
syscalls.o bws_nowoczesne.o: jadro/fs/tozsamosc_runtime.h jadro/fs/tozsamosc_obrazu.h
podpis_paczki.o aktualizacja.o: jadro/fs/krypto_weryfikacja.h
.PHONY: test-tozsamosc-produktu-host test-ota-s1-host test-tozsamosc-5b3-host
test-tozsamosc-produktu-host:
	$(PYTHON) testy/test_tozsamosc_produktu.py
test-ota-s1-host:
	$(PYTHON) testy/test_ota_s1_mutacje.py --host-only
test-tozsamosc-5b3-host:
	$(PYTHON) testy/test_tozsamosc_5b3.py
testerzy_blob.o: dane/testerzy/testerzy.txt
	$(LD) -r -b binary $< -o $@

programisci_blob.o: dane/programisci/programisci.txt
	$(LD) -r -b binary $< -o $@

.PHONY: test-developers-data-host
test-developers-data-host:
	@mkdir -p .bsf-test
	g++-13 -std=c++17 -I. -O1 -g -fsanitize=address,undefined -fno-pie -no-pie -ffunction-sections -fdata-sections testy/test_developers_data.cpp bsf/bsf.cpp -Wl,--gc-sections -o .bsf-test/developers-data
	.bsf-test/developers-data

.PHONY: test-settings-stage2-host
test-settings-stage2-host:
	@mkdir -p .bsf-test
	g++-13 $(HOST_INCLUDES) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-pie -no-pie -ffunction-sections -fdata-sections testy/test_settings_stage2.cpp -Wl,--gc-sections -o .bsf-test/settings-stage2
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/settings-stage2

# Cykl zycia okna Ustawien (_start): okno na stercie, odmowa alokacji, zniszczenie z otwartym dialogiem.
.PHONY: test-ustawienia-start-host
test-ustawienia-start-host:
	@mkdir -p .bsf-test
	$(HOST_CXX) $(HOST_INCLUDES) -Iprogramy/ustawienia -std=c++17 -fcoroutines -fcheck-new -fno-access-control -O0 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie -ffunction-sections -fdata-sections testy/test_ustawienia_start.cpp bursztyn_ui/ikona_png.cpp obrazy/dekoder_obrazu.cpp narzedzia/tapety-btp/tapetybtp.cpp bsf/bsf.cpp bsf/runtime.cpp $(BSF2_SOURCES) bsf/bitmap.cpp -Wl,--gc-sections -o .bsf-test/ustawienia-start
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/ustawienia-start

.PHONY: test-settings-stage2b-host
test-settings-stage2b-host:
	@mkdir -p .bsf-test
	g++-13 $(HOST_INCLUDES) -std=c++17 -O1 -g -fsanitize=address,undefined -fno-pie -no-pie testy/test_settings_stage2b_core.cpp -o .bsf-test/settings-stage2b-core
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 .bsf-test/settings-stage2b-core

.bsf-test/settings-stage2-layout.json: narzedzia/ustawienia_stage2_layout.cpp $(wildcard programy/ustawienia/*.h) $(wildcard bursztyn_ui/*.h)
	@mkdir -p .bsf-test
	g++-13 $(HOST_INCLUDES) -std=c++17 -fcoroutines -O0 -ffunction-sections -fdata-sections $< -Wl,--gc-sections -o .bsf-test/settings-stage2-layout
	.bsf-test/settings-stage2-layout > $@

# ============================================================================
# BRB - Bursztynowy Program Rozruchowy (Faza 2, WYLACZNIE rozwojowo)
# ============================================================================
# Odizolowane od produkcji: zaden istniejacy cel (all, kernel, iso, instalator) nie zalezy od celow BRB,
# a cele BRB nie zaleza od jadra ani ISO. Wyniki trafiaja wylacznie do .brb-build/.
#   make brb-uefi          -> .brb-build/uefi/brb-x64.efi (PE32+, IMAGE_SUBSYSTEM_EFI_APPLICATION)
#   make test-brb-host     -> testy hosta (ASan/UBSan) + walidator PE (T-PE) + mutacje obrazu
#   make brb-uefi-wolumin  -> .brb-build/wolumin-testowy/EFI/BOOT/BOOTX64.EFI (katalog testowy BRB)
# Metoda budowy (docs/brb/architektura-uefi.md, sekcja 12): GCC (obiekty ELF64, SysV + ms_abi na granicy
# firmware) -> GNU ld -m i386pep z wlasnym skryptem. BEZ --gc-sections i BEZ konwersji objcopy ELF->COFF
# (oba warianty daja bledne obrazy - opis w dokumentacji).
BRB_BUILD      := .brb-build
BRB_UEFI_DIR   := $(BRB_BUILD)/uefi
BRB_UEFI_OBJ   := $(BRB_UEFI_DIR)/obj
BRB_HOST_DIR   := $(BRB_BUILD)/host
BRB_WOLUMIN    := $(BRB_BUILD)/wolumin-testowy
BRB_EFI        := $(BRB_UEFI_DIR)/brb-x64.efi
BRB_EFI_DEBUG  := $(BRB_UEFI_DIR)/brb-x64.debug.efi
BRB_OBJDUMP    := $(CROSS)objdump
BRB_LDS        := rozruch/brb/uefi/brb_uefi.ld
# Faza 4B: normalizacja mapy, MBI (format zgodny z MB2), GOP, ACPI, moduly, kontrakt natywny, finalizacja mapy.
BRB_ZRODLA_4B  := rozruch/brb/uefi/faza_4b.cpp rozruch/brb/wspolne/mapa_normalizowana.cpp \
                  rozruch/brb/wspolne/informacje_mb2.cpp rozruch/brb/wspolne/weryfikacja_informacji.cpp \
                  rozruch/brb/wspolne/acpi_rsdp.cpp rozruch/brb/wspolne/grafika_tryb.cpp \
                  rozruch/brb/wspolne/moduly_rozruchu.cpp rozruch/brb/wspolne/kontrakt_natywny.cpp \
                  rozruch/brb/wspolne/finalizacja_mapy.cpp rozruch/brb/wspolne/wyjscie_uslug.cpp \
                  rozruch/brb/wspolne/srodowisko_przejscia.cpp rozruch/brb/wspolne/konfiguracja.cpp \
                  rozruch/brb/wspolne/iso9660.cpp rozruch/brb/uefi/blok_iso.cpp
# Faza R2: metadane natywnego wejscia, elastyczne umieszczenie, rejestr zasobow, weryfikacja tablic przejscia.
BRB_ZRODLA_R2  := rozruch/brb/uefi/ladowanie_natywne.cpp rozruch/brb/wspolne/metadane_jadra.cpp \
                  rozruch/brb/wspolne/umiejscowienie.cpp rozruch/brb/wspolne/rejestr_zasobow.cpp \
                  rozruch/brb/wspolne/weryfikacja_tablic.cpp $(BRB_ZRODLA_4B)
# Menu rozruchu: wspolny stan i klawiatura, widok tekstowy i graficzny.
BRB_ZRODLA_MENU := rozruch/brb/uefi/menu_rozruchu.cpp rozruch/brb/uefi/ekran_graficzny.cpp rozruch/brb/wspolne/plotno.cpp
# System zainstalowany (wpis rodzaj = zainstalowany): identyfikacja dysku, stan rozruchu, SHA-256 jadra.
BRB_ZRODLA_ZAINST := rozruch/brb/uefi/cel_zainstalowany.cpp rozruch/brb/wspolne/zainstalowany.cpp \
                  rozruch/brb/wspolne/sha256.cpp
# Faza 4C: blok przejscia (asembler: lgdt/ltr/lidt/CR3, procedury wyjatkow z in/out) - TYLKO obraz UEFI.
BRB_ZRODLA     := rozruch/brb/uefi/efi_main.cpp rozruch/brb/uefi/przejscie_4c.cpp \
                  rozruch/brb/uefi/program.cpp $(BRB_ZRODLA_MENU) rozruch/brb/uefi/plik_jadra.cpp \
                  rozruch/brb/uefi/mapa_uefi.cpp rozruch/brb/uefi/ladowanie_jadra.cpp \
                  rozruch/brb/wspolne/pamiec_podstawowa.cpp rozruch/brb/wspolne/utf8.cpp \
                  rozruch/brb/wspolne/log_szeregowy.cpp rozruch/brb/wspolne/elf64.cpp \
                  rozruch/brb/wspolne/mapa_pamieci.cpp rozruch/brb/wspolne/ladowanie.cpp \
                  $(BRB_ZRODLA_ZAINST) $(BRB_ZRODLA_R2)
BRB_ZRODLA_HOSTA := rozruch/brb/uefi/program.cpp $(BRB_ZRODLA_MENU) rozruch/brb/uefi/plik_jadra.cpp rozruch/brb/uefi/mapa_uefi.cpp \
                  rozruch/brb/uefi/ladowanie_jadra.cpp rozruch/brb/wspolne/utf8.cpp \
                  rozruch/brb/wspolne/log_szeregowy.cpp rozruch/brb/wspolne/pamiec_podstawowa.cpp \
                  rozruch/brb/wspolne/elf64.cpp rozruch/brb/wspolne/mapa_pamieci.cpp rozruch/brb/wspolne/ladowanie.cpp \
                  $(BRB_ZRODLA_ZAINST) $(BRB_ZRODLA_R2)
BRB_NAGLOWKI   := $(wildcard rozruch/brb/uefi/*.h rozruch/brb/wspolne/*.h) jadro/aktualizacja/aktualizacja_rozruch.h
BRB_OBIEKTY    := $(patsubst rozruch/brb/%.cpp,$(BRB_UEFI_OBJ)/%.o,$(BRB_ZRODLA))
BRB_GCC_INC    := $(shell $(CC) -print-file-name=include)
BRB_OBRAZ_BAZA := 0x10000000

# -nostdinc + tylko katalog naglowkow GCC: zadnych naglowkow glibc. -fpie: adresowanie wzgledem RIP
# (bez relokacji 32-bitowych). -mgeneral-regs-only: brak SSE/x87, wiec XMM6-15 (nieulotne w ms_abi)
# nigdy nie sa modyfikowane przez kod BRB. -fno-gnu-unique: ld przy wyjsciu PE nie rozwiazuje odwolan do symboli
# STB_GNU_UNIQUE (zmienne inline z naglowkow) w drugim i kolejnych obiektach; pilnuje tego sprawdz_obiekty_brb.py.
BRB_CXXFLAGS := -std=c++17 -O2 -g0 -nostdinc -isystem $(BRB_GCC_INC) \
	-ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -fno-strict-aliasing \
	-fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-use-cxa-atexit \
	-fno-asynchronous-unwind-tables -fno-unwind-tables -fno-ident -fno-gnu-unique \
	-fno-stack-protector -fno-stack-clash-protection -fcf-protection=none \
	-mno-red-zone -mgeneral-regs-only -mcmodel=small -fpie \
	-Wall -Wextra -Wpedantic -Werror -Wvla -Wshadow

BRB_LDFLAGS := -m i386pep --oformat pei-x86-64 -T $(BRB_LDS) -nostdlib \
	--subsystem 10 -e efi_main --image-base $(BRB_OBRAZ_BAZA) \
	--file-alignment 0x200 --section-alignment 0x1000 \
	--dynamicbase --nxcompat --enable-reloc-section --no-insert-timestamp

BRB_HOST_CXXFLAGS := -std=c++17 -O1 -g -Wall -Wextra -Wpedantic -Werror -Wshadow \
	-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer

# Faza 3: kopia jadra produkcyjnego do testow (T-ELF-PROD, wolumin OVMF). Zrodlo podaje sie jawnie, np.
#   make brb-jadro-testowe BRB_JADRO_ZRODLO=.release-private/<sha256>/kernel.elf
# Kopia jest okrajana tak samo jak w narzedzia/package_release_kernel.py (objcopy --strip-all) i trafia
# wylacznie do .brb-build/jadro/ - zrodlo nie jest modyfikowane.
BRB_JADRO_ZRODLO ?= system_operacyjny.bin
BRB_JADRO        ?= $(BRB_BUILD)/jadro/system_operacyjny.bin
BRB_FUZZ_ITERACJE ?= 200000
BRB_TESTY_ELF_ZRODLA := rozruch/brb/wspolne/elf64.cpp rozruch/brb/wspolne/pamiec_podstawowa.cpp
BRB_TESTY_LAD_ZRODLA := $(BRB_TESTY_ELF_ZRODLA) rozruch/brb/wspolne/mapa_pamieci.cpp rozruch/brb/wspolne/ladowanie.cpp

# Faza 4A: wariant TESTOWY (osobny katalog, osobny plik) z prawowitym zajeciem strony z zakresu jadra przed
# ladowaniem - sprawdza wykrycie konfliktu, wycofanie i nienaruszenie cudzej strony. Nie jest brb-x64.efi.
BRB_KONFLIKT_STRONA ?= 0x200000
BRB_KONFLIKT_DIR    := $(BRB_BUILD)/uefi-konflikt
BRB_KONFLIKT_EFI    := $(BRB_KONFLIKT_DIR)/brb-x64-test-konflikt.efi
BRB_KONFLIKT_OBIEKTY := $(patsubst rozruch/brb/%.cpp,$(BRB_KONFLIKT_DIR)/obj/%.o,$(BRB_ZRODLA) rozruch/brb/uefi/test_konflikt.cpp)

.PHONY: brb-uefi test-brb-host brb-uefi-wolumin brb-jadro-testowe test-brb-jadro brb-uefi-test-konflikt

$(BRB_UEFI_OBJ)/%.o: rozruch/brb/%.cpp $(BRB_NAGLOWKI) Makefile
	@mkdir -p $(dir $@)
	$(CXX) $(BRB_CXXFLAGS) -c $< -o $@

$(BRB_EFI): $(BRB_OBIEKTY) $(BRB_LDS) narzedzia/brb/sprawdz_obiekty_brb.py Makefile
	$(PYTHON) narzedzia/brb/sprawdz_obiekty_brb.py --readelf $(READELF) --objdump $(BRB_OBJDUMP) \
		--wynik $(BRB_UEFI_DIR)/relokacje_elf.txt $(BRB_OBIEKTY)
	$(LD) $(BRB_LDFLAGS) -o $(BRB_EFI_DEBUG) $(BRB_OBIEKTY)
	$(LD) $(BRB_LDFLAGS) --strip-all -o $@ $(BRB_OBIEKTY)
	@$(NM) $(BRB_EFI_DEBUG) | awk '$$3 == "efi_main" { print $$1 }' > $(BRB_UEFI_DIR)/efi_main.va
	@test -s $(BRB_UEFI_DIR)/efi_main.va || { echo "[BRB] BLAD: brak symbolu efi_main"; exit 1; }
	$(BRB_OBJDUMP) -h -p $@ > $(BRB_UEFI_DIR)/brb-x64.objdump.txt
	@echo "[BRB] Zbudowano $@ ($$(stat -c %s $@) B); naglowki: $(BRB_UEFI_DIR)/brb-x64.objdump.txt"

brb-uefi: $(BRB_EFI)

$(BRB_KONFLIKT_DIR)/obj/%.o: rozruch/brb/%.cpp $(BRB_NAGLOWKI) Makefile
	@mkdir -p $(dir $@)
	$(CXX) $(BRB_CXXFLAGS) -DBRB_DIAG_STARY_4A -DBRB_TEST_KONFLIKT_STRONA=$(BRB_KONFLIKT_STRONA)ull -c $< -o $@

$(BRB_KONFLIKT_EFI): $(BRB_KONFLIKT_OBIEKTY) $(BRB_LDS) Makefile
	$(LD) $(BRB_LDFLAGS) --strip-all -o $@ $(BRB_KONFLIKT_OBIEKTY)
	@echo "[BRB] Wariant testowy konfliktu (strona $(BRB_KONFLIKT_STRONA)): $@"

brb-uefi-test-konflikt: $(BRB_KONFLIKT_EFI)

# Faza 5: eksperymentalne ISO UEFI z oryginalnym BRB (BEZ GRUB w lancuchu rozruchu). Odizolowane: zaden cel
# produkcyjny nie zalezy od iso-brb, a iso-brb nie dotyka $(ISO) ani obrazow produkcyjnych. Wynik wylacznie w
# .brb-build/5/. Jadro: zaakceptowane jadro 4C-S2 (stripped, SHA-256 75668e08...). Opis: docs/brb/faza-5-eksperymentalne-iso.md
#   make iso-brb                 -> .brb-build/5/BursztynOS-BRB-eksperymentalny.iso (+ walidacja niezalezna)
#   make test-brb-konfiguracja   -> testy hosta parsera BRB.CFG (ASan/UBSan) + plik z generatora
BRB5_DIR    := $(BRB_BUILD)/5
BRB5_ISO    := $(BRB5_DIR)/BursztynOS-BRB-eksperymentalny.iso
BRB5_CFG    := $(BRB5_DIR)/BRB.CFG
BRB5_JADRO  ?= $(BRB_BUILD)/4c-s2/jadro-v1/system_operacyjny.stripped
BRB5_EPOKA  ?= $(shell git log -1 --format=%ct 2>/dev/null || echo 0)
BRB5_WIDEO  ?= $(BURSZTYN_VIDEO_MODE)
BRB5_ODSW   ?= $(BURSZTYN_REFRESH_HZ)

.PHONY: iso-brb test-brb-konfiguracja

BRB_KONF_ZRODLA := rozruch/brb/wspolne/konfiguracja.cpp rozruch/brb/wspolne/zainstalowany.cpp rozruch/brb/wspolne/iso9660.cpp \
		rozruch/brb/wspolne/moduly_rozruchu.cpp rozruch/brb/wspolne/pamiec_podstawowa.cpp
$(BRB_HOST_DIR)/test-brb-konfiguracja: testy/test_brb_konfiguracja.cpp $(BRB_KONF_ZRODLA) $(BRB_NAGLOWKI) Makefile
	@mkdir -p $(dir $@)
	g++ $(BRB_HOST_CXXFLAGS) -DBRB_TEST_HOSTA -I. testy/test_brb_konfiguracja.cpp $(BRB_KONF_ZRODLA) -o $@

$(BRB5_CFG): narzedzia/brb/generuj_brb_cfg.py Makefile
	@mkdir -p $(dir $@)
	$(PYTHON) narzedzia/brb/generuj_brb_cfg.py --wyjscie $@ --wideo $(BRB5_WIDEO) --odswiezanie $(BRB5_ODSW) \
		--modul '\boot\tapety.pak:tapety.pak:wymagany'

test-brb-konfiguracja: $(BRB_HOST_DIR)/test-brb-konfiguracja $(BRB5_CFG)
	BRB_FUZZ_CFG=$(BRB_FUZZ_CFG) ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 $(BRB_HOST_DIR)/test-brb-konfiguracja $(BRB5_CFG)

# Menu rozruchu na modelu konsoli tekstowej (rozmiary, klawiatura, awarie konsoli). Opis: docs/brb/brb-boot-menu-ui.md
#   make test-brb-menu [BRB_MENU_CFG=plik BRB.CFG w pelnym formacie]
BRB_MENU_CFG ?= $(wildcard $(BRB_BUILD)/6/BRB.CFG)
BRB_MENU_ZRODLA := $(BRB_ZRODLA_MENU) rozruch/brb/wspolne/utf8.cpp rozruch/brb/wspolne/grafika_tryb.cpp \
		rozruch/brb/uefi/mapa_uefi.cpp rozruch/brb/wspolne/mapa_pamieci.cpp \
		rozruch/brb/wspolne/log_szeregowy.cpp $(BRB_KONF_ZRODLA)
$(BRB_HOST_DIR)/test-brb-menu: testy/test_brb_menu.cpp $(BRB_MENU_ZRODLA) $(BRB_NAGLOWKI) Makefile
	@mkdir -p $(dir $@)
	g++ $(BRB_HOST_CXXFLAGS) -DBRB_TEST_HOSTA -I. testy/test_brb_menu.cpp $(BRB_MENU_ZRODLA) -o $@
.PHONY: test-brb-menu
test-brb-menu: $(BRB_HOST_DIR)/test-brb-menu
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 $(BRB_HOST_DIR)/test-brb-menu $(BRB_MENU_CFG)

# Menu graficzne: rysowanie, walidacja bufora ramki, powrot do tekstu. Opis: docs/brb/brb-uefi-graphical-menu.md
$(BRB_HOST_DIR)/test-brb-grafika: testy/test_brb_grafika.cpp testy/brb_obraz_efi.h $(BRB_MENU_ZRODLA) $(BRB_NAGLOWKI) Makefile
	@mkdir -p $(dir $@)
	g++ $(BRB_HOST_CXXFLAGS) -DBRB_TEST_HOSTA -I. testy/test_brb_grafika.cpp $(BRB_MENU_ZRODLA) -o $@
.PHONY: test-brb-grafika brb-zasoby-grafiki
test-brb-grafika: $(BRB_HOST_DIR)/test-brb-grafika $(BRB_HOST_DIR)/generuj-zasoby-grafiki
	$(BRB_HOST_DIR)/generuj-zasoby-grafiki $(BRB_CZCIONKI) $(BRB_HOST_DIR)/zasoby_grafiki_dane.h >/dev/null
	cmp $(BRB_HOST_DIR)/zasoby_grafiki_dane.h rozruch/brb/wspolne/zasoby_grafiki_dane.h
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 $(BRB_HOST_DIR)/test-brb-grafika

# Ten sam test na produkcyjnym obrazie EFI: jego wlasny kod rysuje na modelu firmware, a klatki musza byc takie same.
# Wykrywa bledy laczenia i flag kompilacji, ktorych nie widac w testach zrodel.
.PHONY: test-brb-grafika-efi
test-brb-grafika-efi: $(BRB_HOST_DIR)/test-brb-grafika $(BRB_EFI)
	$(NM) -C $(BRB_EFI_DEBUG) > $(BRB_HOST_DIR)/brb-x64.symbole.txt
	$(BRB_HOST_DIR)/test-brb-grafika --efi $(BRB_EFI) $(BRB_HOST_DIR)/brb-x64.symbole.txt

# Logo i glify menu graficznego: naglowek wersjonowany, odtwarzany tylko tym celem (zgodnosc sprawdza test-brb-grafika).
BRB_CZCIONKI := czcionki/otf/NotoSans-Regular.otf czcionki/otf/NotoSans-Bold.otf czcionki/ttf/DejaVuSans.ttf
$(BRB_HOST_DIR)/generuj-zasoby-grafiki: narzedzia/brb/generuj_zasoby_grafiki.cpp jadro/gui/logo_maska_dane.h \
		bsf/vendor/stb_truetype.h Makefile
	@mkdir -p $(dir $@)
	$(HOST_CXX) -std=c++17 -O2 -I. -Wno-unused-function $< -o $@
brb-zasoby-grafiki: $(BRB_HOST_DIR)/generuj-zasoby-grafiki
	$< $(BRB_CZCIONKI) rozruch/brb/wspolne/zasoby_grafiki_dane.h

iso-brb: $(BRB_EFI) $(TAPETY_PAK) $(BRB5_CFG) test-brb-konfiguracja
	@test -f $(BRB5_JADRO) || { echo "[ISO-BRB] BLAD: brak jadra $(BRB5_JADRO)"; exit 1; }
	$(PYTHON) narzedzia/brb/zbuduj_iso_brb.py --brb $(BRB_EFI) --jadro $(BRB5_JADRO) --tapety $(TAPETY_PAK) \
		--cfg $(BRB5_CFG) --katalog $(BRB5_DIR) --iso $(BRB5_ISO) --epoka $(BRB5_EPOKA)
	$(PYTHON) narzedzia/brb/waliduj_iso_brb.py $(BRB5_ISO) --raport $(BRB5_DIR)/walidacja-iso.json \
		--oczekiwany '/EFI/BOOT/BOOTX64.EFI=$(BRB_EFI)' --oczekiwany '/EFI/BURSZTYN/BRB.CFG=$(BRB5_CFG)' \
		--oczekiwany '/boot/system_operacyjny.bin=$(BRB5_JADRO)' --oczekiwany '/boot/tapety.pak=$(TAPETY_PAK)'
	$(PYTHON) testy/test_waliduj_iso_brb.py $(BRB5_ISO) $(BRB_EFI) $(BRB5_CFG) $(BRB5_JADRO) $(TAPETY_PAK)
	@echo "[ISO-BRB] Gotowe: $(BRB5_ISO) (BursztynOS.iso nie jest modyfikowany)"

# Faza 6: pelne srodowisko Live z BRB - maly efi.img (BRB + BRB.CFG), jadro i WSZYSTKIE moduly Live w ISO 9660 czytane
# przez czytnik BRB z urzadzenia nadrzednego. Opis: docs/brb/faza-6-pelne-srodowisko-live.md. Wynik wylacznie w .brb-build/6/.
#   make iso-brb6           -> .brb-build/6/BursztynOS-BRB-eksperymentalny.iso (+ walidacja niezalezna Fazy 6)
#   make test-brb-iso9660   -> T-ISO: fikstury xorriso + mutacje + fuzzing (BRB_FUZZ_ISO wykonan, ziarno BRB_FUZZ_ZIARNO)
BRB6_DIR    := $(BRB_BUILD)/6
BRB6_ISO    := $(BRB6_DIR)/BursztynOS-BRB-eksperymentalny.iso
BRB6_JADRO  ?= $(BRB_BUILD)/4c-s2/jadro-v1/system_operacyjny.stripped
BRB6_INSTALATOR_EFI ?= .installer-build/BOOTX64.EFI
BRB_FUZZ_ISO ?= 1000000
BRB_FUZZ_CFG ?= 1000000
BRB_FUZZ_ZIARNO ?= 0x42524236

.PHONY: iso-brb6 test-brb-iso9660

$(BRB_HOST_DIR)/test-brb-iso9660: testy/test_brb_iso9660.cpp rozruch/brb/wspolne/iso9660.cpp $(BRB_NAGLOWKI) Makefile
	@mkdir -p $(dir $@)
	g++ $(BRB_HOST_CXXFLAGS) -DBRB_TEST_HOSTA -I. testy/test_brb_iso9660.cpp rozruch/brb/wspolne/iso9660.cpp -o $@

$(BRB6_DIR)/fikstury/manifest.txt: narzedzia/brb/fikstury_iso_brb.py
	$(PYTHON) narzedzia/brb/fikstury_iso_brb.py $(BRB6_DIR)/fikstury

test-brb-iso9660: $(BRB_HOST_DIR)/test-brb-iso9660 $(BRB6_DIR)/fikstury/manifest.txt
	sha256sum $(BRB6_DIR)/fikstury/*.iso $(BRB6_DIR)/fikstury/manifest.txt
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 $(BRB_HOST_DIR)/test-brb-iso9660 $(BRB6_DIR)/fikstury \
		$(BRB_FUZZ_ISO) $(BRB_FUZZ_ZIARNO)

$(BRB_HOST_DIR)/test-brb-blok-iso: testy/test_brb_blok_iso.cpp rozruch/brb/uefi/blok_iso.cpp rozruch/brb/wspolne/iso9660.cpp \
		rozruch/brb/wspolne/pamiec_podstawowa.cpp rozruch/brb/wspolne/log_szeregowy.cpp $(BRB_NAGLOWKI) Makefile
	@mkdir -p $(dir $@)
	g++ $(BRB_HOST_CXXFLAGS) -DBRB_TEST_HOSTA -I. testy/test_brb_blok_iso.cpp rozruch/brb/uefi/blok_iso.cpp \
		rozruch/brb/wspolne/iso9660.cpp rozruch/brb/wspolne/pamiec_podstawowa.cpp rozruch/brb/wspolne/log_szeregowy.cpp -o $@

.PHONY: test-brb-blok-iso
test-brb-blok-iso: $(BRB_HOST_DIR)/test-brb-blok-iso $(BRB6_DIR)/fikstury/manifest.txt
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 $(BRB_HOST_DIR)/test-brb-blok-iso $(BRB6_DIR)/fikstury

iso-brb6: $(BRB_EFI) $(TAPETY_PAK)
	@test -f $(BRB6_JADRO) || { echo "[ISO-BRB6] BLAD: brak jadra $(BRB6_JADRO)"; exit 1; }
	@test -f $(BRB6_INSTALATOR_EFI) || { echo "[ISO-BRB6] BLAD: brak ladunku instalatora $(BRB6_INSTALATOR_EFI) (make .installer-build/BOOTX64.EFI)"; exit 1; }
	$(PYTHON) narzedzia/brb/zbuduj_iso_brb6.py --brb $(BRB_EFI) --jadro $(BRB6_JADRO) --tapety $(TAPETY_PAK) \
		--instalator-efi $(BRB6_INSTALATOR_EFI) --katalog $(BRB6_DIR) --iso $(BRB6_ISO) --epoka $(BRB5_EPOKA) \
		--wideo $(BRB5_WIDEO) --odswiezanie $(BRB5_ODSW)
	$(PYTHON) narzedzia/brb/waliduj_iso_brb.py $(BRB6_ISO) --faza6 $(BRB6_DIR)/iso-brb6-manifest.json \
		--raport $(BRB6_DIR)/walidacja-iso6.json
	@echo "[ISO-BRB6] Gotowe: $(BRB6_ISO) (BursztynOS.iso i ISO Fazy 5 nie sa modyfikowane)"

# Lokalne środowisko deweloperskie BRB (osobne drzewo budowy i ISO).
BRB_DEV_CC = $(if $(filter command line,$(origin CC)),$(CC),x86_64-linux-gnu-gcc-13)
BRB_DEV_CXX = $(if $(filter command line,$(origin CXX)),$(CXX),x86_64-linux-gnu-g++-13)
BRB_DEV_ARGS = --cc "$(BRB_DEV_CC)" --cxx "$(BRB_DEV_CXX)" --qemu "$(QEMU)" \
	--code "$(OVMF_CODE)" --vars "$(OVMF_VARS)" --wideo "$(BURSZTYN_VIDEO_MODE)" \
	--odswiezanie "$(BURSZTYN_REFRESH_HZ)" --muzyka "$(MUZYKA_W_ISO)" --interfejs '$(INTERFEJS)'
# Wygląd menu w lokalnym ISO: auto (domyślnie: grafika, a gdy ekran jej nie obsłuży - tekst), grafika, tekst (tryb
# awaryjny). Dotyczy tylko iso-brb-live i runuefi-brb. Opis: docs/brb/brb-uefi-graphical-menu.md
INTERFEJS ?= auto

.PHONY: iso-brb-live runuefi-brb runuefi-grub runuefi-brb-argv
iso-brb-live:
	$(PYTHON) narzedzia/brb/dev_workflow.py buduj $(BRB_DEV_ARGS)

# Pamięć gościa [MiB]; wartości i limity sprawdza dev_workflow.py.
RAM ?= 2048
# Tylko maszyna robocza; zmiana tych opcji nie przebudowuje jądra ani ISO.
# SIEC: 1 = sieć użytkownika QEMU (domyślnie), 0 = brak karty sieciowej.
# DZWIEK: auto = włączony, gdy host ma działające wyjście (domyślnie), 1 = wymagany, 0 = brak kontrolera dźwięku.
# AUDIO_BACKEND: wyjście hosta (auto, pipewire, pa, alsa, sdl). Kontroler gościa: QEMU_GUEST_AUDIO (hda, ac97).
SIEC ?= 1
DZWIEK ?= auto
AUDIO_BACKEND ?= auto
BRB_DEV_MASZYNA = --ram '$(RAM)' --siec '$(SIEC)' --dzwiek '$(DZWIEK)' --wyjscie-dzwieku '$(AUDIO_BACKEND)' \
	--karta-dzwieku '$(QEMU_GUEST_AUDIO)'
runuefi-brb:
	$(PYTHON) narzedzia/brb/dev_workflow.py uruchom $(BRB_DEV_MASZYNA) $(BRB_DEV_ARGS)

runuefi-brb-argv:
	$(PYTHON) narzedzia/brb/dev_workflow.py polecenie $(BRB_DEV_MASZYNA) $(BRB_DEV_ARGS)

runuefi-grub: runuefi

# Faza R2: WARIANT DIAGNOSTYCZNY historycznej sciezki adresu stalego (Faza 4A) dla jader BEZ metadanych natywnych
# (fixture'y syntetyczne, dowody 4A-R). Zwykly brb-x64.efi nigdy nie probuje adresu stalego.
BRB_DIAG4A_DIR      := $(BRB_BUILD)/uefi-diag-4a
BRB_DIAG4A_EFI      := $(BRB_DIAG4A_DIR)/brb-x64-diag-4a.efi
BRB_DIAG4A_OBIEKTY  := $(patsubst rozruch/brb/%.cpp,$(BRB_DIAG4A_DIR)/obj/%.o,$(BRB_ZRODLA))
$(BRB_DIAG4A_DIR)/obj/%.o: rozruch/brb/%.cpp $(BRB_NAGLOWKI) Makefile
	@mkdir -p $(dir $@)
	$(CXX) $(BRB_CXXFLAGS) -DBRB_DIAG_STARY_4A -c $< -o $@
$(BRB_DIAG4A_EFI): $(BRB_DIAG4A_OBIEKTY) $(BRB_LDS) Makefile
	$(LD) $(BRB_LDFLAGS) --strip-all -o $@ $(BRB_DIAG4A_OBIEKTY)
	@echo "[BRB] Wariant diagnostyczny 4A (adres staly, jadra bez metadanych): $@"
.PHONY: brb-uefi-diag-4a brb-uefi-test-r2
brb-uefi-diag-4a: $(BRB_DIAG4A_EFI)

# Faza R2: WARIANTY TESTOWE ze wstrzykiwaniem bledow (nigdy w brb-x64.efi). BRB_R2_TEST:
#   1 = zadanie podkladu przekraczajace pamiec (prawdziwa odmowa firmware), 2 = wstrzyknieta odmowa podkladu,
#   3 = wstrzyknieta odmowa puli tablic, 4 = prawowity straznik zajety przed przydzialem, 5 = uszkodzony bajt obrazu.
BRB_R2_TEST         ?= 4
BRB_R2T_DIR         := $(BRB_BUILD)/r2/uefi-test-$(BRB_R2_TEST)
BRB_R2T_EFI         := $(BRB_R2T_DIR)/brb-x64-test-r2-$(BRB_R2_TEST).efi
BRB_R2T_OBIEKTY     := $(patsubst rozruch/brb/%.cpp,$(BRB_R2T_DIR)/obj/%.o,$(BRB_ZRODLA))
$(BRB_R2T_DIR)/obj/%.o: rozruch/brb/%.cpp $(BRB_NAGLOWKI) Makefile
	@mkdir -p $(dir $@)
	$(CXX) $(BRB_CXXFLAGS) -DBRB_TEST_R2=$(BRB_R2_TEST) -c $< -o $@
$(BRB_R2T_EFI): $(BRB_R2T_OBIEKTY) $(BRB_LDS) Makefile
	$(LD) $(BRB_LDFLAGS) --strip-all -o $@ $(BRB_R2T_OBIEKTY)
	@echo "[BRB] Wariant testowy R2 nr $(BRB_R2_TEST): $@"
brb-uefi-test-r2: $(BRB_R2T_EFI)

# Faza 4B: WARIANTY TESTOWE ze wstrzykiwaniem bledow (nigdy w brb-x64.efi). BRB_4B_TEST (faza_4b.cpp):
#  1 brak wymaganego modulu, 3 odmowa przydzialu modulu (prawdziwa odmowa firmware), 4 GOP tylko XBGR8888,
#  5 bufor ramki za maly, 6 RSDP z bledna suma (lokalna kopia), 7 brak wpisow ACPI, 8 wyczerpanie pojemnosci mapy,
#  9 odmowa przydzialu strony kontraktu, 10 kontrakt uszkodzony po zapisie, 11 kolizja tozsamosci z oknem VA,
#  13 blad pozny po pelnej weryfikacji (wycofanie), 14 TABLICE w kontrakcie tylko korzen CR3 (PDPT/PD/PT bez
#  wlasnosci), 15 FreePages w sprzataniu zglasza blad (raport porzucenia, brak deklaracji pelnego sprzatania).
BRB_4B_TEST         ?= 1
BRB_4BT_DIR         := $(BRB_BUILD)/4b/uefi-test-$(BRB_4B_TEST)
BRB_4BT_EFI         := $(BRB_4BT_DIR)/brb-x64-test-4b-$(BRB_4B_TEST).efi
BRB_4BT_OBIEKTY     := $(patsubst rozruch/brb/%.cpp,$(BRB_4BT_DIR)/obj/%.o,$(BRB_ZRODLA))
$(BRB_4BT_DIR)/obj/%.o: rozruch/brb/%.cpp $(BRB_NAGLOWKI) Makefile
	@mkdir -p $(dir $@)
	$(CXX) $(BRB_CXXFLAGS) -DBRB_TEST_4B=$(BRB_4B_TEST) -c $< -o $@
$(BRB_4BT_EFI): $(BRB_4BT_OBIEKTY) $(BRB_LDS) Makefile
	$(LD) $(BRB_LDFLAGS) --strip-all -o $@ $(BRB_4BT_OBIEKTY)
	@echo "[BRB] Wariant testowy 4B nr $(BRB_4B_TEST): $@"
.PHONY: brb-uefi-test-4b
brb-uefi-test-4b: $(BRB_4BT_EFI)

# Faza 4B: wariant diagnostyczny PROFIL MINIMALNY (tapety.pak opcjonalny; jadro startuje bez niego).
BRB_4BMIN_DIR       := $(BRB_BUILD)/4b/uefi-profil-minimalny
BRB_4BMIN_EFI       := $(BRB_4BMIN_DIR)/brb-x64-profil-minimalny.efi
BRB_4BMIN_OBIEKTY   := $(patsubst rozruch/brb/%.cpp,$(BRB_4BMIN_DIR)/obj/%.o,$(BRB_ZRODLA))
$(BRB_4BMIN_DIR)/obj/%.o: rozruch/brb/%.cpp $(BRB_NAGLOWKI) Makefile
	@mkdir -p $(dir $@)
	$(CXX) $(BRB_CXXFLAGS) -DBRB_PROFIL_MINIMALNY -c $< -o $@
$(BRB_4BMIN_EFI): $(BRB_4BMIN_OBIEKTY) $(BRB_LDS) Makefile
	$(LD) $(BRB_LDFLAGS) --strip-all -o $@ $(BRB_4BMIN_OBIEKTY)
	@echo "[BRB] Wariant diagnostyczny 4B - profil minimalny: $@"
.PHONY: brb-uefi-profil-minimalny
brb-uefi-profil-minimalny: $(BRB_4BMIN_EFI)

# Faza 4C: WARIANT DIAGNOSTYCZNY 4B (rownowaznik zaakceptowanego brb-x64.efi Fazy 4B): pakiet budowany i
# weryfikowany, tryb GOP przywracany, powrot do firmware - bez ExitBootServices i bez skoku do jadra.
BRB_DIAG4B_DIR      := $(BRB_BUILD)/4c/uefi-diag-4b
BRB_DIAG4B_EFI      := $(BRB_DIAG4B_DIR)/brb-x64-diag-4b.efi
BRB_DIAG4B_OBIEKTY  := $(patsubst rozruch/brb/%.cpp,$(BRB_DIAG4B_DIR)/obj/%.o,$(BRB_ZRODLA))
$(BRB_DIAG4B_DIR)/obj/%.o: rozruch/brb/%.cpp $(BRB_NAGLOWKI) Makefile
	@mkdir -p $(dir $@)
	$(CXX) $(BRB_CXXFLAGS) -DBRB_TRYB_DIAG_4B -c $< -o $@
$(BRB_DIAG4B_EFI): $(BRB_DIAG4B_OBIEKTY) $(BRB_LDS) Makefile
	$(LD) $(BRB_LDFLAGS) --strip-all -o $@ $(BRB_DIAG4B_OBIEKTY)
	@echo "[BRB] Wariant diagnostyczny 4B (bez EBS): $@"
.PHONY: brb-uefi-diag-4b
brb-uefi-diag-4b: $(BRB_DIAG4B_EFI)

# EKSPERYMENTALNA Faza 8-R0: wariant BRB rozruchu ZAINSTALOWANEGO systemu z osobnego nosnika (wpis
# rodzaj = zainstalowany, BRB_ZAINSTALOWANY_8R0). Osobny katalog i plik - nigdy brb-x64.efi, nigdy BOOTX64.EFI
# instalacji. Opis: docs/brb/faza-8-r0-rozruch-zainstalowanego.md.
#   make brb-uefi-8r0      -> .brb-build/8r0/uefi/brb-x64-8r0.efi
#   make test-brb-8r0-host -> testy hosta 8-R0 (ASan/UBSan): konfiguracja, GPT, stan, sciezki, SHA-256, cel UEFI (atrapa)
BRB_8R0_DIR      := $(BRB_BUILD)/8r0/uefi
BRB_8R0_EFI      := $(BRB_8R0_DIR)/brb-x64-8r0.efi
BRB_8R0_ZRODLA   := $(BRB_ZRODLA)
BRB_8R0_OBIEKTY  := $(patsubst rozruch/brb/%.cpp,$(BRB_8R0_DIR)/obj/%.o,$(BRB_8R0_ZRODLA))
$(BRB_8R0_DIR)/obj/%.o: rozruch/brb/%.cpp $(BRB_NAGLOWKI) jadro/aktualizacja/aktualizacja_rozruch.h Makefile
	@mkdir -p $(dir $@)
	$(CXX) $(BRB_CXXFLAGS) -DBRB_ZAINSTALOWANY_8R0 -c $< -o $@
$(BRB_8R0_EFI): $(BRB_8R0_OBIEKTY) $(BRB_LDS) narzedzia/brb/sprawdz_obiekty_brb.py Makefile
	$(PYTHON) narzedzia/brb/sprawdz_obiekty_brb.py --readelf $(READELF) --objdump $(BRB_OBJDUMP) \
		--wynik $(BRB_8R0_DIR)/relokacje_elf.txt $(BRB_8R0_OBIEKTY)
	$(LD) $(BRB_LDFLAGS) --strip-all -o $@ $(BRB_8R0_OBIEKTY)
	$(BRB_OBJDUMP) -h -p $@ > $(BRB_8R0_DIR)/brb-x64-8r0.objdump.txt
	@echo "[BRB] Wariant eksperymentalny 8-R0 (system zainstalowany): $@"
.PHONY: brb-uefi-8r0 test-brb-8r0-host
brb-uefi-8r0: $(BRB_8R0_EFI)
BRB_8R0_HOST_ZRODLA := rozruch/brb/wspolne/konfiguracja.cpp rozruch/brb/wspolne/iso9660.cpp \
                    rozruch/brb/wspolne/moduly_rozruchu.cpp rozruch/brb/wspolne/pamiec_podstawowa.cpp \
                    rozruch/brb/wspolne/zainstalowany.cpp rozruch/brb/wspolne/sha256.cpp \
                    rozruch/brb/uefi/cel_zainstalowany.cpp rozruch/brb/wspolne/log_szeregowy.cpp
BRB_FUZZ_8R0 ?= 200000
BRB_8R0_PLIK_SKROTU ?=
BRB_8R0_CFG ?=
$(BRB_HOST_DIR)/test-brb-8r0: testy/test_brb_8r0_host.cpp $(BRB_8R0_HOST_ZRODLA) $(BRB_NAGLOWKI) \
		jadro/aktualizacja/aktualizacja_rozruch.h Makefile
	@mkdir -p $(dir $@)
	g++ $(BRB_HOST_CXXFLAGS) -DBRB_TEST_HOSTA -DBRB_ZAINSTALOWANY_8R0 -I. testy/test_brb_8r0_host.cpp \
		$(BRB_8R0_HOST_ZRODLA) -o $@
# Ten sam test bez makra 8-R0: polityka programu produkcyjnego (BPR startuje z dysku zainstalowanego systemu).
$(BRB_HOST_DIR)/test-brb-zainstalowany: testy/test_brb_8r0_host.cpp $(BRB_8R0_HOST_ZRODLA) $(BRB_NAGLOWKI) Makefile
	@mkdir -p $(dir $@)
	g++ $(BRB_HOST_CXXFLAGS) -DBRB_TEST_HOSTA -I. testy/test_brb_8r0_host.cpp $(BRB_8R0_HOST_ZRODLA) -o $@
# Instalacja natywna BPR: manifest, BRB.CFG z jadra w parserze BPR, zapis i odczyt kontrolny ESP z usterkami.
BPR_NATYWNY_ZRODLA := testy/test_bpr_natywny.cpp jadro/fs/storage_format.cpp $(BRB_KONF_ZRODLA)
$(BRB_HOST_DIR)/test-bpr-natywny: $(BPR_NATYWNY_ZRODLA) jadro/gui/rozruch_natywny.h jadro/fs/storage_format.h $(BRB_NAGLOWKI) Makefile
	@mkdir -p $(dir $@)
	$(HOST_CXX) -std=gnu++17 -O1 -g -Wall -Wextra $(HOST_INCLUDES) -I. -DBRB_TEST_HOSTA -DBURSZTYN_PSF_HOST_TEST \
		-fsanitize=address,undefined -fno-sanitize-recover=undefined $(BPR_NATYWNY_ZRODLA) -o $@
# Aktualizacje A/B na dysku BPR: produkcyjne aktualizacja.cpp + PSF + ESP na dysku z ulotna pamiecia podreczna i usterkami
# przy kazdym zapisie i FLUSH. AB_KROK=1: kazde zdarzenie (ok. 10 min); domyslnie co 12. AB_TRYBY: rodzaje usterek.
# Czesci "sterta": Sprawdz/Pobierz/Zainstaluj przez BWS na prawdziwym heap.cpp (16 MiB) i podpisany pakiet wielkosci
# prawdziwego. AB_PODPISANY: katalog z bursztyn-X.akt i X.wykaz (klucz testowy), np. katalog proby proba_ab.py.
BPR_AB_DIR := $(BRB_HOST_DIR)/ab
BPR_AB_FLAGI := -O2 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=undefined \
	-ffunction-sections -fdata-sections -Ibiblioteki/mbedtls/include -Itesty/tozsamosc_produktu -DMBEDTLS_CONFIG_FILE='"host_config.h"'
BPR_AB_C := rsa rsa_internal bignum sha256 md oid platform_util constant_time
BPR_AB_CPP := testy/test_bpr_ab_host jadro/aktualizacja/aktualizacja jadro/fs/storage_format jadro/fs/psf \
	sterowniki/magazyn/blokowy rozruch/brb/wspolne/zainstalowany rozruch/brb/wspolne/pamiec_podstawowa jadro/mm/heap
AB_PODPISANY ?= $(BPR_AB_DIR)/podpisany
AB_PODPISANY_WERSJA ?= 1.0.2
AB_KROK_STERTY ?= 4000
AB_KROK ?= 12
AB_TRYBY ?= 1 2 3 4 5 6
$(BPR_AB_DIR)/%.c.o: biblioteki/mbedtls/library/%.c Makefile
	@mkdir -p $(dir $@)
	gcc-13 -std=c99 $(BPR_AB_FLAGI) -include limits.h -c $< -o $@
# Klucz testowy tylko w tym tescie: kopia zrodla obok wlasnego naglowka klucza (dyrektywa z cudzyslowem bierze sasiada).
$(BPR_AB_DIR)/klucz/aktualizacja.cpp: jadro/aktualizacja/aktualizacja.cpp narzedzia/aktualizacje/generuj_naglowek_klucza.py Makefile
	@mkdir -p $(dir $@)
	$(PYTHON) narzedzia/aktualizacje/generuj_naglowek_klucza.py --tryb test --wyjscie $(dir $@)aktualizacja_klucz.h
	cp $< $@
$(BPR_AB_DIR)/jadro/aktualizacja/aktualizacja.cpp.o: $(BPR_AB_DIR)/klucz/aktualizacja.cpp
$(BPR_AB_DIR)/jadro/aktualizacja/aktualizacja.cpp.o: AB_ZRODLO = $(BPR_AB_DIR)/klucz/aktualizacja.cpp
$(BPR_AB_DIR)/jadro/mm/heap.cpp.o: BPR_AB_FLAGI += -DBURSZTYN_LOCK_HOST_TEST -Dkmalloc=sterta_kmalloc -Dkfree=sterta_kfree
$(BPR_AB_DIR)/podpisany/1.0.2.wykaz: narzedzia/aktualizacje/podpisz_aktualizacje.py Makefile
	rm -rf $(BPR_AB_DIR)/podpisany && mkdir -p $(BPR_AB_DIR)/podpisany/tresc/jadro $(BPR_AB_DIR)/podpisany/tresc/konfig
	$(PYTHON) -c "import random,struct,sys; n=9908288; d=bytearray(random.Random(1).randbytes(n)); d[:120]=bytes(120); d[:7]=b'\x7fELF\2\1\1'; struct.pack_into('<Q',d,32,64); struct.pack_into('<HH',d,54,56,1); struct.pack_into('<IIQQQQQ',d,64,1,5,4096,0,0,n-4096,n-4096); open(sys.argv[1],'wb').write(d)" $(BPR_AB_DIR)/podpisany/tresc/jadro/system_operacyjny.bin
	echo 'Proba A/B' > $(BPR_AB_DIR)/podpisany/tresc/konfig/proba-ab.txt
	$(PYTHON) $< zbuduj-pakiet --zrodlo $(BPR_AB_DIR)/podpisany/tresc --wyjscie $(BPR_AB_DIR)/podpisany/bursztyn-1.0.2.akt
	$(PYTHON) $< podpisz-wykaz --pakiet $(BPR_AB_DIR)/podpisany/bursztyn-1.0.2.akt --wersja 1.0.2 --minimalna 0.1.0 --kanal stabilny \
		--prywatny narzedzia/aktualizacje/klucz-testowy-prywatny.pem --wyjscie $@
$(BPR_AB_DIR)/podpisany/za-stary.wykaz: $(BPR_AB_DIR)/podpisany/1.0.2.wykaz
	$(PYTHON) narzedzia/aktualizacje/podpisz_aktualizacje.py podpisz-wykaz --pakiet $(BPR_AB_DIR)/podpisany/bursztyn-1.0.2.akt --wersja 1.0.2 --minimalna 1.0.2 \
		--kanal stabilny --prywatny narzedzia/aktualizacje/klucz-testowy-prywatny.pem --wyjscie $@
$(BPR_AB_DIR)/%.cpp.o: %.cpp $(wildcard jadro/aktualizacja/*.h jadro/bws/bws_ota.h jadro/fs/*.h jadro/fs/*.inc jadro/gui/rozruch_natywny.h jadro/gui/cel_instalacji.h jadro/mm/heap.h) $(BRB_NAGLOWKI) Makefile
	@mkdir -p $(dir $@)
	$(HOST_CXX) -std=gnu++17 -Wall -Wextra $(BPR_AB_FLAGI) $(HOST_INCLUDES) -Ijadro/aktualizacja \
		-DBURSZTYN_PSF_HOST_TEST -DBURSZTYN_AKT_TEST_HOSTA -DBRB_TEST_HOSTA -c $(or $(AB_ZRODLO),$<) -o $@
$(BPR_AB_DIR)/test-bpr-ab: $(BPR_AB_C:%=$(BPR_AB_DIR)/%.c.o) $(BPR_AB_CPP:%=$(BPR_AB_DIR)/%.cpp.o)
	$(HOST_CXX) -fsanitize=address,undefined -Wl,--gc-sections $^ -o $@
.PHONY: test-bpr-ab-host
test-bpr-ab-host: $(BPR_AB_DIR)/test-bpr-ab $(BPR_AB_DIR)/podpisany/za-stary.wykaz $(if $(filter $(BPR_AB_DIR)/podpisany,$(AB_PODPISANY)),$(BPR_AB_DIR)/podpisany/1.0.2.wykaz)
	ASAN_OPTIONS=detect_leaks=0 $< przebieg
	ASAN_OPTIONS=detect_leaks=0 $< pelne
	ASAN_OPTIONS=detect_leaks=0 $< usterki
	ASAN_OPTIONS=detect_leaks=0 $< start
	AB_PODPISANY=$(AB_PODPISANY) AB_PODPISANY_WERSJA=$(AB_PODPISANY_WERSJA) ASAN_OPTIONS=detect_leaks=0 $< sterta
	AB_ZA_STARY=$(BPR_AB_DIR)/podpisany/za-stary.wykaz AB_PODPISANY=$(AB_PODPISANY) AB_PODPISANY_WERSJA=$(AB_PODPISANY_WERSJA) ASAN_OPTIONS=detect_leaks=0 $< diagnostyka
	AB_ZA_STARY=$(BPR_AB_DIR)/podpisany/za-stary.wykaz AB_PODPISANY=$(AB_PODPISANY) AB_PODPISANY_WERSJA=$(AB_PODPISANY_WERSJA) ASAN_OPTIONS=detect_leaks=0 $< diagnostyka-nosnik
	AB_PODPISANY=$(AB_PODPISANY) AB_PODPISANY_WERSJA=$(AB_PODPISANY_WERSJA) ASAN_OPTIONS=detect_leaks=0 $< sterta-usterki $(AB_KROK_STERTY)
	for t in $(AB_TRYBY); do ASAN_OPTIONS=detect_leaks=0 $< zasilanie $(AB_KROK) $$t || exit 1; done
.PHONY: test-brb-zainstalowany-host test-bpr-natywny-host
test-brb-zainstalowany-host: $(BRB_HOST_DIR)/test-brb-zainstalowany
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 $(BRB_HOST_DIR)/test-brb-zainstalowany $(BRB_FUZZ_8R0)
test-bpr-natywny-host: $(BRB_HOST_DIR)/test-bpr-natywny
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 $(BRB_HOST_DIR)/test-bpr-natywny
test-brb-8r0-host: $(BRB_HOST_DIR)/test-brb-8r0
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 $(BRB_HOST_DIR)/test-brb-8r0 $(BRB_FUZZ_8R0) "$(BRB_8R0_PLIK_SKROTU)" "$(BRB_8R0_CFG)"

# Faza 4C: WARIANTY TESTOWE (nigdy w brb-x64.efi). BRB_4C_TEST (faza_4b.cpp, przejscie_4c.cpp):
#  1 zatrzymanie po udanym EBS (bez przejscia), 2 prawdziwie nieaktualny MapKey przed 1. EBS + zatrzymanie po EBS,
#  3 znacznik po przelaczeniu CR3, 4 #UD, 5 #PF strona straznika IST, 6 #GP adres niekanoniczny, 7 zapis do strony
#  tylko do odczytu (IDT), 8 pobranie instrukcji ze strony NX (stos), 9 #DF (#GP przy nieobecnej bramce #GP),
#  10 oczekiwanie na NMI (QMP inject-nmi), 11 udawane LA57 - odmowa przed EBS, 12 wyczerpanie limitu prob EBS.
BRB_4C_TEST         ?= 1
BRB_4CT_DIR         := $(BRB_BUILD)/4c/uefi-test-$(BRB_4C_TEST)
BRB_4CT_EFI         := $(BRB_4CT_DIR)/brb-x64-test-4c-$(BRB_4C_TEST).efi
BRB_4CT_OBIEKTY     := $(patsubst rozruch/brb/%.cpp,$(BRB_4CT_DIR)/obj/%.o,$(BRB_ZRODLA))
$(BRB_4CT_DIR)/obj/%.o: rozruch/brb/%.cpp $(BRB_NAGLOWKI) Makefile
	@mkdir -p $(dir $@)
	$(CXX) $(BRB_CXXFLAGS) -DBRB_TEST_4C=$(BRB_4C_TEST) -c $< -o $@
$(BRB_4CT_EFI): $(BRB_4CT_OBIEKTY) $(BRB_LDS) Makefile
	$(LD) $(BRB_LDFLAGS) --strip-all -o $@ $(BRB_4CT_OBIEKTY)
	@echo "[BRB] Wariant testowy 4C nr $(BRB_4C_TEST): $@"
.PHONY: brb-uefi-test-4c
brb-uefi-test-4c: $(BRB_4CT_EFI)

$(BRB_HOST_DIR)/test-brb-host: testy/test_brb_host.cpp $(BRB_ZRODLA_HOSTA) $(BRB_NAGLOWKI) Makefile
	@mkdir -p $(dir $@)
	g++ $(BRB_HOST_CXXFLAGS) -DBRB_TEST_HOSTA -DBRB_DIAG_STARY_4A -I. testy/test_brb_host.cpp $(BRB_ZRODLA_HOSTA) -o $@

$(BRB_HOST_DIR)/brb_pe_walidator: testy/brb_pe_walidator.cpp Makefile
	@mkdir -p $(dir $@)
	g++ $(BRB_HOST_CXXFLAGS) testy/brb_pe_walidator.cpp -o $@

$(BRB_HOST_DIR)/test-brb-elf: testy/test_brb_elf.cpp testy/brb_elf_fixture.h $(BRB_TESTY_ELF_ZRODLA) $(BRB_NAGLOWKI) Makefile
	@mkdir -p $(dir $@)
	g++ $(BRB_HOST_CXXFLAGS) -DBRB_TEST_HOSTA -I. testy/test_brb_elf.cpp $(BRB_TESTY_ELF_ZRODLA) -o $@

$(BRB_HOST_DIR)/brb_fuzz_elf: testy/brb_fuzz_elf.cpp testy/brb_elf_fixture.h $(BRB_TESTY_ELF_ZRODLA) $(BRB_NAGLOWKI) Makefile
	@mkdir -p $(dir $@)
	g++ $(BRB_HOST_CXXFLAGS) -DBRB_TEST_HOSTA -I. testy/brb_fuzz_elf.cpp $(BRB_TESTY_ELF_ZRODLA) -o $@

$(BRB_HOST_DIR)/test-brb-ladowanie: testy/test_brb_ladowanie.cpp testy/brb_elf_fixture.h $(BRB_TESTY_LAD_ZRODLA) $(BRB_NAGLOWKI) Makefile
	@mkdir -p $(dir $@)
	g++ $(BRB_HOST_CXXFLAGS) -DBRB_TEST_HOSTA -I. testy/test_brb_ladowanie.cpp $(BRB_TESTY_LAD_ZRODLA) -o $@

# Binarium testow hosta nie moze zawierac instrukcji portow we/wy (in/out) - dostep do UART idzie przez model.
# Jadro produkcyjne ($(BRB_JADRO)) jest uzywane, jesli istnieje; w przeciwnym razie testy go pomijaja (NIE URUCHOMIONO).
test-brb-host: $(BRB_HOST_DIR)/test-brb-host $(BRB_HOST_DIR)/test-brb-elf $(BRB_HOST_DIR)/brb_fuzz_elf \
		$(BRB_HOST_DIR)/test-brb-ladowanie $(BRB_HOST_DIR)/brb_pe_walidator $(BRB_EFI)
	@if $(BRB_OBJDUMP) -d --no-show-raw-insn $(BRB_HOST_DIR)/test-brb-host | \
		grep -qE '^ +[0-9a-f]+:[[:space:]]+(in|out|ins|outs)[bwl]?[[:space:]]'; then \
		echo "[BRB] BLAD: binarium testow hosta zawiera instrukcje portow we/wy"; exit 1; fi
	$(BRB_HOST_DIR)/test-brb-host $(wildcard $(BRB_JADRO))
	$(BRB_HOST_DIR)/test-brb-elf
	$(BRB_HOST_DIR)/test-brb-ladowanie $(wildcard $(BRB_JADRO))
	$(BRB_HOST_DIR)/brb_fuzz_elf $(BRB_FUZZ_ITERACJE) 0x42524233 $(wildcard $(BRB_JADRO))
	$(BRB_HOST_DIR)/brb_pe_walidator $(BRB_EFI) \
		--wejscie-rva $$(printf '0x%X' $$(( 0x$$(cat $(BRB_UEFI_DIR)/efi_main.va) - $(BRB_OBRAZ_BAZA) ))) \
		--relokacje-elf $$(cat $(BRB_UEFI_DIR)/relokacje_elf.txt)
	$(BRB_HOST_DIR)/brb_pe_walidator --mutacje $(BRB_EFI)
	@echo "[BRB] test-brb-host: OK"

# Faza R2: elastyczne umieszczenie, rejestr zasobow, tablice przejscia + niezalezna weryfikacja, transakcja R2 na
# symulowanym UEFI (prawdziwe jadro R1B, gdy dostepne). ASan/UBSan, -Werror.
R2_JADRO ?= .brb-build/r1b/produkcyjne/system_operacyjny.stripped
$(BRB_HOST_DIR)/test-brb-r2: testy/test_brb_r2.cpp testy/brb_elf_fixture.h $(BRB_ZRODLA_HOSTA) $(BRB_NAGLOWKI) \
		jadro/mm/plan_przejscia.h jadro/mm/obraz_jadra.h jadro/mm/kontrakt_pamieci.h jadro/arch/metadane_jadra.h Makefile
	@mkdir -p $(dir $@)
	g++ $(BRB_HOST_CXXFLAGS) -DBRB_TEST_HOSTA -I. testy/test_brb_r2.cpp $(BRB_ZRODLA_HOSTA) -o $@
.PHONY: test-brb-r2
test-brb-r2: $(BRB_HOST_DIR)/test-brb-r2
	$(BRB_HOST_DIR)/test-brb-r2 $(wildcard $(R2_JADRO))

# Faza 4B: normalizacja mapy, GOP, ACPI, moduly, MBI + niezalezny weryfikator, kontrakt kodem jadra, produkcyjny PMM
# (BURSZTYN_PMM_HOST_TEST), finalizacja mapy, transakcja R2+4B na symulowanym UEFI. ASan/UBSan, -Werror.
R4B_JADRO ?= .brb-build/r1b/produkcyjne/system_operacyjny.stripped
R4B_JADRO_ELF ?= .brb-build/r1b/produkcyjne/system_operacyjny.bin
R4B_SYMBOLE := __kernel_start __boot_end __text_start __text_end __rodata_start __rodata_end __data_start \
	__kernel_dynamic_end __kernel_end
$(BRB_HOST_DIR)/test-brb-4b: testy/test_brb_4b.cpp testy/test_brb_4b_e2e.inc testy/test_brb_4c.inc testy/test_brb_4c_e2e.inc \
		testy/brb_elf_fixture.h $(BRB_ZRODLA_HOSTA) $(BRB_NAGLOWKI) jadro/arch/stan_wejscia64.h jadro/mm/pmm.cpp jadro/mm/plan_przejscia.h jadro/mm/obraz_jadra.h jadro/mm/kontrakt_pamieci.h Makefile
	@mkdir -p $(dir $@)
	g++ $(BRB_HOST_CXXFLAGS) $(HOST_INCLUDES) -DBRB_TEST_HOSTA -DBURSZTYN_PMM_HOST_TEST testy/test_brb_4b.cpp \
		$(BRB_ZRODLA_HOSTA) jadro/mm/pmm.cpp -o $@
.PHONY: test-brb-4b
test-brb-4b: $(BRB_HOST_DIR)/test-brb-4b
	ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 $(BRB_HOST_DIR)/test-brb-4b \
		$(if $(wildcard $(R4B_JADRO_ELF)),$(R4B_JADRO) $(foreach s,$(R4B_SYMBOLE),$$($(NM) $(R4B_JADRO_ELF) | awk '$$3=="$(s)"{print $$1}')))

brb-jadro-testowe:
	@test -f "$(BRB_JADRO_ZRODLO)" || { echo "[BRB] BLAD: brak jadra zrodlowego $(BRB_JADRO_ZRODLO) (podaj BRB_JADRO_ZRODLO=...)"; exit 1; }
	@mkdir -p $(dir $(BRB_JADRO))
	$(OBJCOPY) --strip-all "$(BRB_JADRO_ZRODLO)" $(BRB_JADRO)
	@echo "[BRB] Kopia jadra do testow: $(BRB_JADRO) SHA-256 $$(sha256sum $(BRB_JADRO) | cut -c1-64)"

# T-ELF-PROD: parser BRB vs readelf/objdump na prawdziwym jadrze + mutacje jego naglowkow.
test-brb-jadro: $(BRB_HOST_DIR)/test-brb-elf
	@test -f "$(BRB_JADRO)" || { echo "[BRB] BLAD: brak $(BRB_JADRO) (make brb-jadro-testowe BRB_JADRO_ZRODLO=...)"; exit 1; }
	$(PYTHON) narzedzia/brb/porownaj_plan_readelf.py $(BRB_HOST_DIR)/test-brb-elf $(BRB_JADRO) \
		--readelf $(READELF) --objdump $(BRB_OBJDUMP)
	@echo "[BRB] test-brb-jadro: OK"

brb-uefi-wolumin: $(BRB_EFI)
	@mkdir -p $(BRB_WOLUMIN)/EFI/BOOT
	cp $(BRB_EFI) $(BRB_WOLUMIN)/EFI/BOOT/BOOTX64.EFI
	@echo "[BRB] Wolumin testowy: $(BRB_WOLUMIN) (wylacznie EFI/BOOT/BOOTX64.EFI = BRB)"
