#include <kernel.h>

#define LOG_SLOTS 256
#define LOG_WIDTH 180

static char log_ring[LOG_SLOTS][LOG_WIDTH];
static u32 log_head;
static u32 log_count;

void log_init(void)
{
    /* log_ring is in BSS, already zeroed by _start */
    log_head = 0;
    log_count = 0;
}

static void store_line(const char *s)
{
    char *dst = log_ring[log_head];
    u32 n = 0;
    while (*s && n < LOG_WIDTH - 1) {
        if (*s != '\n' && *s != '\r') dst[n++] = *s;
        s++;
    }
    dst[n] = 0;
    log_head = (log_head + 1) % LOG_SLOTS;
    if (log_count < LOG_SLOTS) log_count++;
}

void log_puts(const char *s)
{
    store_line(s);
    serial_puts("[kernel] ");
    serial_puts(s);
    if (!s[0] || s[strlen(s) - 1] != '\n') serial_putc('\n');
}

void log_printf(const char *fmt, ...)
{
    char tmp[512];
    va_list ap;
    va_start(ap, fmt);
    kvprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    log_puts(tmp);
}

void log_dump(u32 lines)
{
    if (lines == 0 || lines > log_count) lines = log_count;
    u32 start = (log_head + LOG_SLOTS - lines) % LOG_SLOTS;
    for (u32 i = 0; i < lines; i++) {
        kprintf("%s\n", log_ring[(start + i) % LOG_SLOTS]);
    }
}
