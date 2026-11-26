#include <kernel.h>

boot_info_t *boot_info;

/* Layout must match the fields written by boot/stage2.asm. */
_Static_assert(__builtin_offsetof(boot_info_t, magic) == 0x00, "boot magic");
_Static_assert(__builtin_offsetof(boot_info_t, e820_count) == 0x0C, "e820 count");
_Static_assert(__builtin_offsetof(boot_info_t, e820_ptr) == 0x10, "e820 pointer");
_Static_assert(__builtin_offsetof(boot_info_t, vbe_mem) == 0x28, "vbe memory");
_Static_assert(__builtin_offsetof(boot_info_t, kernel_sectors) == 0x30, "kernel size");

void print_banner(void)
{
    vga_setcolor(VGA_ATTR_HEADING);
    kprintf("\n  +------------------------------------------------------+\n");
    kprintf("  |                 b l a c k O S   0 . 1                 |\n");
    kprintf("  |      a minimal terminal OS written from scratch      |\n");
    kprintf("  +------------------------------------------------------+\n");
    vga_setcolor(VGA_ATTR_DEFAULT);
}

void kernel_main(void)
{
    idt_init();                  /* install exception handlers early */
    gdt_init();
    serial_init();
    log_init();
    vga_init();

    boot_info = (boot_info_t *)(u32)boot_info_ptr;
    if (!boot_info || boot_info->magic != BOOT_MAGIC) {
        vga_setcolor(VGA_ATTR_ERROR);
        kprintf("blackOS: invalid boot information from stage 2 (got %p)\n",
                boot_info ? boot_info->magic : 0);
        cli();
        for (;;) hlt();
    }

    log_printf("blackOS kernel entry at 0x10000, boot info at %p", (u32)boot_info);
    print_banner();
    kprintf("  Starting kernel services...\n");

    pic_init();
    pit_init(100);
    pmm_init(boot_info);
    paging_init(boot_info);
    heap_init();

    cpu_detect();
    pci_init();
    rtc_init();
    keyboard_init();
    ata_init();
    fs_init();
    config_load();
    net_init();
    hardware_probe();

    syscall_init();
    shell_init();
    task_init();

    log_printf("boot: kernel initialization complete");
    kprintf("  Press any key at the login prompt.\n");
    task_schedule();               /* hand control to the shell task */
    for (;;) hlt();                /* only reached if all tasks exit */
}
