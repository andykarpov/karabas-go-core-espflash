# The program of the ESP Flash CPU (rtl/soc/ef_soc.v) and the atlases of bt_tiles: the ROMs of espflash.kg
# (core.json roms): roms/ef.bin at 0, roms/atlas1.bin at 0x100000, roms/atlas4.bin at 0x110000, the firmware bundle
# roms/esp.bin at 0x400000 (the SRAM, ef_img).
XPACK  ?= $(HOME)/opt/xpack-riscv-none-elf-gcc-15.2.0-1/bin
CROSS  := $(XPACK)/riscv-none-elf-
CFLAGS := -march=rv32im -mabi=ilp32 -Os -g -ffreestanding -fno-builtin -ffunction-sections -fdata-sections \
          -fno-tree-loop-distribute-patterns -Wall -Wextra
B      := build
R      := ../roms

all: $(R)/ef.bin $(R)/atlas1.bin $(R)/esp.bin

$(R)/esp.bin: tools/mkbundle.py $(wildcard ../fw/at176/*.bin) ../fw/stub_flasher_8266.json
	mkdir -p $(R)
	python3 -I tools/mkbundle.py ../fw $@

$(R)/ef.bin: $(B)/ef.bin
	mkdir -p $(R)
	cp $< $@

# the atlases and their tile codes (atlas_gen.h, committed)
$(R)/atlas1.bin $(R)/atlas4.bin atlas_gen.h: tools/atlas.py tools/mkatlas.py assets/terminus_bold_10x20.bin assets/logo_mini_56x16.bin
	mkdir -p $(R)
	python3 tools/mkatlas.py $(R)/atlas1.bin $(R)/atlas4.bin atlas_gen.h

$(B)/%.o: %.c $(wildcard *.h) atlas_gen.h | $(B)
	$(CROSS)gcc $(CFLAGS) -c $< -o $@
$(B)/%.o: %.S | $(B)
	$(CROSS)gcc $(CFLAGS) -c $< -o $@
SRCS   := main.c scr.c rpc.c util.c esp_hal.c slip.c esp_rom.c bundle.c at.c detect.c md5.c flash.c ui.c
OBJS   := $(B)/crt0.o $(addprefix $(B)/,$(SRCS:.c=.o))
$(B)/ef.elf: $(OBJS) link.ld
	$(CROSS)gcc $(CFLAGS) -nostdlib -nostartfiles -T link.ld -Wl,--gc-sections -o $@ $(OBJS) -lgcc
	$(CROSS)size $@
$(B)/ef.bin: $(B)/ef.elf
	$(CROSS)objcopy -O binary $< $@
$(B):
	mkdir -p $(B)
clean:
	rm -rf $(B)
.PHONY: all clean
