#include "pmm.h"

#define PMM_MAX_FRAMES 131072u
#define PMM_MAX_MEMORY (PMM_MAX_FRAMES * PMM_PAGE_SIZE)

typedef struct {
    uint32_t size;
    uint32_t base_low;
    uint32_t base_high;
    uint32_t length_low;
    uint32_t length_high;
    uint32_t type;
} __attribute__((packed)) multiboot_mmap_entry_t;

typedef struct {
    uint32_t flags;
    uint32_t mem_lower;
    uint32_t mem_upper;
    uint32_t unused[5];
    uint32_t mmap_length;
    uint32_t mmap_addr;
} __attribute__((packed)) multiboot_info_t;

extern char kernel_end;

static uint32_t bitmap[PMM_MAX_FRAMES / 32];
static uint32_t frame_count;
static uint32_t used_frames;
static uint32_t first_search_frame;

static void frame_set(uint32_t frame)
{
    if (frame < frame_count) {
        bitmap[frame / 32] |= (uint32_t)1 << (frame % 32);
    }
}

static void frame_clear(uint32_t frame)
{
    if (frame < frame_count) {
        bitmap[frame / 32] &= ~((uint32_t)1 << (frame % 32));
    }
}

static int frame_test(uint32_t frame)
{
    return frame < frame_count &&
        (bitmap[frame / 32] & ((uint32_t)1 << (frame % 32))) != 0;
}

static void mark_range(uint32_t start, uint32_t length)
{
    uint32_t first = start / PMM_PAGE_SIZE;
    uint32_t last = (start + length + PMM_PAGE_SIZE - 1) / PMM_PAGE_SIZE;

    if (first < first_search_frame) first_search_frame = first;
    if (last > frame_count) last = frame_count;

    for (uint32_t frame = first; frame < last; frame++) {
        if (!frame_test(frame)) {
            frame_set(frame);
            used_frames++;
        }
    }
}

void pmm_init(uint32_t multiboot_info_address)
{
    frame_count = PMM_MAX_FRAMES;
    used_frames = 0;
    first_search_frame = 0;

    for (uint32_t i = 0; i < PMM_MAX_FRAMES / 32; i++) {
        bitmap[i] = 0xFFFFFFFF;
    }

    multiboot_info_t* info = (multiboot_info_t*)multiboot_info_address;

    if ((info->flags & (1u << 6)) && info->mmap_addr != 0) {
        uint32_t offset = info->mmap_addr;
        uint32_t end = offset + info->mmap_length;

        while (offset < end) {
            multiboot_mmap_entry_t* entry = (multiboot_mmap_entry_t*)offset;

            if (entry->type == 1 && entry->base_high == 0) {
                uint32_t base = entry->base_low;
                uint32_t length = entry->length_low;

                if (base + length > PMM_MAX_MEMORY) {
                    length = base < PMM_MAX_MEMORY ? PMM_MAX_MEMORY - base : 0;
                }

                if (length != 0) {
                    uint32_t first = base / PMM_PAGE_SIZE;
                    uint32_t last = (base + length) / PMM_PAGE_SIZE;
                    if (last > frame_count) last = frame_count;

                    for (uint32_t frame = first; frame < last; frame++) {
                        if (frame_test(frame)) {
                            frame_clear(frame);
                            if (used_frames > 0) used_frames--;
                        }
                    }
                }
            }

            offset += entry->size + sizeof(uint32_t);
        }
    }
    else {
        uint32_t total_kib = info->mem_upper + 1024u;
        uint32_t total_bytes = total_kib * 1024u;
        if (total_bytes > PMM_MAX_MEMORY) total_bytes = PMM_MAX_MEMORY;

        uint32_t available = total_bytes / PMM_PAGE_SIZE;
        if (available > frame_count) available = frame_count;

        for (uint32_t frame = 0; frame < available; frame++) {
            if (frame_test(frame)) {
                frame_clear(frame);
                if (used_frames > 0) used_frames--;
            }
        }
    }

    mark_range(0, 1024u * 1024u);

    uint32_t kernel_address = 0x100000;
    uint32_t kernel_size = (uint32_t)&kernel_end - kernel_address;
    mark_range(kernel_address, kernel_size);

    if (used_frames == 0) first_search_frame = 1;
}

uint32_t pmm_alloc_frame(void)
{
    for (uint32_t frame = first_search_frame; frame < frame_count; frame++) {
        if (!frame_test(frame)) {
            frame_set(frame);
            used_frames++;
            return frame * PMM_PAGE_SIZE;
        }
    }

    return 0;
}

void pmm_free_frame(uint32_t address)
{
    uint32_t frame = address / PMM_PAGE_SIZE;

    if (frame < frame_count && frame_test(frame)) {
        frame_clear(frame);
        if (used_frames > 0) used_frames--;

        if (frame < first_search_frame) {
            first_search_frame = frame;
        }
    }
}

uint32_t pmm_total_bytes(void)
{
    return frame_count * PMM_PAGE_SIZE;
}

uint32_t pmm_used_bytes(void)
{
    return used_frames * PMM_PAGE_SIZE;
}

uint32_t pmm_free_bytes(void)
{
    return (frame_count - used_frames) * PMM_PAGE_SIZE;
}
