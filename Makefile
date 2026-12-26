CC = gcc
AS = nasm
LD = ld

CFLAGS = -m32 -std=gnu11 -ffreestanding -fno-pie \
         -fno-stack-protector -fno-builtin \
         -mno-sse -mno-mmx -msoft-float -fno-predictive-commoning \
         -Wall -Wextra -O2

all: build/nova-os.iso

build:
	mkdir -p build

build/boot.o: boot/boot.asm | build
	$(AS) -f elf32 $< -o $@

build/isr.o: kernel/isr.asm | build
	$(AS) -f elf32 $< -o $@

build/gdt.o: kernel/gdt.asm kernel/gdt.c kernel/gdt.h | build
	$(AS) -f elf32 kernel/gdt.asm -o build/gdt-asm.o
	$(CC) $(CFLAGS) -c kernel/gdt.c -o build/gdt-c.o
	ld -m elf_i386 -r build/gdt-asm.o build/gdt-c.o -o $@

build/pmm.o: memory/pmm.c memory/pmm.h | build
	$(CC) $(CFLAGS) -I memory -c $< -o $@

build/paging.o: memory/paging.c memory/paging.h memory/pmm.h | build
	$(CC) $(CFLAGS) -I memory -c $< -o $@

build/heap.o: memory/heap.c memory/heap.h | build
	$(CC) $(CFLAGS) -I memory -c $< -o $@

build/framebuffer.o: gui/framebuffer.c gui/framebuffer.h | build
	$(CC) $(CFLAGS) -I gui -c $< -o $@

build/desktop.o: gui/desktop.c gui/desktop.h gui/framebuffer.h | build
	$(CC) $(CFLAGS) -I gui -c $< -o $@

build/compositor.o: gui/compositor.c gui/compositor.h gui/framebuffer.h | build
	$(CC) $(CFLAGS) -I gui -c $< -o $@

build/kernel.o: kernel/kernel.c drivers/ata.h filesystem/fat32.h filesystem/vfs.h | build
	$(CC) $(CFLAGS) -I memory -I kernel -I gui -I filesystem -I drivers -c $< -o $@

build/process.o: kernel/process.c kernel/process.h | build
	$(CC) $(CFLAGS) -I kernel -c $< -o $@

build/interrupts.o: kernel/interrupts.c kernel/interrupts.h kernel/process.h | build
	$(CC) $(CFLAGS) -c $< -o $@

build/vfs.o: filesystem/vfs.c filesystem/vfs.h filesystem/fat32.h drivers/ata.h | build
	$(CC) $(CFLAGS) -I filesystem -I drivers -c $< -o $@

build/fat32.o: filesystem/fat32.c filesystem/fat32.h drivers/ata.h | build
	$(CC) $(CFLAGS) -I filesystem -I drivers -c $< -o $@

build/syscalls.o: kernel/syscalls.c kernel/syscalls.h | build
	$(CC) $(CFLAGS) -I kernel -c $< -o $@

build/ata.o: drivers/ata.c drivers/ata.h | build
	$(CC) $(CFLAGS) -I drivers -c $< -o $@

build/kernel.elf: build/boot.o build/isr.o build/gdt.o build/pmm.o build/paging.o build/heap.o build/process.o build/vfs.o build/fat32.o build/framebuffer.o build/desktop.o build/compositor.o build/syscalls.o build/ata.o build/kernel.o build/interrupts.o linker.ld
	$(LD) -m elf_i386 -T linker.ld -nostdlib -o $@ \
		build/boot.o build/isr.o build/gdt.o build/pmm.o build/paging.o build/heap.o build/process.o build/vfs.o build/fat32.o build/framebuffer.o build/desktop.o build/compositor.o build/syscalls.o build/ata.o build/kernel.o build/interrupts.o

build/nova-os.iso: build/kernel.elf
	mkdir -p build/iso/boot/grub
	cp build/kernel.elf build/iso/boot/kernel.elf
	printf 'set timeout=0\nset timeout_style=hidden\nset default=0\nmenuentry "NOVA OS" {\n multiboot /boot/kernel.elf\n}\n' > build/iso/boot/grub/grub.cfg
	grub-mkrescue -o $@ build/iso

run: build/nova-os.iso
	qemu-system-i386 -accel tcg -m 512M -cdrom build/nova-os.iso -boot order=d

test-pmm:
	$(CC) -std=gnu11 -O2 -Wall -Wextra -fno-predictive-commoning -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast -DNOVA_PMM_HOST_TEST -no-pie -I memory tests/pmm_test.c memory/pmm.c -o /tmp/nova-pmm-test
	/tmp/nova-pmm-test

clean:
	rm -rf build

.PHONY: all run test-pmm clean
