#include <kernel.h>

#define PD_ADDR ((volatile u32 *)0x0000A000)
#define PT_ADDR ((volatile u32 *)0x0000B000)

void paging_init(boot_info_t *bi)
{
    (void)bi;
    memset((void *)PD_ADDR, 0, 4096);
    memset((void *)PT_ADDR, 0, 4096);

    PD_ADDR[0] = ((u32)PT_ADDR) | 0x07;     /* present, writable, user */
    for (u32 i = 0; i < 1024; i++)
        PT_ADDR[i] = (i * 4096) | 0x07;     /* identity map first 4 MiB */

    __asm__ volatile (
        "mov %0, %%eax\n"
        "mov %%eax, %%cr3\n"
        "mov %%cr0, %%eax\n"
        "or $0x80000000, %%eax\n"
        "mov %%eax, %%cr0\n"
        : : "r"((u32)PD_ADDR) : "eax"
    );
    log_printf("paging: enabled, identity mapping 0-4 MiB, CR3=%p", (u32)PD_ADDR);
}

void paging_map_mmio(u32 phys, u32 size)
{
    u32 start = phys & 0xFFFFF000;
    u32 end = (phys + size + 4095) & 0xFFFFF000;
    for (u32 p = start; p < end; p += 4096) {
        u32 pde = p >> 22;
        if (!(PD_ADDR[pde] & 0x01)) {
            u32 pt = pmm_alloc_page();
            PD_ADDR[pde] = pt | 0x07;
        }
        volatile u32 *pt = (volatile u32 *)(PD_ADDR[pde] & 0xFFFFF000);
        pt[(p >> 12) & 0x3FF] = p | 0x03;   /* supervisor, read/write */
    }
    __asm__ volatile (
        "mov %%cr3, %%eax\n"
        "mov %%eax, %%cr3\n"
        : : : "eax"
    );
}
