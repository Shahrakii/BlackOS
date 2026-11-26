#include <kernel.h>

void panic(const char *fmt, ...)
{
    cli();
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    kvprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    vga_setcolor(0x4F);
    vga_clear(0x4F);
    vga_setcolor(0x1F);
    kprintf("\n\n  KERNEL PANIC\n\n");
    kprintf("  %s\n\n", msg);
    kprintf("  System halted. Check blackos-serial.log for details.\n");
    log_printf("KERNEL BUG: PANIC: %s", msg);
    serial_puts("  registers: ");
    for (;;) hlt();
}
