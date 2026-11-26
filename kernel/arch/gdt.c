#include <kernel.h>

typedef struct {
    u16 limit;
    u32 base;
} __attribute__((packed)) gdtr_t;

typedef struct {
    u32 prev;
    u32 esp0, ss0, esp1, ss1, esp2, ss2;
    u32 cr3, eip, eflags;
    u32 eax, ecx, edx, ebx, esp, ebp, esi, edi;
    u16 es, cs, ss, ds, fs, gs, ldt;
    u16 iomap;
} __attribute__((packed)) tss_t;

static u64 gdt[7];
static gdtr_t gdtr;
static tss_t tss;

#define GDT_ENT(base, limit, access, flags)                    \
    (((u64)(limit & 0xFFFF)) | (((u64)(base & 0xFFFF)) << 16) | \
     (((u64)((base >> 16) & 0xFF)) << 32) | (((u64)(access)) << 40) | \
     (((u64)((limit >> 16) & 0x0F)) << 48) | (((u64)(flags & 0x0F)) << 52) | \
     (((u64)((base >> 24) & 0xFF)) << 56))

void gdt_init(void)
{
    gdt[0] = 0;
    gdt[1] = GDT_ENT(0, 0xFFFFF, 0x9A, 0x0C);  /* kernel code  0x08 */
    gdt[2] = GDT_ENT(0, 0xFFFFF, 0x92, 0x0C);  /* kernel data  0x10 */
    gdt[3] = GDT_ENT(0, 0xFFFFF, 0xFA, 0x0C);  /* user code    0x1B */
    gdt[4] = GDT_ENT(0, 0xFFFFF, 0xF2, 0x0C);  /* user data    0x23 */

    u32 tss_addr = (u32)&tss;
    u32 tss_lim = sizeof(tss) - 1;
    gdt[5] = GDT_ENT(tss_addr, tss_lim, 0x89, 0x00);
    gdt[6] = GDT_ENT(0, 0, 0, 0);

    memset(&tss, 0, sizeof(tss));
    tss.esp0 = 0x00300000;
    tss.ss0 = 0x10;
    tss.cs = 0x08;
    tss.ds = tss.es = tss.fs = tss.gs = tss.ss = 0x10;
    tss.iomap = sizeof(tss);

    gdtr.limit = sizeof(gdt) - 1;
    gdtr.base = (u32)&gdt;
    lgdt(&gdtr);

    __asm__ volatile (
        "mov $0x10, %%ax\n"
        "mov %%ax, %%ds\n"
        "mov %%ax, %%es\n"
        "mov %%ax, %%fs\n"
        "mov %%ax, %%gs\n"
        "mov %%ax, %%ss\n"
        "ltr %w0\n"
        : : "r"((u16)0x28) : "eax"
    );

    log_printf("gdt: 7 descriptors, TSS loaded (esp0=%p)", tss.esp0);
}
