#include <stdint.h>
#include "interrupts.h"
#include "process.h"

static void idt_init(void);
static void pic_remap(void);
static void pit_init(uint32_t frequency);
static void outb(uint16_t port, uint8_t value);
static uint8_t inb(uint16_t port);
static void keyboard_buffer_push(uint8_t scancode);

/* =========================================
   NOVA OS - INTERRUPT DESCRIPTOR TABLE
   ========================================= */

#define IDT_ENTRIES 256

typedef struct __attribute__((packed)) {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t  zero;
    uint8_t  flags;
    uint16_t offset_high;
} idt_entry_t;

typedef struct __attribute__((packed)) {
    uint16_t limit;
    uint32_t base;
} idt_pointer_t;

typedef nova_cpu_context_t registers_t;

static idt_entry_t idt[IDT_ENTRIES];
static idt_pointer_t idt_pointer;

extern uint32_t isr_stub_table[];

static volatile uint32_t timer_ticks = 0;

static const char* exception_names[32] = {
    "Divide Error", "Debug", "Non-maskable Interrupt", "Breakpoint",
    "Overflow", "BOUND Range", "Invalid Opcode", "Device Not Available",
    "Double Fault", "Coprocessor Segment Overrun", "Invalid TSS", "Segment Not Present",
    "Stack-Segment Fault", "General Protection Fault", "Page Fault", "Reserved",
    "x87 Floating-Point", "Alignment Check", "Machine Check", "SIMD Floating-Point",
    "Virtualization", "Reserved", "Reserved", "Reserved",
    "Reserved", "Reserved", "Reserved", "Reserved",
    "Reserved", "Reserved", "Security", "Reserved"
};

static void diagnostics_write_at(int row, int column, uint8_t color,
                                 const char* text)
{
    volatile uint16_t* video = (volatile uint16_t*)0xB8000;

    while (*text) {
        video[row * 80 + column] = ((uint16_t)color << 8) | (uint8_t)*text;
        text++;
        column++;
    }
}

static void exception_screen(registers_t* registers)
{
    volatile uint16_t* video = (volatile uint16_t*)0xB8000;
    for (int i = 0; i < 80 * 25; i++) {
        video[i] = 0x1F20;
    }

    char hex[24];
    hex[0] = '0';
    hex[1] = 'x';
    static const char digits[] = "0123456789ABCDEF";

#define PRINT_HEX(row_value, column_value, value) do { \
        for (int i = 0; i < 8; i++) { \
            uint32_t shift = (7 - i) * 4; \
            hex[2 + i] = digits[(value >> shift) & 0xF]; \
        } \
        hex[10] = '\0'; \
        diagnostics_write_at(row_value, column_value, 0x1F, hex); \
    } while (0)

    uint32_t number = registers->int_no;
    diagnostics_write_at(1, 2, 0x1F, "NOVA OS - KERNEL EXCEPTION");
    diagnostics_write_at(3, 2, 0x1F, exception_names[number]);
    diagnostics_write_at(5, 2, 0x1F, "Interrupt:");
    diagnostics_write_at(6, 2, 0x1F, "Error code:");
    PRINT_HEX(5, 15, number);
    PRINT_HEX(6, 15, registers->err_code);

    diagnostics_write_at(8, 2, 0x1F, "Registers:");
    diagnostics_write_at(9, 2, 0x1F, "EAX"); diagnostics_write_at(9, 22, 0x1F, "ECX");
    PRINT_HEX(9, 7, registers->eax); PRINT_HEX(9, 27, registers->ecx);
    diagnostics_write_at(10, 2, 0x1F, "EBX"); diagnostics_write_at(10, 22, 0x1F, "EDX");
    PRINT_HEX(10, 7, registers->ebx); PRINT_HEX(10, 27, registers->edx);
    diagnostics_write_at(11, 2, 0x1F, "ESP"); diagnostics_write_at(11, 22, 0x1F, "EBP");
    PRINT_HEX(11, 7, registers->esp); PRINT_HEX(11, 27, registers->ebp);
    diagnostics_write_at(12, 2, 0x1F, "ESI"); diagnostics_write_at(12, 22, 0x1F, "EDI");
    PRINT_HEX(12, 7, registers->esi); PRINT_HEX(12, 27, registers->edi);

    diagnostics_write_at(14, 2, 0x1F, "EIP"); PRINT_HEX(14, 7, registers->eip);
    diagnostics_write_at(15, 2, 0x1F, "CS"); PRINT_HEX(15, 7, registers->cs);
    diagnostics_write_at(16, 2, 0x1F, "EFLAGS"); PRINT_HEX(16, 10, registers->eflags);
    diagnostics_write_at(23, 2, 0x1F, "System halted. Reboot to continue.");

#undef PRINT_HEX
}

/* =========================================
   NOVA OS - PS/2 KEYBOARD BUFFER
   ========================================= */

#define KEYBOARD_BUFFER_SIZE 256

static uint8_t keyboard_buffer[KEYBOARD_BUFFER_SIZE];
static volatile uint16_t keyboard_head = 0;
static volatile uint16_t keyboard_tail = 0;
static int keyboard_shift = 0;

static const char keyboard_map[128] = {
    [0x02] = '1', [0x03] = '2', [0x04] = '3', [0x05] = '4',
    [0x06] = '5', [0x07] = '6', [0x08] = '7', [0x09] = '8',
    [0x0A] = '9', [0x0B] = '0', [0x0C] = '-', [0x0D] = '=',
    [0x10] = 'q', [0x11] = 'w', [0x12] = 'e', [0x13] = 'r',
    [0x14] = 't', [0x15] = 'y', [0x16] = 'u', [0x17] = 'i',
    [0x18] = 'o', [0x19] = 'p', [0x1A] = '[', [0x1B] = ']',
    [0x1E] = 'a', [0x1F] = 's', [0x20] = 'd', [0x21] = 'f',
    [0x22] = 'g', [0x23] = 'h', [0x24] = 'j', [0x25] = 'k',
    [0x26] = 'l', [0x27] = ';', [0x28] = '\'', [0x29] = '`',
    [0x2B] = '\\', [0x2C] = 'z', [0x2D] = 'x', [0x2E] = 'c',
    [0x2F] = 'v', [0x30] = 'b', [0x31] = 'n', [0x32] = 'm',
    [0x33] = ',', [0x34] = '.', [0x35] = '/' , [0x39] = ' '
};

static const char keyboard_shift_map[128] = {
    [0x02] = '!', [0x03] = '@', [0x04] = '#', [0x05] = '$',
    [0x06] = '%', [0x07] = '^', [0x08] = '&', [0x09] = '*',
    [0x0A] = '(', [0x0B] = ')', [0x0C] = '_', [0x0D] = '+',
    [0x10] = 'Q', [0x11] = 'W', [0x12] = 'E', [0x13] = 'R',
    [0x14] = 'T', [0x15] = 'Y', [0x16] = 'U', [0x17] = 'I',
    [0x18] = 'O', [0x19] = 'P', [0x1A] = '{', [0x1B] = '}',
    [0x1E] = 'A', [0x1F] = 'S', [0x20] = 'D', [0x21] = 'F',
    [0x22] = 'G', [0x23] = 'H', [0x24] = 'J', [0x25] = 'K',
    [0x26] = 'L', [0x27] = ':', [0x28] = '"', [0x29] = '~',
    [0x2B] = '|', [0x2C] = 'Z', [0x2D] = 'X', [0x2E] = 'C',
    [0x2F] = 'V', [0x30] = 'B', [0x31] = 'N', [0x32] = 'M',
    [0x33] = '<', [0x34] = '>', [0x35] = '?', [0x39] = ' '
};

void keyboard_init(void)
{
    keyboard_head = 0;
    keyboard_tail = 0;
    keyboard_shift = 0;

    for (uint32_t i = 0; i < 100000 && (inb(0x64) & 0x02); i++) {}

    outb(0x64, 0xAD);
    outb(0x64, 0xA7);
    while (inb(0x64) & 0x01) {
        (void)inb(0x60);
    }

    outb(0x64, 0xAE);
    outb(0x64, 0x20);
    while ((inb(0x64) & 0x02) != 0) {}
    uint8_t config = inb(0x60);
    config |= 0x01;
    config &= (uint8_t)~0x10;
    outb(0x64, 0x60);
    while ((inb(0x64) & 0x02) != 0) {}
    outb(0x60, config);
    outb(0x64, 0xAE);
}

char keyboard_read_char(void)
{
    for (;;) {
        if (keyboard_head != keyboard_tail) {
            break;
        }

        if (inb(0x64) & 0x01) {
            uint8_t scancode = inb(0x60);
            keyboard_buffer_push(scancode);
            if (keyboard_head != keyboard_tail) break;
        }

        __asm__ volatile ("hlt");
    }

    char c = (char)keyboard_buffer[keyboard_tail];
    keyboard_tail = (keyboard_tail + 1) % KEYBOARD_BUFFER_SIZE;
    return c;
}

static void keyboard_buffer_push(uint8_t scancode)
{
    if (scancode == 0xE0) return;

    if (scancode == 0x2A || scancode == 0x36) {
        keyboard_shift = 1;
        return;
    }

    if (scancode == 0xAA || scancode == 0xB6) {
        keyboard_shift = 0;
        return;
    }

    if (scancode & 0x80) return;

    char c = 0;
    if (scancode == 0x1C) c = '\n';
    else if (scancode == 0x0E) c = '\b';
    else if (scancode < 128) c = keyboard_shift ? keyboard_shift_map[scancode] : keyboard_map[scancode];

    if (c != 0) {
        uint16_t next = (keyboard_head + 1) % KEYBOARD_BUFFER_SIZE;
        if (next != keyboard_tail) {
            keyboard_buffer[keyboard_head] = (uint8_t)c;
            keyboard_head = next;
        }
    }
}

static uint8_t inb(uint16_t port)
{
    uint8_t value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void outb(uint16_t port, uint8_t value)
{
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

/* =========================================
   NOVA OS - INTERRUPT HANDLER
   ========================================= */

registers_t* interrupt_handler(registers_t* registers)
{
    uint32_t interrupt_number = registers->int_no;

    if (interrupt_number == 32) {
        timer_ticks++;
    }

    if (interrupt_number == 33) keyboard_buffer_push(inb(0x60));

    if (interrupt_number < 32) {
        exception_screen(registers);
        __asm__ volatile ("cli");
        for (;;) {
            __asm__ volatile ("hlt");
        }
    }

    if (interrupt_number >= 40) outb(0xA0, 0x20);
    if (interrupt_number >= 32) outb(0x20, 0x20);

    if (interrupt_number == 128) {
        switch (registers->eax) {
            case 2:
                registers->eax = 0;
                break;
            case 3:
                registers->eax = 0;
                break;
            default:
                registers->eax = (uint32_t)-1;
                break;
        }
    }

    if (interrupt_number == 32) return scheduler_tick(registers);
    return registers;
}

uint32_t timer_get_ticks(void)
{
    return timer_ticks;
}

/* =========================================
   NOVA OS - PIC/PIT/IDT INITIALIZATION
   ========================================= */

static void pit_init(uint32_t frequency)
{
    uint32_t divisor = 1193182 / frequency;
    outb(0x43, 0x36);
    outb(0x40, divisor & 0xFF);
    outb(0x40, (divisor >> 8) & 0xFF);
}

static void pic_remap(void)
{
    outb(0x21, 0xFF);
    outb(0xA1, 0xFF);
    outb(0x20, 0x11);
    outb(0xA0, 0x11);
    outb(0x21, 0x20);
    outb(0xA1, 0x28);
    outb(0x21, 0x04);
    outb(0xA1, 0x02);
    outb(0x21, 0x01);
    outb(0xA1, 0x01);
    outb(0x21, 0xFC);
    outb(0xA1, 0xFF);
}

static void idt_set_gate(uint8_t number, uint32_t base,
                         uint16_t selector, uint8_t flags)
{
    idt[number].offset_low = base & 0xFFFF;
    idt[number].selector = selector;
    idt[number].zero = 0;
    idt[number].flags = flags;
    idt[number].offset_high = (base >> 16) & 0xFFFF;
}

static void idt_init(void)
{
    idt_pointer.limit = sizeof(idt) - 1;
    idt_pointer.base = (uint32_t)&idt;

    for (uint32_t i = 0; i < IDT_ENTRIES; i++) {
        idt_set_gate((uint8_t)i, isr_stub_table[i], 0x08, 0x8E);
    }

    __asm__ volatile ("lidt %0" : : "m"(idt_pointer));
}

void interrupts_init(void)
{
    idt_init();
    pic_remap();
    pit_init(100);
    keyboard_init();
    __asm__ volatile ("sti");
}
