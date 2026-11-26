#include <kernel.h>

void pit_init(u32 hz)
{
    u32 divisor = 1193182 / hz;
    outb(0x43, 0x36);                     /* channel 0, rate generator */
    outb(0x40, (u8)(divisor & 0xFF));
    outb(0x40, (u8)((divisor >> 8) & 0xFF));
    log_printf("pit: channel 0 at %d Hz (divisor %d)", hz, divisor);
}
