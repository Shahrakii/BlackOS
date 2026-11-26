#include <kernel.h>

cpuinfo_t cpuinfo;

static void cpuid_string(u32 leaf, char *out)
{
    cpuid_regs_t r;
    for (u32 i = 0; i < 3; i++) {
        cpuid(leaf + i, &r);
        memcpy(out + i * 16, &r, 16);
    }
    out[47] = 0;
    while (*out == ' ') out++;
}

void cpu_detect(void)
{
    cpuid_regs_t r;
    memset(&cpuinfo, 0, sizeof(cpuinfo));
    cpuid(0, &r);
    u32 max_leaf = r.eax;
    memcpy(cpuinfo.vendor, &r.ebx, 4);
    memcpy(cpuinfo.vendor + 4, &r.edx, 4);
    memcpy(cpuinfo.vendor + 8, &r.ecx, 4);
    cpuinfo.vendor[12] = 0;
    cpuinfo.cpuid = max_leaf > 0;

    if (max_leaf >= 1) {
        cpuid(1, &r);
        cpuinfo.stepping = r.eax & 0x0F;
        cpuinfo.model = (r.eax >> 4) & 0x0F;
        cpuinfo.family = (r.eax >> 8) & 0x0F;
        if (cpuinfo.family == 0x0F) cpuinfo.family += ((r.eax >> 20) & 0xFF);
        cpuinfo.bogomips = 0;
    }

    cpuid(0x80000000, &r);
    if (r.eax >= 0x80000004) cpuid_string(0x80000002, cpuinfo.brand);

    /* measure a short busy loop against the PIT */
    u32 start = ticks;
    u64 t0 = rdtsc();
    while ((u32)(ticks - start) < 10) pause();
    u64 t1 = rdtsc();
    cpuinfo.bogomips = (u32)((t1 - t0) / 100000ULL);

    log_printf("cpu: %s (%s), family %d model %d stepping %d, ~%d MHz",
               cpuinfo.vendor, cpuinfo.brand, cpuinfo.family,
               cpuinfo.model, cpuinfo.stepping, cpuinfo.bogomips);
}
