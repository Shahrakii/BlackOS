#ifndef BLACKOS_IO_H
#define BLACKOS_IO_H
#include <types.h>

static inline void outb(u16 port, u8 val)
{
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline u8 inb(u16 port)
{
    u8 ret;
    __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static inline void outw(u16 port, u16 val)
{
    __asm__ volatile ("outw %0, %1" : : "a"(val), "Nd"(port));
}

static inline u16 inw(u16 port)
{
    u16 ret;
    __asm__ volatile ("inw %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static inline void outl(u16 port, u32 val)
{
    __asm__ volatile ("outl %0, %1" : : "a"(val), "Nd"(port));
}

static inline u32 inl(u16 port)
{
    u32 ret;
    __asm__ volatile ("inl %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static inline void cli(void) { __asm__ volatile ("cli"); }
static inline void sti(void) { __asm__ volatile ("sti"); }
static inline void hlt(void) { __asm__ volatile ("hlt"); }
static inline void pause(void) { __asm__ volatile ("pause"); }
static inline void io_wait(void) { outb(0x80, 0); }

typedef struct {
    u32 eax, ebx, ecx, edx;
} cpuid_regs_t;

static inline void cpuid(u32 leaf, cpuid_regs_t *r)
{
    __asm__ volatile ("cpuid" : "=a"(r->eax), "=b"(r->ebx), "=c"(r->ecx), "=d"(r->edx)
                     : "a"(leaf), "c"(0));
}

static inline u64 rdtsc(void)
{
    u32 lo, hi;
    __asm__ volatile ("rdtsc" : "=a"(lo), "=d"(hi));
    return ((u64)hi << 32) | lo;
}

static inline void lgdt(void *gdtr) { __asm__ volatile ("lgdt %0" : : "m"(*(u8 *)gdtr)); }
static inline void lidt(void *idtr) { __asm__ volatile ("lidt %0" : : "m"(*(u8 *)idtr)); }

#endif
