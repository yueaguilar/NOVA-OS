
#include <stdint.h>
#include "interrupts.h"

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

static char keyboard_read_char(void)
{
    while (1) {

        if (!(inb(0x64) & 1)) {
            continue;
        }

        uint8_t scancode = inb(0x60);

        if (scancode == 0xE0) {
            continue;
        }

        if (scancode == 0x2A || scancode == 0x36) {
            shift_pressed = 1;
            continue;
        }

        if (scancode == 0xAA || scancode == 0xB6) {
            shift_pressed = 0;
            continue;
        }

        /* Ignore key releases */
        if (scancode & 0x80) {
            continue;
        }

        if (scancode == 0x1C) {
            return '\n';
        }

        if (scancode == 0x0E) {
            return '\b';
        }

        if (scancode < 128) {
            return shift_pressed
                ? shift_keymap[scancode]
                : keymap[scancode];
        }
    }
}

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
        terminal_write("\nNOVA OS version 0.3\n");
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

void kernel_main(void)
{
    terminal_clear();

    terminal_write("================================\n");
    terminal_write("          NOVA OS 0.3\n");
    terminal_write("================================\n\n");

    interrupts_init();
    terminal_write("NOVA Kernel initialized.\n");    terminal_write("IDT initialized.\n");
    terminal_write("PIC initialized.\n");
    terminal_write("PIT timer: 100 Hz.\n");
    terminal_write("PS/2 keyboard driver ready.\n");
    terminal_write("NOVA Shell loaded.\n\n");

    terminal_write("Type 'help' to see available commands.\n\n");

    shell_run();
}