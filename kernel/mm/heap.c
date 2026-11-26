#include <kernel.h>

#define HEAP_SIZE (112 * 1024)     /* keeps kernel BSS below 640 KiB */
#define HEAP_ALIGN 16

typedef struct block_header {
    u32 size;                 /* payload size */
    u32 free;
    struct block_header *next;
} block_t;

static u8 heap_memory[HEAP_SIZE] __attribute__((aligned(16)));
static block_t *heap_start;
static u32 heap_used_bytes;

static u32 align_up(u32 v, u32 a)
{
    return (v + a - 1) & ~(a - 1);
}

void heap_init(void)
{
    heap_start = (block_t *)heap_memory;
    heap_start->size = HEAP_SIZE - sizeof(block_t);
    heap_start->free = 1;
    heap_start->next = NULL;
    heap_used_bytes = 0;
    log_printf("heap: %d KiB static arena at %p", HEAP_SIZE / 1024, (u32)heap_memory);
}

void *kmalloc(u32 size)
{
    if (!size) size = 1;
    size = align_up(size, HEAP_ALIGN);
    for (block_t *b = heap_start; b; b = b->next) {
        if (!b->free || b->size < size) continue;
        u32 remaining = b->size - size;
        if (remaining >= sizeof(block_t) + HEAP_ALIGN) {
            block_t *nb = (block_t *)((u8 *)b + sizeof(block_t) + size);
            nb->size = remaining - sizeof(block_t);
            nb->free = 1;
            nb->next = b->next;
            b->next = nb;
            b->size = size;
        }
        b->free = 0;
        heap_used_bytes += size + sizeof(block_t);
        return (u8 *)b + sizeof(block_t);
    }
    return NULL;
}

void kfree(void *ptr)
{
    if (!ptr) return;
    block_t *b = (block_t *)((u8 *)ptr - sizeof(block_t));
    b->free = 1;
    heap_used_bytes -= b->size + sizeof(block_t);
    if (b->next && b->next->free) {
        block_t *n = b->next;
        b->size += sizeof(block_t) + n->size;
        b->next = n->next;
    }
}

u32 heap_used(void) { return heap_used_bytes; }
