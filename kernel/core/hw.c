#include <kernel.h>

char ata_model[64] = "unknown ATA device";
u32 ata_sectors = 0;

static u64 detected_ram(void)
{
    u64 total = 0;
    if (!boot_info || !boot_info->e820_count) return 0;
    e820_entry_t *e = (e820_entry_t *)(u32)boot_info->e820_ptr;
    for (u32 i = 0; i < boot_info->e820_count; i++) {
        if (e[i].type == 1) {
            u64 len = e[i].len_lo | ((u64)e[i].len_hi << 32);
            total += len;
        }
    }
    if (!total && boot_info->mem_upper) total = (u64)boot_info->mem_upper * 1024;
    return total;
}

void hardware_probe(void)
{
    u64 ram = detected_ram();
    kprintf("\n");
    kprintf("  CPU      : %s %s\n", cpuinfo.vendor, cpuinfo.brand);
    kprintf("             family %d model %d stepping %d, ~%d MHz\n",
            cpuinfo.family, cpuinfo.model, cpuinfo.stepping, cpuinfo.bogomips);
    kprintf("  RAM      : %d MiB usable\n", (u32)(ram / (1024 * 1024)));
    kprintf("  GPU      : %s [%04x:%04x]\n", gpu_name, gpu_vendor_id, gpu_device_id);
    kprintf("  Display  : VGA text mode 80x25%s\n",
            boot_info && boot_info->vbe_present ? ", VBE 2.0 available" : "");
    kprintf("  Disk     : %s (%d sectors)\n", ata_model, ata_sectors);
    kprintf("  Network  : %s\n\n", netif.present ? "Intel E1000 detected" : "no supported NIC");

    log_printf("hw: ram=%dMiB gpu=%04x:%04x vbe=%d disk=%s",
               (u32)(ram / (1024 * 1024)), gpu_vendor_id, gpu_device_id,
               boot_info ? boot_info->vbe_present : 0, ata_model);
}
