CC := gcc
AS := as
LD := ld
OBJCOPY := objcopy
PYTHON := python3
BUILD := build
CFLAGS := -m32 -std=c11 -Os -Wall -Wextra -Werror -ffreestanding -fno-builtin \
	-fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables \
	-fno-unwind-tables -mno-sse -mno-mmx -I$(BUILD)

.PHONY: all clean test-mz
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

$(BUILD)/hello.o: apps/hello.S | $(BUILD)
	$(AS) --32 $< -o $@

$(BUILD)/neofetch.o: apps/neofetch.S | $(BUILD)
	$(AS) --32 $< -o $@

$(BUILD)/mzhello.o: apps/mzhello.S | $(BUILD)
	$(AS) --32 $< -o $@

$(BUILD)/mzhello.flat: $(BUILD)/mzhello.o apps/mz.ld
	$(LD) -m elf_i386 -T apps/mz.ld --oformat binary $< -o $@

$(BUILD)/hello.elf: $(BUILD)/hello.o apps/flat.ld
	$(LD) -m elf_i386 -T apps/flat.ld -nostdlib -o $@ $<

$(BUILD)/neofetch.elf: $(BUILD)/neofetch.o apps/flat.ld
	$(LD) -m elf_i386 -T apps/flat.ld -nostdlib -o $@ $<

$(BUILD)/hello.bin: $(BUILD)/hello.elf
	$(OBJCOPY) -O binary $< $@

$(BUILD)/neofetch.bin: $(BUILD)/neofetch.elf
	$(OBJCOPY) -O binary $< $@

$(BUILD)/mzhello.exe: $(BUILD)/mzhello.flat tools/make_mz.py
	$(PYTHON) tools/make_mz.py $(BUILD)/mzhello.flat $@

$(BUILD)/ramfs_images.h: $(BUILD)/hello.bin $(BUILD)/neofetch.bin $(BUILD)/mzhello.exe tools/embed_ramfs.py
	$(PYTHON) tools/embed_ramfs.py $(BUILD)/hello.bin $(BUILD)/neofetch.bin $(BUILD)/mzhello.exe $@

$(BUILD)/ramfs.o: kernel/ramfs.c kernel/ramfs.h $(BUILD)/ramfs_images.h
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/syscall.o: kernel/syscall.c kernel/syscall.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/mz.o: kernel/mz.c kernel/mz.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/syscall_entry.o: kernel/syscall_entry.S | $(BUILD)
	$(AS) --32 $< -o $@

$(BUILD)/kernel.o: kernel/kernel.c kernel/ramfs.h kernel/syscall.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/kernel.elf: $(BUILD)/entry.o $(BUILD)/syscall_entry.o $(BUILD)/kernel.o $(BUILD)/ramfs.o $(BUILD)/syscall.o $(BUILD)/mz.o kernel/kernel.ld
	$(LD) -m elf_i386 -T kernel/kernel.ld -nostdlib -o $@ $(BUILD)/entry.o $(BUILD)/syscall_entry.o $(BUILD)/kernel.o $(BUILD)/ramfs.o $(BUILD)/syscall.o $(BUILD)/mz.o

$(BUILD)/kernel.bin: $(BUILD)/kernel.elf
	$(OBJCOPY) -O binary $< $@
	test "$$(wc -c < $@)" -le 65536

$(BUILD)/neon-x86.img: $(BUILD)/boot.bin $(BUILD)/kernel.bin
	$(PYTHON) tools/make_image.py $(BUILD)/boot.bin $(BUILD)/kernel.bin $@

$(BUILD)/mz-host-test: kernel/mz.c kernel/mz.h tests/mz_host_test.c | $(BUILD)
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel kernel/mz.c tests/mz_host_test.c -o $@

test-mz: $(BUILD)/mz-host-test
	$(BUILD)/mz-host-test

clean:
	rm -rf $(BUILD)
