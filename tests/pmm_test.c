#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#include "pmm.h"

#define TEST_MEMORY_BYTES (64u * 1024u * 1024u)
#define TEST_FRAME_LIMIT 20000u
#define TEST_BITMAP_BYTES (131072u / 8u)
#define MB (1024u * 1024u)

typedef struct __attribute__((packed)) {
    uint32_t size;
    uint32_t base_low;
    uint32_t base_high;
    uint32_t length_low;
    uint32_t length_high;
    uint32_t type;
} test_mmap_entry_t;

typedef struct __attribute__((packed)) {
    uint32_t flags;
    uint32_t mem_lower;
    uint32_t mem_upper;
    uint32_t boot_device;
    uint32_t cmdline;
    uint32_t mods_count;
    uint32_t mods_addr;
    uint32_t syms[4];
    uint32_t mmap_length;
    uint32_t mmap_addr;
    uint32_t drives_length;
    uint32_t drives_addr;
    uint32_t config_table;
    uint32_t boot_loader_name;
    uint32_t apm_table;
    uint32_t vbe_control_info;
    uint32_t vbe_mode_info;
    uint16_t vbe_mode;
    uint16_t vbe_interface_seg;
    uint16_t vbe_interface_off;
    uint16_t vbe_interface_len;
    uint64_t framebuffer_addr;
    uint32_t framebuffer_pitch;
    uint32_t framebuffer_width;
    uint32_t framebuffer_height;
    uint8_t framebuffer_bpp;
    uint8_t framebuffer_type;
    uint8_t framebuffer_color_info[6];
} test_multiboot_info_t;

typedef struct __attribute__((packed)) {
    uint32_t start;
    uint32_t end;
    uint32_t string;
    uint32_t reserved;
} test_module_t;

char kernel_end;

static uint32_t* allocated;
static uint32_t allocated_count;
static uint32_t base_used;
static void* low_memory;
static uint8_t* seen_frames;

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        exit(1); \
    } \
} while (0)

static void add_entry(test_mmap_entry_t* entry, uint64_t base,
                      uint64_t length, uint32_t type)
{
    entry->size = 20;
    entry->base_low = (uint32_t)base;
    entry->base_high = (uint32_t)(base >> 32);
    entry->length_low = (uint32_t)length;
    entry->length_high = (uint32_t)(length >> 32);
    entry->type = type;
}

static test_multiboot_info_t* setup_map(void)
{
    uint8_t* bytes = (uint8_t*)low_memory;
    test_multiboot_info_t* info = (test_multiboot_info_t*)bytes;
    test_mmap_entry_t* map = (test_mmap_entry_t*)(bytes + 4096);
    test_module_t* modules = (test_module_t*)(bytes + 8192);
    memset(bytes, 0, 16384);

    info->flags = (1u << 0) | (1u << 2) | (1u << 3) | (1u << 6) |
                  (1u << 7) | (1u << 8) | (1u << 9) | (1u << 10) |
                  (1u << 11) | (1u << 12);
    info->mem_upper = 63u * 1024u;
    info->mmap_addr = (uint32_t)(uintptr_t)map;
    info->mmap_length = 3u * sizeof(*map);
    info->cmdline = 22u * MB;
    info->mods_count = 1;
    info->mods_addr = (uint32_t)(uintptr_t)modules;
    info->boot_loader_name = 23u * MB;
    info->drives_addr = 26u * MB;
    info->drives_length = 1u;
    info->config_table = 27u * MB;
    info->apm_table = 28u * MB;
    info->vbe_control_info = 29u * MB;
    info->vbe_mode_info = 29u * MB + 4096u;
    info->framebuffer_addr = 24u * MB;
    info->framebuffer_pitch = 4096u;
    info->framebuffer_height = 256u;
    add_entry(&map[0], MB, 31u * MB, 1);
    add_entry(&map[1], 32u * MB, 4u * MB, 2);
    add_entry(&map[2], 36u * MB, 28u * MB, 1);
    modules[0].start = 20u * MB;
    modules[0].end = 21u * MB;
    modules[0].string = 21u * MB;
    return info;
}

static void check_stats(void)
{
    CHECK(pmm_used_bytes() <= pmm_total_bytes());
    CHECK(pmm_free_bytes() == pmm_total_bytes() - pmm_used_bytes());
    CHECK((pmm_total_bytes() % PMM_PAGE_SIZE) == 0);
    CHECK((pmm_used_bytes() % PMM_PAGE_SIZE) == 0);
    CHECK((pmm_free_bytes() % PMM_PAGE_SIZE) == 0);
}

static void test_valid_map_and_reservations(void)
{
    test_multiboot_info_t* info = setup_map();
    pmm_init((uint32_t)(uintptr_t)info);

    CHECK(pmm_total_bytes() == 59u * MB);
    check_stats();
    base_used = pmm_used_bytes();

    uint32_t first = pmm_alloc_frame();
    uint32_t second = pmm_alloc_frame();
    uint32_t third = pmm_alloc_frame();
    CHECK(first != 0 && second == first + PMM_PAGE_SIZE);
    CHECK(third == second + PMM_PAGE_SIZE);
    CHECK(first >= (((uint32_t)(uintptr_t)&kernel_end + PMM_PAGE_SIZE - 1) &
                    ~(PMM_PAGE_SIZE - 1)));
    CHECK(first < 32u * MB);
    CHECK(pmm_frame_is_managed(first));
    CHECK(pmm_frame_is_allocated(first));
    CHECK(!pmm_frame_is_reserved(first));
    CHECK(!pmm_frame_is_managed(32u * MB));
    check_stats();

    uint32_t used_before_invalid_free = pmm_used_bytes();
    CHECK(pmm_frame_is_managed(20u * MB));
    CHECK(pmm_frame_is_reserved(20u * MB));
    CHECK(!pmm_frame_is_allocated(20u * MB));
    CHECK(pmm_frame_is_managed(22u * MB));
    CHECK(pmm_frame_is_reserved(22u * MB));
    CHECK(pmm_frame_is_reserved(24u * MB));
    CHECK(pmm_frame_is_reserved(26u * MB));
    CHECK(pmm_frame_is_reserved(27u * MB));
    CHECK(pmm_frame_is_reserved(28u * MB));
    CHECK(pmm_frame_is_reserved(29u * MB));
    pmm_free_frame(20u * MB);
    pmm_free_frame(22u * MB);
    pmm_free_frame(23u * MB);
    pmm_free_frame(24u * MB);
    pmm_free_frame(26u * MB);
    pmm_free_frame(27u * MB);
    pmm_free_frame(28u * MB);
    pmm_free_frame(29u * MB);
    pmm_free_frame(1u * MB);
    pmm_free_frame(first + 1);
    pmm_free_frame(0);
    pmm_free_frame(0xFFFFF000u);
    CHECK(pmm_used_bytes() == used_before_invalid_free);

    pmm_free_frame(second);
    uint32_t used_after_free = pmm_used_bytes();
    pmm_free_frame(second);
    CHECK(pmm_used_bytes() == used_after_free);
    uint32_t reused = pmm_alloc_frame();
    CHECK(reused == second);

    memset(seen_frames, 0, TEST_BITMAP_BYTES);
    uint32_t expected_remaining = pmm_free_bytes() / PMM_PAGE_SIZE;
    allocated_count = 0;
    while (allocated_count < TEST_FRAME_LIMIT) {
        uint32_t frame = pmm_alloc_frame();
        if (frame == 0) break;
        CHECK((frame % PMM_PAGE_SIZE) == 0);
        CHECK(pmm_frame_is_managed(frame));
        CHECK(pmm_frame_is_allocated(frame));
        uint32_t frame_number = frame / PMM_PAGE_SIZE;
        CHECK((seen_frames[frame_number / 8] & (1u << (frame_number % 8))) == 0);
        seen_frames[frame_number / 8] |= (uint8_t)(1u << (frame_number % 8));
        CHECK(!(frame >= 32u * MB && frame < 36u * MB));
        CHECK(!(frame >= 20u * MB && frame < 21u * MB));
        CHECK(frame != 21u * MB);
        CHECK(frame != 22u * MB);
        CHECK(frame != 23u * MB);
        CHECK(!(frame >= 24u * MB && frame < 25u * MB));
        CHECK(frame != 26u * MB);
        CHECK(frame != 27u * MB);
        CHECK(frame != 28u * MB);
        CHECK(!(frame >= 29u * MB && frame < 29u * MB + 8192u));
        allocated[allocated_count++] = frame;
    }
    CHECK(allocated_count == expected_remaining);
    CHECK(pmm_alloc_frame() == 0);
    CHECK(pmm_free_bytes() == 0);
    CHECK(pmm_used_bytes() == pmm_total_bytes());

    for (uint32_t i = 0; i < allocated_count; i++) pmm_free_frame(allocated[i]);
    pmm_free_frame(first);
    pmm_free_frame(third);
    pmm_free_frame(reused);
    CHECK(pmm_used_bytes() == base_used);
    CHECK(pmm_free_bytes() == pmm_total_bytes() - base_used);
    check_stats();

    uint32_t recycled = pmm_alloc_frame();
    CHECK(recycled == first);
    pmm_free_frame(recycled);
    CHECK(pmm_used_bytes() == base_used);
}

static void test_malformed_map_fallback(void)
{
    test_multiboot_info_t* info = setup_map();
    info->mmap_length = sizeof(test_mmap_entry_t);
    ((test_mmap_entry_t*)(uintptr_t)info->mmap_addr)->size = 0xFFFFFFF0u;
    pmm_init((uint32_t)(uintptr_t)info);

    CHECK(pmm_total_bytes() == 63u * MB);
    check_stats();
    uint32_t frame = pmm_alloc_frame();
    CHECK(frame >= (((uint32_t)(uintptr_t)&kernel_end + PMM_PAGE_SIZE - 1) &
                    ~(PMM_PAGE_SIZE - 1)));
    pmm_free_frame(frame);
    check_stats();
}

static void test_missing_boot_info(void)
{
    pmm_init(0);
    CHECK(pmm_total_bytes() == 0);
    CHECK(pmm_used_bytes() == 0);
    CHECK(pmm_free_bytes() == 0);
    CHECK(pmm_alloc_frame() == 0);
}

int main(void)
{
    low_memory = mmap(0, 16384, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    CHECK(low_memory != MAP_FAILED);
    CHECK((uintptr_t)low_memory <= UINT32_MAX - 16384u);
    allocated = (uint32_t*)malloc(TEST_FRAME_LIMIT * sizeof(uint32_t));
    CHECK(allocated != 0);
    seen_frames = (uint8_t*)calloc(TEST_BITMAP_BYTES, 1);
    CHECK(seen_frames != 0);

    test_valid_map_and_reservations();
    test_malformed_map_fallback();
    test_missing_boot_info();

    free(allocated);
    free(seen_frames);
    munmap(low_memory, 16384);
    puts("PMM tests passed: map, reservations, allocation, exhaustion, free, reuse, fallback, null info.");
    return 0;
}
