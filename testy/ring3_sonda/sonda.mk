# Faza 4C-D - WYLACZNIE diagnostyka. Uzycie (z korzenia repozytorium, po zbudowaniu jadra diagnostycznego
# z BURSZTYN_TEST_RING3_SONDY=1):
#   make -f Makefile -f testy/ring3_sonda/sonda.mk BURSZTYN_TEST_RING3_SONDY=1 sonda-r3-jadro
# Artefakty WYLACZNIE w $(SONDA_R3_DIR); produkcyjne test_blob.o / system_operacyjny.bin nie sa nadpisywane.
SONDA_R3_DIR ?= .brb-build/4c-d/ring3
.PHONY: sonda-r3-jadro
$(SONDA_R3_DIR)/sonda_r3.o: testy/ring3_sonda/sonda_r3.cpp jadro/gui/bursztyn_gui.h
	@mkdir -p $(SONDA_R3_DIR)
	$(CXX) $(RING3_FLAGS) -I. -Ijadro/gui -Os -ffunction-sections -fdata-sections -c $< -o $@
$(SONDA_R3_DIR)/test_blob.o: $(SONDA_R3_DIR)/sonda_r3.o $(BSF_APP_GUI)
	$(LD) --gc-sections -T $(call bur_linker,programy/test/test_linker.ld) $(RING3_LDFLAGS) \
		$(SONDA_R3_DIR)/sonda_r3.o $(BSF_APP_GUI) -o $(SONDA_R3_DIR)/test.elf
	$(BUR_CONVERT) $(SONDA_R3_DIR)/test.elf $(SONDA_R3_DIR)/test.bin
	$(PYTHON) narzedzia/kompresuj_blob.py $(SONDA_R3_DIR)/test.bin $(SONDA_R3_DIR)/test.bin.bz
	cd $(SONDA_R3_DIR) && $(LD) -r -b binary test.bin.bz -o test_blob.o
sonda-r3-jadro: $(SONDA_R3_DIR)/test_blob.o $(filter-out test_blob.o,$(OBJS)) jadro/arch/linker.ld
	$(CXX) $(KERNEL_LDFLAGS) -o $(SONDA_R3_DIR)/system_operacyjny.bin \
		$(patsubst test_blob.o,$(SONDA_R3_DIR)/test_blob.o,$(OBJS)) -lgcc
	$(OBJCOPY) --strip-all $(SONDA_R3_DIR)/system_operacyjny.bin $(SONDA_R3_DIR)/system_operacyjny.stripped
