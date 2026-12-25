#include <stdint.h>
#include "interrupts.h"

static void outb(uint16_t port, uint8_t value);

/* =========================================
   NOVA OS - INTERRUPT DESCRIPTOR TABLE
   ========================================= */

#define IDT_ENTRIES 48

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

typedef struct {
    uint32_t edi;
    uint32_t esi;
    uint32_t ebp;
    uint32_t esp;
    uint32_t ebx;
    uint32_t edx;
    uint32_t ecx;
    uint32_t eax;
    uint32_t int_no;
    uint32_t err_code;
    uint32_t eip;
    uint32_t cs;
    uint32_t eflags;
} registers_t;

static idt_entry_t idt[IDT_ENTRIES];
static idt_pointer_t idt_pointer;

extern uint32_t isr_stub_table[];

static volatile uint32_t timer_ticks = 0;

static void idt_set_gate(
    uint8_t number,
    uint32_t base,
    uint16_t selector,
    uint8_t flags
) {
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
        idt_set_gate(
            i,
            isr_stub_table[i],
            0x08,
            0x8E
        );
    }

    __asm__ volatile (
        "lidt %0"
        :
        : "m"(idt_pointer)
    );
}

/* =========================================
   NOVA OS - PIC 8259
   ========================================= */

static void pic_remap(void)
{
    uint8_t master_mask = 0xFF;
    uint8_t slave_mask = 0xFF;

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

    /* Activar solamente IRQ0: temporizador PIT. */
    master_mask = 0xFE;
    slave_mask = 0xFF;

    outb(0x21, master_mask);
    outb(0xA1, slave_mask);
}

/* =========================================
   NOVA OS - PIT TIMER
   ========================================= */

static void pit_init(uint32_t frequency)
{
    uint32_t divisor = 1193182 / frequency;

    outb(0x43, 0x36);

    outb(0x40, divisor & 0xFF);
    outb(0x40, (divisor >> 8) & 0xFF);
}

uint32_t timer_get_ticks(void)
{
    return timer_ticks;
}

/* =========================================
   NOVA OS - INTERRUPT HANDLER
   ========================================= */

void interrupt_handler(registers_t* registers)
{
    uint32_t interrupt_number = registers->int_no;

    /* IRQ0: temporizador. */
    if (interrupt_number == 32) {
        timer_ticks++;
    }

    /* Excepciones del procesador: detener el sistema. */
    if (interrupt_number < 32) {
        __asm__ volatile ("cli");

        for (;;) {
            __asm__ volatile ("hlt");
        }
    }

    /* Confirmar recepción de la interrupción. */
    if (interrupt_number >= 40) {
        outb(0xA0, 0x20);
    }

    if (interrupt_number >= 32) {
        outb(0x20, 0x20);
    }
}

/* =========================================
   NOVA OS - PORT I/O
   ========================================= */

static void outb(uint16_t port, uint8_t value)
{
    __asm__ volatile (
        "outb %0, %1"
        :
        : "a"(value), "Nd"(port)
    );
}

/* =========================================
   NOVA OS - INITIALIZATION
   ========================================= */

void interrupts_init(void)
{
    idt_init();
    pic_remap();
    pit_init(100);

    __asm__ volatile ("sti");
}
