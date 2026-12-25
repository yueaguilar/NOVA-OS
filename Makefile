CC = gcc
AS = nasm
LD = ld

CFLAGS = -m32 -std=gnu11 -ffreestanding -fno-pie \
         -fno-stack-protector -fno-builtin \
         -mno-sse -mno-mmx -msoft-float \
         -Wall -Wextra -O2

all: build/nova-os.iso

build:
	mkdir -p build

build/boot.o: boot/boot.asm | build
	$(AS) -f elf32 $< -o $@

build/isr.o: kernel/isr.asm | build
	$(AS) -f elf32 $< -o $@

build/kernel.o: kernel/kernel.c | build
	$(CC) $(CFLAGS) -c $< -o $@

build/interrupts.o: kernel/interrupts.c kernel/interrupts.h | build
	$(CC) $(CFLAGS) -c $< -o $@

build/kernel.elf: build/boot.o build/isr.o build/kernel.o build/interrupts.o linker.ld
	$(LD) -m elf_i386 -T linker.ld -nostdlib -o $@ \
		build/boot.o build/isr.o build/kernel.o build/interrupts.o

build/nova-os.iso: build/kernel.elf
	mkdir -p build/iso/boot/grub
	cp build/kernel.elf build/iso/boot/kernel.elf
	printf 'set timeout=0\nset default=0\nmenuentry "NOVA OS" {\n multiboot /boot/kernel.elf\n boot\n}\n' > build/iso/boot/grub/grub.cfg
	grub-mkrescue -o $@ build/iso

run: build/nova-os.iso
	qemu-system-i386 -accel tcg -m 512M -cdrom build/nova-os.iso -boot order=d

clean:
	rm -rf build

.PHONY: all run clean
