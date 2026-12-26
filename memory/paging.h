#ifndef NOVA_PAGING_H
#define NOVA_PAGING_H

#include <stdint.h>

#define PAGING_PAGE_PRESENT 0x01u
#define PAGING_PAGE_WRITE   0x02u
#define PAGING_IDENTITY_LIMIT (64u * 1024u * 1024u)
#define PAGING_SELF_TEST_OK 1

void paging_init(void);
int paging_map_page(uint32_t virtual_address, uint32_t physical_address, uint32_t flags);
int paging_unmap_page(uint32_t virtual_address);
int paging_get_mapping(uint32_t virtual_address, uint32_t* physical_address,
                       uint32_t* flags);
int paging_self_test(void);

#endif
