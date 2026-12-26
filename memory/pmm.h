#ifndef NOVA_PMM_H
#define NOVA_PMM_H

#include <stdint.h>

#define PMM_PAGE_SIZE 4096u

void pmm_init(uint32_t multiboot_info_address);
uint32_t pmm_alloc_frame(void);
void pmm_free_frame(uint32_t address);
uint32_t pmm_total_bytes(void);
uint32_t pmm_used_bytes(void);
uint32_t pmm_free_bytes(void);
int pmm_frame_is_managed(uint32_t address);
int pmm_frame_is_allocated(uint32_t address);
int pmm_frame_is_reserved(uint32_t address);

#endif
