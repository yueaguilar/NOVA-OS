#ifndef NOVA_HEAP_H
#define NOVA_HEAP_H

#include <stdint.h>

void heap_init(void);
void* kmalloc(uint32_t size);
void kfree(void* address);
uint32_t heap_used_bytes(void);
uint32_t heap_free_bytes(void);

#endif
