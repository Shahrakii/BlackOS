#include <kernel.h>

#define ATA_BASE 0x1F0
#define ATA_DATA (ATA_BASE)
#define ATA_SECTOR_COUNT (ATA_BASE + 2)
#define ATA_LBA_LO (ATA_BASE + 3)
#define ATA_LBA_MID (ATA_BASE + 4)
#define ATA_LBA_HI (ATA_BASE + 5)
#define ATA_DRIVE (ATA_BASE + 6)
#define ATA_STATUS (ATA_BASE + 7)
#define ATA_COMMAND (ATA_BASE + 7)
#define ATA_CTRL (0x3F6)

#define ATA_SR_BSY 0x80
#define ATA_SR_DRDY 0x40
#define ATA_SR_DRQ 0x08
#define ATA_SR_ERR 0x01
#define ATA_SR_DF 0x20

static bool ata_present;
extern char ata_model[64];
extern u32 ata_sectors;

static bool wait_drq(void)
{
    for (u32 i = 0; i < 5000000; i++) {
        u8 s = inb(ATA_STATUS);
        if (s & (ATA_SR_ERR | ATA_SR_DF)) return false;
        if (!(s & ATA_SR_BSY) && (s & ATA_SR_DRQ)) return true;
    }
    return false;
}

static bool wait_ready(void)
{
    for (u32 i = 0; i < 5000000; i++) {
        u8 s = inb(ATA_STATUS);
        if (s & (ATA_SR_ERR | ATA_SR_DF)) return false;
        if (!(s & ATA_SR_BSY)) return true;
    }
    return false;
}

void ata_identify(void)
{
    u16 buf[256];
    outb(ATA_DRIVE, 0xA0);
    io_wait();
    outb(ATA_SECTOR_COUNT, 0);
    outb(ATA_LBA_LO, 0);
    outb(ATA_LBA_MID, 0);
    outb(ATA_LBA_HI, 0);
    outb(ATA_COMMAND, 0xEC);
    if (!inb(ATA_STATUS)) {
        log_printf("ata: no primary master (status 0)");
        return;
    }
    if (!wait_drq()) {
        log_printf("ata: identify failed (status %02x)", inb(ATA_STATUS));
        return;
    }
    for (u32 i = 0; i < 256; i++) buf[i] = inw(ATA_DATA);
    if (buf[0] == 0 && buf[1] == 0) {
        log_printf("ata: identify returned empty data");
        return;
    }
    /* LBA support is reported in word 49 (and repeated in word 83). */
    if (!((buf[49] | buf[83]) & 0x0200)) {
        log_printf("ata: device does not support LBA (w49=%04x w83=%04x)",
                   buf[49], buf[83]);
        return;
    }
    for (u32 i = 0; i < 40; i++) {
        u16 w = buf[27 + i / 2];
        ata_model[i] = (i % 2 == 0) ? (char)(w >> 8) : (char)(w & 0xFF);
    }
    ata_model[40] = 0;
    char *p = ata_model;
    while (*p == ' ') p++;
    memmove(ata_model, p, strlen(p) + 1);
    ata_sectors = buf[60] | ((u32)buf[61] << 16);
    ata_present = true;
    log_printf("ata: %s, %d LBA sectors (%d MiB)",
               ata_model, ata_sectors, ata_sectors / 2048);
}

void ata_init(void)
{
    outb(ATA_CTRL, 0x04);
    io_wait();
    outb(ATA_CTRL, 0x00);
    io_wait();
    ata_identify();
}

bool ata_read(u32 lba, u8 *buf)
{
    if (!ata_present || !buf) return false;
    if (!wait_ready()) return false;
    outb(ATA_DRIVE, 0xE0 | ((lba >> 24) & 0x0F));
    io_wait();
    outb(ATA_SECTOR_COUNT, 1);
    outb(ATA_LBA_LO, (u8)(lba & 0xFF));
    outb(ATA_LBA_MID, (u8)((lba >> 8) & 0xFF));
    outb(ATA_LBA_HI, (u8)((lba >> 16) & 0xFF));
    outb(ATA_COMMAND, 0x20);
    if (!wait_drq()) return false;
    for (u32 i = 0; i < 256; i++) {
        u16 w = inw(ATA_DATA);
        buf[i * 2] = (u8)(w & 0xFF);
        buf[i * 2 + 1] = (u8)(w >> 8);
    }
    return true;
}

bool ata_write(u32 lba, const u8 *buf)
{
    if (!ata_present || !buf) return false;
    if (!wait_ready()) return false;
    outb(ATA_DRIVE, 0xE0 | ((lba >> 24) & 0x0F));
    io_wait();
    outb(ATA_SECTOR_COUNT, 1);
    outb(ATA_LBA_LO, (u8)(lba & 0xFF));
    outb(ATA_LBA_MID, (u8)((lba >> 8) & 0xFF));
    outb(ATA_LBA_HI, (u8)((lba >> 16) & 0xFF));
    outb(ATA_COMMAND, 0x30);
    if (!wait_drq()) return false;
    for (u32 i = 0; i < 256; i++) {
        u16 w = (u16)buf[i * 2] | ((u16)buf[i * 2 + 1] << 8);
        outw(ATA_DATA, w);
    }
    return wait_ready();
}
