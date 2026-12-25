#include "paging.h"

#define PAGE_SIZE 4096u
#define PAGE_PRESENT 1u
#define PAGE_WRITE 2u

static uint32_t page_directory[1024] __attribute__((aligned(4096)));
static uint32_t identity_tables[16][1024] __attribute__((aligned(4096)));

static void paging_invalidate(uint32_t address)
{
    __asm__ volatile ("invlpg (%0)" : : "r"(address) : "memory");
}

void paging_map_page(uint32_t virtual_address, uint32_t physical_address,
                    uint32_t flags)
{
    uint32_t directory_index = virtual_address >> 22;
    uint32_t table_index = (virtual_address >> 12) & 0x3FF;

    if ((page_directory[directory_index] & PAGE_PRESENT) == 0) {
        return;
    }

    uint32_t* table = identity_tables[directory_index];
    table[table_index] = (physical_address & 0xFFFFF000u) |
                         (flags & (PAGE_PRESENT | PAGE_WRITE));
    paging_invalidate(virtual_address);
}

void paging_init(void)
{
    for (uint32_t i = 0; i < 1024; i++) {
        page_directory[i] = 0;
    }

    for (uint32_t table = 0; table < 16; table++) {
        for (uint32_t entry = 0; entry < 1024; entry++) {
            identity_tables[table][entry] =
                ((table * 1024u + entry) * PAGE_SIZE) |
                PAGE_PRESENT | PAGE_WRITE;
        }

        page_directory[table] =
            ((uint32_t)&identity_tables[table]) |
            PAGE_PRESENT | PAGE_WRITE;
    }

    uint32_t directory_address = (uint32_t)&page_directory;
    __asm__ volatile (
        "mov %0, %%cr3\n"
        "mov %%cr0, %%eax\n"
        "or $0x80000000, %%eax\n"
        "mov %%eax, %%cr0"
        : : "r"(directory_address) : "eax", "memory"
    );
}
