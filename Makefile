CC := gcc
AS := as
LD := ld
OBJCOPY := objcopy
PYTHON := python3
BUILD := build
CFLAGS := -m32 -std=c11 -Os -Wall -Wextra -Werror -ffreestanding -fno-builtin \
	-fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables \
	-fno-unwind-tables -mno-sse -mno-mmx

.PHONY: all clean
all: $(BUILD)/neon-x86.img

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/boot.o: boot/boot.S | $(BUILD)
	$(AS) --32 $< -o $@

$(BUILD)/boot.bin: $(BUILD)/boot.o boot/boot.ld
	$(LD) -m elf_i386 -T boot/boot.ld --oformat binary $< -o $@
	test "$$(wc -c < $@)" -eq 512

$(BUILD)/entry.o: kernel/entry.S | $(BUILD)
	$(AS) --32 $< -o $@

$(BUILD)/kernel.o: kernel/kernel.c kernel/programs.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/programs.o: kernel/programs.c kernel/programs.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/kernel.elf: $(BUILD)/entry.o $(BUILD)/kernel.o $(BUILD)/programs.o kernel/kernel.ld
	$(LD) -m elf_i386 -T kernel/kernel.ld -nostdlib -o $@ $(BUILD)/entry.o $(BUILD)/kernel.o $(BUILD)/programs.o

$(BUILD)/kernel.bin: $(BUILD)/kernel.elf
	$(OBJCOPY) -O binary $< $@
	test "$$(wc -c < $@)" -le 65536

$(BUILD)/neon-x86.img: $(BUILD)/boot.bin $(BUILD)/kernel.bin
	$(PYTHON) tools/make_image.py $(BUILD)/boot.bin $(BUILD)/kernel.bin $@

clean:
	rm -rf $(BUILD)
