CC      := gcc
AS      := as
LD      := ld
OBJCOPY := objcopy
PYTHON  := python3
QEMU    := qemu-system-i386

BUILD   := build

CFLAGS  := -m32 -std=gnu11 -O2 -g -Wall -Wextra -Wno-unused-parameter \
           -ffreestanding -fno-pie -fno-pic -fno-stack-protector -fno-builtin \
           -fno-asynchronous-unwind-tables -fno-unwind-tables -fcf-protection=none \
           -mgeneral-regs-only -mno-red-zone -Iinclude
LDFLAGS := -m elf_i386 -nostdlib --build-id=none

CSRCS   := $(wildcard kernel/*.c lib/*.c drivers/*.c gfx/*.c ui/*.c apps/*.c)
ASRCS   := $(wildcard kernel/*.S)
OBJS    := $(patsubst %.c,$(BUILD)/%.o,$(CSRCS)) $(patsubst %.S,$(BUILD)/%.o,$(ASRCS))

QEMUFLAGS := -m 256M -vga std -machine pc

.PHONY: all run runiso iso headless start stop shot demo clean

all: $(BUILD)/xtxos.img $(BUILD)/xtxos.iso

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/%.o: %.S
	@mkdir -p $(dir $@)
	$(AS) --32 -o $@ $<

$(BUILD)/kernel.elf: $(OBJS) kernel/kernel.ld
	$(LD) $(LDFLAGS) -T kernel/kernel.ld -o $@ $(OBJS)

$(BUILD)/kernel.bin: $(BUILD)/kernel.elf
	$(OBJCOPY) -O binary $< $@

$(BUILD)/boot.bin: boot/boot.S boot/boot.ld
	@mkdir -p $(BUILD)
	$(AS) --32 -o $(BUILD)/boot.o $<
	$(LD) -m elf_i386 -T boot/boot.ld -o $@ $(BUILD)/boot.o

$(BUILD)/stage2.bin: boot/stage2.S boot/stage2.ld $(BUILD)/kernel.bin
	@ks=$$($(PYTHON) -c "import os,math;print(math.ceil(os.path.getsize('$(BUILD)/kernel.bin')/512))"); \
	echo "kernel sectors: $$ks"; \
	$(AS) --32 --defsym KERNEL_LBA=32 --defsym KERNEL_SECTORS=$$ks -o $(BUILD)/stage2.o boot/stage2.S
	$(LD) -m elf_i386 -T boot/stage2.ld -o $@ $(BUILD)/stage2.o

$(BUILD)/xtxos.img: $(BUILD)/boot.bin $(BUILD)/stage2.bin $(BUILD)/kernel.bin tools/mkimage.py
	$(PYTHON) tools/mkimage.py

# Bootable ISO: ISOLINUX + MEMDISK loads the raw xtxos.img as a hard disk.
# Binaries are vendored in tools/syslinux so the build works offline.
$(BUILD)/xtxos.iso: $(BUILD)/xtxos.img tools/syslinux/isolinux.bin tools/syslinux/memdisk
	@rm -rf $(BUILD)/isodir
	@mkdir -p $(BUILD)/isodir/boot
	@cp $(BUILD)/xtxos.img $(BUILD)/isodir/boot/xtxos.img
	@cp tools/syslinux/isolinux.bin tools/syslinux/ldlinux.c32 \
	   tools/syslinux/libcom32.c32 tools/syslinux/libutil.c32 \
	   $(BUILD)/isodir/
	@cp tools/syslinux/memdisk $(BUILD)/isodir/boot/
	@printf 'DEFAULT xtxos\nPROMPT 0\nTIMEOUT 10\nLABEL xtxos\n  KERNEL /boot/memdisk\n  INITRD /boot/xtxos.img\n  APPEND raw\n' \
		> $(BUILD)/isodir/isolinux.cfg
	@genisoimage -quiet -o $@ -V XTXOS \
		-b isolinux.bin -c boot.cat \
		-no-emul-boot -boot-load-size 4 -boot-info-table \
		-J -r $(BUILD)/isodir
	@echo "xtxos.iso: $$(stat -c%s $@) bytes"

iso: $(BUILD)/xtxos.iso

runiso: $(BUILD)/xtxos.iso
	$(QEMU) $(QEMUFLAGS) -cdrom $(BUILD)/xtxos.iso -serial stdio

run: $(BUILD)/xtxos.img
	$(QEMU) $(QEMUFLAGS) -drive file=$(BUILD)/xtxos.img,format=raw,if=ide -serial stdio

start: $(BUILD)/xtxos.img
	@rm -f $(BUILD)/mon.sock $(BUILD)/serial.log
	@$(QEMU) $(QEMUFLAGS) -drive file=$(BUILD)/xtxos.img,format=raw,if=ide \
		-display none -monitor unix:$(BUILD)/mon.sock,server=on,wait=off \
		-serial file:$(BUILD)/serial.log -pidfile $(BUILD)/qemu.pid -daemonize
	@echo "started pid $$(cat $(BUILD)/qemu.pid)"

stop:
	@if [ -f $(BUILD)/qemu.pid ]; then kill $$(cat $(BUILD)/qemu.pid) 2>/dev/null || true; \
		rm -f $(BUILD)/qemu.pid; echo "stopped"; else echo "not running"; fi

shot:
	$(PYTHON) tools/qmon.py $(BUILD)/mon.sock "screendump $(CURDIR)/shots/screen.ppm"
	convert shots/screen.ppm shots/screen.png
	@echo "shots/screen.png"

demo:
	./tools/demo.sh

-include $(OBJS:.o=.d)

clean:
	rm -rf $(BUILD)
