#include <kernel.h>

u32 gpu_vendor_id, gpu_device_id;
char gpu_name[64];

u32 pci_read32(u32 addr, u8 offset)
{
    outl(0xCF8, 0x80000000 | addr | (offset & 0xFC));
    return inl(0xCFC);
}

void pci_write32(u32 addr, u8 offset, u32 value)
{
    outl(0xCF8, 0x80000000 | addr | (offset & 0xFC));
    outl(0xCFC, value);
}

static const char *class_name(u8 cls, u8 sub)
{
    if (cls == 0x03) return "VGA display controller";
    if (cls == 0x02) return "network controller";
    if (cls == 0x01) return "mass storage controller";
    if (cls == 0x06) return "bridge";
    if (cls == 0x0C) return "serial bus controller";
    (void)sub;
    return "other";
}

void pci_show(void)
{
    out_printf("Bus  Dev  Func  Vendor  Device  Class\n");
    for (u32 slot = 0; slot < 32; slot++) {
        u32 addr = slot << 11;
        u32 id = pci_read32(addr, 0);
        u16 vid = id & 0xFFFF, did = (id >> 16) & 0xFFFF;
        if (!vid || vid == 0xFFFF) continue;
        u32 cc = pci_read32(addr, 8);
        out_printf(" %02x   %02x     %x    %04x    %04x    %02x.%02x\n",
                   0, slot, 0, vid, did, (u8)(cc >> 24), (u8)(cc >> 16));
    }
    if (gpu_vendor_id)
        out_printf("\nDisplay adapter: %s [%04x:%04x]\n",
                   gpu_name, gpu_vendor_id, gpu_device_id);
}

void pci_init(void)
{
    gpu_vendor_id = gpu_device_id = 0;
    strcpy(gpu_name, "unknown VGA controller");

    for (u32 slot = 0; slot < 32; slot++) {
        u32 addr = (slot << 11);
        u32 id = pci_read32(addr, 0);
        u16 vid = id & 0xFFFF, did = (id >> 16) & 0xFFFF;
        if (!vid || vid == 0xFFFF) continue;
        u32 cc = pci_read32(addr, 8);
        u8 cls = (u8)(cc >> 24), sub = (u8)(cc >> 16);
        log_printf("pci: %02x:%02x.%x vendor=%04x device=%04x class=%02x.%02x (%s)",
                   0, slot, 0, vid, did, cls, sub, class_name(cls, sub));
        if (cls == 0x03 && !gpu_vendor_id) {
            gpu_vendor_id = vid;
            gpu_device_id = did;
            if (vid == 0x15AD && (did == 0x0405 || did == 0x0407))
                strcpy(gpu_name, "VMware SVGA II");
            else if (vid == 0x8086)
                strcpy(gpu_name, "Intel integrated graphics");
            else if (vid == 0x1002)
                strcpy(gpu_name, "AMD/ATI graphics");
            else if (vid == 0x10DE)
                strcpy(gpu_name, "NVIDIA graphics");
            else
                ksprintf(gpu_name, "VGA %04x:%04x", vid, did);
        }
    }
}
