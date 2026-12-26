#include <stdint.h>
#include "interrupts.h"
#include "gdt.h"
#include "pmm.h"
#include "paging.h"
#include "heap.h"
#include "process.h"
#include "framebuffer.h"
#include "desktop.h"
#include "vfs.h"
#include "compositor.h"
#include "syscalls.h"
#include "ata.h"
#include "fat32.h"

/* =========================================
   NOVA OS - VGA TERMINAL
   ========================================= */

#define VGA_MEMORY ((volatile uint16_t*)0xB8000)
#define VGA_WIDTH 80
#define VGA_HEIGHT 25
#define COMMAND_SIZE 128

static uint8_t terminal_color = 0x0F;
static int terminal_row = 0;
static int terminal_column = 0;

static void outb(uint16_t port, uint8_t value)
{
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

static uint8_t inb(uint16_t port)
{
    uint8_t value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void serial_init(void)
{
    outb(0x3F8 + 1, 0);
    outb(0x3F8 + 3, 0x80);
    outb(0x3F8, 0x03);
    outb(0x3F8 + 1, 0);
    outb(0x3F8 + 3, 0x03);
    outb(0x3F8 + 2, 0xC7);
    outb(0x3F8 + 4, 0x0B);
}

static void serial_write(const char* text)
{
    while (*text) {
        while ((inb(0x3F8 + 5) & 0x20) == 0) {}
        outb(0x3F8, (uint8_t)*text++);
    }
}

static void update_cursor(void)
{
    uint16_t position =
        terminal_row * VGA_WIDTH + terminal_column;

    outb(0x3D4, 14);
    outb(0x3D5, position >> 8);

    outb(0x3D4, 15);
    outb(0x3D5, position & 0xFF);
}

static void terminal_clear(void)
{
    for (int i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++) {
        VGA_MEMORY[i] =
            ((uint16_t)terminal_color << 8) | ' ';
    }

    terminal_row = 0;
    terminal_column = 0;

    update_cursor();
}

static void terminal_scroll(void)
{
    for (int row = 1; row < VGA_HEIGHT; row++) {
        for (int col = 0; col < VGA_WIDTH; col++) {
            VGA_MEMORY[(row - 1) * VGA_WIDTH + col] =
                VGA_MEMORY[row * VGA_WIDTH + col];
        }
    }

    for (int col = 0; col < VGA_WIDTH; col++) {
        VGA_MEMORY[(VGA_HEIGHT - 1) * VGA_WIDTH + col] =
            ((uint16_t)terminal_color << 8) | ' ';
    }

    terminal_row = VGA_HEIGHT - 1;
}

static void terminal_putchar(char c)
{
    if (c == '\n') {
        terminal_column = 0;
        terminal_row++;
    }
    else if (c == '\r') {
        terminal_column = 0;
    }
    else if (c == '\b') {
        if (terminal_column > 0) {
            terminal_column--;

            VGA_MEMORY[
                terminal_row * VGA_WIDTH + terminal_column
            ] = ((uint16_t)terminal_color << 8) | ' ';
        }
    }
    else if (c >= 32 && c <= 126) {
        VGA_MEMORY[
            terminal_row * VGA_WIDTH + terminal_column
        ] = ((uint16_t)terminal_color << 8) | (uint8_t)c;

        terminal_column++;

        if (terminal_column >= VGA_WIDTH) {
            terminal_column = 0;
            terminal_row++;
        }
    }

    if (terminal_row >= VGA_HEIGHT) {
        terminal_scroll();
    }

    update_cursor();
}

static void terminal_write(const char* text);

static void terminal_write_uint(uint32_t value)
{
    char buffer[11];
    int index = 10;
    buffer[index] = '\0';

    if (value == 0) {
        terminal_putchar('0');
        return;
    }

    while (value > 0) {
        buffer[--index] = (char)('0' + value % 10);
        value /= 10;
    }

    terminal_write(&buffer[index]);
}

static void terminal_write(const char* text)
{
    while (*text) {
        terminal_putchar(*text++);
    }
}

/* =========================================
   NOVA OS - PS/2 KEYBOARD DRIVER
   Scancode Set 1
   ========================================= */

static int shift_pressed = 0;

static const char keymap[128] = {
    [0x02] = '1', [0x03] = '2',
    [0x04] = '3', [0x05] = '4',
    [0x06] = '5', [0x07] = '6',
    [0x08] = '7', [0x09] = '8',
    [0x0A] = '9', [0x0B] = '0',
    [0x0C] = '-', [0x0D] = '=',

    [0x10] = 'q', [0x11] = 'w',
    [0x12] = 'e', [0x13] = 'r',
    [0x14] = 't', [0x15] = 'y',
    [0x16] = 'u', [0x17] = 'i',
    [0x18] = 'o', [0x19] = 'p',
    [0x1A] = '[', [0x1B] = ']',


    [0x1E] = 'a', [0x1F] = 's',
    [0x20] = 'd', [0x21] = 'f',
    [0x22] = 'g', [0x23] = 'h',
    [0x24] = 'j', [0x25] = 'k',
    [0x26] = 'l', [0x27] = ';',
    [0x28] = '\'', [0x29] = '`',

    [0x2B] = '\\',
    [0x2C] = 'z', [0x2D] = 'x',
    [0x2E] = 'c', [0x2F] = 'v',
    [0x30] = 'b', [0x31] = 'n',
    [0x32] = 'm', [0x33] = ',',
    [0x34] = '.', [0x35] = '/',

    [0x39] = ' '
};

static const char shift_keymap[128] = {
    [0x02] = '!', [0x03] = '@',
    [0x04] = '#', [0x05] = '$',
    [0x06] = '%', [0x07] = '^',
    [0x08] = '&', [0x09] = '*',
    [0x0A] = '(', [0x0B] = ')',
    [0x0C] = '_', [0x0D] = '+',

    [0x10] = 'Q', [0x11] = 'W',
    [0x12] = 'E', [0x13] = 'R',
    [0x14] = 'T', [0x15] = 'Y',
    [0x16] = 'U', [0x17] = 'I',
    [0x18] = 'O', [0x19] = 'P',
    [0x1A] = '{', [0x1B] = '}',

    [0x1E] = 'A', [0x1F] = 'S',
    [0x20] = 'D', [0x21] = 'F',
    [0x22] = 'G', [0x23] = 'H',
    [0x24] = 'J', [0x25] = 'K',
    [0x26] = 'L', [0x27] = ':',
    [0x28] = '"', [0x29] = '~',

    [0x2B] = '|',
    [0x2C] = 'Z', [0x2D] = 'X',
    [0x2E] = 'C', [0x2F] = 'V',
    [0x30] = 'B', [0x31] = 'N',
    [0x32] = 'M', [0x33] = '<',
    [0x34] = '>', [0x35] = '?',

    [0x39] = ' '
};

/* =========================================
   NOVA OS - SHELL
   ========================================= */

static int string_equal(const char* a, const char* b)
{
    while (*a && *b) {
        if (*a != *b) {
            return 0;
        }

        a++;
        b++;
    }

    return *a == *b;
}

static void shell_prompt(void)
{
    terminal_write("nova:/$ ");
}

static void shell_help(void)
{
    terminal_write("\nNOVA OS - Available commands\n\n");

    terminal_write("help       Show commands\n");
    terminal_write("clear      Clear terminal\n");
    terminal_write("about      About NOVA OS\n");
    terminal_write("version    Show version\n");
    terminal_write("echo       Print text\n");
    terminal_write("halt       Stop the system\n");
    terminal_write("crash      Test exception diagnostics\n");
    terminal_write("memory     Show physical memory statistics\n");
    terminal_write("process    Show running processes\n");
    terminal_write("ls         List files and directories\n");
    terminal_write("cd DIR     Change directory\n");
    terminal_write("pwd        Print working directory\n");
    terminal_write("mkdir DIR  Create directory\n");
    terminal_write("touch FILE Create file\n");
    terminal_write("rm NAME    Remove entry\n");
    terminal_write("disk       Show detected ATA disks\n");
    terminal_write("cat FILE   Print a text file\n");

    terminal_write("\n");
}

static void shell_execute(const char* command)
{
    if (string_equal(command, "help")) {
        shell_help();
    }
    else if (string_equal(command, "clear")) {
        terminal_clear();
    }
    else if (string_equal(command, "about")) {
        terminal_write("\nNOVA OS\n");
        terminal_write("An experimental operating system.\n");
        terminal_write("Developed with C and Assembly.\n\n");
    }
    else if (string_equal(command, "version")) {
        terminal_write("\nNOVA OS version 0.7\n");
        terminal_write("Kernel architecture: x86 (32-bit)\n\n");
    }
    else if (
        command[0] == 'e' &&
        command[1] == 'c' &&
        command[2] == 'h' &&
        command[3] == 'o' &&
        command[4] == ' '
    ) {
        terminal_write("\n");
        terminal_write(command + 5);
        terminal_write("\n\n");
    }
    else if (string_equal(command, "halt")) {
        terminal_write("\nNOVA OS is halted.\n");

        __asm__ volatile ("cli");

        while (1) {
            __asm__ volatile ("hlt");
        }
    }
    else if (string_equal(command, "crash")) {
        terminal_write("\nCrash command executed. Testing exception diagnostics...\n");

        __asm__ volatile ("int $0x03"); // Trigger software interrupt 3 (breakpoint exception)
    }
    else if (string_equal(command, "memory")) {
        terminal_write("\nPhysical memory:\n");
        terminal_write("  Total: "); terminal_write_uint(pmm_total_bytes() / 1024u); terminal_write(" KiB\n");
        terminal_write("  Used:  "); terminal_write_uint(pmm_used_bytes() / 1024u); terminal_write(" KiB\n");
        terminal_write("  Free:  "); terminal_write_uint(pmm_free_bytes() / 1024u); terminal_write(" KiB\n");
        terminal_write("Kernel heap:\n");
        terminal_write("  Used:  "); terminal_write_uint(heap_used_bytes() / 1024u); terminal_write(" KiB\n");
        terminal_write("  Free:  "); terminal_write_uint(heap_free_bytes() / 1024u); terminal_write(" KiB\n\n");
    }
    else if (string_equal(command, "disk")) {
        terminal_write("\nATA PIO devices:\n");
        uint32_t found = 0;
        for (uint32_t i = 0; i < ATA_MAX_DEVICES; i++) {
            const ata_device_t* device = ata_device_get(i);
            if (!device) continue;
            found++;
            terminal_write("  IDE");
            terminal_write_uint(device->channel);
            terminal_write(device->drive ? " slave  " : " master ");
            terminal_write(device->model);
            terminal_write("  ");
            terminal_write_uint(device->sectors / 2048u);
            terminal_write(" MiB\n");
        }
        if (!found) terminal_write("  No ATA disks detected.\n");
        if (vfs_is_persistent()) {
            const fat32_info_t* volume = fat32_info();
            terminal_write("  FAT32 mounted at / (device ");
            terminal_write_uint(volume->device);
            terminal_write(", ");
            terminal_write_uint(volume->total_sectors / 2048u);
            terminal_write(" MiB)\n");
        } else {
            terminal_write("  No FAT32 volume mounted; using temporary VFS.\n");
        }
        terminal_write("\n");
    }
    else if (command[0] == 'c' && command[1] == 'a' && command[2] == 't' && command[3] == ' ') {
        terminal_write("\n");
        if (vfs_cat(command + 4)) terminal_write("\n");
        else terminal_write("File not found or read error.\n");
        terminal_write("\n");
    }
    else if (string_equal(command, "process")) {
        terminal_write("\nProcesses:\n");
        terminal_write("  PID  STATE       PRIORITY  CPU ticks\n");

        for (uint32_t pid = 0; pid <= 2; pid++) {
            const nova_process_t* process = process_get(pid);
            if (pid == 0) {
                terminal_write("    0  kernel        255       ");
                terminal_write_uint(timer_get_ticks());
                terminal_write("\n");
            }
            else if (process) {
                terminal_write("    "); terminal_write_uint(pid); terminal_write("  ready        ");
                terminal_write_uint(process->priority);
                terminal_write("        "); terminal_write_uint(process->cpu_ticks); terminal_write("\n");
            }
        }

        terminal_write("  Total: "); terminal_write_uint(process_count()); terminal_write("\n\n");
    }
    else if (string_equal(command, "ls")) {
        terminal_write("\n");
        vfs_list();
    }
    else if (string_equal(command, "pwd")) {
        terminal_write("\n");
        terminal_write(vfs_current_path());
        terminal_write("\n\n");
    }
    else if (command[0] == 'c' && command[1] == 'd' && command[2] == ' ') {
        if (vfs_chdir(command + 3)) terminal_write("\n");
        else terminal_write("\nDirectory not found.\n\n");
    }
    else if (command[0] == 'm' && command[1] == 'k' && command[2] == 'd' && command[3] == 'i' && command[4] == 'r' && command[5] == ' ') {
        terminal_write(vfs_mkdir(command + 6) ? "\nDirectory created.\n\n" : "\nCould not create directory.\n\n");
    }
    else if (command[0] == 't' && command[1] == 'o' && command[2] == 'u' && command[3] == 'c' && command[4] == 'h' && command[5] == ' ') {
        terminal_write(vfs_touch(command + 6) ? "\nFile created.\n\n" : "\nCould not create file.\n\n");
    }
    else if (command[0] == 'r' && command[1] == 'm' && command[2] == ' ') {
        terminal_write(vfs_remove(command + 3) ? "\nRemoved.\n\n" : "\nNot found.\n\n");
    }
    else if (command[0] != '\0') {
        terminal_write("\nCommand not found: ");
        terminal_write(command);
        terminal_write("\nType 'help' for available commands.\n\n");
    }
}

static void shell_run(void)
{
    char command[COMMAND_SIZE];

    while (1) {

        int length = 0;

        shell_prompt();

        while (1) {

            char c = keyboard_read_char();
            char serial_key[2] = { c, '\0' };
            serial_write("NOVA: key:");
            serial_write(serial_key);
            serial_write("\n");

            if (c == '\n') {
                terminal_putchar('\n');
                command[length] = '\0';
                break;
            }

            if (c == '\b') {
                if (length > 0) {
                    length--;
                    terminal_putchar('\b');
                }

                continue;
            }

            if (c >= 32 && c <= 126) {
                if (length < COMMAND_SIZE - 1) {
                    command[length++] = c;
                    terminal_putchar(c);
                }
            }
        }

        shell_execute(command);
    }
}

/* =========================================
   NOVA OS - KERNEL ENTRY
   ========================================= */

static volatile uint32_t demo_task_a_ticks;
static volatile uint32_t demo_task_b_ticks;

static void demo_task_a(void)
{
    for (;;) {
        demo_task_a_ticks++;
        __asm__ volatile ("hlt");
    }
}

static void demo_task_b(void)
{
    for (;;) {
        demo_task_b_ticks++;
        __asm__ volatile ("hlt");
    }
}

void kernel_main(uint32_t multiboot_info_address)
{
    serial_init();
    serial_write("NOVA: boot entry\n");
    terminal_clear();

    terminal_write("================================\n");
    terminal_write("          NOVA OS 0.7\n");
    terminal_write("================================\n\n");

    pmm_init(multiboot_info_address);
    serial_write("NOVA: PMM ready\n");
    paging_init();
    int paging_test = paging_self_test();
    if (paging_test == PAGING_SELF_TEST_OK) serial_write("NOVA: paging self-test passed\n");
    else if (paging_test == 2) serial_write("NOVA: paging self-test failed argument checks\n");
    else if (paging_test == 3) serial_write("NOVA: paging self-test failed PMM allocation\n");
    else if (paging_test == 4) serial_write("NOVA: paging self-test frame outside identity map\n");
    else if (paging_test == 5) serial_write("NOVA: paging self-test mapping rejected\n");
    else if (paging_test == 6) serial_write("NOVA: paging self-test alias mismatch\n");
    else if (paging_test == 7) serial_write("NOVA: paging self-test unmap rejected\n");
    else if (paging_test == 8) serial_write("NOVA: paging self-test unmap remained present\n");
    else if (paging_test == 9) serial_write("NOVA: paging self-test restore rejected\n");
    else serial_write("NOVA: paging self-test initial mapping missing\n");
    heap_init();
    serial_write("NOVA: heap ready\n");
    gdt_init();
    serial_write("NOVA: GDT ready\n");
    interrupts_init(); /* Activar las interrupciones */
    serial_write("NOVA: interrupts ready\n");
    ata_init();
    serial_write("NOVA: ATA discovery complete\n");

    framebuffer_init(multiboot_info_address);
    serial_write(framebuffer_available() ? "NOVA: framebuffer ready\n" : "NOVA: framebuffer unavailable\n");
    desktop_draw();

    terminal_write("NOVA Kernel initialized.\n");
    terminal_write("IDT initialized.\n");
    terminal_write("PIC initialized.\n");
    terminal_write("PIT timer: 100 Hz.\n");
    terminal_write("PS/2 keyboard driver ready.\n");
    terminal_write("NOVA Shell loaded.\n\n");

    terminal_write("Type 'help' to see available commands.\n\n");

    process_init();
    process_create((uint32_t)&demo_task_a, 128);
    process_create((uint32_t)&demo_task_b, 128);

    vfs_init();
    serial_write("NOVA: VFS ready\n");

    compositor_init();
    compositor_create_window(120, 100, 600, 360, "NOVA Desktop");
    syscalls_init();

    shell_run();
}

void nova_fs_write(const char* text)
{
    terminal_write(text);
}
