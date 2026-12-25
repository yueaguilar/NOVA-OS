#include "heap.h"

#define HEAP_SIZE (1024u * 1024u)
#define HEAP_ALIGNMENT 4u

typedef struct heap_block {
    uint32_t size;
    uint32_t in_use;
    struct heap_block* next;
} heap_block_t;

static uint8_t heap_storage[HEAP_SIZE] __attribute__((aligned(16)));
static heap_block_t* heap_start;
static uint32_t heap_used;

static uint32_t align_up(uint32_t value)
{
    return (value + HEAP_ALIGNMENT - 1u) & ~(HEAP_ALIGNMENT - 1u);
}

void heap_init(void)
{
    heap_start = (heap_block_t*)heap_storage;
    heap_start->size = HEAP_SIZE - sizeof(heap_block_t);
    heap_start->in_use = 0;
    heap_start->next = 0;
    heap_used = 0;
}

void* kmalloc(uint32_t size)
{
    if (size == 0) return 0;

    size = align_up(size);
    heap_block_t* block = heap_start;

    while (block) {
        if (!block->in_use && block->size >= size) {
            if (block->size >= size + sizeof(heap_block_t) + HEAP_ALIGNMENT) {
                heap_block_t* next =
                    (heap_block_t*)((uint8_t*)block + sizeof(heap_block_t) + size);
                next->size = block->size - size - sizeof(heap_block_t);
                next->in_use = 0;
                next->next = block->next;

                block->size = size;
                block->next = next;
            }

            block->in_use = 1;
            heap_used += block->size;
            return (void*)((uint8_t*)block + sizeof(heap_block_t));
        }

        block = block->next;
    }

    return 0;
}

void kfree(void* address)
{
    if (!address) return;

    heap_block_t* block =
        (heap_block_t*)((uint8_t*)address - sizeof(heap_block_t));

    if (!block->in_use) return;

    block->in_use = 0;
    heap_used -= block->size;

    if (block->next && !block->next->in_use) {
        block->size += sizeof(heap_block_t) + block->next->size;
        block->next = block->next->next;
    }

    heap_block_t* previous = heap_start;
    while (previous && previous->next != block) {
        previous = previous->next;
    }

    if (previous && !previous->in_use) {
        previous->size += sizeof(heap_block_t) + block->size;
        previous->next = block->next;
    }
}

uint32_t heap_used_bytes(void)
{
    return heap_used;
}

uint32_t heap_free_bytes(void)
{
    return HEAP_SIZE - sizeof(heap_block_t) - heap_used;
}
