#include <kernel.h>

static u8 cmos_read(u8 index)
{
    outb(0x70, index);
    io_wait();
    return inb(0x71);
}

static bool bcd;

void rtc_init(void)
{
    u8 status = cmos_read(0x0B);
    bcd = !(status & 0x04);
    log_printf("rtc: %s mode, century register %d",
               bcd ? "BCD" : "binary", 0x32);
}

static u8 convert(u8 v)
{
    if (!bcd) return v;
    return (u8)(((v >> 4) * 10) + (v & 0x0F));
}

void rtc_read(u8 *hour, u8 *min, u8 *sec, u8 *day, u8 *mon, u16 *year)
{
    *sec = convert(cmos_read(0x00));
    *min = convert(cmos_read(0x02));
    *hour = convert(cmos_read(0x04));
    *day = convert(cmos_read(0x07));
    *mon = convert(cmos_read(0x08));
    u16 y = convert(cmos_read(0x09));
    u16 century = convert(cmos_read(0x32));
    *year = (u16)(y + century * 100);
    if (*year < 2000) *year += 100;
}
