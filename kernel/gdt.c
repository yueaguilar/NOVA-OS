#include <stdint.h>
#include "gdt.h"

struct gdt_entry {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t  base_middle;
    uint8_t  access;
    uint8_t  granularity;
    uint8_t  base_high;
} __attribute__((packed));

struct gdt_pointer {
    uint16_t limit;
    uint32_t base;
} __attribute__((packed));

extern void gdt_flush(uint32_t gdt_pointer_address);

static struct gdt_entry gdt_entries[3];
static struct gdt_pointer gdt_pointer;

static void gdt_set_gate(uint32_t index, uint32_t base,
                         uint32_t limit, uint8_t access,
                         uint8_t granularity)
{
    gdt_entries[index].base_low = base & 0xFFFF;
    gdt_entries[index].base_middle = (base >> 16) & 0xFF;
    gdt_entries[index].base_high = (base >> 24) & 0xFF;
    gdt_entries[index].limit_low = limit & 0xFFFF;
    gdt_entries[index].granularity =
        (uint8_t)((limit >> 16) & 0x0F) | (granularity & 0xF0);
    gdt_entries[index].access = access;
}

void gdt_init(void)
{
    gdt_pointer.limit = (uint16_t)(sizeof(gdt_entries) - 1);
    gdt_pointer.base = (uint32_t)&gdt_entries;

    gdt_set_gate(0, 0, 0, 0, 0);
    gdt_set_gate(1, 0, 0xFFFFF, 0x9A, 0xC0);
    gdt_set_gate(2, 0, 0xFFFFF, 0x92, 0xC0);

    gdt_flush((uint32_t)&gdt_pointer);
}
