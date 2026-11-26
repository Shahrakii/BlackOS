#include <kernel.h>

#define IDT_ENTRIES 256

typedef struct {
    u16 base_low;
    u16 sel;
    u8 zero;
    u8 flags;
    u16 base_high;
} __attribute__((packed)) idt_entry_t;

typedef struct {
    u16 limit;
    u32 base;
} __attribute__((packed)) idtr_t;

#define D(n) extern void isr##n(void);
D(0) D(1) D(2) D(3) D(4) D(5) D(6) D(7)
D(8) D(9) D(10) D(11) D(12) D(13) D(14) D(15)
D(16) D(17) D(18) D(19) D(20) D(21) D(22) D(23)
D(24) D(25) D(26) D(27) D(28) D(29) D(30) D(31)
D(32) D(33) D(34) D(35) D(36) D(37) D(38) D(39)
D(40) D(41) D(42) D(43) D(44) D(45) D(46) D(47)
extern void isr128(void);
#undef D

static idt_entry_t idt[IDT_ENTRIES];
static idtr_t idtr;

static void set_gate(u8 num, u32 handler, u8 flags)
{
    idt[num].base_low = (u16)(handler & 0xFFFF);
    idt[num].base_high = (u16)((handler >> 16) & 0xFFFF);
    idt[num].sel = 0x08;
    idt[num].zero = 0;
    idt[num].flags = flags;
}

#define SET(n) set_gate(n, (u32)isr##n, 0x8E)
void idt_init(void)
{
    /* idt[] lives in BSS and was zeroed by _start - no memset needed */
    SET(0); SET(1); SET(2); SET(3); SET(4); SET(5); SET(6); SET(7);
    SET(8); SET(9); SET(10); SET(11); SET(12); SET(13); SET(14); SET(15);
    SET(16); SET(17); SET(18); SET(19); SET(20); SET(21); SET(22); SET(23);
    SET(24); SET(25); SET(26); SET(27); SET(28); SET(29); SET(30); SET(31);
    SET(32); SET(33); SET(34); SET(35); SET(36); SET(37); SET(38); SET(39);
    SET(40); SET(41); SET(42); SET(43); SET(44); SET(45); SET(46); SET(47);
    set_gate(128, (u32)isr128, 0xEE);

    idtr.limit = sizeof(idt) - 1;
    idtr.base = (u32)&idt;
    lidt(&idtr);
    log_printf("idt: 256 gates installed (IRQ 0-15 at 32-47, syscall 0x80)");
}
#undef SET

static const char *exception_name(u32 n)
{
    static const char *names[] = {
        "divide by zero", "debug", "non-maskable interrupt", "breakpoint",
        "overflow", "bound range", "invalid opcode", "FPU absent",
        "double fault", "coprocessor segment overrun", "invalid TSS",
        "segment not present", "stack fault", "general protection",
        "page fault", "reserved", "FPU error", "alignment check",
        "machine check", "SIMD error", "virtualization error", "reserved"
    };
    return n < ARRAY_SIZE(names) ? names[n] : "unknown exception";
}

void isr_handler(registers_t *r)
{
    if (r->int_no == 32) {
        ticks++;
        if (current_task) current_task->ticks++;
        task_schedule();
    } else if (r->int_no == 33) {
        keyboard_handler();
    } else if (r->int_no == 128) {
        syscall_handler(r);
    } else if (r->int_no < 32) {
        cli();
        kprintf("\n");
        panic("CPU exception %d (%s) at eip=%p, code=%d",
              r->int_no, exception_name(r->int_no), r->eip, r->err_code);
    }
    if (r->int_no >= 32 && r->int_no < 48) pic_eoi((u8)(r->int_no - 32));
}
