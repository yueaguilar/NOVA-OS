#include "pmm.h"
#include <stddef.h>

#define PMM_MAX_FRAMES 131072u
#define PMM_MAX_MEMORY ((uint64_t)PMM_MAX_FRAMES * PMM_PAGE_SIZE)

#define MULTIBOOT_FLAG_MEMORY  (1u << 0)
#define MULTIBOOT_FLAG_CMDLINE (1u << 2)
#define MULTIBOOT_FLAG_MODULES (1u << 3)
#define MULTIBOOT_FLAG_AOUT    (1u << 4)
#define MULTIBOOT_FLAG_ELF     (1u << 5)
#define MULTIBOOT_FLAG_MMAP    (1u << 6)
#define MULTIBOOT_FLAG_DRIVES  (1u << 7)
#define MULTIBOOT_FLAG_CONFIG  (1u << 8)
#define MULTIBOOT_FLAG_LOADER  (1u << 9)
#define MULTIBOOT_FLAG_APM     (1u << 10)
#define MULTIBOOT_FLAG_VBE     (1u << 11)
#define MULTIBOOT_FLAG_FB      (1u << 12)

typedef struct __attribute__((packed)) {
    uint32_t start;
    uint32_t end;
    uint32_t string;
    uint32_t reserved;
} multiboot_module_t;

typedef struct __attribute__((packed)) {
    uint32_t size;
    uint32_t base_low;
    uint32_t base_high;
    uint32_t length_low;
    uint32_t length_high;
    uint32_t type;
} multiboot_mmap_entry_t;

/* Estructura Multiboot 1: mmap_length en offset 44,
   mmap_addr en offset 48. Tamaño total: 52 bytes. */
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
} multiboot_info_t;

_Static_assert(offsetof(multiboot_info_t, mmap_length) == 44,
               "Multiboot 1 mmap_length offset changed");
_Static_assert(offsetof(multiboot_info_t, mmap_addr) == 48,
               "Multiboot 1 mmap_addr offset changed");
_Static_assert(offsetof(multiboot_info_t, framebuffer_addr) == 88,
               "Multiboot 1 framebuffer address offset changed");
_Static_assert(sizeof(multiboot_info_t) == 116,
               "Multiboot 1 information structure size changed");

extern char kernel_end;

static uint32_t bitmap[PMM_MAX_FRAMES / 32];
static uint32_t managed_bitmap[PMM_MAX_FRAMES / 32];
static uint32_t reserved_bitmap[PMM_MAX_FRAMES / 32];

static uint32_t frame_count;
static uint32_t total_frames;
static uint32_t used_frames;
static uint32_t first_search_frame;

static uint32_t pmm_irq_save(void)
{
#ifdef NOVA_PMM_HOST_TEST
    return 0;
#else
    uint32_t flags;
    __asm__ volatile ("pushfl; popl %0; cli" : "=r"(flags) : : "memory");
    return flags;
#endif
}

static void pmm_irq_restore(uint32_t flags)
{
#ifndef NOVA_PMM_HOST_TEST
    if (flags & 0x200u) __asm__ volatile ("sti" : : : "memory");
#else
    (void)flags;
#endif
}

static int frame_test(uint32_t frame)
{
    if (frame >= frame_count) return 0;

    return (bitmap[frame / 32] &
            ((uint32_t)1 << (frame % 32))) != 0;
}

static int frame_managed(uint32_t frame)
{
    if (frame >= frame_count) return 0;

    return (managed_bitmap[frame / 32] &
            ((uint32_t)1 << (frame % 32))) != 0;
}

static int frame_reserved(uint32_t frame)
{
    if (frame >= frame_count) return 0;
    return (reserved_bitmap[frame / 32] & ((uint32_t)1 << (frame % 32))) != 0;
}

static void frame_set(uint32_t frame)
{
    if (frame < frame_count) {
        bitmap[frame / 32] |=
            (uint32_t)1 << (frame % 32);
    }
}

static void frame_clear(uint32_t frame)
{
    if (frame < frame_count) {
        bitmap[frame / 32] &=
            ~((uint32_t)1 << (frame % 32));
    }
}

/* Registra solamente páginas completamente contenidas
   dentro de una región de memoria disponible. */
static void mark_usable_range(uint64_t start, uint64_t end)
{
    if (start >= end || start >= PMM_MAX_MEMORY) return;

    if (end > PMM_MAX_MEMORY) {
        end = PMM_MAX_MEMORY;
    }

    uint64_t first = (start + PMM_PAGE_SIZE - 1u)
                     / PMM_PAGE_SIZE;
    uint64_t last = end / PMM_PAGE_SIZE;

    for (uint64_t frame = first; frame < last; frame++) {
        uint32_t f = (uint32_t)frame;
        uint32_t mask = (uint32_t)1 << (f % 32);

        if (!(managed_bitmap[f / 32] & mask)) {
            managed_bitmap[f / 32] |= mask;
            total_frames++;
        }

        frame_clear(f);
    }
}

/* Reserva páginas que ya pertenecen a la memoria administrada. */
static void reserve_range(uint64_t start, uint64_t length)
{
    if (length == 0 || start >= PMM_MAX_MEMORY) return;

    uint64_t end = start + length;

    if (end < start || end > PMM_MAX_MEMORY) {
        end = PMM_MAX_MEMORY;
    }

    uint64_t first = start / PMM_PAGE_SIZE;
    uint64_t last = (end + PMM_PAGE_SIZE - 1u)
                    / PMM_PAGE_SIZE;

    if (last > frame_count) last = frame_count;

    for (uint64_t frame = first; frame < last; frame++) {
        uint32_t f = (uint32_t)frame;

        if (frame_managed(f)) {
            uint32_t mask = (uint32_t)1 << (f % 32);
            if (!(reserved_bitmap[f / 32] & mask)) {
                reserved_bitmap[f / 32] |= mask;
                if (!frame_test(f)) {
                    frame_set(f);
                    used_frames++;
                }
            }
        }
    }
}

static void reset_bitmaps(void)
{
    total_frames = 0;
    used_frames = 0;
    first_search_frame = 0;

    for (uint32_t i = 0; i < PMM_MAX_FRAMES / 32; i++) {
        bitmap[i] = 0xFFFFFFFFu;
        managed_bitmap[i] = 0;
        reserved_bitmap[i] = 0;
    }
}

static void reserve_boot_string(uint32_t address)
{
    /* Bounding the reservation avoids scanning loader-owned text. */
    if (address) reserve_range(address, 4096u);
}

static void reserve_multiboot_modules(const multiboot_info_t* info)
{
    if (!(info->flags & MULTIBOOT_FLAG_MODULES) || info->mods_count == 0 ||
        info->mods_addr == 0) return;

    uint64_t table_bytes = (uint64_t)info->mods_count * sizeof(multiboot_module_t);
    uint64_t table_end = (uint64_t)info->mods_addr + table_bytes;
    if (table_end > 0x100000000ULL) return;
    reserve_range(info->mods_addr, table_bytes);

    for (uint32_t i = 0; i < info->mods_count; i++) {
        uint64_t address = (uint64_t)info->mods_addr +
                           (uint64_t)i * sizeof(multiboot_module_t);
        const multiboot_module_t* module =
            (const multiboot_module_t*)(uint32_t)address;
        if (module->end >= module->start) {
            reserve_range(module->start, module->end - module->start);
        }
        reserve_boot_string(module->string);
    }
}

static void reserve_multiboot_data(const multiboot_info_t* info)
{
    if (info->flags & MULTIBOOT_FLAG_DRIVES) {
        reserve_range(info->drives_addr, info->drives_length);
    }
    if (info->flags & MULTIBOOT_FLAG_CONFIG) reserve_boot_string(info->config_table);
    if (info->flags & MULTIBOOT_FLAG_APM) reserve_range(info->apm_table, 4096u);
    if (info->flags & MULTIBOOT_FLAG_VBE) {
        reserve_range(info->vbe_control_info, 512u);
        reserve_range(info->vbe_mode_info, 256u);
    }
    if (info->flags & MULTIBOOT_FLAG_FB) {
        uint64_t framebuffer_size = (uint64_t)info->framebuffer_pitch *
                                    info->framebuffer_height;
        reserve_range(info->framebuffer_addr, framebuffer_size);
    }

    if (info->flags & MULTIBOOT_FLAG_ELF) {
        uint64_t bytes = (uint64_t)info->syms[0] * info->syms[1];
        reserve_range(info->syms[2], bytes);
    } else if (info->flags & MULTIBOOT_FLAG_AOUT) {
        uint64_t bytes = (uint64_t)info->syms[0] + info->syms[1];
        reserve_range(info->syms[2], bytes);
    }
}

void pmm_init(uint32_t multiboot_info_address)
{
    frame_count = PMM_MAX_FRAMES;
    reset_bitmaps();

    if (multiboot_info_address == 0) {
        return;
    }

    multiboot_info_t* info =
        (multiboot_info_t*)multiboot_info_address;

    int map_valid = 0;

    if ((info->flags & MULTIBOOT_FLAG_MMAP) &&
        info->mmap_addr != 0 &&
        info->mmap_length >= sizeof(uint32_t)) {

        uint64_t offset = info->mmap_addr;
        uint64_t end = offset + info->mmap_length;

        if (end >= offset && end <= 0x100000000ULL) {
            map_valid = 1;

            while (offset < end) {
                uint64_t remaining = end - offset;

                if (remaining < sizeof(uint32_t) ||
                    offset > 0xFFFFFFFFULL) {
                    map_valid = 0;
                    break;
                }

                multiboot_mmap_entry_t* entry =
                    (multiboot_mmap_entry_t*)(uint32_t)offset;

                uint32_t entry_size = entry->size;

                if (entry_size < 20u ||
                    (uint64_t)entry_size + 4u > remaining) {
                    map_valid = 0;
                    break;
                }

                uint64_t base =
                    ((uint64_t)entry->base_high << 32) |
                    entry->base_low;

                uint64_t length =
                    ((uint64_t)entry->length_high << 32) |
                    entry->length_low;

                if (entry->type == 1 && length != 0) {
                    uint64_t region_end = base + length;

                    if (region_end < base) {
                        region_end = UINT64_MAX;
                    }

                    mark_usable_range(base, region_end);
                }

                offset += (uint64_t)entry_size + 4u;
            }
        }
    }

    /* Si el mapa estaba mal formado, no confiamos en sus datos. */
    if (!map_valid) {
        reset_bitmaps();

        if (info->flags & MULTIBOOT_FLAG_MEMORY) {
            uint64_t total_bytes =
                1024ULL * 1024ULL +
                (uint64_t)info->mem_upper * 1024ULL;

            if (total_bytes > PMM_MAX_MEMORY) {
                total_bytes = PMM_MAX_MEMORY;
            }

            mark_usable_range(1024ULL * 1024ULL, total_bytes);
        }
    }

    /* Memoria baja reservada para BIOS y estructuras del sistema. */
    reserve_range(0, 1024ULL * 1024ULL);

    /* Imagen del kernel y sus secciones. */
    uint64_t kernel_start = 0x100000ULL;
    uint64_t kernel_finish = (uint32_t)&kernel_end;

    if (kernel_finish > kernel_start) {
        reserve_range(kernel_start,
                      kernel_finish - kernel_start);
    }

    /* Estructura Multiboot 1. */
    reserve_range(multiboot_info_address,
                  sizeof(multiboot_info_t));

    /* Mapa de memoria Multiboot. */
    if (map_valid && info->mmap_length != 0) {
        reserve_range(info->mmap_addr, info->mmap_length);
    }

    if (info->flags & MULTIBOOT_FLAG_CMDLINE) reserve_boot_string(info->cmdline);
    if (info->flags & MULTIBOOT_FLAG_LOADER) reserve_boot_string(info->boot_loader_name);
    reserve_multiboot_modules(info);
    reserve_multiboot_data(info);

    /* La primera página física nunca debe entregarse. */
    first_search_frame = 0;
    while (first_search_frame < frame_count &&
           (!frame_managed(first_search_frame) ||
            frame_test(first_search_frame))) {
        first_search_frame++;
    }
}

uint32_t pmm_alloc_frame(void)
{
    uint32_t flags = pmm_irq_save();
    for (uint32_t frame = first_search_frame;
         frame < frame_count;
         frame++) {

        if (frame_managed(frame) && !frame_test(frame)) {
            frame_set(frame);
            used_frames++;

            uint32_t address = frame * PMM_PAGE_SIZE;

            first_search_frame = frame + 1;
            pmm_irq_restore(flags);
            return address;
        }
    }

    pmm_irq_restore(flags);
    return 0;
}

void pmm_free_frame(uint32_t address)
{
    if ((address % PMM_PAGE_SIZE) != 0) return;

    uint32_t flags = pmm_irq_save();
    uint32_t frame = address / PMM_PAGE_SIZE;

    if (!frame_managed(frame) || frame_reserved(frame) || !frame_test(frame)) {
        pmm_irq_restore(flags);
        return;
    }

    frame_clear(frame);

    if (used_frames > 0) {
        used_frames--;
    }

    if (frame < first_search_frame) {
        first_search_frame = frame;
    }
    pmm_irq_restore(flags);
}

uint32_t pmm_total_bytes(void)
{
    return total_frames * PMM_PAGE_SIZE;
}

uint32_t pmm_used_bytes(void)
{
    return used_frames * PMM_PAGE_SIZE;
}

uint32_t pmm_free_bytes(void)
{
    return (total_frames - used_frames) * PMM_PAGE_SIZE;
}

int pmm_frame_is_managed(uint32_t address)
{
    if ((address & (PMM_PAGE_SIZE - 1u)) != 0) return 0;
    return frame_managed(address / PMM_PAGE_SIZE);
}

int pmm_frame_is_allocated(uint32_t address)
{
    if ((address & (PMM_PAGE_SIZE - 1u)) != 0) return 0;
    uint32_t frame = address / PMM_PAGE_SIZE;
    return frame_managed(frame) && frame_test(frame) && !frame_reserved(frame);
}

int pmm_frame_is_reserved(uint32_t address)
{
    if ((address & (PMM_PAGE_SIZE - 1u)) != 0) return 0;
    return frame_reserved(address / PMM_PAGE_SIZE);
}
