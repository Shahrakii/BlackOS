#include <kernel.h>

#define MAX_PAGES 32768              /* 128 MiB bitmap limit */
#define PAGE_SIZE 4096

static u8 page_map[MAX_PAGES / 8];   /* 1 = used, 0 = free */
u32 total_ram_pages;
u32 free_ram_pages;

static void mark_used(u32 page)
{
    if (page >= MAX_PAGES) return;
    page_map[page / 8] |= (u8)(1 << (page % 8));
}

static void mark_free(u32 page)
{
    if (page >= MAX_PAGES) return;
    page_map[page / 8] &= (u8)~(1 << (page % 8));
}

static bool is_free(u32 page)
{
    if (page >= MAX_PAGES) return false;
    return !(page_map[page / 8] & (1 << (page % 8)));
}

void pmm_init(boot_info_t *bi)
{
    memset(page_map, 0xFF, sizeof(page_map));   /* everything starts used */
    total_ram_pages = 0;

    if (bi && bi->e820_count && bi->e820_ptr) {
        e820_entry_t *e = (e820_entry_t *)(u32)bi->e820_ptr;
        for (u32 i = 0; i < bi->e820_count && i < 32; i++) {
            if (e[i].type != 1) continue;
            u64 base = e[i].base_lo | ((u64)e[i].base_hi << 32);
            u64 len = e[i].len_lo | ((u64)e[i].len_hi << 32);
            u64 end = base + len;
            if (end > (u64)MAX_PAGES * PAGE_SIZE) end = (u64)MAX_PAGES * PAGE_SIZE;
            if (base < 0x100000) base = 0x100000;
            if (end / PAGE_SIZE > total_ram_pages) total_ram_pages = (u32)(end / PAGE_SIZE);
            for (u64 p = base / PAGE_SIZE; p < end / PAGE_SIZE; p++)
                mark_free((u32)p);
        }
    }
    if (!total_ram_pages && bi && bi->mem_upper) {
        u32 pages = bi->mem_upper * 256;
        if (pages > MAX_PAGES) pages = MAX_PAGES;
        for (u32 p = 256; p < pages; p++) mark_free(p);
    }

    /* reserve conventional memory, boot info, kernel image and heap */
    u32 reserve_to = ((u32)&_kernel_end + PAGE_SIZE - 1) / PAGE_SIZE;
    for (u32 p = 0; p <= reserve_to; p++) mark_used(p);
    for (u32 p = 0x9; p <= 0xA; p++) mark_used(p);   /* PD/PT for paging */
    for (u32 p = 0x300; p <= 0x30F; p++) mark_used(p); /* main kernel stack */

    free_ram_pages = 0;
    for (u32 p = 0; p < MAX_PAGES; p++) if (is_free(p)) free_ram_pages++;
    if (!total_ram_pages && bi && bi->mem_upper)
        total_ram_pages = bi->mem_upper * 256;

    log_printf("pmm: %d pages tracked (%d free, %d KiB usable)",
               total_ram_pages, free_ram_pages, total_ram_pages * 4);
    /* pages * 4 KiB = KiB of RAM */
}

u32 pmm_alloc_page(void)
{
    for (u32 p = 0; p < MAX_PAGES; p++) {
        if (is_free(p)) {
            mark_used(p);
            free_ram_pages--;
            memset((void *)(p * PAGE_SIZE), 0, PAGE_SIZE);
            return p * PAGE_SIZE;
        }
    }
    panic("pmm: out of physical memory");
    return 0;
}

u32 pmm_total_pages(void) { return total_ram_pages; }
u32 pmm_free_pages(void) { return free_ram_pages; }
