#include "paging.h"
#include "pmm.h"

#define PAGE_SIZE 4096u
#define PAGE_ADDRESS_MASK 0xFFFFF000u
#define PAGE_FLAG_MASK 0x00000FFFu
#define PAGING_DIRECTORY_COUNT 16u

static uint32_t page_directory[1024] __attribute__((aligned(PAGE_SIZE)));
static uint32_t identity_tables[PAGING_DIRECTORY_COUNT][1024]
    __attribute__((aligned(PAGE_SIZE)));
static uint8_t paging_ready;

static void paging_invalidate(uint32_t address)
{
    __asm__ volatile ("invlpg (%0)" : : "r"(address) : "memory");
}

void paging_init(void)
{
    paging_ready = 0;
    for (uint32_t i = 0; i < 1024; i++) page_directory[i] = 0;

    for (uint32_t table = 0; table < PAGING_DIRECTORY_COUNT; table++) {
        for (uint32_t entry = 0; entry < 1024; entry++) {
            uint32_t address = ((table * 1024u + entry) * PAGE_SIZE);
            identity_tables[table][entry] = address |
                PAGING_PAGE_PRESENT | PAGING_PAGE_WRITE;
        }
        page_directory[table] = ((uint32_t)&identity_tables[table]) |
            PAGING_PAGE_PRESENT | PAGING_PAGE_WRITE;
    }

    /* Catch null dereferences instead of silently mapping physical page zero. */
    identity_tables[0][0] = 0;

    uint32_t directory_address = (uint32_t)&page_directory;
    __asm__ volatile (
        "mov %0, %%cr3\n"
        "mov %%cr0, %%eax\n"
        "or $0x80010000, %%eax\n"
        "mov %%eax, %%cr0"
        : : "r"(directory_address) : "eax", "memory"
    );
    paging_ready = 1;
}

int paging_map_page(uint32_t virtual_address, uint32_t physical_address,
                    uint32_t flags)
{
    if (!paging_ready || virtual_address == 0 ||
        virtual_address >= PAGING_IDENTITY_LIMIT ||
        (virtual_address & (PAGE_SIZE - 1u)) != 0 ||
        (physical_address & (PAGE_SIZE - 1u)) != 0 ||
        (flags & ~(PAGING_PAGE_PRESENT | PAGING_PAGE_WRITE)) != 0 ||
        !(flags & PAGING_PAGE_PRESENT)) return 0;

    uint32_t directory_index = virtual_address >> 22;
    uint32_t table_index = (virtual_address >> 12) & 0x3FFu;
    if (directory_index >= PAGING_DIRECTORY_COUNT ||
        !(page_directory[directory_index] & PAGING_PAGE_PRESENT)) return 0;

    identity_tables[directory_index][table_index] =
        (physical_address & PAGE_ADDRESS_MASK) | flags;
    paging_invalidate(virtual_address);
    return 1;
}

int paging_unmap_page(uint32_t virtual_address)
{
    if (!paging_ready || virtual_address == 0 ||
        virtual_address >= PAGING_IDENTITY_LIMIT ||
        (virtual_address & (PAGE_SIZE - 1u)) != 0) return 0;

    uint32_t directory_index = virtual_address >> 22;
    uint32_t table_index = (virtual_address >> 12) & 0x3FFu;
    if (directory_index >= PAGING_DIRECTORY_COUNT ||
        !(page_directory[directory_index] & PAGING_PAGE_PRESENT) ||
        !(identity_tables[directory_index][table_index] & PAGING_PAGE_PRESENT)) return 0;

    identity_tables[directory_index][table_index] = 0;
    paging_invalidate(virtual_address);
    return 1;
}

int paging_get_mapping(uint32_t virtual_address, uint32_t* physical_address,
                       uint32_t* flags)
{
    if (!paging_ready || virtual_address >= PAGING_IDENTITY_LIMIT) return 0;
    uint32_t directory_index = virtual_address >> 22;
    uint32_t table_index = (virtual_address >> 12) & 0x3FFu;
    if (directory_index >= PAGING_DIRECTORY_COUNT ||
        !(page_directory[directory_index] & PAGING_PAGE_PRESENT)) return 0;

    uint32_t entry = identity_tables[directory_index][table_index];
    if (!(entry & PAGING_PAGE_PRESENT)) return 0;
    if (physical_address) *physical_address = (entry & PAGE_ADDRESS_MASK) |
                                                 (virtual_address & (PAGE_SIZE - 1u));
    if (flags) *flags = entry & PAGE_FLAG_MASK;
    return 1;
}

int paging_self_test(void)
{
    const uint32_t test_virtual = PAGING_IDENTITY_LIMIT - PAGE_SIZE;
    uint32_t original_physical;
    uint32_t original_flags;
    if (!paging_get_mapping(test_virtual, &original_physical, &original_flags)) return 10;
    if (paging_map_page(0, 0, PAGING_PAGE_PRESENT | PAGING_PAGE_WRITE) ||
        paging_get_mapping(0, 0, 0) ||
        paging_map_page(PAGING_IDENTITY_LIMIT, 0, PAGING_PAGE_PRESENT) ||
        paging_map_page(test_virtual + 1, 0, PAGING_PAGE_PRESENT) ||
        paging_map_page(test_virtual, 1, PAGING_PAGE_PRESENT)) return 2;

    uint32_t frame = pmm_alloc_frame();
    if (!frame) return 3;
    if (frame >= PAGING_IDENTITY_LIMIT) {
        pmm_free_frame(frame);
        return 4;
    }

    int ok = paging_map_page(test_virtual, frame,
                             PAGING_PAGE_PRESENT | PAGING_PAGE_WRITE);
    if (!ok) {
        pmm_free_frame(frame);
        return 5;
    }

    volatile uint32_t* alias = (volatile uint32_t*)test_virtual;
    volatile uint32_t* identity = (volatile uint32_t*)frame;
    *alias = 0x4E4F5641u;
    int result = *identity == 0x4E4F5641u ? PAGING_SELF_TEST_OK : 6;
    if (!paging_unmap_page(test_virtual)) result = 7;
    if (paging_get_mapping(test_virtual, 0, 0)) result = 8;
    if (!paging_map_page(test_virtual, original_physical & PAGE_ADDRESS_MASK,
                         original_flags & (PAGING_PAGE_PRESENT | PAGING_PAGE_WRITE))) result = 9;

    pmm_free_frame(frame);
    return result;
}
