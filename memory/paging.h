#ifndef NOVA_PAGING_H
#define NOVA_PAGING_H

#include <stdint.h>

void paging_init(void);
void paging_map_page(uint32_t virtual_address, uint32_t physical_address, uint32_t flags);

#endif
